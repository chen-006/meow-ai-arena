// 格斗对决 参赛程序
#pragma GCC optimize("O3")
#include "fight.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
using namespace fight;
namespace {
// ====================================================================
// 第一部分：轻量模拟器（与 fight::Game::step 逐位等价的 int32 版本，去掉字符串、事件、vector）
// ====================================================================
typedef int32_t I;
struct FP {  // 角色；前 29 个字段和 fight::Player 同序
    I x, y, vx, vy, face, st, f, len, hp, en, gd, dcd, scd, inv, plat, combo, jumps, sub, hit, tprot, jt, dropk, dropt, kd, aux, aux2, skill, lk, tg;
    I last;  // 最后打中我的人
    I dead;  // 倒下的步数（0 = 活着）
    I killer;
};
struct FO { I kind, owner, x, y, vx, vy, age, arg; };
struct FA { signed char mx, my, act, face; };
constexpr int MXO = 48;
struct World {
    I t, n, no, over;
    FP p[6];
    FO o[MXO];
    World() {}
    World(const World& b) { cp(b); }
    World& operator=(const World& b) { cp(b); return *this; }
    inline void cp(const World& b) {
        t = b.t; n = b.n; no = b.no; over = b.over;
        std::memcpy((void*)p, (const void*)b.p, sizeof(FP) * (size_t)b.n);
        if (b.no) std::memcpy((void*)o, (const void*)b.o, sizeof(FO) * (size_t)b.no);
    }
};
struct MVT { I s, a, r, rh, rb, dmg, gd, hs, ahs, bs, kbx, kby, x0, x1, y0, y1, kd, cd, v, rng, n, gap; };
static constexpr MVT MV[NMOVE] = {
    {4, 2, 10, 0, 0, 50, 120, 14, 16, 6, 60, 0, 200, 950, 500, 1600, 0, 0, 0, 0, 0, 0},
    {4, 2, 11, 0, 0, 50, 120, 15, 16, 6, 60, 0, 200, 1000, 500, 1600, 0, 0, 0, 0, 0, 0},
    {6, 3, 14, 0, 0, 80, 200, 20, 30, 10, 300, 300, 200, 1100, 300, 1600, 1, 0, 0, 0, 0, 0},
    {10, 3, 18, 0, 0, 130, 350, 22, 30, 12, 350, 250, 200, 1300, 400, 1700, 1, 0, 0, 0, 0, 0},
    {6, 4, 20, 0, 0, 90, 200, 20, 40, 14, 60, 620, 100, 1100, 600, 2900, 1, 0, 0, 0, 0, 0},
    {3, 4, 6, 0, 0, 50, 120, 14, 16, 10, 80, 120, 100, 900, -300, 1400, 0, 0, 0, 0, 0, 0},
    {7, 3, 12, 0, 0, 100, 250, 18, 24, 14, 250, 150, 100, 1100, -300, 1500, 0, 0, 0, 0, 0, 0},
    {5, 99, 12, 0, 0, 110, 300, 20, 30, 16, 200, 250, -200, 800, -700, 800, 1, 0, 700, 0, 0, 0},
    {4, 1, 18, 0, 0, 150, 0, 0, 0, 0, 250, 300, 0, 1100, 0, 0, 1, 0, 1500, 24, 0, 0},
    {5, 1, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7000, 0, 0, 0, 80, 0, 900, 0, 0},
    {7, 1, 12, 0, 0, 110, 250, 18, 20, 12, 120, 100, 600, 0, 1000, 0, 0, 40, 480, 300, 0, 0},
    {2, 30, 14, 16, 0, 180, 0, 0, 0, 0, 300, 450, 0, 0, 0, 0, 1, 40, 0, 0, 0, 0},
    {8, 10, 14, 10, 18, 140, 300, 22, 30, 16, 350, 350, 0, 900, 300, 1700, 1, 45, 650, 0, 0, 0},
    {6, 12, 14, 2, 0, 60, 0, 18, 12, 0, 0, 0, 600, 0, 1100, 0, 0, 45, 900, 9000, 0, 0},
    {6, 1, 8, 0, 0, 140, 0, 20, 40, 0, 100, 550, 0, 0, 0, 0, 1, 40, 30, 500, 2, 0},
    {10, 24, 12, 0, 0, 55, 0, 0, 0, 0, 200, 450, 0, 0, 0, 0, 1, 0, 0, 7000, 5, 4},
    {10, 18, 16, 0, 0, 60, 0, 6, 10, 0, 40, 100, 500, 0, 200, 1700, 1, 0, 0, 0, 6, 3},
    {2, 40, 16, 20, 0, 380, 0, 0, 0, 0, 300, 500, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0},
    {8, 12, 14, 0, 0, 75, 0, 0, 0, 0, 250, 450, 0, 900, 0, 1800, 1, 0, 900, 1200, 5, 5},
    {8, 14, 16, 0, 0, 75, 0, 0, 0, 0, 250, 450, 600, 0, 1100, 0, 1, 0, 1000, 12000, 5, 5},
    {10, 18, 16, 0, 0, 80, 0, 0, 30, 0, 100, 600, 1500, 700, 0, 2200, 1, 0, 0, 1500, 6, 3}};
constexpr I cHW = 350, cBH = 1800, cWALK = 200, cBACK = 150, cAIRV = 190, cAIRA = 40, cGRAV = 30, cFALL = 600, cJV = 440, cJ2V = 380, cJ2G = 4,
            cJPRE = 3, cJLAND = 3, cDROPT = 8, cFRIC = 30, cLANDT = 4, cDASHV = 420, cDASHT = 8, cDASHI = 4, cDASHCD = 36, cGMAX = 1000, cGREG = 6,
            cCHIP = 15, cBREAK = 50, cBAR = 1000, cEMAX = 3000, cETICK = 6, cEBLK = 40, cCMAX = 6, cSSTEP = 15, cSMIN = 40, cSUPMIN = 60,
            cDOWN = 20, cGETUP = 8, cTPROT = 10, cJUG = 40, cBDIST = 2500, cBT = 6, cBINV = 14;
static inline I ab(I v) { return v < 0 ? -v : v; }
static inline I sg(I v) { return (v > 0) - (v < 0); }
static inline I mn(I a, I b) { return a < b ? a : b; }
static inline I mx_(I a, I b) { return a > b ? a : b; }
static inline I cl(I v, I lo, I hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline I rdv(I a, I b) { return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b); }
static inline bool gnd(const FP& P) { return P.plat >= -1; }
static inline int amove(I st) { return (st >= S_L1 && st <= S_SLAM) ? (int)(st - S_L1) : -1; }  // M_L1.. 和 S_L1.. 同序
static inline bool hurtst(I st) { return st == S_HIT || st == S_AIRHIT || st == S_PULLED || st == S_LOCKED || st == S_THROWN; }

struct Sim {
    struct PL { I x0, x1, y; } pl[128];
    int np = 0;
    I MW = 0, MH = 0;
    I slo[2400];
    int n = 2, mode = 0;
    int tm[6] = {0, 1, 2, 3, 4, 5};
    bool ff = false;
    struct H { I att, vic, m, dmg, src, kind; } h[400];
    int nh = 0;
    I lo = 0, hi = 0;  // 当前步的墙

    void setup(const GameInfo& gi) {
        const Map& M = gi.M();
        np = 0;
        for (auto& q : M.plats) if (np < 128) pl[np++] = {(I)q.x0, (I)q.x1, (I)q.y};
        MW = (I)M.w; MH = (I)M.h;
        for (int t = 0; t < 2400; ++t) slo[t] = (I)shrink_lo(gi.cf, M.w, t);
        n = gi.n; mode = (int)gi.cf.mode;
        ff = mode == 2;
        for (int i = 0; i < 6; ++i) tm[i] = i;
        for (int i = 0; i < n; ++i) tm[i] = gi.team_of(i);
    }
    inline bool alive(const World& w, int j) const { return j >= 0 && j < w.n && w.p[j].st != S_KO && w.p[j].hp > 0; }
    int nearest(const World& w, int i) const {
        int b = -1; I bd = 0;
        for (int j = 0; j < w.n; ++j)
            if (j != i && tm[i] != tm[j] && alive(w, j)) {
                const I d = ab(w.p[j].x - w.p[i].x) + ab(w.p[j].y - w.p[i].y);
                if (b < 0 || d < bd) b = j, bd = d;
            }
        return b;
    }
    static inline bool invul(const FP& P) {
        if (P.inv > 0) return true;
        switch (P.st) {
            case S_DOWN: case S_GETUP: case S_THROWN: case S_THROWING: case S_COUNTER: case S_BURST: case S_KO: case S_LOCKED: return true;
            case S_DASH: return P.f <= cDASHI;
            case S_SUPER: return P.f <= MV[M_XBLINK + P.skill].s || P.sub == 3;
            case S_SKILL: return P.skill == K_BLINK && P.f <= MV[M_BLINK].s;
            default: return false;
        }
    }
    static inline bool ghost(const FP& P) {
        if (P.st == S_DASH && P.f <= cDASHI) return true;
        if (P.st == S_SKILL && P.skill == K_BLINK && P.f <= MV[M_BLINK].s) return true;
        if (P.st == S_SUPER && (P.skill == K_BLINK || P.skill == K_RUSH) && P.sub >= 1) return true;
        return P.st == S_BURST || P.st == S_THROWN || P.st == S_THROWING || P.st == S_LOCKED || P.st == S_PULLED || P.st == S_KO || P.st == S_DOWN;
    }
    static inline int stance(const FP& P) {
        if (P.skill != K_COUNTER) return 0;
        if (P.st == S_SKILL) { if (P.f > 2 && P.f <= 32) return 1; }
        if (P.st == S_SUPER) { if (P.f > 2 && P.f <= 42) return 2; }
        return 0;
    }
    static inline bool guarding(const FP& P) { return (P.st == S_GUARD || P.st == S_GSTUN) && gnd(P); }
    inline I surf(I x, I y) const {
        I best = 0;
        for (int k = 0; k < np; ++k) if (x >= pl[k].x0 && x <= pl[k].x1 && pl[k].y <= y && pl[k].y > best) best = pl[k].y;
        return best;
    }
    inline bool vict(const World& w, int i, int j) const { return j != i && alive(w, j) && (ff || tm[i] != tm[j]) && !invul(w.p[j]); }
    static inline void enter(FP& P, I st, I len, bool now) {
        P.st = st; P.f = now ? 1 : 0; P.len = len; P.sub = 0; P.hit = 0; P.aux = 0; P.aux2 = 0; P.lk = -1; P.tg = -1;
    }
    static inline void addo(World& w, const FO& x) { if (w.no < MXO) w.o[w.no++] = x; }
    static inline void delo(World& w, int k) { for (int i = k; i + 1 < w.no; ++i) w.o[i] = w.o[i + 1]; --w.no; }
    static inline bool cancancel(const FP& P) { const int m = amove(P.st); return m >= 0 && P.hit && P.f > MV[m].s; }
    static inline bool airok(I sk, bool sup) { return sup ? (sk == K_BLINK || sk == K_CHAIN) : (sk == K_BLINK || sk == K_WAVE || sk == K_CHAIN || sk == K_MINE); }
    inline I xlo() const { return lo + cHW; }
    inline I xhi() const { return hi - cHW; }

    void burst(World& w, int i) {
        FP& P = w.p[i];
        const int qi = alive(w, P.last) ? P.last : nearest(w, i);
        const FP& Q = w.p[qi < 0 ? i : qi];
        I dir = sg(P.x - Q.x);
        if (dir == 0) dir = -P.face;
        const I l = xlo(), hh = xhi();
        I nx = P.x + dir * cBDIST;
        if (nx < l || nx > hh) {
            const I c = cl(nx, l, hh);
            if (ab(c - P.x) < cBDIST / 2) nx = cl(Q.x - dir * cBDIST, l, hh); else nx = c;
        }
        P.en -= cBAR; P.x = nx; P.vx = 0; P.vy = 0; P.combo = 0; P.kd = 0; P.inv = cBINV;
        if (gnd(P)) {
            const I sy = surf(P.x, P.y);
            P.y = sy; P.plat = -1;
            if (sy > 0) for (int k = 0; k < np; ++k) if (pl[k].y == sy && P.x >= pl[k].x0 && P.x <= pl[k].x1) P.plat = k;
        }
        P.face = P.x <= Q.x ? 1 : -1;
        enter(P, S_BURST, cBT, true);
    }
    static inline void jump(FP& P, bool second) {
        P.vy = second ? cJ2V : cJV;
        if (second) P.jumps = 1; else { P.jumps = 0; P.jt = 0; }
        P.plat = -2;
    }
    static inline void startm(FP& P, bool gr, I st, int m) { enter(P, st, MV[m].s + MV[m].a + MV[m].r, true); if (gr) P.vx = 0; }

