// IronPulse v15 —— Adaptive Star Economy + Anti-Stalemate + Near-Enemy Dodge + Wide Exact 2-Ply Nash Search
#include "tank.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace tank;

#ifndef FIXED_NODES
#define FIXED_NODES 0
#endif

namespace bot {

static constexpr int INF_DIST = 10000;
static constexpr double TIME_MARGIN_MS = 10.0;
static constexpr double MAX_FIRST_TURN_USE_MS = 55.0;
static constexpr double WALL_TURN_LIMIT_MS = 850.0;
static constexpr double WALL_FIRST_LIMIT_MS = 2200.0;

static long g_nodes = 0;
static bool g_stop = false;
static double g_turn_budget_floor = TIME_MARGIN_MS;
static double g_wall_limit_ms = WALL_TURN_LIMIT_MS;
static std::chrono::steady_clock::time_point g_wall_start;

static inline bool check_stop() {
    if (g_stop) return true;
    if constexpr (FIXED_NODES > 0) {
        if (g_nodes >= FIXED_NODES) {
            g_stop = true;
            return true;
        }
        return false;
    } else {
        if ((g_nodes & 7) == 0) {
            if (budget_left() <= g_turn_budget_floor) {
                g_stop = true;
                return true;
            }
            if ((g_nodes & 15) == 0) {
                double wall = std::chrono::duration<double, std::milli>(
                                  std::chrono::steady_clock::now() - g_wall_start)
                                  .count();
                if (wall >= g_wall_limit_ms) {
                    g_stop = true;
                    return true;
                }
            }
        }
        return false;
    }
}

static inline void sim_step(State& s, int me, const Orders& mine, const Orders& theirs) {
    ++g_nodes;
    step_as(s, me, mine, theirs);
}

static inline int manhattan(int c1, int c2) {
    int dx = cell_x(c1) - cell_x(c2);
    int dy = cell_y(c1) - cell_y(c2);
    return (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
}

static constexpr int SYM_DIRS[2][4] = {
    {UP, LEFT, RIGHT, DOWN},
    {DOWN, RIGHT, LEFT, UP},
};

// ====================================================================
// 1. 16 槽零抖动地图缓存（三轴近距寻路 + 懒加载破钢层 + 点对点追击缓存）
// ====================================================================

struct FireLineInfo {
    int8_t dir = -1;
    int8_t axis = -1;      // 0=LEFT, 1=RIGHT, 2=FRONT
    int8_t dist = 99;
    int8_t bricks = 99;
    int8_t steels = 99;
};

static void run_dijkstra(const State& s, bool can_steel, int16_t dist[CELLS],
                         const int* seeds, const int* seed_costs, int n_seeds) {
    for (int c = 0; c < CELLS; ++c) dist[c] = INF_DIST;

    static int16_t buckets[32][CELLS];
    int bsize[32] = {};
    int min_d = INF_DIST;
    int max_d = -1;

    for (int i = 0; i < n_seeds; ++i) {
        int c = seeds[i];
        int d = seed_costs[i];
        if (d < dist[c]) {
            dist[c] = int16_t(d);
            int b = d & 31;
            buckets[b][bsize[b]++] = int16_t(c);
            if (d < min_d) min_d = d;
            if (d > max_d) max_d = d;
        }
    }
    if (max_d < 0) return;

    for (int cur_d = min_d; cur_d <= max_d; ++cur_d) {
        int b = cur_d & 31;
        int cnt = bsize[b];
        if (cnt == 0) continue;
        bsize[b] = 0;
        for (int idx = 0; idx < cnt; ++idx) {
            int c = buckets[b][idx];
            if (dist[c] != cur_d) continue;
            for (int d = 0; d < 4; ++d) {
                int nc = c + DIR_DELTA[d];
                uint8_t g = s.grid[nc];
                int step_cost = 0;
                if (g == EMPTY) step_cost = 2;
                else if (g == BRICK) step_cost = 5;
                else if (g == STEEL && can_steel) step_cost = 6;
                else continue;
                int nd = cur_d + step_cost;
                if (nd < dist[nc]) {
                    dist[nc] = int16_t(nd);
                    int nb = nd & 31;
                    buckets[nb][bsize[nb]++] = int16_t(nc);
                    if (nd > max_d) max_d = nd;
                }
            }
        }
    }
}

struct MapEntry {
    uint64_t hash = 0;
    bool valid = false;
    bool steel_built = false;

    int16_t axis_atk_dist[2][3][2][CELLS];
    int16_t base_atk_dist[2][2][CELLS];
    int16_t raw_base_dist[2][2][CELLS];
    int16_t supply_dist[MAX_SUPPLY][2][CELLS];
    FireLineInfo base_line[2][2][CELLS];
    int ring_bricks[2] = {0, 0};
    int open_base_dirs[2] = {0, 0};
    int total_steels = 0;

    void build_layer(const State& s, int cs) {
        bool can_steel = (cs == 1);
        for (int seat = 0; seat < 2; ++seat) {
            int bp = s.base_pos[seat];
            const int axis_dir[3] = {LEFT, RIGHT, (seat == 0 ? UP : DOWN)};
            for (int c = 0; c < CELLS; ++c) {
                base_line[seat][cs][c] = FireLineInfo{};
                base_atk_dist[seat][cs][c] = INF_DIST;
            }
            int open_dirs = 0;
            for (int ax = 0; ax < 3; ++ax) {
                int dir = axis_dir[ax];
                int seeds[24], scosts[24], n_seeds = 0;
                int bricks = 0, steels = 0;
                bool dir_open = false;

                for (int dist = 1;; ++dist) {
                    int c = bp + dist * DIR_DELTA[dir];
                    uint8_t g = s.grid[c];
                    if (g == OUTSIDE || g == BASE0 || g == BASE1) break;
                    if (g == STEEL && !can_steel) break;

                    bool standable = (g == EMPTY || g == BRICK || (g == STEEL && can_steel));
                    if (standable) {
                        FireLineInfo info;
                        info.dir = int8_t(dir ^ 1);
                        info.axis = int8_t(ax);
                        info.dist = int8_t(dist);
                        info.bricks = int8_t(bricks);
                        info.steels = int8_t(steels);
                        base_line[seat][cs][c] = info;

                        if (bricks == 0 && steels == 0 && g == EMPTY) dir_open = true;

                        int pen = 0;
                        if (dist <= 2) pen = 0;
                        else if (dist == 3) pen = 6;
                        else if (dist == 4) pen = 9;
                        else pen = 16 + (dist - 5) * 3;
                        if (ax == 2) pen += 2;
                        pen += bricks * 5 + steels * 6;
                        if (g == BRICK) pen += 3;
                        else if (g == STEEL) pen += 4;

                        if (n_seeds < 24) {
                            seeds[n_seeds] = c;
                            scosts[n_seeds] = pen;
                            ++n_seeds;
                        }
                    }
                    if (g == BRICK) ++bricks;
                    else if (g == STEEL) ++steels;
                }
                if (dir_open) ++open_dirs;

                run_dijkstra(s, can_steel, axis_atk_dist[seat][ax][cs], seeds, scosts, n_seeds);
                for (int c = 0; c < CELLS; ++c) {
                    if (axis_atk_dist[seat][ax][cs][c] < base_atk_dist[seat][cs][c]) {
                        base_atk_dist[seat][cs][c] = axis_atk_dist[seat][ax][cs][c];
                    }
                }
            }
            if (cs == 0) open_base_dirs[seat] = open_dirs;

            int bseed[1] = {bp}, bcost[1] = {0};
            run_dijkstra(s, can_steel, raw_base_dist[seat][cs], bseed, bcost, 1);
        }

        for (int k = 0; k < s.n_supply; ++k) {
            int sp = s.supply[k], sc = 0;
            run_dijkstra(s, can_steel, supply_dist[k][cs], &sp, &sc, 1);
        }
        if (cs == 1) steel_built = true;
    }

    void init_from(const State& s, bool need_steel) {
        hash = s.wall_hash;
        valid = true;
        steel_built = false;

        total_steels = 0;
        const int sz = s.P.size;
        for (int y = 0; y < sz; ++y)
            for (int x = 0; x < sz; ++x)
                if (s.grid[cell_of(x, y)] == STEEL) ++total_steels;

        for (int seat = 0; seat < 2; ++seat) {
            int bp = s.base_pos[seat];
            int bx = cell_x(bp), by = cell_y(bp);
            int rb = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    int nx = bx + dx, ny = by + dy;
                    if (nx >= 0 && ny >= 0 && nx < sz && ny < sz) {
                        if (s.grid[cell_of(nx, ny)] == BRICK) ++rb;
                    }
                }
            }
            ring_bricks[seat] = rb;
        }

        build_layer(s, 0);
        if (need_steel) build_layer(s, 1);
    }
};

struct MapCacheBank {
    static constexpr int MAP_SLOTS = 16;
    MapEntry entries[MAP_SLOTS];
    uint32_t stamp[MAP_SLOTS] = {};
    uint32_t clock = 0;

    static constexpr int CELL_CACHE_SIZE = 64;
    struct CellEntry {
        uint64_t whash = 0;
        int16_t target = -1;
        uint8_t cs = 0;
        bool used = false;
        int16_t dist[CELLS];
    };
    CellEntry cell_cache[CELL_CACHE_SIZE];
    int cell_next = 0;

    void clear() {
        for (int i = 0; i < MAP_SLOTS; ++i) { entries[i].valid = false; stamp[i] = 0; }
        for (int i = 0; i < CELL_CACHE_SIZE; ++i) cell_cache[i].used = false;
        clock = 0;
        cell_next = 0;
    }

