// 弦月 / Crescent — Meow AI Arena 第 11 集「回旋镖大作战」
// 单文件 C++17，搭配官方 dart.hpp（dartfu-v3）。
// 每一步都重新观察并选招。先补齐观测延迟，再对走位、飞镖和近战分别估值。
// 时间用步，距离用毫米。模型只负责给候选出镖方向打分，权重放在文件末尾。
#include "dart.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace crescent {
using namespace dart;
using std::abs;
using std::max;
using std::min;

struct V {
    i64 x = 0, y = 0;
    V operator+(V b) const { return {x + b.x, y + b.y}; }
    V operator-(V b) const { return {x - b.x, y - b.y}; }
    V operator*(i64 k) const { return {x * k, y * k}; }
    V perp() const { return {-y, x}; }
    i64 dot(V b) const { return x * b.x + y * b.y; }
    i64 norm2() const { return dot(*this); }
    double len() const { return std::sqrt(double(norm2())); }
    V scaled(double n = UNIT) const {
        double r = len();
        return r > 0 ? V{std::lround(x * n / r), std::lround(y * n / r)} : V{};
    }
    V turned(double cosine, double sine) const {
        return {std::lround(x * cosine - y * sine), std::lround(x * sine + y * cosine)};
    }
};

template <typename T> V pos(const T& a) {
    return {a.x, a.y};
}
template <typename T> V vel(const T& a) {
    return {a.vx, a.vy};
}
double sq(double x) {
    return x * x;
}
double sat(double x) {
    return std::clamp(x, 0., 1.);
}
double segment2(V a, V b) {
    V ab = b - a;
    double u = -a.dot(ab);
    if (u <= 0) return double(a.norm2());
    if (u >= ab.norm2()) return double(b.norm2());
    return a.norm2() - u * u / ab.norm2();
}
Action act(V move, int kind = A_NONE, V dir = {}) {
    return {move.x, move.y, kind, dir.x, dir.y, 0};
}

// 同一波塌陷内地图不变。场地宽度、墙和最终能站的格子均来自对局。
struct Terrain {
    struct Phase {
        Map map;
        std::vector<double> room;
        std::vector<unsigned char> clear;
        // 整段包围盒没有墙时，无需逐个测试墙格。含边、含角以引擎判定为准。
        std::vector<int> walls;
        std::vector<V> grass;
        bool mayHit(V a, V b, i64 pad = 0) const {
            int x0 = max(0, cell_index(min(a.x, b.x) - pad - 1));
            int y0 = max(0, cell_index(min(a.y, b.y) - pad - 1));
            int x1 = min(map.nx, cell_index(max(a.x, b.x) + pad) + 1);
            int y1 = min(map.ny, cell_index(max(a.y, b.y) + pad) + 1);
            if (x0 >= x1 || y0 >= y1) return false;
            int w = map.nx + 1;
            return walls[y1 * w + x1] - walls[y1 * w + x0] != walls[y0 * w + x1] - walls[y0 * w + x0];
        }
        bool ray(V a, V b, i64& hx, i64& hy) const {
            return mayHit(a, b) && seg_wall(map, a.x, a.y, b.x, b.y, hx, hy);
        }
        bool blocks(V a, V b) const {
            i64 x, y;
            return ray(a, b, x, y);
        }
        // 这里的邻域覆盖慢速移动经过的所有格子，及碰墙判定需要的周围一圈。
        bool open(V p) const {
            int x = cell_index(p.x), y = cell_index(p.y);
            return map.inside(x, y) && clear[y * map.nx + x];
        }
    };
    std::vector<Phase> phase;
    std::vector<i64> fall;
    V center;
    Config c;

    void init(const GameInfo& gi) {
        const Map& m = gi.M();
        c = gi.cfg;
        phase.clear();
        fall.clear();
        V sum{};
        int count = 0;
        for (int x = 0; x < m.nx; ++x)
            for (int y = 0; y < m.ny; ++y) {
                if (m.wave(x, y) < 0 && (m.at(x, y) == C_FLOOR || m.at(x, y) == C_GRASS)) {
                    sum = sum + V{cell_center(x), cell_center(y)};
                    ++count;
                }
            }
        center = count ? V{sum.x / count, sum.y / count} : V{m.width() / 2, m.height() / 2};
        for (int w = 0; w <= m.nwave; ++w) {
            if (w) fall.push_back(wave_fall_step(c, w - 1));
            Phase ph;
            ph.map = w ? live_map(c, m, fall.back()) : m;
            // 大小两个邻域分别衡量落脚余量和下一次横向闪避空间。
            ph.room.resize(m.nx * m.ny);
            ph.clear.assign(m.nx * m.ny, 1);
            const int width = m.nx + 1;
            ph.walls.assign(width * (m.ny + 1), 0);
            for (int y = 0; y < m.ny; ++y)
                for (int x = 0; x < m.nx; ++x) {
                    if (ph.map.at(x, y) == C_GRASS) ph.grass.push_back({cell_center(x), cell_center(y)});
                    int k = (y + 1) * width + x + 1;
                    ph.walls[k] = (ph.map.at(x, y) == C_WALL) + ph.walls[k - 1] + ph.walls[k - width] -
                                  ph.walls[k - width - 1];
                }
            for (int x = 0; x < m.nx; ++x)
                for (int y = 0; y < m.ny; ++y) {
                    double open = 0, all = 0;
                    for (int i = -3; i <= 3; ++i)
                        for (int j = -3; j <= 3; ++j) {
                            double weight = 1. / (1 + i * i + j * j);
                            all += weight;
                            if (!m.inside(x + i, y + j)) continue;
                            int cell = ph.map.at(x + i, y + j);
                            if (cell == C_WALL && abs(i) <= 2 && abs(j) <= 2) ph.clear[y * m.nx + x] = 0;
                            if (cell == C_FLOOR || cell == C_GRASS) open += weight;
                        }
                    ph.room[y * m.nx + x] = open / all;
                }
            phase.push_back(std::move(ph));
        }
    }
    const Phase& at(i64 t) const {
        if (fall.empty() || t < fall.front()) return phase.front();
        if (t >= fall.back()) return phase.back();
        return phase[1 + (t - fall.front()) / c.col_every];
    }
    int cell(V a, i64 t) const { return cell_of_point(c, phase.front().map, a.x, a.y, t); }
    bool pit(V a, i64 t) const {
        // 仅在格线上需要检查相邻的两个或四个格子。
        if (a.x % CELL && a.y % CELL)
            return cell_at_step(c, phase.front().map, cell_index(a.x), cell_index(a.y), t) == C_PIT;
        return cell(a, t) == C_PIT;
    }
    double room(V a, i64 t) const {
        const auto& ph = at(t);
        int x = cell_index(a.x), y = cell_index(a.y);
        return ph.map.inside(x, y) ? ph.room[y * ph.map.nx + x] : 0;
    }
    // 站在地面与坑的交界线上按地面算，不能只查询一个格子。
    i64 remaining(V a, i64 t) const {
        int x[4], y[4];
        int k = point_cells(a.x, a.y, x, y);
        const auto& m = phase.front().map;
        i64 last = 0;
        for (int i = 0; i < k; ++i)
            if (m.inside(x[i], y[i])) {
                int z = m.at(x[i], y[i]);
                if (z == C_PIT) continue;
                i64 f = wave_fall_step(c, m.wave(x[i], y[i]));
                if (f < 0) return 10000;
                last = max(last, f);
            }
        return max(0LL, last - t);
    }
};

constexpr int H = 14; // 飞行轨迹的预测上限
constexpr int Paths = 9;
constexpr int Angles = 24;
struct Body {
    V p, v;
    void move(const Config& c, const Terrain::Phase& ph) {
        if (!ph.mayHit(p, p + v, c.body_r))
            p = p + v;
        else
            move_body(ph.map, c.body_r, p.x, p.y, v.x, v.y);
    }
    void walk(V want, const Config& c, const Terrain::Phase& ph) {
        V dv = want - v;
        if (dv.norm2() > c.acc * c.acc) cap_len(dv.x, dv.y, c.acc);
        v = v + dv;
        if (abs(v.x) <= CELL && abs(v.y) <= CELL && ph.open(p))
            p = p + v;
        else
            move(c, ph);
    }
    void rush(V direction, const Config& c, const Terrain::Phase& ph, bool last) {
        v = {rdiv(direction.x * c.dash_v, UNIT), rdiv(direction.y * c.dash_v, UNIT)};
        move(c, ph);
        if (last) {
            v.x = rdiv(v.x * c.run_v, max(1LL, c.dash_v));
            v.y = rdiv(v.y * c.run_v, max(1LL, c.dash_v));
        }
    }
};
struct Track {
    V point[H + 1];
    double w = 0;
};
struct Flight {
    V start[H], end[H];
    int first = H, last = 0;
    bool touches(int i) const { return i >= first && i < last; }
};
struct Target {
    Player seen;
    Dart seenD;
    V previous[4];
    int id = -1;
    Player player;
    Dart dart;
    V origin, motion;
    bool hidden = false, armed = false, mate = false;
    double distance = 0;
    int ready = 0;
    Track path[Paths];
    double weight = 0;
    Flight blade;
};
struct Memory {
    i64 time = -1;
    Player player;
    Dart dart;
    Action issued;
};
struct Sight {
    V place, velocity;
    i64 step = -1000;
};

// 将场面旋转到“出镖点 → 最后看见的目标”坐标系，左、右镜像共享模型。
// 输入只含当时可见的状态。历史位置缺失时沿用最近的可见位置。
struct Sample {
    static constexpr int Size = 60, Bins = 33, Mid = Bins / 2;
    static constexpr double Delta = .06;
    float x[Size]{};
    void mirror() {
        // 共 11 个向量特征，只翻转横向分量。十条地形射线按相反次序排列。
        for (int i : {17, 19, 21, 24, 27, 29, 31, 33, 35, 37, 39}) x[i] = -x[i];
        for (int i = 1; i < 5; ++i)
            for (int j = 0; j < 2; ++j) std::swap(x[40 + 2 * i + j], x[40 + 2 * (10 - i) + j]);
    }
    void build(const Terrain& board, i64 t, V from, V ego, V me4, V me8, const Player& q, const Dart& d,
               const V* prev, bool many) {
        int n = 0;
        V u = (pos(q) - from).scaled(), h = u.perp();
        auto put = [&](double a) { x[n++] = float(std::clamp(a, -2., 2.)); };
        auto vec = [&](V a, double unit) {
            put(a.dot(u) / (UNIT * unit));
            put(a.dot(h) / (UNIT * unit));
        };
        double dist = (pos(q) - from).len();
        put(dist / 2600. - 1.55);
        put(many);
        put(sat((t - board.c.col_start + 30.) / 170.));
        put(sat(board.remaining(pos(q), t) / 26.));
        put(q.st == S_FREE);
        put(q.st == S_DASH);
        put(q.st == S_STUN);
        put(q.st == S_RECALL);
        put(q.st == S_THROW || q.st == S_THROWN);
        put(q.timer / 6.);
        put(sat(q.cd / 10.));
        put(q.cd == 0);
        put(d.st == D_HAND);
        put(d.st == D_GROUND || d.st == D_RISE);
        put(d.st == D_OUT);
        put(d.st == D_BACK || d.st == D_CALL);
        vec(vel(q), 250);
        vec({q.ax, q.ay}, UNIT);
        vec(pos(d) - pos(q), 3200);
        put((pos(d) - pos(q)).len() / 4100.);
        vec(vel(d), UNIT);
        put(d.age / 10.);
        vec(pos(q) - prev[0], 500);
        vec(pos(q) - prev[1], 1000);
        vec(pos(q) - prev[2], 2000);
        vec(pos(q) - prev[3], 2900);
        vec(ego - me4, 1100);
        vec(me4 - me8, 1100);
        vec(board.center - pos(q), 4800);
        const auto& ph = board.at(t + 3);
        for (int i = 0; i < 10; ++i) {
            double a = i * .6283185307179586;
            V step = u.turned(std::cos(a), std::sin(a)).scaled(420);
            double space = 1, grass = 0;
            for (int k = 1; k <= 6; ++k) {
                V p = pos(q) + step * k;
                int terrain = board.cell(p, t + 3);
                if (terrain == C_PIT || (!ph.open(p) && circle_hits_wall(ph.map, board.c.body_r, p.x, p.y))) {
                    space = (k - 1) / 6.;
                    break;
                }
                if (terrain == C_GRASS) grass += .22;
            }
            put(2 * space - 1);
            put(grass);
        }
    }
};

// 模型只估计不同角度能否在去程命中。地形遮挡、挡镖、撞镖和
// 实际出手风险由后面的几何检查处理。权重按输出列量化到 int8。
namespace aim {
void observe(const Sample& sample, int sign, double* votes);
}

struct Bot {
    Terrain board;
    Config c;
    // 对固定方向只在开局做一次引擎的整数归一化。
    struct Motion {
        V input, full, slow, dash;
        Motion() = default;
        Motion(V move, const Config& cfg) : input(move) {
            i64 fraction = min(UNIT, ilen(move.x, move.y));
            i64 run = rdiv(cfg.run_v * fraction, UNIT);
            scale_to(move.x, move.y, run, full.x, full.y);
            scale_to(move.x, move.y, rdiv(cfg.run_v * cfg.throw_move * fraction, 100 * UNIT), slow.x, slow.y);
            scale_to(move.x, move.y, UNIT, dash.x, dash.y);
        }
    };
    std::array<Motion, Angles> dirs;
    // 估计对手四步前的瞄准方向时，还要再向前取一次观测延迟。
    std::array<Memory, 2 * MAX_DELAY + 1> history;
    std::array<Sight, MAXP> sight;
    struct Report {
        i64 t = -1;
        V p;
    };
    std::array<std::array<Report, 16>, MAXP> trail{};
    int seat = 0, n = 0, enemies = 0;
    i64 now = 0, old = 0;
    V self, speed;
    Player me;
    Dart disc;
    bool held = false;
    double radius = 0;
    Target targets[MAXP];
    i64 canShootSince[MAXP]{};
    int count = 0;
    int focus = -1;
    V goal, post;
    int spin = 1;
    i64 spinUntil = 0;

    // 按出生位置分左右，从塌陷后能站的格子中为队友选分散的落脚点。
    V teamPost(const GameInfo& gi) const {
        V home{};
        int members = 0;
        for (int i = 0; i < n; ++i) {
            if (gi.team[i] != gi.team[seat]) continue;
            home = home + (V{gi.spx[i], gi.spy[i]} - board.center);
            ++members;
        }
        V along = home.scaled(), across = along.perp();
        auto side = [&](int i) { return V{gi.spx[i], gi.spy[i]}.dot(across); };
        int row = 0;
        for (int i = 0; i < n; ++i)
            if (gi.team[i] == gi.team[seat] && (side(i) < side(seat) || (side(i) == side(seat) && i < seat))) ++row;
        // 所有队友从同一份出生信息推导站位，尽量避免相邻队员挤到一起。
        const auto& final = board.phase.back();
        const auto& m = final.map;
        V slots[MAXP];
        for (int k = 0; k <= row; ++k) {
            V desired = board.center + along.scaled(4 * c.body_r) +
                        across.scaled((2 * k - members + 1) * (c.body_r + 100.));
            double best = 1e20;
            slots[k] = board.center;
            for (int y = 0; y < m.ny; ++y) {
                for (int x = 0; x < m.nx; ++x) {
                    if (m.at(x, y) != C_FLOOR && m.at(x, y) != C_GRASS) continue;
                    V p{cell_center(x), cell_center(y)};
                    if (circle_hits_wall(m, c.body_r, p.x, p.y)) continue;
                    double cost = (desired - p).len() - 900 * final.room[y * m.nx + x];
                    for (int t = 0; t < k; ++t) cost += 7 * max(0., 2 * c.body_r + 430 - (slots[t] - p).len());
                    if (cost < best) {
                        slots[k] = p;
                        best = cost;
                    }
                }
            }
        }
        return slots[row];
    }

