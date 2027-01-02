#pragma GCC optimize("O3,unroll-loops,omit-frame-pointer")
#pragma GCC target("avx2,fma")
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <vector>
using namespace std;

#ifndef P_DEPTH
#define P_DEPTH 11
#endif
#ifndef P_VK
#define P_VK 1.7
#endif
#ifndef P_AIM
#define P_AIM 50.0
#endif
#ifndef P_CPB
#define P_CPB 1500.0
#endif
#ifndef P_EARLY
#define P_EARLY 150.0
#endif
#ifndef P_W1
#define P_W1 0.1
#endif
#ifndef P_WF
#define P_WF 0.02
#endif
#ifndef P_MID
#define P_MID 0.25
#endif
#ifndef P_VN
#define P_VN 0.0
#endif
#ifndef P_VR
#define P_VR 4000.0
#endif
#ifndef P_M2
#define P_M2 2
#endif
#ifndef P_MC
#define P_MC 0
#endif
#ifndef P_BUDGET
#define P_BUDGET 43
#endif
#ifndef P_SHARE
#define P_SHARE 0.15
#endif
#ifndef P_PRE
#define P_PRE 0.10
#endif
#ifndef P_SHPEN
#define P_SHPEN 60
#endif
#ifndef P_T0
#define P_T0 150.0
#endif
#ifndef P_T1
#define P_T1 15.0
#endif

constexpr int DEPTH = P_DEPTH;
constexpr int MP = 6;
constexpr double PI = 3.141592653589793;

static inline double nowMs() { return chrono::duration<double, milli>(chrono::steady_clock::now().time_since_epoch()).count(); }
static uint64_t rs = 0x9E3779B97F4A7C15ULL;
static inline uint32_t rnd() { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)rs; }
static inline float frnd() { return (rnd() >> 8) * (1.0f / 16777216.0f); }

struct Pod {
    double x, y, vx, vy, ux, uy;
    int passed, cd, boost, out;
    double fin;     // 冲线时刻（相对本次搜索起点）
    double early;   // 过点的提前奖励
};
struct Gene { float a, t; int f; };  // f: 0 普通 1 护盾 2 加速

static int N, LAPS = 3, NEED, P;
static double CX[10], CY[10], AX[10], AY[10], CUM[64];

static void buildLine() {
    for (int i = 0; i < N; i++) AX[i] = CX[i], AY[i] = CY[i];
    for (int it = 0; it < 200; it++)
        for (int i = 0; i < N; i++) {
            int a = (i + N - 1) % N, b = (i + 1) % N;
            // 在半径 P_AIM 的圆盘里找使两段路径最短的点
            double x = AX[i], y = AY[i];
            double d1 = hypot(x - AX[a], y - AY[a]) + 1e-9, d2 = hypot(x - AX[b], y - AY[b]) + 1e-9;
            double gx = (x - AX[a]) / d1 + (x - AX[b]) / d2, gy = (y - AY[a]) / d1 + (y - AY[b]) / d2;
            x -= gx * 40; y -= gy * 40;
            double dx = x - CX[i], dy = y - CY[i], d = hypot(dx, dy);
            if (d > P_AIM) x = CX[i] + dx * P_AIM / d, y = CY[i] + dy * P_AIM / d;
            AX[i] = x; AY[i] = y;
        }
    CUM[0] = 0;
    for (int k = 1; k <= NEED + 1; k++) {
        int i = k % N, j = (k - 1) % N;
        CUM[k] = CUM[k - 1] + hypot(AX[i] - AX[j], AY[i] - AY[j]);
    }
}

static inline bool through(double mx, double my, double rx, double ry) {
    double c = rx * rx + ry * ry - 360000.;
    if (c < 0) return true;
    double d = mx * rx + my * ry;
    if (d <= 0) return false;
    double l = mx * mx + my * my;
    return d < l ? d * d > c * l : l - 2 * d + c < 0;
}
static inline void checkCp(Pod& p, double fx, double fy, int turn) {
    int k = (p.passed + 1) % N;
    if (!through(p.x - fx, p.y - fy, CX[k] - fx, CY[k] - fy)) return;
    p.passed++;
    p.early += P_EARLY * (DEPTH - turn);
    if (p.passed >= NEED) {
        double mx = p.x - fx, my = p.y - fy, l = mx * mx + my * my;
        double f = l > 0 ? max(0., min(1., ((CX[k] - fx) * mx + (CY[k] - fy) * my) / l)) : 0;
        p.fin = turn + f;
        p.out = 1;
    }
}

