#pragma once
#include <charconv>
#include <cstdio>
#include <string>
#include <string_view>

namespace warehouse {

// Input tokens are bounded by check_input.py, with no leading zeros.
class Input {
    std::string data;
    const char* p;
    void skip() { while (*p && *p <= ' ') ++p; }
public:
    Input() {
        char block[16384];
        while (auto n = std::fread(block, 1, sizeof block, stdin)) data.append(block, n);
        p = data.c_str();
    }
    int number() {
        skip();
        bool neg = *p == '-';
        p += neg;
        int value = 0;
        while (*p >= '0' && *p <= '9') value = 10*value + (*p++ - '0');
        return neg ? -value : value;
    }
    std::string_view word() {
        skip();
        auto start = p;
        while (*p > ' ') ++p;
        return {start, size_t(p-start)};
    }
};

class Output {
    std::string data;
    void add(std::string_view s) { data.append(s); }
    void add(long long n) {
        char buf[24];
        data.append(buf, std::to_chars(buf, buf+sizeof buf, n).ptr);
    }
    void flush() {
        std::fwrite(data.data(), 1, data.size(), stdout);
        data.clear();
    }
public:
    template<typename... Args> void line(Args... args) {
        (add(args), ...);
        data += '\n';
        if (data.size() >= 65536) flush();
    }
    ~Output() { flush(); }
};

} // namespace warehouse
