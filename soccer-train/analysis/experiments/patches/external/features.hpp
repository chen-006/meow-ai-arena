// features.hpp -- V1.3 Bit-Aligned Feature Extractors, Symmetry Transforms, and Action Tables.
//
// Shared single source of truth paired 1:1 with train/features_jax.py:
//   - Exact Y-mirror canonicalization (flip_y = (by > 4000))
//   - Exact X-mirror opponent transform (NEVER 180-deg rotation!)
//   - 65 polar move primitives: 32 dirs x {40, 20} + (0, 0)
//   - 53 semantic kick primitives (no-kick, 8 direct goal, 6 exact e=0.8 1-bounce bank,
//     6 teammate lead passes, 24 uniform 800-power rays, 8 soft 280-power dribbles)
//   - 160 fixed candidate kicks (strictly containing 0..52 + 107 dense tactical kicks; +8 dynamic = 168)
//   - Pure-arithmetic, <0.4 us/leaf extractors:
//       * extract_value_126(state, ctx9, opp_ema5)          : 112 phys + 9 ctx + 5 opp_ema = 126
//       * extract_root_156(state, actor_seat, ctx9, ema3)   : 144 phys + 9 ctx + 3 opp_ema = 156
//       * extract_kick_shared_137(state, kicker_seat, ctx9) : 128 board + 9 ctx = 137
//       * extract_kick_cand_58(state, kicker_seat, kx, ky, win_width, cross_ticks) : 56 + 2 = 58
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#if defined(__SSE__) || defined(_M_X64) || defined(_M_AMD64)
#include <xmmintrin.h>
#endif
#include "fast_game.hpp"

