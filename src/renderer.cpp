#include "renderer.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <numbers>

namespace {

constexpr float kCardMarginDip = 5.0f;
constexpr float kHoverWidthDip = 264.0f;
constexpr float kHoverHeightDip = 132.0f;
constexpr float kDetailWidthDip = 336.0f;
constexpr float kDetailHeightDip = 258.0f;

constexpr float kMenuWidthDip = 192.0f;
constexpr float kMenuPadYDip = 6.0f;
constexpr float kMenuItemHDip = 32.0f;
constexpr float kMenuSepHDip = 11.0f;

std::wstring FormatTempOneDecimal(double value) {
    double rounded = std::round(value * 10.0) / 10.0;
    if (std::fabs(rounded) < 0.05) {
        rounded = 0.0;
    }
    wchar_t buf[32] = {};
    swprintf_s(buf, L"%.1f°C", rounded);
    return buf;
}

std::wstring FormatTempShortRounded(double value) {
    long rounded = std::lround(value);
    if (rounded == 0) rounded = 0;
    return std::to_wstring(rounded) + L"°";
}

std::wstring FormatWindSpeed(double ms) {
    double v = std::round(ms * 10.0) / 10.0;
    if (v < 0.0) v = 0.0;
    wchar_t buf[32] = {};
    swprintf_s(buf, L"%.1f m/s", v);
    return buf;
}

std::wstring FormatLocalTimeHHMM(int64_t epochSec) {
    if (epochSec <= 0) {
        return L"--:--";
    }
    const time_t t = static_cast<time_t>(epochSec);
    std::tm localTm = {};
    if (localtime_s(&localTm, &t) != 0) {
        return L"--:--";
    }
    wchar_t buf[16] = {};
    swprintf_s(buf, L"%02d:%02d", localTm.tm_hour, localTm.tm_min);
    return buf;
}

std::wstring FormatDailyRowDate(const std::wstring& isoDate, size_t index) {
    static constexpr const wchar_t* kPrefix[] = { L"오늘", L"내일", L"모레" };
    static constexpr const wchar_t* kWeekdays[] = { L"일", L"월", L"화", L"수", L"목", L"금", L"토" };

    std::wstring label;
    if (index < 3) {
        label = kPrefix[index];
    }

    if (isoDate.size() >= 10) {
        const int year = std::wcstol(isoDate.substr(0, 4).c_str(), nullptr, 10);
        const int month = std::wcstol(isoDate.substr(5, 2).c_str(), nullptr, 10);
        const int day = std::wcstol(isoDate.substr(8, 2).c_str(), nullptr, 10);

        std::tm tmVal = {};
        tmVal.tm_year = year - 1900;
        tmVal.tm_mon = month - 1;
        tmVal.tm_mday = day;
        tmVal.tm_hour = 12;
        std::wstring wd;
        if (mktime(&tmVal) != static_cast<time_t>(-1) && tmVal.tm_wday >= 0 && tmVal.tm_wday < 7) {
            wd = L"(" + std::wstring(kWeekdays[tmVal.tm_wday]) + L")";
        }
        if (!label.empty()) {
            label += L"  ";
        }
        wchar_t md[16] = {};
        swprintf_s(md, L"%d/%d", month, day);
        label += md;
        label += wd;
    }

    return label.empty() ? isoDate : label;
}

} // namespace

OverlayRenderer::~OverlayRenderer() {
    ReleasePopupSurface();
    ReleaseSurface();
}

bool OverlayRenderer::Initialize() {
    HRESULT hr = D2D1CreateFactory(
        D2D1_FACTORY_TYPE_SINGLE_THREADED,
        IID_PPV_ARGS(d2dFactory_.ReleaseAndGetAddressOf())
    );
    if (FAILED(hr)) {
        return false;
    }

    hr = DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED,
        __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(dwriteFactory_.ReleaseAndGetAddressOf())
    );
    if (FAILED(hr)) {
        return false;
    }

    // 소프트웨어 렌더 타깃 사용: UpdateLayeredWindow용 소형 DIB 렌더링에서 D3D11/GPU 드라이버 로딩(~40MB)을 방지해 메모리 3~8MB 목표 유지
    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f,
        96.0f,
        D2D1_RENDER_TARGET_USAGE_NONE,
        D2D1_FEATURE_LEVEL_DEFAULT
    );

    hr = d2dFactory_->CreateDCRenderTarget(&props, renderTarget_.ReleaseAndGetAddressOf());
    if (FAILED(hr)) {
        return false;
    }

    renderTarget_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    renderTarget_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    return EnsureTextFormat(13);
}

bool OverlayRenderer::EnsureTextFormat(int fontSizeDip) {
    if (!dwriteFactory_) {
        return false;
    }
    const int safeSize = (fontSizeDip < 10) ? 10 : ((fontSizeDip > 20) ? 20 : fontSizeDip);
    if (textFormat_ && cachedFontSizeDip_ == safeSize) {
        return true;
    }

    Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
    HRESULT hr = dwriteFactory_->CreateTextFormat(
        L"Malgun Gothic",
        nullptr,
        DWRITE_FONT_WEIGHT_MEDIUM,
        DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        static_cast<float>(safeSize),
        L"ko-KR",
        format.GetAddressOf()
    );
    if (FAILED(hr)) {
        return false;
    }

    format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);

    textFormat_ = std::move(format);
    cachedFontSizeDip_ = safeSize;
    return true;
}

bool OverlayRenderer::EnsurePopupTextFormats() {
    if (popupTempFormat_ && popupTitleFormat_ && popupBodyFormat_ && popupSmallFormat_) {
        return true;
    }
    if (!dwriteFactory_) {
        return false;
    }

    auto makeFmt = [&](float sizeDip, DWRITE_FONT_WEIGHT weight, Microsoft::WRL::ComPtr<IDWriteTextFormat>& out) {
        if (out) return true;
        HRESULT hr = dwriteFactory_->CreateTextFormat(
            L"Malgun Gothic",
            nullptr,
            weight,
            DWRITE_FONT_STYLE_NORMAL,
            DWRITE_FONT_STRETCH_NORMAL,
            sizeDip,
            L"ko-KR",
            out.ReleaseAndGetAddressOf()
        );
        if (FAILED(hr)) return false;
        out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        out->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        return true;
    };

    return makeFmt(24.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, popupTempFormat_) &&
           makeFmt(13.5f, DWRITE_FONT_WEIGHT_SEMI_BOLD, popupTitleFormat_) &&
           makeFmt(12.0f, DWRITE_FONT_WEIGHT_NORMAL, popupBodyFormat_) &&
           makeFmt(10.5f, DWRITE_FONT_WEIGHT_NORMAL, popupSmallFormat_);
}

