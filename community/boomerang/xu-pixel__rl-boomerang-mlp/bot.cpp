// rl_bot.cpp — Single-file zero-dependency C++17 RL Bot (INT8 + Base85, < 256 KB)
// Architecture: MLP 176 -> 256 -> 256 -> 128 -> 38 (tanh, MultiDiscrete [9, 5, 24])
#include "dart.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

// features.hpp — Shared observation feature extractor & action decoder
// Used identically by C++ RL environment (env_binding.cpp) and exported single-file rl_bot.cpp.


namespace rl_feat {

constexpr int OBS_DIM = 96;
constexpr int PRIV_DIM = 24;
constexpr int ACT_MOVE = 9;   // 0=stay, 1..8=8 dirs
constexpr int ACT_SKILL = 5;  // 0=NONE, 1=THROW, 2=MELEE, 3=DASH, 4=RECALL
constexpr int ACT_AIM = 24;   // 0..15=16 abs dirs, 16..23=8 enemy-relative offsets
constexpr int TOTAL_LOGITS = ACT_MOVE + ACT_SKILL + ACT_AIM;

// 8 compass directions (unit * 1000)
static constexpr int DIR8_X[9] = {0, 1000, 707, 0, -707, -1000, -707, 0, 707};
static constexpr int DIR8_Y[9] = {0, 0, 707, 1000, 707, 0, -707, -1000, -707};

// 16 absolute aim directions (unit * 1000)
static constexpr int AIM16_X[16] = {
    1000, 924, 707, 383, 0, -383, -707, -924,
    -1000, -924, -707, -383, 0, 383, 707, 924
};
static constexpr int AIM16_Y[16] = {
    0, 383, 707, 924, 1000, 924, 707, 383,
    0, -383, -707, -924, -1000, -924, -707, -383
};

// 8 enemy-relative angle offsets (degrees: 0, +10, -10, +22, -22, +38, -38, 180)
static constexpr float REL_COS[8] = {
    1.000000f, 0.984808f, 0.984808f, 0.927184f, 0.927184f, 0.788011f, 0.788011f, -1.000000f
};
static constexpr float REL_SIN[8] = {
    0.000000f, 0.173648f, -0.173648f, 0.374607f, -0.374607f, 0.615661f, -0.615661f, 0.000000f
};

inline float clampf(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

struct ObsTracker {
    bool has_last[dart::MAXP] = {};
    dart::i64 last_x[dart::MAXP] = {};
    dart::i64 last_y[dart::MAXP] = {};
    dart::i64 last_t[dart::MAXP] = {};
    void reset() {
        for (int i = 0; i < dart::MAXP; ++i) {
            has_last[i] = false;
            last_x[i] = last_y[i] = last_t[i] = 0;
        }
    }
};

// Find primary opponent seat (for 1v1 it's 1 - o.seat; for FFA/general, nearest visible alive enemy, else hidden fallback)
inline int find_enemy_seat(const dart::GameInfo& gi, const dart::Obs& o) {
    if (o.n == 2) return 1 - o.seat;
    const dart::Player& me = o.me();
    int best_vis = -1, best_hid = -1;
    dart::i64 best_d2 = -1;
    for (int i = 1; i < o.n; ++i) {
        int k = (o.seat + i) % o.n;
        if (dart::is_mate(gi, k) || !o.p[k].alive) continue;
        if (o.p[k].vis) {
            dart::i64 dx = o.p[k].x - me.x, dy = o.p[k].y - me.y;
            dart::i64 d2 = dx * dx + dy * dy;
            if (best_vis < 0 || d2 < best_d2) { best_vis = k; best_d2 = d2; }
        } else if (best_hid < 0) {
            best_hid = k;
        }
    }
    if (best_vis >= 0) return best_vis;
    if (best_hid >= 0) return best_hid;
    return (o.seat + 1) % std::max(1, o.n);
}

// Compute terrain danger at world point (px, py) at step t:
// 1.0 = wall / pit / out-of-bounds, 0.5 = collapses within 35 steps, 0.0 = safe
inline float probe_danger(const dart::Config& cf, const dart::Map& M, dart::i64 px, dart::i64 py, dart::i64 t) {
    int gx = dart::cell_index(px), gy = dart::cell_index(py);
    if (!M.inside(gx, gy)) return 1.0f;
    int c = dart::cell_at_step(cf, M, gx, gy, t);
    if (c == dart::C_WALL || c == dart::C_PIT) return 1.0f;
    dart::i64 f = dart::wave_fall_step(cf, M.wave(gx, gy));
    if (f >= 0 && f - t <= 35) return 0.5f;
    return 0.0f;
}

inline void extract_obs_features(const dart::GameInfo& gi, const dart::Obs& o,
                                 ObsTracker& tracker, float* out, float* skill_mask) {
    std::memset(out, 0, sizeof(float) * OBS_DIM);
    const dart::Config& cf = gi.cfg;
    const dart::Map& M = gi.M();
    const dart::Player& me = o.me();
    const dart::Dart& md = o.my_dart();
    const int opp_idx = find_enemy_seat(gi, o);
    const dart::Player& opp = o.p[opp_idx];
    const dart::Dart& od = o.d[opp_idx];

    for (int k = 0; k < o.n; ++k) {
        if (k != o.seat && o.p[k].alive && o.p[k].vis) {
            tracker.has_last[k] = true;
            tracker.last_x[k] = o.p[k].x;
            tracker.last_y[k] = o.p[k].y;
            tracker.last_t[k] = o.t;
        } else if (!o.p[k].alive) {
            tracker.has_last[k] = false;
        }
    }

    // Skill mask (5)
    bool dash_mov = (me.st == dart::S_DASH && me.timer > cf.dash_post && me.timer <= cf.dash_t + cf.dash_post);
    skill_mask[0] = 1.0f; // A_NONE always legal
    skill_mask[1] = (me.st == dart::S_FREE && md.st == dart::D_HAND) ? 1.0f : 0.0f;
    skill_mask[2] = (me.st == dart::S_FREE || (cf.dash_slash && dash_mov)) ? 1.0f : 0.0f;
    skill_mask[3] = (me.st == dart::S_FREE && me.cd == 0) ? 1.0f : 0.0f;
    skill_mask[4] = (me.st == dart::S_FREE && cf.recall && md.st == dart::D_GROUND) ? 1.0f : 0.0f;

    int idx = 0;
    constexpr float POS_SCALE = 8000.0f;

    // 1. Self state (24 dims)
    out[idx++] = clampf(float(me.vx) / 900.0f, -1.5f, 1.5f);
    out[idx++] = clampf(float(me.vy) / 900.0f, -1.5f, 1.5f);
    float face_rad = float(me.face) * (3.14159265f / 18000.0f);
    out[idx++] = std::cos(face_rad);
    out[idx++] = std::sin(face_rad);
    for (int s = 0; s < 10; ++s) out[idx++] = (me.st == s) ? 1.0f : 0.0f;
    out[idx++] = clampf(float(me.timer) / 20.0f, 0.0f, 1.0f);
    out[idx++] = clampf(float(me.cd) / 20.0f, 0.0f, 1.0f);
    out[idx++] = clampf(float(me.expose) / 20.0f, 0.0f, 1.0f);
    out[idx++] = clampf(float(me.ax) / 1000.0f, -1.0f, 1.0f);
    out[idx++] = clampf(float(me.ay) / 1000.0f, -1.0f, 1.0f);
    out[idx++] = (dart::cell_of_point(cf, M, me.x, me.y, o.t) == dart::C_GRASS) ? 1.0f : 0.0f;
    out[idx++] = (me.st == dart::S_FREE && me.timer > 0) ? 1.0f : 0.0f; // kick protected
    out[idx++] = clampf(float(o.t) / float(std::max<dart::i64>(1, cf.steps)), 0.0f, 1.0f);
    float col_prog = (o.t > cf.col_start) ? float(o.t - cf.col_start) / float(std::max<dart::i64>(1, cf.steps - cf.col_start)) : 0.0f;
    out[idx++] = clampf(col_prog, 0.0f, 1.0f);
    out[idx++] = dash_mov ? 1.0f : 0.0f;

    // 2. My dart (14 dims)
    out[idx++] = (md.st == dart::D_HAND) ? 1.0f : 0.0f;
    out[idx++] = (md.st == dart::D_OUT) ? 1.0f : 0.0f;
    out[idx++] = (md.st == dart::D_BACK) ? 1.0f : 0.0f;
    out[idx++] = (md.st == dart::D_GROUND) ? 1.0f : 0.0f;
    out[idx++] = (md.st == dart::D_RISE) ? 1.0f : 0.0f;
    out[idx++] = (md.st == dart::D_CALL) ? 1.0f : 0.0f;
    float mdx = float(md.x - me.x), mdy = float(md.y - me.y);
    float mdist = std::sqrt(mdx * mdx + mdy * mdy);
    out[idx++] = clampf(mdx / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = clampf(mdy / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = (mdist > 1e-3f) ? (mdx / mdist) : 0.0f;
    out[idx++] = (mdist > 1e-3f) ? (mdy / mdist) : 0.0f;
    out[idx++] = clampf(mdist / POS_SCALE, 0.0f, 1.0f);
    out[idx++] = clampf(float(md.vx) / 1000.0f, -1.5f, 1.5f);
    out[idx++] = clampf(float(md.vy) / 1000.0f, -1.5f, 1.5f);
    out[idx++] = (md.st == dart::D_OUT) ? clampf(float(md.left) / 7200.0f, 0.0f, 1.0f)
                                        : clampf(float(md.age) / 20.0f, 0.0f, 1.0f);

    // 3. Enemy state (21 dims, strictly from delayed o.p[opp] + last_seen)
    bool opp_vis = (opp.alive && opp.vis);
    out[idx++] = opp_vis ? 1.0f : 0.0f;
    out[idx++] = opp.alive ? 1.0f : 0.0f;
    dart::i64 ex = opp_vis ? opp.x : (tracker.has_last[opp_idx] ? tracker.last_x[opp_idx] : M.width() / 2);
    dart::i64 ey = opp_vis ? opp.y : (tracker.has_last[opp_idx] ? tracker.last_y[opp_idx] : M.height() / 2);
    float edx = float(ex - me.x), edy = float(ey - me.y);
    float edist = std::sqrt(edx * edx + edy * edy);
    out[idx++] = clampf(edx / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = clampf(edy / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = (edist > 1e-3f) ? (edx / edist) : 0.0f;
    out[idx++] = (edist > 1e-3f) ? (edy / edist) : 0.0f;
    out[idx++] = clampf(edist / POS_SCALE, 0.0f, 1.0f);
    if (opp_vis) {
        out[idx++] = clampf(float(opp.vx) / 900.0f, -1.5f, 1.5f);
        out[idx++] = clampf(float(opp.vy) / 900.0f, -1.5f, 1.5f);
        out[idx++] = (opp.st == dart::S_FREE) ? 1.0f : 0.0f;
        out[idx++] = (opp.st == dart::S_THROW || opp.st == dart::S_THROWN) ? 1.0f : 0.0f;
        out[idx++] = (opp.st >= dart::S_SLASH && opp.st <= dart::S_KICKED) ? 1.0f : 0.0f;
        out[idx++] = (opp.st == dart::S_DASH) ? 1.0f : 0.0f;
        out[idx++] = (opp.st == dart::S_STUN) ? 1.0f : 0.0f;
        out[idx++] = (opp.st == dart::S_RECALL) ? 1.0f : 0.0f;
        out[idx++] = clampf(float(opp.timer) / 20.0f, 0.0f, 1.0f);
        out[idx++] = clampf(float(opp.cd) / 20.0f, 0.0f, 1.0f);
        out[idx++] = clampf(float(opp.ax) / 1000.0f, -1.0f, 1.0f);
        out[idx++] = clampf(float(opp.ay) / 1000.0f, -1.0f, 1.0f);
        out[idx++] = dart::wall_between(M, me.x, me.y, opp.x, opp.y) ? 1.0f : 0.0f;
    } else {
        // Not visible: zero velocity/state, wall_between=1, timer encodes staleness
        for (int k = 0; k < 12; ++k) out[idx++] = 0.0f;
        out[idx - 4] = tracker.has_last[opp_idx] ? clampf(float(o.t - tracker.last_t[opp_idx]) / 60.0f, 0.0f, 1.0f) : 1.0f;
        out[idx++] = 1.0f;
    }
    out[idx++] = (od.st == dart::D_HAND) ? 1.0f : 0.0f;

    // 4. Enemy dart (13 dims)
    bool od_known = !(od.st == dart::D_HAND && !opp_vis) && (od.st != dart::D_GONE);
    out[idx++] = od_known ? 1.0f : 0.0f;
    out[idx++] = (od.st == dart::D_HAND) ? 1.0f : 0.0f;
    out[idx++] = (od.st == dart::D_OUT) ? 1.0f : 0.0f;
    out[idx++] = (od.st == dart::D_BACK) ? 1.0f : 0.0f;
    out[idx++] = (od.st == dart::D_GROUND || od.st == dart::D_RISE) ? 1.0f : 0.0f;
    out[idx++] = (od.st == dart::D_CALL) ? 1.0f : 0.0f;
    if (od_known) {
        float odx = float(od.x - me.x), ody = float(od.y - me.y);
        float odist = std::sqrt(odx * odx + ody * ody);
        out[idx++] = clampf(odx / POS_SCALE, -1.0f, 1.0f);
        out[idx++] = clampf(ody / POS_SCALE, -1.0f, 1.0f);
        out[idx++] = (odist > 1e-3f) ? (odx / odist) : 0.0f;
        out[idx++] = (odist > 1e-3f) ? (ody / odist) : 0.0f;
        out[idx++] = clampf(odist / POS_SCALE, 0.0f, 1.0f);
        out[idx++] = clampf(float(od.vx) / 1000.0f, -1.5f, 1.5f);
        out[idx++] = clampf(float(od.vy) / 1000.0f, -1.5f, 1.5f);
    } else {
        for (int k = 0; k < 7; ++k) out[idx++] = 0.0f;
    }

    // 5. Local terrain probes (16 dims: 8 dirs @ 550mm, 8 dirs @ 1200mm)
    for (int d = 1; d <= 8; ++d) {
        dart::i64 px = me.x + (dart::i64(DIR8_X[d]) * 550) / 1000;
        dart::i64 py = me.y + (dart::i64(DIR8_Y[d]) * 550) / 1000;
        out[idx++] = probe_danger(cf, M, px, py, o.t);
    }
    for (int d = 1; d <= 8; ++d) {
        dart::i64 px = me.x + (dart::i64(DIR8_X[d]) * 1200) / 1000;
        dart::i64 py = me.y + (dart::i64(DIR8_Y[d]) * 1200) / 1000;
        out[idx++] = probe_danger(cf, M, px, py, o.t);
    }

    // Current cell collapse urgency (1 dim)
    int mgx = dart::cell_index(me.x), mgy = dart::cell_index(me.y);
    dart::i64 mf = dart::wave_fall_step(cf, M.wave(mgx, mgy));
    float cur_urg = 0.0f;
    if (mf >= 0) {
        dart::i64 rem = mf - o.t;
        if (rem <= 30) cur_urg = 1.0f;
        else if (rem <= 60) cur_urg = 0.5f;
    }
    out[idx++] = cur_urg;

    // Direction to map center / safe zone (3 dims)
    float cdx = float(M.width() / 2 - me.x), cdy = float(M.height() / 2 - me.y);
    float cdist = std::sqrt(cdx * cdx + cdy * cdy);
    out[idx++] = (cdist > 1e-3f) ? (cdx / cdist) : 0.0f;
    out[idx++] = (cdist > 1e-3f) ? (cdy / cdist) : 0.0f;
    out[idx++] = clampf(cdist / 10000.0f, 0.0f, 1.0f);

    // Incoming enemy dart threat & perpendicular dodge vector (4 dims)
    float threat = 0.0f, t_imp = 1.0f, dodge_x = 0.0f, dodge_y = 0.0f;
    if (od_known && dart::dart_flying(od.st)) {
        float dvx = float(od.vx), dvy = float(od.vy);
        if (od.st == dart::D_OUT) {
            float spd = float(dart::dart_step_len(cf, od));
            dvx = dvx * spd / 1000.0f;
            dvy = dvy * spd / 1000.0f;
        }
        float v2 = dvx * dvx + dvy * dvy;
        float rx = float(me.x - od.x), ry = float(me.y - od.y);
        float t_star = (v2 > 1.0f) ? clampf((rx * dvx + ry * dvy) / v2, 0.0f, 12.0f) : 0.0f;
        float cx_ = rx - dvx * t_star, cy_ = ry - dvy * t_star;
        float min_d = std::sqrt(cx_ * cx_ + cy_ * cy_);
        if (min_d < 2000.0f) {
            threat = clampf(1.0f - min_d / 2000.0f, 0.0f, 1.0f);
            t_imp = clampf(t_star / 12.0f, 0.0f, 1.0f);
            float clen = std::sqrt(cx_ * cx_ + cy_ * cy_);
            if (clen > 1.0f) {
                dodge_x = cx_ / clen;
                dodge_y = cy_ / clen;
            } else if (v2 > 1.0f) {
                float vl = std::sqrt(v2);
                dodge_x = -dvy / vl;
                dodge_y = dvx / vl;
            }
        }
    }
    out[idx++] = threat;
    out[idx++] = t_imp;
    out[idx++] = dodge_x;
    out[idx++] = dodge_y;
    // Total = 24 + 14 + 21 + 13 + 16 + 1 + 3 + 4 = 96
}

// Privileged un-delayed features for Asymmetric Critic ONLY (24 dims)
inline void extract_priv_features(const dart::Game& g, int seat, float* out) {
    std::memset(out, 0, sizeof(float) * PRIV_DIM);
    int opp_idx = 1 - seat;
    const dart::Player& me = g.p[seat];
    const dart::Player& opp = g.p[opp_idx];
    const dart::Dart& od = g.d[opp_idx];
    constexpr float POS_SCALE = 8000.0f;
    int idx = 0;

    float edx = float(opp.x - me.x), edy = float(opp.y - me.y);
    float edist = std::sqrt(edx * edx + edy * edy);
    out[idx++] = clampf(edx / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = clampf(edy / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = clampf(edist / POS_SCALE, 0.0f, 1.0f);
    out[idx++] = clampf(float(opp.vx) / 900.0f, -1.5f, 1.5f);
    out[idx++] = clampf(float(opp.vy) / 900.0f, -1.5f, 1.5f);
    out[idx++] = float(opp.st) / 10.0f;
    out[idx++] = clampf(float(opp.timer) / 20.0f, 0.0f, 1.0f);
    out[idx++] = clampf(float(opp.cd) / 20.0f, 0.0f, 1.0f);
    out[idx++] = g.in_grass(opp_idx) ? 1.0f : 0.0f;
    out[idx++] = (od.st == dart::D_HAND) ? 1.0f : 0.0f;

    float odx = float(od.x - me.x), ody = float(od.y - me.y);
    float odist = std::sqrt(odx * odx + ody * ody);
    out[idx++] = clampf(odx / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = clampf(ody / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = clampf(odist / POS_SCALE, 0.0f, 1.0f);
    out[idx++] = clampf(float(od.vx) / 1000.0f, -1.5f, 1.5f);
    out[idx++] = clampf(float(od.vy) / 1000.0f, -1.5f, 1.5f);
    out[idx++] = float(od.st) / 6.0f;
    out[idx++] = dart::dart_flying(od.st) ? 1.0f : 0.0f;

    out[idx++] = dart::wall_between(g.M(), me.x, me.y, opp.x, opp.y) ? 1.0f : 0.0f;
    out[idx++] = (g.d[seat].st == dart::D_HAND) ? 1.0f : 0.0f;
    out[idx++] = (opp.st == dart::S_STUN) ? 1.0f : 0.0f;
    out[idx++] = (me.st == dart::S_STUN) ? 1.0f : 0.0f;
    out[idx++] = clampf(float(me.x) / float(std::max<dart::i64>(1, g.M().width())), 0.0f, 1.0f);
    out[idx++] = clampf(float(me.y) / float(std::max<dart::i64>(1, g.M().height())), 0.0f, 1.0f);
    out[idx++] = clampf(float(g.t) / float(std::max<dart::i64>(1, g.cf.steps)), 0.0f, 1.0f);
}

inline dart::Action decode_action(int move_idx, int skill_idx, int aim_idx,
                                  const dart::GameInfo& gi, const dart::Obs& o,
                                  const ObsTracker& tracker, bool safety_guard) {
    dart::Action a;
    move_idx = std::max(0, std::min(ACT_MOVE - 1, move_idx));
    skill_idx = std::max(0, std::min(ACT_SKILL - 1, skill_idx));
    aim_idx = std::max(0, std::min(ACT_AIM - 1, aim_idx));

    a.mx = DIR8_X[move_idx];
    a.my = DIR8_Y[move_idx];
    a.act = skill_idx;

    if (skill_idx != dart::A_NONE && skill_idx != dart::A_RECALL) {
        if (aim_idx < 16) {
            a.ax = AIM16_X[aim_idx];
            a.ay = AIM16_Y[aim_idx];
        } else {
            int rel = aim_idx - 16;
            const dart::Player& me = o.me();
            int opp_idx = find_enemy_seat(gi, o);
            const dart::Player& opp = o.p[opp_idx];
            dart::i64 tx = (opp.alive && opp.vis) ? opp.x : (tracker.has_last[opp_idx] ? tracker.last_x[opp_idx] : gi.M().width() / 2);
            dart::i64 ty = (opp.alive && opp.vis) ? opp.y : (tracker.has_last[opp_idx] ? tracker.last_y[opp_idx] : gi.M().height() / 2);
            float dx = float(tx - me.x), dy = float(ty - me.y);
            float d = std::sqrt(dx * dx + dy * dy);
            if (d > 1e-3f) {
                float ux = dx / d, uy = dy / d;
                float rx = ux * REL_COS[rel] - uy * REL_SIN[rel];
                float ry = ux * REL_SIN[rel] + uy * REL_COS[rel];
                a.ax = dart::i64(std::lround(rx * 1000.0f));
                a.ay = dart::i64(std::lround(ry * 1000.0f));
            } else {
                a.ax = 1000;
                a.ay = 0;
            }
        }
    }

    // Optional anti-pit safety guard (< 10 lines)
    if (safety_guard && o.me().st == dart::S_FREE && (a.mx != 0 || a.my != 0)) {
        const dart::Player& me = o.me();
        dart::i64 nx = me.x + (a.mx * gi.cfg.run_v) / 1000;
        dart::i64 ny = me.y + (a.my * gi.cfg.run_v) / 1000;
        if (dart::cell_of_point(gi.cfg, gi.M(), nx, ny, o.t + 1) == dart::C_PIT) {
            a.mx = gi.M().width() / 2 - me.x;
            a.my = gi.M().height() / 2 - me.y;
            if (dart::cell_of_point(gi.cfg, gi.M(), me.x + (a.mx > 0 ? 250 : -250), me.y + (a.my > 0 ? 250 : -250), o.t + 1) == dart::C_PIT) {
                a.mx = a.my = 0;
            }
        }
    }
    return a;
}

}  // namespace rl_feat

// features_v2.hpp — Upgraded 176-dim observation features with:
//   - 96 base tactical features (aligned with v1)
//   - 32 physics lookahead & delay-compensation features (4/8-step enemy & dart rollout + 9-dir safety)
//   - 48 egocentric 7x7 local 2D terrain grid (excluding center)
// Zero external dependencies; identical in C++ VecEnv and exported single-file rl_bot.cpp.


namespace rl_feat_v2 {

constexpr int OBS_DIM = 176;
constexpr int PRIV_DIM = rl_feat::PRIV_DIM;
constexpr int ACT_MOVE = rl_feat::ACT_MOVE;
constexpr int ACT_SKILL = rl_feat::ACT_SKILL;
constexpr int ACT_AIM = rl_feat::ACT_AIM;
constexpr int TOTAL_LOGITS = rl_feat::TOTAL_LOGITS;

inline float cell_code(const dart::Config& cf, const dart::Map& M, int gx, int gy, dart::i64 t) {
    if (!M.inside(gx, gy)) return -1.0f;
    int c = dart::cell_at_step(cf, M, gx, gy, t);
    if (c == dart::C_PIT) return -1.0f;
    if (c == dart::C_WALL) return -0.5f;
    dart::i64 f = dart::wave_fall_step(cf, M.wave(gx, gy));
    if (f >= 0 && f - t <= 35) return -0.75f;
    if (c == dart::C_GRASS) return 0.5f;
    return 0.0f;
}

inline void extract_obs_features_v2(const dart::GameInfo& gi, const dart::Obs& o,
                                    rl_feat::ObsTracker& tracker, float* out, float* skill_mask) {
    // 1. First 96 dims: exact v1 base features (also updates tracker & skill_mask)
    rl_feat::extract_obs_features(gi, o, tracker, out, skill_mask);

    const dart::Config& cf = gi.cfg;
    const dart::Map& M = gi.M();
    const dart::Player& me = o.me();
    const dart::Dart& md = o.my_dart();
    const int opp_idx = rl_feat::find_enemy_seat(gi, o);
    const dart::Player& opp = o.p[opp_idx];
    const dart::Dart& od = o.d[opp_idx];
    const bool opp_vis = (opp.alive && opp.vis);
    constexpr float POS_SCALE = 8000.0f;

    int idx = rl_feat::OBS_DIM; // 96

    // 2. Enemy 4-step & 8-step delay-compensated position extrapolation (10 dims)
    dart::i64 px4 = tracker.has_last[opp_idx] ? tracker.last_x[opp_idx] : M.width() / 2;
    dart::i64 py4 = tracker.has_last[opp_idx] ? tracker.last_y[opp_idx] : M.height() / 2;
    dart::i64 px8 = px4, py8 = py4;
    if (opp_vis) {
        dart::i64 x = opp.x, y = opp.y, vx = opp.vx, vy = opp.vy;
        for (int s = 1; s <= 8; ++s) {
            dart::move_body(M, cf.body_r, x, y, vx, vy);
            if (opp.st == dart::S_STUN) {
                vx = dart::rdiv(vx * cf.kick_keep, 1000);
                vy = dart::rdiv(vy * cf.kick_keep, 1000);
            }
            if (s == 4) { px4 = x; py4 = y; }
            if (s == 8) { px8 = x; py8 = y; }
        }
    }
    float d4x = float(px4 - me.x), d4y = float(py4 - me.y);
    float dist4 = std::sqrt(d4x * d4x + d4y * d4y);
    float d8x = float(px8 - me.x), d8y = float(py8 - me.y);
    float dist8 = std::sqrt(d8x * d8x + d8y * d8y);
    out[idx++] = rl_feat::clampf(d4x / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = rl_feat::clampf(d4y / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = (dist4 > 1e-3f) ? (d4x / dist4) : 0.0f;
    out[idx++] = (dist4 > 1e-3f) ? (d4y / dist4) : 0.0f;
    out[idx++] = rl_feat::clampf(dist4 / POS_SCALE, 0.0f, 1.0f);
    out[idx++] = rl_feat::clampf(d8x / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = rl_feat::clampf(d8y / POS_SCALE, -1.0f, 1.0f);
    out[idx++] = rl_feat::clampf(dist8 / POS_SCALE, 0.0f, 1.0f);
    out[idx++] = dart::wall_between(M, me.x, me.y, px4, py4) ? 1.0f : 0.0f;
    out[idx++] = dart::wall_between(M, me.x, me.y, px8, py8) ? 1.0f : 0.0f;

    // 3. Enemy flying dart 8-step physics rollout (6 dims) + track positions for 9-dir safety
    dart::i64 dart_px[9], dart_py[9];
    int dart_steps = 0;
    bool od_fly = !(od.st == dart::D_HAND && !opp_vis) && dart::dart_flying(od.st);
    float min_dd = 99999.0f;
    int min_dt = 8;
    float best_cx = 0.0f, best_cy = 0.0f;
    bool will_hit_stay = false, will_hit_4 = false;

    if (od_fly) {
        dart::Dart simD = od;
        dart_px[0] = simD.x; dart_py[0] = simD.y;
        dart_steps = 1;
        dart::i64 hit_r = cf.body_r + cf.dart_r + 80;
        for (int s = 1; s <= 8; ++s) {
            dart::i64 spd = dart::dart_step_len(cf, simD);
            dart::i64 x0 = simD.x, y0 = simD.y, x1 = x0, y1 = y0;
            ++simD.age;
            if (simD.st == dart::D_OUT) {
                dart::i64 m1 = dart::imin(spd, simD.left);
                x1 = x0 + dart::rdiv(simD.vx * m1, dart::UNIT);
                y1 = y0 + dart::rdiv(simD.vy * m1, dart::UNIT);
                simD.left -= m1;
                if (simD.left <= 0) { simD.st = dart::D_BACK; simD.age = 0; }
            } else if (spd > 0) {
                dart::i64 gx = px4 - x0, gy = py4 - y0;
                dart::i64 gl = dart::ilen(gx, gy);
                if (gl <= spd) { x1 = px4; y1 = py4; }
                else { x1 = x0 + dart::rdiv(gx * spd, gl); y1 = y0 + dart::rdiv(gy * spd, gl); }
            }
            dart::i64 hx, hy;
            bool wall = (simD.st == dart::D_CALL && cf.recall_wall) ? false : dart::seg_wall(M, x0, y0, x1, y1, hx, hy);
            if (wall) { x1 = hx; y1 = hy; }
            simD.x = x1; simD.y = y1;
            dart_px[dart_steps] = x1; dart_py[dart_steps] = y1;
            dart_steps++;

            if (dart::seg_near_origin(x0 - me.x, y0 - me.y, x1 - me.x, y1 - me.y, hit_r)) {
                will_hit_stay = true;
                if (s <= 4) will_hit_4 = true;
            }
            float rx = float(me.x - x1), ry = float(me.y - y1);
            float dd = std::sqrt(rx * rx + ry * ry);
            if (dd < min_dd) {
                min_dd = dd;
                min_dt = s;
                if (dd > 1.0f) { best_cx = rx / dd; best_cy = ry / dd; }
            }
            if (wall) break;
        }
    }
    out[idx++] = od_fly ? rl_feat::clampf(1.0f - min_dd / 2500.0f, 0.0f, 1.0f) : 0.0f;
    out[idx++] = od_fly ? rl_feat::clampf(float(min_dt) / 8.0f, 0.0f, 1.0f) : 1.0f;
    out[idx++] = best_cx;
    out[idx++] = best_cy;
    out[idx++] = will_hit_stay ? 1.0f : 0.0f;
    out[idx++] = will_hit_4 ? 1.0f : 0.0f;

    // 4. 9-direction 2-step safety evaluation (9 dims: +1 safe, 0 risky, -1 lethal pit/dart)
    for (int d = 0; d < 9; ++d) {
        dart::i64 sx = me.x, sy = me.y;
        dart::i64 svx = (dart::i64(rl_feat::DIR8_X[d]) * cf.run_v) / 1000;
        dart::i64 svy = (dart::i64(rl_feat::DIR8_Y[d]) * cf.run_v) / 1000;
        float score = 1.0f;
        for (int st = 1; st <= 2; ++st) {
            dart::move_body(M, cf.body_r, sx, sy, svx, svy);
            int c = dart::cell_of_point(cf, M, sx, sy, o.t + st);
            if (c == dart::C_PIT) { score = -1.0f; break; }
            dart::i64 f = dart::wave_fall_step(cf, M.wave(dart::cell_index(sx), dart::cell_index(sy)));
            if (f >= 0 && f - (o.t + st) <= 20) score = std::min(score, -0.3f);
            if (od_fly && st < dart_steps) {
                dart::i64 dx = dart_px[st] - sx, dy = dart_py[st] - sy;
                dart::i64 hr = cf.body_r + cf.dart_r + 120;
                if (dx * dx + dy * dy <= hr * hr) { score = -1.0f; break; }
            }
        }
        out[idx++] = score;
    }

    // 5. Tactical combat indicators (7 dims)
    bool clear4 = !dart::wall_between(M, me.x, me.y, px4, py4);
    out[idx++] = (md.st == dart::D_HAND && dist4 <= float(cf.slash_reach + 150) && clear4) ? 1.0f : 0.0f;
    out[idx++] = (md.st != dart::D_HAND && dist4 <= float(cf.kick_reach + 150) && clear4) ? 1.0f : 0.0f;
    out[idx++] = (opp_vis && od.st == dart::D_HAND && dist4 <= float(cf.slash_reach + 350) && clear4) ? 1.0f : 0.0f;
    out[idx++] = (opp_vis && opp.cd == 0 && dist4 <= float(cf.dash_v * cf.dash_t + cf.slash_reach) && clear4) ? 1.0f : 0.0f;
    out[idx++] = (md.st == dart::D_HAND && dist4 <= float(cf.range) && clear4) ? rl_feat::clampf(1.0f - dist4 / float(cf.range), 0.0f, 1.0f) : 0.0f;
    out[idx++] = (md.st == dart::D_GROUND && opp_vis && dart::ilen(md.x - px4, md.y - py4) < dart::ilen(md.x - me.x, md.y - me.y)) ? 1.0f : 0.0f;
    // Own flying dart proximity to enemy
    float my_d_threat = 0.0f;
    if (dart::dart_flying(md.st) && opp_vis) {
        float dd = float(dart::ilen(md.x - px4, md.y - py4));
        my_d_threat = rl_feat::clampf(1.0f - dd / 3000.0f, 0.0f, 1.0f);
    }
    out[idx++] = my_d_threat;

    // 6. Egocentric 7x7 local 2D terrain grid (48 dims, skipping center (0,0))
    int cgx = dart::cell_index(me.x), cgy = dart::cell_index(me.y);
    for (int dy = -3; dy <= 3; ++dy) {
        for (int dx = -3; dx <= 3; ++dx) {
            if (dx == 0 && dy == 0) continue;
            out[idx++] = cell_code(cf, M, cgx + dx, cgy + dy, o.t);
        }
    }
    // Total = 96 + 10 + 6 + 9 + 7 + 48 = 176
}

}  // namespace rl_feat_v2

namespace rl_weights {
constexpr int IN_DIM = 176;
constexpr int H1 = 256;
constexpr int H2 = 256;
constexpr int H3 = 128;
constexpr int OUT_DIM = 38;
constexpr int N_Q = 148224;
constexpr bool USE_SAFETY_GUARD = false;

static constexpr float OBS_MEAN[176] = {
    -0.00191622f, -0.002304122f, -0.005395634f, -0.02329088f, 0.2469216f, 0.01190601f, 0.02334846f, 0.06679434f, 0.3967565f, 0.02788677f,
    0.1319285f, 0.07061166f, 0.002825822f, 0.02102024f, 0.1285384f, 0.2470446f, 0.7470776f, -0.002283899f, -0.01369787f, 0.06959955f,
    0.0001083257f, 0.1337659f, 0.00820615f, 0.03983767f, 0.7043132f, 0.09193647f, 0.06950589f, 0.1103617f, 0.02102024f, 0.002862518f,
    0.006377775f, 0.005253603f, 0.01485375f, 0.01303865f, 0.1303502f, 0.001287514f, -0.001673631f, 0.07090957f, 0.9318417f, 1.0f,
    0.01725345f, -0.004278208f, 0.01636049f, -0.001505227f, 0.8919603f, -0.003233735f, -0.002013178f, 0.7670993f, 0.01588054f, 0.1003106f,
    0.03400956f, 0.002889513f, 0.01165211f, 0.07260788f, 0.07316782f, -0.002806789f, -0.003649534f, 0.3736107f, 0.8687338f, 0.9327465f,
    0.8687338f, 0.03564152f, 0.02437828f, 0.06795229f, 0.003294175f, 0.03201825f, -0.007614702f, 0.03066541f, -0.004294109f, 0.8065773f,
    -0.002369556f, -0.001832839f, 0.09430282f, 0.04868234f, 0.05472401f, 0.05139805f, 0.119822f, 0.0487924f, 0.04653791f, 0.04727325f,
    0.1551499f, 0.1843468f, 0.1179957f, 0.2167739f, 0.1913418f, 0.2233974f, 0.09980657f, 0.1829448f, 0.08674304f, 0.02506595f,
    0.0327994f, 0.6184632f, 0.01624296f, 0.9817876f, 0.0004836396f, -0.003298996f, 0.01717399f, -0.005133232f, 0.01631486f, -0.002835325f,
    0.8871428f, 0.01700471f, -0.005943681f, 0.8832179f, 0.3419268f, 0.3501155f, 0.01575011f, 0.9672824f, 0.002025706f, -0.004993195f,
    0.008923618f, 0.002774518f, 0.9679912f, 0.9301968f, 0.929169f, 0.9376554f, 0.9255023f, 0.9244892f, 0.9265399f, 0.9408363f,
    0.9288751f, 0.0008100464f, 0.004457031f, 0.001277533f, 0.02802809f, 0.02802239f, 0.02389898f, 0.01629216f, -0.4061789f, -0.2583475f,
    -0.111703f, -0.04477368f, -0.08688539f, -0.1679154f, -0.2563351f, -0.3350069f, -0.1902004f, -0.08098936f, -0.01836955f, -0.0583753f,
    -0.1249502f, -0.199079f, -0.2776402f, -0.1505657f, -0.07000756f, -0.01246477f, -0.0502866f, -0.09749684f, -0.1569311f, -0.2489308f,
    -0.125468f, -0.06656653f, -0.05461822f, -0.09476973f, -0.1353457f, -0.2746444f, -0.1357364f, -0.07390562f, -0.03312255f, -0.0733954f,
    -0.112388f, -0.1600454f, -0.3178162f, -0.1675544f, -0.09304274f, -0.05891678f, -0.1035107f, -0.147116f, -0.2113819f, -0.3662429f,
    -0.2161915f, -0.1288909f, -0.09039873f, -0.1421847f, -0.1966568f, -0.2884472f,
};
static constexpr float OBS_INV_STD[176] = {
    9.54534f, 12.46881f, 1.264539f, 1.63506f, 2.318999f, 9.219718f, 6.622182f, 4.005362f, 2.044058f, 6.073552f,
    2.954983f, 3.903581f, 18.83829f, 6.970994f, 8.235032f, 3.129399f, 5.11849f, 1.453316f, 1.977802f, 3.929765f,
    96.08105f, 9.094938f, 30.21754f, 5.113058f, 2.191315f, 3.460978f, 3.932185f, 3.191473f, 6.970994f, 18.7175f,
    3.976481f, 7.452212f, 2.224845f, 3.503835f, 3.944816f, 3.211514f, 6.387514f, 5.007983f, 3.968015f, 9988.472f,
    1.118765f, 3.464912f, 1.044021f, 3.487332f, 5.618213f, 7.654223f, 8.42639f, 2.365867f, 7.999145f, 3.328745f,
    5.51713f, 18.63013f, 9.318434f, 4.999804f, 4.817893f, 3.122561f, 4.582078f, 2.067167f, 2.96131f, 3.992679f,
    2.96131f, 5.393914f, 6.484258f, 3.973593f, 17.45191f, 1.180639f, 3.64092f, 1.089051f, 3.359752f, 3.286025f,
    4.545774f, 8.007211f, 3.741397f, 5.717945f, 5.227357f, 5.496424f, 3.299459f, 5.642828f, 5.73636f, 5.781561f,
    2.908424f, 2.696762f, 3.33759f, 2.522433f, 2.650953f, 2.492774f, 3.618485f, 2.704779f, 4.227206f, 1.03623f,
    3.864966f, 6.665841f, 9.551229f, 8.510151f, 11.71445f, 6.527568f, 1.126028f, 3.430148f, 1.047467f, 3.36629f,
    5.514513f, 1.134312f, 3.308676f, 5.417154f, 2.108158f, 2.096442f, 10.01828f, 6.448126f, 5.177441f, 6.204279f,
    10.63349f, 19.01117f, 4.687997f, 3.011069f, 3.012218f, 3.217147f, 2.919158f, 2.875928f, 2.940391f, 3.28632f,
    3.000042f, 35.14948f, 15.0123f, 27.99562f, 6.058672f, 11.91599f, 6.547346f, 11.16942f, 2.038922f, 2.26463f,
    2.489626f, 2.606582f, 2.439699f, 2.278528f, 2.056906f, 2.154429f, 2.556805f, 2.908682f, 3.152437f, 2.873941f,
    2.560952f, 2.235708f, 2.273015f, 2.922804f, 3.433558f, 3.937349f, 3.438322f, 2.911164f, 2.452683f, 2.332821f,
    3.122124f, 3.718272f, 3.867525f, 3.244922f, 2.646787f, 2.252256f, 2.930574f, 3.476042f, 4.089257f, 3.742987f,
    3.18808f, 2.64414f, 2.143606f, 2.617368f, 3.058451f, 3.439755f, 3.275086f, 2.900808f, 2.455424f, 2.060664f,
    2.305881f, 2.596448f, 2.836572f, 2.775427f, 2.544215f, 2.199701f,
};
static constexpr float S1[256] = {
    0.005260343f, 0.004102587f, 0.003681565f, 0.004849047f, 0.002511091f, 0.002805284f, 0.004626219f, 0.003834601f, 0.003881953f, 0.002994162f,
    0.005799079f, 0.003294525f, 0.003807459f, 0.003694526f, 0.002180456f, 0.002571155f, 0.003408662f, 0.003478529f, 0.002209325f, 0.002908832f,
    0.002335613f, 0.003805957f, 0.004501272f, 0.003558137f, 0.003571716f, 0.002466429f, 0.004634605f, 0.00287566f, 0.003326323f, 0.004705508f,
    0.003081656f, 0.004362379f, 0.003908413f, 0.002710448f, 0.002450408f, 0.004888278f, 0.001947779f, 0.003106711f, 0.002526161f, 0.003317229f,
    0.00344893f, 0.002911117f, 0.002083099f, 0.00322333f, 0.002824122f, 0.002607585f, 0.00253204f, 0.00360391f, 0.003600983f, 0.002742945f,
    0.003526449f, 0.002659888f, 0.002729051f, 0.003110027f, 0.003687899f, 0.003822432f, 0.002901478f, 0.003663553f, 0.003396014f, 0.003396401f,
    0.003414716f, 0.006094584f, 0.004142622f, 0.003577796f, 0.003052968f, 0.003689648f, 0.003005303f, 0.003744822f, 0.003822558f, 0.004793144f,
    0.003891296f, 0.002819803f, 0.003321716f, 0.004497746f, 0.002870479f, 0.002610146f, 0.003039483f, 0.002625424f, 0.002990687f, 0.003136569f,
    0.003458865f, 0.003235135f, 0.003552882f, 0.004736087f, 0.00381226f, 0.004543995f, 0.003464363f, 0.002593409f, 0.003183733f, 0.004068056f,
    0.00357038f, 0.004694048f, 0.002936626f, 0.003327319f, 0.002810078f, 0.002376595f, 0.003817341f, 0.002706505f, 0.003562271f, 0.003238482f,
    0.003266625f, 0.003006183f, 0.003488512f, 0.003000332f, 0.003669329f, 0.00366539f, 0.002873129f, 0.00279818f, 0.003447132f, 0.003503524f,
    0.004814426f, 0.003325025f, 0.002762635f, 0.002569816f, 0.003064315f, 0.004126064f, 0.004589215f, 0.002484568f, 0.003387862f, 0.003680786f,
    0.002537591f, 0.003713398f, 0.003305062f, 0.003621039f, 0.002689402f, 0.003239851f, 0.003678651f, 0.00229202f, 0.002944411f, 0.003012529f,
    0.002605338f, 0.003468131f, 0.004032555f, 0.002508603f, 0.003927019f, 0.004272616f, 0.005372888f, 0.002736766f, 0.003266154f, 0.003904775f,
    0.005490096f, 0.002989402f, 0.002773006f, 0.002520167f, 0.00370442f, 0.003219704f, 0.002883903f, 0.003153987f, 0.002966584f, 0.004029903f,
    0.002634576f, 0.005779973f, 0.002566718f, 0.002713993f, 0.003785952f, 0.002333739f, 0.003534946f, 0.002857989f, 0.002937428f, 0.003878741f,
    0.002881108f, 0.002304537f, 0.003998988f, 0.00288204f, 0.002801309f, 0.003564198f, 0.002466388f, 0.002400995f, 0.003586696f, 0.00289183f,
    0.003516986f, 0.003705285f, 0.003590437f, 0.003199509f, 0.004451517f, 0.003426651f, 0.003504168f, 0.002576516f, 0.003062977f, 0.002232081f,
    0.005104792f, 0.005054076f, 0.003118611f, 0.003235716f, 0.003045515f, 0.004736016f, 0.003431329f, 0.00263586f, 0.002468777f, 0.004973832f,
    0.002693574f, 0.003717032f, 0.003604957f, 0.002498259f, 0.004157842f, 0.003516161f, 0.004971044f, 0.00334272f, 0.002882454f, 0.003998314f,
    0.003298966f, 0.003367938f, 0.002089919f, 0.003611221f, 0.002773493f, 0.002967862f, 0.005519164f, 0.003730026f, 0.002970376f, 0.003514273f,
    0.002827272f, 0.00251594f, 0.002267112f, 0.002443746f, 0.005428486f, 0.003787642f, 0.004107681f, 0.005360151f, 0.002648862f, 0.003622537f,
    0.002930739f, 0.003161067f, 0.003038935f, 0.003058169f, 0.003038015f, 0.002621356f, 0.002377614f, 0.003907816f, 0.003200751f, 0.005711532f,
    0.003595065f, 0.002261154f, 0.00423468f, 0.004083876f, 0.004712093f, 0.002755147f, 0.003808869f, 0.00398491f, 0.003502652f, 0.002406745f,
    0.003860764f, 0.005084935f, 0.004479646f, 0.002852293f, 0.00315523f, 0.002586723f, 0.002144536f, 0.003159062f, 0.003045938f, 0.002139247f,
    0.00311205f, 0.003269451f, 0.003110078f, 0.002607125f, 0.002764122f, 0.004011362f,
};
static constexpr float B1[256] = {
    0.3462398f, 0.2531924f, -0.01152259f, -0.2529482f, 0.2325646f, 0.01892099f, 0.4369578f, 0.3551666f, 0.09564411f, 0.0167037f,
    0.0515931f, -0.2803616f, -0.1479639f, 0.01231069f, -0.05587813f, 0.2986058f, -0.3137614f, 0.0627349f, -0.4759094f, -0.5078352f,
    -0.07380254f, 0.09244712f, -0.1397579f, -0.4374815f, 0.3681012f, -0.1834122f, -0.03376324f, 0.143898f, -0.06081555f, 0.2143445f,
    0.0741468f, 0.2025796f, -0.2890094f, -0.02247442f, 0.204158f, 0.4142455f, -0.6315106f, -0.3244376f, 0.07972469f, 0.06178711f,
    -0.5030966f, 0.3169729f, -0.00759668f, 0.2923917f, -0.03013428f, -0.09697094f, -0.2525036f, -0.1886833f, -0.04834356f, -0.3180709f,
    0.04876681f, -0.1151199f, -0.09299489f, -0.4359159f, -0.460641f, -0.04844328f, 0.2810887f, -0.0753585f, 0.01185618f, -0.1086343f,
    0.2257394f, 0.509517f, 0.2215554f, 0.2978159f, 0.004188909f, 0.1320206f, 0.1642159f, 0.1124947f, 0.02051665f, -0.1053432f,
    0.1821201f, -0.2813551f, -0.108745f, -0.08108204f, 0.1679827f, 0.315334f, 0.4198249f, 0.04435783f, -0.02985426f, -0.3114157f,
    -0.3414452f, -0.2224449f, 0.2002583f, 0.3206626f, 0.4861946f, 0.01474703f, 0.03449862f, 0.1743802f, 0.2459031f, 0.2149693f,
    -0.1295797f, 0.07817933f, 0.1983408f, -0.06503978f, 0.338731f, 0.006526551f, -0.3809748f, -0.1613892f, -0.1244798f, 0.07241307f,
    0.3199908f, -0.1390594f, 0.01526734f, 0.1812626f, 0.06416213f, 0.01876517f, -0.1053625f, 0.2551804f, 0.2986629f, -0.2487376f,
    -0.164168f, -0.01825323f, 0.2301506f, 0.07031278f, 0.1131704f, -0.2788454f, 0.3690558f, 0.0881755f, 0.003852872f, -0.4931279f,
    0.003185211f, -0.2745967f, 0.3282264f, -0.1479297f, -0.1007161f, -0.2548501f, -0.1470949f, 0.1584589f, 0.00770402f, 0.05622086f,
    -0.2967305f, -0.02373901f, -0.4340886f, -0.4657955f, -0.2581641f, 0.02159843f, -0.02709705f, 0.1767328f, 0.01754845f, -0.1461191f,
    0.1836908f, 0.4876739f, 0.1674339f, -0.06307649f, 0.6511185f, 0.1093185f, -0.2159627f, -0.1951209f, -0.09960472f, -0.3008757f,
    0.2139409f, -0.4407755f, -0.3153547f, 0.4461196f, 0.2372165f, -0.1562543f, -0.2710188f, 0.09805027f, -0.5625917f, 0.04204615f,
    -0.03847483f, 0.3395134f, 0.06234228f, 0.1685973f, -0.01233274f, -0.1193633f, 0.1770364f, 0.2808365f, 0.2420334f, -0.007034176f,
    0.05497535f, -0.09030715f, -0.01114787f, -0.2558045f, -0.3952221f, -0.4472612f, -0.3027018f, -0.1897743f, -0.221233f, 0.07033631f,
    -0.3928551f, 0.213487f, 0.01735123f, -0.02063168f, 0.1471477f, 0.4291992f, -0.1530324f, 0.03886395f, -0.1914846f, 0.04395189f,
    0.01200183f, 0.03871815f, 0.435861f, -0.04611236f, -0.3190791f, 0.03641605f, 0.03693535f, 0.05368252f, 0.07702931f, -0.1778642f,
    0.2844236f, -0.05778446f, -0.08201944f, 0.1990301f, 0.159223f, -0.007472329f, -0.4356659f, -0.1158114f, 0.2190998f, 0.08139787f,
    -0.4388755f, 0.173042f, 0.3960934f, 0.251809f, 0.2224529f, 0.5169533f, -0.03640915f, 0.04600467f, 0.1176104f, -0.1768583f,
    0.001103721f, -0.03100487f, -0.1857679f, 0.1041243f, -0.3107387f, -0.3576488f, 0.1533222f, -0.1850035f, 0.05916656f, -0.0693513f,
    0.2925792f, -0.297923f, 0.3442106f, 0.1938818f, -0.00747666f, 0.1745503f, 0.2467272f, 0.3770045f, -0.1275038f, -0.2308244f,
    -0.04471519f, 0.1633622f, 0.0741194f, 0.01802624f, -0.0535778f, 0.4546281f, -0.0003540284f, 0.2639473f, -0.08352601f, -0.005223436f,
    -0.1290106f, -0.1102448f, -0.2030293f, 0.1746715f, 0.182394f, 0.06143578f,
};
static constexpr float S2[256] = {
    0.002491906f, 0.002511757f, 0.002821627f, 0.002409471f, 0.003526525f, 0.002937188f, 0.002980699f, 0.003211944f, 0.002529551f, 0.00272117f,
    0.002953062f, 0.002497685f, 0.002932205f, 0.002463905f, 0.002588962f, 0.002519319f, 0.003046504f, 0.003594469f, 0.002311548f, 0.002525535f,
    0.002912188f, 0.002301678f, 0.002521065f, 0.002399121f, 0.002902187f, 0.002185592f, 0.002856439f, 0.003909211f, 0.002441113f, 0.002847086f,
    0.003006302f, 0.003373098f, 0.003882279f, 0.003533751f, 0.002769566f, 0.00245037f, 0.002859323f, 0.003443463f, 0.00286703f, 0.003408729f,
    0.002624886f, 0.002588002f, 0.002489296f, 0.003078329f, 0.002292886f, 0.002810814f, 0.003146844f, 0.002274839f, 0.002621924f, 0.002523771f,
    0.003154882f, 0.002647261f, 0.002609644f, 0.002592195f, 0.002510606f, 0.003016014f, 0.002795633f, 0.002511171f, 0.002514136f, 0.00237401f,
    0.00284648f, 0.002306358f, 0.002526868f, 0.002752818f, 0.002356352f, 0.002841603f, 0.002417662f, 0.002416619f, 0.002607806f, 0.00277004f,
    0.002471986f, 0.002859368f, 0.002402864f, 0.002837163f, 0.003472237f, 0.002955623f, 0.002567873f, 0.002638035f, 0.002591281f, 0.003005676f,
    0.003486911f, 0.003082376f, 0.002421372f, 0.00293028f, 0.002938676f, 0.002626922f, 0.002968457f, 0.002743857f, 0.002720341f, 0.003122746f,
    0.002649107f, 0.002205627f, 0.002896839f, 0.002702928f, 0.002102233f, 0.002303495f, 0.002902292f, 0.002931496f, 0.002499696f, 0.002678908f,
    0.002822689f, 0.00243179f, 0.003639472f, 0.002486312f, 0.002548374f, 0.002803581f, 0.003321367f, 0.002712975f, 0.002762552f, 0.002690541f,
    0.002702278f, 0.002195764f, 0.002386902f, 0.003639972f, 0.00285403f, 0.002930847f, 0.002673023f, 0.002322327f, 0.002618832f, 0.002819043f,
    0.002567878f, 0.00262691f, 0.00274991f, 0.002683527f, 0.002403058f, 0.003692962f, 0.002359906f, 0.002899825f, 0.002750602f, 0.003008745f,
    0.002303688f, 0.003202003f, 0.002403269f, 0.002772687f, 0.002833647f, 0.003064759f, 0.002708136f, 0.002570614f, 0.002556673f, 0.002191177f,
    0.002509335f, 0.002848597f, 0.002553102f, 0.002827029f, 0.002642399f, 0.002537714f, 0.002558488f, 0.002569074f, 0.002573793f, 0.002764571f,
    0.0027552f, 0.002445107f, 0.002476069f, 0.002342606f, 0.004140876f, 0.002597093f, 0.002429584f, 0.002737924f, 0.002812477f, 0.002544385f,
    0.002522068f, 0.002753231f, 0.00239834f, 0.002576203f, 0.002902888f, 0.003059281f, 0.002433381f, 0.002788286f, 0.002503062f, 0.002647263f,
    0.003295121f, 0.002693445f, 0.002953499f, 0.002524569f, 0.003032889f, 0.002712379f, 0.002208123f, 0.002920776f, 0.002826345f, 0.002430902f,
    0.002699928f, 0.003135254f, 0.002577746f, 0.002719244f, 0.002454909f, 0.002767135f, 0.002763438f, 0.003101024f, 0.002560887f, 0.00236445f,
    0.002763434f, 0.002896541f, 0.002424717f, 0.002401976f, 0.002474811f, 0.003167338f, 0.002775482f, 0.003337186f, 0.003037897f, 0.002599609f,
    0.002678001f, 0.002804949f, 0.003112828f, 0.003630646f, 0.003319138f, 0.00303445f, 0.002969896f, 0.002192184f, 0.002426193f, 0.003476972f,
    0.003021829f, 0.002182795f, 0.002378028f, 0.002842275f, 0.00279824f, 0.002485543f, 0.003233004f, 0.00284836f, 0.002152788f, 0.002617593f,
    0.002709277f, 0.002529458f, 0.002549116f, 0.003308381f, 0.002637429f, 0.002861631f, 0.002482386f, 0.002308723f, 0.002600288f, 0.0033468f,
    0.003332591f, 0.003635381f, 0.002861336f, 0.002914543f, 0.002980965f, 0.003192449f, 0.002703883f, 0.002680907f, 0.002464252f, 0.003222042f,
    0.002292366f, 0.002383243f, 0.002879699f, 0.002898686f, 0.003613403f, 0.003532107f, 0.002291042f, 0.002732309f, 0.002584736f, 0.00314898f,
    0.002777495f, 0.002608322f, 0.002623681f, 0.003092741f, 0.00219521f, 0.00294657f,
};
static constexpr float B2[256] = {
    0.2649519f, -0.1710855f, -0.2516131f, -0.2077349f, 0.0279975f, 0.1736283f, -0.1571996f, -0.1358117f, 0.3743857f, 0.3245433f,
    -0.06147746f, 0.0767271f, 0.1140573f, 0.0636437f, -0.4196718f, 0.09882323f, -0.2299761f, -0.1664508f, 0.2938796f, -0.3752215f,
    0.1323053f, -0.0549959f, 0.1213534f, 0.1447513f, -0.06833073f, -0.2129572f, -0.3452786f, -0.1458114f, 0.3041456f, 0.3943529f,
    -0.02503268f, -0.1594307f, 0.02518297f, -0.1559624f, 0.2117008f, 0.1426959f, 0.3941473f, 0.04961574f, -0.2198763f, 0.0159584f,
    -0.2139157f, 0.03610925f, 0.2880306f, -0.3779117f, 0.1623541f, 0.002832676f, -0.236878f, -0.2447194f, -0.1124668f, -0.1057545f,
    -0.07653609f, 0.1709631f, -0.01354541f, 0.09752169f, -0.1377148f, -0.1778205f, -0.1290966f, 0.2588746f, -0.2484966f, 0.3728839f,
    0.01945575f, 7.524026e-05f, -0.09899104f, -0.1469175f, -0.1160503f, -0.1759956f, 0.1052473f, -0.1311581f, -0.4135914f, -0.1860385f,
    0.1071357f, -0.02947923f, 0.1857891f, 0.01788002f, -0.09729582f, -0.3746185f, -0.4109628f, 0.3594101f, 0.4508925f, -0.186625f,
    0.009353191f, 0.06275889f, 0.1657745f, -0.2659413f, 0.0001515162f, -0.09041471f, 0.02014555f, 0.2063022f, 0.2706088f, -0.3048688f,
    0.2070277f, -0.03510854f, 0.2177123f, -0.2825096f, -0.2365605f, -0.1073258f, -0.0640943f, -0.2021047f, 0.237279f, 0.3207465f,
    0.08974089f, 0.1819688f, -0.1266229f, 0.1761345f, 0.2574581f, -0.2100479f, 0.3541461f, -0.1702951f, 0.1651401f, 0.1432429f,
    0.1398343f, -0.149099f, -0.2265358f, 0.1251782f, -0.06635632f, 0.07600264f, -0.06808641f, 0.06318514f, 0.2388994f, -0.05596517f,
    0.3875715f, 0.2474805f, -0.4875173f, 0.186226f, -0.03889196f, 0.02248385f, -0.1147798f, -0.1422347f, 0.3897912f, -0.004738015f,
    0.36863f, -0.4048749f, -0.1851329f, -0.1898349f, -0.06051486f, -0.3482167f, -0.07765048f, 0.2219164f, -0.02553929f, 0.2245109f,
    0.2613841f, 0.1026158f, 0.05873004f, 0.3685968f, -0.03056812f, 0.150234f, -0.06341201f, 0.2074619f, -0.4331594f, -0.1113295f,
    0.2362386f, -0.06890008f, 0.2174822f, 0.004567973f, -0.2434916f, 0.4851167f, 0.2093905f, 0.0932959f, 0.22196f, 0.290455f,
    -0.01292269f, 0.08612243f, -0.2819551f, 0.002426272f, -0.04777974f, -0.1992f, -0.2067241f, 0.1716524f, -0.1169416f, 0.1812232f,
    0.177584f, 0.1832202f, -0.1835f, -0.006424498f, -0.213596f, -0.02077359f, -0.4868889f, -0.3863856f, 0.2059142f, 0.04112236f,
    -0.2184244f, -0.4013724f, 0.2354195f, -0.2610603f, -0.3063199f, -0.171424f, 0.1585368f, 0.3109642f, -0.06028104f, 0.3764218f,
    -0.0960046f, -0.1868165f, 0.2140541f, 0.4162556f, 0.291763f, -0.2552141f, 0.08772726f, 0.05960069f, 0.0636633f, 0.1442005f,
    0.09674902f, 0.3225206f, -0.08897041f, 0.2094201f, 0.07200607f, -0.161524f, 0.2008757f, -0.3542471f, -0.0556219f, -0.1029489f,
    0.2918172f, -0.1303913f, 0.2917398f, -0.03149642f, -0.2136643f, -0.07507568f, -0.1939693f, 0.1676376f, -0.02176503f, 0.006049379f,
    -0.2362078f, -0.2115398f, -0.3472678f, -0.1599453f, -0.006053702f, 0.2226073f, 0.1354332f, -0.05762585f, -0.05666556f, -0.1476775f,
    0.09816878f, -0.4913896f, 0.2148834f, 0.2015727f, 0.1586046f, -0.2014587f, -0.3289218f, -0.12041f, 0.1861003f, -0.1470036f,
    0.1603531f, -0.3338759f, 0.03158437f, 0.09156619f, 0.07557967f, 0.2740925f, 0.1025433f, 0.3175877f, -0.09136754f, 0.1550827f,
    0.006388126f, -0.3602839f, -0.0008239808f, 0.2813889f, -0.1104478f, 0.1285314f,
};
static constexpr float S3[128] = {
    0.002843937f, 0.003642688f, 0.00273015f, 0.002770168f, 0.00237859f, 0.002697931f, 0.00246203f, 0.003112849f, 0.003871379f, 0.003178686f,
    0.003400422f, 0.003816511f, 0.002445654f, 0.002480011f, 0.003196327f, 0.002625487f, 0.003075166f, 0.002874079f, 0.003449541f, 0.002987369f,
    0.003740818f, 0.002430875f, 0.002705131f, 0.002890177f, 0.003090639f, 0.003115447f, 0.002489572f, 0.00308238f, 0.002944432f, 0.002718033f,
    0.00428172f, 0.003131928f, 0.00309637f, 0.002877815f, 0.004331885f, 0.002664442f, 0.002808474f, 0.002954002f, 0.003260972f, 0.002660488f,
    0.003091912f, 0.002598849f, 0.003619393f, 0.002881877f, 0.003414657f, 0.00275844f, 0.003151434f, 0.003355615f, 0.003317215f, 0.003442424f,
    0.002995676f, 0.003022354f, 0.002550292f, 0.002775654f, 0.003276797f, 0.003508335f, 0.002726823f, 0.003233459f, 0.002526976f, 0.003716638f,
    0.002986486f, 0.003799012f, 0.002944977f, 0.002837219f, 0.003159168f, 0.002811286f, 0.002825852f, 0.003658908f, 0.003045743f, 0.002699556f,
    0.00330714f, 0.002774356f, 0.003315664f, 0.003660398f, 0.002424682f, 0.002676468f, 0.003142421f, 0.002975823f, 0.002706857f, 0.002975967f,
    0.003493249f, 0.002891511f, 0.003295574f, 0.004098087f, 0.003248357f, 0.003698558f, 0.003311287f, 0.002665768f, 0.002878435f, 0.003390667f,
    0.003012998f, 0.002663283f, 0.003066713f, 0.002616953f, 0.002839979f, 0.002319672f, 0.002948149f, 0.002723711f, 0.002918992f, 0.002505453f,
    0.002550849f, 0.003246273f, 0.002785811f, 0.003150361f, 0.003553882f, 0.003023167f, 0.002868526f, 0.00297954f, 0.004259706f, 0.003133914f,
    0.002928076f, 0.00290996f, 0.003094244f, 0.002943018f, 0.003755993f, 0.003571825f, 0.002849407f, 0.002953532f, 0.00302472f, 0.002246686f,
    0.003135833f, 0.002479525f, 0.002843179f, 0.002700226f, 0.003962163f, 0.003814408f, 0.002708741f, 0.002536778f,
};
static constexpr float B3[128] = {
    -0.2836161f, -0.1149815f, -0.1120732f, -0.1983843f, -0.1345561f, 0.1489128f, 0.09574496f, 0.3540562f, -0.1035708f, 0.04973406f,
    0.1156174f, -0.02307964f, -0.2454493f, -0.1261839f, 0.06343708f, -0.04822244f, -0.02107694f, 0.008111207f, 0.301956f, 0.1900144f,
    0.1435896f, -0.01147052f, 0.03001114f, 0.04738119f, 0.2704941f, 0.05646646f, -0.1836671f, 0.1111283f, 0.2927164f, -0.2120218f,
    0.2408378f, 0.3406374f, -0.09052334f, -0.1412423f, 0.1390477f, -0.2195925f, 0.06682631f, -0.05300416f, -0.06594621f, 0.3392425f,
    0.2401813f, 0.09194285f, 0.4128243f, 0.04617111f, 0.3527049f, 0.1962974f, 0.0387688f, 0.1870116f, -0.2086162f, -0.1995578f,
    -0.3335313f, -0.1198984f, -0.319696f, -0.02621424f, -0.07662675f, 0.07230883f, 0.1287307f, -0.09600383f, -0.1019793f, 0.4018773f,
    0.1272855f, -0.2374317f, -0.04210569f, -0.2269228f, -0.1013849f, -0.1351012f, -0.09074296f, 0.2489541f, 0.301538f, 0.01235409f,
    0.2743689f, -0.1287744f, 0.05458635f, -0.09696883f, -0.06976902f, -0.2451606f, -0.157953f, -0.06450289f, -0.3411386f, -0.4028693f,
    -0.3494419f, 0.2015654f, -0.2040596f, -0.1276163f, -0.2414622f, 0.2199297f, 0.04966564f, -0.1057162f, 0.05929769f, -0.2834468f,
    -0.1212193f, -0.2506891f, 0.01200263f, 0.1379039f, -0.1174732f, 0.1738977f, 0.2082048f, 0.06044235f, 0.0229714f, 0.1541712f,
    -0.1213039f, 0.4053377f, 0.01046243f, 0.06231271f, -0.06354629f, 0.02899656f, 0.0483551f, 0.2825021f, -0.1992601f, -0.3186676f,
    -0.05593906f, -0.1452264f, 0.1120928f, 0.3515235f, 0.2402107f, 0.2645344f, 0.07172292f, 0.1399529f, 0.08190499f, -0.08524581f,
    0.2859051f, -0.1129523f, 0.06055816f, -0.07099639f, -0.2456576f, 0.1250378f, 0.2692117f, -0.1110769f,
};
static constexpr float S4[38] = {
    0.003041076f, 0.003313882f, 0.003040239f, 0.00297589f, 0.004064931f, 0.003547616f, 0.003459713f, 0.003505963f, 0.00320624f, 0.003165415f,
    0.004513554f, 0.003488163f, 0.004370046f, 0.003379778f, 0.002181486f, 0.002614205f, 0.002179544f, 0.002137097f, 0.002888407f, 0.002576381f,
    0.002110166f, 0.001725821f, 0.001971396f, 0.002232539f, 0.002256329f, 0.002511787f, 0.002292014f, 0.002376053f, 0.00199751f, 0.002085196f,
    0.002667107f, 0.002188918f, 0.003248255f, 0.002181857f, 0.002779207f, 0.002376277f, 0.00209961f, 0.002328212f,
};
static constexpr float B4[38] = {
    0.1546967f, -0.07781772f, -0.08311687f, -0.143494f, -0.02540404f, -0.006569069f, 0.08469708f, 0.08859658f, -0.02309979f, 0.06478622f,
    -0.1957554f, -0.008809193f, -0.06125246f, 0.1395699f, -0.2074774f, -0.2529055f, -0.1777806f, -0.2348582f, -0.4275704f, -0.201763f,
    -0.4231247f, -0.07954042f, -0.5582047f, -0.0006158707f, -0.3199835f, -0.1418081f, -0.1715141f, 0.04754582f, -0.2879729f, -0.277919f,
    0.2850347f, 0.08333569f, 0.2343146f, 0.1226729f, 0.224855f, 0.06331375f, -0.06178831f, -0.11173f,
};

static const char Q_B85[] =
    "{wx~}_74RR>iiA^^Y{-86blOw78L&b68``T+7Slo3fcAd@%sb(_VxcI6XpU5^b0fU`vo2n2M_A-4gT!b5)A<c`~d3*695+L?#$eQ4JZx?BN*oh1n~Cs1`+-R"
    "0u(771o$EI8yW)s1q=5M7!(x+HvcX?LK6-G{1Nj2`279_Da`gD_~r=*<RAtb0v-bR4-5l15C9wi`2a5r<@X@-5f%&j1oQ3y1?=bN@7VnZ03!hi3`hVewdEBj"
    "4aevK6CdkK@BrKb4EfO^1QZPk8V>#*9^?4k;TrlF=l>eq3<u)_0PHaHJLe9@uJQ{J0Oktw4eadz0U7}cBmeK-6AAbPK?M8n6@Ste9P1$R`4ijy3J2%>AnWa&"
    "8~_F4-2)c*^bP(C^&1));|ALD2?rtQ`UL+A5Bw7i@dpn4^#Td(2KyBG5dR+z3I6!q{0j#c5fIth_5>R14gCfV-&E7@6V(+x*uT0A|K<MVAVuKov41Zfy2a^8"
    "DIYx(F-`LWEAs#L^e#K_GudkR;}QZ0?icmG67v-p0SM~~{|ER${{z|#1n~g%_A37I?*h~b5cwDg5a#sgA^kN2<P||F{`&C(4;}{({1YVZ3Iqxe?G)nJ4FN6q"
    "6d@i47xxJG-3t!={|WBT?F9(w_Y?B<2onbU2>$Kw^Z)ba`1|Jq0~Q$y{O}gP(DCI1%K+z;9e)x=X;Kdw?GYXf;{q>q-0T`GTLlgr4kiTx1`y)}?(-QN{0smU"
    "_}&fm3;Xc{^8^6s82upY0{9O6;{g%;{s<1}_WA_~0QdRx@(uj`@#y#71pxp077_y)>@MW&2KM6p@DCE^^z{S`2>A2|0uJr{<LMCk8X5oq4fO>51Na6D_7fEj"
    ";t~w(5)ttE`2_7D`}O4f8Uq9V`UwyP-X8fU5DyIXKrsN>!3x!TaTCTQ4CLj3*&*NY2`=_PEjPdi_xThXHuKQl{PO0;Cpzc1{w(<0{Sd{c^eYYu+7i|G&l|w_"
    "*!dUt>H|On^Xul&=;tHk)$0@W+xZgCB<UU=8OdDf0SN}^r~2M*<0tz5|0}XP02mk2@XgQf@U*462GABG#>@fV*4F$wIo#v~A0q@Q5#jzE5BvTE@2mz0_T3Z!"
    "*5&XD=<y@y{|yBO_~1152Jiy{5Bm7~2)p120^$?;GtfWa_0#eU6zv|a`u`{ksO2jC3hEZyD_cH6fl1ZU6=15U*$x2t`Xeg~{^1oH872}5>*E>09O?SZ)Z*?H"
    "?Dysv@e%nF?kzkh)lbSpBMSW@(&Poh^Z5ZB9aucv^7h>46)-Ie^W-ug3Frp`Ht!J&6y?G!D((~#_W>O-(Ax$m>dO8Q`3@Hb0~I<06z>Bc)BN!C?)u>K>;)Af"
    "^Y{Sx?C9ns7Y+GB?(Tmn2Lc8Q<qz~BGVb^f+ZF8O?+U5);Rg2_9pUH+0Vo>>_5}S9^aAS;673K4><0c83mNn21^V#}4F3e^6cX|U4)6;6?*0%M_4)_v5BCA}"
    "1J>^U5(Ehj@b2FH>iY@(5cd4~0|5UH_znZ?^Z(%c_Z9aE)c*_v689So1Qg{g`XC7L_W=wE`~mtG_!c1g_x||v*VX_O3kK-y2LS#)0P6+%OACJu)|<N>3J@V2"
    "8Pr-0JTnC9CI|c0@&E)X6b0lUw)_$tB;_6c`}_9%{uBZJ9wGW4_Z02~`QZBN{rKK86*C|L_wyL#^yA(89sd3N00!&(`xERA>G%lW9`H0W>f6ft0Sx&8`zj#~"
    "x%La}3<DDl0sRZ~__z@W3nKc};{p5$?fvoy|Nal{0UrSC`RNEM@c-`u&g%yq5eyy>^ZXAb?+@?_?IZ`*6a?!M<^AME@s}wB7`4mr<0cF!<q0DV^z`ibyZz=G"
    "`7hx(6BPjb$@>TV=?" "?ts^7hUZ3k>!2>dy}#Cf(}Q?%)OU1m_R?@&_0Y;`;v$2k7bq?GFS7?(Gis{tOHc=-eCe+3)=R<NG1?@FWU>{0I{N^y(Y=`w|Dr_DjD7"
    "1PcQC`5Fro_6zdr_SY93@8|a*7z+Ft3CqI~E*a+@5%et&?%(_s10m=E>+=}`3=G@{`}H2i&h+g^tYeQ1?%(eRA?VKlAq?H(I2qpmBbF=Y?d=8@2?p-(@8bO*"
    "!2k^M9PSqz5d9M|@=iGD7X3vC8uIWG5b_QA>JHNJ5D)|r`4!;=?F|b55#kX{=_n*B1@bT3`5ihR^*nzr+ym?O2N3u*H6O=5BOMgt4hjM?HUakh@c{7&>K^_5"
    "A>--Z9s1)4;PV*%?&t>b8~Wnf`0LpS>&W%@4)6ia@csVz6wwOt*$E@%4HfnX{|5XC{@no+1oi>x4S@;m>-_ZU3;+TO?fMe`1>3I%4i6Cp9rxw?4(k8%4dw6^"
    "`u_pj_Wv5-^9JSd`~m#@_VNJ?>h=f<`6BP(4h9qh>-zuV^6~-(?fmiq?DPiv3I_8A@y!Vh{y{DP`~43I1{4ei`V0>j8vOYR3;pB(01*KI1O@u}^AY^?1OWE|"
    "2>Jg91@`X$0v`hN4Ehx25#bgu`U?K=67Uo97=g#51M1XS{3#g|3;W|gxwGvU@A@X-+|S$K74ibu0{%7v6b}p?*$E;31;q#%`xW-K4DB2hRT~uu>H{eC$qM)-"
    "^a=Y3-Yf?t|0WI){}Cc7^Zz07@g@i4nxqWr1Sk>!90=g=?YadA_W2J#3hNvx0PqbE1P=)x)Fb-Z5*g?t;OFx3+V$tj^9k(;@A>Zi3jWwI$>_!h_vr&A2K5r$"
    "4>%9+-24_wpH?a#FJ9E@2IvqB2`uLyC++V2fBEJK3gh(w^$zRK3K|_E2m19A8Ta?$+5+_)@9g|9%lGau{1N*5@fQT-?dcQm1t1*z>;C~974GiqF8<d86blmf"
    "JMRPp|N7-JF9;*{3FI~g)b!O13KIC@3gAv4<LTfc3IpyJ0SWgj8W!{X7X=gS1o{Bx3Kbgu>je%31Qq@Q`r701_Z9^6`O(Yl2@K!`4gu;L2IK?%6#2yO@74AQ"
    "A*6r*6u2Jn4yf?(?;7+W?BDsX2@(nKALs!bJ75Xh?fBa61mqhZBMA>C4crMD0v_=sB>*4>F$@V03F-U^=nnW90}%Ws@D&XRqYeo7*X|<^2ix)P+X&SA@&pmf"
    "AM5QB4HDt${`<@R_0Q|iBoYhw>f7@C92^t@{O$St_8kQA<P<9N?hyPy_W~5+^$QOL^$p+?`x6Qc0T%h~7jFvj1imYuk=k@y+5O@jMIAM<k<h`W4!1JEP1x2W"
    "fi%~f(<CDA)F%KEBpRLo3naAx2>t<1N(j;&3&{*K)aL}{3S>+96g>nI1`RnUHrV@cA}iI)j3?g$RYVI5+c*U82+zjS{PQ3?8yaP~Ju@in`5oQ3=<CxX3IhA-"
    "4O-j}5I-mM2>R(d4k_NH57*-c@6h_pWEK(*;OzhR`SB>U_bM0I=GplZB^U4y2_OCqM@;_IzyCQZ>i8>GErmg){sJ%?@AMVp_Xsu~Ef^g3f#K2uKIr}j1O^xq"
    "#Ssx65Z(ppBQ)&>=OX~;5*rR6FZLMd0qMRG-u&zM2Mw~c`71Ey<uK=`3(xi6PY3P~^&%G*?" "?C_&_#-m3;sGHSDf|Tr(l-6>5){=Y)d9)v#IXFPBJS6`{N&{B"
    "@DBtYH}wt+1qSp2?)48MC<gcz7ZV8n<t;Jt=@0e=`~BS-8GrXPCnoCbHsU`AA}(3<9ZVSb;W6L#$@bgX{W%Ku{S6N!-sJiZ;QrYF{2cYH@CXwG?+EG$2MX#K"
    "^As2fAL-`YBoqn@2mkRT9Q^YS6!`4#G4a<c3=8r21RN9;>7dy+`TXkJ4FLxJ@&Om}2oMb{6h<ue4cOod1mXPT69+a22KW#5;~WU}>$L##0rM02)XWD880Ep~"
    "{}~(l_~-~Q0|NWu_Yob=9S+^_6M^;cz6SXm^C8*}A1E9B?KAf83HIqABLN--46Q%z*Y^bv?i48R@(%9j8wvRdBl8pe3OXnb&hY#C2LuA+3G*1;GTQ70C;z<w"
    "B^LSg0x<do@9h+5-y8q{>)Rpy_Wt7s5hD8N^ZbVKO!MvP1!NdN@&EVqAEE;C=<4<T3-s3h0v68W;sXHT`S$(h$KC4$1PSE>^YrEy73(Q13s?*hCKV+L03;my"
    "EDiz1^BoU1)jCxKqu7K97R~P5rMU0c_atsU_6;Ev6#P}i)x2u&5gF(8J5Ssv@SQy)1t`d?1PR;82|d^X=QkaHLFXt2!o=VZTkre__6!j<`sCQYSs3oh*5t!d"
    "Ec*e@B;4K&6;Jhc%=-CD9QN@F8t)da5G?i4uRECg9WDtL+u<P(C+gk^6ZHcp+2QT)@4*FB3_8l}CIsOd6x|*A-yR4J?;<(u_Sf$hDFPDZuF2#YMB@Q32_)X;"
    "%fYx{5i~0Y{y_>A1pEF9Bl>?DHzf=X>?%m+DES|`4<-Q(6!sbK2Ib@Z@p<+P;?oM`>+u2w3i=1}4iOa83=|Uf2kQ+ES27c)O!&0d9`#54{3ZBW93d1K0Pk4N"
    "Ckq5E{|-?N{xae07&QJU5)|?iAl?Zz?EEMj{1pof;xQK<3iJvT`tR@U_53IA2;?{c7b6!d`3=_g778R4D(=hb%;|qybUCckM%V+RUNrUU#q81F^3l5o*6iHS"
    "Tl=`S5+?{Hwm%8>@dWnhTKz~fs|^4H+!_Mw0s+>{G%5)52GNWU<opp6<|#1r3lPNG@I(Rq9`)Wt-1hPF^#bPi5DhT+{1*5O;}G=ehTIMD^`P?X9=A3yP4eOv"
    "R0J~I0qqA7{lN$24bt-__TU*M+s6e5<o5RFD*g($7w6AKW;W^`3(`$mLj~9y>gW6Y>r5N>`wfBkI7_tf0}H+8@7&=)sZA~HR}dEx5*SPz6haH${SgoW_80io"
    "F&OhL7~viY2d@12^W-N5EDAXG^8F3`=KLw^5B>}P2Lb;F?%VhQ5fKT#<o5dcAvhfj5bq2tuHGmt0t_1V7Vqy580G~m>;n86F&^<K)erUf1Ns*9{OslH^E43%"
    "_6!L97ZKqF01P4<0R9Z_^!^9?`xO8P4gBuk2K4<1*u(+rfm6vtT<RSE|J5u05HdIb5YYDO`34O6<rDnz2>ll56a@YD_woPz_5}|A6D}O=4e;m&_AL7W;QQwg"
    "*9P$D?F$PC{}2lN3-ki``4I~h-VqHO*a7h&^8pt7`U>Fy7Z(c+85RET<_`K8+6E61^!o|}2_EMe8}<bP{rL&<|M>0T5egR(9PQ`<^5+Nu{rBtW1OW8&90dXR"
    "0PNxn_3!x+`3VOA{NfJ|*WwujH1{U_=<NIf`eoJ5PSN7(4+t9Z#TY3aZ4U7IMN>Qo<1`E14h1Xo2KN=~@ge2n1QXv7^V<R<+78PO@(us!5&a?n{ngwE88H77"
    "7x3=A2n!4AJ?}LOJm>~I@#6UQ|MvA21>_v*92EX3f%X;)_#*J?>I>i0_x}L<3Kb&o^als}@d@4X9Mb0N{rvF%2@m4)`wQ_I>Gb9Y66o^vIp_ux?(G&C1p(#z"
    "`_cgtJpKWs==$mkl!5kB1?l4BfgIuJ{UG}kg%0w}*#0IZ?(hb{?iM5?EeJy)<NFN<726i`0!s!P0uvVU^Ar{>{pl9?{t5a0@(BMF_t_TpHWB&sI0f!D@$3*3"
    "Bl`*6;qvj)Fje{v{2bu%5c2!!0SzSI|Gr2F><0Nh{tprL^yuXH0|y8J9pdTX3k2^S^!@<y@eu*~0u==C{U0X=<n#yl<qGNZ1PAHj3p@J(o!4eLLh~Xd>!7Ft"
    "5wl7gQN=sk`S`RsyCdlg_EEIK`0NS}Jv1sj1P=Hu2?F>L`R_R9)bk<%z3lQrfk!3!=M@DG_y-iW+SM=8#W5$ywD8;=>>Tjd_5AekX$t}VAX5Wp5GEAd7#88@"
    "`WW=j^&$!o>FFH-Bn!<yzya#@|M}+U9qaBKv+@ue3i>+U<NC-L0QXtT@B$#(;V>o|(DKdc>gFT|@89_Y`{Mf)*Xjci{q{!!2`V`WCno{|0T1VY+6yKTGx_}*"
    "_~IPy9^Mia)C~Xx77Xk99>o9^9_sk&`~?H!=nn$Z3Gedh`v~R+;1US_<_HQ0`v&yZ2^a+f{09RT8{g+74+!7r`vCgz)#dyB_VVry)DZ_A>h=I8{24<F{{{~2"
    "^#%v-^!pa#=?xPg?)T>G?E3oz`v3wH`WEyYClnJ32qO0a{q6-I3l0wT@c|#&2G0fR703TQ27mSf%Gpu<_Si4j4bsUK+8Y}W2@ulq<t#5A?fVY|`|sqs1nVf{"
    ">HifL4gmt$2yqF$>@ctP0vZh)5AHS>4D{~c*yPE!`3M{I%O3(KnhV<f(Fq^M+TPjZ-uN2-{}~x2@$B*m6*UF)*xAw31ia@k3b*_d2_6am${*()|0@$BFU{=m"
    "{t7WM@7oXU+5hd<BL?Q&{N4lTB+vH``%xVc=;rhq7ts_kl-(yJUKoD}{d-0M0^QUX?g|qr-R#0nGw=5H8P^UD(+d_LQ2h_%=@|R!4&E0W5%k#q<J|Eq3h@2Z"
    "1|`M|0_G&?2nZeo2KWH=`VRWy_besz1|s?_865TOTDmJA{Z<VN%joC%6YBZ}@gEN5{SWyE2ng}j4BFH23@Hxe59kOf6CT+Q;uQHF?H%#T`R@cC_ZsQ$_UZx}"
    "{yY#S@Gckn>-!lK{{81B=?3-W3H|$j2k`ad#?rIp84n5o@A&uF74*IW>kakb@xRdE?cWXu>i!2dAL#%2-x1jyAp{f;`}Y{`{U`9`EBONQ=q?A_#tZ-x`1uI#"
    "+5H{+3jqZ02m0*z8}k70^ZY0cG4c)q3<UuN@(Bkd?;#Zz@B;Mm7VO~g#R>rGHt!Jj0QVLZ2KNyO1q%QO`u8ac0{R8?-Tn{f5A6jR4FCE22=(;#|L6c6`~V>V"
    "$?_Zn@B`Kz6%8WeA=g0p<Qo2-5eD_34))hv<oo^b9me?--jpEk2mSX23JOlNWzF&me<t7h>i!r31|-cF?*9kz!q@f|5C`E74;dix`{?)a_3!!lC)*G0EcYt)"
    ">>2Lo=KK)l>)!b_+xHak4jm*B9_0S%2<Yb+&I>Rc;pyu32mbox|M=S14=oPu-Rtcd3<$&}Ch;Qh@ci~5@ACNa3?Lo!HyQ~m(isdB3*P+*{3HA5_ahG7{2Uzy"
    "3Gp5L`_tkC?e`ND91#%E7edGx;~5p~{{0013=Q_=e<ANI0O$Mi3KanO@dXYO3F7nS4e$K*5fd^B_wNMv^(P+S3lsej5)}CZ>lyA8|LrLNB-iTz0vIR~9S<%G"
    "?Bm}C`tB0(1o;Es0qZvfHV6*)`}7V83GNNz*c}iD^4sU_{o>>M`SuL=`0)k34=VBp<_p^U-SXrL=i~tZ5%C8A208v9@&peV4J!H#_6zIf_2VJ^{t6omBMkEE"
    "E*kFF`2*zL9P1GC70dY^e-0rF@euq18vfxE8yPw5U=0cQ2l?SS2l5OJBMJWp3)J@!`RFzb^!^^t2K(;@?hN$p=?(VnBoi(V7cEsp!T0q5+wb=k1PB%=+9?bI"
    "2_WJD<q<~x?F0uD-XQe-@A>obCiMC7^7ka<BMt%c`tt}20`n0O2MiYX=L9C#+#32BKQ*ob%j_$@{2nIt1|~`?7r_$)6!snIy!9d04ki-b!@ubD<;eTU)YB6l"
    "01yw~+z!^x>(k}W@C4Bo_X}4L<QVSi8h`li^$^7{@B!}^5(6zyHvI`U8!aY2DZ?wi+PmlPyp-@M+N?OoBrEyXGY}&G@bmx(Jk$Ut;}z-W4EGr%_SJ;M0{glc"
    "2KM(G2)x}v{S>ti{|F2c!~yOw-Z2Z~4*4|g@F(jrwfo`YB@pro!T#wHOd=#Z!1~kW6uKS;6wu$z)d(y|FHEQZ9ZD9-8~aN*6Pn%L6&~#wHTm@v`1ZwE_zD7n"
    "F*vRjL=oN%9uDvm2Qdpd5bNmRGM^<(X)zMC6YC2G6A(Hu7%>(n)!8EM(d`fs1nTer_Tjw%+~c9Dz1{ja^brN`@7m?$0y)m{5dj4n3@Oj>BI3<13H%)30~qxV"
    "?Gq>Q74HT5A{P_?<@fZ*1vwQE>;n!J^W^3GFp%RO+ZQD0>-Yxl@9+}sfeYpY^yn`H1P~J${PEfAAO83D0WKu_{OdIUBMJTg0{S8K@&g3{3g_n&0s8gz?-1$}"
    "6$<qS76|DK1{M{?2;~?P4g>7f91IBF4GHoD-45RF`vDOQ6a5D266^ln81wW4=jZ$b1Lp-6=LiJ%_6zgu{{IgI6%qmq5f1qT<^2Nc=h*t}1{3$~3JmlR69@SO"
    "H(J&d{sP1|DN8y950?=g1huJw9^4qJ&E_h^(*H3&FsjEED)-@6<iY$N>is)oy*QrI&gjPe;Qa9E?B(F`4B{c%6XGY!{r?d80r&dS$lw?V?^Nn9E$^fq?fN$("
    "1i<X;CCXMv_b2`h4fQ8N1pgN6FftSbEX?pWAf+wy=MNR>84}?059{~Y-P0fg5z+VI&>BMo1oPwk2qz)(^$qFh96a$1Y#G-PupmP{^Bob}Ttxh|@6+hG{>JVR"
    "Q1Kb}2w(&hLgvop>*7D~GtSBH_fS{p`T{@V3pFzq`2q*`=?xp~D&p`t(-ZtC!1DhF?+_xv{{rXkB|z8&=j<U17yQ}*EdK1bJ|+0@|Ni*O2^-S*!~Cu~$hpVI"
    "F8>)G)!F6*8Gj*FBOwsm7ZLsp`uz<F^7!@z4Jj82>jUWU(h&kD{^Iio6zCZG_$27|75W|a{lnGv0Mh=i06+;6!-4$!eiH}h-Vgii&@AHZ^f?Ch{qEg39S{fh"
    "8Aycs`ArVf(dqdK0PaxqCEgJxK^OKB-aFIC#6<`Y0LfJ@LhkmwG#ED~9R~7W0qO=0J2NNl?E>R6_P#5>;Q$^V`tsxT86HLu);Qtp2H`gm;t~}H=nMbm{|E3*"
    "JR%6>G!o|__2LTN5B(<;5%SL+5&-E45GxMp9P8oV90()K1O(yx=lSO`81e*;4d4YD=J^W$xi}4f_U{H2|J4f?(=X$F`0eIa2PqHp{@xo`>i#DY)Zyv<${Rxz"
    "DeyZC2OA^|@Ch*R2m2ZhuiMQiAl396@c0Ee)e9jD;=u3y2NDVm`t9-Y4hr1$#@z2K4b=(u#_QrK{uTQFAQn3Z3iuBI^;<af{O<DsAr}S#2nHDQ2n!V601^Nb"
    "=NJz8C<puY2Kfya?g-=o7ZvFF=H3?*<P{kT`sUu~4D;+6!xaVgFYF}#65{AH<?I#-^A6G8DdOcQ3+@m21`($G7!&gj7W>WzT+IItAr1H|=>qr)7C{Qy3f&S5"
    "!}$9c1~S*={tE`-;r#%~=l%f$`4$TH_S5?U2^$L+;p_+jY47WQ2`Cjc7!M5P5Ap^t-~0dt*>(g|7~ty`9|zdz+U)=F_z4IS3=9MQ<Shv73jz)j=m+c#_4@@8"
    "83*Je3<DSL2@ogr0qo@>;}bV4>G~$7>}U|&%DsOXEaPPe673V>#}w4~{o>3l7&_?O3^NJM5<@NS=0~*b_R{&X<Odb{^9#WE68;nY=qUpO?;ifp)b#%h8}IP("
    ";O_Gi{T%K52NCl3^bipW3>{SIBhL`~)CSS-3+4{_<`?-N)C~jo6dxv&1Mc7S?coFuBl!pl_rn!1+4BJH{sJNZ{TT)9ECl=K&?m{+8zu(r>i6~bD*^7w%Ip{J"
    "RMqYxB?44xH#0ZqMgg!sywV0A+9I+}>DS@%6aZAV!0_7jA{@Z_u^1Ny==cm1`*Gl||K=l37%U9!uzMfk<#4tk<}$OdM5yQ?9u4pa0s^WE1pPH!3<%MtHuDfc"
    ")S*@X^j;DYMnmK1Cx7SjBG~8^{tWHTAr3z9mj@R77ev$Z?B@pr;vn|e^BO=I*9I{;`YZ(yB`WhC0m%c~>%%6}9r-&VDHh$w4Gh#D2;uMBLHY!N<^~ZC0XV}6"
    "FALewvfl6I`vd|%Tm>65?H3x_3Gkuz)&b`C>)`DT7vUe-F!C=S2kRNs3)2kc{2%J|?+@q{3<Dz_+UvXbA@2tF2N?_>)#Bdu3jP|-z2NZ?2i))k4+!Y$5dRG5"
    "`t$zeA`cYS0{s5&*!=nPCmJXB`11`x<IN)o(<>M3^8@!EF)0`rCe;8jDEizA@CQY?^bG{%>=pbN8V~yQh8O%2GX&c1&F@T35B<mOpx-n0`4QY{S=Zl4@A>{e"
    "C`;No^Y_yB3Jet0=SB(b*%RqF9Wm$b{y}Xf7VrJw?" "?9_22onV680yvULJ;l#3<oC-JMr}IVGYPA=`Z`u{~-GVUOD&nAQU3<4uL-|@#FpX6Ymcy4cF7n7Af@Z"
    "^8Neo^byx3=j!wk_W%147x3=b10U)082=>!_XQax>iQa85en}&I|4Td>j4Qb^ZDxUzXIRyK=;!8YZV8;3hC_-{oX*z{Q=t8AO0&N+S~K@-ro<{%+%8WoeTje"
    "EZ*wc**ydl2kjs4?zPAj70>!1+ob6u@GI;T0tE^O)ZQ)-$|K3-(-s`{!QT>rAR-Chm>@f{*v=vc>aXVZ<Lafw-u~wyJ>gDW2_7c=8fp<65E$q@{3=%!6bf${"
    "OEx<B1U&vTFa;nn?;Q&p8a)XCHL2YP9TNdB(9ziX;{zS47XAYpK-38f2M6Sk0`=|L7ySDe1`S&)ssrrt@u=Ai7p2o17Xmpc9=z=W%G&WH7|iA+@e@VL_VnK2"
    "obtu`BN`ahVC?qB<j}ha`y)09+V}|FE71uJ*ZUwK%^=FzSnv@g4o*1(Il>4S{gV(U8&YWc@9G<W{R!_T4$%+A7fj>@1{c`=BqakO_0+=rG$Zf^5!LNP1|Rn>"
    "0`&Rm;P~&~@F@T6)aoDy)AtSoyVUT1G2idYDB>gMFvM#f{vH_j{3{jf(*+m<KGM|e3C{r!%=rMs0Rk2c2=4Os+ynXk@ZS9l+5#C36!roD{O}hB@%{Pw^#kSM"
    "0tyxp9QxMe7vAnN;S3ul*xK<G1KGCh?7$2P@d+E#?h5Q1DEcr25ex(e*3q~1zXR|9?CALK66);r5b+N8_0Z@F@dMU1^#%g~$`$Y(2L;XjG2;Ow^TQ1*_3hah"
    "(;Mv-_<>F=HPQP`1q$0I+`iro?fxe*4mRWZCI{)vG4CEA^Ed+e*ge)74hkIl!|5;}2Fw5H0ruJ8CG+|Q0SW&2+6VRA=JWXz76IJu{pU&K4io<N-03a4-ZSGm"
    "2q5_t1rHav6Zar1>K6*!4-f|)^7q^i4eB!X*7^na9S#oZ|NImU?gZlu_c8kL0}31%{O0on-x&7q^wll*Dh|#B<`eez<0ume>d^A28~+dv_6X+Lf3VxW<^Ch)"
    "&+!u=xAWaI8=eCD;~fsJ#J~a}pSec*#}FOd4%+S7|Lz?P=lBxy4CMbP4fFT;1Mm^r$oMxL0^jEr94Pt*MI9pYGyC*6AkxoBSvlFy1LV2(5T^+F`^n7+1McG%"
    "2P^CO9tY$H*eYA}7%TXU`V1!#4C)5u>+w_x(g)rg;THB4+7{*f$u;H!{t+i5>dX+(5aiS8*ZU6u{MFzv;}90|7N+J=LF%>z(Lz}P7A!RG^AQ^i<P*0Le*wSu"
    "_weTb?I0E4&k6n@?vbwg|Ns5&1P&<t3MC)&^70S#>I5q!8~_l%A^|hi`soW1F$EJ5>et=|_wEGf`2PCx@B#@93k2XOBMSum?e_`;`TY+P9Qye4?=0F5+u^J("
    "_wN=M{rve4BK;xe@cR!882{ZBEbaap02c@u`T!K+4*3ZR*!t-N`WY$`{_O7XPXGb&DdoVsu;VyA?I}FX-=a7r>*4?&AKv)I-_QpoUa25b3;_oQ_1pn04hH`p"
    "2kYt-)ju`{`yUzK>=N}E{1o!v+YF}s$_DfG2=nRe2`Lm31^M$J^B&IDC@;4c<^S*TDgNvS6&k+@^y7hP$Qt$H3nnZi04eGVFYS``Aqnm~{POMf>HrQEMjsLz"
    "`s)I|3n#GE4go3;$kHSy81_0Y020XK=p+!v{PObG<OCYz3rY46)YZ{QE7blK?m6-5=<Ltt+#mzm(CN|-CV>s)<paPOBK<x!*c}Hc_to3@0PO?x7#|PYQ{b8W"
    "VBqL26BcCt0Z{Gg6(9m31ttIk84BO91@Yo5&hox8+Wrb4*aQ0U7YORXy9VAa2sYos@#zKtJee`*=eP9D6%*z10T1^f9s=G31XkhZ?h_X?2j>za5&t~l5!M6~"
    "2Mp};8t&}462RdI2@U-V1t1&?=F<Ge*bV9n9x%D<B`|UZB@oRO0S5yt@ggn|`=%TmDFn(D7Vtar><=FY+w~6(8};@j`wPz5`1;-u`U2<=E*IeM@fipt_XP(E"
    "0w(S3#T6I04>kKI_vGXNAK=gzBOL%EB<l?z@anv<%oz6g_uk_h6wiP1?B;&a74ilA0}v?eAmS1u2|dRl0Pf@+D+cbL0SZyp_wfPq^EM&-`0DHg9{K+C$IKr$"
    "4k7vWClf4|9^A{;@jm8SwyZ+J{rwab`}YdwB>5c{%hmiR^!54&*!lP#7U1g)3;X5!<PZAu8xiRP4D|x}NEsdp0|VCbD((~gAM7C*@dO4E1{e1o_5$he0q+D1"
    "AIb*@8utwm2>AW>?FkS402${21~3`$@P8EJ;2PKm6$k?P3giqA3K<W}5BvN1G93#E=P?Qh?*1(H_XHUO5cLZR{}KWG2lNW@Bj*FuB?=2OS*6_K^wQ_>{5Bcz"
    "91tb$>ND2!7vub>A^Hy4>AeN^%IyQ(CHv|J_#FD}7#8(Z@gMW|03^ft?*jb#fB698?-lj<0PyegApr#O{`3$a<_W$0`~&g&{R_?~{}0yk^A67Z|K;85=N8u3"
    "2JGno2>1II5a~lF`SJq-|JxfE3h(y(_WAka_3t70_TcdO5;Fzz`Sl9_B>D>&^aTg`0sr{>*Y)-MDKgpn@c-ujC+#iK=N0N891$iF2LlQQ9W)L2D&)`HGDFBk"
    "GtcD?_y%MZ5<BqF!|(11{XGjP1?mIr-TMJ}%^}t@e;pY`5WDXP`3?*h%Ife8={)f9{0ig@|Mc1o5w2J54Eg;k`!y)x=GS8+7WNqN;Qux64cF`y4C~_?%)!|5"
    "3)A-i^5YoY>>b3+-v6c-1P~wh``jM>@&H5A0|Qd)=kSi^#5pA4Cc+yI3Lf(573K~3>;xR?^bz+CBm=+T;|<*9?-CI|;PLPTGUxc^<uTR+{22WnA?e=$EE^Zl"
    "`13Iw^UXBy4<Y9a_5}>$&@KiJ=u9c`=lAygr~nNX{rLU!2GAk;2pRtl>;wM#{Ms88E9Te*5&+lb3If;_2=3D*E%eUy`51o_xbz|5{U7`Y9MuNU{V^g09sv0A"
    "2KD^@3KR?@?Fa(q&kqa$`v?r){P+b61tS~b1RVkV+SdH`3JW9p|Krll={o}1_1NDK@!<&rS~9|}QuFu6-!G{TF7!I`AN<N5?0>%n6&CK~8vyy@{kXJu(n#Ju"
    "<tqgo``}WH+8!GL?*;SQ3IF#U7xUonGWpmWAo)Ys4j>2V5f$DC?dBZ=G$1n%13e}o3G@)&3K7rl{Rr;~>kT8$BL)uR4C(0`75Ui>;TH1{6DSe^0}t~CAtdtc"
    "1ojLZ0uc-z_2T#17zzXs1K|nx%*FH%J<|ix@+JAU6lDwf2T0x!APL;_&jx?`8UY?b*eviB81MKa_W<KJ1m~vL`Wn#S1|SLZ8WH@;1_l5EL>U#|7bGMR{_7C_"
    "5E=C6@aOLQ<^sMT_yO4N?-n2l&K>&y>KWq$3jrna_44fp`W*}l2fNb>;O-9*3hFZV0tN*UEBpoh`1A}8{}}lf^V0<m><$qP`V{j1^!x<c9uny5-vAUF;1VSM"
    "6$Rn)$NIfM`#~%iQUl`8^T~nt#!|@@zVP!x%IW~y6YM|``tIrq@%RVd3-AsM^Ue+N3D)-A0NpJJBn0Kt2~P6=7AhF{4CNf><OBfq3Kl2k^8)|_%OwNr`w|85"
    "Aju05r~C`V_WmEu^9c6r0rwCR_XPtB^A9D~2m<u@(-$J#_a5i<8yg1G3h(d}>J!`d6!z!)3hVUg2K_Vt1{oL&8tdKa9|9B%{@(Ex7zq9O{{sjE83h6ts-3p`"
    "?&9I^1qSu~69^FefdmQ&^A8N(3+ol|3H|W?4+8)X{s0Wz`Ox+W0tWpV<_i7`0tf&G2^In4=KAgQ5&stL1PTEA2=5-|`vC?D>h}Et3+xO14e{&({Rjx__WuD0"
    "1`rYR=mH83{PP6@{1^xb{Q~0#_Xzn49`o|}67upK3HkgC0q!FG6a4_|0qgPb_XPO|1pfp75BLlQ?FR522_FmkHkRn$2kZ0#1cA@$9wZC{3lse){2?ULst5ce"
    "6(Jh(1q31cAn4{44$=_x3<E_=(+e%^^8ya}5fJ+8G!(}D3*xyI4B7_pBl`UJ`Vj^>{R-vw{1y2I1p@dP3kux?^d9K?4GseR`~WQL1RN0j{1N^O66+5e5G^Y8"
    "2kQGD5byyC`0Eb*0}THK1o8tD<}(Br76uLl1o#aj`U4d23jGlf8sq2z<P!S!59$2?4cX4p_tOOg84L{I12JRG^$YO#!4?MT-51^UIuXhQ9SQ*W3l9hii}DOJ"
    "BLwQ`^8W$}3Ly^!03h`nEaKhr2&U}%@DBVK=LQrD^Z@t<_7?E^GXDGX{RHdiB=s^Hrv&kV^y=vO0@?}d8}#-W^z#1L3$Fb94m}7R-rCOv_9*q_B>(OK3fdP1"
    "9Twyf7XR7<3>*$I6!7Zx_2vQQ2oxUd-ykFcDFqJg<r5<9?1bg=5Yk}jH9#ox03|^YybR78FzH4EN*4OjOgIl90?y^-C?NK_F8t5w?*RLm3m63g3mF*>6Z`h-"
    "?1BCO^85wx{rU$D2mtlt?g0+xI|K#<84bHf{}dh%<~Z8F`|1@h3+u|}A?G+2`2Ok;{q*nh0^`a0{16ES2>;#x{37PP+sOFs^!)4s7wQfp<`E0~+X*K1829bo"
    "1MvVH2@VP4-Rl?{F&gg3DG&Dv6$~fY?8FJ-t0VY4>E1a5&;{aw^8Y!v^}GP?>eh1*{OBR$5En1>6f`XN4)FRj9r_OnAPEsF0r9@;A1><N`}F<l82lgr?C1X^"
    "3jg2Y58%@i5);z|^y%#j7bfHg=<zQf`tj-|{qPp}`Pcmy`|bz${{$Re5Ft4E@!Brz_!Qvi`TOzs1ntun>gOBa-7hoP_z@!i*asL4=mhEI=lT)_?)v=@0s#H&"
    "<NYA<F#5XYqWUus{!Ibs9>gC5LdEhe&od;~Uql=z2@4?C9nU!$6aFkI0t~s-27lYP3;HZeLh0=`1Ns91PQ?Bc?+EZ8d<X{;zxxjd_bl+j*c1;h>?!jM5eM)S"
    "7$FoY1Rm-L7xBpV^V{<!Ao?Tb@Wt=u64~3?*&F!{-v<~&4jkpj_3jtvI2pFy1p^lB9u@K)DE9gA9OMWf`|;Qa84&LxD&io+`RCN@<1h2-Py`?b<-f-M-k2W}"
    "=>W+S;^X`2@ahyW#|#n*<{lXy4;dZu1q=58D@(I5=racm4G97H2}l`#808fN4B!g-{Tcz=3F!9l4B+YN5&zln6cYFY?e+!X*&ZY6=;k2U<oXi#G5Yoa{{Yb1"
    "@$&fh`}6(w_7Cpj_80vY_zCUw3jP=a01EF780iuH>(>ea^$XVz{|@Bl@#+Qo<O=-$CkG1O_ZIKwDE$Tm1^WFcI{qdI><H8f?6&3uzr=t1A_MRfFYDK`*8<xL"
    "5BU<*K>YD3G!!Bb2;u7c|Lza`1pNph8t)4W9Pa_=9@Xaf&fpT*00i~;7Z~aY6aVEH2?O!;2^9(O&*t?E9pnG!CKcy0E(sU{3h@{E{PFP#7W3^S1r-7v9ULh4"
    "3)&R)0`2-A?)4q-0}J=_8Sd-=_U<7l5Bmfb5fb?ODFY4u>h&8C>>2g*84vCC`WyxS7bpB3JMQ%-BGS+C3Ha?P7ycUp3CsTL&VL#`3IpW-AO!jB1Mc+-2OZ4;"
    "=Kl-;`XB=c_6Fz+-4hKM`TOwv77-fvAr<QM{~;Sf69MxL0|f*UDF65U%?<4h@bUQ~^YQr>1o{;P58DU_%hc@;932|z-V^8a4)X!=6%p+D_5lbR{QM8*{xb*-"
    "{qENB6dJ_{=kya0@Ba1$>@6VR=oRSW2_5w78~+Oz`}r9H3;6Wz5zP=CEWYg;>)xjU_u=CKMey(Zffv*h-T(z4=>!Pp@C51s+8Zzn_4?@$>?Sr01?d9}&oBPs"
    "`^nY{^YGjO`5*vCAs#Rk1o8j=2OI+W`wsE<A_x5m4hR+f_3s<%3<et|5zcH50`mV1<p<mT0Ld80;yLBy_8ArP^(Nu|ClC1n`QYUF2-x=V<>%Y|8UZW(|M~3i"
    "3JntTAO8d^;M~{+)8+cJ3lJ&(_Q=R)7~~s7pAYRjLG2wc;n3;M1}Xg6=ja0F=@PmQ0xbOu#})z#>=&!%8QBl&B?IXA3=SUe38O3H@e?N?#}D})2psV{F$@Pi"
    "`TGn18UD-!JIepN_ToYO+zQd=9ro|c5<?3%&~N@IhYNx32-elzoMj>e{hB1$z02zh`x5M|@)7ys@C334-4p}q+U?}v;0X8w{O0S%0topI5$X^S>;usQ-w)jB"
    "82bea;`vA85aevtA>K6u8h-}_4>$zB*ZUAB?(@y?>*O*h>kC025yS`?%_h$&7xwZA6!Z(z7!?~`7274i)dl?)@A4i48UHc+^b5=*2nhZV`Ud<4tR&Jc{sapY"
    "KnxZNwIRI#2K<p1D&YzV?f&v4_D=`@@#Omz^f1^EBNP%8A`1-)>=y~+4cq1XG&2AR4d3_X1_uP$>f!eD3^4}^+x-Lk7AE!o2KO4>#QWL>5Qobh_4_R!8~Ga+"
    "?1AFx1Puic6Z#U}=>ZcR6!!@N8vO|9>G|O$4GP=)8VK+T5BmxP>kIG*9uxWU^xFaB{r3g-=nNhb`~M&6`w9IF><a$@<;e6D0`3L~?HTI%BF_a22?yu}0Q2$h"
    "HVOUz`V#u%@ca_r-u?Io{tf>G2>}@n5CQ(}^%Cp^+WqGE0|@~M0qynU01P7p7Z3>#1NjdE5!w9u^ZO1BE70-<BTf-q-r0f77864iA2J0O{t?9iPLn0~1|7Hk"
    "<1U-v0rxS-_u3Zg=N;oKIT8^D9@FLK3;G@@BopuF`P2pZ_TeY!_aqe$O7RjF`t|`2-SH#@0^2$0{R|uV>lf|$2MsX-`X|-q^eqMin9IHQ*uCx=`vAQ&>Ga?f"
    "Fdx$!{`3Y566O#M4IIrH=LhBk{JkXh@dzdOAMG9?_~`K}w*3bL9qISl5iSWxm<0b7Ezr^C<n;Qz54BDn1`}xtx;{w!IRy@*zTGS==j96*(E=6?0P;I8#3U20"
    "fAC-59uuh%AJO17)ffN;8Xn^H4Xarw!7=~^4iWeL4iE+V{Js7O5hB&m+4TY=9SSc#`_1IA_~J1q6Y<y6&Hoqg0t77+0W<8%GS2NH=KCHP1Ooy03K07A3=Aa!"
    "<_q)#1PlBj_}l0E3%>F44e%`J*&h-R(-+po12Xj^v=1FbO#>Ad#rdfFW9<6s8oAj3Bmf5l7$xHuCHK@4{!9J=CO;J`91Ym+!3N9%AqXdq=7RwU7vcdRFbVkb"
    "5eyIo<KgoU&*vKgBm@fM>E;XdNa_j-{N@7(6ZR`8=OzXt56cn*_~R|&(F_#J64w(V>EHg$067=`;epcx4C^8v>KzB{3L-8M8v(-g1TOI+3jzK#BMJQ9{x%&9"
    "?hFL|7wqBl0s%Dw;q)ZwDDKT9;EmEUQP)OH!C7qw3itol1VSWF{tDZF9<f%&0?#eSBM>I$9_Z%Jl+_*#W+Vou1H<ad0TZ-4(>$<GJn$*!5vLgN;1e1R82aoH"
    "3<(?t;{PM&-vI$9IPea<IrE|c$ld_vOc$>26%EcP8t)?D@$cc&$m#R)0wgH{`wKet`V{-kCmQ1Q7x2y+H0Ss~>Zc6tA=@7J01zbq==s+X{yXaqF8Lha?#Sr~"
    "4&?kB*qi_l((eBQpdl<P8s@sx>hAFkCKvZd4=X7j+}p<f*Xijq@f#TWLiAzo+IQIl{_apr2M_o(G42o1Dzg_Q6$KK->;oYO@PBFo4*T6D#!Mmq9105C3ljeo"
    "`TGCv8RskoA`u1%4*m8Mogo6v@+tfQ9r+2-0_N`yEjjk-9rXPI;P4I43fv~@C=mKA83pk7;T0bZ_9){56%_gB<pVI#*9_tF{RP!H8At;h<KKriAb~UU&izRz"
    ">__GYtsf;03hwV0^X<|T1F-uh&Nk`eANw2{Cl?G8!{!Gd^YRiX6#pF!N7Uu72sZ%_>L}I~1M>0({pA4g^&8&4?FIf111bpB>dgJ%6Ad~R4O-0*%l6~i|0}=d"
    "EB^ol9QqE^9idhU$MYB82?F;0;N#%!8{iG;|MoW>0qf`EF$Crx5d`cY3IN_B^$-^54*U$`1={2S_X7$D2?y>G<T)PH_V&r?e<HvS+0?!W{qhp_zXC1g6aW)Q"
    "4ZITK!Ttgf2^;AHIN}-p^&cD+5eF6-6w$xf%ohtf11{}17Y@$^*)iG+(bx6<7AOcA5cLcY?*<6}4JsGV^CS=T?<fuu{SoXo2HM&D&++o_`6eOf4b%iC@(CFA"
    "_3rQo{}&Me2O9(<DF^T)AO=Yb{r=}QCjcGZ-x?4c<vaop9vSz>INB=C=<5AL{^IKi9U2b=zdGLy89;&PmD5Ss(h2ws^Ag7aCF>&><`xhT`Scb50nq#fI_4bw"
    "6%PpS762Xo@!tCQ1@h|#7W(t*7(x366a?-r@e2(Q9tivH8wC0R0pj|_+4~gm4%yWU947`94k8iU-xbjA6XOm5{`%qV-1FAvuo49N1^)dI0~P`u0v*%;EH45C"
    "9v=zkPUR2o@7yrb>jL5d7yRt;6bKt3+41@o`W5~KDH8Vu%*zPV7bTAw=IIXW4(iDo_aGV-F3%1b&G_pK;}F{U4Bi0m00#)~6$|`AfgKXK`y(j!1PvwQN6*mj"
    "%Ln=k-3;?F2m9Lt1^y8g1qmkm_~$(w6$b2)|0dfY=Jf*_wCM5+C=>q$qa`jDXucIGDlq#b6)A2b69yE(6B!fzAmJ443pW=E9RBkL00Ip63G(Oo0rdb19OLp3"
    "-R9*79_axNAMp?L_}u^y@gN=Q9q{=NN!hl6{}bx+{q7m~^D+L^90B3~1`g8wHUSLC{0s&T{SNya1>fNA3h(q00rdzO<rn-O`rXm{-75d@1o8+a2<aXf1p4p%"
    "=?LZ&2@v(^{}Bll=>io84-P2}1WD2O3-cQP=kyT&`w0FA0Pp+#5^4hr=nWs}@Zsqy3H=fU81L%>0UZGv^bsKM`~>C}_X8030}%u79}E=`{{R>i+wuVg{R-z4"
    "7!Bs`@DD;<LifhX-i{5@={p?-Gw~;?6Uye|f$$t24g}{H-0kty<Qw|U(fZ**`{xRc2h}GO`6u%b3HSyF3h3<|_}vNiGWYx9^a$+qF(d8o^zQ~F0r@ff2Lj?1"
    "1R?ec2=wHp9sUFW69N<L9VGe|2mSB;^1&C`1qk%&^#ch0>;vlE2Nx0i1QG-T8yy!7AQBGe2MhlJ@%07|5C!QB5B2%+85t?@9p&>LAqwsF8U^6<7wv)46%@A@"
    "05kp<9P;x4^&b8KF#YlMJMtek>JMf82jmdq0nrK<3lAv(7sv(r{QVJL2K5r@)*1E#3K0lA>E;zA749|_^x_Hr0s|=a>jxDm{nPIf69xYO>Jj+Z=ok0o3*q_#"
    "G6((z@CpPO1*_rp6YCEH>;xJs5&Y%s@evOd`uV)=2Ob(54a@EB=m!z?{Qdy__WtP@|K#lN`rh&L5e5wg3MdX5_4V>Q3e2RX_vrxx1mrRD+ban<Q26oYDETxZ"
    "BV*kR)=xSLX!s}h00{st@fGR!`~S`D?9)FV@5J=X{u31T0qud!|M=w#?*$6<2HO?|^uH(o3Mu9g3+LbiRRkCA{Y5C(6cINl-3u7(0|5^U`WFTU?)L}%>p=+v"
    "2_Y2j5%K~PJ_{BP6(AT1-2w;(`uyS}7c2SL2OH$j_44%u4*K}@0t4C``v2<iwCVNR!}{+Re+D?e@YM^p2iwp__5SmYv?mf1C<E;03&3juB?|eK=g`mj(dX^j"
    "J{trv#NZSA1R)qvYb^ZB4%YeH(H*-R2@x~%3IhxN>--}V^ZVQM49fWuDjFm2{0R9X@CO*kAKJ0&3J1X$DDKk!CHmbQ|4hARD%8;3(HIl#^F|IG;2r=2Bhv=X"
    "H3#kU+~)Qg4-MGe{2Cbf)BW?->emDZ{Mq{J2J{p7%IXLD-s$BH<>X>}!22P?4-i?{=*%F00r&>E-R!;jE9naHAM)(y@f}tB`S1Q64h}K<>Fy5w@A}ft*D0_a"
    "_1ZWGul@QN`r_0A_USO}{o@u98{!`583Ys#02vb56DS+h0W}=1!P@QaI{o4H;tKxj2KxC3`#Kl|9o_x%0`C0d2^145`QhO43@8Wy=^60&%MslB3<l@Z@cRtw"
    "7TEdn4<01`)iCYg@k;>$`UM5`_6ZgC4+Y{FC5pV<`xnLr^f2E4B^eFlf%yLGC-6V=^4{?v<pmHC>WRM#>ayX(^Y|h91M=<!8}lO86A3Bl0_5=R=j<C7&JFJY"
    "{Pq*_1?mp^>j3rC3ijm*&KCIq)#dEP;O80PD(?*z`1}C>1S9PZ<n8_K2rw}Z{q*PH^X&W+^9k_Z8wL>r4iNhU2>bE|1QHn!_xkw<1M=7V4+QiN9{BVF6aCxQ"
    "3?4D+Dev*ur78OOzGhVXF;n#V`zZj(+x70ve<kSt5i0A~^a2p@6YJmd1K|+<0_z0_3<m22@7E0kBiaDpG6MG<`rQWX&jsutH2c;8?%?+WA_V{SCG;2l5%W96"
    "0onBb12yLI?Dzi><q7r(`XDzQ6dyMfACc=20RxT~+u;*6`t1Py=nxn31`!(x^xhEf_Y5fR<>dt_1NZ>@0rd|f)Dj*V^8e)u7V-)E2?F@^4;2yU?g$tFD;?V>"
    "<sug8(A@Y0-SW*Q2=)OO3i|&Y?CA&{DDLjo2?Gz_65#&);L`vC=@QWd(EiUY0}S&T>HGE@>k#z|@gEi!{_6(c4DRgVHQ@T8_v`Wb65|&M%MIt#3g7Je1PXx("
    "Ao2(R0M!r!0Q>VU74Zr3`TpMp5(M=K1px#077gwD_2Ul#6%p|V4f_HK`~LXg1q2@L2k;LE_YCpw1@H?C?iv&Y4s#CTKoHCTyjkDE&_oh54a6Fm3D^4d_zM&#"
    "-4h_<5)0TRCF)1m0jwz#&fEz28NLYY^EKn~_Yeo|L^8M~_8PSL4Cdh}#aH_|0{8$8Bl-+5^FQ{*EcF}5DCj!v_1ytF5d{$G9Qp6;_7UU3>A%kD{DJ=g^6U~l"
    "-3bEh>Gl2M-unI+4f*yP@)Zdc6$JO~3k~@!@-7bg4J;)6=Oy4J009d6+u+_E?cM+t>f8k{6&V8bGH)d|>I4GY@+0)s3fL6Oe<B#&-|fQu8VE8X_Vg#X>&^Q%"
    "#26Yq2D;G?0@@c|1@yu+3-{+V<o@*mJ?;(%+2HjSAQ24JwdU{)?>z?" "??IIl!{1z3(*$vVk`Ont;C`aZfxE}B49}X=9=hNA^?j_>dC=?RcBNXL07##jH3H#dv"
    ";2!7p3g{&X^b*<`2kk1nP5jv21=ZLM$oU8F{{z+W=K3oD3Gn`})Ce&7<qYhq8v{Y%|I9Kw4D{sKG5s$T1_%@Y5BKcf?A8hs-ucMX`1cg@`aTZq?5FM01Q;zF"
    "0us&;^EK}s)bS1#5dX;;H}35U-1!aT^cNXSAsO5`x5f(~58cZgfy?dZ@9!Sl@eJ)6<L?;JAQUg)|M?O23NZrm!y6OU^c?vH3*hk<{1ylG)Cvs;(gCL5C+_YK"
    "|D4q$;oJl)pc(rQ6Al?4*Vh&Xp#2=G;Y<}Orab!jtUCwz)aD4y?Ts{G9;~Gf*A)Bj91jy2UjFh5K?~aU2gLsY`ph@T5}y1Q7Ir%kixL+9CgA<w>;v__#V`X2"
    "3g`0WCHX<*$^XRX00!?BMg{2#CLQ4Bfza15@FURW@7n?j{3`GX@Y>E15%P9kItCWtx^D1L`w<Z4H04eL{S5-`rwRt<$N!`3)c!Ca2=2Z4)F2uV8|2ug{|6{h"
    "1P&H0<_QuE{1!GHEHcbH*7#xtEFb?6=t~sjCF>v)_3|9p_!~0p|Lg=X75xnj^C<KN|G*&O1Le#a?)x+N^zP;l3q0{G2MbXrDE$&14jdZr6zldA_zn^K0P5f@"
    "&(a3+=HUDg=@bL_1pM^?fz~v;$@J6Y-1bM%^Y-)M=JWmi@elL!^YsxV7xd2e3K;|6+8Gb@DfILT0>a4(@Ym7&;{5%`=`HR0_zDjbCG7?O=I;J@4B+0{uJYFH"
    "CPnZ12?6yB1uwlRCEU>w<PQX{7xyk5K-~8-k>5b^qo4HmJJ|Ny4@waqBQ)bGf%E;w@zI!J{s0H(`tA+o`w=AO<Pi4z8SL3zM=$Rq=_E2OuRt&FF8ty)+}a(_"
    "=G6iK<q8ui0T%)Y%@HdH`Wpk{{xaqg5D>x|;`Y@&J?04i>*gmA4FMkr6z=;9-U{nNG~L+<G4wR}<_;wD9r^F=Q403r>iru6DdD{N5k2t+IS>`%_X`!u6dCjk"
    "@hbc?6zlT>0QK<g75@zc>mSGe2hijG2_pOm-wX-@p!)_75fmLn91>4M;w%^X6I?|s;r-Pj0O|lHEi4t&8QU7{?E?_^4FUBU?*4!By4@2M_0RkNAnCd>9Qg_l"
    "+vp7t4)F061p^4)5+NA_6dn>E0u=<{2_iNH2LI>d0wD_?" "?BeI)0SNCQ1mN~6C-M^`#q8n*X$1cTh|NSP`q@nHIRzvV{tXhf1{Cx0GxGgN{Kxz$89+%1L4O+I"
    "F3kA)0VW;z7ZM`t9?{nz2N)^r1P}q*-R2?yAs*BP;N#x{^%xuX)!z^S`YKHNCNC8$3H1&i3JU@e4EqNKH~bv<>=4l5^7!=$72yjW72*jQ0098#8t(4z5C`V$"
    "0xS9X2>A#d2_^&HCiuk^?h@k>`x)Hr*z@Js8s-@O`6tx&Y!=kw-{iUFx`EpnJ^=>@EeR+TEfVb@h&uup+3NiF{YD)J2@4-B(EKSM4gA^H_#@%x8t?u1B<AVN"
    "G5YEU{pbA-1l!vh1M3S5^$p_#_SVP+;Rzn}{Mi@z4&3?H67$Kp!Pni^0Q<7OLe&KO@aXdF>Y&@+wl)IY7wPBa*$(pg0s;^V_3GmS`v4{Z@*MX5{uSK(5c~iL"
    "9RKwD`vB|i=kEOT2hsESJP7zGyZqOG;ePLF>*x(O4dbi<7)k1OFA58Z=L<GK%b-FZ+$Qo2^VuF57vCxB5DyHJ;|VSO^VR|Y1rin~7$Ms981y9u6(9lT5!CV;"
    "4dM|s7!B4T8PCBT2KNRDtew{y5c|&a3hVz00|89!0`}_t*WnxrF_`T!^#@21DHS6K3k?Jb;t2=;1pDtL6Fu+zCH4Lu^xzB`{Qu$X4ErVJ7x&=;10eqR{O#-B"
    "EZWuqF_R|#_w_387%<&E<vS2==H=ws_WbY$2<sb1(<lZ53I6Zc<L&eK|Jwfd-SGGU1M~Xp{Wa-11_Ju!;uqQbCkNBr2MrGT@e1qhCH4*T)$R@%8SLv35(N4f"
    "`|kGo{xr8B79#yA80ZroDC7GG-`D>q?(%`m5#|--+9dk<5fc;09Onrd5(MQ7{QoW$<oMbI_wNz&7zX?2Aqw{*1QGh$0^bbe*!L183<&J-GtUIP@cJOq>>}hd"
    "1i<SB(fJY%=@173DelVYB^LA23GUm$5fTOJ_}}K?)eY<X0rBwg7ya<#8ua%KEj_vx_q*ZW;N9#85d#hA>mw8D5D@hB-UkUW0p;uWK;|p@6?`(?%kta^B?jdM"
    "IS&Ia*znKw0|gWS)PEZo1hnxY1MdG4H~#<w_YL<g{}Th~^2Ze7@D()k`SJMP`4`0~A?gqS38?Hq75?W>_T~lo*uxbvH1hJh@6i|W{@C;Q6CHu!4h*vH=J@=w"
    "9@NnvL-q8~2M7P`;t(SL;Nc$25(E|e?F>u)UHu2P^dA>478>UW`3?OI{q+0T_8Ju~{s{T<1sKs682|?y2khDF85Igb6$t<HD$va2{16iA6&n5h5cB9N3I^=|"
    "7boHB71|I#8{O>|4<sB9C;R*;F#_rcCl~tf?BV++|Ktx2_XzI}2l(>W;L;Eo4E6~A{C~wC77GB*@(TGc5&aSO4gI|-Bf1$55&R?{=*;E`<Np=|=L{6;^xp0f"
    ">^=T0-6iu1-wDtD)(r6LRQD$t9ReZh_WCLI0oMK(01YK0{ulr8#P%5C?$Z7k<T&`n7~~%g4lN8J0r{XCJ0SSu;wR_`0__Z_{pjii4g~oJB@^_~{pIpF1k)4K"
    "+YBKH@(L6C1^^252nPlY5$x5g^wRDc`5O@v?-CFL0q^z^0x#9|F%Grx3?wrr2p1?9=g#Nh0~iMW3;*Z)9_#_x5#RplDIzj1#zQkW_#F-q34t&a-WT)-8OOCR"
    "{|f94`yNIH0U}%65a9Um|1%jS@f-I93<tsmrU%J8`2P0)>NffS`t;ZN9~!*=4=l{@``;t^^X*3S{=q*P+VbB70}vS$7x4n@`SAST@+;-!>Ny}KyYM3p=>xt8"
    "_aHS22^!}(LB-P&3kyJ00w(|O+8*%a6VfXY=;9FZ_6!n{*dLSV9s=J<)h+!29>4np4@M;h_YmnE)6@A2ZZ91L_`BcX0nqjkBpuud^AH2v@z%uJ<N4$Q7_$)t"
    "`Z5Ft3(gep&dmoy|1aME`}-=^v=+t~-xmr!VBb&K-U!bP#|998Jn1R^1s(AK2lg^HCh`vbBMU7j4)E*q1oi{{6zvz*)B67i{ny3%*AeO@AQJD^ApkrXE#v?y"
    "2;}<x-1g4~;tVAK^#t_XBTIn?4*?Mi7WMDw+wbe!Qv&Jx0n!%q<tC*Y1m6|}CKmke@E8C3|49!E;pFBZ0p}9>GTQ#{`TzX%C)pSm`wAEt>jw)7Iot*Z9{K<R"
    "=n3{7u+IGCDG}%Z+#VS4@fQf`1{L)J>d^NQDl*^e72W~<0SXWs2Nmk-`{5`*1Pc=%@$wA-0Pg?(0{QaY2n-$q1o0OZ4GJ~*{QUYF2jv0-7xyN-`wQ$A0ycpZ"
    "2;|550~RCc^Xt6)68hK%JNxn#`0U;=ECliUA=?E8*&pf{_WuGW;U?4O+)N53{w5~w{5RnH2kOrd8wl+J0~EhA1PBN0|0?ScC?)ZpBo@R6A`}@24Iu|3$NS*+"
    "2lf6A==$pt7v@d`8T9<w^$Ypx9|`U6{`dd<1@-;-*%JQ+`t|7n0PznE=Ev#!+SnQq^#cg_<@MM466^!J_y83O#{D}Z4uAdYG59C)@g}Jj_9fgN0SO=K6A1VN"
    "0q-gf75ww?F!}fq?-Laj?)uEX0P)lW2@3)1<M=1^03R0}2onDJBKq7E|M&*~4ixv`{wD_({PgVv81(-BFc2aI_WS_*5GVEs$^ro83<VDp1Q8eh>gDAv1PcM{"
    "7Xb{_-wpBP2=x93^Y`ul?+Ezx4C(j#0s#H@_Wb$)4hIep2nGrX1_kR56YTWd7AqAfUGeGHgWUH07|qt-uu2CD|0ftQQt%6b1NiLa1QFdG1oPbs=oA+G0>>r{"
    "8yN&D4<0u7{s$Q4Px$-F1uh@>4L<TrA_)cZ0Vd%D3+gb!@C5Df@c`!h^9JeEAQcVr^2|>P?F$MCBJw8$_23N)>gE?65C#k=70?;^Bl0Kf2ovx18v+O~@b3-e"
    "3;fp&7z_ja1NaCW;Rgg57wRDDB>Dv(><|6}-6RL(+Pwb|J0rLY)qm=!!8DZF*&!M6;O*cK7wyh3I5Yne_f-=0=-}w>;tlxJzAgm<=KdlV?HEWM{~_)XC(;k|"
    ">jW_s7tZ4R=rtJK1Of*7`}^tm5f}U%4dv|c4Gj|o*yi5@`P^OE5$*N$6ca)8>?H^K1pDgv6(qekKgRJ2<rB;c1Q!ne7wro2<NN^|-zEwC1V!QZ?e5wt3j`p%"
    "|MCL^79kNO9su;;`uNoE))NHn;xHHXA?OuQ7#M*n)ZotFCmI6owa?QwV)zg88U6zr$t69~4)GA|A0JiY&@Ra)$MiD%-6pvH_AL_=`?ebQF%T_7`2{fI;ru@p"
    "?(+u>$PxMm8RqS~0oovr_5JeNN8=eEOD`M0u}Mux3d;M!^%oN61q3DsAi?JS|12pf9PZT~`Y+`8<=_qiFDdW<5gx}Q_8IH^1?3L}{ptWpIwK$y`UeUh4+Zb="
    "5kKVlB?<|`whn(ZS_$^Y;3H4=)ENfN1s4Jr*7Pv(3*77~65anF-_{2v|3%z32>kH*<-|Au<?HnR(F^(j3il1@>*@v&7a0~7z7zxY;}Q|<_}u>tCEo}i`5Xl9"
    "%O>+9&g32Z<l-bG6;1p3|H}>Z3K;tV3-tW-|M4XX90>>R`tkV=8vf$~_XY_i0{IB@BN+@D902q6127Ht@%Sq$9|PDg{uKoW=>`S$2<r^m0QnUf_WsD?JsI!*"
    "79{E0R4&`_0`ve76!rx!{R=MB00<iE_WlPJ>f#Gg((M+_0O$Q23@qUV3J3h}`10omB*y5%2@B@}4fOxr4-o((9q#Z46bk1H{{{Q?*V6+A?CIUq3K28_>Ct~Y"
    "3JDM31^4pw0lyg{{`VE?2ISfT-1!P2|L*$b?FjS;5AFT&2M7uu^br3D0_Otw3j_}5_YU#|3>xJBEA;;N<R1kAIvN=T-T@B>B{C;B6XEjxAN2d_2;=hZCg~99"
    "82ka(><|eJ0Tm2682jSt{U`3`2@w<>?BXT@5c&KCf%G5-73%B!^%)2T1OxH={0a#F{TTHC2LcuN_~QBZ=k@{k3<&oA?EL{5^Wysh&H?xC`U4071|+Z}0p1n<"
    "1Q7NI>=7R4@#_r}`s@Yp;`I0G;2j0}{r><H|11d`2=)8w1N;B_;tT{J3;OIJ+ZYTCH~Q`Z)J5>=*wB8@H{deX()!%Q%<v#Q1={k>AkZT6&eH%EDgjd`<`O2&"
    "5<)!Y^F`h3;KgAI6Yd7a73Ag=?B^p$Rr?bmAL{R}9w0*WB`6xxqh6XtMi4JD81nP#=^`P}$Ljp~`bqZ`fAIh2Jm(ZB;{75$5F5zt>(dC|2_x+!@3r^;{P!Cb"
    "7CZS1=?" "?`469^X?_#0XL6$16{@EbJS`uV=|2;MJ4@f`vKLjuGt{MF&utbYX!<`{DsAWhfeC(z&MZ0H;U3*107`^5wk7%>t#6e|7wPTUOJ<_H-C0R{#08TIH8"
    "+4=?60_yk`D+T`I5&Huv0rd6q^4|UP2o<Ib9w`;}?hq9g^#1Yg1}psa2oCWI4+iS~85Ps{7Q0FiAF1XU6h8?D0vH!69q9`G2`bqQ<>n*k2kOc70Rsa5#vA_z"
    "Ar=e@1osvA_8uhu+1~X58r}a44*=2R92eZ@e-QNq5(2^B3j-U=0Twj``202;^!(}S-}vn!>k{`N|25GVH{Hqf2l?6H00H|S%`)O0BlP;`0Tu=93m6IJ;PxN|"
    "=@<U&&H3v1{T>c8=>G}*^ZNww5Ayjw2o&DgBOo;R+XL0{0P+6`_URoa0}=EB-vI6I{Q?ym`so_|H0cic^Aa8U77Hur1OMdw1qCAV@&fVf{|^5v7848Y^zte="
    "+BzrxI_5$JCLg^Nj8w<+Bp4qk-bf^0Gu80;PU`iz=?2PBx+*H$D&{5}^dhVqL;(8$y4o)mKQAc+_0q6R8v3orM%~@qx)J&4y;)N^<E=gF7WOv!W9sqmF5uNE"
    "5d+{74JXgt)FSyD;Sl5g*S_ZJAoJ3-nHKsbA?o1V0o&rl9~d+s@&T+L82{?`!36Z(`v^fD`6++?IXlzY5HeRSW)Bk!`vSuX?j|7T=<@Fj`x7h!_4%rQ|Ni?k"
    "3-BZs{4wfW&Lj2O5Bwbt|K=Ch=kf#l3h)duFg*zr*#QaZ4JiNX78Lmf0}C4)?GF3qH6I7}5AzZF4+r}P{s;jF^8Xba)!E(z{|op7_c7igD#kEJ8vffA5(3cv"
    "6B-%u0}S*04jtk54g(ASG4ApP5cmN52IvO%{{03N<0AbD(hc+$^b#2H^9>UA8x`^gCjjyp^A!Oq`~31G`UD66=!V=}EfvZ!4}qRBB03KNCj0`x5CI<wgyG%X"
    "-Yfn72h#Z-1_kca3ds=B`~fq$;qo*n`qcdA$pr5LClvVl-xb3267mQZ4A<xI`UdDf4I2Ue*ytyz3?23a2m8j$3_1D=%kKax?>$GiE#~&{?idje`3V;%QTALL"
    "%-YiA`U4XN@Cfen0}m(p6%^*y1QrJ&@AC8L?j8v5*fk9j1Pl-yGZ)wO@DmN`)eipr>VpWg-opSl2HE`^ugci)>fH(G^wmi7%?l9f1uNA8{}1>9D+drO`2r&2"
    "^#1A;_6*ee2RtMD0PG#{Cmq!)*%I*c?i~XV2o?p_2JPe)_3#Am1r_2C@h;>G8TSwq`ZM_a3^&ja@dAwn|0?|Z0um(u1Q>ze80ZT4CoVMe1n%<vD)u24_7M0k"
    "*#i9VA-m-S`u!E`_X^zq`SlOQ5$XE}^$Gh75((}cJT2(rK_2L_i)J{-JqfU~>hLD)<nksB!8r_FDdY6%f2MCX3cvvQRuvN+^{U<t?jjO76*Mvt+Tj}|uGlT&"
    "9nW9+=PUu~F7x{M76IoVMFRo{|KsZw65I~V8@J`mN8$+G;6U~g?a1m3{t31h>=g0;?-~Ky2NU`M;t(16^X&!v=J^d41^wU+-9_IQ1@Y(+9T5Zf8nD{$7VH1!"
    "@%<1M6Bh3W;4bO~8TAA656lb$$pQQ&H2hxj?d>f*)DD6501Nxp8YBU@_#FDdEH}#O9P$k!6%kVX;;qmO`3&&w2_xJK>`fxZ`5Y4+BPbIeCI0`%-T@yP^aCl~"
    ">>%J22m(44@e>yV2o?AJ3msPZ_b3(s9xC4Z*b)E>1P2fv^YZ`=>`@Hx8|K#u5-|Y!2k{o_2rCA_?GG`@5ab0ACj;`{><i=%6aOe24E7x30v!zB>lF<V?C}2h"
    "@c#w?6@NT4IPn_)EdC2F{SWNx;P3U&=R^ZC(&Hcd^XLal4l4Nd@cQ)I7&y`h`QiRh_{SFb5WLUo%M8(8<Q?" "?z83WhJ^a}XjzV7?!{^<Se?BmM#7Xu3UN(THD"
    ">hm$k=K%HmyZq-a2KECR?(_5O0ub3A0Zj7U+Pc~0<LUSS8t(7(_4Et|;{*Tu`2zg@2=d?V><sSS+XEX0CE(xZ?*teC-tzSJCKk{F?%uua-{~tXC`K6?9R)Vq"
    "VfVf8Q`@)NPw<2+3=JOG1P!VH@u%1*=lod{4E3tJp5zAo7B~zF3*sb09~c_qFZJZ@D83QMyt@_B=-~+4_q)}|*!cz;>HZ-&+12dw*5(S<?9SdF2K4#?)eGm}"
    "Hds<4_~GsMwSlPl80G8|`78bh8Svut+}PUj$kk2!$}T-Y2{->$Bmh_u*WJ&>{o3&c5C&gN^vwDR1nl!q?c(zRRNEn))Aq*sNH`7{MDZI0H8Tqi=KRoq0Q&6j"
    "<|GLI`PAps`m@E))&fQL{_88|#r5C+&f*yE*Zcei{~59`0R`bs)BO1aCkiPM9P#<*C;bQ=AM>~P=m`l679r@X+zQ6_4*wto3IsOR<sA+(=<L3qsmlBm4f*Ht"
    "{M-H9^&JEdGXe(X5*7FSBlzd({44M!2?zE17V7;Q0Oko80qYd^5E1zn3O@%a2ACe@^z`-WN&qm{&jau7^bJqaS0aJE{0Q|b;pg@w_7@WZF)RfS8!Oog=I9F_"
    "(bO3K6CwD{$Rqs~^c1@d$ou^G@#+*1u<rgBD*p7b+Ta-A8ZQFitTMkczBK3p{~_POMa=c^_|c@;Gf~sXEa=S|6bJ}6Dnt+=3D^cH4l*3}+$9tA`U>O#BL>v@"
    "8T}3v=?w1sD<tCn?j-i<68-llI^f&W%hUw*7d7YY?W*?-`TzXTB-ykf-ahkU^cCv?&?WK!lqXFe9PAeJBjOd?p70L666q%vWgtY;{q5xl<k08?8~gv_&&vK5"
    ">Nw{2EEov(;pXZY$-&Oz2;}zVHR_`KodyT12Nd|~-uL+-9_Iw@|Hd%n>jNnL9VGh!?eFs$Dl$odGYtYR0WvQJ>^C12_7MCb68^jf=maUyHtqNc<_PlI5&O&J"
    "4o2xT|H%yd@Gj{W*Zk3&`}gJT3hkf#-Xrq@_$B5m-K^*84^vtTA^zy~3i|2!|HB&W@wP16<R}mU`U?&c1nK5F?#SF23L+!_^z8Bj;?D071@R{S@B7OV(dz~h"
    "B@N*8BH#S@H8AtTw+RC95d%a$;M?T>5d`@B_T$?J702+k0nXtD`e1)sFa6~89}OtW|L+70<rm%Y6#v}v@aFyh^cm<A3k>oi?C=o*?G88W9Q`T@1`p%g=?Li="
    "`v)c?^Y-!K;8JfOV&5GM7E%D^8p;|8?-K|~(g^bkApSTB1O+td@&7OK{T%)BA{5#h_ap%F@4fCU1^*E!2k#Bu+1l&_=>!G<4gvD-4e9hD8WZO983`{bF$mu5"
    "+Y8+t)f5Ky^5HQ8_7;D50ul85`vmwG5Ct470|y8sE%plz2n_`B2oV7782$Vi4(t93;qLzh`{g9v@8|mS1rPNN{POq&?gIZ1{0Ii_v(ymZ!SM+%)Gj3c<0<Ga"
    "t})O8BMrV7#_zW_`PK#8)+OZ)?rYKR+U&Et{F*gC{t3tX{Il~O{}W9L0}JPY7yK5(BMXz^`})QS*4z*C{3hhS?lc4EB;(&<=;a3+>*WA4-sk|#_Ye&g7&in_"
    "+}#Wc>&pZb_rV?IAP*535()D4C^Q{01sD$j0Uizq3fc7V3H0*>0^r=M2NIzS1r+ty6x1rr-z(lN;1Sox;q3hR2^%O81tkg%3mDcP`anMa0r}S=_$dxC6b}RV"
    "(#$LT?E)Y9584GE{;c>L{p{p_()=Pa^#cRk_|*{u1rQX=>J9GzEeZVs_VC;K>HY}`4$JTm8ZOi(pdUT^APM*8_Z1s0{rl$t0`?pPE%fa5(*_&<BMb^K^5y{I"
    "8}b+t-3Ag2@bCEW>lp_26Bg&_7U~t{|K|eo-NXe4|LF4W1Q7-W;Mx`o4-E0;9{L#!4Co{_Hi7Q>q7)e<8~_0O{0YIz0p<@F)gI{1{T&9w>=79M3mN$?>X+#q"
    "*XRD$;3n%04g>D`8WsQx?gbtUA@&Fk-|__R^$P0w==<p!^(GJJ1}Y91;Pn|B2Kf&a5E}qC0r&d@@gD8|>;n(^4G;_W{wosl2jKPK5(Dz=3;qq*7WMu4{{;o^"
    "=Kt&a+Zh${0w4GF1`P}u{Qva`2mbs3@f76j@(u9{<Ou=x2KDL)E8zhtfk6Ba0qy+%@(b(<5)TXCApQ^j2jv?K3k?JI^8f-0>@Wlb0tOZ4@e26?" "?9RXd5fBa?"
    "^Z)n&2h|-I=MMl4{lvun`}YD02?+4<`sxQ8?&sg@`SJ_x^7`-9?*ah$_5tG#1PccW=LHKM`Ptmk=^q8}B<>6C`wQp^1|k0R5h48)8wVZ~CKLwn69F&=`~Vm8"
    "-VN&F2@3lIBJc?X3Na4fA_P0#BK;e~((4QETf(e2_PCV?A_Leg+}F8a4h@^|1t$6a`^UckNaH0k`y%`9M*{N_8N&?>{sh(z=o1-MLB9(2{4(Pe;t=2Z+XU(5"
    "_~QudDh>+U&r9dc6x$iz_XWlq`X&bC<1PER;MJ@T@DnQn6bbL)B7gr558kgn(fQy51rr(C#OeCJ?<>>i5CS3I_y^)D;Q{_J3mOvc?*=a4`y=WK3JDrF2Nm$s"
    ">Lvr$CfDu?9@Z;0sJ#is7wr)53p?Qq{rB7j^#d0E{S)aP?HCIX@fZ)zQh(#hWaZNoHQ3S@67%}Q5%}nZAk+UL;85k+&<phi4igR#^XLH_{{9{O^Z^bN>GJFK"
    "-P%JK66_@x1snkeN#O|Y93T)M69)nD5H>mM48{H)#|iZdBnJlw+5!Co-s}J63-9UZ6bJ3`&Kf%O>KqI>KnCgR8xkT3-S++P91agE4jKdtD-j6c$_(HY8o(VZ"
    "3L@^)0_+>zIuAyHzB(Hi*WL>6@eJJr119_W0{$=J8u{r23Em$R^ZXs!+R^741^^cq7YP0a_wE6{DCzk0_XivR0`>Xr1H%LW<Tn5$?d|;s`N;MF2>9p{4JsP`"
    "6bb_$0tVUk5&k^-*z~#@6ZY)(7bYhW`|knv3I5;l>G{qF8ui}A(fbhr81f?+0Q=k$AQ<!x8T~UMAOHat5C!cDJJ10A+f&~a%?B_K9sK$U3ls<K(H#xf6ax_9"
    "@Bk4e`UT+;0RHj+9R3alHU|8?@G0o!3jEmm?FIVt1N-?05Apfz6ZjPP@Ad-<3IPc8`2rCS_5T9+>K5`T3={?O2^IJ){tF2e8U_j<`SI@T^brFF^C9gQ?19f6"
    "3=aVc@9hQx8vz6z8T$Va_y7+N`uOGm3<L-K76JVG4D$8?{rm9>=KCTH^79n;`NJm$GV?iM$K4s<0_iL6JH@;m9n>QtH3swm1^On}C>yuv7~)9m)fW!)155kG"
    "6bSYW`v(W@77OWr9jVtH_wgV=CI21Z{|){U{ty`q`0xMM<sAkb-Vhf41ndXA8zb8T2s#!{_6*qgB>|bn=?" "?oiBpV+I>I^{i4N(I93=;(P1|16M8`>D{5#;U@"
    "@ht1*0qr9F*%1Qk6Wrtj5#{Lw<op2|+6NmD(iJfm591&(AqOSG`v5(tAlB*R82B6V(c2~b;sZ1v0Nnlz%24pm+1oE7|04C+_g*LSOcW1V`Ud|S`p6It8m0l^"
    "3lhcJ__rA*#^(3b3gsU(_z@Y>4Kzp(8Q4vrB=-&g;{*;Z1Qz@8^WWeK+WTC8?*Rqd^#T(u7z-HfE$`^`1s({m!^rLO|I_sl1nmg&9sCg76B;KF<pt{8-3R4A"
    "{OR*9%KGvOGEGp{ye3Oblh7h5Fazj6G6czioc=1;?@%iY>FNN30peD^0}Apsby5DU{|_lD<pA&T2KDX$_blc8`uo-Y=q?um5a<9S1iC&567)036bLLA^z#qw"
    "6yyB+`~k582losB2Oky|Hx}v0?bY`dEDJ01`t>FItPtTB<IgPh``Q@H9nC=yAm=j_@&D@U4)i4-)z;1G{QUDA{tfyI@#_mG1f%}D`v(CSy4)=@Gv?|Dx6Wz#"
    "Bj)@1()cHT+erd1^zrMl#`T%o_2du$0}C1i^!EPb#vTR!{RQSB;xzyT;ocAk8vF0n`Skn=2=@sH67=p1_x1ni7X9}E=jre5-v9^^3=tKt?+f|-|Nj~R5f%sw"
    "7(N8>{_r0LB>n;9`1&FE5CIGj1{4JC{R{i@^aAw)*#Q#S0R%JP>lgqu_#yA^>jLfe8}siA0t^BC^ZxAj@)qL{3J3ZE6eJw|>f;~f6)f`b-PhnfAP}g3T?PvV"
    "Zrn%NYQYe0BM%P11|0v@4*2X2^dJ85=<fgY>-zB&69)ML$`uIt5Cr8k7~Br&1>z485vcU@@%6I_`r!!!3>NeD;_ws=OW6qv2_)hn5)JqJ&-5w-8O|0N2Lk`&"
    "2;33l;u84^;20+9=Rq6~==bp7?gie*68hZc-0Jq+`2Gqm+4s-B8V2?)`n&c9_6Gvm=+flg@Zkt1{2ksf$N?Sm1Km6YsuC+5-Q>d(71>qE?j@xJ=lT^G8QuZr"
    "<@-Vf;R6NL*#Pk7{_?Bv7V_H!6Zz%S`veT_2^;kD5DzFB9}_s;7aAbS;sqe42nWE*EeHG%&q(p5Dc1=A-w^QPl@K6-G4==<8V|$dFftAW5*+FF4@2j4_%#3<"
    "*5ow;I2CH<7Wz>FEBX)l8#pEdI1%UK4MG+<A}ZUu<nj?7Dg6~6^GrTD!3ikp<^A^o;SeQ3D*&>-#rNb?;~f9Q8q*sK6bBF;{|yKOzkwVVOYREs(*FDy?&|Lu"
    "0ObSd?-}|61rHX~3>E~>4(&zS%?Q?^Iu9E2;3wY|B0c{T1_u@J{sj0T@8$XL&lb`o5&HZ11RxI-02lPw3nL8b4F?GX^4J6z0qYY8*!1B21Vu#`1lbA(<niMD"
    "$<{P13*8pi3n%>*`ug4e4<#WB@g6KAB=z(l8vQ9f;z9EOB4Io{9LKHS9X}fU3f%_e=H@UfGbA983HLUw0@Q)<5d7rfItSkX1IZNd5yRg0`2gzo`AbowK;H(_"
    "!3o*$;1R|2_wM-d;r|ONDEI^A8T#@9(irmk_6O<<!~ya3`5G_vRworD{ysJWqzD-P9QFPI+xrmjDkLl8Bk1EMBn<g7`u5x;()teL`tlG6&jk7b_x8#w<qZod"
    "4J8Eu4+6;A5)$g>2Lc%9^am90;`!GXDGL1i7$+9(C;LVM-5}%m0^aTO@CD-y^DXoT9x?nE{n7K?^Xcad0M_c)T0Yth^bF_u$Zut*NG06?<N5IR=LQ7y91|1-"
    "@a+-q_1o;`{Q~<9Pv8pz;os%-{TAr!=@LGH#^nLG>ihr!3J&Y;0Uo^(@a6;p<pKHk1N{c>1osjK1RVqJ@D$<_6Za1L0RHptCHMK-|L7eL?)~E(2`L-p7zGX*"
    "!W0P|3=#Fzw|~yv+V>$H5`y&!qL>lF%?;*!?$|Er7#hGG2+J)Q4gfUl>?S+p{pb1R**DJy^XShe>D&Y_+sWb$_>u50-S-#&79=w3`R^+cB@a6g;@l1w0^%SN"
    "D;UyB<s$k9&f)O+06+5p-~0mL2Iu|p`q)k?>I~=rJQ(~C2O9<A6(ATQ8tvuw2H!LG+~eo*IPmQL2M`L>5&keU{^9QX;vx?q66Ejb^$7C{)_>a+5B>!501@f<"
    "74R7Z>mTva`U&F`{Q~aE5Bl5j5f2pq3JC_^`u6So5(Vv2@dE-2`49{I`O?xBCjtf#^!fAv_zns9^8pV8=nDk?<^lx}><Ih({t5*D{r3G9?ic{`4i*y$HUkCz"
    "{RR>R_4xq%|0@3h82|L=69y9t75@MJ0s$Es`{)z}1pyfg@Cg424*3u6`4Rj10S4~w^Yiik{{Q?9^aBOk#nt33%>&)$Qpe2}e?b?$DK_TRWGVaw-1XP!TlGH~"
    "SU(T;1?2x5@e?!&p?pAA>&FQb30BWW?+OIcLFfhu=koFo;Nnf_%p>&(r0o&r_uK#H?fn%C58V4D_uuja)+Y4(kOA2v-39N^4Q<Tf-sJZs_t@zS^56JtQU@R7"
    "&N=2C;ve}wEfOUQ2MEdm`1sBo^Tr3-_ZA%W7)1QZ`~Wl-$MP*K6a4f4%pC*S67K;Bug9w~asV$8fy-zIJ6O;#-x1!#?&=Oz9SI>8?d$F7BJS`II0Z5I0PhYA"
    "0PqYM_yYv~__IauJO%gaL-q0z)d=|lAVJ#_|27WwJsBae8u;lU9_AR%LgpRo9{C9w@IMXI`2P<u*|!NA73c`?_t^Xz6RevT{UXBE==nkUH1ZTE?Jo2a6Au&F"
    "=?5M95d{evN(39`0RsaM?CljT_WlG3_zEKn-2dj&{`uYwGzA;j#l`IFA{*+x27&JP>l5<j-U;{y7YZ=*yz18a{z>Z;%q83d_ZJS(|JCs08s7Q=?)DoS896o0"
    "5dkjA5dtCn83q&m@Z|K~7!n@sA?Wn~4bRch4-@MN(*LgG0M-}?;R6E^{_OJn@(SPf05=Q;8^zJ_+WTDz`StMZ4h|d}*#P+V1p5;A?e8A!G3n$R+zA!q0|y)b"
    "@ctVK>i+iW@)0HO>kJL@=m-t#J%3)~rVzOa>x9Kq^fPwHAMf=DHUPy8zw`MV^Zf}`C(+Ll&JW)qH6bJozR}t~?ditq(CFB(Bytl$8btgn_5su1&!On($MF8<"
    "#^CI_=>+WX=;5*F{0t!Q{`nfi!4DPs0Pw%zC(ybqD$>dj4)OEs$=(F>#<&UA(Yw$N=i0tJ<pr?s>mF|Y3<(h_9PRc3s1fu1=>zM~#sweO2Jz+R9O1I-C=lea"
    "9~UbqAnqaH3?k+O3V|_DP3O?|`v(Q}1NavJrULf_B`L-T^3*5s87L&^<tQ!!{uBcE)!PpA{P_j+@Z|6U4hIb(APy%V5(E4k^8XJc6YA;_3={|n79I&9{t)#H"
    "^AHit2@(T63KsU(`U)f6*a`m#2KoN)0@33NIoS^e<k##H5%%!J;rR^@66)Id@Db_F#RC=n0Ra955aI(D4m}(l=KdM}01X!GBm(#o<_!MVTL;e%u59+E2jhVb"
    ";Olbsv>^oJwF~%D&J^||)HT-R$QSS8I{-BY-We1b;id}u{NoM#|0K`_=KL+oD+uKS2lxo<`0(-<`veUS@$4Wh3ilxD%qj;LIr8n}CCCv6*ZcPD&H2a&nBx%x"
    "2m1dA8PD@2_8R&$+$HcS3Ki|_`S!#o@jdw-EfM}2{s0c+2jRgjAq)Z;<JvL*6*~^|)Gq4#{{ai*@#X*aG#LZY8VmK=D<Tr=00;UM=m5Xx1;X|jDEYN?6wLW5"
    "$p*R(08$eNP5aKzC{)-0FSrlH$_EJoIq)_5Uk0r4)%gM!&l4!<0{lA=H3SU{@bcUC8q(U}A0-qg`WFx0?jH`x2<Qpq>*oK<`~5BXwCdg7;s+eN;Q!qR{se&`"
    "&EX)%?h6VX^g`JC`4;~C$^`lpAp7<Z`0_Co5eVT2_#6ESB=Gy?JNxSH5&6q3-v1i`{S`R`EEV{H=J_-UD<0G6?91|{u>mO~-3!SGIU5uM1`9>l1N#pNpePtD"
    "2-_GM(#)Rm>-7*l5%>S~65<K`^Y8E-^$YhG1`F5u2NDtk9ODTPjRfWM7aAD={4f;D@Z$Ct6Z8rS^&TV6PAE6?2m2RR>>>00<}3*1<_YQv1R4+85#l-j9t!gG"
    "{u}TL<O3!N3i#>%0Phm_76i%*4Gi=L|LhL;^78c~L+{+p*Wnp6_7p_Es0<1c!SdVX^)Unv>kk{s@CnWq-4s;>5e6poFzOiX1hnMR^tvpM#lHIB3DzzJIIe;3"
    "3m^YoC;K+s1JvQ&^ZU#J82JU-*xUFM1Q6{VJ|7G4E8;HcHWUN)<n{v~4I)nRq1z1(@&FWL#9i6u_$@61$fM!}?f&%H12QrXz82>Q7!nWn-x3<<`zHwk0wwkH"
    "4IkR-_af{X4*@O#1NIRC@xK`ruj#p!3JqVp{LSs#BP_)n7)$?w9kv<M*6z;beC-SHJ`P<4C&dC4qZP^@4P^h?*8;G%0PEg7it))pzK%)D6pl*z(Cc18@%{bz"
    "GaLN~w;v1G9PP#m3;;Fe+TPyg^0)j7!Q<opJ>@d?5(y&W7Ox#4-2*rz-sHyW1@8~;vneOv_Q?1u-s#{JE#woS#NaOGwg>F%Cj$-KGZL=D1tuvW9@`k}ROIvj"
    "<`4h@?SIu4{qVsQ9!c{L-TL(L4GRSQ0tpJ%3IF;R2mur6C<F`rCdvFC^#L3v9T4db4EF;1_6O$p?fwt)0}|y9<{S$v=I<Kw=mRA1^!gS12LBl48zlr9_XFep"
    "C->9)1|R7U1O))}`tklhBq$B@Dgq!43)UUo^%3*<{|@!s=n@1s-RA<n1OeXs3g-a_^XBmK1`7x949DL16C1$&GWY%G6#NVF_Wthq0?Y^n?fn4%98cgC@@yEr"
    "{Nm{&6~GDs%MA(QO@S>O;2!uc*B}B85-RlZ3(Y1V4e<T(7||r+@iQ{@`Qa8P^YJ15$@mE^_yz15CK2ot5FryU3a~Q;=?D7L6b0H08Wkw$;p`kgIXn^01@LC}"
    "Is_gI?a}`^4<Psu4#hS(>gnS)7x6I{@&x7i{tp8N5INrF6esus=g#^D4)hJ;(i64w(ccCG5z!309xUGmw9*{u`qJkZ<QQl5y5RH3KJVfL79qaj^*0{H$`I)K"
    "MHyHyH!}zS^z-i^&kPUd02mwE6IL1#+bhulAK&(?0O7~kH1#9e7y2v*Jq+Ic02de}>hpmIF6z}E6h9K%6W7A?5D@M$`WM&h2-o@w)-B?}@+JpD6(Y`E0v<Bl"
    "PUA^9_b4AL2L3e)7ytbs?)~%<4bc)9^dvOd(gqa!?fAg|`uy_)5x5f%?d}!a8qxXsvdRk&1L8L$2gmjPSpNy-75D%a02c)3n(!nR?GNM={{9f@^5PBUKn)A%"
    "+WHJA%-9PK9rro<3<wAKrq~3}79+|42o3cu1r6&7;oKGF6$b9|?+^~*{sJT={^1Z=3={z(_bK8c5Er!DBMk^3=M4e=5k-I24Cwv+@%$JJFb*RzAqMah7y<tI"
    "@%{Sh4e|8i;P?Ia_W{l1A^Hpv5C{JQ@cr}`<`F6@AtVetKmZ{W-1n85HWe03<;f)B_y6^{`2I2D{wx$sDGdnR(6cKh+}-6B1oac##L)^IE)U-Q1{=`^<JT=b"
    "RU#e!u)h<akkvIpf8Xv38uJQoEx0+&>)GHB00k=RBgPQ=6Z7L90Qmm!+7q2YrYRN7m$2vP4U>*64;<qU+w1PO+%>|=)dnuz?Y-XQ@Z8(yzW>1T^DV*&8~MKW"
    "9_q#&KN{!`{@_C1)9(N<Fo=)tRIDYyrUBZ!*B;OKg2VCJ`P(lW>>k7&LHhUZTx}!#8_)jn?g<7C05&7?+vDa*4h+lq7ZOTA)6N9(3-mq4B;_LN+BFdW-5dlF"
    "7Wx~n?kWcFDMB{<CiU(F5C7%wzbz8#+4v0>5I6G+!3tjt{@5%m3j^LF8-e^94m}I)!yO+DChY$O7WL!(Cma#J;}r_o>E;0t^A8{rBqG@F{V4h{E%o*T0_Ye4"
    "{^8IITl^n8wBXwS>G}WqJi|2a4)Xnh46p{m2k`IZ0xIJq#`yC_0}~myG3YZ5<SND%_woGi0rlqD7X}jy6YeA&58M+KAoKSG6#fbV1l{@l0Tk!_8W8^v{RQ{s"
    "68;Sz1`-f0_U0V}^E37v?*tJ3;|B&G-uWr<`12+I`ywRs_Wl0_{qg)2|MV310P*eh7ya}U4h0_y_5BC&5Dygt2LI><%n$Sj;OgAzfAZ4UW(L~jB9rv=B*g9e"
    ";?cG4LlXJs4EP1^v+c|K?A}@$3HKxOLi$Pt4Hp>O?h5592lE>b2lOnR+$<af*%T}@2=e3-^z#Z58z2)3=?*95NfO!j-yR1U9~9Q?F8}lJ85b-!4FdHZ86Mi>"
    "0yY5l;_?g$A`bi*0GcTu_5KL@FWe^d`~ltr>gwq?0wM7S2*emK=q&cy+70me&jkhM2l(;a7u+Hv8~6AE3>NbI4B_wQ@Za<nf5)}`*xBRa0nigH7$f{DyXy$v"
    ">L~6X-wyi@1vvG*#!U+n@Zs1+1?C7b2jc7J<r*B&_!a--=^VJu0UY}A1Q+{0{Q&>d@9q!qx5e4!<unos1t;FY@975n_5RrM2IH#O5zg}g0x|dg0u=oC-~0*%"
    "68Y>Q<{;JhASoN*|M=h?8X*Q8_ze5$7#1uqI2HKl1{3o9FYyKR@%HK+2pqiICG_y{;u9kR0_FTXf9d50#P<sj4%89=5c}FP{M0Y^*x$|$2MYP)3Fj8i2?`$+"
    "-)IQ`-$l;w>h;wtyUq1357Gw%4Ey-$2>;Us^gACH`|knq4j35i0{<2rEZh6p`VsmE5eW(>`yo0U^4cE~&qVnX|GK8K?ANdSBm1!L>J|9s0}k;N2IKGQBkC{_"
    "3F7u53JnYB<_zNQ^V#Y36Z{bM^9TeY0Q4aG|NrqDDIWsy@+{c=>+CiQJ0ZdBvo-Ao#UcMA`X>y=LGus)2Eak@2Ho}Q2I3F+JI5&E1N{jg3JM(e{yX!P>IL-3"
    "f8{0d@gd+Q84BJ5Boq1q1n&*%^cfrTC-DyQI|l?4E)W45I0_3J8W7$C0{ZtmRO<Nv`TYL|?IAc490mv28VTPr@fP(g=JMwR6Ac&|_4o$@6c_#-5BmKX>H`-I"
    "-|XN35DNGC;tcgDG5-Su{|55t2^ST^{Lc6O1vl`a8tDEA3PB7Z&gbg^blfa3=+yE1$kopU_W#EV3HlTO%_Rl;1u7U8@CEPQ;w<U^-T4Lm6d5f;5(q2y6y@gs"
    "r{^RrBlh#^<O)VR5)t6;>?Zq60^;@y<rMn=1|ok>#{$Tf`PS?k-}&@N^8LI83F`C~?F$3p>hm}ZAuST{2^;$XA_4vS&j$@1E(_rW<?#jE3Jm@459-(e1pMRx"
    "{{;o|?g0oCN2&$r*!TeM@B;e+`3m&l{0185CnoO$8W0@%3Ec1XG5_xg47r}_@DvRY+86rv05$Xr^ZOYF%>Vn$_Yw7h`V9d41o{sO9SZ#g{TLzt+796i*Z1HP"
    "^zQQ94f_KV3l$d-|N1W14i5|t5a{p-_umxl9^dj8?fL%y1`HDm5c&`m4(0p;2?!4V=?W18CHM&W7TgX46AJP9`V0B^`W6BV0rdn1|M>m`4h-rl7!3aJ-Tv7d"
    "71-|Y(e^xn;w9A)$olm40sF)p?H3E<Al>;WI0*g%3$fJ55!M{*!WtdZ1ohM`=MoV&=`$B9`T+0a-q;KZ^6CcY=JFmZ1=|O?@9ygE0UE>r7yuvs;3wJU0^#xo"
    "*Zbw%BJ&dpDeCV3`q1_H^-J>w_uu{BAR`6``T+F}3kw7AF7@-&@%HuT6wU(b2pkUz{sA-n4I~iq?ePE$+6)Ny7Ln)n6Y<aMfw&4^`5a;s_1*dd5H<)d)%P6r"
    "`3@@9(LNI48yx-+5d+>B@B#g}&DZDr_P{gSDHH+%0Qcq7`v?&K`v&U}>=fzl?CJo_=kwSE{r3mk*Z~I%;Q7lY^A_UV-q!y5-xAB_CKLAp57-9$4Fx;W>B!vb"
    "0sZjy0_OxM%;N9%($*x}3l;Gc-}}@D_~QN%4h`i57ZD6U{{s)~?f?-T?;8c-0RaHv`5w;GngjJeAG96$`btgpBk<T=+!x+6+Xg(4{ec4``waL15a`+{IISb}"
    "2Oi__GDp`E@CNDV^)$G&2sH@hTx7x(48s%;BMKhpG~^5s((gL~$>+d$*}5kuy3Fi5S^WM9bVvmV2_fgw`1-5)A2YM}62m9(F9X{87zFPU7#0jq4G<X36TBYR"
    "@E!)n3li`-1@~<b`OY!j*A_Dl?9<)Txc<oU?jGhL)-C+y{`RH{#|%0K4(j*`@`1`X;08Cg7^)vdtR?dc3KQ|m4&x&sJMIxFEn%<;<;Wqt-3}iK0{%5i6z}iT"
    "_4fJ)+7=k?)%4sV(C-cj>JT2+4*nhC90TF)5e522(jq>>>mL3W4+k}010Nv%?DZ4X{R;*H5bYIU<p1yT_#)aE|KAJQ2IuMp1q%QP1tj?u1K<fQ_6r~L>%#u%"
    "1QqM}>qY?m2OJe1ArA2Nx$8pL`L82XF2U&sw6%ZNV9wYk`sfIoy-5`~#sV4sGz{M>GYS0@D)*NM>{-z{11~$?1@ip$>D1ln2K)umCIt)I&hjGj&Ls{HF9~N>"
    ">>(a2L>NlrCdU#FODz1m^cC|F;{)!jz1LIm7S$Kt!WrHW0@UwI6!;g$2pI1hC?7TV2>$LM1^>;(@&Esu;TQ}51SISF?+@!R3@#khE!_+a%<rxG6gD{W{^s!I"
    "{POMd01N%^9WF4}Fb5Fi{0#&S4fQY<<OToq?+_01@enLHAOGzb;r{z0+70a&6yz4+67=-y_wge4G2{dQ;q2iL7#{2c2nRbT_6!XQ{TwCz4DJQz5c&Y`0UHhi"
    "@#6vl{_OYg3GMv*CJP+&;uH%1=i=>w*7o}d1>OYl3GDeH2K5yA3=#DI{srmjBjoz_4E+Q8_yq0j>-6>w`vlqY^Z)Sh`u`*Z7ZKtEA1n9#2Mr&&@_z{z8ABEE"
    "-3%G_^ZF3U2JjL6CFuDD_XgY<1M>t9)(8y^4I2XmBK{`r0|?jO`S&Ul1^@r}0redV`r!!n;1vh|?EU%z@#Y5*<pAdN>;4AmAO-U4{R#~W^63QZ6b<wh^#kAz"
    "0t^%K4-)zU4d?0Q_xb7o{S6TA86w>J0`Kz#4DjLS^7Hx-1ppfQ4)F#J7WM}0^a2I~6x9g&@b2vg{Q~*m?&{dvN-9YEtMvnj0Z0$W_T*3y>?YRa_aNNR59AdO"
    "57hnyB{Ak35dR+u)@Q&F8u#}Mfhp$s8uShe_S`qoWc=jW4f7%PDX-4)>+c0MCj|fW5yRXK7!DjTR=xls`7t5c85`XR^YuyQqXP>*2mBit{R9!#*%#gm^TyHr"
    "+t}*m1qLPO2j&^vEesUm`uhX;&+_x|>l5`8?(Z=y{w5duA`k8O{QTk${`%Vf^XM4)67vKiHPi_tG2-&D_$>Y*98&8YB`FQkDg43($+Z&S^Ardi=KA0esCfDI"
    "2)qx|^bfZC1S1{D^5+l>1hn1(F(xDr{rUv^7XkPM_}%*gGvNaMEZXrA@9y6H5Yf5n{s0$X^cnvA1L^wO12zHk|M}?c|1f_a1NJi-;2`V*5C#eE6BXbQ8}SnS"
    "`rQf#=J635_7L{p4(svj;^6Km@c#k*0J;<NAVT)>&>0K?^3FI7?friq`@tLs(enZ20w^~Y$<YKG?+G#(6*mh$;@>M6?hp?q&j{@)$RDdP;~2~p{zBf=_8A8P"
    "F$N0v@7YT&>*X628QUKE+!Xl{0|yAu=n2Uc_{}N{@f6_J#^?Rv`XBlANip*z73=&1^})y_`6u`0&ItJr(ESwj2ox3~@&w%T`6~}N_V5Pl6e0!qG!Ppn?bPK8"
    "2N@g%0T2EGAk!i32j}B373c^BH?#ye00Dv83idT?90K|H4Gspy8~h&45*_pX7WU;84H*XPE)M|ty8iwU5BdWB{{{pN1q>AlF4+6}&jI)D64C7X_VoP@7Xjh+"
    ">i_cq1PB5U7zZEu1`ql9{00~9`1k@84gLfD0s1NP0~rYa>I4Du6au!;_6ZBf1^EjM7ykJF>Kgm=75@Sd008y>_WSSq_yFe!4EP7@4i6pp`|$$t?C$av2NC`H"
    "_1^~(x9R>oN6sa>Gi@RJ;Rzu65YYpHA@k=aX93+4-74|m73T)}3K0(Y2=W*0+Whkt5grW<`40cc83X?C`wSTt?jA70@8aJ14Bhqq0r~^eDi-qt4o>~?8UW$^"
    "<-hng`}O%T5+V{F0}l$g_yH3Y=kom#2i55P16l(Z=Lq!u_W|JQ^6?EG<Mi+D?%(zX=N%*5?(^Q_7zyqO57jUp^V0-P%qkcF(DdQvE+Pjc`TZ5lMb_}wH1P=F"
    "9PkYU0@)f8R}9JF?HcGn=iGrU($ftMG65Lq3<qoH>rV#m3k4DE=@r=bAPesA4+6~;&=@2rAm}#!8Qu&8+!iu1`uP3^CHeM21QGZc6r2R+0qhoW-V!7HA^yu7"
    "`|-`)1^WoT0R!0+wC@K)2P^aw2HW@$4c`nB&kz0D8}BGJ^5!ieC@})``t3K#+5QgS2OYNM*zoi3{^-c}yp#eG$@~#OH-SJVLOA4(;@PtU`VrQ{F}0_jFbe<j"
    "<P8J>{u8_n9zFi*01z8K00a^r9UlAl0O?Mu2o}k`$@c@^6e1NM)Zq0C>j4AC2_g0G&ioz;9S^`4ItMU0$_URI@cIfbB?{VJ%@)D`aOEme3j!xQ`rZ-a+XJmT"
    "zSIi?8BYT5K-Tr;>;C=y&=vRH4j3>N@CM%Z>h}c$<MY%d2=MC|5CGdA5ANjl6#(n^!w%j9CHXBF?f=l-v*`E%6aoPZ_80i#2(I=LDGSl_4)*Bt|MU0s5cmQm"
    "f#whO0|EQ~`~Ml>^9lqL!sP(_>*oIa00R^Y3IF^6016ck+3yYo74H@X0_gh;3jPxO%mVuC0`Be!1?c|x3Hkj0_66<u@d*P84ha4B<NE^#5&HV+8vq0O`vC0("
    "_yqYT?gjhj4+{?0_W=$5{QAWLCKTuY9pmQ!A?*U|)5<3yjPngWVjcu0_7(LV^C0>f6XxA30mtn%(EYN3Shv+9x4{<QM>zV@AmSbF2Q(b*8b{(d{Q?U5`OEhx"
    "4-8og_WlkNx)T}<9v=4g`{)wh{1q7X5lrLdFZ~hvBm*DiGe|2W@e&~``wY|n_3i-<_2TLK?EMZA(dxqA8t(1~00sR2==B%U0RaL0;u$Lr{sboj2+Q0I`5D<4"
    "76{?" "?^~yCQ@-FBJ1?tVv@(1@cC;1Nu`32_*|Mva>1O!wL8~)eg7w`q}?Zo2>4#xBn^!eD|11&c3JW=l}<mkW4;`!rI?*#DQ_Y!~e1N-6W<^c-#)avyB`t<4T"
    ">mAel@cHKA74<q7{rC_T8W8pN2M`MB1@sFK+V>Xi-u(a?2j~DR3KrAe=>GE-3-I>}_v|wu6A|Gf0NfBR@8<~T4+#W7|JM55_v!!y=l2)d>;mQm2p$R2=>zrj"
    ">-q8y@D%B}5=k5N>;S(!_#ztqAoKYqzYQP!`u7wI_3;G1*#{i?1lS4M7>e{44gDAVAp#dE+42DX^9AAWBkJZO^9<Av`}y|d85!^QLlNWd_9prT1{(B%6XYT2"
    "#q9(B1qI9f@y+}d?E1YH6#XO;>FnA82rkzV1M2+s8uabk0{RBu3J~br#ufeq2m$Wm-RJSz75n}n5&HQV8uAw&3=QDt1my`GAI0|w6e1rTCpV@8;`9l>G(Le1"
    "+-Y6`1znFr)#(xwC*a!R4L>FFuHxb!+touH4(?" "?6+%@Sp4Eq`?_$Te$6+R{({2ABt{S@d$3i|>7E*=sV1}WAW7UlRYEEvrA(Ei}(9VixB3gQVa2{S$#?D?zt"
    "(*`OH1Ow#@2g(cb=gr#qB`Njl3HdiEFYW#K022>H2gw%_CgJ@5+z$@a6xYq?|MCO{=OYXV0utm0B^TV=?)%~zxyR)ySqC2;|Lyt(_TD`K?FS79<N^8x3hxp2"
    "@-P<*9vRpF@E!c#0O1ZF9PAho{t)B#-U|{U1Q-by^$P45-Twk767{sz1J=an4H(_~{n!EyE%pi#?(Q545e@C@66rAQ2mJ*L1nJ@M`vef`>iHMr3xC@6-W3M_"
    "=mZKE?iK~~8{;hd_y_6#^A7sp2>u%P2@3Z94gd2R{_*Jy@DlkI{{;o*68s7M8}b<V`}+m?7^t5XI~nQN4gWvoA`d7`3kC4a2OI0<7cVT!7tJ#c91H3#2omrS"
    "D+~$mfA%rw?)LN^#0p~Ga{<`O?if1=_WT+E1`7us0pSea0s-~(4fyB+2pbUbAou4N7y=Rr5A@l|`rzCHsqhC4{}TG<+7|^E3Jx_A{Sp5S@Dljr0RjLTBN71`"
    "9P{G?2NVAx_2=~$1O*Tg1^eL#9`OX}0sbHv=nVGW=L-iC0~q@3-Ufd*)ZQrS7wJ<G@+A-f@Ane}qy*yd_Z$%Z0UHGK5cTZ{3G@a291s={5A*2z@fr!~6zc!^"
    "IvWuN$@}R83GMg&`33Ls5)26J+~N@u4-xnK5&`-K1Ni9e1P<u?C<OTk>-PBM?hq0N{`?LH3iR{$^$-&Z3f=b$1p@#e76}Xs=lT&4_Y(FO^!oVn{}k*2{t6HL"
    "4Co9E7W@MT_4^a%4F&iD{L=gvP3rRW+wTS=?v)@F7#`3S7w`b|H~fDawF)5`8x(Wi81pLg{PGh9F9E*}Ao%4S_WjTj_xIrd<?$B+6%z_3M#uRdJ2^o7`uqeX"
    "?BN$73(fX36z$aiRQurc75D5O@7*5{_2d-#77OAr=)~f-FYP7-^aCRA@G<)!^%Ml_3mF>y68PNy?d$T${@w@M-zN4y@T>|J?;_nQ{_FAO^XUZz;Q;sD`3C#?"
    "A<f_I10;wf`2_eJAuIhk;@$f+1p^rLIpN?09rGCK0081PMzrz@>$D#P5cc~J-2rPC?hr;0+7;|K6Z1G!4IIuL78cnY;p_+n1N#92ARN^J9vk8=`5gBR*!xWh"
    "2LB=~`t|)U=QINW_y8t>=ltB@!_5H;_!f3IMJYV#Exou25fsuR>GvI1-?iQK@aO>e{owcP7)=?<1=HKz8%ZAt?F;?04E8<q`WOj0`2P_9Kk@Xru8Pmi*7O72"
    "CN1LjI_&)Z4+P?Y<N+x5*aryz3=i(`FAnYx3)C6s688BE3>EPF6y*W!3j-D3Djd!h8}IN000!_J3oG^e1mqF?" "?(6OO9MT#N3;pT-|M~>+>J<_k4fF3J6%7^M"
    "2Kw;|2m$l{2@E6V3gQwJ{~i?d3?T;S0TLbz2PyRV7WxVc8`Sdh@&oen@dgFz4*?A869)AJ9r+Y779RNQ4f-MEARy_($L9M_9+2(^{Oj%)@0b1p;|BaNm;)c{"
    ";{f&hA}j^<)aCUbBMj-o-yJjZf&FXH^)2!e*EQ_~I2GOU1{ojQEes*$3F`(NA|wVC{sjaF+w?K_-~Q~dKsV3=@aFd{0Soq<H_j_no9M0eFzq7o<f6_4>&g=G"
    "BNg&10`v|L{R12A2lxBs_5Kp?&*SLn<q+5g^cDgaA=nT04C3eg1rYQF8y68A91;}^EFu58^%Vla1C5dUL-PIV_#f8iJi_@efg`mC{Q@Nk0>A$V&g<kr<qa6#"
    "75n1sLhle8`Q`Et{GR<WDE9~5=IZe$3()%n1>_A6_SpaX2=5F69wYA__Db!}^&>3~?cweQ0rk@>AKvw-86Ows6zlC9?&SRjAoN814EXKz>;@VI02BBW3jF;0"
    "6xi@B{pkAn76}K);qoB}3K-o8?%)jr90C9D%h>(o%o-Nl-Tfs6bIE#|G}XP*68Y-KKo=!A8dK@tm?uxV+9ycrJLtafwJPK|1l%SF#_G${J-g`b9ueBM6SDi*"
    "3@cK>1Q@s^&l|z-xF6H=AL#PAL;3$^@yTE4!G8oC_UZ>7*B=h~N(#>TgIovyClCPX1N_V=-MR_6ru!QCx!vac+8yD_4K4}%5(FnkLj&9I?=2kX7)%fy(g66R"
    "|K9Tu)%GPZ1TN^`6(2vV`|b4u5tAV{@eW1;^eGt%`A~ls91QkO4Fnw00|NH(%n=O*?-CRmB{d}*2?E&w-w^Nf3m5m&5&Y@X_~q>G03Q|t`}!maE9BSf5BK`t"
    "^(zYr{Rjf%9tkN8^!oD=3nlFl3h?~+?iS(9y7KHM2>$N`02uQ97zrNQ0!9bb2=zDv67mfD-3JjI4df&52mTZ_FZvAY`V;;18W1Vb*!&F<@&B^X0}bT#77Fnt"
    "B|Q%VIp5m=G)T?a4f7Bd65I^?;xE{N>^}e#E-Bdm5=Q*=C@1t48vFF_hcMs~8SnP(8u1<!1T3%q;myrK-yRO{1=tn%*Bm$}1u+x%3J63f2jl<*FAfec2_Fvz"
    "(?kRUy*}Q&5*Zo$1Q;a@AQ=112_ydK1S8QNE$bT};}Z1a;yLR09QFX@=M4E8>*n+@6Wt3F(F83D6%gs{3G^TZ3l$p)`X>+;=^C%>*UkF?80_B9;SnzL#JJcc"
    "<{b3{;mGpdBtG}g;}+wxAH(|z9z*;n=?AsxHqj6p&=AnkH1)?4{~Rb08%K!v0|y7%5&i)v`W(vt@*gbZ<?jma84udIEcf*zN8Kp@Brx9T3<>x@0`{^1*$V^9"
    "@(ugo{U-bR|Ml4ffwI2B;0Edl`QrBq3-lWj%n&0IA{zew{!<Oj2lN>g672om((>{Y)C~p*?<oYZA@b|y^851@5&i(~_5tk*fA<*u8{aJx2Hy?e76uL*`3>Y4"
    "67%T-4e#*{0M`fe0NE=05(5A1>m>U72mkx<^6=dR`~c?y<OBK~2M7!T4g4Jc`}6_v`33;?0{-SF_yY_NEeZ<@2qXy!^78ug?-242`~~>_2n7H52oVhd3H=QP"
    "00jpL{SW{A`|kx30}JL26%_;s@cjY$^7<A2|Mm#|`w9mN|NRH|2kiR&-UI~n_U!8}3NaD=_x$tgD1k8$`sqU#FzE@w^(q$Ztqj-w$Uz+v_bLVjydLeP&dIhK"
    "0Pf&w?)d@-6yW&b-46#C+rS(0=<O;23JT@~{S@=kBOLVR_5C9FAsQFy3Fij`<Prnb4b}Az_!eUNH5DQd7ZddJ_rcZ&4=M@-9vvL|$JZ#`4)^WlE(0O=Df89t"
    "(E|DT`3&L|+Y}20><{?(FAmlz>j%p6<K@}P6AJbo{|yNc2lf=TB7rXV-O}_$S?q4?|12F!*2Cf`>HHD)3JID9!O`)#@c~dH+$<65M_LY5>@5Kw^7-sQ@*BWB"
    "3hMqY1l!-Z1uYKy&kO<$`QgUc{Q=?)>Ey`{76}ms2JsIj9oR+~5gY&N%K-rX^x^Ca2U7b12^%8h_7>jV^!E4)``!xj2paYC+wmJb<n;^%(<TZ0GsM&*1nJk+"
    "00=!P7UK8;`Q6zL;Qj0*0OSz=GaV0@7##W#DKpUK%Lp;;@*CSI=>qWj0R->hDHi4XC>;y(-~;d07YP;D^?&X3?F|zP0rv>^?Gy<-_2}#AIU(K09VFoC`|my6"
    "A`a#S;SAIv1MnE%;`;*`3H#OqE#cqx?(Qf62?hxA&hN?W|L+F;`snu#F4OGb<`3HX69f1Q1n~G53j7V|?JW=D^$s2z8Uqy{^Ahvx^zGl|`||(}6#W0&2k8SX"
    "5EuaF!73f~7wb0Y8X$$jDGK%r&{gX<(dcClB>&$0@XQc_Dfh$19~t8qA==vd5)ttL7DwJM;sWuc<Q)+*&@Jf+)khHS5F$GP2MGY_>**Kq1=8^75fU38+sF3y"
    "J`)#FFe0@4>;6GDD&pWQ5$D7L1t#|j_BA2)<%iud^924G7!K&<@hI=+`2G<A;{^2s`1#EU4do>I7V|H}|MeIxPU!R$%JMJW<{=E{?nofs;}ak*GEbcZBkSxJ"
    "0afN9n=uNnG%FhA#s@DZ)Pc*>5$*^p0}J~7{vg9O7wQEDLgnlQ-`x%yK^WlR3H9#c_TbG1_GbAF+Tqg1@FwK80q@%F8UxPU1Nh+-uHN1u_JQgd#;DW*;0&=7"
    "?&|^l2i;LGM*OGf?)L)^AO{ia>K`Z?9SF4U`649&_K!sw^ECqi7XtDn042dHDDvnU?-L014B))lq89GBIv(QZC_eH8%o`2&_y;fm7k^?v3j*O3K>r^e;x8Z&"
    "V6N5m(GB7Y<Gnf!70R=h<Teb~A46K#x7g(m&MpZf{ru4B<HRHvy}T+V6%#Q~@e2e98tWn)4hzS}FciPo-pMd{DdktZ1uyUo1`bfb<>c@~=MX3V04LEW)VTLZ"
    "CovN54l5E22PYH)5%=@{*6{M{>-yXY6WiVq^4$v|=bAA%-{2bazeEu-S_JB++V1r3el+pSq8`@%_z?*T4Q0?&QsEXh+#U(!-Se{p1ivaM>f$NY{RSGcT@z=g"
    "%}xK=$0aku+VTq1^c?m4`la{A5fSwiCsa7#9W>+4NfHV7GWp^m@E#yj^;lo-oB9&p3@QIL0nFwL`rPc&8vfV+3jPiFO@H_gC@>Z!Gy5B~5E}>%@E05r00SfO"
    "A<_N^4?Hyl1s&!Z^a&-?{MQlt;Q$a0JQ@|r7w`WIDH8nq`|=9%4@K(}5*r5S4fF&U8sPLA2nyE#+za&h;pG4H1MS}X5bE*%?C1Cj5D5kP6aw?{2MHz$8-W4_"
    "1{4kO_2lyi@)aWj`t<+^?D7u)69)ea5cdk%<Q^pO0Rs#1`V0m35Ze3(1LX<-3JdQH^8XqR0@wTY_Z$}a0SE#G3mzH^00#^11pD~)_wNJg+UWog^Y!iN_VxM&"
    "1pf6G@B`@u6bA+E@cbF_{s%AW6a5zc^aJG0*(M|1*DDeG<|qsoChP460rCLt%@tA+>L2&n<|XL$<o&Y_`S$(M57P|o6VW096zmV@4$AKcHt+NY0{<J?{tq4q"
    "{Q=+v)FdMb#r6lo2LBci`~3<9;`sO6!^za$8VP~+{@?~D5$+)G>iCK+=nene+Uo!J{OslP-1`Ib9tsW#0Q(sU3mX^@1ry`>4EFm52KpKH<`oAO{_^(<5*G{k"
    "Ee{U$^?~yK$@29ib_4PG<0&Z(2P5f3#uxhY3E>9Q>F-kC1`aS2=gJVx0Pzmb7!&F~=qcO|2QKs&83_Ou01PJ+5*7Ri1p@@~CFc|R1O^q~1p6x!?BfR@0sQA8"
    "?epIU`t|tWHZ|}A-0JZE>;~ls7!wir^X~rp^)dP{;t%or<?HJ6@D&05_zoZr4jJhlGb;BMA@D8i1N#30008C$?+E<{9_#G>A^rR+_YeF8DbW%P>!juI0THm*"
    "?GE-L7V`ZV?-%wZ5(Xpt2Imkn;nVyA`~nf`80{DQfAsqR`uq6%?C}f_=qnTm`TPV2`U@Ng`WXid8xIf?+5!ap1N;FD00;i@0`vj*<^u}>0S5&D*yi;0{{aO1"
    "`uYCz0Qv+H0@eoq;rki?|0V|i=M@tL00ss35dQrI2>tyE4E`Po3GxQ&{RRyA==uZrCHwgA4Fd!M3<?722>0Rw?;Ab_?EgXQDCbH@!3`q#)d{$GC^!j$%alep"
    "Qr7h4&;%Ia`|H~=0Rq|=8U7_j(%G{F4)yc?;|S;?@*CjrA3>ce@)F1m3H8VLy#l>7K~VzM`s~LN9VO}X@a!HGR4wLG_VTUr{@>%$JX8iI_66o8|AP7)IpWmD"
    "u9OJ%^CSuF1Qgo<?(6*h5~~kz1rQ4nHccZ8yX`d3FWnOs>KO(l;}HrPA0FWJ78C>w!q)|VBk{Tz_Xrsz+j%JJ@&yhs2?j0r==~5U+wR`&?AQDi-tYG8whaXH"
    "6UrO*>Hz)D3j+}XGXvrL*b)IB5dsPV1Q-442?FpK3nk$T`Ucnz598n2{rv9v+aw7m@$&cO5exC^5cU`cBijB46&3;&=Ck4!4yE-d2<8CZ59kUC_zmR<@#6mX"
    "_5%;%-v9Or{`bl42>Ay3`ThPJ@96jl;r$K%^!w)OxBeFv)PXewJM{+u+ZZqF{Kx120>>#_EcN)_*arUhKgj|A6z%v2-tw-_>AnIJ^q<z+JmmlO9>5_903`f{"
    "7yA9w2p!A>@7ep+3lI6c?+GOp68py1_S669Bn$8h>-x&@@4Yv~)c7I$_4*SP{RQ^@{qp$#6rKnX0>m~33E1!l5)tAX;@!a*?HDlR_2MT3|0)s3?kgk_1GNkh"
    "4(t&e73>T0BGvr)Cj=-dDk2jXaw#V8f#Tvb!h*Q*%+V4c^1u~s`}Zgako)!-872!11O)F78wU0T67cO4`~3Xu0s0a2Aqxu|@CGF15cn1f`wa=>7zr8R?d=l@"
    "1OgJ^FbpsQ;rab2@(mph&mle^0}dw@;^_MRIs+mi0`~Il{sbKa`T-3qG4dVp&&Krx=I`v^*&+c0_4w)s9y&M%?gao94*nqwC>tsB1|0|-`1%Oy8~+j1@Z|h2"
    "AphO&=<fhBE;Qa_@#s4%1|ZtkJw6B-;u!nX>FhT8?K<!K7?B|F^XBWx0rwR(<n8$s`|j)p6%pGW`r)}mAqgEC8V>=?B>fv01{*360u~0k(ewKK2^Q_{8yX7B"
    ">f{F*O%(Fq)Z^AG`S0@c0qrl{^$;Tef$tg=|Jxbl4gvD}1_n_57Tn_a0|?y_A?Onn`Vs@r#Nh872>Rp4^yo11_Wv_18ZbEc3hwXX;XMZg83^_i=?)^}?(#z0"
    "_c=^O{7~!r0UXE}1^D>44)izH84=_=`S%Ll%_cSn0p>c!@!{?b1@d3@76~8q4b%S^-{%|h@zW{-{^9HC>GvinGxGfI6e|AV_W=O===A8*@cqt#(C7a5001-^"
    "H00*{>B9IJ4lD-z=}Z#ZHS7L0A`adb$^6L&?<5%V=?N4dFBtP2^C#EJ4G}#9^8oSQ6c_v62j<@J<?RQ}@b&Z*C>h=o()|fL)RPtrCJKM2#SSFW1Nj#?ods1h"
    "@DCOd^Y-`f8b=BL(cLN#`UgDj2f;WK{}T%&AJQJ@{0!<5@&4-m8U^_E$ju7y+#2Q4^a~R>*!2)66yWLb1kLx}+~@nY90}n8`{0D{>;fAV948U`1j_zHEY|ug"
    "3Lq~Q8TB6~@9h@b`u{}(4=V=eBGTtO0x&xL3K!<*_y-~Z2<p)T5b+Zc5&i7}0tXQP6(-?H#j3jzOZb8Q7Pt9^pY`Dn=tkG~J?" "?Te^(Da{0|Dj_2dgzJTh{&@"
    "L=3!w&KI`{{Rq1<!|LDV@EY|2Gx87Z*AD(I4+Q+={09sG?%vP|3i1mF7u)^j%=8fxTExpQ7!A?{^%ATZ9s}O+2kFSs40^XT{@v;&DF781D)81a2kRdb;pZnC"
    "65izu9OlgS1`rqLF75U0+v@`d>gDOVF5Cq52*JQL`2!FwHBf;?r!>GQHNHoqGa6tj5$NQkhymYZyz1XF4&nFYz!(|e)BOn;g!fC==pEd_{p#@u+%w)6pcfdy"
    "2>{y^&yCCh`Xv<j{{TG(`{WM}FV3$F8u<s%8|)w!53K4L;Scoh1qmP>-cv?163-k2{vi{@58T%w-t}kT{xdiD5i(^>@)z$a<@w>|7bg8H5+e-c77^_q%iawR"
    "_4w`!6C4NJ@$2yP{rc_Q`~~^+011Ee*D*Zl5GM>p{s0Wi?>sr<)d=GV9|95*(CF;^F(UN$7a_g}>kaJ=?DO*a^#%$HANdCO-SO-*D+~$y2Kwa={2&GO`xh4T"
    "0Q2+n<_8uL6Yk@-<@YBS5d#a|<p&Vo^8FX*>nQu<_aXM{0k{VM2rwZr=?wbn_W9=x^Y<d~_~IrV*$OiE=lvl4{|)3G@Dm{u<>LhV9sK*q)dlt={`36=5*P;W"
    "^!*AM8c@nU{Q<ka!8#=d4Eaet<nj;h+S%zT0t)C5`Z)av_$TiZ4H^|1u*?F;Dhu|);1J&c@%!5O82D1X=<6Uw`T4pC^cx&T+b!VxB-<bn>fZF&^8ywN*2(JJ"
    "9uqL%+z=MX_xtyyv;+I%fhPMD*b~?<CB6Pg=M(|wD<~=QHWl~^83ghc2;}4L^Ss;izv$iP{sHjo+T7^^|D@~EBoGwx;PCAD1^L^$_YnpU4gm4^@%r!Y_5=zE"
    "4HXgHHUSv}3I7BM2L{^w><tYM2K@913k>+&=l&HS3I6x@1rh}U_5u0|`{nlu_zM5+{^|`50O<Ju?*RGa@e=U_@(KG8!~L$g4+{$LD+c=Q0T2-a`34mO8YlSx"
    "B^C(==<pO+D<{%{@BZcl7y}9kClV6@`2YkD`}`I9?G*w1?g<AA`UnIC0}2V{`tB+W^#SVf`1|w(8z><Y+XxlvGF<oNtg1rp^!`0XIs+{dAK3sr-|O=76!_lp"
    "{Qd<X&)MlPDjoj^B?R%|DiVJi<p3cW689A+<_9dX?eEnR0t*!T>=y+3`{MQv2l4A1`V|ck@%IMk`tai@>E7=-2j1}F9{CB+@<#_SGTY1O>iP2j3n2;d_$2)b"
    "67>N200S8P|KjiUA<_Hy_zvai;t1^I_~Z2j5diiA0tq1Y`2rCS?-Bne0QKhr5z+wcpXd+LBJK~r_xk<m5H9)8vMc)Z7`zPu`2;f6y!`<RezTbm^4hfd+r`@5"
    "C>8qZ@DUd91S4m-8-e!L5w8OF_1!1(_YViW-}UwX|4OR_uRI(o%M=aTvOc-ht<2i#-4gHy05vuZ`Nb5=<ICqHFi`&U@Gcze2tx_Z1<dh5<?tf<6yewK#R~7("
    "`rq~YELi_o<`6dPOf2LA{yq2f3n0`V9M%#573dKt3Mk|K6YlRG0rT(34H+R7tAPO((EkML4gMqaE)x9)1RE^}^8@=V`tuwa&Fk~~6%7sk@)8Ur4GRJV)#vxt"
    "3-I~^0Q?OIDgq1e0Xz^C4f*E_`W6c3^XdKw67&xR#}obx<NWvfApYMI{Qvso83g_c>Iv%)_{HfR87%k@2mkB)=Jw|0@%RAu^6T>X^8N$(`1$no4FnSk@$}*g"
    "59tEu3;GEA0rkz{1pof`^yc&WBKm;{+7A8b8Xd(0^85n~3=`<p?fu#E>@4FLH53Zr5a<ma<Pzxg3_1?vDL3K?_4f4}(=p@y{rK`52Iuq<0SGYT3GLeT3Hkx*"
    "0So3fL+J_a^B?8|?D-S~3eW@V>OB4MOC<^4`urC16Z+-e0}%Z3_#ylw0Q>;dF#sj-`T*PJ>*pK}`111y2oU840sHwG9OMi8{0Qa>`ULd;@%z^W3jX&5{_^kp"
    "2<-0%0sRIF2IS%lFBAqJ5e)s@>Gsdt@B`%&y%IMH1Kl6_8S(QL7wZTd2!GS+>j5CS2M8k&7*zxH3>z`#?AHV<_4*C?<oo3M{Qdjr4D0*)00aXX=<x;|@B0T5"
    "66X2>7!dOp{sbTj6c;M^BpWXw0t_hd0t(*X{TL(I0PhOy0rBe%`1ltQ`_||4_Xhst>;3`_DEbia4h<0+8vzy=@Z0|V75NG82J-g)(-Qml<?R<2*ya8Q^)U+a"
    "^kd!Y&-4JF>GBBc*5uUAL+s@C7+Bix{YDP}MBe-e@d5b;%l7XH-}4Lf+~@2E8RRkZ5HjHfv;Y3(+x!O9;Ppfd=o%pumc{$#G~XB*|4#J|5zJ>D3>?eaFn{zd"
    "?pHwa1^x~t^W*&I@gxWwC?VHKDlu6WDDf~w0vjp(4<sfY5f1ZC^$Hg^0R`M0Dg6uq_6!jG8Ak;J_7f}55*hQ`_a`YX1A!sTAvxle{RIdW(nSC~FW2n+c;4*l"
    "`S9rt4iXq1@bM4)2EqB)C<g4p3mpa*0v+KQ9qaJu0?G;G{^r*aP6G7@;}GKz5+3ph+5G?@BKRc^+4}1Z00Hss<oN{x4IcCl4f59T4dC<&^#Tv)0~X-v0O=mg"
    "*YxNV5(EDNA@2I|^85t@2?_Tx^9A(t0P5-N{vZAE^z!)z1qk#A6#fwh6!HHz7VqKrB?<}V>;UE!ih=gy7sb!<4(QGTCH?Q@!u%%L5(VWR1^WsD(GK(gLJ$A_"
    "3L^vYG#u{g03a|4Mi<hNi2M2c?D`K02KD+46b1+F9r*MP9|#%!^86|d%q-446Z+!g2Lvn^2H_6^+g}&__5S?x>I~@V{KvhZ1o7-26b=#Z_wUB-5$+8A0_*kj"
    "@bK8?0qp0;3Hjdr1_cue2K)T~3m^9h3+WK^;`h=b@b3cxHbNfykNw&R+D!ls4;0DQ5Fy^|5w{a4Qy54;EFsJZ3>h#I=^XRF>mmp5@%H-X0p$Su6bcmkD%}k2"
    "6DjoT|MVH-z7-4nF7O-_75EYk`Sj`u6AT6i7vn4WAKLc4{}ac)@%alT@dfCC`|&OY|0DzV3k;6~;zjxb009vF+7a030_*?x59tXp`|<@V(-GbC3H`(O0_)xS"
    "``hyT8~p_E^%)5n^&Ix%8zlD%4e##W<o*OP{6)+j0=hLYWB~XQy7U0dF@FdIp@S1e!`&nU(B;z-AKP|bfd||i_v$JOAKp;VI?>~#Eb=Mgd=-dJGV=`)BK-g9"
    "CFJhr>JRe+#{_>C+t}&K@nG&i4n}9--TB?g8sOF9HT%~I77qo;7wN|_4!;cx>izBL@B{h+#z>+K^6%#OEA!zKBO&Pa?bQe?1OOQW0sbB%5Frr#9Ptht93Jrw"
    "3{Lw9v4P_vME(i|6lO^U=Dhp#2<r^j3=t^}LjUF>2n;d$0l?" "?=FfjoI0T3+=|Hlm%2m}uL_6h*!8w(-b2?75c11lmN@Z{6e{TKrH3;F}<`1}s>2=x-)2>9;V"
    "@dW(R2Lvzk3LoV8_|WqG4+0Ge1ppBk@J2KG0r%Gs>n!>D6Y&!O{r2nm?+W_=6z&iH3=sSS6d?Ba9OeD=_&wDA^!xM;5C;77^yUff1^)*F9XJNa>qz(i<`(<@"
    "`R)Jl;QRjA_7=+jC;k2zAtMUg74`!3`sgzG1PK-UO!w#O4(A>N?9m7i;Ns`a2mTid>-+f)_V(x72>l5A2l*Hn{pJYu=j=A)00s#L`xN^4@ALcT0_6Sb{_F(a"
    "e+K^l5d8lE{{0;R1N{}@Dgy=U{Qu`00{#2{3=;PV0}>MrDew;_0}t}}-stB60vQ7l_6Pp}4-6&p`0xPu@BIe<|K}ti9{vsG-z5V95gz*$7y9q=JLJjTF%jti"
    "3&Hd8<*pL@@d@t=_y`Lo^c(o}4E_H3`Ue*6Bk%!%{u%V()*ST+7614OAqD>R1_l2G?)u~Y=N#PX1>)Ei_65`&`|JMg5&;JZAPrDL>HHD(3lJIb0>%0k_1yFI"
    "+2;ES9{3Rm_ah7N1_T8X6d3>mBI5=9`Ue5!8X@x-`~v~}0xk#t`sMWRBMJxq2^jAaEXKetCZQP<0Pk-)1U~x<_%ya}2e3?m68kzn#j)(d3=aA8)FSQY6D#il"
    "_~ifz?F{wb@A3=<_uc&F{{-m_9PT6w3l|YA5+oG;1tH`E%l+>fI1I1g7w+ihngA2@8qPNn_Z|xtDGSg)_#7o04D$aA209rUy$`(^{ZtkZ0}sv*E5;lX-0lGG"
    "<rXaJ;>`^80~GfI1Of2y(*!Cu)4liH@BtPD74}O$)8z;nLfF#3gXtjKC{P*=6D1`pF~Zl{*BJ>bR4%Uj)dVQ+{38A)(jyle2-DE`e-az*Iq)L};q2l1?;cJP"
    "+t?i;1^wRtDI^&a@ebYzHRJI3Ap-Cc1Kk{zJ@V5C^zk17_ZSZ4wdo)078T{n<`4n|6ae7p^JM-8J?BWs9N6L)`1vUVCFU>*>HzB``voQD2InU13<3ugDEi{^"
    "`t%I<91I5l_uc^b+Zq&36$tR(uYvC|N;i1d498mt@Q;}P{x0w_#{B*7weclE=~z|%%p2k*5y}14zwI*r-n2f^Adep67mGSYGs9K+_ca+u_Yo`_@csYa)fG(5"
    "J^kps1sf*>63Za&`zJRA(Ka9Q>*?I{;?)826I2uH7RU7c8T|7B1_j*hEfyjv-rfY_4BPGl3itK(<?#X}`VJ)n87t<-=l0z#?j92*2;ma@@D&UP8x;Tj9R3J2"
    ";3x|d-0A!i&Q{yVFI3;m2_5^(8NNN!{IBg!CleVx@$A<GzYX>G|FC4Z;^w#iGp9GmCbQxV_5URQH_8Q+2O69JE(Hj`mEPRYp@#m<3e4oN6zdkwf$!_Kodn3?"
    "8P&@4n78oB{>2~G?($tW2f^y^`9T;P>Mg$m<+aVS5xe{i?eP@iHW>^f83__2Oeg~dBi_FFI@ufm85!K}T;K>y2gv9cA2}TX_zlJt@An_}{_zM89T^4%_x39;"
    "1oiyk{`l4>6x<a&#sIqZ8}y_F^BJ%P`y3+qwg>?+^~>ac@ez#X-72_8<ssZH&e$XR$G6r2<{<VWBMA)@^CbfaHv1IlBr-V{I2j7-5A5CD)-@Rv9SQF`4LKFk"
    "`vnmJ+5{N}7s3|Yw-40Z5EbJX2?O5z3JxGE`TRTU1>NWFCJO%T;Uy6e-Tm?f@Br4|_24P>*#-b53l{VZ5Ah5rL<@h|&gRkUHSkUeJmm-O3%>wVE9eK4;{*8x"
    "`#`w+AsI0TLhUl{(gEf71n3d{1+DfS>ecx7BL(;-{XFmc<P=2t_!#UC@&gS00rD6B4+jkS&h7|3<L&JeH{KP~^F=Hx02&7h3^yt8Ckp)X2qzcq80PT@`sErS"
    "02c%Z;v(Aa7wzK@5AFBqAo}(S3EuGQ{0<E56$SF&0_Efwz5xyn3HA^B91=Jc;lA`8Nfkigv1+RVx>7MR^-F9B1`^--sNPH9T>1S#(9z=c@dUOE1myDLA1vbL"
    "1A;5`6$~QR^WF@>@k|iR2=cY_3Fhm|W3lY#*!L|oLICx~P#`=yaZdKPF-sk+1QF=h3BI!G2L$ai)Pe>8zP<}1-rBVUk2ACwD$f!FGU^@n_D@0^3hKHO=m@Aw"
    "3@gIG&pPzu5U2kx%i_ct-_<04&-@Yjq%IBT?evwj2=ngICmHDL2hxY?IjbWS5arG-^C>UVDK+Wh;_4SaM=}|`{~-+$(CXwE(%3v8ue{?G?9lt$4?sKy3P9)c"
    "(Gu$D4)FaUe?j?GCrKXy8xHZ`03P2D85ZRU>G~rC`YaR*@bwq)82$<e2=W&${Lb<g2-3_6>u3<m8AO^m_6G7JDjFUEAqyG?^7#ex63+7rD=P}i|NQC$8zZCY"
    ";qwCK0u=QB+2tSa6VwO&B@6%rfyvxz{rVUg1lSw&x7y0h8Ugwyxfdt=9y2Z(0w_QQ+4<lP>>3RC_WSq{AMoAo?EUu82j}SiMY#gf<qhEV8wLl)5FY3Z?dbOo"
    "^%WQk=IjR<)(Pm{C+Xb%`1=XrANCCh)&>v)>(PJ7rRDeA?daYM0Ri_H94g%yD;)mlBK!0A@e=p@2KEB()(9FK8RsYn7CGq_;pqSJ777~q_V5h~@D~9P2^%2o"
    "=n*+1&ivaA6%(Pw{(m7N_0#tb;`bmP0p%1SSMT8X1}6RP^c&sgyZq|bNhuTx;`|B`A_fEA><0`K56naFEF2C1(IGA%4)g5&?cCS(-suGQ=Jplj80ano_dg&)"
    "(j3<24eZbi<J`sE*9-eq2mKrT)c*_>3H<{Q_2~Qq4FCiC0sa#B<Rkm;=l}Ee$MG8bBK+y|9`oVf2k!juBia)I;NRu_{w6K^`sVw}0Rj!#GH5a;G`FX}&-Q;u"
    "GZo3l6Q&ZFIe`W81}YB|;=zI!+~3F+&*R`N0P`x~4=(QGrxyd+_}WPr7(nEs7$Dyg2rBIN6#_Fe2mUK57~%}=>jcdO73S#|9N;7XPXh%hpg;KI%hVJi|Gp&u"
    "_x#uS{0<Hh3!rKB3&AhnDf9m8+W8707bPGP@-Q(#3=SCy2L~8D0|q<#_x=402O$Ij-VguQ{R!J103Y5SDFXltHw~AxsYn4SB`O`}0$d^Q1J@`rt>YXGA?YdR"
    "KKeK84hS#q9p((>=(d>re*`rG>l5t>2J7NP8vs!D>*+Z63#$3O0sR;a`1the6)P$l*DNmX*0=2k$gvRH%GT`u$mFR>`|NibgaszH6y4tg1O7AY?gP9F=Nl8)"
    "5(*3i9tj8FEAa~r)&~O})*bly=K>?}AQbi6-W(4j9_HaBDkTjK9_8s8+!GuO{`TJo6XyOA{D~MY6wV4HCh{Hh*)axBA`RLO<_r77^A^+j4Jz9C)!^ba6))8N"
    "(g^Q=`xXxX2IMI1{OsZv>AL+23_AeVCGrmp{RtEV@Er9D4e}NN1|tOu!weDR0NV~L9NG^56XyXY16}|v;PUwu7#Z^H>_9XL6~ed<|NRQ`^z!rpBMJK$`w=7b"
    "=_Dx>90~#S-_RE38VBVK@(uq82Nmq~Ao>T|5Yh7q9tF!0rQqfwstMY~6ifx~GSMl<Ci$2W0@&#H?9A8r5A_!os1d-S*a`#>4Jn!d+nw|$(EkPw2`@GA*8n@("
    "=ok$4BSIqfIk<mpD97*`B>5K%`9mBqFaawH$_o-4?zp}FEfNMW2p16MBcK=~5eSF#G7%Lg>?G74LD}&Dl?" "??6BB}UB@!KHuvj?Rl7d_C)BMQ|A1TE|kIV&T}"
    "{{%JP4c@LP@*~3iuFKID!87fwyznCW$TrA5qDmLK<xKh+;zmjuO)~-tF<24!960|P5jrqI$K2WY#3&sh!_Xqw#^Dy)?iUQ{;^dJNM8h>9JCr0U2wko7zz03!"
    ";ob1?TMU=ZB+yeh3l<I|6)f}+IS2~s8|1sR(gIn&2p%XoDG$u*Tf-IY2q`cp#{Kx1C_@km`35=cB{|32;UCw;Ap{TI*e>x5BJLIRHx=#Z9p<qNk{z)*3+VM6"
    "CIV3wNYv^R94h$f`2&W)CkYM481d-b+wk7ZI>QkUCRZ$B643m|^4CHf3PdU!C-}|=x5f<B!rd1w`zZkE{4MJt85+jn7W?Ko;t#zX&LZy-7RJrR1cBk#yA4F+"
    "C>rw_%p?625LsjF?o~8d4i!fi_7~#R<`V$^7E)B<#t`W8?Y!Cs&Ep7B@e$k-z3a}&DZx+D12X0};W6+g><!=Q$skD@=F>0b1}8-2HNxXP?ff}Cfj1V=0Ie1G"
    "wEe&+IP&8f3;xgq#v7{v*&hk{_w*Dl93(5@%&HbJ9@HJ{-1!~}NF4<)>+}Sq=HxU9s0Joa`OQQ&(i$KV>kZ%yx8~Iq3-}xVPYVp#p(ff3C<yhY=HXQdAlD<v"
    "M)eOG0#FOO{QmFw#4F*(-Z4A;Cm15iHzy(E80!-U_7VTxH|ypc2lzzYyYmXf<g?IMB;eOA{v`hrDi9US_6GnP2<_G*+ts~k^z8B8-WUKMs^1YaZYuli<?Z-C"
    "8`k0vKE~N4_y5%l9S>LzBnm}L`WzAJ1ETrV_8;}b$}uL@K*{_<?<F6*<i`Bb@gDf~q_rbbK(86&|MJ!kGu-3qz(>RU?Y~400{kZP9WD+ZHdwFM=OWeJAKxhH"
    "J>K0F^#bYu_AHS`xEeM;HU-`X*D@Z!A?5kr<gw7>_9VyC5#b!<HI?`AIWE^YjwC%eD8~TpuOS6J*(?(QCgJ<@HVzm4BO?jf-udynhaKK1rUcmG6AK6>6&d~S"
    "^XB{#AL{1jw|^u5BGLfVD)KWe4chlN@EEnl<kAWg4oT<;ODhZKIw2zUF)1$dDD+hqUi>SV4<YU5A?6q+C?6O&$Mow_yZ<u=_&TKfNeI%2w$20wN7U~X6$}Ld"
    "Hti1lJ;x&u@g*@v1sK@g7~AU$)EmDJ+#Uz${MZ!}0tW&i{Orm24D#yZ-vFuY_$B@G*b5Q)G4v1v5d0AT^#uId%mCc{<navfA_U&Q=<59KCk_q+;~6F$6!-i4"
    "=H?7C{vYcb!UFXR>jdoW?f?Gx8@u<zB>^7j1Gw$)^84!JE#c?W=Pjw@-Mt~~QynAi;w~;P;|J>)$r<+t2MGZ^*y9flBMbW|9NO3jEdTcd3<@mT82aB00RJ5E"
    "e-8;R)5ziL{pj}FF5}u3_PG({2h-I8FB0K40p$MA@!tLR0rNHv7$OBDECCYtN$CpX?%Em5>C^rL4I>fv9sdpy$*>{buoxQ$B_0SK!Q}V-*8mS2IMG!28t*V4"
    "@aGi>3;XE_+xq27;QOf79mU59$jqniEe`w~48rO5Bmy$o%Lpa%FX<YFBGUcr^d{R0)!(7}Ch7GXx7Pj%=Bxrp47?N)=@=a#38wq%^Y}pt5y|rJ>k!ft9O58B"
    "2NDM2{plYa)a$DO|L`L92khnj;q437I~>>2_2?x4^M4i;#>eV;+Xvpk^77#;?#=MzGz=8|<>JEw!ZbqhMdcpx&Da4jH7-duwk)LB{tX+s{NV8Z!4m%E3<%-n"
    "`r{5K4)Z=H2Kh!0JM|q5{~{wPNEigU2nOHh7Rfmc6d)evG6eMjEWjJ)&(y;O^$*z;D<2dA9z2=N`Q;h|8Yuwb)41C6OAz428uhj2Geij7$Wgig0^Swv(>U?D"
    "4Gc5(T;J~|0Ttca4$LAG78Ljv>G&k{{_8#zCLI+GytNk|Qwc2k?tvZG;@|%C<lZs=8Xi5#?dAgg7U&H4*)abv1?Bzg*Zwv1E%rGUB;f1|-{JQ#>gxab9MxFY"
    "3+Np1@BPI+vl{{2HOu%vMi&;{Cq(I4$RI%3PVnr;H}44Hd*iSk6$Lj3A3GBe@(>Is5Zw$V3IHJV9VsygB?bQU#{0!Q(lX`vBr7BR<@f*d)ffBrH~ugA&(h!D"
    "*fZ=R-xBNy7Ul9DO4bn&AR!0$8TJP(1UBqH4*KW$NfjHg@~Q{4@G}Pt>;~BX^xOyK6%5Y@82if?^%A)nyWAf5{uA))AM*S1DB9B=C(qON7WC^5^aM2t?d$>r"
    "{wwI@<lo!f{SOA_05uucPaZ1-_srftD)j~q5hThJ1`!Y_1RyJ<74Ah02&f+R2F4gG^Cd;@)#Ml}2QTmm0v6rn)y~=);@3Ci;|19uVG;__BI)TC-sKs|{4wbn"
    "u<H`*%oyn8+1d5p3*gTV!rTHr=I*!+1jg|V$maD24(r!DA|=K4B@`R==p_UVCq^$J91R=`5<mdi3V{RUB4Qr+Ll7Yk91H>r=sM)&#aRDf?dRDaSj+j}y7d=3"
    "0PQLt{qir)KlBjM7ufy6`sEk&C_};#HBQ_k02BcYv;wciKE&<n%iH-r)icbw3o#A7|K;!$P~gEEN#Haj_UrpnGsn^4SLZ0`Lhu{|^HTK?96aj%1>hz6K!UXQ"
    "H4za1ES&n?9MTT=E$tHSF#0Rb^8f7d%n{DM1`Ev$=2PMy?IqeP`0)P!LgEtv`lk-u1`f``<K`2*D*I9V1^p&QA?e!Z1IjZ7_1}Lz^ZDKb2}mQ{APDF-=<`1j"
    "$3f!g20!Hq#4X|Y9t{rs4de>c+eYUW0@+et+a5CD1|hx*7B|}c`|BXa?$c&d_aG+j_74=?jq^3);Y;u*;0UzwFbme!2=?kIB?0W*u?Y6x`0$?3G5ZS=5lA-x"
    "Hsk#H*FWg$8|)e!CLAl1_sb6zHtYkBP0`TR<q=yK`s4NK+YRmg1p*362kqR{Ec5T-r6vLF3ZzgUC*4^|^8yPl-O&;j^6EQa9WoX%4%W@J)FbcI@)smI_0ZHM"
    "5KFzx2NU<s<<QX`)H`Ls8tTmL4jdWL-x3cG`1u3!0_gYs@81xWK+pItArb{gX8<+PHyG>c=?Vb%+x6`@%hL+c?G^{B>VLY(`yk)h=n~l?3Mm^x8r1p|?*<?W"
    "ff(1h-zfRs8PeO(xfJZO2OH}R9MUNADjMSy9V$oI3kwk1J=4)4-T*(l56b2C_S-Md3NkS3-2e_T03O*5&GPy7v#JsTIo<mPu@4sOxje-h4E_Kb<{Qc)5fKF*"
    "_zeL685B$jJpDFa<s<#?sUjTw&n?voCfx2v$j@jE88O?~69M=8`~f)r9~tcB|G)h?*aR{c$teHN5C#Kw@dykDASKiY4^t;u^WpU3FBS|J@!!Px5Cj0*1J(5r"
    "8|S$H>+-n3<lq47D;^0c>>I`S%kMe@94G7m3)uw9{}1LG?j5<$5bfSrCIy>A?&0{{EYH*l__Z4HE$G<*@(SA?E}z!8`Y+z^>h>Non<VWD?F!vB{7L}>2i7kP"
    "GvuyX>^(^^urWxa&hk6o{sa>X)*1#N9urss7ws|o7vLZV0!Icw(LL`n>qAgD*wXy5(9kOd__5tZ!ZQJ?8}~=YTA|(}_i)YR3H7)9%^&dk^78{WADltxC*8Ld"
    ";Su1z=_3u}0Y}XL2j?h(D+I6Pcj`mFxFqY^118uYx$Zv#^Ct4(%0L{5BmMO$3`yk5|I`>7CX~wa-Su+a6)D;26EzFc-orl;&*IuI2PPH#<jC&x1ko3yE*|0k"
    "y%i#6p&2{l@FGbM93B+?1uoOUINkd``j-K_0GWE9GUn#{+yn*MGWGughV$qR1@-T}f9E9a`{L;MKo{@u*ZNNE@aPNgPU!3gOa=PW5)~j91>xfAM;Ht3KSe(+"
    "9tqqT>LKUmI1nKt{Q>+%*#h?i6WGeO8Zh0-0~W{+@(kw!{IV0w0t5d00XHhp#qrGXF4-Rl^5nw_$|~yu2rC)(>#W-)*Z%$h$44#i6yLG)69dB${xJqW57`g!"
    "3?J_T_uc948tw=z06f|zPYL-RBj(=-0M$3*;{o-{^d;KO1t0a#RYfn?4%-O@MB@wVC(Y$U8!k=+0~`e})H%<j@x}b%5BRDsFABXn0r|lu5F-ol9ufZZ;{eMd"
    "5(N-G_3Y{+7zz+bVk|8P;n!8n^DXxDR}Cvj>e%DS17j)*6w(RHlyo&Y{ukKfUbs6Dt-&cfG|5J09tNfhKMyxe4jtU-CKwXfF3i&e3FQv%2HOd=2nrnc0huu<"
    "9v)BB<kj!Z&i)cs?%<~D<_Hxn>-`ob^WL1Y*V!!Q^x+)>!T=XM1?#~VM7Gp9BEKgA#P22O)dL_P1j64b6<`Sd?fk2YX)QVYf$vPnCG4E?3i;GKV*>}*vj_6_"
    "`8Dj!_&NIeD%#8TMBM5Z`c&T8LJO=*85AZfzup)9_1_jZ4Jjb){1pQL;OS4=1KZ;>?nx#m*6TGo-F6`U1qb*Q-u30v0Lf<b-3}_A^3LP_`_AV$&;9ZN+sq;6"
    "ss0<>5v&r|OXl|l1KHU(5M&P><s#kW4*+@A_0j&MR{~4+-37o6=o==-x-RF)5dO0@vfL>W3=)4911<c|-b*+HSilV>yuKP2=?2!~DJIDp{}f;Y&GpSV59G|k"
    "<=PS<AQ&42^6Cus7_}Ab@yPkwM(!9x`ymL{0@E!OwiK@L#2EM<>*@yBy}!vE@~tdBG9^j)=2TSdEA-Cx4bJzp1ML6ap19By%LY6$1KtnD8S=^-`VH;_|GW7N"
    ";3okD4<-xQ`u4)-DX;SbI~F=y1P47K7~U<x74`7T@hb5M5bd;V2<-fr1=JcNF!&!m;npMh2=e0UE&u6K-#Y~1_Cy~P4-opdz7e8I;Vt*oE))*-5DVJ=_B|8z"
    "Ox}h7nmJf10Utu!I4kzf=({EFAvn?k&mkPyq0buNWii#o10_!f2=A3E{Z;%C5n?wW(+Cbf{W|8-67D@U`MN0ULlFbOG&7$|#R(4>3LxeN9QqE*HH+^_{rEdq"
    "$RSAn%t9HxN6IYv@?ruW1Q{3d*BAC3+PM5E7Bzt$iV*z!`}X9cJMI12**e+&?FhxuMdJ(=8ubz&|M25K5hMfg3&$)C=mIky^-T>6*&xpWnI_>o2nsM1<=;x}"
    "B;V)j0?rT+0Mg~u*%CV3;wl9x7Y+Rv#MAHm0`fEJ8S%?04jRH58TJPe0>S_v=J*T}4)lQ?(@xPcBIFDAD(?3X=_f1L5)2>y<JS1i^5pm#5C*Xg3h<}P-=^bW"
    "70x{{2HFC*`MVzT)a2d-&m;6H_XZXXBLx%c0}Dgn>FxgSCAa(mAMo%M@8+!*)Alb&3;iSw=<@9*#{ByC?C;_GCKL(f@b?V8@-Q;~D5y4=;q2}54but<Gb}6w"
    "@g5@46$$M4OBdAs)zu&AAXWnxJR<MU4HWq5Cj%Yb1Rwq;(D1t-&h+u(CfNNL2`(D)QP>9$;1JId-3TTDz4G`Z79bhr?FZWYH~b*j|IQ{3<KhPD+ur;U{t@}s"
    "4G`+`Ik@`)@)sD|6f+0!?F;uF4@efu%G&`u@f{j38S(Vt0QwKx`p+5ECnq1k{tz4m%>o_z{R!gm?gSMP@)QRT*Wdf~*ZunS4bl+$$m~fiu+R22_6VXL0r}Yg"
    "^)T@H=2ZA4+wArf0{$Wq>;D`g^dK2DEiDTB>hCj17Y85l|Mc_{_Z<`bIQ<&%==2~85gq9vD)koY4FeJJ<Kt2N7$VNp>pvYK4)=c-3I6OF!u$^l8X85#4(Avi"
    "01qME7Z0f+1tb9^;wjkt=kOEg2ipn@4GaS=81f$%NchVC5b*gOxL5`WEUoYO5A($)212gp0Q_6Yq~HVW`XLDy`zsw3@e$tzB@pfzIwlnW=MDfM2J-v<r50oa"
    "{`M8tQP(`O)ixXKBM-o*{znvL4!&GR2b&@T73m-8^EL1i?nNIsM%z{-4nN)u_u<7P*xYN~4&@^mB@3=AL^u}mQLrx-$L+$Z82`aK@D`pk%N@wi+SL@*=2O!l"
    "6dyZ(8Ve&{`S>=;91s1q>h`}REaT!$<3Kdo_X`6PPxK;MFjgX*z1pKl3M}^}=Gw?jr!D{F4;v%fA}a&?$=NIL8ZOZySUC#r!seq4_dYlE@hScp?+NHMiXHyD"
    "&)1(;>6#tZ0{9s41RB-o4iM-1;qV0~;`R3Y|3L@{CnVAHboKX0-kuj|)z{_u&im2*V9YJaO4T*|=Ha;+(7Y+$=pH~m6h@&0$`fZbG#EL$;lc7f*ysr<_yy?O"
    "C%FHC)Alm_+e+{!APIHnGAJto`7Q|9)1jdc%=o!CSJ3?g9`g;w3-iGM@-jBh?#&qf;qpEa_xLI6*cmPCE7bJ>#Iga;9Nruz{@e%d#0e17`c*{w5W_wC**+54"
    "z%tCD?g(4h5?=2;`X~J+A_Vo|r9%ZUEeGq#10v(bJje<4AH^$K_Xsh+M2{QnJnW}0a?0xP${MD^1ou4%*KX(`E%LhJ-sd+hh!hGy$`K15jy&)s^jHkn_2|ws"
    "3-`8j!w%R0`UwBqANBm{W82d62K^Bq;}1R8IteJ@U>NiS>LK6)Pu1e>Lme2(Kix9O`^*~V1Pa~?" "?#CAp2O$36EUD=c%?I<qGzJz9%r*P^G2#lxDcbEXy6f4r"
    "6VQ7VOB*EY?=A)x`9V0%X8#$)+yhGi9pw23FD5P#>ge&y*3lmY5)k_V+z7xMf5-;-3@`-mJJa$0)d0&kd<ydJ7Yy?e!}d=*<Tm314CXMpJLuj95CIeS{~bcs"
    "1_%Ni>eXbl@Fo2#8`IYl{u2V<3fK?n2pazxAGiF@=DiEUF$Nz0)x+@6RRjwZ(%nT%2jnpM-9zP|9pxw{zQFei^j7*AHp*}s?(ikx%<TYE$R_#9))iy%toO^~"
    "E&j+tHU$O}+CZra-}B=3G|DCQBmyrJ9|Z)RwaM+M3La+&y9pr;0xrZP1N<E`#>L4l`vLM5wHo{o57P^`>DBNC@Av8R8rb|6@ks`yz%T@X{syn>>%`+TJSfxE"
    "?fU!xz3cy<(8d%R5DNSt%Hg?Jx&Y|z6zmKA83W`rvk4JkJQ3?6EBg)><tpG5126>cLiYRNOc(}{&@u?y&*0?u%94;0{0&Uv14>!N2Cz3)2lMegAR8zdx6cD8"
    ">n#?aX)ZRt*X<J4B;U{!=<>4u?%2I0D#Zgc8wn={?LN>OqyXpcq!Q2u(!2TRF~<M)9~;u{+_);x?g1b^QWq~l@~^P*)D6Bi4IJY*xvKCT1}9kYOYYrM4-g>H"
    ")FBOMKIryX1l$Pi;n{x!>(2i5+y){74=gDm8UP&d`cnw#Fzqrq02LklNBHU&2jB4s)0oQqD-r@w*CEL1`6MMo!P?OO`bXjVI1D!qBoFZtAGaV@!5_@DGu1~|"
    "4;|_E2odNP^YaJv*e6-f<0R(>9qvvEC(9r85G)HuD)iI6tS|W0+|;KpQv~@;(f2edHuw|u(alRzu>rc|^h^LO*UL(O*e(advC=6<(c=BMASc!A4Cwm|ur&Ej"
    "Gp#lBo!;^Y^#dXw>`3Ln)F>GoUIQ$$PaMJx5l;qI@>nXpOX~jh4I}vsCABd6)JFOTk=F9SCkgpB?jy+d1J9qe1QXa%@F45JupSpN2=~w9zWNo+^40V>@5HeY"
    "K`1RO)(Uq+(m@o(3n~92>G#?!$G_z0J=_n(<L1FjFfJMX401$W`W6Y@=lI`;;LhI$I=vGe|2+I9)@Jn-Bu(8Cr_m2T%Sg^22m`Pt0sc|f5E%|MsRkn!`z{^("
    "BugYuTLQ`#{R!T@#|#Vk+r$1PDeU{`^W#|*J>sm{FxTbFBLojo5hw!uN*DhF0xam}*8#*16wd(Y6C~g88UYRUA3-0Nff&Ik5&Hc6;LF$@G7u!zEb`LO_8~|G"
    "GASzt7xD`i;O8j@HPs9lI`8Ba!w>Ge7UvZt8R-1z3kV?FAUFI&2=ONN-3|fv66+xQB@_1@5mD+a6w(UpHoC>^7WEg|7z7d&A<!KDsKx~}K<g6?*WUII@+<%I"
    "<v|hnCF>y`1_?M0MBxJB<Prtm4D}V|?(WdT*Y3ag05kdjA|?Vp8A-0gOhM?<-Wvx@`ULC2;RFKQ5H$ub1_M*^$S?d91tbd;=m8MUBMQ$A9HH|U^$;E9?*<bK"
    "6D8LvNu}=|&jr;<wD*M|`|S_=(Z0@D`zh%j`3YAXMHCj~8dC*g!u|x}FE};=!ddsv0YV=bTa)?" "?FbSuzyWFl0-Rx)MzS=7`9qHo-0XO*c9NHf7ycZF20MZ8!"
    "C;{a_C`Ycl1OMPf2<!|!KNOz+ED;R}I}O{%Kb{}@KvX*UuJrTx>HNjp3kX50=h)rs;^ll?rcEAI1syU6>F7cr2oeg*{>;E0CoaM9^#Qr@>j&kU_$>HX^6l?2"
    "{VfKn%~r)M)X=!*%c9iy>MX`H0UuCF!3)gB>j?r#0{ae8PV4_q3i>X~H}gUds3b`S=PFhcuT~fFEeark;}%2s4-m2h_$TcY{ptJ84pY?f4cP)Z83fS*?G6e6"
    "AqEB94iz;34-5qi()Se)KPyktwfQX#C><~d<J<W0t^E?t<KFKi^9S7hF9QiC<Rl40?" "?M|@?79U0BJtM-=otA71UTdaBiIHa-YwJt+}Rk|5bf<E{`~?B2>I0P"
    "8t~cS{c{KM8W;p50PFOb;uF{KETr$l5Y!y}+!!=40vZWS4OSZi`U@h>3L*dZ03$2}B09q5)8F<mBb`0D3h)W~^c@X01Rf<7><dcfD9YhG`~31F5m5yn9X0+e"
    "1xY&=KPwIU2<g!We+MA_H5?CA)vYZB+v*tR5*zfw@D&f~?;-XT3GV?h{@fS;1NZC^>^;>I1j70i0Uj6_;|~$m`5DIu=@<zI{_^k63k&4*8Sfp|6yXo{<>Mz4"
    "65IalB=8LY{w#m~{2BMw>hUZ7^z#=aDeg5H5HB7F1^)6L4am_O7u?eY2mtLg-{KqP;{o+5C>P%Z==2r^8Ugg^^8Wwa4b&U~(K0svFc%vo8WQC25eeW51q}KD"
    "F#Hw<>IT*>GZ+Ha=qca}BMcfJ;wcdR_a*5O4(}^9F8K}Z2O<ge&ll<U@DCsP(B9(-_!Aul;3o9!0Y4h@=q?KK$_w@B777^>_R%Kt>ni`v48GeW4)QAW-`^_U"
    "=-33=3Kc3V27%PP|G-2u2t+OezXT)W0@Ts<97gUkn#MjoryCn8nf&h|^5q@;?CUN<Mb^Uf4gD~=4?#D&#@z`f!3rDa_|wTqNBI&1_rN~i*3#VX-T6cXa@-^N"
    "%-9w7(;Vg2`S#U0<@xp92Q9PDEBOE7+Y28@5D6R{>cuHU`W^!N1M40ID@Y>};RoQ-_Piu0;t<#j5(o|U@(DK$>O{OM8Ajm@@w_bj;^zS>&RahBNe|u~*}u@|"
    "6Y0>jCIlMb5bglGznRawFzWU69U0#vE%>$;%<FN-swqGPC;b)F?+Yyc|12G&HWb%J#`fA34dC_b<ue#P9`y*x5C|Xd2n_0>A=lf@1ozkE`s&`w1l9lA{KViL"
    "83`gP%)|-%^U~ZM>)PGY=_@m3=>N<wGc4}+-|IaF3D(Iq0YLxa78(53)+^tRAqy%({sItEFvg=H0n-7~3lF?K?aI_RCFblhOBtos2G_}?>*y#+>(<){78fD?"
    "1@+AN>E{C#?mW`jyBsXp^dj=+857bV1pW>3=O*C*DIp*ge=sEv{9hMaO2aYK2r#fZFc$|cG9dNkHTez43hn+p0p$P%H|_P*9`<t`5z^+?EC<^39?ksX0te3F"
    ";0X)|INs;++ac=3{R89^2IlSA;^^rJ^(6%E&_wnk4C@r*$^Y~s(kl4usxaCj@NGIrAwlHf7Y+pVE$Q+DJRk}VLpRLr`^FR+^j|aaFw5~j%>Oj#0nqEt>^S`k"
    "7w!A?HVEU@4)Plm&i~mLEbRa7)C21o^7<nd9XRnx9{29tx&ID1;1k&uBw8T*#}fM#7V-5Dff@S-5X3J-;^Jj047d~7$n>-{KQ993GzQoa2<^V+#v}geObV$q"
    "<-`&y>IV}zDG~S%LdWt2A`kZM^uh+{_T%l$@C73;8pPTX8W`N*{=C2t{m}Ri_3-K-AR`R2+v7s?1nep4Bpv+WK;#DH5D*yA+y5T)1PkTq|JK*m7C-qW(IWrd"
    "9_;KO$T~3Q0uBt@PvQhR%*zP!Dg#6C;qxXO{SeI1G}N^R4*3TRQ2zfIPZ}%m9{S-21N+wp4j}IzD&r;-0N4TG6afLp^&|eaGZg9~-U$&Fvj-O7`3%()3h4*_"
    "^YPi-5Z>eB3lSUM84E)6*W~x%8TB9E<lPYD{}nk4`p-x18Td30#DC%z9q9xDHs2)`xBoQ|^yTgJ+z1jQ+RNOd$q2{&tN9S;6WSaO(8~%Q=KmGr%)I#$5gI4d"
    "Qz91c4COQZ2M6l%=lCY?!2BH~`2zzd5AE|8BM2xJG3)dg{x;_?()aBg*Ztr7=^q5}>8eHK1HbPR<k~g*6zK@(I1U&vG3(p*3CY{{9_0875d{jz{0!s=<n;Bv"
    "FYWV46CV!o+1LW_0p2znK=KU-8Wq_GDHiuR6#BUl&kVjY2?0F$`q}{y5%$$30R6N7A@mpz>H``B2nNyX{r|@v=^5<nC-EWN8TIn<9sM%v90%{?4eT^6;2{P6"
    "=`0xN01Fu{CCK(F`0oz(?c)a!-w*&7MDQBw80h#I3ljSw%Qiyc=prQe;R6~CF9!V(^9SDx8X58QBl9co67l~F7TUxN=GF!K&=}?O{q5T=C-Mge-wxF&Guaa#"
    "3>ob9|LyGZ^3Len^AarvISTLuxgrhr^#BGR4<vy(4fx>l&Ls{ABm(;Y_45+Z4f`eQ@dX$`=m{F@2n5s=4g0bL<^kR-0Rzwa^b7qb6))2l|H}sW`W-7D@bJI&"
    "^&A<`2KFS~@YEB5zsEio@%s1s-P#ra3kM+I^aCsk{o)4xtO(Qk>h8_m@$fUz3*O%M7)1F72O;PBAremo6btYY1PR990MY~bFdzTb;|CQD!UX*a(^mz`>Elfs"
    "FaZtm>?Ri@>HgRM>iYBb=<*ik{t+z(r4Io200hVn0_x}{y!+DQ6w}-^@8b0KGx7uY@&^Ym_#FZ`{M+>k1?cHN2>Tc`*w7*g_xtVU4g4AZA0-qP<s|a~GzKRQ"
    "0VTH+9{n>MJya>_@)Q5&<_-bT!TjLT$r10%)BWECy~+s(JJjvk9~lNV^|KBC5$Y`Y6+y=J4j%_Y932zs{|FTm4I?2FiBc;L{r3R=*17}u+1>d0{`mv&zz!nj"
    "G9~j!$s^|?_Tc&V-XHxFG4|W~62b$|NFoOw!88sU2Nfj+*AMb3*XSD^?iZ#Z;u`@a^Zn279tvO9Aw#9S|0LTc8W0{t0v7$e>og|U;T#yb^ZCT`e=g~$2L!><"
    "{4feR!!!UEx$OhQCJ`bo7WfAvGXO3d&gmunNetNe@&xfY|1R>&Cf))3@XM|fJnGs_6-L+ZSp*W;?FAw^4FLBB61?E_@7^6Ey8|{Zzo%O-_*>-|_w~R)4<h*w"
    "8xGV?FbE&G?#=rn*V35-E-(#507J_$D<8$;`#kgX%wr5A`v4Cu<1EwFItS~NXdLPMDLDr}w(%|u;H;TN;t16#sq+oPGGh3*6b9Zd0^_k2{P73(683YKAKhg|"
    "4*KN~@V)F=;Q{OlNW(G92QIn<>M!%szw^zjQ%$(r=~)sd21HIh4l^Q7yAqq!(cSO|LH+jy1tb>rxg#&lG)Cv;KKLj70_FO+0_^Nm-D)`M_zV2qVf*e9&HVxT"
    "JNNcEK*0_g3<(tmy6O!zf7baN-xLY~tvSfyxEUqk%LeyB^p(ghxj5a%@W{H`2v6D)2pj$4HK;Z%6-DD1B@*xX&+q#f&`i(&&HDY`J^?w#A+!4)Islph;1Sjz"
    "&@cTT{C~~m5BwlIN~|vQ2LNM3VKe3HIT;fQ;piFn)xHP)5%0|;UiRei>)rnB{yp;^=)^Nd_A~nF>HPH^3fBkd-X8u9@-GT0^Wqj>`vVCo`1H{E6)6YyD(KVF"
    "2ks>ZDbp1hFIT_hEHf+#;O_qfnF`M<+EwfH<h<Yv1JKA;!tvxX?)BZ|?B~(hFi7(LXgDRa>gV_P75+mqE8ZXd?*qpBFa$f~+Sd^IIWRaK;p8?15eyXHDpQmF"
    "`!n$U3diNk=_(xP`~LLz`X~GO_dO%`_1fD7|K{l+|1ALI2`cp9>?I)%`u+UE*z@-IE&~P<2NC-1^Cj%x76~dC{L=jG*Z?^H?jR~A83Nf%{`Th!?)x$0@Z$*`"
    "<J0~G<p2I2`zrku8(a4q@iX8sJo(=o>iXCUCC~jV6!!l6;}AXRHsLP51@NRR%?I%KE$_L{4f4k$Lk1-D`MUFeF#6XK{>Umo2f`EK-0Kbj85RUV{{9jH79IQ{"
    "+$8ML=o}9YOwj-92*}es05!$u2=Ofp93S}L3=s)G;STKe=Lr%p^cp1;*%|i_GY1Ye?&%&F8VmvXRu1h46AHy7<ohN{<LeVU2p|v~{OVRB3<bps&Fk{^4EpuZ"
    "0WBk7{y6*{A@T$Q(enr(Y80&=BjpkE$1n{mOAbpn<mk``_VfD^De>Oi6{ZA1@Cy3FQ5ERg5+>(4DJ~N6Jo_8VBM~X+{_nxb?M(bu+PoOmx78;s_Tf!O3pEi5"
    "a0Lt${uJCN4(#3;$$|I-;wA^uKM&aF%QyBT_4+OEK<L#?#s2~x@(mUD;@k-7V>9|7E$;Fy>Gu=d@fXzoA`rvrtPR*N{TBrJG4=TN=MCo9-^B<O)F|T&{_p<C"
    "15(}_*!C;$1^Ue#tK<Io^wa(L9N-Eb1SlCN4+G*WMl03^`WExz4nOt$#}NnJ3hVqFA3yRJ9bW>%1pWgPF82s6GwlNd77-=`-8t^;J<t6A4+#qV3+hkg1MM*l"
    "&FfMu2Hhn-4d?;!@D;-Y5ckRt+c*Cm_*v6i=C8xxDMaS`5DxG4@#@Sj0@MP=1nt_)(+~6m*&cu44+!<!H!khkPYp@o!v+TOW(+3R7788<@fA4z!O<W$&FwMv"
    "2I|-r_T%67_3cCB$@lAWEFRxCH5mcp&A9dWzr6?_H~v8Z3g#*hNdpz`6CD0b%>63?2_hXF_(MP12HNih-uW}=_XjS}==AnM3-`v(y8H3e65`<L?4|kE{qYp;"
    "ALIu1AfL|5p6@GQ+wJ)o4Dg~4R^u(-_wDGx3=-wsD&^+_{0PC>2>1oW>-`ECJ3z?aRR+e}N99N6I7p`jF$Y@&90d6)=BDx(|Mk2?4C^hj9!~Y}H}CrW2fEt#"
    "uHfJ!%L^Pc-39L76Y)><%--JSuMQE@SH2At8Z14w-n-~E0zF6jvFZ%d57OQdBU1J9<<Q_5<eKm94Lu6w`3(!?sP5JKxH8E!78VE)@#a)G?gkea=YIx=A^{ak"
    "9?a1R?ez;q=JH4X@g_lE+a}W*)g<Z;v>z%TG%NN+7QEKXz4;LQCkFN7{PqAW)Yl3+5+ErO9H<H_;>Hs3-TC|v@gFGS04J@~^h74=9wk0P$>LW96afz24cfXM"
    "428YUL-iU8_WU-|)Ziyq*tIg{*eNN{rv(ZPEkPI2``^V4=uy24+1AGX*b)vD99IP;6}?0J%ElQ10ku9M7##!{6Z{b8D;eqX<5m^K6U5;S7!B+TCnl^J`ZxqD"
    "ATb9U*s8`L|5+XL6%FCv#N_||5%>pE`sX9#G}JN)AHWIX(n<6P0ra&F02mPh?JXDc+WH2{@hk}lMcIEa^7`T&DHZ}VS>2tu01D0)4No67_R8KjYYV0shxGCY"
    "7a{K;4DY)##~D@%{~o>sZY=!#C%5OrH3!og`Ooq_$+<|%E(|pSM)vFjw=qj0%;$mnGf^n)!06k|EnEHm)W<&7-t+vaJ}wd@)DqV(|NH*M^3~J=pK{h(PHJ83"
    "@d38_=Rpt+6x;mp8p|FAmalj7M9M1T`yjvE8W`mb5xTh-_w?@ZHSVbK2<cYa53v?IIzBW9=M+BXD>?lQ#|Q}Q$2OoY*tuS$8AdAlVlwgx{$9ls2@vVv`}_|f"
    "5Cq%*-|OVsFbCD+?<OAd$>R{x%hE;_$45K_GZ*eN`~57n?&k(j=hq>)ytnKR5%0j@5T@fF7|#nU1t93~=JMU+6}s5~?hFPH`xGP)9u4*6`2zge`NgbR74G5N"
    "+u{)tGz0(>^WX*l?d%9D^Vj0d#RT*c;}8|RAR-aBNb}?1LL2Q82j~CQ{KF{v4a45zJ_pePDEJ5%Ztm*W@9z*Afi>?fA~XRC>l`ff1ob5X``qja07UQV#rgjU"
    "@AT*)%gO2JA=k|Q#sSm0+Q9Fo=>X?DHpma;2>~Jz4*=cE`ZVR%@(nQ#64db2<j&XzISE2n6*1<fMXnFn3>(xg#BS*E{x~7j#W3wB7z8%b3FF%l58dSCLeC`$"
    "`~mC(?fMV+!U_)I0|qeg`QZ07`tHdf-{K(w?-m>m`Vsvz5dSUn*t!iL2q+Ck58E|23=0eI8S44n^ZD{UKPuAs^hfj)6XhWNF$O5d?l$D@=uhb3AP+wL4*Kv6"
    "8z1s4;qAcqrp3?" "??9|`B)gZZ?!s;aQAmjSt6-h23iRm9SPIC_7DELGJ5+Ufx=JyL_JbD!)3>_dBEA;xcH!}C;Nd*4)@dxe`%QWj3?iUvGK=$I$?iC#q6vr4L"
    "DjV|t=<)ET2<a*T$KU8{ks8`9y)+7Q8|$alS{%yo?>jHbAvwI&q0$lD0i+4RAP1A#FghZ|7YG0YEdK=Me;WcVJ^wWo_z)HRJ=?Vq;WQoy=Qh$S5f292At@Cr"
    "`tIS=)7m5wAsF-&^{guA5+=Z>`Q}YP-wG_^pX*Q61K#JvChPaF8tdsC_yWn?E-wy(^#$_9-!TXz@Fff&>)Za#(Chi_(<12gJ<=T99^Uctt;G^g76i`GBlo>C"
    "?Ia`zAlAhvWG*`bB?k-K?l1H`G~M;N_cr0774Y~TKpwc|@9QGaE*>5s=d2<-*7rd#BTfY5x-rk;4)74y{?{24AsP9;zT^@e5#=HY1o++4Zt?&G0TcPvD;)*m"
    "5`q5;nH&=V0p}I+01F=F^34{*vKC1mOcB@sIT*mhB;5}XChxru^xGli-{rda|0z@ZBH<d}Bm5p7LL%K5E#<ZD+!x^=@ZIrF>rn0Y_Uiy4=t%&^D;5zu6viV3"
    "yXN8F3NH#D3iTG*<LUwv68IkH=ky0C2K)yP2H6MB<~}FJ(GvySfhO|NAO9o~9}fFO^eik11oYuC#`Q5I^YQ&4_4yD5;3)*{2@B~N;qKoP!4(m}5d8-iM=k@`"
    "2m1*NArKQ54IA?t^B*QH%;y!(5B@O%<=@#P75+8*>PZdkCek3)0o4dE-ksVO+y)gM<4(@m5e(k-+Xxo#0q@|ZCO`4R80-KkCMM_vB=#rJEE4+`F%SO>5gWz%"
    ")a?Ei5**3}`Q^*?{|`Cb&-3{t<{BXOEB*{35hB1a1wt9+K@RL8-2C6=@D0WoX#(5?3h(m}3GV?g`uNY;!A`4h$h#J|556$^7xU!zA<_En_V3K(T^%3HIOGdG"
    "1iG>eNbUy*Sts@r1vM%o_L(gJw-Mgj$~-0M=gN@MMlJ}<+79*A<I54u)(guq@6O8A<Oe*tLMaC<@b<-6#6vePpZe2$7)C=G390|k`Rp4p=u<%l`xvL!-6R>n"
    "E%)X0fv&wU;1(&#wpXjmi52Jw>AqGl9_+;z765$$B_buy)c0N_pAO~=>&Kur-6l3Z?dToI1^G(x{2U$l@W~elBDft8=e7F^2|F9jzR=kE<m(DYF7FiZL-F+A"
    "tnx8A6anh@qcbEJ&eK635&FFn^KSSY&%3_$I3pdJ{tgdIx7Phj3hO5O8~p(9KRE{k(i!shEH>&)NDB?n+T7^uP1G+FAwB^Y#Q~(}HNFK@$@3-VLkc75wV_ui"
    "2hivt|3d)TJuQJ`&-wo754O?x`QsTNLF%+awAUHU&%xk5=H9+Vq7xY;Q3(eKBIo)J0v7S>7T^xv_Mg|v6-p>EHQ(19K=t<v4IuZs)*BJiLeB%z_a5Ks)bJqe"
    "{xS0KD-0d&rxq(G@(2cwK?Dcj>ng|F9}h|>&p9K^v*se_ulF+hDdX=XDE$V%P$tdw9UKnu{X{|?xx+uWAoC0hB@kft78L4Z)8O_#>M7duHw*=c^%>JJ=s)lR"
    "-Y+XI-3H|*4-hjvme>07-T>voBC_s|#tk&>;=^X_NJ*>$!O-E|3o7w6^BG3R@9X8K<J{>k<-8>s`5y8a_9rt~vMntp;@~%}4*mh};n*ek6&VQlZzbEd_dgED"
    "5I_(r)e71R@ryP+)r)~E@!=UeJF){959XmM&;B?HSpKanBT32P6VcG6=(`~v^A|518ujoH9VFxgxEnzHGW6ph)ezsh7&IpM3J5|y9SI?IH1-$n<!IH(Mhx>H"
    "0{7=058a;r-{Cv&0?W5C9L6pg2LekejT-ax8aw3__sg367C#&D|L^$+1hmIN_1-wd1TF;T&;cf1AVl`v03#0u0@V>#Gvpv2;{iM#8wv2!|K{NW(6s&I2{;KW"
    ">jDfsI4ar?-}D6J%>48H^V#tX00>jm+9oFb<pBl!8|voH(CQ=u76D53|KTzz5i=Z)+#LPf<^#&;_$mq~=?" "?h-5B4D-@BrTL0RZtP4juse9vTJf9KhT71_SUP"
    "O3(c1{NwH}JMmgAB_tNsIQ;(&8tEqXz5N|RM=%5J3dkrE!rKAOLpH1F=Op$u8t)qS>G}}o5F`je&j~CEz}@)m3kVPZLqshi@D}?1=lt*5L;uzaDkt72(a{jy"
    "`~TzL6+$2sAu}Wgfzea|+~4E~&FuO7_Ae^$K1LE24;Ama1tkzW>**K~?<@mC9p=FP?fv!*6&bbA*9`~W!w9fL8yDz8^df)K>jUxA5hDXV6$K9mGtuJ^u=@iA"
    "5<MyXFud9r3*Q7d3gYM84nXJa?<5QNIO`EC`#<st5%D(jH743VQ^o_~5$Q$uEY|-pAST|{#@h<h;P(~68UXLpxcf9C7Z@EK$fnHi`}6}GB^dze$F5Bj0w2S("
    "{<;=S_}um8H7q*UAsFWQ;p558=N}^j@kR*c?DYraIxFVm?Y~7)7B$E8{72#iz3Src_%Hd|?D+=H29vwG5;F_w*ey%9+7tXc7vCx7#XaU6AUU?$58(d~9_la3"
    "+TRTZ`WYb+Fe%5-F|z*L74{>(SlH&_0M_c+#|H7m^ydZ&4%YMV;FsXiEd44xyPMlJ4zlFd_$3q{eI};-X2`he>-#hB#wZAC8VL8^{3tW`5GDi$H46st%og_F"
    "!1m&8@$eGQBnt@n3HHku6Xg3TP75#Q9VhC?>==I;F&Cw!)-dTM@&x%L11JOhJp$KW!+*LL=SAz$G7T*A`zZk4{Vyv95WnFIVg)O$!YeKBM&<u2I92K0AW+uo"
    "2|;bGIQ{+8ChgWI`nfdmwY}&g)Bqj|$|A=X3_1_wAOZg7|Lxe`2kyoq`Rz+KUE>`sr60G~M?uO3)H}`Q?@$R9D_j(w3n}`(69u@Z84UN=))6`VAnxVzGujyR"
    "AgAy(vi!+S5jZ*_5clR58|oHVH_Sv;z3Kxd3fC2Z9tILJ^!g+z@9Gj6@B};v2P~?Y8o~Y!;ZD1_F69aC2?#tjs}2~YBlOi0|J3sr-0A-l&*>fI?Jf;C;RhJ<"
    "+tl9{*vjYcFd_>IDfuYl-pl{h8Z4|O{_7b63B_#_M=AaMAPEbOxuX9nNQ5{l-`E-14c98}NA=tZ=oeTDEvv=<|Gq34>eMw$-wfLp5$ORX+ArM$6E{`%`RDE="
    "G&7PO<=5EpsQCQWdianT2j$%uVd^3dRZQ+7?!(JS7a|_T#?IGk{vG$&CaTgCw*4W|)$0ig>fPl=-XQzc7au&)u><-3Ce$e<7cm#b_(=ys9vVIU6#VfS1OO5x"
    ")+#Ly8|4YK3=gjK;}a0-*9ipU9rwt){Sz4z&qL<y{7D$t4g4|$1`5+hQtiJbMfk%K&7d^J-WblB7W5m7*7!L6x-nM)>nG^<KIpQ%I|;Ar_q+EK-`5d1@(A%O"
    "Fze7g`P|Y_DFy>3Hwfkf{scGn*)usc4+O`7oa-$CJJAQyd$I%aJI=pY>f*02_9X6~<|DD;<QoO;P*e`<V>R{c5&+{b{~N&M_S6Fs)iA_DY2N_ZyEPs);@}5S"
    "-$S_o8om_o9uH9ef7}e`1tcx)Fc;}8>=FVP4gVP7_cjLvIus}hCFsH01^59C77hCj6*%cA5BX@yuk-HD{|fK_9n}0H&-?%9(&P!z*clDM0`SvV=;1Xk&masd"
    "+Z!0)<Nfp|Gx-L~GY;?x0us*D&-oQPA}aR!1_tm6{^%c2JuwTz^CjvRFGu0+Auk`j<lgA;*24@QMiBkH)%+qN5cMVh7W@DX0uKKdJst$#7%lqIyY2EnCG|B7"
    "56H;;ATi+|+V=n$`}RMy^7GXX7z!G{(iR%|@ACcf@bdT$tt;;v@*e<N1_k~I-P0p2<-PvJ?G(Y&FYes)>kG;s>+syi1@{j?ku~=F&?V*Y7U?wI%^vtkHM-Xf"
    "GXFg9N5>@-PW>Gi03*4(O8pE3_!B7rxZvLQ6yNl_-q<z)`z7i1D(EEa;`;+U6#nuhApGmZfhV}|^TV_W%<&Qs)Yb&{9rf`dEcVb3`UfuJ07a+R383ybHSOs`"
    "?bX=D7Pa;A9rD-Y#|S3I1NkxTD>NexEGO$4%iSvY!{!C^ANUL8;mZIex7`3s+Uf`3_8H*vJMu{Q*~s_c2kIl;3jOxlFYpyHAOhYO+SDEY7XcvEJ}BS^JNy>t"
    "7x~X62<+tI0}>+|=h)a21`ibtCKD9;@9XYg|JO?RCnG-=0_q$MIneT^Fa`HZ0x#9*A|nXj0(9N|0rMLI=n)VA#U}*&J!aS!2<__~2-`d>N(jiv7T)a)5$Wg+"
    "Bh&gj$P=K<?DP`jI3z9l*rWwSCJW*w1=!~FAo2^xCj1aU10eke^}Y~67N@Ny*c%V_?*$exPrVA(@;)vC6z1g;F#^@{)#({0?7&kj`0vZ+9vI#|=L0n?^85$%"
    "*VgFBSLWQaZsG{=#x?E^8oLW4NG34u4NK6^83h(VA<Yd06yD-RBLdSO7v}o`R_nq0B?IjI01M13{1DK82ogNwIVjN;CJppDD=!t>07wlA3^o&G^XDQa>ER_I"
    "#X|f7=n>Kn=p0bwIWh{z;p0-qEd|vM*#_zL(e>*P^4t=;2{`}zF{LpgAPL~#*YXnvFnk#+w;2^ezrYv^0t`m!5e3cd-UPh&@3Esp2FvT`1Od3y`alT!5&R9n"
    "<_z}o!3YAb=k?(tDNZbR3)vdb&DsPy`6ANo{n`T6MI#T;@)Hi};KTse8wkTY=sYC)3<fO^4e0(G>YNPp?C4$8`^guhD*hfo0QVsj@MyFG&h`xG*aPt4Ni78c"
    "F)a`T;0yfuH{<gK)i5On0e?d&2JqU^Cd&UE_fHhv$R^_D)hdT4-pxnJDlFa$(LpcQ>HgpO2maN?^5h!{=;nVCC<`yi4)Ne4?5i79yW`i>1Wqa0AIky{`mh#o"
    "``I91-6R4b)+9Lv8m;u+4(tKy{{!Fo=lcT@ChPX^DGJ&GwM{?z0k-Sw<+~B%**uF8`SRWH1|7>TQ|Zwa@0kb!^V<QoFvCFrSqm!gMr+~9$I<i;BGU@^m){Ta"
    "kR16OwfgP8*Y4*XI4&B?HDmzwEfIABI_V}+)Cvxt?G))U0UZ9}9mN&yH2MP_zxpBD#w)c-FWCwP4KwBv=j3i7)$`2F4B*WMEXmaSBS`Gc4+gCJ$sWzx#uhHe"
    "P2lzQ?-QfmGye2U3@{E3SKRY8!T7Bo3(Oo+0s8(h2MhrGG5h)&*U=ln0v9Sa%<Z`{{_xrdwCLU-672Xf=-%4b-zc=n=l&k`DDfHQ{mogrGT;sp?Fh8{1AhSh"
    "D8}MKJpb_+(Id?WxDfm`5Bvn|1I#oTNc`gw(Fz&T-6bd&4I}dR)awHb9OVG`5<vJ%8#hPU3_ac$JqYv$BiFejJ`q93^eM(9&&C7Y0VV|3XE9_FK@SBf`o8B2"
    "%KF_c1`)se=?mG)1270v;tvWP*AfIB2n`y#1H}Ux!4g``CjTBQI;l7#zZ>!j&g1>_K<Yc&1jZ3)^Xx76_{Hqr<@ZP49@iQQ8UixW0^RK<zzoC_8O0+89`_g4"
    "!#_as?<4N}%~!$w?lAEh2p#^}*R)zTe+}SE7Uk2+!7wk{JQv#$QrsBm_7eHw5kL9^OgHZ8km1?qMgHpF9sl0{8_h-eAoQ*8D(4yL{R6YeD%0N}G{$P?Kw;I;"
    "=Pm~DyiFD5;M~$5`6K-QC+Q$H&>jyv+ugc#z39pQGbu9PBYY+S;;-i-A_EFV%K+y{5vC8n0}m1XJTXn&+{5Kf4IBO?ECksrLQLr03{>X&@%<N;x(y#Pq$vO0"
    "64~XuQRd(hLI&95Kp-Gi3i=hQQbNhn<=6oQ<L37MJNfeN?~VK_67tUx4e{th-xLkW><|(m4Ivxf5<HvJL**3l7a7nI<99aO0twp9{!|R@0UQYI4E5hYq6E{>"
    "6$chQ=mZq`L+&BQ$NT3G9P%Rg>HsV2`{dF1*7`LH^a~6M6$Af344ASG2QB{l(+wa8<Ru4e{@m!=&-6|%GXc~GupAB^5yJl$5Ea8L@;@{46$%>w_!=4q|Kjek"
    "=?N=}8X+?ZFfZB-5XvSw$QJ_P>;~b%8wm=&5@OA=^7jT7|2pOWGS}<~8sAUQf9~@3H30+s<5xyA5bwzd*)I@BED88C4B#~3{Qo!Z#%>S%{@n7o3_<|-1tR$u"
    "oazZXT_Y9GG65PaK4As@F)!NLT%Z=rFyj&C&DtN8BlIM(7TmP~8u#GL_vYmX0@E&bB`wz90ZrZn@&Q}TVB+ySK3y3Y2>wY9)jiP`3>XGB@yrVaNCw&{54Xzx"
    "yYUzV>cHdKOy}tS{V^ZQ_aY3^2=fZ?2k_Tn<tHB$_6p$MBIyqL;oQmwK42i*|2`ST3EK+c{Ng$3-V*81)!Gg_2IcAHB}vg1`4idu5YXn)I_1~i&cWhH_7lkl"
    "1t{Ybwjk~(+ZH_76%(F+4kQTT6c+EnHOmF*<st~!KqniN1nU6PLHQH@%i-(^1mHi(0pkA^?Gd&W-Lw|!w*W9Mvf;ho)%FbJ6zvn>1NXKIBlhzY<?<RD1i%@("
    "!XqgGDcPA5D6{RxH2@d<G8G{k3m_jc`3MLyT*C$<Cda*;yjRRdPcS<}1qio1)UCx1<1E)Vx$GhDYBdu8-xNar1O4;TJ7g&7(K;;f-zEX?B?%8C0WV&==F}~>"
    "Hoxxa)moeX_FLRD6Yh1$94%E;N%gxHPvZ3AYdrHa7_T($B8tT8-S1Qp?<x4<>e@Rb<0gtw+W;5r@<1>12no9HK{iAW|0Xi3A^`O4!vmPt;vgcr{Vvk+GUr4x"
    "Md|+FB^w6xogvxl=NerIIOpmgCA;Pv60o<h*atV$8D{<h`~=4`?k`!^ImG<9`wfAs+pWtC_XzO!(jH6!`1Qlx%Hp*E7zobm#wXn9?#0ax3H!_<`VkxI4$w3*"
    "6(ihX0Osm5#uni}y6!yg`uDugCgu#)`Tp$N?MWEz8D-MW3*H*|`w%DnGB+O$3K{7J_dOON0r64}H5fAX)mcZmG}LU$)(OrR0P(NO;uio0=sX=Q{sqVd<ni0^"
    "Fgf!B*WL^^$kXQe?ZGe&OZWF62rByd<?-fC@B{WW0~rn%6$~9b7%lNj@%8k-?Az8s9r-5eE-EF%L6{I5LG<bq6CT{>;TsszO48AP0RHUI0@w1|R4xZ7P<reI"
    "ohHf@CI0Up73B6f3cVjI1qsUX2IV60uG`@{B^y`^{+J{6VqD4mmIM7!K14j@?FIhYHzYqE=PVrW7zFt<=^!<;M9ljRyuR@03Elh}&|wz)BOM(e1@kQvf0D;0"
    "4>u|H&IUldSsM!_12NYl1!(#e_apvI*YvXS+tzA2<T%0|95bs+_t7a*>!>m%{P!66=x@sN5b)zp+$r#O9|Q6d&8`5uG4eP)A0w>383FbH1NZqC1?J!N+d3Ps"
    "V&nyy?*aGa2`?g{$m-{-_}l3r=osWtGXQ4w^YQHe!W#h^4IT$l%O2)xWa{Mm7al4NChqSM9Q4N9Y3kEJ0~9Vq*(W0xDq<2B;4=Oy+cCKL3HKQf^A<_p3k&2o"
    "-9auB9rft`BK<_<BH2+IA2du$up#zZ{p&0}9|#d02?#bEF$U`R5(KvJNBQ#O^}@F;4ob7v0{AA-Mi^M~HzY#oM*X}N9{k?" "?#oZ_O>mB(7j42Q5@HQcB%gr<v"
    "?@}K1%mM-m_@grI6zDzr`^OUP&<!}Zq2AuTFWv7jHvC=TZ5=Dsz$VZDSsXCw>dYbM-`%<JBO~Ye6;2TtFe|wrR^aIu_5><6P8Xp7z_9@R`t{@s58D3cG!se+"
    "2RZ#A4p^!4J{<uM4IM1w)^AJU^6&%}Ey4WT#pdch<>y&Yn)e(Y-+TQO+8$a4`3s!tIX%~bq9hXj-3=(^4muvz%^tS}7zEw`Sq%;M95*%S_C^nC={VUCq71q9"
    "D)-VF^a{@NPZ<RB2M|EA*uVX#*7ynF2HX$-FwO-0JpID<Q7Z)X695uZ^PL6_F!m(>y~e4%5g<P-83o-2;!)uq@*8f~`S2<sAOi~hH3upg;tBNV4dDU7JnQBR"
    "^cN8z0$cCc&(ZJ-+9)K~D-Yq~1{Ji?_N4$S=EB_E`OV2;t9sJT4g3Bx8{yOi4&oi&Br6}Y;{p8@GT-o*6aekZ;t>TS_A>+qJH8$>OFH>0{nGIznhV`2BMUI{"
    "`SG3^FwP=Iw)PR&H4?llJoFbPfBpN+7dqm^ASUHUzv9y74)zf7Lf#Pg5BVJeB<S<UzBc$ZxEt{c5ZSl}SsWVVC)4`p?&k^r;`uT9%o)^2+5#(~$fpDf98w#Q"
    "J`)=IEeG7>&JWuiwj(a^6WG-F<@e4dC_T~;^c*w^83ig50s`5%DgQ|MDk22h7v~ZC1>)=n8v5-FIOPG;{VDj~CjAWDHYE-$&I1`6+zRZo0=~!M2e#t$_w*LV"
    "3exiS0S~`F>HzWV+|K~8Q6>ET48!i~|G?ojP4wpl4E;7>03+L_0K_E~flu(f?c)Oq@c}6XxZqF|4KMfc3i==g@gOZg5(MtF<R%am10nK4qV?iP?9}lv8!Gqb"
    "dmH8JX6g=`st_;US~>lrEf2ZtEfLY#=3KYiWmh&4M)&zK?Ep`^{H5$Z;#KPr02A2hITF9h0<R`U{s`Il@DAel&l1zh+b-+R3jG_<>i!AD;PWowBI*xc7s(mz"
    "3PSA#3j6s6oxl|`3F_(mKM*Ik3C<O`BLhG^X{@2a|LpHGGXX$>%On)l_2m7X0mHl!2-D%?-Vhl2_!K?m@$B(A{=DG-uMQ*#1}4lA92pu7Z`ChE?a<(0+!sU<"
    "Z1?RWAoSboSO)?hBKi&h=;$!l2>15-1Lh+R!O;#j-$oE9AlL!?<pt;Y|IrPeFW3q7`Rz{9vGL0!8rUD(6x!(D%kcys*upGg@eSDz4B#U3!6_lbe--ZW!zek;"
    "Is+;M99;wZ$|D{m*b@)jG$#|&|IA7t058%GF8}gA=sKI^8W$_n;ur=e_V(Ze8{*vd828)ayfX9}0}#EwH~A%}Eg|g1=PnfcL*&d*Aq4vM{T1Ev1&Zg`2iryf"
    "Egm=?%Ax)20}CN1F!R>(4io<n{_)tu+4n#!07pXt*~$QgsO|v9O*j7&>JOUtE9Eoy%tJ-x0P)~3=i}%M64FBbFC^*-{Y)zGFbwG(P6F*v#3t(v6Gi^c2`K3M"
    "R$d$S{q@l)7`_bC>dNo#F8RFd2I}=9)YLQ*-uUSSMrWV?73<{TI!PoEeFZHGSrh==As7wW*$Xh#S~t)ky!U@4;?^V{DLTzG&@=SU_%#(EYa!bI&<PJMKj!=Z"
    "LJu4%{3qGTYzY|6JF?UB+qVSFPV*V|7b^v6@EjE}`J}q#CDR=DA1n<*)#A+D&ph>KUZxEQYw8jj6CDyh{p=ZK-W&VE;3@p(=J^vI!{9U#?BfaPsUQb_@5mSc"
    "1Q_D*74H*X1NkWf&GpFd_qBN`{uLbZAXDQ2tr8+xRou7F1=QdUJOZQDO}O$e!TS~+Kk@V!p!mk=H5T+Uvo+c%)a5<UJtyof1I7Wn844T-2=Y1*<5B(~);ebZ"
    "C<8$KG|nyM;SclVUq|fa@DRhh@j>MrtJ?U#QTYt>;nf%F8}vN%7A&<E02QF{G8ohh8ywa%3g)r_Bkaf;A@(-?_Q>NW<<{xv1q>NB^5FyX<-z?M*y~;F8S5be"
    "?c4qgfgJ_W3)w6d_2en(=LInA_BSxk)z&s3>=_6h`M}o%E6nua3H$6)CD#l3A0^zo4h$y^4Lk)G1QGmM4FnAq@9^&P)5sb55aYf8-|5^R20Ygs5(hO{-{3MF"
    "Fb3(i8r>(d=nMbw4*NCa+Xnsv^7!WECZQfF<mVFbq6ZZtBJkf4x5FM1Y6daoRtp&;=OG92_5UXyG$`uHEf7QC+W+_6Aq6!5@aWh9`pNVT2>Zb872osm;?D5z"
    "73L&MDiGY|S@25^5)cC*^aT6)@d^np66Q4j-U<&M>-Y2!{{}w73;FQ-39c6ECj#B?4iEbu+DXy@>-q!p{ub`3xBd151L+Cm_YCpd1sVv_FX8Ovfe;TSFzf-%"
    "`Ta8^3D_Cs+W_Y--|yz`6%*1ECgmp_5(?<s75~0IBM2n&|0%2TEGHXp{OIub5#cxr#Nq_d^&U3*#r*6y)9E|}?C}6EN$f1&`0(iv)&VRr8$9p<{N@|`3lq`b"
    "`y>DU4j29G0s8a;%?a7*2_Gs6GvEXP2F4u=8~`BS72N9J%{A)s^5(`6{}BWV-7h>R^$gJ~6gC*yCGgY4!37BG0{ZpO4gwhy3FQ(4@c_&X4kH}jCny#p@9Yce"
    "1mFt3_VDs5PYxf=CfOh5E9&~`5(ez_1OEZ&4B}K5NcSi1&*?z>-R}n2CJfgJG!`ck;_)Eu3pwmH^&2h#@6iJ<))z$w5!KWB)#w}u;r<!;_%a3H7>dlyD;6`^"
    "E9xAk2^kY!(;4FsLIV(3E+Y{J{_Pk%0qx}G4_^W+{U93q4gdBy9ODt`_weu_{ZBID_TKjk0Wtb7>EF)x==b6!<k}s<_6!RP2i3~+f$sSxPQnhj5#hi8@B!p6"
    "*%cPi)&E2+5Aqzs4)u|y-SrD6{KxGzF9U%^o5T#(JLBjW4J{c1AiwkS6dM)I8!Pwd3ZmW<=)CFl`|kHm0tpQ91JDK+_vA19@(dUD8MFZ7_ZBz}7sf3X$owY!"
    "*-88d04L@a1^q_(;TaI?;uPZm%@Nc3*4+a74gk#{59|dCCOy>&CJFUPFZ$*(*9SMo0u&o0D+JQA!3h!g@Hrx^U9<SyF#EUS*$eR?2;l`4M;qz>!!!pCAm&2U"
    "6Wr-QC@TLBx&rd7^%FAK!5j7tw;fLI7wORj>Zb>AKs;se0PN);F#^yE{jVzl(DD!3%I=uj<Q)tjA;1v!5-+*;3i>(p<<t}5^al+#2M77F>)XKT2Os_q66pT<"
    "KP(y%2jVr^6Dsr7+1&Bm_|_HB2Khh8E8r8|>Iw=1()ty#0QKVKGxJ{$9Uu$J!WQf)9p)dqAlAp#|5N!l(cbAa0ToRm4G0U|55E7_9uM;zI3U=^;sO!L1vnO8"
    "=Krz|GY1*txSHh!A?7PFG|S2YtN|491P<InCJW^%7eOxP_t50mE&$TyzS<=0CKCDw`p_S}IDa?x<qI1c0L51p-ti~66uI*DLmu4;A2Qbv#VI&EBM#aXC<E~Q"
    "RPEgN5)K|5`7#j0?D9P<?G^#|#_|&P^*s$1{VyO4JtS8W+}RsAsP_F7(DoP@?dHAo`rb3)2N3HOzta!?@ZRWD9oZSu`S|@n_Zd$206Ym27vtf?Y4gMOPxRXR"
    "-x$&F`2Y_bG#T$ZKGgp<?*<bXde`<T1NO=i3>+W=IP&QcF%b|x`VH4N%`0umy(Z~RI1ByZ@9rq>5K=Dh<LU)O>=G*|0sjKW^5*pO7aaZK#|RL^5M(Rr?+Ek_"
    "<P;D&IxRuaffoq)CHpta3=0wr3;5Xl;R4D6HTcxZ3+=(-8a^j3M8B;FA{xx?zq8$Su0SuT|G~lNB--l*_YwCHLna0A4D{;^<pvl7dl&Ef=L+E$)j9g_$0@=D"
    "4dwd-GT!gm`pW#!*Xji^&)+2;5-aNm4=4NV<EcXOIqmQT%{@gt2O}Qi4&TN887CJ#-znq*L>wm){_gtT4g^mZ1L^rY?gc9$BqI3{{@Vo?+08_d1QQ)K%k}RK"
    "8%pmZGyo70*XG^E<R8t`+s`B?0o>{9Bi#c8EIkt`3<?kSD)sKX@G$TW`|TajJr_La01qfF`P{khBpDB^&nE@)@9Y2Q;wSCrtt<!}<|z>g71{9GGXv=T@!J~j"
    "{u=5U{2(Ohff4p25co$MBl|P*8`-!K{rTwm&(Q?CAQ=M>yCBBQ+34){2I}aI3FQ0#8w=1_H!=9fyAV+F0`MyyN)ms*^!~y71QYuC57Qz4^2z)n``|b)BqsXc"
    ")(G0o#t8Ks>F!POBkT$>&=B(j5fK*f^B3GXHy!#JG6)Ov%OWZ67VzHV7vdV|9q=XN(7gZT%f;vB#Q6{RDAEn)^e6A>F#!x6)BF<M_YL(6+$HAV3=RMt`s)Jq"
    "{ubIH73L8IZ4(9@C?fdL7V7i(8SMcC@dWfg>ft*T2?pc&;|~<u`U(61?nMJI3?(NZ3;QYb7Z=x6A<xqc01Ct45Wwc*{Pgc44e<NjDHI9#4I1|WJQe%i=++(m"
    "G9~KT_8tR81m+z1050k!-O3I1@b>Qz4g2E*7|#nTB=zIn81EY9B7x@g{`}Gm+|?UAA|)df;RqSb@hAV#4l5h-DeXA#J1@%v>D12<`s^1n865WX56|Z;-|g`d"
    "1|s&uDF-Am{^!|56A9xZ`#uX9=GjK~^$o_|?6)uJ1PvD$0_p|r2MiJ21NS2X6Xq(_4_fWoC+io5JR0ju|LCvcGWX;UFZlxCBoP3;|0fCy-VEdM?GhCq9N^v-"
    "4e8q$2-y_YG$zy-=jr7a@elw05-lnH2oD1s6b|MD7xWAe^bgqO`TYMI{uxLGEW-~fX6Eqk(kvF{7y{%R{tNEs2UQsU_z>A10NJh}0_8sJ4&w#&<L)mD>H#qA"
    "4HOBW%UwlK^akI=0uI>o`03$+A}KR35hl|I(q;ntCqC8kx$xJxLrco+>KHQ8Dzm@twyX647t`p^I2QfL^Wn|U05anA7SZAy3-O-Vu=(stEC$f{`YR{ispIU{"
    "@*E@Nsi!AECI%HF+w|Gq90B10=?X?$whB?V-2ofj>>=xG1qSpJ6e9`uDeW0PMatvQ0p%trEghvU87DGI`dA9#tK{?9De)r&5ymDe=h@=nQ}R7K7u`Gw%oq~p"
    "|MkPaq#i6U$HDLw#3*Jf<P-1I=Og9sw9rBt0nO<i-q-r)trJlJEHx=Er!MoFn+*5m$KB~7|I<YP1Kv&;5%>Gx7R$8)7{2fF9vKv>7$;E>8U#2Or*=ODBpEdL"
    "I2A4q5B$Xf$MG5h1=#`_2j&Us-Xwv`1`NI_^VbyV7YH5T6b|FN?lK)l3?l?7%QPqO<`*gI6hGDR+Whei4qE*F>HhTu=hE23^7=LjI^O*c^aI=12<*l7BML>p"
    "5a}=D?lMg1A_NHAroko|5)M2aV`}cv>F4_xAo3&c)+Q|mJPgt4?AyN&*~2{!+XE0nH1!A}>)`9z{xnk7%IG3c`Vb<D_}3Wp9upS<2+0d4(AT->4$sLoA=wTl"
    ">dnak8|c;r@ecUa))>I$1<)}I*Hrr$=F00p+3?dI+2rq~-}&wx`5PkH@+R-W;|(tR^58b+@$@<nV;G(J@wn40<@gBx=Q*)8A=Vt}9}s^mBLP3wG5QiU0h!M3"
    "B@F<(^DG(l;tK@r-X+uYDJ9<V8UP&f`qVP_zxD>|9n!cbATJIHFC)S1{O{}D_W9}$Df!_E@AMAS-ajuL_Xh>P>B<lN_!k)55+wrf1lShsCp7)-8ae1g3-=e_"
    "Aur6~V)GXapc4J(+w}qe91m#W-UK4s-RcLu?)(fL<q-7>C+pO(NyPsP@bc^Z&hrKSpwcq?^!4S!0|pz}1D)WrANVEN>LAEJ>Ok4?0@e`B+^)g_2OzczE%Epi"
    "*a6e)67xU)9<MJ!B;wyW=-d6_O&pH_1m+zIzxfUf89oFU2rc_d=f4!G)${iD&*Tl)4<=*M`5hS{))%l12ITbv8Cd82)x{MRx(iJ5ygJ|BD)g-I8nP%K|HbST"
    "ROCY^BlqDRm<q`K842wWCO`!J+1md$2mRFo^AH#RD%MUV9`7<R1SK{THc|oZ7Wo7MQpPK#^c@Nd%n8&B+vVW<1>6S?WC<em-TwO6%j3mFO8yE82Z6TwL)X;<"
    "^3~rb{@-s?029e8Rqx^e)fM=^2k(dR%s?vy?MnOd);<<M^7%U^LhAth&ZITc1SR3+C?gHx)gR>SI0h0C_|jJz?hdck!3wciBNODm-qiNoBOw0n(aT5?1mFVd"
    "CKvPo<LJ{(w+KW3^~PH+sxkTU-s9Z`7b=1;+X({|8{RGP@ZeDr3Ju-lJNgR>5Vr&M^)~B65g7Ui$j%%*(#Z?=E8Z>1_#Djd0T2@|0}V9j4pr#|;}r=3?>Axc"
    "3mDD<_Z8?XGwCk}6#pI{?6%$&ulUiu8f5_R9`)oT96$mcJqY|b6!8w?(jY$$7W6In-m4t`-xtaC@gy2j8}Jzo2o=uGy#y94BntT$f&TB_^XK|E4j(-M9}mI<"
    "MGPOyJl(<wsV^PZ!8jl(_6!vK>i)=7C*rd?$VVg&?GoCm+6?FsO*Y;cJ{cL`6t>Km64_0x05AI-%o_~f6yN#?" "?zz&_@9p9b3d9Hu{~#1N*cBJsJ@)HJ$sRP#"
    "6FMyH)eht7_bCq8`}OGr87B0|e;xQk?XUq(9RKbj_75J^$t>~$905iy<NLn|7V#tE#{vipQxzZ#0{J@B_6W@g`Ux;W+5I~A_|V<wHx<`8{O%kO>NoWP04F*%"
    "S|S$xCLUKd$s!s8+|Tt$#}oP65(XZa836}b6+OoP3+?yg$`UK?4NKMG7uNzd<O&NrO8foj754}{@u>p&*9iI?" "?D5+F50M*03@7mw-vccg;WicfLE<v6EJfq)"
    "5ZnLSB@YPnEcoc-859}kOjz9g{OKC-81@Ix1WBkK-5Kx`8K3&eIvB8O-~TCD{uTHZ9k3qg4DaJM1NA@LBm3xD&<)D~CD1wP^WOXuKKL%5-?kLk1gY@P(;QI>"
    "@9-Si4Jp^)2?z-^H`LS~5Fhj@3o`2p``I`lt>Z5u5(K`%^w-?x3f0RT41X2VMEAA!?$0pz2o2Rs^a=qvDIhUD7!%L(7WVlK)*&G4IRXzRwk+!Y>Ppr!x%uPy"
    ">DAInFdz#l7C!+zEVKFYG7PE}D$qvb9QpDYSoi!6>jg^#D-^F9>;U&OH!-^RlrabOnF1bk;^B<qAwW4K@6}otyzUFb2=55n6viJ82O#7i`{ED)r9vtCMg^?}"
    "E5OnB0v_Em0Z7IG|0}=S>mMfv|E=Q-wcY9o{?;6@4fC=O?7`05{NT_X!tVws-uUJZ>d4g==#o0E74Z|&0_PLz<H7UU{53np7&2|`<TVU7^fw6;{sjBK1}hmA"
    "!S?Ot@w^F05Zxf++By0EA^`Hi1<xAD<PFFR1KKn5Cfg1{&A&F=`Tx-<6#WYl{QL*y%O*Ak4iiN)_txU_$N>KT*V8!&4)?ku3>GrZ;R4{+*z(%(Aml>$#Sj}3"
    "3<nkg?dt3?4!->i9S0%;E9@oS(75*3ArUk2fA`|k2lD#X{_3#r*8>R6;u)~;L@5*A5((<T3I@6g?GNBA5jV;c)ayLl2Ok&A6cZfG1;h?J6Yyiu?Dft88U8Hn"
    "-%TemzymWB4(Q209>)v0HvZJ)p<3p;Am^^S6c5@$@I>bH^vL|^JUQR=UoHKP5)cg^8Q;O-_x+dKCngyg$|(9N`v%oP0j=EI59Ju@6(RZu@9ypSv!*EP*%0~X"
    "E(|_D8_@I?#L)KtJ_hT9(L>+%2sBC%3;Ht#=yMM)|Mly*<q#z(4DZ+~Km_j}0u_z$0S)OH3liKCDHHf8{pk_t;m+^oPT8&S80{qzFg+XkRt6^M;oj*i>K%Wg"
    "+R<Ri{u$UY)ja1Dzpx|A?|C(0=NJIn@Gm9}4Gps472F@>-4s^q1CL~@92Uv8KD+4b5G?WT<rN*U9tZ@(0_GaWvI(Cxf$adW{k{4)HM`&N^l>c1F&O^69W>7|"
    "8s+Eu{F5X@0B8Ed{P_>^7WS|H90MpyDEA=jO+OI~1t%id`~oT&@#ORG<GkF}9fj`H)|3shl$XLYF&62h$kQtZ&IjEX@@$q4JK!hX{2lW0!{6Is&fMGH(Kj>;"
    "4jv;Kn&}t~H3rG>=nUoG(_1bi`uqpxz0?*AKuHBBEXDccJMR;~p)vms6${cOC;aEp!=fPc8s@~kS;pcI1@{xIDm?QV^CU0#_67pj5i<$)C=h}IAA#BQ;S=*E"
    "_bMXIsE!@@_VW@P4%o&82K(|(7~(MX6Au39)8_I6>Iy0g<O(4FBpTiv5hEb#>>uq65B2Xe-^vFk3<Ce$`r`ZHBR~=s`Wnys&;;{y$`#AN8K6S5z4#5!PU|I$"
    "9Ssim9~tEe`0fiHG72pMEh;+t)zr=azwtu!BKjly;~@0t7v1jB3g;CX*xuRJvKh<eMH3za3=R81)$0Qs>>Cy&%*YV<0O`5pz`XtR9xUt>D?$h!`{DQqv`zyj"
    "5hfh`2G!3fMKV9*6u$}C-t5y8=H~A1#R$*u{s2Ss75Yv6vkwo^8h0xOK0N;y1;`BeP7oLB;Nl@79o_c%Ki$paG!icF$1Tn_&miRrG657a0rLPtG&nXc`<5aQ"
    "2>>1h{~6R48Ohw)yxzLvJV4I|($(wuBKu<e80-6#1|H=v4fn?j*XJND0So#9J~s(2^Zfu7x%~|Cd*SxrM#VcD5A8Rj8XXM(<hR59ne!_X=f=bHQz-892I>n%"
    "7XbR(4LJ7G80M<v+8_w-I1mK<-@6VV;w~_O+bYva4m`gb0ss#y{y;fp4(9ajBd!MRCOH+(zeL$0_%H4i;aLsi<|6ML_RvQ0^4UxBhVsnr_rd|a==bm8L-o)="
    "MGVl33(oE*%DV;>9wh4SzF_A7_QCL7V^|CC-8%8m@ukywPeb<5H47vb?J?z;W(B|_H}>Pi0;~HekK$Iu9{MXi<_^$a4_>n~2Z%4N3+^!ih~)?Wt)mqZX7L2@"
    ";ZF?Urq22ZD&ltPAs+E5TJo@S|63+36;J&1XD<>e8_5OVDFYTr(M&@N3J=di;`PtZA_pKd@YfRZBHK+P+#uj_@-ICxH7DQSDjX3M#t}%<CkWKY1O)wH$(L!S"
    "2fPANl*bRu9`;VR%bqLxJZl%)Bm@1eo-g(U?w~uY`S?2Ul`hlH<bNgRw9EhpSQgLZ4>IQRRMqgL0m%6IBmMU}DZePWD(1Hj8JQur0TfFW;Xw-D3I7AgE9v_|"
    "{rur93->J%_3k_n_Bjn0XExX58vFN-od+N0;5xhO+r#JB+$INJ^C{l>?(Pd01v^FTg!~iT*y*bKKLp+G9_CF?%>^<a84MdFsv+4&1ugl`;>aN)=^DOX1Lz&z"
    "qAUjz3MBFztVB;5?(hi;K?Cm^@!bFX6{GJd`Pk+S_URQ==nhTP%q7>;F9hu_1oIT_)f3hqLgLOrH&`d~2i*1iFuo$<B)tI*`w;klSE(N)^}O5r!|VYVKJL}{"
    "B{&2B>-5{t;lK|((_+Lb#O2Ew6{6`y02Am3?bgWX1Mf2GzYN3`_yQW@z4!wx+h+g-<=`p;OD)475Ha56^787_@;UeCFD|$@{09&I72_lu1?U;;{3Gu5?9Jf}"
    "tpd*x@ZBcVC+ZFQ<KFupT@wS}2qNqW718$2>G}8y`~xTY<q6)j><;q-%N+Pr8B-$T|NKD((iP|<-r&;=C{}+N7s((53)wtH;J@|yED!<jLgD!MCmrzs5(J~Z"
    "^Zoq~AOY^nA<Q@O?D|3-3@#GNvO&z!=rSJ)xeLDA3egTp((M})6b~lk^zPdW8<Oz0{O0lc4Hg9b{sQNv<ju*@y(#u24*%!*^&rak9y|I12n89r`UvW!6Vb#D"
    "2<|J^>nhzuDHZYRA0rb$BF9D``6I~X!Z5+c{nzv%>jx#(6$1LP;>jXC$j1%}2pSFh;S@#lPy0s^&kQ{O!3YcR7y}$Y4fEg2F97&1HLNBzD=j1&^7Ib^{zxzW"
    "Oce&w4HpSEB>Vin*%Kl$Ap0IloedKr*~r)f8ypS^Nc!3E>IWk{I)UIQJ=^2`-r?c~8aVzN6Y>P$@Avdr5cWXX^5Fvi7XG<E_#scu${Z=#2=Qj^1Q<&53Kz`{"
    "<_aF%>F_B3&*ab3BP2K;?h*DF`0L^U3)t@F3bzRi*!Axf>fFLa+WaK+76#|(E9h9{%;GW%2;usz_xuj31u9VaKTb^m!~xr0HSz=G(lhE4z)0gE8w%wI>fqc6"
    "&i4lq(yp}=_ubR)=pzXu(xSfn-}vAW1Pk2=;21#!>NMKf=q3dc<+jC6)~&zjCd&Tw>iZZ31QO;6#oX{F@hb=xx&9&M5CI9o)b>3IQ8gVkxCk#T79TL>DA5NJ"
    "-0lVz#OMex_vr-r`ac-UKnA<s`w__K{2DtB?Ah7&?DW?);uI(ZMGf)*3LW$O)$<V2xa=zO$>Q`rB`CK%&*IGjpc6sJ5dIYSIJw_4JS-Ll?" "?odi3kPT;;PVz!"
    "?$_rGfdn-5NZ}p%7~8P9R`&i+7%|Gj<GbDrHv`%I1MnXM#~=nLCKl^5()Rxy>=@6&<r+l@_UG_905SRmD#tJ=;piUg<}DTp67|^u`4IitD-E(O{0+$gB1+Bp"
    "#PJmk(7rbX-#;SYIpza32UuOtfBjMv=Rgzz)xNa)6CX}R<_07A81VRr0XPfqEK(&4&m;}}{SFr8?$0L&>@O_;&<8U*sOz{F13WK3`0zywF%k+0CII#++b9Vb"
    "8T;5Q*8bEP3;OQE5*0^SUIan(*xCon4JAL%7Vah8|J>;o<|gL@AOTAkKD71s3hwH(5e)D<)D00Q`t26t1pPWw2=h|b5iA7gEC0791TGiz_*@<I@iY(%Gq(8H"
    "BfJm-BmM{w<ma6h>h90V<Qp8=QTD&++5#CE<5}GlHt*=q;Hlr_HT)6=2-pg1G6NI?3fm;{BvaH4{_Y3<@(m0v8qwI^_AeYF%_Q~{Q6&QxD+Pf#k^R{x80!)z"
    "CJXRFe%K}j>nP~6!ujvh=G+$_2I<lj@38YWEeZ(j=>`+0H_!-Q!2tT+G9T(7_v;Y(^!ek?>$Vgv=64j=7}nz`Gu}Wa9SHRu&d&e%03bry(*h_g9WL)K<OKRQ"
    "02E3FUF*{c6*oKa>^kQ<0{S!<B<B7!=p`-K_Z#xS+V=Vq=L^aI-tQg)EfMI;0o(J_62RWb>htg7;`7@x=l9MAj3(pw3-LYSxxgje!{Eim^Z>v*&jjH4w$01w"
    "8Y3$8&4k_}{oGGGugM<T*(mS0fzr0r6UMda*$W@z+%yR)=rQE^8|3)}It>EqNulwmA?_OB-^k(<7Sb0QCfF|wT~PkX5){A>8m1o~<@^T)nal(f>(2GA1H0u>"
    "69Eea5&QiB$qw-%argfx94o`^Imq(T(7q4H>L@u3=hF$!(#+-*HX0Hk6)gG?1_T-OEovO*$}a!>rLwC3EgZ}L_&E<R87t=u`$^gwD$Mq}Jm%ErB0{-1<{J{s"
    "!B8X!Hxd=({`B7JDBBFsL#*=(cFqe11o-RH><;|s)jUzl6Zs|a@c$F(6CVZ@KoipG5(m)z0VUiN@f*zg``i!e;p5BT`WELhf8+HR)-4wZ_4oAg$}P+d)(;a{"
    "64n9?Bn0IVEXn&19{)KH3jXr;*9|Wu`sf738e!hx>TW?L%@y|CG&T_j<Uj=n4(;zz6BW}G6*k-T?+pAO_XgP95epO_0r2hI?bR6)5dQZO0P*w2BPJL90w5f`"
    "5atpT0qhD80Rr6l0W$m97bOhj$ub%P_Z1l=DIEzB?E(VO3Ka_K-53BE`|Jc76dCR-{Sgco*wiuo{L$qO{o~dNAR62f?9&|HQZ*YG><178zY78!J}A}#;pMLn"
    "DCEWT^2r<EB1pGA7!8^DUS1d1V?zqz)eAeqK}hxd|03cX(4)#tTnQ5Xv25Ss^d1@k$Jy5Rf4%@HEBXRw)!`B35(JLl>iX{Y0{_#{*#`{U7x?mA$OkJGBEm#1"
    "2_oYNF0AMU+Uw#)HPq(y=PEka1vNh50{j3K|Mkr^_8-<Q@BI=6v-Z-dQLP>S|5a1@=jFuh{XG`>$ROSu6x9sq0sGziT=Vq7@e0%}D`4(P%Kq@m`l~7*)$J|*"
    "LJI_;>cI^+`S3CR1Woty6<Htr0?iaTKOjaA_p|p4;R5#IL(}*aGy<daMb7df0UPjB7%&>@!zbho2Psj*+Z)UfLh<zHP6FQQ?cD9jp*Ab*=wBlG)ZzQ=Ve16S"
    "AVL505G@T!#|Xdz<}(;mCL^EJMiA72<Gd0G>;*2u7$Do^84Mce9w;f@1NGI(4*Tgb>-Gg9H9gZA0r)98;1}^W#QG7|+T8LlNXhrX;4?tE4A}(K4)kITIvmRj"
    "!Q=T2+8pr`@G~0n`!qK?@x&|p4G_y0A0izk%-;Ix<!4*<7v{^;#~3XG?F$tV(H8kG=GxE$H`nR?B{^vk3<$(2D?|7JH~kp}?)TA@$5bB%4H*hAOdTrXH`%oG"
    "(j%YmHtGc4C2<rmF$K^z0QT-IHufnH!0ieX2mAIh4C+w|^6MYc===peA`;iJ0|!aWF%cTm2-L$H<SF&v;OPkJ9ZoJj>-`n`4k-%}5Cazw65{U+1H=P86(0xJ"
    "9?<in4D$^*IrsTQ_g3q_1vK*e=(;iq;|m%9_!6++*aU?ixbYM7Ju)*4+zbxe^%^2N)+8}G?H>#0^baB!`zR|L@(#QmH8A@d7v<~_$r<e(5E2hKDiq&C^vDOf"
    "+!fy1N!D^G1_k*w`YqTY@!tmK>fi?=0~I>?B?*7m+Bps0_M|Gb1uzZ39U2ni+$RwO%);#r6TIIX4D=mS>CGwp>+qT5n*i?lHt^~U{{{2}00<DY`oiba8rG^O"
    "7RTZq@Y(1X^#2hy1?%$vANJz-2G|zq$^kPM6a?$Z`v&UF6F>v~&lLCS=@#(_21fhZ{0i_4El=1X4D9+G`yK|#4E9tK6DslW$_&mq3P1q2CIb{DEAb=r_(^{("
    "Cn)I?0un+1C>;C&1tioT0vYb*CH(c*^4kCM0{lS=ANUmo6zSM4BKZc_`Vrdg1PU1!&JPmT0{9RG{r1=3;r8#_7bgiB?+q^(8Z;8_?jPC;@JJFY?CH}H)esIR"
    "_6aI5=@K08+{6L(A^#x`2-65)6x-z{)EF`8Df&zSKoSog9kS*I`TsK3v;M*Y6gvzF<;OMT4@3#VzCYFz=<y{;AL!K-`3d?ZK|=h{<ViI>8wvRu`R~~nKJeqt"
    "{N?VXJMQ=U9?>fTJoOQ|*fHY4`3Nu!+71>INDd|p%iJC8t<n4eNfPif^5qiMEdBelvnUobt0sRNFU%b6Hy{@VF6Qv(lo9<S2R;NE&eXQ&xmUx<(h&nG8tlU_"
    "ujBI<MUnZs>Fp*N3G**A=mHwm8UOAT=l%gF?akZM_ucREJNxX+3*{QvSq#23AQ?mQCr8@z2+l<b{U0RA-sh+~I|=&%2izC{qCOnq+WJiE90B$t<t+-t{Bi)<"
    "8a?hc&h6>~>@h744Bjj$uurkB#M2xf$I~MpCDQf35FHmoPxb;Z1_}Yl@$MQzEz|ls68<ar?7>kLAOkKfy%882Ljg$l>L_R-(e?$?5a&fJ>#D`|NZ{q*Fcj1I"
    "Q>z)X<+%|k*%tse1SRSA1^);wtK#rOf6p%)1t#)PE&1UYsPzH#=iBrg5!)v2Kl1eH+5Zu={|xCK55o+&trhbkwin~#C&B&M%jEzG+bHhaO5O(#1JC>E?6e@y"
    "4*>J^#0&}S<@g2l4fqH5^EBic$n+b+;sGtp0}K261|tjh?E(?Vv)A<(w%hJ3t+oZy%tjRwEv!Wb9Nr;VAk5Mt-1y_e9wp}V=qcO}{{;O^`(^rZ>JtOu*Tml&"
    "D)->u-y#Sh4Hhsa7!dUB1Wx3`5i#KC`}q^k*xn1btV7%t-ZlaQ|LzeAC+XqG<p=z^9P{V-0qNbp(GUm`4&~S^EhRM)0ty2J+aMF=?DqKtMi}Q7$0-*@0tXW6"
    "_~Rd^B_Y%E?n)~G1-#l(4-Omr_!#KLA`2qf`@S<MM9&55{p2773mpIn_5%JTmiYq{3Ig*a@|ENc2LJE(&-3M(Dh%|r2od-+Spf*z10?nn-`3i)0p)=Z($)9F"
    "B@Dd=A^QdeSPlXN;~($zEDlySF4qY4)D+~N{~+ru^Irr0>Ja505B3cN8*=R!3Fq@F?D5|dxza`F+8in+=rY<3Tk#qXPXasg4aWux<R;SJ<!wyY0T>+;2`>!m"
    "DhdW4AO9d5(lpHSSmO#r0;>-K5FG{M3Ih!IJ_;8N<@5|e^cwRN`w0pPAUXNn;QP%G`1;P@6D9vXE#e9gzqZ8%55g1C>3SI5{}aB$DU;&y9Vx5v>*FS3{Miy4"
    "|0JIq=M4Ag9v2^!^5z{A>gdbs%LG2x2>tlk8Q?eTGywlT5X%Y<@5<fc^}omg2f)j_CKD(5L)Yl*1>{ve|G@6~?$Pyu5$@;<1L_SL!}rEM1~4ug1<DcNSQac3"
    "?oQ490^!`t=rTVM0QTqV{pU9xA_Lw6*#_L`%)dxDEfVn-15vv!;ynbx`QGp1`13yjr40Yy7Z3e8)|V_w`mhQ({noZD<X`44Egj<3VvH@}2qW}?ok01g2+|hS"
    "h|BmN2@Em(txnC<-}C0^8Dbvx*1$kqK&u<--q85R0>cLQ?$!at?&ROA{pJg;KQYuK4cy-P24PA34D|Bt<LD(AE&|A(7tYKX>%2FZ72-c1AMe+}0H5VC6cK3b"
    "nB*q&>J{d<%dP9`A?3j6QXR9_1v~XR(ZrR+?@GXGQOf@-3n}C<N0ZqD;rsP2yky?L#64P0CLtRtB*x4L>^0968b>V7?H>jd!}ItPQ$QRV;u-hx3KZHY7|G-g"
    "%<bn1^Y9>#%Hu1*>--uB3H-Go>cbcb8LlbymL(Y3fAJZ(AoV6F0O$%H9uw{Myuv9B>mTv+@z(Vn3Gg(<3aSwQtrp}t(rozt=hxjF1Q{m_*;g$GrYb&@5A?M5"
    "?FHic`L~hQITe@w<t-2!wz}%+rvynA>q6u~EcfgZ`8c@(KPqM<1LpM#?)cLE2|PVEEjTt6$__Q_>-r7D4$lnu7z7uo(##qXpB>ZmEjQKjG3e*rQtX$(*Yp<*"
    "14tbavKXfd8bc%h=g>&#;kqv%9~c)B0RXz1CLc=s@GkHL@eLReiM_iKr6w3)im=QV;^6(<%|p($2gUco_$ur}B@@it*B1=>_v-Ki^7B<J00`(b^bGe18wLgW"
    "`x6ou+xiL^0R-q4wg?LJ{__9X*C!^={08Xs(EF(6F4Y?52>IvpDHZ<FKGX*JEELfN)d>|NAO0f~Ir|$#<NMzK9uLXt-U$fc@D&)=4i*Iu<Jk2P6XE^^8iDZ`"
    "Ead<X5m6V|=N#*`5(LfC^#B3-0{P|P%;M(?_5%_g>>CsUAN}_86wU|@<@5Oc<K*P!>fci@{rJs3@6{W~4*~8D{tW>VMjjpsCK(w070V6fDB=_rxc2z~Bkk+Y"
    "=-cbz2<sri0s<im63GDc+aa1G?hXk3@)+*+;kEt<7Ya=x@iINou{hb*2hsf0>gg5}5d6dO6dC3FAIm7?3G3MFI1k<y`U=$J=MNGS$u}AkWeMXZI{Ez!kpW9C"
    "|1DJu<`%f*_{IhB7U2;>v-bA|?*RTS?ceh*FwHRNJQO!h0p$8m9s?Qj@7xXN9jxUX3rY?r4FV0p6b1>?2`Ah8f8+fC-}^xFI}!o>3oS=L*e>B51}4WMNB|`>"
    "&hy(A^cw3S2L;bItp*?G?)WJIIrt?L4M!{k%OL;`_37>_<?RhG{~6WU=p-F9_)jtDBKZlRwH59mG!5<`Dg7iI@*6W9_U*Is5c%2iBh4cZ-s9N)2N~+S-f#2g"
    "!225}7yQoj2E{t%$bmKQH|GHy@YxjNF)}0-;qau>^Un+V&;<h!HQ2KVQvhZ30#!EO5Dha10xj?7AS@a&H~s1l1JEV{;V`WD1{3x*%OV!*^XD)W^$h>*1Mk4e"
    "3m_rV@DB?EKMVu*A0ka7q3P}c(b5?vE<Z&8`Ckao=vdX51u_ij2^IDPx69?S5#~4iCj77PI1U8$7TELr<LNdQ8WKC*1Q-_c8{Hbu03ieR?)vFS3C73$Incrd"
    "+U^$}&$8zN>-qNoBn>DN`?" "?J{))@`a_Q>BK1NjB-FVfQd?E3ln+X2Vm*$V>_H1o;Y2NK)t=@<G35WN2a_BHra=Lre~-w*W{6C4*k{W>+N_wwl~1S-|>Ci3YX"
    "^zOJX4gvaH&J`y7!r2A$1?JEFBSPun$u|y5()S(w6#E-4qZ~Q>;QY-Hyci=!5)&&Ihz=Xk?+y(l`x5AX9vim_$Ph5qI@mP@&@my$+cxU{2l^M0Eh;cS39SGS"
    "J>U;4AYAJ+@J0r+{SoaA#k3#{G2;BU1nkF30tOh*@V5~w!TSLKSQgkN5De?*1UM<U@bdf<4;JYA78^eM3isjr_w^*(?F|9{(Z>(X$S)Ai<plAK%@Y&^9~<!d"
    "2o1pv{2IX&3{xRI>regq;S~_T86))J$xap(0Uxyr<KY!Lrx1KoI5f@){2d-U4%Qv`oDnzlrO*(Y4H)C(S8q}8yX*Ep@R<Vi_!|B3G66^J=jJTdA?ya*XYTqq"
    "^Iaec=LgUl_VpJl{T3)7+vpRF>DWBO0X_UkCmT4<*I>p8I5F}H+?nwY2&U96jv-Uy3C$VF0sAA{@yW(A6eUUIBNZd^C+8g5^GgKJD!=^%^0=|)5lITso4+X3"
    ")B_2r@j2x6681$YH~RfR;90gTzR<}E0udAduV4@IL%Ht*P6l1l2Qm-<q67oX8;%>?_xk6^2y7_k;$-yQDu3qu?Cov8<u~LW*UQsf`vKjt5(Yj6w+GGxEhrl)"
    "K<vtS?A*oKtql)LNaXtAsS*a?1-jO@>9`%U>{s0g1Sc{-71%Ni69(<#Kjsbe*W3ba?&c8Z_WlDfYW6xd&Lqs$6BzXL;3_a4B=YM5?$?3I%uW6GG~uH8vIQz)"
    "9SI}d-X!$u-U9953@Gyi9tbT-9m_BX*aiLiVh{_$_x-Ua@hTtI|HgChP6WtDD;p&t@7yL4=M^_s)EDy{{Syi&4-efH2Vm+HBko%S5%4n&>J|3$iR%f!1Jv^z"
    "&NcDVHzP1BCfo1;4+-lDY~}hF<rv4xsOc8rR46jB;1deyDd|wZ7~<FN_E7Z?=L9+v1QQU;8rvxn^B5rK7yjAP_qj3)*xT*}A?VQz@f7Xy<iPXY;yS+L$lClG"
    "5&qixAu1gj-~{&X<Qot_%iG=$`U(Z@Iwc<a)v_4k)bYqUz%RwbECCwx0|wjfO(f(l<R&aJ?<_Ja-8$~;017+m6RPq9>LB+E)7cgd|Jyk9&juz9JoM@o=lAFV"
    "A`1BdLg6kd1?d_g^C1o*B?${2QYQKj6b$V4;`s6$AP2LB+z|c>3Jw?m2{=64(M$j!TNOgeGaiAq*gQfa4a~y)_1+f|lm*wP=}a#r2L<)U?A8TPEB`1+F~|`R"
    "Fwq@g(OlZ~;q>)OD$6V#s}}MZO!O8C8}J!7)D>FX2q6}{?Fsw+whPG16ZGU3xG@CW<~A+$DJA1Y>@gzx5oZ1)`_$$Pxe)X+<w8gtuJRc`;P0$6`4b95J^JAN"
    "<Lm<J5ibn>#^f;Y2>Sfyrn0r<>O$jP$_6SxKrQtU(AmP@6!8JrPwWx@FSh!$B%=O1Sl}B7=<Vy`!1PY*EB&+Y#_SLqu<^y^N5nGi>+!}4^Vu30e;Pbp-`&Ry"
    "-0fR05)wQm>eH6i5K=@g2=DO<9!}L2&goM<{0#UY2g&~;&@tE?FY*=r|2ib2|0O0IJpTR@0pR@*UGDWaBPRs<7bF|MGyoCm0s<hr&EhUH6*vCo9}fBOloAFM"
    "DLI$&^%X0kjTrvj+y3jU$^h@Q7q>UpJ|yk;A0HGO6f*n(=nLA?_zNP~^Tq%bwiNKT;0XQ>&lAfW6#~Tp4G{+yY}wlQ^s7@R{uoQt^*<28^QzYY6X`0M8Aa<L"
    "Q~(Ab_4(xTF9reE2MH6Q-M00l(j~ze3@G;U{2eyP>n5rOxf~A%5zN%@{Q;-;HXp4X+Og&MH@ian02KfQ_}l;L5dt(bIPVSN-pd#st1e0k#TL2p_V?" "?5`S<ek"
    "{Sgct`@+`S_9OKf4D2%c@;T)dD^MD=00rx(;>q*&74a3>L-L*_7&-Ov1_J%XASp-L78X0K-~#{M95MR-%{w0!_BaUiK}p{i>G|901j-it?mrh;E5rm06w)91"
    "ZSf7d*3wV*MYZ%($4NXe<@PE)0Q?XJ;{4$F2s;1^=Qj`j`|I{zB1G>S^XXvE|JB*hIH}S6>M9#65D)nUP(J4j-0Kg?zb+diu%Rj3;SS^z?cB%HLVy1f{~+Jd"
    "JOk?XEm>SM+&9hb398XG6%Ft6{U*OIUGr1>1ja`E(j@Nl<GB*kqtYl$^{&wP9R=Sv2cQ+|x~@PeJ3uteJ~2HZ!Tj6c4eavG9_j{hH|;eoCc7&@5*Zf~+BhFI"
    "wdd_a@E+*I=o};#=nn(%6Yd-GDiH$P6#vXC`@0D{{Ms+c;TBU9?k(~y5N<5I4G8<>2E6OW<pB5t9RJ@c%n)9^20c6xQ|93J>RA>8_uS0}8o;e39IN&(04v-C"
    "&e`J?KkW(f@m@Ux3NGg1^X5hS71G_tDrVOHBRU5(O9A!b`Q~S_8TIEpJ{;83Gaw5e0ofqt_)`AWIr<m-Ffr%wO<%~$@AC7)5==q;={oiE{|{XM|NA8%tRd49"
    "fqJpt!Z^e4*y;!Q$kZqyHX~9~4+`%4{qQcw9@^#%*wFF|EE_O3Ds#=s)U@IbO#%QdFRSviE)x_M7uo0B?ci7g_z@oM_aMUZ0qP>u3Kj3%CBDNv|E?a=<sJL("
    "+r!Dt3=9m-E6$EUAxZ`JrWe%LKm26#{Qe~8Ce-{2F#ZtM=`q<H9>MGx_u~mF=Hvku0`~vt<_-`X{vG~m`<Bt{2r|*G23E`<gk0kZ7k?8Q`e@oA<@)sX)XTyI"
    "?2{}mL;?ay4Yue9&l?TOFZ1rd$N3%k0tO==2?glA6Cwv1kT$_DD84ou-988=@2fNO-KgOD{22r3KOwv1?FbBk0%8sI4-MN99QgPv_4)h5k^#U{3(B_@6P6Sf"
    "3OzD%_ahK3`YQ?z1N%{=@d6(T@a-Js=ib}*JPjPvF&vg33LL&55fSzK+yx+NJ?o`6{|w}=)L<s}M=z}q-sk5~814Zb@ZJT$RQt>tFChp85CbR_@#zXI9{=IW"
    "@gMQ&`vnm#{1_Gb*!dJFzzIJVA?~{v4H6~<2Brfg4uSm?{|n~=5C`zw1Sbq8`Qh&7=hPS5^zInc1vU%vFZjeI@c`$(7Ayk<^xXE(we$MX`4ZtFBlise<oNm$"
    "?FS+x7Q*Q%HS6W?G20yZ#tzi(>-+RACH)b{0MY^~3+@06@DBnW3lA3b2@?_R<Q&{81|$L9=ld`O?9mPF|J?8d%N-@+KFRDVF4-3pH1om#$?_HrA{^iq{QCh9"
    "<T4lq4iy>N67dS=*&7oQ_Z0~m>MQry^4SI;Ea(~e7|6$K_4q6m@fH+LBi1oB-vRg36jbRy71{a5@EQmA*cSpU4iUuEw8`ke%m(K=`sUo+O#&k~M&CLN{iXTk"
    "#u-b<05IbU8zm$63A82d^s(;<L-pFw_7uq(@b$Rr=gbER*6hkx>YXX?-RAHW0301gPz~ZsH?FlZI|&K$Of8}AIbJFsvG@GvB?=`AG`ie64H6Eu2(tYc<>D3Z"
    "3<dHYm80GxMa<*rjl3Te_}mdqEhb|NTP*0tK=<q`BmM6X+1(5zwGiyPFdYIR^6{JBMG(g(utYf4yvwWaf$ZB!$S4UH&ogH3)%4~J*3r*JKg<?AL)co?7jPZ7"
    "Deesq$utJ%NHW(73isLi7((DP7M&dMO!&w485jx&3**B1_wgbP`1Cj13Dq3p3>MS{`X=D(2mJ#M!T7zU{^QZzy}uj&KJXpn7aSPz0~rna0q!pqDhTK8*@40X"
    "^D_rYxenjU0tP6$8afyO{}cmAE?3S0qbK3%Fhkzq=-D`|4F=;K7UeD%>IoOnz3lwv4A&G0`LxU!93vL>)C1YaD?A<B7Z%{`&FJ12^y>)k7YF<L=e!Z@-VYS|"
    "1Vr;7{2Mg*@ev{Z#oz<kKpg@&)%)-)&>IOh-RcJK@!0$K(jyD=`28j58SKP52d_UeBmd0t=qM8u@)F`02>mPQ=?uux7Wy(Cs2URYz~L471?E528R<Xv`K1K!"
    "*xNHb{L={C^atJb2&(DL1rPZGmZ|$3EBo&b(&+iGB{CH~e>nRB`o7Zx5djta;^z_=3jOlf2;>0tDd`p}6~hnf0qN5z?#dh-6CgqAI#t%#&lVKm5(**rE*$Ud"
    "A2KyR#V*_~t^>nTH82wJ0@cj*3Ed_N2OkTN%^KC!06Z-X3HTrC2K)LY7~}k#5%tOL3miC3{|-&#4;K^ZBoNXP{!aG(^3=v4*d)s9#1tYS02|~d+4RZ|80_=*"
    "#_$&GyXj%~^$YtJEg9e%__QzbCSlJ0;wRqm4!7PO2ow7Q3if~Q^4!?=VZa{tE$XJp8wDBv4%g%?^W6ve{^kAs<?JCM#3TmK67tv(Ga&G$ARFEi?)&G|ZtDO-"
    "_Sm8(_USMY2r1VII~Noi>*E(BH52y{K_mX~05aGEE(0lTAPM#;M*JBW<ofvt{`2=z!xsoR8xr^Yhbbu;_-4fr`6IV6+vqRr?E1%_G(#Q_=xNtLAmH2IHA&>|"
    "@)|QF%<2#@qQwmh3>6U;-WMha%m)`S*bpVV%jfRp1N8tXJKYcZ;|U7c4<7v-{1D{LKN<E-|HCpg86^%U4G8S?c`6Og-Vn~{UIP8_I}`U24Fxd(75Vk~BL3(K"
    "Lm=DARJbGA#P#v!E6C6Ly41!wEF<cw9TfsWASxu)`Pnz`)D|f&9T*hGHQF8<?*H|c&N9>K4jhZ*L@6w2Gsh$W6!+K;0Mt$sAtM|)D%u|WCxRg=?e`fB6%Bm~"
    ";v)w#A2q~~1=S)t65hchDfIsF^&AFDN5CP3-;*U<ROv-Z;VHx2{Tf3t;S3ADPvp$f3PjMUJ1P`c*DA<F>;~!v4F^vN-nkDW_#@i&?eDMAy*5BP{rd?V0PBCr"
    "<KUt+DgD0FxXlP4`tjflF*3z18wMEtPZnMG?mOn}+K1CL!{77@0P-L7RRBgL)hs9aiWqYREEP5P2&nO+=_%Y12^s$X0W=2J9LhE_<M;**^&Ei~2OSX^@5SjE"
    "whK213*G6cH{k=-``-W0HUt7K51t?W`{UEp;}b6kB`*95`UJHf<pcu^?cFs(_Q)vy^(Y$$3FX`n&?>ab4eSE^8aD|F*ay1d=rAc5^W+;S*c0v){OQUhCcft3"
    "0P*?(1ML>`4CMn6%H7@W`~S8eJ^c9V@9iQg1keQzK=AkQ<MA{9=K)LK`1QaT^U+1wI;`mXKqSS!(g^<e00AESBMbin#NHk=;Stx*+!^um7WgRiEhqgp#uWrC"
    "*zOJ{3H2Qk|KjHJ1k>)W1?2Pu^)VV9GbaWV8oA^B?Kl$NCHnW$n$H%>>fsgI5A_HM#=Q#~2?JwG{rB|oBD40p&KwF)|9=+3Jsmju{@*nrG7-Te+pzN$?bH4S"
    "(iG!l5fVq<O~*o>-o)fI#q%dbz$p(r3K1X{^Qrp;7Vr)pobvqfX3gs}_R2WMw&~patKml10~sM0;ZYRM-}n(BGAP`^G)+b7vB>)Ry3ryGP3+|(Jrc9z@?mTt"
    "JF4^M;T8l8%?9=hD)<dJ7{)0Y4Bmnrz7q)fB1P>9)5i`lG5c5wJOvH9L)ReYyTu%!_3Z-n{2u`&{j<U;CjHpT8!_Pi4$B-73je|qH~aJJ*)|^-Dn0pE1^(M3"
    "3GJ1X<}M)fBPb0^2pHra6uUGIEbiP75bFfkp|y?<D(~RLITz*(T*ews{mcaW2;|-$p9?Q6AAi;T9tX(S4+SUT775$!^w%i8=NA?k0~^J_@fQ*1@gfT8!z2vs"
    "=Qs7p;{FKv0bI7$9njw<JZdT}10nSI3G2({60HOC-0sW9sWQP5{Os}(DLw%t_~19|_V)1Z6eciT{|8kCGZg6QBm3JAKl(-{_|4=0I0y|y{trDO1N}W61I5!v"
    "*!|`G7%&O<Dk0YhXcOh=5b(<a6#|$A6yN{&+Tj}PDgYzI@#!h*4ao!XsSyZE8}>R8{QP4I8|e`K6!z%O1RX9b6$laZ&o=ZQ{Q|NJ_3j_^Cej8U6d%?Syfxs~"
    "_uDo;{`U|GS_B91{!I1`WCHsV`x49V0Qou&;_D5m7$Mvd=*{jD2o3GMDZe%k6aPCh0OJL{EGg<07#151`boj${-`1`$<80*68-M#7Xjx8vjf%N<rtmfA`<^c"
    "=JD|71q2b_@FMZd^co%%1ogw;1^?eE`>Gln3Kq)}+PT#v1@i0|2MHuT&LZjs>+m7q<LM46?(sOhFIPPH$rdm%^z{J@Xz(p7)F~nk@Ikl{{`oE#6!S^k=J*}_"
    "1@;db%>oVW!Q|>JJ`V06&iF**>CE^oG~j=y<j(#By8#REwe}De^8g1E85i;^<D)bo$j{;()D$Bz1q^`)@(Rp72{H!^-rg=H^dTq>6+;CL_ZH&v$qmQd>oWic"
    "3*r0@`wA1|#WtZG-{K}BH75A6_bl}K4<i!==n5Y-DBATk747sFJrga&(b^Ri4Eo<2JPaX7*AlnY`1w8e4;cOp>pJQL6y5O;wcXU~?eh^Q7BAuq6#Nj)^!XAm"
    "_wWB2*BTHiVJS!Z*#R`|Hrx02;NS)y_WkEI8vzFz_X_>=67?<$tSJ2K(B0w=9uOT54h={c{`=uCGWqxkE&1xz{Xz5L0;Cua)!`TZ*3%ULmgXaz4Jb3=6d(^6"
    "-^}Ku2L2)l-U{>X2sbtM-yl5#7ziJ(6#2|KwD;N<<MM$7B=!p*LmSHt?CmHHqWT9V_wL|6A{N|M^9>>1Q7i81?%fL!Hy9BY=LFjO8!*-70{A=w_Upg0>>W(u"
    "7}qiPEhzpSAGP}vx(NCb>L>FL2}80w;vwTE+CW7d67BFq696AB<Mm@c`uYR-&EJpyBMUM!Um(LT;W`J=6!I>!`sMMr_X<i25ZWgE`YZYDAMgc2782B364?wA"
    ")6@jF>HfeA;6mN<+~Qd=))Gh%`PLo-6eukvMG5`)JsH5F{POGPDFhbuQzG;f*y_pk5*|g>@+|b@D)cuwDG&e8*$M;n{Pg1e>czMf=C$o6=@-<?D+M6d$oV!C"
    "JMR$o_O!;}SQYB_(hBz#=VEOF>%=b+{0#l_B}ytl|Hvus(C-TB7S9c{I{)_cN!Mu0`}-I$?FmZC>VNRa0Xq}iF-jKr6f4F)SIheQBlaD|=E%>dEzL41HzN}R"
    "_Z<qh@IVdP=;*%BIu-;-FAM3?0@lkMDk%gH<|5<?F6RC49N{KC+S4iL1>O$&;@JliG#3=@<T(2d2^#hF?8QbQ@jBo!3(5%<*g;SD05B=y(B3EfZw?&Z=pGLk"
    "K@iIN8_L-P7w?}Dax4r->+${1|IIHHDaXJB04nU);|J{fHw9QI0c4oa!2JUaCtL5`76*SA7%lxPG4vJzG~Nk6<la3#%gH0O^uP)y7X>=bAtxv=)CCYGR_Vd}"
    "4k}Dd`R?y0{v}Ex0_ZyWz2fHq!cF}u@Z9$F_QuW~2re5EBJ0rrvq%CV;T>xcJ~17-1o^ii-yxM1JoG5N)$ce7J~kgRzysDE^a3X^CcP$;GaT>i0O3&k9jF2n"
    "1{O{);t{<99vH(X4lfh@3jxvK<OlEe(B{Iw>qesPxN8?bFx)lh$GzbAEA_DB5CT@t@Sz;L9J~$%4er*0E8o~V<=X@X^T+Wr4LlM0P226!5J(UG<HiUf=>ZDy"
    "1Mocm;MCed@T)FW%m~3v^ss>+QZo}fP!_Z?F1$PW*BTTBumA8n-6J0dmCf2$B`7j6*DRjt{qS9y>-=-BxDEE{5eE7$52y<IT4}Jw02>SG-r_Oo-|6TG+owIN"
    "?kx-*7y|mt8=T-E8xF<U1{epe;w9?amHZnKJNo>{1Q__)HSi11p$P{0KNMyC2<AM*`SC-e<3ab&wH-__65Z=E97nwe%N8Fa_zkLc78khwG4El@!t*O9+Q7}="
    "^62af{MOqIJ-!0_8$C+q730;~DkM@_SqB#2Gve9@$nb624<j#2NV2pcLf_&0C!5k6;n&*qLdGSY{Q>f%1p6iFz58bG5=-9ZCHd_hCMwaL00!dj*;T?D044j_"
    "_Uj3}7XI2I?9lk>DlhgY>E*~B3=|q0McrZu@c}Kl*UbXQ<@+HmB_<Xg-6z@RFB2~-7t#dw2K&|!#WE8c(G%!1FI6ZKOzs|85-4e4_?*2h1MT@0EW$F#-u4jg"
    "_3aAz^6DJI0~y&P)!q>1PeBMXm=Tr}LNnUytjQ(yT<RpLKm_?B4DJv304MwN_AK2lO!W8(^AqtqN#Zm|AJYf+^a$BX?+_ji)&YM^{r%S%;r=%5D99Ji9NQlF"
    "*3urX@(kDf4I>KsO3(+4Hv!1y3mfn2xl_dbwK(wVv=tm63iKZ3`VBuA1s(YVt0n#o+6!m{2kQz9C?V|T{?0P**XF|_B_B&%ND=Zn9{_(9@XZpx&`0t05*g~R"
    "=rRM|CKLJW1jOXW2MPTg5dbR*%<v5Q<_ew&KqWf&=Cs;p6Ak|O1L5b;?ibWU@g@bq5s%X!L+SDC7}h)S%MaN3w-*N&IFCp0+g;!U+uaJs9UTWfFTDd)67Mwz"
    "{_Yj?y$a8?ArB<fBN6}t>MJ(f@2T&s<jCA9-|-#j3jGh)EA1NmM;HS45<JB84ekZuL+<KH4f@os3c~s+xY-&I@BbO!>nBtq^$haeyiOP0+q%Q^{uC1nF&6<l"
    "-WwF-X4^RR*ax`+`0TUV`RL;nT@OC5<RioQe=GFt9QySYI2a!&OeFL0fB7^4-`qRm{A%hV@Z%5D{QB4O57+6w3`*BS+x5QY+3EWY7B1eP%AxJg`5nqU^6vEO"
    "!dwLl0`?sG-?Q!WK~wAGD;x6tko6w;4JjeZ+49jUKM)HF{|yo0yD|pt61WJ)BJ1uG_50K!O1mm5|L+ad9R|cC?DsSp@6;*xXd4d}4>Pp~2#^XR7rqz@Bv2qd"
    "&=~s|`nM3$4h=ib1pgGs@CRHk=Mwx5LPIGV?dk*r{_L7J@~P4y6aEy-2@eF{t_t<8@8K4+1?K=1@ExBY9_1_k5k6cv5i+>s0~;wC^+>+fSOG!Wy#62J3*inK"
    "<puKu0Wud&_)z2-_A~_h4+jlE>>n%k1qsXhxA5oeSp@k41SH+e^y3@z`6mPmpy2Wg5&rrd`JXB39yJ3n{_Fr4mf0x}LqG}@@5vLmflBkwKPnw1F!Pi-&n5f9"
    "@(}p!)=CEU^AphR7#Y^{+spVzEer_{OywZCBmG<t<@zV?^7Jb=*3`1z76f3m&>H(Q?lKDg{2A;eA0Q|XvK`3-FW4FU-q7w!)GiL(81?@V03PZf2KiR_(BZ=+"
    "A?X$>01VaO`tc?5Q9(c93SwSG`o{Mv4^sOE9~bcFEA{BxPzdtqU)|>Pv<4FW<2DHN>F@U2C@H<;3tSQ&=J(bP8R|CY9-dJo@5@|8um|AV;YIi~?_L$R6B~BQ"
    "9QQ3E;`aDJCN9hEw?ZN|E+h67t^oxt1?JBj2MPGN89KQ3M(hUf-9o7u7tiz-w*ETQ+wJh#{rVy%VG+?I1`-wn=q%f~4hAFN^)N>B8{MM{`4!$A<QM4<Cl}Qz"
    "3oRGk^f2<)BJdziP|*Ju3n&K{2Mhwi9t}}3?H41+Rw)z%Aqw?88R;6{zqY{L9Zca5Ci1`k4Ae6L%Jf_q8UeD!_kri&)e{NVCs^sI%`)RMuqeD55(Wke2+tci"
    "6%f`b5bx#L${hz%z7`)E?9cP@(oX*@vDVIysQ+!{5=dG{*VyXQ615*B^a=@#?D`VcHV8P(BQMyj(?rMS_9e;~!}#t2_DK~vIsOFx-6YoJE`F~NDLNDY_UybL"
    "{SGbBI!x3n1itR##=oC0AR_k`>kc&S`hhSk;3gaM>pbcw+xZ&fBNXsA_vI10TP+bQ|NP&s%k&dc81LyM0`VCop7z)P=hng`C?" "?Wu1Muck`WzS>(};(qBk8p)"
    "-v1fy+z}=5x8^Y}F8#N)`vWKn{R<aHLgXIlJ)sNa-Wl{a|G)t51vuF43MK$3_dVvy0xTA*0R$W96duO`_Wfk<<2Sw<(8>J`9L~Zk{Grqj;SS~L7aS<*wI=NF"
    "0vXlf7Vs3f*U9D@;`R~#KH(4i3F{{YE%G7fEB+@O9yBB8Oa1i?{nlHxLnYh<>-Q5pD-|;s+s`x&7W@L$I{5%O5ajAr+ra1<`Ue?AxE#3&DcD=*=i~gz4f?|7"
    "!5Ud5;`p=^5C+Kj71RXlF8@*;F%BIv2m~7M@<9a#I0Z5)`Uvw422ADKAsp*48So(E7yhY3%pB0-0q4Ci<pH#R0_Pea@DUg<9YYk!Fb@1SDB}<z`Y!}9#5m(K"
    ";vpRm7X%g&3I?qXE*kI$P9oJ1i5}wZ0K!EuE9UO%6!PY}-RV9-H5V=lR)I$_?#e3=?zOzf5CH$G-UuoDyek{q>=^-R(pc^a(jEWU01@-I>;(byJUrpwBqeM}"
    "1lAhP9~>3q;yDu~KidMq;_+PWD+NH$VJ|lv?HC~V*D(tV|1j4M;|a|g0IJjz#nb`jJP-NMapm*&DK+-|G3&QL`5@CB|MVT}7%2bz0tfRe(f>pJ!(<DW3kMDc"
    "LIeWbG%45_C=<!f^zbGL^AQyXN6il$^j8b-1JXn0<mT28K@<t$?e+Co;r1nL`px?O&L&jR(Ih4MMBeoe;P5OX4h|0=_VM>H=%)zk+%F*-?Ev{pBM=u0)-@#H"
    "2RZQ{oX8aE%<(F``{WSBp8-J;EHv~p_CMnk`tb@CD-Rn3TFKNrPyp)&+1n8gFyKQW2|U6S$L{FYx|!tbJ02b6xy}y;C(sBE&JX(21s4kw0UDJWAnG9ptswg`"
    "Unkw>kb(QKB;xQT*y*PQ80zFm1pyx^ALh~Ir4QZNHo+|JAPnk5^p%P15!D+4CIrPECkz%0-v_=72i;Wg`>y!}z6STU;E2N+JuW8;87bw<llvIP{q!3r1MdY8"
    "C-_kiwdV>a4(#&l)&C6k81&5>P36-I;t20f84#c24#fvV4#zg{9pL8W0+B){-v$=_C`&W(@H_e<B2f?BCEF7I<|5ms7RBlH9oWIsQ6JX}CBY64F9SdC2oUk<"
    ";nU55(b(==4hJCuCJ+bFz9HrTB`+Q-<lFP$^-Sgp;x-4d>@4T*Kkok&=<p!}Capr|`vDddAIz`f3*aT#=1?Zr0Nw8ZQ{~wFBvoeb=@-=C7yO|ny)wTk-x9z7"
    "^)=i93>e-483^<0?EEY5_x#xHI`?WQBHO+q8{i!_*T^HNR3_8C?)bVL0$D;sx-An21RdJrYZenc1OE57_bdD{Qykp*+`uI||Jqf~Kid`@?)2~OJ>|go^y&I#"
    "A_4KQ6BrUR-#ozROG_gO3JdSl;@{)x#_JNR1o-~$DftKe2jChU<reYpA<FUVO633Y&))mXM)>R-5cB8U4GQBj%G*O7^y1st2^QAh4H8ii=l?t?1SK>4={*eB"
    "x7G_e(griyz98D~tx+&5A`-Rg$-M*_88;F6;3VU?xD7eM`t8d4$3^D1HvhY{;P>1PGW5aW)aE)1f5F(sIQ|s87AF4#Cm|QMK;*+B1{mxc0t4d^5Cjbt{_jNY"
    "3>`7MJ3r_6G5g}`1n}1Vv<5Hx;|nDCHU=cb4-P90Q!U})A{R5!7~SsVR4^OnE9O|--WfUb%{U4g@Gbq#2rBLjKLGpI;U=^t*a;1&9o*kIAfv7tzVH6bnB>J0"
    "4D#QS;K}I61nwa8GY0b)LjL~LSufVy?iwNk;1DS0u*K)dSRN7cATRO@84p40^4q&1m>(lJ&chS)9aYq|F*)8K{rNZc2Qkv)0AB~kCla166VOQ;=nMnoqvbE;"
    "`<3eT>p%!W%M;%9>_E}m8QlH-BE%k4>e<8^79JNM-g==D-rfkS`~DZR1M$vF2)^qu8PqlP*4{VD_Tm5J4<y~-Fum#e*B>$cB?-k~56?mX8Q$f+(Fq@N9M!n*"
    "`};N7e<jP=7)R#Fzvu($$X)m|)cXPE#$_eUQZwb)^#CUt$I$s96FN!i6xs7p7zPCt)7QBn)mP);KjqM?{=g~IlN$d!y9eeI(EPFBHT~Vk`@}gA0ntbu8t(^9"
    "B<2I-*qabEIs@Y=66D-OCgAAh>Iej)4G_Ko!2;DQyyF+w7#1to4$J{MGs+w5AV4MLIQ;iOn%c`NQymQDK2R0~=0_j&DDf5xHp}Y}-5@9yv>X8!6!_Bm-~+2E"
    "4d2KV-$Mq+5CO;Z)%Nbj`Xmqc9>_cF2nGuM@#X|C*_{t&93}GY`o+_*(tqSd@cp#|yF(i#;PUqE1WV#D+AAtIQlBUZIVSt`2N5VN6v7z?0r2S}N(v|Ov<a=n"
    "-!(v{1t(F`aVZD(B0}!e6COJ7^U)FC2QNnAG9nce+!V?W&gS_KBMkX0EbmEA^#1Wqmy*rH>rDp8FAvxsoCMA-@*xbp-DmdP1nQmm`|Jhz-{Fk-3oYo{ff(dB"
    "<|aq?Ga2daKl}XH#Q*;Xzbg1M_wfsPF2?pR0x1DIGyKi|=G*}L2<!0B)GRXT4$RunFwzCWvk$}z4M6@2!1OX7J}u@VElca&ES1~Y_@GIeu+zi!l=7tAR#GMs"
    "+kYhMLo)sj0@mK`H4)nq1+QNE6X68@`1}A0{Tooaaoj)oW&J?w1lH0tA~VM$_#__zi{KFpwGShxOuhXr<>o6JDM|3XjAr-a4<XOTAO8}@13obP_Wbz<h0yfc"
    "5zhZ3!4m?)>J}Fc1wAVO2G0Q^>^2q$+w3e71|SpQE$1~P(;?~P8wD2+2n;D21SYQODgWX610Er`@9+yM_v`Ep6d4Ky3kdB92^J0#GYI<T0Q1V(11RJX-R~p>"
    "`3Djy-_siF#t7I704MQ1()u{*_vrQ;&F(rX{s0y&4Dk@u8}0c0@Gl?A0_`6B3hfXP^&Q~o-@)Y_+yoZ%1Oh4f=jr3^`WPAi;Pu(>7xWSF-1^n}0}Kxv7wZ4_"
    "0Ojxw`U~z0|9?OR5iJHO0^|xb<m%}E)gT!ZK>scZHy9Tv^aJ=07$67y>eTb#76$LJI=cY=@fP&@5-%F+CkwFH#qk;=FC7ZktpC|n*6aS}<i+5uF6|~a?*}aZ"
    "N5|$i@FnIV;YQ`%`Tq4~O8dA>0mMB1f6WE}>mTY&{44efAjVP)AKEK7J@X<rls8x=IRX1L7yAqjJ=mwr>J-})ECJCi{{;7`NDTbP0wm+s^A8TA?bTiZ&e{Og"
    "4C?vbEXA_s(&h9$6a^5j<L7lG5EHHs{c5-BwcO^y8RX9VRpwOECKV7e0RGhY?banT2=nOkF*^OjP2u^v1IX|i-|Ym+V8qHR;L;cX0|dC^84XR@4dUIF0tVLL"
    "DdRH^-aQyP6ek%1&(~DSN9+~^0J!Zs+Tt1^=Jzo0H_hVl2J_=8#5bQ$zSaQe-y{mq{o3aR^XeWvHZ42<(c<dF?cNsLNGt6<7BuVIoh=3!^fUP=`t=CM{xj0="
    "80n|r?l<4=<gr!X+QJ3kB54RA2HyZm_1Nj=F)1v6_Z{Q(wDB?-FC0ke0^JfM0}b8_7x@kiwdv^`8UXq~8WqLcH#+wfvBwb-3GwFq8?*_x89b+G*&kTs@b)y}"
    ";1X0@WAY;z<IT0dOAJy4<snE35GFGH0onR2&;v05++8`rA=lFJA2ca1-77HV)A2191+fqVqWYo&3#IHz1yk2jF8}G`7Y~yeUjs!sEIIi236mSu-|*-2BNDF_"
    "&C2Dn&=V9J?X)HH?h^CQ@yrk83N`Z$0Gs=`^&J{801rCt&m|1xffg&g0udYq`Txi-%)AX4_67Gw@=*%Z8XEU@ML6=>KK}?6^DH_E3G@%q!XQEz!pimm9~BWb"
    "JKzo-1MciD>JtPCi1{AlJqr5Y{O=4G<@m7k-vtm32g&Fd0vZhU72r(p&IBPc?J3De(lFYmDL=~UNiqsN3EV3mOC9G=F&FSlUAHRl^YXnVJkB{8H{kjAGSJs5"
    "=+@}{Wfd3yTo&XEA;uog8|&356Y~872J!LntN*(=+0Ees5=8weR0T98$QcUk@Cfl{F)7{U+1umw5$ZPw;nPdO$^ZiyMGi37FV5sq?m4;g&u`t*K-vD#)dmbA"
    "{kjAF%?BPX(FG_G+@;Gq4}k>H>$}oN5cTVw0`cQ3xhB8&`33qXs0i-=$pY!#(Hi~|B;D-USLN`z3ho&#7#$NTRlcz_>ACzV73Tli^7k1NG#kYM1KIfZ`R+0n"
    "`1AuL0`=WSOcBZY<sTsjFykaAF7w{=<uC5_8X3*%?ex_L00kq{`XBby*BR~C?ZzlR6iEaL{09KX`oagk2^$wHG#CE*>OSi7=^D@&JnaEGJ_Y;{n7#ev5eUWa"
    "INbvYF7+`PH4{WsK=&{@{a+Ci95@p2HT?$OB@FS-HQzwxDXUBH>JRk<4<z6U734<g{ntwLTpj{a9aSAPzvk;A!znQaYC99g73k6$Gv+xe{YfzS<taoe-S_aa"
    "5!>tGBo6`09_jky2?<>O>)-kF)d~>N=mW;q@)r3o4?V*IYWxM(Ky?%y<pc`VDJjpxB=bh$I?@XBI!Y%1z4!SN`zJCN<sG;G6d>gX^7g#jHt{9=2t2D2;36u{"
    "?)(PQ9OU)T;U5by=J78cBPAgIz4fW;{2(wp1`tp=*G?TzoA=%>(-r@#-oC&P5X>0jQu);!#1ujdD1jXD7WWq11_T1!3kM)D)I{?ECgCy{wHC-s<?H22`RK>$"
    "_4?lBL(=6e5=b5@0S48w;Q}b~&l5aG;_}BCd9^zR-Q^}8P!S9%<S!r%^2XxY6b35M8#5=a6dVltLm30~u=n=_fg8x<2q>fs4(%7g@C@FL?h)ndzu?we7VjY;"
    "{ImY`SubGB<}I26A`S|{0Q5lh=nEF}G(+VO7U=W@%=Fz8J}4^_ATSC9{`>^CEC>y})!iD`lK>END<a|72ctRB@YOIBJI?V&{@VigD)1i+JTcBC|NFQIKi>}%"
    ";<M%Y*f!~|3FPV>7qz}7*b*`#82LO?>mD@;t@9KG`5`v;EF97j&n^b(D;4SX<R|g;CKg&G)?y2jw9iXRD)ai}+}PCWH#GtM@yz)p{Nv{0*E|&K@%-V36wWIU"
    "yBqB3*V-W|5hViXJ=GpsxDWvIu>bzJ^c3?MBt!A87OnW$9V6}X2@m7i*XZHV-5CwT1uGc^Hy{_%&*luXfy5Us`pW|ZO6Jh)D^vR`;O-aG0p%;BSSJGB8k_V&"
    "@Guti;RX{8wkqw+{SgN1{s0Ku)-Le{&Ic?n5X2W8BlpV|=E(Wm*z*AVHUAUq0^tGI&O{dF0NMcXJJ~=d8csV48t?V`)H^K^^yBU8K-L1@_VVLy@FfM;92OA_"
    "C<vJw^T6Qv91P;~Bj_0JHTn+`&n6KRAIq-C?4LIF<{H{J=>^FP`70bR@Z+)C5!Yb%^A17l+BD7!{mAy}=QY~R@E{<(Iv5e*IyEWVo)an3+%E|V!#~LoO%ej$"
    "{tDE_-3qHM2Pz^0*CW7F>fuI>`wH6nkQ2wa1V7jdIy~dhd<7KNAMi7CofKK!3Fyx6(&p*?^z<4M%QXf+LM*=;-90-W(DN%A2s!Q46fRQa3TU0`v~4N*A=)MA"
    "?DxAG?@+n#6d?gLKJnTvB^cZE1qsm##nt64Lj?l{_p~tS-U!M2?f^O&%*`q&!}vNX1l=VLP6_w;GUp6LG$4;CFWb8pEt%s1{TbH={R;^X>=YW{^!5w&e;Un@"
    "4c|TN-mv^BAwcSZl0`*40{<{JvNt(80UhfuD<Ucq#Nt?c1K|4~W#ZY&+0)<MF3a8g-6sIL>?=^<ukf&|9sMF5{$%LRGBhFx>W<~#Codw{@HZo?&G^?2#O4I?"
    "l_U)ACB`IE0X0MF66Drj1H0|m2E5*w;s5yZ%G44L0RZqn_|NM+@bcx=@Bk7HC9?|$4DABS{<S^oL;%LC05mfS)6Zo)G5hufG7(5H+&38o@)z^%%DDs_>KE@L"
    "Arce^SuW~Z{$SGjG8N(s)9nKxZ6?Y4P_x?o-r5lP9q`REv<+kGC233?OJm~d9|Zy&^)N1}6)ooYJInw%-jA;$3(~|3^#ctXMEmaRBOl}11Tjna%R@Yp9R%;p"
    "Ss=^2BJmL5LImFgB*D-70QCL^6bcm(HP!bc9O@0x8vYor@)71xr1;Sp0}Jy4EbP|(ClcY(>p~~m{xjjl83FhqI`aIW+BEC7A4l}}=+VmU9m@?h?Lig%+3i6("
    "2InmcPJz-Y3lRD-^%e@b`r{C0`2ErF1}f$U-`Kf5?cf;xB<~a;^;h*S?*0i%_!$DlHYP6<FygI3J?H>0CKE3mGb_p#%LxDgt_SQ1V)|wX{tFKc3BdU|&nFD#"
    "-Szp;F5m3j<08iWAng;{2NVMKU(8b;u@CL?Gav;R+xIyh_}cw5PVdVaI|LKg2<RsdCmrk(<>CG@`wR&Vbm<w;3Qu!5=<5z9?*8WSLm=4?3iE&U01Q~+;~(wG"
    "FiAxH<3u<C!2AZ~{x9YwDC4aL)<4_=2|Usk>8RlM0uCM8-|zMZ>(JEw+!qVhDN*kG<mB5JsLibB{!9z{^!ecHFX!mo;6K&Q7vCEk`xeyT{9k7Qyx!j-1SR(?"
    "{tG(^BkTw&7!da2De=_z=pyhp+`$$G^|S=zBoz+t8yEXKj{qbN6Bh620reLt8W$qk@fNxe?(_B5=sgAN-VO-*=m6O)6aoAIz41RKEXmX23dhU``w9<DTAb<*"
    "%M~sMSODbR`_|qg15g<hLMS3o-$4#E|5@wCD-aL*4<hmZ?KH{4)%4lAOuyG?^Xta+{}=QW^KTs?E>Hd#IMPwz77)|)$tk~Bf#~`Y@8k%(0ia+t`48$a3Ih@v"
    "EcH&t4KNz^^ySPl-S!19>lN=|$Vk*I{`L{d_teF-{u3<^00#u;7LzIH6w?j@!q67M+#cr*CKx;pRLmbAGu$E;1j^F*;V%0cH1$VP1?o4>1lSh=^s*r(C<7lK"
    "z|u_>4;bX0{pjW6oZ!RuD)G$M<I~g#^4TCJ{OSN9>$LU`@cs|Kty4Dk12d)=`5q7v2j(~P80qpEAk4hk?+`=#B1QcrG2R3<-5=ga3&s*y{Sxcv<_^^$veNU^"
    "(L*Ht1P9jL4I$Af&nFZ>{RNTa<}1$aDkK3XIO|0e2IVju=kqlB*aZC)1rpsN?;#=!{Qcr0au)i_@8$g(s`%s&^a3juGWqi2IrZriPw*KU=KAbzoe}!==GNKi"
    "?)wRE5Cj7@<LUE%<iPSLArYsN8VWQ>B`e+N*Q?FJ0!2skx7z+5AvPT9|2XAC6xAW;^Xt<qJL4iL|2h8$0W=Kirx-xw<~hLR3<=r%DBs1+^aRgI5(4fV#3nMo"
    "-R}$!Ng|@@@h8LE0VvoPUIF#$4qXQP+VfHr2<$x9<1H)RGR*w+3JJ!q;^FM^5T<{?v~9`9z}_F<8~gV5c>M(I%Oj5ZzL3=n`}y@mNH(whDlZWKDF+x5^V|$M"
    "A^`&1_W=FS0sR`+(goS*<!|ID)a*qB0xHrE5Jm*T6DpJ^F2wCq3-krp2DeAHzt#T`%LfPL_ACwJ^9MmR^Zeif+{`5kO7jlyxC$Tn>mN$m2m%=>;yOO~;L-j-"
    "@Bd#877G8$?Bn5;{T93hCMFud_!rhI<mVJf1=0}R=`-LpF;dgXgVXyG1_CY96`k=E_A&e_(H9i50#D)?<K@%62lPZ$;~gIVBF8qmCs_%|%+lxG-Qv{6$Y~qX"
    "2?QZN4g2`)K`$8ot>N{p9<J}+2Kc<o1M}Gl0R7m@1{UWCzxp@gMezL<)#d=>$qOM50R#^VzUu)EH@O=EK;^U=)9e@%JIeCt9N|vl(EuGBIqxGA-6a1IIb{F;"
    "=`;i2_zOiXf1Te{{@V&ZDY?cQ04N;)82T{i%i}fb?kD37zZ>`a@VvTE1gN(?`Y{0V510`))zCTf*~kY99O@nt^5|6(5C<&^HV_XOFzNW?;?)KOIrH-O3icJr"
    "J^CN8Q}Fmt>!}s@Ded(C!Qb8`8~P&864(b0EC%J>%?+X0-z&NELKov1Asy$jh4{@k4hz;@798j45wz78L<!OO9uVj*1Q`YGCbbFq0w@ss@b2>t?(Gun1`gXQ"
    "?Ir5={!k7Z3Ib33ECu)V<p1XRyA~?;Ge{@e5$tQ%?bI~Q1tt?V1oX+*@Bh=u?I9rGF~7?V0vjGN{s;^C6C2mc^CP%9>HOXsCnL*MArVPD2p<It9j!qV1-JDv"
    "2EfcU`3*A>%l+Z^`v%m;;n(UK=EBMr0rvg^{niiV)&UVB{tWC10OR)}D&7wl#6(c!5f2I?I|t|g_WlU$EBWTSEBE}{12X{l=?UH8I~D>9`R?@S3l9zYC=446"
    "=_e&B))+b1?-$V9APfi=-~9&sOvUm7Bmm}t+!Fvb&)OaB9uwNa1>D&-0|5Lc@Esg5^#2P8;{z=dPBH8g*<sN$>+>ly*A!0e$I#{(48;Aq0S3biD;^mE@8b5d"
    "2+r#n-vs&b4;&#PG2buxAMo&z5f<;_D$Uy&3&kPxBGn1k1so^*2tW<bBN`*1zvm##!VbVG4+#zB+)4Tp2GrL0!SFl=@f5=s?eZk10SUM3PW)B<7}>!w2=ffS"
    "(EG&Wr1B-v{m1w2E8(}iybUqO`wBGd5Ww^1>iF&J0}<1X`SSO&CiX8g_4wHN5fK|B6tLVVG2`Fz92X|-Dj@O4;@b({<PQ1y-x2U86R*s&YY*@$ISd8l?C5{<"
    "{Q=<O;}!kt4!!5i{@f|-tIi`68uie;>?bDi)f&;~GRX?fArBDLf!I9nItJygM(*0^%CtZ{yf7Q_^AZg|`w8IZ^924H2j(!@`xo2|5*!iW;~Y!S^BK_d5aHHF"
    "7(of)CGq-X`8x6j`Re}e2?Y5281(Gq!5H%+@=xm$;~V)s0_D2nH80iB-zpp;_zKYh<~b1|zB11Q#3KX>;uIp+_}la1NhCeo1rZDf`v+Va{}#^X`!4O@4I<|R"
    "4;mc(^d0uz6B*D5>j)O$9|{Kh?Cc^dCC?`K$rJa_($q2o7V6g*;pxiw+Y1{0=o;@A3kdZ$-@Y3t?9EC321PMc4fW{`KmYFz7ML|d82l3^0NdX32^2xr3{VgI"
    "3Jvi7@=YEA5BmYe>JAbI*w{Za64fU8BiQyX20AMp?$|&;AnWhmB>Ljn@ci2e*Z2PzCi*=p0r~b0`VOrQ1`_@?!3y^LKp%oUP4(g%GU5l_0QdqI)b9ie0`=Y}"
    "Niab=%@)oH*asri(7I9_8W<5p9`?Xs^d$r^A2jJ37hoci7@!G6@fI=~KPE)Z!l^#{IVS+vH1qHL?tjPE_b1`yN%sNSx*Zn6R?LO~4*cWj7uq2Y+zJUpun093"
    "BepvI-vR>rHU{~a4ASioOd|%_<pu5r1M2N7(B}sd3>zpN^7oqm{URbM4%iQgBLDwAzs=hl_{Ien^y&2%@)q;I9P;G-0|6-o13UTVMD-z5{UQesIsW?nLQv-E"
    "72y%|F!BZS<2T$5fA|3c^7;$;=(*D6=L{;(3=07tE+8hw^%5H1^x7!g`1xh+`qwh+>gg3Sz%kSKDD@2c5G(ph4el5F9wO}M_v$Lz703Ru)E(vI%-lK=`t92A"
    "6%`Q>8Jgq&1RgQ|@6!^-FXle`{U{A334+fpAHm`V7x(t|7#i3e*XaY?5EB09+bcN(-1F@aX7i^I5&Z4%0gnMK0UP1{`{L*8{R9*I7*z@>;up{p-tP+|*3}Ba"
    "Xzs!o?ENG7Ez9)5UGgVX>AD-*^B(7_I19hz2_yZa4>Jnb`6}V8hy>~@`PK{$_a{IuGs7!H7``p<0PV~H3-~?x67&2BHQOpcB|`QgyXt|!LdGre6zC@d)8QIT"
    ")4>VdA=Ic4-z*e5J<jkJ<+?Nk@=^%<?ZeZ<8rnfF7AMOh-xt>j#zglgI0`uL4<RQB8bI?i1@reJ0R#3&^AQiZ+B5>v0uddsEF=9E0`cP{)D8p&Fe5JkFcv!z"
    "1mVIS;XV@u3*Yq4-W$5>LIfZn<_y)?NZ}&tJS*@1BM3491?eN~?auTW)$}Lk`44a%DC6S-Ot$!}N-FQu9PgAUDI5V35iuP74JQH?4mbz)_e<F>u`m%8)H4vQ"
    ";8mZzW-trqJe(el+cfs^9rEn(oJnH16I~@pC$G7Zpc(n`JsM8(9RJA#+xZM9dnCrt@VN2QDIU=!?e@(U`8wCD{PV@<_B{y3OD@?7KluwH`qRBJ3E>$I>(mtD"
    ";>;H<T15Hq_?I&C`w~hL2JY@a5&Rmv7#lSG;R=89%>oqKu@LU!;K4@z6cdC10u$>V<?#3a6aq8<To>-d)BX7Ps=3|>4njm9zaPfR^c-vJ-mhK;F7!+P^+IRZ"
    "M8x&p6gA8KqB$1F%mDi$ClPALj1cx9LeJyO`e8h;6#>vA`vdp*2k+z55yi;__Z#dF8)UyA{Ruz>L>$5f4;uyG2t&>y&pq|qBKq<f6sHL%@&gUu68%2h@c#TL"
    ";=KZ}>G8|?6A=d3?c?_e>+;zB*x&dU8tKmb$Q38|{}shpwJ9VL;qMC1?&l2B`V=Jx0?X0iCKLhb?EK|BzwsNkD()xa77!-iWBByZ6fV}x^~}}x#@5or@5Cq|"
    "4IbO^(f`>I#0I+;_ZH|d5eEl36$$Fx<`TqB^&A-Q+aMbC+A|ah0QT`!-~}!4_eAs76Sy74E7l23?R)A=>3{1M00F-i%m)h*AIS#)!bSYk&izEfF%=hO9m*~q"
    "_tF&>`|<zm2J`diDZ$3p^A@@7AN?;7p5pZ^9Wpuj9F(fH%>M#hDIOC9B`o_d4L=L}=`8;!4)DmiFBmiD9Mkl)=D6N33+f%{;2zmQ+z1da_ZjRTC9g)@P&4P`"
    "^$c1n=GnFRE8ycC4ER0nvJ27M^8Xdu>Ez+<7vB8>lNAdD0nsZ2<mAxe21K*F0wnwGH%%cg;vo0$0Sf>Y{#^zNGiMkC?" "?luPX9Eicy$i?C05sR=8!1OBI1Cfv"
    "^&i{ty~`5O6X)hjyUHopx+yC4>4E<-F6a2sBI^_&=KxUt>f`J5BpurU5)lCG2rCQY?imLZzth_d4-zx>7tPHc_BQ$X>i^vhD(&Y40WLEt>L?LDyb0y~2IxA$"
    "4fzZP10LkB=hDQSFVF$3-#63+1?Gz(Ko<lLA?NeQ<oP%Ex-QYaJt|5V^92h?Z}Zzd^=Td_P0|BA|32nB&F|0`5~lSe^Y|h4@9_J@DC~v6*|<0V-yS#@_9QpF"
    "$_W0>^%4f(2oN=aDK^RdNdE8Vr=o{3*e%N|{T24l1|T--5D56e+O0wUQv}lcC=wI)^zr2E&-Xq&>LoN2A15U=t)H;T11Sw02tL=sF)bE0x)QbdAG=WjBBCf6"
    "8s_Z~`t>gE-TmEW5fv=<8Qk~_F!BNR6*I!@Fy{dwJ@4T9f$=WS2-xKDAH5OMBhb;bE7cp-9S0fh&@(UtI_@6BMBDp7<yb|?*w^RtMhqR=?" "?UfgA>`Na%;@$!"
    "?h^z9`QkGL{T&MW%I*pSEED_v6e~N*E$uQ6;wB8;C)(`Ey{_XIF&`h^xE0v?0JzEV7AWfVFvGzp1kpeG3;NI3PE<_@-vQ+Z!WRn|<O?AEI3Y|Q(;39%WLg~e"
    "JX!DK75)no1TY1L+y)TW`1$VOBnts17!E7n{{ZvmvLFoiw%8;M`vCq2z6IST|K~3}`RyZ{=PCBXAkwf4^Y$ku3;*@}5+w2`Amb1(*7gz~2n1LK;m*(B&<`}("
    "^$Q2=ROR5!=rr#r9O(SV59j0ZA_alz{RZ71_xIxKK{x5=BM#}C3nc^F+6Ev2Fa`P={r)@p3@b4A{|-ay8r$>-2_N1E_$=tc2on4383gkf?M4(50uvoE{^#E6"
    "|0((Y`vm+j;PD0#;VkDIGYstx*bpVsJpc&sMAGif3Fs340YC=~4&CSN7~=E*1}q!!?B(|i57p2l;2J9N?Fb_XxcRX7AOJ)I-~bXY0`~LX^zA|%^{NO77%UAc"
    "+XCe?=i?gK2S6M8-w9Cd<0Uil^bs8o`2ZQ@<|^tZFbBsK@C4!q!yfJ@3gYt&6YDk%1?Dxd=+!0<6zT*j043Pk{vZnR!}kU96B;Sx@az%2_#A<@C++|B*jX$F"
    "(F6GC1qas%q47%o{RQg=`aswe2MGlM!ObWN3|q`E2@(oj3;#pw8Q3Il3;znz>bKwz9sCs03Owol3&IyE@-*T6?D*s;Ua<!HE%xr^<|^<<_c^>183+ov@;(sx"
    "7tr@G;=l+dF$Do15FA9fLp2Kh>Ol3-P0<lA*$qPR`4=_1Gug}SCFv&NB-613=<GKV6TKrUE-eq^EHB;qz$^PC^F#g#8f4qW5cu)DKicV1IuYE*A>--bIO<Uo"
    "wjA@}B1i<zNg71q1LtGo3(Cw_&Pod({qVyRP3{jJx=ZWCASx1R$I&1P@~Zsr^vl~66(dyo#J)WAA=2~uBQxU7+(*m<*dPiVFV7SDBkT0n`}f@b_v<GG?+W?x"
    "4DI+1*UvH#$qv!f;shK@KuXT!r1<55`tG>QWz3`p_z5fNCsQ5<9P|Xz5d!KP?JT7*?<X1T0R0}*?F8fbU@-E+x5Fh83I^Q%|LhG!GUPNjDa!uU2r~2T4=5e>"
    "5aP`?7U}miH%AfZ&h0xALov)&0L2>p{znG+wZH`R6$BaI^bQmn-p=pk9|Zyx;3ee~6&3TZ0Oh;N;VLIc>*y@?0X`Woy5R%~&-m%+=B(Z^^ZG*A&@(nB5B?qZ"
    "y|k{>Pz)W{Yuy*|=SkuF5itlPUr&!r5y{CH<?iR%G`Pu_>(BJ#DD~}~jt=y{(f05VG!q6&CHfl`Gu+YZz}_WW@$Ir0{P)5RB>&YZ&I8Ji5)r&d{x=-UJJ&6!"
    "Ec}uA<>m!J%n~E}1yum(oell$^x66U<QEhT7$*2Y-$J4B_FC7&IXw$J4fq#D6e1BGCLRa<GvLbe0LUCe-V4<Q3G5;zdKU=c4%=or^{n?K9S|&6G2S8b^4r?+"
    "9Rm^WFwzhsSV9s2t=Pov<?;Cq2kZe9Gyc&02lFop*6H~lfA01Qwj3M~)VV46B<U{v@7d_T3Bl0up3u#3-2N)$O5E-y*cbH{`{5tHC;u)R((FPP&ACh0^e0m0"
    "{Vpg9_ZZLi<nHRZChsiX^%v&&_2Ufm>iEqb0~P}aHfh=<9L5v%7x6<G@8<G62qqcb7#k4Q^&2G-82BdX7v~cU+XU(w>B;CR&f-Ss#{jbP;0D|OEzJK02g*tp"
    "7%t=pKPWQ@P!2Z}xemhV3D5rm6EWS`Pxlii`sFzOBQ@I|;^8z7tm-S(<GmI!UjjPo^uPr13n|*{Nfi@Lw;K}i_#V~y0Np$k%oZ&N&BfME9~cG&&G-Ks6bt?*"
    "0^Ahc;ri*>=GXAsD$gWA0NU;|3tQ&;TqE@75`i)g4^IN%^9mWp1Qygj-ZB_O-z5edE?WNR0qiIe1}+Ro<Jv9@=}@5n&QIzvDI1l~BjMZnKK{$&?KA@>_bd(F"
    "$s;pIANDZTD9tng9O_Fx5gpVituOf@1CS*ZGuh$(9OCdG>hszH|113v!ORT>^VjIeIPC`EOcK`k4$TEU#OWb52?LwFLQ7M*%|`a-B_7ZG*ew*&71<5~D;pag"
    "wBhjn+417r+w<JP?z*(-`6ulTy&rMuzSti)0r3a`ATZ`y1@I{Z58ToL4Ai=VBo4_DBkJH02>sXz`1u3qr|f_7&Khjg8Ba(j=_@1%{}c)^1^x!=>-*yOChPG)"
    ">=X^$^ezzswpz^$ya4h&`vDLh9u@EG=N0HHGX2dE8qfs|-Q39!@D%#^0m<x=KJ61B>M80B>hca84q5gs1tA<38tL2L0PFua2@K5H5eWbq7Ssy%APxw<XfYA>"
    "(JL3k@T>It1dG-q=@IPf79v37Do_|1L<<TK<re`Z_3yyT(9ahLF4Ygm6GQLsD+lN*B@6ZX@j(|1#Onk*H=IWHJJtgv5*hpD?eH1w?j#dF+%FID<3Q*TSLg{2"
    "{4lxg0qXcO(6;LA=@;|{HZjxu@Xf2^wIb`=3DqL5fB&WmF39WlEBN=>GBfZN%p&Xm8VcF>9N7E?^CBwX@gQ0>@(ZftQ9c8$(I~W=0;1#vP75G8rv}>(^ZOCb"
    "1?CQ*+%^OF(jDq6+Xl|rH1`w$;yWSy!_E^&sWT1`_&NbH4h1c<EZy;cI`1OkFErFX&JWb~8VVaE*IKse==sDtBJk}eMF9594-p=&0MsV(62s}|7!;xD1ZrUn"
    "-xmqq4@mC#2?p4^LEyToC-V}H`6NCjKoSAYDc=As^QATVHU#|{9QbGZ2Jsca&$_}KH}*^Y00`6iSN#dO0P7__4^Zm3yWP+%IRp(RB@D?o3lh*Z(*{=C@--JY"
    "qCy^N#2(=11_bpjI`SvT&BosI7`NN-ekm5}J(XGf0sKS&3OKwd)AO<d6XoCuzue~K8yjB<AuLD47$o@}!QL?M!1V7F`6a~tA`%_^<FzxzGaa$$L%Y8%?myqP"
    "%r)a0uQXL35JfW_0S+Mg1?dbHCL_ew@3p7y9N*E=8{fV)68S4C8#NK(*Y&w5@J>A`HZKS1?={>S_`Em@=?v~c9f9!S>-#(x3}NR$*GmKOHTfyY=GHU}^zYOi"
    "_+4BnC=w(KTpSqWCtV2m<*gVN<Uk=)ML6XJDAmyh0qFR+vdj$lwiV{YBh=R2MdHI5LPZwr0{Pq;I7{FeI=>U=0UaOr5Fls}*+xDBQV=3e^TyNd3O@?}=|cfP"
    "1Og#6(g7#*@haaD5(+lf?BL`Y9Rn1=&<+sp`ZV?*AOH8u9{<Yp{y@AX<Mx64_6n)}C^^>e4)7W0-|ig!2w^%2(e4!B)&vd7&F2{u$aTOe2LuP}^Vt->3J%y)"
    "))LSj&&M3~QgH9}yB6vN<LdzR(K_ug+VH+n8r=~5|NA`fH4!Zd7I#J;$@vM_AOZYFp&k1B`xP(F=Fwx!!W13qEereR8O7z}_U;uGAhY?w<|!>LxD6l8Edd@H"
    "-2){zxEd|+0s$T{{>B_W{ToRj<;NEV`w8^$82;!K{pI}`5VZ73MGqSN*(Kr!AMw$-69XW!@Bdx}%?`dA`U&qF|Mf@QA<`ch0PE@;{S2Sy$M6W@7w8lLCeR8B"
    "ED;seBkILY0s1b*FBdE-74P@sHS8-s@8Qxz9@)clLD%#HvdSqm-xk)j6eR)u3=8nd;1dPf&jUH&>LM}<3;iVj4I$(PS?=}!yy)EC+dcjkGy5&`0Up4>>IxI+"
    "vl;C2+9%xaE|;?46aUNF?hhmx7(D7DTNnTc@$(2C-o+FHv%A&!5cCt?<QVqb7Sq898aFB%-cSB2PY?<ffge6V`Rc6__Q)W`tmXup-r(36`uOz95jaNt5d0bd"
    "3y1Xbxg5>+9P%>Q`z|9-9=Qb){36uq1uPr?7unePGEfwR3mqSl^cdFVAPG#w_Pv3LK;!QMzR#KZya4<}Rv9iY;ouK1U>*A9BCz`)=Hc?|EU7NfsT8`qc3&~F"
    "6TG((^y}f{@1YaiaN!FHzdkZgV7AT^^v)9DMCDHSF&5nI<?cQ$6({Hu3o`uI%|Qn#A|3<G9~0CHzTPG6X~GlF?$8nEw*deaH3jhO2^Qxzwm|aKZ)X(<0WNkX"
    "9>MVzEA#j$CdKwD*5)HfJwEcm`~49R-2*8Y%FP|<^tD6eK1206{k#+YGqDp~A`rLl>g&GzpX<fuHwp#$;!OGy8VCLo;|u&g+$RM61}q{d5ECQ$8XfKMG4>PV"
    "KWIVd(CIui9mLx~;r7k&_s;f}-5~1QcMbv$m=OaL@7o?a4=TGUfhQpcz~tydAEqq9Ci}R76c)k#^gKil9o`i)`XUbF7&PiwK_&|=!ruicVA%7x>(3N0+SnQa"
    ">k|nbHdF@SCMrbD1v4}2F!eG;BGlfW<mI;e{QVX97VXp*$o@w3_tPW~Fvi&g2LSjb=MUQW0|qH!5nKTuCM4D{@k8;{wYmfY*|aAP2?4n&odBvhDQXn<&-l~j"
    ">lGj_Z4<^f5$)vd7BT(jy9)p2WfC7N`B)o4@$KU}KZ+_R>EUG267&hh$|LIl6uHGK<XZ_MIYl8NqaP#dIn>!F9{1zd`QOmUEGE61MG?+{BpLR|0UYJ~t2_Py"
    "aXI4y*Q^W*0w~|})CTD$4iNnD0SDp*>DI>o3p2YN`r5_U<J2I-_3Py9KnYRl)50b9*X}r0`rhUo?" "?w~`(kBQ+B1j_#AM;HSH|Wjm*AMgRH8A%kwGi^rq|D#?"
    "EEVJ)@(T#y7Vr=TIk}rbE7_~X@+MN(@KZX}!wSk1*zp?w90U~Y?)VV(0s_tUuM_DrCMLQ3*df(86g$iJ3&t_d^Fa!z?I7UD6iPTY#lZAWM*1-s1q%nb1c(&;"
    "AFUbyCE5l>DJ<&K3l70C6#()A^>F*^p1kl%uXqS8EC1Xd`Xc-A0~G*N4X_d=$k_!!+O8S&#PlBp^57Kq7!}CS#RT-~))V5@)94)eA1Dp|`Rd;59uptF*2)1H"
    "Fb~Ke1-B^s`YBHC*6#{1-T>PC%+Kf&1QGn&ll$xD5exMSG#f4~BpJa9#pMeb@#!NU_Uii&?-Sqm)ztv<%oqRg`X=u&8T2g<@$5A95a%Ee3Nics-vtET{tF!8"
    "fA8?j9PHFT4Jz@g14Q)x8qDbt0Pf`a{oy0m`l$ad1Q0L$;Qs<V=?Ne=5a9R#v+@J+2U6-2HURGkArs6m1Tp^$+UFM-+ur0J*BvlR&*<je3>M!BHy_RI7w)?&"
    "Dh|V^FR|<*VdV4!8ygJ!1o#>;<Q5I-@FSk;-XG<vuoLqmuN)2-#T78b(J%H5Ea=le`6pWr`XkRa94s*a;V}W`DHkj$BC^^#Ma$bW6fPPi`tb@R-sRIq<G%^f"
    "=g#COa6=5#+ZKTq3KSm~rYH&W@6RO*JH|N;`qcvU4BE!m2dyFa^!E4w9L^aO&hjcVECt5cxa%JT>DI;rE$0r6-!%mV^ji<+I^ERtJuD*B=MVJ+1i$LT*T}u*"
    "H8T(S2~YYPOBUAX1OmPK?I;xU<_ZNxG#$j&wi^cI^g;s;&&L@z@(}#@^!CynH#*`7JqIK8$+rm&@$5S!^&jCc986Fl{N%9k04x6L?%2Z$7t1H=4A{#4^%KM`"
    "=IRU3D<vu7-6-`82qN(m=oS4AB>oKp_yhwhfzt*9)*uoK5-J7?^6Ta(0PY<+Jl633D;+4<1FP~Y1vewM<lyNm6cO|GCJr?V`PugP%oFjm0utf!1J1oQ!|NOB"
    "$?`Sk65a_FS=?GE%HkX1A12Y<=<6o@3=cX00PH}-&-oYYEy~K)1nun#{Od0xLG|Gx<MiD883H2u7alt$J?s7|(IMvL=-|;e2N(Y21PLJu6Xzll!RHqUDgVtq"
    "yBPT!3L^e50}U1m-rD^N`ThVF_4N!w1{S>U{weO-6F3mv3-$*w_X7$DF$3w%Ffm91{s-&~{ud5O;t}HD90&$I&K&?Z5fvcX{<P~c^c4O>(;Fp075@zAO8_vK"
    "-Us6^-2JldA`tQ(6T#sl_NN-^RK)KRRu3W&BPsRm>H-`C?fdTC0x$#X`3o!!CH^}!sRB+0_&)li5Df1*6u}N4`sc>%2N4(O61dbB+Yd11-VjpQ!PiFn0u|Y;"
    ")BCLr=>pWc`ojj&?!U~*`yN5XPa`w`DFzZn|5ErM9qrQ&)9NAz`O(u)0O$Y%=I7`h`zg!^H`Uw)`u7?~!qX7u&->-e^Asie@%#h)_Z|R4y;aqLE!hg_|HbqS"
    "<L&Je0on4-3=7ur*X~3M@cZu%9TWq$oyX?`uG}rx<+zJJ6fGz5>Gr`P>MaHQHPQDe+vYw40RR@n%c{fi1jP34NFcTQ&ph_)3iuTF;v@w_@E0yY)iKTW|BAj+"
    "D98I88`Ssh_#D&k(joUGA=?S#2hmg40?W`Rq7^aXB0vYn6)@B&12ZE0^cN)rHQ5mYBuOR?4)6aq=(HCZj#Q8mujuwd0Ic=yEP=-z8}SOK3N8H?@(#$<6YCWi"
    "CIoU8+}7e4C&3EO+$f&}Anvgm-U!b+Ln#&dG!yMS1{B};#RUu*GbQ*THW~gG)9&Eq+0L^XyyF245B(72+Zyx|xF!!75WCCpz8J&D9PH+|@`x8IJn)xE5h(!X"
    "^%YC#%rZyC*DNCl+Obo)49E@U2jge;wgv1c_}KLQsulDf)fyPt_y)xU<P;trp-2td#Xjg+?X>|Z3;wbfwgCC;IQtDOR{{+Gjz0i7{^uA5986Cn-aX+@&G8I8"
    "(L229!~z8}0k0<fGz0Xt(ct$x97yWaN!1?l<~t$xK=BO1cRxD#&k+uiZ2cuVI6n^d*fazrbLTkl-QC&w#v1BU3h5LK2Ldz|1Xlt72Q9T!(ggzGxc=?IE(+xv"
    "8qMS2?<5M%z79|V(tr9ax%21r4mso_@dD}g2|or0Cq-D?ArS#88}lIA1MnO}zx>GA_23fT3i-V*E>kwuGScGw3b*7U=u0i&-x}Z9`R2~-&I1CttO54|6h|WP"
    ";E>u8Fa7fe3C8)l`O*?3>h=`(LmKR9%=j4fEF{R--}L(kGZgS04k^$i4)8Pt%-sv}C+*w%!!Z*R0|4m(6g45YQ_BSiwj4P;@cGvL(#1pZ_Y_aQ$m{mp5iib2"
    ";Q;X682}Xb4c8X{6T%)7BL^8Pvkv9!=w?F6|NSBFAP3^5H`^i~`S}OODdYR+=?TjaOaJD?4-Er1C|C9Q>)j9G6wcZ3Eg9f{$_N<N<s}>(Asa+D|MfA|`WaIZ"
    "*7Yy?`2OTRCiL^=5EbF!^CVg$3hvg<*8Tq_0?z#kBSiZ6s2UpjvJd=6+Uyr8ltuR(3IOEX%`L>R`~nOO+UDHm3EciGAOkEf8#U<+_}0KGJmLJ-5cCcE0PoQi"
    "#tII^-2=tc4bLG8B^Uex@GJ8K>?!&;?BCe*6W|`m=Nbtt6UfED^!(%{Am}A9%kcop`Uo^14I2Cfz6B*z=KSUV)w=TE9>@C&;`iu1$OjMy5GLya)erCBAPCy|"
    "8|elN@C^G10M;4j82lnx7vKsqf$r4m1_1dZ?H%kQBmE2QDIF=Z@<A!yEY1$pDliYTGu`<b_zM6sFf0?}5hn%WRX*YI`xDPK7vkdmAp_g(0`&ygHR$&v05L4!"
    "_#qL%;Pes~^9JoOIrZJr_yPSR8P)F%?+Nh>75xDY2q7s38TBs;2QL%s;P~|nyzwj&B?AE`JjMO!5!}`E644g|NdWo!M)eN+?D+`(74Y!dIYAEe<m~G#F8Q%W"
    "^8)-q_Yma^DI879&GYUg_YV^mEI7u(KPMIMI{+{L0sj2m5A+S`5&!wb-XYi06cqaz&L$`t{|(pe_TaZCf&B3%4h`2G7Ul{Y^%eLs`0Cjc_bvDs6Z$vzK>N`z"
    "4h!_bBk3pl{s0X61STRq4;l#@;{(;a0V)FA8wBze@&4~c&gjt~AJ`uV0v!qU8!8sz;HeJA?e{eB6%WZB;QH~s9vJ}%6e=}5GTk2xG8iEsAgbWt>N5EW3eTPO"
    "4#)lr?G*h6+YZ#t;{paC5fUyH9{uRw<sm}RDg7_A0`&RnPW2zs4;|$@(ERf2{O1GH4*&iS3l;qE1{nqj%oGDJ=)M9s{S5c<9`Nu6`~}nM13K&AL=*lJ@+k4)"
    "`5@@g3KJsd4+I3d_W1qk3Hcq*)#~@@+1n@bK<wikE#w*T@6{tA<^c^D-t)@$1Hk?mCgCA}r4=W*3HjdB`Y-tH_UHiIDH00v()a5x|Gf|_we%SA00jToBPiS|"
    "^%C+MWAog}5C-s0;4<^@BLLn15DNhb`w!*$=p;@h4D9ju5gY;`6W$pM(nZh;I0zggI}jJr1oT7U_Rkga0Sr|a1`+}oNc;@?7Zeu)A||6D%+$E{HP9dx)VSUv"
    "`oTQ)@bKoy@89{_4C~_|^4=T@_R=2c)yW;#VFL&y9QNHs{QTDDxbe0G#s%L61HSJb*YoGk`qvj54-g~fyA#s6CG+$}p5Gi+^&|Pm#{N+D<MRB0$jBuv^8PF@"
    "O7r&}-US8yCqVSg()h(A@A$(%4Pw;}(*o}S|M1Wn^90r!`{^qbE&l5mHq#ifK^64h;?D~HC@&?" "?1?~zIC-wHzayT{M;O*J~>kROL_b;I9w=fYQ^VZ7zB=8H-"
    "7|Pq;_Q1R<!tniI?-d{C#~>dHF<0;i|0|Q+{sA=msu3<Y@G!>%x#=Sl-7(+^_3bqW7su5S`|k?r96TWY@x$NcBlYa;KtCHB0{s;X8xi6L3J&xS`S1Sy2jc}E"
    "`^@SvwFU7S1@8Fi&?w{u?pWIt+u_+U0wVdQ^3={Z;l|PBDfVCVD<bm!(dr^9<opuR=IqoQ(%8W68tOUf@j>dW9RED><5K+yIqe=}<4f=~+5s;`Q0bZz+zis?"
    "JN`KE9{@V^A}~7w57z-82nOL16Gkrs>f_S{6&f_+-a8Z1=mpuUw@djWsw^l43FAZO?HBAi-X?|GvQ|N^Cgwf~e<RWD>CN!wWY|{iukPvn7Y3WYuwz-e!y)v}"
    "`O>KVKFldy4G0=C_st3&3P27+FE!3D_3Ui|M>-6=74JY3EHEorEI<7i;x`ce49SqJ%?vF6`k0|PWH|x;<qBpAkgl~b3;+2J%tHJCT<|EpP4xX!w#eTr@$NoH"
    "=g=GfCKM?g7z5&==p7tKQP|Zy9xUB6wIn0-I`TEEP{1t;+2Iy6>HyjL1uQsl87m_u3lKF0)Ufw63h(QI8z-{+ApjIgDBJ%<&*Lra%=iZo8n)`~`v=xD(29!L"
    "J<ksX_^|QsF7?" "?--0$?y(;(wZ;0^xkKOU?EbU7yj`BoMy^3FXq9JJ)>J0lv@6|~m3km&H+>;)R&`|beG=iGwWEcyEu-rCn3^X~ow_C>Jn6A<3J%Wn&s+~du_"
    "_~#tU<`yI8C-IK^1wHw`_G}s_I>O-7&J0@d`^qfd&;qLX@euM5F%00@f8+!Q+cfakI_3-V_SC!I*U-?k{m$_k2eT&T7vv@>Jm~8*mpj?t5DELQ_24enMB3`$"
    "5%WCM&CC`7%JAg+{RsOc>;zTrM9k$r59hH1%>KdPq$AVx7tgf0yV>3&Uj*|T{O~gDIPTQgneP$G)dAEY0jtszxe2Qk01_4AF75pb4juj>$?EkB_9^uB?Fzsa"
    "ASW^3f4&3O^z1L)?C0kX<md<v;SC-O6aMW5<sSeY5-{=g@D?H15%uc<6Y}H#>MY7JI_V@6`Q-uN`2Z~x4GJd}9SZ{C7Sk317#|b{?Ccl%6ckAx{PFM+DDCq1"
    "1O4ptv;-FE{oCNy?cfau`S%*^^4hr94iZQK^5N(l3hn~r^ELD(-}le#4KVdJJN)$Z{o(x)3M>^I1NhP#2RA$eEd}^<9<d}KDe2d=*6=P8{}crs2P-cP#S91A"
    "?fA71`qLx}3AY6e1pp)m-X<U(_5@GG4Exy^1Mw>f_vjecry(x>=Hw>6`S#v96z2@X9`W|@z$f_s<o@_3-ZFvm(;;&9{q4dZ{paKv5JUst0uc=T=(idS4KnOs"
    "IwR2r@&!QdDlE_TB<r>S-VO4%CDsSt#tpW+3=sI|;NKAy-s~_OHs9I%6cpYU(-_MB{o&9H*W2Oe*5vr~`tijE#R$mLC<O}w0cJVfJPZ-r9;77d;uhNw>D>GL"
    "{yzNh{M#45E(bXQCK34d_uL^NLHX%a^)34N6WhG@?gAk4`t!mT3kpC{_v0TM0q4K!1?v3)^eGqntR4LQ(AU%6-zq0w4*&8D3?B3oCG`Lr_%Qwi^6~QqKll^s"
    "2LS?(tO)h>9uXx8BER>s`tJh22in%q1RxF+<M;U?" "?j+sN_#-z06&)4m|0&V-&FB{;&K_K?<ks~EvZ5vSrY0d(4o$!S79i;|+RXMaTpr;@=mz8c-RVFm4(H!i"
    "9Dxk)C_c;G6I(AZ$T<@b%mpV6;yp4SBun)B5*^Co@ay&X`lvYe5y~Ug7RBwcli>U-{Rj!{uZ`dwCD8W~l<i>A;Wjki7qzTVN8lvt6cgM~5f(?mEFsLt^gbRC"
    "3EfoikOwjX_sOw4N)Hzi-ZC#c5A(AV`NJX<*k=s=Ir-=}<R&~$2+AJ;-`ch|KjF<96V@5#q*mnoA?L674^-?f?C0%D3&*WQ{tMbR<^)1983G+fFAP9W@8k3="
    ";PE{}*`@a$%nkx?@Wit6(CHS@!42%qe+D1gegWp=!rH7g$<pTJ0S6}OAf{&f86)|z>=xtu`S%CW&Ii?JjTbA#<jEHfDHhi#K2>7$>i-oX3KqaS?$;$2<6s5~"
    "J-S5-;3?8J&*k;+v*K0PECA-T02t^E_z_+nF5}?}4hZe~+Sj@#+V(XK*y|Z4{u9p#><k*+;g~-G|Hm2E?#nxkPAV-1%EJWa1@iLH)DQ~b4gKL21l}76D9k(0"
    "<M@;Ux9bs}9PQ=E@Cg3c;|{j|4=C6D^bFJN!t*2b`^p{?0v$QcGa3Hy3lE#y>cZ9t;tLJD$S4lR4E8VL76aq_rxDEk|2Y-p+zu5)0`lx2Js=euLDUHHC!r}b"
    "+bj9T-x1~&ED<#g>dFAV&&@b5(Ecy-KP%-e_#CnU@+lh&>k;i1Nd)`Z2@mY@<G%v(1{mrp<0#+w^&H;K@b2&*Ee!iR-Bbz0)dBg?4J|xV;@964<m$+>_5}eA"
    ">=Z2E2kh<)`yE2^0U-SF!Voeh9MkMgCl38gCKDdo`TXY{;Ke!{>(bTxV7e;@&f5>+`|BF>@F)-8$1%QM8P`fS3{3wi3@CvTyyV8?PYMA5%eXHl{1x=_-$L#%"
    "6Y&GS3=pW(5<UOP=jQnYFTe1_AF}Va+*mC?+StSJ;w|dn6XNgc209|?2i55R(E}{kO5_gqw(0-y`0_~V4g|yOKimlTH~8fl0P^k;V7~7P@yc4>+#~YQ_U^>)"
    "3PUL(89OWl_4?1=@KP)H&IRE^_c&7(`&+0gJnSsv<m3+U@$eo1$NLoM{@S`M3I6cuBoE~1689%V?;6s-_wvsE2>S&1*(wC}2O$ObEf&odB`h)q3C8@#RUy^k"
    "2>%cgBMj{Y))@gE@DL&Z4DSH@=Mx?R1G@X^`!*#Z?|&2QSHuP$F6{aSB@*ut5gh~*D)7)87YO99<p9Rv^$YJl1o7Mz8iB{r^8f));6G!}7}y^^A?-31OyC$4"
    "6FZ{oVCu~32+7Ct7623UDDrax^v<nL`{V`o^11*gI1v)xMat&i7|JW+_AdJ!uHd!hkI5e6DB3;e5bPs09wfmW-_7ae4;EGm<Q+cn*ZS5RF%RI@Db@(eZe{=v"
    ";rIp90=f1U!6^R;z^M)S(mn7G^*j&nE70!u@9h9AG#<+Z3L`cl+RD(`8z1+}ZZ|*bDf|8c<`gsip0)4X5LVCs-E}Y0HtaGd7xbyv-wq_g>LuqE*zyQ4LFWhE"
    "zw8O?0{u(8@9Em*NB<f40y1g(xWWv-D-5*k6Xjmz>f;ag*!2;<?idmB`V{)k<?8?<Qvd-o-Y**Z_UHfy^yTREE;Azd%`^N5=mzod_WZI!7%3?>`}`v5;^$-O"
    "^9U*-7zfbL3Of|y-whr37atiI<^|*e=@|hR{ut5;=jhPc3E>eQ1p?FV@+9E!7uEvl2;Al~>-q5J4gD1k$o4Kz8w*Yp-Y)DC=@-xgzsf5(2lm?j9QFtrwkP`j"
    "+`;zr;~xR?McEzo_yzPI2HNc)@HYk&4DkXI)(7DS`83wp@$&BY^6$|6GZ|DC+<5c*{OrfF9v1YND*F8o2rdar3goLJ$@d5*>)|Id*+Ku;CxIXz$s_R1<Kf!{"
    "AkrfOX&(L>ED{C^_8%28=p7)c^q3jm?d&TJ>PG3vyc^yhEZ+R5@aiM%&d@{cGtbg%*Z>UO_vFk6<3Udz>%vkEV>bWa?H}^U6|oII<nJ)&`uO$XKK(EC+~zh6"
    "5brkM_xKYH4>ach1L^G~2|Sn|E8y4$82c&|uLUS0-o@|vtmxtL-tGw`f!EvlAmrx9-{ad~KC%b`HvZAl4juIW`voQ&94;06?*t*t;_L?Q)7#(E7DI9;4nEln"
    "_wEwa()(Hi_w3BL{tN~Vw$l>lQS9<3y7A%9`|j-s8tZ2D<rd=CH5dcw`1Tar=D!>4)ydBYHx&iy$=)rw20ttP2nHCG+2GnD$bn4gm<9F$KoQnM@KZ4|2|Qk_"
    "-4Opj4k*;M+E^Xmm?6-*>^lD2AREQl5X=liTjv_)6#3!P$omr%4fDkC*lECBWeG_e%mgD|6EV+HGyKbL#rON@1}orP-{CL+Q~P-QjSlYV%@CUd3p@hTCGp)2"
    "2ISny4$>LY@InvHA0+7%^btedSJJRGOK{w+!0kQt6rb?is8;#r%qil;^A`;r?)Tg9>j&1d2j5%NA^#7@3Chmj+A}xJ&==RrJ&pSlLK@%S=OwimOBoL65B&(h"
    "S`&i!0L@(QHbLzvT`iHy$V-jzrdOon-rgq%4Wq;MVeEge7Sg$<-5B!@0{X}Q>iGTwMCc?4&pZdt1p*i8_wXJ1_1rQA9_-1;1HcLi?)(K4MGF7_=MnJgU=t}A"
    "49|-*1@qTetsExOO7-;4_EP)_N#YhL+vV^O8!PVA68{kR=hDtkANUC8y(<;xNCWcn+aeqs*&`|(2M6!iuk#7~5gfxM85ztt-v1K}5CRG}D<wrL6b8f|WhV9h"
    "`&Ldj{Tc^FAK$VUC*BiVC4vkw(eO1pA1M&#Ljf5Lw+KEr+(p;?)4WU;J7M?|@Ae<nzw^BlvOntSv#8n*<0%&-8bu^FLOS~_MC&N%{r1iUDgp!s^fDCm{n8WK"
    "6c7gekPU(IPXXZY<`g{d11u5TB~AY&G8IP`9>Vn@5cK%i*w^#>9_9lC2{`@=2UQAvd<g^V(gzG1*v#P(*<lAR%p27uWdQR+1=um^6z}Ni==k9r%p4T^;`8V~"
    "0J5dk0;2lzAlbLuLAkR3?B8Yn{oC*y>-_@}1KIcUObHh$9SZl&I^8G~9Xj<8`w&<w|L6nkBokZg@!3Kk|MITy9oxD88W|zs^PAo_ANb}j4+bvUHtIhYznIR@"
    "m@>ry+0Hoz@Cn`v>bcAIC<PBC@A3sd6dnpT&>Xus8Zb~hB=-^+{MR$$)Bo?#B^nv`I4bt8*bNjfGYu68<<0y2C>$#Irw45m_X*YJ9k90&MDoh^yblz|LK@8u"
    "F&8np0!yMG*$F45^fl}{87J})$M5*+^$9f#+QJ3`_7?fMAp;TFIQRJ{^&ChxA@4j+@8KW$>J-`@?0V-28Zame#Sy<+&IxHk6y_Yu6YTs!JO4~I8!Ye)xe@a^"
    "2O$Q?Dis6C%zvP+3tj{k;oUPB*{ALx@9jAVG(!e285IrU{}k38H#ZIH!S3Nv|I{oh9;O8i=K!eh53nxu<l-eD=hZMa+3Fvt{32gM1Pt)*();hg9vJMvI?5#F"
    "wl)$L?MGEG^ZNJvB>d*){INpj{q`5V(;@f_`$zHp=;uQm0Snjg{Mx85<01JWL;=td4#w9F6Y@$09SH}#toOzUS?b@v4<6jS0TuTE7)#&!ImYlQ9PHf)74roy"
    "6hO}FI<>jA>}N6Q*Gkv@OYB6@<45S^2y^Z%$K2x{z8mOpB(zWO^brvp1Nb5<ChHVk3<MPbIOoVFL^Uw-M#lf<3*;B`1o`~-+a)P4*9-eY+xuN56a+ODI_ttv"
    "5H|}eJii(r>kRbX?AQU&5+n`m5ANkV>@?XARQv$`x9l%Y3jYZf`8^!>6zu*LK=Rid;l3RW_Bt+i>?nWs8P*2r$Hxlgv=v+E*ZkTd@*2eD1gQx4Bt;2O-cbth"
    "G&=D7|Nhha9PIDj;lLCj!Wt74MmzT{$V9H=B1a7<CG0{1<m%P{MmW#nEcN32F4W%~_2>8v1pga6BHY;s3)>Cg>NoD+)e+nn&*4Yl@h__b>H`Pu@+%S_`W+e&"
    "@hJG?7vS0Q2nh@zH619u2<O}Y*9|N0?$;9U1~%g*;|2it0yZ4-{u|)`Cll1?7Wez_;`!J)2N%%J^cuj+?BxyF72^*A0w3uYHQxU&EfNVH3H<-x)er^%e>4pP"
    "IuPXG{?HBo7wY*e3^Etl;T!oO3?eQn0XZJpA?FA78XC^|?KK$p`3cwkz9a$X_!af${~`k0OcM_x<}*0<1_=%N*b7Me-{t-!iYo2;%f9*w>%$w-D9t9$73%=#"
    "fA7)@!T8b&ll~F`(H!Kz^9`ZZ9mxPaJL~JsA}|k7%i9kU<nTBG4O74a=lQPr_3s%CG5a*`>`UG)_3i$iBhbm~MhuJqsnF>j0S_eG;?yC|)A=I%?fq8%GcWn("
    ">HgQLF45uh1r_C1*(XH_UiKvv2Otj}{ZanS)CM>H-Zby>QPWVr<MBno;k>0KQws$HG4|R0YbfR1(AVY%?6v~@8$;dj5?(4yBog<^!|CEX4<ASiQUAva2M685"
    "I@}$_GU*BnH!d#Quu&bc((2pn3r6qzwBiEs;1BZ8K`#e7`Qj81$=?7M3;+W;5865E2FUgI|M?pL7y%Jd7scZI8(YH+&IWi>;0oF98xqS<2=}@Y!2R0M^&I#N"
    "{3;J84EsXnRN^Jh8wKR!0SV9r_U9}hfA!HX^$jjK*7Zad6YTi_3D^zK<+#fd8QA90yZj051*Gt_?ZYj*9@!Qw^X$FT87VwQBlXYf+35!T^fmC%CN2~Q0Ywu*"
    "3J0>&0_Y0MB@j5Vr5OwL-OmyK=_$YWPF2a`%N6|0`XM6#;r0XQ*&p8M4*VJ<5&8!DDl_Q|2l5E*2BR1N>hB&4A`&Y0_v$Jc;uaUL`S<M}1U(Qy`2_7c2kr*+"
    "NgCtS%Nfm8#4s83_9f)?=Rwm#KSmnb&j}7w1UT+Q<O>dMC&lC7B*Wtb*Af2ovmDAfnl9Sb?-&{Cu}`(<?DGHl5CtUs>YpXQ_um-A^JV7d-{#U0A)gXlCn8%4"
    "6bc=#Sn>D%^AaZELK4*)1|tv<H&5pV)cf%6HwCy;_RQ@tCJn*u;~nhK^b#NTyY<sD52@+^%I)J#<MY=WHt`q!^s5LrCgQL@`w!!*3IEhG!p8=`2dpdp6Bz02"
    "{S4(VEesso$?FXu0U_!j0vY7$41eI-^XD$>{|o27pb{YJAT%=r9T*xl2saoAoF)b>UH2v(=mjmxH18J{I9^N-#j!|07U0d{9Pmg`A|cue4DSh_%s@s$DZwFX"
    "HXg}bV><EszdG<VBg#zL7z*4j<k;sA`Em8q!x-Qw>dXs61Xuk@_zK>``JpxH{Im@L#n9af$gf!>+vN8q|Hc6X#LLqW7uGoj^7=RS1>C0e64Bfh^aLyY0}})q"
    "Ht*Rq#k8G0`zq7&+?Dkn0YL;DeFeUz6Bhgn`lRF_BP$FA7V0qp+86S<D#iz+DXaL^v@ziR7fInK&CW$7F!43lDl!hfH@)=y{ph(@;7OwW+S^IyR@N52B_*xe"
    "Ak!MwCMVKzF6JJ@@(<LY!3Yl+P~k4uf7J^e%H~#28|1+Ej6MTRMix2y`WE%)Fy8?4KLk4O7yuC*EiuQ|2Rhjb(h2GXnmq~>wD2+>BFW&r;P3p-3Gt!&b@KH="
    "B@q@4<*2SB7v?t!;{WI$1Shviu^Spu5zq2Nr6&R1BIqBoEDZeG@W}Po>EAdI-t!eX`6%}4vitWYC1@!KDqHMK`X=WA2om`E?LILa7$2}I^uZVi+XSn<-s=M9"
    "Bo!ni`G5BJ_a_yP?Bdk^{r(>1Br4Ip{X)RcB?H9EX8cwM6zbwC(i#~G+z(yu{rT~C-^fQ0&gKmGvI!;!INvbR8u=m<2N1vW^x*e2PRs1>vrrNs{kb^uAde5*"
    "_5nJ~@#`qq5ev630U-SRJ0B7C``8Z=IrruQ>KFv}ffnwb>?a}Z1>ph*8Uq0O$}H#o7VkS8<MHHT>mB6`;n)Wd{6F^z!}cHy4DJ6p{|N@=E&lBhs^<a5Me@`r"
    "`WqPf5*7;kH}vA>`S$t<A?fY<@C*@T7$M#M2k{a&;0Wj$>(u1d*aHS5Am>9JMj{0N1@a#W`Wf;Z7#=(i>CW>D`J5!&DJu~4`yL<==oaY?<q7*6+yM;{_0+&L"
    "-|Y3w`S|kS=;jUu8WtV<%gz85DFgEvD)QwL0oe-=89MX~RMYO(`ve@{<_aVh=|S}hF(3_{1KbrD4m2zo>@EZz@uds13lH5A939}>2<HSZ_Av4WsPz!b%-#(8"
    "_3zSu^8*h73Ham_*B<%z0v+T9^42x@02ABiEdL?|84nQ-_~!uF+wK7{0RjN(>*50S1mh7O@CX0x^3U?`1_$f-AROui4AmJS%QOe&?9u}g)*uJ(6B7yB6YB`<"
    "`~x=k_dqG`5;W7p-2eX8^6wbu0tunw{30LT;n~#Z@c;<xF8vY@><ShRA^i94$2{oK6d)!j0S*iB3EV03<Kx*2;MxJd@#ZM@2?+cR00aUbH3lmb7yKasKm5}l"
    "wczt4=>ZEg`w06775&`T4Bg@n_ZJJ=;S?$#v%C!l?FJJZBHl0i1u5?SAOGF+_2Ts$Iq(D!+Aj6a^1<*8G#WqA84l<K82u3j01O)#9RUS0TPOPO<S9K0<F^CP"
    "1Nh;$^wA3b@%i-~_Xgb$?-lUx?*t*|GyO5^B+vOcCII&a)h`<W`P?1#3ku*0t}E&X)w=Wo5+nKADh3)33+x*04+rW8B@zS@%?IiP2=wIK=Fs5u>GTcX@8m81"
    "4(SOm{|W;H@b<kYI}pwe_W2IwD4rDvCEOt$M1SuAHV(@&85QL8;0p}y1K%j~4+j$<+|QTc1qbBp=kxhG&JyI`<IgM)&>#UM@e;`b3iaUG@V*lA-0S5N&>YwT"
    "8V1S(=E@e+*Wee+!}ih|_Xv~l3g|ES{@n-K^3g3e8T0h|(e4Q572oN%Ezs8<5b8Pq{mK6MuRGlv_34@k3mm`~%GBlgA_DB;*y}OuHTWmHx6S+_8VX7y5&gRH"
    "Gytjt3?A0>{}AQh4f5&g<O9U<4mA+D9S`6N6Ds@gCFc|Ufex@i<P+H)4L8@(Nec$+5D@S4*B33}AK3j6#n%8U<?=E95E||g9P`Q`?Gf9{0wcfg5Y!#sTIBiz"
    "9|;542?X-@@Z8WH_5%jg)(jIH&IaicHUZE_CELxV%KH8D>FF{j0GQtSQ6KXoK`Yz&&O-;;0PzI-B0m|>{s#8owjb0u^ZD7|8YMmI>d)du3fS%W2nQ7v!T%^E"
    "=mYr3=N-El-!Cct%l*;M2lYfTGZHP|xdQVS6eT`I?J67j6bmdN1M@4^BiR@&!p#gV4CV<KEdmS8_~`@P4+j0;E${d@9pO?+-s#mD&J*esE%V<{%I3cuGwK&c"
    "F#^5f+Rw@3FA)GizQHOn?m8+fA`1@CD-{LD=RNxd7uOu`Chs5T842$E6eu0Vxfk*(-xw|7@_*?6;1%r&0yPZY-pK79-QDLl^VC@9%-a9+@+sjKAPo=GHx$?e"
    "0XRJp6)-62==BLL79mCd&ms8^=2iei$NT%!q5`!OF(B&sG7jt>zau5r7PQR#7{l`w=OMS~Md$bSo%r3~4lDK{+z}4xoI2|GuO|}j@;&r2`0?}c7y;80;`sU<"
    "@9i<_1|k&K4(i?B3A+^G6!Ewy9XlfxEd-49=H2q$9pl^W==~`uEMz3-^|1Ut$`2P3$nG`x?;REW4zx?%(+wL%-whDw9wFMt=QzU|{o)5C^gH*o|03ZCs6N?K"
    "D;oF~<lPGj=>y%)_9zx;=CJZB{Ol$j_4*A81m3$c@a?}#rAhS;6E_qTPU#8r-|!9yBF#V^%@X?W&JYX}*!Id4PA2vE8rcWm1A)KUA{6rlCE*U#<>3wj)C1!R"
    "CRgSN-z)z3*CPnqJ@oSEQ4k*iDh(Or|0yXJ5&-0_0|5-Y2KL|C>NpeTFbD?C*AL<JVGbq<9r7YJ-v%P{1Sk9V>Fm=19}OKN))*fiI|b$9==AgR^yADP{lNbn"
    "3?lX-+1N1{H53*24gNs$2PFaU1>y!H>M{2CxdjZ!-3c7=CiFJM=;|2W63Nr*HU|$m{DHC{;UeA0$@=33CguFM-3SW~qE_VW4;%3-8UM!%2kzqN8uS0+C)C&U"
    "1lREu;r|9W5Ej}X29z8rK>ZH)>cb)l7Zm##AVu{s?d$gS@D?f}>L29KKibg{C<pQ99pVrV)Z6+j?7ATO$^sG1C>8+U^zQpR^%OWNHS-RZTh0wBFCNG|s1+tW"
    "89*7*8xSTL8t@$z5aA6U<qt{O{_-Cd4G=#q83^JF*uKgA+zbBX-^@9o4g?BK*bM^(2k8F}+Zpx6I`RA*_~p~@`UFSB>m~i=&JQi+I|3R*=oAeD3*1X=_skU="
    "z2y`0EBWj`DxJh7@e?s91`aR!^PC}5*#<XF5U&U{ChguG`QIiF{i-S))EU?&7f{05?J};o*fxLoZN>~J-v-q6+7RZ^*RwtC)!5|mB?&0}#suE>0{#k0%HRap"
    "Mg>0KRQmEGDC7nh!uu-*>dCbV{L?1r4iy9bR`KD<H-8&nzG(>;IkVNW*W?oX^W5ve<UkGapCa}eFS_Ir_6o8f4;0TgG9B(vwa6qs!9w9Y3eWG~9@GCB`Un_H"
    "?&T~Tx)9$I5ck>x;N~*(^T^WL0~Gf!MmpO&zVF5e*EHBa?D7EU)Ya|J@9ZwKz6T~SApjo<`8nqK?Dhuu$SW%LA0+rA{nZH#CKvs_JO{hivkTkr`dSPu#1s8c"
    "!WGLI86@~J=lt7M{LuTs_ayfeF}f1f64q1W|F63f2Nd(u7yRj_2|&Z@9rX)3*yY#c^X~v70o&$W@zxv=I0x+N9Qor41jyV6>*w1H<M%kYj!gja+VRj|@iY7P"
    "EuHt}@B)t{f$iwTQ{m9w1NZPB{PgJw0QOMp0OTk9(HR#bJRaga$P4)B!ZbqjyMyh_)E)7|X%*7mu@64-5Jpt}7~u^T>F@FFBG%RSAQjyI##}nK3+CKiEe1_k"
    "5Dw(I>%1-w(@-J%;^x2z3pMW&4iD7x?4vsJ_viy&`T$8K-rl$KIS~c)4I%Um)e-mEDGT7A4E_IB0?(c`AsR8hI^jeM>JuH{@-(;*;mPGO`ZDeJIR!dH7epW2"
    "<l^uN(l`{!G~xw81u*>!4hrkp;6Vfj_zE2>yl_9H#dr$(;{mSiTLc>h^W?<aDDo@gKndO02IJu(CpOV3!U&5z$P7W?^MM7@75EkCCgu;{QvfVRB>(jeArcxV"
    "?;|J$_$CP_0x<#!EFjrgFhvCHBJuM`DF!=K)V(C~Bl`dN9pv9I2=M^s9trgL0pSV_1KcVq9_aVxRQ($U1q#9Yy8jH=9|8UP+zIgg2h!IV;uvbtDf1kz0TdPf"
    "0}B7~-~ss$`Q`dG-}mv}^9nfq=I<OpD<S;m<@)zJ1PCQH-9hyFAJP2EJp~WY{@e>a>;w(;ATJs7@!K8g6)^k%76t?ez2EfGHSO^OA>HZG4BN;m;_J{AF!dk)"
    "5B@4J{{lHx+5zS004L`FQ_C(D{ou|g<0tppA~eF^5YihRH}m-{KI_le6TZ&|?Kj#gHio~}N)*i!?M(Ut?9(VK6r$nzH{d3@6Y%Qp{zncQ7Czy*;M=6m$pP~9"
    "B;4Xp5mRsX(ktTcQuqX>(eda_8t@D4J`*R$^!%XI`!pY|xcofg5GWYtAn-8$@XOf!+SwG@=q~&o=p!Il;U3u*<N5VF*U>&k&&k@=cqP@K?fw|pAL8{L6#u>q"
    "EHn4a{M$MB0mB2(=P>;r?>QgwCGNZl4?gzAH9zq*!gy#D7B(3ZHU$~D%qs$*GYTc_eX{WDP!PF2;ZfJAb3J7k5GLJDPXD$6t_6W4P*yPFyu7#!<KJDvC6)Ou"
    ")KNxOtI*i+n=KXt$=D^g6d(iN4-(kJ*)KODX(I2uKFli_^6CHQH4i?uG9L;uAN2zt5+VQ}K1I%4HUc;)H}mbtKpKvEW(W?bG3B^c0t44I%f#YC7AtlT7(wRa"
    "{Ae%s_`)v2@xAZnp(fQZ;+-}@)Zptc_80F}0oDqf`x_M+PWD0Q;ET)Z;Fi1#Q_t%oJ~_t>_4@$%2^Uiiwe>{|yz?du?cx`n!nZsOF;MycR=ySqAr02m3^S+-"
    "=L{7m^8XSb%!@bM%qy|`fs{Ju@3pAH<h9QsA1JTnUefwC+v~p)4D=B6*2@SH*Sq!M@!t#r&SUMd49*VZ>-hnZ7b6)WEW7YR2*m>bHPPYU)2AY~e+ex!;sprL"
    "75C`_z~Uz9);sI-Og=X4EDQzF8S2d#{z|ys=o_ox_Rs+-1o}rZ>-k8l^hNtS1Q;>s9}58a?(z}yGz<30G2i<YH4)(~8tv31;s)O2yYJ8q@8v`<2r1z086_GN"
    "%S_Y0_Y>s=%KALf)Cu1E1?46vF%19)X5<0u8b1Q=;MVxb;1>Pu^WX<t8wWWS_81f+<oMYosr>Ep`ZYW2=OfSrJ=p~oHy~No0{S>&+x*HC+xkfE4(}@0{ni5*"
    "9;cnz?=REh_8`>XRt@V~-z>~F;o=(U;~miPEe-WV<lOB7&^9IJN#~#cfBYTI-z6j%yEV!Y+e!1|6ac~R<Tu<8DKP!+)F<Xm>C5j6<p;0Y9T*7Tz|bNH@!2`q"
    "{wVe5@&)P)AMM})H1qcML>Ip>`yS__6#xb9yxbTJNz?1N_$Cun($EAC{oJ_(B>D&CmkH_b9_Q-$zZWz107cfN9O&~X=O6qZ0S^TS3-J{e%pxc4soBP`xbYhp"
    "3HSx*5((Mn5H;i<Rq0b3T=ozl86p_rBg?" "?ZybT=r6v_(I6%Oqvuq)O}Fs91z9u)&4^ajBl;srg$zd8W+@ekJz&f%)hu=^4d^1<=k6865yT*=}LF$3Q4wF3VA"
    "C;7G6038hd(G}U)6f@-$y8-_K^X1~g$nVMMis0<=3JM$T@geZg%lYyD_Xyeh6HFTK>i{hg7Sa&^&=D#jAKE1q-~B-z?btgN)&3a*7XlJAJmx9J&N1`i9p(87"
    "2<j;J49EOA3<TN!-2C({FCtCCD+d1L`rRCXzX{$ACCTXi7xv-q`}zbC;nn{C<`)VX3J3ZaFB$$V_5b1e00<82`PT@Y04nX==NZuI80_5_A^H-v`zs46`0xnd"
    "0RtiO7a=Jj#|;Mp<k}i4DHzfh6W90R1Rvbf{~+b+2G0=a9}*q>_73m%@g5B3;}QNyE)?kA`wciB1S?hc6iFEC6x|Wl@faEg;q>S(8VTMf?tlIr@ZsV13?j?n"
    ">GlvD4<Ozb-8khQ<MHg{%=7B-+zB4${Ttom9}h_n92gQ3_xINH1L)A_3gh_>_7F1L;PCY#xD*cGA_7j=1<Mle8uiu&3lr<*0QllG{tpz-1t>-&xf3Mp2jjjX"
    "3DX1uB*QJh8Wi`<0N408>?sJ#8p#Fv10ovD0Rr9R9UA~3;sP@b=qn8W;|3400`<ut$_?Ec{QgZC3F!IjAl&^QLID&K85Y0*Io}EJ-|5i_BmNriR0OR9(E8^I"
    "00HIM3FjB#Ec5B=3J4d!6)`0VA`}zZ%oX<@5&}j7)g|-&E$PDwCu0jTHyi}O;_K4Z()}S_2^kYr>Fd|&5cmD!3J)bK^#27;Q1vp%5c^2+3q?6SyaU5_Dn8?4"
    "@(a%C3n1C<zwE&77Z}n#-d<xT*-!fJ9Sfx>981jY=hm_)GgJ;PPzS!c5DM}#%tzt*)r<YfcH;jj)A#2XE&RDA@6Yxd6a*O8)5F^R5Zx?71rgcZHR>i5uq*fd"
    "_{$<wNB#>9{OK17DDy;rMdHls0F(4#?d|;?4L7<I4fL?yucGt+8?GMD8OS}w_Z=+n{P#dMCoI4HWBcFg&g}Jk?FXp*95dGyKjgIA3G^#Au-W&m_XzMr*V3~J"
    "M*PYh0|^We#Qz@w8KmX_*m~pn=MqgX?CS|72<6Z4f%-4Q_U$Ap1EV18^{CPQ{WuHYD*xpiElJ-$9`QBpED%lTBLW2(_S*eJ6bj|v%>M}72CvUL6FCXF5Df?5"
    "?ceF$4lfcY)bjE85Yr<8-cR}w==uD=AOHkPJ}ylr7YOt!=GY0n|0^H|)ehd=8zCGQ_xJ7Z@#`en&Lh<PAhP5>0M7B+JS_-C^XA;|(-+CN2Jhyz0tDaq_vZfS"
    "4*S*eAUW<4_!j{g=bDZI@XrR$2Ik4~M$jZc{T%=TGzs|_0skBOCyB}E`V9mf`mzQe;8r0|3mp6B%&|5%73do~C-MpCAq~|T)8aEa72eSq@*2|^2*sl<oEz);"
    "#QyN@A<oq%>$3O0$?FHp>ecu5`Xs3K#N*<h$3Yna$P(qzB>^+p)b|0p9t1M_C;`?42Fdv50QKDJ<=C1J{qzDKr~3~9OeqcP^%VBi{4eif_EP8&2Vvp>wGqtT"
    "Chi~n{{7ww>hQ=OGxp`<{r3R<D+4p<5EqtAQUf9h*YgMs@iM3OL*&v0GAbeC)eapOtkn@D4G)?A^CH~sv`O#%;OYnqIurle<iKPB<O7e&@%<M8^AOX)7lAWF"
    "5dSbL%_;V!t`u%VtpC;bDhUl8HR;&(J1aQ)3(C3!2=5HtOZWBr_TwA?" "?x5_&8X6PMBOq+m8-JwU&{+iy86*Ml@v|J?ApH2)_4rFe1U5mjG_V%%#}CveCu0ya"
    ")&1-74kY#e%Kiil`3d$K2NMWAFbe+lrS#bOJrdv!5;hPX0YeoJ^E^r3;T6{J-R?Hd1JC>9>pUO>qWCETALRY{zylZ==;PESuI365^#%?N@%#xc`yv_B^BNNf"
    "_aYL+C-nH<?c@&d0|qYM=@A$7!uqc?@Avs8FZSr)<`4=@8U6mk*7YF%4%-{*BLXT~69EMn7s%-S_vqOs<;m;V0~sj&;qd0;1`GGx6U_$yzyI&8(GdO^6c`-i"
    "?(E|n;QrOy`0eW$9P=i+RQ28cC*={+P$a?Z3@rM&_74#<HorHtLG#=K>HkXZ3;!_o*vKs21qJ@OMFKPpC&VG_kNr0e3ljk!3qv0k_v;D++PLcv?%X)%+y^oA"
    "0^$S`0N3OA@yGZ&AnD-#!3Y-BJsFe$!_sNYBisASBPHiR5Zm+SI^@0d@Z#wM{R{*5_c8eH<U(EE%4!1-03h%HI1Jgr;OWxz&JG9&DCO)LRQlfU=L-V<0{OcU"
    "-pN1p2JrFdUgbRgxPK|Mo8Tws)*JLG@caTKH04wy?A2_%Bm%u21{?nS&D6#P)U_)s&d%`$w#OPO=t4cd{~Fd#Ix?{PA4u-Re+AslN*3Pc|MD*n-31H?#3|(E"
    "9x4_25Fg#}0v7|@dlcgp{2=UD8#ZM=3IQ4W-Tx)${22$xIULy3?gs!0C<zty0d4|9z$Fh4<^}ga)mGyLC?P2KMjZwHA{PPg<j?p!=gc7x&Kr2nFev;bK&K1f"
    ">g5mA5(!ew3*Gp|-Kh))*!UDD0lD}Q*x=z@$XX5`=F=PL5zf~R6uH{@Sef=GE+-KT;`b*s>kJk87*^pG_#qSq;|&bQ@h{Kj68l)q0S^uX<_Ng^Ha-#K*;e6T"
    "S=Z1O7783x9sKzO`~L*<KlKRw-l6g91SJU08ZQa$yu}4k2lEan7vaAE`wj2%I4nyt;r+?fS_1bg<Nt^>0u%4^)FeR0^XDij1=|G9*wgmqF$`Jn*)a(L=;REK"
    ";~BCO=)?B_4lWWC?bVzH#sL2S5-&ivCgbLy=|B|}=ME9#-1W>L7uWsvLjK0*BLV~_<M-^;74rNR4OiL8&N3kNsrjh=<rVbd0TK_~1N{297y75q8V~BY)*a&)"
    "<UI8R4FdU2KJCZK58W{X(gX(bpCR_}DE~GxAORJu3Ow=g0WTfd;t=C97Umk<5(@6{1O*Hb7AWZcx&j>>Ew}sm0e|%fhAlTs<QMQG-`O|l(=qAvM&Cyz_3aTH"
    "Eiv>P+RF#>7Y)Jn+yxZK5GmCC2G%vh_XipT*H8vE3NG#3<lfsF+{!p1Jp%RR67U5D8XWM|X-?ueHv)n4<igqF5=$ES>h}o#r!3$r)gChD1>x!>!~~->Iv^?i"
    "(f%6r<@NdW_UI5Y6(JtuTVmq^+UqLE2lpOH6xh!o2lkua+#Adq^!nq{?hV}2Hw^G70qX_U8gBOY&@$xC6&NZP?B_N!70L?q>%KPCqZJI|7WCxq2rWLx81K!~"
    "z@F(D^9c0N1`z`s4#e%%;uP2a-{luMCLjD0_ZCFi%=QrSA@AS==3*r4H4`G;#vKb4&<g<9%RT|f9=;$L3Gg=lL&yEc8XxQhHuz58*z)<H`t<Yn%4F>12G_<l"
    "0ngU;1oIp4GZz02Nh(Vg=c8{a*IyMs4b=rs^;GuhND1NT;R@Gt5faWh_E``3B^W*L6Yl`)JHq9|1jNqn%P2ne@Eh&)0G=Cnz~$!0?bajD1UEqG)bKCg_s&1#"
    "B=gb9JMGV&4eu1Z2FbnunjIkM;V4ioe*nh6AO=4GCNj3V8twS}%Gx5Z);kz2**7rU{1CjtGT;F+B{a14yhJO)w)Tkq<1{T92I3H<A2a;=;20puUiUxSDeC)2"
    "!6x<92t3G403rSC@D9x#23B9p3`|7E3*iCn7YY{&;@lNIzy%Nx4D|-|@eCXT9VExiCL#1DDaW}Q<_H^MuLugjyacBi1_Qe;a`-XpPXHMd5(NSWIn(YaE8Gn8"
    "6IK|}?EDHY7Zc{?5c2&r)b(>aD^tTM4Dt5%>d*+>(ESZ&=nXFve;e%M>r>E34(SmKEZI8r{|W65*81l6DhMAA+snxbvFSncx&_faK-A{t5$VC#*81_tA3P-n"
    "KL)}ZJp`#R@g4X)vDyy~DGd8b5G@TA>mwQ^qXy>R3F`_D3d!a7%P<G)A4d1bA;TgB8|YU38No*LL(1RkD*_VM>=EKK`~?Qg2wBqq2lzh&v>!?Y^+5OW?g8-w"
    "8{sY^-3BSx!1L+-^2pEjU_$UTNd@ciSPAL^EXXAJxZwWw4f{qF^?@8a4-+0j2<{F*)ihfc8s#k=M!Cn;(=hb#2}Q@&Cnf+F+sHU8ydd>;;`qH1uo4u^wB`B!"
    "Dfm4U0}Jjto;f0C$}+m97YOpw!XfT1w$KDd>D~;l%J#fj`Y)u+2s8gk9rPcu8Acw$5&q&P1IzZn-TVWk4+}CQ5$P5_Lo4(S_v6?qAQ~j;_2Ko;5BVJV)B)Ka"
    ">$|)79^=jDt;R>p1|qs^{S!0#64d=I)(*?MJ2VX1Js1G@3_qMG4$vk1J0Al83po4Q-s#W``<$e#-|-Kx-rE5e)xH8i{uIr|>fGu1JN5&A8U@o38Zi+25YZL?"
    "v$Yi@^}zvY1hz8v;4APvDEav@=jTf)JJ%oVL;%m%`wQIsF#A4q8yhYJ#or$D=k*{D|LXhe|MdFznEuWY<3czO`?(4=!uI?^><hRL0O$Pl()0ci<;5y8>irV`"
    "w)zYjNa`~O@ctP=@Z%8g2Ndoi%H-GV4e<x?+y2<X`qtnVDnSz<I|^RP?ey_2MEL#O-Rv9Y?Fc^G{sa20>-*x$67%iyz5G)3?=(>R_4x7n3@`5+2Qom~L*EYi"
    "@BHgC3f$f(*t_cmVGd&H1JD5<-{`{||NX4_^uP$)x8t$t;xGwF;7j{aMcN(R;SD!BK+xY5MS=3}9@EhX;p@~4<`+gM*5Jw5LkZ+=*}qpy<s|~vAM`sm?Esm|"
    "`2X+QD9{k!(>b**<f6s?+2Q-i`wCRK-Os)UHWI}VNG1vR?ZVI}vg|Au{1iD1WBBT_3@Fk17ZLvO_7KrJ$m7By+bG{A$LTN3k672_00H{c1|I#|Qpq0a3>emq"
    "OENhX59Ke^<Q^?C3?%IWwKEIp$Qi~eB5*M969o_R%qs2YBmW(>1}PHE4=LtU<y7{-J@fWj{<1wB9_jh5EY(Kru@&DP47ci08tgK`9OvQ+$=51Y<hH`x{wnzO"
    "0yqTmSVHFj>@vST%OyEB0qrpK5wzY!=MfvyB<ouK%@*c?<r*nD8%N6lH2M<^7v$RCBnR2O{%3D63eo>LO%E4EH899%eeeK7PD#o8yZ`nDy;djn0L<qk?nfIw"
    "5b^mF1M}e=Ow83OAHoGV#81=*DIWgd#`5tP4*=*5_ZYW3*(Dq(E%4vGi|paUm%9)KM%UZtW)mc{*Y^uf^{Xo*@D(5$wffT-`25$D4HW$b**NCO<`)bb$14^9"
    "tLzo)^Q{cE=Jd-DKlA_q%=p#pz`6*{@CH*UH84sd<G#hv`Ur64<~$tz{}S9+;MxK8$l^=t<oh-u1HtqnvmevQ06oej%oN=!4;Am?W%VEd>;K6T9v$Wb+mjIK"
    "`kWrM{}B#x5!F}W47}|jDpvPGK_K7|e+?i8OUB326VllC9KPKW@#^H*@T<_XqTtBTo5uOq@@GWf?EMTJ>-p%~3&Z9l`xx+~+D+%JD?dBV<;x~$3B;rnOgA7J"
    "r|=8&AIIwV$J;#m)BjE{@f5b-As*xp2e%59{Rsr*sR%3Y&)vkm6Ga;i(a8ZTnfmbTO#&><KTlh^0pQa9-Tk*8-P^eY9wzzC-7@p|P4oN~{NmCn<Py!*@~j3^"
    "$`u_c_!QvC(jyzab;m3BPZdAJ<OstK5Q69M@aqAoQp_Ol4<!HgJSYn?ApZmA#n$KaYYWsg?eO3~T^=vr+w9{i3HdN35CiTt;pU*(&*vj3;TK5`_2eZ%{7&iq"
    "**DP#*ZlGo{p>{6>h=WQ?)d-Y>EhhK4J7&Q5Yhz$4iW$cGV?nV@YN;f_wTp$!0SEU6Eo&YGx_#M>DM40`3BxNLMqhVK;rfC^#7N_*Btjby5u1W3)l1V1F+b_"
    "^7#4i5(ulzyW;=681e%YuG|dqJ6a1Q0of%opdG&XB=S2P{<H-tpC1CY8Yc709U}b%<_h5F0K?<e9MjU;f$16jCkv?&8~+FJ{2UAPPY2rx3&|2X7xn@65f$mi"
    "IwvX-%P0X9_4w!x!`%-T*-P{GG}tl&3i8xG5lY_bt@Az%HwP3F`PD7nz3#u<tu!Y6%sF!48Gim72I)55>e5vb@7D}0CIdiZUI3@}*dirZMZR4PCCC8c&sxGD"
    "0QpQfCA>2v{1@JzuppZu&Kncm;K|SO?bkkO`>^j8_c03t1oR5_5*z6a7=ah;nE>||!573jtJNsL&Aj3U&;yy}#`f}DIUD^MPAIp#;<Nw#Pt6+-6B%Fv79ul1"
    "2og-Q{nWkVueCb^pw$np2i)t@1Uj_K-;k&$U+MJN3`+v{7Vp{t*19Xg8~w=d`5pcf|3<iv08!_Y%LdT<L;4Q;<<$hz=n`Z8D?Pm8^EoE(;m)im>-Ycx5bqA}"
    "@#E0{^%@k@%Mkk%G$1=O_8$EI8?f;Q!rK%O@G|EYFA^oi*Y~~E_sPb~#Sc>e4j>xN11v)i_T$O!8}_sjK?EI0^uyx&-34Jb4fmzw3De^V#vJ(w=oi8m6d&s+"
    "WBU=~5*F3R`s^3!@fZ_B5aqzs2>BA=A?F?l=`iK*EX4K7M*|EB=>7uw`OgL$FM%Mx#L<@8-xme^1n}hW*!JDX&aDg$^DP%9M9m)B%_tQO`px4P2_8B8&>i{0"
    "@yq_y`~o}7`0lv~o}xzFD!4r0Dd!?F%|8p}`5^rs%St)y_U_>p7Sjj~?)CKj)b|7APw6l7^V0S1&glZ?5C0xK4+$kP`UvswRMzz$FTF4l0^$`a8t5JxFaRU="
    "?(79C0p`gVDIp^d`Y6ud2J+z6)*BDD_v#A~8TT~!4BFxm`2p%O%<L^Z2{r{LMf5$$1k4~B1S|6U=kxRW>G8P~-~}-I)BF$t+uZ~SBj_d%3i{yZ6ZHA~)hNj9"
    "=JoqU8uke(84v8&69}=t-P6bG8X(vJ9Sjjp`wvOu$s6+?Cg8sl7Thw%(jFV|=rO|W2L}%i3A*4Ef73$`^g~Ds)6@`E9~Jlo`wrI-DkBmou@x5B+}tYS6qNzm"
    "+zb)l5gFFf^$AFoU7;1s?=Th&2N)It87UI{#V^qW6b<Si7yrW#4<9}(00$e-G7u#J8ucLD7u5~UBDO`3_8Bo2_uvRW9%VA~`3fxgGQ#8b>hnL*@Z$mX;`{m{"
    "wFc4n03_xo3i2K_?=B?~G`iTo8SlwO>A?Eh5=1FC(>2Z6?eo3m;|(0#?SbbG=?x?P007s?_6r8{FV`&z84Dr0Ndnmu7v$M3A0q<<1qmJ4`qKRVAfXdQ&e<Ca"
    "Kq=NA4A<Hj%>OL~1Op)F6%yPD<@^LB)87yd;qX4<RTM8R_VmdD><l{G!tp>06`uGSC9(zf{j38J<X-E@81feY<rACz8a@mx))^ce2h_Lu7w`=k4fO%}IJOz@"
    "!~opp&@D6m*$5*!{MZ5aJ^Cmyy6;N){4GPz5**bcArI~&M;-_iM<EtOImh8H=0?T~tr^hZ4a+<Ajq=Yk?" "?2c56#@3#=->7=*W1YI<p}={>^%7-@*ELJEYJw~"
    "DxfO?+wR5G^cwak*B$u}E*R#{?BwDb{Q@D_zVN5z|I*R;#Ph{B@*xXAzBe%09P#7f*#rOP#~U#N<u(1q3a|gcL*e-J@fv>^`r#1#!3O^CD=hX0Q1WgXN%9vY"
    "-Rr>f2k`w590Bg^9|`644++I7#|PRGBKWHVsmad#;MY3R)$`Nz{}SY7_8LD#6yh*MGSZjt5(^IgU(OTe@C^SMzpec<`9LirB=7FSHqs|T-Utgp75W?#=rIc+"
    "9UUD}2NCq`Bnbd6IQM}u`{FtBy!G4*DfImIn#c+SEcOB+2;%V|BF+Xt^~Vtm@97Eby#dlFt@{r$4haj;^Y9n^_u?Ly`X33?" "?iMR16)FA;HvBFN0R;5M{^JSf"
    "Jo>;9A`0XF>p3bj{@~{B?gJ739WoaL)8|(40U#BZ$EOYt+U5($;_CalItdpb3DpJv_$}_vLMRV3NCN&U)%@)L0t)yS^vxQ)8{hX05=!<0)Y;e#@xc_e65~s}"
    "3fKPj6XpgGwF^4xE$T)CME?OgQ|?*mEG2<BO!49m<=Pq7#j7o?QSJR9Uee=5C^7QdFd-iWvij}d4;bJLAsZw^{bn6!&*$VQ=-c-h!|XRW77-Zf&&n?A`rs%i"
    ";0(;#0@pCQ$=L4}`AFl!`tSMeSPMoawCOkA!P5#Q3q}4V`xE~gE!4yf*(NIfK=$<JO%>PQyDKZu?Eon-@(vOY*$~@A^Y$4Rj|kE~>oD{r-wZj^_CNsw<Ocy!"
    "ufFdgY~%VF<fsEG=t2Y}`NkF<H8~Rmv7YGX+F5$BK{oy05;j#i6t{N}|M28D&CmYx1UkOR5g_mxH{D{{D&OiwL%z`LMcWWH>B!{;C;uN1@IYz6D-zuH9MaPW"
    ">HyHF6503u3pK*<A!ql8`xoZJ1OOWJ#jMgHO58&C+71y^-rWjA{U%88J46ig49^z9ArKt6@o(oAB=}~w45ZjV?lLly^2YT61Tqs2E{`=LHVzsB`0*{*dDrR)"
    "Z{d&Q%Fp5_<|Z823jO06WV2{q7f==V*8wR{JQgzK=<6pNe-|Fv9k(wOHK12N78wCY6&Nj17uVD<)+#4m6vhQd{o~L+PMPNh`U225656@p^qKY`LG39H><9|^"
    "Ej&~CzVxmG^Bn_5+YT${3GDd2Cpq;}LJ9dkH?Z2k^+XQt8bj##qYn-irqvTe5A?d?%tQbZ4HFhM1`6yC{QgDMYUKnMD-g@n%@nfT?;IKfB^>}~3oQ5y?A#61"
    "{NUFjKlNHFEc*Bz{prcn2i(*O+Aj<-X9dsIVAL=k+2{evG78%kFCZkm-8A0+6FU|t2l+kwH`drd?c@jdB{oMW(i6@E+YQzP{F_k(90}hiAnMnD{oW8Q<P8J<"
    "`5Y7!^V9R@-rDH0^6D}45<l?|2ILj!(G2tF{xbswD&rI#4NW2f4b9L92_viw@Hi0>BM2cF>@(>UFa^}cvOD<`#N-hOU_t)6KQ1AwUJXgc6dD}6C=d|zxbH3H"
    ">j?Q!?ehxdEyo`5kQT`Q9Wy8u712Zp={SkaX$uY8D&XkgR!P<p<>3D6x*r<a;wz~)3)MBr(%~BEGU41KLMscs^ZDTH?GMnt75E+=5ZLw!6cp^$>;@q83Jy-~"
    "Cnx|1L*xh!6;(t!+Qi`7CfObbUjf|Z<Srx)^%vDIyiyd**98zA;8z9_3mN2*6XYnk{4+ENwCfc>5x9L66a&lsEGpK<1K-6L{ER#a?(_mB-l9<l#Nfyn1O4Fj"
    "&hFKYpH(gwL<{2=D#8@_LBrb`?~@qWVhF$F=@AM&`3%wj2Lcy?wh-a_96ZWF*auAuLo>l_>Lm*B?DGWr0r}fEy}kE;-Gx%(=lJ6g<3Rid+U*n`6f9cu@gCnI"
    "VYTJwIQtFm_v--}6f6)3_$j&s1KJnssxJK%tP0r-4Mr=3F68g=_80(J3?}Ih<kP3#7zhdCvF#HVz8%iVBtR9y1?M>!3MwP>=keD8`1JAZ?Ht_U8~Osx3N{ty"
    "<N`De`2w>VEc#*F;19({)eQIb_(;4U_vRPpI_KQ19R}*r9xBEM2ms+c2d6h31hym65jZ^N_4(Zy|5*Jg=Q;rU)imuG?o~S=I7cnxJq!{b4*DzKOcxsBAp#;H"
    "Ve!uL=NLUr*%dh_7V9Yz)x#0&CCMx3-8QZC^##FC8x-q-B<U2;ToAn?3DH3`(4#86SPBD_<qg?a4nOJK!8qR}`3Upv*3TOPAT!Rp`{^L%2N22-Dd_bG_xt<~"
    "FE`y6?c#_^>=yktC_m#8=O0ucQVI1a^kAeMK-U=g9?sP+<R=^{^d0T<3koJDOXAlZ7VNAT_w>IR&h)<s4>tDf3*Qg`HR01G<OkpR6Z$&?9sU^4@F>F9GWaYe"
    ")ERT?1q=rw?ED{H^W6lr;0E;P*iHoo_!{;K5dz@}F4F%k=eW=l-R0iz2H_bm5~%{(`}FJE=OW7f=m$GM1)2o$3Ks+B7X=;U+xy8n2le?YHX_&j>EJ{J3C3UX"
    "8T9N31{T=_;o&d*>hYrc%0Djp%<1?Q8|fDXP7?6_68!hJ2O{Uo?Dy9iC_hCGDM;_O8wJqVupYf2<qqr{A=?PJvN`Ia7zqgc(QMiR+64mk;twDQ|I`T8|Mu?!"
    "9}ryMPxl7X==wML+v^1PE(H=}F#bUB{1p-xL;mj@01gMh`a-ZF3koeI;{M<^;kfMh@fRr+<J$c{F$?<D9qPIJ_c~`C<I}<c1nAKl<j~~n1l98v)9=y-3n$eI"
    "?>_+X=n>Bf7*i7#4CDp~Joer?3HI3eAR-9m*zd*z`{v|P0@EXb5Cq}+rvfq5`2rH&G6NL{J2w30`OQLC0`m7;671a1Gzbn+_!7n12_N?$MGxT^Kk>#&3B3yl"
    "{rdP&67d}u04U-J{_*SWG0X!X_~#(zsr3-_<NPPrvM2=Y*#7eZ?cy8>`_@qR5G(8+<if-h!_fLc;7_&yDG}oKD!Rl1%*q8P$S3OYIs)m~F%n=G<r28g1Nj$4"
    "5z8m)$vWKcw&@uRG#l&m2evTG{+JZkKo7Dnf(yFP9}YG?5SbP%{KYLN$nLvMBLd|Z-0IUP?x7j)fe$Ox4+*2yCqokt<?Q?l|3wn{16v9P7W~Z?Fya09_80Cf"
    "=?pp$8vqD084RQq>%%74#|$1AktXUV75paG<J9p07z*hD(gG6F7v=*D0OQX783(A=97Ra{0wzWR;}Zqo0@~vc_UP^?(&g9m_V6PU3{l(Z*F+W#_TJ(PI4=e$"
    "-{jHn7##fG?dScC{_r|2G#m0P?ePI8Bh?N5Ljn;f3KUM|7BL+v1+whT<Ovtz;ZY1CCGzja^almO-s~gh2>KrQ2_EMG`ThtQ<;mX87yLabyhRS+9Q7JK{zB;b"
    "_Vn1j`s@V{+WQ0M3cTZG)ga{sCgU~P^u_Z54bc?MHt!w)D;Wtg^B4jI{TMDD91#fr0tPljyBGf~@A!cS=L6~d_UG{KE%5#Q8V?o55%>+t{RJcZIXfTB(>56x"
    "(l798DCsi{3g0$L3;D?kAH&PUanLR%3CQpo9?};0|0Fu}ArQGbO>q772lqt;4AesZ01Un!9Tv0w8virY5!LxL%Be~S5B$RCyiO7OxS1Cgu=kzhP&)zUMDi&Z"
    "1?v7h?SU2>=1ttX4&xNaQ2co1`vWn^BjlVr`102h=L@76BAESPz0JlfDB1g8HMG|qV;S+~Ap<R7Q%nW?(b+9A%Mcg)86X9D@fR`H;3x1>^vV1){|odi?Muku"
    "$U86SOUv@&3Fx@q-Vo+o1>M)~Cm6yd>OBt@^B^A&{Q5l^3(^Y@u}U5*;x!LBBk?)@?K9I%LH*MR=E*!EHrEG2JoQNdRO~hh0^jTy8@K8MdQ%Pu%MRy6yADG|"
    "oBIC8-#{MxQZlt1FY6((94-*nxG)ML4YUmr$xrS>CL^}}<7iwj{PzJP+4?k4)J#kO&i3sj-0$Hi9z|>V=@1yc%1G@69q;fV@9PLR?-Df%302<RJ~rO($zn;#"
    "yz&+TB;^Y5J-gZ?6!QJAHV6<OL%j@={3+t1qQXrbUg#X>KpolgB<0Y#?7!X$0)P8MwrjT%5&FvW0u)u_f8s(849n>F2+P5J@eA?25Z&Jx3L6*41?3m>%miB2"
    "8^0zH8Oz_|+X@2!@iy)U!4Sj;$5SMw-pe#0>-g{6_fQ)F5i#`|)9nxDkVMd)p6mc7tQ6BHsTLgi&>H<y4+r=H4>JMu2Y=-k|ML(`1}5<8717-m5ECTTkM}Aj"
    "5a`_d3Fc7!JLm2b`TJVR;1l0K&q(#|0n0Jix-~Hh-6Y`F(n87gJO=vp*{&Ag^c3kS9Q?W$XA&F<*9{aEFxlm|C?ft511tgk9KQS~-TV|&^~|6t_9J51!zR=i"
    "?&Ry(%M|I)F!Hy?2l?Im#SRueAoK(Z)!iKF_cH?}`6q7%w^!-m7a`6K{45=v&i&9KmMjGII2Kzm0LvZ;*a$oA2+~&I{y^XI2O;z{GVAK~xW!lG{w5tm<juw("
    "A_5O(9~=<k3<uf@))D>87X8TM7&lc2;`poD8|e-u6!9_RI4K$o1oY<R*6Jwj23ytjD?benI62bC4g(eg{q-#e1MMlq8xc{l_v{1-Ck7ek^C$re93A!W-Cqv{"
    ";~Dg=9vbTO8Kw5m{3AIC<TL6dRyF|k5d;+K7UQWAK@B5F{mnET3JLKT2Ob&h=FjIL@cbqy`wcHU@cZ;G^#{_}O~~Z}!O-#(@A>P{ff<|Y{nW+`3=9qr(ERAo"
    "A@Wo2*C{>X4;r!)=QOs^p#A$9-T_7n1nnpa01@=k&eRp>0O=0+2T{oT%mLEv0rl9i{{9Kt?<)Ec0rLD3ITq;Fox$VDH~scM=JWdUC<i11?Yb-Z<q0sx>RS9="
    "96u;C47}6#{Ot$1+8r7W`qKO$8r{tm8VKVc^ZQgJNkSSN6cjeu_C@Xq2NFgpLm(IsRvHdZ?;1MxEYs*p>e>|z>JD%{AT<B3F3Cvv-|ENXqsi#z2tWbo%@6(T"
    "#2hLI*X!xc16(8FDgg_BAq>asNe&1P81uy&1?m_O7b_U<5Ck*k4EDnT?g3LE;PMsD9uYYqQ2^5I931`m6!1CM$Pfv|8B6^!&Hpmr>@^lo-VQkT)kPy2J*S@+"
    "7YEh_{3;{Q-Rk)pDE$P}9~%SOD;M%N{ucQK$neNVQ9uYaCG5=Uw>2`S-8$k5B>@U?13dZ*F4GgcL$UC#;<gIO&I>0I4)~@#Asp^m{MlGLKIbvh@F_sU?cooy"
    "^Gz1S8bvY~IsV8g7l8pIIiKJb<wyd`0{!&Sw%X%N1@-YjF5%n+&P4t$<h_Qf6ARqA+C=go)3mF;(#sCO^!wad^jgLv=Q7&p@b&?Q`4A|UD?zi*^YYcV1Nt`5"
    "2@=lw=?~cF6dCFP&i@DM;5iEd;pO-X=wj&q0==Oh^wjtB4TvfI!u|{&5c1d<;6)U{^~6TK$+jk<8Vd=<L+$7S67L^H&?XFPFo{n!y4U2!&78^;{maxz83LLZ"
    "Io|*c-p1eDA=NXt3-#+BG5hA(*!S>5)c67j3KA0o2>uuVM)~URDeK?@G6i$k58KA#66XiEy4xZP&I&LQAtmPo=^gX3+9e&}>CY4gItN1ZIP6pUffC^N@FU{p"
    "5EDPx3jhoa2J=?*@$)D4-POkqA@tjf5K8?979SD$%kKlr`vA=36}u$#I~S}K7z^C-#6%?dD%RW)0O1_g5kauXB^Ukz@z>B8%cxEe!o}kq)4UKH8?V3NHsT`e"
    "K1%TM$P&v793TNI4;V4e76B3R2_+rq>!}O#>-^mc77+&o3pwuH9Tn3Y&Fbj!)+_n!CjI$1;WqG36*TZ6_psUOvM=$=)$$ZV^WDZBC<|EU2K^r@{MkOeI2kbY"
    "BlG3JL%tJU8x`%cAqU2R-_X=wGZ!iGRW3Lp+z>6+5A6lz2Nb;O&A7Dx@(UFC{rLS71jP#eLGe27&DZ)V9gGbN(*YIl1Uw4v=>v%N3GWdSHqHbyM9Tvo3ctq}"
    "+8!Mo3swZDM=a+JDc&si1t`t__&VMMAF$UN10NUm`{mfQClAZY4e&Gk$pRF?<|uCK{Oc4iFX<;iPf{1`>K`W;CGtuW{Lup*{SGkP`q2&T7WCWw*5A<!K=C#S"
    "qX7u;=pzT?" "?7BrO3Q!O)GUpot`S!_CI4A%M`3w5{A=p1F8{!M>>=Y;q>m~u-9Sf`g<Q)4O00}a&=nNi6*9GGG+bYig@;}83<Pj+SJ|Yaq3l|;$MoQ}a039YH"
    ">kT2<Ab-E}A|)5s&*(?#@DJPZ_|O{qFXG(e>hB0a6G9N`_d5*#+3q?M;mGUj7%kNa_9pq?<!l`O$`;<~4iVt>82se>?)<ay9{B?u0QR`;9tZsc<4W2R-6-xR"
    "6BqQU0}>YfLkqO<G2kip85S$(AhOaZ5B%}j@6J!;5#urItT!l)9Krkk+YQwD-T&PH$OH^P1^NvqJ<JmvxA5l<cI`b7!}s?o?>P$mvRWj^;qd(Z4MbaJ;`W<3"
    "7#z|71rav(C+PGaA|L`3;MWA-B=!Uy^3VPC(-!3T5-k7oJU7p~BM=74BJ}gP0U@>x`4Hss?eOA8=LiZV8^#M5*9Z^<fhrgb%27523H?R=GXoIw10newDfk1="
    "9?ZWT;u*~D81g#o>o_JX`S|Je6y6o=6$9_?D-sJC=}Pz3)ZXSEOwTCE0Sxyb(Yh7{F+URf_BHHK0{b->4?zn3_}Cr*`U(&j1<W4_^X2;<3JCH2;{wbl7t9?B"
    "95V77y(Rb^JOaTQ1=tzp8Z7J*AtM(a1Nqt=+u$YZ5f>CM>iGlC3=7gN$P48a{{Jx#DNZF1KMCk4-!b|N6$(k{7`D(uMDpDa=l{AG_Q&SO)BE!Y)b|9{$`s!A"
    "Dh4R*CnDeB2oS~2<__)M1n~9k|JK#P>{RjsK-ewS?d=r!%h%x+i2n}Z>lRhkX!t>a{vJ&0_DQ%lM(!=<_8yv15)c)*UHD73Ed~B0ED#gdG7mcK{_x-_xJL5+"
    "7vLSgxv2l69_K8*MEfCTI2zjj*#Z~s`ytjY8u|YX0O}mo+!Zg__S*CK_vto22b}H#9T=450^k7f0Tw9w;6>25-Ul2VK@asD{@?ZR2lVkD`0DfE9o#jB?+O|7"
    "M&%_F*4`W9=_BeOx*ZZG2fjlcFb+07<rE%11ttPT%;(YIAKMxAxwBsMLB{C*4RZ+E-5B)h?LikSB$O84E6*?~MDOdm6XO`B0xY-y;QdDWHzN$l%Js@N2+8^="
    "+r8nq4Zg%MnHdxa#rbIp`=;dY5CHGpzYq`sBkU5^5Xm?V?fMA-nHn53-Xr|u4gl};&Xe~33N`<~{p}h7;v)6&9rYMQ_bW;A$04!c&ad?B{1(>Z%L~;yB^>*K"
    ">H!K4^#U~R9~Jx<Dj4NR<-zI;3<>Nq*yz<T?9kdKCjzY@?=HqXL-$Md9?3E<Hzgy{)K$w9(E`LG{V3G03ltSG)djo)|Nc5FC<GK5=<O!cGgAZ64LGCZ0M#Yr"
    "+dCZnAMjKd@Bhtc2^n7p5k&wmN+GPL!5j)o*9-;y-7qXJ<R8BP@GIo);>g3p;;+Cm>FKQ=JAtm%@%I-J!TJ^-{MZ#Y5aDqn;6n~4>oOrL4FA;s$sFGoGsZ#%"
    "=fjfLOHG{c84xJuPZ;ka_DCkp9>qZgOVRQC<r*o}3)#~v;`L4x)BE_e9<Ck^{m~&94b$oQ4G0qk;^@B_-wikY($@mo?h0uU<S^n55E9!pSw<Vy^6cvF%>q0t"
    ";Q9JP8UYV25Y7d%+9kC(;r7G+0~r<gLJQe84E9J<MIc}P)dlkp_8Skgwj;bb`#t&xI~?D`JggA!4gVp~{Pgt?CF9!x0P!pD7w603AOrIX9wqcI`vAV?2LT)E"
    "2=D6r!T<XG*$pKV6A%R!4(bsp?)VS-&m1M|I1KX5=otts+Y9{&4hJ9X@Cz{AE$Az<-t*EG>k||F{z3jU2nrM58sq@?_V>&L3JvY~A1CMi0~qN9-6i+s4G9SO"
    "0rc!S2L#os`3VLL1wse<6YT-s-q|1k2NDSaAsYhw?(Os-`3V*7Cl2+@_w4uI_8t%d>4DoMyc7N7__ze<6!zr`8~xiD{0|}i5eM}5_vttCL$K>40;LZJBOLA8"
    "2HYF)I{EtZ2M77><@go_@e=d&)$<Q82=4pf;2!<y8U5k$!~OO&@8S06@lg{8_odqw69Dzg)G^%e2@ClW8z~<A<rXoz9uD;j8xall69~ZHACLkX4Y#=P#;niU"
    "?Be7FLg@?nB3ctY&7E#3>eT`f9WojO)K%9nISdH>(fHX0>GK8mEek%pu*?iD$sG*c_vO0HWUTt%yg@PJy(|F&?7$s2Th+Y1>GJ+j=PCHva|!C#uI>_}(C``N"
    "DM%?4?BN<6%jg>A{TxRU4;a1p-hUS!7uXv0?%pEm)*rDS3=!}69Q6YlAxj?w2}<Juw+Zwf^kfzu4<9w)8zSc%>t#eE&(!xpvHr0crV!v@GFAH{_PIDX@Gl1_"
    "EH~66Oey6B$TBtW`WZ4#|M{d8ISmuv4hzFI5Skmy9>6KX+sy($$EpAh%nBb8zyZ`E5&G3n+%DJu9rM}It=&!N(Je^hzvv5J5(pO}0r3ke@j)yh>eWE>z|j!I"
    "3SgbiB=6zb2FVp2CnpvS@g*?`C_*%UM+XB>Tj=)Z!uv8u+xXriuk6?>2uA_oCj|@CnFxjVxx(eB+TQg0ISs1b>Br>PM$P*Z?GX7RC@B)s^vLm>@OaZV{}<#_"
    "B*7lWcoYri0NOhQ_t)|a2kG4bQVs_I7ue3#03;>t2{8n|7VQ)B)e=($CIH;Z>Kq;tWisqY6x!hV1x5eupilwd0UH1R8!V3h*A*w$$>8(?E+yj$5**X~&)x7-"
    ";rRpW?H5`X11;7WwmhKkB1#z{&<g5QZxG1!^HB`k+xFx;0mKm1JR%np?%E&nwH+8V1o+C}@%9Mo`Ns|#r|$6}9~`bP8PL=s9#s3a5DQAs$|l+qG6?_m|2FH_"
    "8Uy|+_ulsNw;ABt7t$d3^${mq64%cx1LgX+63mwZy%rcm+VdP>0>S$W3wqb;2kGe9MpqD>;ng1~9|k4W9Q`yl8#Pm$3C%c|#Yp1`f#31X3KA+3`vcY!E&Q}1"
    "%OyMk^y|t)K>$AK^(Z>s^f={E^6}*o$L8?d4)qe+?gHi)5l;s!<G?K$I{x$frW)t3*BJ`|P@wGqBm>Fz3fg(^82Dx5Htis&QTrlA=uQ>vIrQZ47b4>ZI1T*<"
    "BKhh4{`v(M$@0lAuIF(Q1sg#J1_K)n-#iu*CLKQ~@e|lqAR8+U5&|b1%>&OmDl`iI6X`n0A0*us=-%hGv=ik4G8y5~>l@wo{U`zR9}VjKCNq>1Lki|L7X<g+"
    "<ucm6+b1;O@(l>*9RA}w+B_xV{PpV{+Y7ta_}Uy1?<gSt5PvuTKmO$L*y8|A5cV*nCF&1A9sT#^qy)jjB+4o<!W!uP4@eI*8N3($|EvwmMgb-HIU6P(2xlhy"
    "90=V->=88;68`Zl`rncY#$xaR(H8<2O`hK0Oa%1l%K|tJZ}`ZwF7G<_<Z&zC(dp6{?koWAAnA|iGE3mn9t)rrO-%UB<oN5p$xti9`6ite)$vLQ><w$9{{RHH"
    "tM4P)WCAKl+Unh#o&?X~Yzi7b=+g@m@!+d8C)n=!CI}qN><#hU$vEI$FR#fN-Z$wx$~@xW*|imTQ}+A>r|ISR6Zd}+@UIg8Ztv+B1tto;>)B!1_YDPC4-3^j"
    "?" "??LeFB$*n%KQ8i9<}|&-vPfO)ZF|W5^KBy#MYPNy)*ea9|s2Fe;TMZ5&ABpHV+lz5lQ0J7z5xC%ONB70`18VyD1zF7N!w8*Y?*$D}U^(>jMt)7Y6(o`{m5`"
    "^xGvEB{b{?=Jxl=CN>Y8At43(M%oJK9tycV?<)XCRRzNW<{Js%!yEnApB+yEG1A`!F}5*KG3FO3N8l&=4DJNq3kyv?A^G^zH2pI(%<}a{`lc_(B-T<2Qtl)B"
    "$=MV5zOgDMItDgAA0*59*wDTK3ML0u<NU4r10WPD^+2Ht3)?O7)4wSi)&=MO-tzD&A08DRC;j6KJQfNZvr!fM>MO|xHx1(MD+dHR8sr5Y-TdqY`zz}A@Vx@&"
    "9WwzJDEZXw`3VOZ4F1HjHw7rl5o+!lNg5a%A_*oIxvd%WEMhxN{1VvX0@c*1?gI1IA41{m(iGx<>iHWNJ9{kh0RI|C(&pe2p#}5%8QuLH`2q<SN!9{|0cY;@"
    "zZxPIP24yzAn7Uv@G0j60wCJ<9t7Ox6R|?j=C;~Mk^sZ*K>pC=Khx>ZB?ArP%Ff{6{`dSZ8C~@%^BDp85diTG)fwpM5d_!jRORy$>*%>qz3kXz(g;NZ6IQDW"
    ">FgO55W=qGEZ!5yvoFZw^)Tf?J{c7uzt#RgKi~+@JRS}8Dp=*}0_OJ%vOU`3%=h-#-#7|g`0zWPU*Hs2sRkQo-|y)5@g5iC&<qGWAT|bK*`F%SE&k={_Tk~V"
    "{@&Z=5<wIPIRNz(DC7}L`vz6Uf7}?(`K7iA`A5OeDia>w{MFpo_6$<OFf`Jd=n(Y)968*n_3QBp8u`~7;MyJxxWB*<)HUBB(;Mve{r@*PFU1PZ+4t-?a=t0R"
    "@4NId#q0bPAn*|kMocR%?!3(QA=U!t1n1pG0uIJG?k*w61Q$RHEWbSh=qm*g9<UPc@gx!O+Dz#x9LOv`{x10p5g8K?1qLWTAI{tbtok%Q@fZ9394f>N>ewAX"
    "FYL%1{^R5u3h~pn`NZiR7R(*sFctCI>f`_s)a?h^GY1w0(f--xQ2JE43J2^#<>oLKB`D(*6~Y4WJoPcp470xiEK1fCrUfbzLkH7A0V!_(2j2M&WfizeFb1!t"
    "a1i<-=-%zZ#P3_{K^Fqu-YfGsG2s!$yx6b%6XL?}+aw9R;t`hkIQRMP%-Z%M@!0e~_M0uqr~>{f^xN*|)6?@VBI^4s^=v0sEe`-A8_A;;82{|-zy;wY74{NE"
    "-wN9f1<>6J^5Hc&5JTJFNBG+GBOxf`0N2kV3D_gY1TXcOC+q7l4?PfnTKbJO-P;)bud_Pn2|D-h92Vg)#Q(%PH~qsp4#fWx7ThM@S^FROKjqZ~9|r%x3jN*k"
    "Iyu}3A12u41phJ>VCeQG`QRuK9G=DM1JBdtF%oCo73AOx*cU4n@Zuiv<Id0&=_|?B*)tFS$nXjC<0kD07Zcj+8vhEy{u1H&9~Bhp;{mVW9}n>V03H<g@D2+P"
    "?e5pczu*M-+zX<@;SCwc12s1k92gha8Rjk$7AyPuzx@u{{eLg^Gx{g$4i^pK4JpJRC*%eE^->b_x>5G;@cRU@GVlHc4bJov)&Tkb|M%k}5g`#CAs+8j<zitQ"
    "^bx+<!^ie57#IZM<*V2bsP60h{oxJ7FVF5C#po&BODZ1R^8YI&LN6y1in}Do(=Rx+>n{T@5CP;1$>787Mf4&O^%2eEP#5m;4D}xa2HqSV)hP)6GBmj80qUm!"
    "=ohn23K$O^%`N!Izw-Q)N9LHczeWBt0kydl4fplF{Psf4Rzd8($pib!%`FPXHwW}PPXY7Z@(ArF&iyXP_Y+Cl^#>6Ks20zp7_=FyCKeX&8rCNsFkv?O$Jfpn"
    "`cJ$C+E5?27!w8W3i-3g^BwN*r3Vl0+8PGu@(d*=6QBLPFzxHM`5-p(H6f!96+QSm%ow*C+Tjfx2>c}R=fDO|^!V_%9Le_$)fOfY0n``S3*buc{{tNqJ?_v0"
    "BKjW&5(N_|F$D<n2I&Oh(E#7+_}V)?@%{IK&lc<U_yqU|z7gM&HVf}CHUK%<2@4R=Xejd{F$xYU=2OrI=qNPT4H4fV?bQSz6E6q!^~|8PBnB4H8e#jz$ALl#"
    "8qm<y()H~&3h4sG`O>xv#{f@3)fm+^9^@t15*YRd3K0ha+m{U&@DUOU?7J4Q>O0mH+8o~XD6J~l5dF~}6c#o72?p``4(zZZMGh(4#QhEd586H&>Hh}X_7yJ8"
    "?C}&ftThF@`VHdC5iAV{D-A9A0rT@DLM;*8*ZKDy{NV;0v&;nn91%7b1TEko_$Lw}C^XM83{4&5_~bL10;m@M2`oJ6?H=?g&nw0H0U6e&A}jk65DOUN<k!LF"
    "*hb{b!VTgFSsfMd5%&n`yW-sR#IEQX8~_I!z&pm<1@a0NxzG#gaue1H7#Be8A?Y9G8XEoj_|yo{2o5hL;0Gq#+5O)F?mr+C5zR5UAOq$1*b)sQ^5Ii60Wawh"
    "Km`l~Bth})0|wV3;1vKy&@($E5)AhK=;Fr)@4^nuD!FPJ`3Ob<<=q$4x6BXT2-@rR-xe_T^~gm5@CN6!e*gyG3f9};6X(y@784r;s{HD@IQK0V@I3s|A^Z3o"
    "8yMIv-zEvH*H9WKA;$u-3MU5Z(exl6@LLO=7b5xE6wv(N(E}OaDi#F|Irr4=B@F{710WIg#r4)3A|?>_(faz`4>CyU_yPwC2>HhqzUlz>>kTpU_#PYp==m#8"
    "wgc%AD-$rM(<%`kJmU-t>?LYNE7vOy^%wyB-`Obl)duwxyd^RD0s7dh1NZe1M$RP5^Al9}_6slf+u+ab;THfk59qN=E-~^n8Y=Ag@eI!q;_eNm|I_X8teFl4"
    "_3H=J9skqg?ArrC0qP?g58VYG@d36n_dNHU4D0anCIH3Z23Io$8v6w|1p5e}8|Mbs_6`#l?<h0A30gMC-76J010Y2s2Hn{)P1_UPnC<%w4*usa*zXGf9_~yo"
    "H}?Aj{mtnK2Gcjr1O)~m59kmRu7T<=Q~=;E@CEioKpHUu4+J<8B^vwm3%~gc^!e7_hU5Xb?*{u5McV_D@@NeY78e09_{-GNwfF$Eibejx*E$0R^A`0l$PyCo"
    "2;mmzNa(rn`Tw^H+~)rQ*hk#T7~!$y=_JR__1q%pBLxi_7yc9D>G3iLPSyyf4({ap?e-Z7-uM{${Vi1B{zJqN<r&!b10lMB2QCH{{SpHj_s|;SBQ)a|4c`^W"
    "KI;t*0_y5s1Ig(H^zYm)`tB7@B<a>S&k-Y8CJxd~>huK71ltfT2hQo=7gOgbG3Ng7DI^0L6UP4;7V!)y{4VMv76aB30QLRx;O^4g=qA7Fx&$L2Bp3xY%QZbI"
    "@<<c~4gwGQ_9fr_^y})(6BrW_9rqd93L)|U^!L?63EmX<-S7e&<Mj*^HWm*l^z#)$DF){zQ_m9L?<-^c-P^q6=<Fg2@ZS0zD+Soj`_?llm&{ETD*HPF^CY(F"
    "#_I3j3cUQ=KmsEY^9Ai5+%)bfwh7fm!Z8Hu4pSAjIp-T155gCJt41Os7s>1KBGfF1%oX1w;q@H<Da7~N1Jl;q?lt`u2iE_`hu$-~7{?FmVcNI*8teYQ!$_CD"
    "V9dlX1HL5%&GkYa`q}X&X9TMR2pO=}S?C`6H5>ru#p?DO>zddvwD0cPS{52nGBNuHSn=lfC;S5jNX$G6_Z`>b(r5==_T1bP{}vtv?i48c+8h7r5!?Fg01rme"
    "@aa7YKJFqvJPiu1@(mQM68G5<0UYxG0xSb5`834~`RpJ=n=8}+(evb0p&jno6ZF&*B=-C*7_d_1HvsM2{|zcd3(z6h2QXdsDB7#MCl?6}&IsnH>hJgW`Xm?G"
    "_fnkL&^svLJNd{BPu>g5+~30QGU5m8_s<OQDcDvJ0Pz0k2hH~W;TrBh3*GiBL@5RE%(XTN%l`@T5VXDX@8B2tGTeb9NyI9dyfFndZM)a|7gWvI_sK5bJK7z~"
    "9q`HkG2I3Z=kgNu3rOVc`ZC6}AOra!@4wOy7uh#1EA#CB`o76c{1^ia=PKVK^-Spn^BT|#8RZro{v+nx@(a(vmhb!v^~)0r-54>yQUXm-`^L*OQ6WCwBjE!~"
    "w!Xz4-2Pqs8O6*r<Jw9PAiYZX%LhU+Ml)6n(f<l1A5iqPL{!km87@Z`=+(+xj1GiQ=nvLH*yshsnCbLONL+96?$Bx);vE4X;?v*T!Li24)LGgN+P_)C?AHs9"
    "?i>}z99bMW%t{Qumn5{9;a$hc4fW38^5aRYmLAl&4pQzxL?qk^M-k#z;}!hf^cTg}z6cB*+2wz~D<T}Z=F<Mjra1K9ANeX4872?)C@tz8vg-u)%@$Pxb{P`G"
    "=D*M65KrC};PK}XWbFG9@CJv8>)96|mKea}8r>l8%G*UUwf#FjFX7l1Joyk7Be4P!C;TJYHi4eg-p>yO%P;~d``Y{>{Vg`j=H1Hq-J||61I`Z^LbNpO76K(E"
    "@8bb3%)09D{tzM4=HVa|-3kK&GsejoR7wx*{W~+d@#n%|{RRikGr71X4h%aa6cRG4*Z2On84Ui?_$2T46IC4Pl(awuVA~H9(EDrfE(sjxDDN)wN(;y3_~F*-"
    "+~xQw(h5(u3>h^1%j`0blk^`b9y#Im%Nk0&6VnjEBJ>0HC6*sV0u2A!?GF6z?B<ilFTYFG1>OcpNdX(*8{Y1t&Mn{#yBe|``~mM6s|nrm@+T8J)bVBqA6fsg"
    "`P#4x^yv0GC*}_bzAX6dA2RDe)adXR0}1R#2@l{i3=1Cl(e)D3*SX{#$h#;R;^i^yf5hGc_Zyqs|Lp%47wZ2O(<t~q4&>_p>;*RL4AIjP{whZI4(rrDE+g>z"
    "=qb_OG8X^4BpCbrC(j`>^(o8?_7)c4-2f*v90uhW^8(F0!W-We))7MA=^w@zAJ*Fi@h0IL!u}p@Ash%V{@E$|BuO0H@dwu7HN6P-BLB$l7xV`h`xrO!0{aUj"
    "xHj<2E?OHDDfbv1{Rh3|8am1G_}T~d6K3xM#|kV3UNi<83i=R61jjWn4AcMAOw<t}U-QMp1y>Ri77+ag75Ne37uEzz3=t&<6bvyGF7V&`75>lZ!9X7#1|#?="
    "^*Rmu$R;oo{^;ox&G7E;ANA!A$Hv7&I^{X*E+jJO@j({<7$-v93-A^N=H3Ye(k1L6?;g#6`}W1y-4^Ty85jTh<C+c?2ND4r9taoq;U4hz4GrTu`SBCx-XB%w"
    "rTa|kKphpJ1TNYS8O&55`6>7W{*n#(0sKGS6AS(|0rULl9Tv_l9}EZt`SaNUB`p;R3i02$|N7b_4E_<c0Lcxp{q-;H;_%fp^#%vr*6$N2{tyt^4h#|jL*fhW"
    "%J<&`5*O^@+SCsP0UQ4$*eKuf`f3>q`pXmL+x^%n;V%NX<T@@fGt$E2u*k@l{K(4)^im_@%>3;t=?)(G=^_;i`pw=ZG#yOP-vavTO2_}>11<d@Df8?o@&MN0"
    "<EEks>8jlN&c7JO7~esr{U{3lBg*~H(-9P>6BY*SyWtf2@*LCt4e`I=A3hGb7vc>B8rD<eEf@>-e-Ip7Gc))9*Q-zR3GfUsC;-hLtM<w^1^N8f2=8S%+~@xo"
    ">hkjzAk6vv+7Ia0`B=6<yf6O(2GK4P=G!D^<MjCw11AI8CDk1e#1H5C{;c{R^A#S00_@Zq53QmU%j*8}!42UZ)%4CHc)JTFzeoS(8!^xl?;Pst4%p1v|GN{)"
    "JloLH#my*K=iv;=x!=|OCkP|qs?OUu5A*Zn-1isEI}-}jH@qLj2<&OlI1dLD^cDv{69*;Z0TAd~7US~i132yLANA-EwgtZj{^K(+AO$573*8Fk{V5_5)8M7`"
    "Au2>M45sxL%u@9G5Dd5yAKU1hz|DaQwLcO58S&!{=`IrP(Ln0?6gC?!<_6&L<`447)(qY2@h6SvGaMb&=mq-r5Hca#CQI7};wCZr*7ixq5aag%{s7D{76G*Z"
    "APw8i%sd?#*fjF}GzLXF9~d1R@!}H}_AlB32FK^@MD!>a+!yBK+}r=~W$rp4D#tO`9Kydb;Y{n~%>@SGMa}l{Ldqo$Gx#Z@$gegcN^I(1APG4MvjqNjH7Dgh"
    "4MIHV{>BFB8iCIvATAx*<wfYp|F})|@(v;-5uqCBCN}FC4f#Yy4nF(<-Q)x4H}4YG0?Syr^5Xo*<HiCh(*jipE=)H2HV*B&2iDB*A=u+-CjQXk$@ne>@KFjs"
    "yCXiX0@K|!JQn>mCN$U#5fbhLweKIL`xhBc+8izS6b%&D`RLtDGTZw;1l(l(r8xcf7QN;6LfG=$zXBNk5CO|4+Mw|_V$>{P{mDMx=;Ip$%(YbQ*wy9cC~aNw"
    "DlywD9nUA_9q-o>S3ebF<IpMI#Lnfe`w!Mc`PdZ~?&#dy`8Dq386Y(^SNiY=@bqE&JJi<Z8QI0-7~10K4HHNK`>o&66YXi@MJN0V)d>&y7!cRq{`KKB0t>n&"
    "#r5{Q1^eF-!X^6nw*VU-AtE6&NW<dz%fL1b6wTnP<Kpf+Cf^V%{}3u4SqKP4Gt~eG_Vyk84FS>|8dvxq{WBW0+6EEX7UdKD@MR$b72xXU1RLkd8_m}a6uu$D"
    "4JhCV?eaA+4(fju3JdoE^CLYN<>A4;@)*(w@Y56$84%q=1pFNm3+C<t9SK0_@9hf7Dj*Ll2k7b@<jv*gAm`&X@%PIWN$L>u69xGG4(%jB@ges6E9T1KBMK$*"
    "vGC3G&kzeeBJJ~a*61D}#1R}JM&R1gsR{i9{}%i=4Cw6q6IcZ2{tMLu=?@UX+u9}#rr6jjBfk1J$1(sX{P+6_BlpAu<SYnRCMVwf&Q8<!^B@Nk-s;N{_!J}5"
    "69EYo3=-J>0iX9D+pq!i(h&?d;|(~t`TP+l6vHq2@ZGOs*6|Dy2sJe&E#c;T9@y{{zwJ6FG06GXCiK#cH_`e|2_Px}2L2OF`6Kre9p#_p?@8+A`mY@`7by1R"
    ";r7t;{x<Rd2>ZAe{~GJ<(-qxQ6Yu~58!aGz3jpv%{M#`A8R!|?;`IBzmEW)B`U}P#|LF7Q+YS8m_Q*X__Av`O|Ly?t`sMl#Jn7>rH5BdY-y7KgEea<0?&JjX"
    "e>2Yi<?aX@=Me!A5d78Z1}Y)h3<u0K6(aoiAnP1NAr1xd^8)<(2R-tl|I=3#`4{2#Fy+$dAO#``5El6k=@kX`*7X}E_89T$22CQ&0TSaI_~SVZ9{|n`FabB="
    "01-6WAK}&x_uc~g>o@fI`}yGN=O5e*u@UgT*!BGZ-1-?7+4Tzm<pU@P8vzh86EFxT?BU<~75p)~%Ff;s0NeriE)W9o_x=;&2r(-g+RP&h)&USe3?1YDE7lYl"
    "LK*G)?Oo~x^8nkm2{PRxx(OZz?&b2>0`}Pw8sHlk;Se0+{?F~*4i@|i^bGL&S>h^c=It0720kU-M6wF{;tT-;$mc3b(VqKj`WPJLNyrxt?e0Q1AEqud<{Rwx"
    "y+-oP1vvl>H9-zMtMv~>{0hlB`|~aFoBkQ*wg<OD9l{;2`|{@{=*kC28nROgIQgp$^Gfk6<_1gG_U}sV{SX!R>i^dJ5-;X2+8+(k6gT|66zoUu1>OAA0N516"
    "CsNSl`Bd`P3HRpq$P5T7MG)Qhnc&;ZAWmkg14sDg>cII7(A_bRojKuEC+#k4QyL|I((&&U{?twCMe6M63ij*W9AFSC%)=x|G0H0J?k(j1#>Bh=n?AnS{Kw<a"
    "?%}N1{rvGY@c0)J2g)<k|KM6+Cd;)<A?QuY5#IS686ztLxEopQJn8`vN#^8F&;uy-#5m&Y0w+He-qGe3EHWv98t&G~7C}@M_QLTK&LYhs55*}ezu5x+r4Z#J"
    "YEcmik%O;2`_m;40mTPb10<Eg$_d!*0M{oJ7Yx(c66)9f7An?2$u$b-5)|tYnE|y4^4zoKDC8&n*TcoB2>0C~(f$(G<Q6qH^gPYN?2^^36-ML_?>O_b1R?6Q"
    ")cxEH-WDU@&>klr1tQHa3K%OR{qqX}2eiCNI@=3I2-qFP5()7q^^Nt;0>lzH?fKXn>4^sz(B|F=N;U2+={MR5c>XW`;27F0>F`bZ(Bke%BPr7X(D&vQ69^7D"
    "=MWd5>GmT#<_`4>m%aV>(;x8aHZ;=_C;RHw*Z=V_<o^pX0X7Ct3gI)+V9~t>^AGR<-1ySvDgQa-7tbp>#Z$fm1WD|y2j}YrALk(D-XRt53nCvn3E#!}<Muih"
    "vGW&59Q`mN&kokyGuRUpT~|F5<Hq9j1MPp-^C9-<@cB9cA^z6!n2_x2^4+`Y6kX!w0P6<?PR#D}20!xrDXcW{8y7e1%HhSav=7kcuh`26_x|A~=PL;S<N-H0"
    "@7oOf5dhKl!_^J-?oR+5`!dA=5%M+c`VtyG9oF<R&>fvaBCh8NwjJp-3fc!8=qT$a;;q<c6#X{tJl4Dj2^>HP7W)<Qz$zp)^$P+l<o^E({GdMa&hEFsn6@Fv"
    "4!H^T{i4w<)86^?1?SD>BMGRlC00YCf$$~L=QYi`^a%e7aRI*C$4%+$<o@aIG0)QZ=G#2h<@f#*HrC=K>(!hQ+bYyP@BbX+qFwzTB()Obvg!|R(m7ZT0a5wD"
    "7Ucc_8aVvADJ2v9Ck*}K*R{JE3hes#%L3o@13E#y{XiWPc;n+YKNAlGDgVwuBzW!U6g~6lN(&x!=xF)EQ5-ud7(D#=^%vaZ>J6y?#o{I3<ee!LGs5Oi9Uk2Y"
    "CKNb11I<=98&Kia3RM2qD}mfCL;&pQu|C=)_CVwy-u&JPoHXh+W;Nq9=#D4@H2}>474Y%^N9{52So<v@@g7S-B0w$hQ^ED^^U)3?2OZ)b?-VQZ^1t*M_RaxQ"
    "1w_mH@F`cuGXcve9K+iz?i$y`_fYO11P1TEuJ$kg$K-JF2MZDpAO!*34c+<gFh?6s^S1acBG3t_+4Af^FB}!!3pV&0`~{$_>--$i`a$c{!ZGaoYUBn8=`9)q"
    "8M`y565KxZ+B@bp)FIINwCVuz6%Y06{q+{`Quh=E6bGWoBn(L>@Cp?w`$FC~;Pv774fx?9#?B}@<QD}d>*=@h&=vR|4E+@15z-b3CNUl056tiPCB5|m4gc2H"
    "|LGspf9UGI1N%yvCkv|C=QS4_@(b+DBjeX72IvY6CnN~o$L`wkvMb!%^g`$w9TN-RGN~B<>k`#JMhv>mCHg2Y0?yGn$~hqoSo#4V@cz*2^v(y?" "?F;4XE#>eP"
    "-5Cf9@AM5EHNPLw!9g1R*V_E0{zUiW`PK6CKgkOJ94Y|k3<W6~3HUm2BkR>O@X8wp(jPPF+bHwm@%8cK94zGe`vuNd^bG8`ZsI{8I`7%OG6C=N(j){f`Q;Px"
    ">fQ#?rA*|$C*~{s3&aNb6WbpSARQ`6<?ss5?=K+UQPK(zyXq2w_8Jd^7#sQ`*fY5j;PNP@6!iEw#V*+EGX%!x6#3EN^)~hK1}4)79R?)8+t%Ut57iPG2uk`f"
    "Kr8O=p1Z^b92eo<?03ZA84T#|7v5d<5bgf>F4_6PHU25F4=~myJH;y%;tA2u0s89_`sWA+zE8#a0ZI)0MzQ(Q3flw#9_0G$8wb(xFw*}<#Pc5z0btn^CHyt$"
    "Ptx`0XAk-BClE910HEj1=l1>E^hU_o^_x{0+6q4L&tdk}{P(^)_eC)%H8bw{RL(T`=?1d<9sUaS>o)KM<;CX$!6+uWFYg50DAL*i0s}S&1?4aB2p#F=LK6*M"
    "0W{{X)I?g%z%3dn8o0^t_&6N#st5VUF#Ika>DfWO1K>OK*WYIF@8<xiF4oTc4Du>$F%sB4KP%lSG2jC7(cQTPwGa~a`SQ&%-|Z#URP(wSI@AU#@C-WbF}CV6"
    "GrZR^?hFpr_3t^!G7P#EPXheI_ASZt5D?7U0`<`j^aI;h==nAit+@FN>iy9d6WtOp-7<msS=8+=HxLLb`u+4@#Tq8?@J06v=J31GwGuwtJmDB5$pEoWDf7Y-"
    "!zwjY-%h^nSnuq%#!CSw0Xs47AP@^g>i_c~#{2HkJa1tG^v4(*BJDT>3LE$UPt8j8I4S!aWD?CGz3W8zCllro^xgB~?EFIL`sKO_H!KzF_3<L(FUal&08ty~"
    ">(v|j?i2Ft1;zdJ<PJFH-XZQE8vh0P1Sjs|H8BjH$`b^}8U91~0|)9N+7U$u4EXsD4dmJP9=IsL93|o<^7|&qBk$<>CN|;j15WV#BmOBb_XR5}7+2H!|K8@>"
    "*$Fo=67<Il$oV4&9U|`44Cny-$1&qE#PZ?o+7<%L0_nNi2MP!MLmUPH@Y?;zO$a+B`hgD95fTMD656y4BoHVDF(&m91n%<b)8Ihc2Pzf*<M{p}1L4CR^DpxH"
    "01V~L3;*>TDc2e~3;jOvCLJ*9Dfts%@dV50>G}|yX5s+&EdSlqLds9M$P2v=2Nwj#$XYEP_P4Yv;7PXL9v|Qj!t)pS76sr%;5isC?;*JO?hpvro7e;7)a$Vj"
    "<qy)m$Q#Zt_m<rP`VkiEEX6h22qaO_)vwd!4;%?7Dk!|bBs20f9xEX4?+ys$^V0_&_$1&Hn)w0D^*kdu>H9C(9Uaaj%kn!x%jp-nA?h;o*7Xw=8a((b^(!&v"
    "JO*UQ+bA*r1jxl8VeutM4FTaT(cR_C{Q|KHlL8Dry!-_uZKdB5&FByTBcZdK-|QX`(;V~S7S_TLxkq^QfBqjo_#_SZDe_=7;pr3t#^5dj$tunZJmf#wF75Zk"
    ")$0EzvHLIx`Lz2VD)R={0T`|+&I;t_8s8@(+(X_2P0ZmL6!O^E;~E$S4mj8D!7T{s)u!K5?(*~&$U7-8{^R=21kN0dvH<P*4g>}U{@^G793&qT>moiVDoXL$"
    "5!wnCBP#F=(I5Txox{HqE-Wj?{__XS{b2eH4L2n3-3}1I*dD*b1OWO987uDppvmMC4L=Jswm}FcMH@pK8y3F(3ils75<dqz`{*z0Mu9#2Cfe}s=Ns5pArlYK"
    "K3xIm<2=0yVGR>MH1b039YJmHEiDiBNZP&#_5J$42nNm`04CAQG&{xa5&0PW(C`f(-C7(R@E`sz{%SxTRpRYW3G@*t?#B!GFWevS3NuCp><<_oEk9lj@afpz"
    "{5bLEuNCrv<>&V!5EwD_0rMCeGvz0@uI@J^^x+`L9wpQS>=4%x`vnOF0}t&E9@qdJLJKn2ydd8X7byV*1N{K@^D6n>*gEtQ=J*H&8~w}7ObABr?%V|4>LT0g"
    "#uyX|$J*v66xIFi<37a`6!hrJ3G@f+`}FD$5%3(z+Z^iU2>B%IChYz}BKk`k@D24M%nrRR;~VO^3DFNm2PwuM;PxN}ClK-O0rC$t2r2{;@dX9;6w3i7==KTL"
    "N%I&6^*z%S63qVq)ZPaS%FqDZ@a_mJ7_0>~KnW}_Err<NJ3kf3)LPf`NYX*(__yO7D?m`q)cFGp!c95p!R`|I>eLMqU&9^7zn<$O6fPH0+8rI}O$a0=MbPuf"
    "%>w(O$=C=R9XY)CslX5z3eW?%I|0t~_j=b8E&&QK7Ss(f<wYLL#}2i2^4ZloD4O;cog4z1@u(#l;Rf>bNTUcR(Cfba5ET`j=1)TNzv?<N4B0FV3q<w{9Lnj}"
    "<t#&MEHTyO=|0;GPy*A%k6FUM%i@|V`{%34_a6)l7w!rn*wWSre;VMwNeZkx`WG+e>+f3r);~89>H0#|HsoUvujk}pF8KW`?Z^Wg)$Anr83Xhinz;h{>f<x|"
    "6ea)pXy&Rx%QY_o;W_dr^b_eW>%sE-{^>mwLgP112J`pD3;s6`H~H=f*aZbpAT?6z-u>gm>nsHjBq+twzvutcE$|UK1^@#x``Pa8-VT^41_=8c4F@o_wgnFO"
    "BEdTe9Llo|)-e9^=>EVsGwf#)@46l<?GYCn9^)Is7SFOe+bIweyamAa*t97F2sRGYKA(!lGTcn#8-K44)&v?P90g1)0WT}*7ykB@yhhp0Dee3wI#(7c@)+9t"
    "*#^|fBM%Aw@y!DD!3^<HuQ&ix-$dQ!_7KnzNAEo&=to`zQ}a&{`}qDB79Z!);3E$Hz2_C`{Ljh^(yiCw&&n3b`a2&G(Iy`o8Y4A8?E7c_3-Y1#ATL7<_4nY!"
    "b1VI@$`Ucv$OZdALgUN(<{8Hq{n7r*-{tKS<MRv@?ixq@4j0}2D*x(X(je3!1_VYY(aQ_^!OqYxBO5*N10B=Y`TONrC;}tf8wfQl`p4WcIN$L6_Wkxk?j8zM"
    "?Ev!R>;y|22-q0(%l{88@BA7J11t052{_x~An4Kb<Q^f=9rWTB2)R5wMl|vvQ}z7;IZ)#Jfdw2j2=E3qHAKKZB+>E-5&i_WAol+aRn`#)5*N_W&+_-%2K)>I"
    "EgljXCgB0=*f0bA;oRUK2=C7wC;Jrj4iC-tG1NErB=~>vZxABf66w+ZYW^`*D5`ENAKmr)In@d8Uh((t#{T5`5Ahfk70MSB<u9D5F&8ZfrZ>bs9kKQg02ajy"
    "<@NODM7j^@2=fCw1|{xe3m-6D857#x4Dki@)4?qm=k5Xx>BaXYFa`e~^9U>(2RIH0{{H~|@9hLALCyc*+(Azp-yB*W=)3|A838i~@Iw$0Ho@A&3f}vpM%C*t"
    "6%bJY{RjX46E{^E0TkW!K4$abDCy(jIo<Bw2mc==CBM-nF5eja(89C5G2rp`_V$G{Bn!`<2I}M%3-$&owh87N_y-Xf$ND(g2mj3y_I2Y!A0pTJ9h3C#)S)ft"
    "<~t<#39sxB!0Qc9-1X7y8Wiyb*A?Vg>kwAm+7{$!r{fCV#UfNR{8hJ2@gfY|cAxOs+T}qD?M*AkGXO==>-8vG6dV@?;^s97P#Y;D1R@|1=U}=BCKw&?=kEt9"
    "2pH+^AWah2->Dqum>(2p92FrC6)N~;?C%@r+e_x~^Zm}v11JCZ-XI4F-ow5Y4G~{UFUsX~f9+rWBO|!%0{=M^IyULuEe*!=70?mbM-kGr_Ym~^_40Y=7DhG$"
    "#1a<<`Xn<7GPTzu_baRFkSZ7($>15>IMX`dNd3Xu*Z%~|^G6_h`fnHr6`;%991p_N+s66o#Q7W^%#`H#;}ZM>G4KHG$FvL_?-bheD>AhsVg^yv1Ux!S6yhO4"
    "*d;;&D&ZC=65kj=!yG2$Y9jvm)(#IqCHK(}>tX&O-O#-XL<~6RJ?A<T<{tnX-3I7E<`T6R=jHJh>JHYosri4b2NfJOpa9Oyw+A-t0}?4w1KZI1#Pto?1pGhK"
    "BJBk0Bk##C>k$zX>(bu4^GM|zISm6d<O)y#*+{+DIr;tjF9I<>CIB9&3G47kEI;2S4D1jCB>)c~*$fIF=aWn({uKrn{=?D+%MZ@;?*-u$zaAy#IK$NQAwlu$"
    "7bn;lCDHBm10TZ~Emy$m0yO&u91q~d3-8_y&%5^s3<=*_EAk2%@#FyO1=$nmf8_!fNe2Vr+(_Ts%)}7g@F&~z_xTDB3;6gm;^6%Q4k-EZ{S@}w`myY!GVkU0"
    ")+OO13+){DGb1|nSMnAm8z9ac^$!2mI`&Qg{S_9=^yKo%&L=SQGw-V%>GuZ=*aO}<5%Jgq<;MF>@eTtB9s&2}^cvhG2@C!V-R=UhC>;4g1Q9bcz!K)W&I%Rm"
    "@Z%K9DFo)vOz-9i9|plT+YTB)-UAQ;>hezyM*JY)#-jcDcMeVU)8Zw=4;;KV8{!_hB=|!C0RQv&{RrbM1J?XO7Wk+b4FdoXIV0cm+#uxw_TkvzAvE><1rFmD"
    "A(Rd5#|Hw(N=hcsDbDog93?2S_4ol41PH&$$U`O(2Jyh<>f{l^I{`BDD(UnNk`eC^Z}uMt_vbMaCBYEh7{C?owb=+8y&?4P*YFZHT<{0$D<{<HJ?`KJYUv&i"
    ">B18NvLGWB-A^YCDLd`s60z9T0|GDQ5M|}v+e(fiKmjT0{sYCg9ic!W1tAL80pAen=Rz;&^?&X=`4v3o-YGyd8vO0+0~!BC8~7#^y1^hd4fNc({O{!G@{I=l"
    "7X!u}`L6+a{U`_oH`&%ADaBIc4hr-&#SH@R;x`4vHS{#>)NjcPH{m_Y289`3$Eye-&;{-Q;QaD3JQLmS1}Go&+wU(S3?bbw2LeO`FR9KtP0Rnu-#8{71<(Uy"
    "!zdje7yJlD7!)@7)71C)E8E`!yXn?$Z_N=k>OdM3&Imv<MHkz(2pIG+7zz$0+-1d7*5}6xD<Bg4@7weN*&rL(5e?++66doI-u*ZO!s;9f^7YXF00#Z_)*L*8"
    "u|GdJKKe`mGDph*H_Er^%waI@O7r;-;Nknq9m>!6M;;~=3<BNuNZT0n(eDmcFeB%^5<dOON#i5#W+M#Z;ej{Vs|F0i$(z+X@h2AK`ReW())DUG6%rIB9N5!2"
    "2{j7d0z=;xC*m5|Ga$O|_)ESH;V$qN>)sX)>K6kQ{qivA0@C%J`}yH6#}q01Eb<yh4B7Mzx)>rC`q2Cfr|#Mi0Nf@_{Q$};93CMLF4-dd>-+m68@2Ny4h;(t"
    "0x>@kA|e1DJs>svCl}@Rf%4BP>?Z;I5d7!o_Q|t2yCfXg2JQ6t2MHJ4?a(L==H>bH3KrE9+WG$}BjyC?_|xyk5eg6%BRAIa4D$gC1oGnS?A%KT&ISn00?g(I"
    "00R=_B{1~l`PuyD>;1tAO$7kz4HFd+0@X<b4g?SW!NS}&>-hn~$>aRn9U->iD%}qYv)~HEDH}HII`8~9>-6lr4FC%g%-{a{;tM1e^a|7l{<hulxAh4I1p^7P"
    "6!{e;4&6;43gYrC?kP^t7S&O&Fz@5)<Sr-q_$Jx_Cp#BH2oU}49RSn@6x;9K5f970LoVzL2!a0KAn+F;;R(Dj1r-&z5hW)5*Z##b$}-eD2CfnP;_k&~`xOKV"
    "{O1(i+pz-r9QDcgJM1q>102L6E(Gq^8JH%~<{t$S<@E+IxgE(HF#Ycl{|vSg3$rZr0RbTZ63^Y}+bW6KM<fi>8yD3f_yYFi8A1aE0@L37@nQKE{2w3p11$yO"
    "4X*Gm6yFBtwC?H#&kMuTCfmLmAlK;W;RYr^Ps%L=?*!HG67$?59N7!x*Db#HE$;dm{_zzz%l;YP{k;j`8Qc-g1?$`E{V(~==^F(R{?7pd0Jt19_qqh`?l`*O"
    "H45qX*eUk95giQ^4g2CI9QMBh3@+xis`U{C<o^f+3mPI3)&J4L<NqoV0s#O6HSQP3&e+V``5oUGA~yyRCl~)Izam1{9Saz|<yJ5IB>3d>1P=`DB+U!k01x?p"
    "0r%_P3-Av1JLm=I92Cb60rnvj&I&Z`0PxHYGra!=_7*1Q=04Kl5C`tq={hjl^u`zh{vYPp{qye7x!0=t^eGPK=GpWpGAjThG1vXj?du!e2G0f<u>L>#<;w{G"
    "CDip96#d@}_ALJQxWpa_^UM?<Bi<%J2lf}zF&YIo4FC1+@KP=M;wa%&<1ZiO&*uvaWD&?Q7V$*&wE+S7%<?Wl&lMIM*)Gf041xJI@3agGBKq^^T)r6J_XybV"
    "*Hqs84dMJ4>@@8kMi#vJ;%u1o-`C{VBH|(8{N2+i&jipP{_DItG4|vr0}w0!*M8|3@$elcJ?in;6cFF&2Db__+5JJ`s_Ewk3Hb>F(DDcS&z`YnAtOD&@Ak+w"
    "-o6(c?gA9(4gBfU?F<e7)7|Xz?j_n60sR;q^fLhP*bf&AI12g_^5F&iulV)q#tZ}24D9eZBsdN%9;+_!+4&vv$H^BA`>q6@69M<tDLtfK1lK7E5fCxB2?XK;"
    "$yp>bUm6Y!H7T$&z6c5+%;^<P_AI#|i(tqGvO5!Cx;sbcx+vB`<P4Y-vc&m5<=4*R{K2OjCiLyA=F(F6^7H%m8p}!|R@Y6`J5K$&M-klStn3Be_y-jN21G66"
    "*9FSu@@wz-LE^WqI0`Er<RL{jY~XF!4jl>A9Lzr<*91uh3->Ti(CfhIGo>LI=mI?$F2*Pu_$4MM2N8iI!`k`uE9Tnkk@gJOHVWF=b1RNM{7&i8B-YT`z3vy_"
    "3{>g+E$Gne>IB>D#%Smk+yI^k{B8dYMJnk>+12YK%L?@8QoH2$y7lDhyidyc5n-Ei{Od8i78xKA+V}xHyVgtI3X1dh{NF$8<|*Ob^Xdu;=%_L5)F?v)8Q=s3"
    "C1xha{1YoL|MKh?2Hp|fN*=`UyRilY2Av5W2k0LO#SbsvKrsI#4l%vV+9&!*+|Mv38bduPRv5p)+tK6s*!(gI-7Dho;z>m1&B^)>@ax#=3>mc7)Sm4R0s97)"
    "04hM)BkHc}91b}3Rm~w>>@a^V59u=Z1Q_Q0=KT#6Q4uWm5i-8XI|%m%$<h!CSSbew77R7#D%`vuIoJipHs0^=#P|LX{_mts6|XJf^zytsG#)hX-8%>=-QGeD"
    "G1%AIxG_EJ$oRKYuL$WU%;H8V9Qzdt$<p$`(oH$?==cfs>joL<2=o>D-|q<h@dVQ%0H-4P^e`AKFVG_Y1P1l|<^l}n4(8ei4I2;l@9gH_F54;+91j!p&g3&L"
    "FB1X;FCN)N+6L#)5c<Ow;Opou8V($|<CpsO+}j9L_6<Cu^A9%M8XwgSHxmf|&(rJnEW^(=;qgQ^;TQ)5vDM`J{2vbs`91DA+1i1xO%2=t*)0y?=N<go=K1#<"
    "=}q<~$|t=W9SqJo?*%&vyg&2!?FBCz{yY9T9ku@q@UAX8^alj!?&l^P2K)if|LhXz<OuTV83h$20zymoAy?%k9}c<*8N2ZVO48cu`UBwn7TojrH3_#&WB}dt"
    "#rP}@I0+T>x=;%j030W6)er;^5fjrgH1W>^*5&*c2HySM>-RKDE<D;R_{ro57fk{q3Dsv8Mj1i(7ys}6^ASG>zYdo=J0$o`0J;Lu=Qh|MN7MB*Gxxm=p8fI("
    "Khp*7;tt^o9v&kFJ2&*Z7woP03=$Oc>i$X^=N#5t&kVE-^CS@O0r1lb#q93@6zA*uAu0^ds{%&u^_wHkArl)FGWI3C4*U7|81z6R4LbMS`v&Rq^gRFV1FicN"
    "+s_C%HZD#E`t%inDiP%Y^Wy6N8}sJgbnP}T2SXgyBNHC|3l$^tiP}xx_xUsm2OB{nSPU%)H76qu6x{U-3Gp8j{Rp%Q?-t6_+U`ON<QCxvG29l_`txHe&m9od"
    "={hF3#IXQq<pRhj8>RJ5x)L1L@f0#l1`#+V-u*!(4DGVuPUidmJP7jW3&-2myEs|@6d?+O{Z{lh8{-h%(AG4|+FkEJ6&>PX4LRTuJk|hz3<Kf%1m4!+@zD%;"
    "0{{T*2lu=RAM!=ar`-1lC>9mNC#fMI^VToF;l%&rFBvoU<{Jh7JMsV(GYjg*T{OV#=`hF+!R-{X_4V#V5Dykf0POr4<@g%x2>kdZ<Hh6D1xVOVQ}{ssA@nNY"
    "7WfAH=^N_*LDo$S5#!)j#S`)t^UoU+>Pkk}3Cpe>30Be+F#h!#4N~YV3j`_VEd16a2PnqZ-6!8OK>6(=y6O!V{PJ0T+{pU?;lR=w>?Q{V@G#qLM(60q{{+gY"
    "q6!xfGXfbmU(PofBGTS7zEzDR#W>FI_ovYEz5yd6DkJ|X_6H3K`|Zds0oBQ%?+F?}-y;Sv;rI(JuDTZd7Sv4<KMxJx0rvYI_4hh6+%*O1?C{q{@We67x7oQF"
    "=H>hQ7%|=q?)@{<xHa?E_vF|dI1C-d#;auQ;(z}E(+>vDAww+R$huq=+)4fooh{KAPiE-v)IA6cA|mh@y)E?jJK_mI{0kiMbSWXjG$P>!we8^<#=!NlkoV^d"
    "@tyw*6cf2v0tMC_w@2SB2<k!e!2I9+p8!U*`Wp`*BIhmAVc|W2PBY>1N)iX_H1qPz6}R{L+Bg_O*qk%o7LYKs{s<flCluw|2?9<Ct+NBQ^IZ@h6)&bG%kwed"
    "=+7y12oz|(zY#~r%?-9CP5%=X4e<UJDkjnn2o({)LhC`9^q(lpEix&K{1-Sw_1IShZ2BL^KrIV7G#y$&3rXSpN3syx8^=Sh04^e-J<esjJPzKp3=t9u{jv`0"
    "3^M`0+Z)~%JM*XR8t@0y5#YWyw<Z7E>kaz5#T)?n8XHvU8zfoR76s7$l@jeu0;w(2{P%A})#~vYG8gj@A1oBqJMHdC{3aLVB`Enw`!F*24b&d*_wC+J1PI30"
    "ANwo?rva)GBtykirxh*^AUe|OLFfR%p`r^F<?bKq1snqn4k8cU<<~#v1Mv|tN`W}5;>AwmB?>Mo4(ROw?hf-13p^|a8Yv&Y<K`Pl2;}xR=)eEY5#~H9>M-qj"
    "2~!opBGbz;A_f^I=NRn*Wxf3a6dN+R&i@h${2kBNH0(gf{|oy(>&6E6C&mBt3(MIO>+k;C+7<QT-wY}$%s=iV<g-LV==|3aG2Z3?_1^$)1{xl{`9AW`2fha0"
    "2-CvA@6ZCQtu6l|_w>&$Ir}^l3o+KyCiZU-5allk70<Qp^u)FM9Tpk+6XpBN<j3snvP~=MzN`(d?<D>G-+>e8(h3Y9NAslS6V5Eu;p3+$L&Q=f;v_9sKj|;;"
    "((tQ1((DEsx$*VV4C8nB8_2N@SN+oA`!YDt7!eRG3G3@rxkk**NCtWBMg-IkNcsECJU8qA-aF5<%KiTm4mvp>E}|NRFd*{d3HMB~{?SAJ1{oL5DsuM<8~983"
    "#1NwDAKC8r4=3BwtJP?^k+LEW2dUiq^B&DAy|Y2mWZN*t^8)827#Z<K>#Ncy217C4_{1UTI{zf7yf3kl3K~b&v<)-`UQUt-Cgk$pBb5!<?*<x6#s3uf20i)G"
    "CENip%GMF<GX2XNH-QmQ_X0%CFB=E#R?+17Z86aJ3kfY0E#U^Fng%8k0{70Yxd`v;plKQ!4)_lG7dzF$?8CvW2oC1x#P1(l@jln~=rsouCg;`c4kk7sMmJ2u"
    "AN<gF59bUB!ye$+PaCxSxfl@M6DJA>+up$YEy?aI`q)1$`2$4n*6R@x*i=Ux#}O3<A}Ps@3DOTAD*N)g`xUL#*UU;H?+_*|3Jesh<i8&B>?i5Y#O9+UH1`hY"
    "1smIu;_>bO%P$BD6#f&^8670#GyVtxjVlXa)U*ex?!yuS*#rVGFZ49x0}T5U{yo^&Fz5FhDG?9e=rl@U<mv6^z~~&b%P_(K5-|qC;yy+GCHn6VJq_+IBM`aj"
    "?MEfE3&{Z-8ypBo&m8VN8Q1jA_X+A2@)7yUPumfh|07l5;wT&uw)4X)0u1*05hDlo9{fwr{l;CY;RDc9=MD@fIt{c9Vg~RB`O+)R92=_S#_!An6t2bH;Py5K"
    "?ymy=NYnNS>>}w|GON(<^F-QMsOkhM=uEHgL&@U)^a>^B|K@=oMHv|R3?%hr`a+EU?B)VA_0a*~^acbZ%gNyd+#($Ul<ynu0yg1E$@>_?(b57y!~*K(I^Pc<"
    "DkbVECfyS3>%l250OMDdJ=+5!582KX=nG2eyWsd83n$4GI>tEj8X5N54>j!nz2fZz5h*-+-Z&l*)Zhyv1HR!YCovK-9|*G=^!pXP80ReR>F)~(NK`fH+1(dA"
    "ni}&f3fRl+_x$`IISXSO@aXT*;3%N-J=4}b)Fjm!?I92G=P{StC+7I_5*T7M<H+zZ)DIpLM#Jq#@nQro70LlX;UWh8wMOa$5CH!h-{%k}1o`A4JRele%{m(?"
    "@YB-*^z^Lf_2K{kEi(og5&*m*G=DEC`_eraKrapVy9hQI5eN1m@Zdz_?JFwv>Oubm5b@N%3HQJYDKGj9>)sLd@doS<{KhWP)vgQT2>iMF0u3zlBpn3=;JU98"
    "uL|U&(>Q<aKKd6&-T=M@*mE4_i!S8;&*7rj^6?t{7sm7n_s5&vC+HEG{R*9}{H7gH_9nM7Tp8qgWB%H!Gx_2V3D&+ey#4jA{{Y?#%FfUC_weiHGqw>eAG(s="
    "(FOp$DG5d*USHSr%P9Bg!TbaB*wGbD5;-?RV&mTzv>e|W-W@0q*+J%RM$IeS8Wh<;$!9+K=l#SeM%?TlwmQ(-3ito=3;YfQ?fdIX#~MHhJ>YOeA@)ruF8oF$"
    "Pp>NC*cl!U680wU^A;Np|FRhvwc&~^{{#>Z#<kTA^=JuNqOGUEB?Kn&HuC)oGy)0OD+uTO(I4aYPx`v29{B!Y5P|9a8Npot$McxXV@ld75CT6}9v9pO^&rO?"
    "4&@N*71H}73F_iTBwAO#Lj~aU^Rxh4599z4)ob`6)geIZ?iU#=DJbau|I6+U?ZlwuBJ~Cv<m{*k^GOzV0YnqmTMhLK-1)WlvlsjTF4Myly(8G(=n(_p5yw!k"
    "0yX^>-}%rM1Qsze^gPrA5grr_Ap0*G`{^^{7Ct)Ge6PR8Cv5KTQ}gx#G|UJUT{X5P73vJXD?%D<^5_dQ-v1gD^vV<MEzA-f-_#&Q(>CDu%=0AaFRcz3-uxT-"
    "bW+AFC<Y;#7wgnd<3<7E`b0H7^A;)!2i5cm@7okp5fUB<<MiF!8x$4q()jJ63_Akm*|iwz`5q|*-YCl-@B#K32^SyA*B{^cDhFKD9oX!!A^)=f1KA1o(I62P"
    "B__<<2TJ$&0|n6R0}CAm{S_Sk@6sp?1=lDP>F){s-rs)$1}GpQ{P;B5&gLla_!<c_COGgOC?fDD#~eYc4Gk@=7X+OJ&@c4Jl-)I9@A$+h0QDjm1n$o5MLh}z"
    "87{Ky+05Af{y@;<GDQg))fWcN%<~lb2H@5)Ckz+l4ipme*(~`X9!=2dND2AS&>l8A*c=8W<=gQ8-{|4v_cX`QEb<86CDjN8HxdTg%Nphd@bNA8&@TfB`Xa9x"
    "OW6P@0shu_9jrITF12db{G$p79x=-sKG*~G76Pa91_v9@;~galwkJ9N7|5x&94A2B2>+%q1sN#x><b+k=fk7-DlGG|AN>yZ-T%AtCp9A$_zo04*A(ywJYy0e"
    "3l~C27yAYPD3|h2u+;?Q$@CIeD`6AM1@y2S4E!+h`VS2G`~=?t=-6NU1i?`@;vMz-6YL28K-cs986eB!7|!ZG_wg3;xd~<H)9>f!MLFvnzYNpc@5kZh{RJZD"
    "EX4%22+Hir6HfUD=-ngT_53a^OAOc(D1j3oCfg4t_vJJ2-p%vnF#shC8(8g3_C5|C-eel?_Tcus2@?Bw?j;!i?jjsP&laWm>0~g>;Qa;&C(7vC;5HHY_U8Q<"
    "<}C19B?k`;5+C{szSh(~(E;7Z02}KB9}_F6J=MeD0~sd=E%6UEVgw@`F*xw-;_w9N`U>;#{tW8i!K<U$>MHNu%`3_6E%OWy0?{1m%?9xR`yJ*N0-XLE@(lal"
    "<O$pG^ad~A+R3#Z5Y_7(^FBKV_N4Sa4>1CPGT-smyU7^gA4VYz1<^1CK@{TW`xe#&1{ygZ<j5HQBp&?z)9xD*XDuA*#M2YcyZk25`vgW6*8Ket`YSLC4&3Dr"
    "0zOVDyW+@a84fua4Jjhy;KH>H7uWx;!xZo8>ILE_?C&$`FFC^q8Gi}~03`1l8UNo%2_6FX*Etdc`M)+T(h}R-=)U$t;SsMPB+1P=RWLCc=)(#S0oXSUE&K-G"
    "*g^9gHW(B(HxBK*%t!~%;t}Es&dBfS5*N$k*C7=0&EG5o?IPI{`3Nx{-x1jeCie^_!1(JVy+7j<1oIIUKhH1R@)u3mxiQ-h;JQcQ^C8|>HnRQ=L`wtD8|Ek*"
    "2JtEu{OBJt2@4O*5I5|i3Jlfk9|Zx|0oP3J-b4P;+PC)q@(>dfwA&QV-sii=3=te558PnB3JnX}?DGHd@BZ!r7xC&<3+((c{sXfc@CD;du<;!j$=eYe2)+2c"
    "9I8(TzKt*00rLDJ3k*vUP38;*R0a0i+YAOSNF*{r&F9lT2ovoJCSOVnA_Md9`{FF=;0)XdHT^9^136+n1AmhQ5(4$*7X~96EVjuT$N&in?i|eM72gO50J#tc"
    "2F+j#<<?6G_{#e955*o&qzfDm11_?`7#<_{0@$?v?Yb=xJs=7#IT!gM_&p1|?qTTHD?VEfK>08P3?=UJ2_>;G5eX9X9aZEi&%f#_@C*3e|1RR^P8#wAS|aS7"
    "GqXz7ss%3@+&8%}&M7WJ|Kap67SjRX>E$K;4IJYPvCIh*zaHc6-{t4o5e)z5^Y*dM%oNH9;v*^oKRX=e<@M3?E?B2C%Mb|^AFmk(%--}y9Pcn6E#V&12gD@}"
    "sM0(N0YgSK^B4ZYo7TZQ_%|v4(;D#ibp$M*4)wtcj5Q<__u4uzP~c=P`~I5H#s1I)oCOWp<Hq{5)DqbT#R2}l2O7US(-z$4Ei~)@<MZ`d#W>mX@E<`$-<j%X"
    "qw@F<5iBYN`Yh@*{PYpa4>U6ftFz4=1?4gJjwYAk$lK2V^v3@x&=C*z<SOO~;}!G{Cg|hd^U-I^{S?K{$^uxs74Zw__YNg1^+?|-6Y|S09zV$0=M5L*Qx^|3"
    "{N3x*BE}mw?TPa-L`@sQJ43kb#qtg1_vO-o5Q4YS9_ky%+`Q2d1Lr;E%_ra{(X%j!<PPa8$RY@>QveqW{JqZl`V%PF(|7|N5zYt=F2g1zzZeW8{Tvwj(n$aG"
    "1P(K)_bD^a@$uji1sgab3NkAd@%P9gF{>Wr|0K9WCF2<!=(h<DFySu^^{v$A(;wtT_J8sF-wOgW2p$&mFCSjL_x0Dx`w<1-6a5q;1tPZ!{sBhf_Wa<stkSwM"
    "_UgazEAliM)*Rx`$x!3t92Xth;^aNc<`x0r$zBl;^F1s6_(3|l|4#e@LhnDp=g=S)H}?7i(HZ^e2m9njz3;&AI`K~2&JWT;+a3bvC(*3Q70nwm%`Zp&4I0%5"
    "1|uc%2-OWc5(4TB)F}%5{qo=y-|`gofekPO4CwX?4HN+06Dc(AE*IeV8}jxL9@r4<4)yaD{2LP>^Z)$%^APADA@=PT1P}uq6YT9X{PW`S`$+WZ<Ja9G<n#&l"
    "2NDwa-Ynhs0n-Kg^Vjnd!~4|x3>E<u?d>%H=kC@4>+=in+X?v=D<R*k5(V5l<pUljFVh+j9VH#{@bES2E(-uc9~%t!?%3$<JN5JX7!;NG21Ei28on6MAS?|T"
    "_ZjU0`Qi-g_}%+44Hn<|)fv(nr1Lb-8zltz1Tq&MCi3*`<jXS+85_<M(DMlO0tD&T?ddw)@cZ*h?ce4ZDex)l1;)Av>j)d!v?&(7!tCKU)FZzc4L^Sc1@jp#"
    "-U8X~uKOV){rkvk$=euQ8R!+!@9y;{_#9ci(>LD>)l2KNG&U>4Ti!7S5b?DE14`Ek&>I>?L(&b|ye{EFHZfbl-?ab8@9hQ_&!->!4Ib|WqDl4Q*b49a!`e*!"
    "F2(U2HUaMWyb}==-{B?Y$20=$B%uTe9_>km5BbQ>9m@y!?<ndb`#<it@5lA<FCeV1@aomg3Hv~(;V-|@s^IgcB<}6<<`6$8GaoJZ(IFQ_0sPPC`XcP+IPVB5"
    ";OFAyJQFr3?c)L#^6VHB>ni9E<GK*;!~Gb~_#4Vf)(#f+;~4MX61yEC{Lz>LAOHf#;sgEc`RU=#5BUE3I||YU`=#BeDn>o&0RQn45$YPX_8qnI+t3z2Cc5bh"
    "It}w0DHN_4CJYDn_bvW85y15&1LjmO5he=VFh5qp_vHH}-{uwX_zETS4j?n^Zl&EO+N;Jb+1Y>d5c2{L<Ql37<HKVB+swwt^CQz2)u-O$JUPbO6({ov6R<@K"
    "_8Hv)1ojH%;wdZq4j>569s4Li+~x5Zx!&#dHyaBX&^6K}#OfMWA}A&N`SINA-3Av3;`%-98|@4;#}R+C9Tyxq4+!+z3j6W{&9@>s{_@Y;6AbnhA-&E8C06t&"
    "`yBxaASMv1=K;tE2o&qq#YYA`Pu%GqGa2+CEAKY{_Tt#W7UxY3^3L!G_wV>NM+HdR@)8<B1}!1~Fh}$d{6GB*3@aR99O~y!Rt*;d%~0V#=FTbG1q$f#-?hK&"
    "?eOKp-0~#_@)Szu;{6T5ME~0c`UwK^ycZTfAQ4E$_u$_4@<9?B83^e1$0qCw3jPT&72@6Z-v1!$3>+$%?lA)j024slG=I$vGX&ra7%a&i`pnfQ_Wb?uHaX_<"
    "(7-}W`|AGw13e($60Oh^_}Vx=vE~rJ9Vq(K6#f*)HN_|1EYu0h_PY}H_0tCI`yJXG01cPY00|BE{k<@Y(<DOsKIH}*2k7e@111a{L+%l&CILLj=JV_i^GwX#"
    "H4P#HJ20W;6Br(-;sopC4ac<TJnhWK*$IR~8^<^cN$(U0vK!v;xd$6KtpiF82e4h$Oy$_y1xpD#P2x6&;1L5~ATb5KE&~^rEf3&A_V5hy56LpX7R@2lCJ6`;"
    "%30vkm4Ort75DfK{3h5U;>JcJA|g1=@+z-q9Sb%Q4KzIx`2r`_<=XQmBhCW+@e<=oAw?`07*5VHIQZ8xBR?4>4b<~BLH@7H_RzQb6YcjT?gZ+}JQvql*G3>8"
    "5cex0(hcs*FhBSAze4gJ{MREW3|<rNKpGcC`xO=p<qx|zAqEWp8xI(=@7v}p4Bt7|?f)D&?eN_wba&6Z?fvo!MC;(@^9=pu^Cj~2#|sVs|KS(j?@Rd|vi2eC"
    "Bf#Sf%cun-;;ii9_#X_U3MV<${<zT%$KVeeFVij!O7IunP6qDt+0_Bk6#D236S&4`Odl!^0s-zT4Gw`23db7v3-IyePWlQn7~j3g+c@*`)A$NX!x-;#4lM-H"
    "*$w})?IGql@(<7(`2-jb)xzfH3dunL^a`8@7S;O}E6W}SA_^t(am@@A&f@>J3<mHW_AL_S?G>2fy)6aM_wUcJFZ;`$AM!BS^x^FR75W9*02dHWLjvytY5Vu)"
    "3De``)(;Ql`n~@QMCSM*{{JQQ7Vzu#OVc6N{wCMK9xWUS9|zss1@B0xF!<8T@&y$(_96PBmh;Fw?)~-%3Ge*~u?M~-rZ(71lrRJb1QApcPV)f?" "?iR%xZWY<k"
    "7}DHJ+0F0`7&JBDDKYK-QVId`4(AK!@)`5|Ei1wZ9y#vv!{__%5!@N%;4cj~<F^CS9S8=#>;uacCK)IM8aw>-`S~U98xR6tC;RUS;OPP_)Be2%+(E=C^x6*a"
    "2tnc(_UhAP7X`i1Bj_z3BjyzdBL(T@1LWuN<;fo3{stV<?<fK21M?Z?(f<o2;R7xu3_w0AIREL)5(R(f_8H#|2J!sz1qmqyJm#%LIw$q<_`eAg9nvTGBK8K^"
    "GtK+d7z_pKAE-9*91bx548i+7GxXEn3)I*lNwVtc{`?u_yc^^oujvROz|DW@HPtcCB<KeO7XbqM_q7uL4CoFG2;&6?=_v;h_r~DhDEQ&v@X-}H1=IRB56brg"
    ";S=HJ*0U5AAT&VFEGPjOCH>m({8;Vl1OC+`76M4{{vWJ7EIBKx9t#c&;KBgd@6SQq|Be$i0X6~o{_+v}>`dho=N~XA9TMCM1?&*?^(xg3|H>67Eeb*A>h2Ej"
    "N+sbA0T=k@_xag068Q+`@AnZ1{tWt9^7`;8-2*D%<{}azwk0$NG!GNEwBs4y_P4Rz_Zkrb6A}~gG$SLs4GFni&+`8r_8K_qvHIjdrM$Ql$w$}z1NAn%I4RuO"
    "7_izvT<!bQS{La14%OxX$qya<(+$MxImI6I3HI<2F%%IT^9(lR?;M^X;aA7_@eTCxOF!-y(+3DQ1oRaD+y3VT;`ac><qPr}^dD9Iy9wu5qvpLp5AOBv+z|;l"
    "4d2Lrl+xV*2`%PA-A?Q4<G{}q0J94T<4s5y6XCP=Q2h522@qJo%M13^sqGgqP#Yb~^6yFmAOIZ9O$7@MoCa?1`s3*42lOKH6fX4Yvn}Bc{T=ZF3Gno)vk}uc"
    "I>lBy1p*xB0uS>j9IOnt>Du!=Akxg~B<_F63HAi;6RQkW9xm?3%j@z2`u@~ex8^f4z3~<w@G9`g(=`3Z1<mTS7wQG`0{zs`4iy>Tx(m+*{Nvj)6(kAf3IZzd"
    "AH)v<Rm=DIm;&YR+t@Cs%o8*B^H=%=5Ne?*9MlyCX4L2xGW*f1@9*jg*9Rmq_W~*Hrr6cp9sTv!q9!Hf)DaF13dIfM2~%9^+tvL7;TS|G=>EY1%IpdA0tfTu"
    "-2ZFTDh({xCHxHn<1SqAGV0mZ4bZk40s1ENG)$`z$PG~h;r;#(6AL@vyS?KbyT8{3)bQUS_2u%s&kpGF>D1=Y5#0hj0qh(g5fbSEqW=0kFU=%+?=uwUuH_~{"
    "jqK{!>DL@8>n7Le5(&NvJly@@+S?@&3js;<@7)92#{@m~@-6c1Pw6EY-zUcf%)rwr`tQ-y7qtuyz51>l-QzjbU%=c067?%Q`tjlYFjxZe?%VB2C@AIXD;@eJ"
    "EC8(+I!Ye@6+jRu-vQ7U)e+10CdCUhN%a;02Gj`j68GHF@%ru&AMQab!UFBa0|o*j1S$|77eF>g3=${A0LkzN;@krO2DQH>6z}`<^isCwBo)^Q8b#9p@h1@$"
    "(j^Ym)};RefAjX@`ui5q3mM@c!}#d*xeC%p6EnioU+pzn-Npmm63Y_(pRo`OycIvw%eo)5&F(7V9ZUKn0vs)Y0ndjP8YsPc{RR^J`z)XEAr{fY^&zgN5&BRR"
    "FP85)1~Ew+?;<q@%j^R1<@ju97{pQ8?cSo%{v$mk;S&J&@jDL*4+EhCB;Ex<IO5nCF#P=R(C#o1GVj+d?FZUFC#w)94E-DgN#o)*_TAqQJ{jm2@J-u9;Z5uc"
    ")j1lg^b2_a?&PcmC?)0E<53&#M2z<!&u{D9FEIuj;|1_jq!$qiV-(2Y_|Du4A!W`xH}Vl2@&Fj{#d#*|E)DnsQcype9})dp;u5*a+O-_31M~(o4kuit?&2zX"
    "J`@!s1@QsZJHGe7+W{fh{I?Iv*hB`Nx9`V8*FU`o_cHbV9s$kL2O<at=H=t_@F$|-<OCGzrt;+d5gS7c^ViTu)VB-X2n6NR;~h5`2OcE`_Vv;c*9`g)I?foz"
    "{t|5l-c&->#^z}W>J}FV;}8me>=hsk4p{3BqD=7AIzB9-E9<-dN(IRz1mo%ft^E}e=p6#o@j=`e;r%aFB31A0Bg^aUEfM1S#OV?9_2l*~(J}`w{KE++>htqt"
    "7ZCi@0_z|G7aQZ}`TP#d?ba|J;2ss@9Vxyc<RbVH?g8XB1`O!iJQ&mY@DI@@<Pzr+Cqg&q;}tsW+#T^c===m8NEgXFEd!+nG0&tD76jGW+xZ;qKbg&(6<Z)8"
    ">$D!-()!!(&I8}qCqppv?irZXLh0hrG8u>JDk?f5LI~3D>Ink&)gl^Dxf)yKavnwJHSP&Bw)pO5QJ;U%)70)m>?Sh?>L2v#?Z*cA0PsOJ3eC;(<Q4P}zVPz~"
    "$xE*w!Uz^3@(4inC@KUFD7E>j0z;?9EjaQs|Mx=dFYy4^&h#znU?TbwSqnlL?gm5D0qN>Zy7sT{XbNsU{vRyj_7(~_2;v;=L)f$+!RPi21YF$iHuXjx;R9qf"
    "RcXk_-}FW*5dE<X1P9?iD-|BnBOV&`69y0);R7;e?h@HO;^zY6JO&5L1Qg`a@9FCOzwl-J1^xf$Is`*B)!XK;DJR>O{P_b=``JtyIX!9C9`+3Y6$T>Z^c>;*"
    "0rmE<$=wIK=dIMk2hk)?A--ez{09f@qyy37=KKH~2{>Zp``IJs?(P--2O+!D(H9p`2nHGa8Ura45JdPBH|<%YF8k&W3pXhaHaVyk$PR(%7exCc<jNZ^)c^h!"
    "^DngO$Oo%w%MbST?(`K^CJXJ+;r0~?G5-p^y;r5^A`^V<&?puH;#e0QFUs!eEUYFS?;slK)dVRKB~{Yo%n2JpBQOod3(zL?Q7az$z~2W575(h@5A*dt%x}Ld"
    "<5@KW^xZuV=nvs5(bUx1Dbpj<oeSX@Y_<d50yq8V`O*~Wf*3jz2?rSV*Fg3DMkO1#5D-fL1@IC4^#DUED%Mr!=*#xq^Bm&)v>w6=`w2!XYX8p<@ImegBm!zZ"
    "%G;<2^7bnB?w=4T-1s8v9rzITPu23x;?XR~FBQGj83^&@>*3k@5(VeY@X_?x{rn~a63Q#;w@^<WE}in=x#<bl3Lz#SkqQI@9_StTw7(u98zlPh5$g5Q|K`iz"
    "GwKBY5YaQ})9K0^DH8n#z77BZ?w|hz%^x=uVIm6-_wv0M4Ez=Zz6R6<^E>766!9U&G79Dsfm}f72Z0ti=hP>y)Cb|b))v?K7`F!k1o{j{E8gDkF6jgGB=Z0D"
    "&KngG2A&!^@6$RMJ|@sA4C6BZ^9?2!9l8<&L<_3`_cG__^3d)&LO4A#9rd;gya(|>)#l5|<K_$E*z^d^{`LqD3EK}hz98{F2k-Cu3*hA6^vm`M+~O`9AmR50"
    "1q0tA1v(WE7We5O?dSvG;^_hS8zRf<_#Xn)<IC*y@)!m*_}&x?5G^466d}AJ4G9_l>lqmC5(+m00mlIo7xc;*QWNP3)Z;bb215rj5%dqX0}ad|`WW~nCLRYA"
    "5eXhF5AA_hC6y}X55N}L6cy+duLs!y_Q1~29mgTs{LJVL(boVc2^9jx2j1l3^8SI%_U#J-AJ)<wDIN#x{tyAv7QXuc2mJ~r=P=hL2Lt{VAsFoAFDTLo^(YJa"
    "1=Q^j5a=BAAnn{81?bTD!4e_t^&z_nB?}Y!C<N9D{zEPY=q3;np#SOY-$U`@{|)ad<su9V5Dx$e@%HHe140)HH}L!U*#G?zKnoM{*&qcC)#&T}(%A+G1{ci^"
    "2?W;puJZ~9!7~*h5&7yQ+~DU0`~6Gm?H>mi03XfY{r)Dy_X-}*`8EbB1_~k9=j}r?5+N-%`z!bmFyy%5uleyk@ao^o92gKL-@F6r1o{mb>I?k_Cph)u`vwE-"
    "EZhsa&*SFj7!lpw1__r9>}kjR{XxCE`TAZY_cit=D*Qu48s@9<+8`?pBr-z@2HE-_``rUdIyfT-Iqpi^xBG1Bzr7&SD+m;U&o3z591GJd1W{%6AmtC@|KacX"
    "wDB>?@9w<_-#RJ9<?kPyC)xrG?%xUJ6CtGZ?tk*%cJLMcM=jx+!Wtq31RP2?|H-;v4-xAXWdYb0yBt6+2JFi{@AeBKKQ&YGocHVa@E$7x>D~VI&Hou%(F-f}"
    "-##wg><!l`xCsJBDzQA}^eWf-*Tv^YJnl8nB?HF{+zSc$1;8l)4;kcF1uGGq?#KTE-77Ev{SKiCn(yMZ<Rl?-2k)IQ2EhO2Y3C8%9Vs6C(!cvRBN^pC?C{ha"
    "KO;ZP=NH=D%+t6n1nloL(E!WL0EPD7DdO9p?#ct$xHcB$nl1Mjv{n{E#v=GJ>byBF`Q;<s(fzjqQ`_zd768qq6COP3>r>_568qc)3BRcqVo2#45cl2#?gZy2"
    "vJvUB3qTGE>BK7j)C$G!TMX^-3NZ=+w*b7pJ})m@>=zZIK>p||8_p^vI1GOq7z6b$<lOW6#|_%;zS%D8<oe84_7c0aVFhUU2M@-dQyBfnJ0tJT8>t2W<rhjB"
    "TRif{|1{&%xu4-ozq#!m&#Dpv%lytl2i>+b5j0iz&HyAE=^NcaLLc@C%JB2#AraFa%ib3!1SIVf)YWcG2r=JDxfTk!=h^`LJ-Oi%7W_UBLMZnC;PKiMG7S_>"
    "%J<DFNgcxcEdCDJE(+qu#v>61G$|oC7Uj$=+GyMs9qUHm?JN>2_XO=1O%o3K1j2vC<{j<%I@!zUD6u6in3J|<?*8Dh8{+HWCnq8r!Z={r9TzPS8O^-a=lLh6"
    "Avn+Q>DcO5FAsm}UZM8@bu7-c(9;Fh9hNfYA?TvH6cXdtNc`g<|NGN37aA0A{O11+1g!Z!%_=oS)Abj}=D@oZ0}}1h2>%V(F|x@pOFrtT?(#GaKHTpt@-yPT"
    "zUK|>5DN#M{|e#o<|6eb%_{5K|0B-L{pOqL+*BAE|9|P}8VTGdHy&V0mI(sd;Wf`$f)^FoB+u$3C+W!!VFU49(gn@!#Ps~GFE_uMP|g6|WL_F#<L^M{$)Y6B"
    "7$5vN-pLUY)#4tv^R2<zK^`aj58C$j&F{4mCm)jfdLu*QEWii{OcKHrL>U~-vM-$e!zIw(yv<jZQ%mdKFdZrJEI|^ypxsU<q4)~g5#Kw|oDJmIDN5)@&J*n6"
    "+8pdB!#EKM&eA+b3pC5T<Y%PFsObrz7T`PACl2W#5CT38?t!!|J;~z3rK#=;0sn0;{ypjn!4A66SN9qSML;6F?hq==(GV00EB*HdA^6GsAKxPO@dqG55E|rx"
    "E4Uy31Qa3M@(^7cN&g}JA=w-tNDkcdA3+c+-WWU?-SPMh-vJsD3Jm_j^5xqlP&f|kF#Xu6;w$qF_pI{=2^S460}cKM)Gj3F!^raw+f(h~GYSSN6bL^JQ3C!L"
    "TrD8R8`m9J=-xCp^WzB*8svWl`{&%-)CCU?4HxUY1i%CP8p+Xj9sjo^vHR&5;?Q00UDxI?_z&MiKHo+j&I!^^5brtjHx}O)1wG$b+M@^$D$2~d`PAO~KIjw0"
    "CJ+7Q6EiW{{uU%Y%yl0nz7QuW3kDT0*DEFw{u&M*?EC;iCnpIzyAL50&FsV<9pDAn>EqfD7b!FaV8WUky|L=f^wk*y7~FyG%rXNQ6|t?oY2GIF#y1J32IxjM"
    "Cmt>2<^kc=sr>~8;>=HspVkFp%?dEm1up->D;f|3+a%a5+Y#hC=|d7UMoLWi(kPEk68iw%yd^{Zw+-F!zunp+%>MK`-0v>k8`%5l_}m2{H1iu89NZq|s=u&C"
    "zRWu02ITV7y&IFqS}PU$$REKXxa}Pq`12IJ+8NK;K=Uq<I@KT?0ruS)<>mC`CN{3+$2<c{1mp)c6#W|(@8R>L2?a0X72yRw?|%o_(e}2`65{6TGv^^DxGF0G"
    ";u+4s@fY#B9pBOH(iAWL0p_(IMJh)ZEjH#k=<`%y4o2Qb8Z#gwPA;gT96l1`#4^S$-!u$25788<<{kj75A8g^*#{KcI0gMG&D(K*Hpo=!v$Xj!DG$lC0yN<~"
    "+VtidHT&MrCezj1Jh$TUVw=D@*!v67H67x@u)r(k5<n8kF()YqL(LYf)~+AW51%SNHv_wN6yXNV4c_4HUHbXlB1c6gH9mpGM+!p7)LGQ)?93<5FDth2@4dun"
    "?N7e<7E3GE_^{?V_`Kcf^y9mj>f%i+#Ldam8sxwQG5!!B!UqH-;k{1Y(ht<gwhHp{BONZ!-0JzeJS<Ax_Cli$2lxB&SWH5H-%{`}xh>lK>F4?V-W22M5I&pb"
    "n<)a;+cSs}=`0r?$^Y>1N8RXu=KQ22AjA%_2O<!K*3%)qGQZjb#>L#WH6<h%I3YT3Aqx^K9y%f#9{Cr=iA%^iIO()2ZaDf={uw4atJSja0p|BH6bkPoZ0S}C"
    "70>ktz3I0wpFO<4KvlpbD?Az8*&IWs<Nq;2+!RALGT9$3$EzXZ-nUIo$_|R?7Rmj-1KK&%#06q706IGF91`>+*W2Sq-%>pR2?{G704BgD`z(RB9|kWn-Z)J+"
    "<qs0RIphP>z09lEN#`gfRtFza!P&zz7C8w%qTsbA<*Ef#-P8BR-n9Zf8>JTH=Tg7p?h8G&3?}jO9{v^rqWaD;C<83r@YPVf*v~0dncF+XA5hLn?&;hM_6+#+"
    "6M<F!$Pwz=Do_0F^;+oN)75s!3l;$FFb4?(-SrLSH^A}9#WN<z^Eb{)`SJz?IQ1#5{p{@tH1{(XqZ6m<+Zku}K@&b5`5O%q2qPjuCCVn((b(P19Np7@>eV&p"
    "@ghn87^MQbKHDH791#cfK(Zk^CQJMN$O0VzJ`occ31!(sMd={+ODhG`-ktaB7ApEI63iwI+Z+S=@&WMy0o)2WQvwI{`Z*$%^2YV_{V)t48a^D)uENFa>!B!G"
    ")bbh;`P1FCH4@;#D?RiC{SF@i+6w{><~IfEqA?W~KOqK9=nW#mEWY*LEGr$``6%<d-xn+3@!Rvi>on=9C;Y?0-uB%IFB26O(1ANqJPqfwC>7%S0~-%G(IO`D"
    "@ba$C7ts{09Nd=9S>OxRR+bY$>F4wC{qpt@rN%t>^X?)-7vlEECLPD(3M%gz4)}lk?j!y1v?KuQrBMp@8U`v8vEK#xAkXO_>=_cs-xL7l&?*$T^$7Rx^A-vp"
    "<srWY-VN&)A1*=w?!p2{Ox)C>Iv@J?(H1H!y7Mdg2q5j&5!>s;ztrO80q6)0DUvNs=Hc@t*dq}q%=ZN!EYlu35Y^=Z{uR8=9|i0X2k1BY=p`BDt`IUK=VA`H"
    "V9q!&!p#rL6~i_W2|4|i>Gku0@gzOF{{<KR=_D@7)*jsP1`q}$Hbh+_$&4y%BJ9<_6Vm6O*A_BTrTRV-*c8aD7{cVm)y=)q5(yqBPL@k?;K%+p+bJa#-OdW{"
    "7PmPs57O@g^d7j;{rcn&65VI-=q2_Cru--Wt60<DCA&`)&bdH_9K`$!@FOU;_!rx;&>bzX?j{7a&p1{70uJ*S{2u@jHbOuS=#e-HS=GM5|KIqz_c<m{f$t^-"
    "!wR>}9HZQ+<>tN!4^IpyE{Y*|>ACPMjwdNLrvK?P3hhn_`}pSo<qp2r+WXZfApJG-#|0Pf-VqZ|%v22R9rrCbx5FUfHtYZh82Jmy0~F}<3M?qs@%|A02`?cH"
    "+Y#F{=jHe!C_gU!__qA$JmlBGQ0DyT<v$87spcL8@(beI2I~*Y%;x0b4*>!g5`i)y?ab;C@f0r+)!N+t5%+B10N~^O<pSy1+63AnBdI(K>I)L|=L#e*#W@JI"
    "49-_K(B>@QQt19E=GGO(1Ni3j1v4DQ^&12D%|$aA!~X<9;rJpJHA4{H|E2W|cjx+nSKHvw3?2b1rUw7*+zij#9mfB{%Ea6%0_i3x5tJ+*=ezAc2_6C|(byM5"
    "7$If&3g`SDyfE6#`t0@}W56)-x$^Gy<Q_75=~MsD2HImJzV0Z5{>KFZ{{Zy98T<{gIXDrz`6>tf#6k}ZwiUE8-T(axIzdAi{((N!R_w>dKKbXa{xK#{q52Lk"
    "-Sx`VCbR{;&)dl}`2#Z`4zd_92<gd1@+CGc=+p2eFz;#i<;~j?_aW53_!smoP@F9Hur$jP*YigHq+~0^YvO+dmemld497!2-rf1z`x-CnO(FulAXOm^2|5P$"
    "%@zMd+v_hTM?osoB(EX)HwxSLQt;NeGa@@WmmAX!#<b45E~MAG)AGtR3)@opHM>$j?56Q0<oV({2ddg@E($U4_t)<moen3^#0=C4f80db%H-(uE(#7u?MnJ2"
    "CIvWP%i>ZBH@DJ0*Sy@gF4{@@Xc7s+#0T$03Nz_h#1Gm}zPJVm0bVEO7TG4WB-j?mLGhmd5<UbOkp0;C{LJ3E63FY-zWU4~Hs3ciw65(D_TRrI8X@{GuMDFg"
    "`0+&v`SaQr$s5Mos_E85YM(yg&<fTn_5=|#kQ(a!=HxvMmay@%=-I<N?(6*8{QL6TCLj~M;t=Zt?L#SI<R`j27!(KaB{n7KE4wGLH}Km5Q~dMf2md`t!U`Sr"
    "(&5X}2;BtIf$RS;CEhOn|EDlS{>SVs>h}szvGnXq(#J$E{pHac10nRi_ZQzTE6IQJz8Lxk4c`@Lx;h#c_W3Xxrn%m?@ZZ-KP1fqcHU$UI8Zi~N{q_kE=r{is"
    "@Dk4=6cy_d7ef#F44EL{7Tn73JNEDp&ITD=unZIg_|f9r2i*y-$mHWa6#XLw?V>vt?cU%M@zV@6)zbeW>jy;r2LQzh^dq^#>jK9?G0a%=wH^iy@Cq_U(KZet"
    "=>R$jjkxr!^Ygqh_~zBw<`n(s_%$@b=OO$4{6QBj?>)y41u)YF|4B3dD5NpR8v*9?GAbb8;Q2B>#tADW_v`G}7wH7?x!eKz5b+u<8-Y?>>%jRV`v2`c^T-rF"
    "<>@dJ4hFXe`9j~xE&$KqB)Mn+(>m%P>m(h`lO+k|8Q@y$hM5_s6xQh*>;vQB7YgRb<|it$<3k_s88`v$Av^6d4kXF{Fhv|H0f9X0DL&uUA{77y{_{6C&>2H1"
    "y2{VGF4PhL)4lZY8xwQqLzgCP%%=1s$ldKWm$u0&-~w6z_W#Y-{T{)+%QNc<8_ab2u`&rC>Js!Q*((_P3;7Tbhr0)`M&8O0F6sKuA1C7X6f#cV_#`j%06_gI"
    "=o{TB<rmxkG(r&f=7l`vB+vW5PZSjNyAL8-o*Moa?9bWYAN3}=&&%=kLJma;Fo8=S;>+(K3Gf>z#;hDG{i<3#$mG7@DNU^O6-MYi0|G_vz%ffRuqZPJm`Y;K"
    "Hqky8f}1Da7~T*x?&{$DBOEEo91SM4{QpVI1UDt$-WCh=&JpoAPgzCz387a<MX1o~M-A<~$1xZ{iFza@^uw^`SQZ$Z%I5gvU+5qrIe}H_;IbnuF(w;Dy1oS`"
    "PY^o&^Y7OM_9Mst0xsJj7!G{}%LO3xmLx3n#6bDAU(PHnfypHQLBJIj)$jhS|Nbh{>n0Y!=rRx9`z;^I)G*yB@dgGdTs%wf!Gsw+Io<M_JP@tA=PnvdkscNN"
    "=K9!`D$e!E<IlnE2HHG6LzPrb;Moi@12z^P!Qc2O1Qo!u$R`#S3)U|-6YeeIy>E^cS=lGu00q{;E}i8H+!Ms)NHFF_)i?mpGWZfc2<YoS>#*HW9n<UY70K$y"
    "De6YMG35^o&cV~q>}kFC%0Fvgyyze{IO)EbWXISD@;o<G(n0?@LMRjB={L&g?|-?Y7)k@<HR|HoN--L}#YF=yIrT-Q(#a74D*fjc7_|1yq)WfVYTM8(Kp<=>"
    "=sEc6DCN4{Hbzez3iq(|4E)CL?<*`35esWwFSEvbGb`3V#S^5;?CJ_yQ%%~@7UsSMOHB#<)95(yJ_JP2f8rDjr0Y!s{sCIzCAvP!Mm-!_5YQy{)vzGCChEch"
    "3H<&+_X#8#M-~Pj1UmUL8|29p&JoBd8tW_FUp&)I`pV<`9ANoO-mdl}ff5bw!v|6c@&MY<0@maj|M>4KsTS4T)7#?T59sp#4kTh8*v+y1>|?s*3ENmA1a=z4"
    "B-`rcD!KtDIR*tpI@bO9`CQn<_2mN4(<Ay9Bqh)c*R3B<DbwFE-$DcOE%(jiOT$snu?YwWJn&NiHWpgpwhHw$5C$#T`~TA?{r|M_7U)K>V+7a^%0cQ{%FZ2B"
    "?DeuiwJ0y&7X%MrVlooX%&d{v=LQ<;%Elh^-f}l5B)uZZ3o{Gr%MCaVtqCp@fzB--73>iY(;EXj;{vB2@(c?E5%&NY3+(Og3k={WD*Hnn>l6k6<Qf_y=tvGo"
    "K=@cB=M4k_=-v(i?+6Cl$qXXz4l4J^`wRd4{v{YErUTR@zytaEA0#9o_tqbO8p_JHG!Ehl5+M06)hZtV_3Zkm7wqik_vZKa666>q5#S&z<lzDo2`3)^>GH}A"
    "=@Bj}3+C<O8U@a>>Ji~CG1e9H(g@-P_Ydwt)Ic#m2mwnL#nt1n=;+TEA^rK>`zs9Z`a2fT;SUrI(l7T<%MH0Q^eo;D{6G*CCE^eS6ba1GBpMkK-vu{Cy%`u2"
    "5akBq8sz`c{Mh9K92gA^3V~M!@9p_9=j!e!{L>ONL>*W5@$UoR0`A!9&@1;CF2`!`#v<b->iq*L*d{)tB?B-Gv*iHPJliq%1d=W2J1Xk#9Vi&(3^zFC{WtSi"
    "z6<3^)#4HmJ51;-?20x8Ioa6OUEJT%<ti{andJq~48*$XMBN#I(B{Am64n$kGP6S}>9-sq0Qn>p+rRV>F6L1x``^~@-4o2f<NwbnO|Ny`(G&Lz@BAA<i6#uY"
    "7ThKefwbSx7T^9s6w&e27ZCKz3=}iB@fj5S_Cg9E_(<9o5DEkxMpGOh7Kb47OY_d~RPe^b#uh72s_hE#+sMq(H{lqjrr+%%CD$J(CaXFo_sA4J2<{j{zsnI$";

struct DecodedWeights {
    int8_t q[N_Q];
    bool ready = false;
    void init() {
        if (ready) return;
        static const char* ALPH = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!#$%&()*+-;<=>?@^_`{|}~";
        int lut[256];
        for (int i = 0; i < 256; ++i) lut[i] = -1;
        for (int i = 0; ALPH[i]; ++i) lut[(unsigned char)ALPH[i]] = i;
        const size_t slen = std::strlen(Q_B85);
        int out_i = 0;
        for (size_t i = 0; i < slen; i += 5) {
            size_t rem = slen - i;
            uint32_t acc = 0;
            size_t take = rem < 5 ? rem : 5;
            for (size_t j = 0; j < take; ++j) acc = acc * 85u + uint32_t(lut[(unsigned char)Q_B85[i + j]]);
            for (size_t j = take; j < 5; ++j) acc = acc * 85u + 84u;
            int nbytes = (take == 5) ? 4 : int(take - 1);
            for (int b = 3; b >= 4 - nbytes; --b) {
                if (out_i < N_Q) q[out_i++] = int8_t((acc >> (b * 8)) & 0xFFu);
            }
        }
        ready = true;
    }
};

inline DecodedWeights& W() {
    static DecodedWeights dw;
    if (!dw.ready) dw.init();
    return dw;
}

inline void forward_mlp(const float* raw_obs, float* logits) {
    const int8_t* q = W().q;
    const int8_t* Q1 = q;
    const int8_t* Q2 = Q1 + H1 * IN_DIM;
    const int8_t* Q3 = Q2 + H2 * H1;
    const int8_t* Q4 = Q3 + H3 * H2;

    float x[IN_DIM];
    for (int i = 0; i < IN_DIM; ++i) {
        float v = (raw_obs[i] - OBS_MEAN[i]) * OBS_INV_STD[i];
        x[i] = v < -10.0f ? -10.0f : (v > 10.0f ? 10.0f : v);
    }
    float h1[H1];
    for (int o = 0; o < H1; ++o) {
        float acc = 0.0f;
        const int8_t* row = Q1 + o * IN_DIM;
        for (int i = 0; i < IN_DIM; ++i) acc += float(row[i]) * x[i];
        h1[o] = std::tanh(acc * S1[o] + B1[o]);
    }
    float h2[H2];
    for (int o = 0; o < H2; ++o) {
        float acc = 0.0f;
        const int8_t* row = Q2 + o * H1;
        for (int i = 0; i < H1; ++i) acc += float(row[i]) * h1[i];
        h2[o] = std::tanh(acc * S2[o] + B2[o]);
    }
    float h3[H3];
    for (int o = 0; o < H3; ++o) {
        float acc = 0.0f;
        const int8_t* row = Q3 + o * H2;
        for (int i = 0; i < H2; ++i) acc += float(row[i]) * h2[i];
        h3[o] = std::tanh(acc * S3[o] + B3[o]);
    }
    for (int o = 0; o < OUT_DIM; ++o) {
        float acc = 0.0f;
        const int8_t* row = Q4 + o * H3;
        for (int i = 0; i < H3; ++i) acc += float(row[i]) * h3[i];
        logits[o] = acc * S4[o] + B4[o];
    }
}
}  // namespace rl_weights

struct RLBot {
    rl_feat::ObsTracker tracker;
    void init(const dart::GameInfo& gi) {
        (void)gi;
        tracker.reset();
        rl_weights::W().init();
    }
    dart::Action decide(const dart::Obs& o) {
        const dart::GameInfo& gi = dart::info();
        if (!o.me().alive) return dart::Action();
        float obs[rl_weights::IN_DIM];
        float mask[rl_feat::ACT_SKILL];
        rl_feat_v2::extract_obs_features_v2(gi, o, tracker, obs, mask);
        float logits[rl_weights::OUT_DIM];
        rl_weights::forward_mlp(obs, logits);

        int m_idx = 0;
        for (int i = 1; i < rl_feat::ACT_MOVE; ++i)
            if (logits[i] > logits[m_idx]) m_idx = i;
        int s_idx = 0;
        float best_s = -1e30f;
        for (int i = 0; i < rl_feat::ACT_SKILL; ++i) {
            if (mask[i] < 0.5f) continue;
            float v = logits[rl_feat::ACT_MOVE + i];
            if (v > best_s) { best_s = v; s_idx = i; }
        }
        int a_idx = 0;
        float best_a = -1e30f;
        for (int i = 0; i < rl_feat::ACT_AIM; ++i) {
            float v = logits[rl_feat::ACT_MOVE + rl_feat::ACT_SKILL + i];
            if (v > best_a) { best_a = v; a_idx = i; }
        }
        return rl_feat::decode_action(m_idx, s_idx, a_idx, gi, o, tracker, rl_weights::USE_SAFETY_GUARD);
    }
};

DART_MAIN(RLBot)
