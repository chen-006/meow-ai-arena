// Territory (??) bot.
//
// Core idea: every turn, enumerate closed excursions ("loops") that start at the
// current position, leave our territory, and come back.  A loop captures every
// cell that can no longer reach the board border once our territory and our trail
// are treated as walls, so the exact value of a loop can be computed with one
// flood fill.  We enumerate a large family of rectangular hooks, rank them with a
// cheap rectangle/bounding-box estimate, then evaluate the most promising ones
// exactly.  A loop is only trusted when no opponent can touch any of its trail
// cells before it closes; otherwise a risk factor is applied.  Opportunistic cuts
// of opponent trails are evaluated as loops with an extra denial bonus.
//
// Single file, standard C++ only, one thread.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <queue>
#include <string>
#include <vector>

using namespace std;

static const int DX[4] = {0, 0, -1, 1};
static const int DY[4] = {-1, 1, 0, 0};
static const char DC[4] = {'U', 'D', 'L', 'R'};
static const int INF = 1000000000;
static const int MAXS = 48 * 48;

int W, H, TMAX, N, ME, MOVE_MS_LIMIT, INIT_MS_LIMIT, S;
int own[MAXS], trl[MAXS], prot[MAXS];
struct Player {
    int x, y, d, tl, area, deaths;
};
Player pl[4];
int spawnX[4], spawnY[4], spawnD[4];
int turnNo = 0;

chrono::steady_clock::time_point tStart;
inline double elapsedMs() {
    return chrono::duration<double, milli>(chrono::steady_clock::now() - tStart).count();
}

inline bool inb(int x, int y) { return x >= 0 && x < W && y >= 0 && y < H; }
inline int cid(int x, int y) { return y * W + x; }
inline int nbCell(int k, int d) {
    int x = k % W + DX[d], y = k / W + DY[d];
    if (x < 0 || x >= W || y < 0 || y >= H) return -1;
    return y * W + x;
}

// ------------------------------------------------------------------ state I/O

bool readState() {
    string tok;
    if (!(cin >> tok)) return false;
    cin >> turnNo;
    for (int i = 0; i < N; i++) {
        int id;
        char dc;
        Player q;
        cin >> tok >> id >> q.x >> q.y >> dc >> q.tl >> q.area >> q.deaths;
        q.d = (int)string("UDLR").find(dc);
        pl[id] = q;
    }
    cin >> tok;  // OWNER
    string row;
    for (int y = 0; y < H; y++) {
        cin >> row;
        for (int x = 0; x < W; x++) own[cid(x, y)] = row[x] == '.' ? -1 : row[x] - '0';
    }
    cin >> tok;  // TRAIL
    for (int y = 0; y < H; y++) {
        cin >> row;
        for (int x = 0; x < W; x++) trl[cid(x, y)] = row[x] == '.' ? -1 : row[x] - '0';
    }
    cin >> tok;  // END
    return true;
}

// ------------------------------------------------------------------ scratch

int stampTrail = 1, stampSeen = 1;
int trailMark[MAXS], seenMark[MAXS];
int qbuf[MAXS];
int parCell[MAXS], parDir[MAXS];

int edist[4][MAXS];   // shortest arrival time of each opponent (own trail blocked)
int threat[MAXS];     // min over opponents
int dangerHead[MAXS]; // cells an opponent head can enter next turn (or occupies now)
int hdist[MAXS];      // distance to nearest own territory (our trail blocked)
int reach[MAXS], reachPar[MAXS], reachDir[MAXS];  // inside our territory
int cellW[MAXS];      // per-cell capture value (integer weights)
int psSum[(49) * (49)];  // prefix sums of cellW
int enemyCutVal[4];   // value of denying that opponent's current excursion
int enemyHomeDist[4];
int enemyOut[4];      // opponent sits on its spawn and never moves
int lastX[4], lastY[4], lastTl[4];
int outCount[4];
vector<int> planPath;  // remaining moves of the committed excursion

#ifndef EDGE0
#define EDGE0 200
#endif
#ifndef EDGE1
#define EDGE1 60
#endif
#ifndef ENEMY_W_DUEL
#define ENEMY_W_DUEL 350
#endif
#ifndef ENEMY_W_MELEE
#define ENEMY_W_MELEE 170
#endif
#ifndef K_OVERHEAD
#define K_OVERHEAD 20.0
#endif
#ifndef SIDE_BONUS
#define SIDE_BONUS 0
#endif
#ifndef CUT_SCALE
#define CUT_SCALE 0.65
#endif
#ifndef K_EVAL
#define K_EVAL 140
#endif
#ifndef BUDGET_MS
#define BUDGET_MS 13.0
#endif

int mySideMask = 0;  // bit0 top, bit1 bottom, bit2 left, bit3 right

void computeSideMask() {
    mySideMask = 0;
    for (int k = 0; k < S; k++) {
        if (own[k] != ME) continue;
        int x = k % W, y = k / W;
        if (y == 0) mySideMask |= 1;
        if (y == H - 1) mySideMask |= 2;
        if (x == 0) mySideMask |= 4;
        if (x == W - 1) mySideMask |= 8;
    }
}

int W1;  // W + 1

static const int MAXR = 48;
uint64_t rowWall[MAXR], rowTrail[MAXR], rowEnemy[MAXR], rowProt[MAXR], rowEdge0[MAXR], rowEdge1[MAXR];
uint64_t fullRowMask = 0;
int existingTrailValue = 0;
int existingTrailCells = 0;
int minThreatExisting = INF;
int existingSideCnt[4] = {0, 0, 0, 0};

