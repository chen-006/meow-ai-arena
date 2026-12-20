// 武林大会 · 选手程序
// 思路：从"6 步以前的完整局面"出发，把敌人这 6 步可能做的事各推演一遍，
// 用自己（和队友）现在的真实状态去核对（对得上的假设权重大），
// 再对每种假设试自己的几种打法，挑期望最好的。
// 敌人的行为不是固定的：从观察里统计每个敌人"在什么距离上爱做什么"，用它给假设和后续推演加权。
#include "fight.hpp"
#include <chrono>
#include <cmath>
#include <algorithm>
using namespace fight;

static inline double nowms() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

enum { PN_NOP = 0, PN_APPROACH, PN_AGGRO, PN_GUARD, PN_THROW, PN_JUMP, PN_RETREAT, PN_SKILL, PN_HEAVY, PN_N };
// 行为分类 -> 策略
static const int CLS_POL[9] = {PN_AGGRO, PN_GUARD, PN_THROW, PN_JUMP, PN_RETREAT, PN_SKILL, PN_HEAVY, PN_APPROACH, PN_NOP};
static const int POL_CLS[PN_N] = {8, 7, 0, 1, 2, 3, 4, 5, 6};
static const double POL_PRIOR[PN_N] = {0.05, 0.14, 0.30, 0.20, 0.07, 0.07, 0.04, 0.09, 0.04};

static const int MAXH = 6;
static const int NSLOT = 4;

struct Save {
    i64 t = 0;
    int no = 0;
    bool over = false;
    int winner = -1, winner_team = -1, reason = 0;
    Player p[MAXP];
    Obj o[MAXOBJ];
    int lasthit[MAXP];
    i64 dead_t[MAXP];
    int killer[MAXP];
};

static inline void saveS(const Game& g, Save& s) {
    s.t = g.t; s.no = g.no; s.over = g.over; s.winner = g.winner; s.winner_team = g.winner_team; s.reason = g.reason;
    for (int i = 0; i < g.n; ++i) {
        s.p[i] = g.p[i]; s.lasthit[i] = g.lasthit[i]; s.dead_t[i] = g.dead_t[i]; s.killer[i] = g.killer[i];
    }
    for (int k = 0; k < g.no; ++k) s.o[k] = g.o[k];
}
static inline void loadS(Game& g, const Save& s) {
    g.t = s.t; g.no = s.no; g.over = s.over; g.winner = s.winner; g.winner_team = s.winner_team; g.reason = s.reason;
    for (int i = 0; i < g.n; ++i) {
        g.p[i] = s.p[i]; g.lasthit[i] = s.lasthit[i]; g.dead_t[i] = s.dead_t[i]; g.killer[i] = s.killer[i];
    }
    for (int k = 0; k < s.no; ++k) g.o[k] = s.o[k];
}

// 朝目标移动（含跳上平台 / 落下平台 / 二段跳）
static inline void moveToward(const Game& g, int j, int e, Action& a) {
    const Player& P = g.p[j];
    const Player& Q = g.p[e];
    const i64 dir = Q.x >= P.x ? 1 : -1;
    const i64 dy = Q.y - P.y;
    a.mx = dir;
    a.face = dir;
    if (P.plat >= -1) {
        if (dy > 1400) a.my = 1;
        else if (dy < -900 && P.plat >= 0) a.my = -1;
    } else {
        if (dy > 1200 && !P.jumps && P.jt >= g.cf.jump2_gap) a.my = 1;
    }
}

