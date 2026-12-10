#include "dart.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

using namespace dart;

namespace {

constexpr i64 INF_STEP = 1000000;
constexpr int MAX_CELLS = 64 * 64;
constexpr int INF_DIST = 999999;

struct StepTimer {
    i64 cpu_start = -1;
    std::chrono::steady_clock::time_point wall_start;
    i64 budget_us = 5500;

    void start(i64 us) {
        budget_us = us;
        wall_start = std::chrono::steady_clock::now();
#ifdef _WIN32
        cpu_start = dart::thread_cpu_100ns();
#else
        cpu_start = -1;
#endif
    }

    bool expired() const {
#ifdef _WIN32
        if (cpu_start >= 0) {
            i64 now = dart::thread_cpu_100ns();
            if (now >= 0) {
                return (now - cpu_start) >= budget_us * 10;
            }
        }
#endif
        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(now - wall_start).count();
        return elapsed >= budget_us;
    }
};

constexpr i64 DIR16_X[16] = {
    1000, 924, 707, 383, 0, -383, -707, -924,
    -1000, -924, -707, -383, 0, 383, 707, 924
};
constexpr i64 DIR16_Y[16] = {
    0, 383, 707, 924, 1000, 924, 707, 383,
    0, -383, -707, -924, -1000, -924, -707, -383
};

inline i64 dist2(i64 x1, i64 y1, i64 x2, i64 y2) {
    i64 dx = x1 - x2, dy = y1 - y2;
    return dx * dx + dy * dy;
}

inline i64 point_seg_dist2(i64 px, i64 py, i64 ax, i64 ay, i64 bx, i64 by) {
    i64 vx = bx - ax, vy = by - ay;
    i64 wx = px - ax, wy = py - ay;
    i64 c1 = vx * wx + vy * wy;
    if (c1 <= 0) return wx * wx + wy * wy;
    i64 c2 = vx * vx + vy * vy;
    if (c2 <= c1) {
        i64 dx = px - bx, dy = py - by;
        return dx * dx + dy * dy;
    }
    double t = double(c1) / double(c2);
    double projx = double(ax) + t * double(vx);
    double projy = double(ay) + t * double(vy);
    double dx = double(px) - projx;
    double dy = double(py) - projy;
    return i64(dx * dx + dy * dy);
}

inline i64 point_seg_dist(i64 px, i64 py, i64 ax, i64 ay, i64 bx, i64 by) {
    return isqrt(imax(i64(0), point_seg_dist2(px, py, ax, ay, bx, by)));
}

inline i64 encode_pos_msg(i64 x, i64 y) {
    i64 qx = iclamp(x / 250, i64(0), i64(254));
    i64 qy = iclamp(y / 250, i64(0), i64(254));
    return ((qx + 1) << 8) | (qy + 1);
}

inline bool decode_pos_msg(i64 msg, i64& x, i64& y) {
    if (msg <= 0) return false;
    i64 qx = ((msg >> 8) & 0xFF) - 1;
    i64 qy = (msg & 0xFF) - 1;
    if (qx < 0 || qy < 0 || qx > 254 || qy > 254) return false;
    x = qx * 250 + 125;
    y = qy * 250 + 125;
    return true;
}

struct MapInfo {
    int nx = 0, ny = 0;
    std::vector<i64> fall_step;
    std::vector<int> dist_to_safe;
    i64 max_fall = 0;
    i64 safe_cx = 0, safe_cy = 0;

    void init(const GameInfo& gi) {
        const Map& M = gi.M();
        nx = M.nx;
        ny = M.ny;
        int sz = nx * ny;
        fall_step.assign(sz, 0);
        max_fall = 0;
        for (int y = 0; y < ny; ++y) {
            for (int x = 0; x < nx; ++x) {
                int c = M.at(x, y);
                if (c == C_FLOOR || c == C_GRASS) {
                    i64 fs = cell_fall_step(gi, x, y);
                    if (fs < 0) fs = INF_STEP;
                    fall_step[y * nx + x] = fs;
                    if (fs > max_fall) max_fall = fs;
                } else {
                    fall_step[y * nx + x] = 0;
                }
            }
        }
        dist_to_safe.assign(sz, INF_DIST);
        std::vector<int> q;
        q.reserve(sz);
        i64 sumx = 0, sumy = 0, cnt = 0;
        for (int y = 0; y < ny; ++y) {
            for (int x = 0; x < nx; ++x) {
                int id = y * nx + x;
                if (fall_step[id] == max_fall && max_fall > 0) {
                    dist_to_safe[id] = 0;
                    q.push_back(id);
                    sumx += cell_center(x);
                    sumy += cell_center(y);
                    ++cnt;
                }
            }
        }
        if (cnt > 0) {
            safe_cx = sumx / cnt;
            safe_cy = sumy / cnt;
        } else {
            safe_cx = M.width() / 2;
            safe_cy = M.height() / 2;
        }
        size_t head = 0;
        static constexpr int dx4[4] = {1, -1, 0, 0};
        static constexpr int dy4[4] = {0, 0, 1, -1};
        while (head < q.size()) {
            int u = q[head++];
            int ux = u % nx, uy = u / nx;
            int nd = dist_to_safe[u] + 10;
            for (int d = 0; d < 4; ++d) {
                int vx = ux + dx4[d], vy = uy + dy4[d];
                if (vx < 0 || vx >= nx || vy < 0 || vy >= ny) continue;
                int v = vy * nx + vx;
                int c = M.at(vx, vy);
                if (c != C_FLOOR && c != C_GRASS) continue;
                if (nd < dist_to_safe[v]) {
                    dist_to_safe[v] = nd;
                    q.push_back(v);
                }
            }
        }
    }

    i64 point_fall_step(const GameInfo& gi, i64 x, i64 y) const {
        int gx[4], gy[4];
        int cnt = point_cells(x, y, gx, gy);
        i64 best = 0;
        for (int i = 0; i < cnt; ++i) {
            if (gx[i] >= 0 && gx[i] < nx && gy[i] >= 0 && gy[i] < ny) {
                i64 fs = fall_step[gy[i] * nx + gx[i]];
                if (fs > best) best = fs;
            }
        }
        return best;
    }

    int safe_dist_at(i64 x, i64 y) const {
        int cx = cell_index(x), cy = cell_index(y);
        if (cx < 0 || cx >= nx || cy < 0 || cy >= ny) return INF_DIST;
        return dist_to_safe[cy * nx + cx];
    }
};

struct DistField {
    int nx = 0, ny = 0;
    int dist[MAX_CELLS];
    i64 goal_x = 0, goal_y = 0;
    bool valid = false;

    void compute(const GameInfo& gi, i64 gx, i64 gy, i64 t) {
        const Map& M = gi.M();
        nx = M.nx;
        ny = M.ny;
        goal_x = gx;
        goal_y = gy;
        int sz = nx * ny;
        if (sz <= 0 || sz > MAX_CELLS) {
            valid = false;
            return;
        }
        for (int i = 0; i < sz; ++i) dist[i] = INF_DIST;

        int tx = iclamp(cell_index(gx), 0, nx - 1);
        int ty = iclamp(cell_index(gy), 0, ny - 1);
        auto ok = [&](int x, int y) {
            if (x < 0 || x >= nx || y < 0 || y >= ny) return false;
            int c = cell_at_step(gi.cfg, M, x, y, t);
            return c == C_FLOOR || c == C_GRASS;
        };

        if (!ok(tx, ty)) {
            int best_d = 999999;
            int bx = -1, by = -1;
            for (int r = 1; r <= 6 && bx < 0; ++r) {
                for (int dy = -r; dy <= r; ++dy) {
                    for (int dx = -r; dx <= r; ++dx) {
                        int cx = tx + dx, cy = ty + dy;
                        if (ok(cx, cy)) {
                            int d = dx * dx + dy * dy;
                            if (d < best_d) {
                                best_d = d;
                                bx = cx;
                                by = cy;
                            }
                        }
                    }
                }
            }
            if (bx < 0) {
                valid = false;
                return;
            }
            tx = bx;
            ty = by;
        }

        static int heap[MAX_CELLS * 2];
        int hsz = 0;
        auto push = [&](int dv, int id) {
            int val = (dv << 12) | id;
            int i = hsz++;
            heap[i] = val;
            while (i > 0) {
                int p = (i - 1) >> 1;
                if (heap[p] <= heap[i]) break;
                std::swap(heap[p], heap[i]);
                i = p;
            }
        };
        auto pop = [&]() {
            int top = heap[0];
            heap[0] = heap[--hsz];
            int i = 0;
            for (;;) {
                int l = (i << 1) + 1, r = l + 1, s = i;
                if (l < hsz && heap[l] < heap[s]) s = l;
                if (r < hsz && heap[r] < heap[s]) s = r;
                if (s == i) break;
                std::swap(heap[s], heap[i]);
                i = s;
            }
            return top;
        };

        int tid = ty * nx + tx;
        dist[tid] = 0;
        push(0, tid);
        while (hsz > 0) {
            int top = pop();
            int dv = top >> 12, id = top & 4095;
            if (dv != dist[id]) continue;
            int ux = id % nx, uy = id / nx;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (!dx && !dy) continue;
                    int vx = ux + dx, vy = uy + dy;
                    if (!ok(vx, vy)) continue;
                    if (dx && dy && (!ok(ux + dx, uy) || !ok(ux, uy + dy))) continue;
                    int nd = dv + ((dx && dy) ? 14 : 10);
                    int vid = vy * nx + vx;
                    if (nd < dist[vid]) {
                        dist[vid] = nd;
                        push(nd, vid);
                    }
                }
            }
        }
        valid = true;
    }

    double dist_mm(i64 x, i64 y) const {
        if (!valid) return double(ilen(x - goal_x, y - goal_y));
        int cx = cell_index(x), cy = cell_index(y);
        if (cx < 0 || cx >= nx || cy < 0 || cy >= ny) return 1e6;
        int d = dist[cy * nx + cx];
        if (d >= INF_DIST) {
            return 25000.0 + double(ilen(x - goal_x, y - goal_y));
        }
        if (d == 0) {
            return double(ilen(x - goal_x, y - goal_y));
        }
        int best_d = d;
        int bx = cx, by = cy;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                int ax = cx + dx, ay = cy + dy;
                if (ax < 0 || ax >= nx || ay < 0 || ay >= ny) continue;
                int nd = dist[ay * nx + ax];
                if (nd < best_d) {
                    best_d = nd;
                    bx = ax;
                    by = ay;
                }
            }
        }
        i64 bcx = cell_center(bx), bcy = cell_center(by);
        return double(best_d) * double(CELL) / 10.0 + double(ilen(x - bcx, y - bcy));
    }

    bool next_dir(i64 x, i64 y, i64& dx_out, i64& dy_out) const {
        if (!valid) return false;
        int cx = cell_index(x), cy = cell_index(y);
        if (cx < 0 || cx >= nx || cy < 0 || cy >= ny) return false;
        int cur_d = dist[cy * nx + cx];
        if (cur_d >= INF_DIST) return false;
        if (cur_d == 0) {
            dx_out = goal_x - x;
            dy_out = goal_y - y;
            return true;
        }
        int best_cost = INF_DIST;
        int bx = cx, by = cy;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                int ax = cx + dx, ay = cy + dy;
                if (ax < 0 || ax >= nx || ay < 0 || ay >= ny) continue;
                int nd = dist[ay * nx + ax];
                if (nd >= INF_DIST) continue;
                if (dx && dy && (dist[cy * nx + ax] >= INF_DIST || dist[ay * nx + cx] >= INF_DIST)) continue;
                int c = nd + ((dx && dy) ? 14 : 10);
                if (c < best_cost) {
                    best_cost = c;
                    bx = ax;
                    by = ay;
                }
            }
        }
        if (best_cost >= INF_DIST) return false;
        dx_out = cell_center(bx) - x;
        dy_out = cell_center(by) - y;
        return true;
    }
};

