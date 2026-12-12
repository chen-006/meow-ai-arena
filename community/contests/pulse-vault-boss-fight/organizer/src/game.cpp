#include "game.hpp"

#include "combat.hpp"
#include "landing_fire.hpp"
#include "items.hpp"
#include "ringer.hpp"
#include "weapons.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace duet {
namespace {

constexpr int maxBoardSize = 80;
constexpr int maxAllowedBeats = 1'000'000;
constexpr int playerBombFuse = 3;
constexpr int playerBombDamage = 4;
constexpr std::string_view playerBombSource = "PLAYER_BOMB";

const Json& field(const Json& value, std::string_view name) {
    if (!value.is_object()) throw std::invalid_argument("expected a JSON object");
    const auto item = value.find(name);
    if (item == value.end()) throw std::invalid_argument("missing " + std::string(name));
    return *item;
}

std::string stringField(const Json& value, std::string_view name) {
    const Json& item = field(value, name);
    if (!item.is_string()) throw std::invalid_argument(std::string(name) + " must be a string");
    return item.get<std::string>();
}

std::uint64_t nonnegative(const Json& value, std::string_view name, std::uint64_t max) {
    const Json& item = field(value, name);
    if (item.is_number_integer() && (item.is_number_unsigned() || item.get<std::int64_t>() >= 0)) {
        const auto number = item.get<std::uint64_t>();
        if (number <= max) return number;
    }
    throw std::invalid_argument(std::string(name) + " must be an integer in range");
}

Point readPosition(const Json& value) {
    return {static_cast<int>(nonnegative(value, "x", maxBoardSize - 1)),
            static_cast<int>(nonnegative(value, "y", maxBoardSize - 1))};
}

Point readDirection(std::string_view action) {
    if (action == "UP") return {0, -1};
    if (action == "DOWN") return {0, 1};
    if (action == "LEFT") return {-1, 0};
    if (action == "RIGHT") return {1, 0};
    if (action == "WAIT" || action == "USE_FOOD" || action == "USE_FOOD_2" ||
        action == "USE_ITEM" || action == "USE_ITEM_2" || action == "USE_BOMB") return {};
    throw std::invalid_argument("unknown action: " + std::string(action));
}

Json visiblePosition(Point position) {
    return {{"x", position.x}, {"y", position.y}};
}

Json visibleDirection(Point direction) {
    if (direction == Point{0, -1}) return "UP";
    if (direction == Point{0, 1}) return "DOWN";
    if (direction == Point{-1, 0}) return "LEFT";
    if (direction == Point{1, 0}) return "RIGHT";
    return nullptr;
}

void validateMap(const std::vector<std::string>& map) {
    if (map.size() < 3 || map.size() > maxBoardSize || map.front().size() < 3 ||
        map.front().size() > maxBoardSize) {
        throw std::invalid_argument("lab map dimensions must be between 3 and 80");
    }
    for (std::size_t y = 0; y < map.size(); ++y) {
        const auto& row = map[y];
        if (row.size() != map.front().size()) throw std::invalid_argument("lab map must be rectangular");
        for (std::size_t x = 0; x < row.size(); ++x) {
            const char cell = row[x];
            if (cell != '#' && cell != '.' && !phaseableTile(cell)) {
                throw std::invalid_argument("unsupported lab map tile");
            }
            if ((x == 0 || x + 1 == row.size() || y == 0 || y + 1 == map.size()) && cell != '#') {
                throw std::invalid_argument("lab map boundary must use # walls");
            }
        }
    }
}

const Enemy* livingEnemyAt(const std::deque<Enemy>& enemies, Point pos) {
    for (const Enemy& enemy : enemies) {
        if (enemy.hp > 0 && enemy.pos == pos) return &enemy;
    }
    return nullptr;
}

int squaredDistance(Point a, Point b) {
    const Point delta = a - b;
    return delta.x * delta.x + delta.y * delta.y;
}

const Json defaultRoom = {
    {"map", {"#########", "#.......#", "#...O...#", "#.......#", "#########"}},
    {"players", {{{"id", "lead"}, {"x", 2}, {"y", 1}},
                 {{"id", "partner"}, {"x", 2}, {"y", 3}}}},
    {"enemies", Json::array()},
};

} // namespace

Point operator+(Point a, Point b) { return {a.x + b.x, a.y + b.y}; }
Point operator-(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }

int distance(Point a, Point b, bool diagonal) {
    const int x = std::abs(a.x - b.x);
    const int y = std::abs(a.y - b.y);
    return diagonal ? std::max(x, y) : x + y;
}

Point directionToward(Point from, Point to, bool diagonal) {
    const Point delta = to - from;
    const int x = (delta.x > 0) - (delta.x < 0);
    const int y = (delta.y > 0) - (delta.y < 0);
    if (diagonal) return {x, y};
    if (std::abs(delta.x) >= std::abs(delta.y)) return {x, 0};
    return {0, y};
}

bool Game::inBounds(Point pos) const {
    return pos.y >= 0 && static_cast<std::size_t>(pos.y) < map.size() && pos.x >= 0 &&
           static_cast<std::size_t>(pos.x) < map[pos.y].size();
}

