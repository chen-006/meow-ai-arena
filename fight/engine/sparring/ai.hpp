// ai.hpp —— 格斗对决 陪练（弱 / 中 / 强三档 + 测漏洞用的赖招 bot）。源码不发给选手，只发可执行文件。
// 同一份代码，按 Params 区分档位和风格；6 个技能都能用。
//   弱：简单规则，直接用延迟的观察，不预判，不替身。
//   中：把对手往前推演 DELAY 步预判；交战距离内对 ~10 个候选打法 × 3 种对手反应做短推演，取期望最好的；有噪声、反应慢一拍。
//   强：同上但候选更多、按对手习惯估计他的反应（期望 + 最坏情况加权）、确认命中接连招 / 大招、会替身、会躲大招。
// 赖招 bot（只用于测平衡）：放风筝、一直防御、狂投、角落连压、乱按。
#pragma once
#include "fight.hpp"

#ifndef MID_HOLD
#define MID_HOLD 2
#endif
#ifndef MID_H
#define MID_H 10
#endif
#ifndef MID_RAND
#define MID_RAND 12
#endif
namespace ai {
using namespace fight;

enum Level { WEAK = 0, MID = 1, STRONG = 2 };
enum Style { BAL = 0, AGGR = 1, DEF = 2, KITE = 10, TURTLE = 11, THROWER = 12, CORNER = 13, MASH = 14, JAB = 15 };

struct Params {
    int level = MID;
    int style = BAL;
    int skill = K_WAVE;
};

enum Plan {
    PL_WAIT, PL_GUARD, PL_FWD, PL_BACK, PL_LIGHT, PL_HEAVY, PL_UPPER, PL_THROW, PL_DASHF, PL_DASHB, PL_JUMPF, PL_JUMPB,
    PL_JUMPU, PL_SKILL, PL_SUPER, PL_DASHTHROW, PL_DASHLIGHT, PL_NAV, PL_WALKTHROW, PL_SLAM, PL_AIRH, NPL
};

struct Rng {
    u64 s = 88172645463325252ULL;
    u64 next() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    }
    int below(int n) { return (int)(next() % (u64)n); }
    bool chance(int pct) { return below(100) < pct; }
};

inline i64 dir_to(const Player& a, const Player& b) {
    const i64 d = isign(b.x - a.x);
    return d ? d : a.face;
}

// ------------------------------------------------------------------ 导航（多层平台之间追人）

struct Nav {
    const Game* g = nullptr;
    int ns = 0;
    i64 x0[64], x1[64], y[64];  // 0 = 地面，k+1 = 第 k 块平台
    void build(const Game& gm) {
        g = &gm;
        const Map& M = gm.M();
        ns = 0;
        x0[0] = 0, x1[0] = M.w, y[0] = 0;
        ns = 1;
        for (const Plat& q : M.plats) {
            if (ns >= 64) break;
            x0[ns] = q.x0, x1[ns] = q.x1, y[ns] = q.y;
            ++ns;
        }
    }
    // 一个人"所在"的落脚面：站着就是脚下，空中就是正下方第一个
    int surf(const Player& P) const {
        if (P.plat == -1) return 0;
        if (P.plat >= 0) return (int)P.plat + 1;
        int best = 0;
        for (int k = 1; k < ns; ++k)
            if (P.x >= x0[k] && P.x <= x1[k] && y[k] <= P.y + 200 && y[k] > y[best]) best = k;
        return best;
    }
    bool edge0(int a, int b) const {
        if (y[b] > y[a]) {  // 往上跳
            if (y[b] - y[a] > 5300) return false;
            return imax(x0[a], x0[b] - 1200) <= imin(x1[a], x1[b] + 1200);
        }
        if (y[b] < y[a]) return imax(x0[a] - 900, x0[b]) <= imin(x1[a] + 900, x1[b]);
        return false;
    }
    // 12-01 地图重做：平台之间隔着缺口（同高或略高 / 更低），从边缘起跳跳过去（断桥、屋顶之间）
    bool leap(int a, int b) const {
        if (a == 0 || b == 0 || a == b || edge0(a, b)) return false;
        const i64 gap = imax(x0[b] - x1[a], x0[a] - x1[b]);
        return gap > 0 && gap <= 4500 && y[b] - y[a] <= 2000 && y[a] - y[b] <= 6000;
    }
    bool edge(int a, int b) const { return edge0(a, b) || leap(a, b); }
    int next_surf(int from, int to) const {
        if (from == to) return to;
        int prev[64], q[64], h = 0, tl = 0;
        for (int k = 0; k < ns; ++k) prev[k] = -2;
        prev[from] = -1;
        q[tl++] = from;
        while (h < tl) {
            const int a = q[h++];
            if (a == to) break;
            for (int b = 0; b < ns; ++b)
                if (prev[b] == -2 && edge(a, b)) {
                    prev[b] = a;
                    q[tl++] = b;
                }
        }
        if (prev[to] == -2) return to;
        int c = to;
        while (prev[c] != from && prev[c] >= 0) c = prev[c];
        return c;
    }
    // 去 (tx, 落脚面 ts) 的一步动作
    Action go(const Player& P, i64 tx, int ts) const {
        Action a;
        const Config& cf = g->cf;
        const int s = surf(P);
        const bool gr = P.plat >= -1;
        const int n = next_surf(s, ts);
        if (n == s) {
            if (iabs(tx - P.x) > 150) a.mx = isign(tx - P.x);
            if (!gr && P.vy < 0 && !P.jumps && P.jt >= cf.jump2_gap && P.y < y[s] + 300 && false) a.my = 1;
            return a;
        }
        if (gr && P.plat >= 0 && leap(s, n)) {
            // 跳过缺口：走到靠近边缘处起跳，空中由下面"往上"一支接着往目标靠、低于目标时二段跳
            const i64 dir = x0[n] > x1[s] ? 1 : -1;
            const i64 take = dir > 0 ? x1[s] - 350 : x0[s] + 350;
            if (dir * (take - P.x) > 150) a.mx = dir;
            else a.my = 1, a.mx = dir;
            return a;
        }
        if (y[n] > y[s] || (!gr && y[n] > P.y - 400)) {
            // 要往上：先走到起跳点，起跳，空中往平台中间靠，速度慢下来时二段跳
            const i64 lo = imax(x0[s], x0[n] - 500), hi = imin(x1[s], x1[n] + 500);
            const i64 cx = iclamp(P.x, imin(lo, hi), imax(lo, hi));
            const i64 inner = iclamp(P.x, x0[n] + 500, x1[n] - 500);
            if (gr) {
                if (iabs(cx - P.x) > 300) a.mx = isign(cx - P.x);
                else {
                    a.my = 1;
                    a.mx = isign(inner - P.x);
                }
            } else {
                a.mx = isign(inner - P.x);
                if (P.y < y[n] && P.vy < 120 && !P.jumps && P.jt >= cf.jump2_gap) a.my = 1;
            }
            return a;
        }
        // 往下：在目标范围上方就落下，否则走过去（走出边缘也会掉下去）
        const i64 inner = iclamp(P.x, x0[n] + 400, x1[n] - 400);
        if (gr && P.plat >= 0 && P.x >= x0[n] + 300 && P.x <= x1[n] - 300) a.my = -1;
        else a.mx = isign(inner - P.x) ? isign(inner - P.x) : isign(tx - P.x);
        return a;
    }
};

