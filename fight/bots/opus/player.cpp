// player.cpp —— 推演搜索型格斗程序
// 思路：用自己记下的历史（自己和队友每一步的真实状态、自己每一步按的键）拼出"6 步以前的完整局面"，
// 按几种对手假设（站着 / 逼近 / 出拳 / 防御反打 / 投 / 跳入 / 后撤 / 放技能）把敌人推演到"现在"，
// 用自己真实轨迹和推演轨迹对不对得上给每个假设加权；再对自己的每个候选动作在每个假设下往前推演 24 步，
// 评分 = 双方血量变化 + 硬直优劣 + 能量 + 距离，取"加权平均与最坏情况"的混合分最高的动作。
#include "fight.hpp"
#include <chrono>
#include <cmath>
#include <vector>
#include <algorithm>
#include <string>
using namespace fight;

namespace {

const int NH = 10;         // 对手假设数
const int MAXT = 1900;

struct Cand {
    int mx, my, act, hold;  // hold：按住几步（攻击只在第 1 步按，之后按命中确认续段）
    bool rep;               // 每步重复按 act（防御）
};

inline bool free_st(const Player& P) { return P.st == S_IDLE || P.st == S_GUARD; }

inline bool recovering(const Game& g, const Player& Q) {
    const int m = attack_move(Q.st);
    if (m >= 0) return Q.f > g.mv(m).s + g.mv(m).a;
    if (Q.st == S_THROW) return Q.f > g.mv(M_THROW).s + 1;
    if (Q.st == S_LAND) return true;
    return false;
}

// 还要几步才能动（自由 / 防御 = 0）
inline i64 busy_left(const Player& P) {
    if (P.st == S_IDLE || P.st == S_GUARD) return 0;
    if (P.len > 0) return P.len - P.f + 1;
    return 12;
}
// 破绽：正在收招 / 空招 / 落地硬直 / 破防，且打得到
inline bool vulnerable(const Game& g, const Player& Q) {
    if (g.invul(Q) || hurt_state(Q.st)) return false;
    if (Q.st == S_BREAK || Q.st == S_LAND) return true;
    const int m = attack_move(Q.st);
    if (m >= 0) return Q.st != S_SLAM && Q.f > g.mv(m).s + g.mv(m).a && busy_left(Q) >= 5;
    if (Q.st == S_THROW) return Q.f > g.mv(M_THROW).s + 1 && busy_left(Q) >= 5;
    if (Q.st == S_SKILL || Q.st == S_SUPER) return Q.sub == 2 && busy_left(Q) >= 5;
    return false;
}

// 敌人（以及推演里的其他人）的假设行为
Action policy(const Game& g, int i, int h, int viewSeat = -1, const Player* view = nullptr) {
    Action a;
    const Player& P = g.p[i];
    if (!g.alive(i)) return a;
    const int j = g.nearest(i);
    if (j < 0) return a;
    const Player& Q = (j == viewSeat && view) ? *view : g.p[j];
    const i64 dx = Q.x - P.x, adx = iabs(dx), dy = Q.y - P.y;
    const i64 dir = dx >= 0 ? 1 : -1;
    a.face = dir;
    const bool gr = P.plat >= -1;
    if ((P.st == S_L1 || P.st == S_L2) && P.hit == 1) { a.act = A_LIGHT; return a; }
    if (P.st == S_AIRL && P.hit == 1) { a.act = A_HEAVY; return a; }
    if (!free_st(P)) return a;
    const bool near = adx <= 1150 && iabs(dy) <= 500;
    // 对手在受击硬直里、够得着：接连段
    if (h != 0 && h != 6 && gr && (Q.st == S_HIT || (Q.st == S_PULLED && Q.sub == 1)) && adx <= 1250 && iabs(dy) < 500) {
        a.act = A_LIGHT; return a;
    }
    // 抓破绽：目标在收招 / 空招
    if (h != 0 && h != 6 && vulnerable(g, Q) && iabs(dy) < 500 && adx < 3200) {
        if (gr) {
            if (adx <= 1250) a.act = A_LIGHT;
            else if (adx > 1800 && P.dcd == 0) { a.act = A_DASH; a.mx = dir; }
            else a.mx = dir;
        } else { a.mx = dir; if (adx < 1000) a.act = A_LIGHT; }
        return a;
    }
    // 对空：目标在头顶附近的空中
    if (gr && (h == 2 || h == 3 || h == 7) && Q.plat == -2 && adx < 1300 && dy > 200 && dy < 2600 && Q.vy <= 120) {
        a.my = 1; a.act = A_HEAVY; return a;
    }
    // 空中：头顶下砸、靠近空轻
    if (!gr && h != 0 && h != 6) {
        if (adx < 800 && dy < -700 && dy > -4500) { a.my = -1; a.act = A_HEAVY; return a; }
        if (adx < 1100 && dy > -1500 && dy < 700) { a.act = A_LIGHT; a.mx = dir; return a; }
    }
    // 不同高度：先找路（跳 / 落）
    auto approach = [&]() {
        if (gr && dy > 1200 && adx < 4000) { a.my = 1; a.mx = dir; }
        else if (P.plat >= 0 && dy < -1200) { a.my = -1; }
        else if (adx > 800) a.mx = dir;
    };
    switch (h) {
        case 0: break;  // 站着不动
        case 1: approach(); break;
        case 2:  // 出拳
            if (near && gr) a.act = A_LIGHT;
            else if (near && !gr) a.act = A_LIGHT;
            else approach();
            break;
        case 3:  // 防御，看到收招就反打
            if (gr && adx < 3500 && iabs(dy) < 1500) {
                a.act = A_GUARD;
                if (near && recovering(g, Q)) a.act = A_LIGHT;
            } else approach();
            break;
        case 4:  // 投
            if (adx <= 1050 && iabs(dy) <= 300 && gr && Q.plat >= -1) a.act = A_THROW;
            else approach();
            break;
        case 5:  // 跳进来
            if (gr) {
                if (adx < 3200 && adx > 600) { a.my = 1; a.mx = dir; }
                else approach();
            } else {
                a.mx = dir;
                if (adx < 1000 && dy < 300 && dy > -1600) a.act = A_LIGHT;
            }
            break;
        case 6:  // 后撤
            a.mx = -dir;
            break;
        case 9:  // 冲刺穿身 / 冲进来再打
            if (gr && P.dcd == 0 && adx < 3200 && adx > 500 && iabs(dy) < 500) { a.act = A_DASH; a.mx = dir; }
            else if (near && gr) a.act = A_LIGHT;
            else approach();
            break;
        case 8:  // 能量满了放大招
            if (P.en >= 3 * g.cf.en_bar && (gr || g.skill_air_ok((int)P.skill, true)) && adx < 7000) a.act = A_SUPER;
            else if (near && gr) a.act = A_LIGHT;
            else approach();
            break;
        case 7:  // 放技能 / 重击
            if (P.en >= g.cf.en_bar && P.scd == 0 && (gr || g.skill_air_ok((int)P.skill, false))) a.act = A_SKILL;
            else if (near && gr) a.act = A_HEAVY;
            else approach();
            break;
    }
    return a;
}

const double PRIOR[NH] = {0.10, 0.16, 0.20, 0.12, 0.12, 0.10, 0.08, 0.12, 0.0, 0.07};

}  // namespace