bool OverlayRenderer::EnsureSurface(int widthPx, int heightPx) {
    if (widthPx <= 0 || heightPx <= 0) {
        return false;
    }
    if (memDC_ && dibBitmap_ && surfaceWidth_ == widthPx && surfaceHeight_ == heightPx) {
        return true;
    }

    ReleaseSurface();

    HDC screenDC = GetDC(nullptr);
    memDC_ = CreateCompatibleDC(screenDC);
    ReleaseDC(nullptr, screenDC);
    if (!memDC_) {
        return false;
    }

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = widthPx;
    bmi.bmiHeader.biHeight = -heightPx;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    dibBitmap_ = CreateDIBSection(memDC_, &bmi, DIB_RGB_COLORS, &dibBits_, nullptr, 0);
    if (!dibBitmap_ || !dibBits_) {
        ReleaseSurface();
        return false;
    }

    oldBitmap_ = SelectObject(memDC_, dibBitmap_);
    surfaceWidth_ = widthPx;
    surfaceHeight_ = heightPx;
    return true;
}

void OverlayRenderer::ReleaseSurface() {
    if (memDC_ && oldBitmap_) {
        SelectObject(memDC_, oldBitmap_);
        oldBitmap_ = nullptr;
    }
    if (dibBitmap_) {
        DeleteObject(dibBitmap_);
        dibBitmap_ = nullptr;
    }
    if (memDC_) {
        DeleteDC(memDC_);
        memDC_ = nullptr;
    }
    dibBits_ = nullptr;
    surfaceWidth_ = 0;
    surfaceHeight_ = 0;
}

bool OverlayRenderer::EnsurePopupSurface(int widthPx, int heightPx) {
    if (widthPx <= 0 || heightPx <= 0) {
        return false;
    }
    if (popupMemDC_ && popupDibBitmap_ && popupSurfaceWidth_ == widthPx && popupSurfaceHeight_ == heightPx) {
        return true;
    }

    ReleasePopupSurface();

    HDC screenDC = GetDC(nullptr);
    popupMemDC_ = CreateCompatibleDC(screenDC);
    ReleaseDC(nullptr, screenDC);
    if (!popupMemDC_) {
        return false;
    }

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = widthPx;
    bmi.bmiHeader.biHeight = -heightPx;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    popupDibBitmap_ = CreateDIBSection(popupMemDC_, &bmi, DIB_RGB_COLORS, &popupDibBits_, nullptr, 0);
    if (!popupDibBitmap_ || !popupDibBits_) {
        ReleasePopupSurface();
        return false;
    }

    popupOldBitmap_ = SelectObject(popupMemDC_, popupDibBitmap_);
    popupSurfaceWidth_ = widthPx;
    popupSurfaceHeight_ = heightPx;
    return true;
}

void OverlayRenderer::ReleasePopupSurface() {
    if (popupMemDC_ && popupOldBitmap_) {
        SelectObject(popupMemDC_, popupOldBitmap_);
        popupOldBitmap_ = nullptr;
    }
    if (popupDibBitmap_) {
        DeleteObject(popupDibBitmap_);
        popupDibBitmap_ = nullptr;
    }
    if (popupMemDC_) {
        DeleteDC(popupMemDC_);
        popupMemDC_ = nullptr;
    }
    popupDibBits_ = nullptr;
    popupSurfaceWidth_ = 0;
    popupSurfaceHeight_ = 0;
}

void OverlayRenderer::DrawSunGlyph(float cx, float cy, float size, ID2D1SolidColorBrush* brush) {
    const float radius = size * 0.24f;
    const float innerRay = size * 0.34f;
    const float outerRay = size * 0.46f;
    const float strokeW = (size >= 14.0f) ? 1.35f : 1.05f;

    renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), brush);

    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> roundStroke;
    D2D1_STROKE_STYLE_PROPERTIES strokeProps = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND
    );
    d2dFactory_->CreateStrokeStyle(&strokeProps, nullptr, 0, roundStroke.GetAddressOf());

    constexpr int kRayCount = 8;
    for (int i = 0; i < kRayCount; ++i) {
        const float angle = (2.0f * std::numbers::pi_v<float> * static_cast<float>(i)) / static_cast<float>(kRayCount);
        const float cosA = std::cos(angle);
        const float sinA = std::sin(angle);
        renderTarget_->DrawLine(
            D2D1::Point2F(cx + cosA * innerRay, cy + sinA * innerRay),
            D2D1::Point2F(cx + cosA * outerRay, cy + sinA * outerRay),
            brush, strokeW, roundStroke.Get()
        );
    }
}

void OverlayRenderer::DrawMoonGlyph(float cx, float cy, float radius, ID2D1SolidColorBrush* brush) {
    Microsoft::WRL::ComPtr<ID2D1PathGeometry> resultGeo;
    Microsoft::WRL::ComPtr<ID2D1EllipseGeometry> outerEllipse;
    Microsoft::WRL::ComPtr<ID2D1EllipseGeometry> innerEllipse;
    if (FAILED(d2dFactory_->CreateEllipseGeometry(D2D1::Ellipse(D2D1::Point2F(cx, cy), radius, radius), outerEllipse.GetAddressOf())) ||
        FAILED(d2dFactory_->CreateEllipseGeometry(
            D2D1::Ellipse(D2D1::Point2F(cx + radius * 0.42f, cy - radius * 0.24f), radius * 0.82f, radius * 0.82f),
            innerEllipse.GetAddressOf())) ||
        FAILED(d2dFactory_->CreatePathGeometry(resultGeo.GetAddressOf()))) {
        return;
    }

    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(resultGeo->Open(sink.GetAddressOf()))) {
        return;
    }
    const HRESULT hr = outerEllipse->CombineWithGeometry(
        innerEllipse.Get(), D2D1_COMBINE_MODE_EXCLUDE, nullptr, sink.Get()
    );
    sink->Close();
    if (SUCCEEDED(hr)) {
        renderTarget_->FillGeometry(resultGeo.Get(), brush);
    }
}

void OverlayRenderer::DrawCloudGlyph(const D2D1_RECT_F& box, ID2D1SolidColorBrush* brush) {
    const float w = box.right - box.left;
    const float h = box.bottom - box.top;
    const float left = box.left;
    const float bottom = box.bottom;

    const float baseH = h * 0.44f;
    const float baseTop = bottom - baseH;
    const float rLeft = w * 0.22f;
    const float rMid = w * 0.27f;
    const float rRight = w * 0.20f;

    renderTarget_->FillRoundedRectangle(
        D2D1::RoundedRect(D2D1::RectF(left + w * 0.08f, baseTop, left + w * 0.92f, bottom), baseH * 0.5f, baseH * 0.5f),
        brush
    );
    renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(left + w * 0.28f, baseTop + baseH * 0.08f), rLeft, rLeft), brush);
    renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(left + w * 0.50f, baseTop - h * 0.10f), rMid, rMid), brush);
    renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(left + w * 0.74f, baseTop + baseH * 0.12f), rRight, rRight), brush);
}

