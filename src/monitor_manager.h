#pragma once

#include <windows.h>

#include <string>
#include <vector>

struct MonitorEntry {
    HMONITOR hMonitor = nullptr;
    std::wstring stableId;      // 하드웨어 DeviceID (폴백: szDevice)
    std::wstring gdiDeviceName; // 예: \\.\DISPLAY1
    std::wstring displayLabel;  // 예: 모니터 1 (2560×1440, 125%) — 주 모니터
    RECT rcMonitor = {};
    RECT rcWork = {};
    UINT dpi = 96;
    bool isPrimary = false;

    HWND hTaskbar = nullptr;    // Shell_TrayWnd 또는 Shell_SecondaryTrayWnd
    RECT rcTaskbar = {};
    int rightAnchorPx = 0;      // 기준점 X 픽셀 (트레이/시계/타사 위젯 왼쪽)
    int bottomAnchorPx = 0;     // 세로 작업표시줄(Windows 10 좌/우 배치)용 하단 기준점 Y 픽셀
    bool isVerticalTaskbar = false;
};

class MonitorManager {
public:
    static bool IsWindows11OrGreater();
    static std::vector<MonitorEntry> EnumerateMonitors();
    static bool ResolveTargetMonitor(
        const std::wstring& targetMonitorId,
        MonitorEntry& outEntry,
        bool* outUsedFallback = nullptr
    );
};