void buildRowState() {
    fullRowMask = (W >= 64) ? ~0ULL : ((1ULL << W) - 1);
    for (int y = 0; y < H; y++) {
        rowWall[y] = rowTrail[y] = rowEnemy[y] = rowProt[y] = rowEdge0[y] = rowEdge1[y] = 0;
    }
    for (int k = 0; k < S; k++) {
        int x = k % W, y = k / W;
        uint64_t b = 1ULL << x;
        if (own[k] == ME || trl[k] == ME) rowWall[y] |= b;
        if (trl[k] == ME) rowTrail[y] |= b;
        if (own[k] >= 0 && own[k] != ME) rowEnemy[y] |= b;
        if (prot[k] != -1 && prot[k] != ME) rowProt[y] |= b;
        int e0 = min(min(x, W - 1 - x), min(y, H - 1 - y));
        if (e0 == 0) rowEdge0[y] |= b;
        else if (e0 == 1) rowEdge1[y] |= b;
    }
    existingTrailValue = 0;
    existingTrailCells = 0;
    minThreatExisting = INF;
    existingSideCnt[0] = existingSideCnt[1] = existingSideCnt[2] = existingSideCnt[3] = 0;
    for (int k = 0; k < S; k++) {
        if (trl[k] != ME) continue;
        existingTrailValue += cellW[k];
        if (cellW[k] > 0) existingTrailCells++;
        if (threat[k] < minThreatExisting) minThreatExisting = threat[k];
        int x = k % W, y = k / W;
        if (y == 0) existingSideCnt[0]++;
        if (y == H - 1) existingSideCnt[1]++;
        if (x == 0) existingSideCnt[2]++;
        if (x == W - 1) existingSideCnt[3]++;
    }
}

inline uint64_t fillLeft(uint64_t g, uint64_t p) {
    g |= p & (g << 1); p &= p << 1;
    g |= p & (g << 2); p &= p << 2;
    g |= p & (g << 4); p &= p << 4;
    g |= p & (g << 8); p &= p << 8;
    g |= p & (g << 16); p &= p << 16;
    g |= p & (g << 32);
    return g;
}
inline uint64_t fillRight(uint64_t g, uint64_t p) {
    g |= p & (g >> 1); p &= p >> 1;
    g |= p & (g >> 2); p &= p >> 2;
    g |= p & (g >> 4); p &= p >> 4;
    g |= p & (g >> 8); p &= p >> 8;
    g |= p & (g >> 16); p &= p >> 16;
    g |= p & (g >> 32);
    return g;
}

struct LegStat {
    bool ok = false;
    int T = 0;
    int gain = 0;
    int cells = 0;
    int margin = -INF;
};

// Simulates a three-leg hook: a steps in d1, b steps sideways, then back in
// d1^1 until we re-enter our territory.  Exact capture value is computed with a
// bit-parallel flood fill over 64-bit board rows.
bool simLegs(int d1, int a, int s, int b, LegStat& st, vector<int>* path) {
    uint64_t wall[MAXR];
    uint64_t selfTrail[MAXR];
    for (int y = 0; y < H; y++) {
        wall[y] = rowWall[y];
        selfTrail[y] = rowTrail[y];
    }
    int x = pl[ME].x, y = pl[ME].y, dir = pl[ME].d;
    bool had = pl[ME].tl > 0;
    bool closed = false;
    int T = 0;
    int minTh = minThreatExisting;
    int pathVal = existingTrailValue;
    int pathCells = 0;
    int sideCnt[4] = {existingSideCnt[0], existingSideCnt[1], existingSideCnt[2], existingSideCnt[3]};
    int dirs[3] = {d1, s, d1 ^ 1};
    int lens[3] = {a, b, 64};
    for (int leg = 0; leg < 3 && !closed; leg++) {
        int d = dirs[leg];
        if (d == (dir ^ 1)) return false;
        for (int i = 0; i < lens[leg]; i++) {
            int nx = x + DX[d], ny = y + DY[d];
            if (nx < 0 || nx >= W || ny < 0 || ny >= H) return false;
            int nk = ny * W + nx;
            uint64_t bit = 1ULL << nx;
            if (selfTrail[ny] & bit) return false;  // own trail
            if (own[nk] == ME) {
                if (had) {
                    T++;
                    if (path) path->push_back(d);
                    closed = true;
                    break;
                }
            } else {
                wall[ny] |= bit;
                selfTrail[ny] |= bit;
                had = true;
                pathVal += cellW[nk];
                if (cellW[nk] > 0) pathCells++;
                if (threat[nk] < minTh) minTh = threat[nk];
                if (ny == 0) sideCnt[0]++;
                if (ny == H - 1) sideCnt[1]++;
                if (nx == 0) sideCnt[2]++;
                if (nx == W - 1) sideCnt[3]++;
            }
            x = nx; y = ny; dir = d; T++;
            if (path) path->push_back(d);
            if (T > TMAX - turnNo) return false;
        }
    }
    if (!closed || T <= 0 || T > TMAX - turnNo) return false;

    uint64_t freeRow[MAXR], reach[MAXR];
    for (int yy = 0; yy < H; yy++) {
        freeRow[yy] = (~wall[yy]) & fullRowMask;
        reach[yy] = 0;
    }
    for (int xx = 0; xx < W; xx++) {
        uint64_t b = 1ULL << xx;
        if (freeRow[0] & b) reach[0] |= b;
        if (freeRow[H - 1] & b) reach[H - 1] |= b;
    }
    uint64_t lrEdge = 1ULL | (1ULL << (W - 1));
    for (int yy = 0; yy < H; yy++) reach[yy] |= freeRow[yy] & lrEdge;
    for (int it = 0; it < 64; it++) {
        bool changed = false;
        for (int yy = 0; yy < H; yy++) {
            uint64_t seed = reach[yy];
            if (yy > 0) seed |= reach[yy - 1];
            if (yy + 1 < H) seed |= reach[yy + 1];
            seed &= freeRow[yy];
            uint64_t nr = reach[yy] | fillLeft(seed, freeRow[yy]) | fillRight(seed, freeRow[yy]);
            if (nr != reach[yy]) { reach[yy] = nr; changed = true; }
        }
        for (int yy = H - 1; yy >= 0; yy--) {
            uint64_t seed = reach[yy];
            if (yy > 0) seed |= reach[yy - 1];
            if (yy + 1 < H) seed |= reach[yy + 1];
            seed &= freeRow[yy];
            uint64_t nr = reach[yy] | fillLeft(seed, freeRow[yy]) | fillRight(seed, freeRow[yy]);
            if (nr != reach[yy]) { reach[yy] = nr; changed = true; }
        }
        if (!changed) break;
    }
    int area = 0, enemyCnt = 0, e0 = 0, e1 = 0;
    for (int yy = 0; yy < H; yy++) {
        uint64_t enc = freeRow[yy] & ~reach[yy] & ~rowProt[yy];
        if (!enc) continue;
        area += __builtin_popcountll(enc);
        enemyCnt += __builtin_popcountll(enc & rowEnemy[yy]);
        e0 += __builtin_popcountll(enc & rowEdge0[yy]);
        e1 += __builtin_popcountll(enc & rowEdge1[yy]);
    }
    int enemyW = (N == 2) ? ENEMY_W_DUEL : ENEMY_W_MELEE;
    int gain = pathVal + 100 * area + (enemyW - 100) * enemyCnt + EDGE0 * e0 + EDGE1 * e1;
    for (int si = 0; si < 4; si++)
        if (!(mySideMask & (1 << si)) && sideCnt[si] >= 3) gain += SIDE_BONUS;
    st.ok = true;
    st.T = T;
    st.gain = gain;
    st.cells = pathCells + area + existingTrailCells;
    st.margin = minTh - T;
    return true;
}

