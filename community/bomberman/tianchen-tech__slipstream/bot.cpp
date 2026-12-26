// Slipstream / 回潮 — simultaneous-action planning for the public arena.
// Adapted from leinamida/星跃八代 (community/bomberman/leinamida__xingyue-v8)
// at meow-ai-arena 9ec935f4e0b0c40439e2c014278ff46d8bddddec. MIT.
// New: two-perspective planning, calibrated counterplay and tactical pressure.
// Original attribution follows.
// 星跃八代 · 概率决策与滚动博弈。
// MIT, see ../LICENSE. This file uses only current public state, never replay identifiers.
// Derived from 星跃二代 and bomberman/bots/gpt-6-astra.cpp, commit c82243dacb86d62c3570a0054a05b5e7e0b33bef.
// Copyright (c) 2026 meow-ai-arena contributors. MIT, see ../LICENSE.


// ---- 八代/core/protocol.hpp ----

// 裁判协议。逐帧读取公共状态，输出时只写回合、方向和放置请求。

// ---- 八代/core/state.hpp ----

// 规则、棋盘、跨回合历史与定长存储。所有模块编入同一翻译单元。
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cerrno>
#include <utility>
#include <cstdio>

namespace xy {
using std::abs;
using std::array;
using std::clamp;
using std::exp;
using std::fill;
using std::fill_n;
using std::find;
using std::log;
using std::max;
using std::min;
using std::pair;
using std::sort;
using std::swap;
using std::swap_ranges;
namespace chrono = std::chrono;

// 格子以 y * N + x 编号。CMAX、PMAX 是容量，HH 是预报步数上限。
constexpr int CMAX = 25 * 25;
constexpr int PMAX = 10;
constexpr int HH = 12;
constexpr int INF = 10000;
constexpr int WORDS = (CMAX + 63) / 64;
constexpr int ACTIONS = 10; // 五种移动 × 两种放置选择
constexpr char DIR[] = "UDLRS";
using Clock = chrono::steady_clock;

// 规则在 INIT 时固定，T 为即将执行的动作编号。
// C = N*N，W 为当前位集长度。EXTINCTION 取规则截止和实际封场中较早的时刻。
int N, P, ME, T, LIMIT, FUSE, RANGE, CAP, FIRE, SHRINK, EVERY, C, EXTINCTION, W;
int16_t nb[CMAX][5];
int edge[CMAX], collapse[CMAX];
static int16_t diamond[CMAX * 2 + 1]; // signed displacement -> shell rank

template <class A, int Capacity> struct List {
    A items[Capacity];
    int n = 0;

    A* begin() { return items; }

    A* end() { return items + n; }

    const A* begin() const { return items; }

    const A* end() const { return items + n; }

    int size() const { return n; }

    bool empty() const { return !n; }

    void clear() { n = 0; }

    void resize(int m) {
        if (unsigned(m) > Capacity) {
            __builtin_trap();
        }
        n = m;
    }

    void push_back(A v) {
        if (n == Capacity) {
            __builtin_trap();
        }
        items[n++] = v;
    }

    A& operator[](int i) { return items[i]; }

    const A& operator[](int i) const { return items[i]; }
};

struct Player {
    int c = 0, alive = 0, death = -1;
    double kills = 0;
};

// Packed board indices and times fit in 10 bits (including time -1 for input bombs).
struct Bomb {
    int16_t owner, c, at, born;
    Bomb() = default;

    Bomb(int i, int cell, int tick, int bornAt) : owner(i), c(cell), at(tick), born(bornAt) {}
};

struct Flame {
    int16_t c, end;
};

struct Source {
    int16_t c, owner, end;
};

// d 按 DIR 编码，4 表示原地。b 为本步放置请求，val 仅用于搜索内部比较。
struct Decision {
    int d = 4, b = 0;
    double val = -1e100;
};

// 一个进程只负责一场。位置、道具与地图由 TURN 逐帧覆盖。
List<Player, PMAX> ps;
// 20 existing bombs plus at most 10 hypothetical simultaneous placements.
using Bombs = List<Bomb, 32>;
Bombs bombs;
List<Flame, CMAX> flames;
List<Source, CMAX * PMAX> sources;
List<int16_t, CMAX> active;
array<char, CMAX> board;

// 导航评估会重写所有工作数组。visits 与下方动作历史跨回合保留。
array<double, CMAX> visits{}, central{}, field{}, boxvalue{}, tunnelRisk{};
array<int, CMAX> distme{}, enemyDist{}, degree{};
double accessibleCenter;
int targetDepth, freeDepth, anchorCount;
int previousCell[PMAX], lastMove[PMAX], aliveCount;
int lastOrigin = -1, lastRequested = 4, blockedCell = -1, blockStreak = 0;
Clock::time_point collisionDeadline;
bool predicting = false;
uint64_t rng = 0x123456789abcdefULL;

double noise() {
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return (rng & 65535) / 65535.0;
}

int layer(int t) {
    return t < SHRINK ? 0 : 1 + (t - SHRINK) / EVERY;
}

bool canBomb(int id) {
    int n = 0;
    for (auto b : bombs) {
        if (collapse[b.c] <= T) {
            continue;
        }
        if (b.c == ps[id].c) {
            return false;
        }
        if (b.owner == id) {
            n++;
        }
    }
    return n < CAP;
}

inline int manhattan(int a, int b) {
    return abs(a % N - b % N) + abs(a / N - b / N);
}

inline int directionTo(int c, int z) {
    for (int d = 0; d < 4; d++) {
        if (nb[c][d] == z) {
            return d;
        }
    }
    return 4;
}

inline bool occupiedByRival(int z) {
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive && ps[i].c == z) {
            return true;
        }
    }
    return false;
}

inline int myCell() {
    return ps[ME].c;
}

inline int countSurvivors() {
    int total = 0;
    for (const auto& player : ps) {
        total += player.alive;
    }
    return total;
}
} // namespace xy

namespace xy {
struct Input {
    int next() { return std::getchar(); }

    int first() {
        int c = next();
        while (c >= 0 && c <= 32) {
            c = next();
        }
        return c;
    }

    bool token(const char* word) {
        int c = first();
        while (*word) {
            if (c != *word++) {
                return false;
            }
            c = next();
        }
        return c <= 32;
    }

    int number() {
        int c = first();
        bool neg = c == '-';
        if (neg) {
            c = next();
        }
        int x = 0;
        while (unsigned(c - '0') < 10) {
            x = x * 10 + c - '0';
            c = next();
        }
        return neg ? -x : x;
    }
} input;

bool initGame() {
    if (!input.token("INIT")) {
        return false;
    }
    N = input.number();
    P = input.number();
    ME = input.number();
    LIMIT = input.number();
    FUSE = input.number();
    RANGE = input.number();
    CAP = input.number();
    FIRE = input.number();
    SHRINK = input.number();
    EVERY = input.number();
    if (N < 13 || N > 25 || !(N & 1) || P < 2 || P > PMAX || ME < 0 || ME >= P || CAP != 2 ||
        FIRE != 2 || RANGE != 3 || FUSE != 4 || EVERY <= 0) {
        return false;
    }
    W = (N * N + 63) >> 6;
    int rank = 0;
    for (int k = 0; k <= 6; k++) {
        for (int y = -k; y <= k; y++) {
            for (int x = -k; x <= k; x++) {
                if (abs(x) + abs(y) == k) {
                    diamond[y * N + x + CMAX] = rank++;
                }
            }
        }
    }
    C = N * N;
    ps.resize(P);
    fill(previousCell, previousCell + PMAX, -1);
    fill(lastMove, lastMove + PMAX, 4);
    for (int y = 0; y < N; y++) {
        for (int x = 0; x < N; x++) {
            int c = y * N + x;
            edge[c] = min({x, y, N - 1 - x, N - 1 - y});
            collapse[c] = edge[c] ? SHRINK + (edge[c] - 1) * EVERY : 0;
            nb[c][0] = y ? c - N : -1;
            nb[c][1] = y + 1 < N ? c + N : -1;
            nb[c][2] = x ? c - 1 : -1;
            nb[c][3] = x + 1 < N ? c + 1 : -1;
            nb[c][4] = c;
        }
    }
    rng ^= (uint64_t)(ME + 1) * 0x9e3779b97f4a7c15ULL;
    int deepest = N / 2;
    if (deepest % 2 == 0) {
        deepest--;
    }
    EXTINCTION = min(LIMIT, SHRINK + (deepest - 1) * EVERY);

    return true;
}

bool readState() {
    auto& r = input;
    if (!r.token("TURN")) {
        return false;
    }
    T = r.number();
    if (!r.token("BOARD")) {
        return false;
    }
    for (int y = 0; y < N; y++) {
        board[y * N] = char(r.first());
        for (int x = 1; x < N; x++) {
            board[y * N + x] = char(r.next());
        }
    }
    for (int i = 0; i < P; i++) {
        if (!r.token("P")) {
            return false;
        }
        int id = r.number(), x = r.number(), y = r.number();
        if (unsigned(id) >= unsigned(P)) {
            return false;
        }
        ps[id].c = y * N + x;
        ps[id].alive = r.number();
    }
    if (!r.token("BOMBS")) {
        return false;
    }
    int k = r.number();
    if (unsigned(k) > 20) {
        return false;
    }
    bombs.resize(k);
    for (auto& b : bombs) {
        if (!r.token("B")) {
            return false;
        }
        int id = r.number(), x = r.number(), y = r.number();
        b = {id, y * N + x, r.number(), T - 1};
    }
    if (!r.token("FLAMES")) {
        return false;
    }
    k = r.number();
    if (unsigned(k) > CMAX) {
        return false;
    }
    flames.resize(k);
    for (auto& f : flames) {
        if (!r.token("F")) {
            return false;
        }
        int x = r.number(), y = r.number();
        f.c = y * N + x;
        f.end = r.number();
    }
    if (!r.token("STATUS") || r.number() != P) {
        return false;
    }
    for (int i = 0; i < P; i++) {
        if (!r.token("S")) {
            return false;
        }
        int id = r.number();
        if (unsigned(id) >= unsigned(P)) {
            return false;
        }
        ps[id].death = r.number();
        int a = r.number(), b = r.number();
        ps[id].kills = double(a) / b;
    }
    if (!r.token("SOURCES")) {
        return false;
    }
    k = r.number();
    if (unsigned(k) > CMAX * PMAX) {
        return false;
    }
    sources.resize(k);
    for (auto& s : sources) {
        if (!r.token("O")) {
            return false;
        }
        int x = r.number(), y = r.number();
        s.c = y * N + x;
        s.owner = r.number();
        s.end = r.number();
    }
    return r.token("END");
}

bool reply(Decision v) {
    char buf[18];
    int t = T, i = 10;
    do {
        buf[--i] = char('0' + t % 10);
        t /= 10;
    } while (t);
    buf[10] = ' ';
    buf[11] = DIR[v.d];
    buf[12] = ' ';
    buf[13] = char('0' + v.b);
    buf[14] = '\n';
    return std::fwrite(buf+i,1,15-i,stdout)==size_t(15-i) && std::fflush(stdout)==0;
}
} // namespace xy

// ---- 八代/decision.hpp ----

// 整步调度。先生成基准动作，再视地形、场上人数和余下时间修正候选。

// ---- 八代/multi/cross_end.hpp ----

// 十字残局的让路与争中，以及缩圈前的即时胜负验证。

// ---- 八代/multi/cross.hpp ----

// 十字地图的争中、堵口与可达性。left 为距离十字成形的步数，gap 为对手领先的击杀份额。

// ---- 八代/policy/reserve.hpp ----

// 预测争格成功与受阻时的安全余量，并处理收缩为十字形的地图。

// ---- 八代/core/forecast.hpp ----

// 按回合预报通行与危险，逆推可存活格，再按第一步统计后续可达区域。

namespace xy {
// Each layer is at most ten 64-bit words. Permanent boundary walls kill
// horizontal wraparound. A wait stays legal on the bomb already underfoot.
struct Bits {
    uint64_t v[WORDS]{};

    bool operator[](int c) const { return (v[c >> 6] >> (c & 63)) & 1; }

    void add(int c) { v[c >> 6] |= 1ULL << (c & 63); }

    void erase(int c) { v[c >> 6] &= ~(1ULL << (c & 63)); }

    template <class F> void each(F op) const {
        for (int i = 0; i < W; i++) {
            for (uint64_t x = v[i]; x; x &= x - 1) {
                op(i * 64 + __builtin_ctzll(x));
            }
        }
    }

    // Input has already been intersected with the current playable floor.
    uint64_t adjacent(int j) const {
        uint64_t m = v[j], a = j ? v[j - 1] : 0, b = j + 1 < W ? v[j + 1] : 0;
        return (m << 1) | (m >> 1) | (m << N) | (m >> N) | (a >> 63) | (b << 63) | (a >> (64 - N)) |
               (b << (64 - N));
    }

    int count() const {
        int n = 0;
        for (int j = 0; j < W; j++) {
            n += __builtin_popcountll(v[j]);
        }
        return n;
    }
};

static Bits solid[HH], crates, residue;

void prepareTurn() {
    active.clear();
    crates = {};
    residue = {};
    solid[0] = {};
    for (int c = 0; c < C; c++) {
        if (board[c] != '#') {
            active.push_back(c);
            if (board[c] == '+') {
                crates.add(c);
            }
            if (collapse[c] > T) {
                solid[0].add(c);
            }
        }
    }
    for (int k = 1; k < HH; k++) {
        solid[k] = solid[k - 1];
        if (layer(T + k) != layer(T + k - 1)) {
            for (int c : active) {
                if (collapse[c] == T + k) {
                    solid[k].erase(c);
                }
            }
        }
    }
    for (auto f : flames) {
        if (f.end >= T) {
            residue.add(f.c);
        }
    }
}

// Only a collision game needs damage attribution. It finishes before another
// attributed forecast is built. The other forecasts contain no owner planes.
static uint16_t attribution[HH][CMAX];

struct Forecast {
    int h;
    Bits open[HH], occupied[HH], safe[HH], good[HH + 1];
    int16_t destroyed[CMAX];
    int dangerEnd = 0;
    static inline auto& owners = attribution;

    Forecast(const Bombs& in, int horizon = HH, bool provenance = false)
        : h(max(1, min({horizon, LIMIT - T, EXTINCTION - T}))) {
        fill_n(destroyed, C, INF);
        Bits boxes = crates, old = residue;
        if (provenance) {
            memset(attribution, 0, h * sizeof(attribution[0]));
            for (auto s : sources) {
                if (s.end >= T && solid[0][s.c]) {
                    attribution[0][s.c] |= uint16_t(1u << s.owner);
                }
            }
        }
        // At a turn boundary all pre-existing fire expires this turn. New fire
        // lasts exactly two turns. Every chain tests one frozen obstacle mask.
        uint32_t live = in.size() == 32 ? ~0u : (1u << in.size()) - 1;
        uint8_t at[CMAX];
        for (int k = 0; k < h; k++) {
            int now = T + k;
            const Bits& valid = solid[k];
            for (int j = 0; j < W; j++) {
                open[k].v[j] = valid.v[j] & ~boxes.v[j];
            }
            uint32_t todo = 0;
            for (uint32_t u = live; u; u &= u - 1) {
                int i = __builtin_ctz(u);
                auto b = in[i];
                if (!valid[b.c]) {
                    live &= ~(1u << i);
                    continue;
                }
                if (b.born > now) {
                    continue;
                }
                occupied[k].add(b.c);
                at[b.c] = i;
                if (b.at <= now || old[b.c]) {
                    todo |= 1u << i;
                }
            }
            Bits hit;
            uint32_t gone = 0;
            auto mark = [&](int z, unsigned owner) {
                hit.add(z);
                if (provenance) {
                    attribution[k][z] |= owner;
                    if (k + 1 < h && solid[k + 1][z]) {
                        attribution[k + 1][z] |= owner;
                    }
                }
            };
            while (todo) {
                int i = __builtin_ctz(todo);
                todo &= todo - 1;
                gone |= 1u << i;
                int c = in[i].c;
                unsigned owner = 1u << in[i].owner;
                mark(c, owner);
                for (int d = 0; d < 4; d++) {
                    int z = c;
                    for (int r = 0; r < 3; r++) {
                        z = nb[z][d];
                        if (!valid[z]) {
                            break;
                        }
                        mark(z, owner);
                        if (boxes[z]) {
                            destroyed[z] = k;
                            break;
                        }
                        if (occupied[k][z]) {
                            todo |= (1u << at[z]) & ~gone;
                            break;
                        }
                    }
                }
            }
            live &= ~gone;
            for (int j = 0; j < W; j++) {
                safe[k].v[j] = open[k].v[j] & ~(hit.v[j] | old.v[j]);
                boxes.v[j] &= ~hit.v[j];
            }
            if (gone) {
                dangerEnd = k + 2;
            }
            old = hit;
        }
        if (!flames.empty()) {
            dangerEnd = max(1, dangerEnd);
        }
        for (int k = 0; k < h; k++) {
            if (T + k >= SHRINK && (T + k - SHRINK) % EVERY == 0) {
                dangerEnd = max(dangerEnd, k + 1);
            }
        }
        // On the last layer a newly opened box still burns; it cannot be reached.
        good[h] = open[h - 1];
        rebuildGood();
    }

    int dest(int k, int c, int d) const {
        int z = nb[c][d];
        return z >= 0 && open[k][z] && !occupied[k][z] ? z : c;
    }

    void intersect(const Forecast& f) {
        for (int k = 0; k < h; k++) {
            for (int j = 0; j < W; j++) {
                safe[k].v[j] &= f.safe[k].v[j];
                open[k].v[j] &= f.open[k].v[j];
                occupied[k].v[j] |= f.occupied[k].v[j];
            }
        }
    }

    void rebuildGood() {
        for (int k = h - 1; k >= 0; k--) {
            Bits movable;
            for (int j = 0; j < W; j++) {
                uint64_t a = safe[k].v[j] & good[k + 1].v[j];
                good[k].v[j] = a;
                movable.v[j] = a & ~occupied[k].v[j];
            }
            for (int j = 0; j < W; j++) {
                good[k].v[j] |= open[k].v[j] & movable.adjacent(j);
            }
        }
    }
};

struct Reach {
    int life[5]{}, count[5]{}, width[5]{};
    int counts[HH][5]{};
    double utility[5];
    int total = 0, mask = 0;

    Reach() {
        fill_n(utility, 5, -1e6);
        fill_n(width, 5, INF);
    }
};

// Forward reachability is independent for each first landing. Equal first
// landings share every future set, including blocked moves equivalent to S.
Reach reach(const Forecast& f, int start, bool utility = false) {
    Reach r;
    if (!f.open[0][start]) {
        if (f.h > 1) {
            fill_n(r.width, 5, 0);
        }
        return r;
    }
    Bits all;
    int seen[5];
    for (int d = 0; d < 5; d++) {
        int z = seen[d] = f.dest(0, start, d), same = 0;
        while (seen[same] != z) {
            ++same;
        }
        if (same < d) {
            r.life[d] = r.life[same];
            r.count[d] = r.count[same];
            r.width[d] = r.width[same];
            for (int k = 0; k < f.h; k++) {
                r.counts[k][d] = r.counts[k][same];
            }
            r.utility[d] = r.utility[same];
        } else {
            if (f.safe[0][z]) {
                Bits sets[2];
                sets[0].add(z);
                r.life[d] = 1;
                r.counts[0][d] = f.good[1][z];
                for (int k = 1; k < f.h; k++) {
                    Bits &from = sets[(k - 1) & 1], &to = sets[k & 1];
                    uint64_t live = 0;
                    int count = 0;
                    for (int j = 0; j < W; j++) {
                        from.v[j] &= f.open[k].v[j];
                    }
                    for (int j = 0; j < W; j++) {
                        uint64_t m =
                            (from.v[j] | (from.adjacent(j) & ~f.occupied[k].v[j])) & f.safe[k].v[j];
                        live |= (to.v[j] = m);
                        count += __builtin_popcountll(m & f.good[k + 1].v[j]);
                    }
                    if (!live) {
                        break;
                    }
                    r.life[d] = k + 1;
                    r.counts[k][d] = count;
                }
                if (r.life[d] == f.h) {
                    const auto& last = sets[(f.h - 1) & 1];
                    r.count[d] = last.count();
                    for (int j = 0; j < W; j++) {
                        all.v[j] |= last.v[j];
                    }
                    if (utility) {
                        last.each([&](int c) {
                            r.utility[d] =
                                max(r.utility[d], field[c] > -1e5 ? field[c] : -.4 * central[c]);
                        });
                    }
                }
            }
            for (int k = 1; k < min(7, f.h); k++) {
                r.width[d] = min(r.width[d], r.counts[k][d]);
            }
        }
        if (r.count[d]) {
            r.mask |= 1 << d;
        }
    }
    r.total = all.count();
    return r;
}

// Positions are stored just BEFORE each action. Shrink precedes movement;
// only entry, not waiting, is forbidden on an occupied square.
Bits advanceCells(const Forecast& f, Bits a, int k, bool living = true) {
    Bits b;
    for (int w = 0; w < W; w++) {
        a.v[w] &= f.open[k].v[w];
    }
    for (int w = 0; w < W; w++) {
        b.v[w] = a.v[w] | (a.adjacent(w) & f.open[k].v[w] & ~f.occupied[k].v[w]);
        if (living) {
            b.v[w] &= f.safe[k].v[w];
        }
    }
    return b;
}
} // namespace xy

namespace xy::Stage {
inline int crossIn() {
    return EXTINCTION - 2 * EVERY - T;
}

inline int centerDist(int c) {
    return manhattan(c, C / 2);
}

inline bool cross() {
    return (N & 3) == 3;
}

// 3 为内环四角，2 为内环四条边，1 为外围通道，0 为其余位置。
inline int ringPosition(int c) {
    int x = abs(c % N - N / 2), y = abs(c / N - N / 2);
    return (x == 1 && y == 1) ? 3 : x + y == 1 ? 2 : max(x, y) == 2 ? 1 : 0;
}

inline int toCenter(int c) {
    return directionTo(c, C / 2);
}

// Live contenders include opponents who will die after blocking us.
// Do not filter their final target by safety until *after* the collision.
// For a fixed placement schedule, an attempted move to a threatened
// square might leave us at its origin. An adversary can spend one delay
// on any one such step. In a guaranteed line BOTH successors must live.
inline bool approach() {
    return cross() && crossIn() > 0 && crossIn() <= EVERY;
}

// There is only one hub. When the board is down to the 5 x 5 ring,
// keeping a claim on the hub costs nothing in a quiet turn. In
// particular, a blocked claim denies it to another player. The generic
// rule to break a stalemate by leaving is harmful on this square.
bool claim(const Forecast& f, int me, Decision& result) {
    if (!approach() || !f.open[0][me] || centerDist(me) > 1) {
        return false;
    }
    const int hub = C / 2;
    if (f.occupied[0][hub] || !f.good[0][me]) {
        return false;
    }
    // Check both success and failure up to the end of all known flames.
    // The same rule also handles a currently vacant hub with multiple
    // contenders. A runner already on the hub need not check a second cell.
    for (int k = 0; k < min(f.h, crossIn()); k++) {
        if (!f.safe[k][hub] || !f.safe[k][me]) {
            return false;
        }
    }
    if (me == hub) {
        result = {4, 0, 0};
        return true;
    }
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive && ps[i].c == hub) {
            // No amount of claiming can dislodge a player who simply waits.
            // Explore a forcing move only if a detour still fits before shrink.
            if (crossIn() >= 9 && canBomb(ME) && previousCell[i] == hub) {
                return false;
            }
        }
    }
    result = {toCenter(me), 0, 0};
    return true;
}

struct Reserve {
    Bits possible[HH];
    int8_t grade[5]{};
    float route[5]{};

    Reserve(const Forecast& f, int me, bool routes = true) {
        Bits src;
        for (int i = 0; i < P; i++) {
            if (i != ME && ps[i].alive) {
                src.add(ps[i].c);
            }
        }
        const bool sprint = approach();
        for (int k = 0; k < f.h; k++) {
            for (int j = 0; j < W; j++) {
                src.v[j] &= f.open[k].v[j];
            }
            for (int j = 0; j < W; j++) {
                possible[k].v[j] = src.v[j] | (src.adjacent(j) & f.open[k].v[j] & ~f.occupied[k].v[j]);
            }
            for (int j = 0; j < W; j++) {
                src.v[j] = possible[k].v[j] & f.safe[k].v[j];
            }
        }
        // Safe even with one obstruction / safe under repeated obstructions.
        Bits one = f.good[f.h], many = one;
        for (int k = f.h - 1; k > 0; k--) {
            Bits a, b, ua, ub, lo, hi;
            for (int j = 0; j < W; j++) {
                auto m = f.safe[k].v[j] & ~f.occupied[k].v[j];
                a.v[j] = one.v[j] & m;
                b.v[j] = many.v[j] & m;
                ua.v[j] = a.v[j] & ~possible[k].v[j];
                ub.v[j] = b.v[j] & ~possible[k].v[j];
            }
            for (int j = 0; j < W; j++) {
                auto s = f.safe[k].v[j];
                lo.v[j] = (one.v[j] & s) | (f.open[k].v[j] & ua.adjacent(j)) |
                          (f.good[k + 1].v[j] & s & a.adjacent(j));
                // Against arbitrarily many delays, a contested step is useful for
                // survival only when waiting here is itself a winning action.
                hi.v[j] = (many.v[j] & s) | (f.open[k].v[j] & ub.adjacent(j));
            }
            one = lo;
            many = hi;
        }
        for (int d = 0; d <= 4; d++) {
            int z = f.dest(0, me, d);
            bool block = z != me && possible[0][z];
            if (!f.open[0][me] || !f.safe[0][z] || !f.good[1][z]) {
                continue;
            }
            grade[d] = 1;
            if (one[z] && (!block || (f.safe[0][me] && f.good[1][me]))) {
                grade[d] = 2;
            }
            if (many[z] && (!block || (f.safe[0][me] && many[me]))) {
                grade[d] = 3;
            }
        }
        if (sprint && routes) {
            race(f, me);
        }
    }

    // Backward values for a timed rendezvous. At the beginning of the
    // five-square phase a player already on the hub acts before anyone
    // can move onto it. Arriving on the preceding turn matters.
    void race(const Forecast& f, int me) {
        float dp[2][CMAX]{};
        const int cut = crossIn(), h = min(f.h, max(1, cut));
        for (int c : active) {
            dp[h & 1][c] = c == C / 2 ? 48.f : centerDist(c) == 1 ? 14.f : 0.f;
        }
        for (int k = h - 1; k >= 0; k--) {
            auto &cur = dp[k & 1], &next = dp[(k + 1) & 1];
            for (int c : active) {
                if (!f.open[k][c] || (!k && c != me)) {
                    cur[c] = -200;
                    continue;
                }
                auto merit = [&](int z) {
                    if (!f.safe[k][z] || !f.good[k + 1][z]) {
                        return -200.f;
                    }
                    int r = centerDist(z);
                    return .88f * next[z] + (r == 0 ? 12.f : r == 1 ? 4.f : -1.4f * (r - 1));
                };
                float best = -200, wait = merit(c);
                for (int d = 0; d < 5; d++) {
                    int z = f.dest(k, c, d);
                    if (z == c && d != 4) {
                        continue;
                    }
                    float v = merit(z);
                    if (c != z && possible[k][z] && v > -199) {
                        float jam = k ? .24f : .40f;
                        if (!k) {
                            for (int i = 0; i < P; i++) {
                                if (i != ME && ps[i].alive && ps[i].c == z) {
                                    jam = .61f;
                                }
                            }
                        }
                        v -= jam * max(0.f, v - wait);
                    }
                    if (!k) {
                        route[d] = v;
                    }
                    best = max(best, v);
                }
                cur[c] = best;
            }
        }
    }

    double bias(int d, int place, const Forecast& f, int me) {
        const int left = crossIn();
        const bool rush = approach();
        double v = 0;
        if (grade[d] == 1) {
            v -= place ? 112 : 82;
        }
        if (grade[d] == 2) {
            v -= place ? 6 : 3;
        }
        if (rush) {
            // Avoid clearing the hub ourselves just as the board contracts.
            v += (left <= HH ? 2.7 : 1.95) * route[d];
            int z = f.dest(0, me, d);
            if (place) {
                // A radius-one arm has a seven-move detour back through
                // the outer ring. Keep two spare turns and an actual fallback
                // under obstruction. Do not open the hub if we already own it.
                bool guard = false;
                for (int i = 0; i < P; i++) {
                    if (i != ME && ps[i].alive && ps[i].c == C / 2 && previousCell[i] == C / 2) {
                        guard = true;
                    }
                }
                if (guard && left >= 9 && centerDist(me) <= 2 && grade[d] >= 2 && f.open[FUSE][C / 2] &&
                    !f.safe[FUSE][C / 2] && f.safe[0][me] && !f.occupied[0][C / 2] && z != C / 2) {
                    v += left >= 12 ? 245. : 175.;
                } else {
                    v -= centerDist(me) <= 1 ? 360. : 70.;
                }
            }
            if (grade[d] == 1) {
                v -= 210.;
            }
            if (grade[d] == 2 && left >= 6) {
                v -= 16.;
            }
            if (left <= 8 && z == C / 2 && grade[d] >= 2) {
                v += 100.;
            }
            if (left <= 6 && centerDist(z) == 1) {
                v += 20.;
            }
        }
        return v;
    }
};

