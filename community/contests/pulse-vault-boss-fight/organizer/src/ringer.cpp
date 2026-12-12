#include "ringer.hpp"

#include "maps.hpp"

#include <algorithm>
#include <array>
#include <queue>

namespace duet {
namespace {

constexpr std::array<Point, 4> cardinal = {{{0, 1}, {-1, 0}, {1, 0}, {0, -1}}};
constexpr std::array<Point, 8> surrounding = {{{0, 1}, {-1, 0}, {1, 0}, {0, -1},
                                               {-1, 1}, {1, 1}, {-1, -1}, {1, -1}}};
constexpr std::array<int, 4> clockwise = {1, 3, 0, 2};
constexpr std::array<std::string_view, 4> bellSummons = {
    "BLUE_DRAGON", "OGRE", "RIFT_SPECTER", "HEAVY_MINOTAUR"
};
constexpr std::array<std::string_view, 4> coffinSummons = {
    "BLACK_SKELETON", "BLACK_ARMORED_SKELETON", "BLACK_SKELETON_MAGE", "BLACK_SKELETON_KNIGHT"
};

constexpr unsigned periodicResummon = 1;
constexpr unsigned lowerCoffins = 2;
constexpr unsigned delayedBellWalk = 4;
constexpr unsigned randomTargetBell = 8;
constexpr unsigned mirrorBossStart = 16;
constexpr int resummonInterval = 16;
constexpr int stunTurns = 4;
constexpr int wakeKills = 2;
constexpr auto stunned = "RINGER_STUNNED";
struct GongWall {
    Point midpoint;
    Point tangent;
    Point outward;
};
constexpr std::array<GongWall, 4> gongWalls = {{
    {{9, 1}, {1, 0}, {0, -1}}, {{9, 13}, {1, 0}, {0, 1}},
    {{1, 7}, {0, 1}, {-1, 0}}, {{17, 7}, {0, 1}, {1, 0}}
}};
constexpr int gongOffset = 2;
constexpr std::uint64_t gongSalt = 0x99ad0a3fe97ae830ULL;
constexpr std::uint64_t gongSequenceSalt = 0xea496058e2efc569ULL;
constexpr std::uint64_t shuffleSalt = 0xa0761d6478bd642fULL;
constexpr std::uint64_t targetSalt = 0xe7037ed1a0b428dbULL;
constexpr std::uint64_t firstTargetSalt = 0x589965cc75374cc3ULL;
constexpr std::uint64_t coffinSalt = 0x8ebc6af09c88c6e3ULL;

std::size_t variantIndex(std::uint64_t& state, std::uint64_t count) {
    // Independent SplitMix64 stream with rejection sampling to avoid modulo bias.
    const auto threshold = (std::uint64_t{0} - count) % count;
    for (;;) {
        state += 0x9e3779b97f4a7c15ULL;
        auto word = state;
        word = (word ^ (word >> 30)) * 0xbf58476d1ce4e5b9ULL;
        word = (word ^ (word >> 27)) * 0x94d049bb133111ebULL;
        word ^= word >> 31;
        if (word >= threshold) return static_cast<std::size_t>(word % count);
    }
}

bool hasRingTest(const Game& game, unsigned test) {
    return (game.encounterState.at("ring_tests").get<unsigned>() & test) != 0;
}

void clearResummon(Json& bell, Json& link) {
    bell.erase("resummon_check_on");
    bell.erase("resummon_on");
    link.erase("resummon_after");
}

Json xy(Point p) { return {{"x", p.x}, {"y", p.y}}; }
Point point(const Json& value) { return {value.at("x"), value.at("y")}; }

Enemy* activeEnemy(Game& game, int id) {
    const auto found = std::ranges::find_if(game.enemies, [id](const Enemy& enemy) {
        return enemy.id == id && enemy.hp > 0;
    });
    return found != game.enemies.end() ? &*found : nullptr;
}

bool vacant(Game& game, Point p) {
    return game.canEnter(p) && game.playerAt(p) == nullptr && game.enemyAt(p) == nullptr;
}

bool resolved(const Json& bell) {
    return bell.at("broken").get<bool>() || bell.at("rung").get<bool>();
}

void clearTell(Enemy& enemy) {
    enemy.telegraph.clear();
    enemy.telegraphData = Json::object();
}

void reportBells(Game& game, int target) {
    auto& bells = game.publicState["bells"];
    for (std::size_t index = 0; index < bells.size(); ++index) {
        Json& bell = bells[index];
        if (bell.at("broken").get<bool>()) bell["state"] = "broken";
        else if (bell.at("rung").get<bool>()) bell["state"] = "black";
        else bell["state"] = static_cast<int>(index) == target ? "red" : "gold";
    }
    if (target < 0) game.publicState.erase("target_bell");
    else game.publicState["target_bell"] = target + 1;
}

void selectBell(Game& game, Enemy& boss, int start) {
    int target = start;
    for (std::size_t count = 0; count < bellSummons.size(); ++count) {
        if (!resolved(game.publicState["bells"][target])) break;
        target = clockwise[target];
    }
    boss.state["target_bell"] = target;
    reportBells(game, target);
}

void selectAfterResolution(Game& game, Enemy& boss, int previousTarget) {
    if (!hasRingTest(game, randomTargetBell)) {
        selectBell(game, boss, clockwise[previousTarget]);
        return;
    }
    std::array<int, bellSummons.size()> remaining{};
    std::size_t count = 0;
    std::uint64_t resolvedMask = 0;
    const auto& bells = game.publicState.at("bells");
    for (std::size_t index = 0; index < remaining.size(); ++index) {
        if (resolved(bells[index])) resolvedMask |= std::uint64_t{1} << index;
        else remaining[count++] = static_cast<int>(index);
    }
    auto state = game.startingSeed() ^ targetSalt ^ resolvedMask;
    const int target = count == 0 ? -1 : remaining[variantIndex(state, count)];
    boss.state["target_bell"] = target;
    reportBells(game, target);
}

bool revealGong(Game& game) {
    auto& state = game.encounterState;
    const auto previous = state.value("last_gong_wall", gongWalls.size());
    const bool first = previous == gongWalls.size();
    const unsigned used = state.value("used_gong_walls", 0u);
    std::array<std::vector<Point>, gongWalls.size()> positions;
    std::vector<std::size_t> fresh;
    std::vector<std::size_t> reused;
    for (std::size_t wall = 0; wall < gongWalls.size(); ++wall) {
        if (wall == previous || (first && wall != 0)) continue;
        const auto [midpoint, tangent, outward] = gongWalls[wall];
        for (int offset = -gongOffset; offset <= gongOffset; ++offset) {
            const Point approach = midpoint + Point{tangent.x * offset, tangent.y * offset};
            const Point pos = approach + outward;
            if (game.inBounds(pos - tangent) && game.inBounds(pos + tangent) &&
                game.tile(approach) == '.' && vacant(game, approach) && !game.droppedWeaponAt(approach) &&
                (game.tile(pos) == '#' || game.tile(pos) == '.') &&
                !game.playerAt(pos) && !game.enemyAt(pos) && !game.droppedWeaponAt(pos)) {
                positions[wall].push_back(pos);
            }
        }
        if (!positions[wall].empty()) {
            auto& eligible = used & (1u << wall) ? reused : fresh;
            eligible.push_back(wall);
        }
    }
    const auto& eligible = fresh.empty() ? reused : fresh;
    if (eligible.empty()) return false;

    const auto count = state.value("gong_count", std::uint64_t{0});
    // A delayed reveal leaves this random draw and the combat stream unchanged.
    auto rng = game.startingSeed() ^ gongSalt ^ (count * gongSequenceSalt);
    const auto wall = eligible[variantIndex(rng, eligible.size())];
    const auto& cells = positions[wall];
    const Point gong = cells[variantIndex(rng, cells.size())];
    state["gong_count"] = count + 1;
    state["last_gong_wall"] = wall;
    state["used_gong_walls"] = used | (1u << wall);
    const Point tangent = gongWalls[wall].tangent;
    for (Point flank : {gong - tangent, gong + tangent}) {
        if (game.tile(flank) == '#') game.map[flank.y][flank.x] = '.';
    }
    game.map[gong.y][gong.x] = 'G';
    game.publicState["gong"] = xy(gong);
    game.event("GONG_REVEALED", {{"pos", xy(gong)}});
    return true;
}

unsigned absentWakeKinds(const Game& game) {
    unsigned absent = 0;
    for (std::size_t index = 0; index < bellSummons.size(); ++index) {
        const bool living = std::ranges::any_of(game.enemies, [kind = bellSummons[index]](const Enemy& enemy) {
            return enemy.hp > 0 && enemy.kind == kind;
        });
        if (!living) absent |= 1u << index;
    }
    return absent;
}

constexpr Point wakeCenter{9, 7};
constexpr int wakeMinimumDistance = 4;
constexpr std::size_t wakeQuadrantCount = 4;

std::array<std::vector<Point>, wakeQuadrantCount> wakeSpawnCells(Game& game, Point lead, unsigned used) {
    std::array<std::vector<Point>, wakeQuadrantCount> cells;
    for (int y = 0; y < static_cast<int>(game.map.size()); ++y) {
        if (y == wakeCenter.y) continue;
        for (int x = 0; x < static_cast<int>(game.map[y].size()); ++x) {
            if (x == wakeCenter.x) continue;
            const std::size_t quadrant = 2 * (y > wakeCenter.y) + (x > wakeCenter.x);
            if (used & (1u << quadrant)) continue;
            const Point pos{x, y};
            if (game.tile(pos) != '.' || !vacant(game, pos) || game.droppedWeaponAt(pos) ||
                distance(pos, lead) < wakeMinimumDistance) continue;
            cells[quadrant].push_back(pos);
        }
    }
    return cells;
}

void replenishWakeEnemies(Game& game) {
    const Player* player = game.player("lead");
    if (!player || player->hp <= 0) return;
    auto& state = game.encounterState;
    unsigned pending = state.at("wake_reinforcements").get<unsigned>() & absentWakeKinds(game);
    unsigned used = state.value("wake_used_quadrants", 0u);
    if (pending != 0) {
        const auto cells = wakeSpawnCells(game, player->pos, used);
        std::vector<std::size_t> eligible;
        for (std::size_t quadrant = 0; quadrant < cells.size(); ++quadrant) {
            if (!cells[quadrant].empty()) eligible.push_back(quadrant);
        }
        while (pending != 0 && !eligible.empty()) {
            const int slot = game.random(static_cast<int>(eligible.size()));
            const std::size_t quadrant = eligible[slot];
            eligible.erase(eligible.begin() + slot);
            const auto& positions = cells[quadrant];
            const Point pos = positions[game.random(static_cast<int>(positions.size()))];

            std::array<std::size_t, bellSummons.size()> absent{};
            int count = 0;
            for (std::size_t index = 0; index < bellSummons.size(); ++index) {
                if (pending & (1u << index)) absent[count++] = index;
            }
            const std::size_t index = absent[game.random(count)];
            const std::string_view kind = bellSummons[index];
            const int id = game.spawnEnemy(std::string(kind), pos).id;
            game.event("RINGER_REINFORCEMENT", {{"enemy", id}, {"kind", kind}, {"pos", xy(pos)}});
            used |= 1u << quadrant;
            pending &= ~(1u << index);
        }
    }
    if (pending != 0) {
        state["wake_reinforcements"] = pending;
        state["wake_used_quadrants"] = used;
    } else {
        state.erase("wake_reinforcements");
        state.erase("wake_used_quadrants");
    }
}

void revealGongIfReady(Game& game, Enemy& boss) {
    auto& bells = game.publicState["bells"];
    if (game.phase != 1 || !std::ranges::all_of(bells, resolved)) return;
    game.phase = 2;
    clearTell(boss);
    for (std::size_t index = 0; index < bells.size(); ++index) {
        const Point pos = point(bells[index]);
        Json& link = game.encounterState["bells"][index];
        if (Enemy* bell = activeEnemy(game, link["id"].get<int>())) bell->hp = 0;
        clearResummon(bells[index], link);
        game.map[pos.y][pos.x] = '.';
    }
    if (!revealGong(game)) game.encounterState["first_gong_pending"] = true;
    game.publicState["armor_damage"] = 0;
    reportBells(game, -1);
}

void bellChanged(Game& game, Enemy& boss, int index) {
    revealGongIfReady(game, boss);
    if (game.phase != 1) return;
    const int target = boss.state.at("target_bell");
    if (target == index) {
        if (boss.telegraph == "MALLET_RAISED") clearTell(boss);
        selectAfterResolution(game, boss, target);
    } else {
        reportBells(game, target);
    }
}

int bellAt(const Game& game, Point pos) {
    const auto& bells = game.publicState["bells"];
    for (std::size_t i = 0; i < bells.size(); ++i) {
        if (point(bells[i]) == pos && !bells[i].at("broken").get<bool>()) return static_cast<int>(i);
    }
    return -1;
}

int spawnAtBell(Game& game, std::string_view kind, Point bell, bool resummoning = false) {
    for (Point delta : {Point{0, 1}, Point{-1, 0}, Point{1, 0}}) {
        if (const Point pos = bell + delta; vacant(game, pos)) {
            return game.spawnEnemy(std::string(kind), pos).id;
        }
    }
    for (int radius = 1; radius <= 4; ++radius) {
        std::vector<Point> open;
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                const Point pos = bell + Point{dx, dy};
                if (std::abs(dx) + std::abs(dy) == radius && vacant(game, pos)) open.push_back(pos);
            }
        }
        if (!open.empty()) {
            const auto slot = resummoning ? 0 : game.random(static_cast<int>(open.size()));
            return game.spawnEnemy(std::string(kind), open[slot]).id;
        }
    }
    return 0;
}

