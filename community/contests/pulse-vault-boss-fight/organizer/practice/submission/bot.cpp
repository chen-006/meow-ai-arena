#include <algorithm>
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

using nlohmann::json;

struct Move {
    const char* action;
    int dx;
    int dy;
};

constexpr std::array<Move, 4> moves{{
    {"UP", 0, -1}, {"RIGHT", 1, 0}, {"DOWN", 0, 1}, {"LEFT", -1, 0},
}};

int distance(int x, int y, const json& enemy) {
    return std::abs(x - enemy.at("x").get<int>()) + std::abs(y - enemy.at("y").get<int>());
}

const char* decide(const json& turn) {
    const auto& enemies = turn.at("enemies");
    if (enemies.empty()) {
        return "WAIT";
    }

    const auto map = turn.at("map").get<std::vector<std::string>>();
    const char* best_action = "WAIT";
    int best_score = std::numeric_limits<int>::min();
    for (const Move& move : moves) {
        int score = 0;
        bool actionable = false;
        for (const auto& player : turn.at("players")) {
            if (player.at("hp").get<int>() <= 0) {
                continue;
            }
            const int x = player.at("x").get<int>();
            const int y = player.at("y").get<int>();
            const int next_x = x + move.dx;
            const int next_y = y + move.dy;
            if (next_y < 0 || next_y >= static_cast<int>(map.size()) || next_x < 0 ||
                next_x >= static_cast<int>(map[next_y].size()) ||
                map[next_y][next_x] == '#' || map[next_y][next_x] == 'O') {
                continue;
            }
            actionable = true;
            int current = std::numeric_limits<int>::max();
            int next = std::numeric_limits<int>::max();
            for (const auto& enemy : enemies) {
                current = std::min(current, distance(x, y, enemy));
                next = std::min(next, distance(next_x, next_y, enemy));
            }
            score += next == 0 ? 4 : current - next;
        }
        if (actionable && score > best_score) {
            best_score = score;
            best_action = move.action;
        }
    }
    return best_action;
}

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    std::string line;
    while (std::getline(std::cin, line)) {
        try {
            const auto turn = json::parse(line);
            const json reply{{"turn_id", turn.at("turn_id")}, {"action", decide(turn)}};
            std::cout << reply.dump() << '\n' << std::flush;
        } catch (const json::exception& error) {
            std::cerr << error.what() << '\n';
            return 1;
        }
    }
}