// 某人在策略 pid 下的这一步动作
static void enemyPol(const Game& g, int j, int pid, Action& a) {
    a = Action();
    if (!g.alive(j)) return;
    const Player& P = g.p[j];
    const Config& cf = g.cf;
    const int e = g.nearest(j);
    if (e < 0) return;
    const Player& Q = g.p[e];
    const i64 dx = Q.x - P.x, adx = iabs(dx), dy = Q.y - P.y;
    const i64 dir = dx >= 0 ? 1 : -1;
    const bool gr = P.plat >= -1;
    if (g.can_cancel(P)) {
        const bool cont = P.hit == 1 || (P.hit == 2 && pid == PN_AGGRO);
        if (cont) {
            if (P.st == S_L1 || P.st == S_L2) a.act = A_LIGHT;
            else if (P.st == S_AIRL) a.act = A_HEAVY;
        }
        return;
    }
    if (P.st == S_UPPER) {
        if (P.hit == 1 && P.f > cf.mv[M_UPPER].s + cf.mv[M_UPPER].a) a.my = 1;
        return;
    }
    if (P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) {
        if (pid == PN_AGGRO && P.en >= cf.en_bar && !P.kd && P.combo >= 2) a.act = A_BURST;
        return;
    }
    if (P.st != S_IDLE && P.st != S_GUARD) return;
    if (pid == PN_NOP) return;
    a.face = dir;
    const bool near = adx <= 1150 && iabs(dy) <= 500;
    switch (pid) {
        case PN_APPROACH:
            moveToward(g, j, e, a);
            break;
        case PN_AGGRO:
            if (gr) {
                if (near) a.act = A_LIGHT;
                else moveToward(g, j, e, a);
            } else {
                if (adx <= 1000 && dy > -1700 && dy < 500) a.act = A_LIGHT;
                else moveToward(g, j, e, a);
            }
            break;
        case PN_GUARD:
            if (gr && adx < 2400 && iabs(dy) < 1500) a.act = A_GUARD;
            else moveToward(g, j, e, a);
            break;
        case PN_THROW:
            if (gr && adx <= 1050 && iabs(dy) <= 300) { a.act = A_THROW; a.mx = dir; }
            else moveToward(g, j, e, a);
            break;
        case PN_JUMP:
            if (gr) {
                if (adx >= 800 && adx <= 3200) { a.my = 1; a.mx = dir; }
                else moveToward(g, j, e, a);
            } else {
                if (adx <= 950 && dy > -1600 && dy < 300) a.act = A_LIGHT;
                else moveToward(g, j, e, a);
            }
            break;
        case PN_RETREAT:
            a.mx = -dir;
            if (gr && adx < 1800 && P.dcd == 0) a.act = A_DASH;
            break;
        case PN_SKILL:
            if (P.en >= 3 * cf.en_bar && adx < 5000 && (gr || g.skill_air_ok((int)P.skill, true))) a.act = A_SUPER;
            else if (P.en >= cf.en_bar && P.scd == 0 && iabs(dy) < 700 && adx >= 1300 && adx <= 7000 &&
                     (gr || g.skill_air_ok((int)P.skill, false))) a.act = A_SKILL;
            else if (gr) {
                if (near) a.act = A_LIGHT;
                else moveToward(g, j, e, a);
            } else moveToward(g, j, e, a);
            break;
        case PN_HEAVY:
            if (gr && adx <= 1300 && iabs(dy) <= 900) {
                a.act = A_HEAVY;
                if (dy > 600) a.my = 1;
            } else moveToward(g, j, e, a);
            break;
        default:
            break;
    }
}

// 从队友上一步、前一步的状态猜他这一步按了什么
static Action guessAlly(const Player& A, const Player& B) {
    Action a;
    if (A.st == S_GUARD && (B.st == S_GUARD || B.st == S_GSTUN)) { a.act = A_GUARD; return a; }
    if (B.st == S_L2 || B.st == S_L3) a.act = A_LIGHT;
    else if (B.st == S_HEAVY || B.st == S_UPPER || B.st == S_AIRH || B.st == S_SLAM) {
        a.act = A_HEAVY;
        if (B.st == S_UPPER) a.my = 1;
        if (B.st == S_SLAM) a.my = -1;
    } else if (B.st == S_SKILL) a.act = A_SKILL;
    else if (B.st == S_SUPER) a.act = A_SUPER;
    else if (B.st == S_BURST) a.act = A_BURST;
    else if (B.st == S_GUARD || B.st == S_GSTUN) a.act = A_GUARD;
    else if (B.st == S_L1 || B.st == S_AIRL) a.act = A_LIGHT;
    else if (B.st == S_THROW) a.act = A_THROW;
    else if (B.st == S_DASH) a.act = A_DASH;
    else if (B.st == S_JUMPSQ) a.my = 1;
    else if (B.st == S_IDLE) {
        if (A.plat >= -1) {
            if (B.vx != 0) a.mx = isign(B.vx);
            if (B.y < A.y - 1 && A.plat >= 0) a.my = -1;
        } else {
            if (B.vx != 0) a.mx = isign(B.vx);
            if (B.jumps && !A.jumps) a.my = 1;
        }
    }
    if (B.st == S_DASH) a.mx = isign(B.vx);
    if (B.st == S_THROW && B.aux != 0) a.mx = isign(B.aux);
    if (B.face != A.face && (B.st == S_IDLE || B.st == S_GUARD || B.st == S_JUMPSQ)) a.face = B.face;
    return a;
}

// 敌人从上一步到这一步选了什么（-1 = 看不出来）
static int classify(const Player& A, const Player& B, i64 dirToOpp) {
    if (A.st != S_IDLE && A.st != S_GUARD) return -1;
    if (hurt_state(B.st) || B.st == S_KO || B.st == S_DOWN || B.st == S_GETUP || B.st == S_LOCKED) return -1;
    switch (B.st) {
        case S_L1: return 0;
        case S_GUARD: case S_GSTUN: return 1;
        case S_THROW: return 2;
        case S_JUMPSQ: return 3;
        case S_DASH: return 4;
        case S_SKILL: case S_SUPER: return 5;
        case S_HEAVY: case S_UPPER: return 6;
        case S_IDLE: {
            if (A.st == S_GUARD) return 1;
            if (B.vx != 0) return isign(B.vx) == dirToOpp ? 7 : 4;
            if (B.y < A.y - 1) return 7;
            return 8;
        }
        default: return -1;
    }
}

struct Cand {
    Action a;
    int tgt;
    double v;
    int st[3];
    int nst;
};

static inline void setStyles(Cand& c, bool cancelWindow) {
    const i64 act = c.a.act;
    if (act == A_GUARD) {
        c.st[0] = 1; c.st[1] = 3; c.nst = 2;
    } else if (act == A_LIGHT || act == A_HEAVY || act == A_THROW || act == A_SKILL || act == A_SUPER || act == A_BURST ||
               cancelWindow) {
        c.st[0] = 0; c.st[1] = 1; c.nst = 2;
    } else {
        c.st[0] = 0; c.st[1] = 1; c.st[2] = 2; c.nst = 3;
    }
}