namespace fastsoccer {

// ============================================================================
// Constants & Feature Dimensions
// ============================================================================
constexpr int FEAT_VALUE_PHYS_DIM = 112;
constexpr int FEAT_CTX_DIM        = 9;
constexpr int FEAT_OPP_EMA5_DIM   = 5;
constexpr int FEAT_OPP_EMA3_DIM   = 3;
constexpr int FEAT_VALUE_DIM      = 126;

constexpr int FEAT_ROOT_PHYS_DIM  = 144;
constexpr int FEAT_ROOT_DIM       = 156;

constexpr int FEAT_KICK_BOARD_DIM = 128;
constexpr int FEAT_KICK_SHARED_DIM = 137;
constexpr int FEAT_KICK_CAND_DIM  = 58;

constexpr int MOVE_65_COUNT       = 65;
constexpr int KICK_53_COUNT       = 53;
constexpr int KICK_160_COUNT      = 160;
constexpr int KICK_MAX_SLOTS      = 168;  // 160 fixed + 8 dynamic

constexpr float FEAT_PI           = 3.14159265358979323846f;
constexpr float FEAT_INV_PI       = 0.31830988618379067154f;
constexpr float FEAT_LN_097       = -0.030459207484708574f; // ln(0.97)
constexpr float FEAT_LOG1P_1200   = 7.090909822087584f;     // log1p(1200)

// ============================================================================
// Precomputed Kinematic Tables (float32, exact integer physics from fast_game)
// ============================================================================
// Player velocity drift sum_{i=0}^{k-1} 0.9^i for k = 0..20
constexpr float G_DRIFT_F[21] = {
    0.00000000f, 1.00000000f, 1.90000000f, 2.71000000f, 3.43900000f,
    4.09510000f, 4.68559000f, 5.21703100f, 5.69532790f, 6.12579511f,
    6.51321560f, 6.86189404f, 7.17570464f, 7.45813417f, 7.71232075f,
    7.94108868f, 8.14697981f, 8.33228183f, 8.49905365f, 8.64914828f,
    8.78423345f
};

// Ball velocity drift sum_{i=0}^{k-1} 0.97^i for k = 0..20
constexpr float B_DRIFT_F[21] = {
    0.00000000f, 1.00000000f, 1.97000000f, 2.91090000f, 3.82357300f,
    4.70886581f, 5.56759984f, 6.40057184f, 7.20855469f, 7.99229805f,
    8.75252910f, 9.48995323f, 10.20525463f, 10.89909699f, 11.57212408f,
    12.22496036f, 12.85821155f, 13.47246520f, 14.06829125f, 14.64624251f,
    15.20685524f
};

// Exact max displacement from rest after k ticks of accel=40 + 0.9 int-trunc friction
// Matches KinematicsTables::r_exact[0..20] exactly:
// k=0:0, 1:40, 2:116, 3:224, 4:361, 5:524, 6:710, 7:917, 8:1143, 9:1386,
// 10:1644, 11:1916, 12:2200, 13:2495, 14:2800, 15:3114, 16:3436, 17:3765,
// 18:4101, 19:4443, 20:4790
constexpr float R_EXACT_F[21] = {
    0.0f, 40.0f, 116.0f, 224.0f, 361.0f,
    524.0f, 710.0f, 917.0f, 1143.0f, 1386.0f,
    1644.0f, 1916.0f, 2200.0f, 2495.0f, 2800.0f,
    3114.0f, 3436.0f, 3765.0f, 4101.0f, 4443.0f,
    4790.0f
};

constexpr float R_KICK_REACH_F[21] = {
    500.0f, 540.0f, 616.0f, 724.0f, 861.0f,
    1024.0f, 1210.0f, 1417.0f, 1643.0f, 1886.0f,
    2144.0f, 2416.0f, 2700.0f, 2995.0f, 3300.0f,
    3614.0f, 3936.0f, 4265.0f, 4601.0f, 4943.0f,
    5290.0f
};

constexpr float R_BODY_REACH_F[21] = {
    450.0f, 490.0f, 566.0f, 674.0f, 811.0f,
    974.0f, 1160.0f, 1367.0f, 1593.0f, 1836.0f,
    2094.0f, 2366.0f, 2650.0f, 2945.0f, 3250.0f,
    3564.0f, 3886.0f, 4215.0f, 4551.0f, 4893.0f,
    5240.0f
};

// 8-point kinematic race grid (exact ticks 0..3, smooth spacing 5, 8, 13, 20 -> fast, C0-continuous!)
constexpr int ETA_GRID_N = 8;
constexpr float ETA_T_F[8] = {0.0f, 1.0f, 2.0f, 3.0f, 5.0f, 8.0f, 13.0f, 20.0f};
constexpr float ETA_G_DRIFT_F[8] = {
    0.00000000f, 1.00000000f, 1.90000000f, 2.71000000f,
    4.09510000f, 5.69532790f, 7.45813417f, 8.78423345f
};
constexpr float ETA_B_DRIFT_F[8] = {
    0.00000000f, 1.00000000f, 1.97000000f, 2.91090000f,
    4.70886581f, 7.20855469f, 10.89909699f, 15.20685524f
};
constexpr float ETA_RK_F[8] = {
    500.0f, 540.0f, 616.0f, 724.0f, 1024.0f, 1643.0f, 2995.0f, 5290.0f
};
constexpr float ETA_RB_F[8] = {
    450.0f, 490.0f, 566.0f, 674.0f, 974.0f, 1593.0f, 2945.0f, 5240.0f
};
constexpr float ETA_RK2_F[8] = {
    250000.0f, 291600.0f, 379456.0f, 524176.0f,
    1048576.0f, 2699449.0f, 8970025.0f, 27984100.0f
};
constexpr float ETA_RB2_F[8] = {
    202500.0f, 240100.0f, 320356.0f, 454276.0f,
    948676.0f, 2537649.0f, 8673025.0f, 27457600.0f
};

// ============================================================================
// 1. Exact Symmetry Transforms
// ============================================================================
inline bool should_flip_y(i64 by) {
    return by > 4000;
}

// Mirror Y: y -> 8000 - y, vy -> -vy. Leaves x, vx, teams, scores, kick_team untouched.
inline FastState mirror_y_state(const FastState& s) {
    FastState out = s;
    out.by = H - s.by;
    out.bvy = -s.bvy;
    for (int p = 0; p < 4; ++p) {
        out.py[p] = H - s.py[p];
        out.pvy[p] = -s.pvy[p];
    }
    return out;
}

// Y-Mirror Canonicalization: if by > 4000, mirror Y and set flipped=true.
inline FastState canonicalize_y(const FastState& s, bool& flipped) {
    flipped = should_flip_y(s.by);
    return flipped ? mirror_y_state(s) : s;
}

inline void unflip_y_action(i64& ay, i64& ky, bool flipped) {
    if (flipped) {
        ay = -ay;
        ky = -ky;
    }
}

inline void unflip_y_action_f(float& ay, float& ky, bool flipped) {
    if (flipped) {
        ay = -ay;
        ky = -ky;
    }
}

// Exact X-Mirror Opponent Transform (NEVER 180-deg rotation!):
// x -> 12000 - x, vx -> -vx, y & vy UNCHANGED, swap teams (0,1) <-> (2,3),
// swap score[0] <-> score[1], flip kick_team -> 1 - kick_team.
inline FastState mirror_x_state(const FastState& s) {
    FastState out = s;
    out.bx = W - s.bx;
    out.bvx = -s.bvx;
    // by, bvy UNCHANGED
    out.score[0] = s.score[1];
    out.score[1] = s.score[0];
    out.kick_team = 1 - s.kick_team;
    constexpr int perm[4] = {2, 3, 0, 1};
    for (int p = 0; p < 4; ++p) {
        const int src = perm[p];
        out.px[p] = W - s.px[src];
        out.py[p] = s.py[src];
        out.pvx[p] = -s.pvx[src];
        out.pvy[p] = s.pvy[src];
        out.cd[p] = s.cd[src];
    }
    return out;
}

// Context 9-dim builder:
// [clamp(d/8,-1,1), tanh(d/3), 1[d>0], 1[d==0], left/1200, log1p(left)/log1p(1200),
//  (300-stall_rem)/300, stall_rem<=30, ko]
inline void build_ctx9(i64 my_score, i64 opp_score, i64 t, i64 last_kick_t, int kick_team, float ctx9[9]) {
    const i64 d = my_score - opp_score;
    const i64 left_raw = STEPS - t;
    const i64 left = (left_raw < 0) ? 0 : (left_raw > STEPS ? STEPS : left_raw);
    const i64 stall_el_raw = t - last_kick_t;
    const i64 stall_el = (stall_el_raw < 0) ? 0 : (stall_el_raw > STALL ? STALL : stall_el_raw);
    const i64 stall_rem = STALL - stall_el;

    const float df = static_cast<float>(d);
    const float d_div8 = df / 8.0f;
    ctx9[0] = (d_div8 < -1.0f) ? -1.0f : (d_div8 > 1.0f ? 1.0f : d_div8);
    ctx9[1] = std::tanh(df / 3.0f);
    ctx9[2] = (d > 0) ? 1.0f : 0.0f;
    ctx9[3] = (d == 0) ? 1.0f : 0.0f;
    ctx9[4] = static_cast<float>(left) / 1200.0f;
    ctx9[5] = std::log1p(static_cast<float>(left)) / FEAT_LOG1P_1200;
    ctx9[6] = static_cast<float>(300 - stall_rem) / 300.0f;
    ctx9[7] = (stall_rem <= 30) ? 1.0f : 0.0f;
    ctx9[8] = (kick_team == 0) ? 1.0f : 0.0f;
}

inline void build_ctx9(const FastState& s, float ctx9[9]) {
    build_ctx9(s.score[0], s.score[1], s.t, s.last_kick_t, s.kick_team, ctx9);
}

// Flip ctx9 under X-mirror: d -> -d, ko -> 1 - ko
inline void mirror_x_ctx9(const float in[9], float out[9]) {
    out[0] = -in[0];
    out[1] = -in[1];
    out[2] = (in[2] == 0.0f && in[3] == 0.0f) ? 1.0f : 0.0f; // 1[-d > 0] = 1[d < 0]
    out[3] = in[3];
    out[4] = in[4];
    out[5] = in[5];
    out[6] = in[6];
    out[7] = in[7];
    out[8] = 1.0f - in[8];
}

// ============================================================================
// Online Opponent Behavior EMA Tracker (zero-initialized)
// [keeper_depth_ema, press_dist_ema, shot_range_ema, keepaway_ratio_ema, kick_power_ema]
// ============================================================================
struct OppEmaTracker {
    float ema[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    bool has_kick_sample = false;

    void reset() {
        for (int i = 0; i < 5; ++i) ema[i] = 0.0f;
        has_kick_sample = false;
    }

    // Update from team-0 canonical FastState (alpha = 0.05 per step for positional stats, 0.2 per opp kick)
    void update(const FastState& s, bool opp_kicked, i64 opp_kx = 0, i64 opp_ky = 0) {
        // 0: opponent keeper depth (min distance of opp players to opp goal x=12000) / 6000
        const float d2 = static_cast<float>(W - s.px[2]);
        const float d3 = static_cast<float>(W - s.px[3]);
        const float keeper_depth = std::min(d2, d3) / 6000.0f;
        // 1: opponent press distance (min dist of opp players to ball) / 6000
        const float db2 = std::sqrt(static_cast<float>((s.bx - s.px[2]) * (s.bx - s.px[2]) +
                                                       (s.by - s.py[2]) * (s.by - s.py[2])));
        const float db3 = std::sqrt(static_cast<float>((s.bx - s.px[3]) * (s.bx - s.px[3]) +
                                                       (s.by - s.py[3]) * (s.by - s.py[3])));
        const float press_dist = std::min(db2, db3) / 6000.0f;
        constexpr float a_pos = 0.05f;
        ema[0] += a_pos * (std::min(keeper_depth, 1.5f) - ema[0]);
        ema[1] += a_pos * (std::min(press_dist, 1.5f) - ema[1]);

        if (opp_kicked) {
            // opp_kx, opp_ky in world coords (so shot toward our goal x=0 has opp_kx < 0)
            const float kmag = std::sqrt(static_cast<float>(opp_kx * opp_kx + opp_ky * opp_ky));
            const float kick_pow = kmag / 800.0f;
            const bool toward_our_goal = (opp_kx < -200);
            const float shot_range = toward_our_goal ? (static_cast<float>(s.bx) / 12000.0f) : ema[2];
            const float is_keepaway = (opp_kx > 50 || kmag < 350.0f) ? 1.0f : 0.0f;
            const float a_k = has_kick_sample ? 0.20f : 0.50f;
            if (toward_our_goal) ema[2] += a_k * (shot_range - ema[2]);
            ema[3] += a_k * (is_keepaway - ema[3]);
            ema[4] += a_k * (std::min(kick_pow, 1.0f) - ema[4]);
            has_kick_sample = true;
        }
    }
};

// ============================================================================
// 2. Exact Action Spaces (Shared Bit-for-Bit with features_jax.py)
// ============================================================================
// 65 Polar Move Primitives:
//   0..31  : 32 uniform angles (k * 11.25 deg) at radius 40, clamped via clamp_len(40)
//   32..63 : 32 uniform angles (k * 11.25 deg) at radius 20, clamped via clamp_len(20)
//   64     : (0, 0)
constexpr i64 MOVE_65[65][2] = {
    // 0..31: mag 40
    { 40,   0}, { 39,   8}, { 37,  15}, { 33,  22},
    { 28,  28}, { 22,  33}, { 15,  37}, {  8,  39},
    {  0,  40}, { -8,  39}, {-15,  37}, {-22,  33},
    {-28,  28}, {-33,  22}, {-37,  15}, {-39,   8},
    {-40,   0}, {-39,  -8}, {-37, -15}, {-33, -22},
    {-28, -28}, {-22, -33}, {-15, -37}, { -8, -39},
    {  0, -40}, {  8, -39}, { 15, -37}, { 22, -33},
    { 28, -28}, { 33, -22}, { 37, -15}, { 39,  -8},
    // 32..63: mag 20
    { 20,   0}, { 19,   4}, { 18,   8}, { 16,  11},
    { 14,  14}, { 11,  16}, {  8,  18}, {  4,  19},
    {  0,  20}, { -4,  19}, { -8,  18}, {-11,  16},
    {-14,  14}, {-16,  11}, {-18,   8}, {-19,   4},
    {-20,   0}, {-19,  -4}, {-18,  -8}, {-16, -11},
    {-14, -14}, {-11, -16}, { -8, -18}, { -4, -19},
    {  0, -20}, {  4, -19}, {  8, -18}, { 11, -16},
    { 14, -14}, { 16, -11}, { 18,  -8}, { 19,  -4},
    // 64: (0, 0)
    {  0,   0}
};

// Y-mirror index mapping for MOVE_65: MOVE_65[MOVE_65_MIRROR_Y[i]] == (MOVE_65[i][0], -MOVE_65[i][1])
constexpr int MOVE_65_MIRROR_Y[65] = {
     0, 31, 30, 29, 28, 27, 26, 25, 24, 23, 22, 21, 20, 19, 18, 17,
    16, 15, 14, 13, 12, 11, 10,  9,  8,  7,  6,  5,  4,  3,  2,  1,
    32, 63, 62, 61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 51, 50, 49,
    48, 47, 46, 45, 44, 43, 42, 41, 40, 39, 38, 37, 36, 35, 34, 33,
    64
};

// 24 uniform full-power (800) rays (15 deg steps, strictly Y-symmetric, clamped <= 800)
constexpr i64 RAY_24_800[24][2] = {
    { 800,    0}, { 772,  207}, { 692,  400}, { 565,  565},
    { 400,  692}, { 207,  772}, {   0,  800}, {-207,  772},
    {-400,  692}, {-565,  565}, {-692,  400}, {-772,  207},
    {-800,    0}, {-772, -207}, {-692, -400}, {-565, -565},
    {-400, -692}, {-207, -772}, {   0, -800}, { 207, -772},
    { 400, -692}, { 565, -565}, { 692, -400}, { 772, -207}
};

// 24 uniform mid-power (520) rays (15 deg steps)
constexpr i64 RAY_24_520[24][2] = {
    { 520,    0}, { 502,  134}, { 450,  260}, { 367,  367},
    { 260,  450}, { 134,  502}, {   0,  520}, {-134,  502},
    {-260,  450}, {-367,  367}, {-450,  260}, {-502,  134},
    {-520,    0}, {-502, -134}, {-450, -260}, {-367, -367},
    {-260, -450}, {-134, -502}, {   0, -520}, { 134, -502},
    { 260, -450}, { 367, -367}, { 450, -260}, { 502, -134}
};

// 8 soft dribble/nudge kicks (280, 45 deg steps)
constexpr i64 RAY_8_280[8][2] = {
    { 280,    0}, { 197,  197}, {   0,  280}, {-197,  197},
    {-280,    0}, {-197, -197}, {   0, -280}, { 197, -197}
};

// 8 tight dribble kicks (180, 45 deg steps)
constexpr i64 RAY_8_180[8][2] = {
    { 180,    0}, { 127,  127}, {   0,  180}, {-127,  127},
    {-180,    0}, {-127, -127}, {   0, -180}, { 127, -127}
};

// 8 medium-soft dribble kicks (380, 45 deg steps)
constexpr i64 RAY_8_380[8][2] = {
    { 380,    0}, { 268,  268}, {   0,  380}, {-268,  268},
    {-380,    0}, {-268, -268}, {   0, -380}, { 268, -268}
};

// 8 fine forward attack rays at +-7.5, +-22.5, +-37.5, +-52.5 deg (power 800)
constexpr i64 RAY_8_FWD_FINE[8][2] = {
    { 793,  104}, { 793, -104},
    { 739,  306}, { 739, -306},
    { 634,  487}, { 634, -487},
    { 487,  634}, { 487, -634}
};

// Pure-integer bit-exact vector scaling to magnitude `mag` (100% identical in C++ & JAX int32!)
inline void scale_vec_exact(i64 dx, i64 dy, i64 mag, i64& out_x, i64& out_y) {
    const i64 d2 = dx * dx + dy * dy;
    if (d2 == 0) {
        out_x = 0;
        out_y = 0;
        return;
    }
    const i64 d = isqrt_fast(d2);
    out_x = (dx * mag) / d;
    out_y = (dy * mag) / d;
    clamp_len_fast(out_x, out_y, mag);
}

// Exact analytic 1-bounce bank shot off top wall (y=150) or bottom wall (y=7850) with e=0.8.
// Ball starts at (bx, by), bounces off y_wall, reaches (12000, gy) at kick power `mag`.
// Since 1/e = 5/4 = 1.25:
//   top wall (top=true) : dy = -((by - 150) + (5*(gy - 150))/4)
//   bot wall (top=false): dy = +((7850 - by) + (5*(7850 - gy))/4)
inline void analytic_bank_kick(i64 bx, i64 by, i64 gy, bool top_wall, i64 mag, i64& out_x, i64& out_y) {
    const i64 dx = W - bx;
    i64 dy;
    if (top_wall) {
        const i64 d1 = by - RB;
        const i64 d2 = gy - RB;
        dy = -(d1 + (5 * d2) / 4);
    } else {
        const i64 d1 = (H - RB) - by;
        const i64 d2 = (H - RB) - gy;
        dy = +(d1 + (5 * d2) / 4);
    }
    scale_vec_exact(dx, dy, mag, out_x, out_y);
}

// Exact lead pass to teammate at horizon `t_idx` with optional (x_off, y_off) shift.
// Uses integer milli-units for g_drift and b_drift so C++ & JAX match bit-for-bit.
inline void lead_pass_kick(i64 bx, i64 by, i64 mate_x, i64 mate_y, i64 mate_vx, i64 mate_vy,
                           i64 g_milli, i64 b_milli, i64 x_off, i64 y_off, i64& out_x, i64& out_y) {
    i64 tx = mate_x + (mate_vx * g_milli) / 1000 + x_off;
    i64 ty = mate_y + (mate_vy * g_milli) / 1000 + y_off;
    if (tx < 400) tx = 400;
    if (tx > W - 400) tx = W - 400;
    if (ty < 400) ty = 400;
    if (ty > H - 400) ty = H - 400;
    out_x = ((tx - bx) * 1000) / b_milli;
    out_y = ((ty - by) * 1000) / b_milli;
    clamp_len_fast(out_x, out_y, KICK_MAX);
}

// Build 53 Semantic Kick Primitives:
//   0      : No-kick (0, 0)
//   1..8   : 8 direct goal-mouth aim points (y = 3080..4920, symmetric around 4000)
//   9..11  : 3 exact analytic 1-bounce top-wall bank shots (y_w=150, e=0.8)
//   12..14 : 3 exact analytic 1-bounce bottom-wall bank shots (y_w=7850, e=0.8)
//   15..18 : 4 lead passes to teammate (t = 4, 7, 10, 13)
//   19..20 : 2 forward-shifted lead passes (t = 8 +900x, t = 12 +1800x)
//   21..44 : 24 uniform full-power (800) rays (15 deg steps)
//   45..52 : 8 soft dribble/nudge kicks (280, 45 deg steps)
inline void build_kicks_53(i64 bx, i64 by, i64 mate_x, i64 mate_y, i64 mate_vx, i64 mate_vy,
                           i64 out[53][2]) {
    // 0: No-kick
    out[0][0] = 0;
    out[0][1] = 0;

    // 1..8: 8 direct goal-mouth shots (strictly symmetric around 4000)
    constexpr i64 GOAL8_Y[8] = {3080, 3343, 3606, 3869, 4131, 4394, 4657, 4920};
    for (int i = 0; i < 8; ++i) {
        scale_vec_exact(W - bx, GOAL8_Y[i] - by, KICK_MAX, out[1 + i][0], out[1 + i][1]);
    }

    // 9..14: 6 exact analytic 1-bounce bank shots (3 top wall, 3 bottom wall)
    constexpr i64 BANK3_Y[3] = {3500, 4000, 4500};
    for (int i = 0; i < 3; ++i) {
        analytic_bank_kick(bx, by, BANK3_Y[i], true, KICK_MAX, out[9 + i][0], out[9 + i][1]);
    }
    for (int i = 0; i < 3; ++i) {
        analytic_bank_kick(bx, by, BANK3_Y[i], false, KICK_MAX, out[12 + i][0], out[12 + i][1]);
    }

    // 15..20: 6 lead passes to teammate
    // t=4 (g=3439, b=3824), t=7 (g=5217, b=6401), t=10 (g=6513, b=8753), t=13 (g=7458, b=10897)
    // t=8 +900x (g=5695, b=7209), t=12 +1800x (g=7176, b=10203)
    constexpr i64 PASS_G[6] = {3439, 5217, 6513, 7458, 5695, 7176};
    constexpr i64 PASS_B[6] = {3824, 6401, 8753, 10897, 7209, 10203};
    constexpr i64 PASS_XO[6] = {0, 0, 0, 0, 900, 1800};
    for (int i = 0; i < 6; ++i) {
        lead_pass_kick(bx, by, mate_x, mate_y, mate_vx, mate_vy,
                       PASS_G[i], PASS_B[i], PASS_XO[i], 0, out[15 + i][0], out[15 + i][1]);
    }

    // 21..44: 24 uniform full-power (800) rays
    for (int i = 0; i < 24; ++i) {
        out[21 + i][0] = RAY_24_800[i][0];
        out[21 + i][1] = RAY_24_800[i][1];
    }

    // 45..52: 8 soft dribble/nudge kicks (280)
    for (int i = 0; i < 8; ++i) {
        out[45 + i][0] = RAY_8_280[i][0];
        out[45 + i][1] = RAY_8_280[i][1];
    }
}

// Build 160 Fixed Candidate Kicks:
//   0..52    : Exact 53 semantic kicks from build_kicks_53
//   53..68   : 16 dense direct goal-mouth shots (power 800, y=3060..4940)
//   69..76   : 8 mid-power (520) direct goal-mouth shots (y=3080..4920)
//   77..84   : 8 dense top-wall 1-bounce bank shots (power 800)
//   85..92   : 8 dense bottom-wall 1-bounce bank shots (power 800)
//   93..97   : 5 mid-power (580) top-wall bank shots
//   98..102  : 5 mid-power (580) bottom-wall bank shots
//   103..110 : 8 extra teammate through/wing/back passes
//   111..134 : 24 uniform mid-power (520) rays (15 deg)
//   135..142 : 8 tight dribble rays (180, 45 deg)
//   143..150 : 8 medium dribble rays (380, 45 deg)
//   151..158 : 8 fine forward attack rays (power 800, +-7.5..+-52.5 deg)
//   159      : 1 straight placed power (640, 0)
inline void build_kicks_160(i64 bx, i64 by, i64 mate_x, i64 mate_y, i64 mate_vx, i64 mate_vy,
                            i64 out[160][2]) {
    // 0..52: exact 53 semantic kicks
    build_kicks_53(bx, by, mate_x, mate_y, mate_vx, mate_vy, out);

    // 53..68: 16 dense direct goal shots (strictly symmetric around 4000)
    constexpr i64 GOAL16_Y[16] = {
        3060, 3185, 3311, 3436, 3561, 3687, 3812, 3937,
        4063, 4188, 4313, 4439, 4564, 4689, 4815, 4940
    };
    for (int i = 0; i < 16; ++i) {
        scale_vec_exact(W - bx, GOAL16_Y[i] - by, KICK_MAX, out[53 + i][0], out[53 + i][1]);
    }

    // 69..76: 8 mid-power (520) direct goal shots
    constexpr i64 GOAL8_Y[8] = {3080, 3343, 3606, 3869, 4131, 4394, 4657, 4920};
    for (int i = 0; i < 8; ++i) {
        scale_vec_exact(W - bx, GOAL8_Y[i] - by, 520, out[69 + i][0], out[69 + i][1]);
    }

    // 77..92: 16 dense 1-bounce bank shots (8 top, 8 bottom, power 800)
    constexpr i64 BANK8_Y[8] = {3120, 3371, 3623, 3874, 4126, 4377, 4629, 4880};
    for (int i = 0; i < 8; ++i) {
        analytic_bank_kick(bx, by, BANK8_Y[i], true, KICK_MAX, out[77 + i][0], out[77 + i][1]);
    }
    for (int i = 0; i < 8; ++i) {
        analytic_bank_kick(bx, by, BANK8_Y[i], false, KICK_MAX, out[85 + i][0], out[85 + i][1]);
    }

    // 93..102: 10 mid-power (580) 1-bounce bank shots (5 top, 5 bottom)
    constexpr i64 BANK5_Y[5] = {3200, 3600, 4000, 4400, 4800};
    for (int i = 0; i < 5; ++i) {
        analytic_bank_kick(bx, by, BANK5_Y[i], true, 580, out[93 + i][0], out[93 + i][1]);
    }
    for (int i = 0; i < 5; ++i) {
        analytic_bank_kick(bx, by, BANK5_Y[i], false, 580, out[98 + i][0], out[98 + i][1]);
    }

    // 103..110: 8 extra teammate passes (wing shifts + through + safe back-passes)
    // t=6: g=4686, b=5568; t=9: g=6126, b=7992
    constexpr i64 EX_G[8]  = {4686, 4686, 6126, 6126, 4686, 6126, 4686, 6126};
    constexpr i64 EX_B[8]  = {5568, 5568, 7992, 7992, 5568, 7992, 5568, 7992};
    constexpr i64 EX_XO[8] = { 450,  450, 1350, 1350,  450, 1350, -800, -1400};
    constexpr i64 EX_YO[8] = {-500,  500, -500,  500,    0,    0,    0,     0};
    for (int i = 0; i < 8; ++i) {
        lead_pass_kick(bx, by, mate_x, mate_y, mate_vx, mate_vy,
                       EX_G[i], EX_B[i], EX_XO[i], EX_YO[i], out[103 + i][0], out[103 + i][1]);
    }

    // 111..134: 24 uniform mid-power (520) rays
    for (int i = 0; i < 24; ++i) {
        out[111 + i][0] = RAY_24_520[i][0];
        out[111 + i][1] = RAY_24_520[i][1];
    }

    // 135..142: 8 tight dribble rays (180)
    for (int i = 0; i < 8; ++i) {
        out[135 + i][0] = RAY_8_180[i][0];
        out[135 + i][1] = RAY_8_180[i][1];
    }

    // 143..150: 8 medium dribble rays (380)
    for (int i = 0; i < 8; ++i) {
        out[143 + i][0] = RAY_8_380[i][0];
        out[143 + i][1] = RAY_8_380[i][1];
    }

    // 151..158: 8 fine forward attack rays (800)
    for (int i = 0; i < 8; ++i) {
        out[151 + i][0] = RAY_8_FWD_FINE[i][0];
        out[151 + i][1] = RAY_8_FWD_FINE[i][1];
    }

    // 159: straight placed shot (640, 0)
    out[159][0] = 640;
    out[159][1] = 0;
}

// ============================================================================
// 3. Shared Pure-Arithmetic Helper Kernels (Identical in features_jax.py)
// ============================================================================
namespace detail {

inline float clampf(float x, float lo, float hi) {
    return (x < lo) ? lo : (x > hi ? hi : x);
}

// Bit-exact IEEE-754 float32 sqrt without GCC -O2 libm errno-barrier overhead (baseline x86-64 SSE1)
inline float fast_sqrtf(float x) {
#if defined(__SSE__) || defined(_M_X64) || defined(_M_AMD64)
    return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x)));
#else
    return std::sqrt(x);
#endif
}

