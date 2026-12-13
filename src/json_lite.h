#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace dc {

struct JsonValue {
    using Array = std::vector<JsonValue>;
    using Object = std::map<std::string, JsonValue, std::less<>>;
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;

    Storage data = nullptr;

    JsonValue() = default;
    JsonValue(std::nullptr_t) : data(nullptr) {}
    JsonValue(bool b) : data(b) {}
    JsonValue(int v) : data(static_cast<double>(v)) {}
    JsonValue(double v) : data(v) {}
    JsonValue(const char* s) : data(std::string(s)) {}
    JsonValue(std::string s) : data(std::move(s)) {}
    JsonValue(Array a) : data(std::move(a)) {}
    JsonValue(Object o) : data(std::move(o)) {}

    bool isNull() const noexcept { return std::holds_alternative<std::nullptr_t>(data); }
    bool isBool() const noexcept { return std::holds_alternative<bool>(data); }
    bool isNumber() const noexcept { return std::holds_alternative<double>(data); }
    bool isString() const noexcept { return std::holds_alternative<std::string>(data); }
    bool isArray() const noexcept { return std::holds_alternative<Array>(data); }
    bool isObject() const noexcept { return std::holds_alternative<Object>(data); }

    bool asBool(bool fallback = false) const noexcept {
        return isBool() ? std::get<bool>(data) : fallback;
    }
    double asDouble(double fallback = 0.0) const noexcept {
        return isNumber() ? std::get<double>(data) : fallback;
    }
    int asInt(int fallback = 0) const noexcept {
        return isNumber() ? static_cast<int>(std::get<double>(data)) : fallback;
    }
    const std::string& asString() const noexcept {
        static const std::string empty;
        return isString() ? std::get<std::string>(data) : empty;
    }
    const Array& asArray() const noexcept {
        static const Array empty;
        return isArray() ? std::get<Array>(data) : empty;
    }
    const Object& asObject() const noexcept {
        static const Object empty;
        return isObject() ? std::get<Object>(data) : empty;
    }

    const JsonValue* find(std::string_view key) const noexcept {
        if (!isObject()) return nullptr;
        const auto& obj = std::get<Object>(data);
        auto it = obj.find(key);
        return (it != obj.end()) ? &it->second : nullptr;
    }
};

std::optional<JsonValue> parseJson(std::string_view text);
std::string serializeJson(const JsonValue& value, int indent = 2);

} // namespace dc
