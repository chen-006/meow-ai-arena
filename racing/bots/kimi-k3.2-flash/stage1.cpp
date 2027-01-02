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
    int passed, cd, boost, state;
    double done, passBonus;
    int age;
};

struct Track {
    int n = 0, need = 0;
    V cp[MAXC], A[MAXC];
    double CUM[80];

    void init(const V* cps, int n_, double apexOff, int smoothIt) {
        n = n_; need = 3 * n;
        for (int i = 0; i < n; i++) { cp[i] = cps[i]; A[i] = cps[i]; }
        if (apexOff != 0.0) {
            V orig[16];
            for (int i = 0; i < n; i++) orig[i] = cps[i];
            for (int it = 0; it < smoothIt; it++) {
                V nxtA[16];
                for (int i = 0; i < n; i++) {
                    V p = orig[(i + n - 1) % n], c = orig[i], q = orig[(i + 1) % n];
                    V u1 = unit(c - p), u2 = unit(q - c);
                    V b = u2 - u1;
                    double bl = std::sqrt(len2(b));
                    if (bl > 1e-6) nxtA[i] = c + b * (apexOff / bl);
                    else nxtA[i] = c;
                }
                // blend with previous A for smoothing
                for (int i = 0; i < n; i++) A[i] = { (A[i].x + nxtA[i].x)*0.5, (A[i].y + nxtA[i].y)*0.5 };
            }
        }
        CUM[0] = 0;
        for (int k = 1; k <= need + 1; k++) {
            V p = A[(k - 1) % n], q = A[k % n];
            double dx = q.x - p.x, dy = q.y - p.y;
            CUM[k] = CUM[k - 1] + std::sqrt(dx * dx + dy * dy);
        }
    }
};

struct Sim {
    const Track* tr;
    Pod q[MAXP];
    int pods, turn, cap, baseTurn;
    bool solo;

