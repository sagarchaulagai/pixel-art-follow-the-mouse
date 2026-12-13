#include "json_lite.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace dc {

namespace {

class Parser {
public:
    explicit Parser(std::string_view s) : src_(s) {}

    std::optional<JsonValue> parse() {
        skipWs();
        auto val = parseValue(0);
        if (!val) return std::nullopt;
        skipWs();
        if (pos_ != src_.size()) return std::nullopt;
        return val;
    }

private:
    static constexpr int kMaxDepth = 64;

    void skipWs() noexcept {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool consume(std::string_view lit) noexcept {
        if (src_.substr(pos_, lit.size()) == lit) {
            pos_ += lit.size();
            return true;
        }
        return false;
    }

    std::optional<JsonValue> parseValue(int depth) {
        if (depth > kMaxDepth || pos_ >= src_.size()) return std::nullopt;
        skipWs();
        if (pos_ >= src_.size()) return std::nullopt;
        char c = src_[pos_];
        if (c == '{') return parseObject(depth + 1);
        if (c == '[') return parseArray(depth + 1);
        if (c == '"') {
            auto s = parseString();
            if (!s) return std::nullopt;
            return JsonValue(std::move(*s));
        }
        if (c == 't' && consume("true")) return JsonValue(true);
        if (c == 'f' && consume("false")) return JsonValue(false);
        if (c == 'n' && consume("null")) return JsonValue(nullptr);
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber();
        return std::nullopt;
    }

    static void appendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    std::optional<uint16_t> parseHex4() noexcept {
        if (pos_ + 4 > src_.size()) return std::nullopt;
        uint16_t val = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint16_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint16_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint16_t>(c - 'A' + 10);
            else return std::nullopt;
        }
        return val;
    }

    std::optional<std::string> parseString() {
        if (pos_ >= src_.size() || src_[pos_] != '"') return std::nullopt;
        ++pos_;
        std::string out;
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) return std::nullopt;
            if (c == '\\') {
                if (pos_ >= src_.size()) return std::nullopt;
                char e = src_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        auto u1 = parseHex4();
                        if (!u1) return std::nullopt;
                        uint32_t cp = *u1;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                                pos_ += 2;
                                auto u2 = parseHex4();
                                if (!u2 || *u2 < 0xDC00 || *u2 > 0xDFFF) return std::nullopt;
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (*u2 - 0xDC00));
                            }
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: return std::nullopt;
                }
            } else {
                out.push_back(c);
            }
        }
        return std::nullopt;
    }

    std::optional<JsonValue> parseNumber() noexcept {
        size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size()) return std::nullopt;
        if (src_[pos_] == '0') {
            ++pos_;
        } else if (src_[pos_] >= '1' && src_[pos_] <= '9') {
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        } else {
            return std::nullopt;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') return std::nullopt;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') return std::nullopt;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        double val = 0.0;
        const char* first = src_.data() + start;
        const char* last = src_.data() + pos_;
        auto res = std::from_chars(first, last, val);
        if (res.ec != std::errc() || res.ptr != last) return std::nullopt;
        return JsonValue(val);
    }

    std::optional<JsonValue> parseArray(int depth) {
        ++pos_; // '['
        JsonValue::Array arr;
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return JsonValue(std::move(arr));
        }
        while (pos_ < src_.size()) {
            auto elem = parseValue(depth);
            if (!elem) return std::nullopt;
            arr.push_back(std::move(*elem));
            skipWs();
            if (pos_ >= src_.size()) return std::nullopt;
            if (src_[pos_] == ']') {
                ++pos_;
                return JsonValue(std::move(arr));
            }
            if (src_[pos_] != ',') return std::nullopt;
            ++pos_;
        }
        return std::nullopt;
    }

    std::optional<JsonValue> parseObject(int depth) {
        ++pos_; // '{'
        JsonValue::Object obj;
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return JsonValue(std::move(obj));
        }
        while (pos_ < src_.size()) {
            skipWs();
            auto key = parseString();
            if (!key) return std::nullopt;
            skipWs();
            if (pos_ >= src_.size() || src_[pos_] != ':') return std::nullopt;
            ++pos_;
            auto val = parseValue(depth);
            if (!val) return std::nullopt;
            obj.insert_or_assign(std::move(*key), std::move(*val));
            skipWs();
            if (pos_ >= src_.size()) return std::nullopt;
            if (src_[pos_] == '}') {
                ++pos_;
                return JsonValue(std::move(obj));
            }
            if (src_[pos_] != ',') return std::nullopt;
            ++pos_;
        }
        return std::nullopt;
    }

    std::string_view src_;
    size_t pos_ = 0;
};

void escapeString(std::string& out, const std::string& s) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
}

void writeIndent(std::string& out, int level, int indent) {
    if (indent > 0) {
        out.push_back('\n');
        out.append(static_cast<size_t>(level * indent), ' ');
    }
}

void serializeRec(std::string& out, const JsonValue& v, int level, int indent) {
    if (v.isNull()) {
        out += "null";
    } else if (v.isBool()) {
        out += v.asBool() ? "true" : "false";
    } else if (v.isNumber()) {
        double d = v.asDouble();
        if (!std::isfinite(d)) {
            out += "0";
        } else if (std::floor(d) == d && std::abs(d) < 1e15) {
            out += std::to_string(static_cast<long long>(d));
        } else {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.6g", d);
            out += buf;
        }
    } else if (v.isString()) {
        escapeString(out, v.asString());
    } else if (v.isArray()) {
        const auto& arr = v.asArray();
        out.push_back('[');
        for (size_t i = 0; i < arr.size(); ++i) {
            if (i > 0) out.push_back(',');
            writeIndent(out, level + 1, indent);
            serializeRec(out, arr[i], level + 1, indent);
        }
        if (!arr.empty()) writeIndent(out, level, indent);
        out.push_back(']');
    } else if (v.isObject()) {
        const auto& obj = v.asObject();
        out.push_back('{');
        size_t i = 0;
        for (const auto& [k, val] : obj) {
            if (i++ > 0) out.push_back(',');
            writeIndent(out, level + 1, indent);
            escapeString(out, k);
            out += (indent > 0) ? ": " : ":";
            serializeRec(out, val, level + 1, indent);
        }
        if (!obj.empty()) writeIndent(out, level, indent);
        out.push_back('}');
    }
}

} // namespace

std::optional<JsonValue> parseJson(std::string_view text) {
    // Strip UTF-8 BOM if present
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        text.remove_prefix(3);
    }
    Parser p(text);
    return p.parse();
}

std::string serializeJson(const JsonValue& value, int indent) {
    std::string out;
    out.reserve(512);
    serializeRec(out, value, 0, indent);
    if (indent > 0) out.push_back('\n');
    return out;
}

} // namespace dc