void buildWeights() {
    bool duel = (N == 2);
    for (int k = 0; k < S; k++) {
        int v = 0;
        if (own[k] != ME && !(prot[k] != -1 && prot[k] != ME)) {
            if (own[k] == -1) v = 100;
            else v = duel ? ENEMY_W_DUEL : ENEMY_W_MELEE;
            int x = k % W, y = k / W;
            int edge = min(min(x, W - 1 - x), min(y, H - 1 - y));
            if (edge == 0) v += EDGE0;
            else if (edge == 1) v += EDGE1;
        }
        cellW[k] = v;
    }
}

void buildPrefix() {
    W1 = W + 1;
    for (int y = 0; y <= H; y++)
        for (int x = 0; x <= W; x++) psSum[y * W1 + x] = 0;
    for (int y = 0; y < H; y++) {
        int rowAcc = 0;
        for (int x = 0; x < W; x++) {
            rowAcc += cellW[y * W + x];
            psSum[(y + 1) * W1 + (x + 1)] = psSum[y * W1 + (x + 1)] + rowAcc;
        }
    }
}

inline int rectSum(int x0, int y0, int x1, int y1) {
    if (x0 > x1) swap(x0, x1);
    if (y0 > y1) swap(y0, y1);
    x0 = max(x0, 0); y0 = max(y0, 0);
    x1 = min(x1, W - 1); y1 = min(y1, H - 1);
    if (x0 > x1 || y0 > y1) return 0;
    return psSum[(y1 + 1) * W1 + (x1 + 1)] - psSum[y0 * W1 + (x1 + 1)] -
           psSum[(y1 + 1) * W1 + x0] + psSum[y0 * W1 + x0];
}

// ------------------------------------------------------------------ BFS fields

void bfsFromEnemy(int e) {
    int* dist = edist[e];
    for (int k = 0; k < S; k++) dist[k] = INF;
    int st = cid(pl[e].x, pl[e].y);
    dist[st] = 0;
    int qh = 0, qt = 0;
    for (int d = 0; d < 4; d++) {
        if (d == (pl[e].d ^ 1)) continue;
        int v = nbCell(st, d);
        if (v < 0 || trl[v] == e) continue;
        if (dist[v] > 1) {
            dist[v] = 1;
            qbuf[qt++] = v;
        }
    }
    while (qh < qt) {
        int u = qbuf[qh++];
        for (int d = 0; d < 4; d++) {
            int v = nbCell(u, d);
            if (v < 0 || trl[v] == e || dist[v] != INF) continue;
            dist[v] = dist[u] + 1;
            qbuf[qt++] = v;
        }
    }
}

void buildEnemyFields() {
    for (int x = 0; x < S; x++) {
        threat[x] = INF;
        dangerHead[x] = 0;
    }
    for (int e = 0; e < N; e++) {
        if (e == ME) continue;
        bfsFromEnemy(e);
        if (enemyOut[e]) continue;
        int* dist = edist[e];
        for (int k = 0; k < S; k++)
            if (dist[k] < threat[k]) threat[k] = dist[k];
        int h = cid(pl[e].x, pl[e].y);
        dangerHead[h] = 1;
        for (int d = 0; d < 4; d++) {
            if (d == (pl[e].d ^ 1)) continue;
            int v = nbCell(h, d);
            if (v >= 0 && trl[v] != e) dangerHead[v] = 1;
        }
    }
}

void buildHomeField() {
    for (int k = 0; k < S; k++) hdist[k] = INF;
    int qh = 0, qt = 0;
    for (int k = 0; k < S; k++) {
        if (own[k] == ME && trl[k] != ME) {
            hdist[k] = 0;
            qbuf[qt++] = k;
        }
    }
    while (qh < qt) {
        int u = qbuf[qh++];
        for (int d = 0; d < 4; d++) {
            int v = nbCell(u, d);
            if (v < 0 || trl[v] == ME || hdist[v] != INF) continue;
            hdist[v] = hdist[u] + 1;
            qbuf[qt++] = v;
        }
    }
}

void buildInsideReach() {
    for (int k = 0; k < S; k++) {
        reach[k] = INF;
        reachPar[k] = -1;
        reachDir[k] = -1;
    }
    if (pl[ME].tl > 0) return;
    int st = cid(pl[ME].x, pl[ME].y);
    reach[st] = 0;
    int qh = 0, qt = 0;
    qbuf[qt++] = st;
    while (qh < qt) {
        int u = qbuf[qh++];
        for (int d = 0; d < 4; d++) {
            if (u == st && d == (pl[ME].d ^ 1)) continue;
            int v = nbCell(u, d);
            if (v < 0 || own[v] != ME || trl[v] == ME || reach[v] != INF) continue;
            reach[v] = reach[u] + 1;
            reachPar[v] = u;
            reachDir[v] = d;
            qbuf[qt++] = v;
        }
    }
}

// ------------------------------------------------------------------ evaluation

struct Eval {
    bool ok = false;
    int T = 0;
    int gain = 0;
    int margin = -INF;
    int cutBonus = 0;
    double value = 0.0;
    double score = 0.0;
    vector<int> path;
};