// Fast pure-arithmetic atan2(y, x) (max error < 1.5e-5 rad, zero libm calls, exact C++ <-> JAX parity)
inline float fast_atan_unit(float z) {
    const float z2 = z * z;
    return z * (0.9998660f + z2 * (-0.3302995f + z2 * (0.1801410f + z2 * (-0.0851330f + z2 * 0.0208351f))));
}

inline float fast_atan2(float y, float x) {
    const float ax = std::fabs(x);
    const float ay = std::fabs(y);
    const float mx = (ax > ay) ? ax : ay;
    const float x_safe = (ax >= 1e-12f) ? x : 1.0f;
    const float y_safe = (ay >= 1e-12f) ? y : 1.0f;
    const bool ge = (ax >= ay);
    const float z = ge ? (y / x_safe) : (x / y_safe);
    const float u = fast_atan_unit(z);
    const float half_pi = 1.57079632679f;
    const float pi_sign = (y >= 0.0f) ? FEAT_PI : -FEAT_PI;
    const float a_ge = u + ((x < 0.0f) ? pi_sign : 0.0f);
    const float a_lt = ((y >= 0.0f) ? half_pi : -half_pi) - u;
    return (mx >= 1e-12f) ? (ge ? a_ge : a_lt) : 0.0f;
}

// Fast pure-arithmetic asin(r) for r in [0, 1] (Abramowitz & Stegun 4.4.45, max error < 2e-5 rad)
inline float fast_asin_pos(float r) {
    const float rc = clampf(r, 0.0f, 1.0f);
    const float s = fast_sqrtf(1.0f - rc);
    const float p = 1.5707288f + rc * (-0.2121144f + rc * (0.0742610f - rc * 0.0187293f));
    return 1.57079632679f - s * p;
}

// Fast pure-arithmetic crossing time t from req = (1 - 0.97^t)/0.03 (zero std::log calls!)
// Uses -ln(1 - u) = 2*(w + w^3/3 + w^5/5 + w^7/7) where u = 0.03*req, w = u/(2-u).
inline float fast_t_from_req(float req) {
    const float u = clampf(0.03f * req, 0.0f, 0.96f);
    const float w = u / (2.0f - u);
    const float w2 = w * w;
    const float neg_ln = 2.0f * w * (1.0f + w2 * (0.33333334f + w2 * (0.2f + w2 * 0.14285715f)));
    return neg_ln * (1.0f / 0.030459207484708574f);
}

// Analytic 1-bounce reflection on y in [150, 7850] with e=0.8 (Y-mirror exact!)
inline float reflect_y_once(float y_raw) {
    float y = y_raw;
    if (y_raw < 150.0f) {
        y = 150.0f + 0.8f * (150.0f - y_raw);
    } else if (y_raw > 7850.0f) {
        y = 7850.0f - 0.8f * (y_raw - 7850.0f);
    }
    return clampf(y, 150.0f, 7850.0f);
}

