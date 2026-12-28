#include "context_menu.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>

namespace {

constexpr wchar_t kMenuClassName[] = L"WeatherBreezeContextMenuWnd";
constexpr UINT kWmDismissMenu = WM_APP + 30;

constexpr float kMenuMarginDip = 5.0f;
constexpr float kMenuPadYDip = 6.0f;
constexpr float kMenuItemHDip = 32.0f;
constexpr float kMenuSepHDip = 11.0f;

ContextMenuPopup* g_menuInstance = nullptr;

} // namespace

ContextMenuPopup::ContextMenuPopup(OverlayRenderer& renderer)
    : renderer_(renderer) {}

ContextMenuPopup::~ContextMenuPopup() {
    Hide();
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (g_menuInstance == this) {
        g_menuInstance = nullptr;
    }
}

bool ContextMenuPopup::Initialize(HINSTANCE hInstance, HWND ownerHwnd) {
    ownerHwnd_ = ownerHwnd;
    g_menuInstance = this;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kMenuClassName;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    hwnd_ = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
        kMenuClassName,
        L"WeatherBreezeMenu",
        WS_POPUP,
        0, 0, 100, 100,
        nullptr, nullptr, hInstance, this
    );
    return hwnd_ != nullptr;
}

void ContextMenuPopup::Show(
    const std::vector<ContextMenuItem>& items,
    POINT screenPt,
    const RECT& monitorRect,
    bool isLightTheme,
    UINT dpi
) {
    if (!hwnd_ || items.empty()) {
        return;
    }

    items_ = items;
    isLightTheme_ = isLightTheme;
    dpi_ = (dpi > 0) ? dpi : 96;
    hoveredIndex_ = -1;
    trackingLeave_ = false;

    const SIZE sz = renderer_.MeasureContextMenuPx(items_, dpi_);
    const int marginPx = MulDiv(8, static_cast<int>(dpi_), 96);

    int x = screenPt.x;
    int y = screenPt.y - sz.cy; // 작업표시줄/트레이 위쪽으로 열기
    if (y < monitorRect.top + marginPx) {
        y = screenPt.y;
    }

    const int minX = static_cast<int>(monitorRect.left) + marginPx;
    const int maxX = std::max<int>(minX, static_cast<int>(monitorRect.right) - static_cast<int>(sz.cx) - marginPx);
    const int minY = static_cast<int>(monitorRect.top) + marginPx;
    const int maxY = std::max<int>(minY, static_cast<int>(monitorRect.bottom) - static_cast<int>(sz.cy) - marginPx);
    screenPos_.x = std::clamp(x, minX, maxX);
    screenPos_.y = std::clamp(y, minY, maxY);

    visible_ = true;
    Render();
    SetWindowPos(hwnd_, HWND_TOPMOST, screenPos_.x, screenPos_.y, sz.cx, sz.cy, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InstallHooks();
}

void ContextMenuPopup::Hide() {
    if (!visible_) {
        return;
    }
    visible_ = false;
    hoveredIndex_ = -1;
    trackingLeave_ = false;
    RemoveHooks();
    if (hwnd_) {
        ShowWindow(hwnd_, SW_HIDE);
    }
    renderer_.ReleasePopupSurface();
}

void ContextMenuPopup::UpdateTheme(bool isLightTheme) {
    if (isLightTheme_ == isLightTheme) {
        return;
    }
    isLightTheme_ = isLightTheme;
    if (visible_) {
        Render();
    }
}

void ContextMenuPopup::Render() {
    if (!visible_ || !hwnd_) {
        return;
    }
    renderer_.RenderContextMenu(hwnd_, items_, hoveredIndex_, isLightTheme_, dpi_, screenPos_);
}

int ContextMenuPopup::HitTestIndex(int, int clientY) const {
    const float scale = static_cast<float>(dpi_ > 0 ? dpi_ : 96) / 96.0f;
    const float yDip = static_cast<float>(clientY) / scale;
    float curY = kMenuMarginDip + kMenuPadYDip;

    for (size_t i = 0; i < items_.size(); ++i) {
        const float h = items_[i].separator ? kMenuSepHDip : kMenuItemHDip;
        if (yDip >= curY && yDip < curY + h) {
            return items_[i].separator ? -1 : static_cast<int>(i);
        }
        curY += h;
    }
    return -1;
}

void ContextMenuPopup::SelectIndex(int index) {
    if (index < 0 || index >= static_cast<int>(items_.size())) {
        return;
    }
    const auto& item = items_[static_cast<size_t>(index)];
    if (item.separator || item.commandId == 0) {
        return;
    }
    const UINT cmd = item.commandId;
    HWND owner = ownerHwnd_;
    Hide();
    if (owner && IsWindow(owner)) {
        PostMessageW(owner, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);
    }
}

void ContextMenuPopup::MoveKeyboardSelection(int delta) {
    if (items_.empty()) {
        return;
    }
    int idx = hoveredIndex_;
    for (size_t tries = 0; tries < items_.size(); ++tries) {
        if (idx < 0) {
            idx = (delta >= 0) ? 0 : static_cast<int>(items_.size()) - 1;
        } else {
            idx = (idx + delta + static_cast<int>(items_.size())) % static_cast<int>(items_.size());
        }
        if (!items_[static_cast<size_t>(idx)].separator) {
            hoveredIndex_ = idx;
            Render();
            return;
        }
    }
}

void ContextMenuPopup::InstallHooks() {
    if (!mouseHook_) {
        mouseHook_ = SetWindowsHookExW(WH_MOUSE_LL, LowLevelMouseProc, GetModuleHandleW(nullptr), 0);
    }
    if (!keyboardHook_) {
        keyboardHook_ = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, GetModuleHandleW(nullptr), 0);
    }
}

