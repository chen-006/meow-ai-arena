// internal_styles.hpp -- 7-Archetype Parameterized Internal C++ Style League (Zero-Leakage).
//
// Original, zero-allocation, deterministic tactical heuristic bots built purely on FastState
// public fields + KinematicsTables + features.hpp helpers. Used for:
//   - S2 IPPO diverse opponent mix (20% C++ 7-style archetypes)
//   - S3 CEM "Hall of Shame" style evolution & Exploiter baselines
//   - Internal strength ladders (strictly zero leakage from arena/eval_roster/)
//
// 7 Tactical Archetypes (all unified under StyleParams + StyleBot):
//   A (STYLE_SNIPER)                 : Direct + 1-bounce bank Window Sniper
//   B (STYLE_KEEPAWAY)               : Lead Keep-Away (triggers at d >= d_trig, left <= T_trig)
//   C (STYLE_KEEPER_SWEEPER)         : Configurable Keeper Depth (400..3700) + Press Sweeper
//   D (STYLE_PREDICTIVE_INTERCEPTOR) : Simulates attacker's greedy best shot & pre-moves to cut it
//   E (STYLE_CLASH_COMPENSATOR)      : Exact circle-ray counter-kick + 2v1 double-kick coordinator
//   F (STYLE_MIXED_SWITCHER)         : Deterministic stochastic noise + mid-game style switcher
//   G (STYLE_LAST_TICK_BLOCKER)      : 48-dir emergency accel search on FastState against 1-tick goals
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "fast_game.hpp"
#include "features.hpp"

namespace fastsoccer {

enum StyleArchetype : int {
    STYLE_SNIPER                 = 0,  // A: Window Sniper
    STYLE_KEEPAWAY               = 1,  // B: Lead Keep-Away
    STYLE_KEEPER_SWEEPER         = 2,  // C: Keeper Depth / Press Sweeper
    STYLE_PREDICTIVE_INTERCEPTOR = 3,  // D: Predictive Interceptor
    STYLE_CLASH_COMPENSATOR      = 4,  // E: Clash Compensator & Double-Kick
    STYLE_MIXED_SWITCHER         = 5,  // F: Mixed / Noisy / Mid-Game Switcher
    STYLE_LAST_TICK_BLOCKER      = 6,  // G: Last-Tick Body Blocker
    STYLE_COUNT                  = 7
};

inline const char* style_name(StyleArchetype a) {
    switch (a) {
        case STYLE_SNIPER:                 return "A_WindowSniper";
        case STYLE_KEEPAWAY:               return "B_LeadKeepAway";
        case STYLE_KEEPER_SWEEPER:         return "C_KeeperSweeper";
        case STYLE_PREDICTIVE_INTERCEPTOR: return "D_PredInterceptor";
        case STYLE_CLASH_COMPENSATOR:      return "E_ClashCompensator";
        case STYLE_MIXED_SWITCHER:         return "F_MixedSwitcher";
        case STYLE_LAST_TICK_BLOCKER:      return "G_LastTickBlocker";
        default:                           return "Unknown";
    }
}

struct StyleParams {
    StyleArchetype archetype = STYLE_SNIPER;

    // A: Window Sniper knobs
    float min_win_width   = 260.0f;   // minimum unblocked goal-mouth window width to shoot
    float max_shot_range  = 9200.0f;  // max distance from opponent goal to fire
    i64   shot_power      = 800;      // [550..800]
    float bank_bonus      = 0.0f;     // bonus score for 1-bounce bank shots

    // B: Lead Keep-Away knobs
    int   keepaway_d_trig = 1;        // min score lead to trigger keep-away (0 = never if high)
    int   keepaway_t_trig = 0;        // trigger when remaining ticks <= keepaway_t_trig (0 = disabled)
    float keepaway_hold_r = 1250.0f;  // min opp dist to brake-hold ball without kicking

    // C: Keeper Depth / Press Sweeper knobs
    float keeper_depth    = 1400.0f;  // [400..3700] x-depth of back defender / keeper
    float keeper_slope    = 0.55f;    // how aggressively keeper tracks ball y toward [3150, 4850]
    int   press_mode      = 1;        // 0=goal-side shadow, 1=full ball press, 2=high sweeper
    float keeper_rush_x   = 2900.0f;  // keeper only rushes ball if bx < keeper_rush_x & winning race

    // D: Predictive Interceptor knobs
    bool  enable_pred_intercept = false;
    float pred_cut_aggr   = 0.65f;    // [0..1] blend toward earliest cut point vs goal-side block

    // E: Clash Compensator & Double-Kick knobs
    bool  enable_clash_comp   = false;
    bool  enable_double_kick  = false;
    float clash_cancel_thresh = 0.35f; // prefer exact -k_opp cancel when mate is close

    // F: Mixed / Noisy / Mid-Game Switcher knobs
    float move_noise_rad  = 0.0f;     // angular perturbation on accel (radians)
    float kick_noise_rad  = 0.0f;     // angular perturbation on kick (radians)
    int   switch_tick     = 0;        // >0: switch to secondary archetype at t >= switch_tick
    StyleArchetype switch_to = STYLE_KEEPAWAY;

    // G: Last-Tick Body Blocker knobs
    bool  enable_last_tick_block = false;
    int   block_sim_horizon      = 3; // 1..4 ticks simulated on FastState for 48-dir emergency search

    // General offense/passing knobs
    float pass_bias       = 0.35f;    // willingness to pass to open forward teammate
    float dribble_power   = 320.0f;   // soft carry speed when no clear shot/pass

