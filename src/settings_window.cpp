#include "settings_window.h"

#include "renderer.h"
#include "resource.h"
#include "weather_service.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <numbers>

namespace {

constexpr wchar_t kSettingsClassName[] = L"WeatherBreezeArgusSettingsWnd";

constexpr UINT kWmGeocodingDone = WM_APP + 10;
constexpr UINT kWmKmaTestDone = WM_APP + 11;

constexpr float kClientWidthDip = 720.0f;
constexpr float kClientHeightDip = 628.0f;
constexpr float kSidebarWidthDip = 168.0f;
constexpr float kFooterHeightDip = 56.0f;
constexpr float kContentPadDip = 18.0f;

constexpr wchar_t kKmaPortalUrl[] = L"https://www.data.go.kr/data/15084084/openapi.do";
constexpr float kKmaCardHeightDip = 244.0f;
constexpr float kKmaInputOffsetYDip = 178.0f;

constexpr int kRefreshChoices[] = { 5, 10, 15, 30, 60 };

struct ThemePalette {
    D2D1_COLOR_F bg;
    D2D1_COLOR_F sidebar;
    D2D1_COLOR_F footer;
    D2D1_COLOR_F divider;
    D2D1_COLOR_F cardFill;
    D2D1_COLOR_F cardBorder;
    D2D1_COLOR_F inputFill;
    D2D1_COLOR_F inputBorder;
    D2D1_COLOR_F btnSecFill;
    D2D1_COLOR_F btnSecHover;
    D2D1_COLOR_F btnSecBorder;
    D2D1_COLOR_F accent;
    D2D1_COLOR_F accentHover;
    D2D1_COLOR_F accentSoft;
    D2D1_COLOR_F textPrimary;
    D2D1_COLOR_F textMuted;
    D2D1_COLOR_F textStatus;
    D2D1_COLOR_F navHover;
    D2D1_COLOR_F trackBg;
    D2D1_COLOR_F dropdownBg;
    COLORREF editBgRef;
    COLORREF editTextRef;
};

ThemePalette GetPalette(bool isLight) {
    if (isLight) {
        return {
            D2D1::ColorF(0xF3F5F8, 1.0f), // bg
            D2D1::ColorF(0xECEFF4, 1.0f), // sidebar
            D2D1::ColorF(0xECEFF4, 1.0f), // footer
            D2D1::ColorF(0xD8DEE8, 1.0f), // divider
            D2D1::ColorF(0xFFFFFF, 1.0f), // cardFill
            D2D1::ColorF(0xDFE4EC, 1.0f), // cardBorder
            D2D1::ColorF(0xF7F9FC, 1.0f), // inputFill
            D2D1::ColorF(0xC9D1DE, 1.0f), // inputBorder
            D2D1::ColorF(0xF1F4F9, 1.0f), // btnSecFill
            D2D1::ColorF(0xE4E9F2, 1.0f), // btnSecHover
            D2D1::ColorF(0xCFD6E2, 1.0f), // btnSecBorder
            D2D1::ColorF(0x2563EB, 1.0f), // accent
            D2D1::ColorF(0x1D4ED8, 1.0f), // accentHover
            D2D1::ColorF(0x2563EB, 0.12f),// accentSoft
            D2D1::ColorF(0x16191F, 1.0f), // textPrimary
            D2D1::ColorF(0x5F6B7C, 1.0f), // textMuted
            D2D1::ColorF(0x1D4ED8, 1.0f), // textStatus
            D2D1::ColorF(0x000000, 0.05f),// navHover
            D2D1::ColorF(0xD6DCE6, 1.0f), // trackBg
            D2D1::ColorF(0xFFFFFF, 1.0f), // dropdownBg
            RGB(0xF7, 0xF9, 0xFC),
            RGB(0x16, 0x19, 0x1F)
        };
    }
    return {
        D2D1::ColorF(0x131519, 1.0f), // bg
        D2D1::ColorF(0x171A20, 1.0f), // sidebar
        D2D1::ColorF(0x171A20, 1.0f), // footer
        D2D1::ColorF(0x262A33, 1.0f), // divider
        D2D1::ColorF(0x1C2027, 1.0f), // cardFill
        D2D1::ColorF(0x2A303C, 1.0f), // cardBorder
        D2D1::ColorF(0x121418, 1.0f), // inputFill
        D2D1::ColorF(0x323946, 1.0f), // inputBorder
        D2D1::ColorF(0x252A34, 1.0f), // btnSecFill
        D2D1::ColorF(0x2F3643, 1.0f), // btnSecHover
        D2D1::ColorF(0x363E4D, 1.0f), // btnSecBorder
        D2D1::ColorF(0x3B82F6, 1.0f), // accent
        D2D1::ColorF(0x2563EB, 1.0f), // accentHover
        D2D1::ColorF(0x3B82F6, 0.16f),// accentSoft
        D2D1::ColorF(0xF3F5F8, 1.0f), // textPrimary
        D2D1::ColorF(0x949EAE, 1.0f), // textMuted
        D2D1::ColorF(0x60A5FA, 1.0f), // textStatus
        D2D1::ColorF(0xFFFFFF, 0.06f),// navHover
        D2D1::ColorF(0x2E3542, 1.0f), // trackBg
        D2D1::ColorF(0x20252E, 1.0f), // dropdownBg
        RGB(0x12, 0x14, 0x18),
        RGB(0xF3, 0xF5, 0xF8)
    };
}

std::wstring GetControlText(HWND hwnd) {
    if (!hwnd) return {};
    const int len = GetWindowTextLengthW(hwnd);
    if (len <= 0) return {};
    std::wstring buf(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(hwnd, buf.data(), len + 1);
    buf.resize(static_cast<size_t>(len));
    return buf;
}

std::wstring FormatCoord(double value) {
    wchar_t buf[32] = {};
    swprintf_s(buf, L"%.4f", value);
    return buf;
}

bool ParseDoubleStrict(const std::wstring& s, double& out) {
    if (s.empty()) return false;
    wchar_t* endPtr = nullptr;
    const double v = std::wcstod(s.c_str(), &endPtr);
    if (endPtr == s.c_str() || !std::isfinite(v)) return false;
    while (*endPtr == L' ' || *endPtr == L'\t') ++endPtr;
    if (*endPtr != L'\0') return false;
    out = v;
    return true;
}

bool PointInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

} // namespace

SettingsWindow::SettingsWindow(
    AppConfig& config,
    OverlayRenderer& renderer,
    PreviewCallback onPreviewChanged,
    RangeQueryCallback onQueryRanges,
    WeatherRefreshCallback onWeatherRefreshNeeded,
    ThemeQueryCallback onQueryLightTheme
)
    : config_(config),
      renderer_(renderer),
      onPreviewChanged_(std::move(onPreviewChanged)),
      onQueryRanges_(std::move(onQueryRanges)),
      onWeatherRefreshNeeded_(std::move(onWeatherRefreshNeeded)),
      onQueryLightTheme_(std::move(onQueryLightTheme)) {}

SettingsWindow::~SettingsWindow() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    ReleaseRenderResources();
}

int SettingsWindow::S(int dip) const {
    return MulDiv(dip, static_cast<int>(dpi_), 96);
}

void SettingsWindow::SelectCategory(Category cat) {
    if (activeCategory_ == cat) {
        return;
    }
    if (editingDipTarget_ != ControlId::None) {
        CommitInlineDipEdit();
    }
    activeCategory_ = cat;
    activeDropdown_ = ActiveDropdown::None;
    dropdownHovered_ = -1;
    hoveredId_ = ControlId::None;
    PositionEditControls();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool SettingsWindow::HandleDialogSpecialKey(WPARAM vkCode) {
    if (!hwnd_) {
        return false;
    }
    if (editingDipTarget_ != ControlId::None) {
        if (vkCode == VK_RETURN) {
            CommitInlineDipEdit();
            return true;
        }
        if (vkCode == VK_ESCAPE) {
            CancelInlineDipEdit();
            return true;
        }
    }
    if (vkCode == VK_RETURN) {
        return HandleDialogEnterKey();
    }
    return false;
}

bool SettingsWindow::HandleDialogEnterKey() {
    if (!hwnd_) {
        return false;
    }
    HWND focus = GetFocus();
    if (focus == editLocation_) {
        TriggerLocationSearch();
        return true;
    }
    if (focus == editLat_ || focus == editLon_ || focus == editCoordName_) {
        ApplyManualCoordinates();
        return true;
    }
    if (focus == editKmaKey_) {
        TriggerKmaTest();
        return true;
    }
    return false;
}

void SettingsWindow::Open(HINSTANCE hInstance, HWND) {
    POINT cursorPt = {};
    GetCursorPos(&cursorPt);
    HMONITOR hMon = MonitorFromPoint(cursorPt, MONITOR_DEFAULTTONEAREST);

    UINT targetDpi = GetDpiForSystem();
    UINT dpiX = 96, dpiY = 96;
    if (hMon && SUCCEEDED(GetDpiForMonitor(hMon, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX > 0) {
        targetDpi = dpiX;
    }

    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    const bool hasMonInfo = hMon && GetMonitorInfoW(hMon, &mi);

    if (hwnd_) {
        if (hasMonInfo) {
            RECT wr = {};
            GetWindowRect(hwnd_, &wr);
            const int winW = wr.right - wr.left;
            const int winH = wr.bottom - wr.top;
            const int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - winW) / 2;
            const int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - winH) / 2;
            SetWindowPos(hwnd_, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
        }
        SetForegroundWindow(hwnd_);
        return;
    }

    originalConfig_ = config_;
    pendingLocationConfigured_ = config_.locationConfigured;
    pendingLocationName_ = config_.locationName;
    pendingLatitude_ = config_.latitude;
    pendingLongitude_ = config_.longitude;
    activeCategory_ = Category::Location;
    activeDropdown_ = ActiveDropdown::None;
    coordsExpanded_ = false;
    searchingLocation_ = false;
    testingKma_ = false;
    savedOnClose_ = false;
    selectedCandidateIdx_ = -1;
    candidates_.clear();
    isLightTheme_ = onQueryLightTheme_ ? onQueryLightTheme_() : false;

    kmaStatusText_ = config_.kmaApiKey.empty()
        ? L"미입력 (Open-Meteo 날씨 상태 사용)"
        : L"인증키 저장됨 (DPAPI 암호화 — 상태/아이콘 교체)";
    UpdateLocationStatus();

    dpi_ = targetDpi;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kSettingsClassName;

    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return;
    }

    constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    constexpr DWORD kExStyle = 0;

    RECT wr = { 0, 0, S(static_cast<int>(kClientWidthDip)), S(static_cast<int>(kClientHeightDip)) };
    AdjustWindowRectExForDpi(&wr, kStyle, FALSE, kExStyle, dpi_);
    const int winW = wr.right - wr.left;
    const int winH = wr.bottom - wr.top;

    int startX = CW_USEDEFAULT;
    int startY = CW_USEDEFAULT;
    if (hasMonInfo) {
        startX = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - winW) / 2;
        startY = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - winH) / 2;
    }

    hwnd_ = CreateWindowExW(
        kExStyle,
        kSettingsClassName,
        L"WeatherBreeze 설정",
        kStyle,
        startX, startY, winW, winH,
        nullptr, nullptr, hInstance, this
    );

    if (hwnd_) {
        ApplyWindowThemeAttributes();
        ShowWindow(hwnd_, SW_SHOW);
        UpdateWindow(hwnd_);
        SetForegroundWindow(hwnd_);
    }
}

