#include "fight.hpp"
#include <ctime>
#include <chrono>
#include <cmath>
#include <algorithm>
#include <vector>
#include <memory>

using namespace fight;

namespace {

constexpr int NP = 24;       // belief particles
constexpr int RING = 16;     // rollout ring size

struct RNG {
    uint32_t s;
    explicit RNG(uint32_t seed = 12345u) : s(seed ? seed : 1u) {}
    inline uint32_t next() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    inline int uniform(int n) { return n > 0 ? (int)(next() % (uint32_t)n) : 0; }
};

inline double cpu_ms_now() {
    static const auto t0 = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
}

inline void clone_state(Game& dst, const Game& src) {
    dst.t = src.t;
    dst.n = src.n;
    dst.no = src.no;
    dst.over = src.over;
    dst.winner_team = src.winner_team;
    dst.winner = src.winner;
    dst.reason = src.reason;
    memcpy(dst.p, src.p, sizeof(Player) * (size_t)src.n);
    if (src.no > 0) memcpy(dst.o, src.o, sizeof(Obj) * (size_t)src.no);
    memcpy(dst.lasthit, src.lasthit, sizeof(src.lasthit));
    memcpy(dst.dead_t, src.dead_t, sizeof(src.dead_t));
    memcpy(dst.killer, src.killer, sizeof(src.killer));
    for (int i = 0; i < src.n; ++i) {
        dst.sts[i].kills = src.sts[i].kills;
        dst.sts[i].dmg = src.sts[i].dmg;
        dst.sts[i].bursts = 0;
    }
    dst.keep_hist = false;
    dst.record = false;
}

inline Action mk_act(i64 mx, i64 my, i64 act, i64 face) {
    Action a;
    a.mx = mx; a.my = my; a.act = act; a.face = face;
    return a;
}

inline Action infer_act(const Player& prev, const Player& next) {
    Action a;
    if (next.st == S_KO) return a;
    a.face = next.face != prev.face ? next.face : 0;
    if (next.st == S_BURST && prev.st != S_BURST) { a.act = A_BURST; return a; }
    if (next.st == S_L1 && (prev.st != S_L1 || next.f < prev.f)) { a.act = A_LIGHT; return a; }
    if (next.st == S_L2 && prev.st != S_L2) { a.act = A_LIGHT; return a; }
    if (next.st == S_L3 && prev.st != S_L3) { a.act = A_LIGHT; return a; }
    if (next.st == S_AIRL && prev.st != S_AIRL) { a.act = A_LIGHT; return a; }
    if (next.st == S_UPPER && prev.st != S_UPPER) { a.act = A_HEAVY; a.my = 1; return a; }
    if (next.st == S_SLAM && prev.st != S_SLAM) { a.act = A_HEAVY; a.my = -1; return a; }
    if (next.st == S_HEAVY && prev.st != S_HEAVY) { a.act = A_HEAVY; a.my = 0; return a; }
    if (next.st == S_AIRH && prev.st != S_AIRH) { a.act = A_HEAVY; a.my = 0; return a; }
    if (next.st == S_THROW && prev.st != S_THROW) { a.act = A_THROW; a.mx = next.aux; return a; }
    if (next.st == S_DASH && prev.st != S_DASH) { a.act = A_DASH; a.mx = next.aux; a.face = 0; return a; }
    if (next.st == S_SKILL && prev.st != S_SKILL) { a.act = A_SKILL; return a; }
    if (next.st == S_SUPER && prev.st != S_SUPER) { a.act = A_SUPER; return a; }
    if (next.st == S_GUARD) { a.act = A_GUARD; return a; }
    if (next.st == S_JUMPSQ && prev.st != S_JUMPSQ) { a.my = 1; a.mx = next.aux; return a; }
    if (next.st == S_IDLE) {
        if (prev.plat >= -1 && next.plat == -2 && next.dropt > 0) { a.my = -1; a.mx = next.aux; return a; }
        if (prev.plat == -2 && next.plat == -2 && next.vy - prev.vy > 200) { a.my = 1; a.mx = next.aux; return a; }
        a.mx = next.aux;
        if (a.mx < -1 || a.mx > 1) a.mx = 0;
        return a;
    }
    return a;
}

struct PolicyParams {
    int aggr = 55;
    int guard = 38;
    int throw_w = 28;
    int burst_p = 35;   // per-mille per eligible frame
    int jump_w = 25;
    int skill_w = 50;
    int super_w = 65;
    int style = 0;
};

inline bool can_burst_now(const Game& g, const Player& P) {
    return (P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd && P.en >= g.cf.en_bar && P.combo >= 1 && P.hp > 0;
}

inline bool can_decide_now(const Game& g, const Player& P) {
    if (P.st == S_IDLE || P.st == S_GUARD) return true;
    if (g.can_cancel(P)) return true;
    if (can_burst_now(g, P)) return true;
    if (P.st == S_UPPER && P.hit == 1 && P.f > g.mv(M_UPPER).s + g.mv(M_UPPER).a) return true;
    return false;
}

struct FightPolicy {
    const Game& g;
    const Config& cf;

    FightPolicy(const Game& g_) : g(g_), cf(g_.cf) {}

    Action run(int i, const Player* vp, RNG& rng, const PolicyParams& P, bool is_self, Action* plan_a, int* plan_n) const {
        Action a;
        const Player& me = g.p[i];
        if (me.st == S_KO || me.hp <= 0) return a;

        if (can_burst_now(g, me)) {
            int bp = P.burst_p + (me.combo >= 3 ? 25 : 0) + (me.hp < 250 ? 25 : 0);
            if (me.en >= 3 * cf.en_bar && me.hp > 400) bp = bp * 2 / 3;
            if (bp > 260) bp = 260;
            if (rng.uniform(1000) < bp) { a.act = A_BURST; }
            return a;
        }

        if (me.st == S_UPPER && me.hit == 1 && me.f > cf.m(M_UPPER).s + cf.m(M_UPPER).a && me.f < cf.m(M_UPPER).s + cf.m(M_UPPER).a + 4) {
            a.my = 1;
            return a;
        }

        if (g.can_cancel(me)) {
            const int mk = attack_move(me.st);
            const MoveData& m = cf.mv[mk];
            if (me.f > m.s + 4) return a;
            if (me.f > m.s + 2 && rng.uniform(100) < 60) return a;
            if (me.hit == 1) {
                if (me.st == S_AIRL) {
                    int r = rng.uniform(100);
                    if (r < 65) { a.act = A_HEAVY; return a; }
                    if (r < 85) { a.act = A_HEAVY; a.my = -1; return a; }
                    return a;
                }
                if (me.st == S_L1 || me.st == S_L2) {
                    int tj = g.nearest(i);
                    i64 dx = 0, dy = 0;
                    if (tj >= 0) { dx = g.p[tj].x - me.x; dy = g.p[tj].y - me.y; }
                    i64 adx = iabs(dx), ady = iabs(dy);
                    bool gr = g.ground(me);
                    if (me.en >= 3 * cf.en_bar && gr && rng.uniform(100) < P.super_w) {
                        bool ok = true;
                        if (me.skill == K_CHAIN && adx < 980) ok = false;
                        if (me.skill == K_COUNTER) ok = false;
                        if (me.skill == K_MINE && ady > 1200) ok = false;
                        if (me.skill == K_WAVE && ady > 1100) ok = false;
                        if (ok) { a.act = A_SUPER; return a; }
                    }
                    if (me.st == S_L1) {
                        int r = rng.uniform(100);
                        if (r < 86) { a.act = A_LIGHT; return a; }
                        if (r < 94 && adx < 1250) { a.act = A_HEAVY; return a; }
                        return a;
                    } else {
                        int r = rng.uniform(100);
                        if (r < 62) { a.act = A_HEAVY; a.my = 0; return a; }
                        if (r < 88) { a.act = A_LIGHT; return a; }
                        if (r < 94) { a.act = A_HEAVY; a.my = 1; return a; }
                        return a;
                    }
                }
            } else if (me.hit == 2) {
                int r = rng.uniform(100);
                if (r < 10 && me.st == S_L1) { a.act = A_LIGHT; return a; }
                if (r < 15 && me.en >= cf.en_bar && me.scd == 0 && me.st == S_L1 && (me.skill == K_RUSH || me.skill == K_BLINK)) { a.act = A_SKILL; return a; }
                return a;
            }
            return a;
        }

        if (me.st != S_IDLE && me.st != S_GUARD) return a;

        int tj = -1;
        i64 best_d = 0;
        for (int j = 0; j < g.n; ++j) {
            if (j == i || team(cf, j) == team(cf, i)) continue;
            const Player& Q = vp[j];
            if (Q.hp <= 0 || Q.st == S_KO) continue;
            i64 d = iabs(Q.x - me.x) + iabs(Q.y - me.y) + Q.hp / 3;
            if (tj < 0 || d < best_d) { tj = j; best_d = d; }
        }
        if (tj < 0) return a;

        const Player& Q = vp[tj];
        const i64 dx = Q.x - me.x, dy = Q.y - me.y;
        const i64 adx = iabs(dx), ady = iabs(dy);
        const i64 dir = dx != 0 ? isign(dx) : me.face;
        const bool gr = g.ground(me);

        int tta_min = 9999, threat_side = 0, threat_kind = 0;
        for (int j = 0; j < g.n; ++j) {
            if (j == i || team(cf, j) == team(cf, i)) continue;
            const Player& E = vp[j];
            if (E.hp <= 0 || E.st == S_KO) continue;
            i64 edx = E.x - me.x, eadx = iabs(edx), edy = iabs(E.y - me.y);
            if (eadx > 2600 || edy > 2200) continue;
            i64 ef = E.f;
            bool still = (E.len <= 0 || E.f + cf.delay <= E.len);
            if (is_attack(E.st)) {
                const MoveData& m = cf.mv[attack_move(E.st)];
                ef = E.f + (still ? cf.delay : 0);
                if (still && ef <= m.s + m.a) {
                    int tta = (int)(m.s + 1 - ef);
                    if (tta < -2) tta = -2;
                    if (tta < tta_min) { tta_min = tta; threat_side = isign(edx); threat_kind = 1; }
                }
            } else if (E.st == S_SKILL) {
                const MoveData& m = cf.mv[M_BLINK + E.skill];
                ef = E.f + (still ? cf.delay : 0);
                if (E.skill == K_CHAIN) {
                    if (still && E.f < m.s + m.a) {
                        int tta = (int)(m.s + 3 - (E.f + cf.delay));
                        if (tta < tta_min && tta >= -6) { tta_min = tta; threat_side = isign(edx); threat_kind = 3; }
                    }
                } else if (E.skill == K_RUSH) {
                    if (still && ef <= m.s + m.a) {
                        int tta = (int)(m.s + 1 - ef);
                        if (tta < tta_min) { tta_min = tta; threat_side = isign(edx); threat_kind = 1; }
                    }
                } else if (E.skill == K_BLINK) {
                    if (still && E.f + cf.delay >= m.s - 1 && E.f < m.s && tta_min > 3) {
                        tta_min = 3; threat_side = isign(edx); threat_kind = 1;
                    }
                }
                (void)m;
            } else if (E.st == S_SUPER) {
                const MoveData& m = cf.mv[M_XBLINK + E.skill];
                ef = E.f + (still ? cf.delay : 0);
                if (still && ef <= m.s + m.a) {
                    int tta = (int)(m.s + 1 - ef);
                    if (tta < tta_min) { tta_min = tta; threat_side = isign(edx); threat_kind = 2; }
                }
            } else if (E.st == S_THROW) {
                ef = E.f + (still ? cf.delay : 0);
                if (still && ef <= 5 && eadx < 1250 && tta_min > 4) { tta_min = 4; threat_side = isign(edx); threat_kind = 3; }
            }
        }
        i64 wave_tta = 9999, wave_dir = 0;
        for (int k = 0; k < g.no; ++k) {
            const Obj& w = g.o[k];
            if (w.kind != O_WAVE || team(cf, (int)w.owner) == team(cf, i)) continue;
            if ((w.vx > 0 && w.x < me.x) || (w.vx < 0 && w.x > me.x)) {
                i64 d = iabs(w.x - me.x);
                if (d < 7000 && iabs(w.y - (me.y + 900)) < 1100) {
                    i64 t = d / 480;
                    if (t < wave_tta) { wave_tta = t; wave_dir = w.x < me.x ? -1 : 1; }
                }
            }
        }

        if (gr && tta_min <= 4 && tta_min >= -2 && threat_side != 0) {
            int r = rng.uniform(100);
            if (threat_kind == 1 && plan_n && *plan_n > 0 && (*plan_a).act == A_GUARD) {
                Action pa = *plan_a;
                pa.face = threat_side;
                (*plan_n)--;
                return pa;
            }
            if (threat_kind == 2) {
                if (me.dcd == 0 && tta_min <= 3 && r < 40) { a.act = A_DASH; a.mx = threat_side; a.face = -threat_side; if (plan_n) *plan_n = 0; return a; }
                if (me.skill == K_BLINK && me.en >= cf.en_bar && me.scd == 0 && r < 65) { a.act = A_SKILL; if (plan_n) *plan_n = 0; return a; }
                if (me.skill == K_COUNTER && me.en >= cf.en_bar && me.scd == 0 && r < 58) { a.act = A_SKILL; a.face = threat_side; if (plan_n) *plan_n = 0; return a; }
                if (r < 82) { a.my = 1; a.mx = threat_side; if (plan_n) *plan_n = 0; return a; }
            } else if (threat_kind == 3) {
                if (adx < 1100 && r < 35) { a.act = A_LIGHT; a.face = threat_side; if (plan_n) *plan_n = 0; return a; }
                if (r < 50 && me.dcd == 0) { a.act = A_DASH; a.mx = -threat_side; a.face = threat_side; if (plan_n) *plan_n = 0; return a; }
                if (r < 65) { a.my = 1; a.mx = -threat_side; if (plan_n) *plan_n = 0; return a; }
            } else {
                if (r < P.guard + 25) {
                    a.act = A_GUARD; a.face = threat_side;
                    if (plan_a && plan_n) { *plan_a = a; *plan_n = 5 + rng.uniform(7); }
                    return a;
                }
                if (r < P.guard + 35 && me.dcd == 0) { a.act = A_DASH; a.mx = -threat_side; a.face = threat_side; if (plan_n) *plan_n = 0; return a; }
                if (r < P.guard + 45 && me.skill == K_COUNTER && me.en >= cf.en_bar && me.scd == 0) { a.act = A_SKILL; a.face = threat_side; if (plan_n) *plan_n = 0; return a; }
                if (r < P.guard + 62 && adx < 1200) { a.act = A_LIGHT; a.face = threat_side; if (plan_n) *plan_n = 0; return a; }
            }
        }
        if (gr && wave_tta <= 10 && wave_tta >= 0) {
            int r = rng.uniform(100);
            if (r < 32) { a.my = 1; a.mx = wave_dir; if (plan_n) *plan_n = 0; return a; }
            if (r < 62) { a.act = A_GUARD; a.face = wave_dir; if (plan_a && plan_n) { *plan_a = a; *plan_n = 6 + rng.uniform(6); } return a; }
            if (r < 72 && me.dcd == 0) { a.act = A_DASH; a.mx = -wave_dir; a.face = -wave_dir; if (plan_n) *plan_n = 0; return a; }
        }

        if (!gr) {
            if (plan_n) *plan_n = 0;
            a.face = dir;
            if (!me.jumps && me.jt >= cf.jump2_gap && (dy > 1600 || (wave_tta < 12 && rng.uniform(100) < 40))) {
                a.my = 1; a.mx = dy > 1600 ? dir : -dir; return a;
            }
            int r = rng.uniform(100);
            if (adx < 950 && dy < 1000 && dy > -1500) {
                if (r < 48 + P.aggr / 3) { a.act = A_LIGHT; return a; }
                if (r < 60 + P.aggr / 3) { a.act = A_HEAVY; a.my = 0; return a; }
            }
            if (me.y > Q.y + 700 && adx < 900 && Q.plat >= -1 && r < 68 + P.aggr / 4) {
                a.act = A_HEAVY; a.my = -1; return a;
            }
            if (me.en >= cf.en_bar && me.scd == 0 && rng.uniform(100) < P.skill_w / 4) {
                if (me.skill == K_WAVE && adx > 1800) { a.act = A_SKILL; return a; }
                if (me.skill == K_BLINK && adx < 6500) { a.act = A_SKILL; return a; }
                if (me.skill == K_CHAIN && adx > 2000 && adx < 9500) { a.act = A_SKILL; return a; }
                if (me.skill == K_MINE && adx < 2000) { a.act = A_SKILL; return a; }
            }
            if (me.en >= 3 * cf.en_bar && rng.uniform(100) < P.super_w / 6) {
                if (me.skill == K_BLINK && adx < 6000) { a.act = A_SUPER; return a; }
                if (me.skill == K_CHAIN && adx > 1500 && adx < 12000) { a.act = A_SUPER; return a; }
            }
            if (adx > 900 || dy > 400) a.mx = dir;
            else a.mx = rng.uniform(100) < 30 ? -dir : 0;
            return a;
        }

        if (plan_a && plan_n && *plan_n > 0) {
            Action pa = *plan_a;
            bool valid = (pa.act == A_NONE || pa.act == A_GUARD);
            if (valid && pa.act == A_NONE && pa.mx != 0) {
                if (isign(pa.mx) == dir && adx <= 1120 && ady <= 1100) valid = false;
            }
            if (valid && adx < 1400 && pa.act == A_GUARD && dir != pa.face) pa.face = dir;
            if (valid) {
                (*plan_n)--;
                return pa;
            }
            *plan_n = 0;
        }

        struct Cand { i64 mx, my, act, face; int w; };
        Cand cs[28];
        int nc = 0;
        auto add = [&](i64 mx, i64 my, i64 act, i64 face, int w) {
            if (w <= 0 || nc >= 28) return;
            cs[nc++] = {mx, my, act, face, w};
        };

        bool q_guard = (Q.st == S_GUARD || Q.st == S_GSTUN);
        bool q_stun = (Q.st == S_HIT || Q.st == S_AIRHIT || Q.st == S_LAND || Q.st == S_GSTUN || Q.st == S_BREAK);
        bool q_counter_stance = (Q.skill == K_COUNTER && Q.st == S_SKILL && Q.f > cf.m(M_COUNTER).s && Q.f <= cf.m(M_COUNTER).s + cf.m(M_COUNTER).a)
                                || (Q.skill == K_COUNTER && Q.st == S_SUPER && Q.f > cf.m(M_XCOUNTER).s && Q.f <= cf.m(M_XCOUNTER).s + cf.m(M_XCOUNTER).a);
        bool q_busy_rec = (Q.st == S_THROW || Q.st == S_SKILL || is_attack(Q.st)) && Q.len > 0 && Q.f > Q.len - 8;
        bool q_air = (Q.plat == -2);

        int aggr = P.aggr + (is_self ? 20 : 0) + (P.style == 1 ? 25 : P.style == 2 ? -20 : 0);
        int gdw = P.guard + (P.style == 2 ? 35 : P.style == 1 ? -20 : 0);
        if (is_self) gdw = std::max(8, gdw - 10);

        if (adx <= 1200 && ady <= 1100) {
            int w = aggr * 2;
            if (q_guard) w = w / 2;
            if (q_stun || q_busy_rec) w += 180;
            if (q_counter_stance) w = 0;
            add(0, 0, A_LIGHT, dir, w);
        }
        if (adx <= 1400 && ady <= 1000 && !q_counter_stance) {
            int w = aggr / 3 + (q_stun || q_busy_rec || Q.st == S_BREAK ? 150 : 0);
            if (Q.st == S_BREAK) w += 200;
            add(0, 0, A_HEAVY, dir, w);
        }
        if (q_air && dy > 100 && dy < 2500 && adx < 1250) add(0, 1, A_HEAVY, dir, 90 + aggr);
        if (adx <= 1020 && ady <= 280 && !q_air && !busy_attacking(Q)) {
            int w = P.throw_w * 2;
            if (q_guard || q_counter_stance) w += 260;
            if (Q.st == S_LAND) w += 120;
            add(dir, 0, A_THROW, dir, w);
            add(-dir, 0, A_THROW, dir, w / 3);
        }
        if (adx < 2100) add(0, 0, A_GUARD, dir, gdw * 2 + (adx < 1300 ? 20 : 0));
        if (adx > 950 || ady > 900) add(dir, 0, A_NONE, dir, 100 + aggr);
        else add(dir, 0, A_NONE, dir, 25);
        add(-dir, 0, A_NONE, dir, 15 + gdw / 2);
        if (me.dcd == 0) {
            if (adx > 1700 && adx < 7500) add(dir, 0, A_DASH, dir, 40 + aggr / 2);
            if (adx < 1400) {
                add(-dir, 0, A_DASH, dir, 15 + gdw / 2);
                add(-dir, 0, A_DASH, -dir, 10);
            }
        }
        if (dy > 1300) {
            add(dir, 1, A_NONE, dir, 60 + P.jump_w);
            add(0, 1, A_NONE, dir, 30);
        } else add(dir, 1, A_NONE, dir, P.jump_w + (adx < 2500 ? 10 : 0));
        if (dy < -1300 && me.plat >= 0) {
            add(0, -1, A_NONE, dir, 100 + aggr);
            add(dir, -1, A_NONE, dir, 60);
        }
        if (me.en >= cf.en_bar && me.scd == 0) {
            int sw = P.skill_w;
            switch (me.skill) {
                case K_BLINK:
                    if (adx > 1200 && adx < 6500) add(0, 0, A_SKILL, dir, sw * 2 + (adx < 3000 ? 40 : 0));
                    if (adx < 900) add(0, 0, A_SKILL, dir, sw / 2);
                    break;
                case K_WAVE:
                    if (adx > 2600 && ady < 900) add(0, 0, A_SKILL, dir, sw * 2 + (adx > 6000 ? 30 : 0));
                    break;
                case K_RUSH:
                    if (adx > 1800 && adx < 7200 && ady < 800) add(0, 0, A_SKILL, dir, sw * 2 + 30);
                    break;
                case K_CHAIN:
                    if (adx > 2200 && adx < 9800 && Q.y - me.y < 1700 && Q.y - me.y > -1400)
                        add(0, 0, A_SKILL, dir, sw * 2 + (adx > 4000 ? 30 : 0));
                    break;
                case K_COUNTER:
                    if (adx < 1700) add(0, 0, A_SKILL, dir, sw * 2);
                    break;
                case K_MINE:
                    if (adx > 1500 && adx < 6000) add(0, 0, A_SKILL, dir, sw + 20);
                    else if (adx < 1500) add(0, 0, A_SKILL, -dir, sw / 2);
                    break;
            }
        }
        if (me.en >= 3 * cf.en_bar) {
            int sw = P.super_w / 2;
            if (q_busy_rec || Q.st == S_BREAK || Q.st == S_LAND) sw *= 3;
            switch (me.skill) {
                case K_BLINK: if (adx < 6200) add(0, 0, A_SUPER, dir, sw); break;
                case K_WAVE: if (ady < 800 && adx < 16000) add(0, 0, A_SUPER, dir, sw); break;
                case K_RUSH: if (ady < 900 && adx < 8000) add(0, 0, A_SUPER, dir, sw + (q_busy_rec ? 40 : 0)); break;
                case K_CHAIN: if (adx > 1600 && adx < 12000) add(0, 0, A_SUPER, dir, sw + 30); break;
                case K_COUNTER: if (adx < 1500) add(0, 0, A_SUPER, dir, sw); break;
                case K_MINE: if (adx < 5500 && ady < 800) add(0, 0, A_SUPER, dir, sw); break;
            }
        }

        int tot = 0;
        for (int k = 0; k < nc; ++k) tot += cs[k].w;
        if (tot <= 0) return a;
        int pick = rng.uniform(tot);
        for (int k = 0; k < nc; ++k) {
            pick -= cs[k].w;
            if (pick < 0) {
                a.mx = cs[k].mx; a.my = cs[k].my; a.act = cs[k].act; a.face = cs[k].face;
                if (plan_a && plan_n) {
                    if (a.act == A_GUARD) { *plan_a = a; *plan_n = 6 + rng.uniform(9); }
                    else if (a.act == A_NONE && a.my == 0 && a.mx != 0) { *plan_a = a; *plan_n = 5 + rng.uniform(8); }
                    else *plan_n = 0;
                }
                return a;
            }
        }
        return a;
    }
};

inline double trouble_of(const Game& g, int idx) {
    const Player& P = g.p[idx];
    const Config& cf = g.cf;
    if (P.st == S_KO || P.hp <= 0) return 0;
    double v = 0;
    if (P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED || P.st == S_LOCKED || P.st == S_THROWN) v = 85.0;
    else if (P.st == S_DOWN || P.st == S_GETUP || P.st == S_BREAK) v = 50.0;
    else if (P.st == S_LAND || P.st == S_GSTUN) v = 18.0;
    else if (is_attack(P.st) && P.hit == 0 && P.len > 0) {
        const MoveData& m = cf.m(attack_move(P.st));
        if (P.f > m.s + m.a) v = 20.0;
    }
    if (v > 0) {
        bool near_e = false;
        for (int j = 0; j < g.n; ++j)
            if (team(cf, j) != team(cf, idx) && g.alive(j) && iabs(g.p[j].x - P.x) < 4500 && iabs(g.p[j].y - P.y) < 3000) near_e = true;
        if (!near_e) v *= 0.35;
    }
    return v;
}

double eval_game(const Game& g, int me_idx) {
    const Config& cf = g.cf;
    const int mode = (int)cf.mode;
    const Player& me = g.p[me_idx];

    if (mode == 0) {
        if (g.over) {
            if (g.winner == me_idx) return 50000.0 + me.hp * 0.1;
            if (g.winner < 0) return 0.0;
            return -50000.0;
        }
        const Player& op = g.p[1 - me_idx];
        double s = (double)(me.hp - op.hp);
        s += (me.en - op.en) * 0.04;
        if (me.en >= 3 * cf.en_bar) s += 15;
        if (op.en >= 3 * cf.en_bar) s -= 15;
        s += (me.gd - op.gd) * 0.015;
        s -= trouble_of(g, me_idx);
        s += trouble_of(g, 1 - me_idx);
        s -= g.sts[me_idx].bursts * 75.0;
        s += g.sts[1 - me_idx].bursts * 25.0;
        i64 lo = g.xmin(), hi = g.xmax();
        if (iabs(me.x - op.x) < 4000) {
            i64 ml = me.x - lo, mr = hi - me.x;
            if (ml < 2600) s -= (2600 - ml) * 0.045;
            if (mr < 2600) s -= (2600 - mr) * 0.045;
        }
        return s;
    }

    if (mode == 1) {
        auto score_exact = [&](int j) -> double {
            int rk[MAXP];
            g.ranks(rk);
            static const double FPTS[6] = {3, 2, 1, 0, -1, -2};
            double pts = 0;
            int same = 0, better = 0;
            for (int k = 0; k < g.n; ++k) {
                if (rk[k] < rk[j]) ++better;
                if (rk[k] == rk[j]) ++same;
            }
            for (int b = 0; b < same; ++b) if (better + b < 6) pts += FPTS[better + b];
            pts /= same;
            return pts + (double)g.sts[j].kills;
        };
        if (g.over) {
            double my_s = score_exact(me_idx), val = 0;
            for (int j = 0; j < g.n; ++j) if (j != me_idx) {
                double sj = score_exact(j);
                if (my_s > sj + 1e-6) val += 1.0;
                else if (my_s > sj - 1e-6) val += 0.5;
            }
            return val * 10000.0 + (g.winner == me_idx ? 15000.0 : 0.0) + me.hp * 0.2;
        }
        double pscore[MAXP];
        double min_hp = 1e18, max_hp = -1e18;
        int nal = 0;
        for (int j = 0; j < g.n; ++j) if (g.alive(j)) {
            min_hp = std::min(min_hp, (double)g.p[j].hp);
            max_hp = std::max(max_hp, (double)g.p[j].hp);
            ++nal;
        }
        for (int j = 0; j < g.n; ++j) {
            double rp = 0;
            if (g.alive(j)) {
                rp = 1.0 + 2.0 * (nal > 1 ? (g.p[j].hp - min_hp) / (max_hp - min_hp + 1.0) : 1.0);
            } else {
                int better_dead = 0, nd = g.n - nal;
                for (int k = 0; k < g.n; ++k)
                    if (!g.alive(k) && (g.dead_t[k] > g.dead_t[j] || (g.dead_t[k] == g.dead_t[j] && k < j))) ++better_dead;
                rp = nd > 1 ? (double)(nd - 1 - better_dead) / (double)(nd - 1) : 0.0;
            }
            pscore[j] = rp + (double)g.sts[j].kills;
        }
        double val = 0;
        for (int j = 0; j < g.n; ++j) if (j != me_idx) {
            double diff = pscore[me_idx] - pscore[j];
            val += std::tanh(diff * 1.6);
        }
        double extra = 0;
        if (g.alive(me_idx)) {
            double enemy_k = 0;
            for (int j = 0; j < g.n; ++j) if (j != me_idx) enemy_k += g.sts[j].kills;
            extra = (0.004 * me.hp + 0.8 * g.sts[me_idx].kills - 0.2 * enemy_k - trouble_of(g, me_idx) / 180.0) * 600.0;
        }
        return val * 10000.0 + extra - g.sts[me_idx].bursts * 12000.0;
    }

    int my_t = team(cf, me_idx);
    i64 hp_sum[MAXP] = {};
    int live_cnt[MAXP] = {};
    int teams_seen[MAXP] = {};
    for (int j = 0; j < g.n; ++j) {
        int t = team(cf, j);
        if (g.alive(j)) { hp_sum[t] += g.p[j].hp; ++live_cnt[t]; }
        teams_seen[t] = 1;
    }
    if (g.over) {
        if (g.winner_team < 0) return 0.0;
        if (g.winner_team == my_t) return 50000.0;
        return -50000.0;
    }
    auto tval = [&](int t) { return (double)hp_sum[t] + live_cnt[t] * 160.0; };
    int nteams = 0;
    double other_max = -1e18, sum_diff = 0;
    for (int t = 0; t < MAXP; ++t) if (teams_seen[t]) {
        ++nteams;
        if (t != my_t) {
            if (tval(t) > other_max) other_max = tval(t);
            sum_diff += tval(my_t) - tval(t);
        }
    }
    double s = (nteams <= 2) ? (tval(my_t) - other_max) : ((tval(my_t) - other_max) * 1.5 + sum_diff * 0.4);
    s *= 0.35;
    s -= trouble_of(g, me_idx) * 0.8;
    s -= g.sts[me_idx].bursts * 55.0;
    s += (me.en - 1500) * 0.015;
    for (int j = 0; j < g.n; ++j) {
        int t = team(cf, j);
        if (j != me_idx && t == my_t) s -= trouble_of(g, j) * 0.3;
        else if (t != my_t) s += trouble_of(g, j) * 0.4;
    }
    return s;
}

} // namespace

#ifdef PROFILE_TIME
#include <cstdio>
#endif

struct Bot {
    static constexpr int PREF_SKILL = -1; // override for testing

