// crow racing bot: exact physics + annealing search + learned value network
#pragma GCC optimize("O3,unroll-loops,fast-math")
#pragma GCC target("avx2,fma")
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <immintrin.h>
#include <cmath>
#include <algorithm>
// shared: tiny MLP + features (trainer and bot use the same code)
constexpr int NF = 16, NH = 64;
constexpr float GAMMA = 0.985f, OSC = 6.f, HSPD = 800.f;
struct Net {
    alignas(32) float W1[NF][NH];
    float b1[NH];
    float W2[NH][NH];
    float b2[NH];
    float W3[NH][NH];
    float b3[NH];
    float Wo[NH];
    float bo[8];
};
constexpr int NPAR = sizeof(Net) / sizeof(float);
static inline __m256 lrelu(__m256 z) { return _mm256_max_ps(z, _mm256_mul_ps(z, _mm256_set1_ps(0.05f))); }
static inline float hsum(__m256 v) {
    __m128 a = _mm_add_ps(_mm256_castps256_ps128(v), _mm256_extractf128_ps(v, 1));
    a = _mm_add_ps(a, _mm_movehl_ps(a, a));
    a = _mm_add_ss(a, _mm_shuffle_ps(a, a, 1));
    return _mm_cvtss_f32(a);
}
// forward; z/h are scratch (64 floats each, aligned)
static inline void dense(const float W[NH][NH], const float* bias, const float* in, float* z, float* h) {
    __m256 a[8];
    for (int k = 0; k < 8; k++) a[k] = _mm256_loadu_ps(bias + 8 * k);
    for (int j = 0; j < NH; j++) {
        const __m256 xj = _mm256_broadcast_ss(in + j);
        for (int k = 0; k < 8; k++) a[k] = _mm256_fmadd_ps(xj, _mm256_loadu_ps(W[j] + 8 * k), a[k]);
    }
    for (int k = 0; k < 8; k++) { _mm256_store_ps(z + 8 * k, a[k]); _mm256_store_ps(h + 8 * k, lrelu(a[k])); }
}
struct Scratch { alignas(32) float z1[NH], h1[NH], z2[NH], h2[NH], z3[NH], h3[NH]; };
static inline float forward(const Net& n, const float* x, Scratch& s) {
    __m256 a[8];
    for (int k = 0; k < 8; k++) a[k] = _mm256_loadu_ps(n.b1 + 8 * k);
    for (int j = 0; j < NF; j++) {
        const __m256 xj = _mm256_set1_ps(x[j]);
        for (int k = 0; k < 8; k++) a[k] = _mm256_fmadd_ps(xj, _mm256_loadu_ps(n.W1[j] + 8 * k), a[k]);
    }
    for (int k = 0; k < 8; k++) { _mm256_store_ps(s.z1 + 8 * k, a[k]); _mm256_store_ps(s.h1 + 8 * k, lrelu(a[k])); }
    dense(n.W2, n.b2, s.h1, s.z2, s.h2);
    dense(n.W3, n.b3, s.h2, s.z3, s.h3);
    __m256 o = _mm256_setzero_ps();
    for (int k = 0; k < 8; k++) o = _mm256_fmadd_ps(_mm256_load_ps(s.h3 + 8 * k), _mm256_loadu_ps(n.Wo + 8 * k), o);
    return hsum(o) + n.bo[0];
}
// features. pod position p, velocity v, heading f (unit), checkpoints c1 c2 c3, cooldown
static inline void features(float px, float py, float vx, float vy, float fx, float fy,
                            float c1x, float c1y, float c2x, float c2y, float c3x, float c3y, int cd, float* x, float& d1out) {
    const float rx = -fy, ry = fx;
    const float dx = c1x - px, dy = c1y - py;
    const float d1 = std::sqrt(dx * dx + dy * dy) + 1e-3f, i1 = 1.f / d1;
    const float nx = dx * i1, ny = dy * i1;
    const float ex = c2x - c1x, ey = c2y - c1y;
    const float d12 = std::sqrt(ex * ex + ey * ey) + 1e-3f, i12 = 1.f / d12;
    const float mx = ex * i12, my = ey * i12;
    const float gx = c3x - c2x, gy = c3y - c2y;
    const float i23 = 1.f / (std::sqrt(gx * gx + gy * gy) + 1e-3f);
    const float kx = gx * i23, ky = gy * i23;
    const float a = dx * fx + dy * fy, b = dx * rx + dy * ry;
    const float s = b < 0 ? -1.f : 1.f;
    x[0] = a * (1.f / 4000);
    x[1] = s * b * (1.f / 4000);
    x[2] = std::min(d1, 16000.f) * (1.f / 6000);
    x[3] = a * i1;
    x[4] = s * b * i1;
    x[5] = (vx * fx + vy * fy) * (1.f / 600);
    x[6] = s * (vx * rx + vy * ry) * (1.f / 600);
    x[7] = (vx * nx + vy * ny) * (1.f / 600);
    x[8] = s * (nx * vy - ny * vx) * (1.f / 600);
    x[9] = nx * mx + ny * my;
    x[10] = s * (nx * my - ny * mx);
    x[11] = d12 * (1.f / 8000);
    x[12] = mx * kx + my * ky;
    x[13] = s * (mx * ky - my * kx);
    x[14] = std::min(d1, 3000.f) * (1.f / 1000);
    x[15] = cd * (1.f / 3);
    d1out = d1;
}
static const float WS[8] = {1.337507963e-04f,5.958620831e-05f,1.713041365e-04f,3.020970896e-05f,4.982039332e-05f,2.013046108e-05f,1.254474744e-05f,5.431379192e-06f};
static const char* const WB[] = {
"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"};


