#pragma GCC optimize("O3")
#pragma GCC target("avx2,fma")
#include <cstdio>
#include <cmath>
#include <cstring>
#include <chrono>
#include <algorithm>
#include <cstdint>

namespace fsim {
constexpr double PI = 3.14159265358979323846;
constexpr double COS18 = 0.9510565162951536, SIN18 = 0.30901699437494745;
constexpr int MAXP = 8, MAXC = 16;
constexpr int SHIELD = -1, BOOST = 650;

struct V { double x, y; };
inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y}; }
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
    V cp[MAXC];
    double CUM[80];

    void init(const V* cps, int n_) {
        n = n_; need = 3 * n;
        for (int i = 0; i < n; i++) cp[i] = cps[i];
        CUM[0] = 0;
        for (int k = 1; k <= need + 1; k++) {
            V p = cp[(k - 1) % n], q = cp[k % n];
            double dx = q.x - p.x, dy = q.y - p.y;
            CUM[k] = CUM[k - 1] + std::sqrt(dx * dx + dy * dy);
        }
    }
};

struct Sim {
    const Track* tr;
    Pod q[MAXP];
    int teamAge[2];
    int pods, turn, cap, baseTurn;
    double pair01Imp;

    static inline bool throughR(V move, V rel, double r2) {
        const double c = len2(rel) - r2;
        if (c < 0) return true;
        const double d = dot(move, rel);
        if (d <= 0) return false;
        const double l = len2(move);
        return d < l ? d * d > c * l : l - 2 * d + c < 0;
    }
    inline int teamOf(int i) const { return i < 2 ? 0 : 1; }
    inline bool expired(int k) const {
        bool any = false;
        for (int i = 0; i < pods; i++) if (teamOf(i) == k && q[i].passed > 0) any = true;
        return teamAge[k] >= (any ? 101 : 100);
    }
    inline void check(int i, V from, double t0, double t1, double earlCoef) {
        Pod& p = q[i];
        V tv = tr->cp[(p.passed + 1) % tr->n];
        V d = tv - from, m = {p.x - from.x, p.y - from.y};
        if (!throughR(m, d, 360000.)) return;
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
    static inline double hit(V d, V v, double top) {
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
        const double kx = dx * s, ky = dy * s;
        a.vx += kx * ma; a.vy += ky * ma;
        b.vx -= kx * mb; b.vy -= ky * mb;
        if (r2 < 640000.00000001) {
            const double z = 400.000005 * inv - .5;
            a.x += dx * z; a.y += dy * z;
            b.x -= dx * z; b.y -= dy * z;
        }
        return imp;
    }

    inline void step(const V* dirW, const int* power, double earlCoef) {
        V dir[MAXP]; bool shield[MAXP];
        const int P = pods;
        pair01Imp = 0;
        for (int i = 0; i < P; i++) {
            Pod& p = q[i];
            const V u = {p.ux, p.uy}, z = dirW[i];
            if (!turn || dot(u, z) > COS18) dir[i] = z;
            else { const double s = cross(u, z) > 0 ? SIN18 : -SIN18; dir[i] = {COS18 * u.x - s * u.y, s * u.x + COS18 * u.y}; }
        }
        for (int i = 0; i < P; i++) {
            Pod& p = q[i];
            p.ux = dir[i].x; p.uy = dir[i].y;
            shield[i] = power[i] < 0;
            if (shield[i]) { p.cd = 3; continue; }
            if (p.cd) { --p.cd; continue; }
            int w = power[i];
            if (w == BOOST) { if (p.boost) p.boost = 0; else w = 200; }
            p.vx += p.ux * w;
            p.vy += p.uy * w;
        }
        ++turn;
        ++teamAge[0]; ++teamAge[1];
        V from[MAXP]; double since[MAXP] = {};
        for (int i = 0; i < P; i++) from[i] = {q[i].x, q[i].y};
        double left = 1;
        for (int iter = 0;;) {
            double dt = left;
            int x = -1, y = -1;
            for (int i = 0; i < P - 1; i++) {
                for (int j = i + 1; j < P; j++) {
                    V d = {q[i].x - q[j].x, q[i].y - q[j].y};
                    V v = {q[i].vx - q[j].vx, q[i].vy - q[j].vy};
                    const double t = hit(d, v, dt);
                    if (t < dt) { dt = t; x = i; y = j; }
                }
            }
            for (int i = 0; i < P; i++) { q[i].x += q[i].vx * dt; q[i].y += q[i].vy * dt; }
            if (x < 0) break;
            const double now = 1 - left + dt;
            double imp = bounce(q[x], q[y], shield[x], shield[y]);
            if (x == 0 && y == 1) pair01Imp += imp;
            check(x, from[x], since[x], now, earlCoef); check(y, from[y], since[y], now, earlCoef);
            from[x] = {q[x].x, q[x].y}; from[y] = {q[y].x, q[y].y}; since[x] = since[y] = now;
            left -= dt;
            if (left <= 1.e-12) break;
            if (++iter > cap) break;
        }
        for (int i = 0; i < P; i++) {
            Pod& p = q[i];
            p.x = std::floor(p.x + .5);
            p.y = std::floor(p.y + .5);
            p.vx = std::trunc(.85 * p.vx);
            p.vy = std::trunc(.85 * p.vy);
            check(i, from[i], since[i], 1, earlCoef);
        }
    }

    inline int result() const {
        double fin[2] = {1e9, 1e9}, leg[2] = {1e9, 1e9};
        for (int i = 0; i < pods; i++) {
            int t = teamOf(i);
            if (q[i].done < fin[t]) fin[t] = q[i].done;
            if (q[i].lastLeg < leg[t]) leg[t] = q[i].lastLeg;
        }
        if (fin[0] < 1e8 || fin[1] < 1e8) return int(fin[0] < fin[1]) - int(fin[1] < fin[0]);
        bool e0 = expired(0), e1 = expired(1);
        if (e0 || e1) return int(e1) - int(e0);
        if (turn >= 500) {
            int b0 = 0, b1 = 2;
            for (int i = 0; i < 2; i++) if (q[i].passed > q[b0].passed) b0 = i;
            for (int i = 2; i < 4; i++) if (q[i].passed > q[b1].passed) b1 = i;
            if (q[b0].passed != q[b1].passed) return q[b0].passed > q[b1].passed ? 1 : -1;
            if (q[b0].passed == tr->need - 1 && leg[0] != leg[1]) return leg[0] < leg[1] ? 1 : -1;
            double g0 = len2(tr->cp[(q[b0].passed+1)%tr->n] - V{q[b0].x,q[b0].y});
            double g1 = len2(tr->cp[(q[b1].passed+1)%tr->n] - V{q[b1].x,q[b1].y});
            return int(g1 > g0) - int(g1 < g0);
        }
        return 2;
    }
};
} // namespace fsim

