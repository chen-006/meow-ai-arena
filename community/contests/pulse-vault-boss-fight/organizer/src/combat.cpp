#include "combat.hpp"
#include "ringer.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace duet {

namespace {

enum class Move { Chase, Hound, Mummy, Specter, Flutter, Monkey, Shield, Mage, Knight, Dragon, IceDragon, Charge, Smash, Statue };

struct Monster {
    std::string_view kind;
    int hp;
    int damage;
    int interval;
    int priority;
    Move movement;
    std::string_view changesTo = {};
};

constexpr std::array monsters{
    Monster{"WHITE_SKELETON", 1, 1, 2, 10101202, Move::Chase},
    Monster{"YELLOW_SKELETON", 2, 3, 2, 10302203, Move::Chase},
    Monster{"BLACK_SKELETON", 3, 4, 2, 10403204, Move::Chase},
    Monster{"WHITE_ARMORED_SKELETON", 1, 1, 2, 10101202, Move::Shield, "WHITE_SKELETON"},
    Monster{"YELLOW_ARMORED_SKELETON", 2, 3, 2, 10302204, Move::Shield, "YELLOW_SKELETON"},
    Monster{"BLACK_ARMORED_SKELETON", 3, 5, 2, 10503206, Move::Shield, "BLACK_SKELETON"},
    Monster{"WHITE_SKELETON_MAGE", 1, 2, 2, 10201202, Move::Mage},
    Monster{"YELLOW_SKELETON_MAGE", 2, 4, 2, 10402204, Move::Mage},
    Monster{"BLACK_SKELETON_MAGE", 3, 5, 2, 10503206, Move::Mage},
    Monster{"WHITE_SKELETON_KNIGHT", 1, 2, 1, 10201102, Move::Knight, "WHITE_ARMORED_SKELETON"},
    Monster{"YELLOW_SKELETON_KNIGHT", 2, 4, 1, 10402104, Move::Knight, "YELLOW_ARMORED_SKELETON"},
    Monster{"BLACK_SKELETON_KNIGHT", 3, 6, 1, 10603106, Move::Knight, "BLACK_ARMORED_SKELETON"},
    Monster{"HELLHOUND", 1, 3, 2, 10301202, Move::Hound},
    Monster{"MUMMY", 1, 2, 2, 30201103, Move::Mummy},
    Monster{"STONE_GARGOYLE", 1, 0, 1, 10401102, Move::Statue},
    Monster{"RIFT_SPECTER", 4, 4, 2, 10404204, Move::Specter},
    Monster{"BAT", 1, 1, 2, 10101202, Move::Flutter},
    Monster{"RED_BAT", 1, 2, 1, 10201103, Move::Flutter},
    Monster{"BLACK_BAT", 1, 2, 1, 10401120, Move::Flutter},
    Monster{"GREEN_BAT", 1, 3, 1, 10301120, Move::Flutter},
    Monster{"GIANT_BAT", 2, 3, 2, 30302210, Move::Flutter},
    Monster{"BROWN_DIREBAT", 3, 4, 2, 30403215, Move::Flutter},
    Monster{"MONKEY", 1, 0, 1, 10004101, Move::Monkey},
    Monster{"WHITE_MONKEY", 2, 0, 1, 10006103, Move::Monkey},
    Monster{"GREEN_DRAGON", 4, 4, 2, 30404210, Move::Chase},
    Monster{"RED_DRAGON", 6, 6, 2, 99999999, Move::Dragon},
    Monster{"BLUE_DRAGON", 6, 6, 2, 99999997, Move::IceDragon},
    Monster{"LIGHT_MINOTAUR", 3, 4, 1, 30403110, Move::Charge},
    Monster{"HEAVY_MINOTAUR", 5, 5, 1, 30505115, Move::Charge},
    Monster{"OGRE", 5, 5, 4, 30505115, Move::Smash},
};

constexpr std::array cardinal{Point{-1, 0}, Point{0, -1}, Point{0, 1}, Point{1, 0}};
constexpr std::array octants{Point{-1, -1}, Point{-1, 0}, Point{-1, 1}, Point{0, -1},
                             Point{0, 1}, Point{1, -1}, Point{1, 0}, Point{1, 1}};

const Monster* profile(std::string_view kind) {
    const auto found = std::ranges::find(monsters, kind, &Monster::kind);
    return found == monsters.end() ? nullptr : &*found;
}

Json position(Point point) { return {{"x", point.x}, {"y", point.y}}; }
Json heading(Point point) { return {{"dx", point.x}, {"dy", point.y}}; }
Json visibleCells(const std::vector<Point>& cells) {
    Json visible = Json::array();
    for (Point cell : cells) visible.push_back(position(cell));
    return visible;
}
Point opposite(Point point) { return {-point.x, -point.y}; }
Point scale(Point point, int factor) { return {point.x * factor, point.y * factor}; }
bool axisAligned(Point from, Point to) { return from.x == to.x || from.y == to.y; }

bool isMonkey(const Enemy& enemy) {
    return enemy.kind == "MONKEY" || enemy.kind == "WHITE_MONKEY";
}

int grabMultiplier(const Enemy& enemy) { return enemy.kind == "MONKEY" ? 4 : 3; }

bool hasGrab(const Game& game, const Enemy& enemy) {
    return std::ranges::any_of(game.players, [&](const Player& player) {
        return player.grabbedBy == enemy.id;
    });
}

void grab(Game& game, Enemy& enemy, Player& player) {
    if (player.grabbedBy != 0) return;
    const int multiplier = grabMultiplier(enemy);
    enemy.hp *= multiplier;
    enemy.maxHp *= multiplier;
    enemy.previousPos = enemy.pos;
    enemy.pos = player.pos;
    player.grabbedBy = enemy.id;
    game.event("GRAB", {{"enemy", enemy.id}, {"player", player.id}, {"hp", enemy.hp}});
}

bool tryStep(Game& game, Enemy& enemy, const Monster& monster, Point direction) {
    if (direction == Point{}) return false;
    const Point destination = enemy.pos + direction;
    if (Player* target = game.playerAt(destination)) {
        if (monster.movement == Move::Smash) return false;
        enemy.facing = direction;
        enemy.previousPos = enemy.pos;
        if (monster.movement == Move::Monkey) grab(game, enemy, *target);
        else game.hurtPlayer(*target, monster.damage, enemy.kind, enemy.id);
        return true;
    }
    if (!game.moveEnemy(enemy, destination, monster.movement == Move::Specter)) return false;
    enemy.facing = direction;
    return true;
}

enum class SeekResult { Acted, Occupied, Idle };

void seekHound(Game& game, Enemy& enemy, const Monster& monster, Point target) {
    auto choices = octants;
    const auto remainingDistance = [&](Point direction) {
        return distance(enemy.pos + direction, target);
    };
    std::ranges::stable_sort(choices, {}, remainingDistance);
    const int currentDistance = distance(enemy.pos, target);
    for (Point direction : choices) {
        if (remainingDistance(direction) >= currentDistance) break;
        if (tryStep(game, enemy, monster, direction)) return;
    }
}

SeekResult seek(Game& game, Enemy& enemy, const Monster& monster, const Player& target) {
    const Point delta = target.pos - enemy.pos;
    const Point horizontal{(delta.x > 0) - (delta.x < 0), 0};
    const Point vertical{0, (delta.y > 0) - (delta.y < 0)};
    bool occupied = false;
    const auto tryDirection = [&](Point direction) {
        if (tryStep(game, enemy, monster, direction)) return true;
        if (direction != Point{} && game.enemyAt(enemy.pos + direction)) occupied = true;
        return false;
    };
    if ((monster.movement == Move::Specter || monster.movement == Move::Mummy) &&
        delta.x != 0 && delta.y != 0 && tryDirection(horizontal + vertical)) return SeekResult::Acted;

    const auto open = [&](Point direction) {
        const Point cell = enemy.pos + direction;
        return game.playerAt(cell) != nullptr ||
            (game.canEnter(cell, monster.movement == Move::Specter) && !game.enemyAt(cell));
    };
    bool verticalFirst = delta.x == 0;
    if (delta.x != 0 && delta.y != 0) {
        const bool horizontalOpen = open(horizontal);
        const bool verticalOpen = open(vertical);
        if (horizontalOpen != verticalOpen) verticalFirst = verticalOpen;
        else if (!horizontalOpen) verticalFirst = std::abs(delta.y) > std::abs(delta.x);
        else if (target.previousPos.y == enemy.pos.y) verticalFirst = false;
        else if (target.previousPos.x == enemy.pos.x) verticalFirst = true;
        else {
            verticalFirst = enemy.facing.y != 0;
            const int previousAxis = verticalFirst ? enemy.previousPos.y : enemy.previousPos.x;
            const int targetAxis = verticalFirst ? target.pos.y : target.pos.x;
            const int priorAxis = verticalFirst ? target.previousPos.y : target.previousPos.x;
            if (previousAxis == targetAxis || previousAxis == priorAxis) {
                verticalFirst = std::abs(delta.x) + static_cast<int>(verticalFirst) <= std::abs(delta.y);
            }
        }
    }
    const auto options = verticalFirst ? std::array{vertical, horizontal} : std::array{horizontal, vertical};
    for (Point direction : options) {
        if (tryDirection(direction)) return SeekResult::Acted;
    }
    if (occupied) return SeekResult::Occupied;
    if (options.front() != Point{}) enemy.facing = options.front();
    return SeekResult::Idle;
}

template<std::size_t N>
SeekResult flutter(Game& game, Enemy& enemy, const Monster& monster, std::array<Point, N> choices) {
    for (std::size_t i = choices.size() - 1; i > 0; --i) {
        const auto selected = static_cast<std::size_t>(game.random(static_cast<int>(i + 1)));
        std::swap(choices[i], choices[selected]);
    }
    bool occupied = false;
    for (Point direction : choices) {
        if (tryStep(game, enemy, monster, direction)) return SeekResult::Acted;
        if (game.enemyAt(enemy.pos + direction)) occupied = true;
    }
    enemy.facing = choices.front();
    return occupied ? SeekResult::Occupied : SeekResult::Idle;
}

SeekResult actFlutter(Game& game, Enemy& enemy, const Monster& monster) {
    if (enemy.kind == "BLACK_BAT") {
        for (Point direction : cardinal) {
            if (game.playerAt(enemy.pos + direction) && tryStep(game, enemy, monster, direction)) {
                return SeekResult::Acted;
            }
        }
    }
    if (enemy.kind == "GREEN_BAT") return flutter(game, enemy, monster, octants);
    return flutter(game, enemy, monster, cardinal);
}

bool flutterCanMove(Game& game, const Enemy& enemy) {
    const auto canMove = [&](Point delta) {
        const Point pos = enemy.pos + delta;
        return game.playerAt(pos) || (game.canEnter(pos) && !game.enemyAt(pos));
    };
    if (enemy.kind == "GREEN_BAT") return std::ranges::any_of(octants, canMove);
    return std::ranges::any_of(cardinal, canMove);
}

bool clearRay(const Game& game, Point origin, Point direction, int cells) {
    for (int step = 1; step <= cells; ++step) {
        const Point target = origin + scale(direction, step);
        if (!game.canEnter(target) || game.enemyAt(target) || game.playerAt(target)) {
            return false;
        }
    }
    return true;
}

void beginWindup(Game& game, Enemy& enemy, std::string_view skill, Point direction, Json details = Json::object()) {
    enemy.telegraph = skill;
    enemy.intent = direction;
    enemy.facing = direction;
    details["from"] = position(enemy.pos);
    details["direction"] = heading(direction);
    details["resolves_on"] = game.turn + 1;
    enemy.telegraphData = std::move(details);
    enemy.nextAction = game.turn + 1;
}

constexpr int redBreathSight = 9;
constexpr int redBreathRange = 100;
constexpr int ogreSmashRange = 3;

bool stopsOgreSmash(char tile) {
    return tile == '#' || tile == 'D' || tile == 'O';
}

bool stopsStrikeSight(char tile) {
    return stopsOgreSmash(tile) || tile == 'S';
}

bool clearStrikeSight(const Game& game, Point origin, Point direction, int distance) {
    for (int step = 1; step < distance; ++step) {
        if (stopsStrikeSight(game.tile(origin + scale(direction, step)))) return false;
    }
    return true;
}

std::vector<Point> strikeCells(const Game& game, const Enemy& enemy, bool breath) {
    std::vector<Point> cells;
    if (enemy.intent == Point{}) return cells;
    const int range = breath ? redBreathRange : ogreSmashRange;
    for (int reach = 1; reach <= range; ++reach) {
        const Point cell = enemy.pos + scale(enemy.intent, reach);
        const char tile = game.tile(cell);
        if (breath ? stopsStrikeSight(tile) : stopsOgreSmash(tile)) break;
        cells.push_back(cell);
    }
    return cells;
}

void strikeArea(Game& game, Enemy& enemy, bool breath) {
    const std::string_view skill = breath ? "DRAGON_BREATH" : "OGRE_SMASH";
    const auto cells = strikeCells(game, enemy, breath);
    game.event("SKILL", {{"enemy", enemy.id}, {"skill", skill}, {"cells", visibleCells(cells)}});

    struct Hit { Point cell; Player* player; Enemy* enemy; bool protectedByMonkey; };
    std::vector<Hit> targets;
    for (Point cell : cells) {
        Player* player = game.playerAt(cell);
        targets.push_back({cell, player, game.enemyAt(cell), breath && player && monkeyCoversHazard(game, *player)});
    }
    for (const Hit& target : targets) {
        if (game.tile(target.cell) == 'B') ringEncounterBell(game, target.cell, enemy.kind);
        if (target.enemy && target.enemy->id != enemy.id && target.enemy->pos == target.cell) {
            game.hurtEnemy(*target.enemy, 5, skill, enemy.intent);
        }
        if (target.player && !target.protectedByMonkey && target.player->pos == target.cell) {
            game.hurtPlayer(*target.player, 5, skill, enemy.id);
        }
    }
}

void maybePrepareDragon(Game& game, Enemy& enemy) {
    const int cooldown = enemy.state.value("fire_cooldown", 0);
    if (cooldown > 0) {
        enemy.state["fire_cooldown"] = cooldown - 1;
        return;
    }
    const Player* chosen = nullptr;
    int shortest = redBreathSight + 1;
    for (const Player& player : game.players) {
        const int gap = std::abs(player.pos.x - enemy.pos.x);
        if (player.hp <= 0 || player.pos.y != enemy.pos.y || gap == 0 || gap >= shortest) continue;
        const Point direction = directionToward(enemy.pos, player.pos);
        if (!clearStrikeSight(game, enemy.pos, direction, gap)) continue;
        chosen = &player;
        shortest = gap;
    }
    if (chosen) {
        beginWindup(game, enemy, "DRAGON_BREATH", directionToward(enemy.pos, chosen->pos),
                    {{"range", redBreathRange}});
        enemy.state["fire_cooldown"] = 3;
    }
}

constexpr int iceRange = 3;
constexpr int iceCooldown = 3;

bool visibleToIceDragon(const Game& game, Point origin, Point target, Point direction) {
    const int depth = std::abs(target.x - origin.x);
    const int side = target.y - origin.y;
    if (depth > iceRange || std::abs(side) >= depth) return false;

    // Native sight starts one tile forward, then rounds the ray toward the target.
    const int span = depth - 1;
    for (int reach = 1; reach < depth; ++reach) {
        const int offset = (2 * std::abs(side) * (reach - 1) + span) / (2 * span);
        const Point cell = origin + Point{reach * direction.x, side < 0 ? -offset : offset};
        if (stopsStrikeSight(game.tile(cell))) return false;
    }
    return true;
}

std::vector<Point> iceFanCells(const Game& game, Point origin, Point direction) {
    std::vector<Point> cells;
    for (int depth = 1; depth <= iceRange; ++depth) {
        for (int offset = 1 - depth; offset < depth; ++offset) {
            const Point cell = origin + Point{depth * direction.x, offset};
            if (game.inBounds(cell)) cells.push_back(cell);
        }
    }
    return cells;
}

void maybePrepareIceDragon(Game& game, Enemy& enemy) {
    const int cooldown = enemy.state.at("ice_cooldown");
    if (cooldown > 1) {
        enemy.state["ice_cooldown"] = cooldown - 1;
        return;
    }
    // A freeze's final beat still blocks input, but expires before native autocast.
    const auto canTarget = [&](const Player& player) {
        return player.hp > 0 && player.frozenUntil <= game.turn;
    };
    if (cooldown == 1) {
        if (std::ranges::any_of(game.players, canTarget)) enemy.state["ice_cooldown"] = 0;
        return;
    }
    const Player* nearestInFan = nullptr;
    Point direction;
    for (const Player& player : game.players) {
        if (!canTarget(player) || player.pos.x == enemy.pos.x) continue;
        const Point candidate{player.pos.x > enemy.pos.x ? 1 : -1, 0};
        if (!visibleToIceDragon(game, enemy.pos, player.pos, candidate)) continue;
        if (!nearestInFan || distance(enemy.pos, player.pos) < distance(enemy.pos, nearestInFan->pos)) {
            nearestInFan = &player;
            direction = candidate;
        }
    }
    if (!nearestInFan) return;
    const auto cells = iceFanCells(game, enemy.pos, direction);
    beginWindup(game, enemy, "ICE_BREATH", direction,
                {{"range", iceRange}, {"half_widths", {0, 1, 2}}, {"cells", visibleCells(cells)}});
    enemy.state["ice_cooldown"] = iceCooldown;
}

void releaseIceBreath(Game& game, Enemy& enemy) {
    const auto& visible = enemy.telegraphData.at("cells");
    std::vector<Point> cells;
    cells.reserve(visible.size());
    for (const auto& cell : visible) cells.push_back({cell.at("x").get<int>(), cell.at("y").get<int>()});
    game.event("SKILL", {{"enemy", enemy.id}, {"skill", "ICE_BREATH"}, {"cells", visible}});

    const auto inFan = [&](Point pos) {
        return std::ranges::find(cells, pos) != cells.end();
    };
    for (Player& player : game.players) {
        if (inFan(player.pos)) game.freeze(player, 4);
    }
    for (Enemy& target : game.enemies) {
        const Monster* targetProfile = profile(target.kind);
        if (target.id != enemy.id && targetProfile && targetProfile->movement != Move::Statue &&
            inFan(target.pos)) game.freeze(target, 4);
    }
    enemy.state["ice_cooldown"] = iceCooldown - 1;
}

bool maybePrepareOgre(Game& game, Enemy& enemy) {
    const Player* chosen = nullptr;
    int shortest = ogreSmashRange + 1;
    for (const Player& player : game.players) {
        const int gap = distance(enemy.pos, player.pos);
        if (player.hp <= 0 || gap == 0 || gap >= shortest || !axisAligned(enemy.pos, player.pos)) continue;
        const Point direction = directionToward(enemy.pos, player.pos);
        if (!clearStrikeSight(game, enemy.pos, direction, gap)) continue;
        chosen = &player;
        shortest = gap;
    }
    if (!chosen) return false;
    beginWindup(game, enemy, "OGRE_SMASH", directionToward(enemy.pos, chosen->pos),
                {{"range", ogreSmashRange}, {"width", 1}});
    return true;
}

bool tryMageWind(Game& game, Enemy& enemy) {
    for (Player& player : game.players) {
        if (player.hp <= 0 || distance(enemy.pos, player.pos) != 2 || !axisAligned(enemy.pos, player.pos)) continue;
        const Point direction = directionToward(enemy.pos, player.pos);
        const Point middle = enemy.pos + direction;
        if (!game.canPlayerEnter(middle) || game.playerAt(middle) || game.enemyAt(middle)) continue;
        enemy.facing = direction;
        const Point from = player.pos;
        if (std::ranges::find(player.items, "heavyplate") != player.items.end() || !game.movePlayer(player, middle)) {
            game.event("MAGE_WIND_BLOCKED", {{"enemy", enemy.id}, {"player", player.id}});
        } else {
            game.event("MAGE_WIND", {{"enemy", enemy.id}, {"player", player.id}, {"from", position(from)},
                                     {"target", position(middle)}});
        }
        return true;
    }
    return false;
}

Point minotaurDirection(Game& game, const Enemy& enemy) {
    Point facing{};
    int nearest = 7;
    for (const Player& player : game.players) {
        if (player.hp <= 0) continue;
        for (const Point cell : {player.pos, player.previousPos}) {
            const int gap = distance(enemy.pos, cell);
            if (gap == 0 || gap >= nearest || !axisAligned(enemy.pos, cell)) continue;
            const Point direction = directionToward(enemy.pos, cell);
            const int clearCount = gap - static_cast<int>(cell == player.pos);
            if (!clearRay(game, enemy.pos, direction, clearCount)) continue;
            facing = direction;
            nearest = gap;
        }
    }
    return facing;
}

void stunMinotaur(Game& game, Enemy& enemy) {
    enemy.state["charging"] = false;
    enemy.state["stunned"] = true;
    enemy.nextAction = game.turn + 3;
    game.event("ENEMY_STUNNED", {{"enemy", enemy.id}, {"x", enemy.pos.x}, {"y", enemy.pos.y}});
}

void chargeStep(Game& game, Enemy& enemy, const Monster& monster, bool retry) {
    const Point cell = enemy.pos + enemy.intent;
    if (game.tile(cell) == 'B') {
        ringEncounterBell(game, cell, enemy.kind);
        stunMinotaur(game, enemy);
    } else if (game.playerAt(cell)) {
        tryStep(game, enemy, monster, enemy.intent);
        stunMinotaur(game, enemy);
    } else if (retry && game.canEnter(cell) && game.enemyAt(cell)) {
        enemy.state["retry_at"] = game.turn;
    } else if (!tryStep(game, enemy, monster, enemy.intent)) {
        stunMinotaur(game, enemy);
    }
}

void releaseWindup(Game& game, Enemy& enemy, const Monster& monster) {
    if (monster.movement == Move::IceDragon) {
        releaseIceBreath(game, enemy);
        enemy.telegraph.clear();
        enemy.telegraphData = Json::object();
        return;
    }
    enemy.telegraph.clear();
    enemy.telegraphData = Json::object();
    strikeArea(game, enemy, monster.movement == Move::Dragon);
    if (monster.movement == Move::Smash) enemy.nextAction = game.turn + 3;
}

void fleeLead(Game& game, Enemy& enemy, const Monster& monster) {
    const Player* caster = game.player("lead");
    if (caster == nullptr) return;
    const Point origin = enemy.pos;
    const Point offset = origin - caster->pos;
    auto directions = cardinal;
    std::ranges::stable_sort(directions, [&](Point left, Point right) {
        return left.x * offset.x + left.y * offset.y > right.x * offset.x + right.y * offset.y;
    });
    const int currentDistance = distance(origin, caster->pos);
    for (Point direction : directions) {
        const Point destination = origin + direction;
        if (distance(destination, caster->pos) > currentDistance &&
            game.moveEnemy(enemy, destination, monster.movement == Move::Specter)) return;
    }
}

} // namespace