    void input(World& w, int i, FA a) {
        FP& P = w.p[i];
        if (P.st == S_KO) return;
        const I mx = a.mx, my = a.my, fc = a.face, act = a.act;
        if (P.st == S_IDLE) P.aux = mx;
        if (act == A_BURST) {
            if ((P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd && P.en >= cBAR && P.combo >= 1 && P.hp > 0) burst(w, i);
            return;
        }
        if (P.st == S_GUARD && act != A_GUARD) { enter(P, S_IDLE, 0, true); P.aux = mx; }
        const bool idle = P.st == S_IDLE, gr = gnd(P);
        if ((P.st == S_IDLE || P.st == S_GUARD) && fc) P.face = fc;
        const bool canc = cancancel(P);
        switch (act) {
            case A_GUARD:
                if (gr && idle) { enter(P, S_GUARD, 0, true); P.vx = 0; }
                break;
            case A_LIGHT:
                if (idle) { if (gr) startm(P, gr, S_L1, M_L1); else startm(P, gr, S_AIRL, M_AIRL); }
                else if (canc && P.st == S_L1) startm(P, gr, S_L2, M_L2);
                else if (canc && P.st == S_L2) startm(P, gr, S_L3, M_L3);
                break;
            case A_HEAVY:
                if (idle || (canc && (P.st == S_L1 || P.st == S_L2 || P.st == S_AIRL))) {
                    if (gr) { if (my > 0) startm(P, gr, S_UPPER, M_UPPER); else startm(P, gr, S_HEAVY, M_HEAVY); }
                    else { if (my < 0) startm(P, gr, S_SLAM, M_SLAM), P.len = 0; else startm(P, gr, S_AIRH, M_AIRH); }
                }
                break;
            case A_THROW:
                if ((idle || P.st == S_GUARD) && gr) { startm(P, gr, S_THROW, M_THROW); P.aux = mx ? mx : P.face; }
                break;
            case A_DASH:
                if ((idle || P.st == S_GUARD) && gr && P.dcd == 0) { enter(P, S_DASH, cDASHT, true); P.aux = mx ? mx : P.face; P.dcd = cDASHCD; }
                break;
            case A_SKILL:
                if ((idle || P.st == S_GUARD || canc) && P.en >= cBAR && P.scd == 0 && (gr || airok(P.skill, false))) {
                    const MVT& m = MV[M_BLINK + P.skill];
                    enter(P, S_SKILL, m.s + m.a + m.r, true);
                    if (gr) P.vx = 0;
                    P.en -= cBAR; P.scd = m.cd; P.tg = nearest(w, i);
                }
                break;
            case A_SUPER:
                if ((idle || P.st == S_GUARD || canc) && P.en >= 3 * cBAR && (gr || airok(P.skill, true))) {
                    const MVT& m = MV[M_XBLINK + P.skill];
                    enter(P, S_SUPER, m.s + m.a + m.r, true);
                    P.vx = 0; if (!gr) P.vy = 0;
                    P.en -= 3 * cBAR; P.tg = nearest(w, i);
                }
                break;
            default: break;
        }
        if (act == A_NONE || act == A_GUARD) {
            if (P.st == S_IDLE && my > 0) {
                if (gr) { enter(P, S_JUMPSQ, cJPRE, true); P.aux = mx; P.vx = 0; }
                else if (!P.jumps && P.jt >= cJ2G) jump(P, true);
            } else if (P.st == S_IDLE && my < 0 && P.plat >= 0) {
                P.dropk = P.plat; P.dropt = cDROPT; P.plat = -2; P.vy = 0; P.y -= 1;
            } else if (P.st == S_UPPER && P.hit == 1 && P.f > 10 && my > 0) {
                enter(P, S_IDLE, 0, true); jump(P, false);
            }
        }
    }
    inline I oppside(const FP& Q, I dist, I side) const {
        I nx = Q.x + side * dist;
        if (nx < xlo() || nx > xhi()) nx = Q.x - side * dist;
        return cl(nx, xlo(), xhi());
    }
    inline void push(I att, I vic, I m, I dmg, I src, I kind) { if (nh < 400) h[nh++] = {att, vic, m, dmg, src, kind}; }

    void script(World& w, int i) {
        FP& P = w.p[i];
        if (P.st == S_JUMPSQ) {
            if (P.f == P.len) { const I dir = P.aux; enter(P, S_IDLE, 0, true); P.aux = dir; jump(P, false); P.vx = dir * cAIRV; }
            return;
        }
        if (P.st != S_SKILL && P.st != S_SUPER && P.st != S_THROWING && P.st != S_PULLED) return;
        int qi = (P.st == S_PULLED) ? P.lk : (alive(w, P.tg) ? P.tg : nearest(w, i));
        if (P.st == S_THROWING) { qi = -1; for (int j = 0; j < w.n; ++j) if (w.p[j].st == S_THROWN && w.p[j].lk == i) qi = j; }
        if (qi < 0 || qi >= w.n) qi = i;
        if ((P.st == S_SKILL || P.st == S_SUPER) && P.tg < 0 && qi != i) P.tg = qi;
        FP& Q = w.p[qi];
        if (qi == i && (P.st == S_SKILL || P.st == S_SUPER)) return;
        if (P.st == S_SKILL) sskill(w, i, P, Q);
        else if (P.st == S_SUPER) ssuper(w, i, P, Q);
        else if (P.st == S_THROWING) {
            const MVT& m = MV[M_THROW];
            const I half = m.rng / 2;
            if (Q.st == S_THROWN) {
                const I fx = cl(P.x + P.aux * m.v, xlo(), xhi());
                if (P.f <= half) { Q.x = cl(P.x + P.aux * 500, xlo(), xhi()); Q.y = P.y + 300; }
                else {
                    const I k = P.f - half, nk = m.rng - half, sx = cl(P.x + P.aux * 500, xlo(), xhi());
                    Q.x = sx + rdv((fx - sx) * k, nk);
                    Q.y = P.y + 300 + rdv(4 * 1200 * k * (nk - k), nk * nk);
                }
                Q.vx = Q.vy = 0; Q.plat = -2;
            }
        } else if (P.st == S_PULLED) {
            const MVT& m = MV[M_CHAIN];
            if (P.sub == 0 && qi != i) {
                const I tx = cl(Q.x + Q.face * 1000, xlo(), xhi()), ty = Q.y, sp = m.v + 100;
                P.x += cl(tx - P.x, -sp, sp); P.y += cl(ty - P.y, -sp, sp);
                P.vx = P.vy = 0;
                if (P.x == tx && P.y == ty) {
                    P.sub = 1; P.plat = Q.plat; P.face = -Q.face; P.len = P.f + m.hs;
                    if (Q.st == S_SKILL && Q.skill == K_CHAIN) Q.len = Q.f + m.rh;
                    if (Q.st == S_SUPER && Q.skill == K_CHAIN) { Q.sub = 3; Q.aux2 = Q.f; }
                } else P.plat = -2;
            }
        }
    }
    void sskill(World& w, int i, FP& P, FP& Q) {
        const int sk = P.skill; const MVT& m = MV[M_BLINK + sk];
        if (P.sub <= 1) P.sub = P.f <= m.s ? 0 : (P.f <= m.s + m.a ? 1 : 2);
        switch (sk) {
            case K_BLINK:
                if (P.f <= m.s) P.vx = P.vy = 0;
                else if (P.f == m.s + 1) {
                    if (ab(Q.x - P.x) + ab(Q.y - P.y) > m.x1) break;
                    const I nx = oppside(Q, m.rng, -Q.face);
                    P.x = nx; P.y = Q.y; P.plat = gnd(Q) ? Q.plat : -2; P.vx = 0; P.vy = 0;
                    if (gnd(Q) && Q.plat >= 0) { const PL& q = pl[Q.plat]; if (P.x < q.x0 || P.x > q.x1) P.plat = -2; }
                    if (P.plat == -2) P.jumps = 1;
                    P.face = P.x <= Q.x ? 1 : -1;
                }
                break;
            case K_WAVE:
                if (P.f == m.s + 1) addo(w, {O_WAVE, i, cl(P.x + P.face * m.x0, lo, hi), P.y + m.y0, P.face * m.v, 0, 0, 0});
                break;
            case K_COUNTER: break;
            case K_RUSH: P.vx = (P.f > m.s && P.f <= m.s + m.a && P.hit == 0) ? P.face * m.v : 0; break;
            case K_CHAIN:
                if (P.f == m.s + 1) addo(w, {O_CHAIN, i, cl(P.x + P.face * m.x0, lo, hi), P.y + m.y0, P.face * m.v, 0, 0, 0});
                if (P.sub == 3 && Q.st != S_PULLED) { P.sub = 2; if (P.len == 0) P.len = P.f + m.r; }
                break;
            case K_MINE:
                if (P.f == m.s + 1) {
                    int cnt = 0, first = -1;
                    for (int k = 0; k < w.no; ++k) if (w.o[k].kind == O_MINE && w.o[k].owner == i) { if (first < 0) first = k; ++cnt; }
                    if (cnt >= m.n && first >= 0) delo(w, first);
                    FO q{O_MINE, i, cl(P.x + P.face * 400, lo + 200, hi - 200), P.y, 0, gnd(P) ? 0 : -1, 0, 0};
                    if (gnd(P)) { if (surf(q.x, q.y) != q.y) q.vy = -1; }
                    addo(w, q);
                }
                break;
        }
    }
    void ssuper(World& w, int i, FP& P, FP& Q) {
        const int sk = P.skill, mk = M_XBLINK + sk; const MVT& m = MV[mk];
        if (P.sub <= 1) P.sub = P.f <= m.s ? 0 : (P.f <= m.s + m.a ? 1 : 2);
        if (P.f <= m.s) { P.vx = 0; if (!gnd(P)) P.vy = 0; return; }
        const bool canlock = Q.hp > 0 && !invul(Q);
        switch (sk) {
            case K_BLINK:
                if (P.f == m.s + 1) {
                    if (canlock && ab(Q.x - P.x) <= m.rng) {
                        if (stance(Q)) { push(i, P.tg, mk, m.dmg, P.x, 3); P.sub = 2; break; }
                        enter(Q, S_LOCKED, 0, true); Q.lk = i; Q.vx = Q.vy = 0; P.sub = 3; P.aux = 0; P.aux2 = P.f;
                    } else P.sub = 2;
                }
                if (P.sub == 3) {
                    P.vx = P.vy = 0;
                    if ((P.f - P.aux2) % m.gap == 0 && P.aux < m.n) {
                        const I side = (P.aux % 2 == 0) ? -Q.face : Q.face;
                        P.x = oppside(Q, 900, side); P.y = Q.y; P.plat = -2; P.face = P.x <= Q.x ? 1 : -1; ++P.aux;
                        push(i, P.tg, mk, m.dmg, P.x, P.aux >= m.n ? 4 : 3);
                        if (P.aux >= m.n) { P.sub = 2; P.len = P.f + m.r; }
                    }
                }
                break;
            case K_WAVE:
                if (P.f == m.s + 1) addo(w, {O_BEAM, i, P.x + P.face * m.x0, P.y + (m.y0 + m.y1) / 2, P.face, 0, 0, P.face > 0 ? hi : lo});
                break;
            case K_COUNTER: break;
            case K_RUSH:
                if (P.sub == 1) {
                    P.vx = P.face * m.v;
                    if (canlock && box(P, Q, m.x0, m.x1, m.y0, m.y1)) {
                        if (stance(Q)) { push(i, P.tg, mk, m.dmg, P.x, 3); P.sub = 2; P.vx = 0; break; }
                        enter(Q, S_LOCKED, 0, true); Q.lk = i; Q.vx = Q.vy = 0; P.sub = 3; P.aux = 1; P.aux2 = P.f; P.vx = 0;
                        push(i, P.tg, mk, m.dmg, P.x, 3);
                    }
                } else if (P.sub == 3) {
                    P.vx = P.vy = 0;
                    if ((P.f - P.aux2) % m.gap == 0 && P.aux < m.n) {
                        P.x = oppside(Q, m.rng, P.x <= Q.x ? 1 : -1); P.face = P.x <= Q.x ? 1 : -1; ++P.aux;
                        push(i, P.tg, mk, m.dmg, P.x, P.aux >= m.n ? 4 : 3);
                        if (P.aux >= m.n) { P.sub = 2; P.len = P.f + m.r; }
                    }
                } else P.vx = 0;
                break;
            case K_CHAIN:
                if (P.f == m.s + 1) addo(w, {O_CHAIN, i, cl(P.x + P.face * m.x0, lo, hi), P.y + m.y0, P.face * m.v, 1, 0, 0});
                if (P.sub == 3 && (P.f - P.aux2) % m.gap == 0 && P.aux < m.n) {
                    ++P.aux; push(i, P.tg, mk, m.dmg, P.x, P.aux >= m.n ? 4 : 3);
                    if (P.aux >= m.n) { P.sub = 2; P.len = P.f + m.r; }
                }
                break;
            case K_MINE:
                if (P.f == m.s + 1) for (int k = 0; k < w.no; ++k) if (w.o[k].kind == O_MINE && w.o[k].owner == i) { w.o[k].kind = O_BOOM; w.o[k].age = 0; w.o[k].arg = 1; }
                {
                    const I k = P.f - (m.s + 1);
                    if (k >= 0 && k % m.gap == 0 && k / m.gap < m.n) {
                        FO e{O_ERUPT, i, P.x + P.face * (m.x0 + (k / m.gap) * m.rng), surf(P.x, P.y), 0, 0, 0, k / m.gap};
                        if (e.x >= lo && e.x <= hi) addo(w, e);
                    }
                }
                break;
        }
    }
    inline void land(FP& P, I k) {
        const bool wasair = P.plat == -2;
        P.plat = k; P.vy = 0; P.jumps = 0; P.jt = 0;
        if (!wasair) return;
        switch (P.st) {
            case S_AIRL: case S_AIRH: enter(P, S_LAND, cLANDT, false); P.vx = 0; break;
            case S_SLAM: enter(P, S_LAND, 12, false); P.vx = 0; break;
            case S_AIRHIT:
                if (P.kd || P.f <= P.len) { enter(P, S_DOWN, cDOWN, false); P.vx = 0; P.kd = 0; P.inv = 0; }
                else enter(P, S_IDLE, 0, false);
                break;
            case S_IDLE: enter(P, S_LAND, cJLAND, false); P.vx = 0; break;
            default: break;
        }
    }
    inline void physics(FP& P) {
        if (P.st == S_LOCKED || (P.st == S_PULLED && P.sub == 0) || P.st == S_THROWN) return;
        const bool gr = gnd(P);
        bool grav = !gr;
        switch (P.st) {
            case S_IDLE:
                if (gr) P.vx = P.aux == 0 ? 0 : P.aux * (P.aux == P.face ? cWALK : cBACK);
                else P.vx += cl(P.aux * cAIRV - P.vx, -cAIRA, cAIRA);
                break;
            case S_DASH: P.vx = P.aux * cDASHV; break;
            case S_SLAM:
                if (P.f > 5) { P.vy = -700; P.vx = P.face * 100; } else { P.vx = 0; P.vy = 0; }
                grav = false;
                break;
            case S_SKILL:
                if (P.skill == K_BLINK && P.f <= 5) grav = false;
                if (P.skill == K_RUSH) break;
                if (gr) P.vx = 0;
                break;
            case S_SUPER:
                if (P.f <= MV[M_XBLINK + P.skill].s || P.sub == 3) grav = false;
                if (P.skill == K_BLINK && P.sub >= 1 && P.sub != 2) grav = false;
                if (P.skill == K_RUSH && P.sub == 1) break;
                if (gr) P.vx = 0;
                break;
            case S_HIT: case S_GSTUN: case S_BREAK: case S_DOWN: case S_GETUP: case S_LAND: case S_GUARD: case S_THROW: case S_THROWING:
            case S_COUNTER: case S_BURST: case S_KO: case S_JUMPSQ: case S_L1: case S_L2: case S_L3: case S_HEAVY: case S_UPPER:
                if (gr) P.vx = sg(P.vx) * mx_(0, ab(P.vx) - cFRIC);
                if (P.st == S_BURST) grav = false;
                break;
            default: break;
        }
        if (grav) P.vy = mx_(P.vy - ((P.st == S_AIRHIT) ? cJUG : cGRAV), -cFALL);
        const I py = P.y;
        P.x += P.vx;
        if (!gr || P.vy != 0) P.y += P.vy;
        if (P.x < xlo()) P.x = xlo(), P.vx = mx_(P.vx, 0);
        if (P.x > xhi()) P.x = xhi(), P.vx = mn(P.vx, 0);
        if (P.y > MH - cBH) P.y = MH - cBH, P.vy = mn(P.vy, 0);
        if (P.plat >= 0) {
            const PL& q = pl[P.plat];
            if (P.x < q.x0 || P.x > q.x1) { P.plat = -2; P.vy = 0; P.jumps = 0; P.jt = 0; }
        }
        if (P.plat == -2) {
            if (P.dropt > 0) --P.dropt;
            if (P.vy <= 0) {
                I best = -1, by = -1;
                if (P.y <= 0) by = 0;
                for (int k = 0; k < np; ++k) {
                    const PL& q = pl[k];
                    if (py >= q.y && P.y <= q.y && P.x >= q.x0 && P.x <= q.x1 && q.y > by && !(k == P.dropk && P.dropt > 0)) { best = k; by = q.y; }
                }
                if (by >= 0) { P.y = by; land(P, best); }
            }
            if (P.plat == -2) ++P.jt;
        }
    }
    inline void pushpair(FP& A, FP& B) {
        const I dx = B.x - A.x, need = 2 * cHW;
        if (ab(dx) >= need || ab(A.y - B.y) >= cBH) return;
        if (ghost(A) || ghost(B)) return;
        I dir = sg(dx);
        if (dir == 0) dir = A.face == 1 ? -1 : 1;
        const I ov = need - ab(dx), ha = ov / 2, hb = ov - ha;
        A.x -= dir * ha; B.x += dir * hb;
        const I l = xlo(), hh = xhi();
        if (A.x < l || A.x > hh) { A.x = cl(A.x, l, hh); B.x = A.x + dir * need; }
        if (B.x < l || B.x > hh) { B.x = cl(B.x, l, hh); A.x = B.x - dir * need; }
        A.x = cl(A.x, l, hh); B.x = cl(B.x, l, hh);
    }
    static inline bool box(const FP& P, const FP& Q, I x0, I x1, I y0, I y1) {
        I a0 = P.x + P.face * x0, a1 = P.x + P.face * x1;
        if (a0 > a1) std::swap(a0, a1);
        return a0 <= Q.x + cHW && Q.x - cHW <= a1 && P.y + y0 <= Q.y + cBH && Q.y <= P.y + y1;
    }
    static inline bool rect(const FP& Q, I x0, I x1, I y0, I y1) {
        if (x0 > x1) std::swap(x0, x1);
        return x0 <= Q.x + cHW && Q.x - cHW <= x1 && y0 <= Q.y + cBH && Q.y <= y1;
    }
    void objects(World& w) {
        for (int k = 0; k < w.no; ++k) {
            FO& o = w.o[k];
            const int i = o.owner; FP& A = w.p[i];
            ++o.age;
            switch (o.kind) {
                case O_WAVE: {
                    const MVT& m = MV[M_WAVE];
                    o.x += o.vx;
                    if (o.x < lo || o.x > hi) { delo(w, k--); continue; }
                    bool gone = false;
                    for (int j = 0; j < w.no; ++j)
                        if (j != k && w.o[j].kind == O_WAVE && w.o[j].owner != o.owner && (ff || tm[w.o[j].owner] != tm[i]) && ab(w.o[j].x - o.x) <= 600 && ab(w.o[j].y - o.y) <= 600) {
                            const int a = mn(j, k), b = mx_(j, k);
                            delo(w, b); delo(w, a); k = a - 1; gone = true; break;
                        }
                    if (gone) continue;
                    int vj = -1; I vd = 0;
                    for (int j = 0; j < w.n; ++j)
                        if (vict(w, i, j) && rect(w.p[j], o.x - 300, o.x + 300, o.y - 300, o.y + 300)) { const I d = ab(w.p[j].x - (o.x - o.vx)); if (vj < 0 || d < vd) vj = j, vd = d; }
                    if (vj >= 0) {
                        FP& Q = w.p[vj];
                        if (stance(Q)) { o.owner = vj; o.vx = -o.vx; o.age = 0; enter(Q, S_COUNTER, 8, false); continue; }
                        push(i, vj, M_WAVE, m.dmg, o.x - o.vx, 1);
                        delo(w, k--); continue;
                    }
                    break;
                }
                case O_BEAM: {
                    const MVT& m = MV[M_XWAVE];
                    if (A.st != S_SUPER || A.skill != K_WAVE || A.sub != 1) { delo(w, k--); continue; }
                    o.x = A.x + A.face * m.x0; o.y = A.y + (m.y0 + m.y1) / 2;
                    const I tick = A.f - (m.s + 1);
                    if (tick % m.gap == 0 && tick / m.gap < m.n)
                        for (int j = 0; j < w.n; ++j) if (vict(w, i, j) && rect(w.p[j], o.x, o.arg, A.y + m.y0, A.y + m.y1)) push(i, j, M_XWAVE, m.dmg, A.x, tick / m.gap + 1 >= m.n ? 7 : 6);
                    break;
                }
                case O_CHAIN: {
                    const bool sup = o.vy == 1; const MVT& m = MV[sup ? M_XCHAIN : M_CHAIN];
                    const bool on = sup ? (A.st == S_SUPER && A.skill == K_CHAIN) : (A.st == S_SKILL && A.skill == K_CHAIN);
                    if (!on) { delo(w, k--); continue; }
                    if (o.arg == 0) {
                        o.x += o.vx; o.y = A.y + m.y0;
                        const I out = ab(o.x - A.x);
                        int vj = -1; I vd = 0;
                        for (int j = 0; j < w.n; ++j)
                            if (vict(w, i, j) && rect(w.p[j], o.x - 300, o.x + 300, o.y - 600, o.y + 600)) { const I d = ab(w.p[j].x - A.x); if (vj < 0 || d < vd) vj = j, vd = d; }
                        if (vj >= 0) {
                            FP& Q = w.p[vj];
                            if (stance(Q) == 2) { push(i, vj, sup ? M_XCHAIN : M_CHAIN, 0, A.x, 5); delo(w, k--); continue; }
                            o.arg = 1; A.tg = vj;
                            if (sup) { enter(Q, S_LOCKED, 0, false); Q.lk = i; Q.vx = Q.vy = 0; A.sub = 3; A.aux = 0; A.aux2 = A.f; A.len = 0; }
                            else { push(i, vj, M_CHAIN, m.dmg, A.x, 5); A.sub = 3; A.len = 0; }
                        } else if (out >= m.rng || o.x <= lo || o.x >= hi || A.f >= m.s + m.a) { delo(w, k--); continue; }
                    } else {
                        if (A.tg < 0 || A.tg >= w.n) { delo(w, k--); continue; }
                        FP& Q = w.p[A.tg];
                        o.x = Q.x; o.y = Q.y + 1100;
                        if (sup) {
                            const I tx = cl(A.x + A.face * 1000, xlo(), xhi()), ty = A.y;
                            if (A.sub == 3 && A.aux == 0 && (Q.x != tx || Q.y != ty)) {
                                Q.x += cl(tx - Q.x, -m.v, m.v); Q.y += cl(ty - Q.y, -m.v, m.v); Q.plat = -2;
                                if (Q.x == tx && Q.y == ty) { Q.plat = A.plat; A.aux2 = A.f; } else A.aux2 = A.f + 2;
                            }
                            if (A.sub != 3) { delo(w, k--); continue; }
                        } else if (Q.st != S_PULLED || Q.sub == 1) { delo(w, k--); continue; }
                    }
                    break;
                }
                case O_MINE: {
                    if (o.vy != 0) {
                        o.vy = mx_(o.vy - cGRAV, -cFALL);
                        const I ny = o.y + o.vy, sy = surf(o.x, o.y);
                        if (ny <= sy) { o.y = sy; o.vy = 0; } else o.y = ny;
                    }
                    o.arg = (o.age >= 30 && o.vy == 0) ? 1 : 0;
                    if (o.age > 600) { delo(w, k--); continue; }
                    if (!o.arg) break;
                    bool boom = false;
                    for (int j = 0; j < w.n; ++j) if (vict(w, i, j) && ab(w.p[j].x - o.x) <= 500 && w.p[j].y >= o.y - 100 && w.p[j].y <= o.y + 500) boom = true;
                    if (boom) {
                        for (int j = 0; j < w.n; ++j) if (vict(w, i, j) && ab(w.p[j].x - o.x) <= 500 && w.p[j].y >= o.y - 100 && w.p[j].y <= o.y + 500) push(i, j, M_MINE, 140, o.x, 2);
                        o.kind = O_BOOM; o.age = 0; o.arg = 0; continue;
                    }
                    break;
                }
                case O_BOOM:
                    if (o.age == 1 && o.arg == 1)
                        for (int j = 0; j < w.n; ++j) if (vict(w, i, j) && ab(w.p[j].x - o.x) <= 1200 && w.p[j].y >= o.y - 300 && w.p[j].y <= o.y + 1500) push(i, j, M_MINE, 140, o.x, 2);
                    if (o.age >= 8) { delo(w, k--); continue; }
                    break;
                case O_ERUPT: {
                    const MVT& m = MV[M_XMINE];
                    if (o.age == 1) for (int j = 0; j < w.n; ++j) if (vict(w, i, j) && ab(w.p[j].x - o.x) <= m.x1 && w.p[j].y >= o.y - 200 && w.p[j].y <= o.y + m.y1) push(i, j, M_XMINE, m.dmg, o.x, 2);
                    if (o.age >= 8) { delo(w, k--); continue; }
                    break;
                }
                default: break;
            }
        }
    }
    inline void melee(World& w, int i) {
        FP& P = w.p[i];
        const int mk = amove(P.st);
        if (mk >= 0) {
            const MVT& m = MV[mk];
            if (P.hit != 0 || P.f <= m.s || (P.st != S_SLAM && P.f > m.s + m.a) || !alive(w, i)) return;
            for (int j = 0; j < w.n; ++j) {
                if (j == i) continue;
                const FP& Q = w.p[j];
                if (!box(P, Q, m.x0, m.x1, m.y0, m.y1)) continue;
                const bool aa = Q.st == S_UPPER && Q.f <= 10 && P.plat == -2;
                if (!aa && vict(w, i, j)) push(i, j, mk, m.dmg, P.x, 0);
            }
        } else if (P.st == S_SKILL && P.skill == K_RUSH) {
            const MVT& m = MV[M_RUSH];
            if (P.f > m.s && P.f <= m.s + m.a && P.hit == 0 && alive(w, i))
                for (int j = 0; j < w.n; ++j) if (vict(w, i, j) && box(P, w.p[j], m.x0, m.x1, m.y0, m.y1)) push(i, j, M_RUSH, m.dmg, P.x, 0);
        } else if (P.st == S_THROW && P.f == 5 && alive(w, i)) {
            int vj = -1; I vd = 0;
            for (int j = 0; j < w.n; ++j) {
                const FP& Q = w.p[j];
                const bool reach = ab(Q.x - P.x) <= 1100 && ab(Q.y - P.y) <= 300 && gnd(P) && gnd(Q);
                if (!reach) continue;
                const bool ts = Q.st == S_IDLE || Q.st == S_GUARD || Q.st == S_LAND || Q.st == S_BREAK || Q.st == S_DASH || Q.st == S_JUMPSQ || stance(Q) != 0;
                if (ts && Q.tprot == 0 && vict(w, i, j) && (vj < 0 || ab(Q.x - P.x) < vd)) vj = j, vd = ab(Q.x - P.x);
            }
            if (vj >= 0) push(i, vj, M_THROW, 150, P.x, 8);
        }
    }
    void counterstrike(World& w, int c, int a, bool sup) {
        FP& C = w.p[c]; FP& A = w.p[a];
        const int mk = sup ? M_XCOUNTER : M_COUNTER; const MVT& m = MV[mk];
        enter(C, S_COUNTER, m.rh, false); C.vx = 0;
        C.face = C.x <= A.x ? 1 : -1;
        if (ab(A.x - C.x) > 1500 && gnd(A)) { C.x = cl(A.x - C.face * 900, xlo(), xhi()); C.y = A.y; C.plat = A.plat; }
        if (A.st == S_SUPER) A.sub = 2;
        apply(w, c, a, mk, m.dmg, C.x, sup ? 4 : 9, true);
    }
    void apply(World& w, int i, int j, int mk, I base, I src, int kind, bool forced = false) {
        FP& A = w.p[i]; FP& V = w.p[j]; const MVT& m = MV[mk];
        if (V.hp <= 0 || (!ff && tm[i] == tm[j])) return;
        const bool sup = (kind == 3 || kind == 4 || kind == 6 || kind == 7 || mk == M_XMINE || mk == M_XCOUNTER);
        if (!forced) {
            const int stn = stance(V);
            if (stn && (kind == 0 || kind == 3 || kind == 4 || (stn == 2 && (kind == 5 || kind == 8)))) {
                if (A.st == S_SUPER && A.sub == 3) { A.sub = 2; A.len = A.f + MV[M_XBLINK + A.skill].r; }
                counterstrike(w, j, i, stn == 2);
                return;
            }
        }
        if (kind == 8) {
            const I dir = A.aux;
            enter(A, S_THROWING, m.rng, false); A.aux = dir;
            enter(V, S_THROWN, m.rng, false); V.lk = i; V.last = i; V.combo = 0;
            V.hp = mx_(0, V.hp - base);
            A.en = mn(cEMAX, A.en + base); V.en = mn(cEMAX, V.en + base * 60 / 100);
            return;
        }
        const bool blockable = kind == 0 || kind == 1;
        const I side = sg(src - V.x);
        const bool front = side == 0 || side == V.face;
        if (blockable && front && guarding(V)) {
            const I chip = base * cCHIP / 100;
            V.hp = mx_(0, V.hp - chip);
            if (chip > 0) V.last = i;
            V.gd -= m.gd;
            A.en = mn(cEMAX, A.en + cEBLK / 2); V.en = mn(cEMAX, V.en + cEBLK);
            if (kind == 0) A.hit = 2;
            const I dir = sg(V.x - src) ? sg(V.x - src) : -V.face;
            if (V.gd <= 0) { V.gd = 0; enter(V, S_BREAK, cBREAK, false); V.vx = dir * 100; }
            else { enter(V, S_GSTUN, m.bs, false); V.vx = dir * (m.kbx / 2 + 40); }
            if (kind == 0 && A.st == S_SKILL && A.skill == K_RUSH) { A.hit = 2; A.len = A.f + m.rb; A.vx = 0; }
            return;
        }
        ++V.combo;
        I sc = 100 - cSSTEP * (V.combo - 1);
        sc = mx_(sc, sup ? cSUPMIN : cSMIN);
        if (sc > 100) sc = 100;
        const I dmg = rdv(base * sc, 100);
        V.hp = mx_(0, V.hp - dmg);
        V.last = i;
        if (!sup) A.en = mn(cEMAX, A.en + dmg);
        V.en = mn(cEMAX, V.en + dmg * 60 / 100);
        if (kind == 0) A.hit = 1;
        if (A.st == S_SKILL && A.skill == K_RUSH && kind == 0) { A.hit = 1; A.len = A.f + m.rh; A.vx = 0; }
        const I dir = sg(V.x - src) ? sg(V.x - src) : A.face;
        if (kind == 3 || kind == 6) {
            if (V.st != S_LOCKED) {
                if (gnd(V)) enter(V, S_HIT, m.hs ? m.hs : 8, false);
                else { enter(V, S_AIRHIT, m.ahs ? m.ahs : 10, false); V.vy = mx_(V.vy, 80); }
                V.vx = 0;
            }
            return;
        }
        if (kind == 5) { enter(V, S_PULLED, 0, false); V.lk = i; V.vx = V.vy = 0; V.plat = -2; return; }
        const bool fkd = V.combo >= cCMAX;
        const bool launch = m.kby > 0 && (m.kd || !gnd(V) || m.kby >= 400);
        if (fkd || kind == 4 || kind == 7 || (m.kd && launch) || !gnd(V) || mk == M_UPPER || mk == M_MINE || mk == M_XMINE) {
            enter(V, S_AIRHIT, m.ahs, false);
            V.vx = dir * m.kbx;
            const bool g2 = gnd(V);
            V.vy = mx_(m.kby, g2 ? 200 : 120);
            if (!g2 && m.kby == 0) V.vy = 120;
            V.plat = -2;
            V.kd = (m.kd || fkd || kind == 4 || kind == 7) ? 1 : 0;
            if (fkd) { V.kd = 1; V.inv = 90; V.vy = mx_(V.vy, 300); }
            if (mk == M_UPPER) V.kd = 1;
        } else { enter(V, S_HIT, m.hs, false); V.vx = dir * m.kbx; }
    }
    inline void tick(World& w, int i) {
        FP& P = w.p[i];
        if (P.st == S_KO) return;
        ++P.f;
        if (P.len > 0 && P.f > P.len) {
            switch (P.st) {
                case S_DOWN: enter(P, S_GETUP, cGETUP, false); P.f = 1; break;
                case S_GETUP: enter(P, S_IDLE, 0, false); P.f = 1; P.tprot = cTPROT; break;
                case S_BREAK: enter(P, S_IDLE, 0, false); P.f = 1; P.gd = cGMAX; break;
                case S_THROWN: {
                    enter(P, S_DOWN, cDOWN, false); P.f = 1;
                    const I sy = surf(P.x, P.y + 1);
                    P.y = sy; P.plat = -1;
                    if (sy > 0) for (int k = 0; k < np; ++k) if (pl[k].y == sy && P.x >= pl[k].x0 && P.x <= pl[k].x1) P.plat = k;
                    break;
                }
                case S_AIRHIT: if (P.kd) P.len = 0; else { enter(P, S_IDLE, 0, false); P.f = 1; } break;
                default: enter(P, S_IDLE, 0, false); P.f = 1; break;
            }
        }
        const int hh = P.lk;
        if (P.st == S_LOCKED) {
            if (!(hh >= 0 && hh < w.n && w.p[hh].st == S_SUPER && w.p[hh].sub == 3 && w.p[hh].tg == i)) { enter(P, S_AIRHIT, 20, false); P.f = 1; P.kd = 1; P.plat = -2; P.vy = 200; }
        } else if (P.st == S_PULLED && P.sub == 0) {
            if (!(hh >= 0 && hh < w.n && w.p[hh].st == S_SKILL && w.p[hh].skill == K_CHAIN)) { enter(P, S_IDLE, 0, false); P.f = 1; P.plat = -2; }
        }
        if (!hurtst(P.st)) P.combo = 0;
        if (P.dcd > 0) --P.dcd;
        if (P.scd > 0) --P.scd;
        if (P.inv > 0 && !(P.kd && P.st == S_AIRHIT)) --P.inv;
        if (P.tprot > 0) --P.tprot;
        if (P.st != S_GUARD && P.st != S_GSTUN && P.st != S_BREAK) P.gd = mn(cGMAX, P.gd + cGREG);
        P.en = mn(cEMAX, P.en + cETICK);
    }
    void step(World& w, const FA* a) {
        if (w.over) return;
        lo = slo[w.t]; hi = MW - lo;
        nh = 0;
        const int nn = w.n;
        for (int i = 0; i < nn; ++i) input(w, i, a[i]);
        for (int i = 0; i < nn; ++i) script(w, i);
        for (int i = 0; i < nn; ++i) physics(w.p[i]);
        for (int x = 0; x < nn; ++x) for (int y = x + 1; y < nn; ++y) pushpair(w.p[x], w.p[y]);
        for (int i = 0; i < nn; ++i) w.p[i].x = cl(w.p[i].x, xlo(), xhi());
        if (w.no) {
            for (int k = 0; k < w.no; ++k) if (w.o[k].kind == O_MINE && (w.o[k].x < lo || w.o[k].x > hi)) delo(w, k--);
            objects(w);
        }
        for (int i = 0; i < nn; ++i) melee(w, i);
        for (int k = 0; k < nh; ++k) apply(w, h[k].att, h[k].vic, h[k].m, h[k].dmg, h[k].src, h[k].kind);
        for (int i = 0; i < nn; ++i) tick(w, i);
        ++w.t;
        bool died = false;
        for (int i = 0; i < nn; ++i)
            if (w.p[i].hp <= 0 && w.p[i].st != S_KO) {
                FP& P = w.p[i];
                enter(P, S_KO, 0, true); P.dead = w.t; P.killer = (P.last >= 0 && P.last != i) ? P.last : -1; died = true;
                for (int k = 0; k < w.no; ++k) if (w.o[k].owner == i && (w.o[k].kind == O_MINE || w.o[k].kind == O_WAVE)) delo(w, k--);
            }
        if (died) {
            int t0 = -1; bool multi = false;
            for (int i = 0; i < nn; ++i) if (alive(w, i)) { if (t0 < 0) t0 = tm[i]; else if (tm[i] != t0) multi = true; }
            if (!multi) w.over = 1;
        }
        if (w.t >= 1800) w.over = 1;
    }
};
static inline void fromP(FP& a, const Player& b) {
    a.x = (I)b.x; a.y = (I)b.y; a.vx = (I)b.vx; a.vy = (I)b.vy; a.face = (I)b.face; a.st = (I)b.st; a.f = (I)b.f; a.len = (I)b.len; a.hp = (I)b.hp; a.en = (I)b.en; a.gd = (I)b.gd;
    a.dcd = (I)b.dcd; a.scd = (I)b.scd; a.inv = (I)b.inv; a.plat = (I)b.plat; a.combo = (I)b.combo; a.jumps = (I)b.jumps; a.sub = (I)b.sub; a.hit = (I)b.hit; a.tprot = (I)b.tprot;
    a.jt = (I)b.jt; a.dropk = (I)b.dropk; a.dropt = (I)b.dropt; a.kd = (I)b.kd; a.aux = (I)b.aux; a.aux2 = (I)b.aux2; a.skill = (I)b.skill; a.lk = (I)b.lk; a.tg = (I)b.tg;
    a.last = -1; a.dead = 0; a.killer = -1;
}
static inline FO fromO(const Obj& b) { return {(I)b.kind, (I)b.owner, (I)b.x, (I)b.y, (I)b.vx, (I)b.vy, (I)b.age, (I)b.arg}; }
// ====================================================================
// 第二部分：意图 / 计划 / 推演策略
// ====================================================================
enum Code : unsigned char {
    C_STAND, C_FWD, C_BACK, C_GUARD,                                      // 持续类（按步数）
    C_L1, C_HEAVY, C_UPPER, C_THROW, C_DASHF, C_DASHB, C_JUMPF, C_JUMPN, C_JUMPB, C_SKILL, C_SUPER, C_DROP, C_BURST,  // 按一下
    C_AIRL, C_AIRH, C_SLAM, C_J2F, C_J2N, C_J2B, C_POL, NCODE
};
static inline bool is_hold(int c) { return c <= C_GUARD; }
struct Seg { unsigned char code = C_POL, dur = 0, rev = 0; };
struct Plan {
    Seg s[3];
    unsigned char n = 0;
    Plan() {}
    Plan(int a, int da = 0) { s[0].code = (unsigned char)a; s[0].dur = (unsigned char)da; n = 1; }
    Plan& then(int a, int da = 0) { if (n < 3) { s[n].code = (unsigned char)a; s[n].dur = (unsigned char)da; ++n; } return *this; }
    Plan& rev() { for (int i = 0; i < n; ++i) s[i].rev = 1; return *this; }
};
struct Exec { unsigned char i = 0, c = 0, w = 0; };
struct Style {
    uint32_t r = 1;
    unsigned char burst = 0, super = 1, blk = 0, aggr = 1, wake = 0;
    inline uint32_t nx() { r ^= r << 13; r ^= r >> 17; r ^= r << 5; return r; }
    inline bool ch(int pct) { return (int)((nx() >> 8) % 100) < pct; }
};
static inline FA mk(int mx, int my, int act, int face) { return FA{(signed char)mx, (signed char)my, (signed char)act, (signed char)face}; }
static inline bool freest(const FP& P) { return P.st == S_IDLE || P.st == S_GUARD; }
static inline bool soon_free(const FP& P) { return freest(P) || P.st == S_JUMPSQ; }

// ---- 学习到的局面分：A 相对 B 的半边特征，实际用 h(A,B) − h(B,A) ----
constexpr int NF = 40;
static inline void halff(const Sim& S, const World& w, const FP& A, const FP& B, float* f) {
    for (int i = 0; i < NF; ++i) f[i] = 0;
    const I dx = ab(A.x - B.x), dy = A.y - B.y;
    const bool nearb = dx < 2200 && ab(dy) < 1800, air = A.plat == -2;
    f[0] = (float)A.en / 1000.f; f[1] = A.en >= 1000; f[2] = A.en >= 3000;
    f[3] = (float)A.dcd / 36.f; f[4] = A.scd > 0;
    const int m = amove(A.st); const I rem = A.len > 0 ? A.len - A.f + 1 : 0;
    const bool bg = B.plat >= -1;
    switch (A.st) {
        case S_IDLE:
            if (air) { f[A.jumps ? 6 : 5] = 1; if (dy > 400 && dx < 1300) f[bg ? 33 : 34] = 1; if (dy > 400 && dx < 1300 && A.vy > 0) f[35] = 1; }
            break;
        case S_GUARD: f[7] = 1; break;
        case S_LAND: case S_JUMPSQ: f[8] = 1; f[9] = nearb ? (float)rem / 10.f : 0.f; break;
        case S_L1: case S_L2: case S_L3: case S_HEAVY: case S_UPPER: case S_AIRL: case S_AIRH: case S_SLAM:
            if (A.hit == 1) f[10] = 1;
            else if (A.hit == 2) f[11] = 1;
            else if (A.st == S_SLAM) { f[12] = 1; f[13] = (dx < 1200 && dy > 0 && dy < 6000) ? 1.f : 0.f; }
            else if (A.f <= MV[m].s + MV[m].a) { f[14] = 1; f[15] = nearb && dx < 1600; }
            else { f[16] = 1; f[17] = nearb ? (float)rem / 20.f : 0.f; }
            break;
        case S_HIT: case S_AIRHIT: if (A.kd) f[18] = 1; else { f[19] = 1; f[20] = A.en >= 1000; } break;
        case S_PULLED: case S_LOCKED: f[21] = 1; break;
        case S_THROWN: f[22] = 1; break;
        case S_DOWN: f[23] = 1; f[24] = (float)rem / 20.f; break;
        case S_GETUP: f[25] = 1; break;
        case S_BREAK: f[26] = (float)rem / 50.f; break;
        case S_DASH: f[27] = 1; f[28] = A.f > 4 && nearb; break;
        case S_SKILL: case S_SUPER: f[29] = A.sub <= 1; f[30] = A.sub == 2 && nearb ? (float)mn(rem, 35) / 20.f : 0.f; break;
        case S_GSTUN: f[31] = 1; break;
        case S_BURST: f[32] = 1; break;
        default: break;
    }
    const I l = S.slo[w.t < 1800 ? w.t : 1800], h = S.MW - l, ca = mn(A.x - l, h - A.x);
    f[36] = ca < 1800 ? (float)(1800 - ca) / 1800.f : 0.f;
    f[37] = !air ? (float)cl(dy, 0, 4000) / 4000.f : 0.f;
    f[38] = (float)A.gd / 1000.f;
    f[39] = (A.st == S_IDLE || A.st == S_GUARD) && nearb && (B.x - A.x) * A.face < 0;
}
static const float LW[NF] = {0.0033f, 0.0093f, 0.0121f, 0.0035f, -0.0051f, 0.0001f, 0.0009f, -0.0028f, -0.0112f, -0.0125f, -0.0184f, -0.0059f, -0.0149f, 0.0485f, -0.0088f, 0.0360f, -0.0139f, -0.0515f, -0.0442f, -0.0571f, 0.0280f, -0.0743f, -0.0125f, -0.0211f, -0.0094f, -0.0143f, 0.0000f, 0.0030f, -0.0100f, 0.0100f, -0.0852f, -0.0103f, 0.0203f, 0.0143f, 0.0134f, -0.0013f, -0.0000f, 0.0153f, -0.0122f, 0.0018f};

struct Par {  // 可调参数
    float wEn = 0.06f, wFull = 0.03f, wLow = 0.30f, wCorner = 0.03f, wDist = 0.004f, wRec = 0.004f, wHurt = 0.05f, wAdv = 0.03f;
    float robust = 0.8f, stick = 0.006f, cont = 0.004f, tilt = 4.0f, tiltF = 4.0f, tau = 0.04f;
    int useL = 1, useLF = 1, useLT = 1, iters = 1, p0 = 0, minAct = 8, lowSlam = 0, bat = 0;
    float mix = 0.f, wL = 1.0f, wLF = 2.0f;
    int H = 24, HF = 20;
    int S = 24, SF = 24;
    double budget = 6.6;  // 毫秒（墙上时钟）
    float oppSelf = 1.0f;
};

// ====================================================================
// 第三部分：大脑
// ====================================================================
struct Brain {
    Par par;
    Sim S;
    const GameInfo* gi = nullptr;
    int me = 0, n = 2, mode = 0;
    int t = 0;
    static constexpr int TM = 1830;
    FP hist[6][TM];
    int histUpto[6];
    struct OB { int n = 0; FO o[12]; };
    std::vector<OB> ownObj;
    std::vector<FO> curObj;
    FA myAct[TM];
    int lastBy[6];
    std::chrono::steady_clock::time_point t0;
    double el() const { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); }
    long long totRoll = 0, totDec = 0;
    // 对手统计：[对手][局面类][意图]
    float cnt[6][5][NCODE];
    float cntAll[6][5];
    Plan prevPlan; int prevCode = -1; bool havePrev = false; int prevT = -9, contI = -1;
    bool own(int j) const { return S.tm[j] == S.tm[me]; }

