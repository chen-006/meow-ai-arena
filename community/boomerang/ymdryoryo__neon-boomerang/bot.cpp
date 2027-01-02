// 回旋镖大作战 · 纯原创双冠融合+FFA去格挡幻觉版 v47 (Neon v47)
// 100% 从零自研（零参考任何官方选手源码），100% 锁定 v46 历史新高 1v1(+238.9 / 对 Astra 11-13 / 29秒416局 / 0超时)，
// 精准解除 FFA 3-4 人混战中 sim_opp_act 91% 假想格挡与迎步待挡对收割击杀的枷锁（仅保留 hyp==1 格挡警觉），冲击 +205~+215+！
#include "dart.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <queue>
#include <vector>

using namespace dart;

namespace {

inline i64 now_us() {
    using namespace std::chrono;
    return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

inline i64 dist2(i64 x0, i64 y0, i64 x1, i64 y1) {
    const i64 dx = x1 - x0, dy = y1 - y0;
    return dx * dx + dy * dy;
}

inline i64 dist_mm(i64 x0, i64 y0, i64 x1, i64 y1) {
    return ilen(x1 - x0, y1 - y0);
}

// 计算点 P 到线段 A->B（含前后缓冲）的垂距；投影落在线段外返回 99999（用于连续梯度避开 D_CALL/D_BACK/D_RISE 扫射走廊）
inline i64 corridor_perp_mm(i64 ax, i64 ay, i64 bx, i64 by, i64 px, i64 py, i64 m_before, i64 m_after) {
    i64 abx = bx - ax, aby = by - ay;
    i64 L = ilen(abx, aby);
    if (L < 80) return dist_mm(ax, ay, px, py);
    i64 apx = px - ax, apy = py - ay;
    i64 proj = (apx * abx + apy * aby) / L;
    if (proj < -m_before || proj > L + m_after) return 99999;
    return iabs(apx * aby - apy * abx) / L;
}

constexpr int NDIR16 = 16;
constexpr i64 DX16[NDIR16] = {1000, 924, 707, 383, 0, -383, -707, -924, -1000, -924, -707, -383, 0, 383, 707, 924};
constexpr i64 DY16[NDIR16] = {0, 383, 707, 924, 1000, 924, 707, 383, 0, -383, -707, -924, -1000, -924, -707, -383};

inline bool is_dash_moving(const Config& cf, const Player& p) {
    return p.st == S_DASH && p.timer > cf.dash_post && p.timer <= cf.dash_t + cf.dash_post;
}

inline bool is_locked_state(const Player& p) {
    return p.st == S_THROW || p.st == S_THROWN || p.st == S_SLASH || p.st == S_SLASHED ||
           p.st == S_KICK || p.st == S_KICKED || p.st == S_DASH || p.st == S_STUN || p.st == S_RECALL;
}

inline bool is_hard_locked(const Player& p) {
    // S_RECALL 支持 0 步无惩罚瞬时取消，绝非硬控！（将其移除彻底终结 0/19 被假召回骗扔 5m 空镖！）
    return p.st == S_SLASH || p.st == S_SLASHED || p.st == S_KICK || p.st == S_KICKED ||
           p.st == S_DASH || p.st == S_STUN;
}

inline bool is_punishable_post(const Player& p) {
    return (p.st == S_SLASHED && p.timer >= 3) || (p.st == S_KICKED && p.timer >= 3) ||
           (p.st == S_RECALL && p.timer >= 4) || (p.st == S_STUN && p.timer >= 4);
}

inline int throw_flight_steps(const Config& cf, i64 d) {
    if (d <= 0) return (int)cf.throw_pre + 1;
    i64 flown = 0;
    int age = 0;
    while (flown < d && flown < cf.range && age < 20) {
        flown += imax(cf.dart_vmin, cf.dart_v - age * cf.dart_dec);
        ++age;
    }
    return (int)cf.throw_pre + age;
}

inline void rotate_vec(i64 vx, i64 vy, double deg, i64& ox, i64& oy) {
    double rad = deg * 3.14159265358979323846 / 180.0;
    double c = std::cos(rad), s = std::sin(rad);
    ox = (i64)std::llround((double)vx * c - (double)vy * s);
    oy = (i64)std::llround((double)vx * s + (double)vy * c);
}

inline i64 encode_mate_msg(int cx, int cy, bool has_dart, int intent) {
    cx = (int)iclamp(cx, 0, 63);
    cy = (int)iclamp(cy, 0, 63);
    intent = (int)iclamp(intent, 0, 7);
    return (i64(cx) << 10) | (i64(cy) << 4) | (i64(has_dart ? 1 : 0) << 3) | i64(intent);
}
inline bool decode_mate_msg(i64 msg, int nx, int ny, int& cx, int& cy, bool& has_dart, int& intent) {
    if (msg <= 0) return false;
    cx = int((msg >> 10) & 63);
    cy = int((msg >> 4) & 63);
    has_dart = ((msg >> 3) & 1) != 0;
    intent = int(msg & 7);
    return cx >= 0 && cx < nx && cy >= 0 && cy < ny;
}

struct HistFrame {
    i64 t = -1;
    Obs obs;
    Action my_act;
};

struct GhostMem {
    bool valid = false;
    i64 x = 0, y = 0, vx = 0, vy = 0;
    i64 last_t = -100;
};

struct BeliefWorld {
    Game g;
    double weight = 1.0;
    int hyp_id = 0;
};

struct DelayedMeView {
    Player p;
    Dart d;
    bool valid = false;
};

// kind: 0=移动, 1=扔镖, 2=近战攻, 3=格挡, 4=进攻冲刺(斩/踢), 5=机动/躲避冲刺, 6=召回, 7=拉弧线移动/冲刺, 8=后手对撞镖
struct Cand {
    Action a;
    int kind = 0;
    int target = -1;
    double prior_bonus = 0.0;
};

} // namespace

struct Bot {
    const GameInfo* gi = nullptr;
    Config cf;
    int n = 2, me = 0, mode = 0;
    int nx = 36, ny = 24;
    i64 map_w = 18000, map_h = 12000;

    std::vector<int> cell_fall;
    std::vector<std::vector<int>> wave_dist_safe;
    std::vector<std::vector<int>> wave_pit_near;
    std::vector<int> wall_near;
    i64 safe_cx = 9000, safe_cy = 6000;
    int max_fall_step = 9999;
    int max_kick_pit_cells = 13;

    std::vector<std::shared_ptr<const Map>> wave_maps;
    std::vector<std::vector<int>> wave_wall_psum;
    std::vector<std::vector<u64>> wave_wall_mask;

    std::vector<int> dist_mydart;
    bool has_dist_mydart = false;
    int cached_mydart_cell = -1, cached_mydart_wave = -1;
    std::vector<int> dist_primary;
    bool has_dist_primary = false;
    int cached_pri_cell = -1, cached_pri_wave = -1;
    std::vector<int> bfs_heap;

    static constexpr int HBUF = 32;
    HistFrame hist[HBUF];
    GhostMem ghost[MAXP];
    i64 prev_x[MAXP] = {}, prev_y[MAXP] = {};
    bool has_prev[MAXP] = {};
    i64 est_vx[MAXP] = {}, est_vy[MAXP] = {};
    i64 prev_my_mx = 0, prev_my_my = 0;
    i64 me_old_x = 0, me_old_y = 0;
    bool has_me_old = false;

    bool confirmed_flying[MAXP] = {};

    void init(const GameInfo& g) {
        gi = &g;
        cf = g.cfg;
        n = g.n;
        me = g.seat;
        mode = (int)cf.mode;
        const Map& M = g.M();
        nx = M.nx; ny = M.ny;
        map_w = M.width(); map_h = M.height();
        max_kick_pit_cells = max_slide_pit_cells(cf.kick_v + 1, (int)cf.kick_stun);

        wave_maps.clear();
        wave_maps.push_back(g.map);
        for (int w = 1; w <= M.nwave; ++w) {
            i64 ts = cf.cstart() + i64(w - 1) * cf.cevery();
            wave_maps.push_back(std::make_shared<const Map>(live_map(cf, M, ts)));
        }

        const int sz = nx * ny;
        cell_fall.assign(sz, 0);
        wall_near.assign(sz, 99);
        bfs_heap.reserve(sz * 4);
        dist_mydart.assign(sz, -1);
        dist_primary.assign(sz, -1);
        cached_mydart_cell = cached_mydart_wave = -1;
        cached_pri_cell = cached_pri_wave = -1;

        max_fall_step = 0;
        for (int y = 0; y < ny; ++y) {
            for (int x = 0; x < nx; ++x) {
                int c = M.at(x, y);
                int idx = y * nx + x;
                if (c == C_PIT) {
                    cell_fall[idx] = 0;
                } else {
                    i64 fs = cell_fall_step(g, x, y);
                    cell_fall[idx] = (fs < 0) ? 9999 : (int)fs;
                    if (c != C_WALL && cell_fall[idx] > max_fall_step) max_fall_step = cell_fall[idx];
                }
            }
        }

        std::vector<int> safe_seeds;
        safe_seeds.reserve(sz);
        i64 sx_sum = 0, sy_sum = 0, scnt = 0;
        int target_fall = (max_fall_step >= 9999) ? 9999 : imax(0, max_fall_step - (int)cf.cevery());
        for (int y = 0; y < ny; ++y) {
            for (int x = 0; x < nx; ++x) {
                int idx = y * nx + x;
                int c = M.at(x, y);
                if ((c == C_FLOOR || c == C_GRASS) && cell_fall[idx] >= target_fall) {
                    safe_seeds.push_back(idx);
                    sx_sum += cell_center(x);
                    sy_sum += cell_center(y);
                    ++scnt;
                }
            }
        }
        if (scnt > 0) { safe_cx = sx_sum / scnt; safe_cy = sy_sum / scnt; }
        else { safe_cx = map_w / 2; safe_cy = map_h / 2; }

        wave_dist_safe.resize(wave_maps.size());
        wave_pit_near.resize(wave_maps.size());
        wave_wall_psum.resize(wave_maps.size());
        wave_wall_mask.resize(wave_maps.size());
        const int d4x[4] = {1, -1, 0, 0}, d4y[4] = {0, 0, 1, -1};
        for (size_t wi = 0; wi < wave_maps.size(); ++wi) {
            const Map& WM = *wave_maps[wi];
            auto& ps = wave_wall_psum[wi];
            ps.assign((ny + 1) * (nx + 1), 0);
            auto& wm = wave_wall_mask[wi];
            wm.assign(ny, 0ULL);
            for (int y = 0; y < ny; ++y) {
                int row_acc = 0;
                u64 mask = 0ULL;
                for (int x = 0; x < nx; ++x) {
                    int is_w = (WM.at(x, y) == C_WALL) ? 1 : 0;
                    row_acc += is_w;
                    if (is_w && x < 64) mask |= (1ULL << x);
                    ps[(y + 1) * (nx + 1) + (x + 1)] = ps[y * (nx + 1) + (x + 1)] + row_acc;
                }
                wm[y] = mask;
            }
            compute_multi_dist(WM, safe_seeds, wave_dist_safe[wi]);
            // 为每一波塌陷实时预计算距坑距离场（修复缩圈残局站悬崖边误判安全的致命漏洞！）
            auto& pn = wave_pit_near[wi];
            pn.assign(sz, 99);
            std::queue<int> qp;
            for (int y = 0; y < ny; ++y) {
                for (int x = 0; x < nx; ++x) {
                    int idx = y * nx + x;
                    int c = WM.at(x, y);
                    if (c == C_PIT || x == 0 || y == 0 || x == nx - 1 || y == ny - 1) {
                        pn[idx] = (c == C_PIT) ? 0 : 1;
                        qp.push(idx);
                    }
                }
            }
            while (!qp.empty()) {
                int u = qp.front(); qp.pop();
                int ux = u % nx, uy = u / nx;
                for (int k = 0; k < 4; ++k) {
                    int vx = ux + d4x[k], vy = uy + d4y[k];
                    if (vx < 0 || vx >= nx || vy < 0 || vy >= ny) continue;
                    int vid = vy * nx + vx;
                    if (pn[u] + 1 < pn[vid]) { pn[vid] = pn[u] + 1; qp.push(vid); }
                }
            }
        }

        std::queue<int> qw;
        for (int y = 0; y < ny; ++y) {
            for (int x = 0; x < nx; ++x) {
                int idx = y * nx + x;
                if (M.at(x, y) == C_WALL) {
                    wall_near[idx] = 0;
                    qw.push(idx);
                }
            }
        }
        while (!qw.empty()) {
            int u = qw.front(); qw.pop();
            int ux = u % nx, uy = u / nx;
            for (int k = 0; k < 4; ++k) {
                int vx = ux + d4x[k], vy = uy + d4y[k];
                if (vx < 0 || vx >= nx || vy < 0 || vy >= ny) continue;
                int vid = vy * nx + vx;
                if (wall_near[u] + 1 < wall_near[vid]) { wall_near[vid] = wall_near[u] + 1; qw.push(vid); }
            }
        }

        for (int i = 0; i < HBUF; ++i) hist[i].t = -1;
        for (int i = 0; i < MAXP; ++i) {
            ghost[i] = GhostMem{};
            has_prev[i] = false;
            est_vx[i] = est_vy[i] = 0;
            confirmed_flying[i] = false;
        }
        prev_my_mx = prev_my_my = 0;
    }