// ---------------------------------------------------------------- parameters
#ifndef TB
#define TB 55.0          // ms of search per turn
#endif
#ifndef DEPTH
#define DEPTH 8
#endif
#ifndef W1V1
#define W1V1 0.02f        // weight of opponent progress in 1v1
#endif
#ifndef WFFA
#define WFFA 0.02f       // weight of each opponent in FFA
#endif
#ifndef BPEN
#define BPEN 2.6f        // value of keeping the boost (turns)
#endif
#ifndef SPEN
#define SPEN 3.0f        // extra cost of a shield (turns)
#endif
#ifndef T0
#define T0 0.8f
#endif
#ifndef T1
#define T1 0.02f
#endif
#ifndef MIX
#define MIX 2
#endif
#ifndef AUTO
#define AUTO 1
#endif
#ifndef BOOST0
#define BOOST0 0
#endif
#ifndef WEND
#define WEND 0.4f
#endif
#ifndef WENDN
#define WENDN 2
#endif
#ifndef OPPF
#define OPPF 0.22        // share of the budget spent predicting opponents
#endif

static double nowMs() {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
struct Rng {
    unsigned long long s = 0x2545F4914F6CDD1DULL;
    inline unsigned u() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return unsigned(s >> 11); }
    inline float f() { return (u() & 0xffffff) * (1.f / 16777216); }
} rng;

// ---------------------------------------------------------------- world
constexpr int MP = 6, D = DEPTH;
int NCP, NEED, NPOD;
float CX[16], CY[16], LEG[16];   // LEG[k]: bonus for the leg leaving checkpoint k
static Net net;

struct Pod { float x, y, vx, vy, ux, uy; int passed, cd; };
struct State {
    Pod p[MP];
    float acc[MP];      // discounted leg bonuses
    float fin[MP];      // finish time or 0
    unsigned touched;
    unsigned short shUse[MP];   // bit step: pod i's shield actually met a collision
};
struct Gene { float r, t; int s; };   // r in [-1,1] * 18 deg; t thrust; s: 0 none, 1 shield, 2 boost
struct Plan { Gene g[D]; };

static float GP[D + 2];

