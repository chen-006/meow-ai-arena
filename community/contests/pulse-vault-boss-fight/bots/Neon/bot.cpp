#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

using nlohmann::json;

namespace {

constexpr int H_MAX = 15;
constexpr int W_MAX = 19;
constexpr int INF = 1e9;

struct Dir {
    const char* name;
    const char* throw_name;
    int dx;
    int dy;
};

constexpr std::array<Dir, 4> DIRS{{
    {"UP", "THROW_UP", 0, -1},
    {"RIGHT", "THROW_RIGHT", 1, 0},
    {"DOWN", "THROW_DOWN", 0, 1},
    {"LEFT", "THROW_LEFT", -1, 0},
}};

inline int manhattan(int x1, int y1, int x2, int y2) {
    return std::abs(x1 - x2) + std::abs(y1 - y2);
}

inline int chebyshev(int x1, int y1, int x2, int y2) {
    return std::max(std::abs(x1 - x2), std::abs(y1 - y2));
}

struct Pos {
    int x = -1;
    int y = -1;
    bool valid() const { return x >= 0 && y >= 0; }
    bool operator==(const Pos& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Pos& o) const { return !(*this == o); }
};

int armor_from_items(const std::vector<std::string>& items) {
    int ar = 0;
    for (const auto& it : items) {
        if (it == "armor") ar = std::max(ar, 1);
        else if (it == "chainmail") ar = std::max(ar, 2);
        else if (it == "platemail") ar = std::max(ar, 3);
        else if (it == "heavyplate") ar = std::max(ar, 4);
    }
    return ar;
}

bool has_heavyplate(const std::vector<std::string>& items) {
    for (const auto& it : items) {
        if (it == "heavyplate") return true;
    }
    return false;
}

int weapon_base_damage(const std::string& w) {
    if (w == "fists") return 0;
    if (w == "blade" || w.rfind("titanium_", 0) == 0) return 2;
    return 1;
}

bool is_throwable_weapon(const std::string& w) {
    return w == "basic" || w == "blade" || w == "spear" || w == "titanium_spear";
}

int food_heal_amount(const std::string& item) {
    if (item == "apple") return 2;
    if (item == "cheese") return 4;
    if (item == "chicken") return 6;
    if (item == "ham") return 8;
    return 0;
}

int enemy_raw_damage(const std::string& kind) {
    if (kind == "WHITE_SKELETON" || kind == "WHITE_ARMORED_SKELETON") return 1;
    if (kind == "YELLOW_SKELETON" || kind == "YELLOW_ARMORED_SKELETON" || kind == "HELLHOUND") return 3;
    if (kind == "BLACK_SKELETON" || kind == "YELLOW_SKELETON_MAGE" || kind == "YELLOW_SKELETON_KNIGHT" ||
        kind == "GREEN_DRAGON" || kind == "LIGHT_MINOTAUR" || kind == "RIFT_SPECTER") return 4;
    if (kind == "BLACK_ARMORED_SKELETON" || kind == "BLACK_SKELETON_MAGE" || kind == "RED_DRAGON" ||
        kind == "HEAVY_MINOTAUR" || kind == "OGRE") return 5;
    if (kind == "BLACK_SKELETON_KNIGHT" || kind == "BLUE_DRAGON") return 6;
    if (kind == "WHITE_SKELETON_MAGE" || kind == "WHITE_SKELETON_KNIGHT" || kind == "MUMMY") return 2;
    if (kind == "BAT" || kind == "RED_BAT" || kind == "BLACK_BAT" || kind == "GREEN_BAT" ||
        kind == "GIANT_BAT" || kind == "BROWN_DIREBAT") return 2;
    if (kind == "BELL_WARDEN" || kind == "CONDUCTOR") return 4;
    return 3;
}

int enemy_base_period(const std::string& kind) {
    if (kind == "WHITE_SKELETON_KNIGHT" || kind == "YELLOW_SKELETON_KNIGHT" || kind == "BLACK_SKELETON_KNIGHT" ||
        kind == "RED_BAT" || kind == "BLACK_BAT" || kind == "GREEN_BAT" ||
        kind == "MONKEY" || kind == "WHITE_MONKEY") return 1;
    if (kind == "OGRE") return 4;
    if (kind == "STONE_GARGOYLE" || kind == "BELL" || kind == "COFFIN") return 0;
    return 2;
}

bool is_miniboss(const std::string& kind) {
    return kind == "HEAVY_MINOTAUR" || kind == "RIFT_SPECTER" || kind == "OGRE" || kind == "BLUE_DRAGON";
}

bool is_static_prop(const std::string& kind) {
    return kind == "BELL" || kind == "COFFIN";
}

bool is_bat_kind(const std::string& kind) {
    return kind == "BAT" || kind == "RED_BAT" || kind == "BLACK_BAT" || kind == "GREEN_BAT" ||
           kind == "GIANT_BAT" || kind == "BROWN_DIREBAT";
}

bool is_mage_kind(const std::string& kind) {
    return kind == "WHITE_SKELETON_MAGE" || kind == "YELLOW_SKELETON_MAGE" || kind == "BLACK_SKELETON_MAGE";
}

bool is_minotaur_kind(const std::string& kind) {
    return kind == "LIGHT_MINOTAUR" || kind == "HEAVY_MINOTAUR";
}

bool is_8dir_enemy(const std::string& kind) {
    return kind == "RIFT_SPECTER" || kind == "HELLHOUND" || kind == "GREEN_BAT" ||
           kind == "BELL_WARDEN" || kind == "CONDUCTOR";
}

bool is_monkey_kind(const std::string& kind) {
    return kind == "MONKEY" || kind == "WHITE_MONKEY";
}

bool is_knight_kind(const std::string& kind) {
    return kind == "WHITE_SKELETON_KNIGHT" || kind == "YELLOW_SKELETON_KNIGHT" || kind == "BLACK_SKELETON_KNIGHT";
}

bool is_skeleton_beheadable(const std::string& kind) {
    return kind == "YELLOW_SKELETON" || kind == "BLACK_SKELETON" ||
           kind == "YELLOW_ARMORED_SKELETON" || kind == "BLACK_ARMORED_SKELETON";
}

struct Player {
    std::string id;
    int x = 0, y = 0;
    int hp = 0, max_hp = 0;
    std::string weapon = "basic";
    int armor = 0;
    bool heavyplate = false;
    int bombs = 0;
    std::array<std::string, 2> consumables{"", ""};
    std::array<int, 2> consumables_count{0, 0};
    int last_move_dir = -1;
    bool frozen = false;
    int frozen_beats = 0;
    bool inverted = false;
    int inverted_beats = 0;
    bool invulnerable = false;
    int invulnerable_beats = 0;
    int grabbed_by = -1;
    bool alive() const { return hp > 0; }
};

struct Enemy {
    int id = -1;
    std::string kind;
    int x = 0, y = 0;
    int hp = 0, max_hp = 0;
    bool invulnerable = false;
    bool stunned = false;
    bool frozen = false;
    bool shield = false;
    int facing_dx = 0, facing_dy = 0;
    bool headless = false;
    int headless_dx = 0, headless_dy = 0;
    bool charging = false;
    int charge_dx = 0, charge_dy = 0;
    std::string grabbing;
    std::string telegraph;
    int tel_resolves_on = -1;
    int tel_through_turn = -1;
    int tel_radius = -1;
    int tel_range = -1;
    Pos tel_target;
    Pos tel_from;
    int tel_dx = 0, tel_dy = 0;
    std::string tel_stage;
    Pos tel_lead_center;
    Pos tel_partner_center;
    int tel_lead_resolves_on = -1;
    int tel_partner_resolves_on = -1;
    int tel_wind_dx = 0, tel_wind_dy = 0;
    std::vector<Pos> tel_cells;
    int act_prob = 2; // 0 = resting, 1 = uncertain, 2 = acting
};

struct Bell {
    int x = 0, y = 0;
    std::string kind;
    std::string state;
    bool rung = false;
    bool broken = false;
};

struct ActiveBomb {
    int x = 0, y = 0;
    int resolves_on = -1;
};

struct GroundItem {
    std::string kind;
    std::string weapon;
    int x = 0, y = 0;
    bool requires_exit = false;
};

struct FieldWarning {
    bool active = false;
    std::string kind;
    int resolves_on = -1;
    std::vector<Pos> cells;
    std::vector<Pos> centers;
};

struct World {
    int turn_id = 1;
    int max_beats = 240;
    std::string level;
    std::string stage;
    int phase = 1;
    int H = 0, W = 0;
    std::vector<std::string> map;
    Player lead;
    Player partner;
    bool has_partner = false;
    std::vector<Enemy> enemies;
    std::vector<Pos> fires;
    bool fire_grid[H_MAX][W_MAX]{};
    std::vector<ActiveBomb> bombs;
    std::vector<GroundItem> ground_items;

    // Ringer encounter
    std::vector<Bell> bells;
    int target_bell = -1;
    Pos gong;
    int armor_damage = 0;
    bool has_wake_gate = false;
    int wake_kills = 0;
    int wake_required = 0;

    // Duet encounter
    bool entrance_done = false;
    std::vector<Pos> entrance_tiles;
    std::vector<std::pair<Pos, Pos>> button_pairs;
    int completed_buttons = 0;
    int total_buttons = 4;
    bool has_stage_bomb = false;
    Pos stage_bomb_pos;
    int stage_bomb_resolves_on = -1;
    bool lute_on_ground = false;
    bool lute_on_stage = false;
    Pos lute_pos;
    std::string lute_holder;
    FieldWarning field_warning;

    int warden_idx = -1;
    int conductor_idx = -1;

    bool in_bounds(int x, int y) const {
        return x >= 0 && x < W && y >= 0 && y < H;
    }
    bool walkable_tile(int x, int y) const {
        if (!in_bounds(x, y)) return false;
        return map[y][x] == '.';
    }
    bool blocks_projectile(int x, int y) const {
        if (!in_bounds(x, y)) return true;
        char c = map[y][x];
        return c == '#' || c == 'O' || c == 'B' || c == 'C' || c == 'D' || c == 'S' || c == 'G';
    }
    int enemy_at(int x, int y, bool ignore_static = true) const {
        for (int i = 0; i < (int)enemies.size(); ++i) {
            if (ignore_static && is_static_prop(enemies[i].kind)) continue;
            if (enemies[i].x == x && enemies[i].y == y) return i;
        }
        return -1;
    }
};

struct EnemyTrack {
    int last_x = -1, last_y = -1;
    int last_acted_turn = -1;
    int first_seen_turn = -1;
    bool was_stunned_or_frozen = false;
};

struct BotMemory {
    std::string last_stage;
    std::unordered_map<int, EnemyTrack> tracks;
    int feared_until = -1;
    int last_turn = 0;
    int prev_lx = -1, prev_ly = -1;
    int prev_px = -1, prev_py = -1;
    int last_cond_hp = 6;
    int last_cond_hit_turn = 0;
    int last_completed_buttons = 0;
    int last_btn_turn = 0;
    int p2_start_turn = 0;
    std::vector<std::string> cached_map;
    int dist_matrix[H_MAX * W_MAX][H_MAX * W_MAX];
    bool dist_ready = false;

    void reset_for_stage(const std::string& st) {
        last_stage = st;
        tracks.clear();
        feared_until = -1;
        prev_lx = prev_ly = prev_px = prev_py = -1;
        last_cond_hp = 6;
        last_cond_hit_turn = 0;
        last_completed_buttons = 0;
        last_btn_turn = 0;
        p2_start_turn = 0;
        dist_ready = false;
    }

    void ensure_dist_matrix(const World& w) {
        if (dist_ready && cached_map == w.map) return;
        cached_map = w.map;
        int N = w.H * w.W;
        for (int i = 0; i < N; ++i)
            for (int j = 0; j < N; ++j)
                dist_matrix[i][j] = INF;
        std::vector<int> q(N);
        for (int sy = 0; sy < w.H; ++sy) {
            for (int sx = 0; sx < w.W; ++sx) {
                if (!w.walkable_tile(sx, sy)) continue;
                int s = sy * w.W + sx;
                dist_matrix[s][s] = 0;
                int head = 0, tail = 0;
                q[tail++] = s;
                while (head < tail) {
                    int u = q[head++];
                    int ux = u % w.W, uy = u / w.W;
                    int ud = dist_matrix[s][u];
                    for (const auto& d : DIRS) {
                        int vx = ux + d.dx, vy = uy + d.dy;
                        if (w.walkable_tile(vx, vy)) {
                            int v = vy * w.W + vx;
                            if (dist_matrix[s][v] == INF) {
                                dist_matrix[s][v] = ud + 1;
                                q[tail++] = v;
                            }
                        }
                    }
                }
            }
        }
        dist_ready = true;
    }

