// 残影回锋
#include "dart.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <functional>
#include <queue>
#include <utility>
#include <vector>

using namespace dart;
using std::array;
using std::max;
using std::min;
using std::vector;

namespace {
constexpr int H = 10; // 每步重新规划未来十步，只执行第一步。
constexpr double pi = 3.141592653589793;
constexpr double INF = 1e8;
struct V {
    double x = 0, y = 0;
    V operator+(V b) const { return {x + b.x, y + b.y}; }
    V operator-(V b) const { return {x - b.x, y - b.y}; }
    V operator*(double k) const { return {x * k, y * k}; }
    double dot(V b) const { return x * b.x + y * b.y; }
    double cross(V b) const { return x * b.y - y * b.x; }
    double sq() const { return dot(*this); }
    double len() const { return std::sqrt(sq()); }
    V unit() const {
        double l = len();
        return l > 1e-6 ? *this * (1 / l) : V{};
    }
    V side() const { return {-y, x}; }
    V turn(double a) const { return *this * std::cos(a) + side() * std::sin(a); }
    i64 X() const { return (i64)std::round(x); }
    i64 Y() const { return (i64)std::round(y); }
};
V vec(i64 x, i64 y) {
    return {double(x), double(y)};
}
template <class T> V pos(const T &p) {
    return vec(p.x, p.y);
}
template <class T> V vel(const T &p) {
    return vec(p.vx, p.vy);
}
double sat(double x) {
    return std::clamp(x, 0., 1.);
}
double distance(V a, V b) {
    return (a - b).len();
}
double segment(V a, V b) {
    V d = b - a;
    return (a + d * sat(-a.dot(d) / max(d.sq(), 1e-8))).len();
}
Action action(V move = {}, int kind = A_NONE, V aim = {}) {
    V m = move * 10000, u = aim * 10000;
    return {m.X(), m.Y(), kind, u.X(), u.Y()};
}

// 单体轨迹用引擎的整数加速和推墙规则。近战接冲刺时保留当前速度。
struct Body {
    i64 x, y, vx, vy;
    Body(const Player &p) : x(p.x), y(p.y), vx(p.vx), vy(p.vy) {}
    void walk(const Config &c, const Map &m, V dir, i64 speed) {
        i64 dx = (dir * speed).X() - vx, dy = (dir * speed).Y() - vy;
        cap_len(dx, dy, c.acc);
        vx += dx;
        vy += dy;
        move_body(m, c.body_r, x, y, vx, vy);
    }
    void dash(const Config &c, const Map &m, V dir, bool last) {
        V v = dir * UNIT;
        vx = rdiv(v.X() * c.dash_v, UNIT);
        vy = rdiv(v.Y() * c.dash_v, UNIT);
        move_body(m, c.body_r, x, y, vx, vy);
        if (last) {
            vx = rdiv(vx * c.run_v, imax(1, c.dash_v));
            vy = rdiv(vy * c.run_v, imax(1, c.dash_v));
        }
    }
};

// 从终局可站的位置反向计算路线。用半格网格表示贴墙和窄路，双线性插值给走位打分。
struct Terrain {
    int w = 0, h = 0;
    static constexpr int pitch = CELL / 2;
    vector<double> cost;
    V center;
    vector<V> grass;
    void init(const GameInfo &gi) {
        const auto &m = gi.M();
        w = m.nx * 2 + 1;
        h = m.ny * 2 + 1;
        V sum;
        int count = 0;
        for (int y = 0; y < m.ny; ++y)
            for (int x = 0; x < m.nx; ++x) {
                V p = vec(cell_center(x), cell_center(y));
                if (m.at(x, y) == C_GRASS) grass.push_back(p);
                if (m.at(x, y) != C_WALL && m.at(x, y) != C_PIT && m.wave(x, y) < 0) {
                    sum = sum + p;
                    ++count;
                }
            }
        center = count ? sum * (1. / count) : vec(m.width() / 2, m.height() / 2);
    }
    void build(const GameInfo &gi, const Map &m, int t) {
        using State = std::pair<double, int>;
        std::priority_queue<State, vector<State>, std::greater<State>> q;
        cost.assign(w * h, INF);
        vector<int> pass(w * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                int i = y * w + x;
                V p = vec(x * pitch, y * pitch);
                if (!standable(gi, p.X(), p.Y(), t) || circle_hits_wall(m, gi.cfg.body_r, p.X(), p.Y()))
                    continue;
                pass[i] = 1;
                if (standable(gi, p.X(), p.Y(), gi.cfg.steps)) {
                    cost[i] = 0.84 * distance(center, p);
                    q.push({cost[i], i});
                }
            }
        while (!q.empty()) {
            auto [d, i] = q.top();
            q.pop();
            if (d > cost[i]) continue;
            int x = i % w, y = i / w;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    if (x + dx < 0 || x + dx >= w || y + dy < 0 || y + dy >= h) continue;
                    int j = i + dx + w * dy;
                    if (!pass[j] || !pass[i + dx] || !pass[i + w * dy]) continue;
                    double nd = d + pitch * (dx && dy ? 1.4142 : 1);
                    if (nd < cost[j]) {
                        cost[j] = nd;
                        q.push({nd, j});
                    }
                }
        }
        // 无法靠步行到达的岛屿仍然保留一个向岸边突进的梯度。
        for (int i = 0; i < w * h; ++i)
            if (cost[i] >= INF) {
                double v = distance(center, vec((i % w) * pitch, (i / w) * pitch)) + 2100;
                int x = i % w, y = i / w;
                for (int a = max(0, y - 1); a <= min(h - 1, y + 1); ++a)
                    for (int b = max(0, x - 1); b <= min(w - 1, x + 1); ++b)
                        if (pass[a * w + b]) v = min(v, cost[a * w + b] + 400);
                cost[i] = v;
            }
    }
    double home(V p) const {
        double fx = std::clamp(p.x / pitch, 0., w - 1.001), fy = std::clamp(p.y / pitch, 0., h - 1.001);
        int x = int(fx), y = int(fy), i = y * w + x;
        fx -= x;
        fy -= y;
        return (cost[i] * (1 - fx) + cost[i + 1] * fx) * (1 - fy) +
               (cost[i + w] * (1 - fx) + cost[i + w + 1] * fx) * fy;
    }
};