    struct PData {
        Player ph[16][MAXP];
        double logw;
        Action plan_a[MAXP];
        int plan_n[MAXP];
    };

    GameInfo gi;
    int me_idx = 0, n = 2, delay = 6, max_steps = 1800;
    Config cf;
    std::shared_ptr<const Map> map;

    std::vector<Game> games;      // pool: [0]=base, [1..NP]=poolA, [NP+1..2*NP]=poolB, [2*NP+1]=rollout sim
    std::vector<PData> pdatas;    // 2*NP
    Game* curP[NP];
    Game* dstP[NP];
    PData* curD[NP];
    PData* dstD[NP];
    Game* base_g = nullptr;
    Game* sim_g = nullptr;

    std::vector<Player> ally_hist;   // n * ms
    std::vector<Player> enemy_hist;  // n * ms (exact at u <= t - delay)
    std::vector<Action> my_acts;     // ms
    std::vector<Obj> ally_objs;      // ms * MAXOBJ
    std::vector<int> ally_no;        // ms
    std::vector<uint8_t> enemy_seen; // u known in enemy_hist
    int lasthit_est[MAXP] = {-1,-1,-1,-1,-1,-1};
    int kills_est[MAXP] = {0};
    int dead_t_est[MAXP] = {-1,-1,-1,-1,-1,-1};

