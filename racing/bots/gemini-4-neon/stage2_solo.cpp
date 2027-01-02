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
#define HORIZON 10
#endif
#ifndef TAIL_LEN
#define TAIL_LEN 4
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
#ifndef APEX_SHIFT
#define APEX_SHIFT 220.0
#endif
#ifndef BOOST_VAL_PRIME
#define BOOST_VAL_PRIME 850.0
#endif
#ifndef BOOST_VAL_HOLD
#define BOOST_VAL_HOLD 2050.0
#endif
#ifndef SHIELD_HYST
#define SHIELD_HYST 500.0
#endif
#ifndef CLOSED_LOOP_OPP
#define CLOSED_LOOP_OPP 0
#endif
#ifndef BLK_START_TURN
#define BLK_START_TURN 2
#endif
#ifndef SAVE_T0_BOOST
#define SAVE_T0_BOOST 0
#endif

namespace {

constexpr double PI = 3.141592653589793;
constexpr double DEG2RAD = PI / 180.0;
constexpr double MAX_TURN_RAD = 18.0 * DEG2RAD;
constexpr double COS18 = 0.9510565162951536;
constexpr double SIN18 = 0.30901699437494745;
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
    inline double uniform01() { return (next() >> 11) * (1.0 / 9007199254740992.0); }
    inline double uniform(double lo, double hi) { return lo + (hi - lo) * uniform01(); }
    inline int randint(int n) { return int(next() % uint64_t(n)); }
};

struct Pod {
    V p{}, v{}, u{1, 0};
    int passed = 0;
    int cooldown = 0;
    int boost = 1;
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

    inline V target(int passed) const { return cp[(passed + 1) % n]; }

