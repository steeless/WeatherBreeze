#include "monitor_manager.h"

#include <shellscalingapi.h>

#include <algorithm>
#include <cwchar>
#include <string>
#include <vector>

namespace {

struct ForeignStripSearchContext {
    DWORD taskbarPid = 0;
    RECT rcTaskbar = {};
    int minAllowedLeft = 0;
    int maxAllowedRight = 0;
    int anchorLeft = 0;
};

BOOL CALLBACK EnumForeignTaskbarChildProc(HWND child, LPARAM lParam) {
    auto* ctx = reinterpret_cast<ForeignStripSearchContext*>(lParam);
    if (!IsWindowVisible(child)) {
        return TRUE;
    }

    DWORD childPid = 0;
    GetWindowThreadProcessId(child, &childPid);
    if (childPid == 0 || childPid == ctx->taskbarPid) {
        return TRUE;
    }

    RECT rc = {};
    if (!GetWindowRect(child, &rc) || rc.right <= rc.left || rc.bottom <= rc.top) {
        return TRUE;
    }

    const bool overlapsVertically = (rc.bottom > ctx->rcTaskbar.top) && (rc.top < ctx->rcTaskbar.bottom);
    const bool inRightZone = (rc.left >= ctx->minAllowedLeft) && (rc.right <= ctx->maxAllowedRight);
    if (overlapsVertically && inRightZone) {
        ctx->anchorLeft = std::min(ctx->anchorLeft, static_cast<int>(rc.left));
    }
    return TRUE;
}

BOOL CALLBACK CollectTaskbarsProc(HWND hwnd, LPARAM lParam) {
    auto* taskbars = reinterpret_cast<std::vector<HWND>*>(lParam);
    if (!IsWindowVisible(hwnd)) {
        return TRUE;
    }
    wchar_t className[64] = {};
    if (GetClassNameW(hwnd, className, static_cast<int>(std::size(className))) > 0) {
        if (wcscmp(className, L"Shell_TrayWnd") == 0 || wcscmp(className, L"Shell_SecondaryTrayWnd") == 0) {
            taskbars->push_back(hwnd);
        }
    }
    return TRUE;
}

int GetFallbackTaskbarHeightDip() {
    if (MonitorManager::IsWindows11OrGreater()) {
        return 48;
    }
    DWORD smallIcons = 0;
    DWORD size = sizeof(smallIcons);
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
            L"TaskbarSmallIcons",
            RRF_RT_REG_DWORD,
            nullptr,
            &smallIcons,
            &size
        ) == ERROR_SUCCESS && smallIcons != 0) {
        return 30;
    }
    return 40;
}

bool IsIgnoredWin10BandClass(const wchar_t* cls) {
    return wcscmp(cls, L"ReBarWindow32") == 0 ||
           wcscmp(cls, L"MSTaskSwWClass") == 0 ||
           wcscmp(cls, L"MSTaskListWClass") == 0 ||
           wcscmp(cls, L"TrayNotifyWnd") == 0 ||
           wcscmp(cls, L"Start") == 0;
}

void NarrowAnchorByWin10RightBands(HWND parent, const RECT& rcTaskbar, int minBandLeft, int& anchorLeft) {
    if (!parent) return;
    HWND child = FindWindowExW(parent, nullptr, nullptr, nullptr);
    int guard = 0;
    while (child && guard < 128) {
        ++guard;
        if (IsWindowVisible(child)) {
            wchar_t cls[64] = {};
            GetClassNameW(child, cls, static_cast<int>(std::size(cls)));
            if (!IsIgnoredWin10BandClass(cls)) {
                RECT rc = {};
                if (GetWindowRect(child, &rc) && rc.right > rc.left && rc.bottom > rc.top) {
                    const bool overlapsY = (rc.bottom > rcTaskbar.top) && (rc.top < rcTaskbar.bottom);
                    const bool inRightBand = (rc.left >= minBandLeft - 4) && (rc.right <= anchorLeft + 8);
                    if (overlapsY && inRightBand) {
                        anchorLeft = std::min(anchorLeft, static_cast<int>(rc.left));
                    }
                }
            }
        }
        child = FindWindowExW(parent, child, nullptr, nullptr);
    }
}