using namespace fsim;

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
#ifndef PENS_R
#define PENS_R 60.0
#endif
#ifndef PENS_B
#define PENS_B 25.0
#endif
#ifndef OWW
#define OWW 0.55
#endif
#ifndef OWW_B
#define OWW_B 1.35
#endif
#ifndef MATEPEN
#define MATEPEN 4.5
#endif
#ifndef BUDGET
#define BUDGET 54.0
#endif
#ifndef FIRSTB
#define FIRSTB 200.0
#endif
#ifndef FORCE_RACER
#define FORCE_RACER 0
#endif
#ifndef TEMP0
#define TEMP0 180.0
#endif

static const int MAXH = 32;
static double TCOS[361], TSIN[361];

struct Gene { short t, p; };
struct Plan { Gene g[MAXH]; };

static Track trk;
static int NCP, NEED;
static int myCar = 0;
static int turnNo = 0;

static double selfUx = 0, selfUy = 0;
static int selfPassed = 0, selfCd = 0, selfBoost = 1;
static int matePassed = 0, oppPassed0 = 0, oppPassed1 = 0, oppBoostAvail[2] = {1, 1};
static double prevOvx[2] = {}, prevOvy[2] = {};
static int lastTeamPassObs = 0;

static V mateT0Dir = {1, 0};
static int mateT0Pw = 200;