char Game::tile(Point pos) const { return inBounds(pos) ? map[pos.y][pos.x] : '#'; }

bool Game::canEnter(Point pos, bool phaseThrough) const {
    const char cell = tile(pos);
    return cell != '#' && cell != 'D' && cell != 'S' && (phaseThrough || !phaseableTile(cell));
}

bool Game::canPlayerEnter(Point pos) const { return tile(pos) != 'G' && canEnter(pos); }

Player* Game::playerAt(Point pos) {
    return const_cast<Player*>(std::as_const(*this).playerAt(pos));
}

const Player* Game::playerAt(Point pos) const {
    for (const Player& player : players) {
        if (player.hp > 0 && player.pos == pos) return &player;
    }
    return nullptr;
}

Enemy* Game::enemyAt(Point pos) {
    return const_cast<Enemy*>(livingEnemyAt(enemies, pos));
}

const Enemy* Game::enemyAt(Point pos) const { return livingEnemyAt(enemies, pos); }

Player* Game::player(std::string_view id) {
    return const_cast<Player*>(std::as_const(*this).player(id));
}

const Player* Game::player(std::string_view id) const {
    for (const Player& member : players) {
        if (member.id == id) return &member;
    }
    return nullptr;
}

Player* Game::nearestPlayer(Point pos, bool diagonal) {
    Player* nearest = nullptr;
    int closest = std::numeric_limits<int>::max();
    for (Player& player : players) {
        if (player.hp <= 0) continue;
        const int gap = distance(pos, player.pos, diagonal);
        if (gap >= closest) continue;
        nearest = &player;
        closest = gap;
    }
    return nearest;
}

bool Game::movePlayer(Player& player, Point destination) {
    if (player.hp <= 0 || player.grabbedBy != 0 || !canPlayerEnter(destination) ||
        playerAt(destination) || enemyAt(destination)) return false;
    if (stage == "duet" && phase == 2 && player.id == "partner" &&
        !encounterState.at("lute_taken").get<bool>()) {
        const auto& lute = encounterState.at("lute");
        if (destination == Point{lute.at("x"), lute.at("y")}) {
            event("LUTE_REPELLED", {{"player", player.id}, {"pos", {{"x", player.pos.x}, {"y", player.pos.y}}}});
            return false;
        }
    }
    const Point origin = player.pos;
    const bool hadLute = player.weapon == "golden_lute";
    player.pos = destination;
    afterForcedPlayerMove(*this);
    if (player.id == "lead" && !hadLute) checkLutePickup(*this);
    checkWeaponPickup(player);
    if (hadLute) sweepGoldenLute(player, origin);
    return true;
}

bool Game::moveEnemy(Enemy& enemy, Point destination, bool phaseThrough, bool forced) {
    if (!canEnter(destination, phaseThrough) || playerAt(destination)) return false;
    if (std::ranges::any_of(players, [&enemy](const Player& player) { return player.grabbedBy == enemy.id; })) {
        return false;
    }
    for (const Enemy& occupant : enemies) {
        if (occupant.id == enemy.id || occupant.hp <= 0 || occupant.pos != destination) continue;
        if (!phaseThrough || !phaseableEnemy(occupant.kind)) return false;
    }
    if (destination != enemy.pos) {
        enemy.previousPos = enemy.pos;
        enemy.facing = directionToward(enemy.pos, destination, true);
        if (forced) {
            if (enemy.headless) {
                enemy.headlessDirection = enemy.facing;
                enemy.nextAction = std::max(enemy.nextAction, turn + 1);
            }
            onCommonEnemyForcedMove(enemy, enemy.facing);
        }
    }
    enemy.pos = destination;
    return true;
}

Enemy& Game::spawnEnemy(std::string kind, Point pos, int hp, bool managed) {
    if (hp <= 0) hp = enemyBaseHp(kind);
    if (hp <= 0 || !inBounds(pos)) throw std::invalid_argument("invalid enemy: " + kind);
    if (kind == "RIFT_SPECTER" && std::any_of(enemies.begin(), enemies.end(), [](const Enemy& enemy) {
        return enemy.hp > 0 && enemy.kind == "RIFT_SPECTER";
    })) {
        throw std::invalid_argument("at most one Rift Specter may be active");
    }
    Enemy& enemy = enemies.emplace_back();
    enemy.id = nextEnemyId++;
    enemy.kind = std::move(kind);
    enemy.pos = enemy.previousPos = pos;
    enemy.hp = enemy.maxHp = hp;
    enemy.spawnedOn = turn;
    enemy.nextAction = turn;
    enemy.encounterManaged = managed;
    initCommonEnemy(*this, enemy);
    return enemy;
}

void Game::event(std::string_view type, Json data) {
    data["type"] = type;
    events.push_back(std::move(data));
}

bool Game::hurtEnemy(Enemy& enemy, int damage, std::string_view source, Point direction) {
    return resolveEnemyHit(enemy, damage, source, direction, false) == HitOutcome::Damaged;
}