struct Bot {
    int choose_skill(const GameInfo& gi) {
        (void)gi;
        return K_CHAIN;
    }

    int me = 0, n = 2;
    Player hp_[MAXT][MAXP];
    std::vector<Obj> hobj[MAXT];
    int hact[MAXT][4];
    bool have[MAXT];
    int lastTarget = -1;
    double thrTry = 0, thrMiss = 0;
    double hsc[NH] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    int saidKO = 0;

    void init(const GameInfo& gi) {
        me = gi.me();
        n = gi.n;
        for (int t = 0; t < MAXT; t++) have[t] = false;
    }

    bool ally(const Obs& o, int j) const { return o.ally(j); }

    // 推演里我方（自己除外）队友的行为：逼近最近的敌人
    Action allyPolicy(const Game& g, int j) const { return policy(g, j, 1); }

    static double enval(i64 e) {
        const double x = (double)e;
        return 0.06 * std::min(x, 1000.0) + 0.05 * std::max(0.0, std::min(x, 2000.0) - 1000.0) + 0.03 * std::max(0.0, x - 2000.0);
    }
    double evalState(const Game& g0, const Game& g, int tgt) const {
        const GameInfo& gi = info();
        const bool ffa = gi.cf.mode == 1;
        double v = 0;
        for (int j = 0; j < g.n; j++) {
            const double loss = (double)(g0.p[j].hp - g.p[j].hp);
            const bool dead = g0.p[j].hp > 0 && g.p[j].hp <= 0;
            const bool isAlly = gi.team_of(j) == gi.team_of(me);
            if (j == me) {
                v -= loss * (ffa ? 1.25 : 1.05);
                if (dead) v -= 600;
            } else if (isAlly) {
                v -= loss * 1.0;
                if (dead) v -= 500;
            } else {
                v += loss * 1.0;
                if (dead) v += (ffa ? 260 : 400);
            }
        }
        const Player& M = g.p[me];
        // 自己的状态
        auto bad = [&](const Player& P) -> double {
            switch (P.st) {
                case S_HIT: case S_AIRHIT: case S_THROWN: case S_LOCKED: case S_PULLED: return 35;
                case S_BREAK: return 60;
                case S_DOWN: return 20;
                case S_GETUP: return 8;
                case S_GSTUN: return 4;
                default: return 0;
            }
        };
        v -= bad(M);
        // 能量
        v += enval(M.en) - enval(g0.p[me].en);
        // 目标的状态 / 距离
        if (tgt >= 0 && g.alive(tgt)) {
            const Player& Q = g.p[tgt];
            v += bad(Q) * 0.8;
            const i64 adx = iabs(Q.x - M.x), ady = iabs(Q.y - M.y);
            const double d = (double)adx + 1.3 * (double)ady;
            const double w = ffa ? 0.0025 : 0.004;
            if (d > 1300) v -= w * (d - 1300);
            // 硬直优劣（近身时）
            if (adx < 2500 && ady < 2500) {
                auto fl = [&](const Player& P) -> i64 {
                    if (free_st(P)) return 0;
                    if (P.len > 0) return imin(30, P.len - P.f + 1);
                    return 10;
                };
                const i64 adv = fl(Q) - fl(M);
                v += 1.2 * (double)iclamp(adv, -20, 20);
            }
        }
        // 墙角
        const i64 lo = g.xmin(), hi = g.xmax();
        if (hi - lo > 4000) {
            const i64 dw = imin(M.x - lo, hi - M.x);
            if (dw < 1500) v -= (double)(1500 - dw) * 0.01;
        }
        return v;
    }

