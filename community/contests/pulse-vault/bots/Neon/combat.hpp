#pragma once
#include "state.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace pv {

struct ActionOutcome {
    std::string action;
    bool valid = true;
    Pos new_pos{0, 0};
    Pos enemy_phase_pos{0, 0}; // Position DURING resolve_enemies (BEFORE bounce pad moves player!)
    bool moved = false;
    bool bounced = false;
    bool will_exit_stairs = false;
    bool will_trigger_armed_spike = false;
    bool will_trigger_armed_trapdoor = false;
    bool escapes_water = false;
    bool enters_water = false;
    bool struggles_grab = false;
    bool places_bomb = false;
    bool uses_food = false;
    bool throws_weapon = false;
    bool throw_into_unknown = false;
    Pos throw_landing{0, 0};

    bool opens_door = false;
    bool digs_wall = false;
    bool digs_gold_wall = false;
    bool opens_chest = false;
    bool opens_mimic_chest = false;
    bool pushes_crate = false;
    bool breaks_chain = false;

    bool steps_on_trapdoor = false;
    bool steps_on_spike = false;
    bool steps_on_bomb_trap = false;
    bool steps_on_travel_rune = false;

    bool buys_item = false;
    bool unaffordable_shop = false;
    bool picks_up_coins = false;
    int coin_gain_est = 0;
    bool upgrades_gear = false;
    bool downgrades_gear = false;
    bool recovers_weapon = false;

    std::vector<int> hit_enemy_idx;
    std::vector<int> killed_enemy_idx;
    std::vector<int> knockback_enemy_idx;
    std::vector<int> beheaded_enemy_idx;
    int total_damage_dealt = 0;
    int bosses_killed = 0;
    int damage_to_bosses = 0;

    // Danger metrics
    double immediate_damage_est = 0.0; // expected HP lost this beat
    double worst_damage_est = 0.0;     // worst-case HP lost this beat
    double hazard_penalty = 0.0;       // grabs, traps, signals, cornering, unknown threat
    bool lethal_risk = false;
};

inline bool is_enemy_hittable(const EnemyObs& e) {
    if (e.falling) return false;
    if (e.type == "Shopkeeper") return false;
    if (e.translucent && !e.frozen) return false;
    return true;
}

