#pragma once
#include "json.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace pv {

struct Pos {
    int x = 0;
    int y = 0;
    bool operator==(const Pos& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Pos& o) const { return !(*this == o); }
    bool operator<(const Pos& o) const { return y != o.y ? y < o.y : x < o.x; }
};

struct PosHash {
    size_t operator()(const Pos& p) const noexcept {
        uint64_t a = static_cast<uint32_t>(p.x);
        uint64_t b = static_cast<uint32_t>(p.y);
        return std::hash<uint64_t>{}((a << 32) ^ b);
    }
};

enum Dir : int {
    DIR_UP = 0,
    DIR_DOWN = 1,
    DIR_LEFT = 2,
    DIR_RIGHT = 3,
    DIR_NONE = 4
};

constexpr int DX[4] = {0, 0, -1, 1};
constexpr int DY[4] = {-1, 1, 0, 0};
constexpr const char* DIR_NAMES[4] = {"UP", "DOWN", "LEFT", "RIGHT"};
constexpr const char* MOVE_ACTIONS[4] = {"MOVE_UP", "MOVE_DOWN", "MOVE_LEFT", "MOVE_RIGHT"};
constexpr const char* THROW_ACTIONS[4] = {"THROW_UP", "THROW_DOWN", "THROW_LEFT", "THROW_RIGHT"};

inline Dir opposite_dir(Dir d) {
    switch (d) {
        case DIR_UP: return DIR_DOWN;
        case DIR_DOWN: return DIR_UP;
        case DIR_LEFT: return DIR_RIGHT;
        case DIR_RIGHT: return DIR_LEFT;
        default: return DIR_NONE;
    }
}

inline Dir parse_dir(std::string_view s) {
    if (s == "UP") return DIR_UP;
    if (s == "DOWN") return DIR_DOWN;
    if (s == "LEFT") return DIR_LEFT;
    if (s == "RIGHT") return DIR_RIGHT;
    return DIR_NONE;
}

inline Pos parse_bounce_vec(std::string_view dir_str, std::string_view trap_type) {
    std::string_view d = !dir_str.empty() ? dir_str : trap_type;
    if (d.rfind("BOUNCE_", 0) == 0) d = d.substr(7);
    if (d == "UP") return {0, -1};
    if (d == "DOWN") return {0, 1};
    if (d == "LEFT") return {-1, 0};
    if (d == "RIGHT") return {1, 0};
    if (d == "UP_LEFT") return {-1, -1};
    if (d == "UP_RIGHT") return {1, -1};
    if (d == "DOWN_LEFT") return {-1, 1};
    if (d == "DOWN_RIGHT") return {1, 1};
    return {0, 0};
}

inline int manhattan(Pos a, Pos b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y); }
inline int chebyshev(Pos a, Pos b) { return std::max(std::abs(a.x - b.x), std::abs(a.y - b.y)); }
inline int dist_sq(Pos a, Pos b) { int dx = a.x - b.x, dy = a.y - b.y; return dx * dx + dy * dy; }

inline bool is_walkable_tile(char t) {
    return t == '.' || t == '/' || t == '~' || t == '-' || t == '<' || t == '>' || t == 'w' || t == 'i' || t == 'f';
}

inline bool is_water_tile(char t) {
    return t == '~' || t == 'w';
}

inline int tile_dig_req(char t) {
    if (t == 'd') return 1;
    if (t == 's') return 2;
    if (t == 'c') return 3;
    if (t == 'g' || t == 'G') return 4;
    return 99;
}

inline int shovel_power(std::string_view s) {
    if (s == "ShovelCrystal") return 3;
    if (s == "ShovelTitanium") return 2;
    return 1;
}

inline int armor_defense(std::string_view s) {
    if (s == "ArmorHeavyplate") return 4;
    if (s == "ArmorPlatemail") return 3;
    if (s == "ArmorChainmail") return 2;
    if (s == "ArmorLeather") return 1;
    return 0;
}

inline int food_heal(std::string_view s) {
    if (s == "Food4") return 8;
    if (s == "Food3") return 6;
    if (s == "Food2") return 4;
    if (s == "Food1") return 2;
    return 0;
}

inline int torch_level(std::string_view s) {
    if (s == "Torch3") return 3;
    if (s == "Torch2") return 2;
    if (s == "Torch1") return 1;
    return 0;
}

inline int weapon_base_damage(std::string_view weapon_code, std::string_view weapon_item, int mult) {
    if (weapon_code == "FISTS") return 0;
    if (weapon_item.find("Obsidian") != std::string_view::npos) return std::max(1, mult);
    if (weapon_item.find("Titanium") != std::string_view::npos || weapon_code == "HEAVY_BLADE") return 2;
    if (weapon_code == "RIFLE") return 3;
    if (weapon_code == "BLUNDERBUSS") return 2;
    return 1;
}

inline bool weapon_is_throwable(std::string_view weapon_code) {
    return weapon_code == "SHORT_BLADE" || weapon_code == "HEAVY_BLADE" || weapon_code == "PIKE";
}

// Equipment value scores for deciding upgrades / pickups / avoiding downgrades
inline double weapon_score(std::string_view weapon_code, std::string_view weapon_item) {
    if (weapon_code == "FISTS") return 0.0;
    bool titanium = (weapon_item.find("Titanium") != std::string_view::npos || weapon_code == "HEAVY_BLADE");
    bool obsidian = (weapon_item.find("Obsidian") != std::string_view::npos);
    double base = 10.0;
    if (weapon_code == "SHORT_BLADE") base = 10.0;
    else if (weapon_code == "HEAVY_BLADE") base = 36.0;
    else if (weapon_code == "PIKE") base = 27.0;
    else if (weapon_code == "LONGSWORD") base = 30.0;
    else if (weapon_code == "CLEAVER") base = 29.0;
    else if (weapon_code == "LANCE") base = 28.0;
    else if (weapon_code == "WHIP") base = 31.0;
    else if (weapon_code == "FLAIL") base = 32.0;
    else if (weapon_code == "CAT") base = 25.0;
    else base = 15.0;
    if (titanium && weapon_code != "HEAVY_BLADE") base += 24.0;
    if (obsidian) base += 12.0;
    return base;
}