void SettingsWindow::Close(bool saveChanges) {
    if (!hwnd_) {
        return;
    }

    if (saveChanges) {
        const std::wstring typedKmaKey = GetControlText(editKmaKey_);
        const bool weatherSourceChanged =
            (pendingLatitude_ != originalConfig_.latitude) ||
            (pendingLongitude_ != originalConfig_.longitude) ||
            (pendingLocationName_ != originalConfig_.locationName) ||
            (pendingLocationConfigured_ != originalConfig_.locationConfigured);
        const bool kmaKeyChanged = (typedKmaKey != originalConfig_.kmaApiKey);

        config_.locationConfigured = pendingLocationConfigured_;
        config_.locationName = pendingLocationName_;
        config_.latitude = pendingLatitude_;
        config_.longitude = pendingLongitude_;
        config_.kmaApiKey = typedKmaKey;

        config_.Save();
        savedOnClose_ = true;
        if (onPreviewChanged_) {
            onPreviewChanged_();
        }
        if ((weatherSourceChanged || kmaKeyChanged) && onWeatherRefreshNeeded_) {
            onWeatherRefreshNeeded_();
        }
    } else {
        config_ = originalConfig_;
        savedOnClose_ = true;
        if (onPreviewChanged_) {
            onPreviewChanged_();
        }
    }

    DestroyWindow(hwnd_);
}

void SettingsWindow::OnThemeChanged(bool isLightTheme) {
    if (isLightTheme_ == isLightTheme) {
        return;
    }
    isLightTheme_ = isLightTheme;
    if (hwnd_) {
        ApplyWindowThemeAttributes();
        UpdateEditStylesAndColors();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::ApplyWindowThemeAttributes() {
    if (!hwnd_) return;
    const BOOL darkMode = isLightTheme_ ? FALSE : TRUE;
    // Windows 10 20H1+ 및 Windows 11은 속성 20, Windows 10 1809~1909는 속성 19 사용
    if (FAILED(DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &darkMode, sizeof(darkMode)))) {
        DwmSetWindowAttribute(hwnd_, 19, &darkMode, sizeof(darkMode));
    }
    const DWORD cornerPref = 2; // DWMWCP_ROUND (Windows 11 전용 — Windows 10에서는 무시됨)
    DwmSetWindowAttribute(hwnd_, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &cornerPref, sizeof(cornerPref));
}

bool SettingsWindow::EnsureRenderResources() {
    if (rt_ && fmtBrand_ && fmtCardTitle_ && fmtBody_ && fmtBodyBold_ && fmtSmall_) {
        return true;
    }
    ID2D1Factory* d2d = renderer_.GetD2DFactory();
    IDWriteFactory* dw = renderer_.GetDWriteFactory();
    if (!d2d || !dw) {
        return false;
    }

    if (!rt_) {
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            static_cast<float>(dpi_),
            static_cast<float>(dpi_),
            D2D1_RENDER_TARGET_USAGE_NONE,
            D2D1_FEATURE_LEVEL_DEFAULT
        );
        if (FAILED(d2d->CreateDCRenderTarget(&props, rt_.ReleaseAndGetAddressOf()))) {
            return false;
        }
        rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    }

    auto makeFmt = [&](float sizeDip, DWRITE_FONT_WEIGHT weight, Microsoft::WRL::ComPtr<IDWriteTextFormat>& out) {
        if (out) return true;
        if (FAILED(dw->CreateTextFormat(L"Malgun Gothic", nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, sizeDip, L"ko-KR", out.ReleaseAndGetAddressOf()))) {
            return false;
        }
        out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        return true;
    };

    if (!roundStroke_) {
        D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND
        );
        d2d->CreateStrokeStyle(&sp, nullptr, 0, roundStroke_.ReleaseAndGetAddressOf());
    }

    return makeFmt(14.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, fmtBrand_) &&
           makeFmt(13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, fmtCardTitle_) &&
           makeFmt(12.0f, DWRITE_FONT_WEIGHT_NORMAL, fmtBody_) &&
           makeFmt(12.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, fmtBodyBold_) &&
           makeFmt(10.8f, DWRITE_FONT_WEIGHT_NORMAL, fmtSmall_);
}

void SettingsWindow::ReleaseRenderResources() {
    ReleaseSurface();
    roundStroke_.Reset();
    fmtSmall_.Reset();
    fmtBodyBold_.Reset();
    fmtBody_.Reset();
    fmtCardTitle_.Reset();
    fmtBrand_.Reset();
    rt_.Reset();
    if (inputBgBrush_) {
        DeleteObject(inputBgBrush_);
        inputBgBrush_ = nullptr;
    }
    if (editFont_) {
        DeleteObject(editFont_);
        editFont_ = nullptr;
    }
}

void SettingsWindow::EnsureSurface(int widthPx, int heightPx) {
    if (widthPx <= 0 || heightPx <= 0) return;
    if (memDC_ && dib_ && surfW_ == widthPx && surfH_ == heightPx) return;
    ReleaseSurface();

    HDC sc = GetDC(nullptr);
    memDC_ = CreateCompatibleDC(sc);
    ReleaseDC(nullptr, sc);
    if (!memDC_) return;

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = widthPx;
    bmi.bmiHeader.biHeight = -heightPx;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    dib_ = CreateDIBSection(memDC_, &bmi, DIB_RGB_COLORS, &dibBits_, nullptr, 0);
    if (!dib_ || !dibBits_) {
        ReleaseSurface();
        return;
    }
    oldBmp_ = SelectObject(memDC_, dib_);
    surfW_ = widthPx;
    surfH_ = heightPx;
}

void SettingsWindow::ReleaseSurface() {
    if (memDC_ && oldBmp_) {
        SelectObject(memDC_, oldBmp_);
        oldBmp_ = nullptr;
    }
    if (dib_) {
        DeleteObject(dib_);
        dib_ = nullptr;
    }
    if (memDC_) {
        DeleteDC(memDC_);
        memDC_ = nullptr;
    }
    dibBits_ = nullptr;
    surfW_ = 0;
    surfH_ = 0;
}

void SettingsWindow::CreateEditControls() {
    editFont_ = CreateFontW(
        -MulDiv(9, static_cast<int>(dpi_), 72),
        0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
        L"Malgun Gothic"
    );

    auto makeEdit = [&](DWORD extraStyle, const std::wstring& text) {
        HWND e = CreateWindowExW(
            0, L"EDIT", text.c_str(),
            WS_CHILD | ES_AUTOHSCROLL | WS_TABSTOP | extraStyle,
            0, 0, 10, 10,
            hwnd_, nullptr, GetModuleHandleW(nullptr), nullptr
        );
        if (e && editFont_) {
            SendMessageW(e, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), TRUE);
        }
        return e;
    };

    editLocation_ = makeEdit(0, pendingLocationName_);
    editLat_ = makeEdit(0, FormatCoord(pendingLatitude_));
    editLon_ = makeEdit(0, FormatCoord(pendingLongitude_));
    editCoordName_ = makeEdit(0, pendingLocationName_);
    editKmaKey_ = makeEdit(ES_PASSWORD, config_.kmaApiKey);
    editInlineDip_ = makeEdit(ES_RIGHT, L"");

    UpdateEditStylesAndColors();
    PositionEditControls();
}

void SettingsWindow::UpdateEditStylesAndColors() {
    if (inputBgBrush_) {
        DeleteObject(inputBgBrush_);
        inputBgBrush_ = nullptr;
    }
    const ThemePalette pal = GetPalette(isLightTheme_);
    inputBgBrush_ = CreateSolidBrush(pal.editBgRef);

    for (HWND e : { editLocation_, editLat_, editLon_, editCoordName_, editKmaKey_, editInlineDip_ }) {
        if (e) {
            InvalidateRect(e, nullptr, TRUE);
        }
    }
}

void SettingsWindow::PositionEditControls() {
    const bool showLoc = (activeCategory_ == Category::Location);
    const bool showCoords = showLoc && coordsExpanded_;
    const float x = kSidebarWidthDip + kContentPadDip + 16.0f;
    const float innerW = kClientWidthDip - kSidebarWidthDip - kContentPadDip * 2.0f - 32.0f;

    auto place = [&](HWND e, bool vis, float fx, float fy, float fw, float fh) {
        if (!e) return;
        if (!vis) {
            ShowWindow(e, SW_HIDE);
            return;
        }
        MoveWindow(e, S(static_cast<int>(fx + 9.0f)), S(static_cast<int>(fy + 7.0f)),
                   S(static_cast<int>(fw - 18.0f)), S(static_cast<int>(fh - 14.0f)), TRUE);
        ShowWindow(e, SW_SHOW);
    };

    // Card 1: 동네 검색
    place(editLocation_, showLoc, x, 68.0f, innerW - 86.0f, 32.0f);
    // 고급 좌표 직접 입력
    place(editLat_, showCoords, x + 36.0f, 206.0f, 128.0f, 30.0f);
    place(editLon_, showCoords, x + 212.0f, 206.0f, 128.0f, 30.0f);
    place(editCoordName_, showCoords, x + 64.0f, 244.0f, innerW - 150.0f, 30.0f);
    // Card 2: 기상청 인증키
    const float card1H = coordsExpanded_ ? 276.0f : 170.0f;
    const float kmaCardY = 18.0f + card1H + 14.0f;
    place(editKmaKey_, showLoc, x, kmaCardY + kKmaInputOffsetYDip, innerW - 102.0f, 32.0f);

    if (editInlineDip_) {
        if (activeCategory_ == Category::Display && editingDipTarget_ != ControlId::None) {
            const D2D1_RECT_F vr = (editingDipTarget_ == ControlId::ValueX) ? valueRectX_ : valueRectY_;
            MoveWindow(
                editInlineDip_,
                S(static_cast<int>(vr.left + 6.0f)),
                S(static_cast<int>(vr.top + 5.0f)),
                S(static_cast<int>(vr.right - vr.left - 12.0f)),
                S(static_cast<int>(vr.bottom - vr.top - 10.0f)),
                TRUE
            );
            ShowWindow(editInlineDip_, SW_SHOW);
        } else {
            ShowWindow(editInlineDip_, SW_HIDE);
        }
    }
}