// Appends the shortest path from the current head to our territory, avoiding our
// current trail.  Returns false when no such path exists.
bool appendReturnPath(int& x, int& y, int& dir, int& T, vector<int>& path) {
    stampSeen++;
    int st = cid(x, y);
    seenMark[st] = stampSeen;
    int qh = 0, qt = 0;
    for (int d = 0; d < 4; d++) {
        if (d == (dir ^ 1)) continue;
        int v = nbCell(st, d);
        if (v < 0 || trailMark[v] == stampTrail || seenMark[v] == stampSeen) continue;
        seenMark[v] = stampSeen;
        parCell[v] = st;
        parDir[v] = d;
        qbuf[qt++] = v;
    }
    int goal = -1;
    while (qh < qt) {
        int u = qbuf[qh++];
        if (own[u] == ME) {
            goal = u;
            break;
        }
        for (int d = 0; d < 4; d++) {
            int v = nbCell(u, d);
            if (v < 0 || seenMark[v] == stampSeen || trailMark[v] == stampTrail) continue;
            seenMark[v] = stampSeen;
            parCell[v] = u;
            parDir[v] = d;
            qbuf[qt++] = v;
        }
    }
    if (goal < 0) return false;
    vector<int> rev;
    for (int u = goal; u != st; u = parCell[u]) rev.push_back(parDir[u]);
    reverse(rev.begin(), rev.end());
    int u = st;
    for (int d : rev) {
        u = nbCell(u, d);
        if (own[u] != ME) trailMark[u] = stampTrail;
        path.push_back(d);
        T++;
        x = u % W;
        y = u / W;
        dir = d;
    }
    return true;
}

// Simulates `moves`, appends a shortest return home, then computes exact capture
// gain, safety margin and (optionally) the cut bonus.
Eval evaluatePath(const vector<int>& moves, bool keepPath) {
    Eval r;
    stampTrail++;
    if (stampTrail == INT32_MAX) {
        for (int k = 0; k < S; k++) trailMark[k] = 0;
        stampTrail = 1;
    }
    for (int k = 0; k < S; k++)
        if (trl[k] == ME) trailMark[k] = stampTrail;

    int x = pl[ME].x, y = pl[ME].y, dir = pl[ME].d;
    bool hadTrail = (pl[ME].tl > 0);
    bool closed = false;
    int T = 0;
    int cutMask = 0;
    int cutBonus = 0;
    vector<int> full;
    if (keepPath) full.reserve(moves.size() + 40);

    for (int m : moves) {
        if (m < 0 || m > 3) return r;
        if (m == (dir ^ 1)) return r;
        int nx = x + DX[m], ny = y + DY[m];
        if (!inb(nx, ny)) return r;
        int nk = cid(nx, ny);
        if (trailMark[nk] == stampTrail) return r;
        if (own[nk] == ME) {
            if (hadTrail) {
                x = nx; y = ny; dir = m;
                T++;
                if (keepPath) full.push_back(m);
                closed = true;
                break;
            }
        } else {
            trailMark[nk] = stampTrail;
            hadTrail = true;
            if (trl[nk] >= 0 && trl[nk] != ME) {
                int e = trl[nk];
                if (!(cutMask & (1 << e))) {
                    cutMask |= (1 << e);
                    cutBonus += enemyCutVal[e];
                }
            }
        }
        x = nx; y = ny; dir = m;
        T++;
        if (keepPath) full.push_back(m);
    }
    if (!closed) {
        if (!hadTrail) return r;
        vector<int> discard;
        if (!appendReturnPath(x, y, dir, T, keepPath ? full : discard)) {
            return r;
        }
    }
    if (T <= 0 || T > TMAX - turnNo) return r;

    // safety: no opponent can touch any of our trail cells before the loop closes
    int margin = INF;
    for (int k = 0; k < S; k++) {
        if (trailMark[k] == stampTrail) {
            int t = threat[k] - T;
            if (t < margin) margin = t;
        }
    }
    r.margin = margin;

    // exact capture: flood the board border with (our land + our trail) as walls
    stampSeen++;
    int qh = 0, qt = 0;
    auto wall = [&](int k) { return own[k] == ME || trailMark[k] == stampTrail; };
    for (int x0 = 0; x0 < W; x0++) {
        int a = cid(x0, 0), b = cid(x0, H - 1);
        if (!wall(a) && seenMark[a] != stampSeen) { seenMark[a] = stampSeen; qbuf[qt++] = a; }
        if (!wall(b) && seenMark[b] != stampSeen) { seenMark[b] = stampSeen; qbuf[qt++] = b; }
    }
    for (int y0 = 0; y0 < H; y0++) {
        int a = cid(0, y0), b = cid(W - 1, y0);
        if (!wall(a) && seenMark[a] != stampSeen) { seenMark[a] = stampSeen; qbuf[qt++] = a; }
        if (!wall(b) && seenMark[b] != stampSeen) { seenMark[b] = stampSeen; qbuf[qt++] = b; }
    }
    while (qh < qt) {
        int u = qbuf[qh++];
        int ux = u % W, uy = u / W;
        if (ux > 0) {
            int v = u - 1;
            if (!wall(v) && seenMark[v] != stampSeen) { seenMark[v] = stampSeen; qbuf[qt++] = v; }
        }
        if (ux + 1 < W) {
            int v = u + 1;
            if (!wall(v) && seenMark[v] != stampSeen) { seenMark[v] = stampSeen; qbuf[qt++] = v; }
        }
        if (uy > 0) {
            int v = u - W;
            if (!wall(v) && seenMark[v] != stampSeen) { seenMark[v] = stampSeen; qbuf[qt++] = v; }
        }
        if (uy + 1 < H) {
            int v = u + W;
            if (!wall(v) && seenMark[v] != stampSeen) { seenMark[v] = stampSeen; qbuf[qt++] = v; }
        }
    }
    int gain = 0;
    int sideCnt[4] = {0, 0, 0, 0};
    for (int k = 0; k < S; k++) {
        if (own[k] == ME) continue;
        if (prot[k] != -1 && prot[k] != ME) continue;
        if (trailMark[k] == stampTrail || seenMark[k] != stampSeen) {
            gain += cellW[k];
            int x = k % W, y = k / W;
            if (y == 0) sideCnt[0]++;
            if (y == H - 1) sideCnt[1]++;
            if (x == 0) sideCnt[2]++;
            if (x == W - 1) sideCnt[3]++;
        }
    }
    for (int s = 0; s < 4; s++)
        if (!(mySideMask & (1 << s)) && sideCnt[s] >= 3) gain += SIDE_BONUS;
    r.ok = true;
    r.T = T;
    r.gain = gain;
    r.cutBonus = cutBonus;
    r.value = (double)gain + (double)cutBonus;
    r.score = r.value / (T + K_OVERHEAD);
    if (keepPath) r.path.swap(full);
    return r;
}