inline double item_weapon_score(const std::string& weapon_code, const std::string& item_name) {
    std::string code = weapon_code;
    if (code.empty()) {
        if (item_name.find("TitaniumDagger") != std::string::npos) code = "HEAVY_BLADE";
        else if (item_name.find("Dagger") != std::string::npos) code = "SHORT_BLADE";
        else if (item_name.find("Spear") != std::string::npos) code = "PIKE";
        else if (item_name.find("Longsword") != std::string::npos) code = "LONGSWORD";
        else if (item_name.find("Broadsword") != std::string::npos) code = "CLEAVER";
        else if (item_name.find("Rapier") != std::string::npos) code = "LANCE";
        else if (item_name.find("Whip") != std::string::npos) code = "WHIP";
        else if (item_name.find("Flail") != std::string::npos) code = "FLAIL";
        else if (item_name.find("Cat") != std::string::npos) code = "CAT";
    }
    return weapon_score(code, item_name);
}

struct PlayerState {
    Pos pos{0, 0};
    int hp = 6;
    int max_hp = 6;
    Dir facing = DIR_RIGHT;
    int coins = 0;
    int multiplier = 1;
    std::string weapon = "SHORT_BLADE";
    std::string weapon_item = "WeaponDagger";
    std::string shovel = "ShovelBasic";
    std::string armor;
    std::string food;
    int foods = 0;
    int bombs = 1;
    std::string torch;
    bool in_water = false;
    bool invulnerable = false;
    bool throw_prepared = false;
    bool grabbed = false;

    int attack_damage() const { return weapon_base_damage(weapon, weapon_item, multiplier); }
    int dig_power() const { return shovel_power(shovel); }
    int defense() const { return armor_defense(armor); }
    int heal_amount() const { return food_heal(food); }
    int effective_damage_taken(int raw) const {
        if (raw <= 0) return 0;
        if (armor == "ArmorGi") return raw * 2;
        return std::max(1, raw - defense());
    }
};

struct EnemySpec {
    bool known = false;
    int max_hp = 2;
    int damage = 2;
    int interval = 1;
    int base_gold = 2;
    bool is_boss = false;
    bool uses_primed = false;
    bool passive = false;       // Shopkeeper / Green Slime
    bool orthogonal_only = true;
    bool diagonal_attack = false;
    bool grabs = false;
    bool floating = false;
    bool immune_traps = false;
    bool breaks_walls = false;
};

struct UnknownEnemyKnowledge {
    int observed_damage = 3;      // conservative default
    int observed_max_hp = 2;
    int min_move_gap = 1;         // conservative: assumes interval 1 until observed >= 2
    int move_samples = 0;
    int total_move_gap = 0;
    bool attacks_orthogonal = true;
    bool attacks_diagonal = true; // conservative until proven otherwise!
    int max_attack_range = 1;
    bool uses_primed = false;
    bool uses_signals = false;
    bool uses_telegraph = false;
    bool ever_moved = false;
    bool ever_damaged_us = false;
    bool melee_damaged_ortho = false;
    bool melee_damaged_diag = false;
    int non_melee_ortho_beats = 0;
    int non_melee_diag_beats = 0;
    int stationary_obs = 0;
    int hits_survived_seen = 0;
};

inline EnemySpec get_known_enemy_spec(std::string_view t) {
    EnemySpec s;
    s.known = true;
    if (t == "Shopkeeper") { s.max_hp = 9; s.damage = 0; s.interval = 1; s.base_gold = 0; s.passive = true; return s; }
    if (t == "Slime") { s.max_hp = 1; s.damage = 0; s.interval = 1; s.base_gold = 1; s.passive = true; return s; }
    if (t == "Slime2") { s.max_hp = 2; s.damage = 2; s.interval = 2; s.base_gold = 2; s.uses_primed = true; return s; }
    if (t == "Slime3") { s.max_hp = 1; s.damage = 1; s.interval = 1; s.base_gold = 2; return s; }
    if (t == "Skeleton") { s.max_hp = 1; s.damage = 1; s.interval = 2; s.base_gold = 2; s.uses_primed = true; return s; }
    if (t == "Skeleton2") { s.max_hp = 2; s.damage = 3; s.interval = 2; s.base_gold = 3; s.uses_primed = true; return s; }
    if (t == "Skeleton3") { s.max_hp = 3; s.damage = 4; s.interval = 2; s.base_gold = 4; s.uses_primed = true; return s; }
    if (t == "Bat") { s.max_hp = 1; s.damage = 1; s.interval = 2; s.base_gold = 2; s.floating = true; s.immune_traps = true; return s; }
    if (t == "Bat2") { s.max_hp = 1; s.damage = 2; s.interval = 1; s.base_gold = 3; s.floating = true; s.immune_traps = true; return s; }
    if (t == "Zombie") { s.max_hp = 1; s.damage = 2; s.interval = 2; s.base_gold = 1; s.uses_primed = true; return s; }
    if (t == "Monkey") { s.max_hp = 1; s.damage = 0; s.interval = 1; s.base_gold = 1; s.grabs = true; return s; }
    if (t == "Monkey2") { s.max_hp = 2; s.damage = 0; s.interval = 1; s.base_gold = 3; s.grabs = true; return s; }
    if (t == "Ghost") { s.max_hp = 1; s.damage = 2; s.interval = 1; s.base_gold = 2; s.floating = true; s.immune_traps = true; return s; }
    if (t == "Wraith") { s.max_hp = 1; s.damage = 1; s.interval = 1; s.base_gold = 2; s.floating = true; s.immune_traps = true; return s; }
    if (t == "Trapchest") { s.max_hp = 1; s.damage = 2; s.interval = 1; s.base_gold = 0; return s; }
    if (t == "Trapchest2") { s.max_hp = 1; s.damage = 3; s.interval = 1; s.base_gold = 0; return s; }
    if (t == "BatMiniboss") { s.max_hp = 2; s.damage = 3; s.interval = 2; s.base_gold = 10; s.is_boss = true; s.floating = true; s.immune_traps = true; return s; }
    if (t == "BatMiniboss2") { s.max_hp = 3; s.damage = 4; s.interval = 2; s.base_gold = 15; s.is_boss = true; s.floating = true; s.immune_traps = true; return s; }
    if (t == "Minotaur") { s.max_hp = 3; s.damage = 4; s.interval = 1; s.base_gold = 10; s.is_boss = true; s.breaks_walls = true; return s; }
    if (t == "Minotaur2") { s.max_hp = 5; s.damage = 5; s.interval = 1; s.base_gold = 15; s.is_boss = true; s.breaks_walls = true; return s; }
    if (t == "Dragon") { s.max_hp = 4; s.damage = 4; s.interval = 2; s.base_gold = 10; s.is_boss = true; s.immune_traps = true; s.breaks_walls = true; return s; }
    if (t == "Dragon2") { s.max_hp = 6; s.damage = 6; s.interval = 2; s.base_gold = 20; s.is_boss = true; s.immune_traps = true; s.breaks_walls = true; return s; }
    if (t == "PracticeWeaver") { s.max_hp = 3; s.damage = 2; s.interval = 6; s.base_gold = 0; s.orthogonal_only = false; s.diagonal_attack = true; return s; }
    // Midterm confirmed enemy: VariantA is stationary, 1 HP, 0 direct melee damage, 2 base gold, projects 1-tile FORMING->IMMINENT signal strike every 4 beats!
    if (t == "VariantA") { s.max_hp = 1; s.damage = 0; s.interval = 4; s.base_gold = 2; s.passive = true; return s; }
    s.known = false;
    s.max_hp = 3;
    s.damage = 3;
    s.interval = 1;
    s.base_gold = 3;
    s.orthogonal_only = false;
    s.diagonal_attack = true;
    return s;
}