static inline void control(Pod& p, const Gene& g) {
    double d = g.a * (PI / 10);
    double d2 = d * d;
    double c = 1 - d2 * (0.5 - d2 * (1. / 24 - d2 / 720)), s = d * (1 - d2 * (1. / 6 - d2 / 120));
    double ux = p.ux * c - p.uy * s, uy = p.ux * s + p.uy * c;
    p.ux = ux; p.uy = uy;
    if (g.f == 1) { p.cd = 3; return; }
    if (p.cd) { p.cd--; return; }
    double w = g.t;
    if (g.f == 2) { if (p.boost) { p.boost = 0; w = 650; } else w = 200; }
    p.vx += ux * w; p.vy += uy * w;
}

static void simulate(Pod* q, int n, const Gene* const* mv, int turn) {
    bool sh[MP];
    double fx[MP], fy[MP];
    for (int i = 0; i < n; i++) {
        sh[i] = false;
        if (q[i].out) continue;
        control(q[i], *mv[i]);
        sh[i] = mv[i]->f == 1;
        fx[i] = q[i].x; fy[i] = q[i].y;
    }
    double left = 1;
    int la = -1, lb = -1;
    for (int iter = 0; iter < 8; iter++) {
        double dt = left;
        int a = -1, b = -1;
        for (int i = 0; i < n - 1; i++) {
            if (q[i].out) continue;
            for (int j = i + 1; j < n; j++) {
                if (q[j].out) continue;
                if (i == la && j == lb) continue;
                double dx = q[i].x - q[j].x, dy = q[i].y - q[j].y, vx = q[i].vx - q[j].vx, vy = q[i].vy - q[j].vy;
                double bb = dx * vx + dy * vy;
                double c = dx * dx + dy * dy - 640000.;
                double t;
                if (bb >= 0) continue;
                if (c <= 0) t = 0;
                else {
                    if (c > -2 * bb * dt) continue;
                    double aa = vx * vx + vy * vy, det = bb * bb - aa * c;
                    if (det <= 0) continue;
                    t = c / (sqrt(det) - bb);
                }
                if (t < dt) { dt = t; a = i; b = j; }
            }
        }
        for (int i = 0; i < n; i++)
            if (!q[i].out) q[i].x += q[i].vx * dt, q[i].y += q[i].vy * dt;
        if (a < 0) break;
        Pod &A = q[a], &B = q[b];
        {
            double dx = A.x - B.x, dy = A.y - B.y, r2 = dx * dx + dy * dy;
            if (r2 > 1e-12) {
                double ma = sh[a] ? .1 : 1., mb = sh[b] ? .1 : 1., inv = 1. / sqrt(r2);
                double f = -(dx * (A.vx - B.vx) + dy * (A.vy - B.vy)) * inv / (ma + mb);
                double k = (f + max(f, 120.)) * inv;
                A.vx += dx * k * ma; A.vy += dy * k * ma;
                B.vx -= dx * k * mb; B.vy -= dy * k * mb;
            }
        }
        la = a; lb = b;
        left -= dt;
        if (left <= 1e-9) break;
    }
    for (int i = 0; i < n; i++) {
        Pod& p = q[i];
        if (p.out) continue;
        p.x = floor(p.x + .5); p.y = floor(p.y + .5);
        p.vx = trunc(.85 * p.vx); p.vy = trunc(.85 * p.vy);
        checkCp(p, fx[i], fy[i], turn);
    }
}

static inline double value(const Pod& p) {
    if (p.passed >= NEED) return CUM[NEED] + P_CPB * NEED + 40000 - 3000 * p.fin;
    int k = (p.passed + 1) % N;
    double dx = AX[k] - (p.x + P_VK * p.vx), dy = AY[k] - (p.y + P_VK * p.vy);
    double d = sqrt(dx * dx + dy * dy), extra = 0;
    if (P_VN != 0 && d < P_VR) {
        int m = (k + 1) % N;
        double ex = AX[m] - AX[k], ey = AY[m] - AY[k];
        extra = P_VN * (p.vx * ex + p.vy * ey) / sqrt(ex * ex + ey * ey + 1e-9) * (1 - d / P_VR);
    }
    return CUM[p.passed + 1] - d + P_CPB * p.passed + p.early + extra;
}

// ---- 搜索 ----
struct Ctx {
    int n = 0;              // 参与推演的车数
    int id[MP];             // 对应的全局车号
    Pod st[MP];
} ctx;
static Gene plan[MP][DEPTH];   // 按全局车号
static bool multiMode;
static double stale[MP];       // 距离上次过点的回合数