    static inline bool throughR(V move, V rel, double r2) {
        const double c = len2(rel) - r2;
        if (c < 0) return true;
        const double d = dot(move, rel);
        if (d <= 0) return false;
        const double l = len2(move);
        return d < l ? d * d > c * l : l - 2 * d + c < 0;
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
        p.age = 0;
        if (p.passed == tr->need) p.done = when;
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
    static inline void bounce(Pod& a, Pod& b, bool sa, bool sb) {
        const double dx = a.x - b.x, dy = a.y - b.y;
        const double r2 = dx * dx + dy * dy;
        if (r2 < 1.e-12) return;
        const double ma = sa ? .1 : 1., mb = sb ? .1 : 1., inv = 1. / std::sqrt(r2);
        const double f = -(dx * (a.vx - b.vx) + dy * (a.vy - b.vy)) * inv / (ma + mb);
        const double s = (f + (f > 120. ? f : 120.)) * inv;
        const double kx = dx * s, ky = dy * s;
        a.vx += kx * ma; a.vy += ky * ma;
        b.vx -= kx * mb; b.vy -= ky * mb;
        if (r2 < 640000.00000001) {
            const double z = 400.000005 * inv - .5;
            a.x += dx * z; a.y += dy * z;
            b.x -= dx * z; b.y -= dy * z;
        }
    }

    // dirW[i] = desired direction (unit), power[i]
    inline void step(const V* dirW, const int* power, double earlCoef) {
        V dir[MAXP]; bool shield[MAXP];
        const int P = pods;
        for (int i = 0; i < P; i++) {
            Pod& p = q[i];
            if (p.state) { shield[i] = false; continue; }
            const V u = {p.ux, p.uy}, z = dirW[i];
            if (!turn || dot(u, z) > COS18) dir[i] = z;
            else { const double s = cross(u, z) > 0 ? SIN18 : -SIN18; dir[i] = {COS18 * u.x - s * u.y, s * u.x + COS18 * u.y}; }
        }
        for (int i = 0; i < P; i++) {
            Pod& p = q[i]; if (p.state) continue;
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
        for (int i = 0; i < P; i++) if (!q[i].state) ++q[i].age;
        V from[MAXP]; double since[MAXP] = {};
        for (int i = 0; i < P; i++) from[i] = {q[i].x, q[i].y};
        double left = 1;
        for (int iter = 0;;) {
            double dt = left;
            int x = -1, y = -1;
            for (int i = 0; i < P - 1; i++) if (!q[i].state) {
                for (int j = i + 1; j < P; j++) if (!q[j].state) {
                    V d = {q[i].x - q[j].x, q[i].y - q[j].y};
                    V v = {q[i].vx - q[j].vx, q[i].vy - q[j].vy};
                    const double t = hit(d, v, dt);
                    if (t < dt) { dt = t; x = i; y = j; }
                }
            }
            for (int i = 0; i < P; i++) if (!q[i].state) { q[i].x += q[i].vx * dt; q[i].y += q[i].vy * dt; }
            if (x < 0) break;
            const double now = 1 - left + dt;
            bounce(q[x], q[y], shield[x], shield[y]);
            check(x, from[x], since[x], now, earlCoef); check(y, from[y], since[y], now, earlCoef);
            from[x] = {q[x].x, q[x].y}; from[y] = {q[y].x, q[y].y}; since[x] = since[y] = now;
            left -= dt;
            if (left <= 1.e-12) break;
            if (++iter > cap) break;
        }
        for (int i = 0; i < P; i++) {
            Pod& p = q[i]; if (p.state) continue;
            p.x = std::floor(p.x + .5);
            p.y = std::floor(p.y + .5);
            p.vx = std::trunc(.85 * p.vx);
            p.vy = std::trunc(.85 * p.vy);
            check(i, from[i], since[i], 1, earlCoef);
        }
        if (solo) {
            for (int i = 0; i < P; i++) if (!q[i].state) {
                if (q[i].passed >= tr->need) { q[i].state = 1; q[i].vx = 0; q[i].vy = 0; }
                else if (q[i].age >= (q[i].passed > 0 ? 101 : 100)) { q[i].state = 2; q[i].vx = 0; q[i].vy = 0; }
            }
        }
    }
};
} // namespace fsim

using namespace fsim;

#ifndef HOR
#define HOR 14
#endif
#ifndef MIDT
#define MIDT 7
#endif
#ifndef VPROJ
#define VPROJ 1.7
#endif
#ifndef EARLCOEF
#define EARLCOEF 16.0
#endif
#ifndef PENB
#define PENB 100.0
#endif
#ifndef PENS
#define PENS 60.0
#endif
#ifndef OW
#define OW 0.1
#endif
#ifndef APEX
#define APEX 0.0
#endif
#ifndef BUDGET
#define BUDGET 56.0
#endif
#ifndef FIRSTB
#define FIRSTB 200.0
#endif
#ifndef TEMP0
#define TEMP0 150.0
#endif
#ifndef ALLOWBOOSTSEED
#define ALLOWBOOSTSEED 1
#endif

static const int MAXH = 32;
static double TCOS[361], TSIN[361]; // indexed by turn + 180, angle = turn*0.1 deg

struct Gene { short t, p; }; // t in [-180, 180] (tenths of degree relative turn), p = 0..200 or SHIELD(-1) or BOOST(650)
struct Plan { Gene g[MAXH]; };

static Track trk;
static int NCP, NEED, PODS;
static bool SOLO;
static int turnNo = 0;
static int allowShield = 1;
static V cpIn[MAXC];

static double myUx = 0, myUy = 0;
static int myPassed = 0, myCd = 0, myBoost = 1, myAge = 0;
static int oppPassed[MAXP], oppAge[MAXP], oppBoost[MAXP], oppState[MAXP];
static double oppDone[MAXP];
static double prevVx[MAXP], prevX[MAXP], prevY[MAXP];

static uint64_t rngState = 88172645463325252ULL;
static inline uint32_t xrnd() {
    rngState ^= rngState << 13;
    rngState ^= rngState >> 7;
    rngState ^= rngState << 17;
    return (uint32_t)(rngState >> 32);
}
static inline int rint(int n) { return (int)(xrnd() % (uint32_t)n); }
static inline double rnd01() { return (xrnd() & 0xFFFFFF) * (1.0 / 16777216.0); }

// pursuit policy (used for opponents and seed/tail genes)
static inline void pursuit(const Sim& s, int i, V& dir, int& pw, int* turnOut = nullptr) {
    const Pod& p = s.q[i];
    int ni = (p.passed + 1) % trk.n;
    V A = trk.A[ni];
    double dx = A.x - (p.x + 3.0 * p.vx);
    double dy = A.y - (p.y + 3.0 * p.vy);
    // signed angle from u to (dx, dy): cross(u, d) = ux*dy - uy*dx, dot = ux*dx + uy*dy
    double cr = p.ux * dy - p.uy * dx;
    double dt = p.ux * dx + p.uy * dy;
    double ang = std::atan2(cr, dt);
    double a = ang / 0.3141592653589793; // in units of 18 deg
    if (a > 1) a = 1; if (a < -1) a = -1;
    // desired direction after turning by a*18 deg
    double rad = a * 0.3141592653589793;
    double c = std::cos(rad), ss = std::sin(rad);
    dir = {p.ux * c - p.uy * ss, p.uy * c + p.ux * ss};
    pw = (std::fabs(ang) < 1.6) ? 200 : 20;
    if (turnOut) *turnOut = (int)(a * 180.0 + (a >= 0 ? 0.5 : -0.5));
}

static inline double podValue(const Pod& p, double w0turn, double needVal, double cumNeed) {
    if (p.passed >= trk.need) {
        return needVal + 40000.0 - 3000.0 * (p.done - w0turn);
    }
    int ni = (p.passed + 1) % trk.n;
    double px = p.x + VPROJ * p.vx, py = p.y + VPROJ * p.vy;
    double dx = trk.A[ni].x - px, dy = trk.A[ni].y - py;
    double dist = std::sqrt(dx * dx + dy * dy);
    return 1500.0 * p.passed + trk.CUM[p.passed + 1] - dist + p.passBonus;
}

static long long evalCount = 0;

static double evalPlan(const Plan& pl, const Sim& w0, bool saveEnd) {
    Sim s = w0;
    V dirs[MAXP]; int pws[MAXP];
    const int P = s.pods, H = HOR;
    double w0turn = w0.turn;
    Pod midQ[MAXP];
    double pen = 0;
    for (int t = 0; t < H; t++) {
        Gene g = pl.g[t];
        // our pod direction from relative turn gene
        if (t == 0) {
            double rad = g.t * (PI / 1800.0);
            double c = std::cos(rad), ss = std::sin(rad);
            V z = {s.q[0].ux * c - s.q[0].uy * ss, s.q[0].uy * c + s.q[0].ux * ss};
            // convert to integer target and back for exactness on first move
            int tx = (int)std::floor(s.q[0].x + z.x * 100000.0 + 0.5);
            int ty = (int)std::floor(s.q[0].y + z.y * 100000.0 + 0.5);
            V want = {(double)tx - s.q[0].x, (double)ty - s.q[0].y};
            dirs[0] = unit(want);
        } else {
            dirs[0] = {s.q[0].ux * TCOS[g.t + 180] - s.q[0].uy * TSIN[g.t + 180],
                       s.q[0].uy * TCOS[g.t + 180] + s.q[0].ux * TSIN[g.t + 180]};
        }
        pws[0] = g.p;
        if (g.p == BOOST) pen += PENB; else if (g.p == SHIELD) pen += PENS;
        for (int i = 1; i < P; i++) {
            if (s.q[i].state) { dirs[i] = {1, 0}; pws[i] = 0; }
            else pursuit(s, i, dirs[i], pws[i]);
        }
        s.step(dirs, pws, EARLCOEF);
        if (t + 1 == MIDT) {
            for (int i = 0; i < P; i++) midQ[i] = s.q[i];
        }
        if (!s.solo) {
            bool fin0 = s.q[0].done < 1e8, fin1 = P > 1 && s.q[1].done < 1e8;
            if (fin0 || fin1) {
                double sc;
                if (s.q[0].done < s.q[1].done) sc = 1e8 - s.q[0].done * 1000.0;
                else sc = -1e8 - s.q[1].done * 1000.0 - podValue(s.q[0], w0turn, NEED * 1500.0, trk.CUM[NEED]) * 0.01;
                return sc - pen;
            }
        } else {
            if (s.q[0].state == 1) {
                int better = 0;
                for (int j = 1; j < P; j++) if (s.q[j].state == 1 && s.q[j].done < s.q[0].done) better++;
                return 1e7 + (P - better) * 1000000.0 - s.q[0].done * 100.0 - pen;
            }
            if (s.q[0].state == 2) return -1e8 - pen;
        }
    }
    double needVal = 1500.0 * trk.need, cumNeed = trk.CUM[trk.need];
    double ownEnd = podValue(s.q[0], w0turn, needVal, cumNeed);
    double ownMid = podValue(midQ[0], w0turn, needVal, cumNeed);
    double ownScore = ownEnd + 0.25 * ownMid;
    if (!s.solo) {
        double opEnd = podValue(s.q[1], w0turn, needVal, cumNeed);
        double opMid = podValue(midQ[1], w0turn, needVal, cumNeed);
        return ownScore - OW * (opEnd + 0.25 * opMid) - pen;
    }
    if (P == 1) return ownScore - pen;
    double oppSum = 0;
    for (int j = 1; j < P; j++) oppSum += podValue(s.q[j], w0turn, needVal, cumNeed) + 0.25 * podValue(midQ[j], w0turn, needVal, cumNeed);
    return ownScore - OW * (oppSum / (P - 1)) - pen;
}

static void sanitizePlan(Plan& pl, int myBoostAvail) {
    bool usedB = false;
    for (int t = 0; t < HOR; t++) {
        if (pl.g[t].p == BOOST) {
            if (!myBoostAvail || usedB) pl.g[t].p = 200;
            else usedB = true;
        } else if (pl.g[t].p == SHIELD && !allowShield) pl.g[t].p = 200;
        if (pl.g[t].t < -180) pl.g[t].t = -180;
        if (pl.g[t].t > 180) pl.g[t].t = 180;
        if (pl.g[t].p < -1) pl.g[t].p = 0;
        if (pl.g[t].p > 200 && pl.g[t].p != BOOST) pl.g[t].p = 200;
    }
}

static void seedPursuit(Plan& out, const Sim& w0, int mode) {
    Sim s = w0;
    V dirs[MAXP]; int pws[MAXP];
    for (int t = 0; t < HOR; t++) {
        V dir; int pw, tr;
        if (s.q[0].state) { tr = 0; pw = 200; dir = {1, 0}; }
        else {
            pursuit(s, 0, dir, pw, &tr);
            if (mode == 1) pw = 200;
            if (mode == 2 && s.q[0].boost && s.q[0].cd == 0 && std::abs(tr) < 30 && t < 3) pw = BOOST;
            if (s.q[0].cd) pw = 0;
        }
        out.g[t].t = (short)tr; out.g[t].p = (short)pw;
        dirs[0] = dir; pws[0] = pw;
        for (int i = 1; i < s.pods; i++) {
            if (s.q[i].state) { dirs[i] = {1, 0}; pws[i] = 0; }
            else pursuit(s, i, dirs[i], pws[i]);
        }
        s.step(dirs, pws, EARLCOEF);
    }
    sanitizePlan(out, myBoost);
    out.g[0].p = out.g[0].p; // keep
}

static inline void mutateGene(Gene& g, bool allowB, bool allowS) {
    int r = rint(100);
    if (r < 30) {
        // perturb turn by up to +-9 deg (in tenths: +-90)
        g.t = std::max(-180, std::min(180, (int)g.t + rint(181) - 90));
    } else if (r < 45) {
        // larger turn perturbation up to +-18 deg
        g.t = std::max(-180, std::min(180, (int)g.t + rint(361) - 180));
    } else if (r < 60) {
        // reset turn toward straight (-1..1 -> small)
        g.t = std::max(-180, std::min(180, (int)(g.t * 0.3) + rint(61) - 30));
    } else if (r < 80) {
        // thrust change
        int c = rint(10);
        if (c < 4) g.p = 200;
        else if (c < 6) g.p = 0;
        else if (c < 7) g.p = 20;
        else g.p = std::max(0, std::min(200, (int)(g.p > 200 ? 200 : g.p) + rint(81) - 40));
    } else if (r < 86 && allowB) {
        g.p = BOOST;
    } else if (r < 89 && allowS) {
        g.p = SHIELD;
    } else {
        // joint turn + thrust tweak
        g.t = std::max(-180, std::min(180, (int)g.t + rint(121) - 60));
        int np = (int)(g.p > 200 ? 200 : g.p) + rint(101) - 50;
        g.p = std::max(0, std::min(200, np));
    }
}

static Plan prevPlan;
static bool hasPrevPlan = false;
static Plan globalBestPlan;

static void runSearch(const Sim& w0, double budgetMs, int maxEvals, int& outTx, int& outTy, int& outPw) {
    auto tStart = std::chrono::steady_clock::now();
    long long startEval = evalCount;

    Plan seeds[5];
    seedPursuit(seeds[0], w0, 0);
    seedPursuit(seeds[1], w0, 1);
    seedPursuit(seeds[2], w0, 2);
    seeds[3] = seeds[0]; for (int m = 0; m < 4; m++) mutateGene(seeds[3].g[rint(HOR)], myBoost, allowShield);
    seeds[4] = seeds[1]; for (int m = 0; m < 4; m++) mutateGene(seeds[4].g[rint(HOR)], myBoost, allowShield);

    Plan best;
    double bestScore = -1e300;
    for (int i = 0; i < 5; i++) {
        double sc = evalPlan(seeds[i], w0, true); evalCount++;
        if (sc > bestScore) { bestScore = sc; best = seeds[i]; }
    }
    if (hasPrevPlan) {
        Plan sh = prevPlan;
        for (int t = 0; t < HOR - 1; t++) sh.g[t] = prevPlan.g[t + 1];
        sh.g[HOR - 1] = seeds[0].g[HOR - 1];
        sanitizePlan(sh, myBoost);
        double sc = evalPlan(sh, w0, true); evalCount++;
        if (sc > bestScore) { bestScore = sc; best = sh; }
        // also unshifted variant
        Plan sh2 = prevPlan;
        sh2.g[HOR - 1] = seeds[1].g[HOR - 1];
        sanitizePlan(sh2, myBoost);
        double sc2 = evalPlan(sh2, w0, true); evalCount++;
        if (sc2 > bestScore) { bestScore = sc2; best = sh2; }
    }

    Plan cur = best;
    double curScore = bestScore;
    double T = TEMP0;
    long long it = 0;
    int sinceBest = 0;

    for (;; ++it) {
        if ((it & 63) == 0) {
            if (maxEvals > 0 && (evalCount - startEval) >= maxEvals) break;
            if (maxEvals <= 0) {
                double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tStart).count();
                if (ms >= budgetMs) break;
            }
            // reheat periodically
            if (it > 0 && (it % 4096) == 0) T = TEMP0 * 0.8;
        }
        Plan cand = cur;
        int k = rint(2) ? (rint(HOR)) : std::min(rint(HOR), rint(HOR));
        bool ab = myBoost && true, as = allowShield != 0;
        // only allow boost in mutation if myBoost (gene's own boost flag in sim handles cooldown; disallow if cooldown early? sim handles)
        mutateGene(cand.g[k], myBoost != 0, as);
        if (rint(16) == 0) {
            int k2 = rint(HOR);
            mutateGene(cand.g[k2], myBoost != 0, as);
        }
        sanitizePlan(cand, myBoost);
        double sc = evalPlan(cand, w0, true); evalCount++;

        if (sc > bestScore) { bestScore = sc; best = cand; sinceBest = 0; }
        else sinceBest++;

        if (sc >= curScore || rnd01() < std::exp((sc - curScore) / T)) {
            cur = cand; curScore = sc;
        }
        T *= 0.9992;
        if (T < 12.0) T = 12.0;
        if (sinceBest > 3000) {
            cur = best; curScore = bestScore;
            for (int m = 0; m < 3; m++) mutateGene(cur.g[rint(HOR)], myBoost != 0, as);
            sanitizePlan(cur, myBoost);
            curScore = evalPlan(cur, w0, true); evalCount++;
            if (curScore > bestScore) { bestScore = curScore; best = cur; }
            T = TEMP0 * 0.5;
            sinceBest = 0;
        }
    }

