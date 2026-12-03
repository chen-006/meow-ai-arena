#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string_view>
#include <vector>

// A turn owns its line until the bot finishes reading this tree.
class Json {
public:
    struct Node {
        std::string_view value;
        std::string_view key;
        int first = -1;
        int next = -1;
        char type = 0;

        int number(int fallback = 0) const {
            int n = fallback;
            if (value.empty() || type != 'n') return fallback;
            auto result = std::from_chars(value.data(), value.data() + value.size(), n);
            return result.ec == std::errc{} ? n : fallback;
        }

        bool yes() const { return value == "true"; }
    };

    void parse(std::string_view line) {
        data = line;
        cursor = 0;
        nodes.clear();
        read();
    }

    const Node& operator[](int n) const {
        return n >= 0 && static_cast<size_t>(n) < nodes.size() ? nodes[n] : empty;
    }

    int find(int n, std::string_view name) const {
        for (int child = (*this)[n].first; child >= 0; child = nodes[child].next) {
            if (nodes[child].key == name) return child;
        }
        return -1;
    }

    std::string_view str(int n, std::string_view name) const {
        const Node& field = (*this)[find(n, name)];
        return field.type == '"' ? field.value : std::string_view{};
    }

    int num(int n, std::string_view name, int fallback = 0) const {
        return (*this)[find(n, name)].number(fallback);
    }

    bool flag(int n, std::string_view name) const { return (*this)[find(n, name)].yes(); }
    int first(int n) const { return (*this)[n].first; }
    int next(int n) const { return (*this)[n].next; }

private:
    std::string_view data;
    size_t cursor = 0;
    std::vector<Node> nodes;
    const Node empty{};

    void spaces() {
        while (cursor < data.size() && data[cursor] <= ' ') ++cursor;
    }

    std::string_view string() {
        size_t start = ++cursor;
        while (cursor < data.size() && data[cursor] != '"') {
            if (data[cursor++] == '\\' && cursor < data.size()) ++cursor;
        }
        auto result = data.substr(start, cursor - start);
        if (cursor < data.size()) ++cursor;
        return result;
    }

    int read(std::string_view key = {}) {
        spaces();
        if (cursor >= data.size()) return -1;
        int n = static_cast<int>(nodes.size());
        nodes.push_back({});
        nodes[n].key = key;
        char token = data[cursor];
        nodes[n].type = token;
        if (token == '"') {
            nodes[n].value = string();
        } else if (token == '[' || token == '{') {
            char end = token == '[' ? ']' : '}';
            ++cursor;
            int prior = -1;
            spaces();
            while (cursor < data.size() && data[cursor] != end) {
                std::string_view field;
                if (token == '{') {
                    if (data[cursor] != '"') break;
                    field = string();
                    spaces();
                    if (cursor >= data.size() || data[cursor++] != ':') break;
                }
                int child = read(field);
                if (child < 0) break;
                if (prior < 0) nodes[n].first = child;
                else nodes[prior].next = child;
                prior = child;
                spaces();
                if (cursor >= data.size() || data[cursor] != ',') break;
                ++cursor;
                spaces();
            }
            if (cursor < data.size() && data[cursor] == end) ++cursor;
        } else {
            size_t start = cursor;
            while (cursor < data.size()) {
                char c = data[cursor];
                if (c <= ' ' || c == ',' || c == ']' || c == '}') break;
                ++cursor;
            }
            nodes[n].type = token == 'n' ? 0 : 'n';
            nodes[n].value = data.substr(start, cursor - start);
        }
        return n;
    }
};