struct EnemyObs {
    Pos pos{0, 0};
    std::string type;
    Dir facing = DIR_NONE;
    int hp = -1;       // -1 means not reported (so full hp!)
    int max_hp = -1;
    std::string telegraph;
    bool primed = false;
    bool headless = false;
    bool shield = false;
    bool grabbing = false;
    bool frozen = false;
    bool translucent = false;
    bool falling = false;

    // Derived / tracked across beats:
    int track_id = -1;
    int est_hp = 1;
    int est_max_hp = 1;
    int last_acted_beat = -999; // last beat we saw this enemy move/act
    Dir move_dir = DIR_NONE;    // inferred last movement direction
    int beats_seen_stationary = 0;
    bool known_type = true;
};

struct ChestObs {
    Pos pos{0, 0};
    std::string type;
    std::string container_kind; // "chest" or "crate"
    bool locked = false;
    bool suspected_mimic = false;
};

struct TrapObs {
    Pos pos{0, 0};
    std::string type;
    std::string visibility;
    std::string direction;
};

struct GroundItemObs {
    Pos pos{0, 0};
    std::string kind;        // COINS, WEAPON, ARMOR, FOOD, BOMB, TORCH, SHOVEL, NATIVE_ITEM
    std::string native_type;
    std::string weapon;
    std::string item;
    int amount = 0;          // 0 if omitted (small coin pile)

    std::string best_name() const {
        if (!native_type.empty()) return native_type;
        if (!item.empty()) return item;
        return weapon;
    }
};

struct ShopStockObs {
    Pos pos{0, 0};
    GroundItemObs drop;
    int price = 0;
    std::string currency; // "gold", "health", ""
};

struct SignalObs {
    Pos pos{0, 0};
    std::string stage; // "FORMING", "IMMINENT"
};

struct BombTracker {
    Pos pos{0, 0};
    int fuse = 3; // decrements each beat; explodes when fuse == 1 during the step!
    bool from_player = false;
};

struct TrackedEnemy {
    int track_id = 0;
    std::string type;
    Pos pos{0, 0};
    Pos prev_pos{0, 0};
    int last_seen_beat = -999;
    int last_acted_beat = -999;
    Dir move_dir = DIR_NONE;
    int beats_stationary = 0;
    int est_hp = 1;
    int est_max_hp = 1;
    bool primed_last = false;
    bool had_fire_tell = false;
    bool was_boss = false;
};

struct TileInfo {
    char tile = '?';
    std::string appearance;
};

struct WorldState {
    int turn_id = 0;
    int depth = 1;
    int beat = 1;
    int max_beats = 300;
    int beatmap_index = 0;
    double tempo = 1.0;
    bool descending = false;

    PlayerState player;
    Pos prev_player_pos{0, 0};
    int last_depth = -1;
    int last_beat = -1;
    int floor_turns = 0;

    // Persistent floor knowledge
    std::unordered_map<Pos, TileInfo, PosHash> tiles;
    std::unordered_set<Pos, PosHash> visible;
    std::unordered_set<Pos, PosHash> ever_seen; // Permanently records cells that were ever visible — prevents minimap edge oscillation!
    std::unordered_map<Pos, std::string, PosHash> minimap;
    std::unordered_map<Pos, TrapObs, PosHash> traps;
    std::unordered_map<Pos, std::string, PosHash> objects;
    std::unordered_map<Pos, GroundItemObs, PosHash> remembered_items;
    std::unordered_map<Pos, ShopStockObs, PosHash> remembered_stock;
    std::unordered_map<Pos, ChestObs, PosHash> remembered_chests;
    std::unordered_map<Pos, int, PosHash> goal_blacklist_until; // Prevents getting stuck on an unreachable/oscillating goal!

    // Current turn observations
    std::vector<EnemyObs> enemies;
    std::vector<Pos> silhouettes;
    std::vector<ChestObs> chests;
    std::vector<GroundItemObs> ground_items;
    std::vector<ShopStockObs> shop_stock;
    std::vector<Pos> active_bombs;
    std::vector<SignalObs> signals;

    // Derived trackers
    std::vector<BombTracker> tracked_bombs;
    std::vector<TrackedEnemy> tracked_enemies;
    int next_track_id = 1;