void OverlayRenderer::DrawLightningGlyph(const D2D1_RECT_F& box, ID2D1SolidColorBrush* brush) {
    const float w = box.right - box.left;
    const float h = box.bottom - box.top;
    const float x = box.left;
    const float y = box.top;

    Microsoft::WRL::ComPtr<ID2D1PathGeometry> bolt;
    Microsoft::WRL::ComPtr<ID2D1GeometrySink> sink;
    if (FAILED(d2dFactory_->CreatePathGeometry(bolt.GetAddressOf())) || FAILED(bolt->Open(sink.GetAddressOf()))) {
        return;
    }

    sink->BeginFigure(D2D1::Point2F(x + w * 0.58f, y), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(D2D1::Point2F(x + w * 0.22f, y + h * 0.54f));
    sink->AddLine(D2D1::Point2F(x + w * 0.50f, y + h * 0.54f));
    sink->AddLine(D2D1::Point2F(x + w * 0.36f, y + h));
    sink->AddLine(D2D1::Point2F(x + w * 0.80f, y + h * 0.40f));
    sink->AddLine(D2D1::Point2F(x + w * 0.52f, y + h * 0.40f));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    sink->Close();

    renderTarget_->FillGeometry(bolt.Get(), brush);
}

void OverlayRenderer::DrawWeatherIcon(const D2D1_RECT_F& iconRect, WeatherIconKind iconKind, bool isLightTaskbar) {
    const float w = iconRect.right - iconRect.left;
    const float h = iconRect.bottom - iconRect.top;
    const float cx = (iconRect.left + iconRect.right) * 0.5f;
    const float cy = (iconRect.top + iconRect.bottom) * 0.5f;

    const D2D1_COLOR_F sunColor = isLightTaskbar ? D2D1::ColorF(0xE68A00, 1.0f) : D2D1::ColorF(0xFFD54F, 1.0f);
    const D2D1_COLOR_F moonColor = isLightTaskbar ? D2D1::ColorF(0x5C6BC0, 1.0f) : D2D1::ColorF(0xFFE082, 1.0f);
    const D2D1_COLOR_F cloudColor = isLightTaskbar ? D2D1::ColorF(0x607D8B, 1.0f) : D2D1::ColorF(0xECEFF1, 1.0f);
    const D2D1_COLOR_F rainColor = isLightTaskbar ? D2D1::ColorF(0x0288D1, 1.0f) : D2D1::ColorF(0x4FC3F7, 1.0f);
    const D2D1_COLOR_F snowColor = isLightTaskbar ? D2D1::ColorF(0x0277BD, 1.0f) : D2D1::ColorF(0xE1F5FE, 1.0f);
    const D2D1_COLOR_F boltColor = isLightTaskbar ? D2D1::ColorF(0xF57F17, 1.0f) : D2D1::ColorF(0xFFD54F, 1.0f);
    const D2D1_COLOR_F fogColor = isLightTaskbar ? D2D1::ColorF(0x546E7A, 1.0f) : D2D1::ColorF(0xB0BEC5, 1.0f);

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> primaryBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> secondaryBrush;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> roundStroke;

    D2D1_STROKE_STYLE_PROPERTIES strokeProps = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND
    );
    d2dFactory_->CreateStrokeStyle(&strokeProps, nullptr, 0, roundStroke.GetAddressOf());

    switch (iconKind) {
    case WeatherIconKind::ClearDay:
        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(sunColor, primaryBrush.GetAddressOf()))) {
            DrawSunGlyph(cx, cy, w, primaryBrush.Get());
        }
        break;

    case WeatherIconKind::ClearNight:
        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(moonColor, primaryBrush.GetAddressOf()))) {
            DrawMoonGlyph(cx + w * 0.03f, cy, w * 0.36f, primaryBrush.Get());
        }
        break;

    case WeatherIconKind::PartlyCloudyDay:
        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(sunColor, primaryBrush.GetAddressOf())) &&
            SUCCEEDED(renderTarget_->CreateSolidColorBrush(cloudColor, secondaryBrush.GetAddressOf()))) {
            DrawSunGlyph(iconRect.left + w * 0.34f, iconRect.top + h * 0.34f, w * 0.62f, primaryBrush.Get());
            DrawCloudGlyph(
                D2D1::RectF(iconRect.left + w * 0.14f, iconRect.top + h * 0.30f, iconRect.right, iconRect.bottom - h * 0.08f),
                secondaryBrush.Get()
            );
        }
        break;

    case WeatherIconKind::PartlyCloudyNight:
        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(moonColor, primaryBrush.GetAddressOf())) &&
            SUCCEEDED(renderTarget_->CreateSolidColorBrush(cloudColor, secondaryBrush.GetAddressOf()))) {
            DrawMoonGlyph(iconRect.left + w * 0.34f, iconRect.top + h * 0.33f, w * 0.24f, primaryBrush.Get());
            DrawCloudGlyph(
                D2D1::RectF(iconRect.left + w * 0.14f, iconRect.top + h * 0.30f, iconRect.right, iconRect.bottom - h * 0.08f),
                secondaryBrush.Get()
            );
        }
        break;

    case WeatherIconKind::Cloudy:
    case WeatherIconKind::Unknown:
        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(cloudColor, primaryBrush.GetAddressOf()))) {
            DrawCloudGlyph(
                D2D1::RectF(iconRect.left + w * 0.04f, iconRect.top + h * 0.20f, iconRect.right - w * 0.04f, iconRect.bottom - h * 0.16f),
                primaryBrush.Get()
            );
        }
        break;

    case WeatherIconKind::Fog:
        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(cloudColor, primaryBrush.GetAddressOf())) &&
            SUCCEEDED(renderTarget_->CreateSolidColorBrush(fogColor, secondaryBrush.GetAddressOf()))) {
            DrawCloudGlyph(
                D2D1::RectF(iconRect.left + w * 0.08f, iconRect.top + h * 0.12f, iconRect.right - w * 0.08f, iconRect.top + h * 0.62f),
                primaryBrush.Get()
            );
            const float strokeW = std::max(1.2f, h * 0.085f);
            renderTarget_->DrawLine(
                D2D1::Point2F(iconRect.left + w * 0.12f, iconRect.top + h * 0.75f),
                D2D1::Point2F(iconRect.right - w * 0.10f, iconRect.top + h * 0.75f),
                secondaryBrush.Get(), strokeW, roundStroke.Get()
            );
            renderTarget_->DrawLine(
                D2D1::Point2F(iconRect.left + w * 0.20f, iconRect.top + h * 0.90f),
                D2D1::Point2F(iconRect.right - w * 0.18f, iconRect.top + h * 0.90f),
                secondaryBrush.Get(), strokeW, roundStroke.Get()
            );
        }
        break;

    case WeatherIconKind::Rain:
        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(cloudColor, primaryBrush.GetAddressOf())) &&
            SUCCEEDED(renderTarget_->CreateSolidColorBrush(rainColor, secondaryBrush.GetAddressOf()))) {
            DrawCloudGlyph(
                D2D1::RectF(iconRect.left + w * 0.06f, iconRect.top + h * 0.08f, iconRect.right - w * 0.06f, iconRect.top + h * 0.62f),
                primaryBrush.Get()
            );
            const float strokeW = std::max(1.15f, h * 0.08f);
            for (int i = 0; i < 3; ++i) {
                const float dx = iconRect.left + w * (0.28f + 0.22f * static_cast<float>(i));
                renderTarget_->DrawLine(
                    D2D1::Point2F(dx, iconRect.top + h * 0.72f),
                    D2D1::Point2F(dx - w * 0.08f, iconRect.top + h * 0.92f),
                    secondaryBrush.Get(), strokeW, roundStroke.Get()
                );
            }
        }
        break;

    case WeatherIconKind::Snow:
        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(cloudColor, primaryBrush.GetAddressOf())) &&
            SUCCEEDED(renderTarget_->CreateSolidColorBrush(snowColor, secondaryBrush.GetAddressOf()))) {
            DrawCloudGlyph(
                D2D1::RectF(iconRect.left + w * 0.06f, iconRect.top + h * 0.08f, iconRect.right - w * 0.06f, iconRect.top + h * 0.62f),
                primaryBrush.Get()
            );
            const float dotR = std::max(1.0f, w * 0.065f);
            renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(iconRect.left + w * 0.28f, iconRect.top + h * 0.78f), dotR, dotR), secondaryBrush.Get());
            renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(iconRect.left + w * 0.50f, iconRect.top + h * 0.88f), dotR, dotR), secondaryBrush.Get());
            renderTarget_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(iconRect.left + w * 0.72f, iconRect.top + h * 0.78f), dotR, dotR), secondaryBrush.Get());
        }
        break;

    case WeatherIconKind::Thunder:
        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(cloudColor, primaryBrush.GetAddressOf())) &&
            SUCCEEDED(renderTarget_->CreateSolidColorBrush(boltColor, secondaryBrush.GetAddressOf()))) {
            DrawCloudGlyph(
                D2D1::RectF(iconRect.left + w * 0.06f, iconRect.top + h * 0.06f, iconRect.right - w * 0.06f, iconRect.top + h * 0.58f),
                primaryBrush.Get()
            );
            DrawLightningGlyph(
                D2D1::RectF(iconRect.left + w * 0.28f, iconRect.top + h * 0.46f, iconRect.left + w * 0.72f, iconRect.bottom),
                secondaryBrush.Get()
            );
        }
        break;
    }
}

