// 2v2 Soccer AI - Version 1 (Exact Physics & Canonical Joint Team Planner)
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

struct Vec2 {
    double x = 0, y = 0;
};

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

// Convert continuous desired acceleration to exact integer vector within acc_max
inline void make_acc(double dx, double dy, i64 acc_max, i64& ax, i64& ay) {
    double len = std::hypot(dx, dy);
    if (len < 1e-6) {
        ax = ay = 0;
        return;
    }
    double scale = len > double(acc_max) ? (double(acc_max) / len) : 1.0;
    ax = std::llround(dx * scale);
    ay = std::llround(dy * scale);
    // Ensure integer length <= acc_max without losing magnitude unnecessarily
    while (ax * ax + ay * ay > acc_max * acc_max) {
        if (std::abs(ax) >= std::abs(ay)) ax += (ax > 0 ? -1 : 1);
        else ay += (ay > 0 ? -1 : 1);
    }
}

// Full-power acceleration along direction (dx, dy)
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

// Make integer kick vector with exact length <= max_speed (trying to match target speed)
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

    i64 R_exact[MAX_SIM + 1] = {};      // max distance from zero vel in T steps
    double R_own[MAX_SIM + 1] = {};     // slightly conservative reach for our planning
    double R_opp[MAX_SIM + 1] = {};     // slightly generous reach for opponent blocking
    double stop_v_for_dist[4001] = {};  // optimal desired speed to stop at distance d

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

        // Precompute exact 1D braking curve:
        // For each initial speed v (0..400), compute minimum stopping distance
        // when applying -acc_max every step until stopped.
        std::vector<int> stop_dist(420, 0);
        for (int v0 = 1; v0 < 420; ++v0) {
            i64 v = v0;
            i64 d = 0;
            while (v > 0) {
                i64 mv = std::max<i64>(0, v - cfg.acc_max);
                d += mv;
                v = tdiv(mv * cfg.pf_n, cfg.pf_d);
            }
            stop_dist[v0] = int(d);
        }
        int cur_v = 0;
        for (int d = 0; d <= 4000; ++d) {
            while (cur_v + 1 < 400 && stop_dist[cur_v + 1] <= d) ++cur_v;
            stop_v_for_dist[d] = double(cur_v);
        }
    }

    // Fast exact ball trajectory without heap allocation.
    // traj[0] = initial state, traj[k] = state after k steps (start of tick t+k).
    // Returns +1 if scores right (us), -1 if scores left (opp), 0 otherwise.
    // out_len = last valid index in traj (so indices 0..out_len are valid).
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

    // Exact free-drift trajectory for a player (no acceleration, includes wall clamp).
    void compute_drift(const PState& p, int max_steps, i64* dx, i64* dy) const {
        i64 x = p.x, y = p.y, vx = p.vx, vy = p.vy;
        dx[0] = x;
        dy[0] = y;
        for (int k = 1; k <= max_steps; ++k) {
            x += vx;
            y += vy;
            wall_collide(walls, nwalls, gy0, gy1, false, cfg.rp, 0, 1, x, y, vx, vy);
            vx = tdiv(vx * cfg.pf_n, cfg.pf_d);
            vy = tdiv(vy * cfg.pf_n, cfg.pf_d);
            dx[k] = x;
            dy[k] = y;
        }
    }

    // Drift-compensated minimum-time steering to arrive at (tx, ty) in T steps (or as fast as possible).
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
            // Exact 1-step arrival
            make_acc(ex, ey, cfg.acc_max, ax, ay);
        } else {
            make_full_acc(ex, ey, cfg.acc_max, ax, ay);
        }
    }

    // Smooth arrive-and-stop controller (zero overshoot, snaps to stationary target).
    void steer_arrive(const PState& p, double tx, double ty, i64& ax, i64& ay) const {
        double ex = tx - double(p.x);
        double ey = ty - double(p.y);
        double d = std::hypot(ex, ey);
        if (d < 1.0) {
            make_acc(-double(p.vx), -double(p.vy), cfg.acc_max, ax, ay);
            return;
        }
        // Check if we can arrive in 1 step
        double next_ex = tx - double(p.x + p.vx);
        double next_ey = ty - double(p.y + p.vy);
        if (std::hypot(next_ex, next_ey) <= double(cfg.acc_max)) {
            make_acc(next_ex, next_ey, cfg.acc_max, ax, ay);
            return;
        }
        // Desired velocity magnitude from exact braking table
        int di = int(clampd(d, 0.0, 4000.0));
        double v_des = (d > 4000.0) ? 390.0 : stop_v_for_dist[di];
        // Slightly boost when far so we cruise at max speed
        if (d > 1050.0) v_des = 400.0;
        double dvx = (ex / d) * v_des - double(p.vx);
        double dvy = (ey / d) * v_des - double(p.vy);
        make_acc(dvx, dvy, cfg.acc_max, ax, ay);
    }

    // Clamp a point inside the legal player field (including chamfers).
    void clamp_player_pos(double& x, double& y, double margin = 320.0) const {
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
    PState pl[4];  // 0: my idx0, 1: my idx1, 2: opp0, 3: opp1
};

struct ShotEval {
    bool scores_for_us = false;
    bool scores_for_opp = false;
    int goal_t = 999;
    int bounces = 0;
    double min_opp_clearance = -1e9;     // >0 means unblockable (tick-1 opp reaction)
    double min_opp_pess_clear = -1e9;    // >0 means unblockable even with tick-0 guess
    double min_mate_dist = 1e9;          // avoid hitting our own teammate
    bool self_hit = false;
    i64 goal_y = 4000;
    // Post-kick race info (when not immediate goal)
    int best_my_t = 999;
    int best_my_who = -1;
    int best_opp_t = 999;
    i64 recv_x = 6000, recv_y = 4000;
    double value = -1e18;
    i64 kx = 0, ky = 0;
};

class BotEngine {
public:
    Kinematics K;
    int last_primary = 0;  // synced deterministic hysteresis (updated only from public CanonState!)
    i64 last_t = -1;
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