struct Route {
    array<V, H + 1> p{};
    double weight = 1;
};
struct Enemy {
    int k = -1, regain = H + 1;
    bool hidden = false, armed = false, locked = false, mate = false;
    V now, old, velocity;
    double range = 0;
    vector<Route> paths;
};
struct Shot {
    V a, b;
    int step, owner;
    double margin;
};
struct Choice {
    Action act;
    V dir;
    double score = -INF;
};
struct Frame {
    Player me;
    Dart dart;
    Action act;
};

struct Bot {
    Config c;
    int s = 0, t = 0, n = 0, delay = 0, alive = 0;
    double hit = 0, kickDistance = 0;
    i64 wave = -1;
    V me;
    Map map;
    Terrain land;
    array<V, 32> compass;
    array<Frame, 64> memory;
    array<Player, MAXP> seen{};
    array<int, MAXP> last{};
    array<V, MAXP> smooth{};
    array<V, MAXP> ghost{};
    vector<Enemy> enemies;
    vector<Shot> shots;
    Game world;
    V releaseMove;
    int releaseAt = -1;
    int nearArmed = 0;
    double nearest = INF;
    bool hand = false, hidden = false;
    void init(const GameInfo &gi) {
        c = gi.cfg;
        s = gi.seat;
        n = gi.n;
        hit = c.body_r + c.dart_r;
        land.init(gi);
        enemies.reserve(n);
        shots.reserve(n * H);
        rays.reserve(n * 8 * H);
        i64 speed = c.kick_v;
        for (int j = 0; j < c.kick_stun && speed; ++j) {
            kickDistance += speed;
            speed = rdiv(speed * c.kick_keep, UNIT);
        }
        for (int i = 0; i < 32; ++i)
            compass[i] = V{1, 0}.turn(i * pi / 16);
        for (int i = 0; i < n; ++i)
            ghost[i] = vec(gi.spx[i], gi.spy[i]);
    }
    bool safe(V p, int step) const { return standable(info(), p.X(), p.Y(), step); }
    bool wall(V a, V b) const { return wall_between(map, a.X(), a.Y(), b.X(), b.Y()); }
    bool grass(V p, int step) const { return cell_of_point(c, info().M(), p.X(), p.Y(), step) == C_GRASS; }
    using Clock = std::chrono::steady_clock;
    Clock::time_point softLimit;
    bool outOfTime() const { return Clock::now() >= softLimit; }
    const Frame &past(int at) const { return memory[max(0, at) % memory.size()]; }

    // 草丛中的对手必须仍活着、站在草里，且在当时自己的视野之外。
    V track(int k, const Obs &o) {
        int u = t - delay;
        const Player &p = o.p[k];
        if (p.vis) {
            if (t > c.delay || t == 0) {
                if (last[k] == u - 1)
                    smooth[k] = smooth[k] * .62 + (pos(p) - pos(seen[k])) * .38;
                else
                    smooth[k] = vel(p);
            }
            seen[k] = p;
            last[k] = u;
            return ghost[k] = pos(p);
        }
        V old = ghost[k], best = old;
        double score = INF;
        for (V a : land.grass) {
            if (distance(a, pos(past(u).me)) < c.see_r - 120 || !grass(a, u)) continue;
            double d = distance(old, a) + .12 * distance(me, a);
            if (d < score) {
                best = a;
                score = d;
            }
        }
        return ghost[k] = best;
    }

    // 在观测时间轴上预测。一次采样代表一种持续的意图，遇坑时改为沿边走。
    Route forecast(const Player &p, V dir, double wt, int kind = 0) const {
        Body b(p);
        Route r;
        r.weight = wt;
        if (!delay) r.p[0] = pos(b);
        for (int j = 0; j < delay + H; ++j) {
            int u = j - delay;
            int st = p.st, rem = int(p.timer) - j;
            V aim = vec(p.ax, p.ay) * (1. / UNIT);
            if (rem <= 0) {
                st = S_FREE;
                if (kind == 1 && j < c.dash_pre + c.dash_t + c.dash_post) {
                    st = S_DASH;
                    rem = int(c.dash_pre + c.dash_t + c.dash_post) - j;
                    aim = dir;
                } else if (kind == 2 && j < c.throw_pre + c.throw_post)
                    st = S_THROW;
            }
            Body prev = b;
            bool air = false;
            if (st == S_DASH && rem > c.dash_post && rem <= c.dash_t + c.dash_post) {
                air = rem > c.dash_post + 1;
                b.dash(c, map, aim, !air);
            } else if (st == S_STUN) {
                move_body(map, c.body_r, b.x, b.y, b.vx, b.vy);
                b.vx = rdiv(b.vx * c.kick_keep, UNIT);
                b.vy = rdiv(b.vy * c.kick_keep, UNIT);
                air = rem > 1;
            } else {
                i64 sp = st == S_FREE
                             ? c.run_v
                             : (st == S_THROW || st == S_THROWN ? rdiv(c.run_v * c.throw_move, 100) : 0);
                b.walk(c, map, dir, sp);
            }
            if (!air && !safe(pos(b), t + u)) {
                if (st == S_DASH) r.weight *= .05;
                b = prev;
                for (double a : {.95, -.95, 1.57, -1.57}) {
                    Body alt = prev;
                    alt.walk(c, map, dir.turn(a), c.run_v);
                    if (safe(pos(alt), t + u)) {
                        b = alt;
                        dir = dir.turn(a);
                        break;
                    }
                }
            }
            if (u + 1 >= 0) r.p[u + 1] = pos(b);
        }
        return r;
    }

