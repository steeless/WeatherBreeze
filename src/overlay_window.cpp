#include "overlay_window.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <windowsx.h>
#include <wtsapi32.h>

#include <algorithm>
#include <array>
#include <string>

namespace {

constexpr wchar_t kWindowClassName[] = L"WeatherBreezeOverlayWnd";
constexpr int kDefaultGapDip = 12;

constexpr UINT_PTR kTimerWatchdog = 1;
constexpr UINT_PTR kTimerRecovery = 2;
constexpr UINT_PTR kTimerForegroundCheck = 3;
constexpr UINT_PTR kTimerWeatherRefresh = 4;
constexpr UINT_PTR kTimerResumeFetch = 5;
constexpr UINT_PTR kTimerHoverDelay = 6;
constexpr UINT_PTR kTimerHoverGuard = 7;
constexpr UINT_PTR kTimerAutoHideTrack = 8;

constexpr UINT kWatchdogIntervalMs = 1000;
constexpr UINT kRecoveryIntervalMs = 500;
constexpr UINT kForegroundCheckDelayMs = 120;
constexpr UINT kResumeFetchDelayMs = 2500;
constexpr UINT kHoverDelayMs = 500;
constexpr UINT kHoverGuardIntervalMs = 150;
constexpr UINT kAutoHideTrackIntervalMs = 200;
constexpr int kRecoveryMaxTicks = 6;

constexpr UINT kCmdOffsetLeft50 = 1000;
constexpr UINT kCmdOffsetLeft10 = 1001;
constexpr UINT kCmdOffsetLeft2 = 1002;
constexpr UINT kCmdOffsetRight2 = 1003;
constexpr UINT kCmdOffsetRight10 = 1004;
constexpr UINT kCmdOffsetRight50 = 1005;
constexpr UINT kCmdOffsetReset = 1006;
constexpr UINT kCmdToggleVisible = 1010;
constexpr UINT kCmdRefreshNow = 1011;
constexpr UINT kCmdOpenSettings = 1012;
constexpr UINT kCmdToggleDetail = 1013;
constexpr UINT kCmdExit = 1099;

constexpr UINT kWmTrayCallback = WM_APP + 1;
constexpr UINT kWmWeatherUpdated = WM_APP + 2;
constexpr UINT kTrayIconId = 1;

OverlayWindow* g_overlayInstance = nullptr;

} // namespace

OverlayWindow::OverlayWindow(AppConfig& config)
    : config_(config),
      popupManager_(renderer_),
      contextMenu_(renderer_) {}

OverlayWindow::~OverlayWindow() {
    contextMenu_.Hide();
    popupManager_.HideAll();
    weatherService_.Shutdown();
    settingsWindow_.reset();
    RemoveTrayIcon();
    if (trayIcon_) {
        DestroyIcon(trayIcon_);
        trayIcon_ = nullptr;
    }
    if (foregroundHook_) {
        UnhookWinEvent(foregroundHook_);
        foregroundHook_ = nullptr;
    }
    if (wtsRegistered_ && hwnd_) {
        WTSUnRegisterSessionNotification(hwnd_);
        wtsRegistered_ = false;
    }
    if (g_overlayInstance == this) {
        g_overlayInstance = nullptr;
    }
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

bool OverlayWindow::Create(HINSTANCE hInstance) {
    hInstance_ = hInstance;
    if (!renderer_.Initialize()) {
        return false;
    }

    settingsWindow_ = std::make_unique<SettingsWindow>(
        config_,
        renderer_,
        [this]() { ApplyPreviewConfig(); },
        [this]() { return QueryPositionRanges(); },
        [this]() { StartWeatherFetch(true); },
        [this]() { return ResolveIsLightAppTheme(); }
    );

    wmTaskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
    wmWakeOverlay_ = RegisterWindowMessageW(L"WeatherBreeze_WakeOverlay");
    g_overlayInstance = this;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    constexpr DWORD kExStyle = WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST;
    constexpr DWORD kStyle = WS_POPUP;

    hwnd_ = CreateWindowExW(
        kExStyle,
        kWindowClassName,
        L"WeatherBreeze",
        kStyle,
        0, 0, 100, 28,
        nullptr,
        nullptr,
        hInstance,
        this
    );
    if (!hwnd_) {
        return false;
    }

    currentIsLight_ = QueryIsLightTaskbar();
    currentIsLightApp_ = ResolveIsLightAppTheme();
    currentRefreshMinutes_ = config_.refreshMinutes;

    popupManager_.Initialize(hInstance, hwnd_);
    contextMenu_.Initialize(hInstance, hwnd_);

    // 캐시된 마지막 정상 날씨 데이터를 먼저 표시하고, 백그라운드에서 최신 데이터 갱신
    if (WeatherService::LoadCache(config_.weatherCachePath, weather_)) {
        lastFetchSuccessEpochSec_ = weather_.fetchedAtEpochSec;
    }

    RefreshActiveMonitor(true);
    RefreshContent(true);
    UpdatePosition(true);
    EvaluateAutoVisibility();
    AddOrUpdateTrayIcon();

    wtsRegistered_ = (WTSRegisterSessionNotification(hwnd_, NOTIFY_FOR_THIS_SESSION) != FALSE);

    // 트레이 플라이아웃/작업표시줄 클릭 등 포그라운드 변경 시 Z-order 즉시 복구 확인
    foregroundHook_ = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND,
        EVENT_SYSTEM_FOREGROUND,
        nullptr,
        StaticWinEventProc,
        0,
        0,
        WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS
    );

    SetTimer(hwnd_, kTimerWatchdog, kWatchdogIntervalMs, nullptr);
    StartWeatherFetch(true);
    return true;
}

void OverlayWindow::OpenSettings() {
    if (!settingsWindow_) {
        return;
    }
    if (userHidden_) {
        userHidden_ = false;
        RefreshActiveMonitor(true);
        RefreshContent(true);
        EvaluateAutoVisibility();
        if (!ShouldHideOverlay()) {
            UpdatePosition(true);
            ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        }
    }
    settingsWindow_->Open(hInstance_, hwnd_);
}

