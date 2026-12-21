// player.cpp —— 武林大会参赛程序（Neon / 幻影千机 v4）
// 单文件 C++17，仅依赖 fight.hpp 与标准库。
#include "fight.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

using namespace fight;

namespace {

using Clock = std::chrono::steady_clock;

inline i64 elapsed_us(Clock::time_point t0) {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - t0).count();
}

// ------------------------------------------------------------------ 平台导航图
struct NavEdge {
    int to = 0;
    int kind = 0; // 0=drop/fall, 1=jump1, 2=jump2
    i64 jx0 = 0, jx1 = 0;
    i64 land_x = 0;
    int cost = 100;
};

struct NavGraph {
    int n_nodes = 1; // 0 = ground (-1), k+1 = plat k
    std::vector<Plat> nodes;
    std::vector<std::vector<NavEdge>> adj;
    std::vector<std::vector<int>> dist;
    std::vector<std::vector<int>> next_edge_idx;
    i64 h1 = 3000, h2 = 5200;
    i64 t_peak1 = 14, t_peak2 = 12;

    void build(const GameInfo& gi) {
        const Map& M = gi.M();
        const Config& cf = gi.cf;

        {
            i64 y = 0, vy = cf.jump_v;
            int t = 0;
            while (vy > 0) {
                vy = imax(vy - cf.grav, -cf.fall_max);
                if (vy <= 0) break;
                y += vy;
                ++t;
            }
            h1 = y;
            t_peak1 = t;

            i64 y2 = y, vy2 = cf.jump2_v;
            int t2 = 0;
            while (vy2 > 0) {
                vy2 = imax(vy2 - cf.grav, -cf.fall_max);
                if (vy2 <= 0) break;
                y2 += vy2;
                ++t2;
            }
            h2 = y2;
            t_peak2 = t2;
        }

        nodes.clear();
        nodes.push_back({0, M.w, 0});
        for (const Plat& q : M.plats) nodes.push_back(q);
        n_nodes = (int)nodes.size();
        adj.assign(n_nodes, {});

        const i64 r1_air = cf.air_v * (t_peak1 + 6);
        const i64 r2_air = cf.air_v * (t_peak1 + t_peak2 + 8);

        for (int u = 0; u < n_nodes; ++u) {
            for (int v = 0; v < n_nodes; ++v) {
                if (u == v) continue;
                const Plat& A = nodes[u];
                const Plat& B = nodes[v];
                const i64 dy = B.y - A.y;

                if (dy < 0) {
                    i64 ov0 = imax(A.x0, B.x0), ov1 = imin(A.x1, B.x1);
                    if (ov0 <= ov1) {
                        i64 fall_t = (i64)std::sqrt(2.0 * (double)(-dy) / (double)imax(1, cf.grav));
                        NavEdge e;
                        e.to = v;
                        e.kind = 0;
                        e.jx0 = ov0;
                        e.jx1 = ov1;
                        e.land_x = (ov0 + ov1) / 2;
                        e.cost = (int)imax(8, fall_t + 6);
                        adj[u].push_back(e);
                    } else {
                        i64 gap = (B.x0 > A.x1) ? (B.x0 - A.x1) : (A.x0 - B.x1);
                        i64 fall_t = (i64)std::sqrt(2.0 * (double)(-dy) / (double)imax(1, cf.grav));
                        i64 reach = cf.air_v * (fall_t + t_peak1 + 4);
                        if (gap <= reach) {
                            NavEdge e;
                            e.to = v;
                            e.kind = (gap <= cf.air_v * (fall_t + 2)) ? 0 : 1;
                            e.jx0 = e.jx1 = (B.x0 > A.x1) ? imax(A.x0, A.x1 - 200) : imin(A.x1, A.x0 + 200);
                            e.land_x = (B.x0 > A.x1) ? imin(B.x1, B.x0 + 400) : imax(B.x0, B.x1 - 400);
                            e.cost = (int)imax(12, fall_t + gap / imax(1, cf.air_v) + 8);
                            adj[u].push_back(e);
                        }
                    }
                } else {
                    if (dy <= h1 - 120) {
                        i64 ov0 = imax(A.x0, B.x0 - r1_air);
                        i64 ov1 = imin(A.x1, B.x1 + r1_air);
                        if (ov0 <= ov1) {
                            i64 pref0 = imax(A.x0, B.x0 - 300);
                            i64 pref1 = imin(A.x1, B.x1 + 300);
                            NavEdge e;
                            e.to = v;
                            e.kind = 1;
                            if (pref0 <= pref1) { e.jx0 = pref0; e.jx1 = pref1; }
                            else { e.jx0 = ov0; e.jx1 = ov1; }
                            i64 gap = 0;
                            if (B.x0 > A.x1) gap = B.x0 - A.x1;
                            else if (A.x0 > B.x1) gap = A.x0 - B.x1;
                            e.land_x = iclamp((e.jx0 + e.jx1) / 2, B.x0 + 200, B.x1 - 200);
                            e.cost = (int)(cf.jump_pre + t_peak1 + 6 + gap / imax(1, cf.air_v));
                            adj[u].push_back(e);
                        }
                    } else if (dy <= h2 - 150) {
                        i64 ov0 = imax(A.x0, B.x0 - r2_air);
                        i64 ov1 = imin(A.x1, B.x1 + r2_air);
                        if (ov0 <= ov1) {
                            i64 pref0 = imax(A.x0, B.x0 - 500);
                            i64 pref1 = imin(A.x1, B.x1 + 500);
                            NavEdge e;
                            e.to = v;
                            e.kind = 2;
                            if (pref0 <= pref1) { e.jx0 = pref0; e.jx1 = pref1; }
                            else { e.jx0 = ov0; e.jx1 = ov1; }
                            i64 gap = 0;
                            if (B.x0 > A.x1) gap = B.x0 - A.x1;
                            else if (A.x0 > B.x1) gap = A.x0 - B.x1;
                            e.land_x = iclamp((e.jx0 + e.jx1) / 2, B.x0 + 200, B.x1 - 200);
                            e.cost = (int)(cf.jump_pre + t_peak1 + t_peak2 + 8 + gap / imax(1, cf.air_v));
                            adj[u].push_back(e);
                        }
                    }
                }
            }
        }

        const int INF = 100000000;
        dist.assign(n_nodes, std::vector<int>(n_nodes, INF));
        next_edge_idx.assign(n_nodes, std::vector<int>(n_nodes, -1));
        for (int s = 0; s < n_nodes; ++s) {
            dist[s][s] = 0;
            std::vector<bool> vis(n_nodes, false);
            for (int it = 0; it < n_nodes; ++it) {
                int u = -1;
                for (int i = 0; i < n_nodes; ++i)
                    if (!vis[i] && (u < 0 || dist[s][i] < dist[s][u])) u = i;
                if (u < 0 || dist[s][u] >= INF) break;
                vis[u] = true;
                for (int ei = 0; ei < (int)adj[u].size(); ++ei) {
                    const NavEdge& e = adj[u][ei];
                    int nd = dist[s][u] + e.cost;
                    if (nd < dist[s][e.to]) {
                        dist[s][e.to] = nd;
                        next_edge_idx[s][e.to] = (u == s) ? ei : next_edge_idx[s][u];
                    }
                }
            }
        }
    }

    int node_of(const Player& P) const {
        if (P.plat >= 0 && P.plat + 1 < n_nodes) return (int)P.plat + 1;
        if (P.plat == -1) return 0;
        int best = 0;
        i64 by = 0;
        for (int i = 1; i < n_nodes; ++i) {
            if (P.x >= nodes[i].x0 && P.x <= nodes[i].x1 && nodes[i].y <= P.y + 400 && nodes[i].y > by) {
                by = nodes[i].y;
                best = i;
            }
        }
        return best;
    }

    Action navigate_to(const Player& me, i64 tx, i64 ty, int t_node, i64 wlo, i64 whi, const Config& cf) const {
        Action a;
        i64 dx_t = tx - me.x;
        a.face = dx_t >= 0 ? 1 : -1;
        i64 xmin = wlo + cf.half_w;
        i64 xmax = whi - cf.half_w;
        tx = iclamp(tx, xmin, xmax);

        if (me.plat == -2) {
            const Plat& dst = nodes[iclamp(t_node, 0, n_nodes - 1)];
            i64 aim_x = iclamp(tx, imax(xmin, dst.x0 + 200), imin(xmax, dst.x1 - 200));
            if (iabs(aim_x - me.x) > 120) a.mx = aim_x > me.x ? 1 : -1;
            else a.mx = 0;
            if (!me.jumps && me.jt >= cf.jump2_gap && ty > me.y + 200 && me.vy <= 80) {
                a.my = 1;
            }
            return a;
        }

        int u = node_of(me);
        int v = iclamp(t_node, 0, n_nodes - 1);
        if (u == v) {
            if (iabs(tx - me.x) > 200) a.mx = tx > me.x ? 1 : -1;
            return a;
        }

        int ei = next_edge_idx[u][v];
        if (ei < 0) {
            a.mx = tx > me.x ? 1 : -1;
            if (ty > me.y + 1200) a.my = 1;
            else if (ty < me.y - 800 && me.plat >= 0) a.my = -1;
            return a;
        }

        const NavEdge& e = adj[u][ei];
        const Plat& dst = nodes[e.to];
        i64 jx0 = iclamp(e.jx0, xmin, xmax);
        i64 jx1 = iclamp(e.jx1, xmin, xmax);
        if (jx0 > jx1) jx0 = jx1 = iclamp((e.jx0 + e.jx1) / 2, xmin, xmax);

        i64 jump_x = iclamp(tx, jx0, jx1);
        if (iabs(me.x - jump_x) > 350 && (me.x < jx0 || me.x > jx1)) {
            a.mx = jump_x > me.x ? 1 : -1;
            a.face = a.mx;
            return a;
        }

        i64 aim_x = iclamp(tx, imax(xmin, dst.x0 + 250), imin(xmax, dst.x1 - 250));
        i64 dir = (iabs(aim_x - me.x) > 150) ? (aim_x > me.x ? 1 : -1) : 0;
        if (e.kind == 0) {
            if (me.plat >= 0 && me.x >= dst.x0 && me.x <= dst.x1) {
                a.my = -1;
                a.mx = dir;
            } else {
                a.mx = dir ? dir : (aim_x >= me.x ? 1 : -1);
            }
        } else {
            a.my = 1;
            a.mx = dir;
        }
        return a;
    }
};

// ------------------------------------------------------------------ 历史状态与对手建模
struct HistEntry {
    i64 t = -1;
    Player p[MAXP];
    Obj ally_objs[MAXOBJ];
    int n_ally_objs = 0;
    Action my_act;
    Action est_ally_act[MAXP];
};

struct OppModel {
    double aggro = 3.4;
    double guard = 1.05; // 初始不过度高估对手防御，避免开局盲目投空送硬直；对手爱防时会迅速学高！
    double thr = 1.2;
    double jump = 2.4;
    double retreat = 1.9;
    double skill = 2.5;
    double heavy = 1.2;
    double air_cross = 2.0;
    double burst_yes = 2.0;
    double burst_no = 2.5;
    bool has_prev = false;
    Player prev_p;
    i64 prev_t = -1;

