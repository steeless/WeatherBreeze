#include "config.h"
#include "overlay_window.h"

#include <windows.h>
#include <commctrl.h>

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    // 매니페스트 외 런타임 폴백으로도 Per-Monitor DPI V2 선언
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // 트랙바(슬라이더) 등 Common Controls 초기화
    INITCOMMONCONTROLSEX icc = {};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_BAR_CLASSES | ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    // 중복 실행 방지: 이미 실행 중이면 기존 인스턴스에 복구(Z-order/표시) 신호를 보내고 조용히 종료
    const UINT wmWakeOverlay = RegisterWindowMessageW(L"WeatherBreeze_WakeOverlay");
    HANDLE singleInstanceMutex = CreateMutexW(nullptr, TRUE, L"Local\\WeatherBreeze_SingleInstance_Mutex");
    if (!singleInstanceMutex || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existingHwnd = FindWindowW(L"WeatherBreezeOverlayWnd", nullptr)) {
            PostMessageW(existingHwnd, wmWakeOverlay, 0, 0);
        }
        if (singleInstanceMutex) {
            CloseHandle(singleInstanceMutex);
        }
        return 0;
    }

    const HRESULT comHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    AppConfig config;
    config.Load();

    OverlayWindow overlay(config);
    int exitCode = 0;

    if (overlay.Create(hInstance)) {
        MSG msg = {};
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            HWND settingsHwnd = overlay.GetSettingsHwnd();
            if (settingsHwnd) {
                if (msg.message == WM_KEYDOWN && (msg.wParam == VK_RETURN || msg.wParam == VK_ESCAPE) &&
                    overlay.HandleSettingsSpecialKey(msg.wParam)) {
                    continue;
                }
                if (IsDialogMessageW(settingsHwnd, &msg)) {
                    continue;
                }
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        exitCode = static_cast<int>(msg.wParam);
    } else {
        exitCode = 1;
    }

    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }

    ReleaseMutex(singleInstanceMutex);
    CloseHandle(singleInstanceMutex);
    return exitCode;
}