void SettingsWindow::PopulateMonitors() {
    monitors_ = MonitorManager::EnumerateMonitors();
    monitorComboIds_.clear();
    for (const auto& m : monitors_) {
        monitorComboIds_.push_back(m.stableId);
    }
}

void SettingsWindow::UpdatePositionRanges() {
    if (onQueryRanges_) {
        posRange_ = onQueryRanges_();
    }
}

void SettingsWindow::UpdateLocationStatus() {
    if (!pendingLocationConfigured_) {
        locationStatusText_ = L"현재 기본 위치(서울)입니다. 동네를 검색해 저장해 주세요.";
    } else {
        locationStatusText_ = L"선택됨: " + pendingLocationName_ +
            L" (" + FormatCoord(pendingLatitude_) + L", " + FormatCoord(pendingLongitude_) + L")";
    }
}

void SettingsWindow::ResetDefaults() {
    config_.ResetToDefaults();
    pendingLocationConfigured_ = config_.locationConfigured;
    pendingLocationName_ = config_.locationName;
    pendingLatitude_ = config_.latitude;
    pendingLongitude_ = config_.longitude;
    selectedCandidateIdx_ = -1;
    candidates_.clear();

    if (editLocation_) SetWindowTextW(editLocation_, pendingLocationName_.c_str());
    if (editLat_) SetWindowTextW(editLat_, FormatCoord(pendingLatitude_).c_str());
    if (editLon_) SetWindowTextW(editLon_, FormatCoord(pendingLongitude_).c_str());
    if (editCoordName_) SetWindowTextW(editCoordName_, pendingLocationName_.c_str());
    if (editKmaKey_) SetWindowTextW(editKmaKey_, L"");

    kmaStatusText_ = L"미입력 (Open-Meteo 날씨 상태 사용)";
    UpdateLocationStatus();
    ApplyPreview();
    UpdatePositionRanges();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::ApplyPreview() {
    if (onPreviewChanged_) {
        onPreviewChanged_();
    }
}

void SettingsWindow::TriggerLocationSearch() {
    if (searchingLocation_) return;
    const std::wstring query = GetControlText(editLocation_);
    if (query.empty()) {
        locationStatusText_ = L"동네 또는 시·군·구 이름을 입력해 주세요.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    searchingLocation_ = true;
    locationStatusText_ = L"위치 검색 중...";
    activeDropdown_ = ActiveDropdown::None;
    InvalidateRect(hwnd_, nullptr, FALSE);
    WeatherService::StartGeocodingSearchAsync(query, config_.geocodingHostOverride, hwnd_, kWmGeocodingDone);
}

void SettingsWindow::HandleGeocodingComplete() {
    searchingLocation_ = false;
    std::vector<GeocodingCandidate> results;
    bool networkOk = false;
    if (!WeatherService::ConsumeGeocodingResults(results, networkOk)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    candidates_ = std::move(results);
    selectedCandidateIdx_ = -1;

    if (!networkOk) {
        locationStatusText_ = L"검색 요청 실패: 네트워크 연결을 확인해 주세요.";
    } else if (candidates_.empty()) {
        locationStatusText_ = L"검색 결과 없음 — 상위 시·군·구(예: 성남시, 수원시, 서울)로 검색하세요.";
    } else {
        selectedCandidateIdx_ = 0;
        const auto& first = candidates_.front();
        pendingLocationConfigured_ = true;
        pendingLocationName_ = first.name;
        pendingLatitude_ = first.latitude;
        pendingLongitude_ = first.longitude;
        if (editLat_) SetWindowTextW(editLat_, FormatCoord(pendingLatitude_).c_str());
        if (editLon_) SetWindowTextW(editLon_, FormatCoord(pendingLongitude_).c_str());
        if (editCoordName_) SetWindowTextW(editCoordName_, pendingLocationName_.c_str());
        locationStatusText_ = std::to_wstring(candidates_.size()) + L"개 후보 찾음 — " +
            first.name + L" (" + FormatCoord(first.latitude) + L", " + FormatCoord(first.longitude) + L")";
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::ApplyManualCoordinates() {
    double lat = 0.0;
    double lon = 0.0;
    if (!ParseDoubleStrict(GetControlText(editLat_), lat) || !ParseDoubleStrict(GetControlText(editLon_), lon) ||
        lat < -90.0 || lat > 90.0 || lon < -180.0 || lon > 180.0) {
        locationStatusText_ = L"좌표 오류: 위도(-90~90), 경도(-180~180) 숫자를 입력하세요.";
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    std::wstring name = GetControlText(editCoordName_);
    if (name.empty()) {
        name = FormatCoord(lat) + L", " + FormatCoord(lon);
    }
    pendingLocationConfigured_ = true;
    pendingLocationName_ = name;
    pendingLatitude_ = lat;
    pendingLongitude_ = lon;
    if (editLocation_) SetWindowTextW(editLocation_, name.c_str());
    UpdateLocationStatus();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::TriggerKmaTest() {
    if (testingKma_) return;
    testingKma_ = true;
    kmaStatusText_ = L"기상청 연결 테스트 중...";
    InvalidateRect(hwnd_, nullptr, FALSE);
    const std::wstring key = GetControlText(editKmaKey_);
    WeatherService::StartKmaTestAsync(pendingLatitude_, pendingLongitude_, key, config_.kmaHostOverride, hwnd_, kWmKmaTestDone);
}

void SettingsWindow::HandleKmaTestComplete() {
    testingKma_ = false;
    KmaTestResult res;
    if (WeatherService::ConsumeKmaTestResult(res)) {
        kmaStatusText_ = res.message;
    }
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::OpenKmaPortalLink() {
    ShellExecuteW(hwnd_, L"open", kKmaPortalUrl, nullptr, nullptr, SW_SHOWNORMAL);
}

void SettingsWindow::OpenDataFolder() {
    const std::filesystem::path p(config_.iniPath);
    if (p.has_parent_path()) {
        ShellExecuteW(hwnd_, L"open", p.parent_path().wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

LRESULT CALLBACK SettingsWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        PopulateMonitors();
        UpdatePositionRanges();
        CreateEditControls();
        EnsureRenderResources();
        return 0;

    case kWmGeocodingDone:
        HandleGeocodingComplete();
        return 0;

    case kWmKmaTestDone:
        HandleKmaTestComplete();
        return 0;

    case WM_SETTINGCHANGE:
        if (onQueryLightTheme_) {
            OnThemeChanged(onQueryLightTheme_());
        }
        return 0;

    case WM_DISPLAYCHANGE:
        PopulateMonitors();
        UpdatePositionRanges();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;

    case WM_DPICHANGED: {
        const UINT newDpi = HIWORD(wParam);
        if (newDpi > 0 && newDpi != dpi_) {
            dpi_ = newDpi;
            if (editFont_) {
                DeleteObject(editFont_);
                editFont_ = CreateFontW(
                    -MulDiv(9, static_cast<int>(dpi_), 72),
                    0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                    DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                    CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
                    L"Malgun Gothic"
                );
                for (HWND e : { editLocation_, editLat_, editLon_, editCoordName_, editKmaKey_ }) {
                    if (e && editFont_) {
                        SendMessageW(e, WM_SETFONT, reinterpret_cast<WPARAM>(editFont_), TRUE);
                    }
                }
            }
            if (lParam) {
                const auto* suggested = reinterpret_cast<const RECT*>(lParam);
                SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left, suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            PositionEditControls();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        const ThemePalette pal = GetPalette(isLightTheme_);
        SetTextColor(hdc, pal.editTextRef);
        SetBkColor(hdc, pal.editBgRef);
        return reinterpret_cast<LRESULT>(inputBgBrush_);
    }

    case WM_COMMAND:
        if (LOWORD(wParam) == IDCANCEL) {
            if (editingDipTarget_ != ControlId::None) {
                CancelInlineDipEdit();
                return 0;
            }
            Close(false);
            return 0;
        }
        if (LOWORD(wParam) == IDOK) {
            if (!HandleDialogSpecialKey(VK_RETURN)) {
                Close(true);
            }
            return 0;
        }
        if (HIWORD(wParam) == EN_KILLFOCUS && reinterpret_cast<HWND>(lParam) == editInlineDip_) {
            if (!inlineEditClosing_ && editingDipTarget_ != ControlId::None) {
                CommitInlineDipEdit();
            }
            return 0;
        }
        if (HIWORD(wParam) == EN_SETFOCUS || HIWORD(wParam) == EN_KILLFOCUS) {
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        break;

    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT && hoveredId_ == ControlId::BtnKmaIssueLink) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;

    case WM_MOUSEMOVE: {
        if (!trackingLeave_) {
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd_, 0 };
            if (TrackMouseEvent(&tme)) trackingLeave_ = true;
        }
        const float scale = static_cast<float>(dpi_ > 0 ? dpi_ : 96) / 96.0f;
        const float xDip = static_cast<float>(GET_X_LPARAM(lParam)) / scale;
        const float yDip = static_cast<float>(GET_Y_LPARAM(lParam)) / scale;

        if (draggingSlider_ != ControlId::None) {
            UpdateSliderFromCursor(draggingSlider_, xDip);
            return 0;
        }

        int extra = 0;
        const ControlId hit = HitTest(xDip, yDip, extra);
        if (activeDropdown_ != ActiveDropdown::None) {
            const int nextDropHover = (hit == ControlId::DropdownItemBase) ? extra : -1;
            if (nextDropHover != dropdownHovered_) {
                dropdownHovered_ = nextDropHover;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        if (hit != hoveredId_) {
            hoveredId_ = hit;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        trackingLeave_ = false;
        if (hoveredId_ != ControlId::None || dropdownHovered_ != -1) {
            hoveredId_ = ControlId::None;
            dropdownHovered_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;

    case WM_LBUTTONDOWN: {
        const float scale = static_cast<float>(dpi_ > 0 ? dpi_ : 96) / 96.0f;
        const float xDip = static_cast<float>(GET_X_LPARAM(lParam)) / scale;
        const float yDip = static_cast<float>(GET_Y_LPARAM(lParam)) / scale;

        int extra = 0;
        const ControlId hit = HitTest(xDip, yDip, extra);

        if (activeDropdown_ != ActiveDropdown::None) {
            if (hit == ControlId::DropdownItemBase) {
                HandleClick(hit, extra);
            } else {
                activeDropdown_ = ActiveDropdown::None;
                dropdownHovered_ = -1;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }

        if (editingDipTarget_ != ControlId::None) {
            CommitInlineDipEdit();
        }

        if (hit == ControlId::SliderX || hit == ControlId::SliderY || hit == ControlId::SliderFont) {
            draggingSlider_ = hit;
            SetCapture(hwnd_);
            BeginSliderDrag(hit, xDip);
            return 0;
        }

        if (hit != ControlId::None) {
            SetFocus(hwnd_);
            HandleClick(hit, extra);
        } else {
            SetFocus(hwnd_);
        }
        return 0;
    }

    case WM_LBUTTONUP:
        if (draggingSlider_ != ControlId::None) {
            draggingSlider_ = ControlId::None;
            ReleaseCapture();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }
        break;

    case WM_CAPTURECHANGED:
        if (draggingSlider_ != ControlId::None) {
            draggingSlider_ = ControlId::None;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps = {};
        HDC hdc = BeginPaint(hwnd_, &ps);
        Render();
        RECT cr = {};
        GetClientRect(hwnd_, &cr);
        if (memDC_) {
            BitBlt(hdc, 0, 0, cr.right, cr.bottom, memDC_, 0, 0, SRCCOPY);
        }
        EndPaint(hwnd_, &ps);
        return 0;
    }

    case WM_CLOSE:
        Close(false);
        return 0;

    case WM_DESTROY:
        if (!savedOnClose_) {
            config_ = originalConfig_;
            if (onPreviewChanged_) {
                onPreviewChanged_();
            }
        }
        ReleaseRenderResources();
        hwnd_ = nullptr;
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

SettingsWindow::ControlId SettingsWindow::HitTest(float xDip, float yDip, int& outExtra) const {
    outExtra = 0;
    // 역순 검사(드롭다운 오버레이가 가장 나중에 push되어 최우선 히트 테스트)
    for (auto it = hitRects_.rbegin(); it != hitRects_.rend(); ++it) {
        if (PointInRectF(it->rect, xDip, yDip)) {
            outExtra = it->extra;
            return it->id;
        }
    }
    return ControlId::None;
}

void SettingsWindow::BeginSliderDrag(ControlId sliderId, float xDip) {
    lastDragCursorXDip_ = xDip;

    if (sliderId == ControlId::SliderFont) {
        UpdateSliderFromCursor(sliderId, xDip);
        return;
    }

    const bool isX = (sliderId == ControlId::SliderX);
    const D2D1_RECT_F track = isX ? trackSliderX_ : trackSliderY_;
    const float trackW = track.right - track.left;
    if (trackW <= 1.0f) return;

    const int minVal = isX ? posRange_.minX : posRange_.minY;
    const int maxVal = isX ? posRange_.maxX : posRange_.maxY;
    int& curVal = isX ? config_.xOffsetDip : config_.yOffsetDip;
    const float range = static_cast<float>(std::max(1, maxVal - minVal));
    const float tCur = std::clamp(static_cast<float>(curVal - minVal) / range, 0.0f, 1.0f);
    const float thumbX = track.left + tCur * trackW;

    const bool shiftHeld = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (std::fabs(xDip - thumbX) > 14.0f) {
        if (shiftHeld) {
            // Shift + 빈 트랙 클릭: 클릭 방향으로 1 DIP 미세 이동
            const int step = (xDip > thumbX) ? 1 : -1;
            curVal = std::clamp(curVal + step, minVal, maxVal);
        } else {
            // 일반 빈 트랙 클릭: 대략적 위치로 점프 후 이어지는 드래그부터 감쇠 적용
            const float tClick = std::clamp((xDip - track.left) / trackW, 0.0f, 1.0f);
            curVal = minVal + static_cast<int>(std::lround(tClick * range));
        }
        ApplyPreview();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    dragValueAccum_ = static_cast<float>(curVal);
}

void SettingsWindow::UpdateSliderFromCursor(ControlId sliderId, float xDip) {
    if (sliderId == ControlId::SliderFont) {
        const D2D1_RECT_F track = trackSliderFont_;
        const float trackW = track.right - track.left;
        if (trackW <= 1.0f) return;
        const float t = std::clamp((xDip - track.left) / trackW, 0.0f, 1.0f);
        const int nextSize = 10 + static_cast<int>(std::lround(t * 10.0f));
        if (nextSize != config_.fontSizeDip) {
            config_.fontSizeDip = std::clamp(nextSize, 10, 20);
            ApplyPreview();
            UpdatePositionRanges();
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    const bool isX = (sliderId == ControlId::SliderX);
    const int minVal = isX ? posRange_.minX : posRange_.minY;
    const int maxVal = isX ? posRange_.maxX : posRange_.maxY;
    int& curVal = isX ? config_.xOffsetDip : config_.yOffsetDip;

    const float dxDip = xDip - lastDragCursorXDip_;
    lastDragCursorXDip_ = xDip;

    const bool shiftHeld = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    // 감쇠 드래그: 가로는 1:1 (Shift 1/5 = 0.2), 세로는 0.2 (Shift 1/5 = 0.04)
    const float speed = isX ? (shiftHeld ? 0.2f : 1.0f) : (shiftHeld ? 0.04f : 0.2f);
    dragValueAccum_ = std::clamp(
        dragValueAccum_ + dxDip * speed,
        static_cast<float>(minVal),
        static_cast<float>(maxVal)
    );

    const int nextVal = static_cast<int>(std::lround(dragValueAccum_));
    if (nextVal != curVal) {
        curVal = nextVal;
        ApplyPreview();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsWindow::BeginInlineDipEdit(ControlId target) {
    if (!editInlineDip_ || (target != ControlId::ValueX && target != ControlId::ValueY)) {
        return;
    }
    editingDipTarget_ = target;
    inlineEditClosing_ = false;

    const int curVal = (target == ControlId::ValueX) ? config_.xOffsetDip : config_.yOffsetDip;
    const std::wstring text = std::to_wstring(curVal);
    SetWindowTextW(editInlineDip_, text.c_str());

    PositionEditControls();
    SetFocus(editInlineDip_);
    SendMessageW(editInlineDip_, EM_SETSEL, 0, -1);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::CommitInlineDipEdit() {
    if (inlineEditClosing_ || editingDipTarget_ == ControlId::None) {
        return;
    }
    inlineEditClosing_ = true;

    const std::wstring raw = GetControlText(editInlineDip_);
    wchar_t* endPtr = nullptr;
    const long parsed = std::wcstol(raw.c_str(), &endPtr, 10);
    if (endPtr != raw.c_str()) {
        if (editingDipTarget_ == ControlId::ValueX) {
            config_.xOffsetDip = std::clamp(static_cast<int>(parsed), posRange_.minX, posRange_.maxX);
        } else if (editingDipTarget_ == ControlId::ValueY) {
            config_.yOffsetDip = std::clamp(static_cast<int>(parsed), posRange_.minY, posRange_.maxY);
        }
        ApplyPreview();
    }

    editingDipTarget_ = ControlId::None;
    ShowWindow(editInlineDip_, SW_HIDE);
    SetFocus(hwnd_);
    inlineEditClosing_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::CancelInlineDipEdit() {
    if (inlineEditClosing_ || editingDipTarget_ == ControlId::None) {
        return;
    }
    inlineEditClosing_ = true;
    editingDipTarget_ = ControlId::None;
    ShowWindow(editInlineDip_, SW_HIDE);
    SetFocus(hwnd_);
    inlineEditClosing_ = false;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void SettingsWindow::HandleClick(ControlId id, int extra) {
    switch (id) {
    case ControlId::NavLocation: SelectCategory(Category::Location); return;
    case ControlId::NavDisplay:  SelectCategory(Category::Display);  return;
    case ControlId::NavBehavior: SelectCategory(Category::Behavior); return;
    case ControlId::NavAbout:    SelectCategory(Category::About);    return;

    case ControlId::BtnSearch:       TriggerLocationSearch(); return;
    case ControlId::ValueX:          BeginInlineDipEdit(ControlId::ValueX); return;
    case ControlId::ValueY:          BeginInlineDipEdit(ControlId::ValueY); return;
    case ControlId::BtnCoordsToggle:
        coordsExpanded_ = !coordsExpanded_;
        PositionEditControls();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    case ControlId::BtnCoordApply: ApplyManualCoordinates(); return;
    case ControlId::BtnKmaIssueLink: OpenKmaPortalLink(); return;
    case ControlId::BtnKmaTest:    TriggerKmaTest(); return;

    case ControlId::ComboCandidate:
        if (!candidates_.empty()) {
            activeDropdown_ = (activeDropdown_ == ActiveDropdown::Candidate) ? ActiveDropdown::None : ActiveDropdown::Candidate;
            dropdownHovered_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;

    case ControlId::ComboMonitor:
        if (!monitors_.empty()) {
            activeDropdown_ = (activeDropdown_ == ActiveDropdown::Monitor) ? ActiveDropdown::None : ActiveDropdown::Monitor;
            dropdownHovered_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return;

    case ControlId::DropdownItemBase:
        if (activeDropdown_ == ActiveDropdown::Candidate && extra >= 0 && extra < static_cast<int>(candidates_.size())) {
            selectedCandidateIdx_ = extra;
            const auto& c = candidates_[static_cast<size_t>(extra)];
            pendingLocationConfigured_ = true;
            pendingLocationName_ = c.name;
            pendingLatitude_ = c.latitude;
            pendingLongitude_ = c.longitude;
            if (editLat_) SetWindowTextW(editLat_, FormatCoord(pendingLatitude_).c_str());
            if (editLon_) SetWindowTextW(editLon_, FormatCoord(pendingLongitude_).c_str());
            if (editCoordName_) SetWindowTextW(editCoordName_, pendingLocationName_.c_str());
            UpdateLocationStatus();
        } else if (activeDropdown_ == ActiveDropdown::Monitor && extra >= 0 && extra < static_cast<int>(monitorComboIds_.size())) {
            config_.targetMonitorId = monitorComboIds_[static_cast<size_t>(extra)];
            config_.xOffsetDip = 0;
            config_.yOffsetDip = 0;
            ApplyPreview();
            UpdatePositionRanges();
        }
        activeDropdown_ = ActiveDropdown::None;
        dropdownHovered_ = -1;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;

    case ControlId::FmtFull:
    case ControlId::FmtCompact:
    case ControlId::FmtMinimal:
        config_.displayFormat = static_cast<DisplayFormat>(extra);
        ApplyPreview();
        UpdatePositionRanges();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;

    case ControlId::Ref5:
    case ControlId::Ref10:
    case ControlId::Ref15:
    case ControlId::Ref30:
    case ControlId::Ref60:
        config_.refreshMinutes = extra;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;

    case ControlId::ChkAutoStart:
        config_.autoStart = !config_.autoStart;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;

    case ControlId::ChkHideFullscreen:
        config_.hideOnFullscreen = !config_.hideOnFullscreen;
        ApplyPreview();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;

    case ControlId::ChkHideFullscreenOther:
        config_.hideOnOtherMonitorFullscreen = !config_.hideOnOtherMonitorFullscreen;
        ApplyPreview();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;

    case ControlId::ChkHoverPopup:
        config_.enableHoverPopup = !config_.enableHoverPopup;
        ApplyPreview();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;

    case ControlId::BtnOpenDataFolder:
        OpenDataFolder();
        return;

    case ControlId::BtnResetDefaults:
        ResetDefaults();
        return;

    case ControlId::BtnCancel:
        Close(false);
        return;

    case ControlId::BtnSave:
        Close(true);
        return;

    default:
        break;
    }
}

void SettingsWindow::Render() {
    if (!hwnd_ || !EnsureRenderResources()) {
        return;
    }

    RECT cr = {};
    GetClientRect(hwnd_, &cr);
    const int wPx = cr.right - cr.left;
    const int hPx = cr.bottom - cr.top;
    if (wPx <= 0 || hPx <= 0) {
        return;
    }

    EnsureSurface(wPx, hPx);
    if (!memDC_ || !dib_) {
        return;
    }

    RECT bindRect = { 0, 0, wPx, hPx };
    if (FAILED(rt_->BindDC(memDC_, &bindRect))) {
        return;
    }

    const float scale = static_cast<float>(dpi_ > 0 ? dpi_ : 96) / 96.0f;
    const float clientW = static_cast<float>(wPx) / scale;
    const float clientH = static_cast<float>(hPx) / scale;

    hitRects_.clear();
    const ThemePalette pal = GetPalette(isLightTheme_);

    rt_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
    rt_->BeginDraw();
    rt_->Clear(pal.bg);

    DrawSidebar(clientH);

    switch (activeCategory_) {
    case Category::Location: DrawLocationTab(); break;
    case Category::Display:  DrawDisplayTab();  break;
    case Category::Behavior: DrawBehaviorTab(); break;
    case Category::About:    DrawAboutTab();    break;
    }

    DrawFooter(clientW, clientH);

    if (activeDropdown_ != ActiveDropdown::None) {
        DrawActiveDropdown();
    }

    rt_->EndDraw();
}

void SettingsWindow::DrawMiniSunIcon(float cx, float cy, float size) {
    const D2D1_COLOR_F sunColor = isLightTheme_ ? D2D1::ColorF(0xE68A00, 1.0f) : D2D1::ColorF(0xFFD54F, 1.0f);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(rt_->CreateSolidColorBrush(sunColor, brush.GetAddressOf()))) return;

    const float r = size * 0.24f;
    const float rIn = size * 0.35f;
    const float rOut = size * 0.48f;
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), r, r), brush.Get());
    for (int i = 0; i < 8; ++i) {
        const float a = (2.0f * std::numbers::pi_v<float> * static_cast<float>(i)) / 8.0f;
        rt_->DrawLine(
            D2D1::Point2F(cx + std::cos(a) * rIn, cy + std::sin(a) * rIn),
            D2D1::Point2F(cx + std::cos(a) * rOut, cy + std::sin(a) * rOut),
            brush.Get(), 1.5f, roundStroke_.Get()
        );
    }
}

void SettingsWindow::DrawTextLine(
    const std::wstring& text,
    const D2D1_RECT_F& rect,
    IDWriteTextFormat* fmt,
    const D2D1_COLOR_F& color,
    DWRITE_TEXT_ALIGNMENT align
) {
    if (!fmt || text.empty()) return;
    fmt->SetTextAlignment(align);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(rt_->CreateSolidColorBrush(color, b.GetAddressOf()))) {
        rt_->DrawTextW(text.c_str(), static_cast<UINT32>(text.size()), fmt, rect, b.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
}

void SettingsWindow::DrawSidebar(float clientH) {
    const ThemePalette pal = GetPalette(isLightTheme_);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;

    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.sidebar, b.GetAddressOf()))) {
        rt_->FillRectangle(D2D1::RectF(0.0f, 0.0f, kSidebarWidthDip, clientH), b.Get());
    }
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.divider, b.GetAddressOf()))) {
        rt_->DrawLine(D2D1::Point2F(kSidebarWidthDip, 0.0f), D2D1::Point2F(kSidebarWidthDip, clientH), b.Get(), 1.0f);
    }

    // 앱 헤더
    DrawMiniSunIcon(28.0f, 34.0f, 20.0f);
    DrawTextLine(L"WeatherBreeze", D2D1::RectF(44.0f, 20.0f, kSidebarWidthDip - 10.0f, 38.0f), fmtBrand_.Get(), pal.textPrimary);
    DrawTextLine(L"설정", D2D1::RectF(44.0f, 37.0f, kSidebarWidthDip - 10.0f, 52.0f), fmtSmall_.Get(), pal.textMuted);

    struct NavItem { Category cat; ControlId id; const wchar_t* label; };
    static constexpr NavItem kNav[] = {
        { Category::Location, ControlId::NavLocation, L"위치" },
        { Category::Display,  ControlId::NavDisplay,  L"표시" },
        { Category::Behavior, ControlId::NavBehavior, L"동작" },
        { Category::About,    ControlId::NavAbout,    L"정보" }
    };

    float y = 74.0f;
    for (const auto& item : kNav) {
        const D2D1_RECT_F r = D2D1::RectF(12.0f, y, kSidebarWidthDip - 12.0f, y + 36.0f);
        const bool selected = (activeCategory_ == item.cat);
        const bool hovered = (hoveredId_ == item.id);

        if (selected) {
            if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.accentSoft, b.GetAddressOf()))) {
                rt_->FillRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), b.Get());
            }
            if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.accent, b.GetAddressOf()))) {
                rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(r.left, r.top + 8.0f, r.left + 3.0f, r.bottom - 8.0f), 1.5f, 1.5f), b.Get());
            }
        } else if (hovered) {
            if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.navHover, b.GetAddressOf()))) {
                rt_->FillRoundedRectangle(D2D1::RoundedRect(r, 8.0f, 8.0f), b.Get());
            }
        }

        DrawTextLine(
            item.label,
            D2D1::RectF(r.left + 16.0f, r.top, r.right - 8.0f, r.bottom),
            selected ? fmtBodyBold_.Get() : fmtBody_.Get(),
            selected ? pal.accent : pal.textPrimary
        );
        hitRects_.push_back({ item.id, r, static_cast<int>(item.cat) });
        y += 42.0f;
    }
}

void SettingsWindow::DrawFooter(float clientW, float clientH) {
    const ThemePalette pal = GetPalette(isLightTheme_);
    const float top = clientH - kFooterHeightDip;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;

    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.footer, b.GetAddressOf()))) {
        rt_->FillRectangle(D2D1::RectF(0.0f, top, clientW, clientH), b.Get());
    }
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.divider, b.GetAddressOf()))) {
        rt_->DrawLine(D2D1::Point2F(0.0f, top), D2D1::Point2F(clientW, top), b.Get(), 1.0f);
    }

    const float btnY = top + 12.0f;
    DrawButton(D2D1::RectF(18.0f, btnY, 122.0f, btnY + 32.0f), L"기본값 복원", ControlId::BtnResetDefaults, false);
    DrawButton(D2D1::RectF(clientW - 188.0f, btnY, clientW - 104.0f, btnY + 32.0f), L"취소", ControlId::BtnCancel, false);
    DrawButton(D2D1::RectF(clientW - 94.0f, btnY, clientW - 18.0f, btnY + 32.0f), L"저장", ControlId::BtnSave, true);
}

