// 武林大会 · 格斗对决 AI 选手（v5.1 终极定稿）
// 核心升级（相对 v1）：
//   1. 延迟感知推演对手：在 rollout 的前 DELAY(6) 步中，smart 模拟对手只能看到我方 6 步前的
//      真实历史状态（与真实比赛规则一致），彻底消除 v1 的"0 延迟透视防御"偏差，让 L1/投技/瞬身/锁链
//      得到准确价值评估。
//   2. 更精细的 t-DELAY -> t 信念空间：覆盖 0..4 帧起手偏移（L1/投/防/冲刺/技能/大招/替身），
//      结合在线敌人行为模型与我方/队友实时状态及物件数量做精确一致性过滤与加权。
//   3. 技能与反制精通：全部 6 个技能（瞬身/气功波/架势反击/突进斩/锁链/地雷）的专属战术、
//      瞬身 7 米安全边界与防空放、防裸大招撞 XCOUNTER（2 帧反击 380）、即时确认命中（防被反应替身）、
//      对空挑飞精准惩罚下砸（消除 v1 滥用下砸吃挑飞）。
//   4. 能量与替身经济学：修正 Boss 战过度替身导致大招 0 次的问题；混战中不乱替单段低危空轻/空重；
//      强化 FFA 残血补刀、组队零友伤与消息响应（夹击/掩护/集火）、Boss 防夹击与垂直拉扯。
#include "fight.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

using namespace fight;

