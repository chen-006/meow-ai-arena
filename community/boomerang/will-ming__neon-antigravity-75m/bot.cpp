// player.cpp - Boomerang Brawl AI (v12)
// Final Championship Build (1v1 + 4-Player FFA + 4v4 Team):
// - Preserves v11's dominant 1v1 engine (70.3% over 116 games vs strong across 8 maps, beats v10 33-27 & v4 21-19).
// - FFA-specific multi-opponent mastery (when alive_enemies >= 2):
//   1. Keeps conservative disarm discipline in multi-enemy FFA (avoids 3rd-party punishes while preserving sharp 1v1 punishes).
//   2. Scopes return-dart proximity to actual threat corridor in FFA & restores fast uncontested dash re-arming (verified by 10-step return-dart steer check) so we never stay naked to 3rd-party slashes.
//   3. Restores safe edge pit-kicks (checks exact non-pit cell instead of blocking pit_dist==1) for high FFA kill conversion.
#include "dart.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

using namespace dart;

namespace {

constexpr int MAX_CELLS = 3600;
constexpr int MAX_STEPS_HIST = 1024;

constexpr i64 DIR16_X[16] = {
    1000, 924, 707, 383, 0, -383, -707, -924,
    -1000, -924, -707, -383, 0, 383, 707, 924
};
constexpr i64 DIR16_Y[16] = {
    0, 383, 707, 924, 1000, 924, 707, 383,
    0, -383, -707, -924, -1000, -924, -707, -383
};

struct Pos {
    i64 x = 0, y = 0;
};

struct EnemyBelief {
    bool ever_seen = false;
    bool vis_now = false;
    i64 last_vis_t = -1;
    i64 last_vis_x = 0, last_vis_y = 0;
    i64 x = 0, y = 0;
    i64 threat_x = 0, threat_y = 0;
    i64 vx = 0, vy = 0;
    i64 prev_vx = 0, prev_vy = 0;
    i64 prev_x = 0, prev_y = 0;
    i64 act_vx = 0, act_vy = 0;
    bool turned_recently = false;
    int straight_streak = 0;
    i64 last_st = S_FREE;
};

struct EnemyHyp {
    double weight;
    std::array<Pos, 16> pos;
    bool alive_at[16];
    int lock_rem[16];
};

inline i64 encode_pos_msg(const Map& M, i64 x, i64 y) {
    i64 W = imax(1, M.width());
    i64 H = imax(1, M.height());
    i64 qx = iclamp(rdiv(x * 254, W), 0, 254);
    i64 qy = iclamp(rdiv(y * 254, H), 0, 254);
    return ((qx + 1) << 8) | qy;
}

inline bool decode_pos_msg(const Map& M, i64 msg, i64& x, i64& y) {
    if (msg <= 0) return false;
    i64 qx = (msg >> 8) - 1;
    i64 qy = msg & 255;
    if (qx < 0 || qx > 254 || qy > 254) return false;
    x = rdiv(qx * M.width(), 254);
    y = rdiv(qy * M.height(), 254);
    return true;
}

inline i64 dist2(i64 x0, i64 y0, i64 x1, i64 y1) {
    i64 dx = x1 - x0, dy = y1 - y0;
    return dx * dx + dy * dy;
}

inline i64 dist_mm(i64 x0, i64 y0, i64 x1, i64 y1) {
    return ilen(x1 - x0, y1 - y0);
}

inline double seg_origin_dist(i64 ax, i64 ay, i64 bx, i64 by) {
    double dx = double(bx - ax), dy = double(by - ay);
    double dd = dx * dx + dy * dy;
    double t = 0.0;
    if (dd > 1e-9) {
        t = -(double(ax) * dx + double(ay) * dy) / dd;
        if (t < 0.0) t = 0.0;
        else if (t > 1.0) t = 1.0;
    }
    double px = double(ax) + dx * t;
    double py = double(ay) + dy * t;
    return std::sqrt(px * px + py * py);
}

inline void rotate_vec(i64 ux, i64 uy, double rad, i64& ox, i64& oy) {
    double c = std::cos(rad), s = std::sin(rad);
    double rx = double(ux) * c - double(uy) * s;
    double ry = double(ux) * s + double(uy) * c;
    scale_to(i64(std::llround(rx)), i64(std::llround(ry)), 1000, ox, oy);
}

struct FastGrid {
    int nx = 0, ny = 0;
    int dist[MAX_CELLS];
    static constexpr int MAX_BUCKETS = 2048;
    std::vector<int> buckets[MAX_BUCKETS];

    void compute_from_sources(const Map& M, const std::vector<int>& sources) {
        nx = M.nx;
        ny = M.ny;
        int total = nx * ny;
        for (int i = 0; i < total; ++i) dist[i] = -1;
        for (int b = 0; b < MAX_BUCKETS; ++b) buckets[b].clear();

        auto ok = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= nx || y >= ny) return false;
            int c = M.c[size_t(y) * nx + x];
            return c == C_FLOOR || c == C_GRASS;
        };

        int max_b = 0;
        for (int id : sources) {
            if (id < 0 || id >= total) continue;
            int x = id % nx, y = id / nx;
            if (!ok(x, y)) continue;
            if (dist[id] != 0) {
                dist[id] = 0;
                buckets[0].push_back(id);
            }
        }

        for (int d = 0; d <= max_b && d < MAX_BUCKETS; ++d) {
            for (size_t idx = 0; idx < buckets[d].size(); ++idx) {
                int id = buckets[d][idx];
                if (dist[id] != d) continue;
                int x = id % nx, y = id / nx;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (!dx && !dy) continue;
                        int a = x + dx, b = y + dy;
                        if (!ok(a, b)) continue;
                        if (dx && dy && (!ok(x + dx, y) || !ok(x, y + dy))) continue;
                        int nd = d + ((dx && dy) ? 14 : 10);
                        if (nd >= MAX_BUCKETS) continue;
                        int nid = b * nx + a;
                        if (dist[nid] < 0 || nd < dist[nid]) {
                            dist[nid] = nd;
                            buckets[nd].push_back(nid);
                            if (nd > max_b) max_b = nd;
                        }
                    }
                }
            }
        }
    }

    void compute_from_cell(const Map& M, int sx, int sy) {
        std::vector<int> src;
        if (M.inside(sx, sy)) src.push_back(sy * M.nx + sx);
        compute_from_sources(M, src);
    }

    bool next_waypoint(const Map& M, i64 x, i64 y, i64 gx, i64 gy, i64& wx, i64& wy, int rot_bias = 0) const {
        int sx = cell_index(x), sy = cell_index(y);
        int ex = cell_index(gx), ey = cell_index(gy);
        if (sx == ex && sy == ey) {
            wx = gx; wy = gy;
            return true;
        }
        if (!M.inside(sx, sy)) return false;
        static constexpr int DX[8] = {1, 1, 0, -1, -1, -1, 0, 1};
        static constexpr int DY[8] = {0, 1, 1, 1, 0, -1, -1, -1};
        int best = -1, bx = sx, by = sy;
        for (int k = 0; k < 8; ++k) {
            int i = (k + rot_bias) & 7;
            int dx = DX[i], dy = DY[i];
            int a = sx + dx, b = sy + dy;
            if (!M.inside(a, b)) continue;
            int dv = dist[b * nx + a];
            if (dv < 0) continue;
            if (dx && dy) {
                if (dist[sy * nx + a] < 0 || dist[b * nx + sx] < 0) continue;
            }
            int cost = dv + ((dx && dy) ? 14 : 10);
            if (best < 0 || cost < best) {
                best = cost;
                bx = a; by = b;
            }
        }
        if (best < 0) return false;
        if (bx == ex && by == ey) {
            wx = gx; wy = gy;
        } else {
            wx = cell_center(bx);
            wy = cell_center(by);
        }
        return true;
    }
};

struct Bot {
    GameInfo gi;
    Config cf;
    int nx = 0, ny = 0, ncells = 0;
    int nwave = 0;

    std::vector<std::shared_ptr<const Map>> live_maps;
    std::vector<std::vector<int>> dist_to_core;
    std::vector<std::vector<int>> pit_dist;
    std::vector<std::vector<int>> openness;
    std::vector<i64> cell_fall;
    std::vector<int> grass_cells;
    i64 core_cx = 0, core_cy = 0;

    std::array<Player, MAX_STEPS_HIST> my_p_hist;
    std::array<Dart, MAX_STEPS_HIST> my_d_hist;
    std::array<Action, MAX_STEPS_HIST> my_a_hist;
    std::array<bool, MAX_STEPS_HIST> has_hist{};
    std::array<EnemyBelief, MAXP> belief;
    Dart pred_my_dart_next;
    bool has_pred_my_dart = false;

    i64 last_move_dx = 0, last_move_dy = 0;
    int same_dir_streak = 0;
    int strafe_sign = 1;

    FastGrid scratch_grid;

    void init(const GameInfo& info_) {
        gi = info_;
        cf = gi.cfg;
        const Map& M = gi.M();
        nx = M.nx;
        ny = M.ny;
        ncells = nx * ny;
        nwave = M.nwave;

        strafe_sign = (gi.seat & 1) ? 1 : -1;

        cell_fall.assign(ncells, -1);
        grass_cells.clear();
        int max_w_seen = -1;
        bool any_perm = false;
        for (int y = 0; y < ny; ++y) {
            for (int x = 0; x < nx; ++x) {
                int id = y * nx + x;
                int ct = M.at(x, y);
                if (ct == C_GRASS) grass_cells.push_back(id);
                if (ct == C_PIT) {
                    cell_fall[id] = 0;
                } else {
                    int w = M.wave(x, y);
                    cell_fall[id] = wave_fall_step(cf, w);
                    if (w < 0 && (ct == C_FLOOR || ct == C_GRASS)) any_perm = true;
                    if (w > max_w_seen && (ct == C_FLOOR || ct == C_GRASS)) max_w_seen = w;
                }
            }
        }

        live_maps.resize(nwave + 1);
        for (int w = 0; w <= nwave; ++w) {
            i64 sample_t = (w == 0) ? 0 : wave_fall_step(cf, w - 1);
            live_maps[w] = std::make_shared<const Map>(w == 0 ? M : live_map(cf, M, sample_t));
        }

        std::vector<int> core_cells;
        i64 sumx = 0, sumy = 0;
        for (int y = 0; y < ny; ++y) {
            for (int x = 0; x < nx; ++x) {
                int id = y * nx + x;
                int ct = M.at(x, y);
                if (ct != C_FLOOR && ct != C_GRASS) continue;
                int w = M.wave(x, y);
                if ((any_perm && w < 0) || (!any_perm && w == max_w_seen)) {
                    core_cells.push_back(id);
                    sumx += cell_center(x);
                    sumy += cell_center(y);
                }
            }
        }
        if (!core_cells.empty()) {
            core_cx = sumx / i64(core_cells.size());
            core_cy = sumy / i64(core_cells.size());
        } else {
            core_cx = M.width() / 2;
            core_cy = M.height() / 2;
        }

        dist_to_core.resize(nwave + 1);
        pit_dist.resize(nwave + 1);
        openness.resize(nwave + 1);

        std::vector<int> q(ncells);
        for (int w = 0; w <= nwave; ++w) {
            const Map& Lm = *live_maps[w];
            scratch_grid.compute_from_sources(Lm, core_cells);
            dist_to_core[w].assign(scratch_grid.dist, scratch_grid.dist + ncells);

            auto& pd = pit_dist[w];
            pd.assign(ncells, 99);
            int head = 0, tail = 0;
            for (int y = 0; y < ny; ++y) {
                for (int x = 0; x < nx; ++x) {
                    int id = y * nx + x;
                    int ct = Lm.c[id];
                    if (ct == C_PIT) {
                        pd[id] = 0;
                        q[tail++] = id;
                    } else if (x == 0 || y == 0 || x == nx - 1 || y == ny - 1) {
                        pd[id] = 1;
                    }
                }
            }
            for (int id = 0; id < ncells; ++id) {
                if (pd[id] == 1) q[tail++] = id;
            }
            static constexpr int DX4[4] = {1, -1, 0, 0};
            static constexpr int DY4[4] = {0, 0, 1, -1};
            while (head < tail) {
                int id = q[head++];
                int x = id % nx, y = id / nx;
                int nd = pd[id] + 1;
                for (int d = 0; d < 4; ++d) {
                    int a = x + DX4[d], b = y + DY4[d];
                    if (a < 0 || b < 0 || a >= nx || b >= ny) continue;
                    int nid = b * nx + a;
                    if (nd < pd[nid]) {
                        pd[nid] = nd;
                        q[tail++] = nid;
                    }
                }
            }

            auto& op = openness[w];
            op.assign(ncells, 0);
            for (int y = 0; y < ny; ++y) {
                for (int x = 0; x < nx; ++x) {
                    int cnt = 0;
                    for (int dy = -1; dy <= 1; ++dy) {
                        for (int dx = -1; dx <= 1; ++dx) {
                            if (!dx && !dy) continue;
                            int a = x + dx, b = y + dy;
                            if (!Lm.inside(a, b)) continue;
                            int c = Lm.c[b * nx + a];
                            if (c == C_FLOOR || c == C_GRASS) ++cnt;
                        }
                    }
                    op[y * nx + x] = cnt;
                }
            }
        }

        for (int k = 0; k < gi.n; ++k) {
            belief[k] = EnemyBelief();
            belief[k].x = gi.spx[k];
            belief[k].y = gi.spy[k];
            belief[k].last_vis_x = gi.spx[k];
            belief[k].last_vis_y = gi.spy[k];
            belief[k].threat_x = gi.spx[k];
            belief[k].threat_y = gi.spy[k];
            belief[k].prev_x = gi.spx[k];
            belief[k].prev_y = gi.spy[k];
            belief[k].ever_seen = true;
            belief[k].last_vis_t = 0;
        }
    }

    int fallen_at(i64 t) const {
        if (nwave <= 0 || t < cf.cstart()) return 0;
        i64 f = (t - cf.cstart()) / cf.cevery() + 1;
        return int(iclamp(f, 0, nwave));
    }

    const Map& map_at(i64 t) const {
        return *live_maps[fallen_at(t)];
    }

    void attach_live_map(Game& g) const {
        int f = fallen_at(g.t);
        if (g.live_fallen != f || !g.live) {
            g.live = live_maps[f];
            g.live_fallen = f;
        }
    }

    void fast_step(Game& g, const Action* acts) const {
        attach_live_map(g);
        g.step(acts);
    }

    bool sim_kick_lands_pit(i64 kx, i64 ky, i64 vx_pos, i64 vy_pos, i64 t_hit) const {
        i64 vx = 0, vy = 0;
        if (!scale_to(vx_pos - kx, vy_pos - ky, cf.kick_v, vx, vy)) return false;
        i64 x = vx_pos, y = vy_pos;
        i64 qt = t_hit + 1;
        for (int s = 0; s < cf.kick_stun; ++s) {
            const Map& Lm = map_at(qt);
            move_body(Lm, cf.body_r, x, y, vx, vy);
            vx = rdiv(vx * cf.kick_keep, 1000);
            vy = rdiv(vy * cf.kick_keep, 1000);
            if (s == cf.kick_stun - 1) {
                return cell_of_point(cf, Lm, x, y, qt) == C_PIT;
            }
            ++qt;
        }
        return false;
    }

    Pos predict_enemy_pos_2steps(const Game& g, int k) const {
        Player P = g.p[k];
        if (!P.alive || P.unknown) return {P.x, P.y};
        i64 cur_t = g.t;
        for (int s = 0; s < 2; ++s) {
            const Map& Lm = map_at(cur_t);
            bool dm = (P.st == S_DASH && P.timer > cf.dash_post && P.timer <= cf.dash_t + cf.dash_post);
            if (dm) {
                i64 vx = rdiv(P.ax * cf.dash_v, UNIT), vy = rdiv(P.ay * cf.dash_v, UNIT);
                move_body(Lm, cf.body_r, P.x, P.y, vx, vy);
                if (P.timer == cf.dash_post + 1) {
                    P.vx = rdiv(vx * cf.run_v, imax(1, cf.dash_v));
                    P.vy = rdiv(vy * cf.run_v, imax(1, cf.dash_v));
                } else {
                    P.vx = vx; P.vy = vy;
                }
            } else if (P.st == S_STUN) {
                i64 vx = P.vx, vy = P.vy;
                move_body(Lm, cf.body_r, P.x, P.y, vx, vy);
                P.vx = rdiv(vx * cf.kick_keep, 1000);
                P.vy = rdiv(vy * cf.kick_keep, 1000);
            } else if (P.st == S_FREE || P.st == S_THROW || P.st == S_THROWN) {
                i64 vx = P.vx, vy = P.vy;
                move_body(Lm, cf.body_r, P.x, P.y, vx, vy);
                P.vx = vx; P.vy = vy;
            } else {
                i64 dvx = -P.vx, dvy = -P.vy;
                cap_len(dvx, dvy, cf.acc);
                i64 vx = P.vx + dvx, vy = P.vy + dvy;
                move_body(Lm, cf.body_r, P.x, P.y, vx, vy);
                P.vx = vx; P.vy = vy;
            }
            if (P.st != S_FREE && --P.timer <= 0) {
                P.st = S_FREE; P.timer = 0;
            }
            ++cur_t;
        }
        return {P.x, P.y};
    }