    MapEntry& get(const State& s) {
        bool need_steel = false;
        for (int i = 0; i < 6; ++i)
            if (s.tank[i].alive && s.tank[i].level >= 2) { need_steel = true; break; }

        int lru = 0;
        uint32_t min_st = 0xFFFFFFFFu;
        for (int i = 0; i < MAP_SLOTS; ++i) {
            if (entries[i].valid && entries[i].hash == s.wall_hash) {
                stamp[i] = ++clock;
                if (need_steel && !entries[i].steel_built) entries[i].build_layer(s, 1);
                return entries[i];
            }
            if (!entries[i].valid) { lru = i; min_st = 0; }
            else if (stamp[i] < min_st) { min_st = stamp[i]; lru = i; }
        }
        entries[lru].init_from(s, need_steel);
        stamp[lru] = ++clock;
        return entries[lru];
    }

    const int16_t* get_cell_dist(const State& s, int target_cell, bool can_steel) {
        uint8_t cs = can_steel ? 1 : 0;
        for (int i = 0; i < CELL_CACHE_SIZE; ++i) {
            if (cell_cache[i].used && cell_cache[i].whash == s.wall_hash &&
                cell_cache[i].target == target_cell && cell_cache[i].cs == cs) {
                return cell_cache[i].dist;
            }
        }
        int slot = cell_next;
        cell_next = (cell_next + 1) & (CELL_CACHE_SIZE - 1);
        CellEntry& e = cell_cache[slot];
        e.whash = s.wall_hash;
        e.target = int16_t(target_cell);
        e.cs = cs;
        e.used = true;
        int sc = 0;
        run_dijkstra(s, can_steel, e.dist, &target_cell, &sc, 1);
        return e.dist;
    }
};

static MapCacheBank g_bank;

struct RayHit {
    int dist = 0;
    int cell = NO_CELL;
    uint8_t terrain = OUTSIDE;
    int tank = -1;
};

static inline RayHit cast_ray(const State& s, int pos, int dir, int max_dist = 15) {
    RayHit rh;
    int c = pos;
    for (int d = 1; d <= max_dist; ++d) {
        c += DIR_DELTA[dir];
        uint8_t g = s.grid[c];
        if (g == EMPTY) {
            int tid = tank_at(s, c);
            if (tid >= 0) {
                rh.dist = d;
                rh.cell = c;
                rh.terrain = EMPTY;
                rh.tank = tid;
                return rh;
            }
        } else if (g != WATER) {
            rh.dist = d;
            rh.cell = c;
            rh.terrain = g;
            rh.tank = -1;
            return rh;
        }
    }
    rh.dist = max_dist;
    rh.cell = c;
    rh.terrain = OUTSIDE;
    return rh;
}

static inline int turns_to_next_supply(const State& s) {
    if (s.turn < s.P.supply_first) return s.P.supply_first - s.turn;
    int rem = (s.turn - s.P.supply_first) % s.P.supply_period;
    return rem == 0 ? s.P.supply_period : (s.P.supply_period - rem);
}

static inline double base_lane_dps(const State& s, int tid, int dist) {
    int ty = type_of(tid);
    int travel_turns = (dist + 1) / 2;
    int reload_period = (ty == FIRE || s.tank[tid].level >= 1) ? 1 : 2;
    int cap = bullet_cap(s, tid);
    int fire_cycle = (travel_turns + cap - 1) / cap;
    int period = std::max(reload_period, fire_cycle);
    return 1.0 / double(period);
}

// ====================================================================
// 2. 零死锁多轴夹击 + 平滑分级防守 + 掩体/保级微操评估
// ====================================================================

