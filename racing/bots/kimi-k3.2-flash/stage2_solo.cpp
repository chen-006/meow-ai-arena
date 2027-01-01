#pragma GCC optimize("O3")
#pragma GCC target("avx2,fma")
#include <cstdio>
#include <cmath>
#include <cstring>
#include <chrono>
#include <algorithm>
#include <cstdint>

namespace soloeng {
constexpr double PI = 3.14159265358979323846;
constexpr double COS18 = 0.9510565162951536, SIN18 = 0.30901699437494745;
constexpr int SHIELD = -1, BOOST = 650;

struct V { double x, y; };
inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y}; }
inline V operator*(V a, double k) { return {a.x * k, a.y * k}; }
inline double dot(V a, V b) { return a.x * b.x + a.y * b.y; }
inline double cross(V a, V b) { return a.x * b.y - a.y * b.x; }
inline double len2(V a) { return a.x * a.x + a.y * a.y; }
inline V unit(V a) { double l2 = len2(a); double inv = 1.0 / std::sqrt(l2 > 1e-20 ? l2 : 1e-20); return {a.x * inv, a.y * inv}; }

struct Pod {
    double x, y, vx, vy, ux, uy;
    int passed, cd, boost;
    double done, lastLeg, passBonus;
};

struct Track {
    int n = 0, need = 0;
    V cp[16];
    double cum[80];
    void init(const V* cps, int n_, int laps) {
        n = n_; need = laps * n;
        for (int i = 0; i < n; i++) cp[i] = cps[i];
        cum[0] = 0;
        for (int k = 1; k <= need + 2; k++) {
            double dx = cp[k % n].x - cp[(k - 1) % n].x, dy = cp[k % n].y - cp[(k - 1) % n].y;
            cum[k] = cum[k - 1] + std::sqrt(dx * dx + dy * dy);
        }
    }
};

struct Sim {
    const Track* tr;
    Pod q[4];
    int teamAge[2];
    int turn, baseTurn;
    double imp01;

    static inline bool segCircle(V move, V rel) {
        const double c = len2(rel) - 360000.;
        if (c < 0) return true;
        const double d = dot(move, rel);
        if (d <= 0) return false;
        const double l = len2(move);
        return d < l ? d * d > c * l : l - 2 * d + c < 0;
    }
    inline int teamOf(int i) const { return i >> 1; }
    inline bool expired(int k) const {
        bool any = q[2 * k].passed > 0 || q[2 * k + 1].passed > 0;
        return teamAge[k] >= (any ? 101 : 100);
    }
    inline void check(int i, V from, double t0, double t1, double earlCoef) {
        Pod& p = q[i];
        V tv = tr->cp[(p.passed + 1) % tr->n];
        V d = tv - from, m = {p.x - from.x, p.y - from.y};
        if (!segCircle(m, d)) return;
        const double c = len2(d) - 360000., b = dot(m, d);
        double disc = b * b - len2(m) * c;
        const double f = c <= 0 ? 0 : c / (b + std::sqrt(disc > 0 ? disc : 0));
        const double when = turn - 1 + t0 + (t1 - t0) * f;
        int stepIdx = turn - baseTurn - 1;
        p.passBonus += (earlCoef - stepIdx) * 150.0;
        ++p.passed;
        teamAge[teamOf(i)] = 0;
        if (p.passed == tr->need) p.done = when;
        if (p.passed == tr->need - 1) p.lastLeg = when;
    }
    static inline double hitT(V d, V v, double top) {
        const double b = dot(d, v), c = len2(d) - 640000.;
        if (c < -.0001) return 0;
        if (b >= 0) return 2;
        if (c <= 0) return 0;
        if (c > -2 * b * top) return 2;
        const double a = len2(v), det = b * b - a * c;
        if (det <= 0) return 2;
        const double s = c / (std::sqrt(det) - b);
        return s < top ? s : 2;
    }
    static inline double bounce(Pod& a, Pod& b, bool sa, bool sb) {
        const double dx = a.x - b.x, dy = a.y - b.y;
        const double r2 = dx * dx + dy * dy;
        if (r2 < 1.e-12) return 0;
        const double ma = sa ? .1 : 1., mb = sb ? .1 : 1., inv = 1. / std::sqrt(r2);
        const double f = -(dx * (a.vx - b.vx) + dy * (a.vy - b.vy)) * inv / (ma + mb);
        const double imp = f + (f > 120. ? f : 120.);
        const double s = imp * inv;
        a.vx += dx * s * ma; a.vy += dy * s * ma;
        b.vx -= dx * s * mb; b.vy -= dy * s * mb;
        if (r2 < 640000.00000001) {
            const double z = 400.000005 * inv - .5;
            a.x += dx * z; a.y += dy * z;
            b.x -= dx * z; b.y -= dy * z;
        }
        return imp;
    }