void OverlayWindow::ApplyPreviewConfig() {
    RefreshActiveMonitor(true);
    RefreshContent(true);
    EvaluateAutoVisibility();
    if (!ShouldHideOverlay()) {
        UpdatePosition(true);
    }
    AddOrUpdateTrayIcon();

    if (!config_.enableHoverPopup) {
        HideHoverPopup();
    }
    RefreshOpenPopups();

    if (config_.refreshMinutes != currentRefreshMinutes_) {
        currentRefreshMinutes_ = config_.refreshMinutes;
        if (retryStep_ == 0 && hwnd_) {
            ScheduleNextRefreshTimer(static_cast<UINT>(currentRefreshMinutes_) * 60U * 1000U);
        }
    }
}

PositionRangeDip OverlayWindow::QueryPositionRanges() const {
    PositionRangeDip range;

    MonitorEntry mon;
    if (!MonitorManager::ResolveTargetMonitor(config_.targetMonitorId, mon)) {
        return range;
    }

    const UINT dpi = mon.dpi > 0 ? mon.dpi : 96;
    const int gapPx = MulDiv(kDefaultGapDip, static_cast<int>(dpi), 96);

    if (mon.isVerticalTaskbar) {
        const int taskbarWidth = static_cast<int>(mon.rcTaskbar.right - mon.rcTaskbar.left);
        const int defaultX = static_cast<int>(mon.rcTaskbar.left) + (taskbarWidth - widthPx_) / 2;
        const int minScreenX = static_cast<int>(mon.rcMonitor.left);
        const int maxScreenX = std::max(minScreenX, static_cast<int>(mon.rcMonitor.right) - widthPx_);
        const int clampedMinX = std::clamp(std::min<int>(mon.rcTaskbar.left, maxScreenX), minScreenX, maxScreenX);
        const int clampedMaxX = std::clamp(std::max<int>(mon.rcTaskbar.right - widthPx_, clampedMinX), minScreenX, maxScreenX);

        range.minX = MulDiv(clampedMinX - defaultX, 96, static_cast<int>(dpi));
        range.maxX = MulDiv(clampedMaxX - defaultX, 96, static_cast<int>(dpi));
        if (range.minX > range.maxX) {
            range.minX = -8;
            range.maxX = 8;
        }

        const int defaultY = mon.bottomAnchorPx - gapPx - heightPx_;
        const int minScreenY = static_cast<int>(mon.rcTaskbar.top);
        const int maxScreenY = std::max(minScreenY, static_cast<int>(mon.rcTaskbar.bottom) - heightPx_);

        range.minY = MulDiv(minScreenY - defaultY, 96, static_cast<int>(dpi));
        range.maxY = MulDiv(maxScreenY - defaultY, 96, static_cast<int>(dpi));
        if (range.minY > range.maxY) {
            std::swap(range.minY, range.maxY);
        }
        return range;
    }

    const int defaultX = mon.rightAnchorPx - gapPx - widthPx_;
    const int minScreenX = static_cast<int>(mon.rcTaskbar.left);
    const int maxScreenX = static_cast<int>(mon.rcTaskbar.right) - widthPx_;

    range.minX = MulDiv(minScreenX - defaultX, 96, static_cast<int>(dpi));
    range.maxX = MulDiv(maxScreenX - defaultX, 96, static_cast<int>(dpi));
    if (range.minX > range.maxX) {
        std::swap(range.minX, range.maxX);
    }

    const int taskbarHeight = static_cast<int>(mon.rcTaskbar.bottom - mon.rcTaskbar.top);
    const int defaultY = static_cast<int>(mon.rcTaskbar.top) + (taskbarHeight - heightPx_) / 2;
    const int minScreenY = static_cast<int>(mon.rcTaskbar.top);
    const int maxScreenY = static_cast<int>(mon.rcTaskbar.bottom) - heightPx_;

    range.minY = MulDiv(minScreenY - defaultY, 96, static_cast<int>(dpi));
    range.maxY = MulDiv(maxScreenY - defaultY, 96, static_cast<int>(dpi));
    if (range.minY > range.maxY) {
        range.minY = -8;
        range.maxY = 8;
    }
    return range;
}

void CALLBACK OverlayWindow::StaticWinEventProc(
    HWINEVENTHOOK,
    DWORD,
    HWND,
    LONG,
    LONG,
    DWORD,
    DWORD
) {
    if (g_overlayInstance && g_overlayInstance->hwnd_) {
        g_overlayInstance->ScheduleForegroundCheck();
    }
}