static double score(const Pod* q, const Pod* mid, int who) {
    double me = value(q[who]) + P_MID * value(mid[who]);
    if (ctx.n == 1) return me;
    if (!multiMode) {
        int o = 1 - who;
        double opp = value(q[o]) + P_MID * value(mid[o]);
        return me - P_W1 * opp;
    }
    if (who != 0) return me - P_WF * (value(q[0]) + P_MID * value(mid[0]));
    double best = 0, sum = 0;
    for (int i = 1; i < ctx.n; i++) sum += value(q[i]) + P_MID * value(mid[i]);
    (void)best;
    return me - P_WF * sum / (ctx.n - 1) * min(2.0, double(ctx.n - 1));
}

static inline void mutate(Gene& g, bool canBoost) {
    uint32_t r = rnd() % 100;
    if (r < 25) { g.a += (frnd() - .5f) * 0.5f; g.a = max(-1.f, min(1.f, g.a)); }
    else if (r < 45) { float v = frnd() * 3.f - 1.5f; g.a = max(-1.f, min(1.f, v)); }
    else if (r < 60) { uint32_t s = rnd() % 4; g.t = s < 2 ? 200.f : s == 2 ? 0.f : frnd() * 200.f; if (g.f == 1) g.f = 0; }
    else if (r < 85) { float v = frnd() * 3.f - 1.5f; g.a = max(-1.f, min(1.f, v)); g.t = (rnd() & 3) ? 200.f : frnd() * 200.f; g.f = 0; }
    else if (r < 92) { g.f = g.f == 1 ? 0 : 1; }
    else if (r < 95 && canBoost) { g.f = g.f == 2 ? 0 : 2; }
    else { g.a += (frnd() - .5f) * 0.1f; g.a = max(-1.f, min(1.f, g.a)); g.t = max(0.f, min(200.f, g.t + (frnd() - .5f) * 60)); }
}

static Gene pursuit(const Pod& p) {
    int k = (p.passed + 1) % N;
    double dx = AX[k] - p.x - 3 * p.vx, dy = AY[k] - p.y - 3 * p.vy;
    double ang = atan2(p.ux * dy - p.uy * dx, p.ux * dx + p.uy * dy);
    Gene g;
    g.a = (float)max(-1., min(1., ang / (PI / 10)));
    g.t = fabs(ang) < 1.6 ? 200.f : 20.f;
    g.f = 0;
    return g;
}