void OverlayRenderer::DrawCardFrame(float widthDip, float heightDip, float marginDip, bool isLightTheme) {
    const D2D1_ROUNDED_RECT shadowRect = D2D1::RoundedRect(
        D2D1::RectF(marginDip, marginDip + 1.5f, widthDip - marginDip, heightDip - marginDip + 1.5f),
        10.0f, 10.0f
    );
    const D2D1_ROUNDED_RECT cardRect = D2D1::RoundedRect(
        D2D1::RectF(marginDip, marginDip, widthDip - marginDip, heightDip - marginDip),
        10.0f, 10.0f
    );

    const D2D1_COLOR_F shadowColor = isLightTheme
        ? D2D1::ColorF(0x000000, 0.14f)
        : D2D1::ColorF(0x000000, 0.36f);
    const D2D1_COLOR_F bgColor = isLightTheme
        ? D2D1::ColorF(0xF9FAFC, 0.97f)
        : D2D1::ColorF(0x202226, 0.96f);
    const D2D1_COLOR_F borderColor = isLightTheme
        ? D2D1::ColorF(0x000000, 0.13f)
        : D2D1::ColorF(0xFFFFFF, 0.14f);

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(shadowColor, brush.GetAddressOf()))) {
        renderTarget_->FillRoundedRectangle(shadowRect, brush.Get());
    }
    if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(bgColor, brush.GetAddressOf()))) {
        renderTarget_->FillRoundedRectangle(cardRect, brush.Get());
    }
    if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(borderColor, brush.GetAddressOf()))) {
        renderTarget_->DrawRoundedRectangle(cardRect, brush.Get(), 1.0f);
    }
}

void OverlayRenderer::DrawPopupText(
    const std::wstring& text,
    const D2D1_RECT_F& rect,
    IDWriteTextFormat* format,
    const D2D1_COLOR_F& color,
    DWRITE_TEXT_ALIGNMENT align
) {
    if (!format || text.empty()) {
        return;
    }
    format->SetTextAlignment(align);
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush;
    if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(color, brush.GetAddressOf()))) {
        renderTarget_->DrawTextW(
            text.c_str(),
            static_cast<UINT32>(text.size()),
            format,
            rect,
            brush.Get(),
            D2D1_DRAW_TEXT_OPTIONS_CLIP
        );
    }
}

SIZE OverlayRenderer::MeasureHoverPopupPx(UINT dpi) const {
    const float scale = static_cast<float>(dpi > 0 ? dpi : 96) / 96.0f;
    return {
        static_cast<LONG>(std::ceil(kHoverWidthDip * scale)),
        static_cast<LONG>(std::ceil(kHoverHeightDip * scale))
    };
}

SIZE OverlayRenderer::MeasureDetailPopupPx(UINT dpi) const {
    const float scale = static_cast<float>(dpi > 0 ? dpi : 96) / 96.0f;
    return {
        static_cast<LONG>(std::ceil(kDetailWidthDip * scale)),
        static_cast<LONG>(std::ceil(kDetailHeightDip * scale))
    };
}

SIZE OverlayRenderer::MeasureContextMenuPx(const std::vector<ContextMenuItem>& items, UINT dpi) const {
    const float scale = static_cast<float>(dpi > 0 ? dpi : 96) / 96.0f;
    float totalH = kCardMarginDip * 2.0f + kMenuPadYDip * 2.0f;
    for (const auto& item : items) {
        totalH += item.separator ? kMenuSepHDip : kMenuItemHDip;
    }
    return {
        static_cast<LONG>(std::ceil(kMenuWidthDip * scale)),
        static_cast<LONG>(std::ceil(totalH * scale))
    };
}

