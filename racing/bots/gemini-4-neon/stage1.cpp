#pragma GCC optimize("O3")
#pragma GCC target("avx2,fma")

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#ifndef HORIZON
#define HORIZON 11
#endif
#ifndef TAIL_LEN
#define TAIL_LEN 3
#endif
#ifndef CP_BONUS
#define CP_BONUS 2000.0
#endif
#ifndef VEL_W
#define VEL_W 0.55
#endif
#ifndef ANG_W
#define ANG_W 145.0
#endif
#ifndef BOOST_VAL_PRIME
#define BOOST_VAL_PRIME 850.0
#endif
#ifndef BOOST_VAL_HOLD
#define BOOST_VAL_HOLD 2050.0
#endif
#ifndef APEX_SHIFT
#define APEX_SHIFT 220.0
#endif
#ifndef OPP_W_DUEL
#define OPP_W_DUEL 0.85
#endif
#ifndef RISK_PEN
#define RISK_PEN 0.20
#endif
#ifndef SHIELD_HYST
#define SHIELD_HYST 550.0
#endif
#ifndef USE_IBR
#define USE_IBR 1
#endif
#ifndef USE_DECAY
#define USE_DECAY 1
#endif
#ifndef USE_MINIMAX
#define USE_MINIMAX 1
#endif

namespace {

constexpr double PI = 3.141592653589793;
constexpr double DEG2RAD = PI / 180.0;
constexpr double MAX_TURN_RAD = 18.0 * DEG2RAD;
constexpr double COS18 = 0.9510565162951536;
constexpr double SIN18 = 0.30901699437494745;
constexpr int MAXP = 8;
constexpr int MAXC = 16;
constexpr int MAX_LEGS = 32;
constexpr int SHIELD_POW = -1;
constexpr int BOOST_POW = 650;
constexpr int H = HORIZON;

struct V {
    double x = 0, y = 0;
};
inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y}; }
inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y}; }
inline V operator*(V a, double k) { return {a.x * k, a.y * k}; }
inline double dot(V a, V b) { return a.x * b.x + a.y * b.y; }
inline double cross(V a, V b) { return a.x * b.y - a.y * b.x; }
inline double len2(V a) { return a.x * a.x + a.y * a.y; }
inline double len(V a) { return std::sqrt(len2(a)); }
inline V unit(V a) { return a * (1.0 / std::sqrt(std::max(1e-20, len2(a)))); }

struct Rng {
    uint64_t s = 0x9e3779b97f4a7c15ULL;
    inline uint64_t next() {
        uint64_t x = s;
        x ^= x >> 12;
        x ^= x << 25;
        x ^= x >> 27;
        s = x;
        return x * 2685821657736338717ULL;
    }
    inline double uniform01() {
        return (next() >> 11) * (1.0 / 9007199254740992.0);
    }
    inline double uniform(double lo, double hi) {
        return lo + (hi - lo) * uniform01();
    }
    inline int randint(int n) {
        return int(next() % uint64_t(n));
    }
};

struct Pod {
    V p{}, v{}, u{1, 0};
    int passed = 0;
    int cooldown = 0;
    int boost = 1;
    int state = 0;
    double lastLeg = 1e9;
    double done = 1e9;
};

struct Act {
    float ang = 0.0f;
    float cs = 1.0f;
    float sn = 0.0f;
    int16_t pow = 200;

    inline void setAng(float a) {
        ang = a;
        if (a >= float(MAX_TURN_RAD - 1e-5) && a <= float(MAX_TURN_RAD + 1e-5)) {
            cs = float(COS18); sn = float(SIN18);
        } else if (a <= float(-MAX_TURN_RAD + 1e-5) && a >= float(-MAX_TURN_RAD - 1e-5)) {
            cs = float(COS18); sn = float(-SIN18);
        } else if (std::fabs(a) < 1e-6f) {
            cs = 1.0f; sn = 0.0f;
        } else {
            cs = float(std::cos(double(a)));
            sn = float(std::sin(double(a)));
        }
    }
};

inline Act makeAct(float a, int16_t p) {
    Act x;
    x.setAng(a);
    x.pow = p;
    return x;
}

struct Track {
    int n = 0;
    int laps = 3;
    int need = 0;
    V cp[MAXC]{};
    V legDir[MAX_LEGS]{};
    V nxtDir[MAX_LEGS]{};
    V apexPt[MAX_LEGS]{};
    double legLen[MAX_LEGS]{};
    double futureMaxLeg[MAX_LEGS + 1]{};
    double maxLegLen = 6000.0;
    double cumDist[MAX_LEGS + 1]{};

    inline V target(int passed) const {
        return cp[(passed + 1) % n];
    }

    void init(int laps_, int n_, const V* cps) {
        laps = laps_;
        n = n_;
        need = n * laps;
        for (int i = 0; i < n; ++i) cp[i] = cps[i];
        maxLegLen = 0.0;
        for (int k = 0; k < need; ++k) {
            V a = cp[k % n];
            V b = cp[(k + 1) % n];
            V d = b - a;
            legLen[k] = std::max(600.0, len(d));
            legDir[k] = unit(d);
            if (legLen[k] > maxLegLen) maxLegLen = legLen[k];
        }
        futureMaxLeg[need] = 0.0;
        for (int k = need - 1; k >= 0; --k) {
            futureMaxLeg[k] = std::max(legLen[k], futureMaxLeg[k + 1]);
        }
        for (int k = 0; k < need; ++k) {
            V tgt = cp[(k + 1) % n];
            if (k < need - 1) {
                nxtDir[k] = legDir[k + 1];
                apexPt[k] = tgt + nxtDir[k] * APEX_SHIFT;
            } else {
                nxtDir[k] = legDir[k];
                apexPt[k] = tgt;
            }
        }
        cumDist[0] = legLen[0];
        for (int k = 0; k < need - 1; ++k) {
            double seg = std::max(600.0, len(apexPt[k + 1] - apexPt[k]));
            cumDist[k + 1] = cumDist[k] + seg + CP_BONUS;
        }
        cumDist[need] = cumDist[need - 1] + 5000.0;
    }
};

inline bool throughCP(V move, V rel) {
    const double c = len2(rel) - 360000.0;
    if (c < 0.0) return true;
    const double d = dot(move, rel);
    if (d <= 0.0) return false;
    const double l = len2(move);
    return d < l ? d * d > c * l : l - 2.0 * d + c < 0.0;
}

inline V applyRot(V u, const Act& a, bool firstTurn) {
    if (firstTurn) {
        return {double(a.cs), double(a.sn)};
    }
    if (a.ang >= float(MAX_TURN_RAD - 1e-5)) {
        return {COS18 * u.x - SIN18 * u.y, SIN18 * u.x + COS18 * u.y};
    }
    if (a.ang <= float(-MAX_TURN_RAD + 1e-5)) {
        return {COS18 * u.x + SIN18 * u.y, -SIN18 * u.x + COS18 * u.y};
    }
    double c = double(a.cs), s = double(a.sn);
    return {c * u.x - s * u.y, s * u.x + c * u.y};
}

inline V applyTargetRot(V u, V p, int ox, int oy, bool firstTurn) {
    V want = {double(ox) - p.x, double(oy) - p.y};
    V z = unit(want);
    if (firstTurn || dot(u, z) > COS18) return z;
    double s = cross(u, z) > 0.0 ? SIN18 : -SIN18;
    return {COS18 * u.x - s * u.y, s * u.x + COS18 * u.y};
}