// 优化 ctx 里第 who 辆车的动作序列。iters>0 时按次数，否则按时间
static long long totalIters;
static void optimize(int who, double deadline, int iters, bool canBoost) {
    const int n = ctx.n;
    static Pod cur[DEPTH + 1][MP], nxt[DEPTH + 1][MP];
    Gene* me = plan[ctx.id[who]];
    const Gene* mv[MP];
    int gid = ctx.id[who];
    memcpy(cur[0], ctx.st, sizeof(Pod) * n);
    auto run = [&](Gene* seq, int from, Pod (*buf)[MP]) {
        for (int d = from; d < DEPTH; d++) {
            memcpy(buf[d + 1], d == from ? cur[from] : buf[d], sizeof(Pod) * n);
            for (int i = 0; i < n; i++) mv[i] = i == who ? &seq[d] : &plan[ctx.id[i]][d];
            simulate(buf[d + 1], n, mv, d);
        }
    };
    auto evalBuf = [&](Gene* seq, int from, Pod (*buf)[MP]) {
        const Pod* last = buf[DEPTH];
        const Pod* mid = DEPTH / 2 > from ? buf[DEPTH / 2] : cur[DEPTH / 2];
        double s = score(last, mid, who);
        for (int d = 0; d < DEPTH; d++)
            if (seq[d].f == 1) s -= P_SHPEN;
            else if (seq[d].f == 2) s -= 100;
        return s;
    };
    Gene best[DEPTH], tmp[DEPTH];
    memcpy(best, me, sizeof(best));
    run(best, 0, cur);
    double curScore = evalBuf(best, 0, cur), bestScore = curScore;
    Gene curG[DEPTH];
    memcpy(curG, best, sizeof(best));
    // 种子：追踪式、开盾、加速
    for (int s = 0; s < 5; s++) {
        memcpy(tmp, curG, sizeof(tmp));
        if (s == 0) {
            Pod q[MP];
            memcpy(q, ctx.st, sizeof(Pod) * n);
            for (int d = 0; d < DEPTH; d++) {
                tmp[d] = pursuit(q[who]);
                for (int i = 0; i < n; i++) mv[i] = i == who ? &tmp[d] : &plan[ctx.id[i]][d];
                simulate(q, n, mv, d);
            }
        } else if (s == 1) tmp[0].f = 1;
        else if (s == 2) { if (tmp[0].f == 1) tmp[0].f = 0; tmp[0].t = 200; }
        else if (s == 3) { if (!canBoost) continue; tmp[0].f = 2; }
        else { for (int d = 0; d < DEPTH; d++) tmp[d] = {0, 200, 0}; }
        run(tmp, 0, nxt);
        double sc = evalBuf(tmp, 0, nxt);
        if (sc > curScore) {
            curScore = sc; memcpy(curG, tmp, sizeof(tmp));
            memcpy(cur[1], nxt[1], sizeof(Pod) * MP * DEPTH);
        }
    }
    memcpy(best, curG, sizeof(best));
    bestScore = curScore;
    double start = nowMs(), dur = max(0.1, deadline - start);
    double temp = P_T0;
    float lg[256];
    for (int i = 0; i < 256; i++) lg[i] = (float)-log((i + 0.5) / 256.0);
    for (int it = 0;; it++) {
        if ((it & 63) == 0) {
            double fr = iters > 0 ? double(it) / iters : (nowMs() - start) / dur;
            if (fr >= 1) break;
            temp = P_T0 * pow(P_T1 / P_T0, fr);
        }
        totalIters++;
        int k = rnd() % DEPTH;
        if (rnd() & 1) k = min(k, int(rnd() % DEPTH));
        memcpy(tmp, curG, sizeof(tmp));
        mutate(tmp[k], canBoost);
        uint32_t mr = rnd() & 15;
        if (mr < P_M2 && k + 1 < DEPTH) mutate(tmp[k + 1], canBoost);
        else if (mr >= 16 - P_MC && k + 1 < DEPTH) {   // 相邻两步一左一右
            float dl = (frnd() - .5f) * 0.8f;
            tmp[k] = curG[k];
            tmp[k].a = max(-1.f, min(1.f, curG[k].a + dl));
            int j = k + 1 + rnd() % min(3, DEPTH - 1 - k);
            tmp[j].a = max(-1.f, min(1.f, curG[j].a - dl));
        }
        run(tmp, k, nxt);
        double sc = evalBuf(tmp, k, nxt);
        if (sc > curScore - temp * lg[rnd() & 255]) {
            curScore = sc; memcpy(curG, tmp, sizeof(tmp));
            memcpy(cur[k + 1], nxt[k + 1], sizeof(Pod) * MP * (DEPTH - k));
            if (sc > bestScore) { bestScore = sc; memcpy(best, tmp, sizeof(tmp)); }
        }
    }
    memcpy(plan[gid], best, sizeof(best));
}

static void shiftPlans() {
    for (int i = 0; i < MP; i++) {
        for (int d = 0; d + 1 < DEPTH; d++) plan[i][d] = plan[i][d + 1];
        if (plan[i][DEPTH - 1].f) plan[i][DEPTH - 1].f = 0;
    }
}

// ---- 对局状态 ----
static Pod G[MP];
static bool gone[MP];

// 返回自己这回合的动作。budget 毫秒；iters>0 时按固定次数（测试用）
static Gene think(double t0, double budget, int iters, bool firstTurn) {
    // 选出要推演的车
    ctx.n = 0;
    ctx.id[0] = 0; ctx.st[0] = G[0]; ctx.n = 1;
    multiMode = P > 2;
    vector<pair<double, int>> near;
    for (int i = 1; i < P; i++)
        if (!gone[i]) near.push_back({hypot(G[i].x - G[0].x, G[i].y - G[0].y), i});
    sort(near.begin(), near.end());
    for (auto& pr : near) {
        if (multiMode && (ctx.n >= 4 || (pr.first > 6000 && ctx.n >= 2))) break;
        ctx.id[ctx.n] = pr.second; ctx.st[ctx.n] = G[pr.second]; ctx.n++;
    }
    if (firstTurn) {
        for (int i = 0; i < MP; i++)
            for (int d = 0; d < DEPTH; d++) plan[i][d] = {0, 200, 0};
    }
    auto canBoost = [&](const Pod& p) {
        if (!p.boost || p.cd) return false;
        int k = (p.passed + 1) % N;
        double dx = CX[k] - p.x, dy = CY[k] - p.y, d = hypot(dx, dy);
        return d > 3500 && (dx * p.ux + dy * p.uy) / d > 0.93;
    };
    if (ctx.n > 1) {
        double share = P_SHARE;
        int m = ctx.n - 1;
        // 先粗算自己，让对手的推演有个参照
        optimize(0, t0 + budget * P_PRE, iters ? iters / 6 : 0, canBoost(G[0]));
        for (int j = 1; j < ctx.n; j++) {
            double dl = t0 + budget * (P_PRE + share * j / m);
            optimize(j, dl, iters ? iters / 4 / m : 0, canBoost(ctx.st[j]));
        }
    }
    optimize(0, t0 + budget, iters, canBoost(G[0]));
    return plan[0][0];
}

