#pragma once

#include "types.hpp"
#include "world_tracker.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <string>
#include <vector>

namespace pv {

class BotEngine {
public:
    WorldTracker tracker;

    std::string decide(const TurnObservation& obs) {
        tracker.update_before_decision(obs);
        std::string action = choose_best_action(obs);
        tracker.record_chosen_action(obs, action);
        return action;
    }

private:
    struct MapInfo {
        std::map<Pos, char> tiles;
        std::map<Pos, std::string> appearances;
        std::map<Pos, TrapInfo> traps;
        std::map<Pos, ChestInfo> chests;
        std::map<Pos, ShopItem> shop;
        std::map<Pos, GroundItem> items;
        std::map<Pos, EnemyInfo> enemies;
        std::set<Pos> falling_enemies;
        std::set<Pos> imminent_signals;
        std::set<Pos> forming_signals;
        std::vector<Pos> unlocked_stairs;
        std::vector<Pos> locked_stairs;
        std::vector<EnemyInfo> bosses;
        int dig_pow = 1;
    };

    MapInfo build_map_info(const TurnObservation& obs) const {
        MapInfo m;
        m.dig_pow = shovel_power(obs.player.shovel);
        for (const auto& [pos, tc] : obs.tiles) {
            m.tiles[pos] = tc.tile;
            if (!tc.appearance.empty()) m.appearances[pos] = tc.appearance;
            if (tc.tile == '>') m.unlocked_stairs.push_back(pos);
            if (tc.tile == '<') m.locked_stairs.push_back(pos);
        }
        for (const auto& t : obs.traps) m.traps[t.pos] = t;
        for (const auto& c : obs.chests) m.chests[c.pos] = c;
        for (const auto& s : obs.shop_stock) m.shop[s.pos] = s;
        for (const auto& it : obs.ground_items) {
            auto it_map = m.items.find(it.pos);
            if (it_map == m.items.end() || it.kind != "COINS") {
                m.items[it.pos] = it;
            }
        }
        for (const auto& e : obs.enemies) {
            if (e.falling) {
                m.falling_enemies.insert(e.pos);
                continue;
            }
            m.enemies[e.pos] = e;
            auto spec = get_enemy_spec(e.type);
            if (spec.is_boss) m.bosses.push_back(e);
        }
        for (const auto& sig : obs.signals) {
            if (sig.stage == "IMMINENT") m.imminent_signals.insert(sig.pos);
            else if (sig.stage == "FORMING") m.forming_signals.insert(sig.pos);
        }
        return m;
    }

    char tile_at(const MapInfo& m, Pos p) const {
        auto it = m.tiles.find(p);
        return (it != m.tiles.end()) ? it->second : '?';
    }

    int best_free_weapon_score_on_ground(const TurnObservation& obs) const {
        int best = 0;
        for (const auto& gi : obs.ground_items) {
            if (gi.kind == "WEAPON") {
                best = std::max(best, score_weapon(gi.weapon, gi.native_type));
            }
        }
        return best;
    }

    bool is_shop_worth_buying(const TurnObservation& obs, const ShopItem& offer) const {
        if (offer.currency != "gold") return false;
        if (obs.player.coins < offer.price) return false;
        int remaining = obs.player.coins - offer.price;

        if (offer.kind == "WEAPON") {
            int cur_score = std::max(score_weapon(obs.player.weapon, obs.player.weapon_item),
                                     best_free_weapon_score_on_ground(obs));
            int new_score = score_weapon(offer.weapon, offer.native_type);
            if (cur_score == 0) return true;
            if (new_score >= cur_score + 22 && offer.price <= 130) return true;
            if (new_score >= cur_score + 12 && remaining >= 35 && offer.price <= 75) return true;
            return false;
        }
        if (offer.kind == "ARMOR") {
            int cur_arm = armor_power(obs.player.armor);
            int new_arm = armor_power(offer.native_type);
            if (new_arm > cur_arm) {
                if (cur_arm == 0 && offer.price <= 85) return true;
                if (new_arm >= 2 && offer.price <= 165 && remaining >= 10) return true;
            }
            return false;
        }
        if (offer.kind == "FOOD") {
            if (obs.player.foods == 0 && (obs.player.hp <= 4 || (obs.depth >= 2 && obs.player.hp <= 5) || remaining >= 90) && offer.price <= 70) {
                return true;
            }
            return false;
        }
        if (offer.kind == "TORCH") {
            int cur_t = torch_score(obs.player.torch);
            int new_t = torch_score(offer.native_type);
            if (cur_t == 0 && new_t >= 1 && offer.price <= 40 && remaining >= 25) return true;
            return false;
        }
        if (offer.kind == "BOMB") {
            if (obs.player.bombs == 0 && obs.depth >= 2 && offer.price <= 55 && remaining >= 25) return true;
            return false;
        }
        return false;
    }

    bool is_ground_item_worth_taking(const TurnObservation& obs, const GroundItem& item) const {
        if (item.kind == "COINS") return true;
        if (item.kind == "BOMB") return true;
        if (item.kind == "FOOD") {
            int cur_f = food_heal(obs.player.food);
            int new_f = food_heal(item.native_type);
            if (new_f <= cur_f) return false;
            return true;
        }
        if (item.kind == "ARMOR") {
            return armor_power(item.native_type) > armor_power(obs.player.armor);
        }
        if (item.kind == "TORCH") {
            return torch_score(item.native_type) > torch_score(obs.player.torch);
        }
        if (item.kind == "WEAPON") {
            int cur_w = score_weapon(obs.player.weapon, obs.player.weapon_item);
            int new_w = score_weapon(item.weapon, item.native_type);
            return new_w > cur_w;
        }
        return false;
    }

    std::optional<Pos> bounce_landing(const MapInfo& m, Pos before, Pos plate, const TrapInfo& trap) const {
        Pos vec{0, 0};
        std::string dir_str = trap.direction;
        if (dir_str.empty() && trap.type.rfind("BOUNCE_", 0) == 0) {
            dir_str = trap.type.substr(7);
        }
        if (dir_str == "UP") vec = {0, -1};
        else if (dir_str == "DOWN") vec = {0, 1};
        else if (dir_str == "LEFT") vec = {-1, 0};
        else if (dir_str == "RIGHT") vec = {1, 0};
        else if (dir_str == "UP_LEFT") vec = {-1, -1};
        else if (dir_str == "UP_RIGHT") vec = {1, -1};
        else if (dir_str == "DOWN_LEFT") vec = {-1, 1};
        else if (dir_str == "DOWN_RIGHT") vec = {1, 1};
        else if (trap.type == "BOUNCE_OMNI" || dir_str == "OMNI") {
            vec = {plate.x - before.x, plate.y - before.y};
        } else {
            return std::nullopt;
        }
        Pos land{plate.x + vec.x, plate.y + vec.y};
        char lt = tile_at(m, land);
        if (is_walkable_tile(lt) && !m.chests.count(land) && !m.enemies.count(land)) {
            return land;
        }
        return plate;
    }

    bool has_escape_from_cell(const TurnObservation& obs, const MapInfo& m, Pos p) const {
        for (Dir d : ALL_DIRS) {
            Pos np = step_pos(p, d);
            char nt = tile_at(m, np);
            if (!is_walkable_tile(nt) && nt != '+' && nt != '=' && m.dig_pow < dig_power_needed(nt)) {
                continue;
            }
            auto trit = m.traps.find(np);
            if (trit != m.traps.end() && trit->second.type.rfind("BOUNCE", 0) == 0) {
                auto land = bounce_landing(m, p, np, trit->second);
                if (land.has_value() && *land == p) continue;
            }
            if (!m.shop.count(np) || is_shop_worth_buying(obs, m.shop.at(np))) {
                return true;
            }
        }
        return false;
    }

