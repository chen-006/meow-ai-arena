#pragma once

#include <cctype>
#include <charconv>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace pv {

struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::map<std::string, JsonValue, std::less<>>;

struct JsonValue {
    using Variant = std::variant<std::nullptr_t, bool, int64_t, double, std::string, JsonArray, JsonObject>;
    Variant data;

    JsonValue() : data(nullptr) {}
    JsonValue(std::nullptr_t) : data(nullptr) {}
    JsonValue(bool b) : data(b) {}
    JsonValue(int64_t i) : data(i) {}
    JsonValue(double d) : data(d) {}
    JsonValue(std::string s) : data(std::move(s)) {}
    JsonValue(JsonArray a) : data(std::move(a)) {}
    JsonValue(JsonObject o) : data(std::move(o)) {}

    bool is_null() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }
    bool is_int() const { return std::holds_alternative<int64_t>(data); }
    bool is_double() const { return std::holds_alternative<double>(data); }
    bool is_number() const { return is_int() || is_double(); }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_array() const { return std::holds_alternative<JsonArray>(data); }
    bool is_object() const { return std::holds_alternative<JsonObject>(data); }

    bool as_bool(bool def = false) const {
        if (auto* p = std::get_if<bool>(&data)) return *p;
        return def;
    }

    int64_t as_int(int64_t def = 0) const {
        if (auto* p = std::get_if<int64_t>(&data)) return *p;
        if (auto* p = std::get_if<double>(&data)) return static_cast<int64_t>(*p);
        return def;
    }

    double as_double(double def = 0.0) const {
        if (auto* p = std::get_if<double>(&data)) return *p;
        if (auto* p = std::get_if<int64_t>(&data)) return static_cast<double>(*p);
        return def;
    }

    const std::string& as_string() const {
        static const std::string empty;
        if (auto* p = std::get_if<std::string>(&data)) return *p;
        return empty;
    }

    std::string as_string_or(std::string_view def) const {
        if (auto* p = std::get_if<std::string>(&data)) return *p;
        return std::string(def);
    }

    const JsonArray& as_array() const {
        static const JsonArray empty;
        if (auto* p = std::get_if<JsonArray>(&data)) return *p;
        return empty;
    }

    const JsonObject& as_object() const {
        static const JsonObject empty;
        if (auto* p = std::get_if<JsonObject>(&data)) return *p;
        return empty;
    }

    const JsonValue* find(std::string_view key) const {
        if (auto* obj = std::get_if<JsonObject>(&data)) {
            auto it = obj->find(key);
            if (it != obj->end()) return &it->second;
        }
        return nullptr;
    }

    int get_int(std::string_view key, int def = 0) const {
        if (const auto* v = find(key)) {
            if (v->is_number()) return static_cast<int>(v->as_int());
        }
        return def;
    }

    bool get_bool(std::string_view key, bool def = false) const {
        if (const auto* v = find(key)) {
            if (v->is_bool()) return v->as_bool();
        }
        return def;
    }

    std::string get_str(std::string_view key, std::string_view def = "") const {
        if (const auto* v = find(key)) {
            if (v->is_string()) return v->as_string();
        }
        return std::string(def);
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view src) : src_(src), pos_(0) {}

    JsonValue parse() {
        skip_ws();
        JsonValue val = parse_value();
        skip_ws();
        return val;
    }

private:
    std::string_view src_;
    size_t pos_;

    void skip_ws() {
        while (pos_ < src_.size() && (src_[pos_] == ' ' || src_[pos_] == '\t' || src_[pos_] == '\r' || src_[pos_] == '\n')) {
            ++pos_;
        }
    }

    char peek() const { return pos_ < src_.size() ? src_[pos_] : '\0'; }
    char get() { return pos_ < src_.size() ? src_[pos_++] : '\0'; }

    JsonValue parse_value() {
        skip_ws();
        char c = peek();
        if (c == '{') return parse_object();
        if (c == '[') return parse_array();
        if (c == '"') return JsonValue(parse_string());
        if (c == 't') {
            if (src_.substr(pos_, 4) == "true") { pos_ += 4; return JsonValue(true); }
            throw std::runtime_error("invalid true");
        }
        if (c == 'f') {
            if (src_.substr(pos_, 5) == "false") { pos_ += 5; return JsonValue(false); }
            throw std::runtime_error("invalid false");
        }
        if (c == 'n') {
            if (src_.substr(pos_, 4) == "null") { pos_ += 4; return JsonValue(nullptr); }
            throw std::runtime_error("invalid null");
        }
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        throw std::runtime_error("unexpected json char");
    }

    static void append_utf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    uint32_t parse_hex4() {
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = get();
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(c - 'A' + 10);
            else throw std::runtime_error("invalid hex");
        }
        return v;
    }

    std::string parse_string() {
        if (get() != '"') throw std::runtime_error("expected quote");
        std::string out;
        while (pos_ < src_.size()) {
            char c = get();
            if (c == '"') return out;
            if (c == '\\') {
                char esc = get();
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = parse_hex4();
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            uint32_t low = parse_hex4();
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                            }
                        }
                        append_utf8(out, cp);
                        break;
                    }
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        throw std::runtime_error("unterminated string");
    }

    JsonValue parse_number() {
        size_t start = pos_;
        if (peek() == '-') ++pos_;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        bool is_float = false;
        if (peek() == '.') {
            is_float = true;
            ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        if (peek() == 'e' || peek() == 'E') {
            is_float = true;
            ++pos_;
            if (peek() == '+' || peek() == '-') ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        std::string_view sv = src_.substr(start, pos_ - start);
        if (!is_float) {
            int64_t val = 0;
            auto res = std::from_chars(sv.data(), sv.data() + sv.size(), val);
            if (res.ec == std::errc{}) return JsonValue(val);
        }
        double dval = std::stod(std::string(sv));
        return JsonValue(dval);
    }

    JsonValue parse_array() {
        get(); // '['
        JsonArray arr;
        skip_ws();
        if (peek() == ']') { get(); return JsonValue(std::move(arr)); }
        while (pos_ < src_.size()) {
            arr.push_back(parse_value());
            skip_ws();
            char c = get();
            if (c == ']') return JsonValue(std::move(arr));
            if (c != ',') throw std::runtime_error("expected comma in array");
        }
        throw std::runtime_error("unterminated array");
    }

    JsonValue parse_object() {
        get(); // '{'
        JsonObject obj;
        skip_ws();
        if (peek() == '}') { get(); return JsonValue(std::move(obj)); }
        while (pos_ < src_.size()) {
            skip_ws();
            std::string key = parse_string();
            skip_ws();
            if (get() != ':') throw std::runtime_error("expected colon");
            obj.emplace(std::move(key), parse_value());
            skip_ws();
            char c = get();
            if (c == '}') return JsonValue(std::move(obj));
            if (c != ',') throw std::runtime_error("expected comma in object");
        }
        throw std::runtime_error("unterminated object");
    }
};

inline JsonValue parse_json(std::string_view src) {
    return JsonParser(src).parse();
}

} // namespace pv
