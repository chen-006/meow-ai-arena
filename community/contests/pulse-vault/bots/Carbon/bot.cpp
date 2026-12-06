#include "json.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <queue>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

using namespace std::literals;
using jutil::JVal;

namespace {

constexpr int GRID_OFFSET = 128;
constexpr int GRID_SIZE = 256;
constexpr int INF = 1e9;

enum Dir : int { UP = 0, DOWN = 1, LEFT = 2, RIGHT = 3, DIR_NONE = 4 };
constexpr int DX[4] = {0, 0, -1, 1};
constexpr int DY[4] = {-1, 1, 0, 0};
constexpr std::string_view DIR_NAMES[4] = {"UP", "DOWN", "LEFT", "RIGHT"};
constexpr std::string_view MOVE_ACTIONS[4] = {"MOVE_UP", "MOVE_DOWN", "MOVE_LEFT", "MOVE_RIGHT"};
constexpr std::string_view THROW_ACTIONS[4] = {"THROW_UP", "THROW_DOWN", "THROW_LEFT", "THROW_RIGHT"};

struct Pos {
    int x = 0;
    int y = 0;
    bool operator==(const Pos& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Pos& o) const { return !(*this == o); }
    bool operator<(const Pos& o) const { return y != o.y ? y < o.y : x < o.x; }
};

inline bool in_bounds(Pos p) {
    int gx = p.x + GRID_OFFSET;
    int gy = p.y + GRID_OFFSET;
    return gx >= 0 && gx < GRID_SIZE && gy >= 0 && gy < GRID_SIZE;
}

inline int gidx(Pos p) {
    return (p.y + GRID_OFFSET) * GRID_SIZE + (p.x + GRID_OFFSET);
}

inline Pos step_pos(Pos p, int dir, int dist = 1) {
    return {p.x + DX[dir] * dist, p.y + DY[dir] * dist};
}

inline int manhattan(Pos a, Pos b) {
    return std::abs(a.x - b.x) + std::abs(a.y - b.y);
}

inline int dist_sq(Pos a, Pos b) {
    int dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}

inline std::string norm_key(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out.push_back(static_cast<char>(c));
        else if (c >= 'A' && c <= 'Z') out.push_back(static_cast<char>(c - 'A' + 'a'));
    }
    return out;
}

Dir parse_dir(std::string_view s) {
    if (s == "UP") return UP;
    if (s == "DOWN") return DOWN;
    if (s == "LEFT") return LEFT;
    if (s == "RIGHT") return RIGHT;
    return DIR_NONE;
}

bool is_walkable_tile(char t) {
    switch (t) {
        case '.': case '/': case '~': case '-': case '<': case '>':
        case 'w': case 'i': case 'f':
            return true;
        default:
            return false;
    }
}

int tile_dig_hardness(char t) {
    switch (t) {
        case 'd': return 1;
        case 's': return 2;
        case 'c': return 3;
        case 'g': case 'G': return 4;
        default: return 99;
    }
}

enum class WeaponPattern {
    FISTS,
    MELEE,      // Dagger / Titanium Dagger
    REACH,      // Spear (PIKE)
    LINE,       // Longsword
    SWEEP,      // Broadsword (CLEAVER)
    LUNGE,      // Rapier (LANCE)
    CAT,        // Cat
    WHIP,       // Whip
    FLAIL       // Flail
};

struct WeaponInfo {
    WeaponPattern pattern = WeaponPattern::MELEE;
    int base_power = 1;
    bool obsidian = false;
    bool throwable = false;
    bool is_dagger = false;
    int score = 10;
};

WeaponInfo classify_weapon(std::string_view weapon_cat, std::string_view item_name) {
    std::string k = norm_key(item_name.empty() ? weapon_cat : item_name);
    std::string wk = norm_key(weapon_cat);
    if (k.starts_with("item")) k = k.substr(4);

    if (k == "fists" || wk == "fists") {
        return {WeaponPattern::FISTS, 0, false, false, false, -1000};
    }

    bool titanium = (k.find("titanium") != std::string::npos) || (wk == "heavyblade");
    bool obsidian = (k.find("obsidian") != std::string::npos);
    int power = titanium ? 2 : 1;

    WeaponPattern pat = WeaponPattern::MELEE;
    bool throwable = false;
    bool is_dagger = false;
    int form_score = 10;

    if (k.find("longsword") != std::string::npos || wk == "longsword") {
        pat = WeaponPattern::LINE;
        form_score = 72;
    } else if (k.find("spear") != std::string::npos || wk == "pike") {
        pat = WeaponPattern::REACH;
        throwable = true;
        form_score = 65;
    } else if (k.find("rapier") != std::string::npos || wk == "lance") {
        pat = WeaponPattern::LUNGE;
        form_score = 54;
    } else if (k.find("whip") != std::string::npos || wk == "whip") {
        pat = WeaponPattern::WHIP;
        form_score = 50;
    } else if (k.find("broadsword") != std::string::npos || wk == "cleaver") {
        pat = WeaponPattern::SWEEP;
        form_score = 45;
    } else if (k.find("flail") != std::string::npos || wk == "flail") {
        pat = WeaponPattern::FLAIL;
        form_score = 38;
    } else if (k.find("cat") != std::string::npos || wk == "cat") {
        pat = WeaponPattern::CAT;
        form_score = 22;
    } else {
        pat = WeaponPattern::MELEE;
        throwable = true;
        is_dagger = true;
        form_score = 12;
    }

    int mat_bonus = titanium ? 58 : (obsidian ? 12 : 0);
    return {pat, power, obsidian, throwable, is_dagger, form_score + mat_bonus};
}

int classify_armor_power(std::string_view name) {
    std::string k = norm_key(name);
    if (k.empty()) return 0;
    if (k.find("gi") != std::string::npos) return -1;
    if (k.find("heavyplate") != std::string::npos) return 4;
    if (k.find("plate") != std::string::npos) return 3;
    if (k.find("chain") != std::string::npos) return 2;
    if (k.find("leather") != std::string::npos) return 1;
    return 0;
}

int classify_shovel_power(std::string_view name) {
    std::string k = norm_key(name);
    if (k.find("crystal") != std::string::npos) return 3;
    if (k.find("titanium") != std::string::npos) return 2;
    return 1;
}

int classify_torch_level(std::string_view name) {
    std::string k = norm_key(name);
    if (k.find("torch3") != std::string::npos) return 3;
    if (k.find("torch2") != std::string::npos) return 2;
    if (k.find("torch1") != std::string::npos) return 1;
    return 0;
}

int classify_food_heal(std::string_view name) {
    std::string k = norm_key(name);
    if (k.find("food4") != std::string::npos || k.find("ham") != std::string::npos) return 8;
    if (k.find("food3") != std::string::npos || k.find("drumstick") != std::string::npos) return 6;
    if (k.find("food2") != std::string::npos || k.find("cheese") != std::string::npos) return 4;
    if (k.find("food1") != std::string::npos || k.find("apple") != std::string::npos) return 2;
    return 0;
}

// Cross-floor online enemy knowledge base
struct EnemyProfile {
    std::string type;
    bool known_builtin = false;
    bool peaceful = false;
    bool stationary = false;
    bool is_boss = false;
    bool is_monkey = false;
    bool is_bat_random = false;
    bool is_slime2 = false;
    bool is_zombie = false;
    bool is_skeleton = false;
    bool is_minotaur = false;
    bool is_red_dragon = false;
    bool is_green_dragon = false;
    bool is_ghost = false;
    bool is_mimic = false;
    bool uses_primed_exact = false; // Slime2 & Zombie always show primed iff acting this beat
    bool signal_caster = false;     // Casts ground signals (FORMING -> IMMINENT)
    bool can_move_diag = false;
    bool front_shield = false;
    int step_len = 1;
    int max_hp = 2;
    int damage = 3;
    int base_gold = 2;
    int interval = 1;
    bool can_attack_diag = false;
    int ranged_reach = 1;
    int observed_moves = 0;
    int observed_waits = 0;
};

class EnemyKnowledgeBase {
    std::unordered_map<std::string, EnemyProfile> profiles;

public:
    EnemyKnowledgeBase() {
        auto reg = [&](std::string t, int hp, int dmg, int gold, int iv, auto fn) {
            EnemyProfile p;
            p.type = t;
            p.known_builtin = true;
            p.max_hp = hp;
            p.damage = dmg;
            p.base_gold = gold;
            p.interval = iv;
            fn(p);
            profiles[t] = p;
        };

        reg("Shopkeeper", 9, 20, 0, 1, [](EnemyProfile& p) { p.peaceful = true; p.stationary = true; });
        reg("Slime", 1, 0, 1, 99, [](EnemyProfile& p) { p.stationary = true; });
        reg("Green Slime", 1, 0, 1, 99, [](EnemyProfile& p) { p.stationary = true; });
        reg("Slime2", 2, 2, 2, 2, [](EnemyProfile& p) { p.is_slime2 = true; p.uses_primed_exact = true; });
        reg("Blue Slime", 2, 2, 2, 2, [](EnemyProfile& p) { p.is_slime2 = true; p.uses_primed_exact = true; });
        reg("Slime3", 1, 1, 2, 1, [](EnemyProfile&) {});
        reg("Orange Slime", 1, 1, 2, 1, [](EnemyProfile&) {});

        reg("Skeleton", 1, 1, 2, 2, [](EnemyProfile& p) { p.is_skeleton = true; });
        reg("White Skeleton", 1, 1, 2, 2, [](EnemyProfile& p) { p.is_skeleton = true; });
        reg("Skeleton2", 2, 3, 3, 2, [](EnemyProfile& p) { p.is_skeleton = true; });
        reg("Yellow Skeleton", 2, 3, 3, 2, [](EnemyProfile& p) { p.is_skeleton = true; });
        reg("Skeleton3", 3, 4, 4, 2, [](EnemyProfile& p) { p.is_skeleton = true; });
        reg("Black Skeleton", 3, 4, 4, 2, [](EnemyProfile& p) { p.is_skeleton = true; });

        reg("Bat", 1, 1, 2, 2, [](EnemyProfile& p) { p.is_bat_random = true; });
        reg("Blue Bat", 1, 1, 2, 2, [](EnemyProfile& p) { p.is_bat_random = true; });
        reg("Bat2", 1, 2, 3, 1, [](EnemyProfile& p) { p.is_bat_random = true; });
        reg("Red Bat", 1, 2, 3, 1, [](EnemyProfile& p) { p.is_bat_random = true; });

        reg("Monkey", 1, 0, 1, 1, [](EnemyProfile& p) { p.is_monkey = true; });
        reg("Purple Monkey", 1, 0, 1, 1, [](EnemyProfile& p) { p.is_monkey = true; });
        reg("Monkey2", 2, 0, 3, 1, [](EnemyProfile& p) { p.is_monkey = true; });
        reg("White Monkey", 2, 0, 3, 1, [](EnemyProfile& p) { p.is_monkey = true; });

        reg("Ghost", 1, 2, 2, 1, [](EnemyProfile& p) { p.is_ghost = true; });
        reg("Zombie", 1, 2, 1, 2, [](EnemyProfile& p) { p.is_zombie = true; p.uses_primed_exact = true; });
        reg("Wraith", 1, 1, 2, 1, [](EnemyProfile&) {});

        reg("Trapchest", 1, 2, 0, 1, [](EnemyProfile& p) { p.is_mimic = true; });
        reg("Chest Mimic", 1, 2, 0, 1, [](EnemyProfile& p) { p.is_mimic = true; });
        reg("Trapchest2", 1, 3, 0, 1, [](EnemyProfile& p) { p.is_mimic = true; });
        reg("Locked Chest Mimic", 1, 3, 0, 1, [](EnemyProfile& p) { p.is_mimic = true; });

        reg("BatMiniboss", 2, 3, 10, 2, [](EnemyProfile& p) { p.is_boss = true; p.is_bat_random = true; });
        reg("Yellow DireBat", 2, 3, 10, 2, [](EnemyProfile& p) { p.is_boss = true; p.is_bat_random = true; });
        reg("BatMiniboss2", 3, 4, 15, 2, [](EnemyProfile& p) { p.is_boss = true; p.is_bat_random = true; });
        reg("Brown DireBat", 3, 4, 15, 2, [](EnemyProfile& p) { p.is_boss = true; p.is_bat_random = true; });

        reg("Dragon", 4, 4, 10, 2, [](EnemyProfile& p) { p.is_boss = true; p.is_green_dragon = true; });
        reg("Green Dragon", 4, 4, 10, 2, [](EnemyProfile& p) { p.is_boss = true; p.is_green_dragon = true; });
        reg("Dragon2", 6, 6, 20, 2, [](EnemyProfile& p) { p.is_boss = true; p.is_red_dragon = true; });
        reg("Red Dragon", 6, 6, 20, 2, [](EnemyProfile& p) { p.is_boss = true; p.is_red_dragon = true; });

        reg("Minotaur", 3, 4, 10, 1, [](EnemyProfile& p) { p.is_boss = true; p.is_minotaur = true; });
        reg("Light Minotaur", 3, 4, 10, 1, [](EnemyProfile& p) { p.is_boss = true; p.is_minotaur = true; });
        reg("Minotaur2", 5, 5, 15, 1, [](EnemyProfile& p) { p.is_boss = true; p.is_minotaur = true; });
        reg("Dark Minotaur", 5, 5, 15, 1, [](EnemyProfile& p) { p.is_boss = true; p.is_minotaur = true; });

        // Halftime observed stationary signal caster
        reg("VariantA", 2, 0, 2, 99, [](EnemyProfile& p) { p.stationary = true; p.signal_caster = true; });
        reg("PracticeWeaver", 3, 2, 0, 99, [](EnemyProfile& p) { p.stationary = true; p.signal_caster = true; });
    }

    EnemyProfile& get(const std::string& type) {
        auto it = profiles.find(type);
        if (it != profiles.end()) return it->second;
        EnemyProfile p;
        p.type = type;
        p.known_builtin = false;
        std::string k = norm_key(type);
        if (k.find("miniboss") != std::string::npos || k.find("dragon") != std::string::npos ||
            k.find("minotaur") != std::string::npos || k.find("boss") != std::string::npos ||
            k.find("ogre") != std::string::npos || k.find("golem") != std::string::npos ||
            k.find("mommy") != std::string::npos || k.find("banshee") != std::string::npos) {
            p.is_boss = true;
            p.max_hp = 4;
            p.damage = 4;
            p.base_gold = 12;
        }
        if (k.find("shopkeeper") != std::string::npos) {
            p.peaceful = true;
            p.stationary = true;
        }
        return profiles.emplace(type, p).first->second;
    }
};

struct GroundItemMem {
    Pos pos;
    std::string kind;        // COINS, BOMB, WEAPON, ARMOR, SHOVEL, TORCH, FOOD
    std::string item_name;   // native_type or item
    std::string weapon_cat;  // weapon
    int amount = 1;
};

