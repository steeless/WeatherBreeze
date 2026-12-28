#pragma once

#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

struct JsonValue {
    using Array = std::vector<JsonValue>;
    using Object = std::unordered_map<std::string, JsonValue>;
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;

    Storage data = nullptr;

    bool IsNull() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool IsBool() const { return std::holds_alternative<bool>(data); }
    bool IsNumber() const { return std::holds_alternative<double>(data); }
    bool IsString() const { return std::holds_alternative<std::string>(data); }
    bool IsArray() const { return std::holds_alternative<Array>(data); }
    bool IsObject() const { return std::holds_alternative<Object>(data); }

    double AsNumber(double fallback = 0.0) const {
        return IsNumber() ? std::get<double>(data) : fallback;
    }
    int AsInt(int fallback = 0) const {
        return IsNumber() ? static_cast<int>(std::get<double>(data)) : fallback;
    }
    const std::string& AsString() const {
        static const std::string kEmpty;
        return IsString() ? std::get<std::string>(data) : kEmpty;
    }
    const Array* AsArray() const {
        return IsArray() ? &std::get<Array>(data) : nullptr;
    }
    const Object* AsObject() const {
        return IsObject() ? &std::get<Object>(data) : nullptr;
    }

    const JsonValue* Get(const std::string& key) const {
        if (!IsObject()) {
            return nullptr;
        }
        const auto& obj = std::get<Object>(data);
        auto it = obj.find(key);
        return (it != obj.end()) ? &it->second : nullptr;
    }
};

// 경량 RFC 8259 JSON 파서 (외부 의존성 없음, UTF-8 및 \uXXXX 서로게이트 쌍 지원)
bool ParseJson(std::string_view input, JsonValue& outRoot);