void SettingsWindow::DrawCard(const D2D1_RECT_F& rect, const std::wstring& title, const std::wstring& subtitle) {
    const ThemePalette pal = GetPalette(isLightTheme_);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;

    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 10.0f, 10.0f);
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.cardFill, b.GetAddressOf()))) {
        rt_->FillRoundedRectangle(rr, b.Get());
    }
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.cardBorder, b.GetAddressOf()))) {
        rt_->DrawRoundedRectangle(rr, b.Get(), 1.0f);
    }

    DrawTextLine(title, D2D1::RectF(rect.left + 16.0f, rect.top + 12.0f, rect.right - 16.0f, rect.top + 30.0f), fmtCardTitle_.Get(), pal.textPrimary);
    DrawTextLine(subtitle, D2D1::RectF(rect.left + 16.0f, rect.top + 30.0f, rect.right - 16.0f, rect.top + 46.0f), fmtSmall_.Get(), pal.textMuted);
}

void SettingsWindow::DrawButton(const D2D1_RECT_F& rect, const std::wstring& label, ControlId id, bool primary, bool disabled) {
    const ThemePalette pal = GetPalette(isLightTheme_);
    const bool hovered = (!disabled && hoveredId_ == id);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;

    D2D1_COLOR_F fill = primary ? (hovered ? pal.accentHover : pal.accent) : (hovered ? pal.btnSecHover : pal.btnSecFill);
    if (disabled) fill.a = 0.45f;

    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 7.0f, 7.0f);
    if (SUCCEEDED(rt_->CreateSolidColorBrush(fill, b.GetAddressOf()))) {
        rt_->FillRoundedRectangle(rr, b.Get());
    }
    if (!primary) {
        if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.btnSecBorder, b.GetAddressOf()))) {
            rt_->DrawRoundedRectangle(rr, b.Get(), 1.0f);
        }
    }

    D2D1_COLOR_F textColor = primary ? D2D1::ColorF(0xFFFFFF, 1.0f) : pal.textPrimary;
    if (disabled) textColor.a = 0.55f;
    DrawTextLine(label, rect, primary ? fmtBodyBold_.Get() : fmtBody_.Get(), textColor, DWRITE_TEXT_ALIGNMENT_CENTER);

    if (!disabled) {
        hitRects_.push_back({ id, rect, 0 });
    }
}