static double eval_side_macro(const State& s, const MapEntry& mc, int st, bool is_base_attacker[6]) {
    const int en = 1 - st;
    const int next_sup = turns_to_next_supply(s);
    double total = 0.0;

    double sum_dps = 0.0;
    double best_dps = 0.0;
    int primary_shooter = -1;
    uint8_t axis_mask = 0;
    uint8_t breach_axis_mask = 0;

    double ax_turns[3][3];
    double min_turns[3] = {28.0, 28.0, 28.0};
    bool alive[3] = {};

    for (int ty = 0; ty < 3; ++ty) {
        int tid = tank_id(st, ty);
        const Tank& t = s.tank[tid];
        alive[ty] = t.alive;
        for (int ax = 0; ax < 3; ++ax) ax_turns[ty][ax] = 28.0;
        if (!t.alive) continue;

        int cs = (t.level >= 2) ? 1 : 0;
        double speed_div = (ty == FAST) ? 1.65 : 1.0;

        for (int ax = 0; ax < 3; ++ax) {
            int d = mc.axis_atk_dist[en][ax][cs][t.pos];
            double et = (d < INF_DIST) ? std::min(28.0, d / (2.0 * speed_div)) : 28.0;
            if (ty == FAST && t.level == 0 && ax == 2) et += 1.6;
            ax_turns[ty][ax] = et;
            if (et < min_turns[ty]) min_turns[ty] = et;
        }

        const FireLineInfo& fl = mc.base_line[en][cs][t.pos];
        if (fl.dir >= 0) {
            RayHit rh = cast_ray(s, t.pos, fl.dir, fl.dist);
            bool ally_blk = (rh.tank >= 0 && seat_of(rh.tank) == st);
            bool enemy_blk = (rh.tank >= 0 && seat_of(rh.tank) == en);
            if (ally_blk) {
                // 只在近中距(dist<=4)惩罚同轴叠罗汉，绝不把整条中轴 x=7 变成阻碍跨场协防/抢星的高压电网！
                if (fl.dist <= 4) {
                    ax_turns[ty][fl.axis] += 12.0;
                    total -= 110.0;
                    min_turns[ty] = std::min({ax_turns[ty][0], ax_turns[ty][1], ax_turns[ty][2]});
                }
            } else if (fl.bricks == 0 && fl.steels == 0) {
                double dps = base_lane_dps(s, tid, fl.dist);
                if (enemy_blk) dps *= 0.65;
                if (fl.dist <= 2 || (ty == FIRE && t.level >= 1 && fl.dist <= 4)) {
                    sum_dps += dps;
                    axis_mask |= uint8_t(1u << fl.axis);
                    if (dps > best_dps) {
                        best_dps = dps;
                        primary_shooter = ty;
                    }
                    total += 90.0;
                } else if (fl.dist <= 4) {
                    sum_dps += dps * 0.70;
                    axis_mask |= uint8_t(1u << fl.axis);
                    if (dps * 0.70 > best_dps) {
                        best_dps = dps * 0.70;
                        primary_shooter = ty;
                    }
                    total += 38.0;
                } else {
                    total += 20.0 * dps;
                }
            } else if (fl.bricks == 1 && fl.steels == 0 && fl.dist <= 3) {
                total += 130.0;
                breach_axis_mask |= uint8_t(1u << fl.axis);
            }
        }
    }

    double capped_dps = std::min(1.0, sum_dps);
    double extra_dps = std::max(0.0, sum_dps - 1.0);
    int n_axes = __builtin_popcount(axis_mask);
    total += capped_dps * 500.0 + extra_dps * 95.0;
    if (n_axes >= 2) total += 285.0;
    else if (n_axes == 1 && (breach_axis_mask & ~axis_mask)) total += 95.0; // 鼓励第二车破开另一侧围墙形成双轴夹击！

    for (int a = 0; a < 3; ++a) {
        if (!alive[a]) continue;
        for (int b = a + 1; b < 3; ++b) {
            if (!alive[b]) continue;
            if (manhattan(s.tank[tank_id(st, a)].pos, s.tank[tank_id(st, b)].pos) == 1) {
                total -= 18.0;
            }
        }
    }

    static constexpr int PERMS[6][3] = {
        {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}
    };
    double best_pincer_cost = 1e9;
    for (int p = 0; p < 6; ++p) {
        double c = 0.0;
        for (int ty = 0; ty < 3; ++ty) {
            if (!alive[ty]) continue;
            double w = (best_dps >= 0.99 && ty != primary_shooter) ? 28.0 : 58.0;
            if (ty == FIRE && best_dps < 0.99) w = 68.0;
            c += ax_turns[ty][PERMS[p][ty]] * w;
        }
        if (c < best_pincer_cost) best_pincer_cost = c;
    }
    if (best_pincer_cost < 1e8) {
        double raw_sum = 0.0;
        for (int ty = 0; ty < 3; ++ty) {
            if (!alive[ty]) continue;
            double w = (best_dps >= 0.99 && ty != primary_shooter) ? 28.0 : 58.0;
            if (ty == FIRE && best_dps < 0.99) w = 68.0;
            raw_sum += min_turns[ty] * w;
        }
        total -= (0.90 * best_pincer_cost + 0.10 * raw_sum);
    }

    // B) 基地防守（平滑按距离/DPS分级 + 提前拦截开阔图速推车）
    double def_urg = 1.0;
    if (s.base_hp[st] >= s.base_hp[en] + 5 && best_dps >= 0.99) def_urg = 0.70;
    else if (s.base_hp[st] <= s.base_hp[en] + 1) def_urg = 1.32;
    if (s.base_hp[st] <= 10) def_urg = std::max(def_urg, 1.55);

    int threats[3];
    double t_pen[3], t_w[3];
    int n_th = 0;

    for (int ty = 0; ty < 3; ++ty) {
        int eid = tank_id(en, ty);
        const Tank& et = s.tank[eid];
        if (!et.alive) continue;
        int ecs = (et.level >= 2) ? 1 : 0;
        const FireLineInfo& fl = mc.base_line[st][ecs][et.pos];
        int raw_d = mc.raw_base_dist[st][ecs][et.pos];
        int atk_d = mc.base_atk_dist[st][ecs][et.pos];
        double hp_scale = et.hp * 65.0;
        double pen = 0.0, w = 0.0;

        if (fl.dir >= 0 && fl.bricks == 0 && fl.steels == 0 && fl.dist <= 4) {
            double edps = base_lane_dps(s, eid, fl.dist);
            double dist_f = (fl.dist <= 2) ? 1.0 : 0.72;
            pen = (380.0 * dist_f + edps * 265.0 + hp_scale * dist_f) * def_urg;
            w = (fl.dist <= 2 ? 1.08 : 0.82) * def_urg;
            is_base_attacker[eid] = true;
        } else if (fl.dir >= 0 && fl.bricks == 0 && fl.steels == 0 && fl.dist <= 6) {
            double edps = base_lane_dps(s, eid, fl.dist);
            pen = (110.0 + edps * 120.0 + hp_scale * 0.25) * def_urg;
            w = 0.42 * def_urg;
            is_base_attacker[eid] = true;
        } else if (fl.dir >= 0 && fl.bricks == 1 && fl.steels == 0 && fl.dist <= 4) {
            pen = (275.0 + hp_scale * 0.55) * def_urg;
            w = 0.74 * def_urg;
            is_base_attacker[eid] = true;
        } else if (atk_d <= 9 || raw_d <= 10 || (et.level >= 1 && raw_d <= 12)) {
            // 识别开阔图直插我方侧翼的速推车（如 atk_d <= 9 代表离贴脸炮位仅 4 步！）
            double prox = (atk_d <= 8 || raw_d <= 8) ? 0.62 : 0.38;
            pen = (165.0 + (et.level >= 1 ? 65.0 : 0.0) + hp_scale * 0.30) * def_urg;
            w = prox * def_urg;
        }
        if (pen > 0.0) {
            threats[n_th] = eid;
            t_pen[n_th] = pen;
            t_w[n_th] = w;
            ++n_th;
        }
    }

    for (int a = 0; a < n_th; ++a)
        for (int b = a + 1; b < n_th; ++b)
            if (t_pen[b] > t_pen[a]) {
                std::swap(threats[a], threats[b]);
                std::swap(t_pen[a], t_pen[b]);
                std::swap(t_w[a], t_w[b]);
            }

    bool used_def[3] = {false, false, false};

    for (int th = 0; th < n_th; ++th) {
        total -= t_pen[th];
        if (th >= 2) continue;

        int eid = threats[th];
        int epos = s.tank[eid].pos;
        const int16_t* cd0 = g_bank.get_cell_dist(s, epos, false);
        const int16_t* cd1 = nullptr;

        int best_ty = -1;
        double best_sel = 1e9;
        double best_dturns = 22.0;
        bool best_close_shot = false;

        for (int ty = 0; ty < 3; ++ty) {
            if (used_def[ty] || !alive[ty]) continue;
            int tid = tank_id(st, ty);
            const Tank& t = s.tank[tid];
            int cs = (t.level >= 2) ? 1 : 0;
            if (cs && !cd1) cd1 = g_bank.get_cell_dist(s, epos, true);
            double speed_div = (ty == FAST) ? 1.65 : 1.0;
            int cd = (cs ? cd1 : cd0)[t.pos];
            double dturns = (cd < INF_DIST) ? std::min(22.0, cd / (2.0 * speed_div)) : 22.0;

            double sel = dturns;
            if (ty == primary_shooter && best_dps >= 0.99) sel += 8.0;
            else if (min_turns[ty] <= 3.0) sel += 5.0;

            bool close_shot = false;
            int dx = cell_x(t.pos) - cell_x(epos);
            int dy = cell_y(t.pos) - cell_y(epos);
            if (dx == 0 || dy == 0) {
                int dist = (dx == 0) ? std::abs(dy) : std::abs(dx);
                if (dist <= 4) {
                    int dir = (dx == 0) ? (dy > 0 ? UP : DOWN) : (dx > 0 ? LEFT : RIGHT);
                    RayHit rh = cast_ray(s, t.pos, dir, dist);
                    if (rh.tank == eid) close_shot = true;
                }
            }
            if (sel < best_sel) {
                best_sel = sel;
                best_ty = ty;
                best_dturns = dturns;
                best_close_shot = close_shot;
            }
        }

        if (best_ty >= 0) {
            used_def[best_ty] = true;
            total -= best_dturns * (102.0 * t_w[th]);
            if (best_close_shot) total += 185.0 * t_w[th];
        } else {
            total -= 22.0 * (102.0 * t_w[th]);
        }
    }

    // C) 自适应星星争夺（若敌方未深插我方半场且临近刷星，允许最多 2 车抢星赢下高手局；若敌方全员速推，则保留 2 车压制/拦截！）
    int min_en_raw = 99;
    for (int ety = 0; ety < 3; ++ety) {
        int eid = tank_id(en, ety);
        if (!s.tank[eid].alive) continue;
        int d = mc.raw_base_dist[st][s.tank[eid].level >= 2 ? 1 : 0][s.tank[eid].pos];
        if (d < min_en_raw) min_en_raw = d;
    }
    bool star_used[3] = {false, false, false};
    int pre_star_assigned = 0;
    int max_pre_stars = (n_th == 0 && min_en_raw >= 15 && next_sup <= 4) ? 2 : 1;
    for (int k = 0; k < s.n_supply; ++k) {
        bool has = ((s.star_mask >> k) & 1) != 0;
        if (!has && (next_sup > 5 || s.turn + next_sup >= s.P.max_turns - 10)) continue;
        if (!has && pre_star_assigned >= max_pre_stars) continue;

        // 计算对手非满级车到达该补给点的最短回合数（用于判断能否抢赢）
        double opp_min_t = 99.0;
        for (int ety = 0; ety < 3; ++ety) {
            int eid = tank_id(en, ety);
            const Tank& et = s.tank[eid];
            if (!et.alive || et.level >= s.P.max_level) continue;
            int ecs = (et.level >= 2) ? 1 : 0;
            int esd = mc.supply_dist[k][ecs][et.pos];
            if (esd < INF_DIST) {
                double eturns = esd / (2.0 * (ety == FAST ? 1.65 : 1.0));
                if (eturns < opp_min_t) opp_min_t = eturns;
            }
        }

        int best_ty = -1;
        double best_sc = 0.0;
        for (int ty = 0; ty < 3; ++ty) {
            if (star_used[ty] || used_def[ty] || !alive[ty]) continue;
            if (ty == primary_shooter && best_dps >= 0.99) continue;
            int tid = tank_id(st, ty);
            const Tank& t = s.tank[tid];
            if (t.level >= s.P.max_level) continue;

            int cs = (t.level >= 2) ? 1 : 0;
            int sd = mc.supply_dist[k][cs][t.pos];
            if (sd >= INF_DIST) continue;
            double speed_div = (ty == FAST) ? 1.65 : 1.0;
            double turns = sd / (2.0 * speed_div);

            double sc = 0.0;
            if (has) {
                if (turns <= 5.5) {
                    double lv_b = (ty == FIRE && t.level == 0) ? 130.0 : (t.level == 0 ? 50.0 : 0.0);
                    sc = 505.0 + lv_b - turns * 82.0;
                    if (turns <= 1.2) sc += 160.0;
                    if (turns + 0.4 < opp_min_t) sc += 75.0; // 先手必抢！
                    else if (opp_min_t <= 1.3 && turns >= 2.5) sc *= 0.45; // 对手下回合必吃，别白跑！
                }
            } else {
                if (turns <= next_sup + 1.5 && turns <= 5.0) {
                    double urg = (6.0 - next_sup) / 5.0;
                    double lv_b = (ty == FIRE && t.level == 0) ? 85.0 : (ty == FAST && t.level == 0 ? 40.0 : 0.0);
                    sc = (255.0 + lv_b) * (0.35 + 0.65 * urg) - turns * 46.0;
                }
            }
            if (sc > best_sc) {
                best_sc = sc;
                best_ty = ty;
            }
        }
        if (best_ty >= 0) {
            star_used[best_ty] = true;
            if (!has) ++pre_star_assigned;
            total += best_sc;
        }
    }

    return total;
}

