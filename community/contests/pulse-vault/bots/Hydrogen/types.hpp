#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace pv {

struct Pos {
    int x = 0;
    int y = 0;
    bool operator==(const Pos& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Pos& o) const { return !(*this == o); }
    bool operator<(const Pos& o) const { return y != o.y ? y < o.y : x < o.x; }
};

inline int manhattan(Pos a, Pos b) {
    return std::abs(a.x - b.x) + std::abs(a.y - b.y);
}

inline int dist_sq(Pos a, Pos b) {
    int dx = a.x - b.x;
    int dy = a.y - b.y;
    return dx * dx + dy * dy;
}

enum class Dir : int { UP = 0, DOWN = 1, LEFT = 2, RIGHT = 3 };

inline constexpr std::array<Dir, 4> ALL_DIRS = {Dir::UP, Dir::DOWN, Dir::LEFT, Dir::RIGHT};

inline Pos dir_vec(Dir d) {
    switch (d) {
        case Dir::UP: return {0, -1};
        case Dir::DOWN: return {0, 1};
        case Dir::LEFT: return {-1, 0};
        case Dir::RIGHT: return {1, 0};
    }
    return {0, 0};
}

inline Pos step_pos(Pos p, Dir d, int dist = 1) {
    Pos v = dir_vec(d);
    return {p.x + v.x * dist, p.y + v.y * dist};
}

inline std::string_view dir_name(Dir d) {
    switch (d) {
        case Dir::UP: return "UP";
        case Dir::DOWN: return "DOWN";
        case Dir::LEFT: return "LEFT";
        case Dir::RIGHT: return "RIGHT";
    }
    return "RIGHT";
}

inline std::optional<Dir> parse_dir(std::string_view s) {
    if (s == "UP") return Dir::UP;
    if (s == "DOWN") return Dir::DOWN;
    if (s == "LEFT") return Dir::LEFT;
    if (s == "RIGHT") return Dir::RIGHT;
    return std::nullopt;
}

inline std::string move_action_str(Dir d) {
    return std::string("MOVE_") + std::string(dir_name(d));
}

inline std::string throw_action_str(Dir d) {
    return std::string("THROW_") + std::string(dir_name(d));
}

inline bool is_walkable_tile(char t) {
    return t == '.' || t == '/' || t == '-' || t == '<' || t == '>' ||
           t == '~' || t == 'w' || t == 'i' || t == 'f';
}

inline bool is_water_tile(char t) {
    return t == '~' || t == 'w';
}

inline int dig_power_needed(char t) {
    switch (t) {
        case 'd': return 1;
        case 's': return 2;
        case 'c': return 3;
        case 'g':
        case 'G': return 4;
        default: return 999;
    }
}

struct WeaponSpec {
    std::string pattern; // melee, sweep, line, reach, lunge, cat, whip, flail, fists
    int power = 1;
    bool throwable = false;
    bool is_obsidian = false;
};

inline WeaponSpec resolve_weapon(std::string_view weapon_enum, std::string_view weapon_item) {
    WeaponSpec spec;
    if (weapon_enum == "FISTS" || weapon_item == "Fists") {
        spec.pattern = "fists";
        spec.power = 0;
        return spec;
    }
    if (weapon_enum == "SHORT_BLADE") { spec.pattern = "melee"; spec.power = 1; spec.throwable = true; }
    else if (weapon_enum == "HEAVY_BLADE") { spec.pattern = "melee"; spec.power = 2; spec.throwable = true; }
    else if (weapon_enum == "PIKE") { spec.pattern = "reach"; spec.power = 1; spec.throwable = true; }
    else if (weapon_enum == "LONGSWORD") { spec.pattern = "line"; spec.power = 1; }
    else if (weapon_enum == "CLEAVER") { spec.pattern = "sweep"; spec.power = 1; }
    else if (weapon_enum == "LANCE") { spec.pattern = "lunge"; spec.power = 1; }
    else if (weapon_enum == "CAT") { spec.pattern = "cat"; spec.power = 1; }
    else if (weapon_enum == "WHIP") { spec.pattern = "whip"; spec.power = 1; }
    else if (weapon_enum == "FLAIL") { spec.pattern = "flail"; spec.power = 1; }
    else { spec.pattern = "melee"; spec.power = 1; }

    if (weapon_item.find("Titanium") != std::string_view::npos) {
        spec.power = 2;
    } else if (weapon_item.find("Obsidian") != std::string_view::npos) {
        spec.is_obsidian = true;
    }
    return spec;
}

