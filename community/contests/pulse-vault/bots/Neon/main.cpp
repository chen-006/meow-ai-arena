#include "json.hpp"
#include "state.hpp"
#include "combat.hpp"
#include "planner.hpp"

#include <charconv>
#include <iostream>
#include <string>
#include <string_view>

namespace {

int fallback_extract_turn_id(std::string_view line) {
    constexpr std::string_view key = "\"turn_id\"";
    auto field = line.find(key);
    if (field == std::string_view::npos) return -1;
    auto colon = line.find(':', field + key.size());
    if (colon == std::string_view::npos) return -1;
    auto start = line.find_first_not_of(" \t", colon + 1);
    if (start == std::string_view::npos) return -1;
    int turn = -1;
    if (std::from_chars(line.data() + start, line.data() + line.size(), turn).ec != std::errc{}) return -1;
    return turn;
}

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    pv::WorldState world;
    pv::BotPlanner planner;

    std::string line;
    line.reserve(65536);

    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;

        pv::Json msg;
        if (!pv::JsonParser::parse(line, msg)) {
            int tid = fallback_extract_turn_id(line);
            if (tid >= 0) {
                std::cout << "{\"turn_id\":" << tid << ",\"action\":\"WAIT\"}\n" << std::flush;
            }
            continue;
        }

        std::string msg_type = msg.get_str("type");
        if (msg_type == "game_over") {
            break;
        }
        if (msg_type != "turn") {
            continue;
        }

        int turn_id = msg.get_int("turn_id", -1);
        if (turn_id < 0) continue;

        std::string action = "WAIT";
        try {
            world.update(msg);
            action = planner.decide(world);
        } catch (...) {
            action = "WAIT";
        }

        std::cout << "{\"turn_id\":" << turn_id << ",\"action\":\"" << action << "\"}\n" << std::flush;
    }
    return 0;
}
