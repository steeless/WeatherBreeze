#pragma once

#include "config.h"
#include "context_menu.h"
#include "monitor_manager.h"
#include "popup_window.h"
#include "renderer.h"
#include "settings_window.h"
#include "weather_model.h"
#include "weather_service.h"

#include <windows.h>

#include <memory>
#include <string>

class OverlayWindow {
public:
    explicit OverlayWindow(AppConfig& config);
    ~OverlayWindow();

    OverlayWindow(const OverlayWindow&) = delete;
    OverlayWindow& operator=(const OverlayWindow&) = delete;

    bool Create(HINSTANCE hInstance);
    HWND GetHwnd() const { return hwnd_; }
    HWND GetSettingsHwnd() const { return settingsWindow_ ? settingsWindow_->GetHwnd() : nullptr; }
    bool HandleSettingsEnterKey() { return settingsWindow_ && settingsWindow_->HandleDialogEnterKey(); }
    bool HandleSettingsSpecialKey(WPARAM vkCode) { return settingsWindow_ && settingsWindow_->HandleDialogSpecialKey(vkCode); }

    void OpenSettings();
    void ApplyPreviewConfig();
    PositionRangeDip QueryPositionRanges() const;
    bool ResolveIsLightAppTheme() const;

private:
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static void CALLBACK StaticWinEventProc(
        HWINEVENTHOOK hWinEventHook,
        DWORD event,
        HWND hwnd,
        LONG idObject,
        LONG idChild,
        DWORD idEventThread,
        DWORD dwmsEventTime
    );
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void RefreshContent(bool forceRedraw);
    void UpdatePosition(bool forceTopmost);
    void ShowContextMenu(POINT screenPt);
    void ShowTrayContextMenu(POINT screenPt);
    void AddOrUpdateTrayIcon();
    void RemoveTrayIcon();
    void ToggleOverlayVisibility();
    void RefreshNow();
    void AdjustXOffset(int deltaDip);
    void ResetPositionOffsets();
    void ScheduleTaskbarRecovery();
    void ScheduleForegroundCheck();

    void ToggleDetailPopup();
    void ShowHoverPopup();
    void HideHoverPopup();
    void RefreshOpenPopups();
    PopupRenderContext BuildPopupContext() const;

    std::wstring BuildDisplayText() const;
    WeatherIconKind CurrentIconKind() const;
    std::wstring BuildTrayTooltip() const;
    void StartWeatherFetch(bool isManualOrReset);
    void ScheduleNextRefreshTimer(UINT delayMs);
    void HandleWeatherFetchComplete(bool success);
    void HandlePowerResume();
    void RefreshActiveMonitor(bool force);
    bool ShouldHideOverlay() const { return userHidden_ || fullscreenHidden_ || taskbarAutoHidden_; }
    bool ComputeFullscreenShouldHide() const;
    bool ComputeTaskbarAutoHidden(bool& outAutoHideEnabled) const;
    void EvaluateAutoVisibility();
    bool NeedsZOrderOrVisibilityRestore(HWND hTaskbar) const;
    static bool IsWindowAbove(HWND target, HWND reference);
    static bool QueryIsLightTaskbar();
    static bool QueryIsLightAppTheme();

    AppConfig& config_;
    HINSTANCE hInstance_ = nullptr;
    OverlayRenderer renderer_;
    PopupManager popupManager_;
    ContextMenuPopup contextMenu_;
    WeatherService weatherService_;
    std::unique_ptr<SettingsWindow> settingsWindow_;
    HWND hwnd_ = nullptr;
    HWINEVENTHOOK foregroundHook_ = nullptr;
    HICON trayIcon_ = nullptr;
    bool trayIconAdded_ = false;
    bool userHidden_ = false;
    bool fullscreenHidden_ = false;
    bool taskbarAutoHidden_ = false;
    bool autoHideTimerArmed_ = false;
    bool wtsRegistered_ = false;
    UINT wmTaskbarCreated_ = 0;
    UINT wmWakeOverlay_ = 0;

    WeatherData weather_;
    bool initialFetchFailed_ = false;
    int retryStep_ = 0; // 0: 정상, 1: 1분 재시도, 2: 3분 재시도, 3: 5분 재시도, 4+: 기본 주기 복귀
    int currentRefreshMinutes_ = 15;
    int64_t lastFetchSuccessEpochSec_ = 0;

    MonitorEntry activeMonitor_;
    UINT currentDpi_ = 96;
    int currentFontSizeDip_ = 13;
    DisplayFormat currentFormat_ = DisplayFormat::Full;
    bool currentIsLight_ = false;
    bool currentIsLightApp_ = false;
    int widthPx_ = 0;
    int heightPx_ = 0;
    int lastX_ = 0;
    int lastY_ = 0;
    bool hasPlaced_ = false;

    int recoveryTicksLeft_ = 0;
    int watchdogTickCount_ = 0;

    // 호버 요약 팝업 / 좌클릭 상세 팝업 상태
    bool trackingMouseLeave_ = false;
    bool hoverTimerArmed_ = false;
    bool pendingClick_ = false;

    // Ctrl + 좌클릭 드래그 임시 X 오프셋 조정 상태
    bool dragging_ = false;
    int dragStartCursorX_ = 0;
    int dragStartOffsetDip_ = 0;
};