struct ShopItemMem {
    Pos pos;
    GroundItemMem drop;
    int price = 9999;
    std::string currency = "gold";
};

struct ChestMem {
    Pos pos;
    std::string type;
    std::string container_kind; // chest, crate
    bool locked = false;
};

struct TrapMem {
    Pos pos;
    std::string type; // TRAPDOOR, SPIKE, BOMB_TRAP, BOUNCE_*, TRAVEL_RUNE, TEMPO_*, UNKNOWN_TRAP
    std::string direction;
    bool has_learned_delta = false;
    Pos learned_delta{0, 0};
};

struct BombMem {
    Pos pos;
    int fuse = 3; // explodes when fuse decrements to 0
};

struct EnemyInst {
    int uid = 0;
    Pos pos;
    Pos prev_pos;
    std::string type;
    int hp = 1;
    int max_hp = 1;
    Dir facing = DIR_NONE;
    std::string telegraph;
    bool primed = false;
    bool headless = false;
    bool shield = false;
    bool grabbing = false;
    bool frozen = false;
    bool translucent = false;
    bool falling = false;

    int seen_turns = 1;
    bool acted_last_turn = false;
    bool waited_last_turn = false;
    int stationary_close_turns = 0;
    Dir inferred_move_dir = DIR_NONE;
};

struct SignalCell {
    Pos pos;
    bool imminent = false; // true = IMMINENT, false = FORMING
};

struct PlayerState {
    Pos pos{0, 0};
    int hp = 6;
    int max_hp = 6;
    Dir facing = RIGHT;
    std::string weapon = "SHORT_BLADE";
    std::string weapon_item = "WeaponDagger";
    std::string shovel = "ShovelBasic";
    std::string armor;
    std::string food;
    std::string torch;
    int foods = 0;
    int bombs = 1;
    int coins = 0;
    int multiplier = 1;
    bool in_water = false;
    bool obs_invulnerable = false;
    bool throw_prepared = false;
    bool grabbed = false;
    int est_invuln_turns = 2; // decrements BEFORE enemy attacks this turn! >=2 means immune this turn!
};

enum MMKind : uint8_t {
    MM_NONE = 0, MM_FLOOR, MM_WATER, MM_STAIRS, MM_ITEM, MM_CHEST, MM_TRAP, MM_ENEMY, MM_OTHER
};

inline MMKind parse_mm_kind(std::string_view s) {
    if (s == "FLOOR") return MM_FLOOR;
    if (s == "WATER") return MM_WATER;
    if (s == "STAIRS") return MM_STAIRS;
    if (s == "ITEM") return MM_ITEM;
    if (s == "CHEST") return MM_CHEST;
    if (s == "TRAP") return MM_TRAP;
    if (s == "ENEMY") return MM_ENEMY;
    return MM_OTHER;
}

class BotBrain {
    mutable EnemyKnowledgeBase kb;

    int cur_depth = -1;
    int next_enemy_uid = 1;

    std::vector<char> tiles;
    std::vector<uint8_t> visible_now;
    std::vector<uint8_t> minimap_kind;
    std::vector<int> visit_count;
    int known_tile_count = 0;
    int stagnant_turns = 0;

    std::map<Pos, std::vector<GroundItemMem>> items_mem;
    std::map<Pos, ShopItemMem> shop_mem;
    std::map<Pos, ChestMem> chests_mem;
    std::map<Pos, TrapMem> traps_mem;
    std::vector<BombMem> bombs_mem;
    std::vector<EnemyInst> enemies_now;
    std::vector<Pos> silhouettes_now;
    std::vector<SignalCell> signals_now;

    PlayerState player;
    Pos prev_player_pos{0, 0};
    std::string last_action_sent = "WAIT";
    bool armed_trapdoor = false;
    Pos armed_trapdoor_pos{0, 0};
    bool armed_spike = false;
    Pos armed_spike_pos{0, 0};

    std::vector<Pos> recent_positions;
    int turn_id = 0;
    int beat = 1;
    int max_beats = 337;
    bool descending = false;

    void reset_floor(int new_depth) {
        cur_depth = new_depth;
        tiles.assign(GRID_SIZE * GRID_SIZE, '?');
        visible_now.assign(GRID_SIZE * GRID_SIZE, 0);
        minimap_kind.assign(GRID_SIZE * GRID_SIZE, MM_NONE);
        visit_count.assign(GRID_SIZE * GRID_SIZE, 0);
        known_tile_count = 0;
        stagnant_turns = 0;
        items_mem.clear();
        shop_mem.clear();
        chests_mem.clear();
        traps_mem.clear();
        bombs_mem.clear();
        enemies_now.clear();
        silhouettes_now.clear();
        signals_now.clear();
        recent_positions.clear();
        armed_trapdoor = false;
        armed_spike = false;
        player.est_invuln_turns = 2;
        prev_player_pos = {0, 0};
    }

    static GroundItemMem parse_item_obj(Pos p, const JVal& it) {
        GroundItemMem g;
        g.pos = p;
        g.kind = std::string(it.get_str("kind", ""));
        std::string nt(it.get_str("native_type", ""));
        std::string iname(it.get_str("item", ""));
        g.item_name = !nt.empty() ? nt : iname;
        g.weapon_cat = std::string(it.get_str("weapon", ""));
        if (it.has("amount")) {
            g.amount = it.get_int("amount", 1);
        } else if (g.kind == "COINS") {
            g.amount = 3; // small coin pile omitted exact amount (1..10)
        } else {
            g.amount = 1;
        }
        return g;
    }

