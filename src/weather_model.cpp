#include "weather_model.h"

#include "json.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <map>
#include <numbers>

namespace {

std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8,
        0,
        utf8.data(),
        static_cast<int>(utf8.size()),
        nullptr,
        0
    );
    if (needed <= 0) {
        return {};
    }
    std::wstring result(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8,
        0,
        utf8.data(),
        static_cast<int>(utf8.size()),
        result.data(),
        needed
    );
    return result;
}

bool UtcEpochToKstTm(int64_t utcEpochSec, std::tm& outTm) {
    const time_t kstSec = static_cast<time_t>(utcEpochSec + 9LL * 3600LL);
    return gmtime_s(&outTm, &kstSec) == 0;
}

bool ParseKmaDateTimeToEpochMinutes(const std::string& yyyymmdd, const std::string& hhmm, int64_t& outMinutes) {
    if (yyyymmdd.size() != 8 || hhmm.size() != 4) {
        return false;
    }
    std::tm tmVal = {};
    tmVal.tm_year = std::atoi(yyyymmdd.substr(0, 4).c_str()) - 1900;
    tmVal.tm_mon = std::atoi(yyyymmdd.substr(4, 2).c_str()) - 1;
    tmVal.tm_mday = std::atoi(yyyymmdd.substr(6, 2).c_str());
    tmVal.tm_hour = std::atoi(hhmm.substr(0, 2).c_str());
    tmVal.tm_min = std::atoi(hhmm.substr(2, 2).c_str());
    tmVal.tm_sec = 0;

    // _mkgmtime treats tmVal directly as epoch-based calendar without DST/local TZ shift
    const time_t secs = _mkgmtime(&tmVal);
    if (secs < 0) {
        return false;
    }
    outMinutes = static_cast<int64_t>(secs) / 60LL;
    return true;
}

int ParseIntFlexible(const JsonValue* val, int fallback = -1) {
    if (!val) {
        return fallback;
    }
    if (val->IsNumber()) {
        return val->AsInt(fallback);
    }
    if (val->IsString() && !val->AsString().empty()) {
        char* endPtr = nullptr;
        const long parsed = std::strtol(val->AsString().c_str(), &endPtr, 10);
        if (endPtr != val->AsString().c_str()) {
            return static_cast<int>(parsed);
        }
    }
    return fallback;
}

} // namespace

std::wstring WeatherData::EffectiveConditionText() const {
    if (!valid) {
        return L"";
    }
    if (hasKmaOverride) {
        std::wstring text;
        WeatherIconKind icon = WeatherIconKind::Unknown;
        MapKmaSkyPty(kmaSky, kmaPty, isDay, text, icon);
        return text;
    }
    return MapWmoToKorean(weatherCode);
}

WeatherIconKind WeatherData::EffectiveIconKind() const {
    if (!valid) {
        return WeatherIconKind::Unknown;
    }
    if (hasKmaOverride) {
        std::wstring text;
        WeatherIconKind icon = WeatherIconKind::Unknown;
        MapKmaSkyPty(kmaSky, kmaPty, isDay, text, icon);
        return icon;
    }
    return MapWmoToIcon(weatherCode, isDay);
}

std::wstring MapWmoToKorean(int weatherCode) {
    switch (weatherCode) {
    case 0:  return L"맑음";
    case 1:  return L"대체로 맑음";
    case 2:  return L"구름 조금";
    case 3:  return L"흐림";
    case 45: return L"안개";
    case 48: return L"서리 안개";
    case 51: return L"약한 이슬비";
    case 53: return L"이슬비";
    case 55: return L"강한 이슬비";
    case 56:
    case 57: return L"진눈깨비 이슬비";
    case 61: return L"약한 비";
    case 63: return L"비";
    case 65: return L"강한 비";
    case 66:
    case 67: return L"어는 비";
    case 71: return L"약한 눈";
    case 73: return L"눈";
    case 75: return L"강한 눈";
    case 77: return L"싸락눈";
    case 80: return L"약한 소나기";
    case 81: return L"소나기";
    case 82: return L"강한 소나기";
    case 85: return L"약한 눈소나기";
    case 86: return L"강한 눈소나기";
    case 95: return L"뇌우";
    case 96:
    case 99: return L"우박 동반 뇌우";
    default: return L"알 수 없음";
    }
}

