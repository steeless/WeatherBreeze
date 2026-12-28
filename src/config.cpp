#include "config.h"

#include <windows.h>
#include <shlobj.h>
#include <wincrypt.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <vector>

namespace {

constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"WeatherBreeze";

std::wstring GetDataDirectory() {
    PWSTR localAppData = nullptr;
    std::wstring baseDir;

    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData != nullptr) {
        baseDir = localAppData;
        CoTaskMemFree(localAppData);
    } else {
        wchar_t buffer[MAX_PATH] = {};
        DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            baseDir.assign(buffer, len);
        }
    }

    if (baseDir.empty()) {
        return L".";
    }

    std::filesystem::path dir = std::filesystem::path(baseDir) / L"WeatherBreeze";
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    return dir.wstring();
}

int NormalizeRefreshMinutes(int minutes) {
    switch (minutes) {
    case 5:
    case 10:
    case 15:
    case 30:
    case 60:
        return minutes;
    default:
        return 15;
    }
}

std::wstring ReadIniString(const wchar_t* section, const wchar_t* key, const wchar_t* defaultValue, const std::wstring& iniPath, DWORD maxChars = 512) {
    std::vector<wchar_t> buffer(maxChars, L'\0');
    GetPrivateProfileStringW(section, key, defaultValue, buffer.data(), maxChars, iniPath.c_str());
    return buffer.data();
}

double ReadIniDouble(const wchar_t* section, const wchar_t* key, double defaultValue, const std::wstring& iniPath) {
    const std::wstring raw = ReadIniString(section, key, L"", iniPath);
    if (raw.empty()) {
        return defaultValue;
    }
    wchar_t* endPtr = nullptr;
    const double val = std::wcstod(raw.c_str(), &endPtr);
    if (endPtr == raw.c_str()) {
        return defaultValue;
    }
    return val;
}

std::wstring BytesToHex(const uint8_t* data, size_t size) {
    static constexpr wchar_t kHex[] = L"0123456789ABCDEF";
    std::wstring out;
    out.reserve(size * 2);
    for (size_t i = 0; i < size; ++i) {
        out.push_back(kHex[(data[i] >> 4) & 0x0F]);
        out.push_back(kHex[data[i] & 0x0F]);
    }
    return out;
}

int HexDigitValue(wchar_t ch) {
    if (ch >= L'0' && ch <= L'9') return ch - L'0';
    if (ch >= L'a' && ch <= L'f') return ch - L'a' + 10;
    if (ch >= L'A' && ch <= L'F') return ch - L'A' + 10;
    return -1;
}

bool HexToBytes(const std::wstring& hex, std::vector<uint8_t>& outBytes) {
    outBytes.clear();
    if (hex.empty() || (hex.size() % 2) != 0) {
        return false;
    }
    outBytes.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        const int hi = HexDigitValue(hex[i]);
        const int lo = HexDigitValue(hex[i + 1]);
        if (hi < 0 || lo < 0) {
            outBytes.clear();
            return false;
        }
        outBytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return true;
}