void spawnFirstBellWave(Game& game, int index, Point bell, std::string_view source) {
    const int requested = source == "bell_warden" ? 4 : 2;
    Json ids = Json::array();

    const auto waveCell = [&](Point pos) {
        if (game.tile(pos) != '.' || !vacant(game, pos)) return false;
        for (const Player& player : game.players) {
            if (player.hp > 0 && distance(pos, player.pos) <= 1) return false;
        }
        for (const Json& coffin : game.encounterState.at("coffins")) {
            if (distance(pos, point(coffin.at("pos"))) <= 1) return false;
        }
        return true;
    };
    for (int radius = 1; radius <= 4 && ids.size() < static_cast<std::size_t>(requested); ++radius) {
        for (int dy = -radius; dy <= radius && ids.size() < static_cast<std::size_t>(requested); ++dy) {
            const int dx = radius - std::abs(dy);
            for (int x : {-dx, dx}) {
                const Point pos = bell + Point{x, dy};
                if (waveCell(pos)) ids.push_back(game.spawnEnemy("BLACK_SKELETON", pos).id);
                if (dx == 0 || ids.size() == static_cast<std::size_t>(requested)) break;
            }
        }
    }
    game.event("BELL_WAVE_SPAWNED", {{"bell", index + 1}, {"by", source}, {"requested", requested},
                                      {"spawned", std::move(ids)}});
}