    void init(const GameInfo& gi) {
        board.init(gi);
        c = gi.cfg;
        n = gi.n;
        seat = gi.seat;
        post = c.mode == M_TEAM ? teamPost(gi) : board.center;
        radius = c.body_r + c.dart_r;
        for (int i = 0; i < Angles; ++i) {
            double a = 2 * 3.141592653589793 * i / Angles;
            dirs[i] = Motion({std::lround(UNIT * std::cos(a)), std::lround(UNIT * std::sin(a))}, c);
        }
        history.fill({});
        trail = {};
        for (int i = 0; i < n; ++i) sight[i] = {{gi.spx[i], gi.spy[i]}, {}, 0};
        spin = (gi.spx[seat] + gi.spy[seat] + seat) % 2 ? 1 : -1;
        spinUntil = 0;
    }
    const Memory& past(i64 t) const { return history[size_t(t % history.size())]; }
    Memory& past(i64 t) { return history[size_t(t % history.size())]; }

    // 先在旧时间点放回当时的自己和镖，回放真实输入。这样已知的冲刺、
    // 出镖、折返、撞镖和击退都按 Game::step 处理，而不是统一按匀速外推。
    Game synchronize(const GameInfo& gi, const Obs& o) {
        Game g(gi, o);
        for (int k = 0; k < n; ++k) canShootSince[k] = old;
        if (old == now || past(old).time != old) return g;
        g.t = old;
        for (i64 i = old; i < now; ++i) {
            auto& h = past(i);
            g.p[seat] = h.player;
            g.p[seat].team = gi.team[seat];
            g.d[seat] = h.dart;
            Action acts[MAXP];
            acts[seat] = h.issued;
            for (int k = 0; k < n; ++k)
                if (k != seat) {
                    const auto& p = g.p[k];
                    if (p.st != S_FREE || g.d[k].st != D_HAND) canShootSince[k] = i + 1;
                    if (!p.alive || p.unknown || p.st == S_RECALL) continue;
                    V v = vel(p);
                    if (p.st == S_FREE && board.pit(pos(p) + v, i)) {
                        V to = board.center - pos(p);
                        v = !board.pit(pos(p) + to.scaled(c.run_v), i) ? to : V{};
                    }
                    acts[k] = act(v.scaled());
                }
            g.over = false;
            g.step(acts);
        }
        g.p[seat] = me;
        g.p[seat].team = gi.team[seat];
        g.d[seat] = disc;
        return g;
    }
    // 隐身仍透露了角色在草中，且不在当时我方的视野半径内。
    V hiddenPlace(int id) {
        Sight s = sight[id];
        V expect = s.place + s.velocity * min(3LL, max(0LL, old - s.step));
        V eye = past(old).time == old ? pos(past(old).player) : self;
        V best = s.place;
        double cost = 1e30;
        double lost = min(1., (old - s.step) * .04);
        for (V v : board.at(old).grass) {
            double distance = (v - eye).len();
            if (distance < c.see_r - CELL / 2) continue;
            double f = (v - expect).len() + lost * distance * .45;
            if (f < cost) {
                cost = f;
                best = v;
            }
        }
        return best;
    }

    // 从观测时刻分别推演直行、刹车、转弯、抢镖和侧移。带硬直的状态
    // 在能自由行动之前共享同一段确定的位移。
    void predict(Target& t, Player p, const Dart& d) {
        V toUs = self - pos(p);
        V v = vel(p);
        V base = v.norm2() > 900 ? v.scaled() : toUs.scaled();
        V cross = toUs.perp().scaled();
        V pursuit = d.st == D_GROUND ? pos(d) - pos(p) : toUs * (d.st == D_HAND ? 1 : -1);
        constexpr double baseW[Paths] = {3.6, 1.4, 1.1, 1.1, 1.4, .8, .8, .7, .7};
        V goals[Paths] = {
            base,         {},          base.turned(.72, .694), base.turned(.72, -.694), pursuit.scaled(), cross,
            cross * (-1), base * (-1), toUs.scaled()};
        t.weight = 0;
        // 远处只用主路线判断距离和威胁。近战需要在出手帧统计多路
        // 落点，只有己方回旋镖即将折返时，才需要完整的多路轨迹。
        bool curved = dart_flying(disc.st) && (disc.st != D_OUT || disc.left <= 3900);
        int horizon = curved ? H : int(min(i64(H), max(c.slash_pre, c.kick_pre)));
        for (int j = 0; j < Paths; ++j) {
            if (j && !curved && toUs.norm2() > sq(7300)) break;
            Track& line = t.path[j];
            line.w = baseW[j];
            if (v.norm2() < 900) {
                if (j == 0 || j == 8) line.w *= .35;
                if (j == 1) line.w *= 3;
            }
            if (d.st == D_GROUND && j == 4) line.w *= 3;
            if (p.st == S_RECALL && j == 1) line.w *= 3;
            t.weight += line.w;
            Body b{pos(p), vel(p)};
            i64 st = p.st, timer = p.timer;
            V goalDir = goals[j].scaled(c.run_v);
            int freeSteps = 0;
            for (i64 tick = old; tick <= now + H; ++tick) {
                if (tick >= now) line.point[tick - now] = b.p;
                if (tick == now + (j ? horizon : H)) break;
                const auto& ph = board.at(tick);
                Body prev = b;
                bool air = false;
                if (st == S_DASH && timer > c.dash_post && timer <= c.dash_t + c.dash_post) {
                    air = timer != c.dash_post + 1;
                    b.rush({p.ax, p.ay}, c, ph, !air);
                } else if (st == S_STUN) {
                    b.move(c, ph);
                    b.v = {rdiv(b.v.x * c.kick_keep, UNIT), rdiv(b.v.y * c.kick_keep, UNIT)};
                    air = timer > 1;
                } else {
                    V request{};
                    if (st == S_FREE) {
                        if (j == 4 && d.st == D_GROUND) goalDir = (pos(d) - b.p).scaled(c.run_v);
                        request = freeSteps++ < (j == 7             ? 3
                                                 : j == 2 || j == 3 ? 2
                                                                    : 0)
                                      ? v.scaled(c.run_v)
                                      : goalDir;
                    } else if (st == S_THROW || st == S_THROWN) {
                        request = (j == 1 ? V{} : v).scaled(c.run_v * c.throw_move / 100.);
                    }
                    b.walk(request, c, ph);
                }
                if (!air && board.pit(b.p, tick)) {
                    // 避免把预测中自己撞坑当作确定的击杀。
                    b = prev;
                    if (st == S_FREE) {
                        V steer = (board.center - b.p).scaled(c.run_v);
                        if (!board.pit(b.p + steer, tick)) {
                            b.p = b.p + steer;
                            goalDir = steer;
                        }
                    }
                    b.v = {};
                }
                if (st != S_FREE && --timer <= 0) {
                    // 观察到起手后，硬直期间仍然不能主动移动。
                    if (st == S_THROW) {
                        st = S_THROWN;
                        timer = c.throw_post;
                    } else if (st == S_SLASH) {
                        st = S_SLASHED;
                        timer = c.slash_post;
                    } else if (st == S_KICK) {
                        st = S_KICKED;
                        timer = c.kick_post;
                    } else {
                        st = S_FREE;
                    }
                    if (timer <= 0) st = S_FREE;
                }
            }
        }
    }
    // 镖的碰撞用相对线段，不只检查落点。撞墙保留撞点前的那段。
    Flight fly(Dart d, const V* owner, int start = 0, bool alive = true) const {
        Flight f;
        if (d.st == D_RISE) {
            start += int(max(0LL, d.left - 1));
            d.st = D_CALL;
            d.age = 0;
        }
        if (!dart_flying(d.st) || start >= H) return f;
        f.first = start;
        for (int i = start; i < H; ++i) {
            V a = pos(d), b;
            i64 length = dart_step_len(c, d);
            bool reached = false;
            if (d.st == D_OUT) {
                length = min(d.left, length);
                b = a + V{rdiv(d.vx * length, UNIT), rdiv(d.vy * length, UNIT)};
            } else {
                V delta = owner[i + 1] - a;
                V step{};
                i64 len = ilen(delta.x, delta.y);
                if (len > length) step = {rdiv(delta.x * length, len), rdiv(delta.y * length, len)};
                reached = length > 0 && len <= length;
                b = reached ? owner[i + 1] : a + step;
            }
            i64 hx, hy;
            bool stopped = !(d.st == D_CALL && c.recall_wall) && board.at(now + i).ray(a, b, hx, hy);
            if (stopped) b = {hx, hy};
            f.start[i] = a;
            f.end[i] = b;
            f.last = i + 1;
            if (stopped) break;
            ++d.age;
            d.x = b.x;
            d.y = b.y;
            if (d.st == D_OUT) {
                d.left -= length;
                if (d.left <= 0) {
                    d.st = D_BACK;
                    d.age = 0;
                }
            } else if (reached || (alive && segment2(a - owner[i], b - owner[i + 1]) <= sq(c.catch_r)))
                break;
        }
        return f;
    }
    void assess(const GameInfo& gi, const Obs& o) {
        now = o.t;
        old = max(0LL, now - c.delay);
        me = o.me();
        self = pos(me);
        speed = vel(me);
        disc = o.my_dart();
        held = disc.st == D_HAND;
        past(now) = {now, me, disc, {}};
        Game g = synchronize(gi, o);
        count = enemies = 0;
        focus = -1;
        double best = 1e20;
        for (int i = 1; i < n; ++i) {
            int k = (seat + i) % n;
            if (!o.p[k].alive && !dart_flying(g.d[k].st)) continue;
            auto& t = targets[count];
            Player seen = o.p[k];
            t.id = k;
            t.mate = gi.team[k] == gi.team[seat];
            t.hidden = !seen.vis && seen.alive;
            if (t.hidden) {
                V guess = hiddenPlace(k);
                seen.x = guess.x;
                seen.y = guess.y;
                seen.vx = seen.vy = 0;
                seen.st = S_FREE;
            } else if (seen.alive)
                sight[k] = {pos(seen), vel(seen), old};
            t.player = g.p[k];
            t.dart = g.d[k];
            if (t.hidden || (!t.player.alive && seen.alive)) {
                t.player = seen;
                if (t.dart.st == D_GONE) t.dart = o.d[k];
            }
            t.seen = seen;
            t.seenD = o.d[k];
            const int age[] = {2, 4, 8, 12};
            for (int h = 0; h < 4; ++h) {
                i64 before = max(0LL, old - age[h]);
                const Report& pt = trail[k][before % 16];
                t.previous[h] = pt.t == before ? pt.p : pos(seen);
            }
            if (!t.hidden) trail[k][old % 16] = {old, pos(seen)};
            if (seen.alive) {
                predict(t, seen, o.d[k]);
            } else {
                // 出局者的回程镖继续飞向出局点，不能让已出局的主人继续走。
                for (V& point : t.path[0].point) point = pos(seen);
            }
            t.origin = pos(t.player);
            t.motion = vel(t.player);
            t.path[0].point[0] = t.origin;
            t.distance = (self - t.origin).len();
            t.ready = t.player.st == S_FREE || t.player.st == S_RECALL ? 0 : int(t.player.timer);
            t.armed = t.dart.st == D_HAND;
            t.blade = fly(t.dart, t.path[0].point, 0, t.player.alive);
            if (t.player.st == S_THROW && t.armed && t.player.timer < H) {
                V a = t.path[0].point[t.player.timer];
                Dart d{D_OUT, a.x, a.y, t.player.ax, t.player.ay, c.range};
                t.blade = fly(d, t.path[0].point, int(t.player.timer));
            }
            if (!t.mate && seen.alive) {
                ++enemies;
                double cost = t.distance + (t.hidden ? 1200. : 0.) - (t.armed ? 0. : 800.);
                if (cost < best) {
                    best = cost;
                    focus = count;
                }
            }
            ++count;
        }
        if (now >= spinUntil) {
            spin = -spin;
            spinUntil = now + 9 + ((self.x * 7 + self.y * 3 + now * 11) % 9);
        }
        goal = post;
        if (disc.st == D_GROUND && !board.pit(pos(disc), now + 5))
            goal = pos(disc);
        else if (focus >= 0 && held && !targets[focus].armed)
            goal = targets[focus].origin;
    }

    static constexpr int Look = 8; // 常规走位的预测步数
    struct Route {
        V p[H + 1]{};
        Action action;
        int lock = 0;
        int pickup = H + 1;
        bool blocked = false, disarmedEnemy = false;
        bool valid = true;
        double value = 0;
    };
    // 推算实际起步、滑行、冲刺落地和收势。可以改向的未来跑步撞坑时
    // 提前减速，已锁定的动作则不可把中途取消当作安全出口。
    Route run(int kind, const Motion& move) const {
        Route r;
        r.action = kind == A_DASH ? act({}, kind, move.input) : act(move.input, kind);
        const Action& a = r.action;
        r.p[0] = self;
        Body b{self, speed};

        i64 rush = c.dash_pre + c.dash_t + c.dash_post;
        int slow = a.act == A_THROW    ? int(c.throw_pre + c.throw_post)
                   : me.st == S_THROW  ? int(me.timer + c.throw_post)
                   : me.st == S_THROWN ? int(me.timer)
                                       : 0;
        if (a.act == A_DASH) r.lock = int(rush);
        if (a.act == A_MELEE) r.lock = int(held ? c.slash_pre + c.slash_post : c.kick_pre + c.kick_post);
        if (a.act == A_RECALL) r.lock = int(me.st == S_RECALL ? me.timer : c.recall_pre);
        int horizon = min(H, max(Look, r.lock));
        // 移动或近战会中止引导，镖立即落回地面，当步就能重新捡起。
        bool ground = a.act != A_RECALL && (disc.st == D_GROUND || disc.st == D_RISE);
        bool brake = false;
        for (int i = 0; i < horizon; ++i) {
            const auto& ph = board.at(now + i);
            bool airborne = false;
            Body prev = b;
            if (a.act == A_DASH && i >= c.dash_pre && i < c.dash_pre + c.dash_t) {
                airborne = i + 1 != c.dash_pre + c.dash_t;
                b.rush(move.dash, c, ph, !airborne);
            } else {
                b.walk((i < r.lock || brake || kind == A_DASH) ? V{} : i < slow ? move.slow : move.full, c, ph);
            }
            if (!airborne && board.pit(b.p, now + i)) {
                if (i == 0 || i < r.lock) {
                    r.valid = false;
                    r.value = -1e7 + 100 * i;
                    return r;
                }
                if (!brake) r.value -= i == 1 ? 65 : 28. / i;
                b = prev;
                b.walk({}, c, ph);
                if (board.pit(b.p, now + i)) {
                    if (i == 1) {
                        r.valid = false;
                        r.value = -1e6;
                        return r;
                    }
                    // 退回上一步也会塌，尽早换方向或冲刺离开。
                    if (i <= 5 && board.pit(prev.p, now + i)) r.value -= 1230. / i;
                    r.value -= 350. / i;
                    b = prev;
                }
                brake = true;
            }
            if (ground && (b.p - pos(disc)).norm2() <= c.pick_r * c.pick_r)
                r.pickup = min(r.pickup, i + 1);
            r.p[i + 1] = b.p;
        }
        for (int i = horizon + 1; i <= H; ++i) r.p[i] = b.p;
        return r;
    }