inline void actToTarget(const Pod& pod, const Act& a, bool firstTurn, int& ox, int& oy) {
    V dir;
    if (firstTurn) {
        dir = {std::cos(double(a.ang)), std::sin(double(a.ang))};
    } else if (a.ang >= float(MAX_TURN_RAD - 1e-5)) {
        constexpr double C25 = 0.9063077870366499, S25 = 0.42261826174069944;
        dir = {C25 * pod.u.x - S25 * pod.u.y, S25 * pod.u.x + C25 * pod.u.y};
    } else if (a.ang <= float(-MAX_TURN_RAD + 1e-5)) {
        constexpr double C25 = 0.9063077870366499, S25 = 0.42261826174069944;
        dir = {C25 * pod.u.x + S25 * pod.u.y, -S25 * pod.u.x + C25 * pod.u.y};
    } else {
        double c = std::cos(double(a.ang)), s = std::sin(double(a.ang));
        dir = {c * pod.u.x - s * pod.u.y, s * pod.u.x + c * pod.u.y};
    }
    ox = int(std::llround(pod.p.x + dir.x * 100000.0));
    oy = int(std::llround(pod.p.y + dir.y * 100000.0));
    if (ox == int(pod.p.x) && oy == int(pod.p.y)) ox += 1000;
}

inline double angleDiff(V u, V targetDir) {
    return std::atan2(cross(u, targetDir), dot(u, targetDir));
}

inline void applyPodControls(Pod& p, const Act& a, int turn) {
    p.u = applyRot(p.u, a, turn == 0);
    if (a.pow < 0) {
        p.cooldown = 3;
    } else if (p.cooldown > 0) {
        --p.cooldown;
    } else {
        int w = a.pow;
        if (w == BOOST_POW) {
            if (p.boost) p.boost = 0;
            else w = 200;
        }
        p.v.x += p.u.x * w;
        p.v.y += p.u.y * w;
    }
}

inline void finishSoloMove(Pod& p, int turn, const Track& tr) {
    const V from = p.p;
    p.p.x = std::floor(p.p.x + p.v.x + 0.5);
    p.p.y = std::floor(p.p.y + p.v.y + 0.5);
    p.v.x = std::trunc(0.85 * p.v.x);
    p.v.y = std::trunc(0.85 * p.v.y);

    if (p.passed < tr.need) {
        const V d = tr.target(p.passed) - from;
        const V m = p.p - from;
        if (throughCP(m, d)) {
            const double c = len2(d) - 360000.0;
            const double b = dot(m, d);
            const double f = c <= 0.0 ? 0.0 : c / (b + std::sqrt(std::max(0.0, b * b - len2(m) * c)));
            const double when = double(turn) + f;
            ++p.passed;
            if (p.passed == tr.need - 1) p.lastLeg = when;
            if (p.passed == tr.need) {
                p.done = when;
                p.state = 1;
            }
        }
    }
}

inline void stepSolo(Pod& p, const Act& a, int turn, const Track& tr) {
    applyPodControls(p, a, turn);
    finishSoloMove(p, turn, tr);
}

inline double hitTime(V d, V v, double top) {
    const double b = dot(d, v), c = len2(d) - 640000.0;
    if (c < -0.0001) return 0.0;
    if (b >= 0.0) return 2.0;
    if (c <= 0.0) return 0.0;
    if (c > -2.0 * b * top) return 2.0;
    const double a = len2(v), det = b * b - a * c;
    if (det <= 0.0) return 2.0;
    const double s = c / (std::sqrt(det) - b);
    return s < top ? s : 2.0;
}

inline void bouncePods(Pod& a, Pod& b, bool sa, bool sb) {
    const V d = a.p - b.p;
    const double r2 = len2(d);
    if (r2 < 1e-12) return;
    const double ma = sa ? 0.1 : 1.0, mb = sb ? 0.1 : 1.0, inv = 1.0 / std::sqrt(r2);
    const double f = -dot(d, a.v - b.v) * inv / (ma + mb);
    const V k = d * ((f + std::max(f, 120.0)) * inv);
    a.v = a.v + k * ma;
    b.v = b.v - k * mb;
    if (r2 < 640000.00000001) {
        const V z = d * (400.000005 * inv - 0.5);
        a.p = a.p + z;
        b.p = b.p - z;
    }
}

inline void checkPass(Pod& p, V from, double t0, double t1, int turn, const Track& tr) {
    if (p.passed >= tr.need) return;
    const V d = tr.target(p.passed) - from;
    const V m = p.p - from;
    if (!throughCP(m, d)) return;
    const double c = len2(d) - 360000.0;
    const double b = dot(m, d);
    const double f = c <= 0.0 ? 0.0 : c / (b + std::sqrt(std::max(0.0, b * b - len2(m) * c)));
    const double when = double(turn) + t0 + (t1 - t0) * f;
    ++p.passed;
    if (p.passed == tr.need - 1) p.lastLeg = when;
    if (p.passed == tr.need) p.done = when;
}

uint8_t stepMulti(Pod* q, int cnt, const Act* acts, int turn, const Track& tr, bool soloMode, int cap) {
    bool shield[MAXP]{};
    for (int i = 0; i < cnt; ++i) {
        if (q[i].state) continue;
        shield[i] = (acts[i].pow < 0);
        applyPodControls(q[i], acts[i], turn);
    }

    V from[MAXP];
    double since[MAXP]{};
    for (int i = 0; i < cnt; ++i) from[i] = q[i].p;

    uint8_t hitMask = 0;
    double left = 1.0;
    for (int iter = 0;;) {
        double dt = left;
        int x = -1, y = -1;
        for (int i = 0; i < cnt - 1; ++i) {
            if (q[i].state) continue;
            for (int j = i + 1; j < cnt; ++j) {
                if (q[j].state) continue;
                double t = hitTime(q[i].p - q[j].p, q[i].v - q[j].v, dt);
                if (t < dt) { dt = t; x = i; y = j; }
            }
        }
        for (int i = 0; i < cnt; ++i) {
            if (!q[i].state) {
                q[i].p.x += q[i].v.x * dt;
                q[i].p.y += q[i].v.y * dt;
            }
        }
        if (x < 0) break;
        hitMask |= uint8_t((1u << x) | (1u << y));
        double now = 1.0 - left + dt;
        bouncePods(q[x], q[y], shield[x], shield[y]);
        checkPass(q[x], from[x], since[x], now, turn, tr);
        checkPass(q[y], from[y], since[y], now, turn, tr);
        from[x] = q[x].p; from[y] = q[y].p;
        since[x] = since[y] = now;
        left -= dt;
        if (left <= 1e-12) break;
        if (++iter > cap) break;
    }

    for (int i = 0; i < cnt; ++i) {
        if (q[i].state) continue;
        q[i].p.x = std::floor(q[i].p.x + 0.5);
        q[i].p.y = std::floor(q[i].p.y + 0.5);
        q[i].v.x = std::trunc(0.85 * q[i].v.x);
        q[i].v.y = std::trunc(0.85 * q[i].v.y);
        checkPass(q[i], from[i], since[i], 1.0, turn, tr);
    }
    if (soloMode) {
        for (int i = 0; i < cnt; ++i) {
            if (!q[i].state && q[i].passed >= tr.need) {
                q[i].state = 1;
                q[i].v = {0, 0};
            }
        }
    }
    return hitMask;
}

inline Act fastRaceDriver(const Pod& pod, int turn, const Track& tr, bool allowTurn0Boost = false) {
    if (pod.passed >= tr.need) return makeAct(0.0f, 0);
    const V tgt = tr.target(pod.passed);
    const bool isLast = (pod.passed == tr.need - 1);
    V aim;
    if (isLast) {
        aim = tgt + unit(pod.p - tgt) * 520.0;
    } else {
        double d = len(tgt - pod.p);
        aim = tgt + tr.nxtDir[pod.passed] * std::min(480.0, d * 0.26);
    }
    V steer = (aim - pod.p) - pod.v * 2.6;
    if (len2(steer) < 100.0) steer = aim - pod.p;
    V want = unit(steer);
    double diff = (turn == 0) ? std::atan2(want.y, want.x) : angleDiff(pod.u, want);
    if (turn > 0) diff = std::max(-MAX_TURN_RAD, std::min(MAX_TURN_RAD, diff));
    Act act;
    act.setAng(float(diff));
    V newU = applyRot(pod.u, act, turn == 0);
    double align = dot(newU, want);
    act.pow = (align < -0.1) ? 0 : (align < 0.35 ? int16_t(200.0 * (align + 0.1) / 0.45) : 200);
    if (allowTurn0Boost && turn == 0 && pod.boost && pod.cooldown == 0 && tr.legLen[0] >= 0.72 * tr.maxLegLen && tr.legLen[0] > 4800.0) {
        act.pow = BOOST_POW;
    }
    return act;
}