namespace {

constexpr int HIST_SZ = 48;
constexpr double INF_SCORE = 1e18;

inline u64 mix64(u64 x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

// ------------------------------------------------------------------ 平台导航图

struct NavTarget { i64 mx = 0, my = 0; };

struct PlatNav {
    struct Surf { i64 x0 = 0, x1 = 0, y = 0; int plat_id = -1; };
    struct Edge {
        int to = -1;
        i64 take_x0 = 0, take_x1 = 0, land_x0 = 0, land_x1 = 0;
        int cost = 10;
        bool drop = false, need_double = false;
    };
    const Config* cf = nullptr;
    const Map* mp = nullptr;
    i64 h1 = 2900, h2 = 4950, r1 = 4200, r2 = 6200;
    std::vector<Surf> s;
    std::vector<std::vector<Edge>> adj;

    void init(const Config& c, const Map& m) {
        cf = &c; mp = &m;
        i64 vy = c.jump_v, y = 0, peak = 0;
        int up_t = 0;
        for (int t = 0; t < 120; ++t) {
            vy = imax(vy - c.grav, -c.fall_max);
            y += vy;
            if (vy > 0) { peak = y; ++up_t; } else break;
        }
        h1 = imax(500, peak - 120);
        r1 = c.air_v * (up_t * 2 + 2);
        i64 vy2 = c.jump2_v, y2 = peak, peak2 = peak;
        int up2 = 0;
        for (int t = 0; t < 120; ++t) {
            vy2 = imax(vy2 - c.grav, -c.fall_max);
            y2 += vy2;
            if (vy2 > 0) { peak2 = y2; ++up2; } else break;
        }
        h2 = imax(h1 + 500, peak2 - 180);
        r2 = c.air_v * (up_t + up2 + up_t + 4);

        s.clear();
        s.push_back({0, m.w, 0, -1});
        for (size_t k = 0; k < m.plats.size(); ++k)
            s.push_back({m.plats[k].x0, m.plats[k].x1, m.plats[k].y, (int)k});
        const int ns = (int)s.size();
        adj.assign(ns, {});
        for (int u = 0; u < ns; ++u) {
            for (int v = 0; v < ns; ++v) {
                if (u == v) continue;
                const i64 dy = s[v].y - s[u].y;
                if (dy == 0) {
                    const i64 gap = s[v].x0 > s[u].x1 ? s[v].x0 - s[u].x1
                                  : (s[u].x0 > s[v].x1 ? s[u].x0 - s[v].x1 : 0);
                    if (gap <= r1) {
                        Edge e; e.to = v;
                        if (s[v].x0 > s[u].x1) {
                            e.take_x0 = imax(s[u].x0, s[u].x1 - 600); e.take_x1 = s[u].x1;
                            e.land_x0 = s[v].x0; e.land_x1 = imin(s[v].x1, s[v].x0 + 1400);
                        } else {
                            e.take_x0 = s[u].x0; e.take_x1 = imin(s[u].x1, s[u].x0 + 600);
                            e.land_x0 = imax(s[v].x0, s[v].x1 - 1400); e.land_x1 = s[v].x1;
                        }
                        e.cost = 18 + (int)(gap / 300);
                        e.need_double = gap > r1 * 2 / 3;
                        adj[u].push_back(e);
                    }
                } else if (dy > 0 && dy <= h2) {
                    const bool dbl = dy > h1;
                    const i64 max_dx = dbl ? (r2 * 5 / 10) : (r1 * 45 / 100);
                    const i64 lo = imax(s[u].x0, s[v].x0 - max_dx);
                    const i64 hi = imin(s[u].x1, s[v].x1 + max_dx);
                    if (lo <= hi) {
                        Edge e; e.to = v;
                        e.take_x0 = lo; e.take_x1 = hi;
                        e.land_x0 = s[v].x0; e.land_x1 = s[v].x1;
                        e.cost = (dbl ? 30 : 19) + (int)(dy / 400);
                        e.need_double = dbl;
                        adj[u].push_back(e);
                    }
                } else if (dy < 0) {
                    const i64 fall_h = -dy;
                    const i64 drift = imin(r1, 900 + fall_h * 7 / 10);
                    const i64 lo = imax(s[u].x0, s[v].x0 - drift);
                    const i64 hi = imin(s[u].x1, s[v].x1 + drift);
                    if (lo <= hi) {
                        Edge e; e.to = v;
                        e.take_x0 = lo; e.take_x1 = hi;
                        e.land_x0 = s[v].x0; e.land_x1 = s[v].x1;
                        e.drop = true;
                        e.cost = 10 + (int)(fall_h / 500);
                        adj[u].push_back(e);
                    }
                }
            }
        }
    }

    int surf_at_pos(i64 x, i64 y) const {
        int best = 0; i64 by = 0;
        for (size_t i = 1; i < s.size(); ++i)
            if (x >= s[i].x0 && x <= s[i].x1 && s[i].y <= y + 80 && s[i].y > by) { by = s[i].y; best = (int)i; }
        return best;
    }

    NavTarget steer(const Player& me, i64 gx, i64 gy, i64 gplat, i64 wlo, i64 whi) const {
        NavTarget nt;
        if (!cf || !mp) return nt;
        const i64 xmin = wlo + cf->half_w, xmax = whi - cf->half_w;
        gx = iclamp(gx, xmin, xmax);

        if (me.plat == -2) {
            nt.mx = iabs(gx - me.x) > 120 ? isign(gx - me.x) : 0;
            const i64 dy = gy - me.y;
            if (!me.jumps && me.jt >= cf->jump2_gap) {
                if (dy > 900 && me.vy <= 90) nt.my = 1;
                else if (dy > 200 && me.vy < -60) nt.my = 1;
                else if (me.y < gy - 100 && me.vy <= 30 && iabs(gx - me.x) < 4200) nt.my = 1;
            }
            return nt;
        }
        const int u = (int)me.plat + 1;
        const int v = (gplat >= 0 && gplat + 1 < (i64)s.size()) ? (int)gplat + 1 : (gplat == -1 ? 0 : surf_at_pos(gx, gy));
        if (u == v || u < 0 || u >= (int)s.size()) {
            nt.mx = iabs(gx - me.x) > 180 ? isign(gx - me.x) : 0;
            return nt;
        }

        const int ns = (int)s.size();
        i64 dist[64]; int first_edge[64]; bool vis[64];
        const int lim = imin(ns, 64);
        for (int i = 0; i < lim; ++i) { dist[i] = 1000000000LL; first_edge[i] = -1; vis[i] = false; }
        if (u >= lim || v >= lim) {
            nt.mx = isign(gx - me.x);
            if (gy > me.y + 1200) nt.my = 1;
            else if (gy < me.y - 1200 && me.plat >= 0) nt.my = -1;
            return nt;
        }
        dist[u] = 0;
        for (int iter = 0; iter < lim; ++iter) {
            int cur = -1; i64 bd = 1000000000LL;
            for (int i = 0; i < lim; ++i) if (!vis[i] && dist[i] < bd) { bd = dist[i]; cur = i; }
            if (cur < 0 || cur == v) break;
            vis[cur] = true;
            for (size_t ei = 0; ei < adj[cur].size(); ++ei) {
                const Edge& e = adj[cur][ei];
                if (e.to >= lim) continue;
                const i64 tx0 = imax(e.take_x0, xmin), tx1 = imin(e.take_x1, xmax);
                const i64 lx0 = imax(e.land_x0, xmin), lx1 = imin(e.land_x1, xmax);
                if (tx0 > tx1 || lx0 > lx1) continue;
                i64 w = e.cost + (cur == u ? iabs(iclamp(me.x, tx0, tx1) - me.x) / 350 : 0);
                if (dist[cur] + w < dist[e.to]) {
                    dist[e.to] = dist[cur] + w;
                    first_edge[e.to] = (cur == u) ? (int)ei : first_edge[cur];
                }
            }
        }
        if (first_edge[v] < 0) {
            nt.mx = iabs(gx - me.x) > 200 ? isign(gx - me.x) : 0;
            if (gy > me.y + 1200) nt.my = 1;
            else if (gy < me.y - 1200 && me.plat >= 0) nt.my = -1;
            return nt;
        }
        const Edge& e = adj[u][first_edge[v]];
        const i64 tx0 = imax(e.take_x0, xmin), tx1 = imin(e.take_x1, xmax);
        const i64 lx0 = imax(e.land_x0, xmin), lx1 = imin(e.land_x1, xmax);
        const i64 aim_x = iclamp(gx, lx0, lx1);
        const i64 take_x = iclamp(aim_x, tx0, tx1);
        if (e.drop) {
            const bool inside = (me.x >= lx0 + 200 && me.x <= lx1 - 200);
            if (me.x >= tx0 && me.x <= tx1 && (inside || iabs(me.x - aim_x) < 1000)) {
                nt.my = -1;
                nt.mx = iabs(aim_x - me.x) > 200 ? isign(aim_x - me.x) : 0;
            } else nt.mx = isign(take_x - me.x);
        } else {
            if (me.x >= tx0 && me.x <= tx1) {
                nt.my = 1;
                nt.mx = iabs(aim_x - me.x) > 150 ? isign(aim_x - me.x) : 0;
                if (me.x < lx0 + 180) nt.mx = 1;
                else if (me.x > lx1 - 180) nt.mx = -1;
            } else nt.mx = isign(take_x - me.x);
        }
        return nt;
    }
};

// ------------------------------------------------------------------ 敌人在线模型

struct OppModel {
    double close_l1 = 4.0, close_guard = 2.8, close_throw = 1.6, close_dash = 1.5;
    double close_heavy = 0.8, close_upper = 0.8, close_jump = 1.2, close_skill = 1.4, close_idle = 1.4;
    double wake_guard = 3.2, wake_l1 = 2.0, wake_throw = 0.8, wake_dash = 1.6, wake_jump = 1.2, wake_skill = 0.8;
    double blk_l1 = 2.2, blk_guard = 2.6, blk_throw = 0.7, blk_dash = 0.9, blk_skill = 1.0;
    double on_blk_cont = 3.5, on_blk_stop = 2.0;
    double burst_yes = 2.4, burst_no = 1.8;
    double mid_skill = 2.5, mid_dash = 2.0, mid_jump = 2.0, mid_walk = 3.5;

    double ct() const {
        return close_l1 + close_guard + close_throw + close_dash + close_heavy + close_upper + close_jump + close_skill + close_idle;
    }
    double p_l1() const { return close_l1 / ct(); }
    double p_guard() const { return close_guard / ct(); }
    double p_throw() const { return close_throw / ct(); }
    double p_dash() const { return close_dash / ct(); }
    double p_heavy() const { return close_heavy / ct(); }
    double p_upper() const { return close_upper / ct(); }
    double p_jump() const { return close_jump / ct(); }
    double p_skill() const { return close_skill / ct(); }
    double p_burst() const { return burst_yes / (burst_yes + burst_no); }
    double p_wake_guard() const { return wake_guard / (wake_guard + wake_l1 + wake_throw + wake_dash + wake_jump + wake_skill); }
    double p_wake_dash() const { return wake_dash / (wake_guard + wake_l1 + wake_throw + wake_dash + wake_jump + wake_skill); }
};

// ------------------------------------------------------------------ 轻量引擎拷贝与辅助

inline void copy_sim_state(Game& dst, const Game& src) {
    dst.t = src.t;
    dst.n = src.n;
    for (int i = 0; i < src.n; ++i) dst.p[i] = src.p[i];
    dst.no = src.no;
    for (int k = 0; k < src.no; ++k) dst.o[k] = src.o[k];
    dst.over = src.over;
    dst.winner = src.winner;
    dst.winner_team = src.winner_team;
    dst.reason = src.reason;
    for (int i = 0; i < MAXP; ++i) {
        dst.lasthit[i] = src.lasthit[i];
        dst.dead_t[i] = src.dead_t[i];
        dst.killer[i] = src.killer[i];
    }
    dst.hits.clear();
}

inline bool ally_in_line(const Game& g, int me_i, i64 face, i64 x0, i64 x1, i64 y0, i64 y1) {
    if (!g.cf.ff) return false;
    const Player& me = g.p[me_i];
    const int my_team = team(g.cf, me_i);
    i64 ax0 = me.x + face * x0, ax1 = me.x + face * x1;
    if (ax0 > ax1) std::swap(ax0, ax1);
    const i64 ay0 = me.y + y0, ay1 = me.y + y1;
    for (int j = 0; j < g.n; ++j) {
        if (j == me_i || !g.alive(j) || team(g.cf, j) != my_team) continue;
        const Player& al = g.p[j];
        if (g.invul(al)) continue;
        if (ax0 <= al.x + g.cf.half_w && al.x - g.cf.half_w <= ax1 &&
            ay0 <= al.y + g.cf.body_h && al.y <= ay1) return true;
    }
    return false;
}

inline bool ally_closer_in_front(const Game& g, int me_i, int foe, i64 face, i64 y0, i64 y1) {
    if (!g.cf.ff) return false;
    const Player& me = g.p[me_i];
    const i64 foe_dx = iabs(g.p[foe].x - me.x);
    return ally_in_line(g, me_i, face, 0, foe_dx + g.cf.half_w, y0, y1);
}

inline bool danger_wave_coming(const Game& g, int me_i, i64 look_ticks, i64& from_dir, bool& unblock) {
    const Player& me = g.p[me_i];
    const Config& cf = g.cf;
    const MoveData& mw = cf.mv[M_WAVE];
    const MoveData& mb = cf.mv[M_XWAVE];
    unblock = false; from_dir = 0;
    for (int k = 0; k < g.no; ++k) {
        const Obj& w = g.o[k];
        if (w.owner == me_i) continue;
        if (!cf.ff && team(cf, (int)w.owner) == team(cf, me_i)) continue;
        if (w.kind == O_WAVE) {
            if (w.vx == 0) continue;
            const i64 dx_now = me.x - w.x;
            if (isign(dx_now) != isign(w.vx) && iabs(dx_now) > cf.half_w + mw.rng) continue;
            if (iabs(dx_now) - cf.half_w - mw.rng <= iabs(w.vx) * look_ticks &&
                w.y + mw.rng >= me.y && w.y - mw.rng <= me.y + cf.body_h) {
                from_dir = -isign(w.vx);
                return true;
            }
        } else if (w.kind == O_BEAM) {
            const Player& own = g.p[w.owner];
            const i64 x0 = imin(w.x, w.arg), x1 = imax(w.x, w.arg);
            if (me.x + cf.half_w >= x0 && me.x - cf.half_w <= x1 &&
                me.y + cf.body_h >= own.y + mb.y0 && me.y <= own.y + mb.y1) {
                from_dir = isign(own.x - me.x);
                if (from_dir == 0) from_dir = -isign(w.vx);
                unblock = true;
                return true;
            }
        } else if (w.kind == O_CHAIN && w.arg == 0) {
            const Player& own = g.p[w.owner];
            const i64 dx_now = me.x - w.x;
            if (isign(dx_now) != isign(w.vx) && iabs(dx_now) > cf.half_w + 300) continue;
            const MoveData& mc = cf.mv[w.vy == 1 ? M_XCHAIN : M_CHAIN];
            const i64 reach_left = mc.rng - iabs(w.x - own.x);
            if (iabs(dx_now) - cf.half_w - 300 <= imax(0LL, imin(reach_left + 900, iabs(w.vx) * look_ticks)) &&
                w.y + 600 >= me.y && w.y - 600 <= me.y + cf.body_h) {
                from_dir = -isign(w.vx);
                unblock = true;
                return true;
            }
        }
    }
    return false;
}

inline bool near_armed_mine(const Game& g, int me_i, i64& mine_x) {
    const Player& me = g.p[me_i];
    const Config& cf = g.cf;
    const i64 rng = cf.mv[M_MINE].rng;
    for (int k = 0; k < g.no; ++k) {
        const Obj& w = g.o[k];
        if (w.kind != O_MINE || w.owner == me_i) continue;
        if (!cf.ff && team(cf, (int)w.owner) == team(cf, me_i)) continue;
        const bool can_det = (g.p[w.owner].skill == K_MINE && g.p[w.owner].en >= 3 * cf.en_bar && g.alive((int)w.owner));
        if (!w.arg && !can_det && w.age < cf.mv[M_MINE].v - 10) continue;
        const i64 pad = can_det ? 900 : 420;
        if (iabs(me.x - w.x) <= rng + pad && me.y >= w.y - 180 && me.y <= w.y + (can_det ? 1600 : 750)) {
            mine_x = w.x;
            return true;
        }
    }
    return false;
}

inline bool near_erupt(const Game& g, int me_i, i64& erupt_x) {
    const Player& me = g.p[me_i];
    const Config& cf = g.cf;
    const MoveData& mm = cf.mv[M_XMINE];
    for (int k = 0; k < g.no; ++k) {
        const Obj& w = g.o[k];
        if (w.owner == me_i) continue;
        if (!cf.ff && team(cf, (int)w.owner) == team(cf, me_i)) continue;
        if (w.kind == O_ERUPT && w.age == 0 && iabs(me.x - w.x) <= mm.x1 + 260 &&
            me.y >= w.y - 250 && me.y <= w.y + mm.y1 + 200) {
            erupt_x = w.x;
            return true;
        }
    }
    for (int j = 0; j < g.n; ++j) {
        if (j == me_i || !g.alive(j)) continue;
        if (!cf.ff && team(cf, j) == team(cf, me_i)) continue;
        const Player& e = g.p[j];
        if (e.st == S_SUPER && e.skill == K_MINE && e.f >= mm.s - 3 && e.f <= mm.s + mm.a) {
            const i64 sy = g.surface_y(e.x, e.y);
            if (iabs(me.y - sy) <= mm.y1 && isign(me.x - e.x) == e.face &&
                iabs(me.x - e.x) <= mm.x0 + mm.n * mm.rng + 500) {
                erupt_x = e.x;
                return true;
            }
        }
    }
    return false;
}

inline bool enemy_slow_threat(const Game& g, int me_i, int& threat_seat, int& frames_to_hit, bool& unblockable, int& threat_sk) {
    const Player& me = g.p[me_i];
    const Config& cf = g.cf;
    threat_seat = -1; frames_to_hit = 999; unblockable = false; threat_sk = -1;
    for (int j = 0; j < g.n; ++j) {
        if (j == me_i || !g.alive(j) || team(cf, j) == team(cf, me_i)) continue;
        const Player& e = g.p[j];
        const i64 dx = iabs(me.x - e.x), dy = iabs(me.y - e.y);
        if (e.st == S_SUPER) {
            const MoveData& m = cf.mv[M_XBLINK + e.skill];
            if (e.skill == K_BLINK && e.f <= m.s + 1 && dx <= m.rng + 250) {
                const int ft = (int)(m.s + 1 - e.f);
                if (ft >= 0 && ft < frames_to_hit) { frames_to_hit = ft; threat_seat = j; unblockable = true; threat_sk = M_XBLINK; }
            } else if (e.skill == K_RUSH && e.sub <= 1 && dx <= m.v * 10 + 1000 && dy < 2000 && isign(me.x - e.x) == e.face) {
                const int ft = (int)imax(0LL, m.s + 1 - e.f);
                if (ft < frames_to_hit) { frames_to_hit = ft; threat_seat = j; unblockable = true; threat_sk = M_XRUSH; }
            } else if (e.skill == K_WAVE && e.f <= m.s + 1 && isign(me.x - e.x) == e.face && me.y + cf.body_h >= e.y + m.y0 && me.y <= e.y + m.y1) {
                const int ft = (int)(m.s + 1 - e.f);
                if (ft < frames_to_hit) { frames_to_hit = ft; threat_seat = j; unblockable = true; threat_sk = M_XWAVE; }
            } else if (e.skill == K_CHAIN && e.f <= m.s + 1 && isign(me.x - e.x) == e.face && dy < 2000) {
                const int ft = (int)imax(0LL, m.s + 1 - e.f);
                if (ft < frames_to_hit) { frames_to_hit = ft; threat_seat = j; unblockable = true; threat_sk = M_XCHAIN; }
            }
        } else if (e.st == S_SKILL && e.skill == K_RUSH && e.sub <= 1 && dx <= 7200 && dy < 1900 && isign(me.x - e.x) == e.face) {
            const int ft = (int)imax(0LL, cf.mv[M_RUSH].s + 1 - e.f);
            if (ft < frames_to_hit) { frames_to_hit = ft; threat_seat = j; unblockable = false; threat_sk = M_RUSH; }
        } else if (e.st == S_SKILL && e.skill == K_BLINK && e.f <= cf.mv[M_BLINK].s + 1 && dx + dy <= cf.mv[M_BLINK].x1 + 300) {
            const int ft = (int)imax(0LL, cf.mv[M_BLINK].s + 1 - e.f);
            if (ft < frames_to_hit) { frames_to_hit = ft; threat_seat = j; unblockable = false; threat_sk = M_BLINK; }
        } else if (e.st == S_HEAVY && e.f <= cf.mv[M_HEAVY].s + 2 && dx <= cf.mv[M_HEAVY].x1 + cf.half_w + 150 && dy < 1800 && isign(me.x - e.x) == e.face) {
            const int ft = (int)imax(0LL, cf.mv[M_HEAVY].s + 1 - e.f);
            if (ft < frames_to_hit) { frames_to_hit = ft; threat_seat = j; unblockable = false; threat_sk = M_HEAVY; }
        }
    }
    return threat_seat >= 0;
}

inline bool foe_has_enemy_mine_near(const Game& g, int me_i, int foe) {
    const Config& cf = g.cf;
    const Player& op = g.p[foe];
    const i64 rng = cf.mv[M_MINE].rng + 700;
    for (int k = 0; k < g.no; ++k) {
        const Obj& w = g.o[k];
        if (w.kind == O_MINE && w.owner == me_i && iabs(op.x - w.x) <= rng &&
            op.y >= w.y - 300 && op.y <= w.y + 1500) return true;
    }
    return false;
}

// ------------------------------------------------------------------ 主 Bot

struct Bot {
    GameInfo gi;
    PlatNav nav;
    Game sim;
    bool initialized = false;

    Obs hist_obs[HIST_SZ];
    bool hist_valid[HIST_SZ]{};
    Action hist_act[HIST_SZ];
    int est_lasthit[MAXP]{};
    int cur_obs_t = -1;

    OppModel opp_mod[MAXP];
    int last_opp_obs_t = -1;

    std::string line_open, line_super, line_counter, line_ko, line_last, line_win;
    bool sent_win = false;

    int choose_skill(const GameInfo& g) {
        // 默认瞬身，待 v2 六技能大循环测试后按模式/场地/敌方技能精细配置
        (void)g;
        return K_CHAIN;
    }

    static std::string fit_line(const std::string& p, const std::string& fb) {
        if (display_text(p, 20)) return p;
        return display_text(fb, 20) ? fb : "";
    }

    void init(const GameInfo& g) {
        gi = g;
        nav.init(gi.cf, gi.M());
        sim.cf = gi.cf;
        sim.map = gi.map;
        sim.keep_hist = false;
        sim.record = false;
        sim.hits.reserve(32);

        for (int i = 0; i < HIST_SZ; ++i) hist_valid[i] = false;
        for (int i = 0; i < MAXP; ++i) est_lasthit[i] = -1;
        cur_obs_t = -1;
        last_opp_obs_t = -1;
        sent_win = false;
        initialized = true;

        const int my = gi.me(), my_team = gi.team_of(my);
        int main_foe = -1;
        for (int i = 0; i < gi.n; ++i) {
            if (gi.team_of(i) != my_team) {
                if (gi.boss() == i) { main_foe = i; break; }
                if (main_foe < 0) main_foe = i;
            }
        }
        const std::string fn = (main_foe >= 0) ? gi.name[main_foe] : "";
        if (gi.boss() == my) {
            line_open = fit_line("尔等齐上，锁链之下无逃", "请多指教");
            line_super = fit_line("统统过来，一个别跑！", "接招！");
            line_ko = fit_line("下一个是谁？", "承让！");
            line_last = fit_line("竟被围攻至此…失算", "佩服！");
            line_win = fit_line("以一敌众，悉数擒拿！", "承让了");
        } else if (gi.cf.mode == 0 && !fn.empty()) {
            line_open = fit_line(fn + "，锁链之下无处可逃", "请多指教，六帧见");
            line_super = fit_line("锁魂断魄，给我过来！", "接招！");
            line_ko = fit_line(fn + "，承让了", "承让了！");
            line_last = fit_line("这一手，算你厉害", "佩服！");
            line_win = fit_line("擒下" + fn + "，痛快！", "胜负已分，承让！");
        } else if (gi.cf.mode == 1) {
            line_open = fit_line("诸位，小心脚下和锁链", "请多指教");
            line_super = fit_line("隔空取命，给我过来！", "接招！");
            line_ko = fit_line("先送一位下场！", "承让！");
            line_last = fit_line("背后冷箭，防不胜防", "失手了");
            line_win = fit_line("群雄并起，唯有我立", "承让了");
        } else {
            line_open = fit_line("队友护阵，我来牵敌", "请多指教");
            line_super = fit_line("锁住了，合力送走！", "接招！");
            line_ko = fit_line("得手，速战速决！", "承让！");
            line_last = fit_line("剩下的交给你们了", "撑不住了");
            line_win = fit_line("同心破敌，酣畅淋漓！", "承让了");
        }
        line_counter = fit_line("来得好，原样奉还！", "反弹！");
    }

    Action infer_ally_action(const Player& a, const Player& b) const {
        Action act; act.face = b.face;
        if (a.st == S_KO) return act;
        if (b.st == S_BURST && a.st != S_BURST) { act.act = A_BURST; return act; }
        if (b.st == S_GUARD && (a.st == S_IDLE || a.st == S_GUARD)) { act.act = A_GUARD; return act; }
        if (b.st != a.st) {
            switch (b.st) {
                case S_L1: case S_L2: case S_L3: case S_AIRL: act.act = A_LIGHT; return act;
                case S_HEAVY: case S_AIRH: act.act = A_HEAVY; return act;
                case S_UPPER: act.act = A_HEAVY; act.my = 1; return act;
                case S_SLAM: act.act = A_HEAVY; act.my = -1; return act;
                case S_THROW: act.act = A_THROW; act.mx = b.aux; return act;
                case S_DASH: act.act = A_DASH; act.mx = b.aux; return act;
                case S_SKILL: act.act = A_SKILL; return act;
                case S_SUPER: act.act = A_SUPER; return act;
                case S_JUMPSQ: act.my = 1; act.mx = b.aux; return act;
                default: break;
            }
        }
        if (a.st == S_IDLE && b.st == S_IDLE) {
            if (a.plat == -2 && b.plat == -2 && a.jumps == 0 && b.jumps == 1) act.my = 1;
            else if (a.plat >= 0 && b.plat == -2 && b.dropt >= gi.cf.drop_t - 1) act.my = -1;
            act.mx = isign(b.aux);
            if (act.mx == 0 && b.vx != 0 && a.plat >= -1) act.mx = isign(b.vx);
        }
        return act;
    }

    void update_opp_models(const Obs& ob) {
        const i64 d = gi.cf.delay;
        const i64 obs_t = imax(0LL, ob.t - d);
        if (obs_t <= last_opp_obs_t || ob.t <= d) return;
        const int prev_t = (int)obs_t - 1;
        const int prev_call_t = (int)ob.t - 1;
        if (prev_t < 0 || prev_call_t < 0 || !hist_valid[prev_t % HIST_SZ] || !hist_valid[prev_call_t % HIST_SZ] ||
            hist_obs[prev_t % HIST_SZ].t != prev_t || hist_obs[prev_call_t % HIST_SZ].t != prev_call_t) {
            last_opp_obs_t = (int)obs_t;
            return;
        }
        const Obs& prev_real = hist_obs[prev_t % HIST_SZ];
        const Obs& prev_ob = hist_obs[prev_call_t % HIST_SZ];
        for (int e = 0; e < ob.n; ++e) {
            if (ob.ally(e)) continue;
            const Player& pe = prev_ob.p[e];
            const Player& ce = ob.p[e];
            if (pe.st == S_KO || ce.st == S_KO) continue;
            OppModel& mod = opp_mod[e];
            if ((pe.st == S_HIT || pe.st == S_AIRHIT || pe.st == S_PULLED) && !pe.kd && pe.en >= gi.cf.en_bar && pe.combo >= 1) {
                if (ce.st == S_BURST) mod.burst_yes += 1.0;
                else if (ce.st == S_HIT || ce.st == S_AIRHIT || ce.st == S_PULLED) mod.burst_no += 0.3;
            }
            if ((pe.st == S_L1 || pe.st == S_L2) && pe.hit == 2) {
                if (ce.st == S_L2 || ce.st == S_L3 || ce.st == S_HEAVY || ce.st == S_UPPER || ce.st == S_SKILL || ce.st == S_SUPER)
                    mod.on_blk_cont += 1.0;
                else if (ce.st == pe.st && ce.f > gi.cf.mv[attack_move(pe.st)].s + 4)
                    mod.on_blk_stop += 0.4;
            }
            if (pe.st == S_IDLE || pe.st == S_GUARD) {
                const Player& mt = prev_real.me();
                const i64 dx = iabs(pe.x - mt.x), dy = iabs(pe.y - mt.y);
                const bool close = (dx <= 1700 && dy <= 1100);
                const bool wake = (pe.tprot >= gi.cf.tprot_t - 3);
                auto dec = [](double& x, double cap) { if (x > cap) x *= 0.92; };
                if (close && wake) {
                    if (ce.st == S_GUARD) mod.wake_guard += 1.0;
                    else if (ce.st == S_L1) mod.wake_l1 += 1.0;
                    else if (ce.st == S_THROW) mod.wake_throw += 1.0;
                    else if (ce.st == S_DASH) mod.wake_dash += 1.0;
                    else if (ce.st == S_JUMPSQ) mod.wake_jump += 1.0;
                    else if (ce.st == S_SKILL || ce.st == S_SUPER) mod.wake_skill += 1.0;
                    dec(mod.wake_guard, 22); dec(mod.wake_dash, 22);
                } else if (mt.hit == 2 && close && pe.st == S_GUARD) {
                    if (ce.st == S_L1) mod.blk_l1 += 1.0;
                    else if (ce.st == S_GUARD) mod.blk_guard += 0.25;
                    else if (ce.st == S_THROW) mod.blk_throw += 1.0;
                    else if (ce.st == S_DASH) mod.blk_dash += 1.0;
                    else if (ce.st == S_SKILL || ce.st == S_SUPER) mod.blk_skill += 1.0;
                } else if (close) {
                    if (ce.st == S_L1) mod.close_l1 += 1.0;
                    else if (ce.st == S_GUARD) mod.close_guard += 0.25;
                    else if (ce.st == S_THROW) mod.close_throw += 1.0;
                    else if (ce.st == S_DASH) mod.close_dash += 1.0;
                    else if (ce.st == S_HEAVY) mod.close_heavy += 1.0;
                    else if (ce.st == S_UPPER) mod.close_upper += 1.0;
                    else if (ce.st == S_JUMPSQ) mod.close_jump += 1.0;
                    else if (ce.st == S_SKILL || ce.st == S_SUPER) mod.close_skill += 1.0;
                    else if (ce.st == S_IDLE) mod.close_idle += 0.08;
                    dec(mod.close_l1, 24); dec(mod.close_guard, 24);
                }
            }
        }
        last_opp_obs_t = (int)obs_t;
    }

    void update_est_lasthit(const Obs& ob) {
        if (ob.n == 2) {
            if (ob.me().hit == 1) est_lasthit[1 - ob.seat] = ob.seat;
            return;
        }
        if (ob.me().hit == 1) {
            const int k = ob.nearest();
            if (k >= 0) est_lasthit[k] = ob.seat;
        }
    }

    bool inbox_wants_target(int enemy_seat) const {
        if (cur_obs_t < 0 || !hist_valid[cur_obs_t % HIST_SZ]) return false;
        const Obs& cur = hist_obs[cur_obs_t % HIST_SZ];
        if (!cur.grouped) return false;
        for (int a = 0; a < cur.n; ++a)
            if (a != cur.seat && cur.ally(a) && cur.alive(a) &&
                cur.inbox[a].target == enemy_seat && (cur.inbox[a].intent == 1 || cur.inbox[a].intent == 3 || cur.inbox[a].intent == 4))
                return true;
        return false;
    }

    int choose_focus_enemy(const Game& g, int i) const {
        const Player& me = g.p[i];
        const Config& cf = g.cf;
        const int my_team = team(cf, i);
        int best = -1; double best_sc = -1e18;
        for (int j = 0; j < g.n; ++j) {
            if (j == i || !g.alive(j) || team(cf, j) == my_team) continue;
            const Player& e = g.p[j];
            const i64 dist = iabs(e.x - me.x) + iabs(e.y - me.y) * 5 / 4;
            double sc = -(double)dist * 0.6;
            if (cf.mode == 1) {
                const double hf = (double)e.hp / (double)imax(1LL, cf.hp);
                sc += (1.0 - hf) * 4200.0;
                if (e.hp <= 220) sc += 2800.0;
                if (e.st == S_HIT || e.st == S_AIRHIT || e.st == S_BREAK || e.st == S_PULLED) sc += 1000.0;
            } else if (cf.mode == 2) {
                const double mhp = (double)imax(1LL, max_hp(cf, j));
                sc += (1.0 - (double)e.hp / mhp) * 2800.0;
                if (e.hp <= 240) sc += 2000.0;
                if (i == gi.me() && inbox_wants_target(j)) sc += 1500.0;
                if (gi.boss() == i && e.hp <= 260) sc += 2400.0;
            }
            if (sc > best_sc) { best_sc = sc; best = j; }
        }
        return best;
    }

    // 决定是否替身（合理节约能量，避免 Boss / 混战狂交替身导致存不满大招）
    bool should_burst_smart(const Game& g, int i) const {
        const Config& cf = g.cf;
        const Player& me = g.p[i];
        if (!((me.st == S_HIT || me.st == S_AIRHIT || me.st == S_PULLED) && !me.kd && me.en >= cf.en_bar && me.combo >= 1))
            return false;
        if (me.st == S_PULLED) return true;
        const bool is_boss = (gi.boss() == i);
        const int foe = g.nearest(i);
        const i64 fdx = (foe >= 0) ? iabs(g.p[foe].x - me.x) : 99999;
        const i64 fdy = (foe >= 0) ? iabs(g.p[foe].y - me.y) : 99999;
        const bool foe_close = (foe >= 0 && fdx <= 2100 && fdy <= 1900);
        const bool foe_super = (foe >= 0 && g.p[foe].en >= 3 * cf.en_bar && foe_close);

        if (is_boss) {
            if (me.hp <= 520) return true;
            if (foe_super && me.st == S_HIT) return true;
            if (me.st == S_HIT && me.combo >= 2) return true;
            if (me.st == S_AIRHIT && me.combo >= 2 && foe_close) return true;
            return false;
        }
        if (cf.mode == 1) {
            if (me.hp <= 300) return true;
            if (foe_super && me.st == S_HIT) return true;
            if (me.st == S_HIT && (me.combo >= 1 && (foe_close || me.en >= 2 * cf.en_bar))) return true;
            if (me.st == S_AIRHIT && me.combo >= 2 && foe_close) return true;
            return false;
        }
        if (me.hp <= 360) return true;
        if (foe_super && me.st == S_HIT) return true;
        if (me.st == S_HIT && me.combo >= 1) return true;
        if (me.st == S_AIRHIT && me.combo >= 2 && foe_close) return true;
        return false;
    }

    // -------------------------------------------------------------- 启发式策略（支持延迟感知对手！）

    Action policy_action(const Game& g, int i, int mode, int step_k, int forced_focus = -1, const Player* delayed_me = nullptr) const {
        Action a;
        const Config& cf = g.cf;
        const Player& me = g.p[i];
        if (me.st == S_KO) return a;

        if ((me.st == S_HIT || me.st == S_AIRHIT || me.st == S_PULLED) && !me.kd && me.en >= cf.en_bar && me.combo >= 1) {
            if (mode == 11) { a.act = A_BURST; return a; }
            if (mode == 0 && should_burst_smart(g, i)) { a.act = A_BURST; return a; }
            return a;
        }

        const int foe = (forced_focus >= 0 && g.alive(forced_focus) && team(cf, forced_focus) != team(cf, i))
                        ? forced_focus : (mode == 0 ? choose_focus_enemy(g, i) : g.nearest(i));
        if (foe < 0) return a;
        const Player& op = (delayed_me != nullptr && foe == gi.me()) ? *delayed_me : g.p[foe];
        const i64 dir = op.x >= me.x ? 1 : -1;
        const i64 dx = iabs(op.x - me.x), dy = op.y - me.y;
        const bool gr = g.ground(me);
        const i64 wlo = g.wall_lo(), whi = g.wall_hi();
        const i64 xmin = wlo + cf.half_w, xmax = whi - cf.half_w;
        a.face = dir;

        // 连段取消
        if (g.can_cancel(me)) {
            if (mode == 16) return a;
            if (me.hit == 1) {
                if (cf.ff && ally_closer_in_front(g, i, foe, me.face, 300, 1700)) return a;
                if (me.st == S_L1) { a.act = A_LIGHT; return a; }
                if (me.st == S_L2) {
                    const bool opp_is_counter = (op.skill == K_COUNTER);
                    const bool can_super = (me.en >= 3 * cf.en_bar && (me.skill == K_CHAIN || g.nearest(i) == foe) &&
                                            (gr || g.skill_air_ok((int)me.skill, true)) &&
                                            (me.skill == K_RUSH || me.skill == K_CHAIN || me.skill == K_BLINK || me.skill == K_WAVE) &&
                                            g.p[foe].hp > 95 && (g.p[foe].en < cf.en_bar || (g.p[foe].hp <= 340 && !opp_is_counter)) &&
                                            !ally_in_line(g, i, me.face, 0, me.skill == K_WAVE ? 20000 : 1800, 0, 1800));
                    if (can_super && (mode == 0 || mode == 10 || mode == 2)) { a.act = A_SUPER; return a; }
                    if (me.skill == K_RUSH && me.en >= cf.en_bar && me.scd == 0 && g.p[foe].hp <= 115 && g.p[foe].hp > 90 &&
                        !ally_in_line(g, i, me.face, 0, 1600, 200, 1700)) {
                        a.act = A_SKILL; return a;
                    }
                    if (dx <= cf.mv[M_UPPER].x1 + cf.half_w - 80 && iabs(dy) <= 900 && g.p[foe].hp > 95 &&
                        !ally_in_line(g, i, me.face, 100, cf.mv[M_UPPER].x1, 600, 2900)) {
                        // L1->L2->UPPER(kd=1不可替身！)->跳追->AIRL->AIRH = 224伤害0能量！
                        a.act = A_HEAVY; a.my = 1; return a;
                    }
                    if (dx <= cf.mv[M_HEAVY].x1 + cf.half_w - 60 && iabs(dy) <= 900) {
                        a.act = A_HEAVY; return a;
                    }
                    a.act = A_LIGHT; return a;
                }
                if (me.st == S_AIRL) {
                    a.act = A_HEAVY;
                    if (op.y < me.y - 300) a.my = -1;
                    return a;
                }
                if (me.st == S_UPPER && me.hit == 1 && me.f > cf.mv[M_UPPER].s + cf.mv[M_UPPER].a && (mode == 0 || mode == 2)) {
                    a.my = 1; a.mx = dir; return a;
                }
            } else if (me.hit == 2) {
                if (me.st == S_L1) {
                    if (mode == 4 || mode == 1) return a;
                    if (dx <= cf.mv[M_L2].x1 + cf.half_w - 20 && iabs(dy) <= 900) { a.act = A_LIGHT; return a; }
                    if (me.skill == K_RUSH && me.en >= cf.en_bar && me.scd == 0 && gr) { a.act = A_SKILL; return a; }
                    if (me.skill == K_COUNTER && me.en >= cf.en_bar && me.scd == 0 && gr) { a.act = A_SKILL; return a; }
                } else if (me.st == S_L2) {
                    if (op.gd <= cf.mv[M_HEAVY].gd && dx <= cf.mv[M_HEAVY].x1 + cf.half_w) { a.act = A_HEAVY; return a; }
                    if (me.skill == K_BLINK && me.en >= cf.en_bar && me.scd == 0 && mode == 0 && dx + iabs(dy) <= 6400) { a.act = A_SKILL; return a; }
                    if (me.skill == K_COUNTER && me.en >= cf.en_bar && me.scd == 0 && gr) { a.act = A_SKILL; return a; }
                    if (me.skill == K_RUSH && me.en >= cf.en_bar && me.scd == 0 && gr && !ally_closer_in_front(g, i, foe, me.face, 200, 1700)) { a.act = A_SKILL; return a; }
                    if (me.skill == K_WAVE && me.en >= cf.en_bar && me.scd == 0 && !ally_closer_in_front(g, i, foe, me.face, 600, 1400)) { a.act = A_SKILL; return a; }
                    if (me.skill == K_CHAIN && me.en >= cf.en_bar && me.scd == 0 && !ally_closer_in_front(g, i, foe, me.face, 500, 1700)) { a.act = A_SKILL; return a; }
                    if ((mode == 2 || mode == 0) && dx <= cf.mv[M_L3].x1 + cf.half_w - 40 && op.gd <= 350) { a.act = A_LIGHT; return a; }
                }
            }
            return a;
        }

        if (me.st != S_IDLE && me.st != S_GUARD) return a;

        // 延迟模式
        if (mode == 16) return a;
        if (mode == 17 && step_k < 1) return a;
        if (mode == 18 && step_k < 1) { a.mx = dir; return a; }
        if (mode == 12 && step_k < 2) { a.mx = dir; return a; }
        if (mode == 19 && step_k < 3) { a.mx = dir; return a; }
        if (mode == 20 && step_k < 4) { a.mx = dir; return a; }
        if (mode == 13 && step_k < 2) { a.mx = dir; return a; }
        if (mode == 14 && step_k < 2) return a;
        if (mode == 21 && step_k < 2) return a;
        if (mode == 22 && step_k < 1) return a;

        if (mode == 4 || (mode == 21 && step_k >= 2)) {
            if (gr) { a.act = A_GUARD; return a; }
            a.mx = -dir; return a;
        }
        if (mode == 7) {
            if (gr && me.dcd == 0 && (dx < 6000 || me.st == S_GUARD)) {
                a.act = A_DASH;
                a.mx = (me.x - xmin < 2500) ? 1 : (xmax - me.x < 2500 ? -1 : -dir);
                return a;
            }
            a.mx = (me.x - xmin < 2000) ? 1 : (xmax - me.x < 2000 ? -1 : -dir);
            return a;
        }
        if (mode == 6 || (mode == 17 && step_k >= 1)) {
            if (gr && me.dcd == 0 && dx > 650) { a.act = A_DASH; a.mx = dir; return a; }
            a.mx = dir;
            if (gr && dx <= cf.mv[M_L1].x1 + cf.half_w - 40 && iabs(dy) <= 900) a.act = A_LIGHT;
            return a;
        }
        if (mode == 8) {
            if (gr && dx < 4500) { a.my = 1; a.mx = dir; return a; }
            if (!gr && dx <= 1500 && iabs(dy) <= 1300) { a.act = A_HEAVY; return a; }
            a.mx = dir; return a;
        }
        if (mode == 15) {
            if (me.plat >= 0 && dy < -500) { a.my = -1; a.mx = dir; return a; }
            if (!gr && dy < -300 && dx < 1600) { a.act = A_HEAVY; a.my = -1; return a; }
            a.mx = dir; return a;
        }
        if (mode == 9 || mode == 14 || mode == 22) {
            if (me.en >= cf.en_bar && me.scd == 0 && (gr || g.skill_air_ok((int)me.skill, false))) {
                const bool ok =
                    (me.skill == K_BLINK && dx + iabs(dy) <= cf.mv[M_BLINK].x1) ||
                    (me.skill == K_WAVE && iabs(dy) <= 950) ||
                    (me.skill == K_COUNTER && dx <= 2100) ||
                    (me.skill == K_RUSH && dx <= 7000 && iabs(dy) <= 1400) ||
                    (me.skill == K_CHAIN && dx <= 10200 && dy >= -1300 && dy <= 1700) ||
                    (me.skill == K_MINE && dx <= 3200);
                if (ok) { a.act = A_SKILL; return a; }
            }
        }
        if (mode == 10) {
            if (me.en >= 3 * cf.en_bar && (gr || g.skill_air_ok((int)me.skill, true))) {
                const bool ok =
                    (me.skill == K_BLINK && dx <= cf.mv[M_XBLINK].rng) ||
                    (me.skill == K_WAVE && iabs(dy) <= 1500) ||
                    (me.skill == K_COUNTER && dx <= 2600) ||
                    (me.skill == K_RUSH && dx <= 10500 && iabs(dy) <= 1600) ||
                    (me.skill == K_CHAIN && dx <= 13000 && dy >= -1300 && dy <= 1700) ||
                    (me.skill == K_MINE && dx <= 9000 && iabs(dy) <= 2000);
                if (ok) { a.act = A_SUPER; return a; }
            }
        }
        if (mode == 3 || mode == 13) {
            if (gr && dx <= cf.mv[M_THROW].x1 && iabs(dy) <= 300 && op.tprot == 0 && !g.invul(op)) {
                a.act = A_THROW; a.mx = dir; return a;
            }
            if (gr && dx > cf.mv[M_THROW].x1) { a.mx = dir; return a; }
        }
        if (mode == 5) {
            if (gr && dx <= cf.mv[M_UPPER].x1 + cf.half_w && dy > 200 && dy <= 2900) { a.act = A_HEAVY; a.my = 1; return a; }
            if (gr && dx <= cf.mv[M_HEAVY].x1 + cf.half_w - 80 && iabs(dy) <= 900) { a.act = A_HEAVY; return a; }
            if (!gr && dx <= cf.mv[M_AIRH].x1 + cf.half_w && iabs(dy) <= 1200) { a.act = A_HEAVY; return a; }
            a.mx = dir; return a;
        }
        if (mode == 2 || mode == 12 || mode == 18 || mode == 19 || mode == 20) {
            if (gr && !g.invul(op) && dx <= cf.mv[M_L1].x1 + cf.half_w - 40 && iabs(dy) <= 900) { a.act = A_LIGHT; return a; }
            if (!gr && !g.invul(op) && dx <= cf.mv[M_AIRL].x1 + cf.half_w && iabs(dy) <= 1200) { a.act = A_LIGHT; return a; }
            const NavTarget nt = nav.steer(me, op.x, op.y, op.plat, wlo, whi);
            a.mx = nt.mx; a.my = nt.my; return a;
        }
        if (mode == 1) {
            const NavTarget nt = nav.steer(me, op.x, op.y, op.plat, wlo, whi);
            a.mx = nt.mx; a.my = nt.my; return a;
        }

        // ---------------- mode == 0: SMART 延续策略 ----------------
        if (delayed_me == nullptr || !(foe == gi.me() && g.p[foe].f <= cf.delay)) {
            int t_seat = -1, ft = 999, t_sk = -1; bool unblock = false;
            if (enemy_slow_threat(g, i, t_seat, ft, unblock, t_sk)) {
                const Player& th = (delayed_me != nullptr && t_seat == gi.me()) ? *delayed_me : g.p[t_seat];
                const i64 th_dir = th.x >= me.x ? 1 : -1;
                a.face = th_dir;
                if (me.skill == K_COUNTER && gr && t_sk != M_XWAVE && t_sk != M_XMINE) {
                    if (me.en >= 3 * cf.en_bar && (t_sk == M_XBLINK || t_sk == M_XRUSH || t_sk == M_XCHAIN) && ft <= 5) {
                        a.act = A_SUPER; return a;
                    }
                    if (me.en >= cf.en_bar && me.scd == 0 && (t_sk == M_HEAVY || t_sk == M_RUSH || t_sk == M_BLINK) && ft <= 4) {
                        a.act = A_SKILL; return a;
                    }
                }
                if (unblock) {
                    if (t_sk == M_XBLINK) {
                        if (gr && me.dcd == 0 && ft >= 0 && ft <= cf.dash_inv - 1) {
                            a.act = A_DASH;
                            a.mx = (me.x - xmin < 2000) ? 1 : (xmax - me.x < 2000 ? -1 : -th_dir);
                            return a;
                        }
                        if (gr && me.dcd > 0 && me.dcd <= ft) return a;
                        if (ft <= 2 && me.skill == K_BLINK && me.en >= cf.en_bar && me.scd == 0) { a.act = A_SKILL; return a; }
                        if (ft >= cf.dash_inv) return a;
                    } else if (t_sk == M_XWAVE) {
                        if (gr && me.dcd == 0 && ft <= 3) { a.act = A_DASH; a.mx = th_dir; return a; }
                        if (gr && me.y + cf.mv[M_XWAVE].y1 < g.M().h) { a.my = 1; a.mx = -th_dir; return a; }
                    } else if (gr && me.dcd == 0 && ft <= 3) {
                        a.act = A_DASH; a.mx = (me.x - xmin < 2000) ? 1 : -th_dir; return a;
                    } else if (me.skill == K_BLINK && me.en >= cf.en_bar && me.scd == 0 && ft <= 4) {
                        a.act = A_SKILL; return a;
                    }
                } else {
                    if (t_sk == M_BLINK && ft <= 3 && gr) { a.act = A_GUARD; a.face = -th_dir; return a; }
                    if (gr && me.gd > 360) { a.act = A_GUARD; return a; }
                    if (gr && me.dcd == 0 && ft <= 3) { a.act = A_DASH; a.mx = -th_dir; return a; }
                }
            }
        }

        {
            i64 from_dir = 0; bool unblock = false;
            if (danger_wave_coming(g, i, 5, from_dir, unblock)) {
                if (from_dir != 0) a.face = from_dir;
                if (!unblock && me.skill == K_COUNTER && me.en >= cf.en_bar && me.scd == 0 && gr) {
                    a.act = A_SKILL; return a;
                }
                if (unblock) {
                    if (gr && me.dcd == 0) { a.act = A_DASH; a.mx = from_dir ? from_dir : dir; return a; }
                    if (me.skill == K_BLINK && me.en >= cf.en_bar && me.scd == 0) { a.act = A_SKILL; return a; }
                    a.my = 1; a.mx = -dir; return a;
                } else {
                    if (gr && me.gd > 260) { a.act = A_GUARD; return a; }
                    if (gr && me.dcd == 0) { a.act = A_DASH; a.mx = from_dir ? from_dir : dir; return a; }
                    a.my = 1; a.mx = from_dir ? from_dir : dir; return a;
                }
            }
            i64 mx_pos = 0;
            if (near_armed_mine(g, i, mx_pos) || near_erupt(g, i, mx_pos)) {
                const i64 away = me.x >= mx_pos ? 1 : -1;
                if (gr && me.dcd == 0) { a.act = A_DASH; a.mx = away; return a; }
                a.my = 1; a.mx = away; return a;
            }
        }

        if (gr && me.tprot >= cf.tprot_t - 2 && dx <= 1650 && iabs(dy) <= 1000 && !g.invul(op) && me.gd > 200) {
            if (op.st == S_L1 || op.st == S_L2 || op.st == S_HEAVY || (op.st == S_SKILL && op.skill == K_RUSH) || op.st == S_IDLE) {
                a.act = A_GUARD; return a;
            }
        }

        const bool op_vuln = (op.st == S_BREAK || op.st == S_HIT || op.st == S_PULLED ||
                              (op.st == S_THROW && op.f >= 5) ||
                              (op.st == S_LAND && op.len - op.f >= 3) ||
                              (op.st == S_SKILL && op.sub == 2 && op.len - op.f >= 5) ||
                              (op.st == S_SUPER && op.sub == 2 && op.len - op.f >= 6));
        if (op_vuln && !g.invul(op)) {
            if (gr && dx <= cf.mv[M_L1].x1 + cf.half_w - 50 && iabs(dy) <= 900 &&
                !ally_closer_in_front(g, i, foe, dir, 400, 1700)) {
                a.act = A_LIGHT; return a;
            }
            if (op.st == S_BREAK && gr && dx <= cf.mv[M_HEAVY].x1 + cf.half_w - 40 && iabs(dy) <= 900) {
                a.act = A_HEAVY; return a;
            }
            if (gr && me.skill == K_RUSH && me.en >= cf.en_bar && me.scd == 0 && dx >= 1700 && dx <= 6400 && iabs(dy) <= 1200 &&
                !ally_closer_in_front(g, i, foe, dir, 200, 1800)) {
                a.act = A_SKILL; return a;
            }
        }

        if (me.skill == K_MINE && gr && me.en >= 3 * cf.en_bar && foe_has_enemy_mine_near(g, i, foe) &&
            !ally_in_line(g, i, dir, -2000, 2000, -500, 1500)) {
            a.act = A_SUPER; return a;
        }

        if (g.invul(op) && (op.st == S_DOWN || op.st == S_GETUP)) {
            if (me.skill == K_MINE && gr && me.en >= cf.en_bar && me.scd == 0 && dx <= 1500 && iabs(dy) <= 500) {
                a.act = A_SKILL; return a;
            }
            if (gr && dx < 760) { a.mx = -dir; return a; }
            if (gr && dx > 1650) { a.mx = dir; return a; }
            return a;
        }

        if (gr && op.plat == -2 && dx <= cf.mv[M_UPPER].x1 + cf.half_w - 20 && dy >= 220 && dy <= 2800 &&
            (op.vy <= 180 || op.st == S_SLAM) && !g.invul(op)) {
            if (!ally_in_line(g, i, dir, 100, cf.mv[M_UPPER].x1, 600, 2900)) {
                a.act = A_HEAVY; a.my = 1; return a;
            }
        }

        if (gr && iabs(dy) <= 950 && !g.invul(op)) {
            if (dx <= cf.mv[M_THROW].x1 - 40 && op.st == S_GUARD && op.tprot == 0 && iabs(dy) <= 300) {
                a.act = A_THROW;
                a.mx = (me.x - xmin < xmax - me.x) ? 1 : -1;
                return a;
            }
            if (dx <= cf.mv[M_L1].x1 + cf.half_w - 80 && !ally_closer_in_front(g, i, foe, dir, 400, 1700)) {
                if (delayed_me == nullptr && op.st == S_L1 && op.f <= 4 && me.gd > 200) {
                    a.act = A_GUARD; return a;
                }
                a.act = A_LIGHT; return a;
            }
            if (me.en >= cf.en_bar && me.scd == 0 && !ally_closer_in_front(g, i, foe, dir, 300, 1800)) {
                const bool op_cnt_ready = (op.skill == K_COUNTER && op.en >= cf.en_bar && op.scd == 0);
                if (me.skill == K_RUSH && !op_cnt_ready && dx >= 2300 && dx <= 6400 && iabs(dy) <= 1000) { a.act = A_SKILL; return a; }
                if (me.skill == K_CHAIN && dx >= 2000 && dx <= 9600 && dy >= -1200 && dy <= 1600) { a.act = A_SKILL; return a; }
                if (me.skill == K_WAVE && !op_cnt_ready && dx >= 2600 && dx <= 12500) { a.act = A_SKILL; return a; }
            }
        }

        if (!gr && !g.invul(op)) {
            if (dx <= cf.mv[M_AIRL].x1 + cf.half_w - 40 && iabs(dy) <= 1200 &&
                !ally_closer_in_front(g, i, foe, dir, -300, 1400)) {
                a.act = A_LIGHT; return a;
            }
            if (dy < -500 && dx <= 850 && op.st != S_UPPER && op.st != S_IDLE) {
                a.act = A_HEAVY; a.my = -1; return a;
            }
        }

        const NavTarget nt = nav.steer(me, op.x, op.y, op.plat, wlo, whi);
        a.mx = nt.mx; a.my = nt.my;
        return a;
    }

    // -------------------------------------------------------------- 信念世界构建（t-DELAY -> t）

    struct BeliefWorld { Game g; double w = 1.0; int hyp_tag = 0; };

    double step_consistency_err(const Game& sim_g, const Obs& real_ob) const {
        double err = 0.0;
        for (int i = 0; i < real_ob.n; ++i) {
            if (!real_ob.ally(i)) continue;
            const Player& s = sim_g.p[i]; const Player& r = real_ob.p[i];
            if (s.st != r.st) err += 42.0;
            else if (s.f != r.f) err += 8.0;
            if (s.hp != r.hp) err += 2.0 * (double)iabs(s.hp - r.hp) + 32.0;
            if (s.gd != r.gd) err += 0.5 * (double)iabs(s.gd - r.gd) + 15.0;
            if (s.hit != r.hit) err += 26.0;
            if (s.plat != r.plat) err += 12.0;
            const i64 dx = iabs(s.x - r.x), dy = iabs(s.y - r.y);
            if (dx > 5) err += imin(60.0, (double)dx * 0.15) + 5.0;
            if (dy > 5) err += imin(60.0, (double)dy * 0.15) + 5.0;
            if (s.combo != r.combo) err += 10.0;
            if (i == real_ob.seat && s.en != r.en) err += 10.0;
        }
        int sa = 0, ra = 0;
        for (int k = 0; k < sim_g.no; ++k) if (real_ob.ally((int)sim_g.o[k].owner) && sim_g.o[k].kind != O_BOOM) ++sa;
        for (const Obj& w : real_ob.objs) if (real_ob.ally((int)w.owner) && w.kind != O_BOOM) ++ra;
        if (sa != ra) err += 20.0 * (double)iabs(sa - ra);
        return err;
    }

    double hyp_prior(int e_seat, int mode, const Player& eb, const Player& mb) const {
        const OppModel& mod = opp_mod[e_seat];
        const i64 dx = iabs(eb.x - mb.x), dy = iabs(eb.y - mb.y);
        const bool close = (dx <= 1850 && dy <= 1150);
        const bool can_sk = (eb.en >= gi.cf.en_bar && eb.scd == 0);
        const bool can_sup = (eb.en >= 3 * gi.cf.en_bar);
        switch (mode) {
            case 0: return 1.9;
            case 1: return 0.65;
            case 2: return close ? 1.6 * (0.4 + 2.4 * mod.p_l1()) : 0.75;
            case 18: return close ? 0.9 * (0.4 + 2.0 * mod.p_l1()) : 0.25;
            case 12: return close ? 0.85 : 0.2;
            case 19: return close ? 0.65 : 0.1;
            case 20: return close ? 0.55 : 0.1;
            case 3: return (close && mb.tprot == 0) ? 1.0 * (0.3 + 2.8 * mod.p_throw()) : 0.2;
            case 13: return (close && mb.tprot == 0) ? 0.45 : 0.0;
            case 4: return close ? 1.2 * (0.3 + 2.4 * mod.p_guard()) : 0.35;
            case 21: return close ? 0.6 : 0.0;
            case 5: return close ? 0.6 * (0.5 + 2.0 * (mod.p_heavy() + mod.p_upper())) : 0.25;
            case 6: return 0.85 * (0.4 + 2.0 * mod.p_dash());
            case 17: return (dx > 800 && dx <= 5200 && eb.dcd == 0) ? 0.55 : 0.0;
            case 7: return (eb.tprot >= gi.cf.tprot_t - 2) ? (0.8 + 1.8 * mod.p_wake_dash()) : 0.55;
            case 8: return 0.85 * (0.4 + 2.0 * mod.p_jump());
            case 9: return can_sk ? (1.25 + 2.0 * mod.p_skill()) : 0.0;
            case 22: return can_sk ? 0.65 : 0.0;
            case 14: return can_sk ? 0.55 : 0.0;
            case 10: return can_sup ? 1.35 : 0.0;
            case 11: return ((eb.st == S_HIT || eb.st == S_AIRHIT || eb.st == S_PULLED) && !eb.kd && eb.en >= gi.cf.en_bar) ? (0.6 + 2.2 * mod.p_burst()) : 0.0;
            case 15: return (eb.plat >= 0 && mb.y < eb.y - 600) ? 0.8 : 0.0;
            case 16: return 0.4;
            default: return 0.3;
        }
    }

    std::vector<BeliefWorld> build_beliefs(const Obs& ob, int max_worlds) {
        std::vector<BeliefWorld> out;
        const i64 delay = gi.cf.delay;
        const i64 base_t = imax(0LL, ob.t - delay);
        const int steps = (int)(ob.t - base_t);

        Game base_g;
        base_g.cf = gi.cf; base_g.map = gi.map; base_g.keep_hist = false; base_g.record = false;
        base_g.t = base_t; base_g.n = ob.n; base_g.no = 0;
        for (int i = 0; i < MAXP; ++i) base_g.lasthit[i] = est_lasthit[i];

        const bool has_hist = hist_valid[base_t % HIST_SZ] && hist_obs[base_t % HIST_SZ].t == base_t;
        for (int i = 0; i < ob.n; ++i)
            base_g.p[i] = (ob.ally(i) && has_hist) ? hist_obs[base_t % HIST_SZ].p[i] : ob.p[i];
        if (has_hist) {
            for (const Obj& w : hist_obs[base_t % HIST_SZ].objs) if (ob.ally((int)w.owner)) base_g.add_obj(w);
        } else {
            for (const Obj& w : ob.objs) if (ob.ally((int)w.owner)) base_g.add_obj(w);
        }
        for (const Obj& w : ob.objs) if (!ob.ally((int)w.owner)) base_g.add_obj(w);

        if (steps <= 0 || !has_hist) {
            out.push_back({base_g, 1.0, 0});
            return out;
        }

        Action ally_acts[8][MAXP];
        for (int s = 0; s < steps; ++s) {
            const i64 tt = base_t + s;
            const Obs& oa = hist_obs[tt % HIST_SZ];
            const Obs& ob2 = hist_obs[(tt + 1) % HIST_SZ];
            for (int j = 0; j < ob.n; ++j) {
                if (j == ob.seat) ally_acts[s][j] = hist_act[tt % HIST_SZ];
                else if (ob.ally(j)) ally_acts[s][j] = infer_ally_action(oa.p[j], ob2.p[j]);
            }
        }

        std::vector<int> enemies;
        for (int j = 0; j < ob.n; ++j) if (!ob.ally(j) && base_g.alive(j)) enemies.push_back(j);
        std::sort(enemies.begin(), enemies.end(), [&](int a, int b) {
            return iabs(base_g.p[a].x - base_g.p[ob.seat].x) + iabs(base_g.p[a].y - base_g.p[ob.seat].y) <
                   iabs(base_g.p[b].x - base_g.p[ob.seat].x) + iabs(base_g.p[b].y - base_g.p[ob.seat].y);
        });

        struct Cand { Game g; double w; double err; int tag; };
        std::vector<Cand> cands;
        double min_err = 1e18;

        auto finish_cands = [&](int main_e) {
            if (cands.empty()) { out.push_back({base_g, 1.0, 0}); return; }
            std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
                if (a.err < 0.5 && b.err >= 0.5) return true;
                if (b.err < 0.5 && a.err >= 0.5) return false;
                return a.w > b.w;
            });
            std::vector<Cand> uniq;
            for (auto& c : cands) {
                if (min_err < 0.5 && c.err >= 0.5 && !uniq.empty()) continue;
                bool dup = false;
                if (main_e >= 0) {
                    for (auto& u : uniq) {
                        const Player& a = c.g.p[main_e]; const Player& b = u.g.p[main_e];
                        if (a.st == b.st && a.f == b.f && a.hp == b.hp && a.en == b.en &&
                            iabs(a.x - b.x) < 120 && iabs(a.y - b.y) < 120 && a.face == b.face) {
                            u.w += c.w; dup = true; break;
                        }
                    }
                }
                if (!dup) uniq.push_back(std::move(c));
            }
            std::sort(uniq.begin(), uniq.end(), [](const Cand& a, const Cand& b) { return a.w > b.w; });
            if ((int)uniq.size() > max_worlds) uniq.resize(max_worlds);
            double sumw = 0.0;
            for (const auto& u : uniq) sumw += u.w;
            if (sumw <= 1e-18) sumw = 1.0;
            for (auto& u : uniq) {
                if (u.err >= 0.5) {
                    for (int j = 0; j < ob.n; ++j) if (ob.ally(j)) u.g.p[j] = ob.p[j];
                    int wi = 0;
                    for (int k = 0; k < u.g.no; ++k) if (!ob.ally((int)u.g.o[k].owner)) u.g.o[wi++] = u.g.o[k];
                    u.g.no = wi;
                    for (const Obj& w : ob.objs) if (ob.ally((int)w.owner)) u.g.add_obj(w);
                    u.g.t = ob.t; u.g.over = false;
                }
                out.push_back({std::move(u.g), u.w / sumw, u.tag});
            }
        };

        if (enemies.size() <= 1) {
            const int e = enemies.empty() ? -1 : enemies[0];
            static const int HYPS[] = {0, 2, 18, 12, 19, 20, 4, 21, 3, 13, 6, 17, 7, 8, 9, 22, 14, 10, 11, 5, 1, 15, 16};
            const int nh = enemies.empty() ? 1 : (int)(sizeof(HYPS) / sizeof(HYPS[0]));
            cands.reserve(nh);
            for (int hi = 0; hi < nh; ++hi) {
                const int m = enemies.empty() ? 0 : HYPS[hi];
                const double pr = (e >= 0) ? hyp_prior(e, m, base_g.p[e], base_g.p[ob.seat]) : 1.0;
                if (pr <= 0.0) continue;
                copy_sim_state(sim, base_g);
                double err = 0.0;
                for (int s = 0; s < steps; ++s) {
                    Action acts[MAXP];
                    for (int j = 0; j < ob.n; ++j) {
                        acts[j] = ob.ally(j) ? ally_acts[s][j] : policy_action(sim, j, m, s, ob.seat);
                    }
                    sim.step(acts);
                    err += step_consistency_err(sim, hist_obs[(base_t + s + 1) % HIST_SZ]);
                    if (sim.over) break;
                }
                if (err < min_err) min_err = err;
                cands.push_back({sim, pr * std::exp(-err * 0.25), err, m});
            }
            finish_cands(e);
            return out;
        }

        static const int MHYPS[] = {0, 2, 4, 3, 6, 7, 9, 10, 8, 11, 12};
        const int nm = (int)(sizeof(MHYPS) / sizeof(MHYPS[0]));
        const int main_e = enemies[0];
        for (int hi = 0; hi < nm; ++hi) {
            const int m = MHYPS[hi];
            const double pr = hyp_prior(main_e, m, base_g.p[main_e], base_g.p[ob.seat]);
            if (pr <= 0.0) continue;
            copy_sim_state(sim, base_g);
            double err = 0.0;
            for (int s = 0; s < steps; ++s) {
                Action acts[MAXP];
                for (int j = 0; j < ob.n; ++j) {
                    if (ob.ally(j)) acts[j] = ally_acts[s][j];
                    else if (j == main_e) acts[j] = policy_action(sim, j, m, s);
                    else acts[j] = policy_action(sim, j, (hi % 3 == 1 ? 2 : 0), s);
                }
                sim.step(acts);
                err += step_consistency_err(sim, hist_obs[(base_t + s + 1) % HIST_SZ]);
                if (sim.over) break;
            }
            if (err < min_err) min_err = err;
            cands.push_back({sim, pr * std::exp(-err * 0.2), err, m});
        }
        {
            copy_sim_state(sim, base_g);
            double err = 0.0;
            for (int s = 0; s < steps; ++s) {
                Action acts[MAXP];
                for (int j = 0; j < ob.n; ++j)
                    acts[j] = ob.ally(j) ? ally_acts[s][j] : policy_action(sim, j, 2, s, ob.seat);
                sim.step(acts);
                err += step_consistency_err(sim, hist_obs[(base_t + s + 1) % HIST_SZ]);
                if (sim.over) break;
            }
            if (err < min_err) min_err = err;
            cands.push_back({sim, 0.75 * std::exp(-err * 0.2), err, 99});
        }
        finish_cands(main_e);
        return out;
    }

