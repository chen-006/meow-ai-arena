// Claude Opus - team 4. Dynamic striker / sweeper with kick search via exact ball prediction.
#include "soccer.hpp"
#include <bits/stdc++.h>
using namespace std;
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
typedef long long ll;
#ifndef RRV
#define RRV 440
#endif
#ifndef AOFF
#define AOFF 120
#endif
#ifndef BACKX
#define BACKX 3500
#endif
#ifndef SHOTB
#define SHOTB 1200
#endif
#ifndef PVW
#define PVW 450
#endif
#ifndef MARG
#define MARG 15
#endif
#ifndef LOSEB
#define LOSEB 1000
#endif
#ifndef SUPP
#define SUPP 0
#endif
#ifndef KOSHOT
#define KOSHOT 0
#endif
#ifndef NOTALK_KEEP
#define NOTALK_KEEP 1
#endif
#ifndef ORR
#define ORR 430
#endif
#ifndef BACKMAX
#define BACKMAX 99999
#endif
#ifndef MOCK
#define MOCK 0
#endif
#ifndef MBIAS
#define MBIAS 0
#endif
#ifndef PCB
#define PCB 0.25
#endif
#ifndef PDB
#define PDB 0.35
#endif
#ifndef FINEK
#define FINEK 0
#endif
#ifndef KEEPNC
#define KEEPNC 1
#endif
#ifndef KAGG
#define KAGG 1
#endif
#ifndef KMM
#define KMM 20
#endif
#ifndef NC_MIN
#define NC_MIN 1600.0
#endif
#ifndef NC_MAX
#define NC_MAX 2000.0
#endif
#ifndef DEEPOPP
#define DEEPOPP 0
#endif
#ifndef KPH
#define KPH 15
#endif
#ifndef KALW
#define KALW 0
#endif
#ifndef KDEEP
#define KDEEP 2500
#endif
#ifndef KAGG2
#define KAGG2 0
#endif
#ifndef KP_F
#define KP_F 0.3
#endif
#ifndef KP_MIN
#define KP_MIN 1300.0
#endif
#ifndef KP_MAX
#define KP_MAX 2600.0
#endif
#ifndef KP_GX
#define KP_GX -600
#endif

static soccer::Config CF;
struct PV { ll x, y, vx, vy, cd; };

static const int NP = 90;    // prediction horizon
static double D[NP + 2];     // max distance covered from rest after k steps of full accel
static double S[NP + 2];     // drift multiplier of initial velocity after k steps
static int IDX = 0;

static void init_tables() {
    double v = 0, p = 0;
    D[0] = 0;
    S[0] = 0;
    double s = 0, f = 1;
    for (int k = 1; k <= NP + 1; ++k) {
        v += 40; p += v; v *= 0.9;
        D[k] = p;
        s += f; f *= 0.9;
        S[k] = s;
    }
}

// can player reach point (tx,ty) within radius R at step k (k steps from now)?
static inline bool reach(const PV& p, double tx, double ty, int k, double R) {
    double ex = p.x + p.vx * S[k], ey = p.y + p.vy * S[k];
    double dx = tx - ex, dy = ty - ey;
    double r = D[k] + R;
    return dx * dx + dy * dy <= r * r;
}

// pos at step k (k=0 current)
static inline void bpos(const vector<soccer::BallPt>& v, ll bx, ll by, int k, double& x, double& y) {
    if (k == 0 || v.empty()) { x = bx; y = by; return; }
    int i = min<int>(k - 1, (int)v.size() - 1);
    x = v[i].x; y = v[i].y;
}

// first step k>=kmin at which player can reach ball along trajectory
static int first_reach(const PV& p, const vector<soccer::BallPt>& tr, ll bx, ll by, int kmin, int kmax, double R) {
    for (int k = kmin; k <= kmax; ++k) {
        double x, y;
        bpos(tr, bx, by, k, x, y);
        if (reach(p, x, y, k, R)) return k;
    }
    return 999;
}

static double posval(double x, double y) {
    double v = x / 12000.0;
    double cy = fabs(y - 4000) / 4000.0;
    if (x > 8000) v += PCB * (1 - cy) * (x - 8000) / 4000.0;
    if (x < 4000) v -= PDB * (1 - cy) * (4000 - x) / 4000.0;
    return v;
}

