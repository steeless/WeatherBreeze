#include "popup_window.h"

#include <algorithm>

namespace {

constexpr wchar_t kHoverClassName[] = L"WeatherBreezeHoverPopupWnd";
constexpr wchar_t kDetailClassName[] = L"WeatherBreezeDetailPopupWnd";
constexpr UINT kWmDismissDetail = WM_APP + 20;

PopupManager* g_popupInstance = nullptr;

} // namespace

PopupManager::PopupManager(OverlayRenderer& renderer)
    : renderer_(renderer) {}

PopupManager::~PopupManager() {
    HideAll();
    if (hoverHwnd_) {
        DestroyWindow(hoverHwnd_);
        hoverHwnd_ = nullptr;
    }
    if (detailHwnd_) {
        DestroyWindow(detailHwnd_);
        detailHwnd_ = nullptr;
    }
    if (g_popupInstance == this) {
        g_popupInstance = nullptr;
    }
}

bool PopupManager::Initialize(HINSTANCE hInstance, HWND overlayHwnd) {
    overlayHwnd_ = overlayHwnd;
    g_popupInstance = this;

    WNDCLASSEXW wcHover = {};
    wcHover.cbSize = sizeof(wcHover);
    wcHover.lpfnWndProc = HoverWndProc;
    wcHover.hInstance = hInstance;
    wcHover.lpszClassName = kHoverClassName;
    if (!RegisterClassExW(&wcHover) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    WNDCLASSEXW wcDetail = {};
    wcDetail.cbSize = sizeof(wcDetail);
    wcDetail.lpfnWndProc = DetailWndProc;
    wcDetail.hInstance = hInstance;
    wcDetail.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wcDetail.lpszClassName = kDetailClassName;
    if (!RegisterClassExW(&wcDetail) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    // 호버 요약 팝업: WS_EX_TRANSPARENT로 클릭 완전히 통과 (표시 전용)
    hoverHwnd_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
        kHoverClassName,
        L"WeatherBreezeSummary",
        WS_POPUP,
        0, 0, 100, 100,
        nullptr, nullptr, hInstance, this
    );

    // 상세 예보 팝업: 포커스를 뺏지 않으면서 카드 내부 클릭은 통과시키지 않음
    detailHwnd_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
        kDetailClassName,
        L"WeatherBreezeForecast",
        WS_POPUP,
        0, 0, 100, 100,
        nullptr, nullptr, hInstance, this
    );

    return hoverHwnd_ != nullptr && detailHwnd_ != nullptr;
}

POINT PopupManager::ComputePopupPos(const RECT& anchorRect, const RECT& monitorRect, SIZE popupSize, UINT dpi) {
    const int gapPx = MulDiv(6, static_cast<int>(dpi > 0 ? dpi : 96), 96);
    const int marginPx = MulDiv(8, static_cast<int>(dpi > 0 ? dpi : 96), 96);

    const int anchorCenterX = (anchorRect.left + anchorRect.right) / 2;
    int x = anchorCenterX - (popupSize.cx / 2);
    int y = anchorRect.top - gapPx - popupSize.cy;

    // 작업표시줄이 화면 상단에 있는 경우 등 위 공간이 부족하면 오버레이 아래쪽으로 배치
    if (y < monitorRect.top + marginPx) {
        y = anchorRect.bottom + gapPx;
    }

    const int minX = static_cast<int>(monitorRect.left) + marginPx;
    const int maxX = std::max<int>(minX, static_cast<int>(monitorRect.right) - static_cast<int>(popupSize.cx) - marginPx);
    x = std::clamp(x, minX, maxX);

    const int minY = static_cast<int>(monitorRect.top) + marginPx;
    const int maxY = std::max<int>(minY, static_cast<int>(monitorRect.bottom) - static_cast<int>(popupSize.cy) - marginPx);
    y = std::clamp(y, minY, maxY);

    return { x, y };
}