    void observe_delayed(const Player& cur, i64 cur_t, const Player& near_target) {
        if (!has_prev || cur_t != prev_t + 1) {
            prev_p = cur;
            prev_t = cur_t;
            has_prev = true;
            return;
        }
        const bool was_free = (prev_p.st == S_IDLE || prev_p.st == S_GUARD);
        const i64 dist = iabs(prev_p.x - near_target.x) + iabs(prev_p.y - near_target.y);
        if (was_free && dist < 4200) {
            const double decay = 0.985;
            aggro *= decay; guard *= decay; thr *= decay;
            jump *= decay; retreat *= decay; skill *= decay; heavy *= decay; air_cross *= decay;
            if (cur.st == S_L1 || cur.st == S_AIRL) aggro += 1.0;
            else if (cur.st == S_GUARD || cur.st == S_GSTUN) guard += 1.3;
            else if (cur.st == S_THROW) thr += 1.0;
            else if (cur.st == S_JUMPSQ || (prev_p.plat >= -1 && cur.plat == -2)) jump += 1.0;
            else if (cur.st == S_SKILL || cur.st == S_SUPER) skill += 1.6;
            else if (cur.st == S_SLAM) air_cross += 1.5;
            else if (cur.st == S_HEAVY || cur.st == S_UPPER || cur.st == S_AIRH) heavy += 1.0;
            else if (cur.st == S_DASH) {
                i64 d_now = iabs(cur.x - near_target.x);
                i64 d_old = iabs(prev_p.x - near_target.x);
                if (d_now > d_old) retreat += 1.0;
                else aggro += 0.6;
            } else if (cur.st == S_IDLE) {
                i64 d_now = iabs(cur.x - near_target.x);
                i64 d_old = iabs(prev_p.x - near_target.x);
                if (d_now > d_old + 50) retreat += 0.7;
                else if (d_now < d_old - 50) aggro += 0.4;
            }
        }
        if ((prev_p.st == S_HIT || prev_p.st == S_AIRHIT || prev_p.st == S_PULLED) && !prev_p.kd && prev_p.en >= 1000 && prev_p.combo >= 1) {
            if (cur.st == S_BURST) burst_yes = burst_yes * 0.9 + 1.0;
            else burst_no = burst_no * 0.9 + 0.35;
        }
        prev_p = cur;
        prev_t = cur_t;
    }

    double prior(int h, i64 opp_skill, bool opp_has_skill_ready, bool opp_has_super) const {
        double sk = skill;
        if (opp_skill == K_COUNTER && opp_has_super) sk = std::max(sk * 3.5, 9.5);
        else if (opp_skill == K_COUNTER && opp_has_skill_ready) sk = std::max(sk * 2.5, 6.2);
        else if (opp_has_super) sk = std::max(sk * 1.9, 4.8);
        else if (opp_has_skill_ready) {
            if (opp_skill == K_CHAIN || opp_skill == K_RUSH || opp_skill == K_BLINK) sk = std::max(sk * 1.6, 3.8);
            else sk = std::max(sk * 1.35, 3.0);
        }

        double sum = aggro + guard + thr + jump + retreat + sk + heavy + air_cross;
        if (sum < 1e-6) sum = 1.0;
        switch (h) {
            case 0: return aggro / sum;
            case 1: return guard / sum;
            case 2: return thr / sum;
            case 3: return jump / sum;
            case 4: return retreat / sum;
            case 5: return sk / sum;
            case 6: return heavy / sum;
            case 7: return burst_yes / (burst_yes + burst_no + 1.0);
            case 8: return air_cross / sum;
            default: return 0.1;
        }
    }
};

Action infer_action(const Player& prev, const Player& cur) {
    Action a;
    if (cur.st == S_KO) return a;
    if (cur.face != prev.face && (prev.st == S_IDLE || prev.st == S_GUARD)) a.face = cur.face;
    if (cur.st == S_BURST && prev.st != S_BURST) { a.act = A_BURST; return a; }
    if (cur.st == S_GUARD) { a.act = A_GUARD; return a; }
    if (cur.st == S_L1 && prev.st != S_L1) { a.act = A_LIGHT; return a; }
    if (cur.st == S_L2 && prev.st != S_L2) { a.act = A_LIGHT; return a; }
    if (cur.st == S_L3 && prev.st != S_L3) { a.act = A_LIGHT; return a; }
    if (cur.st == S_AIRL && prev.st != S_AIRL) { a.act = A_LIGHT; return a; }
    if (cur.st == S_HEAVY && prev.st != S_HEAVY) { a.act = A_HEAVY; return a; }
    if (cur.st == S_UPPER && prev.st != S_UPPER) { a.act = A_HEAVY; a.my = 1; return a; }
    if (cur.st == S_AIRH && prev.st != S_AIRH) { a.act = A_HEAVY; return a; }
    if (cur.st == S_SLAM && prev.st != S_SLAM) { a.act = A_HEAVY; a.my = -1; return a; }
    if (cur.st == S_THROW && prev.st != S_THROW) { a.act = A_THROW; a.mx = cur.aux; return a; }
    if (cur.st == S_DASH && prev.st != S_DASH) { a.act = A_DASH; a.mx = cur.aux; return a; }
    if (cur.st == S_SKILL && prev.st != S_SKILL) { a.act = A_SKILL; return a; }
    if (cur.st == S_SUPER && prev.st != S_SUPER) { a.act = A_SUPER; return a; }
    if (cur.st == S_JUMPSQ && prev.st != S_JUMPSQ) { a.my = 1; a.mx = cur.aux; return a; }
    if (prev.plat >= 0 && cur.plat == -2 && cur.dropt > 0 && prev.dropt == 0) { a.my = -1; return a; }
    if (prev.plat == -2 && cur.jumps == 1 && prev.jumps == 0) { a.my = 1; }
    if (cur.st == S_IDLE) {
        if (cur.vx > 20) a.mx = 1;
        else if (cur.vx < -20) a.mx = -1;
    }
    return a;
}

// ------------------------------------------------------------------ 敌方/队友内部模拟脚本
// h: 0=aggro, 1=guard, 2=throw, 3=jump, 4=retreat, 5=skill/super, 6=heavy/aa, 7=burst/passive, 8=air_inertia_crossup
Action sim_agent_policy(const Game& g, int i, int h, int focus_target) {
    Action a;
    const Player& P = g.p[i];
    if (P.st == S_KO) return a;
    int tg = focus_target;
    if (tg < 0 || !g.alive(tg) || team(g.cf, tg) == team(g.cf, i)) tg = g.nearest(i);
    if (tg < 0) return a;
    const Player& Q = g.p[tg];
    const i64 dx = Q.x - P.x, adx = iabs(dx), dy = Q.y - P.y;
    const i64 dir = dx >= 0 ? 1 : -1;
    const bool gr = g.ground(P);
    const Config& cf = g.cf;

    if (h == 7 && (P.st == S_HIT || P.st == S_AIRHIT || P.st == S_PULLED) && !P.kd && P.en >= cf.en_bar && P.combo >= 1) {
        a.act = A_BURST;
        return a;
    }

    if (g.can_cancel(P) && (P.hit == 1 || (P.hit == 2 && h == 0))) {
        if (P.st == S_L1) { a.act = A_LIGHT; return a; }
        if (P.st == S_L2) {
            if (P.hit == 1 && P.en >= 3 * cf.en_bar && P.skill != K_COUNTER && (gr || g.skill_air_ok((int)P.skill, true))) {
                a.act = A_SUPER;
                return a;
            }
            if (P.hit == 2) { a.act = A_HEAVY; a.my = 1; return a; } // 模拟对手被挡后 Frame Trap 续挑飞！
            a.act = A_HEAVY;
            return a;
        }
        if (P.st == S_AIRL && P.hit == 1) { a.act = A_HEAVY; return a; }
    }

    if (P.st != S_IDLE && P.st != S_GUARD) return a;
    a.face = dir;

    if (h == 8) { // 空中惯性越头/下砸/空攻型（专防越头打背 Cross-up！）
        if (!gr) {
            i64 keep_dir = (P.vx != 0) ? isign(P.vx) : dir;
            a.mx = keep_dir;
            a.face = dir;
            if (adx < 1050 && dy < -300 && dy > -2300) {
                a.act = A_HEAVY; a.my = -1; // SLAM
            } else if (adx < 1180 && iabs(dy) < 1050) {
                a.act = A_LIGHT;
            }
            return a;
        }
        // 落地后立刻反身轻拳
        if (adx <= 1250 && iabs(dy) < 900) { a.act = A_LIGHT; return a; }
        a.mx = dir;
        return a;
    }

    if (h == 1) { // 防御型
        if (gr && adx < 2800 && iabs(dy) < 1600) {
            a.act = A_GUARD;
            return a;
        }
        if (gr) {
            for (int k = 0; k < g.no; ++k) {
                if (g.o[k].kind == O_WAVE && team(cf, (int)g.o[k].owner) != team(cf, i)) {
                    if (iabs(g.o[k].x - P.x) < 2500 && iabs(g.o[k].y - (P.y + 900)) < 1100) {
                        a.face = g.o[k].vx < 0 ? 1 : -1;
                        a.act = A_GUARD;
                        return a;
                    }
                }
            }
        }
        if (adx > 1300) a.mx = dir;
        return a;
    }

    if (h == 2) { // 投技型
        if (gr && adx <= cf.mv[M_THROW].x1 + 50 && iabs(dy) <= 300 && Q.tprot == 0 && !g.invul(Q)) {
            a.act = A_THROW;
            a.mx = dir;
            return a;
        }
        if (adx > 700) a.mx = dir;
        if (dy > 1400 && gr) a.my = 1;
        else if (dy < -1200 && P.plat >= 0) a.my = -1;
        return a;
    }

    if (h == 3) { // 跳压型
        if (gr) {
            a.my = 1;
            a.mx = dir;
            return a;
        } else {
            a.mx = dir;
            if (adx < 1100 && dy < -300 && dy > -2200) { a.act = A_HEAVY; a.my = -1; }
            else if (adx < 1200 && iabs(dy) < 950) { a.act = A_LIGHT; }
            return a;
        }
    }

    if (h == 4) { // 后撤/冲刺拉扯型
        if (adx < 2400) {
            if (gr && P.dcd == 0 && adx < 1600) {
                i64 esc = -dir;
                if ((esc < 0 && P.x - g.xmin() < 1600) || (esc > 0 && g.xmax() - P.x < 1600)) esc = dir;
                a.act = A_DASH;
                a.mx = esc;
                return a;
            }
            a.mx = -dir;
            return a;
        }
        return a;
    }

    if (h == 5) { // 技能 / 大招型
        if (P.en >= 3 * cf.en_bar && (gr || g.skill_air_ok((int)P.skill, true))) {
            bool in_rng = false;
            if (P.skill == K_BLINK) in_rng = (adx <= cf.mv[M_XBLINK].rng);
            else if (P.skill == K_RUSH) in_rng = (adx <= 5500 && iabs(dy) < 1200);
            else if (P.skill == K_CHAIN) in_rng = (adx <= 10500 && iabs(dy) < 1500);
            else if (P.skill == K_WAVE) in_rng = (iabs(dy) < 1200);
            else if (P.skill == K_COUNTER) in_rng = (adx <= 2400 && iabs(dy) < 1500);
            else if (P.skill == K_MINE) in_rng = (adx <= 6000 && iabs(dy) < 1200);
            if (in_rng) { a.act = A_SUPER; return a; }
        }
        if (P.en >= cf.en_bar && P.scd == 0 && (gr || g.skill_air_ok((int)P.skill, false))) {
            bool in_rng = false;
            if (P.skill == K_BLINK) in_rng = (adx + iabs(dy) <= cf.mv[M_BLINK].x1 - 200);
            else if (P.skill == K_WAVE) in_rng = (adx >= 1300 && iabs(dy) < 1000);
            else if (P.skill == K_COUNTER) in_rng = (adx <= 2200 && iabs(dy) < 1500);
            else if (P.skill == K_RUSH) in_rng = (adx <= 6000 && iabs(dy) < 1000);
            else if (P.skill == K_CHAIN) in_rng = (adx <= 9600 && iabs(dy) < 1500);
            else if (P.skill == K_MINE) in_rng = (adx <= 3200);
            if (in_rng) { a.act = A_SKILL; return a; }
        }
    }

    if (h == 6) { // 重攻 / 对空型
        if (gr && adx <= 1450 && dy > 400 && dy < 2400) {
            a.act = A_HEAVY; a.my = 1; return a;
        }
        if (gr && adx <= 1600 && iabs(dy) < 1000) {
            a.act = A_HEAVY; return a;
        }
        a.mx = dir;
        return a;
    }

    if (h == 7) { // 差合反击型（Whiff-Punish：不瞎冲进对手拳头，抓对手空挥收招立刻反杀！）
        if (gr && adx <= 1550 && iabs(dy) < 1000 && !g.invul(Q)) {
            const bool q_whiff = (Q.st == S_THROW && Q.f > cf.mv[M_THROW].s + 1) ||
                                 (Q.st == S_LAND && frames_left(Q) >= 4) ||
                                 (is_attack(Q.st) && Q.hit == 0 && attack_move(Q.st) >= 0 &&
                                  Q.f > cf.mv[attack_move(Q.st)].s + cf.mv[attack_move(Q.st)].a);
            if (q_whiff) {
                if (adx <= 1250) a.act = A_LIGHT;
                else a.mx = dir;
                return a;
            }
        }
        if (adx > 1900) a.mx = dir;
        else if (adx < 1450) a.mx = -dir; // 保持 1.5~1.8 米差合距离！
        return a;
    }

    // h == 0: 进攻型
    if (gr) {
        if (adx <= 1250 && iabs(dy) < 900) {
            a.act = A_LIGHT;
            return a;
        }
        if (adx <= 1350 && dy >= 600 && dy <= 2500) {
            a.act = A_HEAVY; a.my = 1;
            return a;
        }
        a.mx = dir;
        if (dy > 1600) a.my = 1;
        else if (dy < -1300 && P.plat >= 0) a.my = -1;
    } else {
        a.mx = dir;
        if (adx <= 1180 && iabs(dy) < 950) a.act = A_LIGHT;
        else if (adx <= 1050 && dy < -500 && dy > -2200) { a.act = A_HEAVY; a.my = -1; }
    }
    return a;
}