// Enumerate all placement subsets of the nearest three threats. A worst
// outcome can require exactly two simultaneous drops: a third one can
// actually block a ray. Testing only individual rivals and "everyone"
// misses this. For each schedule ask how much disruption a route tolerates.
void joint(const Bombs& initial, const Forecast& f, int me, double* scores) {
    if (aliveCount < 3 || enemyDist[me] > 5 || f.h < 3) {
        return;
    }
    int who[3], cnt = 0;
    for (int r = 1; r <= 6 && cnt < 3; r++) {
        for (int i = 0; i < P && cnt < 3; i++) {
            if (i != ME && ps[i].alive && distme[ps[i].c] == r && f.open[0][ps[i].c] && canBomb(i)) {
                who[cnt++] = i;
            }
        }
    }
    if (!cnt) {
        return;
    }
    double sum[5]{}, worst[5]{}, norm = 0;
    for (int mask = 1; mask < (1 << cnt); mask++) {
        auto volley = initial;
        double weight = 1.;
        for (int j = 0; j < cnt; j++) {
            if (mask & (1 << j)) {
                auto p = who[j];
                volley.push_back({p, ps[p].c, T + FUSE, T});
                weight *= .74 - .06 * distme[ps[p].c];
            }
        }
        Forecast x(volley, HH);
        Reserve trial(x, me, false);
        // Self-trapping placements are less likely but still legal.
        for (int j = 0; j < cnt; j++) {
            if ((mask & (1 << j)) && !x.good[0][ps[who[j]].c]) {
                weight *= .48;
            }
        }
        for (int j = 0; j < 5; j++) {
            double loss = trial.grade[j] == 0   ? 240
                          : trial.grade[j] == 1 ? 60
                          : trial.grade[j] == 2 ? 5
                                                : 0;
            sum[j] += weight * loss;
            worst[j] = max(worst[j], weight * loss);
        }
        norm += weight;
    }
    for (int j = 0; j < 5; j++) {
        scores[j] -= .66 * worst[j] + .34 * sum[j] / max(.6, norm);
    }
}

// In a dry five-cell cross the hub controls every spoke. Once the hub
// is occupied by our bomb no spoke can enter, even if the owner moves.
// An empty spoke is a unique uncontested exit for the owner. Every other
// arm bomb stops at the hub, so it cannot claim our death in that exit.
bool finish(const Forecast& f, int me, Decision& result) {
    if (!cross() || !f.open[0][me]) {
        return false;
    }
    int left = crossIn(), until = left + EVERY, hub = C / 2;
    if (left > 4 || until <= 0 || board[hub] != '.' || centerDist(me) > 1) {
        return false;
    }
    int occupied = 0, empty = -1, enemy = -1;
    bool rivalAtHub = false;
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive && f.open[0][ps[i].c]) {
            if (centerDist(ps[i].c) <= 1) {
                occupied++;
                enemy = i;
                rivalAtHub |= ps[i].c == hub;
            }
        }
    }
    if (me == hub) {
        bool own = false;
        for (auto b : bombs) {
            if (b.c == hub && b.owner == ME) {
                own = true;
            }
        }
        for (int d = 0; d < 4; d++) {
            int z = f.dest(0, me, d);
            if (z == me) {
                continue;
            }
            bool taken = false;
            for (int i = 0; i < P; i++) {
                if (i != ME && ps[i].alive && ps[i].c == z) {
                    taken = true;
                }
            }
            if (!taken) {
                empty = d;
                break;
            }
        }
        if (left <= 0) {
            if (until <= FUSE && !own && f.safe[0][me] && f.good[1][me]) {
                result = {4, 0, 0};
                return true;
            }
            // Against a single player on one arm we can wait until the
            // incoming line actually fires, then take a perpendicular arm.
            // This wins a full survival point rather than a half-point kill.
            if (!own && occupied <= 1 && !f.occupied[0][hub]) {
                if (f.safe[0][hub]) {
                    result = {4, 0, 0};
                    return true;
                }
                for (int j = 0; j < 4; j++) {
                    int z = f.dest(0, me, j);
                    if (z != me && f.safe[0][z] && (!occupied || z != ps[enemy].c)) {
                        result = {j, 0, 0};
                        return true;
                    }
                }
            }
            if ((own || canBomb(ME)) && until > FUSE && occupied) {
                result = {empty >= 0 ? empty : 4, int(!own), 0};
                return true;
            }
        } else {
            // A centre blast on the previous turn can kill us before players
            // outside the cross are removed. Require the full prefix to live.
            bool safe = true;
            for (int k = 0; k < left; k++) {
                safe &= f.safe[k][me];
            }
            // Postpone the commitment until we know who will survive shrink.
            if (safe) {
                result = {4, 0, 0};
                return true;
            }
        }
    } else if (left <= 0) {
        int d = toCenter(me);
        if (f.occupied[0][hub]) {
            // If the centre is sealed we cannot escape. An arm blast can still
            // get credit on its owner if the centre remains occupied.
            result = {d, int(canBomb(ME) && rivalAtHub), 0};
            return true;
        }
        if (!f.safe[0][hub] && f.safe[0][me]) {
            result = {4, 0, 0};
            return true;
        }
        if (occupied == 1 && until == 2 && !rivalAtHub && enemy >= 0 &&
            ps[enemy].kills > ps[ME].kills + 1e-6) {
            result = {4, 0, 0};
            return true;
        }
        bool counter = false;
        for (auto b : bombs) {
            if (f.open[0][b.c] && b.at < until + T && centerDist(b.c) == 1 && b.c + me == 2 * hub) {
                counter = true;
            }
        }
        // On the last possible firing turn a lone opposite player
        // cannot move sideways through a contested hub. If already
        // leading, preserve the score instead of inviting the exchange.
        if (occupied == 1 && until == FUSE + 1 && enemy >= 0 && ps[enemy].c + me == 2 * hub &&
            ps[enemy].kills >= ps[ME].kills - 1e-6 && !f.occupied[0][hub]) {
            counter = true;
        }
        result = {d, int(counter && canBomb(ME)), 0};
        return true;
    } else {
        // Moving onto an uncontested centre this turn secures the initiative.
        int d = toCenter(me);
        bool good = f.dest(0, me, d) == hub;
        for (int k = 0; k < left; k++) {
            good &= f.safe[k][hub];
        }
        if (good && f.good[0][me] && (f.safe[0][me] || !occupied)) {
            result = {d, 0, 0};
            return true;
        }
    }
    return false;
}
} // namespace xy::Stage

// ---- 八代/core/navigation.hpp ----

// BFS、Dial 队列与位置价值传播。计算开路成本、争点距离和走廊风险。

namespace xy {
// Multi-source BFS gives min_i distance(c, enemy_i) in just one pass.
void flood(array<int, CMAX>& out, int start) {
    int16_t q[CMAX];
    int tail = 0;
    out.fill(INF);
    if (start >= 0) {
        out[start] = 0;
        q[tail++] = start;
    } else {
        for (int i = 0; i < P; i++) {
            if (i != ME && ps[i].alive) {
                int c = ps[i].c;
                out[c] = 0;
                q[tail++] = c;
            }
        }
    }
    for (int head = 0; head < tail; ++head) {
        int c = q[head];
        for (int d = 0; d < 4; d++) {
            int z = nb[c][d];
            if (board[z] != '.' || out[z] != INF) {
                continue;
            }
            q[tail++] = z;
            out[z] = out[c] + 1;
        }
    }
}

// Dial queue. Doubling center costs turns 1.5 into 3 and 7 into 14.
// Intrusive links keep each vertex present at most once, even on decrease-key.
struct Dial {
    int16_t first[16], next[CMAX], prev[CMAX], cost[CMAX];
    int current = 0, size = 0;

    Dial() {
        fill_n(first, 16, -1);
        fill_n(cost, C, INF);
    }

    void lower(int v, int w) {
        if (w >= cost[v]) {
            return;
        }
        if (cost[v] != INF) {
            if (prev[v] < 0) {
                first[cost[v] & 15] = next[v];
            } else {
                next[prev[v]] = next[v];
            }
            if (next[v] >= 0) {
                prev[next[v]] = prev[v];
            }
        } else {
            ++size;
        }
        int16_t& head = first[w & 15];
        cost[v] = w;
        if (head >= 0) {
            prev[head] = v;
        }
        prev[v] = -1;
        next[v] = head;
        head = v;
    }

    int take() {
        while (first[current & 15] < 0) {
            ++current;
        }
        int16_t& head = first[current & 15];
        int v = head;
        head = next[v];
        if (head >= 0) {
            prev[head] = -1;
        }
        --size;
        return v;
    }
};

array<int, CMAX> distancesThroughCrates(int start) {
    array<int, CMAX> out;
    Dial q;
    if (start >= 0) {
        q.lower(start, 0);
    }
    while (q.size) {
        int c = q.take();
        for (int d = 0; d < 4; d++) {
            int z = nb[c][d];
            if (board[z] != '#') {
                q.lower(z, q.current + (board[z] == '+' ? 7 : 1));
            }
        }
    }
    out.fill(INF);
    for (int c : active) {
        out[c] = q.cost[c];
    }
    return out;
}

void centralPaths() {
    Dial q;
    targetDepth = 0;
    for (int c : active) {
        targetDepth = max(targetDepth, edge[c]);
    }
    for (int c : active) {
        if (edge[c] >= targetDepth - 1) {
            q.lower(c, (targetDepth - edge[c]) * 3);
        }
    }
    while (q.size) {
        int c = q.take(), w = q.current + (board[c] == '+' ? 14 : 2);
        for (int d = 0; d < 4; d++) {
            int z = nb[c][d];
            if (board[z] != '#') {
                q.lower(z, w);
            }
        }
    }
    central.fill(INF);
    for (int c : active) {
        central[c] = q.cost[c] == INF ? INF : q.cost[c] * .5;
    }
}

// Labels only increase. Coalesce all improvements while a cell is queued.
void spread() {
    uint16_t q[1024];
    bool queued[CMAX]{};
    unsigned head = 0, tail = 0;
    for (int c : active) {
        if (board[c] == '.') {
            q[tail++] = c;
            queued[c] = true;
        }
    }
    while (head < tail) {
        int c = q[head++ & 1023];
        queued[c] = false;
        double nv = field[c] - .72;
        for (int d = 0; d < 4; d++) {
            int z = nb[c][d];
            if (board[z] != '.' || nv <= field[z] + 1e-8) {
                continue;
            }
            field[z] = nv;
            if (!queued[z]) {
                q[tail++ & 1023] = z;
                queued[z] = true;
            }
        }
    }
}

void updatePositionScores(const Forecast& f) {
    int mine = ps[ME].c;
    for (int c = 0; c < C; c++) {
        visits[c] *= .89;
    }
    visits[mine] += 1;
    aliveCount = countSurvivors();
    flood(distme, mine);
    flood(enemyDist, -1);
    centralPaths();

    accessibleCenter = INF;
    freeDepth = anchorCount = 0;
    for (int c = 0; c < C; c++) {
        if (distme[c] < INF) {
            freeDepth = max(freeDepth, edge[c]);
            if (edge[c] == targetDepth) {
                anchorCount++;
            }
        }
    }
    for (int c = 0; c < C; c++) {
        if (distme[c] < INF) {
            accessibleCenter = min(accessibleCenter, central[c]);
        }
    }
    for (int c = 0; c < C; c++) {
        degree[c] = 0;
        for (int d = 0; d < 4; d++) {
            int z = nb[c][d];
            if (z >= 0 && board[z] == '.') {
                degree[c]++;
            }
        }
        boxvalue[c] = 0;
        if (board[c] == '.') {
            for (int d = 0; d < 4; d++) {
                int z = c;
                for (int r = 0; r < RANGE; r++) {
                    z = nb[z][d];
                    if (z < 0 || board[z] == '#') {
                        break;
                    }
                    if (board[z] == '+') {
                        if (!predicting && f.destroyed[z] == INF && !anchorCount &&
                            edge[z] >= freeDepth) {
                            boxvalue[c] += 1.5;
                        }
                        if (f.destroyed[z] == INF) {
                            boxvalue[c] += (accessibleCenter <= 2 ? .35 : 1.0) +
                                           .12 * max(0.0, central[c] - central[z]);
                        }
                        break;
                    }
                }
            }
        }
    }
    // A long straight passage is dangerous even when each individual bomb has
    // an escape: different opponents can seal its two ends on different turns.
    for (int c = 0; c < C; c++) {
        tunnelRisk[c] = 0;
        if (board[c] != '.' || degree[c] >= 3) {
            continue;
        }
        int dirs[4], dn = 0;
        for (int d = 0; d < 4; d++) {
            int z = nb[c][d];
            if (z >= 0 && board[z] == '.') {
                dirs[dn++] = d;
            }
        }
        if (dn == 2 && (dirs[0] ^ 1) != dirs[1]) {
            continue;
        }
        int exits = 0, contested = 0, longest = 0, shortest = INF;
        for (int ii = 0; ii < dn; ii++) {
            int d = dirs[ii], z = c, len = 0;
            while (true) {
                int v = nb[z][d];
                if (v < 0 || board[v] != '.') {
                    break;
                }
                z = v;
                len++;
                bool turn = false;
                for (int e = 0; e < 4; e++) {
                    if (e != d && e != (d ^ 1)) {
                        int q = nb[z][e];
                        if (q >= 0 && board[q] == '.') {
                            turn = true;
                        }
                    }
                }
                if (turn) {
                    exits++;
                    longest = max(longest, len);
                    shortest = min(shortest, len);
                    contested += enemyDist[z] <= len + 1;
                    break;
                }
            }
        }
        if (exits && contested == exits) {
            tunnelRisk[c] = exits == 1 ? 13 + 1.2 * shortest : 8 + 2 * min(4, shortest);
        } else if (exits == 2 && contested && longest >= 4) {
            tunnelRisk[c] = 5;
        }
    }
    // Select a reachable staging cell. Movement follows a distance transform of
    // these objectives rather than a repeatedly replanned distant straight line.
    field.fill(-1e6);

    for (int c = 0; c < C; c++) {
        if (board[c] == '.') {
            int remain = collapse[c] - T;
            double centerWeight = .26 + (T > SHRINK - 45 ? .15 : 0);
            double v = -centerWeight * central[c] + .30 * min(3, degree[c]);
            if (remain < 30) {
                v -= max(0., 30. - remain) * 1.0;
            }
            if (!predicting && aliveCount == 2 && T >= SHRINK - 25) {
                v += .95 * min(3, max(0, edge[c] - layer(T) - 1));
            }
            if (remain < distme[c] + 10) {
                v -= 20;
            }
            // Productive excavation, with little incentive to keep farming remote boxes.
            v += 1.65 * boxvalue[c];
            if (aliveCount == 2 && enemyDist[c] < INF) {
                v += predicting ? max(-3., 2.4 - .55 * abs(enemyDist[c] - 4))
                     : P == 2   ? max(-13., 4. - 1.35 * abs(enemyDist[c] - 1))
                                : max(-3., 2.4 - .70 * abs(enemyDist[c] - 5));
            } else if (enemyDist[c] < 7) {
                v -= 1.15 * (7 - enemyDist[c]);
            }
            v -= .42 * visits[c];

            field[c] = v;
        }
    }
    spread();
}
} // namespace xy

namespace xy::Cross {
using Stage::centerDist;
using Stage::crossIn;
int me, hub, left, leader;
double gap;

// At the last surviving time layer, measure our share minus the leader's
// share on each fatal landing, excluding the victim from the owner set.
// The owner plane is scratch storage and must be consumed immediately.
struct Fate {
    int tick = HH;
    double swing = 0;

    Fate(const Forecast& f, int victim, int horizon) {
        Bits a;
        a.add(ps[victim].c);
        for (int k = 0; k < horizon; k++) {
            Bits next = advanceCells(f, a, k);
            if (!next.count()) {
                tick = k;
                Bits fatal = advanceCells(f, a, k, false);
                fatal.each([&](int z) {
                    unsigned u = f.owners[k][z] & ~(1u << victim);
                    if (u) {
                        swing +=
                            (int(u >> ME & 1) - int(u >> leader & 1)) / double(__builtin_popcount(u));
                    }
                });
                swing /= max(1, fatal.count());
                return;
            }
            a = next;
        }
    }
};

struct Route {
    double value = 0;
    Decision move;

    void offer(double v, int d, int b) {
        if (v > value) {
            value = v;
            move = {d, b, v};
        }
    }
};

// If r rivals are alive, twice our final margin over a live rival cannot
// exceed 3r - gap. In a trio, conceding the next kill to that rival costs
// four units of this bound. Consider both an observed trap and a new one.
void counter(bool predicted, Route& best) {
    int victim = -1;
    for (int i = 0; i < P; i++) {
        if (ps[i].alive && i != ME && i != leader) {
            victim = i;
        }
    }
    if (victim < 0) {
        return;
    }
    auto in = bombs;
    if (predicted) {
        if (!canBomb(leader) || collapse[ps[leader].c] <= T) {
            return;
        }
        in.push_back({leader, ps[leader].c, T + FUSE, T});
    } else if (bombs.empty() && flames.empty()) {
        return;
    }
    Forecast f(in, HH, true);
    if (!f.good[0][me] || f.good[0][ps[victim].c] || !f.good[0][ps[leader].c]) {
        return;
    }
    int h = min(f.h, FUSE + FIRE);
    Fate before(f, victim, h);
    if (before.tick >= h || before.swing >= -.05) {
        return;
    }
    int hit = before.tick;
    Bits refuge;
    refuge.add(ps[leader].c);
    for (int k = 0; k <= hit; k++) {
        refuge = advanceCells(f, refuge, k);
    }
    for (int w = 0; w < W; w++) {
        refuge.v[w] &= f.good[hit + 1].v[w];
    }
    if (!refuge.count()) {
        return;
    }
    // Enumerate bends, merging paths with the same (arrival time, square).
    // Store the union of possible starting actions rather than paths.
    uint8_t first[2][CMAX]{};
    first[0][me] = 31;
    Stage::Reserve reserves(f, me, false);
    for (int k = 0; k <= min(hit, 3); k++) {
        auto &cur = first[k & 1], &next = first[1 - (k & 1)];
        fill_n(next, C, 0);
        int used = 0;
        for (auto b : bombs) {
            if (b.owner == ME && f.occupied[k][b.c]) {
                used++;
            }
        }
        for (int c : active) {
            if (cur[c] && f.open[k][c]) {
                for (int d = 0; d < 5; d++) {
                    int z = f.dest(k, c, d);
                    if (f.safe[k][z] && (d == 4 || z != c)) {
                        next[z] |= k ? cur[c] : 1 << d;
                    }
                }
                if (used >= CAP || f.occupied[k][c] || (k == 0 && !canBomb(ME))) {
                    continue;
                }
                if (k + FUSE > hit && f.safe[hit][c]) {
                    continue;
                }
                auto alt = in;
                alt.push_back({ME, c, T + k + FUSE, T + k});
                Forecast x(alt, HH, true);
                if (!x.good[k][c]) {
                    continue;
                }
                Fate after(x, victim, h);
                double gain = after.tick < h ? after.swing - before.swing : -before.swing;
                double pressure = 0, total = 0;
                refuge.each([&](int z) {
                    double mass = 1. + 4. / (1. + centerDist(z));
                    total += mass;
                    auto owners = x.owners[hit][z] & ~(1u << leader);
                    if (owners >> ME & 1) {
                        pressure += mass / __builtin_popcount(unsigned(owners));
                    }
                });
                // Same-turn deaths halve the leader's survival point against the
                // victim. Give partial credit when there remain other escape cells.
                double score = 2 * pressure / total + gain + (!x.good[0][ps[leader].c] ? 1.5 : 0.);
                if (score < .12) {
                    continue;
                }
                Stage::Reserve r(x, me, false);
                for (int d = 0; d < 5; d++) {
                    if (cur[c] >> d & 1) {
                        int z = x.dest(0, me, d);
                        if ((z == me && d != 4) || !r.grade[d] ||
                            (z != me && r.possible[0][z] && !x.good[1][me])) {
                            continue;
                        }
                        if (k && reserves.grade[d] == 0) {
                            continue;
                        }
                        double v = score + .32 * (k + FUSE > hit) - .04 * k - .09 * centerDist(c) -
                                   .13 * (z != me && r.possible[0][z]);
                        if (!k) {
                            v += .035 * r.grade[d] + .025 * manhattan(z, ps[leader].c);
                        }
                        best.offer(v, d, !k);
                    }
                }
            }
        }
    }
}

// Once behind by at least two kills, a quiet last shrink cannot win.
// A final placement may settle play on the previous tick. Truncate the
// horizon there: the referee never applies another shrink after game over.
bool lastChance(Decision& ans) {
    if (aliveCount != 2 || gap <= 2. + 1e-6 || left < 1 || left > FUSE + 1) {
        return false;
    }
    auto in = bombs;
    if (left == FUSE + 1) {
        if (!canBomb(ME)) {
            return false;
        }
        in.push_back({ME, me, T + FUSE, T});
    } else {
        bool activeShot = false;
        for (auto b : bombs) {
            if (b.owner == ME && b.at == T + left - 1) {
                activeShot = true;
            }
        }
        if (!activeShot) {
            return false;
        }
    }
    Forecast x(in, left, true);
    if (!x.good[0][me]) {
        return false;
    }
    int enemy = ps[leader].c;
    // Only take the risk when the last possible shot covers the rival or
    // a cell on its approach to the final cross.
    bool relevant = false;
    for (int d = 0; d < 5; d++) {
        int z = x.dest(0, enemy, d);
        if ((x.owners[left - 1][z] >> ME) & 1) {
            relevant = true;
        }
    }
    if (!relevant && left == FUSE + 1) {
        return false;
    }
    Stage::Reserve r(x, me, false);
    Route best;
    for (int d = 0; d < 5; d++) {
        int z = x.dest(0, me, d);
        if (!r.grade[d] || (z == me && d != 4)) {
            continue;
        }
        if (z != me && r.possible[0][z] && (!x.safe[0][me] || !x.good[1][me])) {
            continue;
        }
        best.offer(10 * r.grade[d] + (left > 3 ? manhattan(z, enemy) : -manhattan(z, enemy)) -
                       .5 * centerDist(z) + 2 * x.safe[left - 1][z],
                   d, left == FUSE + 1);
    }
    if (best.value <= 0) {
        return false;
    }
    ans = best.move;
    return true;
}

// A spoke can only be entered from the hub or its outer gate. Compute
// rivals' earliest arrival WITHOUT using the hub. Occupying a reachable
// spoke denies a second claimant when the two-turn fire disappears.
bool guard(const Forecast& f, Decision& ans) {
    if (left <= 0 || left > 2 * EVERY || centerDist(me) > 1 || !f.good[0][me]) {
        return false;
    }
    int first = 0;
    while (first < f.h && f.safe[first][hub]) {
        first++;
    }
    if (first >= f.h || first >= left || (left > EVERY && me != hub)) {
        return false;
    }
    int back = first;
    while (back < f.h && (!f.safe[back][hub] || f.occupied[back][hub])) {
        back++;
    }
    if (back >= f.h) {
        return false;
    }
    double reward[4]{};
    int count[4]{}, eta[4] = {INF, INF, INF, INF};
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive && ps[i].c != hub) {
            Bits a;
            a.add(ps[i].c);
            int seen = 0;
            for (int k = 0; k < back; k++) {
                a = advanceCells(f, a, k);
                a.erase(hub);
                for (int j = 0; j < 4; j++) {
                    if (!(seen >> j & 1) && a[nb[hub][j]]) {
                        seen |= 1 << j;
                        count[j]++;
                        reward[j] += .16 * ps[i].kills;
                        eta[j] = min(eta[j], k);
                    }
                }
            }
        }
    }
    Route best;
    for (int j = 0; j < 4; j++) {
        int arm = nb[hub][j];
        if (me != hub && me != arm) {
            continue;
        }
        if (me == hub && f.dest(0, me, j) != arm) {
            continue;
        }
        bool taken = me == hub && occupiedByRival(arm);
        if (taken && (!first || !f.good[1][me])) {
            continue;
        }
        bool safe = f.good[back][arm] && f.good[back + 1][hub];
        for (int k = 0; k < back; k++) {
            safe &= f.safe[k][arm];
        }
        if (!safe) {
            continue;
        }
        // Sitting on the spoke cannot be interrupted. On entry, leave one
        // spare move if someone else could also reach it this turn.
        if (me == hub && eta[j] == 0 && (!first || !f.good[1][me])) {
            continue;
        }
        // If waiting until return exposes us to a second volley with no
        // recourse, keep the more general collision solver's line.
        if (back + 1 < f.h && !f.safe[back + 1][hub] && !f.safe[back + 1][arm]) {
            continue;
        }
        if (me == arm) {
            ans = {4, 0, 0};
            return true;
        }
        // When another claimant on a safe arm vacates it, following on the
        // same turn cuts off its return. Failure must leave a spare escape.
        if (taken ||
            (eta[j] == 0 && (first == 1 || (first == 2 && left <= FUSE + FIRE && aliveCount == 3)))) {
            if (first == 1 || (!taken && first == 2)) {
                int spare = 2 * hub - arm;
                if (!occupiedByRival(spare) && f.dest(1, me, j ^ 1) == spare && f.safe[1][spare] &&
                    f.good[2][spare] && eta[j ^ 1] > 1) {
                    best.offer(30, j, 0);
                }
            }
            continue;
        }
        double v =
            10 + 4 * count[j] + reward[j] + (eta[j] < INF ? 5 - eta[j] : 0) - (eta[j] == 0 ? 12 : 0);
        best.offer(v, j, 0);
    }
    if (!best.value) {
        return false;
    }
    // Preserve the option of either exit until just before the hit.
    if (me == hub && first >= 2 && f.good[1][me] &&
        !(first == 2 && left <= FUSE + FIRE && aliveCount == 3 && eta[best.move.d] == 0)) {
        ans = {4, 0, 0};
    } else {
        ans = best.move;
    }
    return true;
}

// Remove the occupied gate from the other players' reachable sets
// until we leave it. Generic Reserve would let the trapped player walk
// through us and falsely treat both perpendicular escapes as contested.
bool freeExit(const Forecast& x, int gate, int z, int tick) {
    Bits a;
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive) {
            a.add(ps[i].c);
        }
    }
    for (int k = 0; k < tick; k++) {
        a = advanceCells(x, a, k);
        a.erase(gate);
    }
    return !advanceCells(x, a, tick, false)[z];
}

// A one-cell pocket has only one possible successor besides waiting.
// If the exit is held until the last action and BOTH cells burn then,
// the victim cannot leave the line. Require a separate lateral exit for
// us that even a rival moving at full speed cannot contest under the
// current schedule. Recheck the premise on every frame.
bool pocket(const Forecast& f, Decision& out) {
    if (left <= FUSE + 1 || !f.open[0][me]) {
        return false;
    }
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive) {
            int tip = ps[i].c;
            if (degree[tip] != 1 || manhattan(me, tip) > 2 || !f.open[0][tip]) {
                continue;
            }
            int gate = -1, axis = -1;
            for (int j = 0; j < 4; j++) {
                if (board[nb[tip][j]] == '.') {
                    gate = nb[tip][j];
                    axis = j;
                }
            }
            if (gate < 0 || !f.open[0][gate]) {
                continue;
            }
            if (me == gate) {
                Forecast x(bombs, HH, true);

                for (int k = 0; k <= FUSE && k < x.h; k++) {
                    if (!x.open[k][tip] || !x.open[k][gate]) {
                        break;
                    }
                    if (x.safe[k][tip] && x.safe[k][me]) {
                        continue;
                    }
                    if ((x.owners[k][tip] & x.owners[k][gate]) >> ME & 1) {
                        for (int j = 3; j >= 0; j--) {
                            if ((j >> 1) != (axis >> 1)) {
                                int z = x.dest(k, gate, j);
                                if (z != gate && x.safe[k][z] && x.good[k + 1][z] &&
                                    freeExit(x, gate, z, k)) {
                                    out = {k ? 4 : j, 0, 0};
                                    return true;
                                }
                            }
                        }
                    }
                    break;
                }
            }
            if (!canBomb(ME) || collapse[tip] <= T + FUSE) {
                continue;
            }
            bool enter = me != gate;
            if (enter && (nb[gate][axis] != me || f.occupied[0][gate] || occupiedByRival(gate))) {
                continue;
            }
            auto in = bombs;
            in.push_back({ME, me, T + FUSE, T});
            Forecast x(in, HH, true);
            if (!x.good[0][me] || x.h <= FUSE || !(x.owners[FUSE][tip] >> ME & 1)) {
                continue;
            }
            Stage::Reserve r(x, me, false);
            if (enter) {
                if (!x.safe[0][me] || !x.good[1][me] || !x.good[1][gate]) {
                    continue;
                }
                bool clear = true;
                for (int k = 0; k < FUSE; k++) {
                    clear &= x.safe[k][gate];
                }
                if (!clear || !(x.owners[FUSE][gate] >> ME & 1)) {
                    continue;
                }
                for (int j = 3; j >= 0; j--) {
                    if ((j >> 1) != (axis >> 1)) {
                        int z = x.dest(FUSE, gate, j);
                        if (z != gate && x.safe[FUSE][z] && x.good[FUSE + 1][z] &&
                            freeExit(x, gate, z, FUSE)) {
                            out = {directionTo(me, gate), 1, 0};
                            return true;
                        }
                    }
                }
            } else if (!x.good[0][tip]) {
                Reach a = reach(x, me);
                int best = -1;
                for (int d = 0; d < 5; d++) {
                    if (r.grade[d] >= 2 && (best < 0 || a.count[d] > a.count[best])) {
                        best = d;
                    }
                }
                if (best >= 0) {
                    out = {best, 1, 0};
                    return true;
                }
            }
        }
    }
    return false;
}

