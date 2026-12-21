// 刹那 —— 六帧延迟下的状态重建 + 分支推演
#include "fight.hpp"
using namespace fight;
#include <chrono>
#include <cstring>
#include <cmath>
#include <vector>
#include <algorithm>

namespace {
constexpr int RING = 16;
constexpr int NK = 13;
using Clock = std::chrono::steady_clock;
inline int ridx(i64 t) { return (int)((t % RING + RING) % RING); }
inline bool air_ok(int sk, bool sup) {
    if (sup) return sk == K_BLINK || sk == K_CHAIN;
    return sk == K_BLINK || sk == K_WAVE || sk == K_CHAIN || sk == K_MINE;
}

struct Hist {
    Player p[MAXP];
    Obj o[MAXOBJ];
    int no = 0;
    bool ok = false;
};

struct Sim {
    Game g;
    Player ring[RING][MAXP];
    void rec() { for (int j = 0; j < g.n; ++j) ring[ridx(g.t)][j] = g.p[j]; }
};

// 假设种类
enum { H_CONT = 0, H_APP, H_BACK, H_GUARD, H_LIGHT, H_HEAVY, H_THROW, H_JUMP, H_DASHIN, H_SKILL, H_SUPER, H_UPPER, H_DASHBACK };

struct Pred { i64 t = -1; i64 x = 0, y = 0, st = 0, f = 0, face = 0, hp = 0; };
}

struct Bot {
    static const int SKILL = K_BLINK;
    const GameInfo* GI = nullptr;
    int n = 2, seat = 0, mode = 0, myteam = 0;
    Hist hs[RING];
    Action ma[RING];
    double lw[MAXP][NK];
    Pred pr[RING][MAXP][NK];
    i64 last_hitter[MAXP];
    i64 prev_hp[MAXP];
    int budget_us = 5200;
    int H = 36, R = 5;
    bool grouped = false;
    i64 W = 0;

    void init(const GameInfo& gi) {
        GI = &gi; n = gi.n; seat = gi.me(); mode = gi.cf.mode;
        myteam = gi.team_of(seat); grouped = (mode == 2);
        W = gi.M().w;
        for (int j = 0; j < MAXP; ++j) { last_hitter[j] = -1; prev_hp[j] = gi.initial_hp(j); for (int k = 0; k < NK; ++k) lw[j][k] = 1.0; }
        H = n <= 2 ? 18 : (n <= 4 ? 26 : 22);
        R = n <= 2 ? 8 : 5;
    }

    // ---------------- 视觉：敌人延迟 ----------------
    Player view(const Sim& s, int i, int j, int D) const {
        const Game& g = s.g;
        if (j == i) return g.p[j];
        if (team(g.cf, i) == team(g.cf, j)) return g.p[j];
        if (D <= 0 || g.t < D) return g.p[j];
        return s.ring[ridx(g.t - D)][j];
    }