void frightenCommonEnemies(Game& game) {
    constexpr int fearDuration = 14;
    for (Enemy& enemy : game.enemies) {
        const Monster* monster = profile(enemy.kind);
        if (!monster || monster->movement == Move::Statue || enemy.hp <= 0 || enemy.encounterManaged ||
            enemy.invulnerable || enemy.spawnedOn >= game.turn || hasGrab(game, enemy)) continue;
        enemy.fearedUntil = game.turn + fearDuration - 1;
        enemy.telegraph.clear();
        enemy.telegraphData = Json::object();
        enemy.intent = {};
        if (monster->movement == Move::Charge) enemy.state["charging"] = false;
    }
}

int enemyBaseHp(std::string_view kind) {
    const Monster* monster = profile(kind);
    return monster ? monster->hp : 0;
}

int commonEnemyPriority(const Enemy& enemy) {
    const Monster* monster = profile(enemy.kind);
    return monster ? monster->priority : 0;
}

bool phaseableTile(char tile) { return tile == 'O' || tile == 'B' || tile == 'C'; }

bool phaseableEnemy(std::string_view kind) {
    return kind == "BELL" || kind == "COFFIN" || kind == "PILLAR";
}

bool specterSheltered(const Game& game, const Enemy& enemy) {
    if (enemy.kind != "RIFT_SPECTER") return false;
    if (phaseableTile(game.tile(enemy.pos))) return true;
    return std::ranges::any_of(game.enemies, [&](const Enemy& occupant) {
        return occupant.hp > 0 && occupant.pos == enemy.pos && phaseableEnemy(occupant.kind);
    });
}

