#pragma once
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace jutil {

struct JVal {
    enum Type : uint8_t { NUL = 0, BOOL, INT, DOUBLE, STR, ARR, OBJ };
    Type type = NUL;
    bool b = false;
    int64_t i = 0;
    double d = 0.0;
    std::string s;
    std::vector<JVal> arr;
    std::vector<std::pair<std::string, JVal>> obj;

    bool is_null() const { return type == NUL; }
    bool is_obj() const { return type == OBJ; }
    bool is_arr() const { return type == ARR; }
    bool is_str() const { return type == STR; }
    bool is_int() const { return type == INT; }

    const JVal* find(std::string_view key) const {
        if (type != OBJ) return nullptr;
        for (const auto& kv : obj) {
            if (kv.first == key) return &kv.second;
        }
        return nullptr;
    }

    bool has(std::string_view key) const {
        const JVal* v = find(key);
        return v != nullptr && v->type != NUL;
    }

    int as_int(int def = 0) const {
        if (type == INT) return static_cast<int>(i);
        if (type == DOUBLE) return static_cast<int>(d);
        return def;
    }

    double as_double(double def = 0.0) const {
        if (type == DOUBLE) return d;
        if (type == INT) return static_cast<double>(i);
        return def;
    }

    bool as_bool(bool def = false) const {
        if (type == BOOL) return b;
        return def;
    }

    std::string_view as_str(std::string_view def = "") const {
        if (type == STR) return s;
        return def;
    }

    int get_int(std::string_view key, int def = 0) const {
        const JVal* v = find(key);
        return v ? v->as_int(def) : def;
    }

    bool get_bool(std::string_view key, bool def = false) const {
        const JVal* v = find(key);
        return v ? v->as_bool(def) : def;
    }

    std::string_view get_str(std::string_view key, std::string_view def = "") const {
        const JVal* v = find(key);
        return v ? v->as_str(def) : def;
    }

    const std::vector<JVal>& get_arr(std::string_view key) const {
        static const std::vector<JVal> empty_arr;
        const JVal* v = find(key);
        return (v && v->type == ARR) ? v->arr : empty_arr;
    }
};

class Parser {
    std::string_view src;
    size_t pos = 0;

    void skip_ws() {
        while (pos < src.size()) {
            unsigned char c = static_cast<unsigned char>(src[pos]);
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos;
            else break;
        }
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
        uint32_t val = 0;
        for (int k = 0; k < 4 && pos < src.size(); ++k, ++pos) {
            char c = src[pos];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= (c - '0');
            else if (c >= 'a' && c <= 'f') val |= (c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') val |= (c - 'A' + 10);
        }
        return val;
    }

    bool parse_string(std::string& out) {
        if (pos >= src.size() || src[pos] != '"') return false;
        ++pos;
        out.clear();
        while (pos < src.size()) {
            char c = src[pos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos >= src.size()) return false;
                char esc = src[pos++];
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
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos + 1 < src.size() && src[pos] == '\\' && src[pos + 1] == 'u') {
                            pos += 2;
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
        return false;
    }

    bool parse_value(JVal& v, int depth) {
        if (depth > 64) return false;
        skip_ws();
        if (pos >= src.size()) return false;
        char c = src[pos];
        if (c == '"') {
            v.type = JVal::STR;
            return parse_string(v.s);
        }
        if (c == '{') {
            ++pos;
            v.type = JVal::OBJ;
            v.obj.clear();
            skip_ws();
            if (pos < src.size() && src[pos] == '}') {
                ++pos;
                return true;
            }
            while (pos < src.size()) {
                skip_ws();
                std::string key;
                if (!parse_string(key)) return false;
                skip_ws();
                if (pos >= src.size() || src[pos] != ':') return false;
                ++pos;
                JVal child;
                if (!parse_value(child, depth + 1)) return false;
                v.obj.emplace_back(std::move(key), std::move(child));
                skip_ws();
                if (pos < src.size() && src[pos] == ',') {
                    ++pos;
                } else if (pos < src.size() && src[pos] == '}') {
                    ++pos;
                    return true;
                } else {
                    return false;
                }
            }
            return false;
        }
        if (c == '[') {
            ++pos;
            v.type = JVal::ARR;
            v.arr.clear();
            skip_ws();
            if (pos < src.size() && src[pos] == ']') {
                ++pos;
                return true;
            }
            while (pos < src.size()) {
                JVal child;
                if (!parse_value(child, depth + 1)) return false;
                v.arr.push_back(std::move(child));
                skip_ws();
                if (pos < src.size() && src[pos] == ',') {
                    ++pos;
                } else if (pos < src.size() && src[pos] == ']') {
                    ++pos;
                    return true;
                } else {
                    return false;
                }
            }
            return false;
        }
        if (c == 't') {
            if (src.substr(pos, 4) == "true") {
                pos += 4;
                v.type = JVal::BOOL;
                v.b = true;
                return true;
            }
            return false;
        }
        if (c == 'f') {
            if (src.substr(pos, 5) == "false") {
                pos += 5;
                v.type = JVal::BOOL;
                v.b = false;
                return true;
            }
            return false;
        }
        if (c == 'n') {
            if (src.substr(pos, 4) == "null") {
                pos += 4;
                v.type = JVal::NUL;
                return true;
            }
            return false;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            size_t start = pos;
            if (src[pos] == '-') ++pos;
            bool is_float = false;
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
            if (pos < src.size() && src[pos] == '.') {
                is_float = true;
                ++pos;
                while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
            }
            if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
                is_float = true;
                ++pos;
                if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) ++pos;
                while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
            }
            if (!is_float) {
                int64_t iv = 0;
                auto res = std::from_chars(src.data() + start, src.data() + pos, iv);
                if (res.ec == std::errc{}) {
                    v.type = JVal::INT;
                    v.i = iv;
                    return true;
                }
            }
            std::string tmp(src.substr(start, pos - start));
            char* endp = nullptr;
            double dv = std::strtod(tmp.c_str(), &endp);
            v.type = JVal::DOUBLE;
            v.d = dv;
            return true;
        }
        return false;
    }

public:
    explicit Parser(std::string_view s) : src(s), pos(0) {}
    bool parse(JVal& root) {
        if (!parse_value(root, 0)) return false;
        skip_ws();
        return pos == src.size();
    }
};

inline bool parse_json(std::string_view line, JVal& out) {
    Parser p(line);
    return p.parse(out);
}

inline bool fallback_extract_turn_id(std::string_view line, int& turn_out) {
    constexpr std::string_view key = "\"turn_id\"";
    auto field = line.find(key);
    if (field == std::string_view::npos) return false;
    auto colon = line.find(':', field + key.size());
    if (colon == std::string_view::npos) return false;
    auto start = line.find_first_not_of(" \t", colon + 1);
    if (start == std::string_view::npos) return false;
    auto res = std::from_chars(line.data() + start, line.data() + line.size(), turn_out);
    return res.ec == std::errc{};
}

} // namespace jutil