struct Particle {
    Game g;
    int hyp[MAXP] = {};
    double weight = 1.0;
};

struct MacroCand {
    Action first;
    int kind = 0; // 0=normal, 1=guard_hold, 2=delay1_dash, 3=delay2_dash, 4=delay_meaty_atk, 5=nav_follow, 6=retreat_follow, 7=jump_air_atk, 8=skill_follow, 9=super_follow
    i64 param = 0;
};

struct ScoredCand {
    int idx;
    double score;
};

} // namespace

struct Bot {
    int my_skill = K_BLINK;
    NavGraph nav;
    std::array<HistEntry, 32> hist{};
    OppModel opp_model[MAXP];
    int lasthit_est[MAXP] = {-1, -1, -1, -1, -1, -1};
    bool sent_victory_init = false;
    int last_ko_say_t = -999;

    i64 my_hit_st = -1;
    i64 my_hit_t = -1;
    i64 prev_my_hit = 0;
    i64 prev_my_st = -1;

    int choose_skill(const GameInfo& gi) {
#ifdef FORCE_SKILL
        my_skill = FORCE_SKILL;
        return my_skill;
#else
        const Config& cf = gi.cf;
        if (cf.mode == 2) {
            if (gi.boss() == gi.me()) {
                // 自己当 Boss（1 vs N）：瞬身 5 帧无敌瞬间脱离包围圈，逼挑战者互砍友伤，大招无视地形点杀减员（对 3×strong 实测 87.5%！）
                my_skill = K_BLINK;
            } else if (gi.n == 2) {
                // 1v1 让血 Boss 单挑无队友友伤：用单挑王牌锁链！
                my_skill = K_CHAIN;
            } else {
                // 组队 / 多人围攻 Boss：瞬身技能和大招 100% 零友伤 + 绕背夹击（2v2 对双 strong 实测 91.7%，0 误杀！）
                my_skill = K_BLINK;
            }
        } else if (cf.mode == 1) {
            // 多人混战（2~6 人）：瞬身穿地形抢残血击杀 + 无视高度差大招（4 人混战实测 3.92~4.25 均分！）
            my_skill = K_BLINK;
        } else {
            // 一对一：锁链（10.25m 射程、上下 3m 穿台抓人、不可防破龟防、拉近必接 220+ 满连；4 图对 strong 实测 84.4%~91.7%！）
            my_skill = K_CHAIN;
        }
        return my_skill;
#endif
    }

    void init(const GameInfo& gi) {
        nav.build(gi);
        my_skill = gi.skill[gi.me()];
        for (int i = 0; i < MAXP; ++i) {
            opp_model[i] = OppModel{};
            lasthit_est[i] = -1;
        }
        sent_victory_init = false;
        last_ko_say_t = -999;
        my_hit_st = -1;
        my_hit_t = -1;
        prev_my_hit = 0;
        prev_my_st = -1;
    }

    void record_and_learn(const Obs& o) {
        const GameInfo& gi = info();
        const int me_id = gi.me();
        const Player& me = o.me();

        if (me.hit == 1 && (prev_my_hit != 1 || prev_my_st != me.st)) {
            my_hit_st = me.st;
            my_hit_t = o.t;
        } else if (me.hit != 1) {
            my_hit_st = -1;
            my_hit_t = -1;
        }
        prev_my_hit = me.hit;
        prev_my_st = me.st;

        HistEntry& cur = hist[(size_t)(o.t & 31)];
        cur.t = o.t;
        for (int i = 0; i < o.n; ++i) cur.p[i] = o.p[i];
        cur.n_ally_objs = 0;
        for (const Obj& w : o.objs) {
            if (o.ally((int)w.owner) && cur.n_ally_objs < MAXOBJ) {
                cur.ally_objs[cur.n_ally_objs++] = w;
            }
        }
        cur.my_act = Action{};
        for (int i = 0; i < o.n; ++i) cur.est_ally_act[i] = Action{};

        if (o.t > 0) {
            HistEntry& prev = hist[(size_t)((o.t - 1) & 31)];
            if (prev.t == o.t - 1) {
                for (int i = 0; i < o.n; ++i) {
                    if (i != me_id && o.ally(i)) {
                        prev.est_ally_act[i] = infer_action(prev.p[i], o.p[i]);
                    }
                }
                if (o.p[me_id].hp < prev.p[me_id].hp) {
                    int near_e = o.nearest();
                    if (near_e >= 0) lasthit_est[me_id] = near_e;
                }
            }
        }

        const i64 tt = imax(0, o.t - gi.cf.delay);
        if (tt >= 0) {
            const HistEntry& h_tt = hist[(size_t)(tt & 31)];
            const Player& ref_me = (h_tt.t == tt) ? h_tt.p[me_id] : o.me();
            for (int e = 0; e < o.n; ++e) {
                if (!o.ally(e) && o.alive(e)) {
                    opp_model[e].observe_delayed(o.p[e], tt, ref_me);
                }
            }
        }
    }

    void sync_confirmed_hit(Game& sim, int me_id, const Obs& o) const {
        const Player& me = o.me();
        if (me.hit != 1 || my_hit_t < 0) return;
        const int mk = attack_move(me.st);
        if (mk < 0) return;
        const MoveData& m = sim.mv(mk);
        for (int j = 0; j < sim.n; ++j) {
            if (!o.ally(j) && sim.alive(j) && (sim.p[j].st == S_HIT || sim.p[j].st == S_AIRHIT) && sim.lasthit[j] == me_id) {
                return;
            }
        }
        const i64 cx = me.x + me.face * (m.x0 + m.x1) / 2;
        const i64 cy = me.y + (m.y0 + m.y1) / 2 - 900;
        int best = -1;
        i64 bd = 0;
        for (int j = 0; j < sim.n; ++j) {
            if (!o.ally(j) && sim.alive(j)) {
                i64 d = iabs(sim.p[j].x - cx) + iabs(sim.p[j].y - cy);
                if (best < 0 || d < bd) best = j, bd = d;
            }
        }
        if (best >= 0 && bd < 3000) {
            Player& V = sim.p[best];
            i64 age = imax(0, o.t - my_hit_t);
            i64 xlo = me.x + me.face * m.x0, xhi = me.x + me.face * m.x1;
            if (xlo > xhi) std::swap(xlo, xhi);
            V.x = iclamp(V.x, xlo - sim.cf.half_w, xhi + sim.cf.half_w);
            V.x = iclamp(V.x, sim.xmin(), sim.xmax());
            if (mk == M_UPPER || !sim.ground(V)) {
                V.st = S_AIRHIT;
                V.len = m.ahs;
                V.f = 1 + age;
                V.kd = (mk == M_UPPER || m.kd) ? 1 : 0;
                if (age == 0 && mk == M_UPPER) {
                    V.vy = m.kby;
                    V.plat = -2;
                }
            } else {
                V.st = S_HIT;
                V.len = m.hs;
                V.f = 1 + age;
                V.vx = me.face * imax(0, m.kbx - age * sim.cf.friction);
            }
            if (V.combo < 1) V.combo = 1;
            sim.lasthit[best] = me_id;
        }
    }