// ------------------------------------------------------------------ 陪练

struct AI {
    Params pr;
    const GameInfo* gi = nullptr;
    int me = 0, op = 1;
    Rng rng;
    Nav nav;
    Game base;  // 只用来给导航取场地
    // 对手习惯（看到他从自由状态开始的动作）
    int cnt[8] = {0};  // 0 等 1 攻 2 防 3 投 4 跳 5 冲 6 技能 7 走近
    Player last_opp[MAXP];
    bool have_last = false;
    int plan = PL_WAIT, plan_k = 0, hold = 0;
    i64 mid_think = 0;
    int guard_left = 0;
    bool was_free = true;
    int dbg_n = 0;

    explicit AI(Params p = Params()) : pr(p) {}

    void init(const GameInfo& g) {
        gi = &g;
        cooperate=g.cf.mode==2;
        my_opening_hp=g.initial_hp(g.seat);
        me = g.seat;
        op = me<2 ? 1-me : -1;
        base = Game();
        base.cf = g.cf;
        base.map = g.map;
        nav.build(base);
        // 种子：出生点（受种子抖动影响）+ 座位 + 档位
        rng.s ^= (u64)(g.M().sx[0] * 1315423911ULL) ^ (u64)(g.M().sx[1] * 2654435761ULL) ^ (u64)(me + 1) * 97 ^
                 (u64)(pr.level * 7 + pr.style * 131 + pr.skill * 1009);
        for (int i = 0; i < 5; ++i) rng.next();
    }

    // ---------------------------------------------------------- 预判：把对手往前推 DELAY 步（自己保持现在的样子）
    Game predict(const Obs& o) {
        Game g(*gi, o);
        std::vector<Obj> mine;
        for (const Obj& w : o.objs)
            if (o.ally((int)w.owner)) mine.push_back(w);
        const Player keep = g.p[me];
        const i64 t0 = g.t;
        const i64 n = imin(gi->cf.delay, o.t);
        for (i64 s = 0; s < n && !g.over; ++s) {
            Action a[MAXP];
            for (int j = 0; j < g.n; ++j) {
                if (o.ally(j)) continue;
                const Player& Q = g.p[j];
                if (Q.st == S_IDLE && Q.plat >= -1) a[j].mx = Q.aux;
                if (Q.st == S_GUARD) a[j].act = A_GUARD;
            }
            g.step(a);
            g.p[me] = keep;
            for(int j=0;j<g.n;j++) if(o.ally(j)) g.p[j]=o.p[j];
            // 物件：自己的换回现在的，对手的留推演后的
            Obj tmp[MAXOBJ];
            int nt = 0;
            for (const Obj& w : mine)
                if (nt < MAXOBJ) tmp[nt++] = w;
            for (int k = 0; k < g.no; ++k)
                if (!o.ally((int)g.o[k].owner) && nt < MAXOBJ) tmp[nt++] = g.o[k];
            g.no = nt;
            for (int k = 0; k < nt; ++k) g.o[k] = tmp[k];
        }
        g.t = t0;
        g.over = false;
        for (int j = 0; j < g.n; ++j)  // 推演里刚倒下的人当他还活着（真实情况以后再看）
            if (g.p[j].hp <= 0 && o.alive(j)) g.p[j].hp = 1, g.p[j].st = S_IDLE;
        return g;
    }

    // ---------------------------------------------------------- 观察对手习惯
    void learn(const Obs& o) {
        const Player& P = o.me();
        for (int j = 0; j < o.n; ++j) {
            if (o.ally(j)) continue;
            learn_one(o, P, o.p[j], last_opp[j]);
            last_opp[j] = o.p[j];
        }
        have_last = true;
    }
    void learn_one(const Obs& o, const Player& P, const Player& Q, const Player& L) {
        if (have_last && Q.st != S_KO) {
            const bool was_free = L.st == S_IDLE || L.st == S_GUARD;
            const bool near = iabs(Q.x - P.x) < 2600 && iabs(Q.y - P.y) < 1200;
            if (was_free && near) {
                int c = -1;
                if (is_attack(Q.st) && !is_attack(L.st)) c = 1;
                else if (Q.st == S_GUARD && L.st != S_GUARD) c = 2;
                else if (Q.st == S_THROW && L.st != S_THROW) c = 3;
                else if (Q.plat == -2 && L.plat >= -1 && Q.vy > 0) c = 4;
                else if (Q.st == S_DASH && L.st != S_DASH) c = 5;
                else if ((Q.st == S_SKILL || Q.st == S_SUPER) && L.st != Q.st) c = 6;
                else if (Q.st == S_IDLE && L.st == S_IDLE && (o.t % 8) == 0) c = (Q.aux == dir_to(Q, P)) ? 7 : 0;
                if (c >= 0) ++cnt[c];
            }
        }
    }

    // 四人混战选目标：一对一就是对手。中、弱：最近的；强：近的、血少的、正忙着（出招 / 挨打）的优先（捡漏），不轻易换
    int choose_target(const Obs& o) const {
        if (o.n == 2) return 1 - me;
        int votes[MAXP]={};
        if(o.grouped) for(int j=0;j<o.n;j++) if(j!=me && o.ally(j) && o.alive(j)){
            const auto& m=o.inbox[j];
            if(m.target>=0 && m.target<o.n && !o.ally(m.target) && o.alive(m.target) && m.intent!=2)
                ++votes[m.target];
        }
        const Player& P = o.me();
        int b = -1;
        i64 bs = 0;
        for (int j = 0; j < o.n; ++j) {
            if (o.ally(j) || !o.alive(j)) continue;
            const Player& Q = o.p[j];
            i64 sc = iabs(Q.x - P.x) + 3 * iabs(Q.y - P.y) / 2;
            if (pr.level == STRONG) {
                sc += Q.hp * 3;
                if (hurt_or_busy(Q)) sc -= 1500;
            }
            if (j == op) sc -= 1000;
            sc-=votes[j]*1800;
            if (b < 0 || sc < bs) b = j, bs = sc;
        }
        return b < 0 ? (me == 0 ? 1 : 0) : b;
    }

