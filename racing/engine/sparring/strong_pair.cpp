#define SOLO_MODE 1
#pragma GCC optimize("O3")
#pragma GCC target("avx2,fma")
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
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <utility>

using race::V;
using race::dot;
using race::cross;
using race::len2;
using race::unit;
using std::clamp;

#ifndef SOLO_MODE
#define SOLO_MODE 0
#endif
#ifndef TIGHT_CONTACT
#define TIGHT_CONTACT 1
#endif
#ifndef EVFUT
#define EVFUT .0
#endif
#ifndef CELL
#define CELL 1.30
#endif
#ifndef HORIZON
#define HORIZON 32
#endif
#ifndef WORK
#define WORK 2300
#endif
#ifndef STARTWORK
#define STARTWORK 14500
#endif
#ifndef MOM
#define MOM 1.85
#endif
#ifndef INTWEIGHT
#define INTWEIGHT .018
#endif
#ifndef RAD
#define RAD 596
#endif

#ifndef CONTACT
#define CONTACT 1
#endif
#ifndef HOSTILE
#define HOSTILE 0.43
#endif
#ifndef CONTACT_DEPTH
#define CONTACT_DEPTH 2
#endif

#ifndef POLISH
#define POLISH 1
#endif
#ifndef POLISH_ITER
#define POLISH_ITER 36
#endif
#ifndef POLISH_ROUNDS
#define POLISH_ROUNDS 1
#endif
#ifndef POLISH_TIGHT
#define POLISH_TIGHT 1.0
#endif

#ifndef BEAM
#define BEAM 1
#endif
#ifndef WIDTH
#define WIDTH 120
#endif
#ifndef BEAM_FREQ
#define BEAM_FREQ 2
#endif
#ifndef BEAM_WEV
#define BEAM_WEV .26
#endif
#ifndef BEAM_WOUT
#define BEAM_WOUT .32
#endif

#ifndef AVOID
#define AVOID 1
#endif
#ifndef AVOID_WEIGHT
#define AVOID_WEIGHT 1.0
#endif
#ifndef BOOST_SEARCH
#define BOOST_SEARCH 1
#endif
#ifndef DEADLINE_MS
#define DEADLINE_MS 52
#endif

#ifndef INTERCEPT
#define INTERCEPT 1
#endif
#ifndef BLOCK_LEVEL
#define BLOCK_LEVEL 1
#endif
#ifndef BLOCK_H
#define BLOCK_H 20
#endif
#ifndef BLOCK_GAP
#define BLOCK_GAP 2.55
#endif

#ifndef ADVERSARY
#define ADVERSARY 1
#endif
#ifndef JOINT
#define JOINT 1
#endif

#ifndef ANCHOR
#define ANCHOR 1
#endif
#ifndef SHARED_PATH
#define SHARED_PATH 1
#endif
#ifndef BLOCK_REFINE
#define BLOCK_REFINE 135
#endif

constexpr int MAXSTEP = 110;
constexpr double DEG = race::PI / 180;
constexpr double FULL = 200;
struct Action { short angle, thrust; };
struct Plan { std::array<Action, MAXSTEP> a{}; double value = -1e20; };
struct Car { V p, v, u; int passed, cooldown; bool boost; };
struct Input { int x, y, vx, vy, angle, next; };
struct Message {
    int a=0,b=0,c=-1,d=-2;
    bool valid() const { return a==57302 && b>=0 && b<16; }
    bool hasPlan() const { return valid() && c>=0 && c<360000 && (d>=-1 && d<=200 || d==650); }
};
struct Decision { race::Order o; Message msg; };
struct SharedPath {
    static constexpr int length=6;
    race::Order command;
    V heading[length];
    int power[length];
};

class Driver {
    int n, total, cars;
    int turn = 0;
    int passed = 0, next = 1, cooldown = 0;
    bool boost = true;
    V lastDir{1,0};
    V cp[16], out[16], rot[360];
    V checkpoints[56];
    double accumulated[56]{};
    Plan previous;
    uint32_t random = 0x6ed9eba1u;

    uint32_t rng() {
        random ^= random << 13;
        random ^= random >> 17;
        random ^= random << 5;
        return random;
    }
    int pick(int m) { return (uint64_t(rng()) * unsigned(m)) >> 32; }

    static V rotated(V u, V r) { return {u.x*r.x-u.y*r.y, u.y*r.x+u.x*r.y}; }

    V direction(const Car& c, Action a, bool first) const {
        if (first) return rot[(a.angle + 360) % 360];
        return rotated(c.u, rot[(a.angle + 360) % 360]);
    }

    void advance(Car& c, Action a, bool first) const {
        c.u = direction(c, a, first);
        int w = a.thrust;
        if (c.cooldown > 0) {
            c.cooldown--;
            w = 0;
        }
        if (w == 650) {
            if (c.boost) c.boost = false;
            else w = 200;
        }
        V speed = c.v + c.u * w;
        V p = c.p + speed;
        p = {std::floor(p.x + .5), std::floor(p.y + .5)};
        c.v = {std::trunc(speed.x * .85), std::trunc(speed.y * .85)};
        V move = p - c.p;
        V rel = checkpoints[c.passed] - c.p;
        double gap = len2(rel) - RAD * RAD;
        if (gap < 0) {
            ++c.passed;
        } else {
            double along = dot(rel, move);
            double len = len2(move);
            if (along > 0 && (along < len ? along*along > gap*len : len - 2*along + gap < 0))
                ++c.passed;
        }
        c.p = p;
    }

    double progress(const Car& c) const {
        V rel = checkpoints[c.passed] - c.p;
        return accumulated[c.passed] - std::sqrt(len2(rel));
    }

    Action follow(const Car& c, bool first, int style) const {
        V rel = checkpoints[c.passed] - c.p;
        double distance = std::sqrt(len2(rel));
        V toward = rel * (1. / std::max(1., distance));
        V exit = out[(c.passed + 1) % n];
        double beta = style == 0 ? 3.7 : (style == 1 ? 2.6 : 4.5);
        V dest = rel + (c.passed + 1 < total ? exit * (style == 1 ? 440 : 250) : V{0,0});
        V desired = unit(dest - c.v * beta);
        double angle = first ? std::atan2(desired.y, desired.x) : std::atan2(cross(c.u,desired), dot(c.u,desired));
        int steering = int(std::round(angle / DEG));
        if (!first) steering = clamp(steering, -18, 18);
        V heading = direction(c, {short(steering),0}, first);
        int power = dot(heading, desired) < .05 ? 0 : 200;
        if (distance > 3500 && dot(toward, heading) > .55) power = 200;
        if (first && boost && distance > 4500) power = 650;
        return {short(steering), short(power)};
    }

    Action towardPoint(const Car& c, V target, bool first, double damping, double braking) const {
        const V rel = target-c.p;
        const V axis = unit(rel);
        const double parallel = dot(axis,c.v);
        V desire = rel - (c.v-axis*parallel)*damping - axis*(parallel*braking);
        if (len2(desire)<1) desire=axis;
        const double angle = first ? std::atan2(desire.y,desire.x)
            : std::atan2(cross(c.u,desire),dot(c.u,desire));
        const int bound = first ? 180 : 18;
        int a = clamp(int(std::round(angle/DEG)), -bound,bound);
        return {short(a),200};
    }

    Action rollout(Car c, bool first, int style) const {
        if (style < 3) return follow(c,first,style);
        const int gate = (c.passed+1)%n;
        const V center = cp[gate];
        const V delta = center-c.p;
        const double dst2 = len2(delta);
        if (c.passed + 1 == total) {
            Action a = towardPoint(c,center,first,3.1,1.8);
            return a;
        }

        const bool late = style==8;
        const bool tight = style==7 || style==9;
        const double inside = (style==3 ? 210. : (style==4 ? 490. : (style==5 ? 345. : (late ? 535. : 405.))));
        const double damp = style==5 ? 4.7 : (style==6 ? 2.8 : 3.7);
        const double anticipate = late ? 3. : (tight ? 6. : 8.);
        V axis = unit(delta);
        V chord = unit(out[gate]-out[(gate+n-1)%n]);
        Action a = towardPoint(c,center+chord*inside,first,damp,style==5 ? 2.6 : 1.6);
        if (first) {
            if (c.boost && dst2 > 4500.*4500.) a.thrust = 650;
            return a;
        }
        if (dst2 > (anticipate*1120+650)*(anticipate*1120+650) ||
            dot(delta,c.v)<0) return a;

        V after = cp[(gate+1)%n] + unit(out[(gate+1)%n]-out[gate])*inside;
        Car shadow = c;
        Action enter = towardPoint(shadow,after,false,damp,1.);
        for (int t = 0; t < int(anticipate); ++t) {
            Action x = t ? towardPoint(shadow,after,false,damp,1.) : enter;
            advance(shadow,x,false);
            if (shadow.passed > c.passed) return enter;
        }
        if (tight && dst2 > 2200.*2200. && dst2 < 5800.*5800.) {
            V side{-axis.y,axis.x};
            double offset = dot(side,chord) * (style==7 ? 670 : -500);
            return towardPoint(c,center+side*offset,first,damp,1.35);
        }
        return a;
    }