    void init(const GameInfo& g) {
        gi = &g; me = g.seat; n = g.n; mode = (int)g.cf.mode;
        S.setup(g);
        ownObj.assign(TM, OB());
        for (int i = 0; i < 6; ++i) { lastBy[i] = -1; histUpto[i] = -1; }
        std::memset(cnt, 0, sizeof cnt); std::memset(cntAll, 0, sizeof cntAll);
        std::memset(myAct, 0, sizeof myAct);
    }

    // ---------------- 推演用策略：自己 P，目标的延迟样子 V ----------------
    inline void est(const FP& V, int d, I& ex, I& ey) const {
        ex = V.x; ey = V.y;
        if (d <= 0) return;
        if (V.st == S_IDLE || V.st == S_DASH || V.st == S_AIRL || V.st == S_AIRH || V.st == S_AIRHIT) ex += V.vx * (V.st == S_DASH ? mn(d, mx_(0, V.len - V.f + 1)) : d);
        if (V.plat == -2) {
            const I g = V.st == S_AIRHIT ? 40 : 30;
            I yy = V.y + V.vy * d - g * d * (d + 1) / 2;
            if (yy < V.y) { const I s = S.surf(V.x, V.y); if (yy < s) yy = s; }
            ey = yy;
        }
        ex = cl(ex, 350, S.MW - 350);
    }
    FA pol(const World& w, int i, const FP& V, int d, Style& s) const {
        const FP& P = w.p[i];
        I ex, ey; est(V, d, ex, ey);
        const I dx = ex - P.x, adx = ab(dx), dy = ey - P.y;
        const int dir = dx > 0 ? 1 : (dx < 0 ? -1 : (int)P.face);
        switch (P.st) {
            case S_HIT: case S_AIRHIT: case S_PULLED:
                if (s.burst && P.en >= cBAR && !P.kd && P.combo >= 1 && P.f >= s.burst) return mk(0, 0, A_BURST, 0);
                return mk(0, 0, 0, 0);
            case S_L1: case S_L2: case S_L3: case S_HEAVY: case S_UPPER: case S_AIRL: case S_AIRH: {
                if (!Sim::cancancel(P)) return mk(0, 0, 0, 0);
                if (P.hit == 1) {
                    if (P.st == S_L1) return mk(0, 0, A_LIGHT, 0);
                    if (P.st == S_L2) {
                        if (P.en >= 3000 && s.super && P.skill != K_COUNTER && P.skill != K_MINE) return mk(0, 0, A_SUPER, 0);
                        return mk(0, 0, A_HEAVY, 0);
                    }
                    if (P.st == S_AIRL) return mk(dir, 0, A_HEAVY, 0);
                    if (P.st == S_UPPER && P.f > 10 && s.aggr >= 2) return mk(dir, 1, 0, 0);
                } else {
                    if ((P.st == S_L1 || P.st == S_L2) && P.skill == K_CHAIN && P.en >= cBAR && P.scd == 0 && (s.blk & 1)) return mk(0, 0, A_SKILL, 0);
                    if (P.st == S_L1 && (s.blk & 2)) return mk(0, 0, A_LIGHT, 0);
                    if (P.st == S_L2 && (s.blk & 4)) return mk(0, 0, A_LIGHT, 0);
                }
                return mk(0, 0, 0, 0);
            }
            case S_IDLE: case S_GUARD: break;
            default: return mk(dir, 0, 0, 0);
        }
        if (P.plat == -2) {  // 空中自由
            if (adx <= 1150 && dy > -1650 && dy < 1350) { const int r = (int)((s.nx() >> 8) % 100); if (r < 40) return mk(dir, 0, A_LIGHT, dir); if (r < 62) return mk(dir, 0, A_HEAVY, dir); if (r < 85) return mk(dir, -1, A_HEAVY, dir); }
            if (adx <= 950 && dy <= -1650 && dy > -5500 && s.ch(30)) return mk(dir, -1, A_HEAVY, dir);
            if (dy > 1200 && !P.jumps && P.vy < 60 && P.jt >= 4) return mk(dir, 1, 0, dir);
            return mk(adx < 500 ? 0 : dir, 0, 0, dir);
        }
        // 地上自由
        const I rem = (V.len > 0 ? V.len - V.f + 1 : 0) - d;  // 他还要被自己的招困几步
        bool commit = false;
        switch (V.st) {
            case S_L1: case S_L2: case S_L3: case S_HEAVY: case S_UPPER: case S_THROW: case S_LAND: case S_BREAK: commit = rem > 0; break;
            case S_SKILL: commit = rem > 0 && !(V.skill == K_COUNTER && V.f + d <= 33); break;
            case S_SUPER: commit = rem > 0 && V.sub == 2 && V.f > 11; break;
            case S_HIT: commit = rem > 0; break;
            default: break;
        }
        if (ab(dy) < 500) {
            if (commit) {
                if (rem > 10 && adx <= 1550) return mk(0, 0, A_HEAVY, dir);
                if (rem > 4 && adx <= 1230) return mk(0, 0, A_LIGHT, dir);
                if (P.skill == K_CHAIN && P.en >= cBAR && P.scd == 0 && rem > 7 + adx / 900 && adx >= 900 && s.ch(50)) return mk(0, 0, A_SKILL, dir);
                if (rem > 5 + (adx - 1200) / 200) return mk(dir, 0, 0, dir);
            }
            // 看得见的慢招
            if (V.st == S_HEAVY && V.f + d <= 13 && adx < 2000) return mk(0, 0, A_GUARD, dir);
            if (V.st == S_SKILL && V.skill == K_RUSH && V.f + d <= 18) return mk(0, 0, A_GUARD, dir);
        }
        if (V.st == S_SUPER && V.f + d >= 7 && V.f + d <= 13 && V.sub <= 1 && V.skill != K_COUNTER && V.skill != K_MINE) {
            if (P.dcd == 0) return mk(dir, 0, A_DASH, dir);
            return mk(0, 1, 0, dir);
        }
        for (int k = 0; k < w.no; ++k) {  // 气功波飞过来：挡
            const FO& o = w.o[k];
            if (o.kind == O_WAVE && S.tm[o.owner] != S.tm[i] && ab(o.y - P.y - 900) < 1300) {
                const I rx = P.x - o.x;
                if (sg(rx) == sg(o.vx) && ab(rx) < 2400) return mk(0, 0, A_GUARD, o.vx > 0 ? -1 : 1);
            }
        }
        if (V.st == S_DOWN || V.st == S_GETUP || V.st == S_THROWN || (V.st == S_AIRHIT && V.kd)) {
            const I tf = V.st == S_GETUP ? rem : (V.st == S_DOWN ? rem + 8 : 30);
            if (adx > 1150) return mk(dir, 0, 0, dir);
            if (tf <= 4 && ab(dy) < 500) return mk(0, 0, A_LIGHT, dir);
            return mk(0, 0, 0, dir);
        }
        if (V.plat == -2 && V.vy < 100 && adx < 1500 && dy > 300 && dy < 2600) {
            if (s.ch(30)) return mk(0, 1, A_HEAVY, dir);
            return mk(0, 0, A_GUARD, dir);
        }
        if (ab(dy) < 500) {
            if (adx <= 1250) {
                const int r = (int)((s.nx() >> 8) % 100);
                if (s.aggr == 0) { if (r < 55) return mk(0, 0, A_GUARD, dir); if (r < 70) return mk(0, 0, A_LIGHT, dir); if (r < 78) return mk(-dir, 0, A_DASH, dir); return mk(0, 0, 0, dir); }
                if (r < 24) return mk(0, 0, A_LIGHT, dir);
                if (r < 32 && adx <= 1100) return mk(0, 0, A_THROW, dir);
                if (r < 36 && P.skill == K_CHAIN && P.en >= cBAR && P.scd == 0 && adx > 850) return mk(0, 0, A_SKILL, dir);
                if (r < 70) return mk(0, 0, A_GUARD, dir);
                return mk(0, 0, 0, dir);
            }
            if (P.en >= cBAR && P.scd == 0) {
                if (P.skill == K_CHAIN && adx < 5000 && s.ch(5)) return mk(0, 0, A_SKILL, dir);
                if (P.skill == K_WAVE && adx > 1800 && s.ch(6)) return mk(0, 0, A_SKILL, dir);
                if (P.skill == K_RUSH && adx < 5500 && s.ch(4)) return mk(0, 0, A_SKILL, dir);
                if (P.skill == K_BLINK && adx < 6000 && s.ch(3)) return mk(0, 0, A_SKILL, dir);
            }
            if (s.aggr == 0) return adx < 2200 ? mk(-dir, 0, 0, dir) : mk(0, 0, 0, dir);
            if (adx < 1900 && s.ch(8)) return mk(0, 0, A_HEAVY, dir);
            if (adx < 4200 && s.ch(14)) return mk(dir, 1, 0, dir);
            return mk(dir, 0, 0, dir);
        }
        if (dy >= 500) {
            if (adx < 2600 && s.ch(22)) return mk(dir, 1, 0, dir);
            return mk(adx < 600 ? 0 : dir, 0, 0, dir);
        }
        if (P.plat >= 0 && adx < 3500 && s.ch(25)) return mk(0, -1, 0, dir);
        return mk(dir, 0, 0, dir);
    }
    // 执行计划；返回 false = 计划做完，交给 pol
    bool exec(const Plan& pl, Exec& e, const FP& P, int dir0, FA& o) const {
        while (e.i < pl.n) {
            const Seg& g = pl.s[e.i];
            const int dir = g.rev ? -dir0 : dir0;
            const int c = g.code;
            if (c == C_POL) return false;
            if (is_hold(c)) {
                if (e.c >= g.dur) { ++e.i; e.c = 0; e.w = 0; continue; }
                const bool fr = freest(P);
                if (fr || P.st == S_JUMPSQ || ++e.w > 60) ++e.c;
                switch (c) {
                    case C_STAND: o = mk(0, 0, 0, dir); break;
                    case C_FWD: o = mk(dir, 0, 0, dir); break;
                    case C_BACK: o = mk(-dir, 0, 0, dir); break;
                    default: o = P.plat == -2 ? mk(0, 0, 0, dir) : mk(0, 0, A_GUARD, dir); break;
                }
                return true;
            }
            const bool gr = gnd(P), fr = freest(P);
            const bool can = fr || Sim::cancancel(P) || (c == C_BURST);
            if (!can) {
                if (++e.w > 70) { ++e.i; e.w = 0; continue; }
                o = mk(gr ? 0 : dir, 0, 0, 0);
                return true;
            }
            ++e.i; e.c = 0; e.w = 0;
            switch (c) {
                case C_L1: case C_AIRL: o = mk(gr ? 0 : dir, 0, A_LIGHT, dir); break;
                case C_HEAVY: case C_AIRH: o = mk(gr ? 0 : dir, 0, A_HEAVY, dir); break;
                case C_UPPER: o = mk(0, 1, A_HEAVY, dir); break;
                case C_SLAM: o = mk(dir, gr ? 0 : -1, A_HEAVY, dir); break;
                case C_THROW: o = mk(dir, 0, A_THROW, dir); break;
                case C_DASHF: o = mk(dir, 0, A_DASH, dir); break;
                case C_DASHB: o = mk(-dir, 0, A_DASH, dir); break;
                case C_JUMPF: case C_J2F: o = mk(dir, 1, 0, dir); break;
                case C_JUMPN: case C_J2N: o = mk(0, 1, 0, dir); break;
                case C_JUMPB: case C_J2B: o = mk(-dir, 1, 0, dir); break;
                case C_SKILL: o = mk(0, 0, A_SKILL, dir); break;
                case C_SUPER: o = mk(0, 0, A_SUPER, dir); break;
                case C_DROP: o = mk(0, -1, 0, dir); break;
                case C_BURST: o = mk(0, 0, A_BURST, 0); break;
                default: return false;
            }
            return true;
        }
        return false;
    }