    // ---------------------------------------------------------- 招式执行
    // 保持原四人验收的反打和连段选招。旧代码错用 1-s，后两席越界；
    // 默认招式表下等价于这两个固定参考点且均无反打窗口。禁止再越界读。
    const Player& tactical_ref(const Game& g,int s) const {
        if(g.cf.mode==1 && g.n==4){
            if(s<2) return g.p[1-s];
            static const Player legacy[2]={{12000,5},{0,900}};
            return legacy[s-2];
        }
        return g.p[s==me ? op : me];
    }
    bool super_useful(const Game& g, int s) const {
        const Player& P = g.p[s];
        const Player& Q = tactical_ref(g,s);
        switch (P.skill) {
            case K_BLINK: return true;
            case K_WAVE: return iabs(Q.y - P.y) < 1200;
            case K_RUSH: return iabs(Q.y - P.y) < 1200 && iabs(Q.x - P.x) < 9000;
            case K_CHAIN: return iabs(Q.y - P.y) < 1000 && iabs(Q.x - P.x) < 11000;
            case K_MINE: return iabs(Q.y - P.y) < 1500 && iabs(Q.x - P.x) < 9000;
            default: return false;
        }
    }
    // 打中以后接下去（连段、取消大招 / 技能、挑飞后跳追）
    bool combo_follow(const Game& g, int s, Action& a, bool allow_super) const {
        const Player& P = g.p[s];
        if (!g.can_cancel(P)) return false;
        if (P.hit == 1) {
            const bool sup = allow_super && P.en >= 3 * g.cf.en_bar && super_useful(g, s) && P.skill != K_COUNTER;
            switch (P.st) {
                case S_L1: a.act = A_LIGHT; return true;
                case S_L2:
                    if (sup) a.act = A_SUPER;
                    else a.act = A_LIGHT;
                    return true;
                case S_HEAVY:
                    if (sup) {
                        a.act = A_SUPER;
                        return true;
                    }
                    return false;
                case S_UPPER:
                    if (P.f > g.mv(M_UPPER).s + g.mv(M_UPPER).a) {
                        a.my = 1;
                        return true;
                    }
                    return false;
                case S_AIRL: a.act = A_HEAVY; return true;
                default: return false;
            }
        }
        return false;
    }
    void air_attack(const Game& g, int s, const Player& Q, Action& a, int pref) const {
        const Player& P = g.p[s];
        if (P.st != S_IDLE || P.plat != -2) return;
        const i64 dx = iabs(Q.x - P.x), dy = Q.y - P.y;
        if (dy < -900 && dx < 800) {
            a.act = A_HEAVY;
            a.my = -1;
        } else if (dx < 1150 && dy > -1700 && dy < 1300) {
            a.act = (pref == 1 || dx > 950) ? A_HEAVY : A_LIGHT;
            a.my = 0;
        }
    }

    // 看到对手（延迟的样子）在出招、而且够得着我：防；看到他从上面跳下来：挑飞（只用于等待 / 走动类打法和出招以后）
    // 对手在收招（出招判定已过 / 投空 / 技能收招）
    static bool punishable(const Game& g, const Player& T) {
        const int mk = attack_move(T.st);
        if (mk >= 0 && T.st != S_SLAM) return T.f > g.mv(mk).s + g.mv(mk).a;
        if (T.st == S_THROW) return T.f > g.mv(M_THROW).s + 1;
        if (T.st == S_SKILL || T.st == S_SUPER) return T.sub == 2;
        return false;
    }
    static bool threat(const Game& g, const Player& P, const Player& Q) {
        const i64 dx = iabs(Q.x - P.x), dy = Q.y - P.y;
        if (dx > 2600 || iabs(dy) > 1800) return false;
        const int mk = attack_move(Q.st);
        if (mk >= 0) return Q.st == S_SLAM ? true : Q.f <= g.mv(mk).s + g.mv(mk).a;
        if (Q.st == S_THROW) return false;
        if (Q.st == S_SKILL && (Q.skill == K_RUSH || Q.skill == K_BLINK)) return Q.f <= g.mv(M_BLINK + Q.skill).s + 2;
        return false;
    }
    void reflex(const Game& g, int s, const Player& Q, Action& a, bool aa) const {
        const Player& P = g.p[s];
        const bool free = P.st == S_IDLE || P.st == S_GUARD;
        if (!free || P.plat < -1) return;
        // 刚防住 / 对手出招落空：知道他还在收招，反打（自己刚挨过防，所以知道他的出招时机，用真实状态）
        const Player& T = tactical_ref(g,s);
        if (punishable(g, T)) {
            const i64 left = frames_left(T), dx = iabs(T.x - P.x);
            if ((is_attack(T.st) || T.st == S_THROW || T.st == S_SKILL || T.st == S_SUPER) && left >= 5 && dx < 1250 &&
                iabs(T.y - P.y) < 400 && T.plat >= -1) {
                a.act = (left >= 12 && aa) ? A_HEAVY : A_LIGHT;
                a.mx = 0;
                a.my = 0;
                return;
            }
        }
        if (threat(g, P, Q)) {
            a.act = A_GUARD;
            a.mx = 0;
            a.my = 0;
            return;
        }
        if (aa && Q.plat == -2 && Q.vy <= 120 && Q.y - P.y > 500 && Q.y - P.y < 3000 && iabs(Q.x - P.x) < 1500) {
            a.act = A_HEAVY;
            a.my = 1;
            a.mx = 0;
        }
    }