void initCommonEnemy(Game& game, Enemy& enemy) {
    enemy.previousPos = enemy.pos;
    const Player* target = game.nearestPlayer(enemy.pos);
    if (!target && !game.players.empty()) {
        const auto closest = std::ranges::min_element(game.players, {}, [&](const Player& player) {
            return distance(player.pos, enemy.pos);
        });
        target = &*closest;
    }
    if (target) {
        enemy.facing = directionToward(enemy.pos, target->pos);
    }
    if (enemy.kind == "HELLHOUND") enemy.nextAction = game.turn + 1;
    if (enemy.kind == "RED_DRAGON") enemy.state["fire_cooldown"] = 3;
    if (enemy.kind == "BLUE_DRAGON") {
        // The spawn beat consumes the first autocast tick without moving.
        // A lab reset already presents that beat before Game::step starts.
        enemy.state["ice_cooldown"] = iceCooldown - 1;
        enemy.nextAction = game.turn + (game.stage == "lab" ? 1 : 2);
    }
}

bool interceptCommonEnemyHit(Game& game, Enemy& enemy, int damage, std::string_view source, Point incoming) {
    const Monster* monster = profile(enemy.kind);
    if (!monster) return false;
    const bool bomb = source == "STAGE_BOMB" || source == "PLAYER_BOMB";
    if (monster->movement == Move::Statue && damage < 3 && !bomb && source != "PURPLE_BLAST") {
        if (incoming != Point{} && game.moveEnemy(enemy, enemy.pos + incoming, false, true)) {
            game.event("ENEMY_PUSHED", {{"enemy", enemy.id}, {"x", enemy.pos.x}, {"y", enemy.pos.y}});
        }
        return true;
    }
    const bool mounted = monster->movement == Move::Knight;
    const bool frontalShield = monster->movement == Move::Shield && incoming != Point{} &&
                              enemy.facing == opposite(incoming) && source != "PURPLE_BLAST" &&
                              source != "DRAGON_BREATH" && source != "OGRE_SMASH" &&
                              source != "THROWING_STARS";
    if (!mounted && !frontalShield) return false;

    enemy.nextAction = game.turn + (mounted ? 2 : 1);
    if (incoming != Point{}) game.moveEnemy(enemy, enemy.pos + incoming, false, true);
    const bool breaks = mounted || damage >= enemy.maxHp;
    if (breaks) enemy.kind = monster->changesTo;
    const auto event = mounted ? "ENEMY_DISMOUNTED" : breaks ? "ENEMY_SHIELD_BROKEN" : "ENEMY_SHIELD_BLOCKED";
    game.event(event, {{"enemy", enemy.id}, {"kind", enemy.kind}, {"x", enemy.pos.x}, {"y", enemy.pos.y}});
    return true;
}