RenderResult OverlayRenderer::RenderContextMenu(
    HWND hwnd,
    const std::vector<ContextMenuItem>& items,
    int hoveredIndex,
    bool isLightTheme,
    UINT dpi,
    POINT screenPos
) {
    RenderResult result;
    if (!d2dFactory_ || !dwriteFactory_ || !renderTarget_ || !EnsurePopupTextFormats()) {
        return result;
    }

    const UINT safeDpi = (dpi > 0) ? dpi : 96;
    const SIZE sz = MeasureContextMenuPx(items, safeDpi);
    if (!EnsurePopupSurface(sz.cx, sz.cy)) {
        return result;
    }

    float heightDip = kCardMarginDip * 2.0f + kMenuPadYDip * 2.0f;
    for (const auto& item : items) {
        heightDip += item.separator ? kMenuSepHDip : kMenuItemHDip;
    }

    std::memset(popupDibBits_, 0, static_cast<size_t>(sz.cx) * static_cast<size_t>(sz.cy) * 4);

    RECT bindRect = { 0, 0, sz.cx, sz.cy };
    if (FAILED(renderTarget_->BindDC(popupMemDC_, &bindRect))) {
        return result;
    }

    renderTarget_->SetDpi(static_cast<float>(safeDpi), static_cast<float>(safeDpi));
    renderTarget_->BeginDraw();
    renderTarget_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    DrawCardFrame(kMenuWidthDip, heightDip, kCardMarginDip, isLightTheme);

    const D2D1_COLOR_F textPrimary = isLightTheme ? D2D1::ColorF(0x181A1F, 1.0f) : D2D1::ColorF(0xF3F5F8, 1.0f);
    const D2D1_COLOR_F accent = isLightTheme ? D2D1::ColorF(0x0277BD, 1.0f) : D2D1::ColorF(0x4FC3F7, 1.0f);
    const D2D1_COLOR_F hoverBg = isLightTheme ? D2D1::ColorF(0x000000, 0.06f) : D2D1::ColorF(0xFFFFFF, 0.09f);
    const D2D1_COLOR_F divider = isLightTheme ? D2D1::ColorF(0x000000, 0.09f) : D2D1::ColorF(0xFFFFFF, 0.10f);

    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> hoverBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> divBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> accentBrush;
    renderTarget_->CreateSolidColorBrush(hoverBg, hoverBrush.GetAddressOf());
    renderTarget_->CreateSolidColorBrush(divider, divBrush.GetAddressOf());
    renderTarget_->CreateSolidColorBrush(accent, accentBrush.GetAddressOf());

    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> roundStroke;
    D2D1_STROKE_STYLE_PROPERTIES sp = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND
    );
    d2dFactory_->CreateStrokeStyle(&sp, nullptr, 0, roundStroke.GetAddressOf());

    float curY = kCardMarginDip + kMenuPadYDip;
    for (size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];
        if (item.separator) {
            if (divBrush) {
                const float midY = curY + kMenuSepHDip * 0.5f;
                renderTarget_->DrawLine(
                    D2D1::Point2F(kCardMarginDip + 12.0f, midY),
                    D2D1::Point2F(kMenuWidthDip - kCardMarginDip - 12.0f, midY),
                    divBrush.Get(), 1.0f
                );
            }
            curY += kMenuSepHDip;
            continue;
        }

        if (static_cast<int>(i) == hoveredIndex && hoverBrush) {
            renderTarget_->FillRoundedRectangle(
                D2D1::RoundedRect(
                    D2D1::RectF(kCardMarginDip + 6.0f, curY + 1.0f, kMenuWidthDip - kCardMarginDip - 6.0f, curY + kMenuItemHDip - 1.0f),
                    6.0f, 6.0f
                ),
                hoverBrush.Get()
            );
        }

        if (item.checked && accentBrush) {
            const float cx = kCardMarginDip + 18.0f;
            const float cy = curY + kMenuItemHDip * 0.5f;
            renderTarget_->DrawLine(D2D1::Point2F(cx - 4.0f, cy), D2D1::Point2F(cx - 1.0f, cy + 3.2f), accentBrush.Get(), 1.6f, roundStroke.Get());
            renderTarget_->DrawLine(D2D1::Point2F(cx - 1.0f, cy + 3.2f), D2D1::Point2F(cx + 4.5f, cy - 3.2f), accentBrush.Get(), 1.6f, roundStroke.Get());
        }

        DrawPopupText(
            item.label,
            D2D1::RectF(kCardMarginDip + 32.0f, curY, kMenuWidthDip - kCardMarginDip - 12.0f, curY + kMenuItemHDip),
            popupBodyFormat_.Get(),
            textPrimary,
            DWRITE_TEXT_ALIGNMENT_LEADING
        );

        curY += kMenuItemHDip;
    }

    if (FAILED(renderTarget_->EndDraw())) {
        return result;
    }

    POINT srcPt = { 0, 0 };
    SIZE wndSize = sz;
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    HDC screenDC = GetDC(nullptr);
    BOOL ok = UpdateLayeredWindow(hwnd, screenDC, const_cast<POINT*>(&screenPos), &wndSize, popupMemDC_, &srcPt, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screenDC);

    if (ok) {
        result.success = true;
        result.widthPx = sz.cx;
        result.heightPx = sz.cy;
    }
    return result;
}