static double evaluate(const State& s, int me) {
    const int opp = 1 - me;

    if (s.done) {
        if (s.winner == me) return 1000000.0 - s.turn * 10.0;
        if (s.winner == opp) return -1000000.0 + s.turn * 10.0;
        return 0.0;
    }

    const MapEntry& mc = g_bank.get(s);

    double score = 0.0;

    // 1) 基地血量（绝对核心）+ 残血紧迫度
    const int hp_me = s.base_hp[me];
    const int hp_opp = s.base_hp[opp];
    score += (hp_me - hp_opp) * 1600.0;
    score += 4800.0 / (hp_opp + 3.0) - 4800.0 / (hp_me + 3.0);

    // 2) 记分牌（残局或同血冲刺时提升击杀/吃星决胜权重）
    double late_factor = 1.0 + (s.turn > 180 ? (s.turn - 180) / 90.0 : 0.0);
    if (std::abs(hp_me - hp_opp) <= 2 && std::min(hp_me, hp_opp) <= 8) late_factor += 0.65;
    score += (s.kills[me] - s.kills[opp]) * (235.0 * late_factor);
    score += (s.stars_eaten[me] - s.stars_eaten[opp]) * (62.0 * late_factor);

    // 3) 围墙与开放方向
    score += (mc.ring_bricks[me] - mc.ring_bricks[opp]) * 100.0;
    score += (mc.open_base_dirs[opp] - mc.open_base_dirs[me]) * 130.0;

    // 4) 双方宏观策略分
    bool is_base_attacker[6] = {};
    score += eval_side_macro(s, mc, me, is_base_attacker) - eval_side_macro(s, mc, opp, is_base_attacker);

    // 5) 场上子弹精确前瞻
    bool has_close_siege[2] = {false, false};
    for (int i = 0; i < 6; ++i) {
        if (!s.tank[i].alive || !can_fire(s, i)) continue;
        int target_st = 1 - seat_of(i);
        const FireLineInfo& fl = mc.base_line[target_st][s.tank[i].level >= 2 ? 1 : 0][s.tank[i].pos];
        if (fl.dir >= 0 && fl.bricks == 0 && fl.steels == 0 && fl.dist <= 2) {
            RayHit rh = cast_ray(s, s.tank[i].pos, fl.dir, fl.dist);
            if (rh.tank < 0) has_close_siege[target_st] = true;
        }
    }
    bool base_hit_next[2] = {false, false};
    bool base_hit_2t[2] = {false, false};

    for (int k = 0; k < s.n_bullets; ++k) {
        const Bullet& b = s.bullet[k];
        int bseat = seat_of(b.owner);
        int c = b.pos;
        for (int step = 1; step <= 6; ++step) {
            c += DIR_DELTA[b.dir];
            uint8_t g = s.grid[c];
            if (g == OUTSIDE) break;
            if (g == EMPTY) {
                int v = tank_at(s, c);
                if (v >= 0) {
                    int vseat = seat_of(v);
                    double v_sign = (vseat == me) ? -1.0 : 1.0;
                    bool can_cancel = can_fire(s, v);
                    int p1 = (b.dir < 2) ? LEFT : UP;
                    int p2 = p1 ^ 1;
                    bool can_dodge = (s.grid[c + DIR_DELTA[p1]] == EMPTY && tank_at(s, c + DIR_DELTA[p1]) < 0) ||
                                     (s.grid[c + DIR_DELTA[p2]] == EMPTY && tank_at(s, c + DIR_DELTA[p2]) < 0);
                    double atk_disrupt = is_base_attacker[v] ? (step <= 2 ? 180.0 : 65.0) : 0.0;
                    if (step <= 2) {
                        double dmg_val = (s.tank[v].hp <= 1) ? 535.0 : 265.0;
                        if (s.tank[v].level >= 1 && s.tank[v].hp <= 1) dmg_val += 390.0;
                        if (!can_cancel && !can_dodge) score += v_sign * (dmg_val * 0.92 + atk_disrupt);
                        else if (!can_cancel || !can_dodge) score += v_sign * (dmg_val * 0.36 + atk_disrupt);
                        else score += v_sign * (52.0 + atk_disrupt);
                    } else if (step <= 4) {
                        score += v_sign * (((!can_cancel && !can_dodge) ? 95.0 : 24.0) + atk_disrupt);
                    }
                    break;
                }
            } else if (g == WATER) {
                continue;
            } else if (g == BRICK) {
                if (step <= 4) {
                    const FireLineInfo& fl_opp = mc.base_line[opp][0][c];
                    const FireLineInfo& fl_me = mc.base_line[me][0][c];
                    if (fl_opp.dir >= 0 && fl_opp.dist <= 3) score += (step <= 2) ? 190.0 : 95.0;
                    else if (fl_me.dir >= 0 && fl_me.dist <= 3) score -= (step <= 2) ? 205.0 : 100.0;
                    else if (step <= 2) {
                        int en_b = 1 - bseat;
                        double sgn = (bseat == me) ? 1.0 : -1.0;
                        if (mc.base_atk_dist[en_b][0][c] < mc.base_atk_dist[en_b][0][b.pos]) {
                            score += sgn * 60.0;
                        }
                    }
                }
                break;
            } else if (g == STEEL) {
                if (b.steel && step <= 4 && mc.steel_built) {
                    const FireLineInfo& fl_opp = mc.base_line[opp][1][c];
                    const FireLineInfo& fl_me = mc.base_line[me][1][c];
                    if (fl_opp.dir >= 0 && fl_opp.dist <= 4) score += 235.0;
                    else if (fl_me.dir >= 0 && fl_me.dist <= 4) score -= 250.0;
                    else if (step <= 2) {
                        int en_b = 1 - bseat;
                        double sgn = (bseat == me) ? 1.0 : -1.0;
                        if (mc.base_atk_dist[en_b][1][c] < mc.base_atk_dist[en_b][1][b.pos]) {
                            score += sgn * 80.0;
                        }
                    }
                }
                break;
            } else {
                int hit_seat = g - BASE0;
                if (step <= 2) {
                    if (!base_hit_next[hit_seat]) {
                        base_hit_next[hit_seat] = true;
                        double val = (hit_seat == opp) ? 1280.0 : -1330.0;
                        if (s.base_hp[hit_seat] <= 4) val *= 1.35;
                        score += val;
                    }
                } else if (step <= 4) {
                    if (!base_hit_next[hit_seat] && !base_hit_2t[hit_seat]) {
                        base_hit_2t[hit_seat] = true;
                        double mult = has_close_siege[hit_seat] ? 0.35 : 1.0;
                        score += ((hit_seat == opp) ? 540.0 : -560.0) * mult;
                    }
                }
                break;
            }
        }
    }

    // 6) 双方坦克材质、复活防踩、近距对枪与装填掩体保护
    for (int i = 0; i < 6; ++i) {
        const Tank& t = s.tank[i];
        const int st = seat_of(i);
        const int en = 1 - st;
        const int ty = type_of(i);
        const double sign = (st == me) ? 1.0 : -1.0;

        if (!t.alive) {
            int rin = respawn_in(s, i);
            score += sign * (-530.0 - rin * 85.0);
            continue;
        }

        double mat = t.hp * 265.0;
        if (t.level >= 1) mat += (ty == FIRE) ? 545.0 : 365.0;
        if (t.level >= 2) mat += 255.0 + (mc.total_steels >= 12 ? 170.0 : 0.0);

        bool my_ready = can_fire(s, i);
        if (my_ready) mat += 5.0;
        else mat -= 2.0 * reload_left(s, i);

        for (int j = 0; j < 6; ++j) {
            if (!s.tank[j].alive && t.pos == s.spawn[j]) {
                int rin = respawn_in(s, j);
                if (seat_of(j) != st) {
                    if (rin == 1) mat -= (1350.0 + t.hp * 265.0 + t.level * 360.0);
                    else if (rin == 2) mat -= 250.0;
                } else {
                    if (rin == 1) mat -= 400.0;
                }
            }
        }

        for (int dir = 0; dir < 4; ++dir) {
            RayHit rh = cast_ray(s, t.pos, dir, 6);
            if (rh.tank >= 0 && seat_of(rh.tank) == en) {
                const Tank& et = s.tank[rh.tank];
                bool en_ready = can_fire(s, rh.tank);
                if (my_ready) {
                    if (rh.dist <= 2) {
                        if (!en_ready) mat += (et.hp <= 1 ? 210.0 : 95.0);
                        else if (t.hp > et.hp || (ty == FIRE && t.level >= 1 && bullet_cap(s, rh.tank) == 1)) mat += 55.0;
                    } else if (rh.dist <= 4 && !en_ready) {
                        mat += 48.0;
                    }
                }
                // 掩体保命：若我方仅剩 1 血（尤其带等级！）且无法开炮，停在敌方就绪坦克的近距炮线上极度危险！
                if (!my_ready && en_ready && t.hp == 1 && rh.dist <= 3) {
                    int p1 = (dir < 2) ? LEFT : UP;
                    int p2 = p1 ^ 1;
                    int esc = (s.grid[t.pos + DIR_DELTA[p1]] == EMPTY && tank_at(s, t.pos + DIR_DELTA[p1]) < 0) +
                              (s.grid[t.pos + DIR_DELTA[p2]] == EMPTY && tank_at(s, t.pos + DIR_DELTA[p2]) < 0);
                    if (esc == 0) mat -= (t.level >= 1 ? 240.0 : 120.0);
                    else if (esc == 1 && rh.dist <= 2) mat -= (t.level >= 1 ? 110.0 : 45.0);
                }
            }
        }

        score += sign * mat;
    }

    return score;
}

// ====================================================================
// 3. 候选命令裁剪 & 快速启发式 & 坐标上升
// ====================================================================

static bool is_bad_fire(const State& s, const MapEntry& mc, int tid, Cmd c) {
    if (!is_fire(c)) return false;
    int dir = c - 5;
    int st = seat_of(tid);
    const Tank& t = s.tank[tid];
    RayHit rh = cast_ray(s, t.pos, dir, 15);
    if (rh.tank < 0 && rh.terrain == BASE0 + st) return true;
    if (rh.tank >= 0 && seat_of(rh.tank) == st && rh.dist <= 2) return true;
    if (rh.tank < 0 && rh.terrain == BRICK) {
        const FireLineInfo& fl = mc.base_line[st][0][rh.cell];
        if (fl.dir >= 0 && fl.dist == 1) {
            bool enemy_bullet = false;
            for (int k = 0; k < s.n_bullets; ++k) {
                const Bullet& b = s.bullet[k];
                if (b.dir == (dir ^ 1) && seat_of(b.owner) != st) {
                    int bx = cell_x(b.pos), by = cell_y(b.pos);
                    int tx = cell_x(t.pos), ty = cell_y(t.pos);
                    if ((dir < 2 && bx == tx) || (dir >= 2 && by == ty)) enemy_bullet = true;
                }
            }
            if (!enemy_bullet) return true;
        }
    }
    return false;
}

static int pruned_commands(const State& s, const MapEntry& mc, int tid, Cmd* out, bool fast_mode) {
    Cmd raw[N_CMDS];
    int n = legal_commands(s, tid, raw);
    if (!s.tank[tid].alive) {
        out[0] = STAY;
        return 1;
    }
    int ty = type_of(tid);
    int m = 0;
    bool under_bullet = false;
    if (ty == FAST && fast_mode) {
        int pos = s.tank[tid].pos;
        int en_st = 1 - seat_of(tid);
        for (int k = 0; k < s.n_bullets; ++k) {
            if (manhattan(s.bullet[k].pos, pos) <= 5) { under_bullet = true; break; }
        }
        if (!under_bullet) {
            for (int et = 0; et < 3; ++et) {
                int eid = tank_id(en_st, et);
                if (s.tank[eid].alive && manhattan(s.tank[eid].pos, pos) <= 3) { under_bullet = true; break; }
            }
        }
    }

    for (int k = 0; k < n; ++k) {
        Cmd c = raw[k];
        if (n > 2 && is_bad_fire(s, mc, tid, c)) continue;
        if (fast_mode && ty == FAST && is_move2(c)) {
            int d1 = (c - 9) >> 2;
            int d2 = (c - 9) & 3;
            if (!under_bullet) {
                if (d2 == (d1 ^ 1)) continue;
                int mid = s.tank[tid].pos + DIR_DELTA[d1];
                if (s.grid[mid] != EMPTY) continue;
                int dst = mid + DIR_DELTA[d2];
                if (s.grid[dst] != EMPTY) continue;
            }
        }
        out[m++] = c;
    }
    if (m == 0) out[m++] = STAY;
    return m;
}