    void tail(Plan& p, Car c, int from, int end, int style) const {
        for (int i = 0; i < end && c.passed < total; ++i) {
            bool first = turn == 0 && i == 0;
            if (i >= from) p.a[i] = rollout(c, first, style);
            advance(c, p.a[i], first);
        }
    }

    double finishFraction(V from, V to) const {
        V rel = cp[0] - from, move = to - from;
        double d = len2(rel) - RAD * RAD;
        if (d <= 0) return 0;
        double u = dot(rel, move);
        return d / std::max(1., u + std::sqrt(std::max(0., u*u-len2(move)*d)));
    }

    double evaluate(Car c, const Plan& p, int depth) const {
        double integral = 0, risk = 0;
        for (int i = 0; i < depth; ++i) {
            Car before = c;
            V from = c.p;
            advance(c, p.a[i], turn == 0 && i == 0);
            if (i < FORE && threatCount[i]) risk += exposure(before,c,i);
            if (c.passed == total)
                return 1e7 - 1600 * (i + finishFraction(from,c.p)) + .000005 * integral - .14*risk;
            if ((i & 3) == 3) integral += progress(c);
        }
        V rel = checkpoints[c.passed] - c.p;
        V projected = rel - c.v * MOM - c.u * 310;
        double distance = std::sqrt(len2(rel)), future = std::sqrt(len2(projected));
        double local=accumulated[c.passed] - (.36*distance + .64*future);
        double extrapolated=local;
        if (EVFUT > 0) {
            for (int style : {0,4}) {
                Car q=c;
                double end=0.;
                for (int i=0;i<8 && q.passed<total;++i) {
                    Action a=rollout(q,false,style);
                    advance(q,a,false);
                    if (q.passed==total) end=accumulated[total-1]+380.*(8-i);
                }
                if (q.passed<total) end=potential(q);
                extrapolated=std::max(extrapolated,end-6250.);
            }
        }
        return (1.-EVFUT)*local + EVFUT*extrapolated + INTWEIGHT*integral - risk +
               (BOOST_SEARCH && c.boost ? 460. : 0.);
    }

    Plan search(Car state, int depth, int work) {
        Plan best = previous;
        if (turn != 0) {
            for (int i = 0; i+1 < depth; ++i) best.a[i] = previous.a[i+1];
            tail(best, state, depth-1, depth, 0);
            best.value = evaluate(state,best,depth);
        }
        for (int style = 0; style < 10; ++style) {
            Plan p;
            tail(p,state,0,depth,style);
            p.value = evaluate(state,p,depth);
            if (p.value > best.value) best = p;
        }
        Plan other = best;
        Plan scout = best;
        Plan block = best;
        if (BEAM && !reserveForHunt && !(turn % BEAM_FREQ))
            best = beam(state,best,depth,!turn ? std::min(MAXW,2*WIDTH) : WIDTH);
        other = best;
        scout = best;
        block = best;
        for (int it = 0; it < work; ++it) {
            if ((it & 127) == 0 && expired()) break;
            Plan p = (it % 7 == 2) ? other : (it % 7 == 4 ? scout : (it % 7 == 6 ? block : best));
            int num = 1 + (pick(10) == 0) + (pick(32) == 0);
            for (int j = 0; j < num; ++j) {
                int k = pick(depth);
                if (pick(3) == 0) k = pick(1 + k);
                if (pick(24) == 0) {
                    tail(p,state,k,depth,pick(10));
                    break;
                }
                int mode = pick(100);
                if (BOOST_SEARCH && state.boost && mode < 4 && k < 12 && k >= state.cooldown) {
                    for (int i = 0; i < depth; ++i) if (p.a[i].thrust == 650) p.a[i].thrust = 200;
                    if (pick(5)) p.a[k].thrust = 650;
                    continue;
                }
                if (mode < 37 && !(turn == 0 && k == 0)) {
                    // Perturb the absolute heading on a short interval.
                    int end = std::min(depth, k + 1 + pick(8));
                    int maxDelta = end < depth ? std::min(18-p.a[k].angle,18+p.a[end].angle) : 18-p.a[k].angle;
                    int minDelta = end < depth ? std::max(-18-p.a[k].angle,-18+p.a[end].angle) : -18-p.a[k].angle;
                    int change = clamp(pick(23)-11, minDelta, maxDelta);
                    p.a[k].angle += change;
                    if (end < depth) p.a[end].angle -= change;
                    continue;
                }
                int length = pick(5) == 0 ? 2 + pick(5) : 1;
                int delta = pick(18) == 0 ? 1+pick(36) : 1+pick(8);
                if (pick(2)) delta = -delta;
                int power = pick(4) ? 200 : pick(101);
                int adjustment = pick(2) ? 25 : -25;
                for (int l = k; l < std::min(depth,k+length); ++l) {
                    Action& a = p.a[l];
                    if (mode < 75) {
                        int bound = (turn == 0 && l == 0) ? 180 : 18;
                        a.angle = short(clamp(a.angle+delta, -bound, bound));
                    }
                    if (mode >= 65 && a.thrust != 650) {
                        a.thrust = short(mode >= 85 ? power : clamp(a.thrust + adjustment, 0, 200));
                    }
                }
            }
            p.value = evaluate(state,p,depth);
            if (p.value > best.value) best = p;
            if (it % 100 == 0) other = best;
            else if (p.value > other.value - 16) other = p;
            if (it % 320 == 0) {
                scout = best;
                tail(scout,state,pick(depth/2),depth,pick(10));
                scout.value = evaluate(state,scout,depth);
            } else if (p.value > scout.value && (it % 7 == 4 || pick(20)==0)) scout = p;
            if (it % 180 == 0) block = best;
            else if (p.value > block.value - 45 && it % 7 == 6) block = p;
        }
        return best;
    }

    struct Knot {
        V at;
        double time;
        double radius;
        double weight;
    };

    double entry(V old, V now, V center) const {
        V d = center-old, move=now-old;
        double c=len2(d)-RAD*RAD, b=dot(d,move);
        if (c <= 0) return 0;
        return c/std::max(1.,b+std::sqrt(std::max(0.,b*b-len2(move)*c)));
    }

    int knots(Car state, const Plan& plan, int depth, Knot* gate, double squeeze, int variant) const {
        Car c = state;
        int count = 0;
        double last = -100;
        double bestGap = 1e20;
        int bestTurn = 0;
        for (int i = 0; i < depth && c.passed < total; ++i) {
            auto q = c;
            advance(c,plan.a[i],!turn && !i);
            const double gap = len2(c.p-checkpoints[c.passed]);
            if (q.passed != c.passed) {
                double hit = i + entry(q.p,c.p,checkpoints[q.passed]);
                double tail = variant == 0 ? .44 * (count+1) : (variant == 1 ? 1. : (count == 0 ? .20 : 1.33));
                double target = clamp(hit + .37 - tail*squeeze, std::min(double(depth), std::max(.55, last+1.15)), double(depth));
                gate[count++] = {checkpoints[q.passed],target,c.passed==total ? 573. : 548.,1.};
                last = target;
                bestGap = 1e20;
                bestTurn = i+1;
                if (count == 8) break;
            } else if (gap < bestGap) {
                bestGap = gap;
                bestTurn = i+1;
            }
        }
        if (count < 8 && c.passed < total && bestTurn > last + 1.6) {
            const double time = std::max(last + 1.55, bestTurn - .62*squeeze);
            gate[count] = {checkpoints[c.passed],time, count == 0 ? 540. : 570.,
                           count == 0 || bestGap < 2450.*2450. ? .83 : .22};
            ++count;
        }
        if (count < 9 && c.passed < total && (count == 0 || gate[count-1].time < depth-1)) {
            V tgt = c.p + c.v * .28;
            gate[count++] = {tgt,double(depth),200.,.085};
        }
        return count;
    }

    void clipHeading(double* h, int depth, bool first) const {
        constexpr double limit = 18 * DEG;
        for (int pass = 0; pass < 5; ++pass) {
            if (!first) h[0] = clamp(h[0],-limit,limit);
            int start = pass&1 ? depth-1 : 1;
            int end = pass&1 ? 0 : depth;
            int step = pass&1 ? -1 : 1;
            for (int i = start; i != end; i += step) {
                double d = h[i]-h[i-1];
                double adjustment = .5 * (d - clamp(d,-limit,limit));
                h[i] -= adjustment;
                h[i-1] += adjustment;
            }
        }
        double prev = first ? h[0] : 0;
        for (int i = 0; i < depth; ++i) {
            h[i] = clamp(h[i],prev-limit,prev+limit);
            prev = h[i];
        }
    }