    int tile_dist(const World& w, int x1, int y1, int x2, int y2) const {
        if (!w.in_bounds(x1, y1) || !w.in_bounds(x2, y2)) return INF;
        return dist_matrix[y1 * w.W + x1][y2 * w.W + x2];
    }
};

int parse_dir_name(const std::string& s) {
    for (int i = 0; i < 4; ++i) {
        if (s == DIRS[i].name) return i;
    }
    return -1;
}

Pos parse_pos(const json& j) {
    Pos p;
    if (j.is_object() && j.contains("x") && j.contains("y")) {
        p.x = j["x"].get<int>();
        p.y = j["y"].get<int>();
    }
    return p;
}

Player parse_player(const json& jp) {
    Player p;
    p.id = jp.at("id").get<std::string>();
    p.x = jp.at("x").get<int>();
    p.y = jp.at("y").get<int>();
    p.hp = jp.at("hp").get<int>();
    p.max_hp = jp.at("max_hp").get<int>();
    p.weapon = jp.value("weapon", std::string("basic"));
    p.bombs = jp.value("bombs", 0);
    std::vector<std::string> items;
    if (jp.contains("items") && jp["items"].is_array()) {
        for (const auto& it : jp["items"]) {
            if (it.is_string()) items.push_back(it.get<std::string>());
        }
    }
    p.armor = armor_from_items(items);
    p.heavyplate = has_heavyplate(items);

    // Correctly parse consumables: elements can be objects {"id": "...", "count": N} OR strings!
    if (jp.contains("consumables") && jp["consumables"].is_array()) {
        for (int i = 0; i < 2 && i < (int)jp["consumables"].size(); ++i) {
            const auto& slot = jp["consumables"][i];
            if (slot.is_object() && slot.contains("id") && slot["id"].is_string()) {
                p.consumables[i] = slot["id"].get<std::string>();
                p.consumables_count[i] = slot.value("count", 1);
            } else if (slot.is_string()) {
                p.consumables[i] = slot.get<std::string>();
                p.consumables_count[i] = 1;
            }
        }
    }
    // Fallback to food array if slot still empty
    if (jp.contains("food") && jp["food"].is_array()) {
        for (int i = 0; i < 2 && i < (int)jp["food"].size(); ++i) {
            if (p.consumables[i].empty() && jp["food"][i].is_string()) {
                p.consumables[i] = jp["food"][i].get<std::string>();
                p.consumables_count[i] = 1;
            }
        }
    }

    if (jp.contains("last_move") && jp["last_move"].is_string()) {
        p.last_move_dir = parse_dir_name(jp["last_move"].get<std::string>());
    }
    p.frozen = jp.value("frozen", false);
    p.frozen_beats = jp.value("frozen_beats", 0);
    p.inverted = jp.value("inverted", false);
    p.inverted_beats = jp.value("inverted_beats", 0);
    p.invulnerable = jp.value("invulnerable", false);
    p.invulnerable_beats = jp.value("invulnerable_beats", 0);
    if (jp.contains("grabbed_by") && jp["grabbed_by"].is_number_integer()) {
        p.grabbed_by = jp["grabbed_by"].get<int>();
    }
    return p;
}

World parse_world(const json& turn, BotMemory& mem) {
    World w;
    w.turn_id = turn.at("turn_id").get<int>();
    w.max_beats = turn.value("max_beats", 240);
    w.level = turn.value("level", std::string(""));
    w.stage = turn.value("stage", w.level);
    w.phase = turn.value("phase", 1);

    if (mem.last_stage != w.stage) {
        mem.reset_for_stage(w.stage);
    }

    w.map = turn.at("map").get<std::vector<std::string>>();
    w.H = (int)w.map.size();
    w.W = w.H > 0 ? (int)w.map[0].size() : 0;

    for (const auto& jp : turn.at("players")) {
        Player p = parse_player(jp);
        if (p.id == "lead") w.lead = p;
        else if (p.id == "partner") {
            w.partner = p;
            w.has_partner = true;
        }
    }

    std::set<int> acted_ids;
    std::set<int> knocked_ids;
    if (turn.contains("events") && turn["events"].is_array()) {
        for (const auto& ev : turn["events"]) {
            std::string et = ev.value("type", std::string(""));
            if (et == "ITEM_USED" && ev.value("item", std::string("")) == "scroll_fear") {
                mem.feared_until = w.turn_id + 12;
            }
            if (ev.contains("enemy") && ev["enemy"].is_number_integer()) {
                int eid = ev["enemy"].get<int>();
                if (et == "PLAYER_DAMAGED" || et == "DAMAGE_BLOCKED" || et == "MAGE_WIND" ||
                    et == "MAGE_WIND_BLOCKED" || et == "SKILL" || et == "ENEMY_CHARGE" ||
                    et == "GRAB" || et == "RINGER_CHARGE") {
                    acted_ids.insert(eid);
                }
                if (et == "ENEMY_SHIELD_BLOCKED" || et == "ENEMY_DISMOUNTED" || et == "ENEMY_BEHEADED") {
                    knocked_ids.insert(eid);
                }
            }
        }
    }

    if (turn.contains("effects") && turn["effects"].is_array()) {
        for (const auto& ef : turn["effects"]) {
            if (ef.value("kind", std::string("")) == "FIRE") {
                Pos p = parse_pos(ef);
                if (w.in_bounds(p.x, p.y)) {
                    w.fires.push_back(p);
                    w.fire_grid[p.y][p.x] = true;
                }
            }
        }
    }

    if (turn.contains("active_bombs") && turn["active_bombs"].is_array()) {
        for (const auto& b : turn["active_bombs"]) {
            ActiveBomb ab;
            ab.x = b.at("x").get<int>();
            ab.y = b.at("y").get<int>();
            ab.resolves_on = b.value("resolves_on", -1);
            w.bombs.push_back(ab);
        }
    }

    if (turn.contains("ground_items") && turn["ground_items"].is_array()) {
        for (const auto& gi : turn["ground_items"]) {
            GroundItem g;
            g.kind = gi.value("kind", std::string(""));
            g.weapon = gi.value("weapon", std::string(""));
            g.x = gi.value("x", -1);
            g.y = gi.value("y", -1);
            g.requires_exit = gi.value("requires_exit", false);
            w.ground_items.push_back(g);
        }
    }

    std::set<int> alive_ids;
    for (const auto& je : turn.at("enemies")) {
        Enemy e;
        e.id = je.at("id").get<int>();
        e.kind = je.at("kind").get<std::string>();
        e.x = je.at("x").get<int>();
        e.y = je.at("y").get<int>();
        e.hp = je.at("hp").get<int>();
        e.max_hp = je.at("max_hp").get<int>();
        e.invulnerable = je.value("invulnerable", false);
        e.stunned = je.value("stunned", false);
        e.frozen = je.value("frozen", false);
        e.shield = je.value("shield", false);
        if (je.contains("facing") && je["facing"].is_object()) {
            e.facing_dx = je["facing"].value("dx", 0);
            e.facing_dy = je["facing"].value("dy", 0);
        }
        e.headless = je.value("headless", false);
        if (je.contains("headless_dir") && je["headless_dir"].is_object()) {
            e.headless_dx = je["headless_dir"].value("dx", 0);
            e.headless_dy = je["headless_dir"].value("dy", 0);
        }
        if (je.contains("charge_dir") && je["charge_dir"].is_object()) {
            e.charging = true;
            e.charge_dx = je["charge_dir"].value("dx", 0);
            e.charge_dy = je["charge_dir"].value("dy", 0);
        }
        if (je.contains("grabbing") && je["grabbing"].is_string()) {
            e.grabbing = je["grabbing"].get<std::string>();
        }
        if (je.contains("telegraph") && je["telegraph"].is_string()) {
            e.telegraph = je["telegraph"].get<std::string>();
        }
        if (je.contains("telegraph_data") && je["telegraph_data"].is_object()) {
            const auto& td = je["telegraph_data"];
            e.tel_resolves_on = td.value("resolves_on", -1);
            e.tel_through_turn = td.value("through_turn", -1);
            e.tel_radius = td.value("radius", -1);
            e.tel_range = td.value("range", -1);
            if (td.contains("target")) e.tel_target = parse_pos(td["target"]);
            if (td.contains("from")) e.tel_from = parse_pos(td["from"]);
            if (td.contains("direction") && td["direction"].is_object()) {
                const auto& dd = td["direction"];
                e.tel_dx = dd.contains("dx") ? dd["dx"].get<int>() : dd.value("x", 0);
                e.tel_dy = dd.contains("dy") ? dd["dy"].get<int>() : dd.value("y", 0);
            }
            e.tel_stage = td.value("stage", std::string(""));
            if (td.contains("lead_center")) e.tel_lead_center = parse_pos(td["lead_center"]);
            if (td.contains("partner_center")) e.tel_partner_center = parse_pos(td["partner_center"]);
            e.tel_lead_resolves_on = td.value("lead_resolves_on", -1);
            e.tel_partner_resolves_on = td.value("partner_resolves_on", -1);
            if (td.contains("wind_dir") && td["wind_dir"].is_object()) {
                e.tel_wind_dx = td["wind_dir"].value("dx", 0);
                e.tel_wind_dy = td["wind_dir"].value("dy", 0);
            }
            if (td.contains("cells") && td["cells"].is_array()) {
                for (const auto& c : td["cells"]) {
                    e.tel_cells.push_back(parse_pos(c));
                }
            }
        }

        alive_ids.insert(e.id);
        auto& tr = mem.tracks[e.id];
        if (tr.first_seen_turn < 0) {
            tr.first_seen_turn = w.turn_id;
            tr.last_x = e.x;
            tr.last_y = e.y;
        } else {
            // CRITICAL: Do NOT treat player-induced knockback (shield block / dismount) as the enemy's own move beat!
            bool moved_by_self = (e.x != tr.last_x || e.y != tr.last_y) && !knocked_ids.count(e.id);
            if (moved_by_self || acted_ids.count(e.id)) {
                tr.last_acted_turn = w.turn_id - 1;
            }
            tr.last_x = e.x;
            tr.last_y = e.y;
        }

        int per = enemy_base_period(e.kind);
        if (e.kind == "BELL_WARDEN") {
            if (e.telegraph == "RINGER_STUNNED") {
                e.act_prob = 0;
            } else if (w.phase >= 2) {
                e.act_prob = 2;
            } else if (e.telegraph == "MALLET_RAISED" || e.telegraph == "RINGER_CHARGING" || e.telegraph == "RINGER_CHARGE") {
                e.act_prob = 2;
            } else if (tr.last_acted_turn >= 0) {
                e.act_prob = ((w.turn_id - tr.last_acted_turn) % 2 == 0) ? 2 : 0;
            } else {
                e.act_prob = 2;
            }
        } else if (e.kind == "CONDUCTOR") {
            if (w.phase < 2) {
                e.act_prob = 0;
            } else {
                // Conservative: Conductor in Phase 2 can melee whenever not telegraphing!
                e.act_prob = e.telegraph.empty() ? 2 : 0;
            }
        } else if (is_static_prop(e.kind) || e.stunned || e.frozen || !e.grabbing.empty() || e.invulnerable) {
            e.act_prob = 0;
        } else if (e.headless || e.charging || per == 1) {
            e.act_prob = 2;
        } else if (per == 2) {
            if (tr.last_acted_turn >= 0) {
                int diff = w.turn_id - tr.last_acted_turn;
                e.act_prob = (diff % 2 == 0) ? 2 : 0;
            } else {
                if (w.turn_id > tr.first_seen_turn && !tr.was_stunned_or_frozen) {
                    e.act_prob = 2;
                } else {
                    e.act_prob = 1;
                }
            }
        } else if (per == 4) {
            if (e.telegraph == "OGRE_SMASH") {
                e.act_prob = (e.tel_resolves_on == w.turn_id) ? 2 : 0;
            } else if (tr.last_acted_turn >= 0) {
                int diff = w.turn_id - tr.last_acted_turn;
                e.act_prob = (diff % 4 == 0) ? 2 : 0;
            } else {
                e.act_prob = 1;
            }
        } else {
            e.act_prob = 1;
        }
        tr.was_stunned_or_frozen = (e.stunned || e.frozen);

        if (e.kind == "BELL_WARDEN") w.warden_idx = (int)w.enemies.size();
        if (e.kind == "CONDUCTOR") w.conductor_idx = (int)w.enemies.size();
        w.enemies.push_back(std::move(e));
    }

    for (auto it = mem.tracks.begin(); it != mem.tracks.end();) {
        if (!alive_ids.count(it->first)) it = mem.tracks.erase(it);
        else ++it;
    }

    if (turn.contains("encounter") && turn["encounter"].is_object()) {
        const auto& enc = turn["encounter"];
        if (enc.contains("bells") && enc["bells"].is_array()) {
            for (const auto& jb : enc["bells"]) {
                Bell b;
                b.x = jb.at("x").get<int>();
                b.y = jb.at("y").get<int>();
                b.kind = jb.value("kind", std::string(""));
                b.state = jb.value("state", std::string(""));
                b.rung = jb.value("rung", false);
                b.broken = jb.value("broken", false);
                w.bells.push_back(b);
            }
        }
        w.target_bell = enc.value("target_bell", -1);
        if (enc.contains("gong") && enc["gong"].is_object()) {
            w.gong = parse_pos(enc["gong"]);
        }
        w.armor_damage = enc.value("armor_damage", 0);
        if (enc.contains("wake_gate") && enc["wake_gate"].is_object()) {
            w.has_wake_gate = true;
            w.wake_kills = enc["wake_gate"].value("kills", 0);
            w.wake_required = enc["wake_gate"].value("required", 2);
        }
        if (enc.contains("entrance") && enc["entrance"].is_object()) {
            w.entrance_done = enc["entrance"].value("done", false);
            if (enc["entrance"].contains("tiles") && enc["entrance"]["tiles"].is_array()) {
                for (const auto& jt : enc["entrance"]["tiles"]) {
                    w.entrance_tiles.push_back(parse_pos(jt));
                }
            }
        }
        if (enc.contains("buttons") && enc["buttons"].is_array()) {
            for (const auto& jb : enc["buttons"]) {
                if (!jb.value("done", false) && jb.contains("tiles") && jb["tiles"].is_array() &&
                    jb["tiles"].size() == 2) {
                    w.button_pairs.push_back({parse_pos(jb["tiles"][0]), parse_pos(jb["tiles"][1])});
                }
            }
        }
        w.completed_buttons = enc.value("completed", 0);
        w.total_buttons = enc.value("total", 4);
        if (enc.contains("stage_bomb") && enc["stage_bomb"].is_object()) {
            w.has_stage_bomb = true;
            if (enc["stage_bomb"].contains("pos")) w.stage_bomb_pos = parse_pos(enc["stage_bomb"]["pos"]);
            w.stage_bomb_resolves_on = enc["stage_bomb"].value("resolves_on", -1);
        }
        if (enc.contains("lute") && enc["lute"].is_object()) {
            const auto& jl = enc["lute"];
            if (jl.contains("held_by") && jl["held_by"].is_string()) {
                w.lute_holder = jl["held_by"].get<std::string>();
            } else if (jl.contains("x") && jl.contains("y")) {
                w.lute_on_ground = true;
                w.lute_on_stage = jl.value("on_stage", false);
                w.lute_pos = parse_pos(jl);
            }
        }
        if (enc.contains("field_warning") && enc["field_warning"].is_object()) {
            const auto& fw = enc["field_warning"];
            w.field_warning.active = true;
            w.field_warning.kind = fw.value("kind", std::string(""));
            w.field_warning.resolves_on = fw.value("resolves_on", -1);
            if (fw.contains("cells") && fw["cells"].is_array()) {
                for (const auto& c : fw["cells"]) w.field_warning.cells.push_back(parse_pos(c));
            }
            if (fw.contains("centers") && fw["centers"].is_array()) {
                for (const auto& c : fw["centers"]) w.field_warning.centers.push_back(parse_pos(c));
            }
        }
    }

    mem.ensure_dist_matrix(w);
    mem.last_turn = w.turn_id;
    return w;
}

// ============================================================
// Action Simulation
// ============================================================
struct SimResult {
    bool valid = true;
    int lx, ly;
    int px, py;
    bool l_moved = false;
    bool p_moved = false;
    bool l_attacked = false;
    bool p_attacked = false;
    bool l_rang_bell = false;
    int rang_bell_idx = -1;
    bool hit_warden = false;
    bool hit_conductor = false;
    bool picked_lute = false;
    bool picked_weapon = false;
    bool used_fear = false;
    bool used_fireball = false;
    bool used_stars = false;
    bool used_heal = false;
    int heal_amt = 0;
    bool threw_weapon = false;
    Pos dropped_weapon_pos;
    bool placed_bomb = false;

