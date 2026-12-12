#include "maps.hpp"

#include <algorithm>
#include <array>
#include <ranges>
#include <stdexcept>

namespace duet {
namespace {

constexpr int width = 19;
constexpr int height = 15;
constexpr int area = width * height;
constexpr std::array<Point, 4> cardinal = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
constexpr int pillarSpacing = 4;
constexpr int buttonPairSpacing = 3;

struct PillarRegion {
    Point low;
    Point high;
};

constexpr std::array<PillarRegion, 3> pillarRegions = {{
    {{8, 7}, {10, 8}},
    {{3, 3}, {6, 8}},
    {{12, 3}, {15, 8}},
}};

std::vector<std::string> emptyRoom() {
    std::vector<std::string> rows(height, std::string(width, '.'));
    rows.front().assign(width, '#');
    rows.back().assign(width, '#');
    for (std::string& row : rows) {
        row.front() = '#';
        row.back() = '#';
    }
    return rows;
}

bool layoutFloor(const std::vector<std::string>& map, Point pos) {
    return pos.y >= 0 && pos.y < height && pos.x >= 0 && pos.x < width && map[pos.y][pos.x] == '.';
}

int tileIndex(Point pos) {
    return pos.y * width + pos.x;
}

Point tilePoint(int index) {
    return {index % width, index / width};
}

int pairIndex(int first, int second) {
    return first * area + second;
}

int orientation(const std::array<Point, 2>& pair, int reversed) {
    return pairIndex(tileIndex(pair[reversed]), tileIndex(pair[1 - reversed]));
}

using PairGraph = std::array<std::array<int, 4>, area>;

int movePair(const PairGraph& moves, int first, int second, int action) {
    const int nextFirst = moves[first][action];
    const int nextSecond = moves[second][action];
    if (nextFirst == nextSecond || (nextFirst == second && nextSecond == first)) {
        return pairIndex(first, second);
    }
    return pairIndex(nextFirst, nextSecond);
}

int repelPartner(int pair, int previous, int lute) {
    const int lead = pair / area;
    if (pair % area == lute && previous != lute && previous != lead) {
        return pairIndex(lead, previous);
    }
    return pair;
}

template <typename Stop>
std::vector<bool> reachablePairs(const std::vector<std::string>& map, std::vector<int> frontier,
                                 Stop stop, int lute = -1) {
    PairGraph moves{};
    for (int tile = 0; tile < area; ++tile) {
        for (int action = 0; action < 4; ++action) {
            const Point next = tilePoint(tile) + cardinal[action];
            moves[tile][action] = layoutFloor(map, next) ? tileIndex(next) : tile;
        }
    }
    std::vector<bool> seen(area * area, false);
    for (int start : frontier) seen[start] = true;
    for (std::size_t cursor = 0; cursor < frontier.size(); ++cursor) {
        const int pair = frontier[cursor];
        if (stop(pair)) continue;
        for (int action = 0; action < 4; ++action) {
            int next = movePair(moves, pair / area, pair % area, action);
            if (lute >= 0) next = repelPartner(next, pair % area, lute);
            if (!seen[next]) {
                seen[next] = true;
                frontier.push_back(next);
            }
        }
    }
    return seen;
}

void placeSection(DuetLayout& layout, std::size_t id, Point low, Point high, Point center) {
    auto& section = layout.stage[id];
    section.center = center;
    for (int y = low.y; y <= high.y; ++y) {
        for (int x = low.x; x <= high.x; ++x) {
            section.tiles.push_back({x, y});
            layout.map[y][x] = 'S';
        }
    }
}

DuetLayout duetRoom() {
    DuetLayout layout{};
    layout.map = emptyRoom();
    layout.lead = {7, 12};
    layout.partner = {8, 12};
    layout.entrance = {{{8, 11}, {10, 11}}};
    layout.doors = {{{8, 10}, {9, 10}, {10, 10}}};
    layout.boss = {9, 2};
    layout.lute = {9, 3};
    layout.map[10].assign(width, '#');
    for (int y = 11; y < 14; ++y) {
        for (int x = 1; x < 18; ++x) {
            if (x < 5 || x > 13) layout.map[y][x] = '#';
        }
    }
    for (Point pos : layout.doors) layout.map[pos.y][pos.x] = 'D';
    layout.map[13][8] = 'O';
    placeSection(layout, 0, {5, 2}, {7, 5}, {6, 4});
    placeSection(layout, 1, {11, 2}, {13, 5}, {12, 4});
    placeSection(layout, 2, {8, 5}, {10, 5}, {9, 5});
    placeSection(layout, 3, {8, 2}, {10, 4}, {9, 3});
    return layout;
}

bool placePillars(Game& game, DuetLayout& layout) {
    std::vector<Point> placed;
    for (const auto& region : pillarRegions) {
        std::vector<Point> candidates;
        for (int y = region.low.y; y <= region.high.y; ++y) {
            for (int x = region.low.x; x <= region.high.x; ++x) {
                const Point tile{x, y};
                if (!layoutFloor(layout.map, tile)) continue;
                if (std::ranges::any_of(placed, [&](Point pillar) {
                        return tile.y == pillar.y || distance(tile, pillar) < pillarSpacing;
                    })) continue;
                candidates.push_back(tile);
            }
        }
        if (candidates.empty()) return false;
        const Point pillar = candidates[game.random(static_cast<int>(candidates.size()))];
        layout.map[pillar.y][pillar.x] = 'O';
        placed.push_back(pillar);
    }
    return true;
}

Point randomButtonOffset(Game& game) {
    const int direction = game.random(4);
    const int reach = 2 + game.random(3);
    if (direction == 0) return {reach, 0};
    if (direction == 1) return {0, reach};
    const int dx = 1 + game.random(reach - 1);
    return {dx, direction == 2 ? reach - dx : dx - reach};
}

int buttonRegion(Point doubledMidpoint) {
    if (doubledMidpoint.x < 13) return 0;
    if (doubledMidpoint.x > 23) return 2;
    return 1;
}

bool buttonFloor(const DuetLayout& layout, Point point) {
    const Point leftDoor = layout.doors.front();
    const Point rightDoor = layout.doors.back();
    if (point.y >= leftDoor.y || !layoutFloor(layout.map, point)) return false;
    return point.y != leftDoor.y - 1 || point.x < leftDoor.x || point.x > rightDoor.x;
}

bool placeButtons(Game& game, DuetLayout& layout) {
    for (auto pair = layout.buttons.begin(); pair != layout.buttons.end(); ++pair) {
        const auto used = std::ranges::subrange(layout.buttons.begin(), pair);
        std::vector<Point> candidates;
        Point offset;
        for (int attempt = 0; attempt < 24 && candidates.empty(); ++attempt) {
            const int region = game.random(3);
            offset = randomButtonOffset(game);
            if (std::ranges::any_of(used, [&](const auto& prior) {
                    return prior[1] - prior[0] == offset;
                })) continue;
            for (int y = 1; y < layout.doors.front().y; ++y) {
                for (int x = 1; x < width - 1; ++x) {
                    const Point first{x, y};
                    const Point second = first + offset;
                    const Point midpoint = first + second;
                    if (buttonRegion(midpoint) != region || (region == 1 && midpoint.y < 12)) continue;
                    if (!buttonFloor(layout, first) || !buttonFloor(layout, second)) continue;
                    if (std::ranges::any_of(used, [&](const auto& prior) {
                            return first == prior[0] || first == prior[1] ||
                                   second == prior[0] || second == prior[1];
                        })) continue;
                    if (pair != layout.buttons.begin()) {
                        const auto& prior = *(pair - 1);
                        if (distance(midpoint, prior[0] + prior[1]) < 2 * buttonPairSpacing) continue;
                    }
                    candidates.push_back(first);
                }
            }
        }
        if (candidates.empty()) return false;
        const Point first = candidates[game.random(static_cast<int>(candidates.size()))];
        *pair = {first, first + offset};
    }
    return true;
}

} // namespace

RingerLayout makeRingerLayout(Game& game) {
    RingerLayout layout{emptyRoom(), {9, 11}, {}, {9, 1}, {}, {{{1, 1}, {17, 1}}}};
    for (int index = 0; index < 4; ++index) {
        Point bell = {index % 2 == 0 ? 3 : 13, index < 2 ? 3 : 8};
        bell.x += game.random(3);
        bell.y += game.random(3);
        layout.bells[index] = bell;
        layout.map[bell.y][bell.x] = 'B';
    }
    const bool left = game.random(2) == 0;
    layout.boss = layout.bells[left ? 0 : 1] + Point{left ? 1 : -1, 1};
    for (Point pos : layout.coffins) layout.map[pos.y][pos.x] = 'C';
    return layout;
}

bool buttonsReachable(const DuetLayout& layout) {
    auto map = layout.map;
    const int outsideStart = pairIndex(tileIndex(layout.lead), tileIndex(layout.partner));
    const std::array entrances{orientation(layout.entrance, 0), orientation(layout.entrance, 1)};
    const auto outside = reachablePairs(map, {outsideStart}, [&](int pair) {
        return std::ranges::find(entrances, pair) != entrances.end();
    });
    auto openMap = map;
    for (Point door : layout.doors) openMap[door.y][door.x] = '.';
    const int doorRow = layout.doors.front().y;
    const std::array<Point, 2> standardEntry = {{
        {layout.doors.front().x, doorRow - 1}, {layout.doors.back().x, doorRow - 1}
    }};
    const bool clearStandardEntry = std::ranges::all_of(standardEntry, [&](Point point) {
        return layoutFloor(map, point);
    });
    std::array<std::vector<int>, 4> starts;
    for (std::size_t side = 0; side < entrances.size(); ++side) {
        if (!outside[entrances[side]]) continue;
        reachablePairs(openMap, {entrances[side]}, [&](int pair) {
            if (tilePoint(pair / area).y >= doorRow || tilePoint(pair % area).y >= doorRow) return false;
            // This is the first beat both players are inside. No further move uses the open map.
            starts[side].push_back(pair);
            return true;
        });
        if (starts[side].empty()) return false;
        if (clearStandardEntry) {
            const int standard = orientation(standardEntry, static_cast<int>(side));
            if (std::ranges::find(starts[side], standard) == starts[side].end()) return false;
            // Check the straight crossing independently of slower paths through the open door.
            starts[side + entrances.size()] = {standard};
        }
    }
    if (starts[0].empty() && starts[1].empty()) return false;

    for (std::size_t index = 0; index < layout.buttons.size(); ++index) {
        const auto& pair = layout.buttons[index];
        if (!layoutFloor(map, pair[0]) || !layoutFloor(map, pair[1])) return false;
        const std::array targets{orientation(pair, 0), orientation(pair, 1)};
        std::array<std::vector<int>, 4> next;
        for (const auto& frontier : starts) {
            if (frontier.empty()) continue;
            const auto reached = reachablePairs(map, frontier, [&](int state) {
                return std::ranges::find(targets, state) != targets.end();
            });
            if (!reached[targets[0]] && !reached[targets[1]]) return false;
            for (std::size_t side = 0; side < targets.size(); ++side) {
                if (reached[targets[side]]) next[side] = {targets[side]};
            }
        }
        starts = std::move(next);
        // Both players can wait on the pressed pair until this section collapses.
        for (Point pos : layout.stage[index].tiles) map[pos.y][pos.x] = '.';
    }

    const int lute = tileIndex(layout.lute);
    for (const auto& frontier : starts) {
        if (frontier.empty()) continue;
        const auto reached = reachablePairs(map, frontier, [=](int pair) { return pair / area == lute; }, lute);
        const auto row = reached.begin() + pairIndex(lute, 0);
        if (std::none_of(row, row + area, [](bool value) { return value; })) return false;
    }
    return true;
}

DuetLayout makeDuetLayout(Game& game) {
    const DuetLayout empty = duetRoom();
    for (int retry = 0; retry < 10; ++retry) {
        DuetLayout layout = empty;
        if (!placePillars(game, layout)) continue;
        for (int buttonRetry = 0; buttonRetry < 8; ++buttonRetry) {
            if (placeButtons(game, layout) && buttonsReachable(layout)) return layout;
        }
    }

    DuetLayout fallback = empty;
    fallback.buttons = {{{{{7, 7}, {9, 7}}}, {{{2, 5}, {2, 7}}}, {{{13, 6}, {15, 7}}}, {{{7, 8}, {10, 8}}}}};
    for (Point pos : {Point{9, 8}, Point{3, 3}, Point{14, 6}}) {
        fallback.map[pos.y][pos.x] = 'O';
    }
    if (!buttonsReachable(fallback)) throw std::logic_error("duet fallback layout is unreachable");
    return fallback;
}

} // namespace duet