struct Bot {
    static const int SKILL = K_CHAIN;

    Game G;
    bool ginited = false;
    int n = 2, seat = 0, mode = 0, myteam = 0;
    int team[MAXP];
    i64 maxhp[MAXP];
    int eskill[MAXP];
    int lasthitEst[MAXP];
    double stat[MAXP][3][9];
    struct H {
        Player p[MAXP];
        int no = 0;
        Obj o[MAXOBJ];
        Action a;
    };
    H hist[16];
    Save base;
    Save hs[MAXH];
    double hw[MAXH];
    int hp_order[MAXH][MAXP][NSLOT];
    double hslotw[MAXH][NSLOT];
    int hnslot[MAXH];
    int nh = 0;
    Save cur;
    long long nodes = 0;
    long long budget = 12000;
    double deadline = 0;
    double W_MY = 2.6, W_DMG = 0.75, W_KILL = 1.1;

    void init(const GameInfo& gi) {
        n = gi.n;
        seat = gi.seat;
        mode = gi.cf.mode;
        myteam = gi.team_of(seat);
        if (const char* s = std::getenv("F_MY")) W_MY = std::atof(s);
        if (const char* s = std::getenv("F_DMG")) W_DMG = std::atof(s);
        if (const char* s = std::getenv("F_KILL")) W_KILL = std::atof(s);
        for (int i = 0; i < MAXP; ++i) {
            team[i] = gi.team_of(i);
            maxhp[i] = gi.max_hp(i);
            eskill[i] = gi.skill[i];
            lasthitEst[i] = -1;
            for (int b = 0; b < 3; ++b)
                for (int c = 0; c < 9; ++c) stat[i][b][c] = 0;
        }
    }

    // 敌人 j 在某距离档上各策略的权重
    void polW(int j, int bucket, double* w) const {
        double tot = 0;
        for (int p = 0; p < PN_N; ++p) {
            w[p] = stat[j][bucket][POL_CLS[p]] + POL_PRIOR[p] * 1.5;
            tot += w[p];
        }
        for (int p = 0; p < PN_N; ++p) w[p] /= tot;
    }
    static int bucketOf(i64 d, i64 dy) {
        if (d <= 1400 && iabs(dy) <= 600) return 0;
        if (d <= 3200) return 1;
        return 2;
    }

    // ------------------------------------------------------------ 局面评估
    double evalG(const Game& g) const {
        const Player& P = g.p[seat];
        double v = 0;
        if (mode == 2) {
            i64 mine = 0, theirs = 0, enMine = 0, enTheirs = 0;
            int na = 0, ne = 0, nally = 0;
            for (int i = 0; i < n; ++i)
                if (team[i] == myteam && i != seat) ++nally;
            for (int i = 0; i < n; ++i)
                if (g.alive(i)) {
                    if (team[i] == myteam) {
                        mine += (i == seat && nally == 0) ? g.p[i].hp * 7 / 5 : g.p[i].hp;
                        enMine += g.p[i].en; ++na;
                    } else { theirs += g.p[i].hp; enTheirs += g.p[i].en; ++ne; }
                }
            v = (double)(mine - theirs);
            if (!na) v -= 1e6;
            else if (!ne) v += 1e6;
            v += 0.05 * (double)(enMine - enTheirs);
        } else if (mode == 1) {
            v = W_MY * 1000.0 * (double)P.hp / (double)maxhp[seat];
            i64 enE = 0;
            int ne = 0;
            for (int i = 0; i < n; ++i)
                if (i != seat) {
                    v += W_DMG * 1000.0 * (1.0 - (double)g.p[i].hp / (double)maxhp[i]);
                    if (g.alive(i)) { enE += g.p[i].en; ++ne; }
                }
            for (int i = 0; i < n; ++i)
                if (g.killer[i] == seat) v += W_KILL * 1000.0;
            if (!g.alive(seat)) v -= 1e6;
            else if (g.over && g.winner == seat) v += 1e6;
            if (ne) v += 0.05 * ((double)P.en - (double)enE / ne);
        } else {
            int o = 1 - seat;
            v = (double)(P.hp - g.p[o].hp);
            if (!g.alive(seat)) v -= 1e6;
            else if (!g.alive(o)) v += 1e6;
            v += 0.07 * (double)(P.en - g.p[o].en);
        }
        // 还没打完的连段 / 大招：按剩余段数估
        for (int i = 0; i < n; ++i) {
            if (i == seat || !g.alive(i)) continue;
            const Player& Q = g.p[i];
            double pot = 0;
            if (Q.st == S_LOCKED && Q.lk >= 0 && Q.lk < n) {
                const Player& A = g.p[Q.lk];
                if (A.st == S_SUPER && A.sub == 3) {
                    const MoveData& m = g.cf.mv[M_XBLINK + A.skill];
                    pot = (double)(m.n - A.aux) * (double)m.dmg * 0.72;
                }
            } else if (Q.st == S_BREAK) pot = 120;
            else if (Q.st == S_HIT || Q.st == S_AIRHIT) pot = 50;
            if (pot > 0) {
                bool good = (team[i] != myteam);
                if (good) {
                    if (!(can_act(P) || g.can_cancel(P))) pot = 0;
                }
                v += good ? pot : -pot;
            }
        }
        // 走位：别离敌人太远、别站在敌人脚下
        const int e = g.nearest(seat);
        if (e >= 0) {
            const Player& Q = g.p[e];
            const i64 dx = iabs(Q.x - P.x), dy = Q.y - P.y;
            v -= 0.02 * (double)imin(dx, 8000) / 1000.0;
            if (dy > 0) v -= 0.03 * (double)imin(dy, 3000) / 1000.0;
        }
        return v;
    }