    std::vector<int> dmg_dealt;
    std::vector<bool> killed;
    std::vector<bool> neutralized;
    std::vector<int> new_ex;
    std::vector<int> new_ey;
};

void apply_hit(const World& w, SimResult& res, int ei, int dmg, int atk_dx, int atk_dy,
               bool is_lute, bool is_throw, bool is_fireball) {
    const Enemy& e = w.enemies[ei];
    if (e.kind == "CONDUCTOR") {
        if (is_lute && w.phase == 2 && !res.hit_conductor) {
            res.hit_conductor = true;
            res.dmg_dealt[ei] += 1;
            if (e.hp <= 1) res.killed[ei] = true;
        }
        return;
    }
    if (e.kind == "BELL_WARDEN") {
        if (!is_fireball && e.telegraph == "RINGER_STUNNED" &&
            (e.tel_through_turn < 0 || w.turn_id <= e.tel_through_turn)) {
            res.hit_warden = true;
            res.dmg_dealt[ei] += dmg;
            if (e.hp <= res.dmg_dealt[ei]) res.killed[ei] = true;
        }
        return;
    }
    if (e.invulnerable || is_static_prop(e.kind)) return;
    if (res.killed[ei]) return;

    if (is_knight_kind(e.kind) && !is_fireball) {
        int kx = res.new_ex[ei] + atk_dx;
        int ky = res.new_ey[ei] + atk_dy;
        if (w.walkable_tile(kx, ky) && w.enemy_at(kx, ky) < 0 &&
            !(kx == res.lx && ky == res.ly) && !(w.has_partner && kx == res.px && ky == res.py)) {
            res.neutralized[ei] = true;
            res.new_ex[ei] = kx;
            res.new_ey[ei] = ky;
        }
        return;
    }

    if (e.shield && !is_fireball && !is_lute &&
        atk_dx == -e.facing_dx && atk_dy == -e.facing_dy) {
        int kx = res.new_ex[ei] + atk_dx;
        int ky = res.new_ey[ei] + atk_dy;
        if (w.walkable_tile(kx, ky) && w.enemy_at(kx, ky) < 0 &&
            !(kx == res.lx && ky == res.ly) && !(w.has_partner && kx == res.px && ky == res.py)) {
            res.neutralized[ei] = true;
            res.new_ex[ei] = kx;
            res.new_ey[ei] = ky;
        }
        return;
    }

    res.dmg_dealt[ei] += dmg;
    int rem = e.hp - res.dmg_dealt[ei];
    if (rem <= 0) {
        res.killed[ei] = true;
        res.neutralized[ei] = true;
    } else if (rem == 1 && is_skeleton_beheadable(e.kind) && !e.headless) {
        res.neutralized[ei] = true;
        int kx = res.new_ex[ei] + atk_dx;
        int ky = res.new_ey[ei] + atk_dy;
        if (w.walkable_tile(kx, ky)) {
            res.new_ex[ei] = kx;
            res.new_ey[ei] = ky;
        }
    }
}

struct SinglePlayerMove {
    int nx, ny;
    bool moved = false;
    bool attacked = false;
    bool rang_bell = false;
    int rang_bell_idx = -1;
    std::vector<std::pair<int, int>> hits;
    bool is_lute_move = false;
};

SinglePlayerMove compute_player_dir(const World& w, const Player& p, int dir_idx,
                                    const std::vector<bool>& already_killed) {
    SinglePlayerMove m;
    m.nx = p.x;
    m.ny = p.y;
    if (!p.alive() || p.frozen || p.frozen_beats > 0) return m;
    if (dir_idx < 0) return m;

    int dx = DIRS[dir_idx].dx;
    int dy = DIRS[dir_idx].dy;

    if (p.grabbed_by >= 0) {
        for (int i = 0; i < (int)w.enemies.size(); ++i) {
            if (w.enemies[i].id == p.grabbed_by && !already_killed[i]) {
                int dmg = std::max(1, weapon_base_damage(p.weapon));
                m.attacked = true;
                m.hits.push_back({i, dmg});
                return m;
            }
        }
        return m;
    }

    auto find_target_at = [&](int tx, int ty) -> int {
        for (int i = 0; i < (int)w.enemies.size(); ++i) {
            if (already_killed[i]) continue;
            const Enemy& e = w.enemies[i];
            if (is_static_prop(e.kind)) continue;
            if (e.x == tx && e.y == ty) {
                // CRITICAL: Even invulnerable enemies / shielded bosses (CONDUCTOR, BELL_WARDEN, stage enemies)
                // intercept melee weapon arcs (causing BOSS_SHIELDED / BLOCKED_HIT) and STOP player movement!
                return i;
            }
        }
        return -1;
    };

    auto any_solid_enemy_at = [&](int tx, int ty) -> bool {
        for (int i = 0; i < (int)w.enemies.size(); ++i) {
            if (already_killed[i]) continue;
            const Enemy& e = w.enemies[i];
            if (is_static_prop(e.kind)) continue;
            if (e.x == tx && e.y == ty) return true;
        }
        return false;
    };

    const std::string& wep = p.weapon;
    int base_dmg = weapon_base_damage(wep);
    int fx = p.x + dx, fy = p.y + dy;

    if (wep == "golden_lute") {
        if (w.walkable_tile(fx, fy) && !any_solid_enemy_at(fx, fy)) {
            m.nx = fx;
            m.ny = fy;
            m.moved = true;
            m.is_lute_move = true;
        }
        return m;
    }

    int lx = -dy, ly = dx;
    int rx = dy, ry = -dx;
    if (base_dmg > 0) {
        if (wep == "basic" || wep == "blade") {
            int ei = find_target_at(fx, fy);
            if (ei >= 0) { m.attacked = true; m.hits.push_back({ei, base_dmg}); return m; }
        } else if (wep == "spear" || wep == "titanium_spear") {
            int e1 = find_target_at(fx, fy);
            if (e1 >= 0) { m.attacked = true; m.hits.push_back({e1, base_dmg}); return m; }
            if (w.walkable_tile(fx, fy) && !any_solid_enemy_at(fx, fy)) {
                int e2 = find_target_at(p.x + 2 * dx, p.y + 2 * dy);
                if (e2 >= 0) { m.attacked = true; m.hits.push_back({e2, base_dmg}); return m; }
            }
        } else if (wep == "longsword" || wep == "titanium_longsword") {
            int e1 = find_target_at(fx, fy);
            int e2 = (!w.blocks_projectile(fx, fy)) ? find_target_at(p.x + 2 * dx, p.y + 2 * dy) : -1;
            if (e1 >= 0 || e2 >= 0) {
                m.attacked = true;
                if (e1 >= 0) m.hits.push_back({e1, base_dmg});
                if (e2 >= 0) m.hits.push_back({e2, base_dmg});
                return m;
            }
        } else if (wep == "broadsword" || wep == "titanium_broadsword") {
            int e0 = find_target_at(fx, fy);
            int eL = find_target_at(fx + lx, fy + ly);
            int eR = find_target_at(fx + rx, fy + ry);
            if (e0 >= 0 || eL >= 0 || eR >= 0) {
                m.attacked = true;
                if (e0 >= 0) m.hits.push_back({e0, base_dmg});
                if (eL >= 0) m.hits.push_back({eL, base_dmg});
                if (eR >= 0) m.hits.push_back({eR, base_dmg});
                return m;
            }
        } else if (wep == "rapier" || wep == "titanium_rapier") {
            int e1 = find_target_at(fx, fy);
            if (e1 >= 0) { m.attacked = true; m.hits.push_back({e1, base_dmg}); return m; }
            if (w.walkable_tile(fx, fy) && !any_solid_enemy_at(fx, fy)) {
                int e2 = find_target_at(p.x + 2 * dx, p.y + 2 * dy);
                if (e2 >= 0) {
                    m.attacked = true; m.moved = true; m.nx = fx; m.ny = fy;
                    m.hits.push_back({e2, base_dmg * 2}); return m;
                }
            }
        } else if (wep == "whip" || wep == "titanium_whip") {
            const int offs[5][2] = {{0, 0}, {lx, ly}, {rx, ry}, {2 * lx, 2 * ly}, {2 * rx, 2 * ry}};
            for (auto& o : offs) {
                int ei = find_target_at(fx + o[0], fy + o[1]);
                if (ei >= 0) { m.attacked = true; m.hits.push_back({ei, base_dmg}); return m; }
            }
        } else if (wep == "cat" || wep == "titanium_cat") {
            const int offs[5][2] = {{dx, dy}, {dx + lx, dy + ly}, {dx + rx, dy + ry}, {lx, ly}, {rx, ry}};
            for (int k = 0; k < 5; ++k) {
                int ei = find_target_at(p.x + offs[k][0], p.y + offs[k][1]);
                if (ei >= 0) {
                    m.attacked = true;
                    m.hits.push_back({ei, base_dmg});
                    if (k > 0 && w.walkable_tile(fx, fy) && !any_solid_enemy_at(fx, fy)) {
                        m.nx = fx; m.ny = fy; m.moved = true;
                    }
                    return m;
                }
            }
        } else if (wep == "flail" || wep == "titanium_flail") {
            const int offs[5][2] = {{dx + lx, dy + ly}, {lx, ly}, {dx + rx, dy + ry}, {rx, ry}, {dx, dy}};
            for (auto& o : offs) {
                int ei = find_target_at(p.x + o[0], p.y + o[1]);
                if (ei >= 0) { m.attacked = true; m.hits.push_back({ei, base_dmg}); }
            }
            if (m.attacked) return m;
        }
    }

    if (p.id == "lead" && w.in_bounds(fx, fy) && w.map[fy][fx] == 'B') {
        for (int bi = 0; bi < (int)w.bells.size(); ++bi) {
            if (w.bells[bi].x == fx && w.bells[bi].y == fy && !w.bells[bi].rung && !w.bells[bi].broken) {
                m.rang_bell = true;
                m.rang_bell_idx = bi;
                return m;
            }
        }
        return m;
    }

    if (w.walkable_tile(fx, fy) && !any_solid_enemy_at(fx, fy)) {
        m.nx = fx;
        m.ny = fy;
        m.moved = true;
    }
    return m;
}

SimResult simulate_action(const World& w, const std::string& action) {
    SimResult res;
    res.lx = w.lead.x;
    res.ly = w.lead.y;
    res.px = w.has_partner ? w.partner.x : -1;
    res.py = w.has_partner ? w.partner.y : -1;
    int ne = (int)w.enemies.size();
    res.dmg_dealt.assign(ne, 0);
    res.killed.assign(ne, false);
    res.neutralized.assign(ne, false);
    res.new_ex.resize(ne);
    res.new_ey.resize(ne);
    for (int i = 0; i < ne; ++i) {
        res.new_ex[i] = w.enemies[i].x;
        res.new_ey[i] = w.enemies[i].y;
    }

    if (action == "WAIT") return res;

    int dir_idx = parse_dir_name(action);
    if (dir_idx >= 0) {
        SinglePlayerMove lm = compute_player_dir(w, w.lead, dir_idx, res.killed);
        SinglePlayerMove pm;
        int pdir = -1;
        if (w.has_partner) {
            pdir = (w.partner.inverted || w.partner.inverted_beats > 0) ? ((dir_idx + 2) % 4) : dir_idx;
            pm = compute_player_dir(w, w.partner, pdir, res.killed);
        }

        int flx = lm.nx, fly = lm.ny;
        int fpx = w.has_partner ? pm.nx : -1;
        int fpy = w.has_partner ? pm.ny : -1;
        if (w.has_partner) {
            bool same = (flx == fpx && fly == fpy);
            bool swap = (flx == w.partner.x && fly == w.partner.y && fpx == w.lead.x && fpy == w.lead.y);
            if (same || swap) {
                if (!lm.moved && pm.moved) {
                    fpx = w.partner.x; fpy = w.partner.y; pm.moved = false;
                } else if (lm.moved && !pm.moved) {
                    flx = w.lead.x; fly = w.lead.y; lm.moved = false; lm.is_lute_move = false;
                } else {
                    flx = w.lead.x; fly = w.lead.y; fpx = w.partner.x; fpy = w.partner.y;
                    lm.moved = false; pm.moved = false; lm.is_lute_move = false;
                }
            }
        }

        res.lx = flx; res.ly = fly;
        res.l_moved = lm.moved; res.l_attacked = lm.attacked;
        res.l_rang_bell = lm.rang_bell; res.rang_bell_idx = lm.rang_bell_idx;
        if (w.has_partner) {
            res.px = fpx; res.py = fpy; res.p_moved = pm.moved; res.p_attacked = pm.attacked;
        }

        for (auto [ei, dmg] : lm.hits)
            apply_hit(w, res, ei, dmg, DIRS[dir_idx].dx, DIRS[dir_idx].dy, false, false, false);
        if (w.has_partner && pdir >= 0) {
            for (auto [ei, dmg] : pm.hits)
                apply_hit(w, res, ei, dmg, DIRS[pdir].dx, DIRS[pdir].dy, false, false, false);
        }

        if (lm.is_lute_move && res.l_moved) {
            for (int i = 0; i < ne; ++i) {
                if (res.killed[i] || is_static_prop(w.enemies[i].kind)) continue;
                int ex = res.new_ex[i], ey = res.new_ey[i];
                if (manhattan(w.lead.x, w.lead.y, ex, ey) == 1 ||
                    manhattan(res.lx, res.ly, ex, ey) == 1) {
                    apply_hit(w, res, i, 1, DIRS[dir_idx].dx, DIRS[dir_idx].dy, true, false, false);
                    res.l_attacked = true;
                }
            }
        }

        if (w.lute_on_ground && !w.lute_on_stage && res.lx == w.lute_pos.x && res.ly == w.lute_pos.y)
            res.picked_lute = true;
        if (w.lead.weapon == "fists") {
            for (const auto& gi : w.ground_items) {
                if (gi.kind == "WEAPON" && res.lx == gi.x && res.ly == gi.y &&
                    (!gi.requires_exit || res.l_moved))
                    res.picked_weapon = true;
            }
        }
        return res;
    }

    for (int d = 0; d < 4; ++d) {
        if (action == DIRS[d].throw_name) {
            if (w.lead.frozen || w.lead.frozen_beats > 0 || w.lead.grabbed_by >= 0 ||
                !is_throwable_weapon(w.lead.weapon)) {
                res.valid = false; return res;
            }
            int dx = DIRS[d].dx, dy = DIRS[d].dy;
            int dmg = weapon_base_damage(w.lead.weapon);
            bool is_spear = (w.lead.weapon == "spear" || w.lead.weapon == "titanium_spear");
            int nx = w.lead.x + dx, ny = w.lead.y + dy;
            if (is_spear && w.blocks_projectile(nx, ny)) {
                res.valid = false; return res;
            }
            res.threw_weapon = true;
            int last_x = w.lead.x, last_y = w.lead.y;
            int cx = nx, cy = ny;
            while (w.in_bounds(cx, cy)) {
                char ch = w.map[cy][cx];
                // CRITICAL: Stunned BELL_WARDEN stands ON the gong tile 'G'! Check enemy on 'G' BEFORE stopping!
                if (ch != '.' && ch != 'G') break;
                int ei = w.enemy_at(cx, cy, true);
                if (ei >= 0) {
                    const Enemy& e = w.enemies[ei];
                    bool hit_something = false;
                    if (e.kind == "BELL_WARDEN" && e.telegraph == "RINGER_STUNNED" &&
                        (e.tel_through_turn < 0 || w.turn_id <= e.tel_through_turn)) {
                        apply_hit(w, res, ei, dmg, dx, dy, false, true, false);
                        hit_something = true;
                    } else if (!e.invulnerable && e.kind != "CONDUCTOR" && e.kind != "BELL_WARDEN") {
                        apply_hit(w, res, ei, dmg, dx, dy, false, true, false);
                        hit_something = true;
                    }
                    if (is_spear && hit_something) {
                        res.dropped_weapon_pos = (ch == '.') ? Pos{cx, cy} : Pos{last_x, last_y};
                        return res;
                    }
                }
                if (ch == 'G') break;
                last_x = cx; last_y = cy;
                cx += dx; cy += dy;
            }
            res.dropped_weapon_pos = {last_x, last_y};
            return res;
        }
    }

    if (action == "USE_ITEM" || action == "USE_ITEM_2") {
        int slot = (action == "USE_ITEM") ? 0 : 1;
        const std::string& item = w.lead.consumables[slot];
        if (item.empty() || w.lead.frozen || w.lead.frozen_beats > 0) {
            res.valid = false; return res;
        }
        int heal = food_heal_amount(item);
        if (heal > 0) {
            res.used_heal = true;
            res.heal_amt = std::min(heal, w.lead.max_hp - w.lead.hp);
            return res;
        }
        if (item == "scroll_fear") {
            res.used_fear = true;
            return res;
        }
        if (item == "scroll_fireball") {
            res.used_fireball = true;
            for (int side : {-1, 1}) {
                int cx = w.lead.x + side;
                while (w.in_bounds(cx, w.lead.y) && !w.blocks_projectile(cx, w.lead.y)) {
                    int ei = w.enemy_at(cx, w.lead.y, true);
                    if (ei >= 0) apply_hit(w, res, ei, 8, side, 0, false, false, true);
                    cx += side;
                }
            }
            return res;
        }
        if (item == "throwing_stars") {
            if (w.lead.last_move_dir < 0) { res.valid = false; return res; }
            res.used_stars = true;
            int dx = DIRS[w.lead.last_move_dir].dx;
            int dy = DIRS[w.lead.last_move_dir].dy;
            int cx = w.lead.x + dx, cy = w.lead.y + dy;
            while (w.in_bounds(cx, cy)) {
                char ch = w.map[cy][cx];
                if (ch != '.' && ch != 'G') break;
                int ei = w.enemy_at(cx, cy, true);
                if (ei >= 0) {
                    const Enemy& e = w.enemies[ei];
                    if (e.kind == "BELL_WARDEN" && e.telegraph == "RINGER_STUNNED") {
                        apply_hit(w, res, ei, 3, dx, dy, false, true, false);
                        break;
                    } else if (!e.invulnerable && e.kind != "CONDUCTOR" && e.kind != "BELL_WARDEN") {
                        apply_hit(w, res, ei, 3, dx, dy, false, true, false);
                        break;
                    }
                }
                if (ch == 'G') break;
                cx += dx; cy += dy;
            }
            return res;
        }
        res.valid = false;
        return res;
    }

    if (action == "USE_BOMB") {
        if (w.lead.bombs <= 0 || w.lead.frozen || w.lead.frozen_beats > 0) {
            res.valid = false; return res;
        }
        res.placed_bomb = true;
        return res;
    }

    res.valid = false;
    return res;
}

// ============================================================
// Danger Field Builder (Exact 1-ply + Next-turn Warning)
// ============================================================
struct DangerMap {
    double now_dmg[H_MAX][W_MAX]{};
    double next_warn[H_MAX][W_MAX]{};
    bool freeze_now[H_MAX][W_MAX]{};
    bool grab_now[H_MAX][W_MAX]{};
    bool ringer_charge_line[H_MAX][W_MAX]{};
    bool mage_pull_risk[H_MAX][W_MAX]{};
};

DangerMap build_danger_map(const World& w, const BotMemory& mem, const SimResult& sim,
                           int armor, bool invuln, bool is_partner) {
    DangerMap dm;
    bool feared = (mem.feared_until >= w.turn_id) || sim.used_fear;

    auto eff_dmg = [&](int raw) -> double {
        if (invuln) return 0.0;
        return (double)std::max(1, raw - armor);
    };

    for (const auto& f : w.fires) {
        if (w.in_bounds(f.x, f.y)) {
            // Never linger in fire even during 1-beat invulnerability frames!
            dm.now_dmg[f.y][f.x] += invuln ? 0.9 : 1.35;
        }
    }

    for (const auto& b : w.bombs) {
        int rem = b.resolves_on - w.turn_id;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                int x = b.x + dx, y = b.y + dy;
                if (!w.in_bounds(x, y)) continue;
                if (rem == 0) dm.now_dmg[y][x] += eff_dmg(4) + 2.0;
                else if (rem == 1) dm.next_warn[y][x] += 3.0;
            }
    }

