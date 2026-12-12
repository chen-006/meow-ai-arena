#include "combat.hpp"
#include "landing_fire.hpp"
#include "maps.hpp"
#include "ringer.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>
#include <optional>
#include <span>
#include <string_view>

namespace duet {
namespace {

constexpr std::array<Point, 4> cardinal = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};
constexpr std::array<Point, 8> surrounding = {{{1, 0}, {-1, 0}, {0, 1}, {0, -1},
                                               {1, 1}, {-1, 1}, {1, -1}, {-1, -1}}};
constexpr int ordinarySummonCap = 15;
constexpr int miniBossSummonCap = 4;
constexpr int stageFuse = 3;
constexpr int fieldPeriod = 16;
constexpr int reverseFieldOffset = 4;
constexpr int fireFieldOffset = 12;
constexpr int fieldWindup = 2;
constexpr int preludeCrossFireDuration = 6;
constexpr int fieldFireDuration = 8;
constexpr int landingFireDuration = 8;
constexpr std::array<Point, 13> landingFireOffsets = {{{0, -2}, {-1, -1}, {0, -1}, {1, -1},
    {-2, 0}, {-1, 0}, {0, 0}, {1, 0}, {2, 0}, {-1, 1}, {0, 1}, {1, 1}, {0, 2}}};
constexpr std::array<Point, 4> landingFireTips = {{{2, 0}, {-2, 0}, {0, 2}, {0, -2}}};
constexpr std::array<std::string_view, 3> weakSummons = {"GREEN_DRAGON", "LIGHT_MINOTAUR", "GIANT_BAT"};
constexpr std::array<std::string_view, 4> strongSummons = {"RED_DRAGON", "HEAVY_MINOTAUR", "OGRE", "RIFT_SPECTER"};
constexpr std::array<std::string_view, 6> firstWave = {
    "WHITE_SKELETON", "WHITE_ARMORED_SKELETON", "WHITE_SKELETON_MAGE", "WHITE_SKELETON_KNIGHT", "BAT", "MONKEY"
};
constexpr std::array<std::string_view, 6> secondWave = {
    "YELLOW_SKELETON", "YELLOW_ARMORED_SKELETON", "YELLOW_SKELETON_MAGE", "YELLOW_SKELETON_KNIGHT", "RED_BAT", "WHITE_MONKEY"
};
constexpr std::array<std::string_view, 7> thirdWave = {
    "BLACK_SKELETON", "BLACK_ARMORED_SKELETON", "BLACK_SKELETON_MAGE", "BLACK_SKELETON_KNIGHT", "RED_BAT", "WHITE_MONKEY", "HELLHOUND"
};
constexpr std::array<std::span<const std::string_view>, 3> wavePools = {firstWave, secondWave, thirdWave};
constexpr std::array<std::string_view, 6> spells = {"SUMMON", "PURPLE_BLAST", "ICE", "REVERSE", "CROSS_FIRE", "DISSONANCE"};
constexpr int summonSpell = 0;
constexpr int dissonanceSpell = 5;
constexpr std::array<int, 3> nearFinaleSpells = {summonSpell, 1, 2};
constexpr std::array<int, 2> farFinaleSpells = {summonSpell, dissonanceSpell};
constexpr std::array<int, 6> windups = {2, 3, 2, 2, 1, 2};

Json xy(Point pos) {
    return {{"x", pos.x}, {"y", pos.y}};
}

Point point(const Json& value) {
    return {value.at("x").get<int>(), value.at("y").get<int>()};
}

Enemy* activeEnemy(Game& game, int id) {
    for (Enemy& enemy : game.enemies) {
        if (enemy.id == id && enemy.hp > 0) {
            return &enemy;
        }
    }
    return nullptr;
}

bool living(const Player* player) {
    return player != nullptr && player->hp > 0;
}

bool vacant(const Game& game, Point pos) {
    return game.canEnter(pos) && game.playerAt(pos) == nullptr && game.enemyAt(pos) == nullptr;
}

int spawnNear(Game& game, std::string_view kind, Point center, int minimumRadius = 1) {
    const int southLimit = game.encounterState.value("entry_sealed", false)
        ? game.encounterState.at("door_row").get<int>() : static_cast<int>(game.map.size());
    for (int radius = minimumRadius; radius <= 5; ++radius) {
        std::vector<Point> candidates;
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                const Point pos = center + Point{dx, dy};
                if (pos.y < southLimit && std::abs(dx) + std::abs(dy) == radius && vacant(game, pos)) {
                    candidates.push_back(pos);
                }
            }
        }
        if (!candidates.empty()) {
            const Point pos = candidates[game.random(static_cast<int>(candidates.size()))];
            return game.spawnEnemy(std::string(kind), pos).id;
        }
    }
    return 0;
}