    bool deep_wall_cover(const Map& Lm, i64 mx, i64 my, i64 ex, i64 ey) const {
        if (!wall_between(Lm, mx, my, ex, ey)) return false;
        i64 ux = 0, uy = 0;
        if (!scale_to(mx - ex, my - ey, 1000, ux, uy)) return false;
        i64 px = rdiv(-uy * 550, 1000), py = rdiv(ux * 550, 1000);
        if (!wall_between(Lm, mx, my, ex + px, ey + py)) return false;
        if (!wall_between(Lm, mx, my, ex - px, ey - py)) return false;
        return true;
    }

    bool is_effectively_armed(const Game& g, int k) const {
        const Dart& D = g.d[k];
        if (D.st == D_HAND) return true;
        if (D.st == D_BACK || D.st == D_CALL) {
            if (dist_mm(g.p[k].x, g.p[k].y, D.x, D.y) <= 3100) return true;
        }
        if (D.st == D_GROUND) {
            i64 reach = (g.p[k].cd <= 2) ? 2600 : 1650;
            if (dist_mm(g.p[k].x, g.p[k].y, D.x, D.y) <= reach &&
                !wall_between(map_at(g.t), g.p[k].x, g.p[k].y, D.x, D.y)) return true;
        }
        if (D.st == D_RISE && D.left <= 3) {
            if (dist_mm(g.p[k].x, g.p[k].y, D.x, D.y) <= 1800) return true;
        }
        return false;
    }

    // Offensive armedness: can target block or counter-throw before a mid-range dart arrives?
    bool is_throw_threat_armed(const Game& g, int k) const {
        const Dart& D = g.d[k];
        if (D.st == D_HAND) return true;
        if (D.st == D_BACK || D.st == D_CALL) {
            if (dist_mm(g.p[k].x, g.p[k].y, D.x, D.y) <= 1700) return true;
        }
        if (D.st == D_GROUND) {
            if (dist_mm(g.p[k].x, g.p[k].y, D.x, D.y) <= 1200 &&
                !wall_between(map_at(g.t), g.p[k].x, g.p[k].y, D.x, D.y)) return true;
        }
        return false;
    }

    Action predict_player_move(const Game& g, int k, bool threat_model = false, int steer_mode = 0) const {
        Action a;
        const Player& P = g.p[k];
        if (!P.alive || P.unknown) return a;
        if (P.st == S_RECALL) {
            a.act = A_RECALL;
            return a;
        }

        const Map& Lm = map_at(g.t);
        const Player& Me = g.p[gi.seat];
        bool is_enemy = (k != gi.seat && !is_mate(gi, k));

        if (steer_mode != 0 && is_enemy && (P.st == S_FREE || P.st == S_THROW || P.st == S_THROWN)) {
            i64 ux = 0, uy = 0;
            if (scale_to(Me.x - P.x, Me.y - P.y, 1000, ux, uy)) {
                int sgn = (steer_mode > 0) ? 1 : -1;
                i64 sx = -uy * sgn, sy = ux * sgn;
                if (iabs(steer_mode) >= 2 && P.st == S_FREE && P.cd == 0 &&
                    (g.d[k].st == D_BACK || g.d[k].st == D_CALL)) {
                    // Simulate enemy perpendicular DASH to curve returning dart!
                    i64 tx = P.x + rdiv(sx * cf.dash_v * 3, 1000);
                    i64 ty = P.y + rdiv(sy * cf.dash_v * 3, 1000);
                    if (standable(gi, tx, ty, g.t + 5)) {
                        a.act = A_DASH;
                        a.ax = sx; a.ay = sy;
                        return a;
                    }
                }
                i64 nx1 = P.x + rdiv(sx * cf.run_v, 1000);
                i64 ny1 = P.y + rdiv(sy * cf.run_v, 1000);
                if (standable(gi, nx1, ny1, g.t + 1)) {
                    a.mx = sx; a.my = sy;
                    return a;
                }
            }
        }

        // FULL-SPECTRUM MELEE & KICK THREAT MODEL!
        if (threat_model && is_enemy && Me.alive && cf.dash_slash && g.dash_moving(P)) {
            i64 my_nx = Me.x + Me.vx * 2, my_ny = Me.y + Me.vy * 2;
            i64 ex2 = P.x + rdiv(P.vx * 2, 3) + rdiv(P.vx, 3);
            i64 ey2 = P.y + rdiv(P.vy * 2, 3) + rdiv(P.vy, 3);
            if (g.d[k].st == D_HAND) {
                if (dist_mm(ex2, ey2, my_nx, my_ny) <= cf.slash_reach + 150 &&
                    !wall_between(Lm, ex2, ey2, my_nx, my_ny)) {
                    a.act = A_MELEE;
                    scale_to(my_nx - ex2, my_ny - ey2, 1000, a.ax, a.ay);
                    return a;
                }
            } else {
                // Enemy empty-handed dash-kick (into pit OR into stun!)
                bool me_kprot = (Me.st == S_STUN) || (Me.st == S_FREE && Me.timer > 0);
                if (!me_kprot && dist_mm(ex2, ey2, my_nx, my_ny) <= cf.kick_reach + 120 &&
                    !wall_between(Lm, ex2, ey2, my_nx, my_ny)) {
                    a.act = A_MELEE;
                    scale_to(my_nx - ex2, my_ny - ey2, 1000, a.ax, a.ay);
                    return a;
                }
            }
        }
        if (threat_model && is_enemy && Me.alive && P.st == S_FREE) {
            i64 d = dist_mm(P.x, P.y, Me.x, Me.y);
            if (g.d[k].st == D_HAND && d <= cf.slash_reach + 140 && !wall_between(Lm, P.x, P.y, Me.x, Me.y)) {
                a.act = A_MELEE;
                scale_to(Me.x - P.x, Me.y - P.y, 1000, a.ax, a.ay);
                return a;
            }
            bool me_kprot = (Me.st == S_STUN) || (Me.st == S_FREE && Me.timer > 0);
            if (g.d[k].st != D_HAND && !me_kprot && d <= cf.kick_reach + 120 &&
                !wall_between(Lm, P.x, P.y, Me.x, Me.y)) {
                a.act = A_MELEE;
                scale_to(Me.x - P.x, Me.y - P.y, 1000, a.ax, a.ay);
                return a;
            }
        }

        if (P.st != S_FREE && P.st != S_THROW && P.st != S_THROWN) return a;

        const Dart& D = g.d[k];
        if (D.st == D_GROUND) {
            i64 dd = dist_mm(P.x, P.y, D.x, D.y);
            if (dd > cf.pick_r && dd < 4500 && !wall_between(Lm, P.x, P.y, D.x, D.y)) {
                i64 tx, ty;
                scale_to(D.x - P.x, D.y - P.y, cf.run_v, tx, ty);
                if (standable(gi, P.x + tx, P.y + ty, g.t + 1)) {
                    scale_to(D.x - P.x, D.y - P.y, 1000, a.mx, a.my);
                    return a;
                }
            }
        }

        i64 vx = P.vx, vy = P.vy;
        i64 spd = ilen(vx, vy);
        if (spd >= 20) {
            i64 dx, dy;
            scale_to(vx, vy, 1000, dx, dy);
            if (!threat_model && belief[k].turned_recently) {
                a.mx = dx * 7 / 10;
                a.my = dy * 7 / 10;
            } else {
                a.mx = dx;
                a.my = dy;
            }
            i64 nx1 = P.x + rdiv(dx * cf.run_v, 1000);
            i64 ny1 = P.y + rdiv(dy * cf.run_v, 1000);
            i64 nx2 = P.x + rdiv(dx * cf.run_v * 2, 1000);
            i64 ny2 = P.y + rdiv(dy * cf.run_v * 2, 1000);
            if (!standable(gi, nx1, ny1, g.t + 1) || !standable(gi, nx2, ny2, g.t + 2)) {
                i64 best_mx = 0, best_my = 0;
                i64 best_d = -1;
                i64 cx[3] = {-dy, dy, core_cx - P.x};
                i64 cy[3] = {dx, -dx, core_cy - P.y};
                for (int i = 0; i < 3; ++i) {
                    i64 ux, uy;
                    if (!scale_to(cx[i], cy[i], 1000, ux, uy)) continue;
                    i64 px1 = P.x + rdiv(ux * cf.run_v, 1000);
                    i64 py1 = P.y + rdiv(uy * cf.run_v, 1000);
                    if (standable(gi, px1, py1, g.t + 1)) {
                        i64 sc = ux * dx + uy * dy;
                        if (best_d < 0 || sc > best_d) {
                            best_d = sc;
                            best_mx = ux; best_my = uy;
                        }
                    }
                }
                a.mx = best_mx; a.my = best_my;
            }
        } else {
            int gx = cell_index(P.x), gy = cell_index(P.y);
            if (Lm.inside(gx, gy)) {
                i64 fs = cell_fall[gy * nx + gx];
                if (fs >= 0 && fs - g.t <= 22) {
                    scale_to(core_cx - P.x, core_cy - P.y, 1000, a.mx, a.my);
                }
            }
        }
        return a;
    }

    void update_beliefs(const Obs& o) {
        const i64 t_obs = imax(0, o.t - cf.delay);
        const Map& Lm_obs = map_at(t_obs);
        const Player& my_at_obs = (t_obs < MAX_STEPS_HIST && has_hist[t_obs]) ? my_p_hist[t_obs] : o.me();
        const Player& me_now = o.me();

        for (int k = 0; k < o.n; ++k) {
            if (k == o.seat) continue;
            EnemyBelief& B = belief[k];
            const Player& P = o.p[k];
            if (!P.alive) {
                B.vis_now = false;
                continue;
            }
            if (P.vis) {
                if (B.ever_seen && B.last_vis_t == t_obs - 1) {
                    B.act_vx = P.x - B.x;
                    B.act_vy = P.y - B.y;
                    i64 dot = P.vx * B.vx + P.vy * B.vy;
                    i64 l1 = ilen(P.vx, P.vy), l2 = ilen(B.vx, B.vy);
                    if (l1 >= 50 && l2 >= 50) {
                        if (dot * 1000 < 500 * l1 * l2) {
                            B.turned_recently = true;
                            B.straight_streak = 0;
                        } else if (dot * 1000 > 900 * l1 * l2) {
                            B.turned_recently = false;
                            ++B.straight_streak;
                        } else {
                            B.turned_recently = false;
                            B.straight_streak = 0;
                        }
                    } else {
                        B.turned_recently = false;
                        B.straight_streak = 0;
                    }
                } else {
                    B.act_vx = P.vx;
                    B.act_vy = P.vy;
                    B.turned_recently = false;
                    B.straight_streak = 0;
                }
                B.prev_vx = B.vx; B.prev_vy = B.vy;
                B.prev_x = B.x; B.prev_y = B.y;
                B.x = P.x; B.y = P.y;
                B.last_vis_x = P.x; B.last_vis_y = P.y;
                B.threat_x = P.x; B.threat_y = P.y;
                B.vx = P.vx; B.vy = P.vy;
                B.last_st = P.st;
                B.vis_now = true;
                B.ever_seen = true;
                B.last_vis_t = t_obs;
            } else {
                B.vis_now = false;
                B.turned_recently = false;
                B.straight_streak = 0;
                i64 age = imax(1, o.t - B.last_vis_t);
                i64 max_reach = age * cf.run_v + 1200;
                i64 max_reach2 = max_reach * max_reach;
                i64 see_r2 = cf.see_r * cf.see_r;

                i64 best_threat_d2 = -1;
                i64 tx = B.last_vis_x, ty = B.last_vis_y;
                i64 sumx = 0, sumy = 0, cnt = 0;

                for (int id : grass_cells) {
                    if (Lm_obs.c[id] != C_GRASS) continue;
                    int gx = id % nx, gy = id / nx;
                    i64 ccx = cell_center(gx), ccy = cell_center(gy);
                    if (dist2(ccx, ccy, my_at_obs.x, my_at_obs.y) <= see_r2) continue;
                    if (dist2(ccx, ccy, B.last_vis_x, B.last_vis_y) > max_reach2) continue;
                    sumx += ccx; sumy += ccy; ++cnt;
                    i64 dm2 = dist2(ccx, ccy, me_now.x, me_now.y);
                    if (best_threat_d2 < 0 || dm2 < best_threat_d2) {
                        best_threat_d2 = dm2;
                        tx = ccx; ty = ccy;
                    }
                }
                if (cnt > 0) {
                    B.threat_x = tx;
                    B.threat_y = ty;
                    B.x = sumx / cnt;
                    B.y = sumy / cnt;
                } else {
                    B.threat_x = B.x;
                    B.threat_y = B.y;
                }
                B.vx = 0; B.vy = 0;
            }
        }
    }

    Game reconstruct_now(const Obs& o, bool& unexpected_my_drop) {
        const i64 t_obs = imax(0, o.t - cf.delay);
        Game g(gi, o);
        g.t = t_obs;
        g.record = false;
        g.hist.reset();

        if (t_obs < MAX_STEPS_HIST && has_hist[t_obs]) {
            g.p[o.seat] = my_p_hist[t_obs];
            g.p[o.seat].team = gi.team[o.seat];
            g.p[o.seat].unknown = 0;
            g.d[o.seat] = my_d_hist[t_obs];
        }

        for (i64 s = t_obs; s < o.t; ++s) {
            Action acts[MAXP];
            for (int k = 0; k < o.n; ++k) {
                if (k == o.seat) {
                    if (s < MAX_STEPS_HIST && has_hist[s]) acts[k] = my_a_hist[s];
                } else {
                    acts[k] = predict_player_move(g, k, false);
                }
            }
            g.over = false;
            fast_step(g, acts);
        }

        unexpected_my_drop = false;
        if (has_pred_my_dart && dart_flying(pred_my_dart_next.st) && o.my_dart().st == D_GROUND) {
            unexpected_my_drop = true;
            const Dart& md = o.my_dart();
            int best_e = -1;
            i64 best_d2 = 1600LL * 1600LL;
            for (int k = 0; k < o.n; ++k) {
                if (k == o.seat || !dart_flying(g.d[k].st)) continue;
                i64 d2 = dist2(g.d[k].x, g.d[k].y, md.x, md.y);
                if (d2 < best_d2) {
                    best_d2 = d2;
                    best_e = k;
                }
            }
            if (best_e >= 0) {
                g.d[best_e].st = D_GROUND;
                g.d[best_e].x = md.x;
                g.d[best_e].y = md.y;
                g.d[best_e].vx = g.d[best_e].vy = 0;
                g.d[best_e].age = 0;
                g.d[best_e].left = 0;
            }
        }

        g.t = o.t;
        g.p[o.seat] = o.me();
        g.p[o.seat].team = gi.team[o.seat];
        g.p[o.seat].px = o.me().x;
        g.p[o.seat].py = o.me().y;
        g.p[o.seat].unknown = 0;
        g.d[o.seat] = o.my_dart();

        if (cf.mode == M_TEAM) {
            for (int k = 0; k < o.n; ++k) {
                if (k == o.seat || !is_mate(gi, k) || !o.p[k].alive) continue;
                i64 mx, my;
                if (decode_pos_msg(gi.M(), o.p[k].msg, mx, my)) {
                    if (standable(gi, mx, my, o.t)) {
                        g.p[k].x = mx;
                        g.p[k].y = my;
                        g.p[k].px = mx;
                        g.p[k].py = my;
                    }
                }
            }
        }

        g.over = false;
        attach_live_map(g);
        return g;
    }

    bool find_wall_cover_waypoint(const Game& base_now, int primary_e, i64& out_wx, i64& out_wy) {
        const Player& me = base_now.p[gi.seat];
        const Map& Lm = map_at(base_now.t);
        int w = fallen_at(base_now.t);
        int sx = cell_index(me.x), sy = cell_index(me.y);
        if (!Lm.inside(sx, sy)) return false;

        scratch_grid.compute_from_cell(Lm, sx, sy);

        int best_cell = -1;
        double best_val = -1e18;
        int r = 11;
        for (int yy = imax(0, sy - r); yy <= imin(ny - 1, sy + r); ++yy) {
            for (int xx = imax(0, sx - r); xx <= imin(nx - 1, sx + r); ++xx) {
                int id = yy * nx + xx;
                int d = scratch_grid.dist[id];
                if (d <= 0 || d > 130) continue;
                i64 fs = cell_fall[id];
                if (fs >= 0 && fs - base_now.t < 42) continue;
                if (dist_to_core[w][id] < 0) continue;
                i64 cx = cell_center(xx), cy = cell_center(yy);
                if (circle_hits_wall(Lm, cf.body_r, cx, cy)) continue;

                bool safe_cover = true;
                for (int k = 0; k < gi.n; ++k) {
                    if (k == gi.seat || is_mate(gi, k) || !base_now.p[k].alive || base_now.p[k].unknown) continue;
                    i64 ed = dist_mm(cx, cy, base_now.p[k].x, base_now.p[k].y);
                    if (ed < 3900) { safe_cover = false; break; }
                    if (is_effectively_armed(base_now, k) && ed < 6500 &&
                        !deep_wall_cover(Lm, cx, cy, base_now.p[k].x, base_now.p[k].y)) {
                        safe_cover = false; break;
                    }
                }
                if (!safe_cover) continue;

                double val = -double(d) * 10.0 + double(pit_dist[w][id]) * 15.0;
                if (primary_e >= 0 && !base_now.p[primary_e].unknown) {
                    i64 ed = dist_mm(cx, cy, base_now.p[primary_e].x, base_now.p[primary_e].y);
                    if (ed < 7800) val += 40.0;
                }
                if (val > best_val) {
                    best_val = val;
                    best_cell = id;
                }
            }
        }
        if (best_cell < 0) return false;
        int bx = best_cell % nx, by = best_cell / nx;
        scratch_grid.compute_from_cell(Lm, bx, by);
        return scratch_grid.next_waypoint(Lm, me.x, me.y, cell_center(bx), cell_center(by), out_wx, out_wy, int((base_now.t + gi.seat) & 7));
    }