void SettingsWindow::DrawLinkButton(const D2D1_RECT_F& rect, const std::wstring& label, ControlId id) {
    const ThemePalette pal = GetPalette(isLightTheme_);
    const bool hovered = (hoveredId_ == id);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;

    const D2D1_COLOR_F fill = hovered
        ? (isLightTheme_ ? D2D1::ColorF(0x2563EB, 0.20f) : D2D1::ColorF(0x3B82F6, 0.28f))
        : pal.accentSoft;
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 7.0f, 7.0f);

    if (SUCCEEDED(rt_->CreateSolidColorBrush(fill, b.GetAddressOf()))) {
        rt_->FillRoundedRectangle(rr, b.Get());
    }
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.accent, b.GetAddressOf()))) {
        rt_->DrawRoundedRectangle(rr, b.Get(), 1.0f);
    }

    DrawTextLine(label, rect, fmtBodyBold_.Get(), pal.textStatus, DWRITE_TEXT_ALIGNMENT_CENTER);
    hitRects_.push_back({ id, rect, 0 });
}

void SettingsWindow::DrawSegmentedPill(const D2D1_RECT_F& rect, const std::wstring& label, ControlId id, bool selected) {
    const ThemePalette pal = GetPalette(isLightTheme_);
    const bool hovered = (hoveredId_ == id);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;

    const D2D1_COLOR_F fill = selected ? pal.accent : (hovered ? pal.btnSecHover : pal.inputFill);
    const D2D1_COLOR_F border = selected ? pal.accent : pal.inputBorder;
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 7.0f, 7.0f);

    if (SUCCEEDED(rt_->CreateSolidColorBrush(fill, b.GetAddressOf()))) {
        rt_->FillRoundedRectangle(rr, b.Get());
    }
    if (SUCCEEDED(rt_->CreateSolidColorBrush(border, b.GetAddressOf()))) {
        rt_->DrawRoundedRectangle(rr, b.Get(), 1.0f);
    }

    const D2D1_COLOR_F tc = selected ? D2D1::ColorF(0xFFFFFF, 1.0f) : pal.textPrimary;
    DrawTextLine(label, rect, selected ? fmtBodyBold_.Get() : fmtBody_.Get(), tc, DWRITE_TEXT_ALIGNMENT_CENTER);
}