static uint64_t rngState = 88172645463325252ULL;
static inline uint32_t xrnd() {
    rngState ^= rngState << 13; rngState ^= rngState >> 7; rngState ^= rngState << 17;
    return (uint32_t)(rngState >> 32);
}
static inline int rint(int n) { return (int)(xrnd() % (uint32_t)n); }
static inline double rnd01() { return (xrnd() & 0xFFFFFF) * (1.0 / 16777216.0); }

static inline void pursuit(const Sim& s, int i, V& dir, int& pw, double look = 2.5, bool allowBoost = false) {
    const Pod& p = s.q[i];
    int ni = (p.passed + 1) % trk.n;
    V A = trk.cp[ni];
    double dx = A.x - (p.x + look * p.vx);
    double dy = A.y - (p.y + look * p.vy);
    double l2 = dx * dx + dy * dy;
    double inv = 1.0 / std::sqrt(l2 > 1e-12 ? l2 : 1e-12);
    dir = {dx * inv, dy * inv};
    double cr = p.ux * dy - p.uy * dx;
    double dt = p.ux * dx + p.uy * dy;
    double ang = std::atan2(cr, dt);
    pw = (std::fabs(ang) < 1.6) ? 200 : 20;
    if (allowBoost && p.boost && p.cd == 0) {
        V A = trk.cp[ni];
        double dc = std::sqrt((A.x - p.x)*(A.x - p.x) + (A.y - p.y)*(A.y - p.y));
        if (std::fabs(ang) < 0.16 && dc > 3200.0) pw = BOOST;
    }
}

static inline double podVal(const Pod& p, double w0turn) {
    if (p.passed >= trk.need) {
        return 1500.0 * trk.need + trk.CUM[trk.need] + 40000.0 - 3000.0 * (p.done - w0turn);
    }
    int ni = (p.passed + 1) % trk.n;
    double px = p.x + VPROJ * p.vx, py = p.y + VPROJ * p.vy;
    double dx = trk.cp[ni].x - px, dy = trk.cp[ni].y - py;
    return 1500.0 * p.passed + trk.CUM[p.passed + 1] - std::sqrt(dx * dx + dy * dy) + p.passBonus;
}

static long long evalCount = 0;