    // 零堆分配信念重建（栈上定长数组）
    int build_belief(const Obs& o, int primary, Particle* out, int max_out, Clock::time_point t0, i64 budget_us) {
        const GameInfo& gi = info();
        const Config& cf = gi.cf;
        const int me_id = gi.me();
        const i64 tt = imax(0, o.t - cf.delay);

        if (o.t == 0 || cf.delay == 0) {
            out[0] = Particle{};
            out[0].g = Game(gi, o);
            out[0].weight = 1.0;
            return 1;
        }

        Game base_g(gi, o);
        base_g.t = tt;
        base_g.no = 0;
        const HistEntry& h_tt = hist[(size_t)(tt & 31)];
        const bool have_hist = (h_tt.t == tt);

        for (int i = 0; i < o.n; ++i) {
            if (o.ally(i) && have_hist) base_g.p[i] = h_tt.p[i];
            else base_g.p[i] = o.p[i];
        }
        for (const Obj& w : o.objs) {
            if (!o.ally((int)w.owner)) base_g.add_obj(w);
        }
        if (have_hist) {
            for (int k = 0; k < h_tt.n_ally_objs; ++k) base_g.add_obj(h_tt.ally_objs[k]);
        } else {
            for (const Obj& w : o.objs) {
                if (o.ally((int)w.owner)) base_g.add_obj(w);
            }
        }
        for (int i = 0; i < o.n; ++i) base_g.lasthit[i] = lasthit_est[i];

        int hyps[9];
        int nh = 0;
        bool opp_sk_ready = false;
        bool opp_has_super = false;
        i64 opp_sk = K_BLINK;
        if (primary >= 0 && base_g.alive(primary)) {
            const Player& ep = base_g.p[primary];
            opp_sk = ep.skill;
            opp_has_super = (ep.en >= 3 * cf.en_bar - 40);
            opp_sk_ready = (ep.en >= cf.en_bar && (ep.scd <= 6 || opp_has_super));
            const bool can_burst = (ep.st == S_HIT || ep.st == S_AIRHIT || ep.st == S_PULLED) && !ep.kd && ep.en >= cf.en_bar && ep.combo >= 1;
            const i64 rem = frames_left(ep);
            const bool locked_det = !can_burst && !can_act(ep) && !base_g.can_cancel(ep) &&
                                    ep.st != S_UPPER && rem >= (o.t - tt);
            if (locked_det) {
                hyps[nh++] = 0;
            } else {
                hyps[nh++] = 0;
                hyps[nh++] = 1;
                hyps[nh++] = 2;
                hyps[nh++] = 3;
                hyps[nh++] = 4;
                if (opp_sk_ready) hyps[nh++] = 5;
                if (o.n <= 2) {
                    if (ep.plat == -2 || ep.st == S_JUMPSQ) hyps[nh++] = 8; // 仅在 1v1 展开空中越头粒子，不挤占多人局名额！
                    else hyps[nh++] = 6;
                }
                if (can_burst || o.n <= 2) hyps[nh++] = 7;
            }
        } else {
            hyps[nh++] = 0;
        }

        Particle raws[9];
        double raw_scores[9];
        int n_raw = 0;

        const int steps = (int)(o.t - tt);
        for (int hi = 0; hi < nh; ++hi) {
            if (hi > 0 && elapsed_us(t0) > budget_us * 32 / 100) break;
            int h = hyps[hi];
            Game sim = base_g;
            double mismatch = 0.0;

            for (int s = 0; s < steps; ++s) {
                const i64 cur_t = tt + s;
                const HistEntry& hs = hist[(size_t)(cur_t & 31)];
                Action acts[MAXP];
                for (int i = 0; i < o.n; ++i) {
                    if (i == me_id) {
                        acts[i] = (hs.t == cur_t) ? hs.my_act : Action{};
                    } else if (o.ally(i)) {
                        acts[i] = (hs.t == cur_t) ? hs.est_ally_act[i] : sim_agent_policy(sim, i, 0, primary);
                    } else if (i == primary) {
                        acts[i] = sim_agent_policy(sim, i, h, me_id);
                    } else {
                        int oh = (hi % 2 == 0) ? 0 : 1;
                        acts[i] = sim_agent_policy(sim, i, oh, -1);
                    }
                }
                sim.step(acts);

                const HistEntry& hnext = hist[(size_t)((cur_t + 1) & 31)];
                if (hnext.t == cur_t + 1) {
                    const Player& rm = hnext.p[me_id];
                    const Player& sm = sim.p[me_id];
                    if (sm.hp != rm.hp) mismatch += (double)iabs(sm.hp - rm.hp) * 6.5;
                    if (sm.hit != rm.hit) mismatch += 340.0;
                    if (sm.st != rm.st) {
                        if (hurt_state(sm.st) != hurt_state(rm.st) || (sm.st == S_GSTUN) != (rm.st == S_GSTUN))
                            mismatch += 440.0;
                        else
                            mismatch += 120.0;
                    }
                    if (sm.gd != rm.gd) mismatch += (double)iabs(sm.gd - rm.gd) * 1.5;
                    mismatch += (double)(iabs(sm.x - rm.x) + iabs(sm.y - rm.y)) * 0.06;

                    for (int j = 0; j < o.n; ++j) {
                        if (j != me_id && o.ally(j)) {
                            const Player& ra = hnext.p[j];
                            const Player& sa = sim.p[j];
                            if (sa.hp != ra.hp) mismatch += (double)iabs(sa.hp - ra.hp) * 3.0;
                            if (hurt_state(sa.st) != hurt_state(ra.st)) mismatch += 180.0;
                        }
                    }
                }
            }

            sim.t = o.t;
            for (int i = 0; i < o.n; ++i) {
                if (o.ally(i)) sim.p[i] = o.p[i];
            }
            for (int k = sim.no - 1; k >= 0; --k) {
                if (o.ally((int)sim.o[k].owner)) sim.del_obj(k);
            }
            for (const Obj& w : o.objs) {
                if (o.ally((int)w.owner)) sim.add_obj(w);
            }
            for (int i = 0; i < o.n; ++i) {
                if (sim.lasthit[i] < 0) sim.lasthit[i] = lasthit_est[i];
            }

            sync_confirmed_hit(sim, me_id, o);

            double pr = (primary >= 0) ? opp_model[primary].prior(h, opp_sk, opp_sk_ready, opp_has_super) : 1.0;
            pr = std::max(0.05, pr);
            double logw = std::log(pr) - mismatch / 90.0;

            raws[n_raw].g = sim;
            for (int i = 0; i < o.n; ++i) raws[n_raw].hyp[i] = (i == primary) ? h : (hi % 2 == 0 ? 0 : 1);
            raws[n_raw].weight = logw;
            raw_scores[n_raw] = logw;
            ++n_raw;
        }

        if (n_raw == 0) {
            out[0] = Particle{};
            out[0].g = Game(gi, o);
            out[0].weight = 1.0;
            return 1;
        }

        double max_lw = raw_scores[0];
        for (int i = 1; i < n_raw; ++i) if (raw_scores[i] > max_lw) max_lw = raw_scores[i];
        double sum_w = 0.0;
        int order[9];
        for (int i = 0; i < n_raw; ++i) {
            raws[i].weight = std::exp(std::max(-25.0, raw_scores[i] - max_lw));
            sum_w += raws[i].weight;
            order[i] = i;
        }
        for (int i = 0; i < n_raw; ++i) raws[i].weight /= sum_w;

        std::sort(order, order + n_raw, [&](int a, int b) {
            return raws[a].weight > raws[b].weight;
        });

        const int max_keep = imin(max_out, (o.n <= 2) ? 6 : (o.n <= 4 ? 4 : 3));
        int n_out = 0;
        double kept_sum = 0.0;
        for (int oi = 0; oi < n_raw; ++oi) {
            const Particle& r = raws[order[oi]];
            if (r.weight < 0.03 && n_out > 0) continue;
            bool merged = false;
            if (primary >= 0) {
                const Player& ep = r.g.p[primary];
                if (!can_act(ep) && frames_left(ep) >= 6) {
                    for (int k = 0; k < n_out; ++k) {
                        const Player& ep2 = out[k].g.p[primary];
                        if (ep.st == ep2.st && ep.f == ep2.f && iabs(ep.x - ep2.x) <= 60 && iabs(ep.y - ep2.y) <= 60) {
                            out[k].weight += r.weight;
                            kept_sum += r.weight;
                            merged = true;
                            break;
                        }
                    }
                }
            }
            if (!merged && n_out < max_keep) {
                out[n_out++] = r;
                kept_sum += r.weight;
            }
        }
        if (kept_sum > 0.0) {
            for (int k = 0; k < n_out; ++k) out[k].weight /= kept_sum;
        }
        return n_out;
    }

    int select_target(const Obs& o, const Game& est) const {
        const GameInfo& gi = info();
        const int me_id = gi.me();
        const Player& me = o.me();
        const bool is_team = (gi.cf.mode == 2);
        const bool is_ffa = (gi.cf.mode == 1);
        const bool am_boss = (gi.boss() == me_id);

        int ally_focus[MAXP] = {};
        if (is_team && !am_boss) {
            for (int j = 0; j < o.n; ++j) {
                if (j != me_id && o.ally(j) && o.alive(j)) {
                    const Message& m = o.inbox[j];
                    if ((m.intent == 1 || m.intent == 3 || m.intent == 4) && m.target >= 0 && m.target < o.n && !o.ally(m.target) && est.alive(m.target)) {
                        ally_focus[m.target]++;
                    }
                }
            }
        }

        int best = -1;
        double best_sc = -1e18;
        for (int j = 0; j < o.n; ++j) {
            if (o.ally(j) || !est.alive(j)) continue;
            const Player& E = est.p[j];
            const i64 dx = iabs(E.x - me.x), dy = iabs(E.y - me.y);
            const double dist = (double)dx + (double)dy * 1.4;
            double sc = -dist * 0.12;

            const double hp_ratio = (double)E.hp / (double)imax(1, gi.max_hp(j));
            if (is_ffa) {
                if (E.hp <= 230) sc += 580.0;
                else if (E.hp <= 420) sc += 270.0;
                sc += (1.0 - hp_ratio) * 220.0;
            } else if (am_boss) {
                if (E.hp <= 260) sc += 650.0;
                sc += (1.0 - hp_ratio) * 380.0;
            } else if (is_team) {
                sc += (1.0 - hp_ratio) * 320.0;
                sc += ally_focus[j] * 280.0;
            }

            if ((E.st == S_HIT || E.st == S_AIRHIT || E.st == S_BREAK || E.st == S_PULLED) && !est.invul(E)) {
                sc += 180.0;
            }
            if (dx < 2200 && dy < 1400) sc += 300.0;

            if (sc > best_sc) {
                best_sc = sc;
                best = j;
            }
        }
        if (best < 0) best = o.nearest();
        return best;
    }

    // 铁血高伤连段自动续接
    Action combo_followup(const Game& g, int me_id, int target, bool allow_super, bool avoid_ff) const {
        Action a;
        const Player& me = g.p[me_id];
        const Config& cf = g.cf;
        const bool gr = g.ground(me);
        if (target < 0 || !g.alive(target)) target = g.nearest(me_id);
        if (target < 0) return a;
        const Player& E = g.p[target];
        const i64 adx = iabs(E.x - me.x);
        const i64 dy = E.y - me.y;
        const i64 dir = E.x >= me.x ? 1 : -1;

        if (me.st == S_UPPER && me.hit == 1 && me.f > cf.mv[M_UPPER].s + cf.mv[M_UPPER].a) {
            a.my = 1;
            a.mx = dir;
            return a;
        }
        if (!g.can_cancel(me) || me.hit != 1) return a;

        const int mk = attack_move(me.st);
        if (mk >= 0 && me.f > cf.mv[mk].s + cf.mv[mk].a + 1) return a;

        auto ally_in_front = [&](i64 range) -> bool {
            if (!avoid_ff) return false;
            for (int j = 0; j < g.n; ++j) {
                if (j != me_id && team(cf, j) == team(cf, me_id) && g.alive(j)) {
                    i64 sdx = (g.p[j].x - me.x) * me.face;
                    if (sdx >= -300 && sdx <= range + 350 && iabs(g.p[j].y - me.y) < 1600) return true;
                }
            }
            return false;
        };

        if (me.st == S_L1) {
            if (!ally_in_front(1050) && adx <= 1500 && iabs(dy) < 1300) {
                a.act = A_LIGHT;
            }
            return a;
        }
        if (me.st == S_L2) {
            if (allow_super && me.en >= 3 * cf.en_bar && E.hp > 110 && (gr || g.skill_air_ok((int)me.skill, true))) {
                bool super_safe = (me.skill == K_BLINK || me.skill == K_RUSH);
                if (!super_safe) super_safe = !ally_in_front(6000);
                if (super_safe && me.skill != K_COUNTER && me.skill != K_MINE) {
                    a.act = A_SUPER;
                    return a;
                }
            }
            if (E.hp > 95 && adx <= 1380 && iabs(dy) < 1100 && !ally_in_front(1150) && me.y + 3000 < g.M().h) {
                a.act = A_HEAVY;
                a.my = 1; // UPPER -> JC -> AIRL -> AIRH (224 伤 + kd=1 防替身!)
                return a;
            }
            if (adx <= 1650 && iabs(dy) < 1100 && !ally_in_front(1350)) {
                a.act = A_HEAVY; // 184 伤
                return a;
            }
            if (!ally_in_front(1150)) a.act = A_LIGHT; // L3
            return a;
        }
        if (me.st == S_AIRL) {
            if (allow_super && me.en >= 3 * cf.en_bar && E.hp > 110 && g.skill_air_ok((int)me.skill, true)) {
                if (me.skill == K_BLINK || !ally_in_front(5000)) {
                    a.act = A_SUPER;
                    return a;
                }
            }
            if (!ally_in_front(1200)) {
                a.act = A_HEAVY; // AIRH
            }
            return a;
        }
        return a;
    }

    // 分模式能量估值：FFA 保持轻快节奏积极抢残血击杀，1v1 珍惜第 3 格能量憋大招！
    double energy_value(i64 en, i64 en_bar, bool is_ffa) const {
        if (is_ffa) {
            double v = (double)en * 0.066;
            if (en >= 3 * en_bar) v += 30.0;
            else if (en >= 2 * en_bar) v += 10.0;
            return v;
        }
        double v = 0.0;
        i64 b1 = imin(en, en_bar);
        i64 b2 = iclamp(en - en_bar, 0, en_bar);
        i64 b3 = iclamp(en - 2 * en_bar, 0, en_bar);
        v += (double)b1 * 0.062 + (double)b2 * 0.078 + (double)b3 * 0.118;
        if (en >= 3 * en_bar) v += 28.0;
        return v;
    }