void clearTell(Enemy& enemy) {
    enemy.telegraph.clear();
    enemy.telegraphData = Json::object();
}

void tell(Enemy& enemy, std::string_view name, int beat, Json details = Json::object()) {
    enemy.telegraph = name;
    enemy.telegraphData = std::move(details);
    enemy.telegraphData["resolves_on"] = beat;
}

int squaredDistance(Point first, Point second) {
    const Point delta = first - second;
    return delta.x * delta.x + delta.y * delta.y;
}

void moveFinaleBoss(Game& game, Enemy& boss) {
    Player* target = nullptr;
    for (Player& player : game.players) {
        if (living(&player) && (!target || squaredDistance(boss.pos, player.pos) < squaredDistance(boss.pos, target->pos))) {
            target = &player;
        }
    }
    if (!target) return;
    if (distance(boss.pos, target->pos, true) == 1) {
        game.hurtPlayer(*target, 3, "CONDUCTOR_MELEE", boss.id);
        return;
    }
    const int separation = squaredDistance(boss.pos, target->pos);
    const bool retreat = separation <= 16;
    Point next = boss.pos;
    int best = separation;
    for (Point delta : surrounding) {
        const Point candidate = boss.pos + delta;
        const int score = squaredDistance(candidate, target->pos);
        if ((retreat ? score > best : score < best) && vacant(game, candidate)) {
            next = candidate;
            best = score;
        }
    }
    if (next != boss.pos) game.moveEnemy(boss, next);
}

Player enterAs(std::string id, Point pos) {
    Player player;
    player.id = std::move(id);
    player.pos = pos;
    return player;
}

Json buttonPair(const std::array<Point, 2>& tiles) {
    return {{"tiles", Json::array({xy(tiles[0]), xy(tiles[1])})}, {"done", false}};
}

void setupDuet(Game& game) {
    const DuetLayout layout = makeDuetLayout(game);
    game.map = layout.map;
    game.players = {enterAs("lead", layout.lead), enterAs("partner", layout.partner)};
    Enemy& boss = game.spawnEnemy("CONDUCTOR", layout.boss, 6, true);
    boss.invulnerable = true;
    game.encounterState = {{"boss", boss.id}, {"lute", xy(layout.lute)}, {"entered", 0}, {"completed", 0},
                           {"buttons", Json::array()}, {"stage", Json::array()}, {"doors", Json::array()},
                           {"door_row", layout.doors.front().y}, {"entry_sealed", false},
                           {"weak_pending", false}, {"lute_taken", false}, {"won", false}};
    game.publicState = {{"entrance", buttonPair(layout.entrance)}, {"buttons", Json::array()}, {"doors", Json::array()},
                        {"completed", 0}, {"total", layout.buttons.size()}};
    game.publicState["lute"] = xy(layout.lute);
    game.publicState["lute"]["on_stage"] = true;
    for (Point door : layout.doors) {
        game.encounterState["doors"].push_back(xy(door));
        game.publicState["doors"].push_back(xy(door));
    }
    for (const auto& tiles : layout.buttons) {
        game.encounterState["buttons"].push_back(buttonPair(tiles));
    }
    for (const auto& section : layout.stage) {
        Json tiles = Json::array();
        for (Point pos : section.tiles) tiles.push_back(xy(pos));
        game.encounterState["stage"].push_back({{"center", xy(section.center)}, {"tiles", std::move(tiles)}});
    }
    const std::array<std::pair<std::string_view, Point>, 9> perched = {{
        {"BLACK_SKELETON", {6, 2}}, {"BLACK_SKELETON", {12, 2}}, {"YELLOW_SKELETON", {6, 3}},
        {"YELLOW_SKELETON", {12, 3}}, {"HELLHOUND", {8, 5}}, {"HELLHOUND", {9, 5}}, {"HELLHOUND", {10, 5}},
        {"YELLOW_ARMORED_SKELETON", {8, 4}}, {"YELLOW_ARMORED_SKELETON", {10, 4}}
    }};
    for (const auto& [kind, pos] : perched) {
        Enemy& guard = game.spawnEnemy(std::string(kind), pos, 0, true);
        guard.invulnerable = true;
    }
}

struct DoorRelocation {
    Enemy* enemy;
    Point destination;
};

std::optional<Point> doorRelocationCell(const Game& game, Point from, std::span<const DoorRelocation> planned) {
    std::optional<Point> best;
    std::pair bestRank{true, std::numeric_limits<int>::max()};
    for (int y = 0; y < static_cast<int>(game.map.size()); ++y) {
        if (y == from.y) continue;
        for (int x = 0; x < static_cast<int>(game.map[y].size()); ++x) {
            const Point pos{x, y};
            const std::pair rank{y > from.y, distance(pos, from)};
            if (rank >= bestRank || !vacant(game, pos)) continue;
            if (std::ranges::any_of(planned, [pos](const DoorRelocation& move) { return move.destination == pos; })) continue;
            best = pos;
            bestRank = rank;
        }
    }
    return best;
}