// Precompute 8-point closed-form coasted ball positions
inline void coast_ball_8(float bx, float by, float bvx, float bvy, float bx_k[8], float by_k[8]) {
    bx_k[0] = clampf(bx, 150.0f, 11850.0f);
    by_k[0] = reflect_y_once(by);
    for (int k = 1; k < ETA_GRID_N; ++k) {
        const float d = ETA_B_DRIFT_F[k];
        bx_k[k] = clampf(bx + bvx * d, 150.0f, 11850.0f);
        by_k[k] = reflect_y_once(by + bvy * d);
    }
}

// 4-player simultaneous C0-continuous closed-form kinematic race ETAs on 8-point grid.
// Uses baseline x86-64 SSE1 4-wide SIMD (zero branches in scan!) with bit-exact scalar fallback.
inline void compute_all_etas_4(const float px[4], const float py[4],
                               const float pvx[4], const float pvy[4],
                               const float cd_f[4],
                               const float bx_k[8], const float by_k[8],
                               float eta_k[4], float eta_b[4]) {
#if defined(__SSE__) || defined(_M_X64) || defined(_M_AMD64)
    const __m128 vpx = _mm_loadu_ps(px);
    const __m128 vpy = _mm_loadu_ps(py);
    const __m128 vvx = _mm_loadu_ps(pvx);
    const __m128 vvy = _mm_loadu_ps(pvy);

    float d2_mat[8][4];
    unsigned kp_bits[4] = {0, 0, 0, 0};
    unsigned bp_bits[4] = {0, 0, 0, 0};
    for (int k = 0; k < ETA_GRID_N; ++k) {
        const __m128 gd = _mm_set1_ps(ETA_G_DRIFT_F[k]);
        const __m128 dx = _mm_sub_ps(_mm_set1_ps(bx_k[k]), _mm_add_ps(vpx, _mm_mul_ps(vvx, gd)));
        const __m128 dy = _mm_sub_ps(_mm_set1_ps(by_k[k]), _mm_add_ps(vpy, _mm_mul_ps(vvy, gd)));
        const __m128 d2 = _mm_add_ps(_mm_mul_ps(dx, dx), _mm_mul_ps(dy, dy));
        _mm_storeu_ps(d2_mat[k], d2);
        const unsigned km = static_cast<unsigned>(_mm_movemask_ps(_mm_cmple_ps(d2, _mm_set1_ps(ETA_RK2_F[k]))));
        const unsigned bm = static_cast<unsigned>(_mm_movemask_ps(_mm_cmple_ps(d2, _mm_set1_ps(ETA_RB2_F[k]))));
        kp_bits[0] |= ((km & 1u) << k);
        kp_bits[1] |= (((km >> 1) & 1u) << k);
        kp_bits[2] |= (((km >> 2) & 1u) << k);
        kp_bits[3] |= (((km >> 3) & 1u) << k);
        bp_bits[0] |= ((bm & 1u) << k);
        bp_bits[1] |= (((bm >> 1) & 1u) << k);
        bp_bits[2] |= (((bm >> 2) & 1u) << k);
        bp_bits[3] |= (((bm >> 3) & 1u) << k);
    }

    for (int p = 0; p < 4; ++p) {
        const unsigned kb = kp_bits[p];
        const unsigned bb = bp_bits[p];
        float rk, rb;
        if (kb == 0u) {
            const float d_end = fast_sqrtf(d2_mat[ETA_GRID_N - 1][p]);
            rk = 20.0f + clampf((d_end - ETA_RK_F[ETA_GRID_N - 1]) * (1.0f / 400.0f), 0.0f, 10.0f);
            rb = 20.0f + clampf((d_end - ETA_RB_F[ETA_GRID_N - 1]) * (1.0f / 400.0f), 0.0f, 10.0f);
        } else {
            const int hk = __builtin_ctz(kb);
            if (hk == 0) {
                rk = 0.0f;
                if (bb == 0u) {
                    const float d_end = fast_sqrtf(d2_mat[ETA_GRID_N - 1][p]);
                    rb = 20.0f + clampf((d_end - ETA_RB_F[ETA_GRID_N - 1]) * (1.0f / 400.0f), 0.0f, 10.0f);
                } else {
                    const int hb = __builtin_ctz(bb);
                    if (hb == 0) {
                        rb = 0.0f;
                    } else {
                        const float mp = ETA_RB_F[hb - 1] - fast_sqrtf(d2_mat[hb - 1][p]);
                        const float mc = ETA_RB_F[hb] - fast_sqrtf(d2_mat[hb][p]);
                        const float den = mc - mp;
                        const float fr = (den > 1e-3f) ? clampf((-mp) / den, 0.0f, 1.0f) : 1.0f;
                        rb = ETA_T_F[hb - 1] + fr * (ETA_T_F[hb] - ETA_T_F[hb - 1]);
                    }
                }
            } else {
                const float dp = fast_sqrtf(d2_mat[hk - 1][p]);
                const float dc = fast_sqrtf(d2_mat[hk][p]);
                const float mp = ETA_RK_F[hk - 1] - dp;
                const float mc = ETA_RK_F[hk] - dc;
                const float den = mc - mp;
                const float inv_den = (den > 1e-3f) ? (1.0f / den) : 0.0f;
                const float fr = (den > 1e-3f) ? clampf((-mp) * inv_den, 0.0f, 1.0f) : 1.0f;
                const float dt = ETA_T_F[hk] - ETA_T_F[hk - 1];
                rk = ETA_T_F[hk - 1] + fr * dt;

                if (bb == 0u) {
                    const float d_end = fast_sqrtf(d2_mat[ETA_GRID_N - 1][p]);
                    rb = 20.0f + clampf((d_end - ETA_RB_F[ETA_GRID_N - 1]) * (1.0f / 400.0f), 0.0f, 10.0f);
                } else {
                    const int hb = __builtin_ctz(bb);
                    if (hb == hk) {
                        // Reuse dp, dc, inv_den (0 extra sqrts, 0 extra divs!)
                        const float frb = (den > 1e-3f) ? clampf((50.0f - mp) * inv_den, 0.0f, 1.0f) : 1.0f;
                        rb = ETA_T_F[hk - 1] + frb * dt;
                    } else if (hb == hk + 1) {
                        // Reuse dc as dp_b (only 1 sqrt!)
                        const float mpb = ETA_RB_F[hk] - dc;
                        const float mcb = ETA_RB_F[hb] - fast_sqrtf(d2_mat[hb][p]);
                        const float denb = mcb - mpb;
                        const float frb = (denb > 1e-3f) ? clampf((-mpb) / denb, 0.0f, 1.0f) : 1.0f;
                        rb = ETA_T_F[hk] + frb * (ETA_T_F[hb] - ETA_T_F[hk]);
                    } else {
                        const float mpb = ETA_RB_F[hb - 1] - fast_sqrtf(d2_mat[hb - 1][p]);
                        const float mcb = ETA_RB_F[hb] - fast_sqrtf(d2_mat[hb][p]);
                        const float denb = mcb - mpb;
                        const float frb = (denb > 1e-3f) ? clampf((-mpb) / denb, 0.0f, 1.0f) : 1.0f;
                        rb = ETA_T_F[hb - 1] + frb * (ETA_T_F[hb] - ETA_T_F[hb - 1]);
                    }
                }
            }
        }
        eta_k[p] = (rk < cd_f[p]) ? cd_f[p] : rk;
        eta_b[p] = rb;
    }
#else
    for (int p = 0; p < 4; ++p) {
        int hk = -1, hb = -1;
        float d2k_hit = 0.0f, d2k_prev = 0.0f;
        float d2b_hit = 0.0f, d2b_prev = 0.0f;
        float d2_last = 0.0f;
        for (int k = 0; k < ETA_GRID_N; ++k) {
            const float gd = ETA_G_DRIFT_F[k];
            const float dx = bx_k[k] - (px[p] + pvx[p] * gd);
            const float dy = by_k[k] - (py[p] + pvy[p] * gd);
            const float d2 = dx * dx + dy * dy;
            if (hk < 0) {
                if (d2 <= ETA_RK2_F[k]) { hk = k; d2k_hit = d2; }
                else d2k_prev = d2;
            }
            if (hb < 0) {
                if (d2 <= ETA_RB2_F[k]) { hb = k; d2b_hit = d2; }
                else d2b_prev = d2;
            }
            d2_last = d2;
            if (hk >= 0 && hb >= 0) break;
        }
        auto finish = [](int hit_k, float d2_hit, float d2_prev, float d2_end, const float reach_tbl[8]) -> float {
            if (hit_k == 0) return 0.0f;
            if (hit_k > 0) {
                const float m_prev = reach_tbl[hit_k - 1] - fast_sqrtf(d2_prev);
                const float m_curr = reach_tbl[hit_k] - fast_sqrtf(d2_hit);
                const float denom = m_curr - m_prev;
                const float frac = (denom > 1e-3f) ? clampf((-m_prev) / denom, 0.0f, 1.0f) : 1.0f;
                return ETA_T_F[hit_k - 1] + frac * (ETA_T_F[hit_k] - ETA_T_F[hit_k - 1]);
            }
            const float m20 = reach_tbl[ETA_GRID_N - 1] - fast_sqrtf(d2_end);
            return 20.0f + clampf((-m20) * (1.0f / 400.0f), 0.0f, 10.0f);
        };
        const float rk = finish(hk, d2k_hit, d2k_prev, d2_last, ETA_RK_F);
        eta_k[p] = (rk < cd_f[p]) ? cd_f[p] : rk;
        eta_b[p] = finish(hb, d2b_hit, d2b_prev, d2_last, ETA_RB_F);
    }
#endif
}

