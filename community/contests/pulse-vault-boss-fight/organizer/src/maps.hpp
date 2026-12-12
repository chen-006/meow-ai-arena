#pragma once

#include "game.hpp"

#include <array>

namespace duet {

struct RingerLayout {
    std::vector<std::string> map;
    Point entrance;
    Point boss;
    Point gong;
    std::array<Point, 4> bells;
    std::array<Point, 2> coffins;
};

struct DuetLayout {
    struct StageSection {
        Point center;
        std::vector<Point> tiles;
    };

    std::vector<std::string> map;
    Point lead;
    Point partner;
    Point boss;
    Point lute;
    std::array<Point, 2> entrance;
    std::array<Point, 3> doors;
    std::array<std::array<Point, 2>, 4> buttons;
    std::array<StageSection, 4> stage;
};

RingerLayout makeRingerLayout(Game& game);
DuetLayout makeDuetLayout(Game& game);
bool buttonsReachable(const DuetLayout& layout);

} // namespace duet