RenderResult OverlayRenderer::RenderHoverPopup(HWND hwnd, const PopupRenderContext& ctx, POINT screenPos) {
    RenderResult result;
    if (!d2dFactory_ || !dwriteFactory_ || !renderTarget_ || !EnsurePopupTextFormats()) {
        return result;
    }

    const UINT safeDpi = (ctx.dpi > 0) ? ctx.dpi : 96;
    const SIZE sz = MeasureHoverPopupPx(safeDpi);
    if (!EnsurePopupSurface(sz.cx, sz.cy)) {
        return result;
    }

    std::memset(popupDibBits_, 0, static_cast<size_t>(sz.cx) * static_cast<size_t>(sz.cy) * 4);

    RECT bindRect = { 0, 0, sz.cx, sz.cy };
    if (FAILED(renderTarget_->BindDC(popupMemDC_, &bindRect))) {
        return result;
    }

    renderTarget_->SetDpi(static_cast<float>(safeDpi), static_cast<float>(safeDpi));
    renderTarget_->BeginDraw();
    renderTarget_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    DrawCardFrame(kHoverWidthDip, kHoverHeightDip, kCardMarginDip, ctx.isLightTheme);

    const D2D1_COLOR_F primary = ctx.isLightTheme ? D2D1::ColorF(0x181A1F, 1.0f) : D2D1::ColorF(0xF5F7FA, 1.0f);
    const D2D1_COLOR_F muted = ctx.isLightTheme ? D2D1::ColorF(0x5A6270, 1.0f) : D2D1::ColorF(0xA6B0BE, 1.0f);
    const D2D1_COLOR_F divider = ctx.isLightTheme ? D2D1::ColorF(0x000000, 0.09f) : D2D1::ColorF(0xFFFFFF, 0.10f);

    const float padL = kCardMarginDip + 16.0f;
    const float padR = kHoverWidthDip - kCardMarginDip - 16.0f;

    // 상단: 동네 이름 + 마지막 갱신 시각
    DrawPopupText(ctx.locationName, D2D1::RectF(padL, 14.0f, padR - 86.0f, 32.0f), popupTitleFormat_.Get(), primary);
    const std::wstring updText = L"갱신 " + FormatLocalTimeHHMM(ctx.weather.fetchedAtEpochSec);
    DrawPopupText(updText, D2D1::RectF(padR - 86.0f, 14.0f, padR, 32.0f), popupSmallFormat_.Get(), muted, DWRITE_TEXT_ALIGNMENT_TRAILING);

    if (ctx.weather.valid) {
        // 아이콘 + 현재 기온 + 상태/체감
        DrawWeatherIcon(D2D1::RectF(padL, 38.0f, padL + 36.0f, 74.0f), ctx.weather.EffectiveIconKind(), ctx.isLightTheme);
        DrawPopupText(FormatTempOneDecimal(ctx.weather.temperature2m), D2D1::RectF(padL + 46.0f, 36.0f, padL + 136.0f, 68.0f), popupTempFormat_.Get(), primary);
        DrawPopupText(ctx.weather.EffectiveConditionText(), D2D1::RectF(padL + 138.0f, 38.0f, padR, 56.0f), popupTitleFormat_.Get(), primary, DWRITE_TEXT_ALIGNMENT_TRAILING);
        const std::wstring feels = L"체감 " + FormatTempOneDecimal(ctx.weather.apparentTemperature);
        DrawPopupText(feels, D2D1::RectF(padL + 138.0f, 56.0f, padR, 74.0f), popupSmallFormat_.Get(), muted, DWRITE_TEXT_ALIGNMENT_TRAILING);

        // 구분선
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> divBrush;
        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(divider, divBrush.GetAddressOf()))) {
            renderTarget_->DrawLine(D2D1::Point2F(padL, 82.0f), D2D1::Point2F(padR, 82.0f), divBrush.Get(), 1.0f);
        }

        // 오늘 최고/최저
        std::wstring hiLo = L"오늘  최고 --° / 최저 --°";
        if (!ctx.weather.daily.empty()) {
            hiLo = L"오늘  최고 " + FormatTempShortRounded(ctx.weather.daily[0].tempMax) +
                   L"  /  최저 " + FormatTempShortRounded(ctx.weather.daily[0].tempMin);
        }
        DrawPopupText(hiLo, D2D1::RectF(padL, 86.0f, padR, 104.0f), popupBodyFormat_.Get(), primary);

        // 습도 · 풍속
        const std::wstring hw = L"습도 " + std::to_wstring(ctx.weather.relativeHumidity) +
                                L"%   ·   풍속 " + FormatWindSpeed(ctx.weather.windSpeed10m);
        DrawPopupText(hw, D2D1::RectF(padL, 104.0f, padR, 122.0f), popupSmallFormat_.Get(), muted);
    } else {
        DrawPopupText(L"날씨 정보를 불러오는 중입니다...", D2D1::RectF(padL, 54.0f, padR, 86.0f), popupBodyFormat_.Get(), muted, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    if (FAILED(renderTarget_->EndDraw())) {
        return result;
    }

    POINT srcPt = { 0, 0 };
    SIZE wndSize = sz;
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    HDC screenDC = GetDC(nullptr);
    BOOL ok = UpdateLayeredWindow(hwnd, screenDC, const_cast<POINT*>(&screenPos), &wndSize, popupMemDC_, &srcPt, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screenDC);

    if (ok) {
        result.success = true;
        result.widthPx = sz.cx;
        result.heightPx = sz.cy;
    }
    return result;
}

RenderResult OverlayRenderer::RenderDetailPopup(HWND hwnd, const PopupRenderContext& ctx, POINT screenPos) {
    RenderResult result;
    if (!d2dFactory_ || !dwriteFactory_ || !renderTarget_ || !EnsurePopupTextFormats()) {
        return result;
    }

    const UINT safeDpi = (ctx.dpi > 0) ? ctx.dpi : 96;
    const SIZE sz = MeasureDetailPopupPx(safeDpi);
    if (!EnsurePopupSurface(sz.cx, sz.cy)) {
        return result;
    }

    std::memset(popupDibBits_, 0, static_cast<size_t>(sz.cx) * static_cast<size_t>(sz.cy) * 4);

    RECT bindRect = { 0, 0, sz.cx, sz.cy };
    if (FAILED(renderTarget_->BindDC(popupMemDC_, &bindRect))) {
        return result;
    }

    renderTarget_->SetDpi(static_cast<float>(safeDpi), static_cast<float>(safeDpi));
    renderTarget_->BeginDraw();
    renderTarget_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));

    DrawCardFrame(kDetailWidthDip, kDetailHeightDip, kCardMarginDip, ctx.isLightTheme);

    const D2D1_COLOR_F primary = ctx.isLightTheme ? D2D1::ColorF(0x181A1F, 1.0f) : D2D1::ColorF(0xF5F7FA, 1.0f);
    const D2D1_COLOR_F muted = ctx.isLightTheme ? D2D1::ColorF(0x5A6270, 1.0f) : D2D1::ColorF(0xA6B0BE, 1.0f);
    const D2D1_COLOR_F divider = ctx.isLightTheme ? D2D1::ColorF(0x000000, 0.09f) : D2D1::ColorF(0xFFFFFF, 0.10f);
    const D2D1_COLOR_F precipColor = ctx.isLightTheme ? D2D1::ColorF(0x0277BD, 1.0f) : D2D1::ColorF(0x4FC3F7, 1.0f);

    const float padL = kCardMarginDip + 16.0f;
    const float padR = kDetailWidthDip - kCardMarginDip - 16.0f;

    // 상단 현재 날씨 요약
    DrawPopupText(ctx.locationName, D2D1::RectF(padL, 14.0f, padR - 110.0f, 34.0f), popupTitleFormat_.Get(), primary);
    const std::wstring upd = L"갱신 " + FormatLocalTimeHHMM(ctx.weather.fetchedAtEpochSec);
    DrawPopupText(upd, D2D1::RectF(padR - 110.0f, 14.0f, padR, 34.0f), popupSmallFormat_.Get(), muted, DWRITE_TEXT_ALIGNMENT_TRAILING);

    if (ctx.weather.valid) {
        DrawWeatherIcon(D2D1::RectF(padL, 38.0f, padL + 40.0f, 78.0f), ctx.weather.EffectiveIconKind(), ctx.isLightTheme);
        DrawPopupText(FormatTempOneDecimal(ctx.weather.temperature2m), D2D1::RectF(padL + 48.0f, 36.0f, padL + 150.0f, 68.0f), popupTempFormat_.Get(), primary);
        DrawPopupText(ctx.weather.EffectiveConditionText(), D2D1::RectF(padL + 152.0f, 38.0f, padR, 58.0f), popupTitleFormat_.Get(), primary, DWRITE_TEXT_ALIGNMENT_TRAILING);

        const std::wstring sub = L"체감 " + FormatTempOneDecimal(ctx.weather.apparentTemperature) +
                                 L"  ·  습도 " + std::to_wstring(ctx.weather.relativeHumidity) +
                                 L"%  ·  풍속 " + FormatWindSpeed(ctx.weather.windSpeed10m);
        DrawPopupText(sub, D2D1::RectF(padL + 48.0f, 66.0f, padR, 84.0f), popupSmallFormat_.Get(), muted);

        // 구분선
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> divBrush;
        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(divider, divBrush.GetAddressOf()))) {
            renderTarget_->DrawLine(D2D1::Point2F(padL, 92.0f), D2D1::Point2F(padR, 92.0f), divBrush.Get(), 1.0f);
        }

        // 3일 예보 (오늘 / 내일 / 모레)
        DrawPopupText(L"3일 예보", D2D1::RectF(padL, 98.0f, padR, 114.0f), popupSmallFormat_.Get(), muted);

        const size_t rowCount = (ctx.weather.daily.size() < 3) ? ctx.weather.daily.size() : 3;
        float rowY = 118.0f;
        constexpr float kRowH = 32.0f;
        for (size_t i = 0; i < rowCount; ++i) {
            const auto& d = ctx.weather.daily[i];
            const std::wstring dateLabel = FormatDailyRowDate(d.date, i);
            DrawPopupText(dateLabel, D2D1::RectF(padL, rowY, padL + 96.0f, rowY + kRowH), popupBodyFormat_.Get(), primary);

            DrawWeatherIcon(D2D1::RectF(padL + 98.0f, rowY + 6.0f, padL + 118.0f, rowY + 26.0f), MapWmoToIcon(d.weatherCode, true), ctx.isLightTheme);
            DrawPopupText(MapWmoToKorean(d.weatherCode), D2D1::RectF(padL + 123.0f, rowY, padL + 188.0f, rowY + kRowH), popupSmallFormat_.Get(), muted);

            const std::wstring hiLo = FormatTempShortRounded(d.tempMax) + L" / " + FormatTempShortRounded(d.tempMin);
            DrawPopupText(hiLo, D2D1::RectF(padL + 186.0f, rowY, padR - 46.0f, rowY + kRowH), popupBodyFormat_.Get(), primary, DWRITE_TEXT_ALIGNMENT_TRAILING);

            const std::wstring pop = std::to_wstring(d.precipProbMax) + L"%";
            DrawPopupText(
                pop,
                D2D1::RectF(padR - 42.0f, rowY, padR, rowY + kRowH),
                popupSmallFormat_.Get(),
                (d.precipProbMax >= 30) ? precipColor : muted,
                DWRITE_TEXT_ALIGNMENT_TRAILING
            );
            rowY += kRowH;
        }
    } else {
        DrawPopupText(L"날씨 정보를 불러오는 중입니다...", D2D1::RectF(padL, 96.0f, padR, 148.0f), popupBodyFormat_.Get(), muted, DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    // 하단 구분선 + 출처 표기
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> divBrush;
    if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(divider, divBrush.GetAddressOf()))) {
        renderTarget_->DrawLine(D2D1::Point2F(padL, 222.0f), D2D1::Point2F(padR, 222.0f), divBrush.Get(), 1.0f);
    }

    std::wstring attribution = L"Weather data by Open-Meteo";
    if (ctx.usingKmaKey || ctx.weather.hasKmaOverride) {
        attribution += L"  ·  하늘 상태: 기상청";
    }
    DrawPopupText(attribution, D2D1::RectF(padL, 226.0f, padR, 246.0f), popupSmallFormat_.Get(), muted, DWRITE_TEXT_ALIGNMENT_CENTER);

    if (FAILED(renderTarget_->EndDraw())) {
        return result;
    }

    POINT srcPt = { 0, 0 };
    SIZE wndSize = sz;
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    HDC screenDC = GetDC(nullptr);
    BOOL ok = UpdateLayeredWindow(hwnd, screenDC, const_cast<POINT*>(&screenPos), &wndSize, popupMemDC_, &srcPt, 0, &blend, ULW_ALPHA);
    ReleaseDC(nullptr, screenDC);

    if (ok) {
        result.success = true;
        result.widthPx = sz.cx;
        result.heightPx = sz.cy;
    }
    return result;
}