    inline void step(const V* dirW, const int* power, double earlCoef) {
        V dir[4]; bool shield[4];
        imp01 = 0;
        for (int i = 0; i < 4; i++) {
            const Pod& p = q[i];
            V u = {p.ux, p.uy}, z = dirW[i];
            if (!turn || dot(u, z) > COS18) dir[i] = z;
            else { double s = cross(u, z) > 0 ? SIN18 : -SIN18; dir[i] = {COS18 * u.x - s * u.y, s * u.x + COS18 * u.y}; }
        }
        for (int i = 0; i < 4; i++) {
            Pod& p = q[i];
            p.ux = dir[i].x; p.uy = dir[i].y;
            shield[i] = power[i] < 0;
            if (shield[i]) { p.cd = 3; continue; }
            if (p.cd) { --p.cd; continue; }
            int w = power[i];
            if (w == BOOST) { if (p.boost) p.boost = 0; else w = 200; }
            p.vx += p.ux * w; p.vy += p.uy * w;
        }
        ++turn;
        ++teamAge[0]; ++teamAge[1];
        V from[4]; double since[4] = {};
        for (int i = 0; i < 4; i++) from[i] = {q[i].x, q[i].y};
        double left = 1;
        for (int iter = 0;;) {
            double dt = left; int x = -1, y = -1;
            for (int i = 0; i < 3; i++) for (int j = i + 1; j < 4; j++) {
                double t = hitT({q[i].x - q[j].x, q[i].y - q[j].y}, {q[i].vx - q[j].vx, q[i].vy - q[j].vy}, dt);
                if (t < dt) { dt = t; x = i; y = j; }
            }
            for (int i = 0; i < 4; i++) { q[i].x += q[i].vx * dt; q[i].y += q[i].vy * dt; }
            if (x < 0) break;
            double now = 1 - left + dt;
            double imp = bounce(q[x], q[y], shield[x], shield[y]);
            if (x == 0 && y == 1) imp01 += imp;
            check(x, from[x], since[x], now, earlCoef); check(y, from[y], since[y], now, earlCoef);
            from[x] = {q[x].x, q[x].y}; from[y] = {q[y].x, q[y].y}; since[x] = since[y] = now;
            left -= dt;
            if (left <= 1.e-12) break;
            if (++iter > 24) break;
        }
        for (int i = 0; i < 4; i++) {
            Pod& p = q[i];
            p.x = std::floor(p.x + .5); p.y = std::floor(p.y + .5);
            p.vx = std::trunc(.85 * p.vx); p.vy = std::trunc(.85 * p.vy);
            check(i, from[i], since[i], 1, earlCoef);
        }
    }