inline void stepSoloTail(Pod& p, int turn, const Track& tr) {
    if (p.passed >= tr.need) return;
    const V tgt = tr.target(p.passed);
    const bool isLast = (p.passed == tr.need - 1);
    V aim;
    if (isLast) {
        aim = tgt;
    } else {
        const double d = len(tgt - p.p);
        aim = tgt + tr.nxtDir[p.passed] * std::min(460.0, d * 0.27);
    }
    V steer = (aim - p.p) - p.v * 2.5;
    if (len2(steer) < 100.0) steer = tgt - p.p;
    const V z = unit(steer);
    if (turn == 0 || dot(p.u, z) > COS18) {
        p.u = z;
    } else {
        const double s = cross(p.u, z) > 0.0 ? SIN18 : -SIN18;
        p.u = {COS18 * p.u.x - s * p.u.y, s * p.u.x + COS18 * p.u.y};
    }
    if (p.cooldown > 0) {
        --p.cooldown;
    } else {
        const double al = dot(p.u, z);
        const int w = (al > 0.30) ? 200 : (al > -0.10 ? int(200.0 * (al + 0.10) / 0.40) : 0);
        p.v.x += p.u.x * w;
        p.v.y += p.u.y * w;
    }
    finishSoloMove(p, turn, tr);
}

inline double computeBoostVal(const Pod& pod, int turn, const Track& tr) {
    if (!pod.boost || pod.passed >= tr.need) return BOOST_VAL_PRIME;
    const int k = pod.passed;
    const double curLeg = tr.legLen[k];
    const double remDist = len(tr.target(k) - pod.p);
    const double futMax = (k + 1 < tr.need) ? tr.futureMaxLeg[k + 1] : 0.0;
    const bool onPrimeStraight = (curLeg >= 0.80 * tr.maxLegLen && remDist >= 4200.0);
    const bool turn0Good = (turn == 0 && curLeg >= 0.72 * tr.maxLegLen && curLeg >= 5000.0);
    const bool lastChance = (k >= tr.need - 2) || (futMax <= curLeg * 1.15 && remDist >= 3500.0);
    return (onPrimeStraight || turn0Good || lastChance) ? BOOST_VAL_PRIME : BOOST_VAL_HOLD;
}

inline double evalPodState(const Pod& p, const Track& tr, double boostVal = BOOST_VAL_PRIME) {
    if (p.passed >= tr.need) {
        return 1e8 - p.done * 20000.0;
    }
    const int k = p.passed;
    const V apex = tr.apexPt[k];
    const V d = apex - p.p;
    const double rawDist = len(d);
    const double effDist = (k == tr.need - 1) ? std::max(0.0, rawDist - 580.0) : rawDist;
    const V dir = unit(d);

    double score = tr.cumDist[k] - effDist;

    if (k < tr.need - 1 && rawDist < 2600.0) {
        double w = 1.0 - rawDist / 2600.0;
        w = w * w * (3.0 - 2.0 * w);
        const V nxtDir = tr.nxtDir[k];
        const double vCur = dot(p.v, dir);
        const double vNxt = dot(p.v, nxtDir);
        const double aCur = dot(p.u, dir);
        const double aNxt = dot(p.u, nxtDir);
        score += (vCur * (1.0 - 0.65 * w) + vNxt * (0.65 * w)) * VEL_W;
        score += (aCur * (1.0 - 0.70 * w) + aNxt * (0.70 * w)) * ANG_W;
    } else {
        score += dot(p.v, dir) * VEL_W;
        score += dot(p.u, dir) * ANG_W;
    }

    score -= p.cooldown * 1500.0;
    if (p.boost) score += boostVal;
    return score;
}

// Precomputed opponent-only rollout table for 100% bit-exact Lazy Multi-Pod Fast-Path!
struct OppCache {
    int cnt = 0; // activeCnt (includes slot 0 unused here; opponents are 1..cnt-1)
    int multiH = 0;
    Pod stateBefore[H + 1][MAXP];   // state of opponent k BEFORE turn i
    V vMove[H][MAXP];               // opponent k's velocity AFTER thrust on turn i (if !oppSelfHit[i])
    bool oppSelfHit[H]{};           // true if two opponents collided with each other on turn i
    double endWeightedSum = 0.0;    // sum_{k=1..cnt-1} rivalW[k] * evalPodState(end_state[k])
    Act plans[MAXP][H];

    void build(const Pod* initPods, const int* activeIdx, int activeCnt_, int multiH_,
               const Act inPlans[MAXP][H], const double* rivalW, int turn,
               const Track& tr, bool isFFA, int cap) {
        cnt = activeCnt_;
        multiH = multiH_;
        for (int k = 1; k < cnt; ++k) {
            for (int i = 0; i < H; ++i) plans[k][i] = inPlans[k][i];
        }
        int oppCnt = cnt - 1;
        Pod oppSim[MAXP];
        for (int k = 0; k < oppCnt; ++k) oppSim[k] = initPods[activeIdx[k + 1]];

        for (int i = 0; i < multiH; ++i) {
            for (int k = 0; k < oppCnt; ++k) stateBefore[i][k + 1] = oppSim[k];
            // Record vMove after controls (used for exact hitTime screening)
            Act stepA[MAXP];
            for (int k = 0; k < oppCnt; ++k) {
                stepA[k] = plans[k + 1][i];
                Pod tmp = oppSim[k];
                if (!tmp.state) applyPodControls(tmp, stepA[k], turn + i);
                vMove[i][k + 1] = tmp.v;
            }
            if (oppCnt == 1) {
                oppSelfHit[i] = false;
                if (!oppSim[0].state) stepSolo(oppSim[0], stepA[0], turn + i, tr);
                if (isFFA && !oppSim[0].state && oppSim[0].passed >= tr.need) {
                    oppSim[0].state = 1; oppSim[0].v = {0, 0};
                }
            } else {
                uint8_t hm = stepMulti(oppSim, oppCnt, stepA, turn + i, tr, isFFA, cap);
                oppSelfHit[i] = (hm != 0);
            }
        }
        for (int k = 0; k < oppCnt; ++k) stateBefore[multiH][k + 1] = oppSim[k];

        // Compute baseline weighted opponent evaluation at end of horizon!
        endWeightedSum = 0.0;
        if (!isFFA && oppCnt >= 1) {
            Pod op = oppSim[0];
            int ot = turn + multiH;
            for (int i = multiH; i < H && op.passed < tr.need; ++i, ++ot) {
                stepSolo(op, plans[1][i], ot, tr);
            }
            for (int i = 0; i < TAIL_LEN && op.passed < tr.need; ++i, ++ot) {
                stepSoloTail(op, ot, tr);
            }
            endWeightedSum = rivalW[1] * evalPodState(op, tr);
        } else {
            for (int k = 0; k < oppCnt; ++k) {
                if (oppSim[k].state == 2) continue;
                endWeightedSum += rivalW[k + 1] * evalPodState(oppSim[k], tr);
            }
        }
    }
};

struct Agent {
    Track tr;
    int numPods = 1;
    bool isFFA = false;
    int cap = 24;
    int turn = 0;

    Pod pods[MAXP];
    Pod prevPods[MAXP];
    int prevNext[MAXP]{};
    int age[MAXP]{};
    Act lastMyAct{};
    int lastOutX = 0, lastOutY = 0;

    Act warmActs[H]{};
    bool hasWarm = false;
    Act oppWarmActs[MAXP][H]{};
    bool hasOppWarm[MAXP]{};
    Rng rng;