    // Q = s 看到的对手（推演里也按 DELAY 步以前的样子），只用它做判断
    // pl 加上 NOCOMBO：打中了也不接连段（对手假设里默认这样，另有一个"会接"的假设）
    static constexpr int NOCOMBO = 0x100;
    Action plan_act(const Game& g, int s, int pl, int k, const Player& Q) const {
        const Player& P = g.p[s];
        Action a;
        const i64 d = dir_to(P, Q);
        a.face = d;
        const i64 dx = iabs(Q.x - P.x);
        const bool nocombo = (pl & NOCOMBO) != 0;
        pl &= 0xff;
        if (!nocombo && combo_follow(g, s, a, true)) return a;
        const bool free = P.st == S_IDLE || P.st == S_GUARD;
        const bool aa = pr.level == STRONG;
        switch (pl) {
            case PL_WAIT: reflex(g, s, Q, a, aa); break;
            case PL_GUARD: a.act = A_GUARD; break;
            case PL_FWD:
                a.mx = d;
                reflex(g, s, Q, a, aa);
                break;
            case PL_BACK:
                a.mx = -d;
                reflex(g, s, Q, a, aa);
                break;
            case PL_LIGHT:
                if (k == 0) a.act = A_LIGHT;
                else reflex(g, s, Q, a, aa);
                break;
            case PL_HEAVY:
                if (k == 0) a.act = A_HEAVY;
                else reflex(g, s, Q, a, aa);
                break;
            case PL_AIRH:
                if (k == 0) a.act = A_HEAVY;
                break;
            case PL_SLAM:
                if (k == 0) a.act = A_HEAVY, a.my = -1;
                break;
            case PL_UPPER:
                if (k == 0) a.act = A_HEAVY, a.my = 1;
                else reflex(g, s, Q, a, aa);
                break;
            case PL_THROW:
                if (k == 0) a.act = A_THROW;
                else reflex(g, s, Q, a, aa);
                break;
            case PL_WALKTHROW:
                if (free && dx <= 1000) a.act = A_THROW;
                else a.mx = d;
                break;
            case PL_DASHF:
                if (k == 0) a.act = A_DASH, a.mx = d;
                else reflex(g, s, Q, a, aa);
                break;
            case PL_DASHB:
                if (k == 0) a.act = A_DASH, a.mx = -d;
                else reflex(g, s, Q, a, aa);
                break;
            case PL_DASHTHROW:
                if (k == 0) a.act = A_DASH, a.mx = d;
                else if (free && dx <= 1050) a.act = A_THROW;
                else if (free) a.mx = d;
                break;
            case PL_DASHLIGHT:
                if (k == 0) a.act = A_DASH, a.mx = d;
                else if (free && dx <= 1000) a.act = A_LIGHT;
                else if (free) a.mx = d;
                break;
            case PL_JUMPF:
                if (k == 0) a.my = 1, a.mx = d;
                else {
                    a.mx = dx > 300 ? d : 0;
                    air_attack(g, s, Q, a, 0);
                }
                break;
            case PL_JUMPB:
                if (k == 0) a.my = 1, a.mx = -d;
                else a.mx = -d;
                break;
            case PL_JUMPU:
                if (k == 0) a.my = 1;
                else air_attack(g, s, Q, a, 0);
                break;
            case PL_SKILL:
                if (k == 0) a.act = A_SKILL;
                else if (free) {
                    if ((P.skill == K_BLINK || P.skill == K_CHAIN) && dx < 1100 && iabs(Q.y - P.y) < 400) a.act = A_LIGHT;
                    else reflex(g, s, Q, a, aa);
                }
                break;
            case PL_SUPER:
                if (k == 0) a.act = A_SUPER;
                else reflex(g, s, Q, a, aa);
                break;
            case PL_NAV: {
                Action n = nav.go(P, Q.x, nav.surf(Q));
                n.face = d;
                return n;
            }
        }
        return a;
    }

    // ---------------------------------------------------------- 评估
    double eval(const Game& g0, const Game& g1) const {
        const Player& P0 = g0.p[me];
        const Player& Q0 = g0.p[op];
        const Player& P = g1.p[me];
        const Player& Q = g1.p[op];
        double s = (double)(Q0.hp - Q.hp) - 1.1 * (double)(P0.hp - P.hp);
        if (g1.over) {
            if ((g1.cf.mode==2 ? g1.winner_team : g1.winner) == team(g1.cf,me)) s += 3000;
            else if ((g1.cf.mode==2 ? g1.winner_team : g1.winner) == team(g1.cf,op)) s -= 3000;
        }
        if (g1.n > 2) {
            if (Q.hp <= 0 && Q0.hp > 0) s += 300;
            if (P.hp <= 0) s -= 2000;
            for (int j = 0; j < g1.n; ++j)
                if (j != me && j != op && team(g1.cf,j)!=team(g1.cf,me) && g1.alive(j) && iabs(g1.p[j].x - P.x) < 2500 && iabs(g1.p[j].y - P.y) < 1500) s -= 12;
        }
        auto bad = [](const Player& X) {
            switch (X.st) {
                case S_HIT: case S_AIRHIT: case S_LOCKED: case S_PULLED: case S_THROWN: return 40;
                case S_BREAK: return 80;
                case S_DOWN: return 25;
                default: return 0;
            }
        };
        s += bad(Q) - bad(P);
        // 能量：用掉的能量算成本
        // 快攒满时花能量更心疼（留着放大招）
        const double ew = 0.05;
        s += ew * (double)(P.en - P0.en) - 0.03 * (double)(Q.en - Q0.en);
        s += 0.03 * (double)(Q0.gd - Q.gd) - 0.03 * (double)(P0.gd - P.gd);
        const i64 dx = iabs(Q.x - P.x);
        // 自己还在收招、对手已经能动而且很近：危险
        if (!can_act(P) && can_act(Q) && dx < 1600 && !hurt_state(P.st)) s -= 25;
        // 距离偏好
        i64 pref = 1200;
        if (pr.skill == K_WAVE || pr.skill == K_MINE) pref = 2500;
        if (pr.style == DEF) pref += 800;
        if (pr.style == AGGR) pref = 900;
        s -= 0.004 * (double)iabs(dx - pref);
        // 角落：被逼到墙边不好
        const i64 W = g1.M().w;
        const i64 wall = imin(P.x, W - P.x);
        if (wall < 1500 && dx < 2500) s -= 8;
        return s;
    }

    // ---------------------------------------------------------- 推演
    // 思路：我看到的对手是 D 步以前的样子，这 D 步里他做了什么我不知道。所以从 D 步以前的局面出发，
    // 自己这 D 步按真实做过的动作重放，对手按若干"假设"各走一遍，得到若干个"现在"的分支；
    // 和我真实的现状对不上的分支（比如假设他没出手，可我已经挨打了）几乎不算。然后在每个分支上试我的每个打法。
    struct Hyp {
        int pl, off;  // 对手的打法、从这 D 步里的第几步开始
        double w;
    };
    struct Branch {
        Game g;
        Player ring[16][MAXP];
        Player old[MAXP];  // 起点（D 步以前）
        int k = 0;
        int started = -1;  // 对手的打法从第几步真正开始（他能动的第一步）
        Hyp h{};
        double w = 0;
    };
    // 自己的历史（每步开始时的自己、自己的物件、自己给出的动作）
    Player my_hist[32];
    std::vector<Obj> my_objs[32];
    Action my_act[32];

    // 对手按假设出招：从第 off 步起，等到他能动的第一步才按下去（还在收招 / 挨打时按了也没用）
    Action opp_plan(const Game& g, Branch& b, int k, const Player& seen) const {
        if (b.started < 0) {
            const Player& Q = g.p[op];
            const bool can = Q.st == S_IDLE || Q.st == S_GUARD;
            if (k >= b.h.off && can) b.started = k;
            else return opp_wait(g, b, k, seen);
        }
        return plan_act(g, op, b.h.pl, k - b.started, seen);
    }
    Action opp_wait(const Game& g, const Branch& b, int k, const Player& seen) const {
        return plan_act(g, op, PL_WAIT | ((b.h.pl & NOCOMBO) ? NOCOMBO : 0), k, seen);
    }
    static const Player& seen_at(const Branch& b, int k, int who, int D) {
        return k >= D ? b.ring[(k - D) & 15][who] : b.old[who];
    }