// Combined closed-form goal-mouth angular occlusion for ONE goal (reuses precomputed inv_db & skips behind-ball!)
inline void goal_occlusion_combined(float bx, float by, float gx, float dir,
                                    float d0x, float d0y, float dist0, float inv_d0,
                                    float d1x, float d1y, float dist1, float inv_d1,
                                    float scrx, float scry, float dists, float inv_ds, float out8[8]) {
    const float gx_dist = dir * (gx - bx);
    const float gx_safe = (gx_dist > 1.0f) ? gx_dist : 1.0f;
    const float a_lo = fast_atan2(3000.0f - by, gx_safe);
    const float a_hi = fast_atan2(5000.0f - by, gx_safe);
    const float goal_span = (a_hi - a_lo > 1e-4f) ? (a_hi - a_lo) : 1e-4f;
    const float inv_span = 1.0f / goal_span;

    const float dx0 = dir * (d0x - bx), dy0 = d0y - by;
    const bool in0_500 = (dx0 > -500.0f && dx0 < gx_dist + 500.0f);
    const float ac0 = in0_500 ? fast_atan2(dy0, dx0) : 0.0f;

    const float dx1 = dir * (d1x - bx), dy1 = d1y - by;
    const bool in1_500 = (dx1 > -500.0f && dx1 < gx_dist + 500.0f);
    const float ac1 = in1_500 ? fast_atan2(dy1, dx1) : 0.0f;

    auto eval_two = [&](float R, float& open_span, float& open_frac, float& max_gap) {
        auto make_iv = [&](float dx, float dist, float inv_d, float ac, float& lo, float& hi) {
            const bool active = (dx > -R) && (dx < gx_dist + R);
            const float ratio = (dist <= R) ? 1.0f : (R * inv_d);
            const float ha = active ? fast_asin_pos(ratio) : 0.0f;
            const float l = clampf(ac - ha, a_lo, a_hi);
            const float h = clampf(ac + ha, a_lo, a_hi);
            const bool valid = active && (h > l);
            lo = valid ? l : a_lo;
            hi = valid ? h : a_lo;
        };
        float l0, h0, l1, h1;
        make_iv(dx0, dist0, inv_d0, ac0, l0, h0);
        make_iv(dx1, dist1, inv_d1, ac1, l1, h1);
        const bool sw = (l0 > l1);
        const float sl0 = sw ? l1 : l0;
        const float sh0 = sw ? h1 : h0;
        const float sl1 = sw ? l0 : l1;
        const float sh1 = sw ? h0 : h1;
        const float ov_hi = (sh0 < sh1) ? sh0 : sh1;
        const float ov_lo = (sl0 > sl1) ? sl0 : sl1;
        const float overlap = (ov_hi > ov_lo) ? (ov_hi - ov_lo) : 0.0f;
        const float blocked = (sh0 - sl0) + (sh1 - sl1) - overlap;
        open_span = clampf(goal_span - blocked, 0.0f, goal_span);
        open_frac = open_span * inv_span;
        const float g0 = (sl0 > a_lo) ? (sl0 - a_lo) : 0.0f;
        const float g1 = (sl1 > sh0) ? (sl1 - sh0) : 0.0f;
        const float max_h = (sh0 > sh1) ? sh0 : sh1;
        const float g2 = (a_hi > max_h) ? (a_hi - max_h) : 0.0f;
        max_gap = std::max(g0, std::max(g1, g2));
    };

    float os450, of450, mg450, os500, of500, mg500;
    eval_two(450.0f, os450, of450, mg450);
    eval_two(500.0f, os500, of500, mg500);

    float scr_frac = 0.0f;
    const float dxs = dir * (scrx - bx), dys = scry - by;
    if (dxs > -450.0f && dxs < gx_dist + 450.0f) {
        const float acs = fast_atan2(dys, dxs);
        const float has = fast_asin_pos((dists <= 450.0f) ? 1.0f : (450.0f * inv_ds));
        const float ls = clampf(acs - has, a_lo, a_hi);
        const float hs = clampf(acs + has, a_lo, a_hi);
        if (hs > ls) scr_frac = (hs - ls) * inv_span;
    }

    out8[0] = goal_span * FEAT_INV_PI;
    out8[1] = os450 * FEAT_INV_PI;
    out8[2] = of450;
    out8[3] = mg450 * FEAT_INV_PI;
    out8[4] = os500 * FEAT_INV_PI;
    out8[5] = of500;
    out8[6] = mg500 * FEAT_INV_PI;
    out8[7] = scr_frac;
}

// Perpendicular clearance of point (px, py) from segment (ax, ay) -> (bx, by), normalized / 2000 in [0,1].
inline float segment_clearance(float ax, float ay, float bx, float by, float px, float py) {
    const float vx = bx - ax;
    const float vy = by - ay;
    const float v2 = vx * vx + vy * vy;
    if (v2 < 1.0f) return 1.0f;
    const float t = ((px - ax) * vx + (py - ay) * vy) / v2;
    if (t <= 0.0f || t >= 1.0f) return 1.0f;
    const float cx = ax + t * vx;
    const float cy = ay + t * vy;
    const float d = fast_sqrtf((px - cx) * (px - cx) + (py - cy) * (py - cy));
    return clampf(d * (1.0f / 2000.0f), 0.0f, 1.0f);
}

// Fill the 18 common ball features (index 0..17)
inline void fill_ball_18(float bx, float by, float bvx, float bvy, float out[18]) {
    const float bspd = fast_sqrtf(bvx * bvx + bvy * bvy);
    const float d_opp = fast_sqrtf((12000.0f - bx) * (12000.0f - bx) + (4000.0f - by) * (4000.0f - by));
    const float d_own = fast_sqrtf(bx * bx + (4000.0f - by) * (4000.0f - by));

    const float c1 = bx + by;
    const float c2 = (12000.0f - bx) + by;
    const float c3 = bx + (8000.0f - by);
    const float c4 = (12000.0f - bx) + (8000.0f - by);
    const float cmin = std::min(std::min(c1, c2), std::min(c3, c4));

    float opp_mouth = 0.0f, opp_eta = 0.0f;
    float own_mouth = 0.0f, own_eta = 0.0f;
    if (bvx > 10.0f) {
        const float req = (12000.0f - bx) / bvx;
        if (req >= 0.0f && req < 32.0f) {
            const float t_c = fast_t_from_req(req);
            const float yc = reflect_y_once(by + bvy * req);
            opp_mouth = clampf(1.0f - std::fabs(yc - 4000.0f) * (1.0f / 1500.0f), -1.0f, 1.0f);
            opp_eta = clampf(1.0f - t_c * (1.0f / 30.0f), 0.0f, 1.0f);
        }
    } else if (bvx < -10.0f) {
        const float req = bx / (-bvx);
        if (req >= 0.0f && req < 32.0f) {
            const float t_c = fast_t_from_req(req);
            const float yc = reflect_y_once(by + bvy * req);
            own_mouth = clampf(1.0f - std::fabs(yc - 4000.0f) * (1.0f / 1500.0f), -1.0f, 1.0f);
            own_eta = clampf(1.0f - t_c * (1.0f / 30.0f), 0.0f, 1.0f);
        }
    }

    const float b5x = clampf(bx + B_DRIFT_F[5] * bvx, 150.0f, 11850.0f);
    const float b5y = reflect_y_once(by + B_DRIFT_F[5] * bvy);

    out[0]  = (bx - 6000.0f) * (1.0f / 6000.0f);
    out[1]  = (by - 4000.0f) * (1.0f / 4000.0f);
    out[2]  = bvx * (1.0f / 800.0f);
    out[3]  = bvy * (1.0f / 800.0f);
    out[4]  = bspd * (1.0f / 800.0f);
    out[5]  = d_opp * (1.0f / 12000.0f);
    out[6]  = d_own * (1.0f / 12000.0f);
    out[7]  = (12000.0f - bx) * (1.0f / 12000.0f);
    out[8]  = std::min(bx, 12000.0f - bx) * (1.0f / 6000.0f);
    out[9]  = std::min(by, 8000.0f - by) * (1.0f / 4000.0f);
    out[10] = clampf((cmin - 1212.0f) * (1.0f / 3000.0f), 0.0f, 1.0f);
    out[11] = clampf((std::fabs(by - 4000.0f) - 1000.0f) * (1.0f / 3000.0f), -0.33333334f, 1.0f);
    out[12] = opp_mouth;
    out[13] = opp_eta;
    out[14] = own_mouth;
    out[15] = own_eta;
    out[16] = (b5x - 6000.0f) * (1.0f / 6000.0f);
    out[17] = (b5y - 4000.0f) * (1.0f / 4000.0f);
}

// Lightweight zero-copy canonical view + precomputed floats/dists/inv_db to avoid duplicate casts/sqrts/divs!
struct CanonCoords {
    i64 bx, by, bvx, bvy;
    i64 px[4], py[4], pvx[4], pvy[4], cd[4];
    float fpx[4], fpy[4], fpvx[4], fpvy[4], fcd[4];
    i64 d2_ball[4];
    float db[4], inv_db[4];
    bool ck[4];
    bool flipped;
};

inline CanonCoords make_canon(const FastState& s) {
    CanonCoords c;
    c.flipped = should_flip_y(s.by);
    c.bx = s.bx;
    c.bvx = s.bvx;
    c.by = c.flipped ? (H - s.by) : s.by;
    c.bvy = c.flipped ? (-s.bvy) : s.bvy;
    for (int p = 0; p < 4; ++p) {
        c.px[p] = s.px[p];
        c.py[p] = c.flipped ? (H - s.py[p]) : s.py[p];
        c.pvx[p] = s.pvx[p];
        c.pvy[p] = c.flipped ? (-s.pvy[p]) : s.pvy[p];
        c.cd[p] = s.cd[p];
        c.fpx[p] = static_cast<float>(c.px[p]);
        c.fpy[p] = static_cast<float>(c.py[p]);
        c.fpvx[p] = static_cast<float>(c.pvx[p]);
        c.fpvy[p] = static_cast<float>(c.pvy[p]);
        c.fcd[p] = static_cast<float>(c.cd[p]);
        const i64 dx = c.bx - c.px[p];
        const i64 dy = c.by - c.py[p];
        c.d2_ball[p] = dx * dx + dy * dy;
        c.db[p] = fast_sqrtf(static_cast<float>(c.d2_ball[p]));
        c.inv_db[p] = (c.db[p] > 1.0f) ? (1.0f / c.db[p]) : 1.0f;
        c.ck[p] = (c.cd[p] == 0) && (c.d2_ball[p] <= KICK_REACH2);
    }
    return c;
}

// Fill the 14 standard features for player `p` (target_gx = 12000 for team 0, 0 for team 1)
inline void fill_player_14(const CanonCoords& cs, int p, float bx, float by,
                           float target_gx, float eta_k, float eta_b, float out[14]) {
    const float px = cs.fpx[p], py = cs.fpy[p];
    const float pvx = cs.fpvx[p], pvy = cs.fpvy[p];
    const float pspd = fast_sqrtf(pvx * pvx + pvy * pvy);
    const float dx = bx - px;
    const float dy = by - py;
    const float db = cs.db[p];
    const float dtg = fast_sqrtf((target_gx - px) * (target_gx - px) + (4000.0f - py) * (4000.0f - py));
    const float vtb = (dx * pvx + dy * pvy) * cs.inv_db[p];

    out[0]  = (px - 6000.0f) * (1.0f / 6000.0f);
    out[1]  = (py - 4000.0f) * (1.0f / 4000.0f);
    out[2]  = pvx * (1.0f / 400.0f);
    out[3]  = pvy * (1.0f / 400.0f);
    out[4]  = pspd * (1.0f / 400.0f);
    out[5]  = dx * (1.0f / 12000.0f);
    out[6]  = dy * (1.0f / 8000.0f);
    out[7]  = db * (1.0f / 12000.0f);
    out[8]  = cs.fcd[p] * 0.2f;
    out[9]  = cs.ck[p] ? 1.0f : 0.0f;
    out[10] = clampf(eta_k * 0.04f, 0.0f, 1.2f);
    out[11] = clampf(eta_b * 0.04f, 0.0f, 1.2f);
    out[12] = dtg * (1.0f / 12000.0f);
    out[13] = vtb * (1.0f / 400.0f);
}

