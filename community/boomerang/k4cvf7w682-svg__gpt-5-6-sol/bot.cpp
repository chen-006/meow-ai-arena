#include "dart.hpp"
#include <algorithm>
#include <ctime>
using namespace dart;

// A deliberately small predictive controller.  The important bit is that it first
// advances the delayed observation to the present, then tests a compact set of
// movement/action choices in the exact public physics engine.
struct Bot {
    static constexpr int HS = 64;
    Player my_p[HS];
    Dart my_d[HS];
    Action my_a[HS];
    i64 p_stamp[HS], a_stamp[HS];
    i64 refuge_x = 0, refuge_y = 0, refuge_t = -1000;

    void init(const GameInfo& g) {
        for (int i = 0; i < HS; ++i) p_stamp[i] = a_stamp[i] = -1;
        refuge_x = g.M().width()/2; refuge_y = g.M().height()/2; refuge_t = -1000;
    }

    int nearest_enemy(const Game& g, int who) const {
        int z = -1;
        i64 bd = 0;
        for (int k = 0; k < g.n; ++k) {
            if (k == who || g.p[k].team == g.p[who].team || !g.p[k].alive || g.p[k].unknown) continue;
            i64 d = ilen(g.p[k].x - g.p[who].x, g.p[k].y - g.p[who].y);
            if (z < 0 || d < bd) z = k, bd = d;
        }
        return z;
    }

    // What a player is likely to do for the few unobserved steps.  Existing
    // actions are advanced exactly; a free player keeps moving and attacks the
    // nearest opponent.  This is intentionally conservative when used for foes.
    Action model_action(const Game& g, int who, bool may_start) const {
        Action a;
        const Player& p = g.p[who];
        const Dart& d = g.d[who];
        if (!p.alive || p.unknown) return a;
        if (p.st == S_RECALL) return a; // any movement would incorrectly cancel the known recall
        if (!may_start) {
            // During the hidden DELAY window the last observed velocity is the
            // least assumptive continuation.  Existing dash/stun/action physics
            // still override this movement inside Game::step.
            a.mx = p.vx;
            a.my = p.vy;
            return a;
        }
        int z = nearest_enemy(g, who);
        i64 tx = g.M().width() / 2, ty = g.M().height() / 2;
        if (d.st == D_GROUND) tx = d.x, ty = d.y;
        else if (z >= 0) tx = g.p[z].x, ty = g.p[z].y;
        a.mx = tx - p.x;
        a.my = ty - p.y;
        if (z < 0) return a;
        const Player& q = g.p[z];
        const i64 dx = q.x - p.x, dy = q.y - p.y, dd = ilen(dx, dy);

        if (p.st == S_DASH && g.cf.dash_slash && g.dash_moving(p) && dd < 2350) {
            a.act = A_MELEE; a.ax = dx; a.ay = dy;
        } else if (may_start && p.st == S_FREE) {
            if (d.st == D_HAND && dd < 1550) {
                a.act = A_MELEE; a.ax = dx; a.ay = dy;
            } else if (d.st != D_HAND && dd < 1400) {
                a.act = A_MELEE; a.ax = dx; a.ay = dy;
            } else if (d.st == D_HAND && dd < 5000 &&
                       !wall_between(g.live ? *g.live : g.M(), p.x, p.y, q.x, q.y)) {
                a.act = A_THROW;
                a.ax = dx + q.vx * 5;
                a.ay = dy + q.vy * 5;
            } else if (p.cd == 0 && dd >= 1700 && dd < 3300) {
                a.act = A_DASH; a.ax = dx; a.ay = dy;
            } else if (d.st == D_GROUND && dd > 4200 && ilen(d.x - p.x, d.y - p.y) > 4500) {
                a.mx = a.my = 0; a.act = A_RECALL;
            }
        }
        return a;
    }

