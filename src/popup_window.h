#pragma once

#include "renderer.h"

#include <windows.h>

class PopupManager {
public:
    explicit PopupManager(OverlayRenderer& renderer);
    ~PopupManager();

    PopupManager(const PopupManager&) = delete;
    PopupManager& operator=(const PopupManager&) = delete;

    bool Initialize(HINSTANCE hInstance, HWND overlayHwnd);

    void ShowHover(const PopupRenderContext& ctx, const RECT& anchorOverlayRect, const RECT& monitorRect);
    void HideHover();
    bool IsHoverVisible() const { return hoverVisible_; }

    void ShowDetail(const PopupRenderContext& ctx, const RECT& anchorOverlayRect, const RECT& monitorRect);
    void HideDetail();
    bool IsDetailVisible() const { return detailVisible_; }

    void RefreshOpenPopups(const PopupRenderContext& ctx, const RECT& anchorOverlayRect, const RECT& monitorRect);
    void HideAll();

    HWND GetHoverHwnd() const { return hoverHwnd_; }
    HWND GetDetailHwnd() const { return detailHwnd_; }

private:
    static LRESULT CALLBACK HoverWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK DetailWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK LowLevelMouseProc(int nCode, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam);

    void InstallDismissHooks();
    void RemoveDismissHooks();
    static POINT ComputePopupPos(const RECT& anchorRect, const RECT& monitorRect, SIZE popupSize, UINT dpi);

    OverlayRenderer& renderer_;
    HWND overlayHwnd_ = nullptr;
    HWND hoverHwnd_ = nullptr;
    HWND detailHwnd_ = nullptr;

    bool hoverVisible_ = false;
    bool detailVisible_ = false;
    RECT lastAnchorRect_ = {};

    HHOOK mouseHook_ = nullptr;
    HHOOK keyboardHook_ = nullptr;
};