static double evalPlan(const Plan& pl, const Sim& w0, int myRole) {
    Sim s = w0;
    V dirs[MAXP]; int pws[MAXP];
    const int H = HOR;
    const double w0turn = w0.turn;
    Pod midQ[4];
    double pen = 0, mateImpSum = 0;
    double pSen = (myRole == 2) ? PENS_B : PENS_R;

    for (int t = 0; t < H; t++) {
        Gene g = pl.g[t];
        if (t == 0) {
            double rad = g.t * (PI / 1800.0);
            double c = std::cos(rad), ss = std::sin(rad);
            V z = {s.q[0].ux * c - s.q[0].uy * ss, s.q[0].uy * c + s.q[0].ux * ss};
            int tx = (int)std::floor(s.q[0].x + z.x * 100000.0 + 0.5);
            int ty = (int)std::floor(s.q[0].y + z.y * 100000.0 + 0.5);
            V want = {(double)tx - s.q[0].x, (double)ty - s.q[0].y};
            dirs[0] = unit(want);
        } else {
            dirs[0] = {s.q[0].ux * TCOS[g.t + 180] - s.q[0].uy * TSIN[g.t + 180],
                       s.q[0].uy * TCOS[g.t + 180] + s.q[0].ux * TSIN[g.t + 180]};
        }
        pws[0] = g.p;
        if (g.p == BOOST) pen += PENB; else if (g.p == SHIELD) pen += pSen;

        if (t == 0) { dirs[1] = mateT0Dir; pws[1] = mateT0Pw; }
        else pursuit(s, 1, dirs[1], pws[1], 2.5);
        pursuit(s, 2, dirs[2], pws[2], 2.5, true);
        pursuit(s, 3, dirs[3], pws[3], 2.5, true);

        s.step(dirs, pws, EARLCOEF);
        mateImpSum += s.pair01Imp;
        if (t + 1 == MIDT) for (int i = 0; i < 4; i++) midQ[i] = s.q[i];

        int r = s.result();
        if (r != 2) {
            if (r == 1) {
                double fmin = (s.q[0].done < 1e8) ? s.q[0].done : 1e9;
                if (s.q[1].done < fmin) fmin = s.q[1].done;
                return 1e8 - (fmin - w0turn) * 1000.0 - pen;
            }
            if (r == -1) {
                double fmin = (s.q[2].done < 1e8) ? s.q[2].done : (w0turn + H);
                if (s.q[3].done < fmin) fmin = s.q[3].done;
                return -1e8 + (fmin - w0turn) * 1000.0 - podVal(s.q[0], w0turn) * 0.001 - pen;
            }
            return -pen;
        }
    }

    double v0 = podVal(s.q[0], w0turn), v1 = podVal(s.q[1], w0turn);
    double v2 = podVal(s.q[2], w0turn), v3 = podVal(s.q[3], w0turn);
    double m0 = podVal(midQ[0], w0turn), m1 = podVal(midQ[1], w0turn);
    double m2 = podVal(midQ[2], w0turn), m3 = podVal(midQ[3], w0turn);

    double teamMyEnd = v0 > v1 ? v0 : v1, teamMyMid = m0 > m1 ? m0 : m1;
    double teamOpEnd = v2 > v3 ? v2 : v3, teamOpMid = m2 > m3 ? m2 : m3;

    double score;
    if (myRole == 1) {
        score = (teamMyEnd + 0.25 * teamMyMid) - OWW * (teamOpEnd + 0.25 * teamOpMid);
    } else {
        score = 0.3 * (teamMyEnd + 0.25 * teamMyMid) - OWW_B * (teamOpEnd + 0.25 * teamOpMid);
    }
    score -= MATEPEN * mateImpSum;
    if (myRole == 2) {
        // keep blocker off teammate's target checkpoint and approach lane
        V tc = trk.cp[(s.q[1].passed + 1) % trk.n];
        double dcx = s.q[0].x - tc.x, dcy = s.q[0].y - tc.y;
        double dc = std::sqrt(dcx * dcx + dcy * dcy);
        if (dc < 1600.0) score -= (1600.0 - dc) * 2.5;
        // perpendicular distance to segment mate -> mate target cp
        double sx = tc.x - s.q[1].x, sy = tc.y - s.q[1].y;
        double sl2 = sx * sx + sy * sy;
        if (sl2 > 1.0) {
            double pr = ((s.q[0].x - s.q[1].x) * sx + (s.q[0].y - s.q[1].y) * sy) / sl2;
            if (pr > 0.0 && pr < 1.0) {
                double px = s.q[0].x - (s.q[1].x + pr * sx), py = s.q[0].y - (s.q[1].y + pr * sy);
                double dl = std::sqrt(px * px + py * py);
                if (dl < 1000.0) score -= (1000.0 - dl) * 2.0;
            }
        }
    }
    if (s.teamAge[0] > 90) score -= (s.teamAge[0] - 90) * 200000.0;
    return score - pen;
}

static void sanitizePlan(Plan& pl, int boostAvail) {
    bool usedB = false;
    for (int t = 0; t < HOR; t++) {
        if (pl.g[t].p == BOOST) {
            if (!boostAvail || usedB) pl.g[t].p = 200; else usedB = true;
        }
        if (pl.g[t].t < -180) pl.g[t].t = -180;
        if (pl.g[t].t > 180) pl.g[t].t = 180;
        if (pl.g[t].p < -1) pl.g[t].p = 0;
        if (pl.g[t].p > 200 && pl.g[t].p != BOOST) pl.g[t].p = 200;
    }
}