    inline int result() const {
        double fin[2] = {1e9, 1e9}, leg[2] = {1e9, 1e9};
        for (int i = 0; i < 4; i++) {
            int t = teamOf(i);
            if (q[i].done < fin[t]) fin[t] = q[i].done;
            if (q[i].lastLeg < leg[t]) leg[t] = q[i].lastLeg;
        }
        if (fin[0] < 1e8 || fin[1] < 1e8) return int(fin[0] < fin[1]) - int(fin[1] < fin[0]);
        bool e0 = expired(0), e1 = expired(1);
        if (e0 || e1) return int(e1) - int(e0);
        if (turn >= 500) {
            int b0 = (q[0].passed >= q[1].passed) ? 0 : 1;
            int b1 = (q[2].passed >= q[3].passed) ? 2 : 3;
            if (q[b0].passed != q[b1].passed) return q[b0].passed > q[b1].passed ? 1 : -1;
            if (q[b0].passed == tr->need - 1 && leg[0] != leg[1]) return leg[0] < leg[1] ? 1 : -1;
            double g0 = len2(tr->cp[(q[b0].passed+1)%tr->n] - V{q[b0].x,q[b0].y});
            double g1 = len2(tr->cp[(q[b1].passed+1)%tr->n] - V{q[b1].x,q[b1].y});
            return int(g1 > g0) - int(g1 < g0);
        }
        return 2;
    }
};
} // namespace soloeng

using namespace soloeng;

#ifndef HOR
#define HOR 12
#endif
#ifndef MIDT
#define MIDT 5
#endif
#ifndef VPROJ
#define VPROJ 1.7
#endif
#ifndef EARLCOEF
#define EARLCOEF 14.0
#endif
#ifndef PENB
#define PENB 100.0
#endif
#ifndef PENS
#define PENS 35.0
#endif
#ifndef OWS
#define OWB 1.0
#endif
#ifndef MATEPEN
#define MATEPEN 4.5
#endif
#ifndef BUDGET
#define BUDGET 55.0
#endif
#ifndef FIRSTB
#define FIRSTB 220.0
#endif
#ifndef TEMP0
#define TEMP0 180.0
#endif

static const int MAXH = 32;
static double TCOS[361], TSIN[361];

struct Gene { short t, p; };
struct Plan { Gene g[MAXH]; };

static Track trk;
static int NCP, NEED, turnNo = 0;
static double carUx[2], carUy[2];
static int carCd[2] = {0, 0}, carBoost[2] = {1, 1}, carPassed[2] = {0, 0}, oppPassed[2] = {0, 0}, oppBoost[2] = {1, 1};
static double prevOx[2] = {}, prevOy[2] = {}, prevOvx[2] = {}, prevOvy[2] = {};
static int lastPassObs[2] = {0, 0};
static int gRacerIdx = 0;

static uint64_t rngState = 1234567891011ULL;
static inline uint32_t xrnd() {
    rngState ^= rngState << 13; rngState ^= rngState >> 7; rngState ^= rngState << 17;
    return (uint32_t)(rngState >> 32);
}
static inline int rint(int n) { return (int)(xrnd() % (uint32_t)n); }
static inline double rnd01() { return (xrnd() & 0xFFFFFF) * (1.0 / 16777216.0); }

static inline void oppPursuit(const Sim& s, int i, V& dir, int& pw) {
    const Pod& p = s.q[i];
    V A = trk.cp[(p.passed + 1) % trk.n];
    double dx = A.x - (p.x + 2.5 * p.vx), dy = A.y - (p.y + 2.5 * p.vy);
    double l2 = dx * dx + dy * dy;
    double inv = 1.0 / std::sqrt(l2 > 1e-12 ? l2 : 1e-12);
    dir = {dx * inv, dy * inv};
    double ang = std::atan2(p.ux * dy - p.uy * dx, p.ux * dx + p.uy * dy);
    pw = std::fabs(ang) < 1.6 ? 200 : 20;
    double distC = std::sqrt((A.x - p.x)*(A.x - p.x) + (A.y - p.y)*(A.y - p.y));
    if (p.boost && p.cd == 0 && std::fabs(ang) < 0.16 && distC > 3200.0) pw = BOOST;
}