    void init(int laps, int n, const V* cps, int cars) {
        tr.init(laps, n, cps);
        numPods = cars;
        isFFA = (cars > 2);
        cap = (cars <= 4) ? 24 : 4 * cars * (cars - 1) / 2;
        turn = 0;
        hasWarm = false;
        for (int i = 0; i < cars; ++i) {
            pods[i] = Pod{};
            prevPods[i] = Pod{};
            prevNext[i] = 1 % n;
            age[i] = 0;
            hasOppWarm[i] = false;
        }
        rng.s = 0x517cc1b727220a95ULL ^ (uint64_t(n) << 16) ^ uint64_t(cars);
    }

    void inferDuelCollision(int oppIdx, V actualP0, V actualV0, V actualP1, V actualV1, int oppAng) {
        if (oppAng < 0) return;
        double rad = double(oppAng) * DEG2RAD;
        V oppU = {std::cos(rad), std::sin(rad)};
        Act oppA;
        if (turn == 1) {
            oppA.setAng(float(rad));
        } else {
            double d = angleDiff(prevPods[oppIdx].u, oppU);
            d = std::max(-MAX_TURN_RAD, std::min(MAX_TURN_RAD, d));
            oppA.setAng(float(d));
        }

        auto testPow = [&](int powVal) -> double {
            Pod sim[2] = {prevPods[0], prevPods[oppIdx]};
            Act a0 = lastMyAct;
            V exactU0 = applyTargetRot(prevPods[0].u, prevPods[0].p, lastOutX, lastOutY, turn == 1);
            if (turn == 1) a0.setAng(float(std::atan2(exactU0.y, exactU0.x)));
            else a0.setAng(float(angleDiff(prevPods[0].u, exactU0)));
            Act a1 = oppA;
            a1.pow = int16_t(powVal);
            Act pair[2] = {a0, a1};
            stepMulti(sim, 2, pair, turn - 1, tr, false, 24);
            return len(sim[0].p - actualP0) + len(sim[1].p - actualP1) +
                   0.5 * (len(sim[0].v - actualV0) + len(sim[1].v - actualV1));
        };

        double errShield = testPow(SHIELD_POW);
        double err200 = testPow(200);
        double err0 = testPow(0);
        double errBestNormal = std::min(err200, err0);
        if (errShield < 40.0 && errShield < 0.30 * errBestNormal) {
            pods[oppIdx].cooldown = 3;
            return;
        }
        if (prevPods[oppIdx].boost && prevPods[oppIdx].cooldown == 0) {
            double errBoost = testPow(BOOST_POW);
            if (errBoost < 40.0 && errBoost < 0.30 * errBestNormal && errBoost < errShield) {
                pods[oppIdx].boost = 0;
                pods[oppIdx].cooldown = 0;
                return;
            }
        }
        if (pods[oppIdx].cooldown > 0) --pods[oppIdx].cooldown;
    }

    void updateState(const int raw[MAXP][6]) {
        for (int i = 0; i < numPods; ++i) prevPods[i] = pods[i];

        for (int i = 0; i < numPods; ++i) {
            int x = raw[i][0], y = raw[i][1], vx = raw[i][2], vy = raw[i][3], ang = raw[i][4], nxt = raw[i][5];
            if (nxt < 0) {
                pods[i].state = 2;
                pods[i].p = {double(x), double(y)};
                pods[i].v = {0, 0};
                continue;
            }
            if (turn == 0) {
                pods[i].p = {double(x), double(y)};
                pods[i].v = {double(vx), double(vy)};
                pods[i].u = unit(tr.cp[nxt] - pods[i].p);
                pods[i].passed = 0;
                pods[i].boost = 1;
                pods[i].cooldown = 0;
                prevNext[i] = nxt;
                age[i] = 0;
            } else {
                if (nxt != prevNext[i]) {
                    int delta = (nxt - prevNext[i] + tr.n) % tr.n;
                    if (delta == 0) delta = 1;
                    pods[i].passed += delta;
                    age[i] = 0;
                } else {
                    ++age[i];
                }
                prevNext[i] = nxt;

                if (i == 0) {
                    pods[0].u = applyTargetRot(prevPods[0].u, prevPods[0].p, lastOutX, lastOutY, turn == 1);
                    if (lastMyAct.pow < 0) {
                        pods[0].cooldown = 3;
                    } else if (pods[0].cooldown > 0) {
                        --pods[0].cooldown;
                    } else if (lastMyAct.pow == BOOST_POW && pods[0].boost) {
                        pods[0].boost = 0;
                    }
                    pods[0].p = {double(x), double(y)};
                    pods[0].v = {double(vx), double(vy)};
                } else {
                    V curP = {double(x), double(y)};
                    V curV = {double(vx), double(vy)};
                    V dp = curP - prevPods[i].p;
                    V dv = dp - prevPods[i].v;
                    double dvLen = len(dv);
                    double predVx = std::trunc(0.85 * dp.x);
                    double predVy = std::trunc(0.85 * dp.y);
                    bool noHit = (std::fabs(predVx - curV.x) <= 1.5 && std::fabs(predVy - curV.y) <= 1.5);
                    if (noHit) {
                        if (dvLen > 380.0 && dvLen < 720.0) {
                            pods[i].boost = 0;
                            pods[i].cooldown = 0;
                        } else if (dvLen > 12.0) {
                            pods[i].cooldown = 0;
                        } else if (pods[i].cooldown > 0) {
                            --pods[i].cooldown;
                        }
                    } else if (!isFFA && numPods == 2) {
                        inferDuelCollision(i, {double(raw[0][0]), double(raw[0][1])},
                                           {double(raw[0][2]), double(raw[0][3])},
                                           curP, curV, ang);
                    } else {
                        if (pods[i].cooldown > 0) --pods[i].cooldown;
                    }
                    pods[i].p = curP;
                    pods[i].v = curV;
                    if (ang >= 0) {
                        double rad = double(ang) * DEG2RAD;
                        pods[i].u = {std::cos(rad), std::sin(rad)};
                    }
                }
            }
        }
    }