static void makeSeed(Plan& out, const Sim& w0, int mode, int myRole) {
    Sim s = w0;
    V dirs[MAXP]; int pws[MAXP];
    for (int t = 0; t < HOR; t++) {
        V dir; int pw;
        if (mode == 3 || (myRole == 2 && mode == 0)) {
            // aim toward leading opponent's next checkpoint area for blocking
            int oi = 2;
            if (s.q[3].passed > s.q[2].passed || (s.q[3].passed == s.q[2].passed && len2(trk.cp[(s.q[3].passed+1)%trk.n] - V{s.q[3].x, s.q[3].y}) < len2(trk.cp[(s.q[2].passed+1)%trk.n] - V{s.q[2].x, s.q[2].y}))) oi = 3;
            V target = {s.q[oi].x + s.q[oi].vx * 4.0, s.q[oi].y + s.q[oi].vy * 4.0};
            V d = {target.x - s.q[0].x, target.y - s.q[0].y};
            double l = std::sqrt(len2(d)); dir = l > 1 ? d * (1.0 / l) : V{1, 0};
            double cr = s.q[0].ux * d.y - s.q[0].uy * d.x, dt = s.q[0].ux * d.x + s.q[0].uy * d.y;
            pw = std::fabs(std::atan2(cr, dt)) < 1.6 ? 200 : 20;
        } else {
            pursuit(s, 0, dir, pw, 3.0);
            if (mode == 1) pw = 200;
        }
        if (mode == 2 && t == 1 && s.q[0].boost && s.q[0].cd == 0) pw = BOOST;
        double cr = s.q[0].ux * dir.y - s.q[0].uy * dir.x, dt = s.q[0].ux * dir.x + s.q[0].uy * dir.y;
        double ang = std::atan2(cr, dt) * (180.0 / PI);
        int tr = (int)(ang * 10.0 + (ang >= 0 ? 0.5 : -0.5));
        tr = std::max(-180, std::min(180, tr));
        out.g[t].t = (short)tr; out.g[t].p = (short)pw;
        dirs[0] = dir; pws[0] = pw;
        pursuit(s, 1, dirs[1], pws[1], 2.5);
        pursuit(s, 2, dirs[2], pws[2], 2.5);
        pursuit(s, 3, dirs[3], pws[3], 2.5);
        s.step(dirs, pws, EARLCOEF);
    }
    sanitizePlan(out, w0.q[0].boost);
}

static inline void mutateGene(Gene& g, bool allowB, bool allowS) {
    int r = rint(100);
    if (r < 32) {
        g.t = std::max(-180, std::min(180, (int)g.t + rint(181) - 90));
    } else if (r < 48) {
        g.t = std::max(-180, std::min(180, (int)g.t + rint(361) - 180));
    } else if (r < 64) {
        g.t = std::max(-180, std::min(180, (int)(g.t * 0.3) + rint(61) - 30));
    } else if (r < 83) {
        int c = rint(10);
        if (c < 4) g.p = 200; else if (c < 6) g.p = 0; else if (c < 7) g.p = 20;
        else g.p = std::max(0, std::min(200, (int)(g.p > 200 ? 200 : g.p) + rint(81) - 40));
    } else if (r < 90 && allowB) {
        g.p = BOOST;
    } else if (r < 94 && allowS) {
        g.p = SHIELD;
    } else {
        g.t = std::max(-180, std::min(180, (int)g.t + rint(121) - 60));
        int np = (int)(g.p > 200 ? 200 : g.p) + rint(101) - 50;
        g.p = std::max(0, std::min(200, np));
    }
}

static Plan prevBest;
static bool hasPrevBest = false;

