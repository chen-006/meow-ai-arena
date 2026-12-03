#pragma once

#include "types.hpp"

#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace pv {

struct TrackedEnemy {
    Pos pos;
    std::string type;
    int estimated_hp = 1;
    bool moved_last_turn = false;
    bool acted_last_turn = false;
    bool had_fire_tell_last_turn = false;
    bool was_primed_last_turn = false;
    int turns_seen = 0;
    int last_seen_turn = -1;
};

struct UnknownEnemyProfile {
    bool saw_move_then_rest = false;
    bool confirmed_interval_1 = false;
};

class WorldTracker {
public:
    int current_depth = -1;
    int floor_turn_count = 0;
    std::map<Pos, int> bomb_fuses;
    std::set<Pos> unknown_fuse_bombs;
    std::vector<TrackedEnemy> prev_enemies;
    std::map<std::string, UnknownEnemyProfile> unknown_profiles;
    std::deque<Pos> recent_positions;
    std::set<Pos> armed_traps;
    std::string last_action;
    Pos last_player_pos{};
    int stuck_counter = 0;
    bool placed_bomb_last_turn = false;
    Pos placed_bomb_pos{};
    int consecutive_waits = 0;
    bool has_last_goal = false;
    Pos last_goal_pos{};
    std::set<Pos> visited_cells;
    int turns_without_new_cell = 0;
    int prev_combat_hp_sum = -1;
    int turns_without_combat_progress = 0;

    void on_new_floor(int depth) {
        current_depth = depth;
        floor_turn_count = 0;
        bomb_fuses.clear();
        unknown_fuse_bombs.clear();
        prev_enemies.clear();
        recent_positions.clear();
        armed_traps.clear();
        last_action.clear();
        stuck_counter = 0;
        placed_bomb_last_turn = false;
        consecutive_waits = 0;
        has_last_goal = false;
        visited_cells.clear();
        turns_without_new_cell = 0;
        prev_combat_hp_sum = -1;
        turns_without_combat_progress = 0;
    }

    void update_before_decision(const TurnObservation& obs) {
        if (obs.depth != current_depth) {
            on_new_floor(obs.depth);
        } else {
            floor_turn_count++;
        }

        for (Pos p : obs.trap_armed_pos) armed_traps.insert(p);
        for (Pos p : obs.trap_triggered_pos) armed_traps.erase(p);
        if (!armed_traps.count(obs.player.pos)) {
            armed_traps.clear();
            for (Pos p : obs.trap_armed_pos) {
                if (p == obs.player.pos) armed_traps.insert(p);
            }
        }

        std::set<Pos> current_bombs(obs.active_bombs.begin(), obs.active_bombs.end());
        std::map<Pos, int> next_fuses;
        std::set<Pos> next_unknown;
        for (const auto& [bpos, fuse] : bomb_fuses) {
            if (current_bombs.count(bpos)) {
                if (fuse > 1) {
                    next_fuses[bpos] = fuse - 1;
                    if (unknown_fuse_bombs.count(bpos)) next_unknown.insert(bpos);
                } else {
                    next_fuses[bpos] = 1;
                    next_unknown.insert(bpos);
                }
            }
        }
        for (const auto& bpos : current_bombs) {
            if (!next_fuses.count(bpos)) {
                bool from_player_or_trap = (placed_bomb_last_turn && bpos == placed_bomb_pos) ||
                                           obs.trap_triggered_pos.count(bpos);
                next_fuses[bpos] = 3;
                if (!from_player_or_trap) {
                    next_unknown.insert(bpos);
                }
            }
        }
        bomb_fuses = std::move(next_fuses);
        unknown_fuse_bombs = std::move(next_unknown);

        std::vector<TrackedEnemy> curr_tracked;
        std::vector<bool> prev_used(prev_enemies.size(), false);

        for (const auto& e : obs.enemies) {
            TrackedEnemy te;
            te.pos = e.pos;
            te.type = e.type;
            auto spec = get_enemy_spec(e.type);
            te.estimated_hp = (e.hp > 0) ? e.hp : spec.default_hp;
            te.last_seen_turn = obs.turn_id;
            te.had_fire_tell_last_turn = (e.telegraph == "FIRE");
            te.was_primed_last_turn = e.primed;

            int best_idx = -1;
            int best_dist = 999;
            for (size_t i = 0; i < prev_enemies.size(); ++i) {
                if (prev_used[i]) continue;
                if (prev_enemies[i].type != e.type) continue;
                int d = manhattan(prev_enemies[i].pos, e.pos);
                if (d <= 2 && d < best_dist) {
                    best_dist = d;
                    best_idx = static_cast<int>(i);
                }
            }

            if (best_idx >= 0) {
                prev_used[best_idx] = true;
                const auto& pe = prev_enemies[best_idx];
                te.turns_seen = pe.turns_seen + 1;
                te.moved_last_turn = (pe.pos != e.pos);
                te.acted_last_turn = te.moved_last_turn || pe.had_fire_tell_last_turn;

                for (const auto& [src_pos, src_type] : obs.damage_sources) {
                    if (src_pos == e.pos || src_pos == pe.pos) {
                        te.acted_last_turn = true;
                    }
                }

                if (!spec.is_known && e.telegraph != "STUNNED") {
                    auto& prof = unknown_profiles[e.type];
                    if (te.moved_last_turn && pe.moved_last_turn) {
                        prof.confirmed_interval_1 = true;
                    } else if (!te.acted_last_turn && pe.acted_last_turn && !pe.had_fire_tell_last_turn &&
                               e.telegraph.empty() && manhattan(e.pos, obs.player.pos) <= 5) {
                        prof.saw_move_then_rest = true;
                    }
                }
            } else {
                te.turns_seen = 1;
                te.moved_last_turn = false;
                te.acted_last_turn = false;
            }
            curr_tracked.push_back(te);
        }
        prev_enemies = std::move(curr_tracked);

        if (obs.enemies.empty()) {
            prev_combat_hp_sum = -1;
            turns_without_combat_progress = 0;
        } else {
            int hp_sum = 0;
            for (const auto& e : obs.enemies) {
                if (e.falling || e.type == "Shopkeeper") continue;
                int ehp = (e.hp > 0) ? e.hp : get_enemy_spec(e.type).default_hp;
                hp_sum += ehp + (e.shield ? 1 : 0);
            }
            if (prev_combat_hp_sum >= 0 && hp_sum < prev_combat_hp_sum) {
                turns_without_combat_progress = 0;
            } else {
                turns_without_combat_progress++;
            }
            prev_combat_hp_sum = hp_sum;
        }

        if (!recent_positions.empty() && recent_positions.back() == obs.player.pos) {
            stuck_counter++;
        } else {
            stuck_counter = 0;
        }
        recent_positions.push_back(obs.player.pos);
        if (recent_positions.size() > 14) {
            recent_positions.pop_front();
        }
        if (visited_cells.insert(obs.player.pos).second) {
            turns_without_new_cell = 0;
        } else if (recent_positions.size() >= 6) {
            std::set<Pos> recent_uniq;
            auto it = recent_positions.end();
            for (int i = 0; i < 6; ++i) { --it; recent_uniq.insert(*it); }
            if (recent_uniq.size() <= 3) turns_without_new_cell++;
            else turns_without_new_cell = 0;
        }
        last_player_pos = obs.player.pos;
    }