    void opponent(const Obs &o, int k) {
        V loc = track(k, o);
        Player p = o.p[k];
        Enemy e;
        e.paths.reserve(14);
        e.k = k;
        e.hidden = !p.vis;
        e.mate = is_mate(info(), k);
        if (e.hidden) {
            p.x = loc.X();
            p.y = loc.Y();
        }
        e.old = loc;
        e.armed = o.d[k].st == D_HAND && p.st != S_THROW;
        e.locked = p.timer >= delay && p.st != S_FREE && p.st != S_RECALL;
        V d = (me - loc).unit(), v = vel(p), avg = smooth[k];
        if (p.st != S_FREE && p.st != S_THROW && p.st != S_THROWN) v = avg = V{};
        if (e.hidden) v = avg = V{};
        e.velocity = v;
        V heading = v.unit();
        double streak = sat(avg.len() / c.run_v) * max(0., avg.unit().dot(heading));
        bool close = distance(loc, me) < c.range + 3 * c.run_v;
        auto add = [&](V a, double w, int kind = 0) { e.paths.push_back(forecast(p, a, w, kind)); };
        add(heading, 2.3 + 3.0 * streak);
        if (close && !e.hidden && !e.mate) {
            add({}, v.len() < 50 ? 3.5 : 1.5);
            add(d, e.armed ? 2.0 : .9);
            add(d * (-1), e.armed ? .85 : 1.8);
            add(d.side(), 1.1);
            add(d.side() * (-1), 1.1);
            if (v.len() > 50) {
                add(heading.turn(.63), 1.25);
                add(heading.turn(-.63), 1.25);
                add(heading * (-1), .8);
                add(heading * .45, 1.25);
            }
            if (p.st == S_FREE && e.armed) {
                add(heading, 1.5, 2);
                if (!p.cd && c.dash_slash &&
                    distance(loc, me) < c.slash_reach + c.dash_v * c.dash_t + 2 * c.run_v)
                    add((pos(past(t - delay - int(c.delay)).me) - loc).unit(), 1.35, 1);
            }
            if (o.d[k].st == D_GROUND) add((pos(o.d[k]) - loc).unit(), 3.0);
        }
        double total = 0;
        for (auto &r : e.paths)
            total += r.weight;
        for (auto &r : e.paths) {
            r.weight /= total;
            e.now = e.now + r.p[0] * r.weight;
        }
        e.range = distance(me, e.now);
        if (!e.mate) {
            ++alive;
            if (e.armed && e.range < c.range) ++nearArmed;
            nearest = min(nearest, e.range);
        }
        enemies.push_back(std::move(e));
    }

    // 把本人的历史状态拼回观测快照。重演中每步用本人记录纠正位置和镖的状态，
    // 这样能还原大部分早已发生、但仍未显示在对方观测里的撞镖和格挡。
    void rewind(const Obs &o) {
        Game g(info(), o);
        g.t = t - delay;
        Action all[MAXP]{};
        bool active = false;
        for (int k = 0; k < n; ++k)
            if (k != s) {
                auto &p = g.p[k];
                if (p.vis && p.alive && p.st != S_RECALL) all[k] = action(vel(p).unit());
                if (dart_flying(g.d[k].st) || g.d[k].st == D_RISE || p.st == S_THROW) active = true;
            }
        if (!active) {
            world = g;
            return;
        }
        for (int u = t - delay; u < t; ++u) {
            g.p[s] = past(u).me;
            g.d[s] = past(u).dart;
            all[s] = past(u).act;
            g.over = false;
            g.step(all);
        }
        g.p[s] = o.me();
        g.d[s] = o.my_dart();
        g.over = false;
        world = g;
        all[s] = {};
        // 未来本人走位另算。把本人从命中判定中移去，保留已经飞出的镖。
        g.p[s].unknown = 1;
        for (int i = 1; i <= H; ++i) {
            V start[MAXP];
            i64 phase[MAXP];
            for (int k = 0; k < n; ++k) {
                start[k] = pos(g.d[k]);
                phase[k] = g.d[k].st;
            }
            g.over = false;
            g.step(all);
            for (auto &e : enemies)
                if (g.d[e.k].st == D_HAND) e.regain = min(e.regain, i);
            for (int k = 0; k < n; ++k)
                if (k != s && (dart_flying(phase[k]) || (phase[k] == D_RISE && g.d[k].st == D_CALL))) {
                    double err =
                        phase[k] == D_OUT ? (o.p[k].st == S_THROW ? c.run_v * .53 : 12.) : (100 + 65 * i);
                    shots.push_back({start[k], pos(g.d[k]), i, k, err});
                }
        }
    }

    void recovery(Enemy &e) {
        auto &d = world.d[e.k];
        if (d.st == D_HAND)
            e.regain = 0;
        else if (d.st == D_GROUND) {
            double dist = distance(pos(d), e.now);
            int steps = int(std::ceil(max(0., dist - c.pick_r) / c.run_v));
            if (seen[e.k].cd <= delay && dist <= c.dash_v * c.dash_t + c.pick_r)
                steps =
                    min(steps,
                        int(c.dash_pre + std::ceil(max(0., dist - c.pick_r) / max<i64>(1, c.dash_v))) + 1);
            if (safe(pos(d), t + steps) || dist < c.pick_r + c.run_v) e.regain = min(e.regain, steps);
        }
    }

    // 盲区内可能已出手的镖。对手瞄准点以他出手时实际能看到的我方历史为准。
    struct Ray {
        V from, unit;
        double r0, r1, w;
        int step;
    };
    vector<Ray> rays;
    void unseen(const Enemy &e) {
        if ((!e.armed && e.regain > 2) || e.mate || e.range > c.range + 1000 || e.locked) return;
        for (int when = -delay; when <= 2; when += 2) {
            const auto &f = past(t + when - int(c.delay));
            V p = pos(f.me), src = e.old + (e.now - e.old) * sat(double(when + delay) / max(1, delay));
            if (grass(p, t + when - int(c.delay)) && !f.me.expose && distance(src, p) > c.see_r) continue;
            double range = distance(src, p);
            if (wall(src, p)) continue;
            Dart dt;
            dt.st = D_OUT;
            double r = 0;
            for (int i = when + int(c.throw_pre) + 1; i <= H; ++i) {
                double r0 = r;
                r += dart_step_len(c, dt);
                ++dt.age;
                if (i <= 0 || r < range - 2300) continue;
                if (r0 > range + 2300 || r0 > c.range) break;
                double wt = (when <= 0 ? 1. : .65) * sat((8. - i + when) / 2.6 + .35);
                if (wt <= .01) break;
                rays.push_back({src, (p - src).unit(), r0, r, wt, i});
                rays.push_back({src, (p + vel(f.me) * 4 - src).unit(), r0, r, .75 * wt, i});
            }
        }
    }