void breakBell(Game& game, Enemy& boss, Point pos) {
    const int index = bellAt(game, pos);
    if (index < 0) return;
    Json& link = game.encounterState["bells"][index];
    if (Enemy* bell = activeEnemy(game, link["id"].get<int>())) bell->hp = 0;
    game.map[pos.y][pos.x] = '.';
    Json& bell = game.publicState["bells"][index];
    bell["broken"] = true;
    clearResummon(bell, link);
    game.event("BELL_BROKEN", {{"bell", index + 1}, {"pos", xy(pos)}});
    bellChanged(game, boss, index);
}

Point sight(Game& game, Point from, Point to) {
    const Point delta = to - from;
    const int gap = distance(from, to);
    if ((delta.x != 0 && delta.y != 0) || gap == 0 || gap > 6) return {};
    const Point heading = directionToward(from, to);
    for (Point pos = from + heading; pos != to; pos = pos + heading) {
        if (!vacant(game, pos)) return {};
    }
    return heading;
}

void walkToward(Game& game, Enemy& boss, Point target, bool chase) {
    std::queue<std::pair<Point, Point>> frontier;
    std::vector<std::vector<bool>> seen;
    for (const std::string& row : game.map) seen.emplace_back(row.size(), false);
    frontier.emplace(boss.pos, boss.pos);
    seen[boss.pos.y][boss.pos.x] = true;
    while (!frontier.empty()) {
        const auto [pos, first] = frontier.front();
        frontier.pop();
        for (Point direction : surrounding) {
            const Point next = pos + direction;
            const Point initial = pos == boss.pos ? next : first;
            if (next == target && (chase || vacant(game, next))) {
                if (initial != target || !chase) game.moveEnemy(boss, initial);
                return;
            }
            if (vacant(game, next) && !seen[next.y][next.x]) {
                seen[next.y][next.x] = true;
                frontier.emplace(next, initial);
            }
        }
    }
}