void onCommonEnemyDamaged(Game& game, Enemy& enemy, std::string_view source, Point incoming) {
    if (enemy.kind == "WHITE_MONKEY" && enemy.hp > 0 && !hasGrab(game, enemy) &&
        (source == "lead" || source == "partner" || source == "golden_lute")) {
        enemy.nextAction = std::max(enemy.nextAction, game.turn + 1);
        if (incoming != Point{}) game.moveEnemy(enemy, enemy.pos + incoming, false, true);
    }
}

void onCommonEnemyForcedMove(Enemy& enemy, Point direction) {
    if ((enemy.kind == "LIGHT_MINOTAUR" || enemy.kind == "HEAVY_MINOTAUR") &&
        enemy.state.value("charging", false)) {
        enemy.intent = direction;
        enemy.facing = direction;
    }
}

void releaseMonkeyGrab(Game& game, Enemy& enemy) {
    if (!isMonkey(enemy)) return;
    for (Player& player : game.players) {
        if (player.grabbedBy != enemy.id) continue;
        player.grabbedBy = 0;
        const int multiplier = grabMultiplier(enemy);
        enemy.hp = (enemy.hp + multiplier - 1) / multiplier;
        enemy.maxHp = (enemy.maxHp + multiplier - 1) / multiplier;
        game.event("GRAB_RELEASE", {{"enemy", enemy.id}, {"player", player.id}});
        return;
    }
}