void sealDuetEntrance(Game& game) {
    if (game.encounterState.at("entry_sealed").get<bool>() || !game.publicState.at("entrance").at("done").get<bool>()) return;
    const Player* lead = game.player("lead");
    const Player* partner = game.player("partner");
    const int row = game.encounterState.at("door_row").get<int>();
    if (!living(lead) || !living(partner) || lead->pos.y >= row || partner->pos.y >= row) return;

    const Json& doors = game.encounterState.at("doors");
    std::vector<DoorRelocation> planned;
    for (Enemy& enemy : game.enemies) {
        if (enemy.hp <= 0 || enemy.pos.y != row) continue;
        if (std::ranges::none_of(doors, [&](const Json& door) { return point(door) == enemy.pos; })) continue;
        const auto destination = doorRelocationCell(game, enemy.pos, planned);
        if (!destination) return;
        planned.push_back({&enemy, *destination});
    }
    for (const DoorRelocation& relocation : planned) {
        relocation.enemy->pos = relocation.enemy->previousPos = relocation.destination;
    }
    for (const Json& door : doors) {
        const Point pos = point(door);
        game.map[pos.y][pos.x] = 'D';
    }
    game.encounterState["entry_sealed"] = true;
    game.publicState["doors"] = doors;
    game.event("ENTRY_SEALED", {{"doors", doors}});
    game.relocateWeaponPastClosedDoor(row);
}

bool pressing(const Json& pair, Point first, Point second) {
    const Point a = point(pair["tiles"][0]);
    const Point b = point(pair["tiles"][1]);
    return (a == first && b == second) || (a == second && b == first);
}

void revealNextPair(Game& game) {
    const int completed = game.encounterState["completed"].get<int>();
    const auto& buttons = game.encounterState["buttons"];
    game.publicState["completed"] = completed;
    game.publicState["buttons"] = Json::array();
    if (completed < static_cast<int>(buttons.size())) {
        game.publicState["buttons"].push_back(buttons[completed]);
    }
}

bool canLightLandingFire(const Game& game, Point pos, int doorRow) {
    return pos.y < doorRow && game.canEnter(pos) && !game.playerAt(pos);
}

bool vacantLandingTip(const Game& game, Point pos, int doorRow) {
    return pos.y < doorRow && vacant(game, pos);
}

void preferLuteLanding(const Game& game, std::vector<Point>& candidates, int doorRow) {
    std::vector<Point> preferred;
    std::pair best{-1, -1};
    for (Point center : candidates) {
        const int tips = static_cast<int>(std::ranges::count_if(landingFireTips, [&](Point offset) {
            return vacantLandingTip(game, center + offset, doorRow);
        }));
        const int fireCells = static_cast<int>(std::ranges::count_if(landingFireOffsets, [&](Point offset) {
            return canLightLandingFire(game, center + offset, doorRow);
        }));
        const std::pair rank{tips, fireCells};
        if (rank < best) continue;
        if (rank > best) {
            preferred.clear();
            best = rank;
        }
        preferred.push_back(center);
    }
    candidates = std::move(preferred);
}

enum class TeleportCause { Landing, LuteHit, PurpleBlast };

bool teleport(Game& game, Enemy& boss, TeleportCause cause) {
    std::vector<Point> candidates;
    std::vector<Point> nearby;
    const Point lute = point(game.encounterState["lute"]);
    const int doorRow = game.encounterState.at("door_row").get<int>();
    for (int y = 1; y < doorRow; ++y) {
        for (int x = 1; x + 1 < static_cast<int>(game.map[y].size()); ++x) {
            const Point candidate{x, y};
            if (candidate == lute || !vacant(game, candidate)) {
                continue;
            }
            const bool tooClose = std::ranges::any_of(game.players, [candidate](const Player& player) {
                return player.hp > 0 && distance(candidate, player.pos, true) < 3;
            });
            if (!tooClose && distance(candidate, boss.pos) >= 4) candidates.push_back(candidate);
            else nearby.push_back(candidate);
        }
    }
    if (candidates.empty()) candidates = std::move(nearby);
    if (candidates.empty()) return false;
    if (cause == TeleportCause::LuteHit) preferLuteLanding(game, candidates, doorRow);

    const Point from = boss.pos;
    boss.pos = candidates[game.random(static_cast<int>(candidates.size()))];
    game.event("CONDUCTOR_TELEPORT", {{"from", xy(from)}, {"to", xy(boss.pos)}});
    if (cause != TeleportCause::Landing) {
        for (Point offset : landingFireOffsets) {
            const Point pos = boss.pos + offset;
            if (canLightLandingFire(game, pos, doorRow)) {
                game.addEffect({landingFireKind, pos, game.turn + landingFireDuration - 1, 1});
            }
        }
    }
    return true;
}