    if (w.has_stage_bomb && w.stage_bomb_pos.valid()) {
        int rem = w.stage_bomb_resolves_on - w.turn_id;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                int x = w.stage_bomb_pos.x + dx, y = w.stage_bomb_pos.y + dy;
                if (!w.in_bounds(x, y)) continue;
                if (rem == 0) dm.now_dmg[y][x] += eff_dmg(4) + 3.0;
                else if (rem == 1) dm.next_warn[y][x] += 3.5;
            }
    }

    auto mark_trapped_rem1 = [&](const std::vector<Pos>& cells, double trap_dmg, bool is_freeze) {
        if (cells.empty()) return;
        bool in_set[H_MAX][W_MAX]{};
        for (const auto& c : cells) {
            if (w.in_bounds(c.x, c.y)) in_set[c.y][c.x] = true;
        }
        for (const auto& c : cells) {
            if (!w.in_bounds(c.x, c.y)) continue;
            bool has_escape = false;
            for (const auto& d : DIRS) {
                int nx = c.x + d.dx, ny = c.y + d.dy;
                if (w.walkable_tile(nx, ny) && !in_set[ny][nx]) {
                    has_escape = true;
                    break;
                }
            }
            if (!has_escape) {
                dm.now_dmg[c.y][c.x] += trap_dmg;
                if (is_freeze) dm.freeze_now[c.y][c.x] = true;
            }
        }
    };

    if (w.field_warning.active) {
        int rem = w.field_warning.resolves_on - w.turn_id;
        if (w.field_warning.kind == "CROSS_FIRE") {
            for (const auto& c : w.field_warning.cells) {
                if (!w.in_bounds(c.x, c.y)) continue;
                if (rem == 0) dm.now_dmg[c.y][c.x] += invuln ? 0.4 : 2.0;
                else if (rem == 1) dm.next_warn[c.y][c.x] += 2.0;
            }
            if (rem == 1) {
                // Center of a '+' cross has NO 1-step escape next turn -> MUST leave on rem==1!
                mark_trapped_rem1(w.field_warning.cells, 2.2, false);
                for (const auto& c : w.field_warning.centers) {
                    if (w.in_bounds(c.x, c.y)) dm.now_dmg[c.y][c.x] += 2.2;
                }
            }
        } else if (!w.field_warning.cells.empty()) {
            for (const auto& c : w.field_warning.cells) {
                if (!w.in_bounds(c.x, c.y)) continue;
                if (rem == 0) dm.now_dmg[c.y][c.x] += eff_dmg(3) + 1.5;
                else if (rem == 1) dm.next_warn[c.y][c.x] += 2.0;
            }
            if (rem == 1) mark_trapped_rem1(w.field_warning.cells, eff_dmg(3) + 1.5, false);
        }
    }

    for (int i = 0; i < (int)w.enemies.size(); ++i) {
        if (sim.killed[i]) continue;
        const Enemy& e = w.enemies[i];
        if (is_static_prop(e.kind)) continue;
        int ex = sim.new_ex[i], ey = sim.new_ey[i];

        // If conductor gets hit by golden lute, it teleports away immediately!
        if (e.kind == "CONDUCTOR" && sim.hit_conductor) continue;

        if (!e.telegraph.empty()) {
            int rem = e.tel_resolves_on - w.turn_id;
            if (e.telegraph == "OGRE_SMASH" || e.telegraph == "DRAGON_BREATH" || e.telegraph == "ICE_BREATH") {
                int raw = (e.telegraph == "ICE_BREATH") ? 6 : 5;
                for (const auto& c : e.tel_cells) {
                    if (!w.in_bounds(c.x, c.y)) continue;
                    if (rem == 0) {
                        dm.now_dmg[c.y][c.x] += eff_dmg(raw) + 2.5;
                        if (e.telegraph == "ICE_BREATH") dm.freeze_now[c.y][c.x] = true;
                    } else if (rem == 1) {
                        dm.next_warn[c.y][c.x] += 3.0;
                    }
                }
                if (rem == 1) {
                    mark_trapped_rem1(e.tel_cells, eff_dmg(raw) + 2.5, e.telegraph == "ICE_BREATH");
                }
                continue;
            }
            if (e.telegraph == "RINGER_CHARGE" && e.kind == "BELL_WARDEN") {
                int sx = e.tel_from.valid() ? e.tel_from.x : ex;
                int sy = e.tel_from.valid() ? e.tel_from.y : ey;
                int cx = sx + e.tel_dx, cy = sy + e.tel_dy;
                while (w.in_bounds(cx, cy)) {
                    char ch = w.map[cy][cx];
                    if (ch == '#' || ch == 'O' || ch == 'B' || ch == 'C' || ch == 'G') break;
                    if (rem == 0) {
                        dm.ringer_charge_line[cy][cx] = true;
                        dm.now_dmg[cy][cx] += eff_dmg(8) + 4.5;
                    } else if (rem == 1) {
                        dm.next_warn[cy][cx] += 3.5;
                    }
                    // DO NOT stop at movable enemies! They may move out of the way before charge resolves!
                    cx += e.tel_dx; cy += e.tel_dy;
                }
                continue;
            }
            if (e.telegraph == "RINGER_CHARGING" && e.kind == "BELL_WARDEN") {
                int sx = e.tel_from.valid() ? e.tel_from.x : ex;
                int sy = e.tel_from.valid() ? e.tel_from.y : ey;
                int nx = sx + e.tel_dx, ny = sy + e.tel_dy;
                if (w.in_bounds(nx, ny)) {
                    dm.ringer_charge_line[ny][nx] = true;
                    dm.now_dmg[ny][nx] += eff_dmg(8) + 4.0;
                }
                int nx2 = nx + e.tel_dx, ny2 = ny + e.tel_dy;
                if (w.in_bounds(nx2, ny2)) dm.next_warn[ny2][nx2] += 3.0;
                continue;
            }
            if (e.telegraph == "CROSS_FIRE_LOCKED" && e.tel_target.valid()) {
                const int offs[5][2] = {{0,0},{1,0},{-1,0},{0,1},{0,-1}};
                for (auto& o : offs) {
                    int x = e.tel_target.x + o[0], y = e.tel_target.y + o[1];
                    if (!w.in_bounds(x, y)) continue;
                    if (rem == 0) dm.now_dmg[y][x] += invuln ? 0.4 : 2.0;
                    else if (rem == 1) {
                        if (o[0] == 0 && o[1] == 0) dm.now_dmg[y][x] += 2.2; // Center has NO 1-step escape next turn!
                        else dm.next_warn[y][x] += 2.0;
                    }
                }
            }
            if (e.telegraph == "DISSONANCE") {
                // EXACT RULE:
                // Stage 1 (LEAD_AND_WIND): damages LEAD inside chebyshev <= 1 of lead_center!
                // Stage 2 (PARTNER): damages PARTNER OUTSIDE chebyshev <= 1 of partner_center!
                if (!is_partner && e.tel_stage == "LEAD_AND_WIND" && e.tel_lead_center.valid()) {
                    int rL = e.tel_lead_resolves_on - w.turn_id;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            int x = e.tel_lead_center.x + dx, y = e.tel_lead_center.y + dy;
                            if (!w.in_bounds(x, y)) continue;
                            if (rL == 0) dm.now_dmg[y][x] += eff_dmg(4) + 3.0;
                            else if (rL == 1) {
                                // Center of 3x3 box CANNOT escape in 1 step on rL==0 -> MUST leave on rL==1!
                                if (dx == 0 && dy == 0) dm.now_dmg[y][x] += eff_dmg(4) + 3.0;
                                else dm.next_warn[y][x] += 3.5;
                            }
                        }
                }
                if (is_partner && e.tel_partner_center.valid()) {
                    int rP = e.tel_partner_resolves_on - w.turn_id;
                    for (int y = 0; y < w.H; ++y) {
                        for (int x = 0; x < w.W; ++x) {
                            int ch = chebyshev(x, y, e.tel_partner_center.x, e.tel_partner_center.y);
                            if (rP == 0) {
                                if (ch >= 2) dm.now_dmg[y][x] += eff_dmg(4) + 4.5;
                            } else if (rP == 1) {
                                // After wind pushes partner on rP==1, if still ch >= 3 partner CANNOT reach ch<=1 in 1 step!
                                if (ch >= 3) dm.now_dmg[y][x] += eff_dmg(4) + 3.0;
                                else if (ch == 2) dm.next_warn[y][x] += 2.5;
                            } else if (rP == 2) {
                                if (ch >= 3) dm.next_warn[y][x] += 2.0 + (ch - 2) * 0.8;
                            }
                        }
                    }
                }
            }
            if (e.telegraph == "PURPLE_BLAST" || e.telegraph == "ICE") {
                if (!e.tel_cells.empty()) {
                    for (const auto& c : e.tel_cells) {
                        if (!w.in_bounds(c.x, c.y)) continue;
                        if (rem == 0) {
                            dm.now_dmg[c.y][c.x] += eff_dmg(3) + 2.5;
                            if (e.telegraph == "ICE") dm.freeze_now[c.y][c.x] = true;
                        } else if (rem == 1) {
                            dm.next_warn[c.y][c.x] += 2.5;
                        }
                    }
                } else if (e.telegraph == "ICE") {
                    Pos center = e.tel_from.valid() ? e.tel_from : Pos{ex, ey};
                    int rng = (e.tel_range > 0) ? e.tel_range : 5;
                    // ICE hits orthogonal rays up to range and adjacent cells around conductor
                    for (const auto& d : DIRS) {
                        for (int k = 1; k <= rng; ++k) {
                            int x = center.x + d.dx * k, y = center.y + d.dy * k;
                            if (!w.in_bounds(x, y) || w.blocks_projectile(x, y)) break;
                            if (rem == 0) {
                                dm.now_dmg[y][x] += eff_dmg(2) + 1.5;
                                dm.freeze_now[y][x] = true;
                            } else if (rem == 1) {
                                dm.next_warn[y][x] += 2.5;
                            }
                        }
                    }
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            int x = center.x + dx, y = center.y + dy;
                            if (!w.in_bounds(x, y)) continue;
                            if (rem == 0) {
                                dm.now_dmg[y][x] += eff_dmg(2) + 1.5;
                                dm.freeze_now[y][x] = true;
                            } else if (rem == 1) {
                                dm.next_warn[y][x] += 2.0;
                            }
                        }
                } else {
                    Pos center = e.tel_target.valid() ? e.tel_target : (e.tel_from.valid() ? e.tel_from : Pos{ex, ey});
                    int rad = (e.tel_radius > 0) ? e.tel_radius : 2;
                    for (int dy = -rad; dy <= rad; ++dy)
                        for (int dx = -rad; dx <= rad; ++dx) {
                            int x = center.x + dx, y = center.y + dy;
                            if (!w.in_bounds(x, y)) continue;
                            int dist_c = std::max(std::abs(dx), std::abs(dy));
                            if (rem == 0) {
                                dm.now_dmg[y][x] += eff_dmg(6) + 3.5;
                            } else if (rem == 1) {
                                // If dist_c <= rad - 1, cannot escape in 1 step next turn! Treat as severe!
                                if (dist_c <= rad - 1) dm.now_dmg[y][x] += eff_dmg(5) + 2.0;
                                else dm.next_warn[y][x] += 4.0;
                            } else if (rem == 2) {
                                dm.next_warn[y][x] += 2.5 + (rad - dist_c) * 1.2;
                            }
                        }
                }
            }
        }

        // Conductor Phase 2 melee (8-dir, every 2 beats when not casting)
        if (e.kind == "CONDUCTOR") {
            if (w.phase >= 2 && e.telegraph.empty() && e.act_prob > 0) {
                double mult = (e.act_prob == 2) ? 1.0 : 0.6;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if ((dx || dy) && w.in_bounds(ex + dx, ey + dy))
                            dm.now_dmg[ey + dy][ex + dx] += mult * eff_dmg(4);
            }
            continue;
        }

        if (e.kind == "BELL_WARDEN") {
            if (e.telegraph == "RINGER_STUNNED" || sim.hit_warden) continue;
            // EXACT RULE:
            // In Phase 2, orthogonal tiles (dx==0 or dy==0, dist==1) trigger RINGER_CHARGE telegraph (0 dmg THIS beat!).
            // RINGER_MELEE ONLY hits the 4 DIAGONAL neighbors (+-1, +-1)!
            double mult = (e.act_prob == 2) ? 1.0 : (e.act_prob == 1 ? 0.6 : 0.0);
            if (mult > 0) {
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        int x = ex + dx, y = ey + dy;
                        if (!w.in_bounds(x, y)) continue;
                        bool is_diag = (dx != 0 && dy != 0);
                        if (is_diag || w.phase < 2) {
                            dm.now_dmg[y][x] += mult * (eff_dmg(4) + 1.5);
                        }
                        // Orthogonal adjacent in Phase 2 triggers RINGER_CHARGE telegraph (handled in 2-ply!)
                    }
                }
            }
            continue;
        }

        if (sim.neutralized[i] || e.stunned || e.frozen || !e.grabbing.empty() || e.invulnerable) continue;
        if (feared) continue;

        if (e.headless) {
            int nx = ex + e.headless_dx, ny = ey + e.headless_dy;
            if (w.in_bounds(nx, ny))
                dm.now_dmg[ny][nx] += eff_dmg(enemy_raw_damage(e.kind)) * 0.5;
            continue;
        }

        if (e.charging) {
            int nx = ex + e.charge_dx, ny = ey + e.charge_dy;
            if (w.in_bounds(nx, ny))
                dm.now_dmg[ny][nx] += eff_dmg(enemy_raw_damage(e.kind)) + 2.0;
            int nx2 = nx + e.charge_dx, ny2 = ny + e.charge_dy;
            if (w.in_bounds(nx2, ny2) && w.walkable_tile(nx, ny))
                dm.next_warn[ny2][nx2] += 2.5;
            continue;
        }

        if (is_minotaur_kind(e.kind)) {
            int mraw = enemy_raw_damage(e.kind);
            for (const auto& d : DIRS) {
                int x1 = ex + d.dx, y1 = ey + d.dy;
                if (w.in_bounds(x1, y1)) dm.now_dmg[y1][x1] += eff_dmg(mraw) + 1.5;
                for (int dist = 2; dist <= 10; ++dist) {
                    int x = ex + d.dx * dist, y = ey + d.dy * dist;
                    if (!w.in_bounds(x, y) || w.blocks_projectile(x, y)) break;
                    int blk = w.enemy_at(x, y, true);
                    if (blk >= 0 && blk != i && !sim.killed[blk]) break;
                    dm.next_warn[y][x] += 0.9;
                }
            }
            continue;
        }

        double act_w = (e.act_prob == 2) ? 1.0 : (e.act_prob == 1 ? 0.85 : 0.0);
        if (act_w <= 0.0) {
            if (is_8dir_enemy(e.kind)) {
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if ((dx || dy) && w.in_bounds(ex + dx, ey + dy))
                            dm.next_warn[ey + dy][ex + dx] += 0.4;
            } else {
                for (const auto& d : DIRS) {
                    int x = ex + d.dx, y = ey + d.dy;
                    if (w.in_bounds(x, y)) dm.next_warn[y][x] += 0.3;
                }
            }
            continue;
        }

        int raw = enemy_raw_damage(e.kind);
        if (is_monkey_kind(e.kind)) {
            for (const auto& d : DIRS) {
                int x = ex + d.dx, y = ey + d.dy;
                if (w.in_bounds(x, y)) {
                    dm.grab_now[y][x] = true;
                    dm.now_dmg[y][x] += 4.5;
                }
            }
            continue;
        }

        if (is_bat_kind(e.kind)) {
            if (e.kind == "GREEN_BAT") {
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if ((dx || dy) && w.in_bounds(ex + dx, ey + dy))
                            dm.now_dmg[ey + dy][ex + dx] += act_w * 0.55 * eff_dmg(raw);
            } else {
                for (const auto& d : DIRS) {
                    int x = ex + d.dx, y = ey + d.dy;
                    if (w.in_bounds(x, y)) dm.now_dmg[y][x] += act_w * 0.7 * eff_dmg(raw);
                }
            }
            continue;
        }

        if (is_8dir_enemy(e.kind)) {
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if ((dx || dy) && w.in_bounds(ex + dx, ey + dy))
                        dm.now_dmg[ey + dy][ex + dx] += act_w * eff_dmg(raw);
            continue;
        }

        for (const auto& d : DIRS) {
            int x = ex + d.dx, y = ey + d.dy;
            if (w.in_bounds(x, y)) dm.now_dmg[y][x] += act_w * eff_dmg(raw);
        }

        if (is_mage_kind(e.kind)) {
            for (const auto& d : DIRS) {
                for (int dist = 2; dist <= 5; ++dist) {
                    int x = ex + d.dx * dist, y = ey + d.dy * dist;
                    if (!w.in_bounds(x, y) || w.blocks_projectile(x, y)) break;
                    dm.mage_pull_risk[y][x] = true;
                }
            }
        }

        // CRITICAL: BLUE_DRAGON ICE_BREATH has ONLY 1 turn warning (resolves_on == turn_id)!
        // Standing at (ex +- 2, ey) (r=2, hw=0) is a MATHEMATICAL CHECKMATE FREEZE (all 4 neighbors inside cone)!
        if (e.kind == "BLUE_DRAGON") {
            for (const auto& d : DIRS) {
                bool is_horiz = (d.dx != 0);
                int px = -d.dy, py = d.dx;
                for (int r = 1; r <= 3; ++r) {
                    int cx = ex + d.dx * r, cy = ey + d.dy * r;
                    for (int hw = -(r - 1); hw <= (r - 1); ++hw) {
                        int tx = cx + px * hw, ty = cy + py * hw;
                        if (!w.in_bounds(tx, ty)) continue;
                        if (is_horiz && r == 2 && hw == 0) {
                            // 0-escape checkmate tile! Treat as guaranteed freeze next turn!
                            dm.now_dmg[ty][tx] += 2.6;
                            dm.freeze_now[ty][tx] = true;
                        } else if (is_horiz && r == 3 && std::abs(hw) <= 1) {
                            dm.next_warn[ty][tx] += (hw == 0) ? 5.5 : 3.2;
                        } else if (!is_horiz && r == 2 && hw == 0) {
                            dm.next_warn[ty][tx] += 4.5;
                        } else {
                            dm.next_warn[ty][tx] += is_horiz ? 2.6 : 1.5;
                        }
                    }
                }
            }
        } else if (e.kind == "RED_DRAGON") {
            for (int side : {-1, 1}) {
                for (int r = 1; r <= 12; ++r) {
                    int tx = ex + side * r;
                    if (!w.in_bounds(tx, ey) || w.blocks_projectile(tx, ey)) break;
                    dm.next_warn[ey][tx] += 1.2;
                }
            }
        }
    }

    (void)is_partner;
    return dm;
}

// ============================================================
// 2-PLY ESCAPE / SURVIVAL LOOKAHEAD
// Predicts enemy positions after turn_id, checks best next-turn survival!
// ============================================================
struct NextTurnSafety {
    double min_dmg = 0.0;
    int safe_moves = 0;
};

NextTurnSafety check_next_turn_ringer(const World& w, const BotMemory& mem, const SimResult& sim,
                                      const DangerMap& dm1) {
    bool feared = (mem.feared_until >= w.turn_id + 1) || sim.used_fear;
    double dmg2[H_MAX][W_MAX]{};
    bool occ2[H_MAX][W_MAX]{};

    auto eff_dmg = [&](int raw) -> double {
        return (double)std::max(1, raw - w.lead.armor);
    };

    // Inherit next_warn hazards that become immediate on turn_id + 1 (bombs, fire, telegraphs)
    for (const auto& f : w.fires)
        if (w.in_bounds(f.x, f.y)) dmg2[f.y][f.x] += 1.2;
    for (const auto& b : w.bombs) {
        if (b.resolves_on == w.turn_id + 1) {
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (w.in_bounds(b.x + dx, b.y + dy)) dmg2[b.y + dy][b.x + dx] += eff_dmg(4) + 2.0;
        }
    }

    // Predict each surviving enemy's position and next-turn attack zone
    for (int i = 0; i < (int)w.enemies.size(); ++i) {
        if (sim.killed[i]) continue;
        const Enemy& e = w.enemies[i];
        if (is_static_prop(e.kind)) continue;
        int ex = sim.new_ex[i], ey = sim.new_ey[i];

        if (e.kind == "BELL_WARDEN") {
            if (e.telegraph == "RINGER_STUNNED" || sim.hit_warden) {
                occ2[ey][ex] = true;
                continue;
            }
            if (e.telegraph == "RINGER_CHARGE" && e.tel_resolves_on == w.turn_id) {
                continue;
            }
            // In Phase 2, orthogonal alignment with clear static sight makes warden telegraph RINGER_CHARGE!
            bool will_telegraph_charge = false;
            if (w.phase >= 2 && ((sim.lx == ex && sim.ly != ey) || (sim.ly == ey && sim.lx != ex))) {
                int cdx = (sim.lx > ex) ? 1 : (sim.lx < ex ? -1 : 0);
                int cdy = (sim.ly > ey) ? 1 : (sim.ly < ey ? -1 : 0);
                will_telegraph_charge = true;
                int cx = ex + cdx, cy = ey + cdy;
                while (cx != sim.lx || cy != sim.ly) {
                    if (!w.in_bounds(cx, cy) || w.blocks_projectile(cx, cy)) {
                        will_telegraph_charge = false;
                        break;
                    }
                    cx += cdx; cy += cdy;
                }
            }
            int nex = ex, ney = ey;
            if (!will_telegraph_charge && (w.phase >= 2 || e.act_prob >= 1)) {
                int stepx = (sim.lx > ex) ? 1 : (sim.lx < ex ? -1 : 0);
                int stepy = (sim.ly > ey) ? 1 : (sim.ly < ey ? -1 : 0);
                if (w.walkable_tile(ex + stepx, ey + stepy) && !(ex + stepx == sim.lx && ey + stepy == sim.ly)) {
                    nex = ex + stepx; ney = ey + stepy;
                }
            }
            occ2[ney][nex] = true;
            if (will_telegraph_charge) {
                int cdx = (sim.lx > ex) ? 1 : (sim.lx < ex ? -1 : 0);
                int cdy = (sim.ly > ey) ? 1 : (sim.ly < ey ? -1 : 0);
                int cx = ex + cdx, cy = ey + cdy;
                while (w.in_bounds(cx, cy) && !w.blocks_projectile(cx, cy)) {
                    dmg2[cy][cx] += eff_dmg(8) + 4.5;
                    cx += cdx; cy += cdy;
                }
            } else if (w.phase >= 2) {
                // Only diagonal neighbors suffer RINGER_MELEE!
                for (int dy : {-1, 1})
                    for (int dx : {-1, 1})
                        if (w.in_bounds(nex + dx, ney + dy))
                            dmg2[ney + dy][nex + dx] += eff_dmg(4);
            }
            continue;
        }

        if (feared || e.frozen) {
            occ2[ey][ex] = true;
            continue;
        }
        if (e.stunned) {
            occ2[ey][ex] = true;
            continue;
        }

        // Advance enemy if it acts THIS turn
        int nex = ex, ney = ey;
        bool acted_this_turn = false;
        if (e.charging) {
            int cx = ex + e.charge_dx, cy = ey + e.charge_dy;
            if (w.walkable_tile(cx, cy) && !(cx == sim.lx && cy == sim.ly)) {
                nex = cx; ney = cy;
                int nx2 = nex + e.charge_dx, ny2 = ney + e.charge_dy;
                if (w.in_bounds(nx2, ny2)) dmg2[ny2][nx2] += eff_dmg(enemy_raw_damage(e.kind));
            }
            occ2[ney][nex] = true;
            continue;
        }
        if (e.headless) {
            int cx = ex + e.headless_dx, cy = ey + e.headless_dy;
            if (w.walkable_tile(cx, cy)) { nex = cx; ney = cy; }
            occ2[ney][nex] = true;
            continue;
        }

        if (!sim.neutralized[i] && e.act_prob >= 1 && e.telegraph.empty()) {
            acted_this_turn = true;
            if (is_8dir_enemy(e.kind)) {
                int sx = (sim.lx > ex) ? 1 : (sim.lx < ex ? -1 : 0);
                int sy = (sim.ly > ey) ? 1 : (sim.ly < ey ? -1 : 0);
                if (w.walkable_tile(ex + sx, ey + sy) && !(ex + sx == sim.lx && ey + sy == sim.ly)) {
                    nex = ex + sx; ney = ey + sy;
                }
            } else if (!is_bat_kind(e.kind)) {
                int dx = sim.lx - ex, dy = sim.ly - ey;
                int sx = 0, sy = 0;
                if (std::abs(dx) >= std::abs(dy)) sx = (dx > 0) ? 1 : (dx < 0 ? -1 : 0);
                else sy = (dy > 0) ? 1 : (dy < 0 ? -1 : 0);
                if (w.walkable_tile(ex + sx, ey + sy) && !(ex + sx == sim.lx && ey + sy == sim.ly)) {
                    nex = ex + sx; ney = ey + sy;
                }
            }
        }
        occ2[ney][nex] = true;

        // Will this enemy attack NEXT turn?
        int per = enemy_base_period(e.kind);
        bool acts_next = (per == 1) || is_minotaur_kind(e.kind) ||
                         (per == 2 && !acted_this_turn);
        if (acts_next) {
            double dval = eff_dmg(enemy_raw_damage(e.kind));
            if (is_8dir_enemy(e.kind)) {
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if ((dx || dy) && w.in_bounds(nex + dx, ney + dy))
                            dmg2[ney + dy][nex + dx] += dval;
            } else {
                for (const auto& d : DIRS) {
                    int x = nex + d.dx, y = ney + d.dy;
                    if (w.in_bounds(x, y)) dmg2[y][x] += dval;
                }
            }
        }
    }

    (void)dm1;
    NextTurnSafety res;
    res.min_dmg = 1e9;
    res.safe_moves = 0;
    // Check 5 actions next turn (WAIT + 4 DIRS)
    const int opts[5][2] = {{0,0},{0,-1},{1,0},{0,1},{-1,0}};
    for (int k = 0; k < 5; ++k) {
        int nx = sim.lx + opts[k][0], ny = sim.ly + opts[k][1];
        if (k > 0 && (!w.walkable_tile(nx, ny) || occ2[ny][nx])) continue;
        double d = dmg2[ny][nx];
        if (d < res.min_dmg) res.min_dmg = d;
        if (d < 0.5) res.safe_moves++;
    }
    if (res.min_dmg > 1e8) res.min_dmg = 5.0;
    return res;
}

