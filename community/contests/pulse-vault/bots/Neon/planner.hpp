#pragma once
#include "combat.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <unordered_map>
#include <vector>

namespace pv {

struct PathMap {
    std::unordered_map<Pos, double, PosHash> dist;
    std::unordered_map<Pos, Dir, PosHash> first_dir;
};

// Single-source Dijkstra from player.pos over known map (optimized with O(1) cell lookup tables)
inline PathMap compute_dijkstra(const WorldState& w, bool allow_dig = true, bool avoid_enemies = true,
                                bool allow_unwanted_shop = false, bool allow_downgrade = false,
                                bool allow_traps = false) {
    PathMap pm;
    size_t est_sz = w.tiles.size() + 32;
    pm.dist.reserve(est_sz);
    pm.first_dir.reserve(est_sz);

    // Precompute O(1) lookup tables once per beat instead of linear scans inside Dijkstra!
    std::unordered_map<Pos, int, PosHash> enemy_at_cell;
    enemy_at_cell.reserve(w.enemies.size() * 2 + 8);
    for (size_t i = 0; i < w.enemies.size(); ++i) {
        if (!w.enemies[i].falling) enemy_at_cell.emplace(w.enemies[i].pos, static_cast<int>(i));
    }
    std::unordered_set<Pos, PosHash> downgrade_cells;
    if (!allow_downgrade && !w.ground_items.empty()) {
        downgrade_cells.reserve(w.ground_items.size() * 2 + 4);
        for (const auto& gi : w.ground_items) {
            if (gi.kind != "COINS" && is_ground_item_downgrade(w, gi)) downgrade_cells.insert(gi.pos);
        }
    }
    std::unordered_set<Pos, PosHash> bomb_danger_cells;
    for (const auto& b : w.tracked_bombs) {
        if (b.fuse <= 2) {
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    bomb_danger_cells.insert({b.pos.x + dx, b.pos.y + dy});
        }
    }
    bool has_bounce_traps = false;
    for (const auto& [tp, tr] : w.traps) {
        if (tr.type.rfind("BOUNCE_", 0) == 0) { has_bounce_traps = true; break; }
    }

    using Node = std::pair<double, Pos>;
    auto cmp = [](const Node& a, const Node& b) { return a.first > b.first; };
    std::priority_queue<Node, std::vector<Node>, decltype(cmp)> pq(cmp);

    Pos start = w.player.pos;
    pm.dist[start] = 0.0;
    pm.first_dir[start] = DIR_NONE;
    pq.push({0.0, start});

    int dig_p = w.player.dig_power();

    while (!pq.empty()) {
        auto [d, cur] = pq.top();
        pq.pop();
        auto dit = pm.dist.find(cur);
        if (dit == pm.dist.end() || d > dit->second + 1e-9) continue;
        if (d > 140.0) continue;

        Dir fdir = pm.first_dir[cur];

        for (int dir = 0; dir < 4; ++dir) {
            Pos nxt{cur.x + DX[dir], cur.y + DY[dir]};
            auto tit = w.tiles.find(nxt);
            if (tit == w.tiles.end() || tit->second.tile == '?') continue;
            char t = tit->second.tile;

            double step_cost = 1.0;
            bool passable = false;

            if (is_walkable_tile(t)) {
                passable = true;
                if (is_water_tile(t)) step_cost = 2.4;
                else if (t == 'f') step_cost = 2.5; // Hot coals caution
            } else if (t == '+' || t == '=') {
                passable = true;
                step_cost = 2.0;
            } else if (allow_dig && dig_p >= tile_dig_req(t)) {
                passable = true;
                step_cost = (tit->second.appearance == "DirtWallWithGold") ? 1.5 : 2.1;
            }
            if (!passable) continue;

            // Traps
            if (!w.traps.empty()) {
                if (const TrapObs* tr = w.trap_at(nxt)) {
                    if (tr->type == "TRAPDOOR" || tr->type == "SPIKE") {
                        if (!allow_traps) continue;
                        step_cost += 60.0;
                    } else if (tr->type == "TRAVEL_RUNE") {
                        step_cost += 25.0;
                    } else if (tr->type == "BOMB_TRAP") {
                        step_cost += 8.0;
                    } else if (tr->type.rfind("BOUNCE_", 0) == 0) {
                        Pos bv = parse_bounce_vec(tr->direction, tr->type);
                        if (bv.x != 0 || bv.y != 0) {
                            Pos bl{nxt.x + bv.x, nxt.y + bv.y};
                            if (bl == cur) continue;
                            if (is_walkable_tile(w.tile_at(bl))) {
                                nxt = bl;
                                step_cost += 0.3;
                                if (const TrapObs* tr2 = w.trap_at(nxt)) {
                                    if ((tr2->type == "TRAPDOOR" || tr2->type == "SPIKE") && !allow_traps) continue;
                                }
                            } else {
                                step_cost += 0.5;
                            }
                        } else {
                            step_cost += 12.0;
                        }
                    }
                }
            }

            // Never path into a one-way bounce-pad cage! (Only check when bounce traps exist on floor)
            if (has_bounce_traps && nxt != start && is_walkable_tile(w.tile_at(nxt)) && is_trapped_by_bounce_pads(w, nxt)) {
                continue;
            }

            // Chests / crates
            if (!w.remembered_chests.empty() || !w.chests.empty()) {
                if (const ChestObs* ch = w.chest_at(nxt)) {
                    if (ch->container_kind == "crate") step_cost += 9.0;
                    else if (ch->suspected_mimic) step_cost += 16.0;
                    else step_cost += 1.5;
                }
            }

            // Shop stock avoidance unless we want to buy it
            if (!w.remembered_stock.empty() || !w.shop_stock.empty()) {
                if (const ShopStockObs* st = w.stock_at(nxt)) {
                    if (!should_buy_stock(w, *st)) {
                        if (st->price > w.player.coins || st->currency != "gold") continue;
                        if (!allow_unwanted_shop) step_cost += 40.0;
                    }
                }
            }

            // Avoid stepping on downgrade ground items
            if (!downgrade_cells.empty() && downgrade_cells.count(nxt)) {
                step_cost += 18.0;
            }

            // Active bombs avoidance
            if (!bomb_danger_cells.empty() && bomb_danger_cells.count(nxt)) {
                step_cost += 20.0;
            }

            // Solid enemies (O(1) lookup!)
            auto eit = enemy_at_cell.find(nxt);
            if (eit != enemy_at_cell.end()) {
                const auto& en = w.enemies[eit->second];
                if (en.type == "Shopkeeper") continue;
                if (avoid_enemies) {
                    if (en.type == "Slime" || en.type == "VariantA" || (en.headless && en.beats_seen_stationary >= 1)) step_cost += 1.2;
                    else step_cost += 4.5 + en.est_hp * 1.5;
                }
            }

            double nd = d + step_cost;
            auto it = pm.dist.find(nxt);
            if (it == pm.dist.end() || nd < it->second - 1e-9) {
                pm.dist[nxt] = nd;
                pm.first_dir[nxt] = (fdir == DIR_NONE) ? static_cast<Dir>(dir) : fdir;
                pq.push({nd, nxt});
            }
        }
    }
    return pm;
}

// Reverse Dijkstra to target cell (consistent with forward costs, O(1) lookups!)
inline std::unordered_map<Pos, double, PosHash> compute_dist_to_target(const WorldState& w, Pos target) {
    std::unordered_map<Pos, double, PosHash> dist;
    dist.reserve(w.tiles.size() + 32);
    std::unordered_set<Pos, PosHash> shopkeeper_cells;
    for (const auto& e : w.enemies) {
        if (!e.falling && e.type == "Shopkeeper") shopkeeper_cells.insert(e.pos);
    }
    bool has_bounce_traps = false;
    for (const auto& [tp, tr] : w.traps) {
        if (tr.type.rfind("BOUNCE_", 0) == 0) { has_bounce_traps = true; break; }
    }

    using Node = std::pair<double, Pos>;
    auto cmp = [](const Node& a, const Node& b) { return a.first > b.first; };
    std::priority_queue<Node, std::vector<Node>, decltype(cmp)> pq(cmp);
    dist[target] = 0.0;
    pq.push({0.0, target});
    int dig_p = w.player.dig_power();

    while (!pq.empty()) {
        auto [d, cur] = pq.top();
        pq.pop();
        if (d > dist[cur] + 1e-9 || d > 95.0) continue;
        for (int dir = 0; dir < 4; ++dir) {
            Pos prev{cur.x + DX[dir], cur.y + DY[dir]};
            auto tit = w.tiles.find(prev);
            if (tit == w.tiles.end() || tit->second.tile == '?') continue;
            char t = tit->second.tile;
            double c = 1.0;
            if (is_walkable_tile(t)) {
                if (is_water_tile(t)) c = 2.4;
                else if (t == 'f') c = 2.5;
            } else if (t == '+' || t == '=') {
                c = 2.0;
            } else if (dig_p >= tile_dig_req(t)) {
                c = 2.1;
            } else {
                continue;
            }
            if (!w.traps.empty()) {
                if (const TrapObs* tr = w.trap_at(prev)) {
                    if (tr->type == "TRAPDOOR" || tr->type == "SPIKE") continue;
                    if (tr->type == "BOMB_TRAP") c += 6.0;
                    if (tr->type.rfind("BOUNCE_", 0) == 0) {
                        Pos bv = parse_bounce_vec(tr->direction, tr->type);
                        if (prev.x + bv.x != cur.x || prev.y + bv.y != cur.y) continue;
                    }
                }
            }
            if (has_bounce_traps && prev != w.player.pos && is_walkable_tile(t) && is_trapped_by_bounce_pads(w, prev)) continue;
            if (!w.remembered_stock.empty() || !w.shop_stock.empty()) {
                if (const ShopStockObs* st = w.stock_at(prev)) {
                    if (!should_buy_stock(w, *st)) {
                        if (st->price > w.player.coins || st->currency != "gold") continue;
                        c += 30.0;
                    }
                }
            }
            if (!shopkeeper_cells.empty() && shopkeeper_cells.count(prev)) continue;
            double nd = d + c;
            auto it = dist.find(prev);
            if (it == dist.end() || nd < it->second - 1e-9) {
                dist[prev] = nd;
                pq.push({nd, prev});
            }
        }
    }
    return dist;
}

class BotPlanner {
public:
    std::string decide(WorldState& w) {
        const auto& p = w.player;

        // 0. Already on unlocked stairs '>'
        if (w.tile_at(p.pos) == '>') {
            return "USE_STAIRS";
        }

        // 1. Grabbed by monkey -> struggle!
        if (p.grabbed) {
            return "MOVE_RIGHT";
        }

        // 2. Build all candidate actions
        std::vector<std::string> candidates = {
            "MOVE_UP", "MOVE_DOWN", "MOVE_LEFT", "MOVE_RIGHT", "WAIT"
        };
        if (!p.food.empty()) candidates.push_back("USE_FOOD");
        if (p.bombs > 0) candidates.push_back("USE_BOMB");
        if (weapon_is_throwable(p.weapon)) {
            candidates.push_back("THROW_UP");
            candidates.push_back("THROW_DOWN");
            candidates.push_back("THROW_LEFT");
            candidates.push_back("THROW_RIGHT");
        }

        std::vector<ActionOutcome> outcomes;
        outcomes.reserve(candidates.size());
        for (const auto& act_name : candidates) {
            ActionOutcome ao = simulate_action(w, act_name);
            if (!ao.valid) continue;
            evaluate_action_danger(w, ao);
            outcomes.push_back(std::move(ao));
        }

        if (outcomes.empty()) return "WAIT";

        // 3. Locate unlocked '>' or locked '<' stairs
        std::optional<Pos> unlocked_stairs;
        std::optional<Pos> locked_stairs;
        for (const auto& [pos, ti] : w.tiles) {
            if (ti.tile == '>') unlocked_stairs = pos;
            else if (ti.tile == '<') locked_stairs = pos;
        }
        if (!unlocked_stairs && !locked_stairs) {
            for (const auto& [pos, kind] : w.minimap) {
                if (kind == "STAIRS") locked_stairs = pos;
            }
        }

        // 4. Shortest path map
        PathMap pm = compute_dijkstra(w, true, true, false, false, false);
        auto get_dist = [&](Pos target) -> double {
            auto it = pm.dist.find(target);
            return it == pm.dist.end() ? 1e9 : it->second;
        };

        // Check if we need to blast a blocking TRAPDOOR / SPIKE (e.g., trapdoor scenario or trapped corridor!)
        bool need_trap_blast = false;
        std::optional<Pos> trap_to_blast;
        if (unlocked_stairs && get_dist(*unlocked_stairs) >= 1e8) {
            PathMap pm_traps = compute_dijkstra(w, true, false, true, true, true);
            if (pm_traps.dist.count(*unlocked_stairs)) {
                // Find closest TRAPDOOR or SPIKE between us and stairs
                double best_td = 1e9;
                for (const auto& [tpos, tr] : w.traps) {
                    if (tr.type == "TRAPDOOR" || tr.type == "SPIKE") {
                        int md = manhattan(p.pos, tpos);
                        if (md < best_td) {
                            best_td = md;
                            trap_to_blast = tpos;
                        }
                    }
                }
                if (trap_to_blast) need_trap_blast = true;
            }
        }
        bool trapped_in_bounce_cage = is_trapped_by_bounce_pads(w, p.pos);
        bool bomb_active_on_self = false;
        for (const auto& b : w.tracked_bombs) {
            if (chebyshev(b.pos, p.pos) <= 1) bomb_active_on_self = true;
        }

        // Time budget
        int rem = w.remaining_beats();
        double stairs_dist = 1e9;
        if (unlocked_stairs) stairs_dist = get_dist(*unlocked_stairs);
        else if (locked_stairs) stairs_dist = get_dist(*locked_stairs);
        bool time_critical = (rem <= 32) || (stairs_dist < 1e8 && rem <= stairs_dist + 22);
        bool time_hurry = (rem <= 65) || (stairs_dist < 1e8 && rem <= stairs_dist + 48);

        // Count nearby threats (within manhattan <= 3 for combat tactics)
        int close_hostiles = 0;
        int mid_hostiles = 0;
        for (const auto& e : w.enemies) {
            if (!e.falling && e.type != "Shopkeeper" && e.type != "Slime" && e.type != "VariantA" &&
                !(e.headless && e.beats_seen_stationary >= 1)) {
                int md = manhattan(e.pos, p.pos);
                if (md <= 3) close_hostiles++;
                if (md <= 5) mid_hostiles++;
            }
        }

        // If stalled for >= 5 consecutive turns on the same goal, blacklist that goal for 25 beats!
        if (w.stall_counter >= 5 && w.last_goal_pos && w.last_goal_tag != "unlocked_stairs" &&
            w.last_goal_tag != "recover_weapon" && w.last_goal_tag != "recover_weapon_mem") {
            w.goal_blacklist_until[*w.last_goal_pos] = w.beat + 25;
            w.last_goal_pos.reset();
            w.last_goal_tag.clear();
            w.stall_counter = 0;
        }
        auto is_blacklisted = [&](Pos gpos) -> bool {
            auto bit = w.goal_blacklist_until.find(gpos);
            return bit != w.goal_blacklist_until.end() && w.beat < bit->second;
        };

        // 5. Build strategic goals
        struct Goal {
            Pos pos{0, 0};
            double priority = -1e9;
            std::string tag;
            bool is_combat = false;
        };
        std::vector<Goal> goals;

        // 5a. Recover weapon if FISTS!
        if (p.weapon == "FISTS") {
            for (const auto& gi : w.ground_items) {
                if (gi.kind == "WEAPON") {
                    double d = get_dist(gi.pos);
                    if (d < 1e8) goals.push_back({gi.pos, 5200.0 - d * 12.0, "recover_weapon", false});
                }
            }
            for (const auto& [pos, gi] : w.remembered_items) {
                if (gi.kind == "WEAPON") {
                    double d = get_dist(pos);
                    if (d < 1e8) goals.push_back({pos, 5000.0 - d * 12.0, "recover_weapon_mem", false});
                }
            }
            if (w.thrown_weapon_hint) {
                double d = get_dist(*w.thrown_weapon_hint);
                if (d < 1e8) goals.push_back({*w.thrown_weapon_hint, 4800.0 - d * 12.0, "recover_weapon_hint", false});
            }
        }

        // 5b. Approach blocking trapdoor to blast it
        if (need_trap_blast && trap_to_blast && p.bombs > 0 && !bomb_active_on_self) {
            if (chebyshev(p.pos, *trap_to_blast) > 1) {
                for (int dir = 0; dir < 4; ++dir) {
                    Pos adj{trap_to_blast->x + DX[dir], trap_to_blast->y + DY[dir]};
                    double d = get_dist(adj);
                    if (d < 1e8) {
                        goals.push_back({adj, 2200.0 - d * 8.0, "approach_blast_trap", false});
                    }
                }
            }
        }

        // 5c. Unlocked stairs '>'
        if (unlocked_stairs) {
            double d = get_dist(*unlocked_stairs);
            if (d < 1e8) {
                double prio = 290.0 - d * 2.5;
                if (w.depth == 3) prio = 680.0 - d * 3.0;
                if (time_hurry) prio += 450.0;
                if (time_critical) prio += 3500.0;
                if (p.hp <= 2 && p.food.empty()) prio += 480.0;
                goals.push_back({*unlocked_stairs, prio, "unlocked_stairs", false});
            }
        }

        // 5d. Bosses & enemies
        for (const auto& e : w.enemies) {
            if (e.falling || e.type == "Shopkeeper") continue;
            EnemySpec sp = get_known_enemy_spec(e.type);
            double d = get_dist(e.pos);
            if (d >= 1e8) {
                // Might be adjacent to reachable cell
                double best_adj = 1e9;
                for (int dir = 0; dir < 4; ++dir) {
                    best_adj = std::min(best_adj, get_dist({e.pos.x + DX[dir], e.pos.y + DY[dir]}) + 1.0);
                }
                d = best_adj;
            }
            if (d >= 1e8) continue;

            bool near_locked_guard = (!unlocked_stairs && locked_stairs && manhattan(e.pos, *locked_stairs) <= 10);
            if (sp.is_boss || w.penalty_room_active || (!sp.known && !unlocked_stairs) || near_locked_guard) {
                double prio = (w.penalty_room_active ? 850.0 : (unlocked_stairs ? 110.0 : 560.0)) - d * 5.0;
                if (!sp.is_boss && !w.penalty_room_active) {
                    prio -= (!sp.known ? 20.0 : 90.0); // Unknown enemy could be an unseen guardian boss!
                }
                if (p.weapon == "FISTS") prio -= 800.0;
                goals.push_back({e.pos, prio, "boss", true});
            } else if (!time_critical && p.weapon != "FISTS") {
                if (e.type == "PracticeWeaver") continue; // Don't chase PracticeWeaver!
                double gold_val = sp.base_gold * p.multiplier;
                double prio = 145.0 + gold_val * 12.0 - d * 8.0;
                if (e.type == "Slime") prio += 65.0; // Free 0-risk gold & multiplier!
                if (e.type == "VariantA") prio += 75.0; // Easy 1-HP kill that stops annoying ground signals + drops gold!
                if (e.headless && e.beats_seen_stationary >= 1) prio += 130.0; // Stuck headless skeleton = free 1-HP gold & potential lock guard!
                if (e.type == "Slime2" && d <= 5.0) {
                    // Target left/right side of Slime2 for 100% safe kill!
                    Pos side_l{e.pos.x - 1, e.pos.y};
                    Pos side_r{e.pos.x + 1, e.pos.y};
                    double dl = get_dist(side_l), dr = get_dist(side_r);
                    if (dl < 1e8 || dr < 1e8) {
                        Pos best_s = (dl <= dr) ? side_l : side_r;
                        double ds = std::min(dl, dr);
                        if (w.depth < 3 || !unlocked_stairs) {
                            goals.push_back({best_s, 175.0 + gold_val * 10.0 - ds * 7.0, "flank_slime2", true});
                        }
                    }
                }
                if (w.depth == 3 && unlocked_stairs) prio -= 400.0;
                if (p.hp <= 2 && p.food.empty() && e.type != "Slime") prio -= 260.0;
                bool finish_wounded = (!unlocked_stairs && (e.headless || e.est_hp < e.est_max_hp));
                if (d <= 8.0 || finish_wounded) {
                    goals.push_back({e.pos, finish_wounded ? std::max(prio, 320.0 - d * 4.0) : prio, "enemy", true});
                }
            }
        }

        // 5d2. Remembered bosses / unseen enemies / remaining guards briefly occluded behind pillars!
        if (!unlocked_stairs && p.weapon != "FISTS") {
            for (const auto& te : w.tracked_enemies) {
                if (te.last_seen_beat == w.beat) continue; // Already handled in visible enemies
                if (te.type == "Shopkeeper" || te.type == "Slime") continue;
                EnemySpec sp = get_known_enemy_spec(te.type);
                bool important = sp.is_boss || !sp.known || w.penalty_room_active ||
                                 (te.est_hp < te.est_max_hp) ||
                                 (locked_stairs && manhattan(te.pos, *locked_stairs) <= 12);
                if (!important) continue;
                double d = get_dist(te.pos);
                if (d < 1e8) {
                    goals.push_back({te.pos, 470.0 - d * 5.0, "occluded_guard", true});
                }
            }
        }

        // 5e. Ground items & coins (always scoop nearby safe boss coin drops BEFORE exiting stairs!)
        bool safe_to_scoop = (!time_critical && rem > stairs_dist + 24 && close_hostiles == 0 && p.hp >= 3);
        bool high_value_coins_nearby = false;
        for (const auto& [pos, gi] : w.remembered_items) {
            double d = get_dist(pos);
            if (d >= 1e8) continue;
            if (gi.kind == "COINS") {
                int amt = gi.amount > 0 ? gi.amount : (2 * p.multiplier);
                double prio = 195.0 + std::min(amt, 120) * 2.8 - d * 9.0;
                if (d <= 2.5) prio += 90.0;
                // Huge wallet boost: scoop nearby coins (especially 10-60g boss drops!) safely before taking unlocked stairs!
                if (unlocked_stairs && safe_to_scoop && d <= 5.0) {
                    if (amt >= 10 || d <= 3.0) {
                        prio = std::max(prio, 740.0 + std::min(amt, 90) * 3.0 - d * 18.0);
                        if (d <= 3.5 && (amt >= 10 || d <= 2.0)) high_value_coins_nearby = true;
                    }
                }
                if (w.depth == 3 && unlocked_stairs && d > 5.0) prio -= 400.0;
                if (time_critical) prio -= 600.0;
                goals.push_back({pos, prio, "coins", false});
            } else if (is_ground_item_upgrade(w, gi)) {
                double prio = 360.0 - d * 7.5;
                if (gi.kind == "ARMOR") prio += 130.0;
                if (gi.kind == "WEAPON") prio += 150.0;
                if (gi.kind == "FOOD" && p.food.empty()) prio += 110.0;
                if (gi.kind == "BOMB") prio += 85.0;
                if (w.depth == 3 && unlocked_stairs) prio -= 450.0;
                if (time_critical) prio -= 450.0;
                goals.push_back({pos, prio, "upgrade_item", false});
            }
        }

        // 5f. Shop stock we want to buy (never spend gold on 1-3 once stairs are already unlocked!)
        if (!time_critical && !(w.depth == 3 && unlocked_stairs)) {
            for (const auto& [pos, st] : w.remembered_stock) {
                if (!should_buy_stock(w, st)) continue;
                double d = get_dist(pos);
                if (d >= 1e8) continue;
                double prio = 380.0 - d * 6.5;
                if (st.drop.kind == "ARMOR") prio += 150.0;
                if (st.drop.kind == "WEAPON") prio += 160.0;
                if (st.drop.kind == "FOOD" && p.hp <= 4) prio += 130.0;
                goals.push_back({pos, prio, "shop_buy", false});
            }
        }

        // 5g. DirtWallWithGold (25 gold!)
        if (!time_critical && safe_to_scoop) {
            for (const auto& [pos, ti] : w.tiles) {
                if (ti.tile == 'd' && ti.appearance == "DirtWallWithGold") {
                    double d = get_dist(pos);
                    double max_d = (w.depth == 3 && unlocked_stairs) ? 5.0 : 14.0;
                    if (d <= max_d) {
                        double gprio = (unlocked_stairs && d <= 8.0) ? (335.0 - d * 6.0) : (275.0 - d * 7.0);
                        if (w.depth == 3 && unlocked_stairs && d <= 5.0) gprio = 710.0 - d * 12.0;
                        goals.push_back({pos, gprio, "gold_wall", false});
                    }
                }
            }
        }

        // 5h. Safe unopened chests
        if (!time_critical && (!unlocked_stairs || w.depth < 3)) {
            for (const auto& [pos, ch] : w.remembered_chests) {
                if (ch.container_kind != "chest" || ch.locked || ch.suspected_mimic) continue;
                double d = get_dist(pos);
                if (d < 18.0) {
                    goals.push_back({pos, 235.0 - d * 7.5, "chest", false});
                }
            }
        }

        // 5i. Clean, oscillation-free exploration frontiers!
        bool need_gear_prep = (w.depth < 3 && rem > 150 && p.hp >= 4 &&
                               (p.armor.empty() || weapon_score(p.weapon, p.weapon_item) <= 12.0) &&
                               w.remembered_stock.empty() && p.coins >= 25);
        bool want_explore = !unlocked_stairs || need_gear_prep;
        if (want_explore) {
            Pos best_frontier{0, 0};
            double best_fscore = -1e9;
            bool found_frontier = false;

            // Unvisited minimap POIs — uses permanent `ever_seen` so edge-of-FOV NEVER oscillates!
            for (const auto& [mpos, mkind] : w.minimap) {
                if (is_blacklisted(mpos)) continue;
                double d = get_dist(mpos);
                if (d >= 1e8 || d < 0.5) continue;
                double bonus = 0.0;
                if (mkind == "STAIRS" && !unlocked_stairs) {
                    bonus = 180.0;
                } else if (mkind == "CHEST" && w.remembered_chests.find(mpos) == w.remembered_chests.end() && !w.ever_seen.count(mpos)) {
                    bonus = 85.0;
                } else if (mkind == "ITEM" && w.remembered_items.find(mpos) == w.remembered_items.end() &&
                           w.remembered_stock.find(mpos) == w.remembered_stock.end() && !w.ever_seen.count(mpos)) {
                    bonus = 75.0;
                } else if (mkind == "ENEMY" && !unlocked_stairs && !w.ever_seen.count(mpos)) {
                    bonus = 55.0;
                }
                if (bonus > 0.0) {
                    double sc = 200.0 + bonus - d * 4.5;
                    if (w.last_goal_pos && *w.last_goal_pos == mpos) sc += 35.0;
                    if (sc > best_fscore) {
                        best_fscore = sc;
                        best_frontier = mpos;
                        found_frontier = true;
                    }
                }
            }

            // Unknown-tile '?' frontiers (strongly prefer doors & open floor edges over digging random solid dirt!)
            for (const auto& [pos, d] : pm.dist) {
                if (d < 0.5 || is_blacklisted(pos)) continue;
                int unk_adj = 0;
                for (int dir = 0; dir < 4; ++dir) {
                    Pos adj{pos.x + DX[dir], pos.y + DY[dir]};
                    if (w.tile_at(adj) == '?') unk_adj++;
                }
                if (unk_adj == 0) continue;

                char t = w.tile_at(pos);
                double sc = 225.0 + unk_adj * 12.0 - d * 5.0;
                if (t == '+' || t == '=') sc += 75.0; // Doors almost always connect rooms / shops / boss room!
                else if (is_walkable_tile(t)) sc += 48.0; // Open corridor / room frontier is much faster than digging!
                else if (t == 'd') sc -= 32.0; // Only dig dirt into unknown when no open floor/door frontier is closer
                else sc -= 45.0;
                if (locked_stairs) {
                    int md = manhattan(pos, *locked_stairs);
                    sc += std::max(0.0, 50.0 - md * 2.5);
                }
                if (w.last_goal_pos && *w.last_goal_pos == pos) sc += 40.0;

                if (sc > best_fscore) {
                    best_fscore = sc;
                    best_frontier = pos;
                    found_frontier = true;
                }
            }

            if (found_frontier) {
                double fprio = unlocked_stairs ? (need_gear_prep ? std::min(best_fscore + 45.0, 315.0) : std::min(best_fscore, 235.0))
                                               : std::max(best_fscore, 255.0);
                if (time_hurry && !unlocked_stairs) fprio += 150.0;
                goals.push_back({best_frontier, fprio, "explore", false});
            } else if (!unlocked_stairs) {
                // Whole known map explored but stairs still locked -> ANY remaining enemy must be cleared!
                for (const auto& e : w.enemies) {
                    if (e.falling || e.type == "Shopkeeper") continue;
                    double d = get_dist(e.pos);
                    if (d < 1e8) {
                        goals.push_back({e.pos, 620.0 - d * 5.0, "clear_remaining_guard", true});
                    }
                }
            }
        }

        // If locked stairs known and no visible boss, patrol around locked stairs to reveal/wake guardians
        if (!unlocked_stairs && locked_stairs) {
            double d = get_dist(*locked_stairs);
            if (d < 1e8 && d > 2.5) {
                goals.push_back({*locked_stairs, 245.0 - d * 3.0, "near_locked_stairs", false});
            }
        }

        // Hysteresis bonus for previously chosen goal if still in list
        if (w.last_goal_pos) {
            for (auto& g : goals) {
                if (g.pos == *w.last_goal_pos && g.tag == w.last_goal_tag) {
                    g.priority += 30.0;
                }
            }
        }

        // Pick top goal (skipping blacklisted goals except stairs/weapon recovery)
        Goal primary_goal;
        bool has_goal = false;
        for (const auto& g : goals) {
            if (is_blacklisted(g.pos) && g.tag != "unlocked_stairs" && g.tag != "recover_weapon" && g.tag != "recover_weapon_mem") {
                continue;
            }
            if (!has_goal || g.priority > primary_goal.priority) {
                primary_goal = g;
                has_goal = true;
            }
        }
        if (has_goal) {
            w.last_goal_pos = primary_goal.pos;
            w.last_goal_tag = primary_goal.tag;
        }

        // Reverse distance map to primary_goal
        std::unordered_map<Pos, double, PosHash> goal_dist;
        double cur_goal_d = 1e9;
        Dir primary_first_dir = DIR_NONE;
        if (has_goal) {
            goal_dist = compute_dist_to_target(w, primary_goal.pos);
            auto it = goal_dist.find(p.pos);
            if (it != goal_dist.end()) cur_goal_d = it->second;
            auto fit = pm.first_dir.find(primary_goal.pos);
            if (fit != pm.first_dir.end()) primary_first_dir = fit->second;
        }

        // 6. Score every candidate action
        double best_score = -1e18;
        std::string best_action = outcomes[0].action;
        ActionOutcome best_outcome = outcomes[0];

        double min_exp_dmg = 1e9;
        for (const auto& ao : outcomes) {
            if (!ao.will_trigger_armed_trapdoor && !ao.steps_on_trapdoor) {
                min_exp_dmg = std::min(min_exp_dmg, ao.immediate_damage_est);
            }
        }

        for (const auto& ao : outcomes) {
            double score = 0.0;

            // --- A. ABSOLUTE SURVIVAL & STAIRS ---
            if (ao.will_exit_stairs) {
                if (high_value_coins_nearby && safe_to_scoop) {
                    // Wait 1-2 beats to scoop safe boss coins right next to stairs before leaving!
                    score += 80.0;
                } else if (w.depth == 3) {
                    score += 50000.0;
                } else if (time_hurry || !has_goal || primary_goal.tag == "unlocked_stairs" || p.hp <= 3) {
                    score += 8000.0;
                } else {
                    score += 320.0;
                }
            }

            double hp_weight = (p.hp <= 2) ? 950.0 : (p.hp <= 4 ? 520.0 : 340.0);
            if (ao.lethal_risk) score -= 25000.0;
            score -= ao.immediate_damage_est * hp_weight;
            score -= ao.worst_damage_est * (hp_weight * 0.45);
            score -= ao.hazard_penalty;

            // --- B. FOOD STRATEGY ---
            if (ao.uses_food) {
                int heal = std::min(p.max_hp - p.hp, p.heal_amount());
                bool fuse1_on_self = false;
                for (const auto& b : w.tracked_bombs) {
                    if (b.fuse == 1 && chebyshev(b.pos, p.pos) <= 1) fuse1_on_self = true;
                }
                bool must_invuln = (min_exp_dmg >= p.hp) || (fuse1_on_self && min_exp_dmg >= 2.0);
                bool emergency = must_invuln || (min_exp_dmg >= 1.5 && p.hp <= 4 && heal >= 2);
                bool need_heal_safe = (p.hp <= 2 && heal >= 2) || (p.hp <= 3 && heal >= 4 && close_hostiles > 0);
                bool spare_food_nearby = false;
                for (const auto& gi : w.ground_items) {
                    if (gi.kind == "FOOD" && manhattan(gi.pos, p.pos) <= 2) spare_food_nearby = true;
                }
                if (emergency) {
                    score += 2200.0 + heal * 120.0;
                } else if (need_heal_safe) {
                    score += 480.0 + heal * 60.0;
                } else if (spare_food_nearby && heal >= 2 && close_hostiles == 0) {
                    score += 220.0;
                } else {
                    score -= 480.0;
                }
            }

            // --- C. BOMB STRATEGY ---
            if (ao.places_bomb) {
                double bomb_value = 0.0;
                int crates_in_range = 0;

                // 1) Emergency trapdoor / bounce-cage blasting!
                if (trapped_in_bounce_cage && !bomb_active_on_self) {
                    bomb_value += 1600.0;
                }
                if (need_trap_blast && trap_to_blast && chebyshev(p.pos, *trap_to_blast) <= 1 && !bomb_active_on_self) {
                    bool survives = (p.effective_damage_taken(4) < p.hp) || !p.food.empty();
                    if (survives) {
                        bomb_value += 2800.0;
                        // Undo self-escape hazard penalty because blasting blocking trapdoor is the ONLY way to clear!
                        score += ao.hazard_penalty;
                    }
                }

                // 2) Bosses / tough enemies (NEVER waste bomb on stationary enemies outside 3x3 blast!)
                for (const auto& e : w.enemies) {
                    if (e.falling || e.type == "Shopkeeper" || e.type == "Slime" || e.type == "VariantA") continue;
                    if (e.headless && e.beats_seen_stationary >= 1) continue;
                    int ch = chebyshev(e.pos, p.pos);
                    int md = manhattan(e.pos, p.pos);
                    EnemySpec sp = get_known_enemy_spec(e.type);
                    if (sp.is_boss && (ch <= 1 || md <= 2)) {
                        bomb_value += (ch <= 1 ? 450.0 : 280.0);
                        if (e.telegraph == "STUNNED" && ch <= 1) bomb_value += 200.0;
                    } else if (!sp.known && e.est_hp >= 2 && ch <= 1) {
                        bomb_value += 260.0;
                    } else if ((e.est_hp >= 3 || w.penalty_room_active) && ch <= 1) {
                        bomb_value += 140.0;
                    }
                }

                // 3) Crates when we have spare bombs
                for (const auto& ch_obs : w.chests) {
                    if (ch_obs.container_kind == "crate" && chebyshev(ch_obs.pos, p.pos) <= 1) {
                        crates_in_range++;
                    }
                }
                if (crates_in_range > 0 && p.bombs >= 2 && mid_hostiles == 0) {
                    bomb_value += 180.0;
                }

                if (bomb_active_on_self) bomb_value = -600.0;

                if (bomb_value > 180.0) {
                    score += bomb_value - 110.0;
                } else {
                    score -= 420.0;
                }
            }

            // --- D. THROW STRATEGY (Ultra-strict — never throw into unknown space or lose weapon!) ---
            if (ao.throws_weapon) {
                if (ao.hit_enemy_idx.empty() || ao.throw_into_unknown) {
                    score -= 1500.0;
                } else {
                    double rec_d = get_dist(ao.throw_landing);
                    bool vis_landing = (w.visible.count(ao.throw_landing) > 0);
                    int other_threats = mid_hostiles - static_cast<int>(ao.killed_enemy_idx.size());
                    bool only_passive = true;
                    for (int ei : ao.hit_enemy_idx) {
                        if (w.enemies[ei].type != "Slime") only_passive = false;
                    }
                    bool kills_boss = (ao.bosses_killed > 0);
                    bool safe_short_kill = (!ao.killed_enemy_idx.empty() && !only_passive && vis_landing && rec_d <= 3.0 && other_threats <= 0);
                    if (kills_boss && vis_landing && rec_d <= 5.0 && other_threats <= 1) {
                        score += 520.0 - rec_d * 20.0;
                    } else if (safe_short_kill) {
                        score += 120.0 - rec_d * 20.0;
                    } else {
                        score -= 900.0;
                    }
                }
            }

            // --- E. MELEE COMBAT REWARDS ---
            if (!ao.throws_weapon && !ao.hit_enemy_idx.empty()) {
                score += ao.total_damage_dealt * 125.0;
                score += ao.killed_enemy_idx.size() * 230.0;
                score += ao.bosses_killed * 550.0;
                score += ao.damage_to_bosses * 125.0;
                score += ao.beheaded_enemy_idx.size() * 95.0;
                score += ao.knockback_enemy_idx.size() * 80.0;
                for (int ei : ao.hit_enemy_idx) {
                    if (w.enemies[ei].type == "PracticeWeaver" && unlocked_stairs) {
                        score -= 400.0;
                    }
                }
            }

            // --- F. TACTICAL POSITIONING (Baiting / Kiting / First-Strike) ---
            if (!ao.throws_weapon && ao.hit_enemy_idx.empty() && close_hostiles > 0) {
                for (const auto& e : w.enemies) {
                    if (e.falling || e.type == "Shopkeeper" || e.type == "Slime") continue;
                    int old_m = manhattan(e.pos, p.pos);
                    if (old_m > 4) continue;
                    int new_m = manhattan(e.pos, ao.new_pos);
                    EnemySpec sp = get_known_enemy_spec(e.type);

                    // Ghost un-phasing trick!
                    if (e.type == "Ghost" && e.translucent && old_m <= 2) {
                        if (new_m > old_m) score += 170.0;
                    }

                    // Stunned Minotaur rush!
                    if ((e.type == "Minotaur" || e.type == "Minotaur2") && e.telegraph == "STUNNED") {
                        if (new_m < old_m) score += 280.0;
                    }

                    // 1-beat chasers first-strike parity!
                    if ((e.type == "Monkey" || e.type == "Monkey2" || e.type == "Wraith" ||
                         (e.type == "Ghost" && !e.translucent) || e.type == "Trapchest" || e.type == "Trapchest2") &&
                        p.weapon != "FISTS") {
                        int reach = (p.weapon == "PIKE" || p.weapon == "LONGSWORD" || p.weapon == "LANCE") ? 2 : 1;
                        if (old_m == reach + 1 && new_m == reach + 1) score += 105.0;
                        if (old_m == reach + 1 && new_m == reach) score -= 55.0;
                    }

                    // 2-beat enemies: bait when primed/acting at distance reach+1, close in on rest beat
                    double eprob = enemy_act_prob_this_beat(w, e);
                    if (sp.interval == 2 && eprob >= 0.7 && p.weapon != "FISTS") {
                        int reach = (p.weapon == "PIKE" || p.weapon == "LONGSWORD" || p.weapon == "LANCE") ? 2 : 1;
                        if (old_m == reach + 1 && new_m == reach + 1 && e.type != "Slime2") score += 110.0;
                    }
                    if (sp.interval == 2 && eprob <= 0.05 && sp.is_boss && p.weapon != "FISTS") {
                        if (new_m < old_m && new_m >= 1) score += 85.0;
                    }
                    // Red Dragon fire dodge while staying near to punish
                    if (e.type == "Dragon2" && e.telegraph == "FIRE" && e.facing != DIR_NONE) {
                        if (ao.new_pos.y != e.pos.y && new_m <= 3) score += 150.0;
                    }
                }
            }

            // --- G. PICKUPS, SHOPPING, CHESTS, GOLD WALLS ---
            if (ao.recovers_weapon) score += 1200.0;
            if (ao.picks_up_coins) score += 75.0 + std::min(ao.coin_gain_est, 150) * 2.2;
            if (ao.upgrades_gear) score += 290.0;
            if (ao.downgrades_gear) score -= 260.0;
            if (ao.unaffordable_shop) score -= 350.0;
            if (ao.buys_item) {
                if (const ShopStockObs* st = w.stock_at(ao.new_pos)) {
                    if (should_buy_stock(w, *st)) score += 350.0;
                    else score -= 320.0;
                }
            }
            if (ao.digs_gold_wall) score += 195.0;
            if (ao.opens_chest && !ao.opens_mimic_chest) score += 125.0;
            if (ao.opens_mimic_chest) score -= 50.0;

            // --- H. STRATEGIC GOAL PROGRESS ---
            if (has_goal && !ao.uses_food && !ao.places_bomb && !ao.throws_weapon) {
                Dir act_dir = (ao.action.rfind("MOVE_", 0) == 0) ? parse_dir(ao.action.substr(5)) : DIR_NONE;
                Pos dir_cell = (act_dir != DIR_NONE) ? Pos{p.pos.x + DX[act_dir], p.pos.y + DY[act_dir]} : p.pos;

                // Directly interacting with the goal cell (digging target wall / opening target door or chest!)
                if (act_dir != DIR_NONE && dir_cell == primary_goal.pos &&
                    (ao.opens_door || ao.digs_wall || ao.opens_chest || ao.pushes_crate)) {
                    score += 175.0;
                } else {
                    double new_goal_d = 1e9;
                    auto git = goal_dist.find(ao.new_pos);
                    if (git != goal_dist.end()) new_goal_d = git->second;

                    if (ao.new_pos == primary_goal.pos) {
                        score += 190.0;
                    } else if (cur_goal_d < 1e8 && new_goal_d < 1e8) {
                        double progress = cur_goal_d - new_goal_d;
                        score += progress * 60.0;
                    } else if (act_dir != DIR_NONE && act_dir == primary_first_dir) {
                        score += 70.0;
                    }

                    if (act_dir != DIR_NONE && act_dir == primary_first_dir) {
                        if (ao.opens_door || ao.digs_wall || ao.bounced) score += 78.0;
                        else score += 16.0;
                    }
                }

                if (unlocked_stairs && ao.new_pos != p.pos && time_hurry) {
                    int old_sd = manhattan(p.pos, *unlocked_stairs);
                    int new_sd = manhattan(ao.new_pos, *unlocked_stairs);
                    score += (old_sd - new_sd) * 20.0;
                }
            }

            // --- I. ANTI-STALL / ANTI-OSCILLATION & CHAIN PRESERVATION ---
            if (ao.breaks_chain && p.multiplier > 1) {
                score -= 22.0 * p.multiplier;
            }
            if (ao.action == "WAIT") {
                score -= 10.0 + w.consecutive_waits * 16.0;
                if (bomb_active_on_self && need_trap_blast) score += 40.0; // Waiting out intentional trapdoor blast
            }
            if (ao.moved && ao.new_pos == w.prev_player_pos && close_hostiles == 0 && !ao.picks_up_coins && !ao.upgrades_gear) {
                score -= 24.0;
            }
            // Anti-stall breaker even if enemies exist!
            if (w.stall_counter >= 2) {
                if (ao.action == "WAIT") score -= 45.0 * w.stall_counter;
                auto vit = w.visited_count.find(ao.new_pos);
                int vc = (vit == w.visited_count.end()) ? 0 : vit->second;
                score -= std::min(120.0, vc * 6.0 * w.stall_counter);
                if (ao.opens_door || ao.digs_wall) score += 35.0;
            } else if (ao.moved && close_hostiles == 0) {
                auto vit = w.visited_count.find(ao.new_pos);
                int vc = (vit == w.visited_count.end()) ? 0 : vit->second;
                if (vc >= 3) score -= std::min(30.0, vc * 2.5);
                if (vc == 0) score += 7.0;
            }
            if (ao.escapes_water) score += 22.0;

            if (score > best_score) {
                best_score = score;
                best_action = ao.action;
                best_outcome = ao;
            }
        }

        if (best_outcome.throws_weapon) {
            w.thrown_weapon_hint = best_outcome.throw_landing;
        }
        if (best_action == "WAIT") w.consecutive_waits++;
        else w.consecutive_waits = 0;
        w.last_action = best_action;
        return best_action;
    }
};

}  // namespace pv