    // Pure-racing ultra-fast solo predictor for opponent (NO phantom suicide-rams!)
    // Predicts strong's exact curved out-in-out racing line + Turn-0 BOOST in just 4-6ms!
    void predictOpponentPureRace(int oppGlobalIdx, Act outPred[H], double budgetMs) {
        using Clock = std::chrono::steady_clock;
        auto t0 = Clock::now();
        const Pod& oppPod = pods[oppGlobalIdx];
        const double oppBoostVal = computeBoostVal(oppPod, turn, tr);

        auto evalSoloOpp = [&](const Act* seq) -> double {
            Pod p = oppPod;
            int t = turn;
            for (int i = 0; i < H && p.passed < tr.need; ++i, ++t) {
                stepSolo(p, seq[i], t, tr);
            }
            for (int i = 0; i < TAIL_LEN && p.passed < tr.need; ++i, ++t) {
                stepSoloTail(p, t, tr);
            }
            return evalPodState(p, tr, oppBoostVal);
        };

        constexpr int O_ISL = 4;
        Act cur[O_ISL][H];
        double curSc[O_ISL];

        if (hasOppWarm[oppGlobalIdx]) {
            for (int i = 0; i < H - 1; ++i) cur[0][i] = oppWarmActs[oppGlobalIdx][i + 1];
            Pod p = oppPod;
            for (int i = 0; i < H - 1; ++i) stepSolo(p, cur[0][i], turn + i, tr);
            cur[0][H - 1] = fastRaceDriver(p, turn + H - 1, tr, false);
        } else {
            Pod p = oppPod;
            for (int i = 0; i < H; ++i) {
                cur[0][i] = fastRaceDriver(p, turn + i, tr, true);
                stepSolo(p, cur[0][i], turn + i, tr);
            }
        }
        {
            Pod p = oppPod;
            for (int i = 0; i < H; ++i) {
                cur[1][i] = fastRaceDriver(p, turn + i, tr, false);
                stepSolo(p, cur[1][i], turn + i, tr);
            }
        }
        for (int i = 0; i < H; ++i) cur[2][i] = cur[0][i];
        if (oppPod.boost && oppPod.cooldown == 0) cur[2][0].pow = BOOST_POW;
        else if (turn > 0) { for (int i = 2; i < H; ++i) cur[2][i].setAng(float(-MAX_TURN_RAD)); }

        for (int i = 0; i < H; ++i) cur[3][i] = cur[1][i];
        if (turn > 0) { for (int i = 2; i < H; ++i) cur[3][i].setAng(float(MAX_TURN_RAD)); }

        double bestSc = -1e18;
        for (int s = 0; s < O_ISL; ++s) {
            curSc[s] = evalSoloOpp(cur[s]);
            if (curSc[s] > bestSc) {
                bestSc = curSc[s];
                for (int i = 0; i < H; ++i) outPred[i] = cur[s][i];
            }
        }

        Act cand[H];
        int iters = 0;
        double el = 0.0;
        while (true) {
            if ((iters & 127) == 0) {
                el = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
                if (el >= budgetMs) break;
            }
            int isl = iters & (O_ISL - 1);
            ++iters;
            double frac = std::min(1.0, el / budgetMs);
            double temp = 180.0 * (1.0 - frac) * (1.0 - frac);
            double angAmp = 0.50 * (1.0 - 0.80 * frac) + 0.04;

            for (int i = 0; i < H; ++i) cand[i] = cur[isl][i];
            int mode = rng.randint(10);
            if (mode < 6) {
                int k = rng.randint(H);
                double lim = (turn + k == 0) ? PI : MAX_TURN_RAD;
                int m2 = rng.randint(10);
                if (m2 < 6) {
                    cand[k].setAng(float(std::max(-lim, std::min(lim, double(cand[k].ang) + rng.uniform(-angAmp, angAmp) * lim))));
                } else if (m2 < 8) {
                    cand[k].setAng(float(rng.randint(2) ? lim : -lim));
                } else {
                    cand[k].pow = (rng.randint(3) == 0) ? 0 : 200;
                }
            } else if (mode < 9) {
                int b0 = rng.randint(H - 1);
                int blen = 2 + rng.randint(std::min(5, H - b0));
                int sgn = rng.randint(2) ? 1 : -1;
                for (int k = b0; k < b0 + blen; ++k) {
                    if (turn + k > 0) cand[k].setAng(float(sgn * MAX_TURN_RAD));
                    cand[k].pow = 200;
                }
            } else if (oppPod.boost && oppPod.cooldown == 0) {
                for (int k = 0; k < H; ++k) if (cand[k].pow == BOOST_POW) cand[k].pow = 200;
                if (rng.randint(3) != 0) cand[rng.randint(std::min(3, H))].pow = BOOST_POW;
            }

            double sc = evalSoloOpp(cand);
            if (sc >= curSc[isl] || (temp > 1.0 && (curSc[isl] - sc) < 5.0 * temp && rng.uniform01() < std::exp(-(curSc[isl] - sc) / temp))) {
                curSc[isl] = sc;
                for (int i = 0; i < H; ++i) cur[isl][i] = cand[i];
                if (sc > bestSc) {
                    bestSc = sc;
                    for (int i = 0; i < H; ++i) outPred[i] = cand[i];
                }
            }
        }
        for (int i = 0; i < H; ++i) oppWarmActs[oppGlobalIdx][i] = outPred[i];
        hasOppWarm[oppGlobalIdx] = true;
    }