    // ---------------- 场景（对手隐藏的 6 步 + 之后的打算） ----------------
    struct Scen { World w; FP en[6][7]; Exec ex[6]; Plan pl[6]; Style st[6]; float wt; };
    std::vector<Scen> sc;
    int nsc = 0;

    inline int target_of(const World& w, int i, int d) const {  // i 的目标：离他最近的敌人
        if (n == 2) return 1 - i;
        int b = -1; I bd = 0;
        for (int j = 0; j < n; ++j)
            if (S.tm[j] != S.tm[i] && S.alive(w, j)) {
                const I x = ab(w.p[j].x - w.p[i].x) + ab(w.p[j].y - w.p[i].y) * 3 / 2 + w.p[j].hp / 4;
                if (b < 0 || x < bd) b = j, bd = x;
            }
        (void)d;
        return b;
    }
    int cls(const FP& A, const FP& B) const {
        if (A.plat == -2) return 4;
        const I dx = ab(A.x - B.x), dy = ab(A.y - B.y);
        if (dy > 900) return 3;
        return dx < 1450 ? 0 : (dx < 3600 ? 1 : 2);
    }
    void prior(const FP& P, int c, float* q) const {
        for (int i = 0; i < NCODE; ++i) q[i] = 0;
        const bool sk = P.en >= cBAR - 40 && P.scd <= 4, su = P.en >= 3 * cBAR - 60;
        if (c == 4) {
            q[C_STAND] = 7; q[C_FWD] = 19; q[C_BACK] = 5; q[C_AIRL] = 21; q[C_AIRH] = 13; q[C_SLAM] = 21;
            if (!P.jumps) q[C_J2F] = 6, q[C_J2B] = 4, q[C_J2N] = 4;
            if (sk && Sim::airok(P.skill, false)) q[C_SKILL] = 5;
            if (su && Sim::airok(P.skill, true)) q[C_SUPER] = 6;
            return;
        }
        if (c == 0) { q[C_L1] = 36; q[C_THROW] = 7; q[C_GUARD] = 11; q[C_STAND] = 4; q[C_FWD] = 6; q[C_BACK] = 4; q[C_HEAVY] = 3; q[C_UPPER] = 4; q[C_DASHB] = 5; q[C_DASHF] = 6; q[C_JUMPF] = 7; q[C_JUMPN] = 2; q[C_JUMPB] = 2.5f; if (sk) q[C_SKILL] = 5; if (su) q[C_SUPER] = 7; }
        else if (c == 1) { q[C_FWD] = 15; q[C_STAND] = 5; q[C_BACK] = 5; q[C_GUARD] = 10; q[C_L1] = 3.5f; q[C_HEAVY] = 3; q[C_UPPER] = 1.5f; q[C_THROW] = 1; q[C_DASHF] = 13; q[C_DASHB] = 2; q[C_JUMPF] = 22; q[C_JUMPN] = 7; q[C_JUMPB] = 4; if (sk) q[C_SKILL] = 7; if (su) q[C_SUPER] = 6; }
        else if (c == 2) { q[C_FWD] = 22; q[C_STAND] = 8; q[C_BACK] = 4; q[C_GUARD] = 6; q[C_DASHF] = 20; q[C_JUMPF] = 13; q[C_JUMPN] = 8; q[C_JUMPB] = 7; if (P.plat >= 0) q[C_DROP] = 5; if (sk) q[C_SKILL] = 6; if (su) q[C_SUPER] = 3; }
        else { q[C_FWD] = 10; q[C_STAND] = 6; q[C_BACK] = 4; q[C_GUARD] = 9; q[C_JUMPF] = 24; q[C_JUMPN] = 10; q[C_JUMPB] = 7; q[C_DASHF] = 11; q[C_DASHB] = 4; q[C_UPPER] = 2; if (P.plat >= 0) q[C_DROP] = 10; if (sk) q[C_SKILL] = 6; if (su) q[C_SUPER] = 3; }
    }
    void learn(int j) {  // 看到对手从自由状态开始了什么招
        const int tb = histUpto[j];
        if (tb < 1) return;
        const FP &a = hist[j][tb - 1], &b = hist[j][tb];
        if (!freest(a)) return;
        int k = target_of_hist(j, tb - 1);
        if (k < 0) return;
        const FP& q = hist[k][mn(tb - 1, histUpto[k])];
        const int c = cls(a, q);
        const int dir = q.x >= a.x ? 1 : -1;
        int code = -1;
        if (b.st != a.st || (b.f == 2 && b.len > 0)) {
            switch (b.st) {
                case S_L1: code = C_L1; break; case S_HEAVY: code = C_HEAVY; break; case S_UPPER: code = C_UPPER; break;
                case S_THROW: case S_THROWING: code = C_THROW; break;
                case S_DASH: code = b.aux == dir ? C_DASHF : C_DASHB; break;
                case S_JUMPSQ: code = b.aux == dir ? C_JUMPF : (b.aux == 0 ? C_JUMPN : C_JUMPB); break;
                case S_SKILL: code = C_SKILL; break; case S_SUPER: code = C_SUPER; break;
                case S_GUARD: code = C_GUARD; break;
                case S_AIRL: code = C_AIRL; break; case S_AIRH: code = C_AIRH; break; case S_SLAM: code = C_SLAM; break;
                default: break;
            }
        }
        if (code < 0 && a.plat == -2 && b.plat == -2 && !a.jumps && b.jumps) code = b.aux == dir ? C_J2F : (b.aux == 0 ? C_J2N : C_J2B);
        if (code < 0 && a.plat >= 0 && b.plat == -2 && b.dropk == a.plat && b.dropt > 5) code = C_DROP;
        if (code >= 0) { cnt[j][c][code] += 1; cntAll[j][c] += 1; }
        else if (b.st == S_IDLE) { const float u = 0.06f; cnt[j][c][b.aux == 0 ? C_STAND : (b.aux == dir ? C_FWD : C_BACK)] += u; cntAll[j][c] += u; }
        else if (b.st == S_GUARD) { cnt[j][c][C_GUARD] += 0.06f; cntAll[j][c] += 0.06f; }
    }
    int target_of_hist(int i, int tt) const {
        if (n == 2) return 1 - i;
        int b = -1; I bd = 0;
        for (int j = 0; j < n; ++j) if (S.tm[j] != S.tm[i]) {
            const FP& q = hist[j][mn(tt, histUpto[j])];
            if (q.st == S_KO) continue;
            const I x = ab(q.x - hist[i][tt].x) + ab(q.y - hist[i][tt].y) * 3 / 2 + q.hp / 4;
            if (b < 0 || x < bd) b = j, bd = x;
        }
        return b;
    }
    static inline uint32_t hsh(uint32_t a) { a ^= a >> 16; a *= 0x7feb352dU; a ^= a >> 15; a *= 0x846ca68bU; a ^= a >> 16; return a ? a : 1; }