bool resolveGrabbedInput(Game& game, Player& player, Point direction) {
    if (player.grabbedBy == 0) return false;
    const auto grabber = std::ranges::find(game.enemies, player.grabbedBy, &Enemy::id);
    if (grabber == game.enemies.end() || grabber->hp <= 0) {
        player.grabbedBy = 0;
        return false;
    }
    if (direction != Point{}) {
        game.event("GRAB_STRUGGLE", {{"enemy", grabber->id}, {"player", player.id}, {"direction", heading(direction)}});
        const int damage = player.weapon == "golden_lute" ? 1 : std::max(1, player.damage);
        game.hurtEnemy(*grabber, damage, player.id, direction);
    }
    return true;
}

bool monkeyCoversHazard(const Game& game, const Player& player) {
    return player.grabbedBy != 0 && std::ranges::any_of(game.enemies, [&](const Enemy& enemy) {
        return enemy.id == player.grabbedBy && enemy.hp > 0 && enemy.pos == player.pos && isMonkey(enemy);
    });
}

void beheadSkeleton(Game& game, Enemy& enemy, Point direction) {
    if (enemy.hp != 1 || enemy.headless) return;
    const Monster* monster = profile(enemy.kind);
    const bool shielded = monster && monster->movement == Move::Shield;
    const std::string_view kind = shielded ? monster->changesTo : std::string_view(enemy.kind);
    if (kind != "YELLOW_SKELETON" && kind != "BLACK_SKELETON") return;
    if (shielded) enemy.kind = kind;
    if (direction == Point{}) {
        if (const Player* player = game.nearestPlayer(enemy.pos)) {
            direction = directionToward(player->pos, enemy.pos);
        }
    }
    enemy.headless = true;
    enemy.headlessDirection = direction;
    enemy.nextAction = game.turn;
    Json details = {{"enemy", enemy.id}, {"x", enemy.pos.x}, {"y", enemy.pos.y},
                    {"direction", heading(direction)}};
    if (shielded) details["shield_dropped"] = true;
    game.event("ENEMY_BEHEADED", std::move(details));
}

