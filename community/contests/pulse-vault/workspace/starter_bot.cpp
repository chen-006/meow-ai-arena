#include <charconv>
#include <iostream>
#include <string>
#include <string_view>

// Only turn messages contain turn_id. Use a JSON parser for a richer policy.
int main() {
    using namespace std::string_view_literals;
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    constexpr auto key = "\"turn_id\""sv;
    std::string line;
    while (std::getline(std::cin, line)) {
        const auto field = line.find(key);
        if (field == std::string::npos) continue;
        const auto colon = line.find(':', field + key.size());
        if (colon == std::string::npos) continue;
        const auto start = line.find_first_not_of(" \t", colon + 1);
        if (start == std::string::npos) continue;
        int turn = 0;
        if (std::from_chars(line.data() + start, line.data() + line.size(), turn).ec != std::errc{}) continue;
        // Replace this one-line policy. New floors reuse the same process.
        constexpr auto action = "MOVE_RIGHT"sv;
        std::cout << "{\"turn_id\":" << turn << ",\"action\":\"" << action << "\"}\n" << std::flush;
    }
}
