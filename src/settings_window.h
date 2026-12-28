#pragma once

#include "config.h"
#include "monitor_manager.h"
#include "weather_model.h"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <functional>
#include <string>
#include <vector>

struct PositionRangeDip {
    int minX = -1000;
    int maxX = 400;
    int minY = -12;
    int maxY = 12;
};

class OverlayRenderer;

class SettingsWindow {
public:
    enum class Category : int {
        Location = 0,
        Display = 1,
        Behavior = 2,
        About = 3
    };

    using PreviewCallback = std::function<void()>;
    using RangeQueryCallback = std::function<PositionRangeDip()>;
    using WeatherRefreshCallback = std::function<void()>;
    using ThemeQueryCallback = std::function<bool()>;

    SettingsWindow(
        AppConfig& config,
        OverlayRenderer& renderer,
        PreviewCallback onPreviewChanged,
        RangeQueryCallback onQueryRanges,
        WeatherRefreshCallback onWeatherRefreshNeeded,
        ThemeQueryCallback onQueryLightTheme
    );
    ~SettingsWindow();

    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    void Open(HINSTANCE hInstance, HWND ownerHwnd);
    void Close(bool saveChanges);
    void OnThemeChanged(bool isLightTheme);
    HWND GetHwnd() const { return hwnd_; }
    bool IsOpen() const { return hwnd_ != nullptr; }
    bool HandleDialogEnterKey();
    bool HandleDialogSpecialKey(WPARAM vkCode);
    void SelectCategory(Category cat);

private:
    enum class ControlId : int {
        None = 0,
        NavLocation,
        NavDisplay,
        NavBehavior,
        NavAbout,

        // Location tab
        BtnSearch,
        ComboCandidate,
        BtnCoordsToggle,
        BtnCoordApply,
        BtnKmaIssueLink,
        BtnKmaTest,

        // Display tab
        ComboMonitor,
        SliderX,
        SliderY,
        SliderFont,
        ValueX,
        ValueY,
        FmtFull,
        FmtCompact,
        FmtMinimal,

        // Behavior tab
        Ref5,
        Ref10,
        Ref15,
        Ref30,
        Ref60,
        ChkAutoStart,
        ChkHideFullscreen,
        ChkHideFullscreenOther,
        ChkHoverPopup,

        // About tab
        BtnOpenDataFolder,

        // Footer
        BtnResetDefaults,
        BtnCancel,
        BtnSave,

        // Dropdown overlay item base
        DropdownItemBase = 1000
    };

    struct HitRect {
        ControlId id = ControlId::None;
        D2D1_RECT_F rect = {};
        int extra = 0;
    };

    enum class ActiveDropdown {
        None,
        Candidate,
        Monitor
    };

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    bool EnsureRenderResources();
    void ReleaseRenderResources();
    void EnsureSurface(int widthPx, int heightPx);
    void ReleaseSurface();
    void CreateEditControls();
    void UpdateEditStylesAndColors();
    void PositionEditControls();
    void ApplyWindowThemeAttributes();

    void PopulateMonitors();
    void UpdatePositionRanges();
    void UpdateLocationStatus();
    void ResetDefaults();
    void ApplyPreview();

    void TriggerLocationSearch();
    void HandleGeocodingComplete();
    void ApplyManualCoordinates();
    void TriggerKmaTest();
    void HandleKmaTestComplete();
    void OpenKmaPortalLink();
    void OpenDataFolder();

    void Render();
    void DrawSidebar(float clientH);
    void DrawFooter(float clientW, float clientH);
    void DrawLocationTab();
    void DrawDisplayTab();
    void DrawBehaviorTab();
    void DrawAboutTab();
    void DrawActiveDropdown();