    Game present_estimate(const Obs& o) const {
        Game g(info(), o);
        const int lag = int(imin(info().cfg.delay, o.t));
        const i64 start = o.t - lag;
        const int hi = int(start % HS);
        if (p_stamp[hi] == start) {
            g.p[o.seat] = my_p[hi];
            g.d[o.seat] = my_d[hi];
            g.p[o.seat].team = info().team[o.seat];
            g.p[o.seat].unknown = 0;
            g.p[o.seat].px = g.p[o.seat].x;
            g.p[o.seat].py = g.p[o.seat].y;
        }
        g.t = start;
        for (i64 s = start; s < o.t; ++s) {
            Action aa[MAXP];
            for (int k = 0; k < g.n; ++k) {
                if (k == o.seat) {
                    const int h = int(s % HS);
                    aa[k] = a_stamp[h] == s ? my_a[h] : Action();
                } else {
                    // Do not invent a new attack while aligning time; continuing
                    // velocity and already-started states are much more reliable.
                    aa[k] = model_action(g, k, false);
                }
            }
            g.over = false;
            g.step(aa);
        }
        // Our own row is not delayed, so make it authoritative after alignment.
        g.t = o.t;
        g.p[o.seat] = o.me();
        g.d[o.seat] = o.my_dart();
        g.p[o.seat].team = info().team[o.seat];
        g.p[o.seat].unknown = 0;
        g.p[o.seat].px = g.p[o.seat].x;
        g.p[o.seat].py = g.p[o.seat].y;
        g.over = false;
        return g;
    }

    bool safe_landing(const Map& lm, i64 x, i64 y, i64 t) const {
        const GameInfo& I = info();
        if (!standable(I, x, y, t) || !standable(I, x, y, t + 10)) return false;
        return !circle_hits_wall(lm, I.cfg.body_r, x, y);
    }

    // A long-lived reachable cell, biased toward room around it and away from
    // opponents.  It matters mainly once collapse is close.
    void refuge(const Game& g, i64& gx, i64& gy) const {
        const Map& M = g.M();
        const Player& me = g.p[info().seat];
        std::vector<int> ds = grid_dist(info(), cell_index(me.x), cell_index(me.y), g.t);
        i64 bs = -(1LL << 60);
        gx = M.width() / 2; gy = M.height() / 2;
        for (int y = 0; y < M.ny; ++y) for (int x = 0; x < M.nx; ++x) {
            int id = y * M.nx + x;
            if (ds[size_t(id)] < 0) continue;
            i64 px = cell_center(x), py = cell_center(y);
            if (!standable(info(), px, py, g.t + 35)) continue;
            i64 fall = cell_fall_step(info(), x, y);
            i64 life = fall < 0 ? 2000 : fall - g.t;
            if (life < 35) continue;
            int open = 0;
            for (int yy = -2; yy <= 2; ++yy) for (int xx = -2; xx <= 2; ++xx) {
                int cx = x + xx, cy = y + yy;
                if (M.inside(cx, cy) && cell_at_step(info().cfg, M, cx, cy, g.t + 25) != C_WALL &&
                    cell_at_step(info().cfg, M, cx, cy, g.t + 25) != C_PIT) ++open;
            }
            i64 foe = 10000;
            for (int k = 0; k < g.n; ++k)
                if (k != info().seat && g.p[k].alive && !g.p[k].unknown && !is_mate(info(), k))
                    foe = imin(foe, ilen(px - g.p[k].x, py - g.p[k].y));
            i64 sc = imin(life, i64(300)) * 6000 + open * 6000 + foe * 5 - ds[size_t(id)] * 150
                     - ilen(px - M.width()/2, py - M.height()/2);
            if (sc > bs) bs = sc, gx = px, gy = py;
        }
    }

    static void add_unique(std::vector<Action>& v, Action a) {
        cap_len(a.mx, a.my, 1000000);
        cap_len(a.ax, a.ay, 1000000);
        for (const Action& b : v)
            if (a.mx == b.mx && a.my == b.my && a.act == b.act && a.ax == b.ax && a.ay == b.ay) return;
        v.push_back(a);
    }

