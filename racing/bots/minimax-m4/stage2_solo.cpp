#define MODE_SOLO 1
// mole / jade —— 双车阶段。光束搜索 + 裁判同款物理推演（队伍版与个人版共用一套内核）
#pragma GCC optimize("O3")
#pragma GCC target("avx2,fma")
#include <cstdio>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <chrono>
#include <algorithm>
#include <vector>
// 赛车物理与裁判（CodinGame Mad Pod Racing 规则）。只有头文件，标准 C++17，无第三方依赖。
// 1～8 辆车，每辆车属于一个队。坐标：x 向右，y 向下。物理量全部用 double。
// 裁判用的就是这一份；你也可以把它抄进自己的程序里做推演。
#include <algorithm>
#include <cmath>
#include <vector>
namespace race {
constexpr double PI = 3.141592653589793;
constexpr double COS18 = 0.9510565162951536, SIN18 = 0.30901699437494745;   // 每回合最多转 18 度
constexpr int MAXP = 8, MAXC = 16;
constexpr int SHIELD = -1, BOOST = 650;
struct V { double x, y; };
inline V operator+(V a, V b) { return {a.x + b.x, a.y + b.y}; }
inline V operator-(V a, V b) { return {a.x - b.x, a.y - b.y}; }
inline V operator*(V a, double k) { return {a.x * k, a.y * k}; }
inline double dot(V a, V b) { return a.x * b.x + a.y * b.y; }
inline double cross(V a, V b) { return a.x * b.y - a.y * b.x; }
inline double len2(V a) { return dot(a, a); }
inline V unit(V a) { return a * (1. / std::sqrt(std::max(1.e-20, len2(a)))); }

enum State { RUNNING = 0, FINISHED = 1, RETIRED = 2 };   // 在跑、已冲线、已出局
struct Pod {
    V p{}, v{}, u{};        // 位置、速度、朝向（单位向量）
    int passed = 0;         // 已过圈点总数（起点不算）
    int cooldown = 0;       // 护盾后还剩几回合没有推力
    int boost = 1;          // 还有没有加速，每辆车各一次
    int state = RUNNING;
    double lastLeg = 1e9;   // 进入最后一段（只差终点）的时刻，单位回合，带小数
    double done = 1e9;      // 冲线的时刻
    int left = 0;           // 离场的回合
};
struct Order { int x, y, power; };   // power：0～200，SHIELD，BOOST

struct Race {
    int n = 0, laps = 3, need = 0, pods = 0, teams = 0, turn = 0;
    bool solo = false;                        // true：各自为战，跑完或出局的车离场，比赛继续排名次
    int teamOf[MAXP]{}, age[MAXP]{};          // age：该队距离上次有车过点的回合数
    V cp[MAXC]{};
    Pod q[MAXP];
    int cap = 24; long long capHits = 0;      // 一回合连撞次数上限，以及碰到上限的次数
    struct Hit { double t; int a, b; V at; double impulse; };
    struct Pass { double t; int pod, passed; };
    std::vector<Hit> hits; std::vector<Pass> passes; bool record = false;   // 回放用：本回合的碰撞和过点

    V target(const Pod& p) const { return cp[(p.passed + 1) % n]; }

    // 建一局。track 是圈点；team[i] 是第 i 辆车的队号；start 可以为空（用官方发车位）
    void init(const std::vector<V>& track, int laps_, const std::vector<int>& team, bool solo_, const std::vector<V>* start = nullptr) {
        n = int(track.size()); laps = laps_; need = n * laps; pods = int(team.size()); solo = solo_; turn = 0; teams = 0; capHits = 0;
        for (int i = 0; i < n; i++) cp[i] = track[i];
        for (int i = 0; i < pods; i++) { teamOf[i] = team[i]; teams = std::max(teams, team[i] + 1); }
        for (int k = 0; k < MAXP; k++) age[k] = 0;
        cap = pods <= 4 ? 24 : 4 * pods * (pods - 1) / 2;
        const V axis = unit(cp[1 % n] - cp[0]), side = {-axis.y, axis.x};
        for (int i = 0; i < pods; i++) {
            Pod& p = q[i]; p = Pod{};
            const V z = start ? (*start)[i] : cp[0] + side * ((i % 2 ? 1 : -1) * (500 + 1000 * (i / 2)));   // 依次 ∓500、∓1500…
            p.p = {std::floor(z.x + .5), std::floor(z.y + .5)};
            p.u = unit(target(p) - p.p);
        }
    }
    // 多人赛发车位：排在以 1 号圈点为圆心、过起点的圆弧上，相邻两车隔 1000，每辆车到 1 号圈点一样远
    static std::vector<V> arc(const std::vector<V>& track, int pods) {
        const V c = track[1 % track.size()], r = track[0] - c; const double R = std::sqrt(len2(r)), step = 2 * std::asin(std::min(1., 500 / R));
        std::vector<V> s;
        for (int i = 0; i < pods; i++) { const double a = (i - (pods - 1) / 2.) * step, C = std::cos(a), S = std::sin(a); s.push_back(c + V{C * r.x - S * r.y, S * r.x + C * r.y}); }
        return s;
    }