    Player allies[32][MAXP];
    void build_branches(const Obs& o, std::vector<Branch>& br) {
        const int D = (int)imin(gi->cf.delay, 15);
        const int Dp = (int)imin((i64)D, o.t);
        Game g0(*gi, o);
        for(int j=0;j<g0.n;j++) if(o.ally(j)) g0.p[j]=allies[(o.t-Dp)&31][j];
        {
            Obj tmp[MAXOBJ];
            int nt = 0;
            for (const Obj& w : my_objs[(o.t - Dp) & 31])
                if (nt < MAXOBJ) tmp[nt++] = w;
            for (const Obj& w : o.objs)
                if (!o.ally((int)w.owner) && nt < MAXOBJ) tmp[nt++] = w;
            g0.no = nt;
            for (int k = 0; k < nt; ++k) g0.o[k] = tmp[k];
        }
        g0.t = o.t - Dp;
        std::vector<Hyp> hs;
        hyps(g0, hs);
        br.clear();
        br.reserve(hs.size());
        double wsum = 0;
        for (const Hyp& h : hs) {
            Branch b;
            b.g = g0;
            b.g.record = false;
            for (int j = 0; j < g0.n; ++j) b.old[j] = g0.p[j];
            b.h = h;
            for (int k = 0; k < Dp; ++k) {
                for (int j = 0; j < g0.n; ++j) b.ring[k & 15][j] = b.g.p[j];
                Action a[MAXP];  // 不是目标的其他对手：不按新键（继续现在的状态）
                a[me] = my_act[(o.t - Dp + k) & 31];
                a[op] = b.g.over ? Action() : opp_plan(b.g, b, k, seen_at(b, k, me, D));
                b.g.step(a);
            }
            const Player& sim = b.g.p[me];
            const Player& real = o.me();
            const bool ok = sim.st == real.st && sim.hp == real.hp && iabs(sim.x - real.x) < 400 && iabs(sim.y - real.y) < 400;
            b.w = h.w * (ok ? 1.0 : 0.03);
            // 自己换成真实的现状
            for(int j=0;j<g0.n;j++) if(o.ally(j)) b.g.p[j]=o.p[j];
            {
                Obj tmp[MAXOBJ];
                int nt = 0;
                for (const Obj& w : o.objs)
                    if (o.ally((int)w.owner) && nt < MAXOBJ) tmp[nt++] = w;
                for (int k = 0; k < b.g.no; ++k)
                    if (!o.ally((int)b.g.o[k].owner) && nt < MAXOBJ) tmp[nt++] = b.g.o[k];
                b.g.no = nt;
                for (int k = 0; k < nt; ++k) b.g.o[k] = tmp[k];
            }
            b.g.over = false;
            b.g.t = o.t;
            for (int j = 0; j < b.g.n; ++j)
                if (j != me && o.alive(j) && (b.g.p[j].hp <= 0 || b.g.p[j].st == S_KO)) b.g.p[j].hp = 1, b.g.p[j].st = S_IDLE;
            b.k = Dp;
            wsum += b.w;
            br.push_back(b);
        }
        // 所有假设都和现状对不上（对手做了没想到的事）：补一个"按现在推算的样子、之后不出手"的分支
        double good = 0;
        for (auto& b : br) good += b.w >= 0.5 * b.h.w ? b.w : 0;
        if (good <= 0) {
            Branch b;
            b.g = predict(o);
            b.g.record = false;
            for (int j = 0; j < g0.n; ++j) b.old[j] = g0.p[j];
            for (int k = 0; k < 16; ++k)
                for (int j = 0; j < g0.n; ++j) b.ring[k][j] = g0.p[j];
            b.h = {PL_WAIT | NOCOMBO, 0, 1.0};
            b.k = Dp;
            b.w = wsum * 3;
            wsum += b.w;
            br.push_back(b);
        }
        for (auto& b : br) b.w /= wsum;
        // 太不可能的分支丢掉（省时间）
        std::vector<Branch> keep;
        for (auto& b : br)
            if (b.w >= 0.01) keep.push_back(b);
        if (!keep.empty()) br.swap(keep);
    }

    double rollout(const Branch& b0, int mp, int H) const {
        Branch b = b0;
        Game& g = b.g;
        const int D = (int)imin(gi->cf.delay, 15);
        for (int j = 0; j < H && !g.over; ++j) {
            const int k = b.k + j;
            for (int q = 0; q < g.n; ++q) b.ring[k & 15][q] = g.p[q];
            Action a[MAXP];
            a[me] = plan_act(g, me, mp, j, seen_at(b, k, op, D));
            a[op] = opp_plan(g, b, k, seen_at(b, k, me, D));
            g.step(a);
        }
        return eval(b0.g, g);
    }

    // ---------------------------------------------------------- 决策
    bool engaged(const Player& P, const Player& Q) const { return iabs(Q.x - P.x) < 5200 && iabs(Q.y - P.y) < 2600; }

    void candidates(const Game& g, std::vector<int>& c) const {
        const Player& P = g.p[me];
        const Player& Q = g.p[op];
        const i64 dx = iabs(Q.x - P.x), dy = Q.y - P.y;
        const bool gr = P.plat >= -1;
        const bool strong = pr.level == STRONG;
        c.clear();
        const bool skill_ok = P.en >= g.cf.en_bar && P.scd == 0 && (gr || g.skill_air_ok((int)P.skill, false));
        const bool super_ok = P.en >= 3 * g.cf.en_bar && (gr || g.skill_air_ok((int)P.skill, true));
        if (gr) {
            c.insert(c.end(), {PL_WAIT, PL_GUARD, PL_FWD, PL_BACK, PL_JUMPF, PL_JUMPU});
            if (P.dcd == 0) c.insert(c.end(), {PL_DASHF, PL_DASHB});
            if (strong) c.push_back(PL_JUMPB);
            if (dx < 1700 && iabs(dy) < 600) c.insert(c.end(), {PL_LIGHT, PL_HEAVY, PL_THROW});
            if (dx < 1800 && (dy > 150 || Q.plat == -2 || Q.st == S_JUMPSQ)) c.push_back(PL_UPPER);
            if (strong && dx < 4200 && P.dcd == 0 && iabs(dy) < 600) c.insert(c.end(), {PL_DASHTHROW, PL_DASHLIGHT});
            if (dx < 2600 && dx >= 1300 && iabs(dy) < 600) c.push_back(PL_WALKTHROW);
            if (iabs(dy) > 1200) c.push_back(PL_NAV);
        } else {
            c.insert(c.end(), {PL_WAIT, PL_FWD, PL_BACK});
            if (!P.jumps && P.jt >= g.cf.jump2_gap) c.push_back(PL_JUMPU);
            if (dx < 1600) c.insert(c.end(), {PL_LIGHT, PL_AIRH});
            if (dx < 1000 && dy < -600) c.push_back(PL_SLAM);
        }
        if (skill_ok) c.push_back(PL_SKILL);
        if (super_ok) c.push_back(PL_SUPER);
    }