static Plan runSearch(const Sim& w0, double budgetMs, int myRole) {
    auto tStart = std::chrono::steady_clock::now();
    Plan seeds[6];
    for (int m = 0; m < 4; m++) makeSeed(seeds[m], w0, m, myRole);
    seeds[4] = seeds[0]; for (int m = 0; m < 3; m++) mutateGene(seeds[4].g[rint(HOR)], w0.q[0].boost, 1);
    seeds[5] = seeds[3]; for (int m = 0; m < 3; m++) mutateGene(seeds[5].g[rint(HOR)], w0.q[0].boost, 1);
    sanitizePlan(seeds[4], w0.q[0].boost);
    sanitizePlan(seeds[5], w0.q[0].boost);

    Plan best;
    double bestScore = -1e300;
    for (int i = 0; i < 6; i++) {
        double sc = evalPlan(seeds[i], w0, myRole); evalCount++;
        if (sc > bestScore) { bestScore = sc; best = seeds[i]; }
    }
    if (hasPrevBest) {
        for (int variant = 0; variant < 2; variant++) {
            Plan sh = prevBest;
            if (variant == 0) {
                for (int t = 0; t < HOR - 1; t++) sh.g[t] = prevBest.g[t + 1];
                sh.g[HOR - 1] = seeds[0].g[HOR - 1];
            }
            sanitizePlan(sh, w0.q[0].boost);
            double sc = evalPlan(sh, w0, myRole); evalCount++;
            if (sc > bestScore) { bestScore = sc; best = sh; }
        }
    }

    Plan cur = best;
    double curScore = bestScore, T = TEMP0;
    long long it = 0;
    int sinceBest = 0;

    for (;; ++it) {
        if ((it & 63) == 0) {
            double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tStart).count();
            if (ms >= budgetMs) break;
            if (it > 0 && (it % 4096) == 0) T = TEMP0 * 0.8;
        }
        Plan cand = cur;
        int k = rint(2) ? rint(HOR) : std::min(rint(HOR), rint(HOR));
        mutateGene(cand.g[k], w0.q[0].boost != 0, 1);
        if (rint(16) == 0) mutateGene(cand.g[rint(HOR)], w0.q[0].boost != 0, 1);
        sanitizePlan(cand, w0.q[0].boost);
        double sc = evalPlan(cand, w0, myRole); evalCount++;

        if (sc > bestScore) { bestScore = sc; best = cand; sinceBest = 0; } else sinceBest++;
        if (sc >= curScore || rnd01() < std::exp((sc - curScore) / T)) { cur = cand; curScore = sc; }
        T *= 0.9993;
        if (T < 15.0) T = 15.0;
        if (sinceBest > 3500) {
            cur = best; curScore = bestScore;
            for (int m = 0; m < 3; m++) mutateGene(cur.g[rint(HOR)], w0.q[0].boost, 1);
            sanitizePlan(cur, w0.q[0].boost);
            curScore = evalPlan(cur, w0, myRole); evalCount++;
            if (curScore > bestScore) { bestScore = curScore; best = cur; }
            T = TEMP0 * 0.5; sinceBest = 0;
        }
    }
    prevBest = best;
    hasPrevBest = true;
    return best;
}