void decorateCommonEnemy(const Game& game, const Enemy& enemy, Json& observation) {
    const Monster* monster = profile(enemy.kind);
    if (!monster) return;
    if (!enemy.telegraph.empty()) {
        Json& warning = observation.at("telegraph_data");
        warning["resolves_on"] = std::max(enemy.nextAction, enemy.frozenUntil + 1);
        if (enemy.telegraph == "DRAGON_BREATH" || enemy.telegraph == "OGRE_SMASH") {
            warning["from"] = position(enemy.pos);
            warning["cells"] = visibleCells(strikeCells(game, enemy, enemy.telegraph == "DRAGON_BREATH"));
        }
    }
    if (monster->movement == Move::Shield || monster->movement == Move::Knight) {
        observation["facing"] = heading(enemy.facing);
        if (monster->movement == Move::Shield) observation["shield"] = true;
    }
    if (monster->movement == Move::Charge) {
        if (enemy.state.value("charging", false)) observation["charge_dir"] = heading(enemy.intent);
        if (enemy.state.value("stunned", false) && game.turn < enemy.nextAction) observation["stunned"] = true;
    }
    if (monster->movement == Move::Monkey) {
        for (const Player& player : game.players) {
            if (player.grabbedBy == enemy.id) observation["grabbing"] = player.id;
        }
    }
}