    Action decide(const Obs& o) {
        const auto T0 = std::chrono::steady_clock::now();
        auto elapsed = [&]() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - T0).count(); };
        const GameInfo& gi = info();
        const Config& cf = gi.cf;
        const int t = (int)o.t;
        Action out;
        // 台词
        auto pick = [](const std::string& a, const std::string& b) { return display_text(a) ? a : b; };
        if (t == 0) {
            out.say = "铁索横江，请赐教！";
            out.last_words = "铁索断了……来日再战";
            out.victory = "铁索横江，谁与争锋！";
        } else if (t == 1) {
            const int k = o.nearest();
            if (gi.cf.mode == 0 && k >= 0) out.victory = pick(strip_space(gi.name[k]) + "，再练十年吧！", "铁索横江，谁与争锋！");
        }
        // 记录
        if (t < MAXT) {
            for (int j = 0; j < o.n; j++) if (o.ally(j)) hp_[t][j] = o.p[j];
            hobj[t].clear();
            for (const Obj& w : o.objs) if (o.ally((int)w.owner)) hobj[t].push_back(w);
            have[t] = true;
        }
        auto record = [&](const Action& a) {
            if (t < MAXT) { hact[t][0] = (int)a.mx; hact[t][1] = (int)a.my; hact[t][2] = (int)a.act; hact[t][3] = (int)a.face; }
        };
        const Player& Me = o.me();
        if (Me.st == S_THROW && Me.f == cf.mv[M_THROW].s + 2) { thrTry += 1; thrMiss += 1; }
        if (Me.st == S_THROWING && Me.f == 1) thrTry += 1;
        if (!o.alive(me)) { record(out); return out; }
        if (o.nearest() < 0) { record(out); return out; }

        // ---------- 拼出 6 步以前的局面，按假设推演到现在
        const int D = (int)cf.delay;
        int t0 = std::max(0, t - D);
        while (t0 < t && !have[t0]) t0++;
        Game base(gi, o);
        base.t = t0;
        for (int j = 0; j < o.n; j++) if (o.ally(j)) base.p[j] = hp_[t0][j];
        base.no = 0;
        for (const Obj& w : hobj[t0]) base.add_obj(w);
        for (const Obj& w : o.objs) if (!o.ally((int)w.owner)) base.add_obj(w);
        for (int j = 0; j < o.n; j++) base.lasthit[j] = -1;

        static Game pred[NH];
        double prior[NH];
        for (int h = 0; h < NH; h++) prior[h] = PRIOR[h];
        {
            bool canSk = false, canSp = false, noSk = true;
            for (int j = 0; j < o.n; j++) {
                if (o.ally(j) || !o.alive(j)) continue;
                const Player& E = o.p[j];
                if (iabs(E.x - Me.x) > 9000) continue;
                if (E.en >= cf.en_bar - 60 && E.scd <= 6) canSk = true, noSk = false;
                if (E.en >= 3 * cf.en_bar - 60) canSp = true;
            }
            if (canSk) prior[7] *= 1.6;
            else if (noSk) prior[7] *= 0.6;
            if (canSp) prior[8] = 0.12;
            for (int h = 0; h < NH; h++) prior[h] *= std::min(2.0, std::max(0.3, hsc[h]));
        }
        double wt[NH];
        int nh = NH;
        for (int h = 0; h < nh; h++) {
            Game& g = pred[h];
            g = base;
            if (prior[h] <= 0) { wt[h] = 0; continue; }
            double mism = 0;
            for (int tt = t0; tt < t; tt++) {
                Action acts[MAXP];
                for (int j = 0; j < g.n; j++) {
                    if (j == me) {
                        acts[j].mx = hact[tt][0]; acts[j].my = hact[tt][1]; acts[j].act = hact[tt][2]; acts[j].face = hact[tt][3];
                    } else if (o.ally(j)) {
                        acts[j] = Action();
                    } else {
                        const int vt = tt - D;
                        acts[j] = (vt >= 0 && vt < MAXT && have[vt]) ? policy(g, j, h, me, &hp_[vt][me]) : policy(g, j, h);
                    }
                }
                g.step(acts);
                // 对照自己的真实轨迹
                const Player& real = (tt + 1 == t) ? Me : hp_[tt + 1][me];
                const Player& sim = g.p[me];
                if (sim.hp != real.hp) mism += 1.0;
                if (hurt_state(sim.st) != hurt_state(real.st)) mism += 1.0;
                if ((sim.st == S_GSTUN) != (real.st == S_GSTUN)) mism += 0.5;
                // 自己和队友改成真实状态
                for (int j = 0; j < g.n; j++) if (o.ally(j)) g.p[j] = (tt + 1 == t) ? o.p[j] : hp_[tt + 1][j];
                g.over = false;
            }
            g.t = t;
            // 我方物件换成现在的
            {
                Obj keep[MAXOBJ];
                int nk = 0;
                for (int k = 0; k < g.no; k++) if (!o.ally((int)g.o[k].owner)) keep[nk++] = g.o[k];
                g.no = 0;
                for (int k = 0; k < nk; k++) g.add_obj(keep[k]);
                for (const Obj& w : o.objs) if (o.ally((int)w.owner)) g.add_obj(w);
            }
            wt[h] = prior[h] * (mism > 0 ? std::pow(0.12, std::min(mism, 3.0)) : 1.0);
        }
        double ws = 0;
        for (int h = 0; h < nh; h++) ws += wt[h];
        for (int h = 0; h < nh; h++) wt[h] /= ws;
        {
            // 有区分度的一步：用"对得上"的程度更新各假设的长期得分
            double ps = 0, mx = 0, mnr = 1e9;
            for (int h = 0; h < nh; h++) ps += prior[h];
            for (int h = 0; h < nh; h++) if (prior[h] > 0) {
                const double r = wt[h] / (prior[h] / ps);
                mx = std::max(mx, r);
                mnr = std::min(mnr, r);
            }
            if (ps > 0 && mx - mnr > 0.5)
                for (int h = 0; h < nh; h++) if (prior[h] > 0) {
                    const double r = std::min(3.0, wt[h] / (prior[h] / ps));
                    hsc[h] = 0.95 * hsc[h] + 0.05 * r;
                }
        }

        // 目标：按推演出的位置（加权）找最近的敌人
        int tgt = o.nearest();
        {
            double best = 1e18;
            for (int j = 0; j < o.n; j++) {
                if (o.ally(j) || !o.alive(j)) continue;
                double d = 0;
                for (int h = 0; h < nh; h++) d += wt[h] * (double)(iabs(pred[h].p[j].x - Me.x) + iabs(pred[h].p[j].y - Me.y));
                // 残血的敌人优先一点（抢击杀）
                d -= (double)(gi.max_hp(j) - o.p[j].hp) * 0.0;
                if (o.grouped)
                    for (int q = 0; q < o.n; q++)
                        if (q != me && o.ally(q) && o.alive(q) && o.inbox[q].intent == 1 && o.inbox[q].target == j) d -= 1500;
                if (d < best) best = d, tgt = j;
            }
        }
        lastTarget = tgt;
        i64 tx = 0, ty = 0;
        {
            double sx = 0, sy = 0;
            for (int h = 0; h < nh; h++) sx += wt[h] * (double)pred[h].p[tgt].x, sy += wt[h] * (double)pred[h].p[tgt].y;
            tx = (i64)sx;
            ty = (i64)sy;
        }
        const i64 dir = tx >= Me.x ? 1 : -1;

        // ---------- 候选动作
        std::vector<Cand> C;
        const bool gr = Me.plat >= -1;
        const bool canAct = free_st(Me);
        const int mk = attack_move(Me.st);
        const bool canc = mk >= 0 && Me.hit && Me.f > cf.mv[mk].s;
        const bool canBurst = (Me.st == S_HIT || Me.st == S_AIRHIT || Me.st == S_PULLED) && !Me.kd && Me.en >= cf.en_bar && Me.combo >= 1;
        const bool skOK = Me.en >= cf.en_bar && Me.scd == 0;
        const bool spOK0 = Me.en >= 3 * cf.en_bar;
        bool superSafe = false;
        {
            const Player& Q = o.p[tgt];
            const i64 fl = Q.len > 0 ? Q.len - Q.f + 1 : 0;
            const bool stuck = hurt_state(Q.st) || Q.st == S_GSTUN || Q.st == S_BREAK || Q.st == S_LAND || attack_move(Q.st) >= 0 || Q.st == S_THROW || Q.st == S_SKILL || Q.st == S_SUPER;
            if (stuck && fl >= (Me.skill == K_CHAIN ? 13 : 18) && !base.invul(Q) && Q.st != S_THROWN) superSafe = true;
            if (Me.skill == K_COUNTER) superSafe = false;
        }
        const bool spOK = spOK0 && superSafe;
        if (canAct) {
            C.push_back({0, 0, 0, 1, false});
            if (gr) {
                C.push_back({(int)dir, 0, 0, 8, false});
                C.push_back({(int)-dir, 0, 0, 8, false});
                C.push_back({0, 0, A_GUARD, 8, true});
                C.push_back({0, 0, A_GUARD, 3, true});
                C.push_back({0, 0, A_LIGHT, 1, false});
                C.push_back({0, 0, A_THROW, 1, false});
                C.push_back({0, 0, A_HEAVY, 1, false});
                C.push_back({0, 1, A_HEAVY, 1, false});
                if (Me.dcd == 0) {
                    C.push_back({(int)dir, 0, A_DASH, 1, false});
                    C.push_back({(int)-dir, 0, A_DASH, 1, false});
                }
                if (Me.st == S_IDLE) {
                    C.push_back({(int)dir, 1, 0, 14, false});
                    C.push_back({0, 1, 0, 14, false});
                    C.push_back({(int)-dir, 1, 0, 14, false});
                    if (Me.plat >= 0) C.push_back({0, -1, 0, 1, false});
                }
                if (skOK) C.push_back({0, 0, A_SKILL, 1, false});
                if (spOK) C.push_back({0, 0, A_SUPER, 1, false});
            } else {
                C.push_back({(int)dir, 0, 0, 6, false});
                C.push_back({(int)-dir, 0, 0, 6, false});
                C.push_back({0, 0, A_LIGHT, 1, false});
                C.push_back({0, 0, A_HEAVY, 1, false});
                C.push_back({0, -1, A_HEAVY, 1, false});
                if (!Me.jumps && Me.jt >= cf.jump2_gap) {
                    C.push_back({(int)dir, 1, 0, 6, false});
                    C.push_back({0, 1, 0, 6, false});
                }
                if (skOK && gi.cf.mode >= 0 && (Me.skill == K_BLINK || Me.skill == K_WAVE || Me.skill == K_CHAIN || Me.skill == K_MINE))
                    C.push_back({0, 0, A_SKILL, 1, false});
                if (spOK && (Me.skill == K_BLINK || Me.skill == K_CHAIN)) C.push_back({0, 0, A_SUPER, 1, false});
            }
        } else if (canc) {
            C.push_back({0, 0, 0, 1, false});
            if (Me.st == S_L1 || Me.st == S_L2) {
                C.push_back({0, 0, A_LIGHT, 1, false});
                C.push_back({0, 0, A_HEAVY, 1, false});
                C.push_back({0, 1, A_HEAVY, 1, false});
            }
            if (Me.st == S_AIRL) {
                C.push_back({0, 0, A_HEAVY, 1, false});
                C.push_back({0, -1, A_HEAVY, 1, false});
            }
            if (skOK && (gr || Me.skill == K_BLINK || Me.skill == K_WAVE || Me.skill == K_CHAIN || Me.skill == K_MINE)) C.push_back({0, 0, A_SKILL, 1, false});
            if (spOK0 && Me.hit == 1 && (gr || Me.skill == K_BLINK || Me.skill == K_CHAIN)) C.push_back({0, 0, A_SUPER, 1, false});
        } else if (canBurst) {
            C.push_back({0, 0, 0, 1, false});
            C.push_back({0, 0, A_BURST, 1, false});
        }
        if (C.empty()) {
            out.face = dir;
            // 挑飞打中后可以跳起追打：交给下一步
            record(out);
            return out;
        }

        // ---------- 评估
        const int H = 24;
        const double alpha = 0.5;
        const double budget = 2.5;
        double bestS = -1e18;
        int bestC = 0;
        for (size_t c = 0; c < C.size(); c++) {
            if (c > 0 && elapsed() > budget) break;
            const Cand& cd = C[c];
            double sum = 0, mn = 1e18, wsum = 0;
            bool cut = false;
            for (int h = 0; h < nh; h++) {
                if (wt[h] < 0.01) continue;
                if (c > 0 && elapsed() > budget + 0.8) { cut = true; break; }
                Game g = pred[h];
                Player mine[64];
                for (int s = 0; s < H && !g.over; s++) {
                    mine[s] = g.p[me];
                    Action acts[MAXP];
                    for (int j = 0; j < g.n; j++) {
                        if (j == me) {
                            Action a;
                            const Player& P = g.p[me];
                            const int jn = g.nearest(me);
                            if (jn >= 0) a.face = g.p[jn].x >= P.x ? 1 : -1;
                            if (s < cd.hold) {
                                a.mx = cd.mx;
                                a.my = cd.my;
                                if (s == 0 || cd.rep) a.act = cd.act;
                            }
                            if (s >= cd.hold && P.st == S_IDLE && P.plat >= -1 && jn >= 0) {
                                const Player& E = g.p[jn];
                                if ((vulnerable(g, E) || E.st == S_HIT || (E.st == S_PULLED && E.sub == 1)) && iabs(E.x - P.x) <= 1250 && iabs(E.y - P.y) < 500) a.act = A_LIGHT;
                                const int em = attack_move(E.st);
                                if (em >= 0 && E.f <= g.mv(em).s + g.mv(em).a && iabs(E.x - P.x) < 1700 && iabs(E.y - P.y) < 1500) a.act = A_GUARD;
                            }
                            if (s > 0) {
                                if ((P.st == S_L1 || P.st == S_L2) && P.hit == 1) a.act = A_LIGHT;
                                else if (P.st == S_AIRL && P.hit == 1) a.act = A_HEAVY;
                                else if (P.st == S_UPPER && P.hit == 1) { a.my = 1; }
                            }
                            acts[j] = a;
                        } else if (o.ally(j)) {
                            acts[j] = allyPolicy(g, j);
                        } else {
                            const int vs = s - D;
                            const Player* vw = nullptr;
                            if (vs >= 0) vw = &mine[vs];
                            else if (t + vs >= 0 && t + vs < MAXT && have[t + vs]) vw = &hp_[t + vs][me];
                            acts[j] = policy(g, j, h, me, vw);
                        }
                    }
                    g.step(acts);
                }
                const double v = evalState(pred[h], g, tgt);
                sum += wt[h] * v;
                wsum += wt[h];
                mn = std::min(mn, v);
            }
            if (cut || wsum <= 0) break;
            double sc = alpha * sum / wsum + (1 - alpha) * mn;
            if (cd.act == A_THROW) sc -= 80.0 * (thrMiss + 0.3) / (thrTry + 1.0);
            if (sc > bestS) bestS = sc, bestC = (int)c;
        }
        const Cand& b = C[bestC];
        out.mx = b.mx;
        out.my = b.my;
        out.act = b.act;
        out.face = dir;
        if (b.act == A_SUPER) out.say = "铁索连环，给我过来！";
        // 打倒台词（只有这一步真的打倒了人才会显示）
        if (b.act != A_SUPER && t > 0) {
            int lowj = -1;
            for (int j = 0; j < o.n; j++)
                if (!o.ally(j) && o.alive(j) && (lowj < 0 || o.p[j].hp < o.p[lowj].hp)) lowj = j;
            if (lowj >= 0) out.say = pick("承让了，" + strip_space(gi.name[lowj]) + "！", "下一个是谁？");
        }
        if (o.grouped) out.msg = Message{1, 0, tgt};
        record(out);
        return out;
    }
};

FIGHT_MAIN(Bot)