LRESULT CALLBACK OverlayWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    OverlayWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* createStruct = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<OverlayWindow*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<OverlayWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT OverlayWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (wmTaskbarCreated_ != 0 && msg == wmTaskbarCreated_) {
        trayIconAdded_ = false;
        AddOrUpdateTrayIcon();
        ScheduleTaskbarRecovery();
        return 0;
    }

    if (wmWakeOverlay_ != 0 && msg == wmWakeOverlay_) {
        userHidden_ = false;
        RefreshActiveMonitor(true);
        RefreshContent(true);
        EvaluateAutoVisibility();
        if (!ShouldHideOverlay()) {
            UpdatePosition(true);
            ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        }
        return 0;
    }

    switch (msg) {
    case kWmWeatherUpdated:
        HandleWeatherFetchComplete(wParam != 0);
        return 0;

    case WM_POWERBROADCAST:
        if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
            HandlePowerResume();
        }
        return TRUE;

    case WM_WTSSESSION_CHANGE:
        if (wParam == WTS_SESSION_UNLOCK) {
            HandlePowerResume();
        }
        return 0;

    case kWmTrayCallback:
        if (lParam == WM_LBUTTONUP) {
            ToggleOverlayVisibility();
        } else if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
            POINT pt = {};
            GetCursorPos(&pt);
            ShowTrayContextMenu(pt);
        }
        return 0;

    case WM_TIMER:
        if (wParam == kTimerWatchdog) {
            ++watchdogTickCount_;
            if ((watchdogTickCount_ % 5) == 0) {
                const bool isLightNow = QueryIsLightTaskbar();
                if (isLightNow != currentIsLight_) {
                    currentIsLight_ = isLightNow;
                    RefreshContent(true);
                    AddOrUpdateTrayIcon();
                }
                const bool isLightAppNow = ResolveIsLightAppTheme();
                if (isLightAppNow != currentIsLightApp_) {
                    currentIsLightApp_ = isLightAppNow;
                    contextMenu_.UpdateTheme(currentIsLightApp_);
                    if (settingsWindow_) settingsWindow_->OnThemeChanged(currentIsLightApp_);
                    RefreshOpenPopups();
                }
            }
            if ((watchdogTickCount_ % 10) == 0) {
                RefreshActiveMonitor(true);
            }
            EvaluateAutoVisibility();
            if (!ShouldHideOverlay()) {
                UpdatePosition(false);
            }
        } else if (wParam == kTimerAutoHideTrack) {
            EvaluateAutoVisibility();
        } else if (wParam == kTimerHoverDelay) {
            KillTimer(hwnd_, kTimerHoverDelay);
            hoverTimerArmed_ = false;
            if (config_.enableHoverPopup && !ShouldHideOverlay() && !popupManager_.IsDetailVisible()) {
                POINT pt = {};
                RECT rc = {};
                if (GetCursorPos(&pt) && GetWindowRect(hwnd_, &rc) && PtInRect(&rc, pt)) {
                    ShowHoverPopup();
                }
            }
        } else if (wParam == kTimerHoverGuard) {
            if (!popupManager_.IsHoverVisible()) {
                KillTimer(hwnd_, kTimerHoverGuard);
            } else {
                POINT pt = {};
                RECT rc = {};
                if (!GetCursorPos(&pt) || !GetWindowRect(hwnd_, &rc) || !PtInRect(&rc, pt)) {
                    HideHoverPopup();
                }
            }
        } else if (wParam == kTimerForegroundCheck) {
            KillTimer(hwnd_, kTimerForegroundCheck);
            EvaluateAutoVisibility();
            if (!ShouldHideOverlay()) {
                UpdatePosition(false);
            }
        } else if (wParam == kTimerRecovery) {
            if (!trayIconAdded_) {
                AddOrUpdateTrayIcon();
            }
            RefreshActiveMonitor(true);
            EvaluateAutoVisibility();
            if (!ShouldHideOverlay()) {
                UpdatePosition(true);
            }
            if (--recoveryTicksLeft_ <= 0) {
                KillTimer(hwnd_, kTimerRecovery);
            }
        } else if (wParam == kTimerWeatherRefresh) {
            KillTimer(hwnd_, kTimerWeatherRefresh);
            StartWeatherFetch(false);
        } else if (wParam == kTimerResumeFetch) {
            KillTimer(hwnd_, kTimerResumeFetch);
            StartWeatherFetch(true);
        }
        return 0;

    case WM_SETTINGCHANGE:
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED: {
        const bool isLightNow = QueryIsLightTaskbar();
        if (isLightNow != currentIsLight_) {
            currentIsLight_ = isLightNow;
            RefreshContent(true);
            AddOrUpdateTrayIcon();
        } else {
            RefreshContent(false);
        }
        const bool isLightAppNow = ResolveIsLightAppTheme();
        if (isLightAppNow != currentIsLightApp_) {
            currentIsLightApp_ = isLightAppNow;
            contextMenu_.UpdateTheme(currentIsLightApp_);
            if (settingsWindow_) settingsWindow_->OnThemeChanged(currentIsLightApp_);
            RefreshOpenPopups();
        }
        RefreshActiveMonitor(true);
        EvaluateAutoVisibility();
        if (msg == WM_DISPLAYCHANGE) {
            ScheduleTaskbarRecovery();
        } else if (!ShouldHideOverlay()) {
            UpdatePosition(true);
        }
        return 0;
    }

    case WM_LBUTTONDOWN:
        if (GetKeyState(VK_CONTROL) & 0x8000) {
            HideHoverPopup();
            POINT pt = {};
            GetCursorPos(&pt);
            dragging_ = true;
            pendingClick_ = false;
            dragStartCursorX_ = pt.x;
            dragStartOffsetDip_ = config_.xOffsetDip;
            SetCapture(hwnd_);
            return 0;
        }
        pendingClick_ = true;
        return 0;

    case WM_MOUSEMOVE:
        if (dragging_) {
            POINT pt = {};
            GetCursorPos(&pt);
            const int deltaPx = pt.x - dragStartCursorX_;
            const int deltaDip = MulDiv(deltaPx, 96, static_cast<int>(currentDpi_ > 0 ? currentDpi_ : 96));
            const PositionRangeDip range = QueryPositionRanges();
            const int nextOffset = std::clamp(dragStartOffsetDip_ + deltaDip, range.minX, range.maxX);
            if (nextOffset != config_.xOffsetDip) {
                config_.xOffsetDip = nextOffset;
                UpdatePosition(true);
            }
            return 0;
        }
        if (!trackingMouseLeave_) {
            TRACKMOUSEEVENT tme = {};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd_;
            if (TrackMouseEvent(&tme)) {
                trackingMouseLeave_ = true;
            }
        }
        if (config_.enableHoverPopup && !popupManager_.IsDetailVisible() && !popupManager_.IsHoverVisible() && !hoverTimerArmed_) {
            SetTimer(hwnd_, kTimerHoverDelay, kHoverDelayMs, nullptr);
            hoverTimerArmed_ = true;
        }
        return 0;

    case WM_MOUSELEAVE: {
        trackingMouseLeave_ = false;
        POINT pt = {};
        RECT rc = {};
        if (GetCursorPos(&pt) && GetWindowRect(hwnd_, &rc) && PtInRect(&rc, pt)) {
            return 0;
        }
        if (hoverTimerArmed_) {
            KillTimer(hwnd_, kTimerHoverDelay);
            hoverTimerArmed_ = false;
        }
        HideHoverPopup();
        return 0;
    }

    case WM_LBUTTONUP:
        if (dragging_) {
            dragging_ = false;
            ReleaseCapture();
            config_.Save();
            return 0;
        }
        if (pendingClick_) {
            pendingClick_ = false;
            ToggleDetailPopup();
            return 0;
        }
        break;

    case WM_CAPTURECHANGED:
        pendingClick_ = false;
        if (dragging_) {
            dragging_ = false;
            config_.Save();
        }
        return 0;

    case WM_CONTEXTMENU: {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        if (pt.x == -1 && pt.y == -1) {
            GetCursorPos(&pt);
        }
        ShowContextMenu(pt);
        return 0;
    }

    case WM_RBUTTONUP: {
        POINT pt = {};
        GetCursorPos(&pt);
        ShowContextMenu(pt);
        return 0;
    }

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case kCmdOffsetLeft50:
            AdjustXOffset(-50);
            return 0;
        case kCmdOffsetLeft10:
            AdjustXOffset(-10);
            return 0;
        case kCmdOffsetLeft2:
            AdjustXOffset(-2);
            return 0;
        case kCmdOffsetRight2:
            AdjustXOffset(2);
            return 0;
        case kCmdOffsetRight10:
            AdjustXOffset(10);
            return 0;
        case kCmdOffsetRight50:
            AdjustXOffset(50);
            return 0;
        case kCmdOffsetReset:
            ResetPositionOffsets();
            return 0;
        case kCmdToggleVisible:
            ToggleOverlayVisibility();
            return 0;
        case kCmdRefreshNow:
            RefreshNow();
            return 0;
        case kCmdToggleDetail:
            ToggleDetailPopup();
            return 0;
        case kCmdOpenSettings:
            OpenSettings();
            return 0;
        case kCmdExit:
            contextMenu_.Hide();
            popupManager_.HideAll();
            weatherService_.Shutdown();
            settingsWindow_.reset();
            RemoveTrayIcon();
            DestroyWindow(hwnd_);
            return 0;
        default:
            break;
        }
        break;

    case WM_DESTROY:
        contextMenu_.Hide();
        popupManager_.HideAll();
        weatherService_.Shutdown();
        settingsWindow_.reset();
        RemoveTrayIcon();
        if (trayIcon_) {
            DestroyIcon(trayIcon_);
            trayIcon_ = nullptr;
        }
        if (foregroundHook_) {
            UnhookWinEvent(foregroundHook_);
            foregroundHook_ = nullptr;
        }
        if (wtsRegistered_ && hwnd_) {
            WTSUnRegisterSessionNotification(hwnd_);
            wtsRegistered_ = false;
        }
        if (g_overlayInstance == this) {
            g_overlayInstance = nullptr;
        }
        KillTimer(hwnd_, kTimerWatchdog);
        KillTimer(hwnd_, kTimerRecovery);
        KillTimer(hwnd_, kTimerForegroundCheck);
        KillTimer(hwnd_, kTimerWeatherRefresh);
        KillTimer(hwnd_, kTimerResumeFetch);
        KillTimer(hwnd_, kTimerHoverDelay);
        KillTimer(hwnd_, kTimerHoverGuard);
        KillTimer(hwnd_, kTimerAutoHideTrack);
        autoHideTimerArmed_ = false;
        hwnd_ = nullptr;
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