    // habit counters
    i64 obs_frames[MAXP] = {};
    i64 obs_guard[MAXP] = {};
    i64 obs_atk_start[MAXP] = {};
    i64 obs_throw_start[MAXP] = {};
    i64 obs_jump_start[MAXP] = {};
    i64 obs_skill_start[MAXP] = {};
    i64 obs_super_start[MAXP] = {};
    i64 burst_frames[MAXP] = {};
    i64 burst_count[MAXP] = {};

    Player init_p[MAXP];
    bool initialized = false;

    int choose_skill(const GameInfo& g) {
        gi = g;
        if (PREF_SKILL >= 0) return PREF_SKILL;
        if (g.boss() >= 0) return K_BLINK;
        if (g.cf.mode == 2) return K_MINE;
        return K_MINE;
    }

    void init(const GameInfo& g) {
        gi = g;
        me_idx = g.seat;
        n = g.n;
        cf = g.cf;
        map = g.map;
        delay = (int)cf.delay;
        if (delay < 0) delay = 0;
        if (delay > 12) delay = 12;
        max_steps = (int)cf.steps + 16;

        int sk[MAXP];
        for (int i = 0; i < MAXP; ++i) sk[i] = i < n ? g.skill[i] : 0;
        games.reserve(2 * NP + 4);
        for (int i = 0; i < 2 * NP + 4; ++i) {
            games.emplace_back(cf, map, sk, 12345 + i, false);
            games.back().keep_hist = false;
            games.back().record = false;
            games.back().hits.reserve(64);
        }
        for (int i = 0; i < NP; ++i) {
            curP[i] = &games[1 + i];
            dstP[i] = &games[1 + NP + i];
        }
        pdatas.resize(2 * NP);
        for (int i = 0; i < NP; ++i) {
            curD[i] = &pdatas[i];
            dstD[i] = &pdatas[NP + i];
        }
        base_g = &games[0];
        sim_g = &games[2 * NP + 1];

        ally_hist.resize((size_t)n * max_steps);
        enemy_hist.resize((size_t)n * max_steps);
        my_acts.resize(max_steps);
        ally_objs.resize((size_t)max_steps * MAXOBJ);
        ally_no.assign(max_steps, 0);
        enemy_seen.assign(max_steps, 0);
        initialized = true;
    }