    i64 position_value(const Game& g) const {
        const int s = info().seat;
        const Player& p = g.p[s];
        if (!p.alive) return -2000000000LL;
        i64 val = 0;
        int z = nearest_enemy(g, s);
        if (g.d[s].st == D_GROUND) {
            val -= ilen(p.x - g.d[s].x, p.y - g.d[s].y) * 600;
        } else if (z >= 0) {
            i64 d = ilen(p.x - g.p[z].x, p.y - g.p[z].y);
            const i64 ideal = g.d[s].st == D_HAND ? 3200 : 1800;
            val -= iabs(d - ideal) * 160;
        }
        const int cx = cell_index(p.x), cy = cell_index(p.y);
        i64 fall = cell_fall_step(info(), cx, cy);
        if (fall >= 0) {
            i64 left = fall - g.t;
            if (left < 30) val -= (30 - left) * 3000000;
            else if (left < 80) val -= (80 - left) * 15000;
        }
        // Avoid becoming an easy melee victim at the rollout horizon.
        for (int k = 0; k < g.n; ++k) {
            if (k == s || !g.p[k].alive || g.p[k].unknown || g.p[k].team == p.team) continue;
            i64 d = ilen(p.x - g.p[k].x, p.y - g.p[k].y);
            if (d < 1700) val -= (1700 - d) * 2500;
        }
        return val;
    }

    void rollout_move(const Game& g, i64 wantx, i64 wanty, i64& mx, i64& my) const {
        static const int DX[16] = {1000,924,707,383,0,-383,-707,-924,-1000,-924,-707,-383,0,383,707,924};
        static const int DY[16] = {0,383,707,924,1000,924,707,383,0,-383,-707,-924,-1000,-924,-707,-383};
        const Player& p = g.p[info().seat];
        if (wantx == 0 && wanty == 0) { mx = my = 0; return; }
        i64 wx=0, wy=0;
        if (!scale_to(wantx, wanty, 1000, wx, wy)) wx = wy = 0;
        i64 cx = g.M().width()/2 - p.x, cy = g.M().height()/2 - p.y;
        scale_to(cx, cy, 1000, cx, cy);
        bool used[16] = {};
        for (int attempt = 0; attempt < 16; ++attempt) {
            i64 best = -(1LL<<60); int i = -1;
            for (int j = 0; j < 16; ++j) if (!used[j]) {
                i64 sc = i64(DX[j])*wx + i64(DY[j])*wy + (i64(DX[j])*cx + i64(DY[j])*cy)/8;
                if (sc > best) best = sc, i = j;
            }
            used[i] = true;
            i64 pct = p.st == S_FREE ? 100 : ((p.st == S_THROW || p.st == S_THROWN) ? info().cfg.throw_move : 0);
            i64 tvx = rdiv(i64(DX[i]) * info().cfg.run_v * pct, 1000 * 100);
            i64 tvy = rdiv(i64(DY[i]) * info().cfg.run_v * pct, 1000 * 100);
            i64 dvx = tvx - p.vx, dvy = tvy - p.vy;
            cap_len(dvx, dvy, info().cfg.acc);
            i64 vx = p.vx + dvx, vy = p.vy + dvy;
            i64 nx = p.x, ny = p.y;
            move_body(g.live ? *g.live : g.M(), info().cfg.body_r, nx, ny, vx, vy);
            if (!standable(info(), nx, ny, g.t) || !standable(info(), nx, ny, g.t + 4)) continue;
            mx=DX[i]; my=DY[i];
            return;
        }
        mx = my = 0;
    }