WeatherIconKind MapWmoToIcon(int weatherCode, bool isDay) {
    switch (weatherCode) {
    case 0:
        return isDay ? WeatherIconKind::ClearDay : WeatherIconKind::ClearNight;
    case 1:
    case 2:
        return isDay ? WeatherIconKind::PartlyCloudyDay : WeatherIconKind::PartlyCloudyNight;
    case 3:
        return WeatherIconKind::Cloudy;
    case 45:
    case 48:
        return WeatherIconKind::Fog;
    case 51:
    case 53:
    case 55:
    case 56:
    case 57:
    case 61:
    case 63:
    case 65:
    case 66:
    case 67:
    case 80:
    case 81:
    case 82:
        return WeatherIconKind::Rain;
    case 71:
    case 73:
    case 75:
    case 77:
    case 85:
    case 86:
        return WeatherIconKind::Snow;
    case 95:
    case 96:
    case 99:
        return WeatherIconKind::Thunder;
    default:
        return WeatherIconKind::Unknown;
    }
}

void MapKmaSkyPty(int sky, int pty, bool isDay, std::wstring& outText, WeatherIconKind& outIcon) {
    // PTY 우선 (1/2/4: 비 계열, 3: 눈, 0: 하늘상태 SKY 사용)
    switch (pty) {
    case 1:
        outText = L"비";
        outIcon = WeatherIconKind::Rain;
        return;
    case 2:
        outText = L"비/눈";
        outIcon = WeatherIconKind::Rain;
        return;
    case 3:
        outText = L"눈";
        outIcon = WeatherIconKind::Snow;
        return;
    case 4:
        outText = L"소나기";
        outIcon = WeatherIconKind::Rain;
        return;
    case 5:
        outText = L"빗방울";
        outIcon = WeatherIconKind::Rain;
        return;
    case 6:
        outText = L"비/눈";
        outIcon = WeatherIconKind::Rain;
        return;
    case 7:
        outText = L"눈날림";
        outIcon = WeatherIconKind::Snow;
        return;
    default:
        break;
    }

    switch (sky) {
    case 1:
        outText = L"맑음";
        outIcon = isDay ? WeatherIconKind::ClearDay : WeatherIconKind::ClearNight;
        return;
    case 3:
        outText = L"구름많음";
        outIcon = isDay ? WeatherIconKind::PartlyCloudyDay : WeatherIconKind::PartlyCloudyNight;
        return;
    case 4:
        outText = L"흐림";
        outIcon = WeatherIconKind::Cloudy;
        return;
    default:
        outText = L"흐림";
        outIcon = WeatherIconKind::Cloudy;
        return;
    }
}

std::wstring FormatTemperatureRounded(double tempCelsius) {
    long rounded = std::lround(tempCelsius);
    if (rounded == 0) {
        rounded = 0; // -0°C 방지
    }
    return std::to_wstring(rounded) + L"°C";
}

KmaGridPoint LatLonToKmaGrid(double lat, double lon) {
    KmaGridPoint pt;
    if (lat < 31.0 || lat > 44.0 || lon < 123.0 || lon > 133.0) {
        return pt;
    }

    constexpr double kRe = 6371.00877;
    constexpr double kGrid = 5.0;
    constexpr double kSlat1 = 30.0;
    constexpr double kSlat2 = 60.0;
    constexpr double kOlon = 126.0;
    constexpr double kOlat = 38.0;
    constexpr double kXo = 43.0;
    constexpr double kYo = 136.0;
    constexpr double kPi = std::numbers::pi_v<double>;
    constexpr double kDegRad = kPi / 180.0;

    const double re = kRe / kGrid;
    const double slat1 = kSlat1 * kDegRad;
    const double slat2 = kSlat2 * kDegRad;
    const double olon = kOlon * kDegRad;
    const double olat = kOlat * kDegRad;

    double sn = std::tan(kPi * 0.25 + slat2 * 0.5) / std::tan(kPi * 0.25 + slat1 * 0.5);
    sn = std::log(std::cos(slat1) / std::cos(slat2)) / std::log(sn);

    double sf = std::tan(kPi * 0.25 + slat1 * 0.5);
    sf = std::pow(sf, sn) * std::cos(slat1) / sn;

    double ro = std::tan(kPi * 0.25 + olat * 0.5);
    ro = re * sf / std::pow(ro, sn);

    double ra = std::tan(kPi * 0.25 + lat * kDegRad * 0.5);
    ra = re * sf / std::pow(ra, sn);

    double theta = lon * kDegRad - olon;
    if (theta > kPi) theta -= 2.0 * kPi;
    if (theta < -kPi) theta += 2.0 * kPi;
    theta *= sn;

    pt.nx = static_cast<int>(std::floor(ra * std::sin(theta) + kXo + 0.5));
    pt.ny = static_cast<int>(std::floor(ro - ra * std::cos(theta) + kYo + 0.5));
    pt.inKoreaRange = (pt.nx >= 1 && pt.nx <= 149 && pt.ny >= 1 && pt.ny <= 253);
    return pt;
}