    // Pending trap states on player
    bool armed_spike = false;
    Pos armed_spike_pos{0, 0};
    bool armed_trapdoor = false;
    Pos armed_trapdoor_pos{0, 0};
    bool armed_travel_rune = false;
    Pos armed_travel_rune_pos{0, 0};
    int invuln_turns_est = 2; // precise tracking of remaining invulnerable turns

    // Last action info
    std::string last_action;
    bool last_moved = false;
    bool last_damaged = false;
    bool stairs_unlocked_event = false;
    bool penalty_room_active = false;
    int consecutive_waits = 0;
    std::unordered_map<Pos, int, PosHash> visited_count;
    std::vector<Pos> recent_positions;
    std::optional<Pos> last_goal_pos;
    std::string last_goal_tag;
    std::optional<Pos> thrown_weapon_hint;
    int stall_counter = 0;

    // Cross-floor online learning for unseen enemy types!
    std::unordered_map<std::string, UnknownEnemyKnowledge> unknown_knowledge;
    std::unordered_set<std::string> seen_boss_types_on_floor;

    // Discarded / intentionally dropped bad gear tiles to avoid picking up again
    std::unordered_map<Pos, int, PosHash> shop_unaffordable_tiles;

    void reset_floor() {
        tiles.clear();
        visible.clear();
        ever_seen.clear();
        minimap.clear();
        traps.clear();
        objects.clear();
        remembered_items.clear();
        remembered_stock.clear();
        remembered_chests.clear();
        goal_blacklist_until.clear();
        tracked_bombs.clear();
        tracked_enemies.clear();
        armed_spike = false;
        armed_trapdoor = false;
        armed_travel_rune = false;
        invuln_turns_est = 2;
        floor_turns = 0;
        consecutive_waits = 0;
        visited_count.clear();
        recent_positions.clear();
        last_goal_pos.reset();
        last_goal_tag.clear();
        thrown_weapon_hint.reset();
        stall_counter = 0;
        seen_boss_types_on_floor.clear();
        shop_unaffordable_tiles.clear();
        penalty_room_active = false;
        last_action.clear();
    }

    char tile_at(Pos p) const {
        auto it = tiles.find(p);
        return it == tiles.end() ? '?' : it->second.tile;
    }

    std::string appearance_at(Pos p) const {
        auto it = tiles.find(p);
        return it == tiles.end() ? std::string{} : it->second.appearance;
    }

    std::string minimap_at(Pos p) const {
        auto it = minimap.find(p);
        return it == minimap.end() ? std::string{} : it->second;
    }

    const TrapObs* trap_at(Pos p) const {
        auto it = traps.find(p);
        return it == traps.end() ? nullptr : &it->second;
    }

    const EnemyObs* solid_enemy_at(Pos p) const {
        for (const auto& e : enemies) {
            if (e.pos == p && !e.falling) return &e;
        }
        return nullptr;
    }

    const ChestObs* chest_at(Pos p) const {
        for (const auto& c : chests) {
            if (c.pos == p) return &c;
        }
        auto it = remembered_chests.find(p);
        return it == remembered_chests.end() ? nullptr : &it->second;
    }

    const ShopStockObs* stock_at(Pos p) const {
        for (const auto& s : shop_stock) {
            if (s.pos == p) return &s;
        }
        auto it = remembered_stock.find(p);
        return it == remembered_stock.end() ? nullptr : &it->second;
    }

    bool is_signal_imminent(Pos p) const {
        for (const auto& sig : signals) {
            if (sig.pos == p && sig.stage == "IMMINENT") return true;
        }
        return false;
    }

    bool is_signal_forming(Pos p) const {
        for (const auto& sig : signals) {
            if (sig.pos == p && sig.stage == "FORMING") return true;
        }
        return false;
    }

    int remaining_beats() const {
        return std::max(0, max_beats - beatmap_index);
    }