// ============================================================
// Safety-Weighted Dijkstra Distance Map (Routes around crowds!)
// ============================================================
void compute_weighted_goal_dist(const World& w, const std::vector<Pos>& targets,
                                const double tile_penalty[H_MAX][W_MAX],
                                double out_dist[H_MAX][W_MAX]) {
    for (int y = 0; y < w.H; ++y)
        for (int x = 0; x < w.W; ++x)
            out_dist[y][x] = 1e9;

    using Item = std::pair<double, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> pq;
    for (const auto& t : targets) {
        if (w.walkable_tile(t.x, t.y)) {
            out_dist[t.y][t.x] = 0.0;
            pq.push({0.0, t.y * w.W + t.x});
        }
    }
    while (!pq.empty()) {
        auto [d, u] = pq.top();
        pq.pop();
        int ux = u % w.W, uy = u / w.W;
        if (d > out_dist[uy][ux] + 1e-9) continue;
        for (const auto& dir : DIRS) {
            int vx = ux + dir.dx, vy = uy + dir.dy;
            if (!w.walkable_tile(vx, vy)) continue;
            double step_c = 1.0 + tile_penalty[vy][vx];
            double nd = d + step_c;
            if (nd + 1e-9 < out_dist[vy][vx]) {
                out_dist[vy][vx] = nd;
                pq.push({nd, vy * w.W + vx});
            }
        }
    }
}

void build_crowd_penalty(const World& w, double pen[H_MAX][W_MAX]) {
    for (int y = 0; y < w.H; ++y)
        for (int x = 0; x < w.W; ++x)
            pen[y][x] = 0.0;

    for (const auto& f : w.fires)
        if (w.in_bounds(f.x, f.y)) pen[f.y][f.x] += 10.0;

    for (const auto& b : w.bombs) {
        if (b.resolves_on - w.turn_id <= 1) {
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (w.in_bounds(b.x + dx, b.y + dy)) pen[b.y + dy][b.x + dx] += 14.0;
        }
    }
    if (w.has_stage_bomb && w.stage_bomb_pos.valid() && w.stage_bomb_resolves_on - w.turn_id <= 1) {
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if (w.in_bounds(w.stage_bomb_pos.x + dx, w.stage_bomb_pos.y + dy))
                    pen[w.stage_bomb_pos.y + dy][w.stage_bomb_pos.x + dx] += 14.0;
    }

    // Strong penalty on outer-wall and coffin-corner dead-end traps!
    for (int y = 0; y < w.H; ++y) {
        for (int x = 0; x < w.W; ++x) {
            if (!w.walkable_tile(x, y)) continue;
            bool wx = (x <= 1 || x >= w.W - 2);
            bool wy = (y <= 1 || y >= w.H - 2);
            bool near_coffin = ((x <= 2 || x >= w.W - 3) && (y <= 2 || y >= w.H - 3) && (wx || wy));
            if (near_coffin) pen[y][x] += 22.0;
            else if (wx && wy) pen[y][x] += 12.0;
            else if (wx || wy) pen[y][x] += 3.5;
        }
    }

    for (const auto& e : w.enemies) {
        if (is_static_prop(e.kind)) continue;
        if (e.kind == "BELL_WARDEN" && e.telegraph == "RINGER_STUNNED") continue;
        if (e.kind == "CONDUCTOR") continue;
        if (w.in_bounds(e.x, e.y)) pen[e.y][e.x] += 25.0;
        if (e.kind == "BELL_WARDEN" && w.phase >= 2) {
            // Only penalize diagonal neighbors of warden (melee zone), NOT orthogonal trigger line!
            for (int dy : {-1, 1})
                for (int dx : {-1, 1})
                    if (w.in_bounds(e.x + dx, e.y + dy)) pen[e.y + dy][e.x + dx] += 10.0;
            continue;
        }
        double r1 = (is_8dir_enemy(e.kind) || is_minotaur_kind(e.kind)) ? 10.0 : 6.0;
        double r2 = 2.0;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                int x = e.x + dx, y = e.y + dy;
                if (!w.in_bounds(x, y)) continue;
                int ch = std::max(std::abs(dx), std::abs(dy));
                if (ch == 1) pen[y][x] += r1;
                else if (ch == 2) pen[y][x] += r2;
            }
        }
    }
}

// ============================================================
// DUET JOINT A* PLANNER
// ============================================================
struct JointPlan {
    bool found = false;
    int first_dir = -1;
    int dist = INF;
};

JointPlan solve_duet_joint_astar(const World& w, const BotMemory& mem, Pos t1, Pos t2,
                                 bool avoid_enemies, int max_expansions = 4500) {
    JointPlan jp;
    if (!w.has_partner) return jp;
    if ((w.lead.x == t1.x && w.lead.y == t1.y && w.partner.x == t2.x && w.partner.y == t2.y) ||
        (w.lead.x == t2.x && w.lead.y == t2.y && w.partner.x == t1.x && w.partner.y == t1.y)) {
        jp.found = true;
        jp.dist = 0;
        return jp;
    }

    bool soft_block[H_MAX][W_MAX]{};
    if (avoid_enemies) {
        for (const auto& e : w.enemies) {
            if (!is_static_prop(e.kind) && w.in_bounds(e.x, e.y))
                soft_block[e.y][e.x] = true;
        }
        for (const auto& f : w.fires)
            if (w.in_bounds(f.x, f.y)) soft_block[f.y][f.x] = true;
    }

    auto walkable = [&](int x, int y) -> bool {
        if (!w.walkable_tile(x, y)) return false;
        if (avoid_enemies && soft_block[y][x] && !(x == t1.x && y == t1.y) && !(x == t2.x && y == t2.y))
            return false;
        return true;
    };

    auto heuristic = [&](int lx, int ly, int px, int py) -> int {
        int d1a = mem.tile_dist(w, lx, ly, t1.x, t1.y);
        int d1b = mem.tile_dist(w, px, py, t2.x, t2.y);
        int h1 = (d1a >= INF || d1b >= INF) ? INF : std::max(d1a, d1b);
        int d2a = mem.tile_dist(w, lx, ly, t2.x, t2.y);
        int d2b = mem.tile_dist(w, px, py, t1.x, t1.y);
        int h2 = (d2a >= INF || d2b >= INF) ? INF : std::max(d2a, d2b);
        int h = std::min(h1, h2);
        return (h >= INF) ? 100 : h;
    };

    int init_inv = std::min(6, w.partner.inverted_beats);
    auto pack = [](int lx, int ly, int px, int py, int inv) -> uint32_t {
        return (uint32_t)lx | ((uint32_t)ly << 5) | ((uint32_t)px << 9) |
               ((uint32_t)py << 14) | ((uint32_t)inv << 18);
    };

    struct Node {
        int f, g, first_dir;
        uint32_t state;
        bool operator>(const Node& o) const {
            if (f != o.f) return f > o.f;
            return g > o.g;
        }
    };

    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;
    std::unordered_map<uint32_t, int> best_g;
    best_g.reserve(max_expansions * 2);

    uint32_t s0 = pack(w.lead.x, w.lead.y, w.partner.x, w.partner.y, init_inv);
    int h0 = heuristic(w.lead.x, w.lead.y, w.partner.x, w.partner.y);
    pq.push({h0, 0, -1, s0});
    best_g[s0] = 0;

    int expansions = 0;
    int best_partial_h = h0;
    int best_partial_dir = -1;

    while (!pq.empty() && expansions < max_expansions) {
        Node cur = pq.top();
        pq.pop();
        auto it = best_g.find(cur.state);
        if (it != best_g.end() && cur.g > it->second) continue;

        int lx = cur.state & 31;
        int ly = (cur.state >> 5) & 15;
        int px = (cur.state >> 9) & 31;
        int py = (cur.state >> 14) & 15;
        int inv = (cur.state >> 18) & 7;

        if ((lx == t1.x && ly == t1.y && px == t2.x && py == t2.y) ||
            (lx == t2.x && ly == t2.y && px == t1.x && py == t1.y)) {
            jp.found = true;
            jp.first_dir = cur.first_dir;
            jp.dist = cur.g;
            return jp;
        }

        int ch = heuristic(lx, ly, px, py);
        if (cur.first_dir >= 0 && ch < best_partial_h) {
            best_partial_h = ch;
            best_partial_dir = cur.first_dir;
        }

        ++expansions;
        if (cur.g >= 42) continue;

        for (int d = 0; d < 4; ++d) {
            int dx = DIRS[d].dx, dy = DIRS[d].dy;
            int pdx = (inv > 0) ? -dx : dx;
            int pdy = (inv > 0) ? -dy : dy;
            int nlx = lx + dx, nly = ly + dy;
            int npx = px + pdx, npy = py + pdy;
            bool l_ok = walkable(nlx, nly);
            bool p_ok = walkable(npx, npy);
            int flx = l_ok ? nlx : lx;
            int fly = l_ok ? nly : ly;
            int fpx = p_ok ? npx : px;
            int fpy = p_ok ? npy : py;
            if ((flx == fpx && fly == fpy) || (flx == px && fly == py && fpx == lx && fpy == ly)) {
                if (!l_ok && p_ok) { fpx = px; fpy = py; }
                else if (l_ok && !p_ok) { flx = lx; fly = ly; }
                else { flx = lx; fly = ly; fpx = px; fpy = py; }
            }
            int ninv = (inv > 0) ? (inv - 1) : 0;
            uint32_t ns = pack(flx, fly, fpx, fpy, ninv);
            int ng = cur.g + 1;
            auto git = best_g.find(ns);
            if (git == best_g.end() || ng < git->second) {
                best_g[ns] = ng;
                int nh = heuristic(flx, fly, fpx, fpy);
                int fdir = (cur.first_dir >= 0) ? cur.first_dir : d;
                pq.push({ng + nh, ng, fdir, ns});
            }
        }
    }

    if (best_partial_dir >= 0) {
        jp.found = false;
        jp.first_dir = best_partial_dir;
        jp.dist = best_partial_h + 20;
    }
    return jp;
}