struct ScoredCmd {
    Cmd cmd;
    double val;
};

static int rank_tank_cmds(const State& s, int seat, int ty,
                          const Orders& base_mine, const Orders& base_opp,
                          ScoredCmd* out, int max_out) {
    const int tid = tank_id(seat, ty);
    if (!s.tank[tid].alive) {
        out[0] = {STAY, 0.0};
        return 1;
    }
    const MapEntry& mc = g_bank.get(s);
    Cmd list[N_CMDS];
    int n = pruned_commands(s, mc, tid, list, false);
    ScoredCmd tmp[N_CMDS];
    int m = 0;

    for (int k = 0; k < n; ++k) {
        Orders o = base_mine;
        o.cmd[ty] = list[k];
        State ns = s;
        sim_step(ns, seat, o, base_opp);
        tmp[m++] = {list[k], evaluate(ns, seat)};
        if (check_stop()) break;
    }
    if (m == 0) {
        out[0] = {STAY, -1e9};
        return 1;
    }
    std::sort(tmp, tmp + m, [](const ScoredCmd& a, const ScoredCmd& b) { return a.val > b.val; });
    int keep = std::min(m, max_out);
    for (int k = 0; k < keep; ++k) out[k] = tmp[k];
    return keep;
}

static Orders coord_ascent(const State& s, int seat, Orders cur, const Orders& opp_ord,
                           int sweeps, bool fast_mode, double* out_val = nullptr) {
    double best_v = -1e18;
    static constexpr int ORDER[3] = {FIRE, FAST, ARMOR};
    const MapEntry& mc = g_bank.get(s);
    for (int sw = 0; sw < sweeps; ++sw) {
        bool changed = false;
        for (int idx = 0; idx < 3; ++idx) {
            int ty = ORDER[idx];
            int tid = tank_id(seat, ty);
            if (!s.tank[tid].alive) continue;
            Cmd list[N_CMDS];
            int n = pruned_commands(s, mc, tid, list, fast_mode);
            Cmd best_c = cur.cmd[ty];
            double local_best = -1e18;
            for (int k = 0; k < n; ++k) {
                Orders cand = cur;
                cand.cmd[ty] = list[k];
                State ns = s;
                sim_step(ns, seat, cand, opp_ord);
                double v = evaluate(ns, seat);
                if (v > local_best) {
                    local_best = v;
                    best_c = list[k];
                }
                if (check_stop()) break;
            }
            if (best_c != cur.cmd[ty]) {
                cur.cmd[ty] = best_c;
                changed = true;
            }
            best_v = local_best;
            if (check_stop()) break;
        }
        if (!changed || check_stop()) break;
    }
    if (out_val) *out_val = best_v;
    return cur;
}

static Orders sniper_heuristic_orders(const State& s, int seat) {
    Orders o;
    const int en = 1 - seat;
    const MapEntry& mc = g_bank.get(s);
    const int* dirs = SYM_DIRS[seat];
    for (int ty = 0; ty < 3; ++ty) {
        int tid = tank_id(seat, ty);
        const Tank& t = s.tank[tid];
        if (!t.alive || !can_fire(s, tid)) continue;
        int best_dir = -1, best_pri = 0;
        for (int k = 0; k < 4; ++k) {
            int d = dirs[k];
            if (is_bad_fire(s, mc, tid, cmd_fire(d))) continue;
            RayHit rh = cast_ray(s, t.pos, d, 10);
            int pri = 0;
            if (rh.tank >= 0 && seat_of(rh.tank) == en) pri = 100 - rh.dist * 5;
            else if (rh.tank < 0 && rh.terrain == BASE0 + en) pri = 95 - rh.dist * 4;
            if (pri > best_pri) { best_pri = pri; best_dir = d; }
        }
        if (best_dir >= 0) o.cmd[ty] = cmd_fire(best_dir);
    }
    return o;
}

static Orders fast_heuristic_orders(const State& s, int seat, bool aggressive_rush = false) {
    Orders o;
    const int en = 1 - seat;
    const MapEntry& mc = g_bank.get(s);
    int next_sup = turns_to_next_supply(s);
    const int* dirs = SYM_DIRS[seat];

    static constexpr int PERMS[6][3] = {
        {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}
    };
    int ax_cost[3][3];
    for (int ty = 0; ty < 3; ++ty) {
        int tid = tank_id(seat, ty);
        for (int ax = 0; ax < 3; ++ax) ax_cost[ty][ax] = 0;
        if (!s.tank[tid].alive) continue;
        int cs = s.tank[tid].level >= 2 ? 1 : 0;
        for (int ax = 0; ax < 3; ++ax) {
            ax_cost[ty][ax] = mc.axis_atk_dist[en][ax][cs][s.tank[tid].pos];
            if (ty == FAST && s.tank[tid].level == 0 && ax == 2) ax_cost[ty][ax] += 4;
        }
        const FireLineInfo& fl = mc.base_line[en][cs][s.tank[tid].pos];
        if (fl.dir >= 0 && fl.dist <= 4) {
            RayHit rh = cast_ray(s, s.tank[tid].pos, fl.dir, fl.dist);
            if (rh.tank >= 0 && seat_of(rh.tank) == seat) ax_cost[ty][fl.axis] += 24;
        }
    }
    int assigned_ax[3] = {0, 1, 2};
    {
        int best_p = 0, best_sum = 1e9;
        for (int p = 0; p < 6; ++p) {
            int sum = ax_cost[0][PERMS[p][0]] + ax_cost[1][PERMS[p][1]] + ax_cost[2][PERMS[p][2]];
            if (sum < best_sum) { best_sum = sum; best_p = p; }
        }
        for (int ty = 0; ty < 3; ++ty) assigned_ax[ty] = PERMS[best_p][ty];
    }

    int main_threat = -1, best_sev = 0;
    if (!aggressive_rush) {
        for (int ty = 0; ty < 3; ++ty) {
            int eid = tank_id(en, ty);
            if (!s.tank[eid].alive) continue;
            int ecs = s.tank[eid].level >= 2 ? 1 : 0;
            const FireLineInfo& fl = mc.base_line[seat][ecs][s.tank[eid].pos];
            int sev = (fl.dir >= 0 && fl.bricks == 0 && fl.dist <= 5) ? 3 : ((fl.dir >= 0 && fl.bricks == 1 && fl.dist <= 4) ? 2 : 0);
            if (sev == 0 && (mc.base_atk_dist[seat][ecs][s.tank[eid].pos] <= 9 || mc.raw_base_dist[seat][0][s.tank[eid].pos] <= 10)) sev = 1;
            if (sev > best_sev) { best_sev = sev; main_threat = eid; }
        }
    }
    int def_ty = -1;
    if (main_threat >= 0) {
        const int16_t* cd = g_bank.get_cell_dist(s, s.tank[main_threat].pos, false);
        int best_hd = INF_DIST;
        for (int ty = 0; ty < 3; ++ty) {
            int tid = tank_id(seat, ty);
            if (!s.tank[tid].alive) continue;
            int d = cd[s.tank[tid].pos];
            if (mc.base_atk_dist[en][0][s.tank[tid].pos] <= 5) d += 14;
            if (ty == FAST) d = (d * 2) / 3;
            if (d < best_hd) { best_hd = d; def_ty = ty; }
        }
    }

    for (int ty = 0; ty < 3; ++ty) {
        int tid = tank_id(seat, ty);
        const Tank& t = s.tank[tid];
        if (!t.alive) continue;
        bool ready = can_fire(s, tid);
        int cs = (t.level >= 2) ? 1 : 0;

        int danger_dir = -1;
        for (int k = 0; k < s.n_bullets; ++k) {
            const Bullet& b = s.bullet[k];
            int c = b.pos;
            for (int stp = 1; stp <= 2; ++stp) {
                c += DIR_DELTA[b.dir];
                if (c == t.pos) { danger_dir = b.dir; break; }
                if (s.grid[c] != EMPTY && s.grid[c] != WATER) break;
            }
            if (danger_dir >= 0) break;
        }
        if (danger_dir >= 0) {
            if (ready && !is_bad_fire(s, mc, tid, cmd_fire(danger_dir ^ 1))) {
                o.cmd[ty] = cmd_fire(danger_dir ^ 1);
                continue;
            }
            int p1 = (danger_dir < 2) ? LEFT : UP;
            int p2 = p1 ^ 1;
            if (s.grid[t.pos + DIR_DELTA[p1]] == EMPTY && tank_at(s, t.pos + DIR_DELTA[p1]) < 0) {
                o.cmd[ty] = cmd_move(p1);
                continue;
            }
            if (s.grid[t.pos + DIR_DELTA[p2]] == EMPTY && tank_at(s, t.pos + DIR_DELTA[p2]) < 0) {
                o.cmd[ty] = cmd_move(p2);
                continue;
            }
        }

        if (ready) {
            int shoot_dir = -1;
            for (int k = 0; k < 4; ++k) {
                int d = dirs[k];
                RayHit rh = cast_ray(s, t.pos, d, 5);
                if (rh.tank >= 0 && seat_of(rh.tank) == en && rh.dist <= 4) {
                    shoot_dir = d;
                    break;
                }
            }
            if (shoot_dir < 0 && ty != def_ty) {
                const FireLineInfo& fl = mc.base_line[en][cs][t.pos];
                int max_base_shoot = (ty == FIRE && t.level >= 1) ? 4 : 3;
                if (fl.dir >= 0 && fl.bricks <= 1 && fl.dist <= max_base_shoot) {
                    RayHit rh = cast_ray(s, t.pos, fl.dir, fl.dist);
                    if (!(rh.tank >= 0 && seat_of(rh.tank) == seat)) shoot_dir = fl.dir;
                }
            }
            if (shoot_dir >= 0 && !is_bad_fire(s, mc, tid, cmd_fire(shoot_dir))) {
                o.cmd[ty] = cmd_fire(shoot_dir);
                continue;
            }
        }

        const int16_t* dmap = mc.axis_atk_dist[en][assigned_ax[ty]][cs];
        if (ty == def_ty && main_threat >= 0) {
            dmap = g_bank.get_cell_dist(s, s.tank[main_threat].pos, cs == 1);
        } else if (!aggressive_rush && t.level < s.P.max_level) {
            int best_k = -1, best_sd = INF_DIST;
            for (int k = 0; k < s.n_supply; ++k) {
                bool has = ((s.star_mask >> k) & 1) != 0;
                if (has || next_sup <= 4) {
                    int sd = mc.supply_dist[k][cs][t.pos];
                    if (sd < best_sd && sd <= (has ? 10 : 8)) {
                        best_sd = sd;
                        best_k = k;
                    }
                }
            }
            if (best_k >= 0) dmap = mc.supply_dist[best_k][cs];
        }

        int best_d = -1, best_v = dmap[t.pos] + 1;
        for (int k = 0; k < 4; ++k) {
            int d = dirs[k];
            int nc = t.pos + DIR_DELTA[d];
            int v = dmap[nc];
            if (s.grid[nc] == EMPTY && tank_at(s, nc) >= 0) v += 6;
            if (v < best_v) {
                best_v = v;
                best_d = d;
            }
        }
        if (best_d >= 0) {
            int nc = t.pos + DIR_DELTA[best_d];
            if (s.grid[nc] == BRICK || (s.grid[nc] == STEEL && cs == 1)) {
                if (ready && !is_bad_fire(s, mc, tid, cmd_fire(best_d))) o.cmd[ty] = cmd_fire(best_d);
            } else if (s.grid[nc] == EMPTY && tank_at(s, nc) < 0) {
                if (ty == FAST) {
                    int best_d2 = -1, best_v2 = dmap[nc];
                    for (int k2 = 0; k2 < 4; ++k2) {
                        int d2 = dirs[k2];
                        int nc2 = nc + DIR_DELTA[d2];
                        if (s.grid[nc2] == EMPTY && tank_at(s, nc2) < 0 && dmap[nc2] < best_v2) {
                            best_v2 = dmap[nc2];
                            best_d2 = d2;
                        }
                    }
                    o.cmd[ty] = (best_d2 >= 0) ? cmd_move2(best_d, best_d2) : cmd_move(best_d);
                } else {
                    o.cmd[ty] = cmd_move(best_d);
                }
            }
        }
    }
    return o;
}