bool advanceCharge(Game& game, Enemy& boss, bool finale) {
    const Point pos = boss.pos + boss.intent;
    if (game.tile(pos) == 'B') {
        breakBell(game, boss, pos);
        return false;
    }
    if (!game.canEnter(pos)) return false;
    if (Player* player = game.playerAt(pos)) {
        game.hurtPlayer(*player, finale ? 8 : 4, "RINGER_CHARGE", boss.id);
        return false;
    }
    if (Enemy* blocker = game.enemyAt(pos)) {
        const int id = blocker->id;
        game.hurtEnemy(*blocker, finale ? 8 : 4, "RINGER_CHARGE", boss.intent);
        game.event("CHARGE_BLOCKED", {{"enemy", id}, {"pos", xy(pos)}});
        return false;
    }
    boss.pos = pos;
    if (finale && game.tile(pos) == 'G') {
        boss.invulnerable = false;
        const int lastHitTurn = game.turn + stunTurns;
        boss.state["stunned_through"] = lastHitTurn;
        game.event("GONG_STRUCK", {{"pos", xy(pos)}});
        game.event("RINGER_STUNNED", {{"enemy", boss.id}, {"through_turn", lastHitTurn}});
        return false;
    }
    return true;
}

void chargeBeat(Game& game, Enemy& boss) {
    const Point origin = boss.pos;
    const bool finale = game.phase == 2;
    if (finale) {
        while (advanceCharge(game, boss, true)) {}
        clearTell(boss);
        if (boss.state.contains("stunned_through")) {
            boss.telegraph = stunned;
            boss.telegraphData = {{"through_turn", boss.state.at("stunned_through")}};
        }
    } else if (advanceCharge(game, boss, false) && game.phase == 1) {
        boss.telegraph = "RINGER_CHARGING";
        boss.telegraphData = {{"from", xy(boss.pos)}, {"direction", xy(boss.intent)}, {"resolves_on", game.turn + 1}};
    } else {
        clearTell(boss);
        boss.state["next_move"] = game.turn + 2;
    }
    game.event("RINGER_CHARGE", {{"from", xy(origin)}, {"to", xy(boss.pos)}, {"direction", xy(boss.intent)}});
}

} // namespace