    Plan polish(Car state, Plan best, int depth, int rounds) {
        if (!POLISH) return best;
        const bool first = turn == 0;
        V base = first ? V{1,0} : state.u;
        const int iterations = POLISH_ITER;
        double posWeight[MAXSTEP+1]{};
        double decay = 1;
        for (int i = 1; i <= depth; ++i) {
            posWeight[i] = posWeight[i-1] + decay;
            decay *= .85;
        }

        Plan guide = best;
        for (int round = 0; round < rounds && !expired(); ++round) {
            const double magnitudes[] = {1.15,.55,1.85,.88,2.6, .36};
            const double squeeze = POLISH_TIGHT * magnitudes[round%6];
            Knot gate[10];
            int count = knots(state,guide,depth,gate,squeeze,round%3);
            if (count == 0) break;

            double h[MAXSTEP], throttle[MAXSTEP], scale[MAXSTEP];
            double mH[MAXSTEP]{}, mT[MAXSTEP]{}, vH[MAXSTEP]{}, vT[MAXSTEP]{};
            double h0 = 0;
            for (int i = 0; i < depth; ++i) {
                h0 += guide.a[i].angle * DEG;
                h[i] = h0;
                int thrust = guide.a[i].thrust;
                scale[i] = i < state.cooldown ? 0. : (thrust == 650 ? 650. : 200.);
                throttle[i] = scale[i] == 0 ? 0. : thrust/scale[i];
            }

            V pos[MAXSTEP+1], vel[MAXSTEP+1], dirs[MAXSTEP];
            int dest[10];
            double fraction[10], response[10][MAXSTEP];
            for (int j = 0; j < count; ++j) {
                dest[j] = std::min(depth-1,int(gate[j].time));
                fraction[j] = gate[j].time - dest[j];
                for (int i = 0; i <= dest[j]; ++i) {
                    int d = dest[j]-i;
                    response[j][i] = posWeight[d] + fraction[j]*(posWeight[d+1]-posWeight[d]);
                }
            }

            Plan winner = guide;
            for (int it = 0; it < iterations; ++it) {
                pos[0] = state.p;
                vel[0] = state.v;
                for (int i = 0; i < depth; ++i) {
                    dirs[i] = rotated(base,V{std::cos(h[i]),std::sin(h[i])});
                    V speed = vel[i] + dirs[i]*(throttle[i]*scale[i]);
                    pos[i+1] = pos[i] + speed;
                    vel[i+1] = speed * .85;
                }
                V gradients[MAXSTEP]{};
                for (int j = 0; j < count; ++j) {
                    int k = dest[j];
                    V delta = pos[k] + (pos[k+1]-pos[k])*fraction[j] - gate[j].at;
                    double d = std::sqrt(len2(delta));
                    if (d <= gate[j].radius) continue;
                    V grad = delta * ((d-gate[j].radius)*gate[j].weight/d);
                    for (int i = 0; i <= k; ++i) gradients[i] = gradients[i] + grad*response[j][i];
                }
                double rate = it < iterations/2 ? .042 : .020;
                for (int i = 0; i < depth; ++i) {
                    double a = cross(dirs[i],gradients[i]) * (throttle[i]*scale[i]);
                    double b = dot(dirs[i],gradients[i])*scale[i] - 2000.;
                    mH[i] = .64*mH[i] + .36*a;
                    mT[i] = .64*mT[i] + .36*b;
                    vH[i] = .94*vH[i] + .06*a*a;
                    vT[i] = .94*vT[i] + .06*b*b;
                    h[i] -= rate * mH[i]/(std::sqrt(vH[i])+1750.);
                    if (scale[i] == 200) {
                        throttle[i] = clamp(throttle[i]-.78*rate*mT[i]/(std::sqrt(vT[i])+2500.),0.,1.);
                    }
                }
                clipHeading(h,depth,first);
                if (it%4 == 0 || it+1 == iterations) {
                    Plan trial = guide;
                    int angle = 0;
                    for (int i = 0; i < depth; ++i) {
                        int target = int(std::round(h[i]/DEG));
                        int steering = target-angle;
                        if (i || !first) steering = clamp(steering,-18,18);
                        trial.a[i].angle = short(steering);
                        if (scale[i] == 200) trial.a[i].thrust = short(std::round(200 * throttle[i]));
                        angle += steering;
                    }
                    trial.value = evaluate(state,trial,depth);
                    if (trial.value > winner.value) winner = trial;
                    if (trial.value > best.value) best = trial;
                }
            }
            guide = (round%3 == 1 && best.value-winner.value < 180.) ? winner : best;
        }
        return best;
    }

    static constexpr int ETA_H = 32, ETA_A = 48, MAXW = 192;
    static constexpr int CAP = MAXW*20;
    double coeff[ETA_H+1]{};
    double reach[ETA_H+1][ETA_A+1]{};
    double route[56]{};

    void initBeam() {
        double damping = 1.;
        for (int t = 1; t <= ETA_H; ++t) {
            coeff[t] = coeff[t-1] + damping;
            damping *= .85;
        }
        for (int t = 1; t <= ETA_H; ++t) for (int a = 0; a <= ETA_A; ++a) {
            const double delta = std::acos(2. * a / ETA_A - 1.);
            for (int j = 0; j < t; ++j) {
                double best = std::max(0.,std::cos(std::max(0.,delta-(j+1)*18*DEG)));
                reach[t][a] += 200.*coeff[t-j]*best;
            }
        }
        for (int i = 1; i <= total; ++i) {
            const int j = i % n;
            double turnSize = std::acos(clamp(dot(out[(j+n-1)%n],out[j]),-1.,1.));
            double leg = std::sqrt(len2(checkpoints[i]-checkpoints[i-1]));
            route[i] = route[i-1] + std::max(2.,leg/1270. + .70 + .91*turnSize + .36*turnSize*turnSize);
        }
    }

    double eta(const Car& c, V rel) const {
        double d = len2(rel);
        if (d <= 570.*570.) return 0.;
        int lo=0, hi=std::min(ETA_H,3+int(std::sqrt(d)/720.));
        double fLo=std::sqrt(d)-570., fHi=0;
        auto gap = [&](int t) {
            V need = rel - c.v*coeff[t];
            double dist=std::sqrt(len2(need));
            int a = clamp(int((dot(need,c.u)/std::max(1.,dist)+1.)*(ETA_A*.5)+.5),0,ETA_A);
            return dist-570.-reach[t][a];
        };
        fHi=gap(hi);
        if (fHi > 0) {
            lo=hi;
            fLo=fHi;
            hi=ETA_H;
            fHi=gap(hi);
            if (fHi>0) return hi + fHi/1330.;
        }
        while (hi-lo>1) {
            int mid=(hi+lo)/2;
            double f=gap(mid);
            if (f>0) {
                lo=mid;
                fLo=f;
            } else {
                hi=mid;
                fHi=f;
            }
        }
        return lo + fLo/std::max(1.,fLo-fHi);
    }

    double beamValue(const Car& c, int step) const {
        if (c.passed == total) return 1000 - step;
        V rel = checkpoints[c.passed]-c.p;
        double t = eta(c,rel);
        double v = route[c.passed] - t;
        if (c.passed+1<total && t < 7) {
            const V leg = out[(c.passed+1)%n];
            double w=(7.-t)/7.;
            const V gate = checkpoints[c.passed+1]-c.p;
            double e = eta(c,gate);
            const double ideal = route[c.passed+1] - route[c.passed];
            v += BEAM_WOUT*w*clamp(t+ideal-e,-6.,6.);
            v += .50*w*dot(c.u,leg);
        }
        v += BEAM_WEV*clamp(dot(c.u,unit(rel)), -1.,1.);
        return v + (BOOST_SEARCH && c.boost ? .30 : 0.);
    }

    struct BeamNode {
        Car car;
        float value, past;
        unsigned short parent;
        Action act;
        uint64_t bucket;
    };

    static uint64_t mix64(uint64_t x) {
        x ^= x >> 30;
        x *= UINT64_C(0xbf58476d1ce4e5b9);
        x ^= x >> 27;
        x *= UINT64_C(0x94d049bb133111eb);
        return x^(x>>31);
    }

    uint64_t bucket(const Car& c, int heading, int level) const {
        int unitP = int((level < 3 ? 110 : 155)*CELL);
        int unitV = int((level < 3 ? 58 : 85)*CELL);
        uint64_t x = uint64_t(int(c.p.x/unitP) & 4095);
        x = (x<<12) | uint64_t(int(c.p.y/unitP) & 4095);
        x = (x<<8) | uint64_t(int(c.v.x/unitV) & 255);
        x = (x<<8) | uint64_t(int(c.v.y/unitV) & 255);
        x = (x<<7) | unsigned(((heading % 360 + 360)%360)/8);
        return ((x<<6) | unsigned(c.passed)) + 1;
    }