    bool can_step_on_for_path(const TurnObservation& obs, const MapInfo& m, Pos p) const {
        char t = tile_at(m, p);
        if (t == '?' || t == '#') return false;
        if (is_walkable_tile(t)) {
            auto sit = m.shop.find(p);
            if (sit != m.shop.end() && !is_shop_worth_buying(obs, sit->second)) return false;
            auto eit = m.enemies.find(p);
            if (eit != m.enemies.end() && eit->second.type == "Shopkeeper") return false;
            return true;
        }
        if (t == '+' || t == '=') return true;
        int req = dig_power_needed(t);
        if (m.dig_pow >= req) return true;
        return false;
    }

    struct PathResult {
        std::map<Pos, double> dist;
        std::map<Pos, Dir> first_dir;
    };

    PathResult compute_dijkstra(const TurnObservation& obs, const MapInfo& m, bool allow_trapdoor = false, bool allow_spike = false, bool avoid_unlocked_stairs = false) const {
        PathResult res;
        struct Node {
            double d;
            Pos p;
            bool operator>(const Node& o) const { return d > o.d; }
        };
        std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;
        res.dist[obs.player.pos] = 0.0;
        pq.push({0.0, obs.player.pos});

        while (!pq.empty()) {
            auto [cd, cp] = pq.top();
            pq.pop();
            if (cd > res.dist[cp] + 1e-9) continue;

            for (Dir d : ALL_DIRS) {
                Pos np = step_pos(cp, d);
                if (!can_step_on_for_path(obs, m, np)) continue;
                char nt = tile_at(m, np);
                if (avoid_unlocked_stairs && nt == '>') continue;

                double step_cost = 1.0;
                if (is_water_tile(nt)) step_cost = 2.4;
                else if (nt == 'f') step_cost = 2.2;
                else if (nt == '+' || nt == '=') step_cost = 2.0;
                else if (!is_walkable_tile(nt)) {
                    step_cost = 3.2;
                    if (nt == 'd') {
                        auto ait = m.appearances.find(np);
                        if (ait != m.appearances.end() && ait->second == "DirtWallWithGold") {
                            step_cost = 2.0;
                        }
                    }
                }

                auto cit = m.chests.find(np);
                if (cit != m.chests.end()) {
                    if (cit->second.container_kind == "crate") step_cost += 6.0;
                    else step_cost += 1.2;
                }

                Pos dest = np;
                auto trit = m.traps.find(np);
                if (trit != m.traps.end()) {
                    const std::string& tt = trit->second.type;
                    if (tt == "TRAPDOOR") {
                        if (!allow_trapdoor) continue;
                        step_cost += 120.0;
                    } else if (tt == "SPIKE") {
                        if (!allow_spike) continue;
                        step_cost += 80.0;
                    } else if (tt == "BOMB_TRAP") {
                        step_cost += 6.0;
                    } else if (tt == "TRAVEL_RUNE" || tt == "UNKNOWN_TRAP") {
                        step_cost += 20.0;
                    } else if (tt.rfind("BOUNCE", 0) == 0) {
                        auto land = bounce_landing(m, cp, np, trit->second);
                        if (!land.has_value()) {
                            step_cost += 25.0;
                        } else if (*land == cp) {
                            continue;
                        } else {
                            dest = *land;
                            auto dest_tr = m.traps.find(dest);
                            if (dest_tr != m.traps.end()) {
                                const std::string& dtt = dest_tr->second.type;
                                if (dtt == "TRAPDOOR" && !allow_trapdoor) continue;
                                if (dtt == "SPIKE" && !allow_spike) continue;
                                if (dtt == "BOMB_TRAP") step_cost += 12.0;
                            }
                            if (!has_escape_from_cell(obs, m, dest) && tile_at(m, dest) != '>') {
                                continue; // Don't willingly bounce into a trap pocket!
                            }
                        }
                    }
                }

                auto eit = m.enemies.find(np);
                if (eit != m.enemies.end()) {
                    auto espec = get_enemy_spec(eit->second.type);
                    if (espec.is_shopkeeper) continue;
                    int ehp = (eit->second.hp > 0) ? eit->second.hp : espec.default_hp;
                    step_cost += ehp * 1.2;
                }

                double nd = cd + step_cost;
                auto it = res.dist.find(dest);
                if (it == res.dist.end() || nd < it->second - 1e-9) {
                    res.dist[dest] = nd;
                    res.first_dir[dest] = (cp == obs.player.pos) ? d : res.first_dir[cp];
                    pq.push({nd, dest});
                }
            }
        }
        return res;
    }

    struct AttackOutcome {
        bool hit_any = false;
        bool will_move = false;
        Pos pre_trap_pos;  // Position during bomb/enemy resolution!
        Pos final_pos;     // Position after bounce traps!
        std::vector<Pos> hit_enemy_positions;
        std::vector<Pos> killed_enemy_positions;
        bool hit_translucent = false;
        bool hit_shopkeeper = false;
        bool broke_shield = false;
        bool hits_unknown = false;
        bool pushed_crate = false;
        bool opened_door = false;
        bool dug_wall = false;
        bool opened_chest = false;
        bool hit_mimic_first_strike = false;
        bool valid_non_miss = true;
    };

    std::vector<Pos> weapon_attack_cells(const TurnObservation& obs, const MapInfo& m, Dir d) const {
        Pos origin = obs.player.pos;
        Pos dv = dir_vec(d);
        auto offset = [&](int forward, int left = 0) -> Pos {
            return {origin.x + forward * dv.x + left * dv.y,
                    origin.y + forward * dv.y - left * dv.x};
        };
        auto spec = resolve_weapon(obs.player.weapon, obs.player.weapon_item);
        Pos first = offset(1, 0);
        char first_t = tile_at(m, first);

        std::vector<Pos> cells;
        cells.reserve(6);
        if (spec.pattern == "fists") return cells;
        cells.push_back(first);
        if (spec.pattern == "sweep") {
            cells.push_back(offset(1, 1));
            cells.push_back(offset(1, -1));
        } else if ((spec.pattern == "line" || spec.pattern == "reach" || spec.pattern == "lunge") && is_walkable_tile(first_t)) {
            cells.push_back(offset(2, 0));
        } else if (spec.pattern == "cat") {
            cells.push_back(offset(1, 1));
            cells.push_back(offset(1, -1));
            cells.push_back(offset(0, 1));
            cells.push_back(offset(0, -1));
        } else if (spec.pattern == "whip") {
            cells.push_back(offset(1, 1));
            cells.push_back(offset(1, -1));
            cells.push_back(offset(1, 2));
            cells.push_back(offset(1, -2));
        } else if (spec.pattern == "flail") {
            cells = {offset(1, 1), offset(0, 1), offset(1, -1), offset(0, -1), offset(1, 0)};
        }
        return cells;
    }

