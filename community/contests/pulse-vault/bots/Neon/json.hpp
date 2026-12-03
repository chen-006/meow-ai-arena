#pragma once
#include <cctype>
#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace pv {

struct Json {
    enum class Type : uint8_t { Null, Bool, Int, Double, String, Array, Object };

    Type type = Type::Null;
    bool bval = false;
    int64_t ival = 0;
    double dval = 0.0;
    std::string sval;
    std::vector<Json> aval;
    std::vector<std::pair<std::string, Json>> oval;

    bool is_null() const { return type == Type::Null; }
    bool is_bool() const { return type == Type::Bool; }
    bool is_int() const { return type == Type::Int; }
    bool is_number() const { return type == Type::Int || type == Type::Double; }
    bool is_string() const { return type == Type::String; }
    bool is_array() const { return type == Type::Array; }
    bool is_object() const { return type == Type::Object; }

    const Json* find(std::string_view key) const {
        if (type != Type::Object) return nullptr;
        for (const auto& [k, v] : oval) {
            if (k == key) return &v;
        }
        return nullptr;
    }

    int get_int(std::string_view key, int def = 0) const {
        const Json* p = find(key);
        if (!p) return def;
        if (p->type == Type::Int) return static_cast<int>(p->ival);
        if (p->type == Type::Double) return static_cast<int>(p->dval);
        return def;
    }

    double get_double(std::string_view key, double def = 0.0) const {
        const Json* p = find(key);
        if (!p) return def;
        if (p->type == Type::Double) return p->dval;
        if (p->type == Type::Int) return static_cast<double>(p->ival);
        return def;
    }

    bool get_bool(std::string_view key, bool def = false) const {
        const Json* p = find(key);
        if (!p || p->type != Type::Bool) return def;
        return p->bval;
    }

    std::string get_str(std::string_view key, std::string_view def = "") const {
        const Json* p = find(key);
        if (!p || p->type != Type::String) return std::string(def);
        return p->sval;
    }
};

class JsonParser {
    std::string_view s;
    size_t pos = 0;

    void skip_ws() {
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\r' || s[pos] == '\n')) {
            ++pos;
        }
    }

    bool parse_string(std::string& out) {
        if (pos >= s.size() || s[pos] != '"') return false;
        ++pos;
        out.clear();
        while (pos < s.size()) {
            char c = s[pos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos >= s.size()) return false;
                char esc = s[pos++];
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
                        if (pos + 4 > s.size()) return false;
                        unsigned code = 0;
                        for (int i = 0; i < 4; ++i) {
                            char h = s[pos++];
                            code <<= 4;
                            if (h >= '0' && h <= '9') code |= (h - '0');
                            else if (h >= 'a' && h <= 'f') code |= (h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') code |= (h - 'A' + 10);
                            else return false;
                        }
                        if (code < 0x80) {
                            out.push_back(static_cast<char>(code));
                        } else if (code < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
                            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        }
                        break;
                    }
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool parse_number(Json& out) {
        size_t start = pos;
        if (pos < s.size() && s[pos] == '-') ++pos;
        if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) return false;
        while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        bool is_float = false;
        if (pos < s.size() && s[pos] == '.') {
            is_float = true;
            ++pos;
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        }
        if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
            is_float = true;
            ++pos;
            if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) ++pos;
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        }
        if (!is_float) {
            int64_t val = 0;
            auto res = std::from_chars(s.data() + start, s.data() + pos, val);
            if (res.ec == std::errc{}) {
                out.type = Json::Type::Int;
                out.ival = val;
                return true;
            }
        }
        std::string tmp(s.substr(start, pos - start));
        try {
            out.type = Json::Type::Double;
            out.dval = std::stod(tmp);
            return true;
        } catch (...) {
            return false;
        }
    }

    bool parse_value(Json& out, int depth = 0) {
        if (depth > 64) return false;
        skip_ws();
        if (pos >= s.size()) return false;
        char c = s[pos];
        if (c == '"') {
            out.type = Json::Type::String;
            return parse_string(out.sval);
        }
        if (c == '{') {
            ++pos;
            out.type = Json::Type::Object;
            skip_ws();
            if (pos < s.size() && s[pos] == '}') {
                ++pos;
                return true;
            }
            while (pos < s.size()) {
                skip_ws();
                std::string key;
                if (!parse_string(key)) return false;
                skip_ws();
                if (pos >= s.size() || s[pos] != ':') return false;
                ++pos;
                Json val;
                if (!parse_value(val, depth + 1)) return false;
                out.oval.emplace_back(std::move(key), std::move(val));
                skip_ws();
                if (pos >= s.size()) return false;
                if (s[pos] == '}') {
                    ++pos;
                    return true;
                }
                if (s[pos] != ',') return false;
                ++pos;
            }
            return false;
        }
        if (c == '[') {
            ++pos;
            out.type = Json::Type::Array;
            skip_ws();
            if (pos < s.size() && s[pos] == ']') {
                ++pos;
                return true;
            }
            while (pos < s.size()) {
                Json val;
                if (!parse_value(val, depth + 1)) return false;
                out.aval.push_back(std::move(val));
                skip_ws();
                if (pos >= s.size()) return false;
                if (s[pos] == ']') {
                    ++pos;
                    return true;
                }
                if (s[pos] != ',') return false;
                ++pos;
            }
            return false;
        }
        if (c == 't' && s.substr(pos, 4) == "true") {
            pos += 4;
            out.type = Json::Type::Bool;
            out.bval = true;
            return true;
        }
        if (c == 'f' && s.substr(pos, 5) == "false") {
            pos += 5;
            out.type = Json::Type::Bool;
            out.bval = false;
            return true;
        }
        if (c == 'n' && s.substr(pos, 4) == "null") {
            pos += 4;
            out.type = Json::Type::Null;
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return parse_number(out);
        }
        return false;
    }

    explicit JsonParser(std::string_view input) : s(input), pos(0) {}

public:
    static bool parse(std::string_view input, Json& out) {
        JsonParser p(input);
        return p.parse_value(out);
    }
};

}  // namespace pv