    // 推演未被观察到的出手。敌人决定方向时所见的我，比此刻再早
    // 一个观测周期。每个可能的出手时间分别尝试直瞄和两种提前量。
    struct Lane {
        V a, b;
        double weight;
        int step;
    };
    Lane lane[MAXP * (MAX_DELAY + 2) * 3 * Look];
    int laneCount = 0;
    void prepareLanes() {
        laneCount = 0;
        for (int j = 0; j < count; ++j) {
            const Target& e = targets[j];
            if (e.mate || !e.armed || !e.player.alive || e.distance > c.range + 800 || e.ready > 1) continue;
            // 只防备可能出手的时刻。刚结束硬直或刚接回镖时，不能倒推出更早的投掷。
            int earliest = e.ready ? e.ready : int(canShootSince[e.id] - now);
            for (int launch = earliest; launch <= 1; ++launch) {
                i64 when = max(0LL, now + launch - c.delay);
                const auto& h = past(when);
                if (h.time != when) continue;
                V src = e.origin + e.motion * min(0LL, i64(launch) + 1);
                V seen = pos(h.player);
                double hidden = board.cell(seen, when) == C_GRASS && h.player.expose == 0 &&
                                        (h.dart.st == D_HAND || h.dart.st == D_GROUND) &&
                                        (seen - src).len() > c.see_r
                                    ? .2
                                    : 1.;
                V v = vel(h.player);
                for (int b = 0; b < 3; ++b) {
                    if (b && v.norm2() < 2500) continue;
                    V target = seen + v * (b == 1 ? 4 : b == 2 ? 8 : 0);
                    V u = (target - src).scaled();
                    double w = (b == 0 ? (v.norm2() < 2500 ? 27. : 15.) : b == 1 ? 9. : 8.) * hidden;
                    if (launch >= 0) w *= .74;
                    V p = src;
                    Dart d;
                    d.st = D_OUT;
                    for (int i = launch + int(c.throw_pre); i < Look; ++i) {
                        i64 step = dart_step_len(c, d);
                        ++d.age;
                        V q = p + V{rdiv(u.x * step, UNIT), rdiv(u.y * step, UNIT)};
                        i64 hx, hy;
                        bool hit = board.at(now + i).ray(p, q, hx, hy);
                        if (hit) q = {hx, hy};
                        if (i >= 0 && (q - self).len() < radius + 1700 + c.run_v * (i + 1)) {
                            double scale = 1 - sat((i - (launch + c.delay + 1)) * .31);
                            lane[laneCount++] = {p, q, w * (.25 + .75 * scale), i};
                        }
                        if (hit) break;
                        p = q;
                    }
                }
            }
        }
    }
    double exposed(const Route& r) const {
        double risk = 0;
        for (int i = 0; i < laneCount; ++i) {
            const Lane& z = lane[i];
            V a = z.a - r.p[z.step], b = z.b - r.p[z.step + 1];
            double bound = sq(radius + 960);
            double miss = segment2(a, b);
            if (miss < bound) risk += z.weight * sq(sat(1. - miss / bound));
        }
        return risk;
    }
    bool canBlock(const Route& r, int i, const Flight& f) const {
        if (!held || !c.block || r.action.act != A_MELEE || i + 1 != c.slash_pre) return false;
        V aim{r.action.ax, r.action.ay};
        V u = f.start[i] - r.p[i + 1];
        V unit;
        scale_to(aim.x, aim.y, UNIT, unit.x, unit.y);
        return u.norm2() <= c.slash_reach * c.slash_reach && unit.dot(u) >= c.block_cos * ilen(u.x, u.y) &&
               !board.at(now + i).blocks(r.p[i + 1], f.start[i]);
    }
    // 已经看见的来镖越近，伤害代价越大。短期内已经来不及改向
    // 的轨迹优先级高于争抢位置、捡镖、进攻等收益。
    double danger(Route& r, const Target& e) const {
        const Flight& f = e.blade;
        double cost = 0;
        for (int i = f.first; i < f.last; ++i) {
            if (canBlock(r, i, f)) {
                // 拦同伴的镖可以保命，但不把拆掉友军进攻算成收益。
                r.blocked = true;
                if (!e.mate) r.disarmedEnemy = true;
                break;
            }
            V a = f.start[i] - r.p[i], b = f.end[i] - r.p[i + 1];
            double d2 = segment2(a, b);
            int react = max(0, i - max(1, r.lock));
            if (d2 <= radius * radius) {
                if (i == 0) return 96000. - 20 * std::sqrt(max(0., d2));
                if (i < r.lock) return 36000. / (1. + .4 * i);
                return max(cost, 11500. / (1 + react * react * react));
            }
            if (d2 < sq(radius + 580)) {
                double margin = std::sqrt(max(0., d2)) - radius;
                if (e.dart.st == D_BACK || e.dart.st == D_CALL || e.dart.st == D_RISE)
                    cost = max(cost, 300 * sq(sat(1 - margin / 580.)) / (1 + react));
                cost = max(cost, 95 * sq(sat(1 - margin / 580.)) / (1 + react));
            }
        }
        return cost;
    }
    // 既计算近身风险也计算对手空手窗口。四人局不为追一个目标
    // 跑入另一个人的射程，友军的镖也必须躲。
    double spacing(const Route& r, int j) const {
        const Target& e = targets[j];
        if (!e.player.alive) return 0;
        double d0 = e.distance;
        V end = r.p[6] - e.path[0].point[6];
        double d = end.len();
        double closeDist = min((r.p[2] - e.path[0].point[2]).len(), (r.p[4] - e.path[0].point[4]).len());
        if (e.mate) return -45 * sat((2150 - min(d, closeDist)) / 1350.);
        bool armed = e.armed || (e.dart.st == D_GROUND && (e.origin - pos(e.dart)).len() < 1850) ||
                     ((e.dart.st == D_BACK || e.dart.st == D_CALL) && (e.origin - pos(e.dart)).len() < 3300);
        bool ours = (held && r.action.act != A_THROW) || r.pickup <= 5;
        double score = 0;
        if (armed && e.ready <= 3) {
            score -= 145 * sat((2700 - closeDist) / 1750.);
            score -= (ours ? 87 : 117) * sat((4760 - d) / 2400.);
            score -= 64 * sat((4270 - (r.p[4] - e.origin).len()) / 1980.);
            if (enemies > 1) score -= 47 * sat((6050 - d) / 2400.);
            if (r.lock >= 5 && d0 < 5400) score -= 38;
        } else if (!armed && e.ready <= 2 && r.action.act != A_MELEE) {
            score -= 36 * sat((1760 - closeDist) / 850.);
        }
        if (min(d, closeDist) < 1250 && r.action.act != A_MELEE) score -= 48;
        if (j != focus) return score;
        double ideal = ours ? (armed ? 5510 : 3030) : (armed ? 6800 : 4360);
        if (e.hidden) ideal = 4160;
        if (enemies > 1 && c.mode == M_FFA) ideal += armed ? 1210 : 565;
        score += ((armed ? .017 : .026) * (abs(d0 - ideal) - abs(d - ideal)));
        if (armed) {
            V lateral = (self - e.origin).perp().scaled(spin * 1000);
            double drift = (r.p[5] - self).dot(lateral) * .001;
            score += .015 * abs(drift) + .006 * drift;
            score += .032 * abs((r.p[2] - self).dot(lateral) * .001) * sat((7100 - d0) / 2400.);
            if (!ours && board.at(now + 5).blocks(r.p[5], e.path[0].point[5])) score += 15;
        }
        if (!armed && ours && !board.at(now + 5).blocks(r.p[5], e.path[0].point[5])) score += 12;
        return score;
    }
    // 走位会改变回旋镖的归途。把敌人留在自己和镖之间，路上若有墙，
    // 则优先找能接回镖的位置。去程与当前走位无关，不算额外收益。
    double returning(Route& r) const {
        if (!dart_flying(disc.st)) return 0;
        if (disc.st == D_OUT && disc.left > 3900) return 0;
        Flight f = fly(disc, r.p);
        if (f.last <= f.first) return 0;
        int first = 0;
        if (disc.st == D_OUT) {
            Dart z = disc;
            while (first < H && z.left > 0) {
                z.left -= dart_step_len(c, z);
                ++z.age;
                ++first;
            }
            first += int(c.dart_hang);
        }
        if (first >= f.last) return 0;
        int last = f.last;
        double value = 0;
        if (segment2(f.start[last - 1] - r.p[last - 1], f.end[last - 1] - r.p[last]) <= sq(c.catch_r)) {
            r.pickup = last;
            value += 39 - 2.6 * last;
        } else if (last < H)
            value -= 32;
        for (int j = 0; j < count; ++j) {
            const auto& e = targets[j];
            if (!e.player.alive || e.distance > c.range + 2300) continue;
            double gain = 0;
            for (const auto& tr : e.path) {
                double best = 0;
                for (int i = first; i < last; ++i) {
                    double dist = segment2(f.start[i] - tr.point[i], f.end[i] - tr.point[i + 1]);
                    double reach = radius + 320. + 45. * i;
                    if (dist < sq(reach)) {
                        double edge = sat((reach - std::sqrt(std::max(0., dist))) / (reach - radius * .69));
                        best = max(best, edge * (1 - .04 * i));
                    }
                }
                gain += tr.w * best;
            }
            value += (e.mate ? -290. : 151.) * gain / e.weight;
        }
        return value;
    }
    void evaluate(Route& r, double bestSoFar = -1e20) const {
        if (!r.valid) return;
        V q = r.p[6], end = r.p[Look];
        const int kind = int(r.action.act);
        double& v = r.value;
        v += returning(r);
        for (int j = 0; j < count; ++j) {
            v -= danger(r, targets[j]);
            v += spacing(r, j);
        }
        if (r.disarmedEnemy) v += 185;
        // 团队赛按幸存人数判胜。末轮塌陷前让队员提前分散到能站稳的位置。
        if (c.mode == M_TEAM && !board.fall.empty()) {
            i64 last = board.fall.back();
            double urgency = sat((now - last + 55.) / 35.);
            if (urgency > 0) {
                double advance = (self - post).len() - (r.p[4] - post).len();
                double stable = board.room(r.p[4], last) + .5 * board.room(r.p[2], last);
                v += urgency * (.42 * advance + 180 * stable);
            }
        }
        if (enemies > 1 && c.mode == M_FFA) {
            // 多人局尽量留在交战区边缘，避免从两名持镖对手中间穿过。
            int pairs = 0;
            for (int j = 0; j < count; ++j) {
                const auto& a = targets[j];
                if (!a.armed || !a.player.alive) continue;
                V delta = a.origin - q;
                if (delta.norm2() > sq(7100)) continue;
                if (j != focus) v -= 52 * sat((7260 - delta.len()) / 2800.);
                for (int k = 0; k < j; ++k) {
                    const auto& b = targets[k];
                    if (!b.armed || !b.player.alive) continue;
                    V side = b.origin - q;
                    if (side.norm2() < sq(7100) && side.dot(delta) < 0) ++pairs;
                }
            }
            v -= 24 * pairs;
            if (kind == A_MELEE && r.blocked && pairs) v -= 76;
        }
        i64 life = board.remaining(end, now + Look);
        i64 timeLeft = board.remaining(self, now);
        double central = .008 + .010 * sat((now - c.col_start + 55) / 90.);
        if (timeLeft < 42) central += .032 * sat(1. - timeLeft / 42.);
        v += ((self - board.center).len() - (end - board.center).len()) * central;
        v += 67 * board.room(q, now + 10) + 28 * board.room(r.p[2], now + 3);
        v += board.cell(q, now + 6) == C_GRASS && !me.expose && held
                 ? (c.mode == M_FFA && enemies > 1 ? 28 : 11)
                 : 0;
        v -= 90 * sat(1. - life / 24.) + 225 * sat(1. - life / 7.);
        if (board.pit(r.p[2], now + 3) && kind != A_DASH) v -= 90;
        if (kind == A_DASH) {
            v -= 80;
            if (r.pickup <= Look) v += 12;
            for (int j = 0; j < count; ++j) {
                const auto& e = targets[j];
                if (e.mate || !e.player.alive) continue;
                double near = min(e.distance, min((e.origin - end).len(), (e.path[0].point[Look] - end).len()));
                if (e.armed || e.dart.st == D_CALL || e.dart.st == D_BACK)
                    v -= 75 + 120 * sat((7350. - near) / 2500.);
                else if (near < 2800)
                    v -= 56;
            }
            if (!r.action.ax && !r.action.ay) v -= 1000;
        }
        if (disc.st == D_GROUND || disc.st == D_RISE) {
            // 单挑时保持更大的召回安全距离。多人局优先尽快恢复格挡能力。
            bool duel = c.mode == M_DUEL;
            double before = (pos(disc) - self).len();
            if (kind == A_RECALL) {
                double safe = 1;
                for (int j = 0; j < count; ++j) {
                    const auto& e = targets[j];
                    if (!e.player.alive || e.mate) continue;
                    double nearRange = duel ? (e.armed ? 6600. : 4550.) : (e.armed ? 6120. : 3280.);
                    if (board.at(now).blocks(self, e.origin)) nearRange *= .66;
                    safe = min(safe, sat((e.distance - nearRange + 1400) / 2100.));
                }
                v += duel ? 243 * safe - 100 + min(80., before * .016)
                          : 235 * safe - 61 + min(103., before * .017);
                if (before < 2650 && !board.pit(pos(disc), now + 6)) v -= 85;
                if (me.st == S_RECALL) {
                    i64 elapsed = c.recall_pre - me.timer;
                    v += duel ? 50 + 5 * elapsed : 95 + 9 * elapsed;
                }
            } else if (r.pickup <= Look) {
                // 越早重新持镖，越早能格挡和反击。
                v += duel ? 120 - 11 * r.pickup : 250 - 21 * r.pickup;
            } else {
                double progress = before - (end - pos(disc)).len();
                v += (duel || board.pit(pos(disc), now + Look) ? .027 : .055) * progress;
            }
        }
        if (kind == A_NONE) v += .000009 * (r.p[3] - self).dot(speed);
        // 未知来镖只会扣分。已经落后的路线不必再逐条扫射线。
        if (v > bestSoFar) v -= (c.mode == M_TEAM ? .63 : 1.035) * exposed(r);
    }