bool isMiniBoss(std::string_view kind) {
    return std::ranges::find(weakSummons, kind) != weakSummons.end() ||
           std::ranges::find(strongSummons, kind) != strongSummons.end();
}

bool hasLivingKind(const Game& game, std::string_view kind) {
    return std::ranges::any_of(game.enemies, [kind](const Enemy& enemy) {
        return enemy.hp > 0 && enemy.kind == kind;
    });
}

int ordinaryMonsterCount(const Game& game) {
    return static_cast<int>(std::ranges::count_if(game.enemies, [](const Enemy& enemy) {
        return enemy.hp > 0 && enemy.kind != "CONDUCTOR" && !isMiniBoss(enemy.kind);
    }));
}

std::string_view thirdWaveKind(Game& game, int summoned) {
    const auto rolledKind = thirdWave[game.random(static_cast<int>(thirdWave.size()))];
    // Keep the first draw in the stream for placement and the remaining wave.
    return summoned == 0 ? "HELLHOUND" : rolledKind;
}

void spawnThirdWave(Game& game, Point center, int count, bool capped) {
    for (int summoned = 0; summoned < count; ++summoned) {
        if (capped && ordinaryMonsterCount(game) >= ordinarySummonCap) return;
        const auto kind = thirdWaveKind(game, summoned);
        if (spawnNear(game, kind, center, 2) == 0) return;
    }
}

struct RetaliationCell {
    Point pos;
    std::pair<int, int> priority;
};

std::vector<RetaliationCell> retaliationFallbackCells(const Game& game, std::span<const Point> reservedTips, int doorRow) {
    std::vector<RetaliationCell> candidates;
    const Point lead = game.player("lead")->pos;
    for (int y = 1; y < doorRow; ++y) {
        for (int x = 1; x + 1 < static_cast<int>(game.map[y].size()); ++x) {
            const Point pos{x, y};
            if (!vacant(game, pos) || std::ranges::find(reservedTips, pos) != reservedTips.end()) continue;
            const bool onFire = std::ranges::any_of(game.effects, [&](const TileEffect& effect) {
                return effect.pos == pos && effect.expiresAfter >= game.turn && effect.damage > 0 &&
                       (effect.kind == "FIRE" || effect.kind == landingFireKind);
            });
            const bool adjacent = std::ranges::any_of(game.players, [pos](const Player& player) {
                return player.hp > 0 && distance(pos, player.pos, true) <= 1;
            });
            const int fromLead = distance(pos, lead);
            const int distancePenalty = std::max({0, 5 - fromLead, fromLead - 6});
            candidates.push_back({pos, {2 * onFire + adjacent, distancePenalty}});
        }
    }
    std::ranges::stable_sort(candidates, {}, &RetaliationCell::priority);
    return candidates;
}

void spawnRetaliation(Game& game, Point center, int count, bool teleported) {
    const int doorRow = game.encounterState.at("door_row").get<int>();
    std::vector<Point> tips;
    if (teleported) {
        for (Point offset : landingFireTips) {
            const Point tip = center + offset;
            if (vacantLandingTip(game, tip, doorRow)) tips.push_back(tip);
        }
    }
    auto fallback = retaliationFallbackCells(game, tips, doorRow);
    for (int summoned = 0; summoned < count; ++summoned) {
        const auto kind = thirdWaveKind(game, summoned);
        if (!tips.empty()) {
            const auto chosen = tips.begin() + game.random(static_cast<int>(tips.size()));
            game.spawnEnemy(std::string(kind), *chosen);
            tips.erase(chosen);
            continue;
        }
        if (fallback.empty()) return;
        const auto best = std::ranges::find_if(fallback, [&](const RetaliationCell& cell) {
            return cell.priority != fallback.front().priority;
        });
        const auto chosen = fallback.begin() + game.random(static_cast<int>(best - fallback.begin()));
        game.spawnEnemy(std::string(kind), chosen->pos);
        fallback.erase(chosen);
    }
}

int miniBossCount(const Game& game) {
    return static_cast<int>(std::ranges::count_if(game.enemies, [](const Enemy& enemy) {
        return enemy.hp > 0 && isMiniBoss(enemy.kind);
    }));
}

void summonStrong(Game& game, const Enemy& boss) {
    if (miniBossCount(game) >= miniBossSummonCap) return;

    std::array<std::string_view, strongSummons.size()> eligible{};
    int count = 0;
    for (std::string_view kind : strongSummons) {
        if (!hasLivingKind(game, kind)) eligible[count++] = kind;
    }
    spawnNear(game, eligible[game.random(count)], boss.pos, 2);
}