static inline bool through(float mx, float my, float rx, float ry) {
    const float c = rx * rx + ry * ry - 360000.f;
    if (c < 0) return true;
    const float d = mx * rx + my * ry;
    if (d <= 0) return false;
    const float l = mx * mx + my * my;
    return d < l ? d * d > c * l : l - 2 * d + c < 0;
}
static inline void passCheck(State& S, int i, float fx, float fy, float t0, float t1, int step) {
    Pod& p = S.p[i];
    if (p.passed >= NEED) return;
    const int k = (p.passed + 1) % NCP;
    const float rx = CX[k] - fx, ry = CY[k] - fy, mx = p.x - fx, my = p.y - fy;
    if (!through(mx, my, rx, ry)) return;
    ++p.passed;
    if (p.passed >= NEED) {
        const float c = rx * rx + ry * ry - 360000.f, b = mx * rx + my * ry;
        const float f = c <= 0 ? 0 : c / (b + std::sqrt(std::max(0.f, b * b - (mx * mx + my * my) * c)));
        S.fin[i] = step + t0 + (t1 - t0) * f + 0.001f;
    } else S.acc[i] += GP[step] * LEG[k];
}
static inline float hitTime(float dx, float dy, float vx, float vy, float top) {
    const float b = dx * vx + dy * vy, c = dx * dx + dy * dy - 640000.f;
    if (c < -1.f) return b < 0 ? 0 : 2;
    if (b >= 0) return 2;
    if (c <= 0) return 0;
    if (c > -2 * b * top) return 2;
    const float a = vx * vx + vy * vy, det = b * b - a * c;
    if (det <= 0) return 2;
    const float s = c / (std::sqrt(det) - b);
    return s < top ? s : 2;
}
static inline void bounce(Pod& a, Pod& b, bool sa, bool sb) {
    const float dx = a.x - b.x, dy = a.y - b.y;
    const float r2 = dx * dx + dy * dy;
    if (r2 < 1e-6f) return;
    const float ma = sa ? .1f : 1.f, mb = sb ? .1f : 1.f, inv = 1.f / std::sqrt(r2);
    const float f = -(dx * (a.vx - b.vx) + dy * (a.vy - b.vy)) * inv / (ma + mb);
    const float k = (f + std::max(f, 120.f)) * inv;
    const float kx = dx * k, ky = dy * k;
    a.vx += kx * ma; a.vy += ky * ma;
    b.vx -= kx * mb; b.vy -= ky * mb;
    if (r2 < 640000.f) {
        const float z = 400.01f * inv - .5f;
        a.x += dx * z; a.y += dy * z;
        b.x -= dx * z; b.y -= dy * z;
    }
}
// advance all pods in `ids` by one turn. g[i] is the gene of pod i this step
static void step(State& S, const Gene* g, const int* ids, int n, int stepNo, bool freeTurn) {
    bool sh[MP];
    float fx[MP], fy[MP], since[MP];
    for (int k = 0; k < n; k++) {
        const int i = ids[k];
        Pod& p = S.p[i];
        const Gene& a = g[i];
        if (p.passed >= NEED) continue;
        float r = a.r < -1 ? -1 : a.r > 1 ? 1 : a.r;
        if (freeTurn && stepNo == 0) {
            const float an = r * 3.14159265f;
            const float c = cosf(an), s = sinf(an);
            const float ux = p.ux * c - p.uy * s, uy = p.ux * s + p.uy * c;
            p.ux = ux; p.uy = uy;
        } else {
            const float an = r * 0.314159265f, a2 = an * an;
            const float c = 1 - a2 * (0.5f - a2 * (1.f / 24)), s = an * (1 - a2 * (1.f / 6 - a2 * (1.f / 120)));
            const float ux = p.ux * c - p.uy * s, uy = p.ux * s + p.uy * c;
            p.ux = ux; p.uy = uy;
        }
        sh[i] = a.s == 1;
        if (sh[i]) p.cd = 3;
        else if (p.cd) --p.cd;
        else {
            const float w = a.s == 2 ? 650.f : float(int(a.t + .5f));
            p.vx += p.ux * w; p.vy += p.uy * w;
        }
    }
    for (int k = 0; k < n; k++) { const int i = ids[k]; fx[i] = S.p[i].x; fy[i] = S.p[i].y; since[i] = 0; }
    float left = 1;
    for (int iter = 0;;) {
        float dt = left;
        int x = -1, y = -1;
        for (int a = 0; a < n - 1; a++) {
            const Pod& p = S.p[ids[a]];
            if (p.passed >= NEED) continue;
            for (int b = a + 1; b < n; b++) {
                const Pod& q = S.p[ids[b]];
                const float dx = p.x - q.x, dy = p.y - q.y, vx = p.vx - q.vx, vy = p.vy - q.vy;
                if (std::fabs(dx) > 800 + std::fabs(vx) * dt || std::fabs(dy) > 800 + std::fabs(vy) * dt || q.passed >= NEED) continue;
                const float t = hitTime(dx, dy, vx, vy, dt);
                if (t < dt) { dt = t; x = ids[a]; y = ids[b]; }
            }
        }
        for (int k = 0; k < n; k++) { Pod& p = S.p[ids[k]]; p.x += p.vx * dt; p.y += p.vy * dt; }
        if (x < 0) break;
        const float now = 1 - left + dt;
        bounce(S.p[x], S.p[y], sh[x], sh[y]);
        if (sh[x]) S.shUse[x] |= 1u << stepNo;
        if (sh[y]) S.shUse[y] |= 1u << stepNo;
        S.touched |= (1u << x) | (1u << y);
        passCheck(S, x, fx[x], fy[x], since[x], now, stepNo);
        passCheck(S, y, fx[y], fy[y], since[y], now, stepNo);
        fx[x] = S.p[x].x; fy[x] = S.p[x].y; fx[y] = S.p[y].x; fy[y] = S.p[y].y;
        since[x] = since[y] = now;
        left -= dt;
        if (left <= 1e-6f) break;
        if (++iter > 20) break;
    }
    for (int k = 0; k < n; k++) {
        const int i = ids[k];
        Pod& p = S.p[i];
        if (p.passed >= NEED) continue;
        p.x = std::floor(p.x + .5f); p.y = std::floor(p.y + .5f);
        p.vx = float(int(p.vx * .85f)); p.vy = float(int(p.vy * .85f));
        passCheck(S, i, fx[i], fy[i], since[i], 1, stepNo);
    }
}