    void update_state(const JVal& obs) {
        turn_id = obs.get_int("turn_id", 0);
        int d = obs.get_int("depth", 1);
        beat = obs.get_int("beat", 1);
        max_beats = obs.get_int("max_beats", 337);
        descending = obs.get_bool("descending", false);

        bool floor_changed = (d != cur_depth) || (turn_id == 0);
        if (floor_changed) {
            reset_floor(d);
        }

        const JVal* pj = obs.find("player");
        Pos old_p = player.pos;
        if (pj && pj->is_obj()) {
            player.pos = {pj->get_int("x", 0), pj->get_int("y", 0)};
            player.hp = pj->get_int("hp", 6);
            player.max_hp = pj->get_int("max_hp", 6);
            player.facing = parse_dir(pj->get_str("facing", "RIGHT"));
            player.weapon = std::string(pj->get_str("weapon", "SHORT_BLADE"));
            player.weapon_item = std::string(pj->get_str("weapon_item", "WeaponDagger"));
            player.shovel = std::string(pj->get_str("shovel", "ShovelBasic"));
            player.armor = std::string(pj->get_str("armor", ""));
            player.food = std::string(pj->get_str("food", ""));
            player.torch = std::string(pj->get_str("torch", ""));
            player.foods = pj->get_int("foods", player.food.empty() ? 0 : 1);
            player.bombs = pj->get_int("bombs", 0);
            player.coins = pj->get_int("coins", 0);
            player.multiplier = pj->get_int("multiplier", 1);
            player.in_water = pj->get_bool("in_water", false);
            player.obs_invulnerable = pj->get_bool("invulnerable", false);
            player.throw_prepared = pj->get_bool("throw_prepared", false);
            player.grabbed = pj->get_bool("grabbed", false);
        }

        if (!floor_changed) {
            prev_player_pos = old_p;
            player.est_invuln_turns = std::max(0, player.est_invuln_turns - 1);
        } else {
            prev_player_pos = player.pos;
        }

        // Parse last_events first to update invuln, trap arming, damage attribution, explosions
        bool made_progress = false;
        std::set<Pos> melee_attacker_cells;
        for (const auto& ev : obs.get_arr("last_events")) {
            std::string_view kind = ev.get_str("kind", "");
            if (kind == "DEATH" || kind == "PICKUP" || kind == "CHEST_OPENED" || kind == "SHOP_PURCHASE" ||
                kind == "STAIRS_UNLOCKED" || kind == "ARENA_PENALTY_CLEARED") {
                made_progress = true;
            }
            Pos ep{ev.get_int("x", 0), ev.get_int("y", 0)};
            if (kind == "DAMAGE") {
                int amt = ev.get_int("amount", 1);
                player.est_invuln_turns = 2;
                const JVal* sc = ev.find("source_cell");
                std::string stype(ev.get_str("source_type", ""));
                if (sc && sc->is_arr() && sc->arr.size() == 2) {
                    Pos sp{sc->arr[0].as_int(), sc->arr[1].as_int()};
                    melee_attacker_cells.insert(sp);
                    if (!stype.empty()) {
                        auto& prof = kb.get(stype);
                        int ap = classify_armor_power(player.armor);
                        int raw_dmg = (ap > 0) ? (amt + ap) : amt;
                        if (!prof.known_builtin) {
                            prof.damage = std::max(prof.damage, raw_dmg);
                        }
                        int dx = std::abs(ep.x - sp.x);
                        int dy = std::abs(ep.y - sp.y);
                        if (dx == 1 && dy == 1) prof.can_attack_diag = true;
                        if (dx + dy >= 2 && (dx == 0 || dy == 0)) {
                            prof.ranged_reach = std::max(prof.ranged_reach, dx + dy);
                        }
                    }
                }
            } else if (kind == "FOOD_USED") {
                player.est_invuln_turns = std::max(player.est_invuln_turns, 1);
            } else if (kind == "TRAP_ARMED") {
                std::string_view ttype = ev.get_str("type", "");
                if (ttype == "TRAPDOOR") {
                    armed_trapdoor = true;
                    armed_trapdoor_pos = ep;
                } else if (ttype == "SPIKE") {
                    armed_spike = true;
                    armed_spike_pos = ep;
                }
            } else if (kind == "TRAP_TRIGGER") {
                std::string_view ttype = ev.get_str("type", "");
                if (ttype == "TRAPDOOR" && ep == armed_trapdoor_pos) armed_trapdoor = false;
                if (ttype == "SPIKE" && ep == armed_spike_pos) armed_spike = false;
                const JVal* lc = ev.find("landing_cell");
                if (lc && lc->is_arr() && lc->arr.size() == 2) {
                    Pos land{lc->arr[0].as_int(), lc->arr[1].as_int()};
                    auto& tm = traps_mem[ep];
                    tm.pos = ep;
                    if (tm.type.empty()) tm.type = std::string(ttype);
                    tm.has_learned_delta = true;
                    tm.learned_delta = {land.x - ep.x, land.y - ep.y};
                }
            } else if (kind == "TRAP_DESTROYED") {
                traps_mem.erase(ep);
                if (ep == armed_trapdoor_pos) armed_trapdoor = false;
                if (ep == armed_spike_pos) armed_spike = false;
            } else if (kind == "EXPLOSION") {
                for (const auto& cell : ev.get_arr("cells")) {
                    if (cell.is_arr() && cell.arr.size() == 2) {
                        Pos cp{cell.arr[0].as_int(), cell.arr[1].as_int()};
                        traps_mem.erase(cp);
                        items_mem.erase(cp);
                        chests_mem.erase(cp);
                    }
                }
            } else if (kind == "CHEST_OPENED" || kind == "CRATE_BROKEN" || kind == "MIMIC_REVEALED") {
                chests_mem.erase(ep);
            } else if (kind == "SHOP_PURCHASE") {
                shop_mem.erase(ep);
            }
        }

        if (!player.obs_invulnerable) {
            player.est_invuln_turns = 0;
        } else if (player.est_invuln_turns == 0) {
            player.est_invuln_turns = 1; // conservative: assume 1 (will drop to 0 this beat!)
        }
        if (player.pos != armed_trapdoor_pos) armed_trapdoor = false;
        if (player.pos != armed_spike_pos) armed_spike = false;

        // Update tiles
        int prev_known_tiles = known_tile_count;
        for (const auto& tj : obs.get_arr("tiles")) {
            Pos p{tj.get_int("x", 0), tj.get_int("y", 0)};
            std::string_view ts = tj.get_str("tile", ".");
            if (!ts.empty() && in_bounds(p)) {
                if (tiles[gidx(p)] == '?') known_tile_count++;
                tiles[gidx(p)] = ts[0];
            }
        }
        if (known_tile_count > prev_known_tiles || made_progress || floor_changed) {
            stagnant_turns = 0;
        } else {
            stagnant_turns++;
        }
        if (in_bounds(player.pos)) {
            visit_count[gidx(player.pos)]++;
        }

        // Update visible
        std::fill(visible_now.begin(), visible_now.end(), 0);
        for (const auto& vj : obs.get_arr("visible")) {
            if (vj.is_arr() && vj.arr.size() == 2) {
                Pos p{vj.arr[0].as_int(), vj.arr[1].as_int()};
                if (in_bounds(p)) visible_now[gidx(p)] = 1;
            }
        }

        // Update minimap
        std::fill(minimap_kind.begin(), minimap_kind.end(), MM_NONE);
        for (const auto& mj : obs.get_arr("minimap")) {
            Pos p{mj.get_int("x", 0), mj.get_int("y", 0)};
            if (in_bounds(p)) {
                minimap_kind[gidx(p)] = parse_mm_kind(mj.get_str("kind", ""));
            }
        }

        // Helper: a cell very close to player and visible is guaranteed lit by runner's radial light!
        int torch_lvl = classify_torch_level(player.torch);
        int guaranteed_lit_r2 = (torch_lvl >= 2) ? 16 : ((torch_lvl == 1) ? 9 : 5);
        auto is_guaranteed_lit = [&](Pos p) {
            return in_bounds(p) && visible_now[gidx(p)] && dist_sq(p, player.pos) <= guaranteed_lit_r2;
        };

        // Prune stale remembered items/chests/shops on guaranteed-lit cells or via minimap
        for (auto it = items_mem.begin(); it != items_mem.end();) {
            Pos p = it->first;
            uint8_t mk = in_bounds(p) ? minimap_kind[gidx(p)] : static_cast<uint8_t>(MM_NONE);
            if (is_guaranteed_lit(p) || p == player.pos || (mk == MM_FLOOR || mk == MM_WATER || mk == MM_STAIRS)) {
                it = items_mem.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = shop_mem.begin(); it != shop_mem.end();) {
            Pos p = it->first;
            if (is_guaranteed_lit(p) || p == player.pos) {
                it = shop_mem.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = chests_mem.begin(); it != chests_mem.end();) {
            Pos p = it->first;
            uint8_t mk = in_bounds(p) ? minimap_kind[gidx(p)] : static_cast<uint8_t>(MM_NONE);
            if (is_guaranteed_lit(p) || mk == MM_FLOOR || mk == MM_ITEM) {
                it = chests_mem.erase(it);
            } else {
                ++it;
            }
        }

        // Insert current visible ground_items, shop_stock, chests, traps
        std::map<Pos, std::vector<GroundItemMem>> fresh_items;
        for (const auto& ij : obs.get_arr("ground_items")) {
            Pos p{ij.get_int("x", 0), ij.get_int("y", 0)};
            fresh_items[p].push_back(parse_item_obj(p, ij));
        }
        for (auto& kv : fresh_items) {
            items_mem[kv.first] = std::move(kv.second);
        }

        for (const auto& sj : obs.get_arr("shop_stock")) {
            Pos p{sj.get_int("x", 0), sj.get_int("y", 0)};
            ShopItemMem sm;
            sm.pos = p;
            const JVal* dj = sj.find("drop");
            if (dj && dj->is_obj()) sm.drop = parse_item_obj(p, *dj);
            sm.price = sj.get_int("price", 9999);
            sm.currency = std::string(sj.get_str("currency", "gold"));
            shop_mem[p] = sm;
        }

        for (const auto& cj : obs.get_arr("chests")) {
            Pos p{cj.get_int("x", 0), cj.get_int("y", 0)};
            ChestMem cm;
            cm.pos = p;
            cm.type = std::string(cj.get_str("type", "ChestRed"));
            cm.container_kind = std::string(cj.get_str("container_kind", "chest"));
            cm.locked = cj.get_bool("locked", false);
            chests_mem[p] = cm;
        }

        for (const auto& trj : obs.get_arr("traps")) {
            Pos p{trj.get_int("x", 0), trj.get_int("y", 0)};
            auto& tm = traps_mem[p];
            tm.pos = p;
            tm.type = std::string(trj.get_str("type", "UNKNOWN_TRAP"));
            tm.direction = std::string(trj.get_str("direction", ""));
        }

        // Update bombs tracking
        std::vector<BombMem> next_bombs;
        if (!floor_changed) {
            for (auto b : bombs_mem) {
                b.fuse -= 1;
                if (b.fuse > 0) next_bombs.push_back(b);
            }
            if (last_action_sent == "USE_BOMB") {
                bool found = false;
                for (const auto& b : next_bombs) if (b.pos == prev_player_pos) found = true;
                if (!found) next_bombs.push_back({prev_player_pos, 3});
            }
        }
        for (const auto& bj : obs.get_arr("active_bombs")) {
            Pos bp{bj.get_int("x", 0), bj.get_int("y", 0)};
            bool known = false;
            for (const auto& b : next_bombs) {
                if (b.pos == bp) { known = true; break; }
            }
            if (!known) {
                // Newly seen bomb (e.g. from bomb trap): conservatively assume fuse 2 (or 3 if trap just triggered)
                int f = 2;
                for (const auto& ev : obs.get_arr("last_events")) {
                    if (ev.get_str("kind", "") == "BOMB_PLACED" && ev.get_int("x", -999) == bp.x && ev.get_int("y", -999) == bp.y) {
                        f = 3;
                    }
                }
                next_bombs.push_back({bp, f});
            }
        }
        bombs_mem = std::move(next_bombs);

        // Parse signals
        signals_now.clear();
        for (const auto& sig : obs.get_arr("signals")) {
            Pos sp{sig.get_int("x", 0), sig.get_int("y", 0)};
            std::string_view stg = sig.get_str("stage", "");
            if (stg == "IMMINENT" || stg == "FORMING") {
                signals_now.push_back({sp, stg == "IMMINENT"});
            }
        }

        // Parse silhouettes
        silhouettes_now.clear();
        for (const auto& sil : obs.get_arr("silhouettes")) {
            silhouettes_now.push_back({sil.get_int("x", 0), sil.get_int("y", 0)});
        }

        // Match & update enemies
        std::vector<EnemyInst> prev_enemies = std::move(enemies_now);
        enemies_now.clear();
        std::vector<bool> prev_used(prev_enemies.size(), false);

        for (const auto& ej : obs.get_arr("enemies")) {
            EnemyInst cur;
            cur.pos = {ej.get_int("x", 0), ej.get_int("y", 0)};
            cur.type = std::string(ej.get_str("type", "UnknownEnemy"));
            auto& prof = kb.get(cur.type);
            if (ej.has("max_hp")) {
                cur.max_hp = ej.get_int("max_hp", prof.max_hp);
                prof.max_hp = std::max(prof.max_hp, cur.max_hp);
            } else {
                cur.max_hp = prof.max_hp;
            }
            cur.hp = ej.has("hp") ? ej.get_int("hp", cur.max_hp) : cur.max_hp;
            cur.facing = parse_dir(ej.get_str("facing", ""));
            cur.telegraph = std::string(ej.get_str("telegraph", ""));
            if (cur.telegraph == "FORMING" || cur.telegraph == "IMMINENT") {
                prof.signal_caster = true;
            }
            cur.primed = ej.get_bool("primed", false);
            cur.headless = ej.get_bool("headless", false);
            cur.shield = ej.get_bool("shield", false);
            cur.grabbing = ej.get_bool("grabbing", false);
            cur.frozen = ej.get_bool("frozen", false);
            cur.translucent = ej.get_bool("translucent", false);
            cur.falling = ej.get_bool("falling", false);

            // Find best match in prev_enemies
            int best_idx = -1;
            int best_d = 99;
            for (size_t i = 0; i < prev_enemies.size(); ++i) {
                if (prev_used[i] || prev_enemies[i].type != cur.type) continue;
                int d_m = manhattan(prev_enemies[i].pos, cur.pos);
                if (d_m <= 3 && d_m < best_d) {
                    best_d = d_m;
                    best_idx = static_cast<int>(i);
                }
            }
            if (best_idx >= 0) {
                prev_used[best_idx] = true;
                const auto& old = prev_enemies[best_idx];
                cur.uid = old.uid;
                cur.prev_pos = old.pos;
                cur.seen_turns = old.seen_turns + 1;
                bool moved = (cur.pos != old.pos);
                bool attacked = melee_attacker_cells.count(old.pos) > 0 ||
                                (old.telegraph == "FIRE" && cur.telegraph != "FIRE");
                cur.acted_last_turn = moved || attacked;
                cur.waited_last_turn = !cur.acted_last_turn;

                // Online shield detection: if player moved toward this enemy from its facing direction and dealt 0 damage while shield stayed up!
                if (!moved && old.shield && cur.shield && cur.hp == old.hp && old.facing != DIR_NONE &&
                    step_pos(old.pos, old.facing) == prev_player_pos) {
                    for (int dir = 0; dir < 4; ++dir) {
                        if (last_action_sent == MOVE_ACTIONS[dir] && step_pos(prev_player_pos, dir) == old.pos) {
                            prof.front_shield = true;
                        }
                    }
                }

                if (moved) {
                    prof.observed_moves++;
                    int dx = cur.pos.x - old.pos.x;
                    int dy = cur.pos.y - old.pos.y;
                    if (std::abs(dx) == 1 && std::abs(dy) == 1) prof.can_move_diag = true;
                    if ((dx == 0 || dy == 0) && std::abs(dx) + std::abs(dy) == 2) prof.step_len = 2;
                    for (int dir = 0; dir < 4; ++dir) {
                        if (DX[dir] == dx && DY[dir] == dy) cur.inferred_move_dir = static_cast<Dir>(dir);
                    }
                    cur.stationary_close_turns = 0;
                } else {
                    if (dist_sq(cur.pos, prev_player_pos) <= 9) {
                        prof.observed_waits++;
                        cur.stationary_close_turns = old.stationary_close_turns + 1;
                    } else {
                        cur.stationary_close_turns = old.stationary_close_turns;
                    }
                    // For Slime2 moving up/down, if it didn't move last turn, next move reverses old move dir!
                    if (prof.is_slime2 && old.inferred_move_dir != DIR_NONE) {
                        if (old.inferred_move_dir == UP) cur.inferred_move_dir = DOWN;
                        else if (old.inferred_move_dir == DOWN) cur.inferred_move_dir = UP;
                    } else {
                        cur.inferred_move_dir = old.inferred_move_dir;
                    }
                }
            } else {
                cur.uid = next_enemy_uid++;
                cur.prev_pos = cur.pos;
                cur.seen_turns = 1;
            }
            enemies_now.push_back(std::move(cur));
        }

        // Track recent positions for oscillation breaking
        recent_positions.push_back(player.pos);
        if (recent_positions.size() > 16) {
            recent_positions.erase(recent_positions.begin());
        }
    }

    // Resolve bounce vector if known; returns (0,0) if unknown
    Pos get_bounce_delta(const TrapMem& tm, Pos from, Pos trap_pos) const {
        if (tm.has_learned_delta) return tm.learned_delta;
        std::string dir_s = tm.direction;
        if (dir_s.empty() && tm.type.starts_with("BOUNCE_")) {
            dir_s = tm.type.substr(7);
        }
        if (dir_s == "UP") return {0, -1};
        if (dir_s == "DOWN") return {0, 1};
        if (dir_s == "LEFT") return {-1, 0};
        if (dir_s == "RIGHT") return {1, 0};
        if (dir_s == "UP_LEFT") return {-1, -1};
        if (dir_s == "UP_RIGHT") return {1, -1};
        if (dir_s == "DOWN_LEFT") return {-1, 1};
        if (dir_s == "DOWN_RIGHT") return {1, 1};
        if (dir_s == "ANY") return {trap_pos.x - from.x, trap_pos.y - from.y};
        return {0, 0};
    }

    // Determine whether an enemy will act on THIS beat:
    // 0 = definitely NOT acting, 1 = uncertain / maybe acting, 2 = definitely acting
    int enemy_act_certainty(const EnemyInst& e) {
        const auto& prof = kb.get(e.type);
        if (prof.peaceful || prof.stationary || e.falling || e.frozen || e.grabbing) return 0;
        if (e.translucent && prof.is_ghost) return 0;
        if (prof.is_minotaur && e.telegraph == "STUNNED") return 0;
        if (prof.is_red_dragon && e.telegraph == "FIRE" && e.primed) return 2;
        if (prof.uses_primed_exact) return e.primed ? 2 : 0;
        if (prof.is_skeleton) {
            if (e.headless) return 2;
            if (e.primed) return 2;
            if (e.seen_turns >= 2) return 0;
            return 1;
        }
        if (prof.interval == 2) {
            if (e.seen_turns >= 2) {
                if (e.acted_last_turn) return 0;
                if (e.waited_last_turn && dist_sq(e.pos, player.pos) <= (prof.is_boss ? 49 : 16)) return 2;
            }
            return 1;
        }
        if (!prof.known_builtin) {
            if (e.telegraph == "STUNNED") return 0;
            if (e.stationary_close_turns >= 3 && prof.observed_moves == 0) return 0; // stationary turret / signal caster!
            if (e.primed || (!e.telegraph.empty() && e.telegraph != "FORMING" && e.telegraph != "IMMINENT")) return 2;
            if (prof.observed_moves == 0 && prof.observed_waits >= 4) return 0;
            return 1;
        }
        return 2;
    }

    // Check if an item on ground or shop is desirable to pick up / buy
    int evaluate_item_gain(const GroundItemMem& it, bool is_shop, int price) const {
        WeaponInfo cur_w = classify_weapon(player.weapon, player.weapon_item);
        int cur_armor = classify_armor_power(player.armor);
        int cur_shovel = classify_shovel_power(player.shovel);
        int cur_torch = classify_torch_level(player.torch);
        int cur_food = classify_food_heal(player.food);

        if (it.kind == "COINS") {
            return it.amount * 10;
        }
        if (it.kind == "BOMB") {
            int val = (player.bombs == 0) ? 90 : (player.bombs < 3 ? 45 : 20);
            if (is_shop) {
                if (player.bombs >= 2 || player.coins - price < 40) return -1;
                return val - price;
            }
            return val;
        }
        if (it.kind == "FOOD") {
            int h = classify_food_heal(it.item_name);
            int missing = player.max_hp - player.hp;
            if (cur_food > 0 && missing == 0) {
                if (h > cur_food && !is_shop) return (h - cur_food) * 12;
                return -1; // already carrying food at full HP
            }
            int val = 0;
            if (cur_food == 0) {
                val = (missing >= 2) ? 140 : 85;
                val += h * 10;
            } else if (missing >= 2) {
                val = 90 + h * 8;
            }
            if (is_shop) {
                if (val <= 0) return -1;
                if (cur_food > 0 && missing < 2) return -1;
                if (missing == 0 && cur_food == 0 && player.coins < price + 50 && cur_depth < 3) {
                    // Save money for weapon/armor unless rich or on depth 2/3
                    if (cur_w.score < 45 && player.coins < price + 40) return -1;
                }
                return std::max(10, val - price);
            }
            return val;
        }
        if (it.kind == "WEAPON") {
            WeaponInfo nw = classify_weapon(it.weapon_cat, it.item_name);
            int diff = nw.score - cur_w.score;
            if (diff <= 0) return is_shop ? -1 : -200; // negative means WORSE weapon (avoid stepping on it!)
            int val = diff * 3;
            if (is_shop) {
                if (diff < 15) return -1;
                return std::max(15, val - price / 2);
            }
            return val + 40;
        }
        if (it.kind == "ARMOR") {
            int na = classify_armor_power(it.item_name);
            if (na <= cur_armor) return is_shop ? -1 : (na < cur_armor ? -200 : -5);
            int val = (na - cur_armor) * 110;
            if (is_shop) return std::max(20, val - price / 2);
            return val;
        }
        if (it.kind == "SHOVEL") {
            int ns = classify_shovel_power(it.item_name);
            if (ns <= cur_shovel) return is_shop ? -1 : (ns < cur_shovel ? -150 : -5);
            int val = (ns - cur_shovel) * 60;
            if (is_shop) return (player.coins >= price + 50) ? 20 : -1;
            return val;
        }
        if (it.kind == "TORCH") {
            int nt = classify_torch_level(it.item_name);
            if (nt <= cur_torch) return is_shop ? -1 : (nt < cur_torch ? -120 : -5);
            int val = (nt - cur_torch) * 45;
            if (is_shop) {
                if (price <= 15 && cur_torch == 0) return 55;
                if (cur_torch == 0 && player.coins >= price + 60) return 25;
                return -1;
            }
            return val;
        }
        return -1;
    }

    bool cell_has_downgrade_item(Pos p) const {
        auto it = items_mem.find(p);
        if (it == items_mem.end()) return false;
        for (const auto& g : it->second) {
            if (g.kind != "COINS" && g.kind != "BOMB" && g.kind != "FOOD") {
                if (evaluate_item_gain(g, false, 0) <= -100) return true;
            }
        }
        return false;
    }

    bool cell_has_unaffordable_shop(Pos p) const {
        auto it = shop_mem.find(p);
        if (it == shop_mem.end()) return false;
        if (it->second.currency != "gold") return true;
        return player.coins < it->second.price;
    }

    bool cell_has_unwanted_shop(Pos p) const {
        auto it = shop_mem.find(p);
        if (it == shop_mem.end()) return false;
        if (it->second.currency != "gold" || player.coins < it->second.price) return true;
        return evaluate_item_gain(it->second.drop, true, it->second.price) <= 0;
    }

    // Multi-source weighted Dijkstra over the grid!
    // Returns dist array (scaled by 10 for fractional precision) from every cell TO the nearest goal!
    // Actually running reverse or forward Dijkstra?
    // Because of directional bounce plates, forward Dijkstra from `start` (or evaluating from candidate next cells)
    // is super fast: 40x43 = 1720 cells -> forward Dijkstra from player's neighborhood takes ~0.03 ms!
    // Even better: run ONE forward Dijkstra from each candidate cell? No, 5 forward Dijkstras take 0.15 ms total!
    // Or run reverse Dijkstra on non-bounce edges and handle bounces directly!
    // Wait: 5 forward Dijkstras on active bounding box (typically 45x45 = 2025 cells) is literally 10,000 ops = 0.08 ms!
    // Let's make `compute_goal_map()` mark goal values/rewards on cells, and run a fast bounded Dijkstra!

    struct BBox {
        int min_x = -2, max_x = 2, min_y = -2, max_y = 2;
    };

    BBox get_known_bbox() const {
        BBox b{player.pos.x - 2, player.pos.x + 2, player.pos.y - 2, player.pos.y + 2};
        for (int y = -110; y <= 110; ++y) {
            for (int x = -110; x <= 110; ++x) {
                Pos p{x, y};
                if (tiles[gidx(p)] != '?') {
                    b.min_x = std::min(b.min_x, x - 1);
                    b.max_x = std::max(b.max_x, x + 1);
                    b.min_y = std::min(b.min_y, y - 1);
                    b.max_y = std::max(b.max_y, y + 1);
                }
            }
        }
        b.min_x = std::max(b.min_x, -120);
        b.max_x = std::min(b.max_x, 120);
        b.min_y = std::max(b.min_y, -120);
        b.max_y = std::min(b.max_y, 120);
        return b;
    }

    // Step transition on static terrain (ignoring combat, used for global navigation)
    bool nav_step(Pos u, int dir, int shovel_pow, bool allow_trapdoor, Pos& v_out, int& step_cost) const {
        Pos first = step_pos(u, dir);
        if (!in_bounds(first)) return false;
        char t = tiles[gidx(first)];
        if (t == '?' || t == '#' || t == 'k') return false;

        // Check peaceful shopkeeper blocking
        for (const auto& e : enemies_now) {
            if (e.pos == first && kb.get(e.type).peaceful) return false;
        }

        // Check chests / crates
        auto cit = chests_mem.find(first);
        if (cit != chests_mem.end()) {
            if (cit->second.container_kind == "crate") return false;
            // Normal chest: takes 1 beat to open + 1 beat to step
            v_out = first;
            step_cost = 22;
            return true;
        }

        if (t == '+' || t == '=') {
            v_out = first;
            step_cost = 20; // 1 beat open + 1 beat step
            return true;
        }

        if (!is_walkable_tile(t)) {
            int hard = tile_dig_hardness(t);
            if (shovel_pow >= hard) {
                v_out = first;
                step_cost = (t == 'd') ? 24 : 28; // prefer walking over digging unless digging saves steps or opens frontier
                return true;
            }
            return false;
        }

        if (cell_has_unaffordable_shop(first)) return false;

        step_cost = 10;
        if (t == '~' || t == 'w') step_cost = 22; // water takes an extra beat to exit!
        if (cell_has_downgrade_item(first)) step_cost += 80;
        if (cell_has_unwanted_shop(first)) step_cost += 120;

        // Check traps on `first`
        auto trit = traps_mem.find(first);
        if (trit != traps_mem.end()) {
            const auto& tm = trit->second;
            if (tm.type == "TRAPDOOR") {
                if (!allow_trapdoor) return false;
                step_cost += 5000;
            } else if (tm.type == "SPIKE") {
                if (!allow_trapdoor) return false;
                step_cost += 800;
            } else if (tm.type == "BOMB_TRAP") {
                step_cost += 160;
            } else if (tm.type == "TRAVEL_RUNE" || tm.type == "UNKNOWN_TRAP") {
                step_cost += 140;
            } else if (tm.type.starts_with("BOUNCE")) {
                Pos delta = get_bounce_delta(tm, u, first);
                if (delta.x != 0 || delta.y != 0) {
                    Pos land{first.x + delta.x, first.y + delta.y};
                    if (in_bounds(land) && is_walkable_tile(tiles[gidx(land)]) &&
                        chests_mem.find(land) == chests_mem.end() && !cell_has_unaffordable_shop(land)) {
                        if (land == u) return false; // bounces straight back to origin!
                        auto ltr = traps_mem.find(land);
                        if (ltr != traps_mem.end()) {
                            if (ltr->second.type == "TRAPDOOR" && !allow_trapdoor) return false;
                            if (ltr->second.type == "SPIKE" && !allow_trapdoor) return false;
                        }
                        v_out = land;
                        step_cost = 12;
                        return true;
                    }
                } else {
                    step_cost += 90; // rotating or unknown bounce
                }
            }
        }

        v_out = first;
        return true;
    }

    struct NavField {
        std::vector<int> dist_from_player;
        std::vector<int> dist_to_goal;
        Pos open_stairs{999, 999};
        Pos locked_stairs{999, 999};
        bool has_open_stairs = false;
        bool has_locked_stairs = false;
        bool goal_exists = false;
        bool trapdoor_blocks_stairs = false;
        Pos blocking_trapdoor{999, 999};
        bool trapped_in_prison = false;
    };

    NavField build_navigation() {
        NavField nf;
        nf.dist_from_player.assign(GRID_SIZE * GRID_SIZE, INF);
        nf.dist_to_goal.assign(GRID_SIZE * GRID_SIZE, INF);

        BBox bb = get_known_bbox();
        int shovel_pow = classify_shovel_power(player.shovel);

        for (int y = bb.min_y; y <= bb.max_y; ++y) {
            for (int x = bb.min_x; x <= bb.max_x; ++x) {
                Pos p{x, y};
                char t = tiles[gidx(p)];
                if (t == '>') { nf.has_open_stairs = true; nf.open_stairs = p; }
                else if (t == '<') { nf.has_locked_stairs = true; nf.locked_stairs = p; }
            }
        }

        // Forward Dijkstra from player.pos (without stepping on trapdoors)
        using PQN = std::pair<int, Pos>;
        std::priority_queue<PQN, std::vector<PQN>, std::greater<PQN>> pq;
        nf.dist_from_player[gidx(player.pos)] = 0;
        pq.push({0, player.pos});

        while (!pq.empty()) {
            auto [d, u] = pq.top();
            pq.pop();
            if (d != nf.dist_from_player[gidx(u)]) continue;
            for (int dir = 0; dir < 4; ++dir) {
                Pos v;
                int c = 0;
                if (nav_step(u, dir, shovel_pow, false, v, c)) {
                    if (v.x < bb.min_x || v.x > bb.max_x || v.y < bb.min_y || v.y > bb.max_y) continue;
                    int nd = d + c;
                    if (nd < nf.dist_from_player[gidx(v)]) {
                        nf.dist_from_player[gidx(v)] = nd;
                        pq.push({nd, v});
                    }
                }
            }
        }

        // Detect 0-outdegree trap prisons (like floor-b's 4 inward bounce plates around cheese!)
        auto is_inescapable_prison = [&](Pos p) -> bool {
            if (!in_bounds(p) || tiles[gidx(p)] == '>') return false;
            for (int dir = 0; dir < 4; ++dir) {
                Pos v;
                int c = 0;
                if (nav_step(p, dir, shovel_pow, false, v, c) && v != p) {
                    return false;
                }
            }
            return true;
        };
        nf.trapped_in_prison = is_inescapable_prison(player.pos);
        int rem_beats = max_beats - beat;
        int stairs_steps = nf.has_open_stairs ? (nf.dist_from_player[gidx(nf.open_stairs)] / 10) : 9999;

        bool is_fists = (classify_weapon(player.weapon, player.weapon_item).pattern == WeaponPattern::FISTS);
        bool rush_stairs = nf.has_open_stairs && (cur_depth == 3 || rem_beats <= stairs_steps + 75 || (player.hp <= 2 && player.foods == 0));
        bool urgent_find_stairs = (!nf.has_open_stairs && !nf.has_locked_stairs && rem_beats <= 55);
        bool break_stagnation = (stagnant_turns >= 18);

        std::vector<std::pair<Pos, int>> goals; // (cell, base_cost_offset in 1/10th steps; lower is better)

        if (is_fists) {
            for (const auto& [p, vec] : items_mem) {
                if (nf.dist_from_player[gidx(p)] >= INF) continue;
                for (const auto& it : vec) {
                    if (it.kind == "WEAPON" && classify_weapon(it.weapon_cat, it.item_name).score > 0) {
                        goals.push_back({p, 0});
                    }
                }
            }
            for (const auto& [p, sm] : shop_mem) {
                if (nf.dist_from_player[gidx(p)] >= INF) continue;
                if (sm.currency == "gold" && player.coins >= sm.price && sm.drop.kind == "WEAPON") {
                    goals.push_back({p, 10});
                }
            }
        }

        if (goals.empty() && rush_stairs && nf.dist_from_player[gidx(nf.open_stairs)] < INF) {
            goals.push_back({nf.open_stairs, 0});
            if (rem_beats > stairs_steps + 15) {
                for (const auto& [p, vec] : items_mem) {
                    if (manhattan(p, player.pos) <= 2 && nf.dist_from_player[gidx(p)] <= 20) {
                        for (const auto& it : vec) {
                            if (it.kind == "COINS") goals.push_back({p, 5});
                        }
                    }
                }
            }
        }

        if (goals.empty() && urgent_find_stairs) {
            // Short beat budget (e.g. cues or late floor): prioritize walk frontiers strictly to find stairs fast!
            for (int y = bb.min_y; y <= bb.max_y; ++y) {
                for (int x = bb.min_x; x <= bb.max_x; ++x) {
                    Pos p{x, y};
                    if (nf.dist_from_player[gidx(p)] >= INF) continue;
                    char t = tiles[gidx(p)];
                    if (!is_walkable_tile(t) && t != '+' && t != '=') continue;
                    int unk_cnt = 0;
                    for (int dir = 0; dir < 4; ++dir) {
                        Pos q = step_pos(p, dir);
                        if (in_bounds(q) && tiles[gidx(q)] == '?') unk_cnt++;
                    }
                    if (unk_cnt > 0) {
                        goals.push_back({p, std::max(0, 30 - unk_cnt * 8)});
                    }
                }
            }
        }

        if (goals.empty()) {
            // Valuable items & affordable shop upgrades (skip minor coin distractions if stagnating!)
            for (const auto& [p, vec] : items_mem) {
                if (nf.dist_from_player[gidx(p)] >= INF || is_inescapable_prison(p)) continue;
                int best_g = -999;
                bool only_coins = true;
                for (const auto& it : vec) {
                    if (it.kind != "COINS") only_coins = false;
                    best_g = std::max(best_g, evaluate_item_gain(it, false, 0));
                }
                if (break_stagnation && only_coins && manhattan(p, player.pos) > 3) continue;
                if (best_g > 0) {
                    int offset = std::max(0, 180 - best_g);
                    goals.push_back({p, offset});
                }
            }
            for (const auto& [p, sm] : shop_mem) {
                if (nf.dist_from_player[gidx(p)] >= INF) continue;
                if (sm.currency == "gold" && player.coins >= sm.price) {
                    int gain = evaluate_item_gain(sm.drop, true, sm.price);
                    if (gain > 0) {
                        int offset = std::max(0, 160 - gain * 2);
                        goals.push_back({p, offset});
                    }
                }
            }
            // Regular chests (free items!)
            if (!break_stagnation) {
                for (const auto& [p, cm] : chests_mem) {
                    if (cm.container_kind == "chest" && !cm.locked && nf.dist_from_player[gidx(p)] < INF) {
                        int offset = (cm.type == "ChestRed" && player.hp <= 2) ? 260 : 120;
                        goals.push_back({p, offset});
                    }
                }
            }

            // If open stairs already available on depth 1 or 2:
            if (nf.has_open_stairs && nf.dist_from_player[gidx(nf.open_stairs)] < INF) {
                int farm_budget = (rem_beats > 130 && player.hp >= 4 && !break_stagnation) ? 135 : 40;
                goals.push_back({nf.open_stairs, farm_budget});
            }

            // If stairs are NOT open yet (locked `<` or unseen):
            if (!nf.has_open_stairs) {
                // First gather frontiers!
                std::vector<std::pair<Pos, int>> walk_frontiers;
                std::vector<Pos> dig_frontiers;
                std::vector<Pos> hard_wall_frontiers;
                for (int y = bb.min_y; y <= bb.max_y; ++y) {
                    for (int x = bb.min_x; x <= bb.max_x; ++x) {
                        Pos p{x, y};
                        char t = tiles[gidx(p)];
                        int unk_cnt = 0;
                        for (int dir = 0; dir < 4; ++dir) {
                            Pos q = step_pos(p, dir);
                            if (in_bounds(q) && tiles[gidx(q)] == '?') unk_cnt++;
                        }
                        if (unk_cnt == 0) continue;
                        if (nf.dist_from_player[gidx(p)] < INF) {
                            if (is_walkable_tile(t) || t == '+' || t == '=') {
                                walk_frontiers.push_back({p, unk_cnt});
                            } else if (tile_dig_hardness(t) <= shovel_pow) {
                                dig_frontiers.push_back(p);
                            }
                        } else if (tile_dig_hardness(t) <= 4) {
                            for (int dir = 0; dir < 4; ++dir) {
                                Pos adj = step_pos(p, dir);
                                if (in_bounds(adj) && nf.dist_from_player[gidx(adj)] < INF) {
                                    hard_wall_frontiers.push_back(adj);
                                    break;
                                }
                            }
                        }
                    }
                }

                bool map_fully_explored = walk_frontiers.empty() && dig_frontiers.empty();

                // 1) Hunt confirmed Bosses (and unknown non-stationary enemies ONLY when stairs are known locked `<` or map is explored!)
                for (const auto& e : enemies_now) {
                    if (e.falling) continue;
                    const auto& prof = kb.get(e.type);
                    if (prof.peaceful) continue;
                    bool hunt_as_guard = prof.is_boss ||
                        (!prof.known_builtin && !prof.signal_caster && (nf.has_locked_stairs || map_fully_explored)) ||
                        (map_fully_explored && nf.has_locked_stairs);
                    if (hunt_as_guard) {
                        for (int dir = 0; dir < 4; ++dir) {
                            Pos adj = step_pos(e.pos, dir);
                            if (in_bounds(adj) && nf.dist_from_player[gidx(adj)] < INF) {
                                goals.push_back({adj, 40});
                            }
                        }
                    }
                }

                // 2) Explore walk-accessible frontiers & diggable frontiers
                int wf_base = break_stagnation ? 35 : 95;
                for (auto [fp, unk_cnt] : walk_frontiers) {
                    goals.push_back({fp, std::max(10, wf_base - unk_cnt * 6)});
                }
                int dig_base = walk_frontiers.empty() ? (break_stagnation ? 45 : 105) : (break_stagnation ? 95 : 210);
                for (Pos fp : dig_frontiers) {
                    goals.push_back({fp, dig_base});
                }

                // 3) If map has no soft frontiers left, hunt minimap ENEMY markers & remaining enemies (or bomb hard walls!)
                if (!break_stagnation || map_fully_explored) {
                    int mm_cost = map_fully_explored ? 60 : 185;
                    for (int y = bb.min_y; y <= bb.max_y; ++y) {
                        for (int x = bb.min_x; x <= bb.max_x; ++x) {
                            Pos p{x, y};
                            if (minimap_kind[gidx(p)] == MM_ENEMY && nf.dist_from_player[gidx(p)] < INF) {
                                goals.push_back({p, mm_cost});
                            }
                        }
                    }
                    for (const auto& e : enemies_now) {
                        const auto& prof = kb.get(e.type);
                        if (prof.peaceful || e.falling) continue;
                        if (break_stagnation && !map_fully_explored) continue;
                        int e_cost = map_fully_explored ? 70 : 215;
                        for (int dir = 0; dir < 4; ++dir) {
                            Pos adj = step_pos(e.pos, dir);
                            if (in_bounds(adj) && nf.dist_from_player[gidx(adj)] < INF) {
                                goals.push_back({adj, e_cost});
                            }
                        }
                    }
                }

                // 4) If completely walled in by stone/catacomb walls with unknown area behind, use bomb to breach!
                if (map_fully_explored && goals.empty() && player.bombs > 0 && !hard_wall_frontiers.empty()) {
                    for (Pos hp : hard_wall_frontiers) {
                        goals.push_back({hp, 50});
                    }
                    nf.trapped_in_prison = true;
                }
            }
        }

        // Check if TRAPDOOR blocks open stairs OR blocks the ONLY remaining exploration/loot when we are completely walled in!
        bool check_td_block = (nf.has_open_stairs && nf.dist_from_player[gidx(nf.open_stairs)] >= INF) || goals.empty();
        if (check_td_block && player.bombs > 0) {
            std::vector<int> tmp_d(GRID_SIZE * GRID_SIZE, INF);
            tmp_d[gidx(player.pos)] = 0;
            pq.push({0, player.pos});
            while (!pq.empty()) {
                auto [d, u] = pq.top();
                pq.pop();
                if (d != tmp_d[gidx(u)]) continue;
                for (int dir = 0; dir < 4; ++dir) {
                    Pos v;
                    int c = 0;
                    if (nav_step(u, dir, shovel_pow, true, v, c)) {
                        if (v.x < bb.min_x || v.x > bb.max_x || v.y < bb.min_y || v.y > bb.max_y) continue;
                        int nd = d + c;
                        if (nd < tmp_d[gidx(v)]) {
                            tmp_d[gidx(v)] = nd;
                            pq.push({nd, v});
                        }
                    }
                }
            }
            bool unlocks_value = (nf.has_open_stairs && tmp_d[gidx(nf.open_stairs)] < INF);
            if (!unlocks_value && goals.empty()) {
                for (int y = bb.min_y; y <= bb.max_y && !unlocks_value; ++y) {
                    for (int x = bb.min_x; x <= bb.max_x; ++x) {
                        Pos p{x, y};
                        if (tmp_d[gidx(p)] >= INF) continue;
                        for (int dir = 0; dir < 4; ++dir) {
                            Pos q = step_pos(p, dir);
                            if (in_bounds(q) && tiles[gidx(q)] == '?') { unlocks_value = true; break; }
                        }
                    }
                }
            }
            if (unlocks_value) {
                for (const auto& [tp, tm] : traps_mem) {
                    if (tm.type == "TRAPDOOR") {
                        for (int dir = 0; dir < 4; ++dir) {
                            Pos adj = step_pos(tp, dir);
                            if (in_bounds(adj) && nf.dist_from_player[gidx(adj)] < INF) {
                                nf.trapdoor_blocks_stairs = true;
                                nf.blocking_trapdoor = tp;
                                goals.push_back({adj, 0});
                                break;
                            }
                        }
                    }
                }
            }
        }

        if (goals.empty()) return nf;
        nf.goal_exists = true;

        // Build reverse adjacency list inside `bb` so a SINGLE reverse Dijkstra computes exact
        // `dist_to_goal[u]` for ALL cells `u` (including bounce plates, water, doors, digging)!
        struct RevEdge { Pos u; int cost; };
        int bw = bb.max_x - bb.min_x + 1;
        int bh = bb.max_y - bb.min_y + 1;
        auto lidx = [&](Pos p) { return (p.y - bb.min_y) * bw + (p.x - bb.min_x); };
        std::vector<std::vector<RevEdge>> rev_adj(bw * bh);

        for (int y = bb.min_y; y <= bb.max_y; ++y) {
            for (int x = bb.min_x; x <= bb.max_x; ++x) {
                Pos u{x, y};
                if (tiles[gidx(u)] == '?' || tiles[gidx(u)] == '#') continue;
                for (int dir = 0; dir < 4; ++dir) {
                    Pos v;
                    int c = 0;
                    if (nav_step(u, dir, shovel_pow, false, v, c)) {
                        if (v.x >= bb.min_x && v.x <= bb.max_x && v.y >= bb.min_y && v.y <= bb.max_y) {
                            rev_adj[lidx(v)].push_back({u, c});
                        }
                    }
                }
            }
        }

        for (const auto& [gp, base_cost] : goals) {
            if (gp.x < bb.min_x || gp.x > bb.max_x || gp.y < bb.min_y || gp.y > bb.max_y) continue;
            if (base_cost < nf.dist_to_goal[gidx(gp)]) {
                nf.dist_to_goal[gidx(gp)] = base_cost;
                pq.push({base_cost, gp});
            }
        }

        while (!pq.empty()) {
            auto [d, v] = pq.top();
            pq.pop();
            if (d != nf.dist_to_goal[gidx(v)]) continue;
            for (const auto& re : rev_adj[lidx(v)]) {
                int nd = d + re.cost;
                if (nd < nf.dist_to_goal[gidx(re.u)]) {
                    nf.dist_to_goal[gidx(re.u)] = nd;
                    pq.push({nd, re.u});
                }
            }
        }

        return nf;
    }

    // ===================== TACTICAL COMBAT & SURVIVAL LOOKAHEAD =====================

    struct SimEnemy {
        int uid = 0;
        Pos pos;
        std::string type;
        int hp = 1;
        Dir facing = DIR_NONE;
        std::string telegraph;
        bool headless = false;
        bool shield = false;
        bool grabbing = false;
        bool translucent = false;
        int stun_turns = 0;
        int act_state = 2; // 0 = rests this beat, 1 = uncertain, 2 = acts this beat
        Dir slime_dir = DIR_NONE;
    };

    struct SimBomb {
        Pos pos;
        int fuse = 3;
    };

    struct SimState {
        Pos ppos;
        int hp = 6;
        int max_hp = 6;
        int invuln_turns = 0;
        bool in_water = false;
        bool grabbed = false;
        bool throw_prepared = false;
        int foods = 0;
        int food_heal = 0;
        int bomb_count = 0;
        int coins = 0;
        int multiplier = 1;
        WeaponInfo winfo;
        int armor_pow = 0;
        int shovel_pow = 1;

        bool armed_td = false;
        Pos armed_td_pos{0, 0};
        bool armed_sp = false;
        Pos armed_sp_pos{0, 0};

        bool exited_stairs = false;
        int exit_ply = 0;
        int death_ply = 99;
        bool fell_trapdoor = false;
        bool missed_beat = false;

        double cumulative_reward = 0.0;
        double expected_dmg_taken = 0.0;

        std::vector<SimEnemy> enemies;
        std::vector<SimBomb> bombs;
        std::vector<SignalCell> signals;
        std::vector<std::pair<Pos, char>> modified_tiles;
        std::set<Pos> opened_chests;
        std::set<Pos> destroyed_traps;
        std::set<Pos> picked_items;

        char get_tile(const std::vector<char>& base_tiles, Pos p) const {
            if (!in_bounds(p)) return '#';
            for (int i = static_cast<int>(modified_tiles.size()) - 1; i >= 0; --i) {
                if (modified_tiles[i].first == p) return modified_tiles[i].second;
            }
            return base_tiles[gidx(p)];
        }

        void set_tile(Pos p, char t) {
            for (auto& kv : modified_tiles) {
                if (kv.first == p) { kv.second = t; return; }
            }
            modified_tiles.push_back({p, t});
        }
    };

    enum ActionId : int {
        ACT_UP = 0, ACT_DOWN = 1, ACT_LEFT = 2, ACT_RIGHT = 3,
        ACT_WAIT = 4, ACT_STAIRS = 5, ACT_FOOD = 6, ACT_BOMB = 7,
        ACT_THROW_UP = 8, ACT_THROW_DOWN = 9, ACT_THROW_LEFT = 10, ACT_THROW_RIGHT = 11
    };

    static std::string_view action_to_str(int aid) {
        switch (aid) {
            case ACT_UP: return "MOVE_UP";
            case ACT_DOWN: return "MOVE_DOWN";
            case ACT_LEFT: return "MOVE_LEFT";
            case ACT_RIGHT: return "MOVE_RIGHT";
            case ACT_WAIT: return "WAIT";
            case ACT_STAIRS: return "USE_STAIRS";
            case ACT_FOOD: return "USE_FOOD";
            case ACT_BOMB: return "USE_BOMB";
            case ACT_THROW_UP: return "THROW_UP";
            case ACT_THROW_DOWN: return "THROW_DOWN";
            case ACT_THROW_LEFT: return "THROW_LEFT";
            case ACT_THROW_RIGHT: return "THROW_RIGHT";
            default: return "WAIT";
        }
    }

    int calc_player_hit_damage(const SimState& st, int raw_dmg) const {
        if (raw_dmg <= 0) return 0;
        if (st.armor_pow < 0) return raw_dmg * 2;
        if (st.armor_pow > 0) return std::max(1, raw_dmg - st.armor_pow);
        return raw_dmg;
    }

    int find_sim_enemy(SimState& st, Pos p) const {
        for (int i = 0; i < static_cast<int>(st.enemies.size()); ++i) {
            if (st.enemies[i].hp > 0 && st.enemies[i].pos == p) return i;
        }
        return -1;
    }

    bool sim_cell_blocked_for_entity(const SimState& st, Pos p, bool for_player) const {
        char t = st.get_tile(tiles, p);
        if (!is_walkable_tile(t)) return true;
        for (const auto& e : st.enemies) {
            if (e.hp > 0 && e.pos == p) return true;
        }
        if (chests_mem.count(p) && !st.opened_chests.count(p)) return true;
        if (for_player && cell_has_unaffordable_shop(p)) return true;
        return false;
    }

    void apply_hit_to_sim_enemy(SimState& st, int eidx, int dmg, Dir dir, bool knockback, double disc = 1.0) {
        auto& e = st.enemies[eidx];
        const auto& prof = kb.get(e.type);
        if (prof.peaceful) return;
        if (e.translucent && prof.is_ghost) return;
        if (e.shield && prof.front_shield && dir != DIR_NONE && e.facing != DIR_NONE &&
            step_pos(e.pos, e.facing) == st.ppos) {
            return; // blocked by front shield!
        }
        if (e.shield) {
            e.shield = false; // conservatively assume first hit breaks shield or deals reduced effect
            if (dmg <= 1 && !prof.known_builtin) {
                st.cumulative_reward += 10.0 * disc;
                return;
            }
        }

        e.hp = std::max(0, e.hp - dmg);
        st.cumulative_reward += dmg * 18.0 * disc;

        if (e.hp == 0) {
            if (e.grabbing) {
                e.grabbing = false;
                st.grabbed = false;
            }
            double kill_bonus = 45.0 + prof.base_gold * st.multiplier * 8.0;
            if (prof.is_boss) kill_bonus += 350.0;
            st.cumulative_reward += kill_bonus * disc;
            st.multiplier = std::min(3, st.multiplier + 1);
            return;
        }

        if (knockback && dir != DIR_NONE) {
            Pos kb_pos = step_pos(e.pos, dir);
            if (!sim_cell_blocked_for_entity(st, kb_pos, false) && kb_pos != st.ppos) {
                e.pos = kb_pos;
            }
            e.act_state = 0; // knocked back enemies skip this beat and gain cooldown!
        } else if (e.type == "Monkey2" && !e.grabbing && dir != DIR_NONE) {
            Pos kb_pos = step_pos(e.pos, dir);
            if (!sim_cell_blocked_for_entity(st, kb_pos, false) && kb_pos != st.ppos) {
                e.pos = kb_pos;
            }
            e.act_state = 0;
        }

        if (prof.is_skeleton && (e.type == "Skeleton2" || e.type == "Skeleton3") && e.hp == 1 && !e.headless) {
            e.headless = true;
            e.act_state = 2;
            if (dir != DIR_NONE) e.facing = dir;
        }
    }

    SimState simulate_beat(const SimState& cur, int aid, int ply_index, const NavField& nf) {
        SimState st = cur;
        st.missed_beat = false;
        Pos old_ppos = st.ppos;
        double disc = std::max(0.6, 1.0 - ply_index * 0.10);
        st.cumulative_reward -= 4.5; // time step cost prevents horizon procrastination!

        bool is_move_or_throw = (aid >= ACT_UP && aid <= ACT_RIGHT) || (aid >= ACT_THROW_UP && aid <= ACT_THROW_RIGHT);

        // 1. Pending spike
        if (st.armed_sp && is_move_or_throw) {
            st.armed_sp = false;
            if (!st.destroyed_traps.count(st.armed_sp_pos)) {
                if (st.invuln_turns <= 1) { // will decrement right below, wait: spike happens BEFORE invuln decrement in native_simulator!
                    if (st.invuln_turns == 0) {
                        int d = calc_player_hit_damage(st, 4);
                        st.hp = std::max(0, st.hp - d);
                        st.expected_dmg_taken += d;
                        st.invuln_turns = 2;
                    }
                }
            }
        }

        // 2. Decrement invulnerability
        st.invuln_turns = std::max(0, st.invuln_turns - 1);

        // 3. Pending trapdoor
        if (st.armed_td && is_move_or_throw && !st.destroyed_traps.count(st.armed_td_pos)) {
            st.armed_td = false;
            st.fell_trapdoor = true;
            return st;
        }

        // 4. Player action
        int cur_wp_dmg = (st.winfo.obsidian ? st.multiplier : st.winfo.base_power);

        if (st.throw_prepared && aid >= ACT_UP && aid <= ACT_RIGHT) {
            aid = ACT_THROW_UP + (aid - ACT_UP);
        }

        if (aid == ACT_WAIT) {
            // WAIT resets chain unless turn 0
            if (st.multiplier > 1) st.cumulative_reward -= 4.0;
            st.multiplier = 1;
        } else if (aid == ACT_STAIRS) {
            if (st.get_tile(tiles, st.ppos) == '>') {
                st.exited_stairs = true;
                st.exit_ply = ply_index;
                return st;
            } else {
                st.missed_beat = true;
            }
        } else if (aid == ACT_FOOD) {
            if (st.foods > 0 && !st.grabbed) {
                int healed = std::min(st.max_hp - st.hp, st.food_heal);
                st.hp += healed;
                st.foods = 0;
                st.food_heal = 0;
                st.invuln_turns = std::max(st.invuln_turns, 1);
                st.cumulative_reward += (healed * 28.0 - 95.0) * disc;
            } else {
                st.missed_beat = true;
            }
        } else if (aid == ACT_BOMB) {
            if (st.bomb_count > 0 && !st.grabbed) {
                st.bomb_count -= 1;
                st.bombs.push_back({st.ppos, 4});
                st.cumulative_reward -= 55.0;
                // Immediate recognition if placing bomb next to a blocking trapdoor OR when trapped inside a bounce prison!
                bool breaks_trap_prison = nf.trapped_in_prison ||
                    (nf.trapdoor_blocks_stairs && std::abs(st.ppos.x - nf.blocking_trapdoor.x) <= 1 &&
                     std::abs(st.ppos.y - nf.blocking_trapdoor.y) <= 1);
                if (breaks_trap_prison) {
                    int self_d = calc_player_hit_damage(st, 4);
                    bool can_escape = false;
                    for (int dir = 0; dir < 4; ++dir) {
                        Pos q = step_pos(st.ppos, dir);
                        Pos v;
                        int c = 0;
                        if (nav_step(st.ppos, dir, st.shovel_pow, false, v, c) && v != st.ppos) {
                            can_escape = true;
                        }
                        (void)q;
                    }
                    if (can_escape || st.hp > self_d || st.foods > 0) {
                        st.cumulative_reward += 1400.0 * disc;
                    }
                }
            } else {
                st.missed_beat = true;
            }
        } else if (aid >= ACT_THROW_UP && aid <= ACT_THROW_RIGHT) {
            Dir dir = static_cast<Dir>(aid - ACT_THROW_UP);
            if (!st.winfo.throwable || st.grabbed) {
                st.missed_beat = true;
            } else {
                st.throw_prepared = false;
                Pos trace = st.ppos;
                int hits = 0;
                int max_range = st.winfo.is_dagger ? 25 : 20;
                for (int r = 1; r <= max_range; ++r) {
                    Pos nxt = step_pos(st.ppos, dir, r);
                    if (!in_bounds(nxt) || !is_walkable_tile(st.get_tile(tiles, nxt))) break;
                    auto cit = chests_mem.find(nxt);
                    if (cit != chests_mem.end() && !st.opened_chests.count(nxt) && cit->second.container_kind != "crate") break;
                    trace = nxt;
                    int eidx = find_sim_enemy(st, nxt);
                    if (eidx >= 0) {
                        apply_hit_to_sim_enemy(st, eidx, cur_wp_dmg, dir, false, disc);
                        hits++;
                        if (!st.winfo.is_dagger) break;
                    }
                }
                int drop_dist = manhattan(st.ppos, trace);
                bool drop_on_trap = traps_mem.count(trace) > 0;
                int surviving_threats = 0;
                for (const auto& se : st.enemies) {
                    if (se.hp <= 0) continue;
                    const auto& prof = kb.get(se.type);
                    if (!prof.peaceful && !prof.stationary && manhattan(se.pos, st.ppos) <= 7) {
                        surviving_threats++;
                    }
                }
                st.winfo = {WeaponPattern::FISTS, 0, false, false, false, -1000};
                if (hits == 0 || surviving_threats > 0 || drop_dist > 4 || drop_on_trap) {
                    // Never disarm ourselves when enemies remain alive nearby or weapon lands far away!
                    st.cumulative_reward -= 950.0;
                } else {
                    st.cumulative_reward -= (20.0 + drop_dist * 12.0);
                }
            }
        } else if (aid >= ACT_UP && aid <= ACT_RIGHT) {
            Dir dir = static_cast<Dir>(aid - ACT_UP);
            if (st.grabbed) {
                for (int i = 0; i < static_cast<int>(st.enemies.size()); ++i) {
                    if (st.enemies[i].hp > 0 && st.enemies[i].grabbing) {
                        apply_hit_to_sim_enemy(st, i, std::max(1, cur_wp_dmg), dir, false, disc);
                        break;
                    }
                }
            } else if (st.in_water) {
                st.in_water = false;
                if (st.get_tile(tiles, st.ppos) == '~') {
                    st.set_tile(st.ppos, '.');
                }
            } else {
                // Check weapon attack pattern!
                Pos first = step_pos(st.ppos, dir);
                char first_tile = st.get_tile(tiles, first);
                int dx = DX[dir], dy = DY[dir];
                auto off = [&](int fwd, int left) -> Pos {
                    return {st.ppos.x + fwd * dx + left * dy, st.ppos.y + fwd * dy - left * dx};
                };

                bool attacked = false;
                if (st.winfo.pattern != WeaponPattern::FISTS) {
                    std::vector<Pos> atk_cells;
                    bool multi = false;
                    switch (st.winfo.pattern) {
                        case WeaponPattern::MELEE:
                            atk_cells = {first};
                            break;
                        case WeaponPattern::SWEEP:
                            atk_cells = {first, off(1, 1), off(1, -1)};
                            multi = true;
                            break;
                        case WeaponPattern::LINE:
                            atk_cells = {first};
                            if (is_walkable_tile(first_tile)) atk_cells.push_back(off(2, 0));
                            multi = true;
                            break;
                        case WeaponPattern::REACH:
                            atk_cells = {first};
                            if (is_walkable_tile(first_tile)) atk_cells.push_back(off(2, 0));
                            break;
                        case WeaponPattern::LUNGE:
                            atk_cells = {first};
                            if (is_walkable_tile(first_tile)) atk_cells.push_back(off(2, 0));
                            break;
                        case WeaponPattern::CAT:
                            atk_cells = {first, off(1, 1), off(1, -1), off(0, 1), off(0, -1)};
                            break;
                        case WeaponPattern::WHIP:
                            atk_cells = {first, off(1, 1), off(1, -1), off(1, 2), off(1, -2)};
                            break;
                        case WeaponPattern::FLAIL:
                            atk_cells = {off(1, 1), off(0, 1), off(1, -1), off(0, -1), first};
                            multi = true;
                            break;
                        default:
                            break;
                    }

                    bool lunge = false;
                    if (st.winfo.pattern == WeaponPattern::LUNGE && atk_cells.size() == 2) {
                        int e0 = find_sim_enemy(st, atk_cells[0]);
                        int e1 = find_sim_enemy(st, atk_cells[1]);
                        if (e0 < 0 && e1 >= 0 && !sim_cell_blocked_for_entity(st, first, true)) {
                            lunge = true;
                            st.ppos = first;
                            st.in_water = (first_tile == '~' || first_tile == 'w');
                            atk_cells = {atk_cells[1]};
                        } else if (!lunge) {
                            atk_cells.resize(1);
                        }
                    }

                    int dmg = cur_wp_dmg * (lunge ? 2 : 1);
                    for (Pos ap : atk_cells) {
                        int eidx = find_sim_enemy(st, ap);
                        if (eidx < 0) continue;
                        const auto& prof = kb.get(st.enemies[eidx].type);
                        if (prof.peaceful || (st.enemies[eidx].translucent && prof.is_ghost)) continue;
                        apply_hit_to_sim_enemy(st, eidx, dmg, dir, st.winfo.pattern == WeaponPattern::FLAIL, disc);
                        attacked = true;
                        if (st.winfo.pattern == WeaponPattern::CAT && ap != first && !sim_cell_blocked_for_entity(st, first, true)) {
                            st.ppos = first;
                            st.in_water = (first_tile == '~' || first_tile == 'w');
                        }
                        if (!multi) break;
                    }
                    if (lunge) attacked = true;
                }

                if (!attacked) {
                    auto cit = chests_mem.find(first);
                    if (cit != chests_mem.end() && !st.opened_chests.count(first)) {
                        if (cit->second.container_kind == "crate") {
                            st.missed_beat = true; // pushing crate or blocked
                        } else {
                            // Check if red chest mimic might wake up!
                            st.opened_chests.insert(first);
                            st.cumulative_reward += 18.0 * disc;
                            if (cit->second.type == "ChestRed") {
                                // Conservative caution: opening red chest could reveal mimic (which won't hit on reveal weapon hit, wait: _player_attack didn't know it's mimic, in real game hitting mimic reveals it and consumes turn, then mimic is awake next turn!)
                            }
                        }
                    } else if (first_tile == '+' || first_tile == '=') {
                        st.set_tile(first, first_tile == '+' ? '.' : '-');
                        st.cumulative_reward += 3.0 * disc;
                    } else if (is_walkable_tile(first_tile) && !sim_cell_blocked_for_entity(st, first, true)) {
                        st.ppos = first;
                        st.in_water = (first_tile == '~' || first_tile == 'w');
                    } else if (tile_dig_hardness(first_tile) <= st.shovel_pow) {
                        st.set_tile(first, '.');
                        // Reward digging walls that strictly advance toward global navigation goals!
                        int d_cur = nf.dist_to_goal[gidx(st.ppos)];
                        int d_nxt = nf.dist_to_goal[gidx(first)];
                        if (d_nxt < d_cur) {
                            st.cumulative_reward += 18.0 * disc;
                        }
                    } else {
                        st.missed_beat = true;
                    }
                }
            }
        }

        if (st.missed_beat) {
            st.cumulative_reward -= 45.0;
        }

        // Update newly placed bomb fuse vs existing bombs:
        // Above, ACT_BOMB pushed fuse=4 so decrementing all bombs makes old bombs fuse-1 and new bomb fuse=3!
        for (size_t i = 0; i < st.bombs.size(); ++i) {
            st.bombs[i].fuse -= 1;
        }
        for (int i = 0; i < static_cast<int>(st.bombs.size()); ++i) {
            if (st.bombs[i].fuse <= 0) {
                Pos bp = st.bombs[i].pos;
                st.bombs.erase(st.bombs.begin() + i);
                --i;
                int gold_walls_blasted = 0;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        Pos cp{bp.x + dx, bp.y + dy};
                        if (!in_bounds(cp)) continue;
                        char ct = st.get_tile(tiles, cp);
                        if (ct == 'G' || ct == 'g') {
                            gold_walls_blasted++;
                            st.set_tile(cp, '.');
                        } else if (tile_dig_hardness(ct) <= 4 || ct == '+' || ct == '=' || ct == '~') {
                            st.set_tile(cp, '.');
                        }
                        if (traps_mem.count(cp) && !st.destroyed_traps.count(cp)) {
                            if (traps_mem.at(cp).type == "TRAPDOOR") {
                                st.cumulative_reward += 90.0; // reward if needed to clear trapdoor!
                            }
                            st.destroyed_traps.insert(cp);
                        }
                        auto cit = chests_mem.find(cp);
                        if (cit != chests_mem.end() && !st.opened_chests.count(cp)) {
                            st.opened_chests.insert(cp);
                            if (cit->second.container_kind == "crate") st.cumulative_reward += 45.0;
                        }
                        int eidx = find_sim_enemy(st, cp);
                        if (eidx >= 0) {
                            apply_hit_to_sim_enemy(st, eidx, 4, DIR_NONE, false, disc);
                        }
                        if (cp == st.ppos && st.invuln_turns == 0 && !st.grabbed) {
                            int d = calc_player_hit_damage(st, 4);
                            st.hp = std::max(0, st.hp - d);
                            st.expected_dmg_taken += d;
                            st.invuln_turns = 2;
                        }
                    }
                }
                st.cumulative_reward += gold_walls_blasted * 28.0; // each G wall drops 10 coins!
            }
        }

        if (st.hp <= 0) {
            st.death_ply = std::min(st.death_ply, ply_index);
            return st;
        }

        // 5. Enemies act! (BEFORE bounce plates & BEFORE ground SIGNAL_STRIKE!)
        for (size_t i = 0; i < st.enemies.size(); ++i) {
            auto& e = st.enemies[i];
            if (e.hp <= 0) continue;
            const auto& prof = kb.get(e.type);
            if (prof.peaceful || prof.stationary || e.grabbing || (e.translucent && prof.is_ghost)) continue;

            if (e.stun_turns > 0) {
                e.stun_turns -= 1;
                if (e.stun_turns == 0) {
                    e.telegraph.clear();
                    e.act_state = 2;
                }
                continue;
            }

            if (e.act_state == 0) {
                // Resting this beat; if interval==2, will definitely act next beat!
                if (prof.interval == 2) e.act_state = 2;
                if (prof.is_red_dragon && e.pos.y == st.ppos.y && std::abs(st.ppos.x - e.pos.x) <= 9) {
                    Dir fdir = (st.ppos.x > e.pos.x) ? RIGHT : LEFT;
                    bool clear = true;
                    for (int s = 1; s < std::abs(st.ppos.x - e.pos.x); ++s) {
                        char ft = st.get_tile(tiles, step_pos(e.pos, fdir, s));
                        if (ft != '?' && !is_walkable_tile(ft)) { clear = false; break; }
                    }
                    if (clear) {
                        e.telegraph = "FIRE";
                        e.facing = fdir;
                        e.act_state = 2;
                    }
                }
                continue;
            }

            double act_prob = (e.act_state == 2) ? 1.0 : 0.75;

            auto deal_dmg = [&](int raw_d, double prob) {
                if (st.invuln_turns > 0) return;
                int d = calc_player_hit_damage(st, raw_d);
                if (prob >= 0.99) {
                    st.hp = std::max(0, st.hp - d);
                    st.expected_dmg_taken += d;
                    st.invuln_turns = 2;
                } else {
                    st.expected_dmg_taken += d * prob;
                    if (st.hp <= d) {
                        if (ply_index == 0) st.hp = 0;
                    }
                }
            };

            // Special: Red Dragon FIRE breath (note: '?' unknown tiles between dragon and player are guaranteed walkable if FIRE triggered!)
            if (prof.is_red_dragon && e.telegraph == "FIRE" && (e.facing == LEFT || e.facing == RIGHT)) {
                for (int s = 1; s <= 9; ++s) {
                    Pos fp = step_pos(e.pos, e.facing, s);
                    char ft = st.get_tile(tiles, fp);
                    if (ft != '?' && !is_walkable_tile(ft)) break;
                    if (fp == st.ppos && !st.grabbed) {
                        deal_dmg(5, 1.0);
                    }
                }
                e.telegraph.clear();
                e.act_state = 0;
                continue;
            }

            // Special: Minotaur CHARGE or entering CHARGE
            if (prof.is_minotaur) {
                if (e.telegraph != "CHARGE") {
                    for (Pos ref : {st.ppos, old_ppos}) {
                        int dx = ref.x - e.pos.x, dy = ref.y - e.pos.y;
                        if ((dx == 0) != (dy == 0) && std::abs(dx) + std::abs(dy) <= 6) {
                            Dir cd = (dx != 0) ? (dx > 0 ? RIGHT : LEFT) : (dy > 0 ? DOWN : UP);
                            bool clear = true;
                            for (int s = 1; s < std::abs(dx) + std::abs(dy); ++s) {
                                if (sim_cell_blocked_for_entity(st, step_pos(e.pos, cd, s), false)) { clear = false; break; }
                            }
                            if (clear) {
                                e.telegraph = "CHARGE";
                                e.facing = cd;
                                break;
                            }
                        }
                    }
                }
                if (e.telegraph == "CHARGE" && e.facing != DIR_NONE) {
                    Pos nxt = step_pos(e.pos, e.facing);
                    if (nxt == st.ppos) {
                        deal_dmg(prof.damage, 1.0);
                        e.telegraph = "STUNNED";
                        e.stun_turns = 2;
                    } else if (!sim_cell_blocked_for_entity(st, nxt, false)) {
                        e.pos = nxt;
                    } else {
                        if (tile_dig_hardness(st.get_tile(tiles, nxt)) <= 3) {
                            st.set_tile(nxt, '.');
                        }
                        e.telegraph = "STUNNED";
                        e.stun_turns = 2;
                    }
                    continue;
                }
            }

            // Special: Slime2 (only moves UP / DOWN!)
            if (prof.is_slime2) {
                if (e.slime_dir == UP || e.slime_dir == DOWN) {
                    Pos nxt = step_pos(e.pos, e.slime_dir);
                    if (nxt == st.ppos) {
                        deal_dmg(prof.damage, act_prob);
                    } else if (!sim_cell_blocked_for_entity(st, nxt, false)) {
                        e.pos = nxt;
                        e.slime_dir = (e.slime_dir == UP) ? DOWN : UP;
                    }
                } else {
                    if (step_pos(e.pos, UP) == st.ppos || step_pos(e.pos, DOWN) == st.ppos) {
                        deal_dmg(prof.damage, 0.75 * act_prob);
                    }
                }
                e.act_state = 0;
                continue;
            }

            // Special: Headless skeleton or Zombie
            if (e.headless || prof.is_zombie) {
                if (e.facing != DIR_NONE) {
                    Pos nxt = step_pos(e.pos, e.facing);
                    if (nxt == st.ppos) {
                        deal_dmg(prof.damage, act_prob);
                    } else if (!sim_cell_blocked_for_entity(st, nxt, false)) {
                        e.pos = nxt;
                    } else if (prof.is_zombie) {
                        if (e.facing == UP) e.facing = DOWN;
                        else if (e.facing == DOWN) e.facing = UP;
                        else if (e.facing == LEFT) e.facing = RIGHT;
                        else if (e.facing == RIGHT) e.facing = LEFT;
                    }
                } else if (manhattan(e.pos, st.ppos) == 1) {
                    deal_dmg(prof.damage, 0.5 * act_prob);
                }
                if (prof.interval == 2 && !e.headless) e.act_state = 0;
                continue;
            }

            // Special: Random mover (Bats)
            if (prof.is_bat_random) {
                if (manhattan(e.pos, st.ppos) == 1) {
                    int valid_moves = 1;
                    for (int d = 0; d < 4; ++d) {
                        Pos q = step_pos(e.pos, d);
                        if (q != st.ppos && !sim_cell_blocked_for_entity(st, q, false)) valid_moves++;
                    }
                    double hit_p = act_prob * (1.0 / std::max(1, valid_moves));
                    deal_dmg(prof.damage, std::max(0.45 * act_prob, hit_p));
                }
                if (prof.interval == 2) e.act_state = 0;
                continue;
            }

            // Learned diagonal or ranged or 2-step leap attack on unknown enemies
            if ((prof.can_attack_diag || prof.can_move_diag) &&
                std::abs(e.pos.x - st.ppos.x) == 1 && std::abs(e.pos.y - st.ppos.y) == 1) {
                deal_dmg(prof.damage, act_prob);
            }
            if ((prof.ranged_reach >= 2 || prof.step_len >= 2) &&
                (e.pos.x == st.ppos.x || e.pos.y == st.ppos.y) &&
                manhattan(e.pos, st.ppos) <= std::max(prof.ranged_reach, prof.step_len)) {
                deal_dmg(prof.damage, act_prob * 0.85);
            }

            // Unknown telegraph (excluding FORMING/IMMINENT which are already represented by ground signals!)
            if (!prof.known_builtin && !e.telegraph.empty() &&
                e.telegraph != "STUNNED" && e.telegraph != "FORMING" && e.telegraph != "IMMINENT") {
                if (e.facing != DIR_NONE) {
                    for (int s = 1; s <= 8; ++s) {
                        Pos fp = step_pos(e.pos, e.facing, s);
                        char ft = st.get_tile(tiles, fp);
                        if (ft != '?' && !is_walkable_tile(ft)) break;
                        if (fp == st.ppos) deal_dmg(prof.damage + 1, 1.0);
                    }
                } else if (dist_sq(e.pos, st.ppos) <= 2) {
                    deal_dmg(prof.damage + 1, 0.9);
                }
            }

            // Standard seeking enemy (Skeletons, Dragons, Monkeys, Ghosts, Wraiths, Mimics, Unknowns)
            if (manhattan(e.pos, st.ppos) == 1 && !prof.signal_caster) {
                if (prof.is_monkey) {
                    if (!st.grabbed) {
                        st.grabbed = true;
                        e.grabbing = true;
                        e.pos = st.ppos;
                        e.hp = (e.type == "Monkey2") ? 6 : 4;
                        st.expected_dmg_taken += 1.2 * act_prob;
                    }
                } else {
                    deal_dmg(prof.damage, act_prob);
                }
            } else if (act_prob >= 0.9 && !prof.signal_caster) {
                int dx = st.ppos.x - e.pos.x;
                int dy = st.ppos.y - e.pos.y;
                Dir d1 = (std::abs(dx) >= std::abs(dy)) ? (dx > 0 ? RIGHT : LEFT) : (dy > 0 ? DOWN : UP);
                Dir d2 = (std::abs(dx) >= std::abs(dy)) ? (dy != 0 ? (dy > 0 ? DOWN : UP) : DIR_NONE)
                                                        : (dx != 0 ? (dx > 0 ? RIGHT : LEFT) : DIR_NONE);
                bool moved = false;
                for (Dir cand : {d1, d2}) {
                    if (cand == DIR_NONE) continue;
                    Pos nxt = step_pos(e.pos, cand);
                    if (!sim_cell_blocked_for_entity(st, nxt, false) && nxt != st.ppos) {
                        e.pos = nxt;
                        if (!prof.is_bat_random && !prof.is_ghost && !prof.is_green_dragon && !prof.is_red_dragon) {
                            auto trit = traps_mem.find(nxt);
                            if (trit != traps_mem.end() && !st.destroyed_traps.count(nxt) && trit->second.type == "TRAPDOOR") {
                                e.hp = 0;
                            }
                        }
                        moved = true;
                        break;
                    }
                }
                if (!moved && (prof.is_green_dragon || prof.is_red_dragon || prof.is_minotaur) && d1 != DIR_NONE) {
                    Pos nxt = step_pos(e.pos, d1);
                    int dig_s = prof.is_minotaur ? 2 : 4;
                    if (tile_dig_hardness(st.get_tile(tiles, nxt)) <= dig_s) {
                        st.set_tile(nxt, '.');
                        moved = true;
                    }
                }
                // CRITICAL: Red Dragon immediately enters FIRE tell right after moving if aligned horizontally with player,
                // and fires on the VERY NEXT beat without resting!
                if (prof.is_red_dragon && moved && e.pos.y == st.ppos.y && std::abs(st.ppos.x - e.pos.x) <= 9) {
                    Dir fdir = (st.ppos.x > e.pos.x) ? RIGHT : LEFT;
                    bool clear = true;
                    for (int s = 1; s < std::abs(st.ppos.x - e.pos.x); ++s) {
                        char ft = st.get_tile(tiles, step_pos(e.pos, fdir, s));
                        if (ft != '?' && !is_walkable_tile(ft)) { clear = false; break; }
                    }
                    if (clear) {
                        e.telegraph = "FIRE";
                        e.facing = fdir;
                        e.act_state = 2; // Acts IMMEDIATELY next beat!
                        continue;
                    }
                }
            }

            if (prof.interval == 2) {
                e.act_state = (e.act_state == 2) ? 0 : 2;
            }
        }

        if (st.hp <= 0) {
            st.death_ply = std::min(st.death_ply, ply_index);
            return st;
        }

        // 6. Stairs & Traps (including BOUNCE plates!) resolve BEFORE ground SIGNAL_STRIKE!
        if (st.ppos != old_ppos && st.get_tile(tiles, st.ppos) == '>') {
            st.exited_stairs = true;
            st.exit_ply = ply_index;
            return st;
        }

        if (st.ppos != old_ppos && !st.destroyed_traps.count(st.ppos)) {
            auto trit = traps_mem.find(st.ppos);
            if (trit != traps_mem.end()) {
                const auto& tm = trit->second;
                if (tm.type == "TRAPDOOR") {
                    st.armed_td = true;
                    st.armed_td_pos = st.ppos;
                } else if (tm.type == "SPIKE") {
                    st.armed_sp = true;
                    st.armed_sp_pos = st.ppos;
                } else if (tm.type == "BOMB_TRAP") {
                    st.destroyed_traps.insert(st.ppos);
                    st.bombs.push_back({st.ppos, 3});
                } else if (tm.type.starts_with("BOUNCE")) {
                    Pos delta = get_bounce_delta(tm, old_ppos, st.ppos);
                    if (delta.x != 0 || delta.y != 0) {
                        Pos land{st.ppos.x + delta.x, st.ppos.y + delta.y};
                        if (in_bounds(land) && !sim_cell_blocked_for_entity(st, land, true)) {
                            st.ppos = land;
                            st.in_water = (st.get_tile(tiles, land) == '~' || st.get_tile(tiles, land) == 'w');
                            if (st.get_tile(tiles, st.ppos) == '>') {
                                st.exited_stairs = true;
                                st.exit_ply = ply_index;
                                return st;
                            }
                            if (land == old_ppos) {
                                // Bounced right back to starting cell -> completely wasted turn (infinite bounce loop bug)!
                                st.missed_beat = true;
                                st.cumulative_reward -= 90.0;
                            } else {
                                bool can_leave_land = false;
                                for (int d2 = 0; d2 < 4; ++d2) {
                                    Pos v2;
                                    int c2 = 0;
                                    if (nav_step(land, d2, st.shovel_pow, false, v2, c2) && v2 != land) {
                                        can_leave_land = true;
                                        break;
                                    }
                                }
                                if (!can_leave_land) {
                                    st.cumulative_reward -= 900.0;
                                }
                                // Chain-check trap on bounce landing cell (matches _entries loop in engine!)
                                if (!st.destroyed_traps.count(land)) {
                                    auto ltr = traps_mem.find(land);
                                    if (ltr != traps_mem.end()) {
                                        if (ltr->second.type == "TRAPDOOR") {
                                            st.armed_td = true;
                                            st.armed_td_pos = land;
                                        } else if (ltr->second.type == "SPIKE") {
                                            st.armed_sp = true;
                                            st.armed_sp_pos = land;
                                        } else if (ltr->second.type == "BOMB_TRAP") {
                                            st.destroyed_traps.insert(land);
                                            st.bombs.push_back({land, 3});
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // 7. Ground signals (SIGNAL_STRIKE) resolve on player's post-bounce landing cell!
        std::vector<SignalCell> next_signals;
        for (const auto& sig : st.signals) {
            if (sig.imminent) {
                if (sig.pos == st.ppos && st.invuln_turns == 0) {
                    int d = calc_player_hit_damage(st, 3);
                    st.hp = std::max(0, st.hp - d);
                    st.expected_dmg_taken += d;
                    st.invuln_turns = 2;
                }
            } else {
                if (sig.pos == st.ppos) {
                    st.cumulative_reward -= 16.0; // slight caution on stepping onto FORMING cell
                }
                next_signals.push_back({sig.pos, true}); // FORMING becomes IMMINENT next beat!
            }
        }
        st.signals = std::move(next_signals);
        if (st.hp <= 0) {
            st.death_ply = std::min(st.death_ply, ply_index);
            return st;
        }

        // 8. Ground pickup & shop evaluation on landing cell (if player moved here)
        if (st.ppos != old_ppos && !st.picked_items.count(st.ppos)) {
            st.picked_items.insert(st.ppos);
            if (cell_has_downgrade_item(st.ppos)) {
                st.cumulative_reward -= 95.0;
            }
            if (cell_has_unwanted_shop(st.ppos)) {
                st.cumulative_reward -= 50.0;
            }
            auto iit = items_mem.find(st.ppos);
            if (iit != items_mem.end()) {
                for (const auto& g : iit->second) {
                    int gain = evaluate_item_gain(g, false, 0);
                    if (gain > 0) st.cumulative_reward += std::min(80, gain) * 0.55 * disc;
                }
            }
            auto sit = shop_mem.find(st.ppos);
            if (sit != shop_mem.end() && sit->second.currency == "gold" && st.coins >= sit->second.price) {
                int gain = evaluate_item_gain(sit->second.drop, true, sit->second.price);
                if (gain > 0) {
                    st.coins -= sit->second.price;
                    st.cumulative_reward += std::min(90, gain) * 0.65 * disc;
                }
            }
        }

        return st;
    }

    double evaluate_leaf(const SimState& st, const NavField& nf) const {
        if (st.hp <= 0) {
            double tie = st.death_ply * 1000.0 - (st.winfo.pattern == WeaponPattern::FISTS ? 500.0 : 0.0);
            return -1e7 + tie;
        }

        (void)max_beats;
        if (st.fell_trapdoor) {
            // Falling into trapdoor on depth 3 loses CLEARED! On depth 1-2 enters hard penalty room!
            return (cur_depth == 3) ? -5e6 : -80000.0;
        }
        if (st.exited_stairs) {
            double early_bonus = (4 - st.exit_ply) * 18.0;
            if (cur_depth == 3) return 5e6 + st.coins * 100.0 + early_bonus;
            int d_goal_at_stairs = nf.dist_to_goal[gidx(nf.open_stairs)];
            // Only enter stairs on depth 1-2 if stairs IS the best goal (or within 15 cost of best goal),
            // otherwise let player finish farming nearby coins/upgrades first!
            if (d_goal_at_stairs <= 15) {
                return 3000.0 + early_bonus + st.cumulative_reward - st.expected_dmg_taken * 240.0;
            } else {
                // There is a significantly better farm target than exiting right now!
                return -d_goal_at_stairs * 1.8 - 40.0 + st.cumulative_reward - st.expected_dmg_taken * 240.0;
            }
        }

        double score = st.cumulative_reward;

        // Heavily penalize damage taken (survival is paramount!)
        double dmg_weight = (st.hp <= 2) ? 450.0 : 240.0;
        score -= st.expected_dmg_taken * dmg_weight;
        score += st.hp * 30.0;

        if (st.armed_td) score -= (cur_depth == 3 ? 2e6 : 50000.0);
        if (st.armed_sp) score -= 950.0; // armed spike WILL trigger in <=3 beats even if waiting; step off ASAP when safe!
        if (st.in_water && !st.enemies.empty()) score -= 28.0; // avoid jumping into water mid-combat!

        // Bomb danger proximity penalty for active ticking bombs!
        for (const auto& b : st.bombs) {
            if (std::abs(st.ppos.x - b.pos.x) <= 1 && std::abs(st.ppos.y - b.pos.y) <= 1) {
                int self_d = calc_player_hit_damage(st, 4);
                bool lethal = (st.hp <= self_d && st.invuln_turns <= b.fuse);
                if (lethal) score -= 50000.0;
                else if (b.fuse == 1) score -= 850.0;
                else if (b.fuse == 2) score -= 220.0;
                else score -= 60.0;
            }
        }

        // Imminent signal danger on remaining leaf state
        for (const auto& sig : st.signals) {
            if (sig.imminent && sig.pos == st.ppos) {
                score -= 750.0;
            }
        }

        // Silhouette caution (unidentified enemy in darkness)
        for (Pos sil : silhouettes_now) {
            if (manhattan(st.ppos, sil) == 1) score -= 35.0;
        }

        // Tactical positioning vs remaining alive SimEnemies (parity & spacing!)
        for (const auto& e : st.enemies) {
            if (e.hp <= 0) continue;
            const auto& prof = kb.get(e.type);
            if (prof.peaceful) continue;
            int md = manhattan(st.ppos, e.pos);
            if (e.act_state == 0 && md == 1) {
                // Enemy rested, we are right next to it -> we get FREE first strike next beat!
                score += 32.0;
            } else if (e.act_state >= 1 && md == 1 && !prof.stationary) {
                // Standing adjacent when enemy can act next beat? Wait: enemies already acted on this beat,
                // so on NEXT beat we act FIRST! Being at md == 1 AFTER enemy turn means WE have initiative next beat!
                if (e.hp <= (st.winfo.obsidian ? st.multiplier : st.winfo.base_power)) {
                    score += 38.0; // We can 1-shot it next beat!
                } else if (st.winfo.pattern == WeaponPattern::REACH || st.winfo.pattern == WeaponPattern::LINE) {
                    score += 10.0;
                }
            }
            if ((st.winfo.pattern == WeaponPattern::REACH || st.winfo.pattern == WeaponPattern::LINE ||
                 st.winfo.pattern == WeaponPattern::LUNGE) &&
                (st.ppos.x == e.pos.x || st.ppos.y == e.pos.y) && md == 2) {
                score += 28.0; // Ideal 2-tile spear/longsword/rapier alignment!
            }
            if ((st.winfo.pattern == WeaponPattern::SWEEP || st.winfo.pattern == WeaponPattern::WHIP ||
                 st.winfo.pattern == WeaponPattern::FLAIL) &&
                std::abs(st.ppos.x - e.pos.x) == 1 && std::abs(st.ppos.y - e.pos.y) == 1 && !prof.can_attack_diag) {
                score += 34.0; // Diagonal safe-spot attack alignment!
            }
        }

        // Global Navigation potential!
        int d_goal = nf.dist_to_goal[gidx(st.ppos)];
        if (d_goal < INF) {
            score -= d_goal * 1.8;
        } else {
            if (nf.has_open_stairs) score -= manhattan(st.ppos, nf.open_stairs) * 20.0;
            else if (nf.has_locked_stairs) score -= manhattan(st.ppos, nf.locked_stairs) * 15.0;
        }

        // Cell visit fatigue repulsion when stagnating (smoothly pushes out of any local loop!)
        if (stagnant_turns >= 12 && in_bounds(st.ppos)) {
            score -= std::min(60, visit_count[gidx(st.ppos)]) * 3.5;
        }

        return score;
    }

    double search_tactical(const SimState& st, int depth_left, int max_depth, const NavField& nf,
                           const std::chrono::steady_clock::time_point& deadline) {
        if (depth_left == 0 || st.hp <= 0 || st.exited_stairs || st.fell_trapdoor) {
            return evaluate_leaf(st, nf);
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            return evaluate_leaf(st, nf);
        }

        int ply = max_depth - depth_left;
        double best = -1e18;

        // Candidate actions at deeper plies: moves + wait (+ food if hurt)
        int actions[7] = {ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT, ACT_WAIT, ACT_STAIRS, ACT_FOOD};
        int n_act = 5;
        if (st.get_tile(tiles, st.ppos) == '>') actions[n_act++] = ACT_STAIRS;
        if (st.foods > 0 && (st.hp <= st.max_hp - 2 || !st.bombs.empty())) actions[n_act++] = ACT_FOOD;

        for (int i = 0; i < n_act; ++i) {
            int aid = actions[i];
            SimState nxt = simulate_beat(st, aid, ply, nf);
            if (nxt.missed_beat) continue;
            double val = search_tactical(nxt, depth_left - 1, max_depth, nf, deadline);
            if (val > best) best = val;
        }
        return (best <= -1e17) ? evaluate_leaf(st, nf) : best;
    }

public:
    BotBrain() {
        reset_floor(-1);
    }

    std::string decide(const JVal& obs, const std::chrono::steady_clock::time_point& start_tp) {
        update_state(obs);

        if (descending) {
            last_action_sent = "WAIT";
            return last_action_sent;
        }

        double budget_ms = (turn_id == 0) ? 450.0 : 26.0;
        auto deadline = start_tp + std::chrono::microseconds(static_cast<int64_t>(budget_ms * 1000));

        // Immediate exit if standing on open stairs and we want to leave
        NavField nf = build_navigation();
        if (tiles[gidx(player.pos)] == '>' && (cur_depth == 3 || nf.dist_to_goal[gidx(player.pos)] <= 10)) {
            last_action_sent = "USE_STAIRS";
            return last_action_sent;
        }

        // Build initial SimState from local neighborhood (within Chebyshev distance 9)
        SimState root;
        root.ppos = player.pos;
        root.hp = player.hp;
        root.max_hp = player.max_hp;
        root.invuln_turns = player.est_invuln_turns;
        root.in_water = player.in_water;
        root.grabbed = player.grabbed;
        root.throw_prepared = player.throw_prepared;
        root.foods = player.foods;
        root.food_heal = classify_food_heal(player.food);
        root.bomb_count = player.bombs;
        root.coins = player.coins;
        root.multiplier = player.multiplier;
        root.winfo = classify_weapon(player.weapon, player.weapon_item);
        root.armor_pow = classify_armor_power(player.armor);
        root.shovel_pow = classify_shovel_power(player.shovel);
        root.armed_td = armed_trapdoor;
        root.armed_td_pos = armed_trapdoor_pos;
        root.armed_sp = armed_spike;
        root.armed_sp_pos = armed_spike_pos;
        root.signals = signals_now;

        for (const auto& b : bombs_mem) {
            root.bombs.push_back({b.pos, b.fuse});
        }

        bool tactical_danger = !root.bombs.empty() || !root.signals.empty() || root.grabbed || root.armed_td || root.armed_sp;
        for (const auto& e : enemies_now) {
            if (e.falling) continue;
            if (std::abs(e.pos.x - player.pos.x) <= 10 && std::abs(e.pos.y - player.pos.y) <= 10) {
                SimEnemy se;
                se.uid = e.uid;
                se.pos = e.pos;
                se.type = e.type;
                se.hp = e.hp;
                se.facing = e.facing;
                se.telegraph = e.telegraph;
                se.headless = e.headless;
                se.shield = e.shield;
                se.grabbing = e.grabbing;
                se.translucent = e.translucent;
                se.act_state = enemy_act_certainty(e);
                se.slime_dir = e.inferred_move_dir;
                if (kb.get(e.type).is_minotaur && e.telegraph == "STUNNED") {
                    // May have 1 or 2 stun beats left; conservatively assume 1 if seen stunned for >1 turn
                    se.stun_turns = (e.seen_turns >= 2 && e.waited_last_turn) ? 1 : 2;
                }
                root.enemies.push_back(se);
                const auto& prof = kb.get(e.type);
                if (!prof.peaceful && !prof.stationary && manhattan(e.pos, player.pos) <= 6) {
                    tactical_danger = true;
                }
            }
        }

        // Build candidate root actions
        std::vector<int> root_actions = {ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT, ACT_WAIT};
        if (tiles[gidx(player.pos)] == '>') root_actions.push_back(ACT_STAIRS);
        if (player.foods > 0 && !player.grabbed && (player.hp < player.max_hp || tactical_danger)) {
            root_actions.push_back(ACT_FOOD);
        }
        if (player.bombs > 0 && !player.grabbed && bombs_mem.empty()) {
            // Consider bomb if adjacent to blocking trapdoor, >=3 gold walls 'G' (when safe), crate, or dangerous boss!
            int adj_gold_walls = 0;
            bool adj_crate_or_td = false;
            bool near_boss = false;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    Pos cp{player.pos.x + dx, player.pos.y + dy};
                    if (!in_bounds(cp)) continue;
                    char ct = tiles[gidx(cp)];
                    if (ct == 'G' || ct == 'g') adj_gold_walls++;
                    if (nf.trapdoor_blocks_stairs && cp == nf.blocking_trapdoor) adj_crate_or_td = true;
                    auto cit = chests_mem.find(cp);
                    if (cit != chests_mem.end() && cit->second.container_kind == "crate") adj_crate_or_td = true;
                }
            }
            for (const auto& e : root.enemies) {
                if (kb.get(e.type).is_boss && manhattan(e.pos, player.pos) <= 3) near_boss = true;
            }
            if (nf.trapped_in_prison || adj_crate_or_td || near_boss || (adj_gold_walls >= 4 && !tactical_danger && cur_depth < 3 && (max_beats - beat) > 80)) {
                root_actions.push_back(ACT_BOMB);
            }
        }
        if (root.winfo.throwable && !player.grabbed) {
            int cur_wp_dmg = (root.winfo.obsidian ? root.multiplier : root.winfo.base_power);
            for (int dir = 0; dir < 4; ++dir) {
                Pos trace = player.pos;
                int hits = 0;
                std::set<int> killed_uids;
                int max_r = root.winfo.is_dagger ? 25 : 20;
                for (int r = 1; r <= max_r; ++r) {
                    Pos tp = step_pos(player.pos, dir, r);
                    if (!in_bounds(tp) || !is_walkable_tile(tiles[gidx(tp)])) break;
                    auto cit = chests_mem.find(tp);
                    if (cit != chests_mem.end() && cit->second.container_kind != "crate") break;
                    trace = tp;
                    int eidx = find_sim_enemy(root, tp);
                    if (eidx >= 0) {
                        hits++;
                        if (root.enemies[eidx].hp <= cur_wp_dmg && !root.enemies[eidx].shield) {
                            killed_uids.insert(root.enemies[eidx].uid);
                        }
                        if (!root.winfo.is_dagger) break;
                    }
                }
                if (hits == 0 || manhattan(player.pos, trace) > 4 || traps_mem.count(trace)) continue;
                bool unsafe_after_throw = false;
                for (const auto& se : root.enemies) {
                    if (se.hp <= 0 || killed_uids.count(se.uid)) continue;
                    const auto& prof = kb.get(se.type);
                    if (!prof.peaceful && !prof.stationary && manhattan(se.pos, player.pos) <= 6) {
                        unsafe_after_throw = true;
                        break;
                    }
                }
                if (!unsafe_after_throw) {
                    root_actions.push_back(ACT_THROW_UP + dir);
                }
            }
        }

        int rem_now = max_beats - beat;
        bool urgent_no_stairs = (!nf.has_open_stairs && !nf.has_locked_stairs && rem_now <= 40);
        int search_depth = urgent_no_stairs ? 2 : (tactical_danger ? 4 : 2);
        int best_act = ACT_WAIT;
        double best_score = -1e18;

        int stay_streak = 0;
        for (int i = static_cast<int>(recent_positions.size()) - 1; i >= 0; --i) {
            if (recent_positions[i] == player.pos) stay_streak++;
            else break;
        }

        for (int aid : root_actions) {
            SimState s1 = simulate_beat(root, aid, 0, nf);
            if (s1.missed_beat && aid != ACT_WAIT) continue;

            double val = search_tactical(s1, search_depth - 1, search_depth, nf, deadline);

            // Prevent infinite WAIT deadlock even when enemies are nearby (unless waiting out an active bomb!)
            if (aid == ACT_WAIT && bombs_mem.empty() && stay_streak >= 2) {
                val -= (stay_streak - 1) * 32.0;
            }

            // Universal anti-oscillation penalty for non-combat pure wandering:
            if (!tactical_danger) {
                if (aid == ACT_WAIT && bombs_mem.empty()) {
                    val -= 25.0;
                } else if (s1.ppos != player.pos) {
                    int visits = 0;
                    for (Pos rp : recent_positions) {
                        if (rp == s1.ppos) visits++;
                    }
                    val -= visits * 6.0;
                }
            } else if (s1.ppos != player.pos && s1.cumulative_reward <= -4.0) {
                int visits = 0;
                for (Pos rp : recent_positions) {
                    if (rp == s1.ppos) visits++;
                }
                if (visits >= 3) {
                    val -= (visits - 2) * 18.0;
                }
            }

            if (val > best_score) {
                best_score = val;
                best_act = aid;
            }
        }

        last_action_sent = std::string(action_to_str(best_act));
        return last_action_sent;
    }
};

} // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    auto brain = std::make_unique<BotBrain>();
    std::string line;
    while (std::getline(std::cin, line)) {
        auto start_tp = std::chrono::steady_clock::now();
        if (line.empty()) continue;

        JVal root;
        if (!jutil::parse_json(line, root) || !root.is_obj()) {
            int fallback_turn = 0;
            if (jutil::fallback_extract_turn_id(line, fallback_turn)) {
                std::cout << "{\"turn_id\":" << fallback_turn << ",\"action\":\"WAIT\"}\n" << std::flush;
            }
            continue;
        }

        std::string_view msg_type = root.get_str("type", "");
        if (msg_type == "game_over") {
            continue;
        }
        if (!root.has("turn_id")) {
            continue;
        }

        int turn_id = root.get_int("turn_id", 0);
        std::string action = "WAIT";
        try {
            action = brain->decide(root, start_tp);
        } catch (...) {
            action = "WAIT";
        }

        std::cout << "{\"turn_id\":" << turn_id << ",\"action\":\"" << action << "\"}\n" << std::flush;
    }
    return 0;
}