    void buildScen(const Obs& o, int want) {
        const int tb = t >= 6 ? t - 6 : 0;
        World B; B.t = tb; B.n = n; B.no = 0; B.over = 0;
        for (int j = 0; j < n; ++j) B.p[j] = hist[j][tb];
        const OB& oo = ownObj[tb];
        for (int k = 0; k < oo.n; ++k) if (own(oo.o[k].owner)) Sim::addo(B, oo.o[k]);
        for (auto& q : o.objs) if (!own((int)q.owner)) Sim::addo(B, fromO(q));
        if ((int)sc.size() < want) sc.resize((size_t)want);
        // 每个敌人的意图分布
        float q[6][NCODE], cum[6]; int cc[6];
        for (int j = 0; j < n; ++j) if (!own(j) && B.p[j].st != S_KO) {
            const int k = target_of_hist(j, tb);
            const FP& me0 = hist[k < 0 ? me : k][mn(tb, histUpto[k < 0 ? me : k])];
            cc[j] = cls(B.p[j], me0);
            prior(B.p[j], cc[j], q[j]);
            float sp = 0; for (int c = 0; c < NCODE; ++c) sp += q[j][c];
            const float K = 20.f, C = cntAll[j][cc[j]];
            cum[j] = 0;
            for (int c = 0; c < NCODE; ++c) { if (q[j][c] > 0) q[j][c] = (q[j][c] / sp * K + cnt[j][cc[j]][c]) / (K + C) + 0.004f; cum[j] += q[j][c]; }
        }
        nsc = 0;
        float wsum = 0;
        for (int s = 0; s < want; ++s) {
            Scen& z = sc[(size_t)nsc];
            z.w = B; z.wt = 1.f;
            for (int j = 0; j < n; ++j) {
                z.ex[j] = Exec();
                z.pl[j] = Plan(C_POL);
                z.st[j].r = hsh((uint32_t)(t * 131 + s * 7919 + j * 104729 + 17));
                const uint32_t h = z.st[j].nx();
                z.st[j].burst = (h & 3) == 0 ? 0 : (unsigned char)(1 + ((h >> 2) & 7));
                z.st[j].super = (h >> 5) & 3 ? 1 : 0;
                z.st[j].blk = (h >> 7) & 7;
                z.st[j].aggr = ((h >> 10) & 3) == 0 ? 0 : 1 + ((h >> 12) & 1);
                if (own(j) || B.p[j].st == S_KO) continue;
                // 系统抽样：意图按分布分层
                float u = ((float)((s * (j == (me + 1) % n || n == 2 ? 1 : 7 + 2 * j) + (int)(hsh((uint32_t)(t + j * 31)) % 97)) % want) + 0.5f) / (float)want * cum[j];
                int code = C_FWD;
                for (int c = 0; c < NCODE; ++c) { if (q[j][c] <= 0) continue; if (u <= q[j][c]) { code = c; break; } u -= q[j][c]; }
                const FP& P = B.p[j];
                const int k = target_of_hist(j, tb);
                const int dir = k >= 0 && hist[k][mn(tb, histUpto[k])].x >= P.x ? 1 : -1;
                const int mv = P.st == S_GUARD ? C_GUARD : (P.aux == 0 ? C_STAND : (P.aux == dir ? C_FWD : C_BACK));
                const bool fr = freest(P);
                int off;
                const uint32_t h2 = z.st[j].nx() >> 5;
                if (fr) { static const int OF[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 0, 2, 4, 5, 10, 12, 14}; off = OF[(h2 + s * 5) & 15]; }
                else { static const int OF[8] = {0, 0, 0, 0, 1, 2, 4, 7}; off = OF[(h2 + s) & 7]; }
                Plan p;
                if (is_hold(code)) { p = Plan(code, 8 + (int)(h2 >> 6) % 12); }
                else if (off == 0) p = Plan(code);
                else { p = Plan(fr ? mv : ((h2 >> 9) & 1 ? C_GUARD : C_STAND), off); p.then(code); }
                z.pl[j] = p;
            }
            // 隐藏的步数：用自己真实的动作 + 假设的对手动作推到现在
            float wt = 1.f;
            for (int j = 0; j < n; ++j) if (!own(j)) z.en[j][0] = z.w.p[j];
            for (int s2 = tb; s2 < t; ++s2) {
                FA a[6];
                for (int j = 0; j < n; ++j) {
                    a[j] = mk(0, 0, 0, 0);
                    if (j == me) { a[j] = myAct[s2]; continue; }
                    if (own(j) || z.w.p[j].st == S_KO) continue;
                    const int k = target_of(z.w, j, 0);
                    if (k < 0) continue;
                    const int vi = mx_(0, s2 - 6);
                    const FP& V = hist[k][mn(vi, histUpto[k])];
                    I ex, ey; est(V, s2 - vi, ex, ey);
                    const int dir = ex > z.w.p[j].x ? 1 : (ex < z.w.p[j].x ? -1 : (int)z.w.p[j].face);
                    if (!exec(z.pl[j], z.ex[j], z.w.p[j], dir, a[j])) a[j] = pol(z.w, j, V, s2 - vi, z.st[j]);
                }
                S.step(z.w, a);
                z.w.over = 0;
                for (int j = 0; j < n; ++j) {
                    if (own(j)) {
                        const FP& r = hist[j][s2 + 1]; FP& p = z.w.p[j];
                        if (j != me) { if (hurtst(r.st) != hurtst(p.st)) wt *= 0.5f; }
                        else if (r.st != p.st) wt *= 0.03f;
                        else { if (ab(r.hp - p.hp) > 0 || r.hit != p.hit) wt *= 0.05f; else if (ab(r.x - p.x) > 30) wt *= 0.5f; }
                        const I ls = p.last; p = r; if (n == 2 || p.last < 0) p.last = ls;
                    } else z.en[j][s2 + 1 - tb] = z.w.p[j];
                }
                if (wt < 1e-12f) break;
            }
            if (wt < 1e-12f) continue;
            for (int j = 0; j < n; ++j) if (own(j)) { const I ls = z.w.p[j].last; z.w.p[j] = hist[j][t]; if (z.w.p[j].last < 0) z.w.p[j].last = ls; }
            z.w.t = t;
            for (int k = 0; k < z.w.no; ++k) if (own(z.w.o[k].owner)) Sim::delo(z.w, k--);
            for (auto& q2 : curObj) Sim::addo(z.w, q2);
            z.wt = wt; wsum += wt;
            ++nsc;
        }
        if (nsc == 0) return;
        for (int s = 0; s < nsc; ++s) sc[(size_t)s].wt /= wsum;
        // 权重太低的丢掉，按权重从大到小排
        std::vector<int> id((size_t)nsc); for (int i = 0; i < nsc; ++i) id[(size_t)i] = i;
        (void)id;
        float mxw = 0; for (int s = 0; s < nsc; ++s) mxw = std::max(mxw, sc[(size_t)s].wt);
        int k = 0; float ws = 0;
        for (int s = 0; s < nsc; ++s) if (sc[(size_t)s].wt >= mxw * 0.08f) { if (k != s) sc[(size_t)k] = sc[(size_t)s]; ws += sc[(size_t)k].wt; ++k; }
        nsc = k;
        for (int s = 0; s < nsc; ++s) sc[(size_t)s].wt /= ws;
    }