    double eval_state(const Game& g, const Game& init_g, int me_id, int target, const Obs& o) const {
        const GameInfo& gi = info();
        const Config& cf = gi.cf;
        const bool is_team = (cf.mode == 2);
        const bool is_ffa = (cf.mode == 1);
        const bool am_boss = (gi.boss() == me_id);
        const Player& me = g.p[me_id];
        const Player& me0 = init_g.p[me_id];

        double sc = 0.0;

        if (g.over) {
            if (is_team) {
                if (g.winner_team == team(cf, me_id)) sc += 6000.0;
                else if (g.winner_team >= 0) sc -= 6000.0;
            } else {
                if (g.winner == me_id) sc += 6000.0;
                else if (me.st == S_KO) sc -= 5500.0;
            }
        }

        const i64 my_dmg = me0.hp - me.hp;
        double self_hp_w = (me.hp < 320) ? 2.25 : (am_boss ? 1.15 : 1.52);
        if (is_ffa && me.hp < 420 && g.n >= 4) self_hp_w = 2.40;
        if (is_team && !am_boss && g.t > 1350) {
            i64 my_thp = 0, max_ehp = 0;
            i64 thp[MAXP] = {};
            for (int j = 0; j < g.n; ++j) if (g.alive(j)) thp[team(cf, j)] += g.p[j].hp;
            my_thp = thp[team(cf, me_id)];
            for (int k = 0; k < g.n; ++k) if (k != team(cf, me_id) && thp[k] > max_ehp) max_ehp = thp[k];
            if (my_thp > max_ehp + 250) self_hp_w = 2.05; // 组队后期血量领先稳健守胜！
        }
        sc -= (double)my_dmg * self_hp_w;
        if (me.st == S_KO && me0.st != S_KO) sc -= 3500.0;

        int enemies_left = 0, enemies_right = 0;
        int alive_enemies = 0;
        for (int j = 0; j < g.n; ++j) {
            if (j == me_id) continue;
            const Player& P = g.p[j];
            const Player& P0 = init_g.p[j];
            if (team(cf, j) == team(cf, me_id)) {
                i64 ally_dmg = P0.hp - P.hp;
                if (ally_dmg > 0) {
                    double mult = (g.lasthit[j] == me_id) ? 3.8 : 1.2;
                    sc -= (double)ally_dmg * mult;
                }
                if (P.st == S_KO && P0.st != S_KO) {
                    sc -= (g.killer[j] == me_id) ? 3000.0 : 800.0;
                }
                if (hurt_state(P.st) && !hurt_state(P0.st) && g.lasthit[j] == me_id) {
                    sc -= 220.0;
                }
            } else {
                i64 e_dmg = P0.hp - P.hp;
                if (e_dmg > 0) {
                    double mult = (g.lasthit[j] == me_id) ? 1.42 : 0.35;
                    if (j == target) mult *= 1.15;
                    if (is_ffa && g.lasthit[j] != me_id) mult = 0.2;
                    sc += (double)e_dmg * mult;
                }
                if (P.st == S_KO && P0.st != S_KO) {
                    if (g.killer[j] == me_id) {
                        sc += is_ffa ? 1500.0 : (am_boss ? 1300.0 : 1050.0);
                    } else {
                        sc += is_team ? 600.0 : 180.0;
                    }
                }
                if (g.alive(j)) {
                    ++alive_enemies;
                    if (P.st == S_LOCKED && P.lk == me_id) {
                        const MoveData& xm = cf.mv[M_XBLINK + me.skill];
                        i64 rem_hits = imax(0, xm.n - me.aux);
                        sc += 180.0 + (double)rem_hits * (double)xm.dmg * 0.92;
                    } else if (P.st == S_PULLED && P.lk == me_id) {
                        // 修正虚高估值：若连段已到第 4+ 下快触发强制倒地，不再为刷 S_PULLED 乱烧 1000 能量！
                        sc += (P.combo >= 4) ? 35.0 : 145.0;
                    } else if (P.st == S_THROWN && P.lk == me_id) {
                        sc += 140.0;
                    } else if (P.st == S_BREAK) {
                        sc += 260.0;
                    } else if (P.st == S_HIT || P.st == S_AIRHIT) {
                        if (g.lasthit[j] == me_id) sc += 95.0 + (double)frames_left(P) * 3.8;
                    } else if (P.st == S_DOWN) {
                        if (g.lasthit[j] == me_id) sc += 55.0;
                    }
                    if (P.gd < P0.gd) sc += (double)(P0.gd - P.gd) * 0.14;

                    if (iabs(P.y - me.y) < 2600 && iabs(P.x - me.x) < 4200) {
                        if (P.x < me.x) ++enemies_left;
                        else ++enemies_right;
                    }
                }
            }
        }

        sc += energy_value(me.en, cf.en_bar, is_ffa) - energy_value(me0.en, cf.en_bar, is_ffa);

        if (me.st == S_HIT || me.st == S_AIRHIT) sc -= 135.0 + (double)frames_left(me) * 4.5;
        else if (me.st == S_LOCKED || me.st == S_THROWN || me.st == S_PULLED) sc -= 320.0;
        else if (me.st == S_BREAK) sc -= 350.0;
        else if (me.st == S_DOWN) sc -= 115.0;
        else if (me.st == S_GSTUN) sc -= 15.0;
        else if (me.st == S_LAND) sc -= (double)frames_left(me) * 6.8;
        else if (me.st == S_THROW && me.f > cf.mv[M_THROW].s + 1) sc -= 115.0 + (double)frames_left(me) * 4.5;
        else if (is_attack(me.st) && me.hit == 0) {
            int mk = attack_move(me.st);
            if (mk >= 0 && me.f > cf.mv[mk].s + cf.mv[mk].a) {
                sc -= 38.0 + (double)frames_left(me) * 6.5;
            }
        } else if ((me.st == S_SKILL || me.st == S_SUPER) && me.hit == 0 && me.sub == 2) {
            if (!(me.st == S_SKILL && me.skill == K_BLINK)) {
                sc -= 32.0 + (double)frames_left(me) * 6.5;
            }
        }

        if (me.gd < 300) sc -= (double)(300 - me.gd) * 0.35;

        if (enemies_left > 0 && enemies_right > 0) {
            sc -= am_boss ? 220.0 : (is_ffa ? 150.0 : 120.0);
        }

        // 强化危险物件规避（特别加强对地雷与锁链链头的预警！）
        for (int k = 0; k < g.no; ++k) {
            const Obj& w = g.o[k];
            if (w.owner == me_id) continue;
            if (w.kind == O_MINE) {
                i64 dx = iabs(me.x - w.x), dy = me.y - w.y;
                if (dx < 1450 && dy >= -250 && dy <= 1050) {
                    double base_p = w.arg ? 195.0 : 85.0;
                    if (dx < 850) base_p *= 1.4;
                    sc -= base_p;
                }
            } else if (w.kind == O_WAVE) {
                i64 dx = me.x - w.x;
                if (dx * w.vx > 0 && iabs(dx) < 3000 && iabs(me.y + 900 - w.y) < 1100) {
                    if (!g.guarding(me) || isign(-w.vx) != me.face) sc -= 85.0;
                }
            } else if (w.kind == O_CHAIN && w.arg == 0) {
                i64 dx = me.x - w.x;
                if (dx * w.vx > 0 && iabs(dx) < 4200 && iabs(me.y + 900 - w.y) < 1500) {
                    sc -= 140.0;
                }
            } else if (w.kind == O_BEAM || w.kind == O_ERUPT) {
                if (iabs(me.x - w.x) < 1500 && iabs(me.y - w.y) < 1800) sc -= 130.0;
            }
        }

        const i64 wlo = g.wall_lo(), whi = g.wall_hi();
        if (whi - wlo > 5000) {
            const i64 edge_d = imin(me.x - wlo, whi - me.x);
            if (edge_d < 1500) sc -= (double)(1500 - edge_d) * 0.025;
        }

        if (target >= 0 && g.alive(target)) {
            const Player& T = g.p[target];
            const i64 dx = T.x - me.x;
            const i64 adx = iabs(dx);
            const i64 ady = iabs(T.y - me.y);

            if (adx > 50 && isign(dx) == me.face) sc += 12.0;
            else if (adx < 1800 && ady < 1400 && isign(dx) != me.face) sc -= 48.0;

            if (adx < 1300 && ady < 800 && isign(me.x - T.x) != T.face && isign(dx) == me.face) {
                sc += 50.0;
            }

            // 面对持链/持波对手且对方能量冷却好：在中远距离避免傻站同水平直线白吃锁链/气功波！
            if ((T.skill == K_CHAIN || T.skill == K_WAVE) && T.en >= cf.en_bar && T.scd <= 8 &&
                adx > 2600 && adx < 9200 && ady < 1100 && me.plat >= -1 && T.plat >= -1) {
                sc -= (T.skill == K_CHAIN) ? 32.0 : 18.0;
            }

            i64 ideal_x = 950;
            if (me.skill == K_CHAIN && me.scd == 0 && me.en >= cf.en_bar && me.en < 2300) ideal_x = 3400;
            else if (me.skill == K_WAVE && me.scd == 0 && me.en >= cf.en_bar && me.en < 2300 && g.t < 1100) ideal_x = 3000;
            else if (me.skill == K_RUSH && me.scd == 0 && me.en >= cf.en_bar && me.en < 2300) ideal_x = 2400;

            double approach_w = 0.022;
            if (is_ffa && alive_enemies >= 3 && T.hp > 300) approach_w = 0.012;
            if (is_team && !am_boss) {
                int ally_side_sum = 0;
                for (int j = 0; j < g.n; ++j) {
                    if (j != me_id && team(cf, j) == team(cf, me_id) && g.alive(j)) {
                        if (iabs(g.p[j].x - T.x) < 3500) {
                            ally_side_sum += (g.p[j].x < T.x ? -1 : 1);
                        }
                    }
                }
                int my_side = (me.x < T.x ? -1 : 1);
                if (ally_side_sum != 0 && isign(ally_side_sum) == -my_side && adx < 2800) {
                    sc += 38.0;
                }
                for (int j = 0; j < g.n; ++j) {
                    if (j != me_id && team(cf, j) == team(cf, me_id) && g.alive(j)) {
                        if (iabs(g.p[j].x - me.x) < 1100 && iabs(g.p[j].y - me.y) < 1200) {
                            sc -= 26.0;
                        }
                    }
                }
            }

            sc -= (double)iabs(adx - ideal_x) * approach_w;
            sc -= (double)ady * 0.032;

            if (T.st == S_DOWN || T.st == S_GETUP) {
                sc -= (double)iabs(adx - 900) * 0.04;
                if (ady < 400) sc += 25.0;
            }
        }

        if (am_boss && alive_enemies >= 2) {
            if ((enemies_left >= 2 && enemies_right == 0) || (enemies_right >= 2 && enemies_left == 0)) {
                sc += 72.0;
            }
        }

        (void)o;
        return sc;
    }