    // 一段直线位移 move 是否经过圈点（半径 600）。rel = 圈点 - 起点
    static bool through(V move, V rel) {
        const double c = len2(rel) - 360000.;
        if (c < 0) return true;
        const double d = dot(move, rel);
        if (d <= 0) return false;
        const double l = len2(move);
        return d < l ? d * d > c * l : l - 2 * d + c < 0;
    }
    // t0、t1：这段位移的起止时刻（本回合内 0～1）
    void check(int i, V from, double t0, double t1) {
        Pod& p = q[i];
        const V d = target(p) - from, m = p.p - from;
        if (!through(m, d)) return;
        const double c = len2(d) - 360000., b = dot(m, d), f = c <= 0 ? 0 : c / (b + std::sqrt(std::max(0., b * b - len2(m) * c)));
        const double when = turn - 1 + t0 + (t1 - t0) * f;
        ++p.passed; age[teamOf[i]] = 0;
        if (p.passed == need - 1) p.lastLeg = when;
        if (p.passed == need) p.done = when;
        if (record) passes.push_back({when, i, p.passed});
    }
    // 两车（半径各 400）在 [0, top) 内首次相撞的时刻，不撞返回 2。d、v 是相对位置、相对速度
    static double hit(V d, V v, double top) {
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
    // 弹性碰撞；开盾的车质量是 10 倍；冲量至少 120。返回冲量大小
    static double bounce(Pod& a, Pod& b, bool sa, bool sb) {
        const V d = a.p - b.p;
        const double r2 = len2(d);
        if (r2 < 1.e-12) return 0;
        const double ma = sa ? .1 : 1., mb = sb ? .1 : 1., inv = 1. / std::sqrt(r2);   // 质量的倒数
        const double f = -dot(d, a.v - b.v) * inv / (ma + mb);
        const V k = d * ((f + std::max(f, 120.)) * inv);
        a.v = a.v + k * ma;
        b.v = b.v - k * mb;
        if (r2 < 640000.00000001) {   // 消除数值误差造成的重叠
            const V z = d * (400.000005 * inv - .5);
            a.p = a.p + z;
            b.p = b.p - z;
        }
        return f + std::max(f, 120.);
    }
    // 走一回合。o[i] 是第 i 辆车的指令，离场的车不看。返回 -1 正常，否则是目标点和车重合或推力不合法的车号（局面不变）
    int step(const Order* o) {
        V dir[MAXP]; bool shield[MAXP]{};
        for (int i = 0; i < pods; i++) {
            if (q[i].state) continue;
            const V want = {o[i].x - q[i].p.x, o[i].y - q[i].p.y}; const int w = o[i].power;
            if (len2(want) == 0 || w < -1 || (w > 200 && w != BOOST)) return i;
            const V u = q[i].u, z = unit(want);
            if (!turn || dot(u, z) > COS18) dir[i] = z;                             // 第一回合可以朝任意方向
            else { const double s = cross(u, z) > 0 ? SIN18 : -SIN18; dir[i] = {COS18 * u.x - s * u.y, s * u.x + COS18 * u.y}; }
        }
        if (record) { hits.clear(); passes.clear(); }
        for (int i = 0; i < pods; i++) {
            Pod& p = q[i]; if (p.state) continue;
            p.u = dir[i];
            shield[i] = o[i].power < 0;
            if (shield[i]) { p.cooldown = 3; continue; }
            if (p.cooldown) { --p.cooldown; continue; }
            int w = o[i].power;
            if (w == BOOST) { if (p.boost) p.boost = 0; else w = 200; }
            p.v = p.v + p.u * w;
        }
        ++turn; for (int k = 0; k < teams; k++) ++age[k];
        V from[MAXP]; double since[MAXP]{};
        for (int i = 0; i < pods; i++) from[i] = q[i].p;
        double left = 1;
        for (int iter = 0;;) {
            double dt = left;
            int x = -1, y = -1;
            for (int i = 0; i < pods - 1; i++) if (!q[i].state) for (int j = i + 1; j < pods; j++) if (!q[j].state) {
                const double t = hit(q[i].p - q[j].p, q[i].v - q[j].v, dt);
                if (t < dt) { dt = t; x = i; y = j; }
            }
            for (int i = 0; i < pods; i++) if (!q[i].state) q[i].p = q[i].p + q[i].v * dt;
            if (x < 0) break;
            const double now = 1 - left + dt, f = bounce(q[x], q[y], shield[x], shield[y]);
            if (record) hits.push_back({turn - 1 + now, x, y, (q[x].p + q[y].p) * .5, f});
            check(x, from[x], since[x], now); check(y, from[y], since[y], now);
            from[x] = q[x].p; from[y] = q[y].p; since[x] = since[y] = now;
            left -= dt;
            if (left <= 1.e-12) break;
            if (++iter > cap) { ++capHits; break; }
        }
        for (int i = 0; i < pods; i++) {
            Pod& p = q[i]; if (p.state) continue;
            p.p = {std::floor(p.p.x + .5), std::floor(p.p.y + .5)};
            p.v = {std::trunc(.85 * p.v.x), std::trunc(.85 * p.v.y)};
            check(i, from[i], since[i], 1);
        }
        if (solo) for (int i = 0; i < pods; i++) if (!q[i].state) {
            if (q[i].passed >= need) leave(i, FINISHED);
            else if (expired(teamOf[i])) leave(i, RETIRED);
        }
        return -1;
    }
    void leave(int i, int state) { q[i].state = state; q[i].left = turn; q[i].v = {0, 0}; }
    bool expired(int k) const {   // 100 回合没过点出局；过了第一个点之后，实际是第 101 回合判
        bool any = false; for (int i = 0; i < pods; i++) any |= teamOf[i] == k && q[i].passed > 0;
        return age[k] >= 100 + any;
    }
    double gap(const Pod& p) const { return len2(target(p) - p.p); }
    int lead(int k) const {
        int b = -1;
        for (int i = 0; i < pods; i++) if (teamOf[i] == k && (b < 0 || q[i].passed > q[b].passed || (q[i].passed == q[b].passed && !(gap(q[b]) < gap(q[i]))))) b = i;
        return b;
    }
    // ---------- 两队对抗（官方规则）：1 甲胜，-1 乙胜，0 平，2 未结束
    int result() const {
        double fin[2] = {1e9, 1e9}, leg[2] = {1e9, 1e9};
        for (int i = 0; i < pods; i++) { fin[teamOf[i]] = std::min(fin[teamOf[i]], q[i].done); leg[teamOf[i]] = std::min(leg[teamOf[i]], q[i].lastLeg); }
        if (fin[0] < 1e8 || fin[1] < 1e8) return int(fin[0] < fin[1]) - int(fin[1] < fin[0]);   // 同一回合都冲线：先到的胜
        if (expired(0) || expired(1)) return int(expired(1)) - int(expired(0));
        if (turn >= 500) {   // 500 回合：比领先车的过点数；都只差终点时，先进入最后一段的胜；否则比离下一个圈点的距离
            const Pod &c = q[lead(0)], &d = q[lead(1)];
            if (c.passed != d.passed) return c.passed > d.passed ? 1 : -1;
            if (c.passed == need - 1 && leg[0] != leg[1]) return leg[0] < leg[1] ? 1 : -1;
            const double g = gap(d) - gap(c);
            return int(g > 0) - int(g < 0);
        }
        return 2;
    }
    // ---------- 各自为战
    bool over() const {
        int run = 0; for (int i = 0; i < pods; i++) run += !q[i].state;
        return run <= 1 || turn >= 500;
    }
    // a 的名次是否在 b 前面。先比冲线早晚；再是还在跑的（过点多、同点数看进度）；最后是出局的，出局晚的在前
    int compare(int a, int b) const {   // 1：a 在前，-1：b 在前，0：并列
        const Pod &x = q[a], &y = q[b]; auto cls = [](const Pod& p) { return p.state == FINISHED ? 2 : p.state == RUNNING ? 1 : 0; };
        if (cls(x) != cls(y)) return cls(x) > cls(y) ? 1 : -1;
        if (x.state == FINISHED) return int(x.done < y.done) - int(y.done < x.done);
        if (x.state == RETIRED && x.left != y.left) return x.left > y.left ? 1 : -1;
        if (x.passed != y.passed) return x.passed > y.passed ? 1 : -1;
        if (x.passed == need - 1 && x.lastLeg != y.lastLeg) return x.lastLeg < y.lastLeg ? 1 : -1;
        const double g = gap(y) - gap(x); return int(g > 0) - int(g < 0);
    }
    // 名次，1 最好；并列时同名次（1、2、2、4）
    std::vector<int> ranks() const {
        std::vector<int> r(pods, 1);
        for (int i = 0; i < pods; i++) for (int j = 0; j < pods; j++) if (i != j && compare(j, i) > 0) ++r[i];
        return r;
    }
    int degrees(int i) const { return turn ? (int(std::round(std::atan2(q[i].u.y, q[i].u.x) / (PI / 180.))) + 360) % 360 : -1; }
};
}   // namespace race
#if !MODE_SOLO
// 个人版不用 iris 的网络
#endif

using namespace race;
typedef std::chrono::steady_clock Clock;

#ifndef MODE_SOLO
#define MODE_SOLO 0      // 0：队伍版（开一辆车）；1：个人版（一个程序开两辆车）
#endif
#ifndef KPROJ
#define KPROJ 2.0        // 评估时把位置按速度往前投影多少回合
#endif
#ifndef EVAL_SAT
#define EVAL_SAT 1       // 1：投影不越过切弯点
#endif
#ifndef QRAD
#define QRAD 550.0       // 评估用的"切弯点"离圈心的距离
#endif
#ifndef DEPTH
#define DEPTH (MODE_SOLO ? 12 : 5)
#endif
#ifndef BUDGET
#if MODE_SOLO
#define BUDGET 34.0      // 个人版：两辆车各用这么多毫秒
#else
#define BUDGET 45.0      // 队伍版：一辆车的预算
#endif
#endif
#ifndef WSTART
#define WSTART 64        // 起始光束宽度（先保证第一遍能搜完，再翻倍）
#endif
#ifndef WRUN
#define WRUN 64          // 个人版里跑圈那辆车的起始宽度
#endif
#ifndef BRUN
#define BRUN 40.0        // 个人版里跑圈那辆车的毫秒预算
#endif
#ifndef BBLK
#define BBLK 26.0        // 个人版里拦截位的毫秒预算
#endif
#ifndef KBLOCK
#define KBLOCK (MODE_SOLO ? 0.5 : 0.2)   // 拦截位的权重（0 = 纯跑圈）。队伍版实测 0.2 最好：0.2 赢 7/12，0 赢 4/12，0.4 赢 2/12
#endif
#ifndef OPPTHR
#define OPPTHR 200       // 推演里别的车用的推力
#endif

static Clock::time_point T0;
static inline double now_ms() { return std::chrono::duration<double, std::milli>(Clock::now() - T0).count(); }

static const int P = 4;
static int N = 0, LAPS = 3, NEED = 0, MYCAR = 0;
static V CP[MAXC];
static int passed[P], lastNext[P];
static V carU[P]; static int carCool[P], carBoost[P];
static int oppBoost[P];
static int isMine[P];          // 这辆车是不是我自己开的
static Order forced[MAXP]; static bool forcedOn[MAXP];   // 推演第一步里这些车用指定指令
static double KB = 0;          // 这辆车当拦截位时，"对手领跑车离目标越远越好"占的权重
static double pvx[P], pvy[P];
static double rem[80];

static const int NA_ROOT = 9, NT_ROOT = 5, NA_MID = 7, NT_MID = 3;
static const double ANG_ROOT[9] = {-18, -13.5, -9, -4.5, 0, 4.5, 9, 13.5, 18};
static const int THR_ROOT[5] = {0, 50, 100, 150, 200};
static const double ANG_MID[7] = {-18, -12, -6, 0, 6, 12, 18};
static const int THR_MID[3] = {0, 100, 200};
static const int NACT_MID = NA_MID * NT_MID;
static int NACT_ROOT = NA_ROOT * NT_ROOT + 2 * NA_ROOT;
static int boostOff = 45, shieldOff = 54;
static double cr[9], sr[9], cm[7], sm[7];

struct Node { Race r; float val; int first; };
static std::vector<Node> bufA, bufB;
static std::vector<int> idx;
static std::vector<uint64_t> keys;

#if !MODE_SOLO
// 队伍版：按 iris 的约定，用她训练的网络打分
static int KH[4], LEADCAR; static bool BLOCKING;
static inline void fill8(const Pod& p, double* o) { o[0] = p.p.x; o[1] = p.p.y; o[2] = p.v.x; o[3] = p.v.y; o[4] = p.u.x; o[5] = p.u.y; o[6] = p.cooldown; o[7] = p.boost; }
static inline double Tof(const Race& r, int i) {
    const Pod& p = r.q[i];
    int k = KH[i] - p.passed;
    if (k <= 0) return 0;
    if (k > 3) k = 3;
    const int a = (p.passed + 1) % r.n, b = (p.passed + 2) % r.n, c = (p.passed + 3) % r.n;
    double o[8]; fill8(p, o);
    return iris_net::turnsToGo(o, &r.cp[a].x, &r.cp[b].x, &r.cp[c].x, k);
}
static inline float evalNode(const Race& r, int depth) {
    const Pod& p = r.q[MYCAR];
    if (p.passed >= r.need) return 1e7f - depth;
    if (!BLOCKING) {   // 跑：自己的剩余回合越少越好
        double val = -(Tof(r, MYCAR) + rem[KH[MYCAR]] / 950.);
        if (p.boost) val += 1.5;
        const double dd = std::sqrt(len2(p.p - r.q[1].p));
        if (dd < 900.) val -= 3. * (900. - dd) / 900.;   // 离队友太近让线
        return float(val);
    }
    const Pod& o = r.q[LEADCAR];   // 拦：对方领跑车越慢越好
    if (o.passed >= r.need) return -1e6f;
    double b8[8], o8[8]; fill8(p, b8); fill8(o, o8);
    const int a = (o.passed + 1) % r.n, b = (o.passed + 2) % r.n;
    double val = Tof(r, LEADCAR) + iris_net::blockGain(o8, b8, &r.cp[a].x, &r.cp[b].x) + rem[KH[LEADCAR]] / 950.;
    if (p.boost) val += 0.5;
    return float(val);
}
#else
static inline float evalNode(const Race& r, int depth) {
    const Pod& p = r.q[MYCAR];
    const int ps = p.passed;
    if (ps >= r.need) return 1e7f - depth;
    const V ci = r.cp[(ps + 1) % r.n];
    const V pp0 = p.p + p.v * KPROJ;
    const double D1 = std::sqrt(len2(ci - pp0));
    if (ps == r.need - 1) return float(-std::max(0., D1 - 600.));
    const V cj = r.cp[(ps + 2) % r.n];
    const V a = unit(pp0 - ci), b = unit(cj - ci), m = a + b;
    const V q = len2(m) > 0.04 ? ci + unit(m) * QRAD : ci;      // 入弯、出弯方向角平分线上的切弯点
#if EVAL_SAT == 0
    const double d = std::sqrt(len2(pp0 - q));
#else
    const double Dq = std::sqrt(len2(q - p.p));
    const double sp = std::sqrt(len2(p.v));
    const double k = sp > 1. ? std::min<double>(KPROJ, Dq / sp) : 0.;
    const V pp = p.p + p.v * k;
    double d = std::sqrt(len2(pp - q));
#if EVAL_SAT == 2
    if (d > Dq) d = Dq;
#endif
#endif
    float val = float(-(d + std::sqrt(len2(cj - q)) + rem[ps + 1]));
    if (KB > 0) {   // 拦截位：对手跑得最靠前的那辆车离它的目标越远越好
        int lead = -1;
        for (int j = 2; j < P; j++) if (r.q[j].passed < r.need && (lead < 0 || r.q[j].passed > r.q[lead].passed)) lead = j;
        if (lead >= 0) {
            const Pod& o = r.q[lead];
            val += float(KB * (std::sqrt(len2(r.cp[(o.passed + 1) % r.n] - o.p)) + rem[o.passed]));
        }
    }
#if !MODE_SOLO
    {   // 队伍版：离队友太近要扣分，别撞自己人、别挡她的线
        const V d = r.q[MYCAR].p - r.q[1].p;
        const double dd = std::sqrt(len2(d));
        if (dd < 1500.) val -= float((1500. - dd) * 0.4);
    }
#endif
    return val;
}

#endif

static inline void myOrder(const Race& r, double c, double s, int power, Order& o) {
    const V u = r.q[MYCAR].u, p = r.q[MYCAR].p;
    const V dir = {u.x * c - u.y * s, u.x * s + u.y * c};
    o.x = int(std::floor(p.x + dir.x * 100000.0 + .5));
    o.y = int(std::floor(p.y + dir.y * 100000.0 + .5));
    o.power = power;
}

// 返回最好的根动作；超时返回 -1
static int search(const Race& root, int W, int D, double budget) {
    bufA[0].r = root; bufA[0].val = evalNode(root, 0); bufA[0].first = -1;
    int cnt = 1;
    for (int d = 0; d < D; d++) {
        int ncnt = 0;
        const int nact = d == 0 ? NACT_ROOT : NACT_MID;
        for (int i = 0; i < cnt; i++) {
            if ((i & 7) == 0 && now_ms() > budget) return -1;
            const Node& nd = bufA[i];
            Order o[MAXP];
            for (int j = 0; j < P; j++) {
                if (j == MYCAR) continue;
                const int k = (nd.r.q[j].passed + 1) % N;
                int tx = int(nd.r.cp[k].x), ty = int(nd.r.cp[k].y);
                if (tx == int(nd.r.q[j].p.x) && ty == int(nd.r.q[j].p.y)) tx++;
                o[j] = {tx, ty, (d == 0 && oppBoost[j]) ? BOOST : OPPTHR};
                if (d == 0 && forcedOn[j]) o[j] = forced[j];
            }
            for (int a = 0; a < nact; a++) {
                Node& c = bufB[ncnt];
                c.r = nd.r;
                if (d == 0) {
                    if (a < 45) myOrder(c.r, cr[a / 5], sr[a / 5], THR_ROOT[a % 5], o[MYCAR]);
                    else if (a < boostOff + NA_ROOT) myOrder(c.r, cr[a - boostOff], sr[a - boostOff], BOOST, o[MYCAR]);
                    else myOrder(c.r, cr[a - shieldOff], sr[a - shieldOff], SHIELD, o[MYCAR]);
                    c.first = a;
                } else {
                    myOrder(c.r, cm[a / 3], sm[a / 3], THR_MID[a % 3], o[MYCAR]);
                    c.first = nd.first;
                }
                if (c.r.step(o) >= 0) continue;
                c.val = evalNode(c.r, d + 1);
                ncnt++;
            }
        }
        int m = std::min(ncnt, 2 * W);
        for (int i = 0; i < ncnt; i++) idx[i] = i;
        auto cmp = [](int a, int b) { return bufB[a].val > bufB[b].val; };
        std::nth_element(idx.begin(), idx.begin() + m, idx.begin() + ncnt, cmp);
        std::sort(idx.begin(), idx.begin() + m, cmp);
        int kept = 0;
        for (int t = 0; t < m && kept < W; t++) {
            const Node& c = bufB[idx[t]];
            const Pod& p = c.r.q[MYCAR];
            const uint64_t key = (uint64_t(int((p.p.x + p.v.x * .5) / 220.)) & 0xFFFF)
                               | (uint64_t(int((p.p.y + p.v.y * .5) / 220.)) & 0xFFFF) << 16
                               | (uint64_t(int(p.u.x * 6.)) & 0xFF) << 32
                               | (uint64_t(int(p.u.y * 6.)) & 0xFF) << 40
                               | (uint64_t(p.passed) << 48);
            bool dup = false;
            for (int k = 0; k < kept; k++) if (keys[k] == key) { dup = true; break; }
            if (dup) continue;
            keys[kept] = key;
            bufA[kept] = c;
            kept++;
        }
        cnt = kept;
        if (!cnt) break;
    }
    if (!cnt) return -1;
    int bi = 0;
    for (int i = 1; i < cnt; i++) if (bufA[i].val > bufA[bi].val) bi = i;
    return bufA[bi].first;
}

// 把一行的输入填进局面；mine 表示这辆车是不是我自己开的（自己开的车朝向、冷却、加速都精确知道）
static void setup(Race& root, const int x[P], const int y[P], const int vx[P], const int vy[P], const int ang[P], const int nx[P], int turn) {
    root.n = N; root.laps = LAPS; root.need = NEED; root.pods = P; root.solo = false; root.turn = turn;
    root.cap = 24;
    for (int i = 0; i < N; i++) root.cp[i] = CP[i];
    for (int i = 0; i < P; i++) {
        root.teamOf[i] = i < 2 ? 0 : 1;
        Pod& q = root.q[i];
        q = Pod{};
        q.p = {double(x[i]), double(y[i])}; q.v = {double(vx[i]), double(vy[i])};
        q.passed = passed[i];
        if (isMine[i]) { q.u = carU[i]; q.cooldown = carCool[i]; q.boost = carBoost[i]; }
        else { const double a = ang[i] * PI / 180; q.u = {std::cos(a), std::sin(a)}; }
    }
}

// 为 MYCAR 选动作；返回根动作编号，-1 表示没算完
static double BUD = BUDGET;
static int choose(const Race& root, int W0, double kb) {
    KB = kb;
    boostOff = carBoost[MYCAR] ? 45 : -1;
    shieldOff = carCool[MYCAR] ? -1 : (carBoost[MYCAR] ? 54 : 45);
    NACT_ROOT = 45 + (carBoost[MYCAR] ? NA_ROOT : 0) + (carCool[MYCAR] ? 0 : NA_ROOT);
    int best = -1, W = W0;
    while (W <= 1024) {
        const int a = search(root, W, DEPTH, BUD);
        if (a < 0) break;
        best = a; W *= 2;
    }
    return best;
}

static void applyAct(int best, int px, int py, int& tx, int& ty, int& pw) {
    double c, s;
    if (best < 45) { c = cr[best / 5]; s = sr[best / 5]; pw = THR_ROOT[best % 5]; }
    else if (best < boostOff + NA_ROOT) { c = cr[best - boostOff]; s = sr[best - boostOff]; pw = BOOST; }
    else { c = cr[best - shieldOff]; s = sr[best - shieldOff]; pw = SHIELD; }
    const V u = carU[MYCAR], dir = {u.x * c - u.y * s, u.x * s + u.y * c};
    tx = int(std::floor(px + dir.x * 100000.0 + .5)); ty = int(std::floor(py + dir.y * 100000.0 + .5));
}

// 按裁判的算法更新自己这辆车的朝向、冷却、加速
static void commit(int idx, int tx, int ty, int pw, int turn) {
    (void)tx; (void)ty; (void)turn;
    if (pw == SHIELD) carCool[idx] = 3;
    else if (carCool[idx]) --carCool[idx];
    else if (pw == BOOST && carBoost[idx]) carBoost[idx] = 0;
}
static void turnU(int idx, int px, int py, int tx, int ty, int turn) {
    const V want = {double(tx - px), double(ty - py)}, z = unit(want);
    if (!turn || dot(carU[idx], z) > COS18) carU[idx] = z;
    else { const double s = cross(carU[idx], z) > 0 ? SIN18 : -SIN18; carU[idx] = {COS18 * carU[idx].x - s * carU[idx].y, s * carU[idx].x + COS18 * carU[idx].y}; }
}

int main() {
    if (scanf("%d%d", &LAPS, &N) != 2) return 0;
    for (int i = 0; i < N; i++) { int x, y; if (scanf("%d%d", &x, &y) != 2) return 0; CP[i] = {double(x), double(y)}; }
    int myNo = 0;
#if !MODE_SOLO
    if (scanf("%d", &myNo) != 1) return 0;      // 我是队里 0 号还是 1 号车
#endif
    (void)myNo;
    NEED = N * LAPS;
    rem[NEED] = rem[NEED - 1] = 0;
    for (int k = NEED - 2; k >= 0; k--) rem[k] = rem[k + 1] + std::sqrt(len2(CP[(k + 1) % N] - CP[(k + 2) % N]));
    for (int i = 0; i < NA_ROOT; i++) { const double a = ANG_ROOT[i] * PI / 180; cr[i] = std::cos(a); sr[i] = std::sin(a); }
    for (int i = 0; i < NA_MID; i++) { const double a = ANG_MID[i] * PI / 180; cm[i] = std::cos(a); sm[i] = std::sin(a); }
#if !MODE_SOLO
    iris_net::init();
#endif
    const int WCAP = 1024;
    bufA.resize(WCAP); bufB.resize(WCAP * NACT_MID + 63 + 8); idx.resize(WCAP * NACT_MID + 63 + 8); keys.resize(WCAP);
    for (int i = 0; i < P; i++) { passed[i] = 0; lastNext[i] = -1; carCool[i] = 0; carBoost[i] = 1; oppBoost[i] = 1; isMine[i] = 0; forcedOn[i] = false; }
    isMine[0] = 1;
#if MODE_SOLO
    isMine[1] = 1;
#endif

    for (int turn = 0;; turn++) {
        int x[P], y[P], vx[P], vy[P], ang[P], nx[P];
        for (int i = 0; i < P; i++) if (scanf("%d%d%d%d%d%d", &x[i], &y[i], &vx[i], &vy[i], &ang[i], &nx[i]) != 6) return 0;
        int msg[4] = {0, 0, 0, 0};
#if !MODE_SOLO
        for (int& v : msg) if (scanf("%d", &v) != 1) return 0;
#endif
        T0 = Clock::now();   // 读完输入再记时刻
        for (int i = 0; i < P; i++) {
            if (turn > 0 && nx[i] != lastNext[i]) passed[i]++;
            lastNext[i] = nx[i];
            if (!isMine[i] && turn > 0) {   // 从速度变化猜别人有没有用掉加速
                const double dvx = vx[i] - .85 * pvx[i], dvy = vy[i] - .85 * pvy[i];
                if (dvx * dvx + dvy * dvy > 500. * 500.) oppBoost[i] = 0;
            }
            pvx[i] = vx[i]; pvy[i] = vy[i];
            if (turn == 0 && isMine[i]) carU[i] = unit(CP[nx[i] % N] - V{double(x[i]), double(y[i])});
        }
        Race root;
        setup(root, x, y, vx, vy, ang, nx, turn);
#if MODE_SOLO
        int tx[2], ty[2], pw[2];
        // 跑得靠前的那辆专心跑圈，另一辆当拦截位
        int runner = 0;
        {
            const double d0 = std::sqrt(len2(CP[(passed[0] + 1) % N] - V{double(x[0]), double(y[0])})) + rem[passed[0] > NEED ? NEED : passed[0]];
            const double d1 = std::sqrt(len2(CP[(passed[1] + 1) % N] - V{double(x[1]), double(y[1])})) + rem[passed[1] > NEED ? NEED : passed[1]];
            if (d1 < d0 - 500.) runner = 1;
        }
        for (int c = 0; c < 2; c++) {
            MYCAR = c;
            T0 = Clock::now();
            BUD = c == runner ? BRUN : BBLK;
            const int best = choose(root, c == runner ? WRUN : WSTART, c == runner ? 0. : KBLOCK);
            if (best < 0) {
                tx[c] = int(CP[nx[c] % N].x); ty[c] = int(CP[nx[c] % N].y); pw[c] = 200;
                if (tx[c] == x[c] && ty[c] == y[c]) tx[c]++;
            } else applyAct(best, x[c], y[c], tx[c], ty[c], pw[c]);
            commit(c, tx[c], ty[c], pw[c], turn);
            turnU(c, x[c], y[c], tx[c], ty[c], turn);
            forced[c] = {tx[c], ty[c], pw[c]}; forcedOn[c] = true;
        }
        for (int c = 0; c < 2; c++) {
            if (pw[c] == SHIELD) printf("%d %d SHIELD\n", tx[c], ty[c]);
            else if (pw[c] == BOOST) printf("%d %d BOOST\n", tx[c], ty[c]);
            else printf("%d %d %d\n", tx[c], ty[c], pw[c]);
        }
        fflush(stdout);
#else
        MYCAR = 0;
        // 队友报的位置：让它第一步正好走到那里（v' = 预计位移 - 朝向×推力）
        {
            const double dvx = msg[1] - x[1], dvy = msg[2] - y[1];
            if (dvx * dvx + dvy * dvy < 3000. * 3000. && dvx * dvx + dvy * dvy > 0.) {
                root.q[1].v = {dvx - root.q[1].u.x * OPPTHR, dvy - root.q[1].u.y * OPPTHR};
                if (root.q[1].cooldown) root.q[1].v = {dvx, dvy};
            }
        }
        BUD = BUDGET;
        // 定角色：对方两车里预计总时间小的是领跑车；我比队友慢 2.5 回合以上就拦截
        for (int i = 0; i < P; i++) KH[i] = std::min(NEED, passed[i] + 3);
        double full[4];
        for (int i = 0; i < P; i++) full[i] = Tof(root, i) + rem[KH[i]] / 950.;
        LEADCAR = full[2] <= full[3] ? 2 : 3;
        BLOCKING = full[0] > full[1] + 2.5;
        const int best = choose(root, WSTART, 0.);
        int tx, ty, pw;
        if (best < 0) {
            tx = int(CP[nx[0] % N].x); ty = int(CP[nx[0] % N].y); pw = 200;
            if (tx == x[0] && ty == y[0]) tx++;
        } else applyAct(best, x[0], y[0], tx, ty, pw);
        commit(0, tx, ty, pw, turn);
        turnU(0, x[0], y[0], tx, ty, turn);
        // 发给队友：a=角色（0 跑 1 拦），b、c=我预计下一回合结束时的位置，d=预计完赛回合×10
        const int thrust = pw == SHIELD ? 0 : (pw == BOOST ? 650 : pw);
        const int fx = int(x[0] + vx[0] + carU[0].x * thrust), fy = int(y[0] + vy[0] + carU[0].y * thrust);
        double rest = 0;
        if (passed[0] < NEED) rest = std::sqrt(len2(CP[(passed[0] + 1) % N] - V{double(x[0]), double(y[0])})) + rem[passed[0]];
        const int eta = int((turn + 1 + rest / 1000.) * 10);
        const int role = BLOCKING ? 1 : 0;   // 我实际在干什么就报什么
        if (pw == SHIELD) printf("%d %d SHIELD %d %d %d %d\n", tx, ty, role, fx, fy, eta);
        else if (pw == BOOST) printf("%d %d BOOST %d %d %d %d\n", tx, ty, role, fx, fy, eta);
        else printf("%d %d %d %d %d %d %d\n", tx, ty, pw, role, fx, fy, eta);
        fflush(stdout);
#endif
    }
}