int ComputeRightAnchorPx(HWND hTaskbar, const RECT& rcTaskbar, UINT dpi, bool isPrimaryTaskbar) {
    if (!hTaskbar) {
        const int fallbackReservePx = MulDiv(isPrimaryTaskbar ? 160 : 120, static_cast<int>(dpi), 96);
        return static_cast<int>(rcTaskbar.right) - fallbackReservePx;
    }

    int baseAnchor = static_cast<int>(rcTaskbar.right) - MulDiv(isPrimaryTaskbar ? 160 : 120, static_cast<int>(dpi), 96);
    if (isPrimaryTaskbar) {
        HWND hTray = FindWindowExW(hTaskbar, nullptr, L"TrayNotifyWnd", nullptr);
        RECT rcTray = {};
        if (hTray && GetWindowRect(hTray, &rcTray) && rcTray.right > rcTray.left) {
            baseAnchor = static_cast<int>(rcTray.left);
        }

        // Windows 10 주 작업표시줄의 우측 기본 밴드(뉴스 및 관심사, 피플, 입력기 등) 회피
        if (!MonitorManager::IsWindows11OrGreater()) {
            HWND hReBar = FindWindowExW(hTaskbar, nullptr, L"ReBarWindow32", nullptr);
            HWND hTaskSw = hReBar
                ? FindWindowExW(hReBar, nullptr, L"MSTaskSwWClass", nullptr)
                : FindWindowExW(hTaskbar, nullptr, L"MSTaskSwWClass", nullptr);
            int minBandLeft = static_cast<int>(rcTaskbar.left) + static_cast<int>((rcTaskbar.right - rcTaskbar.left) / 2);
            if (hTaskSw) {
                RECT rcTaskSw = {};
                if (GetWindowRect(hTaskSw, &rcTaskSw) && rcTaskSw.right > rcTaskSw.left) {
                    minBandLeft = std::max(minBandLeft, static_cast<int>(rcTaskSw.right));
                }
            }
            NarrowAnchorByWin10RightBands(hTaskbar, rcTaskbar, minBandLeft, baseAnchor);
            NarrowAnchorByWin10RightBands(hReBar, rcTaskbar, minBandLeft, baseAnchor);
        }
    } else {
        // Windows 10 보조 작업표시줄에는 ClockButton 자식 창이 존재함
        HWND hClock = FindWindowExW(hTaskbar, nullptr, L"ClockButton", nullptr);
        if (hClock) {
            RECT rcClock = {};
            if (IsWindowVisible(hClock) && GetWindowRect(hClock, &rcClock) && rcClock.right > rcClock.left) {
                baseAnchor = static_cast<int>(rcClock.left);
            } else if (!IsWindowVisible(hClock)) {
                baseAnchor = static_cast<int>(rcTaskbar.right) - MulDiv(8, static_cast<int>(dpi), 96);
            }
        }
    }

    ForeignStripSearchContext ctx;
    GetWindowThreadProcessId(hTaskbar, &ctx.taskbarPid);
    ctx.rcTaskbar = rcTaskbar;
    ctx.anchorLeft = baseAnchor;
    ctx.maxAllowedRight = baseAnchor + MulDiv(24, static_cast<int>(dpi), 96);
    ctx.minAllowedLeft = static_cast<int>(rcTaskbar.left) + static_cast<int>((rcTaskbar.right - rcTaskbar.left) / 2);

    HWND hTaskArea = FindWindowExW(hTaskbar, nullptr, L"ReBarWindow32", nullptr);
    if (!hTaskArea) {
        hTaskArea = FindWindowExW(hTaskbar, nullptr, L"WorkerW", nullptr);
    }
    if (hTaskArea) {
        RECT rcArea = {};
        if (GetWindowRect(hTaskArea, &rcArea) && rcArea.right > rcArea.left) {
            // Windows 10에서는 ReBarWindow32가 TrayNotifyWnd까지 꽉 차 있을 수 있어 충분한 공간이 남을 때만 하한을 올림
            if (static_cast<int>(rcArea.right) < baseAnchor - MulDiv(48, static_cast<int>(dpi), 96)) {
                ctx.minAllowedLeft = static_cast<int>(rcArea.right);
            }
        }
    }

    EnumChildWindows(hTaskbar, EnumForeignTaskbarChildProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.anchorLeft;
}

int ComputeBottomAnchorPx(HWND hTaskbar, const RECT& rcTaskbar, UINT dpi, bool isPrimaryTaskbar) {
    if (!hTaskbar) {
        return static_cast<int>(rcTaskbar.bottom) - MulDiv(88, static_cast<int>(dpi), 96);
    }

    if (isPrimaryTaskbar) {
        HWND hTray = FindWindowExW(hTaskbar, nullptr, L"TrayNotifyWnd", nullptr);
        RECT rcTray = {};
        if (hTray && IsWindowVisible(hTray) && GetWindowRect(hTray, &rcTray) && rcTray.bottom > rcTray.top) {
            return static_cast<int>(rcTray.top);
        }
    } else {
        HWND hClock = FindWindowExW(hTaskbar, nullptr, L"ClockButton", nullptr);
        RECT rcClock = {};
        if (hClock && IsWindowVisible(hClock) && GetWindowRect(hClock, &rcClock) && rcClock.bottom > rcClock.top) {
            return static_cast<int>(rcClock.top);
        }
    }
    return static_cast<int>(rcTaskbar.bottom) - MulDiv(88, static_cast<int>(dpi), 96);
}

BOOL CALLBACK CollectMonitorsProc(HMONITOR hMon, HDC, LPRECT, LPARAM lParam) {
    auto* list = reinterpret_cast<std::vector<MonitorEntry>*>(lParam);

    MONITORINFOEXW mi = {};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hMon, &mi)) {
        return TRUE;
    }

    MonitorEntry entry;
    entry.hMonitor = hMon;
    entry.rcMonitor = mi.rcMonitor;
    entry.rcWork = mi.rcWork;
    entry.gdiDeviceName = mi.szDevice;
    entry.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;

    UINT dpiX = 96;
    UINT dpiY = 96;
    if (SUCCEEDED(GetDpiForMonitor(hMon, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX > 0) {
        entry.dpi = dpiX;
    } else {
        entry.dpi = GetDpiForSystem();
    }

    DISPLAY_DEVICEW dd = {};
    dd.cb = sizeof(dd);
    if (EnumDisplayDevicesW(mi.szDevice, 0, &dd, 0) && dd.DeviceID[0] != L'\0') {
        entry.stableId = dd.DeviceID;
    } else {
        entry.stableId = mi.szDevice;
    }

    list->push_back(std::move(entry));
    return TRUE;
}

} // namespace