    double rollout_one(const Game& init_g, const int* hyp, const MacroCand& mc, int me_id, int target, int horizon, const Obs& o) const {
        Game g = init_g;
        const Config& cf = g.cf;
        const bool is_team = (cf.mode == 2);
        const bool am_boss = (info().boss() == me_id);
        double path_pen = 0.0;
        bool opp_just_recovered[MAXP] = {};
        bool opp_was_hurt[MAXP] = {};
        for (int j = 0; j < g.n; ++j) opp_was_hurt[j] = hurt_state(g.p[j].st);

        for (int step = 0; step < horizon && !g.over; ++step) {
            Action acts[MAXP];
            const Player& me = g.p[me_id];
            int cur_tg = (target >= 0 && g.alive(target)) ? target : g.nearest(me_id);

            if (step > 0) {
                if (me.st == S_LAND && me.len >= 8) path_pen += 14.0;
                else if (me.st == S_THROW && me.f > cf.mv[M_THROW].s + 1) path_pen += 10.0;
                else if (is_attack(me.st) && me.hit == 0) {
                    int mk = attack_move(me.st);
                    if (mk >= 0 && me.f > cf.mv[mk].s + cf.mv[mk].a) path_pen += 7.0;
                } else if (me.st == S_SUPER && me.sub == 2 && me.aux == 0) {
                    path_pen += 14.0;
                }
            }

            if (step == 0) {
                acts[me_id] = mc.first;
            } else {
                if ((me.st == S_HIT || me.st == S_AIRHIT || me.st == S_PULLED) && !me.kd && me.en >= cf.en_bar && me.combo >= 1) {
                    if (me.st == S_PULLED || me.hp < 320) {
                        acts[me_id].act = A_BURST;
                    }
                } else if (me.st == S_UPPER && me.hit == 1 && me.f > cf.mv[M_UPPER].s + cf.mv[M_UPPER].a) {
                    acts[me_id] = combo_followup(g, me_id, cur_tg, true, is_team && !am_boss);
                } else if (g.can_cancel(me) && me.hit == 1) {
                    acts[me_id] = combo_followup(g, me_id, cur_tg, true, is_team && !am_boss);
                } else if (mc.kind == 1 && step <= 5) {
                    acts[me_id] = mc.first;
                    if (cur_tg >= 0) acts[me_id].face = g.p[cur_tg].x >= me.x ? 1 : -1;
                } else if (mc.kind == 2 && step == 1) {
                    acts[me_id].act = A_DASH;
                    acts[me_id].mx = mc.param;
                    acts[me_id].face = mc.first.face;
                } else if (mc.kind == 3 && step == 2) {
                    acts[me_id].act = A_DASH;
                    acts[me_id].mx = mc.param;
                    acts[me_id].face = mc.first.face;
                } else if (mc.kind == 4 && step == mc.param && cur_tg >= 0) {
                    acts[me_id].face = g.p[cur_tg].x >= me.x ? 1 : -1;
                    acts[me_id].act = A_LIGHT;
                } else if (mc.kind == 7 && me.plat == -2 && cur_tg >= 0) {
                    const Player& T = g.p[cur_tg];
                    i64 dir = T.x >= me.x ? 1 : -1;
                    acts[me_id].mx = dir;
                    acts[me_id].face = dir;
                    // 空中追打浮空对手：优先起手极快的 AIRL -> 取消 AIRH！
                    if (iabs(T.x - me.x) < 1200 && iabs(T.y - me.y) < 1250 && !g.invul(T)) acts[me_id].act = A_LIGHT;
                } else if (mc.kind == 6 && step <= 6 && cur_tg >= 0) {
                    acts[me_id].mx = mc.param;
                    acts[me_id].face = g.p[cur_tg].x >= me.x ? 1 : -1;
                } else if (mc.kind == 5 && cur_tg >= 0) {
                    const Player& T = g.p[cur_tg];
                    acts[me_id] = nav.navigate_to(me, T.x, T.y, nav.node_of(T), g.wall_lo(), g.wall_hi(), cf);
                } else if (mc.kind == 10 && cur_tg >= 0 && (me.st == S_IDLE || me.st == S_GUARD)) {
                    // 前进压制宏（Step-in L1）：走近进入 1.25m 确定命中圈立刻出 L1，彻底打破 1.6m 对峙僵局！
                    const Player& T = g.p[cur_tg];
                    i64 dx = T.x - me.x, adx = iabs(dx), dy = T.y - me.y;
                    i64 dir = dx >= 0 ? 1 : -1;
                    acts[me_id].face = dir;
                    if (g.ground(me) && adx <= 1260 && iabs(dy) < 950 && !g.invul(T) && g.stance(T) == 0) {
                        acts[me_id].act = A_LIGHT;
                    } else if (g.ground(me)) {
                        acts[me_id].mx = dir;
                    } else {
                        acts[me_id].mx = dir;
                        if (adx < 1180 && iabs(dy) < 1050 && !g.invul(T)) acts[me_id].act = A_LIGHT;
                    }
                } else if (cur_tg >= 0 && (me.st == S_IDLE || me.st == S_GUARD)) {
                    const Player& T = g.p[cur_tg];
                    i64 dx = T.x - me.x, adx = iabs(dx), dy = T.y - me.y;
                    i64 dir = dx >= 0 ? 1 : -1;
                    acts[me_id].face = dir;
                    const int tst = g.stance(T);
                    if (tst == 2) {
                        acts[me_id].mx = 0;
                    } else if (tst == 1) {
                        if (g.ground(me) && adx <= cf.mv[M_THROW].x1 && iabs(dy) <= 300 && T.tprot == 0) {
                            acts[me_id].act = A_THROW;
                            acts[me_id].mx = dir;
                        } else if (adx > 900) {
                            acts[me_id].mx = dir;
                        }
                    } else if (g.ground(me)) {
                        const bool opp_punishable =
                            T.st == S_HIT || T.st == S_BREAK || T.st == S_AIRHIT || T.st == S_PULLED ||
                            (T.st == S_LAND && frames_left(T) >= 4) ||
                            (T.st == S_THROW && T.f > cf.mv[M_THROW].s + 1 && frames_left(T) >= 5) ||
                            (T.st == S_SKILL && T.sub == 2 && frames_left(T) >= 5) ||
                            (T.st == S_SUPER && T.sub == 2 && frames_left(T) >= 5) ||
                            (is_attack(T.st) && T.hit == 0 && attack_move(T.st) >= 0 &&
                             T.f > cf.mv[attack_move(T.st)].s + cf.mv[attack_move(T.st)].a && frames_left(T) >= 5);
                        const bool back_exposed = (isign(me.x - T.x) != T.face) && !can_act(T);
                        if (g.n == 2 && T.plat == -2 && adx < 1350 && dy > 350 && dy < 2500 && !g.invul(T)) {
                            // 1v1 对空挑飞无敌免疫空攻！（多人局避免原地大收招被第三者偷袭）
                            acts[me_id].act = A_HEAVY;
                            acts[me_id].my = 1;
                        } else if (adx < 1280 && iabs(dy) < 950 && !g.invul(T)) {
                            if (opp_punishable || back_exposed) {
                                acts[me_id].act = A_LIGHT;
                            } else if (T.st == S_GUARD && T.tprot == 0 && adx <= cf.mv[M_THROW].x1) {
                                acts[me_id].act = A_THROW;
                                acts[me_id].mx = dir;
                            } else {
                                acts[me_id].act = A_GUARD;
                            }
                        } else if (adx > 1300) {
                            acts[me_id].mx = dir;
                        }
                    } else {
                        acts[me_id].mx = dir;
                        if (adx < 1180 && iabs(dy) < 1150 && !g.invul(T)) acts[me_id].act = A_LIGHT;
                    }
                }
            }

            for (int j = 0; j < g.n; ++j) {
                if (j == me_id) continue;
                bool now_hurt = hurt_state(g.p[j].st);
                if (opp_was_hurt[j] && !now_hurt && g.p[j].st == S_IDLE) opp_just_recovered[j] = true;
                opp_was_hurt[j] = now_hurt;

                if (team(cf, j) == team(cf, me_id)) {
                    acts[j] = sim_agent_policy(g, j, 0, cur_tg);
                } else {
                    if (opp_just_recovered[j] && g.ground(g.p[j]) && g.p[j].st == S_IDLE &&
                        iabs(g.p[j].x - me.x) < 1600 && iabs(g.p[j].y - me.y) < 1200) {
                        acts[j].face = me.x >= g.p[j].x ? 1 : -1;
                        acts[j].act = A_GUARD;
                        opp_just_recovered[j] = false;
                    } else {
                        acts[j] = sim_agent_policy(g, j, hyp[j], me_id);
                    }
                }
            }
            g.step(acts);
        }

        return eval_state(g, init_g, me_id, target, o) - path_pen;
    }

    bool try_hit_confirm(const Obs& o, const Particle* bel, int n_bel, int target, Action& out_act, Clock::time_point t0, i64 budget_us) const {
        const GameInfo& gi = info();
        const int me_id = gi.me();
        const Player& me = o.me();
        const Config& cf = gi.cf;
        const bool gr = (me.plat >= -1);
        const bool avoid_ff = (cf.mode == 2 && gi.boss() != me_id);
        const Game& g0 = bel[0].g;
        int tg = (target >= 0 && g0.alive(target)) ? target : g0.nearest(me_id);

        if (me.st == S_UPPER && me.hit == 1 && me.f > cf.mv[M_UPPER].s + cf.mv[M_UPPER].a &&
            me.f <= cf.mv[M_UPPER].s + cf.mv[M_UPPER].a + 2) {
            if (tg >= 0) {
                i64 dir = g0.p[tg].x >= me.x ? 1 : -1;
                bool safe_jc = true;
                if (o.n > 2) {
                    int threats = 0;
                    for (int j = 0; j < o.n; ++j) {
                        if (!o.ally(j) && j != tg && g0.alive(j) && iabs(g0.p[j].x - me.x) < 1800 && iabs(g0.p[j].y - me.y) < 1400) ++threats;
                    }
                    if (threats >= 2) safe_jc = false;
                }
                if (safe_jc) {
                    out_act.my = 1;
                    out_act.mx = dir;
                    out_act.face = dir;
                    return true;
                }
            }
            return false;
        }

        if (!g0.can_cancel(me) || me.hit != 1) return false;
        if (my_hit_t >= 0 && o.t - my_hit_t > 2) return false;

        auto ally_in_front = [&](i64 range) -> bool {
            if (!avoid_ff) return false;
            for (int j = 0; j < o.n; ++j) {
                if (j != me_id && o.ally(j) && o.alive(j)) {
                    i64 sdx = (o.p[j].x - me.x) * me.face;
                    if (sdx >= -300 && sdx <= range + 350 && iabs(o.p[j].y - me.y) < 1600) return true;
                }
            }
            return false;
        };

        MacroCand cands[10];
        int nc = 0;
        auto add = [&](i64 act, i64 my = 0, int kind = 0) {
            if (nc >= 10) return;
            MacroCand mc;
            mc.first.act = act;
            mc.first.my = my;
            mc.kind = kind;
            cands[nc++] = mc;
        };

        if (avoid_ff) add(A_NONE);

        if (me.st == S_L1) {
            if (!ally_in_front(1050)) add(A_LIGHT);
            if (me.en >= 3 * cf.en_bar && tg >= 0 && g0.p[tg].hp <= 220 && me.skill != K_COUNTER && me.skill != K_MINE) {
                if (me.skill == K_BLINK || me.skill == K_RUSH || !ally_in_front(5000)) add(A_SUPER, 0, 9);
            }
        } else if (me.st == S_L2) {
            if (me.en >= 3 * cf.en_bar && (gr || g0.skill_air_ok((int)me.skill, true))) {
                if (me.skill != K_COUNTER && me.skill != K_MINE) {
                    if (me.skill == K_BLINK || me.skill == K_RUSH || !ally_in_front(5500)) add(A_SUPER, 0, 9);
                }
            }
            if (!ally_in_front(1150) && me.y + 2800 < gi.M().h) add(A_HEAVY, 1, 7);
            if (!ally_in_front(1350)) add(A_HEAVY, 0);
            if (!ally_in_front(1150)) add(A_LIGHT);
            if (me.en >= cf.en_bar && me.scd == 0 && (me.skill == K_RUSH || me.skill == K_WAVE || me.skill == K_CHAIN)) {
                if (!ally_in_front(4000)) add(A_SKILL, 0, 8);
            }
        } else if (me.st == S_AIRL) {
            if (me.en >= 3 * cf.en_bar && g0.skill_air_ok((int)me.skill, true)) {
                if (me.skill == K_BLINK || !ally_in_front(5000)) add(A_SUPER, 0, 9);
            }
            if (!ally_in_front(1200)) add(A_HEAVY, 0);
            // 低空下落贴近地面时评估落地接地面 L1->L2->UPPER 满连！
            const i64 sy = g0.surface_y(me.x, me.y);
            if (me.vy <= 0 && me.y - sy <= 620 && tg >= 0 && g0.ground(g0.p[tg])) {
                add(A_NONE);
            }
        } else {
            if (me.en >= 3 * cf.en_bar && (gr || g0.skill_air_ok((int)me.skill, true)) &&
                me.skill != K_COUNTER && me.skill != K_MINE && tg >= 0 && g0.p[tg].hp > 80) {
                if (me.skill == K_BLINK || me.skill == K_RUSH || !ally_in_front(5000)) {
                    add(A_NONE);
                    add(A_SUPER, 0, 9);
                }
            }
        }

        if (nc == 0) return false;
        if (nc == 1) {
            out_act = cands[0].first;
            return true;
        }

        const int hor = 26;
        double best_sc = -1e18;
        Action best_a = cands[0].first;
        const int eval_p = imin(n_bel, 2);
        for (int ci = 0; ci < nc; ++ci) {
            if (ci > 0 && elapsed_us(t0) > budget_us) break;
            double sc = 0.0;
            for (int pi = 0; pi < eval_p; ++pi) {
                sc += bel[pi].weight * rollout_one(bel[pi].g, bel[pi].hyp, cands[ci], me_id, tg, hor, o);
            }
            if (sc > best_sc) {
                best_sc = sc;
                best_a = cands[ci].first;
            }
        }
        out_act = best_a;
        return true;
    }

