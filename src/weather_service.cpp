#include "weather_service.h"

#include "monitor_manager.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <vector>

namespace {

std::mutex g_geoMutex;
std::vector<GeocodingCandidate> g_geoResults;
bool g_geoNetworkOk = false;
bool g_geoReady = false;

std::mutex g_kmaTestMutex;
KmaTestResult g_kmaTestResult;
bool g_kmaTestReady = false;

int64_t FileTimeToUnixSeconds(const FILETIME& ft) {
    ULARGE_INTEGER uli = {};
    uli.LowPart = ft.dwLowDateTime;
    uli.HighPart = ft.dwHighDateTime;
    constexpr uint64_t kWindowsToUnixEpochSec = 11644473600ULL;
    const uint64_t sec = uli.QuadPart / 10000000ULL;
    if (sec <= kWindowsToUnixEpochSec) {
        return 0;
    }
    return static_cast<int64_t>(sec - kWindowsToUnixEpochSec);
}

std::wstring TrimWide(const std::wstring& s) {
    const size_t start = s.find_first_not_of(L" \t\r\n");
    if (start == std::wstring::npos) {
        return {};
    }
    const size_t end = s.find_last_not_of(L" \t\r\n");
    return s.substr(start, end - start + 1);
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) {
        return {};
    }
    const int needed = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (needed <= 0) {
        return {};
    }
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

std::wstring UrlEncodeUtf8(const std::wstring& input) {
    const std::string utf8 = WideToUtf8(input);
    static constexpr wchar_t kHex[] = L"0123456789ABCDEF";
    std::wstring out;
    out.reserve(utf8.size() * 3);
    for (unsigned char ch : utf8) {
        if ((ch >= 'A' && ch <= 'Z') ||
            (ch >= 'a' && ch <= 'z') ||
            (ch >= '0' && ch <= '9') ||
            ch == '-' || ch == '_' || ch == '.' || ch == '~') {
            out.push_back(static_cast<wchar_t>(ch));
        } else {
            out.push_back(L'%');
            out.push_back(kHex[(ch >> 4) & 0x0F]);
            out.push_back(kHex[ch & 0x0F]);
        }
    }
    return out;
}

bool IsHexChar(wchar_t c) {
    return (c >= L'0' && c <= L'9') ||
           (c >= L'a' && c <= L'f') ||
           (c >= L'A' && c <= L'F');
}

// 공공데이터포털 Encoding 키(%2B 등 포함)와 Decoding 키(+, /, = 포함)를 모두 처리
std::wstring PrepareKmaServiceKeyQueryValue(const std::wstring& rawKey) {
    const std::wstring trimmed = TrimWide(rawKey);
    if (trimmed.empty()) {
        return {};
    }
    for (size_t i = 0; i + 2 < trimmed.size(); ++i) {
        if (trimmed[i] == L'%' && IsHexChar(trimmed[i + 1]) && IsHexChar(trimmed[i + 2])) {
            return trimmed; // 이미 URL 인코딩됨
        }
    }
    return UrlEncodeUtf8(trimmed);
}

bool IsPureHangul(const std::wstring& s) {
    if (s.empty()) return false;
    for (wchar_t c : s) {
        if (c < 0xAC00 || c > 0xD7A3) return false;
    }
    return true;
}

bool HasKoreanAdminSuffix(const std::wstring& s) {
    if (s.size() < 2) return false;
    const wchar_t last = s.back();
    return last == L'시' || last == L'군' || last == L'구' ||
           last == L'동' || last == L'읍' || last == L'면' || last == L'도';
}

std::wstring BuildForecastPath(double latitude, double longitude) {
    wchar_t buf[512] = {};
    swprintf_s(
        buf,
        L"/v1/forecast?latitude=%.4f&longitude=%.4f"
        L"&current=temperature_2m,apparent_temperature,weather_code,is_day,relative_humidity_2m,wind_speed_10m"
        L"&daily=temperature_2m_max,temperature_2m_min,weather_code,precipitation_probability_max"
        L"&timezone=Asia%%2FSeoul&forecast_days=3&wind_speed_unit=ms",
        latitude,
        longitude
    );
    return buf;
}

std::wstring BuildKmaPath(const std::wstring& apiKey, const KmaBaseDateTime& bdt, const KmaGridPoint& grid) {
    const std::wstring encodedKey = PrepareKmaServiceKeyQueryValue(apiKey);
    std::wstring path = L"/1360000/VilageFcstInfoService_2.0/getVilageFcst?serviceKey=";
    path += encodedKey;
    path += L"&pageNo=1&numOfRows=120&dataType=JSON&base_date=";
    path += bdt.baseDate;
    path += L"&base_time=";
    path += bdt.baseTime;
    path += L"&nx=" + std::to_wstring(grid.nx);
    path += L"&ny=" + std::to_wstring(grid.ny);
    return path;
}

bool OneShotHttpsGet(
    const std::wstring& host,
    const std::wstring& path,
    DWORD recvTimeoutMs,
    std::string& outBody,
    DWORD* outHttpStatus
) {
    outBody.clear();
    if (outHttpStatus) *outHttpStatus = 0;

    HINTERNET hSession = WinHttpOpen(
        L"WeatherBreeze/0.4",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0
    );
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 5000, 5000, 5000, recvTimeoutMs);
    if (!MonitorManager::IsWindows11OrGreater()) {
        DWORD secureProtocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &secureProtocols, sizeof(secureProtocols));
    }

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect,
        L"GET",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE
    );
    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    bool ok = false;
    if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hRequest, nullptr)) {
        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        if (WinHttpQueryHeaders(
                hRequest,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX,
                &statusCode,
                &statusSize,
                WINHTTP_NO_HEADER_INDEX
            )) {
            if (outHttpStatus) *outHttpStatus = statusCode;
            if (statusCode == 200) {
                ok = true;
                constexpr size_t kMaxBytes = 512 * 1024;
                while (true) {
                    DWORD available = 0;
                    if (!WinHttpQueryDataAvailable(hRequest, &available)) {
                        ok = false;
                        break;
                    }
                    if (available == 0) break;
                    if (outBody.size() + available > kMaxBytes) {
                        ok = false;
                        break;
                    }
                    std::vector<char> chunk(available);
                    DWORD readBytes = 0;
                    if (!WinHttpReadData(hRequest, chunk.data(), available, &readBytes)) {
                        ok = false;
                        break;
                    }
                    if (readBytes == 0) break;
                    outBody.append(chunk.data(), readBytes);
                }
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok && !outBody.empty();
}

int CandidateRank(const GeocodingCandidate& c) {
    int score = 0;
    if (c.countryCode == L"KR") score += 1000;
    if (c.featureCode == "PPLC") score += 500;
    else if (c.featureCode == "PPLA") score += 400;
    else if (c.featureCode == "PPLA2") score += 300;
    else if (c.featureCode == "PPL") score += 200;
    else if (c.featureCode == "MT" || c.featureCode == "PASS") score -= 100;
    return score;
}

} // namespace

WeatherService::~WeatherService() {
    Shutdown();
}

bool WeatherService::LoadCache(const std::wstring& cachePath, WeatherData& outData) {
    if (cachePath.empty()) {
        return false;
    }

    WIN32_FILE_ATTRIBUTE_DATA attrs = {};
    if (!GetFileAttributesExW(cachePath.c_str(), GetFileExInfoStandard, &attrs)) {
        return false;
    }

    std::ifstream ifs(std::filesystem::path(cachePath), std::ios::binary);
    if (!ifs) {
        return false;
    }

    std::ostringstream oss;
    oss << ifs.rdbuf();
    const std::string raw = oss.str();
    if (raw.empty()) {
        return false;
    }

    WeatherData parsed;
    if (!ParseOpenMeteoForecastJson(raw, parsed)) {
        return false;
    }

    parsed.fetchedAtEpochSec = FileTimeToUnixSeconds(attrs.ftLastWriteTime);
    outData = std::move(parsed);
    return true;
}

bool WeatherService::SaveCache(const std::wstring& cachePath, const std::string& rawJson) {
    if (cachePath.empty() || rawJson.empty()) {
        return false;
    }

    const std::filesystem::path targetPath(cachePath);
    std::error_code ec;
    if (targetPath.has_parent_path()) {
        std::filesystem::create_directories(targetPath.parent_path(), ec);
    }

    const std::wstring tmpPath = cachePath + L".tmp";
    {
        std::ofstream ofs(std::filesystem::path(tmpPath), std::ios::binary | std::ios::trunc);
        if (!ofs) {
            return false;
        }
        ofs.write(rawJson.data(), static_cast<std::streamsize>(rawJson.size()));
        ofs.flush();
        if (!ofs) {
            return false;
        }
    }

    return MoveFileExW(tmpPath.c_str(), cachePath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

void WeatherService::StartFetchAsync(
    double latitude,
    double longitude,
    const std::wstring& cachePath,
    const std::wstring& kmaApiKey,
    const std::wstring& apiHostOverride,
    const std::wstring& kmaHostOverride,
    HWND notifyHwnd,
    UINT notifyMsg
) {
    if (shuttingDown_.load() || inFlight_.exchange(true)) {
        return;
    }

    if (worker_.joinable()) {
        worker_.join();
    }

    const std::wstring omHost = apiHostOverride.empty() ? L"api.open-meteo.com" : apiHostOverride;
    const std::wstring omPath = BuildForecastPath(latitude, longitude);
    const std::wstring kmaHost = kmaHostOverride.empty() ? L"apis.data.go.kr" : kmaHostOverride;
    const std::wstring trimmedKey = TrimWide(kmaApiKey);

    worker_ = std::thread([this, latitude, longitude, omHost, omPath, kmaHost, trimmedKey, cachePath, notifyHwnd, notifyMsg]() {
        bool ok = false;
        std::string body;

        if (!shuttingDown_.load() && PerformHttpsGet(omHost, omPath, body)) {
            WeatherData parsed;
            if (ParseOpenMeteoForecastJson(body, parsed)) {
                std::string cachePayload = body;

                // 기상청 인증키가 설정되어 있고 국내 격자 범위 내이면 SKY/PTY만 교체 (실패 시 조용히 Open-Meteo 폴백)
                if (!shuttingDown_.load() && !trimmedKey.empty()) {
                    const KmaGridPoint grid = LatLonToKmaGrid(latitude, longitude);
                    if (grid.inKoreaRange) {
                        const int64_t nowUtc = CurrentUnixEpochSeconds();
                        const KmaBaseDateTime bdt = ComputeKmaBaseDateTime(nowUtc);
                        const std::wstring kmaPath = BuildKmaPath(trimmedKey, bdt, grid);
                        std::string kmaBody;
                        if (PerformHttpsGet(kmaHost, kmaPath, kmaBody)) {
                            int sky = 0;
                            int pty = 0;
                            std::string errCode;
                            if (ParseKmaVilageFcstJson(kmaBody, nowUtc, sky, pty, errCode)) {
                                parsed.hasKmaOverride = true;
                                parsed.kmaSky = sky;
                                parsed.kmaPty = pty;
                                cachePayload = InjectKmaOverrideIntoJson(body, sky, pty);
                            }
                        }
                    }
                }

                SaveCache(cachePath, cachePayload);
                {
                    std::lock_guard<std::mutex> lock(resultMutex_);
                    latestResult_ = std::move(parsed);
                    hasNewResult_ = true;
                }
                ok = true;
            }
        }

        inFlight_.store(false);
        if (!shuttingDown_.load() && notifyHwnd && IsWindow(notifyHwnd)) {
            PostMessageW(notifyHwnd, notifyMsg, ok ? 1 : 0, 0);
        }
    });
}

void WeatherService::StartGeocodingSearchAsync(
    const std::wstring& query,
    const std::wstring& hostOverride,
    HWND notifyHwnd,
    UINT notifyMsg
) {
    const std::wstring trimmed = TrimWide(query);
    const std::wstring host = hostOverride.empty() ? L"geocoding-api.open-meteo.com" : hostOverride;

    std::thread([trimmed, host, notifyHwnd, notifyMsg]() {
        std::vector<GeocodingCandidate> combined;
        std::set<int64_t> seenIds;
        bool networkOk = false;

        std::vector<std::wstring> queries;
        if (!trimmed.empty()) {
            queries.push_back(trimmed);
            // Open-Meteo GeoNames는 '서울특별시', '부산광역시', '수원시' 등 행정 접미사를 포함해 색인하므로 자동 확장 검색
            if (IsPureHangul(trimmed) && trimmed.size() >= 2 && trimmed.size() <= 4 && !HasKoreanAdminSuffix(trimmed)) {
                queries.push_back(trimmed + L"특별시");
                queries.push_back(trimmed + L"광역시");
                queries.push_back(trimmed + L"시");
            }
        }

        for (const auto& q : queries) {
            const std::wstring path = L"/v1/search?name=" + UrlEncodeUtf8(q) + L"&language=ko&count=10";
            std::string body;
            if (!OneShotHttpsGet(host, path, 7000, body, nullptr)) {
                continue;
            }
            networkOk = true;
            std::vector<GeocodingCandidate> batch;
            if (!ParseGeocodingJson(body, batch)) {
                continue;
            }
            for (auto& c : batch) {
                if (c.id != 0 && !seenIds.insert(c.id).second) {
                    continue;
                }
                combined.push_back(std::move(c));
            }
        }

        std::sort(combined.begin(), combined.end(), [](const GeocodingCandidate& a, const GeocodingCandidate& b) {
            const int ra = CandidateRank(a);
            const int rb = CandidateRank(b);
            if (ra != rb) return ra > rb;
            return a.population > b.population;
        });

        if (combined.size() > 10) {
            combined.resize(10);
        }

        {
            std::lock_guard<std::mutex> lock(g_geoMutex);
            g_geoResults = std::move(combined);
            g_geoNetworkOk = networkOk;
            g_geoReady = true;
        }

        if (notifyHwnd && IsWindow(notifyHwnd)) {
            PostMessageW(notifyHwnd, notifyMsg, 0, 0);
        }
    }).detach();
}

bool WeatherService::ConsumeGeocodingResults(std::vector<GeocodingCandidate>& outResults, bool& outNetworkOk) {
    std::lock_guard<std::mutex> lock(g_geoMutex);
    if (!g_geoReady) {
        return false;
    }
    outResults = std::move(g_geoResults);
    outNetworkOk = g_geoNetworkOk;
    g_geoReady = false;
    return true;
}

void WeatherService::StartKmaTestAsync(
    double latitude,
    double longitude,
    const std::wstring& apiKey,
    const std::wstring& hostOverride,
    HWND notifyHwnd,
    UINT notifyMsg
) {
    const std::wstring trimmedKey = TrimWide(apiKey);
    const std::wstring host = hostOverride.empty() ? L"apis.data.go.kr" : hostOverride;

    std::thread([latitude, longitude, trimmedKey, host, notifyHwnd, notifyMsg]() {
        KmaTestResult res;

        if (trimmedKey.empty()) {
            res.success = false;
            res.message = L"인증키를 먼저 입력해 주세요.";
        } else {
            const KmaGridPoint grid = LatLonToKmaGrid(latitude, longitude);
            if (!grid.inKoreaRange) {
                res.success = false;
                res.message = L"현재 위치는 국내 기상청 격자 범위 밖입니다.";
            } else {
                const int64_t nowUtc = CurrentUnixEpochSeconds();
                const KmaBaseDateTime bdt = ComputeKmaBaseDateTime(nowUtc);
                const std::wstring path = BuildKmaPath(trimmedKey, bdt, grid);
                std::string body;
                DWORD httpStatus = 0;

                if (!OneShotHttpsGet(host, path, 7000, body, &httpStatus)) {
                    res.success = false;
                    if (httpStatus == 401 || httpStatus == 403) {
                        res.message = L"인증 실패: 인증키 또는 활용신청 상태를 확인하세요.";
                    } else if (httpStatus > 0) {
                        res.message = L"연결 실패 (HTTP " + std::to_wstring(httpStatus) + L")";
                    } else {
                        res.message = L"연결 실패: 네트워크 또는 서버 응답 오류";
                    }
                } else {
                    int sky = 0;
                    int pty = 0;
                    std::string errCode;
                    if (ParseKmaVilageFcstJson(body, nowUtc, sky, pty, errCode)) {
                        std::wstring desc;
                        WeatherIconKind icon = WeatherIconKind::Unknown;
                        MapKmaSkyPty(sky, pty, true, desc, icon);
                        res.success = true;
                        res.message = L"연결 성공: " + desc +
                            L" (격자 " + std::to_wstring(grid.nx) + L"," + std::to_wstring(grid.ny) +
                            L" / " + bdt.baseTime + L" 발표)";
                    } else {
                        res.success = false;
                        if (errCode == "NO_DATA") {
                            res.message = L"실패: 해당 발표 시각 데이터 없음";
                        } else {
                            res.message = L"인증/응답 실패: 인증키 또는 활용신청을 확인하세요.";
                        }
                    }
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(g_kmaTestMutex);
            g_kmaTestResult = std::move(res);
            g_kmaTestReady = true;
        }

        if (notifyHwnd && IsWindow(notifyHwnd)) {
            PostMessageW(notifyHwnd, notifyMsg, 0, 0);
        }
    }).detach();
}

bool WeatherService::ConsumeKmaTestResult(KmaTestResult& outResult) {
    std::lock_guard<std::mutex> lock(g_kmaTestMutex);
    if (!g_kmaTestReady) {
        return false;
    }
    outResult = std::move(g_kmaTestResult);
    g_kmaTestReady = false;
    return true;
}

bool WeatherService::ConsumeLatestResult(WeatherData& outData) {
    std::lock_guard<std::mutex> lock(resultMutex_);
    if (!hasNewResult_) {
        return false;
    }
    outData = std::move(latestResult_);
    hasNewResult_ = false;
    return true;
}

void WeatherService::Shutdown() {
    shuttingDown_.store(true);
    ClearAndCloseHandles();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void WeatherService::TrackHandles(HINTERNET session, HINTERNET connect, HINTERNET request) {
    std::lock_guard<std::mutex> lock(handleMutex_);
    hSession_ = session;
    hConnect_ = connect;
    hRequest_ = request;
}

void WeatherService::ClearAndCloseHandles() {
    HINTERNET req = nullptr;
    HINTERNET conn = nullptr;
    HINTERNET sess = nullptr;
    {
        std::lock_guard<std::mutex> lock(handleMutex_);
        req = hRequest_;
        conn = hConnect_;
        sess = hSession_;
        hRequest_ = nullptr;
        hConnect_ = nullptr;
        hSession_ = nullptr;
    }
    if (req) WinHttpCloseHandle(req);
    if (conn) WinHttpCloseHandle(conn);
    if (sess) WinHttpCloseHandle(sess);
}

bool WeatherService::PerformHttpsGet(
    const std::wstring& host,
    const std::wstring& path,
    std::string& outBody,
    DWORD* outHttpStatus
) {
    outBody.clear();
    if (outHttpStatus) *outHttpStatus = 0;

    HINTERNET hSession = WinHttpOpen(
        L"WeatherBreeze/0.4",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0
    );
    if (!hSession) {
        return false;
    }

    WinHttpSetTimeouts(hSession, 5000, 5000, 5000, 7000);
    TrackHandles(hSession, nullptr, nullptr);

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConnect) {
        ClearAndCloseHandles();
        return false;
    }
    TrackHandles(hSession, hConnect, nullptr);

    HINTERNET hRequest = WinHttpOpenRequest(
        hConnect,
        L"GET",
        path.c_str(),
        nullptr,
        WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES,
        WINHTTP_FLAG_SECURE
    );
    if (!hRequest) {
        ClearAndCloseHandles();
        return false;
    }
    TrackHandles(hSession, hConnect, hRequest);

    BOOL ok = WinHttpSendRequest(
        hRequest,
        WINHTTP_NO_ADDITIONAL_HEADERS,
        0,
        WINHTTP_NO_REQUEST_DATA,
        0,
        0,
        0
    );
    if (!ok || shuttingDown_.load()) {
        ClearAndCloseHandles();
        return false;
    }

    ok = WinHttpReceiveResponse(hRequest, nullptr);
    if (!ok || shuttingDown_.load()) {
        ClearAndCloseHandles();
        return false;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    if (!WinHttpQueryHeaders(
            hRequest,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX,
            &statusCode,
            &statusSize,
            WINHTTP_NO_HEADER_INDEX
        )) {
        ClearAndCloseHandles();
        return false;
    }
    if (outHttpStatus) *outHttpStatus = statusCode;
    if (statusCode != 200) {
        ClearAndCloseHandles();
        return false;
    }

    constexpr size_t kMaxResponseBytes = 512 * 1024;
    while (!shuttingDown_.load()) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &available)) {
            ClearAndCloseHandles();
            return false;
        }
        if (available == 0) {
            break;
        }
        if (outBody.size() + available > kMaxResponseBytes) {
            ClearAndCloseHandles();
            return false;
        }
        std::vector<char> chunk(available);
        DWORD readBytes = 0;
        if (!WinHttpReadData(hRequest, chunk.data(), available, &readBytes)) {
            ClearAndCloseHandles();
            return false;
        }
        if (readBytes == 0) {
            break;
        }
        outBody.append(chunk.data(), readBytes);
    }

    ClearAndCloseHandles();
    return !outBody.empty() && !shuttingDown_.load();
}