    std::vector<EnemyHyp> build_enemy_hypotheses(const Game& base_now, int e, int horizon = 13) const {
        std::vector<EnemyHyp> hyps;
        const Player& E = base_now.p[e];
        if (!E.alive || E.unknown) return hyps;

        const Player& Me = base_now.p[gi.seat];
        i64 u_to_me_x = 0, u_to_me_y = 0;
        scale_to(Me.x - E.x, Me.y - E.y, 1000, u_to_me_x, u_to_me_y);
        i64 perp_x = -u_to_me_y, perp_y = u_to_me_x;

        bool heavily_locked = (E.st == S_STUN && E.timer >= 3) ||
                              (E.st == S_SLASHED && E.timer >= 3) ||
                              (E.st == S_KICKED && E.timer >= 3) ||
                              (E.st == S_DASH && E.timer >= 3) ||
                              (E.st == S_RECALL && E.timer >= 3);

        struct ModeSpec { int kind; double w; };
        std::vector<ModeSpec> specs;
        if (heavily_locked) {
            specs.push_back({0, 0.72});
            specs.push_back({1, 0.28});
        } else if (belief[e].straight_streak >= 3) {
            // Enemy has been running straight consistently -> trust velocity continuation more!
            specs.push_back({0, 0.44});
            specs.push_back({1, 0.14});
            specs.push_back({2, 0.13});
            specs.push_back({3, 0.13});
            specs.push_back({4, 0.09});
            specs.push_back({5, 0.07});
        } else if (belief[e].turned_recently) {
            // Enemy actively juking/turning -> widen coverage across stop & strafes!
            specs.push_back({0, 0.22});
            specs.push_back({1, 0.22});
            specs.push_back({2, 0.20});
            specs.push_back({3, 0.20});
            specs.push_back({4, 0.09});
            specs.push_back({5, 0.07});
        } else {
            specs.push_back({0, 0.32});
            specs.push_back({1, 0.17});
            specs.push_back({2, 0.17});
            specs.push_back({3, 0.17});
            specs.push_back({4, 0.10});
            specs.push_back({5, 0.07});
        }

        const Dart& ED = base_now.d[e];

        for (const auto& sp : specs) {
            EnemyHyp H;
            H.weight = sp.w;
            Player P = E;
            i64 cur_t = base_now.t;
            bool alive = true;
            for (int k = 0; k < horizon; ++k) {
                H.pos[k] = {P.x, P.y};
                H.alive_at[k] = alive;
                H.lock_rem[k] = (P.st == S_FREE) ? 0 : int(P.timer);

                if (!alive) continue;
                const Map& Lm = map_at(cur_t);
                i64 mx = 0, my = 0;
                if (P.st == S_FREE || P.st == S_THROW || P.st == S_THROWN) {
                    if (sp.kind == 0) {
                        if (ilen(P.vx, P.vy) >= 20) scale_to(P.vx, P.vy, 1000, mx, my);
                    } else if (sp.kind == 1) {
                        mx = my = 0;
                    } else if (sp.kind == 2) {
                        mx = perp_x; my = perp_y;
                    } else if (sp.kind == 3) {
                        mx = -perp_x; my = -perp_y;
                    } else if (sp.kind == 4) {
                        if (ED.st == D_GROUND) scale_to(ED.x - P.x, ED.y - P.y, 1000, mx, my);
                        else scale_to(core_cx - P.x, core_cy - P.y, 1000, mx, my);
                    } else if (sp.kind == 5) {
                        mx = -u_to_me_x; my = -u_to_me_y;
                    }
                    if (mx || my) {
                        i64 nx1 = P.x + rdiv(mx * cf.run_v, 1000);
                        i64 ny1 = P.y + rdiv(my * cf.run_v, 1000);
                        if (!standable(gi, nx1, ny1, cur_t + 1)) mx = my = 0;
                    }
                }

                bool dash_mov = (P.st == S_DASH && P.timer > cf.dash_post && P.timer <= cf.dash_t + cf.dash_post);
                bool dashing = false;
                if (dash_mov) {
                    i64 vx = rdiv(P.ax * cf.dash_v, UNIT), vy = rdiv(P.ay * cf.dash_v, UNIT);
                    move_body(Lm, cf.body_r, P.x, P.y, vx, vy);
                    dashing = P.timer > cf.dash_post + 1;
                    if (P.timer == cf.dash_post + 1) {
                        P.vx = rdiv(vx * cf.run_v, imax(1, cf.dash_v));
                        P.vy = rdiv(vy * cf.run_v, imax(1, cf.dash_v));
                    } else {
                        P.vx = vx; P.vy = vy;
                    }
                } else if (P.st == S_STUN) {
                    i64 vx = P.vx, vy = P.vy;
                    move_body(Lm, cf.body_r, P.x, P.y, vx, vy);
                    P.vx = rdiv(vx * cf.kick_keep, 1000);
                    P.vy = rdiv(vy * cf.kick_keep, 1000);
                } else {
                    i64 pct = 0;
                    if (P.st == S_FREE) pct = 100;
                    else if (P.st == S_THROW || P.st == S_THROWN) pct = cf.throw_move;
                    i64 tvx = 0, tvy = 0;
                    if (pct > 0 && (mx || my)) {
                        i64 L = ilen(mx, my);
                        i64 sp_v = rdiv(cf.run_v * pct * imin(L, 1000), 100 * 1000);
                        scale_to(mx, my, sp_v, tvx, tvy);
                    }
                    i64 dvx = tvx - P.vx, dvy = tvy - P.vy;
                    cap_len(dvx, dvy, cf.acc);
                    i64 vx = P.vx + dvx, vy = P.vy + dvy;
                    move_body(Lm, cf.body_r, P.x, P.y, vx, vy);
                    P.vx = vx; P.vy = vy;
                }

                if (P.st != S_FREE) {
                    if (--P.timer <= 0) {
                        if (P.st == S_THROW) { P.st = S_THROWN; P.timer = cf.throw_post; }
                        else if (P.st == S_SLASH) { P.st = S_SLASHED; P.timer = cf.slash_post; }
                        else if (P.st == S_KICK) { P.st = S_KICKED; P.timer = cf.kick_post; }
                        else { P.st = S_FREE; P.timer = 0; P.ax = P.ay = 0; }
                    }
                }
                if (!dashing && P.st != S_STUN && cell_of_point(cf, Lm, P.x, P.y, cur_t) == C_PIT) {
                    alive = false;
                }
                ++cur_t;
            }
            H.pos[horizon] = {P.x, P.y};
            H.alive_at[horizon] = alive;
            H.lock_rem[horizon] = (P.st == S_FREE) ? 0 : int(P.timer);
            hyps.push_back(H);
        }
        return hyps;
    }

    struct ThrowEval {
        double hit_prob = 0.0;
        double multi_hit = 0.0;
        bool wall_drop = false;
        bool hits_mate = false;
        int min_hit_step = 99;
        int min_free_steps = 99;
        i64 drop_dist = 0;
        int best_target = -1;
    };

    ThrowEval evaluate_throw_dir(const Game& base_now, i64 ax, i64 ay, i64 mx, i64 my,
                                 const std::vector<std::pair<int, std::vector<EnemyHyp>>>& all_hyps) const {
        ThrowEval res;
        i64 ux = 0, uy = 0;
        if (!scale_to(ax, ay, UNIT, ux, uy)) return res;

        Player me = base_now.p[gi.seat];
        i64 cur_t = base_now.t;
        for (int s = 0; s < cf.throw_pre; ++s) {
            const Map& Lm = map_at(cur_t);
            i64 tvx = 0, tvy = 0;
            if (mx || my) {
                i64 L = ilen(mx, my);
                i64 sp = rdiv(cf.run_v * cf.throw_move * imin(L, 1000), 100 * 1000);
                scale_to(mx, my, sp, tvx, tvy);
            }
            i64 dvx = tvx - me.vx, dvy = tvy - me.vy;
            cap_len(dvx, dvy, cf.acc);
            i64 vx = me.vx + dvx, vy = me.vy + dvy;
            move_body(Lm, cf.body_r, me.x, me.y, vx, vy);
            me.vx = vx; me.vy = vy;
            ++cur_t;
        }
        if (circle_hits_wall(map_at(cur_t - 1), cf.body_r, me.x, me.y)) {
            res.wall_drop = true;
            return res;
        }

        i64 dx = me.x, dy = me.y;
        i64 left = cf.range;
        i64 age = 0;
        const i64 R = cf.body_r + cf.dart_r;

        std::vector<std::vector<int>> hyp_hit_step(all_hyps.size());
        for (size_t i = 0; i < all_hyps.size(); ++i) hyp_hit_step[i].assign(all_hyps[i].second.size(), 99);

        for (int k = int(cf.throw_pre); k < 14; ++k) {
            const Map& Lm = map_at(base_now.t + k);
            i64 x0 = dx, y0 = dy;
            i64 x1 = x0, y1 = y0;
            bool wall = false;
            if (left > 0) {
                i64 spd = imax(cf.dart_vmin, cf.dart_v - age * cf.dart_dec);
                i64 m1 = imin(spd, left);
                x1 = x0 + rdiv(ux * m1, UNIT);
                y1 = y0 + rdiv(uy * m1, UNIT);
                left -= m1;
                ++age;
                i64 hx, hy;
                wall = seg_wall(Lm, x0, y0, x1, y1, hx, hy);
                if (wall) { x1 = hx; y1 = hy; }
            } else {
                if (k >= int(cf.throw_pre) + 12) break;
            }

            if (cf.mode == M_TEAM) {
                for (int q = 0; q < gi.n; ++q) {
                    if (q == gi.seat || !is_mate(gi, q) || !base_now.p[q].alive) continue;
                    i64 mx0 = base_now.p[q].x + base_now.p[q].vx * k;
                    i64 my0 = base_now.p[q].y + base_now.p[q].vy * k;
                    i64 mx1 = mx0 + base_now.p[q].vx;
                    i64 my1 = my0 + base_now.p[q].vy;
                    if (seg_near_origin(x0 - mx0, y0 - my0, x1 - mx1, y1 - my1, R + 380) ||
                        seg_near_origin(x0 - base_now.p[q].x, y0 - base_now.p[q].y,
                                        x1 - base_now.p[q].x, y1 - base_now.p[q].y, R + 320)) {
                        res.hits_mate = true;
                        return res;
                    }
                }
            }

            for (size_t ei = 0; ei < all_hyps.size(); ++ei) {
                const auto& hyps = all_hyps[ei].second;
                for (size_t hi = 0; hi < hyps.size(); ++hi) {
                    if (hyp_hit_step[ei][hi] < 99 || !hyps[hi].alive_at[k]) continue;
                    const Pos& p0 = hyps[hi].pos[k];
                    const Pos& p1 = hyps[hi].pos[k + 1];
                    if (seg_near_origin(x0 - p0.x, y0 - p0.y, x1 - p1.x, y1 - p1.y, R)) {
                        hyp_hit_step[ei][hi] = k;
                        if (k < res.min_hit_step) res.min_hit_step = k;
                    }
                }
            }

            dx = x1; dy = y1;
            if (wall) {
                res.wall_drop = true;
                res.drop_dist = dist_mm(me.x, me.y, dx, dy);
                break;
            }
            if (left <= 0 && age >= 12) break;
        }

        const int react_step = int(cf.delay) + 1;
        for (size_t ei = 0; ei < all_hyps.size(); ++ei) {
            int e = all_hyps[ei].first;
            const auto& hyps = all_hyps[ei].second;
            bool multi_ffa = (cf.mode == M_FFA && all_hyps.size() >= 2);
            bool e_armed = multi_ffa ? is_effectively_armed(base_now, e) : is_throw_threat_armed(base_now, e);
            bool e_dash_ready = (base_now.p[e].cd == 0);
            double ep = 0.0;

            for (size_t hi = 0; hi < hyps.size(); ++hi) {
                int hk = hyp_hit_step[ei][hi];
                if (hk >= 99) continue;

                int free_steps = 0;
                for (int s = react_step; s <= hk; ++s) {
                    if (hyps[hi].lock_rem[s] == 0) ++free_steps;
                }
                if (free_steps < res.min_free_steps) res.min_free_steps = free_steps;

                const Map& Lmh = map_at(base_now.t + hk);
                const Pos& hp = hyps[hi].pos[hk];
                i64 px = -uy, py = ux;
                bool left_ok = standable(gi, hp.x + rdiv(px * 650, 1000), hp.y + rdiv(py * 650, 1000), base_now.t + hk) &&
                               !circle_hits_wall(Lmh, cf.body_r, hp.x + rdiv(px * 650, 1000), hp.y + rdiv(py * 650, 1000));
                bool right_ok = standable(gi, hp.x - rdiv(px * 650, 1000), hp.y - rdiv(py * 650, 1000), base_now.t + hk) &&
                                !circle_hits_wall(Lmh, cf.body_r, hp.x - rdiv(px * 650, 1000), hp.y - rdiv(py * 650, 1000));
                int escape_sides = (left_ok ? 1 : 0) + (right_ok ? 1 : 0);

                double surv_fac = 1.0;
                if (free_steps <= 0) surv_fac = 1.00;
                else if (free_steps == 1) surv_fac = 0.90;
                else if (free_steps == 2) surv_fac = e_armed ? 0.62 : 0.80;
                else if (free_steps == 3) surv_fac = e_armed ? 0.28 : 0.48;
                else if (free_steps == 4) surv_fac = e_armed ? 0.12 : 0.26;
                else surv_fac = e_armed ? 0.04 : 0.12;

                if (escape_sides == 0) surv_fac = std::min(1.0, surv_fac * 1.6);
                else if (escape_sides == 1) surv_fac = std::min(1.0, surv_fac * 1.25);

                if (cf.block && base_now.d[e].st == D_HAND && hk >= react_step + 1 && hyps[hi].lock_rem[hk - 1] == 0) {
                    surv_fac *= 0.78;
                }
                if (e_dash_ready && free_steps >= 4) {
                    surv_fac *= 0.80;
                }

                ep += hyps[hi].weight * surv_fac;
            }
            if (cf.mode == M_FFA && (base_now.p[e].st != S_FREE || !e_armed)) {
                ep = std::min(1.0, ep * 1.15);
            }
            if (ep > res.hit_prob) {
                res.hit_prob = ep;
                res.best_target = e;
            }
            res.multi_hit += ep;
        }
        return res;
    }

    bool compute_intercept_dir(const Game& base_now, const EnemyHyp& H, i64& out_ax, i64& out_ay) const {
        const Player& me = base_now.p[gi.seat];
        i64 dist_table[15] = {0};
        i64 cum = 0;
        for (int k = int(cf.throw_pre); k < 15; ++k) {
            int age = k - int(cf.throw_pre);
            i64 spd = imax(cf.dart_vmin, cf.dart_v - age * cf.dart_dec);
            cum = imin(cf.range, cum + spd);
            dist_table[k] = cum;
        }
        for (int k = int(cf.throw_pre); k < 14; ++k) {
            if (!H.alive_at[k]) break;
            i64 tx = (H.pos[k].x + H.pos[k + 1].x) / 2;
            i64 ty = (H.pos[k].y + H.pos[k + 1].y) / 2;
            i64 d = dist_mm(me.x, me.y, tx, ty);
            if (d <= dist_table[k] + cf.body_r) {
                if (d < 10) return false;
                scale_to(tx - me.x, ty - me.y, 1000, out_ax, out_ay);
                return true;
            }
        }
        return false;
    }