// Before the 5x5 ring, a refuge that can only be reached through one
// contested gate is fragile. For each feasible simultaneous set of drops,
// run a backward race to a fork. Unlike a flood on the final layer,
// a player about to lose an outer lane can still contest a move today.
struct Contest {
    float expected[5]{}, bad[5]{}, weight = 0;
    int h;

    void run(const Bombs& in, int mask, const int* who, int n) {
        Forecast f(in, h);
        Stage::Reserve r(f, me, false);
        float p = 1;
        for (int i = 0; i < n; i++) {
            if (mask >> i & 1) {
                p *= f.good[0][ps[who[i]].c] ? .36f : .08f;
            }
        }
        weight += p;
        float dp[2][CMAX]{};
        for (int c : active) {
            int a = centerDist(c);
            dp[h & 1][c] = a == 0 ? 16 : a == 1 ? 7 : degree[c] >= 3 ? 3 : 0;
        }
        for (int k = h - 1; k >= 0; k--) {
            auto &cur = dp[k & 1], &next = dp[1 - (k & 1)];
            for (int c : active) {
                if (!f.open[k][c] || (!k && c != me)) {
                    cur[c] = -65;
                    continue;
                }
                auto score = [&](int z) -> float {
                    if (!f.safe[k][z] || !f.good[k + 1][z]) {
                        return -65.f;
                    }
                    int a = centerDist(z), margin = collapse[z] - T - k;
                    float utility = a == 0 ? 6.f : a == 1 ? 2.8f : degree[z] >= 3 ? .7f : -.4f * a;
                    if (degree[z] <= 1) {
                        utility -= 6;
                    }
                    if (margin <= 5) {
                        utility -= 2.f * (6 - margin);
                    }
                    return utility + .90f * next[z];
                };
                float hold = score(c), best = hold;
                for (int d = 0; d < 5; d++) {
                    int z = f.dest(k, c, d);
                    float v = score(z);
                    if (z != c && r.possible[k][z]) {
                        float jam = k ? .20f : occupiedByRival(z) ? .88f : .45f;
                        v -= jam * max(0.f, v - hold);
                    }
                    if (!k) {
                        float risk = !r.grade[d]       ? 112.f
                                     : r.grade[d] == 1 ? 28.f
                                     : r.grade[d] == 2 ? 4.f
                                                       : 0.f;
                        expected[d] += p * (v - risk);
                        bad[d] = max(bad[d], p * risk);
                    }
                    best = max(best, v);
                }
                cur[c] = best;
            }
        }
    }

    void refine(const Forecast& f, Decision& ans) {
        if (left <= EVERY || aliveCount < 3 || left > 2 * EVERY + 4 || !f.good[0][me]) {
            return;
        }
        bool quiet = true;
        for (int k = 0; k < f.h; k++) {
            quiet &= f.safe[k][hub] && !f.occupied[k][hub];
        }
        if (quiet && me == hub) {
            ans = {4, 0, 0};
            return;
        }
        if (quiet && centerDist(me) == 1 && !occupiedByRival(hub) && f.safe[0][me] && f.good[1][me] &&
            blockStreak < 2) {
            ans = {directionTo(me, hub), 0, 0};
            return;
        }
        int who[4], n = 0;
        // Bound simultaneous plans to 16 even on the eight-player board.
        for (int r = 1; r <= 7 && n < 4; r++) {
            for (int i = 0; i < P && n < 4; i++) {
                if (i != ME && ps[i].alive && canBomb(i) && f.open[0][ps[i].c] &&
                    manhattan(me, ps[i].c) == r) {
                    who[n++] = i;
                }
            }
        }
        h = min(f.h, 8);
        for (int m = 0; m < (1 << n); m++) {
            auto in = bombs;
            for (int j = 0; j < n; j++) {
                if (m >> j & 1) {
                    in.push_back({who[j], ps[who[j]].c, T + FUSE, T});
                }
            }
            run(in, m, who, n);
        }
        Stage::Reserve r(f, me, false);
        float s[5];
        for (int d = 0; d < 5; d++) {
            s[d] = expected[d] / weight - .64f * bad[d];
        }
        int winner = -1;
        for (int d = 0; d < 5; d++) {
            int z = f.dest(0, me, d);
            if ((z == me && d != 4) || !r.grade[d]) {
                continue;
            }
            if (z == blockedCell && blockStreak >= 2 && z != hub) {
                s[d] -= 8;
            }
            if (z != me && r.possible[0][z] && (!f.safe[0][me] || !f.good[1][me])) {
                continue;
            }
            if (winner < 0 || s[d] > s[winner]) {
                winner = d;
            }
        }
        if (winner < 0) {
            return;
        }
        bool urgent = collapse[me] - T <= 7 || degree[me] <= 1;
        float band = urgent ? 3.f : quiet ? 5.f : 22.f;
        if (ans.b) {
            auto in = bombs;
            in.push_back({ME, me, T + FUSE, T});
            Forecast alt(in);
            for (int i = 0; i < P; i++) {
                if (i != ME && ps[i].alive && f.good[0][ps[i].c] && !alt.good[0][ps[i].c]) {
                    return;
                }
            }
            Stage::Reserve test(alt, me, false);
            if (!urgent && test.grade[ans.d] >= 2) {
                band += 6;
            }
            if (test.grade[ans.d] < 2 && r.grade[winner] >= 2) {
                band = -1;
            }
        }
        const bool nearer = quiet && r.grade[winner] >= 2 && centerDist(me) > 1 &&
                            centerDist(f.dest(0, me, winner)) < centerDist(me);
        if (nearer || s[winner] - s[ans.d] > band) {
            ans = {winner, 0, 0};
        }
    }
};
} // namespace xy::Cross

// ---- 八代/policy/base.hpp ----

// 从开局人数选择决策路径。多人局后来只剩两人，仍使用原地图的规则。

// ---- 八代/policy/baseline.hpp ----

// 按生存、通路、压力和争格风险评价候选。独立的残局搜索可修正基准动作。

// ---- 八代/policy/scoring.hpp ----

// 己方评分与单挑对手预测共用的计算。两种视角的时限与进攻权重分别由调用方决定。

// ---- 八代/search/movement.hpp ----

// 在固定放置序列下搜索双方走位与争格。结果按放置与方向累加到基准评分。

namespace xy {
// Exact movement game with a fixed bomb schedule. Each move is simultaneous:
// the adversary may contest a square, stay to block it, or exchange positions.
// Memoization is over (time, our square, their square), not independent paths.

// At depth k<=6 each token is in its own Manhattan diamond, with
// m(k)=1+2*k*(k+1) possible cells. Concatenating m(k)^2 tables costs
// exactly 13447 bytes. The only payoffs are integer multiples of 50.
static constexpr int offsets[] = {0, 1, 26, 195, 820, 2501, 6222, 13447};

struct MovementGame {
    const Forecast& f;
    int enemy, h, nodes = 0;
    int originA, originB;
    int8_t memo[13447];
    bool aborted = false;

    MovementGame(const Forecast& ff, int e)
        : f(ff), enemy(e), h(min({7, ff.h, ff.dangerEnd})), originA(ps[ME].c), originB(ps[e].c) {
        memset(memo, 127, offsets[h]);
    }

    int terminal(int k, int a, int b, bool la, bool lb) {
        if (la && lb) {
            return 2001;
        }
        if (aliveCount > 2) {
            if (!la) {
                return lb ? -1000 : -750;
            }
            return k + 1 >= f.h || f.good[k + 1][a] ? 700 : -500;
        }
        double diff = ps[ME].kills - ps[enemy].kills;
        if (!la && f.open[k][a]) {
            unsigned owners = f.owners[k][a] & ~(1U << ME);
            if (owners >> enemy & 1) {
                diff -= 1. / __builtin_popcount(owners);
            }
        }
        if (!lb && f.open[k][b]) {
            unsigned owners = f.owners[k][b] & ~(1U << enemy);
            if (owners >> ME & 1) {
                diff += 1. / __builtin_popcount(owners);
            }
        }
        double score = (la ? 1 : 0) - (lb ? 1 : 0) + .5 * diff;
        return score > 1e-7 ? 1000 : score < -1e-7 ? -1000 : 0;
    }

    int transition(int k, int a, int b, int na, int nb) {
        bool activeA = f.open[k][a], activeB = f.open[k][b];
        if (!activeA) {
            na = a;
        }
        if (!activeB) {
            nb = b;
        }
        if (activeA && activeB && na == nb) {
            na = a;
            nb = b;
        }
        // With two players, target equality is the only collision needed: targeting
        // a stationary player also equals that player's target. Swaps stay legal.
        bool la = activeA && f.safe[k][na], lb = activeB && f.safe[k][nb];
        int v = terminal(k, na, nb, la, lb);
        if (v != 2001) {
            return v;
        }
        return solve(k + 1, na, nb);
    }

    bool enemyCanLive(int k, int a, int b, int na, int nb) const {
        if (!f.open[k][b]) {
            return false;
        }
        if (f.open[k][a] && na == nb) {
            nb = b;
        }
        return f.safe[k][nb] && f.good[k + 1][nb];
    }

    int solve(int k, int a, int b) {
        if (k >= h) {
            return 0;
        }
        if (aborted) {
            return 0;
        }
        if ((++nodes & 255) == 0 && Clock::now() >= collisionDeadline) {
            aborted = true;
            return 0;
        }
        int index = offsets[k] + (1 + 2 * k * (k + 1)) * diamond[a - originA + CMAX] +
                    diamond[b - originB + CMAX];
        int cached = memo[index];
        if (cached != 127) {
            return cached * 50;
        }
        int aa[5], bb[5], an = 0, bn = 0;
        for (int d = 0; d < 5; d++) {
            int z = f.dest(k, a, d);
            if (find(aa, aa + an, z) == aa + an) {
                aa[an++] = z;
            }
            z = f.dest(k, b, d);
            if (find(bb, bb + bn, z) == bb + bn) {
                bb[bn++] = z;
            }
        }
        int best = -1001;
        for (int i = 0; i < an; i++) {
            int worst = 1001;
            bool rational = false;
            if (aliveCount > 2) {
                for (int j = 0; j < bn; j++) {
                    rational |= enemyCanLive(k, a, b, aa[i], bb[j]);
                }
            }
            for (int j = 0; j < bn; j++) {
                if (rational && !enemyCanLive(k, a, b, aa[i], bb[j])) {
                    continue;
                }
                worst = min(worst, transition(k, a, b, aa[i], bb[j]));
                if (worst <= best) {
                    break;
                }
            }
            best = max(best, worst);
            if (best >= 1000) {
                break;
            }
        }
        memo[index] = best / 50;
        return best;
    }
};

void collisionGame(double values[2][5]) {
    List<pair<int, int>, PMAX> rivals;
    for (int i = 0; i < P; i++) {
        if (ps[i].alive && i != ME && distme[ps[i].c] <= (aliveCount == 2 ? 9 : 6)) {
            rivals.push_back({distme[ps[i].c], i});
        }
    }
    sort(rivals.begin(), rivals.end());
    if (rivals.size() > 2) {
        rivals.resize(2);
    }
    for (auto [distance, enemy] : rivals) {
        double local[2][5]{};

        for (int place = 0; place < 2; place++) {
            if (place && !canBomb(ME)) {
                continue;
            }
            int worst[5];
            fill(worst, worst + 5, 1001);
            double average[5] = {};
            int samples = 0;
            for (int eb = 0; eb < 2; eb++) {
                if (eb && !canBomb(enemy)) {
                    continue;
                }
                auto bs = bombs;
                if (place) {
                    bs.push_back({ME, ps[ME].c, T + FUSE, T});
                }
                if (eb) {
                    bs.push_back({enemy, ps[enemy].c, T + FUSE, T});
                }
                Forecast f(bs, HH, true);
                MovementGame game(f, enemy);
                int moves[5], mn = 0;
                for (int ed = 0; ed < 5; ed++) {
                    int z = f.dest(0, ps[enemy].c, ed);
                    if (find(moves, moves + mn, z) == moves + mn) {
                        moves[mn++] = z;
                    }
                }
                for (int d = 0; d < 5; d++) {
                    int dest = f.dest(0, ps[ME].c, d);
                    bool rational = false;
                    if (aliveCount > 2) {
                        for (int j = 0; j < mn; j++) {
                            rational |= game.enemyCanLive(0, ps[ME].c, ps[enemy].c, dest, moves[j]);
                        }
                    }
                    for (int j = 0; j < mn; j++) {
                        if (rational && !game.enemyCanLive(0, ps[ME].c, ps[enemy].c, dest, moves[j])) {
                            continue;
                        }
                        int val = game.transition(0, ps[ME].c, ps[enemy].c, dest, moves[j]);
                        worst[d] = min(worst[d], val);
                        average[d] += val;
                    }
                }
                if (game.aborted) {
                    return;
                }
                samples += mn;
            }
            for (int d = 0; d < 5; d++) {
                local[place][d] =
                    (worst[d] < 0 ? 2.0 : .060) * worst[d] + .012 * average[d] / max(1, samples);
            }
        }

        for (int b = 0; b < 2; b++) {
            for (int d = 0; d < 5; d++) {
                values[b][d] += local[b][d];
            }
        }
    }
}
} // namespace xy

namespace xy {
// Enumerate legal delay/cell combinations with bit fronts. A radius-3
// Manhattan ball has 25 cells; a rival contributes at most 1+5+13+25.
struct Scenario {
    int id, c, delay;
    double weight;
};

using Scenarios = List<Scenario, 64>;

Scenarios threats(const Forecast& f) {
    int16_t future[CMAX];
    fill_n(future, C, INF);
    int q[CMAX], tail = 1;
    q[0] = ps[ME].c;
    future[q[0]] = 0;
    for (int x = 0; x < tail; x++) {
        int c = q[x];
        if (future[c] >= 8) {
            continue;
        }
        for (int d = 0; d < 4; d++) {
            int z = nb[c][d];
            if (f.open[f.h - 1][z] && future[z] == INF) {
                q[tail++] = z;
                future[z] = future[c] + 1;
            }
        }
    }
    int cap = predicting ? 64 : aliveCount >= 3 && EXTINCTION - T > 4 * EVERY ? 24 : 44;
    Scenarios out;
    double keys[64];
    for (int distance = 0; distance <= 8; distance++) {
        for (int id = 0; id < P; ++id) {
            if (id == ME || !ps[id].alive || future[ps[id].c] != distance) {
                continue;
            }
            Bits cur;
            cur.add(ps[id].c);
            int end = min(f.h - 1, distance <= 6 ? 3 : 1);
            for (int k = 0; k <= end; ++k) {
                int used = 0;
                for (auto b : bombs) {
                    used += b.owner == id && f.occupied[k][b.c];
                }
                Bits next;
                cur.each([&](int c) {
                    if (!f.open[k][c]) {
                        return;
                    }
                    if (used < CAP && !f.occupied[k][c] && future[c] <= 7) {
                        double v = (k ? 2. * k : -10.) + .4 * future[c];
                        if (out.n < cap || v < keys[cap - 1]) {
                            int i = out.n;
                            if (i == cap) {
                                --i;
                            } else {
                                ++out.n;
                            }
                            while (i && keys[i - 1] > v) {
                                keys[i] = keys[i - 1];
                                out[i] = out[i - 1];
                                --i;
                            }
                            keys[i] = v;
                            out[i] = {id, c, k, k == 0 ? 1. : k == 1 ? .85 : k == 2 ? .70 : .55};
                        }
                    }
                    if (k < end) {
                        for (int d = 0; d < 5; d++) {
                            int z = f.dest(k, c, d);
                            if (f.safe[k][z]) {
                                next.add(z);
                            }
                        }
                    }
                });
                cur = next;
            }
        }
    }
    return out;
}

// 换视角时使用独立的访问次数和走位历史，危险预报仍来自同一个公开局面。
void observeMovement(int mine) {
    if (lastRequested < 4 && mine == lastOrigin) {
        blockedCell = nb[mine][lastRequested];
        blockStreak++;
    } else {
        blockStreak = 0;
        blockedCell = -1;
    }
    for (int i = 0; i < P; i++) {
        if (previousCell[i] >= 0) {
            for (int d = 0; d < 4; d++) {
                if (nb[previousCell[i]][d] == ps[i].c) {
                    lastMove[i] = d;
                }
            }
        }
    }
}

Decision rememberAction(int mine, Decision choice) {
    for (int i = 0; i < P; i++) {
        previousCell[i] = ps[i].c;
    }
    lastOrigin = mine;
    lastRequested = choice.d;
    return choice;
}

struct PlacementValue {
    double attack = 0, excavate = 0;

    void measure(const Forecast& normal, const Forecast& f, int mine, const Reach (&enemyBase)[PMAX]) {
        for (int c = 0; c < C; c++) {
            if (board[c] == '+' && f.destroyed[c] < normal.destroyed[c]) {
                excavate +=
                    (accessibleCenter <= 2 ? .65 : 2.0) + .25 * max(0., central[mine] - central[c]);
                if (!predicting) {
                    // A nearby chamber can look attractive while cut off from the last
                    // playable layer. Favour opening a route before the exit itself closes.
                    if (!anchorCount && edge[c] >= freeDepth) {
                        excavate += 8 + 3 * (edge[c] - freeDepth);
                    }
                    if (edge[c] == targetDepth && anchorCount <= 2) {
                        excavate += 4;
                    }
                }
            }
        }
        for (int i = 0; i < P; i++) {
            if (i != ME && ps[i].alive && enemyBase[i].total) {
                Reach after = reach(f, ps[i].c);
                if (!after.total) {
                    attack += 85;
                } else {
                    double ratio = double(after.total) / enemyBase[i].total;
                    attack += 3.2 * max(0., 1 - ratio);
                    int n1 = __builtin_popcount((unsigned)enemyBase[i].mask),
                        n2 = __builtin_popcount((unsigned)after.mask);
                    attack += .7 * max(0, n1 - n2);
                    int before = 0, afterN = 0;
                    for (int d = 0; d < 5; d++) {
                        before = max(before, enemyBase[i].counts[min(4, f.h - 1)][d]);
                        afterN = max(afterN, after.counts[min(4, f.h - 1)][d]);
                    }
                    if (before) {
                        attack += 2.0 * max(0., 1. - double(afterN) / before);
                    }
                }
            }
        }
    }
};

// 单个威胁和同时放置分别累计。时限从本轮决策开始算，保留原来的首个样本。
struct ThreatSummary {
    double worstRisk[5] = {}, meanRisk[5] = {}, threatSpace[5] = {};
    int threatN = 0;

    Reach robust;

    ThreatSummary(const Bombs& bs, const Forecast& f, int mine, const Reach& own,
                  const Scenarios& threat, Clock::time_point deadline)
        : robust(own) {
        Forecast combined = f;
        for (const auto& s : threat) {
            if (threatN > 0 && Clock::now() >= deadline) {
                break;
            }
            auto test = bs;
            test.push_back({s.id, s.c, T + s.delay + FUSE, T + s.delay});
            Forecast sf(test);
            Reach r = reach(sf, mine);
            if (aliveCount > 2) {
                combined.intersect(sf);
            }
            // A suicidal enemy bomb is still considered, but receives a smaller weight.
            double w = s.weight;
            if (s.delay == 0 && !sf.good[0][ps[s.id].c]) {
                w *= .55;
            }
            for (int d = 0; d < 5; d++) {
                double risk = r.life[d] < sf.h ? (115 + 8 * (sf.h - r.life[d])) * w : 0;
                worstRisk[d] = max(worstRisk[d], risk);
                meanRisk[d] += risk;
                threatSpace[d] += log(1. + r.count[d]);
            }
            threatN++;
        }
        // A simultaneous volley can close two different exits even when either
        // individual bomb is harmless.
        auto volley = bs;
        int added = 0;
        for (auto s : threat) {
            if (s.delay == 0) {
                volley.push_back({s.id, s.c, T + FUSE, T});
                added++;
            }
        }
        if (added >= 2) {
            Forecast sf(volley);
            Reach r = reach(sf, mine);
            for (int d = 0; d < 5; d++) {
                double risk = r.life[d] < sf.h ? 100 + 6 * (sf.h - r.life[d]) : 0;
                worstRisk[d] = max(worstRisk[d], risk);
                meanRisk[d] += risk;
                threatSpace[d] += log(1. + r.count[d]);
            }
            threatN++;
        }
        if (aliveCount > 2 && threatN) {
            combined.rebuildGood();
            robust = reach(combined, mine);
        }
    }

    void apply(double& value, const Forecast& f, int mine, int dest, int d) const {
        value -= (aliveCount > 2 ? 2.8 : 1.5) * worstRisk[d];
        if (threatN) {
            value -= .20 * meanRisk[d] / threatN;
        }
        if (threatN) {
            value += .50 * threatSpace[d] / threatN;
        }
        // This envelope deliberately overestimates simultaneous future bombs.
        // It is a soft preference, guarding against several individually harmless
        // placements that together close all exits.
        if (aliveCount > 2 && threatN && robust.life[d] < f.h) {
            value -= 12 + 2.5 * (f.h - robust.life[d]);
        }
        if (dest == mine) {
            value -= .25;
        }
        for (int k = 1; k < min(5, f.h); k++) {
            if (!f.safe[k][dest]) {
                value -= .6 * (5 - k);
                break;
            }
        }
    }
};

double contestProbability(const Forecast& f, int dest) {
    double block = 0;
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive && f.open[0][ps[i].c]) {
            int ec = ps[i].c;
            bool can = false;
            for (int ed = 0; ed < 5; ed++) {
                if (f.dest(0, ec, ed) == dest) {
                    can = true;
                    break;
                }
            }
            if (can) {
                double w = ec == dest ? .6 : .25;
                if (previousCell[i] >= 0 && ec != previousCell[i] && nb[ec][lastMove[i]] == dest) {
                    w = .65;
                }
                block = max(block, w);
            }
        }
    }

    return block;
}

void addMobility(double& value, const Reach& own, const Forecast& f, int dest, int d) {
    value += 3.1 * field[dest] + .55 * own.utility[d];
    value += 1.05 * log(1. + own.count[d]) + 1.1 * log(1. + own.width[d]);
    for (int k = 1; k < min(6, f.h); k++) {
        value += .30 * log(1. + own.counts[k][d]);
    }
    value -= .75 * visits[dest];
}

// 只借用当前放置方案的工作区，避免复制 Forecast 或按方向重新计算。
struct Candidate {
    const Forecast& f;
    const Reach& own;
    const ThreatSummary& risk;
    const PlacementValue& gains;
    int mine, place;

    void applyBlockCost(double& value, int d, int dest) const {
        if (dest != mine) {
            const double block = contestProbability(f, dest);
            if (block) {
                if (aliveCount > 2) {
                    if (collapse[mine] - T <= 5 && edge[dest] <= edge[mine]) {
                        value -= 9 * block;
                    }
                    if (own.life[4] < f.h) {
                        value -= 2000.;
                    }
                    if (place) {
                        value -= 5 * block;
                    }
                }
                if (own.life[4] < f.h) {
                    value -= block * (6000 + 2000 * (f.h - own.life[4]));
                } else {
                    value -= block * (1.5 + max(0., risk.worstRisk[4] - risk.worstRisk[d]));
                }
            }
        }
        // Prefer destinations with independent exits over a contested cul-de-sac.
        if (enemyDist[dest] <= 4 && degree[dest] < 2) {
            value -= 4;
        }
        value -= tunnelRisk[dest] * (aliveCount > 2 ? 1.0 : .55);

        if (dest != blockedCell || !blockStreak || (P > 2 && dest == C / 2 && Stage::approach())) {
            return;
        }
        if (aliveCount > 2 && blockStreak >= 3 && own.life[d] == f.h) {
            for (int j = 0; j < 4; j++) {
                if (j != d && own.life[j] == f.h && f.dest(0, mine, j) != mine &&
                    risk.robust.life[j] == f.h && collapse[mine] - T >= 4) {
                    value -= min(19, 3 * blockStreak);
                    break;
                }
            }
        }
        value -= 4 + min(5, blockStreak) * 1.5;
        value -= 2.5 * max(0., field[dest] - field[mine]);
    }
};

// 两种视角共享候选生成、计时位置、受阻惩罚和打破平局的随机数顺序。
// Policy 在编译期选择，热路径不需要虚函数或动态分配。
template <class Policy> Decision scoreMoves(const Forecast& normal, int mine, Clock::time_point start) {
    double collision[2][5]{};
    collisionGame(collision);
    Reach enemyBase[PMAX];
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive && distme[ps[i].c] < 18) {
            enemyBase[i] = reach(normal, ps[i].c);
        }
    }
    Decision best;
    for (int place = 0; place < 2; place++) {
        if (place && !canBomb(ME)) {
            continue;
        }
        auto bs = bombs;
        if (place) {
            bs.push_back({ME, mine, T + FUSE, T});
        }
        Forecast f = place ? Forecast(bs) : normal;
        Reach own = reach(f, mine, true);
        auto threat = threats(f);
        PlacementValue gains;
        if (place) {
            gains.measure(normal, f, mine, enemyBase);
        }

        const ThreatSummary risk(bs, f, mine, own, threat,
                                 start + chrono::milliseconds(Policy::budgetMs(place)));
        const Candidate candidate{f, own, risk, gains, mine, place};
        const Policy policy(bs, f, mine, place);
        for (int d = 0; d < 5; d++) {
            int dest = f.dest(0, mine, d);
            if (dest == mine && d != 4) {
                continue;
            }
            double value = own.life[d] * 2000.;
            if (own.life[d] == f.h) {

                policy.addSurvivalValue(value, candidate, d, dest);
            } else {
                value += gains.attack * 5 + gains.excavate;
            }
            candidate.applyBlockCost(value, d, dest);
            value += collision[place][d];
            value += .055 * noise();
            if (value > best.val) {
                best = {d, place, value};
            }
        }
    }

    return best;
}
} // namespace xy

// ---- 八代/search/ring.hpp ----

// 八格环的双人状态表，以及最后一次缩圈前的走廊判断。

namespace xy {
namespace Ring {
using U = uint64_t;
using Id = uint16_t;
using Byte = uint8_t;
// For the fixed fuse (4), capacity (2) and two-player, empty eight-cell
// ring these are the exact counts of the reachable graph after quotienting
// rotations and reflections. A changed ruleset must fall back, never overflow.
constexpr int S = 26295, E = 210021, L = 83200, H = 25, M = 65536;
constexpr int LOSS = S;
static U states[S];
static Id bucket[M], links[E], parents[L];
static uint32_t offset[S + 1];
static Byte blast[256][8], turnMask[16][256], turnCell[16][8];
static int size, depthDone;
static bool valid;

struct Node {
    uint32_t begin;
    Byte an, bn, move[6];
};

static Node nodes[S];
// Last three entries are absorbing outcomes. Each byte contains the
// guaranteed lower/upper bound (two bits each) and the action (four bits).
static Byte policy[H + 1][S + 3], marked[S];
static float score[2][S + 3];
static Id dirty[2][S];

static int locate(U key, bool add) {
    unsigned h = unsigned((key * 0x9e3779b97f4a7c15ULL) >> 48);
    for (; bucket[h]; h = (h + 1) & (M - 1)) {
        int i = bucket[h] - 1;
        if (states[i] == key) {
            return i;
        }
    }
    if (!add || size >= S) {
        return -1;
    }
    states[size] = key;
    bucket[h] = size + 1;
    return size++;
}

// In one turn the blast and obstacles depend only on the two drop bits,
// even if the players collide. Build each of the four layers just once.
struct Status {
    struct Effect {
        unsigned occ, hit[2], lethal;
        Byte left[2][4];
    };