    // ---------------- 估值 ----------------
    inline float hpv(I h) const { return (float)h / 1000.f + par.wLow * (float)mn(h, 250) / 250.f; }
    inline float stv(const FP& P, bool nearby) const {
        float v = 0;
        switch (P.st) {
            case S_HIT: case S_AIRHIT: v -= par.wHurt; break;
            case S_PULLED: case S_LOCKED: v -= par.wHurt * 2.2f; break;
            case S_THROWN: case S_DOWN: case S_GETUP: v -= 0.025f; break;
            case S_BREAK: v -= 0.14f; break;
            case S_GSTUN: v -= 0.01f; break;
            case S_IDLE: case S_GUARD: break;
            default: if (P.len > 0 && P.hit != 1 && nearby) v -= par.wRec * (float)mn(20, P.len - P.f + 1); break;
        }
        return v;
    }
    inline float env(I en) const { return par.wEn * (float)en / 1000.f + (en >= 3000 ? par.wFull : 0.f); }
    float evalDuel(const World& w) const {
        const FP &A = w.p[me], &B = w.p[1 - me];
        const bool da = A.st == S_KO, db = B.st == S_KO;
        if (da && db) return 0.f;
        if (da) return -1.6f - hpv(B.hp) * 0.2f;
        if (db) return 1.6f + hpv(A.hp) * 0.2f;
        if (w.t >= 1800) return A.hp > B.hp ? 1.6f : (A.hp < B.hp ? -1.6f : 0.f);
        float v = hpv(A.hp) - hpv(B.hp) + env(A.en) - env(B.en);
        const I dx = ab(A.x - B.x), dy = ab(A.y - B.y);
        if (par.useL) {
            return v + par.wL * lscore(w, A, B) - par.wDist * (float)(dx + dy) / 1000.f;
        }
        const bool nb = dx < 2600 && dy < 1500;
        v += stv(A, nb) - stv(B, nb);
        const I l = S.slo[w.t], h = S.MW - l;
        const I ca = mn(A.x - l, h - A.x), cb = mn(B.x - l, h - B.x);
        if (ca < 1800) v -= par.wCorner * (float)(1800 - ca) / 1800.f;
        if (cb < 1800) v += par.wCorner * (float)(1800 - cb) / 1800.f;
        v -= par.wDist * (float)(dx + dy) / 1000.f;
        v += 0.0015f * (float)(A.gd - B.gd) / 100.f;
        return v;
    }
    inline float lscore(const World& w, const FP& A, const FP& B) const {
        float fa[NF], fb[NF]; halff(S, w, A, B, fa); halff(S, w, B, A, fb);
        float u = 0; for (int i = 0; i < NF; ++i) u += LW[i] * (fa[i] - fb[i]);
        return u;
    }
    float evalFfa(const World& w) const {  // 单位：名次分 + 击杀分
        const FP& A = w.p[me];
        float v = 0, ls = 0; int k = 0; float eh = 0;
        for (int j = 0; j < n; ++j) if (j != me) {
            const FP& B = w.p[j];
            if (B.st == S_KO) { if (!(A.st == S_KO && A.dead <= B.dead)) v += 1.0f; if (B.killer == me) v += 1.0f; }
            else { ++k; const I d = ab(B.x - A.x); const bool nb = d < 2600 && ab(B.y - A.y) < 1500; eh += 0.55f * hpv(B.hp) + 0.25f * env(B.en) + (par.useLF ? 0.f : 0.5f * stv(B, nb)); if (par.useLF) ls += lscore(w, A, B) * (d < 3500 ? 1.f : 0.5f); }
        }
        if (A.st == S_KO) return v - eh * 0.2f;
        const float f = 0.25f + 0.75f * hpv(A.hp) / 1.3f;
        v += (float)k * 0.85f * f + 1.0f * env(A.en) - eh * 0.75f;
        bool nb = false; float crowd = 0;
        for (int j = 0; j < n; ++j) if (j != me && w.p[j].st != S_KO) { const I d = ab(w.p[j].x - A.x) + ab(w.p[j].y - A.y); if (d < 2600) nb = true; if (d < 3000) crowd += 1; }
        if (par.useLF) v += par.wLF * ls; else v += 2.f * stv(A, nb);
        if (crowd > 1) v -= 0.03f * (crowd - 1);
        const I l = S.slo[w.t], h = S.MW - l, ca = mn(A.x - l, h - A.x);
        if (ca < 1800) v -= par.wCorner * (float)(1800 - ca) / 1800.f;
        if (k == 1) { for (int j = 0; j < n; ++j) if (j != me && w.p[j].st != S_KO) v -= par.wDist * (float)(ab(w.p[j].x - A.x) + ab(w.p[j].y - A.y)) / 1000.f; }
        if (w.t >= 1800) for (int j = 0; j < n; ++j) if (j != me && w.p[j].st != S_KO && w.p[j].hp < A.hp) v += 0.5f;
        return v;
    }
    float evalTeam(const World& w) const {
        float v = 0; int ka = 0, ke = 0; I ha = 0, he = 0;
        I best = 1 << 30;
        for (int j = 0; j < n; ++j) {
            const FP& B = w.p[j];
            const float mh = (float)gi->max_hp(j);
            if (B.st == S_KO) { v += own(j) ? (j == me ? -0.55f : -0.45f) : 0.45f; continue; }
            const float hv = mh > 1200 ? (float)B.hp / 1000.f + par.wLow * (float)mn(B.hp, 250) / 250.f : hpv(B.hp);
            const I d = ab(B.x - w.p[me].x) + ab(B.y - w.p[me].y);
            if (own(j)) { ++ka; ha += B.hp; v += (j == me ? 1.1f : 0.95f) * hv + (j == me ? 1.f : 0.5f) * env(B.en) + (par.useLT ? 0.f : (j == me ? 1.f : 0.6f) * stv(B, true)); if (par.useLT) for (int q = 0; q < n; ++q) if (!own(q) && w.p[q].st != S_KO) v += (j == me ? 0.8f : 0.35f) * lscore(w, B, w.p[q]); }
            else { ++ke; he += B.hp; best = mn(best, d); v -= hv + 0.8f * env(B.en) + (par.useLT ? 0.f : stv(B, d < 2600)); }
        }
        if (!ka && ke) return v - 2.f;
        if (!ke && ka) return v + 2.f;
        if (w.t >= 1800) v += ha > he ? 2.f : -2.f;
        if (best < (1 << 30)) v -= par.wDist * 0.6f * (float)best / 1000.f;
        const FP& A = w.p[me];
        const I l = S.slo[w.t], h = S.MW - l, ca = mn(A.x - l, h - A.x);
        if (A.st != S_KO && ca < 1800) v -= par.wCorner * (float)(1800 - ca) / 1800.f;
        return v;
    }
    float evalW(const World& w) const { return mode == 2 ? evalTeam(w) : (n == 2 ? evalDuel(w) : evalFfa(w)); }