    i64 evaluate(const Game& base, const Action& first) const {
        Game g = base;
        const int s = info().seat;
        const i64 start_kills = g.p[s].kills;
        int initially_alive = 0;
        for (int k = 0; k < g.n; ++k)
            if (k != s && !is_mate(info(), k) && g.p[k].alive) ++initially_alive;
        Action aa[MAXP];
        const int horizon = info().cfg.mode == M_DUEL ? 15 : (info().cfg.mode == M_FFA ? 8 : 5);
        int lived = 0;
        for (int h = 0; h < horizon; ++h) {
            for (int k = 0; k < g.n; ++k) {
                if (k == s) {
                    aa[k] = Action();
                    // Keep lateral motion (essential against delayed projectiles),
                    // but emulate the next real decision turning along a pit edge.
                    rollout_move(g, first.mx, first.my, aa[k].mx, aa[k].my);
                    if (h == 0) { aa[k].act = first.act; aa[k].ax = first.ax; aa[k].ay = first.ay; }
                    // Starting/continuing a chosen recall requires stillness; a
                    // nonzero first movement deliberately models cancellation.
                    if (first.act == A_RECALL || (g.p[k].st == S_RECALL && first.mx == 0 && first.my == 0))
                        aa[k].mx = aa[k].my = 0;
                } else aa[k] = model_action(g, k, true);
            }
            g.over = false;
            g.step(aa);
            if (g.p[s].alive) ++lived;
        }
        int enemy_alive = 0;
        for (int k = 0; k < g.n; ++k)
            if (k != s && !is_mate(info(), k) && g.p[k].alive) ++enemy_alive;
        const i64 newkills = imax(i64(0), g.p[s].kills - start_kills);
        i64 score;
        if (info().cfg.mode == M_DUEL) {
            bool ea = enemy_alive > 0, ma = g.p[s].alive;
            if (ma && !ea) score = 900000000000LL;
            else if (!ma && ea) score = -900000000000LL;
            else if (!ma && !ea) score = 30000000000LL;
            else score = 0;
            score += lived * 1000000LL;
        } else {
            // One kill is one point; surviving several rank bands is worth a few.
            score = (g.p[s].alive ? 35000000000LL : -35000000000LL)
                    + newkills * 12000000000LL
                    + (initially_alive - enemy_alive) * 1800000000LL
                    + lived * 1000000LL;
        }
        score += position_value(g);
        if (first.act == A_THROW && info().cfg.mode == M_DUEL) score += 2200000;
        if (first.act == A_RECALL) score -= 1500000;
        return score;
    }

    bool friendly_fire_line(const Game& g, i64 ax, i64 ay) const {
        const int s = info().seat;
        const Player& p = g.p[s];
        i64 ux = 0, uy = 0;
        if (!scale_to(ax, ay, info().cfg.range, ux, uy)) return true;
        for (int k = 0; k < g.n; ++k) if (is_mate(info(), k) && g.p[k].alive && !g.p[k].unknown) {
            i64 rx0 = - (g.p[k].x - p.x), ry0 = - (g.p[k].y - p.y);
            i64 rx1 = ux - (g.p[k].x + g.p[k].vx * info().cfg.delay - p.x);
            i64 ry1 = uy - (g.p[k].y + g.p[k].vy * info().cfg.delay - p.y);
            if (seg_near_origin(rx0, ry0, rx1, ry1, info().cfg.body_r + info().cfg.dart_r + 180)) return true;
        }
        return false;
    }