static inline double valPod(const Pod& p, double w0turn) {
    if (p.passed >= trk.need) return 1500.0 * trk.need + trk.cum[trk.need] + 40000.0 - 3000.0 * (p.done - w0turn);
    int ni = (p.passed + 1) % trk.n;
    double dx = trk.cp[ni].x - (p.x + VPROJ * p.vx), dy = trk.cp[ni].y - (p.y + VPROJ * p.vy);
    return 1500.0 * p.passed + trk.cum[p.passed + 1] - std::sqrt(dx * dx + dy * dy) + p.passBonus;
}

static double evalJoint(const Plan& pa, const Plan& pb, const Sim& w0) {
    Sim s = w0;
    V dirs[4]; int pws[4];
    double w0turn = w0.turn, pen = 0, mateImp = 0;
    Pod midQ[4];
    for (int t = 0; t < HOR; t++) {
        for (int c = 0; c < 2; c++) {
            Gene g = (c == 0 ? pa : pb).g[t];
            V dir;
            if (t == 0) {
                double rad = g.t * (PI / 1800.0);
                double co = std::cos(rad), si = std::sin(rad);
                V z = {s.q[c].ux * co - s.q[c].uy * si, s.q[c].uy * co + s.q[c].ux * si};
                int tx = (int)std::floor(s.q[c].x + z.x * 100000.0 + 0.5);
                int ty = (int)std::floor(s.q[c].y + z.y * 100000.0 + 0.5);
                dir = unit(V{(double)tx - s.q[c].x, (double)ty - s.q[c].y});
            } else {
                dir = {s.q[c].ux * TCOS[g.t + 180] - s.q[c].uy * TSIN[g.t + 180],
                       s.q[c].uy * TCOS[g.t + 180] + s.q[c].ux * TSIN[g.t + 180]};
            }
            dirs[c] = dir; pws[c] = g.p;
            if (g.p == BOOST) pen += PENB; else if (g.p == SHIELD) pen += PENS;
        }
        oppPursuit(s, 2, dirs[2], pws[2]);
        oppPursuit(s, 3, dirs[3], pws[3]);
        s.step(dirs, pws, EARLCOEF);
        mateImp += s.imp01;
        if (t + 1 == MIDT) for (int i = 0; i < 4; i++) midQ[i] = s.q[i];

        int r = s.result();
        if (r != 2) {
            if (r == 1) {
                double fm = (s.q[0].done < 1e8) ? s.q[0].done : 1e9;
                if (s.q[1].done < fm) fm = s.q[1].done;
                return 1e8 - (fm - w0turn) * 1000.0 - pen;
            }
            if (r == -1) {
                double fm = (s.q[2].done < 1e8) ? s.q[2].done : (w0turn + HOR);
                if (s.q[3].done < fm) fm = s.q[3].done;
                return -1e8 + (fm - w0turn) * 1000.0 - pen;
            }
            return -pen;
        }
    }
    double v0 = valPod(s.q[0], w0turn), v1 = valPod(s.q[1], w0turn);
    double v2 = valPod(s.q[2], w0turn), v3 = valPod(s.q[3], w0turn);
    double m0 = valPod(midQ[0], w0turn), m1 = valPod(midQ[1], w0turn);
    double m2 = valPod(midQ[2], w0turn), m3 = valPod(midQ[3], w0turn);
    int rIdx = gRacerIdx, bIdx = 1 - rIdx;
    double teamOpEnd = v2 > v3 ? v2 : v3, teamOpMid = m2 > m3 ? m2 : m3;
    double vr = (rIdx == 0 ? v0 : v1), mr = (rIdx == 0 ? m0 : m1);
    double vb = (bIdx == 0 ? v0 : v1), mb = (bIdx == 0 ? m0 : m1);
    double sc = (vr + 0.25 * mr) + 0.3 * (vb + 0.25 * mb) - OWB * (teamOpEnd + 0.25 * teamOpMid) - MATEPEN * mateImp - pen;
    // keep blocker car off racer's target checkpoint and approach lane
    V tc = trk.cp[(s.q[rIdx].passed + 1) % trk.n];
    const Pod& bp = s.q[bIdx];
    double dcx = bp.x - tc.x, dcy = bp.y - tc.y;
    double dc = std::sqrt(dcx * dcx + dcy * dcy);
    if (dc < 1600.0) sc -= (1600.0 - dc) * 2.5;
    double sx = tc.x - s.q[rIdx].x, sy = tc.y - s.q[rIdx].y, sl2 = sx*sx + sy*sy;
    if (sl2 > 1.0) {
        double pr = ((bp.x - s.q[rIdx].x) * sx + (bp.y - s.q[rIdx].y) * sy) / sl2;
        if (pr > 0.0 && pr < 1.0) {
            double px = bp.x - (s.q[rIdx].x + pr * sx), py = bp.y - (s.q[rIdx].y + pr * sy);
            double dl = std::sqrt(px*px + py*py);
            if (dl < 1000.0) sc -= (1000.0 - dl) * 2.0;
        }
    }
    if (s.teamAge[0] > 90) sc -= (s.teamAge[0] - 90) * 200000.0;
    return sc;
}

