#pragma once

#include "weather_model.h"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <string>
#include <vector>

struct RenderResult {
    bool success = false;
    int widthPx = 0;
    int heightPx = 0;
};

struct ContextMenuItem {
    UINT commandId = 0;
    std::wstring label;
    bool checked = false;
    bool separator = false;
};

struct PopupRenderContext {
    std::wstring locationName;
    WeatherData weather;
    bool usingKmaKey = false;
    bool isLightTheme = false;
    UINT dpi = 96;
};

class OverlayRenderer {
public:
    OverlayRenderer() = default;
    ~OverlayRenderer();

    OverlayRenderer(const OverlayRenderer&) = delete;
    OverlayRenderer& operator=(const OverlayRenderer&) = delete;

    bool Initialize();
    RenderResult RenderToLayeredWindow(
        HWND hwnd,
        WeatherIconKind iconKind,
        const std::wstring& text,
        int fontSizeDip,
        UINT dpi,
        bool isLightTaskbar,
        POINT* optionalScreenPos
    );
    HICON CreateTrayWeatherIcon(UINT sizePx, WeatherIconKind iconKind, bool isLightTaskbar);

    RenderResult RenderHoverPopup(HWND hwnd, const PopupRenderContext& ctx, POINT screenPos);
    RenderResult RenderDetailPopup(HWND hwnd, const PopupRenderContext& ctx, POINT screenPos);
    SIZE MeasureHoverPopupPx(UINT dpi) const;
    SIZE MeasureDetailPopupPx(UINT dpi) const;

    SIZE MeasureContextMenuPx(const std::vector<ContextMenuItem>& items, UINT dpi) const;
    RenderResult RenderContextMenu(
        HWND hwnd,
        const std::vector<ContextMenuItem>& items,
        int hoveredIndex,
        bool isLightTheme,
        UINT dpi,
        POINT screenPos
    );

    void ReleasePopupSurface();

    ID2D1Factory* GetD2DFactory() const { return d2dFactory_.Get(); }
    IDWriteFactory* GetDWriteFactory() const { return dwriteFactory_.Get(); }

private:
    bool EnsureTextFormat(int fontSizeDip);
    bool EnsurePopupTextFormats();
    bool EnsureSurface(int widthPx, int heightPx);
    void ReleaseSurface();
    bool EnsurePopupSurface(int widthPx, int heightPx);

    void DrawWeatherIcon(const D2D1_RECT_F& iconRect, WeatherIconKind iconKind, bool isLightTaskbar);
    void DrawSunGlyph(float cx, float cy, float size, ID2D1SolidColorBrush* brush);
    void DrawMoonGlyph(float cx, float cy, float radius, ID2D1SolidColorBrush* brush);
    void DrawCloudGlyph(const D2D1_RECT_F& box, ID2D1SolidColorBrush* brush);
    void DrawLightningGlyph(const D2D1_RECT_F& box, ID2D1SolidColorBrush* brush);

    void DrawCardFrame(float widthDip, float heightDip, float marginDip, bool isLightTheme);
    void DrawPopupText(
        const std::wstring& text,
        const D2D1_RECT_F& rect,
        IDWriteTextFormat* format,
        const D2D1_COLOR_F& color,
        DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING
    );

    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> renderTarget_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> textFormat_;
    int cachedFontSizeDip_ = 0;

    // 팝업용 캐시 텍스트 포맷 (지연 생성, 재사용)
    Microsoft::WRL::ComPtr<IDWriteTextFormat> popupTempFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> popupTitleFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> popupBodyFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> popupSmallFormat_;

    HDC memDC_ = nullptr;
    HBITMAP dibBitmap_ = nullptr;
    HGDIOBJ oldBitmap_ = nullptr;
    void* dibBits_ = nullptr;
    int surfaceWidth_ = 0;
    int surfaceHeight_ = 0;

    HDC popupMemDC_ = nullptr;
    HBITMAP popupDibBitmap_ = nullptr;
    HGDIOBJ popupOldBitmap_ = nullptr;
    void* popupDibBits_ = nullptr;
    int popupSurfaceWidth_ = 0;
    int popupSurfaceHeight_ = 0;
};