    // Compute exact intercept times for player p against a ball trajectory
    InterceptInfo compute_intercept(const PState& p, const i64* dx, const i64* dy,
                                    const BallState* btraj, int blen, bool conservative) const {
        InterceptInfo info;
        const double reach_kick = conservative ? double(K.cfg.kick_reach - 8) : double(K.cfg.kick_reach);
        const double reach_touch = conservative ? double(K.cfg.rp + K.cfg.rb - 10) : double(K.cfg.rp + K.cfg.rb);
        const double* R = conservative ? K.R_own : K.R_opp;

        for (int k = 0; k <= MAX_SIM; ++k) {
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

    // Predict reasonable step-0 opponent acceleration (used to estimate tick-0 opponent move)
    void predict_opp_acc(const CanonState& s, int opp_idx, i64& ax, i64& ay) const {
        const PState& op = s.pl[opp_idx];
        const PState& other = s.pl[opp_idx ^ 1];
        double d_me = dist2d(double(op.x), double(op.y), double(s.ball.x), double(s.ball.y));
        double d_ot = dist2d(double(other.x), double(other.y), double(s.ball.x), double(s.ball.y));
        if (d_me <= d_ot) {
            // Likely chasing the ball
            make_full_acc(double(s.ball.x + s.ball.vx - op.x), double(s.ball.y + s.ball.vy - op.y), K.cfg.acc_max, ax, ay);
        } else {
            // Likely defending their goal around (11000, 4000)
            double gy = clampd(double(s.ball.y), 3300.0, 4700.0);
            make_acc(11000.0 - double(op.x) - double(op.vx), gy - double(op.y) - double(op.vy), K.cfg.acc_max, ax, ay);
        }
    }

    // Quick estimate of how dangerous a shot from (sx, sy) is against two defenders at (o2, o3)
    double shot_threat_from(double sx, double sy, const PState& o2, const PState& o3) const {
        double dx_goal = double(K.cfg.w) - sx;
        if (dx_goal < 100.0) return 5000.0;
        double best = -1e9;
        // Check 5 goal targets (direct) + 2 bank shots
        static const double targets[5] = {3150.0, 3550.0, 4000.0, 4450.0, 4850.0};
        for (double gy : targets) {
            double dist_g = std::hypot(dx_goal, gy - sy);
            // Approximate travel time at speed 800 with 0.97 decay
            double arg = 1.0 - dist_g * 0.03 / 800.0;
            if (arg <= 0.05) continue;
            double tg = std::log(arg) / std::log(0.97);
            if (tg > 30.0) continue;
            // Check distance of each defender to ray segment
            double min_clear = 1e9;
            for (const PState* op : {&o2, &o3}) {
                // Project opponent onto segment (sx,sy) -> (12000,gy)
                double vx = dx_goal, vy = gy - sy;
                double tproj = ((double(op->x) - sx) * vx + (double(op->y) - sy) * vy) / (vx * vx + vy * vy);
                if (tproj < 0.0 || tproj > 1.0) continue;
                double px = sx + tproj * vx, py = sy + tproj * vy;
                double tb = tg * tproj;
                int ti = std::max(0, std::min(MAX_SIM, int(std::round(tb))));
                double perp = std::hypot(double(op->x) - px, double(op->y) - py);
                double clear = perp - (K.R_opp[std::max(0, ti - 1)] + 450.0);
                if (clear < min_clear) min_clear = clear;
            }
            double sc = min_clear - tg * 35.0;
            if (sc > best) best = sc;
        }
        return best;
    }

    // Evaluate a specific candidate kick (kx, ky) by kicker `who` (0 or 1), with exact step-0 Game::step!
    ShotEval evaluate_kick(const CanonState& s, int who, i64 kx, i64 ky,
                           i64 my_ax, i64 my_ay, i64 mate_ax, i64 mate_ay,
                           i64 opp2_ax, i64 opp2_ay, i64 opp3_ax, i64 opp3_ay,
                           bool opp_can_kick[2], i64 opp_kick_x[2], i64 opp_kick_y[2],
                           bool deep_eval) const {
        ShotEval ev;
        ev.kx = kx;
        ev.ky = ky;

        // Run exact 1-step physics via soccer::Game
        Game g = build_game(s);
        Action acts[4];
        acts[who].ax = my_ax;
        acts[who].ay = my_ay;
        acts[who].kx = kx;
        acts[who].ky = ky;
        acts[who ^ 1].ax = mate_ax;
        acts[who ^ 1].ay = mate_ay;
        // Note: Game::step flips ax, kx for team B (indices 2, 3)!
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

        // Check if ball collided with kicker on step 0 (unexpected deflection)
        if (g.touch_mask & (1u << who)) {
            // Check if touch happened after kick (step 5.3 replaces touch_mask if ball collided)
            // Actually touch_mask is set to kicker on kick AND overwritten if ball_players triggers.
            // Check velocity angle mismatch to detect unwanted self-bounce
            i64 ekx = kx, eky = ky;
            soccer::clamp_len(ekx, eky, K.cfg.kick_max);
            i64 dot = g.bvx * ekx + g.bvy * eky;
            if (dot < 0 || (g.bvx * g.bvx + g.bvy * g.bvy) * 4 < (ekx * ekx + eky * eky)) {
                ev.self_hit = true;
            }
        }

        // Predict subsequent ball trajectory from step 1 onward (step 1 = traj[0])
        BallState btraj[MAX_SIM + 1];
        int blen = 0, bounces = 0;
        int sim_steps = deep_eval ? 45 : 32;
        int res = K.predict_ball_fast(g.bx, g.by, g.bvx, g.bvy, sim_steps, btraj, blen, bounces);
        ev.bounces = bounces;

        // Post-step-0 player states (at tick t+1)
        PState p1[4];
        i64 pdx[4][MAX_SIM + 1], pdy[4][MAX_SIM + 1];
        int drift_len = std::min(sim_steps, std::max(blen + 4, 24));
        for (int p = 0; p < 4; ++p) {
            p1[p] = {g.px[p], g.py[p], g.pvx[p], g.pvy[p], g.cd[p]};
            K.compute_drift(p1[p], drift_len, pdx[p], pdy[p]);
        }

        // Also compute tick-0 drift for opponents (pessimistic: what if opponent guessed our kick on tick 0?)
        i64 opp_dx0[2][MAX_SIM + 1], opp_dy0[2][MAX_SIM + 1];
        if (res == 1) {
            K.compute_drift(s.pl[2], std::min(blen + 2, MAX_SIM), opp_dx0[0], opp_dy0[0]);
            K.compute_drift(s.pl[3], std::min(blen + 2, MAX_SIM), opp_dx0[1], opp_dy0[1]);
        }

        if (res == -1) {
            // Own goal!! Terrible!
            ev.scores_for_opp = true;
            ev.value = -5e8 + double(blen) * 1000.0;
            return ev;
        }

        if (res == 1) {
            // Shot enters opponent's goal at total tick T_goal = blen + 1!
            ev.scores_for_us = true;
            ev.goal_t = blen + 1;
            ev.goal_y = btraj[blen].y;

            double min_clear = 1e9;
            double min_pess = 1e9;
            double min_mate = 1e9;
            const PState& mate1 = p1[who ^ 1];

            // Check every tick k=0..blen (corresponding to total tick t + 1 + k)
            for (int k = 0; k <= blen; ++k) {
                const BallState& b = btraj[k];
                // Once ball crosses past opponent goal line (or past x=11850), check before crossing
                bool past_line = (b.x > K.cfg.w);
                if (past_line && k == blen) {
                    // On goal-crossing tick, ball_players runs BEFORE goal check!
                    // Opponent can still block if they are at x < b.x (i.e. inside field) and dist < 450,
                    // though pushing from behind might push it in; conservatively still check dist < 450!
                }

                // Teammate obstruction check (don't blast into teammate!)
                double dm = dist2d(double(b.x), double(b.y), double(pdx[who ^ 1][k]), double(pdy[who ^ 1][k]));
                if (dm < min_mate) min_mate = dm;

                // Opponent reaction from tick 1 (k steps of acceleration from p1[op])
                for (int oi = 0; oi < 2; ++oi) {
                    int op = 2 + oi;
                    double d1 = dist2d(double(b.x), double(b.y), double(pdx[op][k]), double(pdy[op][k]));
                    // Opponent can kick (reach 500) if cd <= k, or body-block (reach 450)
                    double opp_reach = (k >= p1[op].cd) ? double(K.cfg.kick_reach) : double(K.cfg.rp + K.cfg.rb);
                    // Wait: if ball is already past x = 11700 and opp can't kick (body block only),
                    // hitting from left pushes it IN; still keep conservative 450 for safety unless cd > k
                    double c1 = d1 - (K.R_opp[k] + opp_reach);
                    if (c1 < min_clear) min_clear = c1;

                    // Pessimistic: opponent accelerated optimally from tick 0 (k+1 steps!)
                    double d0 = dist2d(double(b.x), double(b.y), double(opp_dx0[oi][k + 1]), double(opp_dy0[oi][k + 1]));
                    double opp_reach0 = (k + 1 >= s.pl[op].cd) ? double(K.cfg.kick_reach) : double(K.cfg.rp + K.cfg.rb);
                    double c0 = d0 - (K.R_opp[k + 1] + opp_reach0);
                    if (c0 < min_pess) min_pess = c0;
                }
            }

            ev.min_opp_clearance = min_clear;
            ev.min_opp_pess_clear = min_pess;
            ev.min_mate_dist = min_mate;

            // Score this shot!
            double mate_pen = (min_mate < 480.0) ? -300000.0 : (min_mate < 700.0 ? -5000.0 : 0.0);
            double self_pen = ev.self_hit ? -50000.0 : 0.0;
            // Margin away from goal posts [3000, 5000] (avoid razor-edge rounding misses)
            double post_margin = std::min(double(ev.goal_y - K.gy0), double(K.gy1 - ev.goal_y));
            double post_bonus = std::min(post_margin, 250.0) * 1.5;

            if (min_pess > 20.0) {
                // 100% mathematically guaranteed unblockable even if opp predicted our shot!
                ev.value = 10000000.0 + std::min(min_pess, 1500.0) * 50.0 + std::min(min_clear, 1500.0) * 20.0
                           - double(ev.goal_t) * 1500.0 - double(bounces) * 400.0 + post_bonus + mate_pen + self_pen;
            } else if (min_clear > 20.0) {
                // Unblockable against optimal tick-1 reaction!
                ev.value = 5000000.0 + std::min(min_clear, 1500.0) * 80.0 + min_pess * 15.0
                           - double(ev.goal_t) * 1200.0 - double(bounces) * 350.0 + post_bonus + mate_pen + self_pen;
            } else if (min_clear > -180.0) {
                // Very tight/dangerous shot that forces goalie to dive at absolute limit (and creates rebounds!)
                ev.value = 400000.0 + min_clear * 600.0 - double(ev.goal_t) * 500.0
                           - double(bounces) * 200.0 + post_bonus + mate_pen + self_pen;
            } else {
                // Easily blocked shot - treat as poor unless nothing better
                ev.value = -50000.0 + min_clear * 100.0 - double(ev.goal_t) * 200.0 + mate_pen + self_pen;
            }
            return ev;
        }

        // Non-scoring kick: evaluate as Pass, Self-Pass / Dribble, Wall-Setup, or Clearance!
        if (!deep_eval) {
            // Fast heuristic score for coarse pass
            ev.value = -1e8;
            return ev;
        }

        InterceptInfo ic[4];
        for (int p = 0; p < 4; ++p) {
            bool cons = (p < 2);
            ic[p] = compute_intercept(p1[p], pdx[p], pdy[p], btraj, std::min(blen, drift_len), cons);
        }

        int my_t = std::min(ic[0].t_kick, ic[1].t_kick);
        int my_who = (ic[0].t_kick <= ic[1].t_kick) ? 0 : 1;
        int opp_t = std::min(ic[2].t_kick, ic[3].t_kick);
        int opp_touch_t = std::min(ic[2].t_touch, ic[3].t_touch);
        int opp_eff = std::min(opp_t, opp_touch_t + 1);

        ev.best_my_t = my_t + 1;
        ev.best_my_who = my_who;
        ev.best_opp_t = opp_eff + 1;

        i64 rx = (my_t <= opp_eff && my_t <= MAX_SIM) ? ic[my_who].kx : btraj[std::min(blen, std::min(opp_eff, drift_len))].x;
        i64 ry = (my_t <= opp_eff && my_t <= MAX_SIM) ? ic[my_who].ky : btraj[std::min(blen, std::min(opp_eff, drift_len))].y;
        ev.recv_x = rx;
        ev.recv_y = ry;

        double val = 0.0;
        if (ev.self_hit) val -= 30000.0;

        // Strong safety check: never kick toward our own goal if dangerous!
        double min_x_seen = double(g.bx);
        bool near_own_goal = false;
        for (int k = 0; k <= std::min(blen, 18); ++k) {
            if (btraj[k].x < min_x_seen) min_x_seen = double(btraj[k].x);
            if (btraj[k].x < 1800 && btraj[k].y > 2200 && btraj[k].y < 5800) near_own_goal = true;
        }
        if (near_own_goal && g.bvx < -100 && my_t >= opp_eff) {
            val -= 120000.0;
        }
        // Avoid blasting directly into our own goal mouth even if we think we reach it
        if (min_x_seen < 900 && g.bvx < -200 && std::abs(g.by - 4000) < 1600) {
            val -= 80000.0;
        }

        int margin = opp_eff - my_t;  // >0 means we win the ball first!
        if (my_t <= MAX_SIM && margin >= 1) {
            // WE KEEP POSSESSION! (Either pass to mate, or controlled self-pass / wall-pass!)
            bool is_pass = (my_who != who);
            val += 60000.0;
            val += std::min(margin, 12) * 3200.0;  // clean margin over opponents
            val += (double(rx) - double(s.ball.x)) * 8.0;  // forward progress
            val += double(rx) * 6.0;  // attacking zone value

            // Estimate opponent positions at reception time (approximate)
            int rt = std::min(my_t, drift_len);
            PState o2_est = {pdx[2][rt], pdy[2][rt], 0, 0, 0};
            PState o3_est = {pdx[3][rt], pdy[3][rt], 0, 0, 0};
            double threat = shot_threat_from(double(rx), double(ry), o2_est, o3_est);
            val += clampd(threat, -1200.0, 2500.0) * 14.0;

            // Bonus for good pass to teammate in attacking zone (breaks defense!)
            if (is_pass && rx > 4000 && my_t <= 16) {
                val += 14000.0;
                // Extra bonus if switching wings (draws goalie across!)
                if ((s.ball.y < 4000 && ry > 4200) || (s.ball.y > 4000 && ry < 3800)) {
                    val += 8000.0;
                }
            }
            // Bonus for fast self-dribble / wall-pass when advancing cleanly
            if (!is_pass && rx > s.ball.x + 500 && my_t <= 12) {
                val += 6000.0;
            }
            // Penalize slow reception or getting stuck deep in corners near own goal
            val -= double(my_t) * 600.0;
            if (rx < 2200 && std::abs(ry - 4000) < 1500) val -= 25000.0;
            // Mild penalty for very dead corners near opponent's back wall if too tight to shoot
            if (rx > 11300 && (ry < 1600 || ry > 6400)) val -= 6000.0;
        } else if (my_t <= MAX_SIM && margin == 0) {
            // 50/50 race
            val += 10000.0 + double(rx) * 5.0 - double(my_t) * 400.0;
            if (rx < 4000) val -= 30000.0;
        } else {
            // Opponent reaches ball first -> evaluate as a clearance / pressure ball!
            val -= 20000.0;
            // Good clearance pushes ball FAR upfield, away from center of our goal, toward wings/opp half!
            val += double(rx) * 7.5;
            val += std::min(opp_eff, 25) * 1400.0;  // buying time for our defense to set up!
            // Prefer pushing to wide wings rather than center when clearing
            double wing_dist = std::abs(double(ry) - 4000.0);
            if (rx < 7000) val += wing_dist * 2.5;
            // Big penalty if opponent immediately gets a dangerous shot at our goal!
            if (rx < 5000) {
                val -= (5000.0 - double(rx)) * 18.0;
            }
            if (opp_eff <= 3 && rx < 7500) {
                // Immediate interception right into opponent's feet!
                val -= 40000.0;
            }
        }

        // Extra bonus if ball ends up close to opponent goal mouth (rebound / chaos pressure!)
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

    // Main Kick Solver: searches direct shots, bank shots (360/forward sweep + refinement),
    // passes to teammate, wall self-passes, dribbles, and clearances.
    ShotEval find_best_kick(const CanonState& s, int who,
                            i64 my_ax, i64 my_ay, i64 mate_ax, i64 mate_ay,
                            bool is_kickoff) const {
        i64 o2ax, o2ay, o3ax, o3ay;
        predict_opp_acc(s, 2, o2ax, o2ay);
        predict_opp_acc(s, 3, o3ax, o3ay);

        // Check if an opponent can ALSO kick RIGHT NOW (50/50 simultaneous kick!)
        bool opp_can_kick[2] = {false, false};
        i64 opp_kx[2] = {0, 0}, opp_ky[2] = {0, 0};
        for (int oi = 0; oi < 2; ++oi) {
            const PState& op = s.pl[2 + oi];
            if (op.cd == 0 && dist2_i64(op.x, op.y, s.ball.x, s.ball.y) <= K.cfg.kick_reach * K.cfg.kick_reach) {
                opp_can_kick[oi] = true;
                // Likely opponent kick: toward our goal (0, 4000)
                make_kick(0.0 - double(s.ball.x), 4000.0 - double(s.ball.y), K.cfg.kick_max, K.cfg.kick_max, opp_kx[oi], opp_ky[oi]);
            }
        }
        bool contested_now = opp_can_kick[0] || opp_can_kick[1];

        ShotEval best;
        best.value = -1e18;

        auto consider = [&](i64 kx, i64 ky, bool deep) {
            if (kx == 0 && ky == 0) return;
            ShotEval ev = evaluate_kick(s, who, kx, ky, my_ax, my_ay, mate_ax, mate_ay,
                                        o2ax, o2ay, o3ax, o3ay, opp_can_kick, opp_kx, opp_ky, deep);
            if (ev.value > best.value) best = ev;
        };

        // 1. High-resolution DIRECT SHOTS across goal opening [3020, 4980]
        double bx = double(s.ball.x), by = double(s.ball.y);
        for (int gy = 3040; gy <= 4960; gy += 120) {
            i64 kx, ky;
            make_kick(double(K.cfg.w) - bx, double(gy) - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
            consider(kx, ky, false);
        }

        // 2. Targeted 1-BOUNCE BANK SHOTS (Top wall y=150 & Bottom wall y=7850) using mirror formula!
        for (int gy = 3100; gy <= 4900; gy += 225) {
            // Top wall mirror (e = 0.8)
            double mir_top = 150.0 - (double(gy) - 150.0) / 0.8;
            i64 kx, ky;
            make_kick(double(K.cfg.w) - bx, mir_top - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
            consider(kx, ky, false);
            // Bottom wall mirror (e = 0.8)
            double mir_bot = 7850.0 + (7850.0 - double(gy)) / 0.8;
            make_kick(double(K.cfg.w) - bx, mir_bot - by, K.cfg.kick_max, K.cfg.kick_max, kx, ky);
            consider(kx, ky, false);
        }

        // 3. Full angular sweep at 800 speed (catches chamfer banks, double banks, unexpected openings!)
        // Every 3 degrees across forward hemisphere [-108°, +108°] = 73 angles
        std::vector<double> promising_angles;
        for (int deg = -108; deg <= 108; deg += 3) {
            double ang = double(deg) * PI / 180.0;
            i64 kx, ky;
            make_kick(std::cos(ang), std::sin(ang), K.cfg.kick_max, K.cfg.kick_max, kx, ky);
            ShotEval ev = evaluate_kick(s, who, kx, ky, my_ax, my_ay, mate_ax, mate_ay,
                                        o2ax, o2ay, o3ax, o3ay, opp_can_kick, opp_kx, opp_ky, false);
            if (ev.value > best.value) best = ev;
            if (ev.scores_for_us) promising_angles.push_back(ang);
        }

        // 4. Local fine angular refinement (±2.5° in 0.5° steps) around top scoring angles!
        if (!promising_angles.empty()) {
            // Refine around best scoring angle and edge angles
            double best_ang = std::atan2(double(best.ky), double(best.kx));
            for (int d = -6; d <= 6; ++d) {
                if (d == 0) continue;
                double ang = best_ang + double(d) * 0.4 * PI / 180.0;
                i64 kx, ky;
                make_kick(std::cos(ang), std::sin(ang), K.cfg.kick_max, K.cfg.kick_max, kx, ky);
                consider(kx, ky, false);
            }
        }

        // If we ALREADY found a mathematically unblockable shot (min_opp_clearance > 20), take it immediately!
        if (best.scores_for_us && best.min_opp_clearance > 20.0 && best.min_mate_dist > 480.0) {
            return best;
        }

        // 5. No guaranteed shot -> Deep search over Passes, Dribbles, Wall Self-Passes, Clearances, & 50/50 winners!
        // Sweep 24 directions × 3 speeds (360, 560, 800) = 72 candidates
        static const i64 speeds[3] = {360, 560, 800};
        for (int i = 0; i < 24; ++i) {
            double ang = -PI + double(i) * (2.0 * PI / 24.0);
            // Skip kicking straight backwards toward our own goal unless far upfield
            if (s.ball.x < 5000 && std::cos(ang) < -0.55) continue;
            for (i64 spd : speeds) {
                if (contested_now && spd < 800) continue;  // in 50/50, always full power!
                i64 kx, ky;
                make_kick(std::cos(ang), std::sin(ang), spd, K.cfg.kick_max, kx, ky);
                consider(kx, ky, true);
            }
        }

        // 6. Targeted leading passes to teammate!
        const PState& mate = s.pl[who ^ 1];
        for (int lead = 4; lead <= 14; lead += 5) {
            double mx = double(mate.x) + double(mate.vx) * double(lead) * 0.6;
            double my = double(mate.y) + double(mate.vy) * double(lead) * 0.6;
            // Also try leading teammate forward toward opp goal!
            for (double fx : {0.0, 1200.0, 2200.0}) {
                double tx = mx + fx;
                double ty = my;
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

        // 7. Special Kickoff setups if kickoff and no unblockable direct shot!
        if (is_kickoff) {
            // Try angled wing dribbles (away from opp0) and back-diagonal pass to mate (idx 1)
            const PState& opp0 = s.pl[2];
            double open_sign = (opp0.y >= s.ball.y) ? -1.0 : 1.0;
            // Soft/medium wing push + wall-bank setup
            static const double ko_cands[][3] = {
                {280, 320, 420}, {420, 450, 620}, {140, 320, 350},
                {-250, 180, 310}, {-380, 220, 440}, {500, 600, 780},
                {280, -320, 420}, {420, -450, 620}, {-250, -180, 310}
            };
            for (auto& c : ko_cands) {
                i64 kx, ky;
                make_kick(c[0], c[1] * open_sign, i64(c[2]), K.cfg.kick_max, kx, ky);
                consider(kx, ky, true);
            }
        }

        return best;
    }

    // Optimal Goalkeeper positioning against a threat at (Tx, Ty)
    // Balances direct shot coverage, bank shot convergence, and distance from goal line!
    void compute_gk_pos(const CanonState& s, double tx, double ty, bool opp_has_ball,
                        double& gk_x, double& gk_y) const {
        // When ball is far (tx >= 5500), stand at x ~ 750..950 where we can cover 100% of direct + bank shots!
        // When ball is closer, step slightly out along the angle bisector to cut down the angle,
        // while staying close enough to still catch bank shots and never let the ball behind us.
        if (tx >= 5500.0) {
            gk_x = 800.0;
            // Shift modestly toward threat side (covering direct + bank)
            double frac = (tx > 8000.0) ? 0.16 : 0.24;
            gk_y = clampd(4000.0 + (ty - 4000.0) * frac, 3450.0, 4550.0);
        } else if (tx >= 2600.0) {
            // Mid-range threat: position smoothly between x=650 and x=1150
            // Closer to goal when threat is wide (to block bank shots!), slightly further out when central
            double wide = std::abs(ty - 4000.0) / 4000.0;  // 0..1
            gk_x = clampd(1050.0 - wide * 350.0, 620.0, 1100.0);
            // Bisector of angle from (tx, ty) to posts (0, 3000) and (0, 5000)
            double a_top = std::atan2(3000.0 - ty, 0.0 - tx);
            double a_bot = std::atan2(5000.0 - ty, 0.0 - tx);
            // Normalize angles (both are in [PI/2, PI] or [-PI, -PI/2])
            if (a_top < 0) a_top += 2.0 * PI;
            if (a_bot < 0) a_bot += 2.0 * PI;
            double a_mid = 0.5 * (a_top + a_bot);
            double cos_m = std::cos(a_mid);
            double ray_y = ty + (gk_x - tx) * (std::sin(a_mid) / (std::abs(cos_m) > 1e-4 ? cos_m : -1.0));
            gk_y = clampd(ray_y, 3300.0, 4700.0);
        } else {
            // Very close threat (inside our defensive box!)
            // Cut the angle aggressively while staying strictly BETWEEN ball and goal (gk_x < tx - 200 if possible)
            gk_x = clampd(tx * 0.35, 420.0, 950.0);
            if (tx > 700.0 && gk_x > tx - 250.0) gk_x = std::max(420.0, tx - 250.0);
            double denom = std::max(tx, 300.0);
            double proj_y = 4000.0 + (ty - 4000.0) * (gk_x / denom);
            gk_y = clampd(proj_y, 3200.0, 4800.0);
        }

        // If opponent is about to shoot from a wide wing, slightly hedge toward near post
        if (opp_has_ball && tx < 4500.0 && std::abs(ty - 4000.0) > 1800.0) {
            double bias = (ty < 4000.0) ? -120.0 : 120.0;
            gk_y = clampd(gk_y + bias, 3200.0, 4800.0);
        }
    }

    // Emergency shot saver: ball IS currently going into our goal (b_res == -1 at step b_len)!
    // Finds the best save action for player `p` (kick-save if reachable with cd==0, else safe body-block with px < bx!).
    bool compute_shot_save(const CanonState& s, int p, const BallState* btraj, int blen,
                           const i64* dx, const i64* dy, i64& out_ax, i64& out_ay) const {
        const PState& pl = s.pl[p];
        // 1. Prefer earliest KICK-SAVE (reach 500, k >= cd, ball still safely in front of goal line)
        for (int k = std::max<int>(1, int(pl.cd)); k < blen; ++k) {
            const BallState& b = btraj[k];
            if (b.x < 150) continue;
            double d = dist2d(double(b.x), double(b.y), double(dx[k]), double(dy[k]));
            if (d <= K.R_own[k] + double(K.cfg.kick_reach - 15)) {
                // Aim slightly to the goal-side of ball so we don't collide backwards
                double tx = std::max(320.0, double(b.x) - 180.0);
                double ty = double(b.y);
                K.steer_intercept(pl, tx, ty, k, out_ax, out_ay);
                return true;
            }
        }
        // 2. Otherwise, earliest SAFE BODY-BLOCK (ball_players at step k, with px <= bx so deflection goes RIGHT!)
        // Remember: on tick k, ball is at btraj[k]. If we arrive at (bx - 220, by) at step k,
        // then dx = bx - px = +220 > 0, distance 220 < 450 -> CLEAN RIGHTWARD BOUNCE!
        for (int k = 1; k <= blen; ++k) {
            const BallState& b = btraj[k];
            double tx = std::max(305.0, double(b.x) - 220.0);
            if (double(b.x) < 310.0) {
                // Ball is already at/behind x=310 on this tick; only try to deflect vertically if near posts
                continue;
            }
            double d = dist2d(tx, double(b.y), double(dx[k]), double(dy[k]));
            if (d <= K.R_exact[k] + 210.0) {  // within 430 of ball while staying left of ball!
                K.steer_intercept(pl, tx, double(b.y), k, out_ax, out_ay);
                return true;
            }
        }
        // 3. Desperation: sprint toward the point where the ball crosses x = 450 (or last tick before goal)
        int tk = std::max(1, blen - 1);
        const BallState& b = btraj[tk];
        double tx = std::max(305.0, double(b.x) - 180.0);
        K.steer_intercept(pl, tx, double(b.y), tk, out_ax, out_ay);
        return false;
    }

    // 1-step exact body-touch safety & tap-in verifier when NOT kicking and close to the ball!
    void verify_nonkick_move(const CanonState& s, int who, i64& ax, i64& ay,
                             i64 mate_ax, i64 mate_ay, bool ball_heading_own_goal) const {
        const PState& me = s.pl[who];
        // Only needed when we might touch the ball on this step
        if (dist2_i64(me.x + me.vx, me.y + me.vy, s.ball.x + s.ball.vx, s.ball.y + s.ball.vy) > 1050LL * 1050LL) {
            return;
        }
        i64 o2ax, o2ay, o3ax, o3ay;
        predict_opp_acc(s, 2, o2ax, o2ay);
        predict_opp_acc(s, 3, o3ax, o3ay);

        auto eval_move = [&](i64 cax, i64 cay) -> double {
            Game g = build_game(s);
            Action acts[4];
            acts[who].ax = cax;
            acts[who].ay = cay;
            acts[who ^ 1].ax = mate_ax;
            acts[who ^ 1].ay = mate_ay;
            acts[2].ax = -o2ax; acts[2].ay = o2ay;
            acts[3].ax = -o3ax; acts[3].ay = o3ay;
            int sc = g.step(acts);
            if (sc == 0) return 1e9;   // Body tap-in GOAL!!
            if (sc == 1) return -1e9;  // Own goal!

            BallState bt[35];
            int bl = 0, bnc = 0;
            int res = K.predict_ball_fast(g.bx, g.by, g.bvx, g.bvy, 25, bt, bl, bnc);
            double score = 0.0;
            if (res == 1) score += 500000.0 - double(bl) * 5000.0;  // Body deflection scores!
            if (res == -1) score -= 500000.0 - double(bl) * 2000.0; // Body deflection own-goals!

            // Check if we touched ball
            bool touched = (g.touch_mask & (1u << who)) != 0;
            if (touched) {
                if (ball_heading_own_goal && res != -1) {
                    // We SAVED an incoming goal! Huge bonus!
                    score += 300000.0 + double(g.bvx) * 200.0;
                } else {
                    // Prefer pushing ball forward toward opp goal, penalize knocking backward toward own goal
                    score += double(g.bvx - s.ball.vx) * 120.0;
                    if (g.bx < 3500 && g.bvx < -200) score -= 40000.0;
                }
            }
            // Small preference for staying close to originally planned acceleration
            double diff = std::hypot(double(cax - ax), double(cay - ay));
            score -= diff * 20.0;
            return score;
        };

        double base_score = eval_move(ax, ay);
        // Only search alternatives if base move risks own-goal, bad deflection, or we're very close to opp goal (tap-in!)
        bool need_search = (base_score < -10000.0) || ball_heading_own_goal || (s.ball.x > 9500) || (s.ball.x < 3000);
        if (!need_search) return;

        double best_sc = base_score;
        i64 best_ax = ax, best_ay = ay;
        // Test 12 directions + zero acc
        for (int i = 0; i < 12; ++i) {
            double ang = double(i) * (2.0 * PI / 12.0);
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

    // Compute Joint Team Actions (act[0], act[1]) deterministically from CanonState!
    void solve(const CanonState& s, Action out_act[2]) {
        out_act[0] = Action{};
        out_act[1] = Action{};

        // Detect kickoff (ball stationary at center, all velocities & cooldowns 0)
        bool is_reset = (s.t == 0) || (s.my_score != last_my_score) || (s.opp_score != last_opp_score) ||
                        (s.ball.x == K.cfg.w / 2 && s.ball.vx == 0 && s.ball.vy == 0 &&
                         s.pl[0].vx == 0 && s.pl[0].vy == 0 && s.pl[1].vx == 0 && s.pl[1].vy == 0 &&
                         s.pl[2].vx == 0 && s.pl[2].vy == 0 && s.pl[3].vx == 0 && s.pl[3].vy == 0);
        bool we_kickoff = is_reset && (dist2_i64(s.pl[0].x, s.pl[0].y, s.ball.x, s.ball.y) <= K.cfg.kick_reach * K.cfg.kick_reach);
        bool opp_kickoff = is_reset && (dist2_i64(s.pl[2].x, s.pl[2].y, s.ball.x, s.ball.y) <= K.cfg.kick_reach * K.cfg.kick_reach);

        if (is_reset) {
            last_primary = 0;
        }
        last_t = s.t;
        last_my_score = s.my_score;
        last_opp_score = s.opp_score;

        // 1. Exact ball trajectory prediction
        BallState btraj[MAX_SIM + 1];
        int blen = 0, bbounces = 0;
        int b_res = K.predict_ball_fast(s.ball.x, s.ball.y, s.ball.vx, s.ball.vy, MAX_SIM, btraj, blen, bbounces);

        // 2. Exact free-drift & intercept races for all 4 players
        i64 pdx[4][MAX_SIM + 1], pdy[4][MAX_SIM + 1];
        InterceptInfo ic[4];
        for (int p = 0; p < 4; ++p) {
            K.compute_drift(s.pl[p], MAX_SIM, pdx[p], pdy[p]);
            ic[p] = compute_intercept(s.pl[p], pdx[p], pdy[p], btraj, blen, p < 2);
        }

        // 3. SPECIAL CASE: Defending opponent kickoff (Tick 0!)
        // Eliminate ALL 9-step direct kickoff goals by coordinated vertical split coverage!
        if (opp_kickoff) {
            // Ball at (6000, by), opp0 at (6500, by), my0 at (4500, y1), my1 at (2000, y2)
            double by = double(s.ball.y);
            // At x = 2000 (2/3 of the way to our goal x = 0):
            // Shot cone to [3000, 5000] spans [y_cone_top, y_cone_bot]
            double y_cone_top = by + (3000.0 - by) * (4000.0 / 6000.0);
            double y_cone_bot = by + (5000.0 - by) * (4000.0 / 6000.0);
            double y_cone_mid = 0.5 * (y_cone_top + y_cone_bot);

            // Front defender (idx 0 at x=4500) slides toward ball y to narrow the cone & press!
            double y_front_cone = by + (4000.0 - by) * (1500.0 / 6000.0);
            make_full_acc(10.0, y_front_cone - double(s.pl[0].y), K.cfg.acc_max, out_act[0].ax, out_act[0].ay);

            // Back defender (idx 1 at x=2000) accelerates PURELY VERTICALLY toward the open side / cone center!
            // If front defender is above ball, front covers upper half -> back shifts slightly lower, and vice versa.
            double back_target_y = y_cone_mid;
            if (double(s.pl[0].y) < by - 250.0) back_target_y = y_cone_mid + 120.0;
            else if (double(s.pl[0].y) > by + 250.0) back_target_y = y_cone_mid - 120.0;

            double dy_back = back_target_y - double(s.pl[1].y);
            if (std::abs(dy_back) > 30.0) {
                // Pure vertical acceleration! DO NOT waste ax moving left!
                out_act[1].ax = 0;
                out_act[1].ay = (dy_back > 0) ? K.cfg.acc_max : -K.cfg.acc_max;
            } else {
                // Already centered vertically -> hold/drift slightly back toward goal
                out_act[1].ax = -20;
                out_act[1].ay = clampi(std::llround(dy_back), -20, 20);
            }
            out_act[0].msg = 10;
            out_act[1].msg = 11;
            return;
        }

        // 4. Role Assignment: Primary (Chaser / Striker / Ball Carrier) vs Secondary (Goalkeeper / Support)
        int primary = last_primary;
        int secondary = primary ^ 1;

        if (we_kickoff) {
            primary = 0;
            secondary = 1;
        } else {
            // Score both assignments: cost(p_prim) = how good it is for p_prim to chase and p_sec to guard goal!
            auto assign_cost = [&](int p_prim) -> double {
                int p_sec = p_prim ^ 1;
                double cost = 0.0;
                // Primary should reach ball fast
                cost += double(ic[p_prim].t_kick) * 140.0;
                // Secondary should already be close to our defensive goal position!
                double d_sec_goal = dist2d(double(s.pl[p_sec].x), double(s.pl[p_sec].y), 850.0, 4000.0);
                cost += d_sec_goal * 0.45;
                // Strong penalty if Primary is WAY closer to our goal than Secondary while ball is in our half
                if (s.ball.x < 6500 && s.pl[p_prim].x < s.pl[p_sec].x - 1000 && ic[p_prim].t_kick + 3 >= ic[p_sec].t_kick) {
                    cost += 800.0;
                }
                // Hysteresis to prevent rapid flickering between roles
                if (p_prim != last_primary) cost += 260.0;

                // CRITICAL GOAL-SAFETY INVARIANT:
                // Never pull the goalkeeper out to chase a ball that an opponent reaches FIRST
                // unless the other player is already back to defend!
                int opp_t = std::min(ic[2].t_kick, ic[3].t_kick);
                bool p_prim_is_in_goal = (s.pl[p_prim].x < 2200 && std::abs(s.pl[p_prim].y - 4000) < 1600);
                bool p_sec_is_far = (s.pl[p_sec].x > 3800);
                if (p_prim_is_in_goal && p_sec_is_far && ic[p_prim].t_kick > opp_t + 1) {
                    cost += 2500.0;  // Keep goalie in goal!
                }
                // Exception: if ball is heading straight into our goal and ONLY p_prim can save it!
                if (b_res == -1) {
                    bool can_p = (ic[p_prim].t_kick < blen || ic[p_prim].t_touch <= blen);
                    bool can_s = (ic[p_sec].t_kick < blen || ic[p_sec].t_touch <= blen);
                    if (can_p && !can_s) cost -= 5000.0;
                }
                return cost;
            };

            double c0 = assign_cost(0);
            double c1 = assign_cost(1);
            primary = (c0 <= c1) ? 0 : 1;
            secondary = primary ^ 1;
        }
        last_primary = primary;

        int opp_best_idx = (ic[2].t_kick <= ic[3].t_kick) ? 2 : 3;
        int opp_min_t = ic[opp_best_idx].t_kick;
        int my_min_t = std::min(ic[0].t_kick, ic[1].t_kick);

        // Score/time urgency
        bool losing_late = (s.my_score < s.opp_score && s.left <= 180);
        bool winning_late = (s.my_score > s.opp_score && s.left <= 140);

        // 5. Compute MOVEMENT for Secondary (Goalkeeper / Sweeper / Attacking Support)
        bool ball_entering_our_goal = (b_res == -1);
        bool sec_saving = false;
        if (ball_entering_our_goal) {
            // Check if Secondary can save the shot (prefer Secondary saving so Primary stays ready!)
            i64 sax, say;
            bool ok = compute_shot_save(s, secondary, btraj, blen, pdx[secondary], pdy[secondary], sax, say);
            out_act[secondary].ax = sax;
            out_act[secondary].ay = say;
            sec_saving = ok;
            out_act[secondary].msg = 20;
        } else {
            // Decide between Attacking Support vs Goalkeeper!
            // Push up into attacking support ONLY when:
            //   - Primary cleanly wins the ball (ic[primary].t_kick + 2 < opp_min_t)
            //   - Ball (at reception) is in attacking half (rx > 6200)
            //   - Not protecting a late lead
            bool clean_attack = (!winning_late) &&
                                (ic[primary].t_kick <= MAX_SIM) &&
                                (ic[primary].t_kick + 3 <= opp_min_t) &&
                                (ic[primary].kx > 6500) &&
                                (s.ball.x > 5500);
            if (losing_late && s.ball.x > 4500 && ic[primary].t_kick <= opp_min_t + 2) {
                clean_attack = true;
            }

            if (clean_attack) {
                // ATTACKING SUPPORT: move into opposite wing / high slot for a 1-2 pass or rebound!
                // Stay within safe recovery depth unless very close to goal or losing late.
                double sup_x = losing_late ? clampd(double(ic[primary].kx) + 800.0, 6500.0, 9800.0)
                                           : clampd(double(ic[primary].kx) - 1800.0, 3800.0, 7600.0);
                // Opposite vertical lane from primary/ball!
                double sup_y = (ic[primary].ky < 4000) ? 5500.0 : 2500.0;
                if (std::abs(double(ic[primary].ky) - 4000.0) < 900.0) {
                    sup_y = (s.pl[secondary].y < 4000) ? 2400.0 : 5600.0;
                }
                K.clamp_player_pos(sup_x, sup_y, 500.0);
                K.steer_arrive(s.pl[secondary], sup_x, sup_y, out_act[secondary].ax, out_act[secondary].ay);
                out_act[secondary].msg = 30;
            } else {
                // DISCIPLINED GOALKEEPER / SWEEPER!
                // Determine threat launch point: where opponent will kick (if opp wins race), else ball position
                double tx = double(s.ball.x), ty = double(s.ball.y);
                bool opp_threat = (opp_min_t <= my_min_t + 2 && opp_min_t <= 25);
                if (opp_threat) {
                    tx = double(ic[opp_best_idx].kx);
                    ty = double(ic[opp_best_idx].ky);
                } else {
                    int look = std::min(blen, 6);
                    tx = double(btraj[look].x);
                    ty = double(btraj[look].y);
                }
                double gk_x, gk_y;
                compute_gk_pos(s, tx, ty, opp_threat, gk_x, gk_y);
                K.steer_arrive(s.pl[secondary], gk_x, gk_y, out_act[secondary].ax, out_act[secondary].ay);
                out_act[secondary].msg = 40;
            }
        }

        // 6. Compute MOVEMENT for Primary (Ball Chaser / Presser / Emergency Co-Saver)
        if (ball_entering_our_goal && !sec_saving) {
            // Secondary can't guarantee the save -> Primary MUST also dive to save!
            i64 pax, pay;
            compute_shot_save(s, primary, btraj, blen, pdx[primary], pdy[primary], pax, pay);
            out_act[primary].ax = pax;
            out_act[primary].ay = pay;
            out_act[primary].msg = 21;
        } else if (we_kickoff) {
            // Kickoff primary moves forward into play right after kicking
            out_act[primary].ax = K.cfg.acc_max;
            out_act[primary].ay = 0;
            out_act[primary].msg = 1;
        } else if (ic[primary].t_kick <= opp_min_t + 3 && ic[primary].t_kick <= MAX_SIM) {
            // WE ARE CHASING / WINNING / CONTESTING THE BALL!
            int tk = ic[primary].t_kick;
            double bx_t = double(ic[primary].kx);
            double by_t = double(ic[primary].ky);

            // Approach-side bias: if we have comfortable time margin over opponent,
            // arrive slightly BEHIND the ball (left of ball, x < bx_t) so we face opp's goal cleanly
            // and don't accidentally knock it backward!
            double tx = bx_t, ty = by_t;
            if (tk >= 2 && tk + 2 < opp_min_t) {
                // Aim 320 units behind ball along goal line (within kick_reach=500, outside collision=450!)
                double gx = double(K.cfg.w) - bx_t, gy = 4000.0 - by_t;
                double gl = std::hypot(gx, gy);
                if (gl > 1.0) {
                    double ox = bx_t - (gx / gl) * 300.0;
                    double oy = by_t - (gy / gl) * 300.0;
                    K.clamp_player_pos(ox, oy, 330.0);
                    double d_behind = dist2d(ox, oy, double(pdx[primary][tk]), double(pdy[primary][tk]));
                    if (d_behind <= K.R_own[tk] + 150.0) {
                        tx = ox;
                        ty = oy;
                    }
                }
            }
            K.steer_intercept(s.pl[primary], tx, ty, tk, out_act[primary].ax, out_act[primary].ay);
            out_act[primary].msg = 50;
        } else {
            // Opponent clearly reaches the ball first -> PRESS / SHADOW THE SHOT LANE!
            // Run to a point right in front of the opponent's kick point (between ball and our goal!)
            // so we either block their shot on the kick tick or contest their touch!
            int to = std::min(opp_min_t, MAX_SIM);
            double ox = (opp_min_t <= MAX_SIM) ? double(ic[opp_best_idx].kx) : double(s.ball.x);
            double oy = (opp_min_t <= MAX_SIM) ? double(ic[opp_best_idx].ky) : double(s.ball.y);
            // Position 420 units on the goal side of (ox, oy) to block their direct shot!
            double vx = 0.0 - ox, vy = 4000.0 - oy;
            double vl = std::hypot(vx, vy);
            double tx = ox, ty = oy;
            if (vl > 1.0) {
                tx = ox + (vx / vl) * 360.0;
                ty = oy + (vy / vl) * 360.0;
                K.clamp_player_pos(tx, ty, 330.0);
            }
            K.steer_intercept(s.pl[primary], tx, ty, std::max(1, to), out_act[primary].ax, out_act[primary].ay);
            out_act[primary].msg = 60;
        }

        // 7. KICK DECISIONS!
        // Check who CAN kick right now (cd == 0 && dist <= 500)
        bool can_kick[2];
        for (int p = 0; p < 2; ++p) {
            can_kick[p] = (s.pl[p].cd == 0) &&
                          (dist2_i64(s.pl[p].x, s.pl[p].y, s.ball.x, s.ball.y) <= K.cfg.kick_reach * K.cfg.kick_reach);
        }

        int kicker = -1;
        if (can_kick[0] && can_kick[1]) {
            // Both can kick -> let the better-positioned one (usually primary, or evaluate both!) kick, NEVER cancel each other!
            ShotEval e0 = find_best_kick(s, 0, out_act[0].ax, out_act[0].ay, out_act[1].ax, out_act[1].ay, we_kickoff);
            ShotEval e1 = find_best_kick(s, 1, out_act[1].ax, out_act[1].ay, out_act[0].ax, out_act[0].ay, we_kickoff);
            if (e0.value >= e1.value) {
                kicker = 0;
                out_act[0].kx = e0.kx;
                out_act[0].ky = e0.ky;
            } else {
                kicker = 1;
                out_act[1].kx = e1.kx;
                out_act[1].ky = e1.ky;
            }
        } else if (can_kick[0] || can_kick[1]) {
            int p = can_kick[0] ? 0 : 1;
            ShotEval ev = find_best_kick(s, p, out_act[p].ax, out_act[p].ay,
                                         out_act[p ^ 1].ax, out_act[p ^ 1].ay, we_kickoff);
            // Decide whether to kick now or hold (rarely hold if ball is already scoring for us!)
            bool already_scoring_unblockable = false;
            if (b_res == 1 && !we_kickoff) {
                // Check if current ball trajectory is already an unblockable goal for us!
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

            if (!already_scoring_unblockable && (ev.kx != 0 || ev.ky != 0)) {
                kicker = p;
                out_act[p].kx = ev.kx;
                out_act[p].ky = ev.ky;
                // If we're kicking on kickoff and it's a pass/dribble, immediately steer toward where the ball goes!
                if (we_kickoff && !ev.scores_for_us) {
                    if (ev.best_my_who == 0) {
                        K.steer_intercept(s.pl[0], double(ev.recv_x), double(ev.recv_y),
                                          std::max(1, ev.best_my_t), out_act[0].ax, out_act[0].ay);
                    } else if (ev.best_my_who == 1) {
                        // Teammate runs onto the back-pass immediately!
                        K.steer_intercept(s.pl[1], double(ev.recv_x), double(ev.recv_y),
                                          std::max(1, ev.best_my_t), out_act[1].ax, out_act[1].ay);
                    }
                }
            }
        }

        // 8. 1-Step Exact Body-Touch Verification for non-kicking player(s) near the ball!
        for (int p = 0; p < 2; ++p) {
            if (p != kicker) {
                verify_nonkick_move(s, p, out_act[p].ax, out_act[p].ay,
                                    out_act[p ^ 1].ax, out_act[p ^ 1].ay, ball_entering_our_goal);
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
        // Canonicalize: pl[0] = team idx 0, pl[1] = team idx 1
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