static void cleanPlan(Plan& p, int boostAvail) {
    bool ub = false;
    for (int t = 0; t < HOR; t++) {
        if (p.g[t].p == BOOST) { if (!boostAvail || ub) p.g[t].p = 200; else ub = true; }
        if (p.g[t].t < -180) p.g[t].t = -180;
        if (p.g[t].t > 180) p.g[t].t = 180;
        if (p.g[t].p < -1) p.g[t].p = 0;
        if (p.g[t].p > 200 && p.g[t].p != BOOST) p.g[t].p = 200;
    }
}

static void seedPlan(Plan& out, Sim s, int car, int mode) {
    V dirs[4]; int pws[4];
    for (int t = 0; t < HOR; t++) {
        const Pod& p = s.q[car];
        V A = trk.cp[(p.passed + 1) % trk.n];
        double look = (mode == 1) ? 2.0 : 3.0;
        double dx = A.x - (p.x + look * p.vx), dy = A.y - (p.y + look * p.vy);
        double l = std::sqrt(dx * dx + dy * dy);
        V dir = l > 1 ? V{dx / l, dy / l} : V{1, 0};
        double ang = std::atan2(p.ux * dy - p.uy * dx, p.ux * dx + p.uy * dy);
        int pw = (mode == 1 || std::fabs(ang) < 1.6) ? 200 : 20;
        if (mode == 2 && t == 1 && p.boost && p.cd == 0) pw = BOOST;
        int tr = (int)(ang * (1800.0 / PI) + (ang >= 0 ? 0.5 : -0.5));
        tr = std::max(-180, std::min(180, tr));
        out.g[t].t = (short)tr; out.g[t].p = (short)pw;
        dirs[car] = dir; pws[car] = pw;
        for (int i = 0; i < 4; i++) if (i != car) {
            if (i < 2) { dirs[i] = dir; pws[i] = 200; } // placeholder for other self car, replaced by caller loop below
            else oppPursuit(s, i, dirs[i], pws[i]);
        }
        // for other self car also pursuit
        int oc = 1 - car;
        {
            const Pod& q = s.q[oc];
            V A2 = trk.cp[(q.passed + 1) % trk.n];
            double ddx = A2.x - (q.x + 2.5 * q.vx), ddy = A2.y - (q.y + 2.5 * q.vy);
            double ll = std::sqrt(ddx * ddx + ddy * ddy);
            dirs[oc] = ll > 1 ? V{ddx / ll, ddy / ll} : V{1, 0};
            pws[oc] = 200;
        }
        s.step(dirs, pws, EARLCOEF);
    }
    // clean against w0 boost done by caller
}