// ------------------------------------------------------------------ opponent threat

int tmpMark[MAXS], tmpSeen[MAXS], tmpQ[MAXS], tmpPar[MAXS], tmpDir[MAXS];
int tmpStampM = 1, tmpStampS = 1;

// Estimates how much area opponent e captures if it returns home now, in the
// same weighted units as our own captures.  enemyHomeDist[e] is filled too.
int evalEnemyExcursion(int e, int& enclosedOut) {
    enclosedOut = 0;
    enemyHomeDist[e] = INF;
    if (pl[e].tl == 0 || enemyOut[e]) return 0;
    // shortest path from the head to its own territory, own trail blocked
    tmpStampS++;
    if (tmpStampS == INT32_MAX) {
        for (int k = 0; k < S; k++) tmpSeen[k] = 0;
        tmpStampS = 1;
    }
    int st = cid(pl[e].x, pl[e].y);
    tmpSeen[st] = tmpStampS;
    int qh = 0, qt = 0;
    for (int d = 0; d < 4; d++) {
        if (d == (pl[e].d ^ 1)) continue;
        int v = nbCell(st, d);
        if (v < 0 || trl[v] == e) continue;
        tmpSeen[v] = tmpStampS;
        tmpPar[v] = st;
        tmpDir[v] = d;
        tmpQ[qt++] = v;
    }
    int goal = -1;
    while (qh < qt) {
        int u = tmpQ[qh++];
        if (own[u] == e) {
            goal = u;
            break;
        }
        for (int d = 0; d < 4; d++) {
            int v = nbCell(u, d);
            if (v < 0 || trl[v] == e || tmpSeen[v] == tmpStampS) continue;
            tmpSeen[v] = tmpStampS;
            tmpPar[v] = u;
            tmpDir[v] = d;
            tmpQ[qt++] = v;
        }
    }
    if (goal < 0) {
        enemyHomeDist[e] = INF;
        return 0;
    }
    int ret = 0;
    for (int u = goal; u != st; u = tmpPar[u]) ret++;
    enemyHomeDist[e] = ret;

    // board after their hoped-for capture: their land, their trail, their return path
    tmpStampM++;
    if (tmpStampM == INT32_MAX) {
        for (int k = 0; k < S; k++) tmpMark[k] = 0;
        tmpStampM = 1;
    }
    for (int k = 0; k < S; k++)
        if (own[k] == e || trl[k] == e) tmpMark[k] = tmpStampM;
    for (int u = goal; u != st; u = tmpPar[u]) {
        if (own[u] != e) tmpMark[u] = tmpStampM;
    }

    tmpStampS++;
    qh = 0; qt = 0;
    for (int x0 = 0; x0 < W; x0++) {
        int a = cid(x0, 0), b = cid(x0, H - 1);
        if (tmpMark[a] != tmpStampM && tmpSeen[a] != tmpStampS) { tmpSeen[a] = tmpStampS; tmpQ[qt++] = a; }
        if (tmpMark[b] != tmpStampM && tmpSeen[b] != tmpStampS) { tmpSeen[b] = tmpStampS; tmpQ[qt++] = b; }
    }
    for (int y0 = 0; y0 < H; y0++) {
        int a = cid(0, y0), b = cid(W - 1, y0);
        if (tmpMark[a] != tmpStampM && tmpSeen[a] != tmpStampS) { tmpSeen[a] = tmpStampS; tmpQ[qt++] = a; }
        if (tmpMark[b] != tmpStampM && tmpSeen[b] != tmpStampS) { tmpSeen[b] = tmpStampS; tmpQ[qt++] = b; }
    }
    while (qh < qt) {
        int u = tmpQ[qh++];
        int ux = u % W, uy = u / W;
        if (ux > 0) { int v = u - 1; if (tmpMark[v] != tmpStampM && tmpSeen[v] != tmpStampS) { tmpSeen[v] = tmpStampS; tmpQ[qt++] = v; } }
        if (ux + 1 < W) { int v = u + 1; if (tmpMark[v] != tmpStampM && tmpSeen[v] != tmpStampS) { tmpSeen[v] = tmpStampS; tmpQ[qt++] = v; } }
        if (uy > 0) { int v = u - W; if (tmpMark[v] != tmpStampM && tmpSeen[v] != tmpStampS) { tmpSeen[v] = tmpStampS; tmpQ[qt++] = v; } }
        if (uy + 1 < H) { int v = u + W; if (tmpMark[v] != tmpStampM && tmpSeen[v] != tmpStampS) { tmpSeen[v] = tmpStampS; tmpQ[qt++] = v; } }
    }
    int gain = 0;
    for (int k = 0; k < S; k++) {
        if (own[k] == e) continue;
        // trail and the planned return path become territory on capture; only
        // cells already owned by e are not a gain, and border-reachable cells
        // are not enclosed
        bool captured = (tmpMark[k] == tmpStampM) || (tmpSeen[k] != tmpStampS);
        if (!captured) continue;
        if (prot[k] != -1 && prot[k] != e) continue;
        int w = (own[k] == ME) ? 300 : (own[k] >= 0 ? 160 : 100);
        gain += w;
        if (tmpMark[k] != tmpStampM) enclosedOut += w;
    }
    return gain;
}

// ------------------------------------------------------------------ candidates

struct CandRef {
    double est;
    int anchor;   // index into anchors, or -1 for "start at head"
    int d;        // first direction
    int s;        // sideways direction
    int a;        // first leg length
    int b;        // sideways leg length
};