std::wstring OverlayWindow::BuildDisplayText() const {
    if (config_.displayFormat == DisplayFormat::Minimal) {
        return L"";
    }

    if (!weather_.valid) {
        if (config_.displayFormat == DisplayFormat::Compact) {
            return L"--°C";
        }
        return initialFetchFailed_ ? L"--°C 연결 확인" : L"--°C 불러오는 중";
    }

    const std::wstring tempText = FormatTemperatureRounded(weather_.temperature2m);
    if (config_.displayFormat == DisplayFormat::Compact) {
        return tempText;
    }
    return tempText + L" " + weather_.EffectiveConditionText();
}

WeatherIconKind OverlayWindow::CurrentIconKind() const {
    if (!weather_.valid) {
        return WeatherIconKind::Unknown;
    }
    return weather_.EffectiveIconKind();
}

std::wstring OverlayWindow::BuildTrayTooltip() const {
    if (!weather_.valid) {
        return initialFetchFailed_
            ? L"WeatherBreeze - 연결 확인 중"
            : L"WeatherBreeze - 날씨 불러오는 중";
    }

    const std::wstring temp = FormatTemperatureRounded(weather_.temperature2m);
    const std::wstring feels = FormatTemperatureRounded(weather_.apparentTemperature);
    const std::wstring desc = weather_.EffectiveConditionText();
    std::wstring tip = L"WeatherBreeze - " + config_.locationName + L" " + temp + L" " + desc +
        L" (체감 " + feels + L", 습도 " + std::to_wstring(weather_.relativeHumidity) + L"%)";
    if (!config_.locationConfigured) {
        tip += L"\n기본 위치: 설정에서 변경";
    }
    return tip;
}

void OverlayWindow::StartWeatherFetch(bool isManualOrReset) {
    if (!hwnd_) {
        return;
    }
    if (isManualOrReset) {
        retryStep_ = 0;
    }
    weatherService_.StartFetchAsync(
        config_.latitude,
        config_.longitude,
        config_.weatherCachePath,
        config_.kmaApiKey,
        config_.apiHostOverride,
        config_.kmaHostOverride,
        hwnd_,
        kWmWeatherUpdated
    );
}

void OverlayWindow::ScheduleNextRefreshTimer(UINT delayMs) {
    if (!hwnd_) {
        return;
    }
    KillTimer(hwnd_, kTimerWeatherRefresh);
    SetTimer(hwnd_, kTimerWeatherRefresh, delayMs, nullptr);
}