// ====================================================================
// 4. 纳什均衡求解 & 合理支撑集动作选择 & 精准 2-Ply 同时博弈
// ====================================================================

static constexpr int MAX_POOL = 42;

struct NashResult {
    double value = 0.0;
    double p[MAX_POOL] = {};
    double q[MAX_POOL] = {};
};

static NashResult solve_nash(const double mat[MAX_POOL][MAX_POOL], int nr, int nc, int iters = 200) {
    NashResult res;
    if (nr <= 0 || nc <= 0) return res;
    if (nr == 1 && nc == 1) {
        res.p[0] = 1.0;
        res.q[0] = 1.0;
        res.value = mat[0][0];
        return res;
    }

    double reg_r[MAX_POOL] = {}, reg_c[MAX_POOL] = {};
    double sum_p[MAX_POOL] = {}, sum_q[MAX_POOL] = {};
    double cur_p[MAX_POOL], cur_q[MAX_POOL];
    for (int i = 0; i < nr; ++i) cur_p[i] = 1.0 / nr;
    for (int j = 0; j < nc; ++j) cur_q[j] = 1.0 / nc;

    double row_u[MAX_POOL], col_u[MAX_POOL];
    for (int it = 1; it <= iters; ++it) {
        double ev = 0.0;
        for (int i = 0; i < nr; ++i) {
            double s = 0.0;
            for (int j = 0; j < nc; ++j) s += mat[i][j] * cur_q[j];
            row_u[i] = s;
            ev += cur_p[i] * s;
        }
        for (int j = 0; j < nc; ++j) {
            double s = 0.0;
            for (int i = 0; i < nr; ++i) s += mat[i][j] * cur_p[i];
            col_u[j] = s;
        }
        double sp = 0.0, sq = 0.0;
        for (int i = 0; i < nr; ++i) {
            reg_r[i] = std::max(0.0, reg_r[i] + (row_u[i] - ev));
            sp += reg_r[i];
        }
        for (int j = 0; j < nc; ++j) {
            reg_c[j] = std::max(0.0, reg_c[j] + (ev - col_u[j]));
            sq += reg_c[j];
        }
        double w = (it > iters / 5) ? double(it) : 0.1;
        for (int i = 0; i < nr; ++i) {
            sum_p[i] += w * cur_p[i];
            cur_p[i] = (sp > 1e-12) ? (reg_r[i] / sp) : (1.0 / nr);
        }
        for (int j = 0; j < nc; ++j) {
            sum_q[j] += w * cur_q[j];
            cur_q[j] = (sq > 1e-12) ? (reg_c[j] / sq) : (1.0 / nc);
        }
    }

    double tot_p = 0.0, tot_q = 0.0;
    for (int i = 0; i < nr; ++i) tot_p += sum_p[i];
    for (int j = 0; j < nc; ++j) tot_q += sum_q[j];
    for (int i = 0; i < nr; ++i) res.p[i] = (tot_p > 0) ? (sum_p[i] / tot_p) : (1.0 / nr);
    for (int j = 0; j < nc; ++j) res.q[j] = (tot_q > 0) ? (sum_q[j] / tot_q) : (1.0 / nc);

    double v = 0.0;
    for (int i = 0; i < nr; ++i)
        for (int j = 0; j < nc; ++j) v += res.p[i] * res.q[j] * mat[i][j];
    res.value = v;
    return res;
}

static Orders sanitize_orders(const State& s, int /*me*/, Orders o) {
    for (int ty = 0; ty < 3; ++ty) {
        if (o.cmd[ty] >= N_CMDS) o.cmd[ty] = STAY;
        if (is_move2(o.cmd[ty]) && s.P.types[ty].speed < 2) {
            o.cmd[ty] = cmd_move((o.cmd[ty] - 9) >> 2);
        }
    }
    return o;
}

static double eval_fast_ply2(const State& s1, int me) {
    if (s1.done) return evaluate(s1, me);
    const int opp = 1 - me;

    Orders my_c[2], op_c[2];
    int nm = 0, no = 0;
    Orders hm0 = fast_heuristic_orders(s1, me, false);
    Orders hm1 = fast_heuristic_orders(s1, me, true);
    Orders ho0 = fast_heuristic_orders(s1, opp, false);
    Orders ho1 = fast_heuristic_orders(s1, opp, true);

    my_c[nm++] = hm0;
    if (!(hm1 == hm0)) my_c[nm++] = hm1;
    op_c[no++] = ho0;
    if (!(ho1 == ho0)) op_c[no++] = ho1;

    double sub_m[MAX_POOL][MAX_POOL];
    for (int i = 0; i < nm; ++i) {
        for (int j = 0; j < no; ++j) {
            State s2 = s1;
            sim_step(s2, me, my_c[i], op_c[j]);
            sub_m[i][j] = evaluate(s2, me);
            if (check_stop()) return evaluate(s1, me);
        }
    }
    NashResult nr = solve_nash(sub_m, nm, no, 25);
    return nr.value;
}

static double eval_exact_ply2(const State& s1, int me, int sweeps, bool add_sniper) {
    if (s1.done) return evaluate(s1, me);
    const int opp = 1 - me;

    Orders h_my = fast_heuristic_orders(s1, me, false);
    Orders h_op = fast_heuristic_orders(s1, opp, false);

    Orders my1 = coord_ascent(s1, me, h_my, h_op, sweeps, true);
    if (check_stop()) return evaluate(s1, me);
    Orders op1 = coord_ascent(s1, opp, h_op, my1, sweeps, true);
    if (check_stop()) return evaluate(s1, me);
    Orders my2 = (sweeps >= 2) ? coord_ascent(s1, me, my1, op1, 1, true) : my1;
    if (check_stop()) return evaluate(s1, me);

    Orders my_c[3], op_c[3];
    int nm = 0, no = 0;
    auto push_u = [](Orders* arr, int& n, const Orders& o) {
        for (int i = 0; i < n; ++i) if (arr[i] == o) return;
        arr[n++] = o;
    };
    push_u(my_c, nm, my2);
    push_u(my_c, nm, my1);
    if (nm < 3) push_u(my_c, nm, h_my);

    push_u(op_c, no, op1);
    push_u(op_c, no, h_op);
    if (add_sniper && no < 3) push_u(op_c, no, sniper_heuristic_orders(s1, opp));
    if (no < 3) push_u(op_c, no, fast_heuristic_orders(s1, opp, true));

    double sub_m[MAX_POOL][MAX_POOL];
    for (int i = 0; i < nm; ++i) {
        for (int j = 0; j < no; ++j) {
            State s2 = s1;
            sim_step(s2, me, my_c[i], op_c[j]);
            double v2 = evaluate(s2, me);
            if (!s2.done && s2.n_bullets > 0 && !check_stop()) {
                State s3 = s2;
                Orders rm = fast_heuristic_orders(s3, me, false);
                Orders ro = fast_heuristic_orders(s3, opp, false);
                sim_step(s3, me, rm, ro);
                v2 = 0.45 * evaluate(s3, me) + 0.55 * v2;
            }
            sub_m[i][j] = v2;
            if (check_stop()) return evaluate(s1, me);
        }
    }
    NashResult nr = solve_nash(sub_m, nm, no, 30);
    return nr.value;
}