    // 凸能量估值：越接近 3 格（大招）每点能量越值钱，防止随便把 1 格气浪费在低收益瞬身/小技能上
    static double en_value(i64 en, i64 bar) {
        const double b = (double)imax(1LL, bar);
        if (en <= bar) return (double)en * (125.0 / b);
        if (en <= 2 * bar) return 125.0 + (double)(en - bar) * (155.0 / b);
        return 280.0 + (double)(en - 2 * bar) * (205.0 / b);
    }

    // -------------------------------------------------------------- 估值函数

    double eval_state(const Game& g, const Game& base_g, int me_i, int focus_e) const {
        const Config& cf = g.cf;
        const int my_team = team(cf, me_i);
        const Player& me = g.p[me_i];
        const Player& bme = base_g.p[me_i];
        const bool is_boss = (gi.boss() == me_i);

        if (g.over) {
            if (cf.mode == 2) {
                if (g.winner_team == my_team) return 90000.0 + (double)me.hp;
                if (g.winner_team < 0) return 0.0;
                return -90000.0 - (double)imax(0LL, focus_e >= 0 ? g.p[focus_e].hp : 0LL);
            } else {
                if (g.winner == me_i) return 90000.0 + (double)me.hp;
                if (g.winner < 0 && g.alive(me_i)) return 5000.0;
                if (g.winner < 0) return -10000.0;
                return -90000.0;
            }
        }

        double sc = 0.0;
        const double d_me_hp = (double)(me.hp - bme.hp);
        if (cf.mode == 0) sc += d_me_hp * 1.15;
        else if (cf.mode == 1) {
            sc += d_me_hp * 1.7;
            if (!g.alive(me_i)) sc -= 20000.0;
        } else {
            sc += d_me_hp * (is_boss ? 1.25 : 1.35);
            if (!g.alive(me_i)) sc -= (is_boss ? 50000.0 : 12000.0);
        }

        int e_left = 0, e_right = 0;
        i64 ally_sum_hp = me.hp, enemy_sum_hp = 0;
        for (int j = 0; j < g.n; ++j) {
            if (j == me_i) continue;
            if (team(cf, j) == my_team) {
                if (g.alive(j)) ally_sum_hp += g.p[j].hp;
                if (cf.mode == 2) {
                    const double d_al = (double)(g.p[j].hp - base_g.p[j].hp);
                    if (d_al < 0) sc += d_al * (g.lasthit[j] == me_i ? 3.8 : 1.15);
                    if (!g.alive(j) && base_g.alive(j)) sc -= (g.lasthit[j] == me_i ? 26000.0 : 8000.0);
                }
            } else {
                if (g.alive(j)) {
                    enemy_sum_hp += g.p[j].hp;
                    const i64 dx = g.p[j].x - me.x;
                    if (iabs(dx) < 5000 && iabs(g.p[j].y - me.y) < 3500) {
                        if (dx < 0) ++e_left; else ++e_right;
                    }
                }
                const double d_en = (double)(base_g.p[j].hp - g.p[j].hp);
                double w = 1.0;
                if (cf.mode == 1) {
                    w = (g.lasthit[j] == me_i) ? 1.35 : 0.25;
                    if (!g.alive(j) && base_g.alive(j)) sc += (g.killer[j] == me_i) ? 4800.0 : 700.0;
                } else if (cf.mode == 2) {
                    w = (j == focus_e) ? 1.18 : 0.95;
                    if (!g.alive(j) && base_g.alive(j)) sc += is_boss ? 7200.0 : 5200.0;
                } else {
                    if (!g.alive(j) && base_g.alive(j)) sc += 32000.0;
                }
                sc += d_en * w;
            }
        }

        sc += en_value(me.en, cf.en_bar) - en_value(bme.en, cf.en_bar);
        if (bme.en >= cf.en_bar && me.en < cf.en_bar) sc -= 40.0;
        if (focus_e >= 0 && g.alive(focus_e))
            sc -= (en_value(g.p[focus_e].en, cf.en_bar) - en_value(base_g.p[focus_e].en, cf.en_bar)) * 0.45;

        sc += (double)(me.gd - bme.gd) * 0.15;
        if (me.st == S_BREAK) sc -= 280.0;
        if (focus_e >= 0 && g.alive(focus_e)) {
            sc -= (double)(g.p[focus_e].gd - base_g.p[focus_e].gd) * 0.13;
            if (g.p[focus_e].st == S_BREAK) sc += 280.0;
        }

        auto state_pen = [&](const Player& p) -> double {
            switch (p.st) {
                case S_LOCKED: return -250.0;
                case S_PULLED: return -180.0;
                case S_THROWN: return -145.0;
                case S_AIRHIT: return p.kd ? -75.0 : -115.0;
                case S_HIT: return -90.0 - (double)frames_left(p) * 3.0;
                case S_BREAK: return -280.0;
                case S_THROW: return (p.f > cf.mv[M_THROW].s + 1) ? -125.0 : -15.0;
                case S_LAND: return -(double)frames_left(p) * 9.0;
                case S_SKILL: return (p.sub == 2) ? -(double)frames_left(p) * 8.0 : 0.0;
                case S_SUPER: return (p.sub == 2) ? -(double)frames_left(p) * 10.0 : (p.sub == 3 ? 160.0 : 0.0);
                case S_DOWN: case S_GETUP: return -18.0;
                default: return 0.0;
            }
        };
        sc += state_pen(me) * 1.1;
        if (focus_e >= 0 && g.alive(focus_e)) sc -= state_pen(g.p[focus_e]) * 0.95;

        const i64 wlo = g.wall_lo(), whi = g.wall_hi(), mid_x = g.M().w / 2;
        if (focus_e >= 0 && g.alive(focus_e)) {
            const Player& fe = g.p[focus_e];
            const i64 dx = iabs(fe.x - me.x), dy = iabs(fe.y - me.y);
            if (isign(fe.x - me.x) == me.face) sc += 25.0;
            else if (dx < 4500 && dy < 2500) sc -= 38.0;

            const bool chase = (cf.mode == 2 ? (ally_sum_hp <= enemy_sum_hp) : (me.hp <= fe.hp)) || (g.t >= cf.shrink_t - 100);
            const i64 ideal_d = (me.skill == K_BLINK || me.skill == K_RUSH) ? 1400
                              : (me.skill == K_CHAIN || me.skill == K_WAVE) ? 3800
                              : (me.skill == K_MINE ? 2200 : 1700);
            sc -= (double)(iabs(dx - ideal_d) + dy * 12 / 10) * (chase ? 0.011 : 0.006);

            const i64 wall_d = imin(me.x - wlo, whi - me.x);
            if (wall_d < 2200) sc -= (double)(2200 - wall_d) * 0.025;
            const i64 fe_wall_d = imin(fe.x - wlo, whi - fe.x);
            if (fe_wall_d < 2200) sc += (double)(2200 - fe_wall_d) * 0.018;
            if (g.t > 1400 && (cf.mode == 2 ? ally_sum_hp > enemy_sum_hp : me.hp > fe.hp))
                sc -= (double)iabs(me.x - mid_x) * 0.004;
        }

        if (e_left > 0 && e_right > 0) sc -= is_boss ? 220.0 : (cf.mode == 1 ? 160.0 : 100.0);

        if (cf.mode == 2 && !is_boss && focus_e >= 0 && g.alive(focus_e)) {
            const Player& fe = g.p[focus_e];
            const i64 my_side = isign(me.x - fe.x);
            for (int j = 0; j < g.n; ++j) {
                if (j == me_i || !g.alive(j) || team(cf, j) != my_team) continue;
                const Player& al = g.p[j];
                if (iabs(al.x - fe.x) < 4200 && iabs(al.y - fe.y) < 1800) {
                    const i64 al_side = isign(al.x - fe.x);
                    if (my_side != 0 && al_side != 0) {
                        if (my_side == -al_side) sc += 36.0;
                        else if (iabs(al.x - me.x) < 1700 && iabs(al.y - me.y) < 1500) sc -= 32.0;
                    }
                }
            }
        }

        i64 mx_pos = 0;
        if (near_armed_mine(g, me_i, mx_pos)) sc -= 105.0;
        if (near_erupt(g, me_i, mx_pos)) sc -= 130.0;
        if (g.t >= cf.shrink_t - 60) sc -= (double)iabs(me.x - mid_x) * 0.005;
        return sc;
    }