struct Anchor {
    vector<int> appr;  // moves inside our territory from the current head
    int cell;
    int outDir;
};

vector<Anchor> anchors;
vector<CandRef> cands;

void buildAnchors(int limit) {
    anchors.clear();
    if (pl[ME].tl > 0) return;
    struct AInfo {
        int cell, dir;
        double pot;
    };
    vector<AInfo> all;
    for (int k = 0; k < S; k++) {
        if (own[k] != ME || trl[k] == ME || reach[k] == INF) continue;
        for (int d = 0; d < 4; d++) {
            int v = nbCell(k, d);
            if (v < 0 || own[v] == ME || trl[v] == ME) continue;
            double pot = 0;
            int u = k;
            for (int i = 1; i <= 8; i++) {
                u = nbCell(u, d);
                if (u < 0) break;
                pot += cellW[u];
            }
            pot /= (reach[k] + 3.0);
            all.push_back({k, d, pot});
        }
    }
    sort(all.begin(), all.end(), [](const AInfo& A, const AInfo& B) { return A.pot > B.pot; });
    vector<pair<int, int>> used;
    for (const AInfo& a : all) {
        if ((int)anchors.size() >= limit) break;
        int x = a.cell % W, y = a.cell / W;
        bool skip = false;
        for (auto& p : used) {
            int px = p.first % W, py = p.first / W;
            if (abs(px - x) <= 2 && abs(py - y) <= 2) { skip = true; break; }
        }
        if (skip) continue;
        // reconstruct approach
        vector<int> appr;
        for (int u = a.cell; u != cid(pl[ME].x, pl[ME].y); u = reachPar[u]) {
            if (reachPar[u] < 0) { appr.clear(); break; }
            appr.push_back(reachDir[u]);
        }
        if (appr.empty() && a.cell != cid(pl[ME].x, pl[ME].y)) continue;
        reverse(appr.begin(), appr.end());
        int incoming = appr.empty() ? pl[ME].d : appr.back();
        if (a.dir == (incoming ^ 1)) continue;
        anchors.push_back({appr, a.cell, a.dir});
        used.push_back({a.cell, a.dir});
    }
}

// Cheap prefilter of a hook: value inside its bounding box divided by an estimate
// of the total turn count (approach + two legs + straight-line return).
void addHook(int anchorIdx, int d, int s, int a, int b) {
    int cell = (anchorIdx < 0) ? cid(pl[ME].x, pl[ME].y) : anchors[anchorIdx].cell;
    int x = cell % W, y = cell / W;
    int minx = x, maxx = x, miny = y, maxy = y;
    int len = (anchorIdx < 0) ? 0 : (int)anchors[anchorIdx].appr.size();
    int minThreat = INF;
    int u = cell;
    for (int i = 0; i < a; i++) {
        int v = nbCell(u, d);
        if (v < 0 || trl[v] == ME) return;
        u = v;
        len++;
        x = u % W; y = u / W;
        minx = min(minx, x); maxx = max(maxx, x);
        miny = min(miny, y); maxy = max(maxy, y);
        if (own[u] == ME) { a = i + 1; b = 0; break; }
        if (threat[u] < minThreat) minThreat = threat[u];
    }
    x = u % W; y = u / W;
    for (int i = 0; i < b; i++) {
        int v = nbCell(u, s);
        if (v < 0 || trl[v] == ME) { b = i; break; }
        u = v;
        len++;
        x = u % W; y = u / W;
        minx = min(minx, x); maxx = max(maxx, x);
        miny = min(miny, y); maxy = max(maxy, y);
        if (own[u] == ME) { b = i + 1; break; }
        if (threat[u] < minThreat) minThreat = threat[u];
    }
    int ret = hdist[u];
    if (ret == INF) return;
    len += ret;
    if (len > TMAX - turnNo) return;
    int estMargin = minThreat - len;
    double risk = estMargin >= 1 ? 1.0 : estMargin >= 0 ? 0.5 : estMargin >= -2 ? 0.08 : 0.01;
    double est = (double)rectSum(minx, miny, maxx, maxy) / (len + K_OVERHEAD) * risk;
    cands.push_back({est, anchorIdx, d, s, a, b});
}

// Two-state BFS used for cuts: while we are still inside, movement through our
// land is free; once outside, re-entering our land would close the loop, so it is
// treated as blocked.  Returns dist[] for outside states and the parent links.
int huntDist[MAXS][2], huntPar[MAXS][2], huntDir[MAXS][2], huntParOut[MAXS][2];
int huntStamp = 1;

void huntBFS() {
    huntStamp++;
    if (huntStamp == INT32_MAX) {
        for (int k = 0; k < S; k++) { huntDist[k][0] = huntDist[k][1] = INF; }
        huntStamp = 1;
    }
    for (int k = 0; k < S; k++) huntDist[k][0] = huntDist[k][1] = INF;
    int st = cid(pl[ME].x, pl[ME].y);
    bool startOut = (pl[ME].tl > 0);
    if (startOut) {
        huntDist[st][1] = 0;
    } else {
        huntDist[st][0] = 0;
    }
    int qh = 0, qt = 0;
    int qstate[MAXS * 2];
    qstate[qt++] = st * 2 + (startOut ? 1 : 0);
    while (qh < qt) {
        int code = qstate[qh++];
        int u = code >> 1, out = code & 1;
        int du = huntDist[u][out];
        for (int d = 0; d < 4; d++) {
            if (u == st && d == (pl[ME].d ^ 1)) continue;
            int v = nbCell(u, d);
            if (v < 0 || trl[v] == ME) continue;
            int nout = out;
            if (out == 0) {
                if (own[v] == ME) nout = 0;
                else nout = 1;
            } else {
                if (own[v] == ME) continue;  // would close before the cut
                nout = 1;
            }
            if (huntDist[v][nout] != INF) continue;
            huntDist[v][nout] = du + 1;
            huntPar[v][nout] = u;
            huntParOut[v][nout] = out;
            huntDir[v][nout] = d;
            qstate[qt++] = v * 2 + nout;
        }
    }
}