    bool is_ally(int j) const { return team(cf, j) == team(cf, me_idx); }

    const Player& exact_p(int u, int k) const {
        if (u < 0) u = 0;
        if (u > max_steps - 1) u = max_steps - 1;
        if (is_ally(k)) return ally_hist[(size_t)k * max_steps + u];
        if (enemy_seen[u]) return enemy_hist[(size_t)k * max_steps + u];
        return init_p[k];
    }

    void process_new_exact_enemies(int t) {
        // At time t, enemy states up to u = max(0, t - delay) are exact.
        int u_max = t - delay;
        if (u_max < 0) u_max = 0;
        if (u_max >= max_steps) u_max = max_steps - 1;
        for (int u = 0; u <= u_max; ++u) {
            if (enemy_seen[u]) continue;
            enemy_seen[u] = 1;
            for (int j = 0; j < n; ++j) {
                if (is_ally(j)) continue;
                const Player& P = enemy_hist[(size_t)j * max_steps + u];
                if (u == 0) { obs_frames[j]++; continue; }
                const Player& Prev = enemy_hist[(size_t)j * max_steps + (u - 1)];
                obs_frames[j]++;
                if (P.st == S_GUARD) obs_guard[j]++;
                if (is_attack(P.st) && (!is_attack(Prev.st) || P.f < Prev.f)) obs_atk_start[j]++;
                if (P.st == S_THROW && Prev.st != S_THROW) obs_throw_start[j]++;
                if (P.st == S_JUMPSQ && Prev.st != S_JUMPSQ) obs_jump_start[j]++;
                if (P.st == S_SKILL && Prev.st != S_SKILL) obs_skill_start[j]++;
                if (P.st == S_SUPER && Prev.st != S_SUPER) obs_super_start[j]++;
                bool can_b = (Prev.st == S_HIT || Prev.st == S_AIRHIT || Prev.st == S_PULLED) && !Prev.kd && Prev.en >= cf.en_bar && Prev.combo >= 1;
                if (can_b) {
                    burst_frames[j]++;
                    if (P.st == S_BURST) burst_count[j]++;
                }
                // lasthit & kills estimation for game step u-1
                if (P.hp < Prev.hp && u - 1 >= 0) {
                    int lh = Prev.lk >= 0 ? (int)Prev.lk : -1;
                    if (lh < 0 || is_ally(lh) || lh == j) {
                        int best = -1; i64 bd = 0;
                        for (int e = 0; e < n; ++e) {
                            if (e == j || is_ally(e)) continue;
                            const Player& EP = enemy_hist[(size_t)e * max_steps + (u - 1)];
                            if (EP.st == S_KO) continue;
                            i64 d = iabs(EP.x - Prev.x) + iabs(EP.y - Prev.y);
                            // prefer attackers
                            if (is_attack(EP.st) || EP.st == S_SKILL || EP.st == S_SUPER) d -= 1500;
                            if (best < 0 || d < bd) { best = e; bd = d; }
                        }
                        lh = best;
                    }
                    if (lh >= 0) lasthit_est[j] = lh;
                }
                if (P.st == S_KO && Prev.st != S_KO) {
                    dead_t_est[j] = u;
                    int k = lasthit_est[j];
                    if (k >= 0 && k != j) kills_est[k]++;
                }
            }
        }
    }

