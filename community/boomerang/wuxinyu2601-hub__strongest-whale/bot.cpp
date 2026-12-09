#include "dart.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <queue>
#include <vector>
using namespace dart;

// Round 1 ablation confirmed fixed priors outperform noisy per-game dynamic weights (+24.8 duel, +7.9 overall).
#define USE_DYNAMIC_WEIGHTS 0

struct Bot {
    Obs history[32];
    Action past[32];
    bool valid[32] = {};
    int ux[16] = {1000, 924, 707, 383, 0, -383, -707, -924, -1000, -924, -707, -383, 0, 383, 707, 924};
    int uy[16] = {0, 383, 707, 924, 1000, 924, 707, 383, 0, -383, -707, -924, -1000, -924, -707, -383};
    int seat = 0;
    i64 lastmx = 0, lastmy = 0;

    static constexpr int H = 13, branches = 7;
    struct V { i64 x = 0, y = 0; };
    static V pos(const Player& p) { return {p.x, p.y}; }
    static V pos(const Dart& d) { return {d.x, d.y}; }
    static V sub(V a, V b) { return {a.x - b.x, a.y - b.y}; }
    static V add(V a, V b) { return {a.x + b.x, a.y + b.y}; }
    static V mul(V a, i64 n) { return {a.x * n, a.y * n}; }
    static V unit(V a, i64 n = 1000) { V v; scale_to(a.x, a.y, n, v.x, v.y); return v; }
    static double length(V a) { return std::sqrt(double(a.x * a.x + a.y * a.y)); }
    static double dist(V a, V b) { return length(sub(a, b)); }
    static double clamp01(double x) { return std::clamp(x, 0., 1.); }
    static double clearance(V a, V b, V x, V y) {
        V u = sub(a, x), v = sub(sub(b, y), u);
        double f = clamp01(-double(u.x * v.x + u.y * v.y) / std::max(1., double(v.x * v.x + v.y * v.y)));
        double dx = u.x + f * v.x, dy = u.y + f * v.y;
        return std::sqrt(dx * dx + dy * dy);
    }

    using Path = std::array<V, H + 1>;
    struct Opp {
        int k = 0, focus = 0, ready = 40, lockEnd = 0;
        double distMe = 1e8, focusDist = 1e8;
        Path paths[branches];
        double weight[branches]{};
    };
    struct LastSeen {
        int tick = -1000;
        V p{}, v{};
        bool armed = false;
    };
    LastSeen lastSeen[MAXP]{};
    int parries[MAXP]{};
    int closeRushes[MAXP]{};
#if USE_DYNAMIC_WEIGHTS
    struct Forecast { int tick = -1; V end[branches]; };
    Forecast forecasts[MAXP][32]{};
    double accuracy[MAXP][branches]{};
    double aimError[MAXP][4]{};
    int observedShot[MAXP]{};
#endif

    struct Rush { int k; Path route; double weight; bool armed; };
    struct Segment { V a, b; bool active = false; };
    struct Flight {
        int k = 0;
        bool real = false;
        double risk = 0;
        std::array<Segment, H> seg{};
        int signal = H;
        int launchH = -10;
    };

    std::vector<std::vector<int>> fields;

    void init(const GameInfo& gi) {
        seat = gi.seat;
        (void)trig_table();
        build_fields(gi);
    }

    bool enemy(int k) const { return k != seat && !is_mate(info(), k); }

    Action drift(const Game& g, int k) const {
        Action a;
        const Player& p = g.p[k];
        a.mx = p.vx * 8;
        a.my = p.vy * 8;
        if (p.st == S_FREE || p.st == S_THROW || p.st == S_THROWN) {
            i64 vx, vy;
            scale_to(a.mx, a.my, info().cfg.run_v, vx, vy);
            if (!standable(info(), p.x + vx, p.y + vy, g.t + 1)) a.mx = a.my = 0;
        }
        return a;
    }

    Game estimate(const Obs& o) const {
        Obs z = o;
        i64 delay = imin(o.t, info().cfg.delay);
        i64 old = o.t - delay;
        if (valid[old % 32] && history[old % 32].t == old) {
            z.p[seat] = history[old % 32].p[seat];
            z.d[seat] = history[old % 32].d[seat];
        }
        z.t = old;
        Game g(info(), z);
        for (int j = 0; j < delay; ++j) {
            Action aa[MAXP];
            for (int k = 0; k < g.n; ++k) aa[k] = drift(g, k);
            if (valid[(old + j) % 32]) aa[seat] = past[(old + j) % 32];
            g.over = false;
            g.step(aa);
        }
        for (int k = 0; k < g.n; ++k) {
            if (k != seat && o.p[k].alive && o.p[k].vis && !g.p[k].alive) {
                g.p[k] = o.p[k];
                g.p[k].team = info().team[k];
                g.p[k].unknown = 0;
            }
        }
        g.p[seat] = o.p[seat];
        g.p[seat].team = info().team[seat];
        g.d[seat] = o.d[seat];
        g.t = o.t;
        g.over = false;
        return g;
    }

    void build_fields(const GameInfo& gi) {
        const Map& m = gi.M();
        for (int w = 0; w <= m.nwave; ++w) {
            i64 t = w ? wave_fall_step(gi.cfg, w - 1) : 0;
            std::vector<int> d(m.nx * m.ny, 1000);
            std::queue<int> q;
            for (int id = 0; id < int(d.size()); ++id) {
                int x = id % m.nx, y = id / m.nx;
                if (m.wave(x, y) < 0 && standable(gi, cell_center(x), cell_center(y), t)) {
                    d[id] = 0;
                    q.push(id);
                }
            }
            while (!q.empty()) {
                int id = q.front();
                q.pop();
                int x = id % m.nx, y = id / m.nx;
                for (int j = 0; j < 4; ++j) {
                    int a = x + (j == 0) - (j == 1), b = y + (j == 2) - (j == 3);
                    if (!m.inside(a, b)) continue;
                    int i = b * m.nx + a;
                    if (d[i] > d[id] + 1 && standable(gi, cell_center(a), cell_center(b), t)) {
                        d[i] = d[id] + 1;
                        q.push(i);
                    }
                }
            }
            fields.push_back(std::move(d));
        }
    }

    void walk(Player& p, V wish, const Map& m, const Config& c) const {
        bool dash = p.st == S_DASH && p.timer > c.dash_post && p.timer <= c.dash_post + c.dash_t;
        bool stun = p.st == S_STUN;
        if (dash) {
            p.vx = rdiv(p.ax * c.dash_v, 1000);
            p.vy = rdiv(p.ay * c.dash_v, 1000);
        } else if (!stun) {
            i64 speed = p.st == S_FREE ? c.run_v : (p.st == S_THROW || p.st == S_THROWN) ? rdiv(c.run_v * c.throw_move, 100) : 0;
            V v = unit(wish, speed);
            i64 dx = v.x - p.vx, dy = v.y - p.vy;
            cap_len(dx, dy, c.acc);
            p.vx += dx;
            p.vy += dy;
        }
        move_body(m, c.body_r, p.x, p.y, p.vx, p.vy);
        if (stun) {
            p.vx = rdiv(p.vx * c.kick_keep, 1000);
            p.vy = rdiv(p.vy * c.kick_keep, 1000);
        }
        if (dash && p.timer == c.dash_post + 1) {
            p.vx = rdiv(p.vx * c.run_v, c.dash_v);
            p.vy = rdiv(p.vy * c.run_v, c.dash_v);
        }
        if (p.timer > 0 && --p.timer == 0) {
            if (p.st == S_THROW) Game::set_state(p, S_THROWN, c.throw_post);
            else if (p.st == S_SLASH) Game::set_state(p, S_SLASHED, c.slash_post);
            else if (p.st == S_KICK) Game::set_state(p, S_KICKED, c.kick_post);
            else Game::set_state(p, S_FREE, 0);
        }
    }