    // 对手这 D 步里可能做了什么（g = D 步以前的局面）
    void hyps(const Game& g, std::vector<Hyp>& h) const {
        hyps_raw(g, h);
        const Player& Q = g.p[op];
        double ws = 0;
        for (auto& x : h) x.pl |= NOCOMBO, ws += x.w;
        // 他这一招已经打中：再加一个"接连段"的假设
        if (Q.hit == 1 && g.can_cancel(Q)) h.push_back({PL_WAIT, 0, ws * 0.5});
    }
    void hyps_raw(const Game& g, std::vector<Hyp>& h) const {
        const Player& Q = g.p[op];
        const Player& P = g.p[me];
        h.clear();
        const bool air = Q.plat == -2;
        const i64 dx = iabs(Q.x - P.x);
        if (pr.level != STRONG) {
            // 中：四种假设，按看到的对手习惯粗略加权
            const double c0 = cnt[0] + cnt[7] + 4, c1 = cnt[1] + 4, c2 = cnt[2] + 3, c3 = cnt[3] + 2, t = c0 + c1 + c2 + c3;
            h.push_back({PL_WAIT, 0, c0 / t});
            h.push_back({air ? PL_HEAVY : PL_LIGHT, 0, c1 / t});
            h.push_back({PL_GUARD, 0, c2 / t});
            h.push_back({air ? PL_SLAM : PL_THROW, air ? 2 : 0, c3 / t});
            return;
        }
        // 强：按对手习惯
        double prior[8] = {3, 4, 3, 1.5, 1, 1, 1, 2};
        double tot = 0, p[8];
        for (int k = 0; k < 8; ++k) {
            p[k] = cnt[k] + prior[k];
            tot += p[k];
        }
        auto add = [&](int pl, double x, int off) { h.push_back({pl, off, x / tot}); };
        add(PL_WAIT, p[0], 0);
        add(PL_GUARD, p[2], 0);
        add(PL_FWD, p[7] * 0.7, 0);
        if (air) {
            add(PL_LIGHT, p[1] * 0.3, 0);
            add(PL_LIGHT, p[1] * 0.2, 3);
            add(PL_HEAVY, p[1] * 0.2, 1);
            add(PL_SLAM, p[1] * 0.3, 0);
            add(PL_SLAM, p[1] * 0.3, 3);
        } else {
            add(PL_LIGHT, p[1] * 0.4, 0);
            add(PL_LIGHT, p[1] * 0.3, 3);
            add(PL_HEAVY, p[1] * 0.3, 0);
            add(PL_THROW, (p[3] + p[7] * 0.3) * 0.5, 0);
            add(PL_THROW, (p[3] + p[7] * 0.3) * 0.5, 3);
            add(PL_JUMPF, p[4], 0);
            if (Q.dcd == 0) {
                add(PL_DASHB, p[5] * 0.3, 0);
                add(PL_DASHTHROW, p[5] * 0.35, 0);
                add(PL_DASHLIGHT, p[5] * 0.35, 0);
            }
            if (dx < 2600) add(PL_UPPER, 0.6 + 0.4 * p[4], 2);
        }
        if (Q.en >= g.cf.en_bar && Q.scd <= 6) add(PL_SKILL, p[6], 0);
        if (Q.en >= 3 * g.cf.en_bar) add(PL_SUPER, 1.0, 0);
    }

    int choose(const Obs& o, const Game& gp) {
        std::vector<Branch> br;
        build_branches(o, br);
        std::vector<int> c;
        candidates(gp, c);
        const int H = pr.level == STRONG ? 20 : MID_H;
        const double lam = pr.level == STRONG ? (pr.style == DEF ? 0.5 : 0.3) : 0.15;
        double best = -1e18;
        std::vector<double> val(c.size());
        for (size_t i = 0; i < c.size(); ++i) {
            double ev = 0, mn = 1e18;
            for (const Branch& b : br) {
                const double v = rollout(b, c[i], H);
                ev += b.w * v;
                if (b.w >= 0.05 && v < mn) mn = v;
            }
            if (mn > 1e17) mn = ev;
            val[i] = (1 - lam) * ev + lam * mn + skill_bonus(gp, c[i]);
            if (val[i] > best) best = val[i];
        }
#ifdef AI_DEBUG
        if (me == AI_DEBUG_SEAT && dbg_n < 4000) {
            ++dbg_n;
            const Player& P = gp.p[me];
            const Player& Q = gp.p[op];
            std::fprintf(stderr, "t%lld dx%lld dy%lld Pst%lld Qst%lld f%lld br%d:", gp.t, Q.x - P.x, Q.y - P.y, P.st, Q.st, Q.f, (int)br.size());
            static const char* NM[] = {"wait","guard","fwd","back","light","heavy","upper","throw","dashf","dashb","jumpf","jumpb","jumpu","skill","super","dthrow","dlight","nav","wthrow","slam","airh"};
            for (size_t i = 0; i < c.size(); ++i) std::fprintf(stderr, " %s=%.0f", NM[c[i]], val[i]);
            std::fputc(10, stderr);
            for (const Branch& bb : br) {
                std::fprintf(stderr, "   br pl=%s off=%d w=%.2f started=%d opp st=%lld f=%lld x=%lld me st=%lld x=%lld:", NM[bb.h.pl], bb.h.off, bb.w, bb.started,
                             bb.g.p[op].st, bb.g.p[op].f, bb.g.p[op].x, bb.g.p[me].st, bb.g.p[me].x);
                for (size_t i = 0; i < c.size(); ++i) std::fprintf(stderr, " %s=%.0f", NM[c[i]], rollout(bb, c[i], H));
                std::fputc(10, stderr);
            }
        }
#endif
        // 在最好的几个里随机挑（混合策略，不让对手摸透）
        const double tau = pr.level == STRONG ? 6.0 : 15.0;
        int pick[NPL * 2], np = 0;
        for (size_t i = 0; i < c.size(); ++i)
            if (val[i] >= best - tau && np < NPL * 2) pick[np++] = c[i];
        return np ? pick[rng.below(np)] : PL_WAIT;
    }

    // 推演看不出来的长期价值（地雷要过一阵才生效；守高点）
    double skill_bonus(const Game& g, int pl) const {
        const Player& P = g.p[me];
        const Player& Q = g.p[op];
        if (pl != PL_SKILL) return 0;
        const i64 dx = iabs(Q.x - P.x);
        // 攒大招：两格以上、不到三格时不轻易放技能
        if (pr.level >= MID && P.en >= 2 * g.cf.en_bar && P.en < 3 * g.cf.en_bar) return -80;
        if (P.skill == K_MINE) {
            int mines = 0;
            for (int k = 0; k < g.no; ++k)
                if (g.o[k].kind == O_MINE && g.o[k].owner == me) ++mines;
            if (dx > 1800 && mines < 2) return 25;
        }
        return 0;
    }