Game::HitOutcome Game::resolveEnemyHit(Enemy& enemy, int damage, std::string_view source,
                                      Point direction, bool knockback) {
    if (enemy.hp <= 0 || damage <= 0) return HitOutcome::Miss;
    if (enemy.invulnerable || (enemy.encounterManaged && enemy.kind == "BELL_WARDEN") ||
        specterSheltered(*this, enemy) || (enemy.kind == "CONDUCTOR" && source != "golden_lute")) {
        event("BLOCKED_HIT", {{"enemy", enemy.id}, {"source", source}});
        return HitOutcome::Miss;
    }
    if (interceptCommonEnemyHit(*this, enemy, damage, source, direction)) return HitOutcome::Consumed;
    const int hit = std::min(enemy.hp, damage);
    enemy.hp -= hit;
    event("ENEMY_DAMAGED", {{"enemy", enemy.id}, {"amount", hit}, {"source", source},
                            {"x", enemy.pos.x}, {"y", enemy.pos.y}});
    if (enemy.frozenUntil >= turn) {
        enemy.frozenUntil = 0;
        event("THAWED", {{"enemy", enemy.id}});
    }
    beheadSkeleton(*this, enemy, direction);
    if (!knockback) onCommonEnemyDamaged(*this, enemy, source, direction);
    if (stage != "lab") onEnemyHurt(*this, enemy, source);
    if (enemy.hp <= 0) {
        releaseMonkeyGrab(*this, enemy);
        event("ENEMY_DEFEATED", {{"enemy", enemy.id}, {"kind", enemy.kind},
                                 {"x", enemy.pos.x}, {"y", enemy.pos.y}});
        if (stage == "ringer") onRingerEnemyDefeated(*this, enemy);
    }
    return HitOutcome::Damaged;
}

void Game::hurtPlayer(Player& player, int damage, std::string_view source, int enemyId,
                      bool bypassArmor, bool bypassInvulnerability) {
    if (player.hp <= 0 || damage <= 0) return;
    Json details = {{"player", player.id}, {"source", source}, {"x", player.pos.x}, {"y", player.pos.y}};
    if (enemyId != 0) details["enemy"] = enemyId;
    if (!bypassInvulnerability && player.invulnerableUntil >= turn) {
        event("DAMAGE_BLOCKED", std::move(details));
        return;
    }
    const int hit = std::min(player.hp, bypassArmor ? damage : std::max(1, damage - player.armor));
    player.hp -= hit;
    if (!bypassInvulnerability) player.invulnerableUntil = turn + 1;
    if (player.frozenUntil >= turn) {
        player.frozenUntil = 0;
        event("THAWED", {{"player", player.id}});
    }
    details["amount"] = hit;
    event("PLAYER_DAMAGED", std::move(details));
    if (player.hp == 0 && player.grabbedBy != 0) {
        for (Enemy& enemy : enemies) {
            if (enemy.id == player.grabbedBy) {
                releaseMonkeyGrab(*this, enemy);
                break;
            }
        }
    }
}

void Game::freeze(Player& player, int beats) {
    if (player.hp <= 0 || beats <= 0) return;
    player.frozenUntil = std::max(player.frozenUntil, turn + beats);
    event("FROZEN", {{"player", player.id}});
}

void Game::freeze(Enemy& enemy, int beats) {
    if (enemy.hp <= 0 || beats <= 0) return;
    enemy.frozenUntil = std::max(enemy.frozenUntil, turn + beats);
    event("FROZEN", {{"enemy", enemy.id}});
}

bool Game::equipGoldenLute(Player& player) {
    if (player.id != "lead" || player.hp <= 0 || player.weapon == "golden_lute") return false;
    std::erase(player.items, player.weapon);
    player.weapon = "golden_lute";
    player.damage = 1;
    player.items.push_back(player.weapon);
    return true;
}

void Game::invert(Player& player, int beats) {
    if (player.hp <= 0 || player.id != "partner" || beats <= 0) return;
    player.invertedUntil = std::max(player.invertedUntil, turn + beats);
    event("INVERTED", {{"player", player.id}});
}

void Game::addEffect(TileEffect effect) {
    if (!inBounds(effect.pos) || effect.expiresAfter < turn) return;
    for (TileEffect& existing : effects) {
        if (existing.kind == effect.kind && existing.pos == effect.pos) {
            existing.expiresAfter = std::max(existing.expiresAfter, effect.expiresAfter);
            existing.damage = std::max(existing.damage, effect.damage);
            return;
        }
    }
    effects.push_back(std::move(effect));
}

int Game::random(int exclusiveUpper) {
    if (exclusiveUpper <= 0) throw std::invalid_argument("random range must be positive");
    const std::uint64_t bound = static_cast<std::uint64_t>(exclusiveUpper);
    const std::uint64_t threshold = (std::uint64_t{0} - bound) % bound;
    std::uint64_t word;
    do {
        rngState += 0x9e3779b97f4a7c15ULL;
        word = rngState;
        word = (word ^ (word >> 30)) * 0xbf58476d1ce4e5b9ULL;
        word = (word ^ (word >> 27)) * 0x94d049bb133111ebULL;
        word ^= word >> 31;
    } while (word < threshold);
    return static_cast<int>(word % bound);
}

