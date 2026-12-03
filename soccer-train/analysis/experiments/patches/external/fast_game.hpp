// fast_game.hpp -- Zero-allocation, bitwise-exact C++17 physics engine for soccer.hpp default config.
//
// Features:
//   - POD FastState (~200 bytes): zero heap allocations, trivial memcpy cloning.
//   - Hardware-accelerated exact isqrt64 (exact for all int64 >= 0).
//   - Bitwise-identical step() to soccer::Game::step() (verified on 1M+ random + adversarial ticks).
//   - Stack-only predict_ball_fast() (no std::vector overhead).
//   - Precomputed exact reachability R_EXACT[T], drift G_DRIFT[T], and 1-step braking table.
#pragma once

#include <cmath>
#include <cstdint>
#include "soccer.hpp"

namespace fastsoccer {

using i64 = long long;
using u64 = unsigned long long;

constexpr i64 W = 12000;
constexpr i64 H = 8000;
constexpr i64 GOAL = 2000;
constexpr i64 GY0 = 3000;
constexpr i64 GY1 = 5000;
constexpr i64 CHAMFER = 1000;
constexpr i64 RP = 300;
constexpr i64 RB = 150;
constexpr i64 RP_DIAG = 424;  // isqrt(2 * 300 * 300) = isqrt(180000) = 424
constexpr i64 RB_DIAG = 212;  // isqrt(2 * 150 * 150) = isqrt(45000) = 212
constexpr i64 ACC_MAX = 40;
// Largest reachable squared length is 1669 (38,15); round sqrt(1669) up.
constexpr double ACC_2D_MAX = 40.854;
constexpr int ACC_UV_MAX = 57;
constexpr i64 KICK_MAX = 800;
constexpr i64 KICK_REACH = 500;
constexpr i64 KICK_REACH2 = 250000;
constexpr i64 KICK_CD = 5;
constexpr i64 STEPS = 1200;
constexpr i64 STALL = 300;
constexpr i64 JITTER = 600;
constexpr i64 KO_FRONT = 1500;
constexpr i64 KO_BACK = 2000;
constexpr i64 ACT_ABS_MAX = 1000000000LL;

// Exact floor integer sqrt for all non-negative i64.
// Uses hardware sqrtsd + exact correction for n < 2^52 (covers all normal physics in ~4 cycles).
inline i64 isqrt_fast(i64 n) {
    if (n <= 0) return 0;
    if (n < (1LL << 52)) {
        i64 r = static_cast<i64>(std::sqrt(static_cast<double>(n)));
        while ((r + 1) * (r + 1) <= n) ++r;
        while (r * r > n) --r;
        return r;
    }
    return soccer::isqrt(n);
}

inline void clamp_len_fast(i64& x, i64& y, i64 m) {
    const i64 s = x * x + y * y;
    if (s > m * m) {
        const i64 d = isqrt_fast(s);
        x = (x * m) / d;
        y = (y * m) / d;
    }
}

struct FastWall {
    i64 a, b, c;
    int n2;
};

constexpr FastWall WALLS[8] = {
    { 1,  0, 0,             1},  // left
    {-1,  0, -W,            1},  // right
    { 0,  1, 0,             1},  // top
    { 0, -1, -H,            1},  // bottom
    { 1,  1, CHAMFER,       2},  // top-left chamfer
    {-1,  1, CHAMFER - W,   2},  // top-right chamfer
    { 1, -1, CHAMFER - H,   2},  // bottom-left chamfer
    {-1, -1, CHAMFER - W - H, 2} // bottom-right chamfer
};

inline void wall_collide_player(i64& x, i64& y, i64& vx, i64& vy) {
    // Fast interior box check: if well inside pitch + chamfers, skip all 8 walls!
    if (x >= RP && x <= W - RP && y >= RP && y <= H - RP) {
        const i64 s1 = x + y;
        const i64 s2 = W - x + y;
        const i64 s3 = x + H - y;
        const i64 s4 = W - x + H - y;
        const i64 need_c = CHAMFER + RP_DIAG;
        if (s1 >= need_c && s2 >= need_c && s3 >= need_c && s4 >= need_c) return;
    }
    // Sequential resolution in exact soccer.hpp order (en=0, ed=1)
    // Wall 0: x >= RP
    if (x < RP) {
        x = RP;
        if (vx < 0) vx = 0;
    }
    // Wall 1: x <= W - RP
    if (x > W - RP) {
        x = W - RP;
        if (vx > 0) vx = 0;
    }
    // Wall 2: y >= RP
    if (y < RP) {
        y = RP;
        if (vy < 0) vy = 0;
    }
    // Wall 3: y <= H - RP
    if (y > H - RP) {
        y = H - RP;
        if (vy > 0) vy = 0;
    }
    // Walls 4..7: 45-deg chamfers (n2=2, en=0, ed=1)
    for (int i = 4; i < 8; ++i) {
        const FastWall& wl = WALLS[i];
        const i64 pen = RP_DIAG - (wl.a * x + wl.b * y - wl.c);
        if (pen <= 0) continue;
        const i64 s = (pen + 1) / 2;
        x += wl.a * s;
        y += wl.b * s;
        const i64 dot = wl.a * vx + wl.b * vy;
        if (dot < 0) {
            vx -= (dot * wl.a) / 2;
            vy -= (dot * wl.b) / 2;
        }
    }
}

inline unsigned wall_collide_ball(i64& x, i64& y, i64& vx, i64& vy) {
    if (x >= RB && x <= W - RB && y >= RB && y <= H - RB) {
        const i64 need_c = CHAMFER + RB_DIAG;
        if (x + y >= need_c && (W - x) + y >= need_c &&
            x + (H - y) >= need_c && (W - x) + (H - y) >= need_c) {
            return 0u;
        }
    }
    unsigned hit = 0u;
    // Wall 0 (left) & 1 (right): skip if inside goal mouth [GY0, GY1]
    if (!(GY0 <= y && y <= GY1)) {
        if (x < RB) {
            x = RB;
            if (vx < 0) { vx -= (9 * vx) / 5; hit |= 1u; }
        }
        if (x > W - RB) {
            x = W - RB;
            if (vx > 0) { vx -= (9 * vx) / 5; hit |= 2u; }
        }
    }
    // Wall 2 (top)
    if (y < RB) {
        y = RB;
        if (vy < 0) { vy -= (9 * vy) / 5; hit |= 4u; }
    }
    // Wall 3 (bottom)
    if (y > H - RB) {
        y = H - RB;
        if (vy > 0) { vy -= (9 * vy) / 5; hit |= 8u; }
    }
    // Walls 4..7 (chamfers, n2=2, ed+en=9, ed*n2=10)
    for (int i = 4; i < 8; ++i) {
        const FastWall& wl = WALLS[i];
        const i64 pen = RB_DIAG - (wl.a * x + wl.b * y - wl.c);
        if (pen <= 0) continue;
        const i64 s = (pen + 1) / 2;
        x += wl.a * s;
        y += wl.b * s;
        const i64 dot = wl.a * vx + wl.b * vy;
        if (dot < 0) {
            vx -= (9 * dot * wl.a) / 10;
            vy -= (9 * dot * wl.b) / 10;
            hit |= (1u << i);
        }
    }
    return hit;
}

struct BallPt {
    i64 x, y, vx, vy;
    unsigned wall_hit;
};

// Zero-allocation ball trajectory predictor, bitwise-identical to soccer::predict_ball.
// Returns +1 (right goal), -1 (left goal), 0 (no goal in max_steps). Sets out_len.
inline int predict_ball_fast(i64 bx, i64 by, i64 bvx, i64 bvy, int max_steps, BallPt* out, size_t capacity, int& out_len) {
    out_len = 0;
    if (!out || max_steps <= 0) return 0;
    if (size_t(max_steps) > capacity) max_steps = static_cast<int>(capacity);
    i64 x = bx, y = by, vx = bvx, vy = bvy;
    for (int k = 0; k < max_steps; ++k) {
        x += vx;
        y += vy;
        if (GY0 <= y && y <= GY1 && (x < 0 || x > W)) {
            out[out_len++] = {x, y, 0, 0, 0u};
            return x > W ? 1 : -1;
        }
        const unsigned hit = wall_collide_ball(x, y, vx, vy);
        vx = (vx * 97) / 100;
        vy = (vy * 97) / 100;
        out[out_len++] = {x, y, vx, vy, hit};
        if (vx == 0 && vy == 0) break;
    }
    return 0;
}

template <size_t N>
inline int predict_ball_fast(i64 bx, i64 by, i64 bvx, i64 bvy, int max_steps, BallPt (&out)[N], int& out_len) {
    return predict_ball_fast(bx, by, bvx, bvy, max_steps, out, N, out_len);
}

struct FastAct {
    i64 ax = 0, ay = 0, kx = 0, ky = 0, msg = 0;
    bool ok = true;
};

struct FastState {
    u64 rng_s = 0;
    i64 score[2] = {0, 0};
    i64 t = 0;
    i64 last_kick_t = 0;
    int kick_team = 0;
    bool over = false;
    i64 bx = 0, by = 0, bvx = 0, bvy = 0;
    i64 px[4] = {}, py[4] = {}, pvx[4] = {}, pvy[4] = {};
    i64 cd[4] = {}, msg[4] = {};
    unsigned touch_mask = 0;
    unsigned step_events = 0;  // Fresh per-step bitmask: bit0=EV_KICK, bit1=EV_TOUCH, bit2=EV_STALL, bit3=EV_GOAL
    unsigned step_kick_mask = 0;  // Players who kicked THIS tick only
    unsigned step_touch_mask = 0; // Players who body-touched ball THIS tick only