    bool project(Flight& flight, V from, V dir, int start, const Map& m, const Config& c, double* wallDist = nullptr) const {
        dir = unit(dir);
        i64 left = c.range;
        double traveled = 0;
        for (int h = start; h < H && left > 0; ++h) {
            i64 speed = imin(left, imax(c.dart_vmin, c.dart_v - (h - start) * c.dart_dec));
            V to = {from.x + rdiv(dir.x * speed, 1000), from.y + rdiv(dir.y * speed, 1000)};
            i64 x, y;
            bool wall = seg_wall(m, from.x, from.y, to.x, to.y, x, y);
            if (wall) to = {x, y};
            if (h >= 0) flight.seg[h] = {from, to, true};
            traveled += dist(from, to);
            if (wall) {
                if (wallDist) *wallDist = traveled;
                return true;
            }
            from = to;
            left -= speed;
        }
        if (wallDist) *wallDist = 1e9;
        return false;
    }

    static bool clear(const Map& m, V a, V b) { return !wall_between(m, a.x, a.y, b.x, b.y); }
    static Action action(V mv, int act = 0, V aim = {0, 0}) {
        Action a;
        a.mx = mv.x;
        a.my = mv.y;
        a.act = act;
        a.ax = aim.x;
        a.ay = aim.y;
        return a;
    }