// ============================================================
// RINGER STRATEGY & DECISION (V3: Perimeter Kiting + Crowd-Aware Dijkstra + 2-ply Safety)
// ============================================================
std::string decide_ringer(const World& w, const BotMemory& mem) {
    std::vector<std::string> candidates = {"UP", "RIGHT", "DOWN", "LEFT", "WAIT"};
    if (is_throwable_weapon(w.lead.weapon)) {
        candidates.push_back("THROW_UP");
        candidates.push_back("THROW_RIGHT");
        candidates.push_back("THROW_DOWN");
        candidates.push_back("THROW_LEFT");
    }
    if (!w.lead.consumables[0].empty()) candidates.push_back("USE_ITEM");
    if (!w.lead.consumables[1].empty()) candidates.push_back("USE_ITEM_2");
    if (w.lead.bombs > 0) candidates.push_back("USE_BOMB");

    const Enemy* bw = (w.warden_idx >= 0) ? &w.enemies[w.warden_idx] : nullptr;
    bool bw_stunned = (bw && bw->telegraph == "RINGER_STUNNED" &&
                       (bw->tel_through_turn < 0 || w.turn_id <= bw->tel_through_turn));

    std::vector<int> unrung_bells;
    for (int i = 0; i < (int)w.bells.size(); ++i) {
        if (!w.bells[i].rung && !w.bells[i].broken) unrung_bells.push_back(i);
    }

    double crowd_pen[H_MAX][W_MAX];
    build_crowd_penalty(w, crowd_pen);

    enum GoalMode {
        GOAL_KILL_STUNNED_WARDEN,
        GOAL_PICK_WEAPON,
        GOAL_RING_BELL,
        GOAL_DODGE_GONG_CHARGE,
        GOAL_LURE_GONG,
        GOAL_KITE_AWAY_CROWD,
        GOAL_WAKE_GATE_KILL
    };

    GoalMode mode = GOAL_WAKE_GATE_KILL;
    std::vector<Pos> goal_tiles;
    bool gong_charge_aligned = false;

    if (bw_stunned) {
        mode = GOAL_KILL_STUNNED_WARDEN;
        int rem_stun = (bw->tel_through_turn >= 0) ? (bw->tel_through_turn - w.turn_id) : 3;
        int dist_to_bw = manhattan(w.lead.x, w.lead.y, bw->x, bw->y);
        auto is_alcove = [&](int x, int y) {
            return x == 0 || x == w.W - 1 || y == 0 || y == w.H - 1;
        };
        // Halve crowd_pen when warden is stunned so we don't detour around resting mobs and miss the stun window!
        for (int y = 0; y < w.H; ++y)
            for (int x = 0; x < w.W; ++x)
                crowd_pen[y][x] *= 0.4;
        // If we have a throwable weapon, include clear throw-line tiles!
        if (is_throwable_weapon(w.lead.weapon) && dist_to_bw >= 2 && (dist_to_bw > rem_stun || dist_to_bw >= 2)) {
            for (const auto& d : DIRS) {
                for (int k = 1; k <= 14; ++k) {
                    int x = bw->x + d.dx * k, y = bw->y + d.dy * k;
                    if (!w.in_bounds(x, y) || is_alcove(x, y)) break;
                    if (w.map[y][x] != '.') break;
                    goal_tiles.push_back({x, y});
                    if ((w.lead.weapon == "spear" || w.lead.weapon == "titanium_spear") && w.enemy_at(x, y, true) >= 0) break;
                }
            }
        }
        // Include ONLY non-alcove melee adjacent tiles (the open front tile (gx+in_dx, gy+in_dy)!)
        for (const auto& d : DIRS) {
            int x = bw->x + d.dx, y = bw->y + d.dy;
            if (w.walkable_tile(x, y) && !is_alcove(x, y)) goal_tiles.push_back({x, y});
        }
    } else if (w.lead.weapon == "fists" && !w.ground_items.empty()) {
        mode = GOAL_PICK_WEAPON;
        for (const auto& gi : w.ground_items) {
            if (gi.kind == "WEAPON") {
                if (gi.requires_exit && w.lead.x == gi.x && w.lead.y == gi.y) {
                    for (const auto& d : DIRS) {
                        int x = gi.x + d.dx, y = gi.y + d.dy;
                        if (w.walkable_tile(x, y)) goal_tiles.push_back({x, y});
                    }
                } else {
                    goal_tiles.push_back({gi.x, gi.y});
                }
            }
        }
    } else if (!unrung_bells.empty()) {
        mode = GOAL_RING_BELL;
        int best_bi = unrung_bells[0];
        double best_bscore = -1e9;
        for (int bi : unrung_bells) {
            const Bell& b = w.bells[bi];
            int dl = manhattan(w.lead.x, w.lead.y, b.x, b.y);
            int dbw = bw ? manhattan(bw->x, bw->y, b.x, b.y) : 100;
            bool is_target = (bi + 1 == w.target_bell);
            // Count enemies near bell
            int near_cnt = 0;
            for (const auto& e : w.enemies)
                if (!is_static_prop(e.kind) && e.kind != "BELL_WARDEN" && manhattan(e.x, e.y, b.x, b.y) <= 3)
                    near_cnt++;
            double sc = -dl * 2.2 - near_cnt * 3.0;
            if (is_target) {
                if (dl <= dbw * 2 - 2) sc += 18.0; // beat warden to its target bell!
                else sc -= 15.0; // warden is already almost there
            }
            if (sc > best_bscore) {
                best_bscore = sc;
                best_bi = bi;
            }
        }
        const Bell& b = w.bells[best_bi];
        // Prefer ringing bells from the open center-facing side so newly spawned monsters don't trap us against walls!
        int cx = w.W / 2, cy = w.H / 2;
        std::vector<std::pair<int, Pos>> adj;
        for (const auto& d : DIRS) {
            int x = b.x + d.dx, y = b.y + d.dy;
            if (w.walkable_tile(x, y)) {
                adj.push_back({manhattan(x, y, cx, cy), {x, y}});
            }
        }
        std::sort(adj.begin(), adj.end(), [](const auto& a, const auto& c) { return a.first < c.first; });
        for (int k = 0; k < (int)adj.size() && k < 2; ++k) goal_tiles.push_back(adj[k].second);
        if (goal_tiles.empty()) {
            for (const auto& kv : adj) goal_tiles.push_back(kv.second);
        }
    } else if (w.gong.valid() && bw) {
        int gx = w.gong.x, gy = w.gong.y;
        int in_dx = (gx == 0) ? 1 : (gx == w.W - 1 ? -1 : 0);
        int in_dy = (gy == 0) ? 1 : (gy == w.H - 1 ? -1 : 0);
        bool horiz_gong = (in_dx != 0);

        if (bw->telegraph == "RINGER_CHARGE") {
            bool toward_gong = (bw->tel_dx == -in_dx && bw->tel_dy == -in_dy &&
                                (horiz_gong ? (bw->y == gy) : (bw->x == gx)));
            if (toward_gong) {
                gong_charge_aligned = true;
                mode = GOAL_DODGE_GONG_CHARGE;
                int ix = gx + in_dx, iy = gy + in_dy;
                if (horiz_gong) {
                    if (w.walkable_tile(ix, iy - 1)) goal_tiles.push_back({ix, iy - 1});
                    if (w.walkable_tile(ix, iy + 1)) goal_tiles.push_back({ix, iy + 1});
                } else {
                    if (w.walkable_tile(ix - 1, iy)) goal_tiles.push_back({ix - 1, iy});
                    if (w.walkable_tile(ix + 1, iy)) goal_tiles.push_back({ix + 1, iy});
                }
            }
        }

        if (mode != GOAL_DODGE_GONG_CHARGE) {
            // Check how crowded the gong approach zone is!
            int first_bell_dist = 100;
            for (int k = 1; k < 18; ++k) {
                int cx = gx + in_dx * k, cy = gy + in_dy * k;
                if (!w.in_bounds(cx, cy) || w.map[cy][cx] == '#') break;
                if (w.map[cy][cx] == 'B') { first_bell_dist = k; break; }
            }
            int gong_crowd = 0;
            for (const auto& e : w.enemies) {
                if (is_static_prop(e.kind) || e.kind == "BELL_WARDEN") continue;
                if (manhattan(e.x, e.y, gx + in_dx * 2, gy + in_dy * 2) <= 3) gong_crowd++;
            }

            // Check if warden is aligned and unobstructed by STATIC bells to gong!
            // Note: movable monsters on the axis get ONE-SHOT KILLED by warden's RINGER_CHARGE, so still lure!
            bool bw_on_axis = horiz_gong ? (bw->y == gy) : (bw->x == gx);
            int bw_axis_dist = horiz_gong ? std::abs(bw->x - gx) : std::abs(bw->y - gy);
            bool axis_clear_to_bw = bw_on_axis && bw_axis_dist < first_bell_dist;

            if (axis_clear_to_bw && bw_axis_dist >= 2) {
                // PERFECT SHOT! Stand on axis between gong and warden (prefer k=2..7, NEVER k=1 against outer wall unless bw_axis_dist==2!)
                mode = GOAL_LURE_GONG;
                int min_k = (bw_axis_dist >= 3) ? 2 : 1;
                int max_prefer = std::min(bw_axis_dist - 1, is_throwable_weapon(w.lead.weapon) ? 7 : 5);
                for (int k = min_k; k <= max_prefer; ++k) {
                    int tx = gx + in_dx * k, ty = gy + in_dy * k;
                    if (w.walkable_tile(tx, ty)) goal_tiles.push_back({tx, ty});
                }
                if (goal_tiles.empty()) {
                    for (int k = 1; k < bw_axis_dist; ++k) {
                        int tx = gx + in_dx * k, ty = gy + in_dy * k;
                        if (w.walkable_tile(tx, ty)) goal_tiles.push_back({tx, ty});
                    }
                }
            } else if (gong_crowd >= 4 && mem.feared_until < w.turn_id) {
                // EXPLOIT 2x SPEED ADVANTAGE:
                // Bell Warden moves every beat (period 1); mobs move every 2-4 beats!
                // If the gong mouth is clogged with >=4 mobs, kite mobs away toward the opposite open side,
                // then sprint back to the gong with ONLY the 2x-faster Warden following us!
                mode = GOAL_KITE_AWAY_CROWD;
                for (int k : {7, 8, 9, 10}) {
                    for (int lat : {-3, -2, 0, 2, 3}) {
                        int tx = gx + in_dx * k + (horiz_gong ? 0 : lat);
                        int ty = gy + in_dy * k + (horiz_gong ? lat : 0);
                        if (tx >= 3 && tx <= w.W - 4 && ty >= 3 && ty <= w.H - 4 && w.walkable_tile(tx, ty)) {
                            goal_tiles.push_back({tx, ty});
                        }
                    }
                }
                if (goal_tiles.empty()) {
                    goal_tiles.push_back({w.W / 2, w.H / 2});
                }
            } else {
                // DETERMINISTIC GONG-WAIT TRAP (STRICTLY k >= 2 so BOTH perpendicular escape exits stay open!):
                mode = GOAL_LURE_GONG;
                int bw_depth = horiz_gong ? std::abs(bw->x - gx) : std::abs(bw->y - gy);
                int bw_signed_off = horiz_gong ? (bw->y - gy) : (bw->x - gx);
                int mirror_lat = (bw_signed_off > 0) ? -1 : (bw_signed_off < 0 ? 1 : 1);
                int lat_dx = horiz_gong ? 0 : mirror_lat;
                int lat_dy = horiz_gong ? mirror_lat : 0;

                if (bw_depth >= 3) {
                    // Stand at k=2 or k=3 (open on ALL 4 sides, NEVER trapped against outer wall!)
                    for (int k : {2, 3}) {
                        int tx = gx + in_dx * k + lat_dx, ty = gy + in_dy * k + lat_dy;
                        if (w.walkable_tile(tx, ty)) goal_tiles.push_back({tx, ty});
                    }
                } else {
                    // Warden is shallow (depth <= 2 or inside alcove) -> pull warden out to depth >= 4 first!
                    for (int k : {4, 5, 6}) {
                        int tx = gx + in_dx * k + lat_dx, ty = gy + in_dy * k + lat_dy;
                        if (w.walkable_tile(tx, ty)) goal_tiles.push_back({tx, ty});
                    }
                }
                if (goal_tiles.empty()) {
                    for (int k = 2; k <= 4; ++k) {
                        int tx = gx + in_dx * k, ty = gy + in_dy * k;
                        if (w.walkable_tile(tx, ty)) goal_tiles.push_back({tx, ty});
                    }
                }
            }
        }
    } else {
        // Wake gate: kill 2 minibosses!
        mode = GOAL_WAKE_GATE_KILL;
        bool has_fireball = (w.lead.consumables[0] == "scroll_fireball" || w.lead.consumables[1] == "scroll_fireball");
        if (has_fireball) {
            // Find rows with >= 2 minibosses (or 1 high-HP miniboss) with clear horizontal line of sight!
            int best_row_hits = 0;
            std::vector<Pos> fb_best;
            for (int y = 2; y <= w.H - 3; ++y) {
                for (int x = 2; x <= w.W - 3; ++x) {
                    if (!w.walkable_tile(x, y)) continue;
                    int mb_hits = 0;
                    for (int side : {-1, 1}) {
                        int cx = x + side;
                        while (w.in_bounds(cx, y) && !w.blocks_projectile(cx, y)) {
                            int ei = w.enemy_at(cx, y, true);
                            if (ei >= 0 && is_miniboss(w.enemies[ei].kind)) mb_hits++;
                            cx += side;
                        }
                    }
                    if (mb_hits > best_row_hits) {
                        best_row_hits = mb_hits;
                        fb_best.clear();
                        fb_best.push_back({x, y});
                    } else if (mb_hits > 0 && mb_hits == best_row_hits) {
                        fb_best.push_back({x, y});
                    }
                }
            }
            if (best_row_hits >= 1 && !fb_best.empty()) {
                goal_tiles = fb_best;
            }
        }
        if (goal_tiles.empty()) {
            int best_mi = -1;
            double best_mscore = -1e9;
            for (int i = 0; i < (int)w.enemies.size(); ++i) {
                const Enemy& e = w.enemies[i];
                if (!is_miniboss(e.kind)) continue;
                int d = manhattan(w.lead.x, w.lead.y, e.x, e.y);
                int crowd = 0;
                for (const auto& o : w.enemies)
                    if (o.id != e.id && !is_static_prop(o.kind) && manhattan(o.x, o.y, e.x, e.y) <= 2) crowd++;
                double sc = -d * 1.4 - e.hp * 2.5 - crowd * 4.5;
                if (e.kind == "OGRE") sc += 8.0;
                else if (e.kind == "RIFT_SPECTER") sc += 5.0;
                else if (e.kind == "HEAVY_MINOTAUR") sc += (e.stunned ? 12.0 : 3.0);
                else if (e.kind == "BLUE_DRAGON") sc -= 2.5;
                if (sc > best_mscore) {
                    best_mscore = sc;
                    best_mi = i;
                }
            }
            if (best_mi >= 0) {
                const Enemy& mb = w.enemies[best_mi];
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (w.in_bounds(mb.x + dx, mb.y + dy))
                            crowd_pen[mb.y + dy][mb.x + dx] = std::max(0.0, crowd_pen[mb.y + dy][mb.x + dx] - 10.0);
                for (const auto& d : DIRS) {
                    int x = mb.x + d.dx, y = mb.y + d.dy;
                    if (w.walkable_tile(x, y)) goal_tiles.push_back({x, y});
                    int x2 = mb.x + 2 * d.dx, y2 = mb.y + 2 * d.dy;
                    if (w.walkable_tile(x2, y2)) goal_tiles.push_back({x2, y2});
                }
            }
        }
    }

    double wdist[H_MAX][W_MAX];
    compute_weighted_goal_dist(w, goal_tiles, crowd_pen, wdist);
    double cur_gdist = (w.in_bounds(w.lead.x, w.lead.y) && wdist[w.lead.y][w.lead.x] < 1e8)
                       ? wdist[w.lead.y][w.lead.x] : 200.0;

    // Evaluate all candidate actions
    std::string best_act = "WAIT";
    double best_score = -1e18;
    int low_hp_thresh = std::max(4, w.lead.max_hp - 3);

    // Precompute current WAIT danger to evaluate fear/emergency items
    SimResult wait_sim = simulate_action(w, "WAIT");
    DangerMap wait_dm = build_danger_map(w, mem, wait_sim, w.lead.armor,
                                         w.lead.invulnerable_beats > 0, false);

    bool cur_in_alcove = (w.lead.x == 0 || w.lead.x == w.W - 1 || w.lead.y == 0 || w.lead.y == w.H - 1);

    for (const auto& act : candidates) {
        SimResult sim = simulate_action(w, act);
        if (!sim.valid) continue;

        bool in_alcove = (sim.lx == 0 || sim.lx == w.W - 1 || sim.ly == 0 || sim.ly == w.H - 1);
        // HARD BAN: NEVER step into the 1-exit outer-wall gong alcove!
        if (in_alcove && !cur_in_alcove) continue;

        DangerMap dm = build_danger_map(w, mem, sim, w.lead.armor,
                                        w.lead.invulnerable_beats > 0, false);

        double score = 0.0;
        if (cur_in_alcove && !in_alcove) score += 18000.0; // Escape alcove immediately!
        double dmg_now = dm.now_dmg[sim.ly][sim.lx];
        double next_w = dm.next_warn[sim.ly][sim.lx];
        bool frozen_now = dm.freeze_now[sim.ly][sim.lx];
        bool grab_now = dm.grab_now[sim.ly][sim.lx];
        int eff_hp = w.lead.hp + sim.heal_amt;

        // 1. 1-ply Survival
        bool winning_hit = (sim.hit_warden && bw && w.warden_idx >= 0 && sim.killed[w.warden_idx]);
        if (!winning_hit) {
            if (dmg_now >= eff_hp) {
                score -= 90000.0 + dmg_now * 1000.0;
            } else if (dmg_now > 0.0) {
                double hp_mult = (eff_hp <= 3) ? 2200.0 : (eff_hp <= 5 ? 1400.0 : (w.level == "relay" ? 1050.0 : 850.0));
                score -= dmg_now * hp_mult;
            }
            if (dm.ringer_charge_line[sim.ly][sim.lx]) score -= 18000.0;
            if (frozen_now) score -= 4500.0;
            if (grab_now) score -= 2500.0;
        }
        score -= next_w * 32.0;
        if (dm.mage_pull_risk[sim.ly][sim.lx] && !w.lead.heavyplate) score -= 28.0;

        // 2. 2-ply Escape / Survival Lookahead (Prevents walking into traps!)
        NextTurnSafety nts = check_next_turn_ringer(w, mem, sim, dm);
        int rem_hp_after = eff_hp - (int)std::ceil(dmg_now);
        if (!winning_hit) {
            if (nts.min_dmg >= std::max(1, rem_hp_after)) {
                score -= 28000.0 + nts.min_dmg * 500.0;
            } else if (nts.min_dmg > 0.4) {
                score -= nts.min_dmg * 460.0;
            }
            if (nts.safe_moves == 0) score -= 600.0;
            else if (nts.safe_moves == 1) score -= 50.0;
            else score += std::min(3, nts.safe_moves) * 10.0;
        }

        // CRITICAL: Never step onto Bell Warden's orthogonal charge line unless >=1 clean perpendicular dodge tile exists!
        if (!winning_hit && w.phase >= 2 && bw && bw->telegraph.empty() &&
            ((sim.lx == bw->x && sim.ly != bw->y) || (sim.ly == bw->y && sim.lx != bw->x))) {
            int cdx = (sim.lx > bw->x) ? 1 : (sim.lx < bw->x ? -1 : 0);
            int cdy = (sim.ly > bw->y) ? 1 : (sim.ly < bw->y ? -1 : 0);
            bool clear_los = true;
            int cx = bw->x + cdx, cy = bw->y + cdy;
            while (cx != sim.lx || cy != sim.ly) {
                if (!w.in_bounds(cx, cy) || w.blocks_projectile(cx, cy)) { clear_los = false; break; }
                cx += cdx; cy += cdy;
            }
            if (clear_los) {
                int perp_clean = 0;
                int pdirs[2][2] = {{cdy, cdx}, {-cdy, -cdx}};
                for (auto& pd : pdirs) {
                    int px = sim.lx + pd[0], py = sim.ly + pd[1];
                    bool p_alc = (px == 0 || px == w.W - 1 || py == 0 || py == w.H - 1);
                    if (w.walkable_tile(px, py) && !p_alc) {
                        int ei = w.enemy_at(px, py, true);
                        if (ei < 0 || sim.killed[ei]) perp_clean++;
                    }
                }
                if (perp_clean == 0) {
                    score -= 25000.0;
                }
            }
        }

        // Local crowd repulsion & anti-corner trapping!
        double local_crowd = crowd_pen[sim.ly][sim.lx];
        if (mode != GOAL_KILL_STUNNED_WARDEN) {
            score -= local_crowd * 3.5;
        }
        // Hard penalty on outer wall ring (y==1, y==H-2, x==1, x==W-2) in Phase 2 when warden is NOT stunned!
        // Prevents getting pinned against wall with only 1 perpendicular exit against RINGER_CHARGE!
        bool wx = (sim.lx <= 1 || sim.lx >= w.W - 2);
        bool wy = (sim.ly <= 1 || sim.ly >= w.H - 2);
        bool coffin_trap = ((sim.lx <= 2 || sim.lx >= w.W - 3) && (sim.ly <= 2 || sim.ly >= w.H - 3) && (wx || wy));
        if (coffin_trap) score -= 450.0;
        else if (!bw_stunned && w.phase >= 2 && (wx || wy)) {
            score -= (wx && wy) ? 380.0 : 185.0;
        } else if (mode != GOAL_DODGE_GONG_CHARGE && mode != GOAL_LURE_GONG) {
            if (wx || wy) score -= 24.0;
        }

        // Trigger gong charge ONLY when safe (never eat skeleton hits just to trigger!)
        if (mode == GOAL_LURE_GONG && w.gong.valid() && bw && bw->telegraph.empty() && !in_alcove) {
            int gx = w.gong.x, gy = w.gong.y;
            int in_dx = (gx == 0) ? 1 : (gx == w.W - 1 ? -1 : 0);
            int in_dy = (gy == 0) ? 1 : (gy == w.H - 1 ? -1 : 0);
            bool horiz = (in_dx != 0);
            bool bw_on_axis = horiz ? (bw->y == gy) : (bw->x == gx);
            bool lead_on_axis = horiz ? (sim.ly == gy) : (sim.lx == gx);
            if (bw_on_axis && lead_on_axis) {
                int bw_d = horiz ? std::abs(bw->x - gx) : std::abs(bw->y - gy);
                int l_d = horiz ? std::abs(sim.lx - gx) : std::abs(sim.ly - gy);
                if (l_d >= 1 && l_d < bw_d) {
                    bool static_clear = true;
                    int blockers = 0;
                    for (int k = 1; k < bw_d; ++k) {
                        int cx = gx + in_dx * k, cy = gy + in_dy * k;
                        if (cx == sim.lx && cy == sim.ly) continue;
                        if (w.map[cy][cx] != '.') { static_clear = false; break; }
                        int ei = w.enemy_at(cx, cy, true);
                        if (ei >= 0 && !sim.killed[ei]) blockers++;
                    }
                    if (static_clear && nts.safe_moves >= 1) {
                        double trig_b = (blockers == 0 ? 1100.0 : 500.0) - l_d * 20.0;
                        if (dmg_now > 0.2) trig_b *= 0.25;
                        score += trig_b;
                    }
                }
            }
        }

        // 3. Boss & Objective Rewards
        if (sim.hit_warden) {
            if (winning_hit) {
                score += 150000.0;
            } else if (dmg_now < 0.2) {
                score += 4200.0;
            } else if (dmg_now <= 1.4 && rem_hp_after >= 3) {
                score += 2200.0; // Worth 1 HP to deal 2 boss HP (half the boss!)
            } else {
                score += 900.0;
            }
        }
        if (sim.l_rang_bell) {
            score += (dmg_now < 0.2) ? 380.0 : 120.0;
            if (sim.rang_bell_idx + 1 == w.target_bell) score += 80.0;
        }
        if (sim.picked_weapon) {
            score += 900.0;
        }

        if (gong_charge_aligned) {
            if (dm.ringer_charge_line[sim.ly][sim.lx]) score -= 12000.0;
            else score += 600.0;
        }

        // 4. Combat Rewards
        int mb_kills = 0, reg_kills = 0;
        for (int i = 0; i < (int)w.enemies.size(); ++i) {
            if (sim.dmg_dealt[i] <= 0 && !sim.neutralized[i]) continue;
            const Enemy& e = w.enemies[i];
            if (e.kind == "BELL_WARDEN") continue;
            bool mb = is_miniboss(e.kind);
            if (sim.killed[i]) {
                if (mb) {
                    mb_kills++;
                    score += (mode == GOAL_WAKE_GATE_KILL) ? 700.0 : 180.0;
                } else {
                    reg_kills++;
                    score += is_mage_kind(e.kind) ? 140.0 : 90.0;
                }
            } else if (sim.dmg_dealt[i] > 0) {
                if (mb) score += sim.dmg_dealt[i] * ((mode == GOAL_WAKE_GATE_KILL) ? 140.0 : 32.0);
                else score += sim.dmg_dealt[i] * 24.0;
            } else if (sim.neutralized[i]) {
                score += 24.0;
            }
        }

        // 5. Consumables & Throw Economics
        if (sim.threw_weapon) {
            if (sim.hit_warden) {
                score -= 10.0;
            } else {
                continue; // HARD BAN: never throw away main weapon unless directly hitting stunned Bell Warden!
            }
        }
        if (sim.used_stars) {
            if (sim.hit_warden) score += 200.0;
            else if (mb_kills > 0) score += 180.0;
            else if (reg_kills > 0) score += 50.0;
            else score -= 250.0;
        }
        if (sim.used_heal) {
            int slot = (act == "USE_ITEM") ? 0 : 1;
            int full_heal = food_heal_amount(w.lead.consumables[slot]);
            int missing = w.lead.max_hp - w.lead.hp;
            if (w.lead.hp <= 3 && sim.heal_amt > 0) {
                score += 900.0 + sim.heal_amt * 45.0;
            } else if (dmg_now < 0.1 && missing >= full_heal && w.lead.hp <= w.lead.max_hp - 2) {
                score += 450.0 + sim.heal_amt * 25.0;
            } else if (dmg_now < 0.1 && w.lead.hp <= 4 && sim.heal_amt >= 2) {
                score += 360.0 + sim.heal_amt * 20.0;
            } else {
                score -= 550.0;
            }
        }
        if (sim.used_fireball) {
            int total_val = mb_kills * 3 + reg_kills;
            bool clears_gate = (mode == GOAL_WAKE_GATE_KILL && w.wake_kills + mb_kills >= w.wake_required);
            if (mode == GOAL_WAKE_GATE_KILL && (mb_kills >= 2 || clears_gate)) score += 3500.0;
            else if (mode == GOAL_WAKE_GATE_KILL && mb_kills >= 1) score += 1600.0 + reg_kills * 120.0;
            else if (mb_kills >= 1 && reg_kills >= 1) score += 750.0;
            else if (total_val >= 3) score += 450.0;
            else if (dmg_now < 0.1 && reg_kills >= 2 && wait_dm.now_dmg[w.lead.y][w.lead.x] > 0) score += 350.0;
            else score -= 450.0;
        }
        if (sim.used_fear) {
            int nearby = 0;
            for (const auto& e : w.enemies)
                if (!is_static_prop(e.kind) && e.kind != "BELL_WARDEN" &&
                    manhattan(w.lead.x, w.lead.y, e.x, e.y) <= 5) nearby++;
            int fear_cnt = (w.lead.consumables[0] == "scroll_fear" ? 1 : 0) +
                           (w.lead.consumables[1] == "scroll_fear" ? 1 : 0);
            if (mem.feared_until >= w.turn_id) {
                score -= 900.0;
            } else if (w.level == "relay" && fear_cnt < 2) {
                // In relay with only 1 scroll_fear, save it for Duet Phase 2 unless we are in real danger here!
                if (nearby >= 2 && (w.lead.hp <= 4 || wait_dm.now_dmg[w.lead.y][w.lead.x] >= 2.0)) {
                    score += 1200.0;
                } else {
                    score -= 900.0;
                }
            } else {
                // Standalone ringer OR relay with 2x scroll_fear: pop scroll_fear early in Phase 2 to clear mobs!
                if (w.phase >= 2 && nearby >= 2) {
                    score += 1600.0;
                } else if (nearby >= 3 && (wait_dm.now_dmg[w.lead.y][w.lead.x] > 0 || w.lead.hp <= 4)) {
                    score += 1000.0;
                } else {
                    score -= 700.0;
                }
            }
        }
        if (sim.placed_bomb) {
            score -= 500.0; // avoid accidental self-bomb unless explicitly tuned
        }

        // 6. Goal Progress via Safety-Weighted Dijkstra
        double new_gdist = (w.in_bounds(sim.lx, sim.ly) && wdist[sim.ly][sim.lx] < 1e8)
                           ? wdist[sim.ly][sim.lx] : 200.0;
        double pw = 24.0;
        if (mode == GOAL_KILL_STUNNED_WARDEN) pw = 140.0;
        else if (mode == GOAL_RING_BELL) pw = 28.0;
        else if (mode == GOAL_LURE_GONG) pw = 34.0;
        else if (mode == GOAL_KITE_AWAY_CROWD) pw = 22.0;
        else if (mode == GOAL_PICK_WEAPON) pw = 55.0;
        else if (mode == GOAL_DODGE_GONG_CHARGE) pw = 65.0;
        else if (mode == GOAL_WAKE_GATE_KILL) pw = 32.0;

        double delta = std::clamp(cur_gdist - new_gdist, -15.0, 15.0);
        score += delta * pw;
        score -= std::min(new_gdist, 120.0) * 0.9;

        if (act == "WAIT") {
            if (mode == GOAL_LURE_GONG && new_gdist < 1.0 && dmg_now < 0.1) score += 85.0;
            else score -= 10.0;
        }
        // Anti-oscillation
        if (sim.l_moved && sim.lx == mem.prev_lx && sim.ly == mem.prev_ly && dmg_now < 0.1 && !sim.l_attacked && !sim.hit_warden) {
            score -= 16.0;
        }

        // In GOAL_LURE_GONG, reward killing enemies blocking the gong axis!
        if (mode == GOAL_LURE_GONG && w.gong.valid()) {
            bool horiz = (w.gong.x == 0 || w.gong.x == w.W - 1);
            for (int i = 0; i < (int)w.enemies.size(); ++i) {
                if (sim.killed[i] || sim.dmg_dealt[i] > 0) {
                    bool on_axis = horiz ? (w.enemies[i].y == w.gong.y) : (w.enemies[i].x == w.gong.x);
                    if (on_axis) score += sim.killed[i] ? 180.0 : 50.0;
                }
            }
        }

        if (score > best_score) {
            best_score = score;
            best_act = act;
        }
    }

    return best_act;
}