void setupRinger(Game& game) {
    const RingerLayout layout = makeRingerLayout(game);
    constexpr unsigned tests = mirrorBossStart | lowerCoffins;
    auto summons = bellSummons;
    auto shuffleState = game.startingSeed() ^ shuffleSalt;
    for (std::size_t count = summons.size(); count > 1; --count) {
        std::swap(summons[count - 1], summons[variantIndex(shuffleState, count)]);
    }
    game.map = layout.map;
    Player lead;
    lead.id = "lead";
    lead.pos = layout.entrance;
    game.players = {std::move(lead)};
    const Point bossStart = (tests & mirrorBossStart) ? layout.boss : Point{9, 2};
    Enemy& boss = game.spawnEnemy("BELL_WARDEN", bossStart, 4, true);
    boss.invulnerable = true;
    boss.state = {{"next_move", game.turn}};
    game.encounterState = {{"boss", boss.id}, {"ring_tests", tests}, {"wake_gate_enabled", true},
                           {"bells", Json::array()},
                           {"coffins", Json::array()}, {"won", false}};
    game.publicState = {{"bells", Json::array()}, {"coffins", Json::array()}};
    for (std::size_t index = 0; index < layout.bells.size(); ++index) {
        const Point pos = layout.bells[index];
        Enemy& bell = game.spawnEnemy("BELL", pos, 1, true);
        bell.invulnerable = true;
        game.encounterState["bells"].push_back({{"id", bell.id}, {"spawn", 0}, {"last_spawn", game.turn - 10}});
        Json view = xy(pos);
        view["broken"] = false;
        view["rung"] = false;
        view["kind"] = summons[index];
        game.publicState["bells"].push_back(std::move(view));
    }
    const auto addCoffin = [&](Point pos, bool additional) {
        game.map[pos.y][pos.x] = 'C';
        Enemy& coffin = game.spawnEnemy("COFFIN", pos, 1, true);
        coffin.invulnerable = true;
        game.encounterState["coffins"].push_back({{"pos", xy(pos)}, {"spawn", 0}, {"due", game.turn + 7},
                                                    {"additional", additional}});
        Json view = xy(pos);
        view["color"] = "black";
        game.publicState["coffins"].push_back(std::move(view));
    };
    for (Point pos : layout.coffins) addCoffin(pos, false);
    if (tests & lowerCoffins) {
        addCoffin({1, 13}, true);
        addCoffin({17, 13}, true);
    }
    auto firstTargetState = game.startingSeed() ^ firstTargetSalt;
    selectBell(game, boss, static_cast<int>(variantIndex(firstTargetState, bellSummons.size())));
}