    Act think() {
        using Clock = std::chrono::steady_clock;
        auto tStart = Clock::now();
        double totalBudgetMs = (turn == 0) ? 420.0 : 60.0;
        const double myBoostVal = computeBoostVal(pods[0], turn, tr);

        struct NearOpp { int idx; double dist; };
        NearOpp nears[MAXP];
        int nNear = 0;
        for (int i = 1; i < numPods; ++i) {
            if (pods[i].state) continue;
            double d = len(pods[i].p - pods[0].p);
            nears[nNear++] = {i, d};
        }
        std::sort(nears, nears + nNear, [](const NearOpp& a, const NearOpp& b) { return a.dist < b.dist; });

        int activeIdx[MAXP];
        int activeCnt = 0;
        activeIdx[activeCnt++] = 0;
        double minOppDist = (nNear > 0) ? nears[0].dist : 1e18;
        for (int k = 0; k < nNear; ++k) {
            if (!isFFA || nears[k].dist < 6200.0) {
                activeIdx[activeCnt++] = nears[k].idx;
            }
        }

        bool pureSolo = (activeCnt == 1) || (minOppDist > (isFFA ? 6200.0 : 9500.0));
        bool shieldAllowed = (!pureSolo && minOppDist < 2000.0);
        const int multiH = isFFA ? 7 : 9;

        double rivalW[MAXP]{};
        double myCurProg = evalPodState(pods[0], tr);
        if (!isFFA && activeCnt >= 2) {
            double opProg = evalPodState(pods[activeIdx[1]], tr);
            double lead = myCurProg - opProg;
            if (age[activeIdx[1]] >= 75 && minOppDist < 3000.0) rivalW[1] = 1.35;
            else if (lead > 8000.0) rivalW[1] = 0.70;
            else if (lead < -2500.0 && pods[0].passed >= tr.need - tr.n) rivalW[1] = 1.05;
            else rivalW[1] = OPP_W_DUEL;
        } else if (isFFA) {
            bool lateGame = (pods[0].passed >= tr.need - tr.n);
            for (int k = 1; k < activeCnt; ++k) {
                double opProg = evalPodState(pods[activeIdx[k]], tr);
                double diff = myCurProg - opProg;
                if (std::fabs(diff) < 4200.0) rivalW[k] = lateGame ? 0.24 : 0.16;
                else if (diff > 5500.0) rivalW[k] = 0.02;
                else rivalW[k] = 0.09;
            }
        }

        bool urgentCP = (age[0] >= 55);
        int initPassed0 = pods[0].passed;

        // Predict opponent racing trajectories (pure racing -> zero phantom suicide-rams!)
        Act oppPred[MAXP][H];
        OppCache mainCache;
        if (!pureSolo) {
            for (int k = 1; k < activeCnt; ++k) {
                Pod op = pods[activeIdx[k]];
                for (int i = 0; i < H; ++i) {
                    oppPred[k][i] = fastRaceDriver(op, turn + i, tr, true);
                    stepSolo(op, oppPred[k][i], turn + i, tr);
                }
            }
            if (USE_IBR) {
                if (!isFFA && activeCnt >= 2) {
                    double ibrMs = (turn == 0) ? 40.0 : 5.5;
                    predictOpponentPureRace(activeIdx[1], oppPred[1], ibrMs);
                } else if (isFFA && activeCnt >= 2 && minOppDist < 3500.0) {
                    double ibrMs = (turn == 0) ? 25.0 : 3.5;
                    predictOpponentPureRace(activeIdx[1], oppPred[1], ibrMs);
                }
            }
            mainCache.build(pods, activeIdx, activeCnt, multiH, oppPred, rivalW, turn, tr, isFFA, cap);
        }

        // Time-decay weights for opponent-disruption credit (near-term = real, far-term = likely dodged!)
        static constexpr double HIT_DECAY[12] = {1.00, 0.90, 0.72, 0.52, 0.35, 0.22, 0.15, 0.12, 0.10, 0.10, 0.10, 0.10};

    // Turn-0 launch tie-breaker: on a prime straightaway, launching BOOST on turn 0 beats delaying to turn 1!
    const bool preferT0Boost = (turn == 0 && pods[0].boost && pods[0].cooldown == 0 && myBoostVal <= BOOST_VAL_PRIME + 1.0);
        // 100% Bit-Exact Lazy Multi-Pod Evaluator (10x faster when no collision occurs!)
        auto evalCached = [&](const Act* seq, const OppCache& oc, bool* outHitTurn0 = nullptr, double* outOppRaw = nullptr, double* outMyRaw = nullptr) -> double {
            if (pureSolo) {
                Pod p = pods[0];
                int t = turn;
                for (int i = 0; i < H && p.passed < tr.need; ++i, ++t) {
                    if (seq[i].pow < 0) return -1e12;
                    stepSolo(p, seq[i], t, tr);
                }
                for (int i = 0; i < TAIL_LEN && p.passed < tr.need; ++i, ++t) {
                    stepSoloTail(p, t, tr);
                }
                double sc = evalPodState(p, tr, myBoostVal);
                if (preferT0Boost && seq[0].pow == BOOST_POW) sc += 220.0;
                if (urgentCP && p.passed > initPassed0) sc += 25000.0;
                return sc;
            }

            Pod p0 = pods[0];
            int t = turn;
            double pen = 0.0;
            bool collided = false;
            int firstHitTurn = -1;
            bool hitT0 = false;
            Pod sim[MAXP];

            for (int i = 0; i < oc.multiH; ++i, ++t) {
                if (p0.state) break;
                Pod p0Before = p0;
                applyPodControls(p0, seq[i], t);

                bool needMulti = false;
                if (oc.oppSelfHit[i]) {
                    for (int k = 1; k < oc.cnt; ++k) {
                        if (!oc.stateBefore[i][k].state && len2(p0Before.p - oc.stateBefore[i][k].p) < 6250000.0) {
                            needMulti = true;
                            break;
                        }
                    }
                }
                if (!needMulti) {
                    for (int k = 1; k < oc.cnt; ++k) {
                        const Pod& ok = oc.stateBefore[i][k];
                        if (ok.state) continue;
                        if (hitTime(p0Before.p - ok.p, p0.v - oc.vMove[i][k], 1.0) < 1.0) {
                            needMulti = true;
                            break;
                        }
                    }
                }

                if (!needMulti) {
                    if (seq[i].pow < 0) pen += 9500.0;
                    finishSoloMove(p0, t, tr);
                    if (isFFA && p0.passed >= tr.need) { p0.state = 1; p0.v = {0, 0}; }
                    if (isFFA && i <= 2 && seq[i].pow >= 0 && !p0.state) {
                        for (int k = 1; k < oc.cnt; ++k) {
                            const Pod& okNext = oc.stateBefore[i + 1][k];
                            if (okNext.state) continue;
                            double d2 = len2(p0.p - okNext.p);
                            if (d2 < 902500.0 && d2 > 640000.0) {
                                pen += 180.0 * (950.0 - std::sqrt(d2)) / 150.0;
                            }
                        }
                    }
                } else {
                    collided = true;
                    sim[0] = p0Before;
                    for (int k = 1; k < oc.cnt; ++k) sim[k] = oc.stateBefore[i][k];
                    Act stepActs[MAXP];
                    for (int j = i; j < oc.multiH; ++j, ++t) {
                        if (sim[0].state) break;
                        stepActs[0] = seq[j];
                        for (int k = 1; k < oc.cnt; ++k) stepActs[k] = oc.plans[k][j];
                        uint8_t hm = stepMulti(sim, oc.cnt, stepActs, t, tr, isFFA, cap);
                        bool h0 = (hm & 1u) != 0;
                        if (h0) {
                            if (firstHitTurn < 0) firstHitTurn = j;
                            if (j == 0) hitT0 = true;
                        }
                        if (seq[j].pow < 0) {
                            if (!h0) pen += 9500.0;
                            else pen += SHIELD_HYST; // hysteresis: only pop shield for a clear gain!
                        }
                        if (isFFA && j <= 2 && seq[j].pow >= 0 && !sim[0].state) {
                            for (int k = 1; k < oc.cnt; ++k) {
                                if (sim[k].state) continue;
                                double d2 = len2(sim[0].p - sim[k].p);
                                if (d2 < 902500.0 && d2 > 640000.0) {
                                    pen += 180.0 * (950.0 - std::sqrt(d2)) / 150.0;
                                }
                            }
                        }
                    }
                    p0 = sim[0];
                    break;
                }
            }
            if (outHitTurn0) *outHitTurn0 = hitT0;

            int t0 = turn + oc.multiH;
            for (int i = oc.multiH; i < H && p0.passed < tr.need; ++i, ++t0) {
                if (seq[i].pow < 0) pen += 9500.0;
                stepSolo(p0, seq[i], t0, tr);
            }
            for (int i = 0; i < TAIL_LEN && p0.passed < tr.need; ++i, ++t0) {
                stepSoloTail(p0, t0, tr);
            }

            double myRaw = evalPodState(p0, tr, myBoostVal);
            double myScore = myRaw - pen;
            if (preferT0Boost && seq[0].pow == BOOST_POW) myScore += 220.0;
            if (urgentCP && p0.passed > initPassed0) myScore += 25000.0;
            if (outMyRaw) *outMyRaw = myRaw;

            if (!collided || firstHitTurn < 0) {
                if (outOppRaw) *outOppRaw = (rivalW[1] > 1e-6) ? (oc.endWeightedSum / rivalW[1]) : 0.0;
                return myScore - oc.endWeightedSum;
            }

            double actOppSum = 0.0;
            double opp1Raw = 0.0;
            if (!isFFA && oc.cnt >= 2) {
                Pod op = sim[1];
                int ot = turn + oc.multiH;
                for (int i = oc.multiH; i < H && op.passed < tr.need; ++i, ++ot) {
                    stepSolo(op, oc.plans[1][i], ot, tr);
                }
                for (int i = 0; i < TAIL_LEN && op.passed < tr.need; ++i, ++ot) {
                    stepSoloTail(op, ot, tr);
                }
                opp1Raw = evalPodState(op, tr);
                actOppSum = rivalW[1] * opp1Raw;
            } else {
                for (int k = 1; k < oc.cnt; ++k) {
                    if (sim[k].state == 2) continue;
                    double ev = evalPodState(sim[k], tr);
                    if (k == 1) opp1Raw = ev;
                    actOppSum += rivalW[k] * ev;
                }
            }
            if (outOppRaw) *outOppRaw = opp1Raw;

            double oppGain = oc.endWeightedSum - actOppSum;
            if (USE_DECAY && oppGain > 0.0) {
                oppGain *= HIT_DECAY[std::min(11, firstHitTurn)];
            }
            return myScore - oc.endWeightedSum + oppGain;
        };

        auto evalSeq = [&](const Act* seq) -> double {
            return evalCached(seq, mainCache, nullptr);
        };

        bool doMinimax = (USE_MINIMAX && !pureSolo && minOppDist < 1750.0);
        double searchEndMs = doMinimax ? (totalBudgetMs - 3.0) : totalBudgetMs;

        // 8 Independent Islands
        constexpr int ISLANDS = 8;
        Act cur[ISLANDS][H];
        double curScore[ISLANDS];
        Act best[ISLANDS][H];
        double bestScore[ISLANDS];

        if (hasWarm) {
            for (int i = 0; i < H - 1; ++i) cur[0][i] = warmActs[i + 1];
            Pod p = pods[0];
            for (int i = 0; i < H - 1; ++i) stepSolo(p, cur[0][i], turn + i, tr);
            cur[0][H - 1] = fastRaceDriver(p, turn + H - 1, tr, false);
        } else {
            Pod p = pods[0];
            for (int i = 0; i < H; ++i) {
                cur[0][i] = fastRaceDriver(p, turn + i, tr, true);
                stepSolo(p, cur[0][i], turn + i, tr);
            }
        }
        {
            Pod p = pods[0];
            for (int i = 0; i < H; ++i) {
                cur[1][i] = fastRaceDriver(p, turn + i, tr, false);
                stepSolo(p, cur[1][i], turn + i, tr);
            }
        }
        for (int i = 0; i < H; ++i) cur[2][i] = cur[0][i];
        if (pods[0].boost && pods[0].cooldown == 0) cur[2][0].pow = BOOST_POW;
        for (int i = 0; i < H; ++i) {
            cur[3][i] = cur[1][i];
            if (turn + i > 0 && i >= 2) cur[3][i].setAng(float(-MAX_TURN_RAD));
            cur[3][i].pow = 200;
        }
        for (int i = 0; i < H; ++i) {
            cur[4][i] = cur[1][i];
            if (turn + i > 0 && i >= 2) cur[4][i].setAng(float(MAX_TURN_RAD));
            cur[4][i].pow = 200;
        }
        for (int i = 0; i < H; ++i) {
            cur[5][i] = cur[1][i];
            cur[5][i].pow = (i < 3) ? 0 : 200;
        }
        for (int i = 0; i < H; ++i) cur[6][i] = cur[0][i];
        if (shieldAllowed) cur[6][0].pow = SHIELD_POW;
        else if (pods[0].boost && pods[0].cooldown == 0 && H >= 4) cur[6][2].pow = BOOST_POW;
        for (int i = 0; i < H; ++i) {
            cur[7][i] = cur[0][i];
            if (cur[7][i].pow >= 0 && cur[7][i].pow < 200) cur[7][i].pow = 200;
        }

        Act globalBest[H];
        double globalBestScore = -1e18;
        Act bestNoShield[H];
        double bestNoShieldScore = -1e18;
        Act bestWithShield[H];
        double bestWithShieldScore = -1e18;

        auto recordBest = [&](const Act* seq, double sc) {
            if (sc > globalBestScore) {
                globalBestScore = sc;
                for (int i = 0; i < H; ++i) globalBest[i] = seq[i];
            }
            if (seq[0].pow >= 0 && sc > bestNoShieldScore) {
                bestNoShieldScore = sc;
                for (int i = 0; i < H; ++i) bestNoShield[i] = seq[i];
            }
            if (seq[0].pow < 0 && sc > bestWithShieldScore) {
                bestWithShieldScore = sc;
                for (int i = 0; i < H; ++i) bestWithShield[i] = seq[i];
            }
        };

        for (int s = 0; s < ISLANDS; ++s) {
            curScore[s] = bestScore[s] = evalSeq(cur[s]);
            for (int i = 0; i < H; ++i) best[s][i] = cur[s][i];
            recordBest(cur[s], curScore[s]);
        }

        // Phase 1: Adaptive-Island Simulated Annealing
        double elStartSA = std::chrono::duration<double, std::milli>(Clock::now() - tStart).count();
        double saEndMs = elStartSA + (searchEndMs - elStartSA) * 0.82;
        double saSpan = std::max(1.0, saEndMs - elStartSA);

        Act cand[H];
        int iters = 0;
        double el = elStartSA;
        int topIsl[3] = {0, 1, 2};
        while (true) {
            if ((iters & 127) == 0) {
                el = std::chrono::duration<double, std::milli>(Clock::now() - tStart).count();
                if (el >= saEndMs) break;
                int order[ISLANDS];
                for (int i = 0; i < ISLANDS; ++i) order[i] = i;
                std::sort(order, order + ISLANDS, [&](int a, int b) { return bestScore[a] > bestScore[b]; });
                topIsl[0] = order[0]; topIsl[1] = order[1]; topIsl[2] = order[2];
            }
            int isl = (iters & 1) ? topIsl[rng.randint(3)] : ((iters >> 1) & (ISLANDS - 1));
            ++iters;

            double frac = std::min(1.0, (el - elStartSA) / saSpan);
            double temp = (isl == topIsl[0] ? 110.0 : 340.0) * (1.0 - frac) * (1.0 - frac);
            double angAmp = 0.55 * (1.0 - 0.82 * frac) + 0.04;

            for (int i = 0; i < H; ++i) cand[i] = cur[isl][i];

            int mode = rng.randint(14);
            if (mode < 6) {
                int cnt = (rng.randint(3) == 0) ? 2 : 1;
                for (int c = 0; c < cnt; ++c) {
                    int k = rng.randint(H);
                    double lim = (turn + k == 0) ? PI : MAX_TURN_RAD;
                    int m2 = rng.randint(12);
                    if (m2 < 6) {
                        double na = std::max(-lim, std::min(lim, double(cand[k].ang) + rng.uniform(-angAmp, angAmp) * lim));
                        cand[k].setAng(float(na));
                    } else if (m2 < 9) {
                        cand[k].setAng(float(rng.randint(2) ? lim : -lim));
                    } else if (m2 < 11) {
                        int r = rng.randint(10);
                        if (r < 6) cand[k].pow = 200;
                        else if (r < 9) cand[k].pow = 0;
                        else cand[k].pow = int16_t(rng.randint(201));
                    } else {
                        cand[k].setAng(float(rng.uniform(-lim, lim)));
                    }
                }
            } else if (mode < 10) {
                int b0 = rng.randint(H - 1);
                int blen = 2 + rng.randint(std::min(6, H - b0));
                int r = rng.randint(3);
                if (r == 0) {
                    int sgn = rng.randint(2) ? 1 : -1;
                    int16_t bp = (rng.randint(5) == 0) ? 0 : 200;
                    for (int k = b0; k < b0 + blen; ++k) {
                        if (turn + k > 0) cand[k].setAng(float(sgn * MAX_TURN_RAD));
                        cand[k].pow = bp;
                    }
                } else if (r == 1) {
                    double delta = rng.uniform(-angAmp, angAmp) * MAX_TURN_RAD;
                    for (int k = b0; k < b0 + blen; ++k) {
                        double lim = (turn + k == 0) ? PI : MAX_TURN_RAD;
                        cand[k].setAng(float(std::max(-lim, std::min(lim, double(cand[k].ang) + delta))));
                    }
                } else {
                    int16_t bp = rng.randint(3) ? 200 : 0;
                    for (int k = b0; k < b0 + blen; ++k) cand[k].pow = bp;
                }
            } else if (mode == 10 && pods[0].boost && pods[0].cooldown == 0) {
                for (int k = 0; k < H; ++k) if (cand[k].pow == BOOST_POW) cand[k].pow = 200;
                if (rng.randint(4) != 0) cand[rng.randint(std::min(4, H))].pow = BOOST_POW;
            } else if (mode == 11 && shieldAllowed) {
                int k = rng.randint(2);
                cand[k].pow = (cand[k].pow == SHIELD_POW) ? 200 : SHIELD_POW;
            } else if (mode == 12) {
                int cut = 1 + rng.randint(H - 1);
                if (rng.randint(2)) {
                    for (int k = cut; k < H; ++k) cand[k] = globalBest[k];
                } else {
                    for (int k = 0; k < cut; ++k) cand[k] = globalBest[k];
                }
            } else {
                int b0 = rng.randint(H);
                int blen = 1 + rng.randint(std::min(4, H - b0));
                for (int k = b0; k < b0 + blen; ++k) {
                    if (cand[k].pow > 0 && cand[k].pow < 200) cand[k].pow = 200;
                }
            }

            double sc = evalSeq(cand);
            bool accept = (sc >= curScore[isl]);
            if (!accept && temp > 1.0) {
                double diff = curScore[isl] - sc;
                if (diff < 6.0 * temp && rng.uniform01() < std::exp(-diff / temp)) {
                    accept = true;
                }
            }
            if (accept) {
                curScore[isl] = sc;
                for (int i = 0; i < H; ++i) cur[isl][i] = cand[i];
                if (sc > bestScore[isl]) {
                    bestScore[isl] = sc;
                    for (int i = 0; i < H; ++i) best[isl][i] = cand[i];
                }
                recordBest(cand, sc);
            }
        }

        // Phase 2: Greedy Fine Local Polish on globalBest
        for (int i = 0; i < H; ++i) cand[i] = globalBest[i];
        int pIter = 0;
        while (true) {
            if ((pIter & 63) == 0) {
                el = std::chrono::duration<double, std::milli>(Clock::now() - tStart).count();
                if (el >= searchEndMs) break;
            }
            ++pIter;
            int k = (rng.randint(10) < 7) ? rng.randint(std::min(6, H)) : rng.randint(H);
            Act oldA = cand[k];
            double lim = (turn + k == 0) ? PI : MAX_TURN_RAD;
            int m = rng.randint(6);
            if (m < 3) {
                double step = (m == 0) ? 0.02 : (m == 1 ? 0.06 : 0.15);
                cand[k].setAng(float(std::max(-lim, std::min(lim, double(oldA.ang) + rng.uniform(-step, step) * lim))));
            } else if (m == 3) {
                cand[k].setAng(float(rng.randint(2) ? lim : -lim));
            } else if (m == 4) {
                int r = rng.randint(5);
                cand[k].pow = (r < 3) ? 200 : (r == 3 ? 0 : int16_t(rng.randint(201)));
            } else if (k + 1 < H) {
                Act oldB = cand[k + 1];
                double d = rng.uniform(-0.10, 0.10) * MAX_TURN_RAD;
                cand[k].setAng(float(std::max(-lim, std::min(lim, double(oldA.ang) + d))));
                cand[k + 1].setAng(float(std::max(-MAX_TURN_RAD, std::min(MAX_TURN_RAD, double(oldB.ang) - d))));
                double sc = evalSeq(cand);
                if (sc > globalBestScore) {
                    recordBest(cand, sc);
                } else {
                    cand[k] = oldA;
                    cand[k + 1] = oldB;
                }
                continue;
            }
            double sc = evalSeq(cand);
            if (sc > globalBestScore) {
                recordBest(cand, sc);
            } else {
                cand[k] = oldA;
            }
        }

        // Phase 3: Rational Nash Turn-0 Shield Minimax ONLY when Turn-0 collision occurs AND opponent shielding is rational!
        if (doMinimax && activeCnt >= 2 && pods[activeIdx[1]].cooldown == 0) {
            bool hitT0Base = false;
            evalCached(globalBest, mainCache, &hitT0Base);
            bool hitT0NoSh = false;
            if (bestNoShieldScore > -1e17) evalCached(bestNoShield, mainCache, &hitT0NoSh);

            if (hitT0Base || hitT0NoSh) {
                Act oppShPlans[MAXP][H];
                for (int k = 1; k < activeCnt; ++k)
                    for (int i = 0; i < H; ++i) oppShPlans[k][i] = oppPred[k][i];
                oppShPlans[1][0].pow = SHIELD_POW;
                OppCache shieldCache;
                shieldCache.build(pods, activeIdx, activeCnt, multiH, oppShPlans, rivalW, turn, tr, isFFA, cap);

                // Rationality check: would popping Turn-0 SHIELD actually benefit opponent 1 against our non-shield plan?
                const Act* refMe = (bestNoShieldScore > -1e17) ? bestNoShield : globalBest;
                double oppRawNom = 0, myRawNom = 0, oppRawSh = 0, myRawSh = 0;
                evalCached(refMe, mainCache, nullptr, &oppRawNom, &myRawNom);
                evalCached(refMe, shieldCache, nullptr, &oppRawSh, &myRawSh);
                double oppW = isFFA ? 0.15 : 0.85;
                double oppUtilNom = oppRawNom - oppW * myRawNom;
                double oppUtilSh  = oppRawSh  - oppW * myRawSh;
                double oppShAdv = oppUtilSh - oppUtilNom;

                // Only assign high shield probability if opponent shielding is actually rational!
                double wSh = 0.0;
                if (oppShAdv > -500.0) wSh = isFFA ? 0.30 : 0.45;
                else if (oppShAdv > -1600.0) wSh = isFFA ? 0.10 : 0.18;
                else wSh = 0.0; // Irrational for opponent to shield on minor bump -> don't panic-shield!

                if (wSh > 0.01) {
                    Act finals[3][H];
                    int nFin = 0;
                    for (int i = 0; i < H; ++i) finals[nFin][i] = globalBest[i];
                    ++nFin;
                    if (bestNoShieldScore > -1e17 && globalBest[0].pow < 0) {
                        for (int i = 0; i < H; ++i) finals[nFin][i] = bestNoShield[i];
                        ++nFin;
                    }
                    if (bestWithShieldScore > -1e17 && globalBest[0].pow >= 0) {
                        for (int i = 0; i < H; ++i) finals[nFin][i] = bestWithShield[i];
                        ++nFin;
                    } else if (globalBest[0].pow >= 0) {
                        for (int i = 0; i < H; ++i) finals[nFin][i] = globalBest[i];
                        finals[nFin][0].pow = SHIELD_POW;
                        ++nFin;
                    }

                    double wNom = 1.0 - wSh;
                    for (int f = 0; f < nFin; ++f) {
                        if (finals[f][0].pow < 0) {
                            auto evalPair = [&](const Act* sq) {
                                return wNom * evalCached(sq, mainCache) + wSh * evalCached(sq, shieldCache);
                            };
                            double curF = evalPair(finals[f]);
                            Act tmp[H];
                            for (int i = 0; i < H; ++i) tmp[i] = finals[f][i];
                            for (int it = 0; it < 200; ++it) {
                                if ((it & 31) == 0 && std::chrono::duration<double, std::milli>(Clock::now() - tStart).count() >= totalBudgetMs - 0.8) break;
                                int k = rng.randint(std::min(6, H));
                                Act oldA = tmp[k];
                                double lim = (turn + k == 0) ? PI : MAX_TURN_RAD;
                                tmp[k].setAng(float(std::max(-lim, std::min(lim, double(oldA.ang) + rng.uniform(-0.25, 0.25) * lim))));
                                if (k > 0 && rng.randint(3) == 0) tmp[k].pow = rng.randint(3) ? 200 : 0;
                                double sc = evalPair(tmp);
                                if (sc > curF) { curF = sc; finals[f][k] = tmp[k]; }
                                else tmp[k] = oldA;
                            }
                        }
                    }

                    double bestRob = -1e18;
                    int bestFIdx = 0;
                    for (int f = 0; f < nFin; ++f) {
                        bool hNom = false, hSh = false;
                        double vNom = evalCached(finals[f], mainCache, &hNom);
                        double vSh  = evalCached(finals[f], shieldCache, &hSh);
                        if (finals[f][0].pow < 0 && !hNom && !hSh) continue;
                        double expV = wNom * vNom + wSh * vSh;
                        double minV = std::min(vNom, vSh);
                        double rob = expV - RISK_PEN * (expV - minV);
                        if (rob > bestRob) {
                            bestRob = rob;
                            bestFIdx = f;
                        }
                    }
                    for (int i = 0; i < H; ++i) globalBest[i] = finals[bestFIdx][i];
                }
            }
        }

        for (int i = 0; i < H; ++i) warmActs[i] = globalBest[i];
        hasWarm = true;
        return globalBest[0];
    }
};

} // namespace