    // 瞄准起点是蓄势末尾的出镖位置。先合并正反两个视角的方向分数，
    // 再剔除被墙、队友或另一把镖截住的方向。分数只用来排序。
    struct Shot {
        V aim;
        double value = -1e6;
    };
    Shot shootAt(const Route& r, const Target& e) const {
        Shot best;
        int start = int(c.throw_pre);
        if (start >= H || e.mate || !e.player.alive || e.distance > c.range + 1250) return best;
        V from = r.p[start];
        double dist = (e.origin - from).len();
        if (dist < 1) return best;
        double reach[H + 1]{};
        Dart dart;
        dart.st = D_OUT;
        int last = H;
        for (int i = start; i < H; ++i) {
            dart.age = i - start;
            reach[i + 1] = min(double(c.range), reach[i] + dart_step_len(c, dart));
            if (reach[i + 1] >= c.range) {
                last = i + 1;
                break;
            }
        }
        V origin = pos(e.seen);
        V axis = (origin - from).scaled();
        if (!axis.norm2()) return best;
        double votes[Sample::Bins]{};
        Sample features;
        features.build(board, now, from, self, pos(past(old).player), pos(past(max(0LL, old - c.delay)).player),
                       e.seen, e.seenD, e.previous, n > 2);
        aim::observe(features, 1, votes);
        features.mirror();
        aim::observe(features, -1, votes);
        double threshold = e.armed ? .88 : .52;
        if (dist > 4500) threshold += sat((dist - 4500) / 2600.) * (e.armed ? .27 : .17);
        if (e.ready > 2 || e.player.st == S_STUN) threshold -= (c.mode == M_FFA ? .285 : .23);
        if (e.seen.st == S_DASH || e.seen.st == S_KICK || e.seen.st == S_SLASH) threshold -= .11;
        threshold -= .21 * sat((3850. - dist) / 1300.);
        if (dist < 2250) threshold -= .11;
        if (e.hidden) threshold += .11;
        if (c.mode == M_FFA && !e.hidden && e.armed && e.ready < 3) {
            threshold -= .36 * sat((3510 - dist) / 1230.);
        }
        if (e.dart.st == D_GROUND && (e.origin - pos(e.dart)).len() > 1600) threshold -= .025;
        if (enemies > 1 && c.mode == M_FFA) {
            threshold -= .045;
            for (int j = 0; j < count; ++j) {
                const auto& p = targets[j];
                if (p.id != e.id && p.player.alive && p.armed)
                    threshold += .20 * sat((6200 - p.distance) / 1900.);
            }
        }
        for (int k = -Sample::Mid; k <= Sample::Mid; ++k) {
            double prob = votes[k + Sample::Mid];
            double value = (c.mode == M_FFA ? 260 : 220) * (prob - threshold);
            if (value <= best.value || value < -5) continue;
            double alpha = Sample::Delta * k;
            V direction = axis.turned(std::cos(alpha), std::sin(alpha)).scaled();
            double maxReach = c.range;
            V end = from + direction.scaled(min(double(c.range), dist + 2400));
            i64 hx, hy;
            if (board.at(now + start).ray(from, end, hx, hy)) {
                maxReach = (V{hx, hy} - from).len();
                value -= 215 * sat((dist - maxReach - 100) / 1950.);
                if (value <= best.value || value < -5) continue;
            }
            for (int j = 0; j < count; ++j) {
                const auto& other = targets[j];
                if (other.mate && other.player.alive) {
                    for (int i = start; i < last && reach[i] < maxReach; ++i) {
                        V a = from + direction.scaled(reach[i]) - other.path[0].point[i];
                        V b = from + direction.scaled(reach[i + 1]) - other.path[0].point[i + 1];
                        if (segment2(a, b) < sq(radius + 590)) {
                            value -= 1000;
                            break;
                        }
                    }
                }
                if (!c.clash) continue;
                const Flight& f = other.blade;
                for (int i = start; i < last && reach[i] < min(dist - 340, maxReach); ++i) {
                    if (!f.touches(i)) continue;
                    V a = from + direction.scaled(reach[i]) - f.start[i];
                    V b = from + direction.scaled(reach[i + 1]) - f.end[i];
                    if (a.norm2() > sq(2 * c.dart_r) && segment2(a, b) <= sq(2 * c.dart_r)) {
                        value -= 94;
                        break;
                    }
                }
            }
            if (value > best.value) best = {direction, value};
        }
        return best;
    }
    // 挥砍检查扇形。空手踢按硬直期间逐步衰减的速度，推算对方最终
    // 是否落坑。对方滑行途中的坑不计入收益。
    double strike(const Route& r, V dir) const {
        int frame = int(held ? c.slash_pre : c.kick_pre);
        if (frame < 1 || frame > H) return -1e6;
        i64 reach = held ? c.slash_reach : c.kick_reach;
        i64 cosine = held ? c.slash_cos : c.kick_cos;
        V unit;
        scale_to(dir.x, dir.y, UNIT, unit.x, unit.y);
        V from = r.p[frame];
        double value = 0;
        for (int j = 0; j < count; ++j) {
            const Target& e = targets[j];
            if (!e.player.alive || (pos(e.seen) - self).norm2() > sq(7300)) continue;
            // 目标持续站在范围外时，不要反复对着预测中的前冲位置挥空。
            if (!e.mate && !e.hidden && old >= 8 && (e.origin - from).norm2() > reach * reach &&
                (e.origin - e.previous[2]).norm2() < sq(80) && (e.origin - e.previous[1]).norm2() < sq(80) &&
                e.motion.norm2() < sq(40))
                continue;
            if (!held) {
                // 滑行结束后的第一步仍免踢。
                if (e.player.st == S_STUN && frame <= e.player.timer + 1) continue;
                if (e.player.st == S_FREE && e.player.timer && frame == 1) continue;
            }
            double amount = 0;
            for (const auto& tr : e.path) {
                V z = tr.point[frame] - from;
                if (z.norm2() > reach * reach) continue;
                i64 len = ilen(z.x, z.y);
                if (len > c.body_r && z.dot(unit) < cosine * len) continue;
                if (board.at(now + frame - 1).blocks(from, tr.point[frame])) continue;
                // 四人战有击杀分，提高有把握的近战收益。
                double points = c.mode == M_FFA ? (held ? 515. : 165.) : (held ? 285. : 145.);
                if (!held) {
                    V knock;
                    if (!scale_to(z.x, z.y, c.kick_v, knock.x, knock.y))
                        scale_to(unit.x, unit.y, c.kick_v, knock.x, knock.y);
                    Body victim{tr.point[frame], knock};
                    for (int k = 0; k < c.kick_stun; ++k) {
                        victim.move(c, board.at(now + frame + k));
                        victim.v = {rdiv(victim.v.x * c.kick_keep, UNIT), rdiv(victim.v.y * c.kick_keep, UNIT)};
                    }
                    if (board.pit(victim.p, now + frame + c.kick_stun - 1)) points += 145;
                }
                amount += points * tr.w;
            }
            value += (e.mate ? -3. : 1.) * amount / e.weight;
        }
        return value;
    }
    // 先选走位，再与格挡、近身反击及投掷比较。所有动作共用同一套
    // 落脚和伤害判定。投掷方向与移动方向无关，只给最安全的出手路线瞄准。
    Action search() {
        bool free = me.st == S_FREE || me.st == S_RECALL;
        bool dashSwing =
            c.dash_slash && me.st == S_DASH && me.timer > c.dash_post && me.timer <= c.dash_post + c.dash_t;
        if (!free && me.st != S_THROW && me.st != S_THROWN && !dashSwing) return {};
        prepareLanes();
        Route best;
        best.value = -1e20;
        auto offer = [&](const Route& r) {
            if (r.value > best.value) best = r;
        };
        if (!dashSwing) {
            Motion towards((goal - self).scaled(), c);
            auto consider = [&](const Motion& dir, int kind) {
                // 引导时原地空指令等价于继续召回，只评估一次。
                if (kind == A_NONE && me.st == S_RECALL && !dir.input.norm2()) return;
                Route r = run(kind, dir);
                evaluate(r, best.value);
                offer(r);
            };
            consider({}, A_NONE);
            consider(towards, A_NONE);
            for (const Motion& dir : dirs) consider(dir, A_NONE);
            // 高代价的冲刺只在被逼到边缘、需要抢镖、或走路已经不安全时展开。
            if (free && me.cd == 0 &&
                (best.value < 42 || board.remaining(self, now) < 14 || disc.st == D_GROUND ||
                 disc.st == D_RISE || disc.st == D_BACK || disc.st == D_CALL)) {
                for (const Motion& dir : dirs) consider(dir, A_DASH);
                if ((goal - self).norm2() > 0) consider(towards, A_DASH);
            }
            if (free && (disc.st == D_GROUND || disc.st == D_RISE) && c.recall) consider({}, A_RECALL);
        } else {
            // 冲刺途中唯一可改的决定是是否立刻接近战。
            best.value = 0;
        }
        if (free || dashSwing) {
            Route base = run(A_MELEE, {});
            if (base.valid) {
                int index = int(held ? c.slash_pre : c.kick_pre) - 1;
                auto hit = [&](V aim) {
                    if (!aim.norm2()) return;
                    Route r = base;
                    aim = aim.scaled();
                    r.action.ax = aim.x;
                    r.action.ay = aim.y;
                    evaluate(r);
                    double reward = strike(r, aim);
                    double cutoff = held ? (c.mode == M_FFA ? 142. : 86.) : 95.;
                    if (!r.blocked && reward < cutoff) return;
                    if (dashSwing) r.value = min(0., r.value);
                    r.value += reward - (r.blocked ? 0 : held ? 42 : 25);
                    offer(r);
                };
                if (index >= 0 && index < H)
                    for (int j = 0; j < count; ++j) {
                        const auto& e = targets[j];
                        if (!e.mate && e.player.alive && e.distance < 4200) {
                            hit(e.path[0].point[index + 1] - base.p[index + 1]);
                            hit(e.origin - base.p[index + 1]);
                        }
                        if (held && c.block && e.blade.touches(index))
                            hit(e.blade.start[index] - base.p[index + 1]);
                    }
            }
        }
        if (free && held && focus >= 0 && targets[focus].distance < c.range + 1500) {
            Route throwMove;
            throwMove.value = -1e20;
            for (int i = 0; i < Angles; i += 2) {
                Route r = run(A_THROW, dirs[i]);
                evaluate(r, throwMove.value);
                if (r.value > throwMove.value) throwMove = r;
            }
            if (throwMove.valid && throwMove.value + 240 > best.value) {
                for (int j = 0; j < count; ++j) {
                    Shot shot = shootAt(throwMove, targets[j]);
                    if (shot.value < 0) continue;
                    Route r = throwMove;
                    r.action.ax = shot.aim.x;
                    r.action.ay = shot.aim.y;
                    r.value += shot.value;
                    offer(r);
                }
            }
        }
        return best.action;
    }
    Action decide(const Obs& o) {
        if (!o.me().alive) return {};
        assess(info(), o);
        Action a = search();
        past(now).issued = a;
        return a;
    }
};