    // -------------------------------------------------------------- 候选动作生成

    std::vector<Action> generate_candidates(const Game& g, int me_i, int focus_e) const {
        std::vector<Action> cs;
        const Config& cf = g.cf;
        const Player& me = g.p[me_i];
        const Player* fep = (focus_e >= 0) ? &g.p[focus_e] : nullptr;
        const i64 dir = fep ? (fep->x >= me.x ? 1 : -1) : me.face;
        const i64 dx = fep ? iabs(fep->x - me.x) : 99999;
        const i64 dy = fep ? (fep->y - me.y) : 0;
        const bool gr = g.ground(me);
        const bool foe_down_inv = fep && ((g.invul(*fep) && (fep->st == S_DOWN || fep->st == S_GETUP)) || (fep->st == S_AIRHIT && fep->kd && fep->combo >= 4));
        const bool foe_xcount_up = fep && fep->skill == K_COUNTER && fep->en >= 3 * cf.en_bar &&
                                   (fep->st == S_IDLE || fep->st == S_GUARD);

        auto add = [&](i64 mx, i64 my, i64 act, i64 face) {
            Action a; a.mx = mx; a.my = my; a.act = act; a.face = face;
            for (const auto& x : cs)
                if (x.mx == a.mx && x.my == a.my && x.act == a.act && x.face == a.face) return;
            cs.push_back(a);
        };

        if (me.st == S_HIT || me.st == S_AIRHIT || me.st == S_PULLED) {
            add(0, 0, A_NONE, 0);
            if (!me.kd && me.en >= cf.en_bar && me.combo >= 1) add(0, 0, A_BURST, 0);
            return cs;
        }

        if (g.can_cancel(me)) {
            if (me.hit == 2) add(0, 0, A_NONE, 0);
            if (me.st == S_L1 || me.st == S_L2) add(0, 0, A_LIGHT, 0);
            if (me.st == S_L1 || me.st == S_L2 || me.st == S_AIRL) {
                add(0, 0, A_HEAVY, 0);
                if (gr) add(0, 1, A_HEAVY, 0);
                else add(0, -1, A_HEAVY, 0);
            }
            if (me.st == S_UPPER && me.hit == 1 && me.f > cf.mv[M_UPPER].s + cf.mv[M_UPPER].a)
                add(dir, 1, A_NONE, 0);
            if (me.en >= cf.en_bar && me.scd == 0 && (gr || g.skill_air_ok((int)me.skill, false))) {
                bool sk_ok = true;
                if (me.skill == K_BLINK && dx + iabs(dy) > cf.mv[M_BLINK].x1 - 550) sk_ok = false;
                if (me.skill == K_CHAIN && ally_closer_in_front(g, me_i, focus_e, me.face, 500, 1700)) sk_ok = false;
                // 禁止在 UPPER / SLAM / L3 / HEAVY 命中后盲目取消瞬身浪费能量（UPPER 可免费跳追打 224！）
                if (me.hit == 1 && (me.st == S_UPPER || me.st == S_SLAM || me.st == S_L3 || me.st == S_HEAVY)) {
                    if (!(me.skill == K_WAVE || me.skill == K_RUSH || (me.skill == K_BLINK && fep && fep->hp <= 120 && !fep->kd)))
                        sk_ok = false;
                }
                if (sk_ok) add(0, 0, A_SKILL, 0);
            }
            if (me.en >= 3 * cf.en_bar && (gr || g.skill_air_ok((int)me.skill, true))) {
                add(0, 0, A_SUPER, 0);
            }
            if (cs.empty()) add(0, 0, A_NONE, 0);
            return cs;
        }

        if (me.st != S_IDLE && me.st != S_GUARD) { add(0, 0, A_NONE, 0); return cs; }

        int ts = -1, ft = 999, tsk = -1; bool ub = false;
        const bool slow_danger = enemy_slow_threat(g, me_i, ts, ft, ub, tsk);
        i64 fd = 0; bool wub = false;
        const bool obj_danger = danger_wave_coming(g, me_i, 6, fd, wub);
        const bool emergency = slow_danger || obj_danger;

        auto skill_worth = [&](bool super) -> bool {
            if (!fep) return false;
            if (!super) {
                if (me.en < cf.en_bar || me.scd > 0 || (!gr && !g.skill_air_ok((int)me.skill, false))) return false;
                if (emergency) return true;
                switch (me.skill) {
                    case K_BLINK: return !foe_down_inv && (dx + iabs(dy) <= cf.mv[M_BLINK].x1 - 550);
                    case K_WAVE: return iabs(dy) <= 1600 && !ally_closer_in_front(g, me_i, focus_e, dir, 500, 1500);
                    case K_COUNTER: return dx <= 3000 && iabs(dy) <= 2200;
                    case K_RUSH: return !foe_down_inv && dx <= 7200 && iabs(dy) <= 1700 && !ally_closer_in_front(g, me_i, focus_e, dir, 200, 1800);
                    case K_CHAIN: return !foe_down_inv && !foe_xcount_up && dx <= 9950 && dy >= -1300 && dy <= 1700 && !ally_closer_in_front(g, me_i, focus_e, dir, 500, 1700);
                    case K_MINE: return dx <= 4200;
                    default: return true;
                }
            } else {
                if (me.en < 3 * cf.en_bar || (!gr && !g.skill_air_ok((int)me.skill, true))) return false;
                if (foe_xcount_up && (me.skill == K_BLINK || me.skill == K_RUSH || me.skill == K_CHAIN)) return false;
                if (emergency && me.skill == K_COUNTER) return true;
                switch (me.skill) {
                    case K_BLINK: return !foe_down_inv && dx <= cf.mv[M_XBLINK].rng - 300;
                    case K_WAVE: return !foe_down_inv && iabs(dy) <= 1900 && !ally_in_line(g, me_i, dir, 400, g.M().w, 100, 1800);
                    case K_COUNTER: return dx <= 3200 || slow_danger;
                    case K_RUSH: return !foe_down_inv && dx <= 10800 && iabs(dy) <= 1900 && !ally_closer_in_front(g, me_i, focus_e, dir, 0, 1900);
                    case K_CHAIN: return !foe_down_inv && dx <= 13000 && dy >= -1300 && dy <= 1700 && !ally_closer_in_front(g, me_i, focus_e, dir, 500, 1700);
                    case K_MINE: return foe_has_enemy_mine_near(g, me_i, focus_e) || (!foe_down_inv && dx <= 9500 && iabs(dy) <= 2300);
                    default: return true;
                }
            }
        };

        if (gr) {
            add(0, 0, A_NONE, dir);
            add(dir, 0, A_NONE, dir);
            add(-dir, 0, A_NONE, dir);
            add(0, 0, A_GUARD, dir);
            if (g.n > 2) {
                const int nr = g.nearest(me_i);
                if (nr >= 0 && nr != focus_e) {
                    const i64 nd = g.p[nr].x >= me.x ? 1 : -1;
                    if (nd != dir) add(0, 0, A_GUARD, nd);
                }
            }
            if (me.dcd == 0) { add(dir, 0, A_DASH, dir); add(-dir, 0, A_DASH, dir); }
            add(dir, 1, A_NONE, dir);
            add(-dir, 1, A_NONE, dir);
            add(0, 1, A_NONE, dir);
            if (me.plat >= 0) add(0, -1, A_NONE, dir);
            if (dx <= cf.mv[M_L1].x1 + cf.half_w + 550 && iabs(dy) <= 1300) add(0, 0, A_LIGHT, dir);
            if (dx <= cf.mv[M_HEAVY].x1 + cf.half_w + 650 && iabs(dy) <= 1400) add(0, 0, A_HEAVY, dir);
            if (dx <= cf.mv[M_UPPER].x1 + cf.half_w + 650 && dy >= -200 && dy <= 3100) add(0, 1, A_HEAVY, dir);
            if (fep && dx <= cf.mv[M_THROW].x1 + 500 && iabs(dy) <= 500 && !foe_down_inv && fep->tprot <= 4) {
                add(dir, 0, A_THROW, dir);
                add(-dir, 0, A_THROW, dir);
            }
            if (skill_worth(false)) {
                add(0, 0, A_SKILL, dir);
                if (me.skill == K_MINE) add(0, 0, A_SKILL, -dir);
            }
            if (skill_worth(true)) add(0, 0, A_SUPER, dir);
        } else {
            add(dir, 0, A_NONE, dir);
            add(0, 0, A_NONE, dir);
            add(-dir, 0, A_NONE, dir);
            if (!me.jumps && me.jt >= cf.jump2_gap) { add(dir, 1, A_NONE, dir); add(-dir, 1, A_NONE, dir); }
            if (dx <= 2600 && iabs(dy) <= 2200) { add(0, 0, A_LIGHT, dir); add(0, 0, A_HEAVY, dir); }
            if (dx <= 1400 && dy <= 900 && !foe_down_inv) add(0, -1, A_HEAVY, dir);
            if (skill_worth(false)) add(0, 0, A_SKILL, dir);
            if (skill_worth(true)) add(0, 0, A_SUPER, dir);
        }
        return cs;
    }