    static StyleParams make_preset(StyleArchetype a) {
        StyleParams p;
        p.archetype = a;
        switch (a) {
            case STYLE_SNIPER:
                p.min_win_width   = 210.0f;
                p.max_shot_range  = 10500.0f;
                p.shot_power      = 800;
                p.bank_bonus      = 90.0f;
                p.keeper_depth    = 1900.0f;
                p.keeper_slope    = 0.50f;
                p.press_mode      = 1;
                p.pass_bias       = 0.30f;
                break;

            case STYLE_KEEPAWAY:
                p.min_win_width   = 280.0f;
                p.max_shot_range  = 9000.0f;
                p.shot_power      = 800;
                p.keepaway_d_trig = 1;
                p.keepaway_t_trig = 480;
                p.keepaway_hold_r = 1150.0f;
                p.keeper_depth    = 1600.0f;
                p.keeper_slope    = 0.60f;
                p.press_mode      = 0;
                p.pass_bias       = 0.55f;
                p.dribble_power   = 300.0f;
                break;

            case STYLE_KEEPER_SWEEPER:
                p.min_win_width   = 260.0f;
                p.max_shot_range  = 9600.0f;
                p.shot_power      = 780;
                p.keeper_depth    = 1150.0f;
                p.keeper_slope    = 0.72f;
                p.press_mode      = 2;
                p.keeper_rush_x   = 2600.0f;
                p.pass_bias       = 0.35f;
                break;

            case STYLE_PREDICTIVE_INTERCEPTOR:
                p.min_win_width   = 250.0f;
                p.max_shot_range  = 9800.0f;
                p.shot_power      = 800;
                p.keeper_depth    = 1650.0f;
                p.keeper_slope    = 0.62f;
                p.press_mode      = 1;
                p.enable_pred_intercept = true;
                p.pred_cut_aggr   = 0.72f;
                p.pass_bias       = 0.35f;
                break;

            case STYLE_CLASH_COMPENSATOR:
                p.min_win_width   = 240.0f;
                p.max_shot_range  = 9800.0f;
                p.shot_power      = 800;
                p.keeper_depth    = 1800.0f;
                p.keeper_slope    = 0.55f;
                p.press_mode      = 1;
                p.enable_clash_comp  = true;
                p.enable_double_kick = true;
                p.clash_cancel_thresh = 0.40f;
                p.pass_bias       = 0.32f;
                break;

            case STYLE_MIXED_SWITCHER:
                p.min_win_width   = 250.0f;
                p.max_shot_range  = 9500.0f;
                p.shot_power      = 790;
                p.keeper_depth    = 1750.0f;
                p.keeper_slope    = 0.58f;
                p.press_mode      = 1;
                p.move_noise_rad  = 0.14f;
                p.kick_noise_rad  = 0.08f;
                p.switch_tick     = 550;
                p.switch_to       = STYLE_KEEPAWAY;
                p.enable_clash_comp = true;
                break;

            case STYLE_LAST_TICK_BLOCKER:
                p.min_win_width   = 250.0f;
                p.max_shot_range  = 9600.0f;
                p.shot_power      = 800;
                p.keeper_depth    = 1250.0f;
                p.keeper_slope    = 0.68f;
                p.press_mode      = 1;
                p.enable_last_tick_block = true;
                p.block_sim_horizon = 3;
                p.enable_pred_intercept = true;
                p.pred_cut_aggr   = 0.55f;
                break;

            default:
                break;
        }
        return p;
    }

    // Sample a randomized parameter variant of an archetype (for S2 diversity / S3 CEM)
    static StyleParams sample_variant(StyleArchetype a, u64& rng) {
        auto next_u = [&]() -> float {
            rng += 0x9E3779B97F4A7C15ULL;
            u64 z = rng;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            z ^= (z >> 31);
            return static_cast<float>(z >> 40) * (1.0f / 16777216.0f);
        };
        auto urange = [&](float lo, float hi) -> float { return lo + (hi - lo) * next_u(); };

        StyleParams p = make_preset(a);
        p.min_win_width  = urange(140.0f, 420.0f);
        p.max_shot_range = urange(7200.0f, 11200.0f);
        p.shot_power     = static_cast<i64>(urange(660.0f, 800.0f));
        p.keeper_depth   = urange(450.0f, 3600.0f);
        p.keeper_slope   = urange(0.30f, 0.85f);
        p.press_mode     = static_cast<int>(next_u() * 3.0f) % 3;
        p.pass_bias      = urange(0.15f, 0.70f);
        p.dribble_power  = urange(220.0f, 420.0f);

        if (a == STYLE_KEEPAWAY) {
            p.keepaway_d_trig = (next_u() < 0.75f) ? 1 : 2;
            p.keepaway_t_trig = static_cast<int>(urange(240.0f, 750.0f));
            p.keepaway_hold_r = urange(900.0f, 1650.0f);
        } else if (a == STYLE_MIXED_SWITCHER) {
            p.move_noise_rad = urange(0.05f, 0.28f);
            p.kick_noise_rad = urange(0.03f, 0.16f);
            p.switch_tick    = static_cast<int>(urange(300.0f, 850.0f));
            p.switch_to      = static_cast<StyleArchetype>(static_cast<int>(next_u() * 7.0f) % 7);
        }
        return p;
    }
};

// ============================================================================
// StyleBot: Unified Fast Zero-Allocation C++ Bot for All 7 Archetypes
// ============================================================================
class StyleBot {
public:
    StyleParams base_params_;
    StyleParams switch_params_;
    u64 rng_state_ = 1ULL;
    const KinematicsTables* kin_ = nullptr;

    // 49 emergency directions (48 polar at ACC_MAX=40 + (0,0)) for Archetype G
    static constexpr int EMERG_DIRS = 49;
    i64 emerg_acc_[EMERG_DIRS][2];

    explicit StyleBot(const StyleParams& params = StyleParams::make_preset(STYLE_SNIPER),
                      u64 seed = 20261201ULL)
        : base_params_(params),
          switch_params_(StyleParams::make_preset(params.switch_to)),
          rng_state_(seed ? seed : 1ULL),
          kin_(&shared_kinematics()) {
        init_emerg_dirs();
    }

    void reset(u64 seed) {
        rng_state_ = seed ? seed : 1ULL;
    }

    void set_params(const StyleParams& params, u64 seed = 0) {
        base_params_ = params;
        switch_params_ = StyleParams::make_preset(params.switch_to);
        if (seed != 0) rng_state_ = seed;
    }

    // Compute actions for BOTH players of `team` (0 or 1).
    // Returns FastAct[2] in FastState::step() team-canonical convention (no caller mirroring needed!).
    void act_team(const FastState& s, int team, FastAct out[2]) {
        if (team == 0) {
            act_team0(s, out);
        } else {
            FastState sm = mirror_x_state(s);
            act_team0(sm, out);
        }
    }

private:
    static const KinematicsTables& shared_kinematics() {
        static const KinematicsTables tbl;
        return tbl;
    }