    // ------------------------------------------------------------ 我在推演里的后续动作
    void myFollow(const Game& g, int tgt, int style, const Action& first, Action& a) const {
        a = Action();
        if (!g.alive(seat)) return;
        const Player& P = g.p[seat];
        const Config& cf = g.cf;
        int e = tgt;
        if (e < 0 || e >= n || !g.alive(e) || (mode == 2 && team[e] == myteam)) e = g.nearest(seat);
        if (e < 0) return;
        const Player& Q = g.p[e];
        const i64 dx = Q.x - P.x, adx = iabs(dx), dy = Q.y - P.y;
        const i64 dir = dx >= 0 ? 1 : -1;
        const bool gr = P.plat >= -1;
        if (g.can_cancel(P)) {
            if (P.hit == 1 || (P.hit == 2 && style == 0)) {
                if (P.st == S_L1 || P.st == S_L2) a.act = A_LIGHT;
                else if (P.st == S_AIRL) a.act = A_HEAVY;
            }
            return;
        }
        if (P.st == S_UPPER) {
            if (P.hit == 1 && P.f > cf.mv[M_UPPER].s + cf.mv[M_UPPER].a) a.my = 1;
            return;
        }
        if (P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) {
            if (style == 1 && P.en >= cf.en_bar && !P.kd && P.combo >= 2) a.act = A_BURST;
            return;
        }
        if (P.st != S_IDLE && P.st != S_GUARD) return;
        if (style == 2) {  // 保持首步：站着不动 / 继续走 / 继续防
            a = first;
            if (first.act != A_GUARD) a.act = A_NONE;
            return;
        }
        if (style == 3) {  // 一直防
            a.act = A_GUARD;
            a.face = dir;
            return;
        }
        a.face = dir;
        const bool near = adx <= 1150 && iabs(dy) <= 500;
        if (style == 0) {
            if (gr) {
                if (near) a.act = A_LIGHT;
                else moveToward(g, seat, e, a);
            } else {
                if (adx <= 1000 && dy > -1700 && dy < 500) a.act = A_LIGHT;
                else moveToward(g, seat, e, a);
            }
        } else {
            if (gr) {
                if (adx < 2000 && iabs(dy) < 1200 && busy_attacking(Q)) a.act = A_GUARD;
                else if (adx <= 1050 && iabs(dy) <= 300 && g.guarding(Q)) { a.act = A_THROW; a.mx = dir; }
                else if (near) a.act = A_LIGHT;
                else moveToward(g, seat, e, a);
            } else {
                if (adx <= 900 && dy > -1500 && dy < 300) a.act = A_LIGHT;
                else moveToward(g, seat, e, a);
            }
        }
    }