    Plan beam(Car state, Plan best, int depth, int width) {
        constexpr int HT = 8192;
        static BeamNode table[MAXSTEP+1][MAXW], entries[CAP];
        static unsigned short heap[CAP];
        static uint64_t seen[HT];
        static short headings[MAXSTEP+1][MAXW];
        int size = 1;
        int level = 0;
        table[0][0] = {state,0,0,0,{0,0},0};
        headings[0][0] = 180 + int(std::atan2(state.u.y,state.u.x)/DEG);
        while (level<depth) {
            int eSize=0;
            bool first = !turn && !level;
            for (int p = 0; p < size; ++p) {
                const BeamNode& parent=table[level][p];
                auto add = [&](Action action) {
                    Car c=parent.car;
                    if (c.passed < total) advance(c,action,first);
                    const int head = first ? 180+action.angle : headings[level][p]+action.angle;
                    uint64_t key=bucket(c,head,level);
                    double val = beamValue(c,level+1);
                    double past=parent.past + .032*val;
                    if (level < FORE && threatCount[level]) past -= exposure(parent.car,c,level)/1100.;
                    if (BOOST_SEARCH && !c.boost && parent.car.boost) past -= .39;
                    entries[eSize] = {c,float(val+past),float(past),static_cast<unsigned short>(p),action,key};
                    heap[eSize]=eSize;
                    ++eSize;
                };
                if (parent.car.passed == total) {
                    add({0,200});
                    continue;
                }
                if (first) {
                    Action a=rollout(parent.car,true,4);
                    for (int delta : {-22,-15,-9,-4,0,4,9,15,22}) {
                        add({short(a.angle+delta), a.thrust});
                        if (BOOST_SEARCH && a.thrust==650) add({short(a.angle+delta),200});
                    }
                    continue;
                }
                for (int a : {-18,-12,-6,0,6,12,18}) add({short(a),200});
                if (!parent.car.cooldown) {
                    if (BOOST_SEARCH && parent.car.boost && level<20 &&
                        len2(checkpoints[parent.car.passed]-parent.car.p)>2000.*2000.) {
                        add({-15,650}); add({0,650}); add({15,650});
                    }
                    for (int a : {-18,-9,0,9,18}) add({short(a),0});
                    if (!(level%3)) {
                        add({-18,110}); add({0,110}); add({18,110});
                    }
                }
            }
            auto compare = [&](int a, int b) { return entries[a].value<entries[b].value; };
            std::make_heap(heap,heap+eSize,compare);
            std::fill(seen,seen+HT,0);
            int kept=0;
            while (eSize && kept < width) {
                std::pop_heap(heap,heap+eSize,compare);
                const BeamNode& item=entries[heap[--eSize]];
                int slot=int(mix64(item.bucket)&(HT-1));
                while (seen[slot] && seen[slot]!=item.bucket) slot = (slot+1)&(HT-1);
                if (seen[slot]) continue;
                seen[slot]=item.bucket;
                table[level+1][kept]=item;
                headings[level+1][kept]=first ? 180+item.act.angle : headings[level][item.parent]+item.act.angle;
                ++kept;
            }
            size=kept;
            ++level;
            if (expired()) break;
        }
        for (int k=0;k<size && k<42;++k) {
            Plan candidate=best;
            int index=k;
            for (int t=level;t>0;--t) {
                candidate.a[t-1]=table[t][index].act;
                index=table[t][index].parent;
            }
            if (level<depth) tail(candidate,state,level,depth,4);
            candidate.value=evaluate(state,candidate,depth);
            if (candidate.value>best.value) best=candidate;
        }
        return best;
    }

    struct Rival {
        Input prev{};
        int progress = 0;
        int coast = 0;
        bool used = false;
        double steer = 0;
        double power = 175;
    };
    Rival rival[8];
    Message mateMessage;
    bool fixedMate=false;
    race::Order mateOrder{};
    const SharedPath* jointPlan=nullptr;
    int carID=0;
    int teamQuiet=0;
    bool intercepting=false;
    bool reserveForHunt=false;

    void observe(const Input* in) {
        for (int i = 1; i < cars; ++i) {
            Rival& e = rival[i];
            const Input& q = in[i];
            if (q.next >= 0 && turn) {
                e.progress += (q.next - e.prev.next + n) % n;
                e.steer = clamp(double((q.angle - e.prev.angle + 540) % 360 - 180), -18., 18.);
                const V a = V{q.vx / .85-e.prev.vx, q.vy / .85-e.prev.vy};
                double front = dot(a,rot[q.angle]);
                if (std::abs(cross(a,rot[q.angle])) < 10 && front > -5 && front < 660) {
                    if (front > 400) e.used = true;
                    e.coast = front < 9 ? e.coast + 1 : 0;
                    e.power = clamp(front,0.,200.);
                } else {
                    e.coast = 0;
                    e.power = .5 * e.power + 90;
                }
            }
            e.prev = q;
        }
    }

    race::Order order(V p, V dir, int power) const {
        return {int(std::round(p.x + dir.x * 1000000)),
                int(std::round(p.y + dir.y * 1000000)), power};
    }

    int steerTo(V from, V want, bool first) const {
        double a = first ? std::atan2(want.y,want.x) : std::atan2(cross(from,want),dot(from,want));
        return clamp(int(std::round(a / DEG)), first ? -180 : -18, first ? 180 : 18);
    }

    race::Order opponentOrder(const race::Pod& q, int i, int t, int scenario) const {
        const Rival& e = rival[i];
        if (i == 1 && !t && fixedMate) return mateOrder;
        if (i == 1 && jointPlan && t<SharedPath::length && (scenario==0 || scenario==1))
            return order(q.p,jointPlan->heading[t],jointPlan->power[t]);
        if (i == 1 && !t && mateMessage.hasPlan() && scenario != 3) {
            const double a = mateMessage.c * (DEG/1000.);
            return order(q.p, {std::cos(a),std::sin(a)}, mateMessage.d);
        }
        V aim = cp[(q.passed+1)%n] - q.p;
        V nav = aim + out[(q.passed+1)%n] * 250 - q.v * 3.1;
        double trend = e.steer;
        int power = 200;
        if (t == 0 && turn > 1) {
            power = int(clamp(0.70 * e.power + 55,0.,200.));
            if (e.coast >= 2) power = 22;
        }
        V want = nav;
        if (scenario == 0 && t <= 1 && turn > 1)
            want = rotated(q.u,rot[(360 + int(std::round(trend)))%360]);
        if (scenario == 2 && t <= 1) {
            want = aim - q.v * 1.6;
            power = 200;
        }
        if (scenario == 3 && t == 0) {
            want = turn ? rotated(q.u,rot[(360 + int(std::round(-.6 * trend)))%360]) : aim;
            power = std::max(0,power-120);
        }
        if (!turn && !t) {
            want = aim;
            if (scenario == 0 || scenario == 3) power = 650;
        }
        if (turn == 1 && !t && scenario == 2 && !e.used) power = 650;
        if (len2(want) < 1) want = q.u;
        return order(q.p,unit(want),power);
    }

    double potential(const Car& c) const {
        if (c.passed >= total) return accumulated[total-1] + 1000;
        V d = checkpoints[c.passed] - c.p;
        return accumulated[c.passed] - .40*std::sqrt(len2(d)) -
            .60*std::sqrt(len2(d-c.v*1.9-c.u*300));
    }

    struct Line {
        V heading[13];
        int thrust[13];
    };

    double recover(Car c, const Line& guide, int from, bool opponent) const {
        constexpr int end = 10;
        double best = -1e30;
        for (int policy = 0; policy < (opponent ? 2 : 4); ++policy) {
            Car q = c;
            double sum = 0;
            if (q.passed >= total) return potential(q) + 1200;
            for (int t = from; t < end; ++t) {
                Action a;
                if (opponent || policy > 0) a = follow(q,false,opponent ? policy : policy-1);
                else a = {short(steerTo(q.u,guide.heading[t],false)),short(guide.thrust[t])};
                advance(q,a,false);
                if (q.passed >= total) {
                    sum += potential(q) + 120. * (end-t);
                    break;
                }
                if (t >= end-4) sum += .10*potential(q);
            }
            double v = potential(q)*.60 + sum;
            if (v > best) best = v;
        }
        return best;
    }

    Car fromPod(const race::Pod& q) const {
        return {q.p,q.v,q.u,q.passed,q.cooldown,q.boost!=0};
    }

    static int wrapAngle(int a) {
        return (a+540)%360-180;
    }