static inline void mutGene(Gene& g, bool allowB) {
    int r = rint(100);
    if (r < 32) g.t = std::max(-180, std::min(180, (int)g.t + rint(181) - 90));
    else if (r < 48) g.t = std::max(-180, std::min(180, (int)g.t + rint(361) - 180));
    else if (r < 64) g.t = std::max(-180, std::min(180, (int)(g.t * 0.3) + rint(61) - 30));
    else if (r < 84) {
        int c = rint(10);
        if (c < 4) g.p = 200; else if (c < 6) g.p = 0; else if (c < 7) g.p = 20;
        else g.p = std::max(0, std::min(200, (int)(g.p > 200 ? 200 : g.p) + rint(81) - 40));
    } else if (r < 91 && allowB) g.p = BOOST;
    else if (r < 95) g.p = SHIELD;
    else {
        g.t = std::max(-180, std::min(180, (int)g.t + rint(121) - 60));
        g.p = std::max(0, std::min(200, (int)(g.p > 200 ? 200 : g.p) + rint(101) - 50));
    }
}

static Plan prevBest[2];
static bool hasPrev = false;

static void runSearch(const Sim& w0, double budgetMs, Plan& bestA, Plan& bestB) {
    auto tStart = std::chrono::steady_clock::now();
    Plan sa[6], sb[6];
    seedPlan(sa[0], w0, 0, 0); seedPlan(sb[0], w0, 1, 0);
    seedPlan(sa[1], w0, 0, 1); seedPlan(sb[1], w0, 1, 1);
    seedPlan(sa[2], w0, 0, 2); seedPlan(sb[2], w0, 1, 2);
    sa[3] = sa[0]; sb[3] = sb[2];
    sa[4] = sa[2]; sb[4] = sb[0];
    sb[5] = sb[1]; sa[5] = sa[0];
    for (int i = 0; i < 6; i++) { cleanPlan(sa[i], w0.q[0].boost); cleanPlan(sb[i], w0.q[1].boost); }

    double bestScore = -1e300;
    for (int i = 0; i < 6; i++) {
        double sc = evalJoint(sa[i], sb[i], w0);
        if (sc > bestScore) { bestScore = sc; bestA = sa[i]; bestB = sb[i]; }
    }
    if (hasPrev) {
        for (int v = 0; v < 2; v++) {
            Plan ca = prevBest[0], cb = prevBest[1];
            if (v == 0) {
                for (int t = 0; t < HOR - 1; t++) { ca.g[t] = prevBest[0].g[t + 1]; cb.g[t] = prevBest[1].g[t + 1]; }
                ca.g[HOR - 1] = sa[0].g[HOR - 1]; cb.g[HOR - 1] = sb[0].g[HOR - 1];
            }
            cleanPlan(ca, w0.q[0].boost); cleanPlan(cb, w0.q[1].boost);
            double sc = evalJoint(ca, cb, w0);
            if (sc > bestScore) { bestScore = sc; bestA = ca; bestB = cb; }
        }
    }

    Plan curA = bestA, curB = bestB;
    double curScore = bestScore, T = TEMP0;
    long long it = 0;
    int sinceBest = 0;
    for (;; ++it) {
        if ((it & 63) == 0) {
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tStart).count();
            if (ms >= budgetMs) break;
            if (it > 0 && (it % 8192) == 0) T = TEMP0 * 0.8;
        }
        int activeCar = (it >> 6) & 1; // 64-step block-coordinate bursts
        Plan ca = curA, cb = curB;
        if (activeCar == 0) {
            int k = rint(2) ? rint(HOR) : std::min(rint(HOR), rint(HOR));
            mutGene(ca.g[k], w0.q[0].boost != 0);
            if (rint(16) == 0) mutGene(ca.g[rint(HOR)], w0.q[0].boost != 0);
            cleanPlan(ca, w0.q[0].boost);
        } else {
            int k = rint(2) ? rint(HOR) : std::min(rint(HOR), rint(HOR));
            mutGene(cb.g[k], w0.q[1].boost != 0);
            if (rint(16) == 0) mutGene(cb.g[rint(HOR)], w0.q[1].boost != 0);
            cleanPlan(cb, w0.q[1].boost);
        }
        double sc = evalJoint(ca, cb, w0);
        if (sc > bestScore) { bestScore = sc; bestA = ca; bestB = cb; sinceBest = 0; } else sinceBest++;
        if (sc >= curScore || rnd01() < std::exp((sc - curScore) / T)) { curA = ca; curB = cb; curScore = sc; }
        T *= 0.9993;
        if (T < 15.0) T = 15.0;
        if (sinceBest > 4000) {
            curA = bestA; curB = bestB;
            int c = rint(2);
            for (int m = 0; m < 3; m++) mutGene((c == 0 ? curA : curB).g[rint(HOR)], w0.q[c].boost != 0);
            cleanPlan(curA, w0.q[0].boost); cleanPlan(curB, w0.q[1].boost);
            curScore = evalJoint(curA, curB, w0);
            if (curScore > bestScore) { bestScore = curScore; bestA = curA; bestB = curB; }
            T = TEMP0 * 0.5; sinceBest = 0;
        }
    }
    prevBest[0] = bestA; prevBest[1] = bestB; hasPrev = true;
}