static bool DESPERATE = false;   // no checkpoint for a long time: forget finesse, just get there
// cost-to-go of one pod (turns-like units)
static inline float costToGo(const Pod& p) {
    const int k = (p.passed + 1) % NCP;
    if (DESPERATE) {
        const float dx = CX[k] - p.x - 3.f * p.vx, dy = CY[k] - p.y - 3.f * p.vy;
        return std::sqrt(dx * dx + dy * dy) / 500.f;
    }
    float c1x = CX[k], c1y = CY[k], c2x, c2y, c3x, c3y;
    const int rem = NEED - p.passed;
    if (rem >= 2) { c2x = CX[(k + 1) % NCP]; c2y = CY[(k + 1) % NCP]; }
    else {
        const float dx = c1x - p.x, dy = c1y - p.y, l = 6000.f / (std::sqrt(dx * dx + dy * dy) + 1);
        c2x = c1x + dx * l; c2y = c1y + dy * l;
    }
    if (rem >= 3) { c3x = CX[(k + 2) % NCP]; c3y = CY[(k + 2) % NCP]; }
    else { c3x = c2x + (c2x - c1x); c3y = c2y + (c2y - c1y); }
    Scratch sc; alignas(32) float x[NF];
    float d1;
    features(p.x, p.y, p.vx, p.vy, p.ux, p.uy, c1x, c1y, c2x, c2y, c3x, c3y, p.cd, x, d1);
    return d1 / HSPD + OSC * forward(net, x, sc);
}
static inline float leafScore(const State& S, int i, int depth) {
    if (S.p[i].passed >= NEED) return S.acc[i] + 200.f - 3.f * S.fin[i];
    return S.acc[i] - GP[depth] * costToGo(S.p[i]);
}
// score of a finished rollout st[0..D]: mix of two horizons to damp network noise
static inline float podScore(const State* st, int i) {
#if MIX
    return 0.6f * leafScore(st[D], i, D) + 0.4f * leafScore(st[D - MIX], i, D - MIX);
#else
    return leafScore(st[D], i, D);
#endif
}

// ---------------------------------------------------------------- search
struct Search {
    State root;
    int ids[MP], n;            // pods that are simulated
    Plan plan[MP];
    float w[MP];               // weight of each pod in the objective of the searched pod
    float base[MP];            // score of a pod that was never touched
    int me;
    bool freeTurn;
    int boostAvail[MP], cdNow[MP];
    float boostPen;