int main() {
    int laps, n, cars;
    V cps[MAXC];
    if (scanf("%d%d", &laps, &n) != 2) return 0;
    for (int i = 0; i < n; ++i) {
        int x, y;
        if (scanf("%d%d", &x, &y) != 2) return 0;
        cps[i] = {double(x), double(y)};
    }
    if (scanf("%d", &cars) != 1) return 0;

    Agent agent;
    agent.init(laps, n, cps, cars);

    int raw[MAXP][6];
    for (;;) {
        for (int i = 0; i < cars; ++i) {
            for (int j = 0; j < 6; ++j) {
                if (scanf("%d", &raw[i][j]) != 1) return 0;
            }
        }
        agent.updateState(raw);
        Act best = agent.think();

        int ox, oy;
        actToTarget(agent.pods[0], best, agent.turn == 0, ox, oy);
        agent.lastMyAct = best;
        agent.lastOutX = ox;
        agent.lastOutY = oy;

        if (best.pow == SHIELD_POW) {
            printf("%d %d SHIELD\n", ox, oy);
        } else if (best.pow == BOOST_POW) {
            printf("%d %d BOOST\n", ox, oy);
        } else {
            int p = std::max(0, std::min(200, int(best.pow)));
            printf("%d %d %d\n", ox, oy, p);
        }
        fflush(stdout);
        ++agent.turn;
    }
}