#ifndef NOMAIN
int main() {
    if (scanf("%d%d", &LAPS, &N) != 2) return 0;
    for (int i = 0; i < N; i++)
        if (scanf("%lf%lf", CX + i, CY + i) != 2) return 0;
    if (scanf("%d", &P) != 1) return 0;
    NEED = N * LAPS;
    buildLine();
    bool first = true;
    int prevNext[MP];
    Pod prev[MP];
    double ex = 0, ey = 0;  // 自己精确朝向
    int turn = 0;
    for (;;) {
        int in[MP][6];
        for (int i = 0; i < P; i++)
            for (int& v : in[i])
                if (scanf("%d", &v) != 1) return 0;
        double t0 = nowMs();
        for (int i = 0; i < P; i++) {
            Pod& p = G[i];
            if (in[i][5] < 0) { gone[i] = true; p.out = 1; continue; }
            if (first) {
                p = Pod{};
                p.boost = 1;
                prevNext[i] = in[i][5];
                stale[i] = 0;
            } else {
                if (in[i][5] != prevNext[i]) {
                    int adv = (in[i][5] - prevNext[i] + N) % N;
                    p.passed += adv; stale[i] = 0;
                    prevNext[i] = in[i][5];
                } else stale[i]++;
                if (i > 0) {
                    if (p.cd > 0) p.cd--;
                    // 由速度变化推断对手是否用过加速
                    double dvx = in[i][2] / 0.85 - prev[i].vx, dvy = in[i][3] / 0.85 - prev[i].vy;
                    bool nearAny = false;
                    for (int j = 0; j < P; j++)
                        if (j != i && !gone[j] && hypot(in[j][0] - in[i][0], in[j][1] - in[i][1]) < 1800) nearAny = true;
                    if (!nearAny && hypot(dvx, dvy) > 400) p.boost = 0;
                }
            }
            p.x = in[i][0]; p.y = in[i][1]; p.vx = in[i][2]; p.vy = in[i][3];
            p.fin = 0; p.early = 0; p.out = 0;
            if (in[i][4] >= 0) {
                double a = in[i][4] * PI / 180;
                p.ux = cos(a); p.uy = sin(a);
                if (i == 0 && ex * p.ux + ey * p.uy > cos(0.7 * PI / 180)) p.ux = ex, p.uy = ey;
            } else {
                int k = (p.passed + 1) % N;
                double dx = AX[k] - p.x, dy = AY[k] - p.y, d = hypot(dx, dy) + 1e-9;
                p.ux = dx / d; p.uy = dy / d;
            }
            prev[i] = p;
        }
        if (!first) shiftPlans();
        double budget = first ? 200 : P_BUDGET;
        Gene g = think(t0, budget, 0, first);
        Pod me = G[0];
        control(me, g);
        ex = me.ux; ey = me.uy;
        int tx = (int)llround(G[0].x + me.ux * 20000), ty = (int)llround(G[0].y + me.uy * 20000);
        const char* say = stale[0] > 60 ? "快到时限了" : "";
        if (g.f == 1) printf("%d %d SHIELD %s\n", tx, ty, say);
        else if (g.f == 2 && G[0].boost && !G[0].cd) printf("%d %d BOOST %s\n", tx, ty, say);
        else printf("%d %d %d %s\n", tx, ty, (int)llround(max(0.f, min(200.f, g.t))), say);
        fflush(stdout);
        // 记录自己的护盾和加速状态
        if (g.f == 1) G[0].cd = 3;
        else if (G[0].cd) G[0].cd--;
        else if (g.f == 2) G[0].boost = 0;
        first = false;
        turn++;
    }
}
#endif