    PolicyParams enemy_params(int j, RNG& rng, bool jitter) const {
        PolicyParams p;
        p.aggr = 55; p.guard = 38; p.throw_w = 28; p.burst_p = 35;
        p.jump_w = 25; p.skill_w = 50; p.super_w = 65;
        if (obs_frames[j] > 90) {
            double w = std::min(0.75, (double)obs_frames[j] / 600.0);
            auto blend = [&](int base, double obs, int lo, int hi) {
                int v = (int)(base * (1.0 - w) + obs * w + 0.5);
                return std::max(lo, std::min(hi, v));
            };
            double gf = 100.0 * obs_guard[j] / (double)obs_frames[j];
            p.guard = blend(38, gf * 1.4, 8, 85);
            double atk_rate = obs_atk_start[j] / (double)std::max(1.0, (double)obs_frames[j] / 60.0); // per second
            p.aggr = blend(55, atk_rate * 22.0, 15, 95);
            double throw_rate = obs_throw_start[j] / (double)std::max(1.0, (double)obs_frames[j] / 60.0);
            p.throw_w = blend(28, throw_rate * 22.0, 3, 85);
            double jr = obs_jump_start[j] / (double)std::max(1.0, (double)obs_frames[j] / 60.0);
            p.jump_w = blend(25, jr * 15.0, 5, 80);
            double sr = obs_skill_start[j] / (double)std::max(1.0, (double)obs_frames[j] / 60.0);
            p.skill_w = blend(50, sr * 40.0, 10, 95);
            if (burst_frames[j] > 25) {
                double bp = 1000.0 * burst_count[j] / (double)burst_frames[j];
                p.burst_p = (int)(p.burst_p * 0.3 + bp * 0.7);
                p.burst_p = std::max(0, std::min(250, p.burst_p));
            }
        }
        if (jitter) {
            int arch = rng.uniform(100);
            if (arch < 22) { // aggressive rushdown
                p.aggr = p.aggr * 2 / 5 + 88 * 3 / 5;
                p.guard = p.guard * 2 / 5 + 14 * 3 / 5;
                p.jump_w = p.jump_w / 2 + 18;
                p.skill_w = std::min(95, p.skill_w + 20);
            } else if (arch < 40) { // turtle / thrower / punisher
                p.guard = p.guard / 3 + 72 * 2 / 3;
                p.throw_w = p.throw_w / 2 + 50;
                p.aggr = p.aggr * 2 / 3;
                p.jump_w = std::max(5, p.jump_w - 12);
            } else if (arch < 55) { // mobile mixup / jumper
                p.jump_w = std::min(90, p.jump_w + 30);
                p.throw_w = std::min(85, p.throw_w + 20);
                p.aggr = std::min(95, p.aggr + 10);
                p.guard = std::max(10, p.guard - 10);
            }
            auto jit = [&](int v, int span, int lo, int hi) { return std::max(lo, std::min(hi, v + rng.uniform(2 * span + 1) - span)); };
            p.aggr = jit(p.aggr, 18, 5, 100);
            p.guard = jit(p.guard, 15, 0, 95);
            p.throw_w = jit(p.throw_w, 12, 0, 90);
            p.burst_p = jit(p.burst_p, 15, 0, 260);
            p.jump_w = jit(p.jump_w, 10, 0, 90);
            p.skill_w = jit(p.skill_w, 15, 0, 100);
            p.super_w = jit(p.super_w, 20, 20, 100);
        }
        return p;
    }