    int a, b, fire[2], bomb[2][5];
    unsigned taken[2]{}, occ, made = 0, due = 0;
    Effect env[4];

    Status(U s) {
        a = s & 7;
        b = (s >> 3) & 7;
        for (int p = 0; p < 2; p++) {
            fire[p] = (s >> (6 + p * 8)) & 255;
            for (int j = 0; j < 4; j++) {
                int z = bomb[p][j] = int((s >> (22 + p * 16 + j * 4)) & 15) - 1;
                if (z >= 0) {
                    taken[p] |= 1u << z;
                    if (!j) {
                        due |= 1u << z;
                    }
                }
            }
        }
        occ = taken[0] | taken[1];
    }

    int moves(int p, int* m) const {
        int n = 0, c = p ? b : a;
        bool can = __builtin_popcount(taken[p]) < 2 && !(occ >> c & 1);
        for (int d = -1; d <= 1; d++) {
            int to = (c + d) & 7;
            if (d != 0 && (occ >> to & 1)) {
                continue;
            }
            m[n++] = to;
            if (can) {
                m[n++] = to + 8;
            }
        }
        return n;
    }

    void prepare(unsigned mask) {
        made |= 1u << mask;
        Effect& e = env[mask];
        int pos[2] = {a, b};
        const unsigned ours = taken[0] | ((mask & 1) << a);
        e.occ = ours | taken[1] | ((mask >> 1) << b);
        e.hit[0] = e.hit[1] = 0;
        unsigned q = due | (e.occ & (fire[0] | fire[1])), gone = 0;
        while (q) {
            int c = __builtin_ctz(q);
            unsigned u = 1u << c;
            gone |= u;
            unsigned hit = blast[e.occ][c];
            e.hit[!(ours & u)] |= hit;
            q = (q | (e.occ & hit)) & ~gone;
        }
        e.lethal = e.hit[0] | e.hit[1] | fire[0] | fire[1];
        for (int p = 0; p < 2; p++) {
            bomb[p][4] = (mask >> p & 1) ? pos[p] : -1;
            for (int j = 1; j < 5; j++) {
                int z = bomb[p][j];
                e.left[p][j - 1] = (z >= 0 && !(gone >> z & 1)) ? z + 1 : 0;
            }
        }
    }

    U next(int A, int B) {
        unsigned mask = (A >> 3) + 2 * (B >> 3);
        if (!(made >> mask & 1)) {
            prepare(mask);
        }
        const Effect& e = env[mask];
        int x = A & 7, y = B & 7;
        if (e.occ >> x & 1) {
            x = a;
        }
        if (e.occ >> y & 1) {
            y = b;
        }
        if (x == y) {
            x = a;
            y = b;
        }
        if (e.lethal & ((1u << x) | (1u << y))) {
            if (!(e.lethal >> x & 1)) {
                return 2;
            }
            if (!(e.lethal >> y & 1)) {
                return 0;
            }
            return 1 + ((fire[0] | e.hit[0]) >> y & 1) - ((fire[1] | e.hit[1]) >> x & 1);
        }
        int t = x + 8 * (((y - x) & 7) > 4);
        U key = (x & 1) | (turnCell[t][y] << 3) | (turnMask[t][e.hit[0]] << 6) |
                (turnMask[t][e.hit[1]] << 14);
        for (int p = 0; p < 2; p++) {
            for (int j = 0; j < 4; j++) {
                int z = e.left[p][j];
                if (z) {
                    key |= U(turnCell[t][z - 1] + 1) << (22 + 16 * p + 4 * j);
                }
            }
        }
        return key;
    }
};

void setup() {
    if (valid || size || EVERY > H || EVERY < 1) {
        return;
    }
    for (int t = 0; t < 16; t++) {
        for (int z = 0; z < 8; z++) {
            turnCell[t][z] = ((t & 1) + (t >= 8 ? -1 : 1) * (z - (t & 7))) & 7;
        }
    }
    for (unsigned mask = 0; mask < 256; mask++) {
        for (int t = 0; t < 16; t++) {
            if (mask) {
                turnMask[t][mask] =
                    turnMask[t][mask & (mask - 1)] | (1 << turnCell[t][__builtin_ctz(mask)]);
            }
        }
        for (int c = 0; c < 8; c++) {
            unsigned hit = 1u << c;
            for (int d = -1; d <= 1; d += 2) {
                int z = (c + d) & 7;
                hit |= 1 << z;
                if ((z & 1) && !(mask >> z & 1)) {
                    hit |= 1 << ((z + d) & 7);
                }
            }
            blast[mask][c] = hit;
        }
    }
    for (int a = 0; a <= 1; a++) {
        for (int b = a + 1; b <= a + 4; b++) {
            locate(a + (b << 3), true);
        }
    }
    int edges = 0, live = 0;
    for (int i = 0; i < size; i++) {
        Status st(states[i]);
        Node& n = nodes[i];
        int aa[6], bb[6];
        n.an = st.moves(0, aa);
        n.bn = st.moves(1, bb);
        n.begin = edges;
        if (edges + n.an * n.bn > E) {
            return;
        }
        for (int j = 0; j < n.an; j++) {
            n.move[j] = aa[j];
            for (int k = 0; k < n.bn; k++) {
                U v = st.next(aa[j], bb[k]);
                int id = v < 3 ? int(v) + LOSS : locate(v, true);
                if (id < 0) {
                    return;
                }
                if (id < S) {
                    offset[id + 1]++;
                    live++;
                }
                links[edges++] = Id(id);
            }
        }
    }
    if (size != S || edges != E || live != L) {
        return;
    }
    // Reverse CSR, for changes that can affect a predecessor's next layer.
    for (int i = 1; i <= S; i++) {
        offset[i] += offset[i - 1];
    }
    for (int i = S - 1; i >= 0; i--) {
        const auto& n = nodes[i];
        int end = n.begin + n.an * n.bn;
        for (int j = n.begin; j < end; j++) {
            if (links[j] < S) {
                parents[--offset[links[j] + 1]] = i;
            }
        }
    }
    for (int i = 0; i < S; i++) {
        offset[i] = offset[i + 1];
    }
    offset[S] = L;
    valid = true;
}

void solve() {
    if (!valid || depthDone >= EVERY) {
        return;
    }
    auto *cur = score[0], *next = score[1];
    for (int i = 0; i < S; i++) {
        dirty[0][i] = i;
        policy[0][i] = 0x50;
    }
    for (int i = 0; i < 3; i++) {
        cur[S + i] = next[S + i] = float(i - 1);
        policy[0][S + i] = Byte(i * 0x50);
    }
    int count = S;
    for (int depth = 1; depth <= EVERY; depth++) {
        const Byte* prev = policy[depth - 1];
        Byte* row = policy[depth];
        __builtin_memcpy(row, prev, sizeof(policy[0]));
        Id *list = dirty[(depth - 1) & 1], *pending = dirty[depth & 1];
        int todo = 0;
        for (int r = 0; r < count; r++) {
            int i = list[r];
            const Node& n = nodes[i];
            int lo = 0, hi = 2;
            int bl[6], bh[6] = {};
            const Id* child = links + n.begin;
            for (int a = 0; a < n.an; a++) {
                int l = 2;
                for (int b = 0; b < n.bn; b++) {
                    int v = prev[*child++];
                    l = min(l, v >> 6);
                    bh[b] = max(bh[b], (v >> 4) & 3);
                }
                lo = max(lo, l);
                bl[a] = l;
            }
            for (int b = 0; b < n.bn; b++) {
                hi = min(hi, bh[b]);
            }
            float best = -1e9;
            int chosen = 0;
            for (int a = 0; a < n.an; a++) {
                if (bl[a] < lo) {
                    continue;
                }
                float sum = 0, den = 0, worst = 1;
                const Id* line = links + n.begin + a * n.bn;
                for (int b = 0; b < n.bn; b++) {
                    float wt = bh[b] == hi ? 1.f : .08f;
                    float v = cur[line[b]];
                    sum += wt * v;
                    den += wt;
                    worst = min(worst, v);
                }
                float v = .7f * sum / den + .3f * worst;
                if (n.move[a] >= 8 && depth >= 5) {
                    v += .09f;
                }
                if (v > best) {
                    best = v;
                    chosen = n.move[a];
                }
            }
            row[i] = Byte((lo << 6) | (hi << 4) | chosen);
            next[i] = best;
            // Only bounds and pressure enter a parent, not the chosen action.
            if (((row[i] ^ prev[i]) & 0xf0) || best != cur[i]) {
                for (uint32_t j = offset[i]; j < offset[i + 1]; j++) {
                    Id p = parents[j];
                    if (marked[p] != depth) {
                        marked[p] = depth;
                        pending[todo++] = p;
                    }
                }
            }
        }
        // Commit only after the whole layer. Unchanged cells retain their value.
        for (int r = 0; r < count; r++) {
            Id i = list[r];
            cur[i] = next[i];
        }
        // Exactly when a newly placed bomb becomes relevant the tie-break changes.
        if (depth == 4) {
            for (int i = 0; i < S; i++) {
                if (nodes[i].an >= 2 && nodes[i].move[1] >= 8 && marked[i] != depth) {
                    pending[todo++] = i;
                }
            }
        }
        count = todo;
        depthDone = depth;
    }
}

// States entering the ring from an unusual position can fall outside the
// reachable closure. In that event, let the general search handle them.
bool lookup(int e, Decision& out) {
    int remain = EXTINCTION - T, center = C / 2;
    if (!valid || remain < 1 || remain > depthDone) {
        return false;
    }
    int cells[8] = {center - N - 1, center - N, center - N + 1, center + 1,
                    center + N + 1, center + N, center + N - 1, center - 1};
    for (int c : cells) {
        if (board[c] != '.') {
            return false;
        }
    }
    auto pos = [&](int c) {
        for (int i = 0; i < 8; i++) {
            if (cells[i] == c) {
                return i;
            }
        }
        return 8;
    };
    int x = pos(ps[ME].c), y = pos(ps[e].c);
    if (x > 7 || y > 7 || x == y) {
        return false;
    }
    int sign = (((y - x) & 7) > 4) ? -1 : 1;
    const auto& place = turnCell[x + 8 * (sign < 0)];
    U key = place[x] | (place[y] << 3);
    for (auto s : sources) {
        if (s.end >= T) {
            int z = pos(s.c);
            if (z == 8) {
                continue;
            }
            if (s.owner != ME && s.owner != e) {
                return false;
            }
            key |= 1ull << (6 + 8 * (s.owner == e) + place[z]);
        }
    }
    for (auto b : bombs) {
        int z = pos(b.c);
        if (z == 8) {
            continue;
        }
        if (b.owner != ME && b.owner != e) {
            return false;
        }
        if (b.at < T || b.at - T > 3) {
            return false;
        }
        key |= U(place[z] + 1) << (22 + 16 * (b.owner == e) + 4 * (b.at - T));
    }
    int i = locate(key, false);
    if (i < 0) {
        return false;
    }
    int v = policy[remain][i], lo = (v >> 6) - 1, hi = ((v >> 4) & 3) - 1;
    if (lo < 0 && hi >= 0) {
        return false; // A mixed strategy may save a losing line.
    }
    int c = cells[(x + sign * ((v & 7) - (x & 1))) & 7];
    for (int d = 0; d < 5; d++) {
        if (nb[ps[ME].c][d] == c) {
            out = {d, (v >> 3) & 1, double(lo * 1000)};
            return true;
        }
    }
    return false;
}
} // namespace Ring

namespace EndRace {

struct Corridor {
    int cells[8], ids[PMAX], count = 0, ord[CMAX], pos[PMAX];

    Corridor() {
        fill(ord, ord + C, -1);
        int m = C / 2;
        int c[8] = {m - N - 1, m - N, m - N + 1, m + 1, m + N + 1, m + N, m + N - 1, m - 1};
        for (int k = 0; k < 8; k++) {
            cells[k] = c[k];
            ord[c[k]] = k;
        }
        ids[count++] = ME;
        for (int i = 0; i < P; i++) {
            if (i != ME && ps[i].alive) {
                ids[count++] = i;
            }
        }
        for (int i = 0; i < count; i++) {
            pos[i] = ord[ps[ids[i]].c];
        }
    }

    bool ready() {
        for (auto f : flames) {
            if (f.end >= T) {
                return false;
            }
        }
        for (int c : cells) {
            if (board[c] != '.') {
                return false;
            }
        }
        for (int i = 0; i < count; i++) {
            if (pos[i] < 0) {
                return false;
            }
        }
        return true;
    }

    // New volley on a dry inner ring, just before the final simultaneous tie.
    // If another player can block our immediate destination, don't rely on it.
    bool choose(Decision& choice) {
        if (!ready()) {
            return false;
        }
        bool first = true;
        int behind = 0;
        for (int p = 1; p < count; p++) {
            const double diff = ps[ME].kills - ps[ids[p]].kills;
            if (diff <= 1e-6) {
                first = false;
            }
            if (diff < -1e-6) {
                behind++;
            }
        }
        if (first || !canBomb(ME) || (!behind && count == 2)) {
            return false;
        }
        int c = pos[0], goal = -1;
        double best = -1e6;
        for (int d : {-1, 1}) {
            int z = (c + d) & 7;
            int a = (c + 2 * d) & 7, b = (c + 3 * d) & 7;
            double overlap = 0;
            for (int p = 1; p < count; p++) {
                if (pos[p] == z) {
                    overlap += 6;
                }
                if (pos[p] == a) {
                    overlap += 2.5;
                }
                if (pos[p] == b) {
                    overlap += .8;
                }
            }
            double v = 4 - overlap;
            if (v > best) {
                best = v;
                goal = z;
            }
        }
        if (!behind && best < 1.5) {
            return false;
        }
        if (!behind && (c & 1) && best < 3.) {
            return false;
        }
        choice = {directionTo(cells[c], cells[goal]), 1, best};
        return true;
    }
};
} // namespace EndRace
} // namespace xy

// ---- 八代/search/small_board.hpp ----

// 小地图上仅余两人时，联合搜索两人的移动和放置，用混合策略处理同时行动。

namespace xy::Small {
// Small-board full game search. Unlike the fixed-schedule movement game below,
// this includes both players' future bomb placements and all chain reactions.
using U = uint64_t;

struct State {
    U crates = 0, bomb[2][5]{}, fire[2]{};
    uint8_t pos[2]{}, k = 0;
    int16_t result = 2001;
};

struct Entry {
    U key = 0;
    int16_t value = 0;
    uint8_t depth = 0, flag = 0;
    uint32_t stamp = 0;
};

static Entry table[1 << 18];
static uint32_t stamp = 0;

struct Solver {
    int enemy, K = 0, cells[64], index[CMAX], next[64][5], ray[64][4][3];
    U bits[64], available[32], adj[64], zBomb[2][5][64], zFire[2][64], zCrate[64], zPos[2][64],
        zTime[32];
    double killDiff;
    State initial;
    chrono::steady_clock::time_point deadline;
    bool aborted = false;
    int nodes = 0;

    Solver(int e, chrono::steady_clock::time_point end)
        : enemy(e), killDiff(ps[ME].kills - ps[e].kills), deadline(end) {
        fill(index, index + C, -1);
        for (int c = 0; c < C; c++) {
            if (board[c] != '#') {
                index[c] = K;
                cells[K] = c;
                bits[K] = 1ULL << K;
                K++;
            }
        }
        for (int i = 0; i < K; i++) {
            int c = cells[i];
            if (board[c] == '+') {
                initial.crates |= bits[i];
            }
            adj[i] = 0;
            for (int d = 0; d < 5; d++) {
                int z = nb[c][d];
                next[i][d] = z >= 0 ? index[z] : -1;
                if (d < 4 && next[i][d] >= 0) {
                    adj[i] |= bits[next[i][d]];
                }
            }
            for (int d = 0; d < 4; d++) {
                int z = c;
                for (int r = 0; r < 3; r++) {
                    z = z < 0 ? -1 : nb[z][d];
                    ray[i][d][r] = z < 0 ? -1 : index[z];
                }
            }
        }
        for (int k = 0; k < 32; k++) {
            available[k] = 0;
            for (int i = 0; i < K; i++) {
                if (collapse[cells[i]] > T + k) {
                    available[k] |= bits[i];
                }
            }
        }
        initial.pos[0] = index[ps[ME].c];
        initial.pos[1] = index[ps[e].c];
        for (auto b : bombs) {
            int owner = b.owner == ME ? 0 : 1;
            initial.bomb[owner][clamp(b.at - T, 0, 4)] |= bits[index[b.c]];
        }
        for (auto s : sources) {
            if (s.end >= T) {
                int owner = s.owner == ME ? 0 : 1;
                initial.fire[owner] |= bits[index[s.c]];
            }
        }
        // All positions are hashed independently of the move ordering RNG.
        U seed = 0x1e390dc89f3795bdULL;
        auto random = [&]() {
            seed += 0x9e3779b97f4a7c15ULL;
            U z = seed;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
            return z ^ (z >> 31);
        };
        for (int i = 0; i < K; i++) {
            zCrate[i] = random();
            for (int p = 0; p < 2; p++) {
                zPos[p][i] = random();
                zFire[p][i] = random();
                for (int k = 0; k < 5; k++) {
                    zBomb[p][k][i] = random();
                }
            }
        }
        for (auto& v : zTime) {
            v = random();
        }
        stamp++;
        if (!stamp) {
            for (auto& v : table) {
                v.stamp = 0;
            }
            stamp = 1;
        }
    }

    U allBombs(const State& s) const {
        U b = 0;
        for (auto& owner : s.bomb) {
            for (U v : owner) {
                b |= v;
            }
        }
        return b;
    }

    U neighbors(U cellsMask) const {
        U out = 0;
        while (cellsMask) {
            int c = __builtin_ctzll(cellsMask);
            cellsMask &= cellsMask - 1;
            out |= adj[c];
        }
        return out;
    }

    int outcome(bool a, bool b, U fire0, U fire1, int ca, int cb) const {
        double diff = killDiff + (!b && bool(fire0 & bits[cb])) - (!a && bool(fire1 & bits[ca]));
        double score = (a ? 1. : 0.) - (b ? 1. : 0.) + .5 * diff;
        return score > 1e-8 ? 1000 : score < -1e-8 ? -1000 : 0;
    }

    State step(const State& in, int a, int b, U* lethal = nullptr, U* walkable = nullptr) const {
        State s = in;
        int k = s.k;
        U valid = available[min(k, 31)];
        s.crates &= valid;
        for (int p = 0; p < 2; p++) {
            s.fire[p] &= valid;
            for (int t = 0; t < 5; t++) {
                s.bomb[p][t] &= valid;
            }
        }
        bool live[2] = {bool(valid & bits[s.pos[0]]), bool(valid & bits[s.pos[1]])};
        U occupied = allBombs(s);
        int actions[2] = {a, b};
        for (int p = 0; p < 2; p++) {
            if (live[p] && actions[p] >= 5 && !(occupied & bits[s.pos[p]])) {
                U own = 0;
                for (U v : s.bomb[p]) {
                    own |= v;
                }
                if (__builtin_popcountll(own) < CAP) {
                    s.bomb[p][4] |= bits[s.pos[p]];
                    occupied |= bits[s.pos[p]];
                }
            }
        }
        U floor = valid & ~s.crates;
        int dest[2];
        for (int p = 0; p < 2; p++) {
            int c = s.pos[p], z = next[c][actions[p] % 5];
            dest[p] =
                live[p] && z >= 0 && (floor & bits[z]) && (!(occupied & bits[z]) || z == c) ? z : c;
        }
        if (live[0] && live[1] && dest[0] == dest[1]) {
            dest[0] = s.pos[0];
            dest[1] = s.pos[1];
        }
        U oldfire = s.fire[0] | s.fire[1];
        U queued = s.bomb[0][0] | s.bomb[1][0] | (oldfire & occupied), exploded = 0, hit[2] = {};
        U owner0 = 0;
        for (U v : s.bomb[0]) {
            owner0 |= v;
        }
        while (queued) {
            int c = __builtin_ctzll(queued);
            queued &= queued - 1;
            if (exploded & bits[c]) {
                continue;
            }
            exploded |= bits[c];
            int owner = (owner0 & bits[c]) ? 0 : 1;
            hit[owner] |= bits[c];
            for (int d = 0; d < 4; d++) {
                for (int r = 0; r < 3; r++) {
                    int z = ray[c][d][r];
                    if (z < 0 || !(valid & bits[z])) {
                        break;
                    }
                    hit[owner] |= bits[z];
                    if (s.crates & bits[z]) {
                        break;
                    }
                    if (occupied & bits[z]) {
                        queued |= bits[z] & ~exploded;
                        break;
                    }
                }
            }
        }
        U danger = oldfire | hit[0] | hit[1];
        if (lethal) {
            *lethal = danger;
        }
        if (walkable) {
            *walkable = floor & ~occupied;
        }
        bool after[2] = {live[0] && !(danger & bits[dest[0]]), live[1] && !(danger & bits[dest[1]])};
        if (!after[0] || !after[1]) {
            s.result =
                outcome(after[0], after[1], s.fire[0] | hit[0], s.fire[1] | hit[1], dest[0], dest[1]);
        }
        s.crates &= ~(hit[0] | hit[1]);
        for (int p = 0; p < 2; p++) {
            for (int t = 0; t < 4; t++) {
                s.bomb[p][t] = s.bomb[p][t + 1] & ~exploded;
            }
            s.bomb[p][4] = 0;
            s.fire[p] = hit[p];
            s.pos[p] = dest[p];
        }
        s.k++;
        return s;
    }

    int actions(const State& s, int p, int out[ACTIONS]) const {
        U occ = allBombs(s), own = 0;
        for (U v : s.bomb[p]) {
            own |= v;
        }
        int c = s.pos[p], count = 0;
        // Capacity is evaluated after removing the contracting outer ring.
        const U valid = available[min(31, int(s.k))];
        bool drop = __builtin_popcountll(own & valid) < CAP && !(occ & bits[c]) && (valid & bits[c]);
        U floor = available[min(31, int(s.k))] & ~s.crates;
        for (int d = 0; d < 5; d++) {
            int z = next[c][d];
            if (d < 4 && (z < 0 || !(floor & bits[z]) || (occ & bits[z]))) {
                continue;
            }
            out[count++] = d;
            if (drop) {
                out[count++] = d + 5;
            }
        }
        return count;
    }

    U hash(const State& s) const {
        U h = zTime[min(31, int(s.k))] ^ zPos[0][s.pos[0]] ^ zPos[1][s.pos[1]];
        U v = s.crates;
        while (v) {
            int c = __builtin_ctzll(v);
            v &= v - 1;
            h ^= zCrate[c];
        }
        for (int p = 0; p < 2; p++) {
            v = s.fire[p];
            while (v) {
                int c = __builtin_ctzll(v);
                v &= v - 1;
                h ^= zFire[p][c];
            }
            for (int t = 0; t < 5; t++) {
                v = s.bomb[p][t];
                while (v) {
                    int c = __builtin_ctzll(v);
                    v &= v - 1;
                    h ^= zBomb[p][t][c];
                }
            }
        }
        return h;
    }

    int evaluate(const State& start) const {
        State s = start;
        U r[2] = {bits[s.pos[0]], bits[s.pos[1]]};
        int life[2] = {0, 0};
        int room[2] = {0, 0};
        for (int k = 0; k < 6; k++) {
            int now = s.k;
            U danger, walk;
            State after = step(s, 4, 4, &danger, &walk);
            for (int p = 0; p < 2; p++) {
                r[p] &= available[min(now, 31)];
                r[p] = (r[p] | (neighbors(r[p]) & walk)) & ~danger;
                if (r[p]) {
                    life[p] = k + 1;
                }
                static const array<int, 65> wt = []() {
                    array<int, 65> x{};
                    for (int j = 0; j <= 64; j++) {
                        x[j] = int(8 * log(1. + j) + .5);
                    }
                    return x;
                }();
                room[p] += wt[__builtin_popcountll(r[p])];
            }
            s = after;
            if (!available[min(int(s.k), 31)]) {
                // The next shrink terminates the board. Survivors are tied on survival.
                if (r[0] && r[1]) {
                    return killDiff > 1e-8 ? 900 : killDiff < -1e-8 ? -900 : 0;
                }
                break;
            }
        }
        if (!r[0] || !r[1]) {
            if (r[0]) {
                return 850;
            }
            if (r[1]) {
                return -850;
            }
            return life[0] > life[1] ? 800 : life[0] < life[1] ? -800 : 0;
        }
        return int(room[0] - room[1] + 4 * (__builtin_popcountll(r[0]) - __builtin_popcountll(r[1])));
    }

    int search(const State& s, int depth, int alpha, int beta) {
        if (s.result != 2001) {
            return s.result;
        }
        if ((++nodes & 127) == 0 && Clock::now() >= deadline) {
            aborted = true;
            return 0;
        }

        U key = hash(s);
        Entry& entry = table[key & ((1 << 18) - 1)];
        int preferred = -1;
        if (entry.stamp == stamp && entry.key == key) {
            preferred = entry.flag >> 2;
        }
        if (entry.stamp == stamp && entry.key == key && entry.depth >= depth) {
            int bound = entry.flag & 3;
            if (bound == 0) {
                return entry.value;
            }
            if (bound == 1) {
                alpha = max(alpha, int(entry.value));
            } else {
                beta = min(beta, int(entry.value));
            }
            if (alpha >= beta) {
                return entry.value;
            }
        }
        if (!depth) {
            int v = evaluate(s);
            entry = {key, (int16_t)v, 0, 0, stamp};
            return v;
        }
        int alphaStart = alpha, betaStart = beta;
        int aa[ACTIONS], bb[ACTIONS];
        int an = actions(s, 0, aa), bn = actions(s, 1, bb);
        for (int i = 0; i < an; i++) {
            if (aa[i] == preferred) {
                swap(aa[i], aa[0]);
            }
        }
        // Quiet moves first are a useful baseline for pruning speculative bombs.
        int best = -1100, bestAction = aa[0];
        for (int i = 0; i < an; i++) {
            int worst = 1100;
            for (int j = 0; j < bn; j++) {
                State child = step(s, aa[i], bb[j]);
                int v = search(child, depth - 1, alpha, min(beta, worst));
                if (aborted) {
                    return 0;
                }
                worst = min(worst, v);
                if (worst <= alpha) {
                    break;
                }
            }
            if (worst > best) {
                best = worst;
                bestAction = aa[i];
            }
            alpha = max(alpha, best);
            if (alpha >= beta) {
                break;
            }
        }
        entry = {key, (int16_t)best, (uint8_t)depth,
                 (uint8_t)((best <= alphaStart  ? 2
                            : best >= betaStart ? 1
                                                : 0) |
                           (bestAction << 2)),
                 stamp};
        return best;
    }

    Decision choose(Decision fallback) {
        int aa[ACTIONS], bb[ACTIONS], an = actions(initial, 0, aa), bn = actions(initial, 1, bb);
        int preferred = fallback.d + 5 * fallback.b;
        for (int i = 0; i < an; i++) {
            if (aa[i] == preferred) {
                swap(aa[0], aa[i]);
            }
        }
        Decision chosen = fallback;
        double finalPolicy[ACTIONS] = {};
        int policyActions[ACTIONS], policyCount = 0;
        for (int depth = 1; depth <= 9; depth++) {
            int best = -1100, choice = -1;
            double bestAverage = -1e10;
            int matrix[ACTIONS][ACTIONS]{};
            for (int i = 0; i < an; i++) {
                int worst = 1100;
                double average = 0;
                for (int j = 0; j < bn; j++) {
                    int v = search(step(initial, aa[i], bb[j]), depth - 1, -1100, 1100);
                    if (aborted) {
                        break;
                    }
                    matrix[i][j] = v;
                    worst = min(worst, v);
                    average += v;
                }
                if (aborted) {
                    break;
                }
                // Prefer a placement if the worst reply and average outcomes are close.
                if (aa[i] >= 5) {
                    average += bn * 1.;
                }
                if (worst > best || (worst == best && average > bestAverage + .01)) {
                    best = worst;
                    choice = aa[i];
                    bestAverage = average;
                }
            }
            if (aborted || choice < 0) {
                break;
            }
            chosen = {choice % 5, choice / 5, double(best)};
            // Fictitious play supplies a mixed maximin strategy when deterministic
            // actions are exploitable by a different simultaneous counter-move each.
            double rowCount[ACTIONS] = {}, rowSum[ACTIONS] = {}, colSum[ACTIONS] = {};
            for (int iteration = 0; iteration < 600; iteration++) {
                int ri = 0, cj = 0;
                for (int i = 1; i < an; i++) {
                    if (rowSum[i] > rowSum[ri]) {
                        ri = i;
                    }
                }
                for (int j = 1; j < bn; j++) {
                    if (colSum[j] < colSum[cj]) {
                        cj = j;
                    }
                }
                rowCount[ri]++;
                for (int i = 0; i < an; i++) {
                    rowSum[i] += matrix[i][cj];
                }
                for (int j = 0; j < bn; j++) {
                    colSum[j] += matrix[ri][j];
                }
            }
            double lower = 1e9;
            for (int j = 0; j < bn; j++) {
                lower = min(lower, colSum[j] / 600.);
            }
            policyCount = 0;
            if (lower > best + 8) {
                policyCount = an;
                for (int i = 0; i < an; i++) {
                    policyActions[i] = aa[i];
                    finalPolicy[i] = rowCount[i] / 600.;
                }
            }
            for (int i = 0; i < an; i++) {
                if (aa[i] == choice) {
                    swap(aa[0], aa[i]);
                }
            }
            if (best >= 1000) {
                break;
            }
        }
        if (policyCount) {
            double draw = noise();
            for (int i = 0; i < policyCount; i++) {
                draw -= finalPolicy[i];
                if (draw <= 0) {
                    chosen.d = policyActions[i] % 5;
                    chosen.b = policyActions[i] / 5;
                    break;
                }
            }
        }
        return chosen;
    }
};
} // namespace xy::Small