    // 预演自己的候选轨迹。冲刺只在移动段中间免落坑，接近战后立刻恢复判定。
    struct Plan {
        array<V, H + 1> p{};
        V dir;
        int kind = 0, bad = H + 1;
        bool dash = false;
        int pickup = H + 1;
    };
    Plan run(const Obs &o, V dir, int kind, int cut = -1, int bend = 0) const {
        const Player &P = o.me();
        const Dart &D = o.my_dart();
        Body b(P);
        Plan a;
        a.dir = dir;
        a.kind = kind;
        a.p[0] = me;
        a.dash = kind == A_DASH || (P.st == S_DASH && kind != A_MELEE);
        int dashTime =
            kind == A_DASH ? int(c.dash_pre + c.dash_t + c.dash_post) : (P.st == S_DASH ? int(P.timer) : 0);
        int slow = kind == A_THROW    ? int(c.throw_pre + c.throw_post)
                   : P.st == S_THROW  ? int(P.timer + c.throw_post)
                   : P.st == S_THROWN ? int(P.timer)
                                      : 0;
        if (P.st == S_DASH) dir = vec(P.ax, P.ay) * (1. / UNIT);
        V motion = dir;
        for (int i = 1; i <= H; ++i) {
            bool air = false;
            int rem = dashTime + 1 - i;
            if (i == 4 && bend) motion = dir.turn(bend * 1.45);
            if (kind == A_MELEE || (cut >= 0 && i > cut) || kind == A_RECALL) {
                b.walk(c, map, {}, 0);
            } else if (a.dash && rem > 0) {
                if (rem > c.dash_post && rem <= c.dash_t + c.dash_post) {
                    air = rem > c.dash_post + 1;
                    b.dash(c, map, dir, !air);
                } else
                    b.walk(c, map, {}, 0);
            } else {
                b.walk(c, map, a.dash ? V{} : motion,
                       i <= slow ? rdiv(c.run_v * c.throw_move, 100) : c.run_v);
            }
            V x = a.p[i] = pos(b);
            if (!air && !safe(x, t + i - 1)) {
                a.bad = i;
                std::fill(a.p.begin() + i, a.p.end(), x);
                break;
            }
            if ((D.st == D_GROUND || D.st == D_RISE) && kind != A_RECALL && distance(x, pos(D)) <= c.pick_r)
                a.pickup = min(a.pickup, i);
        }
        return a;
    }
    double danger(const Plan &a, int until = H, int block = -1) const {
        double risk = 0;
        for (const auto &q : shots) {
            int j = q.step;
            if (j > until || (q.owner == block && j >= c.slash_pre)) continue;
            V r = q.a - a.p[j - 1];
            if (r.sq() > 10400000) continue;
            double delta = segment(r, q.b - a.p[j]) - hit;
            if (delta < 0)
                risk = max(risk, 32000. - j * 1500. - delta);
            else if (delta < q.margin + 210)
                risk += 1300 * sat((q.margin + 50 - delta) / (q.margin + 40)) +
                        85 * sat((q.margin + 210 - delta) / 220);
        }
        for (auto &r : rays) {
            int i = r.step;
            if (i > until) continue;
            V p = a.p[i] - r.from;
            double d = p.dot(r.unit);
            if (d < r.r0 - hit || d > r.r1 + hit) continue;
            double offset = std::abs(p.cross(r.unit));
            risk += r.w * (21 * sat((hit * 1.55 - offset) / hit) + 13 * sat((hit - offset) / 200));
        }
        return risk;
    }
    double isolation(V p, int at) const {
        int ok = 0;
        for (int i = 0; i < 32; i += 4) {
            V z = p + compass[i] * (c.run_v * 2.5);
            if (safe(z, at) && !circle_hits_wall(map, c.body_r, z.X(), z.Y())) ++ok;
        }
        return (8 - ok) * 8. + (ok < 3 ? 55 : 0);
    }

