#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

enum class WeatherIconKind {
    ClearDay,
    ClearNight,
    PartlyCloudyDay,
    PartlyCloudyNight,
    Cloudy,
    Fog,
    Rain,
    Snow,
    Thunder,
    Unknown
};

struct DailyForecastItem {
    std::wstring date;
    double tempMax = 0.0;
    double tempMin = 0.0;
    int weatherCode = 0;
    int precipProbMax = 0;
};

struct WeatherData {
    bool valid = false;
    double latitude = 37.57;
    double longitude = 126.98;

    // current (Open-Meteo)
    std::wstring currentTimeIso;
    double temperature2m = 0.0;
    double apparentTemperature = 0.0;
    int weatherCode = 0;
    bool isDay = true;
    int relativeHumidity = 0;
    double windSpeed10m = 0.0;

    // optional KMA SKY/PTY override (기상청 인증키 설정 시 하늘/강수 상태만 교체)
    bool hasKmaOverride = false;
    int kmaSky = 0;
    int kmaPty = 0;

    // 3-day daily (Open-Meteo)
    std::vector<DailyForecastItem> daily;

    int64_t fetchedAtEpochSec = 0;

    std::wstring EffectiveConditionText() const;
    WeatherIconKind EffectiveIconKind() const;
};

struct GeocodingCandidate {
    int64_t id = 0;
    std::wstring name;
    std::wstring displayLabel; // "이름 (행정구역, 국가)"
    std::wstring countryCode;
    std::string featureCode;
    double population = 0.0;
    double latitude = 0.0;
    double longitude = 0.0;
};

struct KmaGridPoint {
    int nx = 0;
    int ny = 0;
    bool inKoreaRange = false;
};

struct KmaBaseDateTime {
    std::wstring baseDate; // YYYYMMDD (KST)
    std::wstring baseTime; // HH00 (0200, 0500, ..., 2300)
};

std::wstring MapWmoToKorean(int weatherCode);
WeatherIconKind MapWmoToIcon(int weatherCode, bool isDay);
void MapKmaSkyPty(int sky, int pty, bool isDay, std::wstring& outText, WeatherIconKind& outIcon);
std::wstring FormatTemperatureRounded(double tempCelsius);

KmaGridPoint LatLonToKmaGrid(double lat, double lon);
KmaBaseDateTime ComputeKmaBaseDateTime(int64_t utcEpochSec);

bool ParseOpenMeteoForecastJson(std::string_view jsonText, WeatherData& outData);
bool ParseGeocodingJson(std::string_view jsonText, std::vector<GeocodingCandidate>& outCandidates);
bool ParseKmaVilageFcstJson(
    std::string_view jsonText,
    int64_t utcEpochSec,
    int& outSky,
    int& outPty,
    std::string& outErrCode
);

std::string InjectKmaOverrideIntoJson(std::string_view rawOpenMeteoJson, int sky, int pty);
int64_t CurrentUnixEpochSeconds();