    // ---------------------------------------------------------- 远距离 / 不同层：规则
    Action far_play(const Game& g, const Obs& o) {
        const Player& P = g.p[me];
        const Player& Q = g.p[op];
        Action a;
        const i64 d = dir_to(P, Q);
        a.face = d;
        const i64 dx = iabs(Q.x - P.x), dy = Q.y - P.y;
        const bool gr = P.plat >= -1;
        const bool free = P.st == S_IDLE || P.st == S_GUARD;
        if (!free) return a;
        const bool skill_ok = P.en >= g.cf.en_bar && P.scd == 0 && (gr || g.skill_air_ok((int)P.skill, false));
        const bool aligned = iabs(dy) < 700;
        const int lv = pr.level;
        // 大招远距离能用的
        if (P.en >= 3 * g.cf.en_bar && gr && !g.invul(Q) && (Q.st != S_IDLE || lv == WEAK || Q.dcd > 8)) {
            if ((P.skill == K_WAVE && aligned) || (P.skill == K_CHAIN && aligned && dx < 11000) ||
                (P.skill == K_RUSH && aligned && dx < 10000) || (P.skill == K_BLINK && hurt_or_busy(Q)) ||
                (P.skill == K_MINE && iabs(dy) < 600 && dx > 1200 && dx < 9500)) {
                if (lv == STRONG || rng.chance(lv == MID ? 30 : 10)) {
                    a.act = A_SUPER;
                    return a;
                }
            }
        }
        const bool saving = lv >= MID && P.en >= 2 * g.cf.en_bar;  // 攒大招：两格以上不在远处放技能
        if (skill_ok && !saving && rng.chance(lv == STRONG ? 60 : (lv == MID ? 25 : 6))) {
            switch (P.skill) {
                case K_WAVE:
                    if (aligned && dx > 2500) {
                        a.act = A_SKILL;
                        return a;
                    }
                    break;
                case K_RUSH:
                    if (aligned && dx > 2500 && dx < 7000 && gr && (busy_attacking(Q) || lv != STRONG || Q.st == S_IDLE)) {
                        a.act = A_SKILL;
                        return a;
                    }
                    break;
                case K_CHAIN:
                    if (iabs(dy + 0) < 900 && dx > 2000 && dx < 7800) {
                        a.act = A_SKILL;
                        return a;
                    }
                    break;
                case K_BLINK:
                    if (dx > 2500 && dx + iabs(dy) < g.mv(M_BLINK).x1 - 300 && (busy_attacking(Q) || iabs(dy) > 1500 || lv == WEAK)) {
                        a.act = A_SKILL;
                        return a;
                    }
                    break;
                case K_MINE: {
                    int mines = 0;
                    for (int k = 0; k < g.no; ++k)
                        if (g.o[k].kind == O_MINE && g.o[k].owner == me) ++mines;
                    if (mines < 2 && gr) {
                        a.act = A_SKILL;
                        return a;
                    }
                    break;
                }
                default: break;
            }
        }
        // 走近 / 追上去
        Action n = nav.go(P, Q.x, nav.surf(Q));
        n.face = d;
        // 气功波、地雷：同层且有技能可放时不必贴上去
        if ((P.skill == K_WAVE) && aligned && dx > 3500 && P.scd > 0 && pr.style != AGGR && lv >= MID) {
            n.mx = 0;
        }
        (void)o;
        return n;
    }
    static bool hurt_or_busy(const Player& Q) { return hurt_state(Q.st) || busy_attacking(Q) || Q.st == S_BREAK; }

