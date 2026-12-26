#pragma once

#include <charconv>
#include <concepts>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

// The checker restricts tokens to ASCII, decimal numbers, and whitespace.
// Stream the events instead of storing each line for every tick to revisit.
class Input {
    char data[65536];
    std::size_t at = 0, end = 0;

    char next() {
        if (at == end) {
            end = std::fread(data, 1, sizeof data, stdin);
            at = 0;
            if (end == 0) return 0;
        }
        return data[at++];
    }

    char start() {
        char c;
        do {
            c = next();
        } while (c && c <= ' ');
        return c;
    }

  public:
    int number() {
        char c = start();
        bool negative = c == '-';
        if (negative) c = next();
        int out = 0;
        while (c >= '0' && c <= '9') {
            out = out * 10 + (c - '0');
            c = next();
        }
        return negative ? -out : out;
    }

    char keyword() {
        char c = start();
        while (next() > ' ') {
        }
        return c;
    }

    std::string row() {
        std::string s;
        for (char c = start(); c > ' '; c = next()) s.push_back(c);
        return s;
    }
};

class Log {
    // Every field comes from a fixed label or a bounded integer. The
    // longest REPORT line is comfortably below 256 bytes.
    char data[65536 + 256];
    char* out = data;

    void append(std::string_view s) {
        std::memcpy(out, s.data(), s.size());
        out += s.size();
    }
    template <std::integral T> void append(T number) {
        out = std::to_chars(out, out + 32, number).ptr;
    }

  public:
    void flush() {
        std::fwrite(data, 1, out - data, stdout);
        out = data;
    }
    template <class... T> void line(const T&... fields) {
        (append(fields), ...);
        *out++ = '\n';
        if (out - data >= 65536) flush();
    }
};