KmaBaseDateTime ComputeKmaBaseDateTime(int64_t utcEpochSec) {
    KmaBaseDateTime out;
    std::tm kst = {};
    if (!UtcEpochToKstTm(utcEpochSec, kst)) {
        return out;
    }

    static constexpr int kReleaseHours[] = { 2, 5, 8, 11, 14, 17, 20, 23 };
    const int nowMinutes = kst.tm_hour * 60 + kst.tm_min;

    int chosenHour = -1;
    for (int h : kReleaseHours) {
        // 발표 직후 10분은 이전 발표분을 사용
        if (nowMinutes >= h * 60 + 10) {
            chosenHour = h;
        }
    }

    if (chosenHour < 0) {
        // 00:00 ~ 02:09 -> 전날 23:00 발표분
        std::tm prevDay = {};
        if (!UtcEpochToKstTm(utcEpochSec - 24LL * 3600LL, prevDay)) {
            return out;
        }
        kst = prevDay;
        chosenHour = 23;
    }

    wchar_t dateBuf[16] = {};
    swprintf_s(dateBuf, L"%04d%02d%02d", kst.tm_year + 1900, kst.tm_mon + 1, kst.tm_mday);
    wchar_t timeBuf[8] = {};
    swprintf_s(timeBuf, L"%02d00", chosenHour);

    out.baseDate = dateBuf;
    out.baseTime = timeBuf;
    return out;
}

bool ParseOpenMeteoForecastJson(std::string_view jsonText, WeatherData& outData) {
    JsonValue root;
    if (!ParseJson(jsonText, root) || !root.IsObject()) {
        return false;
    }

    const JsonValue* current = root.Get("current");
    if (!current || !current->IsObject()) {
        return false;
    }

    const JsonValue* tempVal = current->Get("temperature_2m");
    const JsonValue* codeVal = current->Get("weather_code");
    if (!tempVal || !tempVal->IsNumber() || !codeVal || !codeVal->IsNumber()) {
        return false;
    }

    WeatherData parsed;
    parsed.valid = true;

    if (const auto* lat = root.Get("latitude"); lat && lat->IsNumber()) {
        parsed.latitude = lat->AsNumber();
    }
    if (const auto* lon = root.Get("longitude"); lon && lon->IsNumber()) {
        parsed.longitude = lon->AsNumber();
    }

    if (const auto* t = current->Get("time"); t && t->IsString()) {
        parsed.currentTimeIso = Utf8ToWide(t->AsString());
    }
    parsed.temperature2m = tempVal->AsNumber();
    if (const auto* app = current->Get("apparent_temperature"); app && app->IsNumber()) {
        parsed.apparentTemperature = app->AsNumber();
    } else {
        parsed.apparentTemperature = parsed.temperature2m;
    }
    parsed.weatherCode = codeVal->AsInt();
    if (const auto* day = current->Get("is_day"); day && day->IsNumber()) {
        parsed.isDay = (day->AsInt(1) != 0);
    }
    if (const auto* hum = current->Get("relative_humidity_2m"); hum && hum->IsNumber()) {
        parsed.relativeHumidity = hum->AsInt();
    }
    if (const auto* wind = current->Get("wind_speed_10m"); wind && wind->IsNumber()) {
        parsed.windSpeed10m = wind->AsNumber();
    }

    // 캐시된 기상청 하늘/강수 상태가 있으면 함께 복원
    if (const JsonValue* kma = root.Get("wb_kma"); kma && kma->IsObject()) {
        const int sky = ParseIntFlexible(kma->Get("sky"), -1);
        const int pty = ParseIntFlexible(kma->Get("pty"), -1);
        if (sky >= 0 && pty >= 0) {
            parsed.hasKmaOverride = true;
            parsed.kmaSky = sky;
            parsed.kmaPty = pty;
        }
    }

    if (const JsonValue* daily = root.Get("daily"); daily && daily->IsObject()) {
        const auto* times = daily->Get("time") ? daily->Get("time")->AsArray() : nullptr;
        const auto* maxArr = daily->Get("temperature_2m_max") ? daily->Get("temperature_2m_max")->AsArray() : nullptr;
        const auto* minArr = daily->Get("temperature_2m_min") ? daily->Get("temperature_2m_min")->AsArray() : nullptr;
        const auto* codeArr = daily->Get("weather_code") ? daily->Get("weather_code")->AsArray() : nullptr;
        const auto* popArr = daily->Get("precipitation_probability_max") ? daily->Get("precipitation_probability_max")->AsArray() : nullptr;

        if (times) {
            const size_t count = std::min<size_t>(times->size(), 3);
            parsed.daily.reserve(count);
            for (size_t i = 0; i < count; ++i) {
                DailyForecastItem item;
                item.date = Utf8ToWide((*times)[i].AsString());
                if (maxArr && i < maxArr->size() && (*maxArr)[i].IsNumber()) {
                    item.tempMax = (*maxArr)[i].AsNumber();
                }
                if (minArr && i < minArr->size() && (*minArr)[i].IsNumber()) {
                    item.tempMin = (*minArr)[i].AsNumber();
                }
                if (codeArr && i < codeArr->size() && (*codeArr)[i].IsNumber()) {
                    item.weatherCode = (*codeArr)[i].AsInt();
                }
                if (popArr && i < popArr->size() && (*popArr)[i].IsNumber()) {
                    item.precipProbMax = (*popArr)[i].AsInt();
                }
                parsed.daily.push_back(std::move(item));
            }
        }
    }

    parsed.fetchedAtEpochSec = CurrentUnixEpochSeconds();
    outData = std::move(parsed);
    return true;
}