    void soloScores() {
        for (int k = 0; k < n; k++) {
            const int i = ids[k];
            State st[D + 1];
            st[0] = root;
            Gene g[MP];
            for (int d = 0; d < D; d++) { g[i] = plan[i].g[d]; st[d + 1] = st[d]; step(st[d + 1], g, &i, 1, d, freeTurn); }
            base[i] = podScore(st, i);
        }
    }
    inline void simulate(State* st, const Plan& mine, int from) {
        Gene g[MP];
        for (int d = from; d < D; d++) {
            for (int k = 0; k < n; k++) {
                const int i = ids[k];
                g[i] = (AUTO && ((st[d].touched >> i) & 1)) ? autoGene(st[d].p[i]) : plan[i].g[d];
            }
            g[me] = mine.g[d];
            st[d + 1] = st[d];
            step(st[d + 1], g, ids, n, d, freeTurn);
        }
    }
    // a bumped opponent re-aims at its checkpoint instead of replaying its open-loop plan
    static inline Gene autoGene(const Pod& p) {
        const int k = (p.passed + 1) % NCP;
        const float dx = CX[k] - p.x - 3.f * p.vx, dy = CY[k] - p.y - 3.f * p.vy;
        const float il = 1.f / (std::sqrt(dx * dx + dy * dy) + 1.f);
        const float cr = (p.ux * dy - p.uy * dx) * il, dt = (p.ux * dx + p.uy * dy) * il;
        float r = dt > 0 ? cr * 3.2f : (cr >= 0 ? 1.f : -1.f);
        r = r < -1 ? -1 : r > 1 ? 1 : r;
        return Gene{r, dt > 0 ? 200.f : 60.f, 0};
    }
    float evaluate(const State* st, const Plan& mine) {
        const State& S = st[D];
        float v = podScore(st, me);
        for (int k = 0; k < n; k++) {
            const int i = ids[k];
            if (i == me || w[i] == 0) continue;
            v -= w[i] * ((S.touched >> i) & 1 ? podScore(st, i) : base[i]);
        }
        for (int d = 0; d < D; d++) {
            if (mine.g[d].s == 1) v -= ((S.shUse[me] >> d) & 1 ? SPEN : 6.f) * GP[d];
            else if (mine.g[d].s == 2) v -= boostPen;
        }
        return v;
    }
    void mutate(Plan& p, int& first, float amp) {
        const unsigned u = rng.u();
        int i = (u >> 3) % D;
        if ((u >> 12) & 1) i = std::min<int>(i, (u >> 14) % D);
        const int kind = (u >> 18) % 100;
        Gene& g = p.g[i];
        first = i;
        if (kind < 26) g.r = std::max(-1.f, std::min(1.f, g.r + (rng.f() * 2 - 1) * (0.1f + amp)));
        else if (kind < 36) g.r = (u & 1) ? 1.f : -1.f;
        else if (kind < 40) g.r = 0;
        else if (kind < 50) g.t = std::max(0.f, std::min(200.f, g.t + (rng.f() * 2 - 1) * (40 + 200 * amp)));
        else if (kind < 57) g.t = 200;
        else if (kind < 61) g.t = 0;
        else if (kind < 73) {          // move steering between neighbouring steps
            const float dv = (rng.f() * 2 - 1) * (0.2f + amp);
            const int j = std::min(D - 1, i + 1 + int((u >> 25) & 1));
            g.r = std::max(-1.f, std::min(1.f, g.r + dv));
            p.g[j].r = std::max(-1.f, std::min(1.f, p.g[j].r - dv));
        } else if (kind < 85) {        // same steering change over a block
            const float dv = (rng.f() * 2 - 1) * (0.15f + amp);
            const int len = 2 + (u >> 25) % 4;
            for (int j = i; j < std::min(D, i + len); j++) p.g[j].r = std::max(-1.f, std::min(1.f, p.g[j].r + dv));
        } else if (kind < 94) {        // fresh random gene
            g.r = rng.f() * 2.6f - 1.3f;
            g.r = std::max(-1.f, std::min(1.f, g.r));
            g.t = (u & 2) ? 200.f : rng.f() * 200;
            if (g.s == 1) g.s = 0;
        } else if (kind < 97) {        // shield toggle (early steps only)
            const int j = (u >> 25) % 3;
            p.g[j].s = p.g[j].s == 1 ? 0 : 1;
            first = j;
        } else {                       // boost toggle
            if (boostAvail[me]) {
                const int j = (u >> 25) % 2;
                if (p.g[j].s == 2) p.g[j].s = 0;
                else { for (int k = 0; k < D; k++) if (p.g[k].s == 2) p.g[k].s = 0; p.g[j].s = 2; }
                first = 0;
            } else g.t = 200;
        }
    }
    // greedy policy rollout from the value function
    void greedyPlan(int i, Plan& out) {
        State S = root;
        Gene g[MP];
        static const float R[7] = {-1.f, -0.6f, -0.25f, 0.f, 0.25f, 0.6f, 1.f};
        for (int d = 0; d < D; d++) {
            float best = -1e30f;
            Gene bg{0, 200, 0};
            const int nr = (freeTurn && d == 0) ? 25 : 7;
            for (int a = 0; a < nr; a++) for (int t = 0; t < 2; t++) {
                Gene c{(freeTurn && d == 0) ? (a - 12) / 12.f : R[a], t ? 0.f : 200.f, 0};
                if (t && S.p[i].cd) continue;
                State s = S;
                g[i] = c;
                step(s, g, &i, 1, d, freeTurn);
                const float v = leafScore(s, i, d + 1);
                if (v > best) best = v, bg = c;
            }
            out.g[d] = bg;
            g[i] = bg;
            step(S, g, &i, 1, d, freeTurn);
        }
    }
    // anneal the plan of pod `me` until the deadline; returns best score
    float run(double deadline) {
        static State buf[2][D + 1];
        State* cur = buf[0];
        State* nxt = buf[1];
        cur[0] = root;
        nxt[0] = root;
        Plan cp = plan[me];
        simulate(cur, cp, 0);
        float cs = evaluate(cur, cp);
        // extra seeds
        {
            Plan s[6];
            int ns = 0;
            greedyPlan(me, s[ns]); ns++;
            for (int d = 0; d < D; d++) s[ns].g[d] = {0, 200, 0}; ns++;
            for (int d = 0; d < D; d++) s[ns].g[d] = {1, 200, 0}; ns++;
            for (int d = 0; d < D; d++) s[ns].g[d] = {-1, 200, 0}; ns++;
            s[ns] = cp; s[ns].g[0].s = 1; ns++;
            s[ns] = s[0]; s[ns].g[0].s = 1; ns++;
            for (int k = 0; k < ns; k++) {
                simulate(nxt, s[k], 0);
                const float v = evaluate(nxt, s[k]);
                if (v > cs) { cs = v; cp = s[k]; std::swap(cur, nxt); nxt[0] = root; }
            }
        }
        Plan best = cp;
        float bs = cs;
        const double start = nowMs(), span = std::max(0.05, deadline - start);
        float temp = T0, amp = 0.5f, itemp = 1 / temp;
        for (long it = 0;; it++) {
            if ((it & 63) == 0) {
                const double t = nowMs();
                if (t >= deadline) break;
                const float fr = float((t - start) / span);
                temp = T0 * powf(T1 / T0, fr);
                itemp = 1 / temp;
                amp = 0.5f * (1 - fr) + 0.02f;
            }
            Plan c = cp;
            int first;
            mutate(c, first, amp);
            if (rng.u() & 1) { int f2; mutate(c, f2, amp); first = std::min(first, f2); }
            nxt[first] = cur[first];
            simulate(nxt, c, first);
            const float v = evaluate(nxt, c);
            // Metropolis with exponential draw
            if (v >= cs || (v - cs) * itemp > std::log(rng.f() + 1e-7f)) {
                cs = v;
                cp = c;
                for (int d = 0; d <= first; d++) nxt[d] = cur[d];
                std::swap(cur, nxt);
                if (v > bs) { bs = v; best = c; }
            }
        }
        plan[me] = best;
        return bs;
    }
};