    AttackOutcome simulate_move_action(const TurnObservation& obs, const MapInfo& m, Dir d) const {
        AttackOutcome out;
        out.pre_trap_pos = obs.player.pos;
        out.final_pos = obs.player.pos;

        if (obs.player.grabbed) {
            for (const auto& e : obs.enemies) {
                if (e.grabbing || e.pos == obs.player.pos) {
                    int dmg = std::max(1, obs.player.weapon_damage());
                    int hp = (e.hp > 0) ? e.hp : 4;
                    out.hit_any = true;
                    out.hit_enemy_positions.push_back(e.pos);
                    if (dmg >= hp) out.killed_enemy_positions.push_back(e.pos);
                }
            }
            return out;
        }

        if (obs.player.in_water) {
            return out;
        }

        Pos origin = obs.player.pos;
        Pos first = step_pos(origin, d);
        char first_t = tile_at(m, first);
        auto spec = resolve_weapon(obs.player.weapon, obs.player.weapon_item);
        int dmg = obs.player.weapon_damage();

        if (spec.pattern != "fists" && dmg > 0) {
            auto cells = weapon_attack_cells(obs, m, d);
            bool is_lunge = false;
            if (spec.pattern == "lunge" && cells.size() == 2) {
                bool e0 = m.enemies.count(cells[0]) > 0;
                bool e1 = m.enemies.count(cells[1]) > 0;
                bool can_enter_first = is_walkable_tile(first_t) && !e0 && !m.chests.count(first);
                if (!e0 && e1 && can_enter_first) {
                    is_lunge = true;
                    out.will_move = true;
                    out.pre_trap_pos = first;
                    out.final_pos = first;
                }
            }
            int eff_dmg = is_lunge ? dmg * 2 : dmg;
            bool multi = (spec.pattern == "sweep" || spec.pattern == "line" || spec.pattern == "flail");

            std::vector<Pos> check_cells = cells;
            if (spec.pattern == "lunge" && !is_lunge && !check_cells.empty()) {
                check_cells.resize(1);
            }

            for (Pos cp : check_cells) {
                auto eit = m.enemies.find(cp);
                if (eit == m.enemies.end()) continue;
                const auto& e = eit->second;
                if (e.type == "Shopkeeper") {
                    out.hit_shopkeeper = true;
                    continue;
                }
                if (e.translucent) {
                    out.hit_translucent = true;
                    continue;
                }
                out.hit_any = true;
                out.hit_enemy_positions.push_back(cp);
                auto espec = get_enemy_spec(e.type);
                if (!espec.is_known) out.hits_unknown = true;
                if (e.shield) out.broke_shield = true;
                int ehp = (e.hp > 0) ? e.hp : espec.default_hp;
                if (eff_dmg >= ehp && !e.shield) {
                    out.killed_enemy_positions.push_back(cp);
                }
                if (spec.pattern == "cat" && cp != first) {
                    bool can_enter_first = is_walkable_tile(first_t) && !m.enemies.count(first) && !m.chests.count(first);
                    if (can_enter_first) {
                        out.will_move = true;
                        out.pre_trap_pos = first;
                        out.final_pos = first;
                    }
                }
                if (!multi) break;
            }
            if (out.hit_any || is_lunge) {
                if (out.will_move) {
                    auto trit = m.traps.find(out.pre_trap_pos);
                    if (trit != m.traps.end() && trit->second.type.rfind("BOUNCE", 0) == 0) {
                        auto land = bounce_landing(m, origin, out.pre_trap_pos, trit->second);
                        if (land.has_value()) out.final_pos = *land;
                    }
                }
                return out;
            }
        }

        auto cit = m.chests.find(first);
        if (cit != m.chests.end()) {
            if (cit->second.container_kind == "crate") {
                Pos push_to = step_pos(first, d);
                if (is_walkable_tile(tile_at(m, push_to)) && !m.enemies.count(push_to) && !m.chests.count(push_to)) {
                    out.pushed_crate = true;
                } else {
                    out.valid_non_miss = false;
                }
            } else {
                out.opened_chest = true;
                if (cit->second.type == "ChestRed" || cit->second.locked) {
                    out.hit_mimic_first_strike = true;
                }
            }
            return out;
        }

        if (first_t == '+' || first_t == '=') {
            out.opened_door = true;
            return out;
        }

        if (m.enemies.count(first)) {
            out.valid_non_miss = false;
            return out;
        }

        if (is_walkable_tile(first_t)) {
            auto sit = m.shop.find(first);
            if (sit != m.shop.end() && obs.player.coins < sit->second.price) {
                out.valid_non_miss = false;
                return out;
            }
            out.will_move = true;
            out.pre_trap_pos = first;
            out.final_pos = first;
            auto trit = m.traps.find(first);
            if (trit != m.traps.end() && trit->second.type.rfind("BOUNCE", 0) == 0) {
                auto land = bounce_landing(m, origin, first, trit->second);
                if (land.has_value()) {
                    out.final_pos = *land;
                }
            }
            return out;
        }

        if (m.dig_pow >= dig_power_needed(first_t)) {
            out.dug_wall = true;
            return out;
        }

        out.valid_non_miss = false;
        return out;
    }

    int calc_armor_damage(const TurnObservation& obs, int raw_dmg) const {
        if (raw_dmg <= 0) return 0;
        if (obs.player.armor == "ArmorGi") return raw_dmg * 2;
        int ap = armor_power(obs.player.armor);
        if (ap > 0) return std::max(1, raw_dmg - ap);
        return raw_dmg;
    }

    struct ThreatResult {
        int worst_damage = 0;
        int unknown_risk_damage = 0;
        bool monkey_grab_risk = false;
        bool self_bomb_hit = false;
        bool trap_hazard = false;
        bool imminent_signal_hit = false;
        bool forming_signal_step = false;
    };