// ---- 八代/policy/traffic.hpp ----

// 评估拥堵与退路，并在八格环只剩三人时进行联合走位搜索。

namespace xy {
// For each move compute the number of escape routes at the next fork that
// remain after opponents contest our path. Use actual future obstacles;
// approaching a cell with no legal unoccupied exit can be fatal in a crowd.
struct Traffic {
    double cost[5]{};

    Traffic(const Forecast& f, int mine) {
        if (aliveCount < 3 || f.h < 3 || enemyDist[mine] > 4) {
            return;
        }
        uint16_t near[CMAX] = {}, next[CMAX] = {};
        for (int i = 0; i < P; i++) {
            if (i != ME && ps[i].alive) {
                int c = ps[i].c;
                if (!f.open[0][c]) {
                    continue;
                }
                for (int d = 0; d < 5; d++) {
                    int z = f.dest(0, c, d);
                    if (!f.safe[0][z] || !f.open[1][z]) {
                        continue;
                    }
                    near[z] |= 1u << i;
                    for (int e = 0; e < 5; e++) {
                        next[f.dest(1, z, e)] |= 1u << i;
                    }
                }
            }
        }
        for (int d = 0; d < 5; d++) {
            int z = f.dest(0, mine, d);
            if (!f.safe[0][z] || !f.open[1][z]) {
                continue;
            }
            int safe = 0, free = 0, challenged = 0;
            double width = 0;
            bool wait = f.safe[1][z] && f.good[2][z];
            for (int e = 0; e < 4; e++) {
                int y = f.dest(1, z, e);
                if (y == z || !f.safe[1][y] || !f.good[2][y]) {
                    continue;
                }
                safe++;
                if (!next[y]) {
                    free++;
                }
                if (near[y]) {
                    challenged++;
                }
                width += next[y] ? (near[y] ? .2 : .55) : 1.;
            }
            if (!wait && !free) {
                cost[d] += safe > 1 ? 5 : challenged ? 50 : 15;
            }
            if (!safe) {
                cost[d] += 4;
            }
            if (near[z] && mine != z) {
                cost[d] += 3;
            }
            cost[d] += 1.3 * (3. - width);
        }
    }
};

namespace Swarm {
// Each cell holds the set of rivals that can reach it on a viable route.
// The reverse pass prices a contested move using its *actual* fallback
// (staying in the previous square), not just its intended destination.
struct Gates {
    float bias[5]{}, pressure = 0;
    static constexpr int D = 7;

    Gates(const Forecast& f, int mine, bool place) {
        if (aliveCount < 3 || f.h < 2 || enemyDist[mine] > 9) {
            return;
        }
        int h = min(D, f.h);
        uint16_t paths[D + 1][CMAX] = {};
        for (int i = 0; i < P; i++) {
            if (i != ME && ps[i].alive) {
                paths[0][ps[i].c] = uint16_t(1u << i);
            }
        }
        for (int k = 0; k < h; k++) {
            for (int c : active) {
                uint16_t mask = paths[k][c];
                if (!mask || !f.open[k][c]) {
                    continue;
                }
                for (int d = 0; d < 5; d++) {
                    int z = f.dest(k, c, d);
                    if (f.safe[k][z] && f.good[k + 1][z]) {
                        paths[k + 1][z] |= mask;
                    }
                }
            }
        }
        // Forced gates: if the only viable reply of a rival lands on our
        // current square, holding it for one more turn is sometimes decisive.
        unsigned seen = 0, multi = 0;
        for (int c : active) {
            multi |= seen & paths[1][c];
            seen |= paths[1][c];
        }
        unsigned forced = seen & ~multi;
        float val[2][CMAX]{};
        const bool late = EXTINCTION - T <= 4 * EVERY;
        for (int c : active) {
            if (!f.good[h][c]) {
                continue;
            }
            float depth = float(max(-4, edge[c] - targetDepth));
            val[h & 1][c] = (late ? 1.25f : .24f) * depth + .42f * degree[c];
        }
        for (int k = h - 1; k >= 0; k--) {
            auto &next = val[(k + 1) & 1], &cur = val[k & 1];
            for (int c : active) {
                if (!f.open[k][c] || (!k && c != mine)) {
                    cur[c] = -110;
                    continue;
                }
                float wait = f.safe[k][c] && f.good[k + 1][c] ? next[c] : -110;
                float best = -110;
                int free = 0;
                for (int d = 0; d < 5; d++) {
                    int z = f.dest(k, c, d);
                    if (z == c && d != 4) {
                        continue;
                    }
                    if (!f.safe[k][z] || !f.good[k + 1][z]) {
                        continue;
                    }
                    unsigned rivals = paths[k + 1][z];
                    float v = next[z];
                    if (c != z && rivals) {
                        int many = __builtin_popcount(rivals);
                        float jam =
                            min(.85f, ((paths[k][z] & rivals) ? .48f : .23f) + .14f * (many - 1)) /
                            (1 + .32f * k);
                        v -= jam * (1.5f + max(0.f, v - wait));
                    } else {
                        free++;
                    }
                    // Deny a narrow crossing only when our stay and our move both work.
                    if (!k && rivals && wait > -10) {
                        if (z == c && (forced & rivals)) {
                            v += 32;
                        } else if (z != c && (forced & rivals) && !(paths[0][z] & rivals)) {
                            v += 8;
                        }
                    }
                    if (!k) {
                        bias[d] = v;
                    }
                    best = max(best, v);
                }
                cur[c] = best < -100 ? -110 : .82f * best + .45f * min(free, 3);
            }
        }
        if (place) {
            // Reward a cut near the *next* shrinking boundary, before the last
            // expansion horizon erases the information about a temporary trap.
            for (int i = 0; i < P; i++) {
                if (i != ME && ps[i].alive && distme[ps[i].c] <= 5) {
                    int c = ps[i].c;
                    if (!f.open[0][c]) {
                        continue;
                    }
                    if (!f.safe[min(h - 1, FUSE)][c] && collapse[c] > T + FUSE) {
                        int exits = 0;
                        for (int k = 0; k < 4; k++) {
                            int v = f.dest(0, c, k);
                            exits += v != c && f.safe[0][v] && f.good[1][v];
                        }
                        if (exits <= 1 && collapse[c] <= T + 10) {
                            pressure += 4.f;
                        }
                    }
                }
            }
        }
    }
};

// With three players in the last eight squares, there are only 8*7*6
// legal joint positions. Fixed schedules permit an exact simultaneous
// movement update; replies are weighted by individual survival routes.
// A schedule ends on the first death. Remaining survivors share the
// projected survival points; the model is a heuristic, not a solved game.
struct Trio {
    int p[3], cell[8], x[3], h;
    float merit[2][5];

    static int pack(int a, int b, int c) { return a | (b << 3) | (c << 6); }

    static int resolve(int a, int b, int c, int x, int y, int z) {
        // Two equal targets pin that pair. A player following either one
        // also stays. A swap or a chain of three distinct targets is legal.
        if (x == y) {
            x = a;
            y = b;
            if (z == a || z == b) {
                z = c;
            }
        } else if (x == z) {
            x = a;
            z = c;
            if (y == a || y == c) {
                y = b;
            }
        } else if (y == z) {
            y = b;
            z = c;
            if (x == b || x == c) {
                x = a;
            }
        }
        return pack(x, y, z);
    }

    bool init() {
        if (N % 4 != 1 || aliveCount != 3 || EXTINCTION - T > EVERY || EXTINCTION <= T) {
            return false;
        }
        if (bombs.empty() && EXTINCTION - T < 5) {
            return false;
        }
        int m = C / 2,
            cells[8] = {m - N - 1, m - N, m - N + 1, m + 1, m + N + 1, m + N, m + N - 1, m - 1};
        for (int j = 0; j < 8; j++) {
            cell[j] = cells[j];
            if (board[cell[j]] != '.') {
                return false;
            }
        }
        p[0] = ME;
        int k = 1;
        for (int i = 0; i < P; i++) {
            if (i != ME && ps[i].alive) {
                p[k++] = i;
            }
        }
        for (int i = 0; i < 3; i++) {
            int u = 0;
            while (u < 8 && ps[p[i]].c != cell[u]) {
                u++;
            }
            if (u == 8) {
                return false;
            }
            x[i] = u;
        }
        h = min(6, EXTINCTION - T);
        for (auto& row : merit) {
            for (auto& v : row) {
                v = -1e6f;
            }
        }
        return true;
    }

    float terminal(const Forecast& f, int k, int a, int b, int c, int dead) const {
        int at[3] = {a, b, c};
        double points[3];
        for (int i = 0; i < 3; i++) {
            points[i] = ps[p[i]].kills + ((dead >> i & 1) ? 0 : 3);
        }
        for (int i = 0; i < 3; i++) {
            if (dead >> i & 1) {
                unsigned own = f.owners[k][cell[at[i]]] & ~(1u << p[i]);
                if (own) {
                    double share = 1. / __builtin_popcount(own);
                    for (int j = 0; j < 3; j++) {
                        if (own >> p[j] & 1) {
                            points[j] += share;
                        }
                    }
                }
            }
        }
        float score = 0;
        for (int j = 1; j < 3; j++) {
            score += points[0] > points[j] + 1e-6 ? 1.f : points[0] < points[j] - 1e-6 ? -1.f : 0.f;
        }
        if (dead) {
            score += (dead & 1) ? -.5f : .28f;
        }
        return score;
    }

    void plan(int drop) {
        auto bs = bombs;
        if (drop) {
            bs.push_back({ME, ps[ME].c, T + FUSE, T});
        }
        Forecast f(bs, h, true);
        uint8_t allowed[6][8]{}, viable[6][8]{}, live[6]{}, reach[7][3]{};
        for (int j = 0; j < 3; j++) {
            reach[0][j] = uint8_t(1 << x[j]);
        }
        for (int k = 0; k < h; k++) {
            for (int a = 0; a < 8; a++) {
                if (f.safe[k][cell[a]]) {
                    live[k] |= 1 << a;
                }
                for (int off : {-1, 0, 1}) {
                    int u = (a + off) & 7, z = cell[u];
                    if (off && f.occupied[k][z]) {
                        continue;
                    }
                    allowed[k][a] |= 1 << u;
                    if (f.safe[k][z] && f.good[k + 1][z]) {
                        viable[k][a] |= 1 << u;
                    }
                }
                for (int j = 0; j < 3; j++) {
                    if (reach[k][j] >> a & 1) {
                        reach[k + 1][j] |= allowed[k][a];
                    }
                }
            }
        }
        float score[2][512];
        float quiet = terminal(f, 0, 0, 0, 0, 0);
        // Every joint landing may be generated by up to 27 distinct
        // predecessor tuples. Charge its utility once, before processing them.
        if (!drop && bombs.empty() && flames.empty()) {
            for (int d = 0; d < 5; d++) {
                if (f.dest(0, cell[x[0]], d) != cell[x[0]] || d == 4) {
                    merit[0][d] = quiet;
                }
            }
            return;
        }
        fill_n(score[h & 1], 512, quiet);
        for (int k = h - 1; k >= 0; k--) {
            auto &next = score[(k + 1) & 1], &cur = score[k & 1];
            if (live[k] != 255) {
                for (int u = 0; u < 8; u++) {
                    for (int v = 0; v < 8; v++) {
                        if (u != v) {
                            for (int w = 0; w < 8; w++) {
                                if (w != v && w != u) {
                                    int dead = 7 ^ (((live[k] >> u) & 1) | (((live[k] >> v) & 1) << 1) |
                                                    (((live[k] >> w) & 1) << 2));
                                    if (dead) {
                                        next[pack(u, v, w)] = terminal(f, k, u, v, w, dead);
                                    }
                                }
                            }
                        }
                    }
                }
            }
            for (unsigned aa = reach[k][0]; aa; aa &= aa - 1) {
                int a = __builtin_ctz(aa);
                for (unsigned bb = reach[k][1] & ~(1u << a); bb; bb &= bb - 1) {
                    int b = __builtin_ctz(bb);
                    int m1 = viable[k][b] ? viable[k][b] : allowed[k][b];
                    for (unsigned cc = reach[k][2] & ~((1u << a) | (1u << b)); cc; cc &= cc - 1) {
                        int c = __builtin_ctz(cc);
                        int m2 = viable[k][c] ? viable[k][c] : allowed[k][c];
                        float best = -100;
                        for (unsigned ax = allowed[k][a]; ax; ax &= ax - 1) {
                            int i = __builtin_ctz(ax);
                            float mean = 0, worst = 100, weights = 0;
                            for (unsigned by = m1; by; by &= by - 1) {
                                int j = __builtin_ctz(by);
                                for (unsigned cz = m2; cz; cz &= cz - 1) {
                                    int l = __builtin_ctz(cz);
                                    int to = resolve(a, b, c, i, j, l);
                                    float q = next[to];
                                    float weight = 1 + int(j == b) + int(l == c);
                                    mean += weight * q;
                                    weights += weight;
                                    worst = min(worst, q);
                                }
                            }
                            float value = .78f * mean / weights + .22f * worst;
                            best = max(best, value);
                            if (!k) {
                                for (int d = 0; d < 5; d++) {
                                    if (nb[cell[a]][d] == cell[i]) {
                                        merit[drop][d] = value;
                                    }
                                }
                            }
                        }
                        cur[pack(a, b, c)] = best;
                    }
                }
            }
        }
    }

    void refine(Decision& choice) {
        if (!init()) {
            return;
        }
        plan(0);
        if (canBomb(ME)) {
            plan(1);
        }
        float base = merit[choice.b][choice.d], best = base;
        int move = choice.d, bomb = choice.b;
        for (int b = 0; b <= 1; b++) {
            for (int d = 0; d < 5; d++) {
                float v = merit[b][d];
                if (v > best) {
                    best = v;
                    move = d;
                    bomb = b;
                }
            }
        }
        // Keep the broad threat search for marginal differences: this joint
        // calculation holds future deployments fixed.
        if (best > base + .16f) {
            choice.d = move;
            choice.b = bomb;
        }
    }
};
} // namespace Swarm
} // namespace xy

namespace xy {

// 每种放置选择只计算一次人群和通道，再复用到五个移动方向。
struct ArenaScore {
    static constexpr int budgetMs(int place) { return place ? 14 : 9; }

    Traffic crowd;
    Swarm::Gates gates;
    double margins[5];

    ArenaScore(const Bombs& bs, const Forecast& f, int mine, int place)
        : crowd(f, mine),
          gates(f, mine, place),
          margins{} {
        // Freeze early play on cross maps until the 5 x 5 ring starts.
        const bool deploy = P > 2 && (Stage::cross() ? Stage::crossIn() <= EVERY : aliveCount > 2);
        if (deploy) {
            Stage::Reserve r(f, mine);
            for (int j = 0; j < 5; j++) {
                margins[j] = r.bias(j, place, f, mine);
            }
            Stage::joint(bs, f, mine, margins);
        }
    }

    void addSurvivalValue(double& value, const Candidate& c, int d, int dest) const {
        const auto& [f, own, risk, gains, mine, place] = c;
        const auto& [attack, excavate] = gains;
        const Reach& robust = risk.robust;
        value += margins[d];
        addMobility(value, own, f, dest, d);
        if (P > 2 && aliveCount > 2) {
            // In the final three rings, hold inner forks and deny the crossing.
            int left = collapse[dest] - T;
            if (left <= 14) {
                value -= 1.7 * (15 - left);
            }
            if (left <= 8) {
                value -= 5 * (9 - left);
            }
            value -= crowd.cost[d];
            value += gates.bias[d];
            if (place && own.width[d] >= 2 && robust.life[d] == f.h) {
                value += gates.pressure;
            }
            if (N % 4 == 3 && EXTINCTION - T <= 2 * EVERY + 8) {
                if (dest == C / 2) {
                    value += 30.;
                } else {
                    value -= 5. * (targetDepth - edge[dest]);
                }
            }
            if (EXTINCTION - T > EVERY && EXTINCTION - T <= 3 * EVERY + 5) {
                value += 4.0 * (edge[dest] - targetDepth) + .7 * degree[dest];
                if (edge[dest] == targetDepth && degree[dest] >= 3) {
                    value += 9.;
                }
            }
        }
        risk.apply(value, f, mine, dest, d);
        // Preserve mobility in duels and put more pressure on crowded groups.
        const bool duel = aliveCount == 2 && enemyDist[mine] <= 6;
        value += (duel ? .95 : 1.28) * attack + excavate;
        if (place && aliveCount > 2) {
            if (robust.life[d] < f.h) {
                value -= 1.8;
            }
            if (EXTINCTION - T <= 3 * EVERY + 5 && EXTINCTION - T > EVERY && attack < 30) {
                value -= 3.;
            }
            // A recently blocked pair is likely to remain in the line for an
            // extra turn; value the fork if we still have uncontested exits.
            if (robust.life[d] == f.h && own.width[d] >= 2 && crowd.cost[d] < 6) {
                int held = 0;
                for (int e = 0; e < P; e++) {
                    if (e != ME && ps[e].alive && previousCell[e] == ps[e].c && distme[ps[e].c] <= 3) {
                        int z = ps[e].c;
                        if ((z % N == mine % N || z / N == mine / N) &&
                            !f.safe[min(f.h - 1, FUSE)][z]) {
                            held++;
                        }
                    }
                }
                if (held > 1) {
                    value += 6. + held;
                } else if (held == 1 && attack >= 1.) {
                    value += 1.5;
                }
            }

            if (EXTINCTION - T > 3 * EVERY && robust.life[d] == f.h && attack >= .7) {
                value += min(4., attack * .95);
            }
        }
        if (place) {
            value -= duel ? 1.30 : .96;
        }
    }
};

// 当确实剩两人时，小局面搜索可以覆盖基准解。十字残局由专用规则接管。
void refineEndgame(Decision& best, int mine, Clock::time_point start) {
    if (aliveCount == 2) {
        int spaces = 0, enemy = -1;
        for (int c = 0; c < C; c++) {
            spaces += board[c] != '#';
        }
        for (int i = 0; i < P; i++) {
            if (i != ME && ps[i].alive) {
                enemy = i;
            }
        }
        bool clean = true;
        for (auto b : bombs) {
            if (b.owner != ME && b.owner != enemy) {
                clean = false;
            }
        }
        for (auto s : sources) {
            if (s.end >= T && s.owner != ME && s.owner != enemy) {
                clean = false;
            }
        }
        if (!(P > 2 && Stage::cross() && Stage::crossIn() <= EVERY) &&
            (spaces <= 32 || (spaces <= 48 && abs(collapse[mine] - T) < 12)) && clean &&
            Clock::now() < start + chrono::milliseconds(12)) {
            Small::Solver solver(enemy, start + chrono::milliseconds(12));
            best = solver.choose(best);
        }
    }
    if (P > 2 && N % 4 == 1 && aliveCount >= 3 && aliveCount <= 8 && EXTINCTION - T == 5 &&
        bombs.empty()) {
        EndRace::Corridor finish;
        finish.choose(best);
    }
    if (P > 2 && aliveCount == 3 && N % 4 == 1 && EXTINCTION - T <= EVERY &&
        Clock::now() < start + chrono::milliseconds(13)) {
        Swarm::Trio trio;
        trio.refine(best);
    }
}

Decision chooseStandard() {

    auto start = Clock::now();
    collisionDeadline = start + chrono::milliseconds(5);
    int mine = ps[ME].c;
    observeMovement(mine);
    if (T >= EXTINCTION) {
        return {4, canBomb(ME), 0};
    }
    if (!T && N % 4 == 1) {
        Ring::setup();
        Ring::solve();
        collisionDeadline = Clock::now() + chrono::milliseconds(5);
    }
    if (N % 4 == 1 && EXTINCTION - T <= EVERY) {
        int enemy = -1, count = 0;
        for (int i = 0; i < P; i++) {
            if (i != ME && ps[i].alive) {
                enemy = i;
                count++;
            }
        }
        Decision exact;
        // A guarantee of at least an equal-score draw also retains an existing
        // lead. When trailing it is better to press for a score swing than to
        // let the generic search regard every quiet line as a certain loss.
        if (count == 1 && P > 2 && EXTINCTION - T == 5 && bombs.empty() &&
            ps[ME].kills < ps[enemy].kills - 1e-5) {
            EndRace::Corridor finish;
            if (finish.choose(exact)) {
                return exact;
            }
        }
        // In a multiplayer finish a draw on survival can cost a rank.
        // If behind in credit, seek a deciding line with the score-aware solver.
        if (count == 1 && ps[ME].kills + 1e-8 >= ps[enemy].kills && Ring::lookup(enemy, exact)) {
            return exact;
        }
    }
    Forecast normal(bombs);
    updatePositionScores(normal);
    Decision finalMove;
    if (P > 2 && (Stage::finish(normal, mine, finalMove) || Stage::claim(normal, mine, finalMove))) {
        return rememberAction(mine, finalMove);
    }

    auto best = scoreMoves<ArenaScore>(normal, mine, start);
    refineEndgame(best, mine, start);
    return rememberAction(mine, best);
}
} // namespace xy

// ---- 八代/search/duel.hpp ----

// 13×13 双人局的位棋盘、置换表与迭代加深搜索。只在根节点叠加预测应答的价值。

// ---- 八代/search/opponent.hpp ----

// 只供单挑使用。交换我方与对手的历史，按对手视角评分后恢复现场。

namespace xy {
// 对手预测不加入己方的多人站位奖励。攻击权重和时间上限单独保留。
struct OpponentScore {
    static constexpr int budgetMs(int) { return 10; }

    OpponentScore(const Bombs&, const Forecast&, int, int) {}

    void addSurvivalValue(double& value, const Candidate& c, int d, int dest) const {
        addMobility(value, c.own, c.f, dest, d);
        c.risk.apply(value, c.f, c.mine, dest, d);
        value += c.gains.attack + c.gains.excavate - (c.place ? 1.1 : 0);
    }
};

Decision predictAction() {
    auto start = Clock::now();
    collisionDeadline = start + chrono::milliseconds(6);
    int mine = ps[ME].c;
    observeMovement(mine);
    if (T >= EXTINCTION) {
        return {4, canBomb(ME), 0};
    }
    Forecast normal(bombs);
    updatePositionScores(normal);
    const auto best = scoreMoves<OpponentScore>(normal, mine, start);
    return rememberAction(mine, best);
}

// The public reference policy shares the same geometry with our own searches.
// Swap only persistent per-player history. The next updatePositionScores() rebuilds the
// scratch labels from the common board before any decisions use them.
template<bool reverse> int predictOpponent() {
    static array<double, CMAX> otherVisits{};
    static int prev[2] = {-1, -1}, last[2] = {4, 4}, origin = -1, asked = 4, stuck = -1, streak = 0;
    static uint64_t seed = 0x123456789abcdefULL ^ (uint64_t((ME ^ 1) + 1) * 0x9e3779b97f4a7c15ULL);
    auto flip = [&]() {
        ME ^= 1;
        predicting = !predicting;
        for (int i = 0; i < 2; i++) {
            swap(previousCell[i], prev[i]);
            swap(lastMove[i], last[i]);
        }
        swap(lastOrigin, origin);
        swap(lastRequested, asked);
        swap(blockedCell, stuck);
        swap(blockStreak, streak);
        swap_ranges(visits.begin(), visits.begin() + C, otherVisits.begin());
        swap(rng, seed);
    };
    flip();
    auto a = predictAction();
    flip();
    return a.d + 5 * a.b;
}
} // namespace xy

namespace xy::Duel {
using U = __uint128_t;
using L = uint64_t;
constexpr int none = 121, LIVE = 19000;
U bits[122], walls[322], leftSide, rightSide;
uint8_t sq[169], go[122][5], dist[122][122];
int cell[122];
int16_t center[122], room[122];

int pop(U mask) {
    return __builtin_popcountll(L(mask)) + __builtin_popcountll(L(mask >> 64));
}

int first(U mask) {
    return L(mask) ? __builtin_ctzll(L(mask)) : 64 + __builtin_ctzll(L(mask >> 64));
}

U expand(U x) {
    return (x << 11) | (x >> 11) | ((x & ~leftSide) >> 1) | ((x & ~rightSide) << 1);
}

void init() {
    fill(sq, sq + 169, none);
    for (int z = 0; z <= 121; z++) {
        room[z] = int(44 * log(1. + z));
    }
    for (int i = 0; i < 121; i++) {
        cell[i] = (i / 11 + 1) * 13 + i % 11 + 1;
        sq[cell[i]] = i;
        bits[i] = U(1) << i;
        if (i % 11 == 0) {
            leftSide |= bits[i];
        }
        if (i % 11 == 10) {
            rightSide |= bits[i];
        }
        if (board[cell[i]] != '#') {
            for (int t = 0; t < collapse[cell[i]]; t++) {
                walls[t] |= bits[i];
            }
        }
    }
    for (int i = 0; i < 121; i++) {
        for (int d = 0; d < 5; d++) {
            go[i][d] = sq[nb[cell[i]][d]];
        }
        for (int j = 0; j < 121; j++) {
            dist[i][j] = abs(i / 11 - j / 11) + abs(i % 11 - j % 11);
        }
    }
}

struct State {
    U boxes = 0, fire[2]{};
    uint8_t b[2][4], x[2]{}, k = 0; // none denotes an empty slot

    State() {
        for (auto& r : b) {
            fill(r, r + 4, none);
        }
    }
};

struct Step {
    State s;
    U walk, hit[2], valid;
    uint8_t to[2][5];

    void build(const State& p, int mask, bool finish = true) {
        s.k = p.k + 1;
        valid = walls[T + p.k];
        s.boxes = p.boxes & valid;
        U occ = 0, own = 0, q = 0;
        for (int j = 0; j < 2; j++) {
            for (int r = 0; r < 4; r++) {
                int c = p.b[j][r];
                U u = bits[c] & valid;
                if (r) {
                    s.b[j][r - 1] = u ? c : none;
                } else {
                    q |= u;
                }
                occ |= u;
            }
            int x = p.x[j];
            if ((mask >> j & 1) && (bits[x] & valid)) {
                occ |= bits[x];
                s.b[j][3] = x;
            } else {
                s.b[j][3] = none;
            }
            if (!j) {
                own = occ;
            }
        }
        U floor = valid & ~s.boxes;
        walk = floor & ~occ;
        s.fire[0] = s.fire[1] = 0;
        q |= (p.fire[0] | p.fire[1]) & occ;
        if (q) {
            U out = 0;
            while (q) {
                int i = first(q);
                q ^= bits[i];
                out |= bits[i];
                U v = bits[i];
                for (int d = 0; d < 4; d++) {
                    int z = i;
                    for (int h = 0; h < 3; h++) {
                        z = go[z][d];
                        if (!(bits[z] & valid)) {
                            break;
                        }
                        v |= bits[z];
                        if (bits[z] & (s.boxes | occ)) {
                            break;
                        }
                    }
                }
                q |= v & occ & ~out;
                s.fire[!(bits[i] & own)] |= v;
            }
            s.boxes &= ~(s.fire[0] | s.fire[1]);
            for (auto& r : s.b) {
                for (auto& c : r) {
                    if (bits[c] & out) {
                        c = none;
                    }
                }
            }
        }
        hit[0] = (p.fire[0] & valid) | s.fire[0];
        hit[1] = (p.fire[1] & valid) | s.fire[1];
        if (finish) {
            for (int j = 0; j < 2; j++) {
                int x = p.x[j];
                s.x[j] = x;
                for (int d = 0; d < 5; d++) {
                    int z = go[x][d];
                    to[j][d] = (bits[z] & walk) ? z : x;
                }
            }
        }
    }