void OverlayWindow::HandleWeatherFetchComplete(bool success) {
    const UINT normalIntervalMs = static_cast<UINT>(std::max(1, config_.refreshMinutes)) * 60U * 1000U;

    if (success) {
        WeatherData fresh;
        if (weatherService_.ConsumeLatestResult(fresh)) {
            weather_ = std::move(fresh);
            lastFetchSuccessEpochSec_ = weather_.fetchedAtEpochSec;
            initialFetchFailed_ = false;
            retryStep_ = 0;

            RefreshContent(true);
            if (!ShouldHideOverlay()) {
                UpdatePosition(true);
            }
            AddOrUpdateTrayIcon();
            RefreshOpenPopups();
        }
        ScheduleNextRefreshTimer(normalIntervalMs);
        return;
    }

    // 실패 시: 마지막 정상 데이터 유지 + 1분 → 3분 → 5분 재시도 후 기본 주기 복귀
    if (!weather_.valid) {
        initialFetchFailed_ = true;
        RefreshContent(true);
        if (!ShouldHideOverlay()) {
            UpdatePosition(true);
        }
        AddOrUpdateTrayIcon();
    }

    UINT nextDelayMs = normalIntervalMs;
    if (retryStep_ == 0) {
        retryStep_ = 1;
        nextDelayMs = 60U * 1000U;   // 1분
    } else if (retryStep_ == 1) {
        retryStep_ = 2;
        nextDelayMs = 180U * 1000U;  // 3분
    } else if (retryStep_ == 2) {
        retryStep_ = 3;
        nextDelayMs = 300U * 1000U;  // 5분
    } else {
        retryStep_ = 4;
        nextDelayMs = normalIntervalMs; // 기본 주기 복귀
    }
    ScheduleNextRefreshTimer(nextDelayMs);
}

void OverlayWindow::HandlePowerResume() {
    if (!hwnd_) {
        return;
    }
    const int64_t nowSec = CurrentUnixEpochSeconds();
    const int64_t refreshSec = static_cast<int64_t>(std::max(1, config_.refreshMinutes)) * 60LL;
    const int64_t elapsedSec = (lastFetchSuccessEpochSec_ > 0) ? (nowSec - lastFetchSuccessEpochSec_) : refreshSec;

    if (!weather_.valid || elapsedSec >= refreshSec) {
        // 절전 복귀/잠금 해제 직후 네트워크 재연결을 고려해 2.5초 후 갱신
        KillTimer(hwnd_, kTimerWeatherRefresh);
        SetTimer(hwnd_, kTimerResumeFetch, kResumeFetchDelayMs, nullptr);
    } else {
        const UINT remainMs = static_cast<UINT>(std::max<int64_t>(1, refreshSec - elapsedSec) * 1000LL);
        ScheduleNextRefreshTimer(remainMs);
    }
}

void OverlayWindow::RefreshActiveMonitor(bool force) {
    if (force ||
        !activeMonitor_.hMonitor ||
        !activeMonitor_.hTaskbar ||
        !IsWindow(activeMonitor_.hTaskbar)) {
        MonitorManager::ResolveTargetMonitor(config_.targetMonitorId, activeMonitor_);
    }
}

void OverlayWindow::RefreshContent(bool forceRedraw) {
    RefreshActiveMonitor(forceRedraw);
    const UINT dpi = activeMonitor_.dpi > 0 ? activeMonitor_.dpi : GetDpiForSystem();

    const bool stateChanged = (dpi != currentDpi_) ||
        (config_.fontSizeDip != currentFontSizeDip_) ||
        (config_.displayFormat != currentFormat_);

    if (!forceRedraw && !stateChanged && widthPx_ > 0 && heightPx_ > 0) {
        return;
    }

    currentDpi_ = dpi;
    currentFontSizeDip_ = config_.fontSizeDip;
    currentFormat_ = config_.displayFormat;

    const RenderResult result = renderer_.RenderToLayeredWindow(
        hwnd_,
        CurrentIconKind(),
        BuildDisplayText(),
        config_.fontSizeDip,
        currentDpi_,
        currentIsLight_,
        nullptr
    );
    if (result.success) {
        widthPx_ = result.widthPx;
        heightPx_ = result.heightPx;
    }
}