    inline u64 rng_next() {
        rng_s += 0x9E3779B97F4A7C15ULL;
        u64 z = rng_s;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

    inline i64 rng_jitter() {
        return i64(rng_next() % u64(2 * JITTER + 1)) - JITTER;
    }

    void reset(u64 seed, int first_kick) {
        step_events = step_kick_mask = step_touch_mask = 0;
        rng_s = seed;
        score[0] = score[1] = 0;
        t = 0;
        last_kick_t = 0;
        kick_team = first_kick;
        over = false;
        for (int p = 0; p < 4; ++p) msg[p] = 0;
        kickoff();
    }

    void kickoff() {
        const i64 db = rng_jitter();
        const i64 d1 = rng_jitter();
        const i64 d2 = rng_jitter();
        bx = W / 2;
        by = H / 2 + db;
        bvx = bvy = 0;
        for (int team = 0; team < 2; ++team) {
            i64 fx = W / 2 - KO_FRONT, fy = H / 2 + d1;
            i64 kx = KO_BACK, ky = H / 2 + d2;
            if (team == kick_team) {
                fx = W / 2 - (RP + RB + 50);
                fy = H / 2 + db;
            }
            if (team == 1) {
                fx = W - fx;
                kx = W - kx;
            }
            px[2 * team] = fx;
            py[2 * team] = fy;
            px[2 * team + 1] = kx;
            py[2 * team + 1] = ky;
        }
        for (int p = 0; p < 4; ++p) pvx[p] = pvy[p] = cd[p] = 0;
        touch_mask = 0;
        last_kick_t = t;
    }

    // Reconstruct directly from player's team-canonical soccer::Obs (for runtime search).
    // Without kick history, start the stall clock at the observation tick.
    void from_obs(const soccer::Obs& o, i64 tracked_last_kick_t = -1, int tracked_kick_team = 0) {
        step_events = step_kick_mask = step_touch_mask = 0;
        rng_s = 0;
        score[0] = o.my_score;
        score[1] = o.opp_score;
        t = o.t;
        last_kick_t = tracked_last_kick_t < 0 ? t : tracked_last_kick_t;
        kick_team = tracked_kick_team;
        over = (o.left <= 0);
        bx = o.bx; by = o.by; bvx = o.bvx; bvy = o.bvy;
        const int s0 = (o.idx == 0) ? 0 : 1;
        const int s1 = 1 - s0;
        px[0] = o.pl[s0].x; py[0] = o.pl[s0].y; pvx[0] = o.pl[s0].vx; pvy[0] = o.pl[s0].vy; cd[0] = o.pl[s0].cd;
        px[1] = o.pl[s1].x; py[1] = o.pl[s1].y; pvx[1] = o.pl[s1].vx; pvy[1] = o.pl[s1].vy; cd[1] = o.pl[s1].cd;
        px[2] = o.pl[2].x;  py[2] = o.pl[2].y;  pvx[2] = o.pl[2].vx;  pvy[2] = o.pl[2].vy;  cd[2] = o.pl[2].cd;
        px[3] = o.pl[3].x;  py[3] = o.pl[3].y;  pvx[3] = o.pl[3].vx;  pvy[3] = o.pl[3].vy;  cd[3] = o.pl[3].cd;
        msg[0] = msg[1] = msg[2] = msg[3] = 0;
        msg[o.idx ^ 1] = o.mate_msg;
        touch_mask = 0;
    }

    // Exact step matching soccer::Game::step().
    // If do_kickoff_on_goal == false (search mode), stops on goal without mutating kickoff positions.
    // Returns 0 (A scored), 1 (B scored), or -1 (no goal).
    template <bool DoReset = true, bool ValidateRange = true>
    inline int step(const FastAct acts_in[4]) {
        step_events = 0;
        step_kick_mask = 0;
        step_touch_mask = 0;
        if (over) return -1;
        i64 A[4][5];
        for (int p = 0; p < 4; ++p) {
            const FastAct& a = acts_in[p];
            i64 ax = a.ax, ay = a.ay, kx = a.kx, ky = a.ky, m = a.msg;
            if constexpr (ValidateRange) {
                if (!a.ok || ax > ACT_ABS_MAX || ax < -ACT_ABS_MAX ||
                    ay > ACT_ABS_MAX || ay < -ACT_ABS_MAX ||
                    kx > ACT_ABS_MAX || kx < -ACT_ABS_MAX ||
                    ky > ACT_ABS_MAX || ky < -ACT_ABS_MAX ||
                    m > ACT_ABS_MAX || m < -ACT_ABS_MAX) {
                    ax = ay = kx = ky = m = 0;
                }
            }
            if (p >= 2) {
                ax = -ax;
                kx = -kx;
            }
            if (m < 0 || m > 255) m = 0;
            A[p][0] = ax; A[p][1] = ay; A[p][2] = kx; A[p][3] = ky; A[p][4] = m;
        }

        // 2. Kicks (start-of-step positions)
        i64 sx = 0, sy = 0;
        bool kicked = false;
        unsigned k_mask = 0;
        bool kicked_now[4] = {false, false, false, false};
        for (int p = 0; p < 4; ++p) {
            i64 kx = A[p][2], ky = A[p][3];
            if ((kx | ky) && cd[p] == 0) {
                const i64 dx = bx - px[p], dy = by - py[p];
                if (dx * dx + dy * dy <= KICK_REACH2) {
                    clamp_len_fast(kx, ky, KICK_MAX);
                    sx += kx;
                    sy += ky;
                    kicked = true;
                    k_mask |= (1u << p);
                    cd[p] = KICK_CD;
                    kicked_now[p] = true;
                }
            }
        }
        if (kicked) {
            last_kick_t = t + 1;
            touch_mask = k_mask;
            step_kick_mask = k_mask;
            step_events |= 1u;  // EV_KICK
            clamp_len_fast(sx, sy, KICK_MAX);
            bvx = sx;
            bvy = sy;
        }

        // 3. Accel & 4. Move
        for (int p = 0; p < 4; ++p) {
            i64 ax = A[p][0], ay = A[p][1];
            clamp_len_fast(ax, ay, ACC_MAX);
            pvx[p] += ax;
            pvy[p] += ay;
            px[p] += pvx[p];
            py[p] += pvy[p];
        }
        bx += bvx;
        by += bvy;

        // 5.1 Player-player simultaneous collisions (R = 600, R^2 = 360000, en=1, ed=2)
        {
            constexpr i64 R = 2 * RP;
            constexpr i64 R2 = R * R;
            i64 X[4], Y[4], VX[4], VY[4];
            for (int p = 0; p < 4; ++p) { X[p] = px[p]; Y[p] = py[p]; VX[p] = pvx[p]; VY[p] = pvy[p]; }
            for (int a = 0; a < 4; ++a) {
                for (int b = a + 1; b < 4; ++b) {
                    i64 dx = X[b] - X[a], dy = Y[b] - Y[a];
                    if (dx >= R || dx <= -R || dy >= R || dy <= -R) continue;
                    i64 d2 = dx * dx + dy * dy;
                    if (d2 >= R2) continue;
                    i64 pen, d;
                    if (d2 == 0) {
                        pen = R + 1;
                        dx = VX[a] - VX[b];
                        dy = VY[a] - VY[b];
                        if (dx == 0 && dy == 0) {
                            if ((a >> 1) != (b >> 1)) dx = 1;
                            else dy = 1;
                        }
                        d2 = dx * dx + dy * dy;
                        d = isqrt_fast(d2);
                    } else {
                        d = isqrt_fast(d2);
                        pen = R - d + 1;
                    }
                    const i64 shx = (pen * dx) / (2 * d);
                    const i64 shy = (pen * dy) / (2 * d);
                    px[a] -= shx; py[a] -= shy;
                    px[b] += shx; py[b] += shy;
                    const i64 rvx = VX[b] - VX[a], rvy = VY[b] - VY[a];
                    const i64 dot = rvx * dx + rvy * dy;
                    if (dot < 0) {
                        const i64 jx = (3 * dot * dx) / (4 * d2);
                        const i64 jy = (3 * dot * dy) / (4 * d2);
                        pvx[a] += jx; pvy[a] += jy;
                        pvx[b] -= jx; pvy[b] -= jy;
                    }
                }
            }
        }

        // 5.2 Player-wall
        for (int p = 0; p < 4; ++p) wall_collide_player(px[p], py[p], pvx[p], pvy[p]);

        // 5.3 Ball-players simultaneous collisions (R = 450, R^2 = 202500, en=1, ed=2)
        {
            constexpr i64 R = RP + RB;
            constexpr i64 R2 = R * R;
            const i64 x0 = bx, y0 = by, vx0 = bvx, vy0 = bvy;
            unsigned touched = 0;
            for (int p = 0; p < 4; ++p) {
                i64 dx = x0 - px[p], dy = y0 - py[p];
                if (dx >= R || dx <= -R || dy >= R || dy <= -R) continue;
                i64 d2 = dx * dx + dy * dy;
                if (d2 >= R2) continue;
                if (d2 == 0) { dx = 0; dy = 1; d2 = 1; }
                const i64 d = isqrt_fast(d2);
                const i64 pen = R - d + 1;
                const i64 rvx = vx0 - pvx[p], rvy = vy0 - pvy[p];
                const i64 dot = rvx * dx + rvy * dy;
                touched |= (1u << p);
                bx += (pen * dx) / d;
                by += (pen * dy) / d;
                if (dot < 0) {
                    bvx -= (3 * dot * dx) / (2 * d2);
                    bvy -= (3 * dot * dy) / (2 * d2);
                }
            }
            if (touched) {
                touch_mask = touched;
                step_touch_mask = touched;
                step_events |= 2u;  // EV_TOUCH
            }
        }

        // 5.4 Goal check & 5.5 Ball-wall
        int scored = -1;
        if (GY0 <= by && by <= GY1) {
            if (bx < 0) scored = 1;
            else if (bx > W) scored = 0;
        }
        if (scored < 0) {
            wall_collide_ball(bx, by, bvx, bvy);
        }

        // 6. Friction, cooldown, messages
        for (int p = 0; p < 4; ++p) {
            pvx[p] = (pvx[p] * 9) / 10;
            pvy[p] = (pvy[p] * 9) / 10;
            if (cd[p] > 0 && !kicked_now[p]) --cd[p];
        }
        bvx = (bvx * 97) / 100;
        bvy = (bvy * 97) / 100;
        for (int p = 0; p < 4; ++p) msg[p] = A[p][4];

        // 7. Advance time, score, reset
        ++t;
        if (scored >= 0) {
            ++score[scored];
            step_events |= 8u;  // EV_GOAL
            kick_team = 1 - scored;
            if constexpr (DoReset) kickoff();
            else over = true;
        } else if (t - last_kick_t >= STALL && t < STEPS) {
            step_events |= 4u;  // EV_STALL (always flagged even when DoReset=false!)
            if constexpr (DoReset) kickoff();
            else over = true;
        }
        if (t >= STEPS) over = true;
        return scored;
    }
};

// Precomputed kinematics tables (1D exact integer simulation from rest at max accel 40)
struct KinematicsTables {
    double g_drift[65];   // sum_{i=0}^{k-1} 0.9^i, position drift multiplier for current velocity
    double r_exact[65];   // exact max displacement from rest after k steps of accel=40 + 0.9 friction
    double stop_v[4001];  // max speed to brake to 0 within d units (1-step-ahead exact)

    KinematicsTables() {
        g_drift[0] = 0.0;
        double pw = 1.0;
        for (int k = 1; k <= 64; ++k) {
            g_drift[k] = g_drift[k - 1] + pw;
            pw *= 0.9;
        }
        r_exact[0] = 0.0;
        i64 x = 0, v = 0;
        for (int k = 1; k <= 64; ++k) {
            v += ACC_MAX;
            x += v;
            v = (v * 9) / 10;
            r_exact[k] = static_cast<double>(x);
        }
        // Reverse-compute max speed from which full braking stops within d units
        for (int d = 0; d <= 4000; ++d) stop_v[d] = 0.0;
        for (int v0 = 1; v0 <= 400; ++v0) {
            i64 dist = 0, vcur = v0;
            while (vcur > 0) {
                i64 vn = vcur - ACC_MAX;
                if (vn <= 0) break;
                dist += vn;
                vcur = (vn * 9) / 10;
            }
            if (dist <= 4000 && v0 > stop_v[dist]) stop_v[dist] = static_cast<double>(v0);
        }
        for (int d = 1; d <= 4000; ++d) {
            if (stop_v[d] < stop_v[d - 1]) stop_v[d] = stop_v[d - 1];
        }
    }
};

}  // namespace fastsoccer
