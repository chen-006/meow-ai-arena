// 格斗对决 · 参赛程序 "影裂" —— 推演型选手
// 思路：1) 用自己 / 队友的历史记录 + 观察里的敌人（6 步前）拼出 6 步前的完整局面；
//      2) 用几种敌人行为假设把它往前推 6 步，按"上次的预测和这次看到的是否对得上"给假设加权，估计敌人现在的状态；
//      3) 对自己的十几种打法（走位、防御、轻连段、重、投、冲刺、跳入、下砸、技能、大招……）各推演 1 秒左右，
//         对手按"猛攻 / 防御 / 后撤"混合行事，按伤害、能量、局面打分，挑最好的那一步执行；每步重新规划。
#include "fight.hpp"
#include <chrono>
#include <cmath>
#include <algorithm>
using namespace fight;

#ifndef BOT_SKILL
#define BOT_SKILL K_RUSH
#endif

namespace {
using Clock = std::chrono::steady_clock;
Clock::time_point T0;
inline double elapsed() { return std::chrono::duration<double, std::milli>(Clock::now() - T0).count(); }

enum { P_IDLE = 0, P_RUSH, P_GUARD, P_RETREAT, P_KEEP, NPOL };
enum { C_IDLE, C_APPROACH, C_RETREAT, C_GUARD, C_LIGHT, C_PRESSURE, C_HEAVY, C_THROW, C_UPPER, C_DASH_IN, C_DASH_OUT,
       C_JUMP_IN, C_SLAM, C_SKILL, C_SUPER, C_BURST, NMAC };

const int HISTN = 12;
struct Rec {
    Player me;
    Player pl[MAXP];
    Action act;
    bool ok = false;
};
Rec recs[HISTN];
double pw[MAXP][NPOL];
bool pw_init = false;
Player predc[MAXP][NPOL][HISTN];
bool pred_ok[MAXP][HISTN];
int prev_mac = -1;
int skill_self = BOT_SKILL;
double budget_ms = 4.5;

inline bool bad_state(i64 st) {
    return st == S_HIT || st == S_AIRHIT || st == S_PULLED || st == S_LOCKED || st == S_THROWN || st == S_BREAK;
}
inline bool free_st(i64 st) { return st == S_IDLE || st == S_GUARD; }

// ---------------------------------------------------------------- 敌人模型（也用于估计敌人现在的状态）
inline Action pol(const Game& g, int i, int mode) {
    Action a;
    const Player& E = g.p[i];
    if (E.st == S_KO || E.hp <= 0) return a;
    const int j = g.nearest(i);
    if (j < 0) return a;
    const Player& T = g.p[j];
    const Config& cf = g.cf;
    const i64 dx = T.x - E.x, adx = iabs(dx), dy = T.y - E.y;
    const int dir = dx >= 0 ? 1 : -1;
    if (free_st(E.st) && mode != P_KEEP) a.face = dir;
    // 替身脱身
    if ((E.st == S_HIT || (E.st == S_AIRHIT && !E.kd)) && E.en >= cf.en_bar && E.combo >= 1 &&
        (T.st == S_SUPER || (E.combo >= 2 && adx < 2200) || (is_attack(T.st) && adx < 1500))) {
        a.act = A_BURST;
        return a;
    }
    // 连段
    if (E.st == S_L1 && E.hit == 1 && E.f > cf.mv[M_L1].s) { a.act = A_LIGHT; return a; }
    if (E.st == S_L2 && E.hit == 1 && E.f > cf.mv[M_L2].s) { a.act = (E.en >= 3 * cf.en_bar) ? A_SUPER : A_LIGHT; return a; }
    if (E.st == S_AIRL && E.hit == 1 && E.f > cf.mv[M_AIRL].s) { a.act = A_HEAVY; return a; }
    if (!free_st(E.st)) {
        if (E.st == S_IDLE && !g.ground(E) && mode == P_RETREAT) a.mx = -dir;
        return a;
    }
    // 躲大招：看到起手（已经晚 6 步）就冲刺 / 跳
    if (T.st == S_SUPER && T.sub == 0) {
        const i64 s = cf.mv[M_XBLINK + T.skill].s;
        if (T.f >= s - 4 && g.ground(E)) {
            if ((T.skill == K_WAVE || T.skill == K_MINE) && free_st(E.st)) { a.my = 1; return a; }
            if (E.dcd == 0 && E.st != S_GUARD) { a.act = A_DASH; a.mx = -dir; return a; }
        }
    }
    switch (mode) {
        case P_IDLE: break;
        case P_KEEP:
            if (E.st == S_IDLE) a.mx = E.vx == 0 ? 0 : (g.ground(E) ? (int)isign(E.vx) * (int)E.face : (int)isign(E.vx));
            break;
        case P_RETREAT:
            if (g.ground(E)) {
                if (adx < 1700 && iabs(dy) < 1400) a.act = A_GUARD;
                else a.mx = -dir;
            } else a.mx = -dir;
            break;
        case P_GUARD:
            if (g.ground(E) && adx < 1800) a.act = A_GUARD;
            break;
        default:  // P_RUSH
            if (!g.ground(E)) {
                a.mx = adx > 400 ? dir : 0;
                if (adx < 1000 && dy < 1500 && dy > -1800 && E.jt > 5) {
                    if (dy < -1200) a.act = A_HEAVY, a.my = -1;
                    else a.act = A_LIGHT;
                }
                return a;
            }
            if (iabs(dy) <= 300) {
                if (adx <= 1050 && T.st == S_GUARD && T.tprot == 0 && !busy_attacking(T)) { a.act = A_THROW; a.mx = dir; return a; }
                if (adx <= 1250) { a.act = A_LIGHT; return a; }
                if (adx <= 1500 && E.en < 3 * cf.en_bar) { a.act = A_HEAVY; return a; }
                if (E.en >= 3 * cf.en_bar && adx <= 3500) { a.act = A_SUPER; return a; }
                a.mx = dir;
            } else if (dy > 300) {
                if (adx < 1200 && dy < 2900) { a.act = A_HEAVY; a.my = 1; return a; }
                if (E.plat < 0 || adx > 1500) { a.my = 1; a.mx = dir; }
                else a.mx = dir;
            } else {
                if (E.plat >= 0 && adx < 1600) { a.my = -1; return a; }
                a.mx = dir;
            }
            return a;
    }
    return a;
}

// ---------------------------------------------------------------- 自己的走位
inline Action appr(const Game& g, const Player& me, const Player& T, int dir) {
    Action a;
    if (free_st(me.st)) a.face = dir;
    const i64 adx = iabs(T.x - me.x), dy = T.y - me.y;
    if (!g.ground(me)) {
        if (adx > 350) a.mx = dir;
        else if (me.vx * dir > 40) a.mx = -dir;
        if (dy > 1500 && me.vy < 200 && !me.jumps && me.jt >= g.cf.jump2_gap && me.st == S_IDLE) a.my = 1;
        return a;
    }
    if (me.st != S_IDLE) return a;
    if (dy > 1500) { a.my = 1; a.mx = dir; return a; }
    if (dy < -1500 && me.plat >= 0) { a.my = -1; return a; }
    a.mx = dir;
    return a;
}

inline bool light_ok(const Player& me, const Player& T) {
    const i64 adx = iabs(T.x - me.x), dy = T.y - me.y;
    if (me.plat >= -1) return adx <= 1250 && dy >= -1200 && dy <= 1500;
    return adx <= 1150 && dy >= -2000 && dy <= 1300;
}

// ---------------------------------------------------------------- 自己的打法（闭环策略）
inline Action macro(const Game& g, int mi, int ti, int mac, int k) {
    Action a;
    const Player& me = g.p[mi];
    const Player& T = g.p[ti];
    const Config& cf = g.cf;
    const i64 dx = T.x - me.x, adx = iabs(dx), dy = T.y - me.y;
    const int dir = dx >= 0 ? 1 : -1;
    const bool gr = g.ground(me);
    const bool free = free_st(me.st);
    if (free) a.face = dir;
    // 连段延续
    if (me.st == S_L1 || me.st == S_L2) {
        const int mvk = me.st == S_L1 ? M_L1 : M_L2;
        const bool hit = me.hit == 1, blk = me.hit == 2;
        if ((hit || blk) && me.f > cf.mv[mvk].s) {
            if (hit) {
                a.act = (me.en >= 3 * cf.en_bar) ? A_SUPER : A_LIGHT;
                return a;
            }
            if (blk) {
                if (mac == C_PRESSURE) { a.act = A_LIGHT; return a; }
                a.act = A_GUARD;
                return a;
            }
        }
    }
    if (me.st == S_AIRL && me.hit == 1 && me.f > cf.mv[M_AIRL].s) { a.act = A_HEAVY; return a; }
    if (me.st == S_UPPER) {
        if (me.hit == 1 && me.f > cf.mv[M_UPPER].s + cf.mv[M_UPPER].a && me.st == S_UPPER && free_st(S_IDLE)) { a.my = 1; return a; }
        return a;
    }
    switch (mac) {
        case C_IDLE: return a;
        case C_APPROACH: return appr(g, me, T, dir);
        case C_RETREAT: a.mx = -dir; return a;
        case C_GUARD:
            if (gr) a.act = A_GUARD;
            else a.mx = -dir;
            return a;
        case C_BURST:
            if ((me.st == S_HIT || me.st == S_AIRHIT) && !me.kd && me.en >= cf.en_bar) a.act = A_BURST;
            return a;
        default: break;
    }
    if (!free) return a;
    switch (mac) {
        case C_LIGHT:
        case C_PRESSURE:
        case C_SKILL:
        case C_DASH_IN:
            if (mac == C_SKILL && me.st != S_SKILL && me.scd == 0 && me.en >= cf.en_bar) {
                const int sk = skill_self;
                bool go = false;
                if (sk == K_RUSH) go = gr && adx >= 1000 && adx <= 6000 && dy >= -1400 && dy <= 1700;
                else if (sk == K_BLINK) go = adx + iabs(dy) <= 7000 && adx >= 1000;
                else if (sk == K_CHAIN) go = adx >= 1300 && adx <= 9000 && dy >= -2300 && dy <= 500 && (gr || g.skill_air_ok(sk, false));
                else if (sk == K_WAVE) go = adx >= 1800 && adx <= 12000 && dy >= -700 && dy <= 700 && (gr || g.skill_air_ok(sk, false));
                else if (sk == K_MINE) go = gr && adx >= 1200 && adx <= 6000 && iabs(dy) <= 1500;
                else if (sk == K_COUNTER) go = gr && adx <= 1700 && dy >= -1200 && dy <= 1200;
                if (go) { a.act = A_SKILL; return a; }
            }
            if (mac == C_DASH_IN && k == 0 && gr && me.dcd == 0) { a.act = A_DASH; a.mx = dir; return a; }
            if (light_ok(me, T)) { a.act = A_LIGHT; return a; }
            return appr(g, me, T, dir);
        case C_HEAVY:
            if (gr && adx <= 1600 && dy >= -1400 && dy <= 1700) { a.act = A_HEAVY; return a; }
            return appr(g, me, T, dir);
        case C_THROW:
            if (gr && adx <= 1050 && iabs(dy) <= 300 && !busy_attacking(T) && T.tprot == 0 && !g.invul(T)) { a.act = A_THROW; a.mx = dir; return a; }
            return appr(g, me, T, dir);
        case C_UPPER:
            if (gr && adx <= 1400 && dy >= -500 && dy <= 2500) { a.act = A_HEAVY; a.my = 1; return a; }
            if (!gr && adx <= 1100 && dy >= -1400 && dy <= 1200) { a.act = A_HEAVY; return a; }
            return appr(g, me, T, dir);
        case C_DASH_OUT:
            if (k == 0 && gr && me.dcd == 0) { a.act = A_DASH; a.mx = -dir; return a; }
            if (gr) a.act = A_GUARD;
            return a;
        case C_JUMP_IN:
            if (k == 0 && gr) { a.my = 1; a.mx = dir; return a; }
            if (!gr) {
                if (adx > 350) a.mx = dir; else if (me.vx * dir > 40) a.mx = -dir;
                if (adx <= 1150 && dy >= -2000 && dy <= 1300 && me.jt > 6) a.act = A_LIGHT;
                return a;
            }
            if (light_ok(me, T)) { a.act = A_LIGHT; return a; }
            return appr(g, me, T, dir);
        case C_SLAM:
            if (!gr) {
                if (adx <= 1100 && dy <= -600 && dy >= -4500 && me.vy < 150) { a.act = A_HEAVY; a.my = -1; return a; }
                if (adx > 300) a.mx = dir;
                return a;
            }
            if (k == 0) { a.my = 1; a.mx = (adx > 700 ? dir : 0); return a; }
            return appr(g, me, T, dir);
        case C_SUPER: {
            if (me.en < 3 * cf.en_bar) return appr(g, me, T, dir);
            const int sk = skill_self;
            bool go = false;
            if (sk == K_RUSH) go = gr && adx <= 10500 && dy >= -1800 && dy <= 1800 && adx >= 1000;
            else if (sk == K_BLINK) go = adx <= 7000 && adx >= 1000;
            else if (sk == K_CHAIN) go = adx <= 12500 && adx >= 1000 && (gr || g.skill_air_ok(sk, true));
            else if (sk == K_WAVE) go = gr && iabs(dy) <= 1500 && adx >= 1500;
            else if (sk == K_MINE) go = gr && iabs(dy) <= 2000 && adx >= 1200 && adx <= 9000;
            else if (sk == K_COUNTER) go = gr && adx <= 2200 && iabs(dy) <= 1500;
            if (go) { a.act = A_SUPER; return a; }
            return appr(g, me, T, dir);
        }
        default: return a;
    }
}

// ---------------------------------------------------------------- 评分
inline double evaluate(const Game& g, int mi, int ti, const i64* hp0, const i64* en0) {
    double v = 0;
    for (int i = 0; i < g.n; ++i) {
        const bool ally = team(g.cf, i) == team(g.cf, mi);
        const i64 lost = hp0[i] - g.p[i].hp;
        if (i == mi) {
            v -= lost * 1.0;
            v += (g.p[i].en - en0[i]) * 0.05;
        } else if (ally) {
            v -= lost * 3.0;
        } else {
            v += lost * (i == ti ? 1.0 : 0.7);
            v -= (g.p[i].en - en0[i]) * 0.03;
        }
    }
    const Player& me = g.p[mi];
    const Player& T = g.p[ti];
    if (g.alive(mi) && g.alive(ti)) {
        if (me.st == S_HIT || me.st == S_PULLED || me.st == S_LOCKED || me.st == S_THROWN || me.st == S_BREAK) v -= 40;
        if (me.st == S_AIRHIT && !me.kd) v -= 25;
        if (T.st == S_HIT || T.st == S_AIRHIT || T.st == S_PULLED || T.st == S_LOCKED || T.st == S_THROWN) v += 20;
        const i64 adx = iabs(T.x - me.x);
        if (adx > 1400) v -= (adx - 1400) * 0.008;
        // 对手正在出招且够得着我
        if (is_attack(T.st) && adx < 1400 && iabs(T.y - me.y) < 1500 && me.st != S_GUARD && !g.invul(me)) v -= 18;
        // 被别人夹着（多人局）：附近有另一个活着的敌人
        int near = 0;
        for (int i = 0; i < g.n; ++i)
            if (i != mi && i != ti && g.alive(i) && team(g.cf, i) != team(g.cf, mi) && iabs(g.p[i].x - me.x) + iabs(g.p[i].y - me.y) < 2500) ++near;
        v -= near * 10;
    }
    return v;
}

double rollout(const Game& base, int mi, int ti, int mac, int mode, int H, const bool* active) {
    Game g = base;
    i64 hp0[MAXP], en0[MAXP];
    for (int i = 0; i < g.n; ++i) { hp0[i] = g.p[i].hp; en0[i] = g.p[i].en; }
    Action acts[MAXP];
    for (int k = 0; k < H; ++k) {
        for (int i = 0; i < g.n; ++i) {
            if (i == mi) acts[i] = macro(g, mi, ti, mac, k);
            else if (active[i]) acts[i] = pol(g, i, mode);
            else acts[i] = Action();
        }
        g.step(acts);
        if (g.over) break;
    }
    double v = evaluate(g, mi, ti, hp0, en0);
    if (!g.alive(mi)) v -= 1000;
    if (!g.alive(ti)) v += 400;
    return v;
}

int pick_target(const Obs& o, int me) {
    int best = -1;
    i64 bd = 0;
    for (int j = 0; j < o.n; ++j) {
        if (o.ally(j) || !o.alive(j)) continue;
        const Player& P = o.p[j];
        i64 d = iabs(P.x - o.me().x) + iabs(P.y - o.me().y);
        if (P.hp <= 150) d -= 3000;
        if (bad_state(P.st)) d -= 1200;
        for (int k = 0; k < o.n; ++k)
            if (k != me && o.ally(k) && o.inbox[k].intent == 1 && o.inbox[k].target == j) d -= 1500;
        if (best < 0 || d < bd) best = j, bd = d;
    }
    return best;
}

}  // namespace