void ContextMenuPopup::RemoveHooks() {
    if (mouseHook_) {
        UnhookWindowsHookEx(mouseHook_);
        mouseHook_ = nullptr;
    }
    if (keyboardHook_) {
        UnhookWindowsHookEx(keyboardHook_);
        keyboardHook_ = nullptr;
    }
}

LRESULT CALLBACK ContextMenuPopup::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ContextMenuPopup* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<ContextMenuPopup*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<ContextMenuPopup*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT ContextMenuPopup::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case kWmDismissMenu:
        Hide();
        return 0;

    case WM_MOUSEMOVE: {
        if (!trackingLeave_) {
            TRACKMOUSEEVENT tme = {};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd_;
            if (TrackMouseEvent(&tme)) {
                trackingLeave_ = true;
            }
        }
        const int nextHover = HitTestIndex(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        if (nextHover != hoveredIndex_) {
            hoveredIndex_ = nextHover;
            Render();
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        trackingLeave_ = false;
        if (hoveredIndex_ != -1) {
            hoveredIndex_ = -1;
            Render();
        }
        return 0;

    case WM_LBUTTONUP:
    case WM_RBUTTONUP: {
        const int hit = HitTestIndex(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        if (hit >= 0) {
            SelectIndex(hit);
        }
        return 0;
    }

    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

LRESULT CALLBACK ContextMenuPopup::LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && g_menuInstance && g_menuInstance->visible_) {
        if (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN || wParam == WM_MBUTTONDOWN) {
            const auto* ms = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
            RECT rc = {};
            const bool inside = g_menuInstance->hwnd_ &&
                GetWindowRect(g_menuInstance->hwnd_, &rc) &&
                PtInRect(&rc, ms->pt);
            if (!inside) {
                PostMessageW(g_menuInstance->hwnd_, kWmDismissMenu, 0, 0);
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

LRESULT CALLBACK ContextMenuPopup::LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && g_menuInstance && g_menuInstance->visible_) {
        if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
            const auto* kb = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
            if (kb->vkCode == VK_ESCAPE) {
                PostMessageW(g_menuInstance->hwnd_, kWmDismissMenu, 0, 0);
                return 1;
            }
            if (kb->vkCode == VK_DOWN) {
                g_menuInstance->MoveKeyboardSelection(1);
                return 1;
            }
            if (kb->vkCode == VK_UP) {
                g_menuInstance->MoveKeyboardSelection(-1);
                return 1;
            }
            if (kb->vkCode == VK_RETURN && g_menuInstance->hoveredIndex_ >= 0) {
                g_menuInstance->SelectIndex(g_menuInstance->hoveredIndex_);
                return 1;
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}