// Fill the 16 closed-form goal-mouth angular occlusion features
inline void fill_occlusion_16(const CanonCoords& cs, int s0, int s1, int o0, int o1,
                              float bx, float by, float out[16]) {
    const int s_far = (cs.d2_ball[s0] <= cs.d2_ball[s1]) ? s1 : s0;
    const int o_far = (cs.d2_ball[o0] <= cs.d2_ball[o1]) ? o1 : o0;

    goal_occlusion_combined(bx, by, 12000.0f, +1.0f,
                            cs.fpx[o0], cs.fpy[o0], cs.db[o0], cs.inv_db[o0],
                            cs.fpx[o1], cs.fpy[o1], cs.db[o1], cs.inv_db[o1],
                            cs.fpx[s_far], cs.fpy[s_far], cs.db[s_far], cs.inv_db[s_far],
                            out);
    goal_occlusion_combined(bx, by, 0.0f, -1.0f,
                            cs.fpx[s0], cs.fpy[s0], cs.db[s0], cs.inv_db[s0],
                            cs.fpx[s1], cs.fpy[s1], cs.db[s1], cs.inv_db[s1],
                            cs.fpx[o_far], cs.fpy[o_far], cs.db[o_far], cs.inv_db[o_far],
                            out + 8);
}

// Fill the 22 team race & summary features (reuses precomputed cs.db & cs.ck!)
inline void fill_team_summary_22(const CanonCoords& cs, int s0, int s1, int o0, int o1,
                                 const float eta_k[4], const float eta_b[4], float out[22]) {
    const float min_sk = std::min(eta_k[s0], eta_k[s1]), max_sk = std::max(eta_k[s0], eta_k[s1]);
    const float min_ok = std::min(eta_k[o0], eta_k[o1]), max_ok = std::max(eta_k[o0], eta_k[o1]);
    const float min_sb = std::min(eta_b[s0], eta_b[s1]);
    const float min_ob = std::min(eta_b[o0], eta_b[o1]);

    const bool cks0 = cs.ck[s0], cks1 = cs.ck[s1];
    const bool cko0 = cs.ck[o0], cko1 = cs.ck[o1];
    const bool s_any = cks0 || cks1;
    const bool o_any = cko0 || cko1;

    auto dist_f = [](float x0, float y0, float x1, float y1) -> float {
        return fast_sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
    };
    const float s0x = static_cast<float>(cs.px[s0]), s0y = static_cast<float>(cs.py[s0]);
    const float s1x = static_cast<float>(cs.px[s1]), s1y = static_cast<float>(cs.py[s1]);
    const float o0x = static_cast<float>(cs.px[o0]), o0y = static_cast<float>(cs.py[o0]);
    const float o1x = static_cast<float>(cs.px[o1]), o1y = static_cast<float>(cs.py[o1]);

    const float s_pair = dist_f(s0x, s0y, s1x, s1y);
    const float o_pair = dist_f(o0x, o0y, o1x, o1y);
    const float s_min_g = fast_sqrtf(std::min(s0x * s0x + (4000.0f - s0y) * (4000.0f - s0y),
                                              s1x * s1x + (4000.0f - s1y) * (4000.0f - s1y)));
    const float o_min_g = fast_sqrtf(std::min((12000.0f - o0x) * (12000.0f - o0x) + (4000.0f - o0y) * (4000.0f - o0y),
                                              (12000.0f - o1x) * (12000.0f - o1x) + (4000.0f - o1y) * (4000.0f - o1y)));
    const float s_min_b = std::min(cs.db[s0], cs.db[s1]);
    const float o_min_b = std::min(cs.db[o0], cs.db[o1]);

    const int s_beh = (cs.px[s0] <= cs.bx ? 1 : 0) + (cs.px[s1] <= cs.bx ? 1 : 0);
    const int o_beh = (cs.px[o0] >= cs.bx ? 1 : 0) + (cs.px[o1] >= cs.bx ? 1 : 0);

    out[0]  = clampf(min_sk * 0.04f, 0.0f, 1.2f);
    out[1]  = clampf(max_sk * 0.04f, 0.0f, 1.2f);
    out[2]  = clampf(min_ok * 0.04f, 0.0f, 1.2f);
    out[3]  = clampf(max_ok * 0.04f, 0.0f, 1.2f);
    out[4]  = clampf((min_ok - min_sk) * 0.1f, -1.0f, 1.0f);
    out[5]  = clampf((max_ok - max_sk) * 0.1f, -1.0f, 1.0f);
    out[6]  = clampf((min_ob - min_sb) * 0.1f, -1.0f, 1.0f);
    out[7]  = s_any ? 1.0f : 0.0f;
    out[8]  = o_any ? 1.0f : 0.0f;
    out[9]  = (s_any && o_any) ? 1.0f : 0.0f;
    out[10] = (cks0 && cks1) ? 1.0f : 0.0f;
    out[11] = (cko0 && cko1) ? 1.0f : 0.0f;
    out[12] = s_pair * (1.0f / 12000.0f);
    out[13] = o_pair * (1.0f / 12000.0f);
    out[14] = s_min_g * (1.0f / 12000.0f);
    out[15] = o_min_g * (1.0f / 12000.0f);
    out[16] = static_cast<float>(s_beh) * 0.5f;
    out[17] = static_cast<float>(o_beh) * 0.5f;
    out[18] = s_min_b * (1.0f / 12000.0f);
    out[19] = o_min_b * (1.0f / 12000.0f);
    out[20] = std::fabs(s1x - s0x) * (1.0f / 12000.0f);
    out[21] = std::fabs(o1x - o0x) * (1.0f / 12000.0f);
}

// Total-order lexicographic comparison on canonical (px, py, pvx, pvy, cd) for exact permutation invariance
inline bool lex_less(const CanonCoords& cs, int a, int b) {
    if (cs.px[a] != cs.px[b]) return cs.px[a] < cs.px[b];
    if (cs.py[a] != cs.py[b]) return cs.py[a] < cs.py[b];
    if (cs.pvx[a] != cs.pvx[b]) return cs.pvx[a] < cs.pvx[b];
    if (cs.pvy[a] != cs.pvy[b]) return cs.pvy[a] < cs.pvy[b];
    return cs.cd[a] <= cs.cd[b];
}

// Sort two seats by full canonical lexicographic order
inline void sort_pair_xy(const CanonCoords& cs, int a, int b, int& first, int& second) {
    if (lex_less(cs, a, b)) { first = a; second = b; }
    else { first = b; second = a; }
}

// Sort two seats by exact integer dist^2 to ball ascending, tie-break by lex_less
inline void sort_pair_ball(const CanonCoords& cs, int a, int b, int& first, int& second) {
    if (cs.d2_ball[a] < cs.d2_ball[b] || (cs.d2_ball[a] == cs.d2_ball[b] && lex_less(cs, a, b))) {
        first = a; second = b;
    } else {
        first = b; second = a;
    }
}

}  // namespace detail

// ============================================================================
// 4. Extractor 1: extract_value_126 (112 phys + 9 ctx + 5 opp_ema = 126)
// ============================================================================
// Split helper for Tick-0 input-decomposition cache: fills only the 112 physical features.
inline void extract_value_phys_112(const FastState& state, float out112[112]) {
    const detail::CanonCoords cs = detail::make_canon(state);

    const float bx = static_cast<float>(cs.bx);
    const float by = static_cast<float>(cs.by);
    const float bvx = static_cast<float>(cs.bvx);
    const float bvy = static_cast<float>(cs.bvy);

    // 1. Ball 18 features [0..17]
    detail::fill_ball_18(bx, by, bvx, bvy, out112);

    // 2. Coast ball on 8-point grid and compute 4 player ETAs in parallel (SSE 4-wide)
    float bx_k[8], by_k[8];
    detail::coast_ball_8(bx, by, bvx, bvy, bx_k, by_k);
    float eta_k[4], eta_b[4];
    detail::compute_all_etas_4(cs.fpx, cs.fpy, cs.fpvx, cs.fpvy, cs.fcd, bx_k, by_k, eta_k, eta_b);

    // 3. Sort within each team by canonical (px, py, pvx, pvy, cd)
    int s0, s1, o0, o1;
    detail::sort_pair_xy(cs, 0, 1, s0, s1);
    detail::sort_pair_xy(cs, 2, 3, o0, o1);

    // 4. 4 players x 14 = 56 features [18..73]
    detail::fill_player_14(cs, s0, bx, by, 12000.0f, eta_k[s0], eta_b[s0], out112 + 18);
    detail::fill_player_14(cs, s1, bx, by, 12000.0f, eta_k[s1], eta_b[s1], out112 + 32);
    detail::fill_player_14(cs, o0, bx, by,     0.0f, eta_k[o0], eta_b[o0], out112 + 46);
    detail::fill_player_14(cs, o1, bx, by,     0.0f, eta_k[o1], eta_b[o1], out112 + 60);

    // 5. Closed-form goal-mouth angular occlusion [74..89]
    detail::fill_occlusion_16(cs, s0, s1, o0, o1, bx, by, out112 + 74);

    // 6. Team race, control & spacing summaries [90..111]
    detail::fill_team_summary_22(cs, s0, s1, o0, o1, eta_k, eta_b, out112 + 90);
}

inline void extract_value_126(const FastState& state, const float ctx9[9],
                              const float* opp_ema5, float out126[126]) {
    extract_value_phys_112(state, out126);
    for (int i = 0; i < 9; ++i) out126[112 + i] = ctx9[i];
    if (opp_ema5 != nullptr) {
        for (int i = 0; i < 5; ++i) out126[121 + i] = opp_ema5[i];
    } else {
        for (int i = 0; i < 5; ++i) out126[121 + i] = 0.0f;
    }
}

