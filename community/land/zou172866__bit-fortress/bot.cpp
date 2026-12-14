// Original Territory (land) Bot - V10
// Key architecture:
//   - Bit-parallel 64-bit row flood fill (<1us/eval) for exact capture & opponent threat evaluation
//   - Capped renewal-reward cycle-rate objective with inside-transit penalty & monotonic endgame horizon
//   - 1/2/3/4-leg + asymmetric board-border corner-wrap candidate generator + in-territory anchor planning
//   - Full-board frontier march fallback (never trapped deep inside large territory)
//   - Dynamic landing-strip stranding guard (closes before enemy steals our return territory)
//   - Directionally diverse multi-leg hill-climbing & corner chamfering
//   - Exact cut-before-move attack & normalized melee kill-value solver + home landing-strip counter-steal
//   - Mode-specialized 1v1 duel & 4-player melee rank-aware weighting + border fortress geometry
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace std;
using u64 = uint64_t;
using Clock = chrono::steady_clock;

namespace {

constexpr int MAXW = 48;
constexpr int MAXC = MAXW * MAXW;
constexpr int INF = 1000000;

constexpr int DX[4] = {0, 0, -1, 1};
constexpr int DY[4] = {-1, 1, 0, 0};
constexpr char DC[4] = {'U', 'D', 'L', 'R'};

// Tunable hyperparameters
#ifndef P_C0_DUEL
#define P_C0_DUEL 18.0
#endif
#ifndef P_C0_MELEE
#define P_C0_MELEE 18.0
#endif
#ifndef P_KTL_DUEL
#define P_KTL_DUEL 0.80
#endif
#ifndef P_KTL_MELEE
#define P_KTL_MELEE 0.85
#endif
#ifndef P_MAX_TL_DUEL
#define P_MAX_TL_DUEL 18
#endif
#ifndef P_MAX_TL_MELEE
#define P_MAX_TL_MELEE 24
#endif
#ifndef P_EW_DUEL_BASE
#define P_EW_DUEL_BASE 2.10
#endif
#ifndef P_EW_DUEL_PHASE
#define P_EW_DUEL_PHASE 0.50
#endif
#ifndef P_EW_MELEE_BASE
#define P_EW_MELEE_BASE 1.70
#endif
#ifndef P_EW_MELEE_IMP
#define P_EW_MELEE_IMP 3.20
#endif
#ifndef P_FORT_MELEE
#define P_FORT_MELEE 0.32
#endif
#ifndef P_WALL_MELEE
#define P_WALL_MELEE 0.28
#endif
#ifndef P_FORT_DUEL
#define P_FORT_DUEL 0.08
#endif
#ifndef P_WALL_DUEL
#define P_WALL_DUEL 0.08
#endif
#ifndef P_ANCHOR_DUEL
#define P_ANCHOR_DUEL 16
#endif
#ifndef P_ANCHOR_MELEE
#define P_ANCHOR_MELEE 12
#endif
#ifndef P_ATK_BAR_DUEL
#define P_ATK_BAR_DUEL 1.25
#endif
#ifndef P_ATK_BAR_MELEE
#define P_ATK_BAR_MELEE 0.98
#endif
#ifndef P_SPAWN_GUARD_DUEL
#define P_SPAWN_GUARD_DUEL 1
#endif
#ifndef P_DEF_PRESSURE_MELEE
#define P_DEF_PRESSURE_MELEE 1
#endif
#ifndef P_USE_WRAP
#define P_USE_WRAP 1
#endif
#ifndef P_HOME_STRIP_W
#define P_HOME_STRIP_W 1.4
#endif
#ifndef P_APP_PEN_DUEL
#define P_APP_PEN_DUEL 0.80
#endif
#ifndef P_APP_PEN_MELEE
#define P_APP_PEN_MELEE 0.85
#endif
#ifndef P_THREAT_OUT
#define P_THREAT_OUT 14
#endif
#ifndef P_RAID_SLACK_DUEL
#define P_RAID_SLACK_DUEL 1
#endif
#ifndef P_RAID_SLACK_MELEE
#define P_RAID_SLACK_MELEE 2
#endif
#ifndef P_MELEE_KILL_SCALE
#define P_MELEE_KILL_SCALE 2.6
#endif
#ifndef P_FORT_END_TURN
#define P_FORT_END_TURN 55.0
#endif

inline int dirIndex(char c) {
    if (c == 'U') return 0;
    if (c == 'D') return 1;
    if (c == 'L') return 2;
    return 3;
}

struct Player {
    int x = 0, y = 0, dir = 0, tl = 0, area = 0, deaths = 0;
};

struct Leg {
    int8_t d;
    int8_t len;  // -1: straight until own; -2: greedy-safe home completion
};

struct Bot {
    int W = 40, H = 40, WH = 1600, MAX_TURNS = 600, N = 2, ME = 0, MOVE_MS = 50, INIT_MS = 2000;
    int spx[4]{}, spy[4]{}, spCell[4]{}, initDir[4]{};
    int prot[MAXC]{};
    int nb[MAXC][4]{};
    int spawnDist[4][MAXC]{};

    int turnNo = 0;
    Player pl[4]{};
    int own[MAXC]{}, trl[MAXC]{};
    int lastPos[4]{-1, -1, -1, -1};
    int stillCnt[4]{};
    bool outP[4]{};

    // Per-turn enemy fields
    int deE[4][MAXC]{};
    int deHead[4][MAXC]{};
    int deMin[MAXC]{};
    int Te[4]{};
    double eCapVal[4]{};
    double eStealMe[4]{};
    bool headDanger1[MAXC]{};
    bool headSwapDanger[4]{};

    // My fields
    int myDist[MAXC]{}, myPar[MAXC]{}, myPDir[MAXC]{}, myPathRisk[MAXC]{};
    int hd[MAXC]{};
    int threatTurn[MAXC]{};
    vector<int> myTrail;
    int minDeEx = INF;
    int trMinX = 0, trMaxX = 0, trMinY = 0, trMaxY = 0;

    // In-territory reachability (when tl == 0)
    int inDist[MAXC]{}, inPar[MAXC]{}, inPDir[MAXC]{}, inDir[MAXC]{};

    // Ray tables
    int nxtWall[MAXC][4]{};
    int nxtOwn[MAXC][4]{};
    int nxtTrl[MAXC][4]{};
    int rayMin[MAXC][4][MAXW + 1]{};

    // Bitboards & prefix sums
    u64 rFull = 0, rEdge = 0;
    u64 rFort[MAXW]{}, rWall[MAXW]{};
    u64 rOwnMe[MAXW]{}, rTrlMe[MAXW]{}, rNeu[MAXW]{};
    u64 rOpp[4][MAXW]{};
    u64 rHomeStrip[MAXW]{};  // landing strip of exposed enemies (tl >= 10)
    int minStripTe = INF;
    double wOpp[4]{};
    double oppImp[4]{};
    double curFortW = 0.0, curWallW = 0.0;
    int maxOtherArea = 0;
    double psum[MAXW + 1][MAXW + 1]{};

    // Plan continuity
    vector<int> curPlan;
    int planExpCell = -1;
    int prevDeaths = 0;
    int prevTl = 0;
    Clock::time_point t0;
    uint64_t rngState = 0x9e3779b97f4a7c15ULL;

    inline uint32_t rnd() {
        rngState ^= rngState << 13;
        rngState ^= rngState >> 7;
        rngState ^= rngState << 17;
        return static_cast<uint32_t>(rngState >> 16);
    }

    inline double elapsedMs() const {
        return chrono::duration<double, milli>(Clock::now() - t0).count();
    }

    inline bool inb(int x, int y) const { return x >= 0 && x < W && y >= 0 && y < H; }
    inline int cid(int x, int y) const { return y * W + x; }