inline int score_weapon(std::string_view weapon_enum, std::string_view weapon_item) {
    if (weapon_enum == "FISTS" || weapon_item == "Fists") return 0;
    auto spec = resolve_weapon(weapon_enum, weapon_item);
    int base = 10;
    if (spec.pattern == "melee") base = (spec.power >= 2 ? 42 : 12);
    else if (spec.pattern == "reach") base = 32;
    else if (spec.pattern == "line") base = 40;
    else if (spec.pattern == "sweep") base = 38;
    else if (spec.pattern == "lunge") base = 33;
    else if (spec.pattern == "cat") base = 29;
    else if (spec.pattern == "whip") base = 35;
    else if (spec.pattern == "flail") base = 36;

    if (spec.power >= 2 && spec.pattern != "melee") {
        base += 20;
    }
    if (spec.is_obsidian) {
        base += 10;
    }
    return base;
}

inline int shovel_power(std::string_view shovel) {
    if (shovel == "ShovelCrystal") return 3;
    if (shovel == "ShovelTitanium") return 2;
    if (shovel == "ShovelBasic") return 1;
    return 1;
}

inline int armor_power(std::string_view armor) {
    if (armor == "ArmorHeavyplate") return 4;
    if (armor == "ArmorPlatemail") return 3;
    if (armor == "ArmorChainmail") return 2;
    if (armor == "ArmorLeather") return 1;
    return 0;
}

inline int food_heal(std::string_view food) {
    if (food == "Food4") return 8;
    if (food == "Food3") return 6;
    if (food == "Food2") return 4;
    if (food == "Food1") return 2;
    return 0;
}

inline int torch_score(std::string_view torch) {
    if (torch == "Torch3") return 3;
    if (torch == "Torch2") return 2;
    if (torch == "Torch1") return 1;
    return 0;
}

struct EnemyInfo {
    Pos pos;
    std::string type;
    std::string facing;
    std::string telegraph;
    int hp = -1;
    int max_hp = -1;
    bool primed = false;
    bool headless = false;
    bool shield = false;
    bool grabbing = false;
    bool frozen = false;
    bool translucent = false;
    bool falling = false;
};

struct EnemySpec {
    int default_hp = 2;
    int damage = 3;
    int interval = 1;
    int gold = 2;
    bool is_boss = false;
    bool floating = false;
    bool is_shopkeeper = false;
    bool is_monkey = false;
    bool is_known = false;
};