    // 替身判断
    bool want_burst(const Player& P, const Player& Q) {
        if (!((P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd && P.en >= gi->cf.en_bar && P.combo >= 1))
            return false;
        if (pr.level == WEAK) return false;
        if (pr.level == MID) return P.combo >= 3 && rng.chance(40);
        // 强：对手攒满能接大招、或者自己快没血、或者这套连得很长才替身（替身要 1 格能量，别浪费）
        return (P.combo >= 2 && Q.en >= 3 * gi->cf.en_bar) || (P.hp <= 260 && P.combo >= 1) || P.combo >= 4 ||
               (P.st == S_PULLED && Q.en >= 3 * gi->cf.en_bar);
    }

    // ---------------------------------------------------------- 弱
    Action weak(const Obs& o) {
        const Player& P = o.me();
        const Player& Q = o.p[op];
        Game g(*gi, o);
        Action a;
        const i64 d = dir_to(P, Q);
        a.face = d;
        if (combo_follow(g, me, a, false) && rng.chance(45)) return a;
        a = Action();
        a.face = d;
        if (guard_left > 0) {
            --guard_left;
            a.act = A_GUARD;
            return a;
        }
        if (!(P.st == S_IDLE || P.st == S_GUARD)) return a;
        const i64 dx = iabs(Q.x - P.x), dy = Q.y - P.y;
        if (dx < 1100 && iabs(dy) < 500 && P.plat >= -1) {
            if (o.t % 4) return a;  // 反应慢
            const int r = rng.below(100);
            if (r < 40) a.act = A_LIGHT;
            else if (r < 55) a.act = A_HEAVY;
            else if (r < 65) a.act = A_THROW;
            else if (r < 75) {
                a.act = A_GUARD;
                guard_left = 6;
            } else if (r < 85) a.mx = -d;
            return a;
        }
        if (P.plat == -2) {
            if (dx < 1000 && iabs(dy) < 1200 && rng.chance(30)) a.act = A_LIGHT;
            a.mx = d;
            return a;
        }
        Action f = far_play(g, o);
        if (rng.chance(2) && P.plat >= -1) f.my = 1;
        return f;
    }

    // ---------------------------------------------------------- 赖招 bot
    Action cheese(const Obs& o) {
        const Player& P = o.me();
        const Player& Q = o.p[op];
        Game g = predict(o);
        Action a;
        const i64 d = dir_to(P, Q);
        a.face = d;
        const i64 dx = iabs(Q.x - P.x), dy = Q.y - P.y;
        const bool free = P.st == S_IDLE || P.st == S_GUARD;
        const bool gr = P.plat >= -1;
        switch (pr.style) {
            case TURTLE:
                a.act = A_GUARD;
                return a;
            case JAB: {  // 和 template.cpp 一样：走过去狂按轻攻击，远了放技能
                if (P.st != S_IDLE) return a;
                if (dy > 1500 && gr) a.my = 1, a.mx = d;
                else if (dy < -1500 && P.plat >= 0) a.my = -1;
                else if (dx > 1000) {
                    a.mx = d;
                    if (iabs(dy) < 600 && dx > 3000 && P.en >= gi->cf.en_bar && P.scd == 0) a.act = A_SKILL, a.mx = 0;
                } else if (gr && iabs(dy) < 500) a.act = A_LIGHT;
                return a;
            }
            case THROWER:
                if (free && gr && dx <= 1050 && iabs(dy) < 300) a.act = A_THROW;
                else if (free) {
                    Action n = nav.go(P, Q.x, nav.surf(Q));
                    n.face = d;
                    return n;
                }
                return a;
            case MASH: {
                const int r = rng.below(14);
                a.mx = rng.below(3) - 1;
                a.my = rng.below(5) == 0 ? (rng.below(2) ? 1 : -1) : 0;
                const int acts[14] = {A_LIGHT, A_LIGHT, A_LIGHT, A_HEAVY, A_HEAVY, A_THROW, A_GUARD, A_DASH, A_SKILL, A_SUPER, A_NONE, A_NONE, A_LIGHT, A_BURST};
                a.act = acts[r];
                if (dx > 2500 && a.act != A_SKILL && a.act != A_SUPER) a.mx = d, a.act = rng.below(4) ? A_NONE : a.act;
                return a;
            }
            case CORNER: {
                if (combo_follow(g, me, a, true)) return a;
                a = Action();
                a.face = d;
                if (!free) {
                    // 被挡住后接投（压制循环）
                    if (P.hit == 2 && P.st == S_L2 && g.can_cancel(P)) a.act = A_NONE;
                    if (P.hit == 2 && P.st == S_L1 && g.can_cancel(P)) a.act = A_LIGHT;
                    return a;
                }
                if (dx > 1100 || iabs(dy) > 500) {
                    if (iabs(dy) > 1200) {
                        Action n = nav.go(P, Q.x, nav.surf(Q));
                        n.face = d;
                        return n;
                    }
                    if (P.dcd == 0 && dx > 1800 && dx < 4000 && gr) a.act = A_DASH, a.mx = d;
                    else a.mx = d;
                    return a;
                }
                const int r = rng.below(10);
                if (r < 5) a.act = A_LIGHT;
                else if (r < 8) a.act = A_THROW;
                else a.act = A_HEAVY;
                return a;
            }
            case KITE: {
                if (!free) return a;
                const bool aligned = iabs(dy) < 700;
                if (P.en >= 3 * gi->cf.en_bar && aligned && gr && (P.skill == K_WAVE || dx < 8000)) {
                    a.act = A_SUPER;
                    return a;
                }
                if (P.en >= gi->cf.en_bar && P.scd == 0 && (P.skill == K_MINE || (aligned && dx > 2000))) {
                    a.act = A_SKILL;
                    return a;
                }
                // 远离：往远离对手的方向跑；被逼到墙边就跳过他 / 冲刺穿过去
                const i64 W = gi->M().w;
                const i64 away = -d;
                const i64 wall = away > 0 ? W - P.x : P.x;
                if (wall < 1800 && dx < 3500) {
                    if (P.dcd == 0 && gr) {
                        a.act = A_DASH;
                        a.mx = d;
                        return a;
                    }
                    if (gr) {
                        a.my = 1;
                        a.mx = d;
                        return a;
                    }
                    a.mx = d;
                    if (!P.jumps && P.vy < 100 && P.jt >= gi->cf.jump2_gap) a.my = 1;
                    return a;
                }
                if (dx < 6000) {
                    a.mx = away;
                    // 跳上平台拉开高度
                    if (gr && dx < 2500 && rng.chance(20)) a.my = 1;
                } else a.mx = 0;
                return a;
            }
            default: return a;
        }
    }

    // ---------------------------------------------------------- 主入口
    bool cooperate=false;
    i64 my_opening_hp=0;
    // 始终按当前血量决策。让血局用实际开局血量判断是否残血。
    void coordinate(const Obs& o,Action& a) {
        int target=op;
        if(target<0 || !o.alive(target) || o.ally(target)) return;
        const auto& P=o.me(); const auto& Q=o.p[target];
        int side=P.x<Q.x ? -1 : 1;
        a.msg={1,side,target};
        if(P.hp*4<my_opening_hp && a.act==A_DASH && a.mx==side) a.msg.intent=2;
        int ahead=0;
        for(int j=0;j<o.n;j++) if(j!=me && o.ally(j) && o.alive(j)){
            const Message& m=o.inbox[j];
            if(m.target!=target) continue;
            if(m.intent==2){a.msg.intent=4;return;}
            if(m.side!=side) return;
            i64 dx=iabs(o.p[j].x-Q.x), mine=iabs(P.x-Q.x);
            if(dx<mine || (dx==mine && j<me)) ++ahead;
        }
        if(ahead!=1 || P.st!=S_IDLE || P.plat==-2 || P.dcd>0 || iabs(P.y-Q.y)>700 ||
           iabs(P.x-Q.x)>2850 || iabs(P.x-Q.x)<1400 || a.act==A_SUPER) return;
        i64 room=side<0 ? gi->M().w-Q.x : Q.x;
        if(room-shrink_lo(gi->cf,gi->M().w,o.t)<900) return;
        a.mx=a.face=-side; a.my=0; a.act=A_DASH; a.msg={3,-side,target};
    }
    Action decide(const Obs& o) {
        for(int j=0;j<o.n;j++) if(o.ally(j)) allies[o.t&31][j]=o.p[j];
        Action a = decide_inner(o);
        if (cooperate && o.grouped && o.alive(me)) {
            if (gi->boss()==me && gi->cf.give_pct && o.me().hp*3<=my_opening_hp &&
                o.me().st==S_IDLE && o.me().plat>=-1 && a.act==0 && iabs(o.p[op].x-o.me().x)<1600)
                a.act=A_GUARD;
            coordinate(o,a);
        }
        my_hist[o.t & 31] = o.me();
        my_objs[o.t & 31].clear();
        for (const Obj& w : o.objs)
            if (o.ally((int)w.owner)) my_objs[o.t & 31].push_back(w);
        my_act[o.t & 31] = a;
        return a;
    }
    Action decide_inner(const Obs& o) {
        op = choose_target(o);
        learn(o);
        const Player& P = o.me();
        if (P.st == S_KO) return Action();
        if (pr.style >= KITE) return cheese(o);
        if (want_burst(P, o.p[op])) {
            Action a;
            a.act = A_BURST;
            a.face = 0;
            return a;
        }
        if (pr.level == WEAK) return weak(o);
        Game g = predict(o);
        const Player& Q = g.p[op];
        Action a;
        a.face = dir_to(P, Q);
        // 确认命中接连段
        if (combo_follow(g, me, a, true)) {
            if (pr.level == STRONG || rng.chance(80)) return a;
        }
        const bool free = P.st == S_IDLE || P.st == S_GUARD;
        const bool just_free = free && !was_free;
        was_free = free;
        if (!free) return a;
        // 中档：反应慢一拍（隔一步才重新想一次，其余步沿用上一个打法；刚能动的那一步总要想）
        if (pr.level == MID && hold > 0 && !just_free) {
            --hold;
            ++plan_k;
            Action r = plan_act(g, me, plan, plan_k, g.p[op]);
            return r;
        }
        if (!engaged(P, Q) || (P.plat == -2 && iabs(Q.y - P.y) > 2000)) {
            plan = PL_NAV;
            plan_k = 0;
            return far_play(g, o);
        }
        plan = choose(o, g);
        plan_k = 0;
        if (pr.level == MID) {
            hold = MID_HOLD;
            if (rng.chance(MID_RAND)) {  // 中档会犯错：随便选一个
                std::vector<int> c;
                candidates(g, c);
                plan = c[(size_t)rng.below((int)c.size())];
            }
        }
        return plan_act(g, me, plan, 0, g.p[op]);
    }
};

}  // namespace ai