    int move(const State& p, int a, int b) {
        int x = to[0][a], y = to[1][b];
        bool live = valid & bits[p.x[0]], foe = valid & bits[p.x[1]];
        if ((live && foe && x == y) || !live || !foe) {
            if (live && foe) {
                x = p.x[0], y = p.x[1];
            }
            if (!live) {
                x = p.x[0];
            }
            if (!foe) {
                y = p.x[1];
            }
        }
        s.x[0] = x;
        s.x[1] = y;
        U danger = hit[0] | hit[1];
        live = live && !(danger & bits[x]);
        foe = foe && !(danger & bits[y]);
        if (live && foe) {
            return LIVE;
        }
        int net = 2 * (int(live) - int(foe)) + bool(hit[0] & bits[y]) - bool(hit[1] & bits[x]);
        return net > 0 ? 10000 - p.k : net < 0 ? -10000 + p.k : 0;
    }
};

struct Node {
    const State& p;
    Step steps[4];
    unsigned made = 0;
    int count[2]{};
    uint8_t moves[2][ACTIONS];

    Node(const State& s) : p(s) {
        U mask = walls[T + s.k], occ = 0;
        int cap[2] = {};
        for (int i = 0; i < 2; i++) {
            for (auto z : s.b[i]) {
                if (bits[z] & mask) {
                    cap[i]++, occ |= bits[z];
                }
            }
        }
        for (int i = 0; i < 2; i++) {
            int x = s.x[i];
            bool drop = cap[i] < 2 && !(occ & bits[x]) && (mask & bits[x]);
            for (int d = 0; d < 5; d++) {
                if (d == 4 || (bits[go[x][d]] & (mask & ~(occ | s.boxes)))) {
                    moves[i][count[i]++] = d;
                }
            }
            if (drop) {
                int n = count[i];
                for (int j = 0; j < n; j++) {
                    moves[i][count[i]++] = moves[i][j] + 5;
                }
            }
        }
    }

    Step& layer(int a, int b) {
        int m = (a >= 5) + 2 * (b >= 5);
        if (!(made >> m & 1)) {
            steps[m].build(p, m);
            made |= 1 << m;
        }
        return steps[m];
    }
};

// One row fits a quarter of a typical cache line. Bounds and exact values
// are at most 10000 in absolute value. Reply ordering is a hint only.
struct Entry {
    L key;
    int16_t val;
    int8_t action;
    uint8_t depth, flag;
    int8_t reply;
};

static_assert(sizeof(Entry) == 16);
static Entry tt[1 << 17];
static int generation = 0;

// An environment is independent of both players' locations. Never reuse a
// horizon across roots: generation also pins the absolute collapse schedule.
L terrainKey(const State& s) {
    L bombs;
    __builtin_memcpy(&bombs, s.b, sizeof bombs);
    L k = (bombs * 0x9e3779b97f4a7c15ULL) ^ ((L(generation) * 32 + s.k) * 0xd6e8feb86659fd93ULL);
    k ^= L(s.boxes) * 0xa0761d6478bd642fULL + L(s.boxes >> 64) * 0x8ebc6af09c88c6e3ULL;
    for (int i = 0; i < 2; i++) {
        k = (k ^ (L(s.fire[i]) + L(s.fire[i] >> 64) * 0xc6a4a7935bd1e995ULL)) * 0xe7037ed1a0b428dbULL;
    }
    k ^= k >> 31;
    k *= 0x94d049bb133111ebULL;
    return k ^ (k >> 29);
}

L hash(const State& s, [[maybe_unused]] L base) {
    return base ^ ((s.x[0] * 128 + s.x[1]) * 0xe7037ed1a0b428dbULL);
}

// The leaf heuristic assumes neither player places further bombs or blocks
// the other. Therefore its six-step reachability factorizes into two unary
// functions. For any fixed terrain, compute each distinct start only once.
// A score <= -7060 encodes the exact turn of extinction of that reach set.
struct alignas(64) Leaf {
    L key;
    U seen;
    U safe[6], walk[6];
    int16_t value[122];

    void prepare(const State& s, L tag) {
        key = tag;
        seen = 0;
        State p = s;
        for (int k = 0; k < 4; k++) {
            Step u;
            u.build(p, 0, false);
            safe[k] = u.valid & ~(u.hit[0] | u.hit[1]);
            walk[k] = u.walk;
            p = u.s;
        }
        // All fuses have expired. Only residual fire and contractions remain.
        safe[4] = walls[T + s.k + 4] & ~(p.fire[0] | p.fire[1]);
        safe[5] = walls[T + s.k + 5];
        walk[4] = walls[T + s.k + 4] & ~p.boxes;
        walk[5] = safe[5] & ~p.boxes;
    }

    int score(int start, int time) {
        U u = bits[start];
        if (seen & u) {
            return value[start];
        }
        seen |= u;
        int result = 0;
        for (int k = 0; k < 6; k++) {
            u &= walls[time + k];
            u = (u | (expand(u) & walk[k])) & safe[k];
            if (!u) {
                return value[start] = int16_t(-7100 + 8 * k);
            }
            if (k & 1) {
                int n = pop(u);
                result += room[n] * (k == 1 ? 2 : 1) + (k == 5 ? n : 0);
            }
        }
        return value[start] = int16_t(result);
    }
};

static Leaf leaves[512];

int evaluate(const State& s, L tag) {
    Leaf& e = leaves[tag & 511];
    if (e.key != tag || !e.seen) {
        e.prepare(s, tag);
    }
    int x = s.x[0], y = s.x[1], a = e.score(x, T + s.k), b = e.score(y, T + s.k);
    if (a < 0 || b < 0) {
        return a == b ? 0 : a < b ? a : -b;
    }
    return (a - b) + center[x] - center[y] - 13 * min(6, int(dist[x][y]));
}

int nodes;
bool aborted;
Clock::time_point limit;

int search(const State& s, int depth, int alpha, int beta) {
    if ((++nodes & 127) == 0 && Clock::now() >= limit) {
        aborted = true;
        return 0;
    }
    L tag = terrainKey(s), k = hash(s, tag);
    Entry& e = tt[k & ((1 << 17) - 1)];
    int pref = e.key == k ? e.action : -1;
    if (e.key == k && e.depth >= depth) {
        if (!e.flag) {
            return e.val;
        }
        if (e.flag == 1) {
            alpha = max(alpha, int(e.val));
        } else {
            beta = min(beta, int(e.val));
        }
        if (alpha >= beta) {
            return e.val;
        }
    }
    if (!depth) {
        int v = evaluate(s, tag);
        e = {k, int16_t(v), -1, 0, 0, -1};
        return v;
    }
    Node n(s);
    int lower = alpha, upper = beta, best = -11000, choice = -1, reply = -1;
    if (pref >= 0) {
        for (int j = 0; j < n.count[0]; j++) {
            if (n.moves[0][j] == pref) {
                swap(n.moves[0][j], n.moves[0][0]);
            }
        }
    }
    if (e.key == k && e.reply >= 0) {
        for (int j = 1; j < n.count[1]; j++) {
            if (n.moves[1][j] == e.reply) {
                swap(n.moves[1][j], n.moves[1][0]);
                break;
            }
        }
    }
    for (int i = 0; i < n.count[0]; i++) {
        int a = n.moves[0][i], worst = 11000, refute = 0;
        for (int j = 0; j < n.count[1]; j++) {
            int b = n.moves[1][j];
            auto& u = n.layer(a, b);
            int v = u.move(s, a % 5, b % 5);
            if (v == LIVE) {
                v = search(u.s, depth - 1, alpha, min(worst, beta));
            }
            if (aborted) {
                return 0;
            }
            if (v < worst) {
                worst = v;
                refute = j;
            }
            if (worst <= alpha) {
                break;
            }
        }
        if (worst > best) {
            best = worst;
            choice = a;
            reply = n.moves[1][refute];
        }
        // A refutation of one move often refutes the next as well.
        if (refute) {
            swap(n.moves[1][0], n.moves[1][refute]);
        }
        if ((alpha = max(alpha, best)) >= beta) {
            break;
        }
    }
    e = {k,
         int16_t(best),
         int8_t(choice),
         uint8_t(depth),
         uint8_t(best <= lower   ? 2
                 : best >= upper ? 1
                                 : 0),
         int8_t(reply)};
    return best;
}

int expected = -1, expectDrop = -1;

double trust = 0;

template<bool reverse> int model() {
    // Validate predictions against observable movement after resolving both
    // requests. Disagreement quickly reduces the model to a minor role.
    if (expected >= 0) {
        bool dropped = false;
        for (auto b : bombs) {
            if (b.owner == (ME ^ 1) && b.at == T + 3) {
                dropped = true;
            }
        }
        bool match = ps[ME ^ 1].c == expected && dropped == bool(expectDrop);

        trust = clamp(trust * .96 + (match ? .98 : -4.), -12., 20.);
    }
    return predictOpponent<reverse>();
}

State root() {
    State s;
    for (int i = 0; i < 121; i++) {
        if (board[cell[i]] == '+') {
            s.boxes |= bits[i];
        }
    }
    s.x[0] = sq[ps[ME].c];
    s.x[1] = sq[ps[ME ^ 1].c];
    for (auto b : bombs) {
        s.b[b.owner ^ ME][b.at - T] = sq[b.c];
    }
    for (auto f : sources) {
        if (f.end >= T) {
            s.fire[f.owner ^ ME] |= bits[sq[f.c]];
        }
    }
    return s;
}

void remember(Node& n, int a, int b) {
    auto& u = n.layer(a, b);
    u.move(n.p, a % 5, b % 5);
    expected = cell[u.s.x[1]];
    expectDrop = b >= 5;
}

int play(int pred, Decision fallback, Clock::time_point begin, bool shadow=true) {
    ++generation;
    State s = root();
    Node n(s);
    int x = s.x[0], y = s.x[1];
    int choice = fallback.d + 5 * fallback.b;
    if (dist[x][y] > 6 || distme[cell[y]] > 8) {
        remember(n, choice, pred);
        return choice;
    }
    double confidence = clamp((trust - 1) / 7., 0., 1.);
    for (int z = 0; z < 121; z++) {
        int m = cell[z];
        center[z] = 6 * edge[m] + 5 * degree[m] - max(0, 20 - (collapse[m] - T)) * 4;
    }
    limit = begin + chrono::milliseconds(shadow ? 13 : 25);
    nodes = 0;
    aborted = false;
    double jitter[ACTIONS];
    for (auto& j : jitter) {
        j = noise();
    }
    constexpr int MAXDEPTH = 6, NEXT_LIMIT = 24000;
    // Try the predicted reply first. The root's model score is exact once
    // that branch has returned; the worst case can only worsen afterwards.
    for (int j = 1; j < n.count[1]; j++) {
        if (n.moves[1][j] == pred) {
            swap(n.moves[1][0], n.moves[1][j]);
            break;
        }
    }
    for (int depth = 1; depth <= MAXDEPTH; depth++) {
        double best = -1e9;
        int bestMove = choice;
        for (int i = 0; i < n.count[0] && !aborted; i++) {
            int a = n.moves[0][i], worst = 11000, modelScore = 0, mean = 0;
            int z = go[x][a % 5];
            double bias = -6 * (a >= 5) + jitter[a] * 5 - 2. * visits[cell[z]] + 2 * (a == choice) -
                          7 * max(0, 10 - (collapse[cell[z]] - T));
            bool pruned = false;
            for (int j = 0; j < n.count[1]; j++) {
                int b = n.moves[1][j];
                auto& u = n.layer(a, b);
                int v = u.move(s, a % 5, b % 5);
                if (v == LIVE) {
                    v = search(u.s, depth - 1, -11000, 11000);
                }
                if (b == pred) {
                    modelScore = v;
                }
                worst = min(worst, v);
                mean += clamp(v, -550, 550);
                if (aborted) {
                    break;
                }
                int left = n.count[1] - 1 - j;
                double top = (1. - .93 * confidence) * worst + confidence * modelScore +
                             .20 * (mean + left * 550) / n.count[1];
                top += bias;
                if (modelScore > 6500 && confidence > .7) {
                    top += 4900;
                }
                if (top <= best) {
                    pruned = true;
                    break;
                }
            }
            if (pruned || aborted) {
                continue;
            }
            // Expected action at the root, adversarial replies thereafter. The
            // worst case always retains weight, even when the model fits well.
            double predicted = confidence;
            double score =
                (1. - .93 * predicted) * worst + predicted * modelScore + .20 * mean / n.count[1];
            score += bias;
            if (modelScore > 6500 && confidence > .7) {
                score += 4900;
            }
            if (score > best) {
                best = score;
                bestMove = a;
            }
        }
        if (aborted) {
            break;
        }
        choice = bestMove;
        if (best > 12000 || nodes > NEXT_LIMIT) {
            break;
        }
    }
    remember(n, choice, pred);
    return choice;
}

// A simultaneous game's max-min can be very pessimistic: if either
// exit can be blocked, the value assumes the opponent always knows which
// one we intend to take. When online prediction is reliable, also ask the
// complementary question: what if *we* could anticipate each reply?
int replySearch(int pred, int fallback, Clock::time_point start) {
    State rootState=root();
    swap(rootState.x[0],rootState.x[1]);
    swap(rootState.fire[0],rootState.fire[1]);
    swap(rootState.b[0],rootState.b[1]);
    auto &s=rootState;
    Node n(s);
    ++generation;
    int x=s.x[1], y=s.x[0];
    if (dist[x][y]>7 || distme[cell[y]]>9) return fallback;
    for (int i=0;i<121;++i) {
        int c=cell[i];
        center[i]=10*edge[c]+7*degree[c]-5*max(0,20-collapse[c]+T);
    }
    limit=start+chrono::milliseconds(26);
    nodes=0; aborted=false;
    int bestAction=fallback;
    double pressure[ACTIONS]{};
    auto control=[&](int i) {
        int a=abs(i/11-5), b=abs(i%11-5);
        return 4*max(a,b)+a+b;
    };
    for(int j=0;j<n.count[1];j++) {
        int b=n.moves[1][j];
        auto &step=n.layer(pred,b);
        step.move(s,pred%5,b%5);
        int me=step.s.x[1], them=step.s.x[0];
        double value=(control(x)-control(me)+.58*(control(them)-control(y)))*(3.+clamp(T-110,0,46)*.54);
        bool inside = control(me)<=6;
        bool post = control(them)>6;
        if (inside && post) value+=60+((dist[me][them]<=2)?32:0);
        if (b>=5) {
            value += 4;
            if (inside && !post && bombs.empty() && T>32 && T<175) value+=78;
            if (inside && post && dist[me][them]<=2) value-=55;
        }
        if (T>=80 && !inside && control(x)<=6) value-=105;
        if (T>=80 && !inside && control(y)<=6 && x==me && y==them) value-=40;
        value+= 2*noise()-2*visits[cell[me]];
        if (T>90 && dist[me][them]==2 && x==me && them==y) {
            value+=control(me)<control(them)?70:-20;
        }
        pressure[b]=value;
    }
    for(int depth=1;depth<=7;depth++) {
        int choice=fallback;
        double best=-1e9;
        for (int j=0;j<n.count[1];j++) {
            int b=n.moves[1][j];
            auto &step=n.layer(pred,b);
            int v=step.move(s,pred%5,b%5);
            if(v==LIVE) v=search(step.s,depth-1,-11000,11000);
            if(aborted) break;
            double value=-v+pressure[b]+(b==fallback?16:0);
            if(value>best) best=value,choice=b;
        }
        if(aborted)break;
        bestAction=choice;
        if(nodes>29500 || best>9000) break;
    }
    return bestAction;
}

Decision quick() {
    Forecast normal(bombs);
    updatePositionScores(normal);
    int mine = ps[ME].c, enemy = ps[ME ^ 1].c;
    auto target = distancesThroughCrates(enemy);
    Decision best;
    for (int b = 0; b <= int(canBomb(ME)); b++) {
        auto bs = bombs;
        if (b) {
            bs.push_back({ME, mine, T + 4, T});
        }
        Forecast f(bs, 8);
        auto r = reach(f, mine);
        double dig = 0, cut = 0;
        if (b) {
            for (int i = 0; i < C; i++) {
                if (board[i] == '+' && f.destroyed[i] < normal.destroyed[i]) {
                    dig += 2;
                    cut = max(cut, .95 * (target[mine] - target[i]) +
                                       max(0., central[mine] - central[i]) * .31);
                }
            }
        }
        for (int d = 0; d < 5; d++) {
            int z = f.dest(0, mine, d);
            if (z == mine && d != 4) {
                continue;
            }
            double value = r.life[d] * 10000 + 1.45 * log(1. + r.count[d]) + .85 * log(1. + r.width[d]);
            double targetFactor = T < SHRINK + EVERY + 5 ? 1.55 : .78;
            value += dig + cut - (b ? 1.35 : 0.) - visits[z] * 1.45;
            value -= targetFactor * min(target[z], 60) + .94 * min(central[z], 40.) +
                     2.6 * max(0, T + 16 - collapse[z]);
            value += .55 * degree[z] + .14 * noise();
            if (z == mine) {
                value -= 1.0;
            }
            if (value > best.val) {
                best = {d, b, value};
            }
        }
    }
    return best;
}
} // namespace xy::Duel

// Two views of the same public game. The second view estimates a player
// who plans adversarially; the lightweight mobility model remains available
// for more opportunistic opponents. Only histories persist across turns.
namespace xy::Probe {
struct Perspective {
    array<double, CMAX> steps{};
    int prev[PMAX], last[PMAX], origin=-1, asked=4, stuck=-1, streak=0;
    uint64_t seed;
    int expected=-1, drop=-1;
    double belief=0;
    explicit Perspective(int seat) {
        fill_n(prev,PMAX,-1); fill_n(last,PMAX,4);
        seed = 0x123456789abcdefULL ^ (uint64_t(seat+1) * 0x9e3779b97f4a7c15ULL);
    }
    void exchange() {
        ME ^= 1;
        swap_ranges(visits.begin(),visits.begin()+C,steps.begin());
        swap_ranges(previousCell,previousCell+P,prev);
        swap_ranges(lastMove,lastMove+P,last);
        swap(lastOrigin,origin); swap(lastRequested,asked);
        swap(blockedCell,stuck); swap(blockStreak,streak); swap(rng,seed);
        swap(Duel::expected,expected); swap(Duel::expectDrop,drop);
        swap(Duel::trust,belief);
    }
};

struct Estimate {
    int cell=-1, drop=-1;
    double evidence=0, hit=0, total=0;
    void update() {
        if (cell<0) return;
        bool bomb=false;
        for (auto b:bombs) bomb |= b.owner!=ME && b.at==T+FUSE-1;
        bool ok=ps[1-ME].c==cell && bomb==bool(drop);
        evidence=clamp(evidence*.95 + (ok ? 1. : -3.),-10.,18.);
        hit=hit*.95+ok; total=total*.95+1.;
    }
    void record(int a, int b) {
        auto s=Duel::root();
        Duel::Node n(s);
        auto& step=n.layer(a,b);
        step.move(s,a%5,b%5);
        cell=Duel::cell[step.s.x[1]]; drop=b>=5;
    }
} strong;

int forecast() {
    static Perspective view(1-ME);
    strong.update();
    view.exchange();
    auto start=Clock::now();
    int pred=Duel::model<true>();
    auto base=Duel::quick();
    int a=Duel::play(pred,base,start);
    rememberAction(myCell(), {a%5,a/5,0});
    view.exchange();
    return a;
}
}

namespace xy {
Decision baseDecision() {
    prepareTurn();
    // After the third contraction the arena switches to the smaller exact
    // simulator; modelling the open-board policy is no longer helpful.
    if (P != 2 || N != 13 || T > SHRINK + 2 * EVERY) {
        return chooseStandard();
    }

    auto start = Clock::now();
    if (!T) {
        Duel::init();
        Ring::setup();
        Ring::solve();
    }
    int rival = Probe::forecast();
    int pred = Duel::model<false>();
    auto v = Duel::quick();
    bool tracked=Probe::strong.total>7 && Probe::strong.hit>.90*Probe::strong.total && Probe::strong.evidence>=6;
    int a;
    if (tracked) a=Duel::replySearch(rival, v.d+5*v.b, start);
    else a=Duel::play(pred, v, start, false);
    // Slow down a voluntary second placement when it leaves only a
    // single contested exit. An enemy can block it without even bombing.
    if (!tracked && a>=5 && a%5==4 && T<SHRINK && !bombs.empty()
        && manhattan(myCell(),ps[1-ME].c)<=4 && Duel::trust < 3) {
        auto bs=bombs;
        bs.push_back({ME,myCell(),T+FUSE,T});
        Forecast shot(bs,8),quiet(bombs,8);
        Stage::Reserve one(shot,myCell(),false),zero(quiet,myCell(),false);
        if (one.grade[4]<2 && zero.grade[4]>=2) a=4;
    }
    if (tracked && bombs.empty() && T>=20) {
        int p=myCell(), e=ps[1-ME].c;
        int to=nb[e][rival%5];
        if (edge[p]>=5 && edge[e]<5 && manhattan(p,e)==2 && manhattan(p,to)==1 &&
            edge[to]>=5 && rival<5) {
            a=directionTo(p,to);
        }
    }
    Probe::strong.record(a,rival);
    auto root = Duel::root();
    Duel::Node n(root);
    Duel::remember(n,a,pred);
    return rememberAction(ps[ME].c, {a % 5, a / 5, 0});
}
} // namespace xy

namespace xy::Cross {
// The 5x5 ring has four corridors between the centre and outer gates.
// In the final five cells, a quiet line can already be a forced loss.
// Compare scores after an exchange, including fractions of shared credit.
int lastYield = -HH;

bool returnToHub(const Forecast& f, Decision& a) {
    if (left > EVERY || left <= 0 || centerDist(me) != 1 ||
        f.dest(0, me, directionTo(me, hub)) != hub || !f.safe[0][hub] || !f.safe[0][me] ||
        !f.good[1][hub] || !f.good[1][me]) {
        return false;
    }
    int first = 1;
    while (first < f.h && f.safe[first][hub]) {
        ++first;
    }
    if (first >= f.h || first >= left || f.occupied[1][me]) {
        return false;
    }
    for (int k = 0; k <= min(first + 1, f.h - 1); k++) {
        if (!f.safe[k][me]) {
            return false;
        }
    }
    // Someone approaching through the back door can steal this escape.
    // Otherwise, continue to claim the hub while we have both outcomes.
    Bits other;
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive) {
            other.add(ps[i].c);
        }
    }
    for (int k = 0; k < 2; k++) {
        other = advanceCells(f, other, k);
        other.erase(hub);
        if (other[me]) {
            return false;
        }
    }
    a = {directionTo(me, hub), 0, 0};
    return true;
}

// Opposite arms are a single fatal line. A bomb on the opposite arm
// seals it, so the centre is the only way out. Decline one collision
// before the last approach to allow a claimant to pass through.
bool openLane(const Forecast& f, Decision& a) {
    if (left > 3 || left <= -EVERY || centerDist(me) != 1 || !f.open[0][me] || !f.safe[0][me] ||
        !f.safe[0][hub] || f.occupied[0][hub]) {
        return false;
    }
    int opposite = 2 * hub - me, hit = f.h;
    for (int k = 0; k < f.h; k++) {
        if (!f.safe[k][me]) {
            hit = k;
            break;
        }
    }
    if (hit >= f.h || hit < 2 || !f.occupied[0][opposite] || hit + T >= collapse[me]) {
        return false;
    }
    if (!occupiedByRival(hub) && T - lastYield >= FUSE) {
        a = {4, 0, 0};
        lastYield = T;
        return true;
    }
    a = {directionTo(me, hub), 0, 0};
    return true;
}

bool unjam(const Forecast& f, Decision& a) {
    if (left < FUSE + FIRE + 3 || left > EVERY || centerDist(me) != 1 || !canBomb(ME) ||
        !bombs.empty() || !flames.empty() || occupiedByRival(hub) || blockStreak < 2 ||
        blockedCell != hub) {
        return false;
    }
    int other = 0;
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive && centerDist(ps[i].c) == 1) {
            other++;
        }
    }
    if (!other || !f.safe[0][me]) {
        return false;
    }
    auto b = bombs;
    b.push_back({ME, me, T + FUSE, T});
    Forecast x(b);
    Stage::Reserve r(x, me, false);
    int d = directionTo(me, hub);
    if (r.grade[d] < 2 || !x.good[1][me]) {
        return false;
    }
    a = {d, 1, 0};
    return true;
}

// An arm bomb carried into the cross can confer direct credit while a
// rival enters the newly vacated centre. A bomb on the hub itself could
// only tie survival, and cannot recover a deficit of two kills.
bool endCredit(const Forecast& f, Decision& a) {
    if (aliveCount != 2 || gap <= 2. + 1e-6 || left != 1 || centerDist(me) != 1 ||
        occupiedByRival(hub) || !canBomb(ME) || !f.safe[0][hub] || f.occupied[0][hub] ||
        !f.safe[0][me]) {
        return false;
    }
    auto b = bombs;
    b.push_back({ME, me, T + FUSE, T});
    Forecast x(b);
    if (!x.good[1][hub]) {
        return false;
    }
    a = {directionTo(me, hub), 1, 0};
    return true;
}

// A rival about to take the third player's last point can make
// survival alone insufficient. Cut the gate and leave via the outside
// lane while the other player is still committed to the opposite side.
bool cut(const Forecast& f, Decision& a) {
    if (left < FUSE + FIRE + 2 || left > EVERY || gap <= 1.0 || aliveCount != 3 || !canBomb(ME) ||
        centerDist(me) != 2 || manhattan(me, ps[leader].c) != 1) {
        return false;
    }
    int victim = 0;
    while (victim < P && (!ps[victim].alive || victim == ME || victim == leader)) {
        victim++;
    }
    if (victim == P || f.good[0][ps[victim].c]) {
        return false;
    }
    Forecast w(bombs, HH, true);
    Fate loss(w, victim, 1);
    if (loss.tick != 0 || gap - loss.swing <= 2. + 1e-6) {
        return false;
    }
    auto in = bombs;
    in.push_back({ME, me, T + FUSE, T});
    Forecast x(in, HH, true);
    int d = directionTo(me, ps[leader].c) ^ 1;
    if (d >= 4) {
        return false;
    }
    int z = x.dest(0, me, d);
    if (z == me || centerDist(z) != 3 || !x.safe[0][z] || !x.good[1][z] ||
        !(x.owners[FUSE][ps[leader].c] >> ME & 1)) {
        return false;
    }
    Stage::Reserve r(x, me, false);
    if (r.possible[0][z] || r.grade[d] < 2) {
        return false;
    }
    a = {d, 1, 0};
    return true;
}

// The last launch with time to return: fuse + flame duration + one move.
bool siege(Decision& a) {
    if (left != FUSE + FIRE + 1 || aliveCount != 2 || gap < 2. - 1e-6 || centerDist(me) != 1 ||
        !canBomb(ME) || !bombs.empty() || occupiedByRival(hub)) {
        return false;
    }
    auto in = bombs;
    in.push_back({ME, me, T + FUSE, T});
    Forecast x(in);
    int j = directionTo(me, hub);
    if (x.dest(0, me, j) != hub || !x.safe[0][hub] || !x.good[1][hub] || !x.safe[0][me] ||
        !x.good[1][me]) {
        return false;
    }
    a = {j, 1, 0};
    return true;
}

bool flushGate(Decision& a) {
    if (left < FUSE + FIRE + 3 || left > EVERY || !canBomb(ME) || !bombs.empty() || !flames.empty() ||
        centerDist(me) != 2 || !occupiedByRival(hub)) {
        return false;
    }
    for (int j = 0; j < 4; j++) {
        int z = nb[hub][j];
        if (!occupiedByRival(z) || nb[z][j] != me) {
            continue;
        }
        auto b = bombs;
        b.push_back({ME, me, T + FUSE, T});
        Forecast x(b);
        Stage::Reserve r(x, me, false);
        int d = directionTo(me, z);
        if (r.grade[d] >= 2 && x.good[1][me]) {
            a = {d, 1, 0};
            return true;
        }
    }
    return false;
}

// Exact certificate for an immediate end to a round. An opponent may
// drop independently of its movement. Build one forecast for a placement
// subset, then merge blocked directions with staying. Up to nine owners
// can share credit after excluding the victim. lcm(1..9)=2520. Include
// owners already eliminated and all of their previous survival points.
struct Finish {
    static constexpr int HALF = 2520;
    int orig[PMAX], credit[PMAX], stamp[PMAX], choice[PMAX][5], size[PMAX];
    int owners[PMAX], next[PMAX], target[PMAX];
    int players[4], n = 0;
    const Forecast* shot = nullptr;