    // Update world from parsed JSON turn message
    void update(const Json& msg) {
        int new_depth = msg.get_int("depth", 1);
        int new_turn_id = msg.get_int("turn_id", 0);
        int new_beat = msg.get_int("beat", 1);

        bool new_floor = (last_depth != -1 && (new_depth != last_depth || new_beat < last_beat));
        if (last_depth == -1 || new_floor) {
            reset_floor();
        }
        last_depth = new_depth;
        last_beat = new_beat;
        turn_id = new_turn_id;
        depth = new_depth;
        beat = new_beat;
        max_beats = msg.get_int("max_beats", 300);
        beatmap_index = msg.get_int("beatmap_index", beat - 1);
        tempo = msg.get_double("tempo", 1.0);
        descending = msg.get_bool("descending", false);
        ++floor_turns;

        // Parse player
        prev_player_pos = player.pos;
        if (const Json* jp = msg.find("player")) {
            player.pos = {jp->get_int("x"), jp->get_int("y")};
            player.hp = jp->get_int("hp", 6);
            player.max_hp = jp->get_int("max_hp", 6);
            player.facing = parse_dir(jp->get_str("facing", "RIGHT"));
            player.coins = jp->get_int("coins", 0);
            player.multiplier = jp->get_int("multiplier", 1);
            player.weapon = jp->get_str("weapon", "SHORT_BLADE");
            player.weapon_item = jp->get_str("weapon_item", "WeaponDagger");
            player.shovel = jp->get_str("shovel", "ShovelBasic");
            player.armor = jp->get_str("armor", "");
            player.food = jp->get_str("food", "");
            player.foods = jp->get_int("foods", 0);
            player.bombs = jp->get_int("bombs", 0);
            player.torch = jp->get_str("torch", "");
            player.in_water = jp->get_bool("in_water", false);
            player.invulnerable = jp->get_bool("invulnerable", false);
            player.throw_prepared = jp->get_bool("throw_prepared", false);
            player.grabbed = jp->get_bool("grabbed", false);
        }
        if (floor_turns == 1) prev_player_pos = player.pos;
        last_moved = (player.pos != prev_player_pos);
        visited_count[player.pos]++;
        recent_positions.push_back(player.pos);
        if (recent_positions.size() > 16) recent_positions.erase(recent_positions.begin());
        if (player.weapon != "FISTS") thrown_weapon_hint.reset();
        else if (thrown_weapon_hint && visible.count(*thrown_weapon_hint) && dist_sq(*thrown_weapon_hint, player.pos) <= 9) {
            bool has_wep = false;
            for (const auto& gi : ground_items) {
                if (gi.pos == *thrown_weapon_hint && gi.kind == "WEAPON") { has_wep = true; break; }
            }
            if (!has_wep) thrown_weapon_hint.reset();
        }

        // Detect oscillation / stall (staying within a 2x2 box for >= 8 turns)
        if (recent_positions.size() >= 8) {
            int minx = 1e9, maxx = -1e9, miny = 1e9, maxy = -1e9;
            for (size_t i = recent_positions.size() - 8; i < recent_positions.size(); ++i) {
                minx = std::min(minx, recent_positions[i].x);
                maxx = std::max(maxx, recent_positions[i].x);
                miny = std::min(miny, recent_positions[i].y);
                maxy = std::max(maxy, recent_positions[i].y);
            }
            if (maxx - minx <= 1 && maxy - miny <= 1) stall_counter++;
            else stall_counter = 0;
        } else {
            stall_counter = 0;
        }

        // Advance tracked bomb fuses
        for (auto& b : tracked_bombs) b.fuse--;
        tracked_bombs.erase(
            std::remove_if(tracked_bombs.begin(), tracked_bombs.end(),
                           [](const BombTracker& b) { return b.fuse <= 0; }),
            tracked_bombs.end());

        // Process last_events
        last_damaged = false;
        stairs_unlocked_event = false;
        bool bomb_exploded_event = false;
        std::vector<Pos> terrain_blasted_cells;
        std::vector<Pos> melee_attacker_cells;
        if (const Json* jev = msg.find("last_events"); jev && jev->is_array()) {
            for (const auto& ev : jev->aval) {
                std::string kind = ev.get_str("kind");
                Pos epos{ev.get_int("x"), ev.get_int("y")};
                if (kind == "DAMAGE") {
                    last_damaged = true;
                    int dmg = ev.get_int("amount", 1);
                    std::string stype = ev.get_str("source_type");
                    const Json* scell = ev.find("source_cell");
                    if (scell && scell->is_array() && scell->aval.size() == 2) {
                        Pos sp{static_cast<int>(scell->aval[0].ival), static_cast<int>(scell->aval[1].ival)};
                        melee_attacker_cells.push_back(sp);
                        if (!stype.empty() && !get_known_enemy_spec(stype).known) {
                            auto& uk = unknown_knowledge[stype];
                            uk.ever_damaged_us = true;
                            int raw_est = dmg + player.defense();
                            uk.observed_damage = std::max(uk.observed_damage, raw_est);
                            int dx = std::abs(sp.x - epos.x);
                            int dy = std::abs(sp.y - epos.y);
                            int cheb = std::max(dx, dy);
                            int manh = dx + dy;
                            uk.max_attack_range = std::max(uk.max_attack_range, cheb);
                            if (dx == 1 && dy == 1) { uk.attacks_diagonal = true; uk.melee_damaged_diag = true; }
                            if (manh == 1) { uk.attacks_orthogonal = true; uk.melee_damaged_ortho = true; }
                        }
                    } else if (!stype.empty() && !get_known_enemy_spec(stype).known) {
                        auto& uk = unknown_knowledge[stype];
                        uk.ever_damaged_us = true;
                        uk.observed_damage = std::max(uk.observed_damage, dmg + player.defense());
                    }
                } else if (kind == "TERRAIN_BLASTED") {
                    terrain_blasted_cells.push_back(epos);
                } else if (kind == "TRAP_ARMED") {
                    std::string ttype = ev.get_str("type");
                    if (ttype == "SPIKE") { armed_spike = true; armed_spike_pos = epos; }
                    else if (ttype == "TRAPDOOR") { armed_trapdoor = true; armed_trapdoor_pos = epos; }
                    else if (ttype == "TRAVEL_RUNE") { armed_travel_rune = true; armed_travel_rune_pos = epos; }
                } else if (kind == "TRAP_TRIGGER") {
                    std::string ttype = ev.get_str("type");
                    if (ttype == "SPIKE" && epos == armed_spike_pos) armed_spike = false;
                    if (ttype == "TRAPDOOR" && epos == armed_trapdoor_pos) armed_trapdoor = false;
                    if (ttype == "TRAVEL_RUNE" && epos == armed_travel_rune_pos) armed_travel_rune = false;
                } else if (kind == "BOMB_PLACED") {
                    bool exists = false;
                    for (const auto& b : tracked_bombs) if (b.pos == epos) exists = true;
                    if (!exists) {
                        tracked_bombs.push_back({epos, 3, last_action == "USE_BOMB"});
                    }
                } else if (kind == "EXPLOSION") {
                    bomb_exploded_event = true;
                } else if (kind == "STAIRS_UNLOCKED") {
                    stairs_unlocked_event = true;
                } else if (kind == "ARENA_PENALTY_ROOM_OPENED" || kind == "ARENA_PENALTY_CLEARED") {
                    penalty_room_active = false;
                } else if (kind == "SIGNAL_STRIKE") {
                    // Mark nearby unknown enemies as signal users
                    for (const auto& te : tracked_enemies) {
                        if (!get_known_enemy_spec(te.type).known && manhattan(te.pos, player.pos) <= 5) {
                            unknown_knowledge[te.type].uses_signals = true;
                        }
                    }
                }
            }
        }
        // Clear armed traps if player moved away
        if (armed_spike && player.pos != armed_spike_pos) armed_spike = false;
        if (armed_trapdoor && player.pos != armed_trapdoor_pos) armed_trapdoor = false;
        if (armed_travel_rune && player.pos != armed_travel_rune_pos) armed_travel_rune = false;
        if (player.invulnerable) {
            if (last_damaged || floor_turns == 1) invuln_turns_est = 2;
            else invuln_turns_est = std::max(1, invuln_turns_est - 1);
        } else {
            invuln_turns_est = 0;
        }

        // Parse tiles
        if (const Json* jtiles = msg.find("tiles"); jtiles && jtiles->is_array()) {
            for (const auto& t : jtiles->aval) {
                Pos p{t.get_int("x"), t.get_int("y")};
                std::string ts = t.get_str("tile", "?");
                char ch = ts.empty() ? '?' : ts[0];
                std::string app = t.get_str("appearance", "");
                tiles[p] = {ch, app};
            }
        }

        // Parse visible
        visible.clear();
        if (const Json* jvis = msg.find("visible"); jvis && jvis->is_array()) {
            for (const auto& v : jvis->aval) {
                if (v.is_array() && v.aval.size() == 2) {
                    Pos vp{static_cast<int>(v.aval[0].ival), static_cast<int>(v.aval[1].ival)};
                    visible.insert(vp);
                    ever_seen.insert(vp);
                }
            }
        }

        // Parse minimap
        if (const Json* jm = msg.find("minimap"); jm && jm->is_array()) {
            for (const auto& m : jm->aval) {
                Pos p{m.get_int("x"), m.get_int("y")};
                minimap[p] = m.get_str("kind");
            }
        }

        // Parse traps
        if (const Json* jtr = msg.find("traps"); jtr && jtr->is_array()) {
            std::unordered_set<Pos, PosHash> seen_vis_traps;
            for (const auto& tr : jtr->aval) {
                TrapObs o;
                o.pos = {tr.get_int("x"), tr.get_int("y")};
                o.type = tr.get_str("type");
                o.visibility = tr.get_str("visibility");
                o.direction = tr.get_str("direction");
                traps[o.pos] = o;
                if (o.visibility == "visible") seen_vis_traps.insert(o.pos);
            }
            // Remove traps that are on visible tiles but no longer in traps (e.g. exploded)
            for (auto it = traps.begin(); it != traps.end();) {
                if (visible.count(it->first) && !seen_vis_traps.count(it->first) &&
                    (bomb_exploded_event || it->second.type == "BOMB_TRAP")) {
                    it = traps.erase(it);
                } else {
                    ++it;
                }
            }
        }

        // Parse objects
        if (const Json* jobj = msg.find("objects"); jobj && jobj->is_array()) {
            for (const auto& ob : jobj->aval) {
                objects[{ob.get_int("x"), ob.get_int("y")}] = ob.get_str("type");
            }
        }

        // Parse ground_items & update remembered
        ground_items.clear();
        std::unordered_set<Pos, PosHash> vis_item_pos;
        if (const Json* jgi = msg.find("ground_items"); jgi && jgi->is_array()) {
            for (const auto& gi : jgi->aval) {
                GroundItemObs o;
                o.pos = {gi.get_int("x"), gi.get_int("y")};
                o.kind = gi.get_str("kind");
                o.native_type = gi.get_str("native_type");
                o.weapon = gi.get_str("weapon");
                o.item = gi.get_str("item");
                o.amount = gi.get_int("amount", 0);
                ground_items.push_back(o);
                vis_item_pos.insert(o.pos);
                remembered_items[o.pos] = o;
            }
        }
        // Clear remembered items on visible lit tiles near player that are gone
        for (auto it = remembered_items.begin(); it != remembered_items.end();) {
            if (visible.count(it->first) && dist_sq(it->first, player.pos) <= 9 && !vis_item_pos.count(it->first)) {
                it = remembered_items.erase(it);
            } else {
                ++it;
            }
        }

        // Parse shop_stock
        shop_stock.clear();
        std::unordered_set<Pos, PosHash> vis_stock_pos;
        if (const Json* jss = msg.find("shop_stock"); jss && jss->is_array()) {
            for (const auto& ss : jss->aval) {
                ShopStockObs o;
                o.pos = {ss.get_int("x"), ss.get_int("y")};
                o.price = ss.get_int("price", 9999);
                o.currency = ss.get_str("currency", "");
                if (const Json* jd = ss.find("drop")) {
                    o.drop.pos = o.pos;
                    o.drop.kind = jd->get_str("kind");
                    o.drop.native_type = jd->get_str("native_type");
                    o.drop.weapon = jd->get_str("weapon");
                    o.drop.item = jd->get_str("item");
                    o.drop.amount = jd->get_int("amount", 1);
                }
                shop_stock.push_back(o);
                vis_stock_pos.insert(o.pos);
                remembered_stock[o.pos] = o;
            }
        }
        for (auto it = remembered_stock.begin(); it != remembered_stock.end();) {
            if (visible.count(it->first) && dist_sq(it->first, player.pos) <= 9 && !vis_stock_pos.count(it->first)) {
                it = remembered_stock.erase(it);
            } else {
                ++it;
            }
        }

        // Parse chests & detect mimics via minimap!
        chests.clear();
        std::unordered_set<Pos, PosHash> vis_chest_pos;
        if (const Json* jch = msg.find("chests"); jch && jch->is_array()) {
            for (const auto& ch : jch->aval) {
                ChestObs o;
                o.pos = {ch.get_int("x"), ch.get_int("y")};
                o.type = ch.get_str("type");
                o.container_kind = ch.get_str("container_kind", "chest");
                o.locked = ch.get_bool("locked", false);
                // Minimap insight: real chests paint "CHEST", crates paint "ENEMY", disguised mimics paint "FLOOR"!
                std::string mm = minimap_at(o.pos);
                if (o.container_kind == "chest" && !mm.empty() && mm != "CHEST") {
                    o.suspected_mimic = true;
                }
                chests.push_back(o);
                vis_chest_pos.insert(o.pos);
                remembered_chests[o.pos] = o;
            }
        }
        for (auto it = remembered_chests.begin(); it != remembered_chests.end();) {
            if (visible.count(it->first) && dist_sq(it->first, player.pos) <= 9 && !vis_chest_pos.count(it->first)) {
                it = remembered_chests.erase(it);
            } else {
                ++it;
            }
        }

        // Parse silhouettes
        silhouettes.clear();
        if (const Json* jsil = msg.find("silhouettes"); jsil && jsil->is_array()) {
            for (const auto& si : jsil->aval) {
                silhouettes.push_back({si.get_int("x"), si.get_int("y")});
            }
        }

        // Parse active_bombs & reconcile tracked_bombs
        active_bombs.clear();
        std::unordered_set<Pos, PosHash> obs_bomb_set;
        if (const Json* jbm = msg.find("active_bombs"); jbm && jbm->is_array()) {
            for (const auto& bm : jbm->aval) {
                Pos bp{bm.get_int("x"), bm.get_int("y")};
                active_bombs.push_back(bp);
                obs_bomb_set.insert(bp);
                bool found = false;
                for (const auto& tb : tracked_bombs) {
                    if (tb.pos == bp) { found = true; break; }
                }
                if (!found) {
                    // Newly spotted bomb; conservative fuse = 2 if not just placed
                    tracked_bombs.push_back({bp, 2, false});
                }
            }
        }
        // Remove tracked bombs that are in lit range but vanished
        tracked_bombs.erase(
            std::remove_if(tracked_bombs.begin(), tracked_bombs.end(),
                           [&](const BombTracker& tb) {
                               return visible.count(tb.pos) && dist_sq(tb.pos, player.pos) <= 9 && !obs_bomb_set.count(tb.pos);
                           }),
            tracked_bombs.end());

        // Parse signals
        signals.clear();
        if (const Json* jsig = msg.find("signals"); jsig && jsig->is_array()) {
            for (const auto& sg : jsig->aval) {
                signals.push_back({{sg.get_int("x"), sg.get_int("y")}, sg.get_str("stage")});
            }
        }

        // Parse enemies and match against tracked_enemies
        enemies.clear();
        if (const Json* jen = msg.find("enemies"); jen && jen->is_array()) {
            for (const auto& en : jen->aval) {
                EnemyObs e;
                e.pos = {en.get_int("x"), en.get_int("y")};
                e.type = en.get_str("type", "UnknownEnemy");
                e.facing = parse_dir(en.get_str("facing", ""));
                e.hp = en.get_int("hp", -1);
                e.max_hp = en.get_int("max_hp", -1);
                e.telegraph = en.get_str("telegraph", "");
                e.primed = en.get_bool("primed", false);
                e.headless = en.get_bool("headless", false);
                e.shield = en.get_bool("shield", false);
                e.grabbing = en.get_bool("grabbing", false);
                e.frozen = en.get_bool("frozen", false);
                e.translucent = en.get_bool("translucent", false);
                e.falling = en.get_bool("falling", false);

                EnemySpec sp = get_known_enemy_spec(e.type);
                e.known_type = sp.known;
                if (e.max_hp > 0) {
                    e.est_max_hp = e.max_hp;
                    e.est_hp = e.hp > 0 ? e.hp : e.max_hp;
                    if (!sp.known) {
                        unknown_knowledge[e.type].observed_max_hp = std::max(unknown_knowledge[e.type].observed_max_hp, e.max_hp);
                    }
                } else if (sp.known) {
                    e.est_max_hp = sp.max_hp;
                    e.est_hp = sp.max_hp;
                } else {
                    auto it = unknown_knowledge.find(e.type);
                    int mhp = (it != unknown_knowledge.end()) ? it->second.observed_max_hp : 2;
                    e.est_max_hp = mhp;
                    e.est_hp = mhp;
                }
                if (!sp.known && e.primed) {
                    unknown_knowledge[e.type].uses_primed = true;
                }
                if (!sp.known && (e.telegraph == "FORMING" || e.telegraph == "IMMINENT")) {
                    unknown_knowledge[e.type].uses_signals = true;
                } else if (!sp.known && !e.telegraph.empty() && e.telegraph != "STUNNED") {
                    unknown_knowledge[e.type].uses_telegraph = true;
                }
                if (sp.is_boss) seen_boss_types_on_floor.insert(e.type);
                enemies.push_back(std::move(e));
            }
        }
        match_tracked_enemies(terrain_blasted_cells, melee_attacker_cells, bomb_exploded_event);

        // Learn signal-using unknown enemies immediately upon seeing FORMING/IMMINENT near them!
        if (!signals.empty()) {
            for (const auto& e : enemies) {
                if (!e.known_type) {
                    if (e.telegraph == "FORMING" || e.telegraph == "IMMINENT") {
                        unknown_knowledge[e.type].uses_signals = true;
                    }
                    for (const auto& sg : signals) {
                        if (chebyshev(e.pos, sg.pos) <= 2) {
                            unknown_knowledge[e.type].uses_signals = true;
                            break;
                        }
                    }
                }
            }
        }
        // Learn if unknown enemy stood right next to player without dealing melee damage
        if (!last_damaged && invuln_turns_est == 0) {
            for (const auto& e : enemies) {
                if (!e.known_type) {
                    bool was_ortho = (manhattan(e.pos, prev_player_pos) == 1) || (manhattan(e.pos, player.pos) == 1);
                    bool was_diag = (chebyshev(e.pos, prev_player_pos) == 1 && e.pos != prev_player_pos && manhattan(e.pos, prev_player_pos) != 1);
                    for (const auto& te : tracked_enemies) {
                        if (te.track_id == e.track_id) {
                            if (manhattan(te.prev_pos, player.pos) == 1 || manhattan(te.prev_pos, prev_player_pos) == 1) was_ortho = true;
                            else if (chebyshev(te.prev_pos, player.pos) == 1 && te.prev_pos != player.pos) was_diag = true;
                            break;
                        }
                    }
                    if (was_ortho) unknown_knowledge[e.type].non_melee_ortho_beats++;
                    if (was_diag) unknown_knowledge[e.type].non_melee_diag_beats++;
                }
            }
        }
        for (const auto& e : enemies) {
            if (!e.known_type && e.beats_seen_stationary >= 2) {
                unknown_knowledge[e.type].stationary_obs++;
            }
        }

        // Detect penalty room (5x5 inner surrounded by 's' stone walls at radius 3 around spawn (0,0))
        if (floor_turns <= 3 && depth >= 2) {
            int stone_ring = 0;
            for (int d = -3; d <= 3; ++d) {
                if (tile_at({d, -3}) == 's') ++stone_ring;
                if (tile_at({d, 3}) == 's') ++stone_ring;
                if (tile_at({-3, d}) == 's') ++stone_ring;
                if (tile_at({3, d}) == 's') ++stone_ring;
            }
            if (stone_ring >= 10) penalty_room_active = true;
        }
    }

