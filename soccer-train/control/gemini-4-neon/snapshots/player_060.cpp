// 2v2 Soccer AI - Version 8 (Hold/Carry cd==0 Optionality, Tick-0 Opp-Shot Body Block,
// Expanded Cross-Box Marking & Goal-Side Recovery, Rebound Crashing, Variable-Speed Shots & High-Tempo Kickoff)
#include "soccer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

using soccer::Action;
using soccer::Config;
using soccer::Game;
using soccer::i64;
using soccer::isqrt;
using soccer::tdiv;
using soccer::Wall;
using soccer::wall_collide;

constexpr int MAX_SIM = 80;
constexpr double PI = 3.14159265358979323846;

struct PState {
    i64 x = 0, y = 0, vx = 0, vy = 0, cd = 0;
};

struct BallState {
    i64 x = 0, y = 0, vx = 0, vy = 0;
};

inline double dist2d(double x1, double y1, double x2, double y2) {
    return std::hypot(x1 - x2, y1 - y2);
}

inline i64 dist2_i64(i64 x1, i64 y1, i64 x2, i64 y2) {
    i64 dx = x1 - x2, dy = y1 - y2;
    return dx * dx + dy * dy;
}

inline double clampd(double v, double lo, double hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline i64 clampi(i64 v, i64 lo, i64 hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline void make_acc(double dx, double dy, i64 acc_max, i64& ax, i64& ay) {
    double len = std::hypot(dx, dy);
    if (len < 1e-6) {
        ax = ay = 0;
        return;
    }
    double scale = len > double(acc_max) ? (double(acc_max) / len) : 1.0;
    ax = std::llround(dx * scale);
    ay = std::llround(dy * scale);
    while (ax * ax + ay * ay > acc_max * acc_max) {
        if (std::abs(ax) >= std::abs(ay)) ax += (ax > 0 ? -1 : 1);
        else ay += (ay > 0 ? -1 : 1);
    }
}

inline void make_full_acc(double dx, double dy, i64 acc_max, i64& ax, i64& ay) {
    double len = std::hypot(dx, dy);
    if (len < 1e-6) {
        ax = ay = 0;
        return;
    }
    ax = std::llround(dx / len * double(acc_max));
    ay = std::llround(dy / len * double(acc_max));
    while (ax * ax + ay * ay > acc_max * acc_max) {
        if (std::abs(ax) >= std::abs(ay)) ax += (ax > 0 ? -1 : 1);
        else ay += (ay > 0 ? -1 : 1);
    }
}

inline void make_kick(double dx, double dy, i64 speed, i64 kick_max, i64& kx, i64& ky) {
    if (speed > kick_max) speed = kick_max;
    double len = std::hypot(dx, dy);
    if (len < 1e-6 || speed <= 0) {
        kx = ky = 0;
        return;
    }
    kx = std::llround(dx / len * double(speed));
    ky = std::llround(dy / len * double(speed));
    while (kx * kx + ky * ky > kick_max * kick_max) {
        if (std::abs(kx) >= std::abs(ky)) kx += (kx > 0 ? -1 : 1);
        else ky += (ky > 0 ? -1 : 1);
    }
    if (kx == 0 && ky == 0) kx = (dx >= 0 ? 1 : -1);
}

struct Kinematics {
    Config cfg;
    Wall walls[8];
    int nwalls = 0;
    i64 gy0 = 3000, gy1 = 5000;

    i64 R_exact[MAX_SIM + 1] = {};
    double R_own[MAX_SIM + 1] = {};
    double R_opp[MAX_SIM + 1] = {};
    double stop_v_for_dist[4001] = {};

    void init(const Config& c) {
        cfg = c;
        nwalls = soccer::make_walls(cfg, walls);
        gy0 = cfg.gy0();
        gy1 = cfg.gy1();

        i64 rv = 0, rp = 0;
        R_exact[0] = 0;
        R_own[0] = 0;
        R_opp[0] = 0;
        for (int t = 1; t <= MAX_SIM; ++t) {
            rv += cfg.acc_max;
            rp += rv;
            rv = tdiv(rv * cfg.pf_n, cfg.pf_d);
            R_exact[t] = rp;
            R_own[t] = double(rp) * 0.985;
            R_opp[t] = double(rp) + 12.0;
        }

        std::vector<int> stop_after(420, 0);
        for (int v0 = 1; v0 < 420; ++v0) {
            i64 v = v0;
            i64 d = 0;
            while (v > 0) {
                i64 mv = std::max<i64>(0, v - cfg.acc_max);
                d += mv;
                v = tdiv(mv * cfg.pf_n, cfg.pf_d);
            }
            stop_after[v0] = int(d);
        }
        std::vector<int> total_stop(420, 0);
        for (int vm = 1; vm < 420; ++vm) {
            i64 v_next = tdiv(i64(vm) * cfg.pf_n, cfg.pf_d);
            total_stop[vm] = vm + stop_after[int(v_next)];
        }
        int cur_v = 0;
        for (int d = 0; d <= 4000; ++d) {
            while (cur_v + 1 < 400 && total_stop[cur_v + 1] <= d) ++cur_v;
            stop_v_for_dist[d] = double(cur_v);
        }
    }

    int predict_ball_fast(i64 bx, i64 by, i64 bvx, i64 bvy, int max_steps,
                          BallState* traj, int& out_len, int& bounces) const {
        traj[0] = {bx, by, bvx, bvy};
        out_len = 0;
        bounces = 0;
        i64 x = bx, y = by, vx = bvx, vy = bvy;
        for (int k = 1; k <= max_steps; ++k) {
            x += vx;
            y += vy;
            if (gy0 <= y && y <= gy1 && (x < 0 || x > cfg.w)) {
                traj[k] = {x, y, 0, 0};
                out_len = k;
                return x > cfg.w ? 1 : -1;
            }
            unsigned hit = wall_collide(walls, nwalls, gy0, gy1, true, cfg.rb, cfg.e_wall_n, cfg.e_wall_d, x, y, vx, vy);
            if (hit) ++bounces;
            vx = tdiv(vx * cfg.bf_n, cfg.bf_d);
            vy = tdiv(vy * cfg.bf_n, cfg.bf_d);
            traj[k] = {x, y, vx, vy};
            out_len = k;
            if (vx == 0 && vy == 0) break;
        }
        return 0;
    }

    void compute_drift(const PState& p, int max_steps, i64* dx, i64* dy) const {
        i64 x = p.x, y = p.y, vx = p.vx, vy = p.vy;
        dx[0] = x;
        dy[0] = y;
        for (int k = 1; k <= max_steps; ++k) {
            x += vx;
            y += vy;
            if (x < cfg.chamfer + cfg.rp + 10 || x > cfg.w - cfg.chamfer - cfg.rp - 10 ||
                y < cfg.chamfer + cfg.rp + 10 || y > cfg.h - cfg.chamfer - cfg.rp - 10) {
                wall_collide(walls, nwalls, gy0, gy1, false, cfg.rp, 0, 1, x, y, vx, vy);
            }
            vx = tdiv(vx * cfg.pf_n, cfg.pf_d);
            vy = tdiv(vy * cfg.pf_n, cfg.pf_d);
            dx[k] = x;
            dy[k] = y;
        }
    }

    void step_player_const_acc(const PState& p, i64 ax, i64 ay, int steps, PState& out) const {
        i64 cx = ax, cy = ay;
        soccer::clamp_len(cx, cy, cfg.acc_max);
        i64 x = p.x, y = p.y, vx = p.vx, vy = p.vy;
        for (int k = 0; k < steps; ++k) {
            vx += cx; vy += cy;
            x += vx; y += vy;
            if (x < cfg.chamfer + cfg.rp + 10 || x > cfg.w - cfg.chamfer - cfg.rp - 10 ||
                y < cfg.chamfer + cfg.rp + 10 || y > cfg.h - cfg.chamfer - cfg.rp - 10) {
                wall_collide(walls, nwalls, gy0, gy1, false, cfg.rp, 0, 1, x, y, vx, vy);
            }
            vx = tdiv(vx * cfg.pf_n, cfg.pf_d);
            vy = tdiv(vy * cfg.pf_n, cfg.pf_d);
        }
        out = {x, y, vx, vy, std::max<i64>(0, p.cd - steps)};
    }

    void steer_intercept(const PState& p, double tx, double ty, int T, i64& ax, i64& ay) const {
        if (T <= 0) {
            make_full_acc(tx - double(p.x), ty - double(p.y), cfg.acc_max, ax, ay);
            return;
        }
        i64 x = p.x, y = p.y, vx = p.vx, vy = p.vy;
        int steps = std::min(T, MAX_SIM);
        for (int k = 0; k < steps; ++k) {
            x += vx;
            y += vy;
            vx = tdiv(vx * cfg.pf_n, cfg.pf_d);
            vy = tdiv(vy * cfg.pf_n, cfg.pf_d);
        }
        double ex = tx - double(x);
        double ey = ty - double(y);
        if (T == 1) {
            make_acc(ex, ey, cfg.acc_max, ax, ay);
        } else {
            make_full_acc(ex, ey, cfg.acc_max, ax, ay);
        }
    }

    void steer_arrive(const PState& p, double tx, double ty, i64& ax, i64& ay) const {
        double ex = tx - double(p.x);
        double ey = ty - double(p.y);
        double d = std::hypot(ex, ey);
        double next_ex = tx - double(p.x + p.vx);
        double next_ey = ty - double(p.y + p.vy);
        double next_d = std::hypot(next_ex, next_ey);
        if (d < 8.0 && std::hypot(double(p.vx), double(p.vy)) <= double(cfg.acc_max)) {
            make_acc(next_ex, next_ey, cfg.acc_max, ax, ay);
            return;
        }
        if (next_d <= double(cfg.acc_max) && d < 65.0) {
            make_acc(next_ex, next_ey, cfg.acc_max, ax, ay);
            return;
        }
        if (d < 1.0) {
            make_acc(-double(p.vx), -double(p.vy), cfg.acc_max, ax, ay);
            return;
        }
        int di = int(clampd(d, 0.0, 4000.0));
        double v_des = (d > 4000.0) ? 391.0 : stop_v_for_dist[di];
        if (d > 1400.0) v_des = 400.0;
        double dvx = (ex / d) * v_des - double(p.vx);
        double dvy = (ey / d) * v_des - double(p.vy);
        make_acc(dvx, dvy, cfg.acc_max, ax, ay);
    }

    void clamp_player_pos(double& x, double& y, double margin = 305.0) const {
        x = clampd(x, margin, double(cfg.w) - margin);
        y = clampd(y, margin, double(cfg.h) - margin);
        double c = double(cfg.chamfer) + margin * 1.42;
        if (x + y < c) {
            double push = (c - (x + y)) * 0.5;
            x += push; y += push;
        }
        if ((double(cfg.w) - x) + y < c) {
            double push = (c - ((double(cfg.w) - x) + y)) * 0.5;
            x -= push; y += push;
        }
        if (x + (double(cfg.h) - y) < c) {
            double push = (c - (x + (double(cfg.h) - y))) * 0.5;
            x += push; y -= push;
        }
        if ((double(cfg.w) - x) + (double(cfg.h) - y) < c) {
            double push = (c - ((double(cfg.w) - x) + (double(cfg.h) - y))) * 0.5;
            x -= push; y -= push;
        }
    }
};

struct InterceptInfo {
    int t_kick = MAX_SIM + 1;
    int t_touch = MAX_SIM + 1;
    i64 kx = 6000, ky = 4000;
    i64 tx = 6000, ty = 4000;
};

struct CanonState {
    i64 t = 0, left = 1200, my_score = 0, opp_score = 0;
    BallState ball;
    PState pl[4];
};

struct ShotEval {
    bool scores_for_us = false;
    bool scores_for_opp = false;
    bool is_hold = false;
    int goal_t = 999;
    int bounces = 0;
    double min_opp_clearance = -1e9;
    double min_opp_pess_clear = -1e9;
    double min_mate_dist = 1e9;
    bool self_hit = false;
    i64 goal_y = 4000;
    int best_my_t = 999;
    int best_my_who = -1;
    int best_opp_t = 999;
    i64 recv_x = 6000, recv_y = 4000;
    double value = -1e18;
    i64 kx = 0, ky = 0;
};

struct KickSearchCache {
    PState base_p1[4];
    i64 base_pdx[4][MAX_SIM + 1];
    i64 base_pdy[4][MAX_SIM + 1];
    i64 opp_dx0[2][MAX_SIM + 1];
    i64 opp_dy0[2][MAX_SIM + 1];
    int drift_max = 46;
};

class BotEngine {
public:
    Kinematics K;
    int last_primary = 0;
    i64 last_my_score = 0, last_opp_score = 0;

    void init(const Config& cfg) {
        K.init(cfg);
    }

    Game build_game(const CanonState& s) const {
        Game g;
        g.cfg = K.cfg;
        g.nwalls = K.nwalls;
        for (int i = 0; i < K.nwalls; ++i) g.walls[i] = K.walls[i];
        g.gy0 = K.gy0;
        g.gy1 = K.gy1;
        g.t = s.t;
        g.score[0] = s.my_score;
        g.score[1] = s.opp_score;
        g.bx = s.ball.x;
        g.by = s.ball.y;
        g.bvx = s.ball.vx;
        g.bvy = s.ball.vy;
        for (int p = 0; p < 4; ++p) {
            g.px[p] = s.pl[p].x;
            g.py[p] = s.pl[p].y;
            g.pvx[p] = s.pl[p].vx;
            g.pvy[p] = s.pl[p].vy;
            g.cd[p] = s.pl[p].cd;
        }
        return g;
    }

    InterceptInfo compute_intercept(const PState& p, const i64* dx, const i64* dy,
                                    const BallState* btraj, int blen, int max_k, bool conservative) const {
        InterceptInfo info;
        const double reach_kick = conservative ? double(K.cfg.kick_reach - 8) : double(K.cfg.kick_reach);
        const double reach_touch = conservative ? double(K.cfg.rp + K.cfg.rb - 10) : double(K.cfg.rp + K.cfg.rb);
        const double* R = conservative ? K.R_own : K.R_opp;

        for (int k = 0; k <= max_k; ++k) {
            const BallState& b = btraj[k <= blen ? k : blen];
            double d = dist2d(double(b.x), double(b.y), double(dx[k]), double(dy[k]));
            if (info.t_touch > MAX_SIM && k >= 1 && d <= R[k] + reach_touch) {
                info.t_touch = k;
                info.tx = b.x;
                info.ty = b.y;
            }
            if (info.t_kick > MAX_SIM && k >= p.cd) {
                double max_r = (k == 0) ? double(K.cfg.kick_reach) : (R[k] + reach_kick);
                if (d <= max_r) {
                    info.t_kick = k;
                    info.kx = b.x;
                    info.ky = b.y;
                }
            }
            if (info.t_kick <= MAX_SIM && info.t_touch <= MAX_SIM) break;
        }
        return info;
    }

    void predict_opp_acc(const CanonState& s, int opp_idx, i64& ax, i64& ay) const {
        const PState& op = s.pl[opp_idx];
        const PState& other = s.pl[opp_idx ^ 1];
        double d_me = dist2d(double(op.x), double(op.y), double(s.ball.x), double(s.ball.y));
        double d_ot = dist2d(double(other.x), double(other.y), double(s.ball.x), double(s.ball.y));
        if (d_me <= d_ot) {
            make_full_acc(double(s.ball.x + s.ball.vx - op.x), double(s.ball.y + s.ball.vy - op.y), K.cfg.acc_max, ax, ay);
        } else {
            double gy = clampd(double(s.ball.y), 3200.0, 4800.0);
            make_acc(11200.0 - double(op.x) - double(op.vx), gy - double(op.y) - double(op.vy), K.cfg.acc_max, ax, ay);
        }
    }

    double shot_threat_from(double sx, double sy, const PState& o2, const PState& o3) const {
        double dx_goal = double(K.cfg.w) - sx;
        if (dx_goal < 100.0) return 3500.0;
        double best = -1e9;

        auto eval_ray = [&](double gx, double gy, double time_pen_extra) {
            double vx = gx - sx, vy = gy - sy;
            double dist_g = std::hypot(vx, vy);
            double arg = 1.0 - dist_g * 0.03 / 800.0;
            if (arg <= 0.06) return;
            double tg = std::log(arg) / std::log(0.97);
            if (tg > 26.0) return;
            double min_clear = 1e9;
            for (const PState* op : {&o2, &o3}) {
                double tproj = ((double(op->x) - sx) * vx + (double(op->y) - sy) * vy) / (vx * vx + vy * vy);
                if (tproj < 0.0 || tproj > 1.0) continue;
                double px = sx + tproj * vx, py = sy + tproj * vy;
                if (py < 150.0) py = 150.0 + (150.0 - py) * 0.8;
                else if (py > 7850.0) py = 7850.0 - (py - 7850.0) * 0.8;
                double tb = tg * tproj;
                int ti = std::max(0, std::min(MAX_SIM, int(std::round(tb))));
                double perp = std::hypot(double(op->x) - px, double(op->y) - py);
                double clear = perp - (K.R_opp[std::max(0, ti - 1)] + 455.0);
                if (clear < min_clear) min_clear = clear;
            }
            double sc = min_clear - tg * 28.0 - time_pen_extra;
            if (sc > best) best = sc;
        };

        static const double targets[5] = {3080.0, 3520.0, 4000.0, 4480.0, 4920.0};
        for (double gy : targets) eval_ray(double(K.cfg.w), gy, 0.0);
        eval_ray(double(K.cfg.w), 150.0 - (3500.0 - 150.0) / 0.8, 110.0);
        eval_ray(double(K.cfg.w), 150.0 - (4500.0 - 150.0) / 0.8, 110.0);
        eval_ray(double(K.cfg.w), 7850.0 + (7850.0 - 3500.0) / 0.8, 110.0);
        eval_ray(double(K.cfg.w), 7850.0 + (7850.0 - 4500.0) / 0.8, 110.0);
        return best;
    }

    double exact_second_touch_shot(const CanonState& s, i64 rx, i64 ry, int t_recv) const {
        if (rx < 4200 || t_recv > 18) return -600.0;
        int opp_gk = (s.pl[2].x >= s.pl[3].x) ? 2 : 3;
        int opp_pr = opp_gk ^ 1;
        PState o_gk = s.pl[opp_gk];
        PState o_pr = s.pl[opp_pr];
        double gk_tx = clampd(double(K.cfg.w) - 800.0, double(rx) + 350.0, double(K.cfg.w) - 340.0);
        double gk_ty = clampd(4000.0 + (double(ry) - 4000.0) * 0.35, 2700.0, 5300.0);
        int steps = std::max(1, std::min(t_recv, 18));
        for (int k = 0; k < steps; ++k) {
            i64 ax1, ay1, ax2, ay2;
            K.steer_arrive(o_gk, gk_tx, gk_ty, ax1, ay1);
            K.step_player_const_acc(o_gk, ax1, ay1, 1, o_gk);
            K.steer_intercept(o_pr, double(rx), double(ry), std::max(1, steps - k), ax2, ay2);
            K.step_player_const_acc(o_pr, ax2, ay2, 1, o_pr);
        }

        i64 gdx[2][26], gdy[2][26];
        K.compute_drift(o_gk, 24, gdx[0], gdy[0]);
        K.compute_drift(o_pr, 24, gdx[1], gdy[1]);
        i64 ocd[2] = {o_gk.cd, o_pr.cd};

        double best_clear = -900.0;
        auto test_aim = [&](double aim_x, double aim_y) {
            i64 kx, ky;
            make_kick(aim_x - double(rx), aim_y - double(ry), K.cfg.kick_max, K.cfg.kick_max, kx, ky);
            BallState bt[26];
            int bl = 0, bnc = 0;
            int res = K.predict_ball_fast(rx, ry, kx, ky, 24, bt, bl, bnc);
            if (res != 1 || bl < 1) return;
            double mc = 1e9;
            for (int k = 1; k <= bl; ++k) {
                const BallState& b = bt[k];
                bool past_wall = (b.x > K.cfg.w - K.cfg.rp);
                for (int oi = 0; oi < 2; ++oi) {
                    double d = dist2d(double(b.x), double(b.y), double(gdx[oi][k]), double(gdy[oi][k]));
                    bool can_k = (k < bl) && (k >= ocd[oi]);
                    double reach = can_k ? double(K.cfg.kick_reach) : (past_wall ? 220.0 : double(K.cfg.rp + K.cfg.rb));
                    double c = d - (K.R_opp[k - 1] + reach);
                    if (c < mc) mc = c;
                }
            }
            if (mc > best_clear) best_clear = mc;
        };

        for (double gy : {3060.0, 3520.0, 4000.0, 4480.0, 4940.0}) test_aim(double(K.cfg.w), gy);
        if (ry < 2900) test_aim(double(K.cfg.w) - 160.0, 2995.0);
        if (ry > 5100) test_aim(double(K.cfg.w) - 160.0, 5005.0);
        test_aim(double(K.cfg.w), 150.0 - (3500.0 - 150.0) / 0.8);
        test_aim(double(K.cfg.w), 150.0 - (4400.0 - 150.0) / 0.8);
        test_aim(double(K.cfg.w), 7850.0 + (7850.0 - 3600.0) / 0.8);
        test_aim(double(K.cfg.w), 7850.0 + (7850.0 - 4500.0) / 0.8);
        return best_clear;
    }

    ShotEval evaluate_kick(const CanonState& s, const KickSearchCache& cache, int who, i64 kx, i64 ky,
                           i64 my_ax, i64 my_ay, i64 mate_ax, i64 mate_ay,
                           i64 opp2_ax, i64 opp2_ay, i64 opp3_ax, i64 opp3_ay,
                           bool opp_can_kick[2], i64 opp_kick_x[2], i64 opp_kick_y[2],
                           bool deep_eval, bool is_kickoff = false) const {
        ShotEval ev;
        ev.kx = kx;
        ev.ky = ky;
        ev.is_hold = (kx == 0 && ky == 0);

        Game g = build_game(s);
        Action acts[4];
        acts[who].ax = my_ax;
        acts[who].ay = my_ay;
        acts[who].kx = kx;
        acts[who].ky = ky;
        acts[who ^ 1].ax = mate_ax;
        acts[who ^ 1].ay = mate_ay;
        acts[2].ax = -opp2_ax;
        acts[2].ay = opp2_ay;
        acts[3].ax = -opp3_ax;
        acts[3].ay = opp3_ay;
        if (opp_can_kick[0]) {
            acts[2].kx = -opp_kick_x[0];
            acts[2].ky = opp_kick_y[0];
        }
        if (opp_can_kick[1]) {
            acts[3].kx = -opp_kick_x[1];
            acts[3].ky = opp_kick_y[1];
        }

        int scored0 = g.step(acts);
        if (scored0 == 0) {
            ev.scores_for_us = true;
            ev.goal_t = 1;
            ev.min_opp_clearance = 5000.0;
            ev.min_opp_pess_clear = 5000.0;
            ev.value = 1e9;
            return ev;
        }
        if (scored0 == 1) {
            ev.scores_for_opp = true;
            ev.value = -1e9;
            return ev;
        }

        if (!ev.is_hold && !opp_can_kick[0] && !opp_can_kick[1]) {
            i64 ekx = kx, eky = ky;
            soccer::clamp_len(ekx, eky, K.cfg.kick_max);
            i64 exp_vx = tdiv(ekx * K.cfg.bf_n, K.cfg.bf_d);
            i64 exp_vy = tdiv(eky * K.cfg.bf_n, K.cfg.bf_d);
            if (std::abs(g.bvx - exp_vx) > 40 || std::abs(g.bvy - exp_vy) > 40) {
                if (g.touch_mask & (1u << who)) ev.self_hit = true;
            }
        }

        BallState btraj[MAX_SIM + 1];
        int blen = 0, bounces = 0;
        int sim_steps = deep_eval ? 44 : 34;
        int res = K.predict_ball_fast(g.bx, g.by, g.bvx, g.bvy, sim_steps, btraj, blen, bounces);
        ev.bounces = bounces;

        if (res == -1) {
            ev.scores_for_opp = true;
            ev.value = -5e8 + double(blen) * 1000.0;
            return ev;
        }

        PState p1[4];
        const i64* pdx_ptr[4];
        const i64* pdy_ptr[4];
        i64 local_dx[4][MAX_SIM + 1];
        i64 local_dy[4][MAX_SIM + 1];
        int drift_len = std::min(sim_steps, std::max(blen + 4, 24));
        for (int p = 0; p < 4; ++p) {
            p1[p] = {g.px[p], g.py[p], g.pvx[p], g.pvy[p], g.cd[p]};
            if (p1[p].x == cache.base_p1[p].x && p1[p].y == cache.base_p1[p].y &&
                p1[p].vx == cache.base_p1[p].vx && p1[p].vy == cache.base_p1[p].vy) {
                pdx_ptr[p] = cache.base_pdx[p];
                pdy_ptr[p] = cache.base_pdy[p];
            } else {
                K.compute_drift(p1[p], drift_len, local_dx[p], local_dy[p]);
                pdx_ptr[p] = local_dx[p];
                pdy_ptr[p] = local_dy[p];
            }
        }

        if (res == 1) {
            ev.scores_for_us = true;
            ev.goal_t = blen + 1;
            ev.goal_y = btraj[blen].y;

            double min_clear = 1e9;
            double min_pess = 1e9;
            double min_mate = 1e9;

            for (int k = 0; k <= blen; ++k) {
                const BallState& b = btraj[k];
                bool past_opp_wall = (b.x > K.cfg.w - K.cfg.rp);

                double dm = dist2d(double(b.x), double(b.y), double(pdx_ptr[who ^ 1][k]), double(pdy_ptr[who ^ 1][k]));
                if (dm < min_mate) min_mate = dm;

                for (int oi = 0; oi < 2; ++oi) {
                    int op = 2 + oi;
                    double d1 = dist2d(double(b.x), double(b.y), double(pdx_ptr[op][k]), double(pdy_ptr[op][k]));
                    bool can_k1 = (k >= p1[op].cd) && (k < blen);
                    double opp_reach = can_k1 ? double(K.cfg.kick_reach) : (past_opp_wall ? 220.0 : double(K.cfg.rp + K.cfg.rb));
                    double c1 = d1 - (K.R_opp[k] + opp_reach);
                    if (c1 < min_clear) min_clear = c1;

                    double d0 = dist2d(double(b.x), double(b.y), double(cache.opp_dx0[oi][k + 1]), double(cache.opp_dy0[oi][k + 1]));
                    bool can_k0 = (k + 1 >= s.pl[op].cd) && (k < blen);
                    double opp_reach0 = can_k0 ? double(K.cfg.kick_reach) : (past_opp_wall ? 220.0 : double(K.cfg.rp + K.cfg.rb));
                    double c0 = d0 - (K.R_opp[k + 1] + opp_reach0);
                    if (c0 < min_pess) min_pess = c0;
                }
            }

            ev.min_opp_clearance = min_clear;
            ev.min_opp_pess_clear = min_pess;
            ev.min_mate_dist = min_mate;

            double mate_pen = (min_mate < 480.0) ? -300000.0 : (min_mate < 650.0 ? -5000.0 : 0.0);
            double self_pen = ev.self_hit ? -50000.0 : 0.0;
            double post_margin = std::min(double(ev.goal_y - K.gy0), double(K.gy1 - ev.goal_y));
            double post_bonus = std::min(post_margin, 250.0) * 1.5;

            if (min_pess > 15.0) {
                ev.value = 10000000.0 + std::min(min_pess, 1500.0) * 50.0 + std::min(min_clear, 1500.0) * 20.0
                           - double(ev.goal_t) * 1500.0 - double(bounces) * 350.0 + post_bonus + mate_pen + self_pen;
            } else if (min_clear > 15.0) {
                ev.value = 5000000.0 + std::min(min_clear, 1500.0) * 80.0 + min_pess * 15.0
                           - double(ev.goal_t) * 1200.0 - double(bounces) * 300.0 + post_bonus + mate_pen + self_pen;
            } else if (min_clear > -55.0) {
                double zone_bonus = (s.ball.x > 7500) ? 45000.0 : ((s.ball.x < 3500) ? 25000.0 : 0.0);
                ev.value = 125000.0 + zone_bonus + min_clear * 900.0 - double(ev.goal_t) * 700.0
                           - double(bounces) * 250.0 + post_bonus + mate_pen + self_pen;
            } else if (!deep_eval) {
                ev.value = -100000.0 + min_clear * 80.0 + mate_pen + self_pen;
                return ev;
            }
            if (min_clear > -55.0) return ev;
        }

        if (!deep_eval) {
            ev.value = -1e8;
            return ev;
        }

        InterceptInfo ic[4];
        int max_k = std::min(drift_len, 40);
        for (int p = 0; p < 4; ++p) {
            ic[p] = compute_intercept(p1[p], pdx_ptr[p], pdy_ptr[p], btraj, std::min(blen, max_k), max_k, p < 2);
        }

        int my_t = std::min(ic[0].t_kick, ic[1].t_kick);
        int my_who = (ic[0].t_kick <= ic[1].t_kick) ? 0 : 1;
        int opp_t = std::min(ic[2].t_kick, ic[3].t_kick);
        int opp_touch_t = std::min(ic[2].t_touch, ic[3].t_touch);
        int opp_eff = std::min(opp_t, opp_touch_t + 1);

        ev.best_my_t = my_t + 1;
        ev.best_my_who = my_who;
        ev.best_opp_t = opp_eff + 1;

        i64 rx = (my_t <= opp_eff && my_t <= MAX_SIM) ? ic[my_who].kx : btraj[std::min(blen, std::min(opp_eff, max_k))].x;
        i64 ry = (my_t <= opp_eff && my_t <= MAX_SIM) ? ic[my_who].ky : btraj[std::min(blen, std::min(opp_eff, max_k))].y;
        ev.recv_x = rx;
        ev.recv_y = ry;

        double val = 0.0;
        if (ev.self_hit) val -= 55000.0;

        // High-tempo kickoff: avoid zero-forward-progress pure-vertical wall kicks!
        if (is_kickoff && std::abs(kx) < 75) {
            val -= 24000.0;
        }

        int mate = who ^ 1;
        if (p1[mate].cd > 0) {
            for (int k = 0; k < std::min<int>(int(p1[mate].cd), std::min(blen, max_k) + 1); ++k) {
                double dm = dist2d(double(btraj[k].x), double(btraj[k].y), double(pdx_ptr[mate][k]), double(pdy_ptr[mate][k]));
                if (dm < 475.0) {
                    val -= 75000.0;
                    break;
                }
            }
        }

        double min_x_seen = double(g.bx);
        bool near_own_goal = false;
        for (int k = 0; k <= std::min(blen, 18); ++k) {
            if (btraj[k].x < min_x_seen) min_x_seen = double(btraj[k].x);
            if (btraj[k].x < 1800 && btraj[k].y > 2000 && btraj[k].y < 6000) near_own_goal = true;
        }
        if (near_own_goal && g.bvx < -100 && my_t >= opp_eff) {
            val -= 150000.0;
        }
        if (min_x_seen < 950 && g.bvx < -180 && std::abs(g.by - 4000) < 1800) {
            val -= 90000.0;
        }

        bool goal_exposed = (std::min(s.pl[0].x, s.pl[1].x) > 3000);
        if (goal_exposed && opp_eff <= my_t + 2 && rx > 1800 && rx < 6200 && std::abs(ry - 4000) < 2200) {
            val -= 38000.0;
        }

        int margin = opp_eff - my_t;
        if (my_t <= MAX_SIM && margin >= 1) {
            bool is_pass = (my_who != who);
            val += 70000.0;
            val += std::min(margin, 12) * 3400.0;
            val += (double(rx) - double(s.ball.x)) * 9.0;
            val += double(rx) * 6.5;

            // For HOLD (kx==0, ky==0): look slightly ahead (3 ticks) for fair positional comparison
            // and give optionality bonus ONLY when moving cleanly forward with safe margin!
            int eval_rt = std::min(my_t, max_k);
            i64 eval_rx = rx, eval_ry = ry;
            if (ev.is_hold) {
                int look = std::min(blen, std::min(3, max_k));
                eval_rx = btraj[look].x;
                eval_ry = btraj[look].y;
                eval_rt = look;
                if (margin >= 3 && g.bvx > 120 && eval_rx > s.ball.x + 250) {
                    val += 11000.0;  // Keep cd==0 cocked and loaded while gliding forward!
                } else {
                    val -= 14000.0;  // Don't passively stall if not gliding forward cleanly!
                }
            }

            PState o2_est = {pdx_ptr[2][eval_rt], pdy_ptr[2][eval_rt], 0, 0, 0};
            PState o3_est = {pdx_ptr[3][eval_rt], pdy_ptr[3][eval_rt], 0, 0, 0};
            double threat = shot_threat_from(double(eval_rx), double(eval_ry), o2_est, o3_est);
            val += clampd(threat, -1200.0, 2600.0) * 16.0;

            if (is_pass && rx > 4000 && my_t <= 15) {
                bool safe_pass = (!goal_exposed || margin >= 3 || rx > 6000);
                if (safe_pass) {
                    val += 20000.0;
                    if ((s.ball.y < 4000 && ry > 4200) || (s.ball.y > 4000 && ry < 3800)) {
                        val += 12000.0;
                    }
                    if (threat > 120.0 && rx > 6800) {
                        val += 38000.0;
                    }
                }
            }
            if (!is_pass && !ev.is_hold && rx > s.ball.x + 500 && my_t <= 12) {
                val += 8000.0;
            }
            if (rx >= 7000 && rx <= 11200 && (ry < 2200 || ry > 5800)) {
                val += 7000.0;
            }
            val -= double(my_t) * 600.0;
            if (rx < 2200 && std::abs(ry - 4000) < 1600) val -= 28000.0;
            if (rx > 11400 && (ry < 1200 || ry > 6800)) val -= 5000.0;
        } else if (my_t <= MAX_SIM && margin == 0) {
            val += 10000.0 + double(rx) * 5.0 - double(my_t) * 400.0;
            if (rx < 4000) val -= 35000.0;
            if (ev.is_hold) val -= 25000.0;
        } else {
            val -= 20000.0;
            val += double(rx) * 8.0;
            val += std::min(opp_eff, 25) * 1500.0;
            double wing_dist = std::abs(double(ry) - 4000.0);
            if (rx < 7000) val += wing_dist * 3.0;
            if (rx < 5000) val -= (5000.0 - double(rx)) * 20.0;
            if (opp_eff <= 3 && rx < 7500) val -= 45000.0;
            if (ev.is_hold) val -= 50000.0;
        }

        double min_d_opp_goal = 1e9;
        for (int k = 0; k <= std::min(blen, 20); ++k) {
            double dg = dist2d(double(btraj[k].x), double(btraj[k].y), double(K.cfg.w), 4000.0);
            if (dg < min_d_opp_goal) min_d_opp_goal = dg;
        }
        if (min_d_opp_goal < 1800.0 && s.ball.x > 4500 && my_t <= opp_eff + 3) {
            val += (1800.0 - min_d_opp_goal) * 5.0;
        }

        ev.value = val;
        return ev;
    }

    ShotEval find_best_kick(const CanonState& s, int who,
                            i64 my_ax, i64 my_ay, i64 mate_ax, i64 mate_ay,
                            bool is_kickoff) const {
        i64 o2ax, o2ay, o3ax, o3ay;
        predict_opp_acc(s, 2, o2ax, o2ay);
        predict_opp_acc(s, 3, o3ax, o3ay);

        KickSearchCache cache;
        {
            Game g0 = build_game(s);
            g0.bx = 6000; g0.by = 4000; g0.bvx = 0; g0.bvy = 0;
            Action a0[4];
            a0[who].ax = my_ax; a0[who].ay = my_ay;
            a0[who ^ 1].ax = mate_ax; a0[who ^ 1].ay = mate_ay;
            a0[2].ax = -o2ax; a0[2].ay = o2ay;
            a0[3].ax = -o3ax; a0[3].ay = o3ay;
            g0.step(a0);
            for (int p = 0; p < 4; ++p) {
                cache.base_p1[p] = {g0.px[p], g0.py[p], g0.pvx[p], g0.pvy[p], g0.cd[p]};
                K.compute_drift(cache.base_p1[p], cache.drift_max, cache.base_pdx[p], cache.base_pdy[p]);
            }
            K.compute_drift(s.pl[2], cache.drift_max, cache.opp_dx0[0], cache.opp_dy0[0]);
            K.compute_drift(s.pl[3], cache.drift_max, cache.opp_dx0[1], cache.opp_dy0[1]);
        }

        bool opp_can_kick[2] = {false, false};
        i64 opp_kx[2] = {0, 0}, opp_ky[2] = {0, 0};
        for (int oi = 0; oi < 2; ++oi) {
            const PState& op = s.pl[2 + oi];
            if (op.cd == 0 && dist2_i64(op.x, op.y, s.ball.x, s.ball.y) <= K.cfg.kick_reach * K.cfg.kick_reach) {
                opp_can_kick[oi] = true;
                make_kick(0.0 - double(s.ball.x), 4000.0 - double(s.ball.y), K.cfg.kick_max, K.cfg.kick_max, opp_kx[oi], opp_ky[oi]);
            }
        }
        bool contested_now = opp_can_kick[0] || opp_can_kick[1];
        bool deadlock_5050 = contested_now && (s.ball.vx == 0 && s.ball.vy == 0);

        ShotEval best;
        best.value = -1e18;

        ShotEval cluster_best[3];
        for (int c = 0; c < 3; ++c) cluster_best[c].value = -1e18;

        std::vector<ShotEval> top_poss;
        top_poss.reserve(10);

        auto record_scoring = [&](const ShotEval& ev) {
            if (ev.value > best.value) best = ev;
            if (ev.scores_for_us) {
                int cl = (ev.bounces == 0) ? 0 : (ev.ky < 0 ? 1 : 2);
                if (ev.value > cluster_best[cl].value) cluster_best[cl] = ev;
            }
        };

        auto consider = [&](i64 kx, i64 ky, bool deep) {
            if (kx == 0 && ky == 0) return;
            ShotEval ev = evaluate_kick(s, cache, who, kx, ky, my_ax, my_ay, mate_ax, mate_ay,
                                        o2ax, o2ay, o3ax, o3ay, opp_can_kick, opp_kx, opp_ky, deep, is_kickoff);
            if (contested_now && deep) {
                i64 alt_kx[2], alt_ky[2];
                double worst_v = ev.value;
                for (double ty : {3150.0, 4850.0}) {
                    for (int oi = 0; oi < 2; ++oi) {
                        make_kick(0.0 - double(s.ball.x), ty - double(s.ball.y), K.cfg.kick_max, K.cfg.kick_max, alt_kx[oi], alt_ky[oi]);
                    }
                    ShotEval ev2 = evaluate_kick(s, cache, who, kx, ky, my_ax, my_ay, mate_ax, mate_ay,
                                                 o2ax, o2ay, o3ax, o3ay, opp_can_kick, alt_kx, alt_ky, true, is_kickoff);
                    if (ev2.value < worst_v) worst_v = ev2.value;
                }
                ev.value = 0.5 * ev.value + 0.5 * worst_v;
                if (deadlock_5050 && std::abs(ky) > 350 && kx > 200) {
                    ev.value += 14000.0;
                }
            }
            record_scoring(ev);
            if (deep && !ev.scores_for_us && !ev.scores_for_opp &&
                ev.best_my_who >= 0 && ev.best_my_t <= ev.best_opp_t && ev.best_my_t <= 16 && ev.recv_x >= 4500) {
                if (top_poss.size() < 8) {
                    top_poss.push_back(ev);
                } else {
                    auto min_it = std::min_element(top_poss.begin(), top_poss.end(),
                                                   [](const ShotEval& a, const ShotEval& b) { return a.value < b.value; });
                    if (ev.value > min_it->value) *min_it = ev;
                }
            }
        };

        double bx = double(s.ball.x), by = double(s.ball.y);
        int gy_step = is_kickoff ? 45 : 100;
        for (int gy = 3015; gy <= 4985; gy += gy_step) {
            i64 kx, ky;
            make_kick(double(K.cfg.w) - bx, double(gy) - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
            consider(kx, ky, false);
        }
        if (bx > 7000.0) {
            i64 kx, ky;
            if (by < 3100.0) {
                make_kick(double(K.cfg.w) - 160.0 - bx, 2995.0 - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
                consider(kx, ky, false);
                make_kick(double(K.cfg.w) - 420.0 - bx, 580.0 - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
                consider(kx, ky, false);
                make_kick(double(K.cfg.w) - 320.0 - bx, 680.0 - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
                consider(kx, ky, false);
            }
            if (by > 4900.0) {
                make_kick(double(K.cfg.w) - 160.0 - bx, 5005.0 - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
                consider(kx, ky, false);
                make_kick(double(K.cfg.w) - 420.0 - bx, 7420.0 - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
                consider(kx, ky, false);
                make_kick(double(K.cfg.w) - 320.0 - bx, 7320.0 - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
                consider(kx, ky, false);
            }
        }
        int bank_step = is_kickoff ? 120 : 180;
        for (int gy = 3050; gy <= 4950; gy += bank_step) {
            double mir_top = 150.0 - (double(gy) - 150.0) / 0.8;
            i64 kx, ky;
            make_kick(double(K.cfg.w) - bx, mir_top - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
            consider(kx, ky, false);
            double mir_bot = 7850.0 + (7850.0 - double(gy)) / 0.8;
            make_kick(double(K.cfg.w) - bx, mir_bot - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
            consider(kx, ky, false);
        }
        for (int deg = -114; deg <= 114; deg += 3) {
            double ang = double(deg) * PI / 180.0;
            i64 kx, ky;
            make_kick(std::cos(ang), std::sin(ang), K.cfg.kick_max, K.cfg.kick_max, kx, ky);
            consider(kx, ky, false);
        }
        for (int c = 0; c < 3; ++c) {
            if (!cluster_best[c].scores_for_us) continue;
            double c_ang = std::atan2(double(cluster_best[c].ky), double(cluster_best[c].kx));
            for (int d = -6; d <= 6; ++d) {
                if (d == 0) continue;
                double ang = c_ang + double(d) * 0.35 * PI / 180.0;
                i64 kx, ky;
                make_kick(std::cos(ang), std::sin(ang), K.cfg.kick_max, K.cfg.kick_max, kx, ky);
                consider(kx, ky, false);
            }
        }

        // Variable-speed chip-shot check against fast-moving GK when full-power shot is barely blocked!
        if (!best.scores_for_us || best.min_opp_clearance <= 15.0) {
            if (bx > 6200.0 && cluster_best[0].scores_for_us && cluster_best[0].min_opp_clearance > -180.0) {
                double c_ang = std::atan2(double(cluster_best[0].ky), double(cluster_best[0].kx));
                for (i64 spd : {620LL, 710LL}) {
                    i64 kx, ky;
                    make_kick(std::cos(c_ang), std::sin(c_ang), spd, K.cfg.kick_max, kx, ky);
                    consider(kx, ky, false);
                }
            }
        }

        if (best.scores_for_us && best.min_opp_clearance > 15.0 && best.min_mate_dist > 480.0) {
            return best;
        }

        // HOLD / CARRY WITH cd==0 OPTION when gliding forward safely in attacking half!
        if (!is_kickoff && !contested_now && s.ball.x > 4800 && s.ball.vx > 120) {
            ShotEval hold_ev = evaluate_kick(s, cache, who, 0, 0, my_ax, my_ay, mate_ax, mate_ay,
                                             o2ax, o2ay, o3ax, o3ay, opp_can_kick, opp_kx, opp_ky, true, false);
            if (hold_ev.value > best.value) best = hold_ev;
        }

        static const i64 speeds[3] = {360, 560, 800};
        for (int i = 0; i < 24; ++i) {
            double ang = -PI + double(i) * (2.0 * PI / 24.0);
            if (s.ball.x < 5000 && std::cos(ang) < -0.55) continue;
            for (i64 spd : speeds) {
                if (contested_now && spd < 800) continue;
                i64 kx, ky;
                make_kick(std::cos(ang), std::sin(ang), spd, K.cfg.kick_max, kx, ky);
                consider(kx, ky, true);
            }
        }

        const PState& mate = s.pl[who ^ 1];
        for (int lead = 4; lead <= 14; lead += 5) {
            double mx = double(mate.x) + double(mate.vx) * double(lead) * 0.6;
            double my = double(mate.y) + double(mate.vy) * double(lead) * 0.6;
            for (double fx : {0.0, 1400.0, 2600.0}) {
                double tx = mx + fx, ty = my;
                K.clamp_player_pos(tx, ty, 500.0);
                double dx = tx - bx, dy = ty - by;
                double d = std::hypot(dx, dy);
                if (d < 400.0) continue;
                i64 spd = clampi(std::llround(d / double(lead) * 1.15), 280, K.cfg.kick_max);
                i64 kx, ky;
                make_kick(dx, dy, spd, K.cfg.kick_max, kx, ky);
                consider(kx, ky, true);
            }
        }

        if (is_kickoff) {
            const PState& opp0 = s.pl[2];
            double open_sign = (opp0.y >= s.ball.y) ? -1.0 : 1.0;
            static const double ko_cands[][3] = {
                {220, 340, 405}, {340, 440, 555}, {440, 520, 680},
                {360, 680, 770}, {160, 340, 375}, {-140, 460, 480},
                {-220, 520, 565}, {520, 580, 780}, {220, -340, 405},
                {340, -440, 555}, {-140, -460, 480}
            };
            for (auto& c : ko_cands) {
                i64 kx, ky;
                make_kick(c[0], c[1] * open_sign, i64(c[2]), K.cfg.kick_max, kx, ky);
                consider(kx, ky, true);
            }
        }

        if (!contested_now && !top_poss.empty() && !best.scores_for_us) {
            for (auto& cand : top_poss) {
                double c2 = exact_second_touch_shot(s, cand.recv_x, cand.recv_y, cand.best_my_t);
                double bonus = 0.0;
                if (c2 > 20.0) {
                    bonus = 18000.0 + std::min(c2, 400.0) * 25.0;
                } else if (c2 > -100.0) {
                    bonus = (c2 + 100.0) * 60.0;
                }
                cand.value += bonus;
                if (cand.value > best.value) best = cand;
            }
        }

        return best;
    }

    void solve_goalkeeper(const CanonState& s, int sec_idx, double tx, double ty,
                          int t_until_shot, bool opp_threat, i64& out_ax, i64& out_ay) const {
        struct ThreatTraj {
            BallState pts[28];
            int len = 0;
            bool is_bank = false;
        };
        ThreatTraj shots[18];
        int nshots = 0;

        auto add_shot = [&](double aim_x, double aim_y, bool is_bank) {
            if (nshots >= 18) return;
            i64 kx, ky;
            make_kick(aim_x - tx, aim_y - ty, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
            int bl = 0, bnc = 0;
            int res = K.predict_ball_fast(i64(std::llround(tx)), i64(std::llround(ty)), kx, ky, 26,
                                          shots[nshots].pts, bl, bnc);
            if (res == -1 && bl >= 1) {
                shots[nshots].len = bl;
                shots[nshots].is_bank = is_bank;
                ++nshots;
            }
        };

        static const int direct_ys[9] = {3015, 3180, 3450, 3725, 4000, 4275, 4550, 4820, 4985};
        for (int gy : direct_ys) add_shot(0.0, double(gy), false);
        if (ty < 3100.0) {
            add_shot(160.0, 2995.0, false);
            add_shot(165.0, 3040.0, false);
        }
        if (ty > 4900.0) {
            add_shot(160.0, 5005.0, false);
            add_shot(165.0, 4960.0, false);
        }
        add_shot(0.0, 150.0 - (3400.0 - 150.0) / 0.8, true);
        add_shot(0.0, 150.0 - (4300.0 - 150.0) / 0.8, true);
        add_shot(0.0, 7850.0 + (7850.0 - 3700.0) / 0.8, true);
        add_shot(0.0, 7850.0 + (7850.0 - 4600.0) / 0.8, true);
        if (ty < 3200.0) {
            add_shot(420.0, 580.0, true);
            add_shot(320.0, 680.0, true);
        }
        if (ty > 4800.0) {
            add_shot(420.0, 7420.0, true);
            add_shot(320.0, 7320.0, true);
        }

        const PState& gk = s.pl[sec_idx];
        if (nshots == 0) {
            double gx = 760.0;
            double gy = clampd(4000.0 + (ty - 4000.0) * 0.18, 3450.0, 4550.0);
            K.steer_arrive(gk, gx, gy, out_ax, out_ay);
            return;
        }

        bool cross_threat = false;
        double cross_y = 4000.0;
        for (int op = 2; op < 4; ++op) {
            if (s.pl[op].x < 4200 && dist2d(double(s.pl[op].x), double(s.pl[op].y), tx, ty) > 2000.0) {
                cross_threat = true;
                cross_y = double(s.pl[op].y);
            }
        }

        struct Cand { double x, y; };
        Cand cands[64];
        int nc = 0;
        auto add_cand = [&](double x, double y) {
            if (nc >= 64) return;
            y = clampd(y, 1800.0, 6200.0);
            K.clamp_player_pos(x, y, 305.0);
            if (tx > 800.0 && x > tx - 300.0) return;
            if (tx <= 800.0 && x > std::max(450.0, tx + 150.0)) return;
            cands[nc++] = {x, y};
        };

        double a_top = std::atan2(3000.0 - ty, 0.0 - tx);
        double a_bot = std::atan2(5000.0 - ty, 0.0 - tx);
        if (a_top < 0) a_top += 2.0 * PI;
        if (a_bot < 0) a_bot += 2.0 * PI;
        double a_mid = 0.5 * (a_top + a_bot);
        double dir_x = -std::cos(a_mid), dir_y = -std::sin(a_mid);
        double denom_c = std::cos(a_mid);
        double g0_y = ty + (0.0 - tx) * (std::sin(a_mid) / (std::abs(denom_c) > 1e-4 ? denom_c : -1.0));
        g0_y = clampd(g0_y, 3050.0, 4950.0);
        double d_T = std::hypot(tx, ty - g0_y);
        static const double fracs[6] = {0.10, 0.18, 0.28, 0.40, 0.52, 0.64};
        for (double f : fracs) {
            double dist_out = f * d_T;
            if (dist_out > 2200.0 && tx > 3500.0) continue;
            double cx = dir_x * dist_out;
            double cy = g0_y + dir_y * dist_out;
            if (cx < 310.0) {
                double sc = 310.0 / std::max(dir_x, 0.08);
                cx = 310.0;
                cy = g0_y + dir_y * sc;
            }
            add_cand(cx, cy);
            add_cand(cx, cy - 220.0);
            add_cand(cx, cy + 220.0);
        }

        if (tx < 1200.0) {
            for (double gy : {2300.0, 2700.0, 3100.0, 3550.0, 4000.0, 4450.0, 4900.0, 5300.0, 5700.0}) {
                add_cand(310.0, gy);
            }
        }
        for (double gx : {500.0, 760.0, 1040.0}) {
            for (double gy : {3150.0, 3575.0, 4000.0, 4425.0, 4850.0}) {
                add_cand(gx, gy);
            }
        }
        if (tx < 3200.0 && ty < 2800.0) {
            add_cand(460.0, 2550.0);
            add_cand(600.0, 2150.0);
        } else if (tx < 3200.0 && ty > 5200.0) {
            add_cand(460.0, 5450.0);
            add_cand(600.0, 5850.0);
        }

        auto eval_gk_state_at_shot = [&](const PState& st_shot) -> std::pair<double, double> {
            i64 gdx[28], gdy[28];
            K.compute_drift(st_shot, 26, gdx, gdy);
            double worst_margin = 1e9;
            double sum_margin = 0.0;
            for (int si = 0; si < nshots; ++si) {
                const ThreatTraj& tr = shots[si];
                double best_save_m = -1e9;
                for (int k = 1; k <= tr.len; ++k) {
                    const BallState& b = tr.pts[k];
                    bool outside_mouth = (b.y < K.gy0 - 30 || b.y > K.gy1 + 30);
                    bool can_kick_here = (k < tr.len) && (k >= st_shot.cd) && (b.x >= 0);
                    bool can_body_here = (b.x >= 315) || (outside_mouth && b.x >= 0);
                    if (!can_kick_here && !can_body_here) continue;

                    double d = dist2d(double(gdx[k]), double(gdy[k]), double(b.x), double(b.y));
                    double reach = can_kick_here ? (K.R_own[std::max(0, k - 1)] + 485.0)
                                                 : (K.R_own[std::max(0, k - 1)] + 435.0);
                    double m = reach - d;
                    if (!can_kick_here && !outside_mouth && double(gdx[k]) > double(b.x) + 40.0) {
                        m -= (double(gdx[k]) - double(b.x) - 40.0) * 1.2;
                    }
                    if (m > best_save_m) best_save_m = m;
                }
                double eff_m = tr.is_bank ? (best_save_m + 55.0) : best_save_m;
                if (eff_m < worst_margin) worst_margin = eff_m;
                sum_margin += clampd(best_save_m, -600.0, 220.0);
            }
            return {worst_margin, sum_margin / double(nshots)};
        };

        double best_score = -1e18;
        double gk_x = 750.0, gk_y = 4000.0;
        int t_prep = std::max(0, std::min(12, t_until_shot));
        double max_prep_move = double(K.R_own[t_prep]) + 220.0;

        for (int ci = 0; ci < nc; ++ci) {
            double cx = cands[ci].x, cy = cands[ci].y;
            PState stationary = {i64(std::llround(cx)), i64(std::llround(cy)), 0, 0, gk.cd};
            auto [wm, avgm] = eval_gk_state_at_shot(stationary);
            double capped_worst = std::min(wm, 165.0);
            double sc = capped_worst * 12.0 + avgm * 1.0;

            double center_y = cross_threat ? (4000.0 + clampd((cross_y - 4000.0) * 0.15, -350.0, 350.0)) : 4000.0;
            double d_center = dist2d(cx, cy, 700.0, center_y);
            sc -= d_center * (cross_threat ? 0.56 : 0.40);

            double d_travel = dist2d(double(gk.x), double(gk.y), cx, cy);
            if (d_travel > max_prep_move) sc -= (d_travel - max_prep_move) * 1.8;
            else sc -= d_travel * 0.08;
            if (tx > 4500.0 && cx > 1150.0) sc -= (cx - 1150.0) * 1.5;

            if (sc > best_score) {
                best_score = sc;
                gk_x = cx;
                gk_y = cy;
            }
        }

        K.steer_arrive(gk, gk_x, gk_y, out_ax, out_ay);

        if (opp_threat && t_until_shot <= 6 && tx < 7200.0) {
            int h = std::max(1, t_until_shot);
            double best_act_sc = -1e18;
            i64 best_a_x = out_ax, best_a_y = out_ay;

            auto test_act = [&](i64 cax, i64 cay, double bonus) {
                PState st_shot;
                K.step_player_const_acc(gk, cax, cay, 1, st_shot);
                for (int step = 1; step < h; ++step) {
                    i64 nax, nay;
                    K.steer_arrive(st_shot, gk_x, gk_y, nax, nay);
                    K.step_player_const_acc(st_shot, nax, nay, 1, st_shot);
                }
                auto [wm, avgm] = eval_gk_state_at_shot(st_shot);
                double capped_w = std::min(wm, 175.0);
                double spd_at_shot = std::hypot(double(st_shot.vx), double(st_shot.vy));
                double sc = capped_w * 14.0 + avgm * 1.2 - spd_at_shot * 0.55
                            - dist2d(double(st_shot.x), double(st_shot.y), 700.0, 4000.0) * 0.15 + bonus;
                if (sc > best_act_sc) {
                    best_act_sc = sc;
                    best_a_x = cax;
                    best_a_y = cay;
                }
            };

            test_act(out_ax, out_ay, 8.0);
            test_act(0, 0, 0.0);
            i64 bax, bay;
            make_acc(-double(gk.vx), -double(gk.vy), K.cfg.acc_max, bax, bay);
            test_act(bax, bay, 0.0);
            for (int i = 0; i < 16; ++i) {
                double ang = double(i) * (2.0 * PI / 16.0);
                i64 cax, cay;
                make_full_acc(std::cos(ang), std::sin(ang), K.cfg.acc_max, cax, cay);
                test_act(cax, cay, 0.0);
            }
            out_ax = best_a_x;
            out_ay = best_a_y;
        }
    }

    void solve_opp_kickoff_defense(const CanonState& s, Action out_act[2]) const {
        double by = double(s.ball.y);
        double y_front_cone = by + (4000.0 - by) * (1500.0 / 6000.0);
        make_full_acc(8.0, y_front_cone - double(s.pl[0].y), K.cfg.acc_max, out_act[0].ax, out_act[0].ay);

        struct KShot { BallState pts[12]; int len = 0; };
        KShot kshots[9];
        int ns = 0;
        for (int gy = 3030; gy <= 4970; gy += 242) {
            i64 kx, ky;
            make_kick(0.0 - 6000.0, double(gy) - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
            int bl = 0, bnc = 0;
            int res = K.predict_ball_fast(6000, s.ball.y, kx, ky, 11, kshots[ns].pts, bl, bnc);
            if (res == -1 && bl >= 1) {
                kshots[ns].len = bl;
                ++ns;
            }
        }

        PState p0_next;
        K.step_player_const_acc(s.pl[0], out_act[0].ax, out_act[0].ay, 1, p0_next);
        i64 fdx[13], fdy[13];
        K.compute_drift(p0_next, 11, fdx, fdy);

        double best_sc = -1e18;
        i64 best_ax = 0, best_ay = 0;
        for (int i = 0; i < 25; ++i) {
            i64 cax = 0, cay = 0;
            if (i < 24) {
                double ang = double(i) * (2.0 * PI / 24.0);
                make_full_acc(std::cos(ang), std::sin(ang), K.cfg.acc_max, cax, cay);
            }
            PState p1_next;
            K.step_player_const_acc(s.pl[1], cax, cay, 1, p1_next);
            i64 bdx[13], bdy[13];
            K.compute_drift(p1_next, 11, bdx, bdy);

            double worst = 1e9;
            double sum = 0.0;
            for (int si = 0; si < ns; ++si) {
                double best_m = -1e9;
                for (int k = 1; k <= kshots[si].len; ++k) {
                    const BallState& b = kshots[si].pts[k];
                    if (b.x < 330) continue;
                    int rem = k - 1;
                    double reach = K.R_own[rem] + ((k < kshots[si].len) ? 492.0 : 440.0);
                    double m_back = reach - dist2d(double(bdx[rem]), double(bdy[rem]), double(b.x), double(b.y));
                    double m_front = reach - dist2d(double(fdx[rem]), double(fdy[rem]), double(b.x), double(b.y));
                    double m = std::max(m_back, m_front);
                    if (m > best_m) best_m = m;
                }
                if (best_m < worst) worst = best_m;
                sum += best_m;
            }
            double sc = worst * 10.0 + sum * 0.5 - double(cax) * 0.4;
            if (sc > best_sc) {
                best_sc = sc;
                best_ax = cax;
                best_ay = cay;
            }
        }
        out_act[1].ax = best_ax;
        out_act[1].ay = best_ay;
        out_act[0].msg = 10;
        out_act[1].msg = 11;
    }

    bool compute_shot_save(const CanonState& s, int p, const BallState* btraj, int blen,
                           const i64* dx, const i64* dy, i64& out_ax, i64& out_ay) const {
        const PState& pl = s.pl[p];
        for (int k = std::max<int>(1, int(pl.cd)); k < blen; ++k) {
            const BallState& b = btraj[k];
            if (b.x < 0) continue;
            double tx = std::max(305.0, double(b.x) - 140.0);
            double ty = clampd(double(b.y), 305.0, double(K.cfg.h) - 305.0);
            double d_ball = dist2d(double(b.x), double(b.y), double(dx[k]), double(dy[k]));
            double d_t_ball = dist2d(tx, ty, double(b.x), double(b.y));
            if (d_t_ball <= double(K.cfg.kick_reach - 10) && d_ball <= K.R_own[k] + double(K.cfg.kick_reach - 10)) {
                double d_to_t = dist2d(tx, ty, double(dx[k]), double(dy[k]));
                if (d_to_t <= K.R_own[k] + std::max(0.0, double(K.cfg.kick_reach - 12) - d_t_ball)) {
                    K.steer_intercept(pl, tx, ty, k, out_ax, out_ay);
                    return true;
                }
            }
        }
        for (int k = 1; k <= blen; ++k) {
            const BallState& b = btraj[k];
            bool outside_mouth = (b.y < K.gy0 - 30 || b.y > K.gy1 + 30);
            if (b.x < 320 && !outside_mouth) continue;
            if (b.x < 0) continue;
            double tx = std::max(305.0, double(b.x) - (outside_mouth ? 0.0 : 190.0));
            double ty = clampd(double(b.y), 305.0, double(K.cfg.h) - 305.0);
            double d_t_ball = dist2d(tx, ty, double(b.x), double(b.y));
            if (d_t_ball >= 435.0) continue;
            double d = dist2d(tx, ty, double(dx[k]), double(dy[k]));
            if (d <= K.R_exact[k] + (435.0 - d_t_ball)) {
                K.steer_intercept(pl, tx, ty, k, out_ax, out_ay);
                return true;
            }
        }
        int best_k = std::max(1, blen - 1);
        double best_gap = 1e18;
        for (int k = 1; k <= blen; ++k) {
            const BallState& b = btraj[k];
            if (b.x < 0) continue;
            double reach_r = (k < blen && k >= pl.cd) ? double(K.cfg.kick_reach) : double(K.cfg.rp + K.cfg.rb);
            double tx = std::max(305.0, double(b.x) - 120.0);
            double gap = dist2d(tx, double(b.y), double(dx[k]), double(dy[k])) - (double(K.R_exact[k]) + reach_r - std::max(0.0, tx - double(b.x)));
            if (gap < best_gap) {
                best_gap = gap;
                best_k = k;
            }
        }
        const BallState& b = btraj[best_k];
        double tx = std::max(305.0, double(b.x) - 120.0);
        K.steer_intercept(pl, tx, double(b.y), best_k, out_ax, out_ay);
        return false;
    }

    void avoid_teammate_bump(const CanonState& s, int yield_p, int prio_p,
                             i64& yax, i64& yay, i64 pax, i64 pay) const {
        auto sim2 = [&](const PState& p, i64 ax, i64 ay, i64& x2, i64& y2) {
            i64 x = p.x, y = p.y, vx = p.vx, vy = p.vy;
            for (int k = 0; k < 2; ++k) {
                vx += ax; vy += ay;
                x += vx; y += vy;
                vx = tdiv(vx * K.cfg.pf_n, K.cfg.pf_d);
                vy = tdiv(vy * K.cfg.pf_n, K.cfg.pf_d);
            }
            x2 = x; y2 = y;
        };
        i64 yx2, yy2, px2, py2;
        sim2(s.pl[yield_p], yax, yay, yx2, yy2);
        sim2(s.pl[prio_p], pax, pay, px2, py2);
        i64 d2_now = dist2_i64(s.pl[yield_p].x, s.pl[yield_p].y, s.pl[prio_p].x, s.pl[prio_p].y);
        if (dist2_i64(yx2, yy2, px2, py2) >= 650LL * 650LL && d2_now >= 660LL * 660LL) return;

        double sep_x = double(yx2 - px2), sep_y = double(yy2 - py2);
        double sl = std::hypot(sep_x, sep_y);
        if (sl < 1.0) { sep_x = 0.0; sep_y = (yield_p == 0 ? -1.0 : 1.0); sl = 1.0; }
        double nx = double(yax) + (sep_x / sl) * 30.0;
        double ny = double(yay) + (sep_y / sl) * 30.0;
        make_full_acc(nx, ny, K.cfg.acc_max, yax, yay);
    }

    // UPGRADED 1-Step Exact Body-Touch & TICK-0 OPPONENT-SHOT BODY-BLOCK Verifier!
    void verify_nonkick_move(const CanonState& s, int who, i64& ax, i64& ay,
                             i64 mate_ax, i64 mate_ay, bool ball_heading_own_goal,
                             bool opp_kicking_now) const {
        const PState& me = s.pl[who];
        // Check if opponent is kicking RIGHT NOW and we are within tick-0 block range (~1350 units!)
        bool can_block_opp_kick = opp_kicking_now &&
                                  (dist2_i64(me.x, me.y, s.ball.x, s.ball.y) <= 1350LL * 1350LL) &&
                                  (me.x <= s.ball.x + 200);
        bool near_ball = dist2_i64(me.x + me.vx, me.y + me.vy, s.ball.x + s.ball.vx, s.ball.y + s.ball.vy) <= 1050LL * 1050LL;
        if (!near_ball && !can_block_opp_kick) return;

        i64 o2ax, o2ay, o3ax, o3ay;
        predict_opp_acc(s, 2, o2ax, o2ay);
        predict_opp_acc(s, 3, o3ax, o3ay);

        // Predict opponent's imminent shot if opp_kicking_now!
        bool opp_k[2] = {false, false};
        i64 okx[2] = {0, 0}, oky[2] = {0, 0};
        if (can_block_opp_kick) {
            // Aim toward the more open half of our goal (away from our mate GK!)
            const PState& mate = s.pl[who ^ 1];
            double aim_y = (mate.y >= 4000) ? 3350.0 : 4650.0;
            if (std::abs(mate.y - 4000) < 300) aim_y = 4000.0;
            for (int oi = 0; oi < 2; ++oi) {
                const PState& op = s.pl[2 + oi];
                if (op.cd == 0 && dist2_i64(op.x, op.y, s.ball.x, s.ball.y) <= K.cfg.kick_reach * K.cfg.kick_reach) {
                    opp_k[oi] = true;
                    make_kick(0.0 - double(s.ball.x), aim_y - double(s.ball.y), K.cfg.kick_max, K.cfg.kick_max, okx[oi], oky[oi]);
                }
            }
        }

        auto eval_move = [&](i64 cax, i64 cay) -> double {
            Game g = build_game(s);
            Action acts[4];
            acts[who].ax = cax;
            acts[who].ay = cay;
            acts[who ^ 1].ax = mate_ax;
            acts[who ^ 1].ay = mate_ay;
            acts[2].ax = -o2ax; acts[2].ay = o2ay;
            acts[3].ax = -o3ax; acts[3].ay = o3ay;
            if (opp_k[0]) { acts[2].kx = -okx[0]; acts[2].ky = oky[0]; }
            if (opp_k[1]) { acts[3].kx = -okx[1]; acts[3].ky = oky[1]; }
            int sc = g.step(acts);
            if (sc == 0) return 1e9;
            if (sc == 1) return -1e9;

            BallState bt[35];
            int bl = 0, bnc = 0;
            int res = K.predict_ball_fast(g.bx, g.by, g.bvx, g.bvy, 25, bt, bl, bnc);
            double score = 0.0;
            if (res == 1) score += 500000.0 - double(bl) * 5000.0;
            if (res == -1) score -= 500000.0 - double(bl) * 2000.0;

            bool touched = (g.touch_mask & (1u << who)) != 0;
            if (touched) {
                if ((ball_heading_own_goal || can_block_opp_kick) && res != -1) {
                    // SMOTHERED OPPONENT'S SHOT ON TICK 0 OR SAVED AN INCOMING GOAL!!
                    score += 350000.0 + double(g.bvx) * 220.0;
                } else {
                    score += double(g.bvx - s.ball.vx) * 120.0;
                    if (g.bx < 3500 && g.bvx < -200) score -= 45000.0;
                }
            }
            double diff = std::hypot(double(cax - ax), double(cay - ay));
            score -= diff * 20.0;
            return score;
        };

        double base_score = eval_move(ax, ay);
        bool need_search = (base_score < -10000.0) || ball_heading_own_goal || can_block_opp_kick ||
                           (s.ball.x > 9500) || (s.ball.x < 3200);
        if (!need_search) return;

        double best_sc = base_score;
        i64 best_ax = ax, best_ay = ay;
        for (int i = 0; i < 16; ++i) {
            double ang = double(i) * (2.0 * PI / 16.0);
            i64 cax, cay;
            make_full_acc(std::cos(ang), std::sin(ang), K.cfg.acc_max, cax, cay);
            double sc = eval_move(cax, cay);
            if (sc > best_sc + 500.0) {
                best_sc = sc;
                best_ax = cax;
                best_ay = cay;
            }
        }
        double sc0 = eval_move(0, 0);
        if (sc0 > best_sc + 500.0) {
            best_sc = sc0;
            best_ax = 0;
            best_ay = 0;
        }
        ax = best_ax;
        ay = best_ay;
    }

    void solve(const CanonState& s, Action out_act[2]) {
        out_act[0] = Action{};
        out_act[1] = Action{};

        bool is_reset = (s.t == 0) || (s.my_score != last_my_score) || (s.opp_score != last_opp_score) ||
                        (s.ball.x == K.cfg.w / 2 && s.ball.vx == 0 && s.ball.vy == 0 &&
                         s.pl[0].vx == 0 && s.pl[0].vy == 0 && s.pl[1].vx == 0 && s.pl[1].vy == 0 &&
                         s.pl[2].vx == 0 && s.pl[2].vy == 0 && s.pl[3].vx == 0 && s.pl[3].vy == 0);
        bool we_kickoff = is_reset && (dist2_i64(s.pl[0].x, s.pl[0].y, s.ball.x, s.ball.y) <= K.cfg.kick_reach * K.cfg.kick_reach);
        bool opp_kickoff = is_reset && (dist2_i64(s.pl[2].x, s.pl[2].y, s.ball.x, s.ball.y) <= K.cfg.kick_reach * K.cfg.kick_reach);

        if (is_reset) last_primary = 0;
        last_my_score = s.my_score;
        last_opp_score = s.opp_score;

        BallState btraj[MAX_SIM + 1];
        int blen = 0, bbounces = 0;
        int b_res = K.predict_ball_fast(s.ball.x, s.ball.y, s.ball.vx, s.ball.vy, MAX_SIM, btraj, blen, bbounces);

        i64 pdx[4][MAX_SIM + 1], pdy[4][MAX_SIM + 1];
        InterceptInfo ic[4];
        for (int p = 0; p < 4; ++p) {
            K.compute_drift(s.pl[p], MAX_SIM, pdx[p], pdy[p]);
            ic[p] = compute_intercept(s.pl[p], pdx[p], pdy[p], btraj, blen, MAX_SIM, p < 2);
        }

        if (opp_kickoff) {
            solve_opp_kickoff_defense(s, out_act);
            return;
        }

        int opp_best_idx = (ic[2].t_kick <= ic[3].t_kick) ? 2 : 3;
        int opp_min_t = ic[opp_best_idx].t_kick;
        int my_min_t = std::min(ic[0].t_kick, ic[1].t_kick);

        bool opp_kicking_now = (opp_min_t == 0);
        bool real_incoming_goal = (b_res == -1) && !opp_kicking_now && (blen <= opp_min_t + 1 || blen <= 10);

        int primary = last_primary;
        int secondary = primary ^ 1;
        if (we_kickoff) {
            primary = 0;
            secondary = 1;
        } else {
            bool opp_decisive = (opp_min_t + 2 < my_min_t);
            auto assign_cost = [&](int p_prim) -> double {
                int p_sec = p_prim ^ 1;
                double cost = 0.0;
                double d_sec_goal = dist2d(double(s.pl[p_sec].x), double(s.pl[p_sec].y), 700.0, 4000.0);

                if (opp_decisive && !real_incoming_goal) {
                    cost += d_sec_goal * 0.65;
                    cost += double(ic[p_prim].t_kick) * 85.0;
                    if (p_prim != last_primary) cost += 160.0;
                } else {
                    cost += double(ic[p_prim].t_kick) * 170.0;
                    cost += d_sec_goal * 0.14;
                    if (p_prim != last_primary) cost += 180.0;

                    if (ic[p_prim].t_kick < opp_min_t && ic[p_prim].t_kick + 1 < ic[p_sec].t_kick && s.ball.x < 5000) {
                        cost -= 500.0;
                    }

                    bool p_prim_is_in_goal = (s.pl[p_prim].x < 2200 && std::abs(s.pl[p_prim].y - 4000) < 2200);
                    bool p_sec_is_far = (s.pl[p_sec].x > 4200);
                    if (p_prim_is_in_goal && p_sec_is_far && ic[p_prim].t_kick >= opp_min_t && s.ball.x > 2500) {
                        cost += 2200.0;
                    }
                }

                if (real_incoming_goal) {
                    bool can_p = (ic[p_prim].t_kick < blen || ic[p_prim].t_touch <= blen);
                    bool can_s = (ic[p_sec].t_kick < blen || ic[p_sec].t_touch <= blen);
                    if (can_s && !can_p) cost -= 5000.0;
                    else if (can_p && !can_s) cost += 5000.0;
                }
                return cost;
            };
            primary = (assign_cost(0) <= assign_cost(1)) ? 0 : 1;
            secondary = primary ^ 1;
        }
        last_primary = primary;

        bool losing_late = (s.my_score < s.opp_score && s.left <= 180);
        bool winning_late = (s.my_score > s.opp_score && s.left <= 140);

        // 5. SECONDARY (Velocity-Aware Minimax GK / Explosive Attacking Support)
        bool sec_saving = false;
        if (real_incoming_goal) {
            i64 sax, say;
            sec_saving = compute_shot_save(s, secondary, btraj, blen, pdx[secondary], pdy[secondary], sax, say);
            out_act[secondary].ax = sax;
            out_act[secondary].ay = say;
            out_act[secondary].msg = 20;
        } else {
            bool clean_attack = (!winning_late) &&
                                (ic[primary].t_kick <= MAX_SIM) &&
                                (ic[primary].t_kick + 3 <= opp_min_t) &&
                                (ic[primary].kx > 6000) &&
                                (s.ball.x > 5200);
            if (losing_late && s.ball.x > 4200 && ic[primary].t_kick <= opp_min_t + 2) {
                clean_attack = true;
            }

            if (clean_attack) {
                double sup_x = losing_late ? clampd(double(ic[primary].kx) + 1000.0, 6800.0, 10000.0)
                                           : (ic[primary].kx > 8000 && ic[primary].t_kick + 4 <= opp_min_t
                                              ? clampd(double(ic[primary].kx) - 650.0, 6400.0, 9500.0)
                                              : clampd(double(ic[primary].kx) - 1250.0, 4400.0, 8400.0));
                double sup_y = (ic[primary].ky < 4000) ? 5450.0 : 2550.0;
                if (std::abs(double(ic[primary].ky) - 4000.0) < 900.0) {
                    const PState& opp_gk = (s.pl[2].x >= s.pl[3].x) ? s.pl[2] : s.pl[3];
                    sup_y = (opp_gk.y >= 4000) ? 2550.0 : 5450.0;
                }
                K.clamp_player_pos(sup_x, sup_y, 500.0);
                K.steer_arrive(s.pl[secondary], sup_x, sup_y, out_act[secondary].ax, out_act[secondary].ay);
                out_act[secondary].msg = 30;
            } else {
                double tx = double(s.ball.x), ty = double(s.ball.y);
                int t_shot = 4;
                bool opp_threat = (opp_min_t <= my_min_t + 2 && opp_min_t <= 28);
                if (opp_threat) {
                    tx = double(ic[opp_best_idx].kx);
                    ty = double(ic[opp_best_idx].ky);
                    t_shot = opp_min_t;
                } else {
                    int look = std::min(blen, 5);
                    tx = double(btraj[look].x);
                    ty = double(btraj[look].y);
                    t_shot = look;
                }
                solve_goalkeeper(s, secondary, tx, ty, t_shot, opp_threat, out_act[secondary].ax, out_act[secondary].ay);
                out_act[secondary].msg = 40;
            }
        }

        // 6. PRIMARY (Ball Chaser / Rebound Crasher / Smart Cross-Box Marker / Goal-Side Presser)
        if (real_incoming_goal && !sec_saving) {
            i64 pax, pay;
            compute_shot_save(s, primary, btraj, blen, pdx[primary], pdy[primary], pax, pay);
            out_act[primary].ax = pax;
            out_act[primary].ay = pay;
            out_act[primary].msg = 21;
        } else if (we_kickoff) {
            out_act[primary].ax = K.cfg.acc_max;
            out_act[primary].ay = 0;
            out_act[primary].msg = 1;
        } else if (b_res == 1 && s.ball.x > 6500 && s.pl[primary].x > 5200 && s.pl[secondary].x < 4500) {
            // REBOUND CRASHER: Our shot is flying toward opponent's goal!
            // Crash the slot for a free tap-in rebound if their goalie saves it!
            double reb_x = clampd(double(s.pl[primary].x) + 1200.0, 8200.0, 9900.0);
            double reb_y = clampd(4000.0 + (double(btraj[blen].y) - 4000.0) * 0.4, 3000.0, 5000.0);
            K.steer_arrive(s.pl[primary], reb_x, reb_y, out_act[primary].ax, out_act[primary].ay);
            out_act[primary].msg = 55;
        } else if (ic[primary].t_kick <= opp_min_t + 2 && ic[primary].t_kick <= MAX_SIM) {
            int tk = ic[primary].t_kick;
            double bx_t = double(ic[primary].kx);
            double by_t = double(ic[primary].ky);
            double tx = bx_t, ty = by_t;
            if (tk >= 2 && tk + 2 < opp_min_t) {
                double gx = double(K.cfg.w) - bx_t, gy = 4000.0 - by_t;
                double gl = std::hypot(gx, gy);
                if (gl > 1.0) {
                    double ox = bx_t - (gx / gl) * 290.0;
                    double oy = by_t - (gy / gl) * 290.0;
                    K.clamp_player_pos(ox, oy, 330.0);
                    double d_behind = dist2d(ox, oy, double(pdx[primary][tk]), double(pdy[primary][tk]));
                    if (d_behind <= K.R_own[tk] + 160.0) {
                        tx = ox;
                        ty = oy;
                    }
                }
            }
            K.steer_intercept(s.pl[primary], tx, ty, tk, out_act[primary].ax, out_act[primary].ay);
            out_act[primary].msg = 50;
        } else {
            int to = std::min(opp_min_t, MAX_SIM);
            double ox = (opp_min_t <= MAX_SIM) ? double(ic[opp_best_idx].kx) : double(s.ball.x);
            double oy = (opp_min_t <= MAX_SIM) ? double(ic[opp_best_idx].ky) : double(s.ball.y);
            const PState& opp_other = s.pl[opp_best_idx ^ 1];

            // EXPANDED CROSS-BOX MARKER: shut down 2v1 cross-box one-timers!
            bool cross_pass_danger = (ox < 5000.0) && (std::abs(oy - 4000.0) > 1300.0) &&
                                     (ic[primary].t_kick > opp_min_t + 2) &&
                                     (opp_other.x < 4800) &&
                                     ((oy < 4000.0 && opp_other.y > 4100) || (oy > 4000.0 && opp_other.y < 3900));
            if (cross_pass_danger) {
                // Sit right on the passing/shooting lane in front of opp_other!
                double mx = 0.60 * double(opp_other.x) + 0.40 * std::max(ox, 900.0);
                double my = 0.62 * double(opp_other.y) + 0.38 * 4000.0;
                mx = clampd(mx, 750.0, 3200.0);
                K.clamp_player_pos(mx, my, 340.0);
                K.steer_arrive(s.pl[primary], mx, my, out_act[primary].ax, out_act[primary].ay);
                out_act[primary].msg = 65;
            } else {
                // Goal-side pressing / shot-lane interception!
                // If beaten and behind the carrier in our half, aim deeper goal-side so we cut off their shot/rebound!
                double offset = (s.pl[primary].x > ox + 450 && ic[primary].t_kick > opp_min_t + 3 && ox < 6500) ? 700.0 : 350.0;
                double vx = 0.0 - ox, vy = 4000.0 - oy;
                double vl = std::hypot(vx, vy);
                double tx = ox, ty = oy;
                if (vl > 1.0) {
                    tx = ox + (vx / vl) * offset;
                    ty = oy + (vy / vl) * offset;
                    K.clamp_player_pos(tx, ty, 330.0);
                }
                K.steer_intercept(s.pl[primary], tx, ty, std::max(1, to), out_act[primary].ax, out_act[primary].ay);
                out_act[primary].msg = 60;
            }
        }

        if (!real_incoming_goal && !we_kickoff) {
            if (out_act[secondary].msg == 40 && s.pl[secondary].x > 1600) {
                avoid_teammate_bump(s, primary, secondary, out_act[primary].ax, out_act[primary].ay,
                                    out_act[secondary].ax, out_act[secondary].ay);
            } else {
                avoid_teammate_bump(s, secondary, primary, out_act[secondary].ax, out_act[secondary].ay,
                                    out_act[primary].ax, out_act[primary].ay);
            }
        }

        // 7. KICK DECISIONS + TELEPATHIC RECEIVER LAUNCH
        bool can_kick[2];
        for (int p = 0; p < 2; ++p) {
            can_kick[p] = (s.pl[p].cd == 0) &&
                          (dist2_i64(s.pl[p].x, s.pl[p].y, s.ball.x, s.ball.y) <= K.cfg.kick_reach * K.cfg.kick_reach);
        }

        int kicker = -1;
        ShotEval chosen_ev;
        if (can_kick[0] && can_kick[1]) {
            ShotEval e0 = find_best_kick(s, 0, out_act[0].ax, out_act[0].ay, out_act[1].ax, out_act[1].ay, we_kickoff);
            ShotEval e1 = find_best_kick(s, 1, out_act[1].ax, out_act[1].ay, out_act[0].ax, out_act[0].ay, we_kickoff);
            if (e0.value >= e1.value) {
                if (!e0.is_hold) { kicker = 0; chosen_ev = e0; out_act[0].kx = e0.kx; out_act[0].ky = e0.ky; }
            } else {
                if (!e1.is_hold) { kicker = 1; chosen_ev = e1; out_act[1].kx = e1.kx; out_act[1].ky = e1.ky; }
            }
        } else if (can_kick[0] || can_kick[1]) {
            int p = can_kick[0] ? 0 : 1;
            ShotEval ev = find_best_kick(s, p, out_act[p].ax, out_act[p].ay,
                                         out_act[p ^ 1].ax, out_act[p ^ 1].ay, we_kickoff);
            bool already_scoring_unblockable = false;
            if (b_res == 1 && !we_kickoff) {
                double min_c = 1e9;
                for (int k = 1; k <= blen; ++k) {
                    const BallState& b = btraj[k];
                    for (int op = 2; op < 4; ++op) {
                        double d = dist2d(double(b.x), double(b.y), double(pdx[op][k]), double(pdy[op][k]));
                        double r = (k >= s.pl[op].cd) ? double(K.cfg.kick_reach) : double(K.cfg.rp + K.cfg.rb);
                        double c = d - (K.R_opp[k] + r);
                        if (c < min_c) min_c = c;
                    }
                }
                if (min_c > 40.0 && (!ev.scores_for_us || ev.min_opp_clearance <= min_c)) {
                    already_scoring_unblockable = true;
                }
            }

            if (!already_scoring_unblockable && !ev.is_hold && (ev.kx != 0 || ev.ky != 0)) {
                kicker = p;
                chosen_ev = ev;
                out_act[p].kx = ev.kx;
                out_act[p].ky = ev.ky;
            }
        }

        if (kicker >= 0 && !chosen_ev.scores_for_us && chosen_ev.best_my_who >= 0 &&
            chosen_ev.best_my_t <= chosen_ev.best_opp_t + 1 && chosen_ev.best_my_t <= MAX_SIM) {
            int rcv = chosen_ev.best_my_who;
            if (rcv != kicker) {
                if (dist2_i64(s.pl[rcv].x, s.pl[rcv].y, s.ball.x, s.ball.y) > 950LL * 950LL) {
                    K.steer_intercept(s.pl[rcv], double(chosen_ev.recv_x), double(chosen_ev.recv_y),
                                      std::max(1, chosen_ev.best_my_t), out_act[rcv].ax, out_act[rcv].ay);
                    out_act[rcv].msg = 70;
                }
            } else {
                i64 nax, nay;
                K.steer_intercept(s.pl[kicker], double(chosen_ev.recv_x), double(chosen_ev.recv_y),
                                  std::max(1, chosen_ev.best_my_t), nax, nay);
                i64 bnx = s.ball.x + chosen_ev.kx, bny = s.ball.y + chosen_ev.ky;
                i64 pnx = s.pl[kicker].x + s.pl[kicker].vx + nax;
                i64 pny = s.pl[kicker].y + s.pl[kicker].vy + nay;
                if (dist2_i64(bnx, bny, pnx, pny) > 470LL * 470LL) {
                    out_act[kicker].ax = nax;
                    out_act[kicker].ay = nay;
                }
            }
        }

        // 8. 1-Step Exact Body-Touch & Tick-0 Opponent-Shot Body-Block Verifier
        for (int p = 0; p < 2; ++p) {
            if (p != kicker) {
                verify_nonkick_move(s, p, out_act[p].ax, out_act[p].ay,
                                    out_act[p ^ 1].ax, out_act[p ^ 1].ay,
                                    real_incoming_goal, opp_kicking_now);
            }
        }
    }
};

}  // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    std::string magic;
    i64 ver = 0;
    Config cfg;
    i64 idx = 0, step_ms = 10, first_ms = 1000;
    if (!(std::cin >> magic >> ver)) return 0;
    std::cin >> cfg.w >> cfg.h >> cfg.goal >> cfg.chamfer >> cfg.rp >> cfg.rb;
    std::cin >> cfg.acc_max >> cfg.pf_n >> cfg.pf_d >> cfg.bf_n >> cfg.bf_d;
    std::cin >> cfg.kick_max >> cfg.kick_reach >> cfg.kick_cooldown;
    std::cin >> cfg.e_wall_n >> cfg.e_wall_d >> cfg.e_ball_n >> cfg.e_ball_d >> cfg.e_pp_n >> cfg.e_pp_d;
    std::cin >> cfg.steps >> cfg.stall >> cfg.msg_max;
    std::cin >> idx >> step_ms >> first_ms;

    BotEngine engine;
    engine.init(cfg);

    i64 T, LEFT, MY, OPP, MATE_MSG;
    i64 bx, by, bvx, bvy;
    PState raw[4];
    while (std::cin >> T >> LEFT >> MY >> OPP >> MATE_MSG >> bx >> by >> bvx >> bvy) {
        for (int i = 0; i < 4; ++i) {
            std::cin >> raw[i].x >> raw[i].y >> raw[i].vx >> raw[i].vy >> raw[i].cd;
        }
        CanonState cs;
        cs.t = T;
        cs.left = LEFT;
        cs.my_score = MY;
        cs.opp_score = OPP;
        cs.ball = {bx, by, bvx, bvy};
        if (idx == 0) {
            cs.pl[0] = raw[0];
            cs.pl[1] = raw[1];
        } else {
            cs.pl[0] = raw[1];
            cs.pl[1] = raw[0];
        }
        cs.pl[2] = raw[2];
        cs.pl[3] = raw[3];

        Action acts[2];
        engine.solve(cs, acts);
        const Action& mine = acts[idx == 0 ? 0 : 1];
        std::cout << mine.ax << ' ' << mine.ay << ' ' << mine.kx << ' ' << mine.ky << ' ' << mine.msg << '\n' << std::flush;
    }
    return 0;
}