    Action traffic(Car me, const Input* in, const Plan& plan) const {
        Action normal = plan.a[0];
        if (turn && Clock::now() >= deadline + std::chrono::milliseconds(9)) return normal;
        bool first = turn == 0;
        if (first) normal.angle=short(wrapAngle(normal.angle));
        if (!CONTACT || cars == 1) return normal;
        bool near = false;
        for (int i = 1; i < cars; ++i) {
            if (in[i].next < 0) continue;
            const V diff = V{double(in[i].x),double(in[i].y)} - me.p;
            const V vel = V{double(in[i].vx),double(in[i].vy)} - me.v;
            if (len2(diff) < 3400.*3400. &&
                (len2(diff) < 1350.*1350. || race::Race::hit(diff, vel*.82, 3.) < 2. ||
                 len2(diff+vel*2) < 1650.*1650. || len2(diff+vel) < 1450.*1450.)) near = true;
        }
        if (!near) return normal;

        Line guide{};
        Car ref = me;
        for (int i = 0; i < 13; ++i) {
            guide.heading[i] = direction(ref,plan.a[i],first && i==0);
            guide.thrust[i] = plan.a[i].thrust;
            if (ref.passed < total) advance(ref,plan.a[i],first && i==0);
        }

        race::Race start;
        start.n = n;
        start.need = total;
        start.pods = cars;
        start.teams = 2;
        start.cap = 24;
        start.turn = turn;
        for (int j = 0; j < n; ++j) start.cp[j] = cp[j];
        for (int i = 0; i < cars; ++i) {
            auto& q = start.q[i];
            start.teamOf[i] = i/2;
            q.p = V{double(in[i].x),double(in[i].y)};
            q.v = V{double(in[i].vx),double(in[i].vy)};
            q.u = i == 0 ? me.u : (in[i].angle >= 0 ? rot[in[i].angle%360] : unit(cp[1]-q.p));
            q.state = in[i].next < 0 ? race::RETIRED : race::RUNNING;
            q.passed = i == 0 ? me.passed : std::min(total-1,rival[i].progress);
            q.boost = i == 0 ? me.boost : (i==1 && mateMessage.valid() ? (mateMessage.b&4)!=0 : !rival[i].used);
            q.cooldown = i == 0 ? me.cooldown : (i==1 && mateMessage.valid() ? mateMessage.b&3 : 0);
        }

        constexpr int scenarios = ADVERSARY ? 5 : 4;
        constexpr int count = CONTACT_DEPTH;
        race::Race unopposed[scenarios];
        race::Order enemy[scenarios][count][8]{};
        double oppValue[scenarios][8]{};
        for (int s = 0; s < scenarios; ++s) {
            auto r = start;
            r.q[0].state = race::RETIRED;
            for (int t = 0; t < count; ++t) {
                for (int i = 1; i < cars; ++i)
                    if (!r.q[i].state) enemy[s][t][i] = opponentOrder(r.q[i],i,t,s);
                r.step(enemy[s][t]);
            }
            unopposed[s] = r;
            for (int i = 1; i < cars; ++i)
                if (!r.q[i].state && len2(r.q[i].p-me.p) < 6200.*6200.)
                    oppValue[s][i] = recover(fromPod(r.q[i]),guide,count,true);
        }

        Action best = normal;
        double bestValue = -1e30;
        auto assess = [&](Action act, bool baseline, bool& contact) {
            double values[scenarios]{};
            bool collision = false;
            for (int s = 0; s < scenarios; ++s) {
                auto r = start;
                race::Order commands[8]{};
                for (int t = 0; t < count; ++t) {
                    auto& q = r.q[0];
                    if (q.passed >= total) break;
                    for (int i = 1; i < cars; ++i)
                        if (!r.q[i].state) commands[i] = t == 0 ? enemy[s][t][i] : opponentOrder(r.q[i],i,t,s);
                    const V dir = t ? guide.heading[t] : direction(me,act,first);
                    commands[0] = order(q.p,dir,t ? guide.thrust[t] : act.thrust);
                    if (s==4 && !t && turn) {
                        V move=q.v;
                        if (!me.cooldown && act.thrust>0) move=move+direction(me,act,first)*act.thrust;
                        for (int i=2;i<4;++i) {
                            auto& foe=r.q[i];
                            if (foe.state || rival[i].coast>=2 || len2(foe.p-q.p)>2280.*2280.) continue;
                            V wish=unit(V{double(commands[i].x),double(commands[i].y)}-foe.p);
                            int steer=steerTo(foe.u,wish,false);
                            V h=rotated(foe.u,rot[(360+steer)%360]);
                            V v=foe.v+h*commands[i].power-move;
                            if (len2(v)>490.*490. && race::Race::hit(foe.p-q.p,v,1.)<1.)
                                commands[i].power=race::SHIELD;
                        }
                    }
                    r.step(commands);
                }
                Car result = fromPod(r.q[0]);
                double value = recover(result,guide,count,false);
                if (intercepting)
                    value=.16*value-(anchoring?.47:.22)*std::sqrt(len2(result.p-blockTarget));
                const double ours=std::min(r.q[0].done,r.q[1].done);
                const double theirs=std::min(r.q[2].done,r.q[3].done);
                if (ours<1e8 || theirs<1e8)
                    value += ours<theirs ? 25000 - 460*(ours-turn) : -25000 + 460*(theirs-turn);
                for (int i = 1; i < cars; ++i) {
                    const auto& no = unopposed[s].q[i];
                    const auto& yes = r.q[i];
                    if (no.state || !oppValue[s][i]) continue;
                    if (len2(no.p-yes.p) + len2(no.v-yes.v) < 2 && no.passed == yes.passed) continue;
                    collision = true;
                    double diff = oppValue[s][i]-recover(fromPod(yes),guide,count,true);
                    double weight;
                    if (i==1) {
                        double lead=potential(fromPod(start.q[1]))-potential(me);
                        weight=-clamp(.65+lead/8200.,.32,1.35);
                    } else {
                        const double bestOpp=std::max(potential(fromPod(start.q[2])),potential(fromPod(start.q[3])));
                        const double gap=bestOpp-potential(fromPod(start.q[i]));
                        weight=HOSTILE*clamp(1.-gap/17000.,.20,1.);
                        if (intercepting) weight *= i==attacked ? 2.7 : .85;
                    }
                    value += weight*clamp(diff,-2500.,5500.);
                }
                values[s] = value;
            }
            double value = .33*values[0] + .28*values[1] + .24*values[2] + .15*values[3];
            if (ADVERSARY) value=.88*value+.12*values[4];
            value += (intercepting ? .17 : .25) * (*std::min_element(values,values+scenarios)-value);
            value -= std::abs(first ? wrapAngle(act.angle-normal.angle) : act.angle-normal.angle) * (first ? 12. : 4.);
            value -= std::abs(act.thrust-normal.thrust) * (intercepting ? .10 : .20);
            if (act.thrust < 0) value -= collision ? 240 : 1050;
            if (act.thrust==650 && normal.thrust!=650) value-=520.;
            contact=collision;
            if (baseline) value += 65;
            return value;
        };
        int baselineAngles[] = {normal.angle, normal.angle-8, normal.angle+8, normal.angle-17, normal.angle+17, 0, -18, 18};
        const int angles = first ? 5 : 8;
        const int powers[] = {normal.thrust,200,110,0,-1,650};
        for (int a = 0; a < angles; ++a) for (int k = 0; k < (me.boost && !me.cooldown ? 6 : 5); ++k) {
            if (first && k >= 2) continue;
            Action act{short(first ? wrapAngle(baselineAngles[a]) : clamp(baselineAngles[a],-18,18)),short(powers[k])};
            if (k && (act.thrust == normal.thrust || (me.cooldown && k < 4))) continue;
            bool collision=false;
            double value=assess(act,!a && !k,collision);
            if (!a && !k && !collision && !first && normal.thrust!=650) return normal;
            if (value>bestValue) {
                best=act;
                bestValue=value;
            }
        }
        if (TIGHT_CONTACT && !first && !expired() && !me.cooldown) {
            Action seed=best;
            for (int i : {-5,-2,2,5,0,0}) {
                Action a=seed;
                a.angle=short(clamp(a.angle+i,-18,18));
                if (!i) {
                    if (seed.thrust<0 || seed.thrust>200) continue;
                    a.thrust=short(seed.thrust>130 ? 155 : 65);
                }
                bool collision=false;
                double value=assess(a,false,collision);
                if (value>bestValue) {
                    bestValue=value;
                    best=a;
                }
            }
        }
        return best;
    }

    static constexpr int BH=BLOCK_H;
    struct Trace {
        V p[BH+1];
        V goal[BH];
        V u[BH+1];
        int passed[BH+1];
    };
    V blockTarget{};
    bool anchoring=false;
    int attacked=2;

    Car carAt(const Input& in, int i) const {
        V p{double(in.x),double(in.y)};
        V v{double(in.vx),double(in.vy)};
        V u=in.angle>=0 ? rot[in.angle%360] : unit(cp[1]-p);
        const bool haveBoost=i==1 && mateMessage.valid() ? (mateMessage.b&4)!=0 : !rival[i].used;
        const int cd=i==1 && mateMessage.valid() ? mateMessage.b&3 : 0;
        return {p,v,u,std::min(total-1,rival[i].progress),cd,haveBoost};
    }

    double raceProgress(const Car& c) const {
        if (c.passed>=total) return 1e3;
        V rel=checkpoints[c.passed]-c.p;
        return route[c.passed]-eta(c,rel);
    }