// ============================================================================
// 5. Extractor 2: extract_root_156 (144 phys/actor + 9 ctx + 3 opp_ema = 156)
// ============================================================================
inline void extract_root_156(const FastState& state, int actor_seat,
                             const float ctx9[9], const float* opp_ema3, float out156[156]) {
    const detail::CanonCoords cs = detail::make_canon(state);

    const int me = actor_seat & 1;
    const int mate = 1 - me;
    int opp0, opp1;
    detail::sort_pair_ball(cs, 2, 3, opp0, opp1);

    const float bx = static_cast<float>(cs.bx);
    const float by = static_cast<float>(cs.by);
    const float bvx = static_cast<float>(cs.bvx);
    const float bvy = static_cast<float>(cs.bvy);

    // Block A: Ball + 1-step & 5-step forecast [0..21]
    detail::fill_ball_18(bx, by, bvx, bvy, out156);
    const float b1x = detail::clampf(bx + bvx, 150.0f, 11850.0f);
    const float b1y = detail::reflect_y_once(by + bvy);
    const float b5x = detail::clampf(bx + B_DRIFT_F[5] * bvx, 150.0f, 11850.0f);
    const float b5y = detail::reflect_y_once(by + B_DRIFT_F[5] * bvy);
    out156[18] = (b1x - 6000.0f) * (1.0f / 6000.0f);
    out156[19] = (b1y - 4000.0f) * (1.0f / 4000.0f);
    out156[20] = (bvx * 0.85873403f) * (1.0f / 800.0f); // 0.97^5
    out156[21] = (bvy * 0.85873403f) * (1.0f / 800.0f);

    // Coast ball & ETAs
    float bx_k[8], by_k[8];
    detail::coast_ball_8(bx, by, bvx, bvy, bx_k, by_k);
    float eta_k[4], eta_b[4];
    detail::compute_all_etas_4(cs.fpx, cs.fpy, cs.fpvx, cs.fpvy, cs.fcd, bx_k, by_k, eta_k, eta_b);

    // Block B: Actor `me` detailed [22..45]
    detail::fill_player_14(cs, me, bx, by, 12000.0f, eta_k[me], eta_b[me], out156 + 22);
    const float mex = static_cast<float>(cs.px[me]), mey = static_cast<float>(cs.py[me]);
    const float mevx = static_cast<float>(cs.pvx[me]), mevy = static_cast<float>(cs.pvy[me]);
    const i64 d2_me = (cs.bx - cs.px[me]) * (cs.bx - cs.px[me]) + (cs.by - cs.py[me]) * (cs.by - cs.py[me]);
    const i64 d2_mt = (cs.bx - cs.px[mate]) * (cs.bx - cs.px[mate]) + (cs.by - cs.py[mate]) * (cs.by - cs.py[mate]);

    out156[36] = detail::fast_sqrtf(mex * mex + (4000.0f - mey) * (4000.0f - mey)) * (1.0f / 12000.0f);
    out156[37] = (12000.0f - mex) * (1.0f / 12000.0f);
    out156[38] = (4000.0f - mey) * (1.0f / 4000.0f);
    out156[39] = (b1x - (mex + mevx)) * (1.0f / 12000.0f);
    out156[40] = (b1y - (mey + mevy)) * (1.0f / 8000.0f);
    out156[41] = (b5x - (mex + G_DRIFT_F[5] * mevx)) * (1.0f / 12000.0f);
    out156[42] = (b5y - (mey + G_DRIFT_F[5] * mevy)) * (1.0f / 8000.0f);
    out156[43] = std::min(mex, 12000.0f - mex) * (1.0f / 6000.0f);
    out156[44] = std::min(mey, 8000.0f - mey) * (1.0f / 4000.0f);
    out156[45] = (d2_me <= d2_mt) ? 1.0f : 0.0f;

    // Block C: Other 3 players (mate, opp0, opp1) x 18 = 54 [46..99]
    const int others[3] = {mate, opp0, opp1};
    const float tgx[3] = {12000.0f, 0.0f, 0.0f};
    for (int i = 0; i < 3; ++i) {
        const int p = others[i];
        float* dst = out156 + 46 + i * 18;
        detail::fill_player_14(cs, p, bx, by, tgx[i], eta_k[p], eta_b[p], dst);
        dst[14] = (static_cast<float>(cs.px[p]) - mex) * (1.0f / 12000.0f);
        dst[15] = (static_cast<float>(cs.py[p]) - mey) * (1.0f / 8000.0f);
        dst[16] = (static_cast<float>(cs.pvx[p]) - mevx) * (1.0f / 400.0f);
        dst[17] = (static_cast<float>(cs.pvy[p]) - mevy) * (1.0f / 400.0f);
    }

    // Block D: Goal-mouth angular occlusion [100..115]
    detail::fill_occlusion_16(cs, me, mate, opp0, opp1, bx, by, out156 + 100);

    // Block E: Team race & actor-relative summaries [116..143]
    detail::fill_team_summary_22(cs, me, mate, opp0, opp1, eta_k, eta_b, out156 + 116);
    out156[138] = detail::clampf((eta_k[mate] - eta_k[me]) * 0.1f, -1.0f, 1.0f);
    out156[139] = detail::clampf((eta_k[opp0] - eta_k[me]) * 0.1f, -1.0f, 1.0f);
    out156[140] = detail::clampf((eta_k[opp1] - eta_k[me]) * 0.1f, -1.0f, 1.0f);
    out156[141] = detail::segment_clearance(bx, by, static_cast<float>(cs.px[mate]), static_cast<float>(cs.py[mate]),
                                            static_cast<float>(cs.px[opp0]), static_cast<float>(cs.py[opp0]));
    out156[142] = detail::segment_clearance(bx, by, static_cast<float>(cs.px[mate]), static_cast<float>(cs.py[mate]),
                                            static_cast<float>(cs.px[opp1]), static_cast<float>(cs.py[opp1]));
    out156[143] = (cs.px[me] <= cs.bx) ? 1.0f : 0.0f;

    // Block F: ctx9 [144..152]
    for (int i = 0; i < 9; ++i) out156[144 + i] = ctx9[i];

    // Block G: opp_ema3 [153..155]
    if (opp_ema3 != nullptr) {
        for (int i = 0; i < 3; ++i) out156[153 + i] = opp_ema3[i];
    } else {
        for (int i = 0; i < 3; ++i) out156[153 + i] = 0.0f;
    }
}

// ============================================================================
// 6. Extractor 3A: extract_kick_shared_137 (128 board + 9 ctx = 137)
// ============================================================================
inline void extract_kick_shared_137(const FastState& state, int kicker_seat,
                                    const float ctx9[9], float out137[137]) {
    const detail::CanonCoords cs = detail::make_canon(state);

    const int me = kicker_seat & 1;
    const int mate = 1 - me;
    int opp0, opp1;
    detail::sort_pair_ball(cs, 2, 3, opp0, opp1);

    const float bx = static_cast<float>(cs.bx);
    const float by = static_cast<float>(cs.by);
    const float bvx = static_cast<float>(cs.bvx);
    const float bvy = static_cast<float>(cs.bvy);

    // [0..21]: Ball + 1-step & 5-step forecast
    detail::fill_ball_18(bx, by, bvx, bvy, out137);
    const float b1x = detail::clampf(bx + bvx, 150.0f, 11850.0f);
    const float b1y = detail::reflect_y_once(by + bvy);
    out137[18] = (b1x - 6000.0f) * (1.0f / 6000.0f);
    out137[19] = (b1y - 4000.0f) * (1.0f / 4000.0f);
    out137[20] = (bvx * 0.85873403f) * (1.0f / 800.0f);
    out137[21] = (bvy * 0.85873403f) * (1.0f / 800.0f);

    // Coast ball & ETAs
    float bx_k[8], by_k[8];
    detail::coast_ball_8(bx, by, bvx, bvy, bx_k, by_k);
    float eta_k[4], eta_b[4];
    detail::compute_all_etas_4(cs.fpx, cs.fpy, cs.fpvx, cs.fpvy, cs.fcd, bx_k, by_k, eta_k, eta_b);

    // [22..37]: Kicker `me` (16 floats)
    detail::fill_player_14(cs, me, bx, by, 12000.0f, eta_k[me], eta_b[me], out137 + 22);
    const float mex = static_cast<float>(cs.px[me]), mey = static_cast<float>(cs.py[me]);
    const float mevx = static_cast<float>(cs.pvx[me]), mevy = static_cast<float>(cs.pvy[me]);
    out137[36] = detail::fast_sqrtf(mex * mex + (4000.0f - mey) * (4000.0f - mey)) * (1.0f / 12000.0f);
    out137[37] = (12000.0f - mex) * (1.0f / 12000.0f);

    // [38..91]: Other 3 players (mate, opp0, opp1) x 18 = 54 floats
    const int others[3] = {mate, opp0, opp1};
    const float tgx[3] = {12000.0f, 0.0f, 0.0f};
    for (int i = 0; i < 3; ++i) {
        const int p = others[i];
        float* dst = out137 + 38 + i * 18;
        detail::fill_player_14(cs, p, bx, by, tgx[i], eta_k[p], eta_b[p], dst);
        dst[14] = (static_cast<float>(cs.px[p]) - mex) * (1.0f / 12000.0f);
        dst[15] = (static_cast<float>(cs.py[p]) - mey) * (1.0f / 8000.0f);
        dst[16] = (static_cast<float>(cs.pvx[p]) - mevx) * (1.0f / 400.0f);
        dst[17] = (static_cast<float>(cs.pvy[p]) - mevy) * (1.0f / 400.0f);
    }

    // [92..107]: Goal-mouth angular occlusion (16 floats)
    detail::fill_occlusion_16(cs, me, mate, opp0, opp1, bx, by, out137 + 92);

    // [108..127]: Team race, clash & pass-lane summary (20 floats)
    auto can_kick_i = [&](int p) -> bool {
        const i64 dx = cs.bx - cs.px[p], dy = cs.by - cs.py[p];
        return (cs.cd[p] == 0) && (dx * dx + dy * dy <= KICK_REACH2);
    };
    const bool cks0 = can_kick_i(me), cks1 = can_kick_i(mate);
    const bool cko0 = can_kick_i(opp0), cko1 = can_kick_i(opp1);

    const float min_sk = std::min(eta_k[me], eta_k[mate]), max_sk = std::max(eta_k[me], eta_k[mate]);
    const float min_ok = std::min(eta_k[opp0], eta_k[opp1]), max_ok = std::max(eta_k[opp0], eta_k[opp1]);
    const float min_sb = std::min(eta_b[me], eta_b[mate]);
    const float min_ob = std::min(eta_b[opp0], eta_b[opp1]);

    auto dist_f = [](float x0, float y0, float x1, float y1) -> float {
        return detail::fast_sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
    };
    const float mtx = static_cast<float>(cs.px[mate]), mty = static_cast<float>(cs.py[mate]);
    const float o0x = static_cast<float>(cs.px[opp0]), o0y = static_cast<float>(cs.py[opp0]);
    const float o1x = static_cast<float>(cs.px[opp1]), o1y = static_cast<float>(cs.py[opp1]);

    out137[108] = detail::clampf(min_sk * 0.04f, 0.0f, 1.2f);
    out137[109] = detail::clampf(max_sk * 0.04f, 0.0f, 1.2f);
    out137[110] = detail::clampf(min_ok * 0.04f, 0.0f, 1.2f);
    out137[111] = detail::clampf(max_ok * 0.04f, 0.0f, 1.2f);
    out137[112] = detail::clampf((min_ok - min_sk) * 0.1f, -1.0f, 1.0f);
    out137[113] = detail::clampf((min_ob - min_sb) * 0.1f, -1.0f, 1.0f);
    out137[114] = (cks0 && cks1) ? 1.0f : 0.0f;
    out137[115] = (cko0 || cko1) ? 1.0f : 0.0f;
    out137[116] = (cko0 && cko1) ? 1.0f : 0.0f;
    out137[117] = cko0 ? 1.0f : 0.0f;
    out137[118] = cko1 ? 1.0f : 0.0f;
    out137[119] = dist_f(mex, mey, mtx, mty) * (1.0f / 12000.0f);
    out137[120] = dist_f(o0x, o0y, o1x, o1y) * (1.0f / 12000.0f);
    out137[121] = std::min(dist_f(mex, mey, 0.0f, 4000.0f), dist_f(mtx, mty, 0.0f, 4000.0f)) * (1.0f / 12000.0f);
    out137[122] = std::min(dist_f(o0x, o0y, 12000.0f, 4000.0f), dist_f(o1x, o1y, 12000.0f, 4000.0f)) * (1.0f / 12000.0f);
    out137[123] = static_cast<float>((cs.px[me] <= cs.bx ? 1 : 0) + (cs.px[mate] <= cs.bx ? 1 : 0)) * 0.5f;
    out137[124] = static_cast<float>((cs.px[opp0] >= cs.bx ? 1 : 0) + (cs.px[opp1] >= cs.bx ? 1 : 0)) * 0.5f;
    out137[125] = detail::segment_clearance(bx, by, mtx, mty, o0x, o0y);
    out137[126] = detail::segment_clearance(bx, by, mtx, mty, o1x, o1y);
    out137[127] = (cs.px[mate] > cs.bx) ? 1.0f : 0.0f;

    // [128..136]: ctx9
    for (int i = 0; i < 9; ++i) out137[128 + i] = ctx9[i];
}