bool ParseGeocodingJson(std::string_view jsonText, std::vector<GeocodingCandidate>& outCandidates) {
    outCandidates.clear();
    JsonValue root;
    if (!ParseJson(jsonText, root) || !root.IsObject()) {
        return false;
    }

    const JsonValue* resultsVal = root.Get("results");
    if (!resultsVal || !resultsVal->IsArray()) {
        return true; // 유효한 빈 결과
    }

    const auto* arr = resultsVal->AsArray();
    for (const auto& item : *arr) {
        if (!item.IsObject()) {
            continue;
        }
        const auto* nameVal = item.Get("name");
        const auto* latVal = item.Get("latitude");
        const auto* lonVal = item.Get("longitude");
        if (!nameVal || !nameVal->IsString() || !latVal || !latVal->IsNumber() || !lonVal || !lonVal->IsNumber()) {
            continue;
        }

        GeocodingCandidate c;
        if (const auto* idVal = item.Get("id"); idVal && idVal->IsNumber()) {
            c.id = static_cast<int64_t>(idVal->AsNumber());
        }
        c.name = Utf8ToWide(nameVal->AsString());
        c.latitude = latVal->AsNumber();
        c.longitude = lonVal->AsNumber();
        if (const auto* cc = item.Get("country_code"); cc && cc->IsString()) {
            c.countryCode = Utf8ToWide(cc->AsString());
        }
        if (const auto* fc = item.Get("feature_code"); fc && fc->IsString()) {
            c.featureCode = fc->AsString();
        }
        if (const auto* pop = item.Get("population"); pop && pop->IsNumber()) {
            c.population = pop->AsNumber();
        }

        const std::wstring admin1 = (item.Get("admin1") && item.Get("admin1")->IsString()) ? Utf8ToWide(item.Get("admin1")->AsString()) : L"";
        const std::wstring admin2 = (item.Get("admin2") && item.Get("admin2")->IsString()) ? Utf8ToWide(item.Get("admin2")->AsString()) : L"";
        const std::wstring country = (item.Get("country") && item.Get("country")->IsString()) ? Utf8ToWide(item.Get("country")->AsString()) : L"";

        std::wstring region = admin1;
        if (!admin2.empty() && admin2 != admin1 && admin2 != c.name) {
            if (!region.empty()) {
                region += L" ";
            }
            region += admin2;
        }

        std::wstring meta;
        if (!region.empty() && region != c.name) {
            meta = region;
        }
        if (!country.empty()) {
            if (!meta.empty()) {
                meta += L", ";
            }
            meta += country;
        }

        c.displayLabel = c.name;
        if (!meta.empty()) {
            c.displayLabel += L" (" + meta + L")";
        }

        outCandidates.push_back(std::move(c));
    }

    return true;
}

