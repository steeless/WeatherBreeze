#pragma once

#include "weather_model.h"

#include <windows.h>
#include <winhttp.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct KmaTestResult {
    bool success = false;
    std::wstring message;
};

class WeatherService {
public:
    WeatherService() = default;
    ~WeatherService();

    WeatherService(const WeatherService&) = delete;
    WeatherService& operator=(const WeatherService&) = delete;

    static bool LoadCache(const std::wstring& cachePath, WeatherData& outData);
    static bool SaveCache(const std::wstring& cachePath, const std::string& rawJson);

    // 백그라운드 스레드에서 Open-Meteo API (+ 선택적 기상청 SKY/PTY) 호출
    void StartFetchAsync(
        double latitude,
        double longitude,
        const std::wstring& cachePath,
        const std::wstring& kmaApiKey,
        const std::wstring& apiHostOverride,
        const std::wstring& kmaHostOverride,
        HWND notifyHwnd,
        UINT notifyMsg
    );

    // 설정 창용 비동기 지오코딩 검색 (결과는 notifyHwnd에 notifyMsg 전송 후 ConsumeGeocodingResults로 조회)
    static void StartGeocodingSearchAsync(
        const std::wstring& query,
        const std::wstring& hostOverride,
        HWND notifyHwnd,
        UINT notifyMsg
    );
    static bool ConsumeGeocodingResults(std::vector<GeocodingCandidate>& outResults, bool& outNetworkOk);

    // 설정 창용 비동기 기상청 인증키 연결 테스트
    static void StartKmaTestAsync(
        double latitude,
        double longitude,
        const std::wstring& apiKey,
        const std::wstring& hostOverride,
        HWND notifyHwnd,
        UINT notifyMsg
    );
    static bool ConsumeKmaTestResult(KmaTestResult& outResult);

    bool ConsumeLatestResult(WeatherData& outData);
    bool IsFetchInFlight() const { return inFlight_.load(); }
    void Shutdown();

private:
    bool PerformHttpsGet(
        const std::wstring& host,
        const std::wstring& path,
        std::string& outBody,
        DWORD* outHttpStatus = nullptr
    );
    void TrackHandles(HINTERNET session, HINTERNET connect, HINTERNET request);
    void ClearAndCloseHandles();

    std::mutex handleMutex_;
    HINTERNET hSession_ = nullptr;
    HINTERNET hConnect_ = nullptr;
    HINTERNET hRequest_ = nullptr;

    std::mutex resultMutex_;
    WeatherData latestResult_;
    bool hasNewResult_ = false;

    std::atomic<bool> inFlight_{ false };
    std::atomic<bool> shuttingDown_{ false };
    std::thread worker_;
};