    void init_emerg_dirs() {
        emerg_acc_[0][0] = 0;
        emerg_acc_[0][1] = 0;
        for (int k = 0; k < 48; ++k) {
            const double ang = (2.0 * 3.14159265358979323846 * k) / 48.0;
            i64 ax = static_cast<i64>(std::llround(40.0 * std::cos(ang)));
            i64 ay = static_cast<i64>(std::llround(40.0 * std::sin(ang)));
            clamp_len_fast(ax, ay, ACC_MAX);
            emerg_acc_[1 + k][0] = ax;
            emerg_acc_[1 + k][1] = ay;
        }
    }

    inline u64 next_rng() {
        rng_state_ += 0x9E3779B97F4A7C15ULL;
        u64 z = rng_state_;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

    // Uniform in [-1, 1]
    inline float next_sym() {
        return static_cast<float>(next_rng() >> 40) * (2.0f / 16777216.0f) - 1.0f;
    }

    static inline bool can_kick_p(const FastState& s, int p) {
        const i64 dx = s.bx - s.px[p], dy = s.by - s.py[p];
        return (s.cd[p] == 0) && (dx * dx + dy * dy <= KICK_REACH2);
    }

    static inline double dist2_d(double x0, double y0, double x1, double y1) {
        return (x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0);
    }

    static inline double dist_d(double x0, double y0, double x1, double y1) {
        return std::sqrt(dist2_d(x0, y0, x1, y1));
    }

    // Zero-overshoot arrival controller using KinematicsTables::stop_v
    void move_to_point(const FastState& s, int p, double tx, double ty, bool brake_at_target,
                       i64& ax, i64& ay) const {
        tx = std::clamp(tx, static_cast<double>(RP + 20), static_cast<double>(W - RP - 20));
        ty = std::clamp(ty, static_cast<double>(RP + 20), static_cast<double>(H - RP - 20));
        const double dx = tx - static_cast<double>(s.px[p]);
        const double dy = ty - static_cast<double>(s.py[p]);
        const double d = std::sqrt(dx * dx + dy * dy);
        double des_vx = 0.0, des_vy = 0.0;
        if (d > 1.0) {
            double v_mag = 400.0;
            if (brake_at_target) {
                const int di = std::min(4000, std::max(0, static_cast<int>(d)));
                v_mag = std::min(400.0, kin_->stop_v[di]);
            }
            des_vx = (dx / d) * v_mag;
            des_vy = (dy / d) * v_mag;
        }
        const double dvx = des_vx - static_cast<double>(s.pvx[p]);
        const double dvy = des_vy - static_cast<double>(s.pvy[p]);
        ax = static_cast<i64>(std::llround(dvx));
        ay = static_cast<i64>(std::llround(dvy));
        clamp_len_fast(ax, ay, ACC_MAX);
    }

    // Intercept a moving ball trajectory predicted via predict_ball_fast (returns earliest tick)
    int intercept_ball_move(const FastState& s, int p, const BallPt* traj, int tlen,
                            double reach_pad, i64& ax, i64& ay) const {
        double best_tx = static_cast<double>(s.bx);
        double best_ty = static_cast<double>(s.by);
        int best_k = tlen;
        const double px = static_cast<double>(s.px[p]);
        const double py = static_cast<double>(s.py[p]);
        const double pvx = static_cast<double>(s.pvx[p]);
        const double pvy = static_cast<double>(s.pvy[p]);

        for (int k = 1; k <= tlen && k <= 28; ++k) {
            const BallPt& bp = traj[k - 1];
            const double gx = px + kin_->g_drift[k] * pvx;
            const double gy = py + kin_->g_drift[k] * pvy;
            const double d = dist_d(gx, gy, static_cast<double>(bp.x), static_cast<double>(bp.y));
            const double reach = kin_->r_exact[k] + reach_pad;
            if (d <= reach && k >= s.cd[p]) {
                best_tx = static_cast<double>(bp.x);
                best_ty = static_cast<double>(bp.y);
                best_k = k;
                // Compute direct acceleration vector to cancel drift error over k steps
                const double ex = best_tx - gx;
                const double ey = best_ty - gy;
                if (ex * ex + ey * ey > 1.0) {
                    const double scale = 400.0 / std::sqrt(ex * ex + ey * ey);
                    ax = static_cast<i64>(std::llround(ex * scale));
                    ay = static_cast<i64>(std::llround(ey * scale));
                    clamp_len_fast(ax, ay, ACC_MAX);
                    return best_k;
                }
                break;
            }
        }
        // Fallback: chase ball at tick min(tlen, 8)
        if (tlen > 0) {
            const int idx = std::min(tlen - 1, 7);
            best_tx = static_cast<double>(traj[idx].x);
            best_ty = static_cast<double>(traj[idx].y);
        }
        move_to_point(s, p, best_tx, best_ty, false, ax, ay);
        return best_k;
    }

    // Earliest tick player `p` can reach ball trajectory (body or kick)
    int estimate_eta(const FastState& s, int p, const BallPt* traj, int tlen, double pad) const {
        const double px = static_cast<double>(s.px[p]);
        const double py = static_cast<double>(s.py[p]);
        const double pvx = static_cast<double>(s.pvx[p]);
        const double pvy = static_cast<double>(s.pvy[p]);
        if (dist2_d(px, py, static_cast<double>(s.bx), static_cast<double>(s.by)) <= pad * pad && s.cd[p] == 0) {
            return 0;
        }
        for (int k = 1; k <= tlen && k <= 28; ++k) {
            const BallPt& bp = traj[k - 1];
            const double gx = px + kin_->g_drift[k] * pvx;
            const double gy = py + kin_->g_drift[k] * pvy;
            const double r = kin_->r_exact[k] + pad;
            if (dist2_d(gx, gy, static_cast<double>(bp.x), static_cast<double>(bp.y)) <= r * r && k >= s.cd[p]) {
                return k;
            }
        }
        return 30;
    }

    // Evaluate a candidate kick (kx, ky) for scoring against opponents (2, 3).
    // Returns minimum opponent clearance margin along the flight (> 0 means unblocked!),
    // sets `scores_goal` and `cross_ticks`.
    double eval_shot_margin(const FastState& s, int kicker, i64 kx, i64 ky,
                            bool& scores_goal, int& cross_ticks, bool& is_bank) const {
        BallPt traj[30];
        int len = 0;
        const int g = predict_ball_fast(s.bx, s.by, kx, ky, 28, traj, len);
        scores_goal = (g == 1);
        cross_ticks = len;
        is_bank = false;
        if (!scores_goal || len <= 0) return -9999.0;

        double min_margin = 9999.0;
        const int mate = 1 - kicker;
        for (int k = 1; k <= len; ++k) {
            const BallPt& bp = traj[k - 1];
            if (bp.wall_hit & (4u | 8u)) is_bank = true;
            const double bpx = static_cast<double>(bp.x);
            const double bpy = static_cast<double>(bp.y);
            // Check opponents (2, 3) interception reach
            for (int o = 2; o <= 3; ++o) {
                const double ox = static_cast<double>(s.px[o]) + kin_->g_drift[k] * static_cast<double>(s.pvx[o]);
                const double oy = static_cast<double>(s.py[o]) + kin_->g_drift[k] * static_cast<double>(s.pvy[o]);
                const double d = dist_d(ox, oy, bpx, bpy);
                const double reach = kin_->r_exact[k] + (k >= s.cd[o] ? 490.0 : 450.0);
                const double m = d - reach;
                if (m < min_margin) min_margin = m;
            }
            // Check teammate doesn't accidentally block the ball on early ticks
            if (k <= 4) {
                const double mx = static_cast<double>(s.px[mate]) + kin_->g_drift[k] * static_cast<double>(s.pvx[mate]);
                const double my = static_cast<double>(s.py[mate]) + kin_->g_drift[k] * static_cast<double>(s.pvy[mate]);
                const double dm = dist_d(mx, my, bpx, bpy) - 460.0;
                if (dm < min_margin) min_margin = dm;
            }
            if (min_margin < -600.0) break;
        }
        return min_margin;
    }

    // Archetype A: Direct + 1-bounce bank Window Sniper shot finder
    struct ShotResult {
        bool found = false;
        i64 kx = 0, ky = 0;
        double score = -1e9;
        double margin = -1e9;
        double win_width = 0.0;
        int ticks = 30;
        bool is_bank = false;
    };

    ShotResult find_best_sniper_shot(const FastState& s, int kicker, const StyleParams& P) const {
        ShotResult best;
        const double d_goal = dist_d(static_cast<double>(s.bx), static_cast<double>(s.by), 12000.0, 4000.0);
        if (d_goal > static_cast<double>(P.max_shot_range)) return best;

        // 1. Direct scan: 17 aim points across y = 3080..4920 (step = 115)
        constexpr int ND = 17;
        double d_margins[ND];
        i64 d_k[ND][2];
        int d_t[ND];
        bool d_ok[ND];

        for (int i = 0; i < ND; ++i) {
            const i64 gy = 3080 + i * 115;
            scale_vec_exact(W - s.bx, gy - s.by, P.shot_power, d_k[i][0], d_k[i][1]);
            bool sc = false, bk = false;
            d_margins[i] = eval_shot_margin(s, kicker, d_k[i][0], d_k[i][1], sc, d_t[i], bk);
            d_ok[i] = sc && (d_margins[i] > -40.0);
        }

        // Measure contiguous open window width around each scoring ray
        for (int i = 0; i < ND; ++i) {
            if (!d_ok[i]) continue;
            int lo = i, hi = i;
            while (lo > 0 && d_ok[lo - 1]) --lo;
            while (hi + 1 < ND && d_ok[hi + 1]) ++hi;
            const double ww = static_cast<double>(hi - lo + 1) * 115.0;
            // Prefer center of widest open window with highest margin and fast arrival
            const double center_pen = std::fabs(static_cast<double>(i) - 0.5 * (lo + hi)) * 22.0;
            const double val = d_margins[i] + 0.35 * ww - 18.0 * d_t[i] - center_pen;
            if (ww >= static_cast<double>(P.min_win_width) && val > best.score) {
                best.found = true;
                best.kx = d_k[i][0];
                best.ky = d_k[i][1];
                best.score = val;
                best.margin = d_margins[i];
                best.win_width = ww;
                best.ticks = d_t[i];
                best.is_bank = false;
            }
        }

        // 2. 1-bounce analytic bank scan: 5 top wall + 5 bottom wall
        constexpr i64 BANK_Y[5] = {3350, 3675, 4000, 4325, 4650};
        for (int side = 0; side < 2; ++side) {
            const bool top = (side == 0);
            for (int i = 0; i < 5; ++i) {
                i64 kx, ky;
                analytic_bank_kick(s.bx, s.by, BANK_Y[i], top, P.shot_power, kx, ky);
                bool sc = false, bk = false;
                int tk = 30;
                const double m = eval_shot_margin(s, kicker, kx, ky, sc, tk, bk);
                if (sc && m > 35.0) {
                    const double val = m + static_cast<double>(P.bank_bonus) - 20.0 * tk;
                    if (val > best.score) {
                        best.found = true;
                        best.kx = kx;
                        best.ky = ky;
                        best.score = val;
                        best.margin = m;
                        best.win_width = 325.0;
                        best.ticks = tk;
                        best.is_bank = true;
                    }
                }
            }
        }
        return best;
    }

    // Archetype B: Lead Keep-Away kick chooser (brake-hold / self-carry / safe-pass)
    void choose_keepaway_kick(const FastState& s, int kicker, const StyleParams& P,
                              i64& out_kx, i64& out_ky) const {
        const int mate = 1 - kicker;
        const double d_o2 = dist_d(static_cast<double>(s.bx), static_cast<double>(s.by),
                                   static_cast<double>(s.px[2]), static_cast<double>(s.py[2]));
        const double d_o3 = dist_d(static_cast<double>(s.bx), static_cast<double>(s.by),
                                   static_cast<double>(s.px[3]), static_cast<double>(s.py[3]));
        const double min_opp_d = std::min(d_o2, d_o3);
        const double bspd = std::sqrt(static_cast<double>(s.bvx * s.bvx + s.bvy * s.bvy));

        // 1. Brake-hold (k=0) if opponents are far, ball is slow, and not near stall timeout
        const i64 stall_rem = STALL - (s.t - s.last_kick_t);
        if (min_opp_d > static_cast<double>(P.keepaway_hold_r) && bspd < 180.0 &&
            s.bx > 1800 && stall_rem > 35) {
            out_kx = 0;
            out_ky = 0;
            return;
        }

        // 2. Score candidate safe passes & self-carries away from opponents
        double best_val = -1e9;
        out_kx = 0;
        out_ky = 0;

        auto eval_keep_cand = [&](i64 kx, i64 ky, double bonus) {
            BallPt traj[14];
            int len = 0;
            const int g = predict_ball_fast(s.bx, s.by, kx, ky, 12, traj, len);
            if (g == -1) return; // NEVER own-goal!
            if (g == 1) {
                // Scoring while leading is still awesome!
                const double val = 4500.0;
                if (val > best_val) { best_val = val; out_kx = kx; out_ky = ky; }
                return;
            }
            if (len <= 0) return;
            // Check 6-tick & final landing safety
            const int idx = std::min(len - 1, 6);
            const double lx = static_cast<double>(traj[idx].x);
            const double ly = static_cast<double>(traj[idx].y);
            // Opponent minimum distance to ball over ticks 1..idx+1
            double min_o_margin = 9999.0;
            for (int k = 1; k <= idx + 1; ++k) {
                const double bxk = static_cast<double>(traj[k - 1].x);
                const double byk = static_cast<double>(traj[k - 1].y);
                for (int o = 2; o <= 3; ++o) {
                    const double ox = static_cast<double>(s.px[o]) + kin_->g_drift[k] * static_cast<double>(s.pvx[o]);
                    const double oy = static_cast<double>(s.py[o]) + kin_->g_drift[k] * static_cast<double>(s.pvy[o]);
                    const double m = dist_d(ox, oy, bxk, byk) - (kin_->r_exact[k] + 500.0);
                    if (m < min_o_margin) min_o_margin = m;
                }
            }
            // Our team recovery distance at tick idx+1
            const int tk = idx + 1;
            const double d_me = dist_d(static_cast<double>(s.px[kicker]) + kin_->g_drift[tk] * static_cast<double>(s.pvx[kicker]),
                                       static_cast<double>(s.py[kicker]) + kin_->g_drift[tk] * static_cast<double>(s.pvy[kicker]),
                                       lx, ly) - kin_->r_exact[tk];
            const double d_mt = dist_d(static_cast<double>(s.px[mate]) + kin_->g_drift[tk] * static_cast<double>(s.pvx[mate]),
                                       static_cast<double>(s.py[mate]) + kin_->g_drift[tk] * static_cast<double>(s.pvy[mate]),
                                       lx, ly) - kin_->r_exact[tk];
            const double our_rec = std::min(d_me, d_mt);
            // Avoid our own penalty box (x < 2200)
            const double own_box_pen = (lx < 2400.0) ? (2400.0 - lx) * 0.9 : 0.0;
            // Reward safe space away from opponents + easy recovery by us
            const double val = 1.4 * min_o_margin - 0.8 * std::max(our_rec, 0.0) - own_box_pen + bonus;
            if (val > best_val) {
                best_val = val;
                out_kx = kx;
                out_ky = ky;
            }
        };

        // Candidate A: Safe lead passes to teammate
        for (int h = 0; h < 3; ++h) {
            constexpr i64 PG[3] = {3439, 5217, 6513};
            constexpr i64 PB[3] = {3824, 6401, 8753};
            i64 pkx, pky;
            lead_pass_kick(s.bx, s.by, s.px[mate], s.py[mate], s.pvx[mate], s.pvy[mate],
                           PG[h], PB[h], 0, 0, pkx, pky);
            eval_keep_cand(pkx, pky, 260.0);
        }
        // Candidate B: 8 soft self-carry directions (280 & 440)
        for (int i = 0; i < 8; ++i) {
            eval_keep_cand(RAY_8_280[i][0], RAY_8_280[i][1], 120.0);
            eval_keep_cand((RAY_8_380[i][0] * 115) / 100, (RAY_8_380[i][1] * 115) / 100, 60.0);
        }
        // Candidate C: Emergency high-power clearance toward wide opponent corners if pressed hard
        if (min_opp_d < 950.0) {
            i64 cx0, cy0, cx1, cy1;
            scale_vec_exact(W - 800 - s.bx, 900 - s.by, 800, cx0, cy0);
            scale_vec_exact(W - 800 - s.bx, H - 900 - s.by, 800, cx1, cy1);
            eval_keep_cand(cx0, cy0, 40.0);
            eval_keep_cand(cx1, cy1, 40.0);
        }
    }

    // Estimate opponent's greedy best kick vector (returned in TEAM-0 world coordinates!)
    // Uses X-mirrored sniper search so it is 100% consistent with opponent attack geometry.
    void predict_opponent_best_kick(const FastState& s, int opp_seat, i64& out_kx, i64& out_ky,
                                    bool& opp_has_shot) const {
        FastState sm = mirror_x_state(s);
        StyleParams opp_sp = StyleParams::make_preset(STYLE_SNIPER);
        opp_sp.min_win_width = 115.0f;
        opp_sp.max_shot_range = 11500.0f;
        const int mir_seat = opp_seat - 2; // 2->0, 3->1
        ShotResult sr = find_best_sniper_shot(sm, mir_seat, opp_sp);
        if (sr.found) {
            // Convert back from X-mirrored coords to team-0 world coords: kx -> -kx, ky unchanged
            out_kx = -sr.kx;
            out_ky = sr.ky;
            opp_has_shot = true;
        } else {
            // Default: opponent fires straight toward our goal center (0, 4000)
            scale_vec_exact(-s.bx, 4000 - s.by, KICK_MAX, out_kx, out_ky);
            opp_has_shot = false;
        }
    }

    // Archetype E: Exact circle-ray intersection counter-kick against simultaneous opponent clash.
    // Solves |k_me| = R=800 such that (k_me + k_opp) aligns with unit target direction (ux, uy).
    static void solve_clash_compensate(i64 k_opp_x, i64 k_opp_y, double ux, double uy,
                                       i64& out_kx, i64& out_ky) {
        const double ox = static_cast<double>(k_opp_x);
        const double oy = static_cast<double>(k_opp_y);
        const double R = 800.0;
        const double b = ux * ox + uy * oy;
        const double o2 = ox * ox + oy * oy;
        const double disc = R * R - o2 + b * b;
        if (disc > 1.0) {
            const double s = b + std::sqrt(disc);
            if (s > 80.0) {
                out_kx = static_cast<i64>(std::llround(s * ux - ox));
                out_ky = static_cast<i64>(std::llround(s * uy - oy));
                clamp_len_fast(out_kx, out_ky, KICK_MAX);
                return;
            }
        }
        // Fallback: fire straight in desired direction
        out_kx = static_cast<i64>(std::llround(R * ux));
        out_ky = static_cast<i64>(std::llround(R * uy));
        clamp_len_fast(out_kx, out_ky, KICK_MAX);
    }

    // Archetype G: 49-direction (48 polar + 0) emergency body-block search on FastState!
    // Simulates `horizon` ticks to find an acceleration for `blocker` that prevents a conceded goal
    // without causing an own-goal deflection.
    bool search_last_tick_block(const FastState& s, int blocker, int mate,
                                i64 opp_kx, i64 opp_ky, int opp_kicker, int horizon,
                                i64& best_ax, i64& best_ay) const {
        bool found_save = false;
        double best_score = -1e9;
        best_ax = 0;
        best_ay = 0;

        const int sim_h = std::clamp(horizon, 1, 4);
        for (int d = 0; d < EMERG_DIRS; ++d) {
            FastState st = s;
            bool conceded = false;
            bool deflected_safe = false;
            for (int step = 0; step < sim_h; ++step) {
                FastAct acts[4];
                acts[blocker].ax = emerg_acc_[d][0];
                acts[blocker].ay = emerg_acc_[d][1];
                // Keep mate coasting slightly toward goal
                acts[mate].ax = -20;
                if (step == 0 && opp_kicker >= 2) {
                    // Remember: team 1 actions in FastState::step() are in team-1 frame (-kx!)
                    acts[opp_kicker].kx = -opp_kx;
                    acts[opp_kicker].ky = opp_ky;
                }
                const int sc = st.step<false, false>(acts);
                if (sc == 1) {
                    conceded = true;
                    break;
                }
                if (sc == 0) {
                    deflected_safe = true;
                    break;
                }
            }
            if (conceded) continue;

            // Check post-horizon ball trajectory for own-goal safety!
            BallPt post[16];
            int plen = 0;
            const int pg = predict_ball_fast(st.bx, st.by, st.bvx, st.bvy, 14, post, plen);
            if (pg == -1) continue; // Still going into our goal!

            // Score save quality: higher bvx (pushed away from our goal) + farther from goal center
            const double val = static_cast<double>(st.bvx) * 2.0
                             + static_cast<double>(st.bx) * 0.4
                             + std::fabs(static_cast<double>(st.by - 4000)) * 0.5
                             + (deflected_safe ? 5000.0 : 0.0);
            if (!found_save || val > best_score) {
                found_save = true;
                best_score = val;
                best_ax = emerg_acc_[d][0];
                best_ay = emerg_acc_[d][1];
            }
        }
        return found_save;
    }

    // Standard open-play non-shooting kick (forward pass, dribble, or clearance)
    void choose_general_kick(const FastState& s, int kicker, const StyleParams& P,
                             i64& out_kx, i64& out_ky) const {
        const int mate = 1 - kicker;
        double best_val = -1e9;
        out_kx = 0;
        out_ky = 0;

        auto score_cand = [&](i64 kx, i64 ky, double bonus) {
            BallPt traj[14];
            int len = 0;
            const int g = predict_ball_fast(s.bx, s.by, kx, ky, 12, traj, len);
            if (g == -1) return; // never own-goal
            if (g == 1) {
                const double val = 8000.0 + bonus;
                if (val > best_val) { best_val = val; out_kx = kx; out_ky = ky; }
                return;
            }
            if (len <= 0) return;
            const int idx = std::min(len - 1, 6);
            const double lx = static_cast<double>(traj[idx].x);
            const double ly = static_cast<double>(traj[idx].y);

            double min_o = 9999.0;
            for (int k = 1; k <= idx + 1; ++k) {
                const double bxk = static_cast<double>(traj[k - 1].x);
                const double byk = static_cast<double>(traj[k - 1].y);
                for (int o = 2; o <= 3; ++o) {
                    const double ox = static_cast<double>(s.px[o]) + kin_->g_drift[k] * static_cast<double>(s.pvx[o]);
                    const double oy = static_cast<double>(s.py[o]) + kin_->g_drift[k] * static_cast<double>(s.pvy[o]);
                    const double m = dist_d(ox, oy, bxk, byk) - (kin_->r_exact[k] + 490.0);
                    if (m < min_o) min_o = m;
                }
            }
            const int tk = idx + 1;
            const double d_me = dist_d(static_cast<double>(s.px[kicker]) + kin_->g_drift[tk] * static_cast<double>(s.pvx[kicker]),
                                       static_cast<double>(s.py[kicker]) + kin_->g_drift[tk] * static_cast<double>(s.pvy[kicker]),
                                       lx, ly) - (kin_->r_exact[tk] + 500.0);
            const double d_mt = dist_d(static_cast<double>(s.px[mate]) + kin_->g_drift[tk] * static_cast<double>(s.pvx[mate]),
                                       static_cast<double>(s.py[mate]) + kin_->g_drift[tk] * static_cast<double>(s.pvy[mate]),
                                       lx, ly) - (kin_->r_exact[tk] + 500.0);
            const double our_m = std::min(d_me, d_mt);

            // Progress toward opponent goal + opponent clearance - our recovery cost
            const double prog = (lx - static_cast<double>(s.bx)) * 0.45;
            const double center_y = -std::fabs(ly - 4000.0) * 0.12;
            const double val = prog + 1.15 * std::min(min_o, 1500.0) - 0.75 * std::max(our_m, 0.0) + center_y + bonus;
            if (val > best_val) {
                best_val = val;
                out_kx = kx;
                out_ky = ky;
            }
        };

        // 1. Teammate forward passes
        if (s.px[mate] > s.bx - 600) {
            constexpr i64 PG[3] = {3439, 5217, 6513};
            constexpr i64 PB[3] = {3824, 6401, 8753};
            constexpr i64 PX[3] = {0, 600, 1200};
            for (int i = 0; i < 3; ++i) {
                i64 pkx, pky;
                lead_pass_kick(s.bx, s.by, s.px[mate], s.py[mate], s.pvx[mate], s.pvy[mate],
                               PG[i], PB[i], PX[i], 0, pkx, pky);
                score_cand(pkx, pky, static_cast<double>(P.pass_bias) * 700.0);
            }
        }
        // 2. Forward dribbles & angled carries
        const i64 dpow = static_cast<i64>(P.dribble_power);
        for (int a = -3; a <= 3; ++a) {
            const double ang = static_cast<double>(a) * 0.36;
            i64 kx = static_cast<i64>(std::llround(dpow * std::cos(ang)));
            i64 ky = static_cast<i64>(std::llround(dpow * std::sin(ang)));
            clamp_len_fast(kx, ky, KICK_MAX);
            score_cand(kx, ky, 80.0);
        }
        // 3. Hard clearances / power advances (especially in our own half!)
        const double clear_bonus = (s.bx < 4200) ? 450.0 : 0.0;
        for (int a = -2; a <= 2; ++a) {
            const double ang = static_cast<double>(a) * 0.35;
            i64 kx = static_cast<i64>(std::llround(800.0 * std::cos(ang)));
            i64 ky = static_cast<i64>(std::llround(800.0 * std::sin(ang)));
            clamp_len_fast(kx, ky, KICK_MAX);
            score_cand(kx, ky, clear_bonus);
        }
    }

    // Rotate an integer vector (x, y) by angle `rad` and re-clamp to `max_len`
    static void rotate_vec(i64& x, i64& y, float rad, i64 max_len) {
        if ((x == 0 && y == 0) || std::fabs(rad) < 1e-4f) return;
        const double c = std::cos(static_cast<double>(rad));
        const double s = std::sin(static_cast<double>(rad));
        const double nx = c * static_cast<double>(x) - s * static_cast<double>(y);
        const double ny = s * static_cast<double>(x) + c * static_cast<double>(y);
        x = static_cast<i64>(std::llround(nx));
        y = static_cast<i64>(std::llround(ny));
        clamp_len_fast(x, y, max_len);
    }

    // Core team-0 canonical decision engine
    void act_team0(const FastState& s, FastAct out[2]) {
        out[0] = FastAct{};
        out[1] = FastAct{};

        // Archetype F: Mid-game style switch
        const bool switched = (base_params_.switch_tick > 0 && s.t >= base_params_.switch_tick);
        const StyleParams& P = switched ? switch_params_ : base_params_;

        // Predict current ball trajectory
        BallPt traj[30];
        int tlen = 0;
        const int ball_goal = predict_ball_fast(s.bx, s.by, s.bvx, s.bvy, 28, traj, tlen);

        // Compute ETAs for all 4 players
        int eta[4];
        for (int p = 0; p < 4; ++p) eta[p] = estimate_eta(s, p, traj, tlen, 495.0);
        const bool ck[4] = {can_kick_p(s, 0), can_kick_p(s, 1), can_kick_p(s, 2), can_kick_p(s, 3)};

        // Assign roles: back player (smaller x) = keeper/cover, front/closer = presser/striker
        int keeper = (s.px[0] <= s.px[1]) ? 0 : 1;
        int striker = 1 - keeper;
        // If ball is deep in our half and keeper is closer to ball, allow role swap unless strict keeper
        if (P.archetype != STYLE_KEEPER_SWEEPER && eta[keeper] + 2 < eta[striker]) {
            std::swap(keeper, striker);
        }

        const i64 d_score = s.score[0] - s.score[1];
        const i64 left = STEPS - s.t;
        const bool keepaway_active = (P.keepaway_t_trig > 0 && d_score >= P.keepaway_d_trig && left <= P.keepaway_t_trig);

        // ------------------------------------------------------------------
        // 1. KICKING LOGIC (Handles A: Sniper, B: Keep-Away, E: Clash/2v1)
        // ------------------------------------------------------------------
        const bool opp_can_kick = ck[2] || ck[3];
        const int opp_kicker = ck[2] ? 2 : (ck[3] ? 3 : -1);

        if (ck[0] || ck[1]) {
            // Check 2v1 double-kick (Archetype E) when BOTH teammates can kick!
            if (ck[0] && ck[1] && P.enable_double_kick) {
                ShotResult sr = find_best_sniper_shot(s, striker, P);
                if (opp_can_kick) {
                    // Seat `keeper` cancels opponent's kick (-k_opp), seat `striker` shoots/clears!
                    i64 okx, oky;
                    bool opp_shot = false;
                    predict_opponent_best_kick(s, opp_kicker, okx, oky, opp_shot);
                    out[keeper].kx = -okx;
                    out[keeper].ky = -oky;
                    clamp_len_fast(out[keeper].kx, out[keeper].ky, KICK_MAX);
                    if (sr.found) {
                        out[striker].kx = sr.kx;
                        out[striker].ky = sr.ky;
                    } else {
                        choose_general_kick(s, striker, P, out[striker].kx, out[striker].ky);
                    }
                } else {
                    // 2v0: striker shoots/plays, keeper stays silent (0,0) to preserve cooldown!
                    if (keepaway_active) {
                        choose_keepaway_kick(s, striker, P, out[striker].kx, out[striker].ky);
                    } else if (sr.found) {
                        out[striker].kx = sr.kx;
                        out[striker].ky = sr.ky;
                    } else {
                        choose_general_kick(s, striker, P, out[striker].kx, out[striker].ky);
                    }
                }
            } else {
                // Single kicker (or non-double-kick bot): choose active kicker
                const int kicker = ck[striker] ? striker : keeper;
                const int mate = 1 - kicker;
                if (opp_can_kick && P.enable_clash_comp) {
                    // Archetype E: Exact circle-ray counter-kick!
                    i64 okx, oky;
                    bool opp_shot = false;
                    predict_opponent_best_kick(s, opp_kicker, okx, oky, opp_shot);
                    // If teammate is close and ready to follow up, consider exact cancellation (-k_opp)
                    const double d_mate = dist_d(static_cast<double>(s.px[mate]), static_cast<double>(s.py[mate]),
                                                 static_cast<double>(s.bx), static_cast<double>(s.by));
                    if (d_mate < 1300.0 && s.cd[mate] <= 1 && s.bx > 3500 && P.clash_cancel_thresh > 0.2f) {
                        out[kicker].kx = -okx;
                        out[kicker].ky = -oky;
                        clamp_len_fast(out[kicker].kx, out[kicker].ky, KICK_MAX);
                    } else {
                        // Desired resultant ray: open corner of opp goal (farther from opp keeper)
                        const double opp_ky_avg = 0.5 * static_cast<double>(s.py[2] + s.py[3]);
                        const double aim_y = (opp_ky_avg > 4000.0) ? 3350.0 : 4650.0;
                        const double dx = static_cast<double>(W - s.bx);
                        const double dy = aim_y - static_cast<double>(s.by);
                        const double dl = std::max(std::sqrt(dx * dx + dy * dy), 1.0);
                        solve_clash_compensate(okx, oky, dx / dl, dy / dl, out[kicker].kx, out[kicker].ky);
                    }
                } else if (keepaway_active) {
                    // Archetype B: Lead Keep-Away
                    choose_keepaway_kick(s, kicker, P, out[kicker].kx, out[kicker].ky);
                } else {
                    // Archetype A (and general): Window Sniper first, else pass/dribble/clear
                    ShotResult sr = find_best_sniper_shot(s, kicker, P);
                    if (sr.found) {
                        out[kicker].kx = sr.kx;
                        out[kicker].ky = sr.ky;
                    } else {
                        choose_general_kick(s, kicker, P, out[kicker].kx, out[kicker].ky);
                    }
                }
            }
        }

        // ------------------------------------------------------------------
        // 2. MOVEMENT LOGIC (C: Keeper/Sweeper, D: Pred Intercept, G: Emergency Block)
        // ------------------------------------------------------------------
        // Default striker movement: intercept ball
        intercept_ball_move(s, striker, traj, tlen, 495.0, out[striker].ax, out[striker].ay);

        // Default keeper movement: disciplined depth + ball-y tracking
        {
            double target_x = static_cast<double>(P.keeper_depth);
            if (P.press_mode == 2 && s.bx > 5500) {
                target_x = std::min(4400.0, target_x + 0.25 * static_cast<double>(s.bx - 5500));
            }
            const double target_y = std::clamp(
                4000.0 + static_cast<double>(P.keeper_slope) * static_cast<double>(s.by - 4000),
                3120.0, 4880.0
            );

            const int opp_min_eta = std::min(eta[2], eta[3]);
            const bool keeper_should_rush =
                (s.bx < static_cast<i64>(P.keeper_rush_x) && eta[keeper] <= opp_min_eta && eta[keeper] < eta[striker]) ||
                (ball_goal == -1);

            if (keeper_should_rush) {
                intercept_ball_move(s, keeper, traj, tlen, 480.0, out[keeper].ax, out[keeper].ay);
            } else if (keepaway_active && (ck[striker] || eta[striker] + 2 < opp_min_eta)) {
                // Keep-away off-ball outlet: open up wide away from opponents for safe pass!
                const double opp_mid_y = 0.5 * static_cast<double>(s.py[2] + s.py[3]);
                const double outlet_y = (opp_mid_y > 4000.0) ? 1400.0 : 6600.0;
                const double outlet_x = std::clamp(static_cast<double>(s.bx) - 1800.0, 2600.0, 9200.0);
                move_to_point(s, keeper, outlet_x, outlet_y, true, out[keeper].ax, out[keeper].ay);
            } else if (P.press_mode == 0 && s.bx < 5500 && eta[striker] > opp_min_eta) {
                // Goal-side shadow press
                const double gx = std::clamp(static_cast<double>(s.bx) * 0.45, 500.0, 3200.0);
                const double gy = std::clamp(4000.0 + 0.65 * static_cast<double>(s.by - 4000), 3050.0, 4950.0);
                move_to_point(s, keeper, gx, gy, true, out[keeper].ax, out[keeper].ay);
            } else {
                move_to_point(s, keeper, target_x, target_y, true, out[keeper].ax, out[keeper].ay);
            }
        }

        // Archetype D: Predictive Interceptor — pre-move onto opponent's predicted best shot line!
        const int our_min_eta = std::min(eta[0], eta[1]);
        const int opp_min_eta = std::min(eta[2], eta[3]);
        if (P.enable_pred_intercept && (opp_can_kick || opp_min_eta <= our_min_eta + 1)) {
            const int threat_opp = opp_can_kick ? opp_kicker : (eta[2] <= eta[3] ? 2 : 3);
            i64 pkx, pky;
            bool opp_has_shot = false;
            predict_opponent_best_kick(s, threat_opp, pkx, pky, opp_has_shot);
            if (opp_has_shot) {
                BallPt shot_traj[24];
                int slen = 0;
                predict_ball_fast(s.bx, s.by, pkx, pky, 22, shot_traj, slen);
                if (slen > 0) {
                    // Find earliest point on predicted shot trajectory our keeper can cut!
                    const int cut_k = std::max(1, std::min(slen, static_cast<int>(
                        std::llround(static_cast<double>(slen) * (1.0 - 0.55 * static_cast<double>(P.pred_cut_aggr))))));
                    const BallPt& cp = shot_traj[cut_k - 1];
                    move_to_point(s, keeper, static_cast<double>(cp.x), static_cast<double>(cp.y),
                                  false, out[keeper].ax, out[keeper].ay);
                }
            }
        }

        // Archetype G: Last-Tick Body Blocker — 48-dir emergency FastState simulation search!
        if (P.enable_last_tick_block) {
            bool urgent_threat = (ball_goal == -1 && tlen <= 12);
            i64 threat_kx = 0, threat_ky = 0;
            int threat_opp = -1;
            if (!urgent_threat && opp_can_kick) {
                predict_opponent_best_kick(s, opp_kicker, threat_kx, threat_ky, urgent_threat);
                if (urgent_threat) threat_opp = opp_kicker;
            }
            if (urgent_threat) {
                // Pick defender closer to our goal line to perform emergency body block
                const int blocker = (s.px[0] <= s.px[1]) ? 0 : 1;
                const int other = 1 - blocker;
                i64 eax, eay;
                if (search_last_tick_block(s, blocker, other, threat_kx, threat_ky,
                                           threat_opp, P.block_sim_horizon, eax, eay)) {
                    out[blocker].ax = eax;
                    out[blocker].ay = eay;
                }
            }
        }

        // Archetype F: Deterministic stochastic action perturbation (when noise > 0)
        if (base_params_.move_noise_rad > 1e-4f || base_params_.kick_noise_rad > 1e-4f) {
            for (int i = 0; i < 2; ++i) {
                if (base_params_.move_noise_rad > 1e-4f) {
                    rotate_vec(out[i].ax, out[i].ay, next_sym() * base_params_.move_noise_rad, ACC_MAX);
                }
                if (base_params_.kick_noise_rad > 1e-4f && (out[i].kx != 0 || out[i].ky != 0)) {
                    rotate_vec(out[i].kx, out[i].ky, next_sym() * base_params_.kick_noise_rad, KICK_MAX);
                }
            }
        }
    }
};

}  // namespace fastsoccer