void SettingsWindow::DrawCheckboxRow(const D2D1_RECT_F& rect, const std::wstring& label, const std::wstring& desc, ControlId id, bool checked) {
    const ThemePalette pal = GetPalette(isLightTheme_);
    const bool hovered = (hoveredId_ == id);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;

    if (hovered) {
        if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.navHover, b.GetAddressOf()))) {
            rt_->FillRoundedRectangle(D2D1::RoundedRect(rect, 7.0f, 7.0f), b.Get());
        }
    }

    const float boxSize = 18.0f;
    const float boxY = (rect.top + rect.bottom - boxSize) * 0.5f;
    const D2D1_RECT_F box = D2D1::RectF(rect.left + 8.0f, boxY, rect.left + 8.0f + boxSize, boxY + boxSize);

    if (checked) {
        if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.accent, b.GetAddressOf()))) {
            rt_->FillRoundedRectangle(D2D1::RoundedRect(box, 4.5f, 4.5f), b.Get());
        }
        if (SUCCEEDED(rt_->CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF, 1.0f), b.GetAddressOf()))) {
            const float cx = (box.left + box.right) * 0.5f;
            const float cy = (box.top + box.bottom) * 0.5f;
            rt_->DrawLine(D2D1::Point2F(cx - 4.0f, cy), D2D1::Point2F(cx - 1.0f, cy + 3.2f), b.Get(), 1.8f, roundStroke_.Get());
            rt_->DrawLine(D2D1::Point2F(cx - 1.0f, cy + 3.2f), D2D1::Point2F(cx + 4.2f, cy - 3.2f), b.Get(), 1.8f, roundStroke_.Get());
        }
    } else {
        if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.inputFill, b.GetAddressOf()))) {
            rt_->FillRoundedRectangle(D2D1::RoundedRect(box, 4.5f, 4.5f), b.Get());
        }
        if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.inputBorder, b.GetAddressOf()))) {
            rt_->DrawRoundedRectangle(D2D1::RoundedRect(box, 4.5f, 4.5f), b.Get(), 1.2f);
        }
    }

    DrawTextLine(label, D2D1::RectF(box.right + 10.0f, rect.top + 3.0f, rect.right - 8.0f, rect.top + 22.0f), fmtBody_.Get(), pal.textPrimary);
    DrawTextLine(desc, D2D1::RectF(box.right + 10.0f, rect.top + 21.0f, rect.right - 8.0f, rect.bottom - 3.0f), fmtSmall_.Get(), pal.textMuted);

    hitRects_.push_back({ id, rect, 0 });
}

void SettingsWindow::DrawInputBox(const D2D1_RECT_F& rect, HWND editHwnd) {
    const ThemePalette pal = GetPalette(isLightTheme_);
    const bool focused = (editHwnd && GetFocus() == editHwnd);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;

    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 7.0f, 7.0f);
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.inputFill, b.GetAddressOf()))) {
        rt_->FillRoundedRectangle(rr, b.Get());
    }
    if (SUCCEEDED(rt_->CreateSolidColorBrush(focused ? pal.accent : pal.inputBorder, b.GetAddressOf()))) {
        rt_->DrawRoundedRectangle(rr, b.Get(), focused ? 1.5f : 1.0f);
    }
}

void SettingsWindow::DrawDropdownBox(const D2D1_RECT_F& rect, const std::wstring& text, ControlId id, bool opened) {
    const ThemePalette pal = GetPalette(isLightTheme_);
    const bool hovered = (hoveredId_ == id);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;

    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, 7.0f, 7.0f);
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.inputFill, b.GetAddressOf()))) {
        rt_->FillRoundedRectangle(rr, b.Get());
    }
    const D2D1_COLOR_F border = opened ? pal.accent : (hovered ? pal.textMuted : pal.inputBorder);
    if (SUCCEEDED(rt_->CreateSolidColorBrush(border, b.GetAddressOf()))) {
        rt_->DrawRoundedRectangle(rr, b.Get(), opened ? 1.5f : 1.0f);
    }

    DrawTextLine(text, D2D1::RectF(rect.left + 12.0f, rect.top, rect.right - 28.0f, rect.bottom), fmtBody_.Get(), pal.textPrimary);

    // 쉐브론(▾) 직접 그리기
    const float cx = rect.right - 16.0f;
    const float cy = (rect.top + rect.bottom) * 0.5f;
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.textMuted, b.GetAddressOf()))) {
        rt_->DrawLine(D2D1::Point2F(cx - 4.0f, cy - 2.0f), D2D1::Point2F(cx, cy + 2.5f), b.Get(), 1.4f, roundStroke_.Get());
        rt_->DrawLine(D2D1::Point2F(cx, cy + 2.5f), D2D1::Point2F(cx + 4.0f, cy - 2.0f), b.Get(), 1.4f, roundStroke_.Get());
    }

    hitRects_.push_back({ id, rect, 0 });
}

void SettingsWindow::DrawSliderRow(
    float x, float y, float w,
    const std::wstring& label, const std::wstring& valueText,
    int minVal, int maxVal, int curVal, bool tickZero, ControlId id
) {
    const ThemePalette pal = GetPalette(isLightTheme_);
    DrawTextLine(label, D2D1::RectF(x, y, x + 90.0f, y + 26.0f), fmtBody_.Get(), pal.textPrimary);

    const D2D1_RECT_F valueRect = D2D1::RectF(x + w - 76.0f, y, x + w, y + 26.0f);
    ControlId valueId = ControlId::None;
    if (id == ControlId::SliderX) {
        valueId = ControlId::ValueX;
        valueRectX_ = valueRect;
    } else if (id == ControlId::SliderY) {
        valueId = ControlId::ValueY;
        valueRectY_ = valueRect;
    }

    if (valueId != ControlId::None && editingDipTarget_ == valueId) {
        DrawInputBox(D2D1::RectF(valueRect.left, valueRect.top - 1.0f, valueRect.right, valueRect.bottom + 1.0f), editInlineDip_);
    } else {
        if (valueId != ControlId::None && hoveredId_ == valueId) {
            Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> hb;
            const D2D1_ROUNDED_RECT vr = D2D1::RoundedRect(valueRect, 5.0f, 5.0f);
            if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.inputFill, hb.GetAddressOf()))) {
                rt_->FillRoundedRectangle(vr, hb.Get());
            }
            if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.inputBorder, hb.GetAddressOf()))) {
                rt_->DrawRoundedRectangle(vr, hb.Get(), 1.0f);
            }
        }
        DrawTextLine(valueText, valueRect, fmtBodyBold_.Get(), pal.textStatus, DWRITE_TEXT_ALIGNMENT_TRAILING);
        if (valueId != ControlId::None) {
            hitRects_.push_back({ valueId, valueRect, 0 });
        }
    }

    const float trackL = x + 92.0f;
    const float trackR = x + w - 86.0f;
    const float trackW = std::max(10.0f, trackR - trackL);
    const float cy = y + 13.0f;

    const float range = static_cast<float>(std::max(1, maxVal - minVal));
    const float t = std::clamp(static_cast<float>(curVal - minVal) / range, 0.0f, 1.0f);
    const float thumbX = trackL + t * trackW;

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.trackBg, b.GetAddressOf()))) {
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trackL, cy - 3.0f, trackR, cy + 3.0f), 3.0f, 3.0f), b.Get());
    }

    if (tickZero && minVal < 0 && maxVal > 0) {
        const float zt = static_cast<float>(-minVal) / range;
        const float zx = trackL + zt * trackW;
        if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.textMuted, b.GetAddressOf()))) {
            rt_->DrawLine(D2D1::Point2F(zx, cy + 6.0f), D2D1::Point2F(zx, cy + 10.0f), b.Get(), 1.2f);
        }
    }

    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.accent, b.GetAddressOf()))) {
        rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(trackL, cy - 3.0f, thumbX, cy + 3.0f), 3.0f, 3.0f), b.Get());
    }

    const bool active = (hoveredId_ == id || draggingSlider_ == id);
    const float thumbR = active ? 8.5f : 7.0f;
    if (SUCCEEDED(rt_->CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF, 1.0f), b.GetAddressOf()))) {
        rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(thumbX, cy), thumbR, thumbR), b.Get());
    }
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.accent, b.GetAddressOf()))) {
        rt_->DrawEllipse(D2D1::Ellipse(D2D1::Point2F(thumbX, cy), thumbR, thumbR), b.Get(), 2.0f);
    }

    const D2D1_RECT_F trackRect = D2D1::RectF(trackL, y, trackR, y + 26.0f);
    if (id == ControlId::SliderX) {
        trackSliderX_ = trackRect;
    } else if (id == ControlId::SliderY) {
        trackSliderY_ = trackRect;
    } else if (id == ControlId::SliderFont) {
        trackSliderFont_ = trackRect;
    }
    hitRects_.push_back({ id, D2D1::RectF(trackL - 8.0f, y, trackR + 8.0f, y + 26.0f), 0 });
}