struct EnemyMemory {
    bool seen = false;
    i64 last_t = -100;
    i64 x = 0, y = 0;
    i64 vx = 0, vy = 0;
    i64 dart_st = D_HAND;
};

struct Bot {
    MapInfo minfo;
    DistField goal_field;
    static constexpr int HIST_SZ = 32;
    Player hist_p[HIST_SZ];
    Dart hist_d[HIST_SZ];
    Action hist_act[HIST_SZ];
    i64 hist_t[HIST_SZ];
    EnemyMemory emem[MAXP];
    int my_prev_dart_st = D_HAND;

    void init(const GameInfo& gi) {
        minfo.init(gi);
        for (int i = 0; i < HIST_SZ; ++i) hist_t[i] = -1;
        for (int i = 0; i < MAXP; ++i) emem[i] = EnemyMemory{};
        my_prev_dart_st = D_HAND;
    }

    Action predict_other_action(const Game& g, int k, int me_seat, bool allow_block = false, int step_from_now = 0, bool allow_melee = false) const {
        Action a;
        const Player& pk = g.p[k];
        if (!pk.alive || pk.unknown) return a;
        if (pk.st != S_FREE) return a;

        const GameInfo& gi = info();
        const Config& cf = gi.cfg;
        const Dart& dk = g.d[k];

        // Adversarial close-range melee/kick modeling in rollout:
        // If enemy k is S_FREE right next to us with clear LOS, assume they will slash (if armed) or kick (if unarmed)!
        if (allow_melee && !is_mate(gi, k) && g.p[me_seat].alive && step_from_now <= 2) {
            const Player& mp = g.p[me_seat];
            i64 dx_m = mp.x - pk.x, dy_m = mp.y - pk.y;
            i64 d_m = ilen(dx_m, dy_m);
            i64 reach = (dk.st == D_HAND) ? (cf.slash_reach + 120) : (cf.kick_reach + 60);
            if (d_m <= reach && !wall_between(gi.M(), pk.x, pk.y, mp.x, mp.y)) {
                // Only model kick if unarmed enemy can actually kick us (not immune)
                if (dk.st == D_HAND || !(mp.st == S_FREE && mp.timer == 1)) {
                    a.act = A_MELEE;
                    i64 tx = (mp.x + mp.vx) - pk.x, ty = (mp.y + mp.vy) - pk.y;
                    if (tx == 0 && ty == 0) { tx = dx_m; ty = dy_m; }
                    if (tx == 0 && ty == 0) { tx = 1000; ty = 0; }
                    scale_to(tx, ty, 1000, a.ax, a.ay);
                    return a;
                }
            }
        }

        if (allow_block && cf.block && dk.st == D_HAND && !is_mate(gi, k) && step_from_now >= cf.delay + 1) {
            const Dart& md = g.d[me_seat];
            if (dart_flying(md.st)) {
                i64 step_len = dart_step_len(cf, md);
                i64 ndx = md.x, ndy = md.y;
                if (md.st == D_OUT) {
                    i64 l = imin(step_len, md.left);
                    ndx += rdiv(md.vx * l, 1000);
                    ndy += rdiv(md.vy * l, 1000);
                } else {
                    i64 tx = g.p[me_seat].x - md.x, ty = g.p[me_seat].y - md.y;
                    i64 tl = ilen(tx, ty);
                    if (tl > 0) {
                        i64 l = imin(step_len, tl);
                        ndx += rdiv(tx * l, tl);
                        ndy += rdiv(ty * l, tl);
                    }
                }
                i64 d_next = ilen(ndx - pk.x, ndy - pk.y);
                if (d_next <= cf.slash_reach && !wall_between(gi.M(), pk.x, pk.y, ndx, ndy)) {
                    a.act = A_MELEE;
                    scale_to(ndx - pk.x, ndy - pk.y, 1000, a.ax, a.ay);
                    return a;
                }
            }
        }

        i64 mx = pk.vx, my = pk.vy;
        if (dk.st == D_GROUND) {
            i64 dd = ilen(dk.x - pk.x, dk.y - pk.y);
            if (dd > cf.pick_r - 100 && dd < 6000) {
                mx = dk.x - pk.x;
                my = dk.y - pk.y;
            }
        }
        if (mx == 0 && my == 0) {
            i64 fs = minfo.point_fall_step(gi, pk.x, pk.y);
            if (fs < g.t + 40) {
                mx = minfo.safe_cx - pk.x;
                my = minfo.safe_cy - pk.y;
            }
        }
        if (mx != 0 || my != 0) {
            i64 ux = 0, uy = 0;
            scale_to(mx, my, cf.run_v, ux, uy);
            if (!standable(gi, pk.x + ux, pk.y + uy, g.t + 1) ||
                !standable(gi, pk.x + ux * 2, pk.y + uy * 2, g.t + 2)) {
                i64 best_score = -1e18;
                i64 bx = 0, by = 0;
                for (int d = 0; d < 16; ++d) {
                    i64 nx = pk.x + rdiv(DIR16_X[d] * cf.run_v, 1000);
                    i64 ny = pk.y + rdiv(DIR16_Y[d] * cf.run_v, 1000);
                    if (standable(gi, nx, ny, g.t + 1)) {
                        i64 dot = DIR16_X[d] * mx + DIR16_Y[d] * my;
                        if (dot > best_score) {
                            best_score = dot;
                            bx = DIR16_X[d];
                            by = DIR16_Y[d];
                        }
                    }
                }
                a.mx = bx;
                a.my = by;
            } else {
                scale_to(mx, my, 1000, a.mx, a.my);
            }
        }
        return a;
    }

    Game reconstruct_now(const Obs& o) const {
        const GameInfo& gi = info();
        const Config& cf = gi.cfg;
        const i64 delay = cf.delay;
        const i64 t0 = imax(i64(0), o.t - delay);

        Game g(gi, o);
        if (t0 < o.t && delay > 0) {
            g.t = t0;
            g.over = false;
            g.live_fallen = -1;
            int idx0 = int(t0 % HIST_SZ);
            if (hist_t[idx0] == t0) {
                g.p[o.seat] = hist_p[idx0];
                g.d[o.seat] = hist_d[idx0];
            }
            for (i64 st = t0; st < o.t; ++st) {
                Action acts[MAXP];
                int idx = int(st % HIST_SZ);
                for (int k = 0; k < o.n; ++k) {
                    if (k == o.seat) {
                        if (hist_t[idx] == st) acts[k] = hist_act[idx];
                    } else {
                        acts[k] = predict_other_action(g, k, o.seat);
                    }
                }
                g.over = false;
                g.step(acts);
            }
        }

        g.t = o.t;
        g.over = false;
        g.live_fallen = -1;
        g.p[o.seat] = o.p[o.seat];
        g.p[o.seat].px = o.p[o.seat].x;
        g.p[o.seat].py = o.p[o.seat].y;
        g.d[o.seat] = o.d[o.seat];

        if (cf.mode == M_TEAM) {
            for (int k = 0; k < o.n; ++k) {
                if (k == o.seat || !is_mate(gi, k) || !g.p[k].alive) continue;
                i64 tx = 0, ty = 0;
                if (decode_pos_msg(o.p[k].msg, tx, ty)) {
                    g.p[k].x = tx;
                    g.p[k].y = ty;
                    g.p[k].px = tx;
                    g.p[k].py = ty;
                    if (g.d[k].st == D_HAND) {
                        g.d[k].x = tx;
                        g.d[k].y = ty;
                    }
                }
            }
        }

        if (o.d[o.seat].st == D_GROUND && dart_flying(my_prev_dart_st)) {
            i64 dx = o.d[o.seat].x, dy = o.d[o.seat].y;
            for (int k = 0; k < o.n; ++k) {
                if (k == o.seat) continue;
                if (dart_flying(g.d[k].st) && ilen(g.d[k].x - dx, g.d[k].y - dy) < 1600) {
                    g.d[k].st = D_GROUND;
                    g.d[k].x = dx;
                    g.d[k].y = dy;
                    g.d[k].vx = 0;
                    g.d[k].vy = 0;
                }
            }
        }

        return g;
    }