    bool should_burst(const Obs& o, const Particle* bel, int target) const {
        const GameInfo& gi = info();
        const Config& cf = gi.cf;
        const Player& me = o.me();
        if (!((me.st == S_HIT || me.st == S_AIRHIT || me.st == S_PULLED) && !me.kd && me.en >= cf.en_bar && me.combo >= 1 && me.hp > 0)) {
            return false;
        }
        if (me.st == S_PULLED) return true;

        const Game& g0 = bel[0].g;
        int tg = (target >= 0 && g0.alive(target)) ? target : g0.nearest(gi.me());
        if (tg < 0) return false;
        const Player& E = g0.p[tg];
        const i64 dist = iabs(E.x - me.x) + iabs(E.y - me.y);
        const i64 my_rem = frames_left(me);

        // 1. 相杀反杀
        if ((E.st == S_HIT || E.st == S_AIRHIT) && frames_left(E) >= 9 && my_rem >= 6 && dist < 3200) {
            if (E.hp <= 280 || me.hp <= 380) return true;
        }
        if (dist > 2600 && E.st != S_SUPER && !(E.st == S_SKILL && E.skill == K_RUSH)) {
            return false;
        }
        // 2. 血量危急保命
        if (me.hp <= 340 && my_rem >= 6) return true;
        // 3. 对手满 3 格能量准备接大招秒杀
        if (E.en >= 2850 && me.combo <= 2 && my_rem >= 7 && E.skill != K_COUNTER) return true;
        // 4. 多人局被围殴
        if (o.n >= 3 && my_rem >= 7) {
            int near_cnt = 0;
            for (int j = 0; j < o.n; ++j) {
                if (!o.ally(j) && g0.alive(j) && iabs(g0.p[j].x - me.x) < 2300 && iabs(g0.p[j].y - me.y) < 1600) ++near_cnt;
            }
            if (near_cnt >= 2) return true;
        }
        // 5. 挨第 2 下连招止损（但快满 3 格大招时忍住！）
        if (me.combo == 2 && my_rem >= 9 && me.en < 2350 && me.hp <= 660) return true;

        return false;
    }

    void decorate_action(Action& a, const Obs& o, const Game& est, int target) {
        const GameInfo& gi = info();
        const int me_id = gi.me();
        const Player& me = o.me();

        if (o.grouped && target >= 0 && est.alive(target)) {
            const Player& T = est.p[target];
            int my_side = (me.x < T.x) ? -1 : 1;
            if (me.hp < gi.max_hp(me_id) / 4 && gi.boss() != me_id) {
                a.msg = Message{2, 0, -1};
            } else {
                bool ally_other = false;
                for (int j = 0; j < o.n; ++j) {
                    if (j != me_id && o.ally(j) && o.alive(j)) {
                        int as = (o.p[j].x < T.x) ? -1 : 1;
                        if (as == -my_side && iabs(o.p[j].x - T.x) < 4000) ally_other = true;
                    }
                }
                if (ally_other) a.msg = Message{3, my_side, target};
                else a.msg = Message{1, my_side, target};
            }
        }

        if (o.t == 0) {
            if (gi.boss() == me_id) {
                a.say = "来几个都一样，一起上！";
            } else if (gi.boss() >= 0) {
                a.say = "围杀魔头，别挡我刀！";
            } else if (gi.cf.mode == 2) {
                a.say = "背靠背，一个都别放过";
            } else if (gi.cf.mode == 1) {
                a.say = "群雄并起，唯我锁影！";
            } else {
                std::string op_name = (target >= 0) ? gi.name[target] : "";
                std::string s = "亮招吧，" + op_name + "！";
                a.say = display_text(s) ? s : "千机已定，请赐教！";
            }
            a.last_words = "这一局算你命大，再来！";
        } else if (o.t == 1 && !sent_victory_init) {
            sent_victory_init = true;
            if (gi.boss() == me_id) {
                a.victory = "就凭你们几个，还不够看！";
            } else if (gi.cf.mode == 2) {
                a.victory = "配合拉满，零误伤拿下！";
            } else if (gi.cf.mode == 1) {
                a.victory = "武林大会，不过如此！";
            } else {
                std::string op_name = (target >= 0) ? gi.name[target] : "";
                std::string s = op_name + "，承让，下一位！";
                a.victory = display_text(s) ? s : "千机算尽，胜负早定！";
            }
        } else {
            if (a.act == A_SUPER && me.en >= 3 * gi.cf.en_bar && (can_act(me) || est.can_cancel(me))) {
                static const char* super_lines[NSKILL] = {
                    "千影绝杀，影落命休！",
                    "贯日惊雷，一炮清场！",
                    "早就看穿，借力打力！",
                    "疾风裂空，五连绝斩！",
                    "天罗锁魂，跑得掉吗？",
                    "炎狱地裂，寸草不生！"
                };
                a.say = super_lines[iclamp(me.skill, 0, NSKILL - 1)];
            } else if (target >= 0 && est.alive(target) && est.p[target].hp <= 160 && o.t - last_ko_say_t > 60) {
                if (a.act == A_LIGHT || a.act == A_HEAVY || a.act == A_THROW || a.act == A_SKILL || a.act == A_SUPER) {
                    std::string s = gi.name[target] + "，下场休息吧！";
                    a.say = display_text(s) ? s : "这一招，定胜负！";
                    last_ko_say_t = (int)o.t;
                    if (gi.cf.mode == 0) {
                        std::string vn = gi.name[target] + "，延迟六帧照样拿捏";
                        if (display_text(vn)) a.victory = vn;
                        else a.victory = "千机算尽，胜负早定！";
                    }
                }
            } else if (me.skill == K_COUNTER && (me.st == S_SKILL || me.st == S_SUPER)) {
                a.say = "看穿了！破绽百出！";
            }
        }
    }