    Action decide(const Obs& o) {
        const std::clock_t turn_clock = std::clock();
        auto cpu_ms = [&]() {
            return 1000.0 * double(std::clock() - turn_clock) / double(CLOCKS_PER_SEC);
        };
        const int hs = int(o.t % HS);
        my_p[hs] = o.me(); my_d[hs] = o.my_dart(); p_stamp[hs] = o.t;
        if (!o.me().alive) return Action();

        Game cur = present_estimate(o);
        // Refresh the shared live-map cache once at collapse boundaries.  Without
        // this, every copied rollout rebuilds the same map and creates a rare CPU
        // spike on exactly the collapse step.
        (void)cur.LM();
        const int s = o.seat;
        const Player& me = cur.p[s];
        const Dart& md = cur.d[s];
        const int z = nearest_enemy(cur, s);

        i64 rgx = cur.M().width()/2, rgy = cur.M().height()/2;
        if (o.t >= info().cfg.col_start - 80) {
            bool collapse_now = o.t >= info().cfg.col_start &&
                (o.t - info().cfg.col_start) % info().cfg.col_every == 0;
            if (o.t - refuge_t >= 6 || collapse_now) {
                refuge(cur, refuge_x, refuge_y);
                refuge_t = o.t;
            }
            rgx = refuge_x; rgy = refuge_y;
        }
        i64 gx = rgx, gy = rgy;
        if (md.st == D_GROUND && standable(info(), md.x, md.y, o.t)) gx = md.x, gy = md.y;
        else if (o.t < info().cfg.col_start - 55 && z >= 0) gx = cur.p[z].x, gy = cur.p[z].y;

        i64 wx = gx, wy = gy;
        if (!path_next(info(), me.x, me.y, gx, gy, o.t, wx, wy)) wx = rgx, wy = rgy;
        i64 stratx = wx - me.x, straty = wy - me.y;

        std::vector<Action> moves;
        static const int DX[16] = {1000,924,707,383,0,-383,-707,-924,-1000,-924,-707,-383,0,383,707,924};
        static const int DY[16] = {0,383,707,924,1000,924,707,383,0,-383,-707,-924,-1000,-924,-707,-383};
        const int dir_step = info().cfg.mode == M_DUEL ? 1 : 2;
        for (int i = 0; i < 16; i += dir_step) { Action a; a.mx = DX[i]; a.my = DY[i]; add_unique(moves, a); }
        Action still;
        if (info().cfg.mode == M_DUEL) add_unique(moves, still);
        Action strategic; strategic.mx = stratx; strategic.my = straty; add_unique(moves, strategic);
        if (z >= 0) {
            i64 dx = cur.p[z].x - me.x, dy = cur.p[z].y - me.y;
            Action l; l.mx = -dy + dx/3; l.my = dx + dy/3; add_unique(moves, l);
            Action r; r.mx = dy + dx/3; r.my = -dx + dy/3; add_unique(moves, r);
        }

        // First find robust movement choices, then combine the best few with actions.
        std::vector<std::pair<i64,Action>> ranked;
        for (const Action& a : moves) {
            ranked.push_back({evaluate(cur, a), a});
            if (ranked.size() >= 8 && cpu_ms() > 4.0) break;
        }
        std::sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::vector<Action> cand;
        const int keep_moves = info().cfg.mode == M_DUEL ? 5 : 2;
        for (int i = 0; i < int(ranked.size()) && i < keep_moves; ++i) add_unique(cand, ranked[size_t(i)].second);

        auto with_action = [&](i64 act, i64 ax, i64 ay) {
            const size_t want = info().cfg.mode == M_DUEL ? 4 : 1;
            int lim = int(std::min(want, ranked.size()));
            for (int i = 0; i < lim; ++i) {
                Action a = ranked[size_t(i)].second;
                a.act = act; a.ax = ax; a.ay = ay;
                add_unique(cand, a);
            }
        };

        if (z >= 0) {
            const Player& q = cur.p[z];
            const i64 dx = q.x - me.x, dy = q.y - me.y, dd = ilen(dx, dy);
            const i64 max_throw = info().cfg.mode == M_DUEL ? 7600 : 6100;
            const bool can_block_long = cur.d[z].st == D_HAND &&
                (q.st == S_FREE || q.st == S_DASH || q.st == S_THROW || q.st == S_THROWN);
            if (me.st == S_FREE && md.st == D_HAND && dd < max_throw && dd > 900 &&
                (info().cfg.mode != M_DUEL || dd < 4500 || !can_block_long)) {
                // Flight-time lead.  Generate half/full leads; the rollout picks.
                i64 rem = dd, fly = 0;
                Dart td; td.st = D_OUT; td.left = info().cfg.range;
                while (rem > 0 && fly < 14) { i64 v = dart_step_len(info().cfg, td); rem -= v; ++td.age; ++fly; }
                i64 lead = imin(fly + info().cfg.throw_pre, i64(10));
                i64 ax1 = dx + q.vx * lead / 2, ay1 = dy + q.vy * lead / 2;
                i64 ax2 = dx + q.vx * lead, ay2 = dy + q.vy * lead;
                const Map& lm = *cur.live;
                if (!wall_between(lm, me.x, me.y, q.x, q.y) && !friendly_fire_line(cur, ax1, ay1)) {
                    with_action(A_THROW, ax1, ay1);
                    with_action(A_THROW, ax2, ay2);
                }
            }
            if ((me.st == S_FREE || (me.st == S_DASH && cur.dash_moving(me))) && dd < 2600)
                with_action(A_MELEE, dx + q.vx * info().cfg.slash_pre, dy + q.vy * info().cfg.slash_pre);

            if (me.st == S_FREE && me.cd == 0 && dd > 1450 && dd < 4300) {
                i64 ux=0, uy=0; scale_to(dx, dy, info().cfg.dash_v * info().cfg.dash_t, ux, uy);
                if (safe_landing(*cur.live, me.x + ux, me.y + uy, o.t + info().cfg.dash_pre + info().cfg.dash_t))
                    with_action(A_DASH, dx, dy);
            }
        }
        const bool urgent_dash = md.st == D_GROUND || o.t >= info().cfg.col_start - 60;
        if (info().cfg.mode == M_DUEL && urgent_dash && me.st == S_FREE && me.cd == 0 && (stratx || straty)) {
            i64 ux=0, uy=0;
            scale_to(stratx, straty, info().cfg.dash_v * info().cfg.dash_t, ux, uy);
            if (safe_landing(*cur.live, me.x + ux, me.y + uy, o.t + info().cfg.dash_pre + info().cfg.dash_t))
                with_action(A_DASH, stratx, straty);
        }
        // A slash aimed at where a known incoming dart will be next step can block it.
        if (md.st == D_HAND && me.st == S_FREE) for (int k = 0; k < cur.n; ++k) {
            if (k == s || is_mate(info(), k) || !dart_flying(cur.d[k].st)) continue;
            Dart d = cur.d[k];
            i64 px = d.x, py = d.y, v = dart_step_len(info().cfg, d);
            if (d.st == D_OUT) { px += rdiv(d.vx*v,1000); py += rdiv(d.vy*v,1000); }
            else if (v > 0) {
                i64 vx=0, vy=0;
                // Return/call speed and direction change every step; vx/vy in
                // the protocol is only the previous displacement.
                scale_to(cur.p[k].x + cur.p[k].vx - d.x,
                         cur.p[k].y + cur.p[k].vy - d.y, v, vx, vy);
                px += vx; py += vy;
            }
            i64 dd = ilen(px-me.x, py-me.y);
            if (dd > 650 && dd < 2300) with_action(A_MELEE, px-me.x, py-me.y);
        }
        if (info().cfg.mode == M_DUEL && me.st == S_FREE && md.st == D_GROUND && info().cfg.recall) {
            i64 dd = ilen(md.x-me.x, md.y-me.y);
            i64 foe = z < 0 ? 99999 : ilen(cur.p[z].x-me.x, cur.p[z].y-me.y);
            if (dd > 3800 && foe > 3500 && safe_landing(*cur.live, me.x, me.y, o.t + info().cfg.recall_pre + 3)) {
                Action a; a.act = A_RECALL; add_unique(cand, a);
            }
        }
        if (me.st == S_RECALL) {
            Action a; add_unique(cand, a); // remain still and finish
        }

        Action best = cand.front();
        i64 bestv = evaluate(cur, best);
        for (size_t i = 1; i < cand.size(); ++i) {
            if (cpu_ms() > 4.8) break;
            i64 v = evaluate(cur, cand[i]);
            if (v > bestv) bestv = v, best = cand[i];
        }
        if (me.st != S_RECALL && best.act != A_RECALL)
            rollout_move(cur, best.mx, best.my, best.mx, best.my);
        // Teammates can reconstruct a position fresher than the delayed row.
        best.msg = (cell_index(o.me().x) & 63) | ((cell_index(o.me().y) & 63) << 6);
        my_a[hs] = best; a_stamp[hs] = o.t;
        return best;
    }
};

DART_MAIN(Bot)