    struct DartTraj {
        int owner = -1;
        bool is_enemy = true;
        int len = 0;
        i64 x[18];
        i64 y[18];
    };

    void collect_dart_trajs(const Game& now_g, int me_seat, std::vector<DartTraj>& trajs, int steps = 14) const {
        trajs.clear();
        const GameInfo& gi = info();
        Game g = now_g;
        g.over = false;

        int active_map[MAXP];
        for (int k = 0; k < g.n; ++k) {
            active_map[k] = -1;
            if (k == me_seat) continue;
            bool rising_soon = (g.d[k].st == D_RISE && g.d[k].left <= 8);
            if (dart_flying(g.d[k].st) || rising_soon ||
                (g.p[k].alive && !g.p[k].unknown && g.p[k].st == S_THROW)) {
                DartTraj tr;
                tr.owner = k;
                tr.is_enemy = !is_mate(gi, k);
                tr.len = 0;
                if (dart_flying(g.d[k].st) || rising_soon) {
                    tr.x[0] = g.d[k].x;
                    tr.y[0] = g.d[k].y;
                    tr.len = 1;
                }
                active_map[k] = int(trajs.size());
                trajs.push_back(tr);
            }
        }
        if (trajs.empty()) return;

        for (int s = 0; s < steps; ++s) {
            Action acts[MAXP];
            for (int k = 0; k < g.n; ++k) {
                if (k == me_seat) continue;
                acts[k] = predict_other_action(g, k, me_seat);
            }
            g.over = false;
            g.step(acts);
            for (int k = 0; k < g.n; ++k) {
                int idx = active_map[k];
                if (idx < 0) continue;
                if (dart_flying(g.d[k].st) || (g.d[k].st == D_RISE && g.d[k].left <= 6)) {
                    DartTraj& tr = trajs[idx];
                    if (tr.len < 18) {
                        tr.x[tr.len] = g.d[k].x;
                        tr.y[tr.len] = g.d[k].y;
                        tr.len++;
                    }
                }
            }
        }
    }

    // Fast multi-hypothesis throw coverage test (0..5):
    // Tests how many of 5 opponent evasion behaviors our outbound throw hits!
    int evaluate_throw_coverage(const Game& now_g, int me_seat, int target_k, i64 ax, i64 ay) const {
        const GameInfo& gi = info();
        const Config& cf = gi.cfg;
        const Player& me = now_g.p[me_seat];
        const Player& ep = now_g.p[target_k];
        if (!ep.alive || ep.unknown) return 0;

        i64 ux = 0, uy = 0;
        if (!scale_to(ax, ay, 1000, ux, uy)) return 0;

        // Release point (approximate: me moves 50% speed for throw_pre steps, or stationary)
        i64 rx = me.x, ry = me.y;
        i64 hit_r = cf.body_r + cf.dart_r;

        // Precompute outbound dart segment positions for steps s = 0..13
        i64 dx[16], dy[16];
        int dlen = 0;
        i64 cx = rx, cy = ry, left = cf.range;
        for (int s = 0; s <= 14; ++s) {
            dx[s] = cx;
            dy[s] = cy;
            dlen = s + 1;
            if (s >= cf.throw_pre) {
                int age = s - int(cf.throw_pre);
                i64 sl = imax(cf.dart_vmin, cf.dart_v - i64(age) * cf.dart_dec);
                if (sl > left) sl = left;
                i64 nx = cx + rdiv(ux * sl, 1000);
                i64 ny = cy + rdiv(uy * sl, 1000);
                i64 hx = 0, hy = 0;
                if (seg_wall(gi.M(), cx, cy, nx, ny, hx, hy)) {
                    cx = hx; cy = hy;
                    dx[s + 1] = cx; dy[s + 1] = cy;
                    dlen = s + 2;
                    break;
                }
                cx = nx; cy = ny;
                left -= sl;
                if (left <= 0) {
                    dx[s + 1] = cx; dy[s + 1] = cy;
                    dlen = s + 2;
                    break;
                }
            }
        }

        // If enemy is locked in a long animation (stun/recall/slashed/kicked), test exact single path -> 5 or 0
        if (ep.st == S_STUN || ep.st == S_RECALL || ep.st == S_SLASHED || ep.st == S_KICKED || ep.st == S_DASH ||
            ep.st == S_THROW || ep.st == S_THROWN) {
            Game g = now_g;
            g.over = false;
            for (int s = 0; s < dlen - 1; ++s) {
                i64 ex0 = g.p[target_k].x, ey0 = g.p[target_k].y;
                Action empty_a[MAXP];
                g.step(empty_a);
                if (s >= cf.throw_pre) {
                    i64 ex1 = g.p[target_k].x, ey1 = g.p[target_k].y;
                    if (seg_near_origin(dx[s] - ex0, dy[s] - ey0, dx[s + 1] - ex1, dy[s + 1] - ey1, hit_r)) {
                        return 5;
                    }
                }
            }
            return 0;
        }

        // 5 movement hypotheses for S_FREE enemy:
        // 0: keep current vel, 1: stop, 2: strafe left of throw, 3: strafe right of throw, 4: retreat
        i64 hvx[5], hvy[5];
        hvx[0] = ep.vx; hvy[0] = ep.vy;
        hvx[1] = 0; hvy[1] = 0;
        hvx[2] = rdiv(-uy * cf.run_v, 1000); hvy[2] = rdiv(ux * cf.run_v, 1000);
        hvx[3] = rdiv(uy * cf.run_v, 1000);  hvy[3] = rdiv(-ux * cf.run_v, 1000);
        hvx[4] = rdiv(ux * cf.run_v, 1000);  hvy[4] = rdiv(uy * cf.run_v, 1000);

        int hits = 0;
        for (int h = 0; h < 5; ++h) {
            i64 ex = ep.x, ey = ep.y;
            bool hit = false;
            for (int s = 0; s < dlen - 1; ++s) {
                i64 nx = ex + hvx[h], ny = ey + hvy[h];
                // Enemy won't walk into wall/pit
                if (!standable(gi, nx, ny, now_g.t + s + 1)) {
                    nx = ex; ny = ey;
                }
                if (s >= cf.throw_pre) {
                    if (seg_near_origin(dx[s] - ex, dy[s] - ey, dx[s + 1] - nx, dy[s + 1] - ny, hit_r)) {
                        hit = true;
                        break;
                    }
                }
                ex = nx; ey = ny;
            }
            if (hit) ++hits;
        }
        return hits;
    }

    bool compute_intercept(const Game& now_g, int target_k, i64 mx, i64 my, i64& aim_x, i64& aim_y, int& hit_step) const {
        const GameInfo& gi = info();
        const Config& cf = gi.cfg;
        Game g = now_g;
        g.over = false;
        i64 tx[18], ty[18];
        bool talive[18];
        tx[0] = g.p[target_k].x;
        ty[0] = g.p[target_k].y;
        talive[0] = g.p[target_k].alive && !g.p[target_k].unknown;
        for (int s = 1; s <= 16; ++s) {
            Action acts[MAXP];
            acts[target_k] = predict_other_action(g, target_k, gi.seat);
            g.over = false;
            g.step(acts);
            tx[s] = g.p[target_k].x;
            ty[s] = g.p[target_k].y;
            talive[s] = g.p[target_k].alive;
        }

        i64 cum = 0;
        i64 dist_at[18];
        for (int s = 0; s <= 16; ++s) {
            if (s < cf.throw_pre) {
                dist_at[s] = 0;
            } else {
                int age = s - int(cf.throw_pre);
                i64 step_d = imax(cf.dart_vmin, cf.dart_v - i64(age) * cf.dart_dec);
                if (cum + step_d > cf.range) step_d = cf.range - cum;
                cum += step_d;
                dist_at[s] = cum;
            }
        }

        i64 best_err = 1e18;
        int best_s = -1;
        for (int s = int(cf.throw_pre); s <= 15; ++s) {
            if (!talive[s]) break;
            i64 d = ilen(tx[s] - mx, ty[s] - my);
            if (d > cf.range + cf.body_r + cf.dart_r) continue;
            i64 prev_d = (s == cf.throw_pre) ? 0 : dist_at[s - 1];
            i64 cur_d = dist_at[s];
            if (d >= prev_d - 300 && d <= cur_d + 350) {
                i64 err = iabs(d - cur_d);
                if (err < best_err) {
                    best_err = err;
                    best_s = s;
                }
            }
        }
        if (best_s < 0) {
            i64 d0 = ilen(tx[0] - mx, ty[0] - my);
            int est_s = int(cf.throw_pre) + int(iclamp(d0 / 750, i64(1), i64(10)));
            best_s = est_s;
        }
        aim_x = tx[best_s];
        aim_y = ty[best_s];
        hit_step = best_s;
        return !wall_between(gi.M(), mx, my, aim_x, aim_y);
    }