bool ringEncounterBell(Game& game, Point pos, std::string_view source) {
    if (game.stage != "ringer" || game.phase != 1) return false;
    const int index = bellAt(game, pos);
    if (index < 0) return false;
    if (Enemy* boss = activeEnemy(game, game.encounterState["boss"])) {
        Json& bell = game.publicState["bells"][index];
        Json& link = game.encounterState["bells"][index];
        const bool first = !bell["rung"].get<bool>();
        bell["rung"] = true;
        if (game.turn - link["last_spawn"].get<int>() > 9 && !activeEnemy(game, link["spawn"])) {
            const auto& kind = bell.at("kind").get_ref<const std::string&>();
            const int spawned = spawnAtBell(game, kind, pos);
            if (spawned > 0) {
                link["spawn"] = spawned;
                link["last_spawn"] = game.turn;
            }
        }
        game.event("BELL_RUNG", {{"bell", index + 1}, {"pos", xy(pos)}, {"by", source}, {"first", first}});
        if (first) {
            if (hasRingTest(game, periodicResummon)) bell["resummon_check_on"] = game.turn + resummonInterval;
            spawnFirstBellWave(game, index, pos, source);
            bellChanged(game, *boss, index);
        }
        return true;
    }
    return false;
}

void actRinger(Game& game, Enemy& boss) {
    if (boss.telegraph == stunned) return;
    if (boss.telegraph == "RINGER_CHARGE" || boss.telegraph == "RINGER_CHARGING") {
        chargeBeat(game, boss);
        return;
    }
    Player* player = game.player("lead");
    if (!player || player->hp <= 0) return;
    if (boss.telegraph == "MALLET_RAISED") {
        const int target = boss.state.at("target_bell");
        const Point bell = point(game.publicState["bells"][target]);
        clearTell(boss);
        if (boss.pos == bell + Point{0, -1}) {
            if (ringEncounterBell(game, bell, "bell_warden") && hasRingTest(game, delayedBellWalk)) {
                boss.state["bell_walk_ready"] = game.turn + 5;
            }
        } else {
            selectBell(game, boss, clockwise[target]);
        }
        boss.state["next_move"] = game.turn + 1;
        return;
    }

    Point direction = sight(game, boss.pos, player->pos);
    if (direction == Point{}) direction = sight(game, boss.pos, player->previousPos);
    if (direction != Point{}) {
        boss.intent = direction;
        if (game.phase == 2) {
            boss.telegraph = "RINGER_CHARGE";
            boss.telegraphData = {{"from", xy(boss.pos)}, {"direction", xy(direction)}, {"resolves_on", game.turn + 1}};
        } else {
            chargeBeat(game, boss);
        }
        return;
    }

    if (game.phase == 2) {
        if (distance(boss.pos, player->pos, true) == 1) game.hurtPlayer(*player, 4, "RINGER_MELEE", boss.id);
        else walkToward(game, boss, player->pos, true);
        return;
    }
    if (game.turn < std::max(boss.state.at("next_move").get<int>(), boss.state.value("bell_walk_ready", 0))) return;
    const int target = boss.state.at("target_bell");
    const Point bell = point(game.publicState["bells"][target]);
    const Point perch = bell + Point{0, -1};
    if (boss.pos != perch) walkToward(game, boss, perch, false);
    if (boss.pos == perch) {
        boss.telegraph = "MALLET_RAISED";
        boss.telegraphData = {{"target", xy(bell)}, {"resolves_on", game.turn + 1}};
    }
    boss.state["next_move"] = game.turn + 2;
}