void beginDuetFinale(Game& game, Enemy& boss) {
    game.phase = 2;
    game.encounterState["finale_started_on"] = game.turn;
    game.publicState["lute"] = game.encounterState["lute"];
    clearTell(boss);
    boss.state = {{"next_spell", game.turn + 7}, {"last_spell", -1},
                  {"next_move", game.turn + 2}};
    boss.nextAction = game.turn + 1;
    teleport(game, boss, TeleportCause::Landing);
    const int eligible = static_cast<int>(strongSummons.size()) - (hasLivingKind(game, "RIFT_SPECTER") ? 1 : 0);
    spawnNear(game, strongSummons[game.random(eligible)], boss.pos, 2);
    spawnThirdWave(game, boss.pos, 4, false);
    game.event("DUET_FINALE", {{"lute", game.publicState["lute"]}});
}

void armStageBomb(Game& game, int completed) {
    const auto& section = game.encounterState["stage"][completed - 1];
    game.publicState["buttons"] = Json::array();
    game.publicState["completed"] = completed;
    game.publicState["stage_bomb"] = {{"pos", section.at("center")}, {"section", completed},
                                      {"resolves_on", game.turn + stageFuse}};
    game.event("STAGE_BOMB_ARMED", game.publicState["stage_bomb"]);
}

bool finalStageBombDue(const Game& game) {
    const auto bomb = game.publicState.find("stage_bomb");
    return bomb != game.publicState.end() && bomb->at("section") == game.publicState.at("total") &&
           game.turn >= bomb->at("resolves_on").get<int>();
}

void collapseStage(Game& game) {
    if (!game.publicState.contains("stage_bomb")) return;
    const Json bomb = game.publicState.at("stage_bomb");
    if (game.turn < bomb.at("resolves_on").get<int>()) return;
    const int index = bomb.at("section").get<int>() - 1;
    const auto& section = game.encounterState["stage"][index];
    const Point center = point(bomb.at("pos"));
    for (Player& player : game.players) {
        if (living(&player) && distance(center, player.pos, true) <= 1 && !monkeyCoversHazard(game, player)) {
            game.hurtPlayer(player, 4, "STAGE_BOMB");
        }
    }
    for (Enemy& enemy : game.enemies) {
        if (!enemy.encounterManaged && distance(center, enemy.pos, true) <= 1) {
            game.hurtEnemy(enemy, 4, "STAGE_BOMB");
        }
    }
    for (const Json& tile : section["tiles"]) {
        const Point pos = point(tile);
        game.map[pos.y][pos.x] = '.';
        if (Enemy* guard = game.enemyAt(pos); guard && guard->kind != "CONDUCTOR" && guard->encounterManaged) {
            guard->encounterManaged = false;
            guard->invulnerable = false;
            guard->nextAction = game.turn + 1;
        }
    }
    game.publicState.erase("stage_bomb");
    game.event("STAGE_SECTION_COLLAPSED", {{"section", index + 1}, {"pos", xy(center)}});
    if (index + 1 == game.publicState["total"].get<int>()) {
        if (Enemy* boss = activeEnemy(game, game.encounterState["boss"])) beginDuetFinale(game, *boss);
    } else {
        revealNextPair(game);
    }
}

void phaseOneWave(Game& game) {
    if (game.encounterState["weak_pending"].get<bool>()) {
        if (spawnNear(game, weakSummons[game.random(static_cast<int>(weakSummons.size()))], {9, 6}) > 0) {
            game.encounterState["weak_pending"] = false;
        }
        return;
    }
    if (ordinaryMonsterCount(game) >= ordinarySummonCap) return;
    const int completed = game.encounterState["completed"].get<int>();
    const auto pool = wavePools[std::min(completed, 2)];
    spawnNear(game, pool[game.random(static_cast<int>(pool.size()))], {9, 6}, 1);
}

void lightPreludeCrossFire(Game& game, Point center) {
    const int expiresAfter = game.turn + preludeCrossFireDuration - 1;
    const auto place = [&](Point pos) {
        if (game.canEnter(pos)) {
            game.addEffect({"FIRE", pos, expiresAfter, 1});
        }
    };
    place(center);
    for (Point delta : cardinal) place(center + delta);
}

void reversePartner(Game& game) {
    if (Player* partner = game.player("partner"); living(partner)) {
        game.invert(*partner, 6);
        game.event("REVERSE", {{"player", "partner"}, {"beats", 6}});
    }
}