    void record_chosen_action(const TurnObservation& obs, const std::string& action) {
        last_action = action;
        placed_bomb_last_turn = (action == "USE_BOMB");
        placed_bomb_pos = obs.player.pos;
        if (action == "WAIT") consecutive_waits++;
        else consecutive_waits = 0;
    }

    bool is_invulnerable_after_tick(const TurnObservation& obs) const {
        if (!obs.player.invulnerable) return false;
        if (floor_turn_count == 0) return true;
        if (obs.has_damage_event) return true;
        return false;
    }

    bool is_confirmed_on_cooldown(const EnemyInfo& e) const {
        if (e.frozen) return true;
        if (e.falling) return true;
        auto spec = get_enemy_spec(e.type);
        if (e.type == "Slime") return true;
        if (e.type == "Shopkeeper") return true;

        if (e.type == "Minotaur" || e.type == "Minotaur2") {
            return e.telegraph == "STUNNED";
        }
        if (e.type == "Slime2" || e.type == "Zombie") {
            return !e.primed;
        }
        if ((e.type == "Skeleton" || e.type == "Skeleton2" || e.type == "Skeleton3") && !e.headless) {
            if (e.primed) return false;
            // Only confirmed on cooldown if we positively saw it act last turn (moved or hit us)!
            for (const auto& te : prev_enemies) {
                if (te.pos == e.pos && te.type == e.type) {
                    return te.acted_last_turn;
                }
            }
            return false;
        }
        if (spec.interval == 2 && !e.headless) {
            if (e.type == "Dragon2" && e.telegraph == "FIRE") {
                return false;
            }
            for (const auto& te : prev_enemies) {
                if (te.pos == e.pos && te.type == e.type) {
                    return te.acted_last_turn;
                }
            }
        }
        if (!spec.is_known && !e.headless) {
            if (e.telegraph == "STUNNED") return true;
            if (e.telegraph == "FIRE" || e.telegraph == "CHARGE") return false;
            auto pit = unknown_profiles.find(e.type);
            if (pit != unknown_profiles.end() && pit->second.saw_move_then_rest && !pit->second.confirmed_interval_1) {
                for (const auto& te : prev_enemies) {
                    if (te.pos == e.pos && te.type == e.type) {
                        return te.acted_last_turn && e.telegraph.empty();
                    }
                }
            }
        }
        return false;
    }

    int count_recent_visits(Pos p) const {
        int c = 0;
        for (const auto& rp : recent_positions) {
            if (rp == p) ++c;
        }
        return c;
    }

    bool is_oscillating() const {
        if (consecutive_waits >= 4) return true;
        if (turns_without_new_cell >= 8) return true;
        return false;
    }
};

} // namespace pv