void SettingsWindow::DrawLocationTab() {
    const ThemePalette pal = GetPalette(isLightTheme_);
    const float left = kSidebarWidthDip + kContentPadDip;
    const float right = kClientWidthDip - kContentPadDip;
    const float x = left + 16.0f;
    const float innerW = (right - left) - 32.0f;

    // Card 1: 동네 검색 및 위치
    const float card1H = coordsExpanded_ ? 276.0f : 170.0f;
    DrawCard(D2D1::RectF(left, 18.0f, right, 18.0f + card1H), L"동네 검색 및 위치", L"날씨를 표시할 동네를 검색해 후보에서 선택하세요.");

    DrawInputBox(D2D1::RectF(x, 68.0f, x + innerW - 86.0f, 100.0f), editLocation_);
    DrawButton(D2D1::RectF(x + innerW - 78.0f, 68.0f, x + innerW, 100.0f), searchingLocation_ ? L"검색 중" : L"검색", ControlId::BtnSearch, false, searchingLocation_);

    std::wstring candText = L"(동네 검색 후 후보를 선택하세요)";
    if (selectedCandidateIdx_ >= 0 && selectedCandidateIdx_ < static_cast<int>(candidates_.size())) {
        candText = candidates_[static_cast<size_t>(selectedCandidateIdx_)].displayLabel;
    } else if (!candidates_.empty()) {
        candText = candidates_.front().displayLabel;
    }
    const D2D1_RECT_F candRect = D2D1::RectF(x, 108.0f, x + innerW, 138.0f);
    if (activeDropdown_ == ActiveDropdown::Candidate) dropdownAnchorRect_ = candRect;
    DrawDropdownBox(candRect, candText, ControlId::ComboCandidate, activeDropdown_ == ActiveDropdown::Candidate);

    DrawTextLine(locationStatusText_, D2D1::RectF(x, 141.0f, x + innerW - 160.0f, 160.0f), fmtSmall_.Get(), pal.textStatus);

    const std::wstring toggleLabel = coordsExpanded_ ? L"고급: 좌표 직접 입력 ▾" : L"고급: 좌표 직접 입력 ▸";
    DrawButton(D2D1::RectF(x + innerW - 154.0f, 144.0f, x + innerW, 168.0f), toggleLabel, ControlId::BtnCoordsToggle, false);

    if (coordsExpanded_) {
        DrawTextLine(L"동네 검색이 안 될 때만 사용하세요.", D2D1::RectF(x, 180.0f, x + innerW, 198.0f), fmtSmall_.Get(), pal.textMuted);

        DrawTextLine(L"위도", D2D1::RectF(x, 206.0f, x + 34.0f, 236.0f), fmtSmall_.Get(), pal.textMuted);
        DrawInputBox(D2D1::RectF(x + 36.0f, 206.0f, x + 164.0f, 236.0f), editLat_);

        DrawTextLine(L"경도", D2D1::RectF(x + 176.0f, 206.0f, x + 210.0f, 236.0f), fmtSmall_.Get(), pal.textMuted);
        DrawInputBox(D2D1::RectF(x + 212.0f, 206.0f, x + 340.0f, 236.0f), editLon_);

        DrawTextLine(L"표시 이름", D2D1::RectF(x, 244.0f, x + 62.0f, 274.0f), fmtSmall_.Get(), pal.textMuted);
        DrawInputBox(D2D1::RectF(x + 64.0f, 244.0f, x + innerW - 86.0f, 274.0f), editCoordName_);
        DrawButton(D2D1::RectF(x + innerW - 78.0f, 244.0f, x + innerW, 274.0f), L"좌표 적용", ControlId::BtnCoordApply, false);
    }

    // Card 2: 기상청 인증키
    const float kmaY = 18.0f + card1H + 14.0f;
    DrawCard(D2D1::RectF(left, kmaY, right, kmaY + kKmaCardHeightDip), L"기상청 상태 교체 (선택)", L"하늘 상태와 강수 판정을 기상청 단기예보로 교체합니다.");
    DrawLinkButton(D2D1::RectF(x + innerW - 128.0f, kmaY + 14.0f, x + innerW, kmaY + 42.0f), L"인증키 발급받기 ↗", ControlId::BtnKmaIssueLink);

    // 상세 안내 박스
    const D2D1_RECT_F infoBox = D2D1::RectF(x, kmaY + 52.0f, x + innerW, kmaY + 148.0f);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.inputFill, b.GetAddressOf()))) {
        rt_->FillRoundedRectangle(D2D1::RoundedRect(infoBox, 7.0f, 7.0f), b.Get());
    }
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.divider, b.GetAddressOf()))) {
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(infoBox, 7.0f, 7.0f), b.Get(), 1.0f);
    }

    DrawTextLine(L"• 기온·예보는 Open-Meteo, 하늘 상태(맑음/흐림/비/눈)만 기상청 공식 예보로",
                 D2D1::RectF(x + 10.0f, kmaY + 58.0f, x + innerW - 10.0f, kmaY + 74.0f), fmtSmall_.Get(), pal.textPrimary);
    DrawTextLine(L"교체되어 더 정확해집니다.",
                 D2D1::RectF(x + 20.0f, kmaY + 74.0f, x + innerW - 10.0f, kmaY + 90.0f), fmtSmall_.Get(), pal.textPrimary);
    DrawTextLine(L"• 인증키는 선택 사항입니다. 없어도 Open-Meteo만으로 정상 동작합니다.",
                 D2D1::RectF(x + 10.0f, kmaY + 92.0f, x + innerW - 10.0f, kmaY + 108.0f), fmtSmall_.Get(), pal.textPrimary);
    DrawTextLine(L"• 키는 이 PC에만 암호화(DPAPI) 저장되며 외부로 전송되지 않습니다.",
                 D2D1::RectF(x + 10.0f, kmaY + 110.0f, x + innerW - 10.0f, kmaY + 126.0f), fmtSmall_.Get(), pal.textPrimary);
    DrawTextLine(L"(기상청 서버로 조회 요청을 보낼 때만 사용됩니다)",
                 D2D1::RectF(x + 20.0f, kmaY + 126.0f, x + innerW - 10.0f, kmaY + 142.0f), fmtSmall_.Get(), pal.textMuted);

    // 발급 절차 한 줄 안내
    DrawTextLine(L"공공데이터포털 회원가입 → 활용신청(자동승인) → 마이페이지에서 인증키 복사",
                 D2D1::RectF(x, kmaY + 153.0f, x + innerW, kmaY + 171.0f), fmtSmall_.Get(), pal.textMuted);

    DrawInputBox(D2D1::RectF(x, kmaY + kKmaInputOffsetYDip, x + innerW - 102.0f, kmaY + kKmaInputOffsetYDip + 32.0f), editKmaKey_);
    DrawButton(D2D1::RectF(x + innerW - 94.0f, kmaY + kKmaInputOffsetYDip, x + innerW, kmaY + kKmaInputOffsetYDip + 32.0f),
               testingKma_ ? L"테스트 중" : L"연결 테스트", ControlId::BtnKmaTest, false, testingKma_);

    DrawTextLine(kmaStatusText_, D2D1::RectF(x, kmaY + 215.0f, x + innerW, kmaY + 235.0f), fmtSmall_.Get(), pal.textStatus);
}

