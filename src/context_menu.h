#pragma once

#include "renderer.h"

#include <windows.h>

#include <vector>

class ContextMenuPopup {
public:
    explicit ContextMenuPopup(OverlayRenderer& renderer);
    ~ContextMenuPopup();

    ContextMenuPopup(const ContextMenuPopup&) = delete;
    ContextMenuPopup& operator=(const ContextMenuPopup&) = delete;

    bool Initialize(HINSTANCE hInstance, HWND ownerHwnd);
    void Show(
        const std::vector<ContextMenuItem>& items,
        POINT screenPt,
        const RECT& monitorRect,
        bool isLightTheme,
        UINT dpi
    );
    void Hide();
    bool IsVisible() const { return visible_; }
    void UpdateTheme(bool isLightTheme);
    HWND GetHwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void Render();
    int HitTestIndex(int clientX, int clientY) const;
    void SelectIndex(int index);
    void MoveKeyboardSelection(int delta);
    void InstallHooks();
    void RemoveHooks();

    OverlayRenderer& renderer_;
    HWND ownerHwnd_ = nullptr;
    HWND hwnd_ = nullptr;

    std::vector<ContextMenuItem> items_;
    bool visible_ = false;
    bool isLightTheme_ = false;
    UINT dpi_ = 96;
    POINT screenPos_ = {};
    int hoveredIndex_ = -1;
    bool trackingLeave_ = false;

    HHOOK mouseHook_ = nullptr;
    HHOOK keyboardHook_ = nullptr;
};