RenderResult OverlayRenderer::RenderToLayeredWindow(
    HWND hwnd,
    WeatherIconKind iconKind,
    const std::wstring& text,
    int fontSizeDip,
    UINT dpi,
    bool isLightTaskbar,
    POINT* optionalScreenPos
) {
    RenderResult result;
    if (!d2dFactory_ || !dwriteFactory_ || !renderTarget_) {
        return result;
    }

    if (!EnsureTextFormat(fontSizeDip)) {
        return result;
    }

    const UINT safeDpi = (dpi > 0) ? dpi : 96;
    const float scale = static_cast<float>(safeDpi) / 96.0f;

    constexpr float kPaddingXDip = 4.0f;
    constexpr float kPaddingYDip = 3.0f;
    const float iconSizeDip = std::round(static_cast<float>(cachedFontSizeDip_) * (16.0f / 13.0f));
    constexpr float kIconTextGapDip = 5.0f;

    Microsoft::WRL::ComPtr<IDWriteTextLayout> textLayout;
    float textWidthDip = 0.0f;
    float textHeightDip = 0.0f;
    const bool hasText = !text.empty();

    if (hasText) {
        HRESULT hr = dwriteFactory_->CreateTextLayout(
            text.c_str(),
            static_cast<UINT32>(text.size()),
            textFormat_.Get(),
            1024.0f,
            1024.0f,
            textLayout.GetAddressOf()
        );
        if (FAILED(hr)) {
            return result;
        }

        DWRITE_TEXT_METRICS metrics = {};
        hr = textLayout->GetMetrics(&metrics);
        if (FAILED(hr)) {
            return result;
        }

        textWidthDip = std::ceil(metrics.widthIncludingTrailingWhitespace);
        textHeightDip = std::ceil(metrics.height);
    }

    const float contentHeightDip = (textHeightDip > iconSizeDip) ? textHeightDip : iconSizeDip;
    const float totalWidthDip = hasText
        ? (kPaddingXDip + iconSizeDip + kIconTextGapDip + textWidthDip + kPaddingXDip)
        : (kPaddingXDip + iconSizeDip + kPaddingXDip);
    const float totalHeightDip = contentHeightDip + (kPaddingYDip * 2.0f);

    if (hasText) {
        textLayout->SetMaxWidth(textWidthDip + 4.0f);
        textLayout->SetMaxHeight(totalHeightDip);
        textLayout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    const int widthPx = static_cast<int>(std::ceil(totalWidthDip * scale));
    const int heightPx = static_cast<int>(std::ceil(totalHeightDip * scale));

    if (!EnsureSurface(widthPx, heightPx)) {
        return result;
    }

    std::memset(dibBits_, 0, static_cast<size_t>(widthPx) * static_cast<size_t>(heightPx) * 4);

    RECT bindRect = { 0, 0, widthPx, heightPx };
    HRESULT hr = renderTarget_->BindDC(memDC_, &bindRect);
    if (FAILED(hr)) {
        return result;
    }

    renderTarget_->SetDpi(static_cast<float>(safeDpi), static_cast<float>(safeDpi));

    renderTarget_->BeginDraw();
    // 투명 배경(alpha 1/255): 시각적으로 완전 투명하면서도 글자 사이 빈 공간의 호버·클릭 히트 테스트를 안정화
    renderTarget_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f / 255.0f));

    const float iconTop = (totalHeightDip - iconSizeDip) * 0.5f;
    const D2D1_RECT_F iconRect = D2D1::RectF(
        kPaddingXDip,
        iconTop,
        kPaddingXDip + iconSizeDip,
        iconTop + iconSizeDip
    );
    DrawWeatherIcon(iconRect, iconKind, isLightTaskbar);

    if (hasText) {
        const float textLeft = kPaddingXDip + iconSizeDip + kIconTextGapDip;

        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> textBrush;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> shadowBrush;

        const D2D1_COLOR_F textColor = isLightTaskbar
            ? D2D1::ColorF(0x1A1A1A, 1.0f)
            : D2D1::ColorF(0xFFFFFF, 0.96f);
        const D2D1_COLOR_F shadowColor = isLightTaskbar
            ? D2D1::ColorF(0xFFFFFF, 0.35f)
            : D2D1::ColorF(0x000000, 0.45f);

        if (SUCCEEDED(renderTarget_->CreateSolidColorBrush(shadowColor, shadowBrush.GetAddressOf())) &&
            SUCCEEDED(renderTarget_->CreateSolidColorBrush(textColor, textBrush.GetAddressOf()))) {
            renderTarget_->DrawTextLayout(
                D2D1::Point2F(textLeft, 0.8f),
                textLayout.Get(),
                shadowBrush.Get(),
                D2D1_DRAW_TEXT_OPTIONS_NONE
            );
            renderTarget_->DrawTextLayout(
                D2D1::Point2F(textLeft, 0.0f),
                textLayout.Get(),
                textBrush.Get(),
                D2D1_DRAW_TEXT_OPTIONS_NONE
            );
        }
    }

    hr = renderTarget_->EndDraw();
    if (FAILED(hr)) {
        return result;
    }

    POINT srcPt = { 0, 0 };
    SIZE wndSize = { widthPx, heightPx };
    BLENDFUNCTION blend = {};
    blend.BlendOp = AC_SRC_OVER;
    blend.BlendFlags = 0;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;

    HDC screenDC = GetDC(nullptr);
    BOOL updated = UpdateLayeredWindow(
        hwnd,
        screenDC,
        optionalScreenPos,
        &wndSize,
        memDC_,
        &srcPt,
        0,
        &blend,
        ULW_ALPHA
    );
    ReleaseDC(nullptr, screenDC);

    if (!updated) {
        return result;
    }

    result.success = true;
    result.widthPx = widthPx;
    result.heightPx = heightPx;
    return result;
}