    void init(int laps_, int n_, const V* cps) {
        laps = laps_;
        n = n_;
        need = n * laps;
        for (int i = 0; i < n; ++i) cp[i] = cps[i];
        maxLegLen = 0.0;
        for (int k = 0; k < need; ++k) {
            V a = cp[k % n], b = cp[(k + 1) % n];
            V d = b - a;
            legLen[k] = std::max(600.0, len(d));
            legDir[k] = unit(d);
            if (legLen[k] > maxLegLen) maxLegLen = legLen[k];
        }
        futureMaxLeg[need] = 0.0;
        for (int k = need - 1; k >= 0; --k) futureMaxLeg[k] = std::max(legLen[k], futureMaxLeg[k + 1]);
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
    if (firstTurn) return {double(a.cs), double(a.sn)};
    if (a.ang >= float(MAX_TURN_RAD - 1e-5)) return {COS18 * u.x - SIN18 * u.y, SIN18 * u.x + COS18 * u.y};
    if (a.ang <= float(-MAX_TURN_RAD + 1e-5)) return {COS18 * u.x + SIN18 * u.y, -SIN18 * u.x + COS18 * u.y};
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
            if (p.passed == tr.need) p.done = when;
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

inline double bouncePods(Pod& a, Pod& b, bool sa, bool sb) {
    const V d = a.p - b.p;
    const double r2 = len2(d);
    if (r2 < 1e-12) return 0.0;
    const double ma = sa ? 0.1 : 1.0, mb = sb ? 0.1 : 1.0, inv = 1.0 / std::sqrt(r2);
    const double f = -dot(d, a.v - b.v) * inv / (ma + mb);
    const double imp = f + std::max(f, 120.0);
    const V k = d * (imp * inv);
    a.v = a.v + k * ma;
    b.v = b.v - k * mb;
    if (r2 < 640000.00000001) {
        const V z = d * (400.000005 * inv - 0.5);
        a.p = a.p + z;
        b.p = b.p - z;
    }
    return imp;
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

uint8_t step4Focus(Pod* q, const Act* acts, int turn, const Track& tr, int focusIdx,
                   uint8_t* anyHitMask = nullptr, int trackOpp = -1, double* outTrackImp = nullptr) {
    bool shield[4];
    for (int i = 0; i < 4; ++i) {
        shield[i] = (acts[i].pow < 0);
        applyPodControls(q[i], acts[i], turn);
    }
    V from[4] = {q[0].p, q[1].p, q[2].p, q[3].p};
    double since[4] = {0, 0, 0, 0};

    uint8_t hitWithF = 0;
    uint8_t anyH = 0;
    double left = 1.0;
    for (int iter = 0;;) {
        double dt = left;
        int x = -1, y = -1;
        for (int i = 0; i < 3; ++i) {
            for (int j = i + 1; j < 4; ++j) {
                double t = hitTime(q[i].p - q[j].p, q[i].v - q[j].v, dt);
                if (t < dt) { dt = t; x = i; y = j; }
            }
        }
        for (int i = 0; i < 4; ++i) {
            q[i].p.x += q[i].v.x * dt;
            q[i].p.y += q[i].v.y * dt;
        }
        if (x < 0) break;
        anyH |= uint8_t((1u << x) | (1u << y));
        if (x == focusIdx) hitWithF |= uint8_t(1u << y);
        else if (y == focusIdx) hitWithF |= uint8_t(1u << x);
        double now = 1.0 - left + dt;
        double imp = bouncePods(q[x], q[y], shield[x], shield[y]);
        if (outTrackImp && ((x == focusIdx && y == trackOpp) || (y == focusIdx && x == trackOpp))) {
            // Effective velocity delta delivered to trackOpp!
            double oppMassInv = shield[trackOpp] ? 0.1 : 1.0;
            *outTrackImp += imp * oppMassInv;
        }
        checkPass(q[x], from[x], since[x], now, turn, tr);
        checkPass(q[y], from[y], since[y], now, turn, tr);
        from[x] = q[x].p; from[y] = q[y].p;
        since[x] = since[y] = now;
        left -= dt;
        if (left <= 1e-12) break;
        if (++iter > 24) break;
    }
    for (int i = 0; i < 4; ++i) {
        q[i].p.x = std::floor(q[i].p.x + 0.5);
        q[i].p.y = std::floor(q[i].p.y + 0.5);
        q[i].v.x = std::trunc(0.85 * q[i].v.x);
        q[i].v.y = std::trunc(0.85 * q[i].v.y);
        checkPass(q[i], from[i], since[i], 1.0, turn, tr);
    }
    if (anyHitMask) *anyHitMask |= anyH;
    return hitWithF;
}

bool step3(Pod* q, const Act* acts, int turn, const Track& tr) {
    bool shield[3];
    for (int i = 0; i < 3; ++i) {
        shield[i] = (acts[i].pow < 0);
        applyPodControls(q[i], acts[i], turn);
    }
    V from[3] = {q[0].p, q[1].p, q[2].p};
    double since[3] = {0, 0, 0};
    bool anyHit = false;
    double left = 1.0;
    for (int iter = 0;;) {
        double dt = left;
        int x = -1, y = -1;
        for (int i = 0; i < 2; ++i) {
            for (int j = i + 1; j < 3; ++j) {
                double t = hitTime(q[i].p - q[j].p, q[i].v - q[j].v, dt);
                if (t < dt) { dt = t; x = i; y = j; }
            }
        }
        for (int i = 0; i < 3; ++i) {
            q[i].p.x += q[i].v.x * dt;
            q[i].p.y += q[i].v.y * dt;
        }
        if (x < 0) break;
        anyHit = true;
        double now = 1.0 - left + dt;
        bouncePods(q[x], q[y], shield[x], shield[y]);
        checkPass(q[x], from[x], since[x], now, turn, tr);
        checkPass(q[y], from[y], since[y], now, turn, tr);
        from[x] = q[x].p; from[y] = q[y].p;
        since[x] = since[y] = now;
        left -= dt;
        if (left <= 1e-12) break;
        if (++iter > 24) break;
    }
    for (int i = 0; i < 3; ++i) {
        q[i].p.x = std::floor(q[i].p.x + 0.5);
        q[i].p.y = std::floor(q[i].p.y + 0.5);
        q[i].v.x = std::trunc(0.85 * q[i].v.x);
        q[i].v.y = std::trunc(0.85 * q[i].v.y);
        checkPass(q[i], from[i], since[i], 1.0, turn, tr);
    }
    return anyHit;
}

inline Act fastRaceDriver(const Pod& pod, int turn, const Track& tr, bool allowTurn0Boost = false) {
    if (pod.passed >= tr.need) return makeAct(0.0f, 0);
    const V tgt = tr.target(pod.passed);
    const bool isLast = (pod.passed == tr.need - 1);
    V aim;
    if (isLast) aim = tgt + unit(pod.p - tgt) * 520.0;
    else aim = tgt + tr.nxtDir[pod.passed] * std::min(480.0, len(tgt - pod.p) * 0.26);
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

inline Act simpleInterceptDriver(const Pod& me, const Pod& targetPod, V ambushPt, int turn) {
    double distOpp = len(targetPod.p - me.p);
    double closing = dot(targetPod.v, unit(me.p - targetPod.p));
    bool chaseNow = (distOpp < 1850.0) || (distOpp < 2850.0 && closing > -100.0);
    V goal = chaseNow ? (targetPod.p + targetPod.v * 2.0) : ambushPt;
    V steer = (goal - me.p) - me.v * 1.5;
    if (len2(steer) < 100.0) steer = targetPod.p - me.p;
    V want = unit(steer);
    double diff = (turn == 0) ? std::atan2(want.y, want.x) : angleDiff(me.u, want);
    if (turn > 0) diff = std::max(-MAX_TURN_RAD, std::min(MAX_TURN_RAD, diff));
    Act act;
    act.setAng(float(diff));
    V newU = applyRot(me.u, act, turn == 0);
    double align = dot(newU, want);
    if (!chaseNow && len(ambushPt - me.p) < 750.0) {
        V toOpp = unit(targetPod.p - me.p);
        double d2 = (turn == 0) ? std::atan2(toOpp.y, toOpp.x) : angleDiff(me.u, toOpp);
        if (turn > 0) d2 = std::max(-MAX_TURN_RAD, std::min(MAX_TURN_RAD, d2));
        act.setAng(float(d2));
        act.pow = 0;
    } else {
        act.pow = (align > 0.25) ? 200 : (align > -0.2 ? 80 : 0);
    }
    return act;
}

inline void stepSoloTail(Pod& p, int turn, const Track& tr) {
    if (p.passed >= tr.need) return;
    const V tgt = tr.target(p.passed);
    V aim = (p.passed == tr.need - 1) ? tgt : (tgt + tr.nxtDir[p.passed] * std::min(460.0, len(tgt - p.p) * 0.27));
    V steer = (aim - p.p) - p.v * 2.5;
    if (len2(steer) < 100.0) steer = tgt - p.p;
    const V z = unit(steer);
    if (turn == 0 || dot(p.u, z) > COS18) p.u = z;
    else {
        const double s = cross(p.u, z) > 0.0 ? SIN18 : -SIN18;
        p.u = {COS18 * p.u.x - s * p.u.y, s * p.u.x + COS18 * p.u.y};
    }
    if (p.cooldown > 0) --p.cooldown;
    else {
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
    const bool onPrime = (curLeg >= 0.80 * tr.maxLegLen && remDist >= 4200.0);
    const bool turn0Good = (turn == 0 && curLeg >= 0.72 * tr.maxLegLen && curLeg >= 5000.0);
    const bool lastChance = (k >= tr.need - 2) || (futMax <= curLeg * 1.15 && remDist >= 3500.0);
    return (onPrime || turn0Good || lastChance) ? BOOST_VAL_PRIME : BOOST_VAL_HOLD;
}

inline double evalPodState(const Pod& p, const Track& tr, double boostVal = BOOST_VAL_PRIME) {
    if (p.passed >= tr.need) return 1e8 - p.done * 20000.0;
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
        score += (dot(p.v, dir) * (1.0 - 0.65 * w) + dot(p.v, nxtDir) * (0.65 * w)) * VEL_W;
        score += (dot(p.u, dir) * (1.0 - 0.70 * w) + dot(p.u, nxtDir) * (0.70 * w)) * ANG_W;
    } else {
        score += dot(p.v, dir) * VEL_W;
        score += dot(p.u, dir) * ANG_W;
    }
    score -= p.cooldown * 1500.0;
    if (p.boost) score += boostVal;
    return score;
}

struct FocusCache {
    int focus = 0;
    int multiH = 8;
    int otherIds[3]{};
    Pod stateBefore[H + 1][4];
    V vMove[H][4];
    bool othersHit[H]{};
    Act plans[4][H];
    double baseScore[4]{};

    void build(const Pod* initPods, int focusIdx, int multiH_, const Act allPlans[4][H], int turn, const Track& tr) {
        focus = focusIdx;
        multiH = multiH_;
        int oi = 0;
        for (int k = 0; k < 4; ++k) {
            if (k != focus) otherIds[oi++] = k;
            for (int i = 0; i < H; ++i) plans[k][i] = allPlans[k][i];
        }
        Pod sim3[3] = {initPods[otherIds[0]], initPods[otherIds[1]], initPods[otherIds[2]]};
        for (int i = 0; i < multiH; ++i) {
            for (int k = 0; k < 3; ++k) stateBefore[i][otherIds[k]] = sim3[k];
            Act a3[3] = {plans[otherIds[0]][i], plans[otherIds[1]][i], plans[otherIds[2]][i]};
            for (int k = 0; k < 3; ++k) {
                Pod tmp = sim3[k];
                applyPodControls(tmp, a3[k], turn + i);
                vMove[i][otherIds[k]] = tmp.v;
            }
            othersHit[i] = step3(sim3, a3, turn + i, tr);
        }
        for (int k = 0; k < 3; ++k) stateBefore[multiH][otherIds[k]] = sim3[k];

        for (int k = 0; k < 3; ++k) {
            int gid = otherIds[k];
            Pod p = sim3[k];
            int t = turn + multiH;
            for (int i = multiH; i < H && p.passed < tr.need; ++i, ++t) stepSolo(p, plans[gid][i], t, tr);
            for (int i = 0; i < TAIL_LEN && p.passed < tr.need; ++i, ++t) stepSoloTail(p, t, tr);
            baseScore[gid] = evalPodState(p, tr);
        }
    }
};

inline V computeAmbushPointTraj(const Pod& blocker, const Pod& oppR, const FocusCache* cache, int oppId, const Track& tr) {
    if (oppR.passed >= tr.need) return oppR.p;
    const int k = oppR.passed;
    const V cp0 = tr.target(k);
    if (k == tr.need - 1) return cp0 + unit(oppR.p - cp0) * 600.0;

    double tOpp0 = -1.0;
    if (cache) {
        for (int i = 1; i <= cache->multiH; ++i) {
            if (cache->stateBefore[i][oppId].passed > k) {
                tOpp0 = double(i) - 0.5;
                break;
            }
        }
        if (tOpp0 < 0.0) {
            const Pod& endP = cache->stateBefore[cache->multiH][oppId];
            double rem = std::max(0.0, len(cp0 - endP.p) - 580.0);
            tOpp0 = double(cache->multiH) + rem / 620.0;
        }
    } else {
        double dOpp0 = std::max(0.0, len(cp0 - oppR.p) - 600.0);
        double vOppTo0 = std::max(250.0, dot(oppR.v, unit(cp0 - oppR.p)));
        tOpp0 = dOpp0 / std::max(550.0, 0.5 * vOppTo0 + 450.0);
    }

    V cp0Amb = cp0 + unit(oppR.p - cp0) * 480.0 + tr.nxtDir[k] * 240.0;
    double dMe0 = len(cp0Amb - blocker.p);
    double vMeTo0 = std::max(0.0, dot(blocker.v, unit(cp0Amb - blocker.p)));
    double tMe0 = std::max(0.0, dMe0 - vMeTo0 * 1.6) / 760.0 + 1.1;

    if (tMe0 <= tOpp0 + 0.9 && len(cp0 - oppR.p) > 1250.0) {
        return cp0Amb;
    }

    const V cp1 = tr.target(k + 1);
    const V inDir1 = unit(cp0 - cp1);
    if (k + 1 == tr.need - 1) return cp1 + inDir1 * 600.0;
    V cp1Amb = cp1 + inDir1 * 480.0 + tr.nxtDir[k + 1] * 250.0;

    if (k + 2 < tr.need) {
        double tOpp1 = tOpp0 + tr.legLen[k + 1] / 630.0;
        double tMe1 = len(cp1Amb - blocker.p) / 760.0 + 1.3;
        if (tMe1 > tOpp1 + 2.5) {
            const V cp2 = tr.target(k + 2);
            const V inDir2 = unit(cp1 - cp2);
            return cp2 + inDir2 * 480.0 + tr.nxtDir[k + 2] * 240.0;
        }
    }
    return cp1Amb;
}

struct SoloTeamAgent {
    Track tr;
    int turn = 0;
    int teamAge = 0;
    int runnerIdx = 0;
    int prevOppLead = 2;

    Pod pods[4];
    Pod prevPods[4];
    int prevNext[4]{};
    Act lastActs[2]{};
    int lastOutX[2]{}, lastOutY[2]{};
    double oppBlockScore[4]{};

    Act warmPlans[4][H]{};
    bool hasWarm[4]{};
    Rng rng;

    void init(int laps, int n, const V* cps) {
        tr.init(laps, n, cps);
        turn = 0;
        teamAge = 0;
        runnerIdx = 0;
        prevOppLead = 2;
        for (int i = 0; i < 4; ++i) {
            pods[i] = Pod{};
            prevPods[i] = Pod{};
            prevNext[i] = 1 % n;
            hasWarm[i] = false;
            oppBlockScore[i] = 0.0;
        }
        rng.s = 0x3c6ef372fe94f82bULL ^ (uint64_t(n) << 16);
    }

    void updateState(const int raw[4][6]) {
        for (int i = 0; i < 4; ++i) prevPods[i] = pods[i];
        bool teamPassed = false;
        bool oppCollided[4] = {false, false, false, false};

        for (int i = 0; i < 4; ++i) {
            int x = raw[i][0], y = raw[i][1], vx = raw[i][2], vy = raw[i][3], ang = raw[i][4], nxt = raw[i][5];
            if (turn == 0) {
                pods[i].p = {double(x), double(y)};
                pods[i].v = {double(vx), double(vy)};
                pods[i].u = unit(tr.cp[nxt] - pods[i].p);
                pods[i].passed = 0;
                pods[i].boost = 1;
                pods[i].cooldown = 0;
                prevNext[i] = nxt;
            } else {
                if (nxt != prevNext[i]) {
                    int delta = (nxt - prevNext[i] + tr.n) % tr.n;
                    if (delta == 0) delta = 1;
                    pods[i].passed += delta;
                    if (i < 2) teamPassed = true;
                }
                prevNext[i] = nxt;

                if (i < 2) {
                    pods[i].u = applyTargetRot(prevPods[i].u, prevPods[i].p, lastOutX[i], lastOutY[i], turn == 1);
                    if (lastActs[i].pow < 0) pods[i].cooldown = 3;
                    else if (pods[i].cooldown > 0) --pods[i].cooldown;
                    else if (lastActs[i].pow == BOOST_POW && pods[i].boost) pods[i].boost = 0;
                    pods[i].p = {double(x), double(y)};
                    pods[i].v = {double(vx), double(vy)};
                } else {
                    V curP = {double(x), double(y)}, curV = {double(vx), double(vy)};
                    V dp = curP - prevPods[i].p;
                    V dv = dp - prevPods[i].v;
                    double dvLen = len(dv);
                    bool noHit = (std::fabs(std::trunc(0.85 * dp.x) - curV.x) <= 1.5 &&
                                  std::fabs(std::trunc(0.85 * dp.y) - curV.y) <= 1.5);
                    if (noHit) {
                        if (dvLen > 380.0 && dvLen < 720.0) { pods[i].boost = 0; pods[i].cooldown = 0; }
                        else if (dvLen > 12.0) pods[i].cooldown = 0;
                        else if (pods[i].cooldown > 0) --pods[i].cooldown;
                    } else {
                        oppCollided[i] = true;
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

        // Exact 1-step inverse-physics SHIELD/BOOST detection for opponents on collision turns!
        if (turn > 0 && (oppCollided[2] || oppCollided[3])) {
            int pCands[4][4];
            int pCnt[4] = {1, 1, 0, 0};
            for (int k = 2; k <= 3; ++k) {
                if (!oppCollided[k]) {
                    pCands[k][pCnt[k]++] = (prevPods[k].cooldown > 0) ? 0 : 200;
                } else {
                    pCands[k][pCnt[k]++] = SHIELD_POW;
                    pCands[k][pCnt[k]++] = 0;
                    if (prevPods[k].cooldown == 0) {
                        pCands[k][pCnt[k]++] = 200;
                        if (prevPods[k].boost) pCands[k][pCnt[k]++] = BOOST_POW;
                    }
                }
            }
            Act baseA[4];
            baseA[0] = lastActs[0];
            baseA[1] = lastActs[1];
            for (int k = 2; k <= 3; ++k) {
                double d = (turn == 1) ? std::atan2(pods[k].u.y, pods[k].u.x) : angleDiff(prevPods[k].u, pods[k].u);
                if (turn > 1) d = std::max(-MAX_TURN_RAD, std::min(MAX_TURN_RAD, d));
                baseA[k] = makeAct(float(d), 200);
            }
            double bestErr = 1e18, bestNoShErr[4] = {1e18, 1e18, 1e18, 1e18};
            int bestPow[4] = {200, 200, 200, 200};
            for (int i2 = 0; i2 < pCnt[2]; ++i2) {
                for (int i3 = 0; i3 < pCnt[3]; ++i3) {
                    Pod sim[4] = {prevPods[0], prevPods[1], prevPods[2], prevPods[3]};
                    Act a4[4] = {baseA[0], baseA[1], baseA[2], baseA[3]};
                    a4[2].pow = int16_t(pCands[2][i2]);
                    a4[3].pow = int16_t(pCands[3][i3]);
                    step4Focus(sim, a4, turn - 1, tr, 0);
                    double err = 0.0;
                    for (int j = 0; j < 4; ++j) {
                        err += len2(sim[j].p - pods[j].p) + 2.0 * len2(sim[j].v - pods[j].v);
                    }
                    if (err < bestErr) {
                        bestErr = err;
                        bestPow[2] = pCands[2][i2];
                        bestPow[3] = pCands[3][i3];
                    }
                    if (pCands[2][i2] >= 0 && err < bestNoShErr[2]) bestNoShErr[2] = err;
                    if (pCands[3][i3] >= 0 && err < bestNoShErr[3]) bestNoShErr[3] = err;
                }
            }
            for (int k = 2; k <= 3; ++k) {
                if (!oppCollided[k]) continue;
                if (bestPow[k] == SHIELD_POW && bestErr < 3600.0 && bestErr < 0.25 * bestNoShErr[k]) {
                    pods[k].cooldown = 3;
                } else if (bestPow[k] == BOOST_POW && bestErr < 3600.0 && prevPods[k].boost) {
                    pods[k].boost = 0;
                    pods[k].cooldown = 0;
                }
            }
        }

        if (turn > 0) {
            const Pod& ourR = pods[runnerIdx];
            V ourRcp = (ourR.passed < tr.need) ? tr.target(ourR.passed) : ourR.p;
            for (int k = 2; k <= 3; ++k) {
                V ownCp = (pods[k].passed < tr.need) ? tr.target(pods[k].passed) : pods[k].p;
                double alignOwn = dot(pods[k].u, unit(ownCp - pods[k].p));
                double alignOurR = dot(pods[k].u, unit(ourR.p - pods[k].p));
                double alignOurCp = dot(pods[k].u, unit(ourRcp - pods[k].p));
                bool blockingNow = (alignOwn < 0.45 && (alignOurR > 0.65 || alignOurCp > 0.72));
                oppBlockScore[k] = oppBlockScore[k] * 0.72 + (blockingNow ? 1.0 : 0.0);
            }
        }

        if (turn == 0 || teamPassed) teamAge = 0;
        else ++teamAge;
    }

    void predictPureRace(int idx, Act outPred[H], double budgetMs) {
        using Clock = std::chrono::steady_clock;
        auto t0 = Clock::now();
        const Pod& baseP = pods[idx];
        const double bVal = computeBoostVal(baseP, turn, tr);

        auto evalS = [&](const Act* seq) -> double {
            Pod p = baseP;
            int t = turn;
            for (int i = 0; i < H && p.passed < tr.need; ++i, ++t) stepSolo(p, seq[i], t, tr);
            for (int i = 0; i < TAIL_LEN && p.passed < tr.need; ++i, ++t) stepSoloTail(p, t, tr);
            return evalPodState(p, tr, bVal);
        };

        constexpr int O_ISL = 4;
        Act cur[O_ISL][H];
        double curSc[O_ISL];
        if (hasWarm[idx]) {
            for (int i = 0; i < H - 1; ++i) cur[0][i] = warmPlans[idx][i + 1];
            Pod p = baseP;
            for (int i = 0; i < H - 1; ++i) stepSolo(p, cur[0][i], turn + i, tr);
            cur[0][H - 1] = fastRaceDriver(p, turn + H - 1, tr, false);
        } else {
            Pod p = baseP;
            for (int i = 0; i < H; ++i) {
                cur[0][i] = fastRaceDriver(p, turn + i, tr, true);
                stepSolo(p, cur[0][i], turn + i, tr);
            }
        }
        {
            Pod p = baseP;
            for (int i = 0; i < H; ++i) {
                cur[1][i] = fastRaceDriver(p, turn + i, tr, false);
                stepSolo(p, cur[1][i], turn + i, tr);
            }
        }
        for (int i = 0; i < H; ++i) cur[2][i] = cur[0][i];
        if (baseP.boost && baseP.cooldown == 0) cur[2][0].pow = BOOST_POW;
        else if (turn > 0) for (int i = 2; i < H; ++i) cur[2][i].setAng(float(-MAX_TURN_RAD));
        for (int i = 0; i < H; ++i) cur[3][i] = cur[1][i];
        if (turn > 0) for (int i = 2; i < H; ++i) cur[3][i].setAng(float(MAX_TURN_RAD));

        double bestSc = -1e18;
        for (int s = 0; s < O_ISL; ++s) {
            curSc[s] = evalS(cur[s]);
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
                if (m2 < 6) cand[k].setAng(float(std::max(-lim, std::min(lim, double(cand[k].ang) + rng.uniform(-angAmp, angAmp) * lim))));
                else if (m2 < 8) cand[k].setAng(float(rng.randint(2) ? lim : -lim));
                else cand[k].pow = (rng.randint(3) == 0) ? 0 : 200;
            } else if (mode < 9) {
                int b0 = rng.randint(H - 1);
                int blen = 2 + rng.randint(std::min(5, H - b0));
                int sgn = rng.randint(2) ? 1 : -1;
                for (int k = b0; k < b0 + blen; ++k) {
                    if (turn + k > 0) cand[k].setAng(float(sgn * MAX_TURN_RAD));
                    cand[k].pow = 200;
                }
            } else if (baseP.boost && baseP.cooldown == 0) {
                for (int k = 0; k < H; ++k) if (cand[k].pow == BOOST_POW) cand[k].pow = 200;
                if (rng.randint(3) != 0) cand[rng.randint(std::min(3, H))].pow = BOOST_POW;
            }
            double sc = evalS(cand);
            if (sc >= curSc[isl] || (temp > 1.0 && (curSc[isl] - sc) < 5.0 * temp && rng.uniform01() < std::exp(-(curSc[isl] - sc) / temp))) {
                curSc[isl] = sc;
                for (int i = 0; i < H; ++i) cur[isl][i] = cand[i];
                if (sc > bestSc) {
                    bestSc = sc;
                    for (int i = 0; i < H; ++i) outPred[i] = cand[i];
                }
            }
        }
        for (int i = 0; i < H; ++i) warmPlans[idx][i] = outPred[i];
        hasWarm[idx] = true;
    }

    void optimizePod(int focusIdx, bool asBlocker, int oppLead, int oppOther,
                     bool oppOtherIsBlocking, const double prog[4], Act allPlans[4][H],
                     double budgetMs, bool allowMinimax, bool saveT0Boost,
                     std::chrono::steady_clock::time_point hardDeadline) {
        using Clock = std::chrono::steady_clock;
        auto tStart = Clock::now();
        double remHard = std::chrono::duration<double, std::milli>(hardDeadline - tStart).count();
        budgetMs = std::min(budgetMs, std::max(1.5, remHard));

        const int mateIdx = 1 - focusIdx;
        const int multiH = 8;
        FocusCache cache;
        cache.build(pods, focusIdx, multiH, allPlans, turn, tr);

        const Pod& myPod = pods[focusIdx];
        const double myBoostVal = saveT0Boost ? 5000.0 : computeBoostVal(myPod, turn, tr);
        const bool preferT0Boost = (!asBlocker && !saveT0Boost && turn == 0 && myPod.boost && myPod.cooldown == 0 && myBoostVal <= BOOST_VAL_PRIME + 1.0);
        const V ambushPt = computeAmbushPointTraj(myPod, pods[oppLead], &cache, oppLead, tr);
        const double minOppDist = std::min(len(pods[2].p - myPod.p), len(pods[3].p - myPod.p));
        const bool shieldAllowed = (minOppDist < (asBlocker ? 2800.0 : 2200.0));

        const bool oppNearFinish = (pods[oppLead].passed >= tr.need - 2);
        const bool oppAhead = (prog[oppLead] > prog[mateIdx] + 600.0);
        const double blkLeadW = oppNearFinish ? 5.0 : (oppAhead ? 4.3 : 3.9);
        const double blkBoostVal = oppNearFinish ? 150.0 : (oppAhead ? 480.0 : 780.0);
        const bool bodyguardThreat = (prog[mateIdx] > prog[oppLead] + 2000.0 &&
                                      len(pods[oppOther].p - pods[mateIdx].p) < 3000.0);

        const double curDistOpp = len(pods[oppLead].p - myPod.p);
        const double oppClosing = dot(pods[oppLead].v, unit(myPod.p - pods[oppLead].p));
        const V oppNextCp = (pods[oppLead].passed < tr.need) ? tr.target(pods[oppLead].passed) : pods[oppLead].p;
        const bool chaseDirect = (curDistOpp < 1900.0) ||
                                 (curDistOpp < 2950.0 && (oppClosing > -120.0 ||
                                  len(oppNextCp - myPod.p) < len(oppNextCp - pods[oppLead].p) + 750.0));

        static constexpr double RUN_DECAY[10] = {1.00, 0.88, 0.72, 0.52, 0.35, 0.22, 0.15, 0.12, 0.10, 0.10};
        static constexpr double BLK_DECAY[10] = {1.00, 0.94, 0.85, 0.75, 0.65, 0.55, 0.45, 0.35, 0.25, 0.20};

        auto evalCached = [&](const Act* seq, const FocusCache& oc, bool* outHitOppT0 = nullptr, int* outHitOppId = nullptr) -> double {
            Pod pf = myPod;
            int t = turn;
            double pen = 0.0;
            bool collided = false;
            int firstHitOppLead = -1;
            int firstHitAnyOpp = -1;
            bool hitOppT0 = false;
            int hitOppIdT0 = -1;
            bool hitMate = false;
            double leadImpSum = 0.0;
            uint8_t cumHitMask = 0;
            Pod sim[4];

            for (int i = 0; i < oc.multiH; ++i, ++t) {
                Pod pfBefore = pf;
                applyPodControls(pf, seq[i], t);

                bool needMulti = false;
                if (oc.othersHit[i]) {
                    for (int k = 0; k < 3; ++k) {
                        int gid = oc.otherIds[k];
                        if (len2(pfBefore.p - oc.stateBefore[i][gid].p) < 6250000.0) { needMulti = true; break; }
                    }
                }
                if (!needMulti) {
                    for (int k = 0; k < 3; ++k) {
                        int gid = oc.otherIds[k];
                        if (hitTime(pfBefore.p - oc.stateBefore[i][gid].p, pf.v - oc.vMove[i][gid], 1.0) < 1.0) {
                            needMulti = true; break;
                        }
                    }
                }
                if (!needMulti) {
                    if (seq[i].pow < 0) pen += 9500.0;
                    finishSoloMove(pf, t, tr);
                } else {
                    collided = true;
                    sim[focusIdx] = pfBefore;
                    for (int k = 0; k < 3; ++k) {
                        int gid = oc.otherIds[k];
                        sim[gid] = oc.stateBefore[i][gid];
                    }
                    Act a4[4];
                    for (int j = i; j < oc.multiH; ++j, ++t) {
                        for (int k = 0; k < 4; ++k) {
                            if (k == focusIdx) a4[k] = seq[j];
#if CLOSED_LOOP_OPP
                            else if (k == oppLead && (cumHitMask & (1u << oppLead))) {
                                a4[k] = fastRaceDriver(sim[k], t, tr, false);
                            }
#endif
                            else a4[k] = oc.plans[k][j];
                        }
                        double stepImp = 0.0;
                        uint8_t hm = step4Focus(sim, a4, t, tr, focusIdx, &cumHitMask, oppLead, asBlocker ? &stepImp : nullptr);
                        if (stepImp > 0.0) leadImpSum += stepImp * BLK_DECAY[std::min(9, j)];
                        bool hOpp = ((hm & ((1u << 2) | (1u << 3))) != 0);
                        bool hLead = ((hm & (1u << oppLead)) != 0);
                        if (hm & (1u << mateIdx)) hitMate = true;
                        if (hLead && firstHitOppLead < 0) firstHitOppLead = j;
                        if (hOpp && firstHitAnyOpp < 0) firstHitAnyOpp = j;
                        if (j == 0 && hOpp) { hitOppT0 = true; hitOppIdT0 = hLead ? oppLead : oppOther; }
                        if (seq[j].pow < 0) {
                            if (!hOpp) pen += 9500.0;
                            else if (!asBlocker) {
                                // Extra hysteresis if Runner ALREADY on cooldown -> stop chain-shielding tiny rubs!
                                pen += (myPod.cooldown > 0 && j == 0) ? (SHIELD_HYST + 650.0) : SHIELD_HYST;
                            }
                        }
                    }
                    pf = sim[focusIdx];
                    break;
                }
            }
            if (outHitOppT0) *outHitOppT0 = hitOppT0;
            if (outHitOppId) *outHitOppId = hitOppIdT0;

            if (!asBlocker) {
                int t0 = turn + oc.multiH;
                for (int i = oc.multiH; i < H && pf.passed < tr.need; ++i, ++t0) {
                    if (seq[i].pow < 0) pen += 9500.0;
                    stepSolo(pf, seq[i], t0, tr);
                }
                for (int i = 0; i < TAIL_LEN && pf.passed < tr.need; ++i, ++t0) stepSoloTail(pf, t0, tr);

                double score = evalPodState(pf, tr, myBoostVal) - pen;
                if (preferT0Boost && seq[0].pow == BOOST_POW) score += 220.0;
                if (teamAge >= 55 && pf.passed > myPod.passed) score += 25000.0;

                if (collided) {
                    double endSc[4];
                    for (int k = 0; k < 3; ++k) {
                        int gid = oc.otherIds[k];
                        Pod p = sim[gid];
                        int tk = turn + oc.multiH;
                        bool oppRecov = (CLOSED_LOOP_OPP && gid == oppLead && (cumHitMask & (1u << oppLead)));
                        for (int i = oc.multiH; i < H && p.passed < tr.need; ++i, ++tk) {
                            stepSolo(p, oppRecov ? fastRaceDriver(p, tk, tr, false) : oc.plans[gid][i], tk, tr);
                        }
                        for (int i = 0; i < TAIL_LEN && p.passed < tr.need; ++i, ++tk) stepSoloTail(p, tk, tr);
                        endSc[gid] = evalPodState(p, tr);
                    }
                    if (hitMate) score -= 550.0;
                    double leadGain = oc.baseScore[oppLead] - endSc[oppLead];
                    if (firstHitOppLead >= 0) {
                        score += (leadGain > 0.0 ? 0.55 * RUN_DECAY[std::min(9, firstHitOppLead)] : 0.55) * leadGain;
                    }
                }
                return score;
            } else {
                // === LETHAL SHIELD-SLAM HUNTER-KILLER BLOCKER ===
                double score = -pen;
                Pod endOppLead = oc.stateBefore[oc.multiH][oppLead];
                Pod endMate = oc.stateBefore[oc.multiH][mateIdx];
                double mateDelta = 0.0;

                if (collided) {
                    double endSc[4];
                    for (int k = 0; k < 3; ++k) {
                        int gid = oc.otherIds[k];
                        Pod p = sim[gid];
                        int tk = turn + oc.multiH;
                        bool oppRecov = (CLOSED_LOOP_OPP && gid == oppLead && (cumHitMask & (1u << oppLead)));
                        for (int i = oc.multiH; i < H && p.passed < tr.need; ++i, ++tk) {
                            stepSolo(p, oppRecov ? fastRaceDriver(p, tk, tr, false) : oc.plans[gid][i], tk, tr);
                        }
                        for (int i = 0; i < TAIL_LEN && p.passed < tr.need; ++i, ++tk) stepSoloTail(p, tk, tr);
                        endSc[gid] = evalPodState(p, tr);
                    }
                    endOppLead = sim[oppLead];
                    endMate = sim[mateIdx];
                    mateDelta = endSc[mateIdx] - oc.baseScore[mateIdx];
                    score += (mateDelta < 0.0 ? 3.2 : 1.6) * mateDelta;

                    double leadGain = oc.baseScore[oppLead] - endSc[oppLead];
                    if (firstHitOppLead >= 0) {
                        score += (leadGain > 0.0 ? blkLeadW * BLK_DECAY[std::min(9, firstHitOppLead)] : 2.4) * leadGain;
                        // Reward high-impulse slams ONLY when they actually hurt oppLead (leadGain > 0)!
                        if (leadGain > 200.0) score += std::min(leadImpSum, 2500.0) * 0.55;
                    }
                    if (firstHitAnyOpp >= 0 && firstHitOppLead < 0) {
                        double othGain = oc.baseScore[oppOther] - endSc[oppOther];
                        if (othGain > 0.0) score += (bodyguardThreat ? 1.15 : 0.45) * othGain;
                    }
                }

                double distToOppEnd = len(endOppLead.p - pf.p);
                double distToAmb = len(ambushPt - pf.p);

                if (firstHitOppLead >= 0) {
                    // CRITICAL FIX: after slamming oppLead, NEVER punish blasting oppLead far away!
                    score -= distToAmb * 0.45;
                    score -= std::min(distToOppEnd, 1800.0) * 0.25;
                } else if (chaseDirect) {
                    score -= distToOppEnd * 1.25;
                    score += dot(pf.u, unit(endOppLead.p - pf.p)) * 320.0;
                } else {
                    score -= distToAmb * 1.35;
                    if (distToAmb < 850.0) {
                        score -= len(pf.v) * 0.48;
                        score += dot(pf.u, unit(endOppLead.p - pf.p)) * 480.0;
                    }
                }
                double dMate = len(endMate.p - pf.p);
                if (dMate < 1150.0 && mateDelta <= 0.0) score -= (1150.0 - dMate) * 1.8;

                if (pf.boost) score += blkBoostVal;
                // Light cooldown penalty on Blocker so lethal SHIELD slams are NEVER deterred!
                score -= pf.cooldown * 160.0;
                return score;
            }
        };

        auto evalSeq = [&](const Act* seq) -> double { return evalCached(seq, cache); };

        bool doMinimax = (allowMinimax && !asBlocker && minOppDist < 1900.0);
        double searchEndMs = doMinimax ? std::max(1.5, budgetMs - 2.4) : budgetMs;

        constexpr int ISLANDS = 6;
        Act cur[ISLANDS][H], best[ISLANDS][H];
        double curScore[ISLANDS], bestScore[ISLANDS];

        if (hasWarm[focusIdx]) {
            for (int i = 0; i < H - 1; ++i) cur[0][i] = warmPlans[focusIdx][i + 1];
            Pod p = myPod;
            for (int i = 0; i < H - 1; ++i) stepSolo(p, cur[0][i], turn + i, tr);
            cur[0][H - 1] = asBlocker ? simpleInterceptDriver(p, pods[oppLead], ambushPt, turn + H - 1)
                                      : fastRaceDriver(p, turn + H - 1, tr, false);
        } else {
            Pod p = myPod;
            for (int i = 0; i < H; ++i) {
                cur[0][i] = asBlocker ? simpleInterceptDriver(p, pods[oppLead], ambushPt, turn + i)
                                      : fastRaceDriver(p, turn + i, tr, !saveT0Boost);
                stepSolo(p, cur[0][i], turn + i, tr);
            }
        }
        {
            Pod p = myPod;
            for (int i = 0; i < H; ++i) {
                cur[1][i] = asBlocker ? simpleInterceptDriver(p, pods[oppLead], ambushPt, turn + i)
                                      : fastRaceDriver(p, turn + i, tr, false);
                stepSolo(p, cur[1][i], turn + i, tr);
            }
        }
        for (int i = 0; i < H; ++i) cur[2][i] = cur[0][i];
        if (!saveT0Boost && myPod.boost && myPod.cooldown == 0) cur[2][0].pow = BOOST_POW;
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
        if (asBlocker) {
            Pod p = myPod;
            for (int i = 0; i < H; ++i) {
                V tgtP = (i < multiH) ? cache.stateBefore[i][oppLead].p : cache.stateBefore[multiH][oppLead].p;
                V want = unit(tgtP - p.p);
                double d = (turn + i == 0) ? std::atan2(want.y, want.x) : angleDiff(p.u, want);
                if (turn + i > 0) d = std::max(-MAX_TURN_RAD, std::min(MAX_TURN_RAD, d));
                int16_t pw = 200;
                if (i == 0 && shieldAllowed && curDistOpp < 1850.0) pw = SHIELD_POW;
                else if (i == 0 && myPod.boost && myPod.cooldown == 0 && curDistOpp < 2500.0 && curDistOpp > 900.0) pw = BOOST_POW;
                cur[5][i] = makeAct(float(d), pw);
                stepSolo(p, cur[5][i], turn + i, tr);
            }
        } else {
            for (int i = 0; i < H; ++i) cur[5][i] = cur[0][i];
            if (shieldAllowed) cur[5][0].pow = SHIELD_POW;
            else if (!saveT0Boost && myPod.boost && myPod.cooldown == 0) cur[5][1].pow = BOOST_POW;
        }

        Act globalBest[H], bestNoShield[H], bestWithShield[H];
        double globalBestScore = -1e18, bestNoShieldScore = -1e18, bestWithShieldScore = -1e18;
        auto recordBest = [&](const Act* seq, double sc) {
            if (sc > globalBestScore) { globalBestScore = sc; for (int i = 0; i < H; ++i) globalBest[i] = seq[i]; }
            if (seq[0].pow >= 0 && sc > bestNoShieldScore) { bestNoShieldScore = sc; for (int i = 0; i < H; ++i) bestNoShield[i] = seq[i]; }
            if (seq[0].pow < 0 && sc > bestWithShieldScore) { bestWithShieldScore = sc; for (int i = 0; i < H; ++i) bestWithShield[i] = seq[i]; }
        };

        for (int s = 0; s < ISLANDS; ++s) {
            curScore[s] = bestScore[s] = evalSeq(cur[s]);
            for (int i = 0; i < H; ++i) best[s][i] = cur[s][i];
            recordBest(cur[s], curScore[s]);
        }

        double saEndMs = searchEndMs * 0.82;
        Act cand[H];
        int iters = 0;
        double el = 0.0;
        int topIsl[2] = {0, 1};
        while (true) {
            if ((iters & 127) == 0) {
                el = std::chrono::duration<double, std::milli>(Clock::now() - tStart).count();
                if (el >= saEndMs) break;
                int b0 = 0, b1 = 1;
                if (bestScore[1] > bestScore[0]) std::swap(b0, b1);
                for (int i = 2; i < ISLANDS; ++i) {
                    if (bestScore[i] > bestScore[b0]) { b1 = b0; b0 = i; }
                    else if (bestScore[i] > bestScore[b1]) { b1 = i; }
                }
                topIsl[0] = b0; topIsl[1] = b1;
            }
            int isl = (iters & 1) ? topIsl[rng.randint(2)] : ((iters >> 1) % ISLANDS);
            ++iters;
            double frac = std::min(1.0, el / std::max(1.0, saEndMs));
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
                    if (m2 < 6) cand[k].setAng(float(std::max(-lim, std::min(lim, double(cand[k].ang) + rng.uniform(-angAmp, angAmp) * lim))));
                    else if (m2 < 9) cand[k].setAng(float(rng.randint(2) ? lim : -lim));
                    else if (m2 < 11) {
                        int r = rng.randint(10);
                        cand[k].pow = (r < 6) ? 200 : (r < 9 ? 0 : int16_t(rng.randint(201)));
                    } else cand[k].setAng(float(rng.uniform(-lim, lim)));
                }
            } else if (mode < 10) {
                int b0 = rng.randint(H - 1);
                int blen = 2 + rng.randint(std::min(5, H - b0));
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
            } else if (mode == 10 && !saveT0Boost && myPod.boost && myPod.cooldown == 0) {
                for (int k = 0; k < H; ++k) if (cand[k].pow == BOOST_POW) cand[k].pow = 200;
                if (rng.randint(4) != 0) cand[rng.randint(std::min(4, H))].pow = BOOST_POW;
            } else if ((mode == 11 || (asBlocker && mode == 13)) && shieldAllowed) {
                int k = rng.randint(asBlocker ? 4 : 2);
                cand[k].pow = (cand[k].pow == SHIELD_POW) ? 200 : SHIELD_POW;
            } else if (mode == 12) {
                int cut = 1 + rng.randint(H - 1);
                if (rng.randint(2)) for (int k = cut; k < H; ++k) cand[k] = globalBest[k];
                else for (int k = 0; k < cut; ++k) cand[k] = globalBest[k];
            } else {
                int b0 = rng.randint(H);
                int blen = 1 + rng.randint(std::min(4, H - b0));
                for (int k = b0; k < b0 + blen; ++k) if (cand[k].pow > 0 && cand[k].pow < 200) cand[k].pow = 200;
            }

            double sc = evalSeq(cand);
            if (sc >= curScore[isl] || (temp > 1.0 && (curScore[isl] - sc) < 6.0 * temp && rng.uniform01() < std::exp(-(curScore[isl] - sc) / temp))) {
                curScore[isl] = sc;
                for (int i = 0; i < H; ++i) cur[isl][i] = cand[i];
                if (sc > bestScore[isl]) { bestScore[isl] = sc; for (int i = 0; i < H; ++i) best[isl][i] = cand[i]; }
                recordBest(cand, sc);
            }
        }

        // Greedy polish (also tests SHIELD on k=0..2 for Blocker!)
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
            } else if (asBlocker && shieldAllowed && k <= 2) {
                cand[k].pow = (oldA.pow == SHIELD_POW) ? 200 : SHIELD_POW;
            } else {
                continue;
            }
            double sc = evalSeq(cand);
            if (sc > globalBestScore) recordBest(cand, sc);
            else cand[k] = oldA;
        }

        // Explicit Turn-0 Blocker SHIELD check: NEVER miss a lethal Turn-0 SHIELD slam on oppLead!
        if (asBlocker && shieldAllowed) {
            bool hT0 = false;
            int hId = -1;
            evalCached(globalBest, cache, &hT0, &hId);
            if (hT0 && hId == oppLead && globalBest[0].pow >= 0) {
                for (int i = 0; i < H; ++i) cand[i] = globalBest[i];
                cand[0].pow = SHIELD_POW;
                double scSh = evalSeq(cand);
                if (scSh > globalBestScore) recordBest(cand, scSh);
            }
        }

        // Defensive Turn-0 Shield Minimax for Runner (100% deterministic check against enemy SHIELD!)
        if (doMinimax) {
            bool hitT0 = false;
            int hitOppId = -1;
            evalCached(globalBest, cache, &hitT0, &hitOppId);
            if (!hitT0 && bestNoShieldScore > -1e17) evalCached(bestNoShield, cache, &hitT0, &hitOppId);

            // CRITICAL: A shielding enemy has ZERO thrust -> its Turn-0 path (p + v*t) is 100% EXACT!
            // Check directly if globalBest or bestNoShield collides with ANY shielding opponent!
            if (!hitT0 || hitOppId < 2 || pods[hitOppId].cooldown > 0) {
                const Act* refSeq = (bestNoShieldScore > -1e17) ? bestNoShield : globalBest;
                Pod tmpMy = myPod;
                applyPodControls(tmpMy, refSeq[0], turn);
                double bestT = 1.0;
                for (int e = 2; e <= 3; ++e) {
                    if (pods[e].cooldown > 0) continue;
                    double ht = hitTime(myPod.p - pods[e].p, tmpMy.v - pods[e].v, bestT);
                    if (ht < bestT) { bestT = ht; hitT0 = true; hitOppId = e; }
                }
            }

            if (hitT0 && hitOppId >= 2 && pods[hitOppId].cooldown == 0) {
                Act shPlans[4][H];
                for (int k = 0; k < 4; ++k) for (int i = 0; i < H; ++i) shPlans[k][i] = allPlans[k][i];
                shPlans[hitOppId][0].pow = SHIELD_POW;
                FocusCache shCache;
                shCache.build(pods, focusIdx, multiH, shPlans, turn, tr);

                Act finals[5][H];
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
                // Add hard-left & hard-right Turn-0 dodge candidates to slip past a shielding Blocker!
                if (turn > 0 && nFin + 2 <= 5) {
                    const Act* baseRef = (bestNoShieldScore > -1e17) ? bestNoShield : globalBest;
                    for (int sgn : {-1, 1}) {
                        for (int i = 0; i < H; ++i) finals[nFin][i] = baseRef[i];
                        finals[nFin][0].setAng(float(sgn * MAX_TURN_RAD));
                        finals[nFin][0].pow = 200;
                        ++nFin;
                    }
                }
                double wSh = (hitOppId == oppOther && oppOtherIsBlocking) ? 0.65 : (hitOppId == oppOther ? 0.50 : 0.35);
                double wNom = 1.0 - wSh;
                double bestRob = -1e18;
                int bestF = 0;
                for (int f = 0; f < nFin; ++f) {
                    bool h1 = false, h2 = false;
                    double v1 = evalCached(finals[f], cache, &h1);
                    double v2 = evalCached(finals[f], shCache, &h2);
                    if (finals[f][0].pow < 0 && !h1 && !h2) continue;
                    double expV = wNom * v1 + wSh * v2;
                    double rob = expV - 0.25 * (expV - std::min(v1, v2));
                    if (rob > bestRob) { bestRob = rob; bestF = f; }
                }
                for (int i = 0; i < H; ++i) globalBest[i] = finals[bestF][i];
            }
        }

        for (int i = 0; i < H; ++i) {
            allPlans[focusIdx][i] = globalBest[i];
            warmPlans[focusIdx][i] = globalBest[i];
        }
        hasWarm[focusIdx] = true;
    }

    void think(Act outActs[2]) {
        using Clock = std::chrono::steady_clock;
        auto turnStart = Clock::now();
        double totalHardMs = (turn == 0) ? 310.0 : 54.0;
        auto hardDeadline = turnStart + std::chrono::milliseconds(int(totalHardMs));

        double prog[4];
        for (int i = 0; i < 4; ++i) prog[i] = evalPodState(pods[i], tr);

        // Smart oppLead selection: penalize detected opponent blocker + hysteresis so we never chase enemy Blocker!
        double oppLeadSc2 = prog[2] - (oppBlockScore[2] > 1.2 ? 2400.0 : 0.0) + (prevOppLead == 2 ? 500.0 : 0.0);
        double oppLeadSc3 = prog[3] - (oppBlockScore[3] > 1.2 ? 2400.0 : 0.0) + (prevOppLead == 3 ? 500.0 : 0.0);
        int oppLead = (oppLeadSc2 >= oppLeadSc3) ? 2 : 3;
        prevOppLead = oppLead;
        int oppOther = 5 - oppLead;

        if (turn == 0) {
            double laneSc[2];
            for (int k = 0; k < 2; ++k) {
                laneSc[k] = -len(tr.apexPt[0] - pods[k].p);
                V toCp1 = unit(tr.cp[1 % tr.n] - pods[k].p);
                for (int e = 2; e <= 3; ++e) {
                    V rel = pods[e].p - pods[k].p;
                    if (len(rel) < 1200.0 && dot(rel, toCp1) > 150.0) laneSc[k] -= 320.0;
                }
            }
            runnerIdx = (laneSc[0] >= laneSc[1]) ? 0 : 1;
        } else if (turn <= 2) {
            runnerIdx = (prog[0] >= prog[1]) ? 0 : 1;
        } else {
            int other = 1 - runnerIdx;
            if (prog[other] > prog[runnerIdx] + 1500.0) runnerIdx = other;
        }
        int blockerIdx = 1 - runnerIdx;
        bool useBlocker = (turn >= BLK_START_TURN && teamAge < 65);

        Act allPlans[4][H];
        for (int k = 0; k < 2; ++k) {
            if (hasWarm[k]) {
                for (int i = 0; i < H - 1; ++i) allPlans[k][i] = warmPlans[k][i + 1];
                Pod p = pods[k];
                for (int i = 0; i < H - 1; ++i) stepSolo(p, allPlans[k][i], turn + i, tr);
                allPlans[k][H - 1] = fastRaceDriver(p, turn + H - 1, tr, false);
            } else {
                Pod p = pods[k];
                for (int i = 0; i < H; ++i) {
                    allPlans[k][i] = fastRaceDriver(p, turn + i, tr, i == 0 && (SAVE_T0_BOOST == 0 || k == runnerIdx));
                    stepSolo(p, allPlans[k][i], turn + i, tr);
                }
            }
        }

        // Phase A: Predict oppLead (5ms, 30ms turn 0) and oppOther (tracking MOVING Runner!)
        predictPureRace(oppLead, allPlans[oppLead], (turn == 0) ? 28.0 : 5.0);
        bool oppIsBlocking = (oppBlockScore[oppOther] > 1.05 ||
                              (prog[oppLead] - prog[oppOther] > 2200.0) ||
                              len(pods[oppOther].p - pods[runnerIdx].p) < 2200.0);
        auto updateOppOtherPlan = [&]() {
            Pod op = pods[oppOther];
            Pod rp = pods[runnerIdx];
            V oppAmb = computeAmbushPointTraj(op, rp, nullptr, runnerIdx, tr);
            for (int i = 0; i < H; ++i) {
                allPlans[oppOther][i] = oppIsBlocking ? simpleInterceptDriver(op, rp, oppAmb, turn + i)
                                                      : fastRaceDriver(op, turn + i, tr, i == 0);
                stepSolo(op, allPlans[oppOther][i], turn + i, tr);
                stepSolo(rp, allPlans[runnerIdx][i], turn + i, tr);
            }
        };
        updateOppOtherPlan();

        // Phase B -> C -> D: Coupled Joint Runner + Blocker Optimization (hard-capped at 54ms)!
        double scale = (turn == 0) ? 5.2 : 1.0;
        optimizePod(runnerIdx, false, oppLead, oppOther, oppIsBlocking, prog, allPlans, 21.0 * scale, false, false, hardDeadline);
        if (oppIsBlocking) updateOppOtherPlan(); // Re-predict enemy blocker against Runner's NEW path!
        optimizePod(blockerIdx, useBlocker, oppLead, oppOther, oppIsBlocking, prog, allPlans, 19.5 * scale, false, (SAVE_T0_BOOST != 0 && turn == 0), hardDeadline);
        optimizePod(runnerIdx, false, oppLead, oppOther, oppIsBlocking, prog, allPlans, 8.5 * scale, true, false, hardDeadline);

        outActs[0] = allPlans[0][0];
        outActs[1] = allPlans[1][0];
    }
};

} // namespace

int main() {
    int laps, n;
    V cps[MAXC];
    if (scanf("%d%d", &laps, &n) != 2) return 0;
    for (int i = 0; i < n; ++i) {
        int x, y;
        if (scanf("%d%d", &x, &y) != 2) return 0;
        cps[i] = {double(x), double(y)};
    }

    SoloTeamAgent agent;
    agent.init(laps, n, cps);

    int raw[4][6];
    for (;;) {
        for (int i = 0; i < 4; ++i)
            if (scanf("%d%d%d%d%d%d", &raw[i][0], &raw[i][1], &raw[i][2], &raw[i][3], &raw[i][4], &raw[i][5]) != 6) return 0;

        agent.updateState(raw);
        Act best[2];
        agent.think(best);

        for (int i = 0; i < 2; ++i) {
            int ox, oy;
            actToTarget(agent.pods[i], best[i], agent.turn == 0, ox, oy);
            agent.lastActs[i] = best[i];
            agent.lastOutX[i] = ox;
            agent.lastOutY[i] = oy;
            if (best[i].pow == SHIELD_POW) {
                printf("%d %d SHIELD\n", ox, oy);
            } else if (best[i].pow == BOOST_POW) {
                printf("%d %d BOOST\n", ox, oy);
            } else {
                int p = std::max(0, std::min(200, int(best[i].pow)));
                printf("%d %d %d\n", ox, oy, p);
            }
        }
        fflush(stdout);
        ++agent.turn;
    }
}