void actCommonEnemy(Game& game, Enemy& enemy) {
    const Monster* monster = profile(enemy.kind);
    if (!monster || monster->movement == Move::Statue || enemy.frozenUntil >= game.turn ||
        (monster->movement == Move::Monkey && hasGrab(game, enemy))) return;

    if (enemy.fearedUntil >= game.turn) {
        fleeLead(game, enemy, *monster);
        return;
    }

    if (game.turn < enemy.nextAction) {
        if (enemy.telegraph.empty()) {
            if (monster->movement == Move::Dragon) maybePrepareDragon(game, enemy);
            if (monster->movement == Move::IceDragon) maybePrepareIceDragon(game, enemy);
            if (monster->movement == Move::Smash && game.turn + 1 == enemy.nextAction) maybePrepareOgre(game, enemy);
        }
        return;
    }
    enemy.nextAction = game.turn + monster->interval;
    if (enemy.headless) {
        enemy.nextAction = game.turn + 1;
        const Point cell = enemy.pos + enemy.headlessDirection;
        if (enemy.headlessDirection != Point{} && !game.playerAt(cell) && game.enemyAt(cell)) {
            enemy.state["retry_at"] = game.turn;
        }
        else tryStep(game, enemy, *monster, enemy.headlessDirection);
        return;
    }
    if (!enemy.telegraph.empty()) {
        releaseWindup(game, enemy, *monster);
        return;
    }
    if (monster->movement == Move::Flutter) {
        if (actFlutter(game, enemy, *monster) == SeekResult::Occupied) enemy.state["retry_at"] = game.turn;
        return;
    }
    const Player* target = game.nearestPlayer(enemy.pos, monster->movement == Move::Specter ||
                                                        monster->movement == Move::Mummy);
    if (!target) return;
    if (monster->movement == Move::Hound) {
        seekHound(game, enemy, *monster, target->pos);
        return;
    }
    if (monster->movement == Move::Charge) {
        enemy.state["stunned"] = false;
        if (!enemy.state.value("charging", false)) {
            enemy.intent = minotaurDirection(game, enemy);
            if (enemy.intent != Point{}) {
                enemy.state["charging"] = true;
                game.event("ENEMY_CHARGE", {{"enemy", enemy.id}, {"from", position(enemy.pos)},
                                           {"direction", heading(enemy.intent)}});
            }
        }
        if (enemy.state.value("charging", false)) {
            chargeStep(game, enemy, *monster, true);
            return;
        }
    }
    if (monster->movement == Move::Mage && tryMageWind(game, enemy)) return;
    if (monster->movement == Move::Smash && maybePrepareOgre(game, enemy)) return;
    const Point origin = enemy.pos;
    if (seek(game, enemy, *monster, *target) == SeekResult::Occupied) enemy.state["retry_at"] = game.turn;
    else if (monster->movement == Move::Dragon) maybePrepareDragon(game, enemy);
    else if (monster->movement == Move::IceDragon && enemy.pos != origin) maybePrepareIceDragon(game, enemy);
}