    // 受踢后直到硬直结束才判落坑。空旷处先用直线筛选，遇到墙则逐步推演滑行。
    bool kickedOff(V p, V dir, int when) const {
        if (dir.sq() < .1) return false;
        V goal = p + dir * kickDistance;
        if (!wall(p, goal) && !circle_hits_wall(map, c.body_r, goal.X(), goal.Y()))
            return !safe(goal, t + when + int(c.kick_stun));
        i64 x = p.X(), y = p.Y(), vx = (dir * c.kick_v).X(), vy = (dir * c.kick_v).Y();
        for (int j = 0; j < c.kick_stun && (vx || vy); ++j) {
            move_body(map, c.body_r, x, y, vx, vy);
            vx = rdiv(vx * c.kick_keep, UNIT);
            vy = rdiv(vy * c.kick_keep, UNIT);
        }
        return !safe(vec(x, y), t + when + int(c.kick_stun));
    }
    // 去程和悬停不随走位改变。每回合只计算一次，记录真正开始转向的位置和时间。
    Dart returning;
    int curveStart = H + 1;
    void prepareReturn(const Dart &initial) {
        curveStart = H + 1;
        if (c.mode != M_FFA || !dart_flying(initial.st) || (initial.st == D_OUT && initial.left >= 2000))
            return;
        Dart d = initial;
        for (int i = 1; i <= H; ++i) {
            i64 sp = dart_step_len(c, d);
            if (d.st != D_OUT && sp > 0) {
                returning = d;
                curveStart = i;
                return;
            }
            ++d.age;
            if (d.st != D_OUT) continue;
            sp = imin(sp, d.left);
            i64 x = d.x + rdiv(d.vx * sp, UNIT), y = d.y + rdiv(d.vy * sp, UNIT);
            i64 hx, hy;
            if (seg_wall(map, d.x, d.y, x, y, hx, hy)) return;
            d.x = x;
            d.y = y;
            d.left -= sp;
            if (!d.left) {
                d.st = D_BACK;
                d.age = 0;
            }
        }
    }
    // 从折返开始，每条候选走法有不同的回程曲线。按引擎的整数规则推进，
    // 同时计入撞墙、接回时间和可能扫到的目标。
    double guide(const Plan &a) const {
        Dart d = returning;
        V x = pos(d);
        double score = 0, pressure[MAXP]{};
        for (int i = curveStart; i <= H && i < a.bad; ++i) {
            i64 sp = dart_step_len(c, d);
            ++d.age;
            V from = x, goal = a.p[i];
            i64 dx = goal.X() - from.X(), dy = goal.Y() - from.Y();
            i64 len = ilen(dx, dy);
            x = len <= sp ? goal : from + vec(rdiv(dx * sp, len), rdiv(dy * sp, len));
            i64 hx, hy;
            bool dropped = (d.st != D_CALL || !c.recall_wall) &&
                           seg_wall(map, from.X(), from.Y(), x.X(), x.Y(), hx, hy);
            if (dropped) x = vec(hx, hy);
            for (const auto &e : enemies)
                if (!e.hidden && e.range < 7900) {
                    if ((x - e.now).sq() > 16000000) continue;
                    double chance = 0;
                    for (auto &r : e.paths) {
                        double miss = segment(from - r.p[i - 1], x - r.p[i]);
                        chance += r.weight * sat((hit + 280 - miss) / 480);
                    }
                    pressure[e.k] = max(pressure[e.k], chance * (1. - i * .047));
                }
            if (dropped) {
                score -= sat((distance(x, goal) - c.pick_r) / 1800) * (330 - 14 * i);
                break;
            }
            if (seg_near_origin(from.X() - a.p[i - 1].X(), from.Y() - a.p[i - 1].Y(), x.X() - goal.X(),
                                x.Y() - goal.Y(), c.catch_r)) {
                score += 140 - 10 * i;
                break;
            }
        }
        for (const auto &e : enemies)
            score += pressure[e.k] * (e.mate ? -540 : 450);
        return score;
    }
    double position(const Obs &o, const Plan &a) const {
        const Dart &D = o.my_dart();
        int u = min(8, a.bad - 1);
        V end = a.p[u], mid = a.p[min(4, u)];
        bool armed = hand && a.kind != A_THROW;
        bool ready = armed || a.pickup <= u;
        double late = sat(double(t - c.col_start + 65) / 110.);
        bool crowded = alive > 1 && c.mode == M_FFA;
        double centerWeight = (crowded ? .023 : .043) + late * .064;
        if (!ready && nearest < 5500) centerWeight *= .57;
        double value = -centerWeight * (.67 * land.home(end) + .33 * land.home(mid));
        // 主动避开即将消失的陆桥，留出几步转弯余地。
        if (!safe(end, t + u + 3))
            value -= 1200;
        else if (!safe(end, t + u + 11))
            value -= 440;
        else if (!safe(end, t + u + 22))
            value -= 220;
        else if (!safe(end, t + u + 34))
            value -= 58;
        value -= isolation(end, t + u + 3) * .8;
        if (a.kind == A_DASH) {
            if (nearest < 5300 && hand) value -= 150;
            value -= (nearest > 10500 ? 14 : 80) + min(120., max(0., (6500 - nearest) * .04));
            if (nearArmed > 0) value -= 105;
        }
        if (a.kind == A_NONE && !a.dash) {
            value += a.dir.dot(vel(o.me()).unit()) * 7;
            value += distance(mid, me) * .036;
        }
        if (armed && !o.me().expose && a.kind == A_NONE) {
            if (grass(end, t + u)) value += crowded ? 140 : 68;
            if (hidden && grass(mid, t + 4)) value += 42;
        }
        for (const auto &e : enemies) {
            if (e.range > 11500) continue;
            V x = e.now, line = (x - me).unit();
            double d = distance(end, x), dmid = distance(mid, x);
            if (e.mate) {
                value -= sat((2100 - d) / 1600) * 92;
                continue;
            }
            double conceal = hidden && grass(mid, t + 4) && dmid > c.see_r ? .20 : 1.;
            bool threat = e.armed || e.regain <= 5;
            if (!threat && (world.d[e.k].st == D_BACK || world.d[e.k].st == D_CALL) &&
                distance(pos(world.d[e.k]), x) < dart_step_len(c, world.d[e.k]) * 4 + c.catch_r)
                threat = true;
            if (!threat && (o.d[e.k].st == D_GROUND || o.d[e.k].st == D_RISE) &&
                distance(pos(o.d[e.k]), x) < c.run_v * 6 + c.pick_r)
                threat = true;
            double preferred = threat ? (ready ? 5450 : 6550) : (ready ? 3250 : 4450);
            if (crowded) preferred += threat ? 2250 : 1850;
            double dist = .64 * d + .36 * dmid;
            double dangerWeight = threat ? (.134 + (!ready ? .052 : 0)) : .082;
            if (ready && !threat && !crowded) {
                value -= max(0., dist - 3350) * .068;
            }
            if (dist < preferred) {
                bool shielded = wall(end, x);
                value -= (preferred - dist) * dangerWeight * conceal * (shielded ? .39 : 1.);
            }
            if (e.range < 6800 && (threat || e.regain <= H)) {
                V a0 = pos(past(t - int(c.delay)).me);
                double side = std::abs(line.cross(mid - a0));
                value += conceal * min(2100., side) * .068;
                if (dmid < c.slash_reach + 600 && !wall(mid, x)) value -= 200;
            }
            if (e.range < 5100 && !ready && threat && dmid < e.range) value -= 74;
            if (!hand && e.range < 6500 && (threat || e.regain <= 5) && a.pickup > 1) {
                if (a.kind == A_DASH && !wall(end, x) && std::abs(line.cross(end - me)) < 1150)
                    value -= 420;
                if (a.kind == A_RECALL && dmid < 5150 && !wall(mid, x)) value -= 490;
            }
            if (e.hidden && d < 3700) value -= 220;
            if (!e.armed && !e.locked && e.range < 5350 && e.regain >= 2) {
                // 即使对方还拿不到镖，也不能留给他一条把自己踢出场的直线。
                bool canDash = seen[e.k].cd <= delay + 2 && c.dash_slash;
                double r = canDash ? c.kick_reach + 2.4 * c.dash_v : c.kick_reach + 2.4 * c.run_v;
                if (dmid < r && !wall(x, mid)) {
                    double risk = sat((r - dmid) / 1300.);
                    if (kickedOff(mid, (mid - x).unit(), 3))
                        value -= risk * (ready ? 192 : 234);
                    else
                        value -= risk * (ready ? 23 : 52);
                }
            }
            if (e.range < 6200 && !e.locked && !e.armed && e.regain <= H) {
                // 飞回的镖可能在冲刺途中被接住，给侧闪多留几个身位。
                value -= max(0., 3800 - dmid) * .095;
                if (a.kind == A_RECALL) value -= 235;
            }
            if (e.range < 5700 && seen[e.k].cd <= delay + 1 && !e.locked) {
                V exposed = pos(past(t - delay - 2).me);
                V lunge = e.old + (exposed - e.old).unit() * (c.dash_v * c.dash_t);
                if (distance(lunge, mid) < c.slash_reach + 900 && !wall(e.old, lunge))
                    value -= sat((c.slash_reach + 900 - distance(lunge, mid)) / 1600) * (ready ? 130 : 210);
            }
        }
        if (D.st == D_GROUND || D.st == D_RISE) {
            V target = pos(D);
            double before = distance(me, target), after = distance(end, target);
            if (a.pickup <= u)
                value += 610 - 33 * a.pickup;
            else if (a.kind == A_RECALL) {
                value += 310 + min(before, 6000.) * .04;
                if (D.st == D_RISE) value += (c.recall_pre - D.left) * 20;
                if (nearArmed && nearest < 6500) value -= 340;
                if (nearest < 3850) value -= 435;
                if (D.st == D_GROUND && before < 2400) value -= 210;
            } else {
                value += std::clamp(before - after, -1800., 2900.) * .122;
                if (after < 1000 && !safe(target, t + 10)) value -= 74;
            }
        } else if (D.st == D_BACK || D.st == D_CALL || (D.st == D_OUT && D.left < 2000)) {
            V dart = pos(D);
            if (D.st == D_OUT) dart = dart + vel(D) * (D.left / double(UNIT));
            for (auto &e : enemies)
                if (!e.mate && !e.hidden && e.range < 6000) {
                    double off = segment(dart - e.now, end - e.now);
                    value += (c.mode == M_FFA ? 55 : 120) * sat((1500 - off) / 1200);
                }
            if (curveStart <= H) value += guide(a);
        }
        return value;
    }