    double phantom_risk(const Game& base_now, const Obs& o, i64 x, i64 y, int step_offset, bool i_am_disarmed) const {
        double risk = 0.0;
        const i64 cur_t = base_now.t + step_offset;
        const Map& Lm = map_at(cur_t);

        for (int k = 0; k < gi.n; ++k) {
            if (k == gi.seat || is_mate(gi, k) || !base_now.p[k].alive) continue;
            if (base_now.p[k].unknown) {
                const EnemyBelief& B = belief[k];
                i64 d = dist_mm(x, y, B.threat_x, B.threat_y);
                if (d < 5000 && o.d[k].st == D_HAND) {
                    risk += double(5000 - d) * (i_am_disarmed ? 1.6 : 0.70);
                }
                continue;
            }
            const Player& E = base_now.p[k];
            const Dart& ED = base_now.d[k];
            const bool e_armed = is_effectively_armed(base_now, k);
            i64 d = dist_mm(x, y, E.x, E.y);
            bool los = !wall_between(Lm, E.x, E.y, x, y);

            // 1. Phantom throw from delay window
            if (o.p[k].vis && o.p[k].st == S_FREE && o.d[k].st == D_HAND && e_armed && d < 5600 && los) {
                for (int ago = 1; ago <= int(cf.delay); ++ago) {
                    i64 see_t = imax(0, o.t - cf.delay - ago);
                    if (see_t >= MAX_STEPS_HIST || !has_hist[see_t]) continue;
                    const Player& old_me = my_p_hist[see_t];
                    i64 aim_x[2] = {old_me.x, old_me.x + old_me.vx * (o.t - see_t)};
                    i64 aim_y[2] = {old_me.y, old_me.y + old_me.vy * (o.t - see_t)};
                    for (int m = 0; m < 2; ++m) {
                        i64 rx = aim_x[m] - o.p[k].x;
                        i64 ry = aim_y[m] - o.p[k].y;
                        i64 rl = ilen(rx, ry);
                        if (rl < 100) continue;
                        i64 px = x - o.p[k].x, py = y - o.p[k].y;
                        i64 proj = (px * rx + py * ry) / rl;
                        if (proj > 0 && proj < 5400) {
                            i64 perp = iabs(px * ry - py * rx) / rl;
                            i64 danger_r = cf.body_r + cf.dart_r + 220;
                            if (perp < danger_r) {
                                double closeness = double(danger_r - perp) / double(danger_r);
                                double dist_fac = (d < 4400) ? 1.0 : double(5600 - d) / 1200.0;
                                risk += closeness * dist_fac * (m == 1 ? 2100.0 : 1300.0);
                            }
                        }
                    }
                }
            }

            // 2. Empty-handed close-range LOS danger against an armed/soon-armed enemy
            if (i_am_disarmed && e_armed && los && E.st != S_STUN && E.st != S_SLASHED) {
                if (d < 3900) risk += double(3900 - d) * 3.8;
            }

            // 3. Phantom dash-slash threat & active S_DASH slash-cancel corridor
            if (e_armed && E.cd <= 2 && d < 4300 && los && E.st != S_STUN) {
                if (d < 3400) risk += double(3400 - d) * (i_am_disarmed ? 2.8 : 1.05);
            }
            if (e_armed && o.p[k].vis && o.p[k].st == S_DASH && los) {
                double d_corr = seg_origin_dist(o.p[k].x - x, o.p[k].y - y, E.x - x, E.y - y);
                if (d_corr < double(cf.slash_reach + 350)) {
                    risk += (double(cf.slash_reach + 350) - d_corr) * 6.0;
                }
            }

            // 4. Exact 12-step pit-kick (with 3-angle collapse cone!) AND dash-kick -> return-catch execution danger!
            if (los && E.st != S_STUN && E.st != S_KICKED) {
                bool e_can_kick = (ED.st != D_HAND);
                bool e_dart_returning = (ED.st == D_BACK || ED.st == D_CALL || (ED.st == D_RISE && ED.left <= 4));
                bool e_dart_close = (ED.st == D_GROUND && dist_mm(E.x, E.y, ED.x, ED.y) <= 2800);
                i64 kick_threat_r = (e_can_kick && E.cd <= 2) ? 4100 : (e_can_kick ? 2700 : 1900);
                if (d < kick_threat_r && d > 10) {
                    bool lands_pit = sim_kick_lands_pit(E.x, E.y, x, y, cur_t + 1);
                    if (!lands_pit && e_can_kick && d < 2600 && cur_t + 20 >= cf.cstart()) {
                        // During endgame collapse, enemy stepping slightly shifts kick angle ±22° into shrinking border pit!
                        i64 rx1, ry1, rx2, ry2;
                        rotate_vec(x - E.x, y - E.y, 0.38, rx1, ry1);
                        rotate_vec(x - E.x, y - E.y, -0.38, rx2, ry2);
                        if (sim_kick_lands_pit(x - rx1, y - ry1, x, y, cur_t + 1) ||
                            sim_kick_lands_pit(x - rx2, y - ry2, x, y, cur_t + 1)) {
                            lands_pit = true;
                        }
                    }
                    if (lands_pit) {
                        double mult = e_can_kick ? 1.0 : 0.25;
                        if (d <= cf.kick_reach + 450) risk += 28000.0 * mult;
                        else risk += double(kick_threat_r - d) * 7.2 * mult;
                    } else if (e_can_kick) {
                        if (e_dart_returning || e_dart_close) {
                            if (E.cd <= 2 && d < 3650) {
                                risk += double(3650 - d) * 3.8;
                            } else if (d < 2450) {
                                risk += double(2450 - d) * 4.6;
                            }
                        } else {
                            if (E.cd <= 2 && d < 2800) risk += double(2800 - d) * 1.4;
                            else if (d < 1950) risk += double(1950 - d) * 2.5;
                        }
                    }
                }
            }

            // 5. Close melee slash danger
            if (d < 1900 && los && e_armed && E.st != S_STUN && E.st != S_SLASHED) {
                risk += double(1900 - d) * 4.8;
            }

            // 6. Enemy returning / recall dart curve sweep cone
            if ((ED.st == D_BACK || ED.st == D_CALL || (ED.st == D_RISE && ED.left <= 3)) && E.st != S_STUN) {
                double d_line = seg_origin_dist(ED.x - x, ED.y - y, E.x - x, E.y - y);
                double cone_w = (E.cd <= 2) ? 2100.0 : 1450.0;
                if (d_line < cone_w) {
                    risk += (cone_w - d_line) * (ED.st == D_CALL ? 2.4 : 1.5);
                }
            }
        }

        // 7. FFA Crossfire Avoidance
        if (cf.mode == M_FFA) {
            for (int a = 0; a < gi.n; ++a) {
                if (a == gi.seat || !base_now.p[a].alive || base_now.p[a].unknown) continue;
                for (int b = a + 1; b < gi.n; ++b) {
                    if (b == gi.seat || !base_now.p[b].alive || base_now.p[b].unknown) continue;
                    i64 dab = dist_mm(base_now.p[a].x, base_now.p[a].y, base_now.p[b].x, base_now.p[b].y);
                    if (dab > 6800 || dab < 1200) continue;
                    double dl = seg_origin_dist(base_now.p[a].x - x, base_now.p[a].y - y,
                                                base_now.p[b].x - x, base_now.p[b].y - y);
                    if (dl < 1100.0) risk += (1100.0 - dl) * 1.4;
                }
            }
        }
        return risk;
    }

    struct EvalContext {
        int horizon;
        int target_e;
        const std::vector<int>* my_dart_dist;
        bool my_dart_walkable;
        int my_dart_walk_cost;
        bool my_dart_guarded;
        bool any_armed_los_close;
        bool any_enemy_too_close_recall;
        bool any_enemy_return_dart_near;
        bool any_enemy_return_dash_near;
        bool need_wall_cover;
        bool have_cover_wp;
        i64 cover_wx, cover_wy;
        bool have_tgt_wp;
        i64 tgt_wx, tgt_wy;
        bool dart_uncertain[MAXP];
    };

    bool survives_return_steer(const Game& base_now, const Action& first_act, int horizon, int steer_mode,
                               int turn_step = 99, i64 turn_mx = 0, i64 turn_my = 0) const {
        Game g = base_now;
        for (int s = 0; s < horizon; ++s) {
            if (g.over) break;
            Action acts[MAXP];
            for (int k = 0; k < gi.n; ++k) {
                if (k == gi.seat) {
                    if (s == 0) acts[k] = first_act;
                    else if (first_act.act == A_RECALL && g.p[k].st == S_RECALL) acts[k].act = A_RECALL;
                    else {
                        acts[k].mx = (s >= turn_step && first_act.act == A_NONE) ? turn_mx : first_act.mx;
                        acts[k].my = (s >= turn_step && first_act.act == A_NONE) ? turn_my : first_act.my;
                        if (acts[k].mx || acts[k].my) {
                            i64 ux, uy;
                            scale_to(acts[k].mx, acts[k].my, cf.run_v, ux, uy);
                            if (!standable(gi, g.p[k].x + ux, g.p[k].y + uy, g.t + 1)) {
                                acts[k].mx = 0; acts[k].my = 0;
                            }
                        }
                    }
                } else {
                    int sm = (g.d[k].st == D_BACK || g.d[k].st == D_CALL) ? steer_mode : 0;
                    acts[k] = predict_player_move(g, k, false, sm);
                }
            }
            fast_step(g, acts);
            if (!g.p[gi.seat].alive) return false;
        }
        return true;
    }

    // Horizon-tiered multi-scenario return-dart survival penalty:
    // - A_NONE (free to re-steer every step): h=6 (±1 only) -> ZERO false panic-dashes!
    // - A_THROW (50% speed for 4 steps): h=7 (±1 160k, ±2 45k)
    // - A_DASH / A_RECALL (locked 8-12 steps): h=10 (±1 180k, ±2 115k)
    double return_steer_penalty(const Game& base_now, const Action& act, int horizon,
                                bool any_ret_near, bool any_ret_dash_near,
                                int turn_step = 99, i64 turn_mx = 0, i64 turn_my = 0) const {
        if (!any_ret_near) return 0.0;
        double pen = 0.0;
        if (act.act == A_NONE) {
            int h = imin(horizon, 6);
            if (!survives_return_steer(base_now, act, h, 1, turn_step, turn_mx, turn_my)) pen += 160000.0;
            if (!survives_return_steer(base_now, act, h, -1, turn_step, turn_mx, turn_my)) pen += 160000.0;
        } else if (act.act == A_THROW || act.act == A_MELEE) {
            int h = imin(horizon, 7);
            if (!survives_return_steer(base_now, act, h, 1)) pen += 160000.0;
            if (!survives_return_steer(base_now, act, h, -1)) pen += 160000.0;
            if (any_ret_dash_near && cf.mode == M_DUEL) {
                if (!survives_return_steer(base_now, act, h, 2)) pen += 45000.0;
                if (!survives_return_steer(base_now, act, h, -2)) pen += 45000.0;
            }
        } else {
            int h = imax(horizon, 10);
            if (!survives_return_steer(base_now, act, h, 1)) pen += 180000.0;
            if (!survives_return_steer(base_now, act, h, -1)) pen += 180000.0;
            if (any_ret_dash_near) {
                if (!survives_return_steer(base_now, act, h, 2)) pen += 115000.0;
                if (!survives_return_steer(base_now, act, h, -2)) pen += 115000.0;
            }
        }
        return pen;
    }