int main() {
    for (int i = -180; i <= 180; i++) {
        double a = i * (PI / 1800.0);
        TCOS[i + 180] = std::cos(a); TSIN[i + 180] = std::sin(a);
    }
    int laps, n;
    if (scanf("%d%d", &laps, &n) != 2) return 0;
    NCP = n; NEED = laps * n;
    V cps[16];
    for (int i = 0; i < n; i++) if (scanf("%lf%lf", &cps[i].x, &cps[i].y) != 2) return 0;
    trk.init(cps, n, laps);

    int in[4][6];
    for (;;) {
        bool ok = true;
        for (int i = 0; i < 4; i++) for (int j = 0; j < 6; j++) if (scanf("%d", &in[i][j]) != 1) { ok = false; break; }
        if (!ok) return 0;

        Sim w0{};
        w0.tr = &trk; w0.turn = turnNo; w0.baseTurn = turnNo;
        w0.teamAge[0] = turnNo - lastPassObs[0];
        w0.teamAge[1] = turnNo - lastPassObs[1];

        for (int i = 0; i < 4; i++) {
            Pod& p = w0.q[i];
            p.x = in[i][0]; p.y = in[i][1]; p.vx = in[i][2]; p.vy = in[i][3];
            p.done = 1e9; p.lastLeg = 1e9; p.passBonus = 0;
            int nx = in[i][5];
            if (i < 2) {
                int pp = carPassed[i];
                if (nx >= 0) { while (pp < 10000 && (pp + 1) % NCP != nx) pp++; }
                if (pp != carPassed[i]) lastPassObs[0] = turnNo;
                carPassed[i] = pp; p.passed = pp;
                if (turnNo == 0) { V tg = trk.cp[1 % NCP]; V u = unit(V{tg.x - p.x, tg.y - p.y}); carUx[i] = u.x; carUy[i] = u.y; }
                p.ux = carUx[i]; p.uy = carUy[i]; p.cd = carCd[i]; p.boost = carBoost[i];
            } else {
                int oi = i - 2, pp = oppPassed[oi];
                if (nx >= 0) { while (pp < 10000 && (pp + 1) % NCP != nx) pp++; }
                if (pp != oppPassed[oi]) lastPassObs[1] = turnNo;
                oppPassed[oi] = pp; p.passed = pp;
                double deg = in[i][4] * (PI / 180.0);
                if (in[i][4] < 0) { V tg = trk.cp[(pp + 1) % NCP]; V u = unit(V{tg.x - p.x, tg.y - p.y}); p.ux = u.x; p.uy = u.y; }
                else { p.ux = std::cos(deg); p.uy = std::sin(deg); }
                p.cd = 0; p.boost = oppBoost[oi];
                if (turnNo > 0) {
                    double dvx = p.vx - 0.85 * prevOvx[oi], dvy = p.vy - 0.85 * prevOvy[oi];
                    double da = std::sqrt(dvx * dvx + dvy * dvy);
                    double spPrev = std::sqrt(prevOvx[oi]*prevOvx[oi] + prevOvy[oi]*prevOvy[oi]);
                    double spNow = std::sqrt(p.vx*p.vx + p.vy*p.vy);
                    if (da > 520.0 && spNow > spPrev + 350.0) oppBoost[oi] = 0, p.boost = 0;
                }
                prevOx[oi] = p.x; prevOy[oi] = p.y; prevOvx[oi] = p.vx; prevOvy[oi] = p.vy;
            }
        }
        w0.teamAge[0] = turnNo - lastPassObs[0];
        w0.teamAge[1] = turnNo - lastPassObs[1];

        double gap0 = std::sqrt(len2(trk.cp[(carPassed[0] + 1) % NCP] - V{w0.q[0].x, w0.q[0].y}));
        double gap1 = std::sqrt(len2(trk.cp[(carPassed[1] + 1) % NCP] - V{w0.q[1].x, w0.q[1].y}));
        bool c0Run;
        if (carPassed[0] != carPassed[1]) c0Run = (carPassed[0] > carPassed[1]);
        else if (std::abs(gap0 - gap1) > 800.0) c0Run = (gap0 < gap1);
        else c0Run = true;
        gRacerIdx = c0Run ? 0 : 1;

        Plan bestA, bestB;
        runSearch(w0, turnNo == 0 ? FIRSTB : BUDGET, bestA, bestB);

        int tx[2], ty[2], pw[2];
        for (int c = 0; c < 2; c++) {
            const Plan& pl = (c == 0 ? bestA : bestB);
            double rad = pl.g[0].t * (PI / 1800.0);
            double co = std::cos(rad), si = std::sin(rad);
            V z = {w0.q[c].ux * co - w0.q[c].uy * si, w0.q[c].uy * co + w0.q[c].ux * si};
            tx[c] = (int)std::floor(w0.q[c].x + z.x * 100000.0 + 0.5);
            ty[c] = (int)std::floor(w0.q[c].y + z.y * 100000.0 + 0.5);
            if (tx[c] == (int)w0.q[c].x && ty[c] == (int)w0.q[c].y) tx[c]++;
            pw[c] = pl.g[0].p;
        }

        printf("%d %d ", tx[0], ty[0]);
        if (pw[0] == SHIELD) printf("SHIELD\n"); else if (pw[0] == BOOST) printf("BOOST\n"); else printf("%d\n", pw[0]);
        printf("%d %d ", tx[1], ty[1]);
        if (pw[1] == SHIELD) printf("SHIELD\n"); else if (pw[1] == BOOST) printf("BOOST\n"); else printf("%d\n", pw[1]);
        fflush(stdout);

        for (int c = 0; c < 2; c++) {
            V u = {carUx[c], carUy[c]};
            V z = unit(V{(double)tx[c] - w0.q[c].x, (double)ty[c] - w0.q[c].y});
            V d;
            if (!turnNo || dot(u, z) > COS18) d = z;
            else { double s = cross(u, z) > 0 ? SIN18 : -SIN18; d = {COS18 * u.x - s * u.y, s * u.x + COS18 * u.y}; }
            carUx[c] = d.x; carUy[c] = d.y;
            if (pw[c] == SHIELD) carCd[c] = 3;
            else if (carCd[c] > 0) carCd[c]--;
            else if (pw[c] == BOOST && carBoost[c]) carBoost[c] = 0;
        }
        turnNo++;
    }
    return 0;
}