    bool alwaysWins() {
        int score[PMAX], out[PMAX], survivors = 0;
        unsigned stopped = 0;
        for (int i = 0; i < P; i++) {
            if (playing(i)) {
                if (target[i] == orig[i]) {
                    stopped |= 1u << i;
                }
                for (int j = 0; j < i; j++) {
                    if (playing(j) && target[i] == target[j]) {
                        stopped |= (1u << i) | (1u << j);
                    }
                }
            }
        }
        unsigned pending = stopped;
        while (pending) {
            int j = __builtin_ctz(pending);
            pending &= pending - 1;
            for (int i = 0; i < P; i++) {
                if (playing(i) && !(stopped >> i & 1) && target[i] == orig[j]) {
                    stopped |= 1u << i;
                    pending |= 1u << i;
                }
            }
        }
        for (int i = 0; i < P; i++) {
            next[i] = stopped >> i & 1 ? orig[i] : target[i];
            bool alive = playing(i) && shot->safe[0][next[i]];
            survivors += alive;
            if (survivors > 1) {
                return false;
            }
            out[i] = alive ? T + 1 : stamp[i];
            score[i] = credit[i];
            owners[i] = playing(i) && !alive ? shot->owners[0][next[i]] & ~(1u << i) : 0;
        }
        for (int i = 0; i < P; i++) {
            if (owners[i]) {
                int part = HALF / __builtin_popcount(unsigned(owners[i]));
                for (int j = 0; j < P; j++) {
                    if (owners[i] >> j & 1) {
                        score[j] += part;
                    }
                }
            }
            for (int j = 0; j < i; j++) {
                if (out[i] == out[j]) {
                    score[i] += HALF;
                    score[j] += HALF;
                } else {
                    score[out[i] > out[j] ? i : j] += 2 * HALF;
                }
            }
        }
        for (int i = 0; i < P; i++) {
            if (i != ME && score[i] >= score[ME]) {
                return false;
            }
        }
        return true;
    }

    bool playing(int i) const { return stamp[i] == T && shot->open[0][orig[i]]; }

    bool cover(int k) {
        if (k == n) {
            return alwaysWins();
        }
        int i = players[k];
        for (int j = 0; j < size[i]; j++) {
            target[i] = choice[i][j];
            if (!cover(k + 1)) {
                return false;
            }
        }
        return true;
    }

    void prove(Decision& a, const Forecast& f) {
        if (left > FUSE + 1 || bombs.empty() || aliveCount > 5 || !f.open[0][me]) {
            return;
        }
        bool fire = false;
        for (auto b : bombs) {
            if (b.at <= T || residue[b.c]) {
                fire = true;
            }
        }
        if (!fire) {
            return;
        }
        unsigned can = 0;
        for (int i = 0; i < P; i++) {
            orig[i] = target[i] = ps[i].c;
            stamp[i] = ps[i].alive ? T : ps[i].death;
            credit[i] = int(ps[i].kills * HALF + .5);
            if (!ps[i].alive || !f.open[0][orig[i]]) {
                continue;
            }
            if (i != ME) {
                if (n == 4) {
                    return;
                }
                players[n++] = i;
            }
            if (canBomb(i)) {
                can |= 1u << i;
            }
        }
        unsigned valid[2] = {31, can >> ME & 1 ? 31u : 0u};
        unsigned them = can & ~(1u << ME);
        for (int place = 0; place < 2; place++) {
            unsigned mask = 0;
            while (valid[place]) {
                auto in = bombs;
                for (unsigned m = mask | (place << ME); m; m &= m - 1) {
                    int i = __builtin_ctz(m);
                    in.push_back({i, orig[i], T + FUSE, T});
                }
                Forecast x(in, 1, true);
                shot = &x;
                for (int k = 0; k < n; k++) {
                    int i = players[k];
                    size[i] = 1;
                    choice[i][0] = orig[i];
                    for (int j = 0; j < 4; j++) {
                        int z = x.dest(0, orig[i], j);
                        if (z != orig[i]) {
                            choice[i][size[i]++] = z;
                        }
                    }
                }
                for (unsigned dirs = valid[place]; dirs; dirs &= dirs - 1) {
                    int j = __builtin_ctz(dirs);
                    target[ME] = x.dest(0, me, j);
                    if (!cover(0)) {
                        valid[place] &= ~(1u << j);
                    }
                }
                if (mask == them) {
                    break;
                }
                mask = (mask - them) & them;
            }
        }
        if (valid[a.b] >> a.d & 1) {
            return;
        }
        for (int b = 0; b <= 1; b++) {
            if (valid[b]) {
                a = {__builtin_ctz(valid[b]), b, 0};
                return;
            }
        }
    }
};

void refine(Decision& a, const Forecast& f) {

    if (!f.open[0][me] || f.h < 2) {
        return;
    }
    if (openLane(f, a) || endCredit(f, a)) {
        return;
    }
    if (left <= 0) {
        return;
    }
    if (cut(f, a) || siege(a) || flushGate(a) || returnToHub(f, a) || unjam(f, a)) {
        return;
    }
}

Decision chooseCross() {
    Decision ans = baseDecision();
    left = crossIn();
    if (!Stage::cross() || left <= -EVERY || T < SHRINK || aliveCount < 2) {
        return ans;
    }
    me = ps[ME].c;
    hub = C / 2;
    leader = -1;
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive && (leader < 0 || ps[i].kills > ps[leader].kills)) {
            leader = i;
        }
    }
    gap = ps[leader].kills - ps[ME].kills;
    Forecast f(bombs);
    if (!f.open[0][me] || f.h <= 1) {
        return ans;
    }
    Route r;
    if (left > 0 && aliveCount == 3 && 3 * (aliveCount - 1) - gap <= 4.000001) {
        counter(false, r);
        counter(true, r);
    }
    if (left > 0 && !pocket(f, ans)) {
        if (r.value > .05) {
            ans = r.move;
        } else if (!lastChance(ans) && !guard(f, ans)) {
            Contest contest;
            contest.refine(f, ans);
        }
    }
    refine(ans, f);
    Finish finish;
    finish.prove(ans, f);
    lastRequested = ans.d;
    return ans;
}
} // namespace xy::Cross

// ---- 八代/multi/branches.hpp ----

// 同时枚举对手放置子集，对比成功移动与争格失败两种结果。

// ---- 八代/multi/pursuit.hpp ----

// 从本局历史判断拥堵与无效追逐，按夺冠收益选择中盘目标和行动。

// ---- 八代/model/probability.hpp ----

// 从 36 维公共特征估计夺冠概率，再计算额外击杀对各个对手的边际价值。

// ---- 八代/model/weights.hpp ----

// 离线训练后冻结的四阶段参数。第二维依次为独赢、并列第一，未夺冠的基准值为零。

namespace xy::Crown {
constexpr int FeatureCount = 36;
static constexpr double weights[4][2][FeatureCount] = {
    {{0.400864296,   -0.407572876,   0.959399138,   -0.25829343,  0.604417912,   0.451547783,
      0.258951636,   -0.210062878,   -0.404845165,  0.0284971468, 0.0807278328,  0.144479117,
      -0.147504834,  -0.00983244384, 0.805623658,   0.109077361,  -0.0466858864, 0.158279132,
      -0.0148826235, -0.0764161043,  -0.0746544672, -0.096659061, -0.123255542,  -0.0197351827,
      -0.0431216647, -0.0944688971,  0.0824528979,  0.21090534,   -0.0692487633, -0.00680629473,
      0.321796653,   1.08341702e-05, 0.0726133055,  0.154517836,  0.268359858,   0},
     {-0.0861656112,  0.0906202825,   -0.381162252,  -0.413973281,  0.0504718936,  0.368713813,
      0.0358847921,   -0.055177399,   0.204661945,   -0.0164978452, -0.0648989517, -0.152561678,
      -0.546011255,   -0.120159563,   -0.513928564,  -0.0452963969, -0.20174472,   -0.03775466,
      -0.00682962554, -0.026671092,   -0.0292909696, -0.0501614205, -0.0277120217, -0.00263159935,
      0.00274030072,  0.0265937948,   0.126455849,   0.0829860258,  -0.127502415,  0.0781415972,
      0.209814355,    -2.3288003e-06, -0.0244989014, 0.195094657,   -0.0991079368, 0}},
    {{0.230568251,   -0.592874834,   1.41277695,   -0.520536145, 1.03454342,    0.328259358,
      0.616389287,   0.108371397,    -1.10414346,  0.0103722053, 0.950863363,   -0.264272779,
      -0.0334799811, 0.207954559,    0.485972441,  -0.360390043, -0.443624867,  -0.246091468,
      0.453270061,   -0.0838958146,  -0.437089343, -0.791299659, 0.432529444,   -0.170432016,
      -0.109815474,  -1.0274113,     0.161542538,  0.403445729,  -0.0146190044, -0.0126192514,
      0.0629360452,  1.53712167e-05, 0.574154318,  -0.322022394, -0.579967545,  0},
     {0.728207264,   0.240041041,    0.108690653,  -0.995447317,  0.607153781,   0.324637462,
      0.576115314,   -0.506435391,   -0.312087456, -0.361352005,  -1.16266294,   -1.14251563,
      -0.537358121,  0.107302802,    -0.5161056,   0.405931173,   0.317496761,   -0.364302983,
      0.119434713,   -0.473346791,   -0.437694893, -0.398997948,  0.247787516,   -0.005153506,
      -0.0983213339, -0.510494204,   0.141550454,  -0.0504695143, -0.0174073492, 0.204944838,
      -0.0852756993, 4.85471509e-05, -0.23945001,  -0.972830265,  0.118536254,   0}},
    {{0.215053221,  0.0405648312, 0.43090784,    -0.138187308,  0.0852492826,   0.246111222,
      0.386573713,  -0.377664171, -0.395777584,  0.663894477,   1.58718004,     -0.463323039,
      -0.461120034, 0.0957640733, 0.300777548,   -0.0222443732, -0.134881636,   -0.255262914,
      0.647692409,  -0.491977151, -0.268390986,  -0.0388492806, -0.00904694257, -0.262354675,
      -0.117684172, -0.290320096, -0.0651010516, 0.160554948,   0.26095218,     0.0756148946,
      0.0265195266, 0.581203154,  1.00615354,    -0.611609404,  -0.477813259,   0},
     {1.2219305,     0.304505739,  -0.0982105773, -0.786889906, 1.20812072,  0.608623835,
      0.0205066072,  -0.358324524, -0.397679991,  -0.044507798, -1.73475391, -2.15454276,
      -0.358262019,  0.313666396,  -0.155905608,  -0.017550914, 0.347915948, -0.433313994,
      0.387941151,   -0.112870729, -0.231375126,  -0.473396326, 0.38227316,  0.0465201766,
      -0.0302575001, 0.0498153629, -0.0405301611, 0.0364207628, 0.136359646, -0.121928308,
      -0.0215383615, -0.299696253, -0.784432228,  -2.12365459,  0.23508303,  0}},
    {{-0.833327851,    0.0953983489,   0,
      0.143856495,     -0.21395509,    -0.362542649,
      0.517935457,     -0.382578859,   -0.371337405,
      0.867741684,     2.08902662,     -0.319383262,
      -0.246855117,    0.0612046695,   0.440901188,
      0.0866303702,    -0.0991112874,  -0.281527474,
      1.02679598,      -0.779605832,   -0.91201279,
      -0.433150215,    0.867605239,    -0.279966068,
      -0.000520829907, -0.00232453608, -0.0111018505,
      0.171254156,     0.178654538,    0.257980293,
      0.00327325484,   0.0862034256,   1.02535002,
      -0.754111519,    0.0305609575,   -0.114670794},
     {1.35454872,     0.385086681,   0,
      -0.794698475,   1.31093936,    0.364487533,
      0.0981800713,   -0.197879115,  -0.452274568,
      0.0921691232,   -1.9855819,    -2.12809651,
      -0.0842480634,  0.4574605,     -0.131723916,
      -0.0492480037,  0.0275894813,  -0.661428897,
      0.32655222,     -0.300164655,  -0.129036884,
      -0.981645673,   0.419141373,   0.175231993,
      0.000846592947, -0.0254022895, -0.12785804,
      -0.552074265,   0.423935419,   0.0527298177,
      -0.00483613239, -0.0757925914, -0.90397711,
      -2.54979316,    -0.216914689,  0.316390476}}};
} // namespace xy::Crown

namespace xy::Crown {
// Star Eight. Frozen self history supplies only the coefficients, never
// board seeds, player labels or action sequences. Values at a live frame
// are conditional on having reached that frame.
struct Chance {
    double win, draw;

    // 仅用于选招。实际比赛仍根据生存和击杀结算。
    double utility() const { return win + .32 * draw; }
};

struct Features {
    double x[FeatureCount]{};
    int phase;

    Features(const Forecast& f, const Stage::Reserve& r, int cell, int extra = 0, int removed = -1) {
        int left = EXTINCTION - T;
        phase = (left > 3 * EVERY) ? 0 : (left > EVERY ? 1 : (left > 5 ? 2 : 3));
        int a = 0, tied = 0, more = 0, near = 0, stuck = 0, best = 0, own = 0, safe = 0;
        double kills = ps[ME].kills + extra, maxKill = -20, others = 0;
        bool cross = Stage::cross();
        for (int j = 0; j < P; j++) {
            if (ps[j].alive && j != ME && j != removed) {
                int z = ps[j].c;
                ++a;
                double y = ps[j].kills;
                maxKill = max(maxKill, y);
                others += y;
                tied += abs(y - kills) < 1e-6;
                more += y > kills + 1e-6;
                near += (manhattan(z, cell) <= 2);
                stuck += !f.good[0][z];
            }
        }
        for (auto b : bombs) {
            own += b.owner == ME;
        }
        for (int d = 0; d < 5; d++) {
            best = max(best, (int)r.grade[d]);
            safe += r.grade[d] >= 2 && (d == 4 || f.dest(0, cell, d) != cell);
        }
        double gap = kills - maxKill;
        int cd = Stage::centerDist(cell);
        int hub = cross ? cd == 0 : Stage::ringPosition(cell) == 3;
        int until = collapse[cell] - T;
        int j = 0;
        auto push = [&](double v) { x[j++] = v; };
        // 0–5　对局规模、地形与存活人数
        push(1);
        push(P * .1);
        push(cross);
        push(a * .25);
        push(a == 1);
        push(a == 2);
        // 6–16　已得击杀份额和名次差距
        push(min(kills, 3.));
        push(min(maxKill, 3.));
        push(others / max(1, a));
        push(clamp(gap, -2., 2.));
        push(gap > 1e-6);
        push(gap < -1e-6);
        push(more * .5);
        push(tied * .5);
        push(kills > .001);
        push(gap >= 1.999);
        push(gap <= -1.999);
        // 17–22　接敌与通行安全
        push(near * .5);
        push(stuck);
        push(!f.good[0][cell]);
        push(best < 2);
        push(best < 3);
        push(safe * .33);
        // 23–35　位置、在场道具、剩余时间与交互项
        push(until <= 2);
        push(until <= 6);
        push(min(cd, 12) * .2);
        push(hub);
        push(own);
        push(!bombs.empty());
        push(min(4, bombs.size()) * .5);
        push(double(left) / max(1, EXTINCTION));
        push(min(1., double(left) / EVERY));
        push((a == 1) * (gap > 1e-6));
        push((a == 1) * (gap < -1e-6));
        push(!cross && a == 1 && bombs.empty());
        push(left <= FUSE);
    }

    Chance odds() const;
};

Chance Features::odds() const {
    double a = 0, b = 0;
    for (int k = 0; k < FeatureCount; k++) {
        a += x[k] * weights[phase][0][k];
        b += x[k] * weights[phase][1][k];
    }
    double u = exp(clamp(a, -24., 24.)), v = exp(clamp(b, -24., 24.)), d = 1 / (1 + u + v);
    return {u * d, v * d};
}

struct Stake {
    Chance now;
    double edge = 0, urgency = 0, price[PMAX]{}, prior = 0;
    int leader = -1;

    Stake(const Forecast& f, const Stage::Reserve& r) {
        int c = ps[ME].c;
        now = Features(f, r, c).odds();
        prior = now.utility();
        for (int i = 0; i < P; i++) {
            if (i != ME && ps[i].alive) {
                if (leader < 0 || ps[i].kills > ps[leader].kills) {
                    leader = i;
                }
                if (aliveCount == 2) {
                    continue;
                }
                auto next = Features(f, r, c, 1, i).odds();
                price[i] = max(0., next.utility() - prior);
                edge = max(edge, price[i]);
            }
        }
        urgency = clamp((edge + .05) / (prior + .1), .05, 1.5);
    }
};
} // namespace xy::Crown

namespace xy::Multi {
using Crown::Stake;
// Value of changing a live rival's chances. All traces are accumulated from
// the current match; indices are opaque. Cool off an unproductive pursuit.
uint8_t traffic[PMAX]{}, idle[PMAX]{};
int16_t pos[PMAX]{}, closeTicks[PMAX]{}, skip[PMAX]{};
double lastCredit = 0;

void recordOpponents() {
    if (ps[ME].kills > lastCredit + 1e-6) {
        lastCredit = ps[ME].kills;
        fill_n(closeTicks, P, 0);
    }
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive) {
            int z = ps[i].c;
            if (T % 32 == 0) {
                traffic[i] /= 2;
            }
            for (auto b : bombs) {
                if (b.owner == i && b.at == T + FUSE - 1) {
                    ++traffic[i];
                }
            }
            idle[i] = z == pos[i] ? min(31, idle[i] + 1) : 0;
            pos[i] = z;
            if (manhattan(myCell(), z) <= 5) {
                if (++closeTicks[i] >= 43) {
                    closeTicks[i] = 0;
                    skip[i] = T + 46;
                }
            } else {
                closeTicks[i] = max(0, closeTicks[i] - 2);
            }
        }
    }
}

// A direction that contests the only viable landing can turn pressure into
// credit without using a second placement. Include collision fallback.
double denial(const Forecast& x, int d, const Stake& v) {
    int z = x.dest(0, myCell(), d);
    if (!x.safe[0][myCell()] || !x.good[1][myCell()]) {
        return 0;
    }
    double s = 0;
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive && manhattan(ps[i].c, z) == 1) {
            int u = ps[i].c;
            if (!x.open[0][u] || !x.good[0][u] || x.occupied[0][z] || (x.safe[0][u] && x.good[1][u])) {
                continue;
            }
            bool only = true;
            for (int j = 0; j < 4; j++) {
                int y = x.dest(0, u, j);
                if (y != z && x.safe[0][y] && x.good[1][y]) {
                    only = false;
                }
            }
            if (only) {
                s += 20 + 110 * v.price[i];
            }
        }
    }
    return s;
}

bool seek(Decision& a, const Stake& v) {
    auto limit = Clock::now() + chrono::milliseconds(7);
    if (aliveCount < 3 || T < 14 || collapse[myCell()] - T <= 18) {
        return false;
    }
    Forecast f(bombs);
    if (f.h <= FUSE || !f.good[0][myCell()]) {
        return false;
    }
    // Risk budget is the marginal value of a potential elimination divided
    // by the value of preserving the current position. The first capture
    // keeps Seven's priority; a second one depends on the current field.
    double k = ps[ME].kills;
    double need = v.urgency;
    if (k >= .99999 && (need < .24 || v.now.win > .70 || (k > 1.99 && need < .62))) {
        return false;
    }
    // Maintain distance to a vulnerable rival, walking around active lines.
    Dial q;
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive && collapse[ps[i].c] > T + 7) {
            int c = ps[i].c;
            int tax = max(0, degree[c] - 2) + min(3, int(1.6 * ps[i].kills));
            if (skip[i] > T) {
                tax += 7;
            }
            if (traffic[i] >= 9) {
                tax += 2;
            }
            if (idle[i] >= 4) {
                tax = max(0, tax - 1);
            }
            if (v.price[i] > .18 && v.price[i] > v.edge - .05) {
                tax = max(0, tax - 1);
            }
            q.lower(c, min(13, tax));
        }
    }
    while (q.size) {
        int c = q.take();
        for (int d = 0; d < 4; d++) {
            int z = nb[c][d];
            if (board[z] != '#') {
                q.lower(z, q.current + (board[c] == '+' && f.destroyed[c] > FUSE ? 6 : 1));
            }
        }
    }
    if (q.cost[myCell()] >= INF) {
        return false;
    }
    int ids[4], n = 0;
    for (int r = 1; r <= 6 && n < 4; r++) {
        for (int i = 0; i < P && n < 4; i++) {
            if (i != ME && ps[i].alive && distme[ps[i].c] == r && canBomb(i)) {
                ids[n++] = i;
            }
        }
    }
    int best = -10000;
    Decision pick = a;
    for (int b = 0; b <= 1; b++) {
        if (b && !canBomb(ME)) {
            continue;
        }
        Bombs in = bombs;
        if (b) {
            in.push_back({ME, myCell(), T + FUSE, T});
        }
        Forecast x(in);
        if (!x.good[0][myCell()]) {
            continue;
        }
        Stage::Reserve r(x, myCell(), false);
        int gain = 0;
        if (b) {
            for (int i = 0; i < P; i++) {
                if (i != ME && ps[i].alive && distme[ps[i].c] <= 7) {
                    int z = ps[i].c;
                    if (!x.good[0][z] && f.good[0][z]) {
                        gain += 75;
                    }
                    if (!x.safe[FUSE][z] && f.safe[FUSE][z]) {
                        gain += 7 + 4 * max(0, 3 - degree[z]);
                    }
                    if (distme[ps[i].c] <= 4) {
                        int nw = 0, prev = 0;
                        Bits y, v;
                        y.add(z);
                        v.add(z);
                        for (int k = 0; k <= FUSE; k++) {
                            y = advanceCells(x, y, k);
                            v = advanceCells(f, v, k);
                        }
                        nw = y.count();
                        prev = v.count();
                        if (prev > nw) {
                            gain += 28 * (prev - nw) / prev;
                        }
                    }
                }
            }
            for (int z : active) {
                if (x.destroyed[z] < f.destroyed[z] && q.cost[z] < q.cost[myCell()]) {
                    gain += 11;
                }
            }
            if (!gain && !a.b) {
                continue;
            }
        }
        // First run all relevant single delayed deployments. Then test every
        // non-empty subset of the nearest four immediate ones. Require a route
        // in the intersection and a spare turn in each separate scenario.
        int penalty[5]{};
        Forecast overlap = x;
        if (n || enemyDist[myCell()] <= 7) {
            auto danger = threats(x);
            for (auto e : danger) {
                if (Clock::now() >= limit) {
                    return false;
                }
                if (!e.delay && find(ids, ids + n, e.id) != ids + n) {
                    continue;
                }
                auto bs = in;
                bs.push_back({e.id, e.c, T + FUSE + e.delay, T + e.delay});
                Forecast y(bs);
                overlap.intersect(y);
                Stage::Reserve z(y, myCell(), false);
                for (int d = 0; d < 5; d++) {
                    penalty[d] = max(penalty[d], z.grade[d] == 0   ? 180
                                                 : z.grade[d] == 1 ? 52
                                                 : z.grade[d] == 2 ? 6
                                                                   : 0);
                }
            }
        }
        for (int m = 1; m < 1 << n; m++) {
            if (Clock::now() >= limit) {
                return false;
            }
            auto bs = in;
            for (int j = 0; j < n; j++) {
                if (m >> j & 1) {
                    bs.push_back({ids[j], ps[ids[j]].c, T + FUSE, T});
                }
            }
            Forecast y(bs);
            overlap.intersect(y);
            Stage::Reserve z(y, myCell(), false);
            for (int d = 0; d < 5; d++) {
                penalty[d] = max(penalty[d], z.grade[d] == 0   ? 160
                                             : z.grade[d] == 1 ? 60
                                             : z.grade[d] == 2 ? 12
                                                               : 0);
            }
        }
        overlap.good[overlap.h] = overlap.open[overlap.h - 1];
        overlap.rebuildGood();
        for (int d = 0; d < 5; d++) {
            int z = x.dest(0, myCell(), d);
            if (!overlap.good[1][z] || !overlap.safe[0][z] ||
                (z != myCell() && r.possible[0][z] &&
                 (!overlap.safe[0][myCell()] || !overlap.good[1][myCell()]))) {
                continue;
            }
            if ((d != 4 && z == myCell()) || r.grade[d] < 3 || collapse[z] <= T + 13 ||
                penalty[d] >= 50) {
                continue;
            }
            if (tunnelRisk[z] > 6 && enemyDist[z] < 4) {
                continue;
            }
            if (b && r.possible[0][z] && z != myCell() && enemyDist[myCell()] < 3 && gain < 70) {
                continue;
            }
            int val =
                -10 * abs(q.cost[z] - 2) + min(3, degree[z]) * 4 - int(2 * visits[z]) - penalty[d];
            if (d == a.d && b == a.b) {
                val += 3;
            }
            if (enemyDist[z] == 1 && degree[z] < 3) {
                val -= 12;
            }
            if (b) {
                val += int(gain * clamp(.84 + need * .4, .84, 1.28)) - 5;
            }
            val += int(denial(x, d, v));
            if (b && gain < 70 && k >= .99999) {
                val -= int(4 * v.prior);
            }
            if (r.possible[0][z] && z != myCell() && r.grade[4] == 0) {
                val -= 55;
            }
            if (z == blockedCell && blockStreak > 1) {
                val -= 25;
            }
            if (z != myCell() && r.possible[0][z]) {
                val -= (occupiedByRival(z) ? 6 : 2);
            }
            if (degree[z] < 2 && enemyDist[z] <= 4) {
                val -= 12;
            }
            if (val > best) {
                best = val;
                pick = {d, b, 0};
            }
        }
    }
    if (best <= -10000) {
        return false;
    }
    a = pick;
    return true;
}
} // namespace xy::Multi

namespace xy::Multi {
// A single step on a disputed gate has two outcomes. Compare our chosen
// continuation with alternatives under matched simultaneous plays. The event
// value of denying an exit is measured in units of championship probability.
struct Branch {
    double value[ACTIONS]{}, sum[ACTIONS]{}, danger[ACTIONS]{}, mass = 0;
    int8_t grade[ACTIONS]{};
    double forced[ACTIONS]{};

    void assess(const Stake& v, Decision& a, const Forecast& f, int cut, Clock::time_point until) {
        int remain = EXTINCTION - T, ref = a.d + 5 * a.b;
        if (!f.open[0][myCell()] || remain < 6 || !f.good[0][myCell()] || aliveCount < 3) {
            return;
        }
        bool late = cut <= EVERY + 4;
        int who[4], n = 0;
        for (int dist = 1; dist <= 5 && n < 4; dist++) {
            for (int j = 0; j < P && n < 4; j++) {
                if (j != ME && ps[j].alive && manhattan(myCell(), ps[j].c) == dist &&
                    f.open[0][ps[j].c] && canBomb(j)) {
                    who[n++] = j;
                }
            }
        }
        // Spend the extra budget only near real contact or a contested corner.
        if (!late && bombs.empty() && !a.b) {
            return;
        }
        double valueOfLife = clamp(v.prior + .14, .22, 1.0);
        bool ring = !Stage::cross() && cut <= -EVERY;
        for (int m = 0; m < (1 << n); m++) {
            if (Clock::now() >= until) {
                return;
            }
            auto volley = bombs;
            double prob = 1;
            for (int j = 0; j < n; j++) {
                if (m >> j & 1) {
                    int i = who[j];
                    volley.push_back({i, ps[i].c, T + FUSE, T});
                    prob *= min(.32, (ring ? .026 : .055) + .012 * traffic[i]);
                }
            }
            mass += prob;
            for (int b = 0; b < 2; b++) {
                if (b && !canBomb(ME)) {
                    continue;
                }
                auto in = volley;
                if (b) {
                    in.push_back({ME, myCell(), T + FUSE, T});
                }
                Forecast x(in, min(f.h, 8), true);
                Stage::Reserve g(x, myCell(), false);
                double trap = 0;
                if (b || !m) {
                    for (int j = 0; j < P; j++) {
                        if (j != ME && ps[j].alive) {
                            int c = ps[j].c;
                            if (!x.open[0][c] || x.good[0][c] || !f.good[0][c]) {
                                continue;
                            }
                            Bits q;
                            q.add(c);
                            for (int k = 0; k < x.h; k++) {
                                Bits next = advanceCells(x, q, k);
                                if (!next.count()) {
                                    auto dead = advanceCells(x, q, k, false);
                                    double frac = 0;
                                    dead.each([&](int z) {
                                        unsigned u = x.owners[k][z] & ~(1u << j);
                                        if ((u >> ME) & 1) {
                                            frac += 1. / __builtin_popcount(u);
                                        }
                                    });
                                    trap += (.045 + v.price[j]) * frac / max(1, dead.count());
                                    break;
                                }
                                q = next;
                            }
                        }
                    }
                }
                for (int d = 0; d < 5; d++) {
                    int act = d + 5 * b;
                    int z = x.dest(0, myCell(), d);
                    if (!m) {
                        grade[act] = g.grade[d];
                        forced[act] = trap;
                    }
                    bool jam = z != myCell() && g.possible[0][z];
                    double hazard = !g.grade[d]       ? 1.
                                    : g.grade[d] == 1 ? .43
                                    : g.grade[d] == 2 ? .034
                                                      : 0.;
                    if (jam && !g.grade[4]) {
                        hazard = max(.55, hazard);
                    }
                    if (jam && occupiedByRival(z)) {
                        hazard += .013;
                    }
                    if (!m && d != 4 && z == myCell() && act != ref) {
                        grade[act] = 0;
                        continue;
                    }
                    double deny = g.grade[d] >= 2 ? denial(x, d, v) : 0;
                    double take = trap + min(.13, deny * .0025);
                    // A reserve of one turn must survive the attempted landing AND
                    // remaining on our current cell. A live gate outranks room count.
                    sum[act] += prob * ((1 - min(1., hazard)) * take - hazard * valueOfLife);
                    danger[act] = max(danger[act], min(1., sqrt(prob) * 2) * hazard);
                }
            }
        }
        int best = ref;
        for (int k = 0; k < 10; k++) {
            if (!grade[k] && k != ref) {
                value[k] = -10;
                continue;
            }
            int z = f.dest(0, myCell(), k % 5);
            double s = sum[k] / mass - .21 * valueOfLife * danger[k];
            if (cut > -EVERY && late && !Stage::cross()) {
                if (Stage::ringPosition(z) == 3) {
                    s += .019;
                }
                if (Stage::ringPosition(z) == 1) {
                    s -= .022;
                }
            }
            if (k >= 5 && forced[k] < .01) {
                s -= .014;
            }
            if (k == ref) {
                s += .035 + .06 * v.urgency * (a.b != 0);
            }
            value[k] = s;
        }
        for (int k = 0; k < 10; k++) {
            if (grade[k] >= 2 && value[k] > value[best]) {
                best = k;
            }
        }
        if (best == ref) {
            return;
        }
        if (grade[ref] >= 2 && forced[ref] > .05 && forced[best] < .01) {
            return;
        }
        // Respect the existing pursuit planner when both directions are sound.
        if (grade[ref] >= 2 && value[best] - value[ref] < (late ? .022 : .038)) {
            return;
        }
        if (grade[ref] >= 2 && grade[best] < grade[ref] && forced[best] < .04) {
            return;
        }
        a = {best % 5, best / 5, 0};
    }
};
} // namespace xy::Multi