    void build_base(int t) {
        int t0 = t - delay;
        if (t0 < 0) t0 = 0;
        Game& g = *base_g;
        g.t = t0;
        g.n = n;
        g.over = false;
        g.winner = -1;
        g.winner_team = -1;
        g.reason = 0;
        g.keep_hist = false;
        g.record = false;
        g.no = 0;
        for (int i = 0; i < n; ++i) {
            g.p[i] = is_ally(i) ? ally_hist[(size_t)i * max_steps + t0] : o_ref->p[i];
            g.lasthit[i] = lasthit_est[i];
            g.dead_t[i] = dead_t_est[i];
            g.killer[i] = -1;
            g.sts[i].kills = kills_est[i];
            g.sts[i].dmg = 0;
        }
        // Objects: non-ally owned from current o.objs (exact at t0), ally-owned from recorded ally_objs at t0
        auto add_obj_uniq = [&](const Obj& w) {
            if (g.no >= MAXOBJ) return;
            for (int k = 0; k < g.no; ++k) {
                if (g.o[k].kind == w.kind && iabs(g.o[k].x - w.x) < 200 && iabs(g.o[k].y - w.y) < 200 && g.o[k].vx == w.vx) {
                    // possible duplicate (reflected wave): prefer current o.objs version (added first)
                    return;
                }
            }
            g.o[g.no++] = w;
        };
        for (const Obj& w : o_ref->objs) {
            if (!is_ally((int)w.owner)) add_obj_uniq(w);
        }
        int ono = ally_no[t0];
        for (int k = 0; k < ono && k < MAXOBJ; ++k) {
            const Obj& w = ally_objs[(size_t)t0 * MAXOBJ + k];
            if (is_ally((int)w.owner)) add_obj_uniq(w);
        }
    }

    const Obs* o_ref = nullptr;
    int t0_ref(int t) const { int x = t - delay; return x < 0 ? 0 : x; }

    double rollout_one(const Game& start_g, const PData& start_d, int t0,
                       const Action& a0, uint32_t rseed,
                       const PolicyParams& self_pp, const PolicyParams* ep_in, int H) {
        clone_state(*sim_g, start_g);
        RNG rng(rseed);
        Player hist_p[RING][MAXP];
        FightPolicy fp(*sim_g);
        PolicyParams ep[MAXP];
        for (int j = 0; j < n; ++j) ep[j] = ep_in[j];
        PolicyParams sp = self_pp;
        int self_style = rng.uniform(100);
        if (self_style < 18) sp.style = 1;
        else if (self_style < 28) sp.style = 2;

        double acc = 0;
        double wsum = 0;
        const int my_t = team(cf, me_idx);
        Action acts[MAXP], plan_a[MAXP];
        int plan_n[MAXP] = {};
        Player vp[MAXP];
        int c1 = H / 4, c2 = H / 2, c3 = (3 * H) / 4, c4 = H - 1;
        for (int r = 0; r < H; ++r) {
            if (r >= delay) memcpy(hist_p[r % RING], sim_g->p, sizeof(Player) * (size_t)n);
            for (int i = 0; i < n; ++i) {
                acts[i] = Action();
                const Player& P = sim_g->p[i];
                if (P.st == S_KO || P.hp <= 0) continue;
                if (!can_decide_now(*sim_g, P) && !(i == me_idx && r == 0)) continue;
                if (i == me_idx && r == 0) {
                    acts[i] = a0; acts[i].ok = true; acts[i].msg = Message{};
                    continue;
                }
                for (int m = 0; m < n; ++m) {
                    if (m == i || team(cf, m) == team(cf, i)) vp[m] = sim_g->p[m];
                    else if (r < delay) {
                        int u = start_g.t + r - delay;
                        if (u < 0) u = 0;
                        if (u <= t0) vp[m] = exact_p(u, m);
                        else vp[m] = start_d.ph[u - t0][m];
                    } else vp[m] = hist_p[(r - delay) % RING][m];
                }
                if (i == me_idx) acts[i] = fp.run(i, vp, rng, sp, true, plan_a + i, plan_n + i);
                else if (team(cf, i) == my_t) acts[i] = fp.run(i, vp, rng, self_pp, false, plan_a + i, plan_n + i);
                else acts[i] = fp.run(i, vp, rng, ep[i], false, plan_a + i, plan_n + i);
            }
            sim_g->step(acts);
            double w = 0;
            if (r == c1 - 1) w = 6;
            else if (r == c2 - 1) w = 8;
            else if (r == c3 - 1) w = 10;
            else if (r == c4) w = 16;
            if (sim_g->over) {
                w += (40.0 - wsum);
                acc += eval_game(*sim_g, me_idx) * w;
                wsum = 40;
                break;
            }
            if (w > 0) {
                acc += eval_game(*sim_g, me_idx) * w;
                wsum += w;
            }
        }
        if (wsum < 40) acc += eval_game(*sim_g, me_idx) * (40.0 - wsum);
        return acc / 40.0;
    }