    bool check_friendly_fire_safe(const Game& now_g, int me_seat, const Action& act) const {
        const GameInfo& gi = info();
        if (gi.cfg.mode != M_TEAM) return true;
        if (act.act != A_THROW && act.act != A_MELEE) return true;
        if (act.act == A_THROW) {
            const Player& me = now_g.p[me_seat];
            const Config& cf = gi.cfg;
            i64 ux = 0, uy = 0;
            if (scale_to(act.ax, act.ay, 1000, ux, uy)) {
                i64 ex = me.x + rdiv(ux * cf.range, 1000);
                i64 ey = me.y + rdiv(uy * cf.range, 1000);
                i64 hx = ex, hy = ey;
                if (seg_wall(gi.M(), me.x, me.y, ex, ey, hx, hy)) { ex = hx; ey = hy; }
                for (int k = 0; k < now_g.n; ++k) {
                    if (k == me_seat || !is_mate(gi, k) || !now_g.p[k].alive) continue;
                    i64 d1 = point_seg_dist(now_g.p[k].x, now_g.p[k].y, me.x, me.y, ex, ey);
                    i64 d2 = point_seg_dist(now_g.p[k].x + now_g.p[k].vx * 3, now_g.p[k].y + now_g.p[k].vy * 3, me.x, me.y, ex, ey);
                    if (imin(d1, d2) < cf.body_r + cf.dart_r + 320) return false;
                }
            }
        }
        Game g = now_g;
        g.over = false;
        int sim_steps = (act.act == A_THROW) ? 10 : 3;
        for (int s = 0; s < sim_steps; ++s) {
            Action acts[MAXP];
            if (s == 0) acts[me_seat] = act;
            for (int k = 0; k < g.n; ++k) {
                if (k == me_seat) continue;
                acts[k] = predict_other_action(g, k, me_seat);
            }
            g.over = false;
            g.step(acts);
            for (int k = 0; k < g.n; ++k) {
                if (!is_mate(gi, k)) continue;
                if (now_g.p[k].alive && !g.p[k].alive && g.p[k].killer == me_seat) return false;
                if (now_g.p[k].alive && g.p[k].st == S_STUN && g.p[k].kicked_by == me_seat) return false;
            }
        }
        return true;
    }

    void find_block_slashes(const Game& now_g, int me_seat, std::vector<Action>& out_blocks) const {
        const GameInfo& gi = info();
        const Config& cf = gi.cfg;
        if (!cf.block) return;
        const Player& me = now_g.p[me_seat];
        if (now_g.d[me_seat].st != D_HAND) return;
        bool can_melee = (me.st == S_FREE) ||
                         (cf.dash_slash && me.st == S_DASH &&
                          me.timer > cf.dash_post && me.timer <= cf.dash_t + cf.dash_post);
        if (!can_melee) return;

        Game g1 = now_g;
        g1.over = false;
        for (int s = 0; s < cf.slash_pre - 1; ++s) {
            Action a0[MAXP];
            if (s == 0) {
                a0[me_seat].act = A_MELEE;
                a0[me_seat].ax = 1000;
                a0[me_seat].ay = 0;
            }
            for (int k = 0; k < g1.n; ++k) {
                if (k == me_seat) continue;
                a0[k] = predict_other_action(g1, k, me_seat);
            }
            g1.step(a0);
            if (!g1.p[me_seat].alive) return;
        }

        for (int k = 0; k < g1.n; ++k) {
            if (k == me_seat || is_mate(gi, k)) continue;
            const Dart& dk = g1.d[k];
            if (!dart_flying(dk.st)) continue;
            i64 dx = dk.x - g1.p[me_seat].x;
            i64 dy = dk.y - g1.p[me_seat].y;
            i64 d = ilen(dx, dy);
            if (d <= cf.slash_reach && !wall_between(gi.M(), g1.p[me_seat].x, g1.p[me_seat].y, dk.x, dk.y)) {
                Action blk;
                blk.act = A_MELEE;
                if (dx == 0 && dy == 0) { blk.ax = 1000; blk.ay = 0; }
                else scale_to(dx, dy, 1000, blk.ax, blk.ay);
                if (check_friendly_fire_safe(now_g, me_seat, blk)) {
                    out_blocks.push_back(blk);
                }
            }
        }
    }

    bool find_wall_cover(const Game& now_g, int me_seat, const std::vector<int>& enemies, i64& cx_out, i64& cy_out) const {
        const GameInfo& gi = info();
        const Map& M = gi.M();
        const Player& me = now_g.p[me_seat];
        if (enemies.empty()) return false;
        const Player& ep = now_g.p[enemies[0]];

        int sx = iclamp(cell_index(me.x), 0, M.nx - 1);
        int sy = iclamp(cell_index(me.y), 0, M.ny - 1);
        i64 best_d = 1e18;
        bool found = false;
        for (int dy = -6; dy <= 6; ++dy) {
            for (int dx = -6; dx <= 6; ++dx) {
                int ax = sx + dx, ay = sy + dy;
                if (!M.inside(ax, ay)) continue;
                int c = cell_at_step(gi.cfg, M, ax, ay, now_g.t + 16);
                if (c != C_FLOOR && c != C_GRASS) continue;
                i64 px = cell_center(ax), py = cell_center(ay);
                if (wall_between(M, px, py, ep.x, ep.y)) {
                    i64 d = ilen(px - me.x, py - me.y);
                    if (d < best_d && ilen(px - ep.x, py - ep.y) > 2200) {
                        best_d = d;
                        cx_out = px;
                        cy_out = py;
                        found = true;
                    }
                }
            }
        }
        return found;
    }

    Action rollout_self_policy(const Game& g, int me_seat,
                               const std::vector<DartTraj>& trajs, int step_idx) const {
        Action a;
        const GameInfo& gi = info();
        const Config& cf = gi.cfg;
        const Player& me = g.p[me_seat];
        if (!me.alive) return a;

        if (cf.dash_slash && me.st == S_DASH && me.timer > cf.dash_post && me.timer <= cf.dash_t + cf.dash_post) {
            if (g.d[me_seat].st == D_HAND) {
                i64 ux = 0, uy = 0;
                scale_to(me.ax, me.ay, 750, ux, uy);
                i64 fx = me.x + ux, fy = me.y + uy;
                if (standable(gi, fx, fy, g.t + 2) && standable(gi, me.x + ux * 2 / 3, me.y + uy * 2 / 3, g.t + 1)) {
                    for (int k = 0; k < g.n; ++k) {
                        if (k == me_seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].unknown) continue;
                        i64 ex = g.p[k].x + g.p[k].vx * 2;
                        i64 ey = g.p[k].y + g.p[k].vy * 2;
                        i64 d = ilen(ex - fx, ey - fy);
                        if (d <= cf.slash_reach - 60 && !wall_between(gi.M(), fx, fy, ex, ey)) {
                            a.act = A_MELEE;
                            scale_to(ex - fx, ey - fy, 1000, a.ax, a.ay);
                            return a;
                        }
                    }
                }
            }
            return a;
        }

        if (me.st == S_RECALL) {
            bool danger = false;
            for (const auto& tr : trajs) {
                if (step_idx + 1 < tr.len) {
                    i64 d = point_seg_dist(me.x, me.y, tr.x[step_idx], tr.y[step_idx], tr.x[step_idx + 1], tr.y[step_idx + 1]);
                    if (d < cf.body_r + cf.dart_r + 380) { danger = true; break; }
                }
            }
            if (!danger) {
                a.act = A_RECALL;
                return a;
            }
        }