struct Bot {
    int choose_skill(const GameInfo& gi) {
        (void)gi;
        skill_self = BOT_SKILL;
        return BOT_SKILL;
    }
    void init(const GameInfo& gi) {
        (void)gi;
        for (int i = 0; i < MAXP; ++i)
            for (int h = 0; h < NPOL; ++h) pw[i][h] = 1.0 / NPOL;
        pw_init = true;
        prev_mac = -1;
        budget_ms = gi.n <= 2 ? 4.0 : 2.8;
    }

    Action decide(const Obs& o) {
        T0 = Clock::now();
        const GameInfo& gi = info();
        const Config& cf = gi.cf;
        const int me = gi.me(), n = o.n;
        Action out;
        // 台词
        if (o.t == 0) {
            out.say = "武林大会，我来掀桌了";
            out.last_words = "此招……记下了";
            out.victory = "还有谁？站出来！";
        }
        const int tgt = pick_target(o, me);
        if (o.grouped && tgt >= 0) out.msg = Message{1, 0, tgt};
        // 记录自己 / 队友的历史
        Rec& rec = recs[o.t % HISTN];
        rec.ok = true;
        rec.me = o.me();
        for (int i = 0; i < n; ++i) rec.pl[i] = o.p[i];

        const Player& Me = o.me();
        if (tgt < 0 || Me.st == S_KO) { rec.act = out; return out; }
        const Player& T = o.p[tgt];
        // 面朝目标
        if (free_st(Me.st)) out.face = (T.x >= Me.x) ? 1 : -1;

        // ---- 估计敌人现在的状态：从 6 步前的局面往前推
        Game base(gi, o);
        const i64 tb = o.t - cf.delay;
        Player est[MAXP];
        for (int i = 0; i < n; ++i) est[i] = o.p[i];
        if (tb >= 0) {
            const Rec& r0 = recs[(size_t)(tb % HISTN)];
            if (r0.ok) {
                base.t = tb;
                base.p[me] = r0.me;
                for (int i = 0; i < n; ++i)
                    if (i != me && o.ally(i)) base.p[i] = r0.pl[i];
            }
            Action acts[MAXP];
            for (int e = 0; e < n; ++e) {
                if (o.ally(e) || !o.alive(e)) continue;
                for (int h = 0; h < NPOL; ++h) {
                    Game g = base;
                    for (i64 k = 0; k < cf.delay; ++k) {
                        for (int i = 0; i < n; ++i) {
                            if (i == me) acts[i] = recs[(size_t)((tb + k) % HISTN)].act;
                            else if (i == e) acts[i] = pol(g, e, h);
                            else acts[i] = Action();
                        }
                        g.step(acts);
                        if (g.over) break;
                    }
                    predc[e][h][o.t % HISTN] = g.p[e];
                }
                pred_ok[e][o.t % HISTN] = true;
                // 用 6 步前的预测对现在的观察：更新权重
                const int slot = (int)((o.t - cf.delay) % HISTN);
                if (o.t >= 2 * cf.delay && pred_ok[e][slot]) {
                    double sum = 0;
                    for (int h = 0; h < NPOL; ++h) {
                        const Player& pr = predc[e][h][slot];
                        const Player& ob = o.p[e];
                        i64 dist = iabs(pr.x - ob.x) + iabs(pr.y - ob.y);
                        if (pr.st != ob.st) dist += 2500;
                        else dist += iabs(pr.f - ob.f) * 40;
                        const double sc = 1.0 / (1.0 + dist / 400.0);
                        pw[e][h] = 0.8 * pw[e][h] + 0.2 * sc;
                        sum += pw[e][h];
                    }
                    if (sum > 0)
                        for (int h = 0; h < NPOL; ++h) pw[e][h] /= sum;
                }
                int hb = 0;
                for (int h = 1; h < NPOL; ++h)
                    if (pw[e][h] > pw[e][hb]) hb = h;
                est[e] = predc[e][hb][o.t % HISTN];
            }
        }

        // ---- 推演自己的打法
        Game now(gi, o);
        for (int e = 0; e < n; ++e)
            if (!o.ally(e)) now.p[e] = est[e];
        bool active[MAXP] = {};
        {
            // 最近的至多 2 个敌人按模型行动，其余站着不动
            int cnt = 0;
            for (int pass = 0; pass < 2; ++pass)
                for (int e = 0; e < n && cnt < 2; ++e) {
                    if (o.ally(e) || !o.alive(e) || active[e]) continue;
                    bool ok = true;
                    for (int f = 0; f < n; ++f)
                        if (f != e && !o.ally(f) && o.alive(f) && !active[f] && f != e) {
                            const i64 de = iabs(o.p[e].x - Me.x) + iabs(o.p[e].y - Me.y);
                            const i64 df = iabs(o.p[f].x - Me.x) + iabs(o.p[f].y - Me.y);
                            if (df < de) ok = false;
                        }
                    if (ok) { active[e] = true; ++cnt; }
                }
            active[tgt] = true;
        }
        // 固定用替身脱身的规则：被大招锁住 / 连段很深 / 血很少
        if ((Me.st == S_HIT || (Me.st == S_AIRHIT && !Me.kd)) && Me.en >= cf.en_bar &&
            (Me.hp <= 220 || Me.combo >= 3)) {
            out.act = A_BURST;
            rec.act = out;
            return out;
        }
        const int H = n <= 2 ? 36 : (n <= 4 ? 28 : 24);
        static const int mixm[3] = {P_RUSH, P_GUARD, P_RETREAT};
        static const double mixw_duel[3] = {0.8, 0.15, 0.05};   // 一对一：对手越保守假设越强（实测 80/15/5 最好）
        static const double mixw_ffa[3] = {0.5, 0.3, 0.2};      // 多人局沿用第一版比例（名次更好）
        const double* const mixw = n <= 2 ? mixw_duel : mixw_ffa;
        const int nz = n <= 2 ? 3 : 2;  // 人多时少推一种对手
        long steps_left = n <= 2 ? 1800 : (n <= 4 ? 780 : 560);  // 推演步数上限（机器忙时用时会膨胀）
        int order[NMAC];
        {
            int c = 0;
            auto push = [&](int m) { if (m >= 0 && m < NMAC) { for (int q = 0; q < c; ++q) if (order[q] == m) return; order[c++] = m; } };
            push(prev_mac);
            push(C_LIGHT); push(C_GUARD); push(C_APPROACH); push(C_HEAVY); push(C_THROW); push(C_SKILL); push(C_DASH_OUT);
            push(C_RETREAT); push(C_JUMP_IN); push(C_SUPER); push(C_UPPER); push(C_SLAM); push(C_DASH_IN); push(C_PRESSURE);
            push(C_IDLE); push(C_BURST);
            while (c < NMAC) order[c] = c, ++c;  // 填满（不会用到）
        }
        int best = C_APPROACH;
        double bestv = -1e18;
        int evaluated = 0;
        for (int q = 0; q < NMAC; ++q) {
            const int m = order[q];
            if (m == C_SUPER && Me.en < 3 * cf.en_bar) continue;
            if (m == C_SKILL && (Me.en < cf.en_bar || Me.scd > 0)) continue;
            if (m == C_BURST && !(Me.st == S_HIT || (Me.st == S_AIRHIT && !Me.kd))) continue;
            if (m == C_DASH_IN && (Me.dcd > 6 || !active[tgt])) continue;
            if (m == C_DASH_OUT && Me.dcd > 6) continue;
            if (m == C_JUMP_IN && !active[tgt]) continue;
            double v = 0;
            for (int z = 0; z < nz; ++z) {
                v += mixw[z] * rollout(now, me, tgt, m, mixm[z], H, active);
                steps_left -= H;
            }
            v /= (nz == 3 ? 1.0 : mixw[0] + mixw[1]);
            if (m == prev_mac) v += 5.0;
            if (m == C_GUARD && Me.st == S_GUARD) v += 3.0;
            ++evaluated;
            if (v > bestv) bestv = v, best = m;
            if ((elapsed() > budget_ms && evaluated >= 5) || steps_left <= 0) break;
        }
        prev_mac = best;
        out = macro(now, me, tgt, best, 0);
        if (o.grouped) out.msg = Message{1, 0, tgt};
        if (o.t == 0) {
            out.say = "武林大会，我来掀桌了";
            out.last_words = "此招……记下了";
            out.victory = "还有谁？站出来！";
        }
        if (out.act == A_SUPER) out.say = "大招·裂地连斩！";
        else if ((out.act == A_LIGHT || out.act == A_HEAVY) && T.hp <= 60) out.say = "倒下吧！";
        rec.act = out;
        return out;
    }
};

FIGHT_MAIN(Bot)