    ThreatResult evaluate_threats(
        const TurnObservation& obs,
        const MapInfo& m,
        Pos pre_trap_pos,
        Pos final_pos,
        const std::vector<Pos>& killed_now,
        const std::vector<Pos>& hit_now,
        bool is_move_or_throw,
        bool player_invul_now,
        bool flail_used,
        bool opening_chest_action = false
    ) const {
        ThreatResult tr;
        Pos old_pos = obs.player.pos;
        // Enemies and bombs resolve at pre_trap_pos; traps & ground signals can hit pre_trap_pos OR final_pos!
        Pos next_pos = pre_trap_pos;

        auto is_killed = [&](Pos p) {
            return std::find(killed_now.begin(), killed_now.end(), p) != killed_now.end();
        };
        auto was_hit = [&](Pos p) {
            return std::find(hit_now.begin(), hit_now.end(), p) != hit_now.end();
        };

        // 1. Traps on pre_trap_pos AND final_pos (e.g. bounce pad landing directly onto SPIKE or TRAPDOOR!)
        if (is_move_or_throw && pre_trap_pos != old_pos) {
            auto check_trap_cell = [&](Pos check_p) {
                auto trit = m.traps.find(check_p);
                if (trit != m.traps.end()) {
                    if (trit->second.type == "TRAPDOOR") {
                        tr.trap_hazard = true;
                        tr.worst_damage += 100;
                    } else if (trit->second.type == "SPIKE") {
                        tr.trap_hazard = true;
                        tr.worst_damage += calc_armor_damage(obs, 4);
                    }
                }
            };
            check_trap_cell(pre_trap_pos);
            if (final_pos != pre_trap_pos) {
                check_trap_cell(final_pos);
            }
            auto trit = m.traps.find(pre_trap_pos);
            if (trit != m.traps.end() && trit->second.type.rfind("BOUNCE", 0) == 0 && !has_escape_from_cell(obs, m, final_pos) && tile_at(m, final_pos) != '>') {
                tr.trap_hazard = true;
                tr.worst_damage += 50;
            }
        }
        if (is_move_or_throw && tracker.armed_traps.count(old_pos)) {
            auto trit = m.traps.find(old_pos);
            if (trit != m.traps.end()) {
                if (trit->second.type == "SPIKE" && !player_invul_now) {
                    tr.trap_hazard = true;
                    tr.worst_damage += calc_armor_damage(obs, 4);
                } else if (trit->second.type == "TRAPDOOR") {
                    tr.trap_hazard = true;
                    tr.worst_damage += 100;
                }
            }
        }

        // 2. Bombs: exact escape check out of 3x3 blast radius (accounting for traps & water drying delay)!
        auto bomb_escape_steps = [&](Pos start, Pos bpos, int max_steps) -> int {
            if (std::abs(start.x - bpos.x) >= 2 || std::abs(start.y - bpos.y) >= 2) return 0;
            using QItem = std::pair<int, Pos>;
            std::priority_queue<QItem, std::vector<QItem>, std::greater<QItem>> pq;
            std::map<Pos, int> best_d;
            pq.push({0, start});
            best_d[start] = 0;
            while (!pq.empty()) {
                auto [d, cp] = pq.top();
                pq.pop();
                if (d > best_d[cp] || d >= max_steps) continue;
                for (Dir nd : ALL_DIRS) {
                    Pos np = step_pos(cp, nd);
                    char nt = tile_at(m, np);
                    if (!is_walkable_tile(nt) || m.chests.count(np)) continue;
                    auto trit = m.traps.find(np);
                    if (trit != m.traps.end() && (trit->second.type == "TRAPDOOR" || trit->second.type == "SPIKE")) continue;
                    // On step 1 (d==0), don't assume we can walk through an enemy (except killed_now)!
                    if (d == 0 && m.enemies.count(np) && !is_killed(np)) continue;
                    if (std::abs(np.x - bpos.x) >= 2 || std::abs(np.y - bpos.y) >= 2) {
                        return d + 1;
                    }
                    int nd_cost = d + (is_water_tile(nt) ? 2 : 1);
                    if (nd_cost <= max_steps && (!best_d.count(np) || nd_cost < best_d[np])) {
                        best_d[np] = nd_cost;
                        pq.push({nd_cost, np});
                    }
                }
            }
            return 999;
        };

        std::set<Pos> bomb_killed;
        for (const auto& [bpos, fuse] : tracker.bomb_fuses) {
            bool might_explode = (fuse <= 1) || tracker.unknown_fuse_bombs.count(bpos);
            bool in_blast = (std::abs(next_pos.x - bpos.x) <= 1 && std::abs(next_pos.y - bpos.y) <= 1);
            if (might_explode && in_blast) {
                if (!player_invul_now) {
                    tr.self_bomb_hit = true;
                    tr.worst_damage += calc_armor_damage(obs, 4);
                }
            } else if (!player_invul_now && in_blast && fuse >= 2) {
                // After this action resolves, fuse decrements to (fuse - 1), so we have (fuse - 1) moves left to exit 3x3!
                int esc = bomb_escape_steps(final_pos, bpos, fuse - 1);
                if (esc > fuse - 1) {
                    tr.self_bomb_hit = true;
                    tr.worst_damage += calc_armor_damage(obs, 4);
                }
            }
            if (fuse <= 1) {
                for (const auto& e : obs.enemies) {
                    if (std::abs(e.pos.x - bpos.x) <= 1 && std::abs(e.pos.y - bpos.y) <= 1) {
                        int ehp = (e.hp > 0) ? e.hp : get_enemy_spec(e.type).default_hp;
                        if (ehp <= 4) bomb_killed.insert(e.pos);
                    }
                }
            }
        }

        // 3. Signals (ground telegraphs - check BOTH pre_trap_pos AND final_pos since bounce resolves before SIGNAL_STRIKE!)
        if (!player_invul_now) {
            if (m.imminent_signals.count(next_pos) || m.imminent_signals.count(final_pos)) {
                tr.imminent_signal_hit = true;
                tr.worst_damage += calc_armor_damage(obs, 4);
            } else if (m.forming_signals.count(next_pos) || m.forming_signals.count(final_pos)) {
                tr.forming_signal_step = true;
            }
        }

        if (player_invul_now) {
            return tr;
        }

        // 4. Surviving enemy actions
        int max_enemy_dmg = 0;
        for (const auto& e : obs.enemies) {
            if (e.falling || e.frozen) continue;
            if (is_killed(e.pos) || bomb_killed.count(e.pos)) continue;

            auto spec = get_enemy_spec(e.type);
            if (spec.is_shopkeeper || e.type == "Slime") continue;
            if (flail_used && was_hit(e.pos)) continue;

            if (e.type == "Monkey2" && was_hit(e.pos)) {
                Pos away{e.pos.x + (e.pos.x - old_pos.x), e.pos.y + (e.pos.y - old_pos.y)};
                if (is_walkable_tile(tile_at(m, away)) && !m.enemies.count(away) && !m.chests.count(away)) {
                    continue;
                }
            }

            if ((e.type == "Skeleton2" || e.type == "Skeleton3") && was_hit(e.pos)) {
                int ehp = (e.hp > 0) ? e.hp : spec.default_hp;
                int rem_hp = ehp - obs.player.weapon_damage();
                if (rem_hp == 1 && !e.headless) {
                    continue;
                }
            }

            if (e.type == "Ghost") {
                int d_before = dist_sq(e.pos, old_pos);
                int d_after = dist_sq(e.pos, next_pos);
                if (d_after < d_before) continue;
                if (d_after == d_before && e.translucent) continue;
            }

            if (e.headless) {
                auto fd = parse_dir(e.facing);
                if (fd.has_value() && step_pos(e.pos, *fd) == next_pos) {
                    max_enemy_dmg = std::max(max_enemy_dmg, calc_armor_damage(obs, spec.damage));
                }
                continue;
            }

            if (e.type == "Dragon2" && e.telegraph == "FIRE") {
                auto fd = parse_dir(e.facing);
                if (fd.has_value()) {
                    for (int dist = 1; dist <= 9; ++dist) {
                        Pos fp = step_pos(e.pos, *fd, dist);
                        if (!is_walkable_tile(tile_at(m, fp))) break;
                        if (fp == next_pos) {
                            max_enemy_dmg = std::max(max_enemy_dmg, calc_armor_damage(obs, 5));
                            break;
                        }
                    }
                }
                continue;
            }

            if (e.type == "Minotaur" || e.type == "Minotaur2") {
                if (e.telegraph == "STUNNED") continue;
                if (e.telegraph == "CHARGE") {
                    auto fd = parse_dir(e.facing);
                    if (fd.has_value() && step_pos(e.pos, *fd) == next_pos) {
                        max_enemy_dmg = std::max(max_enemy_dmg, calc_armor_damage(obs, spec.damage));
                    }
                    continue;
                }
                if (manhattan(e.pos, next_pos) == 1) {
                    max_enemy_dmg = std::max(max_enemy_dmg, calc_armor_damage(obs, spec.damage));
                }
                continue;
            }

            if (tracker.is_confirmed_on_cooldown(e)) continue;

            if (e.type == "Slime2") {
                if (manhattan(e.pos, next_pos) == 1 && next_pos.x == e.pos.x) {
                    max_enemy_dmg = std::max(max_enemy_dmg, calc_armor_damage(obs, spec.damage));
                }
                continue;
            }

            if (e.type == "Zombie") {
                auto fd = parse_dir(e.facing);
                if (fd.has_value()) {
                    if (step_pos(e.pos, *fd) == next_pos) {
                        max_enemy_dmg = std::max(max_enemy_dmg, calc_armor_damage(obs, spec.damage));
                    }
                } else if (manhattan(e.pos, next_pos) == 1) {
                    max_enemy_dmg = std::max(max_enemy_dmg, calc_armor_damage(obs, spec.damage));
                }
                continue;
            }

            if (spec.is_monkey) {
                if (manhattan(e.pos, next_pos) == 1) {
                    tr.monkey_grab_risk = true;
                    max_enemy_dmg = std::max(max_enemy_dmg, 3);
                }
                continue;
            }

            if (!spec.is_known) {
                // Unknown enemy generic telegraph defense (e.g. FIRE / CHARGE / directional attacks)
                if (e.telegraph == "STUNNED") continue;
                if (e.telegraph == "FIRE") {
                    auto fd = parse_dir(e.facing);
                    if (fd.has_value()) {
                        for (int dist = 1; dist <= 9; ++dist) {
                            Pos fp = step_pos(e.pos, *fd, dist);
                            if (!is_walkable_tile(tile_at(m, fp))) break;
                            if (fp == next_pos) {
                                max_enemy_dmg = std::max(max_enemy_dmg, calc_armor_damage(obs, 5));
                                break;
                            }
                        }
                    }
                    continue;
                }
                if (e.telegraph == "CHARGE") {
                    auto fd = parse_dir(e.facing);
                    if (fd.has_value() && step_pos(e.pos, *fd) == next_pos) {
                        max_enemy_dmg = std::max(max_enemy_dmg, calc_armor_damage(obs, 4));
                    }
                    continue;
                }
                if (!e.telegraph.empty() && e.telegraph != "FORMING" && e.telegraph != "IMMINENT") {
                    auto fd = parse_dir(e.facing);
                    if (fd.has_value() && step_pos(e.pos, *fd) == next_pos) {
                        max_enemy_dmg = std::max(max_enemy_dmg, calc_armor_damage(obs, 3));
                    }
                }
                if (tracker.is_confirmed_on_cooldown(e)) continue;
                if (manhattan(e.pos, next_pos) == 1) {
                    int ud = calc_armor_damage(obs, 3);
                    tr.unknown_risk_damage = std::max(tr.unknown_risk_damage, ud);
                    max_enemy_dmg = std::max(max_enemy_dmg, ud);
                }
                continue;
            }

            if (manhattan(e.pos, next_pos) == 1) {
                max_enemy_dmg = std::max(max_enemy_dmg, calc_armor_damage(obs, spec.damage));
            }
        }

        for (const auto& c : obs.chests) {
            int mdmg = c.locked ? 3 : 2;
            int eff_dmg = calc_armor_damage(obs, mdmg);
            bool too_risky_for_mimic = (obs.player.hp <= eff_dmg + 1) || c.locked;
            if ((c.type == "ChestRed" || c.locked) && too_risky_for_mimic && manhattan(c.pos, next_pos) == 1 && manhattan(c.pos, old_pos) == 1) {
                if (opening_chest_action || c.locked) {
                    max_enemy_dmg = std::max(max_enemy_dmg, eff_dmg);
                }
            }
        }

        tr.worst_damage += max_enemy_dmg;
        return tr;
    }