    Action decide(const Obs& o) {
        const auto t0 = Clock::now();
        const GameInfo& gi = info();
        const Config& cf = gi.cf;
        const int me_id = gi.me();
        const Player& me = o.me();

        // 零堆分配 + 严格低延迟软预算，彻底杜绝任何单步超时尖刺！
        const i64 budget_us = (o.n <= 2) ? 2800 : (o.n <= 4 ? 2300 : 1850);

        record_and_learn(o);

        Action best_act;
        if (me.st == S_KO) return best_act;

        int rough_primary = o.nearest();
        if (rough_primary < 0) return best_act;

        Particle bel[8];
        int n_bel = build_belief(o, rough_primary, bel, 8, t0, budget_us);

        int target = select_target(o, bel[0].g);
        if (target < 0) target = rough_primary;

        if (should_burst(o, bel, target)) {
            best_act.act = A_BURST;
            decorate_action(best_act, o, bel[0].g, target);
            hist[(size_t)(o.t & 31)].my_act = best_act;
            return best_act;
        }

        if (try_hit_confirm(o, bel, n_bel, target, best_act, t0, budget_us)) {
            decorate_action(best_act, o, bel[0].g, target);
            hist[(size_t)(o.t & 31)].my_act = best_act;
            return best_act;
        }

        const bool can_free = (me.st == S_IDLE || me.st == S_GUARD);
        const bool can_blk_cancel = (bel[0].g.can_cancel(me) && me.hit == 2);
        if (!can_free && !can_blk_cancel) {
            decorate_action(best_act, o, bel[0].g, target);
            hist[(size_t)(o.t & 31)].my_act = best_act;
            return best_act;
        }

        const Game& g0 = bel[0].g;
        const Player& T = g0.p[target];
        const i64 dx = T.x - me.x;
        const i64 adx = iabs(dx);
        const i64 dy = T.y - me.y;
        const i64 dir = dx >= 0 ? 1 : -1;
        const bool gr = (me.plat >= -1);
        const i64 wlo = g0.wall_lo(), whi = g0.wall_hi();

        // 精准躲避已起手的 XBLINK 锁定大招（其余大招/锁链交由引擎候选内的冲刺/跳/瞬身安全评估，避免硬编码冲进雷区！）
        if (can_free) {
            for (int j = 0; j < o.n; ++j) {
                if (o.ally(j) || !g0.alive(j)) continue;
                const Player& E = g0.p[j];
                if (E.st == S_SUPER && E.skill == K_BLINK) {
                    const MoveData& xm = cf.mv[M_XBLINK];
                    i64 rem_lock = (xm.s + 1) - E.f;
                    if (rem_lock >= 1 && rem_lock <= 5 && iabs(E.x - me.x) <= xm.rng + 200) {
                        i64 edir = E.x >= me.x ? 1 : -1;
                        if (me.skill == K_BLINK && me.en >= cf.en_bar && me.scd == 0 && rem_lock <= 5) {
                            best_act.face = edir;
                            best_act.act = A_SKILL;
                            decorate_action(best_act, o, g0, j);
                            hist[(size_t)(o.t & 31)].my_act = best_act;
                            return best_act;
                        }
                        if (gr && me.dcd == 0 && rem_lock <= cf.dash_inv) {
                            i64 dash_dir = (iabs(me.x - E.x) > 1500) ? edir : -edir;
                            if ((dash_dir < 0 && me.x - g0.xmin() < 1500) || (dash_dir > 0 && g0.xmax() - me.x < 1500)) dash_dir = -dash_dir;
                            best_act.face = edir;
                            best_act.act = A_DASH;
                            best_act.mx = dash_dir;
                            decorate_action(best_act, o, g0, j);
                            hist[(size_t)(o.t & 31)].my_act = best_act;
                            return best_act;
                        }
                    }
                }
            }
        }

        // 专杀 K_COUNTER
        const int tgt_stance = g0.stance(T);
        if (can_free && tgt_stance > 0 && o.n == 2) {
            const MoveData& cm = cf.mv[tgt_stance == 2 ? M_XCOUNTER : M_COUNTER];
            i64 stance_rem = (cm.s + cm.a) - T.f + 1;
            if (tgt_stance == 1 && gr && stance_rem >= 5 && adx <= cf.mv[M_THROW].x1 + 150 && iabs(dy) <= 300 && T.tprot == 0) {
                best_act.face = dir;
                if (adx <= cf.mv[M_THROW].x1) { best_act.act = A_THROW; best_act.mx = dir; }
                else best_act.mx = dir;
                decorate_action(best_act, o, g0, target);
                hist[(size_t)(o.t & 31)].my_act = best_act;
                return best_act;
            }
            if (tgt_stance == 2 && stance_rem >= 6 && adx < 2200) {
                best_act.face = dir;
                if (adx > 1050) best_act.mx = dir;
                else if (adx < 800) best_act.mx = -dir;
                decorate_action(best_act, o, g0, target);
                hist[(size_t)(o.t & 31)].my_act = best_act;
                return best_act;
            }
        }

        MacroCand cands[36];
        int nc = 0;
        auto push_cand = [&](Action a, int kind = 0, i64 param = 0) {
            if (nc >= 36) return;
            for (int i = 0; i < nc; ++i) {
                const auto& c = cands[i];
                if (c.kind == kind && c.param == param && c.first.mx == a.mx && c.first.my == a.my &&
                    c.first.act == a.act && c.first.face == a.face) return;
            }
            cands[nc++] = {a, kind, param};
        };

        if (can_blk_cancel) {
            Action a0; push_cand(a0, 0);
            if (me.st == S_L1 || me.st == S_L2) {
                Action al; al.act = A_LIGHT; push_cand(al, 0);
                Action ah; ah.act = A_HEAVY; push_cand(ah, 0);
                Action au; au.act = A_HEAVY; au.my = 1; push_cand(au, 7);
            } else if (me.st == S_AIRL) {
                Action ah; ah.act = A_HEAVY; push_cand(ah, 0);
            }
            if (me.en >= cf.en_bar && me.scd == 0 && (gr || g0.skill_air_ok((int)me.skill, false))) {
                Action as; as.act = A_SKILL; push_cand(as, 8);
            }
            if (me.en >= 3 * cf.en_bar && (gr || g0.skill_air_ok((int)me.skill, true))) {
                Action ax; ax.act = A_SUPER; push_cand(ax, 9);
            }
        } else {
            Action nav_a = nav.navigate_to(me, T.x, T.y, nav.node_of(T), wlo, whi, cf);
            push_cand(nav_a, 5);

            { Action a; a.face = dir; a.mx = dir; push_cand(a, 0); }
            if (gr && adx > 1200 && adx < 2800 && iabs(dy) < 1200) {
                // 迈步进圈立刻轻击宏（彻底打破 1.6m 对峙空挥循环！）
                Action a; a.face = dir; a.mx = dir; push_cand(a, 10);
            }
            { Action a; a.face = dir; a.mx = 0; push_cand(a, 0); }
            { Action a; a.face = dir; a.mx = -dir; push_cand(a, 6, -dir); }

            if (gr) {
                Action ag; ag.face = dir; ag.act = A_GUARD; push_cand(ag, 1);
                // 若对手在空中贴近头顶（可能越头 Cross-up），把反方向防御和反方向挑飞都加入候选！
                if (T.plat == -2 && adx < 1600) {
                    Action ag_rev; ag_rev.face = -dir; ag_rev.act = A_GUARD; push_cand(ag_rev, 1);
                    Action au_rev; au_rev.face = -dir; au_rev.act = A_HEAVY; au_rev.my = 1; push_cand(au_rev, 7);
                }
                for (int j = 0; j < o.n; ++j) {
                    if (!o.ally(j) && j != target && g0.alive(j)) {
                        if (iabs(g0.p[j].x - me.x) < 2500 && iabs(g0.p[j].y - me.y) < 1600) {
                            i64 d2 = g0.p[j].x >= me.x ? 1 : -1;
                            if (d2 != dir) { Action ag2; ag2.face = d2; ag2.act = A_GUARD; push_cand(ag2, 1); }
                        }
                    }
                }
                for (int k = 0; k < g0.no; ++k) {
                    if (g0.o[k].kind == O_WAVE && g0.o[k].owner != me_id) {
                        i64 wdir = g0.o[k].vx < 0 ? 1 : -1;
                        if (wdir != dir) { Action agw; agw.face = wdir; agw.act = A_GUARD; push_cand(agw, 1); }
                    }
                }
            }

            if (gr && me.dcd == 0) {
                Action d1; d1.face = dir; d1.act = A_DASH; d1.mx = dir; push_cand(d1, 0);
                Action d2; d2.face = dir; d2.act = A_DASH; d2.mx = -dir; push_cand(d2, 0);
                bool enemy_slow_threat = false;
                for (int j = 0; j < o.n; ++j) {
                    if (!o.ally(j) && g0.alive(j) && (g0.p[j].st == S_SUPER || g0.p[j].st == S_SKILL)) {
                        enemy_slow_threat = true;
                        break;
                    }
                }
                if (enemy_slow_threat) {
                    Action w1; w1.face = dir; w1.mx = -dir; push_cand(w1, 2, -dir);
                    Action w2; w2.face = dir; w2.mx = dir; push_cand(w2, 2, dir);
                    Action w3; w3.face = dir; w3.mx = -dir; push_cand(w3, 3, -dir);
                }
            }

            // 精确计算主目标剩余无敌总帧数（含倒地+起身！根除倒地第 17 帧瞎挥 HEAVY 被对手起身大招反杀！）
            const i64 tgt_inv_rem = (T.st == S_DOWN) ? (frames_left(T) + cf.getup_t)
                                  : (T.st == S_GETUP) ? frames_left(T)
                                  : (T.st == S_THROWN) ? (frames_left(T) + cf.down_t + cf.getup_t)
                                  : T.inv;
            const bool tgt_long_invul = (tgt_inv_rem > 6);
            const i64 closing_vx = imax(0, -(T.vx - me.vx) * dir);
            i64 near_front_adx = tgt_long_invul ? 99999 : adx;
            i64 near_front_ady = tgt_long_invul ? 99999 : iabs(dy);
            if (o.n > 2) {
                for (int j = 0; j < o.n; ++j) {
                    if (!o.ally(j) && g0.alive(j)) {
                        const Player& E = g0.p[j];
                        i64 e_inv = (E.st == S_DOWN) ? (frames_left(E) + cf.getup_t)
                                  : (E.st == S_GETUP) ? frames_left(E)
                                  : E.inv;
                        if (e_inv > 6) continue;
                        i64 sdx = (E.x - me.x) * dir;
                        i64 edy = iabs(E.y - me.y);
                        if (sdx >= -200 && edy < 2400 && iabs(sdx) < near_front_adx) {
                            near_front_adx = iabs(sdx);
                            near_front_ady = edy;
                        }
                    }
                }
            }
            if (gr) {
                if (near_front_adx < 2300 && near_front_ady < 2600) {
                    const i64 l1_lim = (o.n > 2 ? 1500 : 1360) + imin(closing_vx, 420) * 2;
                    if (near_front_adx <= l1_lim) {
                        Action al; al.face = dir; al.act = A_LIGHT; push_cand(al, 0);
                    }
                    // 对手满 3 格大招在起身时绝不用长收招 HEAVY 压起身，免吃无敌大招反杀！
                    const bool risky_wake_heavy = (o.n == 2 && tgt_inv_rem > 0 && T.en >= 3 * cf.en_bar);
                    if (!risky_wake_heavy && near_front_adx <= 1750 + imin(closing_vx, 420) * 2 &&
                        !(o.n == 2 && T.skill == K_COUNTER && T.en >= 3 * cf.en_bar && can_act(T))) {
                        Action ah; ah.face = dir; ah.act = A_HEAVY; push_cand(ah, 0);
                    }
                    if (near_front_adx <= 1550 + imin(closing_vx, 420) * 2) {
                        Action au; au.face = dir; au.act = A_HEAVY; au.my = 1; push_cand(au, 7);
                    }
                    if (near_front_adx < 1550 && near_front_ady < 450 && (o.n > 2 || (T.tprot <= 4 && tgt_inv_rem <= 4))) {
                        Action t1; t1.face = dir; t1.act = A_THROW; t1.mx = dir; push_cand(t1, 0);
                        Action t2; t2.face = dir; t2.act = A_THROW; t2.mx = -dir; push_cand(t2, 0);
                    }
                }
                for (int j = 0; j < o.n; ++j) {
                    if (!o.ally(j) && j != target && g0.alive(j)) {
                        i64 dx2 = g0.p[j].x - me.x;
                        if (iabs(dx2) < 1450 && iabs(g0.p[j].y - me.y) < 1200 && !g0.invul(g0.p[j])) {
                            i64 d2 = dx2 >= 0 ? 1 : -1;
                            if (d2 != dir) {
                                Action al2; al2.face = d2; al2.act = A_LIGHT; push_cand(al2, 0);
                                Action at2; at2.face = d2; at2.act = A_THROW; at2.mx = d2; push_cand(at2, 0);
                            }
                        }
                    }
                }
                if ((T.st == S_DOWN || T.st == S_GETUP) && adx < 1600 && iabs(dy) < 500) {
                    i64 wake = (T.st == S_DOWN) ? (frames_left(T) + cf.getup_t) : frames_left(T);
                    i64 wait_f = wake - cf.mv[M_L1].s;
                    if (wait_f >= 1 && wait_f <= 8) {
                        Action mw; mw.face = dir; mw.mx = (adx > 950 ? dir : 0);
                        push_cand(mw, 4, wait_f);
                    }
                }
            } else {
                const i64 airl_lim = 1850 + imin(closing_vx, 380) * 2;
                const i64 airh_lim = 1950 + imin(closing_vx, 380) * 2;
                if (near_front_ady < 1850) {
                    if (near_front_adx < airl_lim) {
                        Action al; al.face = dir; al.mx = dir; al.act = A_LIGHT; push_cand(al, 0);
                    }
                    if (near_front_adx < airh_lim && !(o.n == 2 && T.skill == K_COUNTER && T.en >= 3 * cf.en_bar && can_act(T))) {
                        Action ah; ah.face = dir; ah.mx = dir; ah.act = A_HEAVY; push_cand(ah, 0);
                    }
                }
                const bool slam_ok = (adx < 950 && dy < -500 && dy > -2600 &&
                                      (T.st == S_HIT || T.st == S_BREAK || T.st == S_LAND ||
                                       (T.st == S_THROW && T.f > cf.mv[M_THROW].s + 1) ||
                                       (T.st == S_SKILL && T.sub == 2) || (T.st == S_SUPER && T.sub == 2)));
                if (slam_ok) {
                    Action as; as.face = dir; as.act = A_HEAVY; as.my = -1; push_cand(as, 0);
                }
                if (!me.jumps && me.jt >= cf.jump2_gap) {
                    Action j1; j1.face = dir; j1.my = 1; j1.mx = dir; push_cand(j1, 7);
                    Action j2; j2.face = dir; j2.my = 1; j2.mx = -dir; push_cand(j2, 0);
                }
            }

            if (gr) {
                Action jf; jf.face = dir; jf.my = 1; jf.mx = dir; push_cand(jf, 7);
                Action jb; jb.face = dir; jb.my = 1; jb.mx = -dir; push_cand(jb, 0);
                Action ju; ju.face = dir; ju.my = 1; ju.mx = 0; push_cand(ju, 0);
                if (me.plat >= 0) {
                    Action dr; dr.face = dir; dr.my = -1; dr.mx = dir; push_cand(dr, 0);
                }
            }

            if (me.en >= cf.en_bar && me.scd == 0 && (gr || g0.skill_air_ok((int)me.skill, false))) {
                Action sk; sk.face = dir; sk.act = A_SKILL; push_cand(sk, 8);
                if ((me.skill == K_WAVE || me.skill == K_CHAIN || me.skill == K_RUSH) && o.n > 2) {
                    Action sk2; sk2.face = -dir; sk2.act = A_SKILL; push_cand(sk2, 8);
                }
            }

            if (me.en >= 3 * cf.en_bar && (gr || g0.skill_air_ok((int)me.skill, true))) {
                Action sup; sup.face = dir; sup.act = A_SUPER; push_cand(sup, 9);
            }
        }

        // 7. 两阶段统一 Horizon 风险敏感前瞻推演（全栈定长零分配！）
        const int h1_uni = (o.n <= 2) ? 10 : 8;
        const int h2_uni = (o.n <= 2) ? 24 : (o.n <= 4 ? 17 : 13);

        ScoredCand s1[36];
        int ns1 = 0;

        const int p1_cnt = imin(n_bel, 2);
        for (int ci = 0; ci < nc; ++ci) {
            if (ci > 3 && elapsed_us(t0) > budget_us * 52 / 100) break;
            if (cands[ci].kind == 8 || cands[ci].kind == 9) continue;
            double sc = 0.0;
            double wsum = 0.0;
            for (int pi = 0; pi < p1_cnt; ++pi) {
                sc += bel[pi].weight * rollout_one(bel[pi].g, bel[pi].hyp, cands[ci], me_id, target, h1_uni, o);
                wsum += bel[pi].weight;
            }
            if (wsum > 0.0) sc /= wsum;
            s1[ns1++] = {ci, sc};
        }

        std::sort(s1, s1 + ns1, [](const ScoredCand& a, const ScoredCand& b) {
            return a.score > b.score;
        });

        int stage2_list[16];
        int ns2 = 0;
        const int top_k = imin(ns1, (o.n <= 2) ? 9 : (o.n <= 4 ? 6 : 5));
        for (int ki = 0; ki < top_k && ns2 < 16; ++ki) stage2_list[ns2++] = s1[ki].idx;
        for (int ci = 0; ci < nc && ns2 < 16; ++ci) {
            if (cands[ci].kind == 8 || cands[ci].kind == 9) {
                stage2_list[ns2++] = ci;
            }
        }

        int best_ci = (ns2 > 0) ? stage2_list[0] : 0;
        double best_final = -1e18;

        double risk_lambda = 0.22;
        if (T.skill == K_COUNTER && T.en >= 3 * cf.en_bar && o.n == 2) risk_lambda = 0.36;
        else if (me.hp < 350) risk_lambda = 0.30;
        else if (o.n == 2 && me.hp > T.hp + 250) risk_lambda = 0.28;

        for (int ki = 0; ki < ns2; ++ki) {
            if (ki > 0 && elapsed_us(t0) > budget_us) break;
            int ci = stage2_list[ki];

            double exp_sc = 0.0;
            double worst_sc = 1e18;
            for (int pi = 0; pi < n_bel; ++pi) {
                if (elapsed_us(t0) > budget_us + 300) break;
                double v = rollout_one(bel[pi].g, bel[pi].hyp, cands[ci], me_id, target, h2_uni, o);
                exp_sc += bel[pi].weight * v;
                if (bel[pi].weight >= 0.08 && v < worst_sc) worst_sc = v;
            }
            if (worst_sc > 1e17) worst_sc = exp_sc;
            double final_sc = (1.0 - risk_lambda) * exp_sc + risk_lambda * worst_sc;
            if (final_sc > best_final) {
                best_final = final_sc;
                best_ci = ci;
            }
        }

        if (nc > 0) best_act = cands[best_ci].first;
        decorate_action(best_act, o, g0, target);
        hist[(size_t)(o.t & 31)].my_act = best_act;
        return best_act;
    }
};

FIGHT_MAIN(Bot)