bool hitStunnedRinger(Game& game, Enemy& enemy, std::string_view weapon, std::string_view source) {
    if (game.stage != "ringer" || enemy.kind != "BELL_WARDEN" || enemy.hp <= 0 ||
        enemy.telegraph != stunned || game.turn > enemy.state.at("stunned_through").get<int>()) return false;
    const int hit = std::min(enemy.hp, weapon == "blade" ? 2 : 1);
    enemy.hp -= hit;
    game.publicState["armor_damage"] = enemy.maxHp - enemy.hp;
    game.event("ENEMY_DAMAGED", {{"enemy", enemy.id}, {"amount", hit}, {"source", source},
                                {"x", enemy.pos.x}, {"y", enemy.pos.y}});
    clearTell(enemy);
    enemy.state.erase("stunned_through");
    if (enemy.hp == 0) {
        game.event("ENEMY_DEFEATED", {{"enemy", enemy.id}, {"kind", enemy.kind},
                                     {"x", enemy.pos.x}, {"y", enemy.pos.y}});
        game.encounterState["won"] = true;
        return true;
    }
    enemy.invulnerable = true;
    enemy.nextAction = game.turn + 1;
    game.map[enemy.pos.y][enemy.pos.x] = '.';
    game.publicState.erase("gong");
    game.encounterState["next_gong_pending"] = true;
    if (game.encounterState.at("wake_gate_enabled").get<bool>()) {
        game.encounterState["wake_kills"] = 0;
        game.encounterState["wake_reinforcements"] = absentWakeKinds(game);
        game.encounterState.erase("wake_used_quadrants");
        game.publicState["wake_gate"] = {{"kills", 0}, {"required", wakeKills}};
    }
    game.event("RINGER_WOKE", {{"enemy", enemy.id}, {"reason", "hit"}});
    return true;
}

bool interceptRingerHit(Game& game, Player& player, Enemy& enemy) {
    if (enemy.kind == "BELL") {
        if (distance(player.pos, enemy.pos) == 1) ringEncounterBell(game, enemy.pos, player.id);
        return true;
    }
    if (enemy.kind != "BELL_WARDEN") return false;
    if (hitStunnedRinger(game, enemy, player.weapon, player.id)) return true;
    const Point delta = enemy.pos - player.pos;
    const bool charging = enemy.telegraph == "RINGER_CHARGE" || enemy.telegraph == "RINGER_CHARGING";
    if (!charging && (game.phase == 2 || delta.x == 0 || delta.y == 0)) {
        const Point away = directionToward(player.pos, enemy.pos, true);
        if (game.moveEnemy(enemy, enemy.pos + away, false, true)) {
            game.event("RINGER_KNOCKBACK", {{"pos", xy(enemy.pos)}});
        }
    }
    game.event("BLOCKED_HIT", {{"enemy", enemy.id}, {"source", player.id}});
    return true;
}

void onRingerEnemyDefeated(Game& game, const Enemy& enemy) {
    if (std::ranges::find(bellSummons, enemy.kind) == bellSummons.end()) return;
    auto kills = game.encounterState.find("wake_kills");
    if (kills == game.encounterState.end() || *kills == wakeKills) return;
    *kills = kills->get<int>() + 1;
    game.publicState["wake_gate"]["kills"] = *kills;
    game.event("RINGER_GATE_KILL", {{"enemy", enemy.id}, {"kind", enemy.kind},
                                    {"kills", *kills}, {"required", wakeKills}});
}