        // Proactive disarm-block inside rollout (s == 1 or 2) for deterministic D_OUT enemy darts
        if (cf.block && me.st == S_FREE && g.d[me_seat].st == D_HAND && (step_idx == 1 || step_idx == 2)) {
            bool enemy_too_close = false;
            for (int k = 0; k < g.n; ++k) {
                if (k == me_seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].unknown) continue;
                if (ilen(g.p[k].x - me.x, g.p[k].y - me.y) < cf.slash_reach + 650) {
                    enemy_too_close = true;
                    break;
                }
            }
            if (!enemy_too_close) {
                for (int k = 0; k < g.n; ++k) {
                    if (k == me_seat || is_mate(gi, k)) continue;
                    const Dart& dk = g.d[k];
                    if (dk.st != D_OUT) continue;
                    i64 sl = dart_step_len(cf, dk);
                    i64 l = imin(sl, dk.left);
                    i64 ndx = dk.x + rdiv(dk.vx * l, 1000);
                    i64 ndy = dk.y + rdiv(dk.vy * l, 1000);
                    i64 d_next = ilen(ndx - me.x, ndy - me.y);
                    // Must not kill us on THIS step (moving from dk -> nd), and must be inside slash_reach at start of next step
                    if (d_next <= cf.slash_reach - 30 &&
                        point_seg_dist(me.x, me.y, dk.x, dk.y, ndx, ndy) > cf.body_r + cf.dart_r + 30 &&
                        !wall_between(gi.M(), me.x, me.y, ndx, ndy)) {
                        a.act = A_MELEE;
                        scale_to(ndx - me.x, ndy - me.y, 1000, a.ax, a.ay);
                        return a;
                    }
                }
            }
        }

        if (me.st != S_FREE && me.st != S_THROW && me.st != S_THROWN && me.st != S_RECALL) return a;

        double best_sc = -1e18;
        i64 bmx = 0, bmy = 0;
        i64 speed = (me.st == S_FREE || me.st == S_RECALL) ? cf.run_v : rdiv(cf.run_v * cf.throw_move, 100);
        i64 ndx = 0, ndy = 0;
        bool has_nd = goal_field.next_dir(me.x, me.y, ndx, ndy);
        if (has_nd && (ndx != 0 || ndy != 0)) scale_to(ndx, ndy, 1000, ndx, ndy);

        for (int i = 0; i <= 8; ++i) {
            i64 dx, dy;
            if (i < 8) {
                dx = DIR16_X[i * 2];
                dy = DIR16_Y[i * 2];
            } else {
                if (!has_nd || (ndx == 0 && ndy == 0)) continue;
                dx = ndx;
                dy = ndy;
            }
            i64 nx = me.x + rdiv(dx * speed, 1000);
            i64 ny = me.y + rdiv(dy * speed, 1000);
            if (!standable(gi, nx, ny, g.t + 1)) continue;
            double sc = -goal_field.dist_mm(nx, ny);
            i64 fs = minfo.point_fall_step(gi, nx, ny);
            if (fs <= g.t + 10) sc -= 50000.0;
            for (const auto& tr : trajs) {
                int s0 = imin(step_idx, tr.len - 1);
                int s1 = imin(step_idx + 2, tr.len - 1);
                if (s0 >= 0 && s1 >= s0) {
                    i64 md = point_seg_dist(nx, ny, tr.x[s0], tr.y[s0], tr.x[s1], tr.y[s1]);
                    if (md < cf.body_r + cf.dart_r + 180) sc -= 400000.0;
                    else if (md < cf.body_r + cf.dart_r + 600) sc -= double(cf.body_r + cf.dart_r + 600 - md) * 160.0;
                }
            }
            if (sc > best_sc) {
                best_sc = sc;
                bmx = dx;
                bmy = dy;
            }
        }
        a.mx = bmx;
        a.my = bmy;
        return a;
    }

    double evaluate_candidate(
        const Game& now_g,
        const Action& cand,
        const std::vector<DartTraj>& trajs,
        const std::vector<int>& enemies,
        int rollout_steps,
        double goal_weight
    ) const {
        const GameInfo& gi = info();
        const Config& cf = gi.cfg;
        const int me_seat = gi.seat;
        const bool is_ffa = (cf.mode == M_FFA);
        const bool is_team = (cf.mode == M_TEAM);

        Game g = now_g;
        g.over = false;

        int init_enemy_alive = 0;
        for (int k = 0; k < g.n; ++k) {
            if (k != me_seat && !is_mate(gi, k) && g.p[k].alive) ++init_enemy_alive;
        }
        i64 init_blocks = g.p[me_seat].n_block;
        i64 init_kicks = g.p[me_seat].kick_hits;
        i64 init_clashes = g.p[me_seat].n_clash;

        double score = 0.0;
        int died_step = -1;
        bool multi_enemy = (is_ffa && enemies.size() >= 2);
        bool my_dart_threw = (cand.act == A_THROW);
        bool model_opp_block = (my_dart_threw && !multi_enemy);

        i64 min_my_dart_to_enemy = 1e18;
        int closest_enemy_to_my_dart = -1;
        i64 min_enemy_dart_to_me = 1e18;
        i64 my_pos_x[14], my_pos_y[14];
        my_pos_x[0] = g.p[me_seat].x;
        my_pos_y[0] = g.p[me_seat].y;
        int pos_cnt = 1;

        for (int s = 0; s < rollout_steps; ++s) {
            Action acts[MAXP];
            if (s == 0) {
                acts[me_seat] = cand;
            } else {
                acts[me_seat] = rollout_self_policy(g, me_seat, trajs, s);
            }
            for (int k = 0; k < g.n; ++k) {
                if (k == me_seat) continue;
                acts[k] = predict_other_action(g, k, me_seat, model_opp_block, s, true);
            }
            g.over = false;
            g.step(acts);

            if (!g.p[me_seat].alive) {
                died_step = s;
                break;
            }
            if (pos_cnt < 14) {
                my_pos_x[pos_cnt] = g.p[me_seat].x;
                my_pos_y[pos_cnt] = g.p[me_seat].y;
                ++pos_cnt;
            }

            for (int k = 0; k < g.n; ++k) {
                if (k == me_seat) continue;
                if (dart_flying(g.d[k].st) || (g.d[k].st == D_RISE && g.d[k].left <= 5)) {
                    i64 dd = ilen(g.d[k].x - g.p[me_seat].x, g.d[k].y - g.p[me_seat].y);
                    if (dd < min_enemy_dart_to_me) min_enemy_dart_to_me = dd;
                }
            }

            if (dart_flying(g.d[me_seat].st)) {
                for (int k = 0; k < g.n; ++k) {
                    if (k == me_seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].unknown) continue;
                    i64 dd = ilen(g.d[me_seat].x - g.p[k].x, g.d[me_seat].y - g.p[k].y);
                    if (dd < min_my_dart_to_enemy) {
                        min_my_dart_to_enemy = dd;
                        closest_enemy_to_my_dart = k;
                    }
                }
            }
        }

        // 1. Survival
        if (died_step >= 0) {
            return -1e9 + died_step * 2e6;
        }

        // 2. Friendly fire check
        if (is_team) {
            for (int k = 0; k < g.n; ++k) {
                if (!is_mate(gi, k)) continue;
                if (now_g.p[k].alive && !g.p[k].alive && g.p[k].killer == me_seat) {
                    score -= 5e8;
                }
                if (now_g.p[k].alive && g.p[k].st == S_STUN && g.p[k].kicked_by == me_seat) {
                    score -= 2e7;
                }
            }
        }

        // 3. Enemy kills (with Multi-Hypothesis Throw Coverage scaling!)
        int end_enemy_alive = 0;
        int my_new_kills = 0;
        int killed_target = -1;
        for (int k = 0; k < g.n; ++k) {
            if (k == me_seat || is_mate(gi, k)) continue;
            if (g.p[k].alive) {
                ++end_enemy_alive;
            } else if (now_g.p[k].alive) {
                if (g.p[k].killer == me_seat) {
                    ++my_new_kills;
                    killed_target = k;
                }
            }
        }
        int enemy_died = init_enemy_alive - end_enemy_alive;
        if (my_new_kills > 0) {
            double kill_val = my_new_kills * (is_ffa ? 4.5e7 : 3.5e7);
            if (my_dart_threw && killed_target >= 0) {
                int cov = evaluate_throw_coverage(now_g, me_seat, killed_target, cand.ax, cand.ay);
                // Scale kill value by coverage (5/5 = 100%, 3/5 = 65%, 1/5 = 12%!)
                // This prevents wasting our dart on easily dodged long throws!
                double cov_mult = (cov >= 4) ? 1.0 : (cov == 3 ? 0.70 : (cov == 2 ? 0.35 : 0.08));
                if (is_ffa && cov >= 2) cov_mult = std::max(cov_mult, 0.55);
                kill_val *= cov_mult;
            }
            score += kill_val;
        } else if (enemy_died > 0) {
            score += enemy_died * 8e6;
        }

        // 4. Blocks
        if (g.p[me_seat].n_block > init_blocks) {
            score += 1.1e7 * double(g.p[me_seat].n_block - init_blocks);
        }

        // 5. Kicks & Anti-Suicide-Kick against armed enemies who can slash back!
        if (g.p[me_seat].kick_hits > init_kicks) {
            bool pit_kill = false;
            bool kicked_armed_can_slash = false;
            for (int k = 0; k < g.n; ++k) {
                if (k == me_seat || is_mate(gi, k) || !g.p[k].alive) continue;
                if (g.p[k].st == S_STUN && g.p[k].kicked_by == me_seat) {
                    const Player& ep0 = now_g.p[k];
                    bool can_slash_now = (now_g.d[k].st == D_HAND) &&
                        (ep0.st == S_FREE || ep0.st == S_DASH ||
                         ((ep0.st == S_THROWN || ep0.st == S_SLASHED || ep0.st == S_KICKED) && ep0.timer <= 1));
                    if (can_slash_now) {
                        kicked_armed_can_slash = true;
                    }
                    Game gk = g;
                    gk.over = false;
                    Action empty_acts[MAXP];
                    for (int ss = 0; ss < cf.kick_stun + 2 && gk.p[k].alive && gk.p[k].st == S_STUN; ++ss) {
                        gk.step(empty_acts);
                    }
                    if (!gk.p[k].alive) {
                        pit_kill = true;
                    }
                }
            }
            if (kicked_armed_can_slash) {
                // Armed enemy who can slash beats kick on the exact same step -> suicide!
                score -= 4.5e6;
            } else if (pit_kill) {
                score += is_ffa ? 4.5e7 : 3.5e7;
            } else {
                // Great kick: interrupts throw/recall or kicks unarmed enemy!
                score += 5.0e6 * double(g.p[me_seat].kick_hits - init_kicks);
            }
        }

        // 6. Active dart & D_RISE clearance
        i64 hit_r = cf.body_r + cf.dart_r;
        if (min_enemy_dart_to_me < hit_r + 440) {
            score -= double(hit_r + 440 - min_enemy_dart_to_me) * 2600.0;
        }

        // 7. Delay-blindspot / Ghost-threat & Anti-Pit-Kick check!
        const Player& me_now = now_g.p[me_seat];
        const Player& me_end = g.p[me_seat];
        int los_armed_enemies = 0;
        for (int ek : enemies) {
            const Player& ep = now_g.p[ek];
            if (!ep.alive || ep.unknown) continue;
            i64 d_now = ilen(ep.x - me_now.x, ep.y - me_now.y);
            bool los = !wall_between(gi.M(), ep.x, ep.y, me_now.x, me_now.y);

            if (now_g.d[ek].st == D_HAND && (ep.st == S_FREE || ep.st == S_THROW) && d_now < 5800 && los) {
                ++los_armed_enemies;
                int chk_s = imin(pos_cnt - 1, int(iclamp(d_now / 820, i64(1), i64(4))));
                i64 perp = point_seg_dist(my_pos_x[chk_s], my_pos_y[chk_s], ep.x, ep.y,
                                          me_now.x + (me_now.x - ep.x), me_now.y + (me_now.y - ep.y));
                if (perp < hit_r + 180) {
                    double mult = (cand.act == A_DASH || cand.act == A_RECALL) ? 700.0 : 105.0;
                    if (now_g.d[me_seat].st != D_HAND) mult *= 1.6;
                    score -= double(hit_r + 180 - perp) * mult;
                }
                // Anti-snipe: walking straight down the barrel of an armed S_FREE enemy makes their DELAY=4 throw unreactable!
                if (d_now > 1900 && d_now < 5300 && cand.act == A_NONE && (cand.mx != 0 || cand.my != 0)) {
                    i64 to_ex = ep.x - me_now.x, to_ey = ep.y - me_now.y;
                    i64 dot = cand.mx * to_ex + cand.my * to_ey;
                    i64 ml = ilen(cand.mx, cand.my);
                    if (dot > 0 && ml > 0 && dot * 1000 > 860 * ml * d_now) {
                        score -= is_ffa ? 18000.0 : 14000.0;
                    }
                }
                // True Ghost-Dart lead-ray check: if enemy threw 3 steps ago using our old velocity (hist_p[t-3]),
                // staying on that exact old-velocity ray walks straight into an invisible DELAY=4 dart!
                i64 t_old = now_g.t - 3;
                if (t_old >= 0 && d_now > 1800 && d_now < 5600) {
                    int idx_old = int(t_old % HIST_SZ);
                    if (hist_t[idx_old] == t_old) {
                        const Player& mold = hist_p[idx_old];
                        i64 flight_s = iclamp(d_now / 800, i64(2), i64(6));
                        i64 aim_gx = mold.x + mold.vx * (flight_s + 2);
                        i64 aim_gy = mold.y + mold.vy * (flight_s + 2);
                        i64 gperp = point_seg_dist(my_pos_x[chk_s], my_pos_y[chk_s], ep.x, ep.y,
                                                   ep.x + (aim_gx - ep.x) * 2, ep.y + (aim_gy - ep.y) * 2);
                        if (gperp < hit_r + 80) {
                            double gmult = (cand.act == A_DASH || cand.act == A_RECALL) ? 350.0 : 38.0;
                            score -= double(hit_r + 80 - gperp) * gmult;
                        }
                    }
                }
            }

            // Close melee / kick threat (and specifically LETHAL PIT-KICK threat!)
            if (d_now < 2700 && (ep.st == S_FREE || ep.st == S_DASH) && los) {
                int s_chk = imin(2, pos_cnt - 1);
                i64 cx = my_pos_x[s_chk], cy = my_pos_y[s_chk];
                i64 d_after = ilen(ep.x - cx, ep.y - cy);
                if (d_after < cf.slash_reach + 450 && my_new_kills == 0 && g.p[me_seat].kick_hits == init_kicks) {
                    if (now_g.d[ek].st == D_HAND) {
                        score -= double(cf.slash_reach + 450 - d_after) * 230.0;
                    } else {
                        // Check if being kicked ~2797mm away from this unarmed enemy lands us in a pit!
                        i64 kx = cx - ep.x, ky = cy - ep.y;
                        i64 kl = ilen(kx, ky);
                        bool kick_lands_pit = false;
                        if (kl > 0) {
                            i64 lx = cx + rdiv(kx * 2797, kl);
                            i64 ly = cy + rdiv(ky * 2797, kl);
                            if (!standable(gi, lx, ly, now_g.t + s_chk + cf.kick_stun)) {
                                kick_lands_pit = true;
                            }
                        }
                        if (kick_lands_pit && d_after < cf.kick_reach + 320) {
                            // Lethal pit-kick danger! Treat almost as lethal as walking into a dart
                            score -= 3.5e6 + double(cf.kick_reach + 320 - d_after) * 1500.0;
                        } else {
                            double kmult = kick_lands_pit ? 900.0 : (is_ffa ? 160.0 : 105.0);
                            score -= double(cf.slash_reach + 450 - d_after) * kmult;
                        }
                    }
                }
            }
        }
        if (los_armed_enemies >= 1 && cand.act == A_NONE && cand.mx == 0 && cand.my == 0 && me_now.st == S_FREE) {
            score -= 26000.0;
        }
        if (is_ffa && los_armed_enemies >= 2) {
            score -= double(los_armed_enemies - 1) * 50000.0;
        }

        // 8. Weapon economy & Throw quality
        const Dart& md_end = g.d[me_seat];
        if (md_end.st == D_HAND) {
            score += 92000.0;
        } else if (md_end.st == D_BACK || md_end.st == D_CALL) {
            score += 50000.0 - double(ilen(md_end.x - me_end.x, md_end.y - me_end.y)) * 3.0;
            if (closest_enemy_to_my_dart >= 0 && min_my_dart_to_enemy < hit_r + 900) {
                bool tgt_armed_free = (cf.block && now_g.d[closest_enemy_to_my_dart].st == D_HAND &&
                                       now_g.p[closest_enemy_to_my_dart].st == S_FREE);
                if (!tgt_armed_free) {
                    score += double(hit_r + 900 - min_my_dart_to_enemy) * 220.0;
                } else {
                    score -= double(hit_r + 900 - min_my_dart_to_enemy) * 40.0;
                }
            }
        } else if (md_end.st == D_OUT) {
            if (my_dart_threw && my_new_kills == 0) {
                bool good_throw = false;
                if (closest_enemy_to_my_dart >= 0) {
                    const Player& tp = now_g.p[closest_enemy_to_my_dart];
                    i64 dist_t = ilen(tp.x - me_now.x, tp.y - me_now.y);
                    bool target_can_block = (cf.block && now_g.d[closest_enemy_to_my_dart].st == D_HAND && tp.st == S_FREE);
                    if (!target_can_block) {
                        if (min_my_dart_to_enemy < hit_r + 800) {
                            score += 145000.0 + double(hit_r + 800 - min_my_dart_to_enemy) * 140.0;
                            good_throw = true;
                        }
                    } else {
                        i64 max_d = multi_enemy ? 4900 : 3800;
                        if (dist_t <= max_d && min_my_dart_to_enemy < hit_r + 500) {
                            score += 100000.0 + double(hit_r + 500 - min_my_dart_to_enemy) * 95.0;
                            good_throw = true;
                        } else if (dist_t > max_d + 200) {
                            score -= 130000.0;
                        }
                    }
                }
                if (!good_throw) score -= 50000.0;
            }
        } else if (md_end.st == D_GROUND) {
            if (my_dart_threw && my_new_kills == 0) {
                score -= 220000.0;
            }
            score -= 55000.0 + double(ilen(md_end.x - me_end.x, md_end.y - me_end.y)) * 4.5;
        } else if (md_end.st == D_RISE) {
            score -= 12000.0 - double(cf.recall_pre - md_end.left) * 4200.0;
        }

        if (my_dart_threw && g.p[me_seat].n_clash > init_clashes) {
            score -= 12000.0;
        }
        if (cand.act == A_MELEE && my_new_kills == 0 && g.p[me_seat].n_block == init_blocks && g.p[me_seat].kick_hits == init_kicks) {
            score -= 400000.0;
        }
        if (cand.act == A_DASH && my_new_kills == 0) {
            bool picked_up = (now_g.d[me_seat].st == D_GROUND && g.d[me_seat].st == D_HAND);
            if (!picked_up) score -= 36000.0;
        }

        // 9. Collapse & Pit safety
        i64 fs_end = minfo.point_fall_step(gi, me_end.x, me_end.y);
        i64 steps_left_fall = fs_end - g.t;
        if (steps_left_fall <= 16) {
            score -= 800000.0;
        } else if (steps_left_fall <= 45) {
            score -= double(45 - steps_left_fall) * 5000.0;
        }
        int sdist = minfo.safe_dist_at(me_end.x, me_end.y);
        double collapse_weight = (g.t >= cf.col_start - 70) ? 380.0 : (is_ffa ? 35.0 : 18.0);
        score -= double(sdist) * collapse_weight;

        bool near_pit = false;
        for (int d = 0; d < 8; ++d) {
            i64 px = me_end.x + rdiv(DIR16_X[d * 2] * 650, 1000);
            i64 py = me_end.y + rdiv(DIR16_Y[d * 2] * 650, 1000);
            if (!standable(gi, px, py, g.t + 12)) {
                near_pit = true;
                break;
            }
        }
        if (near_pit) score -= 5500.0;

        // 10. Path-distance progress toward strategic goal
        score -= goal_field.dist_mm(me_end.x, me_end.y) * goal_weight;

        // 11. Combat spacing & FFA multi-threat avoidance
        int close_enemies = 0;
        for (int k = 0; k < g.n; ++k) {
            if (k == me_seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].unknown) continue;
            i64 d = ilen(g.p[k].x - me_end.x, g.p[k].y - me_end.y);
            bool enemy_armed = (g.d[k].st == D_HAND);
            if (d < 5000) ++close_enemies;
            if (md_end.st == D_HAND) {
                if (enemy_armed && d < 1850 && my_new_kills == 0) {
                    score -= double(1850 - d) * 26.0;
                }
            } else {
                if (enemy_armed && d < 4100) {
                    score -= double(4100 - d) * 36.0;
                }
            }
        }
        if (is_ffa && close_enemies >= 2) {
            score -= double(close_enemies - 1) * 42000.0;
        }

        // 12. 4v4 teammate spacing
        if (is_team) {
            for (int k = 0; k < g.n; ++k) {
                if (!is_mate(gi, k) || !g.p[k].alive) continue;
                i64 d = ilen(g.p[k].x - me_end.x, g.p[k].y - me_end.y);
                if (d < 1500) {
                    score -= double(1500 - d) * 22.0;
                }
            }
        }

        // 13. Grass stealth bonus
        if (md_end.st == D_HAND && me_end.expose == 0 &&
            cell_of_point(cf, gi.M(), me_end.x, me_end.y, g.t) == C_GRASS) {
            score += is_ffa ? 5500.0 : 2500.0;
        }

        return score;
    }

    Action decide(const Obs& o) {
        const GameInfo& gi = info();
        const Config& cf = gi.cfg;
        const int me_seat = o.seat;
        Action fallback;
        if (!o.me().alive) return fallback;

        StepTimer timer;
        i64 budget_us = (cf.mode == M_TEAM) ? 3500 : (cf.mode == M_FFA ? 4600 : 5400);
        timer.start(budget_us);

        for (int k = 0; k < o.n; ++k) {
            if (k == me_seat || is_mate(gi, k)) continue;
            if (o.p[k].alive && o.p[k].vis) {
                emem[k].seen = true;
                emem[k].last_t = o.t;
                emem[k].x = o.p[k].x;
                emem[k].y = o.p[k].y;
                emem[k].vx = o.p[k].vx;
                emem[k].vy = o.p[k].vy;
                emem[k].dart_st = o.d[k].st;
            }
        }

        Game now_g = reconstruct_now(o);
        const Player& me = now_g.p[me_seat];
        const Dart& md = now_g.d[me_seat];
        const bool is_ffa = (cf.mode == M_FFA);

        std::vector<DartTraj> trajs;
        collect_dart_trajs(now_g, me_seat, trajs, 14);

        std::vector<int> enemies;
        for (int i = 1; i < o.n; ++i) {
            int k = (me_seat + i) % o.n;
            if (is_mate(gi, k) || !now_g.p[k].alive || now_g.p[k].unknown) continue;
            enemies.push_back(k);
        }
        std::sort(enemies.begin(), enemies.end(), [&](int a, int b) {
            return dist2(now_g.p[a].x, now_g.p[a].y, me.x, me.y) <
                   dist2(now_g.p[b].x, now_g.p[b].y, me.x, me.y);
        });

        bool dart_camped = false;
        if (md.st == D_GROUND) {
            i64 my_dd = ilen(md.x - me.x, md.y - me.y);
            for (int ek : enemies) {
                if (now_g.d[ek].st != D_HAND) continue;
                const Player& ep = now_g.p[ek];
                i64 e_dd = ilen(ep.x - md.x, ep.y - md.y);
                if (e_dd < 2600 && e_dd < my_dd + 600) {
                    dart_camped = true;
                    break;
                }
                if (point_seg_dist(ep.x, ep.y, me.x, me.y, md.x, md.y) < 1500 && my_dd > 2200) {
                    dart_camped = true;
                    break;
                }
            }
        }

        i64 raw_gx = minfo.safe_cx, raw_gy = minfo.safe_cy;
        double goal_weight = 22.0;
        bool need_pickup = (md.st == D_GROUND && !dart_camped);
        bool urgent_collapse = (minfo.point_fall_step(gi, me.x, me.y) <= o.t + 55);

        if (urgent_collapse) {
            raw_gx = minfo.safe_cx;
            raw_gy = minfo.safe_cy;
            goal_weight = 35.0;
        } else if (md.st == D_GROUND && dart_camped) {
            i64 wcx = 0, wcy = 0;
            if (find_wall_cover(now_g, me_seat, enemies, wcx, wcy)) {
                raw_gx = wcx;
                raw_gy = wcy;
                goal_weight = 26.0;
            } else if (!enemies.empty()) {
                const Player& ep = now_g.p[enemies[0]];
                i64 dx = me.x - ep.x, dy = me.y - ep.y;
                i64 px = -dy, py = dx;
                if (((o.t / 14) + me_seat) % 2 == 0) { px = -px; py = -py; }
                i64 gx = me.x + dx / 2 + px / 2;
                i64 gy = me.y + dy / 2 + py / 2;
                if (standable(gi, gx, gy, o.t + 15)) {
                    raw_gx = gx;
                    raw_gy = gy;
                }
                goal_weight = 18.0;
            }
        } else if (need_pickup) {
            raw_gx = md.x;
            raw_gy = md.y;
            goal_weight = 32.0;
        } else if (!enemies.empty()) {
            int tgt = enemies[0];
            if (is_ffa && enemies.size() >= 2) {
                int vuln = -1;
                for (int ek : enemies) {
                    if ((now_g.d[ek].st != D_HAND || now_g.p[ek].st == S_STUN || now_g.p[ek].st == S_SLASHED || now_g.p[ek].st == S_RECALL) &&
                        ilen(now_g.p[ek].x - me.x, now_g.p[ek].y - me.y) < 6400) {
                        vuln = ek;
                        break;
                    }
                }
                if (vuln >= 0) {
                    tgt = vuln;
                } else {
                    i64 cx = 0, cy = 0;
                    for (int ek : enemies) { cx += now_g.p[ek].x; cy += now_g.p[ek].y; }
                    cx /= i64(enemies.size());
                    cy /= i64(enemies.size());
                    i64 fx = me.x + (me.x - cx) / 2;
                    i64 fy = me.y + (me.y - cy) / 2;
                    fx = (fx * 2 + minfo.safe_cx) / 3;
                    fy = (fy * 2 + minfo.safe_cy) / 3;
                    if (standable(gi, fx, fy, o.t + 20)) {
                        raw_gx = fx;
                        raw_gy = fy;
                        goal_weight = 14.0;
                        tgt = -1;
                    }
                }
            }

            if (tgt >= 0) {
                const Player& ep = now_g.p[tgt];
                if (md.st == D_HAND) {
                    i64 d = ilen(ep.x - me.x, ep.y - me.y);
                    bool enemy_armed = (now_g.d[tgt].st == D_HAND);
                    if (!enemy_armed) {
                        raw_gx = ep.x;
                        raw_gy = ep.y;
                        goal_weight = 26.0;
                    } else if (d > 2900) {
                        // 48-deg diagonal weave (period 9 in 1v1, 12 in FFA) to defeat DELAY=4 lead shots
                        i64 dx = ep.x - me.x, dy = ep.y - me.y;
                        int period = is_ffa ? 12 : 9;
                        int sgn = (((o.t / period) + me_seat) % 2 == 0) ? 1 : -1;
                        // cos(48 deg)=669, sin(48 deg)=743
                        i64 rx = rdiv(dx * 669 - sgn * dy * 743, 1000);
                        i64 ry = rdiv(sgn * dx * 743 + dy * 669, 1000);
                        scale_to(rx, ry, imin(d, i64(2800)), rx, ry);
                        if (standable(gi, me.x + rx, me.y + ry, o.t + 15) && d < 6200) {
                            raw_gx = me.x + rx;
                            raw_gy = me.y + ry;
                        } else {
                            raw_gx = ep.x;
                            raw_gy = ep.y;
                        }
                        goal_weight = is_ffa ? 16.0 : 24.0;
                    } else {
                        i64 dx = ep.x - me.x, dy = ep.y - me.y;
                        i64 px = -dy, py = dx;
                        if (((o.t / 13) + me_seat) % 2 == 0) { px = -px; py = -py; }
                        scale_to(px, py, 2200, px, py);
                        raw_gx = me.x + px;
                        raw_gy = me.y + py;
                        if (!standable(gi, raw_gx, raw_gy, o.t + 15)) {
                            raw_gx = minfo.safe_cx;
                            raw_gy = minfo.safe_cy;
                        }
                        goal_weight = 18.0;
                    }
                } else if (md.st == D_BACK || md.st == D_CALL) {
                    i64 ex = ep.x - md.x, ey = ep.y - md.y;
                    i64 el = ilen(ex, ey);
                    if (el > 100 && ilen(ep.x - me.x, ep.y - me.y) > 2200) {
                        scale_to(ex, ey, 2200, ex, ey);
                        i64 cx = ep.x + ex, cy = ep.y + ey;
                        if (standable(gi, cx, cy, o.t + 10)) {
                            raw_gx = cx;
                            raw_gy = cy;
                        }
                    }
                    goal_weight = 18.0;
                } else {
                    i64 dx = me.x - ep.x, dy = me.y - ep.y;
                    scale_to(dx, dy, 3000, dx, dy);
                    raw_gx = me.x + dx;
                    raw_gy = me.y + dy;
                    if (!standable(gi, raw_gx, raw_gy, o.t + 10)) {
                        raw_gx = minfo.safe_cx;
                        raw_gy = minfo.safe_cy;
                    }
                    goal_weight = 18.0;
                }
            }
        } else {
            for (int k = 0; k < o.n; ++k) {
                if (k == me_seat || is_mate(gi, k) || !o.p[k].alive) continue;
                if (emem[k].seen && o.t - emem[k].last_t < 90) {
                    raw_gx = emem[k].x;
                    raw_gy = emem[k].y;
                    break;
                }
            }
        }

        goal_field.compute(gi, raw_gx, raw_gy, o.t);

        std::vector<Action> cands;
        cands.reserve(64);
        auto add_cand = [&](const Action& a) { cands.push_back(a); };

        // 1. Block-slash candidates
        find_block_slashes(now_g, me_seat, cands);

        // 2. Movement-only candidates
        if (me.st == S_FREE || me.st == S_THROW || me.st == S_THROWN || me.st == S_RECALL) {
            i64 ndx = 0, ndy = 0;
            if (goal_field.next_dir(me.x, me.y, ndx, ndy) && (ndx != 0 || ndy != 0)) {
                Action to_wp;
                scale_to(ndx, ndy, 1000, to_wp.mx, to_wp.my);
                add_cand(to_wp);
            }

            Action stay;
            if (me.st == S_RECALL) stay.act = A_RECALL;
            add_cand(stay);

            int dir_step = (cf.mode == M_TEAM) ? 2 : 1;
            for (int d = 0; d < 16; d += dir_step) {
                Action mv;
                mv.mx = DIR16_X[d];
                mv.my = DIR16_Y[d];
                add_cand(mv);
            }
        } else {
            add_cand(Action{});
        }

        // 3. Melee (Slash / Kick) candidates
        bool can_melee = (me.st == S_FREE) ||
                         (cf.dash_slash && me.st == S_DASH &&
                          me.timer > cf.dash_post && me.timer <= cf.dash_t + cf.dash_post);
        if (can_melee) {
            for (int ek : enemies) {
                const Player& ep = now_g.p[ek];
                // Never dash-cancel into an unarmed kick against an armed mobile enemy (g15 fix)
                if (me.st == S_DASH && md.st != D_HAND && now_g.d[ek].st == D_HAND &&
                    (ep.st == S_FREE || ep.st == S_DASH)) continue;
                i64 d = ilen(ep.x - me.x, ep.y - me.y);
                i64 max_r = (me.st == S_DASH) ? (cf.slash_reach + 1250) : (cf.slash_reach + 850);
                if (d <= max_r) {
                    i64 evx = ep.vx, evy = ep.vy;
                    if (ep.st == S_DASH && ep.timer > cf.dash_post && ep.timer <= cf.dash_t + cf.dash_post) {
                        scale_to(ep.ax, ep.ay, cf.dash_v, evx, evy);
                    }
                    i64 sx = me.x, sy = me.y;
                    if (me.st == S_DASH) {
                        i64 ux = 0, uy = 0;
                        scale_to(me.ax, me.ay, 750, ux, uy);
                        sx += ux; sy += uy;
                    }
                    i64 prev_ax = 99999, prev_ay = 99999;
                    for (int lead : {2, 1}) {
                        i64 ax = (ep.x + evx * lead) - sx;
                        i64 ay = (ep.y + evy * lead) - sy;
                        if (ax == 0 && ay == 0) { ax = 1000; ay = 0; }
                        Action ml;
                        ml.act = A_MELEE;
                        scale_to(ax, ay, 1000, ml.ax, ml.ay);
                        if (ml.ax == prev_ax && ml.ay == prev_ay) continue;
                        prev_ax = ml.ax; prev_ay = ml.ay;
                        if (check_friendly_fire_safe(now_g, me_seat, ml)) {
                            add_cand(ml);
                        }
                    }
                }
            }
        }

        // 4. Throw candidates
        if (me.st == S_FREE && md.st == D_HAND) {
            std::vector<int> throw_tgts = enemies;
            if (is_ffa && throw_tgts.size() > 1) {
                std::sort(throw_tgts.begin(), throw_tgts.end(), [&](int a, int b) {
                    bool va = (now_g.d[a].st != D_HAND || now_g.p[a].st != S_FREE);
                    bool vb = (now_g.d[b].st != D_HAND || now_g.p[b].st != S_FREE);
                    if (va != vb) return va;
                    return dist2(now_g.p[a].x, now_g.p[a].y, me.x, me.y) <
                           dist2(now_g.p[b].x, now_g.p[b].y, me.x, me.y);
                });
            }
            int max_tgts = imin(int(throw_tgts.size()), 2);
            i64 tmx = 0, tmy = 0;
            if (goal_field.next_dir(me.x, me.y, tmx, tmy) && (tmx != 0 || tmy != 0)) {
                scale_to(tmx, tmy, 1000, tmx, tmy);
            }
            for (int ti = 0; ti < max_tgts; ++ti) {
                int ek = throw_tgts[ti];
                const Player& ep = now_g.p[ek];
                i64 d = ilen(ep.x - me.x, ep.y - me.y);
                if (d > cf.range + 400) continue;

                i64 smx = -(ep.y - me.y), smy = (ep.x - me.x);
                if (((o.t / 13) + me_seat) % 2 == 0) { smx = -smx; smy = -smy; }
                if (smx != 0 || smy != 0) scale_to(smx, smy, 1000, smx, smy);

                i64 ix = ep.x, iy = ep.y;
                int hit_s = 0;
                if (compute_intercept(now_g, ek, me.x, me.y, ix, iy, hit_s)) {
                    Action th;
                    th.mx = smx;
                    th.my = smy;
                    th.act = A_THROW;
                    scale_to(ix - me.x, iy - me.y, 1000, th.ax, th.ay);
                    if (check_friendly_fire_safe(now_g, me_seat, th)) {
                        add_cand(th);
                        if (ti == 0) {
                            Action th_alt = th;
                            th_alt.mx = -smx;
                            th_alt.my = -smy;
                            add_cand(th_alt);
                        }
                    }
                    if (ep.st == S_FREE && d > 1800 && d < 4600 && ti == 0) {
                        for (int sgn : {-1, 1}) {
                            Action th2 = th;
                            th2.ax = rdiv(th.ax * 990 - sgn * th.ay * 139, 1000);
                            th2.ay = rdiv(sgn * th.ax * 139 + th.ay * 990, 1000);
                            if (check_friendly_fire_safe(now_g, me_seat, th2)) {
                                add_cand(th2);
                            }
                        }
                    }
                }
                if (!wall_between(gi.M(), me.x, me.y, ep.x, ep.y)) {
                    Action th0;
                    th0.mx = tmx;
                    th0.my = tmy;
                    th0.act = A_THROW;
                    scale_to(ep.x - me.x, ep.y - me.y, 1000, th0.ax, th0.ay);
                    if (check_friendly_fire_safe(now_g, me_seat, th0)) {
                        add_cand(th0);
                    }
                }
            }
        }

        // 5. Dash candidates
        if (me.st == S_FREE && me.cd == 0) {
            auto try_add_dash = [&](i64 dx, i64 dy) {
                if (dx == 0 && dy == 0) return;
                i64 ux = 0, uy = 0;
                scale_to(dx, dy, 1000, ux, uy);
                i64 lx = me.x + rdiv(ux * cf.dash_v * cf.dash_t, 1000);
                i64 ly = me.y + rdiv(uy * cf.dash_v * cf.dash_t, 1000);
                bool land_ok = standable(gi, lx, ly, o.t + cf.dash_pre + cf.dash_t);
                if (!land_ok && cf.dash_slash && md.st == D_HAND) {
                    i64 mx2 = me.x + rdiv(ux * (cf.dash_v * 2 + 750), 1000);
                    i64 my2 = me.y + rdiv(uy * (cf.dash_v * 2 + 750), 1000);
                    land_ok = standable(gi, mx2, my2, o.t + cf.dash_pre + 4);
                }
                if (!land_ok) return;
                Action da;
                da.act = A_DASH;
                da.ax = ux;
                da.ay = uy;
                add_cand(da);
            };

            if (urgent_collapse || goal_field.dist_mm(me.x, me.y) > 20000.0) {
                try_add_dash(minfo.safe_cx - me.x, minfo.safe_cy - me.y);
                for (int d = 0; d < 16; d += 4) try_add_dash(DIR16_X[d], DIR16_Y[d]);
            }
            if (need_pickup) {
                i64 dd = ilen(md.x - me.x, md.y - me.y);
                if (dd > 1200 && dd < 4200) try_add_dash(md.x - me.x, md.y - me.y);
            }
            if (!enemies.empty() && md.st == D_HAND) {
                int max_dt = imin(int(enemies.size()), 2);
                for (int ti = 0; ti < max_dt; ++ti) {
                    int ek = enemies[ti];
                    const Player& ep = now_g.p[ek];
                    i64 d = ilen(ep.x - me.x, ep.y - me.y);
                    bool enemy_vuln = (now_g.d[ek].st != D_HAND || ep.st != S_FREE);
                    if (ti > 0 && !enemy_vuln) continue;
                    i64 max_dash_d = enemy_vuln ? 4600 : 2750;
                    if (d > 1400 && d < max_dash_d && !wall_between(gi.M(), me.x, me.y, ep.x, ep.y)) {
                        try_add_dash(ep.x - me.x, ep.y - me.y);
                        try_add_dash(ep.x + ep.vx * 5 - me.x, ep.y + ep.vy * 5 - me.y);
                    }
                }
            }
            for (const auto& tr : trajs) {
                if (tr.len >= 2) {
                    i64 dx = tr.x[1] - tr.x[0], dy = tr.y[1] - tr.y[0];
                    if (dx != 0 || dy != 0) {
                        try_add_dash(-dy, dx);
                        try_add_dash(dy, -dx);
                    }
                }
            }
        }

        // 6. Smart Recall candidate (allow recall from wall cover or safe distance even if dart is camped!)
        if (cf.recall && me.st == S_FREE && md.st == D_GROUND) {
            i64 dd = ilen(md.x - me.x, md.y - me.y);
            double walk_d = goal_field.dist_mm(me.x, me.y);
            bool in_wall_cover = true;
            i64 nearest_los_armed = 1e18;
            for (int ek : enemies) {
                const Player& ep = now_g.p[ek];
                if (!wall_between(gi.M(), me.x, me.y, ep.x, ep.y)) {
                    in_wall_cover = false;
                    if (now_g.d[ek].st == D_HAND) {
                        i64 ed = ilen(ep.x - me.x, ep.y - me.y);
                        if (ed < nearest_los_armed) nearest_los_armed = ed;
                    }
                }
            }
            if (in_wall_cover || (nearest_los_armed > 4300 && (walk_d > 2600.0 || dd > 2500 || dart_camped))) {
                Action rc;
                rc.act = A_RECALL;
                add_cand(rc);
            }
        }

        int rollout_steps = (cf.mode == M_TEAM) ? 6 : 9;
        Action best_act = cands.empty() ? fallback : cands[0];
        double best_score = -1e18;

        for (size_t i = 0; i < cands.size(); ++i) {
            if (i >= 10 && timer.expired()) break;
            double sc = evaluate_candidate(now_g, cands[i], trajs, enemies, rollout_steps, goal_weight);
            if (sc > best_score) {
                best_score = sc;
                best_act = cands[i];
            }
        }

        if (cf.mode == M_TEAM) {
            best_act.msg = encode_pos_msg(me.x, me.y);
        }

        int idx = int(o.t % HIST_SZ);
        hist_t[idx] = o.t;
        hist_p[idx] = o.p[me_seat];
        hist_d[idx] = o.d[me_seat];
        hist_act[idx] = best_act;
        my_prev_dart_st = int(o.d[me_seat].st);

        return best_act;
    }
};

}  // namespace

DART_MAIN(Bot)