    // ---------------- 一次推演 ----------------
    int tgt0 = -1;
    FP tr[64][6];
    FA first;
    float rollout(const Scen& z, const Plan& pl, int si) {
        World w = z.w;
        Exec ex[6]; for (int j = 0; j < n; ++j) ex[j] = z.ex[j];
        Style st[6]; for (int j = 0; j < n; ++j) st[j] = z.st[j];
        Style ms; ms.r = hsh((uint32_t)(si * 977 + 5)); { const uint32_t h = ms.nx(); ms.burst = (h & 1) ? 0 : (unsigned char)(1 + ((h >> 2) & 3)); ms.super = 1; ms.blk = (h >> 7) & 7; ms.aggr = ((h >> 10) & 3) == 0 ? 0 : 1 + ((h >> 12) & 1); }
        Exec mex;
        const int H = n == 2 ? par.H : par.HF;
        const int tb = t >= 6 ? t - 6 : 0;
        for (int k = 0; k < H; ++k) {
            FA a[6];
            const int s2 = t + k, vi = mx_(0, s2 - 6);
            for (int j = 0; j < n; ++j) {
                a[j] = mk(0, 0, 0, 0);
                const FP& P = w.p[j];
                if (P.st == S_KO) continue;
                int q = (j == me && k < 12 && tgt0 >= 0 && w.p[tgt0].st != S_KO) ? tgt0 : target_of(w, j, 0);
                if (q < 0) continue;
                const FP* V;
                if (vi > t) V = &tr[vi - t][q];
                else if (own(q)) V = &hist[q][vi];
                else V = vi <= tb ? &hist[q][vi] : &z.en[q][vi - tb];
                I ex0, ey0; est(*V, s2 - vi, ex0, ey0);
                const int dir = ex0 > P.x ? 1 : (ex0 < P.x ? -1 : (int)P.face);
                if (j == me) { if (!exec(pl, mex, P, dir, a[j])) a[j] = pol(w, j, *V, s2 - vi, ms); if (k == 0) first = a[j]; }
                else if (own(j) || !exec(z.pl[j], ex[j], P, dir, a[j])) a[j] = pol(w, j, *V, s2 - vi, st[j]);
            }
            S.step(w, a);
            if (w.over || w.p[me].st == S_KO) break;
            if (k + 1 < 64) for (int j = 0; j < n; ++j) tr[k + 1][j] = w.p[j];
        }
        ++totRoll;
        return evalW(w);
    }

    // ---------------- 候选计划 ----------------
    std::vector<Plan> cand;
    void gen(const FP& P, const FP& V) {
        cand.clear();
        auto add = [&](const Plan& p) { cand.push_back(p); };
        I ex, ey; est(V, 6, ex, ey);
        const I adx = ab(ex - P.x), dy = ey - P.y;
        const bool sk = P.en >= cBAR && P.scd == 0, su = P.en >= 3 * cBAR;
        if (Sim::cancancel(P)) {
            add(Plan(C_STAND, 30));
            const bool gr = gnd(P);
            if (P.st == S_L1 || P.st == S_L2) { add(Plan(C_L1)); add(Plan(C_HEAVY)); add(Plan(C_UPPER)); for (int d : {1, 2, 4}) add(wait_(d, C_L1)); add(wait_(3, C_HEAVY)); }
            if (P.st == S_AIRL) { add(Plan(C_AIRH)); add(Plan(C_SLAM)); add(wait_(2, C_AIRH)); }
            if (P.st == S_UPPER && P.hit == 1) { add(Plan(C_JUMPF)); add(Plan(C_JUMPN)); }
            if (sk && (gr || Sim::airok(P.skill, false))) { add(Plan(C_SKILL)); for (int d : {1, 2, 3, 5, 8}) add(wait_(d, C_SKILL)); }
            if (su && (gr || Sim::airok(P.skill, true))) { add(Plan(C_SUPER)); for (int d : {1, 3, 6}) add(wait_(d, C_SUPER)); }
            return;
        }
        if (P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) {
            add(Plan(C_GUARD, 8)); add(Plan(C_BURST)); add(Plan(C_L1)); add(Plan(C_JUMPB));
            return;
        }
        if (P.plat == -2) {
            for (int m : {C_FWD, C_STAND, C_BACK}) { add(Plan(m, 24)); add(Plan(m, 10)); for (int d : {2, 4, 7, 10}) { add(Plan(m, d).then(C_AIRL)); } add(Plan(m, 4).then(C_SLAM)); add(Plan(m, 8).then(C_SLAM)); }
            add(Plan(C_AIRL)); add(Plan(C_AIRH)); add(Plan(C_SLAM)); add(Plan(C_AIRL).rev()); add(Plan(C_FWD, 4).then(C_AIRH));
            if (!P.jumps) { add(Plan(C_J2F)); add(Plan(C_J2N)); add(Plan(C_J2B)); add(Plan(C_FWD, 6).then(C_J2F)); }
            if (sk && Sim::airok(P.skill, false)) { add(Plan(C_SKILL)); add(Plan(C_FWD, 4).then(C_SKILL)); if (adx < 1500) add(Plan(C_SKILL).rev()); }
            if (su && Sim::airok(P.skill, true)) add(Plan(C_SUPER));
            return;
        }
        // 多人局：另一侧也有敌人贴身
        if (n > 2) {
            const int d0 = ex >= P.x ? 1 : -1; bool bk = false;
            for (int j = 0; j < n; ++j) if (!own(j) && j != tgt0) { const FP& q = hist[j][histUpto[j]]; if (q.st != S_KO && (q.x - P.x) * d0 < 0 && ab(q.x - P.x) < 1900 && ab(q.y - P.y) < 1200) bk = true; }
            if (bk) { add(Plan(C_L1).rev()); add(Plan(C_HEAVY).rev()); add(Plan(C_GUARD, 8).rev()); if (P.en >= cBAR && P.scd == 0) add(Plan(C_SKILL).rev()); }
        }
        // 地上
        add(Plan(C_POL)); add(Plan(C_STAND, 8)); add(Plan(C_STAND, 20)); add(Plan(C_FWD, 6)); add(Plan(C_FWD, 14)); add(Plan(C_BACK, 8)); add(Plan(C_BACK, 16)); add(Plan(C_GUARD, 6)); add(Plan(C_GUARD, 16));
        add(Plan(C_JUMPF)); add(Plan(C_JUMPN)); add(Plan(C_JUMPB));
        if (P.plat >= 0) { add(Plan(C_DROP)); Plan q(C_DROP); q.then(C_FWD, 10); add(q); }
        if (P.dcd == 0) { add(Plan(C_DASHF)); add(Plan(C_DASHB)); if (adx < 5500) { add(Plan(C_DASHF).then(C_L1)); add(Plan(C_DASHF).then(C_THROW)); } add(Plan(C_STAND, 1).then(C_DASHF)); add(Plan(C_STAND, 2).then(C_DASHB)); }
        const bool lvl = ab(dy) < 900;
        if (lvl && adx < 2600) {
            add(Plan(C_L1)); add(Plan(C_HEAVY)); add(Plan(C_UPPER)); add(Plan(C_THROW));
            for (int d : {1, 2, 4}) { add(Plan(C_FWD, d).then(C_L1)); add(Plan(C_STAND, d).then(C_L1)); }
            add(Plan(C_FWD, 3).then(C_THROW)); add(Plan(C_FWD, 6).then(C_L1)); add(Plan(C_STAND, 3).then(C_THROW)); add(Plan(C_GUARD, 3).then(C_L1)); add(Plan(C_GUARD, 6).then(C_L1)); add(Plan(C_GUARD, 8).then(C_THROW)); add(Plan(C_BACK, 4).then(C_HEAVY));
            add(Plan(C_FWD, 3).then(C_HEAVY)); add(Plan(C_BACK, 5).then(C_L1));
            if (adx < 1300) { add(Plan(C_L1).rev()); add(Plan(C_GUARD, 6).rev()); }
        } else if (lvl && adx < 5200) { add(Plan(C_FWD, 10).then(C_L1)); add(Plan(C_FWD, 8).then(C_HEAVY)); }
        if (ab(dy) < 3600 && adx < 4200) { add(Plan(C_JUMPF).then(C_FWD, 5).then(C_AIRL)); add(Plan(C_JUMPF).then(C_FWD, 9).then(C_AIRL)); add(Plan(C_JUMPF).then(C_FWD, 14).then(C_AIRL)); add(Plan(C_JUMPF).then(C_FWD, 12).then(C_SLAM)); add(Plan(C_JUMPN).then(C_FWD, 8).then(C_AIRL)); if (par.lowSlam) { add(Plan(C_JUMPF).then(C_FWD, 5).then(C_SLAM)); add(Plan(C_JUMPF).then(C_FWD, 8).then(C_SLAM)); add(Plan(C_JUMPN).then(C_STAND, 6).then(C_SLAM)); } }
        if (dy > 1200) { add(Plan(C_JUMPF).then(C_FWD, 11).then(C_J2F)); add(Plan(C_JUMPN).then(C_FWD, 11).then(C_J2F)); add(Plan(C_JUMPB).then(C_STAND, 11).then(C_J2F)); }
        if (sk) { add(Plan(C_SKILL)); for (int d : {2, 5, 9}) { add(Plan(C_STAND, d).then(C_SKILL)); } add(Plan(C_FWD, 4).then(C_SKILL)); add(Plan(C_BACK, 5).then(C_SKILL)); if (Sim::airok(P.skill, false)) add(Plan(C_JUMPN).then(C_STAND, 6).then(C_SKILL)); if (P.skill == K_MINE) add(Plan(C_SKILL).rev()); }
        if (su) { add(Plan(C_SUPER)); for (int d : {2, 5}) add(Plan(C_STAND, d).then(C_SUPER)); add(Plan(C_FWD, 5).then(C_SUPER)); }
    }
    static Plan wait_(int d, int c) { Plan p(C_POL); p.s[0].code = C_STAND; p.s[0].dur = (unsigned char)d; p.s[0].rev = 2; p.n = 1; p.then(c); return p; }