void warnFinaleFire(Game& game) {
    Json centers = Json::array();
    std::vector<Point> lockedCells;
    const auto lockCell = [&](Point pos) {
        if (game.canEnter(pos) && std::ranges::find(lockedCells, pos) == lockedCells.end()) {
            lockedCells.push_back(pos);
        }
    };
    for (const Player& player : game.players) {
        if (!living(&player)) continue;
        centers.push_back(xy(player.pos));
        lockCell(player.pos);
        for (Point delta : cardinal) lockCell(player.pos + delta);
    }
    Json cells = Json::array();
    for (Point pos : lockedCells) cells.push_back(xy(pos));
    game.publicState["field_warning"] = {{"kind", "CROSS_FIRE"}, {"resolves_on", game.turn + fieldWindup},
                                         {"centers", std::move(centers)}, {"cells", std::move(cells)}};
}

void updateFinaleField(Game& game) {
    const int landing = game.encounterState.value("finale_started_on", 0);
    if (landing == 0) return;

    const auto warning = game.publicState.find("field_warning");
    if (warning != game.publicState.end() && game.turn == warning->at("resolves_on").get<int>()) {
        if (warning->at("kind") == "REVERSE") {
            reversePartner(game);
        } else {
            for (const Json& cell : warning->at("cells")) {
                game.addEffect({"FIRE", point(cell), game.turn + fieldFireDuration - 1, 1});
            }
        }
        game.event("FIELD_RESOLVED", *warning);
        game.publicState.erase(warning);
    }

    const int fieldBeat = (game.turn - landing) % fieldPeriod;
    if (fieldBeat == reverseFieldOffset) {
        game.publicState["field_warning"] = {{"kind", "REVERSE"}, {"resolves_on", game.turn + fieldWindup}};
    } else if (fieldBeat == fireFieldOffset) {
        warnFinaleFire(game);
    }
}

bool resolveDissonance(Game& game, Enemy& boss) {
    Json& details = boss.telegraphData;
    Player* partner = game.player("partner");
    if (details.at("stage") == "PARTNER") {
        if (living(partner) && distance(partner->pos, point(details.at("partner_center")), true) > 1) {
            game.hurtPlayer(*partner, 4, "DISSONANCE", boss.id);
        }
        return false;
    }

    Player* lead = game.player("lead");
    if (living(lead) && distance(lead->pos, point(details.at("lead_center")), true) <= 1) {
        game.hurtPlayer(*lead, 4, "DISSONANCE", boss.id);
    }
    if (!living(lead) || !living(partner)) return false;

    const Point from = partner->pos;
    const bool immune = std::ranges::find(partner->items, "heavyplate") != partner->items.end();
    if (!immune && partner->grabbedBy == 0) {
        const Json& direction = details.at("wind_dir");
        const Point wind{direction.at("dx"), direction.at("dy")};
        for (int step = 0; step < 2; ++step) {
            const Point destination = partner->pos + wind;
            if (!game.movePlayer(*partner, destination)) break;
        }
    }

    details["wind"] = {{"from", xy(from)}, {"to", xy(partner->pos)}, {"heavyplate_immune", immune}};
    Json event = details.at("wind");
    event["enemy"] = boss.id;
    event["player"] = partner->id;
    game.event("DISSONANCE_WIND", std::move(event));
    details["stage"] = "PARTNER";
    details["resolves_on"] = details.at("partner_resolves_on");
    return true;
}

void resolveSpell(Game& game, Enemy& boss) {
    if (boss.telegraph == "SUMMON") {
        summonStrong(game, boss);
        spawnThirdWave(game, boss.pos, 2 + game.random(2), true);
    } else if (boss.telegraph == "PURPLE_BLAST") {
        const Point origin = point(boss.telegraphData["from"]);
        for (Player& player : game.players) {
            if (living(&player) && distance(player.pos, origin, true) <= 2 && !monkeyCoversHazard(game, player)) {
                game.hurtPlayer(player, 6, "PURPLE_BLAST", boss.id);
            }
        }
        for (Enemy& enemy : game.enemies) {
            if (enemy.id != boss.id && enemy.hp > 0 && distance(enemy.pos, origin, true) <= 2) {
                game.hurtEnemy(enemy, 6, "PURPLE_BLAST");
            }
        }
        teleport(game, boss, TeleportCause::PurpleBlast);
    } else if (boss.telegraph == "ICE") {
        const Point origin = point(boss.telegraphData["from"]);
        const auto insideFan = [origin](Point pos) {
            const Point delta = pos - origin;
            const int x = std::abs(delta.x);
            const int y = std::abs(delta.y);
            const int depth = std::max(x, y);
            const int width = std::min(x, y);
            return depth > 0 && depth <= 5 && width <= depth / 2;
        };
        for (Player& player : game.players) {
            if (living(&player) && insideFan(player.pos)) {
                game.freeze(player, 4);
                game.event("ICE_HIT", {{"player", player.id}, {"beats", 4}});
            }
        }
        for (Enemy& enemy : game.enemies) {
            if (enemy.hp > 0 && enemy.id != boss.id && insideFan(enemy.pos)) game.freeze(enemy, 4);
        }
    } else if (boss.telegraph == "DISSONANCE") {
        if (resolveDissonance(game, boss)) return;
    } else if (boss.telegraph == "REVERSE") {
        reversePartner(game);
    } else if (boss.telegraph == "CROSS_FIRE") {
        Player* selected = game.player(boss.telegraphData["player"].get<std::string>());
        if (living(selected)) {
            tell(boss, "CROSS_FIRE_LOCKED", game.turn + 2, {{"target", xy(selected->pos)}, {"player", selected->id}});
            return;
        }
    } else if (boss.telegraph == "CROSS_FIRE_LOCKED") {
        lightPreludeCrossFire(game, point(boss.telegraphData["target"]));
    }
    clearTell(boss);
    boss.state["next_spell"] = game.turn + 7;
}