int main() {
    for (int i = -180; i <= 180; i++) {
        double a = i * (PI / 1800.0);
        TCOS[i + 180] = std::cos(a); TSIN[i + 180] = std::sin(a);
    }
    int laps, n;
    if (scanf("%d%d", &laps, &n) != 2) return 0;
    NCP = n; NEED = laps * n;
    V cps[MAXC];
    for (int i = 0; i < n; i++) if (scanf("%lf%lf", &cps[i].x, &cps[i].y) != 2) return 0;
    if (scanf("%d", &myCar) != 1) return 0;
    trk.init(cps, n);

    int in[4][6];
    for (;;) {
        bool ok = true;
        for (int i = 0; i < 4; i++) {
            for (int j = 0; j < 6; j++) if (scanf("%d", &in[i][j]) != 1) { ok = false; break; }
            if (!ok) break;
        }
        int m[4];
        if (!ok || scanf("%d%d%d%d", &m[0], &m[1], &m[2], &m[3]) != 4) return 0;

        Sim w0{};
        w0.tr = &trk; w0.pods = 4; w0.turn = turnNo; w0.baseTurn = turnNo; w0.cap = 24;
        w0.teamAge[0] = (turnNo - lastTeamPassObs); w0.teamAge[1] = 0;

        int prevSp = selfPassed, prevMp = matePassed;
        for (int i = 0; i < 4; i++) {
            Pod& p = w0.q[i];
            p.x = in[i][0]; p.y = in[i][1]; p.vx = in[i][2]; p.vy = in[i][3];
            p.done = 1e9; p.lastLeg = 1e9; p.passBonus = 0;
            int nx = in[i][5];
            int& ptd = (i == 0) ? selfPassed : (i == 1) ? matePassed : (i == 2) ? oppPassed0 : oppPassed1;
            if (nx >= 0) { while (ptd < 10000 && (ptd + 1) % NCP != nx) ptd++; }
            p.passed = ptd;
            if (i == 0) {
                if (turnNo == 0) { V tg = trk.cp[1 % NCP]; V u = unit(V{tg.x - p.x, tg.y - p.y}); selfUx = u.x; selfUy = u.y; }
                p.ux = selfUx; p.uy = selfUy;
                p.cd = selfCd; p.boost = selfBoost;
            } else {
                double deg = in[i][4] * (PI / 180.0);
                if (in[i][4] < 0) { V tg = trk.cp[(p.passed + 1) % NCP]; V u = unit(V{tg.x - p.x, tg.y - p.y}); p.ux = u.x; p.uy = u.y; }
                else { p.ux = std::cos(deg); p.uy = std::sin(deg); }
                p.cd = 0;
                if (i == 1) p.boost = selfBoost;
                else {
                    int oi = i - 2;
                    p.boost = oppBoostAvail[oi];
                    if (turnNo > 0) {
                        double dvx = p.vx - 0.85 * prevOvx[oi], dvy = p.vy - 0.85 * prevOvy[oi];
                        double da = std::sqrt(dvx * dvx + dvy * dvy);
                        double spPrev = std::sqrt(prevOvx[oi]*prevOvx[oi] + prevOvy[oi]*prevOvy[oi]);
                        double spNow = std::sqrt(p.vx*p.vx + p.vy*p.vy);
                        if (da > 520.0 && spNow > spPrev + 350.0) { oppBoostAvail[oi] = 0; p.boost = 0; }
                    }
                    prevOvx[oi] = p.vx; prevOvy[oi] = p.vy;
                }
            }
        }
        if (selfPassed != prevSp || matePassed != prevMp) lastTeamPassObs = turnNo;
        w0.teamAge[0] = turnNo - lastTeamPassObs;

        // decode teammate message: a,b target, c power, d = role*100 + boost*10 + cd
        bool msgOk = (turnNo > 0 && (m[0] != 0 || m[1] != 0) && std::abs(m[0]) < 99999999 && std::abs(m[1]) < 99999999
                      && (m[2] == SHIELD || m[2] == BOOST || (m[2] >= 0 && m[2] <= 200)) && m[3] >= 0 && m[3] < 10000);
        if (msgOk) {
            V want = {(double)m[0] - w0.q[1].x, (double)m[1] - w0.q[1].y};
            double l2 = len2(want);
            mateT0Dir = l2 > 1.0 ? unit(want) : V{w0.q[1].ux, w0.q[1].uy};
            mateT0Pw = m[2];
            int dd = m[3];
            int mb = (dd / 10) % 10, mc = dd % 10;
            if (mb == 0 || mb == 1) w0.q[1].boost = mb;
            if (mc >= 0 && mc <= 3) w0.q[1].cd = mc;
        } else {
            int tp; pursuit(w0, 1, mateT0Dir, tp, 3.0); mateT0Pw = tp;
        }

        // role assignment (agreed deterministic rule with dune)
        double myGap = std::sqrt(len2(trk.cp[(selfPassed + 1) % NCP] - V{w0.q[0].x, w0.q[0].y}));
        double mateGap = std::sqrt(len2(trk.cp[(matePassed + 1) % NCP] - V{w0.q[1].x, w0.q[1].y}));
        bool iRun;
        if (selfPassed != matePassed) iRun = (selfPassed > matePassed);
        else if (std::abs((double)(int)myGap - (double)(int)mateGap) > 800.0) iRun = ((int)myGap < (int)mateGap);
        else iRun = (myCar == 0);
        int myRole = iRun ? 1 : 2;
#if FORCE_RACER
        myRole = 1;
#endif

        // team expiry safety: if team is old and not scoring, force racing toward next cp
        if (w0.teamAge[0] > 75) myRole = 1;

        double budget = (turnNo == 0) ? FIRSTB : BUDGET;
        Plan best = runSearch(w0, budget, myRole);

        int a0 = best.g[0].t;
        double rad = a0 * (PI / 1800.0);
        double c = std::cos(rad), ss = std::sin(rad);
        V z = {w0.q[0].ux * c - w0.q[0].uy * ss, w0.q[0].uy * c + w0.q[0].ux * ss};
        int outTx = (int)std::floor(w0.q[0].x + z.x * 100000.0 + 0.5);
        int outTy = (int)std::floor(w0.q[0].y + z.y * 100000.0 + 0.5);
        if (outTx == (int)w0.q[0].x && outTy == (int)w0.q[0].y) outTx++;
        int outPw = best.g[0].p;

        printf("%d %d ", outTx, outTy);
        if (outPw == SHIELD) printf("SHIELD");
        else if (outPw == BOOST) printf("BOOST");
        else printf("%d", outPw);

        // compute next-turn plan message for teammate
        Sim s1 = w0;
        V d0s[4]; int pw1s[4];
        // exact dir[0] for current order
        V u0 = {selfUx, selfUy}, zw = unit(V{(double)outTx - w0.q[0].x, (double)outTy - w0.q[0].y});
        V dir0 = (!turnNo || dot(u0, zw) > COS18) ? zw : V{COS18*u0.x - (cross(u0, zw) > 0 ? SIN18 : -SIN18)*u0.y, (cross(u0, zw) > 0 ? SIN18 : -SIN18)*u0.x + COS18*u0.y};
        d0s[0] = dir0; pw1s[0] = outPw;
        for (int i = 1; i < 4; i++) { d0s[i] = V{w0.q[i].ux, w0.q[i].uy}; pw1s[i] = 200; }
        s1.step(d0s, pw1s, EARLCOEF);

        Gene gn = best.g[HOR > 1 ? 1 : 0];
        double rad1 = gn.t * (PI / 1800.0);
        double c1 = std::cos(rad1), s1n = std::sin(rad1);
        V z1 = {s1.q[0].ux * c1 - s1.q[0].uy * s1n, s1.q[0].uy * c1 + s1.q[0].ux * s1n};
        int msgTx = (int)std::floor(s1.q[0].x + z1.x * 100000.0 + 0.5);
        int msgTy = (int)std::floor(s1.q[0].y + z1.y * 100000.0 + 0.5);
        int msgPw = gn.p;
        int nextBoost = s1.q[0].boost;
        int nextCd = s1.q[0].cd;
        if (msgPw == BOOST && !nextBoost) msgPw = 200;
        if (msgPw == SHIELD && nextCd > 0) msgPw = 200;
        int msgD = myRole * 100 + nextBoost * 10 + nextCd;

        printf(" %d %d %d %d\n", msgTx, msgTy, msgPw, msgD);
        fflush(stdout);

        // update exact self heading, cooldown, boost
        selfUx = dir0.x; selfUy = dir0.y;
        if (outPw == SHIELD) selfCd = 3;
        else if (selfCd > 0) selfCd--;
        else if (outPw == BOOST && selfBoost) selfBoost = 0;
        turnNo++;
    }
    return 0;
}