    Action decide(const Obs& o) {
        i64 cpuStart = thread_cpu_100ns();
        auto wallStart = std::chrono::steady_clock::now();
        const GameInfo& gi = info();
        const Config& c = gi.cfg;
        const Player& me = o.me();
        if (!me.alive) return {};

        Game g = estimate(o);
        const Map& m = g.LM();
        const bool ffa = c.mode == M_FFA;
        const bool armed = o.my_dart().st == D_HAND;
        const V here = pos(me);
        int living = 0;
        for (int k = 0; k < o.n; ++k) living += bool(o.p[k].alive);
        const bool crowded = ffa && living > 2;

        // Update persistent fog-of-war memory for enemies
        for (int k = 0; k < o.n; ++k) {
            if (!enemy(k)) continue;
            if (o.p[k].alive && o.p[k].vis) {
                lastSeen[k] = {int(o.t), pos(o.p[k]), {o.p[k].vx, o.p[k].vy}, o.d[k].st == D_HAND};
            } else if (!o.p[k].alive) {
                lastSeen[k].tick = -1000;
            }
        }

        std::vector<Opp> foes;
        std::vector<Flight> flights;
        std::vector<Rush> rushes;
        int ready[MAXP];
        std::fill(ready, ready + MAXP, 40);

        // Share one forward pass over observed projectiles (including recall-launch ticks!)
        Game scene = g;
        Flight actual[MAXP]{};
        for (int h = 0; h < H; ++h) {
            Action aa[MAXP];
            Dart before[MAXP];
            for (int k = 0; k < o.n; ++k) {
                before[k] = scene.d[k];
                aa[k] = drift(scene, k);
                if (scene.d[k].st == D_HAND) ready[k] = std::min(ready[k], h);
            }
            scene.over = false;
            scene.step(aa);
            for (int k = 0; k < o.n; ++k) {
                bool flew = dart_flying(before[k].st) || (before[k].st == D_RISE && scene.d[k].st == D_CALL);
                if (k != seat && flew) {
                    actual[k].k = k;
                    actual[k].real = true;
                    actual[k].risk = 120.;
                    actual[k].seg[h] = {pos(before[k]), pos(scene.d[k]), true};
                }
            }
        }

        const double priors[branches] = {.34, .18, .09, .09, .11, .08, .11};
        const double fixedLeadW[4] = {0.18, 0.24, 0.42, 0.16};

        for (int k = 0; k < o.n; ++k) {
            if (actual[k].real) flights.push_back(actual[k]);
            if (!enemy(k) || !g.p[k].alive || g.p[k].unknown) continue;
            const Player& en = g.p[k];
            Opp op{};
            op.k = k;
            op.ready = ready[k];
            op.focus = seat;
            if (en.st != S_FREE && en.st != S_RECALL) {
                op.lockEnd = int(en.timer);
                if (en.st == S_THROW) op.lockEnd += int(c.throw_post);
                else if (en.st == S_SLASH) op.lockEnd += int(c.slash_post);
                else if (en.st == S_KICK) op.lockEnd += int(c.kick_post);
            }

            if (g.d[k].st == D_GROUND) {
                double gap = dist(pos(en), pos(g.d[k])) - c.pick_r;
                if (gap < 3400 && clear(m, pos(en), pos(g.d[k])))
                    op.ready = std::min(op.ready, int(std::ceil(std::max(0., gap) / c.run_v)) + 1);
            }

            // Multi-enemy scenario: each enemy focuses on their own nearest effective opponent (accounting for walls)
            op.distMe = dist(pos(en), here);
            double bestEff = op.distMe + (clear(m, pos(en), here) ? 0. : 2200.);
            op.focusDist = op.distMe;
            for (int j = 0; j < o.n; ++j) {
                if (j == k || j == seat || !g.p[j].alive || g.p[j].unknown || g.p[k].team == g.p[j].team) continue;
                double d = dist(pos(en), pos(g.p[j]));
                double eff = d + (clear(m, pos(en), pos(g.p[j])) ? 0. : 2200.);
                if (eff < bestEff) {
                    bestEff = eff;
                    op.focus = j;
                    op.focusDist = d;
                }
            }

            V toward = sub(pos(g.p[op.focus]), pos(en)), perp = {-toward.y, toward.x};
            V wishes[branches] = {{en.vx, en.vy}, {0, 0}, perp, mul(perp, -1), toward, mul(toward, -1), {en.vx, en.vy}};
            int obsTick = int(imax(0, o.t - c.delay));

            if (o.p[k].st == S_DASH && o.p[k].timer == c.dash_pre + c.dash_t + c.dash_post - 1 && op.distMe < 6500 && op.focus == seat)
                ++closeRushes[k];

            // Potential unseen rush (dash-slash or unarmed dash-kick!)
            if (o.p[k].st == S_FREE && o.p[k].cd == 0 && op.focus == seat && op.distMe < 5600 && op.distMe > 1200) {
                int lag = int(imin(o.t, c.delay)), seen = int(imax(0, o.t - lag - c.delay));
                V target = valid[seen % 32] ? pos(history[seen % 32].me()) : here;
                V dir = unit(sub(target, pos(o.p[k])));
                Player r = o.p[k];
                r.ax = dir.x;
                r.ay = dir.y;
                Game::set_state(r, S_DASH, c.dash_pre + c.dash_t + c.dash_post);
                Rush rush{};
                rush.k = k;
                rush.armed = (g.d[k].st == D_HAND);
                rush.weight = closeRushes[k] ? .78 : .30;
                for (int h = -lag; h < H; ++h) {
                    if (h >= 0) rush.route[h] = pos(r);
                    walk(r, {}, m, c);
                }
                rush.route[H] = pos(r);
                rushes.push_back(rush);
            }

            if (o.p[k].st == S_SLASHED && o.p[k].timer == c.slash_post && obsTick > 0 &&
                valid[obsTick % 32] && history[obsTick % 32].t == obsTick &&
                history[obsTick % 32].d[seat].st == D_GROUND &&
                valid[(obsTick - 1) % 32] && dart_flying(history[(obsTick - 1) % 32].d[seat].st) &&
                dist(pos(o.p[k]), pos(history[obsTick % 32].d[seat])) < c.slash_reach + 50)
                ++parries[k];

#if USE_DYNAMIC_WEIGHTS
            Forecast& matured = forecasts[k][obsTick % 32];
            if (matured.tick == obsTick && o.p[k].vis) {
                for (int b = 0; b < branches; ++b) {
                    double fit = std::exp(-dist(pos(o.p[k]), matured.end[b]) / 850.);
                    accuracy[k][b] += .10 * (fit - accuracy[k][b]);
                }
            }
#endif

            double turn = 0;
            if (o.t >= 3 && valid[(o.t - 3) % 32]) {
                const Player& prev = history[(o.t - 3) % 32].p[k];
                const Player& curr = o.p[k];
                if (prev.vis && prev.st == S_FREE && curr.st == S_FREE && length({prev.vx, prev.vy}) > 160 && length({curr.vx, curr.vy}) > 160)
                    turn = std::clamp(std::atan2(double(prev.vx * curr.vy - prev.vy * curr.vx), double(prev.vx * curr.vx + prev.vy * curr.vy)) / 3., -.4, .4);
            }

            double mass = 0;
            for (int b = 0; b < branches; ++b) {
                Player p = en;
                if (b == 1 && o.p[k].st == S_FREE) {
                    p = o.p[k];
                    p.vx = p.vy = 0;
                }
                if (b >= 2 && o.p[k].st == S_FREE) {
                    p = o.p[k];
                    int lag = int(imin(c.delay, o.t));
                    for (int t = 0; t < lag; ++t) {
                        V wish = wishes[b];
                        if (b == 6) {
                            double a = turn * (t + 1);
                            wish = {i64(std::cos(a) * en.vx - std::sin(a) * en.vy), i64(std::sin(a) * en.vx + std::cos(a) * en.vy)};
                        }
                        Player next = p;
                        walk(next, wish, m, c);
                        if (standable(gi, next.x, next.y, o.t - lag + t)) p = next;
                    }
                }
                op.paths[b][0] = pos(p);
                for (int h = 0; h < H; ++h) {
                    V wish = wishes[b];
                    if (b == 6) {
                        double a = turn * (h + 1 + c.delay);
                        wish = {i64(std::cos(a) * en.vx - std::sin(a) * en.vy), i64(std::sin(a) * en.vx + std::cos(a) * en.vy)};
                    }
                    Player next = p;
                    walk(next, wish, m, c);
                    if (standable(gi, next.x, next.y, o.t + h) || next.st == S_DASH || next.st == S_STUN) p = next;
                    else { p.vx = p.vy = 0; }
                    op.paths[b][h + 1] = pos(p);
                }
#if USE_DYNAMIC_WEIGHTS
                op.weight[b] = priors[b] * std::exp(5.5 * accuracy[k][b]);
#else
                op.weight[b] = priors[b];
#endif
                mass += op.weight[b];
            }
#if USE_DYNAMIC_WEIGHTS
            Forecast& prediction = forecasts[k][(o.t + 5) % 32];
            prediction.tick = int(o.t + 5);
            for (int b = 0; b < branches; ++b) {
                op.weight[b] /= mass;
                prediction.end[b] = op.paths[b][5];
            }
#else
            for (int b = 0; b < branches; ++b) op.weight[b] /= mass;
#endif
            foes.push_back(op);

            // Return/recall bend branches
            if (o.d[k].st == D_BACK || o.d[k].st == D_CALL) {
                int lag = int(imin(c.delay, o.t));
                for (int b : {1, 4}) {
                    Flight f{};
                    f.k = k;
                    f.real = true;
                    f.risk = 82.;
                    Dart d = o.d[k];
                    bool differs = false;
                    for (int h = -lag; h < H; ++h) {
                        V owner = h < 0 ? pos(o.p[k]) : op.paths[b][h + 1], from = pos(d);
                        i64 speed = dart_step_len(c, d);
                        V to = dist(from, owner) <= speed ? owner : add(from, unit(sub(owner, from), speed));
                        i64 x, y;
                        bool wall = !(d.st == D_CALL && c.recall_wall) && seg_wall(m, from.x, from.y, to.x, to.y, x, y);
                        if (wall) to = {x, y};
                        if (h >= 0) {
                            f.seg[h] = {from, to, true};
                            if (!actual[k].seg[h].active || dist(to, actual[k].seg[h].b) > 290) differs = true;
                        }
                        if (wall || dist(to, owner) <= c.catch_r) break;
                        d.x = to.x;
                        d.y = to.y;
                        ++d.age;
                    }
                    if (differs) flights.push_back(f);
                }
            }

            if (op.focusDist > 8800 && op.distMe > 8200) continue;

            // Phantom throws: enemy targets their OWN focus (not all 3 shooting me!)
            int lag = int(imin(o.t, c.delay));
            int earliest = (o.d[k].st == D_HAND && o.p[k].st != S_THROW) ? int(imax(0, o.p[k].timer)) - lag : ready[k];

            if (op.focus == seat) {
                // Strong anti-prediction evasion using EXACT intercept lead (delay + throw_pre + flightTicks)
                int flightEst = int(std::clamp(op.distMe / 760., 2., 10.));
                int exactLead = int(c.delay + c.throw_pre) + flightEst;
                int dynLeads[4] = {0, std::max(3, exactLead / 2), exactLead, std::min(16, exactLead + 3)};
                for (int s : {0, 2, 4}) {
                    int at = earliest + s;
                    if (at + c.throw_pre >= H) continue;
                    int old = int(iclamp(o.t + at - c.delay, 0, o.t));
                    Player seen = (valid[old % 32] && history[old % 32].t == old) ? history[old % 32].me() : me;
                    V from = at < 0 ? add(pos(o.p[k]), mul({o.p[k].vx, o.p[k].vy}, at + lag)) : op.paths[0][at];
                    bool hidden = cell_of_point(c, m, seen.x, seen.y, o.t) == C_GRASS && !seen.expose && armed && dist(from, pos(seen)) > c.see_r;
                    if (hidden) continue;
                    double baseRisk = (s == 0 ? 48. : s == 2 ? 38. : 24.);
                    for (int a = 0; a < 4; ++a) {
                        Flight f{};
                        f.k = k;
                        f.real = false;
                        f.risk = baseRisk * (0.40 + 1.80 * fixedLeadW[a]);
                        f.signal = at + int(c.delay) + 1;
                        f.launchH = at;
                        V aim = add(pos(seen), mul({seen.vx, seen.vy}, dynLeads[a]));
                        if (a && (!standable(gi, aim.x, aim.y, o.t) || !clear(m, pos(seen), aim))) {
                            Player proj = seen;
                            for (int i = 0; i < dynLeads[a]; ++i) {
                                Player next = proj;
                                walk(next, {seen.vx, seen.vy}, m, c);
                                if (!standable(gi, next.x, next.y, o.t + i)) break;
                                proj = next;
                            }
                            aim = pos(proj);
                        }
                        project(f, from, sub(aim, from), int(c.throw_pre) + at, m, c);
                        flights.push_back(f);
                    }
                }
            } else {
                // Enemy is fighting op.focus: model stray fire along their duel lane!
                if (op.focusDist < 8500) {
                    const Player& tgt = g.p[op.focus];
                    for (int s : {0, 3}) {
                        int at = earliest + s;
                        if (at + c.throw_pre >= H) continue;
                        V from = at < 0 ? add(pos(o.p[k]), mul({o.p[k].vx, o.p[k].vy}, at + lag)) : op.paths[0][at];
                        for (int lead : {0, 6}) {
                            Flight f{};
                            f.k = k;
                            f.real = false;
                            f.risk = (s == 0 ? 22. : 14.);
                            f.signal = at + int(c.delay) + 1;
                            f.launchH = at;
                            V aim = add(pos(tgt), mul({tgt.vx, tgt.vy}, lead));
                            project(f, from, sub(aim, from), int(c.throw_pre) + at, m, c);
                            flights.push_back(f);
                        }
                    }
                }
                // Secondary target-switch threat only if we're close and visible
                if (o.d[k].st == D_HAND && o.p[k].st == S_FREE && op.distMe < 6800 && op.distMe < op.focusDist + 2200) {
                    int seenIdx = int(imax(0, o.t - 2 * c.delay));
                    Player target = valid[seenIdx % 32] ? history[seenIdx % 32].me() : me;
                    V from = pos(o.p[k]);
                    bool hidden = cell_of_point(c, m, target.x, target.y, o.t) == C_GRASS && !target.expose && armed && dist(from, pos(target)) > c.see_r;
                    if (!hidden) {
                        for (int lead : {0, 7}) {
                            Flight f{};
                            f.k = k;
                            f.real = false;
                            f.risk = 20.;
                            f.signal = 1;
                            f.launchH = -lag;
                            project(f, from, sub(add(pos(target), mul({target.vx, target.vy}, lead)), from),
                                    int(c.throw_pre - lag), m, c);
                            flights.push_back(f);
                        }
                    }
                }
            }
        }

        // Persistent fog threats (enemies hidden in grass)
        struct FogThreat { V edge; double radius; double weight; };
        std::vector<FogThreat> fog;
        for (int k = 0; k < o.n; ++k) {
            if (!enemy(k) || !o.p[k].alive || o.p[k].vis) continue;
            int age = int(o.t) - lastSeen[k].tick;
            if (age <= 0 || age > 45) continue;
            V edge = add(lastSeen[k].p, mul(lastSeen[k].v, imin(age, 3)));
            double rad = (o.d[k].st == D_HAND ? 4.8 : 2.8) + std::min(1.5, age * 0.05);
            double wt = (o.d[k].st == D_HAND ? (armed ? 3.8 : 6.5) : 1.5) * std::max(0.35, 1.0 - age / 60.);
            fog.push_back({edge, rad, wt});
        }

        int wave = int(iclamp(g.live_fallen, 0, int(fields.size()) - 1));
        int nextWave = int(iclamp(g.live_fallen + 1, 0, int(fields.size()) - 1));
        double nextWaveBlend = (o.t >= c.cstart() - 60) ? clamp01((o.t - (c.cstart() + g.live_fallen * c.cevery() - 50.)) / 50.) : 0.;

        auto terrain = [&](V p, int h, bool simArmed) {
            int x = cell_index(p.x), y = cell_index(p.y);
            if (!m.inside(x, y)) return -45.;
            i64 fall = cell_fall_step(gi, x, y);
            double core = std::min(32, fields[wave][y * m.nx + x]) * .5;
            if (nextWaveBlend > 0.) {
                double core2 = std::min(32, fields[nextWave][y * m.nx + x]) * .5;
                core = core * (1. - nextWaveBlend) + core2 * nextWaveBlend;
            }
            double urge = clamp01((o.t + 100. - c.cstart()) / 100.);
            double v = -core * (.38 + 2.8 * urge);
            if (fall >= 0) v -= 16. * clamp01((o.t + h + 80. - fall) / 80.);
            if (m.at(x, y) == C_GRASS && simArmed) v += ffa ? 4.5 : 3.2;
            for (const FogThreat& ft : fog) v -= ft.weight * std::max(0., ft.radius - dist(p, ft.edge) / 1000.);
            return v;
        };

        auto crossfireScore = [&](V p, int h, double& cfCountOut) {
            double pen = 0.;
            cfCountOut = 0.;
            V armedVec[MAXP];
            double armedDist[MAXP];
            int nArmed = 0;
            for (int i = 0; i < int(foes.size()); ++i) {
                const Opp& q = foes[i];
                if (q.ready > h + 5) continue;
                V ray = sub(q.paths[0][h], p);
                double d = length(ray);
                if (d < 5800. && d > 1.) {
                    armedVec[nArmed] = unit(ray);
                    armedDist[nArmed] = d;
                    ++nArmed;
                    if (q.focus != seat && d < 5500.) {
                        V toFocus = unit(sub(pos(g.p[q.focus]), q.paths[0][h]));
                        V toMe = unit(sub(p, q.paths[0][h]));
                        double cosCone = double(toFocus.x * toMe.x + toFocus.y * toMe.y) / 1e6;
                        if (cosCone > 0.5) {
                            pen += 2.2 * (5.5 - d / 1000.);
                            cfCountOut += 0.7;
                        }
                    }
                }
            }
            for (int i = 0; i < nArmed; ++i) {
                for (int j = i + 1; j < nArmed; ++j) {
                    double d1 = armedDist[i], d2 = armedDist[j];
                    if (d1 > 5500. || d2 > 5500.) continue;
                    double cosAng = double(armedVec[i].x * armedVec[j].x + armedVec[i].y * armedVec[j].y) / 1e6;
                    double closeness = (5.5 - std::max(d1, d2) / 1000.);
                    if (cosAng > 0.5) {
                        cfCountOut += 1.0;
                        pen += 2.0 + 1.4 * closeness;
                    } else {
                        double pincer = 1.0 - cosAng;
                        cfCountOut += 0.8 * pincer;
                        pen += (1.8 + 1.6 * closeness) * pincer;
                    }
                }
            }
            return pen;
        };

        auto strategic = [&](V p, int h, bool simArmed, const Dart& simDart) {
            double value = terrain(p, h, simArmed);
            const Opp* danger = nullptr;
            const Opp* prey = nullptr;
            double bestThreat = -1., bestPrey = -1.;
            double multiNearPen = 0.;
            int nearArmedCount = 0;
            for (const Opp& q : foes) {
                double d = dist(p, q.paths[0][h]);
                bool los = clear(m, p, q.paths[0][h]);
                bool enArmed = (q.ready <= h + 4);
                double threat = (enArmed ? 1.0 : 0.32) * (los ? 1.0 : 0.48) * (q.focus == seat ? 1.25 : 0.85) / std::max(1.2, d / 1000.);
                if (threat > bestThreat) {
                    bestThreat = threat;
                    danger = &q;
                }
                if (!enArmed && d < 6500.) {
                    double preyScore = (los ? 1.2 : 0.6) / std::max(1.0, d / 1000.);
                    if (preyScore > bestPrey) {
                        bestPrey = preyScore;
                        prey = &q;
                    }
                }
                if (crowded && enArmed && d < 5700.) {
                    ++nearArmedCount;
                    multiNearPen += (5.7 - d / 1000.) * (los ? 1.0 : 0.45);
                }
                if (!simArmed && enArmed && d < 7200. && !los) {
                    value += 2.8;
                }
            }

            if (danger) {
                double d = dist(p, danger->paths[0][h]) / 1000.;
                int readyAt = danger->ready;
                double ideal = simArmed ? (readyAt < h + 4 ? (crowded ? 5.3 : 4.3) : 1.5) : 6.7;
                double pressure = (crowded && nearArmedCount >= 2) ? 0.35 : 1.0;
                value -= std::max(0., d - ideal) * (readyAt > h + 5 && simArmed ? 3.0 : 1.25) * pressure
                       + std::max(0., ideal - d) * (simArmed ? 2.7 : 3.1);

                if (crowded && simArmed && prey && nearArmedCount <= 1) {
                    double dp = dist(p, prey->paths[0][h]) / 1000.;
                    value -= std::max(0., dp - 2.2) * 1.9;
                }

                if (crowded) {
                    double primaryNear = (danger->ready <= h + 4 && d < 5.7) ? (5.7 - d) : 0.;
                    value -= 4.4 * std::max(0., multiNearPen - primaryNear);
                    if (nearArmedCount >= 2) value -= 2.2 * (nearArmedCount - 1);
                    double cfCnt = 0.;
                    value -= crossfireScore(p, h, cfCnt);
                }

                if (!ffa && simArmed && g.d[danger->k].st == D_GROUND) {
                    double ed = dist(danger->paths[0][h], pos(g.d[danger->k]));
                    if (ed > 2000) value += 5.0 * clamp01(1. - std::abs(dist(p, pos(g.d[danger->k])) - 1100.) / 2600.);
                }
            }

            if (simDart.st == D_GROUND) {
                double retrieve = dist(p, pos(simDart)) / 1000.;
                value -= std::min(6.5, retrieve) * 1.8;
            }
            return value;
        };

        struct Plan {
            Action a;
            int wait = 0;
            V aim{};
            double bonus = 0;
            int stop = H;
            V turn{};
        };
        double bestValue = -1e20;
        Action best{};
        int count = 0;

        auto evaluate = [&](const Plan& plan) {
            ++count;
            Player p = me;
            Path path;
            path[0] = here;
            bool blocked[MAXP] = {};
            double value = plan.bonus;
            double worst[128] = {};
            double meleeRisk[MAXP] = {};
            double strikeKill[MAXP] = {};
            Flight own{};
            bool released = false;
            Dart myDart = o.my_dart();
            bool simArmed = (myDart.st == D_HAND);
            double returnHit[MAXP][branches] = {};
            int movable[H + 1] = {};
            V wish = {plan.a.mx, plan.a.my};
            int strike = -100;
            if (plan.a.act == A_MELEE || plan.wait > 0)
                strike = plan.wait + int(armed ? c.slash_pre : c.kick_pre) - 1;

            for (int h = 0; h < H; ++h) {
                int act = (h == 0) ? int(plan.a.act) : 0;
                if (plan.wait > 0 && h == plan.wait) act = A_MELEE;
                if (h == 0 && p.st == S_RECALL && (wish.x || wish.y || act == A_DASH || act == A_MELEE || act == A_THROW)) {
                    p.st = S_FREE;
                    p.timer = 0;
                    if (myDart.st == D_RISE) myDart.st = D_GROUND;
                }
                if (act == A_MELEE) Game::set_state(p, simArmed ? S_SLASH : S_KICK, simArmed ? c.slash_pre : c.kick_pre);
                if (act == A_THROW) Game::set_state(p, S_THROW, c.throw_pre);
                if (act == A_RECALL && p.st == S_FREE && myDart.st == D_GROUND) {
                    Game::set_state(p, S_RECALL, c.recall_pre);
                    myDart.st = D_RISE;
                    myDart.left = c.recall_pre;
                }
                if (act == A_DASH) {
                    Game::set_state(p, S_DASH, c.dash_pre + c.dash_t + c.dash_post);
                    V dir = unit({plan.a.ax, plan.a.ay});
                    p.ax = dir.x;
                    p.ay = dir.y;
                }

                bool air = p.st == S_DASH && p.timer > c.dash_post + 1 && p.timer <= c.dash_post + c.dash_t;
                bool sliding = p.st == S_STUN && p.timer > 1;
                bool wasRecalling = (p.st == S_RECALL);
                movable[h + 1] = movable[h] + (p.st == S_FREE || p.st == S_RECALL);

                walk(p, h >= plan.stop ? plan.turn : wish, m, c);
                V next = pos(p);
                path[h + 1] = next;

                if (wasRecalling && p.st == S_FREE && myDart.st == D_RISE) {
                    myDart.st = D_CALL;
                    myDart.age = 0;
                    value += 14. * (1. - 0.03 * h);
                }

                if (dart_flying(myDart.st)) {
                    V from = pos(myDart), to;
                    i64 speed = dart_step_len(c, myDart);
                    if (myDart.st == D_OUT) {
                        speed = imin(speed, myDart.left);
                        myDart.left -= speed;
                        to = add(from, {rdiv(myDart.vx * speed, 1000), rdiv(myDart.vy * speed, 1000)});
                    } else {
                        to = dist(from, next) <= speed ? next : add(from, unit(sub(next, from), speed));
                    }
                    i64 x, y;
                    if (!(myDart.st == D_CALL && c.recall_wall) && seg_wall(m, from.x, from.y, to.x, to.y, x, y)) {
                        to = {x, y};
                        myDart.st = D_GROUND;
                    }
                    own.seg[h] = {from, to, true};
                    released = true;
                    if (myDart.st == D_CALL || myDart.st == D_BACK) {
                        for (const Opp& q : foes) {
                            for (int b = 0; b < branches; ++b) {
                                double miss = clearance(from, to, q.paths[b][h], q.paths[b][h + 1]);
                                returnHit[q.k][b] = std::max(returnHit[q.k][b], clamp01((760. - miss) / 260.) / (1. + .08 * h));
                            }
                        }
                        if (clearance(from, to, path[h], next) <= c.catch_r) {
                            myDart.st = D_HAND;
                            simArmed = true;
                            value += 11. * (1. - 0.04 * h);
                        }
                    }
                    myDart.x = to.x;
                    myDart.y = to.y;
                    ++myDart.age;
                    if (myDart.st == D_OUT && myDart.left <= 0) {
                        myDart.st = D_BACK;
                        myDart.age = 0;
                    }
                }

                if (myDart.st == D_GROUND && dist(next, pos(myDart)) <= c.pick_r) {
                    myDart.st = D_HAND;
                    simArmed = true;
                    value += 15. * (1. - 0.04 * h);
                }

                if (plan.a.act == A_THROW && h + 1 == c.throw_pre) {
                    project(own, next, {plan.a.ax, plan.a.ay}, int(c.throw_pre), m, c);
                    released = true;
                    simArmed = false;
                    myDart.st = D_OUT;
                }

                if (!air && !sliding && !standable(gi, p.x, p.y, o.t + h)) {
                    value -= 300. - h * 12.;
                    break;
                }

                if (h == strike) {
                    V aim = plan.wait ? plan.aim : V{plan.a.ax, plan.a.ay};
                    aim = unit(aim);
                    for (const Flight& f : flights) {
                        if (armed && f.real && f.seg[h].active && !blocked[f.k]) {
                            V ray = sub(f.seg[h].a, next);
                            double d = length(ray);
                            if (d <= c.slash_reach && ray.x * aim.x + ray.y * aim.y >= d * c.block_cos && clear(m, next, f.seg[h].a)) {
                                blocked[f.k] = true;
                                double separation = dist(f.seg[h].a, pos(g.p[f.k]));
                                value += (10. + 11. * clamp01((separation - 800.) / 3500.)) * (1. - .06 * h);
                            }
                        }
                    }
                    for (const Opp& q : foes) {
                        double hit = 0, lethalKick = 0;
                        for (int b = 0; b < branches; ++b) {
                            V ray = sub(q.paths[b][h + 1], next);
                            double d = length(ray);
                            if (d <= (armed ? c.slash_reach : c.kick_reach) &&
                                (d <= c.body_r || ray.x * aim.x + ray.y * aim.y >= d * c.slash_cos) &&
                                clear(m, next, q.paths[b][h + 1])) {
                                hit += q.weight[b];
                                if (!armed) {
                                    Player kicked{};
                                    kicked.x = q.paths[b][h + 1].x;
                                    kicked.y = q.paths[b][h + 1].y;
                                    V vel = unit(d > 0 ? ray : aim, c.kick_v);
                                    kicked.vx = vel.x;
                                    kicked.vy = vel.y;
                                    Game::set_state(kicked, S_STUN, c.kick_stun);
                                    for (int t = 0; t < c.kick_stun; ++t) walk(kicked, {}, m, c);
                                    if (!standable(gi, kicked.x, kicked.y, o.t + h + c.kick_stun)) lethalKick += q.weight[b];
                                }
                            }
                        }
                        if (hit > 0.) {
                            strikeKill[q.k] = std::max(strikeKill[q.k], armed ? hit : std::min(1., hit * 0.85));
                            value += (hit * (armed ? 56. : 19.) + lethalKick * 48.) * (1. - .08 * h);
                        }
                    }
                }

                for (size_t j = 0; j < flights.size() && j < 128; ++j) {
                    const Flight& f = flights[j];
                    const Segment& s = f.seg[h];
                    if (!s.active || (f.real && blocked[f.k])) continue;
                    double d = clearance(s.a, s.b, path[h], next);
                    double pad = f.real ? 310. : 450.;
                    double risk = clamp01((c.body_r + c.dart_r + pad - d) / (f.real ? pad : pad + 150.));
                    if (risk <= 0.) continue;
                    if (!f.real && h >= f.signal) {
                        int reaction = movable[h + 1] - movable[std::max(0, f.signal)];
                        risk *= reaction >= 4 ? .55 : reaction >= 2 ? .85 : 1.2;
                    }
                    if (!f.real && strike >= 0 && f.launchH > strike && strikeKill[f.k] > 0.) {
                        risk *= (1. - 0.8 * strikeKill[f.k]);
                    }
                    if (f.real && d < c.body_r + c.dart_r) risk += .30 * clamp01((c.body_r + c.dart_r - d) / 350.);
                    if (released && own.seg[h].active && dist(s.a, own.seg[h].a) > 2 * c.dart_r &&
                        clearance(s.a, s.b, own.seg[h].a, own.seg[h].b) < 2 * c.dart_r && dist(s.a, path[h]) > 1350)
                        risk *= .14;
                    worst[j] = std::max(worst[j], f.risk * risk / (1. + (f.real ? .11 : .07) * h));
                }

                for (const Opp& q : foes) {
                    double d = std::min(dist(next, q.paths[0][h + 1]), dist(next, q.paths[4][h + 1]) + 350.);
                    if (d > 2300.) continue;
                    double risk = (q.ready <= h ? 40. : simArmed ? 9. : 16.) * clamp01((2050. - d) / 840.) / (1. + .085 * h);
                    if (q.ready > h && d < 2250.) {
                        V kickDir = sub(next, q.paths[0][h + 1]);
                        Player kicked{};
                        kicked.x = next.x;
                        kicked.y = next.y;
                        V vel = unit(kickDir, c.kick_v);
                        kicked.vx = vel.x;
                        kicked.vy = vel.y;
                        Game::set_state(kicked, S_STUN, c.kick_stun);
                        for (int t = 0; t < c.kick_stun; ++t) walk(kicked, {}, m, c);
                        if (!standable(gi, kicked.x, kicked.y, o.t + h + c.kick_stun))
                            risk = std::max(risk, 58. * clamp01((2150. - d) / 750.) / (1. + .08 * h));
                    }
                    const auto& p0 = o.p[q.k];
                    if ((p0.st == S_SLASHED || p0.st == S_KICKED || p0.st == S_STUN) && p0.timer > h + c.delay) risk *= .1;
                    if (strike >= 0 && h >= strike && strikeKill[q.k] > 0.) risk *= (1. - 0.85 * strikeKill[q.k]);
                    meleeRisk[q.k] = std::max(meleeRisk[q.k], risk);
                }

                if (h >= 1 && h <= 7) {
                    for (const Rush& r : rushes) {
                        double d = dist(next, r.route[h + 1]);
                        if (d > 2000.) continue;
                        double base = r.armed ? 36. : 18.;
                        if (!r.armed && d < 1900.) {
                            V away = unit(sub(next, r.route[h + 1]), 2700);
                            V end = add(next, away);
                            if (!standable(gi, end.x, end.y, o.t + h + c.kick_stun) && clear(m, next, end)) base = 52.;
                        }
                        double risk = r.weight * base * clamp01((1900. - d) / 700.) / (1. + .09 * h);
                        if (strike >= 0 && strike <= h && strikeKill[r.k] > 0.) risk *= (1. - 0.75 * strikeKill[r.k]);
                        meleeRisk[r.k] = std::max(meleeRisk[r.k], risk);
                    }
                }

                if (h == 3 || h == 8 || h == H - 1) value += strategic(next, h + 1, simArmed, myDart) * (h == H - 1 ? .56 : .22);
            }

            if (crowded && plan.a.act == A_DASH) {
                double cfEnd = 0.;
                crossfireScore(path[6], 6, cfEnd);
                value -= 2.5 * cfEnd;
            }

            for (const Opp& q : foes) {
                value -= meleeRisk[q.k];
                for (int b = 0; b < branches; ++b) value += returnHit[q.k][b] * q.weight[b] * 40.;
                if (q.ready < 5 && q.focus == seat && dist(here, q.paths[0][0]) < 7200) {
                    V r = unit(sub(q.paths[0][0], here)), v = sub(path[4], here);
                    value += 4.5 * std::abs(r.x * v.y - r.y * v.x) / 1000000.;
                }
            }

            double knownRisk[MAXP] = {};
            double phantomMax[MAXP] = {};
            double phantomSum[MAXP] = {};
            for (size_t j = 0; j < flights.size() && j < 128; ++j) {
                int fk = flights[j].k;
                if (flights[j].real) {
                    knownRisk[fk] = std::max(knownRisk[fk], worst[j]);
                } else if (worst[j] > 0.) {
                    phantomMax[fk] = std::max(phantomMax[fk], worst[j]);
                    phantomSum[fk] += worst[j];
                }
            }
            for (int k = 0; k < MAXP; ++k) {
                value -= knownRisk[k];
                value -= phantomMax[k] * 0.78 + std::max(0., phantomSum[k] - phantomMax[k]) * 0.12;
            }

            if (wish.x == lastmx && wish.y == lastmy && plan.a.act == 0) value += .18;
            if (value > bestValue) {
                bestValue = value;
                best = plan.a;
            }
            return value;
        };

        auto withinBudget = [&] {
            if (count >= 420) return false;
            i64 now = thread_cpu_100ns();
            if (now >= 0 && cpuStart >= 0) return (now - cpuStart) < 68000;
            double wall = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wallStart).count();
            return wall < 6.5;
        };