// ============================================================
// DUET 2-PLY SAFETY LOOKAHEAD (Joint Lead + Partner)
// ============================================================
struct DuetNextSafety {
    double min_dmg_l = 0.0;
    double min_dmg_p = 0.0;
    bool lethal_possible = false;
    int safe_moves = 0;
};

DuetNextSafety check_next_turn_duet(const World& w, const BotMemory& mem, const SimResult& sim,
                                    int eff_px, int eff_py, int rem_lhp, int rem_php) {
    bool feared = (mem.feared_until >= w.turn_id + 1) || sim.used_fear;
    double dl2[H_MAX][W_MAX]{};
    double dp2[H_MAX][W_MAX]{};
    bool occ2[H_MAX][W_MAX]{};

    auto eff_l = [&](int raw) -> double { return (double)std::max(1, raw - w.lead.armor); };
    auto eff_p = [&](int raw) -> double { return (double)std::max(1, raw - w.partner.armor); };

    // Persistent fire + next-turn bombs + next-turn field warnings + next-turn telegraphs
    for (const auto& f : w.fires)
        if (w.in_bounds(f.x, f.y)) { dl2[f.y][f.x] += 1.2; dp2[f.y][f.x] += 1.2; }

    if (w.has_stage_bomb && w.stage_bomb_pos.valid() && w.stage_bomb_resolves_on == w.turn_id + 1) {
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                int x = w.stage_bomb_pos.x + dx, y = w.stage_bomb_pos.y + dy;
                if (w.in_bounds(x, y)) { dl2[y][x] += eff_l(4) + 2.0; dp2[y][x] += eff_p(4) + 2.0; }
            }
    }

    if (w.field_warning.active && w.field_warning.resolves_on == w.turn_id + 1) {
        for (const auto& c : w.field_warning.cells)
            if (w.in_bounds(c.x, c.y)) { dl2[c.y][c.x] += 1.8; dp2[c.y][c.x] += 1.8; }
    }

    for (int i = 0; i < (int)w.enemies.size(); ++i) {
        if (sim.killed[i]) continue;
        const Enemy& e = w.enemies[i];
        if (is_static_prop(e.kind)) continue;
        if (e.kind == "CONDUCTOR" && sim.hit_conductor) continue;
        int ex = sim.new_ex[i], ey = sim.new_ey[i];

        // Next-turn resolving telegraphs
        if (e.telegraph == "DISSONANCE") {
            if (e.tel_stage == "LEAD_AND_WIND" && e.tel_lead_resolves_on == w.turn_id + 1 && e.tel_lead_center.valid()) {
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        int x = e.tel_lead_center.x + dx, y = e.tel_lead_center.y + dy;
                        if (w.in_bounds(x, y)) dl2[y][x] += eff_l(4) + 2.5;
                    }
            }
            if (e.tel_partner_resolves_on == w.turn_id + 1 && e.tel_partner_center.valid()) {
                for (int y = 0; y < w.H; ++y)
                    for (int x = 0; x < w.W; ++x)
                        if (chebyshev(x, y, e.tel_partner_center.x, e.tel_partner_center.y) >= 2)
                            dp2[y][x] += eff_p(4) + 2.5;
            }
        } else if (e.telegraph == "PURPLE_BLAST" && e.tel_resolves_on == w.turn_id + 1) {
            Pos c = e.tel_from.valid() ? e.tel_from : Pos{ex, ey};
            int rad = (e.tel_radius > 0) ? e.tel_radius : 2;
            for (int dy = -rad; dy <= rad; ++dy)
                for (int dx = -rad; dx <= rad; ++dx)
                    if (w.in_bounds(c.x + dx, c.y + dy)) {
                        dl2[c.y + dy][c.x + dx] += eff_l(3) + 2.0;
                        dp2[c.y + dy][c.x + dx] += eff_p(3) + 2.0;
                    }
        } else if (e.telegraph == "CROSS_FIRE_LOCKED" && e.tel_resolves_on == w.turn_id + 1 && e.tel_target.valid()) {
            const int offs[5][2] = {{0,0},{1,0},{-1,0},{0,1},{0,-1}};
            for (auto& o : offs) {
                int x = e.tel_target.x + o[0], y = e.tel_target.y + o[1];
                if (w.in_bounds(x, y)) { dl2[y][x] += 1.8; dp2[y][x] += 1.8; }
            }
        } else if ((e.telegraph == "DRAGON_BREATH" || e.telegraph == "ICE_BREATH" || e.telegraph == "OGRE_SMASH") &&
                   e.tel_resolves_on == w.turn_id + 1) {
            for (const auto& c : e.tel_cells)
                if (w.in_bounds(c.x, c.y)) { dl2[c.y][c.x] += eff_l(5) + 2.0; dp2[c.y][c.x] += eff_p(5) + 2.0; }
        }

        if (e.kind == "CONDUCTOR" || e.invulnerable || e.stunned || e.frozen || feared) {
            occ2[ey][ex] = true;
            continue;
        }

        // Advance enemy toward nearest player if it acts this turn
        int nex = ex, ney = ey;
        bool acted_this = false;
        int tx = sim.lx, ty = sim.ly;
        if (manhattan(ex, ey, eff_px, eff_py) < manhattan(ex, ey, sim.lx, sim.ly)) {
            tx = eff_px; ty = eff_py;
        }
        if (e.charging) {
            int cx = ex + e.charge_dx, cy = ey + e.charge_dy;
            if (w.walkable_tile(cx, cy)) { nex = cx; ney = cy; }
            int nx2 = nex + e.charge_dx, ny2 = ney + e.charge_dy;
            if (w.in_bounds(nx2, ny2)) { dl2[ny2][nx2] += eff_l(5); dp2[ny2][nx2] += eff_p(5); }
            occ2[ney][nex] = true;
            continue;
        }
        if (!sim.neutralized[i] && e.act_prob >= 1 && e.telegraph.empty() && !e.headless) {
            acted_this = true;
            if (is_8dir_enemy(e.kind)) {
                int sx = (tx > ex) ? 1 : (tx < ex ? -1 : 0);
                int sy = (ty > ey) ? 1 : (ty < ey ? -1 : 0);
                if (w.walkable_tile(ex + sx, ey + sy) &&
                    !(ex + sx == sim.lx && ey + sy == sim.ly) &&
                    !(ex + sx == eff_px && ey + sy == eff_py)) {
                    nex = ex + sx; ney = ey + sy;
                }
            } else if (!is_bat_kind(e.kind)) {
                int dx = tx - ex, dy = ty - ey;
                int sx = 0, sy = 0;
                if (std::abs(dx) >= std::abs(dy)) sx = (dx > 0) ? 1 : (dx < 0 ? -1 : 0);
                else sy = (dy > 0) ? 1 : (dy < 0 ? -1 : 0);
                if (w.walkable_tile(ex + sx, ey + sy) &&
                    !(ex + sx == sim.lx && ey + sy == sim.ly) &&
                    !(ex + sx == eff_px && ey + sy == eff_py)) {
                    nex = ex + sx; ney = ey + sy;
                }
            }
        }
        occ2[ney][nex] = true;

        int per = enemy_base_period(e.kind);
        bool acts_next = (per == 1) || is_minotaur_kind(e.kind) || (per == 2 && !acted_this);
        if (acts_next) {
            int raw = enemy_raw_damage(e.kind);
            if (is_monkey_kind(e.kind)) raw = 5;
            if (is_8dir_enemy(e.kind)) {
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if ((dx || dy) && w.in_bounds(nex + dx, ney + dy)) {
                            dl2[ney + dy][nex + dx] += eff_l(raw);
                            dp2[ney + dy][nex + dx] += eff_p(raw);
                        }
            } else {
                for (const auto& d : DIRS) {
                    int x = nex + d.dx, y = ney + d.dy;
                    if (w.in_bounds(x, y)) {
                        dl2[y][x] += eff_l(raw);
                        dp2[y][x] += eff_p(raw);
                    }
                }
            }
        }
    }

    // Predict whether partner is inverted NEXT turn!
    bool next_inv = (w.partner.inverted_beats > 1);
    if (w.field_warning.active && w.field_warning.kind == "REVERSE" && w.field_warning.resolves_on == w.turn_id) {
        next_inv = true;
    }
    if (w.conductor_idx >= 0) {
        const Enemy& c = w.enemies[w.conductor_idx];
        if (c.telegraph == "REVERSE" && c.tel_resolves_on == w.turn_id) next_inv = true;
    }

    DuetNextSafety out;
    out.min_dmg_l = 1e9;
    out.min_dmg_p = 1e9;
    out.lethal_possible = true;
    out.safe_moves = 0;

    const int opts[5][2] = {{0,0},{0,-1},{1,0},{0,1},{-1,0}};
    double best_combined = 1e9;
    for (int k = 0; k < 5; ++k) {
        int ldx = opts[k][0], ldy = opts[k][1];
        int pdx = next_inv ? -ldx : ldx;
        int pdy = next_inv ? -ldy : ldy;
        int nlx = sim.lx + ldx, nly = sim.ly + ldy;
        int npx = eff_px + pdx, npy = eff_py + pdy;
        bool lok = (k == 0) || (w.walkable_tile(nlx, nly) && !occ2[nly][nlx]);
        bool pok = (k == 0) || (w.walkable_tile(npx, npy) && !occ2[npy][npx]);
        if (!lok) { nlx = sim.lx; nly = sim.ly; }
        if (!pok) { npx = eff_px; npy = eff_py; }
        if (nlx == npx && nly == npy) { nlx = sim.lx; nly = sim.ly; npx = eff_px; npy = eff_py; }

        double d_l = dl2[nly][nlx];
        double d_p = dp2[npy][npx];
        bool non_lethal = (d_l < std::max(1, rem_lhp)) && (d_p < std::max(1, rem_php));
        if (non_lethal) out.lethal_possible = false;
        if (d_l < 0.5 && d_p < 0.5) out.safe_moves++;
        if (d_l + d_p < best_combined) {
            best_combined = d_l + d_p;
            out.min_dmg_l = d_l;
            out.min_dmg_p = d_p;
        }
    }
    return out;
}