// ============================================================================
// 7. Extractor 3B: extract_kick_cand_58 (56 cand + 2 WindowSolver+ = 58)
// ============================================================================
inline void extract_kick_cand_58(const FastState& state, int kicker_seat,
                                 i64 kx_in, i64 ky_in,
                                 float win_width, float cross_ticks,
                                 float out58[58]) {
    const detail::CanonCoords cs = detail::make_canon(state);
    i64 kx = kx_in;
    i64 ky = cs.flipped ? -ky_in : ky_in;

    const bool is_nokick = (kx == 0 && ky == 0);
    if (!is_nokick) clamp_len_fast(kx, ky, KICK_MAX);

    const int me = kicker_seat & 1;
    const int mate = 1 - me;
    int opp0, opp1;
    detail::sort_pair_ball(cs, 2, 3, opp0, opp1);

    const float bx = static_cast<float>(cs.bx);
    const float by = static_cast<float>(cs.by);
    const float bvx = static_cast<float>(cs.bvx);
    const float bvy = static_cast<float>(cs.bvy);
    const float bspd = detail::fast_sqrtf(bvx * bvx + bvy * bvy);

    const float kxf = static_cast<float>(kx);
    const float kyf = static_cast<float>(ky);
    const float kmag = detail::fast_sqrtf(kxf * kxf + kyf * kyf);

    const float v0x = is_nokick ? bvx : kxf;
    const float v0y = is_nokick ? bvy : kyf;
    const float v0 = detail::fast_sqrtf(v0x * v0x + v0y * v0y);
    const float v0_safe = std::max(v0, 1.0f);

    const float gx_dx = 12000.0f - bx;
    const float gx_dy = 4000.0f - by;
    const float d_opp_g = std::max(detail::fast_sqrtf(gx_dx * gx_dx + gx_dy * gx_dy), 1.0f);

    // Block 1: Kick vector & properties [0..9]
    out58[0] = kxf / 800.0f;
    out58[1] = kyf / 800.0f;
    out58[2] = kmag / 800.0f;
    out58[3] = is_nokick ? 1.0f : 0.0f;
    out58[4] = v0x / 800.0f;
    out58[5] = v0y / 800.0f;
    out58[6] = v0 / 800.0f;
    out58[7] = (v0x * gx_dx + v0y * gx_dy) / (v0_safe * d_opp_g);
    out58[8] = (v0x * gx_dy - v0y * gx_dx) / (v0_safe * d_opp_g);
    out58[9] = (v0x * bvx + v0y * bvy) / (v0_safe * std::max(bspd, 1.0f));

    // Block 2: Closed-form flight & goal/wall crossing [10..23]
    float opp_valid = 0.0f, opp_yerr = 1.5f, opp_margin = -1.0f, opp_bank = 0.0f, t_opp = 35.0f;
    if (v0x > 10.0f) {
        const float req = (12000.0f - bx) / v0x;
        if (req >= 0.0f && req < 32.0f) {
            t_opp = detail::fast_t_from_req(req);
            const float y_raw = by + v0y * req;
            const float y_c = detail::reflect_y_once(y_raw);
            opp_valid = detail::clampf(1.0f - t_opp * (1.0f / 35.0f), 0.0f, 1.0f);
            opp_yerr = detail::clampf((y_c - 4000.0f) * (1.0f / 2000.0f), -1.5f, 1.5f);
            opp_margin = detail::clampf((1000.0f - std::fabs(y_c - 4000.0f)) * (1.0f / 1000.0f), -1.0f, 1.0f);
            const float y_clamped = detail::clampf(y_raw, 150.0f, 7850.0f);
            opp_bank = detail::clampf(std::fabs(y_raw - y_clamped) * (1.0f / 500.0f), 0.0f, 1.0f);
        }
    }
    float own_margin = -1.0f, t_own = 35.0f;
    if (v0x < -10.0f) {
        const float req = bx / (-v0x);
        if (req >= 0.0f && req < 32.0f) {
            t_own = detail::fast_t_from_req(req);
            const float y_c = detail::reflect_y_once(by + v0y * req);
            own_margin = detail::clampf((1000.0f - std::fabs(y_c - 4000.0f)) * (1.0f / 1000.0f), -1.0f, 1.0f);
        }
    }

    const float bx3  = detail::clampf(bx + B_DRIFT_F[3]  * v0x, 150.0f, 11850.0f);
    const float by3  = detail::reflect_y_once(by + B_DRIFT_F[3]  * v0y);
    const float bx5  = detail::clampf(bx + B_DRIFT_F[5]  * v0x, 150.0f, 11850.0f);
    const float by5  = detail::reflect_y_once(by + B_DRIFT_F[5]  * v0y);
    const float bx7  = detail::clampf(bx + B_DRIFT_F[7]  * v0x, 150.0f, 11850.0f);
    const float by7  = detail::reflect_y_once(by + B_DRIFT_F[7]  * v0y);
    const float bx12 = detail::clampf(bx + B_DRIFT_F[12] * v0x, 150.0f, 11850.0f);
    const float by12 = detail::reflect_y_once(by + B_DRIFT_F[12] * v0y);

    // Closed-form approximate time to hit any straight boundary wall
    float t_wall = 20.0f;
    if (v0x > 10.0f)       t_wall = std::min(t_wall, (11850.0f - bx) / v0x);
    else if (v0x < -10.0f) t_wall = std::min(t_wall, (bx - 150.0f) / (-v0x));
    if (v0y > 10.0f)       t_wall = std::min(t_wall, (7850.0f - by) / v0y);
    else if (v0y < -10.0f) t_wall = std::min(t_wall, (by - 150.0f) / (-v0y));
    t_wall = std::max(t_wall, 0.0f);

    out58[10] = opp_valid;
    out58[11] = opp_yerr;
    out58[12] = opp_margin;
    out58[13] = opp_bank;
    out58[14] = detail::clampf(t_opp / 35.0f, 0.0f, 1.0f);
    out58[15] = own_margin;
    out58[16] = detail::clampf(t_own / 35.0f, 0.0f, 1.0f);
    out58[17] = (bx3  - 6000.0f) / 6000.0f;
    out58[18] = (by3  - 4000.0f) / 4000.0f;
    out58[19] = (bx7  - 6000.0f) / 6000.0f;
    out58[20] = (by7  - 4000.0f) / 4000.0f;
    out58[21] = (bx12 - 6000.0f) / 6000.0f;
    out58[22] = (by12 - 4000.0f) / 4000.0f;
    out58[23] = detail::clampf(1.0f - t_wall / 12.0f, 0.0f, 1.0f);

    // Block 3: Per-player interception & ray-clearance (me, mate, opp0, opp1) [24..47]
    const int order[4] = {me, mate, opp0, opp1};
    float min_m[4];
    const float v0_sq = std::max(v0x * v0x + v0y * v0y, 1.0f);
    for (int i = 0; i < 4; ++i) {
        const int p = order[i];
        const float px = static_cast<float>(cs.px[p]);
        const float py = static_cast<float>(cs.py[p]);
        const float pvx = static_cast<float>(cs.pvx[p]);
        const float pvy = static_cast<float>(cs.pvy[p]);

        auto dist_t = [&](int t_idx, float bxt, float byt) -> float {
            const float dx = bxt - (px + G_DRIFT_F[t_idx] * pvx);
            const float dy = byt - (py + G_DRIFT_F[t_idx] * pvy);
            return detail::fast_sqrtf(dx * dx + dy * dy);
        };
        const float m3  = detail::clampf((dist_t(3,  bx3,  by3)  - R_BODY_REACH_F[3])  * (1.0f / 2000.0f), -1.0f, 1.0f);
        const float m7  = detail::clampf((dist_t(7,  bx7,  by7)  - R_BODY_REACH_F[7])  * (1.0f / 3000.0f), -1.0f, 1.0f);
        const float m12 = detail::clampf((dist_t(12, bx12, by12) - R_BODY_REACH_F[12]) * (1.0f / 4000.0f), -1.0f, 1.0f);

        // Ray projection using 2-tick shifted player position
        const float p2x = px + G_DRIFT_F[2] * pvx;
        const float p2y = py + G_DRIFT_F[2] * pvy;
        const float rx = p2x - bx;
        const float ry = p2y - by;
        const float proj_s = (rx * v0x + ry * v0y) / v0_sq;
        const float s_pos = detail::clampf(proj_s, 0.0f, 15.0f);
        const float clx = bx + s_pos * v0x;
        const float cly = by + s_pos * v0y;
        const float perp = detail::fast_sqrtf((p2x - clx) * (p2x - clx) + (p2y - cly) * (p2y - cly));

        const float mm = std::min(m3, std::min(m7, m12));
        min_m[i] = mm;

        float* dst = out58 + 24 + i * 6;
        dst[0] = m3;
        dst[1] = m7;
        dst[2] = m12;
        dst[3] = detail::clampf(perp * (1.0f / 2000.0f), 0.0f, 1.0f);
        dst[4] = detail::clampf(proj_s * (1.0f / 15.0f), -0.2f, 1.5f);
        dst[5] = mm;
    }

    // Block 4: Receiver, self-dribble & clash summary [48..55]
    const float best_opp = std::min(min_m[2], min_m[3]);
    const float best_s   = std::min(min_m[0], min_m[1]);
    const float mtx = static_cast<float>(cs.px[mate]), mty = static_cast<float>(cs.py[mate]);
    const float d_mt = std::max(cs.db[mate], 1.0f);

    const float mex = static_cast<float>(cs.px[me]), mey = static_cast<float>(cs.py[me]);
    const float mevx = static_cast<float>(cs.pvx[me]), mevy = static_cast<float>(cs.pvy[me]);
    const float d_me5 = detail::fast_sqrtf((bx5 - (mex + G_DRIFT_F[5] * mevx)) * (bx5 - (mex + G_DRIFT_F[5] * mevx)) +
                                           (by5 - (mey + G_DRIFT_F[5] * mevy)) * (by5 - (mey + G_DRIFT_F[5] * mevy)));
    const float d_me1 = detail::fast_sqrtf((bx + v0x - (mex + mevx)) * (bx + v0x - (mex + mevx)) +
                                           (by + v0y - (mey + mevy)) * (by + v0y - (mey + mevy)));

    const bool opp_ck = cs.ck[opp0] || cs.ck[opp1];
    const float d_own_g = std::max(detail::fast_sqrtf(bx * bx + (4000.0f - by) * (4000.0f - by)), 1.0f);
    const float k_opp_x = -800.0f * (bx / d_own_g);

    out58[48] = best_opp;
    out58[49] = best_s;
    out58[50] = detail::clampf(best_opp - best_s, -1.0f, 1.0f);
    out58[51] = (v0x * (mtx - bx) + v0y * (mty - by)) / (v0_safe * d_mt);
    out58[52] = detail::clampf((d_me5 - R_KICK_REACH_F[5]) / 2000.0f, -1.0f, 1.0f);
    out58[53] = detail::clampf((d_me1 - 450.0f) / 1000.0f, -1.0f, 1.0f);
    out58[54] = opp_ck ? 1.0f : 0.0f;
    out58[55] = opp_ck ? detail::clampf((kxf + k_opp_x) / 800.0f, -1.0f, 1.0f) : 0.0f;

    // Block 5: WindowSolver+ dynamic candidate features [56..57]
    out58[56] = detail::clampf(win_width / 2000.0f, 0.0f, 1.0f);
    out58[57] = (cross_ticks > 0.0f) ? detail::clampf(1.0f - cross_ticks / 25.0f, 0.0f, 1.0f) : 0.0f;
}

}  // namespace fastsoccer