    // 用相对运动线段测命中，每条轨迹只计一次。对已经有时间看到出手的目标折减收益。
    double coverage(const Enemy &e, V origin, V dir) const {
        Dart d;
        d.st = D_OUT;
        double reached = 0, weight = 0;
        array<double, 20> best{};
        V prev = origin;
        for (int j = int(c.throw_pre) + 1; j <= H && reached < c.range; ++j) {
            double sp = min(double(dart_step_len(c, d)), c.range - reached);
            ++d.age;
            reached += sp;
            V cur = origin + dir * reached;
            i64 x, y;
            bool stop = seg_wall(map, prev.X(), prev.Y(), cur.X(), cur.Y(), x, y);
            if (stop) cur = vec(x, y);
            if (c.clash)
                for (const Shot &q : shots)
                    if (q.step == j && distance(prev, q.a) > 2 * c.dart_r &&
                        segment(prev - q.a, cur - q.b) <= 2 * c.dart_r) {
                        stop = true;
                        cur = prev;
                        break;
                    }
            int id = 0;
            for (const auto &r : e.paths) {
                double dist = segment(prev - r.p[j - 1], cur - r.p[j]);
                if (dist < hit + 160) {
                    double v = sat((hit + 68 - dist) / 180) * .84 + .16 * sat((hit - dist) / hit);
                    int freeAt = e.locked ? int(max<i64>(0, seen[e.k].timer - delay)) : 0;
                    double response = max(double(c.delay + 1), double(freeAt));
                    if (j > response) v *= max(.085, 1. - .235 * (j - response));
                    if (e.armed && j >= response + c.slash_pre) v *= .66;
                    best[id] = max(best[id], v);
                }
                ++id;
            }
            if (stop) break;
            prev = cur;
        }
        for (size_t i = 0; i < e.paths.size(); ++i)
            weight += best[i] * e.paths[i].weight;
        return weight;
    }
    void fire(const Plan &a, double base, Choice &best) const {
        V origin = a.p[min(H, int(c.throw_pre))];
        for (const auto &e : enemies) {
            if (outOfTime()) break;
            if (e.mate || e.hidden || e.range > c.range + 600) continue;
            V view = (e.now - origin).unit();
            V dir;
            double prob = 0;
            // 对准不同意图在交会时的角度，兼顾两条临近路线间的重叠区域。
            vector<V> angles;
            angles.reserve(e.paths.size() + 4);
            auto sample = [&](V to) {
                V u = (to - origin).unit();
                if (!u.sq()) return;
                for (V v : angles)
                    if (u.dot(v) > .99958) return;
                angles.push_back(u);
                double score = coverage(e, origin, u);
                if (score > prob) {
                    prob = score;
                    dir = u;
                }
            };
            sample(e.now);
            V mean;
            for (auto &r : e.paths) {
                int j = int(c.throw_pre);
                Dart d;
                d.st = D_OUT;
                double len = 0;
                while (j < H) {
                    len += dart_step_len(c, d);
                    ++d.age;
                    if (distance(origin, r.p[++j]) <= len + hit * .68) break;
                }
                sample(r.p[j]);
                mean = mean + r.p[j] * r.weight;
            }
            sample(mean);
            for (double off : {-420., 420.})
                sample(mean + view.side() * off);
            if (!prob) continue;
            // 过墙会落地，空手期往往比一次完整的往返还要长。
            i64 hx, hy;
            V limit = origin + dir * c.range;
            if (seg_wall(map, origin.X(), origin.Y(), limit.X(), limit.Y(), hx, hy) &&
                distance(origin, vec(hx, hy)) > 2 * c.pick_r && !e.locked)
                prob -= .12;
            bool friendly = false;
            for (const auto &f : enemies)
                if (f.mate && segment(f.now - origin, f.now - origin - dir * c.range) < hit + 520)
                    friendly = true;
            if (friendly) continue;
            double threshold = e.armed ? .415 : .30;
            if (e.locked || seen[e.k].st == S_THROW || seen[e.k].st == S_DASH) threshold -= .082;
            // 远投给持镖者留下完整的格挡窗口，还会把自己困在无镖状态。
            if (e.armed && !e.locked) threshold += .22 + .18 * sat((e.range - 3450) / 1300);
            if (!e.armed && !e.locked) threshold += .07 + .12 * sat((e.range - 3400) / 1300);
            if (e.armed && e.range > 4500) threshold += .16;
            if (!e.armed && e.regain > 8) threshold -= .13;
            if (!e.armed && e.range < 3700) threshold -= .075;
            if (e.armed && e.range < 3600) threshold -= .13;
            if (alive > 1 && nearArmed <= 1 && e.range < 4150) threshold -= .065;
            if (!e.armed && e.regain <= 7 && !e.locked) threshold += .12;
            if (!e.armed && e.range < 3000 && seen[e.k].st == S_FREE && seen[e.k].cd <= delay)
                threshold += .065;
            if (e.range < 3800 && e.armed && e.velocity.dot((me - e.now).unit()) > 180) threshold -= .12;
            if (nearArmed > 1 && e.range > 3750) threshold += .14;
            if (e.armed && !e.locked && e.range > 3200) threshold += .105;
            if (e.locked && e.range < 4850 && e.regain > 4) threshold -= .10;
            if (e.range < 3200) threshold -= .145;
            if (hidden && e.range > 3800) threshold += .10;
            if (!e.armed && e.range > 4900) threshold += .12;
            double value = base + 1090 * (prob - threshold);
            if (value > best.score) best = {action(a.dir, A_THROW, dir), a.dir, value};
        }
    }
    // 若两支镖将在我方脚边相撞，原地捡回比格挡后的硬直更有利。
    void intercept(const Obs &o, const Plan &a, Choice &best) const {
        int j = int(c.throw_pre) + 1;
        if (!c.clash || j > H || a.bad <= j + 1 || !hand || shots.empty()) return;
        V origin = a.p[j - 1];
        for (const Shot &q : shots)
            if (q.step == j && world.d[q.owner].st == D_OUT) {
                if (segment(q.a - a.p[j - 1], q.b - a.p[j]) > hit + 350) continue;
                V u = ((q.a + q.b) * .5 - origin).unit(), start = origin - q.a;
                if (start.len() <= 2 * c.dart_r + q.margin * .8 || wall(origin, origin + u * c.dart_v))
                    continue;
                V dv = u * c.dart_v - (q.b - q.a);
                double tau = sat(-start.dot(dv) / max(1., dv.sq()));
                V clash = origin + u * (tau * c.dart_v);
                if ((start + dv * tau).len() > 2 * c.dart_r - q.margin - 45 ||
                    segment(q.a - a.p[j - 1], q.a + (q.b - q.a) * tau - a.p[j]) < hit + q.margin)
                    continue;
                if (danger(a, j - 1) > 1800) continue;
                Plan walk = a;
                walk.kind = A_NONE;
                double value = position(o, walk) - danger(a, H, q.owner);
                double gap = distance(clash, a.p[j]) - c.pick_r;
                value += gap < -40 ? 400 : (gap < 150 ? 120 : -125);
                if (gap > 0 && !safe(clash, t + j + 2)) value -= 280;
                if (value > best.score) best = {action(a.dir, A_THROW, u), a.dir, value};
            }
    }
    // 同一次挥砍也可以挡镖。检查判定前一刻的镖心，对准来镖而不是镖主人。
    double melee(const Plan &a, int at, V aim) const {
        if (at > H || at >= a.bad) return 0;
        double reach = hand ? c.slash_reach : c.kick_reach;
        V x = a.p[at];
        double value = 0;
        for (const auto &e : enemies) {
            if (e.hidden || distance(x, e.now) > reach + 2500) continue;
            double prob = 0;
            for (const Route &r : e.paths) {
                V diff = r.p[at] - x;
                if (diff.len() > reach || diff.unit().dot(aim) * UNIT < (hand ? c.slash_cos : c.kick_cos) ||
                    wall(x, r.p[at]))
                    continue;
                prob += r.weight;
                if (!hand && kickedOff(r.p[at], diff.unit(), at - 1)) prob += r.weight * .56;
            }
            if (e.mate)
                value -= 1800 * prob;
            else
                value += (hand ? 1550 : 910) * prob;
        }
        return value;
    }
    void swing(const Obs &o, Choice &best, double walkScore) const {
        Plan slash = run(o, {}, A_MELEE);
        int tick = int(hand ? c.slash_pre : c.kick_pre);
        if (tick > H || slash.bad <= tick) return;
        V x = slash.p[tick];
        auto offer = [&](V u, int block) {
            double reward = melee(slash, tick, u);
            if (reward < 1 && block < 0 && o.me().st != S_DASH) return;
            double loss = danger(slash, H, block);
            double score = position(o, slash) + reward - (hand ? 420 : 255) - loss;
            if (hand && o.me().st == S_DASH && o.me().timer > c.dash_post + 1 && reward < 780) score -= 320;
            if (!hand && o.me().st == S_DASH && o.me().timer > c.dash_post + 1 && reward < 480)
                score -= 200;
            if (block >= 0) score += 410;
            if (slash.bad <= H) score -= 17000;
            if (reward >= 1050 && alive == 1 && hand)
                score = max(score, walkScore + reward - danger(slash, tick, block));
            if (score > best.score) best = {action({}, A_MELEE, u), {}, score};
        };
        for (auto &e : enemies)
            if (!e.mate && e.range < 4600) {
                if (outOfTime()) break;
                offer((e.now - x).unit(), -1);
                offer((e.paths[0].p[tick] - x).unit(), -1);
                if (e.armed && e.range < 3800) offer((e.old - x).unit(), -1);
            }
        if (o.me().st == S_DASH && best.score < -10000) offer(vec(past(t).me.ax, past(t).me.ay).unit(), -1);
        if (hand && c.block)
            for (const Shot &q : shots)
                if (q.step == tick && distance(q.a, x) <= c.slash_reach && !wall(x, q.a))
                    offer((q.a - x).unit(), q.owner);
    }
    Choice choose(const Obs &o) {
        const Player &p = o.me();
        const Dart &d = o.my_dart();
        Choice best;
        bool free = p.st == S_FREE || p.st == S_RECALL;
        bool moving = free || p.st == S_THROW || p.st == S_THROWN;
        bool dashing = p.st == S_DASH;
        Plan launch;
        double topThrow = -INF;
        auto score = [&](Plan &a) {
            bool committed = a.kind == A_DASH || a.dash || a.kind == A_RECALL;
            int need = committed           ? min(H, int(c.dash_pre + c.dash_t + c.dash_post))
                       : a.kind == A_THROW ? int(c.throw_pre + 1)
                                           : 1;
            if (a.bad <= need) return -1000000. + a.bad * 50000;
            double v = position(o, a) - danger(a);
            if (a.bad <= H) v -= (11 - a.bad) * 27.;
            if (!a.dash && a.kind != A_RECALL) {
                double run = distance(a.p[min(4, a.bad - 1)], me);
                v += sat(run / 900.) * 48;
                if (!hand && nearest < 5300) v += sat(run / 900.) * 32;
            }
            if (a.kind == A_DASH && c.dash_slash && nearest < 5050 && !outOfTime()) {
                double bonus = 0;
                for (int j = 1; j < c.dash_t && j < int(H - c.dash_pre); ++j) {
                    if (outOfTime()) break;
                    Plan cut = run(o, a.dir, A_DASH, int(c.dash_pre) + j);
                    int at = int(c.dash_pre) + j + int(c.slash_pre);
                    if (at > H || cut.bad <= H) continue;
                    for (auto &e : enemies)
                        if (!e.mate && e.range < 5100) {
                            V dir = (e.now - cut.p[at]).unit();
                            double hitValue = melee(cut, at, dir);
                            if (hitValue > 0) {
                                bool exposed = (e.armed || e.regain <= at + 2) && !e.locked;
                                double bonusValue = hitValue * (hand ? .85 : 1.03) - (exposed ? 540 : 118);
                                if (exposed && hand && e.range > 2900) bonusValue -= 200;
                                if (e.armed && seen[e.k].st == S_DASH && seen[e.k].timer - delay < at)
                                    bonusValue -= 550;
                                if (!hand && o.my_dart().st == D_GROUND && !e.armed) bonusValue -= 95;
                                bonus = max(bonus, bonusValue - danger(cut));
                            }
                        }
                }
                v += bonus;
            }
            return v;
        };
        auto consider = [&](V dir, int kind, int bend = 0) {
            Plan a = run(o, dir, kind, -1, bend);
            double v = score(a);
            if (kind == A_THROW) {
                if (v > topThrow) {
                    topThrow = v;
                    launch = a;
                }
                intercept(o, a, best);
                return;
            }
            if (v > best.score)
                best = {kind == A_DASH ? action({}, A_DASH, dir) : action(dir, kind), dir, v};
        };
        if (moving) {
            if (p.st == S_THROW && releaseAt == t) {
                Plan keep = run(o, releaseMove, A_NONE);
                if (keep.bad > 1 && danger(keep, 2) < 4500) return {action(releaseMove), releaseMove, 0};
            }
            if (p.st != S_RECALL) consider({}, A_NONE);
            int stride = n >= 8 ? 2 : 1;
            for (int i = 0; i < 32; i += stride) {
                V dir = compass[i];
                consider(dir, A_NONE);
                if (i % 4 == 0 && (nearest < 6300 || !shots.empty())) {
                    consider(dir, A_NONE, 1);
                    consider(dir, A_NONE, -1);
                }
                if (free && !p.cd && i % 2 == 0) consider(dir, A_DASH);
                if (i % 4 == 0 && outOfTime()) return best;
                if (free && hand && nearest < c.range + 600 && i % 2 == 0) consider(dir, A_THROW);
            }
            if (outOfTime()) return best;
            if (free && !p.cd && d.st == D_GROUND) consider((pos(d) - me).unit(), A_DASH);
            if (free && !p.cd)
                for (auto &e : enemies)
                    if (!e.mate && !e.hidden && e.range < 5100) consider((e.now - me).unit(), A_DASH);
            if (free && c.recall && (d.st == D_GROUND || d.st == D_RISE)) consider({}, A_RECALL);
            if (topThrow > -50000) {
                // 只把出手前后少走的距离计入这里，投掷代价由命中阈值统一处理。
                Plan walk = launch;
                walk.kind = A_NONE;
                topThrow += position(o, walk) - position(o, launch);
                fire(launch, topThrow, best);
            }
        }
        if (dashing) consider({}, A_NONE);
        if (outOfTime() && free) return best;
        if (free || (dashing && c.dash_slash && p.timer > c.dash_post && p.timer <= c.dash_post + c.dash_t))
            swing(o, best, best.score);
        return best;
    }