void startSpell(Game& game, Enemy& boss, int index) {
    Json details = {{"from", xy(boss.pos)}};
    int resolvesOn = game.turn + windups[index];
    if (spells[index] == "CROSS_FIRE") {
        const Player& chosen = game.players[game.random(static_cast<int>(game.players.size()))];
        details["player"] = chosen.id;
    } else if (spells[index] == "ICE") {
        details["range"] = 5;
        const int landing = game.encounterState.value("finale_started_on", 0);
        if (landing > 0 && (resolvesOn - landing) % fieldPeriod == fireFieldOffset + fieldWindup) {
            ++resolvesOn;
            details["delayed_by_fire"] = true;
        }
    } else if (spells[index] == "PURPLE_BLAST") {
        details["radius"] = 2;
    } else if (index == dissonanceSpell) {
        const Point leadCenter = game.player("lead")->pos;
        const Point partnerCenter = game.player("partner")->pos;
        const Point wind = directionToward(boss.pos, partnerCenter);
        details["lead_center"] = xy(leadCenter);
        details["partner_center"] = xy(partnerCenter);
        details["wind_dir"] = {{"dx", wind.x}, {"dy", wind.y}};
        details["lead_resolves_on"] = resolvesOn;
        details["partner_resolves_on"] = resolvesOn + 1;
        details["stage"] = "LEAD_AND_WIND";
    }
    tell(boss, spells[index], resolvesOn, std::move(details));
}

void duetPrelude(Game& game, Enemy& boss) {
    const int entered = game.encounterState["entered"].get<int>();
    if (entered == 0 || entered == game.turn) {
        return;
    }
    if (!boss.telegraph.empty() && game.turn >= boss.telegraphData["resolves_on"].get<int>()) {
        resolveSpell(game, boss);
    }
    const int elapsed = game.turn - entered;
    if (elapsed % 8 == 0 && !finalStageBombDue(game)) {
        phaseOneWave(game);
    }
    if (elapsed % 16 == 4) {
        startSpell(game, boss, 3);
    }
    if (elapsed % 16 == 12) {
        startSpell(game, boss, 4);
    }
}

std::optional<int> selectFinaleSpell(Game& game, const Enemy& boss) {
    const int previous = boss.state["last_spell"].get<int>();
    const bool summonSlotsOpen = ordinaryMonsterCount(game) < ordinarySummonCap || miniBossCount(game) < miniBossSummonCap;
    const Player* lead = game.player("lead");
    const Player* partner = game.player("partner");
    const bool distant = living(lead) && living(partner) &&
        distance(lead->pos, boss.pos, true) > 2 && distance(partner->pos, boss.pos, true) > 2;
    const auto candidates = distant ? std::span<const int>{farFinaleSpells} : std::span<const int>{nearFinaleSpells};
    std::array<int, nearFinaleSpells.size()> eligible{};
    int count = 0;
    for (int index : candidates) {
        if (index != previous && (index != summonSpell || summonSlotsOpen)) eligible[count++] = index;
    }
    if (count == 0) return std::nullopt;
    return eligible[game.random(count)];
}

void duetFinale(Game& game, Enemy& boss) {
    if (!boss.telegraph.empty()) {
        if (game.turn >= boss.telegraphData["resolves_on"].get<int>()) {
            resolveSpell(game, boss);
        }
        return;
    }
    if (game.turn >= boss.state["next_spell"].get<int>()) {
        if (const auto index = selectFinaleSpell(game, boss)) {
            boss.state["last_spell"] = *index;
            startSpell(game, boss, *index);
            return;
        }
    }
    if (game.turn >= boss.state["next_move"].get<int>()) {
        boss.state["next_move"] = game.turn + 2;
        moveFinaleBoss(game, boss);
    }
}

} // namespace

void setupEncounter(Game& game, std::string_view stage) {
    if (stage == "ringer") {
        setupRinger(game);
    } else if (stage == "duet") {
        setupDuet(game);
    }
}