Json Game::reset(const Json& request) {
    Game fresh;
    fresh.initialize(request);
    Json response = fresh.observation();
    *this = std::move(fresh);
    return response;
}

void Game::initialize(const Json& request) {
    level = stringField(request, "level");
    if (level != "lab" && level != "ringer" && level != "duet" && level != "relay") {
        throw std::invalid_argument("unknown level: " + level);
    }
    if (level == "ringer") maxBeats = 240;
    else if (level == "duet") maxBeats = 420;
    else if (level == "relay") maxBeats = 660;
    if (request.contains("seed")) runSeed = nonnegative(request, "seed", UINT64_MAX);
    rngState = runSeed;
    if (request.contains("max_beats")) {
        maxBeats = static_cast<int>(nonnegative(request, "max_beats", maxAllowedBeats));
        if (maxBeats == 0) throw std::invalid_argument("max_beats must be positive");
    }
    if (request.contains("loadout")) loadout = request["loadout"];
    cost = validateLoadout(loadout, level);

    if (request.contains("room") && level != "lab") throw std::invalid_argument("room is only allowed in lab");
    const Json* room = request.contains("room") ? &request["room"] : nullptr;
    setupStage(level == "relay" ? "ringer" : level, room);
    for (Enemy& enemy : enemies) enemy.spawnedOn = 0;
    if (stage != "lab") {
        for (Player& member : players) member.invulnerableUntil = turn;
    }

    if (level != "relay") {
        for (auto slot = loadout.begin(); slot != loadout.end(); ++slot) {
            if (!slot->empty() && player(slot.key()) == nullptr) {
                throw std::invalid_argument("player is absent in this level: " + slot.key());
            }
        }
    }
}

void Game::setupStage(std::string_view name, const Json* room) {
    stage = name;
    phase = 1;
    map.clear();
    players.clear();
    enemies.clear();
    effects.clear();
    activeBombs.clear();
    groundWeapon.reset();
    encounterState = Json::object();
    publicState = Json::object();

    if (stage == "lab") {
        const Json& config = room != nullptr ? *room : defaultRoom;
        map = field(config, "map").get<std::vector<std::string>>();
        validateMap(map);
        const Json& roster = field(config, "players");
        if (!roster.is_array() || roster.empty() || roster.size() > 2) {
            throw std::invalid_argument("lab players must be an array of one or two players");
        }
        for (const Json& entry : roster) {
            const std::string id = stringField(entry, "id");
            const Point pos = readPosition(entry);
            if ((id != "lead" && id != "partner") || player(id) || !canEnter(pos) ||
                std::any_of(players.begin(), players.end(), [pos](const Player& p) { return p.pos == pos; })) {
                throw std::invalid_argument("invalid lab player ID or position");
            }
            players.push_back(Player{id, pos});
        }
        if (player("lead") == nullptr) throw std::invalid_argument("lab requires Lead");
        std::sort(players.begin(), players.end(), [](const Player& a, const Player& b) { return a.id < b.id; });

        if (config.contains("enemies")) {
            const Json& roster = config["enemies"];
            if (!roster.is_array()) throw std::invalid_argument("lab enemies must be an array");
            for (const Json& entry : roster) {
                const std::string kind = stringField(entry, "kind");
                const Point pos = readPosition(entry);
                const bool phaseThrough = kind == "RIFT_SPECTER";
                if (!canEnter(pos, phaseThrough) || enemyAt(pos) ||
                    std::any_of(players.begin(), players.end(), [pos](const Player& p) { return p.pos == pos; })) {
                    throw std::invalid_argument("invalid lab enemy position");
                }
                spawnEnemy(kind, pos);
            }
        }
        labHasObjective = !enemies.empty();
    } else {
        setupEncounter(*this, stage);
    }

    for (Player& member : players) {
        equip(member, loadout, 8);
        member.previousPos = member.pos;
    }
}

void Game::sweepGoldenLute(Player& player, Point origin) {
    if (origin == player.pos) return;
    struct Hit {
        Enemy* enemy;
        Point position;
        Point direction;
    };
    constexpr std::array adjacent{Point{0, -1}, Point{1, 0}, Point{0, 1}, Point{-1, 0}};
    std::vector<Hit> hits;
    for (const Point center : {origin, player.pos}) {
        for (const Point outward : adjacent) {
            const Point target = center + outward;
            for (Enemy& enemy : enemies) {
                if (enemy.hp <= 0 || enemy.pos != target || enemy.spawnedOn >= turn) continue;
                if (std::ranges::any_of(hits, [&enemy](const Hit& hit) { return hit.enemy == &enemy; })) continue;
                hits.push_back({&enemy, target, outward});
            }
        }
    }
    for (const Hit& hit : hits) {
        Enemy& enemy = *hit.enemy;
        if (enemy.hp <= 0 || enemy.pos != hit.position) continue;
        if (stage != "lab" && enemy.kind != "CONDUCTOR" && interceptEnemyHit(*this, player, enemy, 1)) continue;
        hurtEnemy(enemy, 1, "golden_lute", hit.direction);
    }
}