void OverlayWindow::UpdatePosition(bool forceTopmost) {
    RefreshActiveMonitor(false);
    if (!activeMonitor_.hMonitor) {
        return;
    }

    const UINT dpi = activeMonitor_.dpi > 0 ? activeMonitor_.dpi : 96;
    if (dpi != currentDpi_ || config_.fontSizeDip != currentFontSizeDip_ || config_.displayFormat != currentFormat_) {
        RefreshContent(true);
    }

    const int gapPx = MulDiv(kDefaultGapDip, static_cast<int>(currentDpi_), 96);
    const int xOffsetPx = MulDiv(config_.xOffsetDip, static_cast<int>(currentDpi_), 96);
    const int yOffsetPx = MulDiv(config_.yOffsetDip, static_cast<int>(currentDpi_), 96);

    int x = 0;
    int y = 0;
    if (activeMonitor_.isVerticalTaskbar) {
        const int taskbarWidth = static_cast<int>(activeMonitor_.rcTaskbar.right - activeMonitor_.rcTaskbar.left);
        const int defaultX = static_cast<int>(activeMonitor_.rcTaskbar.left) + (taskbarWidth - widthPx_) / 2;
        const int monMinX = static_cast<int>(activeMonitor_.rcMonitor.left);
        const int monMaxX = std::max(monMinX, static_cast<int>(activeMonitor_.rcMonitor.right) - widthPx_);
        x = std::clamp(defaultX + xOffsetPx, monMinX, monMaxX);

        const int defaultY = activeMonitor_.bottomAnchorPx - gapPx - heightPx_;
        const int minY = static_cast<int>(activeMonitor_.rcTaskbar.top);
        const int maxY = std::max(minY, static_cast<int>(activeMonitor_.rcTaskbar.bottom) - heightPx_);
        y = std::clamp(defaultY + yOffsetPx, minY, maxY);
    } else {
        const int defaultX = activeMonitor_.rightAnchorPx - gapPx - widthPx_;
        const int rawX = defaultX + xOffsetPx;
        const int minX = static_cast<int>(activeMonitor_.rcTaskbar.left);
        const int maxX = std::max(minX, static_cast<int>(activeMonitor_.rcTaskbar.right) - widthPx_);
        x = std::clamp(rawX, minX, maxX);

        const int taskbarHeight = static_cast<int>(activeMonitor_.rcTaskbar.bottom - activeMonitor_.rcTaskbar.top);
        const int defaultY = static_cast<int>(activeMonitor_.rcTaskbar.top) + (taskbarHeight - heightPx_) / 2;
        int minY = static_cast<int>(activeMonitor_.rcTaskbar.top);
        int maxY = static_cast<int>(activeMonitor_.rcTaskbar.bottom) - heightPx_;
        if (minY > maxY) {
            // Windows 10 작은 작업표시줄(30 DIP) + 큰 글꼴(18~20px) 조합에서도 화면 밖으로 밀리지 않도록 보정
            minY = std::max<int>(activeMonitor_.rcMonitor.top, maxY);
            maxY = std::min<int>(activeMonitor_.rcMonitor.bottom - heightPx_, static_cast<int>(activeMonitor_.rcTaskbar.top));
            if (minY > maxY) {
                const int monMaxY = std::max<int>(activeMonitor_.rcMonitor.top, activeMonitor_.rcMonitor.bottom - heightPx_);
                minY = maxY = std::clamp(defaultY, static_cast<int>(activeMonitor_.rcMonitor.top), monMaxY);
            }
        }
        y = std::clamp(defaultY + yOffsetPx, minY, maxY);
    }

    const bool posChanged = !hasPlaced_ || (x != lastX_) || (y != lastY_);
    const bool needsRestore = NeedsZOrderOrVisibilityRestore(activeMonitor_.hTaskbar);

    if (posChanged || forceTopmost || needsRestore) {
        const UINT swpFlags = ShouldHideOverlay() ? SWP_NOACTIVATE : (SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetWindowPos(
            hwnd_,
            HWND_TOPMOST,
            x,
            y,
            widthPx_,
            heightPx_,
            swpFlags
        );
        lastX_ = x;
        lastY_ = y;
        hasPlaced_ = true;
    }
}

void OverlayWindow::ShowContextMenu(POINT screenPt) {
    HideHoverPopup();
    popupManager_.HideDetail();
    const std::vector<ContextMenuItem> items = {
        { kCmdToggleVisible, L"오버레이 표시", !userHidden_, false },
        { kCmdToggleDetail,  L"상세 예보",     false,        false },
        { kCmdRefreshNow,    L"지금 새로고침", false,        false },
        { kCmdOpenSettings,  L"설정...",       false,        false },
        { kCmdOffsetReset,   L"위치 이동 초기화", false,     false },
        { 0,                 L"",              false,        true  },
        { kCmdExit,          L"종료",          false,        false }
    };

    RECT menuMonRect = activeMonitor_.rcMonitor;
    UINT menuDpi = currentDpi_ > 0 ? currentDpi_ : 96;
    HMONITOR ptMon = MonitorFromPoint(screenPt, MONITOR_DEFAULTTONEAREST);
    if (ptMon) {
        MONITORINFO mi = {};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(ptMon, &mi)) {
            menuMonRect = mi.rcMonitor;
        }
        UINT dpiX = 96, dpiY = 96;
        if (SUCCEEDED(GetDpiForMonitor(ptMon, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX > 0) {
            menuDpi = dpiX;
        }
    }

    contextMenu_.Show(items, screenPt, menuMonRect, currentIsLightApp_, menuDpi);
}

void OverlayWindow::ShowTrayContextMenu(POINT screenPt) {
    ShowContextMenu(screenPt);
}

void OverlayWindow::AddOrUpdateTrayIcon() {
    if (!hwnd_) {
        return;
    }

    const UINT iconSize = static_cast<UINT>(GetSystemMetricsForDpi(SM_CXSMICON, currentDpi_ > 0 ? currentDpi_ : 96));
    HICON newIcon = renderer_.CreateTrayWeatherIcon(iconSize > 0 ? iconSize : 16, CurrentIconKind(), currentIsLight_);
    if (newIcon) {
        if (trayIcon_) {
            DestroyIcon(trayIcon_);
        }
        trayIcon_ = newIcon;
    }

    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = kWmTrayCallback;
    nid.hIcon = trayIcon_ ? trayIcon_ : LoadIconW(nullptr, IDI_APPLICATION);
    const std::wstring tip = BuildTrayTooltip();
    wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);

    if (!trayIconAdded_) {
        if (Shell_NotifyIconW(NIM_ADD, &nid)) {
            trayIconAdded_ = true;
        } else {
            trayIconAdded_ = (Shell_NotifyIconW(NIM_MODIFY, &nid) != FALSE);
        }
    } else {
        if (!Shell_NotifyIconW(NIM_MODIFY, &nid)) {
            trayIconAdded_ = (Shell_NotifyIconW(NIM_ADD, &nid) != FALSE);
        }
    }
}

void OverlayWindow::RemoveTrayIcon() {
    if (!trayIconAdded_ || !hwnd_) {
        return;
    }
    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayIconId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    trayIconAdded_ = false;
}

void OverlayWindow::ToggleOverlayVisibility() {
    userHidden_ = !userHidden_;
    if (userHidden_) {
        popupManager_.HideHover();
        ShowWindow(hwnd_, SW_HIDE);
    } else {
        RefreshActiveMonitor(true);
        RefreshContent(true);
        EvaluateAutoVisibility();
        if (!ShouldHideOverlay()) {
            UpdatePosition(true);
            ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        }
    }
}

PopupRenderContext OverlayWindow::BuildPopupContext() const {
    PopupRenderContext ctx;
    ctx.locationName = config_.locationName;
    ctx.weather = weather_;
    ctx.usingKmaKey = !config_.kmaApiKey.empty();
    ctx.isLightTheme = currentIsLightApp_;
    ctx.dpi = currentDpi_ > 0 ? currentDpi_ : 96;
    return ctx;
}

void OverlayWindow::ShowHoverPopup() {
    if (!hwnd_ || !config_.enableHoverPopup || ShouldHideOverlay() || popupManager_.IsDetailVisible()) {
        return;
    }
    RECT rcOverlay = {};
    if (!GetWindowRect(hwnd_, &rcOverlay)) {
        return;
    }
    popupManager_.ShowHover(BuildPopupContext(), rcOverlay, activeMonitor_.rcMonitor);
    if (popupManager_.IsHoverVisible()) {
        SetTimer(hwnd_, kTimerHoverGuard, kHoverGuardIntervalMs, nullptr);
    }
}

void OverlayWindow::HideHoverPopup() {
    KillTimer(hwnd_, kTimerHoverGuard);
    popupManager_.HideHover();
}

void OverlayWindow::ToggleDetailPopup() {
    if (!hwnd_) {
        return;
    }
    if (popupManager_.IsDetailVisible()) {
        popupManager_.HideDetail();
        return;
    }
    if (userHidden_) {
        userHidden_ = false;
        RefreshActiveMonitor(true);
        RefreshContent(true);
        EvaluateAutoVisibility();
        if (!ShouldHideOverlay()) {
            UpdatePosition(true);
            ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
        }
    }
    if (ShouldHideOverlay()) {
        return;
    }
    RECT rcOverlay = {};
    if (!GetWindowRect(hwnd_, &rcOverlay)) {
        return;
    }
    if (hoverTimerArmed_) {
        KillTimer(hwnd_, kTimerHoverDelay);
        hoverTimerArmed_ = false;
    }
    KillTimer(hwnd_, kTimerHoverGuard);
    popupManager_.ShowDetail(BuildPopupContext(), rcOverlay, activeMonitor_.rcMonitor);
}

void OverlayWindow::RefreshOpenPopups() {
    if (!hwnd_) {
        return;
    }
    RECT rcOverlay = {};
    if (GetWindowRect(hwnd_, &rcOverlay)) {
        popupManager_.RefreshOpenPopups(BuildPopupContext(), rcOverlay, activeMonitor_.rcMonitor);
    }
}

void OverlayWindow::RefreshNow() {
    RefreshContent(true);
    if (!ShouldHideOverlay()) {
        UpdatePosition(true);
    }
    AddOrUpdateTrayIcon();
    StartWeatherFetch(true);
}

void OverlayWindow::AdjustXOffset(int deltaDip) {
    const PositionRangeDip range = QueryPositionRanges();
    config_.xOffsetDip = std::clamp(config_.xOffsetDip + deltaDip, range.minX, range.maxX);
    config_.Save();
    UpdatePosition(true);
}

void OverlayWindow::ResetPositionOffsets() {
    config_.xOffsetDip = 0;
    config_.yOffsetDip = 0;
    config_.Save();
    UpdatePosition(true);
}

void OverlayWindow::ScheduleTaskbarRecovery() {
    recoveryTicksLeft_ = kRecoveryMaxTicks;
    RefreshActiveMonitor(true);
    UpdatePosition(true);
    SetTimer(hwnd_, kTimerRecovery, kRecoveryIntervalMs, nullptr);
}

void OverlayWindow::ScheduleForegroundCheck() {
    SetTimer(hwnd_, kTimerForegroundCheck, kForegroundCheckDelayMs, nullptr);
}

bool OverlayWindow::IsWindowAbove(HWND target, HWND reference) {
    if (!target || !reference || target == reference) {
        return false;
    }

    HWND cur = GetWindow(reference, GW_HWNDPREV);
    int steps = 0;
    while (cur != nullptr && steps < 500) {
        if (cur == target) {
            return true;
        }
        cur = GetWindow(cur, GW_HWNDPREV);
        ++steps;
    }
    return false;
}

bool OverlayWindow::ComputeFullscreenShouldHide() const {
    if (!config_.hideOnFullscreen && !config_.hideOnOtherMonitorFullscreen) {
        return false;
    }

    HWND fg = GetForegroundWindow();
    if (!fg || fg == hwnd_ || fg == GetDesktopWindow() || fg == GetShellWindow()) {
        return false;
    }

    DWORD fgPid = 0;
    GetWindowThreadProcessId(fg, &fgPid);
    if (fgPid == GetCurrentProcessId()) {
        return false;
    }

    if (!IsWindowVisible(fg) || IsIconic(fg)) {
        return false;
    }

    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(fg, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) {
        return false;
    }

    wchar_t className[64] = {};
    if (GetClassNameW(fg, className, static_cast<int>(std::size(className))) > 0) {
        if (wcscmp(className, L"Progman") == 0 ||
            wcscmp(className, L"WorkerW") == 0 ||
            wcscmp(className, L"Shell_TrayWnd") == 0 ||
            wcscmp(className, L"Shell_SecondaryTrayWnd") == 0) {
            return false;
        }
    }

    // 제목 표시줄이 있는 일반 최대화 창은 전체화면 앱이 아님
    const LONG_PTR style = GetWindowLongPtrW(fg, GWL_STYLE);
    if ((style & (WS_MAXIMIZE | WS_CAPTION)) == (WS_MAXIMIZE | WS_CAPTION)) {
        return false;
    }

    HMONITOR hFgMon = MonitorFromWindow(fg, MONITOR_DEFAULTTONULL);
    if (!hFgMon) {
        return false;
    }
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(hFgMon, &mi)) {
        return false;
    }

    RECT rcBounds = {};
    if (FAILED(DwmGetWindowAttribute(fg, DWMWA_EXTENDED_FRAME_BOUNDS, &rcBounds, sizeof(rcBounds)))) {
        if (!GetWindowRect(fg, &rcBounds)) {
            return false;
        }
    }

    const bool coversMonitor =
        rcBounds.left <= mi.rcMonitor.left &&
        rcBounds.top <= mi.rcMonitor.top &&
        rcBounds.right >= mi.rcMonitor.right &&
        rcBounds.bottom >= mi.rcMonitor.bottom;
    if (!coversMonitor) {
        return false;
    }

    if (config_.hideOnOtherMonitorFullscreen) {
        return true;
    }

    return (activeMonitor_.hMonitor != nullptr) && (hFgMon == activeMonitor_.hMonitor);
}