    // ------------------------------------------------------------ 候选首步
    void genCand(const Game& g, std::vector<Cand>& out) const {
        const Player& P = g.p[seat];
        const Config& cf = g.cf;
        out.clear();
        Cand c;
        c.tgt = -1;
        c.v = 0;
        c.nst = 1;
        c.st[0] = c.st[1] = c.st[2] = 0;
        const bool cw = g.can_cancel(P);
        if (!g.alive(seat)) {
            c.a = Action();
            out.push_back(c);
            return;
        }
        if (g.can_cancel(P)) {
            c.tgt = g.nearest(seat);
            c.a = Action();
            out.push_back(c);
            c.a = Action(); c.a.act = A_LIGHT; out.push_back(c);
            c.a = Action(); c.a.act = A_HEAVY; out.push_back(c);
            c.a = Action(); c.a.act = A_HEAVY; c.a.my = (P.plat == -2 ? -1 : 1); out.push_back(c);
            if (P.en >= cf.en_bar && P.scd == 0 && (P.plat >= -1 || g.skill_air_ok((int)P.skill, false))) {
                c.a = Action(); c.a.act = A_SKILL; out.push_back(c);
            }
            if (P.en >= 3 * cf.en_bar && (P.plat >= -1 || g.skill_air_ok((int)P.skill, true))) {
                c.a = Action(); c.a.act = A_SUPER; out.push_back(c);
            }
            return;
        }
        if (P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) {
            c.tgt = -1;
            c.a = Action();
            out.push_back(c);
            if (P.en >= cf.en_bar && !P.kd && P.combo >= 1) {
                c.a = Action(); c.a.act = A_BURST; out.push_back(c);
            }
            return;
        }
        if (P.st == S_UPPER) {
            c.tgt = g.nearest(seat);
            c.a = Action();
            out.push_back(c);
            if (P.hit == 1 && P.f > cf.mv[M_UPPER].s + cf.mv[M_UPPER].a) {
                c.a = Action(); c.a.my = 1; out.push_back(c);
            }
            return;
        }
        if (P.st != S_IDLE && P.st != S_GUARD) {
            c.tgt = g.nearest(seat);
            c.a = Action();
            out.push_back(c);
            return;
        }
        const bool gr = P.plat >= -1;
        int tg[4], ntg = 0;
        for (int i = 0; i < n; ++i)
            if (i != seat && g.alive(i) && team[i] != myteam) {
                int k = ntg;
                while (k > 0 && (iabs(g.p[i].x - P.x) + iabs(g.p[i].y - P.y)) <
                                (iabs(g.p[tg[k - 1]].x - P.x) + iabs(g.p[tg[k - 1]].y - P.y))) --k;
                if (k < 3) {
                    for (int q = ntg; q > k; --q) tg[q] = tg[q - 1];
                    tg[k] = i;
                    if (ntg < 3) ++ntg;
                }
            }
        for (int q = 0; q < ntg; ++q) {
            const int e = tg[q];
            const Player& Q = g.p[e];
            const i64 dx = Q.x - P.x, adx = iabs(dx), dy = Q.y - P.y;
            const i64 dir = dx >= 0 ? 1 : -1;
            c.tgt = e;
            c.a = Action();
            moveToward(g, seat, e, c.a);
            out.push_back(c);
            if (gr) {
                if (adx <= 1250 && iabs(dy) <= 700) { c.a = Action(); c.a.act = A_LIGHT; c.a.face = dir; out.push_back(c); }
                if (adx <= 1500 && iabs(dy) <= 900) { c.a = Action(); c.a.act = A_HEAVY; c.a.face = dir; out.push_back(c); }
                if (adx <= 1300 && dy > -300 && dy < 2800) { c.a = Action(); c.a.act = A_HEAVY; c.a.my = 1; c.a.face = dir; out.push_back(c); }
                if (adx <= 1050 && iabs(dy) <= 300) { c.a = Action(); c.a.act = A_THROW; c.a.face = dir; c.a.mx = dir; out.push_back(c); }
            } else {
                if (adx <= 1100 && dy > -1800 && dy < 600) { c.a = Action(); c.a.act = A_LIGHT; c.a.face = dir; c.a.mx = dir; out.push_back(c); }
                if (adx <= 1300 && dy > -1800 && dy < 600) { c.a = Action(); c.a.act = A_HEAVY; c.a.face = dir; c.a.mx = dir; out.push_back(c); }
                if (adx <= 1000 && dy < 600) { c.a = Action(); c.a.act = A_HEAVY; c.a.my = -1; c.a.face = dir; out.push_back(c); }
            }
        }
        const int e = g.nearest(seat);
        i64 dir = 1;
        if (e >= 0) dir = g.p[e].x >= P.x ? 1 : -1;
        c.tgt = e;
        c.a = Action();
        out.push_back(c);
        if (gr) {
            c.a = Action(); c.a.act = A_GUARD; c.a.face = dir; out.push_back(c);
            if (e >= 0) {
                c.a = Action(); c.a.mx = -dir; c.a.face = dir; out.push_back(c);
                if (P.dcd == 0) {
                    c.a = Action(); c.a.act = A_DASH; c.a.mx = -dir; c.a.face = dir; out.push_back(c);
                    c.a = Action(); c.a.act = A_DASH; c.a.mx = dir; c.a.face = dir; out.push_back(c);
                }
            }
            c.a = Action(); c.a.my = 1; out.push_back(c);
            if (P.plat >= 0) { c.a = Action(); c.a.my = -1; out.push_back(c); }
        } else {
            if (!P.jumps && P.jt >= cf.jump2_gap) { c.a = Action(); c.a.my = 1; out.push_back(c); }
        }
        if (P.en >= cf.en_bar && P.scd == 0 && (gr || g.skill_air_ok((int)P.skill, false))) {
            c.a = Action(); c.a.act = A_SKILL; c.a.face = dir; out.push_back(c);
        }
        if (P.en >= 3 * cf.en_bar && (gr || g.skill_air_ok((int)P.skill, true))) {
            c.a = Action(); c.a.act = A_SUPER; c.a.face = dir; out.push_back(c);
        }
        // 去重
        for (size_t i = 0; i < out.size(); ++i)
            for (size_t k = out.size() - 1; k > i; --k)
                if (out[k].tgt == out[i].tgt && out[k].a.mx == out[i].a.mx && out[k].a.my == out[i].a.my &&
                    out[k].a.act == out[i].a.act && out[k].a.face == out[i].a.face)
                    out.erase(out.begin() + k);
        for (size_t i = 0; i < out.size(); ++i) setStyles(out[i], cw);
    }

    // ------------------------------------------------------------ 推演
    double rollout(const Cand& c, int h, int slot, int style, int D) {
        Game& g = G;
        loadS(g, cur);
        Action acts[MAXP];
        for (int s = 0; s < D; ++s) {
            if ((s & 7) == 7 && nowms() > deadline) break;
            for (int j = 0; j < n; ++j) {
                if (j == seat) {
                    if (s == 0) acts[j] = c.a;
                    else myFollow(g, c.tgt, style, c.a, acts[j]);
                } else if (hp_order[h][j][slot] >= 0)
                    enemyPol(g, j, hp_order[h][j][slot], acts[j]);
                else
                    acts[j] = Action();
            }
            g.step(acts);
            ++nodes;
            if (g.over) break;
        }
        return evalG(g);
    }