void Game::actPlayers(Point direction) {
    if (direction == Point{}) return;
    struct Intent {
        Point origin;
        Point destination;
        Point heading;
        WeaponAction weapon;
        bool move = false;
        bool moved = false;
        bool landedHit = false;
        bool consumedAttack = false;
    };
    std::array<Intent, 2> intents{};
    for (std::size_t i = 0; i < players.size(); ++i) {
        Player& player = players[i];
        Intent& intent = intents[i];
        intent.origin = intent.destination = player.pos;
        if (player.hp <= 0 || player.frozenUntil >= turn) continue;
        const bool inverted = player.id == "partner" && player.invertedUntil >= turn;
        intent.heading = inverted ? Point{} - direction : direction;
        if (player.grabbedBy != 0 && resolveGrabbedInput(*this, player, intent.heading)) continue;
        intent.destination = player.pos + intent.heading;
        intent.weapon = planWeaponAction(*this, player, intent.heading);
        intent.move = intent.weapon.move;
    }

    const auto applyMoves = [&] {
        if (players.size() == 2) {
            Intent& first = intents[0];
            Intent& second = intents[1];
            if (first.move && second.move &&
                (first.destination == second.destination ||
                 (first.destination == players[1].pos && second.destination == players[0].pos))) {
                first.move = second.move = false;
            }
            if (!second.move && first.destination == players[1].pos) first.move = false;
            if (!first.move && second.destination == players[0].pos) second.move = false;
        }
        for (std::size_t i = 0; i < players.size(); ++i) {
            if (!intents[i].move) continue;
            players[i].pos = intents[i].destination;
            players[i].lastMove = intents[i].heading;
            intents[i].moved = true;
        }
    };
    const auto sweepMovedLutes = [&] {
        for (std::size_t i = 0; i < players.size(); ++i) {
            if (intents[i].move && players[i].weapon == "golden_lute") {
                sweepGoldenLute(players[i], intents[i].origin);
            }
        }
    };
    applyMoves();
    sweepMovedLutes();
    if (stage != "lab" && encounterWon(*this)) return;

    struct Push {
        Enemy* enemy;
        Point from;
        Point heading;
    };
    std::vector<Push> pushes;
    for (std::size_t i = 0; i < players.size(); ++i) {
        Player& player = players[i];
        Intent& intent = intents[i];
        for (const WeaponTarget& target : intent.weapon.targets) {
            Enemy& enemy = *target.enemy;
            if ((target.requiresMove && !intent.moved) || enemy.hp <= 0 || enemy.pos != target.pos) continue;
            const int damage = player.damage * target.damageMultiplier;
            const int oldHp = enemy.hp;
            const bool wasShielded = enemy.kind.ends_with("_ARMORED_SKELETON");
            const bool handled = stage != "lab" && interceptEnemyHit(*this, player, enemy, damage);
            if (handled || resolveEnemyHit(enemy, damage, player.id, intent.heading,
                                           target.knockback) != HitOutcome::Miss) {
                intent.consumedAttack = true;
            }
            if (enemy.hp < oldHp) {
                if (stage == "ringer" && encounterWon(*this)) return;
                intent.landedHit = true;
                const bool droppedShield = wasShielded && enemy.headless;
                if (target.knockback && enemy.hp > 0 && !enemy.encounterManaged && !droppedShield) {
                    if (!enemy.headless) enemy.nextAction = turn + 2;
                    pushes.push_back(Push{&enemy, enemy.pos, intent.heading});
                }
            }
            if (intent.consumedAttack && !intent.weapon.hitsMultiple) break;
        }
    }
    for (const Push& push : pushes) {
        if (push.enemy->hp > 0 && push.enemy->pos == push.from &&
            moveEnemy(*push.enemy, push.from + push.heading, false, true)) {
            event("ENEMY_PUSHED", {{"enemy", push.enemy->id}, {"x", push.enemy->pos.x}, {"y", push.enemy->pos.y}});
        }
    }
    for (std::size_t i = 0; i < players.size(); ++i) {
        Intent& intent = intents[i];
        const Player& player = players[i];
        const bool follow = (intent.weapon.moveAfterHit && intent.landedHit) ||
            (intent.weapon.moveAfterMiss && !intent.consumedAttack);
        // Retry a pure walking intent that was waiting for a teammate's attack-follow movement.
        const bool followingTeammate = players.size() == 2 && intent.weapon.move &&
            intent.weapon.targets.empty() && !intents[1 - i].weapon.move &&
            intent.destination == intents[1 - i].origin;
        intent.move = (follow || followingTeammate) && !intent.moved &&
            player.hp > 0 && player.grabbedBy == 0 && player.frozenUntil < turn &&
            canPlayerEnter(intent.destination) && !enemyAt(intent.destination);
    }
    applyMoves();
    sweepMovedLutes();
}

Json Game::GroundWeapon::observation() const {
    return {{"kind", "WEAPON"}, {"weapon", id}, {"x", pos.x}, {"y", pos.y},
            {"requires_exit", requiresExit}};
}