    Action decide(const Obs &o) {
        if (!o.me().alive) return {};
        // 固定规模搜索为主。机器繁忙时提前返回已评分的动作，给协议和结算留余量。
        softLimit = Clock::now() + std::chrono::microseconds(o.t == 0 ? 150000 : 4100);
        t = int(o.t);
        delay = min(t, int(c.delay));
        me = pos(o.me());
        memory[t % memory.size()] = {o.me(), o.my_dart(), {}};
        i64 fallen, warn;
        collapse_state(c, info().M(), t, fallen, warn);
        if (fallen != wave) {
            map = live_map(c, info().M(), t);
            land.build(info(), map, t);
            wave = fallen;
        }
        hand = o.my_dart().st == D_HAND;
        hidden = !o.me().expose && hand && grass(me, t);
        shots.clear();
        enemies.clear();
        rays.clear();
        nearArmed = alive = 0;
        nearest = INF;
        bool canMove = o.me().st == S_FREE || o.me().st == S_DASH || o.me().st == S_THROW ||
                       o.me().st == S_THROWN || o.me().st == S_RECALL;
        for (int i = 1; i < n; ++i) {
            int k = (s + i) % n;
            if (!o.p[k].alive) continue;
            if (canMove)
                opponent(o, k);
            else
                track(k, o);
        }
        if (!canMove) return {};
        rewind(o);
        prepareReturn(o.my_dart());
        for (auto &e : enemies) {
            recovery(e);
            unseen(e);
        }
        auto choice = choose(o);
        if (choice.act.act == A_THROW) {
            releaseMove = choice.dir;
            releaseAt = t + 1;
        }
        memory[t % memory.size()].act = choice.act;
        return choice.act;
    }
};
} // namespace

DART_MAIN(Bot)