        double keepRecallBonus = 0.;
        if (me.st == S_RECALL) {
            keepRecallBonus = 13.0 + (c.recall_pre - me.timer) * 1.8;
        }

        std::vector<std::pair<double, V>> moves;
        for (int i = -1; i < 16; ++i) {
            V mv = i < 0 ? V{} : V{ux[i], uy[i]};
            double v = evaluate({action(mv), 0, {}, (me.st == S_RECALL && !mv.x && !mv.y) ? keepRecallBonus : 0.});
            if (i >= 0 && withinBudget()) v = std::max(v, evaluate({action(mv), 0, {}, -.45, 5}));
            if (i >= 0 && withinBudget()) {
                for (int bend : {-4, 4}) {
                    int dir = (i + bend + 16) % 16;
                    v = std::max(v, evaluate({action(mv), 0, {}, -.5, 4, {ux[dir], uy[dir]}}));
                }
            }
            moves.push_back({v, mv});
        }

        if (withinBudget()) {
            auto coarse = moves;
            std::stable_sort(coarse.begin(), coarse.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            for (int i = 0; i < 4; ++i) {
                V u = coarse[i].second;
                if (!u.x && !u.y) continue;
                for (int side : {-1, 1}) {
                    V mv = unit({u.x * 981 - side * u.y * 195, u.y * 981 + side * u.x * 195});
                    double v = evaluate({action(mv)});
                    if (withinBudget()) v = std::max(v, evaluate({action(mv), 0, {}, -.4, 6}));
                    moves.push_back({v, mv});
                }
                if (withinBudget()) {
                    evaluate({action(u), 0, {}, -.45, 2, {}});
                    evaluate({action(u), 0, {}, -.55, 3, {-u.x, -u.y}});
                }
            }
        }

        std::stable_sort(moves.begin(), moves.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        bool free = (me.st == S_FREE);
        bool canSwing = free || (g.dash_moving(me) && c.dash_slash);

        // Start Recall only when genuinely advantageous & safe (prevents stutter-recall!)
        if (free && o.my_dart().st == D_GROUND) {
            double d = dist(here, pos(o.my_dart()));
            bool dartBlocked = !clear(m, here, pos(o.my_dart()));
            bool dartInPit = !standable(gi, o.my_dart().x, o.my_dart().y, o.t + 5);
            double bonus = (d > 2400 || dartBlocked || dartInPit) ? 8.5 : (d > 1500 ? 3.5 : -4.0);
            int exposedThreats = 0;
            for (const Opp& q : foes) {
                if (dist(q.paths[0][0], pos(o.my_dart())) < 2200 && d > 1500) bonus += 4.5;
                if (q.ready <= 6 && dist(q.paths[0][0], here) < 7200 && clear(m, here, q.paths[0][0])) {
                    bonus -= 8.0;
                    ++exposedThreats;
                } else if (q.ready <= 6 && !clear(m, here, q.paths[0][0])) {
                    bonus += 2.5;
                }
            }
            if (exposedThreats == 0 || dartInPit || bonus > -1.0) {
                evaluate({action({}, A_RECALL), 0, {}, bonus});
            }
        }

        // Melee, Dash-Slash (up to 4.5m w=3,4,5!), Pit-Kick & Parry
        if (canSwing) {
            int preSteps = int(armed ? c.slash_pre : c.kick_pre);
            for (const Opp& q : foes) {
                if (dist(here, q.paths[0][0]) > 4800) continue;
                Player imm = me;
                Game::set_state(imm, armed ? S_SLASH : S_KICK, preSteps);
                for (int t = 0; t < preSteps; ++t) walk(imm, {}, m, c);
                for (int b : {0, 1, 4, 6}) {
                    evaluate({action({}, A_MELEE, sub(q.paths[b][preSteps], pos(imm))), 0, {}, -2.8});
                }
                if (!free) continue;
                bool vuln = (q.ready > 5 || q.lockEnd >= 4 || g.p[q.k].st == S_RECALL);
                for (int w : {1, 2, 3, 4, 5}) {
                    if (!withinBudget()) break;
                    V aimDir = sub(q.paths[0][w + preSteps], here), mv = unit(aimDir);
                    if (w <= 4 && dist(here, q.paths[0][w + preSteps]) < (armed ? c.slash_reach : c.kick_reach) + (w + 1) * c.run_v) {
                        Player app = me;
                        for (int t = 0; t < w; ++t) walk(app, mv, m, c);
                        Game::set_state(app, armed ? S_SLASH : S_KICK, preSteps);
                        for (int t = 0; t < preSteps; ++t) walk(app, {}, m, c);
                        evaluate({action(mv), w, sub(q.paths[0][w + preSteps], pos(app)), -3.0});
                    }
                    if (me.cd == 0 && w >= 3 && withinBudget()) {
                        for (int tb : {0, 1}) {
                            if (tb == 1 && !withinBudget()) break;
                            V tpos = q.paths[tb][w + preSteps];
                            double td = dist(here, tpos);
                            if (td > (armed ? c.slash_reach : c.kick_reach) + (w - 1) * c.dash_v + 600) continue;
                            V dmv = unit(sub(tpos, here));
                            Player app = me;
                            Game::set_state(app, S_DASH, c.dash_pre + c.dash_t + c.dash_post);
                            app.ax = dmv.x;
                            app.ay = dmv.y;
                            for (int t = 0; t < w; ++t) walk(app, dmv, m, c);
                            Game::set_state(app, armed ? S_SLASH : S_KICK, preSteps);
                            for (int t = 0; t < preSteps; ++t) walk(app, {}, m, c);
                            V cut = sub(tpos, pos(app));
                            double cost = crowded ? (vuln ? -9.0 : -14.0) : (vuln ? -4.5 : -7.5);
                            evaluate({action(dmv, A_DASH, dmv), w, cut, cost});
                        }
                    }
                }
            }
            for (const Flight& f : flights) {
                if (!armed || !f.real) continue;
                for (int w = 0; w <= 5 && withinBudget(); ++w) {
                    int h = w + int(c.slash_pre) - 1;
                    if (h >= H || !f.seg[h].active || (!free && w)) continue;
                    V drop = f.seg[h].a;
                    double d = dist(drop, here);
                    if (d > c.slash_reach + (w + 2) * c.run_v + (g.dash_moving(me) ? 800 : 0)) continue;
                    V mv = w ? unit(sub(drop, here)) : V{};
                    Player app = me;
                    for (int t = 0; t < w; ++t) walk(app, mv, m, c);
                    Game::set_state(app, S_SLASH, c.slash_pre);
                    for (int t = 0; t < c.slash_pre; ++t) walk(app, {}, m, c);
                    V aim = sub(drop, pos(app));
                    evaluate({action(mv, w ? 0 : A_MELEE, aim), w, aim, -1.6});
                }
            }
        }

        // Dash (strict dash discipline: save cooldown for lethal dodges, pits, and confirmed dash-slash/pickup!)
        if (free && me.cd == 0) {
            double dashCost = crowded ? -17.5 : -13.5;
            for (int i = 0; i < 16 && withinBudget(); ++i) {
                V dir = {ux[i], uy[i]};
                evaluate({action(dir, A_DASH, dir), 0, {}, dashCost});
            }
            if (o.my_dart().st == D_GROUND && withinBudget()) {
                double d = dist(here, pos(o.my_dart()));
                if (d > 1200 && d < 3700) {
                    V dir = unit(sub(pos(o.my_dart()), here));
                    evaluate({action(dir, A_DASH, dir), 0, {}, dashCost + 5.5});
                }
            }
        }

        // Throw evaluation
        if (free && armed) {
            double cfNow = 0.;
            if (crowded) crossfireScore(here, 0, cfNow);

            // Emergency counter-clash throw against incoming lethal real darts
            for (const Flight& f : flights) {
                if (!f.real || !withinBudget()) continue;
                int checkH = int(c.throw_pre);
                if (checkH < H && f.seg[checkH].active) {
                    double d = dist(here, f.seg[checkH].a);
                    if (d > 1400 && d < 4600 && clear(m, here, f.seg[checkH].a)) {
                        V mv = moves[0].second;
                        Player rel = me;
                        Game::set_state(rel, S_THROW, c.throw_pre);
                        for (int t = 0; t < c.throw_pre; ++t) walk(rel, mv, m, c);
                        V aim = sub(f.seg[checkH].b, pos(rel));
                        evaluate({action(mv, A_THROW, aim), 0, {}, -4.0});
                    }
                }
            }

            std::vector<int> order(foes.size());
            for (size_t i = 0; i < foes.size(); ++i) order[i] = int(i);
            std::sort(order.begin(), order.end(), [&](int a, int b) {
                double sa = foes[a].distMe - (foes[a].lockEnd > 2 ? 2200. : 0.) - (foes[a].focus != seat ? 1200. : 0.);
                double sb = foes[b].distMe - (foes[b].lockEnd > 2 ? 2200. : 0.) - (foes[b].focus != seat ? 1200. : 0.);
                return sa < sb;
            });

            for (int idx : order) {
                const Opp& q = foes[idx];
                double d = q.distMe;
                if (d > 7800) continue;
                int reach = int(std::clamp(2. + d / 720., 3., 12.));
                int nMv = std::min(4, int(moves.size()));
                for (int j = 0; j < nMv && withinBudget(); ++j) {
                    V mv = moves[j].second;
                    Player release = me;
                    Game::set_state(release, S_THROW, c.throw_pre);
                    for (int t = 0; t < c.throw_pre; ++t) walk(release, mv, m, c);

                    std::array<V, branches> intercepts;
                    V mean{};
                    for (int b = 0; b < branches; ++b) {
                        int arrive = H;
                        i64 travel = 0;
                        for (int h = int(c.throw_pre); h < H; ++h) {
                            travel += imax(c.dart_vmin, c.dart_v - (h - c.throw_pre) * c.dart_dec);
                            if (dist(pos(release), q.paths[b][h + 1]) <= travel + c.body_r * .5) {
                                arrive = h + 1;
                                break;
                            }
                        }
                        intercepts[b] = unit(sub(q.paths[b][arrive], pos(release)));
                        mean = add(mean, mul(intercepts[b], i64(1000 * q.weight[b])));
                    }
                    mean = unit(mean);

                    double bestScore = -1e9;
                    V bestAim{};
                    for (int a = 0; a <= 2 * branches && withinBudget(); ++a) {
                        V aim = a == 2 * branches ? mean : a < branches ? intercepts[a] : add(intercepts[a - branches], mean);
                        Flight shot{};
                        double wallDist = 1e9;
                        bool hitWall = project(shot, pos(release), aim, int(c.throw_pre), m, c, &wallDist);
                        double hit = 0;
                        for (int b = 0; b < branches; ++b) {
                            double prob = 0;
                            for (int h = int(c.throw_pre); h < H && shot.seg[h].active; ++h) {
                                double miss = clearance(shot.seg[h].a, shot.seg[h].b, q.paths[b][h], q.paths[b][h + 1]);
                                if (miss > c.dart_r + c.body_r + 30.) continue;
                                double margin = clamp01((c.dart_r + c.body_r + 30. - miss) / 280.);
                                int reaction = std::max(int(c.delay) + 1, q.lockEnd);
                                double dodgeRate = (q.focus != seat ? .055 : (q.ready > h ? .085 : .14));
                                double dodgeMult = 1. - std::min(.84, std::max(0, h - reaction) * dodgeRate);
                                double block = 1.;
                                if (q.ready <= h - c.slash_pre && h >= reaction + c.slash_pre - 1)
                                    block = parries[q.k] ? .60 : .92;
                                prob = std::max(prob, margin * block * dodgeMult);
                            }
                            hit += prob * q.weight[b];
                        }
                        double wallPen = 0.;
                        if (hitWall && wallDist < d + 1200. && hit < 0.72) {
                            wallPen = (wallDist < d + 300.) ? 0.12 : 0.065;
                        }
                        double net = hit - wallPen;
                        if (net > bestScore) {
                            bestScore = net;
                            bestAim = aim;
                        }
                    }

                    double tax = .29 + .26 * clamp01((d - 2800.) / 2700.);
                    if (crowded) tax += .08 + std::min(.18, .045 * cfNow);
                    if (q.lockEnd >= reach - 1) tax -= .16;
                    else if (g.p[q.k].st == S_RECALL) tax -= .12;
                    if (q.focus != seat) tax -= .10;
                    if (q.ready > reach + 1) tax -= .09;
                    if (o.t > c.cstart() && q.ready <= reach && g.p[q.k].st == S_FREE) tax += .03;

                    if (bestScore > tax - .07) {
                        Action shot = action(mv, A_THROW, bestAim);
                        double gain = 44. * (bestScore - tax);
                        evaluate({shot, 0, {}, gain});
                        if (withinBudget()) {
                            evaluate({shot, 0, {}, gain - .45, 4, {-mv.y, mv.x}});
                            evaluate({shot, 0, {}, gain - .45, 4, {mv.y, -mv.x}});
                        }
                    }
                }
            }
        }

        lastmx = best.mx;
        lastmy = best.my;
        history[o.t % 32] = o;
        past[o.t % 32] = best;
        valid[o.t % 32] = true;
        return best;
    }
};
DART_MAIN(Bot)