// 方向评分网络。训练标签来自本地对局中各个角度与实际走位的最近距离。
// 每个矩阵的最后一行是偏置，推理只用单精度乘加和 ReLU。
namespace aim {
// clang-format off
static constexpr signed char layer0[61][64] = {
    {30,-36,-126,-50,-1,11,-126,-126,-43,40,10,126,32,-108,-126,126,83,-34,-61,31,24,71,40,-53,117,-15,126,67,-20,-126,16,26,-63,7,27,3,9,-52,88,-76,-29,-108,-40,-126,70,63,-126,-83,-73,-7,2,-59,-59,-43,2,47,-120,47,49,26,28,-10,-16,-102},
    {-26,6,-53,-60,0,-5,-7,-11,-10,-46,-5,-33,-9,5,9,33,24,-18,-36,33,-9,-73,0,0,16,-5,-3,13,24,-21,-15,2,0,20,8,-107,-126,24,24,-46,18,-33,-4,21,-15,2,-22,-37,12,16,-9,-56,-31,-47,-14,3,96,1,-16,-33,-31,-9,-6,2},
    {13,-30,-21,-86,-82,7,5,-10,55,46,-126,-103,-126,24,125,67,-13,32,-46,0,-39,45,-17,-62,126,10,5,53,-41,7,64,-14,-126,-96,40,66,-6,38,60,49,-42,-50,26,89,126,39,-20,-15,-101,14,-20,39,4,63,2,-42,-71,44,0,110,-35,-33,126,63},
    {-5,19,-22,53,-18,-11,-40,17,-64,2,-7,-7,-15,20,26,8,-38,6,48,-5,-49,23,-21,6,-3,6,5,10,54,-13,-2,-19,-10,-7,-8,-13,28,24,52,-12,-23,20,21,-28,16,25,-10,50,-24,-30,23,1,-32,-3,-3,-13,-58,27,-21,13,-6,45,10,-56},
    {22,-43,19,-57,33,16,-22,-74,-13,-9,-18,17,-12,-4,-8,20,-35,-26,-68,-16,0,8,22,-22,-37,-7,-26,-97,-7,20,-22,-21,-6,-9,15,-73,-43,22,80,-9,37,-6,-50,-4,-46,-7,45,42,65,-10,-5,3,-32,18,-6,40,14,-54,-97,-35,44,-29,-4,-6},
    {-78,-126,22,-86,2,18,-75,-112,-107,-23,-48,-32,6,-18,44,-84,-109,-126,0,60,96,-32,44,-126,-67,-53,31,21,-48,59,-61,-16,-99,-52,48,-63,-14,-96,-92,-35,-14,-126,-126,-50,-48,7,102,-110,54,-50,3,-126,-59,-33,-126,80,94,-126,27,-56,-124,-18,5,38},
    {58,0,-115,79,86,22,97,90,48,-76,-61,45,69,-126,25,98,82,-10,-6,53,-83,51,22,18,-102,62,-121,56,-28,-48,-49,41,-123,126,11,74,59,5,77,-48,124,55,-2,85,-72,-126,22,10,-100,51,1,-95,-103,81,-40,13,-27,36,-5,-72,29,16,-56,-66},
    {0,-9,92,-23,26,-25,-8,32,32,46,-16,16,-43,55,-29,-60,-24,8,-48,-27,-97,53,-40,18,-8,-11,29,-69,-61,-17,10,-5,24,15,-14,92,28,-2,97,34,-5,-20,-55,-11,39,12,-30,25,28,10,-126,56,111,21,-6,29,18,-63,-34,24,126,-120,16,57},
    {29,-41,-48,-40,14,-5,-45,-27,7,47,-21,19,52,10,6,48,11,5,-101,32,-46,30,8,-51,0,27,-11,-126,-51,5,-14,-69,24,42,-20,-18,-18,-36,35,-66,75,-46,-77,-47,-48,12,6,19,62,-55,-21,15,47,-3,-48,124,73,-97,-126,-27,-17,-48,-1,22},
    {-37,10,-18,-54,-13,31,-43,-49,-40,-35,9,-1,6,-26,5,37,40,-12,6,16,126,73,38,6,-19,-19,-27,-126,-18,21,-13,-3,-15,-6,-13,-11,-26,36,-9,-48,5,-11,25,19,-100,-48,42,63,8,-11,-33,11,-63,-55,15,19,-43,55,-109,-24,-3,-70,-3,-52},
    {-101,-23,95,35,-126,7,-13,50,-106,-126,1,24,-4,18,30,40,21,-25,88,24,-20,56,-10,-60,111,-77,0,8,-24,-2,15,-5,-30,-19,-22,-65,-23,28,53,17,-55,55,-7,-99,29,18,-17,25,-17,-16,-7,-56,-17,-109,0,61,34,53,39,15,-76,7,14,-126},
    {-1,-13,-15,-9,-6,-8,19,-13,-14,12,-16,8,14,24,23,1,17,20,-9,-26,-123,15,-9,3,-9,-17,13,-4,43,-25,12,-18,-8,-9,12,-9,46,-21,-28,9,-19,0,5,32,-21,29,-23,-1,-11,-11,-3,-18,41,6,0,-3,-18,51,-29,7,8,2,6,-13},
    {-3,7,-11,-16,-35,3,10,18,22,17,3,-6,-86,33,40,-7,-30,-10,11,9,-35,15,-2,-14,22,-62,-10,-14,-11,-8,14,10,-30,22,-25,-18,34,3,-35,-23,-23,-18,40,-23,34,6,-29,39,0,-12,-21,8,4,-9,-13,-20,46,-1,-9,19,9,-37,16,43},
    {-126,-10,34,51,-16,1,-1,-24,-48,-87,16,11,-4,25,11,7,-38,-1,21,7,-37,-48,-11,49,-10,10,-6,-57,67,0,-9,18,-7,-53,88,-126,-26,4,-21,-2,-3,-8,-57,43,-42,11,18,53,-26,23,59,-2,28,-64,22,28,-98,-9,28,-43,-23,81,1,-103},
    {-32,20,14,51,47,8,-35,33,27,5,10,1,-11,12,4,-20,-8,-5,-44,12,-31,-4,2,-30,-20,5,2,4,26,8,14,10,-16,31,-28,41,31,-12,26,-15,7,8,0,12,-8,5,-26,-20,28,17,9,26,-23,-8,-2,9,-7,13,5,10,3,0,9,-53},
    {-18,20,-6,70,1,3,-17,59,12,-18,5,-5,-29,32,24,-23,-6,17,-7,18,-30,17,-3,-1,54,-14,-17,-18,-20,-10,10,-66,-18,39,-37,4,48,-30,-3,-15,-12,17,13,24,57,25,-31,20,2,-6,-63,-18,-54,-8,9,30,-2,-1,8,1,26,-126,17,-19},
    {11,-7,46,-39,-9,-2,-7,9,4,3,-19,8,47,27,-15,72,15,7,18,7,2,-1,-8,0,-38,-25,2,11,-2,-14,-3,13,25,-15,-18,16,-3,-2,126,3,9,-12,6,-85,-12,-15,0,-44,-11,3,-8,1,-2,-6,6,12,27,33,-22,-3,18,-19,-3,51},
    {-26,23,23,-12,5,-9,23,-79,-18,4,2,27,15,-1,-33,-4,-17,6,11,126,1,-18,-11,-3,-59,16,11,-8,27,11,-3,27,-1,-40,2,36,9,-13,-83,-1,-97,9,-4,-14,30,-6,-27,126,-25,2,1,17,-30,6,-7,-21,57,-5,-9,19,102,0,13,-64},
    {-5,-5,-59,21,2,0,-17,1,47,73,7,-8,95,-9,-13,-3,79,-6,96,52,-107,59,9,3,-19,17,6,-55,26,-9,-3,-30,4,3,-19,11,3,9,-48,-44,57,-41,10,-45,-23,-35,-58,-33,-56,27,-4,-31,86,-14,-24,126,-29,-71,-51,2,-49,-2,-13,13},
    {19,26,52,39,74,126,-60,43,-37,3,0,33,69,75,11,2,-126,-52,-126,2,18,4,-126,-72,-10,12,8,12,-52,34,-13,43,6,8,-5,-7,-7,11,88,15,38,-3,1,5,-13,15,-88,53,-126,-13,2,0,47,-48,67,-11,118,-27,35,7,-40,-12,-31,-12},
    {-13,-8,3,-27,-8,0,0,8,-29,26,26,21,-9,-18,-36,1,-9,-16,-4,4,6,-30,3,-13,13,-5,11,4,-22,7,-5,6,-16,-16,126,56,4,8,6,28,24,14,19,-6,6,5,6,-12,-10,24,-8,0,-25,25,2,-10,0,-33,3,-4,2,14,2,-86},
    {3,1,5,3,9,5,-16,15,-16,16,14,5,12,-5,0,-5,8,10,3,4,0,16,1,7,-48,-25,1,0,126,1,4,60,-3,19,6,-24,-3,4,1,-1,-1,28,4,-11,11,-14,-11,3,42,-5,-76,-4,-9,-16,-52,-21,-115,4,-4,1,9,93,2,22},
    {-14,-14,-13,-47,33,-2,-24,40,22,-43,-56,9,12,-36,-39,12,8,-31,-16,3,3,-14,4,-43,32,26,14,5,-87,12,1,6,-45,-12,-101,46,3,42,10,2,-6,-4,-21,-30,-7,1,12,-20,-19,6,-67,6,31,-28,-38,-27,92,-2,-9,2,-5,-94,12,-31},
    {-26,8,16,-2,10,0,-4,-3,-9,-46,31,26,3,8,-10,-2,-37,-11,-40,5,-1,-37,1,16,8,-10,20,-13,-21,16,-3,14,12,-7,-7,3,-1,36,10,28,20,43,-7,-54,-7,6,17,-18,3,-5,3,11,-45,-25,-12,19,1,36,-7,1,-2,3,19,-57},
    {30,13,-28,8,19,7,-23,-12,30,9,0,-8,-2,-3,-9,-1,40,33,0,10,-4,-30,-3,98,-5,-47,-2,-46,-5,18,-7,26,-27,5,-16,-80,10,6,46,-58,49,11,6,-30,-25,-1,11,39,-29,-28,-6,-19,50,-17,5,9,-126,-15,23,19,-23,13,-1,41},
    {-5,13,-10,-28,-43,-2,-23,-18,-17,16,-37,-8,-27,16,-2,22,-8,5,4,-6,-2,-28,-4,-12,4,-14,-8,-29,-46,-10,-8,-11,-7,-17,-68,-11,-6,17,-25,-18,-58,1,5,5,-4,24,-6,16,6,-21,-2,-35,-48,-17,-7,8,2,-10,-8,-15,-46,-99,7,-8},
    {-1,9,10,10,-4,2,5,25,-2,-12,-6,16,13,13,-1,2,-2,-10,31,8,6,-17,-3,9,-8,0,-13,-4,22,4,2,2,7,-1,7,10,2,-3,61,7,16,16,5,-24,15,1,2,-37,11,-1,0,3,-17,-10,5,-1,5,13,-26,1,27,2,2,-28},
    {-9,-3,5,7,7,-3,5,-8,4,-25,-2,3,7,-6,10,2,-24,0,11,71,-8,0,2,-14,16,3,-5,63,-6,-6,-4,-39,-8,-10,-4,-18,-17,3,-82,17,-14,-8,-3,-29,2,7,23,38,13,1,-1,-12,10,17,4,-21,-45,9,-35,3,32,-2,-6,44},
    {-1,-5,-3,-1,-12,2,1,-11,-4,-24,-5,3,-2,10,5,28,-6,-2,-9,-6,10,-14,0,20,-8,-23,-14,-1,-5,6,1,19,8,1,2,-6,9,1,28,1,-3,15,13,-12,21,-16,3,-27,18,-4,1,10,-36,1,-8,-34,30,26,-17,1,12,-10,2,41},
    {25,-13,16,12,31,6,-21,2,-2,-29,3,13,11,10,-7,0,17,-9,-1,28,5,-6,-1,1,-15,-3,-14,96,-12,-5,5,-47,-14,-3,-9,-12,5,12,-62,-11,-53,-18,-5,-17,-24,0,23,51,-18,-6,3,-26,30,22,-1,14,-17,11,-37,-7,22,5,-14,54},
    {6,-10,31,28,22,-1,-27,-23,9,8,2,-23,-8,32,-9,-17,-10,0,6,-4,3,8,-10,15,28,9,7,-2,-9,-8,3,25,6,-39,-9,14,0,12,21,-4,-23,21,-7,-3,33,5,16,-4,13,-13,3,-9,-79,1,-14,-31,-6,0,15,13,10,2,-7,59},
    {63,-16,-35,2,-26,6,-10,21,8,-81,0,6,8,3,8,-8,45,-2,-22,3,1,-5,2,11,-6,24,-5,26,-8,-5,2,28,10,15,-10,24,-2,7,-13,-11,15,-21,-2,2,1,22,10,29,-47,-25,-1,-18,35,52,7,63,31,-18,-11,-4,-1,11,-7,30},
    {43,4,75,-24,23,3,59,43,26,39,-6,-16,16,8,78,28,19,13,-13,2,-4,27,4,13,-49,-36,15,-24,-23,-11,11,33,22,-19,26,-3,46,-6,24,10,44,-26,-14,-65,-31,-3,-10,35,-23,8,13,48,9,46,17,12,-25,-32,-11,16,6,15,10,58},
    {63,17,-83,15,-42,-6,-29,16,126,-45,-2,72,-21,-7,-19,-5,-5,-3,7,-2,3,-19,-12,48,16,13,0,-35,4,18,4,95,26,29,1,56,10,-7,-35,-77,80,47,7,-16,6,9,1,-12,-13,-46,5,43,-126,81,-4,46,42,25,-22,16,-80,14,13,82},
    {6,5,57,-126,10,-11,15,-5,-55,-7,3,9,28,1,-23,-10,-11,-1,72,-13,17,11,-8,-12,-31,10,30,-8,-2,14,4,1,10,-8,-7,-9,-28,-33,18,6,2,-19,7,27,-29,3,7,49,18,-12,-2,36,16,-11,16,86,-13,-49,-31,-4,-1,-3,-15,19},
    {4,25,6,-11,-50,7,-22,7,12,-4,2,0,-1,-4,11,3,-6,-40,11,2,1,21,1,2,-4,5,-5,24,8,-6,2,1,-9,-27,-6,118,-6,-14,-46,-1,14,-4,0,19,-12,-7,-5,-2,56,14,2,6,29,-11,11,34,-18,37,14,-5,11,1,-1,84},
    {0,0,44,-26,44,-8,-21,-11,-42,-13,-18,11,12,-6,-14,-9,-7,20,-17,1,2,23,-7,-22,-29,26,20,-6,-13,3,-1,-11,18,4,-10,29,-10,7,17,0,-4,-19,12,-12,-48,26,20,33,40,-1,-20,25,46,5,9,74,1,-21,16,-9,12,-31,-7,-32},
    {3,4,9,-5,-54,0,-3,-11,7,-34,4,-27,2,1,10,4,10,-30,13,-4,1,14,4,0,2,12,0,11,-12,-12,1,-9,-19,-9,4,82,3,2,-26,-13,20,31,0,14,13,14,-4,16,80,12,9,0,82,6,9,36,26,1,-13,1,21,11,-2,39},
    {-27,2,26,52,51,2,16,-10,39,23,-2,-54,-51,-15,9,67,-66,-94,-37,-2,3,126,-1,-15,40,-4,-6,-9,40,-10,76,-33,-30,-10,-22,118,99,82,2,-57,44,80,42,-46,28,6,-3,-2,-69,12,10,9,-1,-1,12,26,-43,-39,9,120,-7,13,-2,-18},
    {10,-116,3,12,31,-4,3,-22,0,-67,25,39,-4,-3,69,-3,8,84,-15,-13,1,-74,-4,37,-8,126,-4,-15,-34,-6,126,43,3,-30,-17,53,3,53,-28,-126,-38,-27,-6,13,60,11,-20,-31,25,-9,-10,-84,5,-10,-20,8,-123,-24,-6,-126,-30,11,-17,-61},
    {0,9,12,-11,-13,-1,-7,-12,-34,3,-2,-19,35,-7,2,4,-6,4,-11,-13,0,18,-6,6,-36,-19,1,2,-1,-5,1,-6,2,21,-5,3,21,10,-30,-1,-24,-1,4,8,-9,5,7,-31,2,3,3,15,-39,-2,2,0,-8,-10,-1,-3,1,5,-9,17},
    {-43,36,-40,12,-17,-1,-9,18,36,47,-15,0,32,-26,19,4,-16,1,1,5,3,-47,1,-42,-38,-5,8,18,28,-3,4,-50,-4,-15,-57,-69,20,39,16,-55,11,-59,6,18,7,14,7,-35,-39,9,4,23,34,18,11,25,-3,-7,11,-4,1,14,5,-67},
    {12,-12,55,-4,-28,-2,-19,-45,-33,13,0,-3,-9,15,2,-10,2,-1,-4,10,-4,4,2,-7,-26,-30,-3,-7,-9,-4,3,2,20,0,10,18,-2,-9,51,-21,18,23,-1,27,-14,6,-10,-12,-20,-4,5,-23,-19,-1,-5,-3,27,17,-8,8,-10,1,-5,-13},
    {-12,20,41,31,17,3,-22,-26,48,-23,-3,-4,43,4,-34,7,-40,32,13,-19,5,-17,-3,-46,54,-1,12,18,22,-6,-18,-126,-15,10,7,70,-3,-29,9,-43,26,-90,1,26,41,-10,8,-55,11,-28,3,-42,40,-12,9,-17,8,-11,5,5,-11,6,10,-61},
    {3,-5,18,-12,5,-5,-7,-12,15,3,3,-3,-25,-23,33,-2,-17,-4,-8,-10,-1,5,0,28,-26,-39,5,9,-21,-1,5,-14,-1,13,3,32,-8,-26,16,-11,9,14,-3,-14,-23,-11,-8,8,29,-10,2,-10,-1,-15,0,-7,37,7,-5,-1,-9,2,-5,-17},
    {3,-21,73,5,0,-1,17,-46,-14,34,10,-38,-10,-7,6,8,0,-27,20,-11,-1,-20,-5,-27,4,42,7,36,-17,-16,0,10,-1,-27,-6,25,-8,-31,-45,-41,54,-19,-19,-45,20,7,46,-36,-27,-12,-10,35,9,30,4,2,44,25,1,21,-15,-18,19,-20},
    {-1,1,-6,-22,1,-4,67,-2,-21,-10,8,-6,-4,-20,15,-15,-11,3,-3,-5,3,-15,-2,44,-45,-9,9,-2,-15,1,11,-14,-3,14,-5,-3,0,-11,11,-6,-38,-62,-5,-15,68,-34,-1,19,8,3,-1,-12,-21,-17,8,-3,-5,0,4,3,-21,-3,-4,2},
    {-11,-5,-22,0,0,-7,83,-5,-7,-1,6,-26,-36,12,14,30,2,-34,-77,11,-8,0,-4,-6,43,36,-2,-12,-67,-21,0,-34,-25,-30,-1,74,-4,-15,-36,-42,2,-52,7,19,-35,6,-34,28,8,-2,-15,-38,61,-80,-15,33,87,16,-16,-9,-39,36,2,81},
    {0,24,1,3,-6,5,17,-3,-42,0,7,-7,8,-6,0,6,-31,27,-20,-3,5,-17,-1,-17,-107,39,-8,11,24,-5,4,-5,-65,24,-5,-11,20,15,15,2,20,-17,3,-1,77,-11,16,-10,14,-20,-5,44,20,-11,11,19,-20,12,1,2,-2,-3,-4,-8},
    {1,17,-20,8,1,2,25,46,41,-16,-8,-11,38,5,-28,16,7,10,29,-35,22,-1,1,-16,-69,17,17,-26,-46,-25,-27,-10,7,-15,17,-11,9,-5,1,-16,5,16,-14,-17,53,2,1,11,37,-126,-10,15,-75,-45,-10,-27,-16,-53,11,-7,15,11,-6,-91},
    {17,-13,28,28,-6,-4,27,-17,-17,1,20,-7,-9,-13,-22,2,30,17,-10,2,-5,15,-6,5,-18,3,-10,-13,-30,-3,8,-16,-20,-46,-3,28,11,-55,12,34,23,-18,17,17,-58,36,15,-20,1,-25,1,41,-15,-20,-5,9,17,-29,1,6,5,0,2,-11},
    {9,-1,40,-40,-4,8,22,20,49,5,10,-23,6,7,0,-2,22,3,56,14,-8,54,-1,50,34,-12,-7,9,1,-14,29,-18,13,40,-53,-47,-48,-126,17,23,-37,-48,3,32,3,2,34,10,-16,-58,18,27,-68,-89,-7,-39,-71,-7,27,9,9,2,2,3},
    {16,6,12,-15,-1,-7,19,18,-49,14,9,-13,0,-34,11,-6,10,-19,-27,0,2,-8,6,-18,104,-32,2,2,-7,21,1,-6,29,-2,-5,5,7,20,-12,27,-27,-2,8,11,-79,-1,-40,-1,-21,-39,11,-13,47,-29,-11,-4,-5,-3,2,4,-4,1,5,42},
    {3,19,21,-5,-18,4,-49,-82,54,56,-11,8,-4,8,5,-19,39,-67,-8,1,5,-37,11,19,14,55,4,27,10,25,-13,-77,11,0,15,-28,6,-14,49,-78,68,-17,-12,2,-78,28,-23,-33,-2,-34,-9,-82,-93,-126,-12,31,-33,-10,-3,-11,32,-51,10,7},
    {14,-12,1,-8,7,-1,-4,-62,-2,-18,4,4,26,25,-2,-10,9,-13,5,8,1,1,0,4,51,-45,1,2,13,11,0,2,36,16,0,14,-5,10,2,75,126,-7,1,-1,-48,-17,2,1,-4,6,-1,-7,46,-12,-1,-8,18,-1,-1,12,5,1,-2,80},
    {8,19,-22,0,29,-8,-46,-17,-31,-8,-13,-14,-50,-24,41,-15,13,30,-22,-22,0,-62,-10,12,-7,55,9,-14,-54,-32,-12,-49,-18,13,11,-30,17,-7,-36,47,36,-24,-5,22,37,12,18,-70,-51,6,-9,-80,-24,-16,-7,-9,120,-15,-16,9,34,-1,-6,-5},
    {3,-11,-15,-11,0,2,15,16,-6,-23,4,-9,-17,21,-1,1,33,0,0,12,-2,20,-6,19,12,1,6,-9,-12,2,-4,-2,16,23,8,61,-16,3,-13,31,6,8,-3,-9,-10,-7,18,4,5,18,-7,24,9,29,8,-12,-26,6,-6,5,-4,-4,0,-8},
    {-13,-23,-1,21,16,5,22,4,13,-1,-4,-35,-6,0,-4,6,5,24,15,1,-2,-63,7,-35,30,-2,-4,-5,-61,0,17,-9,-12,-23,-8,-18,3,-1,9,-10,-46,7,-8,-7,-11,6,-19,57,-1,-29,-3,76,39,-2,9,-12,-47,1,10,-13,9,16,-6,107},
    {-5,7,-21,-6,-17,1,-3,13,-15,-17,0,-19,-11,26,-2,2,0,-7,-7,4,-5,-19,-7,13,-2,27,5,2,-20,-7,-1,-9,-2,7,8,28,17,-6,23,9,-26,-10,-4,-8,1,-6,34,17,-7,-14,-3,13,-48,8,0,22,-37,7,0,3,3,8,-2,2},
    {6,-19,-2,20,-17,-3,-10,13,37,-33,4,73,7,19,-46,-6,35,13,21,22,1,-40,4,54,75,-38,-21,-21,-5,15,7,-3,-1,31,-21,108,2,-39,14,-85,9,-74,20,1,-39,-12,0,37,-73,5,-10,23,-62,-24,-1,11,-1,-2,15,16,23,-13,-5,118},
    {-32,9,48,71,15,-5,14,-26,12,-38,8,-9,-19,-1,21,-21,-41,-11,2,22,-56,21,-3,-14,13,-37,9,-16,48,-22,16,-24,-28,-18,-3,4,31,-21,-43,7,-38,-1,22,-7,57,6,-43,54,-23,-10,4,-13,-3,-47,4,-19,-56,-15,20,13,-20,2,8,-23}
};
static constexpr float scale0[64] = {
    0.012705348f,0.012426617f,0.0060896403f,0.0077873901f,0.010231998f,0.022486579f,0.0092115207f,
    0.0082504721f,0.0091704577f,0.010474245f,0.022246927f,0.0092095099f,0.011633926f,0.010512233f,
    0.0072217304f,0.010122788f,0.0087288506f,0.010056374f,0.008768321f,0.0094176708f,0.01248945f,
    0.0079846894f,0.017551949f,0.011242935f,0.0056241918f,0.009515048f,0.013086765f,0.009160962f,
    0.0075617903f,0.013424759f,0.017854065f,0.011546622f,0.012144041f,0.010830254f,0.011534021f,
    0.0065160864f,0.0098201865f,0.010619419f,0.0046149283f,0.0077707842f,0.0070625767f,0.0095043564f,
    0.015991863f,0.0069587831f,0.0066822935f,0.011872148f,0.0094920946f,0.0053120181f,0.00749277f,
    0.016724922f,0.016190067f,0.010052224f,0.0067066662f,0.011830962f,0.018657589f,0.008742108f,
    0.0051596807f,0.0081579471f,0.011392256f,0.013363444f,0.0089442488f,0.011413909f,0.016757581f,
    0.0060145361f,
};
static constexpr signed char layer1[65][48] = {
    {1,8,-4,4,-8,61,5,-84,-20,3,54,-29,0,-31,53,-16,-77,23,56,71,-17,-80,16,-10,-46,-1,-23,-61,-15,55,-6,16,-18,-20,-1,-41,49,-16,-22,-32,25,-1,15,-10,-54,-87,-97,38},
    {-21,30,-1,-5,12,-47,-55,19,-62,-3,31,-31,0,-51,-32,36,6,-12,-11,-38,23,28,11,10,45,-9,-36,-3,-4,-90,-3,-39,-63,-48,-82,-3,-43,13,-71,-41,-63,-31,-18,8,28,57,-25,-43},
    {-44,7,15,2,-4,47,6,-14,10,-17,11,55,0,-29,-25,-1,-38,-22,34,-2,19,6,-2,-16,-24,-10,-13,-23,20,-96,8,-18,-16,13,-28,-2,-7,-21,-33,-21,-2,3,5,15,-72,-92,-36,12},
    {-17,-8,32,-12,-52,2,-32,-45,18,-2,-9,33,0,15,4,126,-4,-47,21,-9,26,-13,22,-7,16,-20,33,-6,25,-39,45,-12,-78,67,8,8,-50,5,7,33,-8,6,-7,24,4,-126,11,23},
    {-56,-16,-8,29,-53,20,16,47,-7,-14,28,-3,0,6,-4,-31,-46,-17,61,-39,-5,25,30,-126,-69,5,22,-29,-2,64,-36,-19,4,-95,31,-126,-46,-30,31,12,1,-52,-8,-18,-81,-44,19,-3},
    {15,44,1,-8,8,52,-9,77,-20,-2,4,-20,0,-2,-39,-36,6,-90,-43,-125,-7,26,-22,-70,-30,-1,1,-52,14,-62,-37,-18,26,-68,-11,-34,-53,21,19,22,-82,-20,-32,22,-28,-15,-39,42},
    {-71,-9,19,-22,-10,17,-42,61,-4,-91,-4,-21,-1,-55,12,-15,13,42,51,-21,9,46,-46,-9,-14,-29,-44,-23,18,-61,-29,30,-15,-18,6,34,0,-1,-22,4,-12,-7,25,5,-65,-9,-20,14},
    {9,37,4,-18,-77,-25,24,-16,-55,19,36,-56,0,67,34,-19,-6,-53,15,-9,13,21,-9,5,-7,-48,5,-29,31,41,32,16,-6,107,15,-12,-126,17,43,-26,-48,5,9,2,-32,-35,-28,-38},
    {-14,31,-1,37,23,10,11,81,30,24,47,48,0,45,20,-56,-8,-57,126,23,2,76,12,19,50,-83,6,-23,5,-64,-16,60,-34,-24,-6,-75,7,-14,4,-13,3,-48,-4,3,15,-57,-1,-8},
    {-45,-47,4,-1,-32,11,-105,-49,-11,53,-97,-37,0,-7,5,-50,19,-23,14,-91,-9,29,-5,15,-58,10,6,-65,8,-61,35,45,-61,4,56,-75,40,-93,-63,-5,7,40,35,17,23,-36,9,-30},
    {67,37,-65,-63,-44,28,10,-75,-23,-60,-61,47,0,6,-18,70,17,-2,-40,-20,-17,-29,52,16,58,-90,14,-25,-102,-31,12,-9,12,10,0,-56,-22,-19,-116,-13,10,-32,-25,-11,42,-124,29,-37},
    {-2,36,-35,-57,-60,-1,-37,-57,38,-25,55,-5,0,53,29,-16,-18,-20,-8,-28,17,27,27,-62,21,-126,3,36,-126,-23,7,-28,-24,-124,-39,18,20,-4,-23,-14,-6,-98,-2,2,1,66,-52,-41},
    {19,-20,-5,27,27,-35,57,-10,-1,-16,18,37,0,-43,14,18,-32,-20,-30,38,-4,-5,-25,24,-2,-34,-24,-45,-51,-50,23,-46,-29,-72,45,-20,-9,-29,18,9,-22,-28,-57,-73,63,43,-98,-6},
    {37,-64,-22,18,34,-46,-13,-103,-27,12,-40,-55,0,-22,0,-12,1,-45,20,-11,10,10,19,-40,45,-2,8,2,-48,45,59,10,3,46,9,9,-25,8,-41,39,-10,-33,28,-33,-47,-2,0,-18},
    {34,29,20,10,42,-8,12,-5,-11,4,-12,-39,0,14,-12,43,4,-38,7,-9,30,-31,-26,-5,4,11,-25,-27,-13,-34,34,20,42,41,-45,-8,-6,-126,15,-9,1,-11,18,-27,24,10,-46,20},
    {-19,-41,-31,-29,5,-19,-40,22,0,24,-10,70,0,-9,65,9,-36,-44,-21,5,-34,-49,-39,22,-37,-49,31,-36,-93,26,-13,-18,13,-15,-38,-94,-24,-18,5,46,2,-52,-33,-5,19,-39,-21,-16},
    {0,-17,2,2,-91,-45,4,30,-53,-96,4,47,0,-13,31,50,-41,-33,21,-17,13,-34,-12,4,-37,10,-28,-28,-111,24,-12,-33,-3,-100,22,-16,-19,-49,-18,32,-16,-126,-15,32,3,57,-12,-53},
    {11,26,6,-6,72,5,-2,11,1,-35,-39,36,0,-61,-24,22,-20,5,25,-17,14,-35,25,-22,44,-35,-27,-43,-17,10,4,22,-58,-65,76,13,-19,-39,-73,19,-23,-10,-35,-19,-89,37,-32,22},
    {-7,44,-13,-20,40,26,-16,-9,-6,0,-22,24,0,-55,-39,48,30,4,-47,-7,18,-5,-12,-37,42,-48,31,19,54,-13,8,14,35,6,17,43,-29,23,-45,10,-88,21,-10,-85,-25,-4,52,-23},
    {-78,-126,-7,-10,-18,10,-50,45,-10,-6,-16,15,0,-18,23,-8,-13,-2,41,27,-25,-35,-57,-17,1,16,-19,27,-15,17,-10,-17,-75,-36,-8,-36,11,-22,-56,-37,12,-14,-14,-3,17,-113,-40,8},
    {14,-55,96,-8,55,-15,-54,-39,0,-36,-124,-5,0,-14,40,39,4,35,17,92,-126,-26,-65,28,-85,17,-16,-29,-2,-47,-20,-126,-126,126,-47,-20,-8,-14,-4,-27,126,4,-5,126,-87,-31,-1,98},
    {44,-35,-24,8,29,-2,-10,43,20,43,-57,48,0,-42,-11,8,-54,-21,-20,12,-16,-32,-30,36,27,6,27,-70,-31,3,45,-5,20,-25,33,-31,10,41,20,38,5,-5,36,1,30,62,-66,-17},
    {-9,-7,-2,-29,-126,-27,32,46,6,-9,-36,19,0,16,35,-20,-22,23,21,88,9,27,-17,-64,-111,-2,-8,7,-6,-21,10,-34,-7,20,-3,-33,-21,42,-29,2,0,6,22,-42,-46,-60,-45,-126},
    {17,-68,-7,-12,33,-8,-23,-43,55,8,49,9,0,67,37,14,-35,23,44,-46,-15,-92,-45,15,71,20,10,26,2,-41,33,-67,3,58,35,26,-40,-106,9,-15,-22,26,-26,12,-125,2,-50,40},
    {-26,-43,3,-24,-57,-24,-11,-4,4,-24,-25,-48,0,-95,71,6,11,4,0,-16,-38,49,37,9,7,-68,-1,20,-35,-18,0,17,43,28,5,22,-11,-37,-52,-6,-11,-9,32,20,-27,-26,-38,4},
    {44,81,14,-19,16,-19,13,22,17,-122,46,-48,0,31,-13,-21,-28,2,34,-49,-13,-22,-126,-31,-1,26,-11,28,20,-2,-60,-14,36,-8,-5,10,30,13,-10,-24,-17,24,-33,-20,-94,1,43,-15},
    {-26,26,-103,11,-38,7,-47,-25,10,-56,-81,63,0,-1,65,-48,-5,9,-35,-60,-24,0,-23,-35,-104,-83,-27,5,16,-54,-25,28,-6,-49,23,-3,-10,-38,-9,30,-21,-41,-2,-6,-71,-12,49,-33},
    {28,25,-19,-70,-75,-38,68,-126,-13,-126,-4,37,0,10,69,68,-55,10,-4,-92,15,1,48,19,-126,13,9,-25,-91,31,49,13,10,69,8,-46,-24,-70,25,36,-27,26,26,-64,-126,-58,-12,-31},
    {62,10,19,-17,78,9,-10,-17,14,43,21,-4,0,64,-31,-34,-21,9,-24,-62,15,-42,-13,-56,39,7,10,-126,30,1,-37,2,71,-13,-6,-67,32,29,23,-25,24,-14,-2,40,19,11,-3,14},
    {-14,-10,36,-13,78,15,29,-6,-10,-89,-9,-68,0,32,-126,-12,-18,-126,34,19,15,-56,-9,20,-33,-54,-2,54,-13,28,-23,5,-20,108,51,4,5,-5,-73,18,-23,63,-25,-20,-56,-58,67,2},
    {-28,103,-17,-57,38,83,18,-54,6,3,-4,-17,0,2,9,29,-41,9,-92,1,1,31,-70,2,58,-1,7,-12,-2,17,-52,36,-80,48,-65,-15,-104,15,-126,-10,-28,-21,-126,-28,-16,82,-8,-4},
    {-126,17,-5,-50,-6,2,30,-13,-25,-45,46,-17,0,10,13,-1,1,23,7,26,-17,14,-96,62,-48,-36,17,-18,-42,-23,-43,-49,-10,-69,16,20,54,-5,-21,-14,7,-26,40,-34,-53,-98,-16,4},
    {30,74,-18,5,43,62,28,-50,31,72,12,65,0,-40,-101,-44,2,20,54,-118,31,-60,-4,12,-92,-56,-6,0,-37,49,-43,-17,-1,-53,-22,-10,8,59,10,6,-29,-94,6,30,8,1,11,34},
    {-50,8,-11,0,23,-4,-70,-90,26,-15,-42,44,0,64,11,20,-32,-27,50,-23,-9,-16,-32,-21,-45,18,-20,-40,2,27,5,-20,14,-4,-22,-66,-13,0,44,23,15,-32,24,0,-12,-6,-9,-11},
    {17,15,-126,23,44,20,19,12,-45,-94,-99,73,0,3,61,61,11,21,-96,-28,-9,16,51,-37,-64,60,15,-28,30,33,26,21,-1,40,-22,-6,38,-4,-7,50,2,-97,-1,-18,-4,72,-4,-46},
    {5,-53,0,-126,18,41,12,-43,-11,-12,-85,-9,0,35,36,6,-14,8,21,-48,10,-15,10,-75,-16,64,-7,-21,21,-45,-25,42,3,-88,-96,-72,7,-47,-13,21,16,1,28,11,24,53,-85,-11},
    {49,-27,-9,1,43,47,26,-42,19,-1,-33,22,0,40,-21,44,-126,-7,-58,-25,-26,21,35,24,10,19,17,13,-26,25,22,22,95,-14,9,35,19,46,21,-46,24,6,35,-40,6,3,-51,6},
    {-25,32,-6,-21,-16,-21,23,-16,-11,-53,-10,29,0,-54,-22,12,-55,42,-43,-29,28,58,-33,-15,-62,22,-29,1,48,-17,-8,-35,29,47,-28,23,0,-64,-42,32,-16,-40,-35,-31,-40,22,28,-33},
    {-6,-10,-10,11,15,3,0,-18,-50,-15,-13,21,0,-112,47,12,17,4,20,-43,-47,-23,-5,-9,12,-48,-18,16,-20,-1,-19,0,16,-44,-79,-20,8,-49,-10,-11,3,-99,8,-37,-90,-46,-4,-7},
    {20,4,2,-7,-78,-46,-22,-15,-13,-57,-126,-17,0,3,11,29,-65,-43,-3,-12,2,-16,2,-20,-45,-23,-42,40,-9,-68,16,-35,-56,-16,-20,-8,14,17,-7,32,-10,-25,19,11,19,-10,-126,16},
    {2,47,18,-28,-8,-7,-21,-27,-32,-3,-7,-8,0,-20,38,-41,-24,39,25,1,-26,-35,-14,-22,19,59,10,10,11,-10,111,-9,-66,24,-75,-19,49,-105,-14,-51,-16,-39,-8,7,-88,-38,48,-16},
    {-35,4,-6,33,21,-18,8,5,-30,-74,38,41,0,15,1,-50,5,-28,108,6,17,7,-6,25,-94,45,-96,-10,36,47,-16,-57,-20,32,4,-18,-8,21,-48,-82,20,26,-6,-23,-76,-64,68,27},
    {-2,96,-19,-36,21,20,-4,-17,-126,1,71,126,0,19,-49,86,-16,-9,-68,-29,57,-50,-35,7,-94,0,2,-79,29,9,37,17,62,48,42,-24,5,-40,63,-12,-10,57,0,-95,7,-17,14,-46},
    {-38,-46,23,-67,29,-19,-12,-15,7,-56,1,-7,0,-26,-12,11,-22,-6,82,7,17,-22,-45,19,-66,24,-17,-13,14,0,32,-21,11,101,-36,17,-14,-26,34,-21,-6,23,-13,14,-34,-51,51,-8},
    {43,6,-10,26,-64,34,-90,-31,-17,51,-28,52,0,-19,-21,7,-38,15,39,-18,25,13,20,-5,10,-29,-17,55,-54,5,8,16,-116,-45,-9,1,14,32,-12,9,5,-33,-22,-26,30,-11,-23,21},
    {10,-15,1,-4,-9,-18,-4,-70,13,11,-54,61,0,-2,2,21,21,-10,-59,-33,-20,-7,-47,-11,-44,-15,27,4,-62,7,26,-28,6,-86,-39,-9,8,-28,8,-9,2,-35,-1,8,-6,35,9,-28},
    {10,56,33,-3,13,-41,-21,-11,17,29,-117,-80,0,-69,12,-3,-16,22,-19,42,-15,0,17,9,13,7,-20,29,-1,50,6,-7,-23,56,-7,-20,-47,16,-27,-10,19,59,10,10,31,-83,-59,-10},
    {31,6,11,13,73,16,9,-52,2,16,-21,39,0,26,-18,48,-8,9,26,-29,34,-5,-8,-28,14,-27,2,19,17,0,3,12,50,-27,-15,-10,-16,30,-9,-90,-2,-6,1,12,-64,32,-41,9},
    {-34,-17,-4,-7,-14,-11,-47,-44,-11,-21,7,-34,-2,-99,-2,-14,44,-19,34,-9,-10,-4,4,3,54,-11,-10,19,-52,-46,8,-5,-24,52,-47,-3,25,-27,-30,23,-18,9,-15,0,-114,-8,11,-52},
    {-12,10,-12,9,-59,4,3,28,11,-61,33,8,0,-87,82,9,-8,22,53,-6,-43,11,12,-19,-37,-2,-126,36,53,-126,7,4,47,54,77,14,-12,-60,49,-35,-53,-26,56,-54,-69,-95,16,27},
    {8,21,11,-7,-38,-81,23,-40,22,-9,-26,-20,0,-126,15,-25,-44,36,47,-12,-23,-12,3,14,-7,8,-37,97,-25,64,126,-14,-13,35,-14,92,2,-39,13,8,-5,11,44,-15,-43,31,-20,-65},
    {-2,-54,-1,-16,-99,-18,20,-122,17,-36,-7,0,-1,0,68,11,-17,-30,19,-55,-2,15,38,-5,8,-76,2,-4,-11,17,13,-45,32,-9,-3,-53,-6,-1,31,12,0,-24,6,21,20,-81,-60,55},
    {29,14,-17,8,-18,12,-13,-54,27,12,48,-36,0,96,24,-21,-59,-35,24,-21,-6,-56,-26,59,14,-30,-46,11,18,26,31,-1,-2,42,40,2,-50,2,34,-11,-8,22,21,12,62,19,57,-53},
    {-35,79,35,-16,-50,-50,-23,-25,15,21,40,-61,0,75,10,-24,26,45,-17,-11,-15,-67,-12,56,-17,-63,-5,18,21,-65,-44,-66,24,11,-11,73,-23,8,34,-126,-13,38,73,15,-42,1,7,36},
    {-8,-48,14,7,-66,-60,-30,-76,3,-3,16,34,0,9,-11,1,47,9,-32,-68,-28,-126,9,23,-41,20,19,47,6,8,62,33,-14,67,-126,25,13,-53,-25,36,50,-58,36,-6,5,8,76,-78},
    {-125,-25,-6,9,-57,-2,-37,58,-9,-15,-44,-25,1,44,23,-10,-35,-21,-9,0,-19,-10,-2,5,-40,3,-3,-42,-29,34,10,-51,-27,-68,-52,-18,-3,-25,3,-3,-23,-65,5,-34,-4,-36,-34,13},
    {-11,-1,-10,-12,31,19,-40,-2,-59,-23,29,8,0,-11,-48,-26,-15,-5,32,-21,28,-18,14,-5,14,19,-22,-32,-5,-82,-26,-13,15,-13,-80,-115,-60,-11,-2,8,-15,13,-35,-31,44,21,5,15},
    {13,31,-18,-1,12,10,15,-1,-50,-12,-60,97,0,54,36,58,26,-19,-77,4,-10,3,25,-7,-21,-13,-10,-15,-5,-61,12,15,53,-6,2,34,-16,28,61,31,2,-66,13,8,-17,34,-82,4},
    {1,20,-56,20,69,32,-126,-50,5,-71,-15,88,0,53,16,88,0,17,-71,-54,17,-13,-27,6,24,-116,10,-77,17,-21,9,-107,-54,-36,-32,20,-56,-3,-38,23,-26,-39,-24,-38,-19,14,-20,-42},
    {-61,44,-35,-2,-53,-126,43,-42,-52,-42,7,33,0,-97,-7,-29,-64,-2,3,12,24,20,-12,54,-29,-17,-12,-3,0,74,-13,-42,-33,-39,69,-76,34,-2,80,-13,-23,-25,26,44,55,53,-65,-49},
    {-26,-25,-11,-12,-29,22,33,39,-17,19,-50,-45,0,-45,23,-34,21,38,3,-126,-24,19,38,-27,7,1,12,-67,-60,44,-82,30,4,-87,-48,34,-18,-12,37,25,14,-56,-16,-7,-10,19,-66,0},
    {37,-8,19,5,3,33,47,35,-9,-92,-93,43,0,17,-32,14,29,9,-15,54,-17,61,-93,-26,7,40,-15,-90,-22,42,-115,-29,-30,-83,-9,-78,20,32,33,-73,-46,-18,-68,1,-24,-20,47,66},
    {13,-98,22,-31,23,18,2,-28,-42,-19,-63,-14,0,-13,-75,48,-29,-26,46,30,2,-5,6,-3,-34,-66,18,25,-2,14,32,-8,-31,-35,-15,-4,-16,-8,41,-20,20,0,11,-21,2,34,-98,9},
    {-102,-56,39,-30,-78,-44,10,-42,-36,6,-36,-40,0,-7,-6,-20,11,25,-10,14,-16,-29,0,34,0,19,5,-20,-54,-29,8,-28,-69,-13,6,-88,21,-8,-9,-42,8,5,24,-26,29,-44,26,-18},
    {29,21,2,5,25,23,-31,31,-34,-1,-52,39,-126,-4,27,35,4,1,103,-25,-63,-27,-9,-30,-6,-32,6,-48,-40,-42,75,-5,56,-28,-49,-6,-9,-29,-11,-36,25,-66,-3,2,-38,31,-28,10}
};
static constexpr float scale1[48] = {
    0.0067832293f,0.0062260455f,0.0091558434f,0.016197499f,0.0046865554f,0.0075695016f,0.011935445f,
    0.0075887009f,0.011308648f,0.0094263908f,0.009086661f,0.0042554988f,0.00322407f,0.0063384594f,
    0.0048038024f,0.005399453f,0.012799729f,0.012152699f,0.0037739445f,0.008570292f,0.010154727f,
    0.010326404f,0.01067691f,0.010919889f,0.0070881909f,0.0092048757f,0.012605639f,0.008774301f,
    0.0096380981f,0.0076273684f,0.0050307405f,0.011765225f,0.0058404924f,0.0044135037f,0.0092389993f,
    0.009836507f,0.010959727f,0.010649134f,0.0073456964f,0.0089622689f,0.010809677f,0.010398339f,
    0.0095691271f,0.0094815958f,0.0085244142f,0.0058830795f,0.0077098003f,0.010122699f,
};
static constexpr signed char layer2[49][40] = {
    {-1,11,0,1,-15,-11,0,-26,-3,5,0,14,-19,62,37,0,86,-7,4,0,29,0,82,-22,-35,10,7,-8,35,-60,0,0,28,19,22,-7,-47,-9,23,7},
    {-11,-5,0,8,20,23,0,-16,18,-36,0,-35,-6,-7,26,0,25,-63,-7,0,-43,0,19,26,23,6,-55,17,-76,-15,0,0,32,-10,-6,-78,40,19,-49,-23},
    {7,47,0,19,22,19,0,-4,-15,18,0,-59,-73,-17,-12,0,0,-66,0,0,62,0,44,-1,14,-25,-18,-3,36,-58,0,0,26,43,14,-43,44,38,-1,18},
    {-40,-11,0,36,32,27,0,-8,62,-25,0,-46,2,10,63,0,-22,52,-22,0,63,0,16,51,56,-39,-85,-4,-89,7,0,0,-8,4,-2,-30,28,35,-25,-34},
    {4,18,0,-32,-32,-12,0,-9,41,19,0,-64,19,18,15,0,-26,-91,9,0,37,0,-14,-32,-22,-4,28,-22,14,-90,-1,0,-34,10,5,29,-18,-19,24,19},
    {9,6,0,-27,-22,-19,0,19,-4,29,0,-54,10,-44,-63,0,-62,-115,5,0,19,0,-39,-51,-53,-17,45,-23,42,-40,0,0,-126,4,-8,-52,-17,9,55,21},
    {-11,4,0,-29,-23,-36,0,-38,37,0,0,49,-27,-76,-20,0,-11,-5,17,0,-45,0,41,-70,-12,-5,41,-126,11,43,0,0,-10,-4,-36,13,-103,-47,25,18},
    {-34,-32,0,-66,-18,-30,0,36,53,-26,0,-33,-37,8,-19,0,-77,-14,-1,0,-111,0,-7,-13,-9,-21,-15,-67,-8,-40,0,0,-22,-31,-15,10,-109,-86,-44,-17},
    {16,20,0,57,24,18,0,-17,-126,32,0,48,-1,-62,50,0,-56,0,15,0,-20,0,3,30,26,5,55,18,3,37,0,0,-18,14,-20,-18,29,-14,-23,24},
    {46,-2,0,-37,28,-5,0,-11,119,-53,0,-54,-76,-83,-34,0,-3,47,14,0,-126,0,6,-48,-25,11,-25,-58,-11,-48,0,0,-2,8,-56,-38,-61,-96,-37,-16},
    {-126,-126,0,-33,-126,-126,0,35,-57,-71,0,1,-31,-126,-53,0,2,-16,-18,0,-22,0,-42,-57,2,-44,-55,-1,42,9,0,0,-23,-13,-11,40,-69,68,-120,-90},
    {21,-9,0,-37,-10,-32,0,7,-22,-21,0,-23,-23,-18,-20,0,32,-67,16,0,-89,0,-14,-21,-33,-12,-2,5,-3,-24,0,0,-103,-35,-13,-94,-53,-26,-17,-1},
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {11,7,0,-53,-19,-21,0,14,27,26,0,-36,31,-4,-86,0,-62,-76,4,0,59,0,-65,-4,18,-5,19,8,23,58,0,0,12,20,13,-41,-2,-86,31,26},
    {-34,-18,0,-18,-6,3,0,41,-53,-3,0,-6,-4,-75,-4,0,0,-62,-13,0,-87,0,-12,-8,-17,-7,-16,-6,1,-91,0,0,-34,-79,-13,-68,-5,-34,-1,-12},
    {19,11,0,-15,14,10,0,-32,-17,5,0,26,-21,-27,42,2,-31,-49,2,0,-46,0,-23,8,-26,13,-1,-3,-48,-52,-1,0,-6,-28,-9,-65,-27,-57,-25,12},
    {60,3,0,-118,7,-46,0,-9,-14,53,0,17,-10,18,-40,0,-20,0,31,0,67,0,-29,-126,-16,10,115,-35,110,-31,0,0,-28,-18,-123,-57,-48,13,42,48},
    {-66,2,0,14,-17,-9,0,28,55,68,0,-7,39,56,-30,0,-72,-13,-6,0,42,0,-89,-8,-40,-4,-20,3,24,34,0,0,12,-7,31,5,-2,-14,53,10},
    {-16,31,-5,-4,19,0,0,30,-26,22,0,-23,7,-18,-55,0,-92,10,-1,0,5,0,-38,-12,15,-13,6,-45,12,11,0,0,-50,0,21,5,26,24,-15,18},
    {-73,-20,0,77,19,33,0,19,-36,-50,0,-52,54,-16,-77,0,-16,0,-126,0,-74,0,-49,20,-9,-126,-126,-13,12,0,0,0,-11,-42,-126,-62,106,56,-92,-56},
    {27,16,0,17,-2,4,0,-23,-108,26,0,-32,2,41,-17,0,-81,-30,-8,0,50,0,-19,-17,-23,10,-11,-48,21,-32,0,0,36,20,3,-37,-3,-16,18,37},
    {-9,-4,0,-22,19,12,0,-7,42,-88,0,16,-40,16,56,0,12,-50,-9,0,2,0,23,-3,-31,-5,-91,-6,-2,7,0,0,7,-24,-5,-15,-36,-64,-4,-22},
    {-9,-12,5,-42,-2,17,0,8,-44,16,0,14,9,-66,-66,0,-24,-19,-15,0,30,0,-33,39,3,31,40,-19,-7,3,0,0,8,-21,7,-126,31,-47,-32,-33},
    {-28,-4,0,-86,-2,-19,0,4,1,-40,0,-126,68,16,-6,0,6,-2,7,0,19,0,8,-81,-25,-31,-81,33,23,15,0,0,2,24,51,2,-45,13,79,-4},
    {-26,-6,0,-79,5,22,0,-7,-52,-24,0,-58,-14,26,31,0,-65,-38,-17,0,10,0,-34,53,36,18,-55,26,-8,33,0,0,-34,20,-15,61,35,31,-33,-16},
    {27,-4,0,-21,-15,-62,0,33,41,-15,0,-9,33,1,10,0,-126,0,19,0,-10,0,-69,-50,-30,11,31,-9,49,27,0,0,22,-22,15,-50,-126,-4,35,21},
    {-11,-12,0,-23,22,-18,0,-28,62,-31,0,-30,-49,50,31,2,40,37,12,0,5,0,-14,-48,-58,15,-49,-8,-37,-45,0,0,-11,-9,17,36,-67,21,10,-15},
    {-22,-20,0,-47,-28,-29,0,-3,-34,11,0,44,-24,48,-126,0,-6,0,1,0,48,0,6,-45,-22,25,18,-26,32,52,0,0,-24,1,-23,-108,-29,-9,28,25},
    {30,29,0,6,16,22,0,14,4,60,0,-8,-126,31,-90,0,59,0,8,0,27,0,85,-18,-27,-36,24,-58,67,43,0,0,-27,-83,-15,7,19,-66,-59,46},
    {-12,-11,0,-48,-11,17,0,-9,-15,-29,0,6,9,-6,17,2,-14,7,-17,0,-66,0,-9,18,-11,13,-45,40,-58,-46,0,0,17,-55,-11,-8,2,-11,-33,-25},
    {15,8,-1,-5,8,18,0,-2,-12,-27,0,-19,10,-11,27,0,-5,-126,2,0,-42,0,0,16,23,4,14,7,-40,-31,-1,0,-62,-33,-31,29,37,24,-40,-19},
    {-9,0,0,50,-31,-23,0,-2,-1,52,0,0,17,-9,-112,0,-67,27,1,0,68,0,-21,-25,-1,-9,52,-10,34,24,0,0,-27,3,21,-18,6,-65,52,34},
    {-2,4,0,5,20,9,0,-2,33,-20,0,-37,-19,19,57,0,28,-35,6,0,-62,0,14,-10,-26,9,-24,30,-76,-49,0,0,27,-56,-8,-27,-24,-15,-53,-9},
    {10,13,0,17,25,22,0,8,-21,2,0,-17,-27,21,-40,0,21,0,-18,0,-2,0,-126,-4,7,-43,-30,-110,-61,8,0,0,-28,12,-82,37,47,20,11,-14},
    {-6,-10,0,25,66,78,0,10,-108,-69,0,-13,-70,-52,-27,0,-33,-15,-26,0,-66,0,-36,31,-89,1,-68,21,-50,0,0,0,-16,7,-1,-20,50,-7,-42,-53},
    {0,-22,0,39,16,39,0,-95,-56,-46,0,46,47,-20,35,0,96,0,4,0,-31,0,54,50,67,44,-68,26,-32,40,0,0,-19,-126,22,45,79,73,-29,-36},
    {-40,5,0,-26,-23,-8,0,0,-42,-24,0,62,18,-13,-14,0,-16,-4,0,0,-106,0,-10,12,46,-20,20,-95,18,73,0,0,9,57,-19,64,42,-6,33,12},
    {15,27,0,-31,-26,-41,0,21,-37,55,0,73,13,7,-36,0,-28,-66,24,0,83,0,-57,-61,13,-17,70,-9,6,11,0,0,-26,27,-3,-71,-69,12,65,82},
    {-33,-7,0,42,-15,17,0,21,-23,-11,0,64,11,42,-20,0,-40,55,-20,0,30,0,-10,16,2,4,-39,-14,-26,-30,0,0,67,-29,-14,-59,61,0,-49,-20},
    {-13,-1,0,36,-9,2,0,18,-73,-15,0,9,27,-93,-10,0,-16,9,-8,0,-21,0,-75,12,38,-22,-10,-7,-17,-3,0,0,-32,25,-23,-97,51,34,3,-3},
    {47,11,0,16,33,33,0,-19,-3,-37,0,-27,24,19,82,0,70,-35,11,0,-55,0,45,45,3,18,-22,11,-126,-26,0,0,2,-50,-13,-18,33,11,-92,-15},
    {-61,-71,0,-126,-110,-110,0,48,0,-52,0,-11,-12,-59,15,0,0,0,19,0,-60,0,0,-74,-37,103,-6,0,12,-9,0,0,-5,6,-42,-26,-125,-43,103,-16},
    {-11,1,0,23,-7,13,0,-15,-84,-23,0,21,24,-26,11,0,-45,-24,-16,0,-71,0,-32,31,21,-23,-47,14,-81,-64,0,0,-47,-71,-14,17,27,18,-11,-25},
    {28,30,0,-81,-3,-14,0,-12,8,49,0,68,-64,-33,-5,0,-65,73,17,0,45,0,12,-46,-50,-12,73,6,53,72,0,0,35,6,18,-28,-57,-59,60,43},
    {-47,-23,0,-11,75,36,0,-126,-71,-126,0,-47,-99,7,111,0,-82,107,-11,0,10,0,-8,46,-17,24,-27,13,-7,26,0,0,-4,0,-28,-3,-11,23,-126,-126},
    {-12,2,0,-77,-3,-19,0,-22,-26,-34,0,-67,25,-71,58,1,112,13,16,0,-58,0,58,-28,-126,-18,-10,-11,-11,25,2,0,-42,-32,-25,-66,-35,-126,-11,-14},
    {-26,9,0,42,52,51,0,70,-32,-44,0,4,3,-52,-118,0,-44,0,-38,0,-43,0,36,22,1,8,-36,-26,34,74,0,0,59,29,-4,18,104,39,-2,-73},
    {-17,10,0,-22,-27,-45,0,2,-123,38,0,-55,25,-20,-40,0,-52,-15,7,0,64,0,-85,-59,-64,-19,20,-74,30,-126,0,0,3,21,13,-72,-56,-28,71,62},
    {23,66,-126,-32,35,37,-126,42,-53,8,-126,-60,1,-98,58,-126,-114,-24,8,-126,-19,-126,-10,34,-28,39,-8,-10,-59,18,-126,-126,3,-52,27,-57,0,-56,-15,37}
};
static constexpr float scale2[40] = {
    0.006211387f,0.0066891131f,0.0006198255f,0.0076443395f,0.0058787512f,0.0071834102f,0.0029264677f,
    0.005586233f,0.0059676231f,0.0079743853f,0.0013660588f,0.0047633322f,0.0075525208f,0.0084300498f,
    0.0037376513f,0.0014864962f,0.0040825792f,0.0045615644f,0.013455381f,0.0015785362f,0.0051354445f,
    0.00050333119f,0.0075159669f,0.0082537541f,0.010264003f,0.0088363616f,0.0071650487f,0.011501579f,
    0.0073343585f,0.0066160783f,0.00079645624f,0.00053975108f,0.0049254596f,0.010709132f,0.011527233f,
    0.0075408737f,0.0055487715f,0.0084205521f,0.0061789346f,0.0070724692f,
};
static constexpr signed char layer3[41][33] = {
    {-6,-8,-8,-9,-12,-16,-17,-13,-10,-5,-2,1,11,19,22,26,32,41,51,47,22,3,-6,-13,-18,-13,-10,-8,-8,-8,-7,-6,-6},
    {17,20,17,17,23,32,35,29,31,27,26,35,55,84,65,50,47,57,79,81,44,30,23,25,29,19,15,14,13,12,10,10,9},
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {-6,16,30,40,58,70,49,6,-38,-64,-77,-98,-113,-83,-24,-1,11,23,33,31,12,7,3,1,-2,-2,-2,-3,-4,-5,-6,-9,-13},
    {4,6,7,8,11,14,18,16,18,16,14,17,23,25,38,37,27,16,-5,-26,-6,4,9,14,18,11,7,4,2,0,-1,-1,-1},
    {2,5,4,4,2,-3,-5,-1,6,17,32,57,92,105,17,-6,-13,-10,-4,20,-1,-9,-12,-18,-22,-16,-12,-9,-7,-5,-3,-1,0},
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {2,2,1,1,1,0,-2,-2,-3,-4,-5,-11,-21,-28,-34,-43,-44,-46,-36,-20,-16,-9,-4,-3,-2,-1,0,0,0,0,0,0,0},
    {-2,-3,-3,-3,-2,-1,1,2,3,4,5,5,1,-38,-73,-76,-55,-33,11,94,78,40,12,0,-1,1,2,3,3,3,3,4,5},
    {4,2,0,-1,-3,-5,-7,-7,-8,-7,-7,-13,-27,-36,-12,-3,-4,-16,-42,-75,-36,1,30,63,99,70,52,39,25,14,8,7,8},
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {-5,-9,-14,-22,-24,-20,-4,14,11,-12,-30,-55,-88,-87,-17,17,33,54,62,50,22,12,6,4,-6,-6,-5,-6,-7,-9,-6,-5,-5},
    {-13,-18,-15,-15,-16,-16,-14,-8,-7,-7,-8,-11,-13,-10,-4,6,15,28,44,60,36,23,15,17,22,11,6,2,-3,-9,-10,-10,-11},
    {-26,-33,-29,-30,-39,-55,-40,8,82,126,126,126,126,99,64,55,56,70,97,126,126,126,126,126,72,-15,-49,-62,-66,-76,-71,-71,-72},
    {-6,-9,-9,-10,-13,-19,-22,-18,-18,-15,-12,-10,9,59,60,51,37,21,1,-15,-24,-19,-14,-15,-16,-10,-7,-6,-4,-3,-2,-2,-1},
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {4,4,3,3,4,6,6,5,8,10,9,8,-7,-78,-66,2,-3,-5,-91,-84,-7,11,14,15,15,9,6,4,3,3,2,1,0},
    {8,5,5,2,-1,1,56,65,71,83,71,64,64,36,-25,-33,-38,-63,-118,-99,-25,-1,6,10,16,-2,1,5,6,5,5,7,8},
    {0,1,2,2,2,0,-2,-4,-7,-10,-15,-31,-65,-85,-50,-21,5,31,45,22,-11,-17,-15,-14,-13,-7,-3,-2,0,0,1,1,2},
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {2,2,0,-1,-2,-5,-7,-8,-11,-11,-11,-14,-22,-33,-27,-23,-21,-27,-41,-54,-45,-42,-39,-42,-32,9,38,64,93,126,126,126,126},
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {-6,-7,-6,-6,-7,-10,-11,-10,-12,-12,-14,-28,-57,-46,84,39,35,54,122,-21,-36,-21,-12,-11,-12,-8,-7,-7,-6,-5,-4,-4,-3},
    {-11,-14,-11,-12,-12,-8,4,19,36,40,41,46,42,4,-20,-40,-48,-56,-55,-53,-23,-9,-3,0,2,3,2,1,1,1,0,-2,-5},
    {-9,10,23,41,77,121,126,85,50,0,-30,-56,-79,-77,-43,-27,-20,-17,-19,-15,-11,-6,-5,-4,-4,-3,-2,-2,-2,-2,-3,-4,-6},
    {2,3,3,5,6,6,3,0,-4,-7,-8,-11,-7,25,33,26,23,24,33,22,0,1,4,7,12,8,6,4,3,2,1,1,1},
    {-1,-1,0,1,2,3,3,2,1,0,-2,-4,-8,-19,-29,-41,-47,-46,-27,24,47,47,37,28,15,-3,-10,-13,-11,-8,-4,-3,-3},
    {4,6,5,5,4,2,-3,-8,-10,-8,-1,17,48,62,32,3,-22,-49,-60,-52,-16,-2,3,3,2,1,1,0,0,2,3,3,2},
    {-3,-4,-4,-3,-1,1,2,4,7,7,8,14,31,53,55,59,61,63,58,24,-12,-32,-44,-68,-91,-55,-36,-23,-7,3,7,4,-5},
    {-18,-21,-16,-14,-22,-35,-48,-42,-39,-22,-6,12,57,126,126,126,126,126,126,67,-4,-33,-33,-54,-82,-43,-30,-26,-18,-10,-6,-3,-1},
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {-33,-38,-31,-30,-31,-38,-33,-6,10,6,-2,-1,-13,-39,-25,-13,-9,9,37,74,60,47,49,59,76,44,35,27,12,-16,-19,-40,-61},
    {-11,-12,-9,-9,-10,-13,-14,-10,-8,-5,-5,-8,-15,-21,-20,-18,-13,-7,2,17,9,-6,-23,-61,-126,-126,-126,-126,-126,-120,-79,-41,8},
    {-3,0,2,3,5,6,6,5,4,1,-2,-6,-14,-27,-29,-32,-36,-43,-51,-49,-31,-22,-12,0,21,31,39,45,48,48,40,36,36},
    {94,126,126,126,126,126,99,54,28,-17,-31,-41,-60,-88,-59,-44,-35,-34,-38,-39,-23,-18,-14,-16,-18,-10,-7,-5,-3,-2,-2,-4,-3},
    {24,29,26,29,45,75,96,85,80,50,24,-1,-34,-63,-33,-23,-19,-25,-33,-42,-23,-14,-10,-8,-8,-3,-1,0,2,4,5,7,10},
    {126,121,70,31,-13,-76,-126,-126,-126,-82,-48,-33,-23,-20,-17,-16,-14,-12,-8,-1,-1,-1,-1,-1,0,0,-1,-2,-4,-6,-6,-6,-6},
    {0,2,2,4,5,7,8,6,7,6,6,9,15,19,11,-2,-18,-43,-79,-121,-95,-71,-45,-26,1,15,19,16,9,-5,-14,-22,-31},
    {-9,-11,-10,-10,-13,-19,-20,-16,-15,-12,-9,-9,-9,-14,-24,-21,-14,2,37,104,89,66,46,38,31,14,8,5,5,7,6,5,4},
    {-6,-6,-4,-3,-3,-1,1,3,6,9,13,24,46,62,63,72,73,74,61,45,32,19,11,9,8,4,2,1,0,-1,-1,-1,-2}
};
static constexpr float scale3[33] = {
    0.0023191592f,0.0022450006f,0.0030572824f,0.0035440351f,0.0031788838f,0.0025455458f,0.0025427274f,
    0.0033044566f,0.0035401352f,0.0045847413f,0.0053944071f,0.00449125f,0.0032790315f,0.0026916335f,
    0.0038703224f,0.0044480995f,0.0045880997f,0.0039831139f,0.0032200497f,0.0027645312f,0.0037892102f,
    0.0046573938f,0.0052171643f,0.004129414f,0.003015996f,0.0038289996f,0.0040680133f,0.0039099175f,
    0.0034446574f,0.0028163923f,0.0026635628f,0.0022938133f,0.0018400998f,
};
// clang-format on
template <size_t M, size_t N>
void dense(const float* in, const signed char (&weights)[M][N], const float (&scale)[N], float (&out)[N]) {
    for (size_t j = 0; j < N; ++j) out[j] = weights[M - 1][j];
    for (size_t i = 0; i + 1 < M; ++i) {
        if (in[i] == 0) continue;
        for (size_t j = 0; j < N; ++j) out[j] += in[i] * weights[i][j];
    }
    for (size_t j = 0; j < N; ++j) out[j] = max(0.f, out[j] * scale[j]);
}
void observe(const Sample& s, int sign, double* votes) {
    float a[64], b[48], h[40], prob[Sample::Bins];
    dense(s.x, layer0, scale0, a);
    dense(a, layer1, scale1, b);
    dense(b, layer2, scale2, h);
    dense(h, layer3, scale3, prob);
    for (int k = -Sample::Mid; k <= Sample::Mid; ++k)
        votes[k + Sample::Mid] += .5 * prob[Sample::Mid + k * sign];
}
} // namespace aim

} // namespace crescent

DART_MAIN(crescent::Bot)