    double mismatch(const Game& g, const Obs& o) const {
        double d = 0;
        for (int j = 0; j < n; ++j)
            if (o.ally(j)) {
                const Player& S = g.p[j];
                const Player& R = o.p[j];
                if (S.hp != R.hp) d += 2.0 + iabs(S.hp - R.hp) / 150.0;
                if (S.st != R.st) d += 1.5;
                d += (iabs(S.x - R.x) + iabs(S.y - R.y)) / 600.0;
                if (S.f != R.f && S.st != S_IDLE) d += 0.2;
                if (S.en != R.en) d += 0.25;
            }
        return d;
    }

    // 推演出来的敌人状态 vs 观察到的（延迟）敌人状态
    static double trajMis(const Player& S, const Player& R) {
        double d = 0;
        if (S.st != R.st) d += 2.0;
        if (S.hp != R.hp) d += 1.5 + iabs(S.hp - R.hp) / 200.0;
        d += (iabs(S.x - R.x) + iabs(S.y - R.y)) / 500.0;
        if (S.st == R.st && S.f != R.f) d += 0.3;
        if (S.face != R.face && (R.st == S_IDLE || R.st == S_GUARD)) d += 0.2;
        if (S.en != R.en) d += 0.2;
        if (S.st == S_KO != (R.st == S_KO)) d += 3.0;
        return d;
    }