void PopupManager::ShowHover(const PopupRenderContext& ctx, const RECT& anchorOverlayRect, const RECT& monitorRect) {
    if (!hoverHwnd_ || detailVisible_) {
        return;
    }

    lastAnchorRect_ = anchorOverlayRect;
    const SIZE sz = renderer_.MeasureHoverPopupPx(ctx.dpi);
    const POINT pos = ComputePopupPos(anchorOverlayRect, monitorRect, sz, ctx.dpi);

    const RenderResult res = renderer_.RenderHoverPopup(hoverHwnd_, ctx, pos);
    if (!res.success) {
        return;
    }

    SetWindowPos(hoverHwnd_, HWND_TOPMOST, pos.x, pos.y, res.widthPx, res.heightPx, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    hoverVisible_ = true;
}

void PopupManager::HideHover() {
    if (!hoverVisible_) {
        return;
    }
    hoverVisible_ = false;
    if (hoverHwnd_) {
        ShowWindow(hoverHwnd_, SW_HIDE);
    }
    if (!detailVisible_) {
        renderer_.ReleasePopupSurface();
    }
}

void PopupManager::ShowDetail(const PopupRenderContext& ctx, const RECT& anchorOverlayRect, const RECT& monitorRect) {
    if (!detailHwnd_) {
        return;
    }

    HideHover();
    lastAnchorRect_ = anchorOverlayRect;
    const SIZE sz = renderer_.MeasureDetailPopupPx(ctx.dpi);
    const POINT pos = ComputePopupPos(anchorOverlayRect, monitorRect, sz, ctx.dpi);

    const RenderResult res = renderer_.RenderDetailPopup(detailHwnd_, ctx, pos);
    if (!res.success) {
        return;
    }

    SetWindowPos(detailHwnd_, HWND_TOPMOST, pos.x, pos.y, res.widthPx, res.heightPx, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    detailVisible_ = true;
    InstallDismissHooks();
}

void PopupManager::HideDetail() {
    if (!detailVisible_) {
        return;
    }
    detailVisible_ = false;
    RemoveDismissHooks();
    if (detailHwnd_) {
        ShowWindow(detailHwnd_, SW_HIDE);
    }
    if (!hoverVisible_) {
        renderer_.ReleasePopupSurface();
    }
}

void PopupManager::RefreshOpenPopups(const PopupRenderContext& ctx, const RECT& anchorOverlayRect, const RECT& monitorRect) {
    if (detailVisible_) {
        ShowDetail(ctx, anchorOverlayRect, monitorRect);
    } else if (hoverVisible_) {
        ShowHover(ctx, anchorOverlayRect, monitorRect);
    }
}

void PopupManager::HideAll() {
    HideHover();
    HideDetail();
    renderer_.ReleasePopupSurface();
}

void PopupManager::InstallDismissHooks() {
    if (!mouseHook_) {
        mouseHook_ = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, GetModuleHandleW(nullptr), 0);
    }
    if (!keyboardHook_) {
        keyboardHook_ = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
    }
}

void PopupManager::RemoveDismissHooks() {
    if (mouseHook_) {
        UnhookWindowsHookEx(mouseHook_);
        mouseHook_ = nullptr;
    }
    if (keyboardHook_) {
        UnhookWindowsHookEx(keyboardHook_);
        keyboardHook_ = nullptr;
    }
}

LRESULT CALLBACK PopupManager::HoverWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK PopupManager::DetailWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    PopupManager* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<PopupManager*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<PopupManager*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }
    if (msg == kWmDismissDetail && self) {
        self->HideDetail();
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK PopupManager::LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && g_popupInstance && g_popupInstance->detailVisible_) {
        if (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN || wParam == WM_MBUTTONDOWN) {
            const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
            const POINT pt = ms->pt;

            RECT rcDetail = {};
            const bool inDetail = g_popupInstance->detailHwnd_ &&
                GetWindowRect(g_popupInstance->detailHwnd_, &rcDetail) &&
                PtInRect(&rcDetail, pt);

            // 오버레이 자체를 클릭한 경우 OverlayWindow::WM_LBUTTONUP의 토글에 맡겨 이중 토글 방지
            RECT rcOverlay = {};
            const bool inOverlay = g_popupInstance->overlayHwnd_ &&
                GetWindowRect(g_popupInstance->overlayHwnd_, &rcOverlay) &&
                PtInRect(&rcOverlay, pt);

            if (!inDetail && !(wParam == WM_LBUTTONDOWN && inOverlay)) {
                PostMessageW(g_popupInstance->detailHwnd_, kWmDismissDetail, 0, 0);
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK PopupManager::LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && g_popupInstance && g_popupInstance->detailVisible_) {
        if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
            const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
            if (kb->vkCode == VK_ESCAPE) {
                PostMessageW(g_popupInstance->detailHwnd_, kWmDismissDetail, 0, 0);
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}