    void match_tracked_enemies(const std::vector<Pos>& terrain_blasted,
                               const std::vector<Pos>& melee_attackers,
                               bool bomb_exploded) {
        std::vector<bool> used_old(tracked_enemies.size(), false);
        std::vector<TrackedEnemy> next_tracked;

        // Greedy match by exact same pos first, then distance 1, then distance 2
        for (int max_d = 0; max_d <= 2; ++max_d) {
            for (auto& e : enemies) {
                if (e.track_id != -1) continue;
                int best_idx = -1;
                int best_score = 9999;
                for (size_t i = 0; i < tracked_enemies.size(); ++i) {
                    if (used_old[i]) continue;
                    const auto& old = tracked_enemies[i];
                    if (old.type != e.type) continue;
                    int age = beat - old.last_seen_beat;
                    if (age <= 0 || age > 4) continue;
                    int d = manhattan(old.pos, e.pos);
                    int ch = chebyshev(old.pos, e.pos);
                    if (ch > max_d || d > max_d * 2) continue;
                    if (d > age * 2) continue;
                    int sc = d * 10 + age;
                    if (sc < best_score) {
                        best_score = sc;
                        best_idx = static_cast<int>(i);
                    }
                }
                if (best_idx >= 0) {
                    used_old[best_idx] = true;
                    const auto& old = tracked_enemies[best_idx];
                    e.track_id = old.track_id;
                    e.last_acted_beat = old.last_acted_beat;
                    e.move_dir = old.move_dir;
                    e.beats_seen_stationary = old.beats_stationary;

                    bool acted_in_place = false;
                    // Red Dragon firing fireball counts as acting on beat - 1!
                    if (old.had_fire_tell && e.telegraph != "FIRE") {
                        acted_in_place = true;
                    }
                    // Melee attacker stayed in place while attacking us
                    for (const auto& mc : melee_attackers) {
                        if (mc == e.pos) acted_in_place = true;
                    }
                    // Dragon dug a wall in place (no bomb explosion)
                    if (!bomb_exploded && (e.type == "Dragon" || e.type == "Dragon2")) {
                        for (const auto& tb : terrain_blasted) {
                            if (manhattan(tb, e.pos) == 1) acted_in_place = true;
                        }
                    }

                    if (e.pos != old.pos) {
                        int gap = (beat - 1) - old.last_acted_beat;
                        if (!e.known_type) {
                            auto& uk = unknown_knowledge[e.type];
                            uk.ever_moved = true;
                            int inferred_gap = 0;
                            if (old.last_acted_beat > 0 && gap >= 1 && gap <= 6) {
                                inferred_gap = gap;
                            } else if (old.beats_stationary >= 1 && old.beats_stationary <= 5) {
                                // First observed move after resting >=1 beat immediately proves cadence >= 2!
                                inferred_gap = old.beats_stationary + 1;
                            }
                            if (inferred_gap >= 1) {
                                uk.move_samples++;
                                uk.total_move_gap += inferred_gap;
                                if (uk.move_samples == 1) uk.min_move_gap = inferred_gap;
                                else uk.min_move_gap = std::min(uk.min_move_gap, inferred_gap);
                            }
                        }
                        e.last_acted_beat = beat - 1;
                        e.beats_seen_stationary = 0;
                        int dx = e.pos.x - old.pos.x;
                        int dy = e.pos.y - old.pos.y;
                        if (dx > 0 && dy == 0) e.move_dir = DIR_RIGHT;
                        else if (dx < 0 && dy == 0) e.move_dir = DIR_LEFT;
                        else if (dy > 0 && dx == 0) e.move_dir = DIR_DOWN;
                        else if (dy < 0 && dx == 0) e.move_dir = DIR_UP;
                    } else if (acted_in_place) {
                        e.last_acted_beat = beat - 1;
                        e.beats_seen_stationary = 0;
                    } else {
                        e.beats_seen_stationary++;
                    }
                    TrackedEnemy nt = old;
                    nt.prev_pos = old.pos;
                    nt.pos = e.pos;
                    nt.last_seen_beat = beat;
                    nt.last_acted_beat = e.last_acted_beat;
                    nt.move_dir = e.move_dir;
                    nt.beats_stationary = e.beats_seen_stationary;
                    nt.est_hp = e.est_hp;
                    nt.est_max_hp = e.est_max_hp;
                    nt.primed_last = e.primed;
                    nt.had_fire_tell = (e.telegraph == "FIRE");
                    next_tracked.push_back(nt);
                }
            }
        }
        // Assign new track IDs for unmatched enemies
        for (auto& e : enemies) {
            if (e.track_id != -1) continue;
            e.track_id = next_track_id++;
            TrackedEnemy nt;
            nt.track_id = e.track_id;
            nt.type = e.type;
            nt.pos = e.pos;
            nt.prev_pos = e.pos;
            nt.last_seen_beat = beat;
            nt.last_acted_beat = -999;
            nt.est_hp = e.est_hp;
            nt.est_max_hp = e.est_max_hp;
            nt.primed_last = e.primed;
            nt.had_fire_tell = (e.telegraph == "FIRE");
            nt.was_boss = get_known_enemy_spec(e.type).is_boss;
            next_tracked.push_back(nt);
        }
        // Keep recently unseen enemies in memory (up to 15 beats) so pillar occlusion never makes us forget a boss/guard!
        for (size_t i = 0; i < tracked_enemies.size(); ++i) {
            if (!used_old[i] && beat - tracked_enemies[i].last_seen_beat <= 15) {
                if (!visible.count(tracked_enemies[i].pos) || dist_sq(tracked_enemies[i].pos, player.pos) > 16) {
                    next_tracked.push_back(tracked_enemies[i]);
                }
            }
        }
        tracked_enemies = std::move(next_tracked);
    }
};

}  // namespace pv