// ============================================================
// DUET STRATEGY & DECISION (V3)
// ============================================================
std::string decide_duet(const World& w, const BotMemory& mem) {
    if (!w.entrance_done && w.entrance_tiles.size() == 2) {
        JointPlan jp = solve_duet_joint_astar(w, mem, w.entrance_tiles[0], w.entrance_tiles[1], false, 4000);
        if (jp.found && jp.first_dir >= 0) return DIRS[jp.first_dir].name;
    }
    if (w.entrance_done && (w.lead.y >= 10 || w.partner.y >= 10)) {
        if (w.walkable_tile(w.lead.x, w.lead.y - 1) || w.walkable_tile(w.partner.x, w.partner.y - 1))
            return "UP";
    }

    std::vector<std::string> candidates = {"UP", "RIGHT", "DOWN", "LEFT", "WAIT"};
    if (!w.lead.consumables[0].empty()) candidates.push_back("USE_ITEM");
    if (!w.lead.consumables[1].empty()) candidates.push_back("USE_ITEM_2");
    if (w.lead.bombs > 0) candidates.push_back("USE_BOMB");

    const Enemy* cond = (w.conductor_idx >= 0) ? &w.enemies[w.conductor_idx] : nullptr;
    bool has_lute = (w.lead.weapon == "golden_lute" || w.lute_holder == "lead");
    bool need_lute = (!has_lute && w.lute_on_ground && !w.lute_on_stage);
    bool have_buttons = !w.button_pairs.empty();

    JointPlan btn_plan;
    int btn_dir = -1;
    Pos bt1, bt2;
    if (have_buttons) {
        int best_bi = 0;
        int best_bh = INF;
        for (int bi = 0; bi < (int)w.button_pairs.size(); ++bi) {
            Pos p1 = w.button_pairs[bi].first;
            Pos p2 = w.button_pairs[bi].second;
            int h1 = mem.tile_dist(w, w.lead.x, w.lead.y, p1.x, p1.y) + mem.tile_dist(w, w.partner.x, w.partner.y, p2.x, p2.y);
            int h2 = mem.tile_dist(w, w.lead.x, w.lead.y, p2.x, p2.y) + mem.tile_dist(w, w.partner.x, w.partner.y, p1.x, p1.y);
            int bh = std::min(h1, h2);
            if (bh < best_bh) { best_bh = bh; best_bi = bi; }
        }
        bt1 = w.button_pairs[best_bi].first;
        bt2 = w.button_pairs[best_bi].second;
        btn_plan = solve_duet_joint_astar(w, mem, bt1, bt2, true, 3500);
        if (!btn_plan.found) {
            JointPlan fallback = solve_duet_joint_astar(w, mem, bt1, bt2, false, 3500);
            if (fallback.found || btn_plan.first_dir < 0) btn_plan = fallback;
        }
        btn_dir = btn_plan.first_dir;
    }

    double crowd_pen[H_MAX][W_MAX];
    build_crowd_penalty(w, crowd_pen);

    std::vector<Pos> lead_targets;
    if (need_lute) {
        lead_targets.push_back(w.lute_pos);
    } else if (has_lute && cond) {
        for (const auto& d : DIRS) {
            int x = cond->x + d.dx, y = cond->y + d.dy;
            if (w.walkable_tile(x, y)) lead_targets.push_back({x, y});
        }
    }
    double lead_wdist[H_MAX][W_MAX];
    compute_weighted_goal_dist(w, lead_targets, crowd_pen, lead_wdist);
    double cur_lgdist = (w.in_bounds(w.lead.x, w.lead.y) && lead_wdist[w.lead.y][w.lead.x] < 1e8)
                        ? lead_wdist[w.lead.y][w.lead.x] : 200.0;

    bool need_weapon_pickup = (w.lead.weapon == "fists" && !w.ground_items.empty());

    auto pair_h = [&](int lx, int ly, int px, int py) -> int {
        if (!have_buttons) return 0;
        int d1a = mem.tile_dist(w, lx, ly, bt1.x, bt1.y);
        int d1b = mem.tile_dist(w, px, py, bt2.x, bt2.y);
        int h1 = (d1a >= INF || d1b >= INF) ? 100 : (d1a + d1b);
        int d2a = mem.tile_dist(w, lx, ly, bt2.x, bt2.y);
        int d2b = mem.tile_dist(w, px, py, bt1.x, bt1.y);
        int h2 = (d2a >= INF || d2b >= INF) ? 100 : (d2a + d2b);
        return std::min(h1, h2);
    };
    int cur_ph = pair_h(w.lead.x, w.lead.y, w.partner.x, w.partner.y);

    int wind_dx = 0, wind_dy = 0;
    bool wind_now = false;
    if (cond && cond->telegraph == "DISSONANCE" && cond->tel_stage == "LEAD_AND_WIND" &&
        cond->tel_lead_resolves_on == w.turn_id && !w.partner.heavyplate) {
        wind_now = true;
        wind_dx = cond->tel_wind_dx;
        wind_dy = cond->tel_wind_dy;
    }

    std::string best_act = "WAIT";
    double best_score = -1e18;

    for (const auto& act : candidates) {
        SimResult sim = simulate_action(w, act);
        if (!sim.valid) continue;

        DangerMap dm_l = build_danger_map(w, mem, sim, w.lead.armor,
                                          w.lead.invulnerable_beats > 0, false);
        DangerMap dm_p = build_danger_map(w, mem, sim, w.partner.armor,
                                          w.partner.invulnerable_beats > 0, true);

        int eff_px = sim.px, eff_py = sim.py;
        if (wind_now) {
            // DISSONANCE_WIND pushes partner up to 2 tiles along wind_dir!
            for (int step = 0; step < 2; ++step) {
                int wx = eff_px + wind_dx, wy = eff_py + wind_dy;
                if (w.walkable_tile(wx, wy) && !(wx == sim.lx && wy == sim.ly)) {
                    int ei = w.enemy_at(wx, wy, true);
                    if (ei < 0 || sim.killed[ei]) {
                        eff_px = wx; eff_py = wy;
                        continue;
                    }
                }
                break;
            }
        }

        double score = 0.0;
        double dmg_l = dm_l.now_dmg[sim.ly][sim.lx];
        double dmg_p = std::max(dm_p.now_dmg[sim.py][sim.px], dm_p.now_dmg[eff_py][eff_px]);
        double warn_l = dm_l.next_warn[sim.ly][sim.lx];
        double warn_p = std::max(dm_p.next_warn[sim.py][sim.px], dm_p.next_warn[eff_py][eff_px]);

        int eff_lhp = w.lead.hp + sim.heal_amt;
        int eff_php = w.partner.hp;

        // 1. 1-ply Survival (Sweet spot: strictly above normal progress, yet allows safe 1-HP boss trades when healthy!)
        bool winning_hit = (sim.hit_conductor && cond && cond->hp <= 1);
        if (!winning_hit) {
            if (dmg_l >= eff_lhp) {
                score -= 90000.0 + dmg_l * 1000.0;
            } else if (dmg_l > 0.0) {
                double mult = (eff_lhp <= 3) ? 2500.0 : (eff_lhp <= 6 ? 1700.0 : 1200.0);
                score -= dmg_l * mult;
            }

            if (dmg_p >= eff_php) {
                score -= 90000.0 + dmg_p * 1000.0;
            } else if (dmg_p > 0.0) {
                double mult = (eff_php <= 3) ? 2700.0 : (eff_php <= 6 ? 1850.0 : 1300.0);
                score -= dmg_p * mult;
            }

            if (dm_l.freeze_now[sim.ly][sim.lx]) score -= 3500.0;
            if (dm_p.freeze_now[eff_py][eff_px]) score -= 3500.0;
            if (dm_l.grab_now[sim.ly][sim.lx]) score -= 2800.0;
            if (dm_p.grab_now[eff_py][eff_px]) score -= 2800.0;
        }

        score -= warn_l * 26.0 + warn_p * 30.0;
        if (dm_l.mage_pull_risk[sim.ly][sim.lx] && !w.lead.heavyplate) score -= 22.0;
        if (dm_p.mage_pull_risk[sim.py][sim.px] && !w.partner.heavyplate) score -= 26.0;

        // 2. 2-ply Joint Escape Lookahead!
        int rem_lhp = eff_lhp - (int)std::ceil(dmg_l);
        int rem_php = eff_php - (int)std::ceil(dmg_p);
        if (!winning_hit) {
            DuetNextSafety dns = check_next_turn_duet(w, mem, sim, eff_px, eff_py, rem_lhp, rem_php);
            if (dns.lethal_possible) {
                score -= 30000.0;
            } else {
                score -= dns.min_dmg_l * 440.0 + dns.min_dmg_p * 480.0;
            }
            if (dns.safe_moves == 0) score -= 480.0;
            else if (dns.safe_moves == 1) score -= 45.0;
            else score += std::min(3, dns.safe_moves) * 8.0;
        }

        // 3. Phase Objectives (Preserve V14 strict safety, gentle anti-stall urgency)
        int beats_left = std::max(1, w.max_beats - w.turn_id);
        bool clock_crunch = (beats_left <= 75);
        int btn_stale = have_buttons ? std::max(0, w.turn_id - mem.last_btn_turn) : 0;
        double btn_urg = 1.0 + std::min(0.65, btn_stale * 0.015);
        int lute_stale = (need_lute && mem.p2_start_turn > 0) ? std::max(0, w.turn_id - mem.p2_start_turn) : 0;
        double lute_urg = 1.0 + std::min(1.0, lute_stale * 0.03);

        if (sim.hit_conductor) {
            if (winning_hit) score += 150000.0;
            else if (dmg_l + dmg_p < 0.2) score += 2600.0;
            else if (cond && cond->hp <= 2 && dmg_l + dmg_p <= 1.25 && rem_lhp >= 2 && rem_php >= 2) score += 1850.0;
            else if (dmg_l + dmg_p <= 1.25 && rem_lhp >= (clock_crunch ? 3 : 5) && rem_php >= (clock_crunch ? 3 : 5)) score += 1450.0;
            else score += 400.0;
        }
        if (sim.picked_lute) {
            if (dmg_l + dmg_p < 0.2) score += 2000.0;
            else if (dmg_l + dmg_p <= 1.25 && rem_lhp >= 5 && rem_php >= 5) score += 1350.0;
            else score += 300.0;
        }
        if (have_buttons) {
            bool stepped_both = ((sim.lx == bt1.x && sim.ly == bt1.y && sim.px == bt2.x && sim.py == bt2.y) ||
                                 (sim.lx == bt2.x && sim.ly == bt2.y && sim.px == bt1.x && sim.py == bt1.y));
            if (stepped_both) {
                if (dmg_l + dmg_p < 0.2) score += 1300.0;
                else score += 350.0;
            }
            int dir_idx = parse_dir_name(act);
            if (dir_idx >= 0 && dir_idx == btn_dir) {
                score += (btn_plan.found ? 210.0 : 95.0) * btn_urg;
            }
            int new_ph = pair_h(sim.lx, sim.ly, sim.px, sim.py);
            score += (cur_ph - new_ph) * (26.0 * btn_urg);
        } else if (need_lute) {
            int cur_td = mem.tile_dist(w, w.lead.x, w.lead.y, w.lute_pos.x, w.lute_pos.y);
            int new_td = mem.tile_dist(w, sim.lx, sim.ly, w.lute_pos.x, w.lute_pos.y);
            if (cur_td < INF && new_td < INF) {
                score += (cur_td - new_td) * (130.0 * lute_urg) - new_td * (4.0 * lute_urg);
            }
            double new_lg = (w.in_bounds(sim.lx, sim.ly) && lead_wdist[sim.ly][sim.lx] < 1e8)
                            ? lead_wdist[sim.ly][sim.lx] : 200.0;
            double delta = std::clamp(cur_lgdist - new_lg, -15.0, 15.0);
            score += delta * (24.0 * lute_urg);
        } else if (has_lute && cond) {
            int stale = std::max(0, w.turn_id - mem.last_cond_hit_turn);
            double urg = 1.0 + std::min(1.8, stale * 0.04) + (clock_crunch ? 0.6 : 0.0);
            int cur_cd = INF, new_cd = INF;
            for (const auto& d : DIRS) {
                int tx = cond->x + d.dx, ty = cond->y + d.dy;
                if (w.walkable_tile(tx, ty)) {
                    cur_cd = std::min(cur_cd, mem.tile_dist(w, w.lead.x, w.lead.y, tx, ty));
                    new_cd = std::min(new_cd, mem.tile_dist(w, sim.lx, sim.ly, tx, ty));
                }
            }
            if (cur_cd < INF && new_cd < INF) {
                score += (cur_cd - new_cd) * (115.0 * urg) - new_cd * (4.5 * urg);
            }
            double new_lg = (w.in_bounds(sim.lx, sim.ly) && lead_wdist[sim.ly][sim.lx] < 1e8)
                            ? lead_wdist[sim.ly][sim.lx] : 200.0;
            double delta = std::clamp(cur_lgdist - new_lg, -15.0, 15.0);
            score += delta * 26.0;
            if (manhattan(sim.lx, sim.ly, cond->x, cond->y) == 1) score += 135.0 * urg;
            if (!sim.l_moved && act != "WAIT" && !sim.used_heal && !sim.used_fear && !sim.used_fireball && !sim.used_stars) {
                score -= 30.0; // golden_lute bump into enemy/wall does NOTHING!
            }
            bool lw_x = (sim.lx <= 1 || sim.lx >= w.W - 2);
            bool lw_y = (sim.ly <= 1 || sim.ly >= 9);
            if (lw_x && lw_y) score -= 75.0;
            else if (lw_x || lw_y) score -= 22.0;
            int l_free = 0;
            for (const auto& d : DIRS) {
                int nx = sim.lx + d.dx, ny = sim.ly + d.dy;
                if (w.walkable_tile(nx, ny) && !(nx == eff_px && ny == eff_py)) {
                    int ei = w.enemy_at(nx, ny, true);
                    if (ei < 0 || sim.killed[ei]) l_free++;
                }
            }
            if (l_free == 0) score -= 320.0;
            else if (l_free == 1) score -= 50.0;

            // Keep partner out of dead-end fire corners in Phase 2 too!
            bool pw_x = (eff_px <= 1 || eff_px >= w.W - 2);
            bool pw_y = (eff_py <= 1 || eff_py >= 9);
            if (pw_x && pw_y) score -= 75.0;
            else if (pw_x || pw_y) score -= 18.0;
            int p_free = 0;
            for (const auto& d : DIRS) {
                int nx = eff_px + d.dx, ny = eff_py + d.dy;
                if (w.walkable_tile(nx, ny) && !(nx == sim.lx && ny == sim.ly) && !w.fire_grid[ny][nx]) {
                    int ei = w.enemy_at(nx, ny, true);
                    if (ei < 0 || sim.killed[ei]) p_free++;
                }
            }
            if (p_free == 0) score -= 240.0;
            else if (p_free == 1) score -= 35.0;
        }

        // Anti-oscillation in duet
        if ((sim.l_moved || sim.p_moved) && sim.lx == mem.prev_lx && sim.ly == mem.prev_ly &&
            sim.px == mem.prev_px && sim.py == mem.prev_py && !sim.hit_conductor && !sim.l_attacked && !sim.p_attacked) {
            score -= 28.0;
        }

        // 4. Combat Rewards (don't distract from buttons in Phase 1!)
        int kills = 0;
        double combat_scale = have_buttons ? 0.55 : 0.9;
        for (int i = 0; i < (int)w.enemies.size(); ++i) {
            if (sim.dmg_dealt[i] <= 0 && !sim.neutralized[i]) continue;
            const Enemy& e = w.enemies[i];
            if (e.kind == "CONDUCTOR") continue;
            double threat = 1.0;
            if (is_monkey_kind(e.kind)) threat = 2.6;
            else if (is_knight_kind(e.kind)) threat = 2.0;
            else if (is_mage_kind(e.kind)) threat = 1.8;
            else if (e.kind == "RED_DRAGON" || e.kind == "BLUE_DRAGON") threat = 2.2;
            else if (e.kind == "RIFT_SPECTER") threat = 2.0;
            else if (e.kind == "HELLHOUND") threat = 1.5;

            if (sim.killed[i]) {
                kills++;
                score += 75.0 * threat * combat_scale;
            } else if (sim.dmg_dealt[i] > 0) {
                score += 20.0 * sim.dmg_dealt[i] * threat * combat_scale;
            } else if (sim.neutralized[i]) {
                score += 22.0 * threat * combat_scale;
            }
        }

        // 5. Consumables
        if (sim.used_heal) {
            int slot = (act == "USE_ITEM") ? 0 : 1;
            int full_heal = food_heal_amount(w.lead.consumables[slot]);
            int missing = w.lead.max_hp - w.lead.hp;
            if (w.lead.hp <= 3 && sim.heal_amt > 0) {
                score += 900.0 + sim.heal_amt * 45.0;
            } else if (dmg_l < 0.1 && dmg_p < 0.1 && missing >= full_heal && w.lead.hp <= w.lead.max_hp - 2) {
                score += 450.0 + sim.heal_amt * 25.0;
            } else if (dmg_l < 0.1 && dmg_p < 0.1 && w.lead.hp <= 4 && sim.heal_amt >= 2) {
                score += 360.0 + sim.heal_amt * 20.0;
            } else {
                score -= 550.0;
            }
        }
        if (sim.used_stars) {
            if (kills > 0) score += 90.0;
            else score -= 220.0;
        }
        if (sim.used_fireball) {
            if (kills >= 3) score += 350.0;
            else if (kills >= 2 && w.phase == 2) score += 260.0;
            else score -= 400.0;
        }
        if (sim.used_fear) {
            int threats_near = 0;
            int threats_wide = 0;
            for (const auto& e : w.enemies) {
                if (e.kind == "CONDUCTOR" || is_static_prop(e.kind) || e.invulnerable) continue;
                int dm = std::min(manhattan(w.lead.x, w.lead.y, e.x, e.y),
                                  manhattan(w.partner.x, w.partner.y, e.x, e.y));
                if (dm <= 4) threats_near++;
                if (dm <= 7) threats_wide++;
            }
            // SAVE scroll_fear for Phase 2 Finale! Pop immediately once Phase 2 guards appear!
            if (mem.feared_until >= w.turn_id) {
                score -= 900.0;
            } else if (w.phase == 2 && threats_wide >= 2) {
                score += 1900.0;
            } else if (w.phase == 1 && threats_near >= 3 && (w.lead.hp <= 3 || w.partner.hp <= 3)) {
                score += 900.0;
            } else {
                score -= 800.0;
            }
        }
        if (sim.placed_bomb) score -= 350.0;

        if (act == "WAIT") score -= 8.0;
        if (need_weapon_pickup && sim.picked_weapon) score += 300.0;

        if (score > best_score) {
            best_score = score;
            best_act = act;
        }
    }

    return best_act;
}

std::string decide(const json& turn, BotMemory& mem) {
    World w = parse_world(turn, mem);
    if (w.conductor_idx >= 0) {
        int chp = w.enemies[w.conductor_idx].hp;
        if (chp < mem.last_cond_hp || mem.last_cond_hit_turn == 0) {
            mem.last_cond_hp = chp;
            mem.last_cond_hit_turn = w.turn_id;
        }
    }
    if (w.completed_buttons > mem.last_completed_buttons || mem.last_btn_turn == 0) {
        mem.last_completed_buttons = w.completed_buttons;
        mem.last_btn_turn = w.turn_id;
    }
    if (w.stage == "duet" && w.phase >= 2 && mem.p2_start_turn == 0) {
        mem.p2_start_turn = w.turn_id;
    }
    std::string act = (w.stage == "duet") ? decide_duet(w, mem) : decide_ringer(w, mem);
    mem.prev_lx = w.lead.x;
    mem.prev_ly = w.lead.y;
    if (w.has_partner) {
        mem.prev_px = w.partner.x;
        mem.prev_py = w.partner.y;
    }
    return act;
}

} // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    BotMemory mem;
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        try {
            const auto turn = json::parse(line);
            const std::string action = decide(turn, mem);
            const json reply{{"turn_id", turn.at("turn_id")}, {"action", action}};
            std::cout << reply.dump() << '\n' << std::flush;
        } catch (const std::exception& error) {
            std::cerr << "BOT ERROR: " << error.what() << '\n';
            return 1;
        }
    }
    return 0;
}