std::wstring EncryptStringDpapiHex(const std::wstring& plain) {
    if (plain.empty()) {
        return {};
    }

    const int utf8Len = WideCharToMultiByte(CP_UTF8, 0, plain.c_str(), static_cast<int>(plain.size()), nullptr, 0, nullptr, nullptr);
    if (utf8Len <= 0) {
        return {};
    }
    std::string utf8(static_cast<size_t>(utf8Len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, plain.c_str(), static_cast<int>(plain.size()), utf8.data(), utf8Len, nullptr, nullptr);

    DATA_BLOB inBlob = {};
    inBlob.cbData = static_cast<DWORD>(utf8.size());
    inBlob.pbData = reinterpret_cast<BYTE*>(utf8.data());

    DATA_BLOB outBlob = {};
    if (!CryptProtectData(&inBlob, L"WeatherBreezeKmaKey", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        SecureZeroMemory(utf8.data(), utf8.size());
        return {};
    }

    std::wstring hex = BytesToHex(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    SecureZeroMemory(utf8.data(), utf8.size());
    return hex;
}

std::wstring DecryptStringDpapiHex(const std::wstring& hex) {
    std::vector<uint8_t> cipher;
    if (!HexToBytes(hex, cipher)) {
        return {};
    }

    DATA_BLOB inBlob = {};
    inBlob.cbData = static_cast<DWORD>(cipher.size());
    inBlob.pbData = cipher.data();

    DATA_BLOB outBlob = {};
    if (!CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return {};
    }

    std::wstring result;
    const int wideLen = MultiByteToWideChar(
        CP_UTF8, 0,
        reinterpret_cast<const char*>(outBlob.pbData),
        static_cast<int>(outBlob.cbData),
        nullptr, 0
    );
    if (wideLen > 0) {
        result.resize(static_cast<size_t>(wideLen));
        MultiByteToWideChar(
            CP_UTF8, 0,
            reinterpret_cast<const char*>(outBlob.pbData),
            static_cast<int>(outBlob.cbData),
            result.data(), wideLen
        );
    }

    SecureZeroMemory(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    return result;
}

} // namespace

void AppConfig::ResetToDefaults() {
    targetMonitorId.clear();
    xOffsetDip = 0;
    yOffsetDip = 0;
    fontSizeDip = 13;
    displayFormat = DisplayFormat::Full;
    refreshMinutes = 15;
    autoStart = false;
    hideOnFullscreen = true;
    hideOnOtherMonitorFullscreen = false;
    enableHoverPopup = true;
    locationConfigured = false;
    locationName = L"서울";
    latitude = 37.57;
    longitude = 126.98;
    kmaApiKey.clear();
}

void AppConfig::Load() {
    const std::wstring dataDir = GetDataDirectory();
    if (iniPath.empty()) {
        iniPath = (std::filesystem::path(dataDir) / L"settings.ini").wstring();
    }
    if (weatherCachePath.empty()) {
        weatherCachePath = (std::filesystem::path(dataDir) / L"weather.json").wstring();
    }

    targetMonitorId = ReadIniString(L"Position", L"TargetMonitorId", L"", iniPath);
    xOffsetDip = static_cast<int>(GetPrivateProfileIntW(L"Position", L"XOffsetDip", 0, iniPath.c_str()));
    yOffsetDip = static_cast<int>(GetPrivateProfileIntW(L"Position", L"YOffsetDip", 0, iniPath.c_str()));

    fontSizeDip = std::clamp(
        static_cast<int>(GetPrivateProfileIntW(L"Appearance", L"FontSizeDip", 13, iniPath.c_str())),
        10,
        20
    );
    const int formatInt = std::clamp(
        static_cast<int>(GetPrivateProfileIntW(L"Appearance", L"DisplayFormat", 0, iniPath.c_str())),
        0,
        2
    );
    displayFormat = static_cast<DisplayFormat>(formatInt);

    refreshMinutes = NormalizeRefreshMinutes(
        static_cast<int>(GetPrivateProfileIntW(L"General", L"RefreshMinutes", 15, iniPath.c_str()))
    );
    hideOnFullscreen = GetPrivateProfileIntW(L"General", L"HideOnFullscreen", 1, iniPath.c_str()) != 0;
    hideOnOtherMonitorFullscreen = GetPrivateProfileIntW(L"General", L"HideOnOtherMonitorFullscreen", 0, iniPath.c_str()) != 0;
    enableHoverPopup = GetPrivateProfileIntW(L"General", L"EnableHoverPopup", 1, iniPath.c_str()) != 0;

    autoStart = IsAutoStartRegistered();

    locationConfigured = GetPrivateProfileIntW(L"Location", L"Configured", 0, iniPath.c_str()) != 0;
    const std::wstring loadedLoc = ReadIniString(L"Location", L"Name", L"서울", iniPath);
    if (!loadedLoc.empty() && loadedLoc != L"서울 (v0.4에서 검색 연동)") {
        locationName = loadedLoc;
    } else {
        locationName = L"서울";
    }
    latitude = ReadIniDouble(L"Location", L"Latitude", 37.57, iniPath);
    longitude = ReadIniDouble(L"Location", L"Longitude", 126.98, iniPath);

    // 기상청 인증키는 DPAPI 암호화된 hex 문자열로만 읽는다.
    const std::wstring dpapiHex = ReadIniString(L"KMA", L"ApiKeyDpapi", L"", iniPath, 4096);
    kmaApiKey = DecryptStringDpapiHex(dpapiHex);

    apiHostOverride = ReadIniString(L"Debug", L"ApiHostOverride", L"", iniPath);
    geocodingHostOverride = ReadIniString(L"Debug", L"GeocodingHostOverride", L"", iniPath);
    kmaHostOverride = ReadIniString(L"Debug", L"KmaHostOverride", L"", iniPath);
    appThemeOverride = ReadIniString(L"Debug", L"AppThemeOverride", L"", iniPath);
}

void AppConfig::Save() const {
    if (iniPath.empty()) {
        return;
    }

    WritePrivateProfileStringW(L"Position", L"TargetMonitorId", targetMonitorId.c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Position", L"XOffsetDip", std::to_wstring(xOffsetDip).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Position", L"YOffsetDip", std::to_wstring(yOffsetDip).c_str(), iniPath.c_str());

    WritePrivateProfileStringW(L"Appearance", L"FontSizeDip", std::to_wstring(std::clamp(fontSizeDip, 10, 20)).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"Appearance", L"DisplayFormat", std::to_wstring(static_cast<int>(displayFormat)).c_str(), iniPath.c_str());

    WritePrivateProfileStringW(L"General", L"RefreshMinutes", std::to_wstring(NormalizeRefreshMinutes(refreshMinutes)).c_str(), iniPath.c_str());
    WritePrivateProfileStringW(L"General", L"AutoStart", autoStart ? L"1" : L"0", iniPath.c_str());
    WritePrivateProfileStringW(L"General", L"HideOnFullscreen", hideOnFullscreen ? L"1" : L"0", iniPath.c_str());
    WritePrivateProfileStringW(L"General", L"HideOnOtherMonitorFullscreen", hideOnOtherMonitorFullscreen ? L"1" : L"0", iniPath.c_str());
    WritePrivateProfileStringW(L"General", L"EnableHoverPopup", enableHoverPopup ? L"1" : L"0", iniPath.c_str());

    WritePrivateProfileStringW(L"Location", L"Configured", locationConfigured ? L"1" : L"0", iniPath.c_str());
    WritePrivateProfileStringW(L"Location", L"Name", locationName.c_str(), iniPath.c_str());
    wchar_t coordBuf[64] = {};
    swprintf_s(coordBuf, L"%.4f", latitude);
    WritePrivateProfileStringW(L"Location", L"Latitude", coordBuf, iniPath.c_str());
    swprintf_s(coordBuf, L"%.4f", longitude);
    WritePrivateProfileStringW(L"Location", L"Longitude", coordBuf, iniPath.c_str());

    // 평문 키는 절대 저장하지 않고 DPAPI 암호화 값만 저장한다.
    WritePrivateProfileStringW(L"KMA", L"ApiKey", nullptr, iniPath.c_str());
    const std::wstring encryptedHex = EncryptStringDpapiHex(kmaApiKey);
    WritePrivateProfileStringW(L"KMA", L"ApiKeyDpapi", encryptedHex.c_str(), iniPath.c_str());

    SetAutoStartRegistry(autoStart);
}

bool AppConfig::IsAutoStartRegistered() {
    wchar_t value[MAX_PATH * 2] = {};
    DWORD size = sizeof(value);
    const LSTATUS status = RegGetValueW(
        HKEY_CURRENT_USER,
        kRunKeyPath,
        kRunValueName,
        RRF_RT_REG_SZ,
        nullptr,
        value,
        &size
    );
    return status == ERROR_SUCCESS && value[0] != L'\0';
}

bool AppConfig::SetAutoStartRegistry(bool enable) {
    if (!enable) {
        const LSTATUS status = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKeyPath, kRunValueName);
        return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND;
    }

    wchar_t exePath[MAX_PATH] = {};
    const DWORD len = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return false;
    }

    const std::wstring command = L"\"" + std::wstring(exePath, len) + L"\"";
    HKEY hKey = nullptr;
    LSTATUS status = RegCreateKeyExW(
        HKEY_CURRENT_USER,
        kRunKeyPath,
        0,
        nullptr,
        REG_OPTION_NON_VOLATILE,
        KEY_SET_VALUE,
        nullptr,
        &hKey,
        nullptr
    );
    if (status != ERROR_SUCCESS) {
        return false;
    }

    const DWORD byteSize = static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t));
    status = RegSetValueExW(
        hKey,
        kRunValueName,
        0,
        REG_SZ,
        reinterpret_cast<const BYTE*>(command.c_str()),
        byteSize
    );
    RegCloseKey(hKey);
    return status == ERROR_SUCCESS;
}