void Game::throwWeapon(Player& player, Point direction) {
    const auto blocked = [&](std::string_view reason) {
        event("THROW_BLOCKED", {{"player", player.id}, {"weapon", player.weapon},
                                {"reason", reason}, {"direction", visibleDirection(direction)}});
    };
    if (player.hp <= 0 || player.frozenUntil >= turn) return blocked("frozen");
    if (player.grabbedBy != 0) return blocked("grabbed");
    if (!throwableWeapon(player.weapon)) return blocked("not_throwable");

    const bool spear = isThrowingSpear(player.weapon);
    const Point origin = player.pos;
    Point landing = origin;
    std::vector<std::pair<Enemy*, Point>> targets;
    for (Point cell = origin + direction; canEnter(cell); cell = cell + direction) {
        Enemy* enemy = enemyAt(cell);
        if (enemy && phaseableEnemy(enemy->kind)) break;
        if (canPlayerEnter(cell)) landing = cell;
        if (enemy) targets.emplace_back(enemy, cell);
    }
    if (spear && landing == origin && targets.empty()) return blocked("no_space");

    constexpr std::string_view source = "WEAPON_THROW";
    for (const auto& [enemy, cell] : targets) {
        bool hit = false;
        if (enemy->kind == "BELL_WARDEN") {
            hit = hitStunnedRinger(*this, *enemy, player.weapon, source);
            if (!hit) event("BLOCKED_HIT", {{"enemy", enemy->id}, {"source", source}});
        } else {
            hit = resolveEnemyHit(*enemy, player.damage, source, direction, false) != HitOutcome::Miss;
        }
        if (spear && hit) {
            if (canPlayerEnter(cell)) landing = cell;
            break;
        }
        if (stage == "ringer" && encounterWon(*this)) break;
    }

    const bool listed = std::erase(player.items, player.weapon) != 0;
    groundWeapon = GroundWeapon{player.weapon, player.damage, landing, landing == origin, listed};
    event("THROW", {{"player", player.id}, {"weapon", player.weapon},
                    {"direction", visibleDirection(direction)}, {"from", visiblePosition(origin)},
                    {"pos", visiblePosition(landing)}});
    player.weapon = "fists";
    player.damage = 0;
}

void Game::checkWeaponPickup(Player& player) {
    if (!groundWeapon || player.id != "lead" || player.hp <= 0 || player.weapon != "fists") return;
    if (player.pos != groundWeapon->pos) {
        groundWeapon->requiresExit = false;
        return;
    }
    if (groundWeapon->requiresExit) return;
    player.weapon = groundWeapon->id;
    player.damage = groundWeapon->damage;
    if (groundWeapon->listedInInventory) player.items.push_back(groundWeapon->id);
    event("WEAPON_PICKED_UP", {{"player", player.id}, {"weapon", player.weapon},
                               {"pos", visiblePosition(player.pos)}});
    groundWeapon.reset();
}

void Game::relocateGroundWeapon(Point destination, std::string_view reason) {
    const Point from = groundWeapon->pos;
    groundWeapon->pos = destination;
    groundWeapon->requiresExit = true;
    event("WEAPON_RELOCATED", {{"weapon", groundWeapon->id}, {"reason", reason},
                               {"from", visiblePosition(from)}, {"pos", visiblePosition(destination)}});
}

bool Game::droppedWeaponAt(Point pos) const {
    return groundWeapon && groundWeapon->pos == pos;
}

void Game::relocateWeaponPastClosedDoor(int row) {
    if (groundWeapon && groundWeapon->pos.y >= row && player("lead")->weapon == "fists") {
        relocateGroundWeapon(player("lead")->pos, "entry_sealed");
    }
}

Json Game::ActiveBomb::observation() const {
    return {{"x", pos.x}, {"y", pos.y}, {"resolves_on", resolvesOn}};
}

void Game::placeBomb(Player& player) {
    if (player.hp <= 0 || player.frozenUntil >= turn || player.bombs <= 0 ||
        std::ranges::any_of(activeBombs, [&](const ActiveBomb& bomb) { return bomb.pos == player.pos; })) {
        return;
    }
    const ActiveBomb& bomb = activeBombs.emplace_back(ActiveBomb{player.pos, turn + playerBombFuse});
    --player.bombs;
    const auto item = std::ranges::find(player.items, "bomb");
    if (item != player.items.end()) player.items.erase(item);
    event("BOMB_PLACED", bomb.observation());
}

void Game::resolveBombs() {
    while (!activeBombs.empty() && activeBombs.front().resolvesOn <= turn) {
        const ActiveBomb bomb = activeBombs.front();
        activeBombs.pop_front();
        event("BOMB_EXPLODED", bomb.observation());
        for (Player& player : players) {
            if (distance(bomb.pos, player.pos, true) <= 1 && !monkeyCoversHazard(*this, player)) {
                hurtPlayer(player, playerBombDamage, playerBombSource);
            }
        }
        for (Enemy& enemy : enemies) {
            if (enemy.encounterManaged || enemy.kind == "BELL_WARDEN" || enemy.kind == "CONDUCTOR" ||
                phaseableEnemy(enemy.kind) || distance(bomb.pos, enemy.pos, true) > 1) continue;
            hurtEnemy(enemy, playerBombDamage, playerBombSource);
        }
    }
}