    Trace traceRace(Car c, int index, int mode) const {
        Trace path{};
        for (int t=0;t<=BH;++t) {
            path.p[t]=c.p;
            path.u[t]=c.u;
            path.passed[t]=c.passed;
            if (t==BH) break;
            int id=std::min(total-1,c.passed);
            path.goal[t]=checkpoints[id];
            if (c.passed>=total) continue;
            Action a=rollout(c,false,mode==0?4:(mode==1?0:8));
            if (t && index==1 && jointPlan && t<SharedPath::length && mode!=2) {
                a={short(steerTo(c.u,jointPlan->heading[t],false)),short(jointPlan->power[t])};
            } else if (t==0 && index==1 && fixedMate) {
                V want{double(mateOrder.x),double(mateOrder.y)};
                a={short(steerTo(c.u,want-c.p,false)),short(mateOrder.power)};
            } else if (t==0 && index==1 && mateMessage.hasPlan() && mode!=2) {
                const double ang=mateMessage.c*(DEG/1000.);
                a={short(steerTo(c.u,{std::cos(ang),std::sin(ang)},false)),short(mateMessage.d)};
            } else if (t<2 && mode==1) {
                a.angle=short(clamp(int(std::lround(rival[index].steer)),-18,18));
                a.thrust=short(clamp(int(.66*rival[index].power+62),0,200));
            }
            if (a.thrust<0) {
                a.thrust=0;
                c.cooldown=4;
            }
            advance(c,a,false);
        }
        return path;
    }

    Action stalk(const Car& c, V at, int style) const {
        V rel=at-c.p;
        double damping=style==0 ? 1.7 : (style==1 ? 3.4 : (style==2 ? 5.2 : 2.45));
        V desired=rel-c.v*damping;
        if (len2(desired)<1) desired=rel;
        const int a=steerTo(c.u,desired,false);
        const V u=direction(c,{short(a),0},false);
        double force=dot(desired,u);
        int power=clamp(int(force*(style==0 ? .65 : .26)),0,200);
        if (style==3 && c.boost && power>=190 && len2(rel)>4400.*4400. &&
            dot(unit(rel),u)>.96) power=650;
        return {short(a),short(power)};
    }

    double angleOfHit(V approach, V r, V opponentVelocity, V into) const {
        V outward=unit(r);
        double closing=-dot(approach,outward);
        double along=dot(outward,into);
        double crossLane=std::abs(cross(outward,into));
        // A side blow near a gate and a head-on hit can both cost multiple turns.
        return clamp((closing+120)/870.,0.,2.15) *
            clamp(.72-.54*along+.30*crossLane,.20,1.40) +
            .14*clamp(len2(opponentVelocity)/1.2e6,0.,1.4);
    }

    double blockValue(const Trace& ally, const Trace* enemy, const V* ours, int horizon) const {
        double scores[3]{};
        double friendlyRisk=0.;
        for (int t=0;t<horizon;++t) {
            V mv=ours[t+1]-ours[t];
            V d=ally.p[t]-ours[t];
            V v=(ally.p[t+1]-ally.p[t])-mv;
            double dt=clamp(-dot(d,v)/std::max(1.,len2(v)),0.,1.);
            double gap=len2(d+v*dt);
            if (gap<1100.*1100. && dot(d,v)<0)
                friendlyRisk=std::max(friendlyRisk,(1-gap/(1100.*1100.))/(1.+.22*t));
            for (int mode=0;mode<3;++mode) {
                const Trace& path=enemy[mode];
                d=path.p[t]-ours[t];
                V ev=path.p[t+1]-path.p[t];
                v=ev-mv;
                dt=clamp(-dot(d,v)/std::max(1.,len2(v)),0.,1.);
                V close=d+v*dt;
                gap=len2(close);
                if (gap>1450.*1450.) continue;
                double hit=race::Race::hit(d,v,1.);
                V sep = hit<1. ? d+v*hit : close;
                if (len2(sep)<1e-4) sep=d;
                V routeDir=unit(path.goal[t]-path.p[t]);
                double quality=angleOfHit(v,sep,ev,routeDir);
                double range = hit<1. ? 1.0 : .60*(1-gap/(1450.*1450.));
                double active = path.passed[t]<total ? 1. : .05;
                double score=range*active*(.32+.92*quality)/(1.+.072*t+.0028*t*t);
                scores[mode]=std::max(scores[mode],score);
            }
        }
        return .52*scores[0]+.29*scores[1]+.19*scores[2]-.82*friendlyRisk;
    }

    Plan hunt(Car me,const Input* in,Plan racePlan) {
        const bool was=intercepting;
        intercepting=false;
        anchoring=false;
        if (!INTERCEPT || turn<5 || teamQuiet>=62 || turn>=480 || expired() || (mateMessage.valid() && (mateMessage.b&8))) return racePlan;
        if (!SOLO_MODE && carID!=0) return racePlan;
        Car ally=carAt(in[1],1);
        double mine=raceProgress(me), friendScore=raceProgress(ally);
        double gap=friendScore-mine;
        if (gap<(was ? BLOCK_GAP-1.15 : BLOCK_GAP) ||
            (ally.passed+1<total && len2(ally.v)<215.*215. && gap<7.) ||
            (total-me.passed<2 && gap<6.)) return racePlan;

        Car foe[2]={carAt(in[2],2),carAt(in[3],3)};
        double their[2]={raceProgress(foe[0]),raceProgress(foe[1])};
        int bestEnemy=their[1]>their[0] ? 1 : 0;
        const Trace allyPlan=traceRace(ally,1,0);
        V racing[BH+1]{};
        {
            auto c=me;
            racing[0]=c.p;
            for (int t=0;t<BH;++t) {
                if (c.passed<total) advance(c,racePlan.a[t],false);
                racing[t+1]=c.p;
            }
        }
        Plan best=racePlan;
        double bestValue=-1e30;
        double threshold=was ? .21 : (gap>8 ? .36 : .47);
        double winning=friendScore-std::max(their[0],their[1]);
        if (winning>6.) threshold+=.13;
        if (winning<-7. && gap>5.) threshold-=.06;
        int chose=bestEnemy+2;
        V aim{};
        bool bestAnchor=false;
        for (int i=0;i<2;++i) {
            if (expired()) break;
            if (i!=bestEnemy && their[bestEnemy]-their[i]>4.8) continue;
            Trace enemy[3]={traceRace(foe[i],i+2,0),traceRace(foe[i],i+2,1),traceRace(foe[i],i+2,2)};
            double direct=blockValue(allyPlan,enemy,racing,BH);
            double handicap = .040 * (their[bestEnemy]-their[i]);
            for (int at=2;at<=BH;at+=(at<=8?1:2)) {
                if (expired()) break;
                if (enemy[0].passed[at]>=total) break;
                V v=unit(enemy[0].p[at]-enemy[0].p[at-1]);
                V side{-v.y,v.x};
                const V gate=enemy[0].goal[std::max(0,at-1)];
                const bool gateSoon=at>=3 && len2(gate-enemy[0].p[at])<1900.*1900.;
                for (int lane : {-520,0,520,1700}) for (int mode=0;mode<3+(me.boost?1:0);++mode) {
                    bool gatePlan=lane==1700;
                    if (gatePlan && (!ANCHOR || !gateSoon || mode==3)) continue;
                    V point=gatePlan ? gate-v*(mode==0?250.:75.) : enemy[0].p[at]+side*lane-v*(mode==2?260.:90.);
                    if (len2(point-me.p)>std::pow(1500.+at*1410.,2)) continue;
                    Car c=me;
                    Plan proposed=racePlan;
                    V ours[BH+1]{};
                    ours[0]=c.p;
                    for (int t=0;t<BH;++t) {
                        Action a=stalk(c,point,mode);
                        proposed.a[t]=a;
                        if (c.passed<total) advance(c,a,false);
                        ours[t+1]=c.p;
                    }
                    double candidate=blockValue(allyPlan,enemy,ours,BH) - handicap;
                    if (gatePlan) {
                        double zone=-1e20;
                        double teammate=std::min(len2(allyPlan.p[at]-gate),len2(allyPlan.p[at-2]-gate));
                        for (int q=std::max(2,at-4);q<std::min(BH,at+2);++q) {
                            double cover=clamp(1.-len2(ours[q]-gate)/(1000.*1000.),0.,1.);
                            double station=clamp(1.-len2(ours[q+1]-ours[q])/(850.*850.),0.,1.);
                            zone=std::max(zone,cover*(.45+.55*station));
                        }
                        double permission=clamp((std::sqrt(teammate)-850.)/3100.,0.,1.);
                        candidate+=std::max(0.,zone)*(.08+.27*permission);
                        candidate-=.13*(1.-permission);
                    }
                    const double divergence=len2(ours[5]-racing[5]);
                    candidate-=std::min(.20,divergence/(4000.*4000.)*.16)*(gap>7.?.60:1.);
                    if (was && i+2==attacked)
                        candidate+=.036*std::max(0.,1.-std::sqrt(len2(point-blockTarget))/3750.);
                    double merit=candidate-std::max(threshold,direct+.10);
                    if (merit>bestValue) {
                        bestValue=merit;
                        best=proposed;
                        aim=point;
                        chose=i+2;
                        bestAnchor=gatePlan;
                    }
                }
            }
        }
        if (bestValue<=0.) return racePlan;
        if (BLOCK_REFINE && !bestAnchor && !expired()) {
            Trace enemy[3]={traceRace(foe[chose-2],chose,0),traceRace(foe[chose-2],chose,1),traceRace(foe[chose-2],chose,2)};
            auto score=[&](const Plan& trial) {
                Car c=me;
                V path[BH+1]{};
                path[0]=c.p;
                for (int t=0;t<BH;++t) {
                    if (c.passed<total) advance(c,trial.a[t],false);
                    path[t+1]=c.p;
                }
                double cost=std::min(.20,len2(path[5]-racing[5])/(4000.*4000.)*.16)*(gap>7.?.60:1.);
                return blockValue(allyPlan,enemy,path,BH)-cost;
            };
            double value=score(best);
            for (int k=0;k<BLOCK_REFINE && ((k&15) || !expired());++k) {
                Plan p=best;
                int index=pick(std::min(BH-2,11));
                p.a[index].angle=short(clamp(p.a[index].angle+pick(31)-15,-18,18));
                if (pick(4)==0 && p.a[index].thrust!=650)
                    p.a[index].thrust=short(pick(4)?200:0);
                double v=score(p);
                if (v>value) {
                    value=v;
                    best=p;
                }
            }
        }
        intercepting=true;
        attacked=chose;
        blockTarget=aim;
        anchoring=bestAnchor;
        return best;
    }