void SettingsWindow::DrawDisplayTab() {
    const float left = kSidebarWidthDip + kContentPadDip;
    const float right = kClientWidthDip - kContentPadDip;
    const float x = left + 16.0f;
    const float innerW = (right - left) - 32.0f;

    // Card 1: 표시 모니터
    DrawCard(D2D1::RectF(left, 18.0f, right, 118.0f), L"표시 모니터", L"오버레이를 표시할 모니터를 선택합니다. 분리 시 주 모니터로 임시 복귀합니다.");

    std::wstring monLabel = L"모니터 없음";
    bool foundSaved = false;
    for (const auto& m : monitors_) {
        if (config_.targetMonitorId.empty() && m.isPrimary) {
            monLabel = m.displayLabel;
            foundSaved = true;
            break;
        }
        if (!config_.targetMonitorId.empty() && (m.stableId == config_.targetMonitorId || m.gdiDeviceName == config_.targetMonitorId)) {
            monLabel = m.displayLabel;
            foundSaved = true;
            break;
        }
    }
    if (!foundSaved && !monitors_.empty()) {
        monLabel = config_.targetMonitorId.empty() ? monitors_.front().displayLabel : L"저장된 모니터 (연결 해제됨)";
    }

    const D2D1_RECT_F monRect = D2D1::RectF(x, 64.0f, x + innerW, 96.0f);
    if (activeDropdown_ == ActiveDropdown::Monitor) dropdownAnchorRect_ = monRect;
    DrawDropdownBox(monRect, monLabel, ControlId::ComboMonitor, activeDropdown_ == ActiveDropdown::Monitor);

    // Card 2: 위치 슬라이더
    DrawCard(D2D1::RectF(left, 132.0f, right, 260.0f), L"작업표시줄 위치 조정", L"드래그 미세 조정 (Shift: 1/5 초미세 속도 · 숫자 클릭: 직접 입력)");

    const std::wstring xVal = (config_.xOffsetDip > 0 ? L"+" : L"") + std::to_wstring(config_.xOffsetDip) + L" DIP";
    const std::wstring yVal = (config_.yOffsetDip > 0 ? L"+" : L"") + std::to_wstring(config_.yOffsetDip) + L" DIP";
    DrawSliderRow(x, 182.0f, innerW, L"가로 위치", xVal, posRange_.minX, posRange_.maxX, config_.xOffsetDip, true, ControlId::SliderX);
    DrawSliderRow(x, 218.0f, innerW, L"세로 위치", yVal, posRange_.minY, posRange_.maxY, config_.yOffsetDip, true, ControlId::SliderY);

    // Card 3: 글자 크기 및 표시 형식
    DrawCard(D2D1::RectF(left, 274.0f, right, 412.0f), L"글자 크기 및 표시 형식", L"작업표시줄에 맞게 글자 크기와 표시 구성을 선택합니다.");

    const std::wstring fVal = std::to_wstring(std::clamp(config_.fontSizeDip, 10, 20)) + L" px";
    DrawSliderRow(x, 324.0f, innerW, L"글자 크기", fVal, 10, 20, config_.fontSizeDip, false, ControlId::SliderFont);

    const float segGap = 8.0f;
    const float segW = (innerW - segGap * 2.0f) / 3.0f;
    const float segY = 366.0f;
    struct FmtOpt { ControlId id; int val; const wchar_t* label; };
    static constexpr FmtOpt kFmts[] = {
        { ControlId::FmtFull,    0, L"기본 (아이콘+기온+상태)" },
        { ControlId::FmtCompact, 1, L"압축 (아이콘+기온)" },
        { ControlId::FmtMinimal, 2, L"최소 (아이콘만)" }
    };
    for (int i = 0; i < 3; ++i) {
        const D2D1_RECT_F sr = D2D1::RectF(x + i * (segW + segGap), segY, x + i * (segW + segGap) + segW, segY + 32.0f);
        DrawSegmentedPill(sr, kFmts[i].label, kFmts[i].id, static_cast<int>(config_.displayFormat) == kFmts[i].val);
        hitRects_.push_back({ kFmts[i].id, sr, kFmts[i].val });
    }
}

void SettingsWindow::DrawBehaviorTab() {
    const float left = kSidebarWidthDip + kContentPadDip;
    const float right = kClientWidthDip - kContentPadDip;
    const float x = left + 16.0f;
    const float innerW = (right - left) - 32.0f;

    // Card 1: 갱신 주기
    DrawCard(D2D1::RectF(left, 18.0f, right, 120.0f), L"자동 갱신 주기", L"Open-Meteo 및 기상청 날씨를 백그라운드에서 갱신하는 간격입니다.");

    const float segGap = 8.0f;
    const float segW = (innerW - segGap * 4.0f) / 5.0f;
    const ControlId refIds[] = { ControlId::Ref5, ControlId::Ref10, ControlId::Ref15, ControlId::Ref30, ControlId::Ref60 };
    for (int i = 0; i < 5; ++i) {
        const D2D1_RECT_F sr = D2D1::RectF(x + i * (segW + segGap), 66.0f, x + i * (segW + segGap) + segW, 98.0f);
        const std::wstring lbl = std::to_wstring(kRefreshChoices[i]) + L"분";
        DrawSegmentedPill(sr, lbl, refIds[i], config_.refreshMinutes == kRefreshChoices[i]);
        hitRects_.push_back({ refIds[i], sr, kRefreshChoices[i] });
    }

    // Card 2: 시작 및 전체화면 동작
    DrawCard(D2D1::RectF(left, 134.0f, right, 332.0f), L"시작 및 전체화면 동작", L"윈도우 로그인 시 실행 및 전체화면 앱 사용 시 동작을 설정합니다.");
    DrawCheckboxRow(
        D2D1::RectF(x - 6.0f, 182.0f, x + innerW + 6.0f, 224.0f),
        L"윈도우 시작 시 자동 실행",
        L"HKCU\\...\\Run 레지스트리에 등록해 로그인 시 자동으로 실행합니다.",
        ControlId::ChkAutoStart,
        config_.autoStart
    );
    DrawCheckboxRow(
        D2D1::RectF(x - 6.0f, 228.0f, x + innerW + 6.0f, 270.0f),
        L"표시 모니터에서 전체화면 앱 실행 시 오버레이 숨김",
        L"오버레이가 떠 있는 모니터에서 게임·동영상 전체화면 실행 시 숨깁니다.",
        ControlId::ChkHideFullscreen,
        config_.hideOnFullscreen
    );
    DrawCheckboxRow(
        D2D1::RectF(x - 6.0f, 274.0f, x + innerW + 6.0f, 316.0f),
        L"다른 모니터에서 전체화면 앱 실행 시에도 오버레이 숨김",
        L"켜면 어느 모니터든 전체화면 앱이 실행 중일 때 오버레이를 숨깁니다.",
        ControlId::ChkHideFullscreenOther,
        config_.hideOnOtherMonitorFullscreen
    );

    // Card 3: 마우스 호버 팝업
    DrawCard(D2D1::RectF(left, 346.0f, right, 450.0f), L"마우스 호버 팝업", L"작업표시줄 오버레이에 마우스를 올렸을 때의 요약 카드 표시 여부입니다.");
    DrawCheckboxRow(
        D2D1::RectF(x - 6.0f, 394.0f, x + innerW + 6.0f, 436.0f),
        L"호버 요약 팝업 사용",
        L"0.5초 머무르면 현재/체감, 최고/최저, 습도, 풍속을 요약해서 보여줍니다.",
        ControlId::ChkHoverPopup,
        config_.enableHoverPopup
    );
}

void SettingsWindow::DrawAboutTab() {
    const ThemePalette pal = GetPalette(isLightTheme_);
    const float left = kSidebarWidthDip + kContentPadDip;
    const float right = kClientWidthDip - kContentPadDip;
    const float x = left + 16.0f;
    const float innerW = (right - left) - 32.0f;

    DrawCard(D2D1::RectF(left, 18.0f, right, 108.0f), L"프로그램 정보", L"Windows 11 작업표시줄 경량 날씨 오버레이");
    DrawTextLine(L"WeatherBreeze  v" WB_VERSION_WSTR L"  (C++20 / Win32 / Direct2D / x64 단일 실행 파일)", D2D1::RectF(x, 64.0f, x + innerW, 88.0f), fmtBodyBold_.Get(), pal.textStatus);

    DrawCard(D2D1::RectF(left, 122.0f, right, 232.0f), L"데이터 출처", L"날씨 및 위치 검색에 사용되는 외부 서비스 정보입니다.");
    DrawTextLine(L"기온 · 예보 · 위치 검색: Weather data by Open-Meteo (open-meteo.com)", D2D1::RectF(x, 168.0f, x + innerW, 192.0f), fmtBody_.Get(), pal.textPrimary);
    DrawTextLine(L"하늘 상태 · 강수 형태(선택): 기상청 단기예보 조회서비스 (공공데이터포털)", D2D1::RectF(x, 194.0f, x + innerW, 218.0f), fmtBody_.Get(), pal.textMuted);

    DrawCard(D2D1::RectF(left, 246.0f, right, 356.0f), L"설정 파일 위치", L"모든 설정과 암호화된 인증키, 마지막 날씨 캐시가 저장됩니다.");
    DrawTextLine(config_.iniPath, D2D1::RectF(x, 294.0f, x + innerW - 92.0f, 324.0f), fmtSmall_.Get(), pal.textPrimary);
    DrawButton(D2D1::RectF(x + innerW - 84.0f, 294.0f, x + innerW, 326.0f), L"폴더 열기", ControlId::BtnOpenDataFolder, false);
}

void SettingsWindow::DrawActiveDropdown() {
    const ThemePalette pal = GetPalette(isLightTheme_);
    std::vector<std::wstring> labels;
    if (activeDropdown_ == ActiveDropdown::Candidate) {
        for (const auto& c : candidates_) labels.push_back(c.displayLabel);
    } else if (activeDropdown_ == ActiveDropdown::Monitor) {
        for (const auto& m : monitors_) labels.push_back(m.displayLabel);
    }
    if (labels.empty()) return;

    const float itemH = 30.0f;
    const size_t visibleCount = std::min<size_t>(labels.size(), 7);
    const float listH = static_cast<float>(visibleCount) * itemH + 8.0f;
    const D2D1_RECT_F listRect = D2D1::RectF(
        dropdownAnchorRect_.left,
        dropdownAnchorRect_.bottom + 4.0f,
        dropdownAnchorRect_.right,
        dropdownAnchorRect_.bottom + 4.0f + listH
    );

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> b;
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.dropdownBg, b.GetAddressOf()))) {
        rt_->FillRoundedRectangle(D2D1::RoundedRect(listRect, 8.0f, 8.0f), b.Get());
    }
    if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.cardBorder, b.GetAddressOf()))) {
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(listRect, 8.0f, 8.0f), b.Get(), 1.0f);
    }

    for (size_t i = 0; i < visibleCount; ++i) {
        const float iy = listRect.top + 4.0f + static_cast<float>(i) * itemH;
        const D2D1_RECT_F ir = D2D1::RectF(listRect.left + 4.0f, iy, listRect.right - 4.0f, iy + itemH);
        if (static_cast<int>(i) == dropdownHovered_) {
            if (SUCCEEDED(rt_->CreateSolidColorBrush(pal.accentSoft, b.GetAddressOf()))) {
                rt_->FillRoundedRectangle(D2D1::RoundedRect(ir, 5.0f, 5.0f), b.Get());
            }
        }
        DrawTextLine(labels[i], D2D1::RectF(ir.left + 10.0f, ir.top, ir.right - 10.0f, ir.bottom), fmtBody_.Get(), pal.textPrimary);
        hitRects_.push_back({ ControlId::DropdownItemBase, ir, static_cast<int>(i) });
    }
}