    std::string choose_best_action(const TurnObservation& obs) {
        MapInfo m = build_map_info(obs);
        Pos ppos = obs.player.pos;
        int remaining_beats = obs.max_beats - obs.beat;
        bool invul_now = tracker.is_invulnerable_after_tick(obs);

        if (tile_at(m, ppos) == '>') {
            return "USE_STAIRS";
        }

        if (obs.player.grabbed) {
            for (Dir d : ALL_DIRS) {
                if (tile_at(m, step_pos(ppos, d)) != '#') return move_action_str(d);
            }
            return "MOVE_RIGHT";
        }

        auto path = compute_dijkstra(obs, m, false, false, false);
        bool stairs_unlocked = !m.unlocked_stairs.empty();
        bool stairs_locked = !m.locked_stairs.empty();
        bool is_final_floor = (obs.depth >= 3);

        // Bomb clear blocking trapdoor/spike or 1-way bounce pocket
        bool need_bomb_clear_trap = false;
        if (obs.player.bombs > 0 && !tracker.bomb_fuses.count(ppos)) {
            if (!stairs_unlocked && path.dist.size() <= 2) {
                need_bomb_clear_trap = true;
            } else if (stairs_unlocked && !path.dist.count(m.unlocked_stairs[0])) {
                auto fb = compute_dijkstra(obs, m, true, true, false);
                if (fb.dist.count(m.unlocked_stairs[0])) {
                    for (Dir d : ALL_DIRS) {
                        Pos adj = step_pos(ppos, d);
                        auto trit = m.traps.find(adj);
                        if (trit != m.traps.end() && (trit->second.type == "TRAPDOOR" || trit->second.type == "SPIKE")) {
                            need_bomb_clear_trap = true;
                        }
                    }
                }
            }
            if (!has_escape_from_cell(obs, m, ppos)) {
                need_bomb_clear_trap = true;
            }
        }

        if (need_bomb_clear_trap && (obs.player.hp > calc_armor_damage(obs, 4) || obs.player.foods > 0 || invul_now || has_escape_from_cell(obs, m, ppos))) {
            bool trap_nearby = false;
            for (const auto& [tp, trp] : m.traps) {
                if (std::abs(tp.x - ppos.x) <= 1 && std::abs(tp.y - ppos.y) <= 1) trap_nearby = true;
            }
            if (trap_nearby) {
                return "USE_BOMB";
            }
        }

        double min_stairs_dist = 1e9;
        Pos best_stairs{};
        for (Pos sp : m.unlocked_stairs) {
            auto it = path.dist.find(sp);
            if (it != path.dist.end() && it->second < min_stairs_dist) {
                min_stairs_dist = it->second;
                best_stairs = sp;
            }
        }

        // Determine if we are rushing stairs or greedily looting/clearing floor 1/2
        bool rush_stairs = false;
        if (stairs_unlocked) {
            int safety_margin = std::max(45, static_cast<int>(min_stairs_dist * 0.65) + 35);
            if (remaining_beats <= static_cast<int>(min_stairs_dist) + safety_margin) {
                rush_stairs = true;
            } else if (obs.player.hp <= 2 && obs.player.foods == 0) {
                rush_stairs = true;
            } else if (is_final_floor) {
                rush_stairs = false; // On floor 3, grab very close coins (<=6 steps) then descend
            }
        }

        // When NOT rushing stairs on floor 1/2, route around unlocked '>' so we don't exit prematurely!
        PathResult nav_path = (!rush_stairs && !is_final_floor && stairs_unlocked)
            ? compute_dijkstra(obs, m, false, false, true)
            : path;

        Pos goal_pos = ppos;
        bool has_goal = false;
        double best_goal_score = -1e9;

        auto consider_goal = [&](Pos gp, double value, double extra_dist_penalty = 1.0) {
            auto it = nav_path.dist.find(gp);
            if (it == nav_path.dist.end()) return;
            double d = it->second;
            if (d < 0.1) return;
            if (stairs_unlocked && !is_final_floor && !rush_stairs) {
                double dist_from_stairs = std::abs(gp.x - best_stairs.x) + std::abs(gp.y - best_stairs.y);
                if (remaining_beats - (d + dist_from_stairs * 1.2) < 30) return;
            }
            double sc = value - d * extra_dist_penalty;
            if (tracker.has_last_goal && gp == tracker.last_goal_pos) {
                sc += 6.0; // Gentle goal hysteresis: prevent oscillation without forcing cross-map detours
            }
            if (sc > best_goal_score) {
                best_goal_score = sc;
                goal_pos = gp;
                has_goal = true;
            }
        };

        if (obs.player.weapon == "FISTS" || obs.player.weapon_item == "Fists") {
            for (const auto& gi : obs.ground_items) {
                if (gi.kind == "WEAPON") consider_goal(gi.pos, 800.0, 2.0);
            }
        }

        if (stairs_unlocked) {
            double stairs_val = 4.0; // Low fallback on floor 1/2 while looting safely!
            if (rush_stairs) stairs_val = 1000.0;
            else if (is_final_floor) stairs_val = 95.0;
            consider_goal(best_stairs, stairs_val, 1.0);
        }

        bool skip_side_loot_for_boss = (!stairs_unlocked && ((is_final_floor && remaining_beats <= 155) ||
                                        (!is_final_floor && remaining_beats <= 115)));

        if (!rush_stairs && !skip_side_loot_for_boss) {
            for (const auto& gi : obs.ground_items) {
                if (!is_ground_item_worth_taking(obs, gi)) continue;
                double val = 0.0;
                if (gi.kind == "COINS") {
                    val = (gi.amount >= 10) ? 45.0 + std::min(50.0, gi.amount * 0.5) : 26.0;
                    if (is_final_floor && stairs_unlocked) {
                        auto it = nav_path.dist.find(gi.pos);
                        if (it != nav_path.dist.end() && it->second > 6.5) continue;
                        val = (gi.amount >= 10) ? 120.0 : 102.0;
                    }
                } else if (gi.kind == "WEAPON") {
                    int diff = score_weapon(gi.weapon, gi.native_type) - score_weapon(obs.player.weapon, obs.player.weapon_item);
                    val = 36.0 + diff * 1.5;
                } else if (gi.kind == "ARMOR") {
                    val = 65.0;
                } else if (gi.kind == "FOOD") {
                    val = (obs.player.hp < obs.player.max_hp || obs.player.foods == 0) ? 42.0 : 12.0;
                } else if (gi.kind == "BOMB") {
                    val = 38.0;
                } else if (gi.kind == "TORCH") {
                    val = 28.0;
                }
                if (is_final_floor && stairs_unlocked && gi.kind != "COINS") {
                    auto it = nav_path.dist.find(gi.pos);
                    if (it == nav_path.dist.end() || it->second > 5.0) continue;
                }
                consider_goal(gi.pos, val, 1.4);
            }
        }

        if (!rush_stairs && !skip_side_loot_for_boss && !(is_final_floor && stairs_unlocked)) {
            for (const auto& [cpos, ch] : m.chests) {
                if (ch.container_kind == "chest" && !ch.locked) {
                    if (ch.type == "ChestRed" && obs.player.hp <= calc_armor_damage(obs, 2) + 1) continue;
                    consider_goal(cpos, 32.0, 1.4);
                }
            }
            for (const auto& [spos, offer] : m.shop) {
                if (is_shop_worth_buying(obs, offer)) {
                    double val = 55.0;
                    if (offer.kind == "ARMOR") val = 72.0;
                    if (offer.kind == "WEAPON") val = 68.0;
                    consider_goal(spos, val, 1.4);
                }
            }
            // Gold dirt walls!
            for (const auto& [pos, app] : m.appearances) {
                if (app == "DirtWallWithGold" && tile_at(m, pos) == 'd') {
                    consider_goal(pos, 32.0, 1.5);
                }
            }
        }

        if (!stairs_unlocked || !m.bosses.empty()) {
            for (const auto& b : m.bosses) {
                double val = (is_final_floor || stairs_locked) ? 180.0 : 38.0;
                if (!is_final_floor && obs.player.hp <= 3 && obs.player.foods == 0) val = 10.0;
                consider_goal(b.pos, val, 1.3);
            }
        }

        if (!rush_stairs && !(is_final_floor && stairs_unlocked)) {
            for (const auto& [pos, d] : nav_path.dist) {
                if (d < 0.5) continue;
                int unexp = 0;
                for (Dir dir : ALL_DIRS) {
                    if (tile_at(m, step_pos(pos, dir)) == '?') ++unexp;
                }
                if (unexp > 0) {
                    double val = 24.0 + unexp * 3.5;
                    if (!stairs_unlocked) val += 22.0;
                    consider_goal(pos, val, 1.1);
                }
            }
            for (const auto& [epos, e] : m.enemies) {
                if (e.type == "Shopkeeper") continue;
                auto espec = get_enemy_spec(e.type);
                if (skip_side_loot_for_boss && !espec.is_boss && espec.is_known) {
                    continue; // On 1-3, don't chase irrelevant weak mobs far from bosses!
                }
                double val = (!stairs_unlocked && is_final_floor) ? 55.0 : 22.0;
                if (!espec.is_known) val = std::max(val, 68.0);
                if (e.type == "Slime") val += 6.0;
                consider_goal(epos, val, 1.3);
            }
            for (const auto& [mp, kind] : obs.minimap) {
                if (kind == "STAIRS" && !stairs_unlocked && !stairs_locked) {
                    consider_goal(mp, 58.0, 1.1);
                } else if (kind == "CHEST" && !skip_side_loot_for_boss) {
                    consider_goal(mp, 30.0, 1.3);
                } else if (kind == "ITEM" && !skip_side_loot_for_boss) {
                    consider_goal(mp, 28.0, 1.3);
                } else if (kind == "ENEMY" && !skip_side_loot_for_boss) {
                    consider_goal(mp, 24.0, 1.3);
                }
            }
        }

        // If on floor 1/2 no good loot/exploration goals exist, fall back to unlocked stairs
        if (!has_goal && stairs_unlocked) {
            nav_path = path;
            goal_pos = best_stairs;
            has_goal = true;
        }

        if (!has_goal && stairs_unlocked && !path.dist.count(m.unlocked_stairs[0])) {
            auto fb = compute_dijkstra(obs, m, true, true, false);
            for (Pos sp : m.unlocked_stairs) {
                if (fb.first_dir.count(sp)) {
                    nav_path = std::move(fb);
                    goal_pos = sp;
                    has_goal = true;
                    break;
                }
            }
        }

        std::optional<Dir> preferred_dir;
        if (has_goal && nav_path.first_dir.count(goal_pos)) {
            preferred_dir = nav_path.first_dir[goal_pos];
            tracker.has_last_goal = true;
            tracker.last_goal_pos = goal_pos;
        } else {
            tracker.has_last_goal = false;
        }

        struct Candidate {
            std::string action;
            double score = -1e9;
            int worst_dmg = 999;
        };
        std::vector<Candidate> cands;

        bool has_unknown_enemies = false;
        for (const auto& e : obs.enemies) {
            if (!e.falling && !get_enemy_spec(e.type).is_known) {
                has_unknown_enemies = true;
                break;
            }
        }
        bool allow_calculated_risk_vs_unknown = tracker.is_oscillating() ||
            (has_unknown_enemies && (tracker.turns_without_combat_progress >= 4 || remaining_beats <= 55)) ||
            remaining_beats <= 35;
        bool stalled_breakout = (tracker.consecutive_waits >= 5 || tracker.turns_without_new_cell >= 10 || (rush_stairs && remaining_beats <= 40));
        int min_move_worst_dmg = 999;

        for (Dir d : ALL_DIRS) {
            AttackOutcome ao = simulate_move_action(obs, m, d);
            if (!ao.valid_non_miss) continue;
            if (ao.hit_shopkeeper) continue;
            if (ao.hit_translucent && !ao.hit_any) continue;

            auto spec = resolve_weapon(obs.player.weapon, obs.player.weapon_item);
            bool flail_used = (spec.pattern == "flail" && ao.hit_any);

            ThreatResult tr = evaluate_threats(
                obs, m, ao.pre_trap_pos, ao.final_pos,
                ao.killed_enemy_positions, ao.hit_enemy_positions,
                true, invul_now, flail_used, ao.opened_chest
            );

            // Penalize stepping onto a bounce pad that immediately bounces us back to where we started!
            bool bounced_back_to_start = (ao.will_move && ao.pre_trap_pos != ppos && ao.final_pos == ppos);

            if (ao.will_move && !tracker.bomb_fuses.empty()) {
                // Already handled accurately by exact BFS in evaluate_threats!
            }

            min_move_worst_dmg = std::min(min_move_worst_dmg, tr.worst_damage);

            double sc = 0.0;
            // Proactively step off bomb center even at fuse == 3 so side enemies / Flail don't trap us later!
            for (const auto& [bpos, fuse] : tracker.bomb_fuses) {
                if (fuse >= 2 && std::abs(ppos.x - bpos.x) <= 1 && std::abs(ppos.y - bpos.y) <= 1) {
                    if (std::abs(ao.final_pos.x - bpos.x) >= 2 || std::abs(ao.final_pos.y - bpos.y) >= 2) {
                        sc += 140.0;
                    } else if (ao.final_pos != bpos) {
                        sc += 85.0;
                    } else if (ppos == bpos && ao.final_pos == bpos) {
                        sc -= 120.0;
                    }
                }
            }
            // Side-step Minotaur CHARGE lines to crash it into a wall and stun it for 2 free beats!
            for (const auto& e : obs.enemies) {
                if ((e.type == "Minotaur" || e.type == "Minotaur2") && e.telegraph == "CHARGE") {
                    auto fd = parse_dir(e.facing);
                    if (fd.has_value()) {
                        bool vert_charge = (*fd == Dir::UP || *fd == Dir::DOWN);
                        bool was_on_axis = vert_charge ? (ppos.x == e.pos.x) : (ppos.y == e.pos.y);
                        bool now_on_axis = vert_charge ? (ao.final_pos.x == e.pos.x) : (ao.final_pos.y == e.pos.y);
                        if (was_on_axis && !now_on_axis && !ao.hit_any) sc += 200.0;
                        else if (now_on_axis && !ao.hit_any) sc -= 220.0;
                    }
                }
            }
            if (bounced_back_to_start) {
                sc -= 1500.0;
            }
            if (tr.worst_damage >= obs.player.hp) {
                sc -= 100000.0 + tr.worst_damage * 100.0;
            } else if (tr.worst_damage > 0) {
                if (allow_calculated_risk_vs_unknown && tr.worst_damage == tr.unknown_risk_damage) {
                    sc -= 20.0 * tr.worst_damage;
                } else if (ao.hit_any && ao.hits_unknown && tr.worst_damage == tr.unknown_risk_damage &&
                           obs.player.hp >= tr.unknown_risk_damage + 3) {
                    sc -= 140.0 * tr.worst_damage;
                } else if (stalled_breakout && !tr.trap_hazard && !tr.self_bomb_hit && !tr.imminent_signal_hit &&
                           !tr.monkey_grab_risk &&
                           (tr.worst_damage <= 2 || (ao.hit_any && tr.worst_damage <= 3 && obs.player.hp >= 5)) &&
                           obs.player.hp - tr.worst_damage >= 2) {
                    sc -= 60.0 * tr.worst_damage; // Break WAIT/stall loops against stuck Slime3 or weak blockers!
                } else {
                    sc -= 1200.0 * tr.worst_damage;
                }
            }
            if (ao.broke_shield) sc += 80.0;
            if (ao.hits_unknown) sc += 55.0;
            if (tr.monkey_grab_risk) sc -= 3500.0;
            if (tr.trap_hazard) sc -= 5000.0;
            if (tr.imminent_signal_hit) sc -= 4000.0;
            if (tr.forming_signal_step) sc -= 80.0;

            for (Pos kp : ao.killed_enemy_positions) {
                auto eit = m.enemies.find(kp);
                double bonus = 120.0;
                if (eit != m.enemies.end()) {
                    auto espec = get_enemy_spec(eit->second.type);
                    bonus += espec.gold * 3.0;
                    if (espec.is_boss) bonus += 250.0;
                }
                sc += bonus;
            }
            for (Pos hp_pos : ao.hit_enemy_positions) {
                if (std::find(ao.killed_enemy_positions.begin(), ao.killed_enemy_positions.end(), hp_pos) == ao.killed_enemy_positions.end()) {
                    sc += 65.0;
                    auto eit = m.enemies.find(hp_pos);
                    if (eit != m.enemies.end() && get_enemy_spec(eit->second.type).is_boss) {
                        sc += 40.0;
                    }
                }
            }

            if (tile_at(m, ao.final_pos) == '>') {
                if (rush_stairs || !has_goal || goal_pos == ao.final_pos) {
                    sc += 5000.0;
                } else {
                    sc -= 800.0; // Don't accidentally exit early on floor 1/2 while still looting!
                }
            }

            if (ao.will_move) {
                auto gi_it = m.items.find(ao.final_pos);
                if (gi_it != m.items.end() && is_ground_item_worth_taking(obs, gi_it->second)) {
                    sc += (gi_it->second.kind == "COINS") ? 65.0 : 85.0;
                }
                auto sh_it = m.shop.find(ao.final_pos);
                if (sh_it != m.shop.end()) {
                    if (is_shop_worth_buying(obs, sh_it->second)) sc += 90.0;
                    else sc -= 5000.0;
                }
            }

            if (ao.opened_chest) sc += ao.hit_mimic_first_strike ? 15.0 : 45.0;
            if (ao.opened_door) sc += 12.0;
            if (ao.dug_wall) {
                auto ait = m.appearances.find(step_pos(ppos, d));
                if (ait != m.appearances.end() && ait->second == "DirtWallWithGold") sc += 45.0;
                else sc += 4.0;
            }

            if (ao.will_move) {
                char ft = tile_at(m, ao.final_pos);
                if (is_water_tile(ft)) {
                    bool enemy_near_water = false;
                    for (const auto& e : obs.enemies) {
                        if (e.falling || e.type == "Shopkeeper" || e.type == "Slime" || e.type == "VariantA") continue;
                        if (manhattan(ao.final_pos, e.pos) <= 2) {
                            enemy_near_water = true;
                            break;
                        }
                    }
                    sc -= enemy_near_water ? 900.0 : 28.0;
                }
                if (ft == 'f') sc -= 18.0;
            }

            if (preferred_dir.has_value() && d == *preferred_dir) {
                sc += 55.0;
            } else if (has_goal && ao.will_move) {
                int before_d = manhattan(ppos, goal_pos);
                int after_d = manhattan(ao.final_pos, goal_pos);
                sc += (before_d - after_d) * 8.0;
            }

            if (ao.will_move) {
                int visits = std::min(4, tracker.count_recent_visits(ao.final_pos));
                sc -= visits * 4.0;
                int newly_vis = 0;
                for (Dir nd : ALL_DIRS) {
                    if (tile_at(m, step_pos(ao.final_pos, nd)) == '?') ++newly_vis;
                }
                sc += newly_vis * 2.0;
                if (!obs.enemies.empty()) {
                    int open_n = 0;
                    bool close_heavy_threat = false;
                    bool nearby_red_dragon = false;
                    for (const auto& e : obs.enemies) {
                        if (e.falling || e.type == "Shopkeeper") continue;
                        int d_e = manhattan(ao.final_pos, e.pos);
                        auto espec = get_enemy_spec(e.type);
                        if (d_e <= 4 && !tracker.is_confirmed_on_cooldown(e) &&
                            (espec.damage >= 3 || espec.is_boss || !espec.is_known)) {
                            close_heavy_threat = true;
                        }
                        if (d_e <= 5 && e.type == "Dragon2") nearby_red_dragon = true;
                    }
                    for (Dir nd : ALL_DIRS) {
                        Pos npos = step_pos(ao.final_pos, nd);
                        char nt = tile_at(m, npos);
                        auto ntr = m.traps.find(npos);
                        bool bad_tr = (ntr != m.traps.end() && (ntr->second.type == "TRAPDOOR" || ntr->second.type == "SPIKE"));
                        if (is_walkable_tile(nt) && !m.chests.count(npos) && !bad_tr) {
                            ++open_n;
                        }
                    }
                    sc += open_n * 3.5;
                    if (close_heavy_threat && !ao.hit_any && open_n <= 1) {
                        sc -= 220.0; // Never enter 1-exit dead-ends near dangerous enemies!
                    }
                    if (nearby_red_dragon && !ao.hit_any) {
                        int vert_open = 0;
                        for (Dir vd : {Dir::UP, Dir::DOWN}) {
                            Pos vp = step_pos(ao.final_pos, vd);
                            if (is_walkable_tile(tile_at(m, vp)) && !m.chests.count(vp)) ++vert_open;
                        }
                        if (vert_open == 0) sc -= 55.0;
                        else sc += 45.0;
                    }
                }
            }

            if (!obs.player.throw_prepared) {
                cands.push_back({move_action_str(d), sc, tr.worst_damage});
            }
        }

        if (obs.player.throw_prepared) {
            ThreatResult tr = evaluate_threats(obs, m, ppos, ppos, {}, {}, false, invul_now, false);
            double sc = (tr.worst_damage >= obs.player.hp) ? -100000.0 : (tr.worst_damage > 0 ? -1200.0 * tr.worst_damage : 15.0);
            cands.push_back({"PREPARE_THROW", sc, tr.worst_damage});
        }

        // Only throw weapon at bosses or dangerous unknown enemies (never waste disarming self on weak standard mobs!)
        auto wspec = resolve_weapon(obs.player.weapon, obs.player.weapon_item);
        if (wspec.throwable && obs.player.weapon_damage() > 0) {
            for (Dir d : ALL_DIRS) {
                std::vector<Pos> hit_e;
                std::vector<Pos> kill_e;
                Pos land = ppos;
                bool is_dagger = (obs.player.weapon == "SHORT_BLADE" || obs.player.weapon == "HEAVY_BLADE");
                bool hit_shop = false;
                int max_steps = is_dagger ? 5 : 4;
                for (int step = 1; step <= max_steps; ++step) {
                    Pos cp = step_pos(ppos, d, step);
                    char ct = tile_at(m, cp);
                    if (!is_walkable_tile(ct)) break;
                    auto cit = m.chests.find(cp);
                    if (cit != m.chests.end() && cit->second.container_kind != "crate") break;
                    land = cp;
                    auto eit = m.enemies.find(cp);
                    if (eit != m.enemies.end()) {
                        if (eit->second.type == "Shopkeeper") {
                            hit_shop = true;
                            if (!is_dagger) break;
                        } else if (!eit->second.translucent) {
                            hit_e.push_back(cp);
                            int ehp = (eit->second.hp > 0) ? eit->second.hp : get_enemy_spec(eit->second.type).default_hp;
                            if (obs.player.weapon_damage() >= ehp && !eit->second.shield) kill_e.push_back(cp);
                            if (!is_dagger) break;
                        }
                    }
                }
                if (hit_e.empty() || hit_shop) continue;
                if (m.shop.count(land)) continue;
                if (!is_dagger && land == ppos) continue;
                if (is_water_tile(tile_at(m, land))) continue;
                if (m.traps.count(land)) continue;

                bool path_clear = true;
                for (int s = 1; s <= manhattan(ppos, land); ++s) {
                    Pos cp = step_pos(ppos, d, s);
                    if (m.enemies.count(cp) && std::find(kill_e.begin(), kill_e.end(), cp) == kill_e.end()) {
                        path_clear = false;
                        break;
                    }
                }
                if (!path_clear) continue;

                bool worthwhile = false;
                for (Pos kp : kill_e) {
                    auto eit = m.enemies.find(kp);
                    if (eit != m.enemies.end()) {
                        auto espec = get_enemy_spec(eit->second.type);
                        if (espec.is_boss || !espec.is_known) worthwhile = true;
                    }
                }
                if (!worthwhile) continue;

                ThreatResult tr = evaluate_threats(obs, m, ppos, ppos, kill_e, hit_e, true, invul_now, false);
                double sc = 0.0;
                if (tr.worst_damage >= obs.player.hp) sc -= 100000.0;
                else if (tr.worst_damage > 0) sc -= 1200.0 * tr.worst_damage;
                sc += 110.0 * kill_e.size() - 40.0 - manhattan(ppos, land) * 5.0;
                cands.push_back({throw_action_str(d), sc, tr.worst_damage});
            }
        }

        if (obs.player.foods > 0 && !obs.player.food.empty()) {
            ThreatResult tr_no_invul = evaluate_threats(obs, m, ppos, ppos, {}, {}, false, false, false);
            int heal_amt = food_heal(obs.player.food);
            bool in_bomb_blast = false;
            for (const auto& [bpos, fuse] : tracker.bomb_fuses) {
                if (std::abs(ppos.x - bpos.x) <= 1 && std::abs(ppos.y - bpos.y) <= 1) in_bomb_blast = true;
            }
            bool need_heal = (obs.player.hp <= obs.player.max_hp - heal_amt) && tr_no_invul.worst_damage == 0 && !in_bomb_blast;
            bool truly_no_safe_move = (min_move_worst_dmg > 0);
            bool emergency_save = truly_no_safe_move && ((tr_no_invul.worst_damage >= obs.player.hp) || (obs.player.hp <= 3 && tr_no_invul.worst_damage >= 2));
            if (need_heal || emergency_save) {
                double sc = emergency_save ? 1500.0 : 120.0;
                cands.push_back({"USE_FOOD", sc, 0});
            }
        }

        if (obs.player.bombs > 0 && !tracker.bomb_fuses.count(ppos)) {
            int enemy_value = 0;
            bool hits_shop = false;
            for (const auto& [spos, _] : m.shop) {
                if (std::abs(spos.x - ppos.x) <= 1 && std::abs(spos.y - ppos.y) <= 1) hits_shop = true;
            }
            for (const auto& e : obs.enemies) {
                if (e.falling || e.type == "Shopkeeper") continue;
                int dx = std::abs(e.pos.x - ppos.x);
                int dy = std::abs(e.pos.y - ppos.y);
                auto espec = get_enemy_spec(e.type);
                if (dx <= 1 && dy <= 1) {
                    if (espec.is_boss) enemy_value += 160;
                    else if (!espec.is_known || espec.damage >= 3) enemy_value += 80;
                    else enemy_value += 25;
                } else if (dx <= 2 && dy <= 2 && (espec.is_boss || !espec.is_known)) {
                    enemy_value += 95;
                }
            }
            if (!hits_shop && enemy_value >= 120) {
                // Verify player has a 2-step dry escape path OUT of the 3x3 blast radius!
                bool has_escape = false;
                for (Dir d1 : ALL_DIRS) {
                    Pos p1 = step_pos(ppos, d1);
                    char t1 = tile_at(m, p1);
                    if (!is_walkable_tile(t1) || is_water_tile(t1) || m.chests.count(p1) || m.enemies.count(p1) || m.traps.count(p1)) continue;
                    for (Dir d2 : ALL_DIRS) {
                        Pos p2 = step_pos(p1, d2);
                        char t2 = tile_at(m, p2);
                        if (std::abs(p2.x - ppos.x) >= 2 || std::abs(p2.y - ppos.y) >= 2) {
                            if (is_walkable_tile(t2) && !is_water_tile(t2) && !m.chests.count(p2) && !m.enemies.count(p2) && !m.traps.count(p2)) {
                                has_escape = true;
                                break;
                            }
                        }
                    }
                    if (has_escape) break;
                }
                if (has_escape) {
                    ThreatResult tr = evaluate_threats(obs, m, ppos, ppos, {}, {}, false, invul_now, false);
                    double sc = enemy_value - 45.0;
                    if (tr.worst_damage >= obs.player.hp) sc -= 100000.0;
                    else if (tr.worst_damage > 0) sc -= 1200.0 * tr.worst_damage;
                    cands.push_back({"USE_BOMB", sc, tr.worst_damage});
                }
            }
        }

        {
            ThreatResult tr = evaluate_threats(obs, m, ppos, ppos, {}, {}, false, invul_now, false);
            double sc = (obs.player.multiplier == 1) ? -4.0 : -15.0;
            if (tracker.consecutive_waits >= 2) sc -= 20.0 * tracker.consecutive_waits;
            if (tr.worst_damage >= obs.player.hp) sc -= 100000.0 + tr.worst_damage * 100.0;
            else if (tr.worst_damage > 0) sc -= 1200.0 * tr.worst_damage;
            if (tr.monkey_grab_risk) sc -= 3500.0;
            if (tr.imminent_signal_hit) sc -= 4000.0;
            if (tr.forming_signal_step) sc -= 80.0;

            for (const auto& e : obs.enemies) {
                if (e.falling || e.type == "Shopkeeper" || e.type == "Slime" || e.type == "VariantA") continue;
                int md = manhattan(ppos, e.pos);
                auto espec = get_enemy_spec(e.type);
                if (!espec.is_known && tracker.turns_without_combat_progress >= 4) continue;
                if (md == 2 && tr.worst_damage == 0 && !tracker.is_confirmed_on_cooldown(e)) {
                    sc += 18.0;
                }
            }
            cands.push_back({"WAIT", sc, tr.worst_damage});
        }

        if (cands.empty()) return "WAIT";
        auto best = std::max_element(cands.begin(), cands.end(), [](const Candidate& a, const Candidate& b) {
            return a.score < b.score;
        });
        return best->action;
    }
};

} // namespace pv