    using Clock = std::chrono::steady_clock;
    Clock::time_point deadline;
    bool expired() const { return Clock::now() >= deadline; }

    static constexpr int FORE=5, WORLD=3;
    struct Threat {
        V from, to;
        double weight;
    };
    Threat field[FORE][MAXSTEP]{};
    int threatCount[FORE]{};

    void forecast(Car me, const Input* in) {
        std::fill(threatCount,threatCount+FORE,0);
        if (!AVOID || cars==1) return;
        bool visible[8]{};
        int near = 0;
        for (int i=1;i<cars;++i) {
            if (in[i].next<0) continue;
            V p{double(in[i].x),double(in[i].y)};
            V v{double(in[i].vx),double(in[i].vy)};
            V rel=p-me.p, rv=v-me.v;
            const double t = clamp(-dot(rel,rv)/std::max(1.,len2(rv)),0.,4.);
            if (len2(rel+rv*t) < 2900.*2900. && len2(rel) < 7650.*7650.) {
                visible[i]=true;
                ++near;
            }
        }
        if (!near) return;
        race::Race start;
        start.n=n;
        start.need=total;
        start.pods=cars;
        start.teams=2;
        start.turn=turn;
        start.cap=24;
        for (int j=0;j<n;++j) start.cp[j]=cp[j];
        for (int i=0;i<cars;++i) {
            start.teamOf[i]=i/2;
            auto& q=start.q[i];
            q.p={double(in[i].x),double(in[i].y)};
            q.v={double(in[i].vx),double(in[i].vy)};
            q.u=in[i].angle>=0?rot[in[i].angle]:unit(cp[1]-q.p);
            q.passed=std::min(total-1,rival[i].progress);
            q.cooldown=(i==1 && mateMessage.valid() ? mateMessage.b&3 : 0);
            q.boost=(i==1 && mateMessage.valid() ? (mateMessage.b&4)!=0 : !rival[i].used);
            q.state=visible[i]?race::RUNNING:race::RETIRED;
        }
        for (int s=0;s<WORLD;++s) {
            auto simulation=start;
            double w=(s==0?.41:(s==1?.34:.25));
            for (int t=0;t<FORE;++t) {
                race::Order orders[8]{};
                V before[8]{};
                for (int i=1;i<cars;++i) if (visible[i]) {
                    auto& q=simulation.q[i];
                    before[i]=q.p;
                    orders[i]=opponentOrder(q,i,t,s);
                    if (!rival[i].used && turn==0 && t==2 && s==2)
                        orders[i].power=650;
                }
                simulation.step(orders);
                for (int i=1;i<cars;++i) if (visible[i]) {
                    double weight=w*(1.-.145*t)*AVOID_WEIGHT;
                    if (cars==2) weight*=.78;
                    else weight*= i==1 ? 1.32 : .94;
                    if (!turn && s==2) weight*=.85;
                    field[t][threatCount[t]++]={before[i],simulation.q[i].p,weight};
                }
            }
        }
    }

    double exposure(const Car& before, const Car& after, int step) const {
        if (step>=FORE || !AVOID) return 0.;
        double risk=0;
        const V move=after.p-before.p;
        const double radius=cars>2?1020.:940.;
        for (int i=0;i<threatCount[step];++i) {
            const Threat& o=field[step][i];
            V rel=before.p-o.from;
            if (len2(rel)>3800.*3800.) continue;
            V diff=move-(o.to-o.from);
            double t=clamp(-dot(rel,diff)/std::max(1.,len2(diff)),0.,1.);
            V close=rel+diff*t;
            double d2=len2(close);
            if (d2>=radius*radius) continue;
            double approach=-dot(rel,diff)/std::max(800.,std::sqrt(len2(rel)));
            if (approach<-100 && len2(rel)>789.*789.) continue;
            V target=checkpoints[std::min(total-1,before.passed)]-before.p;
            double alignment=dot(close,target)/std::max(300000.,std::sqrt(d2*len2(target)));
            double harm=clamp(.78-.50*alignment,.25,1.35);
            risk+=o.weight*(1.-d2/(radius*radius))*(200.+1.2*std::max(0.,approach))*harm;
        }
        return risk;
    }

    Car beforeAction{};
    Action committed{};
    Plan emitted{};

    void rotateTail(Plan& p,int correction) const {
        for (int i=1;i<8 && correction;++i) {
            int adj=clamp(correction,-18-p.a[i].angle,18-p.a[i].angle);
            p.a[i].angle+=adj;
            correction-=adj;
        }
    }

    Decision commit(Action a, bool replacement) {
        const Car c=beforeAction;
        const bool first = (replacement ? turn==1 : turn==0);
        const V dir=direction(c,a,first);
        const auto cmd=order(c.p,dir,a.thrust);
        const V want=unit(V{double(cmd.x),double(cmd.y)}-c.p);
        if (!first && dot(c.u,want)<=race::COS18) {
            const double s=cross(c.u,want)>0.?race::SIN18:-race::SIN18;
            lastDir=rotated(c.u,{race::COS18,s});
        } else lastDir=want;
        int correction=(replacement ? committed.angle : previous.a[0].angle)-a.angle;
        rotateTail(previous,first ? wrapAngle(correction) : correction);
        correction=(replacement ? committed.angle : emitted.a[0].angle)-a.angle;
        rotateTail(emitted,first ? wrapAngle(correction) : correction);
        cooldown=c.cooldown;
        boost=c.boost;
        if (a.thrust==race::SHIELD) cooldown=3;
        else if (cooldown) --cooldown;
        else if (a.thrust==race::BOOST) boost=false;
        int ang=int(std::lround(std::atan2(lastDir.y,lastDir.x)/DEG*1000.))+emitted.a[1].angle*1000;
        Message out{57302,cooldown+(boost?4:0)+(intercepting?8:0),(ang+720000)%360000,emitted.a[1].thrust};
        committed=a;
        return {cmd,out};
    }

public:
    SharedPath share(Decision d) const {
        SharedPath p{};
        p.command=d.o;
        V h=lastDir;
        p.heading[0]=h;
        p.power[0]=d.o.power;
        for (int i=1;i<SharedPath::length;++i) {
            h=rotated(h,rot[(360+emitted.a[i].angle)%360]);
            p.heading[i]=h;
            p.power[i]=emitted.a[i].thrust;
        }
        return p;
    }

    int leading(const Input* in) const {
        if (!turn) {
            V inside=unit(out[1]-out[0]);
            V rel{double(in[1].x-in[0].x),double(in[1].y-in[0].y)};
            return dot(inside,rel)>180. ? 1 : 0;
        }
        const auto x=carAt(in[1],1);
        Car other=x;
        other.passed=std::min(total-1,other.passed+(in[1].next-rival[1].prev.next+n)%n);
        V p{double(in[0].x),double(in[0].y)};
        V v{double(in[0].vx),double(in[0].vy)};
        Car own{p,v,lastDir,std::min(total-1,passed+(in[0].next-next+n)%n),cooldown,boost};
        return raceProgress(other)>raceProgress(own)+.40 ? 1 : 0;
    }