    void belief_filter(int t, int N) {
        int t0 = t - delay;
        if (t0 < 0) t0 = 0;
        for (int k = 0; k < N; ++k) {
            clone_state(*curP[k], *base_g);
            curD[k]->logw = 0;
            for (int j = 0; j < MAXP; ++j) curD[k]->plan_n[j] = 0;
        }
        FightPolicy fp(*curP[0]); // only uses cf fields and passed g in run? careful: fp stores g ref!
        (void)fp;
        RNG rngs[NP];
        for (int k = 0; k < N; ++k) rngs[k] = RNG((uint32_t)(t * 2654435761u + k * 40503u + 17u));

        PolicyParams base_ep[MAXP];
        for (int j = 0; j < n; ++j) base_ep[j] = enemy_params(j, rngs[0], false);

        int nh = t - t0;
        Player vp[MAXP];
        Action acts[MAXP];

        for (int s = t0; s < t; ++s) {
            int idx = s - t0;
            for (int slot = 0; slot < N; ++slot) {
                Game* g = curP[slot];
                PData* pd = curD[slot];
                memcpy(pd->ph[idx], g->p, sizeof(Player) * (size_t)n);
                FightPolicy fpol(*g);
                for (int j = 0; j < n; ++j) {
                    acts[j] = Action();
                    const Player& P = g->p[j];
                    if (P.st == S_KO || P.hp <= 0) continue;
                    if (j == me_idx) {
                        acts[j] = my_acts[s];
                        acts[j].ok = true;
                        acts[j].msg = Message{};
                    } else if (is_ally(j)) {
                        acts[j] = infer_act(ally_hist[(size_t)j * max_steps + s], ally_hist[(size_t)j * max_steps + s + 1]);
                    } else {
                        for (int m = 0; m < n; ++m) {
                            if (m == j || team(cf, m) == team(cf, j)) vp[m] = g->p[m];
                            else {
                                int u = s - delay;
                                if (u < 0) u = 0;
                                if (u <= t0 || u >= s) vp[m] = exact_p(u, m);
                                else vp[m] = pd->ph[u - t0][m];
                            }
                        }
                        PolicyParams epj = base_ep[j];
                        // slight per-particle personality variation for diversity in prior
                        int pj = ((int)(pdatas[0].logw * 0)) + slot;
                        if (slot % 4 == 0) { epj.aggr = std::min(100, epj.aggr + 15); epj.guard = std::max(0, epj.guard - 10); }
                        else if (slot % 4 == 1) { epj.guard = std::min(95, epj.guard + 15); }
                        else if (slot % 4 == 2) { epj.throw_w = std::min(90, epj.throw_w + 20); }
                        (void)pj;
                        acts[j] = fpol.run(j, vp, rngs[slot], epj, false, curD[slot]->plan_a, curD[slot]->plan_n);
                    }
                }
                g->step(acts);

                const Player& real_me = ally_hist[(size_t)me_idx * max_steps + s + 1];
                const Player& sme = g->p[me_idx];
                double cost = 0;
                i64 dhp = iabs(sme.hp - real_me.hp);
                cost += dhp * 5.0;
                i64 den = iabs(sme.en - real_me.en);
                cost += den * 0.30;
                i64 dgd = iabs(sme.gd - real_me.gd);
                cost += dgd * 0.08;
                i64 dx = iabs(sme.x - real_me.x), dy = iabs(sme.y - real_me.y);
                cost += (double)(dx + dy) * 0.025;
                if (sme.st != real_me.st) {
                    bool sh = hurt_state(sme.st) || sme.st == S_LOCKED || sme.st == S_DOWN || sme.st == S_THROWN;
                    bool rh = hurt_state(real_me.st) || real_me.st == S_LOCKED || real_me.st == S_DOWN || real_me.st == S_THROWN;
                    cost += (sh != rh) ? 1500.0 : 150.0;
                } else if (sme.len > 0) {
                    cost += (double)iabs(sme.f - real_me.f) * 6.0;
                }
                cost += (double)iabs(sme.inv - real_me.inv) * 6.0;
                cost += (double)iabs(sme.combo - real_me.combo) * 80.0;
                double dl = -cost * 0.012;
                if (dl < -30.0) dl = -30.0;
                pd->logw += dl;
            }
            // Resample into dst buffers
            double maxlw = -1e18;
            for (int k = 0; k < N; ++k) maxlw = std::max(maxlw, curD[k]->logw);
            double w[NP];
            double sumw = 0;
            for (int k = 0; k < N; ++k) {
                double e = std::exp(std::max(-40.0, curD[k]->logw - maxlw));
                e = std::max(e, 0.01); // floor to avoid extinction
                w[k] = e;
                sumw += e;
            }
            int best1 = 0, best2 = 1;
            if (w[1] > w[0]) std::swap(best1, best2);
            for (int k = 2; k < N; ++k) {
                if (w[k] > w[best1]) { best2 = best1; best1 = k; }
                else if (w[k] > w[best2]) best2 = k;
            }
            int sel[NP];
            sel[0] = best1; sel[1] = best2;
            double cdf[NP], c = 0;
            for (int k = 0; k < N; ++k) { c += w[k] / sumw; cdf[k] = c; }
            double u_start = (double)(rngs[0].next() & 0xFFFFFF) / 16777216.0 / (double)(N - 2);
            int src = 0;
            c = cdf[0];
            for (int slot = 2; slot < N; ++slot) {
                double target = u_start + (double)(slot - 2) / (double)(N - 2);
                while (src < N - 1 && target > c) { ++src; c = cdf[src]; }
                sel[slot] = src;
            }
            // curP and dstP always point to disjoint physical pools (alternating A/B each hidden step)
            for (int slot = 0; slot < N; ++slot) {
                int sidx = sel[slot];
                if (dstP[slot] != curP[sidx]) {
                    clone_state(*dstP[slot], *curP[sidx]);
                    memcpy(dstD[slot]->ph, curD[sidx]->ph, sizeof(Player) * 16 * MAXP);
                    for (int j = 0; j < n; ++j) dstD[slot]->plan_a[j] = curD[sidx]->plan_a[j];
                    memcpy(dstD[slot]->plan_n, curD[sidx]->plan_n, sizeof(int) * MAXP);
                }
                dstD[slot]->logw = 0;
            }
            for (int slot = 0; slot < N; ++slot) {
                std::swap(curP[slot], dstP[slot]);
                std::swap(curD[slot], dstD[slot]);
            }
        }
    }