    void DrawCard(const D2D1_RECT_F& rect, const std::wstring& title, const std::wstring& subtitle);
    void DrawButton(const D2D1_RECT_F& rect, const std::wstring& label, ControlId id, bool primary = false, bool disabled = false);
    void DrawLinkButton(const D2D1_RECT_F& rect, const std::wstring& label, ControlId id);
    void DrawSegmentedPill(const D2D1_RECT_F& rect, const std::wstring& label, ControlId id, bool selected);
    void DrawCheckboxRow(const D2D1_RECT_F& rect, const std::wstring& label, const std::wstring& desc, ControlId id, bool checked);
    void DrawInputBox(const D2D1_RECT_F& rect, HWND editHwnd);
    void DrawDropdownBox(const D2D1_RECT_F& rect, const std::wstring& text, ControlId id, bool opened);
    void DrawSliderRow(float x, float y, float w, const std::wstring& label, const std::wstring& valueText, int minVal, int maxVal, int curVal, bool tickZero, ControlId id);
    void DrawTextLine(const std::wstring& text, const D2D1_RECT_F& rect, IDWriteTextFormat* fmt, const D2D1_COLOR_F& color, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING);
    void DrawMiniSunIcon(float cx, float cy, float size);

    ControlId HitTest(float xDip, float yDip, int& outExtra) const;
    void BeginSliderDrag(ControlId sliderId, float xDip);
    void UpdateSliderFromCursor(ControlId sliderId, float xDip);
    void BeginInlineDipEdit(ControlId target);
    void CommitInlineDipEdit();
    void CancelInlineDipEdit();
    void HandleClick(ControlId id, int extra);
    int S(int dip) const;

    AppConfig& config_;
    AppConfig originalConfig_;
    OverlayRenderer& renderer_;
    PreviewCallback onPreviewChanged_;
    RangeQueryCallback onQueryRanges_;
    WeatherRefreshCallback onWeatherRefreshNeeded_;
    ThemeQueryCallback onQueryLightTheme_;

    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    bool isLightTheme_ = false;
    bool savedOnClose_ = false;

    Category activeCategory_ = Category::Location;
    ActiveDropdown activeDropdown_ = ActiveDropdown::None;
    D2D1_RECT_F dropdownAnchorRect_ = {};
    int dropdownHovered_ = -1;

    ControlId hoveredId_ = ControlId::None;
    ControlId draggingSlider_ = ControlId::None;
    D2D1_RECT_F trackSliderX_ = {};
    D2D1_RECT_F trackSliderY_ = {};
    D2D1_RECT_F trackSliderFont_ = {};
    D2D1_RECT_F valueRectX_ = {};
    D2D1_RECT_F valueRectY_ = {};
    float lastDragCursorXDip_ = 0.0f;
    float dragValueAccum_ = 0.0f;
    bool trackingLeave_ = false;

    ControlId editingDipTarget_ = ControlId::None;
    bool inlineEditClosing_ = false;

    bool coordsExpanded_ = false;
    bool searchingLocation_ = false;
    bool testingKma_ = false;

    // 편집 중인 위치/기상청 상태
    bool pendingLocationConfigured_ = false;
    std::wstring pendingLocationName_;
    double pendingLatitude_ = 37.57;
    double pendingLongitude_ = 126.98;
    std::wstring locationStatusText_;
    std::wstring kmaStatusText_;
    int selectedCandidateIdx_ = -1;

    std::vector<GeocodingCandidate> candidates_;
    std::vector<MonitorEntry> monitors_;
    std::vector<std::wstring> monitorComboIds_;
    PositionRangeDip posRange_;

    std::vector<HitRect> hitRects_;

    // Direct2D / GDI 리소스 (WM_DESTROY에서 모두 해제)
    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> rt_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtBrand_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtCardTitle_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtBody_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtBodyBold_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtSmall_;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> roundStroke_;

    HDC memDC_ = nullptr;
    HBITMAP dib_ = nullptr;
    HGDIOBJ oldBmp_ = nullptr;
    void* dibBits_ = nullptr;
    int surfW_ = 0;
    int surfH_ = 0;

    HFONT editFont_ = nullptr;
    HBRUSH inputBgBrush_ = nullptr;

    // 한글 IME 및 비밀번호 마스킹을 위한 무테두리 EDIT 컨트롤
    HWND editLocation_ = nullptr;
    HWND editLat_ = nullptr;
    HWND editLon_ = nullptr;
    HWND editCoordName_ = nullptr;
    HWND editKmaKey_ = nullptr;
    HWND editInlineDip_ = nullptr;
};