vector<int> huntPathTo(int target) {
    vector<int> path;
    int state = 1;
    int u = target;
    if (huntDist[u][state] == INF) return path;
    while (huntDist[u][state] > 0) {
        int d = huntDir[u][state];
        int pOut = huntParOut[u][state];
        path.push_back(d);
        u = huntPar[u][state];
        state = pOut;
        if (u == cid(pl[ME].x, pl[ME].y)) break;
    }
    reverse(path.begin(), path.end());
    return path;
}

// ------------------------------------------------------------------ decide

int fallbackMove() {
    int st = cid(pl[ME].x, pl[ME].y);
    int best = -1;
    double bestScore = -1e18;
    bool outside = (pl[ME].tl > 0);
    for (int d = 0; d < 4; d++) {
        if (d == (pl[ME].d ^ 1)) continue;
        int v = nbCell(st, d);
        if (v < 0 || trl[v] == ME) continue;
        double sc = 0;
        if (own[v] == ME) sc += 1000;
        if (dangerHead[v]) sc -= 300;
        if (outside && own[v] == ME) sc += 500;
        if (!outside && hdist[v] < hdist[st]) sc += 20;
        sc += min(threat[v], 40) * 0.5;
        if (sc > bestScore) {
            bestScore = sc;
            best = d;
        }
    }
    if (best < 0) best = pl[ME].d;
    return best;
}

int decide() {
    tStart = chrono::steady_clock::now();
    double budgetEnd = (turnNo == 0) ? 350.0 : BUDGET_MS;

    buildWeights();
    computeSideMask();
    buildPrefix();
    buildEnemyFields();
    buildHomeField();
    buildInsideReach();
    buildRowState();

    for (int e = 0; e < N; e++) {
        if (e == ME) continue;
        enemyCutVal[e] = 0;
        if (enemyOut[e]) continue;
        int enclosedGain = 0;
        int gain = evalEnemyExcursion(e, enclosedGain);
        // denying this excursion is worth the area we would otherwise lose plus a
        // tempo bonus for forcing a respawn
        int imp = 100;
        if (N > 2) {
            int diff = pl[e].area - pl[ME].area;
            imp = 100 + max(-30, min(60, diff / 4));
        }
        // Melee deliberately uses only the enclosed area for the hunt value:
        // with three opponents, over-committing to a chase costs more than the
        // extra trail denial is worth.  Duels use the corrected total.
        int useGain = (N == 2) ? gain : enclosedGain;
        enemyCutVal[e] = (int)(useGain * CUT_SCALE * imp / 100.0) + 100;
    }

    int limit = (N == 2) ? 18 : 16;
    buildAnchors(limit);

    cands.clear();
    cands.reserve(30000);

    int maxA = (turnNo == 0) ? 30 : 34;
    int maxB = (turnNo == 0) ? 22 : 34;
    if (pl[ME].tl > 0) {
        maxA = 24;
        maxB = 20;
    }

    // hooks launched from the current position and from selected boundary anchors
    if (pl[ME].tl == 0) {
        for (int ai = 0; ai < (int)anchors.size(); ai++) {
            int d0 = anchors[ai].outDir;
            for (int a = 1; a <= maxA; a++) {
                for (int si = 0; si < 2; si++) {
                    int s = (d0 < 2) ? (2 + si) : si;
                    for (int b = 0; b <= maxB; b++) {
                        addHook(ai, d0, s, a, b);
                    }
                }
            }
        }
    }
    for (int d0 = 0; d0 < 4; d0++) {
        if (d0 == (pl[ME].d ^ 1)) continue;
        for (int a = 1; a <= maxA; a++) {
            for (int si = 0; si < 2; si++) {
                int s = (d0 < 2) ? (2 + si) : si;
                for (int b = 0; b <= maxB; b++) {
                    addHook(-1, d0, s, a, b);
                }
            }
        }
    }

    // keep the most promising hooks
    int K = min<int>(N == 2 ? K_EVAL : 300, cands.size());
    if (K > 0) {
        nth_element(cands.begin(), cands.begin() + (K - 1), cands.end(),
                    [](const CandRef& A, const CandRef& B) { return A.est > B.est; });
    }

    struct Best {
        Eval ev;
        int move = -1;
        double score = -1e18;
        int tier = -1;
        int margin = -INF;
        bool has = false;
    } best;

    auto betterChoice = [](int tier, int margin, double sc, int btier, int bmargin, double bsc, bool bhas) {
        if (!bhas) return true;
        if (tier != btier) return tier > btier;
        if (tier > 0) return sc > bsc;
        return (margin > bmargin) || (margin == bmargin && sc > bsc);
    };

    auto submit = [&](double sc, int margin, const vector<int>& path, int gain = 0, int T = 0) {
        if (path.empty()) return;
        int m = margin;
        int tier = (m >= 1) ? 2 : (m >= 0) ? 1 : 0;
        if (!betterChoice(tier, m, sc, best.tier, best.margin, best.score, best.has)) return;
        best.tier = tier;
        best.margin = m;
        best.score = sc;
        best.ev.ok = true;
        best.ev.T = T;
        best.ev.gain = gain;
        best.ev.margin = m;
        best.ev.value = sc;
        best.ev.score = sc;
        best.ev.path = path;
        best.move = path[0];
        best.has = true;
    };

    auto consider = [&](const Eval& ev, int move, double stick) {
        if (!ev.ok) return;
        submit(ev.score * stick, ev.margin, ev.path, ev.gain, ev.T);
    };

    // Three-leg hooks, evaluated exactly for all lengths (the family that finds
    // the big "chord" captures which a bounding-box prefilter misses).  In melee
    // the more flexible BFS hooks below are stronger, so this runs in duels only.
    if (N == 2) {
        int legA = (N == 2) ? 26 : 24;
        int legB = (N == 2) ? 26 : 24;
        struct LegBest {
            bool has = false;
            int d1 = 0, a = 0, s = 0, b = 0;
            int tier = -1, margin = -INF;
            double sc = -1e18;
        } legBest;
        double legDeadline = budgetEnd * 0.70;
        for (int d1 = 0; d1 < 4 && elapsedMs() < legDeadline; d1++) {
            if (d1 == (pl[ME].d ^ 1)) continue;
            for (int si = 0; si < 2; si++) {
                int s = (d1 < 2) ? (2 + si) : si;
                for (int a = 1; a <= legA; a++) {
                    for (int b = 0; b <= legB; b++) {
                        LegStat st;
                        if (!simLegs(d1, a, s, b, st, nullptr)) continue;
                        int tier = (st.margin >= 1) ? 2 : (st.margin >= 0) ? 1 : 0;
                        double sc = (double)st.gain / (st.T + K_OVERHEAD);
                        if (betterChoice(tier, st.margin, sc, legBest.tier, legBest.margin, legBest.sc, legBest.has)) {
                            legBest.has = true;
                            legBest.d1 = d1; legBest.a = a; legBest.s = s; legBest.b = b;
                            legBest.tier = tier; legBest.margin = st.margin; legBest.sc = sc;
                        }
                    }
                }
            }
        }
        if (legBest.has) {
            LegStat st;
            vector<int> path;
            if (simLegs(legBest.d1, legBest.a, legBest.s, legBest.b, st, &path) && st.ok && !path.empty()) {
                Eval ev;
                ev.ok = true;
                ev.T = st.T;
                ev.gain = st.gain;
                ev.margin = st.margin;
                ev.value = st.gain;
                ev.score = (double)st.gain / (st.T + K_OVERHEAD);
                ev.path = path;
                submit(ev.score, ev.margin, path, ev.gain, ev.T);
            }
        }
    }

    // continue the committed plan
    if (!planPath.empty()) {
        Eval ev = evaluatePath(planPath, true);
        if (ev.ok) {
            consider(ev, planPath[0], 1.06);
        } else {
            planPath.clear();
        }
    }

    // exact evaluation of the best hooks
    int evaluated = 0;
    for (int i = 0; i < K; i++) {
        if (evaluated > 0 && elapsedMs() > budgetEnd) break;
        const CandRef& c = cands[i];
        vector<int> mv;
        if (c.anchor >= 0) mv = anchors[c.anchor].appr;
        mv.insert(mv.end(), c.a, c.d);
        mv.insert(mv.end(), c.b, c.s);
        Eval ev = evaluatePath(mv, true);
        evaluated++;
        if (ev.ok && !ev.path.empty()) {
            // slight head-on caution for the first step
            double stick = 1.0;
            int v = nbCell(cid(pl[ME].x, pl[ME].y), ev.path[0]);
            if (v >= 0 && dangerHead[v]) stick *= 0.25;
            consider(ev, ev.path[0], stick);
        }
    }

    // hunting: evaluate the best cut target for each opponent
    {
        huntBFS();
        for (int e = 0; e < N && elapsedMs() <= budgetEnd; e++) {
            if (e == ME || enemyOut[e] || pl[e].tl == 0) continue;
            int bestCell = -1;
            double bestRate = 0;
            int maxHunt = (N == 2) ? 30 : 20;
            for (int c = 0; c < S; c++) {
                if (trl[c] != e) continue;
                int d = huntDist[c][1];
                if (d == INF || d < 1 || d > maxHunt) continue;
                if (enemyHomeDist[e] != INF && d > enemyHomeDist[e] + 1) continue;
                int ret = hdist[c];
                if (ret == INF) continue;
                double val = (double)enemyCutVal[e] + 80.0 * pl[e].tl + 150.0;
                double rate = val / (d + ret + 12.0);
                if (rate > bestRate) { bestRate = rate; bestCell = c; }
            }
            if (bestCell < 0) continue;
            vector<int> p = huntPathTo(bestCell);
            if (p.empty()) continue;
            Eval ev = evaluatePath(p, true);
            if (!ev.ok || ev.path.empty()) continue;
            double stick = (ev.margin >= 2 ? 1.0 : ev.margin >= 1 ? 0.95 : 0.6);
            int v = nbCell(cid(pl[ME].x, pl[ME].y), ev.path[0]);
            if (v >= 0 && dangerHead[v]) stick *= 0.25;
            consider(ev, ev.path[0], stick);
        }
    }

    // fallback: if the planner found nothing, stay inside or run home
    if (!best.has) {
        planPath.clear();
#ifdef DBG
        if (turnNo % 10 == 0) cerr << "t" << turnNo << " area " << pl[ME].area << " tl " << pl[ME].tl << " FALLBACK\n";
#endif
        return fallbackMove();
    }

    planPath = best.ev.path;
    if (!planPath.empty()) planPath.erase(planPath.begin());
#ifdef DBG
    if (turnNo % 10 == 0)
        cerr << "t" << turnNo << " area " << pl[ME].area << " tl " << pl[ME].tl
             << " gain " << best.ev.gain << " T " << best.ev.T << " margin " << best.ev.margin
             << " tier " << best.tier << " cands " << cands.size() << " K " << K << "\n";
#endif
    return best.move;
}