    Action decide(const Obs& o) {
        double t_begin = cpu_ms_now();
        o_ref = &o;
        int t = (int)o.t;
        if (t >= max_steps - 2) t = max_steps - 3;
        // Record current known states
        for (int i = 0; i < n; ++i) {
            ally_hist[(size_t)i * max_steps + t] = o.p[i]; // exact for allies; for enemies filled below for game time t-delay
        }
        // Enemy hist at game time u_obs = max(0, t - delay)
        int u_obs = t - delay;
        if (u_obs < 0) u_obs = 0;
        for (int i = 0; i < n; ++i) {
            if (!is_ally(i)) enemy_hist[(size_t)i * max_steps + u_obs] = o.p[i];
        }
        if (t == 0) {
            for (int i = 0; i < n; ++i) init_p[i] = o.p[i];
        }
        int ano = 0;
        for (const Obj& w : o.objs) {
            if (is_ally((int)w.owner) && ano < MAXOBJ) ally_objs[(size_t)t * MAXOBJ + ano++] = w;
        }
        ally_no[t] = ano;
        process_new_exact_enemies(t);

        Action result;
        // Fill target estimate from belief or obs
        build_base(t);
        belief_filter(t, NP);
        // Override enemy entries in ally_hist? Note we wrote o.p[i] (delayed!) into ally_hist[i][t] for enemies,
        // but exact_p() only reads ally_hist for is_ally(i) -> safe!

        // Compute estimated enemy positions from particles for candidate generation
        i64 est_x[MAXP] = {}, est_y[MAXP] = {};
        for (int k = 0; k < NP; ++k) {
            for (int i = 0; i < n; ++i) { est_x[i] += curP[k]->p[i].x; est_y[i] += curP[k]->p[i].y; }
        }
        for (int i = 0; i < n; ++i) { est_x[i] /= NP; est_y[i] /= NP; }

        const Player& me = o.me();
        int tj = -1;
        i64 bd = 0;
        for (int j = 0; j < n; ++j) {
            if (is_ally(j) || !o.alive(j)) continue;
            i64 d = iabs(est_x[j] - me.x) + iabs(est_y[j] - me.y);
            if (tj < 0 || d < bd) { tj = j; bd = d; }
        }

        // Candidate generation
        Action cands[64];
        int nc = 0;
        auto addc = [&](i64 mx, i64 my, i64 act, i64 face) {
            Action a = mk_act(mx, my, act, face);
            for (int k = 0; k < nc; ++k)
                if (cands[k].mx == a.mx && cands[k].my == a.my && cands[k].act == a.act && cands[k].face == a.face) return;
            cands[nc++] = a;
        };

        i64 dir = 1;
        if (tj >= 0) dir = (est_x[tj] >= me.x) ? 1 : -1;
        else dir = me.face;

        addc(0, 0, A_NONE, dir);
        addc(dir, 0, A_NONE, dir);
        addc(-dir, 0, A_NONE, dir);
        addc(-dir, 0, A_NONE, -dir);
        addc(0, 1, A_NONE, dir);
        addc(dir, 1, A_NONE, dir);
        addc(-dir, 1, A_NONE, dir);
        addc(0, -1, A_NONE, dir);
        addc(dir, -1, A_NONE, dir);
        addc(0, 0, A_GUARD, dir);
        addc(0, 0, A_GUARD, -dir);
        addc(dir, 0, A_DASH, dir);
        addc(-dir, 0, A_DASH, dir);
        addc(-dir, 0, A_DASH, -dir);
        addc(0, 0, A_LIGHT, dir);
        addc(0, 0, A_HEAVY, dir);
        addc(0, 1, A_HEAVY, dir);
        addc(0, -1, A_HEAVY, dir);
        addc(dir, 0, A_THROW, dir);
        addc(-dir, 0, A_THROW, dir);
        addc(0, 0, A_SKILL, dir);
        addc(0, 0, A_SUPER, dir);
        addc(0, 0, A_BURST, dir);
        if (cf.mode != 0 && tj >= 0) {
            // also attack facing another nearby enemy if on other side
            for (int j = 0; j < n; ++j) {
                if (j == tj || is_ally(j) || !o.alive(j)) continue;
                i64 d2 = est_x[j] - me.x;
                if (iabs(d2) < 4000 && isign(d2) != 0 && isign(d2) != dir) {
                    addc(0, 0, A_LIGHT, isign(d2));
                    addc(0, 0, A_HEAVY, isign(d2));
                    addc(0, 0, A_SKILL, isign(d2));
                }
            }
        }

        // Dedup by first-step effect from belief particle 0
        {
            Action ded[64];
            int nd = 0;
            Game* tmp = &games[2 * NP + 2];
            uint64_t keys[64];
            Action acts[MAXP];
            for (int c = 0; c < nc; ++c) {
                clone_state(*tmp, *curP[0]);
                for (int j = 0; j < n; ++j) acts[j] = (j == me_idx) ? cands[c] : Action();
                tmp->step(acts);
                uint64_t h = 1469598103934665603ULL;
                auto mix = [&](i64 v) { h ^= (uint64_t)v; h *= 1099511628211ULL; };
                const Player& P = tmp->p[me_idx];
                mix(P.x); mix(P.y); mix(P.vx); mix(P.vy); mix(P.st); mix(P.f); mix(P.len); mix(P.face); mix(P.en); mix(P.plat); mix(P.hp); mix(P.gd); mix(P.aux);
                i64 esum = 0;
                for (int j = 0; j < n; ++j) if (!is_ally(j)) esum += tmp->p[j].hp * 7 + tmp->p[j].x;
                mix(esum);
                bool dup = false;
                for (int k = 0; k < nd; ++k) if (keys[k] == h) { dup = true; break; }
                if (!dup) { keys[nd] = h; ded[nd++] = cands[c]; }
            }
            for (int k = 0; k < nd; ++k) cands[k] = ded[k];
            nc = nd;
        }

        const double budget_ms = 5.5;
        PolicyParams self_pp;
        self_pp.super_w = 85;
        self_pp.burst_p = 10;
        self_pp.aggr = 62;
        self_pp.guard = 32;

        int H = (n == 2) ? 48 : 42;
        double sums[64] = {};
        int cnts[64] = {};
        RNG rr((uint32_t)(t * 2246822519u + 12345u));

        int active[64];
        int na = nc;
        for (int i = 0; i < nc; ++i) active[i] = i;
        auto mean_of = [&](int c) { return cnts[c] ? sums[c] / cnts[c] : -1e18; };

        int round = 0;
        while (true) {
            double el = cpu_ms_now() - t_begin;
            if (round >= 4 && el > budget_ms * 0.45) break;
            if (el > budget_ms * 0.60) break;
            int pk = rr.uniform(NP);
            uint32_t rseed = rr.next();
            PolicyParams epj[MAXP];
            for (int j = 0; j < n; ++j) epj[j] = enemy_params(j, rr, true);
            for (int i = 0; i < na; ++i) {
                int c = active[i];
                sums[c] += rollout_one(*curP[pk], *curD[pk], t0_ref(t), cands[c], rseed, self_pp, epj, H);
                ++cnts[c];
            }
            ++round;
            std::sort(active, active + na, [&](int a, int b) { return mean_of(a) > mean_of(b); });
            if (round >= 8 && na > 10 && (el > budget_ms * 0.30 || round >= 12)) na = 10;
        }
        std::sort(active, active + na, [&](int a, int b) { return mean_of(a) > mean_of(b); });
        if (na > 10) na = 10;

        while (cpu_ms_now() - t_begin < budget_ms * 0.75) {
            int pk = rr.uniform(NP);
            uint32_t rseed = rr.next();
            PolicyParams epj[MAXP];
            for (int j = 0; j < n; ++j) epj[j] = enemy_params(j, rr, true);
            for (int i = 0; i < na; ++i) {
                int c = active[i];
                sums[c] += rollout_one(*curP[pk], *curD[pk], t0_ref(t), cands[c], rseed, self_pp, epj, H);
                ++cnts[c];
            }
            std::sort(active, active + na, [&](int a, int b) { return mean_of(a) > mean_of(b); });
            if (cpu_ms_now() - t_begin > budget_ms * 0.72 && cnts[active[na - 1]] >= 6) {
                na = std::min(na, 5);
                break;
            }
        }
        std::sort(active, active + na, [&](int a, int b) { return mean_of(a) > mean_of(b); });
        na = std::min(na, 4);

        while (cpu_ms_now() - t_begin < budget_ms) {
            int pk = rr.uniform(NP);
            uint32_t rseed = rr.next();
            PolicyParams epj[MAXP];
            for (int j = 0; j < n; ++j) epj[j] = enemy_params(j, rr, true);
            for (int i = 0; i < na; ++i) {
                int c = active[i];
                sums[c] += rollout_one(*curP[pk], *curD[pk], t0_ref(t), cands[c], rseed, self_pp, epj, H);
                ++cnts[c];
            }
            std::sort(active, active + na, [&](int a, int b) { return mean_of(a) > mean_of(b); });
        }
        int best_c = active[0];
        result = cands[best_c];
        result.ok = true;

        my_acts[t] = result;

        // Messages & lines
        if (o.grouped) {
            if (tj >= 0) result.msg = Message{1, 0, tj};
        }
        if (t == 0) {
            result.say = "武林大会，请赐教";
            result.last_words = "这招…我记住了";
            result.victory = "承让，还有谁？";
        } else {
            if (result.act == A_SUPER && me.en >= 3 * cf.en_bar) result.say = "接我这一式大招！";
            for (int j = 0; j < n; ++j)
                if (!is_ally(j) && o.p[j].hp > 0 && o.p[j].hp < 180) result.say = "到此为止了";
        }
        // Save actual full result (with msg etc. for my_acts only base fields used)
        return result;
    }

    static const int SKILL = K_BLINK;
};

FIGHT_MAIN(Bot)