bool MonitorManager::IsWindows11OrGreater() {
    static const bool s_isWin11 = []() {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        HMODULE hNtdll = GetModuleHandleW(L"ntdll.dll");
        if (!hNtdll) {
            return false;
        }
        auto fn = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(hNtdll, "RtlGetVersion"));
        if (!fn) {
            return false;
        }
        OSVERSIONINFOW osvi = {};
        osvi.dwOSVersionInfoSize = sizeof(osvi);
        if (fn(&osvi) != 0) {
            return false;
        }
        return (osvi.dwMajorVersion > 10) ||
               (osvi.dwMajorVersion == 10 && osvi.dwBuildNumber >= 22000);
    }();
    return s_isWin11;
}

std::vector<MonitorEntry> MonitorManager::EnumerateMonitors() {
    std::vector<MonitorEntry> monitors;
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitorsProc, reinterpret_cast<LPARAM>(&monitors));

    // 주 모니터를 맨 앞(모니터 1)으로 두고, 나머지는 왼쪽→오른쪽 순으로 정렬
    std::sort(monitors.begin(), monitors.end(), [](const MonitorEntry& a, const MonitorEntry& b) {
        if (a.isPrimary != b.isPrimary) {
            return a.isPrimary;
        }
        if (a.rcMonitor.left != b.rcMonitor.left) {
            return a.rcMonitor.left < b.rcMonitor.left;
        }
        return a.rcMonitor.top < b.rcMonitor.top;
    });

    std::vector<HWND> taskbars;
    EnumWindows(CollectTaskbarsProc, reinterpret_cast<LPARAM>(&taskbars));

    for (size_t i = 0; i < monitors.size(); ++i) {
        MonitorEntry& m = monitors[i];
        const int width = m.rcMonitor.right - m.rcMonitor.left;
        const int height = m.rcMonitor.bottom - m.rcMonitor.top;
        const int scalePct = static_cast<int>((m.dpi * 100 + 48) / 96);

        m.displayLabel = L"모니터 " + std::to_wstring(i + 1) +
            L" (" + std::to_wstring(width) + L"×" + std::to_wstring(height) +
            L", " + std::to_wstring(scalePct) + L"%)";
        if (m.isPrimary) {
            m.displayLabel += L" — 주 모니터";
        }

        // 해당 모니터에 속한 작업표시줄 창 찾기
        for (HWND hTb : taskbars) {
            HMONITOR tbMon = MonitorFromWindow(hTb, MONITOR_DEFAULTTONEAREST);
            if (tbMon == m.hMonitor) {
                RECT rcTb = {};
                if (GetWindowRect(hTb, &rcTb) && rcTb.right > rcTb.left && rcTb.bottom > rcTb.top) {
                    RECT normTb = rcTb;
                    const LONG tbW = normTb.right - normTb.left;
                    const LONG tbH = normTb.bottom - normTb.top;
                    if (tbW >= tbH && tbH > 0) {
                        if (normTb.bottom > m.rcMonitor.bottom) {
                            normTb.bottom = m.rcMonitor.bottom;
                            normTb.top = normTb.bottom - tbH;
                        } else if (normTb.top < m.rcMonitor.top) {
                            normTb.top = m.rcMonitor.top;
                            normTb.bottom = normTb.top + tbH;
                        }
                    } else if (tbH > tbW && tbW > 0) {
                        if (normTb.right > m.rcMonitor.right) {
                            normTb.right = m.rcMonitor.right;
                            normTb.left = normTb.right - tbW;
                        } else if (normTb.left < m.rcMonitor.left) {
                            normTb.left = m.rcMonitor.left;
                            normTb.right = normTb.left + tbW;
                        }
                    }
                    m.hTaskbar = hTb;
                    m.rcTaskbar = normTb;
                    break;
                }
            }
        }

        if (!m.hTaskbar) {
            const int fallbackHeight = MulDiv(GetFallbackTaskbarHeightDip(), static_cast<int>(m.dpi), 96);
            m.rcTaskbar = {
                m.rcMonitor.left,
                m.rcMonitor.bottom - fallbackHeight,
                m.rcMonitor.right,
                m.rcMonitor.bottom
            };
        }

        wchar_t tbClass[64] = {};
        if (m.hTaskbar) {
            GetClassNameW(m.hTaskbar, tbClass, static_cast<int>(std::size(tbClass)));
        }
        const bool isPrimaryTb = m.hTaskbar && (wcscmp(tbClass, L"Shell_TrayWnd") == 0);
        m.isVerticalTaskbar = (m.rcTaskbar.bottom - m.rcTaskbar.top) > (m.rcTaskbar.right - m.rcTaskbar.left);
        m.rightAnchorPx = ComputeRightAnchorPx(m.hTaskbar, m.rcTaskbar, m.dpi, isPrimaryTb);
        m.bottomAnchorPx = ComputeBottomAnchorPx(m.hTaskbar, m.rcTaskbar, m.dpi, isPrimaryTb);
    }

    return monitors;
}

bool MonitorManager::ResolveTargetMonitor(
    const std::wstring& targetMonitorId,
    MonitorEntry& outEntry,
    bool* outUsedFallback
) {
    if (outUsedFallback) {
        *outUsedFallback = false;
    }

    auto monitors = EnumerateMonitors();
    if (monitors.empty()) {
        return false;
    }

    if (!targetMonitorId.empty()) {
        for (const auto& m : monitors) {
            if (m.stableId == targetMonitorId || m.gdiDeviceName == targetMonitorId) {
                outEntry = m;
                return true;
            }
        }
        // 선택한 모니터가 연결 해제됨 -> 주 모니터로 임시 복귀(설정값은 유지)
        if (outUsedFallback) {
            *outUsedFallback = true;
        }
    }

    // 주 모니터 반환(정렬상 첫 번째가 주 모니터)
    outEntry = monitors.front();
    return true;
}