// ====================================================================
// 5. 主决策流程
// ====================================================================

static void add_unique_order(Orders* pool, int& n, int cap, const Orders& o) {
    if (n >= cap) return;
    for (int i = 0; i < n; ++i)
        if (pool[i] == o) return;
    pool[n++] = o;
}

static uint64_t state_fingerprint(const State& s) {
    uint64_t h = s.wall_hash ^ (uint64_t(s.base_hp[0]) << 8) ^ (uint64_t(s.base_hp[1]) << 16) ^
                 (uint64_t(s.star_mask) << 24);
    for (int i = 0; i < 6; ++i) {
        uint64_t v = uint64_t(s.tank[i].pos) ^ (uint64_t(s.tank[i].hp) << 10) ^ (uint64_t(s.tank[i].level) << 16);
        h ^= v * (0x9E3779B97F4A7C15ULL + uint64_t(i) * 0xBF58476D1CE4E5B9ULL);
        h = (h << 13) | (h >> 51);
    }
    return h;
}

static uint64_t g_recent_hashes[16] = {};
static int g_recent_len = 0;
static int g_last_hp_sum = 48;
static int g_quiet_base_turns = 0;

static void reset_game(const State& s, int /*me*/) {
    g_bank.clear();
    g_bank.get(s);
    g_recent_len = 0;
    g_last_hp_sum = s.base_hp[0] + s.base_hp[1];
    g_quiet_base_turns = 0;
}