    static void joint(Driver& front,Driver& rear,const Input* in,Decision& lead,Decision& trail) {
        if (!JOINT || front.turn<2) return;
        const Car a=front.beforeAction, b=rear.beforeAction;
        V d=a.p-b.p, rel=a.v-b.v;
        if (len2(d)>3000.*3000. ||
            (len2(d)>1430.*1430. && race::Race::hit(d,rel,1.8)>1.8 &&
             len2(d+rel)>1440.*1440.)) return;
        race::Race setup;
        setup.n=front.n; setup.need=front.total;
        setup.pods=4; setup.teams=2; setup.turn=front.turn-1;
        for (int i=0;i<front.n;++i) setup.cp[i]=front.cp[i];
        for (int i=0;i<4;++i) {
            const Car visible=i<2 ? (i==0?a:b) : front.carAt(in[i],i);
            setup.teamOf[i]=i/2;
            auto& q=setup.q[i];
            q.p=visible.p; q.v=visible.v; q.u=visible.u;
            q.passed=visible.passed; q.boost=visible.boost; q.cooldown=visible.cooldown;
        }
        setup.record=true;
        constexpr int worlds=3;
        race::Order commands[worlds][4]{};
        double reference[worlds][4]{};
        Line guide[2]{};
        for (int j=0;j<2;++j) {
            Driver& d=j?rear:front;
            V u=d.lastDir;
            for (int k=1;k<13;++k) {
                u=rotated(u,d.rot[(360+d.emitted.a[k].angle)%360]);
                guide[j].heading[k]=u;
                guide[j].thrust[k]=d.emitted.a[k].thrust;
            }
        }
        for (int s=0;s<worlds;++s) {
            commands[s][0]=lead.o;
            commands[s][1]=trail.o;
            for (int i=2;i<4;++i)
                commands[s][i]=front.opponentOrder(setup.q[i],i,0,s);
        }
        const double separation=std::abs(front.raceProgress(a)-front.raceProgress(b));
        const double rearWeight=rear.intercepting ? .20 : clamp(.83-separation*.085,.26,.83);

        auto score=[&](Action advanceA,Action advanceB,bool& contact) {
            std::array<double,worlds> val{};
            for (int s=0;s<worlds;++s) {
                race::Race r=setup;
                race::Order cmds[4]{};
                std::copy(commands[s],commands[s]+4,cmds);
                cmds[0]=front.order(a.p,front.direction(a,advanceA,false),advanceA.thrust);
                cmds[1]=rear.order(b.p,rear.direction(b,advanceB,false),advanceB.thrust);
                r.step(cmds);
                contact |= std::any_of(r.hits.begin(),r.hits.end(),[](const race::Race::Hit& h){return h.a==0 && h.b==1;});
                bool baseline=advanceA.angle==front.committed.angle && advanceA.thrust==front.committed.thrust &&
                    advanceB.angle==rear.committed.angle && advanceB.thrust==rear.committed.thrust;
                for (int i=0;i<4;++i) {
                    double q= i<2 ? front.recover(front.fromPod(r.q[i]),guide[i],1,false)
                                  : front.recover(front.fromPod(r.q[i]),guide[0],1,true);
                    if (baseline) reference[s][i]=q;
                    double w=i==0?1.:(i==1?rearWeight:(rear.intercepting?-.33:-.15));
                    val[s]+=w*(q-reference[s][i]);
                }
                double ours=std::min(r.q[0].done,r.q[1].done);
                double theirs=std::min(r.q[2].done,r.q[3].done);
                if (ours<1e8 || theirs<1e8)
                    val[s]+=ours<theirs?19000.:-26000.;
            }
            const double mean=.42*val[0]+.34*val[1]+.24*val[2];
            return .80*mean+.20*(*std::min_element(val.begin(),val.end()));
        };
        bool contact=false;
        Action x=front.committed, y=rear.committed;
        Action bx=x, by=y;
        double best=score(x,y,contact)+150.;
        if (!contact) return;
        for (int pivot=0;pivot<2;++pivot) {
            for (int steer : {-18,-11,-5,0,5,11,18}) for (int style=0;style<3;++style) {
                Action cand=pivot?bx:y;
                cand.angle=short(clamp(cand.angle+steer,-18,18));
                if (style) cand.thrust=style==1?0:105;
                if ((!pivot && b.cooldown || pivot && a.cooldown) && style) continue;
                bool ignored=false;
                double v=pivot ? score(cand,by,ignored) : score(bx,cand,ignored);
                v-=std::abs(steer)*5+style*60;
                if (v>best) {
                    best=v;
                    if (pivot) bx=cand; else by=cand;
                }
            }
        }
        if (bx.angle!=x.angle || bx.thrust!=x.thrust) lead=front.commit(bx,true);
        if (by.angle!=y.angle || by.thrust!=y.thrust) trail=rear.commit(by,true);
    }

    void init(int laps, int gates, const V* track, int id) {
        n=gates;
        cars=4;
        carID=id;
        std::copy(track,track+n,cp);
        total=laps*n;
        for (int i = 0; i < n; ++i) out[i] = unit(cp[(i+1)%n] - cp[i]);
        for (int i = 0; i <= total; ++i) {
            checkpoints[i] = cp[(i+1)%n];
            accumulated[i] = (i == 0 ? 0. : accumulated[i-1] + std::sqrt(len2(checkpoints[i]-checkpoints[i-1])));
        }
        for (int i = 0; i < 360; ++i) rot[i] = {std::cos(i*DEG),std::sin(i*DEG)};
        if (BEAM) initBeam();
    }

    Decision play(const Input* in, Message m, int budget, const SharedPath* fixed=nullptr) {
        deadline = Clock::now() + std::chrono::milliseconds(budget);
        mateMessage=m;
        fixedMate=fixed!=nullptr;
        jointPlan=SHARED_PATH ? fixed : nullptr;
        if (fixed) mateOrder=fixed->command;
        const int lastTeamPass=passed+rival[1].progress;
        observe(in);
        const Input& z = in[0];
        passed += (z.next-next+n)%n;
        teamQuiet = passed+rival[1].progress!=lastTeamPass ? 0 : teamQuiet+1;
        next = z.next;
        if (passed >= total) passed = total-1;
        V p{double(z.x),double(z.y)};
        V v{double(z.vx),double(z.vy)};
        V heading = z.angle >= 0 ? rot[z.angle % 360] : unit(cp[1]-p);
        if (turn && dot(lastDir,heading) > .999950) heading = lastDir;
        Car state{p,v,heading,passed,cooldown,boost};
        const Car companion=carAt(in[1],1);
        reserveForHunt=INTERCEPT && turn>=5 && teamQuiet<62 && turn<480 && (SOLO_MODE || carID==0)
            && !(mateMessage.valid() && (mateMessage.b&8)) &&
            raceProgress(companion)-raceProgress(state)>BLOCK_GAP-.6;
        forecast(state,in);
        previous = search(state,HORIZON,turn ? (reserveForHunt ? WORK*2/5 : WORK) :
                                             (SOLO_MODE ? STARTWORK/2 : STARTWORK));
        previous = polish(state,previous,HORIZON,turn ? (reserveForHunt ? 0 : POLISH_ROUNDS) : POLISH_ROUNDS*3);
        emitted=hunt(state,in,previous);
        beforeAction=state;
        Action a=traffic(state,in,emitted);
        Decision d=commit(a,false);
        ++turn;
        return d;
    }
};

static bool readInput(Input& p) {
    return std::scanf("%d%d%d%d%d%d",&p.x,&p.y,&p.vx,&p.vy,&p.angle,&p.next)==6;
}

static void printDecision(Decision d) {
    std::printf("%d %d ",d.o.x,d.o.y);
    if (d.o.power==race::BOOST) std::printf("BOOST");
    else if (d.o.power==race::SHIELD) std::printf("SHIELD");
    else std::printf("%d",d.o.power);
    if (!SOLO_MODE) std::printf(" %d %d %d %d",d.msg.a,d.msg.b,d.msg.c,d.msg.d);
    std::printf("\n");
}

int main() {
    int laps,n,me=0;
    V track[16];
    if (std::scanf("%d%d",&laps,&n)!=2) return 0;
    for (int i=0;i<n;++i) if (std::scanf("%lf%lf",&track[i].x,&track[i].y)!=2) return 0;
    if (!SOLO_MODE && std::scanf("%d",&me)!=1) return 0;
    Driver driver, mate;
    driver.init(laps,n,track,me);
    if (SOLO_MODE) mate.init(laps,n,track,1);
    Message last[2];
    for (int t=0;;++t) {
        Input in[4];
        for (Input& q : in) if (!readInput(q)) return 0;
        if (!SOLO_MODE) {
            Message m;
            if (std::scanf("%d%d%d%d",&m.a,&m.b,&m.c,&m.d)!=4) return 0;
            printDecision(driver.play(in,m,t ? DEADLINE_MS : 390));
        } else {
            using Timer=std::chrono::steady_clock;
            auto time=Timer::now();
            int leadID=driver.leading(in);
            Driver* d[2]={&driver,&mate};
            Decision orders[2];
            if (leadID==1) std::swap(in[0],in[1]);
            int rear=1-leadID;
            orders[leadID]=d[leadID]->play(in,last[rear],t ? 25 : 228);
            std::swap(in[0],in[1]);
            int spent=int(std::chrono::duration_cast<std::chrono::milliseconds>(Timer::now()-time).count());
            SharedPath path=d[leadID]->share(orders[leadID]);
            orders[rear]=d[rear]->play(in,last[leadID],t ? clamp(47-spent,6,22) : clamp(455-spent,75,228),
                                        &path);
            if (t && Timer::now() < time + std::chrono::milliseconds(51))
                Driver::joint(*d[leadID],*d[rear],in,orders[leadID],orders[rear]);
            for (int i=0;i<2;++i) {
                printDecision(orders[i]);
                last[i]=orders[i].msg;
            }
        }
        std::fflush(stdout);
    }
}