void checkLutePickup(Game& game) {
    if (game.stage != "duet" || game.phase != 2 || game.encounterState.at("lute_taken").get<bool>()) return;
    Player* lead = game.player("lead");
    if (!living(lead) || lead->pos != point(game.encounterState.at("lute")) || !game.equipGoldenLute(*lead)) return;

    game.encounterState["lute_taken"] = true;
    game.publicState["lute"] = {{"held_by", "lead"}};
    if (Enemy* boss = activeEnemy(game, game.encounterState.at("boss").get<int>())) boss->invulnerable = false;
    game.event("LUTE_PICKED_UP", {{"player", "lead"}});
}

void afterPlayers(Game& game) {
    if (game.stage != "duet") {
        return;
    }
    sealDuetEntrance(game);
    Player* lead = game.player("lead");
    Player* partner = game.player("partner");
    if (game.phase == 2) {
        if (!game.encounterState.at("lute_taken").get<bool>() && living(partner) && partner->pos != partner->previousPos &&
            partner->pos == point(game.encounterState.at("lute")) && game.movePlayer(*partner, partner->previousPos)) {
            game.event("LUTE_REPELLED", {{"player", "partner"}, {"pos", xy(partner->pos)}});
        }
        checkLutePickup(game);
        return;
    }
    if (!living(lead) || !living(partner)) {
        return;
    }
    Json& entrance = game.publicState["entrance"];
    if (!entrance["done"].get<bool>()) {
        if (pressing(entrance, lead->pos, partner->pos)) {
            entrance["done"] = true;
            game.encounterState["entered"] = game.turn;
            for (const auto& door : game.encounterState["doors"]) {
                const Point pos = point(door);
                game.map[pos.y][pos.x] = '.';
            }
            game.publicState["doors"] = Json::array();
            revealNextPair(game);
            game.event("ENTRY_ACTIVATED");
        }
        return;
    }
    const auto& visible = game.publicState["buttons"];
    if (visible.empty() || !pressing(visible.front(), lead->pos, partner->pos)) {
        return;
    }
    const int completed = game.encounterState["completed"].get<int>() + 1;
    game.encounterState["completed"] = completed;
    game.event("BUTTON_PAIR_ACTIVATED", {{"pair", completed}, {"completed", completed}});
    armStageBomb(game, completed);
    if (completed == 2) {
        game.encounterState["weak_pending"] = true;
    }
}

void afterForcedPlayerMove(Game& game) {
    if (game.stage == "duet") sealDuetEntrance(game);
}

bool actEncounterEnemy(Game& game, Enemy& enemy) {
    if (enemy.encounterManaged && game.turn < enemy.nextAction) {
        return true;
    }
    if (enemy.kind == "BELL_WARDEN") {
        actRinger(game, enemy);
    } else if (enemy.kind == "CONDUCTOR") {
        if (game.phase == 1) {
            duetPrelude(game, enemy);
        } else {
            duetFinale(game, enemy);
        }
    }
    return enemy.encounterManaged;
}

bool interceptEnemyHit(Game& game, Player& player, Enemy& enemy, int) {
    if (game.stage == "ringer") return interceptRingerHit(game, player, enemy);
    if (enemy.kind != "CONDUCTOR") {
        return false;
    }
    if (game.phase == 2) {
        const Point away = directionToward(player.pos, enemy.pos, true);
        if (away != Point{}) game.moveEnemy(enemy, enemy.pos + away, false, true);
    }
    game.event("BOSS_SHIELDED", {{"enemy", enemy.id}, {"player", player.id}});
    return true;
}

void onEnemyHurt(Game& game, Enemy& enemy, std::string_view attacker) {
    if (enemy.kind != "CONDUCTOR" || attacker != "golden_lute" || game.phase != 2) {
        return;
    }
    clearTell(enemy);
    if (enemy.hp <= 0) {
        game.encounterState["won"] = true;
        game.publicState.erase("field_warning");
        return;
    }
    enemy.state["next_spell"] = game.turn + 7;
    enemy.state["next_move"] = game.turn + 2;
    enemy.nextAction = game.turn + 1;
    const bool teleported = teleport(game, enemy, TeleportCause::LuteHit);
    const int lostHp = enemy.maxHp - enemy.hp;
    spawnRetaliation(game, enemy.pos, 3 + game.random(2) + lostHp, teleported);
}

void afterBeat(Game& game) {
    if (game.stage == "ringer") {
        updateCoffins(game);
        updateBellResummons(game);
    }
    else if (game.stage == "duet") {
        sealDuetEntrance(game);
        if (game.phase == 1) collapseStage(game);
        else updateFinaleField(game);
    }
}

bool encounterWon(const Game& game) {
    return game.encounterState.value("won", false);
}

} // namespace duet