HICON OverlayRenderer::CreateTrayWeatherIcon(UINT sizePx, WeatherIconKind iconKind, bool isLightTaskbar) {
    if (!d2dFactory_ || !renderTarget_) {
        return nullptr;
    }

    const int dim = static_cast<int>((sizePx >= 16) ? sizePx : 16);

    HDC screenDC = GetDC(nullptr);
    HDC iconDC = CreateCompatibleDC(screenDC);
    ReleaseDC(nullptr, screenDC);
    if (!iconDC) {
        return nullptr;
    }

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = dim;
    bmi.bmiHeader.biHeight = -dim;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP colorBmp = CreateDIBSection(iconDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!colorBmp || !bits) {
        DeleteDC(iconDC);
        return nullptr;
    }

    std::memset(bits, 0, static_cast<size_t>(dim) * static_cast<size_t>(dim) * 4);
    HGDIOBJ oldBmp = SelectObject(iconDC, colorBmp);

    RECT bindRect = { 0, 0, dim, dim };
    HICON hIcon = nullptr;
    if (SUCCEEDED(renderTarget_->BindDC(iconDC, &bindRect))) {
        renderTarget_->SetDpi(96.0f, 96.0f);
        renderTarget_->BeginDraw();
        renderTarget_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        const float pad = static_cast<float>(dim) * 0.06f;
        DrawWeatherIcon(
            D2D1::RectF(pad, pad, static_cast<float>(dim) - pad, static_cast<float>(dim) - pad),
            iconKind,
            isLightTaskbar
        );
        if (SUCCEEDED(renderTarget_->EndDraw())) {
            HBITMAP maskBmp = CreateBitmap(dim, dim, 1, 1, nullptr);
            if (maskBmp) {
                ICONINFO ii = {};
                ii.fIcon = TRUE;
                ii.hbmMask = maskBmp;
                ii.hbmColor = colorBmp;
                hIcon = CreateIconIndirect(&ii);
                DeleteObject(maskBmp);
            }
        }
    }

    SelectObject(iconDC, oldBmp);
    DeleteObject(colorBmp);
    DeleteDC(iconDC);
    return hIcon;
}