inline EnemySpec get_enemy_spec(std::string_view type) {
    if (type == "Shopkeeper") return {9, 0, 1, 0, false, false, true, false, true};
    if (type == "Slime") return {1, 0, 999, 1, false, false, false, false, true};
    if (type == "VariantA") return {1, 0, 999, 2, false, false, false, false, true};
    if (type == "Slime2") return {2, 2, 2, 2, false, false, false, false, true};
    if (type == "Slime3") return {1, 1, 1, 2, false, false, false, false, true};
    if (type == "Skeleton") return {1, 1, 2, 2, false, false, false, false, true};
    if (type == "Skeleton2") return {2, 3, 2, 3, false, false, false, false, true};
    if (type == "Skeleton3") return {3, 4, 2, 4, false, false, false, false, true};
    if (type == "Bat") return {1, 1, 2, 2, false, true, false, false, true};
    if (type == "Bat2") return {1, 2, 1, 3, false, true, false, false, true};
    if (type == "Monkey") return {1, 0, 1, 1, false, false, false, true, true};
    if (type == "Monkey2") return {2, 0, 1, 3, false, false, false, true, true};
    if (type == "Ghost") return {1, 2, 1, 2, false, true, false, false, true};
    if (type == "Zombie") return {1, 2, 2, 1, false, false, false, false, true};
    if (type == "Wraith") return {1, 1, 1, 2, false, true, false, false, true};
    if (type == "Trapchest") return {1, 2, 1, 0, false, false, false, false, true};
    if (type == "Trapchest2") return {1, 3, 1, 0, false, false, false, false, true};
    if (type == "BatMiniboss") return {2, 3, 2, 10, true, true, false, false, true};
    if (type == "BatMiniboss2") return {3, 4, 2, 15, true, true, false, false, true};
    if (type == "Dragon") return {4, 4, 2, 10, true, false, false, false, true};
    if (type == "Dragon2") return {6, 6, 2, 20, true, false, false, false, true};
    if (type == "Minotaur") return {3, 4, 1, 10, true, false, false, false, true};
    if (type == "Minotaur2") return {5, 5, 1, 15, true, false, false, false, true};
    // Unknown enemy: treat conservatively as fast, dangerous!
    return {3, 4, 1, 5, false, false, false, false, false};
}

struct TrapInfo {
    Pos pos;
    std::string type;
    std::string direction;
    bool visible = false;
};

struct ChestInfo {
    Pos pos;
    std::string type;
    std::string container_kind; // "chest" or "crate"
    bool locked = false;
};

struct GroundItem {
    Pos pos;
    std::string kind;
    std::string native_type;
    std::string weapon;
    std::string item;
    int amount = 0;
};

struct ShopItem {
    Pos pos;
    std::string kind;
    std::string native_type;
    std::string weapon;
    std::string item;
    int price = 0;
    std::string currency;
};

struct SignalInfo {
    Pos pos;
    std::string stage; // "FORMING" or "IMMINENT"
};

struct PlayerState {
    Pos pos;
    int hp = 6;
    int max_hp = 6;
    std::string facing;
    std::string weapon = "SHORT_BLADE";
    std::string weapon_item = "WeaponDagger";
    std::string shovel = "ShovelBasic";
    std::string armor;
    std::string food;
    int foods = 0;
    int bombs = 1;
    int coins = 0;
    int multiplier = 1;
    bool in_water = false;
    bool invulnerable = false;
    bool throw_prepared = false;
    bool grabbed = false;
    std::string torch;

    int weapon_damage() const {
        if (weapon == "FISTS" || weapon_item == "Fists") return 0;
        auto spec = resolve_weapon(weapon, weapon_item);
        int p = spec.is_obsidian ? multiplier : spec.power;
        if (armor == "ArmorGi") p *= 2;
        return p;
    }
};

struct TileCell {
    char tile = '?';
    std::string appearance;
};

struct TurnObservation {
    int turn_id = 0;
    int depth = 1;
    int beat = 1;
    int max_beats = 100;
    int tempo = 1;
    bool descending = false;
    PlayerState player;
    std::map<Pos, TileCell> tiles;
    std::set<Pos> visible;
    std::map<Pos, std::string> minimap; // kind
    std::vector<EnemyInfo> enemies;
    std::vector<Pos> silhouettes;
    std::vector<ChestInfo> chests;
    std::vector<TrapInfo> traps;
    std::vector<GroundItem> ground_items;
    std::vector<ShopItem> shop_stock;
    std::vector<Pos> active_bombs;
    std::vector<SignalInfo> signals;
    bool has_damage_event = false;
    bool has_blocked_damage = false;
    std::vector<std::pair<Pos, std::string>> damage_sources;
    std::set<Pos> trap_armed_pos;
    std::set<Pos> trap_triggered_pos;
    bool bounce_blocked_last = false;
    Pos bounce_plate_last{};
};

} // namespace pv