// ---------------------------------------------------------------- tracking
struct Info {
    int x, y, vx, vy, angle, next;
    int passed = 0, cd = 0, boost = 1, since = 0;
    bool dead = false;
    float ux = 1, uy = 0;
    Plan plan;
    bool hasPlan = false;
};

static void shiftPlan(Plan& p) {
    for (int d = 0; d + 1 < D; d++) p.g[d] = p.g[d + 1];
    p.g[D - 1].s = 0;
}
static void defaultPlan(Plan& p) { for (int d = 0; d < D; d++) p.g[d] = {0, 200, 0}; }

static void loadNet() {
    static int16_t q[NPAR];
    int bits = 0; unsigned acc = 0; int out = 0;
    unsigned char* dst = reinterpret_cast<unsigned char*>(q);
    for (const char* part : WB)
        for (const char* s = part; *s; s++) {
            const char c = *s;
            int v = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
            if (v < 0) continue;
            acc = (acc << 6) | v; bits += 6;
            if (bits >= 8) { bits -= 8; if (out < int(sizeof q)) dst[out++] = (acc >> bits) & 255; }
        }
    float* f = reinterpret_cast<float*>(&net);
    const int sizes[8] = {NF * NH, NH, NH * NH, NH, NH * NH, NH, NH, 8};
    int k = 0;
    for (int b = 0; b < 8; b++) for (int i = 0; i < sizes[b]; i++, k++) f[k] = q[k] * WS[b];
}