namespace {

const TileEffect* ordinaryFireAt(const std::vector<TileEffect>& effects, Point pos, int beat) {
    const auto found = std::ranges::find_if(effects, [=](const TileEffect& effect) {
        return effect.kind == "FIRE" && effect.pos == pos && effect.expiresAfter >= beat;
    });
    return found == effects.end() ? nullptr : &*found;
}

} // namespace

void Game::resolveEffects() {
    const auto active = effects;
    for (const TileEffect& effect : active) {
        if (effect.expiresAfter < turn || effect.damage <= 0) continue;
        const bool landingFire = effect.kind == landingFireKind;
        if (landingFire) {
            const TileEffect* ordinary = ordinaryFireAt(active, effect.pos, turn);
            if (ordinary && ordinary->damage > 0) continue;
        }
        const std::string_view source = landingFire ? std::string_view{"FIRE"} : effect.kind;
        if (Player* player = playerAt(effect.pos);
            player && (source != "FIRE" || !monkeyCoversHazard(*this, *player))) {
            hurtPlayer(*player, effect.damage, source);
        }
        if (landingFire) continue;
        const auto count = enemies.size();
        for (std::size_t i = 0; i < count; ++i) {
            Enemy& enemy = enemies[i];
            if (enemy.pos == effect.pos && !phaseableEnemy(enemy.kind)) {
                hurtEnemy(enemy, effect.damage, effect.kind);
            }
        }
    }
    std::erase_if(effects, [this](const TileEffect& effect) { return effect.expiresAfter <= turn; });
}

Json Game::step(const Json& request) {
    if (!started() || finished) throw std::invalid_argument("reset required before step");
    if (nonnegative(request, "turn_id", maxAllowedBeats) != static_cast<std::uint64_t>(turn)) {
        throw std::invalid_argument("turn_id does not match current turn");
    }
    const std::string action = stringField(request, "action");
    const bool throwing = std::string_view(action).starts_with("THROW_");
    const Point direction = readDirection(throwing ? std::string_view(action).substr(6) : std::string_view(action));
    if (throwing && direction == Point{}) throw std::invalid_argument("unknown action: " + action);
    const auto playerDied = [this] {
        return std::any_of(players.begin(), players.end(), [](const Player& player) { return player.hp <= 0; });
    };
    const auto encounterComplete = [this] { return stage != "lab" && encounterWon(*this); };
    const auto activeBeat = [&] { return !playerDied() && !encounterComplete(); };

    events = Json::array();
    for (Player& member : players) member.previousPos = member.pos;
    if (action == "USE_FOOD" || action == "USE_FOOD_2") {
        useItem(*this, *player("lead"), action == "USE_FOOD" ? 0 : 1, true);
    } else if (action == "USE_ITEM" || action == "USE_ITEM_2") {
        useItem(*this, *player("lead"), action == "USE_ITEM" ? 0 : 1, false);
    } else if (action == "USE_BOMB") {
        placeBomb(*player("lead"));
    } else if (throwing) {
        throwWeapon(*player("lead"), direction);
    } else {
        actPlayers(direction);
    }

    if (stage != "lab" && activeBeat()) afterPlayers(*this);
    checkWeaponPickup(*player("lead"));
    if (activeBeat()) resolveBombs();
    const auto count = enemies.size();
    std::vector<Enemy*> common;
    common.reserve(count);
    for (std::size_t i = 0; i < count && activeBeat(); ++i) {
        Enemy& enemy = enemies[i];
        if (enemy.hp <= 0 || enemy.spawnedOn >= turn || enemy.frozenUntil >= turn) continue;
        if (enemy.encounterManaged && actEncounterEnemy(*this, enemy)) continue;
        common.push_back(&enemy);
    }
    if (activeBeat()) {
        const auto rank = [this](const Enemy* enemy) {
            const int far = std::numeric_limits<int>::max();
            std::pair nearest{far, far};
            for (const Player& player : players) {
                if (player.hp <= 0) continue;
                nearest = std::min(nearest, std::pair{squaredDistance(enemy->pos, player.pos),
                                                     squaredDistance(enemy->previousPos, player.pos)});
            }
            return std::tuple{-commonEnemyPriority(*enemy), nearest, enemy->id};
        };
        std::ranges::sort(common, {}, rank);
        for (Enemy* enemy : common) {
            if (!activeBeat()) break;
            if (enemy->hp > 0 && enemy->frozenUntil < turn) actCommonEnemy(*this, *enemy);
        }
    }

    if (activeBeat()) finishCommonEnemyActions(*this, common);
    if (stage != "lab" && activeBeat()) afterBeat(*this);
    if (activeBeat()) resolveEffects();
    if (stage == "ringer" && activeBeat()) finishRingerBeat(*this);

    std::string_view outcome;
    if (playerDied()) outcome = "DEATH";
    else {
        const bool cleared = stage == "lab"
            ? labHasObjective && std::none_of(enemies.begin(), enemies.end(), [](const Enemy& enemy) {
                return enemy.hp > 0;
            })
            : encounterComplete();
        if (cleared && (level != "relay" || stage == "duet")) outcome = "WIN";
        else if (turn >= maxBeats) outcome = "LIMIT";
        else if (cleared) {
            Player lead = *player("lead");
            auto thrownWeapon = std::move(groundWeapon);
            setupStage("duet");
            lead.pos = lead.previousPos = player("lead")->pos;
            lead.lastMove = {};
            lead.frozenUntil = lead.invertedUntil = 0;
            lead.grabbedBy = 0;
            *player("lead") = std::move(lead);
            for (Player& member : players) member.invulnerableUntil = turn + 1;
            event("STAGE_CHANGED", {{"stage", stage}});
            if (thrownWeapon && player("lead")->weapon == "fists") {
                groundWeapon = std::move(thrownWeapon);
                relocateGroundWeapon(player("lead")->pos, "stage_changed");
            }
        }
    }

    if (!outcome.empty()) {
        finished = true;
        return observation(outcome);
    }
    // Compact after all references from this beat are out of use.
    std::erase_if(enemies, [](const Enemy& enemy) { return enemy.hp <= 0; });
    ++turn;
    return observation();
}