    void initBoard() {
        WH = W * H;
        rFull = (W == 64) ? ~0ULL : ((1ULL << W) - 1);
        rEdge = 1ULL | (1ULL << (W - 1));
        for (int y = 0; y < H; y++) {
            u64 f = 0, w = 0;
            for (int x = 0; x < W; x++) {
                int de = min({x, W - 1 - x, y, H - 1 - y});
                if (de <= 5) f |= 1ULL << x;
                if (de <= 1) w |= 1ULL << x;
            }
            rFort[y] = f;
            rWall[y] = w;
        }
        for (int k = 0; k < WH; k++) {
            prot[k] = -1;
            int x = k % W, y = k / W;
            for (int d = 0; d < 4; d++) {
                int nx = x + DX[d], ny = y + DY[d];
                nb[k][d] = inb(nx, ny) ? cid(nx, ny) : -1;
            }
        }
        for (int i = 0; i < N; i++) {
            spCell[i] = cid(spx[i], spy[i]);
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    int x = spx[i] + dx, y = spy[i] + dy;
                    if (inb(x, y)) prot[cid(x, y)] = i;
                }
            }
        }
    }

    void precomputeSpawnDists() {
        static int q[MAXC];
        for (int p = 0; p < N; p++) {
            for (int k = 0; k < WH; k++) spawnDist[p][k] = INF;
            int s = spCell[p];
            spawnDist[p][s] = 0;
            int qh = 0, qt = 0;
            for (int d = 0; d < 4; d++) {
                if (d == (initDir[p] ^ 1)) continue;
                int v = nb[s][d];
                if (v >= 0 && spawnDist[p][v] == INF) {
                    spawnDist[p][v] = 1;
                    q[qt++] = v;
                }
            }
            while (qh < qt) {
                int u = q[qh++];
                int nd = spawnDist[p][u] + 1;
                for (int d = 0; d < 4; d++) {
                    int v = nb[u][d];
                    if (v >= 0 && spawnDist[p][v] == INF) {
                        spawnDist[p][v] = nd;
                        q[qt++] = v;
                    }
                }
            }
        }
    }

    static inline u64 hfill(u64 seed, u64 fr) {
        u64 g = seed, p = fr;
        g |= p & (g << 1); p &= p << 1;
        g |= p & (g << 2); p &= p << 2;
        g |= p & (g << 4); p &= p << 4;
        g |= p & (g << 8); p &= p << 8;
        g |= p & (g << 16); p &= p << 16;
        g |= p & (g << 32);
        return g;
    }

    static inline u64 hfillR(u64 seed, u64 fr) {
        u64 g = seed, p = fr;
        g |= p & (g >> 1); p &= p >> 1;
        g |= p & (g >> 2); p &= p >> 2;
        g |= p & (g >> 4); p &= p >> 4;
        g |= p & (g >> 8); p &= p >> 8;
        g |= p & (g >> 16); p &= p >> 16;
        g |= p & (g >> 32);
        return g;
    }

    void floodFromBorder(const u64* wall, u64* reach) const {
        reach[0] = ~wall[0] & rFull;
        reach[H - 1] = ~wall[H - 1] & rFull;
        for (int y = 1; y < H - 1; y++) {
            u64 fr = ~wall[y] & rFull;
            u64 sd = (fr & rEdge) | (fr & reach[y - 1]);
            reach[y] = sd ? (hfill(sd, fr) | hfillR(sd, fr)) : 0ULL;
        }
        bool changed = true;
        while (changed) {
            changed = false;
            for (int y = H - 2; y >= 1; y--) {
                u64 fr = ~wall[y] & rFull;
                u64 sd = reach[y] | (fr & (reach[y - 1] | reach[y + 1]));
                if (sd != reach[y]) {
                    u64 nr = hfill(sd, fr) | hfillR(sd, fr);
                    if (nr != reach[y]) {
                        reach[y] = nr;
                        changed = true;
                    }
                }
            }
            if (!changed) break;
            changed = false;
            for (int y = 1; y < H - 1; y++) {
                u64 fr = ~wall[y] & rFull;
                u64 sd = reach[y] | (fr & (reach[y - 1] | reach[y + 1]));
                if (sd != reach[y]) {
                    u64 nr = hfill(sd, fr) | hfillR(sd, fr);
                    if (nr != reach[y]) {
                        reach[y] = nr;
                        changed = true;
                    }
                }
            }
        }
    }

    void computeWeightsAndBitboards() {
        int remaining = MAX_TURNS - turnNo;
        double fortPhase = min(1.0, max(0.0, (remaining - P_FORT_END_TURN) / 220.0));
        int neuTotal = 0;
        for (int k = 0; k < WH; k++) if (own[k] == -1) neuTotal++;
        double filledFrac = 1.0 - (double)neuTotal / WH;

        maxOtherArea = 0;
        for (int p = 0; p < N; p++) if (p != ME) maxOtherArea = max(maxOtherArea, pl[p].area);

        if (N == 2) {
            int opp = 1 - ME;
            oppImp[opp] = 1.0;
            double phase = min(1.0, max(0.0, (remaining - 30.0) / 300.0));
            wOpp[opp] = P_EW_DUEL_BASE + P_EW_DUEL_PHASE * phase;
            curFortW = P_FORT_DUEL * fortPhase;
            curWallW = P_WALL_DUEL * fortPhase;
        } else {
            double sigma = max(40.0, remaining * 0.42);
            double sumImp = 0.0;
            int myA = pl[ME].area;
            for (int p = 0; p < N; p++) {
                if (p == ME) { oppImp[p] = 0.0; wOpp[p] = 0.0; continue; }
                double diff = abs(myA - pl[p].area) / sigma;
                double e = exp(-min(15.0, diff));
                double imp = 0.14 + 0.86 * (4.0 * e / ((1.0 + e) * (1.0 + e)));
                if (pl[p].area == maxOtherArea && maxOtherArea >= myA - 80) imp *= 1.35;
                if (outP[p]) imp *= 0.15;
                if (pl[p].area < myA - 160 && pl[p].area < maxOtherArea - 160) imp *= 0.45;
                oppImp[p] = imp;
                sumImp += imp;
            }
            if (sumImp < 1e-9) sumImp = 1.0;
            double fillBoost = 0.65 + 0.45 * min(1.0, max(0.0, (filledFrac - 0.35) / 0.55));
            for (int p = 0; p < N; p++) {
                if (p == ME) continue;
                oppImp[p] /= sumImp;
                wOpp[p] = P_EW_MELEE_BASE + (P_EW_MELEE_IMP * fillBoost) * oppImp[p];
            }
            curFortW = P_FORT_MELEE * fortPhase;
            curWallW = P_WALL_MELEE * fortPhase;
        }

        for (int y = 0; y <= H; y++) psum[y][0] = 0.0;
        for (int x = 0; x <= W; x++) psum[0][x] = 0.0;
        for (int y = 0; y < H; y++) {
            u64 om = 0, tm = 0, nu = 0;
            u64 op[4] = {0, 0, 0, 0};
            for (int x = 0; x < W; x++) {
                int k = y * W + x;
                int o = own[k];
                u64 bit = 1ULL << x;
                if (o == ME) om |= bit;
                if (trl[k] == ME) tm |= bit;
                double w = 0.0;
                if (o != ME && (prot[k] == -1 || prot[k] == ME)) {
                    if (o == -1) {
                        nu |= bit;
                        w = 1.0;
                    } else {
                        op[o] |= bit;
                        w = wOpp[o];
                    }
                    if (rFort[y] & bit) w += curFortW;
                    if (rWall[y] & bit) w += curWallW;
                }
                psum[y + 1][x + 1] = w + psum[y][x + 1] + psum[y + 1][x] - psum[y][x];
            }
            rOwnMe[y] = om;
            rTrlMe[y] = tm;
            rNeu[y] = nu;
            for (int p = 0; p < N; p++) rOpp[p][y] = op[p];
        }
    }

    inline double boxWeight(int x0, int y0, int x1, int y1) const {
        if (x0 > x1) swap(x0, x1);
        if (y0 > y1) swap(y0, y1);
        x0 = max(0, x0); y0 = max(0, y0);
        x1 = min(W - 1, x1); y1 = min(H - 1, y1);
        return psum[y1 + 1][x1 + 1] - psum[y0][x1 + 1] - psum[y1 + 1][x0] + psum[y0][x0];
    }

    void computeFields() {
        static int q2[2 * MAXC], dis2[2 * MAXC];
        static int q[MAXC], par[MAXC];

        for (int k = 0; k < WH; k++) {
            deMin[k] = INF;
            headDanger1[k] = false;
            threatTurn[k] = INF;
        }
        for (int y = 0; y < H; y++) rHomeStrip[y] = 0;
        minStripTe = INF;
        for (int d = 0; d < 4; d++) headSwapDanger[d] = false;

        int meCell = cid(pl[ME].x, pl[ME].y);

        for (int p = 0; p < N; p++) {
            Te[p] = 0;
            eCapVal[p] = 0.0;
            eStealMe[p] = 0.0;
            if (p == ME) continue;
            if (outP[p]) {
                for (int k = 0; k < WH; k++) { deE[p][k] = INF; deHead[p][k] = INF; }
                continue;
            }

            int start = cid(pl[p].x, pl[p].y);
            int initClear = (pl[p].tl == 0) ? 1 : 0;
            for (int i = 0; i < 2 * WH; i++) dis2[i] = INF;
            dis2[start + initClear * WH] = 0;
            int qh = 0, qt = 0;
            for (int d = 0; d < 4; d++) {
                if (d == (pl[p].dir ^ 1)) continue;
                int v = nb[start][d];
                if (v < 0) continue;
                if (!initClear && trl[v] == p) continue;
                int nc = (initClear || own[v] == p) ? 1 : 0;
                int u = v + nc * WH;
                if (dis2[u] > 1) { dis2[u] = 1; q2[qt++] = u; }
                headDanger1[v] = true;
                if (v == meCell) {
                    int dx = pl[p].x - pl[ME].x, dy = pl[p].y - pl[ME].y;
                    for (int md = 0; md < 4; md++)
                        if (DX[md] == dx && DY[md] == dy) headSwapDanger[md] = true;
                }
            }
            while (qh < qt) {
                int u = q2[qh++];
                int k = (u >= WH) ? (u - WH) : u;
                int cl = (u >= WH) ? 1 : 0;
                int nd = dis2[u] + 1;
                for (int d = 0; d < 4; d++) {
                    int v = nb[k][d];
                    if (v < 0) continue;
                    if (!cl && trl[v] == p) continue;
                    int nc = (cl || own[v] == p) ? 1 : 0;
                    int nv = v + nc * WH;
                    if (dis2[nv] > nd) { dis2[nv] = nd; q2[qt++] = nv; }
                }
            }
            for (int k = 0; k < WH; k++) {
                int d = min(dis2[k], dis2[k + WH]);
                deHead[p][k] = d;
                deE[p][k] = d;
            }

            if (N == 2 && P_SPAWN_GUARD_DUEL > 0 && pl[p].deaths >= 2 && pl[p].tl > 0) {
                for (int k = 0; k < WH; k++) {
                    if (spawnDist[p][k] <= 6) deE[p][k] = min(deE[p][k], 3 + spawnDist[p][k]);
                }
            }

            if (pl[p].tl > 0) {
                static int ed[MAXC];
                for (int k = 0; k < WH; k++) { ed[k] = INF; par[k] = -1; }
                ed[start] = 0;
                int bqh = 0, bqt = 0;
                for (int d = 0; d < 4; d++) {
                    if (d == (pl[p].dir ^ 1)) continue;
                    int v = nb[start][d];
                    if (v < 0 || trl[v] == p) continue;
                    ed[v] = 1; par[v] = start; q[bqt++] = v;
                }
                int goal = -1;
                while (bqh < bqt) {
                    int u = q[bqh++];
                    if (own[u] == p) { goal = u; break; }
                    for (int d = 0; d < 4; d++) {
                        int v = nb[u][d];
                        if (v < 0 || trl[v] == p || ed[v] != INF) continue;
                        ed[v] = ed[u] + 1; par[v] = u; q[bqt++] = v;
                    }
                }
                if (goal < 0) {
                    Te[p] = INF;
                    for (int k = 0; k < WH; k++) {
                        deE[p][k] = min(deE[p][k], 2 + spawnDist[p][k]);
                    }
                } else {
                    Te[p] = ed[goal];
                    // Mark enemy's active return landing strip (if enemy has substantial trail)
                    if (P_HOME_STRIP_W > 0.0 && pl[p].tl >= 12 && (N == 2 || oppImp[p] >= 0.25)) {
                        int gx = goal % W, gy = goal / W;
                        minStripTe = min(minStripTe, Te[p]);
                        for (int dy = -2; dy <= 2; dy++) {
                            for (int dx = -2; dx <= 2; dx++) {
                                int x = gx + dx, y = gy + dy;
                                if (!inb(x, y)) continue;
                                int k = y * W + x;
                                if (own[k] == p && prot[k] != p) rHomeStrip[y] |= 1ULL << x;
                            }
                        }
                    }

                    u64 eWall[MAXW]{}, eReach[MAXW]{};
                    for (int y = 0; y < H; y++) {
                        u64 w = 0;
                        int base = y * W;
                        for (int x = 0; x < W; x++) {
                            if (own[base + x] == p || trl[base + x] == p) w |= 1ULL << x;
                        }
                        eWall[y] = w;
                    }
                    for (int c = goal; c != start && c >= 0; c = par[c]) {
                        eWall[c / W] |= 1ULL << (c % W);
                    }
                    floodFromBorder(eWall, eReach);
                    double val = 0.0;
                    double stealMe = 0.0;
                    for (int y = 0; y < H; y++) {
                        u64 enc = (~eReach[y] & rFull);
                        int base = y * W;
                        u64 ownP = 0;
                        for (int x = 0; x < W; x++) if (own[base + x] == p) ownP |= 1ULL << x;
                        u64 cap = enc & ~ownP;
                        if (!cap) continue;
                        u64 capMe = cap & rOwnMe[y];
                        while (capMe) {
                            int x = countr_zero(capMe);
                            capMe &= capMe - 1;
                            int k = base + x;
                            if (prot[k] != ME) {
                                threatTurn[k] = min(threatTurn[k], Te[p]);
                                stealMe += 1.0;
                            }
                        }
                        int neuCnt = popcount(cap & rNeu[y]);
                        val += neuCnt * oppImp[p];
                        for (int q2id = 0; q2id < N; q2id++) {
                            if (q2id == ME || q2id == p) continue;
                            int oc = popcount(cap & rOpp[q2id][y]);
                            val += oc * max(0.0, oppImp[p] - oppImp[q2id]);
                        }
                    }
                    val += stealMe * (1.0 + oppImp[p]);
                    eStealMe[p] = stealMe;
                    eCapVal[p] = val;
                }
            }
        }

        if (N == 4) {
            for (int p = 0; p < N; p++) {
                if (p == ME || outP[p] || pl[p].tl == 0) continue;
                int minKill = INF;
                for (int o = 0; o < N; o++) {
                    if (o == ME || o == p || outP[o]) continue;
                    for (int k = 0; k < WH; k++) {
                        if (trl[k] == p && deHead[o][k] < minKill) minKill = deHead[o][k];
                    }
                }
                if (minKill <= Te[p] + 1 && minKill < 16) {
                    for (int k = 0; k < WH; k++) {
                        deE[p][k] = min(deE[p][k], minKill + spawnDist[p][k]);
                    }
                }
            }
        }

        for (int p = 0; p < N; p++) {
            if (p == ME || outP[p]) continue;
            for (int k = 0; k < WH; k++) deMin[k] = min(deMin[k], deE[p][k]);
        }

        myTrail.clear();
        minDeEx = INF;
        trMinX = pl[ME].x; trMaxX = pl[ME].x;
        trMinY = pl[ME].y; trMaxY = pl[ME].y;
        for (int k = 0; k < WH; k++) {
            if (trl[k] == ME) {
                myTrail.push_back(k);
                minDeEx = min(minDeEx, deMin[k]);
                int tx = k % W, ty = k / W;
                if (tx < trMinX) trMinX = tx;
                if (tx > trMaxX) trMaxX = tx;
                if (ty < trMinY) trMinY = ty;
                if (ty > trMaxY) trMaxY = ty;
            }
        }

        // BFS from my head avoiding own trail (tie-break by safest path risk)
        {
            for (int k = 0; k < WH; k++) { myDist[k] = INF; myPar[k] = -1; myPDir[k] = -1; myPathRisk[k] = -1; }
            myDist[meCell] = 0;
            myPathRisk[meCell] = minDeEx;
            int qh = 0, qt = 0;
            for (int d = 0; d < 4; d++) {
                if (d == (pl[ME].dir ^ 1)) continue;
                int v = nb[meCell][d];
                if (v < 0 || trl[v] == ME) continue;
                int r = min(minDeEx, (own[v] == ME) ? INF : deMin[v]);
                myDist[v] = 1; myPar[v] = meCell; myPDir[v] = d; myPathRisk[v] = r;
                q[qt++] = v;
            }
            while (qh < qt) {
                int u = q[qh++];
                int nd = myDist[u] + 1;
                for (int d = 0; d < 4; d++) {
                    int v = nb[u][d];
                    if (v < 0 || trl[v] == ME) continue;
                    int nr = min(myPathRisk[u], (own[v] == ME) ? INF : deMin[v]);
                    if (myDist[v] == INF) {
                        myDist[v] = nd; myPar[v] = u; myPDir[v] = d; myPathRisk[v] = nr;
                        q[qt++] = v;
                    } else if (myDist[v] == nd && nr > myPathRisk[v]) {
                        myPar[v] = u; myPDir[v] = d; myPathRisk[v] = nr;
                    }
                }
            }
        }

        // Distance to own territory avoiding own trail
        {
            int qh = 0, qt = 0;
            for (int k = 0; k < WH; k++) {
                if (own[k] == ME) { hd[k] = 0; q[qt++] = k; }
                else hd[k] = INF;
            }
            while (qh < qt) {
                int u = q[qh++];
                int nd = hd[u] + 1;
                for (int d = 0; d < 4; d++) {
                    int v = nb[u][d];
                    if (v < 0 || trl[v] == ME || hd[v] != INF) continue;
                    hd[v] = nd;
                    q[qt++] = v;
                }
            }
        }

        // Ray precomputation
        for (int k = 0; k < WH; k++) {
            int x = k % W, y = k / W;
            nxtWall[k][0] = y;
            nxtWall[k][1] = H - 1 - y;
            nxtWall[k][2] = x;
            nxtWall[k][3] = W - 1 - x;
            for (int d = 0; d < 4; d++) {
                int lim = nxtWall[k][d];
                int step = DX[d] + DY[d] * W;
                int no = INF, nt = INF, mn = INF;
                rayMin[k][d][0] = INF;
                int v = k;
                for (int l = 1; l <= lim; l++) {
                    v += step;
                    if (own[v] == ME && no == INF) no = l;
                    if (trl[v] == ME && nt == INF) nt = l;
                    if (own[v] != ME) mn = min(mn, deMin[v]);
                    rayMin[k][d][l] = mn;
                }
                nxtOwn[k][d] = no;
                nxtTrl[k][d] = nt;
            }
        }
    }

    inline double scoreLoop(double g, int L, int appLen, int remaining) const {
        if (g <= 0.0 || L <= 0 || L > remaining) return -1e18;
        if (remaining <= 16) {
            return g / (double)remaining - 0.0005 * L;
        }
        double C0 = (N == 2) ? P_C0_DUEL : P_C0_MELEE;
        double ktl = (N == 2) ? P_KTL_DUEL : P_KTL_MELEE;
        int capTl = (N == 2) ? P_MAX_TL_DUEL : P_MAX_TL_MELEE;
        double appPen = (N == 2) ? P_APP_PEN_DUEL : P_APP_PEN_MELEE;
        double tlBonus = ktl * min(pl[ME].tl, capTl);
        double baseDen = L + C0 + tlBonus + appPen * appLen;
        int left = remaining - L;
        double usableLeft = max(0.0, (double)left - 5.0);
        double endDen = ((double)remaining - usableLeft) + min(C0 + tlBonus, 0.48 * usableLeft) + appPen * appLen * 0.5;
        double denom = min(baseDen, endDen);
        return g / denom - 0.0002 * L;
    }

    inline double computeGainBitboard(const u64* reach, int L) const {
        double g = 0.0;
        bool useStrip = (P_HOME_STRIP_W > 0.0 && minStripTe < INF && L <= minStripTe + 4);
        for (int ry = 0; ry < H; ry++) {
            u64 cap = (~reach[ry] & rFull) & ~rOwnMe[ry];
            if (!cap) continue;
            u64 capValid = cap & rNeu[ry];
            g += popcount(capValid);
            u64 anyTake = capValid;
            for (int p = 0; p < N; p++) {
                if (p == ME) continue;
                u64 cp = cap & rOpp[p][ry];
                if (cp) {
                    g += wOpp[p] * popcount(cp);
                    anyTake |= cp;
                }
            }
            if (curFortW > 0.0 && anyTake) {
                g += curFortW * popcount(anyTake & rFort[ry]);
                if (curWallW > 0.0) g += curWallW * popcount(anyTake & rWall[ry]);
            }
            if (useStrip && rHomeStrip[ry]) {
                u64 hs = cap & rHomeStrip[ry];
                if (hs) g += P_HOME_STRIP_W * popcount(hs);
            }
        }
        return g;
    }

    struct EvalRes {
        bool ok = false;
        bool closed = false;
        int L = 0;
        int appLen = 0;
        int margin = -INF;
        int minDeCell = -1;
        int firstDir = -1;
        double gain = 0.0;
        double killBonus = 0.0;
        double score = -1e18;
        int nPath = 0;
        int8_t path[260]{};
    };

    int visStamp[MAXC]{};
    int stampCtr = 1;

    bool evalFull(const int8_t* appDirs, int appLen, const Leg* legs, int nl,
                  EvalRes& res, bool requireStrictSafe) {
        res.ok = false;
        res.closed = false;
        res.L = 0;
        res.appLen = appLen;
        res.margin = INF;
        res.minDeCell = -1;
        res.killBonus = 0.0;
        res.nPath = 0;

        int x = pl[ME].x, y = pl[ME].y;
        int curD = pl[ME].dir;
        bool hasTrail = pl[ME].tl > 0;
        int remaining = MAX_TURNS - turnNo;

        stampCtr++;
        int tcells[260];
        int nt = 0;
        int minDe = hasTrail ? minDeEx : INF;
        int minCell = -1;
        int closeCell = -1;
        bool cutEnemy[4] = {false, false, false, false};

        for (int i = 0; i < appLen; i++) {
            int d = appDirs[i];
            if (d == (curD ^ 1)) return false;
            x += DX[d]; y += DY[d];
            if (!inb(x, y)) return false;
            int k = y * W + x;
            if (trl[k] == ME || visStamp[k] == stampCtr) return false;
            if (res.nPath == 0 && (headDanger1[k] || headSwapDanger[d])) return false;
            if (res.nPath >= 256) return false;
            res.path[res.nPath++] = (int8_t)d;
            curD = d;
            if (own[k] != ME) return false;
        }

        for (int li = 0; li < nl; li++) {
            int d = legs[li].d;
            int len = legs[li].len;
            if (len == -2) {
                int k = y * W + x;
                int guard = 0;
                while (guard++ < 60) {
                    int bd = -1, bhd = INF, bde = -1;
                    for (int nd = 0; nd < 4; nd++) {
                        if (nd == (curD ^ 1)) continue;
                        int v = nb[k][nd];
                        if (v < 0 || trl[v] == ME || visStamp[v] == stampCtr) continue;
                        if (res.nPath == 0 && (headDanger1[v] || headSwapDanger[nd])) continue;
                        int h = hd[v];
                        if (h >= INF) continue;
                        if (h < bhd || (h == bhd && deMin[v] > bde)) {
                            bhd = h; bde = deMin[v]; bd = nd;
                        }
                    }
                    if (bd < 0) return false;
                    k = nb[k][bd];
                    x = k % W; y = k / W;
                    if (res.nPath >= 256) return false;
                    res.path[res.nPath++] = (int8_t)bd;
                    curD = bd;
                    if (trl[k] >= 0 && trl[k] != ME && !cutEnemy[trl[k]]) {
                        int e = trl[k];
                        if (res.nPath <= Te[e]) {
                            cutEnemy[e] = true;
                            int distSpawn = abs(pl[e].x - spx[e]) + abs(pl[e].y - spy[e]);
                            double mScale = (N == 2) ? 1.0 : P_MELEE_KILL_SCALE;
                            res.killBonus += (eCapVal[e] + (10.0 + 1.0 * distSpawn) * oppImp[e]) * mScale;
                        }
                    }
                    if (own[k] == ME) {
                        if (hasTrail) {
                            closeCell = k; res.closed = true; res.L = res.nPath;
                            goto done_walk;
                        }
                    } else {
                        visStamp[k] = stampCtr;
                        tcells[nt++] = k;
                        hasTrail = true;
                        if (deMin[k] < minDe) { minDe = deMin[k]; minCell = k; }
                    }
                }
                return false;
            }

            int lim = (len < 0) ? 48 : len;
            for (int step = 0; step < lim; step++) {
                if (d == (curD ^ 1)) return false;
                x += DX[d]; y += DY[d];
                if (!inb(x, y)) return false;
                int k = y * W + x;
                if (trl[k] == ME || visStamp[k] == stampCtr) return false;
                if (res.nPath == 0) {
                    bool safeKillHead = (trl[k] >= 0 && trl[k] != ME && !headSwapDanger[d] && !headDanger1[k]);
                    if (!safeKillHead && (headDanger1[k] || headSwapDanger[d])) return false;
                }
                if (res.nPath >= 256) return false;
                res.path[res.nPath++] = (int8_t)d;
                curD = d;

                if (trl[k] >= 0 && trl[k] != ME && !cutEnemy[trl[k]]) {
                    int e = trl[k];
                    if (res.nPath <= Te[e]) {
                        cutEnemy[e] = true;
                        int distSpawn = abs(pl[e].x - spx[e]) + abs(pl[e].y - spy[e]);
                        double mScale = (N == 2) ? 1.0 : P_MELEE_KILL_SCALE;
                        res.killBonus += (eCapVal[e] + (10.0 + 1.0 * distSpawn) * oppImp[e]) * mScale;
                    }
                }

                if (own[k] == ME) {
                    if (hasTrail) {
                        closeCell = k;
                        res.closed = true;
                        res.L = res.nPath;
                        goto done_walk;
                    }
                } else {
                    visStamp[k] = stampCtr;
                    tcells[nt++] = k;
                    hasTrail = true;
                    if (deMin[k] < minDe) {
                        minDe = deMin[k];
                        minCell = k;
                    }
                }
            }
        }
    done_walk:
        if (!res.closed || res.L > remaining) return false;

        int threatLim = (pl[ME].tl > 0) ? P_THREAT_OUT : 5;
        if (requireStrictSafe && threatTurn[closeCell] <= threatLim && threatTurn[closeCell] <= res.L) return false;
        if (res.L <= 6 && deMin[closeCell] < minDe) {
            minDe = deMin[closeCell];
            minCell = closeCell;
        }

        res.margin = minDe - res.L;
        res.minDeCell = minCell;
        if (requireStrictSafe && res.margin < 1) return false;

        u64 wall[MAXW]{}, reach[MAXW]{};
        for (int ry = 0; ry < H; ry++) wall[ry] = rOwnMe[ry] | rTrlMe[ry];
        for (int i = 0; i < nt; i++) {
            int k = tcells[i];
            wall[k / W] |= 1ULL << (k % W);
        }
        floodFromBorder(wall, reach);

        double g = computeGainBitboard(reach, res.L);
        res.gain = g;
        res.firstDir = res.path[0];
        res.score = scoreLoop(g + res.killBonus, res.L, res.appLen, remaining);
        res.ok = true;
        return true;
    }

    bool evalDirSeq(const vector<int>& dirs, EvalRes& res, bool requireStrictSafe) {
        if (dirs.empty() || dirs.size() > 250) return false;
        res.ok = false;
        res.closed = false;
        res.L = 0;
        res.appLen = 0;
        res.margin = INF;
        res.minDeCell = -1;
        res.killBonus = 0.0;
        res.nPath = 0;

        int x = pl[ME].x, y = pl[ME].y, curD = pl[ME].dir;
        bool hasTrail = pl[ME].tl > 0;
        int remaining = MAX_TURNS - turnNo;

        stampCtr++;
        int tcells[260], nt = 0;
        int minDe = hasTrail ? minDeEx : INF;
        int minCell = -1;
        int closeCell = -1;
        bool cutEnemy[4] = {false, false, false, false};

        for (int d : dirs) {
            if (d == (curD ^ 1)) return false;
            x += DX[d]; y += DY[d];
            if (!inb(x, y)) return false;
            int k = y * W + x;
            if (trl[k] == ME || visStamp[k] == stampCtr) return false;
            if (res.nPath == 0) {
                bool safeKillHead = (trl[k] >= 0 && trl[k] != ME && !headSwapDanger[d] && !headDanger1[k]);
                if (!safeKillHead && (headDanger1[k] || headSwapDanger[d])) {
                    if (requireStrictSafe) return false;
                }
            }
            if (res.nPath >= 256) return false;
            res.path[res.nPath++] = (int8_t)d;
            curD = d;
            if (trl[k] >= 0 && trl[k] != ME && !cutEnemy[trl[k]]) {
                int e = trl[k];
                if (res.nPath <= Te[e]) {
                    cutEnemy[e] = true;
                    int distSpawn = abs(pl[e].x - spx[e]) + abs(pl[e].y - spy[e]);
                    double mScale = (N == 2) ? 1.0 : P_MELEE_KILL_SCALE;
                    res.killBonus += (eCapVal[e] + (10.0 + 1.0 * distSpawn) * oppImp[e]) * mScale;
                }
            }
            if (own[k] == ME) {
                if (hasTrail) {
                    closeCell = k;
                    res.closed = true;
                    res.L = res.nPath;
                    break;
                } else {
                    res.appLen = res.nPath;
                }
            } else {
                visStamp[k] = stampCtr;
                tcells[nt++] = k;
                hasTrail = true;
                if (deMin[k] < minDe) { minDe = deMin[k]; minCell = k; }
            }
        }
        if (!res.closed || res.L > remaining) return false;
        int threatLim = (pl[ME].tl > 0) ? P_THREAT_OUT : 5;
        if (requireStrictSafe && threatTurn[closeCell] <= threatLim && threatTurn[closeCell] <= res.L) return false;
        if (res.L <= 6 && deMin[closeCell] < minDe) { minDe = deMin[closeCell]; minCell = closeCell; }

        res.margin = minDe - res.L;
        res.minDeCell = minCell;
        if (requireStrictSafe && res.margin < 1) return false;

        u64 wall[MAXW]{}, reach[MAXW]{};
        for (int ry = 0; ry < H; ry++) wall[ry] = rOwnMe[ry] | rTrlMe[ry];
        for (int i = 0; i < nt; i++) {
            int k = tcells[i];
            wall[k / W] |= 1ULL << (k % W);
        }
        floodFromBorder(wall, reach);
        double g = computeGainBitboard(reach, res.L);
        res.gain = g;
        res.firstDir = res.path[0];
        res.score = scoreLoop(g + res.killBonus, res.L, res.appLen, remaining);
        res.ok = true;
        return true;
    }

    vector<int> safestReturnPath(const vector<int>& prefix, bool avoidThreatened) {
        static int blk[MAXC], dis[MAXC], par[MAXC], pdir[MAXC], q[MAXC], bestRisk[MAXC];
        for (int k = 0; k < WH; k++) blk[k] = (trl[k] == ME) ? 1 : 0;
        int k = cid(pl[ME].x, pl[ME].y), curD = pl[ME].dir;
        bool out = pl[ME].tl > 0;
        int prefLen = (int)prefix.size();
        for (int d : prefix) {
            if (d == (curD ^ 1)) return {};
            int v = nb[k][d];
            if (v < 0 || blk[v]) return {};
            k = v; curD = d;
            if (own[k] == ME && out) return prefix;
            if (own[k] != ME) { blk[k] = 1; out = true; }
        }
        if (!out) return {};
        for (int u = 0; u < WH; u++) { dis[u] = INF; bestRisk[u] = -1; }
        dis[k] = 0; bestRisk[k] = INF;
        int qh = 0, qt = 0;
        for (int d = 0; d < 4; d++) {
            if (d == (curD ^ 1)) continue;
            int v = nb[k][d];
            if (v < 0 || blk[v]) continue;
            if (prefix.empty() && (headDanger1[v] || headSwapDanger[d])) continue;
            dis[v] = 1; par[v] = k; pdir[v] = d;
            bestRisk[v] = deMin[v];
            q[qt++] = v;
        }
        int bestGoal = -1, bestGoalD = INF, bestGoalR = -1;
        while (qh < qt) {
            int u = q[qh++];
            if (dis[u] > bestGoalD) break;
            if (own[u] == ME && (!avoidThreatened || threatTurn[u] > P_THREAT_OUT || threatTurn[u] > prefLen + dis[u])) {
                int rClose = min(bestRisk[u], deMin[u]);
                if (dis[u] < bestGoalD || (dis[u] == bestGoalD && rClose > bestGoalR)) {
                    bestGoal = u; bestGoalD = dis[u]; bestGoalR = rClose;
                }
                continue;
            }
            int nd = dis[u] + 1;
            if (nd > bestGoalD) continue;
            for (int d = 0; d < 4; d++) {
                int v = nb[u][d];
                if (v < 0 || blk[v]) continue;
                int nr = min(bestRisk[u], deMin[v]);
                if (dis[v] == INF) {
                    dis[v] = nd; par[v] = u; pdir[v] = d; bestRisk[v] = nr;
                    q[qt++] = v;
                } else if (dis[v] == nd && nr > bestRisk[v]) {
                    par[v] = u; pdir[v] = d; bestRisk[v] = nr;
                }
            }
        }
        if (bestGoal < 0) return {};
        vector<int> tail;
        for (int u = bestGoal; u != k; u = par[u]) tail.push_back(pdir[u]);
        reverse(tail.begin(), tail.end());
        vector<int> full = prefix;
        full.insert(full.end(), tail.begin(), tail.end());
        return full;
    }

    void addContourReturns(vector<vector<int>>& outPaths) {
        if (pl[ME].tl == 0) return;
        static int dis[MAXC], q[MAXC], val[MAXC], follow[MAXC];
        int qh = 0, qt = 0;
        for (int k = 0; k < WH; k++) {
            if (own[k] == ME && trl[k] != ME && threatTurn[k] > P_THREAT_OUT) { dis[k] = 0; q[qt++] = k; }
            else dis[k] = INF;
        }
        if (qt == 0) {
            for (int k = 0; k < WH; k++) {
                if (own[k] == ME && trl[k] != ME) { dis[k] = 0; q[qt++] = k; }
            }
        }
        while (qh < qt) {
            int u = q[qh++];
            int nd = dis[u] + 1;
            for (int d = 0; d < 4; d++) {
                int v = nb[u][d];
                if (v >= 0 && trl[v] != ME && dis[v] == INF) { dis[v] = nd; q[qt++] = v; }
            }
        }
        int start = cid(pl[ME].x, pl[ME].y);
        int minD = INF;
        for (int d = 0; d < 4; d++) {
            if (d == (pl[ME].dir ^ 1)) continue;
            int v = nb[start][d];
            if (v < 0 || trl[v] == ME || headDanger1[v] || headSwapDanger[d]) continue;
            if (dis[v] + 1 < minD) minD = dis[v] + 1;
        }
        if (minD >= INF) return;
        int ax = spx[ME], ay = spy[ME];
        auto cross = [&](int u, int v) { return (u % W - ax) * (v / W - ay) - (v % W - ax) * (u / W - ay); };
        for (int sign : {-1, 1}) {
            for (int k = 0; k < WH; k++) val[k] = -INF;
            for (int i = 0; i < qt; i++) {
                int u = q[i];
                if (dis[u] == 0) { val[u] = 0; continue; }
                for (int d = 0; d < 4; d++) {
                    int v = nb[u][d];
                    if (v >= 0 && dis[v] + 1 == dis[u]) {
                        int z = val[v] + sign * cross(u, v);
                        if (z > val[u]) { val[u] = z; follow[u] = d; }
                    }
                }
            }
            int bestD = -1, bestZ = -INF;
            for (int d = 0; d < 4; d++) {
                if (d == (pl[ME].dir ^ 1)) continue;
                int v = nb[start][d];
                if (v < 0 || trl[v] == ME || headDanger1[v] || headSwapDanger[d]) continue;
                if (dis[v] + 1 == minD) {
                    int z = val[v] + sign * cross(start, v);
                    if (z > bestZ) { bestZ = z; bestD = d; }
                }
            }
            if (bestD < 0) continue;
            vector<int> p; p.push_back(bestD);
            int u = nb[start][bestD];
            int guard = 0;
            while (dis[u] > 0 && guard++ < 150) {
                int d = follow[u];
                p.push_back(d);
                u = nb[u][d];
            }
            outPaths.push_back(move(p));
        }
    }

    struct AttackRes {
        bool ok = false;
        int firstDir = -1;
        double rate = -1e18;
        int killSteps = INF;
        vector<int> path;
    };

    AttackRes evaluateAttacks(int remaining) {
        AttackRes best;
        int meCell = cid(pl[ME].x, pl[ME].y);
        bool insideNow = (pl[ME].tl == 0);

        for (int e = 0; e < N; e++) {
            if (e == ME || outP[e] || pl[e].tl == 0) continue;
            if (Te[e] > remaining) continue;

            bool weakling = (N == 4 && eStealMe[e] < 10.0 && pl[e].tl < 22 && eCapVal[e] < 30.0 &&
                             pl[e].area + 130 < pl[ME].area &&
                             pl[e].area + 130 < maxOtherArea);

            pair<int, int> targets[8];
            int nt = 0;
            int extraSlack = 0;
            if (insideNow && eStealMe[e] >= 35.0) extraSlack = (N == 2) ? P_RAID_SLACK_DUEL : 2;
            if (N == 4 && P_DEF_PRESSURE_MELEE && insideNow && eStealMe[e] >= 65.0) extraSlack = P_RAID_SLACK_MELEE;

            for (int k = 0; k < WH; k++) {
                if (trl[k] != e) continue;
                int dm = myDist[k];
                if (dm == INF || dm > remaining || dm > Te[e] + extraSlack) continue;
                if (weakling && dm > 1) continue;
                if (nt < 8) {
                    targets[nt++] = {dm, k};
                    int j = nt - 1;
                    while (j > 0 && targets[j].first < targets[j - 1].first) {
                        swap(targets[j], targets[j - 1]); j--;
                    }
                } else if (dm < targets[7].first) {
                    targets[7] = {dm, k};
                    int j = 7;
                    while (j > 0 && targets[j].first < targets[j - 1].first) {
                        swap(targets[j], targets[j - 1]); j--;
                    }
                }
            }

            for (int ti = 0; ti < nt; ti++) {
                int bd = targets[ti].first;
                int tk = targets[ti].second;
                vector<int> atkDirs;
                for (int c = tk; c != meCell; c = myPar[c]) atkDirs.push_back(myPDir[c]);
                reverse(atkDirs.begin(), atkDirs.end());
                if (atkDirs.empty()) continue;

                int fDir = atkDirs[0];
                int fCell = nb[meCell][fDir];
                if (headSwapDanger[fDir]) continue;
                if (bd > Te[e] && own[fCell] != ME) continue;

                bool otherHeadOn = false;
                for (int o = 0; o < N; o++) {
                    if (o == ME || o == e || outP[o]) continue;
                    if (deHead[o][fCell] <= 1) { otherHeadOn = true; break; }
                }
                if (otherHeadOn) continue;
                if (bd > 1 && trl[fCell] != e && deHead[e][fCell] <= 1) continue;

                bool hasTrailAtKill = (pl[ME].tl > 0);
                int cur = meCell;
                bool touchedOwnAfterTrail = false;
                vector<int> atkTrailCells;
                for (int i = 0; i < (int)atkDirs.size(); i++) {
                    cur = nb[cur][atkDirs[i]];
                    if (own[cur] == ME) {
                        if (hasTrailAtKill) {
                            hasTrailAtKill = false;
                            atkTrailCells.clear();
                            touchedOwnAfterTrail = true;
                        }
                    } else {
                        hasTrailAtKill = true;
                        atkTrailCells.push_back(cur);
                    }
                }
                if (weakling && hasTrailAtKill) continue;

                vector<int> fullPath = atkDirs;
                int retLen = 0;
                int closeCell = -1;
                if (hasTrailAtKill) {
                    vector<int> fp = safestReturnPath(atkDirs, false);
                    if (fp.empty()) continue;
                    retLen = (int)fp.size() - bd;
                    fullPath = move(fp);
                    int rc = meCell;
                    for (int d : fullPath) rc = nb[rc][d];
                    closeCell = rc;
                }
                int Ttot = bd + retLen;
                if (Ttot > remaining) continue;

                bool safe = true;
                auto checkCell = [&](int c, bool afterKillOnly) -> bool {
                    if (!afterKillOnly && deHead[e][c] <= bd) return false;
                    if (hasTrailAtKill && (bd + spawnDist[e][c] <= Ttot)) return false;
                    for (int o = 0; o < N; o++) {
                        if (o == ME || o == e || outP[o]) continue;
                        if (deE[o][c] <= Ttot) return false;
                    }
                    return true;
                };

                if (!touchedOwnAfterTrail && pl[ME].tl > 0) {
                    for (int k : myTrail) {
                        if (!checkCell(k, false)) { safe = false; break; }
                    }
                }
                if (safe) {
                    for (int c : atkTrailCells) {
                        bool isKillCell = (c == tk);
                        if (!checkCell(c, isKillCell)) { safe = false; break; }
                    }
                }
                if (safe && retLen > 0) {
                    int rc = tk;
                    for (int i = bd; i < (int)fullPath.size(); i++) {
                        rc = nb[rc][fullPath[i]];
                        if (own[rc] == ME) break;
                        if (!checkCell(rc, true)) { safe = false; break; }
                    }
                    if (safe && closeCell >= 0 && Ttot <= 6) {
                        if (!checkCell(closeCell, true)) safe = false;
                    }
                }
                if (!safe) continue;

                double ownLoopGain = 0.0;
                if (hasTrailAtKill || touchedOwnAfterTrail) {
                    EvalRes er;
                    if (evalDirSeq(fullPath, er, false)) ownLoopGain = er.gain;
                }

                double prob = (bd <= Te[e]) ? 1.0 : (bd == Te[e] + 1 ? 0.50 : max(0.18, 0.42 - 0.06 * (bd - Te[e] - 1)));
                int distSpawn = abs(pl[e].x - spx[e]) + abs(pl[e].y - spy[e]);
                double mScale = (N == 2) ? 1.0 : P_MELEE_KILL_SCALE;
                double deniedVal = eCapVal[e] * mScale;
                double impScale = (N == 2) ? 1.0 : (oppImp[e] * 2.4);
                double trailFloor = (10.0 + 1.8 * pl[e].tl + 0.8 * distSpawn) * impScale;
                double killVal = prob * (max(deniedVal, trailFloor) + 0.30 * min(deniedVal, trailFloor));
                if (eStealMe[e] >= 12.0) killVal += prob * eStealMe[e] * 0.90;

                double killDenom = bd + 3.0 + 0.55 * retLen;
                double rate = (killVal + ownLoopGain * 0.65) / killDenom;
                if (bd == 1 && !hasTrailAtKill && !weakling) rate *= 1.45;

                if (rate > best.rate) {
                    best.ok = true;
                    best.firstDir = fDir;
                    best.rate = rate;
                    best.killSteps = bd;
                    best.path = fullPath;
                }
            }
        }
        return best;
    }

    struct FastCand {
        double est;
        int16_t anchor;
        int8_t nl;
        Leg legs[4];
    };

    struct AnchorExit {
        int cell;
        int outDir;
        int appLen;
        double potential;
    };

    void computeInTerritoryAnchors(vector<AnchorExit>& anchors) {
        anchors.clear();
        int maxApp = (N == 2) ? P_ANCHOR_DUEL : P_ANCHOR_MELEE;
        if (maxApp <= 0) return;

        static int q[MAXC];
        int meCell = cid(pl[ME].x, pl[ME].y);
        for (int k = 0; k < WH; k++) {
            inDist[k] = INF;
            inPar[k] = -1;
            inPDir[k] = -1;
            inDir[k] = -1;
        }
        inDist[meCell] = 0;
        inDir[meCell] = pl[ME].dir;
        int qh = 0, qt = 0;
        q[qt++] = meCell;

        while (qh < qt) {
            int u = q[qh++];
            int nd = inDist[u] + 1;
            if (nd > maxApp) continue;
            for (int d = 0; d < 4; d++) {
                if (d == (inDir[u] ^ 1)) continue;
                int v = nb[u][d];
                if (v < 0 || own[v] != ME || trl[v] == ME || inDist[v] != INF) continue;
                if (u == meCell && (headDanger1[v] || headSwapDanger[d])) continue;
                inDist[v] = nd;
                inPar[v] = u;
                inPDir[v] = d;
                inDir[v] = d;
                q[qt++] = v;
            }
        }

        vector<AnchorExit> raw;
        raw.reserve(320);
        for (int qi = 0; qi < qt; qi++) {
            int k = q[qi];
            if (inDist[k] == 0) continue;
            int kx = k % W, ky = k / W;
            for (int d = 0; d < 4; d++) {
                if (d == (inDir[k] ^ 1)) continue;
                int v = nb[k][d];
                if (v < 0 || own[v] == ME || trl[v] == ME) continue;
                int safeReach = min(16, nxtWall[k][d]);
                int x1 = max(0, min(W - 1, kx + DX[d] * safeReach + (d < 2 ? 7 : 0)));
                int x0 = max(0, min(W - 1, kx + DX[d] * 1 - (d < 2 ? 7 : 0)));
                int y1 = max(0, min(H - 1, ky + DY[d] * safeReach + (d >= 2 ? 7 : 0)));
                int y0 = max(0, min(H - 1, ky + DY[d] * 1 - (d >= 2 ? 7 : 0)));
                double pot = boxWeight(x0, y0, x1, y1);
                double safeF = max(0.05, min(1.0, (deMin[v] - inDist[k]) / 16.0));
                double sc = pot * safeF / (inDist[k] + 10.0);
                raw.push_back({k, d, inDist[k], sc});
            }
        }
        sort(raw.begin(), raw.end(), [](const AnchorExit& a, const AnchorExit& b) {
            return a.potential > b.potential;
        });

        int used[17][17][4]{};
        size_t limAnc = (N == 2) ? 36 : 20;
        for (const auto& a : raw) {
            int bx = (a.cell % W) / 3, by = (a.cell / W) / 3;
            if (a.appLen <= 2 || used[by][bx][a.outDir] == 0) {
                used[by][bx][a.outDir]++;
                anchors.push_back(a);
                if (anchors.size() >= limAnc) break;
            }
        }
    }

    int reconstructApproach(int anchor, int8_t* outDirs) const {
        int meCell = cid(pl[ME].x, pl[ME].y);
        int n = 0;
        for (int c = anchor; c != meCell; c = inPar[c]) {
            outDirs[n++] = (int8_t)inPDir[c];
            if (n >= 64) return -1;
        }
        reverse(outDirs, outDirs + n);
        return n;
    }

    int stayInsideMove() {
        const Player& me = pl[ME];
        int meCell = cid(me.x, me.y);

        // Full-board inside-territory BFS to march straight to the richest safe frontier
        // (prevents ever getting trapped deep inside a large territory beyond maxApp!)
        if (me.tl == 0 && own[meCell] == ME) {
            static int fDist[MAXC], fFirst[MAXC], fDir[MAXC], fq[MAXC];
            for (int k = 0; k < WH; k++) { fDist[k] = INF; fFirst[k] = -1; fDir[k] = -1; }
            fDist[meCell] = 0;
            fDir[meCell] = me.dir;
            int qh = 0, qt = 0;
            for (int d = 0; d < 4; d++) {
                if (d == (me.dir ^ 1)) continue;
                int v = nb[meCell][d];
                if (v < 0 || own[v] != ME || trl[v] == ME) continue;
                if (headDanger1[v] || headSwapDanger[d]) continue;
                fDist[v] = 1; fFirst[v] = d; fDir[v] = d;
                fq[qt++] = v;
            }
            while (qh < qt) {
                int u = fq[qh++];
                int nd = fDist[u] + 1;
                for (int d = 0; d < 4; d++) {
                    if (d == (fDir[u] ^ 1)) continue;
                    int v = nb[u][d];
                    if (v < 0 || own[v] != ME || trl[v] == ME || fDist[v] != INF) continue;
                    fDist[v] = nd; fFirst[v] = fFirst[u]; fDir[v] = d;
                    fq[qt++] = v;
                }
            }
            int bestFirstD = -1;
            double bestFrontSc = -1e18;
            for (int qi = 0; qi < qt; qi++) {
                int k = fq[qi];
                int kx = k % W, ky = k / W;
                for (int d = 0; d < 4; d++) {
                    if (d == (fDir[k] ^ 1)) continue;
                    int v = nb[k][d];
                    if (v < 0 || own[v] == ME || trl[v] == ME) continue;
                    int safeReach = min(14, nxtWall[k][d]);
                    int x1 = max(0, min(W - 1, kx + DX[d] * safeReach + (d < 2 ? 6 : 0)));
                    int x0 = max(0, min(W - 1, kx + DX[d] * 1 - (d < 2 ? 6 : 0)));
                    int y1 = max(0, min(H - 1, ky + DY[d] * safeReach + (d >= 2 ? 6 : 0)));
                    int y0 = max(0, min(H - 1, ky + DY[d] * 1 - (d >= 2 ? 6 : 0)));
                    double pot = boxWeight(x0, y0, x1, y1) + 15.0;
                    double safeF = max(0.15, min(1.0, (deMin[v] - 2) / 14.0));
                    double sc = pot * safeF / (fDist[k] + 6.0);
                    if (sc > bestFrontSc) {
                        bestFrontSc = sc;
                        bestFirstD = fFirst[k];
                    }
                }
            }
            if (bestFirstD >= 0) return bestFirstD;
        }

        int bestD = -1;
        double bestSc = -1e18;
        for (int d = 0; d < 4; d++) {
            if (d == (me.dir ^ 1)) continue;
            int v = nb[meCell][d];
            if (v < 0 || trl[v] == ME) continue;
            double sc = 0.0;
            if (headDanger1[v] || headSwapDanger[d]) sc -= 10000.0;
            if (own[v] == ME) {
                sc += 500.0;
                int ownNb = 0;
                for (int nd = 0; nd < 4; nd++) {
                    if (nd == (d ^ 1)) continue;
                    int w = nb[v][nd];
                    if (w >= 0 && own[w] == ME) ownNb++;
                }
                sc += ownNb * 25.0;
                sc += min(deMin[v], 40) * 3.0;
            } else {
                sc += min(deMin[v], 40) * 1.0 - hd[v] * 10.0;
            }
            if (sc > bestSc) { bestSc = sc; bestD = d; }
        }
        return bestD >= 0 ? bestD : me.dir;
    }

    int decide() {
        t0 = Clock::now();
        const Player& me = pl[ME];
        int meCell = cid(me.x, me.y);
        int remaining = MAX_TURNS - turnNo;
        double anchorBudget = (turnNo == 0) ? 120.0 : 9.0;
        double searchBudget = (turnNo == 0) ? 200.0 : 14.0;
        double hillBudget = (turnNo == 0) ? 280.0 : 18.0;
        double hardBudget = (turnNo == 0) ? 350.0 : 22.0;

        if (turnNo == 0) {
            for (int i = 0; i < N; i++) initDir[i] = pl[i].dir;
            precomputeSpawnDists();
        }

        for (int i = 0; i < N; i++) {
            int p = cid(pl[i].x, pl[i].y);
            if (turnNo > 0 && p == lastPos[i] && p == spCell[i] && pl[i].tl == 0) stillCnt[i]++;
            else stillCnt[i] = 0;
            lastPos[i] = p;
            outP[i] = (i != ME && stillCnt[i] >= 2);
        }

        if (meCell != planExpCell || me.deaths != prevDeaths || (prevTl > 0 && me.tl == 0)) {
            curPlan.clear();
        }
        prevDeaths = me.deaths;
        prevTl = me.tl;

        computeWeightsAndBitboards();
        computeFields();

        EvalRes best;
        struct Seed {
            double score = -1e18;
            int16_t anchor = -1;
            int8_t nl = 0;
            int8_t fdir = 0;
            Leg legs[6]{};
        };
        // Directional diversity: 2 best seeds per firstDir (8) + 8 global top seeds = 16!
        Seed dirSeeds[4][2];
        Seed globSeeds[8];
        auto considerSeed = [&](double sc, int16_t anc, int fdir, const Leg* lg, int nl) {
            if (fdir >= 0 && fdir < 4) {
                if (sc > dirSeeds[fdir][0].score) {
                    dirSeeds[fdir][1] = dirSeeds[fdir][0];
                    dirSeeds[fdir][0] = {sc, anc, (int8_t)nl, (int8_t)fdir, {}};
                    for (int i = 0; i < nl; i++) dirSeeds[fdir][0].legs[i] = lg[i];
                } else if (sc > dirSeeds[fdir][1].score) {
                    dirSeeds[fdir][1] = {sc, anc, (int8_t)nl, (int8_t)fdir, {}};
                    for (int i = 0; i < nl; i++) dirSeeds[fdir][1].legs[i] = lg[i];
                }
            }
            int wi = 0;
            for (int i = 1; i < 8; i++) if (globSeeds[i].score < globSeeds[wi].score) wi = i;
            if (sc > globSeeds[wi].score) {
                globSeeds[wi] = {sc, anc, (int8_t)nl, (int8_t)fdir, {}};
                for (int i = 0; i < nl; i++) globSeeds[wi].legs[i] = lg[i];
            }
        };

        if (!curPlan.empty()) {
            EvalRes er;
            if (evalDirSeq(curPlan, er, true)) {
                er.score *= 1.02;
                best = er;
            }
        }

        if (me.tl > 0) {
            vector<vector<int>> retPaths;
            auto sr1 = safestReturnPath({}, true);
            if (!sr1.empty()) retPaths.push_back(move(sr1));
            auto sr2 = safestReturnPath({}, false);
            if (!sr2.empty()) retPaths.push_back(move(sr2));
            addContourReturns(retPaths);

            for (int d = 0; d < 4; d++) {
                if (d == (me.dir ^ 1)) continue;
                vector<int> pref;
                int c = meCell;
                int minP = minDeEx;
                for (int a = 1; a <= 8; a++) {
                    c = nb[c][d];
                    if (c < 0 || trl[c] == ME) break;
                    if (a == 1 && (headDanger1[c] || headSwapDanger[d])) break;
                    pref.push_back(d);
                    if (own[c] == ME) { retPaths.push_back(pref); break; }
                    minP = min(minP, deMin[c]);
                    if (a + hd[c] >= minP) break;
                    if (a <= 4 || a % 2 == 0) {
                        auto rp = safestReturnPath(pref, true);
                        if (!rp.empty()) retPaths.push_back(move(rp));
                    }
                }
            }
            for (const auto& rp : retPaths) {
                EvalRes er;
                if (evalDirSeq(rp, er, true) && er.score > best.score) best = er;
            }
        }

        vector<FastCand> headCands;
        vector<FastCand> anchorCands;
        headCands.reserve(4200);
        anchorCands.reserve(5000);

        auto boxEst = [&](int bx0, int by0, int bx1, int by1) {
            if (me.tl > 0) {
                bx0 = min(bx0, trMinX); bx1 = max(bx1, trMaxX);
                by0 = min(by0, trMinY); by1 = max(by1, trMaxY);
            }
            return boxWeight(bx0, by0, bx1, by1);
        };

        auto screenFromPoint = [&](int16_t anchorCell, int sx, int sy, int startDir, int appLen, vector<FastCand>& dst) {
            int k0 = sy * W + sx;
            int maxA = (N == 2) ? 36 : 38;
            int maxB = (N == 2) ? 34 : 36;
            int baseMinDe = (pl[ME].tl > 0) ? minDeEx : INF;
            double appAdd = ((N == 2) ? P_APP_PEN_DUEL : P_APP_PEN_MELEE) * appLen;

            for (int d1 = 0; d1 < 4; d1++) {
                if (d1 == (startDir ^ 1)) continue;
                int lim1 = min(maxA, nxtWall[k0][d1]);
                if (lim1 <= 0) continue;
                if (appLen == 0) {
                    int f = nb[k0][d1];
                    if (headDanger1[f] || headSwapDanger[d1]) continue;
                }
                if (nxtTrl[k0][d1] <= lim1) lim1 = nxtTrl[k0][d1] - 1;
                if (lim1 <= 0) continue;

                int step1 = DX[d1] + DY[d1] * W;
                int no1 = nxtOwn[k0][d1];
                if (no1 <= lim1 && (pl[ME].tl > 0 || no1 >= 2)) {
                    int L = appLen + no1;
                    int r1 = min(baseMinDe, rayMin[k0][d1][no1]);
                    if (L <= remaining && r1 > L) {
                        FastCand fc;
                        fc.anchor = anchorCell; fc.nl = 1;
                        fc.legs[0] = {(int8_t)d1, (int8_t)-1};
                        int end1 = k0 + step1 * no1;
                        double bEst = boxEst(min(sx, end1 % W), min(sy, end1 / W), max(sx, end1 % W), max(sy, end1 / W));
                        fc.est = (bEst + no1 * 6.0 + 45.0) / (L + 15.0 + appAdd);
                        dst.push_back(fc);
                    }
                }

                // Asymmetric 4-leg board-border corner-wrap generator!
                // Go straight to board wall (d1), run to corner (d2), run along perpendicular wall (d3), return home (d4)!
                if (P_USE_WRAP && (anchorCell < 0 || appLen <= 8)) {
                    int w1 = nxtWall[k0][d1];
                    if (w1 >= 1 && w1 <= lim1 && (anchorCell < 0 || w1 < no1)) {
                        int ke = k0 + step1 * w1;
                        int re1 = min(baseMinDe, rayMin[k0][d1][w1]);
                        if (appLen + w1 + 4 < re1) {
                            int ex1 = ke % W, ey1 = ke / W;
                            for (int si = 0; si < 2; si++) {
                                int d2 = (d1 < 2 ? 2 : 0) + si;
                                int w2 = nxtWall[ke][d2];
                                if (w2 <= 0 || nxtTrl[ke][d2] <= w2) continue;
                                int kc = ke + (DX[d2] + DY[d2] * W) * w2;
                                int re2 = min(re1, rayMin[ke][d2][w2]);
                                if (appLen + w1 + w2 + 2 >= re2) continue;
                                int d3 = d1 ^ 1;
                                int lim3 = min(38, nxtWall[kc][d3]);
                                if (nxtTrl[kc][d3] <= lim3) lim3 = nxtTrl[kc][d3] - 1;
                                int step3 = DX[d3] + DY[d3] * W;
                                int d4 = d2 ^ 1;
                                for (int c = 2; c <= lim3; c += 2) {
                                    int k3 = kc + step3 * c;
                                    int re3 = min(re2, rayMin[kc][d3][c]);
                                    if (appLen + w1 + w2 + c + 1 >= re3) break;
                                    int no4 = nxtOwn[k3][d4];
                                    int lim4 = nxtWall[k3][d4];
                                    if (nxtTrl[k3][d4] <= lim4) lim4 = nxtTrl[k3][d4] - 1;
                                    if (no4 <= lim4) {
                                        int L = appLen + w1 + w2 + c + no4;
                                        int re4 = min(re3, rayMin[k3][d4][no4]);
                                        if (L <= remaining && re4 > L) {
                                            int x3 = k3 % W, y3 = k3 / W;
                                            double est = boxEst(min({sx, ex1, kc % W, x3}), min({sy, ey1, kc / W, y3}),
                                                                max({sx, ex1, kc % W, x3}), max({sy, ey1, kc / W, y3}));
                                            FastCand fc;
                                            fc.anchor = anchorCell; fc.nl = 4;
                                            fc.legs[0] = {(int8_t)d1, (int8_t)w1};
                                            fc.legs[1] = {(int8_t)d2, (int8_t)w2};
                                            fc.legs[2] = {(int8_t)d3, (int8_t)c};
                                            fc.legs[3] = {(int8_t)d4, (int8_t)-1};
                                            fc.est = est / (L + 18.0 + appAdd);
                                            dst.push_back(fc);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                int leg1Cap = (anchorCell >= 0) ? min(lim1, max(1, no1 - 1)) : lim1;
                int aStep = (N == 4 && anchorCell >= 0 && appLen > 5) ? 2 : 1;
                for (int a = 1; a <= leg1Cap; a += aStep) {
                    int k1 = k0 + step1 * a;
                    int r1 = min(baseMinDe, rayMin[k0][d1][a]);
                    if (appLen + a + 2 >= r1) break;
                    int x1 = k1 % W, y1 = k1 / W;

                    for (int si = 0; si < 2; si++) {
                        int d2 = (d1 < 2 ? 2 : 0) + si;
                        int lim2 = min(maxB, nxtWall[k1][d2]);
                        if (nxtTrl[k1][d2] <= lim2) lim2 = nxtTrl[k1][d2] - 1;
                        if (lim2 <= 0) continue;
                        int step2 = DX[d2] + DY[d2] * W;

                        int no2 = nxtOwn[k1][d2];
                        if (no2 <= lim2) {
                            int L = appLen + a + no2;
                            int r2 = min(r1, rayMin[k1][d2][no2]);
                            if (L <= remaining && r2 > L) {
                                int end2 = k1 + step2 * no2;
                                int ex2 = end2 % W, ey2 = end2 / W;
                                double est = boxEst(min({sx, x1, ex2}), min({sy, y1, ey2}),
                                                    max({sx, x1, ex2}), max({sy, y1, ey2})) + (a + no2) * 1.5;
                                FastCand fc;
                                fc.anchor = anchorCell; fc.nl = 2;
                                fc.legs[0] = {(int8_t)d1, (int8_t)a};
                                fc.legs[1] = {(int8_t)d2, (int8_t)-1};
                                fc.est = est / (L + 18.0 + appAdd);
                                dst.push_back(fc);
                            }
                        }

                        int bCap = min(lim2, no2 - 1);
                        int d3 = d1 ^ 1;
                        int step3 = DX[d3] + DY[d3] * W;
                        int bStep = (anchorCell >= 0 && appLen > 5) ? 2 : 1;
                        for (int b = 1; b <= bCap; b += bStep) {
                            int k2 = k1 + step2 * b;
                            int r2 = min(r1, rayMin[k1][d2][b]);
                            if (appLen + a + b + 1 >= r2) break;

                            int no3 = nxtOwn[k2][d3];
                            int lim3 = nxtWall[k2][d3];
                            if (nxtTrl[k2][d3] <= lim3) lim3 = nxtTrl[k2][d3] - 1;

                            if (no3 <= lim3) {
                                int L = appLen + a + b + no3;
                                int r3 = min(r2, rayMin[k2][d3][no3]);
                                if (L <= remaining && r3 > L) {
                                    int x2 = k2 % W, y2 = k2 / W;
                                    int end3 = k2 + step3 * no3;
                                    int x3 = end3 % W, y3 = end3 / W;
                                    double est = boxEst(min({sx, x1, x2, x3}), min({sy, y1, y2, y3}),
                                                        max({sx, x1, x2, x3}), max({sy, y1, y2, y3}));
                                    FastCand fc;
                                    fc.anchor = anchorCell; fc.nl = 3;
                                    fc.legs[0] = {(int8_t)d1, (int8_t)a};
                                    fc.legs[1] = {(int8_t)d2, (int8_t)b};
                                    fc.legs[2] = {(int8_t)d3, (int8_t)-1};
                                    fc.est = est / (L + 18.0 + appAdd);
                                    dst.push_back(fc);
                                }
                            } else {
                                bool added4 = false;
                                if (a <= lim3) {
                                    int k3 = k2 + step3 * a;
                                    int d4 = d2 ^ 1;
                                    int no4 = nxtOwn[k3][d4];
                                    int lim4 = nxtWall[k3][d4];
                                    if (nxtTrl[k3][d4] <= lim4) lim4 = nxtTrl[k3][d4] - 1;
                                    if (no4 <= lim4) {
                                        int L = appLen + a + b + a + no4;
                                        int r3 = min(r2, rayMin[k2][d3][a]);
                                        int r4 = min(r3, rayMin[k3][d4][no4]);
                                        if (L <= remaining && r4 > L) {
                                            int x2 = k2 % W, y2 = k2 / W;
                                            double est = boxEst(min({sx, x1, x2}), min({sy, y1, y2}),
                                                                max({sx, x1, x2}), max({sy, y1, y2}));
                                            FastCand fc;
                                            fc.anchor = anchorCell; fc.nl = 4;
                                            fc.legs[0] = {(int8_t)d1, (int8_t)a};
                                            fc.legs[1] = {(int8_t)d2, (int8_t)b};
                                            fc.legs[2] = {(int8_t)d3, (int8_t)a};
                                            fc.legs[3] = {(int8_t)d4, (int8_t)-1};
                                            fc.est = est / (L + 18.0 + appAdd);
                                            dst.push_back(fc);
                                            added4 = true;
                                        }
                                    }
                                }
                                if (!added4 && anchorCell < 0 && (a % 2 == 0 || a <= 4) && (b % 2 == 0 || b <= 4)) {
                                    int h2 = hd[k2];
                                    if (h2 < INF) {
                                        int L = appLen + a + b + h2;
                                        if (L <= remaining && r2 > L) {
                                            int x2 = k2 % W, y2 = k2 / W;
                                            double est = boxEst(min({sx, x1, x2}), min({sy, y1, y2}),
                                                                max({sx, x1, x2}), max({sy, y1, y2}));
                                            FastCand fc;
                                            fc.anchor = anchorCell; fc.nl = 3;
                                            fc.legs[0] = {(int8_t)d1, (int8_t)a};
                                            fc.legs[1] = {(int8_t)d2, (int8_t)b};
                                            fc.legs[2] = {(int8_t)d3, (int8_t)-2};
                                            fc.est = est / (L + 18.0 + appAdd);
                                            dst.push_back(fc);
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        };

        screenFromPoint(-1, me.x, me.y, me.dir, 0, headCands);

        vector<AnchorExit> anchors;
        if (me.tl == 0) {
            computeInTerritoryAnchors(anchors);
            for (const auto& anc : anchors) {
                if (elapsedMs() > anchorBudget) break;
                screenFromPoint((int16_t)anc.cell, anc.cell % W, anc.cell / W, inDir[anc.cell], anc.appLen, anchorCands);
            }
        }

        int KH = min<int>(2600, (int)headCands.size());
        if (KH > 0) {
            partial_sort(headCands.begin(), headCands.begin() + KH, headCands.end(),
                         [](const FastCand& a, const FastCand& b) { return a.est > b.est; });
        }
        int KA = min<int>(N == 2 ? 1500 : 1100, (int)anchorCands.size());
        if (KA > 0) {
            partial_sort(anchorCands.begin(), anchorCands.begin() + KA, anchorCands.end(),
                         [](const FastCand& a, const FastCand& b) { return a.est > b.est; });
        }

        int8_t appBuf[64];
        EvalRes er;
        for (int i = 0; i < KH; i++) {
            if ((i & 15) == 0 && (elapsedMs() > hardBudget || (i >= 900 && elapsedMs() > searchBudget))) break;
            const FastCand& fc = headCands[i];
            if (evalFull(appBuf, 0, fc.legs, fc.nl, er, true)) {
                considerSeed(er.score, -1, er.firstDir, fc.legs, fc.nl);
                if (er.score > best.score) best = er;
            }
        }
        for (int i = 0; i < KA; i++) {
            if ((i & 15) == 0 && (elapsedMs() > hardBudget || (i >= 500 && elapsedMs() > searchBudget))) break;
            const FastCand& fc = anchorCands[i];
            int appLen = reconstructApproach(fc.anchor, appBuf);
            if (appLen < 0) continue;
            if (evalFull(appBuf, appLen, fc.legs, fc.nl, er, true)) {
                considerSeed(er.score, fc.anchor, er.firstDir, fc.legs, fc.nl);
                if (er.score > best.score) best = er;
            }
        }

        // Gather diverse seed pool for multi-leg hill-climbing
        vector<Seed> seedPool;
        seedPool.reserve(16);
        for (int d = 0; d < 4; d++)
            for (int j = 0; j < 2; j++)
                if (dirSeeds[d][j].nl > 0) seedPool.push_back(dirSeeds[d][j]);
        for (int i = 0; i < 8; i++)
            if (globSeeds[i].nl > 0) seedPool.push_back(globSeeds[i]);

        // Multi-leg hill-climbing & corner-chamfering
        {
            int iters = 0;
            while (iters < 2800) {
                if ((iters & 15) == 0 && (elapsedMs() > hardBudget || (iters >= 700 && elapsedMs() > hillBudget))) break;
                iters++;
                int16_t anc = -1;
                Leg lg[6];
                int nl = 0;
                uint32_t r = rnd();

                if (!seedPool.empty() && (r % 10) < 7) {
                    const Seed& sd = seedPool[r % seedPool.size()];
                    anc = sd.anchor;
                    nl = sd.nl;
                    for (int j = 0; j < nl; j++) lg[j] = sd.legs[j];

                    int mode = (r >> 8) % 10;
                    if (mode < 6) {
                        int m = rnd() % nl;
                        if (lg[m].len < 0) m = (nl >= 2) ? nl - 2 : 0;
                        if (lg[m].len > 0) {
                            int delta = (int)(rnd() % 9) - 4;
                            if (delta == 0) delta = 1;
                            lg[m].len = (int8_t)max(1, min(42, (int)lg[m].len + delta));
                        }
                        if ((rnd() % 3 == 0) && nl >= 2) {
                            int m2 = rnd() % nl;
                            if (lg[m2].len > 0) {
                                int d2 = (int)(rnd() % 7) - 3;
                                lg[m2].len = (int8_t)max(1, min(42, (int)lg[m2].len + d2));
                            }
                        }
                    } else if (mode < 9 && nl <= 4) {
                        int idx = rnd() % max(1, nl - 1);
                        if (lg[idx].len >= 3) {
                            int split = 1 + (rnd() % (lg[idx].len - 1));
                            int rem = lg[idx].len - split;
                            int perp = ((lg[idx].d < 2) ? 2 : 0) + (rnd() & 1);
                            int stepP = 1 + (rnd() % 7);
                            for (int j = nl - 1; j > idx; j--) lg[j + 2] = lg[j];
                            lg[idx].len = (int8_t)split;
                            lg[idx + 1] = {(int8_t)perp, (int8_t)stepP};
                            lg[idx + 2] = {lg[idx].d, (int8_t)rem};
                            nl += 2;
                        } else {
                            continue;
                        }
                    } else {
                        if (nl <= 4 && nl >= 2 && lg[nl - 1].len < 0) {
                            int pd = lg[nl - 2].d;
                            int nd = ((pd < 2) ? 2 : 0) + (rnd() & 1);
                            lg[nl - 1] = {lg[nl - 1].d, (int8_t)(1 + rnd() % 16)};
                            lg[nl] = {(int8_t)nd, (int8_t)-1};
                            nl++;
                        } else {
                            continue;
                        }
                    }
                } else {
                    if (!anchors.empty() && (r % 4 == 0)) {
                        const auto& a = anchors[rnd() % min<size_t>(18, anchors.size())];
                        anc = (int16_t)a.cell;
                        nl = 3 + (rnd() % 3);
                        lg[0] = {(int8_t)a.outDir, (int8_t)(1 + rnd() % 24)};
                    } else {
                        anc = -1;
                        nl = 3 + (rnd() % 3);
                        int d0 = rnd() % 4;
                        if (d0 == (me.dir ^ 1)) d0 = me.dir;
                        lg[0] = {(int8_t)d0, (int8_t)(1 + rnd() % 24)};
                    }
                    for (int j = 1; j < nl; j++) {
                        int pd = lg[j - 1].d;
                        int nd = ((pd < 2) ? 2 : 0) + (rnd() & 1);
                        lg[j] = {(int8_t)nd, (j == nl - 1) ? (int8_t)-1 : (int8_t)(1 + rnd() % 18)};
                    }
                }

                int appLen = 0;
                if (anc >= 0) {
                    appLen = reconstructApproach(anc, appBuf);
                    if (appLen < 0) continue;
                }
                if (evalFull(appBuf, appLen, lg, nl, er, true)) {
                    if (er.score > best.score) {
                        best = er;
                        Seed nsd; nsd.score = er.score; nsd.anchor = anc; nsd.nl = (int8_t)nl; nsd.fdir = (int8_t)er.firstDir;
                        for (int j = 0; j < nl; j++) nsd.legs[j] = lg[j];
                        if (seedPool.size() < 20) seedPool.push_back(nsd);
                        else seedPool[rnd() % seedPool.size()] = nsd;
                    }
                }
            }
        }

        AttackRes atk = evaluateAttacks(remaining);
        if (atk.ok) {
            bool bankHugeNow = (best.ok && best.L <= 2 && best.gain >= 55.0 && atk.killSteps > 1);
            double atkBar = (N == 2) ? P_ATK_BAR_DUEL : P_ATK_BAR_MELEE;
            double loopBar = best.ok ? (remaining <= 16 ? best.gain / (double)remaining : best.score * atkBar) : -1e18;
            if (!bankHugeNow && (!best.ok || atk.rate > loopBar)) {
                curPlan.clear();
                planExpCell = nb[meCell][atk.firstDir];
                return atk.firstDir;
            }
        }

        if (best.ok && best.nPath > 0) {
            curPlan.assign(best.path + 1, best.path + best.nPath);
            int d = best.path[0];
            planExpCell = nb[meCell][d];
            return d;
        }

        curPlan.clear();
        if (me.tl == 0) {
            int d = stayInsideMove();
            planExpCell = nb[meCell][d];
            return d;
        }

        if (atk.ok) {
            planExpCell = nb[meCell][atk.firstDir];
            return atk.firstDir;
        }

        {
            EvalRes bestEm;
            auto tryEm = [&](const vector<int>& rp) {
                EvalRes er;
                if (evalDirSeq(rp, er, false)) {
                    bool headRisk = (headDanger1[nb[meCell][er.firstDir]] || headSwapDanger[er.firstDir]);
                    double sc = er.margin * 100.0 - (headRisk ? 500.0 : 0.0) - er.L * 2.0 + er.gain * 0.05;
                    if (!bestEm.ok || sc > bestEm.score) {
                        er.score = sc;
                        bestEm = er;
                    }
                }
            };
            auto sr1 = safestReturnPath({}, true);
            if (!sr1.empty()) tryEm(sr1);
            auto sr2 = safestReturnPath({}, false);
            if (!sr2.empty()) tryEm(sr2);
            vector<vector<int>> cr;
            addContourReturns(cr);
            for (const auto& rp : cr) tryEm(rp);
            if (bestEm.ok) {
                planExpCell = nb[meCell][bestEm.firstDir];
                return bestEm.firstDir;
            }
        }

        {
            int bestD = -1, bestV = INF;
            for (int d = 0; d < 4; d++) {
                if (d == (me.dir ^ 1)) continue;
                int v = nb[meCell][d];
                if (v < 0 || trl[v] == ME) continue;
                int score = hd[v] + ((headDanger1[v] || headSwapDanger[d]) ? 50 : 0);
                if (score < bestV) { bestV = score; bestD = d; }
            }
            if (bestD >= 0) {
                planExpCell = nb[meCell][bestD];
                return bestD;
            }
        }

        for (int d = 0; d < 4; d++) {
            if (d == (me.dir ^ 1)) continue;
            int v = nb[meCell][d];
            if (v >= 0) {
                planExpCell = v;
                return d;
            }
        }
        return me.dir;
    }

    bool readState() {
        string tok;
        if (!(cin >> tok)) return false;
        cin >> turnNo;
        for (int i = 0; i < N; i++) {
            int id; char d; Player q;
            cin >> tok >> id >> q.x >> q.y >> d >> q.tl >> q.area >> q.deaths;
            q.dir = dirIndex(d);
            pl[id] = q;
        }
        string row;
        cin >> tok;
        for (int y = 0; y < H; y++) {
            cin >> row;
            int base = y * W;
            for (int x = 0; x < W; x++) own[base + x] = (row[x] == '.') ? -1 : (row[x] - '0');
        }
        cin >> tok;
        for (int y = 0; y < H; y++) {
            cin >> row;
            int base = y * W;
            for (int x = 0; x < W; x++) trl[base + x] = (row[x] == '.') ? -1 : (row[x] - '0');
        }
        cin >> tok;
        return true;
    }
};

}  // namespace

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);
    auto bot = make_unique<Bot>();
    string tok;
    if (!(cin >> tok >> bot->W >> bot->H >> bot->MAX_TURNS >> bot->N >> bot->ME >> bot->MOVE_MS >> bot->INIT_MS)) {
        return 0;
    }
    for (int i = 0; i < bot->N; i++) {
        int id, x, y;
        cin >> tok >> id >> x >> y;
        bot->spx[id] = x;
        bot->spy[id] = y;
    }
    bot->initBoard();
    while (bot->readState()) {
        int d = bot->decide();
        cout << bot->turnNo << ' ' << DC[d] << endl;
    }
    return 0;
}