    Message make_team_msg(const Obs& ob, int focus_e, const Action& chosen) const {
        Message m;
        if (!ob.grouped || !ob.alive(ob.seat)) return m;
        const Player& me = ob.me();
        if (me.st == S_HIT || me.st == S_AIRHIT || me.st == S_PULLED || me.st == S_LOCKED || me.st == S_BREAK) {
            m.intent = 4; m.side = 0; m.target = focus_e; return m;
        }
        if (me.hp < (i64)(gi.max_hp(ob.seat) * 28 / 100) && chosen.mx != 0 && focus_e >= 0 &&
            chosen.mx == -isign(ob.p[focus_e].x - me.x)) {
            m.intent = 2; m.side = 0; m.target = -1; return m;
        }
        if (focus_e >= 0 && ob.alive(focus_e)) {
            const i64 ms = isign(me.x - ob.p[focus_e].x);
            if (ms != 0 && iabs(me.x - ob.p[focus_e].x) < 4200 && ob.n >= 3) {
                m.intent = 3; m.side = (int)(-ms); m.target = focus_e;
            } else {
                m.intent = 1; m.side = (int)ms; m.target = focus_e;
            }
        }
        return m;
    }

    const Player* delayed_me_for(i64 t_sim, const Player& fallback_base_me) const {
        const i64 view_t = imax(0LL, t_sim - gi.cf.delay);
        if (view_t >= 0 && view_t <= cur_obs_t && hist_valid[view_t % HIST_SZ] && hist_obs[view_t % HIST_SZ].t == view_t) {
            return &hist_obs[view_t % HIST_SZ].p[gi.me()];
        }
        return &fallback_base_me;
    }