    // ---------------- 基础策略（推演里双方都用它） ----------------
    Action policy(Sim& s, int i, int D, int mdl = 0) const {
        Game& g = s.g;
        const Config& cf = g.cf;
        Player& P = g.p[i];
        Action a;
        if (P.st == S_KO || g.over) return a;
        int k = g.nearest(i);
        if (k < 0) return a;
        const i64 bar = cf.en_bar;
        // 替身脱身
        if ((P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd && P.en >= bar && P.combo >= 1) {
            if (P.combo >= 4 || P.hp < 300 || P.st == S_PULLED) { a.act = A_BURST; return a; }
        }
        if (!can_act(P)) {
            // 连段取消
            if (g.can_cancel(P)) {
                bool gr = g.ground(P);
                Player Q = view(s, i, k, D);
                if (P.hit == 1) {
                    if (P.st == S_L1 || P.st == S_L2) {
                        if (P.en >= 3 * bar && super_ok(g, i, k)) { a.act = A_SUPER; a.face = isign(Q.x - P.x); return a; }
                        a.act = A_LIGHT; return a;
                    }
                    if (P.st == S_AIRL) { a.act = A_HEAVY; if (Q.y < P.y - 900) a.my = -1; return a; }
                    if (P.st == S_L3 || P.st == S_HEAVY || P.st == S_UPPER) {
                        if (P.en >= 3 * bar && super_ok(g, i, k) && P.st != S_UPPER) { a.act = A_SUPER; return a; }
                    }
                } else if (P.hit == 2) {
                    Player Q2 = g.p[k];
                    if (P.st == S_L1) { a.act = A_LIGHT; return a; }
                    if (P.st == S_L2 && Q2.gd <= 320) { a.act = A_LIGHT; return a; }
                }
            }
            return a;
        }
        Player Q = view(s, i, k, D);
        const i64 dx = Q.x - P.x, adx = iabs(dx), dy = Q.y - P.y;
        const i64 dir = dx >= 0 ? 1 : -1;
        a.face = (int)dir;
        bool gr = g.ground(P);
        // 高度差：导航
        if (iabs(dy) > 1100) {
            nav(g, i, Q, a, dir);
            // 空中攻击机会
            if (!gr && P.plat == -2) {
                if (dy < -600 && adx < 900 && P.y > Q.y + 1200) { a.act = A_HEAVY; a.my = -1; return a; }
                if (iabs(dy) < 1400 && adx < 1000) { a.act = A_LIGHT; return a; }
            }
            return a;
        }
        // 同一层
        if (!gr) {
            if (adx < 1100 && iabs(dy) < 1500) {
                if (dy < -500 && P.y > Q.y + 900) { a.act = A_HEAVY; a.my = -1; }
                else a.act = A_LIGHT;
                return a;
            }
            a.mx = (int)dir;
            if (dy > 400 && !P.jumps && P.jt >= cf.jump2_gap && P.vy < 140) a.my = 1;
            return a;
        }
        // 地面自由
        // 友伤检查
        bool ally_in_way = false;
        if (cf.ff) {
            for (int j = 0; j < g.n; ++j) if (j != i && g.alive(j) && team(cf, j) == team(cf, i)) {
                const Player& A = g.p[j];
                if (iabs(A.y - P.y) < cf.body_h && (A.x - P.x) * dir > 0 && iabs(A.x - P.x) < 1500) ally_in_way = true;
            }
        }
        // 对手正在出招且快判定：防 / 闪
        int qm = attack_move(Q.st);
        bool threat = false;
        if (qm >= 0) {
            const MoveData& m = cf.mv[qm];
            i64 reach = m.x1 + cf.half_w;
            if (adx < reach + 250 && Q.f <= m.s + m.a && iabs(dy) < 1800) threat = true;
        }
        if (Q.st == S_SKILL && Q.skill == K_RUSH && Q.f <= cf.mv[M_RUSH].s + 2 && adx < 7000) threat = true;
        if (Q.st == S_THROW && adx < 1400) threat = false;
        bool qguard = (Q.st == S_GUARD || Q.st == S_GSTUN);
        bool qbusy = busy_attacking(Q);
        bool qfree = can_act(Q);
        bool qdown = (Q.st == S_DOWN || Q.st == S_GETUP || Q.st == S_KO);
        bool qhurt = hurt_state(Q.st);
        // 大招机会
        if (P.en >= 3 * bar && super_ok(g, i, k) && !ally_in_way) {
            if (qhurt || qbusy || adx < 3600) { a.act = A_SUPER; return a; }
        }
        if (gr && Q.plat == -2 && adx < 1250 && dy > -500 && dy < 2600 && !ally_in_way && Q.st != S_SLAM) {
            a.act = A_HEAVY; a.my = 1; return a;
        }
        if (threat && adx < 1600) {
            if (Q.plat == -2 && dy > -300 && adx < 1200 && P.en >= 0) { a.act = A_HEAVY; a.my = 1; return a; }
            if (P.dcd == 0 && adx > 700 && Q.st != S_THROW) { a.act = A_DASH; a.mx = (int)-dir; return a; }
            a.act = A_GUARD; return a;
        }
        if (qdown) {
            // 起身压制：走近等着
            if (adx > 1150) a.mx = (int)dir;
            else { a.mx = 0; if (Q.st == S_GETUP && Q.f >= cf.getup_t - 3) a.act = A_LIGHT; }
            return a;
        }
        if (mdl && qfree && adx < 1350 && !qhurt && !qbusy && P.hp < Q.hp && !ally_in_way) { a.act = A_GUARD; return a; }
        if (qguard && adx <= 1050 && !ally_in_way && Q.tprot == 0) { a.act = A_THROW; a.mx = (int)dir; return a; }
        if (qhurt && adx <= 1350 && !ally_in_way) { a.act = A_LIGHT; return a; }
        // 对手收招中：惩罚
        if (qbusy && adx <= 1350 && !ally_in_way) {
            i64 fl = frames_left(Q);
            if (fl > 4) { a.act = A_LIGHT; return a; }
        }
        if (adx <= 1300 && !ally_in_way) {
            if (qfree && Q.st == S_IDLE && P.dcd == 0 && adx > 900 && (Q.hp < P.hp)) { a.act = A_DASH; a.mx = (int)dir; return a; }
            a.act = A_LIGHT; return a;
        }
        // 技能
        if (P.scd == 0 && P.en >= bar && !ally_in_way && (P.en < 2 * bar || qhurt || qbusy || qguard)) {
            Action sk = skill_use(g, i, k, Q, adx, dy);
            if (sk.act) return sk;
        }
        if (P.dcd == 0 && adx > (mdl ? 2900 : 1500) && adx < 4200 && !qguard) { a.act = A_DASH; a.mx = (int)dir; return a; }
        if (adx > 1000) a.mx = (int)dir;
        else if (adx < 650 && qfree) a.mx = (int)-dir;
        return a;
    }

    bool super_ok(const Game& g, int i, int k) const {
        const Player& P = g.p[i];
        const Player& Q = g.p[k];
        if (g.invul(Q)) return false;
        int sk = (int)P.skill;
        if (sk == K_BLINK) return iabs(Q.x - P.x) <= 4200 && iabs(Q.y - P.y) < 2600;
        if (sk == K_CHAIN) return iabs(Q.x - P.x) <= 11000 && iabs(Q.y - P.y) < 2500;
        if (sk == K_RUSH) return iabs(Q.x - P.x) <= 8000 && iabs(Q.y - P.y) < 1800 && (Q.x - P.x) * P.face > 0;
        if (sk == K_WAVE) return (Q.x - P.x) * P.face > 0 && iabs(Q.y - P.y) < 1400;
        if (sk == K_COUNTER) return false;
        if (sk == K_MINE) return (Q.x - P.x) * P.face > 0 && iabs(Q.x - P.x) < 9000 && iabs(Q.y - P.y) < 1200;
        return false;
    }

    Action skill_use(const Game& g, int i, int k, const Player& Q, i64 adx, i64 dy) const {
        const Player& P = g.p[i];
        const Config& cf = g.cf;
        Action a; a.face = (int)isign(Q.x - P.x);
        int sk = (int)P.skill;
        bool gr = g.ground(P);
        if (sk == K_WAVE) {
            if (iabs(dy) < 700 && adx > 2200 && adx < 14000 && (Q.x - P.x) * P.face > 0 && !g.invul(Q)) { a.act = A_SKILL; return a; }
        } else if (sk == K_CHAIN) {
            if (adx > 1400 && adx < 9600 && iabs(dy) < 1600 && !g.invul(Q) && Q.st != S_COUNTER) { a.act = A_SKILL; return a; }
            if (adx <= 1400 && Q.st == S_GUARD && !g.invul(Q)) { a.act = A_SKILL; return a; }
        } else if (sk == K_BLINK) {
            if (adx + iabs(dy) < 6900 && adx > 700 && !g.invul(Q)) { a.act = A_SKILL; return a; }
            if (Q.st == S_GUARD && adx + iabs(dy) < 6900) { a.act = A_SKILL; return a; }
        } else if (sk == K_RUSH) {
            if (gr && adx > 1400 && adx < 6000 && iabs(dy) < 1200 && (Q.x - P.x) * P.face > 0 && !g.invul(Q) && Q.st != S_COUNTER) { a.act = A_SKILL; return a; }
        } else if (sk == K_COUNTER) {
            if (gr && adx < 2200 && (busy_attacking(Q) || Q.st == S_SKILL)) { a.act = A_SKILL; return a; }
        } else if (sk == K_MINE) {
            if (gr && adx > 1500 && adx < 5000 && iabs(dy) < 800) { a.act = A_SKILL; return a; }
        }
        return a;
    }

    void nav(const Game& g, int i, const Player& Q, Action& a, i64 dir) const {
        const Player& P = g.p[i];
        const Config& cf = g.cf;
        const Map& M = g.M();
        i64 dy = Q.y - P.y;
        bool gr = g.ground(P);
        if (gr) {
            if (dy > 900) {
                i64 ty = Q.y, tx = Q.x;
                if (Q.plat >= 0) { const Plat& q = M.plats[(size_t)Q.plat]; tx = iclamp(P.x, q.x0 + 350, q.x1 - 350); }
                i64 aim = ty, ax = tx;
                if (ty - P.y > 3000) {
                    i64 by = P.y;
                    for (size_t q = 0; q < M.plats.size(); ++q) {
                        const Plat& pl = M.plats[q];
                        if (pl.y <= P.y + 200 || pl.y >= ty) continue;
                        if (pl.y - P.y > 5100) continue;
                        i64 cx = iclamp(P.x, pl.x0 + 250, pl.x1 - 250);
                        if (iabs(cx - P.x) > 5200) continue;
                        if (pl.y > by) { by = pl.y; aim = pl.y; ax = cx; }
                    }
                    if (by <= P.y) { aim = P.y + 3000; ax = tx; }
                }
                i64 d = ax - P.x;
                a.mx = iabs(d) > 300 ? (int)isign(d) : 0;
                if (aim - P.y <= 5150) a.my = 1;
                return;
            }
            if (dy < -900 && P.plat >= 0) {
                const Plat& pl = M.plats[(size_t)P.plat];
                if (Q.x >= pl.x0 - 700 && Q.x <= pl.x1 + 700) { a.my = -1; return; }
                i64 ex = (Q.x < pl.x0) ? pl.x0 - 500 : pl.x1 + 500;
                a.mx = (int)isign(ex - P.x);
                return;
            }
            a.mx = (int)dir;
            return;
        }
        a.mx = (int)isign(Q.x - P.x);
        if (dy > 250 && !P.jumps && P.jt >= cf.jump2_gap && P.vy < 170) a.my = 1;
        if (dy < -1400 && P.y > Q.y + 1400 && iabs(Q.x - P.x) < 800) { a.act = A_HEAVY; a.my = -1; }
    }

    // ---------------- 候选动作 ----------------
    void gen_cands(const Obs& o, std::vector<Action>& cs) const {
        const Player& P = o.me();
        const Config& cf = GI->cf;
        int k = o.nearest();
        i64 dir = 1;
        if (k >= 0) dir = o.p[k].x >= P.x ? 1 : -1;
        auto add = [&](i64 mx, i64 my, i64 act) {
            Action a; a.mx = mx; a.my = my; a.act = act; a.face = dir; cs.push_back(a);
        };
        if (P.st == S_KO) { add(0, 0, 0); return; }
        // 替身
        if ((P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd && P.en >= cf.en_bar && P.combo >= 1) {
            if (P.combo >= 3 || P.hp < 400 || P.st == S_PULLED) add(0, 0, A_BURST);
            add(0, 0, 0); return;
        }
        bool canc = false;
        { int m = attack_move(P.st); canc = m >= 0 && P.hit && P.f > cf.mv[m].s; }
        if (canc) {
            add(0, 0, A_LIGHT);
            add(0, 0, A_HEAVY);
            add(0, 1, A_HEAVY);
            if (P.en >= 3 * cf.en_bar) add(0, 0, A_SUPER);
            if (P.en >= cf.en_bar && P.scd == 0) add(0, 0, A_SKILL);
            add(0, 0, 0);
            return;
        }
        if (!can_act(P)) { add(0, 0, 0); return; }
        bool gr = P.plat >= -1;
        add(0, 0, 0);
        add(dir, 0, 0);
        add(-dir, 0, 0);
        add(0, 0, A_GUARD);
        if (gr) {
            add(0, 0, A_LIGHT);
            add(0, 0, A_HEAVY);
            add(0, 1, A_HEAVY);
            add(dir, 0, A_THROW);
            if (P.dcd == 0) { add(dir, 0, A_DASH); add(-dir, 0, A_DASH); }
            add(dir, 1, 0);
            add(-dir, 1, 0);
            add(0, 1, 0);
            if (P.plat >= 0) add(0, -1, 0);
        } else {
            add(0, 0, A_LIGHT);
            add(0, 0, A_HEAVY);
            add(0, -1, A_HEAVY);
            if (!P.jumps && P.jt >= cf.jump2_gap) { add(dir, 1, 0); add(0, 1, 0); }
        }
        if (P.en >= cf.en_bar && P.scd == 0 && (gr || air_ok((int)P.skill, false))) add(0, 0, A_SKILL);
        if (P.en >= 3 * cf.en_bar && (gr || air_ok((int)P.skill, true))) add(0, 0, A_SUPER);
    }

    // ---------------- 评估 ----------------
    double eval(const Game& g, const i64 hp0[MAXP], int me) const {
        const Config& cf = g.cf;
        double s = 0;
        bool tm = (cf.mode == 2);
        double wo = 1.0, wi = 1.15;
        if (cf.mode == 1 && g.n > 2) { wo = g.n >= 5 ? 0.5 : 0.8; wi = g.n >= 5 ? 1.7 : 1.2; }
        if (tm) { wo = 1.0; wi = 1.0; }
        double out = 0, in = 0;
        for (int j = 0; j < g.n; ++j) {
            if (j == me) continue;
            bool ally = tm && team(cf, j) == team(cf, me);
            i64 loss = hp0[j] - g.p[j].hp;
            if (loss < 0) loss = 0;
            if (ally) in += loss * 1.5; else out += loss;
            if (g.p[j].st == S_KO || g.p[j].hp <= 0) { if (ally) s -= 450; else s += (cf.mode == 1 ? 300 : 220); }
            else {
                if (hurt_state(g.p[j].st)) s += ally ? -14 : 16;
                if (g.p[j].st == S_BREAK) s += ally ? -60 : 70;
                if (g.p[j].st == S_DOWN || g.p[j].st == S_GETUP) s += ally ? -8 : 12;
            }
        }
        i64 myloss = hp0[me] - g.p[me].hp; if (myloss < 0) myloss = 0;
        in += myloss;
        s += out * wo - in * wi;
        const Player& P = g.p[me];
        if (P.st == S_KO || P.hp <= 0) s -= (cf.mode == 1 ? 750 : 520);
        else {
            if (hurt_state(P.st)) s -= 24;
            if (P.st == S_BREAK) s -= 80;
            if (P.st == S_DOWN || P.st == S_GETUP) s -= 14;
            s += 0.060 * (double)imin(P.en, 3 * cf.en_bar);
            s += 0.010 * (P.gd - 700);
            if (P.en >= 3 * cf.en_bar) s += 20;
        }
        int k = g.nearest(me);
        if (k >= 0) {
            i64 adx = iabs(g.p[k].x - P.x);
            if (adx > 1600) s -= 0.0016 * (double)(adx - 1600);
            if (P.face == isign(g.p[k].x - P.x)) s += 4;
            s -= 0.045 * (double)imin(g.p[k].en, 3 * cf.en_bar);
        }
        i64 wl = g.wall_lo(), wh = g.wall_hi();
        if (P.x - wl < 1400 || wh - P.x < 1400) s -= 12;
        if (g.over) {
            if (cf.mode == 2) {
                if (g.winner_team == team(cf, me)) s += 3000; else if (g.winner_team >= 0) s -= 3000;
            } else {
                if (g.winner == me) s += 3000; else if (g.winner >= 0) s -= 3000;
            }
        }
        return s;
    }

    // ---------------- 重建 ----------------
    void build_base(Game& g, const Obs& o, int warm) const {
        i64 tt = o.t - warm;
        const Hist& h = hs[ridx(tt)];
        if (h.ok) {
            for (int j = 0; j < n; ++j) if (o.ally(j)) g.p[j] = h.p[j];
            g.no = 0;
            for (int k = 0; k < h.no; ++k) if (o.ally((int)h.o[k].owner)) g.add_obj(h.o[k]);
            for (const Obj& w : o.objs) if (!o.ally((int)w.owner)) g.add_obj(w);
        }
        g.t = tt;
        for (int j = 0; j < n; ++j) g.lasthit[j] = (int)last_hitter[j];
    }

    Action hyp_act(int kind, const Player& E, const Player& M) const {
        Action a;
        i64 dir = isign(M.x - E.x); if (!dir) dir = 1;
        a.face = (int)dir;
        switch (kind) {
            case H_CONT: if (E.st == S_GUARD) a.act = A_GUARD; a.mx = (E.st == S_IDLE) ? E.aux : 0; a.face = 0; break;
            case H_APP: a.mx = dir; break;
            case H_BACK: a.mx = -dir; break;
            case H_GUARD: a.act = A_GUARD; break;
            case H_LIGHT: a.act = A_LIGHT; a.mx = dir; break;
            case H_HEAVY: a.act = A_HEAVY; break;
            case H_THROW: a.act = A_THROW; a.mx = dir; break;
            case H_JUMP: a.my = 1; a.mx = dir; break;
            case H_DASHIN: a.act = A_DASH; a.mx = dir; break;
            case H_SKILL: a.act = A_SKILL; break;
            case H_SUPER: a.act = A_SUPER; break;
            case H_UPPER: a.act = A_HEAVY; a.my = 1; break;
            case H_DASHBACK: a.act = A_DASH; a.mx = -dir; break;
        }
        return a;
    }

    void priors(int j, const Obs& o, double* pr) const {
        const Player& E = o.p[j];
        const Player& M = o.me();
        i64 adx = iabs(E.x - M.x), ady = iabs(E.y - M.y);
        static const double base[NK] = { 0.7, 0.8, 0.35, 0.7, 0.7, 0.35, 0.45, 0.35, 0.4, 0.4, 0.25, 0.2, 0.2 };
        for (int k = 0; k < NK; ++k) pr[k] = base[k];
        if (adx < 1500 && ady < 1600) {
            pr[H_LIGHT] = 1.0; pr[H_THROW] = 0.85; pr[H_GUARD] = 0.9; pr[H_BACK] = 0.45;
            pr[H_HEAVY] = 0.4; pr[H_APP] = 0.25; pr[H_JUMP] = 0.25; pr[H_UPPER] = 0.3; pr[H_DASHBACK] = 0.3;
            pr[H_SKILL] = 0.35; pr[H_SUPER] = 0.3; pr[H_DASHIN] = 0.1;
        } else if (adx < 4200) {
            pr[H_APP] = 1.0; pr[H_DASHIN] = 0.7; pr[H_LIGHT] = 0.4; pr[H_GUARD] = 0.5;
            pr[H_SKILL] = 0.55; pr[H_JUMP] = 0.45; pr[H_HEAVY] = 0.3; pr[H_BACK] = 0.3; pr[H_SUPER] = 0.3;
            pr[H_THROW] = 0.05; pr[H_UPPER] = 0.12;
        } else {
            pr[H_APP] = 1.0; pr[H_SKILL] = 0.7; pr[H_DASHIN] = 0.55; pr[H_JUMP] = 0.45;
            pr[H_GUARD] = 0.3; pr[H_BACK] = 0.2; pr[H_SUPER] = 0.25; pr[H_LIGHT] = 0.08;
            pr[H_THROW] = 0.02; pr[H_HEAVY] = 0.08; pr[H_UPPER] = 0.05;
        }
        if (E.st == S_GUARD) { pr[H_GUARD] *= 2.2; pr[H_CONT] *= 1.6; }
        if (!can_act(E)) { for (int k = 0; k < NK; ++k) if (k != H_CONT && k != H_LIGHT && k != H_SUPER && k != H_SKILL) pr[k] *= 0.15; }
        if (E.en < GI->cf.en_bar) { pr[H_SKILL] *= 0.05; pr[H_SUPER] *= 0.02; }
        if (E.en < 3 * GI->cf.en_bar) pr[H_SUPER] *= 0.03;
        if (E.scd > 0) pr[H_SKILL] *= 0.05;
        if (E.dcd > 0) { pr[H_DASHIN] *= 0.05; pr[H_DASHBACK] *= 0.05; }
        for (int k = 0; k < NK; ++k) pr[k] *= lw[j][k];
    }

    // ---------------- 学习对手倾向 ----------------
    void learn(const Obs& o) {
        i64 tt = o.t - GI->cf.delay;
        if (tt < 0) return;
        for (int j = 0; j < n; ++j) {
            if (o.ally(j)) continue;
            const Player& T = o.p[j];
            for (int k = 0; k < NK; ++k) {
                Pred& p = pr[ridx(tt)][j][k];
                if (p.t != tt) continue;
                i64 err = iabs(T.x - p.x) + iabs(T.y - p.y) + (T.st != p.st ? 2500 : 0) + iabs(T.f - p.f) * 180 + (T.face != p.face ? 400 : 0) + iabs(T.hp - p.hp) * 3;
                double m = 1.0 / (1.0 + (double)err / 900.0);
                lw[j][k] = lw[j][k] * 0.94 + 0.06 * (0.15 + 1.7 * m);
                if (lw[j][k] < 0.05) lw[j][k] = 0.05;
                if (lw[j][k] > 4.0) lw[j][k] = 4.0;
                p.t = -1;
            }
        }
    }

    void store(const Obs& o) {
        Hist& h = hs[ridx(o.t)];
        for (int j = 0; j < n; ++j) h.p[j] = o.p[j];
        h.no = (int)o.objs.size(); if (h.no > MAXOBJ) h.no = MAXOBJ;
        for (int k = 0; k < h.no; ++k) h.o[k] = o.objs[k];
        h.ok = true;
        // 记录谁打了我
        for (int j = 0; j < n; ++j) {
            if (o.p[j].hp < prev_hp[j] && (o.p[j].st == S_HIT || o.p[j].st == S_AIRHIT || o.p[j].st == S_THROWN || o.p[j].st == S_PULLED)) {
                int best = -1; i64 bd = 1LL << 60;
                for (int q = 0; q < n; ++q) if (q != j && !o.ally(q) && o.alive(q)) {
                    i64 d = iabs(o.p[q].x - o.p[j].x) + iabs(o.p[q].y - o.p[j].y);
                    if (busy_attacking(o.p[q]) || o.p[q].st == S_SKILL || o.p[q].st == S_SUPER) d -= 1500;
                    if (d < bd) { bd = d; best = q; }
                }
                if (best >= 0) last_hitter[j] = best;
            }
            prev_hp[j] = o.p[j].hp;
        }
    }

    // ---------------- 主决策 ----------------
    Action decide(const Obs& o) {
        auto t0 = Clock::now();
        if (!GI) { GI = &info(); init(*GI); }
        n = o.n; seat = o.seat;
        store(o);
        learn(o);
        Action out;
        const Config& cf = GI->cf;
        int k = o.nearest();
        if (k < 0) { finish(out, o, -1); ma[ridx(o.t)] = out; return out; }
        const Player& M = o.me();
        i64 dir = o.p[k].x >= M.x ? 1 : -1;
        out.face = (int)dir;

        std::vector<Action> cs;
        gen_cands(o, cs);
        if (cs.size() == 1) { out = cs[0]; finish(out, o, k); ma[ridx(o.t)] = out; return out; }

        int warm = (int)imin((i64)cf.delay, o.t);
        // 主目标
        int focus = k;
        if (grouped) {
            for (int j = 0; j < n; ++j) if (o.inbox[j].intent == 1 && o.inbox[j].target >= 0 && o.alive(o.inbox[j].target) && !o.ally(o.inbox[j].target)) { focus = o.inbox[j].target; break; }
        }
        // 生成假设
        struct Hyp { Game g; Player ring[RING][MAXP]; double w; };
        std::vector<Hyp> hyps;
        double pw[NK];
        priors(focus, o, pw);
        // 其他敌人的暖机动作：用简单策略
        for (int kind = 0; kind < NK; ++kind) {
            if (pw[kind] <= 0.001) continue;
            Hyp hy;
            hy.g = Game(*GI, o);
            build_base(hy.g, o, warm);
            hy.w = pw[kind];
            // ring 预填
            for (int tt = 0; tt < RING; ++tt) {
                const Hist& h = hs[tt];
                if (h.ok) for (int j = 0; j < n; ++j) hy.ring[tt][j] = h.p[j];
                else for (int j = 0; j < n; ++j) hy.ring[tt][j] = o.p[j];
            }
            for (int j = 0; j < n; ++j) hy.ring[ridx(o.t)][j] = o.p[j];
            Action acts[MAXP];
            for (int s = 0; s < warm; ++s) {
                i64 tt = o.t - warm + s;
                for (int j = 0; j < n; ++j) {
                    if (j == seat) acts[j] = ma[ridx(tt)];
                    else if (o.ally(j)) { acts[j] = Action(); acts[j].face = 0; }
                    else if (j == focus) acts[j] = hyp_act(kind, hy.g.p[j], hy.g.p[seat]);
                    else {
                        acts[j] = Action();
                        if (can_act(hy.g.p[j])) { acts[j].mx = (int)isign(hy.g.p[seat].x - hy.g.p[j].x); acts[j].face = acts[j].mx; }
                    }
                    acts[j].ok = true;
                }
                for (int j = 0; j < n; ++j) hy.ring[ridx(hy.g.t)][j] = hy.g.p[j];
                hy.g.step(acts);
            }
            // 对齐真实自己 / 队友
            for (int j = 0; j < n; ++j) if (o.ally(j)) hy.g.p[j] = o.p[j];
            {
                Obj keep[MAXOBJ]; int nk = 0;
                for (int q = 0; q < hy.g.no; ++q) if (!o.ally((int)hy.g.o[q].owner)) keep[nk++] = hy.g.o[q];
                hy.g.no = 0;
                for (const Obj& w : o.objs) if (o.ally((int)w.owner)) hy.g.add_obj(w);
                for (int q = 0; q < nk; ++q) hy.g.add_obj(keep[q]);
            }
            for (int j = 0; j < n; ++j) hy.ring[ridx(o.t)][j] = hy.g.p[j];
            for (int j = 0; j < n; ++j) hy.g.lasthit[j] = (int)last_hitter[j];
            // 记录预测供学习
            if (warm == cf.delay) {
                Pred& p = pr[ridx(o.t)][focus][kind];
                p.t = o.t; p.x = hy.g.p[focus].x; p.y = hy.g.p[focus].y; p.st = hy.g.p[focus].st;
                p.f = hy.g.p[focus].f; p.face = hy.g.p[focus].face; p.hp = hy.g.p[focus].hp;
            }
            hyps.push_back(std::move(hy));
        }
        // 去重合并
        std::vector<Hyp> mh;
        for (auto& h : hyps) {
            bool found = false;
            for (auto& m : mh) {
                const Player& A = h.g.p[focus]; const Player& B = m.g.p[focus];
                if (A.x == B.x && A.y == B.y && A.st == B.st && A.f == B.f && A.face == B.face && A.hp == B.hp) { m.w += h.w; found = true; break; }
            }
            if (!found) mh.push_back(std::move(h));
        }
        std::sort(mh.begin(), mh.end(), [](const Hyp& a, const Hyp& b) { return a.w > b.w; });
        if ((int)mh.size() > R) mh.resize(R);
        double wsum = 0; for (auto& h : mh) wsum += h.w;
        if (wsum <= 0) wsum = 1;

        // 候选排序：攻击优先
        auto prio = [&](const Action& a) -> double {
            double p = 0;
            if (a.act == A_LIGHT) p = 10; else if (a.act == A_SUPER) p = 9; else if (a.act == A_THROW) p = 8;
            else if (a.act == A_SKILL) p = 7; else if (a.act == A_HEAVY) p = 6; else if (a.act == A_DASH) p = 5;
            else if (a.act == A_GUARD) p = 4; else if (a.act == A_BURST) p = 11; else p = 2;
            if (a.mx == dir) p += 0.5;
            return p;
        };
        std::stable_sort(cs.begin(), cs.end(), [&](const Action& a, const Action& b) { return prio(a) > prio(b); });

        std::vector<double> tot(cs.size(), -1e29);
        std::vector<char> done(cs.size(), 0);
        int nc = (int)cs.size();
        long long steps = 0;
        bool stop = false;
        for (int hi = 0; hi < (int)mh.size(); ++hi) {
            auto& hy = mh[hi];
            double wn = hy.w / wsum;
            i64 hp0[MAXP]; for (int j = 0; j < n; ++j) hp0[j] = hy.g.p[j].hp;
            for (int c = 0; c < nc; ++c) {
                double acc = 0;
                for (int mdl = 0; mdl < 2; ++mdl) {
                    Sim s;
                    s.g = hy.g;
                    std::memcpy(s.ring, hy.ring, sizeof(s.ring));
                    Action acts[MAXP];
                    for (int st = 0; st < H; ++st) {
                        for (int j = 0; j < n; ++j) {
                            if (j == seat && st == 0) acts[j] = cs[c];
                            else acts[j] = policy(s, j, (int)cf.delay, (j == seat) ? 0 : mdl);
                            acts[j].ok = true;
                        }
                        s.rec();
                        s.g.step(acts);
                        ++steps;
                        if (s.g.over) break;
                    }
                    double v = eval(s.g, hp0, seat);
                    acc += mdl == 0 ? 0.5 * v : 0.5 * v;
                }
                if (!done[c]) { tot[c] = 0; done[c] = 1; }
                tot[c] += wn * acc;
                if (hi > 0 && (c & 3) == 3) {
                    auto el = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t0).count();
                    if (el > budget_us) { stop = true; break; }
                }
            }
            if (stop) break;
        }
        int best = 0; double bs = -1e30;
        for (int c = 0; c < nc; ++c) if (done[c] && tot[c] > bs) { bs = tot[c]; best = c; }
        out = cs[best];
        finish(out, o, k);
        ma[ridx(o.t)] = out;
        return out;
    }

    void finish(Action& a, const Obs& o, int k) {
        const GameInfo& gi = *GI;
        if (o.t == 0) {
            a.say = "六帧之前，我已看见你。";
            a.last_words = "算错了一帧……";
            a.victory = "你的下一步，我早算过了。";
        }
        if (a.act == A_SUPER && o.me().en >= 3 * gi.cf.en_bar) a.say = "刹那·断流！";
        if (k >= 0 && o.p[k].hp > 0 && o.p[k].hp <= 160 && o.t > 300) a.say = "这一招，叫先手。";
        if (gi.cf.mode == 2 && o.t > 0) {
            int tgt = -1;
            for (int j = 0; j < o.n; ++j) if (!o.ally(j) && o.alive(j)) { if (tgt < 0 || o.p[j].hp < o.p[tgt].hp) tgt = j; }
            if (a.act == A_GUARD || a.act == A_DASH) a.msg = Message{ 2, 0, -1 };
            else if (tgt >= 0) a.msg = Message{ 1, 0, tgt };
        }
        (void)gi;
    }
};

FIGHT_MAIN(Bot)