Json Game::observation(std::string_view outcome) const {
    const int statusTurn = outcome.empty() ? turn : turn + 1;
    Json view = {{"type", outcome.empty() ? "turn" : "result"},
                 {"level", level}, {"stage", stage}, {"phase", phase}, {"map", map},
                 {"players", Json::array()}, {"enemies", Json::array()}, {"events", events},
                 {"effects", Json::array()}, {"active_bombs", Json::array()}, {"ground_items", Json::array()},
                 {"cost", cost}, {"max_beats", maxBeats},
                 {"encounter", publicState}};
    if (outcome.empty()) view["turn_id"] = turn;
    else {
        view["outcome"] = outcome;
        view["beats"] = turn;
    }
    for (const Player& player : players) {
        Json food = Json::array();
        Json consumables = Json::array();
        for (const ConsumableSlot& slot : player.consumables) {
            food.push_back(isFood(slot.id) ? Json(slot.id) : Json(nullptr));
            if (slot.count == 0) consumables.push_back(nullptr);
            else consumables.push_back({{"id", slot.id}, {"count", slot.count}});
        }
        const int frozen = std::max(0, player.frozenUntil - statusTurn + 1);
        const int inverted = std::max(0, player.invertedUntil - statusTurn + 1);
        const int protection = std::max(0, player.invulnerableUntil - statusTurn + 1);
        view["players"].push_back({{"id", player.id}, {"x", player.pos.x}, {"y", player.pos.y},
                                   {"hp", player.hp}, {"max_hp", player.maxHp}, {"items", player.items},
                                   {"weapon", player.weapon}, {"food", std::move(food)}, {"bombs", player.bombs},
                                   {"consumables", std::move(consumables)}, {"last_move", visibleDirection(player.lastMove)},
                                   {"frozen", frozen > 0}, {"frozen_beats", frozen},
                                   {"inverted", inverted > 0}, {"inverted_beats", inverted},
                                   {"invulnerable", protection > 0}, {"invulnerable_beats", protection}});
        if (player.grabbedBy != 0) view["players"].back()["grabbed_by"] = player.grabbedBy;
    }
    for (const Enemy& enemy : enemies) {
        if (enemy.hp <= 0) continue;
        Json visible = {{"id", enemy.id}, {"kind", enemy.kind}, {"x", enemy.pos.x}, {"y", enemy.pos.y},
                        {"hp", enemy.hp}, {"max_hp", enemy.maxHp}};
        if (!enemy.telegraph.empty()) {
            visible["telegraph"] = enemy.telegraph;
            visible["telegraph_data"] = enemy.telegraphData;
        }
        if (enemy.headless) {
            visible["headless"] = true;
            visible["headless_dir"] = {{"dx", enemy.headlessDirection.x}, {"dy", enemy.headlessDirection.y}};
        }
        if (enemy.invulnerable || specterSheltered(*this, enemy)) visible["invulnerable"] = true;
        const int frozen = std::max(0, enemy.frozenUntil - statusTurn + 1);
        if (frozen > 0) {
            visible["frozen"] = true;
            visible["frozen_beats"] = frozen;
        }
        if (enemy.fearedUntil >= statusTurn) visible["fear_beats"] = enemy.fearedUntil - statusTurn + 1;
        decorateCommonEnemy(*this, enemy, visible);
        view["enemies"].push_back(std::move(visible));
    }
    for (const TileEffect& effect : effects) {
        if (effect.expiresAfter < statusTurn) continue;
        if (effect.kind == landingFireKind) {
            if (!ordinaryFireAt(effects, effect.pos, statusTurn)) {
                view["effects"].push_back({{"kind", "FIRE"}, {"x", effect.pos.x}, {"y", effect.pos.y},
                                           {"players_only", true}});
            }
        } else {
            view["effects"].push_back({{"kind", effect.kind}, {"x", effect.pos.x}, {"y", effect.pos.y}});
        }
    }
    for (const ActiveBomb& bomb : activeBombs) view["active_bombs"].push_back(bomb.observation());
    if (groundWeapon) view["ground_items"].push_back(groundWeapon->observation());
    return view;
}

} // namespace duet