bool OverlayWindow::ComputeTaskbarAutoHidden(bool& outAutoHideEnabled) const {
    outAutoHideEnabled = false;

    APPBARDATA abd = {};
    abd.cbSize = sizeof(abd);
    const UINT_PTR state = SHAppBarMessage(ABM_GETSTATE, &abd);
    outAutoHideEnabled = (state & ABS_AUTOHIDE) != 0;
    if (!outAutoHideEnabled) {
        return false;
    }

    if (dragging_ || contextMenu_.IsVisible()) {
        return false;
    }

    HWND hTb = activeMonitor_.hTaskbar;
    if (!hTb || !IsWindow(hTb) || !IsWindowVisible(hTb)) {
        return true;
    }

    RECT rawTb = {};
    if (!GetWindowRect(hTb, &rawTb)) {
        return true;
    }

    RECT inter = {};
    if (!IntersectRect(&inter, &rawTb, &activeMonitor_.rcMonitor)) {
        return true;
    }

    const LONG fullW = activeMonitor_.rcTaskbar.right - activeMonitor_.rcTaskbar.left;
    const LONG fullH = activeMonitor_.rcTaskbar.bottom - activeMonitor_.rcTaskbar.top;
    const bool isHorizontal = (fullW >= fullH);
    const LONG minVisibleThickness = std::max<LONG>(12, (isHorizontal ? fullH : fullW) / 2);

    const LONG visibleThickness = isHorizontal ? (inter.bottom - inter.top) : (inter.right - inter.left);
    if (visibleThickness < minVisibleThickness) {
        return true;
    }

    RECT rgnBox = {};
    const int rgnType = GetWindowRgnBox(hTb, &rgnBox);
    if (rgnType == NULLREGION) {
        return true;
    }
    if (rgnType != ERROR) {
        const LONG rgnThickness = isHorizontal ? (rgnBox.bottom - rgnBox.top) : (rgnBox.right - rgnBox.left);
        if (rgnThickness < minVisibleThickness) {
            return true;
        }
    }

    // Windows 11 XAML 작업표시줄은 HWND 사각형을 유지한 채 클릭 투과로 슬라이드 숨김 처리되는 경우를 함께 검사
    RECT ownRect = {};
    const bool hasOwnRect = hwnd_ && IsWindowVisible(hwnd_) && GetWindowRect(hwnd_, &ownRect);

    const std::array<POINT, 3> probePts = isHorizontal
        ? std::array<POINT, 3>{ {
            { inter.left + 8, (inter.top + inter.bottom) / 2 },
            { (inter.left + inter.right) / 2, (inter.top + inter.bottom) / 2 },
            { inter.right - 8, (inter.top + inter.bottom) / 2 }
        } }
        : std::array<POINT, 3>{ {
            { (inter.left + inter.right) / 2, inter.top + 8 },
            { (inter.left + inter.right) / 2, (inter.top + inter.bottom) / 2 },
            { (inter.left + inter.right) / 2, inter.bottom - 8 }
        } };

    int tested = 0;
    for (const POINT& pt : probePts) {
        if (hasOwnRect && PtInRect(&ownRect, pt)) {
            continue;
        }
        ++tested;
        HWND hit = WindowFromPoint(pt);
        if (hit && (hit == hTb || GetAncestor(hit, GA_ROOT) == hTb)) {
            return false;
        }
    }

    return tested > 0;
}