    prevPlan = best;
    hasPrevPlan = true;
    globalBestPlan = best;

    // Compute exact first order (tx, ty, pw) matching t=0 simulation
    double rad = best.g[0].t * (PI / 1800.0);
    double c = std::cos(rad), ss = std::sin(rad);
    V z = {w0.q[0].ux * c - w0.q[0].uy * ss, w0.q[0].uy * c + w0.q[0].ux * ss};
    outTx = (int)std::floor(w0.q[0].x + z.x * 100000.0 + 0.5);
    outTy = (int)std::floor(w0.q[0].y + z.y * 100000.0 + 0.5);
    if (outTx == (int)w0.q[0].x && outTy == (int)w0.q[0].y) outTx++;
    outPw = best.g[0].p;
}

static void updateSelfU(int tx, int ty, int power, double px, double py) {
    V u = {myUx, myUy};
    V want = {(double)tx - px, (double)ty - py};
    V z = unit(want);
    V dir;
    if (!turnNo || dot(u, z) > COS18) dir = z;
    else { const double s = cross(u, z) > 0 ? SIN18 : -SIN18; dir = {COS18 * u.x - s * u.y, s * u.x + COS18 * u.y}; }
    myUx = dir.x; myUy = dir.y;
    if (power == SHIELD) myCd = 3;
    else if (myCd > 0) myCd--;
    else if (power == BOOST && myBoost) myBoost = 0;
}