inline int find_solid_enemy_idx(const WorldState& w, Pos p) {
    for (size_t i = 0; i < w.enemies.size(); ++i) {
        if (w.enemies[i].pos == p && !w.enemies[i].falling) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

inline bool can_player_enter_cell(const WorldState& w, Pos p, const std::vector<int>& killed_idx = {}) {
    char t = w.tile_at(p);
    if (!is_walkable_tile(t)) return false;
    if (w.chest_at(p) != nullptr) return false;
    int ei = find_solid_enemy_idx(w, p);
    if (ei >= 0) {
        if (std::find(killed_idx.begin(), killed_idx.end(), ei) == killed_idx.end()) return false;
    }
    return true;
}

// Check if standing at `pos` traps the player with zero way to leave (e.g., 4 inward-pointing bounce pads like floor-b cheese trap!)
inline bool is_trapped_by_bounce_pads(const WorldState& w, Pos pos) {
    int dig_p = w.player.dig_power();
    for (int d = 0; d < 4; ++d) {
        Pos adj{pos.x + DX[d], pos.y + DY[d]};
        char t = w.tile_at(adj);
        if (t == '?') return false; // Unknown could be an exit
        if (t == '+' || t == '=') return false; // Door can be opened
        if (!is_walkable_tile(t)) {
            if (dig_p >= tile_dig_req(t)) return false; // Diggable wall is an exit!
            continue;
        }
        if (const TrapObs* tr = w.trap_at(adj)) {
            if (tr->type == "TRAPDOOR" || tr->type == "SPIKE") continue;
            if (tr->type.rfind("BOUNCE_", 0) == 0) {
                Pos bv = parse_bounce_vec(tr->direction, tr->type);
                Pos land{adj.x + bv.x, adj.y + bv.y};
                if (land == pos) continue; // Bounces straight back into the cage!
            }
        }
        return false; // Found a valid escape direction!
    }
    return true;
}

inline bool is_ground_item_downgrade(const WorldState& w, const GroundItemObs& item) {
    const auto& p = w.player;
    if (item.kind == "WEAPON") {
        double cur = weapon_score(p.weapon, p.weapon_item);
        double nxt = item_weapon_score(item.weapon, item.best_name());
        return nxt + 0.5 < cur;
    }
    if (item.kind == "ARMOR") {
        std::string nm = item.best_name();
        if (nm == "ArmorGi") return true;
        return armor_defense(nm) < p.defense();
    }
    if (item.kind == "FOOD") {
        if (p.food.empty()) return false;
        return food_heal(item.best_name()) < p.heal_amount();
    }
    if (item.kind == "TORCH") {
        return torch_level(item.best_name()) < torch_level(p.torch);
    }
    if (item.kind == "SHOVEL") {
        return shovel_power(item.best_name()) < p.dig_power();
    }
    return false;
}

inline bool is_ground_item_upgrade(const WorldState& w, const GroundItemObs& item) {
    const auto& p = w.player;
    if (item.kind == "BOMB") return true;
    if (item.kind == "WEAPON") {
        double cur = weapon_score(p.weapon, p.weapon_item);
        double nxt = item_weapon_score(item.weapon, item.best_name());
        return nxt > cur + 0.5;
    }
    if (item.kind == "ARMOR") {
        std::string nm = item.best_name();
        if (nm == "ArmorGi") return false;
        return armor_defense(nm) > p.defense();
    }
    if (item.kind == "FOOD") {
        if (p.food.empty()) return true;
        return food_heal(item.best_name()) > p.heal_amount();
    }
    if (item.kind == "TORCH") {
        return torch_level(item.best_name()) > torch_level(p.torch);
    }
    if (item.kind == "SHOVEL") {
        return shovel_power(item.best_name()) > p.dig_power();
    }
    return false;
}

inline bool should_buy_stock(const WorldState& w, const ShopStockObs& st) {
    if (st.currency != "gold" && !st.currency.empty()) return false;
    if (st.price > w.player.coins) return false;
    const auto& p = w.player;
    const auto& drop = st.drop;
    std::string nm = drop.best_name();

    // Survival & clear-rate first, while protecting final wallet coins!
    if (drop.kind == "ARMOR") {
        if (nm == "ArmorGi") return false;
        int gain = armor_defense(nm) - p.defense();
        if (gain <= 0) return false;
        if (st.price <= 60) return true; // LeatherArmor (50g) is huge value!
        if (w.depth < 3 && p.defense() == 0 && st.price <= 155 && (p.hp <= 4 || p.coins >= 165)) return true;
        return false;
    }
    if (drop.kind == "WEAPON") {
        double cur = weapon_score(p.weapon, p.weapon_item);
        double nxt = item_weapon_score(drop.weapon, nm);
        if (p.weapon == "FISTS") return true;
        if (nxt <= cur + 2.0) return false;
        // Upgrading from base dagger (10) to cost-effective strong weapons (TitaniumDagger/Whip/Broadsword/Spear/Longsword)
        if (cur <= 12.0 && nxt >= 24.0) {
            if (st.price <= 125) return true;
            if (w.depth < 3 && st.price <= 155 && p.coins >= 180) return true;
        }
        // Upgrading to a much stronger weapon (e.g. Titanium variant)
        if (nxt - cur >= 14.0 && st.price <= 100) return true;
        return false;
    }
    if (drop.kind == "FOOD") {
        int h = food_heal(nm);
        if (h <= 0) return false;
        if (p.food.empty()) {
            if (st.price <= 30 && (p.hp <= 4 || (w.depth >= 2 && p.coins >= 55))) return true; // Cheap Food1 insurance
            if (st.price <= 65 && p.hp <= 3) return true; // Buy Food2 only when actually low HP!
        } else if (h > p.heal_amount() && p.hp <= 2 && st.price <= 65) {
            return true;
        }
        return false;
    }
    if (drop.kind == "TORCH") {
        int cur_t = torch_level(p.torch);
        int nxt_t = torch_level(nm);
        if (nxt_t <= cur_t) return false;
        if (cur_t == 0 && st.price <= 15) return true; // Torch1 at 8g is dirt cheap!
        if (cur_t == 0 && w.depth < 3 && st.price <= 40 && p.coins >= 85) return true;
        return false;
    }
    if (drop.kind == "BOMB") {
        if (p.bombs == 0 && st.price <= 55 && (w.depth >= 2 || p.coins >= 85)) return true;
        return false;
    }
    if (drop.kind == "SHOVEL") {
        if (shovel_power(nm) > p.dig_power() && st.price <= 45) return true;
        return false;
    }
    return false;
}

inline ActionOutcome simulate_action(const WorldState& w, const std::string& action) {
    ActionOutcome out;
    out.action = action;
    out.new_pos = w.player.pos;
    out.enemy_phase_pos = w.player.pos;
    const auto& p = w.player;

    bool is_move = (action == "MOVE_UP" || action == "MOVE_DOWN" || action == "MOVE_LEFT" || action == "MOVE_RIGHT");
    bool is_throw = (action == "THROW_UP" || action == "THROW_DOWN" || action == "THROW_LEFT" || action == "THROW_RIGHT");
    Dir dir = DIR_NONE;
    if (is_move) dir = parse_dir(action.substr(5));
    if (is_throw) dir = parse_dir(action.substr(6));

    // Pending trap preemption check
    if (w.armed_spike && (is_move || is_throw)) {
        out.will_trigger_armed_spike = true;
    }
    if (w.armed_trapdoor && (is_move || is_throw)) {
        out.will_trigger_armed_trapdoor = true;
    }

    if (action == "USE_STAIRS") {
        if (w.tile_at(p.pos) == '>') {
            out.will_exit_stairs = true;
            return out;
        }
        out.valid = false;
        out.breaks_chain = true;
        return out;
    }

    if (action == "WAIT") {
        if (w.floor_turns > 1 && p.multiplier > 1) out.breaks_chain = true;
        return out;
    }

    if (action == "USE_FOOD") {
        if (p.food.empty() || p.grabbed) {
            out.valid = false;
            out.breaks_chain = true;
            return out;
        }
        out.uses_food = true;
        return out;
    }

    if (action == "USE_BOMB") {
        if (p.bombs <= 0 || p.grabbed) {
            out.valid = false;
            out.breaks_chain = true;
            return out;
        }
        out.places_bomb = true;
        return out;
    }

    if (action == "PREPARE_THROW") {
        if (!weapon_is_throwable(p.weapon) || p.grabbed) {
            out.valid = false;
            out.breaks_chain = true;
        }
        return out;
    }

    // Grabbed state: any MOVE_* struggles!
    if (p.grabbed) {
        if (!is_move) {
            out.valid = false;
            out.breaks_chain = true;
            return out;
        }
        out.struggles_grab = true;
        int dmg = std::max(1, p.attack_damage());
        for (size_t i = 0; i < w.enemies.size(); ++i) {
            if (w.enemies[i].grabbing) {
                out.hit_enemy_idx.push_back(static_cast<int>(i));
                out.total_damage_dealt += dmg;
                if (w.enemies[i].est_hp <= dmg) out.killed_enemy_idx.push_back(static_cast<int>(i));
                break;
            }
        }
        return out;
    }

    // Throw action (direct THROW_* or MOVE_* when throw_prepared)
    if (is_throw || (is_move && p.throw_prepared)) {
        if (!weapon_is_throwable(p.weapon)) {
            out.valid = false;
            out.breaks_chain = true;
            return out;
        }
        out.throws_weapon = true;
        bool is_dagger = (p.weapon == "SHORT_BLADE" || p.weapon == "HEAVY_BLADE");
        int dmg = p.attack_damage();
        Pos cur = p.pos;
        Pos land = p.pos;
        if (is_dagger) {
            for (int step = 1; step <= 20; ++step) {
                Pos nxt{cur.x + DX[dir] * step, cur.y + DY[dir] * step};
                char t = w.tile_at(nxt);
                if (t == '?') {
                    out.throw_into_unknown = true;
                    break;
                }
                const ChestObs* ch = w.chest_at(nxt);
                bool blocked = (!is_walkable_tile(t)) || (ch && ch->container_kind != "crate");
                if (blocked) break;
                land = nxt;
                int ei = find_solid_enemy_idx(w, nxt);
                if (ei >= 0 && is_enemy_hittable(w.enemies[ei])) {
                    out.hit_enemy_idx.push_back(ei);
                    out.total_damage_dealt += dmg;
                    const auto& en = w.enemies[ei];
                    EnemySpec sp = get_known_enemy_spec(en.type);
                    if (sp.is_boss) out.damage_to_bosses += dmg;
                    if (en.est_hp <= dmg) {
                        out.killed_enemy_idx.push_back(ei);
                        if (sp.is_boss) out.bosses_killed++;
                    } else if ((en.type == "Skeleton2" || en.type == "Skeleton3") && en.est_hp - dmg == 1 && !en.headless) {
                        out.beheaded_enemy_idx.push_back(ei);
                    }
                }
            }
        } else {
            // Spear throw: stops at first hit or obstacle
            for (int step = 1; step <= 12; ++step) {
                Pos nxt{cur.x + DX[dir] * step, cur.y + DY[dir] * step};
                char t = w.tile_at(nxt);
                if (t == '?') {
                    out.throw_into_unknown = true;
                    break;
                }
                if (!is_walkable_tile(t)) break;
                land = nxt;
                int ei = find_solid_enemy_idx(w, nxt);
                if (ei >= 0 && is_enemy_hittable(w.enemies[ei])) {
                    out.hit_enemy_idx.push_back(ei);
                    out.total_damage_dealt += dmg;
                    const auto& en = w.enemies[ei];
                    EnemySpec sp = get_known_enemy_spec(en.type);
                    if (sp.is_boss) out.damage_to_bosses += dmg;
                    if (en.est_hp <= dmg) {
                        out.killed_enemy_idx.push_back(ei);
                        if (sp.is_boss) out.bosses_killed++;
                    } else if ((en.type == "Skeleton2" || en.type == "Skeleton3") && en.est_hp - dmg == 1 && !en.headless) {
                        out.beheaded_enemy_idx.push_back(ei);
                    }
                    break;
                }
            }
        }
        out.throw_landing = land;
        if (!is_dagger && land == p.pos) {
            out.valid = false;
            out.breaks_chain = true;
        }
        return out;
    }

    if (!is_move) {
        out.valid = false;
        out.breaks_chain = true;
        return out;
    }

    // Water escape takes 1 beat in place
    if (p.in_water) {
        out.escapes_water = true;
        return out;
    }

    // Weapon attack simulation (exact match to native_simulator.py)
    int dx = DX[dir], dy = DY[dir];
    auto offset = [&](int fwd, int left = 0) -> Pos {
        return {p.pos.x + fwd * dx + left * dy, p.pos.y + fwd * dy - left * dx};
    };
    Pos first = offset(1, 0);
    char first_tile = w.tile_at(first);

    if (p.weapon != "FISTS") {
        std::vector<Pos> cells;
        bool multi = false;
        bool is_lunge = (p.weapon == "LANCE");
        bool is_cat = (p.weapon == "CAT");
        bool is_flail = (p.weapon == "FLAIL");

        if (p.weapon == "CLEAVER") {
            cells = {first, offset(1, 1), offset(1, -1)};
            multi = true;
        } else if (p.weapon == "LONGSWORD") {
            cells = {first};
            if (is_walkable_tile(first_tile)) cells.push_back(offset(2, 0));
            multi = true;
        } else if (p.weapon == "PIKE" || p.weapon == "LANCE") {
            cells = {first};
            if (is_walkable_tile(first_tile)) cells.push_back(offset(2, 0));
        } else if (p.weapon == "CAT") {
            cells = {first, offset(1, 1), offset(1, -1), offset(0, 1), offset(0, -1)};
        } else if (p.weapon == "WHIP") {
            cells = {first, offset(1, 1), offset(1, -1), offset(1, 2), offset(1, -2)};
        } else if (p.weapon == "FLAIL") {
            cells = {offset(1, 1), offset(0, 1), offset(1, -1), offset(0, -1), first};
            multi = true;
        } else {
            cells = {first};
        }

        // Check lunge condition
        int t0 = find_solid_enemy_idx(w, first);
        int t1 = (cells.size() >= 2) ? find_solid_enemy_idx(w, cells[1]) : -1;
        bool do_lunge = is_lunge && (cells.size() == 2) &&
                        (t0 < 0 || !is_enemy_hittable(w.enemies[t0])) &&
                        (t1 >= 0 && is_enemy_hittable(w.enemies[t1])) &&
                        can_player_enter_cell(w, first);
        if (is_lunge && !do_lunge) {
            cells.resize(1);
        }

        int dmg = p.attack_damage() * (do_lunge ? 2 : 1);
        bool hit_any = false;
        Pos moved_to = p.pos;
        if (do_lunge) {
            moved_to = first;
            out.moved = true;
        }

        for (const Pos& c : cells) {
            int ei = find_solid_enemy_idx(w, c);
            if (ei < 0) continue;
            const auto& en = w.enemies[ei];
            if (!is_enemy_hittable(en)) continue;
            if (moved_to == en.pos) continue;

            hit_any = true;
            out.hit_enemy_idx.push_back(ei);
            out.total_damage_dealt += dmg;
            EnemySpec sp = get_known_enemy_spec(en.type);
            if (sp.is_boss) out.damage_to_bosses += dmg;
            if (en.est_hp <= dmg && !en.shield) {
                out.killed_enemy_idx.push_back(ei);
                if (sp.is_boss) out.bosses_killed++;
            } else {
                if (is_flail || en.type == "Monkey2") {
                    out.knockback_enemy_idx.push_back(ei);
                }
                if ((en.type == "Skeleton2" || en.type == "Skeleton3") && en.est_hp - dmg == 1 && !en.headless) {
                    out.beheaded_enemy_idx.push_back(ei);
                }
            }
            if (is_cat && en.pos != first && can_player_enter_cell(w, first)) {
                moved_to = first;
                out.moved = true;
            }
            if (!multi) break;
        }

        if (hit_any || do_lunge) {
            out.new_pos = moved_to;
            // If moved_to changed (lunge or cat sidestep), check tile effects on moved_to
            if (out.moved) {
                goto check_entered_tile;
            }
            return out;
        }
    }

    // No weapon attack hit -> check chest/crate, door, walkable move, dig
    if (const ChestObs* ch = w.chest_at(first)) {
        if (ch->container_kind == "crate") {
            out.pushes_crate = true;
        } else {
            out.opens_chest = true;
            if (ch->suspected_mimic) out.opens_mimic_chest = true;
        }
        return out;
    }

    if (first_tile == '+' || first_tile == '=') {
        out.opens_door = true;
        return out;
    }

    if (is_walkable_tile(first_tile) && can_player_enter_cell(w, first)) {
        // Check unaffordable shop stock!
        if (const ShopStockObs* st = w.stock_at(first)) {
            if (st->currency != "gold" || st->price > p.coins) {
                out.unaffordable_shop = true;
                out.new_pos = p.pos;
                return out;
            } else {
                out.buys_item = true;
            }
        }
        out.new_pos = first;
        out.moved = true;
        goto check_entered_tile;
    }

    // Try dig
    if (p.dig_power() >= tile_dig_req(first_tile)) {
        out.digs_wall = true;
        if (w.appearance_at(first) == "DirtWallWithGold") {
            out.digs_gold_wall = true;
        }
        return out;
    }

    // Otherwise blocked -> MISS_BEAT (or FISTS blocked by enemy)
    if (find_solid_enemy_idx(w, first) >= 0) {
        // FISTS bumping into enemy stays in place without moving
        out.valid = false;
        return out;
    }
    out.valid = false;
    out.breaks_chain = true;
    return out;

check_entered_tile:
    Pos land = out.new_pos;
    out.enemy_phase_pos = land; // Enemies act BEFORE _tick_traps() bounces the player!
    if (w.tile_at(land) == '>') {
        out.will_exit_stairs = true;
        return out;
    }
    if (is_water_tile(w.tile_at(land))) {
        out.enters_water = true;
    }
    // Check traps on land
    if (const TrapObs* tr = w.trap_at(land)) {
        if (tr->type == "TRAPDOOR") out.steps_on_trapdoor = true;
        else if (tr->type == "SPIKE") out.steps_on_spike = true;
        else if (tr->type == "BOMB_TRAP") out.steps_on_bomb_trap = true;
        else if (tr->type == "TRAVEL_RUNE") out.steps_on_travel_rune = true;
        else if (tr->type.rfind("BOUNCE_", 0) == 0) {
            Pos bv = parse_bounce_vec(tr->direction, tr->type);
            if (bv.x != 0 || bv.y != 0) {
                Pos bl{land.x + bv.x, land.y + bv.y};
                if (bl == p.pos || can_player_enter_cell(w, bl, out.killed_enemy_idx)) {
                    out.new_pos = bl;
                    out.bounced = true;
                    land = bl;
                    if (w.tile_at(land) == '>') {
                        out.will_exit_stairs = true;
                        return out;
                    }
                    out.enters_water = is_water_tile(w.tile_at(land));
                }
            }
        }
    }
    // Check shop stock on landing
    if (const ShopStockObs* st = w.stock_at(land)) {
        if (st->currency != "gold" || st->price > p.coins) {
            out.unaffordable_shop = true;
            out.new_pos = p.pos;
            out.moved = false;
            return out;
        }
        out.buys_item = true;
        if (is_ground_item_downgrade(w, st->drop)) out.downgrades_gear = true;
        if (is_ground_item_upgrade(w, st->drop)) out.upgrades_gear = true;
    }
    // Check ground items on landing
    for (const auto& gi : w.ground_items) {
        if (gi.pos != land) continue;
        if (gi.kind == "COINS") {
            out.picks_up_coins = true;
            out.coin_gain_est += (gi.amount > 0 ? gi.amount : 2);
        } else {
            if (p.weapon == "FISTS" && gi.kind == "WEAPON") out.recovers_weapon = true;
            if (is_ground_item_upgrade(w, gi)) out.upgrades_gear = true;
            if (is_ground_item_downgrade(w, gi)) out.downgrades_gear = true;
        }
    }
    return out;
}

// Predict how likely enemy `e` acts on THIS beat (0.0 = definitely won't act, 1.0 = definitely acts)
inline double enemy_act_prob_this_beat(const WorldState& w, const EnemyObs& e) {
    if (e.falling || e.frozen || e.grabbing || e.type == "Shopkeeper" || e.type == "Slime" || e.type == "VariantA") return 0.0;
    if (e.telegraph == "STUNNED") return 0.0;
    if (e.telegraph == "FIRE" || e.telegraph == "CHARGE") return 1.0;

    EnemySpec sp = get_known_enemy_spec(e.type);
    if (sp.known) {
        if (e.headless) {
            // Headless skeletons ONLY charge straight in their fixed direction and NEVER turn!
            // If stationary >= 1 beat, they are stuck against a wall and deal 0 melee threat!
            if (e.beats_seen_stationary >= 1) return 0.0;
            if (e.move_dir != DIR_NONE) {
                Pos ahead{e.pos.x + DX[e.move_dir], e.pos.y + DY[e.move_dir]};
                if (!is_walkable_tile(w.tile_at(ahead))) return 0.0;
            }
            return 1.0;
        }
        if (sp.uses_primed) {
            return e.primed ? 1.0 : 0.0;
        }
        if (sp.interval == 1) return 1.0;
        if (sp.interval == 2) {
            if (e.last_acted_beat == w.beat - 1) return 0.0;
            if (e.last_acted_beat == w.beat - 2) return 1.0;
            if (e.beats_seen_stationary >= 1) return 0.95;
            return 0.85;
        }
        if (e.type == "PracticeWeaver") {
            return 0.0; // handled via signals!
        }
        return 1.0;
    }

    // Unknown enemy!
    bool non_signal_telegraph = (!e.telegraph.empty() && e.telegraph != "STUNNED" &&
                                 e.telegraph != "FORMING" && e.telegraph != "IMMINENT");
    if (e.primed || non_signal_telegraph) return 1.0;
    auto it = w.unknown_knowledge.find(e.type);
    if (it != w.unknown_knowledge.end()) {
        const auto& uk = it->second;
        if (uk.uses_signals && !uk.ever_damaged_us) {
            return 0.02; // Signal-only attacker! Safe to approach/kill on non-IMMINENT beats!
        }
        if (uk.uses_primed) return 0.10;
        if (uk.move_samples >= 1 && uk.min_move_gap >= 2 && e.last_acted_beat == w.beat - 1) {
            return 0.10; // Observed >=2-beat cadence and it JUST acted last beat -> resting now!
        }
        if (uk.non_melee_ortho_beats >= 6 && uk.non_melee_diag_beats >= 6 && !uk.ever_damaged_us) {
            return 0.10;
        }
    }
    return 0.90;
}

// Compute expected and worst-case danger for executing ActionOutcome `act`
inline void evaluate_action_danger(const WorldState& w, ActionOutcome& act) {
    if (act.will_exit_stairs) {
        act.immediate_damage_est = 0.0;
        act.worst_damage_est = 0.0;
        act.hazard_penalty = 0.0;
        act.lethal_risk = false;
        return;
    }

    const auto& p = w.player;
    Pos np = act.new_pos;            // Post-bounce final cell (next turn starts here)
    Pos ep = act.enemy_phase_pos;    // Pre-bounce cell (bombs, enemies, signals hit HERE!)
    bool immune_this_beat = act.uses_food || (w.invuln_turns_est >= 2);
    int eff_hp = p.hp + (act.uses_food ? std::min(p.max_hp - p.hp, p.heal_amount()) : 0);

    double exp_dmg = 0.0;
    double worst_dmg = 0.0;
    double hazard = 0.0;

    // 1. Armed trapdoor / spike
    if (act.will_trigger_armed_trapdoor) {
        hazard += (w.depth == 3) ? 100000.0 : 5000.0;
    }
    if (act.will_trigger_armed_spike && !immune_this_beat) {
        int d = p.effective_damage_taken(4);
        exp_dmg += d;
        worst_dmg += d;
    }

    // 2. Stepping onto dangerous traps or into a bounce-pad dead cage!
    if (act.steps_on_trapdoor) {
        hazard += (w.depth == 3) ? 80000.0 : 4000.0;
    }
    if (act.steps_on_spike) {
        hazard += 1800.0; // Will take 4 dmg when stepping off!
    }
    if (act.moved && np != p.pos && is_trapped_by_bounce_pads(w, np)) {
        hazard += 6000.0; // NEVER walk into a one-way bounce-pad cage!
    }
    if (act.bounced && np == p.pos) {
        hazard += 600.0; // NEVER waste beats stepping on a bounce pad that throws us right back!
    }
    if (act.steps_on_travel_rune) {
        hazard += 300.0;
    }
    if (act.steps_on_bomb_trap) {
        hazard += act.enters_water ? 800.0 : 35.0;
    }

    // 3. Active bombs (fuse==1 explodes at ep BEFORE bounce!)
    for (const auto& b : w.tracked_bombs) {
        int ch_ep = chebyshev(ep, b.pos);
        int ch_np = chebyshev(np, b.pos);
        if (b.fuse == 1) {
            if (ch_ep <= 1 && !immune_this_beat) {
                int d = p.effective_damage_taken(4);
                exp_dmg += d;
                worst_dmg += d;
            }
        } else if (b.fuse == 2) {
            if (ch_np <= 1) {
                // Check if from `np` we can leave 3x3 in ONE clean step next beat (fuse==1)!
                int clean_1step_exits = 0;
                int contested_1step_exits = 0;
                if (!act.enters_water) {
                    for (int d = 0; d < 4; ++d) {
                        Pos esc{np.x + DX[d], np.y + DY[d]};
                        if (chebyshev(esc, b.pos) > 1 && is_walkable_tile(w.tile_at(esc)) && w.chest_at(esc) == nullptr) {
                            if (const TrapObs* tr = w.trap_at(esc); tr && (tr->type == "TRAPDOOR" || tr->type == "SPIKE")) continue;
                            int ei = find_solid_enemy_idx(w, esc);
                            bool near_blocker = (ei >= 0);
                            if (!near_blocker) {
                                for (const auto& en : w.enemies) {
                                    if (!en.falling && en.type != "Shopkeeper" && en.type != "Slime" && en.type != "VariantA" &&
                                        !(en.headless && en.beats_seen_stationary >= 1) && manhattan(en.pos, esc) <= 1) {
                                        near_blocker = true;
                                        break;
                                    }
                                }
                            }
                            if (!near_blocker) clean_1step_exits++;
                            else contested_1step_exits++;
                        }
                    }
                }
                if (clean_1step_exits > 0) hazard += 1100.0;        // Still in blast zone, but can step out next beat
                else if (contested_1step_exits > 0) hazard += 2600.0; // Risky exit
                else hazard += 4800.0;                              // Trapped in blast zone next beat -> guaranteed self-bomb!
            }
        } else if (b.fuse == 3) {
            if (ch_np <= 1) {
                // Prefer moving immediately to a tile with a clean 1-step exit out of 3x3!
                int exits = 0;
                if (!act.enters_water) {
                    for (int d = 0; d < 4; ++d) {
                        Pos esc{np.x + DX[d], np.y + DY[d]};
                        if (chebyshev(esc, b.pos) > 1 && is_walkable_tile(w.tile_at(esc)) &&
                            w.chest_at(esc) == nullptr && find_solid_enemy_idx(w, esc) < 0) {
                            exits++;
                        }
                    }
                }
                if (np == b.pos) hazard += 950.0;
                else if (exits == 0) hazard += 700.0; // Corner tile inside 3x3 with no direct exit!
                else hazard += 180.0;
            }
        }
    }
        if (act.places_bomb) {
            // Check if a Red Dragon on the same row could fire down our only horizontal escape lane!
            bool dragon_row_hazard = false;
            for (const auto& en : w.enemies) {
                if (en.type == "Dragon2" && en.pos.y == np.y && std::abs(en.pos.x - np.x) <= 9) {
                    dragon_row_hazard = true;
                    break;
                }
            }
            int esc_paths = 0;
            for (int d = 0; d < 4; ++d) {
                if (dragon_row_hazard && (d == DIR_LEFT || d == DIR_RIGHT)) continue; // Fireball will seal horizontal lane!
                Pos s1{np.x + DX[d], np.y + DY[d]};
                if (!is_walkable_tile(w.tile_at(s1)) || is_water_tile(w.tile_at(s1))) continue;
                if (w.chest_at(s1) != nullptr) continue;
                if (const TrapObs* tr = w.trap_at(s1); tr && (tr->type == "TRAPDOOR" || tr->type == "SPIKE")) continue;
                if (find_solid_enemy_idx(w, s1) >= 0) continue;
                bool s1_contested = false;
                for (const auto& en : w.enemies) {
                    if (!en.falling && en.type != "Shopkeeper" && en.type != "Slime" && en.type != "VariantA" &&
                        !(en.headless && en.beats_seen_stationary >= 1) && manhattan(en.pos, s1) == 1) {
                        s1_contested = true;
                        break;
                    }
                }
                if (s1_contested) continue;
                for (int d2 = 0; d2 < 4; ++d2) {
                    Pos s2{s1.x + DX[d2], s1.y + DY[d2]};
                    if (chebyshev(s2, np) > 1 && is_walkable_tile(w.tile_at(s2)) &&
                        w.chest_at(s2) == nullptr && find_solid_enemy_idx(w, s2) < 0) {
                        if (const TrapObs* tr2 = w.trap_at(s2); tr2 && (tr2->type == "TRAPDOOR" || tr2->type == "SPIKE")) continue;
                        esc_paths++;
                        break;
                    }
                }
            }
            if (esc_paths == 0) {
                bool trapped_now = is_trapped_by_bounce_pads(w, p.pos);
                bool lethal_self = (p.effective_damage_taken(4) >= p.hp && p.food.empty());
                if (!trapped_now || lethal_self) hazard += 3600.0;
                else hazard += 40.0;
            }
        }

    // 4. Ground signals (IMMINENT strikes at ep during enemy phase; FORMING threatens np next beat!)
    if ((w.is_signal_imminent(ep) || w.is_signal_imminent(np)) && !immune_this_beat) {
        int d = p.effective_damage_taken(3);
        exp_dmg += d;
        worst_dmg += d + 1;
        hazard += 90.0;
    } else if (w.is_signal_forming(np)) {
        // Check if we can step out of FORMING zone next beat!
        int form_exits = 0;
        for (int d = 0; d < 4; ++d) {
            Pos esc{np.x + DX[d], np.y + DY[d]};
            if (is_walkable_tile(w.tile_at(esc)) && w.chest_at(esc) == nullptr && !w.is_signal_forming(esc)) {
                form_exits++;
            }
        }
        hazard += (form_exits == 0) ? 180.0 : 20.0;
    }

    // 5. Enemies (ALL enemy attacks resolve against `ep`, BEFORE bounce!)
    for (size_t i = 0; i < w.enemies.size(); ++i) {
        const auto& e = w.enemies[i];
        int idx = static_cast<int>(i);
        if (std::find(act.killed_enemy_idx.begin(), act.killed_enemy_idx.end(), idx) != act.killed_enemy_idx.end()) continue;
        if (std::find(act.knockback_enemy_idx.begin(), act.knockback_enemy_idx.end(), idx) != act.knockback_enemy_idx.end()) continue;
        if (std::find(act.beheaded_enemy_idx.begin(), act.beheaded_enemy_idx.end(), idx) != act.beheaded_enemy_idx.end()) continue;
        if (e.falling || e.frozen || e.type == "Shopkeeper" || e.type == "Slime" || e.type == "VariantA") continue;
        if (e.grabbing) continue;

        bool killed_by_bomb = false;
        for (const auto& b : w.tracked_bombs) {
            if (b.fuse == 1 && chebyshev(e.pos, b.pos) <= 1 && e.est_hp <= 4) {
                killed_by_bomb = true;
                break;
            }
        }
        if (killed_by_bomb) continue;

        double prob = enemy_act_prob_this_beat(w, e);
        if (prob <= 0.001) continue;

        EnemySpec sp = get_known_enemy_spec(e.type);
        int manh = manhattan(e.pos, ep);
        int cheb = chebyshev(e.pos, ep);

        // Red Dragon FIRE telegraph!
        if (e.type == "Dragon2" && e.telegraph == "FIRE" && e.facing != DIR_NONE) {
            bool in_fire = false;
            for (int step = 1; step <= 9; ++step) {
                Pos fc{e.pos.x + DX[e.facing] * step, e.pos.y + DY[e.facing] * step};
                if (!is_walkable_tile(w.tile_at(fc))) break;
                if (fc == ep) { in_fire = true; break; }
            }
            if (in_fire && !immune_this_beat) {
                int d = p.effective_damage_taken(5);
                exp_dmg += d;
                worst_dmg += d;
            }
            continue;
        }

        // Minotaur CHARGE telegraph!
        if ((e.type == "Minotaur" || e.type == "Minotaur2") && e.telegraph == "CHARGE" && e.facing != DIR_NONE) {
            Pos next_c{e.pos.x + DX[e.facing], e.pos.y + DY[e.facing]};
            if (next_c == ep && !immune_this_beat) {
                int d = p.effective_damage_taken(sp.damage);
                exp_dmg += d;
                worst_dmg += d;
            } else {
                for (int step = 2; step <= 4; ++step) {
                    Pos fc{e.pos.x + DX[e.facing] * step, e.pos.y + DY[e.facing] * step};
                    if (fc == np) { hazard += 45.0; break; }
                }
            }
            continue;
        }

        // Ghost translucent phase simulation!
        if (e.type == "Ghost") {
            bool will_phase = e.translucent;
            if (act.moved) {
                int prev_d2 = dist_sq(e.pos, p.pos);
                int new_d2 = dist_sq(e.pos, ep);
                if (new_d2 != prev_d2) {
                    will_phase = (new_d2 > 0 && new_d2 < prev_d2);
                }
            }
            if (will_phase) continue;
        }

        // Blue Slime (Slime2) only moves UP/DOWN!
        if (e.type == "Slime2") {
            if (e.pos.x == ep.x && std::abs(e.pos.y - ep.y) == 1) {
                bool likely_target = true;
                if (e.move_dir == DIR_DOWN && ep.y > e.pos.y) likely_target = false;
                if (e.move_dir == DIR_UP && ep.y < e.pos.y) likely_target = false;
                if (likely_target && !immune_this_beat) {
                    int d = p.effective_damage_taken(sp.damage);
                    exp_dmg += prob * d;
                    worst_dmg += d;
                }
            }
            continue;
        }

        // Orange Slime (Slime3) clockwise cycle
        if (e.type == "Slime3") {
            if (manh == 1 && !immune_this_beat) {
                Dir expected = DIR_NONE;
                if (e.move_dir == DIR_RIGHT) expected = DIR_DOWN;
                else if (e.move_dir == DIR_DOWN) expected = DIR_LEFT;
                else if (e.move_dir == DIR_LEFT) expected = DIR_UP;
                else if (e.move_dir == DIR_UP) expected = DIR_RIGHT;
                bool match = (expected == DIR_NONE) || (e.pos.x + DX[expected] == ep.x && e.pos.y + DY[expected] == ep.y);
                if (match) {
                    int d = p.effective_damage_taken(sp.damage);
                    exp_dmg += d;
                    worst_dmg += d;
                }
            }
            continue;
        }

        // Zombie
        if (e.type == "Zombie") {
            if (manh == 1 && !immune_this_beat) {
                Dir zdir = (e.facing != DIR_NONE) ? e.facing : e.move_dir;
                bool match = (zdir == DIR_NONE) || (e.pos.x + DX[zdir] == ep.x && e.pos.y + DY[zdir] == ep.y);
                if (match) {
                    int d = p.effective_damage_taken(sp.damage);
                    exp_dmg += prob * d;
                    worst_dmg += d;
                } else {
                    int d = p.effective_damage_taken(sp.damage);
                    exp_dmg += 0.25 * prob * d;
                    worst_dmg += d;
                }
            }
            continue;
        }

        // Bats
        if (e.type == "Bat" || e.type == "Bat2" || e.type == "BatMiniboss" || e.type == "BatMiniboss2") {
            if (manh == 1 && !immune_this_beat) {
                int open_dirs = 0;
                for (int d = 0; d < 4; ++d) {
                    Pos adj{e.pos.x + DX[d], e.pos.y + DY[d]};
                    if (adj == ep || is_walkable_tile(w.tile_at(adj))) open_dirs++;
                }
                double hit_p = prob / std::max(1, open_dirs);
                int dmg = p.effective_damage_taken(sp.damage);
                double mult = (e.type == "Bat2") ? 2.3 : 1.8;
                exp_dmg += std::min(1.0, hit_p * mult) * dmg;
                worst_dmg += dmg;
            }
            continue;
        }

        // Headless skeleton ONLY attacks straight ahead in its fixed charge direction!
        if (e.headless) {
            if (manh == 1 && !immune_this_beat) {
                bool in_front = (e.move_dir == DIR_NONE) ||
                                (e.pos.x + DX[e.move_dir] == ep.x && e.pos.y + DY[e.move_dir] == ep.y);
                if (in_front) {
                    int d = p.effective_damage_taken(sp.damage);
                    exp_dmg += prob * d;
                    worst_dmg += d;
                }
            }
            continue;
        }

        // Monkeys grab! (Not blocked by invulnerability — catastrophic if other enemies/bosses are nearby!)
        if (sp.grabs) {
            if (manh == 1) {
                double grab_pen = 520.0;
                for (size_t j = 0; j < w.enemies.size(); ++j) {
                    if (j == i) continue;
                    const auto& oe = w.enemies[j];
                    if (oe.falling || oe.type == "Shopkeeper" || oe.type == "Slime") continue;
                    if (std::find(act.killed_enemy_idx.begin(), act.killed_enemy_idx.end(), static_cast<int>(j)) != act.killed_enemy_idx.end()) continue;
                    int omd = manhattan(oe.pos, ep);
                    if (omd <= 5) {
                        EnemySpec osp = get_known_enemy_spec(oe.type);
                        grab_pen += osp.is_boss ? 1600.0 : 550.0;
                    }
                }
                hazard += grab_pen * prob;
            }
            continue;
        }

        // Standard known orthogonal melee
        if (sp.known) {
            if (manh == 1 && !immune_this_beat) {
                int d = p.effective_damage_taken(sp.damage);
                exp_dmg += prob * d;
                worst_dmg += d;
            }
            if (e.type == "Dragon2" && np.y == e.pos.y && std::abs(np.x - e.pos.x) <= 9) {
                bool has_vert_dodge = is_walkable_tile(w.tile_at({np.x, np.y - 1})) ||
                                      is_walkable_tile(w.tile_at({np.x, np.y + 1}));
                hazard += has_vert_dodge ? 6.0 : 185.0; // Never linger in a walled horizontal corridor facing Red Dragon!
            }
            continue;
        }

        // UNKNOWN ENEMY!
        int raw_dmg = 3;
        int max_r = 1;
        bool diag = true;
        bool ortho = true;
        bool sig_only = false;
        auto uit = w.unknown_knowledge.find(e.type);
        if (uit != w.unknown_knowledge.end()) {
            const auto& uk = uit->second;
            raw_dmg = uk.observed_damage;
            max_r = uk.max_attack_range;
            diag = uk.attacks_diagonal;
            ortho = uk.attacks_orthogonal;
            sig_only = (uk.uses_signals && !uk.ever_damaged_us);
            // Only relax diagonal/orthogonal suspicion after strong proof (>=6 safe beats), NEVER after 1-2 rest beats of an interval-2 diagonal attacker!
            if (uk.non_melee_diag_beats >= 6 && !uk.melee_damaged_diag) diag = false;
            if (uk.non_melee_ortho_beats >= 6 && !uk.melee_damaged_ortho) ortho = false;
            // If an unseen enemy uses a directional telegraph (like BEAM/FIRE/CHARGE) and hasn't shown diagonal melee,
            // don't fear its diagonal cells when its telegraph is OFF (prevents beam-dodging infinite stall!)
            if (uk.uses_telegraph && !uk.melee_damaged_diag && e.telegraph.empty()) diag = false;
        }
        bool non_sig_tel = (!e.telegraph.empty() && e.telegraph != "STUNNED" &&
                            e.telegraph != "FORMING" && e.telegraph != "IMMINENT");
        bool in_threat = false;
        if (non_sig_tel && e.facing != DIR_NONE) {
            // Directional telegraph active: danger is along its facing beam, NOT on its flanks/diagonals!
            for (int step = 1; step <= 6; ++step) {
                Pos lc{e.pos.x + DX[e.facing] * step, e.pos.y + DY[e.facing] * step};
                if (!is_walkable_tile(w.tile_at(lc))) break;
                if (lc == ep) { in_threat = true; break; }
            }
        } else {
            in_threat = (ortho && manh == 1) || (diag && cheb == 1) ||
                        (max_r >= 2 && cheb <= max_r && (e.pos.x == ep.x || e.pos.y == ep.y || std::abs(e.pos.x - ep.x) == std::abs(e.pos.y - ep.y)));
        }
        if (in_threat && !immune_this_beat) {
            int d = p.effective_damage_taken(raw_dmg);
            double mult = (manh == 1) ? 1.0 : 0.85;
            exp_dmg += prob * mult * d;
            if (!sig_only && prob >= 0.35) worst_dmg += d;
            else worst_dmg += prob * d;
            hazard += (sig_only ? 1.5 : 15.0) * prob;
        } else if (uit != w.unknown_knowledge.end() && uit->second.uses_telegraph && e.telegraph.empty()) {
            // Avoid repeatedly stepping onto an unseen telegraph enemy's cardinal line so we flank it cleanly!
            if ((np.x == e.pos.x || np.y == e.pos.y) && manhattan(np, e.pos) >= 2 && manhattan(np, e.pos) <= 5) {
                hazard += 22.0;
            }
        }
    }

    // 6. Suspected mimics adjacent to ep/np
    for (const auto& ch : w.chests) {
        if (ch.suspected_mimic && manhattan(ch.pos, np) == 1) {
            hazard += (ch.type == "ChestPurple" || ch.locked) ? 55.0 : 12.0;
        }
    }

    // 7. Silhouettes adjacent to ep
    for (const Pos& sil : w.silhouettes) {
        if (manhattan(sil, ep) == 1 && !immune_this_beat) {
            hazard += 38.0;
        }
    }

    // 8. Water entry penalty during combat
    if (act.enters_water) {
        int near_enemies = 0;
        for (const auto& e : w.enemies) {
            if (!e.falling && e.type != "Shopkeeper" && e.type != "Slime" && manhattan(e.pos, np) <= 3) {
                near_enemies++;
            }
        }
        if (near_enemies > 0) hazard += 95.0 * near_enemies;
        else hazard += 4.0;
    }

    // 9. Cornering / zero-escape check if enemies or signals are close
    int close_threats = 0;
    for (size_t i = 0; i < w.enemies.size(); ++i) {
        if (std::find(act.killed_enemy_idx.begin(), act.killed_enemy_idx.end(), static_cast<int>(i)) != act.killed_enemy_idx.end()) continue;
        const auto& e = w.enemies[i];
        if (!e.falling && e.type != "Shopkeeper" && e.type != "Slime" && manhattan(e.pos, np) <= 3) {
            close_threats++;
        }
    }
    if (close_threats > 0 || !w.signals.empty()) {
        int safe_exits = 0;
        for (int d = 0; d < 4; ++d) {
            Pos adj{np.x + DX[d], np.y + DY[d]};
            if (is_walkable_tile(w.tile_at(adj)) && w.chest_at(adj) == nullptr) {
                if (const TrapObs* tr = w.trap_at(adj); tr && (tr->type == "TRAPDOOR" || tr->type == "SPIKE")) continue;
                if (w.is_signal_forming(adj) || w.is_signal_imminent(adj)) continue;
                int ei = find_solid_enemy_idx(w, adj);
                if (ei < 0 || std::find(act.killed_enemy_idx.begin(), act.killed_enemy_idx.end(), ei) != act.killed_enemy_idx.end()) {
                    safe_exits++;
                }
            }
        }
        if (safe_exits == 0) hazard += 65.0;
        else if (safe_exits == 1) hazard += 18.0;
    }

    act.immediate_damage_est = exp_dmg;
    act.worst_damage_est = worst_dmg;
    act.hazard_penalty = hazard;
    act.lethal_risk = (worst_dmg >= eff_hp);
}

}  // namespace pv