void finishCommonEnemyActions(Game& game, const std::vector<Enemy*>& ordered) {
    const auto playerDied = [&]() {
        return std::ranges::any_of(game.players, [](const Player& player) { return player.hp <= 0; });
    };
    std::vector<Enemy*> pending;
    for (Enemy* enemy : ordered) {
        if (enemy->hp > 0 && enemy->frozenUntil < game.turn && enemy->fearedUntil < game.turn &&
            enemy->state.value("retry_at", 0) == game.turn) {
            pending.push_back(enemy);
        }
    }
    while (!pending.empty()) {
        const std::size_t count = pending.size();
        std::erase_if(pending, [&](Enemy* enemy) {
            const Monster* monster = profile(enemy->kind);
            if (!monster || enemy->hp <= 0 || playerDied()) return true;
            const bool charging = monster->movement == Move::Charge && enemy->state.value("charging", false);
            if (enemy->headless || charging) {
                const Point direction = enemy->headless ? enemy->headlessDirection : enemy->intent;
                const Point destination = enemy->pos + direction;
                if (!game.playerAt(destination) && game.enemyAt(destination)) return false;
                if (enemy->headless) tryStep(game, *enemy, *monster, direction);
                else chargeStep(game, *enemy, *monster, false);
            } else if (monster->movement == Move::Flutter) {
                if (!flutterCanMove(game, *enemy)) return false;
                actFlutter(game, *enemy, *monster);
            } else {
                const Player* target = game.nearestPlayer(enemy->pos, monster->movement == Move::Specter ||
                                                                     monster->movement == Move::Mummy);
                const Point origin = enemy->pos;
                if (target && seek(game, *enemy, *monster, *target) == SeekResult::Occupied) return false;
                if (monster->movement == Move::Dragon) maybePrepareDragon(game, *enemy);
                if (monster->movement == Move::IceDragon && enemy->pos != origin) maybePrepareIceDragon(game, *enemy);
            }
            return true;
        });
        if (playerDied()) return;
        if (pending.size() == count) break;
    }
    for (Enemy* enemy : pending) {
        if (enemy->hp <= 0 || enemy->headless) continue;
        const Monster* monster = profile(enemy->kind);
        if (monster && monster->movement == Move::Charge && enemy->state.value("charging", false)) {
            stunMinotaur(game, *enemy);
        } else {
            enemy->nextAction = game.turn + 1;
            if (monster && monster->movement == Move::Dragon) maybePrepareDragon(game, *enemy);
        }
    }
}

} // namespace duet