int main() {
    loadNet();
    int laps, n, cars;
    if (scanf("%d%d", &laps, &n) != 2) return 0;
    NCP = n; NEED = n * laps;
    for (int i = 0; i < n; i++) { int a, b; if (scanf("%d%d", &a, &b) != 2) return 0; CX[i] = float(a); CY[i] = float(b); }
    for (int i = 0; i < n; i++) {
        const float dx = CX[(i + 1) % n] - CX[i], dy = CY[(i + 1) % n] - CY[i];
        LEG[i] = std::sqrt(dx * dx + dy * dy) / HSPD + 1.f;
    }
    if (scanf("%d", &cars) != 1) return 0;
    NPOD = std::min(cars, MP);
    GP[0] = 1;
    for (int d = 1; d < D + 2; d++) GP[d] = GP[d - 1] * GAMMA;
    static Info in[8], prev[8];
    static Search sr;
    int myOrderX = 0, myOrderY = 0, myOrderT = 0;
    for (int turn = 0;; turn++) {
        for (int i = 0; i < cars; i++) {
            int x, y, vx, vy, a, nx;
            if (scanf("%d%d%d%d%d%d", &x, &y, &vx, &vy, &a, &nx) != 6) return 0;
            if (i >= NPOD) continue;
            Info& q = in[i];
            prev[i] = q;
            if (x == -100000 && y == -100000) { q.dead = true; continue; }
            if (turn == 0) { q.next = nx; }
            else if (nx != q.next) { q.passed++; q.next = nx; q.since = 0; }
            else q.since++;
            q.x = x; q.y = y; q.vx = vx; q.vy = vy; q.angle = a;
        }
        const double t0 = nowMs();
        // headings
        for (int i = 0; i < NPOD; i++) {
            Info& q = in[i];
            if (q.dead) continue;
            const float tx = CX[q.next] - q.x, ty = CY[q.next] - q.y, tl = std::sqrt(tx * tx + ty * ty) + 1e-3f;
            if (q.angle < 0) { q.ux = tx / tl; q.uy = ty / tl; }
            else {
                const float ax = cosf(q.angle * 0.0174532925f), ay = sinf(q.angle * 0.0174532925f);
                if (i != 0 || q.ux * ax + q.uy * ay < 0.99985f) { q.ux = ax; q.uy = ay; }
            }
        }
        // infer what the others did last turn (shield / boost)
        if (turn > 0 && NPOD > 1) {
            State S{};
            int ids[MP], m = 0;
            Gene g[MP];
            for (int i = 0; i < NPOD; i++) {
                if (prev[i].dead || in[i].dead) continue;
                const Info& q = prev[i];
                // heading used last turn is the current one, so no extra rotation
                S.p[i] = {float(q.x), float(q.y), float(q.vx), float(q.vy), in[i].ux, in[i].uy, q.passed, i ? (q.cd > 0 ? 1 : 0) : q.cd};
                ids[m++] = i;
                g[i] = {0, q.cd > 0 ? 0.f : 200.f, 0};
            }
            if (!prev[0].dead) {
                g[0] = {0, float(myOrderT >= 0 ? myOrderT : 0), 0};
                if (myOrderT == -1) g[0].s = 1;
                else if (myOrderT == 650) g[0].s = prev[0].boost ? 2 : 0, g[0].t = 200;
            }
            for (int k = 0; k < m; k++) {
                const int i = ids[k];
                if (i == 0) continue;
                const float H[5][2] = {{200, 0}, {0, 1}, {0, 0}, {200, 2}, {100, 0}};
                float best = 1e30f; int bh = 0;
                for (int h = 0; h < 5; h++) {
                    if (h == 3 && !prev[i].boost) continue;
                    if (prev[i].cd > 0 && (h == 0 || h == 3 || h == 4)) continue;
                    State s = S;
                    Gene gg[MP];
                    memcpy(gg, g, sizeof g);
                    gg[i] = {0, H[h][0], int(H[h][1])};
                    step(s, gg, ids, m, 1, false);
                    const Pod& p = s.p[i];
                    float e = std::fabs(p.x - in[i].x) + std::fabs(p.y - in[i].y) + std::fabs(p.vx - in[i].vx) + std::fabs(p.vy - in[i].vy);
                    if (h == 1) e += 6;   // a shield only differs from coasting when something was hit
                    if (e < best) best = e, bh = h;
                }
                g[i] = {0, H[bh][0], int(H[bh][1])};
                if (best < 150) {
                    if (bh == 1) in[i].cd = 3;
                    else {
                        if (bh == 2 && prev[i].cd == 0) in[i].cd = 0;
                        else in[i].cd = std::max(0, prev[i].cd - 1);
                        if (bh == 3) in[i].boost = 0;
                    }
                } else in[i].cd = std::max(0, prev[i].cd - 1);
            }
        }
        // ---------------- set up search
        Info& me = in[0];
        State root{};
        for (int i = 0; i < NPOD; i++) {
            const Info& q = in[i];
            if (q.dead) { root.p[i].passed = NEED; continue; }
            root.p[i] = {float(q.x), float(q.y), float(q.vx), float(q.vy), q.ux, q.uy, q.passed, q.cd};
        }
        sr.root = root;
        sr.freeTurn = turn == 0;
        // which pods can interact with me within the horizon
        int rel[MP], nrel = 0;
        for (int i = 1; i < NPOD; i++) {
            if (in[i].dead) continue;
            const float dx = in[i].x - me.x, dy = in[i].y - me.y, dvx = in[i].vx - me.vx, dvy = in[i].vy - me.vy;
            const float dist = std::sqrt(dx * dx + dy * dy), rv = std::sqrt(dvx * dvx + dvy * dvy);
            if (dist < 3600 + rv * 4 || NPOD == 2) rel[nrel++] = i;
        }
        for (int i = 0; i < NPOD; i++) {
            Info& q = in[i];
            if (q.hasPlan) shiftPlan(q.plan); else defaultPlan(q.plan);
            sr.boostAvail[i] = q.boost;
        }
        // boost is worth less the closer we are to the end of the race
        {
            const int rem = NEED - me.passed;
            float pen = BPEN * std::min(1.f, (rem - 1) / float(NCP));
            if (turn == 0) pen = BPEN * 0.6f;
            sr.boostPen = pen;
        }
        for (int d = 0; d < D; d++) if (!me.boost && me.plan.g[d].s == 2) me.plan.g[d].s = 0;
        const bool duel = NPOD == 2;
        // ---- opponents: greedy plan from the value function, then a short anneal
        for (int k = 0; k < nrel; k++) {
            const int i = rel[k];
            sr.me = i; sr.ids[0] = i; sr.n = 1;
            for (int j = 0; j < MP; j++) { sr.w[j] = 0; }
            sr.plan[i] = in[i].plan;
            const int saved = sr.boostAvail[i];
            sr.boostAvail[i] = 0;
            for (int d = 0; d < D; d++) { if (sr.plan[i].g[d].s == 2) sr.plan[i].g[d].s = 0; if (sr.plan[i].g[d].s == 1) sr.plan[i].g[d].s = 0; }
            const float bp = sr.boostPen;
            sr.run(nowMs() + TB * OPPF * 0.6 / std::max(1, nrel));
            for (int d = 0; d < D; d++) if (sr.plan[i].g[d].s == 1) sr.plan[i].g[d].s = 0;
            sr.boostPen = bp;
            sr.boostAvail[i] = saved;
            in[i].plan = sr.plan[i];
        }
        // ---- me (with opponents fixed)
        auto setupMe = [&]() {
            sr.me = 0;
            sr.ids[0] = 0; sr.n = 1;
            for (int k = 0; k < nrel; k++) sr.ids[sr.n++] = rel[k];
            for (int j = 0; j < MP; j++) sr.w[j] = 0;
            for (int k = 0; k < nrel; k++) {
                sr.w[rel[k]] = duel ? W1V1 : WFFA;
                // in a duel, once the opponent is on its last checkpoints, delaying it matters
                if (duel && NEED - in[rel[k]].passed <= WENDN && in[rel[k]].passed > me.passed) sr.w[rel[k]] = WEND;
            }
            sr.plan[0] = me.plan;
            for (int k = 0; k < nrel; k++) sr.plan[rel[k]] = in[rel[k]].plan;
            sr.soloScores();
        };
        const double total = t0 + TB;
        DESPERATE = me.since > 55;
        if (nrel > 0) {
            // first pass of my own plan
            setupMe();
            sr.run(nowMs() + (total - nowMs()) * 0.4);
            me.plan = sr.plan[0];
            // opponents react to my plan
            for (int k = 0; k < nrel; k++) {
                const int i = rel[k];
                sr.me = i; sr.ids[0] = i; sr.ids[1] = 0; sr.n = 2;
                for (int j = 0; j < MP; j++) sr.w[j] = 0;
                sr.w[0] = duel ? 0.3f : 0.05f;
                sr.plan[i] = in[i].plan; sr.plan[0] = me.plan;
                const int saved = sr.boostAvail[i];
                sr.boostAvail[i] = 0;
                sr.soloScores();
                sr.run(nowMs() + TB * OPPF * 0.4 / nrel);
                sr.boostAvail[i] = saved;
                // keep predictions conservative: no planned future shields
                for (int d = 1; d < D; d++) if (sr.plan[i].g[d].s == 1) sr.plan[i].g[d].s = 0;
                in[i].plan = sr.plan[i];
            }
        }
        setupMe();
        sr.run(total);
        me.plan = sr.plan[0];
        for (int i = 0; i < NPOD; i++) in[i].hasPlan = true;
        // opening boost when the first leg is long enough
        if (BOOST0 && turn == 0 && me.plan.g[0].s == 0) {
            const float dx = CX[me.next] - me.x, dy = CY[me.next] - me.y;
            if (std::sqrt(dx * dx + dy * dy) > BOOST0) {
                me.plan.g[0].s = 2;
                me.plan.g[0].r = 0;      // straight at the checkpoint
            }
        }
        // ---------------- output
        const Gene& g = me.plan.g[0];
        float r = std::max(-1.f, std::min(1.f, g.r));
        float ux = me.ux, uy = me.uy, ang;
        if (turn == 0) {
            ang = atan2f(uy, ux) + r * 3.14159265f;
        } else {
            float rr = r * 0.314159265f;
            if (r >= 0.999f) rr = 0.45f;
            if (r <= -0.999f) rr = -0.45f;
            ang = atan2f(uy, ux) + rr;
        }
        const int tx = me.x + int(std::lround(cos(double(ang)) * 100000.0));
        const int ty = me.y + int(std::lround(sin(double(ang)) * 100000.0));
        // exact heading as the referee will compute it
        {
            double wx = tx - me.x, wy = ty - me.y;
            const double l = std::sqrt(wx * wx + wy * wy);
            wx /= l; wy /= l;
            if (turn == 0 || ux * wx + uy * wy > 0.9510565162951536) { me.ux = float(wx); me.uy = float(wy); }
            else {
                const double s = ux * wy - uy * wx > 0 ? 0.30901699437494745 : -0.30901699437494745;
                const double nx = 0.9510565162951536 * ux - s * uy, ny = s * ux + 0.9510565162951536 * uy;
                me.ux = float(nx); me.uy = float(ny);
            }
        }
        int thrust = int(g.t + .5f);
        myOrderX = tx; myOrderY = ty;
        if (g.s == 1) { myOrderT = -1; me.cd = 3; printf("%d %d SHIELD\n", tx, ty); }
        else if (g.s == 2 && me.boost && !me.cd) { myOrderT = 650; me.boost = 0; printf("%d %d BOOST\n", tx, ty); }
        else {
            if (g.s == 2) thrust = 200;
            myOrderT = me.cd ? 0 : thrust;   // what the engine will really apply
            if (me.cd) --me.cd;
            printf("%d %d %d\n", tx, ty, thrust);
        }
        fflush(stdout);
        (void)myOrderX; (void)myOrderY;
    }
}
