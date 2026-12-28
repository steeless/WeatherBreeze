#pragma once

#include <string>

enum class DisplayFormat : int {
    Full = 0,    // 기본: 아이콘 + 기온 + 상태 ("-3°C 대체로 맑음")
    Compact = 1, // 압축: 아이콘 + 기온 ("-3°C")
    Minimal = 2  // 최소: 아이콘만 ("")
};

struct AppConfig {
    // [Position]
    std::wstring targetMonitorId; // 빈 문자열("")이면 주 모니터, 아니면 모니터 DeviceID(폴백: szDevice)
    int xOffsetDip = 0;           // 기준점(트레이/타사 위젯 왼쪽 12 DIP) 대비 가로 오프셋 (DIP)
    int yOffsetDip = 0;           // 작업표시줄 세로 정중앙 대비 세로 미세 오프셋 (DIP)

    // [Appearance]
    int fontSizeDip = 13;         // 10 ~ 20 DIP
    DisplayFormat displayFormat = DisplayFormat::Full;

    // [General]
    int refreshMinutes = 15;      // 5, 10, 15, 30, 60분
    bool autoStart = false;                 // Run 레지스트리 등록 여부
    bool hideOnFullscreen = true;           // 표시 모니터 전체화면 앱 실행 시 숨김
    bool hideOnOtherMonitorFullscreen = false; // 다른 모니터 전체화면 앱 실행 시에도 숨김
    bool enableHoverPopup = true;           // v0.5 연동

    // [Location]
    bool locationConfigured = false; // 최초 실행 여부 (false면 서울 기본값 + 안내 표시)
    std::wstring locationName = L"서울";
    double latitude = 37.57;
    double longitude = 126.98;

    // [KMA] 기상청 단기예보 인증키 (메모리 평문, settings.ini에는 DPAPI 암호화 저장)
    std::wstring kmaApiKey;

    // [Debug] (테스트용 옵션 — 기본 비어 있음)
    std::wstring apiHostOverride;
    std::wstring geocodingHostOverride;
    std::wstring kmaHostOverride;
    std::wstring appThemeOverride; // "", "dark", "light"

    std::wstring iniPath;
    std::wstring weatherCachePath;

    void ResetToDefaults();
    void Load();
    void Save() const;

    static bool IsAutoStartRegistered();
    static bool SetAutoStartRegistry(bool enable);
};