static Orders compute_decision(const State& s, int me) {
    g_nodes = 0;
    g_stop = false;
    g_wall_start = std::chrono::steady_clock::now();
    if (s.turn == 0) {
        double left = budget_left();
        g_turn_budget_floor = std::max(TIME_MARGIN_MS, left - MAX_FIRST_TURN_USE_MS);
        g_wall_limit_ms = WALL_FIRST_LIMIT_MS;
    } else {
        g_turn_budget_floor = TIME_MARGIN_MS;
        g_wall_limit_ms = WALL_TURN_LIMIT_MS;
    }

    g_bank.get(s);
    const int opp = 1 - me;

    int cur_hp_sum = s.base_hp[0] + s.base_hp[1];
    if (cur_hp_sum < g_last_hp_sum) {
        g_last_hp_sum = cur_hp_sum;
        g_quiet_base_turns = 0;
    } else {
        ++g_quiet_base_turns;
    }
    const double rep_pen = (g_quiet_base_turns >= 6) ? 110.0 : 55.0;

    Orders stay_ord{};
    Orders h_my = fast_heuristic_orders(s, me, false);
    Orders h_my_rush = fast_heuristic_orders(s, me, true);
    Orders h_op = fast_heuristic_orders(s, opp, false);
    Orders h_op_rush = fast_heuristic_orders(s, opp, true);
    Orders op_sniper = sniper_heuristic_orders(s, opp);

    Orders my_br0 = coord_ascent(s, me, h_my, h_op, 2, false);
    Orders op_br0 = coord_ascent(s, opp, h_op, my_br0, 2, false);
    Orders my_br1 = coord_ascent(s, me, my_br0, op_br0, 2, false);
    Orders op_br1 = coord_ascent(s, opp, op_br0, my_br1, 1, false);
    Orders my_br_rush = coord_ascent(s, me, h_my_rush, h_op_rush, 1, true);
    Orders my_br_sniper = coord_ascent(s, me, my_br1, op_sniper, 1, true);

    ScoredCmd my_top[3][8], op_top[3][8];
    int my_top_n[3], op_top_n[3];
    for (int ty = 0; ty < 3; ++ty)
        my_top_n[ty] = rank_tank_cmds(s, me, ty, my_br1, op_br0, my_top[ty], (ty == FAST) ? 7 : 5);
    for (int ty = 0; ty < 3; ++ty)
        op_top_n[ty] = rank_tank_cmds(s, opp, ty, op_br0, my_br1, op_top[ty], (ty == FAST) ? 6 : 4);

    Orders my_pool[MAX_POOL], op_pool[MAX_POOL];
    int n_my = 0, n_op = 0;
    const int CAP_MY = 36;
    const int CAP_OP = 24;

    add_unique_order(my_pool, n_my, CAP_MY, my_br1);
    add_unique_order(my_pool, n_my, CAP_MY, my_br0);
    add_unique_order(my_pool, n_my, CAP_MY, my_br_sniper);
    add_unique_order(my_pool, n_my, CAP_MY, my_br_rush);
    add_unique_order(my_pool, n_my, CAP_MY, h_my);
    add_unique_order(my_pool, n_my, CAP_MY, h_my_rush);
    // 跨模式单车混搭（保留狙击躲闪与速推的最佳协同）
    for (int ty = 0; ty < 3; ++ty) {
        Orders o1 = my_br1; o1.cmd[ty] = my_br_sniper.cmd[ty];
        add_unique_order(my_pool, n_my, CAP_MY, o1);
        Orders o2 = my_br1; o2.cmd[ty] = my_br_rush.cmd[ty];
        add_unique_order(my_pool, n_my, CAP_MY, o2);
    }

    for (int ty = 0; ty < 3; ++ty)
        for (int k = 0; k < my_top_n[ty]; ++k) {
            Orders o = my_br1;
            o.cmd[ty] = my_top[ty][k].cmd;
            add_unique_order(my_pool, n_my, CAP_MY, o);
        }
    for (int a = 0; a < std::min(3, my_top_n[0]); ++a)
        for (int b = 0; b < std::min(2, my_top_n[1]); ++b)
            for (int c = 0; c < std::min(2, my_top_n[2]); ++c) {
                Orders o;
                o.cmd[0] = my_top[0][a].cmd;
                o.cmd[1] = my_top[1][b].cmd;
                o.cmd[2] = my_top[2][c].cmd;
                add_unique_order(my_pool, n_my, CAP_MY, o);
            }
    for (int a = 0; a < 3 && n_my < CAP_MY; ++a) {
        int ta = tank_id(me, a);
        if (!s.tank[ta].alive) continue;
        for (int b = a + 1; b < 3 && n_my < CAP_MY; ++b) {
            int tb = tank_id(me, b);
            if (!s.tank[tb].alive) continue;
            if (manhattan(s.tank[ta].pos, s.tank[tb].pos) == 1) {
                for (int d = 0; d < 4 && n_my < CAP_MY; ++d) {
                    int nc = s.tank[ta].pos + DIR_DELTA[d];
                    if (s.grid[nc] == EMPTY && tank_at(s, nc) < 0) {
                        Orders o = my_br1;
                        o.cmd[a] = cmd_move(d);
                        add_unique_order(my_pool, n_my, CAP_MY, o);
                    }
                    int nc2 = s.tank[tb].pos + DIR_DELTA[d];
                    if (s.grid[nc2] == EMPTY && tank_at(s, nc2) < 0) {
                        Orders o = my_br1;
                        o.cmd[b] = cmd_move(d);
                        add_unique_order(my_pool, n_my, CAP_MY, o);
                    }
                }
            }
        }
    }
    for (int ty = 0; ty < 3; ++ty)
        for (int k = 0; k < my_top_n[ty]; ++k) {
            Orders o = my_br0;
            o.cmd[ty] = my_top[ty][k].cmd;
            add_unique_order(my_pool, n_my, CAP_MY, o);
        }

    add_unique_order(op_pool, n_op, CAP_OP, op_br1);
    add_unique_order(op_pool, n_op, CAP_OP, op_br0);
    add_unique_order(op_pool, n_op, CAP_OP, op_sniper);
    add_unique_order(op_pool, n_op, CAP_OP, h_op);
    add_unique_order(op_pool, n_op, CAP_OP, h_op_rush);
    add_unique_order(op_pool, n_op, CAP_OP, stay_ord);
    for (int ty = 0; ty < 3; ++ty)
        for (int k = 0; k < op_top_n[ty]; ++k) {
            Orders o = op_br0;
            o.cmd[ty] = op_top[ty][k].cmd;
            add_unique_order(op_pool, n_op, CAP_OP, o);
        }
    for (int a = 0; a < std::min(2, op_top_n[0]); ++a)
        for (int b = 0; b < std::min(2, op_top_n[1]); ++b)
            for (int c = 0; c < std::min(2, op_top_n[2]); ++c) {
                Orders o;
                o.cmd[0] = op_top[0][a].cmd;
                o.cmd[1] = op_top[1][b].cmd;
                o.cmd[2] = op_top[2][c].cmd;
                add_unique_order(op_pool, n_op, CAP_OP, o);
            }

    static double M1[MAX_POOL][MAX_POOL];
    bool m1_complete = true;
    for (int i = 0; i < n_my; ++i) {
        for (int j = 0; j < n_op; ++j) {
            if (check_stop()) {
                m1_complete = false;
                M1[i][j] = (j == 0) ? -1e9 : M1[i][j - 1];
                continue;
            }
            State ns = s;
            sim_step(ns, me, my_pool[i], op_pool[j]);
            double val = evaluate(ns, me);
            uint64_t fp = state_fingerprint(ns);
            for (int r = 0; r < g_recent_len; ++r) {
                if (g_recent_hashes[r] == fp) {
                    val -= rep_pen;
                    break;
                }
            }
            M1[i][j] = val;
        }
    }

    // 合理支撑集纳什选择：只对对手在纳什均衡中有正概率(q>=0.02)的合理招法做最坏情况兜底，
    // 绝不被对手自杀式劣招吓住！
    auto pick_from_matrix = [&](const double mat[MAX_POOL][MAX_POOL], const NashResult& nr,
                                const Orders* mpool, int nm, int no) -> Orders {
        int best_i = 0;
        double best_score = -1e18;
        for (int i = 0; i < nm; ++i) {
            double eq = 0.0, pmin = 1e18, all_min = 1e18;
            for (int j = 0; j < no; ++j) {
                eq += nr.q[j] * mat[i][j];
                if (mat[i][j] < all_min) all_min = mat[i][j];
                if (nr.q[j] >= 0.02 && mat[i][j] < pmin) pmin = mat[i][j];
            }
            if (pmin > 1e17) pmin = all_min;
            double sc = 0.88 * eq + 0.12 * pmin + nr.p[i] * 12.0;
            if (sc > best_score) {
                best_score = sc;
                best_i = i;
            }
        }
        return mpool[best_i];
    };

    NashResult nash1 = solve_nash(M1, n_my, n_op, 180);
    Orders best_order = pick_from_matrix(M1, nash1, my_pool, n_my, n_op);

    // 阶段 2：宽幅极速 Depth-2 筛查（14 x 10）
    if (m1_complete && !check_stop()) {
        int my_idx[MAX_POOL], op_idx[MAX_POOL];
        double my_sc[MAX_POOL], op_sc[MAX_POOL];

        for (int i = 0; i < n_my; ++i) {
            my_idx[i] = i;
            double eq = 0.0, mn = 1e18;
            for (int j = 0; j < n_op; ++j) {
                eq += nash1.q[j] * M1[i][j];
                if (nash1.q[j] >= 0.02 && M1[i][j] < mn) mn = M1[i][j];
            }
            if (mn > 1e17) mn = eq;
            my_sc[i] = 0.85 * eq + 0.15 * mn + nash1.p[i] * 40.0;
        }
        for (int j = 0; j < n_op; ++j) {
            op_idx[j] = j;
            double eq = 0.0, mx = -1e18;
            for (int i = 0; i < n_my; ++i) {
                eq += nash1.p[i] * M1[i][j];
                if (nash1.p[i] >= 0.02 && M1[i][j] > mx) mx = M1[i][j];
            }
            if (mx < -1e17) mx = eq;
            op_sc[j] = -0.85 * eq - 0.15 * mx + nash1.q[j] * 40.0;
        }

        std::sort(my_idx, my_idx + n_my, [&](int a, int b) { return my_sc[a] > my_sc[b]; });
        std::sort(op_idx, op_idx + n_op, [&](int a, int b) { return op_sc[a] > op_sc[b]; });

        const int R_MY = std::min(n_my, 14);
        const int R_OP = std::min(n_op, 10);

        Orders sub_my[MAX_POOL], sub_op[MAX_POOL];
        static double M2[MAX_POOL][MAX_POOL];
        for (int i = 0; i < R_MY; ++i) sub_my[i] = my_pool[my_idx[i]];
        for (int j = 0; j < R_OP; ++j) sub_op[j] = op_pool[op_idx[j]];

        bool m2_ok = true;
        for (int i = 0; i < R_MY; ++i) {
            for (int j = 0; j < R_OP; ++j) {
                if (check_stop()) { m2_ok = false; break; }
                State s1 = s;
                sim_step(s1, me, sub_my[i], sub_op[j]);
                double v_roll = eval_fast_ply2(s1, me);
                M2[i][j] = 0.85 * v_roll + 0.15 * M1[my_idx[i]][op_idx[j]];
                if (check_stop()) { m2_ok = false; break; }
            }
            if (!m2_ok) break;
        }

        if (m2_ok) {
            NashResult nash2 = solve_nash(M2, R_MY, R_OP, 200);
            best_order = pick_from_matrix(M2, nash2, sub_my, R_MY, R_OP);

            // 阶段 3：Top 9 x 7 精准坐标上升 2-Ply 博弈精化
            if (!check_stop()) {
                int m2_idx[MAX_POOL], o2_idx[MAX_POOL];
                double m2_sc[MAX_POOL], o2_sc[MAX_POOL];
                for (int i = 0; i < R_MY; ++i) {
                    m2_idx[i] = i;
                    double eq = 0.0, mn = 1e18;
                    for (int j = 0; j < R_OP; ++j) {
                        eq += nash2.q[j] * M2[i][j];
                        if (nash2.q[j] >= 0.02 && M2[i][j] < mn) mn = M2[i][j];
                    }
                    if (mn > 1e17) mn = eq;
                    m2_sc[i] = 0.86 * eq + 0.14 * mn + nash2.p[i] * 30.0;
                }
                for (int j = 0; j < R_OP; ++j) {
                    o2_idx[j] = j;
                    double eq = 0.0, mx = -1e18;
                    for (int i = 0; i < R_MY; ++i) {
                        eq += nash2.p[i] * M2[i][j];
                        if (nash2.p[i] >= 0.02 && M2[i][j] > mx) mx = M2[i][j];
                    }
                    if (mx < -1e17) mx = eq;
                    o2_sc[j] = -0.86 * eq - 0.14 * mx + nash2.q[j] * 30.0;
                }
                std::sort(m2_idx, m2_idx + R_MY, [&](int a, int b) { return m2_sc[a] > m2_sc[b]; });
                std::sort(o2_idx, o2_idx + R_OP, [&](int a, int b) { return o2_sc[a] > o2_sc[b]; });

                const int D3_MY = std::min(R_MY, 10);
                const int D3_OP = std::min(R_OP, 8);
                Orders d3_my[MAX_POOL], d3_op[MAX_POOL];
                static double M3[MAX_POOL][MAX_POOL];
                for (int i = 0; i < D3_MY; ++i) d3_my[i] = sub_my[m2_idx[i]];
                for (int j = 0; j < D3_OP; ++j) d3_op[j] = sub_op[o2_idx[j]];

                bool m3_ok = true;
                for (int i = 0; i < D3_MY; ++i) {
                    for (int j = 0; j < D3_OP; ++j) {
                        if (check_stop()) { m3_ok = false; break; }
                        State s1 = s;
                        sim_step(s1, me, d3_my[i], d3_op[j]);
                        double v3 = eval_exact_ply2(s1, me, 1, true);
                        M3[i][j] = 0.86 * v3 + 0.14 * M2[m2_idx[i]][o2_idx[j]];
                        if (check_stop()) { m3_ok = false; break; }
                    }
                    if (!m3_ok) break;
                }
                if (m3_ok) {
                    NashResult nash3 = solve_nash(M3, D3_MY, D3_OP, 240);
                    best_order = pick_from_matrix(M3, nash3, d3_my, D3_MY, D3_OP);

                    // 阶段 4：若有充足余量，对 Top 6 x 5 做 2-Sweep 深度精确 2-Ply 复核
                    if (!check_stop() && (FIXED_NODES > 0 || budget_left() > 20.0)) {
                        int m3_idx[MAX_POOL], o3_idx[MAX_POOL];
                        double m3_sc[MAX_POOL], o3_sc[MAX_POOL];
                        for (int i = 0; i < D3_MY; ++i) {
                            m3_idx[i] = i;
                            double eq = 0.0, mn = 1e18;
                            for (int j = 0; j < D3_OP; ++j) {
                                eq += nash3.q[j] * M3[i][j];
                                if (nash3.q[j] >= 0.02 && M3[i][j] < mn) mn = M3[i][j];
                            }
                            if (mn > 1e17) mn = eq;
                            m3_sc[i] = 0.86 * eq + 0.14 * mn + nash3.p[i] * 25.0;
                        }
                        for (int j = 0; j < D3_OP; ++j) {
                            o3_idx[j] = j;
                            double eq = 0.0, mx = -1e18;
                            for (int i = 0; i < D3_MY; ++i) {
                                eq += nash3.p[i] * M3[i][j];
                                if (nash3.p[i] >= 0.02 && M3[i][j] > mx) mx = M3[i][j];
                            }
                            if (mx < -1e17) mx = eq;
                            o3_sc[j] = -0.86 * eq - 0.14 * mx + nash3.q[j] * 25.0;
                        }
                        std::sort(m3_idx, m3_idx + D3_MY, [&](int a, int b) { return m3_sc[a] > m3_sc[b]; });
                        std::sort(o3_idx, o3_idx + D3_OP, [&](int a, int b) { return o3_sc[a] > o3_sc[b]; });

                        const int D4_MY = std::min(D3_MY, 6);
                        const int D4_OP = std::min(D3_OP, 5);
                        Orders d4_my[MAX_POOL], d4_op[MAX_POOL];
                        static double M4[MAX_POOL][MAX_POOL];
                        for (int i = 0; i < D4_MY; ++i) d4_my[i] = d3_my[m3_idx[i]];
                        for (int j = 0; j < D4_OP; ++j) d4_op[j] = d3_op[o3_idx[j]];

                        bool m4_ok = true;
                        for (int i = 0; i < D4_MY; ++i) {
                            for (int j = 0; j < D4_OP; ++j) {
                                if (check_stop()) { m4_ok = false; break; }
                                State s1 = s;
                                sim_step(s1, me, d4_my[i], d4_op[j]);
                                double v4 = eval_exact_ply2(s1, me, 2, true);
                                M4[i][j] = 0.85 * v4 + 0.15 * M3[m3_idx[i]][o3_idx[j]];
                                if (check_stop()) { m4_ok = false; break; }
                            }
                            if (!m4_ok) break;
                        }
                        if (m4_ok) {
                            NashResult nash4 = solve_nash(M4, D4_MY, D4_OP, 240);
                            best_order = pick_from_matrix(M4, nash4, d4_my, D4_MY, D4_OP);
                        }
                    }
                }
            }
        }
    }

    uint64_t cur_fp = state_fingerprint(s);
    if (g_recent_len < 16) {
        g_recent_hashes[g_recent_len++] = cur_fp;
    } else {
        for (int r = 1; r < 16; ++r) g_recent_hashes[r - 1] = g_recent_hashes[r];
        g_recent_hashes[15] = cur_fp;
    }

    return sanitize_orders(s, me, best_order);
}

}  // namespace bot

void init(const tank::State& s, int me) {
    bot::reset_game(s, me);
}

tank::Orders decide(const tank::State& s, int me) {
    return bot::compute_decision(s, me);
}