int main() {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    string tok;
    if (!(cin >> tok >> W >> H >> TMAX >> N >> ME >> MOVE_MS_LIMIT >> INIT_MS_LIMIT)) return 0;
    S = W * H;
    for (int i = 0; i < N; i++) {
        int id, x, y;
        cin >> tok >> id >> x >> y;
        spawnX[id] = x;
        spawnY[id] = y;
    }
    for (int k = 0; k < S; k++) {
        own[k] = -1;
        trl[k] = -1;
        prot[k] = -1;
    }
    for (int i = 0; i < N; i++) {
        for (int y = spawnY[i] - 1; y <= spawnY[i] + 1; y++)
            for (int x = spawnX[i] - 1; x <= spawnX[i] + 1; x++)
                if (inb(x, y)) prot[cid(x, y)] = i;
    }
    for (int i = 0; i < 4; i++) {
        lastX[i] = lastY[i] = -1;
        enemyOut[i] = 0;
        enemyHomeDist[i] = INF;
        enemyCutVal[i] = 0;
    }
    for (int k = 0; k < S; k++) {
        trailMark[k] = 0;
        seenMark[k] = 0;
        huntDist[k][0] = huntDist[k][1] = INF;
    }

    while (readState()) {
        int d = decide();
        if (d < 0 || d > 3) d = pl[ME].d;
        cout << turnNo << ' ' << DC[d] << '\n' << flush;
    }
    return 0;
}