// ---- 八代/multi/rollout.hpp ----

// 八格环中使用同一批伪随机样本比较不同首步，最多滚动五步。

namespace xy::Multi {
using Crown::Stake;

// Short simultaneous rollouts on the small ring. Fixed common random
// numbers across first moves reduce variance of *differences*. At most
// four players, 5 steps, two placement cases, 64 paths per candidate.
struct RingRoll {
    int id[4], n = 0;
    uint32_t random;

    unsigned draw() {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return random;
    }

    double path(const Forecast& x, int first) {
        int c[4], t[4]{}, credit[PMAX], dead[PMAX];
        int live = n;
        for (int i = 0; i < P; i++) {
            credit[i] = int(ps[i].kills * 2520 + .5);
            dead[i] = ps[i].alive ? T + 6 : ps[i].death;
        }
        for (int j = 0; j < n; j++) {
            c[j] = ps[id[j]].c;
        }
        for (int k = 0; k < 5 && live > 1; k++) {
            unsigned moving = 0, stop = 0;
            for (int j = 0; j < n; j++) {
                if (dead[id[j]] > T + 5) {
                    moving |= 1u << j;
                    if (!x.open[k][c[j]]) {
                        dead[id[j]] = T + k;
                        moving ^= 1u << j;
                        --live;
                        continue;
                    }
                    if (j == 0 && !k) {
                        t[j] = x.dest(k, c[j], first);
                    } else {
                        int best = -100000;
                        t[j] = c[j];
                        for (int d = 0; d < 5; d++) {
                            int u = x.dest(k, c[j], d);
                            if (u == c[j] && d < 4) {
                                continue;
                            }
                            bool viable = x.safe[k][u] && x.good[k + 1][u];
                            int v = viable ? 6000 : (x.safe[k][u] ? 3000 : 0);
                            bool contested = false, taken = false;
                            for (int i = 0; i < n; i++) {
                                if (i != j && dead[id[i]] > T + 5) {
                                    contested |= manhattan(u, c[i]) <= 1;
                                    taken |= c[i] == u;
                                }
                            }
                            if (contested && u != c[j]) {
                                v -= x.safe[k][c[j]] && x.good[k + 1][c[j]] ? 55 : 180;
                            }
                            v -= 110 * taken;
                            // Players normally hold a quiet corner. A deadline breaks stasis.
                            if (d == 4) {
                                v += 22;
                            }
                            if (Stage::ringPosition(u) == 3) {
                                v += 43;
                            }
                            if (k + 1 < 5) {
                                v += 80 * x.safe[k + 1][u];
                            }
                            v += draw() & (j ? 255u : 63u);
                            if (v > best) {
                                best = v;
                                t[j] = u;
                            }
                        }
                    }
                    if (t[j] == c[j]) {
                        stop |= 1u << j;
                    }
                    for (int i = 0; i < j; i++) {
                        if ((moving >> i & 1) && t[i] == t[j]) {
                            stop |= (1u << i) | (1u << j);
                        }
                    }
                }
            }
            for (unsigned pending = stop; pending;) {
                int j = __builtin_ctz(pending);
                pending &= pending - 1;
                for (int i = 0; i < n; i++) {
                    if (((moving & ~stop) >> i & 1) && t[i] == c[j]) {
                        stop |= 1u << i;
                        pending |= 1u << i;
                    }
                }
            }
            for (int j = 0; j < n; j++) {
                if (moving >> j & 1) {
                    if (!(stop >> j & 1)) {
                        c[j] = t[j];
                    }
                    if (x.safe[k][c[j]]) {
                        continue;
                    }
                    dead[id[j]] = T + k;
                    live--;
                    unsigned owners = x.owners[k][c[j]] & ~(1u << id[j]);
                    if (owners) {
                        int part = 2520 / __builtin_popcount(owners);
                        for (; owners; owners &= owners - 1) {
                            credit[__builtin_ctz(owners)] += part;
                        }
                    }
                }
            }
        }
        for (int j = 0; j < P; j++) {
            for (int i = 0; i < j; i++) {
                if (dead[i] == dead[j]) {
                    credit[i] += 2520, credit[j] += 2520;
                } else {
                    credit[dead[i] > dead[j] ? i : j] += 5040;
                }
            }
        }
        int higher = 0, tied = 0;
        for (int i = 0; i < P; i++) {
            if (i != ME) {
                higher += credit[i] > credit[ME];
                tied += credit[i] == credit[ME];
            }
        }
        double v = higher ? 0. : tied ? .32 : 1.;
        return v - .08 * higher - .025 * tied + .07 * (dead[ME] > T + 5);
    }

    void refine(Decision& a, const Stake& v, const Forecast& f, const Stage::Reserve& reserve,
                Clock::time_point until) {
        int left = EXTINCTION - T;
        if (left < 5 || left > EVERY || aliveCount > 4 || !bombs.empty() || !canBomb(ME)) {
            return;
        }
        for (auto q : flames) {
            if (q.end >= T) {
                return;
            }
        }
        id[n++] = ME;
        for (int i = 0; i < P; i++) {
            if (ps[i].alive) {
                if (!f.open[0][ps[i].c]) {
                    return;
                }
                if (i != ME) {
                    id[n++] = i;
                }
            }
        }
        if (ps[ME].kills > ps[v.leader].kills + 1e-6) {
            if (a.b && reserve.grade[4] >= 2) {
                a = {4, 0, 0};
            }
            return;
        }
        if (!a.b && left != 5 && left % 4 != 0) {
            return;
        }
        Bombs in = bombs;
        in.push_back({ME, myCell(), T + FUSE, T});
        Forecast shot(in, min(left, 6), true);
        Stage::Reserve g(shot, myCell(), false);
        double val[5]{}, low[5]{};
        for (int side = 0; side < n; side++) {
            if (Clock::now() > until) {
                return;
            }
            auto both = in;
            if (side) {
                both.push_back({id[side], ps[id[side]].c, T + FUSE, T});
            }
            Forecast x(both, min(left, 6), true);
            for (int d = 0; d < 5; d++) {
                if (!g.grade[d] || (d != 4 && shot.dest(0, myCell(), d) == myCell())) {
                    continue;
                }
                double sum = 0;
                int count = side ? 10 : 34;
                for (int j = 0; j < count; j++) {
                    random = 0x19fe67u + unsigned(41 * T + side) * 56399u + unsigned(j) * 23417831u;
                    sum += path(x, d);
                }
                if (!side) {
                    val[d] = sum / count;
                    low[d] = val[d];
                } else {
                    low[d] = min(low[d], sum / count);
                }
            }
        }
        double best = -100;
        int pick = -1;
        for (int d = 0; d < 5; d++) {
            if (!g.grade[d] || (d != 4 && shot.dest(0, myCell(), d) == myCell())) {
                continue;
            }
            double score = .79 * val[d] + .21 * low[d] - (g.grade[d] == 1 ? .15 : 0);
            if (score > best) {
                best = score;
                pick = d;
            }
        }
        if (pick < 0) {
            return;
        }
        bool tied = abs(ps[ME].kills - ps[v.leader].kills) < 1e-6;
        // In a quiet ring an equal finish is a shared title. Decline a poor
        // speculative attack; accept more variance when behind on the board.
        double threshold = tied ? max(.35, v.prior) : min(.22, v.prior + .025);
        if (best > threshold + (a.b ? -.04 : .045)) {
            a = {pick, 1, 0};
        } else if (a.b && tied && best < .20 && reserve.grade[4] >= 2) {
            a = {4, 0, 0};
        }
    }
};
} // namespace xy::Multi

// ---- 八代/multi/ring_plan.hpp ----

// 多人八格环的角点争夺和二次放置。

namespace xy::Multi {
using Stage::ringPosition;

// On the five-by-five board the eight leaves have one exit each.
// Close a gate only with an uncontested step into the inner cycle.
bool lock(Decision& ans, int cut, const Forecast& f) {
    if (cut > 1 || cut <= FUSE - EVERY || ringPosition(myCell()) != 3 || !canBomb(ME)) {
        return false;
    }
    int count = 0;
    for (int i = 0; i < P; i++) {
        if (i != ME && ps[i].alive && ringPosition(ps[i].c) == 1 && manhattan(myCell(), ps[i].c) == 1 &&
            f.open[0][ps[i].c]) {
            count++;
        }
    }
    if (!count) {
        return false;
    }
    auto in = bombs;
    in.push_back({ME, myCell(), T + FUSE, T});
    Forecast x(in, HH, true);
    if (!x.good[0][myCell()]) {
        return false;
    }
    Stage::Reserve r(x, myCell(), false);
    int pick = -1, best = -100;
    for (int d = 0; d < 4; d++) {
        int z = x.dest(0, myCell(), d);
        if (ringPosition(z) != 2 || !r.grade[d] || occupiedByRival(z)) {
            continue;
        }
        int y = nb[z][d],
            value = 9 * r.grade[d] - (r.possible[0][z] ? 10 : 0) - (occupiedByRival(y) ? 10 : 0);
        for (int i = 0; i < P; i++) {
            if (ps[i].alive && i != ME) {
                value += min(4, manhattan(ps[i].c, y));
            }
        }
        if (value > best) {
            best = value;
            pick = d;
        }
    }
    if (pick < 0 || r.possible[0][x.dest(0, myCell(), pick)] || r.grade[pick] < 2) {
        return false;
    }
    ans = {pick, 1, 0};
    return true;
}

// Before the next shrink, race to a corner of the eight-cell cycle.
// The outer cells turn into leaves at cut. A disputed move has two
// outcomes: finish at the requested cell or stay at the origin.
// dp[k&1] is the best discounted continuation at the start of tick k.
void rally(Decision& ans, int cut) {
    if (cut > 2 * EVERY + 3 || cut <= -EVERY || aliveCount <= 2) {
        return;
    }
    Forecast f(bombs);
    if (!f.good[0][myCell()]) {
        return;
    }
    if (lock(ans, cut, f)) {
        return;
    }
    if (ans.b) {
        Bombs in = bombs;
        in.push_back({ME, myCell(), T + FUSE, T});
        Forecast test(in);
        Stage::Reserve r(test, myCell(), false);
        if (r.grade[ans.d] >= 2) {
            for (int i = 0; i < P; i++) {
                if (i != ME && ps[i].alive && f.good[0][ps[i].c] && !test.good[0][ps[i].c]) {
                    return;
                }
            }
        }
    }
    int h = min(8, f.h);
    Stage::Reserve r(f, myCell(), false);
    float dp[2][CMAX]{};
    for (int c : active) {
        dp[h & 1][c] = ringPosition(c) == 3 ? 12 : 0;
    }
    int pick = -1;
    float top = -1e6;
    for (int k = h - 1; k >= 0; k--) {
        auto &cur = dp[k & 1], &next = dp[1 - (k & 1)];
        for (int c : active) {
            if ((!k && c != myCell()) || !f.open[k][c]) {
                cur[c] = -300;
                continue;
            }
            float best = -300;
            auto value = [&](int z) {
                if (!f.safe[k][z] || !f.good[k + 1][z]) {
                    return -300.f;
                }
                int a = ringPosition(z);
                float v = a == 3   ? 10.f
                          : a == 2 ? 3.f
                          : a == 1 ? (cut - k <= 5 ? -9.f : -1.f)
                                   : -1.5f * Stage::centerDist(z);
                if (collapse[z] - T - k <= 4) {
                    v -= 8;
                }
                return .90f * next[z] + v;
            };
            float hold = value(c);
            for (int d = 0; d <= 4; d++) {
                int z = f.dest(k, c, d);
                if (z == c && d != 4) {
                    continue;
                }
                float v = value(z);
                if (z != c && r.possible[k][z]) {
                    v -= (k ? .29f : occupiedByRival(z) ? .79f : .43f) * max(0.f, v - hold);
                }
                if (!k) {
                    if (!r.grade[d]) {
                        continue;
                    }
                    if (r.grade[d] == 1) {
                        v -= 88;
                    }
                    if (r.grade[d] == 2) {
                        v -= 6;
                    }
                    if (d == ans.d) {
                        v += 1;
                    }
                    if (z == blockedCell && blockStreak >= 2 && ringPosition(z) != 3) {
                        v -= 10;
                    }
                    if (v > top) {
                        top = v;
                        pick = d;
                    }
                }
                best = max(best, v);
            }
            cur[c] = best;
        }
    }
    if (pick < 0) {
        return;
    }
    if (!ans.b && r.grade[ans.d] && r.grade[pick] < r.grade[ans.d] && r.grade[pick] == 1) {
        return;
    }
    if (ans.b && ringPosition(myCell()) == 0 && cut > 7 &&
        ringPosition(f.dest(0, myCell(), pick)) == 0) {
        return;
    }
    if (ringPosition(myCell()) == 0 && ringPosition(f.dest(0, myCell(), pick)) == 0 && cut > 9 &&
        top < 8) {
        return;
    }
    ans = {pick, 0, 0};
}

// A second corner deployment can leave exactly one safe vertex.
// Reject a route without one spare step if a robust detour still exists.
void checkSecondPlacement(Decision& a) {
    if (aliveCount < 3 || !a.b || EXTINCTION - T < 5 || ringPosition(myCell()) != 3) {
        return;
    }
    bool other = false;
    for (auto b : bombs) {
        if (b.owner == ME && ringPosition(b.c) == 3) {
            other = true;
        }
    }
    if (!other) {
        return;
    }
    auto bs = bombs;
    bs.push_back({ME, myCell(), T + FUSE, T});
    Forecast x(bs);
    Stage::Reserve r(x, myCell(), false);
    if (r.grade[a.d] >= 2) {
        return;
    }
    Forecast f(bombs);
    Stage::Reserve alt(f, myCell(), false);
    Decision choice = a;
    int best = 0;
    for (int d = 0; d <= 4; d++) {
        int z = f.dest(0, myCell(), d);
        if (z == myCell() && d < 4) {
            continue;
        }
        int v = 10 * alt.grade[d] + (d == a.d) + (!alt.possible[0][z] ? 2 : 0);
        if (v > best && alt.grade[d] >= 2) {
            best = v;
            choice = {d, 0, 0};
        }
    }
    if (best) {
        a = choice;
    }
}
} // namespace xy::Multi

// Evaluate congestion on the contracting board. Each first action shares
// the same samples of opponents' orders. Later steps follow the surviving
// paths of each player's own time-expanded graph, not a joint optimal team.
// A sample uses no further placements after its initial volley. The next
// turn replans with the actual public volley. Ranks include prior casualties.
namespace xy::Tide {
struct Roll {
    static constexpr int Unit = 2520;
    static constexpr int H = 7;
    int id[PMAX], n=0;
    int basePoints[PMAX], first[PMAX];
    bool loaded[PMAX];
    unsigned random;
    unsigned draw() {
        random ^= random<<13; random ^= random>>17; random ^= random<<5;
        return random;
    }
    int priority[CMAX]{};
    int slots[CMAX], size=0;
    int potential[H+1][CMAX]{};

    Roll() {
        id[n++]=ME;
        for(int i=0;i<P;++i) {
            if(i!=ME && ps[i].alive) id[n++]=i;
            basePoints[i]=int(ps[i].kills*Unit+.5);
        }
        for(int i=0;i<n;++i) {
            first[i]=ps[id[i]].c;
            loaded[i]=canBomb(id[i]);
        }
        for(int c:active) {
            slots[size++]=c;
            int r=Stage::ringPosition(c);
            priority[c]=r==3?21:r==2?9:r==1?-14:-28;
        }
    }

    void rate(const Forecast& f) {
        int h=min(H,f.h);
        for(int k=h-1;k>=0;--k) {
            for(int j=0;j<size;++j) {
                int c=slots[j], best=-10000,count=0;
                if(f.open[k][c]) for(int d=0;d<5;++d) {
                    int u=f.dest(k,c,d);
                    if(u==c && d!=4)continue;
                    if(!f.safe[k][u])continue;
                    int x=priority[u]+(k+1<h?potential[k+1][u]*3/4:0);
                    if(f.good[k+1][u])++count;
                    best=max(best,x);
                }
                potential[k][c]=best+4*count;
            }
        }
    }

    double play(const Forecast& f,int dir,unsigned seed) {
        int pos[PMAX], to[PMAX], ended[PMAX], score[PMAX];
        int live=n;
        int h=min(H,f.h);
        for(int i=0;i<P;++i) {
            ended[i]=ps[i].alive?h:ps[i].death-T;
            score[i]=basePoints[i];
        }
        for(int j=0;j<n;++j)pos[j]=first[j];
        for(int k=0;k<h && live>1;++k) {
            unsigned activeMask=0, stop=0;
            for(int j=0;j<n;++j) {
                if(ended[id[j]]<h)continue;
                if(!f.open[k][pos[j]]) {
                    ended[id[j]]=k; --live;
                } else activeMask|=1u<<j;
            }
            for(unsigned m=activeMask;m;m&=m-1) {
                int j=__builtin_ctz(m),c=pos[j];
                if(j==0 && k==0)to[j]=f.dest(k,c,dir);
                else {
                    random=seed ^ (0x8da6b343u*(k*PMAX+j+1));
                    int best=-100000;
                    const bool wait=f.safe[k][c] && f.good[k+1][c];
                    int caution=j?45+(draw()&63):95;
                    for(int d=0;d<5;++d) {
                        int z=f.dest(k,c,d);
                        int noise=int(draw()&(j?63:15));
                        if(c==z && d!=4)continue;
                        int val=priority[z]+noise+ (k+1<h?potential[k+1][z]:0);
                        if(!f.safe[k][z]) val-=26000;
                        else if(!f.good[k+1][z])val-=11000;
                        else if(k+1<h && f.safe[k+1][z])val+=17;
                        if(c==z) val+=j?14:6;
                        else {
                            int risk=0;
                            for(unsigned a=activeMask^(1u<<j);a;a&=a-1) {
                                int other=pos[__builtin_ctz(a)];
                                if(other==z)risk+=2;
                                else if(manhattan(other,z)==1)risk++;
                            }
                            val-=(risk*caution)/(wait?3:1);
                        }
                        if(val>best)best=val,to[j]=z;
                    }
                }
                if(to[j]==c)stop|=1u<<j;
                for(int i=0;i<j;i++)
                    if((activeMask>>i&1) && to[j]==to[i])stop|=(1u<<i)|(1u<<j);
            }
            for(unsigned m=stop;m;) {
                int j=__builtin_ctz(m);m&=m-1;
                for(unsigned a=activeMask&~stop;a;a&=a-1) {
                    int i=__builtin_ctz(a);
                    if(to[i]==pos[j])stop|=1u<<i,m|=1u<<i;
                }
            }
            for(unsigned m=activeMask;m;m&=m-1) {
                int j=__builtin_ctz(m);
                if(!(stop>>j&1))pos[j]=to[j];
                int c=pos[j];
                if(f.safe[k][c])continue;
                --live;ended[id[j]]=k;
                unsigned owners=f.owners[k][c]&~(1u<<id[j]);
                if(owners) {
                    int share=Unit/__builtin_popcount(owners);
                    for(;owners;owners&=owners-1)score[__builtin_ctz(owners)]+=share;
                }
            }
        }
        bool alive=ended[ME]==h,end=live<=1 || EXTINCTION-T<=h;
        double extra=(alive?0.20:-.10);
        if(alive && !end) extra+=priority[pos[0]]*.004;
        for(int i=0;i<P;i++) for(int j=0;j<i;j++) {
            if(ended[i]==ended[j]) score[i]+=Unit,score[j]+=Unit;
            else score[ended[i]>ended[j]?i:j]+=2*Unit;
        }
        double loss=0;
        for(int i=0;i<P;i++)if(i!=ME){
            if(!end && alive && ended[i]==h) {
                loss+=.5+clamp((score[i]-score[ME])/(Unit*6.),-.35,.35);
            } else loss+=score[i]>score[ME]?1.:score[i]==score[ME]?.5:0.;
        }
        return -loss+extra+(loss<.01?.2:0.);
    }

    void improve(Decision& a,const Forecast& base, Clock::time_point deadline) {
        int left=EXTINCTION-T;
        if(!base.open[0][first[0]] || n<3 || left<=0 || left>2*EVERY+10) return;
        if(bombs.empty() && !a.b && left>EVERY && base.good[0][first[0]]) return;
        double total[ACTIONS]{}, downside[ACTIONS]{};
        bool allow[ACTIONS]{};
        int ref=a.d+5*a.b;
        int count=0;
        for(int batch=0;batch<18;++batch) {
            if(Clock::now()>=deadline) break;
            random=123721u*(1+T)+7793u*(1+batch);
            auto volley=bombs;
            for(int j=1;j<n;++j) if(loaded[j]) {
                int odds=left==FUSE+1?37:left<=FUSE?23:left<=EVERY?6:10;
                if(batch>=4 && int(draw()%100)<odds)
                    volley.push_back({id[j],first[j],T+FUSE,T});
            }
            for(int b=0;b<=int(loaded[0]);++b) {
                auto bs=volley;
                if(b)bs.push_back({ME,first[0],T+FUSE,T});
                Forecast f(bs,min(base.h,H),true);
                rate(f);
                for(int d=0;d<5;++d) {
                    int act=d+5*b;
                    if(!batch) allow[act]=d==4 || base.dest(0,first[0],d)!=first[0] || act==ref;
                    if(!allow[act])continue;
                    double v=0;
                    for(int s=0;s<4;s++)
                        v+=play(f,d,(batch*4+s+1)*0x87dfc385u);
                    total[act]+=v*.25;
                    downside[act]=min(downside[act],v*.25);
                }
            }
            ++count;
        }
        if(count<5 || !allow[ref])return;
        int choice=ref;
        double best=-1e9;
        for(int k=0;k<ACTIONS;k++)if(allow[k]) {
            double val=.88*total[k]/count+.12*downside[k];
            if(k==ref)val+=.115;
            if(k>=5 && left>FUSE)val-=.065;
            if(val>best)best=val,choice=k;
        }
        a={choice%5,choice/5,0};
    }
};
}

// Before a new commitment, ask whether the first escape tile can
// be taken by another player. A route that is safe only if we win
// a collision isn't a reliable backup. Each branch uses the same
// volley for all ten actions; avoid trading early survival for crates.
namespace xy::ReserveExit {
void inspect(Decision& move, const Forecast& base, Clock::time_point deadline) {
    if (base.h<8 || !base.good[0][myCell()] || collapse[myCell()]<=T+8) return;
    int p=myCell(), ref=move.d+5*move.b;
    if (bombs.empty() && !move.b) return;
    int targets[3],n=0;
    for (int r=1;r<=5 && n<3;++r)
        for(int i=0;i<P && n<3;++i)
            if(i!=ME && ps[i].alive && manhattan(p,ps[i].c)==r && canBomb(i))
                targets[n++]=i;
    int low[10], value[10]{};
    fill_n(low,10,3);
    int free=base.dest(0,p,move.d);
    int best=ref;
    double top=-1e9;
    for (int drop=0;drop<=int(canBomb(ME));++drop) {
        auto scene=bombs;
        if(drop)scene.push_back({ME,p,T+FUSE,T});
        for(int m=0;m<(1<<n);++m) {
            if(Clock::now()>deadline) return;
            auto volley=scene;
            for(int j=0;j<n;++j) if(m>>j&1)
                volley.push_back({targets[j],ps[targets[j]].c,T+FUSE,T});
            Forecast x(volley,8);
            Stage::Reserve r(x,p,false);
            for(int d=0;d<5;++d) {
                int key=d+drop*5, z=x.dest(0,p,d), g=r.grade[d];
                if(z!=p && r.possible[0][z] && (!x.safe[0][p] || !x.good[1][p]))g=0;
                low[key]=min(low[key],g);
                value[key]+=(m?1:5)*(g==3?3:g==2?1:g==1?-6:-25);
            }
        }
        for(int d=0;d<=4;++d) {
            int key=d+5*drop,z=base.dest(0,p,d);
            if(z==p && d!=4)continue;
            double score=1000*low[key]+value[key]+degree[z]*2+(z==free?10:0)
                          -3*drop+ (key==ref?15:0);
            if(score>top)top=score,best=key;
        }
    }
    if (low[ref]<=1 && low[best]>=2) move={best%5,best/5,0};
}
}

namespace xy::Multi {
// 二者均相对于本步起点。时钟检查次序会影响迭代深度。
constexpr auto pursuitBudget = chrono::milliseconds(23);
constexpr auto branchBudget = chrono::milliseconds(29);

Decision chooseAction() {
    // 双人开局直接进入单挑路径，不建立多人概率模型。
    if (P == 2) {
        return baseDecision();
    }

    const auto begin = Clock::now();
    const bool cross = Stage::cross();
    Decision choice = cross ? Cross::chooseCross() : baseDecision();
    const int origin = myCell();
    if (T >= EXTINCTION || collapse[origin] <= T) {
        return choice;
    }

    // cut 是距 EXTINCTION 前两个缩圈周期的相对步数。负值表示已经越过该节点。
    const int cut = Stage::crossIn();
    aliveCount = countSurvivors();
    recordOpponents();

    // 只剩两人时沿用当前地图的基准动作。
    if (aliveCount < 3) {
        return choice;
    }

    Forecast base(bombs);
    Stage::Reserve safe(base, origin, false);
    Crown::Stake stake(base, safe);

    // 中盘追击和环形残局互斥。十字残局的专用解不再参与通用滚动评估。
    if (cut > 3 * EVERY) {
        if (Clock::now() - begin < pursuitBudget) {
            seek(choice, stake);
        }
    } else if (!cross) {
        if (cut > -EVERY) {
            rally(choice, cut);
        } else {
            checkSecondPlacement(choice);
        }
    }

    // 同一批对手应答下比较候选，剩余预算留给进程通信与裁判。
    auto until = begin + branchBudget;
    if (Clock::now() < until && (!cross || cut > EVERY) && cut <= 3 * EVERY) {
        Branch candidates;
        candidates.assess(stake, choice, base, cut, until);
        if (!cross && cut <= -EVERY && Clock::now() < until) {
            RingRoll rollout;
            rollout.refine(choice, stake, base, safe, until);
        }
    }

    if (!cross && cut<=10 && aliveCount>=3 && Clock::now()<until) {
        Tide::Roll().improve(choice,base,until);
    }

    if (cut>2*EVERY && Clock::now()<until) ReserveExit::inspect(choice,base,until);
    // 已有放置改变末局得分时，以可证明独赢的动作作最后校正。
    if (!cross && cut <= -EVERY && aliveCount <= 4 && !bombs.empty()) {
        Cross::me = origin;
        Cross::left = cut;
        Cross::Finish proof;
        proof.prove(choice, base);
    }
    lastRequested = choice.d;
    lastOrigin = origin;
    return choice;
}
} // namespace xy::Multi

int main() {
    if (!xy::initGame()) {
        return 0;
    }
    while (xy::readState()) {
        if (!xy::reply(xy::Multi::chooseAction())) {
            break;
        }
    }
    return 0;
}