int main() {
    for (int i = -180; i <= 180; i++) {
        double a = i * (PI / 1800.0);
        TCOS[i + 180] = std::cos(a); TSIN[i + 180] = std::sin(a);
    }
    int laps;
    if (scanf("%d%d", &laps, &NCP) != 2) return 0;
    for (int i = 0; i < NCP; i++) { if (scanf("%lf%lf", &cpIn[i].x, &cpIn[i].y) != 2) return 0; }
    if (scanf("%d", &PODS) != 1) return 0;
    SOLO = (PODS != 2);
    allowShield = (PODS > 1);
    NEED = laps * NCP;
    trk.init(cpIn, NCP, APEX, 30);
    rngState = 88172645463325252ULL ^ (uint64_t)(cpIn[0].x * 131 + cpIn[0].y);

    int in[MAXP][6];
    for (;;) {
        bool ok = true;
        for (int i = 0; i < PODS; i++) {
            for (int j = 0; j < 6; j++) if (scanf("%d", &in[i][j]) != 1) { ok = false; break; }
            if (!ok) break;
        }
        if (!ok) return 0;

        Sim w0{};
        w0.tr = &trk; w0.pods = PODS; w0.turn = turnNo; w0.baseTurn = turnNo; w0.solo = SOLO;
        w0.cap = PODS <= 4 ? 24 : 4 * PODS * (PODS - 1) / 2;

        static int lastMyPassed = -1;
        for (int i = 0; i < PODS; i++) {
            Pod& p = w0.q[i];
            p.x = in[i][0]; p.y = in[i][1]; p.vx = in[i][2]; p.vy = in[i][3];
            int nx = in[i][5];
            p.passBonus = 0;
            if (i == 0) {
                if (turnNo == 0) {
                    V tg = cpIn[1 % NCP];
                    V u = unit(V{tg.x - p.x, tg.y - p.y});
                    myUx = u.x; myUy = u.y;
                }
                if (nx >= 0) {
                    while (myPassed < NEED && (myPassed + 1) % NCP != nx) myPassed++;
                }
                if (turnNo == 0) { lastMyPassed = myPassed; myAge = 0; }
                else {
                    if (myPassed != lastMyPassed) { myAge = 0; lastMyPassed = myPassed; }
                    else myAge++;
                }
                p.passed = myPassed; p.ux = myUx; p.uy = myUy;
                p.cd = myCd; p.boost = myBoost; p.age = myAge; p.state = 0; p.done = 1e9;
            } else {
                if (turnNo == 0) { oppPassed[i] = 0; oppAge[i] = 0; oppBoost[i] = 1; oppState[i] = 0; }
                if (nx < 0) {
                    oppState[i] = (oppPassed[i] >= NEED) ? 1 : 2;
                    if (oppDone[i] > 1e8) oppDone[i] = turnNo;
                    p.state = oppState[i]; p.passed = oppPassed[i];
                    p.done = oppDone[i]; p.ux = 1; p.uy = 0; p.cd = 0; p.boost = 0; p.age = 0;
                } else {
                    int oldP = oppPassed[i];
                    while (oppPassed[i] < NEED && (oppPassed[i] + 1) % NCP != nx) oppPassed[i]++;
                    if (oppPassed[i] > oldP) oppAge[i] = 0; else oppAge[i]++;
                    double deg = in[i][4] * (PI / 180.0);
                    if (in[i][4] < 0) {
                        V tg = cpIn[nx];
                        V u = unit(V{tg.x - p.x, tg.y - p.y});
                        p.ux = u.x; p.uy = u.y;
                    } else { p.ux = std::cos(deg); p.uy = std::sin(deg); }
                    p.passed = oppPassed[i];
                    p.cd = 0; p.boost = 0; p.state = 0; p.age = oppAge[i]; p.done = 1e9;
                }
            }
            prevX[i] = p.x; prevY[i] = p.y; prevVx[i] = p.vx;
        }

        int tx, ty, pw;
        double budget = turnNo == 0 ? FIRSTB : BUDGET;
        runSearch(w0, budget, -1, tx, ty, pw);

        printf("%d %d ", tx, ty);
        if (pw == SHIELD) printf("SHIELD\n");
        else if (pw == BOOST) printf("BOOST\n");
        else printf("%d\n", pw);
        fflush(stdout);

        updateSelfU(tx, ty, pw, w0.q[0].x, w0.q[0].y);
        turnNo++;
    }
    return 0;
}