void OverlayWindow::EvaluateAutoVisibility() {
    if (!hwnd_) {
        return;
    }

    RefreshActiveMonitor(false);

    const bool prevHidden = ShouldHideOverlay();
    fullscreenHidden_ = ComputeFullscreenShouldHide();

    bool autoHideEnabled = false;
    taskbarAutoHidden_ = ComputeTaskbarAutoHidden(autoHideEnabled);

    if (autoHideEnabled && !autoHideTimerArmed_) {
        SetTimer(hwnd_, kTimerAutoHideTrack, kAutoHideTrackIntervalMs, nullptr);
        autoHideTimerArmed_ = true;
    } else if (!autoHideEnabled && autoHideTimerArmed_) {
        KillTimer(hwnd_, kTimerAutoHideTrack);
        autoHideTimerArmed_ = false;
    }

    const bool nextHidden = ShouldHideOverlay();
    if (nextHidden && !prevHidden) {
        if (hoverTimerArmed_) {
            KillTimer(hwnd_, kTimerHoverDelay);
            hoverTimerArmed_ = false;
        }
        HideHoverPopup();
        if (fullscreenHidden_) {
            popupManager_.HideDetail();
        }
        ShowWindow(hwnd_, SW_HIDE);
    } else if (!nextHidden && prevHidden) {
        RefreshContent(false);
        UpdatePosition(true);
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    }
}

bool OverlayWindow::NeedsZOrderOrVisibilityRestore(HWND hTaskbar) const {
    if (!hwnd_ || ShouldHideOverlay()) {
        return false;
    }

    if (!IsWindowVisible(hwnd_)) {
        return true;
    }

    if ((GetWindowLongW(hwnd_, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0) {
        return true;
    }

    if (hTaskbar && IsWindowAbove(hTaskbar, hwnd_)) {
        return true;
    }

    return false;
}

bool OverlayWindow::QueryIsLightTaskbar() {
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LSTATUS status = RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"SystemUsesLightTheme",
        RRF_RT_REG_DWORD,
        nullptr,
        &value,
        &size
    );
    if (status != ERROR_SUCCESS) {
        return false;
    }
    return value != 0;
}

bool OverlayWindow::ResolveIsLightAppTheme() const {
    if (config_.appThemeOverride == L"light") return true;
    if (config_.appThemeOverride == L"dark") return false;
    return QueryIsLightAppTheme();
}

bool OverlayWindow::QueryIsLightAppTheme() {
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LSTATUS status = RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",
        RRF_RT_REG_DWORD,
        nullptr,
        &value,
        &size
    );
    if (status != ERROR_SUCCESS) {
        return false;
    }
    return value != 0;
}