    double eval_rollout(const Game& base_now, const Obs& o, const Action& first_act,
                        const EvalContext& ctx,
                        bool is_block_cand = false,
                        bool is_dash_melee_combo = false,
                        int dash_cancel_step = -1,
                        i64 dash_melee_ax = 0, i64 dash_melee_ay = 0,
                        bool* out_alive = nullptr,
                        bool* out_blocked = nullptr,
                        int* out_kills_gained = nullptr,
                        double* out_min_margin = nullptr,
                        bool* out_pit_kicked_enemy = nullptr,
                        int* out_kicks_gained = nullptr,
                        int turn_step = 99, i64 turn_mx = 0, i64 turn_my = 0) const {
        Game g = base_now;
        int init_kills = int(g.p[gi.seat].kills);
        int init_enemies_alive = 0;
        for (int k = 0; k < gi.n; ++k) {
            if (k != gi.seat && !is_mate(gi, k) && g.p[k].alive) ++init_enemies_alive;
        }
        int init_blocks = int(g.p[gi.seat].n_block);
        int init_picks = int(g.p[gi.seat].n_pick);
        int init_catches = int(g.p[gi.seat].n_catch);
        int init_kicks = int(g.p[gi.seat].kick_hits);

        double min_dart_margin = 99999.0;
        double worst_cliff_pen = 0.0;
        double min_enemy_slash_dist = 99999.0;
        bool died = false;
        int died_step = -1;
        bool mate_died = false;
        bool pit_kicked_enemy = false;
        bool got_stunned = false;
        double accum_phantom = 0.0;
        double accum_return_curve = 0.0;

        const i64 hit_r = cf.body_r + cf.dart_r;

        for (int s = 0; s < ctx.horizon; ++s) {
            if (g.over) break;
            Action acts[MAXP];
            for (int k = 0; k < gi.n; ++k) {
                if (k == gi.seat) {
                    if (s == 0) {
                        acts[k] = first_act;
                    } else if (is_dash_melee_combo && s == dash_cancel_step && g.dash_moving(g.p[k])) {
                        acts[k].act = A_MELEE;
                        acts[k].ax = dash_melee_ax;
                        acts[k].ay = dash_melee_ay;
                    } else if (first_act.act == A_RECALL && g.p[k].st == S_RECALL) {
                        acts[k].act = A_RECALL;
                    } else {
                        acts[k].mx = (s >= turn_step && first_act.act == A_NONE) ? turn_mx : first_act.mx;
                        acts[k].my = (s >= turn_step && first_act.act == A_NONE) ? turn_my : first_act.my;
                        if (acts[k].mx || acts[k].my) {
                            i64 ux, uy;
                            scale_to(acts[k].mx, acts[k].my, cf.run_v, ux, uy);
                            if (!standable(gi, g.p[k].x + ux, g.p[k].y + uy, g.t + 1)) {
                                acts[k].mx = 0; acts[k].my = 0;
                                i64 cands_x[3] = {-uy, uy, core_cx - g.p[k].x};
                                i64 cands_y[3] = {ux, -ux, core_cy - g.p[k].y};
                                for (int ci = 0; ci < 3; ++ci) {
                                    i64 cx, cy;
                                    if (!scale_to(cands_x[ci], cands_y[ci], 1000, cx, cy)) continue;
                                    i64 px1 = g.p[k].x + rdiv(cx * cf.run_v, 1000);
                                    i64 py1 = g.p[k].y + rdiv(cy * cf.run_v, 1000);
                                    if (standable(gi, px1, py1, g.t + 1)) {
                                        acts[k].mx = cx; acts[k].my = cy;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                } else {
                    acts[k] = predict_player_move(g, k, s < 4);
                }
            }

            Pos pre_me = {g.p[gi.seat].x, g.p[gi.seat].y};
            Pos pre_d[MAXP];
            bool pre_dfly[MAXP];
            for (int k = 0; k < gi.n; ++k) {
                pre_d[k] = {g.d[k].x, g.d[k].y};
                pre_dfly[k] = dart_flying(g.d[k].st);
            }

            fast_step(g, acts);

            if (!g.p[gi.seat].alive) {
                died = true;
                died_step = s;
                break;
            }
            if (g.p[gi.seat].st == S_STUN && base_now.p[gi.seat].st != S_STUN) {
                got_stunned = true;
            }

            for (int k = 0; k < gi.n; ++k) {
                if (k == gi.seat) continue;
                if (pre_dfly[k] && (dart_flying(g.d[k].st) || g.d[k].st == D_GROUND)) {
                    double d_seg = seg_origin_dist(
                        pre_d[k].x - pre_me.x, pre_d[k].y - pre_me.y,
                        g.d[k].x - g.p[gi.seat].x, g.d[k].y - g.p[gi.seat].y);
                    double raw_margin = d_seg - double(hit_r);
                    bool is_ret = (g.d[k].st == D_BACK || g.d[k].st == D_CALL);
                    bool unc = ctx.dart_uncertain[k] || is_ret;
                    double safe_thresh = is_ret ? 350.0 : (unc ? 280.0 : 140.0);
                    if (raw_margin < safe_thresh) {
                        double frac = 1.0 - std::max(0.0, raw_margin) / safe_thresh;
                        double cliff = frac * frac * (is_ret ? 280000.0 : (unc ? 230000.0 : 120000.0));
                        if (cliff > worst_cliff_pen) worst_cliff_pen = cliff;
                    }
                    double adj_margin = raw_margin - (is_ret ? 260.0 : (unc ? 220.0 : 0.0));
                    if (adj_margin < min_dart_margin) min_dart_margin = adj_margin;
                }
                if (!is_mate(gi, k) && g.p[k].alive && !g.p[k].unknown && g.p[k].st == S_SLASH) {
                    double ds = double(dist_mm(g.p[gi.seat].x, g.p[gi.seat].y, g.p[k].x, g.p[k].y));
                    if (ds < min_enemy_slash_dist) min_enemy_slash_dist = ds;
                }
            }

            if (pre_dfly[gi.seat] && (g.d[gi.seat].st == D_BACK || g.d[gi.seat].st == D_CALL)) {
                for (int k = 0; k < gi.n; ++k) {
                    if (k == gi.seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].unknown) continue;
                    double d_seg = seg_origin_dist(
                        pre_d[gi.seat].x - g.p[k].px, pre_d[gi.seat].y - g.p[k].py,
                        g.d[gi.seat].x - g.p[k].x, g.d[gi.seat].y - g.p[k].y);
                    if (d_seg < double(hit_r + 550)) {
                        accum_return_curve += (double(hit_r + 550) - d_seg) * 5.5;
                    }
                }
            }

            if (cf.mode == M_TEAM) {
                for (int k = 0; k < gi.n; ++k) {
                    if (is_mate(gi, k) && base_now.p[k].alive && !g.p[k].alive && g.p[k].killer == gi.seat) {
                        mate_died = true;
                    }
                    if (pre_dfly[gi.seat] && is_mate(gi, k) && g.p[k].alive) {
                        double dm = seg_origin_dist(
                            pre_d[gi.seat].x - g.p[k].px, pre_d[gi.seat].y - g.p[k].py,
                            g.d[gi.seat].x - g.p[k].x, g.d[gi.seat].y - g.p[k].y);
                        if (dm < double(hit_r + 250)) {
                            accum_return_curve -= 25000.0;
                        }
                    }
                }
            }

            if (s < 3) {
                bool dis = (g.d[gi.seat].st != D_HAND);
                accum_phantom += phantom_risk(base_now, o, g.p[gi.seat].x, g.p[gi.seat].y, s + 1, dis) *
                                 (s == 0 ? 1.0 : (s == 1 ? 0.50 : 0.25));
            }
        }

        if (!died && g.p[gi.seat].st == S_STUN) {
            Player Q = g.p[gi.seat];
            i64 qt = g.t;
            while (Q.timer > 0) {
                const Map& Lm = map_at(qt);
                i64 vx = Q.vx, vy = Q.vy;
                move_body(Lm, cf.body_r, Q.x, Q.y, vx, vy);
                Q.vx = rdiv(vx * cf.kick_keep, 1000);
                Q.vy = rdiv(vy * cf.kick_keep, 1000);
                --Q.timer;
                if (Q.timer == 0 && cell_of_point(cf, Lm, Q.x, Q.y, qt) == C_PIT) {
                    died = true;
                    died_step = ctx.horizon;
                }
                ++qt;
            }
        }

        int kills_gained = int(g.p[gi.seat].kills) - init_kills;
        bool did_block = (int(g.p[gi.seat].n_block) > init_blocks);
        if (out_alive) *out_alive = !died;
        if (out_blocked) *out_blocked = did_block;
        if (out_kills_gained) *out_kills_gained = kills_gained;
        if (out_min_margin) *out_min_margin = min_dart_margin;

        double score = 0.0;

        int end_enemies_alive = 0;
        for (int k = 0; k < gi.n; ++k) {
            if (k != gi.seat && !is_mate(gi, k) && g.p[k].alive) ++end_enemies_alive;
        }

        if (died) {
            score -= 1000000.0 - double(died_step) * 8000.0;
            if (cf.mode == M_DUEL && end_enemies_alive == 0) score += 260000.0;
            if (kills_gained > 0) score += kills_gained * 15000.0;
            if (out_pit_kicked_enemy) *out_pit_kicked_enemy = false;
            if (out_kicks_gained) *out_kicks_gained = 0;
            return score;
        }

        if (mate_died) score -= 500000.0;
        if (got_stunned) score -= 140000.0; // Stun-kick = 12-step freeze -> near-certain death!

        if (end_enemies_alive == 0 && init_enemies_alive > 0) {
            score += 300000.0;
        }
        score += double(kills_gained) * (cf.mode == M_FFA ? 95000.0 : 120000.0);

        int new_kicks = int(g.p[gi.seat].kick_hits) - init_kicks;
        if (out_kicks_gained) *out_kicks_gained = new_kicks;
        if (new_kicks > 0) {
            const Dart& MD_now = g.d[gi.seat];
            const Player& Me_now = g.p[gi.seat];
            bool my_dart_fast = (MD_now.st == D_HAND) ||
                                ((MD_now.st == D_BACK || MD_now.st == D_CALL) && dist_mm(Me_now.x, Me_now.y, MD_now.x, MD_now.y) <= 4500);
            score += (my_dart_fast ? 28000.0 : 15000.0) * new_kicks;
            for (int k = 0; k < gi.n; ++k) {
                if (k == gi.seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].st != S_STUN) continue;
                Player Q = g.p[k];
                i64 qt = g.t;
                bool falls = false;
                while (Q.timer > 0) {
                    const Map& Lm = map_at(qt);
                    i64 vx = Q.vx, vy = Q.vy;
                    move_body(Lm, cf.body_r, Q.x, Q.y, vx, vy);
                    Q.vx = rdiv(vx * cf.kick_keep, 1000);
                    Q.vy = rdiv(vy * cf.kick_keep, 1000);
                    --Q.timer;
                    if (Q.timer == 0) {
                        if (cell_of_point(cf, Lm, Q.x, Q.y, qt) == C_PIT) falls = true;
                    }
                    ++qt;
                }
                if (falls) {
                    pit_kicked_enemy = true;
                    score += (cf.mode == M_FFA ? 105000.0 : 165000.0);
                }
            }
        }
        if (out_pit_kicked_enemy) *out_pit_kicked_enemy = pit_kicked_enemy;

        if (did_block) {
            score += 24000.0;
        } else if (is_block_cand) {
            score -= 28000.0;
        }

        score -= worst_cliff_pen;
        if (min_dart_margin < 480.0) {
            double pen = (480.0 - min_dart_margin);
            score -= pen * pen * 0.14;
        }
        if (min_enemy_slash_dist < double(cf.slash_reach + 380)) {
            score -= (double(cf.slash_reach + 380) - min_enemy_slash_dist) * 20.0;
        }

        score -= accum_phantom;

        const Player& Me = g.p[gi.seat];
        const Dart& MD = g.d[gi.seat];
        int w_end = fallen_at(g.t);
        const Map& Lm_end = *live_maps[w_end];
        int gx = cell_index(Me.x), gy = cell_index(Me.y);
        int cell_id = Lm_end.inside(gx, gy) ? (gy * nx + gx) : -1;

        // 4a. Collapse & Pit Safety
        if (cell_id >= 0) {
            i64 fs = cell_fall[cell_id];
            int dc = dist_to_core[w_end][cell_id];
            int pd = pit_dist[w_end][cell_id];
            int op = openness[w_end][cell_id];

            if (fs >= 0) {
                i64 rem = fs - g.t;
                i64 need = (dc >= 0 ? dc / 4 : 38) + 20;
                if (rem < need) score -= double(need - rem) * 1500.0;
                if (rem <= 10) score -= double(11 - rem) * 6500.0;
            }
            if (dc < 0) {
                if (g.t + 90 >= cf.cstart() || (fs >= 0 && fs - g.t < 75)) {
                    score -= 22000.0;
                    if (Me.cd > 0) score -= 14000.0;
                } else {
                    if (Me.cd > 0) score -= 3500.0;
                }
            } else {
                double collapse_urg = (g.t + 80 >= cf.cstart()) ? 20.0 : 2.5;
                score -= double(dc) * collapse_urg;
            }

            if (pd <= 1) score -= 3200.0;
            else if (pd == 2) score -= 850.0;

            score += double(op) * 170.0;
        } else {
            score -= 50000.0;
        }

        // 4b. Action Lockout & Dash Discipline
        if (Me.st == S_SLASHED || Me.st == S_KICKED) {
            score -= double(Me.timer) * 1300.0;
        } else if (Me.st == S_THROWN) {
            score -= double(Me.timer) * 400.0;
        } else if (Me.st == S_DASH) {
            Player P = Me;
            i64 dt = g.t;
            bool dash_falls = false;
            while (P.st == S_DASH && P.timer > 0) {
                const Map& Lmd = map_at(dt);
                bool dm = P.timer > cf.dash_post && P.timer <= cf.dash_t + cf.dash_post;
                if (dm) {
                    i64 vx = rdiv(P.ax * cf.dash_v, UNIT), vy = rdiv(P.ay * cf.dash_v, UNIT);
                    move_body(Lmd, cf.body_r, P.x, P.y, vx, vy);
                    if (P.timer == cf.dash_post + 1) {
                        if (cell_of_point(cf, Lmd, P.x, P.y, dt) == C_PIT) dash_falls = true;
                        P.vx = rdiv(vx * cf.run_v, imax(1, cf.dash_v));
                        P.vy = rdiv(vy * cf.run_v, imax(1, cf.dash_v));
                    }
                } else {
                    if (cell_of_point(cf, Lmd, P.x, P.y, dt) == C_PIT) dash_falls = true;
                }
                --P.timer;
                ++dt;
            }
            if (dash_falls) {
                score -= 900000.0;
            } else {
                // Check DASH_POST landing safety: don't freeze on a pit rim next to enemy or inside an enemy pit-kick line!
                int wd = fallen_at(dt);
                int lgx = cell_index(P.x), lgy = cell_index(P.y);
                int lpd = live_maps[wd]->inside(lgx, lgy) ? pit_dist[wd][lgy * nx + lgx] : 0;
                for (int k = 0; k < gi.n; ++k) {
                    if (k == gi.seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].unknown) continue;
                    i64 ed = dist_mm(P.x, P.y, g.p[k].x, g.p[k].y);
                    if (lpd <= 1 && ed < 2400) score -= 35000.0;
                    if (ed < 2200 && g.d[k].st != D_HAND && sim_kick_lands_pit(g.p[k].x, g.p[k].y, P.x, P.y, dt)) {
                        score -= 90000.0;
                    }
                }
            }
        }

        if (first_act.act == A_DASH && !is_dash_melee_combo) {
            bool dash_into_armed = false;
            i64 dax, day;
            if (scale_to(first_act.ax, first_act.ay, 1000, dax, day)) {
                for (int k = 0; k < gi.n; ++k) {
                    if (k == gi.seat || is_mate(gi, k) || !base_now.p[k].alive || base_now.p[k].unknown) continue;
                    if (!is_effectively_armed(base_now, k)) continue;
                    i64 ex = base_now.p[k].x - base_now.p[gi.seat].x;
                    i64 ey = base_now.p[k].y - base_now.p[gi.seat].y;
                    i64 ed = ilen(ex, ey);
                    if (ed > 100 && ed < 6200 && (dax * ex + day * ey) > 450 * ed &&
                        !wall_between(map_at(base_now.t), base_now.p[gi.seat].x, base_now.p[gi.seat].y,
                                      base_now.p[k].x, base_now.p[k].y)) {
                        dash_into_armed = true;
                    }
                }
            }
            bool close_walkable_dart = (base_now.d[gi.seat].st == D_GROUND && ctx.my_dart_walkable &&
                                        dist_mm(base_now.p[gi.seat].x, base_now.p[gi.seat].y,
                                                base_now.d[gi.seat].x, base_now.d[gi.seat].y) <= 2300);
            bool ffa_fast_rearm = (cf.mode == M_FFA && end_enemies_alive >= 2);
            bool grabbed_uncontested = (int(Me.n_pick) > init_picks) && !ctx.my_dart_guarded && !dash_into_armed &&
                                       !close_walkable_dart && (ffa_fast_rearm || !ctx.any_enemy_return_dart_near);
            double grab_cost = ffa_fast_rearm ? 5000.0 : 6500.0;
            score -= grabbed_uncontested ? grab_cost : ((dash_into_armed || (!ffa_fast_rearm && ctx.any_enemy_return_dart_near)) ? 24000.0 : 16000.0);
        }

        // 4c. Dart Possession, Guarded-Dart Disengage & Safe Recall
        if (MD.st == D_HAND) {
            score += 11000.0;
            if (int(Me.n_pick) > init_picks) score += ctx.my_dart_guarded ? 1500.0 : 6500.0;
            if (int(Me.n_catch) > init_catches) score += 4000.0;
        } else if (MD.st == D_GROUND) {
            if (!ctx.my_dart_guarded && ctx.my_dart_walkable && cell_id >= 0 && (*ctx.my_dart_dist)[cell_id] >= 0) {
                score -= double((*ctx.my_dart_dist)[cell_id]) * 55.0;
            } else if (ctx.need_wall_cover && ctx.have_cover_wp) {
                score -= double(dist_mm(Me.x, Me.y, ctx.cover_wx, ctx.cover_wy)) * 1.15;
            } else if (!ctx.my_dart_guarded) {
                score -= double(dist_mm(Me.x, Me.y, MD.x, MD.y)) * 0.65;
            }
        } else if (MD.st == D_RISE) {
            bool recall_needed = (ctx.my_dart_guarded || !ctx.my_dart_walkable || ctx.my_dart_walk_cost >= 130);
            if (!recall_needed) {
                score -= 6000.0;
            } else if ((ctx.any_armed_los_close || ctx.any_enemy_too_close_recall) && MD.left >= 3) {
                score -= 16000.0;
            } else {
                score += 6500.0 + double(cf.recall_pre - MD.left) * 550.0;
            }
            for (int k = 0; k < gi.n; ++k) {
                if (k == gi.seat || is_mate(gi, k) || !g.p[k].alive || g.p[k].unknown) continue;
                i64 ed = dist_mm(Me.x, Me.y, g.p[k].x, g.p[k].y);
                bool e_locked_long = (g.p[k].st == S_STUN && g.p[k].timer >= MD.left + 2);
                if (!e_locked_long) {
                    if (ed < 3800) {
                        score -= 14000.0 + double(3800 - ed) * 4.5;
                    } else if (is_effectively_armed(g, k) && ed < 6400 &&
                               !deep_wall_cover(Lm_end, Me.x, Me.y, g.p[k].x, g.p[k].y)) {
                        score -= 10000.0 + double(6400 - ed) * 3.5;
                    }
                }
            }
        } else if (MD.st == D_BACK || MD.st == D_CALL) {
            score += 3500.0 - double(dist_mm(Me.x, Me.y, MD.x, MD.y)) * 0.28 + accum_return_curve;
        } else if (MD.st == D_OUT) {
            score += 2000.0;
        }

        // 4d. Tactical Spacing, Grass Stealth, FFA Anti-Sandwich & 4v4 Spread
        bool i_have_dart = (MD.st == D_HAND);
        bool in_grass_stealth = (cell_of_point(cf, Lm_end, Me.x, Me.y, g.t) == C_GRASS && Me.expose == 0 && i_have_dart);

        if (cf.mode == M_FFA && end_enemies_alive >= 2) {
            int near_enemies = 0;
            double sum_ux = 0.0, sum_uy = 0.0;
            i64 nearest_d = 999999;
            int nearest_k = -1;
            for (int k = 0; k < gi.n; ++k) {
                if (k == gi.seat || !g.p[k].alive) continue;
                i64 ex = g.p[k].unknown ? belief[k].threat_x : g.p[k].x;
                i64 ey = g.p[k].unknown ? belief[k].threat_y : g.p[k].y;
                i64 ed = dist_mm(Me.x, Me.y, ex, ey);
                if (ed < nearest_d) { nearest_d = ed; nearest_k = k; }
                if (ed < 6800) {
                    ++near_enemies;
                    double l = std::max(1.0, double(ed));
                    sum_ux += double(ex - Me.x) / l;
                    sum_uy += double(ey - Me.y) / l;
                }
            }
            if (near_enemies >= 2) {
                double vec_len = std::sqrt(sum_ux * sum_ux + sum_uy * sum_uy);
                double sandwich = std::max(0.0, double(near_enemies) - 0.55 - vec_len);
                score -= sandwich * 3600.0;
            }
            if (nearest_k >= 0) {
                bool e_armed = g.p[nearest_k].unknown ? (o.d[nearest_k].st == D_HAND) : is_effectively_armed(g, nearest_k);
                i64 ideal = i_have_dart ? (e_armed ? 4600 : 3000) : 6200;
                score -= std::abs(double(nearest_d - ideal)) * 0.62;
                if (!i_have_dart && e_armed && !g.p[nearest_k].unknown &&
                    !wall_between(Lm_end, Me.x, Me.y, g.p[nearest_k].x, g.p[nearest_k].y)) {
                    score -= 2200.0;
                }
            }
            if (in_grass_stealth) score += 950.0;
        } else if (ctx.target_e >= 0 && g.p[ctx.target_e].alive) {
            bool e_hidden = (g.p[ctx.target_e].unknown != 0);
            i64 ex = e_hidden ? belief[ctx.target_e].threat_x : g.p[ctx.target_e].x;
            i64 ey = e_hidden ? belief[ctx.target_e].threat_y : g.p[ctx.target_e].y;
            i64 ed = dist_mm(Me.x, Me.y, ex, ey);
            bool e_armed = e_hidden ? (o.d[ctx.target_e].st == D_HAND) : is_effectively_armed(g, ctx.target_e);
            bool los = !wall_between(Lm_end, Me.x, Me.y, ex, ey);

            if (i_have_dart) {
                if (!e_armed) {
                    // Stay outside enemy dash-kick range (2.9m) while keeping unreactable throw pressure!
                    i64 ideal = (!e_hidden && g.p[ctx.target_e].cd <= 2) ? 2900 : 2550;
                    score -= std::abs(double(ed - ideal)) * 1.15;
                    if (los && ed < 4500) score += 1500.0;
                    if (g.d[ctx.target_e].st == D_GROUND) {
                        i64 d_to_edart = dist_mm(Me.x, Me.y, g.d[ctx.target_e].x, g.d[ctx.target_e].y);
                        if (d_to_edart < 3000) score += double(3000 - d_to_edart) * 0.45;
                    }
                } else {
                    i64 ideal = (Me.cd == 0) ? 3750 : 4450;
                    score -= std::abs(double(ed - ideal)) * 0.70;
                    if (los && ed < 4900 && ed > 2700) score += 750.0;
                }
                if (!los && ctx.have_tgt_wp) {
                    // Break wall-orbiting stalemates on dense maps by flanking around walls via BFS waypoint!
                    score -= double(dist_mm(Me.x, Me.y, ctx.tgt_wx, ctx.tgt_wy)) * 0.55;
                }
                if (in_grass_stealth) score += e_hidden ? 1800.0 : 500.0;
            } else {
                if (e_armed) {
                    if (!los) score += 3500.0;
                    if (ed < 5800) score -= double(5800 - ed) * 1.25;
                } else {
                    if (ed < 2200) score += 200.0;
                }
            }
        }

        if (cf.mode == M_TEAM) {
            for (int k = 0; k < gi.n; ++k) {
                if (!is_mate(gi, k) || !g.p[k].alive) continue;
                i64 md_t = dist_mm(Me.x, Me.y, g.p[k].x, g.p[k].y);
                if (md_t < 1800) score -= double(1800 - md_t) * 1.5;
            }
        }

        // 4f. Bi-Directional Anti-Alignment Law (Anti-Head-On AND Anti-Tail-On!), Anti-Static & Weaving
        if (first_act.act == A_NONE && min_dart_margin >= 400.0 && ctx.target_e >= 0 && g.p[ctx.target_e].alive) {
            bool e_hidden = (base_now.p[ctx.target_e].unknown != 0);
            bool e_armed = e_hidden ? (o.d[ctx.target_e].st == D_HAND) : is_effectively_armed(base_now, ctx.target_e);
            i64 ex0 = e_hidden ? belief[ctx.target_e].threat_x : base_now.p[ctx.target_e].x;
            i64 ey0 = e_hidden ? belief[ctx.target_e].threat_y : base_now.p[ctx.target_e].y;
            i64 ed = dist_mm(base_now.p[gi.seat].x, base_now.p[gi.seat].y, ex0, ey0);
            bool threat_los = e_hidden || !wall_between(map_at(base_now.t), base_now.p[gi.seat].x, base_now.p[gi.seat].y, ex0, ey0);

            if (ed < 6800 && threat_los) {
                if (first_act.mx == 0 && first_act.my == 0) {
                    score -= e_armed ? ((ed < 5400) ? 4000.0 : 2000.0) : 1400.0;
                } else if (e_armed) {
                    i64 vx_e = ex0 - base_now.p[gi.seat].x;
                    i64 vy_e = ey0 - base_now.p[gi.seat].y;
                    i64 el = imax(1, ilen(vx_e, vy_e));
                    i64 ml = imax(1, ilen(first_act.mx, first_act.my));

                    double toward_cos = double(first_act.mx * vx_e + first_act.my * vy_e) / (double(el) * double(ml));
                    if (toward_cos > 0.72 && ed < 6800) {
                        double headon = (toward_cos - 0.72) / 0.28;
                        score -= headon * (ed < 5400 ? 3400.0 : 2000.0);
                    } else if (toward_cos < -0.74 && ed < 4400 && cell_id >= 0 && openness[w_end][cell_id] >= 6) {
                        // Calibrated Anti-Tail-On in open space (never forces corner/wall traps during retreats!)
                        double tailon = (-toward_cos - 0.74) / 0.26;
                        score -= tailon * 1500.0;
                    }

                    i64 px = -vy_e * strafe_sign, py = vx_e * strafe_sign;
                    double perp_align = double(first_act.mx * px + first_act.my * py) / (double(el) * double(ml));
                    score += perp_align * 780.0;
                }
            }
        }

        return score;
    }

    Action decide(const Obs& o) {
        const i64 cpu_start = thread_cpu_100ns();
        const i64 cpu_budget = (cf.mode == M_DUEL) ? 54000 : (cf.mode == M_FFA ? 48000 : 36000);
        auto out_of_time = [&]() {
            i64 now = thread_cpu_100ns();
            return (cpu_start >= 0 && now >= 0 && (now - cpu_start) >= cpu_budget);
        };

        Action best_act;
        if (cf.mode == M_TEAM && o.me().alive) {
            best_act.msg = encode_pos_msg(gi.M(), o.me().x, o.me().y);
        }
        if (!o.me().alive) return best_act;

        if (o.t < MAX_STEPS_HIST) {
            my_p_hist[o.t] = o.me();
            my_d_hist[o.t] = o.my_dart();
            has_hist[o.t] = true;
        }

        update_beliefs(o);
        bool unexpected_drop = false;
        Game base_now = reconstruct_now(o, unexpected_drop);
        const Player& me = base_now.p[gi.seat];
        const Dart& md = base_now.d[gi.seat];
        const Map& Lm_now = map_at(o.t);

        if (same_dir_streak >= 3) {
            strafe_sign = -strafe_sign;
            same_dir_streak = 0;
        }

        bool can_act_free = (me.st == S_FREE);
        bool can_cancel_recall = (me.st == S_RECALL);
        bool can_dash_melee = (cf.dash_slash && base_now.dash_moving(me));
        bool can_move = (me.st == S_FREE || me.st == S_THROW || me.st == S_THROWN || me.st == S_RECALL);

        int target_e = -1;
        double best_tgt_val = -1e18;
        int alive_enemies = 0;
        bool any_armed_los_close = false;
        bool any_enemy_too_close_recall = false;
        bool any_enemy_return_dart_near = false;
        bool any_enemy_return_dash_near = false;
        bool dart_uncertain[MAXP] = {};

        for (int k = 0; k < gi.n; ++k) {
            if (k == gi.seat) continue;
            if (o.p[k].vis && o.p[k].st == S_THROW) dart_uncertain[k] = true;
            if (base_now.d[k].st == D_BACK || base_now.d[k].st == D_CALL) {
                dart_uncertain[k] = true;
                double d_seg = seg_origin_dist(base_now.d[k].x - me.x, base_now.d[k].y - me.y,
                                               base_now.p[k].x - me.x, base_now.p[k].y - me.y);
                i64 near_d = (cf.mode == M_FFA) ? 3900 : 4800;
                double near_seg = (cf.mode == M_FFA) ? 1850.0 : 2300.0;
                if (dist_mm(me.x, me.y, base_now.d[k].x, base_now.d[k].y) < near_d || d_seg < near_seg) {
                    any_enemy_return_dart_near = true;
                    if (!base_now.p[k].unknown && base_now.p[k].cd <= 2 && d_seg < near_seg + 100.0) {
                        any_enemy_return_dash_near = true;
                    }
                }
            }
        }

        for (int i = 1; i < gi.n; ++i) {
            int k = (gi.seat + i) % gi.n;
            if (is_mate(gi, k) || !base_now.p[k].alive) continue;
            ++alive_enemies;
            i64 ex = base_now.p[k].unknown ? belief[k].threat_x : base_now.p[k].x;
            i64 ey = base_now.p[k].unknown ? belief[k].threat_y : base_now.p[k].y;
            i64 d = dist_mm(me.x, me.y, ex, ey);
            bool e_long_stun = (!base_now.p[k].unknown && base_now.p[k].st == S_STUN && base_now.p[k].timer >= 8);
            if (!e_long_stun) {
                if (d < 3800) any_enemy_too_close_recall = true;
                if (!base_now.p[k].unknown && is_effectively_armed(base_now, k) && d < 6400 &&
                    !deep_wall_cover(Lm_now, me.x, me.y, ex, ey)) {
                    any_armed_los_close = true;
                }
            }
            double val = -double(d);
            if (!base_now.p[k].unknown) val += 1500.0;
            if (!is_effectively_armed(base_now, k)) val += 1400.0;
            if (base_now.p[k].st != S_FREE) val += 1000.0;
            if (val > best_tgt_val) {
                best_tgt_val = val;
                target_e = k;
            }
        }

        std::vector<int> my_dart_dist;
        bool my_dart_walkable = false;
        int my_dart_walk_cost = 9999;
        bool my_dart_guarded = false;
        i64 dart_wx = md.x, dart_wy = md.y;
        bool have_dart_wp = false;
        if (md.st == D_GROUND || md.st == D_RISE) {
            i64 my_d_dist = dist_mm(me.x, me.y, md.x, md.y);
            for (int k = 0; k < gi.n; ++k) {
                if (k == gi.seat || is_mate(gi, k) || !base_now.p[k].alive || base_now.p[k].unknown) continue;
                i64 e_to_md = dist_mm(base_now.p[k].x, base_now.p[k].y, md.x, md.y);
                i64 dash_adv = (base_now.p[k].cd <= 2 ? 1400 : 0) - (me.cd <= 2 ? 1400 : 0);
                bool e_armed = is_effectively_armed(base_now, k);
                if (e_armed && (e_to_md - dash_adv < my_d_dist + 950 || (e_to_md < 2800 && my_d_dist > 1300)) &&
                    !wall_between(Lm_now, base_now.p[k].x, base_now.p[k].y, md.x, md.y)) {
                    my_dart_guarded = true;
                }
                if (base_now.d[k].st == D_GROUND) {
                    i64 e_to_ed = dist_mm(base_now.p[k].x, base_now.p[k].y, base_now.d[k].x, base_now.d[k].y);
                    if (e_to_ed - dash_adv + 650 < my_d_dist && e_to_md < my_d_dist + 1400) {
                        my_dart_guarded = true;
                    }
                }
            }

            int dgx = cell_index(md.x), dgy = cell_index(md.y);
            std::vector<int> pick_cells;
            for (int yy = imax(0, dgy - 2); yy <= imin(ny - 1, dgy + 2); ++yy) {
                for (int xx = imax(0, dgx - 2); xx <= imin(nx - 1, dgx + 2); ++xx) {
                    int ct = Lm_now.at(xx, yy);
                    if (ct != C_FLOOR && ct != C_GRASS) continue;
                    if (dist2(cell_center(xx), cell_center(yy), md.x, md.y) <= (cf.pick_r + 250) * (cf.pick_r + 250)) {
                        pick_cells.push_back(yy * nx + xx);
                    }
                }
            }
            if (!pick_cells.empty()) {
                scratch_grid.compute_from_sources(Lm_now, pick_cells);
                my_dart_dist.assign(scratch_grid.dist, scratch_grid.dist + ncells);
                int mgx = cell_index(me.x), mgy = cell_index(me.y);
                if (Lm_now.inside(mgx, mgy) && my_dart_dist[mgy * nx + mgx] >= 0) {
                    my_dart_walkable = true;
                    my_dart_walk_cost = my_dart_dist[mgy * nx + mgx];
                    have_dart_wp = scratch_grid.next_waypoint(Lm_now, me.x, me.y, md.x, md.y, dart_wx, dart_wy, int((o.t + gi.seat) & 7));
                }
            }
        }

        bool need_wall_cover = (md.st == D_GROUND && (my_dart_guarded || !my_dart_walkable || my_dart_walk_cost >= 130) &&
                                (any_armed_los_close || any_enemy_too_close_recall));
        i64 cover_wx = 0, cover_wy = 0;
        bool have_cover_wp = false;
        if (need_wall_cover || (md.st != D_HAND && any_armed_los_close)) {
            have_cover_wp = find_wall_cover_waypoint(base_now, target_e, cover_wx, cover_wy);
        }

        i64 tgt_wx = 0, tgt_wy = 0;
        bool have_tgt_wp = false;
        if (target_e >= 0) {
            i64 ex = base_now.p[target_e].unknown ? belief[target_e].threat_x : base_now.p[target_e].x;
            i64 ey = base_now.p[target_e].unknown ? belief[target_e].threat_y : base_now.p[target_e].y;
            scratch_grid.compute_from_cell(Lm_now, cell_index(ex), cell_index(ey));
            have_tgt_wp = scratch_grid.next_waypoint(Lm_now, me.x, me.y, ex, ey, tgt_wx, tgt_wy, int((o.t + gi.seat) & 7));
        }

        i64 core_wx = core_cx, core_wy = core_cy;
        bool have_core_wp = false;
        bool am_stranded = false;
        {
            int w = fallen_at(o.t);
            int sx = cell_index(me.x), sy = cell_index(me.y);
            if (Lm_now.inside(sx, sy)) {
                int cur_dc = dist_to_core[w][sy * nx + sx];
                if (cur_dc < 0) am_stranded = true;
                else if (cur_dc > 0) {
                    static constexpr int DX[8] = {1, 1, 0, -1, -1, -1, 0, 1};
                    static constexpr int DY[8] = {0, 1, 1, 1, 0, -1, -1, -1};
                    int best_c = cur_dc, bx = sx, by = sy;
                    int rot = int((o.t + gi.seat) & 7);
                    for (int i = 0; i < 8; ++i) {
                        int k = (i + rot) & 7;
                        int a = sx + DX[k], b = sy + DY[k];
                        if (!Lm_now.inside(a, b)) continue;
                        int dv = dist_to_core[w][b * nx + a];
                        if (dv < 0) continue;
                        if (DX[k] && DY[k]) {
                            if (dist_to_core[w][sy * nx + a] < 0 || dist_to_core[w][b * nx + sx] < 0) continue;
                        }
                        if (dv < best_c) { best_c = dv; bx = a; by = b; }
                    }
                    if (bx != sx || by != sy) {
                        core_wx = cell_center(bx);
                        core_wy = cell_center(by);
                        have_core_wp = true;
                    }
                }
            }
        }

        const int horizon = (cf.mode == M_DUEL) ? 10 : (cf.mode == M_FFA ? 8 : 6);
        EvalContext ctx;
        ctx.horizon = horizon;
        ctx.target_e = target_e;
        ctx.my_dart_dist = &my_dart_dist;
        ctx.my_dart_walkable = my_dart_walkable;
        ctx.my_dart_walk_cost = my_dart_walk_cost;
        ctx.my_dart_guarded = my_dart_guarded;
        ctx.any_armed_los_close = any_armed_los_close;
        ctx.any_enemy_too_close_recall = any_enemy_too_close_recall;
        ctx.any_enemy_return_dart_near = any_enemy_return_dart_near;
        ctx.any_enemy_return_dash_near = any_enemy_return_dash_near;
        ctx.need_wall_cover = need_wall_cover;
        ctx.have_cover_wp = have_cover_wp;
        ctx.cover_wx = cover_wx;
        ctx.cover_wy = cover_wy;
        ctx.have_tgt_wp = have_tgt_wp;
        ctx.tgt_wx = tgt_wx;
        ctx.tgt_wy = tgt_wy;
        for (int k = 0; k < MAXP; ++k) ctx.dart_uncertain[k] = dart_uncertain[k];

        struct Cand {
            Action act;
            double extra_bonus = 0.0;
        };
        std::vector<Cand> cands;
        cands.reserve(48);

        auto push_move = [&](i64 mx, i64 my, double bonus = 0.0) {
            Cand c;
            c.act.mx = mx; c.act.my = my;
            c.extra_bonus = bonus;
            cands.push_back(c);
        };

        if (can_cancel_recall) {
            Cand c;
            c.act.act = A_RECALL;
            cands.push_back(c);
        }
        push_move(0, 0);

        if (can_move) {
            int rot = int((o.t + gi.seat * 3) & 15);
            for (int i = 0; i < 16; ++i) {
                int idx = (i + rot) & 15;
                push_move(DIR16_X[idx], DIR16_Y[idx]);
            }
            if (have_dart_wp && !my_dart_guarded) {
                i64 ux, uy;
                if (scale_to(dart_wx - me.x, dart_wy - me.y, 1000, ux, uy)) push_move(ux, uy, 80.0);
            }
            if (have_cover_wp) {
                i64 ux, uy;
                if (scale_to(cover_wx - me.x, cover_wy - me.y, 1000, ux, uy)) push_move(ux, uy, 140.0);
            }
            if (have_tgt_wp) {
                i64 ux, uy;
                if (scale_to(tgt_wx - me.x, tgt_wy - me.y, 1000, ux, uy)) push_move(ux, uy, 40.0);
            }
            if (have_core_wp) {
                i64 ux, uy;
                if (scale_to(core_wx - me.x, core_wy - me.y, 1000, ux, uy)) push_move(ux, uy, 40.0);
            }
            if ((md.st == D_BACK || md.st == D_CALL) && target_e >= 0 && !base_now.p[target_e].unknown) {
                i64 ex = base_now.p[target_e].x, ey = base_now.p[target_e].y;
                i64 gx = ex + (ex - md.x), gy = ey + (ey - md.y);
                i64 ux, uy;
                if (scale_to(gx - me.x, gy - me.y, 1000, ux, uy)) push_move(ux, uy, 140.0);
            }
        }

        double best_score = -1e18;
        Action best_move_only;
        double best_move_score = -1e18;
        bool any_move_alive = false;
        double best_move_margin = -9999.0;

        struct ScoredMove {
            Action act;
            double sc;
            bool alive;
            double mrg;
        };
        std::vector<ScoredMove> move_results;
        move_results.reserve(cands.size());

        for (const auto& c : cands) {
            bool alive = false;
            double mrg = 99999.0;
            double sc = eval_rollout(base_now, o, c.act, ctx, false, false, -1, 0, 0, &alive, nullptr, nullptr, &mrg) + c.extra_bonus;
            move_results.push_back({c.act, sc, alive, mrg});
        }

        if (any_enemy_return_dart_near && !out_of_time()) {
            std::sort(move_results.begin(), move_results.end(), [](const ScoredMove& a, const ScoredMove& b) {
                return a.sc > b.sc;
            });
            int check_n = imin(int(move_results.size()), (cf.mode == M_DUEL) ? 6 : 5);
            for (int i = 0; i < check_n && !out_of_time(); ++i) {
                if (!move_results[i].alive) continue;
                move_results[i].sc -= return_steer_penalty(base_now, move_results[i].act, horizon,
                                                           true, any_enemy_return_dash_near);
            }
        }

        for (const auto& mr : move_results) {
            if (mr.alive) {
                any_move_alive = true;
                if (mr.mrg > best_move_margin) best_move_margin = mr.mrg;
            }
            if (mr.sc > best_score) {
                best_score = mr.sc;
                best_act = mr.act;
            }
            if (mr.act.act == A_NONE && mr.sc > best_move_score) {
                best_move_score = mr.sc;
                best_move_only = mr.act;
            }
        }

        // Fast 2-PLY TURN-AWARE EMERGENCY DODGE (max 12 rollouts, only when checkmated or very tight in 1v1!)
        if (can_move && (!any_move_alive || (cf.mode == M_DUEL && best_move_margin < 180.0)) && !out_of_time()) {
            std::sort(move_results.begin(), move_results.end(), [](const ScoredMove& a, const ScoredMove& b) {
                return a.sc > b.sc;
            });
            static constexpr double TURN_ANGS[4] = {-1.92, -1.05, 1.05, 1.92};
            int n_base = imin(int(move_results.size()), 3);
            bool found_2p = false;
            double best_2p_sc = best_score;
            Action best_2p_act;
            i64 best_2p_tmx = 0, best_2p_tmy = 0;
            bool best_2p_alive = false;
            double best_2p_mrg = -9999.0;
            for (int i = 0; i < n_base && !out_of_time(); ++i) {
                const Action& ba = move_results[i].act;
                if (ba.act != A_NONE || (!ba.mx && !ba.my)) continue;
                for (double ang : TURN_ANGS) {
                    if (out_of_time()) break;
                    i64 tmx, tmy;
                    rotate_vec(ba.mx, ba.my, ang, tmx, tmy);
                    bool alive2 = false;
                    double mrg2 = 99999.0;
                    double sc2 = eval_rollout(base_now, o, ba, ctx, false, false, -1, 0, 0,
                                              &alive2, nullptr, nullptr, &mrg2, nullptr, nullptr,
                                              2, tmx, tmy) - 500.0;
                    if (sc2 > best_2p_sc) {
                        found_2p = true;
                        best_2p_sc = sc2;
                        best_2p_act = ba;
                        best_2p_tmx = tmx; best_2p_tmy = tmy;
                        best_2p_alive = alive2;
                        best_2p_mrg = mrg2;
                    }
                }
            }
            if (found_2p) {
                if (best_2p_alive && any_enemy_return_dart_near && !out_of_time()) {
                    best_2p_sc -= return_steer_penalty(base_now, best_2p_act, horizon, true, any_enemy_return_dash_near,
                                                       2, best_2p_tmx, best_2p_tmy);
                }
                if (best_2p_alive) {
                    any_move_alive = true;
                    if (best_2p_mrg > best_move_margin) best_move_margin = best_2p_mrg;
                }
                if (best_2p_sc > best_score) {
                    best_score = best_2p_sc;
                    best_act = best_2p_act;
                }
                if (best_2p_sc > best_move_score) {
                    best_move_score = best_2p_sc;
                    best_move_only = best_2p_act;
                }
            }
        }

        // Dash-cancel into MELEE (with exact wall-checked 2-step slide + pit safety + require hit + anti-whiff!)
        if (can_dash_melee) {
            i64 my_x2 = me.x, my_y2 = me.y;
            i64 svx = me.vx, svy = me.vy;
            bool cancel_pit_risk = false;
            for (int ss = 0; ss < 2; ++ss) {
                i64 dvx = -svx, dvy = -svy;
                cap_len(dvx, dvy, cf.acc);
                svx += dvx; svy += dvy;
                const Map& Lms = map_at(base_now.t + ss);
                move_body(Lms, cf.body_r, my_x2, my_y2, svx, svy);
                if (cell_of_point(cf, Lms, my_x2, my_y2, base_now.t + ss) == C_PIT) cancel_pit_risk = true;
            }
            if (!cancel_pit_risk && any_move_alive) {
                int wc = fallen_at(base_now.t + 2);
                int cgx = cell_index(my_x2), cgy = cell_index(my_y2);
                if (!live_maps[wc]->inside(cgx, cgy) || pit_dist[wc][cgy * nx + cgx] <= 1) {
                    // Too close to pit rim: enemy body-push on cancel can drop us in!
                    // Only block when continuing the dash (A_NONE) is actually alive!
                    cancel_pit_risk = true;
                }
            }
            for (int k = 0; k < gi.n && !cancel_pit_risk; ++k) {
                if (k == gi.seat || is_mate(gi, k) || !base_now.p[k].alive || base_now.p[k].unknown) continue;
                Pos ep2 = predict_enemy_pos_2steps(base_now, k);
                i64 d_now = dist_mm(my_x2, my_y2, base_now.p[k].x, base_now.p[k].y);
                i64 d_pred = dist_mm(my_x2, my_y2, ep2.x, ep2.y);

                if (md.st == D_HAND) {
                    if (o.p[k].vis && o.p[k].st == S_DASH && dist_mm(me.x, me.y, o.p[k].x, o.p[k].y) > 2200) continue;
                    if (imin(d_now, d_pred) <= cf.slash_reach + 150) {
                        i64 mx_mid = (base_now.p[k].x + ep2.x) / 2;
                        i64 my_mid = (base_now.p[k].y + ep2.y) / 2;
                        i64 ax[3] = {mx_mid - my_x2, ep2.x - my_x2, base_now.p[k].x - my_x2};
                        i64 ay[3] = {my_mid - my_y2, ep2.y - my_y2, base_now.p[k].y - my_y2};
                        for (int m = 0; m < 3; ++m) {
                            Action a; a.act = A_MELEE;
                            if (!scale_to(ax[m], ay[m], 1000, a.ax, a.ay)) continue;
                            bool alive = false; int kg = 0;
                            double sc = eval_rollout(base_now, o, a, ctx, false, false, -1, 0, 0, &alive, nullptr, &kg);
                            sc -= return_steer_penalty(base_now, a, horizon, any_enemy_return_dart_near, any_enemy_return_dash_near);
                            if (alive && kg > 0 && sc > best_score) { best_score = sc; best_act = a; }
                        }
                    }
                } else {
                    if (o.p[k].vis && o.p[k].st == S_DASH && dist_mm(me.x, me.y, o.p[k].x, o.p[k].y) > 2000) continue;
                    bool kprot = (base_now.p[k].st == S_STUN) || (base_now.p[k].st == S_FREE && base_now.p[k].timer > 0);
                    if (!kprot && d_now <= cf.kick_reach + 80 && d_pred <= cf.kick_reach + 80) {
                        Action a; a.act = A_MELEE;
                        if (scale_to((ep2.x + base_now.p[k].x) / 2 - my_x2, (ep2.y + base_now.p[k].y) / 2 - my_y2, 1000, a.ax, a.ay)) {
                            bool alive = false; int nk = 0;
                            double sc = eval_rollout(base_now, o, a, ctx, false, false, -1, 0, 0,
                                                     &alive, nullptr, nullptr, nullptr, nullptr, &nk);
                            sc -= return_steer_penalty(base_now, a, horizon, any_enemy_return_dart_near, any_enemy_return_dash_near);
                            if (alive && nk > 0 && sc > best_score) { best_score = sc; best_act = a; }
                        }
                    }
                }
            }
        }

        // Active FREE actions
        if ((can_act_free || can_cancel_recall) && !out_of_time()) {
            // 2. MELEE: Slash (anti-whiff dash-extrapolation guard!), Block, Kick
            if (md.st == D_HAND) {
                for (int k = 0; k < gi.n; ++k) {
                    if (k == gi.seat || is_mate(gi, k) || !base_now.p[k].alive || base_now.p[k].unknown) continue;
                    // ANTI-WHIFF GUARD: if enemy was S_DASH at t_obs, they could have dash-canceled 1.5m earlier!
                    // Don't gamble 6-step S_SLASHED whiff if their observed pos is far (> 2.2m); let A_THROW sweep their dash line!
                    if (o.p[k].vis && o.p[k].st == S_DASH &&
                        dist_mm(me.x, me.y, o.p[k].x, o.p[k].y) > 2200) continue;

                    Pos ep2 = predict_enemy_pos_2steps(base_now, k);
                    i64 d0 = dist_mm(me.x, me.y, base_now.p[k].x, base_now.p[k].y);
                    i64 d2 = dist_mm(me.x, me.y, ep2.x, ep2.y);
                    bool e_locked = (base_now.p[k].st != S_FREE && base_now.p[k].timer >= 2);
                    // Require high certainty (both d0 and d2 inside reach, or enemy locked inside reach)
                    if ((d0 <= cf.slash_reach + 100 && d2 <= cf.slash_reach + 100) ||
                        (e_locked && d2 <= cf.slash_reach)) {
                        i64 midx = (base_now.p[k].x + ep2.x) / 2;
                        i64 midy = (base_now.p[k].y + ep2.y) / 2;
                        i64 tx[3] = {midx, ep2.x, base_now.p[k].x};
                        i64 ty[3] = {midy, ep2.y, base_now.p[k].y};
                        for (int m = 0; m < 3; ++m) {
                            Action a; a.act = A_MELEE;
                            if (!scale_to(tx[m] - me.x, ty[m] - me.y, 1000, a.ax, a.ay)) continue;
                            if (cf.mode == M_TEAM) {
                                bool clips_mate = false;
                                for (int q = 0; q < gi.n; ++q) {
                                    if (q == gi.seat || !is_mate(gi, q) || !base_now.p[q].alive) continue;
                                    i64 qdx = base_now.p[q].x - me.x, qdy = base_now.p[q].y - me.y;
                                    i64 qd = ilen(qdx, qdy);
                                    if (qd <= cf.slash_reach + 320 && (qd < 100 || (qdx * a.ax + qdy * a.ay) > 250 * qd)) {
                                        clips_mate = true; break;
                                    }
                                }
                                if (clips_mate) continue;
                            }
                            bool alive = false; int kg = 0;
                            double sc = eval_rollout(base_now, o, a, ctx, false, false, -1, 0, 0, &alive, nullptr, &kg);
                            sc -= return_steer_penalty(base_now, a, horizon, any_enemy_return_dart_near, any_enemy_return_dash_near);
                            if (alive && kg > 0) {
                                if (d0 <= cf.slash_reach + 50 && d2 <= cf.slash_reach + 50) {
                                    sc += (m == 0 ? 30000.0 : 22000.0);
                                }
                                if (sc > best_score) { best_score = sc; best_act = a; }
                            }
                        }
                    }
                }

                // Defensive & Tempo PARRY / BLOCK (BLOCK=1)
                if (cf.block) {
                    Game g1 = base_now;
                    Action acts1[MAXP];
                    for (int k = 0; k < gi.n; ++k) {
                        if (k == gi.seat) { acts1[k].act = A_NONE; }
                        else acts1[k] = predict_player_move(g1, k, false);
                    }
                    fast_step(g1, acts1);
                    if (g1.p[gi.seat].alive) {
                        Game g2 = g1;
                        Action acts2[MAXP];
                        for (int k = 0; k < gi.n; ++k) {
                            if (k == gi.seat) { acts2[k].act = A_NONE; }
                            else acts2[k] = predict_player_move(g2, k, false);
                        }
                        fast_step(g2, acts2);

                        for (int k = 0; k < gi.n; ++k) {
                            if (k == gi.seat || !dart_flying(g1.d[k].st)) continue;
                            i64 d1 = dist_mm(g1.p[gi.seat].x, g1.p[gi.seat].y, g1.d[k].x, g1.d[k].y);
                            if (d1 <= cf.slash_reach + 100) {
                                bool dart_threatens = (!g2.p[gi.seat].alive) ||
                                    (dist_mm(g1.p[gi.seat].x, g1.p[gi.seat].y, g2.d[k].x, g2.d[k].y) <= cf.body_r + cf.dart_r + 450);
                                bool safe_tempo_parry = (alive_enemies == 1 && g1.d[k].st == D_OUT &&
                                                         dist_mm(me.x, me.y, base_now.p[k].x, base_now.p[k].y) > 2900);
                                if (!any_move_alive || best_move_margin < 240.0 || dart_threatens || safe_tempo_parry) {
                                    Action a; a.act = A_MELEE;
                                    if (!scale_to(g1.d[k].x - g1.p[gi.seat].x, g1.d[k].y - g1.p[gi.seat].y, 1000, a.ax, a.ay)) {
                                        a.ax = 1000; a.ay = 0;
                                    }
                                    EvalContext bctx = ctx;
                                    bctx.horizon = imax(ctx.horizon, 9);
                                    bool alive = false, blocked = false;
                                    double sc = eval_rollout(base_now, o, a, bctx, true, false, -1, 0, 0, &alive, &blocked);
                                    if (alive && blocked) {
                                        if (!any_move_alive) sc += 120000.0;
                                        else if (safe_tempo_parry) sc += 6000.0;
                                    }
                                    if (sc > best_score) { best_score = sc; best_act = a; }
                                }
                            }
                        }
                    }
                }
            } else {
                // Empty-handed KICK (with anti-whiff dash-extrapolation guard + require hit!)
                for (int k = 0; k < gi.n; ++k) {
                    if (k == gi.seat || is_mate(gi, k) || !base_now.p[k].alive || base_now.p[k].unknown) continue;
                    if (o.p[k].vis && o.p[k].st == S_DASH && dist_mm(me.x, me.y, o.p[k].x, o.p[k].y) > 2000) continue;
                    bool kprot = (base_now.p[k].st == S_STUN) || (base_now.p[k].st == S_FREE && base_now.p[k].timer > 0);
                    if (kprot) continue;
                    Pos ep2 = predict_enemy_pos_2steps(base_now, k);
                    i64 d0 = dist_mm(me.x, me.y, base_now.p[k].x, base_now.p[k].y);
                    i64 d2 = dist_mm(me.x, me.y, ep2.x, ep2.y);
                    if (d0 <= cf.kick_reach + 100 && d2 <= cf.kick_reach + 50) {
                        Action a; a.act = A_MELEE;
                        i64 ax = (ep2.x + base_now.p[k].x) / 2 - me.x;
                        i64 ay = (ep2.y + base_now.p[k].y) / 2 - me.y;
                        if (scale_to(ax, ay, 1000, a.ax, a.ay)) {
                            bool alive = false; int nk = 0;
                            double sc = eval_rollout(base_now, o, a, ctx, false, false, -1, 0, 0,
                                                     &alive, nullptr, nullptr, nullptr, nullptr, &nk);
                            sc -= return_steer_penalty(base_now, a, horizon, any_enemy_return_dart_near, any_enemy_return_dash_near);
                            if (alive && nk > 0 && sc > best_score) { best_score = sc; best_act = a; }
                        }
                    }
                }
            }

            // 3. REACTION-TIME SCALED PREDICTIVE THROW + DODGE-AND-COUNTER-THROW
            if (md.st == D_HAND && !out_of_time()) {
                std::vector<std::pair<int, std::vector<EnemyHyp>>> all_hyps;
                for (int i = 1; i < gi.n; ++i) {
                    int k = (gi.seat + i) % gi.n;
                    if (is_mate(gi, k) || !base_now.p[k].alive || base_now.p[k].unknown) continue;
                    if (dist_mm(me.x, me.y, base_now.p[k].x, base_now.p[k].y) <= cf.range + 900) {
                        auto h = build_enemy_hypotheses(base_now, k, 13);
                        if (!h.empty()) all_hyps.push_back({k, std::move(h)});
                    }
                }

                if (!all_hyps.empty()) {
                    std::vector<Pos> throw_dirs;
                    throw_dirs.reserve(48);
                    auto add_dir = [&](i64 ax, i64 ay) {
                        i64 ux, uy;
                        if (!scale_to(ax, ay, 1000, ux, uy)) return;
                        for (const auto& p : throw_dirs) {
                            if (p.x * ux + p.y * uy > 998600) return;
                        }
                        throw_dirs.push_back({ux, uy});
                    };

                    for (const auto& eh : all_hyps) {
                        int e = eh.first;
                        add_dir(base_now.p[e].x - me.x, base_now.p[e].y - me.y);
                        // Also add observed pos if enemy was S_DASH at t_obs (sweeps early dash-cancel!)
                        if (o.p[e].vis && o.p[e].st == S_DASH) {
                            add_dir(o.p[e].x - me.x, o.p[e].y - me.y);
                        }
                        for (const auto& H : eh.second) {
                            i64 ax, ay;
                            if (compute_intercept_dir(base_now, H, ax, ay)) add_dir(ax, ay);
                        }
                    }

                    if (!any_move_alive && cf.clash) {
                        for (int k = 0; k < gi.n; ++k) {
                            if (k == gi.seat || !dart_flying(base_now.d[k].st)) continue;
                            add_dir(base_now.d[k].x - me.x, base_now.d[k].y - me.y);
                        }
                    }

                    struct RankedThrow {
                        i64 ax, ay;
                        ThrowEval ev;
                        double pre_score;
                    };
                    std::vector<RankedThrow> ranked;
                    ranked.reserve(throw_dirs.size());

                    int other_armed_close = 0;
                    for (int k = 0; k < gi.n; ++k) {
                        if (k == gi.seat || is_mate(gi, k) || !base_now.p[k].alive || base_now.p[k].unknown) continue;
                        if (is_effectively_armed(base_now, k) &&
                            dist_mm(me.x, me.y, base_now.p[k].x, base_now.p[k].y) < 5500) {
                            ++other_armed_close;
                        }
                    }

                    bool in_enemy_return_cone = false;
                    for (int k = 0; k < gi.n; ++k) {
                        if (k == gi.seat || is_mate(gi, k) || !base_now.p[k].alive || base_now.p[k].unknown) continue;
                        const Dart& ED = base_now.d[k];
                        if (ED.st == D_BACK || ED.st == D_CALL) {
                            if (seg_origin_dist(ED.x - me.x, ED.y - me.y, base_now.p[k].x - me.x, base_now.p[k].y - me.y) < 2000.0) {
                                in_enemy_return_cone = true;
                            }
                        }
                    }

                    // REACTION-TIME SCALED DISARM COST (sharp in 1v1, disciplined against 3rd-party in FFA!)
                    auto score_throw = [&](const ThrowEval& tev) -> double {
                        if (tev.hits_mate) return -1e15;
                        bool multi_ffa = (cf.mode == M_FFA && alive_enemies >= 2);
                        bool tgt_armed = (tev.best_target >= 0) &&
                                         (multi_ffa ? is_effectively_armed(base_now, tev.best_target)
                                                    : is_throw_threat_armed(base_now, tev.best_target));
                        double extra_disarm_cost = 0.0;
                        if (tev.min_free_steps <= 1) {
                            // Unreactable or locked target -> lethal snipe!
                            extra_disarm_cost = tgt_armed ? 16000.0 : 7500.0;
                        } else if (tev.min_free_steps == 2) {
                            // Tight range (~4.5m) -> solid discipline
                            extra_disarm_cost = tgt_armed ? 24000.0 : 12000.0;
                        } else {
                            // Dodgeable long range (>5m) -> high discipline so we don't feed smart weavers!
                            extra_disarm_cost = tgt_armed ? 34000.0 : 19000.0;
                        }
                        if (cf.mode == M_FFA && other_armed_close >= 2) extra_disarm_cost += 11000.0;
                        if (in_enemy_return_cone) extra_disarm_cost += 18000.0;

                        double kill_val = (cf.mode == M_FFA ? 98000.0 : 108000.0);
                        double ps = tev.multi_hit * kill_val - extra_disarm_cost;

                        if (tev.wall_drop) ps -= 18000.0 + double(tev.drop_dist) * 2.4;
                        if (tev.min_hit_step <= 5) ps += 13000.0;
                        else if (tev.min_hit_step == 6) ps += 6000.0;
                        return ps;
                    };

                    for (const auto& dir : throw_dirs) {
                        ThrowEval tev = evaluate_throw_dir(base_now, dir.x, dir.y, best_move_only.mx, best_move_only.my, all_hyps);
                        if (tev.hits_mate) continue;
                        if (tev.hit_prob < 0.25 && any_move_alive) continue;
                        ranked.push_back({dir.x, dir.y, tev, score_throw(tev)});
                    }

                    std::sort(ranked.begin(), ranked.end(), [](const RankedThrow& a, const RankedThrow& b) {
                        return a.pre_score > b.pre_score;
                    });
                    if (!ranked.empty() && !out_of_time()) {
                        int ref_n = imin(int(ranked.size()), 2);
                        std::vector<RankedThrow> extra;
                        static constexpr double OFF[4] = {-0.13, -0.065, 0.065, 0.13};
                        for (int i = 0; i < ref_n; ++i) {
                            for (double ang : OFF) {
                                i64 rx, ry;
                                rotate_vec(ranked[i].ax, ranked[i].ay, ang, rx, ry);
                                ThrowEval tev = evaluate_throw_dir(base_now, rx, ry, best_move_only.mx, best_move_only.my, all_hyps);
                                if (tev.hits_mate || (tev.hit_prob < 0.25 && any_move_alive)) continue;
                                extra.push_back({rx, ry, tev, score_throw(tev)});
                            }
                        }
                        for (auto& rt : extra) ranked.push_back(rt);
                        std::sort(ranked.begin(), ranked.end(), [](const RankedThrow& a, const RankedThrow& b) {
                            return a.pre_score > b.pre_score;
                        });
                    }

                    int max_verify = imin(int(ranked.size()), 3);
                    for (int i = 0; i < max_verify && !out_of_time(); ++i) {
                        if (ranked[i].pre_score < -2000.0 && any_move_alive) continue;
                        i64 perp_l_x = -ranked[i].ay, perp_l_y = ranked[i].ax;
                        i64 perp_r_x = ranked[i].ay, perp_r_y = -ranked[i].ax;
                        Pos move_opts[3] = {
                            {best_move_only.mx, best_move_only.my},
                            {perp_l_x, perp_l_y},
                            {perp_r_x, perp_r_y}
                        };
                        int nm = (i < 2) ? 3 : 1;
                        for (int mi = 0; mi < nm && !out_of_time(); ++mi) {
                            Action a;
                            a.act = A_THROW;
                            a.ax = ranked[i].ax;
                            a.ay = ranked[i].ay;
                            a.mx = move_opts[mi].x;
                            a.my = move_opts[mi].y;
                            bool alive = false;
                            int kg = 0;
                            double roll_sc = eval_rollout(base_now, o, a, ctx, false, false, -1, 0, 0, &alive, nullptr, &kg);
                            if (!alive) continue;
                            roll_sc -= return_steer_penalty(base_now, a, horizon, any_enemy_return_dart_near, any_enemy_return_dash_near);

                            double adjusted = roll_sc;
                            if (kg > 0) {
                                adjusted -= double(kg) * (cf.mode == M_FFA ? 95000.0 : 120000.0);
                                if (cf.mode == M_DUEL && alive_enemies == 1) {
                                    adjusted -= 300000.0;
                                    adjusted += ranked[i].ev.hit_prob * 110000.0;
                                }
                            }
                            adjusted += ranked[i].pre_score;

                            if (adjusted > best_score) {
                                best_score = adjusted;
                                best_act = a;
                            }
                        }
                    }
                }
            }

            // 4. DASH (with full return-dart steering verification!)
            if (me.cd == 0 && !out_of_time()) {
                bool can_curve_kill = false;
                // Only curve-dash when target is NOT armed (never dash into an armed enemy's throw!)
                if (alive_enemies == 1 && (md.st == D_BACK || md.st == D_CALL) &&
                    target_e >= 0 && !base_now.p[target_e].unknown && !is_effectively_armed(base_now, target_e)) {
                    double d_line = seg_origin_dist(md.x - base_now.p[target_e].x, md.y - base_now.p[target_e].y,
                                                    me.x - base_now.p[target_e].x, me.y - base_now.p[target_e].y);
                    if (d_line < 2400.0) can_curve_kill = true;
                }

                bool need_dash_search = (!any_move_alive) || (best_move_margin < 280.0) || am_stranded ||
                                        (md.st == D_GROUND && !my_dart_guarded && dist_mm(me.x, me.y, md.x, md.y) > 2300 && dist_mm(me.x, me.y, md.x, md.y) < 4200) ||
                                        (!have_tgt_wp && target_e >= 0) || can_curve_kill;

                int mgx = cell_index(me.x), mgy = cell_index(me.y);
                if (Lm_now.inside(mgx, mgy)) {
                    i64 fs = cell_fall[mgy * nx + mgx];
                    if (fs >= 0 && fs - o.t <= 35) need_dash_search = true;
                }

                if (need_dash_search) {
                    std::vector<Pos> dash_dirs;
                    int rot8 = int((o.t + gi.seat) & 7);
                    for (int i = 0; i < 8; ++i) {
                        int idx = ((i + rot8) & 7) * 2;
                        dash_dirs.push_back({DIR16_X[idx], DIR16_Y[idx]});
                    }
                    if (!any_move_alive || am_stranded) {
                        for (int i = 0; i < 8; ++i) {
                            int idx = (((i + rot8) & 7) * 2 + 1) & 15;
                            dash_dirs.push_back({DIR16_X[idx], DIR16_Y[idx]});
                        }
                    }
                    if (md.st == D_GROUND && !my_dart_guarded && (cf.mode == M_FFA || !any_enemy_return_dart_near)) {
                        i64 ux, uy;
                        if (scale_to(md.x - me.x, md.y - me.y, 1000, ux, uy)) dash_dirs.push_back({ux, uy});
                    }
                    if (can_curve_kill && target_e >= 0 && !base_now.p[target_e].unknown) {
                        // Explicit curve-sweep dash vectors: pull returning dart through enemy's future position!
                        i64 ex = base_now.p[target_e].x + base_now.p[target_e].vx * 4;
                        i64 ey = base_now.p[target_e].y + base_now.p[target_e].vy * 4;
                        i64 gx = ex + (ex - md.x), gy = ey + (ey - md.y);
                        i64 ux, uy;
                        if (scale_to(gx - me.x, gy - me.y, 1000, ux, uy)) {
                            dash_dirs.push_back({ux, uy});
                            i64 rx, ry;
                            rotate_vec(ux, uy, 0.32, rx, ry); dash_dirs.push_back({rx, ry});
                            rotate_vec(ux, uy, -0.32, rx, ry); dash_dirs.push_back({rx, ry});
                        }
                    }
                    {
                        i64 ux, uy;
                        if (scale_to(core_cx - me.x, core_cy - me.y, 1000, ux, uy)) dash_dirs.push_back({ux, uy});
                    }

                    EvalContext dctx = ctx;
                    dctx.horizon = imax(ctx.horizon, 10);
                    for (const auto& dd : dash_dirs) {
                        if (out_of_time()) break;
                        Action a;
                        a.act = A_DASH;
                        a.ax = dd.x; a.ay = dd.y;
                        bool alive = false;
                        int kg = 0;
                        double sc = eval_rollout(base_now, o, a, dctx, false, false, -1, 0, 0, &alive, nullptr, &kg);
                        if (alive) sc -= return_steer_penalty(base_now, a, dctx.horizon, any_enemy_return_dart_near, any_enemy_return_dash_near);
                        if (can_curve_kill && kg > 0) sc -= 20000.0;
                        if (sc > best_score) {
                            best_score = sc;
                            best_act = a;
                        }
                    }
                }

                // 4b. SAFE DASH-SLASH & PIT-DASH-KICK Initiation
                if (cf.dash_slash && !out_of_time()) {
                    for (int k = 0; k < gi.n; ++k) {
                        if (k == gi.seat || is_mate(gi, k) || !base_now.p[k].alive || base_now.p[k].unknown) continue;
                        i64 d_now = dist_mm(me.x, me.y, base_now.p[k].x, base_now.p[k].y);
                        if (d_now < 1400 || d_now > 4300) continue;
                        if (wall_between(Lm_now, me.x, me.y, base_now.p[k].x, base_now.p[k].y)) continue;

                        if (md.st == D_HAND) {
                            bool e_armed_now = is_effectively_armed(base_now, k);
                            for (int cancel_s : {3, 4, 5}) {
                                if (out_of_time()) break;
                                int hit_s = cancel_s + int(cf.slash_pre) - 1;
                                bool e_vuln = (!e_armed_now) || (base_now.p[k].st != S_FREE && base_now.p[k].timer >= hit_s);
                                if (!e_vuln && (d_now > 3000 || cancel_s >= 4 || (cf.mode == M_FFA && alive_enemies >= 2))) continue;
                                i64 ex = base_now.p[k].x + base_now.p[k].vx * hit_s;
                                i64 ey = base_now.p[k].y + base_now.p[k].vy * hit_s;
                                i64 ux, uy;
                                if (!scale_to(ex - me.x, ey - me.y, 1000, ux, uy)) continue;
                                Action a; a.act = A_DASH; a.ax = ux; a.ay = uy;
                                i64 travel = i64(cancel_s - 2) * cf.dash_v + 750;
                                i64 my_end_x = me.x + rdiv(ux * travel, 1000);
                                i64 my_end_y = me.y + rdiv(uy * travel, 1000);
                                int wend = fallen_at(base_now.t + hit_s);
                                int egx = cell_index(my_end_x), egy = cell_index(my_end_y);
                                if (!live_maps[wend]->inside(egx, egy) || pit_dist[wend][egy * nx + egx] <= 1) continue;
                                EvalContext dsctx = ctx;
                                dsctx.horizon = hit_s + 4;
                                bool alive = false; int kg = 0;
                                double sc = eval_rollout(base_now, o, a, dsctx, false, true, cancel_s, ux, uy, &alive, nullptr, &kg);
                                if (alive && kg > 0) {
                                    sc -= return_steer_penalty(base_now, a, dsctx.horizon, any_enemy_return_dart_near, any_enemy_return_dash_near);
                                    bool hits_stop = dist_mm(my_end_x, my_end_y, base_now.p[k].x, base_now.p[k].y) <= cf.slash_reach;

                                    if (cf.mode == M_DUEL && alive_enemies == 1) sc -= 300000.0;
                                    double rel = e_vuln ? 0.85 : 0.65;
                                    if (hits_stop) rel = std::min(0.95, rel + 0.15);
                                    sc = sc - double(kg) * 100000.0 * (1.0 - rel) - 20000.0;

                                    if (sc > best_score) { best_score = sc; best_act = a; }
                                }
                            }
                        } else {
                            bool kprot = (base_now.p[k].st == S_STUN) || (base_now.p[k].st == S_FREE && base_now.p[k].timer > 0);
                            if (kprot) continue;
                            bool e_armed_now = is_effectively_armed(base_now, k);
                            for (int cancel_s : {3, 4}) {
                                if (out_of_time()) break;
                                int hit_s = cancel_s + int(cf.kick_pre) - 1;
                                // Never dash-kick an armed enemy who wakes up before our kick lands!
                                if (e_armed_now && (base_now.p[k].st == S_FREE || base_now.p[k].timer < hit_s + 1)) continue;
                                i64 ex = base_now.p[k].x + base_now.p[k].vx * hit_s;
                                i64 ey = base_now.p[k].y + base_now.p[k].vy * hit_s;
                                i64 ux, uy;
                                if (!scale_to(ex - me.x, ey - me.y, 1000, ux, uy)) continue;
                                if (!sim_kick_lands_pit(ex - ux, ey - uy, ex, ey, base_now.t + hit_s)) continue;
                                i64 travel = i64(cancel_s - 2) * cf.dash_v + 750;
                                i64 my_end_x = me.x + rdiv(ux * travel, 1000);
                                i64 my_end_y = me.y + rdiv(uy * travel, 1000);
                                if (cf.mode == M_FFA) {
                                    if (cell_of_point(cf, map_at(base_now.t + hit_s), my_end_x, my_end_y, base_now.t + hit_s) == C_PIT) continue;
                                } else {
                                    int wend = fallen_at(base_now.t + hit_s);
                                    int egx = cell_index(my_end_x), egy = cell_index(my_end_y);
                                    if (!live_maps[wend]->inside(egx, egy) || pit_dist[wend][egy * nx + egx] <= 1) continue;
                                }
                                Action a; a.act = A_DASH; a.ax = ux; a.ay = uy;
                                EvalContext dkctx = ctx;
                                dkctx.horizon = hit_s + 4;
                                bool alive = false, pk = false;
                                double sc = eval_rollout(base_now, o, a, dkctx, false, true, cancel_s, ux, uy, &alive, nullptr, nullptr, nullptr, &pk);
                                if (alive && pk) {
                                    sc -= return_steer_penalty(base_now, a, dkctx.horizon, any_enemy_return_dart_near, any_enemy_return_dash_near);
                                    sc -= 30000.0;
                                    if (sc > best_score) { best_score = sc; best_act = a; }
                                }
                            }
                        }
                    }
                }
            }

            // 5. SAFE RECALL
            if (cf.recall && md.st == D_GROUND && can_act_free && !out_of_time()) {
                bool recall_needed = (my_dart_guarded || !my_dart_walkable || my_dart_walk_cost >= 130);
                if (recall_needed && !any_armed_los_close && !any_enemy_too_close_recall) {
                    Action a;
                    a.act = A_RECALL;
                    EvalContext rctx = ctx;
                    rctx.horizon = imax(ctx.horizon, 10);
                    bool alive = false;
                    double sc = eval_rollout(base_now, o, a, rctx, false, false, -1, 0, 0, &alive);
                    if (alive) sc -= return_steer_penalty(base_now, a, rctx.horizon, any_enemy_return_dart_near, any_enemy_return_dash_near);
                    if (sc > best_score) {
                        best_score = sc;
                        best_act = a;
                    }
                }
            }
        }

        if (cf.mode == M_TEAM) {
            best_act.msg = encode_pos_msg(gi.M(), o.me().x, o.me().y);
        } else {
            best_act.msg = 0;
        }

        if (best_act.act == A_NONE && (best_act.mx || best_act.my) &&
            !any_enemy_return_dart_near && best_move_margin >= 500.0) {
            if (best_act.mx * last_move_dx + best_act.my * last_move_dy > 700000) {
                ++same_dir_streak;
            } else {
                same_dir_streak = 0;
            }
            scale_to(best_act.mx, best_act.my, 1000, last_move_dx, last_move_dy);
        } else {
            same_dir_streak = 0;
        }

        if (o.t < MAX_STEPS_HIST) {
            my_a_hist[o.t] = best_act;
        }
        {
            Game g1 = base_now;
            Action acts1[MAXP];
            for (int k = 0; k < gi.n; ++k) {
                if (k == gi.seat) acts1[k] = best_act;
                else acts1[k] = predict_player_move(g1, k, false);
            }
            fast_step(g1, acts1);
            pred_my_dart_next = g1.d[gi.seat];
            has_pred_my_dart = true;
        }

        return best_act;
    }
};

} // namespace

DART_MAIN(Bot)