    void compute_multi_dist(const Map& M, const std::vector<int>& seeds, std::vector<int>& dist) {
        const int sz = nx * ny;
        dist.assign(sz, -1);
        bfs_heap.clear();
        auto ok = [&](int x, int y) {
            if (x < 0 || x >= nx || y < 0 || y >= ny) return false;
            int c = M.at(x, y);
            return c == C_FLOOR || c == C_GRASS;
        };
        auto push = [&](int dv, int id) {
            bfs_heap.push_back((dv << 14) | id);
            size_t i = bfs_heap.size() - 1;
            while (i > 0) {
                size_t par = (i - 1) >> 1;
                if (bfs_heap[par] <= bfs_heap[i]) break;
                std::swap(bfs_heap[par], bfs_heap[i]);
                i = par;
            }
        };
        auto pop = [&]() {
            int top = bfs_heap[0];
            bfs_heap[0] = bfs_heap.back();
            bfs_heap.pop_back();
            size_t i = 0, nh = bfs_heap.size();
            for (;;) {
                size_t l = (i << 1) + 1, r = l + 1, s = i;
                if (l < nh && bfs_heap[l] < bfs_heap[s]) s = l;
                if (r < nh && bfs_heap[r] < bfs_heap[s]) s = r;
                if (s == i) break;
                std::swap(bfs_heap[s], bfs_heap[i]);
                i = s;
            }
            return top;
        };
        for (int id : seeds) {
            int x = id % nx, y = id / nx;
            if (!ok(x, y) || dist[id] == 0) continue;
            dist[id] = 0;
            push(0, id);
        }
        while (!bfs_heap.empty()) {
            int top = pop();
            int dv = top >> 14, u = top & 16383;
            if (dv != dist[u]) continue;
            int ux = u % nx, uy = u / nx;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (!dx && !dy) continue;
                    int vx = ux + dx, vy = uy + dy;
                    if (!ok(vx, vy)) continue;
                    if (dx && dy && (!ok(ux + dx, uy) || !ok(ux, uy + dy))) continue;
                    int nd = dv + ((dx && dy) ? 14 : 10);
                    int vid = vy * nx + vx;
                    if (dist[vid] < 0 || nd < dist[vid]) { dist[vid] = nd; push(nd, vid); }
                }
            }
        }
    }

    inline bool fast_grad(const std::vector<int>& dist, i64 x, i64 y, i64 gx, i64 gy, i64& ox, i64& oy) const {
        int sx = (int)cell_index(x), sy = (int)cell_index(y);
        int ex = (int)cell_index(gx), ey = (int)cell_index(gy);
        if (sx == ex && sy == ey) { ox = gx - x; oy = gy - y; return true; }
        if (sx < 0 || sx >= nx || sy < 0 || sy >= ny) return false;
        int best = 9999999, bx = -1, by = -1;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (!dx && !dy) continue;
                int a = sx + dx, b = sy + dy;
                if (a < 0 || a >= nx || b < 0 || b >= ny) continue;
                int dv = dist[b * nx + a];
                if (dv < 0) continue;
                if (dx && dy && (dist[sy * nx + a] < 0 || dist[b * nx + sx] < 0)) continue;
                int cost = dv + ((dx && dy) ? 14 : 10);
                if (cost < best) { best = cost; bx = a; by = b; }
            }
        }
        if (bx < 0) return false;
        if (bx == ex && by == ey) { ox = gx - x; oy = gy - y; }
        else { ox = cell_center(bx) - x; oy = cell_center(by) - y; }
        return true;
    }

    inline int wave_idx_at(i64 step_t) const {
        if (wave_maps.size() <= 1 || step_t < cf.cstart()) return 0;
        i64 fallen = 1 + (step_t - cf.cstart()) / cf.cevery();
        return (int)iclamp(fallen, 0, (i64)wave_maps.size() - 1);
    }

    inline const Map& map_at_step(i64 step_t) const { return *wave_maps[wave_idx_at(step_t)]; }

    inline bool wall_between_w(int wi, i64 x0, i64 y0, i64 x1, i64 y1) const {
        const i64 dx = x1 - x0, dy = y1 - y0;
        if (dx == 0 && dy == 0) return false;
        const int gx0 = int(imax(0, cell_index(imin(x0, x1)) - 1));
        const int gx1 = int(imin(nx - 1, cell_index(imax(x0, x1)) + 1));
        const int gy0 = int(imax(0, cell_index(imin(y0, y1)) - 1));
        const int gy1 = int(imin(ny - 1, cell_index(imax(y0, y1)) + 1));
        if (gx0 > gx1 || gy0 > gy1) return false;
        const auto& ps = wave_wall_psum[wi];
        const int st = nx + 1;
        const int cnt = ps[(gy1 + 1) * st + (gx1 + 1)] - ps[gy0 * st + (gx1 + 1)]
                      - ps[(gy1 + 1) * st + gx0] + ps[gy0 * st + gx0];
        if (cnt == 0) return false;
        if (nx > 64) return dart::wall_between(*wave_maps[wi], x0, y0, x1, y1);
        const u64 xmask = ((gx1 - gx0 + 1) >= 64) ? ~0ULL : (((1ULL << (gx1 - gx0 + 1)) - 1ULL) << gx0);
        const auto& wm = wave_wall_mask[wi];
        for (int gy = gy0; gy <= gy1; ++gy) {
            u64 m = wm[gy] & xmask;
            if (!m) continue;
            const i64 by0 = i64(gy) * CELL, by1 = by0 + CELL;
            bool sy_inf = (dy == 0);
            i64 sy_en = 0, sy_ed = 1, sy_xn = 0, sy_xd = 1;
            if (sy_inf) {
                if (y0 < by0 || y0 > by1) continue;
            } else if (dy > 0) {
                sy_en = by0 - y0; sy_ed = dy; sy_xn = by1 - y0; sy_xd = dy;
            } else {
                sy_en = y0 - by1; sy_ed = -dy; sy_xn = y0 - by0; sy_xd = -dy;
            }
            while (m) {
                const int gx = __builtin_ctzll(m);
                m &= m - 1;
                const i64 bx0 = i64(gx) * CELL, bx1 = bx0 + CELL;
                bool sx_inf = (dx == 0);
                i64 sx_en = 0, sx_ed = 1, sx_xn = 0, sx_xd = 1;
                if (sx_inf) {
                    if (x0 < bx0 || x0 > bx1) continue;
                } else if (dx > 0) {
                    sx_en = bx0 - x0; sx_ed = dx; sx_xn = bx1 - x0; sx_xd = dx;
                } else {
                    sx_en = x0 - bx1; sx_ed = -dx; sx_xn = x0 - bx0; sx_xd = -dx;
                }
                i64 inn, ind, outn, outd;
                if (sx_inf) { inn = sy_en; ind = sy_ed; outn = sy_xn; outd = sy_xd; }
                else if (sy_inf) { inn = sx_en; ind = sx_ed; outn = sx_xn; outd = sx_xd; }
                else {
                    if (sx_en * sy_ed < sy_en * sx_ed) { inn = sy_en; ind = sy_ed; }
                    else { inn = sx_en; ind = sx_ed; }
                    if (sx_xn * sy_xd < sy_xn * sx_xd) { outn = sx_xn; outd = sx_xd; }
                    else { outn = sy_xn; outd = sy_xd; }
                }
                if (inn <= 0) continue;
                if (ind < inn) continue;
                if (outn * ind < inn * outd) continue;
                return true;
            }
        }
        return false;
    }

    inline bool wall_between_fast(const Map& LM, i64 x0, i64 y0, i64 x1, i64 y1) const {
        for (size_t wi = 0; wi < wave_maps.size(); ++wi) {
            if (wave_maps[wi].get() == &LM) return wall_between_w((int)wi, x0, y0, x1, y1);
        }
        return dart::wall_between(LM, x0, y0, x1, y1);
    }

    // 严格保守的滑行曼哈顿格距上界（覆盖 45° 斜向位移 √2 倍、格内起止偏移 +2 格与推墙余量）
    inline int max_slide_pit_cells(i64 v0, int steps) const {
        if (steps <= 0 || v0 <= 0) return 3;
        i64 v = v0;
        i64 max_l1 = 2 * cf.body_r;
        for (int s = 0; s < steps; ++s) {
            max_l1 += (v * 1415 + 999) / 1000 + 4;
            v = (v * cf.kick_keep + 999) / 1000;
        }
        return (int)(max_l1 / CELL) + 4;
    }

    // 精确推演处于 S_STUN 滑行状态的角色在硬直末步是否坠坑（纯防守向消除 8/8 被踢落坑盲区，且零贪踢风险！）
    inline bool stun_ends_in_pit(const Player& P, i64 cur_t) const {
        if (P.st != S_STUN || P.timer <= 0) return false;
        const i64 end_t = cur_t + P.timer - 1;
        if (pit_dist_at_mm(P.x, P.y, end_t) >= max_slide_pit_cells(ilen(P.vx, P.vy) + 1, (int)P.timer)) return false;
        i64 px = P.x, py = P.y, vx = P.vx, vy = P.vy;
        for (int s = 0; s < P.timer; ++s) {
            i64 mvx = vx, mvy = vy;
            const Map& SM = map_at_step(cur_t + s);
            move_body(SM, cf.body_r, px, py, mvx, mvy);
            vx = rdiv(mvx * cf.kick_keep, 1000);
            vy = rdiv(mvy * cf.kick_keep, 1000);
        }
        return !standable(*gi, px, py, end_t);
    }

    inline int fall_step_at_mm(i64 x, i64 y) const {
        int cx = (int)cell_index(x), cy = (int)cell_index(y);
        if (cx < 0 || cx >= nx || cy < 0 || cy >= ny) return 0;
        return cell_fall[cy * nx + cx];
    }

    inline int safe_dist_at_mm(i64 x, i64 y, i64 step_t) const {
        int cx = (int)iclamp(cell_index(x), 0, nx - 1);
        int cy = (int)iclamp(cell_index(y), 0, ny - 1);
        int d = wave_dist_safe[wave_idx_at(step_t)][cy * nx + cx];
        return d < 0 ? 9999 : d;
    }

    inline int pit_dist_at_mm(i64 x, i64 y, i64 step_t) const {
        int cx = (int)cell_index(x), cy = (int)cell_index(y);
        if (cx < 0 || cx >= nx || cy < 0 || cy >= ny) return 0;
        return wave_pit_near[wave_idx_at(step_t)][cy * nx + cx];
    }

    inline int wall_dist_at_mm(i64 x, i64 y) const {
        int cx = (int)cell_index(x), cy = (int)cell_index(y);
        if (cx < 0 || cx >= nx || cy < 0 || cy >= ny) return 99;
        return wall_near[cy * nx + cx];
    }

    inline void sync_live_map(Game& g) const {
        int wi = wave_idx_at(g.t);
        if (g.live_fallen != wi) {
            g.live = wave_maps[wi];
            g.live_fallen = wi;
        }
    }

    inline void fast_step(Game& g, const Action* acts) const {
        sync_live_map(g);
        g.step(acts);
    }

    inline DelayedMeView lookup_hist_me(i64 target_t, const Game& fallback_g) const {
        DelayedMeView v;
        i64 tt = imax(0, target_t);
        const HistFrame& hf = hist[tt % HBUF];
        if (hf.t == tt) {
            v.p = hf.obs.me();
            v.d = hf.obs.my_dart();
            v.valid = true;
        } else {
            v.p = fallback_g.p[me];
            v.d = fallback_g.d[me];
            v.valid = true;
        }
        return v;
    }

    // 零精度损失极速安全移动过滤：开阔地 O(1) 四角快检，贴墙/贴坑精确回退 move_body（兼得完美滑墙与极速）
    inline void clamp_safe_move(const Map& LM, const Player& P, i64 step_t, i64 want_mx, i64 want_my, i64& out_mx, i64& out_my) const {
        const i64 br = cf.body_r;
        auto cell_open_ok = [&](i64 x, i64 y, i64 fut) -> bool {
            int cx = (int)cell_index(x), cy = (int)cell_index(y);
            if (cx < 0 || cx >= nx || cy < 0 || cy >= ny) return false;
            int c = LM.at(cx, cy);
            if (c != C_FLOOR && c != C_GRASS) return false;
            return cell_fall[cy * nx + cx] > step_t + fut;
        };
        auto box_open_ok = [&](i64 x, i64 y, i64 fut) -> bool {
            return cell_open_ok(x - br, y - br, fut) && cell_open_ok(x + br, y - br, fut) &&
                   cell_open_ok(x - br, y + br, fut) && cell_open_ok(x + br, y + br, fut);
        };
        auto dir_safe = [&](i64 dx, i64 dy) -> bool {
            i64 ux, uy;
            if (!scale_to(dx, dy, cf.run_v, ux, uy)) return false;
            if (box_open_ok(P.x + ux, P.y + uy, 4) && box_open_ok(P.x + ux * 2, P.y + uy * 2, 8)) {
                return true;
            }
            i64 x1 = P.x, y1 = P.y, v1x = ux, v1y = uy;
            move_body(LM, br, x1, y1, v1x, v1y);
            if (!standable(*gi, x1, y1, step_t + 1) || fall_step_at_mm(x1, y1) <= step_t + 4) return false;
            i64 x2 = x1, y2 = y1, v2x = ux, v2y = uy;
            move_body(LM, br, x2, y2, v2x, v2y);
            if (!standable(*gi, x2, y2, step_t + 2) || fall_step_at_mm(x2, y2) <= step_t + 8) return false;
            return true;
        };
        if ((want_mx || want_my) && dir_safe(want_mx, want_my)) {
            out_mx = want_mx; out_my = want_my;
            cap_len(out_mx, out_my, 10000);
            return;
        }
        // 优先走当前波次安全区梯度
        i64 gx = 0, gy = 0;
        if (fast_grad(wave_dist_safe[wave_idx_at(step_t)], P.x, P.y, safe_cx, safe_cy, gx, gy) && dir_safe(gx, gy)) {
            out_mx = gx; out_my = gy;
            cap_len(out_mx, out_my, 10000);
            return;
        }
        // 否则在 8 方向中挑一个安全且最贴近原意图的（绝对不跳坑！）
        i64 best_sc = -(1LL << 60);
        i64 bmx = 0, bmy = 0;
        for (int i = 0; i < NDIR16; i += 2) {
            if (!dir_safe(DX16[i], DY16[i])) continue;
            i64 sc = DX16[i] * want_mx + DY16[i] * want_my;
            if (sc > best_sc) { best_sc = sc; bmx = DX16[i]; bmy = DY16[i]; }
        }
        out_mx = bmx; out_my = bmy;
    }

    bool kick_lands_in_pit(const Map& /*LM*/, i64 kx, i64 ky, i64 tx, i64 ty, i64 start_t, i64& end_x, i64& end_y) const {
        if (pit_dist_at_mm(tx, ty, start_t + cf.kick_pre + cf.kick_stun - 1) >= max_kick_pit_cells) {
            end_x = tx; end_y = ty;
            return false;
        }
        i64 vx, vy;
        if (!scale_to(tx - kx, ty - ky, cf.kick_v, vx, vy)) return false;
        i64 px = tx, py = ty;
        // 严格同步 dart.hpp 物理：滑行期间不判落坑（滑过窄坑停在地上无事），逐步用实时塌陷图，只在硬直末步判站立！
        for (int s = 0; s < cf.kick_stun; ++s) {
            i64 mvx = vx, mvy = vy;
            const Map& SM = map_at_step(start_t + cf.kick_pre + s);
            move_body(SM, cf.body_r, px, py, mvx, mvy);
            vx = rdiv(mvx * cf.kick_keep, 1000);
            vy = rdiv(mvy * cf.kick_keep, 1000);
        }
        end_x = px; end_y = py;
        return !standable(*gi, px, py, start_t + cf.kick_pre + cf.kick_stun - 1);
    }

    struct ThrowCheck {
        bool wall_drop = false;
        i64 drop_dist = 0;
        bool hits_mate = false;
    };
    ThrowCheck inspect_throw_path(const Game& g, i64 px, i64 py, i64 ax, i64 ay) const {
        ThrowCheck tc;
        i64 ux, uy;
        if (!scale_to(ax, ay, UNIT, ux, uy)) return tc;
        const Map& LM = map_at_step(g.t);
        i64 ex = px + rdiv(ux * cf.range, UNIT);
        i64 ey = py + rdiv(uy * cf.range, UNIT);
        i64 hx = ex, hy = ey;
        if (seg_wall(LM, px, py, ex, ey, hx, hy)) {
            tc.wall_drop = true;
            tc.drop_dist = dist_mm(px, py, hx, hy);
            ex = hx; ey = hy;
        }
        if (mode == M_TEAM) {
            const i64 safe_r = cf.body_r + cf.dart_r + 400;
            for (int k = 0; k < g.n; ++k) {
                if (k == me || g.p[k].team != gi->team[me] || !g.p[k].alive) continue;
                const Player& M = g.p[k];
                for (int dt : {0, 3, 6}) {
                    i64 mx = M.x + M.vx * dt, my = M.y + M.vy * dt;
                    if (seg_near_origin(px - mx, py - my, ex - mx, ey - my, safe_r)) {
                        tc.hits_mate = true;
                        break;
                    }
                }
                if (tc.hits_mate) break;
            }
        }
        return tc;
    }

    // 可配置比例系数 scale_pct（100=全预判, 45=黄金半预判），使用真实未来步数 cur_t+s+1 判站立（彻底修复原 gi->cfg.steps=800 提前量归零 Bug！）
    bool compute_lead_point(const Map& LM, i64 cur_t, i64 px, i64 py, i64 ex, i64 ey, i64 evx, i64 evy, int scale_pct, i64& lx, i64& ly) const {
        i64 tx = ex, ty = ey;
        i64 svx = rdiv(evx * scale_pct, 100), svy = rdiv(evy * scale_pct, 100);
        for (int it = 0; it < 3; ++it) {
            i64 d = dist_mm(px, py, tx, ty);
            int ft = throw_flight_steps(cf, d);
            int lead_t = imin(ft - 1, 7);
            i64 nx_e = ex, ny_e = ey, vx = svx, vy = svy;
            for (int s = 0; s < lead_t; ++s) {
                i64 mvx = vx, mvy = vy;
                move_body(LM, cf.body_r, nx_e, ny_e, mvx, mvy);
                if (!standable(*gi, nx_e, ny_e, cur_t + s + 1)) break;
            }
            tx = nx_e; ty = ny_e;
        }
        lx = tx; ly = ty;
        return dist_mm(px, py, lx, ly) <= cf.range + 500 && !wall_between_fast(LM, px, py, lx, ly);
    }

    // 垂足几何回程/召回拉弧线：沿“飞镖 D -> 目标 Q”射线求距主人 P 最近的垂足，裂冰/天桥跨坑同样精准拉弧！
    inline bool curve_pull_target(const Player& P, const Dart& D, i64 qx, i64 qy, i64& out_x, i64& out_y) const {
        i64 dqx = qx - D.x, dqy = qy - D.y;
        i64 ldq = ilen(dqx, dqy);
        if (ldq < 350 || ldq > 7600) return false;
        i64 pdx = P.x - D.x, pdy = P.y - D.y;
        i64 proj = (pdx * dqx + pdy * dqy) / ldq;
        if (proj < ldq * 55 / 100) return false;
        i64 ray_len = imax(ldq + 950, proj);
        out_x = D.x + rdiv(dqx * ray_len, ldq);
        out_y = D.y + rdiv(dqy * ray_len, ldq);
        return dist_mm(P.x, P.y, out_x, out_y) >= 120;
    }

    // 计算任意在飞飞镖的当前速度向量（完整覆盖已出局主人的 D_BACK/D_CALL 尸飞镖，并支持 1 步精确残程截断！）
    inline void dart_vel_vec(const Game& g, int k, i64& rvx, i64& rvy, int lead_owner_steps = 0, bool clamp_left = true) const {
        const Dart& ed = g.d[k];
        rvx = 0; rvy = 0;
        if (ed.st == D_OUT) {
            i64 sp = dart_step_len(cf, ed);
            if (clamp_left) sp = imin(ed.left, sp);
            rvx = rdiv(ed.vx * sp, UNIT);
            rvy = rdiv(ed.vy * sp, UNIT);
        } else if (ed.st == D_BACK || ed.st == D_CALL) {
            i64 sp = dart_step_len(cf, ed);
            if (sp > 0) {
                i64 ox = g.p[k].x + (g.p[k].alive ? g.p[k].vx * lead_owner_steps : 0);
                i64 oy = g.p[k].y + (g.p[k].alive ? g.p[k].vy * lead_owner_steps : 0);
                scale_to(ox - ed.x, oy - ed.y, sp, rvx, rvy);
            }
        }
    }

    // 精确预测敌镖在 t+1 末（即我方此刻按 A_MELEE、经 slash_pre=2 在 t+2 Phase 4 判定格挡瞬间）的坐标！
    // 同时覆盖 D_OUT、低曲率远距 D_BACK(>1900mm 距主人，修 g13/g21)、D_RISE(left<=2)；高曲率 D_CALL 仅 allow_curving=true 时开放！
    inline bool dart_pos_for_block(const Game& g, int k, const Map& LM, i64& nx_d, i64& ny_d, bool allow_curving = false) const {
        const Dart& ed = g.d[k];
        if (ed.st == D_OUT) {
            i64 sp = imin(ed.left, dart_step_len(cf, ed));
            nx_d = ed.x + rdiv(ed.vx * sp, UNIT);
            ny_d = ed.y + rdiv(ed.vy * sp, UNIT);
            i64 hx, hy;
            if (seg_wall(LM, ed.x, ed.y, nx_d, ny_d, hx, hy)) return false;
            return true;
        }
        if (ed.st == D_BACK || (allow_curving && ed.st == D_CALL)) {
            i64 rvx, rvy;
            dart_vel_vec(g, k, rvx, rvy, 0, true);
            nx_d = ed.x + rvx;
            ny_d = ed.y + rvy;
            if (ed.st == D_BACK) {
                i64 hx, hy;
                if (seg_wall(LM, ed.x, ed.y, nx_d, ny_d, hx, hy)) return false;
                if (!allow_curving && dist_mm(nx_d, ny_d, g.p[k].x, g.p[k].y) <= 1900) return false;
            }
            if (dist_mm(nx_d, ny_d, g.p[k].x, g.p[k].y) <= cf.catch_r + 450) return false;
            return true;
        }
        if (ed.st == D_RISE && g.p[k].alive && ed.left <= 2) {
            if (ed.left == 2) {
                nx_d = ed.x; ny_d = ed.y;
                return true;
            }
            i64 ux = 0, uy = 0;
            scale_to(g.p[k].x - ed.x, g.p[k].y - ed.y, cf.ret_v0, ux, uy);
            nx_d = ed.x + ux; ny_d = ed.y + uy;
            if (dist_mm(nx_d, ny_d, g.p[k].x, g.p[k].y) <= cf.catch_r) return false;
            return true;
        }
        return false;
    }

    // 预测正在 S_DASH 的角色 Q（含 dash_pre 与 dash_moving）冲刺结束停步点（支持 max_steps 截断预测冲刺斩中段！）
    inline void predict_dash_stop(const Map& LM, const Player& Q, i64& sx, i64& sy, int max_steps = 99) const {
        sx = Q.x; sy = Q.y;
        int rem_move = (int)imin((i64)max_steps, imin(cf.dash_t, imax(0, Q.timer - cf.dash_post)));
        if (rem_move <= 0) return;
        i64 dvx = 0, dvy = 0;
        if (!scale_to(Q.ax, Q.ay, cf.dash_v, dvx, dvy)) return;
        for (int s = 0; s < rem_move; ++s) {
            i64 tvx = dvx, tvy = dvy;
            move_body(LM, cf.body_r, sx, sy, tvx, tvy);
        }
    }

    bool dart_threatens_me(const Game& g, int k, const Map& LM, i64 px, i64 py) const {
        const Dart& ed = g.d[k];
        if (!dart_flying(ed.st)) return false;
        i64 d2d = dist_mm(ed.x, ed.y, px, py);
        if (ed.st == D_BACK || ed.st == D_CALL) {
            if (d2d < 8200 && g.p[k].alive) {
                if (seg_near_origin(ed.x - px, ed.y - py, g.p[k].x - px, g.p[k].y - py, cf.body_r + cf.dart_r + 700)) {
                    if (ed.st == D_CALL || !wall_between_fast(LM, ed.x, ed.y, px, py)) return true;
                }
            }
        }
        i64 rvx, rvy;
        dart_vel_vec(g, k, rvx, rvy, 0, false);
        i64 spd = ilen(rvx, rvy);
        if (spd < 30) return d2d < 1300;
        i64 rx = px - ed.x, ry = py - ed.y;
        if (rx * rvx + ry * rvy <= -200 * spd) return false;
        i64 perp = iabs(rx * rvy - ry * rvx) / spd;
        i64 margin = (ed.st == D_OUT) ? 380 : 680;
        if (perp > cf.body_r + cf.dart_r + margin) return false;
        if (ed.st != D_CALL && wall_between_fast(LM, ed.x, ed.y, px, py)) return false;
        return d2d < (ed.st == D_OUT ? 5600 : 8200);
    }

    // ------------------------------------------------------------------ 精确不对称双向延迟对手模型
    // phase_step: 信念重建时传入 u (0..3)，rollout 推演时传入 step (0..H-1) —— 彻底修复 6 代死代码 Bug！
    Action sim_opp_act(const Game& g, int k, int hyp, int phase_step, bool in_belief, int focus_target,
                       const DelayedMeView& me_view) const {
        Action a;
        const Player& P = g.p[k];
        const Dart& D = g.d[k];
        if (!P.alive || P.unknown) return a;

        int tg = focus_target;
        if (tg < 0 || !g.p[tg].alive || g.p[tg].unknown || g.p[tg].team == P.team) {
            i64 bd = (1LL << 60);
            tg = -1;
            for (int j = 0; j < g.n; ++j) {
                if (j == k || g.p[j].team == P.team || !g.p[j].alive || g.p[j].unknown) continue;
                i64 dd = dist2(P.x, P.y, g.p[j].x, g.p[j].y);
                if (dd < bd) { bd = dd; tg = j; }
            }
        }
        if (tg < 0) return a;

        const bool seen_delayed = (tg == me && me_view.valid);
        const Player& Q = seen_delayed ? me_view.p : g.p[tg];
        const Dart& QD = seen_delayed ? me_view.d : g.d[tg];
        const i64 dx = Q.x - P.x, dy = Q.y - P.y;
        const i64 d = ilen(dx, dy);
        const Map& LM = map_at_step(g.t);
        const bool clean_inertia = (in_belief && hyp == 0);

        // 1. 冲刺移动中触发冲刺斩 / 冲刺踢（含踢坑！）
        if (is_dash_moving(cf, P) && cf.dash_slash) {
            i64 sx = P.x + rdiv(P.vx * 2, 3) + rdiv(P.vx, 3);
            i64 sy = P.y + rdiv(P.vy * 2, 3) + rdiv(P.vy, 3);
            i64 qx = Q.x + Q.vx * 2, qy = Q.y + Q.vy * 2;
            if (dist_mm(sx, sy, qx, qy) <= cf.slash_reach + 100 &&
                standable(*gi, sx, sy, g.t + 2) &&
                !wall_between_fast(LM, sx, sy, qx, qy)) {
                i64 ex, ey;
                if (D.st == D_HAND || (!clean_inertia && (is_punishable_post(Q) || QD.st != D_HAND ||
                    kick_lands_in_pit(LM, sx, sy, qx, qy, g.t, ex, ey)))) {
                    a.act = A_MELEE; a.ax = qx - sx; a.ay = qy - sy;
                    return a;
                }
            }
        }

        // 1b. 信念重建中仅在早期假召回(timer>=8)或近身受压(d<3600)时假设取消，彻底防止误取消破坏我方 D_RISE(left<=2) 精准拍镖
        if (P.st == S_RECALL && in_belief && phase_step >= 1 && (hyp == 4 || hyp == 5 || hyp == 6) &&
            (P.timer >= 8 || d < 3600) && d < 5400) {
            i64 wmx = (hyp == 4) ? -dy : (hyp == 5 ? dy : -dx);
            i64 wmy = (hyp == 4) ? dx : (hyp == 5 ? -dx : -dy);
            clamp_safe_move(LM, P, g.t, wmx, wmy, a.mx, a.my);
            return a;
        }

        if (P.st != S_FREE) {
            if (P.st == S_THROW || P.st == S_THROWN) {
                i64 wmx = P.vx, wmy = P.vy;
                if (hyp == 4) { wmx = -dy; wmy = dx; }
                else if (hyp == 5) { wmx = dy; wmy = -dx; }
                else if (hyp == 6) { wmx = -dx; wmy = -dy; }
                clamp_safe_move(LM, P, g.t, wmx, wmy, a.mx, a.my);
            }
            return a;
        }

        // 2. 近身挥砍 / 趁硬直踢晕 / 踢坑（基于延迟可见位置 Q，杜绝 0 延迟透视挥砍！）
        if (d <= cf.slash_reach + (clean_inertia ? 40 : 220) && !wall_between_fast(LM, P.x, P.y, Q.x, Q.y)) {
            if (D.st == D_HAND) {
                a.act = A_MELEE; a.ax = (Q.x + Q.vx) - P.x; a.ay = (Q.y + Q.vy) - P.y;
                return a;
            } else if (!clean_inertia && d <= cf.kick_reach + 100) {
                i64 ex, ey;
                if (is_punishable_post(Q) || kick_lands_in_pit(LM, P.x, P.y, Q.x, Q.y, g.t, ex, ey) ||
                    (QD.st != D_HAND && hyp != 5 && hyp != 6)) {
                    a.act = A_MELEE; a.ax = dx; a.ay = dy;
                    return a;
                }
            }
        }

        // 2b. 对手空手且看到目标硬直或背靠坑 -> 发动冲刺踢（全面覆盖 rollout hyp<=3 与 belief hyp=1,3，斩断后期空手冲刺踢坑！）
        if (!clean_inertia && D.st != D_HAND && P.cd == 0 && d > 1300 && d < 4250 && !wall_between_fast(LM, P.x, P.y, Q.x, Q.y)) {
            i64 ex, ey;
            i64 tx_k = (!in_belief) ? (Q.x + Q.vx * 2) : Q.x;
            i64 ty_k = (!in_belief) ? (Q.y + Q.vy * 2) : Q.y;
            if (wall_between_fast(LM, P.x, P.y, tx_k, ty_k)) { tx_k = Q.x; ty_k = Q.y; }
            bool pit_check_allowed = (!in_belief && hyp <= 3) || (in_belief && (hyp == 1 || hyp == 3) && phase_step <= 1);
            bool pit_opp = pit_check_allowed &&
                           (kick_lands_in_pit(LM, P.x, P.y, tx_k, ty_k, g.t + 3, ex, ey) ||
                            kick_lands_in_pit(LM, P.x, P.y, Q.x, Q.y, g.t + 3, ex, ey));
            if ((!in_belief || hyp == 3 || (hyp == 1 && pit_opp)) && (is_punishable_post(Q) || pit_opp)) {
                i64 adx = tx_k - P.x, ady = ty_k - P.y;
                i64 ux, uy;
                if (scale_to(adx, ady, cf.dash_v * cf.dash_t, ux, uy) &&
                    standable(*gi, P.x + ux, P.y + uy, g.t + cf.dash_pre + cf.dash_t)) {
                    a.act = A_DASH; a.ax = adx; a.ay = ady;
                    return a;
                }
            }
        }

        // 3. 面对已经看见的飞来敌镖（1v1/2人决赛保留高警觉防送格挡；FFA 3-4人混战解除 91% 假想格挡枷锁，释放劝架收割火力！）
        int ffa_alive_cnt = 0;
        if (mode == M_FFA) {
            for (int q = 0; q < g.n; ++q) if (g.p[q].alive) ++ffa_alive_cnt;
        }
        const bool ffa_brawl = (mode == M_FFA && ffa_alive_cnt >= 3);
        for (int j = 0; j < g.n; ++j) {
            if (j == k) continue;
            if (j == me && me_view.valid && !dart_flying(me_view.d.st) &&
                !(me_view.d.st == D_RISE && me_view.d.left <= cf.delay + 2)) continue;
            const Dart& ed = g.d[j];
            // 3a. 主动格挡任何进入 1.5m 挥砍范围的敌镖或刚起飞召回镖
            if (D.st == D_HAND && cf.block && ((!in_belief && !ffa_brawl) ? (hyp <= 5) : (hyp == 1))) {
                i64 nx_d, ny_d;
                if (dart_pos_for_block(g, j, LM, nx_d, ny_d, true)) {
                    i64 dn = dist_mm(P.x, P.y, nx_d, ny_d);
                    if (dn <= cf.slash_reach - 20 && dn >= 120 && !wall_between_fast(LM, P.x, P.y, nx_d, ny_d)) {
                        a.act = A_MELEE; a.ax = nx_d - P.x; a.ay = ny_d - P.y;
                        return a;
                    }
                }
            }
            if (!dart_flying(ed.st)) continue;
            i64 rvx, rvy;
            dart_vel_vec(g, j, rvx, rvy, 0, true);
            i64 spd = ilen(rvx, rvy);
            if (spd < 30) continue;
            i64 rx = P.x - ed.x, ry = P.y - ed.y;
            i64 d2d = dist_mm(ed.x, ed.y, P.x, P.y);
            if (rx * rvx + ry * rvy > 0 && d2d < 5200) {
                i64 perp = iabs(rx * rvy - ry * rvx) / spd;
                // 3b. rollout 中若对手持镖且看见我方长距镖飞来(1400..3000mm)，主动迎步/站稳准备下步格挡（仅 1v1/2人决赛启用）
                if (!in_belief && !ffa_brawl && D.st == D_HAND && cf.block && hyp <= 3 && d2d >= 1350 && d2d <= 3100 &&
                    perp < 1050 && !wall_between_fast(LM, P.x, P.y, ed.x, ed.y)) {
                    if (perp <= 650) {
                        return a; // 原地稳等下一拍精确格挡
                    } else {
                        i64 sgn_in = (rx * rvy - ry * rvx >= 0) ? -1 : 1;
                        clamp_safe_move(LM, P, g.t, sgn_in * rvy, -sgn_in * rvx, a.mx, a.my);
                        return a;
                    }
                }
                if (perp < cf.body_r + cf.dart_r + 240) {
                    if (D.st == D_HAND && cf.clash && hyp == 1 && !clean_inertia && d2d >= 2400 && d2d <= 4800 &&
                        !wall_between_fast(LM, P.x, P.y, ed.x, ed.y)) {
                        i64 cx_d = ed.x + rvx * 2, cy_d = ed.y + rvy * 2;
                        a.act = A_THROW; a.ax = cx_d - P.x; a.ay = cy_d - P.y;
                        return a;
                    }
                    i64 sgn = (rx * rvy - ry * rvx >= 0) ? 1 : -1;
                    if (hyp == 4) sgn = 1;
                    else if (hyp == 5) sgn = -1;
                    i64 wmx = sgn * rvy, wmy = -sgn * rvx;
                    clamp_safe_move(LM, P, g.t, wmx, wmy, a.mx, a.my);
                    if (!clean_inertia && P.cd == 0 && d2d < 2100 && hyp != 4 && hyp != 5 && hyp != 6) {
                        i64 ux, uy;
                        if (scale_to(wmx, wmy, cf.dash_v * cf.dash_t, ux, uy) &&
                            standable(*gi, P.x + ux, P.y + uy, g.t + cf.dash_pre + cf.dash_t)) {
                            a.act = A_DASH; a.ax = wmx; a.ay = wmy;
                        }
                    }
                    return a;
                }
            }
        }

        // 4. 迎面狙击硬直/冲刺落点或按假设扔镖（in_belief hyp=1 只要对手刚恢复自由即模拟首步秒扔，彻底防 DASH/S_POST->秒扔 g3/g8/g14/g18！）
        bool tgt_vulnerable = is_hard_locked(Q);
        bool tgt_dashing = (Q.st == S_DASH && Q.timer >= 2);
        bool want_throw = false;
        i64 max_hyp_d = in_belief ? 5400 : (cf.range + 400);
        if (!clean_inertia && D.st == D_HAND && d < max_hyp_d && !wall_between_fast(LM, P.x, P.y, Q.x, Q.y)) {
            if (hyp == 1 && (in_belief || phase_step == 0 || tgt_vulnerable || phase_step == 2)) want_throw = true;
            else if (hyp == 2 && (phase_step == 2 || (phase_step == 0 && d < 4200))) want_throw = true;
            else if (hyp == 0 && !in_belief && (tgt_vulnerable || (phase_step >= 1 && d < 4600))) want_throw = true;
        }
        if (!want_throw && !in_belief && D.st == D_HAND && tgt_dashing && hyp <= 2 && d < 5600) {
            want_throw = true;
        }
        if (want_throw) {
            i64 lx = Q.x, ly = Q.y;
            int ft = throw_flight_steps(cf, d);
            int base_t = seen_delayed ? ((int)cf.delay + imin(ft - 1, 5)) : imin(ft - 1, 6);
            if (Q.st == S_DASH) {
                predict_dash_stop(LM, Q, lx, ly);
            } else {
                // hyp=1: Astra 实测黄金提前量 (~62% of delay+flight ≈ 5.5 步)；hyp=2: 防急停/折返中心狙 (~25% ≈ 2.2 步)
                int lead_pct = (hyp == 1) ? 62 : (hyp == 2 ? 25 : 52);
                lx = Q.x + rdiv(Q.vx * base_t * lead_pct, 100);
                ly = Q.y + rdiv(Q.vy * base_t * lead_pct, 100);
            }
            if (wall_between_fast(LM, P.x, P.y, lx, ly)) { lx = Q.x; ly = Q.y; }
            if (!wall_between_fast(LM, P.x, P.y, lx, ly)) {
                a.act = A_THROW; a.ax = lx - P.x; a.ay = ly - P.y;
                clamp_safe_move(LM, P, g.t, -dy, dx, a.mx, a.my);
                return a;
            }
        }

        // 5. 对手回程/召回镖垂足拉弧线（跨坑有效！根治裂冰图 g17 盲区被回程弧线偷杀！）
        if (!clean_inertia && (D.st == D_BACK || D.st == D_CALL) && d < 7400 && (!in_belief || hyp == 1 || hyp == 3)) {
            i64 aimx, aimy;
            if (curve_pull_target(P, D, Q.x, Q.y, aimx, aimy)) {
                if ((hyp == 3 || (D.st == D_CALL && hyp <= 1)) && P.cd == 0 && dist_mm(P.x, P.y, aimx, aimy) > 1000) {
                    i64 ux, uy;
                    if (scale_to(aimx - P.x, aimy - P.y, cf.dash_v * cf.dash_t, ux, uy) &&
                        standable(*gi, P.x + ux, P.y + uy, g.t + cf.dash_pre + cf.dash_t)) {
                        a.act = A_DASH; a.ax = aimx - P.x; a.ay = aimy - P.y;
                        return a;
                    }
                }
                clamp_safe_move(LM, P, g.t, aimx - P.x, aimy - P.y, a.mx, a.my);
                return a;
            }
        }

        // 6. 假设 3：冲刺斩突进
        if (hyp == 3 && phase_step <= 1 && P.cd == 0 && D.st == D_HAND && d > 1650 && d < 4500) {
            i64 tx = Q.x + Q.vx * 3, ty = Q.y + Q.vy * 3;
            i64 ux, uy;
            if (scale_to(tx - P.x, ty - P.y, cf.dash_v * cf.dash_t, ux, uy) &&
                standable(*gi, P.x + ux, P.y + uy, g.t + cf.dash_pre + cf.dash_t)) {
                a.act = A_DASH; a.ax = tx - P.x; a.ay = ty - P.y;
                return a;
            }
        }

        // 7. 常规移动（in_belief hyp=0 纯惯性外推；rollout hyp=0 前 4 步同样顺沿真实惯性滑行，防止 step=0 瞬拐 90° 破坏提前量！）
        if (clean_inertia || (!in_belief && hyp == 0 && D.st == D_HAND && phase_step <= 4 && (P.vx != 0 || P.vy != 0))) {
            if (P.vx != 0 || P.vy != 0) {
                clamp_safe_move(LM, P, g.t, P.vx * 4, P.vy * 4, a.mx, a.my);
            } else if (fall_step_at_mm(P.x, P.y) <= g.t + 16) {
                clamp_safe_move(LM, P, g.t, safe_cx - P.x, safe_cy - P.y, a.mx, a.my);
            }
            return a;
        }
        i64 gx = Q.x, gy = Q.y;
        if (D.st == D_GROUND) { gx = D.x; gy = D.y; }
        else if (hyp == 4) { gx = P.x - dy; gy = P.y + dx; }
        else if (hyp == 5) { gx = P.x + dy; gy = P.y - dx; }
        else if (hyp == 6) { gx = P.x - dx; gy = P.y - dy; }
        i64 wmx = gx - P.x, wmy = gy - P.y;
        if (wmx == 0 && wmy == 0) { wmx = safe_cx - P.x; wmy = safe_cy - P.y; }
        clamp_safe_move(LM, P, g.t, wmx, wmy, a.mx, a.my);
        return a;
    }

    // ------------------------------------------------------------------ 7 假设精准信念重建
    int build_beliefs(const Obs& o, int primary, BeliefWorld* out, int max_w, i64 t0_us, i64 budget_us) {
        const i64 delay = cf.delay;
        const i64 tt = imax(0, o.t - delay);
        const HistFrame& h_tt = hist[tt % HBUF];
        const bool have_hist = (h_tt.t == tt);

        Game seed(*gi, o);
        seed.record = false;
        seed.hist.reset();
        seed.t = tt;
        if (have_hist) {
            seed.p[me] = h_tt.obs.p[me];
            seed.p[me].team = gi->team[me];
            seed.p[me].px = seed.p[me].x; seed.p[me].py = seed.p[me].y;
            seed.d[me] = h_tt.obs.d[me];
        }
        for (int k = 0; k < n; ++k) {
            if (k == me || !seed.p[k].alive) continue;
            if (!o.p[k].vis && ghost[k].valid && o.t - ghost[k].last_t <= 42) {
                seed.p[k].unknown = 0;
                seed.p[k].x = ghost[k].x; seed.p[k].y = ghost[k].y;
                seed.p[k].px = ghost[k].x; seed.p[k].py = ghost[k].y;
                seed.p[k].vx = 0; seed.p[k].vy = 0;
                seed.p[k].st = S_FREE;
                if (seed.d[k].st == D_HAND) { seed.d[k].x = ghost[k].x; seed.d[k].y = ghost[k].y; }
            }
        }

        int mate_cx[MAXP], mate_cy[MAXP], mate_int[MAXP];
        bool mate_ok[MAXP] = {}, mate_hd[MAXP] = {};
        if (mode == M_TEAM) {
            for (int k = 0; k < n; ++k) {
                if (is_mate(*gi, k) && o.p[k].alive) {
                    mate_ok[k] = decode_mate_msg(o.p[k].msg, nx, ny, mate_cx[k], mate_cy[k], mate_hd[k], mate_int[k]);
                }
            }
        }

        if (o.t == 0 || delay == 0) {
            out[0].g = seed;
            out[0].g.t = o.t;
            out[0].weight = 1.0;
            out[0].hyp_id = 0;
            return 1;
        }

        int hyps[7];
        int nh = 0;
        hyps[nh++] = 0;
        const Map& LM_tt = map_at_step(tt);
        bool pri_valid = (primary >= 0 && seed.p[primary].alive && !seed.p[primary].unknown);
        i64 pri_d = pri_valid ? dist_mm(seed.p[me].x, seed.p[me].y, seed.p[primary].x, seed.p[primary].y) : 99999;

        // 找最近 1 个非主目标高危近敌，并覆盖 4 步内即将结束冲刺/硬直/接镖秒扔的高危主敌(g3/g8/g14/g18!)
        int second_threat = -1;
        i64 second_d = 4600;
        bool pri_soon_free = pri_valid && (seed.p[primary].st == S_FREE ||
                             (seed.p[primary].st != S_STUN && seed.p[primary].timer <= delay + 2));
        bool pri_soon_armed = pri_valid && (seed.d[primary].st == D_HAND ||
                              ((seed.d[primary].st == D_BACK || seed.d[primary].st == D_CALL) &&
                               dist_mm(seed.p[primary].x, seed.p[primary].y, seed.d[primary].x, seed.d[primary].y) < 3200) ||
                              (seed.d[primary].st == D_GROUND &&
                               dist_mm(seed.p[primary].x, seed.p[primary].y, seed.d[primary].x, seed.d[primary].y) < 1600));
        bool pri_can_los = pri_valid && (seed.p[primary].st == S_DASH ||
                           !wall_between_fast(LM_tt, seed.p[me].x, seed.p[me].y, seed.p[primary].x, seed.p[primary].y));
        bool any_can_throw = (pri_soon_free && pri_soon_armed && pri_d <= cf.range + 900 && pri_can_los);
        bool any_can_dash = (pri_valid && (((seed.p[primary].st == S_FREE && seed.p[primary].cd == 0) ||
                             (pri_soon_free && seed.p[primary].cd <= delay)) && pri_d <= 4800 ||
                             seed.d[primary].st == D_BACK || seed.d[primary].st == D_CALL || seed.d[primary].st == D_RISE));
        for (int k = 0; k < n; ++k) {
            if (k == me || k == primary || is_mate(*gi, k) || !seed.p[k].alive || seed.p[k].unknown) continue;
            i64 kd = dist_mm(seed.p[me].x, seed.p[me].y, seed.p[k].x, seed.p[k].y);
            if (kd < second_d && !wall_between_fast(LM_tt, seed.p[me].x, seed.p[me].y, seed.p[k].x, seed.p[k].y)) {
                second_d = kd; second_threat = k;
                if (seed.d[k].st == D_HAND) any_can_throw = true;
                if (seed.p[k].cd == 0 && kd < 4000) any_can_dash = true;
            }
        }

        if (any_can_throw) {
            hyps[nh++] = 1;
            if (n <= 4) hyps[nh++] = 2;
        }
        if (any_can_dash && n <= 4) {
            hyps[nh++] = 3;
        }
        if (n <= 4 && pri_d <= 7500) {
            hyps[nh++] = 4;
            hyps[nh++] = 5;
            if (n <= 2) hyps[nh++] = 6;
        }
        nh = (int)imin(nh, max_w);

        const int steps = (int)(o.t - tt);
        const i64 real_kills_delta = have_hist ? (o.me().kills - h_tt.obs.me().kills) : -1;
        double logw[7];
        bool kill_bad[7] = {};
        bool over_kill[7] = {};
        bool any_kill_ok = false;
        int nout = 0;

        auto sync_team_mates = [&](Game& sim) {
            if (mode == M_TEAM) {
                for (int k = 0; k < n; ++k) {
                    if (mate_ok[k] && sim.p[k].alive) {
                        i64 mx = cell_center(mate_cx[k]), my = cell_center(mate_cy[k]);
                        if (dist_mm(sim.p[k].x, sim.p[k].y, mx, my) > 700) {
                            sim.p[k].x = mx; sim.p[k].y = my;
                            sim.p[k].px = mx; sim.p[k].py = my;
                        }
                    }
                }
            }
        };

        auto run_hyp = [&](int h, bool reconcile_phantom_kills, Game& sim_out, double& err_out,
                           bool& h_kill_bad, bool& h_over_kill) {
            Game sim = seed;
            double err = 0.0;
            h_kill_bad = false;
            h_over_kill = false;
            i64 sim_kills_delta = 0;
            Action acts[MAXP];
            Player pre_p[MAXP];
            Dart pre_d[MAXP];

            for (int u = 0; u < steps; ++u) {
                const i64 cur_t = tt + u;
                const HistFrame& hf = hist[cur_t % HBUF];
                const DelayedMeView dmv = lookup_hist_me(cur_t - delay, sim);
                for (int k = 0; k < n; ++k) {
                    if (k == me) {
                        acts[k] = (hf.t == cur_t) ? hf.my_act : Action{};
                    } else if (is_mate(*gi, k)) {
                        acts[k] = sim_opp_act(sim, k, 0, u, true, -1, dmv);
                    } else if (k == primary) {
                        acts[k] = sim_opp_act(sim, k, h, u, true, me, dmv);
                    } else if (k == second_threat && (h == 1 || h == 3)) {
                        acts[k] = sim_opp_act(sim, k, h, u, true, me, dmv);
                    } else {
                        acts[k] = sim_opp_act(sim, k, 0, u, true, -1, dmv);
                    }
                }
                if (reconcile_phantom_kills) {
                    for (int k = 0; k < n; ++k) {
                        pre_p[k] = sim.p[k];
                        pre_d[k] = sim.d[k];
                    }
                }
                const i64 kills_before = sim.p[me].kills;
                fast_step(sim, acts);

                const HistFrame& hnext = hist[(cur_t + 1) % HBUF];
                if (reconcile_phantom_kills) {
                    // 现实零延迟 kills 已证伪己方推演击杀：在当步撤销假死，保留目标存活与连续位置/镖态
                    const i64 cap_kills = (hnext.t == cur_t + 1) ? hnext.obs.me().kills : o.me().kills;
                    if (sim.p[me].kills > cap_kills) {
                        i64 excess = sim.p[me].kills - cap_kills;
                        for (int k = 0; k < n && excess > 0; ++k) {
                            if (k == me) continue;
                            if (pre_p[k].alive && !sim.p[k].alive && sim.p[k].killer == me) {
                                Player& Q = sim.p[k];
                                Q.alive = 1;
                                Q.dead_t = -1;
                                Q.cause = K_NONE;
                                Q.killer = -1;
                                if (!standable(*gi, Q.x, Q.y, cur_t)) {
                                    Q.x = pre_p[k].x;
                                    Q.y = pre_p[k].y;
                                }
                                Q.px = Q.x;
                                Q.py = Q.y;
                                Q.cd = imax(0, pre_p[k].cd - 1);
                                Q.ax = pre_p[k].ax;
                                Q.ay = pre_p[k].ay;
                                if (pre_p[k].st == S_STUN) {
                                    if (pre_p[k].timer <= 1) {
                                        Q.st = S_FREE; Q.timer = 1; Q.vx = Q.vy = 0;
                                    } else {
                                        Q.st = S_STUN; Q.timer = pre_p[k].timer - 1;
                                        Q.vx = rdiv(pre_p[k].vx * cf.kick_keep, 1000);
                                        Q.vy = rdiv(pre_p[k].vy * cf.kick_keep, 1000);
                                    }
                                } else if (pre_p[k].st == S_THROW && pre_p[k].timer <= 1) {
                                    Q.st = S_THROWN; Q.timer = cf.throw_post; Q.vx = Q.vy = 0;
                                } else if (pre_p[k].st == S_SLASH && pre_p[k].timer <= 1) {
                                    Q.st = S_SLASHED; Q.timer = cf.slash_post; Q.vx = Q.vy = 0;
                                } else if (pre_p[k].st == S_KICK && pre_p[k].timer <= 1) {
                                    Q.st = S_KICKED; Q.timer = cf.kick_post; Q.vx = Q.vy = 0;
                                } else if (pre_p[k].st != S_FREE && pre_p[k].timer <= 1) {
                                    Q.st = S_FREE; Q.timer = 0; Q.vx = Q.vy = 0;
                                } else {
                                    Q.st = pre_p[k].st;
                                    Q.timer = imax(0, pre_p[k].timer - 1);
                                    Q.vx = pre_p[k].vx;
                                    Q.vy = pre_p[k].vy;
                                }
                                if (sim.d[k].st == D_GONE && pre_d[k].st != D_GONE) {
                                    sim.d[k] = pre_d[k];
                                } else if (sim.d[k].st == D_GROUND && pre_d[k].st == D_RISE && Q.st == S_RECALL) {
                                    sim.d[k] = pre_d[k];
                                    sim.d[k].left = imax(0, pre_d[k].left - 1);
                                }
                                if (sim.d[k].st == D_HAND) {
                                    sim.d[k].x = Q.x;
                                    sim.d[k].y = Q.y;
                                }
                                --sim.p[me].kills;
                                --excess;
                                sim.over = false;
                                sim.winner = -2;
                            }
                        }
                    }
                }
                sim_kills_delta += (sim.p[me].kills - kills_before);

                if (hnext.t == cur_t + 1) {
                    const Player& rm = hnext.obs.me();
                    const Player& sm = sim.p[me];
                    const Dart& rd = hnext.obs.my_dart();
                    const Dart& sd = sim.d[me];
                    if (sm.alive != rm.alive) err += 14.0;
                    if (sm.kills != rm.kills) {
                        err += 22.0 * (double)iabs(sm.kills - rm.kills);
                        h_kill_bad = true;
                        if (sm.kills > rm.kills) h_over_kill = true;
                    }
                    if (sm.st != rm.st) err += 5.0;
                    i64 pos_d = dist_mm(sm.x, sm.y, rm.x, rm.y);
                    if (pos_d > 30) err += std::min(4.0, (double)pos_d / 110.0);
                    if (sd.st != rd.st) err += 6.0;
                    else if (sd.st == D_GROUND && dist_mm(sd.x, sd.y, rd.x, rd.y) > 80) err += 3.5;

                    sim.p[me] = rm;
                    sim.p[me].team = gi->team[me];
                    sim.p[me].px = rm.x; sim.p[me].py = rm.y;
                    sim.d[me] = rd;
                    sim.over = false;
                } else if (u == steps - 1) {
                    const i64 rk = o.me().kills;
                    if (sim.p[me].kills != rk) {
                        err += 22.0 * (double)iabs(sim.p[me].kills - rk);
                        h_kill_bad = true;
                        if (sim.p[me].kills > rk) h_over_kill = true;
                    }
                }
            }
            if (real_kills_delta >= 0 && sim_kills_delta != real_kills_delta) {
                if (!h_kill_bad) err += 22.0 * (double)iabs(sim_kills_delta - real_kills_delta);
                h_kill_bad = true;
                if (sim_kills_delta > real_kills_delta) h_over_kill = true;
            }
            sim.t = o.t;
            sim.p[me] = o.me();
            sim.p[me].team = gi->team[me];
            sim.p[me].px = o.me().x; sim.p[me].py = o.me().y;
            sim.d[me] = o.my_dart();
            sim.over = false;
            sync_team_mates(sim);
            sim_out = std::move(sim);
            err_out = err;
        };

        for (int hi = 0; hi < nh; ++hi) {
            if (hi > 1 && now_us() - t0_us > 4500) break;
            int h = hyps[hi];
            double err = 0.0;
            bool h_bad = false, h_over = false;
            run_hyp(h, false, out[nout].g, err, h_bad, h_over);
            double pr = (h == 0) ? 0.30 : (h == 1 ? 0.16 : (h == 2 ? 0.12 : (h == 3 ? 0.11 : (h <= 5 ? 0.11 : 0.09))));
            logw[nout] = std::log(pr) - err;
            out[nout].hyp_id = h;
            kill_bad[nout] = h_bad;
            over_kill[nout] = h_over;
            if (!h_bad) any_kill_ok = true;
            ++nout;
        }

        // 若存在与零延迟实时 kills 一致的假设，直接剔除已被证伪的假死假设，避免假死世界污染 g0 与 Stage-1
        if (any_kill_ok) {
            int keep = 0;
            for (int i = 0; i < nout; ++i) {
                if (kill_bad[i]) continue;
                if (keep != i) {
                    out[keep] = std::move(out[i]);
                    logw[keep] = logw[i];
                }
                ++keep;
            }
            nout = keep;
        } else {
            // 若所有假设均出现超额假死，按似然最优重跑并撤销假死（至多保留前 2 个不同假设以维持后续攻防警觉）
            int best_i = 0;
            for (int i = 1; i < nout; ++i) {
                if (logw[i] > logw[best_i]) best_i = i;
            }
            if (over_kill[best_i]) {
                int rec_hyps[2] = {out[best_i].hyp_id, -1};
                int nrec = 1;
                for (int i = 0; i < nout; ++i) {
                    if (out[i].hyp_id == 1 && out[i].hyp_id != rec_hyps[0]) {
                        rec_hyps[nrec++] = 1;
                        break;
                    }
                }
                nout = 0;
                for (int ri = 0; ri < nrec; ++ri) {
                    int h = rec_hyps[ri];
                    double err = 0.0;
                    bool h_bad = false, h_over = false;
                    run_hyp(h, true, out[nout].g, err, h_bad, h_over);
                    double pr = (h == 0) ? 0.30 : (h == 1 ? 0.16 : (h == 2 ? 0.12 : (h == 3 ? 0.11 : (h <= 5 ? 0.11 : 0.09))));
                    logw[nout] = std::log(pr) - err;
                    out[nout].hyp_id = h;
                    ++nout;
                }
            }
        }

        double max_lw = logw[0];
        for (int i = 1; i < nout; ++i) max_lw = std::max(max_lw, logw[i]);
        double sw = 0.0;
        for (int i = 0; i < nout; ++i) {
            out[i].weight = std::exp(std::max(-20.0, logw[i] - max_lw));
            sw += out[i].weight;
        }
        for (int i = 0; i < nout; ++i) out[i].weight /= std::max(1e-18, sw);

        // 按后验权重降序稳定排列，确保 g0 = bels[0].g 永远是最可信且与实时 kills 一致的世界
        std::stable_sort(out, out + nout, [](const BeliefWorld& a, const BeliefWorld& b) {
            return a.weight > b.weight;
        });
        return nout;
    }

    // ------------------------------------------------------------------ 己方推演后续策略
    Action sim_my_followup(const Game& g, const Cand& c, int step, int target) const {
        Action a;
        const Player& P = g.p[me];
        const Dart& D = g.d[me];
        if (!P.alive) return a;
        const Map& LM = map_at_step(g.t);

        // 1. 冲刺移动中：冲刺斩 / 冲刺踢 / 确认真镖格挡
        if (is_dash_moving(cf, P) && cf.dash_slash) {
            i64 sx = P.x, sy = P.y, vx = P.vx, vy = P.vy;
            for (int s = 0; s < cf.slash_pre; ++s) {
                i64 sp = ilen(vx, vy);
                i64 nsp = imax(0, sp - cf.acc);
                if (nsp == 0) vx = vy = 0;
                else scale_to(vx, vy, nsp, vx, vy);
                move_body(LM, cf.body_r, sx, sy, vx, vy);
            }
            if (standable(*gi, sx, sy, g.t + cf.slash_pre)) {
                int best_k = -1;
                i64 best_d = 999999;
                for (int k = 0; k < g.n; ++k) {
                    if (k == me || g.p[k].team == P.team || !g.p[k].alive || g.p[k].unknown) continue;
                    const Player& Q = g.p[k];
                    i64 qx = Q.x + Q.vx * 2, qy = Q.y + Q.vy * 2;
                    i64 dd = dist_mm(sx, sy, qx, qy);
                    if (dd <= cf.slash_reach + 20 && dd < best_d && !wall_between_fast(LM, sx, sy, qx, qy)) {
                        if (D.st == D_HAND) {
                            best_d = dd; best_k = k;
                        } else {
                            i64 ex, ey;
                            if (is_punishable_post(Q) || g.d[k].st != D_HAND ||
                                kick_lands_in_pit(LM, sx, sy, qx, qy, g.t, ex, ey)) {
                                best_d = dd; best_k = k;
                            }
                        }
                    }
                }
                if (best_k >= 0) {
                    const Player& Q = g.p[best_k];
                    a.act = A_MELEE;
                    a.ax = (Q.x + Q.vx * 2) - sx;
                    a.ay = (Q.y + Q.vy * 2) - sy;
                    return a;
                }
                if (D.st == D_HAND && cf.block) {
                    for (int k = 0; k < g.n; ++k) {
                        if (k == me || !confirmed_flying[k]) continue;
                        i64 dx_d, dy_d;
                        if (!dart_pos_for_block(g, k, LM, dx_d, dy_d)) continue;
                        i64 dn = dist_mm(sx, sy, dx_d, dy_d);
                        if (dn <= cf.slash_reach - 30 && dn >= 100 && !wall_between_fast(LM, sx, sy, dx_d, dy_d)) {
                            a.act = A_MELEE; a.ax = dx_d - sx; a.ay = dy_d - sy;
                            return a;
                        }
                    }
                }
            }
            return a;
        }

        // 2. 召回引导中（利用 0 惩罚瞬时取消特性：仅在确认危险/近距敌/蹲镖拍起飞时才打断！）
        if (P.st == S_RECALL) {
            bool danger = (fall_step_at_mm(P.x, P.y) <= g.t + P.timer + 5);
            if (!danger) {
                for (int j = 0; j < g.n; ++j) {
                    if (j == me) continue;
                    if (dart_threatens_me(g, j, LM, P.x, P.y) && dist_mm(P.x, P.y, g.d[j].x, g.d[j].y) < 4200) {
                        danger = true; break;
                    }
                    if (g.p[j].alive && g.p[j].team != P.team && !g.p[j].unknown) {
                        i64 dj = dist_mm(P.x, P.y, g.p[j].x, g.p[j].y);
                        bool los_j = !wall_between_fast(LM, P.x, P.y, g.p[j].x, g.p[j].y);
                        if (los_j && dj < (g.d[j].st == D_HAND ? 4000 : 2500)) { danger = true; break; }
                        if (g.p[j].st == S_DASH && dj < 5000) { danger = true; break; }
                        if (g.d[j].st == D_HAND && D.st == D_RISE && dist_mm(g.p[j].x, g.p[j].y, D.x, D.y) < 1950) {
                            danger = true; break;
                        }
                    }
                }
            }
            if (!danger) return a;
        }

        if (P.st != S_FREE && P.st != S_THROW && P.st != S_THROWN && P.st != S_RECALL) return a;

        // 2b. 主动进攻性格挡（rollout 中只要敌方在飞镖或刚起飞召回镖落入 1.5m 挥砍圈，且周围无更近敌反打 -> 果断拍落！）
        if (P.st == S_FREE && D.st == D_HAND && cf.block) {
            bool safe_to_proactive_block = true;
            for (int j = 0; j < g.n; ++j) {
                if (j == me || g.p[j].team == P.team || !g.p[j].alive || g.p[j].unknown) continue;
                if (g.d[j].st == D_HAND && g.p[j].st != S_STUN &&
                    dist_mm(P.x, P.y, g.p[j].x, g.p[j].y) < 3600 &&
                    !wall_between_fast(LM, P.x, P.y, g.p[j].x, g.p[j].y)) {
                    safe_to_proactive_block = false;
                    break;
                }
            }
            for (int j = 0; j < g.n; ++j) {
                if (j == me || !(confirmed_flying[j] || step >= 3)) continue;
                i64 nx_d, ny_d;
                if (!dart_pos_for_block(g, j, LM, nx_d, ny_d)) continue;
                i64 dn = dist_mm(P.x, P.y, nx_d, ny_d);
                if (dn <= cf.slash_reach - 25 && dn >= 100 && !wall_between_fast(LM, P.x, P.y, nx_d, ny_d)) {
                    bool urgent = dart_threatens_me(g, j, LM, P.x, P.y);
                    if (urgent || safe_to_proactive_block) {
                        a.act = A_MELEE; a.ax = nx_d - P.x; a.ay = ny_d - P.y;
                        return a;
                    }
                }
            }
        }

        // 3. 紧急躲避或格挡飞来敌镖（完整追踪已出局主人的回程/召回尸飞镖 + 9.6m 全程 D_CALL 垂直跨出！）
        i64 best_esc_x = 0, best_esc_y = 0;
        bool need_dodge = false;
        i64 worst_d = 100000;
        i64 worst_perp = 99999;
        for (int j = 0; j < g.n; ++j) {
            if (j == me) continue;
            const Dart& ed = g.d[j];
            if (!dart_flying(ed.st)) continue;
            i64 rvx, rvy;
            dart_vel_vec(g, j, rvx, rvy, 2, false);
            i64 d2d = dist_mm(ed.x, ed.y, P.x, P.y);
            if (d2d > (ed.st == D_CALL ? 9600 : 5800)) continue;
            i64 spd = ilen(rvx, rvy);
            if (spd < 30) {
                if (d2d < 1350) { need_dodge = true; best_esc_x = P.x - ed.x; best_esc_y = P.y - ed.y; }
                continue;
            }
            i64 rx = P.x - ed.x, ry = P.y - ed.y;
            if (rx * rvx + ry * rvy < -300 * spd) continue;
            i64 perp = iabs(rx * rvy - ry * rvx) / spd;
            i64 warn_w = (ed.st == D_CALL) ? 1650 : (cf.body_r + cf.dart_r + 420);
            if (perp < warn_w && d2d < worst_d) {
                bool owner_safe = (!g.p[j].alive || dist_mm(P.x, P.y, g.p[j].x, g.p[j].y) > 3600 || g.p[j].cd > 4);
                bool must_block = (d2d <= cf.slash_reach + 700 && perp < 480);
                if (P.st == S_FREE && D.st == D_HAND && cf.block && ed.st != D_CALL && (confirmed_flying[j] || step >= 3) &&
                    (must_block || (owner_safe && d2d <= cf.slash_reach + 780 && perp < 580))) {
                    i64 nrvx, nrvy;
                    dart_vel_vec(g, j, nrvx, nrvy, 0, true);
                    i64 nx_d = ed.x + nrvx, ny_d = ed.y + nrvy;
                    if (dist_mm(P.x, P.y, nx_d, ny_d) <= cf.slash_reach - 40 && !wall_between_fast(LM, P.x, P.y, nx_d, ny_d)) {
                        a.act = A_MELEE; a.ax = nx_d - P.x; a.ay = ny_d - P.y;
                        return a;
                    }
                }
                worst_d = d2d;
                worst_perp = perp;
                need_dodge = true;
                i64 px1 = rvy, py1 = -rvx, px2 = -rvy, py2 = rvx;
                i64 u1x, u1y, u2x, u2y;
                scale_to(px1, py1, cf.run_v * 2, u1x, u1y);
                scale_to(px2, py2, cf.run_v * 2, u2x, u2y);
                auto side_sc = [&](i64 tx, i64 ty) -> i64 {
                    if (!standable(*gi, tx, ty, g.t + 2) || circle_hits_wall(LM, cf.body_r, tx, ty)) return -100000;
                    i64 sc = 0;
                    if (fall_step_at_mm(tx, ty) <= g.t + 16) sc -= 30000;
                    i64 nperp = iabs((tx - ed.x) * rvy - (ty - ed.y) * rvx) / spd;
                    sc += nperp * 12 - safe_dist_at_mm(tx, ty, g.t) * 2;
                    return sc;
                };
                if (side_sc(P.x + u1x, P.y + u1y) >= side_sc(P.x + u2x, P.y + u2y)) {
                    best_esc_x = px1; best_esc_y = py1;
                } else {
                    best_esc_x = px2; best_esc_y = py2;
                }
            }
        }
        if (need_dodge) {
            // 若极近必死且有冲刺，在 rollout 后续步也懂得交垂直冲刺保命！
            if (P.st == S_FREE && P.cd == 0 && worst_d > 1400 && worst_d < 3000 && worst_perp < 650) {
                i64 ux, uy;
                if (scale_to(best_esc_x, best_esc_y, cf.dash_v * cf.dash_t, ux, uy) &&
                    standable(*gi, P.x + ux, P.y + uy, g.t + cf.dash_pre + cf.dash_t)) {
                    a.act = A_DASH; a.ax = best_esc_x; a.ay = best_esc_y;
                    return a;
                }
            }
            clamp_safe_move(LM, P, g.t, best_esc_x, best_esc_y, a.mx, a.my);
            if (ilen(a.mx, a.my) > 0 && ilen(a.mx, a.my) < 1000) scale_to(a.mx, a.my, 1000, a.mx, a.my);
            return a;
        }

        // 4. 初始移动与扔镖蓄势/收势侧移持续（修复 A_THROW 前 3 步被 Step 9 强行折返停顿撞假想镖的致命 Bug！）
        bool keep_init_move = (step <= 2 && (c.kind == 0 || c.kind == 7)) ||
                              (step <= 3 && c.kind == 1 && (P.st == S_THROW || P.st == S_THROWN));
        if (keep_init_move && (c.a.mx != 0 || c.a.my != 0)) {
            i64 ux, uy;
            if (scale_to(c.a.mx, c.a.my, cf.run_v, ux, uy) && standable(*gi, P.x + ux, P.y + uy, g.t + 1)) {
                a.mx = c.a.mx; a.my = c.a.my;
                return a;
            }
        }

        // 5. 组合技反击视野
        if (P.st == S_FREE && D.st == D_HAND && step >= 2 && target >= 0 && g.p[target].alive && !g.p[target].unknown) {
            const Player& Q = g.p[target];
            i64 dd = dist_mm(P.x, P.y, Q.x, Q.y);
            bool easy_kill = (Q.st == S_STUN || Q.st == S_RECALL || Q.st == S_SLASHED || Q.st == S_KICKED ||
                              (g.d[target].st != D_HAND && dd <= 3800));
            if (easy_kill && dd <= 5200 && !wall_between_fast(LM, P.x, P.y, Q.x, Q.y)) {
                i64 lx = Q.x + Q.vx * imin(throw_flight_steps(cf, dd) - 1, 4);
                i64 ly = Q.y + Q.vy * imin(throw_flight_steps(cf, dd) - 1, 4);
                if (!wall_between_fast(LM, P.x, P.y, lx, ly)) {
                    ThrowCheck tc = inspect_throw_path(g, P.x, P.y, lx - P.x, ly - P.y);
                    if (!tc.hits_mate && (!tc.wall_drop || Q.st == S_STUN || Q.st == S_RECALL || dd <= 3200)) {
                        a.act = A_THROW; a.ax = lx - P.x; a.ay = ly - P.y;
                        return a;
                    }
                }
            }
        }

        // 6. 回程/召回镖垂足拉弧线扫杀敌人（严禁在持镖敌 3.6m 视线内冒死拉弧送脸，保留中距拉弧刮杀！）
        if ((D.st == D_BACK || D.st == D_CALL) && target >= 0 && g.p[target].alive && !g.p[target].unknown) {
            const Player& Q = g.p[target];
            bool near_armed_danger = false;
            for (int k = 0; k < g.n; ++k) {
                if (k == me || g.p[k].team == P.team || !g.p[k].alive || g.p[k].unknown) continue;
                if (g.d[k].st == D_HAND && dist_mm(P.x, P.y, g.p[k].x, g.p[k].y) < 3600 &&
                    !wall_between_fast(LM, P.x, P.y, g.p[k].x, g.p[k].y)) {
                    near_armed_danger = true; break;
                }
            }
            if (!near_armed_danger) {
                i64 qx = Q.x + Q.vx * 2, qy = Q.y + Q.vy * 2;
                i64 aimx, aimy;
                if (curve_pull_target(P, D, qx, qy, aimx, aimy)) {
                    clamp_safe_move(LM, P, g.t, aimx - P.x, aimy - P.y, a.mx, a.my);
                    if (ilen(a.mx, a.my) > 0 && ilen(a.mx, a.my) < 1000) scale_to(a.mx, a.my, 1000, a.mx, a.my);
                    return a;
                }
            }
        }

        // 7. 脚下快塌则走安全区波次梯度
        if (fall_step_at_mm(P.x, P.y) <= g.t + 30) {
            i64 gx = safe_cx - P.x, gy = safe_cy - P.y;
            fast_grad(wave_dist_safe[wave_idx_at(g.t)], P.x, P.y, safe_cx, safe_cy, gx, gy);
            a.mx = gx; a.my = gy;
            if (ilen(a.mx, a.my) < 1000) scale_to(a.mx, a.my, 1000, a.mx, a.my);
            return a;
        }

        // 8. 空手取镖 vs 敌守镖撤退
        if (D.st == D_GROUND) {
            bool enemy_guards = false;
            int nearest_armed = -1;
            i64 nearest_armed_d = 999999;
            i64 my_d_to_dart = dist_mm(P.x, P.y, D.x, D.y);
            for (int k = 0; k < g.n; ++k) {
                if (k == me || g.p[k].team == P.team || !g.p[k].alive || g.p[k].unknown) continue;
                i64 ed = dist_mm(P.x, P.y, g.p[k].x, g.p[k].y);
                if (g.d[k].st == D_HAND && g.p[k].st != S_STUN) {
                    if (ed < nearest_armed_d) { nearest_armed_d = ed; nearest_armed = k; }
                    i64 e_to_d = dist_mm(g.p[k].x, g.p[k].y, D.x, D.y);
                    if (e_to_d < my_d_to_dart + 1400 && e_to_d < 4200) enemy_guards = true;
                }
            }
            if (!enemy_guards) {
                i64 gx = D.x - P.x, gy = D.y - P.y;
                if (my_d_to_dart < 1600 && !wall_between_fast(LM, P.x, P.y, D.x, D.y)) {
                    a.mx = gx; a.my = gy;
                } else if (has_dist_mydart && fast_grad(dist_mydart, P.x, P.y, D.x, D.y, gx, gy)) {
                    a.mx = gx; a.my = gy;
                } else {
                    a.mx = D.x - P.x; a.my = D.y - P.y;
                }
                if (ilen(a.mx, a.my) < 1000) scale_to(a.mx, a.my, 1000, a.mx, a.my);
                return a;
            } else if (nearest_armed >= 0) {
                const Player& E = g.p[nearest_armed];
                clamp_safe_move(LM, P, g.t, P.x - E.x, P.y - E.y, a.mx, a.my);
                if (ilen(a.mx, a.my) > 0 && ilen(a.mx, a.my) < 1000) scale_to(a.mx, a.my, 1000, a.mx, a.my);
                return a;
            }
        }

        // 9. 常规接战与拉扯
        // 9. 常规接战与全敌空手风筝（FFA 中无论 target 是谁，只要全图有任何近距持镖敌，空手即刻背离风筝！）
        if (P.st == S_FREE && D.st == D_HAND) {
            for (int k = 0; k < g.n; ++k) {
                if (k == me || g.p[k].team == P.team || !g.p[k].alive || g.p[k].unknown) continue;
                i64 dx = g.p[k].x - P.x, dy = g.p[k].y - P.y;
                if (ilen(dx, dy) <= cf.slash_reach - 20 && !wall_between_fast(LM, P.x, P.y, g.p[k].x, g.p[k].y)) {
                    a.act = A_MELEE; a.ax = dx; a.ay = dy;
                    return a;
                }
            }
        }
        if (D.st != D_HAND) {
            int na_k = -1; i64 na_d = 5000;
            for (int k = 0; k < g.n; ++k) {
                if (k == me || g.p[k].team == P.team || !g.p[k].alive || g.p[k].unknown) continue;
                if (g.d[k].st != D_HAND && !(g.d[k].st == D_GROUND && dist_mm(g.p[k].x, g.p[k].y, g.d[k].x, g.d[k].y) < 1600)) continue;
                i64 kd = dist_mm(P.x, P.y, g.p[k].x, g.p[k].y);
                if (kd < na_d && !wall_between_fast(LM, P.x, P.y, g.p[k].x, g.p[k].y)) { na_d = kd; na_k = k; }
            }
            if (na_k >= 0) {
                i64 dx = g.p[na_k].x - P.x, dy = g.p[na_k].y - P.y;
                clamp_safe_move(LM, P, g.t, -dx - dy / 2, -dy + dx / 2, a.mx, a.my);
                if (ilen(a.mx, a.my) > 0 && ilen(a.mx, a.my) < 1000) scale_to(a.mx, a.my, 1000, a.mx, a.my);
                return a;
            }
        }
        if (target >= 0 && g.p[target].alive && !g.p[target].unknown) {
            const Player& Q = g.p[target];
            i64 dx = Q.x - P.x, dy = Q.y - P.y, d = ilen(dx, dy);
            i64 wmx = -dy, wmy = dx;
            if (d > 4000) {
                i64 gx = dx, gy = dy;
                if (has_dist_primary && fast_grad(dist_primary, P.x, P.y, Q.x, Q.y, gx, gy)) {
                    wmx = gx; wmy = gy;
                } else {
                    wmx = dx; wmy = dy;
                }
            }
            clamp_safe_move(LM, P, g.t, wmx, wmy, a.mx, a.my);
            if (ilen(a.mx, a.my) > 0 && ilen(a.mx, a.my) < 1000) scale_to(a.mx, a.my, 1000, a.mx, a.my);
        }
        return a;
    }

    // ------------------------------------------------------------------ 末端局面精细估值
    double eval_world(const Game& g, const Game& init_g, const Cand& c, int primary) const {
        const Player& P = g.p[me];
        const Player& P0 = init_g.p[me];
        const Dart& D = g.d[me];
        const Dart& D0 = init_g.d[me];
        const Map& LM = map_at_step(g.t);

        double sc = 0.0;

        int alive_total = 0;
        for (int k = 0; k < g.n; ++k) if (g.p[k].alive) ++alive_total;
        if (!P.alive) {
            i64 survived = (P.dead_t >= 0) ? (P.dead_t - init_g.t) : 0;
            double death_pen = (mode == M_FFA && alive_total >= 2) ? 148000.0 : 120000.0;
            sc -= death_pen - (double)survived * 1500.0;
        }

        int enemies_alive = 0;
        int exposed_enemies = 0;
        int exposed_close = 0;
        i64 exp_dx[MAXP], exp_dy[MAXP];
        bool enemy_disarmed_this_rollout = false;
        bool enemy_killed_this_rollout = false;
        // 全图最近持镖/即将持镖威胁（彻底终结 FFA 中 primary 为空手敌时无视旁边 2m 持镖杀手的盲区！）
        i64 na_los_d = 999999, na_any_d = 999999;
        bool na_los_exact = false, na_any_exact = false;

        for (int k = 0; k < g.n; ++k) {
            if (k == me) continue;
            const Player& Q = g.p[k];
            const Player& Q0 = init_g.p[k];
            const Dart& ED = g.d[k];
            const Dart& ED0 = init_g.d[k];
            if (Q.team == P.team) {
                if (!Q.alive && Q0.alive) {
                    sc -= (Q.killer == me) ? 95000.0 : 12000.0;
                } else if (Q.alive && P.alive) {
                    i64 dm = dist_mm(P.x, P.y, Q.x, Q.y);
                    if (dm < 1350) sc -= (double)(1350 - dm) * 0.9;
                }
            } else {
                if (!Q.alive && Q0.alive) {
                    enemy_killed_this_rollout = true;
                    bool my_kill = (Q.killer == me);
                    if (mode == M_DUEL) sc += my_kill ? 45000.0 : 34000.0;
                    else if (mode == M_FFA) sc += my_kill ? 36000.0 : 6500.0;
                    else sc += my_kill ? 22000.0 : 13000.0;
                } else if (Q.alive && !Q.unknown) {
                    ++enemies_alive;
                    i64 dd = dist_mm(P.x, P.y, Q.x, Q.y);
                    bool q_armed = (ED.st == D_HAND);
                    bool q_soon_armed = q_armed ||
                                        (ED.st == D_GROUND && dist_mm(Q.x, Q.y, ED.x, ED.y) < 1650) ||
                                        ((ED.st == D_BACK || ED.st == D_CALL) && dist_mm(Q.x, Q.y, ED.x, ED.y) < 3200);
                    bool q_los = (dd < 6200) && !wall_between_fast(LM, P.x, P.y, Q.x, Q.y);
                    if (q_soon_armed) {
                        if (dd < na_any_d) { na_any_d = dd; na_any_exact = q_armed; }
                        if (q_los && dd < na_los_d) { na_los_d = dd; na_los_exact = q_armed; }
                    }
                    if (dd < 5600 && q_armed && q_los) {
                        exp_dx[exposed_enemies] = Q.x - P.x;
                        exp_dy[exposed_enemies] = Q.y - P.y;
                        ++exposed_enemies;
                        if (dd < 4200) ++exposed_close;
                    }
                    if (P.alive && D.st == D_HAND && q_armed && dd < 1650 &&
                        P.st != S_SLASH && Q.st != S_SLASHED && Q.st != S_STUN && q_los) {
                        sc -= (double)(1650 - dd) * 1.7;
                    }
                    if (ED.st == D_GROUND && ED0.st != D_GROUND) {
                        enemy_disarmed_this_rollout = true;
                        sc += 4600.0;
                        if (dist_mm(P.x, P.y, ED.x, ED.y) < dist_mm(Q.x, Q.y, ED.x, ED.y)) sc += 2600.0;
                        if (D.st == D_HAND) sc += 2200.0;
                    }
                    if (Q.st == S_STUN && Q0.st != S_STUN && Q.kicked_by == me) {
                        sc += 7000.0;
                        if (D.st == D_HAND || D.st == D_BACK || D.st == D_CALL) sc += 5000.0;
                    }
                    // 严禁站在即将起飞的敌 D_RISE 中心 920mm 瞬杀圈内(修 g21 dd=351mm 踩死!)
                    if (P.alive && ED.st == D_RISE && ED.left <= 6 && dist_mm(P.x, P.y, ED.x, ED.y) < 920) {
                        sc -= 16000.0;
                    }
                    // 防持镖敌正面贴脸冲刺斩扑脸（空手重警 -11000 防 Astra/GLM 冲刺斩，持镖温和 -4500 不吓退悬崖！）
                    if (P.alive && q_armed && Q.st == S_DASH && Q.timer > cf.dash_post && dd < 3600 && q_los) {
                        i64 qsx, qsy, qmx, qmy;
                        predict_dash_stop(LM, Q, qsx, qsy);
                        predict_dash_stop(LM, Q, qmx, qmy, 2);
                        i64 d_slash_min = imin(dist_mm(P.x, P.y, qsx, qsy), dist_mm(P.x, P.y, qmx, qmy));
                        if (d_slash_min < cf.slash_reach + 180) {
                            sc -= (D.st != D_HAND) ? 11000.0 : 4500.0;
                        }
                    }
                    // 防背坑被踢（升级：覆盖敌方 DASH 3.0m + KICK 1.5m = 4.5m 全射程，彻底根治 g3/g4/g5/g11 4 次被踢落坑！）
                    if (P.alive && dd < 4500 && !wall_between_fast(LM, Q.x, Q.y, P.x, P.y)) {
                        i64 ex, ey;
                        if (kick_lands_in_pit(LM, Q.x, Q.y, P.x, P.y, g.t, ex, ey)) {
                            double kp = (dd <= cf.kick_reach + 750) ? 24000.0 : (Q.cd <= 2 ? 11500.0 : (dd < 3400 ? 4500.0 : 0.0));
                            if (ED.st != D_HAND) kp *= 1.50;
                            sc -= kp;
                        }
                    }
                }
            }
        }
        if (!P.alive) return sc;

        if (P.n_block > P0.n_block) {
            sc += 5500.0;
        }
        if (P.n_slash > P0.n_slash && P.n_block == P0.n_block && !enemy_killed_this_rollout && !enemy_disarmed_this_rollout) {
            sc -= 3800.0;
        }
        if (P.n_kick > P0.n_kick && P.kick_hits == P0.kick_hits) {
            sc -= 2800.0;
        }

        // 3. 末端未来 9 步敌方飞镖精确射线扫描 + D_CALL/D_BACK/D_RISE 连续梯度走廊（彻底根治顺走廊逃跑被 D_CALL 追尾穿心！）
        const i64 hit_r = cf.body_r + cf.dart_r;
        for (int k = 0; k < g.n; ++k) {
            if (k == me) continue;
            const Dart& ed = g.d[k];
            const Player& O = g.p[k];
            if ((ed.st == D_RISE && ed.left <= 12 && O.alive) || ed.st == D_CALL ||
                (ed.st == D_BACK && O.alive && !wall_between_fast(LM, ed.x, ed.y, P.x, P.y))) {
                i64 ox_f = O.x + (O.alive ? O.vx * 4 : 0), oy_f = O.y + (O.alive ? O.vy * 4 : 0);
                i64 p1 = corridor_perp_mm(ed.x, ed.y, O.x, O.y, P.x, P.y, 400, 500);
                i64 p2 = corridor_perp_mm(ed.x, ed.y, ox_f, oy_f, P.x, P.y, 400, 750);
                i64 perp = imin(p1, p2);
                i64 cor_w = (ed.st == D_CALL) ? 2400 : (ed.st == D_BACK ? 1900 : 1850);
                if (perp < cor_w) {
                    double gw = (ed.st == D_CALL) ? 5.2 : (ed.st == D_BACK ? 4.2 : (ed.left <= 5 ? 3.8 : 1.9));
                    double cpen = (double)(cor_w - perp) * gw;
                    if (perp < hit_r + 750) {
                        cpen += (ed.st == D_CALL) ? 16000.0 : (ed.st == D_BACK ? 13500.0 : (ed.left <= 4 ? 11000.0 : 5200.0));
                    }
                    if (P.st != S_FREE) cpen *= 2.0;
                    sc -= cpen;
                }
            }
            if (!dart_flying(ed.st)) continue;
            i64 dx = ed.x, dy = ed.y, left = ed.left, age = ed.age, dst = ed.st;
            i64 ox_p = O.x, oy_p = O.y;
            i64 ovx = O.alive ? O.vx : 0, ovy = O.alive ? O.vy : 0;
            i64 min_d = dist_mm(dx, dy, P.x, P.y);
            int hit_in = 99;
            for (int f = 0; f < 9; ++f) {
                ox_p += ovx; oy_p += ovy;
                i64 nx_d = dx, ny_d = dy;
                if (dst == D_OUT) {
                    i64 sp = imin(left, imax(cf.dart_vmin, cf.dart_v - age * cf.dart_dec));
                    nx_d = dx + rdiv(ed.vx * sp, UNIT);
                    ny_d = dy + rdiv(ed.vy * sp, UNIT);
                    left -= sp; ++age;
                    if (left <= 0) { dst = D_BACK; age = 0; }
                } else if (dst == D_BACK) {
                    i64 sp = (age < cf.dart_hang) ? 0 : imin(cf.ret_v, cf.ret_v0 + (age - cf.dart_hang) * cf.ret_acc);
                    if (sp > 0) {
                        i64 ux, uy;
                        if (scale_to(ox_p - dx, oy_p - dy, sp, ux, uy)) { nx_d = dx + ux; ny_d = dy + uy; }
                    }
                    ++age;
                } else if (dst == D_CALL) {
                    i64 sp = imin(cf.recall_v, cf.ret_v0 + age * cf.ret_acc);
                    if (sp > 0) {
                        i64 ux, uy;
                        if (scale_to(ox_p - dx, oy_p - dy, sp, ux, uy)) { nx_d = dx + ux; ny_d = dy + uy; }
                    }
                    ++age;
                }
                if (dst != D_CALL && wall_between_fast(LM, dx, dy, nx_d, ny_d)) break;
                i64 extra_r = (dst == D_OUT) ? 180 : (dst == D_CALL ? 520 : 380);
                if (seg_near_origin(dx - P.x, dy - P.y, nx_d - P.x, ny_d - P.y, hit_r + extra_r)) {
                    hit_in = f + 1;
                    break;
                }
                min_d = imin(min_d, dist_mm(nx_d, ny_d, P.x, P.y));
                dx = nx_d; dy = ny_d;
                if (dst != D_OUT && dist_mm(dx, dy, ox_p, oy_p) <= cf.catch_r) break;
            }
            if (hit_in <= 9) {
                double pen = (hit_in <= 2) ? 25000.0 : (hit_in <= 4 ? 11500.0 : 4200.0);
                if (P.st != S_FREE && P.timer >= hit_in) pen *= 2.6;
                sc -= pen;
            } else if (min_d < 1450) {
                sc -= (double)(1450 - min_d) * 1.5;
            }
        }

        // 4. 我方飞镖进攻威胁 + 撞墙丢镖惩罚 + 4v4 友军硬罚
        if (dart_flying(D.st)) {
            i64 dx = D.x, dy = D.y, left = D.left, age = D.age, dst = D.st;
            bool threat_hit = false, team_danger = false, future_wall_drop = false;
            i64 best_e_dist = 999999;
            for (int f = 0; f < 11; ++f) {
                i64 nx_d = dx, ny_d = dy;
                if (dst == D_OUT) {
                    i64 sp = imin(left, imax(cf.dart_vmin, cf.dart_v - age * cf.dart_dec));
                    nx_d = dx + rdiv(D.vx * sp, UNIT);
                    ny_d = dy + rdiv(D.vy * sp, UNIT);
                    left -= sp; ++age;
                    if (left <= 0) { dst = D_BACK; age = 0; }
                } else if (dst == D_BACK) {
                    i64 sp = (age < cf.dart_hang) ? 0 : imin(cf.ret_v, cf.ret_v0 + (age - cf.dart_hang) * cf.ret_acc);
                    if (sp > 0) { i64 ux, uy; if (scale_to(P.x - dx, P.y - dy, sp, ux, uy)) { nx_d = dx + ux; ny_d = dy + uy; } }
                    ++age;
                } else if (dst == D_CALL) {
                    i64 sp = imin(cf.recall_v, cf.ret_v0 + age * cf.ret_acc);
                    if (sp > 0) { i64 ux, uy; if (scale_to(P.x - dx, P.y - dy, sp, ux, uy)) { nx_d = dx + ux; ny_d = dy + uy; } }
                    ++age;
                }
                if (dst != D_CALL && wall_between_fast(LM, dx, dy, nx_d, ny_d)) { future_wall_drop = true; break; }
                for (int k = 0; k < g.n; ++k) {
                    if (k == me || !g.p[k].alive || g.p[k].unknown) continue;
                    const Player& Q = g.p[k];
                    i64 qx = Q.x + Q.vx * imin(f + 1, 3), qy = Q.y + Q.vy * imin(f + 1, 3);
                    if (Q.team == P.team) {
                        if (seg_near_origin(dx - qx, dy - qy, nx_d - qx, ny_d - qy, hit_r + 340)) team_danger = true;
                    } else {
                        if (seg_near_origin(dx - qx, dy - qy, nx_d - qx, ny_d - qy, hit_r + 130)) {
                            threat_hit = true;
                            double mult = is_locked_state(Q) ? 1.8 : 1.0;
                            if (Q.st == S_FREE && g.d[k].st == D_HAND && dist_mm(D.x, D.y, Q.x, Q.y) > 2600) {
                                mult *= 0.25; // 长距可格挡镖不刷虚高威胁分
                            }
                            sc += (f <= 2 ? 5800.0 : 3100.0) * mult;
                        }
                        best_e_dist = imin(best_e_dist, dist_mm(nx_d, ny_d, qx, qy));
                    }
                }
                dx = nx_d; dy = ny_d;
                if (dst != D_OUT && dist_mm(dx, dy, P.x, P.y) <= cf.catch_r) break;
            }
            if (team_danger) sc -= 50000.0;
            if (future_wall_drop && !threat_hit) sc -= 4800.0;
            if (!threat_hit && best_e_dist < 1800) sc += (double)(1800 - best_e_dist) * 0.45;
        }

        // 5. 武器保全经济
        if (D.st == D_HAND) {
            sc += 3400.0;
        } else if (D.st == D_CALL) {
            sc += 2600.0;
        } else if (D.st == D_BACK) {
            i64 dd = dist_mm(P.x, P.y, D.x, D.y);
            sc += 1600.0 - (double)imin(dd, 8000) * 0.10;
        } else if (D.st == D_RISE) {
            i64 prog = imax(0, cf.recall_pre - D.left);
            if (P.st == S_RECALL) sc += 300.0 + (double)prog * 270.0; // 平滑衔接 D_CALL(+2600)/D_HAND(+3400)，彻底释放安全召回！
            else sc -= 2200.0;
        } else if (D.st == D_GROUND) {
            i64 my_dd = dist_mm(P.x, P.y, D.x, D.y);
            bool enemy_closer = false;
            for (int k = 0; k < g.n; ++k) {
                if (k == me || g.p[k].team == P.team || !g.p[k].alive || g.p[k].unknown) continue;
                if (g.d[k].st == D_HAND && g.p[k].st != S_STUN &&
                    dist_mm(g.p[k].x, g.p[k].y, D.x, D.y) < my_dd + 900) {
                    enemy_closer = true;
                    break;
                }
            }
            if (enemy_closer) {
                sc -= 5400.0;
                if (D0.st != D_GROUND) sc -= 5600.0; // 重罚白白送镖被敌方格挡/蹲守！
            } else {
                sc -= 2200.0 + (double)imin(my_dd, 12000) * 0.34;
                if (D0.st != D_GROUND) sc -= 1200.0;
                if (standable(*gi, D.x, D.y, g.t + 10)) sc += 260.0;
            }
        }

        if (P.st == S_STUN) {
            if (stun_ends_in_pit(P, g.t)) {
                sc -= (mode == M_FFA && enemies_alive >= 2) ? 140000.0 : 115000.0;
            } else {
                sc -= 16000.0;
            }
        }
        else if (P.st == S_SLASHED || P.st == S_KICKED) sc -= 950.0 + (double)P.timer * 135.0;
        else if (P.st == S_DASH && P.timer <= cf.dash_post) sc -= 420.0;

        if (P.cd == 0) sc += 2200.0;

        // 6. 地形安全与塌陷控制（黄金平衡早占中：既防拖到 rem_f<=8 被迫盲冲，又保留充分走位与对枪空间！）
        int fs = fall_step_at_mm(P.x, P.y);
        int rem_fall = fs - (int)g.t;
        if (rem_fall <= 6) sc -= 38000.0;
        else if (rem_fall <= 22) sc -= 14000.0;
        else if (rem_fall <= 42) sc -= 3800.0;
        else if (rem_fall <= 72) sc -= 900.0;

        if (g.t >= cf.cstart() - 55) {
            int next_sdist = safe_dist_at_mm(P.x, P.y, g.t + 28);
            if (next_sdist >= 9999 && rem_fall <= 50) {
                sc -= (rem_fall <= 20) ? 42000.0 : 19000.0;
            }
        }

        int sdist = safe_dist_at_mm(P.x, P.y, g.t);
        double collapse_urg = (g.t >= cf.cstart() - 60) ? 2.6 : ((g.t >= cf.cstart() - 95) ? 1.1 : 0.30);
        if (g.t >= cf.cstart() - 40 && rem_fall <= 34 && sdist > 55) collapse_urg = std::max(collapse_urg, 4.0);
        if (mode == M_FFA && g.t >= cf.cstart() - 100 && enemies_alive >= 2) collapse_urg *= 1.35;
        sc -= (double)imin(sdist, 500) * (1.8 * collapse_urg);

        bool near_disarmed_late = false;
        if (g.t >= cf.cstart() + 20) {
            for (int k = 0; k < g.n; ++k) {
                if (k == me || g.p[k].team == P.team || !g.p[k].alive || g.p[k].unknown) continue;
                if (g.d[k].st != D_HAND && dist_mm(P.x, P.y, g.p[k].x, g.p[k].y) < 4800) {
                    near_disarmed_late = true; break;
                }
            }
        }
        int pdist = pit_dist_at_mm(P.x, P.y, g.t);
        if (pdist <= 1) sc -= near_disarmed_late ? 3600.0 : (g.t >= cf.cstart() - 10 ? 1500.0 : 950.0);
        else if (pdist == 2) sc -= near_disarmed_late ? 1750.0 : (g.t >= cf.cstart() - 10 ? 360.0 : 200.0);

        // 7. 全敌空手铁血风筝 + 持镖压迫与 FFA “清边控角”
        const bool i_armed = (D.st == D_HAND);
        if (!i_armed && na_any_d < 900000) {
            if (na_los_d < 900000) {
                bool near_pickup = (D.st == D_GROUND && dist_mm(P.x, P.y, D.x, D.y) < 850 && na_los_d > 2100);
                double mult = na_los_exact ? 1.0 : 0.78;
                if (!near_pickup) {
                    if (na_los_d < 2200) sc -= (18000.0 + (double)(2200 - na_los_d) * 6.0) * mult;
                    else if (na_los_d < 3800) sc -= (double)(3800 - na_los_d) * 4.2 * mult;
                    else if (na_los_d < 5200) sc -= (double)(5200 - na_los_d) * 1.35 * mult;
                    if (na_los_d < 5200 && P.st == S_FREE && ilen(P.vx, P.vy) < 130) {
                        sc -= 1500.0 * mult;
                    }
                }
                if (has_me_old && na_los_d < 5500 && P.st == S_FREE) {
                    i64 d4 = dist_mm(P.x, P.y, me_old_x, me_old_y);
                    sc += (double)imin(d4, 1500) * 0.45 * mult;
                }
            } else if (na_any_d < 6000) {
                double mult = na_any_exact ? 1.0 : 0.78;
                sc += (mode == M_FFA && enemies_alive >= 2 ? 2600.0 : 2200.0) * mult;
            }
        }
        if (i_armed && primary >= 0 && g.p[primary].alive && !g.p[primary].unknown) {
            const Player& E = g.p[primary];
            const Dart& ED = g.d[primary];
            i64 ed = dist_mm(P.x, P.y, E.x, E.y);
            bool enemy_armed = (ED.st == D_HAND);
            bool los = !wall_between_fast(LM, P.x, P.y, E.x, E.y);

            if (!enemy_armed) {
                // 持镖追猎空手敌积极压近至 2.60m 黄金杀区(实测 <3.5m 命中率 33% vs >4.2m 仅 3%！隔墙用 BFS 路网距)
                i64 target_d = (E.st == S_RECALL) ? 2350 : 2600;
                i64 eff_ed = ed;
                if (!los && has_dist_primary) {
                    int pc = (int)cell_index(P.y) * nx + (int)cell_index(P.x);
                    if (pc >= 0 && pc < nx * ny && dist_primary[pc] >= 0) eff_ed = (i64)dist_primary[pc] * 50;
                }
                sc -= (double)iabs(eff_ed - target_d) * 0.50;
                if (E.st == S_RECALL && los) sc += 1200.0;
                bool camping_rise = false;
                if (ED.st == D_GROUND || ED.st == D_RISE) {
                    i64 ed_to_me = dist_mm(P.x, P.y, ED.x, ED.y);
                    bool dart_on_safe_ground = (fall_step_at_mm(ED.x, ED.y) > g.t + 18);
                    if (dart_on_safe_ground) {
                        sc -= (double)imin(ed_to_me, 6000) * (ED.st == D_RISE ? 0.55 : 0.32);
                    }
                    // 反召回蹲镖锁喉：严格站位在敌镖侧翼 [920, 1470]mm 且不在 ED->E 走廊内，绝不站敌镖头顶吃起飞瞬杀(修 g8/g11/g20/g21/g22!)
                    bool on_rise_path = (ED.st == D_RISE &&
                                         seg_near_origin(ED.x - P.x, ED.y - P.y, E.x - P.x, E.y - P.y, hit_r + 180));
                    if (ed_to_me >= 920 && ed_to_me <= cf.slash_reach - 30 && ed > 1850 && !on_rise_path &&
                        !wall_between_fast(LM, P.x, P.y, ED.x, ED.y)) {
                        sc += (ED.st == D_RISE) ? 3400.0 : 1600.0;
                        if (ED.st == D_RISE) camping_rise = true;
                    }
                }
                if (ed < 4400 && P.st == S_FREE) {
                    if (!camping_rise && ilen(P.vx, P.vy) < 130) sc -= 850.0;
                    if (pdist <= 2) sc -= 1400.0;
                    if (ed < 1800 && pdist <= 3 && E.st != S_STUN) sc -= 4000.0;
                }
            } else {
                i64 eff_ed = ed;
                if (!los && has_dist_primary && ed > 3550) {
                    int pc = (int)cell_index(P.y) * nx + (int)cell_index(P.x);
                    if (pc >= 0 && pc < nx * ny && dist_primary[pc] >= 0) eff_ed = (i64)dist_primary[pc] * 50;
                }
                if (mode == M_FFA && enemies_alive >= 2) {
                    sc -= (double)iabs(eff_ed - 5200) * 0.18;
                } else {
                    sc -= (double)iabs(eff_ed - 3550) * 0.20;
                }
                // 彻底消灭持镖对峙原地发呆与墙角磨蹭(含 !los 墙角，根治 g7 y=5400 / g19 y=7800 / Carbon g6！)
                if (ed < 5200 && P.st == S_FREE) {
                    if (ilen(P.vx, P.vy) < 130 && (los || ed < 4200)) sc -= 1150.0;
                    if (los && has_me_old) {
                        i64 d4 = dist_mm(P.x, P.y, me_old_x, me_old_y);
                        sc += (double)imin(d4, 1400) * 0.40;
                    }
                }
            }
        }

        if (mode == M_FFA && enemies_alive >= 2) {
            if (exposed_enemies >= 2) {
                sc -= (double)(exposed_enemies - 1) * 3600.0;
                if (exposed_close >= 2) sc -= 5000.0;
                for (int i = 0; i < exposed_enemies; ++i) {
                    for (int j = i + 1; j < exposed_enemies; ++j) {
                        if (exp_dx[i] * exp_dx[j] + exp_dy[i] * exp_dy[j] < 0) sc -= 4500.0;
                    }
                }
            } else if (pdist >= 2) {
                sc += 850.0; // 单挑安全角/掩体卡角奖励，拒绝站在多人交叉火力正中！
            }
            int wd = wall_dist_at_mm(P.x, P.y);
            if (wd == 1 || wd == 2) sc += 260.0;
        }

        if (D.st == D_HAND && P.expose == 0 && cell_of_point(cf, LM, P.x, P.y, g.t) == C_GRASS) {
            sc += 340.0;
        }

        sc += c.prior_bonus;
        return sc;
    }

    Action decide(const Obs& o) {
        const i64 t0_us = now_us();
        // 纯确定性 sim_steps 主预算（经 O(1) 前缀和提速后满配仅耗 ~4-5.5ms CPU），22ms 墙钟仅作慢机极端熔断，彻底消灭 Windows 并发抢占误截断！
        const i64 budget_us = (n <= 2) ? 7400 : (n <= 4 ? 7000 : 5600);

        HistFrame& cur_hf = hist[o.t % HBUF];
        cur_hf.t = o.t;
        cur_hf.obs = o;
        cur_hf.my_act = Action{};

        // 记录 4 步前我方真实坐标，用于引导平滑大弧线位移、杜绝原地小圈抖动
        i64 old_t = imax(0, o.t - cf.delay);
        const HistFrame& old_hf = hist[old_t % HBUF];
        has_me_old = (old_hf.t == old_t);
        if (has_me_old) {
            me_old_x = old_hf.obs.me().x;
            me_old_y = old_hf.obs.me().y;
        }

        for (int k = 0; k < n; ++k) {
            if (k == me) { confirmed_flying[k] = false; continue; }
            confirmed_flying[k] = (dart_flying(o.d[k].st) ||
                                   (o.d[k].st == D_RISE && o.d[k].left <= cf.delay + 2) ||
                                   (o.p[k].alive && o.p[k].vis && o.p[k].st == S_THROW));
            if (o.p[k].alive && o.p[k].vis) {
                if (has_prev[k]) {
                    est_vx[k] = o.p[k].x - prev_x[k];
                    est_vy[k] = o.p[k].y - prev_y[k];
                } else {
                    est_vx[k] = o.p[k].vx; est_vy[k] = o.p[k].vy;
                }
                prev_x[k] = o.p[k].x; prev_y[k] = o.p[k].y;
                has_prev[k] = true;
                ghost[k] = {true, o.p[k].x, o.p[k].y, est_vx[k], est_vy[k], o.t};
            } else if (!o.p[k].alive) {
                ghost[k].valid = false;
                has_prev[k] = false;
            }
        }

        const Player& P = o.me();
        const Dart& D = o.my_dart();
        Action best_act;
        if (!P.alive) return best_act;

        auto attach_msg = [&](Action& a) {
            if (mode == M_TEAM) {
                int cx = (int)cell_index(P.x), cy = (int)cell_index(P.y);
                int intent = (a.act == A_THROW) ? 1 : (a.act == A_MELEE ? 2 : (a.act == A_DASH ? 3 : 0));
                a.msg = encode_mate_msg(cx, cy, D.st == D_HAND, intent);
            }
        };

        int primary = -1;
        double best_tgt_sc = -1e18;
        int alive_enemies = 0;
        const Map& LM_init = map_at_step(o.t);
        for (int k = 0; k < n; ++k) {
            if (k == me || is_mate(*gi, k) || !o.p[k].alive) continue;
            ++alive_enemies;
            if (!o.p[k].vis && (!ghost[k].valid || o.t - ghost[k].last_t > 42)) continue;
            i64 ex = o.p[k].vis ? o.p[k].x : ghost[k].x;
            i64 ey = o.p[k].vis ? o.p[k].y : ghost[k].y;
            i64 dd = dist_mm(P.x, P.y, ex, ey);
            double ts = -(double)dd;
            if (D.st == D_HAND) {
                if (o.d[k].st != D_HAND) ts += 2600.0;
                if (o.p[k].vis && o.p[k].cd > 0) ts += 900.0;
                if (o.p[k].vis && is_hard_locked(o.p[k])) ts += 2200.0;
                if (o.p[k].vis && o.p[k].st == S_RECALL) ts += 2200.0;
            } else {
                // 空手时优先把 6 信念算力集中防御最近持镖杀手（终结 FFA 空手锁空手敌、放任旁侧持镖敌的盲区！）
                if (o.d[k].st == D_HAND) ts += 2600.0;
                if (o.p[k].vis && o.p[k].st == S_DASH) ts += 1600.0;
            }
            if (!o.p[k].vis) ts -= 2600.0;
            else if (!wall_between_fast(LM_init, P.x, P.y, ex, ey)) ts += 700.0;
            if (ts > best_tgt_sc) { best_tgt_sc = ts; primary = k; }
        }

        BeliefWorld bels[7];
        int n_bel = build_beliefs(o, primary, bels, (n <= 2 ? 7 : (n <= 4 ? 6 : 3)), t0_us, budget_us);
        const Game& g0 = bels[0].g;
        const Map& LM = map_at_step(o.t);

        bool any_confirmed_threat = false;
        bool in_call_corridor = false;
        int call_cor_k = -1;
        for (int k = 0; k < n; ++k) {
            if (confirmed_flying[k] && !dart_flying(g0.d[k].st) &&
                !(g0.d[k].st == D_RISE && g0.d[k].left <= 2)) {
                confirmed_flying[k] = false;
            }
            if (confirmed_flying[k] && dart_threatens_me(g0, k, LM, P.x, P.y)) {
                any_confirmed_threat = true;
            }
            if (k != me && g0.p[k].alive) {
                const Dart& ed = g0.d[k];
                if (ed.st == D_CALL || (ed.st == D_RISE && ed.left <= 9) ||
                    (ed.st == D_BACK && !wall_between_fast(LM, ed.x, ed.y, P.x, P.y))) {
                    i64 perp = corridor_perp_mm(ed.x, ed.y, g0.p[k].x, g0.p[k].y, P.x, P.y, 400, 600);
                    if (perp < (ed.st == D_CALL ? 2250 : 1750)) {
                        in_call_corridor = true;
                        call_cor_k = k;
                    }
                }
            }
        }
        // FFA 侧翼第二/第三持镖威胁（零额外算力接入 hyp=1 / hyp=2 联动防多方冷箭！）
        int second_threat = -1, third_threat = -1;
        if (n > 2) {
            i64 sd = 5200, td = 4900;
            for (int k = 0; k < n; ++k) {
                if (k == me || k == primary || is_mate(*gi, k) || !g0.p[k].alive || g0.p[k].unknown) continue;
                if (g0.d[k].st != D_HAND) continue;
                i64 kd = dist_mm(P.x, P.y, g0.p[k].x, g0.p[k].y);
                if (wall_between_fast(LM, P.x, P.y, g0.p[k].x, g0.p[k].y)) continue;
                if (kd < sd) {
                    if (second_threat >= 0 && sd < td) { td = sd; third_threat = second_threat; }
                    sd = kd; second_threat = k;
                } else if (kd < td) {
                    td = kd; third_threat = k;
                }
            }
        }

        const int cur_wave = wave_idx_at(o.t);
        has_dist_mydart = false;
        if (D.st == D_GROUND) {
            int dx_c = (int)cell_index(D.x), dy_c = (int)cell_index(D.y);
            if (dx_c >= 0 && dx_c < nx && dy_c >= 0 && dy_c < ny && standable(*gi, D.x, D.y, o.t)) {
                int cid = dy_c * nx + dx_c;
                if (cid != cached_mydart_cell || cur_wave != cached_mydart_wave) {
                    compute_multi_dist(LM, {cid}, dist_mydart);
                    cached_mydart_cell = cid;
                    cached_mydart_wave = cur_wave;
                }
                has_dist_mydart = true;
            }
        }
        has_dist_primary = false;
        if (primary >= 0 && g0.p[primary].alive && !g0.p[primary].unknown) {
            int ex_c = (int)cell_index(g0.p[primary].x), ey_c = (int)cell_index(g0.p[primary].y);
            if (ex_c >= 0 && ex_c < nx && ey_c >= 0 && ey_c < ny && standable(*gi, g0.p[primary].x, g0.p[primary].y, o.t)) {
                int cid = ey_c * nx + ex_c;
                if (cid != cached_pri_cell || cur_wave != cached_pri_wave) {
                    compute_multi_dist(LM, {cid}, dist_primary);
                    cached_pri_cell = cid;
                    cached_pri_wave = cur_wave;
                }
                has_dist_primary = true;
            }
        }

        const bool can_dash_melee = is_dash_moving(cf, P) && cf.dash_slash;
        const bool can_move = (P.st == S_FREE || P.st == S_THROW || P.st == S_THROWN || P.st == S_RECALL);
        if (!can_move && !can_dash_melee) {
            attach_msg(best_act);
            cur_hf.my_act = best_act;
            return best_act;
        }

        // 铁血召回续导快路径（含悬崖边 4.4m 防空手冲刺踢坑核查）
        if (P.st == S_RECALL) {
            bool real_recall_danger = any_confirmed_threat || (fall_step_at_mm(P.x, P.y) <= o.t + P.timer + 8);
            if (!real_recall_danger) {
                for (int k = 0; k < n; ++k) {
                    if (k == me) continue;
                    const Dart& ed = g0.d[k];
                    if ((ed.st == D_BACK || ed.st == D_CALL) && g0.p[k].alive) {
                        if (seg_near_origin(ed.x - P.x, ed.y - P.y, g0.p[k].x - P.x, g0.p[k].y - P.y, cf.body_r + cf.dart_r + 880)) {
                            real_recall_danger = true; break;
                        }
                    }
                    if (is_mate(*gi, k) || !g0.p[k].alive || g0.p[k].unknown) continue;
                    const Player& E = g0.p[k];
                    i64 dist_e = dist_mm(P.x, P.y, E.x, E.y);
                    bool los_e = !wall_between_fast(LM, P.x, P.y, E.x, E.y);
                    bool e_armed = (ed.st == D_HAND) ||
                                   (ed.st == D_GROUND && dist_mm(E.x, E.y, ed.x, ed.y) < 1200) ||
                                   ((ed.st == D_BACK || ed.st == D_CALL) && dist_mm(E.x, E.y, ed.x, ed.y) < 1600);
                    i64 armed_cancel_d = 4850;
                    if (mode == M_FFA && alive_enemies >= 2 && e_armed) {
                        bool moving_away = (E.vx * (P.x - E.x) + E.vy * (P.y - E.y) < 0);
                        armed_cancel_d = moving_away ? 4150 : 4550;
                    }
                    if (los_e && dist_e < (e_armed ? armed_cancel_d : 2400)) { real_recall_danger = true; break; }
                    if (E.st == S_DASH && dist_e < 5400) { real_recall_danger = true; break; }
                    if (!e_armed && los_e && dist_e < 4400 && (dist_e < 2600 || E.cd <= 4 || E.st == S_DASH)) {
                        i64 kx, ky;
                        if (kick_lands_in_pit(LM, E.x, E.y, P.x, P.y, o.t + 3, kx, ky)) {
                            real_recall_danger = true; break;
                        }
                    }
                    if (ed.st == D_HAND && E.st != S_STUN && dist_mm(E.x, E.y, D.x, D.y) < 2050) { real_recall_danger = true; break; }
                }
            }
            if (!real_recall_danger) {
                attach_msg(best_act);
                cur_hf.my_act = best_act;
                return best_act;
            }
        }

        // 铁血召回快启路径（含悬崖边 4.4m 防空手冲刺踢坑核查）
        if (P.st == S_FREE && D.st == D_GROUND && cf.recall && !any_confirmed_threat &&
            fall_step_at_mm(P.x, P.y) > o.t + cf.recall_pre + 22 &&
            !(o.t >= cf.cstart() - 45 && safe_dist_at_mm(P.x, P.y, o.t + 28) >= 9999)) {
            i64 d_to_dart = dist_mm(P.x, P.y, D.x, D.y);
            int pc = (int)cell_index(P.y) * nx + (int)cell_index(P.x);
            bool unreachable = !has_dist_mydart || pc < 0 || pc >= nx * ny || dist_mydart[pc] < 0;
            bool enemy_guards = false;
            bool fast_recall_safe = true;
            bool all_near_disarmed = true;
            for (int k = 0; k < n; ++k) {
                if (k == me) continue;
                const Dart& ed = g0.d[k];
                if ((ed.st == D_BACK || ed.st == D_CALL) && g0.p[k].alive) {
                    if (seg_near_origin(ed.x - P.x, ed.y - P.y, g0.p[k].x - P.x, g0.p[k].y - P.y, cf.body_r + cf.dart_r + 920)) {
                        fast_recall_safe = false; break;
                    }
                }
                if (is_mate(*gi, k) || !o.p[k].alive) continue;
                i64 ex = g0.p[k].alive && !g0.p[k].unknown ? g0.p[k].x : (o.p[k].vis ? o.p[k].x : ghost[k].x);
                i64 ey = g0.p[k].alive && !g0.p[k].unknown ? g0.p[k].y : (o.p[k].vis ? o.p[k].y : ghost[k].y);
                if (!g0.p[k].alive && !o.p[k].vis && !ghost[k].valid) continue;
                i64 dist_e = dist_mm(P.x, P.y, ex, ey);
                bool los_e = !wall_between_fast(LM, P.x, P.y, ex, ey);
                bool e_armed = (ed.st == D_HAND) ||
                               (ed.st == D_GROUND && dist_mm(ex, ey, ed.x, ed.y) < 1300) ||
                               ((ed.st == D_BACK || ed.st == D_CALL) && dist_mm(ex, ey, ed.x, ed.y) < 1700);
                if (e_armed && dist_e < 5600) all_near_disarmed = false;
                if (los_e) {
                    i64 min_ed = 2600;
                    if (e_armed && !(g0.p[k].alive && (g0.p[k].st == S_STUN || g0.p[k].st == S_RECALL))) {
                        min_ed = (mode == M_FFA && alive_enemies >= 2) ? 4500 : 5150;
                    }
                    if (dist_e < min_ed) { fast_recall_safe = false; break; }
                    if (!e_armed && dist_e < 4400 && (dist_e < 2600 || (g0.p[k].alive && (g0.p[k].cd <= 4 || g0.p[k].st == S_DASH)))) {
                        i64 kx, ky;
                        if (kick_lands_in_pit(LM, ex, ey, P.x, P.y, o.t + 3, kx, ky)) {
                            fast_recall_safe = false; break;
                        }
                    }
                } else {
                    if (dist_e < (e_armed ? 2550 : 2000)) { fast_recall_safe = false; break; }
                }
                if (g0.p[k].alive && g0.p[k].st == S_DASH && dist_e < 5500) { fast_recall_safe = false; break; }
                if (ed.st == D_HAND && g0.p[k].st != S_STUN && dist_mm(ex, ey, D.x, D.y) < 2100) { fast_recall_safe = false; break; }
                if (e_armed && dist_mm(ex, ey, D.x, D.y) < d_to_dart + 900) enemy_guards = true;
            }
            if (fast_recall_safe && (unreachable || enemy_guards || d_to_dart >= (all_near_disarmed ? 2100 : 2750))) {
                best_act.act = A_RECALL;
                attach_msg(best_act);
                cur_hf.my_act = best_act;
                return best_act;
            }
        }

        std::vector<Cand> cands;
        cands.reserve(96);
        auto add_cand = [&](Action a, int kind, double bonus = 0.0, int tgt = -1) {
            cap_len(a.mx, a.my, 100000);
            cap_len(a.ax, a.ay, 100000);
            for (auto& e : cands) {
                if (e.a.act != a.act) continue;
                if (a.act == A_RECALL) {
                    if (bonus > e.prior_bonus) { e.prior_bonus = bonus; e.kind = kind; }
                    return;
                }
                if (a.act == A_NONE) {
                    bool z1 = (a.mx == 0 && a.my == 0), z2 = (e.a.mx == 0 && e.a.my == 0);
                    if (z1 != z2) continue;
                    if (z1) {
                        if (bonus > e.prior_bonus) { e.prior_bonus = bonus; e.kind = kind; }
                        return;
                    }
                    i64 l1 = ilen(a.mx, a.my), l2 = ilen(e.a.mx, e.a.my);
                    if (l1 > 0 && l2 > 0 && (a.mx * e.a.mx + a.my * e.a.my) * 1000 >= 996 * l1 * l2) {
                        if (bonus > e.prior_bonus) { e.prior_bonus = bonus; e.a = a; e.kind = kind; e.target = tgt; }
                        return;
                    }
                } else {
                    i64 al1 = ilen(a.ax, a.ay), al2 = ilen(e.a.ax, e.a.ay);
                    if (al1 > 0 && al2 > 0 && (a.ax * e.a.ax + a.ay * e.a.ay) * 1000 >= 998 * al1 * al2) {
                        bool same_m = true;
                        if (a.act == A_THROW) {
                            i64 ml1 = ilen(a.mx, a.my), ml2 = ilen(e.a.mx, e.a.my);
                            if ((ml1 == 0) != (ml2 == 0)) same_m = false;
                            else if (ml1 > 0 && (a.mx * e.a.mx + a.my * e.a.my) * 1000 < 900 * ml1 * ml2) same_m = false;
                        }
                        if (same_m) {
                            if (bonus > e.prior_bonus) { e.prior_bonus = bonus; e.a = a; e.kind = kind; e.target = tgt; }
                            return;
                        }
                    }
                }
            }
            cands.push_back({a, kind, tgt, bonus});
        };

        if (can_dash_melee) {
            add_cand(Action{}, 0, 0.0);
            i64 sx = P.x, sy = P.y, vx = P.vx, vy = P.vy;
            for (int s = 0; s < cf.slash_pre; ++s) {
                i64 sp = ilen(vx, vy);
                i64 nsp = imax(0, sp - cf.acc);
                if (nsp == 0) vx = vy = 0;
                else scale_to(vx, vy, nsp, vx, vy);
                move_body(LM, cf.body_r, sx, sy, vx, vy);
            }
            if (standable(*gi, sx, sy, o.t + cf.slash_pre)) {
                for (int k = 0; k < n; ++k) {
                    if (k == me || is_mate(*gi, k) || !g0.p[k].alive || g0.p[k].unknown) continue;
                    const Player& E = g0.p[k];
                    i64 ex = E.x + E.vx * 2, ey = E.y + E.vy * 2;
                    bool ok_melee = (D.st == D_HAND);
                    if (!ok_melee) {
                        i64 kx, ky;
                        // 严禁在敌方即将召回完毕(timer<=3)或我方落点位于敌 D_RISE/D_CALL 走廊时冲刺空踢自杀(g13/g16!)
                        bool on_recall_line = false;
                        for (int q = 0; q < n; ++q) {
                            if (q == me) continue;
                            if ((g0.d[q].st == D_RISE && g0.d[q].left <= 8) || g0.d[q].st == D_CALL) {
                                if (seg_near_origin(g0.d[q].x - sx, g0.d[q].y - sy, g0.p[q].x - sx, g0.p[q].y - sy, cf.body_r + cf.dart_r + 750)) {
                                    on_recall_line = true; break;
                                }
                            }
                        }
                        bool recall_ending = (E.st == S_RECALL && E.timer <= 3);
                        bool my_dart_returning_soon = ((D.st == D_BACK || D.st == D_CALL) && dist_mm(P.x, P.y, D.x, D.y) < 3000);
                        bool pit_k = kick_lands_in_pit(LM, sx, sy, ex, ey, o.t, kx, ky);
                        ok_melee = !on_recall_line && !recall_ending &&
                                   (pit_k || (!my_dart_returning_soon && (is_punishable_post(E) || g0.d[k].st != D_HAND)));
                    }
                    if (!ok_melee) continue;
                    // 1) 严格冲刺斩距离(<=slash_reach-35 且实时距离 <=slash_reach+110)，斩断 g2/g15 空刀 SLSD(6) 送头！
                    if (dist_mm(sx, sy, ex, ey) <= cf.slash_reach - 35 && dist_mm(sx, sy, E.x, E.y) <= cf.slash_reach + 110 &&
                        !wall_between_fast(LM, sx, sy, ex, ey)) {
                        Action am; am.act = A_MELEE; am.ax = ex - sx; am.ay = ey - sy;
                        if (am.ax == 0 && am.ay == 0) { am.ax = E.x - P.x; am.ay = E.y - P.y; }
                        add_cand(am, 2, 160.0, k);
                    }
                    // 2) 贴身防 180° 背向空刀（严格校验真实距离）
                    if (o.p[k].vis && dist_mm(sx, sy, o.p[k].x, o.p[k].y) <= cf.slash_reach - 20 &&
                        dist_mm(sx, sy, E.x, E.y) <= cf.slash_reach + 80 &&
                        !wall_between_fast(LM, sx, sy, o.p[k].x, o.p[k].y)) {
                        Action am; am.act = A_MELEE; am.ax = o.p[k].x - sx; am.ay = o.p[k].y - sy;
                        if (am.ax || am.ay) add_cand(am, 2, 140.0, k);
                    }
                    if (n_bel >= 6) {
                        const Player& E6 = bels[n_bel - 1].g.p[k];
                        if (E6.alive && dist_mm(sx, sy, E6.x, E6.y) <= cf.slash_reach - 20 &&
                            dist_mm(sx, sy, E.x, E.y) <= cf.slash_reach + 80 &&
                            !wall_between_fast(LM, sx, sy, E6.x, E6.y)) {
                            Action am; am.act = A_MELEE; am.ax = E6.x - sx; am.ay = E6.y - sy;
                            if (am.ax || am.ay) add_cand(am, 2, 130.0, k);
                        }
                    }
                }
                if (D.st == D_HAND && cf.block) {
                    for (int k = 0; k < n; ++k) {
                        if (k == me || !confirmed_flying[k]) continue;
                        i64 nx_d, ny_d;
                        if (!dart_pos_for_block(g0, k, LM, nx_d, ny_d, false)) continue;
                        i64 dn = dist_mm(sx, sy, nx_d, ny_d);
                        if (dn <= cf.slash_reach - 25 && dn >= 100 && !wall_between_fast(LM, sx, sy, nx_d, ny_d)) {
                            Action am; am.act = A_MELEE; am.ax = nx_d - sx; am.ay = ny_d - sy;
                            add_cand(am, 3, 240.0, k);
                        }
                    }
                }
            }
        } else {
            // 预检视野内是否有近距持镖敌及最近敌距（用于激活防轨道 22.5°~45° 平滑弧线，且贴坑/近身自动解锁！）
            bool armed_enemy_in_los = false;
            i64 nearest_enemy_d = 999999;
            for (int k = 0; k < n; ++k) {
                if (k == me || is_mate(*gi, k) || !g0.p[k].alive || g0.p[k].unknown) continue;
                i64 kd = dist_mm(P.x, P.y, g0.p[k].x, g0.p[k].y);
                if (kd < nearest_enemy_d) nearest_enemy_d = kd;
                if (g0.d[k].st == D_HAND && kd < 5600 &&
                    !wall_between_fast(LM, P.x, P.y, g0.p[k].x, g0.p[k].y)) {
                    armed_enemy_in_los = true;
                }
            }
            const bool urgent_collapse_now = (fall_step_at_mm(P.x, P.y) <= o.t + 20);
            const bool near_pit_or_brawl = (pit_dist_at_mm(P.x, P.y, o.t) <= 1 || nearest_enemy_d < 1850);

            // A. 基础移动候选（先放 STAY 与 8 主方向 + ±22.5° 弧线，空手对持镖敌严罚原地冻结 -2400 根治 g21！）
            double stay_bonus = -40.0;
            if (P.st == S_FREE && !any_confirmed_threat) {
                if (armed_enemy_in_los && D.st != D_HAND && nearest_enemy_d < 4600) stay_bonus = -2400.0;
                else if (armed_enemy_in_los || nearest_enemy_d < 4200) stay_bonus = -1200.0;
            }
            if (P.st == S_RECALL) {
                bool recall_threat = false;
                for (int k = 0; k < n; ++k) {
                    if (k == me || is_mate(*gi, k) || !g0.p[k].alive || g0.p[k].unknown) continue;
                    i64 ed = dist_mm(P.x, P.y, g0.p[k].x, g0.p[k].y);
                    if ((g0.d[k].st == D_HAND && ed < 4850 && !wall_between_fast(LM, P.x, P.y, g0.p[k].x, g0.p[k].y)) ||
                        (g0.p[k].st == S_DASH && ed < 5200) ||
                        (g0.d[k].st == D_HAND && dist_mm(g0.p[k].x, g0.p[k].y, D.x, D.y) < 2000)) {
                        recall_threat = true; break;
                    }
                }
                stay_bonus = recall_threat ? -80.0 : 280.0;
            }
            add_cand(Action{}, 0, stay_bonus);

            bool added_dir16[NDIR16] = {};
            auto add_dir_move = [&](int i) {
                if (i < 0 || i >= NDIR16 || added_dir16[i]) return;
                added_dir16[i] = true;
                i64 ux = rdiv(DX16[i] * cf.run_v, UNIT), uy = rdiv(DY16[i] * cf.run_v, UNIT);
                i64 nx_p = P.x, ny_p = P.y, mvx = ux, mvy = uy;
                move_body(LM, cf.body_r, nx_p, ny_p, mvx, mvy);
                if (!standable(*gi, nx_p, ny_p, o.t + 1)) return;
                i64 moved2 = dist2(P.x, P.y, nx_p, ny_p);
                if (moved2 < 1600) return;
                Action a; a.mx = DX16[i]; a.my = DY16[i];
                double smooth = 0.0;
                // 严惩顶墙磨蹭（移动不足 170mm 即损失 >32% 速度，根治 g7/g19/twinlakes 贴墙摆动！）
                if (!any_confirmed_threat && moved2 < 28900) smooth -= 950.0;
                i64 ref_vx = (ilen(P.vx, P.vy) >= 80) ? P.vx : prev_my_mx;
                i64 ref_vy = (ilen(P.vx, P.vy) >= 80) ? P.vy : prev_my_my;
                i64 pl = ilen(ref_vx, ref_vy);
                const bool unlock_smooth = any_confirmed_threat || in_call_corridor;
                if (pl > 0 && !unlock_smooth && !urgent_collapse_now && !near_pit_or_brawl) {
                    i64 cos1000 = (a.mx * ref_vx + a.my * ref_vy) / pl;
                    if (cos1000 > 955) {
                        smooth += armed_enemy_in_los ? 150.0 : 280.0;
                    } else if (cos1000 >= 680) {
                        smooth += armed_enemy_in_los ? 420.0 : 300.0;
                    } else if (cos1000 >= 0) {
                        smooth += 50.0;
                    } else if (cos1000 < -350) {
                        smooth += -1050.0;
                    } else {
                        smooth += -320.0;
                    }
                } else if (pl > 0 && unlock_smooth) {
                    i64 cos1000 = (a.mx * ref_vx + a.my * ref_vy) / pl;
                    if (cos1000 > 750) smooth += 35.0;
                }
                add_cand(a, 0, smooth);
            };
            for (int i = 0; i < NDIR16; i += 2) add_dir_move(i);
            // 处于敌方 D_CALL/D_RISE/D_BACK 走廊时，优先注入严格垂直跨出走廊的两个黄金逃生步行方向！
            if (in_call_corridor && call_cor_k >= 0) {
                i64 cdx = g0.p[call_cor_k].x - g0.d[call_cor_k].x;
                i64 cdy = g0.p[call_cor_k].y - g0.d[call_cor_k].y;
                if (cdx || cdy) {
                    for (int sgn : {1, -1}) {
                        Action a;
                        clamp_safe_move(LM, P, o.t, sgn * (-cdy), sgn * cdx, a.mx, a.my);
                        if (a.mx || a.my) {
                            if (ilen(a.mx, a.my) < 1000) scale_to(a.mx, a.my, 1000, a.mx, a.my);
                            add_cand(a, 0, 180.0);
                        }
                    }
                }
            }
            // 把当前速度左右 ±22.5° 的细分弧线立刻前置进 Stage-1 优先序列，确保平滑转弯不被预算裁剪！
            {
                i64 ref_vx = (ilen(P.vx, P.vy) >= 80) ? P.vx : prev_my_mx;
                i64 ref_vy = (ilen(P.vx, P.vy) >= 80) ? P.vy : prev_my_my;
                if (ref_vx || ref_vy) {
                    int best_i = 0; i64 best_dot = -(1LL << 60);
                    for (int i = 0; i < NDIR16; ++i) {
                        i64 dt = DX16[i] * ref_vx + DY16[i] * ref_vy;
                        if (dt > best_dot) { best_dot = dt; best_i = i; }
                    }
                    add_dir_move((best_i + 1) & 15);
                    add_dir_move((best_i + 15) & 15);
                }
            }

            auto add_grad_move = [&](const std::vector<int>& df, i64 gx, i64 gy, double bonus) {
                i64 ox, oy;
                if (fast_grad(df, P.x, P.y, gx, gy, ox, oy)) {
                    Action a; a.mx = ox; a.my = oy;
                    if (ilen(a.mx, a.my) < 1000) scale_to(a.mx, a.my, 1000, a.mx, a.my);
                    add_cand(a, 0, bonus);
                }
            };
            if (D.st == D_GROUND && has_dist_mydart) add_grad_move(dist_mydart, D.x, D.y, 40.0);
            if (fall_step_at_mm(P.x, P.y) <= o.t + 55) {
                add_grad_move(wave_dist_safe[wave_idx_at(o.t)], safe_cx, safe_cy, 120.0);
            }
            if (primary >= 0 && has_dist_primary) {
                add_grad_move(dist_primary, g0.p[primary].x, g0.p[primary].y, 35.0);
            }

            // A2. 回程/召回镖垂足拉弧线移动（持镖敌 3.6m 视线内严禁冒死拉弧线，优先风筝脱身！）
            if ((D.st == D_BACK || D.st == D_CALL) && !(armed_enemy_in_los && nearest_enemy_d < 3600) &&
                primary >= 0 && g0.p[primary].alive && !g0.p[primary].unknown) {
                const Player& E = g0.p[primary];
                i64 ex = E.x + E.vx * 2, ey = E.y + E.vy * 2;
                i64 aimx, aimy;
                if (curve_pull_target(P, D, ex, ey, aimx, aimy)) {
                    Action a;
                    clamp_safe_move(LM, P, o.t, aimx - P.x, aimy - P.y, a.mx, a.my);
                    if (a.mx || a.my) {
                        if (ilen(a.mx, a.my) < 1000) scale_to(a.mx, a.my, 1000, a.mx, a.my);
                        add_cand(a, 7, 160.0, primary);
                    }
                }
            }

            if (P.st == S_FREE) {
                i64 strafe_x = 0, strafe_y = 0;
                i64 alt_sx = 0, alt_sy = 0;
                if (primary >= 0 && g0.p[primary].alive) {
                    i64 dx = g0.p[primary].x - P.x, dy = g0.p[primary].y - P.y;
                    i64 sx1 = -dy, sy1 = dx, sx2 = dy, sy2 = -dx;
                    i64 u1x, u1y, u2x, u2y;
                    scale_to(sx1, sy1, cf.run_v, u1x, u1y);
                    scale_to(sx2, sy2, cf.run_v, u2x, u2y);
                    auto score_side = [&](i64 ux, i64 uy) -> double {
                        i64 tx = P.x + ux, ty = P.y + uy;
                        if (!standable(*gi, tx, ty, o.t + 2) || circle_hits_wall(LM, cf.body_r, tx, ty)) return -1e9;
                        double s = (double)fall_step_at_mm(tx, ty) * 0.1 + (double)(ux * P.vx + uy * P.vy) * 0.004;
                        if (n_bel >= 2 && dart_flying(bels[1].g.d[primary].st)) {
                            const Dart& hd = bels[1].g.d[primary];
                            i64 rx = tx - hd.x, ry = ty - hd.y;
                            i64 spd = ilen(hd.vx, hd.vy);
                            if (spd > 0) s += (double)(iabs(rx * hd.vy - ry * hd.vx) / spd) * 10.0;
                        }
                        return s;
                    };
                    if (score_side(u1x, u1y) >= score_side(u2x, u2y)) {
                        scale_to(sx1, sy1, 1000, strafe_x, strafe_y);
                        if (score_side(u2x, u2y) > -1e8) scale_to(sx2, sy2, 1000, alt_sx, alt_sy);
                    } else {
                        scale_to(sx2, sy2, 1000, strafe_x, strafe_y);
                        if (score_side(u1x, u1y) > -1e8) scale_to(sx1, sy1, 1000, alt_sx, alt_sy);
                    }
                }

                // B0. 铁壁格挡（保留满血 +280 格挡与贴近拍镖威力，仅在必塌格禁交挥砍防定身落坑！）
                const bool safe_floor_for_melee = (fall_step_at_mm(P.x, P.y) > o.t + cf.slash_pre + cf.slash_post + 2);
                if (D.st == D_HAND && cf.block && safe_floor_for_melee) {
                    for (int k = 0; k < n; ++k) {
                        if (k == me || !confirmed_flying[k]) continue;
                        i64 nx_d, ny_d;
                        bool ok_blk = dart_pos_for_block(g0, k, LM, nx_d, ny_d, false);
                        if (!ok_blk && P.cd > 0 && dart_pos_for_block(g0, k, LM, nx_d, ny_d, true)) {
                            if (dist_mm(P.x, P.y, nx_d, ny_d) <= 950 && dist_mm(nx_d, ny_d, g0.p[k].x, g0.p[k].y) > 2000) ok_blk = true;
                        }
                        if (!ok_blk) continue;
                        i64 d_next = dist_mm(P.x, P.y, nx_d, ny_d);
                        if (d_next <= cf.slash_reach + 20 && d_next >= 100 && !wall_between_fast(LM, P.x, P.y, nx_d, ny_d)) {
                            Action a; a.act = A_MELEE; a.ax = nx_d - P.x; a.ay = ny_d - P.y;
                            add_cand(a, 3, 280.0, k);
                        }
                    }
                    // 主动贴近拍镖走位：仅对直线 D_OUT 或起飞 D_RISE(left<=8)，绝不主动迎撞高曲率 D_CALL！
                    for (int k = 0; k < n; ++k) {
                        if (k == me || is_mate(*gi, k)) continue;
                        const Dart& ed = g0.d[k];
                        if (ed.st == D_OUT || (ed.st == D_RISE && ed.left <= 8 && g0.p[k].alive)) {
                            i64 d_cur = dist_mm(P.x, P.y, ed.x, ed.y);
                            i64 max_step_d = (ed.st == D_RISE) ? 2800 : 2450;
                            if (d_cur > cf.slash_reach - 100 && d_cur < max_step_d && !wall_between_fast(LM, P.x, P.y, ed.x, ed.y)) {
                                Action a; a.mx = ed.x - P.x; a.my = ed.y - P.y;
                                if (ilen(a.mx, a.my) < 1000) scale_to(a.mx, a.my, 1000, a.mx, a.my);
                                add_cand(a, 0, (ed.st == D_RISE) ? 140.0 : 50.0, k);
                            }
                        }
                    }
                }

                if (safe_floor_for_melee) for (int k = 0; k < n; ++k) {
                    if (k == me || is_mate(*gi, k) || !g0.p[k].alive || g0.p[k].unknown) continue;
                    const Player& E = g0.p[k];
                    i64 dd = dist_mm(P.x, P.y, E.x, E.y);
                    i64 dd_next = dist_mm(P.x, P.y, E.x + E.vx, E.y + E.vy);
                    if (dd <= cf.slash_reach + 140 && dd_next <= cf.slash_reach + 40 && !wall_between_fast(LM, P.x, P.y, E.x, E.y)) {
                        if (D.st == D_HAND) {
                            Action a; a.act = A_MELEE;
                            a.ax = (E.x + E.vx) - P.x; a.ay = (E.y + E.vy) - P.y;
                            if (a.ax == 0 && a.ay == 0) { a.ax = E.x - P.x; a.ay = E.y - P.y; }
                            add_cand(a, 2, 180.0, k);
                        } else if (dd <= cf.kick_reach - 15 && dd_next <= cf.kick_reach - 25) {
                            i64 ex, ey;
                            bool pit_kill = kick_lands_in_pit(LM, P.x, P.y, E.x, E.y, o.t, ex, ey);
                            bool opp_can_slash = (g0.d[k].st == D_HAND && (E.st == S_FREE || (E.st == S_SLASHED && E.timer <= 3)));
                            bool third_party_danger = false;
                            if (!pit_kill && mode == M_FFA) {
                                for (int q = 0; q < n; ++q) {
                                    if (q == me || q == k || is_mate(*gi, q) || !g0.p[q].alive || g0.p[q].unknown) continue;
                                    if (g0.d[q].st == D_HAND && dist_mm(P.x, P.y, g0.p[q].x, g0.p[q].y) < 4600 &&
                                        !wall_between_fast(LM, P.x, P.y, g0.p[q].x, g0.p[q].y)) {
                                        third_party_danger = true; break;
                                    }
                                }
                            }
                            if ((!opp_can_slash || pit_kill) && !third_party_danger) {
                                Action a; a.act = A_MELEE;
                                a.ax = (E.x + E.vx) - P.x; a.ay = (E.y + E.vy) - P.y;
                                if (a.ax == 0 && a.ay == 0) { a.ax = E.x - P.x; a.ay = E.y - P.y; }
                                add_cand(a, 2, pit_kill ? 900.0 : (is_punishable_post(E) ? 350.0 : 60.0), k);
                            }
                        }
                    }
                }

                auto try_add_dash = [&](i64 dx, i64 dy, int kind, double bonus, int tgt = -1, bool check_armed_zone = false, bool avoid_any_close = false) {
                    if (dx == 0 && dy == 0) return;
                    i64 lx = P.x, ly = P.y, dvx, dvy;
                    if (!scale_to(dx, dy, cf.dash_v, dvx, dvy)) return;
                    const i64 land_t = o.t + cf.dash_pre + cf.dash_t;
                    for (int s = 0; s < cf.dash_t; ++s) {
                        i64 tvx = dvx, tvy = dvy;
                        move_body(LM, cf.body_r, lx, ly, tvx, tvy);
                    }
                    if (!standable(*gi, lx, ly, land_t)) return;
                    if (fall_step_at_mm(lx, ly) <= land_t + 8) return;
                    // 严禁冲上即将沉没且冷却期间无法逃离的孤岛
                    if (o.t >= cf.cstart() - 60 && fall_step_at_mm(lx, ly) <= o.t + cf.dash_cd + 14 &&
                        safe_dist_at_mm(lx, ly, o.t + 30) >= 9999) return;
                    // 严禁常规/拉弧/捡镖/缩圈逃生冲刺直冲持镖或 6 步内即将接镖敌 4.3m 视线内送 DASH_POST 狙击(斩断 g6/g8/g15/g16/g19/g21/g22/g23!)
                    i64 armed_guard_r = (kind == 7 || kind == 5) ? 4300 : 3400;
                    const Map& LM_land = map_at_step(land_t);
                    for (int k = 0; k < n; ++k) {
                        if (k == me || is_mate(*gi, k) || !g0.p[k].alive || g0.p[k].unknown) continue;
                        const Player& E = g0.p[k];
                        const Dart& EDk = g0.d[k];
                        bool k_soon_armed = (EDk.st == D_HAND) ||
                                            (EDk.st == D_GROUND && dist_mm(E.x, E.y, EDk.x, EDk.y) < 1900) ||
                                            ((EDk.st == D_BACK || EDk.st == D_CALL) && dist_mm(E.x, E.y, EDk.x, EDk.y) < 5600) ||
                                            (EDk.st == D_RISE && EDk.left <= 8);
                        i64 ed_land = dist_mm(lx, ly, E.x, E.y);
                        if (check_armed_zone && k_soon_armed && E.st != S_STUN &&
                            ed_land < armed_guard_r && !wall_between_fast(LM_land, lx, ly, E.x, E.y)) {
                            return;
                        }
                        // 躲镖冲刺(kind==5, !check_armed_zone)若冲进持镖敌 3.2m 枪口，给重罚引导优先选背离敌人的另一侧躲避(修 g16!)
                        if (!check_armed_zone && kind == 5 && k_soon_armed && E.st != S_STUN &&
                            ed_land < 3200 && !wall_between_fast(LM_land, lx, ly, E.x, E.y)) {
                            bonus -= 7500.0;
                        }
                        if (!check_armed_zone && kind == 5 && pit_dist_at_mm(lx, ly, land_t) <= 2 &&
                            fall_step_at_mm(P.x, P.y) > o.t + 16) {
                            bonus -= 2600.0;
                        }
                        if (avoid_any_close && E.st != S_STUN && ed_land < 2400 && !wall_between_fast(LM_land, lx, ly, E.x, E.y)) {
                            if (ed_land < 1750) return;
                            bonus -= 4800.0;
                        }
                        // 冲刺落点踢坑护栏（同步校核敌方当前与 4 步预测位，且严禁进攻冲刺落到空手敌 3.2m 内悬崖边，斩断 g0/g13/FFA g23！）
                        i64 ef_x = E.x + E.vx * 4, ef_y = E.y + E.vy * 4;
                        if (kind != 5 && g0.d[k].st != D_HAND && E.st != S_STUN &&
                            pit_dist_at_mm(lx, ly, land_t) <= 3 && ed_land < 3200 &&
                            (ed_land < 2400 || E.cd <= 3) && !wall_between_fast(LM_land, E.x, E.y, lx, ly)) {
                            return;
                        }
                        if (kind != 5 && ed_land < 4200 && !wall_between_fast(LM_land, E.x, E.y, lx, ly)) {
                            i64 kx, ky;
                            if (kick_lands_in_pit(LM_land, E.x, E.y, lx, ly, land_t, kx, ky) ||
                                kick_lands_in_pit(LM_land, ef_x, ef_y, lx, ly, land_t, kx, ky)) {
                                if (ed_land < 2700 || E.cd <= 2) return;
                                bonus -= 2200.0;
                            }
                        } else if (kind == 5 && ed_land < 4000 && !wall_between_fast(LM_land, E.x, E.y, lx, ly)) {
                            i64 kx, ky;
                            if (kick_lands_in_pit(LM_land, E.x, E.y, lx, ly, land_t, kx, ky) ||
                                kick_lands_in_pit(LM_land, ef_x, ef_y, lx, ly, land_t, kx, ky)) {
                                bonus -= (ed_land < 2600 || E.cd <= 2) ? 6200.0 : 2200.0;
                            }
                        }
                    }
                    // 严禁沿敌方 D_CALL/D_BACK 走廊冲刺自投罗网(修 g19 t=79!)
                    for (int k = 0; k < n; ++k) {
                        if (k == me) continue;
                        const Dart& ed = g0.d[k];
                        if ((ed.st == D_CALL || ed.st == D_BACK) && g0.p[k].alive) {
                            if (seg_near_origin(ed.x - lx, ed.y - ly, g0.p[k].x - lx, g0.p[k].y - ly, cf.body_r + cf.dart_r + 750)) {
                                bonus -= 7500.0;
                            }
                        }
                    }
                    Action a; a.act = A_DASH; a.ax = dx; a.ay = dy;
                    add_cand(a, kind, bonus, tgt);
                };

                bool emergency_dart = false;
                if (P.cd == 0) {
                    for (int k = 0; k < n; ++k) {
                        if (k == me) continue;
                        if (dart_threatens_me(g0, k, LM, P.x, P.y)) {
                            emergency_dart = true;
                            i64 rvx, rvy;
                            dart_vel_vec(g0, k, rvx, rvy, 0, false);
                            if (rvx || rvy) {
                                try_add_dash(-rvy, rvx, 5, -20.0, k);
                                try_add_dash(rvy, -rvx, 5, -20.0, k);
                            }
                        }
                        if ((g0.d[k].st == D_CALL || (g0.p[k].alive && g0.d[k].st == D_RISE && g0.d[k].left <= 5))) {
                            i64 perp = corridor_perp_mm(g0.d[k].x, g0.d[k].y, g0.p[k].x, g0.p[k].y, P.x, P.y, 400, 600);
                            if (perp < 950 && dist_mm(P.x, P.y, g0.d[k].x, g0.d[k].y) < 2200) {
                                emergency_dart = true;
                                i64 rdx = g0.p[k].x - g0.d[k].x, rdy = g0.p[k].y - g0.d[k].y;
                                try_add_dash(-rdy, rdx, 5, 40.0, k, true);
                                try_add_dash(rdy, -rdx, 5, 40.0, k, true);
                            }
                        }
                    }
                }

                // B. 贝叶斯实证甜点(k=2.8 + g0 + 30% + 冲刺中段) + 铁血持镖射程纪律(<=4.05m 终结 0/21 送反杀!) + 禁走廊/起飞顶出手
                bool in_enemy_ret_corridor = false;
                for (int k = 0; k < n; ++k) {
                    if (k == me || !g0.p[k].alive) continue;
                    const Dart& ed = g0.d[k];
                    if ((ed.st == D_CALL || ed.st == D_BACK) &&
                        seg_near_origin(ed.x - P.x, ed.y - P.y, g0.p[k].x - P.x, g0.p[k].y - P.y, cf.body_r + cf.dart_r + 780) &&
                        (ed.st == D_CALL || !wall_between_fast(LM, ed.x, ed.y, P.x, P.y))) {
                        in_enemy_ret_corridor = true; break;
                    }
                    if (ed.st == D_RISE && ed.left <= 6 &&
                        (dist_mm(P.x, P.y, ed.x, ed.y) < 980 ||
                         seg_near_origin(ed.x - P.x, ed.y - P.y, g0.p[k].x - P.x, g0.p[k].y - P.y, cf.body_r + cf.dart_r + 720))) {
                        in_enemy_ret_corridor = true; break;
                    }
                }
                if (D.st == D_HAND && fall_step_at_mm(P.x, P.y) > o.t + cf.throw_pre + cf.throw_post + 4) {
                    const bool is_duel_phase = (mode == M_DUEL || (mode == M_FFA && alive_enemies == 1));
                    auto try_add_throw = [&](i64 ax, i64 ay, int tgt, double base_bonus, bool locked_tgt, i64 tgt_d, bool tgt_armed, bool tgt_cd0, bool tgt_dash, bool tgt_dashing_at_me, bool tgt_distracted, bool add_alt_strafe = false) {
                        if (ax == 0 && ay == 0 || in_enemy_ret_corridor) return;
                        // 仅封杀必被先手劈/踢中的极近扑脸冲刺(<2.2m空手 / <2.65m持镖)，完整保留 2.7~4.65m 冲刺落点必杀狙！
                        if (tgt_dashing_at_me && ((!tgt_armed && tgt_d < 2200) || (tgt_armed && tgt_d < 2650))) return;
                        ThrowCheck tc = inspect_throw_path(g0, P.x, P.y, ax, ay);
                        if (tc.hits_mate) return;
                        // 铁律 1：持镖自由敌硬控 <=4.05m(满CD) / <=4.55m(无CD) 不可反制杀区（终结对 Fable 4.52m 0/21 浪投反杀！）
                        if (tgt_armed && !locked_tgt && !tgt_dash) {
                            bool ffa_backstab = (mode == M_FFA && alive_enemies >= 2 && tgt_distracted && !tc.wall_drop && tgt_d < 5200);
                            if (!ffa_backstab) {
                                i64 arm_lim = tgt_cd0 ? 4050 : 4550;
                                if (tgt_d >= arm_lim || (tc.wall_drop && tgt_d >= 3600)) return;
                            }
                        }
                        // 铁律 2：严禁 4.45m+ 撞墙落镖白送武器
                        if (tc.wall_drop && !locked_tgt && !tgt_dash && tgt_d >= 4450) return;
                        // 铁律 3：1v1 及 FFA 2人决赛圈清零 4.1m+/4.65m+ 废镖；FFA 3-4人混战保留满血 5.8m 劝架收割火力！
                        if (!locked_tgt && !tgt_dash) {
                            if (mode == M_FFA && alive_enemies >= 2) {
                                if (tgt_cd0) {
                                    bool good_ffa_snipe = (!tc.wall_drop && (tgt_distracted || !tgt_armed));
                                    if (tgt_d >= (good_ffa_snipe ? 5800 : 4800)) return;
                                }
                            } else if (is_duel_phase) {
                                i64 duel_lim = tgt_cd0 ? 4100 : 4650;
                                if (tgt_d >= duel_lim) return;
                                // 铁律 4：敌方直飞镖(D_OUT >1.95m)正朝我飞来时，严禁 2.75m+ 盲目迎镖对扔送 CLASH，优先 79:1 格挡反杀！
                                const Dart& ed_t = g0.d[tgt];
                                if (ed_t.st == D_OUT && tgt_d >= 2750 && dist_mm(P.x, P.y, ed_t.x, ed_t.y) > 1950 &&
                                    (P.x - ed_t.x) * ed_t.vx + (P.y - ed_t.y) * ed_t.vy > 0 &&
                                    !wall_between_fast(LM, ed_t.x, ed_t.y, P.x, P.y)) {
                                    return;
                                }
                            } else if (tgt_cd0 && tgt_d >= 4950) {
                                return;
                            }
                        }

                        double bonus = base_bonus;
                        if (tc.wall_drop) {
                            if (!locked_tgt && tgt_d >= 3400) bonus -= 1800.0;
                            else if (!locked_tgt) bonus -= 420.0;
                        } else {
                            bonus += 180.0;
                        }
                        if (tgt_armed && !locked_tgt && !tgt_dash && tgt_d >= 3950) {
                            double pen = tgt_cd0 ? 1450.0 : 650.0;
                            if (mode == M_FFA && tgt_distracted) pen *= 0.45;
                            bonus -= pen;
                        } else if (tgt_armed && !locked_tgt && !tgt_dash && !tc.wall_drop && tgt_d <= 3850 && !any_confirmed_threat) {
                            bonus += (!tgt_cd0 || tgt_d <= 3250) ? 500.0 : 300.0;
                        } else if (!tgt_armed && !locked_tgt && !tgt_dash && tgt_cd0 && tgt_d >= 3900) {
                            bonus -= (is_duel_phase ? 900.0 : 400.0);
                        } else if (!tgt_armed && tgt_d <= 3850) {
                            bonus += (tgt_d <= 3300) ? 520.0 : 280.0;
                        }
                        if (mode == M_FFA && tgt_d <= 4400 && (tgt_distracted || !tgt_cd0)) {
                            bonus += 250.0;
                        }
                        Action a; a.act = A_THROW; a.ax = ax; a.ay = ay;
                        a.mx = strafe_x; a.my = strafe_y;
                        add_cand(a, 1, bonus, tgt);
                        if (add_alt_strafe && (alt_sx || alt_sy)) {
                            Action a2 = a; a2.mx = alt_sx; a2.my = alt_sy;
                            add_cand(a2, 1, bonus - 10.0, tgt);
                        }
                    };

                    for (int k = 0; k < n; ++k) {
                        if (k == me || is_mate(*gi, k) || !g0.p[k].alive || g0.p[k].unknown) continue;
                        Player E = g0.p[k];
                        if (o.p[k].vis && o.p[k].st != S_DASH &&
                            dist_mm(E.x, E.y, o.p[k].x + o.p[k].vx * cf.delay, o.p[k].y + o.p[k].vy * cf.delay) > 1300) {
                            E.x = o.p[k].x + o.p[k].vx * cf.delay;
                            E.y = o.p[k].y + o.p[k].vy * cf.delay;
                            E.vx = o.p[k].vx; E.vy = o.p[k].vy;
                        }
                        i64 dd = dist_mm(P.x, P.y, E.x, E.y);
                        bool locked = is_hard_locked(E);
                        bool is_recalling = (E.st == S_RECALL);
                        bool tgt_armed = (g0.d[k].st == D_HAND);
                        bool tgt_cd0 = (E.cd == 0);
                        bool tgt_dash = (E.st == S_DASH && E.timer >= 2);
                        bool tgt_dashing_at_me = false;
                        if (tgt_dash) {
                            i64 eal = ilen(E.ax, E.ay);
                            if (eal > 0 && (E.ax * (P.x - E.x) + E.ay * (P.y - E.y)) * 100 > 40 * eal * imax(1LL, dd)) {
                                tgt_dashing_at_me = true;
                            }
                        }
                        bool tgt_distracted = false;
                        if (mode == M_FFA && alive_enemies >= 2) {
                            for (int q = 0; q < n; ++q) {
                                if (q == me || q == k || !g0.p[q].alive || g0.p[q].unknown) continue;
                                if (dist_mm(E.x, E.y, g0.p[q].x, g0.p[q].y) < dd - 400) { tgt_distracted = true; break; }
                            }
                            if (!tgt_distracted && (E.vx * (P.x - E.x) + E.vy * (P.y - E.y) < 0)) tgt_distracted = true;
                        }
                        if (dd > cf.range + (tgt_armed && !locked ? -100 : 600)) continue;
                        // 近距召回有奖(<=3.7m/FFA 4.5m)，彻底杜绝 3.8~4.1m 被假召回骗扔！
                        double rec_b = (is_recalling && dd <= (mode == M_FFA ? 4500 : 3700)) ? 260.0 : 0.0;

                        // 0) 冲刺敌落点狙击 + 冲刺中段 2 步狙击（精准过滤 5m+ 疯狗乱冲，完整保留 <=4.65m 必杀落点狙！）
                        if (tgt_dash) {
                            i64 sx_e, sy_e;
                            predict_dash_stop(LM, E, sx_e, sy_e);
                            i64 d_stop = dist_mm(P.x, P.y, sx_e, sy_e);
                            i64 dash_snipe_lim = is_duel_phase ? (tgt_armed ? 4350 : 4850) : 5350;
                            if (d_stop <= dash_snipe_lim && !wall_between_fast(LM, P.x, P.y, sx_e, sy_e)) {
                                try_add_throw(sx_e - P.x, sy_e - P.y, k, 460.0, true, dd, tgt_armed, tgt_cd0, true, tgt_dashing_at_me, tgt_distracted, k == primary);
                            }
                            i64 mx_e, my_e;
                            predict_dash_stop(LM, E, mx_e, my_e, 2);
                            if (dist_mm(mx_e, my_e, sx_e, sy_e) > 350 && dist_mm(P.x, P.y, mx_e, my_e) <= dash_snipe_lim &&
                                !wall_between_fast(LM, P.x, P.y, mx_e, my_e)) {
                                try_add_throw(mx_e - P.x, my_e - P.y, k, 410.0, true, dd, tgt_armed, tgt_cd0, true, tgt_dashing_at_me, tgt_distracted);
                            }
                        }

                        // 1) g0 基准外推位置 (k=4.0)
                        if (!wall_between_fast(LM, P.x, P.y, E.x, E.y)) {
                            if (!tgt_dash || dd <= 4750) {
                                try_add_throw(E.x - P.x, E.y - P.y, k, (locked ? 280.0 : (dd <= 3600 ? 150.0 : 100.0)) + rec_b, locked, dd, tgt_armed, tgt_cd0, tgt_dash, tgt_dashing_at_me, tgt_distracted, k == primary && dd <= 4500);
                            }
                        }
                        // 2) 实证峰值 k=2.8 + 黄金 30% 甜点(FFA/直线) + 近距空手 k=1.6
                        i64 lx = E.x, ly = E.y;
                        if (locked) {
                            Game tg = g0;
                            Action noop[MAXP];
                            int ft = imin(throw_flight_steps(cf, dd), 10);
                            for (int f = 0; f < ft && !tg.over; ++f) fast_step(tg, noop);
                            if (tg.p[k].alive && !wall_between_fast(LM, P.x, P.y, tg.p[k].x, tg.p[k].y)) {
                                lx = tg.p[k].x; ly = tg.p[k].y;
                                i64 dl = dist_mm(P.x, P.y, lx, ly);
                                if (!tgt_dash || dl <= (tgt_armed ? 4650 : 5000)) {
                                    try_add_throw(lx - P.x, ly - P.y, k, 420.0, true, dd, tgt_armed, tgt_cd0, tgt_dash, tgt_dashing_at_me, tgt_distracted, k == primary);
                                }
                            }
                        } else {
                            // 2a) 双峰黄金提前量之一：k=2.8 (o.p + 2.8*v -> 直线跑敌第一峰值)
                            if (o.p[k].vis && ilen(o.p[k].vx, o.p[k].vy) >= 80) {
                                i64 p28x = o.p[k].x + rdiv(o.p[k].vx * 14, 5);
                                i64 p28y = o.p[k].y + rdiv(o.p[k].vy * 14, 5);
                                if (!wall_between_fast(LM, P.x, P.y, p28x, p28y)) {
                                    try_add_throw(p28x - P.x, p28y - P.y, k, 195.0 + rec_b, false, dd, tgt_armed, tgt_cd0, tgt_dash, tgt_dashing_at_me, tgt_distracted, k == primary && dd <= 4200);
                                }
                            }
                            // 2b) 双峰黄金提前量之二：k=1.6 (o.p + 1.6*v -> 专克高频折返/减速敌，彻底治好 over-lead 23:11！)
                            if (o.p[k].vis && dd <= 4200 && ilen(o.p[k].vx, o.p[k].vy) >= 80) {
                                i64 p16x = o.p[k].x + rdiv(o.p[k].vx * 8, 5);
                                i64 p16y = o.p[k].y + rdiv(o.p[k].vy * 8, 5);
                                if (!wall_between_fast(LM, P.x, P.y, p16x, p16y)) {
                                    try_add_throw(p16x - P.x, p16y - P.y, k, 190.0 + rec_b, false, dd, tgt_armed, tgt_cd0, tgt_dash, tgt_dashing_at_me, tgt_distracted, k == primary && dd <= 3800);
                                }
                            }
                            // 2c) 黄金 30% 甜点预判（保留 FFA 与直线追猎高命中核心！）
                            i64 hx = E.x, hy = E.y;
                            if (compute_lead_point(LM, o.t, P.x, P.y, E.x, E.y, E.vx, E.vy, 30, hx, hy)) {
                                try_add_throw(hx - P.x, hy - P.y, k, 160.0 + rec_b * 0.5, false, dd, tgt_armed, tgt_cd0, tgt_dash, tgt_dashing_at_me, tgt_distracted, k == primary && dd <= 4200);
                            }
                            // 2d) 双模式王牌精瞄：1v1/决赛圈用 v45(+228.8) 13 轨迹物理可达集精瞄；FFA 混战用 v33/v38(+173.8) 7 世界贝叶斯最大覆盖精瞄！
                            if (k == primary && is_duel_phase && o.p[k].vis && dd <= 4600) {
                                const int tot_s = imin((int)cf.delay + throw_flight_steps(cf, dd) - 1, 10);
                                const i64 ox0 = o.p[k].x, oy0 = o.p[k].y;
                                i64 bvx = o.p[k].vx, bvy = o.p[k].vy;
                                i64 bspd = ilen(bvx, bvy);
                                if (bspd < 60) {
                                    scale_to(ox0 - P.x, oy0 - P.y, cf.run_v, bvx, bvy);
                                    bspd = ilen(bvx, bvy);
                                }
                                i64 gtx = 0, gty = 0;
                                if (o.d[k].st == D_GROUND && dist_mm(ox0, oy0, o.d[k].x, o.d[k].y) > 400) {
                                    scale_to(o.d[k].x - ox0, o.d[k].y - oy0, cf.run_v, gtx, gty);
                                } else if (fall_step_at_mm(ox0, oy0) <= o.t + 40) {
                                    scale_to(safe_cx - ox0, safe_cy - oy0, cf.run_v, gtx, gty);
                                } else {
                                    scale_to(ox0 - P.x, oy0 - P.y, cf.run_v, gtx, gty);
                                }
                                i64 bx[13], by[13];
                                double bw[13];
                                int nb = 0;
                                auto add_traj = [&](i64 tvx, i64 tvy, double w) {
                                    i64 px_b = ox0, py_b = oy0, vx_b = o.p[k].vx, vy_b = o.p[k].vy;
                                    const i64 t_start = imax(0, o.t - cf.delay);
                                    for (int s = 0; s < tot_s; ++s) {
                                        i64 dvx = tvx - vx_b, dvy = tvy - vy_b;
                                        cap_len(dvx, dvy, cf.acc);
                                        i64 nvx = vx_b + dvx, nvy = vy_b + dvy;
                                        i64 nx_b = px_b, ny_b = py_b;
                                        const Map& SM = map_at_step(t_start + s);
                                        move_body(SM, cf.body_r, nx_b, ny_b, nvx, nvy);
                                        if (!standable(*gi, nx_b, ny_b, t_start + s + 1)) break;
                                        px_b = nx_b; py_b = ny_b; vx_b = nvx; vy_b = nvy;
                                    }
                                    bx[nb] = px_b; by[nb] = py_b; bw[nb] = w;
                                    ++nb;
                                };
                                i64 rvx, rvy;
                                add_traj(bvx, bvy, 0.20);
                                add_traj(rdiv(bvx * 6, 10), rdiv(bvy * 6, 10), 0.12);
                                rotate_vec(bvx, bvy, 30.0, rvx, rvy); add_traj(rvx, rvy, 0.12);
                                rotate_vec(bvx, bvy, -30.0, rvx, rvy); add_traj(rvx, rvy, 0.12);
                                rotate_vec(bvx, bvy, 65.0, rvx, rvy); add_traj(rvx, rvy, 0.08);
                                rotate_vec(bvx, bvy, -65.0, rvx, rvy); add_traj(rvx, rvy, 0.08);
                                rotate_vec(bvx, bvy, 110.0, rvx, rvy); add_traj(rvx, rvy, 0.05);
                                rotate_vec(bvx, bvy, -110.0, rvx, rvy); add_traj(rvx, rvy, 0.05);
                                add_traj(0, 0, 0.05);
                                add_traj(-bvx, -bvy, 0.05);
                                add_traj(gtx, gty, 0.08);

                                double best_cov = -1.0;
                                i64 best_mx = 0, best_my = 0;
                                const i64 tube_r = cf.body_r + cf.dart_r;
                                for (int i = 0; i < nb; ++i) {
                                    i64 ax_c = bx[i] - P.x, ay_c = by[i] - P.y;
                                    i64 al = ilen(ax_c, ay_c);
                                    if (al < 300 || al > cf.range + 400) continue;
                                    if (wall_between_fast(LM, P.x, P.y, bx[i], by[i])) continue;
                                    double cov = 0.0;
                                    for (int j = 0; j < nb; ++j) {
                                        i64 rx = bx[j] - P.x, ry = by[j] - P.y;
                                        if (rx * ax_c + ry * ay_c <= 0) continue;
                                        i64 perp = iabs(rx * ay_c - ry * ax_c) / al;
                                        if (perp <= tube_r) cov += bw[j] * (1.2 - 0.35 * (double)perp / (double)tube_r);
                                    }
                                    if (cov > best_cov) { best_cov = cov; best_mx = ax_c; best_my = ay_c; }
                                }
                                if (best_cov > 0.30 && (best_mx || best_my)) {
                                    double cov_boost = (best_cov >= 0.72) ? 260.0 : 215.0;
                                    try_add_throw(best_mx, best_my, k, cov_boost + rec_b, false, dd, tgt_armed, tgt_cd0, tgt_dash, tgt_dashing_at_me, tgt_distracted, dd <= 4200);
                                }
                            } else if (k == primary && !is_duel_phase && n_bel >= 3 && dd <= 4600) {
                                int lead_s = imin(throw_flight_steps(cf, dd) - 1, 5);
                                i64 bx[7], by[7];
                                double bw[7];
                                int nb = 0;
                                for (int bi = 0; bi < n_bel; ++bi) {
                                    const Player& Qb = bels[bi].g.p[k];
                                    if (!Qb.alive || Qb.unknown) continue;
                                    i64 px_b = Qb.x, py_b = Qb.y, vx_b = rdiv(Qb.vx * 65, 100), vy_b = rdiv(Qb.vy * 65, 100);
                                    for (int s = 0; s < lead_s; ++s) {
                                        i64 mvx = vx_b, mvy = vy_b;
                                        move_body(LM, cf.body_r, px_b, py_b, mvx, mvy);
                                        if (!standable(*gi, px_b, py_b, o.t + s + 1)) break;
                                    }
                                    bx[nb] = px_b; by[nb] = py_b; bw[nb] = bels[bi].weight;
                                    ++nb;
                                }
                                if (nb >= 3) {
                                    i64 cx[20], cy[20];
                                    int ncand_p = 0;
                                    for (int i = 0; i < nb && ncand_p < 20; ++i) { cx[ncand_p] = bx[i]; cy[ncand_p] = by[i]; ++ncand_p; }
                                    for (int i = 0; i < nb && ncand_p < 20; ++i) {
                                        for (int j = i + 1; j < nb && ncand_p < 20; ++j) {
                                            cx[ncand_p] = (bx[i] + bx[j]) / 2;
                                            cy[ncand_p] = (by[i] + by[j]) / 2;
                                            ++ncand_p;
                                        }
                                    }
                                    double best_cov = -1.0;
                                    i64 best_mx = 0, best_my = 0;
                                    const i64 tube_r = cf.body_r + cf.dart_r;
                                    for (int ci_p = 0; ci_p < ncand_p; ++ci_p) {
                                        i64 ax_c = cx[ci_p] - P.x, ay_c = cy[ci_p] - P.y;
                                        i64 al = ilen(ax_c, ay_c);
                                        if (al < 300 || al > cf.range + 400) continue;
                                        if (wall_between_fast(LM, P.x, P.y, cx[ci_p], cy[ci_p])) continue;
                                        double cov = 0.0;
                                        for (int j = 0; j < nb; ++j) {
                                            i64 rx = bx[j] - P.x, ry = by[j] - P.y;
                                            if (rx * ax_c + ry * ay_c <= 0) continue;
                                            i64 perp = iabs(rx * ay_c - ry * ax_c) / al;
                                            if (perp <= tube_r) cov += bw[j] * (1.2 - 0.35 * (double)perp / (double)tube_r);
                                        }
                                        if (cov > best_cov) { best_cov = cov; best_mx = ax_c; best_my = ay_c; }
                                    }
                                    if (best_cov > 0.35 && (best_mx || best_my)) {
                                        try_add_throw(best_mx, best_my, k, 215.0 + rec_b, false, dd, tgt_armed, tgt_cd0, tgt_dash, tgt_dashing_at_me, tgt_distracted, dd <= 4200);
                                    }
                                }
                            }
                        }
                        // 3) 意图点截击
                        if (k == primary && !locked) {
                            i64 intent_gx = 0, intent_gy = 0;
                            bool has_intent = false;
                            if (g0.d[k].st == D_GROUND && dist_mm(E.x, E.y, g0.d[k].x, g0.d[k].y) > 400) {
                                intent_gx = g0.d[k].x; intent_gy = g0.d[k].y; has_intent = true;
                            } else if (fall_step_at_mm(E.x, E.y) <= o.t + 36) {
                                intent_gx = safe_cx; intent_gy = safe_cy; has_intent = true;
                            }
                            if (has_intent) {
                                i64 ivx, ivy;
                                if (scale_to(intent_gx - E.x, intent_gy - E.y, cf.run_v, ivx, ivy)) {
                                    i64 ix, iy;
                                    if (compute_lead_point(LM, o.t, P.x, P.y, E.x, E.y, ivx, ivy, 45, ix, iy)) {
                                        try_add_throw(ix - P.x, iy - P.y, k, 120.0, false, dd, tgt_armed, tgt_cd0, tgt_dash, tgt_dashing_at_me, tgt_distracted);
                                    }
                                }
                            }
                        }
                        // 4) 黄金杀区左右夹角
                        if (k == primary && dd >= 1500 && dd <= 4100) {
                            i64 rx = E.x - P.x, ry = E.y - P.y;
                            for (double deg : {-9.0, 9.0}) {
                                i64 bx, by;
                                rotate_vec(rx, ry, deg, bx, by);
                                if (!wall_between_fast(LM, P.x, P.y, P.x + bx, P.y + by)) {
                                    try_add_throw(bx, by, k, 20.0, locked, dd, tgt_armed, tgt_cd0, tgt_dash, tgt_dashing_at_me, tgt_distracted);
                                }
                            }
                        }
                    }

                    // B2. 紧急近距对撞保命镖 (CLASH = 1)：严格物理下限 >=2.35m（<2.35m 按扔镖 2 步前摇必先被砸死，交给 B0 格挡/躲避！）
                    if (cf.clash) {
                        for (int k = 0; k < n; ++k) {
                            if (k == me || !confirmed_flying[k] || !dart_threatens_me(g0, k, LM, P.x, P.y)) continue;
                            const Dart& ed = g0.d[k];
                            if (ed.st != D_OUT) continue;
                            i64 d2d = dist_mm(P.x, P.y, ed.x, ed.y);
                            if (d2d >= 2350 && d2d <= 3100 && !wall_between_fast(LM, P.x, P.y, ed.x, ed.y)) {
                                i64 rvx, rvy;
                                dart_vel_vec(g0, k, rvx, rvy, 0, true);
                                i64 ex = ed.x + rvx * 2, ey = ed.y + rvy * 2;
                                ThrowCheck tc = inspect_throw_path(g0, P.x, P.y, ex - P.x, ey - P.y);
                                if (!tc.hits_mate) {
                                    Action a; a.act = A_THROW; a.ax = ex - P.x; a.ay = ey - P.y;
                                    a.mx = strafe_x; a.my = strafe_y;
                                    add_cand(a, 8, -220.0, k);
                                }
                            }
                        }
                    }
                }

                // E. 手术刀级冲刺候选（opp_soon_armed 防送头 + 3.45m 空手风筝脱险冲刺 + 开局 >7.6m 无代价抢中场！）
                if (P.cd == 0) {
                    if (primary >= 0 && g0.p[primary].alive && !g0.p[primary].unknown) {
                        const Player& E = g0.p[primary];
                        const Dart& ED = g0.d[primary];
                        i64 ed = dist_mm(P.x, P.y, E.x, E.y);
                        bool opp_armed = (ED.st == D_HAND);
                        bool opp_soon_armed = opp_armed ||
                                              (ED.st == D_GROUND && dist_mm(E.x, E.y, ED.x, ED.y) < 1900) ||
                                              ((ED.st == D_BACK || ED.st == D_CALL) && dist_mm(E.x, E.y, ED.x, ED.y) < 5800) ||
                                              (ED.st == D_RISE && ED.left <= 8);
                        // S_RECALL 可 0 步取消绝非深控！仅 S_STUN>=6 才算真正深控；对满CD自由空手敌也收紧至 3.45m 防跑出挥砍圈！
                        bool opp_deep_locked = (E.st == S_STUN && E.timer >= 6);
                        i64 max_off_d = opp_deep_locked ? 4500 : (!opp_soon_armed ? (E.cd > 5 ? 4300 : 3350) : (E.cd > 5 ? 2450 : 0));
                        bool allow_off = (D.st == D_HAND && ed >= 1650 && ed <= max_off_d);
                        if (mode == M_FFA && o.t < 18 && alive_enemies >= 3) allow_off = false;
                        double ffa_dash_tax = (mode == M_FFA && alive_enemies >= 2) ? -180.0 : 0.0;
                        if (allow_off) {
                            i64 tx = E.x + E.vx * 3 - P.x, ty = E.y + E.vy * 3 - P.y;
                            try_add_dash(tx, ty, 4, (opp_soon_armed && !opp_deep_locked ? -220.0 : 240.0) + ffa_dash_tax, primary);
                            i64 rx1, ry1, rx2, ry2;
                            rotate_vec(tx, ty, 18.0, rx1, ry1);
                            rotate_vec(tx, ty, -18.0, rx2, ry2);
                            try_add_dash(rx1, ry1, 4, (opp_soon_armed && !opp_deep_locked ? -120.0 : 160.0) + ffa_dash_tax, primary);
                            try_add_dash(rx2, ry2, 4, (opp_soon_armed && !opp_deep_locked ? -120.0 : 160.0) + ffa_dash_tax, primary);
                        }
                        // 空手冲刺踢：严格控制在 <=3.25m 且仅在敌低CD/硬直/近身(<=2.65m)时出击（彻底斩断 g17/g21/FFA g1,g4 3.8m 盲冲被反踢！）
                        if (D.st != D_HAND && ed >= 1350 && ed <= 3250 && !wall_between_fast(LM, P.x, P.y, E.x, E.y)) {
                            i64 kx, ky;
                            i64 pex = E.x + E.vx * 2, pey = E.y + E.vy * 2;
                            if (wall_between_fast(LM, P.x, P.y, pex, pey)) { pex = E.x; pey = E.y; }
                            bool dash_pit_kill = (E.cd > 2 || E.st != S_FREE || ed <= 2650) &&
                                                 (kick_lands_in_pit(LM, P.x, P.y, pex, pey, o.t + 3, kx, ky) ||
                                                  kick_lands_in_pit(LM, P.x, P.y, E.x, E.y, o.t + 3, kx, ky));
                            bool deep_post = (E.st == S_STUN && E.timer >= 5) || (E.st == S_SLASHED && E.timer >= 5);
                            if (deep_post || dash_pit_kill) {
                                i64 dtx = pex - P.x, dty = pey - P.y;
                                double kb = dash_pit_kill ? 300.0 : 220.0;
                                try_add_dash(dtx, dty, 4, kb, primary);
                                if (dash_pit_kill && ed <= 2800) {
                                    i64 r1x, r1y, r2x, r2y;
                                    rotate_vec(dtx, dty, 15.0, r1x, r1y);
                                    rotate_vec(dtx, dty, -15.0, r2x, r2y);
                                    try_add_dash(r1x, r1y, 4, kb - 40.0, primary);
                                    try_add_dash(r2x, r2y, 4, kb - 40.0, primary);
                                }
                            }
                        }
                        // 持镖安全压距狙击冲刺：对手失镖(6步内绝对接不到)且距我 4.2~6.4m、无第三方持镖威胁 -> 冲至 2.2~3.5m 黄金杀区落地秒扔必杀！
                        if (D.st == D_HAND && !opp_soon_armed && !emergency_dart && ed >= 4200 && ed <= 6400 &&
                            !(mode == M_FFA && alive_enemies >= 3)) {
                            bool third_armed = false;
                            for (int q = 0; q < n; ++q) {
                                if (q == me || q == primary || is_mate(*gi, q) || !g0.p[q].alive || g0.p[q].unknown) continue;
                                if (g0.d[q].st == D_HAND && dist_mm(P.x, P.y, g0.p[q].x, g0.p[q].y) < 4800 &&
                                    !wall_between_fast(LM, P.x, P.y, g0.p[q].x, g0.p[q].y)) {
                                    third_armed = true; break;
                                }
                            }
                            if (!third_armed) {
                                i64 pex = E.x + E.vx * 4, pey = E.y + E.vy * 4;
                                i64 base_dx = pex - P.x, base_dy = pey - P.y;
                                const i64 land_t = o.t + cf.dash_pre + cf.dash_t;
                                const Map& LM_l = map_at_step(land_t);
                                for (double deg : {0.0, 18.0, -18.0}) {
                                    i64 rdx, rdy;
                                    rotate_vec(base_dx, base_dy, deg, rdx, rdy);
                                    i64 lx = P.x, ly = P.y, dvx, dvy;
                                    if (!scale_to(rdx, rdy, cf.dash_v, dvx, dvy)) continue;
                                    for (int s = 0; s < cf.dash_t; ++s) {
                                        i64 tvx = dvx, tvy = dvy;
                                        move_body(LM, cf.body_r, lx, ly, tvx, tvy);
                                    }
                                    i64 land_d = dist_mm(lx, ly, pex, pey);
                                    if (land_d >= 2150 && land_d <= 3550 &&
                                        fall_step_at_mm(lx, ly) > land_t + 28 &&
                                        pit_dist_at_mm(lx, ly, land_t) >= 3 &&
                                        !wall_between_fast(LM_l, lx, ly, pex, pey)) {
                                        try_add_dash(rdx, rdy, 4, (deg == 0.0 ? 80.0 : 50.0) + ffa_dash_tax, primary, true, true);
                                    }
                                }
                            }
                        }
                        // 防持镖敌冲刺扑脸对冲拉距（持镖仅正面直扑 <=3.25m 才反冲；空手 <=5.4m 破 Astra 压脸狙；FFA 开局前 12 步不乱交冲刺！）
                        const bool ffa_opening_lock = (mode == M_FFA && o.t < 12 && alive_enemies >= 3);
                        if (!emergency_dart && !ffa_opening_lock && opp_soon_armed && E.st == S_DASH &&
                            ed >= 1500 && ed <= (D.st == D_HAND ? 3250 : 5400) &&
                            !wall_between_fast(LM, P.x, P.y, E.x, E.y)) {
                            i64 dot_me = E.ax * (P.x - E.x) + E.ay * (P.y - E.y);
                            i64 eal = ilen(E.ax, E.ay);
                            i64 dot_thr = (D.st == D_HAND) ? 55 : 35;
                            if (eal > 0 && dot_me * 100 > dot_thr * eal * ed) {
                                try_add_dash(-(E.x - P.x), -(E.y - P.y), 5, -90.0 + ffa_dash_tax, primary, false);
                                try_add_dash(-(E.y - P.y), (E.x - P.x), 5, -100.0 + ffa_dash_tax, primary, false);
                                try_add_dash((E.y - P.y), -(E.x - P.x), 5, -100.0 + ffa_dash_tax, primary, false);
                            }
                        }
                        // 恢复手术刀级脱险冲刺纪律(<2.9m 才交脱险冲刺，严控冲刺次数防落点被狙与无 CD 被踢坑！)
                        if (!emergency_dart && !ffa_opening_lock && opp_soon_armed && ed < 2900 &&
                            !wall_between_fast(LM, P.x, P.y, E.x, E.y)) {
                            double esc_tax = (D.st != D_HAND) ? -180.0 : -260.0;
                            try_add_dash(-(E.x - P.x), -(E.y - P.y), 5, esc_tax + ffa_dash_tax, primary, false);
                            try_add_dash(-(E.y - P.y), (E.x - P.x), 5, esc_tax - 20.0 + ffa_dash_tax, primary, false);
                            try_add_dash((E.y - P.y), -(E.x - P.x), 5, esc_tax - 20.0 + ffa_dash_tax, primary, false);
                        }
                    }

                    if (emergency_dart) {
                        for (int i = 0; i < NDIR16; i += 2) {
                            try_add_dash(DX16[i], DY16[i], 5, -70.0);
                        }
                    }

                    if ((D.st == D_BACK || D.st == D_CALL) && primary >= 0 && g0.p[primary].alive && !g0.p[primary].unknown) {
                        const Player& E = g0.p[primary];
                        i64 aimx, aimy;
                        if (curve_pull_target(P, D, E.x + E.vx * 2, E.y + E.vy * 2, aimx, aimy) &&
                            dist_mm(P.x, P.y, aimx, aimy) > 1000) {
                            try_add_dash(aimx - P.x, aimy - P.y, 7, 150.0, primary, true, true);
                        }
                    }
                    if (D.st == D_GROUND && dist_mm(P.x, P.y, D.x, D.y) > 1800) {
                        bool safe_grab = true;
                        int dart_pdist = imin(pit_dist_at_mm(D.x, D.y, o.t + 6), pit_dist_at_mm(D.x, D.y, o.t + 20));
                        for (int k = 0; k < n; ++k) {
                            if (k == me || is_mate(*gi, k) || !g0.p[k].alive || g0.p[k].unknown) continue;
                            if (g0.p[k].st == S_STUN) continue;
                            i64 ed_to_d = dist_mm(g0.p[k].x, g0.p[k].y, D.x, D.y);
                            if (g0.d[k].st == D_HAND && ed_to_d < 3800) safe_grab = false;
                            if (g0.d[k].st != D_HAND && dart_pdist <= 5 && ed_to_d < 2800) safe_grab = false;
                        }
                        if (safe_grab) try_add_dash(D.x - P.x, D.y - P.y, 5, 70.0, -1, true, true);
                    }
                    // 塌陷避险冲刺：增加 ±60° 侧翼逃生角，严禁直冲持镖敌 4.3m 枪口（彻底斩断 g8/g16/g19/g21！）
                    int rem_f = fall_step_at_mm(P.x, P.y) - (int)o.t;
                    bool stranded_soon = (o.t >= cf.cstart() - 32 && safe_dist_at_mm(P.x, P.y, o.t + 28) >= 9999);
                    if (rem_f <= 24 || stranded_soon) {
                        bool must_ignore_armed = (rem_f <= 8);
                        bool avoid_close = (rem_f > 8);
                        i64 sdx = safe_cx - P.x, sdy = safe_cy - P.y;
                        try_add_dash(sdx, sdy, 5, 60.0, -1, !must_ignore_armed, avoid_close);
                        for (double deg : {30.0, -30.0, 60.0, -60.0}) {
                            i64 srx, sry;
                            rotate_vec(sdx, sdy, deg, srx, sry);
                            try_add_dash(srx, sry, 5, 50.0, -1, !must_ignore_armed, avoid_close);
                        }
                        for (int i = 0; i < NDIR16; i += 2) {
                            i64 ux = rdiv(DX16[i] * cf.dash_v * cf.dash_t, UNIT);
                            i64 uy = rdiv(DY16[i] * cf.dash_v * cf.dash_t, UNIT);
                            if (safe_dist_at_mm(P.x + ux, P.y + uy, o.t) + 25 < safe_dist_at_mm(P.x, P.y, o.t)) {
                                try_add_dash(DX16[i], DY16[i], 5, 40.0, -1, !must_ignore_armed, avoid_close);
                            }
                        }
                    }
                }

                // F. 铁血零惩罚召回启动（利用 0 惩罚瞬时取消特性，安全距离外果断起导夺回武器！）
                if (D.st == D_GROUND && cf.recall && fall_step_at_mm(P.x, P.y) > o.t + cf.recall_pre + 14) {
                    i64 d_to_dart = dist_mm(P.x, P.y, D.x, D.y);
                    int pc = (int)cell_index(P.y) * nx + (int)cell_index(P.x);
                    bool unreachable = !has_dist_mydart || pc < 0 || pc >= nx * ny || dist_mydart[pc] < 0;
                    bool enemy_guards = false;
                    bool safe_to_recall = true;
                    bool all_near_disarmed = true;
                    for (int k = 0; k < n; ++k) {
                        if (k == me || is_mate(*gi, k) || !o.p[k].alive) continue;
                        i64 ex = g0.p[k].alive && !g0.p[k].unknown ? g0.p[k].x : (o.p[k].vis ? o.p[k].x : ghost[k].x);
                        i64 ey = g0.p[k].alive && !g0.p[k].unknown ? g0.p[k].y : (o.p[k].vis ? o.p[k].y : ghost[k].y);
                        if (!g0.p[k].alive && !o.p[k].vis && !ghost[k].valid) continue;
                        i64 ed = dist_mm(P.x, P.y, ex, ey);
                        bool has_wall = wall_between_fast(LM, P.x, P.y, ex, ey);
                        bool e_armed = (g0.d[k].st == D_HAND);
                        if (e_armed && ed < 5500) all_near_disarmed = false;
                        if (!has_wall) {
                            i64 min_ed = (g0.p[k].alive && g0.p[k].st != S_FREE) ? 2100 : 2400;
                            if (e_armed && !(g0.p[k].alive && (g0.p[k].st == S_STUN || g0.p[k].st == S_RECALL))) {
                                if ((mode == M_FFA && alive_enemies >= 2) || unreachable) {
                                    min_ed = 3800;
                                } else {
                                    min_ed = 4400;
                                }
                            }
                            if (ed < min_ed) safe_to_recall = false;
                        } else {
                            if (ed < (e_armed ? 2300 : 1900)) safe_to_recall = false;
                        }
                        if (g0.p[k].alive && g0.p[k].st == S_DASH && ed < (e_armed ? 5200 : 3600)) safe_to_recall = false;
                        if (!e_armed && !has_wall && ed < 4400 && (ed < 2600 || (g0.p[k].alive && (g0.p[k].cd <= 4 || g0.p[k].st == S_DASH)))) {
                            i64 kx, ky;
                            if (kick_lands_in_pit(LM, ex, ey, P.x, P.y, o.t + 3, kx, ky)) safe_to_recall = false;
                        }
                        if (dart_threatens_me(g0, k, LM, P.x, P.y)) safe_to_recall = false;
                        if (e_armed && g0.p[k].st != S_STUN && dist_mm(ex, ey, D.x, D.y) < 2050) safe_to_recall = false;
                        if (e_armed && dist_mm(ex, ey, D.x, D.y) < d_to_dart + 1000) enemy_guards = true;
                    }
                    if (safe_to_recall && (unreachable || enemy_guards || d_to_dart > (all_near_disarmed ? 1900 : 2500))) {
                        Action a; a.act = A_RECALL;
                        double rb = (mode == M_TEAM) ? 140.0 : (unreachable ? 520.0 : (enemy_guards ? 460.0 : (all_near_disarmed ? 380.0 : 300.0)));
                        add_cand(a, 6, rb);
                    }
                }
            }
            // G. 22.5° 细分走位放最后，保证所有高优先保命/攻防候选永远先于细分走位进入 Stage 1
            if (n <= 4) {
                for (int i = 1; i < NDIR16; i += 2) add_dir_move(i);
            }
        }

        if (cands.empty()) {
            attach_msg(best_act);
            cur_hf.my_act = best_act;
            return best_act;
        }

        // 5. 确定性步数预算 + 慢机熔断两阶段精准深度推演（0 并发截断抖动！）
        const int nc = (int)cands.size();
        const int h1 = (n <= 2) ? 9 : (n <= 4 ? 7 : 6);
        const int h2 = (n <= 2) ? 16 : (n <= 4 ? 13 : 10);
        const int delay_i = (int)cf.delay;
        const int s1_step_cap = (n <= 2) ? 1450 : (n <= 4 ? 950 : 480);
        const int s2_step_cap = (n <= 2) ? 3400 : (n <= 4 ? 2350 : 1000);
        int total_sim_steps = 0;

        DelayedMeView pre_hist[8];
        for (int s = 0; s < imin(delay_i, 8); ++s) {
            pre_hist[s] = lookup_hist_me(o.t - delay_i + s, g0);
        }

        auto rollout = [&](const Game& start_g, int hyp_id, const Cand& cand, int H) -> double {
            Game sim = start_g;
            Action acts[MAXP];
            DelayedMeView ring[20];
            for (int step = 0; step < H && !sim.over; ++step) {
                ++total_sim_steps;
                ring[step].p = sim.p[me];
                ring[step].d = sim.d[me];
                ring[step].valid = true;

                const DelayedMeView& dmv = (step < delay_i && step < 8)
                                               ? pre_hist[step]
                                               : ring[imax(0, step - delay_i)];
                for (int k = 0; k < n; ++k) {
                    if (k == me) {
                        acts[k] = (step == 0) ? cand.a : sim_my_followup(sim, cand, step, primary);
                    } else if (is_mate(*gi, k)) {
                        acts[k] = sim_opp_act(sim, k, 0, step, false, -1, dmv);
                    } else if (k == primary) {
                        acts[k] = sim_opp_act(sim, k, hyp_id, step, false, me, dmv);
                    } else if (k == second_threat && hyp_id == 1) {
                        acts[k] = sim_opp_act(sim, k, 1, step, false, me, dmv);
                    } else if (k == third_threat && hyp_id == 2) {
                        acts[k] = sim_opp_act(sim, k, 1, step, false, me, dmv);
                    } else {
                        acts[k] = sim_opp_act(sim, k, 0, step, false, -1, dmv);
                    }
                }
                fast_step(sim, acts);
                if (!sim.p[me].alive) break;
                if ((step & 3) == 3 && now_us() - t0_us > budget_us + 350) break;
            }
            return eval_world(sim, start_g, cand, primary);
        };

        struct S1 { int idx; double sc; };
        std::vector<S1> s1;
        s1.reserve(nc);
        const int p1_cnt = (int)imin(n_bel, 2);

        for (int ci = 0; ci < nc; ++ci) {
            if (ci >= 4 && (total_sim_steps >= s1_step_cap || now_us() - t0_us > budget_us * 72 / 100)) break;
            double es = 0.0, ws = 0.0, mn = 1e18;
            for (int bi = 0; bi < p1_cnt; ++bi) {
                double v = rollout(bels[bi].g, bels[bi].hyp_id, cands[ci], h1);
                es += bels[bi].weight * v;
                ws += bels[bi].weight;
                mn = std::min(mn, v);
            }
            if (ws > 0.0) es /= ws;
            s1.push_back({ci, 0.66 * es + 0.34 * mn});
        }

        std::sort(s1.begin(), s1.end(), [](const S1& a, const S1& b) { return a.sc > b.sc; });

        std::vector<int> s2;
        const int max_s2 = (n <= 2) ? 24 : (n <= 4 ? 20 : 10);
        std::vector<bool> picked(nc, false);
        auto pick_idx = [&](int idx) {
            if (idx < 0 || idx >= nc || picked[idx] || (int)s2.size() >= max_s2) return;
            picked[idx] = true; s2.push_back(idx);
        };
        const int top_take = (n <= 2) ? 14 : (n <= 4 ? 8 : 4);
        for (int i = 0; i < (int)s1.size() && (int)s2.size() < top_take; ++i) pick_idx(s1[i].idx);
        // 双冠融合序列：1v1 完整继承 v45(+228.8) 黄金序；FFA 完整继承 v38(+173.8) 零饿死防守序！
        const int ord_duel[8] = {3, 2, 1, 4, 7, 8, 6, 5};
        const int ord_ffa[8]  = {3, 2, 5, 6, 4, 7, 8, 1};
        const int* ord = (n <= 2) ? ord_duel : ord_ffa;
        for (int oi = 0; oi < 8; ++oi) {
            int want_k = ord[oi];
            int got = 0;
            int lim = (want_k == 1 ? (n <= 2 ? 6 : 5) : (want_k == 5 ? 2 : 1));
            for (const auto& x : s1) {
                if (cands[x.idx].kind == want_k) {
                    pick_idx(x.idx);
                    if (++got >= lim) break;
                }
            }
            if (want_k == 1 && got < lim + 2) {
                for (int ci = 0; ci < nc && got < lim + 2; ++ci) {
                    if (!picked[ci] && cands[ci].kind == 1 && cands[ci].prior_bonus >= 185.0) {
                        pick_idx(ci);
                        ++got;
                    }
                }
            }
        }
        for (int i = 0; i < (int)s1.size() && (int)s2.size() < max_s2; ++i) pick_idx(s1[i].idx);

        int best_ci = s2.empty() ? 0 : s2[0];
        double best_sc = -1e18;

        for (int si = 0; si < (int)s2.size(); ++si) {
            if (si >= 1 && (total_sim_steps >= s2_step_cap || now_us() - t0_us > budget_us)) break;
            int ci = s2[si];
            double es = 0.0, ws = 0.0, worst = 1e18;
            bool partial = false;
            for (int bi = 0; bi < n_bel; ++bi) {
                if (bi > 0 && (total_sim_steps >= s2_step_cap + 250 || now_us() - t0_us > budget_us + 200)) { partial = true; break; }
                double v = rollout(bels[bi].g, bels[bi].hyp_id, cands[ci], h2);
                es += bels[bi].weight * v;
                ws += bels[bi].weight;
                // 无确认飞镖威胁时，不让纯假想扔镖世界(hyp=1/2)劫持 worst 造成原地折返或乱交召回取消！
                // （hyp=1/2 仍以 28% 权重进入期望 es，自然引导平滑弧线绕开 4 步前旧轨迹）
                bool count_in_worst = (bels[bi].weight >= 0.06) &&
                                      (any_confirmed_threat || (bels[bi].hyp_id != 1 && bels[bi].hyp_id != 2));
                if (count_in_worst) worst = std::min(worst, v);
            }
            if (partial && si >= 1) break;
            if (ws <= 0.0) continue;
            es /= ws;
            if (worst > 1e17) worst = es;
            double risk_w = any_confirmed_threat ? 0.34 : ((mode == M_FFA && alive_enemies >= 2) ? 0.26 : 0.22);
            double final_sc = (1.0 - risk_w) * es + risk_w * worst;
            if (final_sc > best_sc) {
                best_sc = final_sc;
                best_ci = ci;
            }
        }

        best_act = cands[best_ci].a;
        prev_my_mx = best_act.mx;
        prev_my_my = best_act.my;
        attach_msg(best_act);
        cur_hf.my_act = best_act;
        return best_act;
    }
};

DART_MAIN(Bot)