int main() {
    ios::sync_with_stdio(false);
    string magic; ll ver;
    ll W, H, GOAL, CH, RP, RB, AM, PFN, PFD, BFN, BFD, KM, KR, KC, a1, a2, a3, a4, a5, a6, ST, STL, MM, STEP_MS, FIRST_MS;
    if (!(cin >> magic >> ver)) return 0;
    cin >> W >> H >> GOAL >> CH >> RP >> RB >> AM >> PFN >> PFD >> BFN >> BFD >> KM >> KR >> KC;
    cin >> a1 >> a2 >> a3 >> a4 >> a5 >> a6 >> ST >> STL >> MM;
    ll idx; cin >> idx >> STEP_MS >> FIRST_MS;
    IDX = (int)idx;
    init_tables();

    const int NA = FINEK ? 180 : 120;
    vector<pair<double,double>> dirs;
    for (int i = 0; i < NA; ++i) { double a = 2 * M_PI * i / NA; dirs.push_back({cos(a), sin(a)}); }
    vector<int> powers = FINEK ? vector<int>{800, 700, 600, 500, 400, 320, 250, 180, 120} : vector<int>{800, 620, 450, 300, 180};

    ll T, LEFT, MY, OPP, MATE;
    ll bx, by, bvx, bvy;
    PV pl[4];
    vector<soccer::BallPt> tr, ktr;
    bool mateTalks = false;
    bool cloneMate = true;
    while (cin >> T >> LEFT >> MY >> OPP >> MATE >> bx >> by >> bvx >> bvy) {
        for (auto& p : pl) cin >> p.x >> p.y >> p.vx >> p.vy >> p.cd;
        PV& me = pl[0];
        PV& mate = pl[1];

        int gTr = soccer::predict_ball(CF, bx, by, bvx, bvy, NP, tr);
        const double R = RRV;
        int KM_ = gTr ? (int)tr.size() - 1 : NP;
        int tMe = first_reach(me, tr, bx, by, 0, KM_, R);
        int tMateCalc = first_reach(mate, tr, bx, by, 0, KM_, R);
        int tOpp = min(first_reach(pl[2], tr, bx, by, 0, KM_, R), first_reach(pl[3], tr, bx, by, 0, KM_, R));
        int tMate = tMateCalc;
        if (T > 0 && MATE < 255) tMate = (int)MATE - 1;
        if (T > 0 && MATE == 255) tMate = max(tMateCalc, 200);

        if (MATE != 0) mateTalks = true;
        if (T > 0 && MATE != 0 && MATE != 1 && MATE != 255) cloneMate = false;
        bool attack;
        if ((NOTALK_KEEP && T >= 4 && !mateTalks) || (KEEPNC && T >= 4 && !cloneMate)) {
            // mate ignores protocol (likely a pure chaser): I keep goal, attack only when clearly first
            attack = (tMe < tMateCalc - 1 && tMe <= tOpp) || (bx < KDEEP && tMe <= tMateCalc + 2 && tMe <= tOpp + DEEPOPP) || (KAGG && tMe + KAGG2 <= tOpp && tMe <= tMateCalc + KMM);
        } else {
          if (cloneMate && IDX == 1 && T > 0) {
            attack = (MATE == 255);
          } else {
            tMate = tMateCalc + (cloneMate ? 0 : MBIAS);
            bool iBack = me.x < mate.x - 150 || (llabs(me.x - mate.x) <= 150 && IDX == 1);
            int tBack = iBack ? tMe : tMate, tFront = iBack ? tMate : tMe;
            const PV& back = iBack ? me : mate;
            double bkx = back.x;
            (void)bkx;
            // back player chases only if it clearly wins the race or ball is deep in our half
            bool backAttacks = (tBack < tFront - 1 && (tBack <= tOpp || bx < BACKX)) || (bx < 2500 && tBack <= tFront + 2);
            double bxa, bya; bpos(tr, bx, by, min(tBack, NP), bxa, bya);
            if (bxa > BACKMAX && tFront < 999) backAttacks = false;
            attack = iBack ? backAttacks : !backAttacks;
          }
        }
        if (MOCK) {
            int eMe = tMe > NP ? 255 : tMe;
            int eM = (int)MATE;
            bool ko = bvx == 0 && bvy == 0 && me.vx == 0 && me.vy == 0 && mate.vx == 0 && mate.vy == 0;
            if (T == 0 || ko) attack = IDX == 0;
            else if (eMe < eM - 2) attack = true;
            else if (eM < eMe - 2) attack = false;
            else {
                double d1 = hypot(double(bx - me.x), double(by - me.y)), d2 = hypot(double(bx - mate.x), double(by - mate.y));
                attack = d1 < d2 || (d1 == d2 && IDX == 0);
            }
        }
        ll ax = 0, ay = 0, kx = 0, ky = 0;
        double ddx = bx - me.x, ddy = by - me.y;
        bool inReach = me.cd == 0 && ddx * ddx + ddy * ddy <= KR * KR;
        bool mateReach = mate.cd == 0 && (bx - mate.x) * (bx - mate.x) + (by - mate.y) * (by - mate.y) <= KR * KR;

        bool mateFar = (bx - mate.x) * (bx - mate.x) + (by - mate.y) * (by - mate.y) > 1000LL * 1000;
        if (MOCK && !attack && !(bx < 3500 || mateFar)) inReach = false;
        if (inReach && (attack || !mateReach || (KALW && !cloneMate))) {
            double best = -1e18; ll bkx = 0, bky = 0;
            vector<pair<ll,ll>> cand;
            for (int pw : powers) for (auto& d : dirs) cand.push_back({llround(d.first * pw), llround(d.second * pw)});
            for (int gy = 3200; gy <= 4800; gy += 100) {
                double dx = 12000 - bx, dy = gy - by, l = hypot(dx, dy);
                if (l > 1) cand.push_back({llround(dx / l * 800), llround(dy / l * 800)});
            }
            {
                for (auto& cc : cand) {
                    ll cx = cc.first, cy = cc.second; int pw = (int)hypot((double)cx, (double)cy);
                    int g = soccer::predict_ball(CF, bx, by, cx, cy, NP, ktr);
                    double val;
                    int gstep = g ? (int)ktr.size() : NP;
                    int to = min(first_reach(pl[2], ktr, bx, by, 1, gstep, ORR), first_reach(pl[3], ktr, bx, by, 1, gstep, ORR));
                    if (g == 1 && to > gstep) {
                        val = 1e6 - gstep * 100 + pw;
                    } else if (g == -1 && to > gstep) {
                        val = -1e7;
                    } else {
                        int lim = g ? gstep - 1 : NP;
                        int tm = first_reach(me, ktr, bx, by, 6, lim, R);
                        int tq = first_reach(mate, ktr, bx, by, 1, lim, R);
                        int tu = min(tm, tq);
                        double x, y;
                        if (tu < to) {
                            bpos(ktr, bx, by, tu, x, y);
                            val = 1000 + PVW * posval(x, y) + MARG * min(to - tu, 20);
                            if (g == 1) val += 300;
                        } else {
                            bpos(ktr, bx, by, min(to, NP), x, y);
                            val = -1000 + PVW * posval(x, y) - MARG * min(tu - to, 20);
                            if (g == 1) val += SHOTB;
                            if (g == -1) val -= 5000;
                        }
                    }
                    if (val > best) { best = val; bkx = cx; bky = cy; }
                }
            }
            kx = bkx; ky = bky;
            if (MOCK && kx < 100) { kx = 700; ky = 0; }
            if (MOCK && bvx == 0 && bvy == 0 && me.vx == 0 && me.vy == 0 && mate.vx == 0 && mate.vy == 0) { kx = 560; ky = by > 4000 ? 572 : -572; }
            bool kickoff = bx == 6000 && bvx == 0 && bvy == 0 && me.vx == 0 && me.vy == 0 && mate.vx == 0 && mate.vy == 0;
            if (KOSHOT && kickoff) {
                int bestTo = -1000000000;
                for (int gy = 3150; gy <= 4850; gy += 50) {
                    double dx = 12000 - bx, dy = gy - by, l = hypot(dx, dy);
                    ll cx = llround(dx / l * 800), cy = llround(dy / l * 800);
                    int g = soccer::predict_ball(CF, bx, by, cx, cy, NP, ktr);
                    if (g != 1) continue;
                    int gstep = (int)ktr.size();
                    // slack: how much later than needed an opponent would reach
                    int to = 0;
                    double worst = 1e18;
                    for (int q = 2; q < 4; ++q)
                        for (int k = 1; k < gstep; ++k) {
                            double x, y; bpos(ktr, bx, by, k, x, y);
                            double ex = pl[q].x + pl[q].vx * S[k], ey = pl[q].y + pl[q].vy * S[k];
                            double m = hypot(x - ex, y - ey) - D[k] - 430;
                            worst = min(worst, m);
                        }
                    to = (int)worst;
                    if (to > bestTo) { bestTo = to; kx = cx; ky = cy; }
                }
            }
        }

        double tx, ty;
        bool kickedNow = (kx || ky);
        if (attack) {
            vector<soccer::BallPt>* use = &tr;
            int k;
            if (kickedNow) {
                int gk = soccer::predict_ball(CF, bx, by, kx, ky, NP, ktr);
                use = &ktr;
                k = first_reach(me, ktr, bx, by, 6, gk ? (int)ktr.size() - 1 : NP, R);
                if (k > NP) k = gk ? max(1, (int)ktr.size() - 2) : NP;
            } else {
                k = tMe;
                if (k > NP) k = gTr ? max(1, (int)tr.size() - 2) : NP;
            }
            if (k > NP) k = NP;
            double x, y;
            bool losing = !kickedNow && LOSEB > 0 && tOpp < NP && tMe > tOpp + 1;
            if (losing) k = min(tOpp, NP);
            bpos(*use, bx, by, k, x, y);
            double gx = 0 - x, gy = 4000 - y, gl = hypot(gx, gy);
            double off = losing ? LOSEB : AOFF;
            if (gl > 1) { x += gx / gl * off; y += gy / gl * off; }
            int kk = max(k, 1);
            double ex = me.x + me.vx * S[kk], ey = me.y + me.vy * S[kk];
            tx = me.x + (x - ex); ty = me.y + (y - ey);
        } else {
            double x, y;
            int k = min(tOpp, KPH);
            if (gTr) k = min(k, max(0, (int)tr.size() - 2));
            bpos(tr, bx, by, k, x, y);
            double gx = KP_GX, gy = 4000;
            double vx = x - gx, vy = y - gy, L = hypot(vx, vy);
            double want = cloneMate ? min(max(L * KP_F, KP_MIN), KP_MAX) : min(max(L * KP_F, NC_MIN), NC_MAX);
            if (SUPP > 0 && min(tMe, tMate) + 3 < tOpp && x > 5000) want = max(want, min(L - SUPP, 6000.0));
            double px = gx + vx / max(L, 1.0) * want, py = gy + vy / max(L, 1.0) * want;
            if (px < 450) px = 450;
            // if ball heading into our goal, go block the trajectory
            int dk = 6;
            if (gTr == -1) {
                int kb = first_reach(me, tr, bx, by, 0, (int)tr.size() - 1, 300);
                if (kb > NP) kb = max(0, (int)tr.size() - 2);
                bpos(tr, bx, by, kb, px, py);
                dk = max(1, min(kb, 8));
            }
            double ex = me.x + me.vx * S[dk], ey = me.y + me.vy * S[dk];
            tx = me.x + (px - ex); ty = me.y + (py - ey);
        }
        double dx = tx - me.x, dy = ty - me.y, dl = hypot(dx, dy);
        if (dl > 1) {
            double sc = 40.0;
            if (!attack && dl < 200) sc = 40.0 * dl / 200;
            ax = llround(dx / dl * sc); ay = llround(dy / dl * sc);
        }
        int msg = MOCK ? (tMe > NP ? 255 : tMe) : (attack ? 1 : 255);
        cout << ax << ' ' << ay << ' ' << kx << ' ' << ky << ' ' << msg << '\n' << flush;
    }
    return 0;
}