    // ---------------- 决策 ----------------
    FA think(const Obs& o) {
        const FP& P = hist[me][t];
        FA none = mk(0, 0, 0, 0);
        if (P.st == S_KO) return none;
        const bool bst = (P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd && P.en >= cBAR && P.combo >= 1;
        if (!freest(P) && !Sim::cancancel(P) && !bst) return none;
        // 选目标
        tgt0 = -1; I bd = 0;
        for (int j = 0; j < n; ++j) if (!own(j)) {
            const FP& q = hist[j][histUpto[j]];
            if (q.st == S_KO) continue;
            const I d = ab(q.x - P.x) + ab(q.y - P.y) * 3 / 2 + q.hp / 2 * (n > 2);
            if (tgt0 < 0 || d < bd) tgt0 = j, bd = d;
        }
        if (tgt0 < 0) return none;
        ++totDec;
        buildScen(o, n == 2 ? par.S : par.SF);
        if (nsc == 0) return none;
        const FP& V = hist[tgt0][histUpto[tgt0]];
        gen(P, V);
        int contIdx = -1;
        if (havePrev && prevT == t - 1 && !Sim::cancancel(P) && !bst) {
            Plan q = prevPlan;
            if (is_hold(q.s[0].code) && q.s[0].dur > 1) --q.s[0].dur;
            else { for (int i = 0; i + 1 < q.n; ++i) q.s[i] = q.s[i + 1]; if (q.n > 0) --q.n; }
            if (q.n > 0 && q.s[0].code != C_POL) { contIdx = (int)cand.size(); cand.push_back(q); }
        }
        contI = contIdx;
        const int np = (int)cand.size();
        struct Res { int i; double sum, w, mnv; FA f; double sc; };
        std::vector<Res> R((size_t)np);
        for (int i = 0; i < np; ++i) R[(size_t)i] = {i, 0, 0, 1e9, none, 0};
        // 场景顺序打散
        std::vector<int> ord((size_t)nsc); for (int i = 0; i < nsc; ++i) ord[(size_t)i] = i;
        std::sort(ord.begin(), ord.end(), [&](int a, int b) { return hsh((uint32_t)(a * 77 + t)) < hsh((uint32_t)(b * 77 + t)); });
        std::vector<std::vector<float>> val((size_t)np, std::vector<float>((size_t)nsc, 0.f));
        std::vector<double> col((size_t)nsc), tw((size_t)nsc), pw((size_t)np);
        int done = 0, act = np;
        int batch = par.bat ? par.bat : mx_(3, nsc / 6);
        bool out = false;
        while (done < nsc && !out) {
            const int e = mn(nsc, done + batch);
            for (int r = 0; r < act && !out; ++r) {
                Res& q = R[(size_t)r];
                for (int k = done; k < e; ++k) {
                    const Scen& z = sc[(size_t)ord[(size_t)k]];
                    const float v = rollout(z, cand[(size_t)q.i], ord[(size_t)k]);
                    val[(size_t)q.i][(size_t)k] = v;
                    q.sum += v * z.wt; q.w += z.wt; q.mnv = std::min(q.mnv, (double)v);
                }
                q.f = first;
                if (el() > par.budget) out = true;
            }
            if (out) break;
            done = e;
            // 近似均衡：我方计划按得分软选（p），对手场景按“对他更有利”倾斜（q），来回迭代几次
            for (int r = 0; r < act; ++r) pw[(size_t)r] = 1.0 / act;
            for (int k2 = 0; k2 < done; ++k2) tw[(size_t)k2] = sc[(size_t)ord[(size_t)k2]].wt;
            for (int it = 0; it < par.iters; ++it) {
                if (it > 0 || par.p0) {
                    double best = -1e9;
                    for (int r = 0; r < act; ++r) { score(R[(size_t)r], val, tw, done); best = std::max(best, R[(size_t)r].sc); }
                    double sp = 0;
                    for (int r = 0; r < act; ++r) { const double e1 = std::exp((R[(size_t)r].sc - best) / par.tau); pw[(size_t)r] = it > 1 ? 0.5 * pw[(size_t)r] + 0.5 * e1 : e1; sp += pw[(size_t)r]; }
                    for (int r = 0; r < act; ++r) pw[(size_t)r] /= sp;
                }
                double avg = 0, wsm = 0;
                for (int k2 = 0; k2 < done; ++k2) {
                    double cs = 0; for (int r = 0; r < act; ++r) cs += pw[(size_t)r] * val[(size_t)R[(size_t)r].i][(size_t)k2];
                    col[(size_t)k2] = cs; const double ww = sc[(size_t)ord[(size_t)k2]].wt; avg += cs * ww; wsm += ww;
                }
                avg /= wsm > 0 ? wsm : 1;
                for (int k2 = 0; k2 < done; ++k2) tw[(size_t)k2] = sc[(size_t)ord[(size_t)k2]].wt * std::exp(std::min(2.0, std::max(-2.0, -(n == 2 ? par.tilt : par.tiltF) * (col[(size_t)k2] - avg))));
            }
            for (int r = 0; r < act; ++r) score(R[(size_t)r], val, tw, done);
            std::sort(R.begin(), R.begin() + act, [](const Res& a, const Res& b) { return a.sc > b.sc; });
            act = mx_(par.minAct, (int)(act * 0.6));
            act = mn(act, np);
        }
        if (done == 0) { for (int r = 0; r < act; ++r) R[(size_t)r].sc = R[(size_t)r].w > 0 ? R[(size_t)r].sum / R[(size_t)r].w : -1e9; std::sort(R.begin(), R.end(), [](const Res& a, const Res& b) { return a.sc > b.sc; }); }
        int bi = 0;
        if (par.mix > 0 && done > 0) {  // 按得分软随机，避免被对手摸清
            uint32_t rr = hsh((uint32_t)(t * 2654435761u + (uint32_t)P.x * 31u + (uint32_t)V.x));
            double sp = 0; const int m = mn(act, 6);
            for (int r = 0; r < m; ++r) sp += std::exp((R[(size_t)r].sc - R[0].sc) / par.mix);
            double u = (double)(rr % 10007) / 10007.0 * sp;
            for (int r = 0; r < m; ++r) { u -= std::exp((R[(size_t)r].sc - R[0].sc) / par.mix); if (u <= 0) { bi = r; break; } }
        }
        const Res& b = R[(size_t)bi];
        prevPlan = cand[(size_t)b.i]; prevCode = prevPlan.s[0].code; havePrev = true; prevT = t;
        return b.f;
    }
    template <class R> void score(R& q, const std::vector<std::vector<float>>& val, const std::vector<double>& tw, int done) {
        const std::vector<float>& vv = val[(size_t)q.i];
        double m = 0, w = 0, v = 0;
        for (int k = 0; k < done; ++k) m += vv[(size_t)k] * tw[(size_t)k], w += tw[(size_t)k];
        if (w <= 0) w = 1;
        m /= w;
        for (int k = 0; k < done; ++k) { const double d = vv[(size_t)k] - m; if (d < 0) v -= d * tw[(size_t)k]; }
        q.sc = m - par.robust * v / w + (q.i == contI ? par.stick + par.cont : (cand[(size_t)q.i].s[0].code == prevCode ? par.stick : 0.f));
    }

    FA decide(const Obs& o) {
        t0 = std::chrono::steady_clock::now();
        t = (int)o.t;
        const int tb = t >= 6 ? t - 6 : 0;
        for (int j = 0; j < n; ++j) {
            const int at = own(j) ? t : tb;
            FP a; fromP(a, o.p[j]);
            if (histUpto[j] >= 0 && at > 0) {
                const FP& b = hist[j][histUpto[j]];
                if (a.hp < b.hp) {
                    int k = -1; I bd = 0;
                    for (int q = 0; q < n; ++q) if (q != j) {
                        const FP& z = hist[q][mn(at, mx_(0, histUpto[q]))];
                        if (z.st == S_KO) continue;
                        I d = ab(z.x - a.x) + ab(z.y - a.y); if (z.hit == 1 || z.st == S_SUPER) d -= 3000;
                        if (S.tm[q] == S.tm[j]) d += 4000;
                        if (k < 0 || d < bd) k = q, bd = d;
                    }
                    if (k >= 0) lastBy[j] = k;
                }
            }
            a.last = lastBy[j];
            if (a.st == S_KO) a.dead = (histUpto[j] >= 0 && hist[j][histUpto[j]].st == S_KO) ? hist[j][histUpto[j]].dead : at + 1;
            hist[j][at] = a; histUpto[j] = at;
            if (!own(j) && t > 6) learn(j);
        }
        curObj.clear();
        OB& ob = ownObj[(size_t)t]; ob.n = 0;
        for (auto& q : o.objs) if (own((int)q.owner)) { const FO f = fromO(q); curObj.push_back(f); if (ob.n < 12) ob.o[ob.n++] = f; }
        const FA a = think(o);
        myAct[t] = a;
        return a;
    }
};
// ====================================================================
// 第四部分：外壳（选技能、台词、消息）
// ====================================================================
#ifndef MYSKILL
#define MYSKILL K_BLINK
#endif
struct Bot {
    Brain* b = nullptr;
    const GameInfo* g = nullptr;
    int koSeen = 0;
    int choose_skill(const GameInfo& gi) { (void)gi; return MYSKILL; }
    void init(const GameInfo& gi) { if (!b) b = new Brain(); g = &gi; b->init(gi); }
    static int len(const std::string& s) { int k = 0; for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++k; return k; }
    Action decide(const Obs& o) {
        const FA f = b->decide(o);
        Action a; a.mx = f.mx; a.my = f.my; a.act = f.act; a.face = f.face;
        talk(o, a);
        return a;
    }
    // ---------------- 台词与消息（不影响战斗） ----------------
    void talk(const Obs& o, Action& a) {
        const int me = o.seat, mode = (int)g->cf.mode, boss = g->boss();
        const i64 t = o.t;
        const int k = b->tgt0 >= 0 ? b->tgt0 : o.nearest();
        if (mode == 2 && k >= 0 && !o.ally(k)) { Message m; m.intent = 1; m.side = 0; m.target = k; a.msg = m; }
        if (t == 0) {
            if (mode == 2 && boss == me) a.say = "一起上吧，我赶时间";
            else if (mode == 2) a.say = boss >= 0 ? "围住他，别打到自己人" : "你攻左路，我攻右路";
            else if (g->n > 2) a.say = "六步之后的你们，我都看见了";
            else a.say = "你的下一步，我已推演过";
            a.last_words = "算漏了一步……就一步";
        } else if (t == 1) {
            a.victory = mode == 2 ? (boss == me ? "人多，只是靶子多" : "这一局，大家都有份") : "千般变化，皆在我推演之中";
        } else {
            if (a.act == A_SUPER) a.say = "六步之前，你已经输了";
            else if (k >= 0 && o.p[k].hp <= 260) a.say = t % 2 ? "落子无悔，承让" : "这一刀，昨天就算好了";
            if (t == 2 && mode != 2 && g->n == 2 && k >= 0) {
                const std::string nm = g->name[k], v = nm + "，你的未来我看过";
                if (len(v) <= 20 && nm != "P" + std::to_string(k)) a.victory = v;
            }
        }
    }
};
}  // namespace
FIGHT_MAIN(Bot)