void finishRingerBeat(Game& game) {
    if (game.phase != 2) return;
    if (game.encounterState.value("first_gong_pending", false)) {
        if (revealGong(game)) game.encounterState.erase("first_gong_pending");
        return;
    }
    if (Enemy* boss = activeEnemy(game, game.encounterState.at("boss"))) {
        if (boss->telegraph == stunned && game.turn >= boss->state.at("stunned_through").get<int>()) {
            clearTell(*boss);
            boss->state.erase("stunned_through");
            boss->invulnerable = true;
            game.event("RINGER_WOKE", {{"enemy", boss->id}, {"reason", "timeout"}});
        }
    }
    if (game.encounterState.contains("wake_reinforcements")) replenishWakeEnemies(game);
    if (!game.encounterState.value("next_gong_pending", false)) return;
    const int kills = game.encounterState.value("wake_kills", wakeKills);
    if (kills == wakeKills && revealGong(game)) {
        game.encounterState.erase("next_gong_pending");
        game.encounterState.erase("wake_kills");
        game.publicState.erase("wake_gate");
    }
}

void updateBellResummons(Game& game) {
    if (game.phase != 1 || !hasRingTest(game, periodicResummon)) return;
    auto& bells = game.publicState.at("bells");
    for (std::size_t index = 0; index < bells.size(); ++index) {
        Json& bell = bells[index];
        if (!bell.contains("resummon_check_on")) continue;
        Json& link = game.encounterState["bells"][index];
        const auto& kind = bell.at("kind").get_ref<const std::string&>();
        const Point pos = point(bell);
        if (bell.contains("resummon_on") && game.turn >= bell.at("resummon_on").get<int>()) {
            bell.erase("resummon_on");
            const int previous = link.at("resummon_after");
            link.erase("resummon_after");
            Json event = {{"bell", index + 1}, {"kind", kind}, {"pos", xy(pos)}};
            if (link.at("spawn") != previous || activeEnemy(game, previous)) {
                event["reason"] = "already_replaced";
                game.event("BELL_RESUMMON_CANCELED", std::move(event));
            } else if (const int spawned = spawnAtBell(game, kind, pos, true); spawned > 0) {
                link["spawn"] = spawned;
                link["last_spawn"] = game.turn;
                event["enemy"] = spawned;
                event["spawn_pos"] = xy(activeEnemy(game, spawned)->pos);
                game.event("BELL_RESUMMONED", std::move(event));
            } else {
                event["reason"] = "no_space";
                game.event("BELL_RESUMMON_CANCELED", std::move(event));
            }
        }
        if (game.turn < bell.at("resummon_check_on").get<int>()) continue;
        bell["resummon_check_on"] = game.turn + resummonInterval;
        if (activeEnemy(game, link.at("spawn"))) continue;
        link["resummon_after"] = link.at("spawn");
        bell["resummon_on"] = game.turn + 1;
        game.event("BELL_RESUMMON_WARNING", {{"bell", index + 1}, {"kind", kind}, {"pos", xy(pos)},
                                             {"resolves_on", game.turn + 1}});
    }
}

void updateCoffins(Game& game) {
    for (Json& coffin : game.encounterState["coffins"]) {
        if (game.turn < coffin["due"].get<int>()) continue;
        coffin["due"] = game.turn + 8;
        if (activeEnemy(game, coffin["spawn"])) continue;
        std::vector<Point> open;
        for (Point delta : cardinal) {
            const Point pos = point(coffin["pos"]) + delta;
            if (vacant(game, pos)) open.push_back(pos);
        }
        if (!open.empty()) {
            const bool additional = coffin.at("additional");
            const Point home = point(coffin.at("pos"));
            auto state = game.startingSeed() ^ coffinSalt ^ (static_cast<std::uint64_t>(home.x) << 32) ^
                         static_cast<std::uint64_t>(game.turn);
            const auto draw = [&](std::size_t count) {
                return additional ? variantIndex(state, count) : static_cast<std::size_t>(game.random(static_cast<int>(count)));
            };
            const auto kind = coffinSummons[draw(coffinSummons.size())];
            const Point pos = open[draw(open.size())];
            coffin["spawn"] = game.spawnEnemy(std::string(kind), pos).id;
        }
    }
}

} // namespace duet