    Action decide(const Obs& ob) {
        using Clock = std::chrono::steady_clock;
        const Clock::time_point t0 = Clock::now();
        if (!initialized) init(info());

        hist_obs[ob.t % HIST_SZ] = ob;
        hist_valid[ob.t % HIST_SZ] = true;
        cur_obs_t = (int)ob.t;
        update_opp_models(ob);
        update_est_lasthit(ob);

        const int me_i = ob.seat;
        const Player& me = ob.me();
        Action best;
        if (me.st == S_KO) { hist_act[ob.t % HIST_SZ] = best; return best; }

        const double budget_ms = (ob.n <= 2) ? 4.5 : (ob.n <= 4 ? 4.1 : 3.3);
        auto out_of_time = [&]() -> bool {
            return std::chrono::duration<double, std::milli>(Clock::now() - t0).count() >= budget_ms;
        };

        const bool can_decide = (me.st == S_IDLE || me.st == S_GUARD ||
                                 ((me.st == S_HIT || me.st == S_AIRHIT || me.st == S_PULLED) && !me.kd && me.en >= gi.cf.en_bar && me.combo >= 1) ||
                                 (attack_move(me.st) >= 0 && me.hit && me.f > gi.cf.mv[attack_move(me.st)].s));
        if (!can_decide) {
            hist_act[ob.t % HIST_SZ] = best;
            attach_meta(best, ob, -1);
            return best;
        }

        const int max_worlds = (ob.n <= 2) ? 6 : (ob.n <= 4 ? 4 : 3);
        const std::vector<BeliefWorld> beliefs = build_beliefs(ob, max_worlds);
        const Game& primary = beliefs[0].g;
        const int focus_e = choose_focus_enemy(primary, me_i);
        if (focus_e < 0) {
            hist_act[ob.t % HIST_SZ] = best;
            attach_meta(best, ob, -1);
            return best;
        }

        const Player& fe = primary.p[focus_e];
        const i64 fdx = iabs(fe.x - me.x), fdy = iabs(fe.y - me.y);
        bool any_close = false;
        for (int j = 0; j < primary.n; ++j) {
            if (ob.ally(j) || !primary.alive(j)) continue;
            if (iabs(primary.p[j].x - me.x) <= 13500 && iabs(primary.p[j].y - me.y) <= 4500) { any_close = true; break; }
            if (primary.p[j].en >= 3 * gi.cf.en_bar) { any_close = true; break; }
        }
        if (!any_close) {
            for (const Obj& w : ob.objs) if (!ob.ally((int)w.owner)) { any_close = true; break; }
        }
        if (!any_close && fdx > 13500) {
            const NavTarget nt = nav.steer(me, fe.x, fe.y, fe.plat, primary.wall_lo(), primary.wall_hi());
            best.mx = nt.mx; best.my = nt.my; best.face = isign(fe.x - me.x);
            hist_act[ob.t % HIST_SZ] = best;
            attach_meta(best, ob, focus_e);
            return best;
        }

        const std::vector<Action> cands = generate_candidates(primary, me_i, focus_e);
        if (cands.size() <= 1) {
            best = cands.empty() ? Action() : cands[0];
            hist_act[ob.t % HIST_SZ] = best;
            attach_meta(best, ob, focus_e);
            return best;
        }

        struct OppResp { int mode; double w; };
        std::vector<OppResp> resps;
        const OppModel& fm = opp_mod[focus_e];
        if (ob.n <= 2) {
            resps.push_back({0, 2.3});
            resps.push_back({2, 0.7 + 1.8 * fm.p_l1()});
            resps.push_back({4, 0.65 + 1.6 * fm.p_guard()});
            resps.push_back({3, 0.35 + 1.3 * fm.p_throw()});
            resps.push_back({7, 0.55 + 0.8 * fm.p_wake_dash()});
            if (fe.en >= gi.cf.en_bar && fe.scd == 0) resps.push_back({9, 0.85 + 1.1 * fm.p_skill()});
            if (fe.en >= 3 * gi.cf.en_bar) resps.push_back({10, 0.9});
            if ((fe.st == S_HIT || fe.st == S_AIRHIT || fe.st == S_PULLED || me.st == S_L1 || me.st == S_L2) && fe.en >= gi.cf.en_bar)
                resps.push_back({11, 0.65 + 1.2 * fm.p_burst()});
            if (fdy < -300 || (fdx < 3500 && fe.plat == -2)) resps.push_back({8, 0.6});
            if (fdx <= 1800 && me.plat == -2) resps.push_back({5, 0.85});
        } else if (ob.n <= 4) {
            resps.push_back({0, 2.4});
            resps.push_back({2, 1.05});
            resps.push_back({4, 0.75});
            resps.push_back({7, 0.45});
            if (fe.en >= gi.cf.en_bar && fe.scd == 0) resps.push_back({9, 0.7});
            if (fe.en >= 3 * gi.cf.en_bar) resps.push_back({10, 0.6});
        } else {
            resps.push_back({0, 2.6});
            resps.push_back({2, 1.05});
            resps.push_back({4, 0.6});
        }
        double rsum = 0.0;
        for (const auto& r : resps) rsum += r.w;
        for (auto& r : resps) r.w /= rsum;

        const int horizon = (ob.n <= 2) ? 25 : (ob.n <= 4 ? 18 : 14);
        const Player& base_me = primary.p[me_i];

        std::vector<double> scores(cands.size(), -INF_SCORE);
        std::vector<int> order(cands.size());
        for (size_t i = 0; i < cands.size(); ++i) order[i] = (int)i;
        for (size_t ci = 0; ci < cands.size(); ++ci) {
            copy_sim_state(sim, primary);
            for (int step = 0; step < horizon; ++step) {
                const Player* dme = (gi.cf.mode != 1 && gi.boss() != me_i && step < gi.cf.delay) ? delayed_me_for(sim.t, base_me) : nullptr;
                Action acts[MAXP];
                for (int j = 0; j < sim.n; ++j) {
                    if (j == me_i) acts[j] = (step == 0) ? cands[ci] : policy_action(sim, j, 0, step, focus_e);
                    else if (team(sim.cf, j) == team(sim.cf, me_i)) acts[j] = policy_action(sim, j, 0, step);
                    else acts[j] = policy_action(sim, j, 0, step, -1, dme);
                }
                sim.step(acts);
                if (sim.over) break;
            }
            scores[ci] = eval_state(sim, primary, me_i, focus_e);
        }
        std::sort(order.begin(), order.end(), [&](int a, int b) { return scores[a] > scores[b]; });

        const int eval_k = (int)imin((i64)cands.size(), (i64)(ob.n <= 2 ? 15 : (ob.n <= 4 ? 11 : 8)));
        double best_final = -INF_SCORE;
        int best_ci = order[0];
        std::vector<std::pair<int, double>> ranked;
        ranked.reserve(eval_k);

        for (int ki = 0; ki < eval_k; ++ki) {
            if (ki >= 3 && out_of_time()) break;
            const int ci = order[ki];
            double w_sum = 0.0, total_val = 0.0, worst_val = INF_SCORE;
            for (size_t bi = 0; bi < beliefs.size(); ++bi) {
                if (bi > 0 && out_of_time()) break;
                const BeliefWorld& bw = beliefs[bi];
                for (size_t ri = 0; ri < resps.size(); ++ri) {
                    if (ri > 1 && out_of_time()) break;
                    const OppResp& resp = resps[ri];
                    copy_sim_state(sim, bw.g);
                    for (int step = 0; step < horizon; ++step) {
                        const Player* dme = (gi.cf.mode != 1 && gi.boss() != me_i && resp.mode == 0 && step < gi.cf.delay) ? delayed_me_for(sim.t, bw.g.p[me_i]) : nullptr;
                        Action acts[MAXP];
                        for (int j = 0; j < sim.n; ++j) {
                            if (j == me_i) acts[j] = (step == 0) ? cands[ci] : policy_action(sim, j, 0, step, focus_e);
                            else if (team(sim.cf, j) == team(sim.cf, me_i)) acts[j] = policy_action(sim, j, 0, step);
                            else acts[j] = policy_action(sim, j, resp.mode, step, (j == focus_e ? me_i : -1), dme);
                        }
                        sim.step(acts);
                        if (sim.over) break;
                    }
                    const double v = eval_state(sim, bw.g, me_i, focus_e);
                    const double pw = bw.w * resp.w;
                    total_val += pw * v;
                    w_sum += pw;
                    if (v < worst_val) worst_val = v;
                }
            }
            if (w_sum <= 1e-18) continue;
            const double final_val = 0.78 * (total_val / w_sum) + 0.22 * worst_val;
            ranked.push_back({ci, final_val});
            if (final_val > best_final) { best_final = final_val; best_ci = ci; }
        }

        if (ranked.size() >= 2 && me.st == S_IDLE && fdx <= 1900) {
            std::vector<int> near_best;
            for (const auto& pr : ranked) {
                if (best_final - pr.second <= 7.0 && cands[pr.first].act != A_SUPER && cands[pr.first].act != A_SKILL)
                    near_best.push_back(pr.first);
            }
            if (near_best.size() >= 2) {
                const u64 h = mix64((u64)ob.t * 1315423911ULL ^ (u64)me.hp * 2654435761ULL ^ (u64)me.x ^ ((u64)fe.x << 17) ^ (u64)me_i);
                best_ci = near_best[h % near_best.size()];
            }
        }

        best = cands[best_ci];
        hist_act[ob.t % HIST_SZ] = best;
        attach_meta(best, ob, focus_e);
        return best;
    }

    void attach_meta(Action& a, const Obs& ob, int focus_e) {
        if (ob.grouped) a.msg = make_team_msg(ob, focus_e, a);
        if (ob.t == 0) { a.last_words = line_last; a.say = line_open; return; }
        if (!sent_win) { a.victory = line_win; sent_win = true; }
        if (a.act == A_SUPER) a.say = line_super;
        else if (ob.me().st == S_COUNTER) a.say = line_counter;
        else if (focus_e >= 0 && ob.alive(focus_e) && ob.p[focus_e].hp <= 190 &&
                 (a.act == A_LIGHT || a.act == A_HEAVY || a.act == A_THROW || a.act == A_SKILL)) a.say = line_ko;
    }
};

} // namespace

FIGHT_MAIN(Bot)