    Action decide(const Obs& o) {
        const double T0 = nowms();
        const GameInfo& gi = info();
        const Config& cf = gi.cf;
        n = o.n;
        seat = o.seat;
        mode = cf.mode;
        if (!ginited) {
            G = Game(gi, o);
            ginited = true;
        }
        const i64 t = o.t;
        nodes = 0;
        deadline = T0 + 4.3;
        budget = n == 2 ? 7000 : (n == 3 ? 5200 : (n == 4 ? 4200 : (n == 5 ? 3400 : 3000)));
        H& hc = hist[t & 15];
        hc.no = (int)o.objs.size();
        for (int j = 0; j < n; ++j) hc.p[j] = o.p[j];
        for (int k = 0; k < hc.no; ++k) hc.o[k] = o.objs[k];

        // ---- 行为统计（用延迟观察到的"上一步 -> 这一步"）
        if (t > 0) {
            const H& hp = hist[(t - 1) & 15];
            for (int j = 0; j < n; ++j) {
                for (int b = 0; b < 3; ++b)
                    for (int c = 0; c < 9; ++c) stat[j][b][c] *= 0.985;
                if (j == seat) continue;
                const Player& A = hp.p[j];
                const Player& B = o.p[j];
                if (B.st == S_KO || A.st == S_KO) continue;
                i64 bd = 0, bdy = 0;
                bool first = true;
                for (int k = 0; k < n; ++k) {
                    if (k == j) continue;
                    if (mode == 2 && team[k] == team[j]) continue;
                    const Player& R = o.ally(k) ? hp.p[k] : o.p[k];
                    if (R.st == S_KO || R.hp <= 0) continue;
                    const i64 d = iabs(R.x - A.x) + iabs(R.y - A.y);
                    if (first || d < bd) { bd = d; bdy = R.y - A.y; first = false; }
                }
                if (first) continue;
                const int cl = classify(A, B, isign(o.p[seat].x - A.x));
                if (cl >= 0) stat[j][bucketOf(bd, bdy)][cl] += 1.0;
                if (hp.p[seat].hp > o.p[seat].hp) {
                    // 我这一步掉血了：记一下大概是谁打的
                    int who = -1;
                    i64 wd = 0;
                    for (int k = 0; k < n; ++k) {
                        if (k == seat || o.ally(k)) continue;
                        const Player& R = o.p[k];
                        if (R.st == S_KO) continue;
                        const i64 d = iabs(R.x - hp.p[seat].x) + iabs(R.y - hp.p[seat].y);
                        if (who < 0 || d < wd) { who = k; wd = d; }
                    }
                    lasthitEst[seat] = who;
                }
            }
        }

        // ---- 6 步以前的完整局面（敌人用当时的延迟观察）
        const i64 delay = cf.delay;
        const i64 t0 = imax(0, t - delay);
        const int nsteps = (int)(t - t0);
        const H& ha = hist[t0 & 15];
        const H& he = hist[t & 15];
        Game& g = G;
        g.n = n;
        g.t = t0;
        g.over = false;
        g.winner = -1;
        g.winner_team = -1;
        g.reason = 0;
        g.no = 0;
        g.hits.clear();
        for (int j = 0; j < n; ++j) {
            g.p[j] = o.ally(j) ? ha.p[j] : he.p[j];
            g.lasthit[j] = lasthitEst[j];
            g.dead_t[j] = -1;
            g.killer[j] = -1;
        }
        for (int k = 0; k < ha.no; ++k)
            if (o.ally((int)ha.o[k].owner)) g.add_obj(ha.o[k]);
        for (int k = 0; k < he.no; ++k)
            if (!o.ally((int)he.o[k].owner)) g.add_obj(he.o[k]);
        saveS(g, base);

        // ---- 每个敌人这 6 步可能怎么打（按统计权重取前几名）
        int pol[MAXP][8], npol[MAXP];
        double pprior[MAXP][8];
        int order[MAXP], ne = 0;
        for (int j = 0; j < n; ++j)
            if (j != seat && g.alive(j) && !o.ally(j)) order[ne++] = j;
        std::sort(order, order + ne, [&](int a, int b) {
            return iabs(g.p[a].x - g.p[seat].x) + iabs(g.p[a].y - g.p[seat].y) <
                   iabs(g.p[b].x - g.p[seat].x) + iabs(g.p[b].y - g.p[seat].y);
        });
        for (int q = 0; q < ne; ++q) {
            const int j = order[q];
            const Player& Q = g.p[j];
            int e2 = -1;
            i64 bd = 0;
            for (int k = 0; k < n; ++k) {
                if (k == j || !g.alive(k)) continue;
                if (mode == 2 && team[k] == team[j]) continue;
                const i64 d = iabs(Q.x - g.p[k].x) + iabs(Q.y - g.p[k].y);
                if (e2 < 0 || d < bd) { e2 = k; bd = d; }
            }
            double w[PN_N];
            polW(j, bucketOf(e2 >= 0 ? bd : 99999, e2 >= 0 ? g.p[e2].y - Q.y : 0), w);
            int id[PN_N];
            for (int p = 0; p < PN_N; ++p) id[p] = p;
            std::sort(id, id + PN_N, [&](int a, int b) { return w[a] > w[b]; });
            const int keep = q == 0 ? 6 : (q == 1 ? 3 : 1);
            npol[j] = keep;
            for (int k = 0; k < keep; ++k) {
                pol[j][k] = id[k];
                pprior[j][k] = w[id[k]];
            }
        }
        int idx[MAXP] = {0, 0, 0, 0, 0, 0};
        nh = 0;
        {
            Save tmp[MAXH];
            double tw[MAXH];
            int ntmp = 0;
            while (true) {
                loadS(g, base);
                Action acts[MAXP];
                double prior = 1.0;
                for (int q = 0; q < ne; ++q) prior *= pprior[order[q]][idx[order[q]]];
                double tr = 0;
                for (int k = 0; k < nsteps; ++k) {
                    const H& hk = hist[(t0 + k) & 15];
                    const H& hk1 = hist[(t0 + k + 1) & 15];
                    for (int j = 0; j < n; ++j) {
                        if (j == seat) acts[j] = hk.a;
                        else if (o.ally(j)) acts[j] = guessAlly(hk.p[j], hk1.p[j]);
                        else if (npol[j] > 0) enemyPol(g, j, pol[j][idx[j]], acts[j]);
                        else acts[j] = Action();
                    }
                    g.step(acts);
                    if (g.over) break;
                }
                const double d = mismatch(g, o);
                const double w = std::exp(-d) * prior;
                if (ntmp < MAXH) {
                    saveS(g, tmp[ntmp]);
                    tw[ntmp++] = w;
                } else {
                    int mi = 0;
                    for (int q = 1; q < ntmp; ++q)
                        if (tw[q] < tw[mi]) mi = q;
                    if (w > tw[mi]) {
                        saveS(g, tmp[mi]);
                        tw[mi] = w;
                    }
                }
                int q = 0;
                while (q < ne) {
                    const int j = order[q];
                    if (++idx[j] < npol[j]) break;
                    idx[j] = 0;
                    ++q;
                }
                if (q >= ne) break;
                if (nowms() - T0 > 1.4) break;
            }
            int ord[MAXH];
            for (int q = 0; q < ntmp; ++q) ord[q] = q;
            std::sort(ord, ord + ntmp, [&](int a, int b) { return tw[a] > tw[b]; });
            double wsum = 0;
            nh = imin(ntmp, n > 2 ? 4 : 5);
            for (int q = 0; q < nh; ++q) {
                hs[q] = tmp[ord[q]];
                hw[q] = tw[ord[q]];
                wsum += hw[q];
            }
            if (wsum <= 1e-12) {
                nh = 1;
                hw[0] = 1;
                wsum = 1;
            }
            for (int q = 0; q < nh; ++q) hw[q] /= wsum;
        }
        // 每个假设下，各人后续最可能的行为（按槽位）
        for (int h = 0; h < nh; ++h) {
            double sw[NSLOT] = {0, 0, 0, 0};
            int cnt = 0;
            for (int j = 0; j < n; ++j) {
                for (int r = 0; r < NSLOT; ++r) hp_order[h][j][r] = -1;
                if (j == seat || hs[h].p[j].st == S_KO || hs[h].p[j].hp <= 0) continue;
                const Player& Q = hs[h].p[j];
                int e2 = -1;
                i64 bd = 0;
                for (int k = 0; k < n; ++k) {
                    if (k == j || hs[h].p[k].st == S_KO || hs[h].p[k].hp <= 0) continue;
                    if (mode == 2 && team[k] == team[j]) continue;
                    const i64 d = iabs(Q.x - hs[h].p[k].x) + iabs(Q.y - hs[h].p[k].y);
                    if (e2 < 0 || d < bd) { e2 = k; bd = d; }
                }
                i64 dyy = e2 >= 0 ? hs[h].p[e2].y - Q.y : 0;
                double w[PN_N];
                polW(j, bucketOf(e2 >= 0 ? bd : 99999, dyy), w);
                int id[PN_N];
                for (int p = 0; p < PN_N; ++p) id[p] = p;
                std::sort(id, id + PN_N, [&](int a, int b) { return w[a] > w[b]; });
                for (int r = 0; r < NSLOT; ++r) {
                    hp_order[h][j][r] = id[r];
                    sw[r] += w[id[r]];
                }
                ++cnt;
            }
            double tot = 0;
            hnslot[h] = 0;
            for (int r = 0; r < NSLOT; ++r) {
                hslotw[h][r] = cnt ? sw[r] / cnt : (r == 0 ? 1.0 : 0.0);
                tot += hslotw[h][r];
                if (hslotw[h][r] > 0.05) hnslot[h] = r + 1;
            }
            if (hnslot[h] < 1) hnslot[h] = 1;
            for (int r = 0; r < NSLOT; ++r) hslotw[h][r] /= tot;
        }

        // ---- 候选
        loadS(g, hs[0]);
        std::vector<Cand> cands;
        genCand(g, cands);
        const int nc = (int)cands.size();
        int best = 0;
        if (nc > 1) {
            // 第一层：所有候选都用便宜的推演过一遍
            const int h1 = imin(nh, 2), D1 = 6;
            for (int ci = 0; ci < nc; ++ci) {
                double acc = 0, mn = 1e18;
                const Cand& cc = cands[ci];
                for (int h = 0; h < h1; ++h) {
                    cur = hs[h];
                    double m = 0;
                    for (int r = 0; r < imin(hnslot[h], 2); ++r) {
                        const double v = rollout(cc, h, r, cc.st[0], D1);
                        m += v * hslotw[h][r];
                        if (v < mn) mn = v;
                    }
                    acc += hw[h] * (0.6 * m + 0.4 * mn);
                }
                cands[ci].v = acc;
                if (nowms() - T0 > 2.0) {
                    for (int cj = ci + 1; cj < nc; ++cj) cands[cj].v = -1e17 + cj;
                    break;
                }
            }
            std::vector<int> ord(nc);
            for (int i = 0; i < nc; ++i) ord[i] = i;
            std::sort(ord.begin(), ord.end(), [&](int a, int b) { return cands[a].v > cands[b].v; });
            // 第二层：前几名用全部假设、中等长度
            const int top2 = imin(nc, n >= 5 ? 5 : 6);
            const int D2 = 14;
            for (int q = 0; q < top2; ++q) {
                Cand& c = cands[ord[q]];
                double acc = 0;
                for (int h = 0; h < nh; ++h) {
                    cur = hs[h];
                    double m = 0, mn = 1e18;
                    for (int r = 0; r < hnslot[h]; ++r)
                        for (int si = 0; si < c.nst; ++si) {
                            const double v = rollout(c, h, r, c.st[si], D2);
                            m += v * hslotw[h][r] / c.nst;
                            if (v < mn) mn = v;
                        }
                    acc += hw[h] * (0.6 * m + 0.4 * mn);
                }
                c.v = 0.4 * c.v + 0.6 * acc;
                if (nodes > budget * 0.6 || nowms() - T0 > 3.2) break;
            }
            std::sort(ord.begin(), ord.end(), [&](int a, int b) { return cands[a].v > cands[b].v; });
            // 第三层：最好的两三个用长推演（看得到整套连段 / 大招）
            const int top3 = imin(nc, n >= 5 ? 2 : 3);
            const int D3 = 30;
            for (int q = 0; q < top3; ++q) {
                Cand& c = cands[ord[q]];
                double acc = 0;
                for (int h = 0; h < nh; ++h) {
                    cur = hs[h];
                    double m = 0, mn = 1e18;
                    for (int r = 0; r < hnslot[h]; ++r)
                        for (int si = 0; si < c.nst; ++si) {
                            const double v = rollout(c, h, r, c.st[si], D3);
                            m += v * hslotw[h][r] / c.nst;
                            if (v < mn) mn = v;
                        }
                    acc += hw[h] * (0.6 * m + 0.4 * mn);
                }
                c.v = 0.5 * c.v + 0.5 * acc;
                if (nodes > budget || nowms() - T0 > 4.0) break;
            }
            for (int i = 1; i < nc; ++i)
                if (cands[i].v > cands[best].v) best = i;
        }
        Action a = cands[best].a;
        const int tg = cands[best].tgt;

        if (o.grouped) {
            if (a.act == A_GUARD) a.msg = Message{4, 0, -1};
            else if (tg >= 0) a.msg = Message{1, 0, tg};
        }
        if (t == 0) {
            a.say = "武林大会？正好活动筋骨";
            a.last_words = "大意了……再战！";
            a.victory = "承让。下一个是谁？";
        } else if (o.me().st == S_SUPER && o.me().f <= 1) {
            a.say = "接我这一招！";
        } else if (tg >= 0 && o.p[tg].hp > 0 && o.p[tg].hp < 260 && a.act >= A_LIGHT) {
            a.say = "倒下吧！";
        }
        hist[t & 15].a = a;
        return a;
    }
};

FIGHT_MAIN(Bot)
