#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace duet {

using Json = nlohmann::json;

struct Point {
    int x = 0;
    int y = 0;
    bool operator==(const Point&) const = default;
};

struct ConsumableSlot {
    std::string id;
    int count = 0;
};

struct Player {
    std::string id;
    Point pos;
    int hp = 0;
    int maxHp = 0;
    int damage = 1;
    int armor = 0;
    int frozenUntil = 0;
    int invertedUntil = 0;
    std::vector<std::string> items{};
    std::string weapon = "basic";
    std::array<ConsumableSlot, 2> consumables{};
    Point lastMove{};
    Point previousPos{};
    int invulnerableUntil = 0;
    int grabbedBy = 0;
    int bombs = 0;
};

struct Enemy {
    int id = 0;
    std::string kind;
    Point pos;
    int hp = 0;
    int maxHp = 0;
    int spawnedOn = 0;
    int nextAction = 0;
    Point intent;
    std::string telegraph;
    Json telegraphData = Json::object();
    Json state = Json::object();
    bool encounterManaged = false;
    bool invulnerable = false;
    bool headless = false;
    Point headlessDirection;
    Point previousPos{};
    Point facing{};
    int frozenUntil = 0;
    int fearedUntil = 0;
};

struct TileEffect {
    std::string kind;
    Point pos;
    int expiresAfter = 0;
    int damage = 0;
};

class Game {
public:
    std::string level;
    std::string stage;
    int phase = 1;
    int turn = 1;
    std::vector<std::string> map;
    std::vector<Player> players;
    std::deque<Enemy> enemies;
    std::vector<TileEffect> effects;
    Json encounterState = Json::object();
    Json publicState = Json::object();

    Json reset(const Json& request);
    Json step(const Json& request);
    bool started() const { return !level.empty(); }

    bool inBounds(Point pos) const;
    char tile(Point pos) const;
    bool canEnter(Point pos, bool phaseThrough = false) const;
    bool canPlayerEnter(Point pos) const;
    Player* playerAt(Point pos);
    const Player* playerAt(Point pos) const;
    Enemy* enemyAt(Point pos);
    const Enemy* enemyAt(Point pos) const;
    Player* player(std::string_view id);
    const Player* player(std::string_view id) const;
    Player* nearestPlayer(Point pos, bool diagonal = false);
    bool movePlayer(Player& player, Point destination);
    bool moveEnemy(Enemy& enemy, Point destination, bool phaseThrough = false, bool forced = false);
    Enemy& spawnEnemy(std::string kind, Point pos, int hp = 0, bool managed = false);
    bool hurtEnemy(Enemy& enemy, int damage, std::string_view source, Point direction = {});
    void hurtPlayer(Player& player, int damage, std::string_view source, int enemyId = 0,
                    bool bypassArmor = false, bool bypassInvulnerability = false);
    void freeze(Player& player, int beats);
    void freeze(Enemy& enemy, int beats);
    void invert(Player& player, int beats);
    bool equipGoldenLute(Player& player);
    bool droppedWeaponAt(Point pos) const;
    void relocateWeaponPastClosedDoor(int row);
    void addEffect(TileEffect effect);
    void event(std::string_view type, Json data = Json::object());
    int random(int exclusiveUpper);
    std::uint64_t startingSeed() const { return runSeed; }

private:
    enum class HitOutcome { Miss, Consumed, Damaged };
    struct ActiveBomb {
        Point pos;
        int resolvesOn;

        Json observation() const;
    };
    std::uint64_t rngState = 1;
    std::uint64_t runSeed = 1;
    int nextEnemyId = 1;
    int maxBeats = 100;
    int cost = 0;
    bool finished = false;
    bool labHasObjective = false;
    Json events = Json::array();
    Json loadout = Json::object();
    std::deque<ActiveBomb> activeBombs;
    struct GroundWeapon {
        std::string id;
        int damage;
        Point pos;
        bool requiresExit;
        bool listedInInventory;

        Json observation() const;
    };
    std::optional<GroundWeapon> groundWeapon;

    void throwWeapon(Player& player, Point direction);
    void checkWeaponPickup(Player& player);
    void relocateGroundWeapon(Point destination, std::string_view reason);

    void initialize(const Json& request);
    void setupStage(std::string_view name, const Json* room = nullptr);
    void actPlayers(Point direction);
    void placeBomb(Player& player);
    void resolveBombs();
    HitOutcome resolveEnemyHit(Enemy& enemy, int damage, std::string_view source, Point direction,
                               bool knockback);
    void sweepGoldenLute(Player& player, Point origin);
    void resolveEffects();
    Json observation(std::string_view outcome = {}) const;
};

// These hooks are implemented by the encounter module.
void setupEncounter(Game& game, std::string_view stage);
void afterPlayers(Game& game);
void afterForcedPlayerMove(Game& game);
void checkLutePickup(Game& game);
bool actEncounterEnemy(Game& game, Enemy& enemy);
bool interceptEnemyHit(Game& game, Player& player, Enemy& enemy, int damage);
void onEnemyHurt(Game& game, Enemy& enemy, std::string_view attacker);
void afterBeat(Game& game);
bool encounterWon(const Game& game);

int distance(Point a, Point b, bool diagonal = false);
Point operator+(Point a, Point b);
Point operator-(Point a, Point b);
Point directionToward(Point from, Point to, bool diagonal = false);

} // namespace duet