bool ParseKmaVilageFcstJson(
    std::string_view jsonText,
    int64_t utcEpochSec,
    int& outSky,
    int& outPty,
    std::string& outErrCode
) {
    outErrCode.clear();
    JsonValue root;
    if (!ParseJson(jsonText, root) || !root.IsObject()) {
        outErrCode = "INVALID_JSON";
        return false;
    }

    const JsonValue* resp = root.Get("response");
    if (!resp || !resp->IsObject()) {
        outErrCode = "NO_RESPONSE";
        return false;
    }

    const JsonValue* header = resp->Get("header");
    if (!header || !header->IsObject()) {
        outErrCode = "NO_HEADER";
        return false;
    }

    const auto* codeVal = header->Get("resultCode");
    if (!codeVal || !codeVal->IsString()) {
        outErrCode = "NO_RESULT_CODE";
        return false;
    }
    if (codeVal->AsString() != "00") {
        outErrCode = codeVal->AsString();
        return false;
    }

    const JsonValue* body = resp->Get("body");
    const JsonValue* items = body ? body->Get("items") : nullptr;
    const JsonValue* itemArrVal = items ? items->Get("item") : nullptr;
    const auto* itemArr = itemArrVal ? itemArrVal->AsArray() : nullptr;
    if (!itemArr || itemArr->empty()) {
        outErrCode = "EMPTY_ITEMS";
        return false;
    }

    struct Slot {
        bool hasSky = false;
        bool hasPty = false;
        int sky = 0;
        int pty = 0;
    };
    std::map<std::pair<std::string, std::string>, Slot> slots;

    for (const auto& entry : *itemArr) {
        if (!entry.IsObject()) {
            continue;
        }
        const auto* cat = entry.Get("category");
        const auto* fDate = entry.Get("fcstDate");
        const auto* fTime = entry.Get("fcstTime");
        const auto* fVal = entry.Get("fcstValue");
        if (!cat || !cat->IsString() || !fDate || !fDate->IsString() || !fTime || !fTime->IsString() || !fVal) {
            continue;
        }
        const std::string& category = cat->AsString();
        if (category != "SKY" && category != "PTY") {
            continue;
        }

        const int v = ParseIntFlexible(fVal, -1);
        if (v < 0) {
            continue;
        }

        auto& slot = slots[{ fDate->AsString(), fTime->AsString() }];
        if (category == "SKY") {
            slot.hasSky = true;
            slot.sky = v;
        } else {
            slot.hasPty = true;
            slot.pty = v;
        }
    }

    const int64_t nowKstMin = (utcEpochSec + 9LL * 3600LL) / 60LL;
    bool found = false;
    int64_t bestDiff = 0;
    int64_t bestSigned = 0;
    int bestSky = 0;
    int bestPty = 0;

    for (const auto& [key, slot] : slots) {
        if (!slot.hasSky || !slot.hasPty) {
            continue;
        }
        int64_t slotMin = 0;
        if (!ParseKmaDateTimeToEpochMinutes(key.first, key.second, slotMin)) {
            continue;
        }
        const int64_t signedDiff = slotMin - nowKstMin;
        const int64_t absDiff = (signedDiff < 0) ? -signedDiff : signedDiff;
        if (!found || absDiff < bestDiff || (absDiff == bestDiff && signedDiff >= 0 && bestSigned < 0)) {
            found = true;
            bestDiff = absDiff;
            bestSigned = signedDiff;
            bestSky = slot.sky;
            bestPty = slot.pty;
        }
    }

    if (!found) {
        outErrCode = "NO_SKY_PTY";
        return false;
    }

    outSky = bestSky;
    outPty = bestPty;
    return true;
}

std::string InjectKmaOverrideIntoJson(std::string_view rawOpenMeteoJson, int sky, int pty) {
    const size_t closeBrace = rawOpenMeteoJson.rfind('}');
    if (closeBrace == std::string_view::npos) {
        return std::string(rawOpenMeteoJson);
    }

    char suffix[64] = {};
    sprintf_s(suffix, ",\"wb_kma\":{\"sky\":%d,\"pty\":%d}}", sky, pty);
    std::string out(rawOpenMeteoJson.substr(0, closeBrace));
    out.append(suffix);
    return out;
}

int64_t CurrentUnixEpochSeconds() {
    const auto now = std::chrono::system_clock::now();
    return std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
}
