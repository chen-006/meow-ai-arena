// 氖爪（NeonPaw）— Boomerang Brawl (dartfu-v3) 100% Original Single-File C++17 AI
// Unified Single-Currency Physics & 15-Branch Bayesian MPC Engine (1 expected kill = 24.0 pts)
// + Rotation-Invariant Neural Opponent Predictor (NOP v4, 36->64->32->7 Gen-3 13-Opp Distilled HardSiLU, Base85 INT8)
// + 50-Public-Map Dual Value Networks: V_ffa Gen-4 (9,900g) & V_duel (1v1 + 2P Endgame), 36->64->32->1 Base85 INT8
// + 5-World Particle-Filtered Closed-Loop dart::Game Searcher (H=8/7, 3-Policy + Stun Pit-Fall Leaf) & Exact Delay=4 Threat Field.
#include "dart.hpp"

#ifndef P_ARM_1V1
#define P_ARM_1V1 0.65
#endif
#ifndef P_ARM_FFA
#define P_ARM_FFA 0.65
#endif
#ifndef P_VFFA
#define P_VFFA 3.6
#endif
#ifndef P_VDUEL
#define P_VDUEL 3.4
#endif
#ifndef P_VDUEL_2P
#define P_VDUEL_2P 3.6
#endif
#ifndef P_RISK4_FFA
#define P_RISK4_FFA 1.00
#endif
#ifndef P_BLIND_1V1
#define P_BLIND_1V1 46.0
#endif
#ifndef P_BLIND_FFA
#define P_BLIND_FFA 46.0
#endif
#ifndef P_CF_FFA
#define P_CF_FFA 24.0
#endif
#ifndef P_TAX_1V1
#define P_TAX_1V1 11.5
#endif
#ifndef P_TAX_FFA
#define P_TAX_FFA 12.5
#endif
#ifndef P_TAX_UNARM_1V1
#define P_TAX_UNARM_1V1 4.0
#endif
#ifndef P_TAX_OCC_FFA
#define P_TAX_OCC_FFA 4.4
#endif
#ifndef P_SAFE_D_1V1
#define P_SAFE_D_1V1 3720
#endif
#ifndef P_SAFE_W_1V1
#define P_SAFE_W_1V1 0.64
#endif
#ifndef P_SAFE_W_FFA
#define P_SAFE_W_FFA 0.90
#endif
#ifndef P_NEAR2_FFA
#define P_NEAR2_FFA 1.15
#endif
#ifndef P_LOS_FFA
#define P_LOS_FFA 1.75
#endif
#ifndef P_GRASS_FFA
#define P_GRASS_FFA 1.15
#endif
#ifndef P_UM_1V1
#define P_UM_1V1 0.72
#endif
#ifndef P_UM_FFA
#define P_UM_FFA 0.72
#endif
#ifndef P_LAT_1V1
#define P_LAT_1V1 1.85
#endif
#ifndef P_BRK_1V1
#define P_BRK_1V1 1.15
#endif
#ifndef P_BLK_1V1
#define P_BLK_1V1 10.5
#endif
#ifndef P_BLK_FFA
#define P_BLK_FFA 10.5
#endif
#ifndef P_BLK_LE_FFA
#define P_BLK_LE_FFA 0.85
#endif
#ifndef P_DASH_1V1
#define P_DASH_1V1 4.65
#endif
#ifndef P_DASH_FFA
#define P_DASH_FFA 7.20
#endif
#ifndef P_THROW_LE_1V1
#define P_THROW_LE_1V1 0.24
#endif
#ifndef P_HOLD_FFA
#define P_HOLD_FFA 2.10
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <vector>

using namespace dart;

namespace {

static constexpr int MAX_CELLS   = 2400;
static constexpr int MAX_WAVES   = 38;
static constexpr int HIST_LEN    = 96;
static constexpr int HORIZON     = 13;
static constexpr int CLOUD_H     = 22;
static constexpr int NUM_MODES   = 15;
static constexpr int NUM_AIMS    = 6;
static constexpr int INF_I       = 100000000;
static constexpr i64 INF_L       = (1LL << 58);

static constexpr i64 D16X[16] = {1000, 924, 707, 383, 0, -383, -707, -924, -1000, -924, -707, -383, 0, 383, 707, 924};
static constexpr i64 D16Y[16] = {0, 383, 707, 924, 1000, 924, 707, 383, 0, -383, -707, -924, -1000, -924, -707, -383};
static constexpr i64 D8X[8]   = {1000, 707, 0, -707, -1000, -707, 0, 707};
static constexpr i64 D8Y[8]   = {0, 707, 1000, 707, 0, -707, -1000, -707};

static inline i64 dist2(i64 x1, i64 y1, i64 x2, i64 y2) {
	i64 dx = x1 - x2, dy = y1 - y2;
	return dx * dx + dy * dy;
}
static inline i64 dist_mm(i64 x1, i64 y1, i64 x2, i64 y2) {
	return ilen(x1 - x2, y1 - y2);
}
static inline double seg_dist_origin(i64 x0, i64 y0, i64 x1, i64 y1) {
	double dx = double(x1 - x0), dy = double(y1 - y0);
	double l2 = dx * dx + dy * dy;
	if (l2 <= 1.0) return std::hypot(double(x0), double(y0));
	double t = -(double(x0) * dx + double(y0) * dy) / l2;
	if (t < 0.0) t = 0.0; else if (t > 1.0) t = 1.0;
	return std::hypot(double(x0) + t * dx, double(y0) + t * dy);
}
static inline double seg_dist_origin_t(i64 x0, i64 y0, i64 x1, i64 y1, double& out_t) {
	double dx = double(x1 - x0), dy = double(y1 - y0);
	double l2 = dx * dx + dy * dy;
	if (l2 <= 1.0) { out_t = 0.0; return std::hypot(double(x0), double(y0)); }
	double t = -(double(x0) * dx + double(y0) * dy) / l2;
	if (t < 0.0) t = 0.0; else if (t > 1.0) t = 1.0;
	out_t = t;
	return std::hypot(double(x0) + t * dx, double(y0) + t * dy);
}
static inline bool dart_flying(i64 st) {
	return st == D_OUT || st == D_BACK || st == D_CALL;
}
static inline bool is_true_lock(i64 st) {
	return st != S_FREE && st != S_RECALL;
}
static inline i64 cell_center(int c) {
	return i64(c) * CELL + CELL / 2;
}
static inline void rot_vec(i64 x, i64 y, double deg, i64& ox, i64& oy) {
	double rad = deg * 0.017453292519943295;
	double c = std::cos(rad), s = std::sin(rad);
	ox = i64(std::llround(double(x) * c - double(y) * s));
	oy = i64(std::llround(double(x) * s + double(y) * c));
}
static inline bool dcu_active_dash(const Config& cf, const Obs& o, int k) {
	return cf.dash_slash && o.p[k].vis && o.p[k].st == S_DASH && o.d[k].st == D_HAND && o.p[k].timer > cf.dash_post + 1;
}

static inline i64 point_fall_step(const Config& cf, const Map& M, i64 x, i64 y) {
	int gx = cell_index(x), gy = cell_index(y);
	if (!M.inside(gx, gy) || M.at(gx, gy) == C_PIT) return 0;
	int w = M.wave(gx, gy);
	return (w < 0) ? INF_L : wave_fall_step(cf, w);
}
static inline bool point_in_pit(const Config& cf, const Map& M, i64 x, i64 y, i64 t) {
	return cell_of_point(cf, M, x, y, t) == C_PIT;
}

struct GapEdge { int to; uint8_t cost; };

struct WaveData {
	i64 start_t = 0;
	Map live;
	uint8_t near_wall[MAX_CELLS];
	uint8_t pit_dist[MAX_CELLS];
	uint8_t room[MAX_CELLS];
	int core_walk[MAX_CELLS];
	int core_dash[MAX_CELLS];
	i64 evac_t[MAX_CELLS];
	int gap_head[MAX_CELLS + 1];
	std::vector<GapEdge> gap_edges;
};

struct ArenaField {
	int W = 0, H = 0, N = 0;
	i64 max_fall = 0;
	i64 perm_cx = 0, perm_cy = 0;
	double perm_ratio = 0.5;
	float map_open = 0.5f;
	i64 fall_t[MAX_CELLS];
	std::vector<int> grass_cells;
	int num_waves = 0;
	WaveData waves[MAX_WAVES];
	int cur_wave = 0;
	const Map* base_map = nullptr;

	int bfs_dart[MAX_CELLS];
	int bfs_target[MAX_CELLS];
	double strat_field[MAX_CELLS];
	i64 last_strat_t = -100;

	inline int cell_of(i64 x, i64 y) const {
		int cx = int(iclamp(fdiv(x, CELL), i64(0), i64(W - 1)));
		int cy = int(iclamp(fdiv(y, CELL), i64(0), i64(H - 1)));
		return cy * W + cx;
	}
	template <typename T>
	inline double sample_bl(const WaveData& wd, const T* arr, i64 x, i64 y, double max_ok, double min_ok) const {
		double gx = double(x) / double(CELL) - 0.5;
		double gy = double(y) / double(CELL) - 0.5;
		int x0 = int(std::floor(gx)), y0 = int(std::floor(gy));
		double fx = gx - double(x0), fy = gy - double(y0);
		double ws = 0.0, vs = 0.0;
		for (int dy = 0; dy <= 1; ++dy) {
			int yy = y0 + dy;
			if (yy < 0 || yy >= H) continue;
			double wy = dy ? fy : (1.0 - fy);
			for (int dx = 0; dx <= 1; ++dx) {
				int xx = x0 + dx;
				if (xx < 0 || xx >= W) continue;
				int tp = wd.live.at(xx, yy);
				if (tp == C_WALL || tp == C_PIT) continue;
				double v = double(arr[yy * W + xx]);
				if (v > max_ok || v < min_ok) continue;
				double w = (dx ? fx : (1.0 - fx)) * wy;
				ws += w; vs += w * v;
			}
		}
		if (ws > 1e-6) return vs / ws;
		return double(arr[cell_of(x, y)]);
	}
	inline const WaveData& cur() const { return waves[cur_wave]; }
	inline int wave_idx(i64 t) const {
		int idx = cur_wave;
		while (idx + 1 < num_waves && waves[idx + 1].start_t <= t) ++idx;
		while (idx > 0 && waves[idx].start_t > t) --idx;
		return idx;
	}
	inline const WaveData& wave_at(i64 t) const { return waves[wave_idx(t)]; }
	inline void sync_wave(i64 t) {
		while (cur_wave + 1 < num_waves && waves[cur_wave + 1].start_t <= t) ++cur_wave;
	}

	inline void move_fast(const WaveData& wd, i64 r, i64& x, i64& y, i64& vx, i64& vy) const {
		i64 nx = x + vx, ny = y + vy;
		int c0 = cell_of(x, y), c1 = cell_of(nx, ny);
		bool mid_ok = true;
		if (iabs(vx) > 260 || iabs(vy) > 260) {
			int cm = cell_of((x + nx) / 2, (y + ny) / 2);
			if (wd.near_wall[cm]) mid_ok = false;
		}
		if (mid_ok && !wd.near_wall[c0] && !wd.near_wall[c1] &&
			nx >= r && nx <= i64(W) * CELL - r && ny >= r && ny <= i64(H) * CELL - r) {
			x = nx; y = ny;
			return;
		}
		move_body(wd.live, r, x, y, vx, vy);
	}

	struct KickCacheEntry { uint64_t key = 0; i64 ex = 0, ey = 0; bool pit = false; };
	mutable KickCacheEntry kick_cache[2048];

	bool kick_lands_in_pit(const Config& cf, i64 t0, i64 x0, i64 y0, i64 kvx, i64 kvy, i64& ex, i64& ey) const {
		int wi0 = wave_idx(t0 + 1), wi1 = wave_idx(t0 + cf.kick_stun);
		uint64_t key = (uint64_t(wi0 & 31) << 56) | (uint64_t(wi1 & 31) << 51)
					 | (uint64_t((x0 / 40) & 1023) << 40) | (uint64_t((y0 / 40) & 1023) << 30)
					 | (uint64_t(((kvx + 1024) / 16) & 255) << 20) | (uint64_t(((kvy + 1024) / 16) & 255) << 10)
					 | 1ULL;
		uint32_t idx = uint32_t((key ^ (key >> 17) ^ (key >> 33)) & 2047U);
		KickCacheEntry& ce = kick_cache[idx];
		if (ce.key == key) { ex = ce.ex; ey = ce.ey; return ce.pit; }

		i64 x = x0, y = y0, vx = kvx, vy = kvy;
		for (int s = 0; s < cf.kick_stun; ++s) {
			const WaveData& wd = wave_at(t0 + 1 + s);
			move_fast(wd, cf.body_r, x, y, vx, vy);
			vx = rdiv(vx * cf.kick_keep, 1000);
			vy = rdiv(vy * cf.kick_keep, 1000);
		}
		ex = x; ey = y;
		i64 t_end = t0 + cf.kick_stun;
		bool pit = base_map ? (cell_of_point(cf, *base_map, x, y, t_end) == C_PIT)
							: (!wave_at(t_end).live.inside(cell_index(x), cell_index(y)) ||
								wave_at(t_end).live.at(cell_index(x), cell_index(y)) == C_PIT);
		ce.key = key; ce.ex = ex; ce.ey = ey; ce.pit = pit;
		return pit;
	}
	bool stun_slides_into_pit(const Config& cf, i64 t0, i64 x0, i64 y0, i64 vx0, i64 vy0, i64 rem_steps) const {
		i64 x = x0, y = y0, vx = vx0, vy = vy0;
		i64 ns = imax(i64(1), imin(cf.kick_stun, rem_steps));
		for (i64 s = 0; s < ns; ++s) {
			const WaveData& wd = wave_at(t0 + s);
			move_fast(wd, cf.body_r, x, y, vx, vy);
			vx = rdiv(vx * cf.kick_keep, 1000);
			vy = rdiv(vy * cf.kick_keep, 1000);
		}
		i64 t_end = t0 + ns - 1;
		return base_map ? (cell_of_point(cf, *base_map, x, y, t_end) == C_PIT)
						: (!wave_at(t_end).live.inside(cell_index(x), cell_index(y)) ||
						   wave_at(t_end).live.at(cell_index(x), cell_index(y)) == C_PIT);
	}

	void init(const GameInfo& gi) {
		const Map& M = gi.M();
		base_map = &M;
		const Config& cf = gi.cfg;
		W = M.nx; H = M.ny; N = W * H;
		max_fall = 0;
		grass_cells.clear();
		int walk_cnt = 0, perm_cnt = 0;
		i64 sx = 0, sy = 0;

		std::vector<i64> wts;
		wts.push_back(0);
		for (int y = 0; y < H; ++y) {
			for (int x = 0; x < W; ++x) {
				int idx = y * W + x, tp = M.at(x, y);
				if (tp == C_PIT) fall_t[idx] = 0;
				else {
					int w = M.wave(x, y);
					fall_t[idx] = (w < 0) ? INF_L : wave_fall_step(cf, w);
					if (w >= 0 && fall_t[idx] > 0) wts.push_back(fall_t[idx]);
				}
				if (tp != C_PIT && tp != C_WALL) {
					++walk_cnt;
					if (fall_t[idx] > max_fall) max_fall = fall_t[idx];
				}
				if (tp == C_GRASS) grass_cells.push_back(idx);
			}
		}
		for (int y = 0; y < H; ++y)
			for (int x = 0; x < W; ++x) {
				int idx = y * W + x, tp = M.at(x, y);
				if (tp != C_PIT && tp != C_WALL && fall_t[idx] == max_fall) {
					sx += cell_center(x); sy += cell_center(y); ++perm_cnt;
				}
			}
		perm_cx = perm_cnt > 0 ? sx / perm_cnt : M.width() / 2;
		perm_cy = perm_cnt > 0 ? sy / perm_cnt : M.height() / 2;
		perm_ratio = walk_cnt > 0 ? double(perm_cnt) / double(walk_cnt) : 0.5;

		std::sort(wts.begin(), wts.end());
		wts.erase(std::unique(wts.begin(), wts.end()), wts.end());
		num_waves = 0;
		for (i64 wt : wts) {
			if (num_waves >= MAX_WAVES) break;
			build_wave(gi, wt, waves[num_waves++]);
		}
		double rsum = 0.0; int rcnt = 0;
		if (num_waves > 0) {
			for (int i = 0; i < N; ++i) {
				int tp = M.at(i % W, i / W);
				if (tp != C_PIT && tp != C_WALL) { rsum += std::min(16, int(waves[0].room[i])) / 16.0; ++rcnt; }
			}
		}
		map_open = (rcnt > 0) ? float(rsum / rcnt) : 0.5f;
		cur_wave = 0;
		last_strat_t = -100;
		for (int i = 0; i < N; ++i) { strat_field[i] = 0.0; bfs_dart[i] = INF_I; bfs_target[i] = INF_I; }
	}

	void build_wave(const GameInfo& gi, i64 wt, WaveData& wd) const {
		const Config& cf = gi.cfg;
		wd.start_t = wt;
		wd.live = live_map(cf, gi.M(), wt);
		const Map& L = wd.live;
		static constexpr int dx4[4] = {1, -1, 0, 0};
		static constexpr int dy4[4] = {0, 0, 1, -1};
		static constexpr int gdx8[8] = {1, -1, 0, 0, 1, 1, -1, -1};
		static constexpr int gdy8[8] = {0, 0, 1, -1, 1, -1, 1, -1};

		for (int y = 0; y < H; ++y) {
			for (int x = 0; x < W; ++x) {
				int u = y * W + x;
				uint8_t nw = 0;
				for (int dy = -1; dy <= 1 && !nw; ++dy)
					for (int dx = -1; dx <= 1; ++dx) {
						int nx = x + dx, ny = y + dy;
						if (nx >= 0 && ny >= 0 && nx < W && ny < H && L.at(nx, ny) == C_WALL) { nw = 1; break; }
					}
				wd.near_wall[u] = nw;
				int rm = 0;
				for (int dy = -2; dy <= 2; ++dy)
					for (int dx = -2; dx <= 2; ++dx) {
						if (dx * dx + dy * dy > 5) continue;
						int nx = x + dx, ny = y + dy;
						if (nx >= 0 && ny >= 0 && nx < W && ny < H) {
							int tp = L.at(nx, ny);
							if (tp != C_WALL && tp != C_PIT) ++rm;
						}
					}
				wd.room[u] = uint8_t(rm);
			}
		}

		int q[MAX_CELLS * 2], qh = 0, qt = 0;
		for (int i = 0; i < N; ++i) wd.pit_dist[i] = 250;
		for (int y = 0; y < H; ++y)
			for (int x = 0; x < W; ++x) {
				int u = y * W + x, tp = L.at(x, y);
				if (tp == C_PIT) { wd.pit_dist[u] = 0; q[qt++] = u; }
				else if (tp != C_WALL && (x == 0 || y == 0 || x == W - 1 || y == H - 1)) { wd.pit_dist[u] = 1; q[qt++] = u; }
			}
		while (qh < qt) {
			int u = q[qh++], ux = u % W, uy = u / W, nd = int(wd.pit_dist[u]) + 1;
			if (nd >= 30) continue;
			for (int d = 0; d < 4; ++d) {
				int vx = ux + dx4[d], vy = uy + dy4[d];
				if (vx < 0 || vy < 0 || vx >= W || vy >= H) continue;
				int v = vy * W + vx;
				if (wd.pit_dist[v] <= nd || L.at(vx, vy) == C_WALL) continue;
				wd.pit_dist[v] = uint8_t(nd); q[qt++] = v;
			}
		}

		wd.gap_edges.clear();
		for (int u = 0; u < N; ++u) {
			wd.gap_head[u] = int(wd.gap_edges.size());
			int ux = u % W, uy = u / W;
			int tp0 = L.at(ux, uy);
			if (tp0 == C_WALL || tp0 == C_PIT) continue;
			i64 cx0 = cell_center(ux), cy0 = cell_center(uy);
			for (int d = 0; d < 8; ++d) {
				bool saw_pit = false;
				int max_s = (d < 4) ? 5 : 4;
				for (int s = 1; s <= max_s; ++s) {
					int vx = ux + gdx8[d] * s, vy = uy + gdy8[d] * s;
					if (vx < 0 || vy < 0 || vx >= W || vy >= H) break;
					int tp = L.at(vx, vy);
					if (tp == C_WALL) break;
					if (tp == C_PIT) { saw_pit = true; continue; }
					if (saw_pit) {
						i64 cx1 = cell_center(vx), cy1 = cell_center(vy);
						if (dist_mm(cx0, cy0, cx1, cy1) <= cf.dash_t * cf.dash_v - 150 &&
							!wall_between(L, cx0, cy0, cx1, cy1)) {
							wd.gap_edges.push_back({vy * W + vx, uint8_t(s + 2)});
						}
						break;
					}
				}
			}
		}
		wd.gap_head[N] = int(wd.gap_edges.size());

		for (int i = 0; i < N; ++i) wd.core_walk[i] = INF_I;
		qh = 0; qt = 0;
		for (int i = 0; i < N; ++i) {
			int tp = L.at(i % W, i / W);
			if (tp != C_WALL && tp != C_PIT && fall_t[i] == max_fall) { wd.core_walk[i] = 0; q[qt++] = i; }
		}
		while (qh < qt) {
			int u = q[qh++], ux = u % W, uy = u / W, nd = wd.core_walk[u] + 1;
			for (int d = 0; d < 4; ++d) {
				int vx = ux + dx4[d], vy = uy + dy4[d];
				if (vx < 0 || vy < 0 || vx >= W || vy >= H) continue;
				int v = vy * W + vx, tp = L.at(vx, vy);
				if (tp == C_WALL || tp == C_PIT || wd.core_walk[v] <= nd) continue;
				wd.core_walk[v] = nd; q[qt++] = v;
			}
		}

		for (int i = 0; i < N; ++i) wd.core_dash[i] = wd.core_walk[i];
		bool chg = true; int it = 0;
		while (chg && it < 24) {
			chg = false; ++it;
			for (int u = 0; u < N; ++u) {
				int ux = u % W, uy = u / W, tp = L.at(ux, uy);
				if (tp == C_WALL || tp == C_PIT) continue;
				int best = wd.core_dash[u];
				for (int d = 0; d < 4; ++d) {
					int vx = ux + dx4[d], vy = uy + dy4[d];
					if (vx < 0 || vy < 0 || vx >= W || vy >= H) continue;
					int v = vy * W + vx;
					if (wd.core_dash[v] + 1 < best) best = wd.core_dash[v] + 1;
				}
				for (int ei = wd.gap_head[u]; ei < wd.gap_head[u + 1]; ++ei) {
					int cand = wd.core_dash[wd.gap_edges[ei].to] + int(wd.gap_edges[ei].cost);
					if (cand < best) best = cand;
				}
				if (best < wd.core_dash[u]) { wd.core_dash[u] = best; chg = true; }
			}
		}

		for (int i = 0; i < N; ++i) {
			int tp = L.at(i % W, i / W);
			if (tp == C_WALL || tp == C_PIT) wd.evac_t[i] = 0;
			else if (fall_t[i] == max_fall) wd.evac_t[i] = INF_L;
			else {
				int steps_need = (wd.core_walk[i] < INF_I / 2) ? (wd.core_walk[i] * 2 + 4)
								: ((wd.core_dash[i] < INF_I / 2) ? (wd.core_dash[i] * 2 + 12) : 999);
				wd.evac_t[i] = (steps_need < 900) ? imax(i64(0), fall_t[i] - steps_need) : 0;
			}
		}
	}

	void bfs_from(const WaveData& wd, i64 sx, i64 sy, int out_dist[MAX_CELLS]) const {
		for (int i = 0; i < N; ++i) out_dist[i] = INF_I;
		int c0 = cell_of(sx, sy);
		static constexpr int dx4[4] = {1, -1, 0, 0};
		static constexpr int dy4[4] = {0, 0, 1, -1};
		int q[MAX_CELLS * 2], qh = 0, qt = 0;
		out_dist[c0] = 0; q[qt++] = c0;
		while (qh < qt) {
			int u = q[qh++], ux = u % W, uy = u / W, nd = out_dist[u] + 1;
			for (int d = 0; d < 4; ++d) {
				int vx = ux + dx4[d], vy = uy + dy4[d];
				if (vx < 0 || vy < 0 || vx >= W || vy >= H) continue;
				int v = vy * W + vx, tp = wd.live.at(vx, vy);
				if (tp == C_WALL || tp == C_PIT || out_dist[v] <= nd) continue;
				out_dist[v] = nd; q[qt++] = v;
			}
		}
	}
};

struct EnemyBranch {
	double weight = 0.0;
	i64 lx[5], ly[5];
	i64 x[CLOUD_H + 2], y[CLOUD_H + 2];
	i64 st[CLOUD_H + 2], timer[CLOUD_H + 2];
	bool locked[CLOUD_H + 2];
	bool alive[CLOUD_H + 2];
};

namespace nop {
static constexpr int N_IN = 36;
static constexpr int H1 = 64;
static constexpr int H2 = 32;
static constexpr int N_OUT = 7;

static constexpr char B85_ALPH[] = "!#$%&'()*+,-./0123456789:;<=>@ABCDEFGHIJKLMNOPQRSTUVWXYZ[]^_`abcdefghijklmnopqrstuvwx";
static inline void decode_b85(const char* s, int8_t* out, int n) {
	uint8_t lut[128];
	std::memset(lut, 0, sizeof(lut));
	for (int i = 0; i < 85; ++i) lut[(unsigned char)B85_ALPH[i]] = uint8_t(i);
	for (int i = 0, p = 0; i < n; i += 4, p += 5) {
		uint32_t v = 0;
		for (int j = 0; j < 5; ++j) v = v * 85u + lut[(unsigned char)s[p + j]];
		out[i]     = int8_t((v >> 24) & 0xFFu);
		out[i + 1] = int8_t((v >> 16) & 0xFFu);
		out[i + 2] = int8_t((v >> 8)  & 0xFFu);
		out[i + 3] = int8_t(v & 0xFFu);
	}
}

static constexpr float NOP_S1 = 0.052476f;
static constexpr float NOP_S2 = 0.021379f;
static constexpr float NOP_S3[7] = {0.006725f,0.008181f,0.003149f,0.004352f,0.017138f,0.013550f,0.017976f};
static constexpr char NOP_W_B85[] =
"utofps'I(kuucG,uss+l!@>nouuG%*t]/%3#VU:-t[ja!!Yc.)tWeiKt]Jp$t]7v(uW`j`uXfcut]%j&s`3GRuX]m#!YuJ't%%llv9O`osC[Av!#D*-#9u1,"
"tA6m_#WIFD!<]Snu!*rx$JRoJlUdk<kAQRn!$>XU%3=tv'GlYTrc#5Brd0R/t@;#!!@J&;uu*fqrc[Du!!G7#uY3rvuXfcw#rUl;uY+($uXffju5bk,$T;C1"
"$qJt9!Z'S.!=<m$#VL`/u<^YK$oHUwuX.Ssu;DsjqeY8iu!=S-uYP3o!;ivf%km`!!YkYguuY'vuXous'JX_,$o['1v8AMrv8xg$!;j)%t$)2!uZM61!ucG("
"%4N9+#Vr3;#W,l,#:_`)!!!!,v93`mu<]Pp#VLr.u:,)_!v'A(!v91!uXxv!u;j=m!!44)!<A=m!ulD!p/WUh!ul:%!#0M#lA0^/t]]ustA.p$!!+((!=+$w"
"!!*`ouY5-3!uY$wv9P'oq;;fEuXov$!Z0V*!!+!&!=44&uu=(#uu='quY+%#$T)*&%k!lh'.<O4javXh!Z'F`uXp%-!=<imuu<fst]g7%!Y!!$jFjI&k$g`c"
"re&7)!>0Y'!=3v'uuOlqtxT-puuuS'!Yc1-n='XG*vgC$6S)S`!!47!!!3it!!+'w!ulJ,t]Aiv#sHr$#m%YE!Z'J(uu=%!!!!%!uuG7)!YP1#!!*1ut[jMs"
"!=4'vs_ddr!uPA/',rr-v8oPr!ZCIw#9lY/tws:Y#;#r-uXx7x%5[<m%Odr+tvm>]!!Y_T!=*MW!utom!=d9QuuFPe!!=S:upNlG$8EL5qI4/e!!4.'uXg!#"
"!!*lq!v:bn!=c=%rcnE%!W0CEsB_Wdu=cV-#:LS$!=<oq#r'3xtAA!l$S>V$!!=+$t^v_G!>'c1%1XJn!<]Yutx]lwu<og!t]T3xt[sSx!uu@x'EsNYtxg:*"
"v71gk!#0Uv!=49w!=Oio!=Xfk%4E6.!v'6xu:w%jt]^.&#:r-8#qXcmu<os&s()4suYY40sCdvj#:0:.!tflw#UP1$r*`.u!=P:)!<xcuuu<lx#V0S)%PE*-"
"v93uvs_w+k&/v]1t@a4luY4'q!>Lx!uXSuxuY)jit=U2du<J`q%NTul!wI91#VCV+#:03x!vqu+#:0l/t%^0c%lsF1uu=4'#S`N_)@r$hfPQ2J!!G=!uuYA*"
"!=='wv9G:8!!41$![e@5rc64rtxp1#t^4.!#Uu1$!=!(*t%.d!$SH]B!!=.#!Yc7&#93`tu<]`ttx7cx!!+1%v9P$v!!!$n#@(VVu<fiw!!4'x$3iEZ!=G7#"
"#s[C6u[#hs!=c6uuY!-qs'wW(uYY0r!=Y+.v8T+%!u<^!rbUan!=cD+!ulG%!ZLV%!!+A5t@2+n!YG:$!=m_H#rUG$&1%C0uuG$sv9Fur!=PS*!YYP:&hMl&"
"s`aa&qi&l2u<Slxu!41$uuc=$!!+%*!YlM't@aa!sCwJv!!l`,%OI*6t$EN!#u/,=uYP=#uuFuu!v'A&rFqZj$7e-2#:9G0s]NfJmq`-^&hru%!uc*g!!=A!"
"!=YY/!uuA'q-!Bk$S,S2s(O`8#:9D%!YlG(!=<xxutoPjuu=+!!uv6Q#Xk#<'ftw4t^GS(!=+$uuvUc+!=G4$!=++*!=PM(tx7Q%!!4-x!<JJn$2YOPuu=%#"
"!!!%$!!!(#!=G=)!YP.#!!)siuYlG'u<x!Ik]mFou;1dg*AMvA!!!'nuu=7(!!4'w!uj#1!Yl7#r*0Kep3.16!<p(-!>9`-!<.Mt!=l3nuuOoutAJv&$p:u("
"#:7vDrdF%3%4N9/'Jbt4!!+%'!YOuu!!!%#uuFYWu<]m#t@WPuu>M-.uYcY,uY4:'#9c*v#rh=&t]%Z#sCe.q!YP.#t@j^*rf#'.v8fJp(b<6)!Y*m0uX]lp"
"txos!'.4/>!Z0M'!]F;Mtwisdnm9DRv8.Ju#;[5v!vLA#!v'G%uuOT.rbqmo!ul7%!!G(,$n^ce%O5-tuv0Y1uYlJ6!=*`s$o>FxuX]ft!Wrmm!vM69!!GD&"
"t]7Gn!=4.#!ul=.v9Xuw!!!1>utADp!=G.%#VhY#utS`uv8fm#!!+*x!YFrs!=P%#r'DfI!uc7'sCn7su9T0ErF0ThuXp4-!!uS%!Y3om%o1+Lt%7Vh#:_S$"
"!Y<rvrc5je$R&ohuZLx1!!3xu!<xot#WI$&s`)Jn#8x]v!!G:7uA<jGu<.Q%s`2GvutSZ!!!=1!!uP1$uXgf5$SZi(twrvhlo1TOj%';xnqdQ'!w>3E!XS!-"
"(gu02twDKGu<>6'#V9D2)&:ih$nBp%!ZCf,uY!(#!Xf7h!!4D,!=4*ruuOSlutJAssapi7#s#](uYPD*!#'Y,uYG9x$7-'/rG-1ns&hdm'g/h!n66RO$7n@8"
"%PEF5!=4(-!!c'ttxAv$s'dHZ#V_P%#9O]vtv!FQr)3bNt>68!uYlFr#:0J!#V8untA.]itA%Vs#rUV$usjE!pM+Nnr+[j(!<.Dx!!=3h!!+$ppLJkOt$WAq"
"s`2!fq%j,9mna)6jA:^`!AN/:!Y**]&O9W8ol.qQr)s<u!v0Iut!M!x!uY.$#tX&B!Y*p#!<SMhuY=!!$7,r*n6I0Y'-fC.qeXt]s&_^g!vLP$uuG-x!!4$x"
"s`EDt&MT/Pt@;GttA.cn!pWS@uu3v!!!41%!!!%$!!+A.!==(!uuF.m$6qP&#V'@o&M.01t%g=+sCwN!v9P7$!=4='!=<ot%3vXguuP!!s`EGw#VV<;!!=A'"
"!XAJs!=cJ'uX7Gf$5u%%#W,LwuXocu#WI$&u=*lf%ls<3#:qu-!=lA1!XA=i!=+4!*>p/ct@NSw!v0Iu!<_RS%m7I-$6_3s!<oj)#:9Y0s`;Du!=<`u!!=G)"
"lvf#poQ48ltAg$P!ukcfv8f`vqbw<p%l20#!!4Cx!we2x$o[FCu#'l2he1WY$T26.*]sAR#UuV5pL7_^usa.p*!3'*!<pGI!w$-Gt[V^e%RGZDu=!*x!Y=$v"
"+;Gt*#wi+B$7IFEtB!f0u[I*##VqJ#uul^=s(EirscNBTrc>plqJr:k(F2tkt!`K)qHT2t#9tc_%3nCCqIFXPnnI0v&k9QO#V_i7q+D]/t>Ij7%j_IQ$TsO1"
"%OvkZ)^(rIu!4@jp/ECP#W5I[-79@drEuH`qf0/l!UxkvtAB6go5!b9$pW3$$7wqLu;sg)-Q^!2!A)F#&Km]&!!lr9$n04n%nZ55s_5/lrEuEq%m$_nq0XG-"
"$TE_9!>9J,pim8)$n/ut#u/T]u:cqVuss4f#V_Y$#:Lu()_g_'$8;<J!=cM2nOo^4%lj-$t^4c>q.D:su;W(qmV@6]t%%fu$6q<v#VLV$s_nJrs_[#Fut]=n"
"qfiJnsDNQ+sDam7$T28vqfBeK(*38l$75A-$TaqN(FF_+#7DB_nQr@ctv[/;uXpJ9uZ'12&0Vf5rauTm!t%1n)B)o(sBrH,!vUm@s^g_M#u8EBu=+1*uXK$v"
"(*XC<%l0ud'-A[Et$;m-tD$C+!=4'u$RU`vrcn]suW2).!<8A1#V0uR%n4pP#5B-S#$r`Lom!Q`t[WB-qg>HpqdIuXp1H5B#q=.,*&-p#'0RoU!v'f(t&+lE"
"t@X$T$Uq!RpO$.3rG@+`!ZV31#8-ge!wx;6&i,xKmU9!FuYOYV&O')F$SHtr2a#VU!=uY%!>(00!wR<>)(=_%&1$UV$S,UNhJnrv$T;-:t[N,&oNZrfpM!R5"
"&Me`&v8SQ(o4gHm(d>85nR-Ctt@sv*mt^pk#<jC2-njs8us`5L!vCYIrF(/8ntFJ8sEAp(urukWqiC*,t]-Qbs',F+)D4U,s]XIJ$Qb!x'*^Z9(-)Sd&hLDL"
"$PR;Mu!*xx$53sRtB5$:s&_2^t>Q^ltw1ahsapP-'Kh>/%lj-=uuu[v#rqf@!Y+%-(E[i.+;4_D!ubri#8f`r,81;;#VD3T#s[1;s&BLE#;wkCu=G:'v8fg*"
"v8o=g&VFDh(+'TQr+@g)$Vm=>!!*lmusj=rsC[4dpM>#!&2,4gr%820(Gq8M&hiOnsAc*%%nGE:q/@7w)(dm/&j*[*!W;=rpMPat!vV0At&=.,qg[Gnt[jlt"
"t&Y`!uwdr#$3V3Q$7drFrxSq1mOt`,s(O@tutxm,!@ee@uWivepKNtor+o%6%5/5%sa.rssE-ssuu37iu<p=%$R8xu$5Fj[!>`('t[:/W#9Fg2![w_HtA%m2"
"sCeW<%5Se3uv'i,%4(u+s).j%!=li<tY&wm#qlM(t>w4`&1.[<sD1vT&M][;t$aid%Q7[.&1J[3v9++.t[WQ&s'n:p'HiV(rFLn)#:i'5!Yu=%'fl//urvvs"
"uu47=qIYsnsapS9t[(dU!$,oEuUTnb*$4Qb$pj9'!>rnIr^[$dnRRCZ!<]+TutAGpo4p2iu<K6DqfCmv&Km*l',1I`'L#sht^!6_uwweA%l:V(&KvJ,&NG8I"
"#;IRPuWjjB!v_YB#X)$%q-PX'#q*7d+vOXwrcw;.)_U;B#;-6!u[>U.rF0E^$pEga%mJbEu>0J-u<A7^!;hO>'*pPSqHxqct$E=m(,!sw!@J><![@UJ#:9D&"
"!ulG3$R9G.(G9NauYYP.!!*:j!A;t7uYc7#uv_l3t>Q^i!`Vx^qKIrw$UB;2s)%d+&i7O:v9=17!ZV-1&Jpumph8<&!@n_1v9<cWu<xxtr*i%_&n&boEaj,J"
"'fkC*qIYBj!V=eTt&,RN#9c3t!>9]&#t2_7rE=#X#T7`[uYF]p&iIeot@;(Vu=3u]#T$a[+!orat@X.0%PVx#p.wRYp-&2-tZQq5rdXP7!#V,s+vOPDtw2Ao"
"qL*G6nRw@V$6gnA4u'&1'H'cm#3[lA(c8pdpNj.(hJ-mOuV6s[kw'Lssx+<'*<-6`s$&@($4xo[l[FBr!VdX=rDTZov944#s&q^j%6PKSs)'$Lt@(T^uY*Vt"
"#:0S3txA.c$UpAu)(4aY%4_rMt@N^,mV@-ct%pu0t#dj],pCd`$psKW-8v-;tApM)//gc]u>MtN!ssjX%QokR!ss.o-RW8%u>`$0%m]F(&KI*I-SgGKu[n<a"
"#8-QBv7(KT#nZZwt$;>&lvnCOu<xa/![5l,t[W:qu>qS,+#YOS,:;^&sEK('pi!)k$P5jepk$4]%5Avv!v'6inoEXl'KC_JuZ+17*B6K%,<e;H&OAF^tw15]"
"#sHbu$oP.Vbx2IRt>e2#t=/[=r_VMFo3:V]0hL%l%ikB6&0E@0tZm><qI+#]sC,KvuWMvr&2c^SpM!Tct#QR$rdF=.o2nObt$WYs#roT.!v'r#&1K85!=+V8"
"$n&uG!u)jFv8]=guXfcxsET6b%PNL<u:m>HuWjj;$6'(&t>mH^'gqNO!vU74%lXQUp0fnb(G^e5tu8eL%3,Uq+#46O#oUnh&j*e.t>4nQj=si5(FkX&s`j7r"
"-roZcu#Cl2#WI[Bt$NAp'L#T2!=*=Su=Y=Iv9+-m';v7Y'D4l:s_QQYudT'c3x36D,r*.2!w6*4uv0ee#6Gnf%4ti+!sDWgs:vku#r%>OuRqp`!`W0]!:)ov"
"-)_ek%_Ae=phoeJ#GU=#6QKUQ0HYiJ$TE3+!Ab7i!rd5m%Q_qEu7eoRuQ3/w#D4OM!owDq!cr5!!SN's'.$.!]T79$fPn$nZ;5pZk$pY&#orh2FBgv/LL0^_"
"/e4W14v$j$m:lGRsJ)5aW*QM[@o>Ae+uFICsGa&kKjoFptx$)J$7+uq+uxD<*:luis%Il.'I%;t');v$"
;
static constexpr float NOP_B1[64] = {-0.000983f,0.017333f,-0.370323f,-0.417429f,-0.411429f,-0.037274f,-0.207447f,0.077952f,-0.016585f,-0.059256f,-0.468141f,-0.091285f,-0.207633f,-0.250696f,-0.101565f,0.264148f,0.235057f,0.543795f,0.054689f,-0.085527f,-0.019350f,0.205033f,-0.471990f,-0.000919f,-0.222270f,-0.299888f,-0.046119f,-0.109028f,-0.117837f,-0.242711f,-0.113655f,-0.068386f,-0.276215f,-0.010127f,0.060724f,-0.474729f,-0.024902f,0.132220f,-0.036746f,-0.166471f,0.133857f,-0.096220f,-0.359718f,-0.347252f,0.045454f,-0.053209f,-0.517369f,-0.105438f,-0.309140f,-0.596487f,-0.434214f,0.259736f,-0.144076f,-0.310301f,-0.092446f,-0.233884f,-0.464545f,-0.268213f,-0.341175f,0.135462f,0.386012f,-0.016052f,-0.049364f,0.355537f};
static constexpr float NOP_B2[32] = {-0.167590f,-0.175883f,-0.037917f,-0.219675f,-0.049919f,-0.023674f,-0.299509f,-0.369370f,0.096771f,-0.350107f,0.281999f,0.109082f,0.154915f,-0.474918f,-0.272699f,-0.110925f,-0.140510f,-0.085302f,-0.355230f,0.004536f,-0.096408f,0.051832f,-0.223234f,0.049876f,-0.094475f,-0.348414f,0.207243f,-0.109942f,0.323647f,-0.171313f,-0.471336f,-0.377451f};
static constexpr float NOP_B3[7] = {0.019215f,-0.035015f,0.080832f,-0.063756f,-0.201306f,-0.473075f,0.192057f};
static inline float hsilu(float z) {
	float g = (z + 3.0f) * (1.0f / 6.0f);
	return g <= 0.0f ? 0.0f : (g >= 1.0f ? z : z * g);
}
static inline float clampf(float v, float lo, float hi) {
	return v < lo ? lo : (v > hi ? hi : v);
}
static inline double fast_sig(float z) {
	float c = clampf(z, -12.0f, 12.0f);
	return 1.0 / (1.0 + std::exp(-double(c)));
}

struct Predictor {
	float W1[H1][N_IN];
	float B1[H1];
	float W2[H2][H1];
	float B2[H2];
	float W3[N_OUT][H2];
	float B3[N_OUT];

	void load() {
		int8_t w[H1 * N_IN + H2 * H1 + N_OUT * H2];
		decode_b85(NOP_W_B85, w, int(sizeof(w)));
		const int8_t* p1 = w;
		const int8_t* p2 = p1 + H1 * N_IN;
		const int8_t* p3 = p2 + H2 * H1;
		for (int j = 0; j < H1; ++j) {
			B1[j] = NOP_B1[j];
			for (int i = 0; i < N_IN; ++i) W1[j][i] = float(p1[j * N_IN + i]) * NOP_S1;
		}
		for (int k = 0; k < H2; ++k) {
			B2[k] = NOP_B2[k];
			for (int j = 0; j < H1; ++j) W2[k][j] = float(p2[k * H1 + j]) * NOP_S2;
		}
		for (int o = 0; o < N_OUT; ++o) {
			B3[o] = NOP_B3[o];
			for (int k = 0; k < H2; ++k) W3[o][k] = float(p3[o * H2 + k]) * NOP_S3[o];
		}
	}

	void infer(const float x[N_IN], float out[N_OUT]) const {
		float h1[H1], h2[H2];
		for (int j = 0; j < H1; ++j) {
			float acc = B1[j];
			const float* wj = W1[j];
			for (int i = 0; i < N_IN; ++i) acc += wj[i] * x[i];
			h1[j] = hsilu(acc);
		}
		for (int k = 0; k < H2; ++k) {
			float acc = B2[k];
			const float* wk = W2[k];
			for (int j = 0; j < H1; ++j) acc += wk[j] * h1[j];
			h2[k] = hsilu(acc);
		}
		for (int o = 0; o < N_OUT; ++o) {
			float acc = B3[o];
			const float* wo = W3[o];
			for (int k = 0; k < H2; ++k) acc += wo[k] * h2[k];
			out[o] = acc;
		}
	}
};
}

namespace nnue_val {
static constexpr int N_CTX = 14;
static constexpr int N_POS = 22;
static constexpr int N_IN  = 36;

static constexpr float NN_FFA_S1 = 0.019147f;
static constexpr float NN_FFA_S2 = 0.010693f;
static constexpr float NN_FFA_S3 = 0.003154f;
static constexpr char NN_FFA_W_B85[] =
"(G'H2np%tr&M]-FoN5rc*H+V^#T6geq3W8*t]p]@+xIK4utp'v'L@@Z)_^2mkA!1Q#XEU5!uO]nsE.m((bOF>#8xj$qK@E,t^QF:!@,i1$nLFk!rfrQ!vM/u"
"t<OeCnTpE6&S,sMiG*4a(`Dep*]afLt_MLC!X.j9rE*x0s]X60l[X2w#r8Ap)%eFp&M.U%+Ul&4sAY2O#7O!Pp1!(u*[Zj9!<74_(EgE9'ggb%rab_QlX+`T"
"%SDV>#<D]2)*SVfp.HV6.k8`Ys$$lC.Lqd[phRSPdoPs)(E[Uqs!>Gfol'a5qFdcP#qXpin6Qo]%O5D(.R.DW'-.<)$7HG#'.)`#(*G,FuX-pauYG=8!Y*P^"
"$U.n/j&db[!=kcv(aoEruXeae#W$LVsG(UR&jl,/(Fu5F*$w4MnQh2%!ukxr'/`!>!>9'N%OvFe!ulP%&ifO:$TNw2nJn:r(a-A1%P2U=,s/`7oiV$rm;FR$"
"nRmr;3!n<Lq0*VO&cD,X&l5m%idTDT(bY#@k=Hb&tv4_L#YU%*$7$0cjAM&Gt]Ag=sBBo,u#0`4j$Pbl#WI[O$oGcd$Qbonu<fm1u;j:n%R57ZuW1'Aj'Oil"
"'c+xsmQIBFn7WOE(Hva6!;)T+#TRvQqgIcb&0i*s!Y+SGhfS!UqK&u3,sM#c)wqQ'sDN4P.8UAE>Uu8%rF/.&L+85Ffk/L.sC!&urC1r*nSWkr(b=/lqh)J("
"'bg(Oq,fUol!UJSp*_OpkvOs6.P5_MpMm.or-h*2tBZe/)%mrVsAb$C]5oj,s&:PC&3U&,&L(Xu+An2k#W@$aj(C6Y!uv'N*CbwU$69o:#sH-_pkx0tpj(H,"
"rGI%e&1AX=t%A^5enb6<#<X+Z=u!T6rbghN,Y:V*t<*L`p5q#utAorsmo>o#idhS7$UBH%(cqs0f2E'Fo2RF@ok1rP+uSoFmro8jtu/hY#tE5hv87Vhs&8_O"
"!r+_HkudXC,X+YE/M1[i!V>X1luVIYrDA<hqeO(O#VC]3s'wDqv871a-85wp()wkxqePHesB',UnqdE%t>5j]r)3h[(c94]nTALw*[e:H)'Bt2$5Z/MeX0e("
"k@AHDqFZli1`5'HkZiqFmp+MW#X(M&sa.]n!xNea3[S3'$sUvNpHb0+rd)uo.P[5_o2QY4oO*,f(c/[<*]:rllW/8!n4FQ6'3t:Q((sU)eP0B8n4lPi!:mdx"
"u!,00(H[1TqKI7hp0-[v$8sQIt#6j)lUGu0!A(61-R3fXabStO(dR+d%NMtC9gZ_anmTTdt&!]1!^T(pj[tbltveJxu]2L!*x(^Xrfl%*!tS!w*'cTl&KH!<"
"fQj.`)`5s5t>ZW[&Jpcwpic@%)`dH;s^KXa,YNWJqGs<SsE^%&!ukr`s]k3Es_I;+p2ME-om=^V-nt%:u];F35tBRXi)0>dfiw+(uX03m$7,f>!wx)K#tE,r"
"/O<a^%1FdD*]VN0r]8;Mu]G(:'iMm.tZ+nF*r3genmhiDmUK)&uYlSM%mR_xrEv+S,#K5.mWjkFlYM37$SQqw![A8]o2ZrW$mY9T)^tF(1I#+k!;iW^!<J;*"
"s)pJ+v94%+uXg.4qg-Sh,<,^w+u.1Cq-<]#t`,7'#;Z0wmqU.:qd6iOrGR=v$QOB.k>:kk&M]w,$o#o**'FD)$8(l7utpM4v6vI$#;6$0Z$(OQu=<fF3&V=@"
"tw0eb.p:'D'-@eunT^Qu!!Frp&kTTrh.p@krD6S9+!.cRtBtl2+=]]8+v3PE+sYI1%m7&a*@-!Ps',v@sCQ91o4LYw+>F!S*Csg7!Z1U<*vhWP%RXw[pJcvc"
"v6Ye[&MB=h*$w!J%5TN<k!nE<qd7`!qGW3P%N&up)CqZVrF_>4(a6oC#tEL;s%Wo>fk]uJtvem5&j=^vs[ei'+XAx`rb0Qut#Gqg#W[IIpj(24rEPaa$R`<!"
"!<p4)p1+dk!=u@Q,8a(%t#,Bw'+I0;r_M1Rj[56(np&eZ$pNF',rag3+^1w<sCdTE$9];hs$70Bj(&(c2+p2c#q2H%(IEMW$PJJv&JgVS!tJ^.![]N:)CqE4"
"ZXNs5&jkh6(a$6m&.K(ZrEu^_!XJK(uv`O'-6bn`/MN2`hI1HUv9=`7#sdesj@b9q$T)X>sB`Prt_VC8kZ;Bor,2j6'bp4QuXK!##W63A(H-!=)(HDkrbLQJ"
"r+S(++$V4k3[7@6jbM@atxA(ns&KwcutJ8*!<JJgqI+C!k<'<M#9OGrgfW+-qipr;v9<4huXq-W+XVBCq.`a:$!+2Tt$Wg&pKj7Jp3[Z#kBi`D0.nRKqeYEk"
"$7wWs%OQ]7$q^>;!%:x'!tJdGq+WnsojeO>0-1-Nu:lqH1DGY:u!lFXojPiu#:Uu0phSbgt&uo[t<<6i%oUpL&hh]Bs_@4WtxT%Dq/@YSom+mtut.!nmVHoR"
"+p#R^l<5OS!!1Tuusj^3sbu<-kZjZOq-=q,uVPCd$8O5R&0`f+t#G&lqK[SY%o'g)#VBa#'N&6T+vXS3u]t2]/MrX[b;`;x$:umG$o5tbv8T:*q-YU,.m2/T"
"#T-vjo2ZisfNkL*'h#aBuYcfY$TDwx$pVi9!vD*C$VdJhuVdt%mq_lt$mF:m#pT!)om=W`&LF/@n:WY%ieHnApMPpt-7qL:!!Pn.%N8]p*^J!1'KS39&iA@8"
"p3-Vtt]pD#mpc4<%OHu)v9*a>ic3ua-Olh1(aZcU#UGCf/0,IY*xV28kYHeBdU79D%n=gW;_wL-k_o8q(+&$C&ha2wl<bs6&iJm]-TPV(+V.tu'MOQPs%Ftc"
"m9'Lp-ox1joNnU[$6Ur$#71KtmqMLS%6QceoP8<0)BEhg!6i9b1.V.G)#GW+!uXm+3=IF,gh+bU!r@!^u@[2R%PCfi#Vrq=r'ax)$47m(*v]S.-q)E]&J8Jo"
"k]4lfgj>vx*q@#x$ukPG(.7P^+Cp4iqJ0ak1G)nt)*L#Xt)WN&%WQ&q2DAXirH;4unu^@etYBq9jC=:<&R(&L#!gm<rb9&Z$q%AV$SZl*o23>Xrcvb%5p*bs"
"05CR[rIndooPxnT3=gK4s<^aL-XBO5uZ9_flv8/(qG)<W(*GBMdUxC8t^d30'/9,<%4;bT![%q$'iFOit@E!kqG:ch(**e<t@E1`uXBAOpJ5``f1wCfhfS%M"
"$6C*s*$!U%)a0TJscMx5&c0RD*&7%G'ef<(*YjJ&.n$kH)De.9d=<+LnNsw'rA@6l'j]j*f6B$teU!0-rIK.QoiiD9%TfD$v7iNntxKJG0.IqF-h@P2p.dYY"
"tAejcnYih&s(NNP!]Q6!/lLG:fMw4&fS*JK)c=J%*DV_*l^+,a&6BIB!<S>er,DTBrCj0X%pI=M0HdthpR6H;q/%D3rD%3CpPl-6qecw5hK3P^u!e5Q$L;:+"
"(HQU!!=Q'em9;I(p0I<qu;De(id/!>,qp1_73aPTqL*A(nMGkV*^-^Aq-+s6*!VPBuUor5u;a7loQJ9glsq0V*Tp:%$Qv-`fp(h.)++XH((@Rw*FX=^&f/7:"
"h0/PNdX,v-nSj@s%J+'h!;Vdrnt!No.44r:/Phxkuq^_@s*Zb'*CXFrt]B1YoNd4NgMNGX(gl[q8Khk<!x2kC2c/3Wq+(oEmZUQfsE_@At@t:+,Uxr4$4&0q"
"!<8P%+!>&D(GhQ*nW$^2#8Ja(nPk4tqk0ko*wmK>uuO7gt$t(HpLpsqq*Q+@hI1s[!YuJ4*As!.&gPT1tYhCD.j[vQ`h_)a%OG1ag1%Z.lvma%3^Y5i2B@*8"
"nnmG%%k5qrl@cvU!&BT]r)Y[Q#7V@#sF*d+tb:'l$o>Y.!=!+)uZ0o7%1<._#9X=X+A-2btA841#sR-7txA.ts`)Z($SZ`.!:dm^u=Pf@rc#sqs%PR.rF_Ns"
"*#&jgf4ush$:w+3tC&I_l#Ie6t9d7]3&iSS%14$GbB]0:!ZiF<a(IXVnTBC.^N=l`&OVA.jD.ji.4n>Yo27FAq,C)-'JEOW!Xx`lr)P@%#9cl!$s0d`%O>Fq"
"',`J%rE<$F%Q@qe$8P`K)bRv&u:w#2lTCeDu!<m6%5%_:%k+M@s$6YJ!V4h`rb9dg!Z'Y*!uu%'$p)U7!=YS)#:iU6&j*Ku)bIp9p0%XN#:'<w)ENJb$pN'0"
"sDXP8$p2$9pk5gm,Vt11tA.v2np_N@sxuBnpiPh&p21(x(*Xn:'kHn#tXac$*xVWHu!dC/#s#_n#:'1&k!nX,noaneib/!$u!+JS)_92M)['AL&K@$U%UGX("
"lu9]M+Z)pN7je1nt^=Fr0M>%]rH<=&jbMkW*_<S9+tUp]pK:Fq&1g#F)bBCK%lrr5o5YQm$U.h-tAS%R'f=WX&1g/1r(f4&&.Jarp0h,%!#1,sr-pS;v6R:h"
"[lB*K&1]8rnokjA((kdcj$brOp-UiOn7a9m#!T&#.4!]YghR%&0k&I61+n_8pLIA0t)XB+&I08t2]_A-s`)>/%iQIEb=`I>s`b(OtB=+b#T>kR!u59fm<C1r"
"j*(RP'-.L1oPg;UsaB]*,U$q8,qRWJ$69=Y#r'AA+;mQ&uv'6f*%*$Z+x@EWmWNnTluio*nq3[Ru9^65&k_8;*)$ZYfO8hfm8tQakD3jpuYQ*8'N7uJ!Z0kp"
"#qXK0%lDhuu!l[jmt&Wr%Q%3.tvZKot[EPk%mfh4v5T*]u<Alqr*UWc$nr6Ct[):k#;>0l$nq7'u!3ojek2b`m@_/BmZ:r]$r+^Fp2MDu,:#@(,$!=R2@<!l"
"%mo8d+[(w2uu3SPsbm@Ttv=3;rg:5C&jNRoj<K;f-6<*S/jeF#u>i'+oVRnM%fXc:up1`dp.vPJ%3lxkpNL5-h/2^6pNVvHuv1k[a'/;,$6i@a#uqMWqH8*1"
"9l5>!pK3Bn/N7&q!=X]x+#G72#85X<2>7mc+V7RS)`mQ>q3Npc!<IaCoi9]K&+&CkoLO;D'M=Er-7r@Hs$R6q&e`Etp09mc+Adn$9chhmj`C3Biah9)oi&K<"
")cu_U(fnm=82:Ec$pum%j](#C#XEFP%O*ET)bIQdpN98Wt<k6mnjamPqcsImmR(Np$5c(L+<)Jpo0<W]%57-Y$;a<@+wrR:,:=eLu<xPW!>0qZ![d*L)xv=n"
"n3f^kpj:56kY@EA#5J.R'c=vL'G<ZD%3Q14tZ#a]tYLnH)e[pE#t2F-u=GG$*^$^8oN@Rdt)PM1!YX>,-qNNpo1BMR3]uBNu<f>=/lq+Ps_#8Q)cXlR+ZF:Z"
"jG.vtmTks+&5tS5s=YE4#U3^!tC:@IrL-Qm+mR@fo55#Ft%9RQ)_]t=tZ]%@%28QMs'R!a#sQOsk[A%r'f2iEZtOD3&4nr(/O]8B'i)`KnqYvape0G9.P#l."
"qKw`i,sfg!q-uvktY08=%lD]('.sOs*%'Nv!;D5K'hw7Q%42b3uY!SO((hYq$S-0())2.Fnpg)xu8k[Alu:Iv'Ki(Tgi_&lr*BqD'-w16r(o-R!Yu1Ju#qY%"
"nn4vDn0^6[nV(.ku>2,R*@#,3t[V^j$O1))lZ%Qt1QZp.k%M=$1dHS[4Y0pWl>PiK/MWnBLU<%I@1K!J"
;
static constexpr float NN_FFA_B1[64] = {0.041425f,-0.076023f,0.068515f,-0.062506f,0.028277f,-0.011054f,-0.068120f,-0.022481f,0.078367f,0.072743f,0.050625f,0.027928f,-0.026384f,-0.004329f,-0.097482f,-0.449561f,0.107087f,0.026097f,-0.147232f,-0.176924f,-0.067473f,-0.011662f,0.046533f,-0.109753f,-0.086263f,0.018222f,-0.025811f,-0.143468f,-0.066359f,-0.070466f,-0.068973f,-0.174414f,-0.013291f,0.063687f,-0.192645f,-0.017538f,0.001575f,-0.268919f,-0.252449f,0.090836f,-0.040834f,-0.120017f,0.018449f,-0.130584f,-0.057893f,-0.047775f,-0.012585f,0.024219f,-0.089133f,0.003682f,0.009166f,-0.035622f,-0.042379f,0.072032f,-0.085849f,-0.036510f,0.071991f,-0.064496f,-0.117907f,0.037492f,-0.001780f,-0.089646f,-0.046955f,-0.031358f};
static constexpr float NN_FFA_B2[32] = {-0.104339f,-0.113086f,-0.037503f,-0.053736f,-0.115834f,-0.039575f,-0.152028f,-0.024188f,-0.063439f,-0.041316f,-0.166714f,-0.008514f,-0.045872f,-0.091677f,0.036639f,-0.021024f,-0.113146f,-0.048223f,-0.182882f,-0.160637f,-0.042208f,0.008495f,-0.121824f,-0.066925f,-0.295173f,-0.086140f,-0.167258f,-0.147857f,-0.054932f,-0.162858f,0.041707f,-0.099649f};
static constexpr float NN_FFA_B3 = 0.075685f;

static constexpr float NN_DUEL_S1 = 0.022457f;
static constexpr float NN_DUEL_S2 = 0.010810f;
static constexpr float NN_DUEL_S3 = 0.004418f;
static constexpr char NN_DUEL_W_B85[] =
"rH=[pqLF.)s_ZdiuT;%U(G'^7o=P%Hu%W#W0J@X]s&LNwu@e&ws&_)fs%b9JuC,uitwDjd*(COitw(HsmU0PLuw!P6lvp):k!ngDg.XkSt]@akq`GK&iFJfr"
"v86ajnnQGQoMqJd#9PG0lYM9uuZTJj)c!*@pKW6_u@Ik-nkA,Auu2d+rfQ3MnnE3C#<2h@rF_Wb#=K![/l&Kk&inF[#ttKG%P1Iv*'dX:n@E^(#T7B;qI=KV"
"!uc!4t>R2=qcUrur`ni2s'@8!,n8wR-8>wip0Abc(+haJs%<@T'hn];sGt`qq*I_wi*RHbpKV(WnnoI/lXPfiu;00;!`1VD&NOn4!]uJT%R+B53%c5=nRS8h"
"sYlHM*@Y/U*!O>hu=!:,n44Gk)`XwXv9Gnu#9V@<q+j<ao4KF:'+w03r)bCA)(581')<iSnjFMTqg#pP-lrE1cZ48g%Q@r2sbm3CpJeth'gLdIo6DlVuRp^U"
"tZRDe)AIIw&jv7P%K`>br+@Sd$j!*4nr(Z)&hWI1v9WpEu]O5D#qm_4o18N0#=&/6picWn$n/oj((M]#$6/m.n3BA]uqM+v*A1jPuvUxM'ex[:&i-Ld(cfwZ"
"mwgb9qeY^qoS[Vj#:LJ0+B),h%2osa#:'i3q,SLa##=ctu[-*E%ncTJt@`p[$VMYO!vT`q$#V%ku;*('pO#TZ(s`Q.oS6s(!>hksqEK^D&hM9[',N&q#ZQPG"
"t[:Kvt@;j(#R0@$sD*9tnkxjG-TZO4#7hOB,T9KX)BtO@k=ZU7!7d:nv7tl_%jUA!h(',8*%(vVjE+cL-U&7:&d$)p+$LXV#kwJTuUI;#t[N7q$jOqiml@8;"
"$4f+ssDb(#t^:X3uwxQ2'-]n/!(`fFs&9Exdpr`Escp=C!:F_t57%OLr,(T2t!CHu#r'0t!:3(;u8)uB+<a%Xt>wdAoQw+6txw)G&4oU/(g+r0$l5t`urZn$"
"sCR.Z)An+.+T>l]oMC%:-qNEP#%:=Frb92m'GH3[(c8hC!#V94)][t]s_#KQ#qrF(+u%PO&5)S5n6,ob#oq9A,'!E/#9+'rpK:`[)8,gft=g[cfMo0Y*ZI7p"
"2%`<NmQ#;it`2sunSF2<+nF!;T4;9mp09;>%p@rS.2Cn&rDo0Icv*UPpgt6&$5OG^(eVopr_kU3t]__V'-^sai,g]hnmp&2*](pE(f6Yw%SLd4i)i5=*xt0g"
"*`0tO3@KEb'gTTqoQlHWp21^>rc-T!!@=uV-o/:['GP.Xu=+uFqfBqooj#:Ko99_]%jgoq!>&j,lv-08q*H:Wk,TnNu:+LBt>-Dp+BadI%jB88(,$MUo9sSe"
"jDK.<%Oc[iLPH<R!shR7#rN*'fm)YOni=.4om4t:qLbUjtBGIl#rq%!!G0>m'LYmirf$Et+=]xB)EaADlx8t)(d5QAo0c=Vr@u`W!(s0c%4Lxd'ghW3,tH8m"
"t%-sZpf+m>up).B$qAeK#s=7gs](g'rAUJYpilNau:>Ku!:-N'v5K'G!*m;<h2)#fv8RjM#>O)b#7rmK)^EM%k%HLHs`(a2t=:,)fLLK&qIl/M(an:1+rB<%"
"s[/)tv8%2)-<LpDolTF/uo[(J$/QE-%f!$Lu<e^[#VLl+t]Sd1c:/N8#<F&Zu=<ic.Sla/ur*:4!4^)'!(riFuYlo/pLp>S3$&I%i+F7fuv@q(%k5:!scLG0"
"!t%K0b](Iu*>&U'!@75='.GZCgP:[;(ILaF#WwtR'F&Yhom4Ns#U+YO:[jr<saBl6$TD<nrd)fwtWI1M.Q(L/sB'Hul!CDY))j!L2^7)ZqJs:/qh<Y(+[0Ik"
"%4M_$,prB.!XoAIsv`:Pt#>Hp+peo;t`fvR&Mnxbi']fCnSlZCo6'pfm/n0x$R_J#t$*12oQc&DqIm8$)*8@qsA!&^okXU0&l-4LiaBkw%eJiRr+I:TlB%ON"
"%T>Dg3]ugJqKIYU$3a4s#Ukltr0p(;u;rd6)%]0;r&d1BopwPj*B%=A+wV2wm:oh(so,nJnS1%#t]%>#)^s[xlrM_>#WQY+%P0Aa(EA9Su<Sd0qJ`mEtZ5jo"
"'e[Oi%5/Q.!V4X3!un>fu>;2%'/iG>l#x)]p4<D,#sHLks@f9N$rH!jun:risb,';%RtC0t;!I+t$im<0Cb-pk8d.u%KD>^s&gtbs_Fr%!X]%c&0M[m3^D>&"
"r-xisqHoL[![%,TrFi;&$l]Mk%k[0>s)`Nmmt/n<l^@rZ$mbcx#r`&`&iA[&v!&WVo3EX'rCU8.pk[j&$o6l+iDYbNq)%R#!tAYi$t^b;%ikfg!ub,U$P$5Q"
"p/N[V,:GbS$4mX[q,x0R!tg(2sBLEas'$&.h/<=;s#(Mjv8J]muvEWa+=p@;#To24fi@:D!!b:^#PaP;%5]Bfhc7]%(eF3I'ex0-*$4L+$PxZ,l[Enb'/TX%"
"qcrf5!wp)#rcf7Mt%hkJ)cbGBj'bf@%j%Wg#oa(nsZaLX%1Fa7kAm$`44*G:!t%4bn9e1]$TWXcr&Q`ToPJ[]%mBj[!=OiQ%j_SS&*ctZpNaf6+t(,3%3eUg"
"-VT.LqHIxK#SVH`uweqOsA4/U&i@Uxt=oYDlYDRWq-F,a!<x]jmTlfntBOu_!qKqiqA3lM#[;0V#!gjFu9L6'&KH0bp-_VI&OBh)%4s9-pKaCO#UPAAiLkZ^"
"#YxqDlWBJG)C_dvnq!w+1+a0E'I.nDs]*$Mn1wQarMONAtA]:i)(@SFuuPG2m8m0>&MSb1#ZPaEsDEH$taawE&iJ'!oocq#2'MFo+trAm!qB3SpKt-3dqTT]"
"pSNvFraY0/&O9Z/s(Nj&)b]4EkX&eElRJM8qD*&:#X+W0pO-+a&-;t4.8C]wp2qvN+v,eC#UasIpl*xI)'K,K$psq9!^&WKo5=X/-WQc#$1]Y@rb;!=#rA24"
"n2;&/n#Rad!9]@ct),@j-nl(%kYvwTa))392(&xw#veURkvaB1'Oe#fZ7:a>!wICC![KZHoj3ZRphsFhfmN1NiF-ca+Cp/OrF%i9jfv%s!sLU%hLBSY1f*e("
"m=w'sd>Jrpk]>@^oP$_wsD1d4_/K1x!Xp:n'BH;[u;Dics*<MTrIx>DjCW5IqLO*Pt][jV%Q#<ruu!M^pM!Hq+ti^3iHKk_-2-rZ&3`1%i,^(9u[xTG/g7d/"
"uUh*63,.>_n93h_&g*p^p0@M8pN`!Cp0.XP6QUBLjKH.Sn<2Jgu=k.g!a_ZIrElv^t'043ksOnki.28j$SvY$!ZLc+'-7'-$T;kGtx81.t[W(brau/aqec2b"
"#;@O=v8frnuYu7$t@;:x#9!:<(eE!2p1QH)qdotruuY=.%l;*.&0)65!=4:)!!=i2!v9<h!#Cc)tvQso!>_x+sC5a`t@Wg(!X7Dw!!*g,uvr0/tABA5v8os/"
"sBL2[!vC0x'fF63$od`(u<SJq$6_*q#9bp#$T263#W63/t#w1htvdjqrc#To!<f(j#9Ocfu=G9t%3mr0uu4A$s'5jt%R4&+r)<eY!ZLP%#sI<8%3HJ$s',Hb"
"qePBk$8)3.%QAF.t]SSf!YXuwt@Wluv9Ov$t%7Yx,Tr/=)E_Th.6IEq!=6/W#T@pcm4C-<`,wqOn;Bo*)$_lDqNn5E*KG;0&NtH5a:BX]t!%AFo4rMa*t63O"
"d<3J7i*]GS/11U]m8bxqa))*u,R^@hpPuF6'2_dKjbikfmx2SU!x3dJ!t&7@-6bPOeOXOF,q&%'peLVB!8OtK'2Jxe4ppa<okWIt!%'g=+:94qgaEHe#]/<:"
"mWENh)#3/TpkAlMnnIR=(KQ>ajBdt'j`J/,2$3^<jb0S.g6Dh<&2t;iqfsGQfQ8XjmRN^UtE=`23Zb;it>vKmu!)_!ifF]f$qhfJs&:gZ`+Cs$q+XeBra>X$"
"!XSSM,=jcv%7_=el!j#;>q3BZY6Jjcp/`c1-faEN]6A>=i*6nG,<#wK9bdZr]mB7a-X1=<l<I3q(a[Okk^2)9mwf@erE=#Q58drugN%1%pq>xe1)s>/,P@`="
"u:=0L*t6]UmthjE%iX%VhH6dEmpZ:,o25D2rK3m1#VM)lc%v#<3D3:)AiseAe'>cJ0T^JW$>Khar+7!C5Ppm1fHc(eXD+beiJ:nYs&:QioP&;bt(qJ^'1,5H"
"*>05B!Exh=*'ZT=)$/t=8HUW>m8ZA9/L@2Z%.6)8/3EbEm@8`581>OZ/JQOWk]m:1t;n(Z#SL-<l^[]+!=*PmpM+/m!Y3fp#s,S*s`jW$$S6$9tu^_^s`;s-"
"t@aT!uY!.$$TWI;u!3cs!=c.*(FF6&!uu:#rb_Bao2UN!u^qS=*[*IH-L.Le,sq6>+ZW2RlO60P%N1bJmlB`=TK9SnoqgcB-3GWX&LE-(sA2(P(I39;du<I`"
"v$E0ktJXbq4BHNfooQQ5-]c5^+:f(%sE&.1!SCB3%9a@`m:xwbd>pUZqCIvxgirm0,YjKk$l-1i&kWOasE/'v!YP1'rce;#%P;0;uX7Yv#9F4st$)B$#;6<I"
"#rUV(t#5Emt@2Gspi+L&saBJ%%3vr(u;Vsq)'BjrW_#iFeRi]N69=hk!^SsMl%:90qLkGGfk@udpfZepbZBZ(fmC)v!#&MS<Y884t)=+W-7&p1/1sHxn2'IH"
"!XS:g#;w-*!X.Pmu!+1'v9*Ys$7,Rm!wR30t@WGn$T;L<s`a]r#:`*+uY+(&utxlssCHw'#W-$(sDNB#9HAJ]4##+qhmLKYmstCX#$:.2%PjF4jwM#/+>#07"
"mqgxRZM2lrm#G(s1#DdHiGYqQ!USMMn6@f1()oO6uVch)3%=E9*t#Yc$jH<2(#gx:lUHCNg3FAn*K:rB3;EZYmk;``lrq'N>2UE]#8E2*om!wF^I<D7*a1al"
"+w8>#'m$Z^/02gn!q[oc'NCOgm8cT>!Z0G#5(<lt&7,WluAkpYseI$WhbhSjiaD&fh$u=@v8]^:s*71H,8;dW'PMBaYPA]p!;E8&4%/c>`$*f7+$8tpk!nvB"
"!UsY3%Si7V;,&/-VDoGl%ltKW)`PPjkaC=e9Kg4V(%EQrbb=&w&230$#n!e(qNQ0c+w^[dmWEhYtwF:#v6Yem1Cfco%kB2'*$dZmfMeV6('+Z^[OV5;/JY-G"
"t#>e!$Sw*/uVdn#%m7R5#9+=-ut]Pe!!uA$r*0vos'I!tuuYS*ralHp$R/i_#:91/s(E4ms`)^(uu=!-4:rxa#YogbmK-VZjA&fZhl4Vfu#X;Ru(D*h+>A%k"
")(=hH%n;Lsuwx7`,pj+xus/Jg:,j^kb%!x8tB^-erb&n*kwBg=.kBP,%4MP*J52C=q-OUU!wAB)#r.Pv#<PE&Bj*YF*%MB!t$;j88fdjZp.5.D-pek5>C93E"
"pHP`A(jF.<81vX9n8%qKqjQOb,U]sMuZK;(0NDvLs(Eg<*Z1!e0ao(VnqdKCl7=$0omc,u]Lx_bkEC;$T2LS$hh:2dmr$9`tvn.H'O!LQh(eM9#!%>V!<evA"
"sf;XL1HU)Iq*3jZ_hu]J,ng#koSeE$'/Ck)1as/W4^$!A!YY:$:JJng+&lsA!3wn[/iXi=>>'O!2cYwM"
;
static constexpr float NN_DUEL_B1[64] = {-0.056900f,-0.088993f,-0.177427f,0.035171f,-0.046380f,-0.134743f,-0.152163f,-0.070270f,-0.154751f,-0.076065f,-0.054178f,-0.017085f,-0.094593f,-0.106536f,-0.135896f,-0.017719f,0.042974f,-0.257259f,0.025584f,-0.061159f,-0.094969f,-0.154988f,0.073195f,-0.103793f,-0.053590f,-0.128775f,-0.103739f,-0.005357f,-0.060871f,-0.001504f,-0.107755f,0.088204f,-0.036106f,-0.207109f,-0.095049f,-0.116037f,0.209767f,-0.011601f,0.139986f,-0.233203f,-0.166342f,-0.048855f,0.083137f,-0.427077f,0.125165f,-0.048500f,0.015232f,0.023620f,-0.077061f,-0.226662f,-0.101566f,-0.078168f,0.086307f,-0.146638f,-0.135648f,-0.179982f,0.068176f,-0.072839f,-0.136690f,-0.073605f,-0.057518f,0.009839f,-0.166905f,-0.246236f};
static constexpr float NN_DUEL_B2[32] = {-0.267403f,-0.322679f,-0.257609f,-0.111635f,0.033564f,0.066131f,-0.000857f,-0.110126f,-0.237069f,-0.239474f,-0.065175f,-0.039442f,-0.341809f,-0.074713f,-0.329474f,-0.087964f,-0.137129f,-0.319643f,-0.254264f,-0.012975f,-0.269296f,-0.016456f,-0.185152f,-0.241367f,-0.327683f,-0.354937f,-0.156218f,-0.102333f,-0.278037f,-0.335218f,-0.096387f,-0.307878f};
static constexpr float NN_DUEL_B3 = 0.110419f;
template<int H1, int H2>
struct Eval {
	bool active = false;
	float W1[H1][N_IN];
	float B1[H1];
	float W2[H2][H1];
	float B2[H2];
	float W3[H2];
	float B3 = 0.0f;
	float h1_ctx[H1];

	void load(bool en, const char* b85, float s1, float s2, float s3,
			  const float* b1, const float* b2, float b3) {
		active = en;
		if (!active) return;
		int8_t w[H1 * N_IN + H2 * H1 + H2];
		nop::decode_b85(b85, w, int(sizeof(w)));
		const int8_t* p1 = w;
		const int8_t* p2 = p1 + H1 * N_IN;
		const int8_t* p3 = p2 + H2 * H1;
		for (int j = 0; j < H1; ++j) {
			B1[j] = b1[j];
			for (int i = 0; i < N_IN; ++i) W1[j][i] = float(p1[j * N_IN + i]) * s1;
		}
		for (int k = 0; k < H2; ++k) {
			B2[k] = b2[k];
			for (int j = 0; j < H1; ++j) W2[k][j] = float(p2[k * H1 + j]) * s2;
		}
		for (int k = 0; k < H2; ++k) W3[k] = float(p3[k]) * s3;
		B3 = b3;
	}

	void set_ctx(const float f_ctx[N_CTX]) {
		if (!active) return;
		for (int j = 0; j < H1; ++j) {
			float acc = B1[j];
			for (int i = 0; i < N_CTX; ++i) acc += W1[j][i] * f_ctx[i];
			h1_ctx[j] = acc;
		}
	}

	float eval_pos(const float f_pos[N_POS]) const {
		if (!active) return 0.0f;
		float h1[H1], h2[H2];
		for (int j = 0; j < H1; ++j) {
			float acc = h1_ctx[j];
			const float* wp = &W1[j][N_CTX];
			for (int i = 0; i < N_POS; ++i) acc += wp[i] * f_pos[i];
			h1[j] = nop::hsilu(acc);
		}
		for (int k = 0; k < H2; ++k) {
			float acc = B2[k];
			const float* wk = W2[k];
			for (int j = 0; j < H1; ++j) acc += wk[j] * h1[j];
			h2[k] = nop::hsilu(acc);
		}
		float z = B3;
		for (int k = 0; k < H2; ++k) z += W3[k] * h2[k];
		return nop::clampf(z, -4.5f, 4.5f);
	}
};
}

struct EnemyCloud {
	int k = -1;
	bool valid = false;
	bool invisible = false;
	bool occupied = false;
	bool contact_snapped = false;
	int n_br = 0;
	int best_m = 0;
	EnemyBranch br[NUM_MODES];
	i64 est_x = 0, est_y = 0, est_vx = 0, est_vy = 0;
	i64 est_st = S_FREE, est_timer = 0, est_cd = 0;
	Dart est_dart;
	i64 est_radius = 0;
	int ready_t = 0;
	double disarm_pressure = 0.0;
	int n_grass = 0;
	i64 gr_x[4], gr_y[4];
	double gr_w[4];
	bool nop_valid = false;
	i64 nop_dx4 = 0, nop_dy4 = 0, nop_dx8 = 0, nop_dy8 = 0;
	double nop_p_throw = 0.22, nop_p_dash = 0.10, nop_p_tm = 0.85;
	double arm_p[4] = {0.0, 0.0, 0.0, 0.0};
	i64 arm_x[4] = {}, arm_y[4] = {};
	i64 lag_cx[4] = {}, lag_cy[4] = {};
	i64 cx[CLOUD_H + 2] = {}, cy[CLOUD_H + 2] = {};
};

struct ThreatSeg {
	int owner;
	int dart_id;
	int kind;
	bool is_ret;
	bool can_block;
	i64 x0, y0, x1, y1;
	i64 buf;
	double weight;
	int rel_h;
	int see_h;
};

struct ThreatField {
	ThreatSeg segs[HORIZON][160];
	int cnt[HORIZON];
	bool has_known_soon = false;

	void clear() {
		for (int h = 0; h < HORIZON; ++h) cnt[h] = 0;
		has_known_soon = false;
	}
	inline void add(int h, const ThreatSeg& ts) {
		if (h >= 0 && h < HORIZON && cnt[h] < 160) {
			segs[h][cnt[h]++] = ts;
			if (ts.kind == 0 && h < 6) has_known_soon = true;
		}
	}
};

struct PredRec {
	bool valid = false;
	i64 t_obs = -1;
	int ctx = 0;
	i64 px4[NUM_MODES], py4[NUM_MODES];
	i64 px8[NUM_MODES], py8[NUM_MODES];
	i64 px12[NUM_MODES], py12[NUM_MODES];
};

struct Plan {
	Action act0;
	i64 mv1x = 0, mv1y = 0;
	i64 mv2x = 0, mv2y = 0;
	int turn_h = -1;
	int delay_melee_h = -1;
	int dm_stop_h = 0;
	i64 dm_ax = 1000, dm_ay = 0;
	int delay_throw_h = -1;
	i64 dt_ax = 1000, dt_ay = 0;
	int dash_melee_h = -1;
	bool half_speed = false;
	double score = -1e18;
};

struct AimCand {
	bool valid = false;
	i64 ax = 1000, ay = 0;
	int tgt_k = -1;
	double est_hit = 0.0;
	double score = -1e18;
};

struct Bot {
	GameInfo gi_;
	ArenaField field;

	i64 hist_t[HIST_LEN];
	Player hist_p[HIST_LEN];
	Dart hist_d[HIST_LEN];
	Action hist_act[HIST_LEN];

	i64 last_obs_x[MAXP], last_obs_y[MAXP];
	i64 last_obs_st[MAXP];
	i64 prev_dart_t[MAXP], prev_dart_x[MAXP], prev_dart_y[MAXP];
	int opp_blk_out[MAXP], opp_blk_call[MAXP], opp_blk_opps[MAXP], opp_dash_aggro[MAXP], opp_throw_cnt[MAXP], opp_slash_cnt[MAXP], opp_feint_cancel[MAXP];
	int opp_invis_steps[MAXP];
	bool my_dart_opp_seen[MAXP];
	i64 last_combat_t = 0;
	struct PatRec {
		i64 t = -100;
		i64 ex = 0, ey = 0;
		double ux = 1.0, uy = 0.0;
		float dist_m = 0.0f, lvx = 0.0f, lvy = 0.0f;
		uint8_t e_arm = 0, me_arm = 0, has4 = 0, has8 = 0;
		float ldx4 = 0.0f, ldy4 = 0.0f, ldx8 = 0.0f, ldy8 = 0.0f;
	};
	PatRec pat_buf[MAXP][96];
	int pat_head[MAXP];
	bool cur_pat_ok[MAXP];
	i64 cur_pat_dx4[MAXP], cur_pat_dy4[MAXP], cur_pat_dx8[MAXP], cur_pat_dy8[MAXP];
	inline bool is_low_blocker(int k) const {
		return opp_blk_out[k] == 0 && opp_blk_opps[k] >= 2;
	}
	inline double calc_blk_disc(int k, int he, int alive_e, bool fbk) const {
		bool pb = (opp_blk_out[k] >= 1) || fbk;
		bool hb = (opp_blk_out[k] >= 2) || fbk;
		bool ffa_m = (alive_e >= 2);
		if (hb) {
			if (he >= gi_.cfg.delay + 3) return 0.03;
			if (he == gi_.cfg.delay + 2) return 0.06;
			if (he == gi_.cfg.delay + 1) return 0.18;
			return 1.0;
		}
		if (pb) {
			if (he >= gi_.cfg.delay + 3) return 0.07;
			if (he == gi_.cfg.delay + 2) return 0.15;
			if (he == gi_.cfg.delay + 1) return 0.44;
			return 1.0;
		}
		double nb_u = (opp_blk_opps[k] >= 2) ? std::min(1.0, double(opp_blk_opps[k] - 1) / 3.0) : 0.0;
		if (he >= gi_.cfg.delay + 3) return (ffa_m ? 0.12 : 0.28) + nb_u * (ffa_m ? 0.16 : 0.26);
		if (he == gi_.cfg.delay + 2) return (ffa_m ? 0.25 : 0.50) + nb_u * (ffa_m ? 0.20 : 0.26);
		if (he == gi_.cfg.delay + 1) return (ffa_m ? 0.70 : 0.84) + nb_u * (ffa_m ? 0.14 : 0.10);
		return 1.0;
	}
	inline bool is_melee_rusher(int k, i64 t, int alive_e = 1) const {
		if (alive_e != 1 || opp_throw_cnt[k] >= 1) return false;
		return (opp_feint_cancel[k] >= 1) || (opp_dash_aggro[k] >= 2)
			|| (opp_dash_aggro[k] >= 1 && (opp_slash_cnt[k] >= 1 || opp_blk_out[k] >= 1 || t >= 38))
			|| (opp_slash_cnt[k] >= 2 && t >= 40);
	}
	inline bool is_feint_blocker(int k, int alive_e) const {
		return alive_e == 1 && opp_throw_cnt[k] == 0 &&
				(opp_feint_cancel[k] >= 1 || (opp_blk_out[k] >= 1 && (opp_dash_aggro[k] >= 1 || opp_slash_cnt[k] >= 1)));
	}
	inline bool own_slash_blocked(const Config& cf, const Map& live, i64 ts_abs, i64 x, i64 y) const {
		if (!cf.block || own_slash_t != ts_abs) return false;
		i64 dx = x - own_slash_x, dy = y - own_slash_y, dd = dx * dx + dy * dy;
		if (dd > cf.slash_reach * cf.slash_reach) return false;
		i64 dl = isqrt(dd);
		return (dl == 0 || (dx * own_slash_ax + dy * own_slash_ay) * 1000 >= cf.block_cos * dl * UNIT) &&
			   !wall_between(live, own_slash_x, own_slash_y, x, y);
	}
	inline bool step_dart_kin(const Config& cf, const Map& live, Dart& D, i64 ox, i64 oy,
							  i64& x0, i64& y0, i64& x1, i64& y1, bool& reach) const {
		i64 spd = dart_step_len(cf, D);
		x0 = D.x; y0 = D.y; x1 = x0; y1 = y0; reach = false;
		if (D.st == D_OUT) {
			i64 m1 = imin(spd, D.left);
			x1 = x0 + rdiv(D.vx * m1, UNIT); y1 = y0 + rdiv(D.vy * m1, UNIT);
			D.left -= m1;
		} else if (spd > 0) {
			i64 gx = ox - x0, gy = oy - y0, gl = ilen(gx, gy);
			if (gl <= spd) { x1 = ox; y1 = oy; reach = true; }
			else { x1 = x0 + rdiv(gx * spd, gl); y1 = y0 + rdiv(gy * spd, gl); }
		}
		i64 hx, hy;
		bool wh = (D.st == D_CALL && cf.recall_wall) ? false : seg_wall(live, x0, y0, x1, y1, hx, hy);
		if (wh) { x1 = hx; y1 = hy; reach = false; }
		return wh;
	}
	inline bool step_dart_out(const Config& cf, const Map& live, Dart& D,
							  i64& x0, i64& y0, i64& x1, i64& y1) const {
		i64 spd = dart_step_len(cf, D), m1 = imin(spd, D.left);
		x0 = D.x; y0 = D.y;
		x1 = x0 + rdiv(D.vx * m1, UNIT); y1 = y0 + rdiv(D.vy * m1, UNIT);
		i64 hx, hy;
		bool wh = seg_wall(live, x0, y0, x1, y1, hx, hy);
		if (wh) { x1 = hx; y1 = hy; D.left = 0; } else D.left -= m1;
		++D.age; D.x = x1; D.y = y1;
		return wh;
	}
	void emit_blind_ray(const Config& cf, const Map& live, ThreatField& tf, int k,
						i64 sx, i64 sy, i64 uax, i64 uay, i64 t_rel, i64 cur_t,
						i64 hit_prune, double pw, i64 buf, int rel_h, int see_h) const {
		Dart D; D.st = D_OUT; D.x = sx; D.y = sy; D.vx = uax; D.vy = uay; D.left = cf.range; D.age = 0;
		i64 pre = imax(i64(0), cur_t - t_rel);
		for (i64 pf = 0; pf < pre; ++pf) {
			i64 s = t_rel + pf, x0, y0, x1, y1;
			if (step_dart_out(cf, live, D, x0, y0, x1, y1)) return;
			if (hist_t[s % HIST_LEN] == s && hist_t[(s + 1) % HIST_LEN] == s + 1) {
				const Player& p0 = hist_p[s % HIST_LEN], &p1 = hist_p[(s + 1) % HIST_LEN];
				if (seg_near_origin(x0 - p0.x, y0 - p0.y, x1 - p1.x, y1 - p1.y, hit_prune)) return;
			}
			if (D.left <= 0) return;
		}
		int h0 = int(imax(i64(0), t_rel - cur_t));
		for (int h = h0; h < 8 && D.left > 0; ++h) {
			i64 x0, y0, x1, y1;
			step_dart_out(cf, live, D, x0, y0, x1, y1);
			tf.add(h, {k, -1, 1, false, false, x0, y0, x1, y1, buf, pw, rel_h, see_h});
		}
	}
	inline double calc_grass_blk(const Config& cf, const EnemyCloud& ec, int k, int h, int h_rel) const {
		if (ec.ready_t > imax(0, h - int(cf.slash_pre))) return 1.0;
		bool pb = (opp_blk_out[k] >= 1), hb = (opp_blk_out[k] >= 2);
		if (h_rel >= cf.delay + 3) return hb ? 0.04 : (pb ? 0.08 : 0.14);
		if (h_rel == cf.delay + 2) return hb ? 0.08 : (pb ? 0.18 : 0.30);
		if (h_rel == cf.delay + 1) return hb ? 0.22 : (pb ? 0.48 : 0.72);
		return 1.0;
	}
	inline double calc_hit_disc(const Config& cf, const Obs& o, const EnemyCloud& ec, int k,
								int h, int h_rel, i64 rx, i64 ry, bool allow_hid, bool is_ret, int alive_e) const {
		bool fbk = is_feint_blocker(k, alive_e);
		bool dcu_feint = fbk && dcu_active_dash(cf, o, k);
		bool free_react = dcu_feint || (!ec.br[0].locked[h] && !ec.br[0].locked[imax(0, h - 1)]);
		bool armed_react = (!ec.occupied && ec.ready_t <= imax(0, h - int(cf.slash_pre)) && free_react);
		int rc = field.cell_of(rx, ry);
		bool hid_amb = (allow_hid && o.me().expose == 0 && field.cur().live.at(rc % field.W, rc / field.W) == C_GRASS &&
						dist_mm(rx, ry, ec.est_x, ec.est_y) > cf.see_r + 120);
		int h_vis = hid_amb ? imax(0, h_rel - 1) : h_rel;
		int he = dcu_feint ? imax(h_vis, int(dist_mm(rx, ry, o.p[k].x, o.p[k].y) / 760) + 1) : h_vis;
		if (is_ret) return armed_react ? ((opp_blk_out[k] >= 1) ? 0.25 : 0.45) : 1.0;
		if (armed_react) return calc_blk_disc(k, he, alive_e, fbk);
		if (free_react && h_vis >= cf.delay + 2) {
			bool occ = ec.occupied;
			if (h_vis >= cf.delay + 4) return occ ? 0.48 : 0.30;
			if (h_vis == cf.delay + 3) return occ ? 0.68 : 0.50;
			return occ ? 0.86 : 0.74;
		}
		return 1.0;
	}
	double calc_throw_tax(const Config& cf, const Obs& o, const EnemyCloud& ec, int ok,
						  int th_i, int fh, i64 ox, i64 oy, double best_p, int other_arm_los,
						  int alive_e, bool for_aim) const {
		const WaveData& wd_th = field.wave_at(o.t + th_i);
		int fh_rel = imax(0, fh - th_i);
		i64 ex_ok = (for_aim || ec.invisible) ? ec.est_x : ec.br[0].x[th_i];
		i64 ey_ok = (for_aim || ec.invisible) ? ec.est_y : ec.br[0].y[th_i];
		i64 dtk = dist_mm(ox, oy, ex_ok, ey_ok);
		bool fb_ok = is_feint_blocker(ok, alive_e);
		bool dcu_f_ok = fb_ok && dcu_active_dash(cf, o, ok);
		i64 d_obs_ok = dcu_f_ok ? dist_mm(ox, oy, o.p[ok].x, o.p[ok].y) : 0;
		int th_c = field.cell_of(ox, oy);
		bool hid_amb = (th_i == 0 && o.me().expose == 0 && wd_th.live.at(th_c % field.W, th_c / field.W) == C_GRASS && dtk > cf.see_r + 120);
		int fh_e = dcu_f_ok ? imax(fh_rel, int(d_obs_ok / 760) + 1) : (hid_amb ? imax(0, fh_rel - 1) : fh_rel);
		if (dcu_f_ok) dtk = imax(dtk, d_obs_ok);
		bool armed_arr = (ec.ready_t <= imax(1, (for_aim ? fh_e : fh) - int(cf.slash_pre)));
		bool locked_arr = !ec.invisible && !dcu_f_ok && ec.br[0].locked[imin(CLOUD_H, imax(0, fh - 1))];
		double tax = (alive_e == 1) ? P_TAX_1V1 : (alive_e >= 3 ? (P_TAX_FFA + 1.5) : P_TAX_FFA);
		if (locked_arr) {
			tax = 3.4 + (!for_aim && best_p < 0.72 ? 1.5 * other_arm_los : 0.0);
		} else if (ec.ready_t >= th_i + 3 && !armed_arr) {
			if (for_aim) {
				tax = (alive_e == 1) ? (fh <= cf.delay + 1 ? 4.0 : 6.4) : (fh <= cf.delay + 1 ? 2.8 : (fh == cf.delay + 2 ? 4.8 : 7.4));
			} else if (alive_e == 1) {
				tax = (fh_rel <= cf.delay + 1) ? P_TAX_UNARM_1V1 : ((fh_rel == cf.delay + 2) ? (P_TAX_UNARM_1V1 + 2.0) : ((fh_rel == cf.delay + 3) ? (P_TAX_UNARM_1V1 + 4.6) : (P_TAX_UNARM_1V1 + 8.0)));
			} else {
				tax = (fh_rel <= cf.delay + 1) ? 2.8 : ((fh_rel == cf.delay + 2) ? 4.8 : ((fh_rel == cf.delay + 3) ? 7.2 : 10.2));
				if (ec.occupied) tax *= 0.84;
				if (best_p < 0.75) tax += 1.8 * other_arm_los;
			}
		} else if (ec.occupied && alive_e >= 2) {
			tax = P_TAX_OCC_FFA + (for_aim ? 0.0 : (best_p < 0.65 ? 1.8 * other_arm_los : 0.8 * other_arm_los));
		} else {
			bool pb = (opp_blk_out[ok] >= 1), hb = (opp_blk_out[ok] >= 2);
			double lb_s = is_low_blocker(ok) ? 0.55 : 1.0;
			if (alive_e >= 2) {
				if (!for_aim && ec.nop_valid && ec.nop_p_tm < 0.22 && fh_rel <= cf.delay + 1 && dtk < 4300) tax -= 1.0;
				else tax += (alive_e >= 3 && o.t < cf.col_start - 60) ? 4.2 : (for_aim ? 2.2 : 3.4);
				if (!for_aim) tax += 3.0 * other_arm_los;
			}
			if (dtk >= 4400) tax += (for_aim ? (pb ? 4.8 : 3.0 * lb_s) : (hb ? 6.8 : (pb ? 4.8 : 3.2 * lb_s)));
			else if (!for_aim && dtk >= 3500) tax += (hb ? 4.8 : (pb ? 3.2 : 1.6 * lb_s));
			if (fh_e >= cf.delay + 2) tax += (for_aim ? (pb ? 4.4 : 2.6 * lb_s) : (pb ? 4.6 : 2.8 * lb_s));
			if (dcu_f_ok && fh_e >= 3) tax += 5.5;
			if (fb_ok) {
				if (!dcu_f_ok && fh_e <= cf.delay && ec.est_cd >= 5) tax = 5.5;
				else if (fh_e >= cf.delay + 1 || ec.est_cd <= 2 || dcu_f_ok) tax += 11.5;
			} else if (is_melee_rusher(ok, o.t, alive_e)) {
				if (fh_rel <= cf.delay + 1 && ec.est_cd >= 5) tax = 5.5;
				else if (fh_rel >= cf.delay + 2 || ec.est_cd <= 2) tax += 9.5;
			} else if (!for_aim && alive_e == 1 && o.t - last_combat_t >= 55) {
				tax -= 3.2 * std::min(1.0, double(o.t - last_combat_t - 55) / 65.0);
			}
		}
		if (hid_amb) tax -= 2.2;
		return tax;
	}
	i64 z_slashed_until[MAXP];
	i64 z_contact_t[MAXP], z_contact_x[MAXP], z_contact_y[MAXP];
	i64 z_clash_t = -100, z_clash_x = 0, z_clash_y = 0;
	bool grass_init[MAXP];
	uint8_t grass_mask[MAXP][MAX_CELLS];

	double bayes_w[MAXP][5][NUM_MODES];
	PredRec pred_ring[MAXP][32];
	double aim_w[MAXP][NUM_AIMS];
	i64 own_slash_t = -100, own_slash_x = 0, own_slash_y = 0, own_slash_ax = 0, own_slash_ay = 0;

	nop::Predictor nop_net;
	nnue_val::Eval<64, 32> nn_ffa;
	nnue_val::Eval<64, 32> nn_duel;
	bool cur_nop_ok[MAXP];
	i64 cur_nop_dx4[MAXP], cur_nop_dy4[MAXP], cur_nop_dx8[MAXP], cur_nop_dy8[MAXP];
	double cur_nop_pth[MAXP], cur_nop_pds[MAXP], cur_nop_ptm[MAXP];

	static constexpr double PR_CTX[5][NUM_MODES] = {
		{0.09, 0.02, 0.03, 0.06, 0.06, 0.06, 0.08, 0.05, 0.05, 0.05, 0.05, 0.03, 0.17, 0.13, 0.07},
		{0.08, 0.02, 0.02, 0.05, 0.05, 0.18, 0.05, 0.04, 0.04, 0.04, 0.04, 0.02, 0.17, 0.14, 0.06},
		{0.10, 0.03, 0.03, 0.07, 0.07, 0.05, 0.06, 0.04, 0.05, 0.05, 0.05, 0.03, 0.17, 0.13, 0.07},
		{0.08, 0.02, 0.02, 0.06, 0.06, 0.05, 0.04, 0.16, 0.04, 0.04, 0.05, 0.02, 0.17, 0.13, 0.06},
		{0.11, 0.03, 0.04, 0.06, 0.06, 0.05, 0.08, 0.04, 0.05, 0.05, 0.04, 0.02, 0.17, 0.13, 0.07}
	};

	void init(const GameInfo& gi) {
		gi_ = gi;
		field.init(gi);
		for (int i = 0; i < HIST_LEN; ++i) { hist_t[i] = -1; hist_act[i] = Action(); }
		last_combat_t = 0;
		for (int k = 0; k < MAXP; ++k) {
			last_obs_x[k] = gi.spx[k]; last_obs_y[k] = gi.spy[k];
			last_obs_st[k] = S_FREE;
			prev_dart_t[k] = -10; prev_dart_x[k] = gi.spx[k]; prev_dart_y[k] = gi.spy[k];
			opp_blk_out[k] = opp_blk_call[k] = opp_blk_opps[k] = opp_dash_aggro[k] = opp_throw_cnt[k] = opp_slash_cnt[k] = opp_feint_cancel[k] = 0;
			opp_invis_steps[k] = 0;
			my_dart_opp_seen[k] = false;
			pat_head[k] = 0;
			cur_pat_ok[k] = false;
			cur_pat_dx4[k] = cur_pat_dy4[k] = cur_pat_dx8[k] = cur_pat_dy8[k] = 0;
			for (int r = 0; r < 96; ++r) pat_buf[k][r] = PatRec();
			z_slashed_until[k] = -1; z_contact_t[k] = -1; z_contact_x[k] = z_contact_y[k] = 0;
			grass_init[k] = false;
			std::memset(grass_mask[k], 0, sizeof(grass_mask[k]));
			for (int c = 0; c < 5; ++c)
				for (int m = 0; m < NUM_MODES; ++m)
					bayes_w[k][c][m] = PR_CTX[c][m];
			for (int r = 0; r < 32; ++r) pred_ring[k][r] = PredRec();
			aim_w[k][0] = 0.12; aim_w[k][1] = 0.16; aim_w[k][2] = 0.21;
			aim_w[k][3] = 0.12; aim_w[k][4] = 0.16; aim_w[k][5] = 0.23;
		}
		nop_net.load();
		nn_ffa.load(gi.cfg.mode == M_FFA, nnue_val::NN_FFA_W_B85, nnue_val::NN_FFA_S1, nnue_val::NN_FFA_S2, nnue_val::NN_FFA_S3, nnue_val::NN_FFA_B1, nnue_val::NN_FFA_B2, nnue_val::NN_FFA_B3);
		nn_duel.load(gi.cfg.mode == M_DUEL || gi.cfg.mode == M_FFA, nnue_val::NN_DUEL_W_B85, nnue_val::NN_DUEL_S1, nnue_val::NN_DUEL_S2, nnue_val::NN_DUEL_S3, nnue_val::NN_DUEL_B1, nnue_val::NN_DUEL_B2, nnue_val::NN_DUEL_B3);
		for (int k = 0; k < MAXP; ++k) {
			cur_nop_ok[k] = false;
			cur_nop_dx4[k] = cur_nop_dy4[k] = cur_nop_dx8[k] = cur_nop_dy8[k] = 0;
			cur_nop_pth[k] = 0.22; cur_nop_pds[k] = 0.10; cur_nop_ptm[k] = 0.85;
		}
		z_clash_t = -100; z_clash_x = z_clash_y = 0;
		own_slash_t = -100;
	}

	void update_and_query_pattern(const Obs& o, int ek, i64 t_obs) {
		cur_pat_ok[ek] = false;
		const Player& e = o.p[ek];
		if (!e.alive || !e.vis) return;
		const Player& me_o = (hist_t[t_obs % HIST_LEN] == t_obs) ? hist_p[t_obs % HIST_LEN] : o.me();
		const Dart& md_o   = (hist_t[t_obs % HIST_LEN] == t_obs) ? hist_d[t_obs % HIST_LEN] : o.my_dart();
		for (int i = 0; i < 96; ++i) {
			PatRec& r = pat_buf[ek][i];
			if (r.t < 0) continue;
			i64 dt = t_obs - r.t;
			if (dt == 4 && !r.has4) {
				double dx = double(e.x - r.ex), dy = double(e.y - r.ey);
				r.ldx4 = float(dx * r.ux + dy * r.uy);
				r.ldy4 = float(-dx * r.uy + dy * r.ux);
				r.has4 = 1;
			} else if (dt == 8 && !r.has8) {
				double dx = double(e.x - r.ex), dy = double(e.y - r.ey);
				r.ldx8 = float(dx * r.ux + dy * r.uy);
				r.ldy8 = float(-dx * r.uy + dy * r.ux);
				r.has8 = 1;
			}
		}
		double ddx = double(me_o.x - e.x), ddy = double(me_o.y - e.y);
		double dist_em = std::hypot(ddx, ddy);
		if (dist_em < 120.0) return;
		double ux = ddx / dist_em, uy = ddy / dist_em;
		float lvx = float((double(e.vx) * ux + double(e.vy) * uy) / 250.0);
		float lvy = float((-double(e.vx) * uy + double(e.vy) * ux) / 250.0);
		float dm = float(dist_em / 1000.0);
		uint8_t ea = (o.d[ek].st == D_HAND) ? 1 : 0;
		uint8_t ma = (md_o.st == D_HAND) ? 1 : 0;

		double best_w[4] = {0, 0, 0, 0};
		int best_i[4] = {-1, -1, -1, -1};
		for (int i = 0; i < 96; ++i) {
			const PatRec& r = pat_buf[ek][i];
			if (!r.has4 || r.t < 0 || t_obs - r.t < 6) continue;
			if (r.e_arm != ea) continue;
			float dd = (dm - r.dist_m) * 0.45f;
			float dvx = (lvx - r.lvx) * 1.15f;
			float dvy = (lvy - r.lvy) * 1.15f;
			float d2 = dd * dd + dvx * dvx + dvy * dvy + (r.me_arm == ma ? 0.0f : 0.45f);
			if (d2 > 3.2f) continue;
			double w = std::exp(-double(d2) * 1.35);
			int slot = 0;
			for (int j = 1; j < 4; ++j) if (best_w[j] < best_w[slot]) slot = j;
			if (w > best_w[slot]) { best_w[slot] = w; best_i[slot] = i; }
		}
		double ws4 = 0.0, sx4 = 0.0, sy4 = 0.0, ws8 = 0.0, sx8 = 0.0, sy8 = 0.0;
		for (int j = 0; j < 4; ++j) {
			if (best_i[j] < 0 || best_w[j] < 0.05) continue;
			const PatRec& r = pat_buf[ek][best_i[j]];
			ws4 += best_w[j]; sx4 += best_w[j] * r.ldx4; sy4 += best_w[j] * r.ldy4;
			if (r.has8) { ws8 += best_w[j]; sx8 += best_w[j] * r.ldx8; sy8 += best_w[j] * r.ldy8; }
		}
		if (ws4 > 0.18) {
			double lx4 = sx4 / ws4, ly4 = sy4 / ws4;
			double lx8 = (ws8 > 0.12) ? (sx8 / ws8) : (lx4 * 1.85);
			double ly8 = (ws8 > 0.12) ? (sy8 / ws8) : (ly4 * 1.85);
			cur_pat_dx4[ek] = i64(std::llround(lx4 * ux - ly4 * uy));
			cur_pat_dy4[ek] = i64(std::llround(lx4 * uy + ly4 * ux));
			cur_pat_dx8[ek] = i64(std::llround(lx8 * ux - ly8 * uy));
			cur_pat_dy8[ek] = i64(std::llround(lx8 * uy + ly8 * ux));
			cur_pat_ok[ek] = true;
		}
		if (e.st == S_FREE) {
			PatRec& nr = pat_buf[ek][pat_head[ek]];
			pat_head[ek] = (pat_head[ek] + 1) % 96;
			nr = PatRec();
			nr.t = t_obs; nr.ex = e.x; nr.ey = e.y; nr.ux = ux; nr.uy = uy;
			nr.dist_m = dm; nr.lvx = lvx; nr.lvy = lvy; nr.e_arm = ea; nr.me_arm = ma;
		}
	}

	void run_nop_for_enemy(const GameInfo& gi, const Obs& o, int ek, i64 t_obs) {
		cur_nop_ok[ek] = false;
		if (gi.cfg.mode == M_TEAM) return;
		const Player& e = o.p[ek];
		if (!e.alive || !e.vis) return;
		const Player& me_o = (hist_t[t_obs % HIST_LEN] == t_obs) ? hist_p[t_obs % HIST_LEN] : o.me();
		const Dart& md_o   = (hist_t[t_obs % HIST_LEN] == t_obs) ? hist_d[t_obs % HIST_LEN] : o.my_dart();
		const Dart& ed = o.d[ek];
		double ddx = double(me_o.x - e.x), ddy = double(me_o.y - e.y);
		double dist_em = std::hypot(ddx, ddy);
		if (dist_em < 10.0) return;
		double ux = ddx / dist_em, uy = ddy / dist_em;
		auto px = [&](double rx, double ry) -> float { return float(rx * ux + ry * uy); };
		auto py = [&](double rx, double ry) -> float { return float(-rx * uy + ry * ux); };

		const WaveData& wd = field.wave_at(t_obs);
		float fx[nop::N_IN];
		fx[0]  = nop::clampf(px(double(e.vx), double(e.vy)) / 250.0f, -3.5f, 3.5f);
		fx[1]  = nop::clampf(py(double(e.vx), double(e.vy)) / 250.0f, -3.5f, 3.5f);
		fx[2]  = nop::clampf(float(std::hypot(double(e.vx), double(e.vy))) / 250.0f, 0.0f, 3.5f);
		fx[3]  = (e.st == S_FREE) ? 1.0f : 0.0f;
		fx[4]  = (e.st == S_RECALL) ? 1.0f : 0.0f;
		fx[5]  = nop::clampf(float(e.timer) / 10.0f, 0.0f, 1.5f);
		fx[6]  = nop::clampf(float(e.cd) / 20.0f, 0.0f, 1.0f);

		fx[7]  = (ed.st == D_HAND) ? 1.0f : 0.0f;
		fx[8]  = (ed.st == D_GROUND) ? 1.0f : 0.0f;
		fx[9]  = (ed.st == D_OUT || ed.st == D_BACK || ed.st == D_CALL) ? 1.0f : 0.0f;
		double ed_rx = (ed.st == D_HAND) ? 0.0 : double(ed.x - e.x);
		double ed_ry = (ed.st == D_HAND) ? 0.0 : double(ed.y - e.y);
		fx[10] = nop::clampf(px(ed_rx, ed_ry) / 4000.0f, -1.5f, 1.5f);
		fx[11] = nop::clampf(py(ed_rx, ed_ry) / 4000.0f, -1.5f, 1.5f);
		fx[12] = nop::clampf(float(std::hypot(ed_rx, ed_ry)) / 6000.0f, 0.0f, 1.5f);

		fx[13] = nop::clampf(float(dist_em) / 8000.0f, 0.0f, 1.5f);
		fx[14] = wall_between(wd.live, e.x, e.y, me_o.x, me_o.y) ? 0.0f : 1.0f;
		fx[15] = nop::clampf(px(double(me_o.vx), double(me_o.vy)) / 250.0f, -3.5f, 3.5f);
		fx[16] = nop::clampf(py(double(me_o.vx), double(me_o.vy)) / 250.0f, -3.5f, 3.5f);
		fx[17] = (md_o.st == D_HAND) ? 1.0f : 0.0f;
		fx[18] = (me_o.st != S_FREE) ? 1.0f : 0.0f;
		bool md_fly = (md_o.st == D_OUT || md_o.st == D_BACK || md_o.st == D_CALL);
		double d_md_e = md_fly ? std::hypot(double(md_o.x - e.x), double(md_o.y - e.y)) : 9999.0;
		fx[19] = (md_fly && d_md_e < 3800.0) ? float((3800.0 - d_md_e) / 3800.0) : 0.0f;
		fx[20] = (md_fly && d_md_e < 4500.0) ? nop::clampf(py(double(md_o.x - e.x), double(md_o.y - e.y)) / 1800.0f, -1.0f, 1.0f) : 0.0f;

		int ec = field.cell_of(e.x, e.y);
		fx[21] = nop::clampf(float(wd.pit_dist[ec]) / 8.0f, 0.0f, 1.0f);
		fx[22] = nop::clampf(float(wd.room[ec]) / 16.0f, 0.0f, 1.0f);
		int cw = wd.core_walk[ec];
		fx[23] = (cw >= INF_I / 2) ? 1.0f : nop::clampf(float(cw) / 25.0f, 0.0f, 1.0f);
		double cx_r = double(field.perm_cx - e.x), cy_r = double(field.perm_cy - e.y);
		double clen = std::hypot(cx_r, cy_r);
		if (clen > 100.0) { fx[24] = px(cx_r / clen, cy_r / clen); fx[25] = py(cx_r / clen, cy_r / clen); }
		else { fx[24] = 0.0f; fx[25] = 0.0f; }
		i64 fs_e = point_fall_step(gi.cfg, gi.M(), e.x, e.y);
		fx[26] = (fs_e < INF_L / 2) ? nop::clampf(float(70 - (fs_e - t_obs)) / 70.0f, 0.0f, 1.0f) : 0.0f;

		fx[27] = (gi.cfg.mode == M_FFA) ? 1.0f : 0.0f;
		double min_od = 99999.0; int ok = -1;
		if (gi.cfg.mode == M_FFA) {
			for (int q = 0; q < o.n; ++q) {
				if (q == ek || q == o.seat || !o.p[q].alive) continue;
				i64 qx = o.p[q].vis ? o.p[q].x : last_obs_x[q];
				i64 qy = o.p[q].vis ? o.p[q].y : last_obs_y[q];
				double dq = std::hypot(double(qx - e.x), double(qy - e.y));
				if (dq < min_od) { min_od = dq; ok = q; }
			}
		}
		if (ok >= 0) {
			fx[28] = nop::clampf(float((dist_em - min_od) / 4000.0), -1.0f, 1.0f);
			i64 qx = o.p[ok].vis ? o.p[ok].x : last_obs_x[ok];
			i64 qy = o.p[ok].vis ? o.p[ok].y : last_obs_y[ok];
			double ox = double(qx - e.x), oy = double(qy - e.y);
			double ol = std::max(1.0, min_od);
			fx[29] = px(ox / ol, oy / ol);
		} else {
			fx[28] = -1.0f; fx[29] = 0.0f;
		}

		fx[30] = (e.st == S_DASH) ? 1.0f : 0.0f;
		fx[31] = (e.st == S_STUN) ? 1.0f : 0.0f;
		fx[32] = nop::clampf(px(double(e.ax), double(e.ay)) / 1000.0f, -1.0f, 1.0f);
		fx[33] = nop::clampf(py(double(e.ax), double(e.ay)) / 1000.0f, -1.0f, 1.0f);
		fx[34] = nop::clampf(float(me_o.cd) / 20.0f, 0.0f, 1.0f);
		fx[35] = (wd.live.at(ec % field.W, ec / field.W) == C_GRASS) ? 1.0f : 0.0f;
		float out[nop::N_OUT];
		nop_net.infer(fx, out);
		double lx4 = double(out[0]) * 1000.0, ly4 = double(out[1]) * 1000.0;
		double lx8 = double(out[2]) * 2000.0, ly8 = double(out[3]) * 2000.0;
		cur_nop_dx4[ek] = i64(std::llround(lx4 * ux - ly4 * uy));
		cur_nop_dy4[ek] = i64(std::llround(lx4 * uy + ly4 * ux));
		cur_nop_dx8[ek] = i64(std::llround(lx8 * ux - ly8 * uy));
		cur_nop_dy8[ek] = i64(std::llround(lx8 * uy + ly8 * ux));
		cur_nop_pth[ek] = nop::fast_sig(out[4]);
		cur_nop_pds[ek] = nop::fast_sig(out[5]);
		cur_nop_ptm[ek] = nop::fast_sig(out[6]);
		cur_nop_ok[ek]  = true;
	}

	void advance_player(const Config& cf, const Map& M, Player& P, i64 cur_t, i64 mx, i64 my, bool& no_pit) const {
		const WaveData& wd = field.wave_at(cur_t);
		no_pit = false;
		if (P.st == S_DASH && P.timer > cf.dash_post && P.timer <= cf.dash_t + cf.dash_post) {
			i64 vx = rdiv(P.ax * cf.dash_v, UNIT), vy = rdiv(P.ay * cf.dash_v, UNIT);
			field.move_fast(wd, cf.body_r, P.x, P.y, vx, vy);
			no_pit = (P.timer > cf.dash_post + 1);
			if (P.timer == cf.dash_post + 1) {
				P.vx = rdiv(vx * cf.run_v, imax(i64(1), cf.dash_v));
				P.vy = rdiv(vy * cf.run_v, imax(i64(1), cf.dash_v));
			} else { P.vx = vx; P.vy = vy; }
		} else if (P.st == S_STUN) {
			i64 vx = P.vx, vy = P.vy;
			field.move_fast(wd, cf.body_r, P.x, P.y, vx, vy);
			P.vx = rdiv(vx * cf.kick_keep, 1000);
			P.vy = rdiv(vy * cf.kick_keep, 1000);
			no_pit = (P.timer > 1);
		} else {
			i64 pct = (P.st == S_FREE) ? 100 : ((P.st == S_THROW || P.st == S_THROWN) ? cf.throw_move : 0);
			i64 tvx = 0, tvy = 0;
			if (pct > 0 && (mx || my)) {
				i64 l = ilen(mx, my);
				if (l > 0) {
					const i64 sp = rdiv(cf.run_v * pct * imin(l, UNIT), 100 * UNIT);
					scale_to(mx, my, sp, tvx, tvy);
				}
			}
			i64 dvx = tvx - P.vx, dvy = tvy - P.vy;
			cap_len(dvx, dvy, cf.acc);
			i64 vx = P.vx + dvx, vy = P.vy + dvy;
			field.move_fast(wd, cf.body_r, P.x, P.y, vx, vy);
			P.vx = vx; P.vy = vy;
		}
		if (P.st == S_FREE) {
			if (P.timer > 0) --P.timer;
		} else if (P.st != S_DEAD) {
			if (--P.timer <= 0) {
				if (P.st == S_THROW) { P.st = S_THROWN; P.timer = cf.throw_post; }
				else if (P.st == S_SLASH) { P.st = S_SLASHED; P.timer = cf.slash_post; }
				else if (P.st == S_KICK) { P.st = S_KICKED; P.timer = cf.kick_post; }
				else if (P.st == S_STUN) { P.st = S_FREE; P.timer = 1; no_pit = false; }
				else { P.st = S_FREE; P.timer = 0; }
			}
		}
		if (P.cd > 0) --P.cd;
		if (P.expose > 0) --P.expose;
		if (!no_pit && point_in_pit(cf, M, P.x, P.y, cur_t)) P.alive = 0;
	}

	inline void safe_step_dir(const Config& cf, const Map& M, const WaveData& /*wd*/,
							 i64 x, i64 y, i64 cur_t, i64& mx, i64& my) const {
		if (!mx && !my) return;
		i64 nx = x + rdiv(mx * cf.run_v, 1000), ny = y + rdiv(my * cf.run_v, 1000);
		if (!point_in_pit(cf, M, nx, ny, cur_t)) return;
		i64 tx = -my, ty = mx;
		if (!point_in_pit(cf, M, x + rdiv(tx * cf.run_v, 1000), y + rdiv(ty * cf.run_v, 1000), cur_t)) { mx = tx; my = ty; return; }
		if (!point_in_pit(cf, M, x - rdiv(tx * cf.run_v, 1000), y - rdiv(ty * cf.run_v, 1000), cur_t)) { mx = -tx; my = -ty; return; }
		mx = -mx; my = -my;
		if (point_in_pit(cf, M, x + rdiv(mx * cf.run_v, 1000), y + rdiv(my * cf.run_v, 1000), cur_t)) { mx = 0; my = 0; }
	}

	int enemy_ctx(const Config& cf, i64 t_ref, const Player& P, const Dart& D, i64 d_to_me) const {
		if (t_ref >= cf.col_start - 40 && field.wave_at(t_ref).core_walk[field.cell_of(P.x, P.y)] >= 4) return 3;
		if (D.st == D_GROUND) return 1;
		if (D.st != D_HAND) return 2;
		if (d_to_me < 3800) return 4;
		return 0;
	}

	void mode_dir(const GameInfo& /*gi*/, i64 ref_t, const Player& P, const Dart& D,
				 i64 ref_mx, i64 ref_my, const Dart& ref_md, int m, i64& mx, i64& my) const {
		mx = 0; my = 0;
		const WaveData& wd = field.wave_at(ref_t);
		i64 dx_m = ref_mx - P.x, dy_m = ref_my - P.y;
		switch (m) {
			case 0:
				if (ilen(P.vx, P.vy) >= 20) scale_to(P.vx, P.vy, 1000, mx, my);
				break;
			case 1:
				break;
			case 2:
				scale_to(dx_m, dy_m, 1000, mx, my);
				break;
			case 3:
				scale_to(-dy_m, dx_m, 1000, mx, my);
				break;
			case 4:
				scale_to(dy_m, -dx_m, 1000, mx, my);
				break;
			case 5:
				if (D.st != D_HAND) scale_to(D.x - P.x, D.y - P.y, 1000, mx, my);
				else scale_to(-dx_m, -dy_m, 1000, mx, my);
				break;
			case 6:
				scale_to(-dx_m, -dy_m, 1000, mx, my);
				break;
			case 7:
				scale_to(field.perm_cx - P.x, field.perm_cy - P.y, 1000, mx, my);
				break;
			case 8:
				scale_to(dx_m - dy_m, dy_m + dx_m, 1000, mx, my);
				break;
			case 9:
				scale_to(dx_m + dy_m, dy_m - dx_m, 1000, mx, my);
				break;
			case 10:
				if (dart_flying(ref_md.st) && (ref_md.vx || ref_md.vy)) {
					i64 px = -ref_md.vy, py = ref_md.vx;
					if ((P.x - ref_md.x) * px + (P.y - ref_md.y) * py < 0) { px = -px; py = -py; }
					scale_to(px, py, 1000, mx, my);
				} else {
					scale_to(-dx_m - dy_m, -dy_m + dx_m, 1000, mx, my);
				}
				break;
			case 11:
			default: {
				int c = field.cell_of(P.x, P.y);
				int cx = c % field.W, cy = c / field.W;
				int best_d = 999; i64 gx = 0, gy = 0;
				for (int dy = -3; dy <= 3; ++dy)
					for (int dx = -3; dx <= 3; ++dx) {
						int nx = cx + dx, ny = cy + dy;
						if (nx < 0 || ny < 0 || nx >= field.W || ny >= field.H) continue;
						int tp = wd.live.at(nx, ny);
						if (tp == C_WALL || tp == C_PIT) continue;
						int d = std::abs(dx) + std::abs(dy);
						if (d == 0 || d >= best_d) continue;
						if (tp == C_GRASS || wall_between(wd.live, cell_center(nx), cell_center(ny), ref_mx, ref_my)) {
							best_d = d; gx = cell_center(nx) - P.x; gy = cell_center(ny) - P.y;
						}
					}
				if (best_d < 999) scale_to(gx, gy, 1000, mx, my);
				else scale_to(-dx_m + dy_m, -dy_m - dx_m, 1000, mx, my);
				break;
			}
		}
	}

	void enemy_mind_dir(const GameInfo& gi, i64 ref_t, const Player& P, const Dart& D,
						i64 me_x, i64 me_y, const Dart& my_d, i64& ox, i64& oy) const {
		const Config& cf = gi.cfg;
		const Map& M = gi.M();
		const WaveData& wd = field.wave_at(ref_t);
		static constexpr i64 D9X[9] = {0, 1000, 707, 0, -707, -1000, -707, 0, 707};
		static constexpr i64 D9Y[9] = {0, 0, 707, 1000, 707, 0, -707, -1000, -707};
		i64 t_view = imax(i64(0), ref_t - cf.delay);
		i64 mx_v = me_x, my_v = me_y;
		Dart md_v = my_d;
		if (hist_t[t_view % HIST_LEN] == t_view) {
			mx_v = hist_p[t_view % HIST_LEN].x;
			my_v = hist_p[t_view % HIST_LEN].y;
			md_v = hist_d[t_view % HIST_LEN];
		}
		bool md_fly = dart_flying(md_v.st);
		i64 dvx = 0, dvy = 0;
		if (md_fly) {
			if (md_v.st == D_OUT) { dvx = md_v.vx; dvy = md_v.vy; }
			else scale_to(mx_v - md_v.x, my_v - md_v.y, UNIT, dvx, dvy);
		}
		bool e_armed = (D.st == D_HAND);
		bool me_armed = (md_v.st == D_HAND);
		i64 ideal_d = e_armed ? (me_armed ? 4200 : 2100) : 5400;
		double best_sc = -1e18;
		ox = 0; oy = 0;
		for (int di = 0; di < 9; ++di) {
			i64 smx = D9X[di], smy = D9Y[di];
			Player Q = P;
			bool np = false;
			bool ok = true;
			for (int st = 0; st < 3; ++st) {
				advance_player(cf, M, Q, ref_t + st, smx, smy, np);
				if (!Q.alive) { ok = false; break; }
			}
			if (!ok) continue;
			int ci = field.cell_of(Q.x, Q.y);
			double sc = 0.0;
			i64 fs = point_fall_step(cf, M, Q.x, Q.y);
			if (fs < INF_L / 2) {
				i64 rem = fs - ref_t;
				if (rem <= 26) sc -= 25.0;
				else if (rem <= 60) sc -= 6.0 * double(60 - rem) / 34.0;
			}
			if (wd.core_walk[ci] < INF_I / 2) sc -= double(wd.core_walk[ci]) * (ref_t >= cf.col_start - 60 ? 0.45 : 0.07);
			else sc -= 10.0;
			int pd = wd.pit_dist[ci];
			if (pd <= 1) sc -= 2.2;
			else if (pd == 2) sc -= 0.5;
			sc += std::min(14, int(wd.room[ci])) * 0.05;
			if (md_fly && (dvx || dvy)) {
				i64 x0 = md_v.x, y0 = md_v.y;
				i64 x1 = x0 + rdiv(dvx * 2600, UNIT), y1 = y0 + rdiv(dvy * 2600, UNIT);
				double dd = seg_dist_origin(x0 - Q.x, y0 - Q.y, x1 - Q.x, y1 - Q.y);
				if (dd < 1150.0) sc -= 18.0 * (1.0 - dd / 1150.0) * (1.0 - dd / 1150.0);
			}
			if (D.st == D_GROUND) {
				sc -= double(dist_mm(Q.x, Q.y, D.x, D.y)) / 1000.0 * 1.15;
			}
			i64 dm = dist_mm(Q.x, Q.y, mx_v, my_v);
			if (dm < ideal_d) sc -= double(ideal_d - dm) / 1000.0 * (e_armed ? 0.80 : 1.50);
			else if (e_armed) sc -= double(dm - ideal_d) / 1000.0 * 0.45;
			if (ilen(P.vx, P.vy) >= 40) {
				double dot = double(P.vx * smx + P.vy * smy) / (double(ilen(P.vx, P.vy)) * 1000.0);
				sc += 0.35 * dot;
			}
			if (di == 0 && (P.vx || P.vy)) sc -= 0.15;
			if (sc > best_sc) { best_sc = sc; ox = smx; oy = smy; }
		}
	}

	Dart reconstruct_dart(const GameInfo& gi, const Obs& o, int k, i64 ox_est, i64 oy_est, i64 t_obs) const {
		const Config& cf = gi.cfg;
		Dart D = o.d[k];
		Player P = o.p[k];
		bool vis = (P.alive && P.vis);
		i64 mx = 0, my = 0;
		if (vis && ilen(P.vx, P.vy) >= 20) scale_to(P.vx, P.vy, 1000, mx, my);
		i64 ox_fallback = ox_est, oy_fallback = oy_est;
		if (!vis && (D.st == D_BACK || D.st == D_CALL) && prev_dart_t[k] == t_obs - 1) {
			i64 dvx = D.x - prev_dart_x[k], dvy = D.y - prev_dart_y[k];
			if (ilen(dvx, dvy) >= 80) {
				i64 rx, ry, ed = imax(i64(2500), dist_mm(D.x, D.y, ox_est, oy_est));
				if (scale_to(dvx, dvy, ed, rx, ry)) {
					ox_fallback = iclamp(D.x + rx, i64(250), i64(field.W * CELL - 250));
					oy_fallback = iclamp(D.y + ry, i64(250), i64(field.H * CELL - 250));
				}
			}
		}

		for (i64 s = t_obs; s < o.t; ++s) {
			const WaveData& wd = field.wave_at(s);
			bool fresh = false;
			if (vis) {
				i64 smx = mx, smy = my;
				if (P.st == S_FREE && (smx || smy)) safe_step_dir(cf, gi.M(), wd, P.x, P.y, s, smx, smy);
				i64 old_st = P.st, old_tm = P.timer;
				bool np = false;
				advance_player(cf, gi.M(), P, s, smx, smy, np);
				if (D.st == D_HAND) { D.x = P.x; D.y = P.y; }
				if (old_st == S_THROW && old_tm == 1) {
					D.st = D_OUT; D.x = P.x; D.y = P.y; D.vx = P.ax; D.vy = P.ay;
					D.left = cf.range; D.age = 0; fresh = true;
				} else if (old_st == S_RECALL) {
					if (old_tm == 1) { D.st = D_CALL; D.left = 0; D.age = 0; }
					else if (D.st == D_RISE) D.left = old_tm - 1;
				}
			}
			if (dart_flying(D.st) && own_slash_blocked(cf, wd.live, s, D.x, D.y)) {
				D.st = D_GROUND; D.left = 0; D.age = 0;
			}
			if (dart_flying(D.st) && !fresh) {
				i64 x0, y0, x1, y1;
				bool is_ret = (D.st != D_OUT), reach = false;
				i64 ox = vis ? P.x : ox_fallback, oy = vis ? P.y : oy_fallback;
				bool wall = step_dart_kin(cf, wd.live, D, ox, oy, x0, y0, x1, y1, reach);
				if (wall) { D.x = x1; D.y = y1; D.st = D_GROUND; D.left = 0; D.age = 0; }
				else if (cf.clash && z_clash_t == s &&
						 seg_dist_origin(x0 - z_clash_x, y0 - z_clash_y, x1 - z_clash_x, y1 - z_clash_y) <= double(cf.dart_r * 2 + 120)) {
					D.x = z_clash_x; D.y = z_clash_y; D.st = D_GROUND; D.left = 0; D.age = 0;
				} else {
					D.x = x1; D.y = y1; ++D.age;
					if (D.st == D_OUT && D.left <= 0) { D.st = D_BACK; D.left = 0; D.age = 0; }
					else if (is_ret && (reach || (o.p[k].alive && seg_near_origin(x0 - ox, y0 - oy, x1 - ox, y1 - oy, cf.catch_r)))) {
						D.st = o.p[k].alive ? D_HAND : D_GROUND; D.x = ox; D.y = oy; D.left = 0; D.age = 0;
					}
				}
			} else if (vis && D.st == D_GROUND && dist_mm(P.x, P.y, D.x, D.y) <= cf.pick_r) {
				D.st = D_HAND; D.x = P.x; D.y = P.y; D.left = 0; D.age = 0;
			}
		}
		return D;
	}

	void update_grass(const GameInfo& gi, const Obs& o, int k, i64 t_obs) {
		const WaveData& wd = field.wave_at(t_obs);
		const Player& me_o = (hist_t[t_obs % HIST_LEN] == t_obs) ? hist_p[t_obs % HIST_LEN] : o.me();
		if (!grass_init[k]) {
			std::memset(grass_mask[k], 0, sizeof(grass_mask[k]));
			int c0 = field.cell_of(last_obs_x[k], last_obs_y[k]);
			int cx = c0 % field.W, cy = c0 / field.W;
			for (int dy = -2; dy <= 2; ++dy)
				for (int dx = -2; dx <= 2; ++dx) {
					int nx = cx + dx, ny = cy + dy;
					if (nx >= 0 && ny >= 0 && nx < field.W && ny < field.H && wd.live.at(nx, ny) == C_GRASS)
						grass_mask[k][ny * field.W + nx] = 1;
				}
			grass_init[k] = true;
		} else {
			uint8_t nxt[MAX_CELLS];
			std::memset(nxt, 0, sizeof(nxt));
			static constexpr int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
			for (int idx : field.grass_cells) {
				if (!grass_mask[k][idx]) continue;
				nxt[idx] = 1;
				int ux = idx % field.W, uy = idx / field.W;
				for (int d = 0; d < 4; ++d) {
					int vx = ux + dx4[d], vy = uy + dy4[d];
					if (vx >= 0 && vy >= 0 && vx < field.W && vy < field.H && wd.live.at(vx, vy) == C_GRASS)
						nxt[vy * field.W + vx] = 1;
				}
			}
			std::memcpy(grass_mask[k], nxt, sizeof(nxt));
		}
		int rem_g = 0;
		for (int idx : field.grass_cells) {
			if (!grass_mask[k][idx]) continue;
			i64 gx = cell_center(idx % field.W), gy = cell_center(idx / field.W);
			if (dist_mm(me_o.x, me_o.y, gx, gy) <= gi.cfg.see_r - 120) grass_mask[k][idx] = 0;
			else ++rem_g;
		}
		if (rem_g == 0) {
			for (int idx : field.grass_cells) {
				int gx_c = idx % field.W, gy_c = idx / field.W;
				if (wd.live.at(gx_c, gy_c) != C_GRASS) continue;
				if (dist_mm(me_o.x, me_o.y, cell_center(gx_c), cell_center(gy_c)) > gi.cfg.see_r - 120)
					grass_mask[k][idx] = 1;
			}
		}
	}

	int compute_ready_t(const Config& cf, const EnemyCloud& ec) const {
		if (!ec.valid) return 99;
		int lock_rem = (ec.est_st == S_FREE || ec.est_st == S_RECALL) ? 0 : int(imax(i64(0), ec.est_timer));
		if (ec.est_dart.st == D_HAND) return lock_rem;
		if (ec.invisible) return (ec.est_dart.st == D_GROUND) ? 6 : 4;
		if (ec.est_dart.st == D_GROUND) {
			int cred = CLOUD_H;
			double cum = 0.0;
			int r_br[NUM_MODES];
			for (int m = 0; m < ec.n_br; ++m) {
				int rm = CLOUD_H;
				for (int h = 0; h <= HORIZON; ++h) {
					if (!ec.br[m].alive[h]) break;
					if (dist_mm(ec.br[m].x[h], ec.br[m].y[h], ec.est_dart.x, ec.est_dart.y) <= cf.pick_r + 60) { rm = h; break; }
				}
				r_br[m] = rm;
			}
			for (int h = 0; h <= HORIZON; ++h) {
				for (int m = 0; m < ec.n_br; ++m) if (r_br[m] == h) cum += ec.br[m].weight;
				if (cum >= 0.14) { cred = h; break; }
			}
			i64 dd = dist_mm(ec.est_x, ec.est_y, ec.est_dart.x, ec.est_dart.y);
			int dir_h = imin(22, int(imax(i64(0), dd - cf.pick_r) / imax(i64(1), cf.run_v)));
			return imax(lock_rem, imin(cred, dir_h + 1));
		}
		if (ec.est_dart.st == D_RISE) {
			i64 dd = dist_mm(ec.est_x, ec.est_y, ec.est_dart.x, ec.est_dart.y);
			return imax(lock_rem, int(ec.est_dart.left) + imin(10, int(dd / 720) + 1));
		}
		if (ec.est_dart.st == D_BACK || ec.est_dart.st == D_CALL) {
			i64 dd = dist_mm(ec.est_x, ec.est_y, ec.est_dart.x, ec.est_dart.y);
			int hang = (ec.est_dart.st == D_BACK && ec.est_dart.age < cf.dart_hang) ? int(cf.dart_hang - ec.est_dart.age) : 0;
			return imax(lock_rem, hang + imin(12, int(imax(i64(0), dd - cf.catch_r) / 680) + 1));
		}
		i64 dd = dist_mm(ec.est_x, ec.est_y, ec.est_dart.x, ec.est_dart.y);
		return imax(lock_rem, imin(18, int((ec.est_dart.left + dd) / 700) + 3));
	}

	void build_clouds(const GameInfo& gi, const Obs& o, EnemyCloud clouds[MAXP]) {
		const Config& cf = gi.cfg;
		const Player& me = o.me();
		const Dart& md = o.my_dart();
		const i64 t_obs = imax(i64(0), o.t - cf.delay);

		if (o.t > 0 && hist_t[(o.t - 1) % HIST_LEN] == o.t - 1) {
			const Player& mp = hist_p[(o.t - 1) % HIST_LEN];
			if (mp.st == S_SLASH && mp.timer == 1) {
				own_slash_t = o.t - 1;
				own_slash_x = me.x; own_slash_y = me.y;
				own_slash_ax = mp.ax; own_slash_ay = mp.ay;
			}
			const Dart& md_p = hist_d[(o.t - 1) % HIST_LEN];
			if (dart_flying(md_p.st) && md.st == D_GROUND) {
				const WaveData& wd_p = field.wave_at(o.t - 1);
				i64 spd_p = dart_step_len(cf, md_p);
				i64 ex1 = md_p.x, ey1 = md_p.y;
				if (md_p.st == D_OUT) {
					i64 m1 = imin(spd_p, md_p.left);
					ex1 = md_p.x + rdiv(md_p.vx * m1, UNIT);
					ey1 = md_p.y + rdiv(md_p.vy * m1, UNIT);
				} else if (spd_p > 0) {
					i64 gx = me.x - md_p.x, gy = me.y - md_p.y, gl = ilen(gx, gy);
					if (gl <= spd_p) { ex1 = me.x; ey1 = me.y; }
					else { ex1 = md_p.x + rdiv(gx * spd_p, gl); ey1 = md_p.y + rdiv(gy * spd_p, gl); }
				}
				i64 hx_tmp = 0, hy_tmp = 0;
				bool expected_wall = (md_p.st == D_CALL && cf.recall_wall) ? false
									: seg_wall(wd_p.live, md_p.x, md_p.y, ex1, ey1, hx_tmp, hy_tmp);
				bool hit_that_wall = expected_wall && (iabs(md.x - hx_tmp) <= 2 && iabs(md.y - hy_tmp) <= 2);
				if (!hit_that_wall) {
					bool apex_hang = (md_p.st == D_BACK && md_p.age < cf.dart_hang);
					if (md.x == md_p.x && md.y == md_p.y && !apex_hang) {
						int bk = -1; i64 bd = cf.slash_reach + 650;
						for (int k = 0; k < o.n; ++k) {
							if (k == o.seat || is_mate(gi, k) || !o.p[k].alive || !o.p[k].vis) continue;
							if (o.p[k].st == S_STUN) continue;
							i64 ex = o.p[k].x + o.p[k].vx * imin(cf.delay, i64(3));
							i64 ey = o.p[k].y + o.p[k].vy * imin(cf.delay, i64(3));
							i64 d = dist_mm(ex, ey, md.x, md.y);
							if (d < bd) { bd = d; bk = k; }
						}
						if (bk >= 0) {
							z_slashed_until[bk] = o.t + cf.slash_post;
							if (md_p.st == D_CALL) ++opp_blk_call[bk]; else ++opp_blk_out[bk];
						}
					} else if (cf.clash) {
						z_clash_t = o.t - 1; z_clash_x = md.x; z_clash_y = md.y;
					}
				}
			}
			const Action& pa = hist_act[(o.t - 1) % HIST_LEN];
			const bool mp_pushable = (mp.st != S_STUN && mp.st != S_DEAD &&
									 !(mp.st == S_DASH && mp.timer > cf.dash_post + 1 && mp.timer <= cf.dash_t + cf.dash_post));
			if (mp_pushable && me.st != S_STUN && me.st != S_DEAD && me.st != S_DASH) {
				Player sim = mp; bool np = false;
				if (pa.act == A_NONE) {
					if (sim.st == S_RECALL && (pa.mx || pa.my)) { sim.st = S_FREE; sim.timer = 0; }
					advance_player(cf, gi.M(), sim, o.t - 1, pa.mx, pa.my, np);
					i64 pdx = me.x - sim.x, pdy = me.y - sim.y, pd = ilen(pdx, pdy);
					if (pd >= 40 && pd <= 580 && !field.cur().near_wall[field.cell_of(me.x, me.y)]) {
						i64 ux, uy;
						if (scale_to(-pdx, -pdy, cf.body_r * 2, ux, uy)) {
							i64 cx = me.x + ux, cy = me.y + uy;
							int best_k = -1; i64 best_d = 1850, second_d = INF_L;
							for (int k = 0; k < o.n; ++k) {
								if (k == o.seat || is_mate(gi, k) || !o.p[k].alive) continue;
								i64 ex = o.p[k].vis ? (o.p[k].x + o.p[k].vx * cf.delay) : last_obs_x[k];
								i64 ey = o.p[k].vis ? (o.p[k].y + o.p[k].vy * cf.delay) : last_obs_y[k];
								i64 d = dist_mm(ex, ey, cx, cy);
								if (d < best_d) { second_d = best_d; best_d = d; best_k = k; }
								else if (d < second_d) { second_d = d; }
							}
							if (best_k >= 0 && second_d > best_d + 350) {
								z_contact_t[best_k] = o.t; z_contact_x[best_k] = cx; z_contact_y[best_k] = cy;
							}
						}
					}
				}
			}
		}

		if (me.st == S_THROW || me.st == S_SLASH || me.st == S_KICK) last_combat_t = o.t;
		if (o.t > 0 && hist_t[(o.t - 1) % HIST_LEN] == o.t - 1) {
			const Dart& md_prev = hist_d[(o.t - 1) % HIST_LEN];
			if (md.st == D_OUT && md_prev.st != D_OUT) {
				for (int k = 0; k < MAXP; ++k) my_dart_opp_seen[k] = false;
			}
		}
		if (md.st == D_OUT && md.age >= cf.delay + 1) {
			for (int k = 0; k < o.n; ++k) {
				if (k == o.seat || is_mate(gi, k) || my_dart_opp_seen[k]) continue;
				if (!o.p[k].alive || !o.p[k].vis || o.d[k].st != D_HAND) continue;
				if (o.p[k].st != S_FREE && o.p[k].st != S_RECALL) continue;
				i64 ex = o.p[k].x + o.p[k].vx * imin(cf.delay, i64(2));
				i64 ey = o.p[k].y + o.p[k].vy * imin(cf.delay, i64(2));
				if (dist_mm(md.x, md.y, ex, ey) <= cf.slash_reach + 350 &&
					!wall_between(field.cur().live, md.x, md.y, ex, ey)) {
					my_dart_opp_seen[k] = true;
					++opp_blk_opps[k];
				}
			}
		}

		const Player& me_t_obs = (hist_t[t_obs % HIST_LEN] == t_obs) ? hist_p[t_obs % HIST_LEN] : me;
		for (int k = 0; k < o.n; ++k) {
			if (k == o.seat || is_mate(gi, k)) continue;
			if (o.p[k].alive && o.p[k].vis) {
				if (o.p[k].st == S_THROW || o.p[k].st == S_SLASH || o.p[k].st == S_KICK) last_combat_t = o.t;
				if (o.p[k].st == S_DASH && last_obs_st[k] != S_DASH) {
					i64 d_me = dist_mm(o.p[k].x, o.p[k].y, me_t_obs.x, me_t_obs.y);
					if (d_me < 5500 && (me_t_obs.x - o.p[k].x) * o.p[k].ax + (me_t_obs.y - o.p[k].y) * o.p[k].ay > 250 * d_me)
						++opp_dash_aggro[k];
				} else if (o.p[k].st == S_SLASH && last_obs_st[k] == S_DASH) {
					opp_dash_aggro[k] += 2;
					if (dist_mm(o.p[k].x, o.p[k].y, me_t_obs.x, me_t_obs.y) >= 2800) ++opp_feint_cancel[k];
				}
				if (o.p[k].st == S_SLASH && last_obs_st[k] != S_SLASH) ++opp_slash_cnt[k];
				if (o.p[k].st == S_THROW && last_obs_st[k] != S_THROW) ++opp_throw_cnt[k];
				if (o.p[k].st == S_THROW && last_obs_st[k] != S_THROW && (o.p[k].ax || o.p[k].ay)) {
					i64 t_launch = t_obs - (cf.throw_pre - o.p[k].timer);
					i64 t_seen = imax(i64(0), t_launch - cf.delay);
					const Player& ms = (hist_t[t_seen % HIST_LEN] == t_seen) ? hist_p[t_seen % HIST_LEN] : me;
					const Player& mr = (hist_t[imin(o.t, t_launch + cf.throw_pre) % HIST_LEN] == imin(o.t, t_launch + cf.throw_pre))
									 ? hist_p[imin(o.t, t_launch + cf.throw_pre) % HIST_LEN] : me;
					i64 de = dist_mm(o.p[k].x, o.p[k].y, mr.x, mr.y);
					if (de > 350 && de < 7000) {
						i64 flt = imax(i64(2), imin(i64(9), de / 760 + 1));
						i64 lf = flt + cf.delay;
						double ws = 0.0;
						i64 t_sm = imax(i64(0), t_seen - 4);
						i64 sm_vx = ms.vx, sm_vy = ms.vy;
						if (t_seen > t_sm && hist_t[t_sm % HIST_LEN] == t_sm && hist_t[t_seen % HIST_LEN] == t_seen) {
							sm_vx = rdiv(ms.x - hist_p[t_sm % HIST_LEN].x, t_seen - t_sm);
							sm_vy = rdiv(ms.y - hist_p[t_sm % HIST_LEN].y, t_seen - t_sm);
						}
						for (int am = 0; am < NUM_AIMS; ++am) {
							i64 tx = ms.x, ty = ms.y;
							if (am == 1) { tx = ms.x + rdiv(ms.vx * (lf + cf.throw_pre), 2); ty = ms.y + rdiv(ms.vy * (lf + cf.throw_pre), 2); }
							else if (am == 2) { tx = ms.x + ms.vx * lf; ty = ms.y + ms.vy * lf; }
							else if (am == 3) { tx = ms.x + ms.vx * (lf + cf.throw_pre); ty = ms.y + ms.vy * (lf + cf.throw_pre); }
							else if (am == 4) { tx = mr.x; ty = mr.y; }
							else if (am == 5) { tx = ms.x + sm_vx * lf; ty = ms.y + sm_vy * lf; }
							i64 ux, uy;
							double lik = 0.25;
							if (scale_to(tx - o.p[k].x, ty - o.p[k].y, 1000, ux, uy)) {
								double c = double(ux * o.p[k].ax + uy * o.p[k].ay) / 1000000.0;
								lik = std::exp(-(1.0 - std::min(1.0, c)) * 18.0);
							}
							aim_w[k][am] = std::max(0.03, 0.85 * aim_w[k][am] + 0.15 * lik);
							ws += aim_w[k][am];
						}
						if (ws > 1e-9) for (int am = 0; am < NUM_AIMS; ++am) aim_w[k][am] /= ws;
					}
				}
				auto cal_b = [&](int dlag, double sigma) {
					if (t_obs < dlag) return;
					const PredRec& pr = pred_ring[k][(t_obs - dlag) & 31];
					if (!pr.valid || pr.t_obs != t_obs - dlag) return;
					const double* prior = PR_CTX[iclamp(pr.ctx, 0, 4)];
					double ws = 0.0;
					for (int m = 0; m < NUM_MODES; ++m) {
						i64 px = (dlag == 4) ? pr.px4[m] : ((dlag == 8) ? pr.px8[m] : pr.px12[m]);
						i64 py = (dlag == 4) ? pr.py4[m] : ((dlag == 8) ? pr.py8[m] : pr.py12[m]);
						double err = double(dist_mm(px, py, o.p[k].x, o.p[k].y));
						double lik = std::exp(-err / sigma);
						double bw = 0.92 * bayes_w[k][pr.ctx][m] + 0.08 * prior[m];
						bayes_w[k][pr.ctx][m] = std::max(0.015, bw * (0.14 + 0.86 * lik));
						ws += bayes_w[k][pr.ctx][m];
					}
					if (ws > 1e-9) for (int m = 0; m < NUM_MODES; ++m) bayes_w[k][pr.ctx][m] /= ws;
				};
				cal_b(4, 460.0); cal_b(8, 780.0); cal_b(12, 1150.0);

				run_nop_for_enemy(gi, o, k, t_obs);
				update_and_query_pattern(o, k, t_obs);
				if (o.p[k].st == S_FREE && hist_t[t_obs % HIST_LEN] == t_obs) {
					const Player& me_o = hist_p[t_obs % HIST_LEN];
					const Dart& md_o = hist_d[t_obs % HIST_LEN];
					PredRec& pr = pred_ring[k][t_obs & 31];
					pr.t_obs = t_obs;
					pr.ctx = enemy_ctx(cf, t_obs, o.p[k], o.d[k], dist_mm(o.p[k].x, o.p[k].y, me_o.x, me_o.y));
					pr.valid = true;
					const WaveData& wd_o = field.wave_at(t_obs);
					for (int m = 0; m < NUM_MODES; ++m) {
						i64 mdx = 0, mdy = 0;
						if (m == 12 && cur_nop_ok[k]) {
							scale_to(cur_nop_dx4[k], cur_nop_dy4[k], 1000, mdx, mdy);
						} else if (m == 13) {
							enemy_mind_dir(gi, t_obs, o.p[k], o.d[k], me_o.x, me_o.y, md_o, mdx, mdy);
						} else if (m == 14 && cur_pat_ok[k]) {
							scale_to(cur_pat_dx4[k], cur_pat_dy4[k], 1000, mdx, mdy);
						} else {
							mode_dir(gi, t_obs, o.p[k], o.d[k], me_o.x, me_o.y, md_o, (m >= 12 ? 0 : m), mdx, mdy);
						}
						Player P = o.p[k];
						for (int s = 0; s < 12; ++s) {
							i64 smx = mdx, smy = mdy;
							if (m == 12 && cur_nop_ok[k]) {
								i64 rx = (s < 4) ? (o.p[k].x + cur_nop_dx4[k] - P.x) : (cur_nop_dx8[k] - cur_nop_dx4[k]);
								i64 ry = (s < 4) ? (o.p[k].y + cur_nop_dy4[k] - P.y) : (cur_nop_dy8[k] - cur_nop_dy4[k]);
								i64 rl = ilen(rx, ry);
								if (rl > 80) { i64 mag = imin(i64(1000), rl * 1000 / imax(i64(250), i64(s < 4 ? (4 - s) * 250 : 1000))); scale_to(rx, ry, imax(i64(250), mag), smx, smy); }
								else { smx = 0; smy = 0; }
							} else if (m == 14 && cur_pat_ok[k]) {
								i64 rx = (s < 4) ? (o.p[k].x + cur_pat_dx4[k] - P.x) : (cur_pat_dx8[k] - cur_pat_dx4[k]);
								i64 ry = (s < 4) ? (o.p[k].y + cur_pat_dy4[k] - P.y) : (cur_pat_dy8[k] - cur_pat_dy4[k]);
								i64 rl = ilen(rx, ry);
								if (rl > 80) { i64 mag = imin(i64(1000), rl * 1000 / imax(i64(250), i64(s < 4 ? (4 - s) * 250 : 1000))); scale_to(rx, ry, imax(i64(250), mag), smx, smy); }
								else { smx = 0; smy = 0; }
							} else if (s < 2 && m != 1 && m != 2 && m != 13 && ilen(P.vx, P.vy) >= 40) {
								scale_to(P.vx, P.vy, 1000, smx, smy);
							}
							if (smx || smy) safe_step_dir(cf, gi.M(), wd_o, P.x, P.y, t_obs + s, smx, smy);
							bool np = false;
							advance_player(cf, gi.M(), P, t_obs + s, smx, smy, np);
							if (s == 3) { pr.px4[m] = P.x; pr.py4[m] = P.y; }
							else if (s == 7) { pr.px8[m] = P.x; pr.py8[m] = P.y; }
						}
						pr.px12[m] = P.x; pr.py12[m] = P.y;
					}
				}
				last_obs_x[k] = o.p[k].x; last_obs_y[k] = o.p[k].y;
				last_obs_st[k] = o.p[k].st; grass_init[k] = false;
				opp_invis_steps[k] = 0;
			} else if (o.p[k].alive && !o.p[k].vis) {
				++opp_invis_steps[k];
				cur_nop_ok[k] = false;
				cur_pat_ok[k] = false;
				update_grass(gi, o, k, t_obs);
			}
		}

		const Player& me_obs = (hist_t[t_obs % HIST_LEN] == t_obs) ? hist_p[t_obs % HIST_LEN] : me;
		const Dart& md_obs = (hist_t[t_obs % HIST_LEN] == t_obs) ? hist_d[t_obs % HIST_LEN] : md;
		for (int k = 0; k < o.n; ++k) {
			clouds[k] = EnemyCloud();
			clouds[k].k = k;
			if (k == o.seat || is_mate(gi, k) || !o.p[k].alive) continue;
			clouds[k].valid = true;
			bool snapped = (z_contact_t[k] == o.t);

			if (!o.p[k].vis && !snapped) {
				clouds[k].invisible = true;
				i64 sx = 0, sy = 0, cnt = 0;
				i64 best_near = INF_L, best_core = INF_L, best_last = INF_L;
				i64 nx_m = last_obs_x[k], ny_m = last_obs_y[k];
				i64 cx_c = last_obs_x[k], cy_c = last_obs_y[k];
				i64 lx_c = last_obs_x[k], ly_c = last_obs_y[k];
				for (int idx : field.grass_cells) {
					if (!grass_mask[k][idx]) continue;
					i64 gx = cell_center(idx % field.W), gy = cell_center(idx / field.W);
					sx += gx; sy += gy; ++cnt;
					i64 dm = dist_mm(me.x, me.y, gx, gy); if (dm < best_near) { best_near = dm; nx_m = gx; ny_m = gy; }
					i64 dc = dist_mm(field.perm_cx, field.perm_cy, gx, gy); if (dc < best_core) { best_core = dc; cx_c = gx; cy_c = gy; }
					i64 dl = dist_mm(last_obs_x[k], last_obs_y[k], gx, gy); if (dl < best_last) { best_last = dl; lx_c = gx; ly_c = gy; }
				}
				if (cnt > 0) {
					clouds[k].est_x = sx / cnt; clouds[k].est_y = sy / cnt;
					i64 rad = 0;
					for (int idx : field.grass_cells) {
						if (!grass_mask[k][idx]) continue;
						rad = imax(rad, dist_mm(clouds[k].est_x, clouds[k].est_y, cell_center(idx % field.W), cell_center(idx / field.W)));
					}
					clouds[k].est_radius = rad;
					clouds[k].n_grass = 4;
					clouds[k].gr_x[0] = clouds[k].est_x; clouds[k].gr_y[0] = clouds[k].est_y; clouds[k].gr_w[0] = 0.34;
					clouds[k].gr_x[1] = lx_c; clouds[k].gr_y[1] = ly_c; clouds[k].gr_w[1] = 0.28;
					clouds[k].gr_x[2] = nx_m; clouds[k].gr_y[2] = ny_m; clouds[k].gr_w[2] = 0.22;
					clouds[k].gr_x[3] = cx_c; clouds[k].gr_y[3] = cy_c; clouds[k].gr_w[3] = 0.16;
				} else {
					clouds[k].est_x = last_obs_x[k]; clouds[k].est_y = last_obs_y[k];
					clouds[k].est_radius = 2000; clouds[k].n_grass = 1;
					clouds[k].gr_x[0] = last_obs_x[k]; clouds[k].gr_y[0] = last_obs_y[k]; clouds[k].gr_w[0] = 1.0;
				}
				clouds[k].est_dart = reconstruct_dart(gi, o, k, clouds[k].est_x, clouds[k].est_y, t_obs);
				clouds[k].ready_t = compute_ready_t(cf, clouds[k]);
				clouds[k].disarm_pressure = std::min(1.0, std::max(0.0, double(clouds[k].ready_t - 2) / 7.0));
				continue;
			}

			clouds[k].invisible = false;
			clouds[k].contact_snapped = snapped;
			clouds[k].nop_valid = cur_nop_ok[k];
			if (cur_nop_ok[k]) {
				clouds[k].nop_dx4 = cur_nop_dx4[k]; clouds[k].nop_dy4 = cur_nop_dy4[k];
				clouds[k].nop_dx8 = cur_nop_dx8[k]; clouds[k].nop_dy8 = cur_nop_dy8[k];
				clouds[k].nop_p_throw = cur_nop_pth[k]; clouds[k].nop_p_dash = cur_nop_pds[k]; clouds[k].nop_p_tm = cur_nop_ptm[k];
			}
			clouds[k].est_dart = reconstruct_dart(gi, o, k, o.p[k].x, o.p[k].y, t_obs);
			const int ctx = enemy_ctx(cf, o.t, o.p[k], clouds[k].est_dart, dist_mm(o.p[k].x, o.p[k].y, me.x, me.y));
			clouds[k].n_br = NUM_MODES;
			double wsum = 0.0;
			for (int m = 0; m < NUM_MODES; ++m) {
				EnemyBranch& B = clouds[k].br[m];
				B.weight = bayes_w[k][ctx][m];
				if (m == 12 && !clouds[k].nop_valid) B.weight = 0.0;
				if (m == 14 && !cur_pat_ok[k]) B.weight = 0.0;
				Player P; i64 start_s = t_obs;
				if (snapped && !o.p[k].vis) {
					P = Player(); P.alive = 1; P.x = z_contact_x[k]; P.y = z_contact_y[k]; start_s = o.t;
				} else {
					P = o.p[k];
					if (P.st == S_RECALL && m >= 2 && m != 12 && m != 14) { P.st = S_FREE; P.timer = 0; }
				}
				for (int li = 0; li < 5; ++li) { B.lx[li] = P.x; B.ly[li] = P.y; }
				i64 mdx = 0, mdy = 0;
				if (m == 12 && clouds[k].nop_valid) {
					scale_to(clouds[k].nop_dx4, clouds[k].nop_dy4, 1000, mdx, mdy);
				} else if (m == 13) {
					enemy_mind_dir(gi, t_obs, P, o.d[k], me_obs.x, me_obs.y, md_obs, mdx, mdy);
				} else if (m == 14 && cur_pat_ok[k]) {
					scale_to(cur_pat_dx4[k], cur_pat_dy4[k], 1000, mdx, mdy);
				} else {
					mode_dir(gi, t_obs, P, o.d[k], me_obs.x, me_obs.y, md_obs, (m >= 12 ? 0 : m), mdx, mdy);
				}
				bool died_lag = false;
				for (i64 s = start_s; s < o.t; ++s) {
					int li = int(imin(i64(4), s - t_obs));
					if (li >= 0) { B.lx[li] = P.x; B.ly[li] = P.y; }
					i64 smx = mdx, smy = mdy;
					if (m == 12 && clouds[k].nop_valid) {
						i64 rx = o.p[k].x + clouds[k].nop_dx4 - P.x, ry = o.p[k].y + clouds[k].nop_dy4 - P.y;
						i64 rl = ilen(rx, ry);
						if (rl > 80) { i64 mag = imin(i64(1000), rl * 1000 / imax(i64(250), (o.t - s) * 250)); scale_to(rx, ry, imax(i64(250), mag), smx, smy); }
						else { smx = 0; smy = 0; }
					} else if (m == 14 && cur_pat_ok[k]) {
						i64 rx = o.p[k].x + cur_pat_dx4[k] - P.x, ry = o.p[k].y + cur_pat_dy4[k] - P.y;
						i64 rl = ilen(rx, ry);
						if (rl > 80) { i64 mag = imin(i64(1000), rl * 1000 / imax(i64(250), (o.t - s) * 250)); scale_to(rx, ry, imax(i64(250), mag), smx, smy); }
						else { smx = 0; smy = 0; }
					} else if (s < start_s + 2 && m != 1 && m != 2 && m != 13 && ilen(P.vx, P.vy) >= 40) {
						scale_to(P.vx, P.vy, 1000, smx, smy);
					}
					if (P.st == S_FREE && (smx || smy)) safe_step_dir(cf, gi.M(), field.wave_at(s), P.x, P.y, s, smx, smy);
					bool np = false;
					advance_player(cf, gi.M(), P, s, smx, smy, np);
					if (!P.alive) { died_lag = true; break; }
				}
				if (snapped) { P.x = z_contact_x[k]; P.y = z_contact_y[k]; P.alive = 1; died_lag = false; }
				if (z_slashed_until[k] > o.t && P.alive && P.st != S_SLASHED) {
					P.st = S_SLASHED; P.timer = z_slashed_until[k] - o.t; P.vx = 0; P.vy = 0;
				}
				if (died_lag) { B.weight *= 0.04; P = o.p[k]; P.alive = 1; }
				int li_end = int(imin(i64(4), o.t - t_obs));
				for (int li = li_end; li < 5; ++li) { B.lx[li] = P.x; B.ly[li] = P.y; }

				if (m == 0) {
					clouds[k].est_x = P.x; clouds[k].est_y = P.y;
					clouds[k].est_vx = P.vx; clouds[k].est_vy = P.vy;
					clouds[k].est_st = P.st; clouds[k].est_timer = P.timer; clouds[k].est_cd = P.cd;
				}
				if (m == 12 && clouds[k].nop_valid) {
					i64 rx = clouds[k].nop_dx8 - clouds[k].nop_dx4, ry = clouds[k].nop_dy8 - clouds[k].nop_dy4;
					if (!scale_to(rx, ry, 1000, mdx, mdy)) { mdx = 0; mdy = 0; }
				} else if (m == 13) {
					enemy_mind_dir(gi, o.t, P, clouds[k].est_dart, me.x, me.y, md, mdx, mdy);
				} else if (m == 14 && cur_pat_ok[k]) {
					i64 rx = cur_pat_dx8[k] - cur_pat_dx4[k], ry = cur_pat_dy8[k] - cur_pat_dy4[k];
					if (!scale_to(rx, ry, 1000, mdx, mdy)) { mdx = 0; mdy = 0; }
				} else {
					mode_dir(gi, o.t, P, clouds[k].est_dart, me.x, me.y, md, (m >= 12 ? 0 : m), mdx, mdy);
				}
				B.x[0] = P.x; B.y[0] = P.y; B.st[0] = P.st; B.timer[0] = P.timer;
				B.locked[0] = is_true_lock(P.st); B.alive[0] = (P.alive != 0);
				for (int h = 0; h <= CLOUD_H; ++h) {
					i64 cur_t = o.t + h;
					i64 smx = mdx, smy = mdy;
					if (m == 12 && clouds[k].nop_valid && h < 4) {
						i64 rx = o.p[k].x + clouds[k].nop_dx8 - P.x, ry = o.p[k].y + clouds[k].nop_dy8 - P.y;
						i64 rl = ilen(rx, ry);
						if (rl > 80) { i64 mag = imin(i64(1000), rl * 1000 / imax(i64(250), i64(4 - h) * 250)); scale_to(rx, ry, imax(i64(250), mag), smx, smy); }
						else { smx = 0; smy = 0; }
					} else if (m == 14 && cur_pat_ok[k] && h < 4) {
						i64 rx = o.p[k].x + cur_pat_dx8[k] - P.x, ry = o.p[k].y + cur_pat_dy8[k] - P.y;
						i64 rl = ilen(rx, ry);
						if (rl > 80) { i64 mag = imin(i64(1000), rl * 1000 / imax(i64(250), i64(4 - h) * 250)); scale_to(rx, ry, imax(i64(250), mag), smx, smy); }
						else { smx = 0; smy = 0; }
					}
					if (P.st == S_FREE && (smx || smy)) safe_step_dir(cf, gi.M(), field.wave_at(cur_t), P.x, P.y, cur_t, smx, smy);
					bool np = false;
					advance_player(cf, gi.M(), P, cur_t, smx, smy, np);
					B.x[h + 1] = P.x; B.y[h + 1] = P.y; B.st[h + 1] = P.st; B.timer[h + 1] = P.timer;
					B.locked[h + 1] = is_true_lock(P.st); B.alive[h + 1] = (P.alive != 0);
				}
				wsum += B.weight;
			}
			if (wsum > 1e-9) for (int m = 0; m < NUM_MODES; ++m) clouds[k].br[m].weight /= wsum;
			int bm_k = 0;
			for (int m = 1; m < NUM_MODES; ++m) if (clouds[k].br[m].weight > clouds[k].br[bm_k].weight) bm_k = m;
			clouds[k].best_m = bm_k;
			double mx_w = 0.0, my_w = 0.0;
			double lcx[4] = {}, lcy[4] = {};
			for (int m = 0; m < NUM_MODES; ++m) {
				const double bw = clouds[k].br[m].weight;
				mx_w += clouds[k].br[m].x[0] * bw;
				my_w += clouds[k].br[m].y[0] * bw;
				for (int dt = 0; dt < 4; ++dt) { lcx[dt] += clouds[k].br[m].lx[dt] * bw; lcy[dt] += clouds[k].br[m].ly[dt] * bw; }
			}
			if (!snapped) { clouds[k].est_x = i64(std::llround(mx_w)); clouds[k].est_y = i64(std::llround(my_w)); }
			for (int dt = 0; dt < 4; ++dt) { clouds[k].lag_cx[dt] = i64(std::llround(lcx[dt])); clouds[k].lag_cy[dt] = i64(std::llround(lcy[dt])); }
			for (int h = 0; h <= CLOUD_H + 1; ++h) {
				double sx_h = 0.0, sy_h = 0.0, ws_h = 0.0;
				for (int m = 0; m < NUM_MODES; ++m) {
					double bw = clouds[k].br[m].weight;
					if (bw <= 0.0 || !clouds[k].br[m].alive[h]) continue;
					sx_h += clouds[k].br[m].x[h] * bw; sy_h += clouds[k].br[m].y[h] * bw; ws_h += bw;
				}
				if (ws_h > 1e-6) { clouds[k].cx[h] = i64(std::llround(sx_h / ws_h)); clouds[k].cy[h] = i64(std::llround(sy_h / ws_h)); }
				else { clouds[k].cx[h] = clouds[k].br[0].x[h]; clouds[k].cy[h] = clouds[k].br[0].y[h]; }
			}

			double ax_w[4] = {}, ay_w[4] = {};
			for (int dt = 0; dt < 4; ++dt) {
				clouds[k].arm_p[dt] = 0.0;
				clouds[k].arm_x[dt] = clouds[k].lag_cx[dt];
				clouds[k].arm_y[dt] = clouds[k].lag_cy[dt];
			}
			if (o.d[k].st == D_HAND) {
				for (int dt = 0; dt < 4; ++dt) clouds[k].arm_p[dt] = 1.0;
			} else {
				const i64 hit_pr = cf.body_r + cf.dart_r - 60;
				for (int m = 0; m < NUM_MODES; ++m) {
					const EnemyBranch& B = clouds[k].br[m];
					if (B.weight < 0.01) continue;
					Dart Ds = o.d[k];
					bool pruned = false;
					int arm_dt = 99;
					int nlag = int(imin(i64(4), o.t - t_obs));
					i64 rec_tm = (o.p[k].st == S_RECALL && Ds.st == D_RISE) ? o.p[k].timer : -1;
					for (int s = 0; s < nlag; ++s) {
						i64 ts_abs = t_obs + s;
						if (rec_tm > 0 && Ds.st == D_RISE && --rec_tm <= 0) { Ds.st = D_CALL; Ds.left = 0; Ds.age = 0; }
						if (Ds.st == D_HAND) { arm_dt = imin(arm_dt, s); break; }
						const WaveData& wds = field.wave_at(ts_abs);
						if (dart_flying(Ds.st) && own_slash_blocked(cf, wds.live, ts_abs, Ds.x, Ds.y)) {
							Ds.st = D_GROUND; Ds.left = 0; Ds.age = 0;
						}
						i64 ox0 = B.lx[s], oy0 = B.ly[s], ox1 = B.lx[s + 1], oy1 = B.ly[s + 1];
						if (dart_flying(Ds.st)) {
							i64 x0, y0, x1, y1;
							bool is_ret = (Ds.st != D_OUT), reach = false;
							bool wh = step_dart_kin(cf, wds.live, Ds, ox1, oy1, x0, y0, x1, y1, reach);
							if (cf.clash && z_clash_t == ts_abs &&
								seg_dist_origin(x0 - z_clash_x, y0 - z_clash_y, x1 - z_clash_x, y1 - z_clash_y) <= double(cf.dart_r * 2 + 120)) {
								x1 = z_clash_x; y1 = z_clash_y; Ds.st = D_GROUND; Ds.left = 0; Ds.age = 0; wh = false; reach = false;
							}
							if (hist_t[ts_abs % HIST_LEN] == ts_abs && hist_t[(ts_abs + 1) % HIST_LEN] == ts_abs + 1) {
								const Player& p0 = hist_p[ts_abs % HIST_LEN], &p1 = hist_p[(ts_abs + 1) % HIST_LEN];
								if (seg_near_origin(x0 - p0.x, y0 - p0.y, x1 - p1.x, y1 - p1.y, hit_pr)) { pruned = true; break; }
							}
							Ds.x = x1; Ds.y = y1;
							if (wh) { Ds.st = D_GROUND; Ds.left = 0; Ds.age = 0; }
							else if (Ds.st != D_GROUND) {
								++Ds.age;
								if (Ds.st == D_OUT && Ds.left <= 0) { Ds.st = D_BACK; Ds.left = 0; Ds.age = 0; }
								else if (is_ret && (reach || seg_near_origin(x0 - ox0, y0 - oy0, x1 - ox1, y1 - oy1, cf.catch_r))) {
									Ds.st = D_HAND; arm_dt = imin(arm_dt, s + 1);
								}
							}
						}
						if (Ds.st == D_GROUND && dist_mm(ox1, oy1, Ds.x, Ds.y) <= cf.pick_r + 30) {
							Ds.st = D_HAND; arm_dt = imin(arm_dt, s + 1);
						}
					}
					if (!pruned && arm_dt < 4) {
						for (int dt = arm_dt; dt < 4; ++dt) {
							clouds[k].arm_p[dt] += B.weight;
							ax_w[dt] += B.lx[dt] * B.weight;
							ay_w[dt] += B.ly[dt] * B.weight;
						}
					}
				}
				for (int dt = 0; dt < 4; ++dt) {
					if (clouds[k].arm_p[dt] > 1e-6) {
						clouds[k].arm_x[dt] = i64(std::llround(ax_w[dt] / clouds[k].arm_p[dt]));
						clouds[k].arm_y[dt] = i64(std::llround(ay_w[dt] / clouds[k].arm_p[dt]));
					}
				}
			}
			clouds[k].ready_t = compute_ready_t(cf, clouds[k]);
			if (clouds[k].arm_p[3] >= 0.22 && clouds[k].ready_t > 1) {
				int lock_r = (clouds[k].est_st == S_FREE || clouds[k].est_st == S_RECALL) ? 0 : int(imax(i64(0), clouds[k].est_timer));
				clouds[k].ready_t = imin(clouds[k].ready_t, lock_r);
			}
			clouds[k].disarm_pressure = std::min(1.0, std::max(0.0, double(clouds[k].ready_t - 2) / 7.0));
		}

		int alive_vis_cnt = 0;
		for (int k = 0; k < o.n; ++k) if (clouds[k].valid) ++alive_vis_cnt;
		if (cf.mode == M_FFA && alive_vis_cnt >= 2) {
			for (int k = 0; k < o.n; ++k) {
				if (!clouds[k].valid || clouds[k].invisible) continue;
				i64 d_me = dist_mm(me.x, me.y, clouds[k].est_x, clouds[k].est_y);
				for (int q = 0; q < o.n; ++q) {
					if (q == k || !clouds[q].valid || clouds[q].invisible) continue;
					i64 dq = dist_mm(clouds[q].est_x, clouds[q].est_y, clouds[k].est_x, clouds[k].est_y);
					if (dq + 500 < d_me && dq < 5400) { clouds[k].occupied = true; break; }
					if (dq < 6200 && (o.p[k].ax || o.p[k].ay) &&
						(o.p[k].st == S_THROW || o.p[k].st == S_SLASH || o.p[k].st == S_DASH)) {
						i64 dmx = me.x - o.p[k].x, dmy = me.y - o.p[k].y;
						i64 dqx = clouds[q].est_x - o.p[k].x, dqy = clouds[q].est_y - o.p[k].y;
						if ((dqx * o.p[k].ax + dqy * o.p[k].ay) > 700 * imax(i64(1), dq) &&
							(dmx * o.p[k].ax + dmy * o.p[k].ay) < 250 * imax(i64(1), d_me)) {
							clouds[k].occupied = true; break;
						}
					}
				}
				if (!clouds[k].occupied && d_me > 3000 && clouds[k].nop_valid && clouds[k].nop_p_tm < 0.24) clouds[k].occupied = true;
			}
		}
	}

	void build_threats(const GameInfo& gi, const Obs& o, const EnemyCloud* clouds, ThreatField& tf, int alive_e) const {
		tf.clear();
		const Config& cf = gi.cfg;
		const Player& me = o.me();
		const i64 t_obs = imax(i64(0), o.t - cf.delay);

		const i64 hit_prune_l0 = cf.body_r + cf.dart_r - 55;
		for (int k = 0; k < o.n; ++k) {
			if (k == o.seat) continue;
			bool alive_k = (o.p[k].alive != 0);
			i64 fb_ox = (alive_k && clouds[k].valid) ? clouds[k].est_x : last_obs_x[k];
			i64 fb_oy = (alive_k && clouds[k].valid) ? clouds[k].est_y : last_obs_y[k];
			bool vis_enemy = (alive_k && !is_mate(gi, k) && clouds[k].valid && !clouds[k].invisible && o.p[k].vis);
			Dart D0 = (!alive_k || is_mate(gi, k))
					? (dart_flying(o.d[k].st) ? reconstruct_dart(gi, o, k, fb_ox, fb_oy, t_obs) : o.d[k])
					: clouds[k].est_dart;
			bool will_rel = (alive_k && !is_mate(gi, k) && clouds[k].valid && !clouds[k].invisible && clouds[k].est_st == S_THROW);
			bool will_cal = (alive_k && !is_mate(gi, k) && clouds[k].valid && !clouds[k].invisible && clouds[k].est_st == S_RECALL && D0.st == D_RISE);
			bool from_obs_multi = (vis_enemy && (o.d[k].st == D_BACK || o.d[k].st == D_CALL || (o.d[k].st == D_OUT && o.d[k].left <= 5200)));
			if (!from_obs_multi && !dart_flying(D0.st) && !will_rel && !will_cal) continue;

			bool multi_br = from_obs_multi || (vis_enemy && (D0.st == D_BACK || D0.st == D_CALL || will_cal || (D0.st == D_OUT && D0.left <= 3600)));
			int bord[NUM_MODES];
			int n_rep = 1;
			if (multi_br) {
				for (int m = 0; m < NUM_MODES; ++m) bord[m] = m;
				std::sort(bord, bord + NUM_MODES, [&](int a, int b) { return clouds[k].br[a].weight > clouds[k].br[b].weight; });
				n_rep = (cf.mode == M_TEAM) ? 3 : 6;
			} else {
				bord[0] = 0;
			}

			Dart br_D[6];
			bool br_ok[6];
			double br_w_raw[6];
			double surv_wsum = 0.0, all_wsum = 0.0;
			int nlag = int(imin(i64(4), o.t - t_obs));
			for (int bi = 0; bi < n_rep; ++bi) {
				int m = bord[bi];
				br_w_raw[bi] = multi_br ? clouds[k].br[m].weight : 1.0;
				all_wsum += br_w_raw[bi];
				if (!from_obs_multi) {
					br_D[bi] = D0;
					br_ok[bi] = true;
					surv_wsum += br_w_raw[bi];
					continue;
				}
				Dart Ds = o.d[k];
				bool pruned = false;
				const EnemyBranch& B = clouds[k].br[m];
				for (int s = 0; s < nlag; ++s) {
					i64 ts_abs = t_obs + s;
					const WaveData& wds = field.wave_at(ts_abs);
					if (dart_flying(Ds.st) && own_slash_blocked(cf, wds.live, ts_abs, Ds.x, Ds.y)) {
						Ds.st = D_GROUND; Ds.left = 0; Ds.age = 0; break;
					}
					if (!dart_flying(Ds.st)) break;
					i64 ox0 = B.lx[s], oy0 = B.ly[s], ox1 = B.lx[s + 1], oy1 = B.ly[s + 1];
					i64 x0, y0, x1, y1;
					bool is_ret = (Ds.st != D_OUT), reach = false;
					bool wh = step_dart_kin(cf, wds.live, Ds, ox1, oy1, x0, y0, x1, y1, reach);
					if (cf.clash && z_clash_t == ts_abs &&
						seg_dist_origin(x0 - z_clash_x, y0 - z_clash_y, x1 - z_clash_x, y1 - z_clash_y) <= double(cf.dart_r * 2 + 120)) {
						Ds.st = D_GROUND; Ds.x = z_clash_x; Ds.y = z_clash_y; Ds.left = 0; Ds.age = 0; break;
					}
					if (hist_t[ts_abs % HIST_LEN] == ts_abs && hist_t[(ts_abs + 1) % HIST_LEN] == ts_abs + 1) {
						const Player& p0 = hist_p[ts_abs % HIST_LEN], &p1 = hist_p[(ts_abs + 1) % HIST_LEN];
						if (seg_near_origin(x0 - p0.x, y0 - p0.y, x1 - p1.x, y1 - p1.y, hit_prune_l0)) {
							pruned = true; break;
						}
					}
					Ds.x = x1; Ds.y = y1;
					if (wh) { Ds.st = D_GROUND; Ds.left = 0; Ds.age = 0; break; }
					++Ds.age;
					if (Ds.st == D_OUT && Ds.left <= 0) { Ds.st = D_BACK; Ds.left = 0; Ds.age = 0; }
					else if (is_ret && (reach || seg_near_origin(x0 - ox0, y0 - oy0, x1 - ox1, y1 - oy1, cf.catch_r))) {
						Ds.st = D_HAND; Ds.left = 0; Ds.age = 0; break;
					}
				}
				br_D[bi] = Ds;
				br_ok[bi] = !pruned;
				if (!pruned) surv_wsum += br_w_raw[bi];
			}
			bool use_surv = (surv_wsum > 1e-6);
			double denom = use_surv ? surv_wsum : std::max(1e-6, all_wsum);
			bool emitted_out = false;

			for (int bi = 0; bi < n_rep; ++bi) {
				if (use_surv && !br_ok[bi]) continue;
				int m = bord[bi];
				double bw = multi_br ? (br_w_raw[bi] / denom) : 1.0;
				Dart D = br_D[bi];
				bool rel = (!from_obs_multi && will_rel), cal = (!from_obs_multi && will_cal);
				if (!dart_flying(D.st) && !rel && !cal) continue;
				i64 rtm = clouds[k].valid ? clouds[k].est_timer : 0;
				int seg_rel_h = (rel || cal) ? int(imax(i64(0), rtm - 1)) : -1;

				for (int h = 0; h < HORIZON; ++h) {
					const WaveData& wd = field.wave_at(o.t + h);
					i64 ox = (alive_k && !is_mate(gi, k) && clouds[k].valid && !clouds[k].invisible) ? clouds[k].br[m].x[h + 1] : fb_ox;
					i64 oy = (alive_k && !is_mate(gi, k) && clouds[k].valid && !clouds[k].invisible) ? clouds[k].br[m].y[h + 1] : fb_oy;
					bool fresh = false;
					if (rel) {
						if (--rtm <= 0) {
							rel = false; D.st = D_OUT; D.x = ox; D.y = oy; D.vx = o.p[k].ax; D.vy = o.p[k].ay;
							D.left = cf.range; D.age = 0; fresh = true;
						}
					} else if (cal) {
						if (--rtm <= 0) { cal = false; D.st = D_CALL; D.left = 0; D.age = 0; }
					}
					if (!dart_flying(D.st) || fresh) continue;
					bool is_ret = (D.st != D_OUT), reach = false;
					i64 x0, y0, x1, y1;
					bool wall = step_dart_kin(cf, wd.live, D, ox, oy, x0, y0, x1, y1, reach);
					++D.age;
					if (is_ret || !emitted_out) {
						double seg_w = is_ret ? bw : 1.0;
						bool can_blk = (!is_mate(gi, k) && (!emitted_out || bw >= 0.14));
						i64 buf = is_ret ? 620 : ((o.p[k].st == S_THROW) ? 500 : 300);
						tf.add(h, {k, k, 0, is_ret, can_blk, x0, y0, x1, y1, buf, seg_w, seg_rel_h, -1});
					}
					D.x = x1; D.y = y1;
					if (wall) { D.st = D_GROUND; break; }
					if (D.st == D_OUT && D.left <= 0) { D.st = D_BACK; D.left = 0; D.age = 0; }
					else if (is_ret && (reach || (alive_k && seg_near_origin(x0 - ox, y0 - oy, x1 - ox, y1 - oy, cf.catch_r)))) {
						D.st = D_HAND; break;
					}
				}
				emitted_out = true;
			}
		}

		static constexpr double DT_W[4] = {0.34, 0.26, 0.23, 0.17};
		const i64 hit_prune = cf.body_r + cf.dart_r - 70;
		for (int k = 0; k < o.n; ++k) {
			if (!clouds[k].valid) continue;
			if (clouds[k].invisible || !o.p[k].vis) {
				if (clouds[k].invisible && clouds[k].ready_t <= 2 && clouds[k].n_grass > 0) {
					int inv_s = opp_invis_steps[k];
					double camp_decay = 1.0;
					if (alive_e == 1 && inv_s > 28) {
						camp_decay = std::max(0.35, 1.0 - double(inv_s - 28) / 48.0);
					} else if (alive_e >= 2 && inv_s > 48) {
						camp_decay = std::max(0.55, 1.0 - double(inv_s - 48) / 80.0);
					}
					int g_idxs[2] = {0, clouds[k].n_grass > 2 ? 2 : -1};
					for (int gi_i = 0; gi_i < 2; ++gi_i) {
						int gslot = g_idxs[gi_i];
						if (gslot < 0) continue;
						i64 gx = clouds[k].gr_x[gslot], gy = clouds[k].gr_y[gslot];
						i64 d_gm = dist_mm(gx, gy, me.x, me.y);
						if (d_gm < 400 || d_gm > 6500) continue;
						bool g_wall = wall_between(field.cur().live, gx, gy, me.x, me.y);
						i64 g_off_x = 0, g_off_y = 0;
						if (g_wall) {
							if (alive_e != 1 || d_gm > 5400) continue;
							i64 px = 0, py = 0; bool found_c = false;
							if (scale_to(-(me.y - gy), me.x - gx, 540, px, py)) {
								for (int side : {1, -1}) {
									if (!wall_between(field.cur().live, gx, gy, me.x + side * px, me.y + side * py)) {
										g_off_x = side * px; g_off_y = side * py; found_c = true; break;
									}
								}
							}
							if (!found_c) continue;
						}
						double gw_base = ((gslot == 2) ? 0.52 : (0.55 * clouds[k].gr_w[0] + 0.18)) * camp_decay;
						if (alive_e == 1 && gslot == 2 && inv_s >= 34 && d_gm < 2800) gw_base *= 0.65;
						if (clouds[k].est_radius > 2400) gw_base *= 0.72;
						for (int dt : {1, 2, 3}) {
							i64 t_thr = t_obs + dt, t_rel = t_thr + cf.throw_pre;
							i64 t_aim = imax(i64(0), t_thr - cf.delay);
							i64 tx = me.x, ty = me.y;
							if (hist_t[t_aim % HIST_LEN] == t_aim) { tx = hist_p[t_aim % HIST_LEN].x; ty = hist_p[t_aim % HIST_LEN].y; }
							i64 uax, uay;
							if (!scale_to(tx + g_off_x - gx, ty + g_off_y - gy, UNIT, uax, uay)) continue;
							emit_blind_ray(cf, field.cur().live, tf, k, gx, gy, uax, uay, t_rel, o.t, hit_prune,
										   DT_W[dt] * gw_base * (g_wall ? 0.65 : 1.0), 420, int(t_rel - o.t), dt + 1);
						}
					}
				}
				continue;
			}
			i64 d_em = dist_mm(clouds[k].est_x, clouds[k].est_y, me.x, me.y);
			if (d_em > 7000 || d_em < 280) continue;

			int free_dt = 99;
			if (o.p[k].st == S_FREE || o.p[k].st == S_RECALL) free_dt = 0;
			else if (o.p[k].st == S_THROWN || o.p[k].st == S_SLASHED || o.p[k].st == S_KICKED ||
					 o.p[k].st == S_DASH || o.p[k].st == S_STUN) {
				if (o.p[k].timer <= cf.delay) free_dt = int(imax(i64(0), o.p[k].timer));
			}
			if (free_dt >= int(cf.delay) && clouds[k].ready_t > 1) continue;

			double p_arm[4] = {clouds[k].arm_p[0], clouds[k].arm_p[1], clouds[k].arm_p[2], clouds[k].arm_p[3]};
			if (o.d[k].st == D_GROUND && p_arm[3] < 0.25 && dist_mm(o.p[k].x, o.p[k].y, o.d[k].x, o.d[k].y) <= cf.pick_r + 4 * cf.run_v + 120) {
				Player Ps = o.p[k];
				i64 gdx = 0, gdy = 0;
				if (scale_to(o.d[k].x - Ps.x, o.d[k].y - Ps.y, 1000, gdx, gdy)) {
					for (int s = 0; s < 4; ++s) {
						if (dist_mm(Ps.x, Ps.y, o.d[k].x, o.d[k].y) <= cf.pick_r + 40) {
							for (int j = s; j < 4; ++j) p_arm[j] = std::max(p_arm[j], 0.72);
							break;
						}
						bool np = false; advance_player(cf, gi.M(), Ps, t_obs + s, gdx, gdy, np);
					}
				}
			}
			if (p_arm[3] < 0.16 && clouds[k].ready_t > 0) continue;

			int aord[NUM_AIMS] = {0, 1, 2, 3, 4, 5};
			std::sort(aord, aord + NUM_AIMS, [&](int a, int b) { return aim_w[k][a] > aim_w[k][b]; });
			int aims_use[4] = {aord[0], aord[1], aord[2], aord[3]};
			bool has_direct = false;
			for (int mi = 0; mi < 4; ++mi) if (aims_use[mi] == 0 || aims_use[mi] == 4) has_direct = true;
			if (!has_direct) aims_use[3] = (aim_w[k][0] >= aim_w[k][4]) ? 0 : 4;

			double occ_m = clouds[k].occupied ? 0.48 : 1.0;
			if (clouds[k].nop_valid) {
				double p_me = (alive_e >= 2) ? (clouds[k].nop_p_throw * clouds[k].nop_p_tm) : clouds[k].nop_p_throw;
				double nm = (alive_e >= 2)
					? std::min(2.05, std::max(0.65, 0.65 + 2.45 * p_me))
					: std::min(1.85, std::max(0.74, 0.74 + 1.45 * p_me));
				occ_m = (alive_e >= 2 && clouds[k].occupied) ? (0.55 * nm + 0.22) : nm;
			}
			if (cf.mode == M_DUEL && is_melee_rusher(k, o.t, 1)) occ_m *= 0.12;

			for (int dt = free_dt; dt < 4; ++dt) {
				if (p_arm[dt] < 0.16) continue;
				i64 t_launch = t_obs + dt;
				if (t_launch >= o.t) continue;
				i64 ex = (o.d[k].st == D_HAND) ? clouds[k].lag_cx[dt] : clouds[k].arm_x[dt];
				i64 ey = (o.d[k].st == D_HAND) ? clouds[k].lag_cy[dt] : clouds[k].arm_y[dt];
				i64 t_seen = imax(i64(0), t_launch - cf.delay);
				const Player& ms = (hist_t[t_seen % HIST_LEN] == t_seen) ? hist_p[t_seen % HIST_LEN] : me;
				const Dart& mds = (hist_t[t_seen % HIST_LEN] == t_seen) ? hist_d[t_seen % HIST_LEN] : o.my_dart();
				i64 t_sm = imax(i64(0), t_seen - 4);
				i64 sm_vx = ms.vx, sm_vy = ms.vy;
				if (t_seen > t_sm && hist_t[t_sm % HIST_LEN] == t_sm && hist_t[t_seen % HIST_LEN] == t_seen) {
					sm_vx = rdiv(ms.x - hist_p[t_sm % HIST_LEN].x, t_seen - t_sm);
					sm_vy = rdiv(ms.y - hist_p[t_sm % HIST_LEN].y, t_seen - t_sm);
				}
				double vis_m = 1.0;
				if (cf.mode == M_FFA && ms.expose == 0 && !dart_flying(mds.st) && mds.st != D_RISE &&
					cell_of_point(cf, gi.M(), ms.x, ms.y, t_seen) == C_GRASS &&
					dist_mm(ms.x, ms.y, ex, ey) > cf.see_r + 120) {
					vis_m = 0.45;
				}
				i64 t_rel = t_launch + cf.throw_pre;
				const Player& mr = (hist_t[imin(o.t, t_rel) % HIST_LEN] == imin(o.t, t_rel)) ? hist_p[imin(o.t, t_rel) % HIST_LEN] : me;
				i64 de = dist_mm(ex, ey, mr.x, mr.y);
				if (de > 7000 || de < 200) continue;
				if (wall_between(field.cur().live, ex, ey, mr.x, mr.y)) {
					if ((((alive_e == 1) && de < 5600) || (cf.mode == M_FFA && de < 5000 && !clouds[k].occupied))) {
						i64 px = 0, py = 0;
						if (scale_to(-(mr.y - ey), mr.x - ex, 540, px, py)) {
							for (int side : {1, -1}) {
								i64 tx = mr.x + side * px, ty = mr.y + side * py;
								if (!wall_between(field.cur().live, ex, ey, tx, ty)) {
									i64 uax = 0, uay = 0;
									double pw = DT_W[dt] * 0.42 * occ_m * p_arm[dt] * vis_m;
									if (pw >= 0.015 && scale_to(tx - ex, ty - ey, UNIT, uax, uay))
										emit_blind_ray(cf, field.cur().live, tf, k, ex, ey, uax, uay, t_rel, o.t, hit_prune,
													   pw, 420, int(t_rel - o.t), dt + 1);
								}
							}
						}
					}
					continue;
				}
				i64 flt = imax(i64(2), imin(i64(9), de / 750 + 1));
				i64 lf = flt + cf.delay;

				for (int mi = 0; mi < 4; ++mi) {
					int am = aims_use[mi];
					i64 tx = ms.x, ty = ms.y;
					if (am == 1) { tx = ms.x + rdiv(ms.vx * (lf + cf.throw_pre), 2); ty = ms.y + rdiv(ms.vy * (lf + cf.throw_pre), 2); }
					else if (am == 2) { tx = ms.x + ms.vx * lf; ty = ms.y + ms.vy * lf; }
					else if (am == 3) { tx = ms.x + ms.vx * (lf + cf.throw_pre); ty = ms.y + ms.vy * (lf + cf.throw_pre); }
					else if (am == 4) { tx = mr.x; ty = mr.y; }
					else if (am == 5) { tx = ms.x + sm_vx * lf; ty = ms.y + sm_vy * lf; }
					i64 uax, uay;
					double pw = DT_W[dt] * aim_w[k][am] * occ_m * p_arm[dt] * vis_m;
					if (pw < 0.015 || !scale_to(tx - ex, ty - ey, UNIT, uax, uay)) continue;
					emit_blind_ray(cf, field.cur().live, tf, k, ex, ey, uax, uay, t_rel, o.t, hit_prune,
								   pw, 430, int((alive_e >= 2 ? (t_rel - 1) : t_rel) - o.t), dt + 1);
				}
			}
			if (clouds[k].ready_t <= 0 && d_em <= 4800 && !wall_between(field.cur().live, clouds[k].est_x, clouds[k].est_y, me.x, me.y)) {
				i64 ex = clouds[k].est_x, ey = clouds[k].est_y;
				const Player& ms0 = (hist_t[t_obs % HIST_LEN] == t_obs) ? hist_p[t_obs % HIST_LEN] : me;
				const Dart& mds0 = (hist_t[t_obs % HIST_LEN] == t_obs) ? hist_d[t_obs % HIST_LEN] : o.my_dart();
				double vis_m0 = 1.0;
				if (cf.mode == M_FFA && ms0.expose == 0 && !dart_flying(mds0.st) && mds0.st != D_RISE &&
					cell_of_point(cf, gi.M(), ms0.x, ms0.y, t_obs) == C_GRASS &&
					dist_mm(ms0.x, ms0.y, ex, ey) > cf.see_r + 120) {
					vis_m0 = 0.45;
				}
				i64 tx_l[2] = {me.x, ms0.x + ms0.vx * 5}, ty_l[2] = {me.y, ms0.y + ms0.vy * 5};
				for (int ri = 0; ri < 2; ++ri) {
					i64 uax, uay;
					if (!scale_to(tx_l[ri] - ex, ty_l[ri] - ey, UNIT, uax, uay)) continue;
					emit_blind_ray(cf, field.cur().live, tf, k, ex, ey, uax, uay, o.t + cf.throw_pre, o.t, hit_prune,
								   0.095 * occ_m * vis_m0, 380, int(cf.throw_pre - 1), int(cf.delay) + 1);
				}
			}
		}

		if (cf.mode == M_FFA) {
			for (int a = 0; a < o.n; ++a) {
				if (!clouds[a].valid || clouds[a].invisible || clouds[a].ready_t > 2) continue;
				int best_b = -1; i64 best_d = 6600;
				for (int b = 0; b < o.n; ++b) {
					if (b == a || !clouds[b].valid || clouds[b].invisible) continue;
					i64 d = dist_mm(clouds[a].est_x, clouds[a].est_y, clouds[b].est_x, clouds[b].est_y);
					if (d < best_d) { best_d = d; best_b = b; }
				}
				if (best_b < 0 || best_d < 700) continue;
				if (wall_between(field.cur().live, clouds[a].est_x, clouds[a].est_y, clouds[best_b].est_x, clouds[best_b].est_y)) continue;
				i64 cux, cuy;
				if (scale_to(clouds[best_b].est_x - clouds[a].est_x, clouds[best_b].est_y - clouds[a].est_y, UNIT, cux, cuy)) {
					i64 cx0 = clouds[a].est_x, cy0 = clouds[a].est_y, cleft = imin(cf.range, best_d + 700);
					for (int h = 0; h < 5 && cleft > 0; ++h) {
						i64 spd = imax(cf.dart_vmin, cf.dart_v - i64(h) * cf.dart_dec), m1 = imin(spd, cleft);
						i64 cx1 = cx0 + rdiv(cux * m1, UNIT), cy1 = cy0 + rdiv(cuy * m1, UNIT);
						i64 hx, hy;
						bool wh = seg_wall(field.cur().live, cx0, cy0, cx1, cy1, hx, hy);
						if (wh) { cx1 = hx; cy1 = hy; }
						double cf_w = clouds[a].nop_valid
							? std::min(1.00, std::max(0.26, 0.26 + 1.75 * clouds[a].nop_p_throw * (1.0 - clouds[a].nop_p_tm)))
							: 0.45;
						tf.add(h, {a, -1, 2, false, false, cx0, cy0, cx1, cy1, 300, cf_w, 1, -1});
						if (wh) break;
						cx0 = cx1; cy0 = cy1; cleft -= m1;
					}
				}
			}
		}
	}

	void update_strategic_field(const GameInfo& gi, const Obs& o, const EnemyCloud* clouds, int alive_e) {
		if (o.t - field.last_strat_t < 6 && field.last_strat_t >= 0) return;
		field.last_strat_t = o.t;
		const Config& cf = gi.cfg;
		const WaveData& wd = field.cur();
		const int W = field.W, H = field.H, N = field.N;
		double cur[MAX_CELLS], nxt[MAX_CELLS];

		bool late_col = (o.t >= cf.col_start - 70);
		bool early_4p = (alive_e >= 3 && o.t < cf.col_start - 90);
		for (int u = 0; u < N; ++u) {
			int ux = u % W, uy = u / W, tp = wd.live.at(ux, uy);
			if (tp == C_WALL || tp == C_PIT) { cur[u] = -1e4; continue; }
			double v = 0.0;
			int cw = wd.core_walk[u];
			if (cw < INF_I / 2) v -= double(cw) * (late_col ? 0.55 : (early_4p ? 0.05 : 0.14));
			else if (wd.core_dash[u] < INF_I / 2) v -= (late_col ? 10.0 : 1.8) + double(wd.core_dash[u]) * 0.25;
			else v -= (late_col ? 30.0 : 5.0);
			v += std::min(16, int(wd.room[u])) * 0.09;
			if (wd.pit_dist[u] <= 1) v -= 1.6;
			else if (wd.pit_dist[u] == 2) v -= 0.5;
			if (tp == C_GRASS) {
				i64 fs_u = point_fall_step(cf, gi.M(), cell_center(ux), cell_center(uy));
				if (fs_u > o.t + 55) {
					if (alive_e >= 2) {
						i64 gcx = cell_center(ux), gcy = cell_center(uy), md_e = INF_L;
						for (int k = 0; k < o.n; ++k)
							if (clouds[k].valid) md_e = imin(md_e, dist_mm(gcx, gcy, clouds[k].est_x, clouds[k].est_y));
						v += (md_e > cf.see_r + 250) ? 3.05 : 0.70;
					} else {
						v += 0.55;
					}
				}
			}
			if (o.my_dart().st == D_GROUND && field.bfs_dart[u] < INF_I / 2) {
				v -= double(field.bfs_dart[u]) * 0.35;
			}
			i64 cx = cell_center(ux), cy = cell_center(uy);
			for (int k = 0; k < o.n; ++k) {
				if (!clouds[k].valid) continue;
				i64 d = dist_mm(cx, cy, clouds[k].est_x, clouds[k].est_y);
				if (clouds[k].ready_t <= 2) {
					if (d < 4600) v -= double(4600 - d) / 4600.0 * (alive_e >= 2 ? 2.4 : 1.4);
				} else if (alive_e == 1 && d < 5500) {
					v += double(5500 - d) / 5500.0 * 1.1;
				}
			}
			cur[u] = v;
		}
		static constexpr int dx4[4] = {1, -1, 0, 0}, dy4[4] = {0, 0, 1, -1};
		for (int it = 0; it < 6; ++it) {
			for (int u = 0; u < N; ++u) {
				if (cur[u] < -5000.0) { nxt[u] = cur[u]; continue; }
				double best_nb = cur[u];
				int ux = u % W, uy = u / W;
				for (int d = 0; d < 4; ++d) {
					int vx = ux + dx4[d], vy = uy + dy4[d];
					if (vx < 0 || vy < 0 || vx >= W || vy >= H) continue;
					int v = vy * W + vx;
					if (cur[v] > -5000.0 && cur[v] - 0.18 > best_nb) best_nb = cur[v] - 0.18;
				}
				for (int ei = wd.gap_head[u]; ei < wd.gap_head[u + 1]; ++ei) {
					int v = wd.gap_edges[ei].to;
					if (cur[v] > -5000.0 && cur[v] - 1.10 > best_nb) best_nb = cur[v] - 1.10;
				}
				nxt[u] = 0.55 * cur[u] + 0.45 * best_nb;
			}
			std::memcpy(cur, nxt, sizeof(double) * N);
		}
		for (int u = 0; u < N; ++u) field.strat_field[u] = cur[u];
	}

	void exact_throw_release_pos(const GameInfo& gi, Player P, i64 t0, i64 mx, i64 my, i64& rx, i64& ry) const {
		const Config& cf = gi.cfg;
		P.st = S_THROW; P.timer = cf.throw_pre;
		for (i64 s = 0; s < cf.throw_pre; ++s) {
			bool np = false;
			advance_player(cf, gi.M(), P, t0 + s, mx, my, np);
		}
		rx = P.x; ry = P.y;
	}

	void find_best_aims(const GameInfo& gi, const Obs& o, const EnemyCloud* clouds,
						i64 rel_x, i64 rel_y, int alive_e, AimCand aims_out[3]) const {
		aims_out[0] = aims_out[1] = aims_out[2] = AimCand();
		const Config& cf = gi.cfg;
		i64 ux_l[88], uy_l[88]; int nc = 0;
		auto add_u = [&](i64 dx, i64 dy, int lim = 80) {
			if (nc >= lim || nc >= 80) return;
			i64 ux, uy;
			if (!scale_to(dx, dy, 1000, ux, uy)) return;
			for (int i = 0; i < nc; ++i) if (ux_l[i] * ux + uy_l[i] * uy > 999200) return;
			ux_l[nc] = ux; uy_l[nc] = uy; ++nc;
		};

		int ord[MAXP], ecnt = 0;
		for (int k = 0; k < o.n; ++k) if (clouds[k].valid) ord[ecnt++] = k;
		for (int i = 1; i < ecnt; ++i) {
			int cur = ord[i], j = i - 1;
			i64 dc = dist_mm(rel_x, rel_y, clouds[cur].est_x, clouds[cur].est_y) + (clouds[cur].invisible ? 3800 : 0) - (clouds[cur].ready_t >= 3 ? 1600 : 0);
			while (j >= 0) {
				int prev = ord[j];
				i64 dp = dist_mm(rel_x, rel_y, clouds[prev].est_x, clouds[prev].est_y) + (clouds[prev].invisible ? 3800 : 0) - (clouds[prev].ready_t >= 3 ? 1600 : 0);
				if (dp <= dc) break;
				ord[j + 1] = prev; --j;
			}
			ord[j + 1] = cur;
		}

		const int stall = (alive_e == 1) ? int(imax(i64(0), o.t - last_combat_t)) : 0;
		static constexpr i64 CUM_D[13] = {0, 900, 1750, 2550, 3300, 4000, 4650, 5250, 5800, 6300, 6750, 7150, 7200};
		int max_t = (cf.mode == M_TEAM) ? 2 : 3;
		for (int ei = 0; ei < imin(ecnt, max_t); ++ei) {
			int k = ord[ei];
			int lim = (ecnt == 1) ? 72 : (ei == 0 ? 34 : (ei == 1 ? 58 : 80));
			if (clouds[k].invisible) {
				i64 max_gr_r = (alive_e == 1 && stall >= 60 && opp_invis_steps[k] >= 35) ? 2100 : 1500;
				if (clouds[k].est_radius <= max_gr_r && dist_mm(rel_x, rel_y, clouds[k].est_x, clouds[k].est_y) <= cf.range - 350 &&
					!wall_between(field.cur().live, rel_x, rel_y, clouds[k].est_x, clouds[k].est_y)) {
					add_u(clouds[k].est_x - rel_x, clouds[k].est_y - rel_y, lim);
					if (clouds[k].n_grass > 2 && !wall_between(field.cur().live, rel_x, rel_y, clouds[k].gr_x[2], clouds[k].gr_y[2]))
						add_u(clouds[k].gr_x[2] - rel_x, clouds[k].gr_y[2] - rel_y, lim);
				}
				continue;
			}
			if (dist_mm(rel_x, rel_y, clouds[k].est_x, clouds[k].est_y) > cf.range + 2200) continue;
			if (alive_e == 1 && (clouds[k].est_dart.st == D_GROUND || clouds[k].est_dart.st == D_RISE)) {
				i64 gdx = clouds[k].est_dart.x, gdy = clouds[k].est_dart.y;
				if (dist_mm(rel_x, rel_y, gdx, gdy) <= cf.range - 200 && !wall_between(field.cur().live, rel_x, rel_y, gdx, gdy)) {
					add_u(gdx - rel_x, gdy - rel_y, lim);
					add_u((gdx + clouds[k].est_x) / 2 - rel_x, (gdy + clouds[k].est_y) / 2 - rel_y, lim);
				}
			}
			i64 nom_dx = 0, nom_dy = 0;
			double wx = 0.0, wy = 0.0, wt = 0.0;
			for (int m = 0; m < clouds[k].n_br; ++m) {
				const EnemyBranch& B = clouds[k].br[m];
				if (B.weight < 0.015 && m > 0) continue;
				int bf = -1; i64 berr = INF_L;
				for (int f = 1; f <= 11 && f + int(cf.throw_pre) <= CLOUD_H; ++f) {
					int ti = f + int(cf.throw_pre);
					if (!B.alive[ti]) continue;
					i64 err = iabs(dist_mm(rel_x, rel_y, B.x[ti], B.y[ti]) - CUM_D[f]);
					if (err < berr) { berr = err; bf = f; }
				}
				if (bf > 0) {
					int ti = bf + int(cf.throw_pre);
					if (!wall_between(field.cur().live, rel_x, rel_y, B.x[ti], B.y[ti])) {
						i64 hdx = B.x[ti] - rel_x, hdy = B.y[ti] - rel_y;
						add_u(hdx, hdy, lim);
						wx += hdx * B.weight; wy += hdy * B.weight; wt += B.weight;
						if (m == 0) { nom_dx = hdx; nom_dy = hdy; }
					}
				}
			}
			if (wt > 0.05) {
				add_u(i64(wx / wt), i64(wy / wt), lim);
				if (!nom_dx && !nom_dy) { nom_dx = i64(wx / wt); nom_dy = i64(wy / wt); }
			}
			if (ei == 0 && (nom_dx || nom_dy)) {
				static constexpr double FAN[10] = {-16.0, -11.0, -7.0, -4.0, -2.0, 2.0, 4.0, 7.0, 11.0, 16.0};
				for (double deg : FAN) { i64 rx, ry; rot_vec(nom_dx, nom_dy, deg, rx, ry); add_u(rx, ry, lim); }
				i64 pnx = 0, pny = 0;
				if (scale_to(-nom_dy, nom_dx, 380, pnx, pny)) {
					add_u(nom_dx + pnx, nom_dy + pny, lim);
					add_u(nom_dx - pnx, nom_dy - pny, lim);
					add_u(nom_dx + pnx * 2, nom_dy + pny * 2, lim);
					add_u(nom_dx - pnx * 2, nom_dy - pny * 2, lim);
				}
			} else if (nom_dx || nom_dy) {
				static constexpr double FAN2[6] = {-11.0, -6.0, -2.5, 2.5, 6.0, 11.0};
				for (double deg : FAN2) { i64 rx, ry; rot_vec(nom_dx, nom_dy, deg, rx, ry); add_u(rx, ry, lim); }
			}
		}

		const i64 hit_r = cf.body_r + cf.dart_r;
		auto eval_aim_dir = [&](i64 ux_d, i64 uy_d) {
			Dart D; D.st = D_OUT; D.x = rel_x; D.y = rel_y; D.vx = ux_d; D.vy = uy_d; D.left = cf.range; D.age = 0;
			double best_k_p[MAXP]; int first_h[MAXP];
			for (int k = 0; k < o.n; ++k) { best_k_p[k] = 0.0; first_h[k] = 99; }
			double br_p[MAXP][NUM_MODES];
			std::memset(br_p, 0, sizeof(br_p));
			bool mate_hit = false;

			for (int f = 0; f < 11 && D.left > 0; ++f) {
				int h = int(cf.throw_pre) + f;
				if (h >= CLOUD_H) break;
				const WaveData& wd = field.wave_at(o.t + h);
				i64 x0, y0, x1, y1;
				bool wh = step_dart_out(cf, wd.live, D, x0, y0, x1, y1);
				if (cf.mode == M_TEAM) {
					for (int k = 0; k < o.n; ++k)
						if (is_mate(gi, k) && o.p[k].alive && o.p[k].vis &&
							seg_near_origin(x0 - o.p[k].x, y0 - o.p[k].y, x1 - o.p[k].x, y1 - o.p[k].y, hit_r + 160)) {
							mate_hit = true; break;
						}
					if (mate_hit) break;
				}
				for (int k = 0; k < o.n; ++k) {
					if (!clouds[k].valid) continue;
					if (clouds[k].invisible) {
						double gconf = 0.90 / (1.0 + double(clouds[k].est_radius) / 3600.0);
						double g_blk = calc_grass_blk(cf, clouds[k], k, h, h);
						for (int r = 0; r < clouds[k].n_grass; ++r) {
							double d = seg_dist_origin(x0 - clouds[k].gr_x[r], y0 - clouds[k].gr_y[r], x1 - clouds[k].gr_x[r], y1 - clouds[k].gr_y[r]);
							if (d <= double(hit_r)) {
								double q = gconf * g_blk * clouds[k].gr_w[r] * (1.0 - 0.15 * d / double(hit_r));
								if (q > br_p[k][r]) { br_p[k][r] = q; if (h < first_h[k]) first_h[k] = h; }
							}
						}
						continue;
					}
					double blk_d = calc_hit_disc(cf, o, clouds[k], k, h, h, rel_x, rel_y, true, false, alive_e);
					for (int m = 0; m < clouds[k].n_br; ++m) {
						const EnemyBranch& B = clouds[k].br[m];
						if (!B.alive[h + 1]) continue;
						double d = seg_dist_origin(x0 - B.x[h], y0 - B.y[h], x1 - B.x[h + 1], y1 - B.y[h + 1]);
						if (d <= double(hit_r)) {
							double q = B.weight * blk_d * (0.85 + 0.15 * (1.0 - d / double(hit_r)));
							if (q > br_p[k][m]) { br_p[k][m] = q; if (h < first_h[k]) first_h[k] = h; }
						}
					}
				}
				if (wh) break;
			}
			if (mate_hit) return;
			double best_p = 0.0, tot_p = 0.0;
			int bk = -1;
			for (int k = 0; k < o.n; ++k) {
				if (!clouds[k].valid) continue;
				double pk = 0.0;
				int nb = clouds[k].invisible ? clouds[k].n_grass : clouds[k].n_br;
				for (int m = 0; m < nb; ++m) pk += br_p[k][m];
				pk = std::min(1.0, pk);
				if (pk > best_p) { best_p = pk; bk = k; }
				best_k_p[k] = pk;
			}
			if (bk < 0 || best_p < 0.08) return;
			tot_p = best_p;
			for (int k = 0; k < o.n; ++k) if (k != bk && clouds[k].valid) tot_p += 0.30 * best_k_p[k];
			int fh = first_h[bk];
			double etax = calc_throw_tax(cf, o, clouds[bk], bk, 0, fh, rel_x, rel_y, best_p, 0, alive_e, true);
			double sc = tot_p * 24.0 - etax - fh * 0.25;
			bool placed = false;
			if (ecnt == 1) {
				for (int s = 0; s < 3; ++s) {
					if (aims_out[s].valid && (aims_out[s].ax * ux_d + aims_out[s].ay * uy_d) > 992000) {
						if (sc > aims_out[s].score) aims_out[s] = {true, ux_d, uy_d, bk, best_p, sc};
						placed = true; break;
					}
				}
			} else {
				for (int s = 0; s < 3; ++s) {
					if (aims_out[s].valid && aims_out[s].tgt_k == bk) {
						if (sc > aims_out[s].score) aims_out[s] = {true, ux_d, uy_d, bk, best_p, sc};
						placed = true; break;
					}
				}
			}
			if (!placed) {
				int slot = -1; double worst = 1e18;
				for (int s = 0; s < 3; ++s) {
					if (!aims_out[s].valid) { slot = s; break; }
					if (aims_out[s].score < worst) { worst = aims_out[s].score; slot = s; }
				}
				if (slot >= 0 && (!aims_out[slot].valid || sc > aims_out[slot].score)) {
					aims_out[slot] = {true, ux_d, uy_d, bk, best_p, sc};
				}
			}
		};
		for (int ci = 0; ci < nc; ++ci) eval_aim_dir(ux_l[ci], uy_l[ci]);
		std::sort(aims_out, aims_out + 3, [](const AimCand& a, const AimCand& b) {
			if (a.valid != b.valid) return a.valid > b.valid;
			return a.score > b.score;
		});
		if (aims_out[0].valid) {
			i64 bax = aims_out[0].ax, bay = aims_out[0].ay;
			static constexpr double FINE[4] = {-3.0, -1.5, 1.5, 3.0};
			for (double deg : FINE) {
				i64 rx, ry, ux, uy;
				rot_vec(bax, bay, deg, rx, ry);
				if (scale_to(rx, ry, 1000, ux, uy)) eval_aim_dir(ux, uy);
			}
			std::sort(aims_out, aims_out + 3, [](const AimCand& a, const AimCand& b) {
				if (a.valid != b.valid) return a.valid > b.valid;
				return a.score > b.score;
			});
			if (ecnt == 1 && aims_out[0].valid) {
				for (int s = 1; s < 3; ++s) {
					if (aims_out[s].valid && (aims_out[s].score < aims_out[0].score - 3.2 || aims_out[s].est_hit < 0.48))
						aims_out[s].valid = false;
				}
			}
		}
	}

	void precompute_val_ctx(const GameInfo& gi, const Obs& o, const EnemyCloud* clouds, int alive_e_in) {
		if (alive_e_in < 2 || !nn_ffa.active) return;
		const Config& cf = gi.cfg;
		const Player& me = o.me();
		const Dart& md = o.my_dart();
		int alive_e = 0, n_arm = 0, n_unarm = 0, n_vis = 0;
		i64 max_opp_k = 0, min_e_cd = 20;
		int opp_grd_any = 0, e_idx[MAXP];
		for (int k = 0; k < o.n; ++k) {
			if (!clouds[k].valid) continue;
			e_idx[alive_e++] = k;
			if (clouds[k].ready_t <= 2) ++n_arm; else ++n_unarm;
			if (!clouds[k].invisible) ++n_vis;
			if (o.p[k].kills > max_opp_k) max_opp_k = o.p[k].kills;
			if (clouds[k].est_dart.st == D_GROUND || clouds[k].est_dart.st == D_RISE) opp_grd_any = 1;
			if (clouds[k].est_cd < min_e_cd) min_e_cd = clouds[k].est_cd;
		}
		i64 e_pair_min = 8000;
		for (int a = 0; a < alive_e; ++a)
			for (int b = a + 1; b < alive_e; ++b) {
				i64 dd = dist_mm(clouds[e_idx[a]].est_x, clouds[e_idx[a]].est_y, clouds[e_idx[b]].est_x, clouds[e_idx[b]].est_y);
				if (dd < e_pair_min) e_pair_min = dd;
			}
		float f_ctx[nnue_val::N_CTX];
		f_ctx[0]  = nop::clampf(float(o.t) / 400.0f, 0.0f, 1.5f);
		f_ctx[1]  = nop::clampf(float(cf.col_start - o.t) / 240.0f, -0.5f, 1.0f);
		f_ctx[2]  = nop::clampf(float(me.expose) / 20.0f, 0.0f, 1.0f);
		f_ctx[3]  = float(n_vis) / 3.0f;
		f_ctx[4]  = float(alive_e) / 3.0f;
		f_ctx[5]  = float(n_arm) / 3.0f;
		f_ctx[6]  = float(n_unarm) / 3.0f;
		f_ctx[7]  = nop::clampf(float(me.kills) / 3.0f, 0.0f, 1.0f);
		f_ctx[8]  = nop::clampf(float(me.kills - max_opp_k) / 3.0f, -1.0f, 1.0f);
		f_ctx[9]  = (md.st == D_OUT || md.st == D_BACK || md.st == D_CALL) ? 1.0f : 0.0f;
		f_ctx[10] = (md.st == D_GROUND || md.st == D_RISE) ? 1.0f : 0.0f;
		f_ctx[11] = float(opp_grd_any);
		f_ctx[12] = nop::clampf(float(min_e_cd) / 20.0f, 0.0f, 1.0f);
		f_ctx[13] = nop::clampf(float(e_pair_min) / 8000.0f, 0.0f, 1.0f);
		nn_ffa.set_ctx(f_ctx);
	}

	double eval_val_leaf(const GameInfo& gi, const Obs& o, const EnemyCloud* clouds,
						 i64 x, i64 y, i64 md_st, i64 md_x, i64 md_y, i64 my_cd, i64 my_exp, int step_h) const {
		if (!nn_ffa.active) return 0.0;
		const Config& cf = gi.cfg;
		const Map& M = gi.M();
		const i64 t_eval = o.t + step_h;
		const WaveData& wd = field.wave_at(t_eval);
		const int cidx = field.cell_of(x, y);
		const int cw = wd.core_walk[cidx], cd = wd.core_dash[cidx];
		const i64 fstep = point_fall_step(cf, M, x, y);
		const float evac_urg = (fstep < INF_L / 2) ? nop::clampf(float(70 - (fstep - t_eval)) / 70.0f, 0.0f, 1.0f) : 0.0f;
		const int my_pdist = wd.pit_dist[cidx];
		i64 d_near1 = 8000, d_near2 = 8000, d_near_arm = 8000, d_near_unarm = 8000;
		i64 near1_ex = 0, near1_ey = 0, near_arm_ex = 0, near_arm_ey = 0;
		bool has_near1 = false, has_near_arm = false;
		int los_arm = 0, los_unarm = 0;
		double lux[MAXP], luy[MAXP];
		float guard_ed = 0.0f, ret_corr = 0.0f;
		int sh = imin(HORIZON, imax(0, step_h));

		for (int k = 0; k < o.n; ++k) {
			if (!clouds[k].valid) continue;
			i64 ex = clouds[k].invisible ? clouds[k].est_x : clouds[k].cx[sh];
			i64 ey = clouds[k].invisible ? clouds[k].est_y : clouds[k].cy[sh];
			int rt = imax(0, clouds[k].ready_t - sh);
			i64 dk = dist_mm(x, y, ex, ey);
			if (dk < d_near1) { d_near2 = d_near1; d_near1 = dk; near1_ex = ex; near1_ey = ey; has_near1 = true; }
			else if (dk < d_near2) { d_near2 = dk; }
			if (rt <= 2) {
				if (dk < d_near_arm) { d_near_arm = dk; near_arm_ex = ex; near_arm_ey = ey; has_near_arm = true; }
			} else {
				if (dk < d_near_unarm) d_near_unarm = dk;
			}
			bool clr = !wall_between(wd.live, x, y, ex, ey);
			if (rt <= 2 && clr && dk < 6500) {
				double len = std::hypot(double(ex - x), double(ey - y));
				if (len > 1.0) { lux[los_arm] = double(ex - x) / len; luy[los_arm] = double(ey - y) / len; ++los_arm; }
			} else if (rt >= 3 && clr && dk < 4500) {
				++los_unarm;
			}
			const Dart& ed = clouds[k].est_dart;
			if (rt >= 3 && (ed.st == D_GROUND || ed.st == D_RISE)) {
				i64 de_ed = dist_mm(ex, ey, ed.x, ed.y), dm_ed = dist_mm(x, y, ed.x, ed.y);
				float g = nop::clampf(float(de_ed - dm_ed) / 4000.0f, -1.0f, 1.0f);
				if (g > guard_ed) guard_ed = g;
			}
			if (!clouds[k].invisible && (ed.st == D_BACK || ed.st == D_CALL || (ed.st == D_OUT && ed.left <= 2000))) {
				i64 vx = ex - ed.x, vy = ey - ed.y, v2 = vx * vx + vy * vy;
				if (v2 > 400000) {
					i64 wx = x - ed.x, wy = y - ed.y, proj = wx * vx + wy * vy;
					if (proj > 0 && proj < v2) {
						double tp = double(proj) / double(v2);
						double cdist = std::hypot(double(x) - (ed.x + tp * vx), double(y) - (ed.y + tp * vy));
						if (cdist < 1400.0) { float rc = float((1400.0 - cdist) / 1400.0); if (rc > ret_corr) ret_corr = rc; }
					}
				}
			}
		}
		float wall_cov = 0.0f;
		if (has_near_arm && d_near_arm < 6500) wall_cov = wall_between(wd.live, x, y, near_arm_ex, near_arm_ey) ? 1.0f : -1.0f;
		float pincer = 0.0f;
		for (int i = 0; i < los_arm; ++i)
			for (int j = i + 1; j < los_arm; ++j) {
				float nd = float(-(lux[i] * lux[j] + luy[i] * luy[j]));
				if (nd > pincer) pincer = nd;
			}
		float inland_adv = 0.0f, pit_adv = 0.0f;
		if (has_near1) {
			int ec = field.cell_of(near1_ex, near1_ey);
			inland_adv = nop::clampf(float(imin(25, wd.core_walk[ec]) - imin(25, cw)) / 12.0f, -1.0f, 1.0f);
			if (d_near1 < 4200) pit_adv = nop::clampf(float(imin(8, my_pdist) - imin(8, int(wd.pit_dist[ec]))) / 6.0f, -1.0f, 1.0f);
		}
		float f_pos[nnue_val::N_POS];
		f_pos[0]  = (md_st == D_HAND) ? 1.0f : 0.0f;
		f_pos[1]  = nop::clampf(float(my_cd) / 20.0f, 0.0f, 1.0f);
		f_pos[2]  = (cw >= INF_I / 2) ? 1.0f : nop::clampf(float(cw) / 25.0f, 0.0f, 1.0f);
		f_pos[3]  = (cd >= INF_I / 2) ? 1.0f : nop::clampf(float(cd) / 25.0f, 0.0f, 1.0f);
		f_pos[4]  = (cw >= INF_I / 2 && cd < INF_I / 2) ? 1.0f : 0.0f;
		f_pos[5]  = evac_urg;
		f_pos[6]  = nop::clampf(float(my_pdist) / 8.0f, 0.0f, 1.0f);
		f_pos[7]  = nop::clampf(float(wd.room[cidx]) / 16.0f, 0.0f, 1.0f);
		f_pos[8]  = (wd.live.at(cidx % field.W, cidx / field.W) == C_GRASS && my_exp == 0 && !dart_flying(md_st) && md_st != D_RISE && d_near1 > cf.see_r + 150) ? 1.0f : 0.0f;
		f_pos[9]  = (md_st == D_HAND) ? 0.0f : nop::clampf(float(dist_mm(x, y, md_x, md_y)) / 8000.0f, 0.0f, 1.0f);
		f_pos[10] = nop::clampf(float(d_near1) / 8000.0f, 0.0f, 1.0f);
		f_pos[11] = nop::clampf(float(d_near2) / 8000.0f, 0.0f, 1.0f);
		f_pos[12] = nop::clampf(float(d_near_arm) / 8000.0f, 0.0f, 1.0f);
		f_pos[13] = nop::clampf(float(d_near_unarm) / 8000.0f, 0.0f, 1.0f);
		f_pos[14] = float(los_arm) / 3.0f;
		f_pos[15] = nop::clampf(float(los_unarm) / 2.0f, 0.0f, 1.0f);
		f_pos[16] = wall_cov;
		f_pos[17] = nop::clampf(pincer, 0.0f, 1.0f);
		f_pos[18] = inland_adv;
		f_pos[19] = pit_adv;
		f_pos[20] = guard_ed;
		f_pos[21] = ret_corr;
		return double(nn_ffa.eval_pos(f_pos));
	}

	void precompute_duel_ctx(const GameInfo& gi, const Obs& o, const EnemyCloud* clouds, int opp) {
		if (!nn_duel.active || opp < 0 || !clouds[opp].valid) return;
		const Config& cf = gi.cfg;
		const Player& me = o.me();
		const EnemyCloud& ec = clouds[opp];
		const Dart& ed = ec.est_dart;
		const WaveData& wd = field.cur();
		const int ec_cell = field.cell_of(ec.est_x, ec.est_y);
		const int en_cw = wd.core_walk[ec_cell];
		const int en_lock = is_true_lock(ec.est_st) ? int(imax(i64(0), ec.est_timer)) : 0;
		float f_ctx[nnue_val::N_CTX];
		f_ctx[0]  = nop::clampf(float(o.t) / 400.0f, 0.0f, 1.5f);
		f_ctx[1]  = nop::clampf(float(cf.col_start - o.t) / 240.0f, -0.5f, 1.0f);
		f_ctx[2]  = nop::clampf(float(me.expose) / 20.0f, 0.0f, 1.0f);
		f_ctx[3]  = ec.invisible ? 1.0f : 0.0f;
		f_ctx[4]  = nop::clampf(float(ec.ready_t) / 12.0f, 0.0f, 1.0f);
		f_ctx[5]  = nop::clampf(float(ec.est_cd) / 20.0f, 0.0f, 1.0f);
		f_ctx[6]  = (ed.st == D_HAND) ? 1.0f : 0.0f;
		f_ctx[7]  = dart_flying(ed.st) ? 1.0f : 0.0f;
		f_ctx[8]  = (ed.st == D_GROUND || ed.st == D_RISE) ? 1.0f : 0.0f;
		f_ctx[9]  = nop::clampf(float(en_lock) / 8.0f, 0.0f, 1.0f);
		f_ctx[10] = (en_cw >= INF_I / 2) ? 1.0f : nop::clampf(float(en_cw) / 25.0f, 0.0f, 1.0f);
		f_ctx[11] = nop::clampf(float(wd.pit_dist[ec_cell]) / 8.0f, 0.0f, 1.0f);
		f_ctx[12] = nop::clampf(float(wd.room[ec_cell]) / 16.0f, 0.0f, 1.0f);
		f_ctx[13] = (ed.st == D_HAND) ? 0.0f : nop::clampf(float(dist_mm(ec.est_x, ec.est_y, ed.x, ed.y)) / 8000.0f, 0.0f, 1.0f);
		nn_duel.set_ctx(f_ctx);
	}

	double eval_duel_leaf(const GameInfo& gi, const Obs& o, const EnemyCloud* clouds, int opp,
						  i64 x, i64 y, i64 md_st, i64 md_x, i64 md_y, i64 my_cd, i64 my_exp, int step_h) const {
		if (!nn_duel.active || opp < 0 || !clouds[opp].valid) return 0.0;
		const Config& cf = gi.cfg;
		const Map& M = gi.M();
		const EnemyCloud& ec = clouds[opp];
		const Dart& ed = ec.est_dart;
		const i64 t_eval = o.t + step_h;
		const WaveData& wd = field.wave_at(t_eval);
		const int cidx = field.cell_of(x, y);
		const int sh = imin(HORIZON, imax(0, step_h));
		const i64 ex = ec.invisible ? ec.est_x : ec.br[0].x[sh];
		const i64 ey = ec.invisible ? ec.est_y : ec.br[0].y[sh];
		const i64 en_cd_h = imax(i64(0), ec.est_cd - sh);
		const int ec_cell = field.cell_of(ex, ey);
		const int en_cw = wd.core_walk[ec_cell], en_pd = wd.pit_dist[ec_cell];
		const int cw = wd.core_walk[cidx], cd = wd.core_dash[cidx], my_pd = wd.pit_dist[cidx];
		const i64 fstep = point_fall_step(cf, M, x, y);
		const float evac_urg = (fstep < INF_L / 2) ? nop::clampf(float(70 - (fstep - t_eval)) / 70.0f, 0.0f, 1.0f) : 0.0f;
		const i64 d_en = dist_mm(x, y, ex, ey);
		const bool clr = !wall_between(wd.live, x, y, ex, ey);
		const bool true_hid = (wd.live.at(cidx % field.W, cidx / field.W) == C_GRASS && my_exp == 0 && !dart_flying(md_st) && md_st != D_RISE && d_en > cf.see_r + 150);

		float guard_ed = 0.0f;
		if (ed.st == D_GROUND || ed.st == D_RISE)
			guard_ed = nop::clampf(float(dist_mm(ex, ey, ed.x, ed.y) - dist_mm(x, y, ed.x, ed.y)) / 4000.0f, -1.0f, 1.0f);
		float camp_md = 0.0f;
		if (md_st == D_GROUND || md_st == D_RISE)
			camp_md = nop::clampf(float(dist_mm(ex, ey, md_x, md_y) - dist_mm(x, y, md_x, md_y)) / 4000.0f, -1.0f, 1.0f);
		float kick_pit = 0.0f;
		if (my_pd <= 6 && d_en < 4500 && clr) {
			i64 kvx, kvy, kex, key;
			if (scale_to(x - ex, y - ey, cf.kick_v, kvx, kvy) && field.kick_lands_in_pit(cf, t_eval, x, y, kvx, kvy, kex, key))
				kick_pit = float(4500 - d_en) / 4500.0f;
		}
		float ret_corr = 0.0f;
		if (!ec.invisible && (ed.st == D_BACK || ed.st == D_CALL || (ed.st == D_OUT && ed.left <= 2000))) {
			i64 vx = ex - ed.x, vy = ey - ed.y, v2 = vx * vx + vy * vy;
			if (v2 > 400000) {
				i64 wx = x - ed.x, wy = y - ed.y, proj = wx * vx + wy * vy;
				if (proj > 0 && proj < v2) {
					double tp = double(proj) / double(v2);
					double cdist = std::hypot(double(x) - (ed.x + tp * vx), double(y) - (ed.y + tp * vy));
					if (cdist < 1400.0) ret_corr = float((1400.0 - cdist) / 1400.0);
				}
			}
		}

		float f_pos[nnue_val::N_POS];
		f_pos[0]  = (md_st == D_HAND) ? 1.0f : 0.0f;
		f_pos[1]  = dart_flying(md_st) ? 1.0f : 0.0f;
		f_pos[2]  = (md_st == D_GROUND || md_st == D_RISE) ? 1.0f : 0.0f;
		f_pos[3]  = nop::clampf(float(my_cd) / 20.0f, 0.0f, 1.0f);
		f_pos[4]  = nop::clampf(float(en_cd_h - my_cd) / 20.0f, -1.0f, 1.0f);
		f_pos[5]  = (cw >= INF_I / 2) ? 1.0f : nop::clampf(float(cw) / 25.0f, 0.0f, 1.0f);
		f_pos[6]  = (cd >= INF_I / 2) ? 1.0f : nop::clampf(float(cd) / 25.0f, 0.0f, 1.0f);
		f_pos[7]  = (cw >= INF_I / 2 && cd < INF_I / 2) ? 1.0f : 0.0f;
		f_pos[8]  = evac_urg;
		f_pos[9]  = nop::clampf(float(my_pd) / 8.0f, 0.0f, 1.0f);
		f_pos[10] = nop::clampf(float(wd.room[cidx]) / 16.0f, 0.0f, 1.0f);
		f_pos[11] = true_hid ? 1.0f : 0.0f;
		f_pos[12] = (md_st == D_HAND) ? 0.0f : nop::clampf(float(dist_mm(x, y, md_x, md_y)) / 8000.0f, 0.0f, 1.0f);
		f_pos[13] = nop::clampf(float(d_en) / 8000.0f, 0.0f, 1.0f);
		f_pos[14] = nop::clampf(float(4000 - d_en) / 4000.0f, -1.0f, 1.0f);
		f_pos[15] = clr ? -1.0f : 1.0f;
		f_pos[16] = nop::clampf(float(imin(25, en_cw) - imin(25, cw)) / 12.0f, -1.0f, 1.0f);
		f_pos[17] = nop::clampf(float(imin(8, my_pd) - imin(8, en_pd)) / 6.0f, -1.0f, 1.0f);
		f_pos[18] = guard_ed;
		f_pos[19] = camp_md;
		f_pos[20] = kick_pit;
		f_pos[21] = ret_corr;
		return double(nn_duel.eval_pos(f_pos));
	}

	double eval_state(const GameInfo& gi, const Obs& o, const EnemyCloud* clouds,
					 i64 x, i64 y, i64 t_eval, i64 md_st, i64 md_x, i64 md_y,
					 int target_k, int alive_e) const {
		const Config& cf = gi.cfg;
		const Map& M = gi.M();
		const WaveData& wd = field.wave_at(t_eval);
		const int cidx = field.cell_of(x, y);
		double s = 0.0;

		i64 fstep = point_fall_step(cf, M, x, y);
		if (fstep < INF_L / 2) {
			i64 rem = fstep - o.t;
			if (rem <= 22) s -= 32.0;
			else if (rem <= 52) s -= 9.5 * double(52 - rem) / 30.0;
			else if (rem <= 95) s -= 1.8 * double(95 - rem) / 43.0;
		}
		i64 evac_dl = wd.evac_t[cidx];
		if (evac_dl >= 0 && evac_dl < INF_L / 2) {
			i64 slack = evac_dl - o.t;
			if (slack <= 14) s -= 28.0;
			else if (slack <= 36) s -= 8.0 * double(36 - slack) / 22.0;
		}
		int cw = wd.core_walk[cidx], cd = wd.core_dash[cidx];
		bool late = (o.t >= cf.col_start - 65);
		bool early_4p = (alive_e >= 3 && o.t < cf.col_start - 80);
		if (cw >= INF_I / 2) {
			if (cd < INF_I / 2) {
				s -= double(cd) * (late ? 0.55 : (early_4p ? 0.06 : 0.14));
				if (late || (evac_dl >= 0 && evac_dl <= o.t + 40)) s -= 6.5;
			} else {
				s -= (late || fstep <= o.t + 80) ? 20.0 : 2.5;
			}
		} else {
			double cww = late ? 0.42 : (early_4p ? 0.03 : ((alive_e == 1 && field.perm_ratio < 0.38 && fstep < INF_L / 2) ? 0.28 : (alive_e == 1 && field.perm_ratio < 0.28 ? 0.16 : 0.08)));
			double cw_v = field.sample_bl(wd, wd.core_walk, x, y, double(INF_I / 2 - 1), -1.0);
			s -= cw_v * cww;
		}

		int pdist = wd.pit_dist[cidx];
		if (pdist <= 1) s -= 1.65;
		else if (pdist == 2) s -= 0.45;
		double rm_v = std::min(16.0, field.sample_bl(wd, wd.room, x, y, 100.0, -1.0));
		s += rm_v * 0.06;
		if (field.strat_field[cidx] > -5000.0) {
			double sv = field.sample_bl(wd, field.strat_field, x, y, 1e5, -4999.0);
			s += sv * 0.35;
		}

		if (md_st == D_GROUND) {
			double rmult = 1.0;
			for (int k = 0; k < o.n; ++k) {
				if (!clouds[k].valid || clouds[k].invisible || clouds[k].ready_t > 2) continue;
				i64 d_ed = dist_mm(clouds[k].est_x, clouds[k].est_y, md_x, md_y);
				i64 camp_hi = (clouds[k].est_cd <= 1) ? 4300 : 3900;
				if (d_ed < 2900) rmult = std::min(rmult, 0.16);
				else if (d_ed < camp_hi && !wall_between(wd.live, clouds[k].est_x, clouds[k].est_y, md_x, md_y))
					rmult = std::min(rmult, clouds[k].est_cd <= 1 ? 0.36 : 0.48);
			}
			int gd = field.bfs_dart[cidx];
			if (gd < INF_I / 2) s -= double(gd) * 0.45 * rmult;
			s -= double(dist_mm(x, y, md_x, md_y)) / 1000.0 * 0.55 * rmult;
		} else if (o.my_dart().st == D_GROUND || o.my_dart().st == D_RISE) {
			if (md_st == D_HAND) s += 3.80;
			else if (md_st == D_CALL) s += 2.80;
		} else if (md_st == D_HAND) {
			s += (alive_e >= 2 ? P_HOLD_FFA : 0.90);
		}

		i64 near1_d = INF_L, near2_d = INF_L, near1_arm_d = INF_L;
		int los_arm = 0, other_arm_58 = 0;
		double lux[MAXP], luy[MAXP];
		int sh_e = imin(4, imax(0, int(t_eval - o.t)));
		for (int k = 0; k < o.n; ++k) {
			if (!clouds[k].valid) continue;
			i64 ex = clouds[k].invisible ? clouds[k].est_x : (alive_e >= 2 ? clouds[k].cx[sh_e] : clouds[k].br[0].x[sh_e]);
			i64 ey = clouds[k].invisible ? clouds[k].est_y : (alive_e >= 2 ? clouds[k].cy[sh_e] : clouds[k].br[0].y[sh_e]);
			i64 d = dist_mm(x, y, ex, ey);
			if (d < near1_d) { near2_d = near1_d; near1_d = d; }
			else if (d < near2_d) near2_d = d;

			bool e_arm = (clouds[k].ready_t <= (alive_e >= 2 ? 3 : 2));
			double rearm_w = e_arm ? 1.0 : ((md_st != D_HAND && clouds[k].ready_t <= 5) ? (clouds[k].ready_t <= 4 ? 0.65 : 0.35) : 0.0);
			if (e_arm && d < near1_arm_d) near1_arm_d = d;
			if (!clouds[k].invisible) {
				bool clr = !wall_between(wd.live, x, y, ex, ey);
				i64 watch_rad = early_4p ? 6700 : 5900;
				if (k != target_k && e_arm && d < watch_rad && clr) ++other_arm_58;
				i64 los_rad = early_4p ? 6900 : 6400;
				if (rearm_w > 0.0 && clr && d < los_rad) {
					bool hid_from_k = (alive_e >= 2 && wd.live.at(cidx % field.W, cidx / field.W) == C_GRASS &&
									   o.me().expose == 0 && !dart_flying(md_st) && md_st != D_RISE && d > cf.see_r + 240);
					if (e_arm && !hid_from_k) {
						double len = std::max(1.0, std::hypot(double(ex - x), double(ey - y)));
						lux[los_arm] = double(ex - x) / len; luy[los_arm] = double(ey - y) / len; ++los_arm;
					}
					double vis_s = hid_from_k ? 0.25 : 1.0;
					if (md_st != D_HAND) {
						double um = (md_st == D_GROUND || md_st == D_RISE) ? 1.0
								 : ((md_st == D_CALL && dist_mm(x, y, md_x, md_y) < 1800) ? 0.40 : (alive_e == 1 ? P_UM_1V1 : P_UM_FFA));
						if (d < 5600) s -= double(5600 - d) / 1000.0 * 1.30 * um * rearm_w * vis_s;
						if (d < 3600) s -= double(3600 - d) / 1000.0 * 1.70 * um * rearm_w * vis_s;
					} else if (e_arm) {
						bool tight_col = (alive_e >= 2)
										? (o.t >= cf.col_start - 25)
										: ((o.t >= cf.col_start + 35) || (o.t >= cf.col_start - 15 && (wd.room[cidx] <= 8 || pdist <= 2)));
						bool mr_foe = is_melee_rusher(k, o.t, alive_e);
						bool sniper_foe = (alive_e == 1 && !tight_col && !mr_foe &&
											((clouds[k].nop_valid && clouds[k].nop_p_throw >= 0.30) ||
											(opp_throw_cnt[k] >= 2 && opp_throw_cnt[k] * 58 >= int(o.t))));
						i64 safe_d = (alive_e >= 2) ? (tight_col ? 4000 : (early_4p ? 6050 : 5450))
									: (mr_foe ? (clouds[k].est_cd <= 3 ? 4650 : 3100)
											 : (tight_col ? (wd.room[cidx] >= 9 ? 3350 : 2750)
														 : (sniper_foe ? (P_SAFE_D_1V1 + 330) : P_SAFE_D_1V1)));
						double sw = (alive_e >= 2) ? (tight_col ? (P_SAFE_W_FFA * 0.61) : (early_4p ? (P_SAFE_W_FFA * 1.18) : P_SAFE_W_FFA))
								 : (mr_foe ? (clouds[k].est_cd <= 3 ? 1.35 : 0.60)
											: (tight_col ? 0.52 : (sniper_foe ? (P_SAFE_W_1V1 + 0.22) : P_SAFE_W_1V1)));
						if (pdist <= 2) sw *= (alive_e == 1 ? 0.35 : 0.45);
						if (d < safe_d) s -= double(safe_d - d) / 1000.0 * sw * vis_s;
					}
				} else if ((md_st == D_GROUND || md_st == D_RISE) && e_arm && !clr && d < 4200) {
					s -= double(4200 - d) / 1000.0 * 0.60;
				}
				if (d < 5100 && clr && pdist <= 6) {
					i64 kvx, kvy, kex, key;
					if (scale_to(x - ex, y - ey, cf.kick_v, kvx, kvy) &&
						field.kick_lands_in_pit(cf, t_eval, x, y, kvx, kvy, kex, key)) {
						double kpen = (late ? 4.2 : 1.8) * double(5100 - d) / 5100.0;
						if (clouds[k].ready_t >= 2) kpen *= 1.25;
						if (d < 2450) kpen *= 2.3;
						s -= kpen;
					}
				}
				i64 kick_guard_r = (cf.mode == M_DUEL) ? 2750 : 2450;
				if (md_st != D_HAND && d < kick_guard_r && clr && (pdist <= 6 || (alive_e == 1 && clouds[k].ready_t <= 10))) {
					s -= double(kick_guard_r - d) / 1000.0 * (pdist <= 6 ? 3.8 : (cf.mode == M_DUEL ? 2.15 : 1.65));
				}
				if (alive_e == 1 && md_st == D_HAND && (clouds[k].est_dart.st == D_GROUND || clouds[k].est_dart.st == D_RISE)) {
					i64 dx_e = clouds[k].est_dart.x, dy_e = clouds[k].est_dart.y;
					i64 d_e_ed = dist_mm(ex, ey, dx_e, dy_e);
					i64 ed = dist_mm(x, y, dx_e, dy_e);
					int ec = field.cell_of(dx_e, dy_e);
					if (wd.core_walk[ec] < INF_I / 2 && point_fall_step(cf, M, dx_e, dy_e) > o.t + 55) {
						if (clouds[k].est_dart.st == D_RISE && ed < 4200) {
							s += std::max(0.0, 3.6 - std::abs(double(ed - 900)) / 1000.0 * 0.9);
						} else if (d_e_ed >= 2200 && ed < d_e_ed + 1400 && ed < 5200) {
							double gw = (d_e_ed >= 3400) ? 2.6 : 1.6;
							s += std::max(0.0, gw - std::abs(double(ed - 1000)) / 1000.0 * (gw / 4.2));
						}
					}
				}
			} else if (md_st != D_HAND || ((alive_e >= 2 || (alive_e == 1)) && clouds[k].ready_t <= 2)) {
				bool dg = (alive_e == 1);
				int inv_g = dg ? opp_invis_steps[k] : 0;
				double g_dec = (dg && inv_g > 28) ? std::max(0.25, 1.0 - double(inv_g - 28) / 40.0) : 1.0;
				i64 g_rad = ((alive_e >= 2 || dg) && clouds[k].ready_t <= 2) ? 4100 : 2900;
				double g_w = (md_st != D_HAND) ? (alive_e >= 2 ? 1.50 : (dg ? 0.75 : 0.55)) : (alive_e >= 2 ? 1.15 : (1.15 * g_dec));
				for (int r = 0; r < clouds[k].n_grass; ++r) {
					i64 dr = dist_mm(x, y, clouds[k].gr_x[r], clouds[k].gr_y[r]);
					if (dr < g_rad && !wall_between(wd.live, x, y, clouds[k].gr_x[r], clouds[k].gr_y[r]))
						s -= double(g_rad - dr) / 1000.0 * g_w * clouds[k].gr_w[r];
				}
			}
		}

		if (alive_e >= 2) {
			i64 n2_thr = early_4p ? 6900 : ((alive_e >= 3 && !late) ? 6400 : 5900);
			if (near2_d < n2_thr) s -= double(n2_thr - near2_d) / 1000.0 * (early_4p ? (P_NEAR2_FFA * 1.22) : (alive_e >= 3 ? P_NEAR2_FFA : (P_NEAR2_FFA * 0.86)));
			if (los_arm >= 2) {
				s -= double(los_arm - 1) * (early_4p ? (P_LOS_FFA * 1.25) : (alive_e >= 3 ? P_LOS_FFA : (P_LOS_FFA * 0.90)));
				for (int i = 0; i < los_arm; ++i)
					for (int j = i + 1; j < los_arm; ++j) {
						double nd = -(lux[i] * lux[j] + luy[i] * luy[j]);
						if (nd > 0.22) s -= (nd - 0.22) * 3.4;
					}
			}
		}

		if (target_k >= 0 && clouds[target_k].valid && md_st == D_HAND) {
			const EnemyCloud& tc = clouds[target_k];
			int stall = (alive_e == 1) ? int(imax(i64(0), o.t - last_combat_t)) : 0;
			double stall_u = (stall >= 35) ? std::min(1.0, double(stall - 35) / 65.0) : 0.0;
			int inv_s = tc.invisible ? opp_invis_steps[target_k] : 0;
			double sweep_u = (alive_e == 1 && tc.invisible)
							? std::max(stall_u, (inv_s >= 26) ? std::min(1.0, double(inv_s - 26) / 36.0) : 0.0)
							: 0.0;
			i64 tex = tc.invisible ? ((sweep_u > 0.05 && tc.n_grass > 2) ? tc.gr_x[2] : tc.est_x) : (alive_e >= 2 ? tc.cx[sh_e] : tc.br[0].x[sh_e]);
			i64 tey = tc.invisible ? ((sweep_u > 0.05 && tc.n_grass > 2) ? tc.gr_y[2] : tc.est_y) : (alive_e >= 2 ? tc.cy[sh_e] : tc.br[0].y[sh_e]);
			i64 d = dist_mm(x, y, tex, tey);
			double press = tc.disarm_pressure;
			if (alive_e >= 2 && other_arm_58 >= 1) press *= (other_arm_58 >= 2 ? 0.18 : 0.35);
			bool tight_col = (alive_e >= 2)
							? (o.t >= cf.col_start - 25)
							: ((o.t >= cf.col_start + 35) || (o.t >= cf.col_start - 15 && (wd.room[cidx] <= 8 || pdist <= 2)));
			bool mr_tgt = is_melee_rusher(target_k, o.t, alive_e);
			double ideal_m = (tc.ready_t <= 2)
							? ((alive_e == 1) ? (mr_tgt ? (tc.est_cd <= 3 ? 4.7 : 3.3) : (tight_col ? 3.4 : 4.2))
											 : (tight_col ? 4.3 : (early_4p ? 6.2 : (alive_e >= 3 ? 5.7 : 5.3))))
							: ((alive_e >= 3 && other_arm_58 >= 1) ? 4.0 : (2.6 - 1.2 * press));
			if (tc.invisible && tc.ready_t <= 2) {
				double base_gi = 4.2 + std::min(1.5, double(tc.est_radius) / 1000.0);
				ideal_m = (alive_e == 1 && sweep_u > 0.0) ? (base_gi * (1.0 - sweep_u) + 2.18 * sweep_u) : base_gi;
			}
			double dm = double(d) / 1000.0;
			bool wall_sep = (alive_e == 1 && wall_between(wd.live, x, y, tex, tey) && field.bfs_target[cidx] < INF_I / 2);
			if (wall_sep) dm = std::max(dm, double(field.bfs_target[cidx]) * 0.50);
			if (dm > ideal_m) {
				double pull = (tc.ready_t >= 3 && (alive_e == 1 || other_arm_58 == 0))
							? (0.75 + 0.55 * press)
							: (alive_e == 1 ? ((wall_sep && o.t < cf.col_start + 20) ? (0.28 + 0.78 * stall_u) : (0.42 + 0.55 * stall_u)) : (early_4p ? 0.16 : 0.32));
				if (alive_e == 1 && tc.invisible && sweep_u > 0.10) pull = std::max(pull, 0.45 + 1.15 * sweep_u);
				s -= (dm - ideal_m) * pull;
			}
			if (alive_e == 1 && tc.invisible && sweep_u > 0.15 && d < cf.see_r - 160 && !wall_sep) {
				s += 1.35 * sweep_u;
			}
		}

		if (wd.live.at(cidx % field.W, cidx / field.W) == C_GRASS && fstep > o.t + 45) {
			if (alive_e >= 2) {
				if (near1_d > cf.see_r + 240) {
					double gb = (o.me().expose == 0) ? (md_st != D_HAND ? 4.20 : 3.25) : (o.me().expose <= 8 ? 1.45 : 0.75);
					s += gb;
				} else {
					s += 0.50;
				}
			} else {
				s += (md_st != D_HAND && near1_d > cf.see_r + 200) ? 1.05 : 0.25;
			}
		}
		return s;
	}

	double lock_exposure(const GameInfo& gi, const Obs& o, const EnemyCloud* clouds,
						 i64 lx, i64 ly, int at_h, int lock_dur, int excl_k = -1) const {
		const Config& cf = gi.cfg;
		double risk = 0.0;
		int lock_end = imin(HORIZON, at_h + lock_dur);
		const WaveData& wd = field.wave_at(o.t + at_h);
		const int my_pdist = wd.pit_dist[field.cell_of(lx, ly)];
		for (int k = 0; k < o.n; ++k) {
			if (!clouds[k].valid || clouds[k].invisible || k == excl_k) continue;
			const EnemyBranch& B0 = clouds[k].br[0];
			double occ = clouds[k].occupied ? 0.50 : 1.0;

			if (my_pdist <= 7) {
				int ke = imin(CLOUD_H, imax(0, at_h));
				i64 kex0 = B0.x[ke], key0 = B0.y[ke];
				i64 dk = dist_mm(lx, ly, kex0, key0);
				if (dk <= 4400 && !B0.locked[ke] && !wall_between(wd.live, lx, ly, kex0, key0)) {
					i64 kvx, kvy, rx_k, ry_k;
					if (scale_to(lx - kex0, ly - key0, cf.kick_v, kvx, kvy) &&
						field.kick_lands_in_pit(cf, o.t + at_h, lx, ly, kvx, kvy, rx_k, ry_k)) {
						double unarm_m = (clouds[k].ready_t >= 2) ? 1.25 : 0.70;
						if (dk <= cf.kick_reach + i64(lock_dur) * cf.run_v + 250) {
							risk += 28.0 * unarm_m * occ;
						} else if (clouds[k].est_cd <= 2 && dk <= 4300) {
							risk += 18.0 * unarm_m * occ;
						}
					}
				}
			}

			int ef = -1;
			for (int t = imax(0, at_h - 2); t <= imin(HORIZON, lock_end - 2); ++t) {
				if (clouds[k].ready_t <= t && !B0.locked[t]) { ef = t; break; }
			}
			if (ef < 0) continue;
			i64 ex = (cf.mode == M_FFA) ? clouds[k].cx[ef] : B0.x[ef];
			i64 ey = (cf.mode == M_FFA) ? clouds[k].cy[ef] : B0.y[ef];
			i64 d = dist_mm(lx, ly, ex, ey);
			if (d > cf.range + 400) continue;
			if (wall_between(wd.live, lx, ly, ex, ey)) continue;
			int arrive_t = ef + int(cf.throw_pre) + int(imax(i64(1), d / 780));
			if (arrive_t <= lock_end + 1) {
				double sev = (d < 3400) ? 28.0 : ((d < 5000) ? 17.0 : 9.5);
				risk += sev * occ;
			} else if (arrive_t <= lock_end + 3) {
				double sev = (d < 3600) ? 10.5 : 5.5;
				risk += sev * occ;
			}
			if (d <= cf.slash_reach + i64(lock_dur) * cf.run_v + 300) {
				risk += (d <= 2600 ? 26.0 : 12.0) * occ;
			}
		}
		return risk;
	}

	double eval_plan(const GameInfo& gi, const Obs& o, const EnemyCloud* clouds,
					 const ThreatField& tf, const Plan& pl, int target_k, int alive_e) const {
		const Config& cf = gi.cfg;
		const Map& M = gi.M();
		const i64 hit_r = cf.body_r + cf.dart_r;
		const i64 clash_r = cf.dart_r * 2;

		Player me = o.me();
		Dart md = o.my_dart();
		if (!me.alive) return -1e9;

		if (pl.act0.act == A_DASH && pl.dash_melee_h >= 1) {
			Player dp = me;
			scale_to(pl.act0.ax, pl.act0.ay, UNIT, dp.ax, dp.ay);
			dp.st = S_DASH; dp.timer = cf.dash_pre + cf.dash_t + cf.dash_post;
			for (int s = 0; s < int(cf.dash_pre + cf.dash_t); ++s) {
				bool np = false;
				advance_player(cf, M, dp, o.t + s, 0, 0, np);
				if (!dp.alive) return -9000.0;
			}
		}

		const bool cont_recall = (me.st == S_RECALL && pl.act0.act == A_RECALL);
		const bool is_recall_plan = (pl.act0.act == A_RECALL);
		const bool is_throw = (pl.act0.act == A_THROW || pl.delay_throw_h >= 1);
		const bool is_melee = (pl.act0.act == A_MELEE || pl.delay_melee_h >= 1 || pl.dash_melee_h >= 1);
		bool throw_started = (pl.act0.act == A_THROW);
		int throw_h = (pl.act0.act == A_THROW) ? 0 : -1;
		i64 throw_ox = me.x, throw_oy = me.y;

		bool cancelled_dart[MAXP];
		int clash_at_h[MAXP];
		i64 clash_x[MAXP], clash_y[MAXP];
		for (int k = 0; k < MAXP; ++k) { cancelled_dart[k] = false; clash_at_h[k] = -1; clash_x[k] = clash_y[k] = 0; }

		double risk = 0.0;
		double reward = 0.0;
		double best_slash_val = 0.0, best_slash_ph = 0.0;
		int slashed_who = -1, slash_kill_h = 99;
		int throw_kill_h = 99;
		double pit_clamp_pen = 0.0;
		bool blocked_any = false;
		int blocked_owner = -1;
		double blocked_sep = 9999.0;
		bool kicked_pit = false, kicked_any = false;
		double best_kick_ph = 0.0, best_kick_pit_p = 0.0;
		int kicked_who = -1;
		double ffa_k_mult = 1.0, ffa_r_mult = (alive_e >= 3 ? P_RISK4_FFA : 1.00);
		int ffa_k_diff = 0;
		if (cf.mode == M_FFA && alive_e >= 2) {
			int max_ok = 0;
			for (int k = 0; k < o.n; ++k)
				if (k != o.seat && o.p[k].alive && o.p[k].kills > max_ok) max_ok = int(o.p[k].kills);
			ffa_k_diff = int(o.me().kills) - max_ok;
			if (alive_e == 3) {
				if (o.me().kills == 0 && o.t > 120) ffa_k_mult = 1.06;
			} else {
				ffa_r_mult = 1.08;
				if (ffa_k_diff <= -2 || (o.me().kills == 0 && o.t >= cf.col_start - 35)) ffa_k_mult = 1.06;
				else if (ffa_k_diff >= 1 && o.me().kills >= 2) ffa_r_mult = 1.15;
			}
		}
		bool dead_by_dart = false;
		bool melee_exec = false, melee_is_slash = false;
		int melee_exec_h = -1;
		double my_surv = 1.0;

		int sole_k = -1;
		if (alive_e == 1) {
			for (int k = 0; k < o.n; ++k) if (clouds[k].valid) { sole_k = k; break; }
		}
		double opp_kill_p[MAXP], opp_stun_p[MAXP];
		int opp_first_stun_h[MAXP];
		for (int k = 0; k < MAXP; ++k) { opp_kill_p[k] = 0.0; opp_stun_p[k] = 0.0; opp_first_stun_h[k] = 99; }

		double out_br_p[MAXP][NUM_MODES], ret_br_p[MAXP][NUM_MODES];
		std::memset(out_br_p, 0, sizeof(out_br_p));
		std::memset(ret_br_p, 0, sizeof(ret_br_p));
		int out_first_h[MAXP];
		for (int k = 0; k < MAXP; ++k) out_first_h[k] = 99;
		bool out_wall_drop = false, out_early_wall = false, out_clashed = false;
		int clash_owner = -1, clash_step = -1;
		i64 drop_x = md.x, drop_y = md.y;
		bool own_mate_hit = false;
		int armed_steps = 0;

		i64 my_x[HORIZON + 2], my_y[HORIZON + 2], my_dst[HORIZON + 2];
		i64 my_dx[HORIZON + 2], my_dy[HORIZON + 2];
		my_x[0] = me.x; my_y[0] = me.y; my_dst[0] = md.st; my_dx[0] = md.x; my_dy[0] = md.y;

		int H = HORIZON;

		for (int h = 0; h < H; ++h) {
			i64 cur_t = o.t + h;
			const WaveData& wd = field.wave_at(cur_t);
			Player pre_me = me;

			i64 mx = (pl.turn_h >= 0 && h >= pl.turn_h) ? pl.mv2x : pl.mv1x;
			i64 my = (pl.turn_h >= 0 && h >= pl.turn_h) ? pl.mv2y : pl.mv1y;
			if (pl.half_speed && h < 4) { mx /= 2; my /= 2; }
			int act = A_NONE;
			i64 ax = 0, ay = 0;
			if (h == 0) {
				mx = pl.act0.mx; my = pl.act0.my; act = pl.act0.act; ax = pl.act0.ax; ay = pl.act0.ay;
			} else if (pl.delay_melee_h >= 1 && h == pl.delay_melee_h && me.st == S_FREE) {
				act = A_MELEE; ax = pl.dm_ax; ay = pl.dm_ay; mx = 0; my = 0;
			} else if (pl.delay_melee_h >= 1 && h >= pl.dm_stop_h && h < pl.delay_melee_h) {
				mx = 0; my = 0;
			} else if (pl.delay_throw_h >= 1 && h == pl.delay_throw_h && me.st == S_FREE && md.st == D_HAND && !dead_by_dart) {
				act = A_THROW; ax = pl.dt_ax; ay = pl.dt_ay;
				throw_started = true; throw_h = h; throw_ox = me.x; throw_oy = me.y;
			} else if (pl.dash_melee_h >= 1 && h == pl.dash_melee_h &&
						me.st == S_DASH && me.timer > cf.dash_post && me.timer <= cf.dash_t + cf.dash_post) {
				act = A_MELEE; ax = pl.dm_ax; ay = pl.dm_ay;
			} else if (me.st == S_RECALL && is_recall_plan) {
				act = A_RECALL;
			}

			if (me.st == S_RECALL && act != A_RECALL) {
				me.st = S_FREE; me.timer = 0;
				if (md.st == D_RISE) { md.st = D_GROUND; md.left = 0; }
			}
			if (me.st == S_FREE) {
				if (act == A_THROW && md.st == D_HAND && (ax || ay)) {
					scale_to(ax, ay, UNIT, me.ax, me.ay);
					me.st = S_THROW; me.timer = cf.throw_pre; me.expose = imax(me.expose, cf.expose);
				} else if (act == A_MELEE && (ax || ay)) {
					scale_to(ax, ay, UNIT, me.ax, me.ay); me.expose = imax(me.expose, cf.expose);
					if (md.st == D_HAND) { me.st = S_SLASH; me.timer = cf.slash_pre; }
					else { me.st = S_KICK; me.timer = cf.kick_pre; }
				} else if (act == A_DASH && me.cd == 0 && (ax || ay)) {
					scale_to(ax, ay, UNIT, me.ax, me.ay);
					me.st = S_DASH; me.timer = cf.dash_pre + cf.dash_t + cf.dash_post; me.cd = cf.dash_cd; me.expose = imax(me.expose, cf.expose);
				} else if (act == A_RECALL && cf.recall && md.st == D_GROUND) {
					me.st = S_RECALL; me.timer = cf.recall_pre; me.expose = imax(me.expose, cf.expose);
					md.st = D_RISE; md.left = cf.recall_pre;
				}
			} else if (cf.dash_slash && act == A_MELEE && me.st == S_DASH &&
						me.timer > cf.dash_post && me.timer <= cf.dash_t + cf.dash_post && (ax || ay)) {
				scale_to(ax, ay, UNIT, me.ax, me.ay); me.expose = imax(me.expose, cf.expose);
				if (md.st == D_HAND) { me.st = S_SLASH; me.timer = cf.slash_pre; }
				else { me.st = S_KICK; me.timer = cf.kick_pre; }
			}

			i64 st_before = me.st, tm_before = me.timer;
			bool fire_rel   = (st_before == S_THROW && tm_before == 1);
			bool fire_call  = (st_before == S_RECALL && tm_before == 1 && md.st == D_RISE);
			bool fire_slash = (st_before == S_SLASH && tm_before == 1);
			bool fire_kick  = (st_before == S_KICK && tm_before == 1);
			bool no_pit = false;
			advance_player(cf, M, me, cur_t, mx, my, no_pit);
			if (!me.alive) {
				if (h >= 1 && st_before == S_FREE && act == A_NONE && pl.delay_melee_h < 0 && pl.delay_throw_h < 0 && (mx || my)) {
					const i64 fmx[3] = {-my, my, 0}, fmy[3] = {mx, -mx, 0};
					int best_f = -1, best_sc = -999999;
					Player best_p;
					for (int fi = 0; fi < 3; ++fi) {
						Player cand = pre_me; bool np2 = false;
						advance_player(cf, M, cand, cur_t, fmx[fi], fmy[fi], np2);
						if (!cand.alive) continue;
						int ci = field.cell_of(cand.x, cand.y);
						int sc = int(wd.pit_dist[ci]) * 100 - imin(40, wd.core_walk[ci]) * 5 + (fi < 2 ? 15 : 0);
						if (sc > best_sc) { best_sc = sc; best_f = fi; best_p = cand; }
					}
					if (best_f >= 0) {
						me = best_p;
						pit_clamp_pen += 0.12;
					} else {
						return -10000.0 - 20.0 * double(H - h);
					}
				} else {
					return -10000.0 - 20.0 * double(H - h);
				}
			}

			double game_live_p = (sole_k >= 0) ? std::max(0.03, 1.0 - opp_kill_p[sole_k]) : 1.0;
			double opp_kill_this[MAXP], opp_stun_this[MAXP];
			for (int k = 0; k < MAXP; ++k) { opp_kill_this[k] = 0.0; opp_stun_this[k] = 0.0; }

			if (!no_pit && wd.pit_dist[field.cell_of(me.x, me.y)] <= 2) {
				for (int k = 0; k < o.n; ++k) {
					if (!clouds[k].valid || clouds[k].invisible) continue;
					const EnemyBranch& B0 = clouds[k].br[0];
					if (!B0.alive[h + 1]) continue;
					i64 pdx = me.x - B0.x[h + 1], pdy = me.y - B0.y[h + 1], pd = ilen(pdx, pdy);
					if (pd > 0 && pd < cf.body_r * 2 + 120) {
						i64 push_d = imax(i64(140), (cf.body_r * 2 - pd + 1) / 2 + 90);
						i64 ux, uy;
						if (scale_to(pdx, pdy, push_d, ux, uy) &&
							point_in_pit(cf, M, me.x + ux, me.y + uy, cur_t)) {
							double opp_lp = std::max(0.05, 1.0 - opp_kill_p[k]);
							risk += ((pd < cf.body_r * 2) ? 105.0 : 48.0) * game_live_p * opp_lp / (1.0 + 0.12 * h);
						}
					}
				}
			}

			if (md.st == D_HAND) { md.x = me.x; md.y = me.y; }
			bool fresh_rel = false;
			if (fire_rel) {
				md.st = D_OUT; md.x = me.x; md.y = me.y; md.vx = me.ax; md.vy = me.ay;
				md.left = cf.range; md.age = 0; fresh_rel = true;
			} else if (fire_call) {
				md.st = D_CALL; md.left = 0; md.age = 0;
			} else if (st_before == S_RECALL && md.st == D_RISE) {
				md.left = imax(i64(0), tm_before - 1);
			}

			if (fire_slash && !dead_by_dart && my_surv > 0.08) {
				melee_exec = true; melee_is_slash = true; melee_exec_h = h;
				if (cf.block) {
					for (int ti = 0; ti < tf.cnt[h]; ++ti) {
						const ThreatSeg& ts = tf.segs[h][ti];
						if (ts.kind != 0 || !ts.can_block || ts.dart_id < 0 || cancelled_dart[ts.dart_id]) continue;
						i64 dx = ts.x0 - me.x, dy = ts.y0 - me.y, dd = dx * dx + dy * dy;
						i64 eff_r = cf.slash_reach - (ts.is_ret ? 65 : 15);
						if (dd > eff_r * eff_r) continue;
						i64 dl = isqrt(dd);
						if (dl > 0 && (dx * me.ax + dy * me.ay) * 1000 < (cf.block_cos + 4) * dl * UNIT) continue;
						if (wall_between(wd.live, me.x, me.y, ts.x0, ts.y0)) continue;
						cancelled_dart[ts.dart_id] = true;
						blocked_any = true; blocked_owner = ts.owner;
						double sep = 3000.0;
						if (clouds[ts.owner].valid && !clouds[ts.owner].invisible) {
							i64 ox = clouds[ts.owner].br[0].x[imin(CLOUD_H, h + 1)];
							i64 oy = clouds[ts.owner].br[0].y[imin(CLOUD_H, h + 1)];
							sep = double(dist_mm(ts.x0, ts.y0, ox, oy));
						}
						if (sep < blocked_sep) blocked_sep = sep;
						double sep_span = (alive_e == 1 ? 8.5 : 8.0);
						double bb = (alive_e == 1 ? P_BLK_1V1 : P_BLK_FFA) + sep_span * std::min(1.0, std::max(0.0, (sep - 900.0) / 3500.0));
						if (sep < 1600.0) bb *= 0.55;
						if (pl.delay_melee_h >= 1) bb *= std::pow(0.96, double(pl.delay_melee_h));
						if (dd >= 720 * 720 && dd <= 1280 * 1280) bb += 0.50;
						reward += bb;
					}
					for (int k = 0; k < o.n; ++k) {
						if (!clouds[k].valid || clouds[k].est_dart.st != D_RISE || clouds[k].est_st != S_RECALL) continue;
						if (o.d[k].st != D_RISE || o.p[k].st != S_RECALL || o.p[k].timer > 11) continue;
						int hl = int(clouds[k].est_timer) - 1;
						if (h == hl || h == hl + 1) {
							i64 bx = clouds[k].est_dart.x, by = clouds[k].est_dart.y;
							i64 dx = bx - me.x, dy = by - me.y, dd = dx * dx + dy * dy;
							if (dd <= cf.slash_reach * cf.slash_reach) {
								i64 dl = isqrt(dd);
								if ((dl == 0 || (dx * me.ax + dy * me.ay) * 1000 >= cf.block_cos * dl * UNIT) &&
									!wall_between(wd.live, me.x, me.y, bx, by)) {
									cancelled_dart[k] = true;
									blocked_any = true; blocked_owner = k;
									double sep = double(dist_mm(bx, by, clouds[k].est_x, clouds[k].est_y));
									if (sep < blocked_sep) blocked_sep = sep;
									double conf = (o.p[k].timer <= 8) ? 1.0 : ((o.p[k].timer == 9) ? 0.88 : 0.72);
									double rb_base = (alive_e == 1 ? 6.0 : 4.5);
									double rb_span = (alive_e == 1 ? 5.0 : 4.0);
									reward += conf * (rb_base + rb_span * std::min(1.0, std::max(0.0, (sep - 900.0) / 3500.0)));
								}
							}
						}
					}
				}
				for (int k = 0; k < o.n; ++k) {
					if (!clouds[k].valid || clouds[k].invisible) continue;
					double ph = 0.0;
					for (int m = 0; m < clouds[k].n_br; ++m) {
						const EnemyBranch& B = clouds[k].br[m];
						if (!B.alive[h + 1]) continue;
						i64 dx = B.x[h + 1] - me.x, dy = B.y[h + 1] - me.y, dd = dx * dx + dy * dy;
						if (dd > cf.slash_reach * cf.slash_reach) continue;
						i64 dl = isqrt(dd);
						if (dl > cf.body_r && (dx * me.ax + dy * me.ay) * 1000 < cf.slash_cos * dl * UNIT) continue;
						if (wall_between(wd.live, me.x, me.y, B.x[h + 1], B.y[h + 1])) continue;
						ph += B.weight;
					}
					if (ph > 0.0) {
						double sv = ph * (32.0 * ffa_k_mult + 12.0 * clouds[k].disarm_pressure);
						if (pl.delay_melee_h >= 1) sv *= std::pow(0.95, double(pl.delay_melee_h));
						bool t_locked = (clouds[k].est_st == S_STUN ||
										 clouds[k].br[0].locked[imin(CLOUD_H, h)] ||
										 clouds[k].br[0].locked[imin(CLOUD_H, imax(0, h - 1))]);
						if (pl.dash_melee_h >= 1) {
							if (!t_locked && clouds[k].ready_t <= h - 1) {
								if (h >= int(cf.delay) + 3) sv *= 0.14;
								else if (h == int(cf.delay) + 2) sv *= 0.32;
								else if (h == int(cf.delay) + 1) sv *= 0.68;
							} else if (!t_locked) {
								sv *= (h >= int(cf.delay) + 3 ? 0.68 : 0.88);
							}
						} else if (!t_locked && clouds[k].ready_t <= 1 && !clouds[k].contact_snapped) {
							if (clouds[k].est_cd == 0 && ph < 0.85) sv *= 0.62;
							else if (ph < 0.72) sv *= 0.76;
						}
						if (sv > best_slash_val) { best_slash_val = sv; best_slash_ph = ph; slashed_who = k; slash_kill_h = h; }
						opp_kill_this[k] = std::max(opp_kill_this[k], std::min(1.0, ph));
					}
				}
			}

			if (fire_kick && !dead_by_dart && my_surv > 0.08) {
				melee_exec = true; melee_is_slash = false; melee_exec_h = h;
				for (int k = 0; k < o.n; ++k) {
					if (!clouds[k].valid || clouds[k].invisible || clouds[k].est_st == S_STUN) continue;
					double ph = 0.0, pit_p = 0.0;
					for (int m = 0; m < clouds[k].n_br; ++m) {
						const EnemyBranch& B = clouds[k].br[m];
						if (!B.alive[h + 1] || B.st[h + 1] == S_STUN || (B.st[h + 1] == S_FREE && B.timer[h + 1] > 0)) continue;
						i64 dx = B.x[h + 1] - me.x, dy = B.y[h + 1] - me.y, dd = dx * dx + dy * dy;
						if (dd > cf.kick_reach * cf.kick_reach) continue;
						i64 dl = isqrt(dd);
						if (dl > cf.body_r && (dx * me.ax + dy * me.ay) * 1000 < cf.kick_cos * dl * UNIT) continue;
						if (wall_between(wd.live, me.x, me.y, B.x[h + 1], B.y[h + 1])) continue;
						ph += B.weight;
						i64 kvx, kvy, kex, key;
						if (scale_to(dx ? dx : me.ax, dy ? dy : me.ay, cf.kick_v, kvx, kvy) &&
							field.kick_lands_in_pit(cf, cur_t, B.x[h + 1], B.y[h + 1], kvx, kvy, kex, key)) {
							pit_p += B.weight;
						}
					}
					if (ph > 0.0) {
						opp_stun_this[k] = std::max(opp_stun_this[k], std::min(1.0, ph));
						if (opp_first_stun_h[k] > h) opp_first_stun_h[k] = h;
					}
					if (ph > best_kick_ph) {
						best_kick_ph = ph; best_kick_pit_p = pit_p; kicked_who = k; kicked_any = true;
						kicked_pit = (pit_p >= 0.35);
					}
					if (ph >= 0.30 && (clouds[k].est_dart.st == D_BACK || clouds[k].est_dart.st == D_CALL)) {
						i64 bx_k = clouds[k].br[0].x[h + 1], by_k = clouds[k].br[0].y[h + 1];
						i64 kvx = 0, kvy = 0, kex = bx_k, key = by_k;
						if (scale_to(bx_k - me.x, by_k - me.y, cf.kick_v, kvx, kvy)) {
							field.kick_lands_in_pit(cf, cur_t, bx_k, by_k, kvx, kvy, kex, key);
							const Dart& ed = clouds[k].est_dart;
							if (seg_dist_origin(ed.x - me.x, ed.y - me.y, kex - me.x, key - me.y) <= double(hit_r + 220)) {
								risk += 88.0 * ph * game_live_p;
							}
						}
					}
				}
			}

			if (dart_flying(md.st) && !fresh_rel) {
				i64 x0, y0, x1, y1;
				bool is_ret = (md.st != D_OUT), reach = false;
				bool wh = step_dart_kin(cf, wd.live, md, me.x, me.y, x0, y0, x1, y1, reach);
				if (wh && md.st == D_OUT) { out_wall_drop = true; drop_x = x1; drop_y = y1; if (md.age < 3) out_early_wall = true; }
				if (cf.clash) {
					int best_ti = -1; double best_tc = 2.0;
					for (int ti = 0; ti < tf.cnt[h]; ++ti) {
						const ThreatSeg& ts = tf.segs[h][ti];
						if (ts.kind != 0 || ts.dart_id < 0 || cancelled_dart[ts.dart_id] || ts.weight < 0.40) continue;
						if (dist2(x0, y0, ts.x0, ts.y0) <= clash_r * clash_r) continue;
						double tc = 0.0;
						double dc = seg_dist_origin_t(x0 - ts.x0, y0 - ts.y0, x1 - ts.x1, y1 - ts.y1, tc);
						if (dc <= double(clash_r) && tc < best_tc) { best_tc = tc; best_ti = ti; }
					}
					if (best_ti >= 0) {
						const ThreatSeg& ts = tf.segs[h][best_ti];
						clash_at_h[ts.dart_id] = h;
						clash_x[ts.dart_id] = ts.x0 + i64(std::llround(double(ts.x1 - ts.x0) * best_tc));
						clash_y[ts.dart_id] = ts.y0 + i64(std::llround(double(ts.y1 - ts.y0) * best_tc));
						x1 = x0 + i64(std::llround(double(x1 - x0) * best_tc));
						y1 = y0 + i64(std::llround(double(y1 - y0) * best_tc));
						md.st = D_GROUND; md.left = 0; md.age = 0; reach = false; wh = false;
						out_clashed = true; clash_owner = ts.owner; clash_step = h; drop_x = x1; drop_y = y1;
					}
				}
				if (cf.mode == M_TEAM) {
					for (int k = 0; k < o.n; ++k)
						if (is_mate(gi, k) && o.p[k].alive && o.p[k].vis &&
							seg_near_origin(x0 - o.p[k].x, y0 - o.p[k].y, x1 - o.p[k].x, y1 - o.p[k].y, hit_r + 140)) {
							own_mate_hit = true;
						}
				}
				const int h_rel = (throw_h >= 0) ? imax(0, h - throw_h) : h;
				const int stall_p = (alive_e == 1) ? int(imax(i64(0), o.t - last_combat_t)) : 0;
				for (int k = 0; k < o.n; ++k) {
					if (!clouds[k].valid) continue;
					if (clouds[k].invisible) {
						i64 max_gr_r = (alive_e == 1 && stall_p >= 60 && opp_invis_steps[k] >= 35) ? 2100 : 1500;
						if (!is_ret && clouds[k].est_radius <= max_gr_r) {
							double gconf = 0.90 / (1.0 + double(clouds[k].est_radius) / 3600.0);
							double g_blk = calc_grass_blk(cf, clouds[k], k, h, h_rel);
							for (int r = 0; r < clouds[k].n_grass; ++r) {
								double d = seg_dist_origin(x0 - clouds[k].gr_x[r], y0 - clouds[k].gr_y[r], x1 - clouds[k].gr_x[r], y1 - clouds[k].gr_y[r]);
								if (d <= double(hit_r)) {
									double q = gconf * g_blk * clouds[k].gr_w[r];
									if (q > out_br_p[k][r]) { out_br_p[k][r] = q; if (h < out_first_h[k]) out_first_h[k] = h; }
								}
							}
						}
						continue;
					}
					double blk_d = calc_hit_disc(cf, o, clouds[k], k, h, h_rel, throw_ox, throw_oy, throw_h == 0, is_ret, alive_e);
					for (int m = 0; m < clouds[k].n_br; ++m) {
						const EnemyBranch& B = clouds[k].br[m];
						if (!B.alive[h + 1]) continue;
						double d = seg_dist_origin(x0 - B.x[h], y0 - B.y[h], x1 - B.x[h + 1], y1 - B.y[h + 1]);
						if (d <= double(hit_r)) {
							double q = B.weight * blk_d * (0.85 + 0.15 * (1.0 - d / double(hit_r)));
							if (!is_ret) {
								if (q > out_br_p[k][m]) { out_br_p[k][m] = q; if (h < out_first_h[k]) out_first_h[k] = h; }
							} else {
								if (q > ret_br_p[k][m]) ret_br_p[k][m] = q;
							}
						}
					}
				}
				md.x = x1; md.y = y1;
				if (wh) { md.st = D_GROUND; md.left = 0; md.age = 0; }
				else if (md.st != D_GROUND) {
					++md.age;
					if (md.st == D_OUT && md.left <= 0) { md.st = D_BACK; md.left = 0; md.age = 0; }
					else if (is_ret && (reach || seg_near_origin(x0 - pre_me.x, y0 - pre_me.y, x1 - me.x, y1 - me.y, cf.catch_r))) {
						md.st = D_HAND; md.x = me.x; md.y = me.y; md.left = 0; md.age = 0;
					}
				}
				for (int k = 0; k < o.n; ++k) {
					if (!clouds[k].valid) continue;
					double ps = 0.0;
					int nb = clouds[k].invisible ? clouds[k].n_grass : clouds[k].n_br;
					for (int m = 0; m < nb; ++m) ps += std::max(out_br_p[k][m], ret_br_p[k][m]);
					ps = std::min(1.0, ps);
					if (ps > opp_kill_this[k]) opp_kill_this[k] = ps;
					if (alive_e == 1 && throw_kill_h == 99 && k == sole_k && ps >= 0.65) {
						throw_kill_h = h;
					}
				}
			}
			if (md.st == D_GROUND && dist_mm(me.x, me.y, md.x, md.y) <= cf.pick_r) {
				md.st = D_HAND; md.x = me.x; md.y = me.y;
			}

			const bool i_am_locked = is_true_lock(me.st) || (me.st == S_RECALL && h <= 2);
			for (int ti = 0; ti < tf.cnt[h]; ++ti) {
				const ThreatSeg& ts = tf.segs[h][ti];
				if (ts.dart_id >= 0 && cancelled_dart[ts.dart_id]) continue;
				if (ts.dart_id >= 0 && clash_at_h[ts.dart_id] >= 0 && h > clash_at_h[ts.dart_id]) continue;
				i64 tx1 = ts.x1, ty1 = ts.y1;
				if (ts.dart_id >= 0 && clash_at_h[ts.dart_id] == h) { tx1 = clash_x[ts.dart_id]; ty1 = clash_y[ts.dart_id]; }
				double d = seg_dist_origin(ts.x0 - pre_me.x, ts.y0 - pre_me.y, tx1 - me.x, ty1 - me.y);

				double seg_live = game_live_p;
				if (ts.owner >= 0 && ts.owner < MAXP && ts.rel_h > 0) {
					double owner_ok = 1.0 - opp_kill_p[ts.owner];
					if (opp_first_stun_h[ts.owner] < ts.rel_h) owner_ok *= (1.0 - opp_stun_p[ts.owner]);
					seg_live = std::min(seg_live, std::max(0.05, owner_ok));
				}

				if (ts.kind == 0) {
					if (d <= double(hit_r)) {
						double inner_g = (cf.mode == M_DUEL) ? (1.0 + 0.30 * (double(hit_r) - d) / double(hit_r)) : 1.0;
						double lethal = (ts.is_ret ? 128.0 : 145.0) * inner_g * ts.weight * seg_live / (1.0 + 0.04 * h);
						risk += lethal;
						my_surv *= std::max(0.0, 1.0 - std::min(1.0, ts.weight * seg_live));
						if (ts.weight * seg_live >= 0.85 && d <= double(hit_r) - 10.0) dead_by_dart = true;
					} else if (d < double(hit_r + ts.buf)) {
						bool pre_blk = ((pl.delay_melee_h >= 1 && (h == pl.delay_melee_h + int(cf.slash_pre - 1) || (h == pl.delay_melee_h && d > double(hit_r) + 135.0))) || (pl.act0.act == A_MELEE && md.st == D_HAND && (h == int(cf.slash_pre - 1) || (h == 0 && d > double(hit_r) + 135.0))));
						if (!pre_blk) {
							double u = 1.0 - (d - double(hit_r)) / double(ts.buf);
							risk += (ts.is_ret ? 34.0 : 28.0) * ts.weight * seg_live * u * u / (1.0 + 0.14 * h);
						}
					}
				} else if (ts.kind == 1 && h < 6) {
					if (d < double(hit_r + ts.buf)) {
						static constexpr double REACT_DISC[6] = {1.00, 0.86, 0.64, 0.38, 0.18, 0.08};
						double u = (d <= double(hit_r)) ? (1.0 + 0.35 * (double(hit_r) - d) / double(hit_r))
														: (1.0 - (d - double(hit_r)) / double(ts.buf));
						double lock_m = i_am_locked ? 1.48 : 1.0;
						if (md.st != D_HAND) lock_m *= 1.25;
						risk += (alive_e == 1 ? P_BLIND_1V1 : P_BLIND_FFA) * ts.weight * seg_live * REACT_DISC[h] * lock_m * u * u;
					}
				} else if (ts.kind == 2 && h < 5) {
					if (d < double(hit_r + ts.buf)) {
						double u = (d <= double(hit_r)) ? 1.0 : (1.0 - (d - double(hit_r)) / double(ts.buf));
						risk += (md.st != D_HAND ? (P_CF_FFA * 1.33) : P_CF_FFA) * ts.weight * seg_live * u * u / (1.0 + 0.22 * h);
					}
				}
			}

			if (h <= 5) {
				int my_pdist = wd.pit_dist[field.cell_of(me.x, me.y)];
				bool me_kick_prot = (me.st == S_STUN || (me.st == S_FREE && me.timer > 0));
				bool exec_sl = (blocked_any || best_slash_val >= 14.0 || (pl.delay_melee_h >= 1 && h <= pl.delay_melee_h + 1 && md.st == D_HAND));
				bool third_party_punish = false;
				if (alive_e >= 2) {
					for (int q = 0; q < o.n; ++q) {
						if (!clouds[q].valid || clouds[q].invisible || clouds[q].ready_t > h + 7) continue;
						if (dist_mm(me.x, me.y, clouds[q].br[0].x[h + 1], clouds[q].br[0].y[h + 1]) < 6200 &&
							!wall_between(wd.live, me.x, me.y, clouds[q].br[0].x[h + 1], clouds[q].br[0].y[h + 1])) {
							third_party_punish = true; break;
						}
					}
				}
				for (int k = 0; k < o.n; ++k) {
					if (!clouds[k].valid || clouds[k].invisible) continue;
					double able_fl = (alive_e >= 2 && my_pdist <= 6 && (me.st == S_SLASHED || me.st == S_KICKED || me.st == S_DASH)) ? 0.30 : 0.05;
					double opp_able = std::min(game_live_p, std::max(able_fl, (1.0 - opp_kill_p[k]) * (1.0 - opp_stun_p[k])));
					if (slashed_who == k && best_slash_ph >= 0.65 && h > slash_kill_h && my_pdist > 7) continue;
					const EnemyBranch& B0 = clouds[k].br[0];
					if (!B0.alive[h + 1]) continue;
					i64 ex = (alive_e >= 2) ? clouds[k].cx[h + 1] : B0.x[h + 1];
					i64 ey = (alive_e >= 2) ? clouds[k].cy[h + 1] : B0.y[h + 1];
					i64 d_me = dist_mm(me.x, me.y, ex, ey);
					i64 cc_lim = (clouds[k].est_st == S_DASH || clouds[k].est_cd <= 1) ? 4650 : 3400;
					if (d_me > cc_lim || wall_between(wd.live, me.x, me.y, ex, ey)) continue;

					auto stun_lethality = [&](bool pit_k) -> double {
						if (pit_k) return 108.0;
						int rt_after = clouds[k].ready_t - h;
						double base = (rt_after <= 9 || third_party_punish) ? 62.0 : 28.0;
						if (rt_after <= 5) base = 76.0;
						if (md.st != D_HAND) base *= 1.18;
						return base;
					};

					if (h <= 1 && clouds[k].est_st == S_SLASH && clouds[k].ready_t <= 0 && d_me <= cf.slash_reach + 160) {
						if (!exec_sl || md.st != D_HAND) risk += 130.0 * opp_able;
					}
					bool e_dash = (clouds[k].est_st == S_DASH && clouds[k].est_timer >= 1 && h <= int(clouds[k].est_timer) + 1);
					if (e_dash) {
						double ds = seg_dist_origin(B0.x[h] - me.x, B0.y[h] - me.y, ex - me.x, ey - me.y);
						if (clouds[k].ready_t <= h + 2) {
							double dsr = double(cf.slash_reach + (md.st != D_HAND ? 620 : 420));
							if (ds < dsr) {
								double u = (ds <= cf.slash_reach) ? 1.20 : (1.0 - (ds - cf.slash_reach) / (dsr - cf.slash_reach));
								double base_ds = (md.st != D_HAND ? 78.0 : (exec_sl ? 12.0 : 46.0));
								if (h <= 1 && pl.act0.act == A_DASH) base_ds *= 1.35;
								risk += base_ds * opp_able * (0.40 * u + 0.60 * u * u) / (h + 1);
							}
						} else if (!me_kick_prot && !(md.st == D_HAND && exec_sl && best_slash_ph >= 0.70) && ds < double(cf.kick_reach + 680)) {
							double u = (ds <= cf.kick_reach) ? 1.18 : (1.0 - (ds - cf.kick_reach) / 680.0);
							i64 kvx, kvy, kex, key;
							bool pit_k = (my_pdist <= 7 && scale_to(me.x - ex, me.y - ey, cf.kick_v, kvx, kvy) &&
										 field.kick_lands_in_pit(cf, cur_t, me.x, me.y, kvx, kvy, kex, key));
							double kl = stun_lethality(pit_k);
							risk += (pit_k ? 68.0 : (kl * 0.88)) * opp_able * u * u / (h + 1);
						}
					}
					if (clouds[k].ready_t <= h + 1 && !B0.locked[h] && !(md.st == D_HAND && exec_sl)) {
						double r_sl = (md.st != D_HAND) ? double(cf.slash_reach + 380) : double(cf.slash_reach + 160);
						if (double(d_me) < r_sl) {
							double u = (d_me <= cf.slash_reach) ? 1.14 : (1.0 - (double(d_me) - cf.slash_reach) / (r_sl - cf.slash_reach));
							risk += (md.st != D_HAND ? 62.0 : 22.0) * opp_able * u * u / (h + 1);
						}
					}
					if (h <= 4 && !me_kick_prot && !B0.locked[h] && d_me <= cf.kick_reach + 620) {
						i64 kvx, kvy, kex, key;
						bool pit_k = (my_pdist <= 7 && scale_to(me.x - ex, me.y - ey, cf.kick_v, kvx, kvy) &&
									 field.kick_lands_in_pit(cf, cur_t, me.x, me.y, kvx, kvy, kex, key));
						if (pit_k) {
							double u = (d_me <= cf.kick_reach)
								? (1.12 + 0.35 * double(cf.kick_reach - d_me) / double(cf.kick_reach))
								: (1.0 - double(d_me - cf.kick_reach) / 620.0);
							risk += (clouds[k].ready_t >= 2 ? 102.0 : 42.0) * opp_able * u * u / (h + 1);
						} else if (d_me <= cf.kick_reach + 440 && clouds[k].ready_t >= 2 && !(md.st == D_HAND && exec_sl && best_slash_ph >= 0.65)) {
							i64 ok_r = (md.st == D_HAND) ? (cf.kick_reach + (alive_e == 1 ? 360 : 140)) : (cf.kick_reach + (alive_e == 1 ? 440 : 280));
							if (d_me <= ok_r) {
								double u = (d_me <= cf.kick_reach)
									? (1.10 + 0.32 * double(cf.kick_reach - d_me) / double(cf.kick_reach))
									: (1.0 - double(d_me - cf.kick_reach) / double(ok_r - cf.kick_reach));
								double kl = stun_lethality(false);
								double arm_scale = (md.st == D_HAND) ? (alive_e == 1 ? 0.62 : 0.42) : (alive_e == 1 ? 0.95 : 0.85);
								risk += kl * arm_scale * opp_able * u * u / (h + 1);
							}
						}
					}
					if (h <= 3 && !e_dash && clouds[k].est_cd <= 1 && !B0.locked[0] && !clouds[k].occupied && !(md.st == D_HAND && exec_sl)) {
						double r_bd = (md.st != D_HAND) ? 4550.0 : ((opp_dash_aggro[k] >= 1 || is_melee_rusher(k, o.t, alive_e)) ? 4400.0 : 3750.0);
						if (clouds[k].ready_t <= 1 && double(d_me) < r_bd) {
							double u = 1.0 - double(d_me) / r_bd;
							double agg = (opp_dash_aggro[k] >= 2 || is_melee_rusher(k, o.t, alive_e)) ? 2.20 : ((opp_dash_aggro[k] == 1) ? 1.55 : 1.0);
							if (clouds[k].nop_valid && !is_melee_rusher(k, o.t, alive_e)) agg *= std::min(1.95, std::max(0.76, 0.76 + 2.40 * clouds[k].nop_p_dash));
							double cd_m = (clouds[k].est_cd == 0) ? 1.0 : 0.60;
							risk += (md.st != D_HAND ? 48.0 : 18.0) * agg * cd_m * opp_able * (is_throw ? 1.65 : 1.0) * (0.45 * u + 0.55 * u * u) / (h + 1);
						}
						if (!me_kick_prot && d_me < 4350) {
							i64 kvx, kvy, kex, key;
							bool pit_k = (my_pdist <= 7 && scale_to(me.x - ex, me.y - ey, cf.kick_v, kvx, kvy) &&
										 field.kick_lands_in_pit(cf, cur_t, me.x, me.y, kvx, kvy, kex, key));
							if (pit_k) {
								double u = 1.0 - double(d_me) / 4350.0;
								double dkm = clouds[k].nop_valid ? std::min(1.85, std::max(0.76, 0.76 + 2.20 * clouds[k].nop_p_dash)) : 1.0;
								risk += (clouds[k].ready_t >= 2 ? 54.0 : 24.0) * dkm * opp_able * u / (h + 1);
							} else if (clouds[k].ready_t >= 2 && (clouds[k].ready_t <= 9 || third_party_punish)) {
								double dk_lim = (md.st != D_HAND) ? 3800.0 : 3000.0;
								if (double(d_me) < dk_lim) {
									double u = 1.0 - double(d_me) / dk_lim;
									double dkm = clouds[k].nop_valid ? std::min(1.85, std::max(0.76, 0.76 + 2.20 * clouds[k].nop_p_dash)) : 1.0;
									double base_dk = (md.st != D_HAND) ? 24.0 : 6.0;
									risk += base_dk * dkm * opp_able * u * u / (h + 1);
								}
							}
						}
					}
				}
			}

			for (int k = 0; k < o.n; ++k) {
				if (opp_kill_this[k] > opp_kill_p[k]) opp_kill_p[k] = opp_kill_this[k];
				if (opp_stun_this[k] > opp_stun_p[k]) opp_stun_p[k] = opp_stun_this[k];
			}

			if (md.st == D_HAND && !dead_by_dart && my_surv > 0.10) ++armed_steps;
			my_x[h + 1] = me.x; my_y[h + 1] = me.y; my_dst[h + 1] = md.st; my_dx[h + 1] = md.x; my_dy[h + 1] = md.y;
		}

		if (own_mate_hit) return -180.0;

		if (o.my_dart().st != D_HAND && armed_steps > 0) reward += (alive_e == 1 ? P_ARM_1V1 : P_ARM_FFA) * double(armed_steps);
		double score = reward - ffa_r_mult * risk - pit_clamp_pen + best_slash_val;

		double best_out_p = 0.0, best_ret_p = 0.0, tot_out = 0.0, tot_ret = 0.0;
		int out_k = -1;
		for (int k = 0; k < o.n; ++k) {
			if (!clouds[k].valid) continue;
			double po = 0.0, pr = 0.0;
			int nb = clouds[k].invisible ? clouds[k].n_grass : clouds[k].n_br;
			for (int m = 0; m < nb; ++m) { po += out_br_p[k][m]; pr += ret_br_p[k][m]; }
			po = std::min(1.0, po); pr = std::min(1.0, pr);
			if (po > best_out_p) { best_out_p = po; out_k = k; }
			if (pr > best_ret_p) best_ret_p = pr;
			tot_out += po; tot_ret += pr;
		}
		if (is_throw && throw_started) {
			double eff_out = best_out_p + 0.30 * std::max(0.0, tot_out - best_out_p);
			bool out_armed_free = false;
			if (out_k >= 0 && clouds[out_k].valid) {
				int fh0 = out_first_h[out_k];
				bool dcu0 = is_feint_blocker(out_k, alive_e) && dcu_active_dash(cf, o, out_k);
				bool lck0 = !dcu0 && clouds[out_k].br[0].locked[imin(CLOUD_H, imax(0, fh0 - 1))];
				if (!lck0 && clouds[out_k].ready_t <= imax(1, fh0 - int(cf.slash_pre))) out_armed_free = true;
			}
			double ret_scale = out_armed_free ? 2.2 : 5.5;
			double t_disc = (throw_h >= 1) ? std::pow(0.92, double(throw_h)) : 1.0;
			score += (24.0 * ffa_k_mult * eff_out + ret_scale * std::min(1.0, tot_ret)) * t_disc;

			int th_i = imin(CLOUD_H, imax(0, throw_h));
			const WaveData& wd_th = field.wave_at(o.t + th_i);
			int other_arm_los = 0;
			if (alive_e >= 2) {
				for (int k = 0; k < o.n; ++k) {
					if (k == out_k || !clouds[k].valid || clouds[k].invisible || clouds[k].ready_t > th_i + 3) continue;
					i64 ex_t = clouds[k].br[0].x[th_i], ey_t = clouds[k].br[0].y[th_i];
					if (dist_mm(throw_ox, throw_oy, ex_t, ey_t) < 6400 &&
						!wall_between(wd_th.live, throw_ox, throw_oy, ex_t, ey_t)) {
						++other_arm_los;
					}
				}
			}
			double tax = (out_k >= 0 && clouds[out_k].valid)
						? calc_throw_tax(cf, o, clouds[out_k], out_k, th_i, out_first_h[out_k], throw_ox, throw_oy, best_out_p, other_arm_los, alive_e, false)
						: 16.0;
			if (alive_e >= 2) {
				score -= lock_exposure(gi, o, clouds, throw_ox, throw_oy, th_i, int(cf.throw_pre + cf.throw_post), out_k) * (out_armed_free ? 0.65 : 0.45);
			} else if (out_k >= 0 && clouds[out_k].valid && out_armed_free) {
				score -= lock_exposure(gi, o, clouds, throw_ox, throw_oy, th_i, int(cf.throw_pre + cf.throw_post)) * P_THROW_LE_1V1;
				if (o.t >= 60 && opp_throw_cnt[out_k] == 0 && dist_mm(throw_ox, throw_oy, clouds[out_k].est_x, clouds[out_k].est_y) >= 3800) {
					tax += 5.5;
				}
			}
			for (int k = 0; k < o.n; ++k) {
				if (!clouds[k].valid || clouds[k].invisible || clouds[k].ready_t > th_i + 1) continue;
				i64 ex_k = clouds[k].br[0].x[th_i], ey_k = clouds[k].br[0].y[th_i];
				i64 rdx = throw_ox - ex_k, rdy = throw_oy - ey_k, dk = ilen(rdx, rdy);
				if (dk > 2600 || wall_between(wd_th.live, throw_ox, throw_oy, ex_k, ey_k)) continue;
				bool dash_in = (th_i == 0 && clouds[k].est_st == S_DASH && clouds[k].est_timer > cf.dash_post && dk > 0 && (rdx * o.p[k].ax + rdy * o.p[k].ay) > 400 * dk);
				bool close_sl = (dk <= cf.slash_reach + 240 && !clouds[k].br[0].locked[th_i]);
				if (dash_in || close_sl) { tax += 24.0; break; }
			}
			if (out_early_wall && best_out_p < 0.25) tax += (alive_e >= 2 ? 6.0 : 3.5);
			if (out_wall_drop) {
				double p_miss = std::max(0.15, 1.0 - best_out_p);
				tax += p_miss * (alive_e >= 2
					? (3.60 + double(dist_mm(throw_ox, throw_oy, drop_x, drop_y)) / 1000.0)
					: (1.55 + double(dist_mm(throw_ox, throw_oy, drop_x, drop_y)) / 1600.0));
			}
			if (out_clashed && best_out_p < 0.15) {
				int ch_i = imin(HORIZON, imax(0, clash_step + 1));
				i64 d_me_c = dist_mm(my_x[ch_i], my_y[ch_i], drop_x, drop_y);
				if (clash_owner >= 0 && clouds[clash_owner].valid && !clouds[clash_owner].invisible) {
					i64 d_en_c = dist_mm(clouds[clash_owner].br[0].x[imin(CLOUD_H, ch_i)], clouds[clash_owner].br[0].y[imin(CLOUD_H, ch_i)], drop_x, drop_y);
					if (d_en_c + 450 < d_me_c) tax += 4.2 + 1.5 * double(d_me_c - d_en_c) / 1000.0;
				} else {
					tax += 0.4 * double(d_me_c) / 1000.0;
				}
			}
			score -= tax;
		} else {
			if (pl.delay_throw_h >= 1) score -= 1.0;
			if (tot_ret > 0.0) {
				score += 20.5 * ffa_k_mult * std::min(1.0, tot_ret);
			}
		}

		bool kicked_stun_ok = false;
		if (is_melee) {
			const bool actual_slash = melee_exec ? melee_is_slash : (o.my_dart().st == D_HAND);
			int mh = melee_exec ? imin(HORIZON, melee_exec_h + 1)
					: ((pl.delay_melee_h >= 1) ? imin(HORIZON, pl.delay_melee_h + int(cf.slash_pre))
					: ((pl.dash_melee_h >= 1) ? imin(HORIZON, pl.dash_melee_h + int(cf.slash_pre)) : int(cf.slash_pre)));
			i64 mx_m = my_x[mh], my_m = my_y[mh];
			if (actual_slash) {
				score -= 4.0;
				if (!blocked_any && best_slash_ph < 0.35) {
					score -= (pl.dash_melee_h >= 1 ? 42.0 : 28.0);
				} else if (!blocked_any && best_slash_ph < 0.72 && field.wave_at(o.t + mh).pit_dist[field.cell_of(mx_m, my_m)] <= 5) {
					score -= (1.0 - best_slash_ph) * 24.0;
				}
				bool sl_safe_ex = (alive_e == 1 && best_slash_ph >= 0.65 && slashed_who >= 0 &&
									(pl.dash_melee_h < 1 || clouds[slashed_who].ready_t >= 2 ||
									clouds[slashed_who].br[0].locked[imin(CLOUD_H, imax(0, mh - 1))]));
				int sl_ex = (blocked_any && blocked_sep >= 2400.0) ? blocked_owner : (sl_safe_ex ? slashed_who : -1);
				double sl_le = blocked_any ? (alive_e >= 2 ? P_BLK_LE_FFA : 0.55) : ((alive_e >= 2 || best_slash_ph < 0.72) ? 1.05 : 0.72);
				score -= lock_exposure(gi, o, clouds, mx_m, my_m, mh, int(cf.slash_post), sl_ex) * sl_le;
			} else {
				score -= 4.8;
				int kh = melee_exec ? imin(HORIZON, melee_exec_h + 1)
						: ((pl.delay_melee_h >= 1) ? imin(HORIZON, pl.delay_melee_h + int(cf.kick_pre))
						: ((pl.dash_melee_h >= 1) ? imin(HORIZON, pl.dash_melee_h + int(cf.kick_pre)) : int(cf.kick_pre)));
				bool counter_slash = false;
				if (kicked_who >= 0 && clouds[kicked_who].valid && clouds[kicked_who].ready_t <= kh - 1 &&
					!clouds[kicked_who].br[0].locked[imin(CLOUD_H, kh - 1)]) {
					bool opp_busy = (alive_e >= 2 && clouds[kicked_who].occupied);
					bool fast_pit = (kicked_pit && best_kick_ph >= 0.48 && (opp_busy || (alive_e >= 2 && kh <= int(cf.delay) && clouds[kicked_who].est_st != S_SLASH)));
					if (!fast_pit) counter_slash = true;
				}
				if (counter_slash) score -= 35.0;
				else if (kicked_pit && best_kick_ph >= 0.38) { score += 36.0 * ffa_k_mult * std::max(best_kick_ph * 0.85, best_kick_pit_p); kicked_stun_ok = true; }
				else if (kicked_any && best_kick_ph >= (alive_e >= 2 ? 0.72 : 0.56)) {
					double kv = (o.my_dart().st == D_BACK || o.my_dart().st == D_CALL) ? 14.5 : 11.2;
					if (o.t >= cf.col_start - 20) kv += 3.0;
					score += kv * best_kick_ph;
					if (best_kick_ph >= 0.65) kicked_stun_ok = true;
				} else {
					score -= (pl.dash_melee_h >= 1 ? 42.0 : 24.0);
				}
				score -= lock_exposure(gi, o, clouds, my_x[kh], my_y[kh], kh, int(cf.kick_post), kicked_pit ? kicked_who : -1) * (alive_e >= 2 ? 1.05 : 0.75);
			}
		}
		if (pl.act0.act == A_DASH) {
			bool armed_watch = false;
			int armed_watch_cnt = 0;
			for (int k = 0; k < o.n; ++k) {
				if (!clouds[k].valid || clouds[k].invisible) continue;
				i64 dx0 = clouds[k].est_x - o.me().x, dy0 = clouds[k].est_y - o.me().y, d0 = ilen(dx0, dy0);
				i64 align0 = (d0 > 200) ? ((dx0 * pl.act0.ax + dy0 * pl.act0.ay) / d0) : 0;
				i64 watch_r = (align0 > 250) ? 9800 : 7800;
				if (clouds[k].ready_t <= 6 && d0 < watch_r &&
					!wall_between(field.cur().live, o.me().x, o.me().y, clouds[k].est_x, clouds[k].est_y)) {
					armed_watch = true; ++armed_watch_cnt;
				}
			}
			bool late_d = (o.t >= cf.col_start - 65);
			int end_i = imin(HORIZON, int(cf.dash_pre + cf.dash_t));
			if (pl.dash_melee_h >= 1) end_i = imin(end_i, pl.dash_melee_h + int(cf.slash_pre));
			i64 lx = my_x[end_i], ly = my_y[end_i];
			const WaveData& lwd = field.wave_at(o.t + end_i);
			int land_pdist = lwd.pit_dist[field.cell_of(lx, ly)];

			bool is_escape_dash = false;
			i64 near_arm_d0 = INF_L, near_arm_dl = INF_L;
			for (int k = 0; k < o.n; ++k) {
				if (!clouds[k].valid || clouds[k].invisible || clouds[k].ready_t > end_i) continue;
				i64 d0k = dist_mm(o.me().x, o.me().y, clouds[k].est_x, clouds[k].est_y);
				if (d0k < near_arm_d0) {
					near_arm_d0 = d0k;
					near_arm_dl = dist_mm(lx, ly, clouds[k].br[0].x[end_i], clouds[k].br[0].y[end_i]);
				}
			}
			if (near_arm_d0 >= 2500 && near_arm_d0 < 4500 && near_arm_dl >= near_arm_d0 + 850) is_escape_dash = true;

			bool is_gap_dash = (alive_e >= 2 && point_in_pit(cf, M, (my_x[0] + lx) / 2, (my_y[0] + ly) / 2, o.t + 2));
			bool is_pit_kick_dash = (kicked_pit && best_kick_pit_p >= 0.48);
			double dcost = armed_watch ? ((is_escape_dash || is_pit_kick_dash) ? 1.85 : (is_gap_dash ? 2.40 : (alive_e >= 2 ? P_DASH_FFA : P_DASH_1V1))) : ((alive_e == 1 || late_d || is_gap_dash) ? 0.65 : 1.95);
			if (!armed_watch && o.my_dart().st == D_HAND && target_k >= 0 && clouds[target_k].valid && clouds[target_k].ready_t >= 3) {
				dcost = 0.70;
			} else if (armed_watch && armed_watch_cnt == 1 && o.my_dart().st == D_HAND && target_k >= 0 &&
						clouds[target_k].valid && clouds[target_k].ready_t >= 4) {
				dcost = 1.45;
			}
			if (alive_e >= 2 && armed_watch && o.my_dart().st != D_HAND && !is_escape_dash && !is_gap_dash) dcost += 3.8;
			if (o.t < cf.col_start - 60 && armed_watch && !is_escape_dash && !is_gap_dash && best_slash_val < 12.0 && !kicked_pit) dcost += 1.8;
			if (dist_mm(my_x[0], my_y[0], lx, ly) < 1600 && best_slash_val < 12.0 && !kicked_pit) dcost += 5.5;
			bool dash_sl_ex = (best_slash_val >= 14.0 && best_slash_ph >= 0.55 && slashed_who >= 0 &&
								(clouds[slashed_who].ready_t >= 2 || clouds[slashed_who].occupied ||
								(best_slash_ph >= 0.68 && slash_kill_h <= int(cf.delay) + 1) ||
								clouds[slashed_who].br[0].locked[imin(CLOUD_H, imax(0, end_i - 1))]));
			int excl_k = dash_sl_ex ? slashed_who : ((kicked_pit || kicked_stun_ok) ? kicked_who : -1);
			if (pl.dash_melee_h < 1) {
				double le_w = is_escape_dash ? 0.25 : (alive_e >= 2 ? 0.70 : 0.58);
				dcost += lock_exposure(gi, o, clouds, lx, ly, end_i, int(cf.dash_post + 1), excl_k) * le_w;
				if (!is_gap_dash && !is_escape_dash) {
					for (int k = 0; k < o.n; ++k) {
						if (!clouds[k].valid || clouds[k].invisible || clouds[k].br[0].locked[1]) continue;
						i64 dk0 = dist_mm(o.me().x, o.me().y, clouds[k].br[0].x[1], clouds[k].br[0].y[1]);
						if (dk0 <= cf.kick_reach + 260 && !wall_between(field.cur().live, o.me().x, o.me().y, clouds[k].br[0].x[1], clouds[k].br[0].y[1])) {
							dcost += (alive_e == 1 ? 34.0 : 22.0);
						}
					}
				}
			}
			for (int k = 0; k < o.n; ++k) {
				if (!clouds[k].valid || clouds[k].invisible || k == excl_k) continue;
				i64 ex_l = clouds[k].br[0].x[end_i], ey_l = clouds[k].br[0].y[end_i];
				i64 dl = dist_mm(lx, ly, ex_l, ey_l);
				i64 dx0 = clouds[k].est_x - o.me().x, dy0 = clouds[k].est_y - o.me().y, d0 = ilen(dx0, dy0);
				bool clr_l = !wall_between(lwd.live, lx, ly, ex_l, ey_l);
				if (clouds[k].ready_t <= end_i + 1) {
					double d_scale = (dl < d0 - 200) ? 1.0 : ((dl >= d0 + 850) ? 0.12 : 0.40);
					if (!armed_watch && dl < 4600 && clr_l) dcost += 4.5 * d_scale;
					if (!is_gap_dash && clr_l && d0 > 500 && d0 < (alive_e == 1 ? 8500 : 5800) && dl < (alive_e == 1 ? 4650 : 3800) && best_slash_val < 12.0) {
						i64 align = (dx0 * pl.act0.ax + dy0 * pl.act0.ay) / imax(i64(1), d0);
						if (align > 420) dcost += 11.0 * double(align - 400) / 600.0;
					}
					if (!is_gap_dash && dl < (alive_e == 1 ? 4600 : 3900) && clr_l) {
						double close_p = (dl < 2400 && best_slash_val < 12.0) ? 28.0
										 : ((dl < 2700) ? 19.0
										 : ((dl < 3800) ? (9.5 + 8.5 * double(3800 - dl) / 1100.0)
										 : (best_slash_val < 12.0 && dl < d0 - 250 ? 9.5 * double(4600 - dl) / 800.0 : 0.0)));
						dcost += close_p * d_scale;
					}
				} else if (!clouds[k].br[0].locked[end_i] && clr_l) {
					bool e_fast_k = (alive_e == 1 && (clouds[k].est_st == S_DASH || clouds[k].est_cd <= 1));
					i64 kick_dl = (alive_e == 1) ? (e_fast_k ? 3500 : 2550) : 2100;
					if (dl < kick_dl) {
						double u_k = (dl < 2100) ? 1.0 : double(kick_dl - dl) / double(kick_dl - 2100);
						dcost += ((land_pdist <= 5) ? 22.0 : 13.5) * u_k;
						if ((clouds[k].est_dart.st == D_BACK || clouds[k].est_dart.st == D_CALL) && clouds[k].ready_t <= end_i + 6)
							dcost += 15.0 * u_k;
					}
				}
			}
			score -= dcost;
		} else if (pl.act0.act == A_RECALL || cont_recall) {
			double d_m = double(dist_mm(o.me().x, o.me().y, o.my_dart().x, o.my_dart().y)) / 1000.0;
			double rb = (alive_e == 1 ? 0.85 : 0.60) + 0.50 * std::min(6.0, d_m);
			if (cont_recall) rb += 0.55 * double(cf.recall_pre - o.me().timer);
			int rem_rec = cont_recall ? int(o.me().timer) : int(cf.recall_pre);
			rb -= lock_exposure(gi, o, clouds, o.me().x, o.me().y, 0, 3) * (alive_e >= 2 ? 0.48 : 0.30);
			for (int k = 0; k < o.n; ++k) {
				if (!clouds[k].valid || clouds[k].invisible) continue;
				i64 d_me = dist_mm(clouds[k].est_x, clouds[k].est_y, o.me().x, o.me().y);
				bool clr_me = !wall_between(field.cur().live, clouds[k].est_x, clouds[k].est_y, o.me().x, o.me().y);
				if (clr_me && !clouds[k].br[0].locked[0]) {
					if (clouds[k].est_st == S_DASH && d_me < 4300) rb -= 48.0;
					else if (d_me < 2750) rb -= 12.0 + 30.0 * double(2750 - d_me) / 2750.0;
					else if (alive_e == 1 && clouds[k].est_cd <= 1 && d_me < 3950 && !clouds[k].occupied) rb -= 22.0 * double(3950 - d_me) / 3950.0;
				}
				if (clouds[k].ready_t > rem_rec) continue;
				i64 danger_r = (alive_e >= 2) ? 5500 : ((clouds[k].est_cd <= 1) ? 4500 : 4150);
				if (d_me <= danger_r && clr_me) {
					double base_p = clouds[k].occupied ? (alive_e >= 2 ? 15.0 : 12.0) : (d_me <= 3600 ? 34.0 : 24.0);
					rb -= base_p * double(danger_r + 400 - d_me) / double(danger_r + 400);
				} else if (d_me < 6500 && clr_me && !clouds[k].occupied) {
					rb -= (alive_e >= 2 ? 5.5 : 1.5) * double(6500 - d_me) / 2000.0;
				}
				i64 d_ed = dist_mm(clouds[k].est_x, clouds[k].est_y, o.my_dart().x, o.my_dart().y);
				i64 camp_r = cf.slash_reach + imin(rem_rec, 5) * 155;
				if (d_ed < camp_r && !wall_between(field.cur().live, clouds[k].est_x, clouds[k].est_y, o.my_dart().x, o.my_dart().y)) {
					rb -= (opp_blk_call[k] >= 1 ? 12.0 : 7.5) * double(camp_r - d_ed) / double(camp_r);
				}
			}
			score += rb;
		}

		if (pl.act0.act == A_NONE && pl.delay_melee_h < 0 && pl.delay_throw_h < 0 && H >= 4) {
			i64 dx4 = my_x[4] - my_x[0], dy4 = my_y[4] - my_y[0];
			i64 t_old = imax(i64(0), o.t - cf.delay);
			i64 ovx4 = (hist_t[t_old % HIST_LEN] == t_old) ? (hist_p[t_old % HIST_LEN].vx * 4) : 0;
			i64 ovy4 = (hist_t[t_old % HIST_LEN] == t_old) ? (hist_p[t_old % HIST_LEN].vy * 4) : 0;
			double best_lat = 0.0, best_brk = 0.0;
			int rt_lim = (o.my_dart().st != D_HAND) ? 3 : 2;
			int c0_gr = field.cell_of(my_x[0], my_y[0]);
			bool me_in_grass0 = (o.me().expose == 0 && !dart_flying(o.my_dart().st) && o.my_dart().st != D_RISE &&
								 field.cur().live.at(c0_gr % field.W, c0_gr / field.W) == C_GRASS);
			for (int k = 0; k < o.n; ++k) {
				if (!clouds[k].valid || clouds[k].ready_t > rt_lim) continue;
				if (alive_e != 1 && clouds[k].invisible) continue;
				if (is_melee_rusher(k, o.t, alive_e)) continue;
				i64 ex_l = (clouds[k].invisible && clouds[k].n_grass > 2) ? clouds[k].gr_x[2] : clouds[k].est_x;
				i64 ey_l = (clouds[k].invisible && clouds[k].n_grass > 2) ? clouds[k].gr_y[2] : clouds[k].est_y;
				i64 rx = ex_l - my_x[0], ry = ey_l - my_y[0], rl = ilen(rx, ry);
				if (rl < 800 || rl > 7300) continue;
				if (alive_e >= 2 && me_in_grass0 && rl > cf.see_r + 240) continue;
				double lat_s = 1.0;
				if (wall_between(field.cur().live, my_x[0], my_y[0], ex_l, ey_l)) {
					if (alive_e != 1 || rl > 5400) continue;
					lat_s = 0.55;
				} else if (clouds[k].invisible) {
					lat_s = 0.72;
				}
				double lat = std::abs(double(dx4 * (-ry) + dy4 * rx)) / double(rl) * lat_s;
				best_lat = std::max(best_lat, lat);
				if (rl < 5400) {
					double dev = std::abs(double((dx4 - ovx4) * (-ry) + (dy4 - ovy4) * rx)) / double(rl) * lat_s;
					best_brk = std::max(best_brk, dev);
				}
			}
			double unarm_bm = (o.my_dart().st != D_HAND) ? 1.35 : 1.0;
			if (best_lat > 0.0) score += std::min(1.0, best_lat / 1000.0) * (alive_e == 1 ? P_LAT_1V1 : 1.85);
			if (best_brk > 0.0) score += std::min(1.0, best_brk / 1100.0) * (alive_e == 1 ? P_BRK_1V1 : 1.15) * unarm_bm;
		}

		int mid_i = 5;
		double st_end = eval_state(gi, o, clouds, me.x, me.y, o.t + H, md.st, md.x, md.y, target_k, alive_e);
		double end_live = (sole_k >= 0) ? std::max(0.22, 1.0 - 0.78 * opp_kill_p[sole_k]) : 1.0;
		if (alive_e == 1) {
			double st3 = eval_state(gi, o, clouds, my_x[3], my_y[3], o.t + 3, my_dst[3], my_dx[3], my_dy[3], target_k, alive_e);
			double st7 = eval_state(gi, o, clouds, my_x[7], my_y[7], o.t + 7, my_dst[7], my_dx[7], my_dy[7], target_k, alive_e);
			score += (0.20 * st3 + 0.40 * st7 + 0.40 * st_end) * end_live;
		} else {
			double st_mid = eval_state(gi, o, clouds, my_x[mid_i], my_y[mid_i], o.t + mid_i, my_dst[mid_i], my_dx[mid_i], my_dy[mid_i], target_k, alive_e);
			score += (0.65 * st_end + 0.35 * st_mid) * end_live;
		}
		if (nn_ffa.active && alive_e >= 2 && P_VFFA > 0.0) {
			score += P_VFFA * eval_val_leaf(gi, o, clouds, me.x, me.y, md.st, md.x, md.y, me.cd, me.expose, H);
		} else if (nn_duel.active && alive_e == 1 && sole_k >= 0 && clouds[sole_k].valid) {
			double vd_w = (cf.mode == M_FFA) ? P_VDUEL_2P : P_VDUEL;
			if (vd_w > 0.0) score += vd_w * eval_duel_leaf(gi, o, clouds, sole_k, me.x, me.y, md.st, md.x, md.y, me.cd, me.expose, H) * end_live;
		}

		if (pl.act0.act == A_NONE && pl.delay_melee_h < 0 && pl.delay_throw_h < 0 && o.me().st == S_FREE) {
			if ((pl.act0.mx || pl.act0.my) && dist_mm(my_x[0], my_y[0], my_x[2], my_y[2]) < 70) score -= 0.8;
			if ((alive_e == 1) && sole_k >= 0 && clouds[sole_k].valid && clouds[sole_k].ready_t <= 2 &&
				dist_mm(my_x[0], my_y[0], clouds[sole_k].est_x, clouds[sole_k].est_y) < 5600 &&
				dist_mm(my_x[0], my_y[0], my_x[3], my_y[3]) < 140) {
				score -= 1.35;
			}
		}
		return score;
	}

	Action plan_step_act(const GameInfo& gi, const Plan& pl, const Game& g, int seat, int h) const {
		const Config& cf = gi.cfg;
		const Player& P = g.p[seat];
		const Dart& D = g.d[seat];
		if (h == 0) return pl.act0;
		Action a;
		i64 mx = (pl.turn_h >= 0 && h >= pl.turn_h) ? pl.mv2x : pl.mv1x;
		i64 my = (pl.turn_h >= 0 && h >= pl.turn_h) ? pl.mv2y : pl.mv1y;
		if (pl.half_speed && h < 4) { mx /= 2; my /= 2; }
		if (pl.delay_melee_h >= 1 && h == pl.delay_melee_h && P.st == S_FREE) {
			a.act = A_MELEE; a.ax = pl.dm_ax; a.ay = pl.dm_ay; mx = my = 0;
		} else if (pl.delay_melee_h >= 1 && h >= pl.dm_stop_h && h < pl.delay_melee_h) {
			mx = my = 0;
		} else if (pl.delay_throw_h >= 1 && h == pl.delay_throw_h && P.st == S_FREE && D.st == D_HAND) {
			a.act = A_THROW; a.ax = pl.dt_ax; a.ay = pl.dt_ay;
		} else if (pl.dash_melee_h >= 1 && h == pl.dash_melee_h && P.st == S_DASH &&
					P.timer > cf.dash_post && P.timer <= cf.dash_t + cf.dash_post) {
			a.act = A_MELEE; a.ax = pl.dm_ax; a.ay = pl.dm_ay;
		} else if (P.st == S_RECALL && pl.act0.act == A_RECALL) {
			a.act = A_RECALL; mx = my = 0;
		}
		if (a.act == A_NONE && P.st == S_FREE && (mx || my)) {
			safe_step_dir(cf, gi.M(), field.wave_at(g.t), P.x, P.y, g.t, mx, my);
		}
		a.mx = mx; a.my = my;
		return a;
	}

	Action enemy_sim_act(const GameInfo& gi, const Game& g, int ek, int me_seat, int rp,
						 const Player& me_seen, const Dart& md_seen, const EnemyCloud& ec) const {
		const Config& cf = gi.cfg;
		const Player& E = g.p[ek];
		const Dart& ED = g.d[ek];
		const WaveData& wd = field.wave_at(g.t);
		Action a;
		if (!E.alive) return a;
		const bool ffa_sim = (g.alive_count() >= 3);

		const Dart& md_now = g.d[me_seat];
		bool see_dart = ffa_sim
			? (dart_flying(md_now.st) && (me_seen.st == S_THROW || dart_flying(md_seen.st) || md_now.age >= cf.delay))
			: ((md_now.st == D_OUT && md_now.age >= cf.delay) || (dart_flying(md_now.st) && dart_flying(md_seen.st)));
		if (see_dart && E.st == S_FREE) {
			i64 spd = dart_step_len(cf, md_now);
			i64 dvx = 0, dvy = 0;
			if (md_now.st == D_OUT) { dvx = rdiv(md_now.vx * spd, UNIT); dvy = rdiv(md_now.vy * spd, UNIT); }
			else if (spd > 0) {
				i64 gx = g.p[me_seat].x - md_now.x, gy = g.p[me_seat].y - md_now.y, gl = ilen(gx, gy);
				if (gl > 0) { dvx = rdiv(gx * spd, gl); dvy = rdiv(gy * spd, gl); }
			}
			i64 nx1 = md_now.x + dvx, ny1 = md_now.y + dvy;
			i64 nx2 = nx1 + dvx, ny2 = ny1 + dvy;
			double d_path = seg_dist_origin(md_now.x - E.x, md_now.y - E.y, nx2 - E.x, ny2 - E.y);
			if (d_path <= double(cf.body_r + cf.dart_r + 220)) {
				bool do_blk = (ED.st == D_HAND && cf.block && (rp == 0 || opp_blk_out[ek] >= 1));
				if (do_blk && dist_mm(E.x, E.y, nx1, ny1) <= cf.slash_reach - 10 && !wall_between(wd.live, E.x, E.y, nx1, ny1)) {
					a.act = A_MELEE;
					if (scale_to(nx1 - E.x, ny1 - E.y, 1000, a.ax, a.ay)) return a;
				}
				i64 px = -dvy, py = dvx, ux = 0, uy = 0;
				if (scale_to(px, py, 1000, ux, uy)) {
					i64 x1 = E.x + rdiv(ux * cf.run_v, 1000), y1 = E.y + rdiv(uy * cf.run_v, 1000);
					i64 x2 = E.x - rdiv(ux * cf.run_v, 1000), y2 = E.y - rdiv(uy * cf.run_v, 1000);
					bool ok1 = !point_in_pit(cf, gi.M(), x1, y1, g.t) && !circle_hits_wall(wd.live, cf.body_r, x1, y1);
					bool ok2 = !point_in_pit(cf, gi.M(), x2, y2, g.t) && !circle_hits_wall(wd.live, cf.body_r, x2, y2);
					double dp1 = seg_dist_origin(md_now.x - x1, md_now.y - y1, nx2 - x1, ny2 - y1);
					double dp2 = seg_dist_origin(md_now.x - x2, md_now.y - y2, nx2 - x2, ny2 - y2);
					if (ok1 && (!ok2 || dp1 >= dp2)) { a.mx = ux; a.my = uy; }
					else if (ok2) { a.mx = -ux; a.my = -uy; }
					if (a.mx || a.my) return a;
				}
			}
		}

		i64 dx = me_seen.x - E.x, dy = me_seen.y - E.y, d = ilen(dx, dy);
		bool clr = !wall_between(wd.live, E.x, E.y, me_seen.x, me_seen.y);

		if (E.st == S_DASH && cf.dash_slash && E.timer > cf.dash_post && E.timer <= cf.dash_t + cf.dash_post) {
			i64 reach = (ED.st == D_HAND) ? cf.slash_reach : cf.kick_reach;
			if (clr && d <= reach + 220 && scale_to(dx, dy, 1000, a.ax, a.ay)) { a.act = A_MELEE; return a; }
			return a;
		}
		if (E.st != S_FREE) return a;

		if (rp == 1 || rp == 3) {
			if (ED.st == D_HAND && clr) {
				if (d <= cf.slash_reach + 160 && scale_to(dx, dy, 1000, a.ax, a.ay)) { a.act = A_MELEE; return a; }
				i64 thr_lim = ffa_sim ? 4800 : 3400;
				if (d <= thr_lim) {
					i64 flt = ffa_sim ? imin(i64(9), cf.delay + 1 + d / 840) : imin(i64(4), imax(i64(1), d / 1300));
					if (rp == 3) flt = flt / 2;
					i64 tx = me_seen.x + me_seen.vx * flt, ty = me_seen.y + me_seen.vy * flt;
					if (ffa_sim && wall_between(wd.live, E.x, E.y, tx, ty)) { tx = me_seen.x + me_seen.vx * (flt / 2); ty = me_seen.y + me_seen.vy * (flt / 2); }
					if (scale_to(tx - E.x, ty - E.y, 1000, a.ax, a.ay)) { a.act = A_THROW; return a; }
				}
			} else if (ED.st != D_HAND && clr && d <= cf.kick_reach + 180 && scale_to(dx, dy, 1000, a.ax, a.ay)) {
				a.act = A_MELEE; return a;
			}
		} else if (rp == 2 && ffa_sim) {
			if (E.cd == 0 && clr && d >= 1450 && d <= 4550 &&
				(ED.st == D_HAND || wd.pit_dist[field.cell_of(me_seen.x, me_seen.y)] <= 6)) {
				i64 tx = me_seen.x + me_seen.vx * 2, ty = me_seen.y + me_seen.vy * 2;
				if (scale_to(tx - E.x, ty - E.y, 1000, a.ax, a.ay)) { a.act = A_DASH; return a; }
			}
			if (ED.st == D_HAND && clr && d <= cf.slash_reach + 160 && scale_to(dx, dy, 1000, a.ax, a.ay)) { a.act = A_MELEE; return a; }
			if (ED.st != D_HAND && clr && d <= cf.kick_reach + 180 && scale_to(dx, dy, 1000, a.ax, a.ay)) { a.act = A_MELEE; return a; }
		} else if (rp == 0 && ED.st == D_HAND && clr && d <= cf.slash_reach + 60 && scale_to(dx, dy, 1000, a.ax, a.ay)) {
			a.act = A_MELEE; return a;
		}

		i64 mx = 0, my = 0;
		if (ED.st == D_GROUND && dist_mm(E.x, E.y, ED.x, ED.y) < 3500) {
			scale_to(ED.x - E.x, ED.y - E.y, 1000, mx, my);
		} else if (ec.n_br > 0) {
			int bm = ffa_sim ? ec.best_m : 0;
			scale_to(ec.br[bm].x[imin(CLOUD_H, 4)] - E.x, ec.br[bm].y[imin(CLOUD_H, 4)] - E.y, 1000, mx, my);
		} else {
			scale_to(dx, dy, 1000, mx, my);
		}
		if (mx || my) safe_step_dir(cf, gi.M(), wd, E.x, E.y, g.t, mx, my);
		a.mx = mx; a.my = my;
		return a;
	}

	int verify_close_with_game(const GameInfo& gi, const Obs& o, const EnemyCloud* clouds,
								 const Plan* plans, int n_plans, int target_k, int alive_e,
								 const std::chrono::steady_clock::time_point& wall_t0) const {
		const Config& cf = gi.cfg;
		if (n_plans < 2 || alive_e <= 0 || cf.mode == M_TEAM || o.t < cf.delay) return 0;
		const Player& me = o.me();
		const Dart& md = o.my_dart();

		int vis_e[MAXP], n_ve = 0;
		bool close_trigger = false;
		const bool wide_1v1 = (alive_e == 1);
		for (int k = 0; k < o.n; ++k) {
			if (k == o.seat || is_mate(gi, k) || !clouds[k].valid || clouds[k].invisible || !o.p[k].vis) continue;
			vis_e[n_ve++] = k;
			i64 d_me_e = dist_mm(me.x, me.y, clouds[k].est_x, clouds[k].est_y);
			if (d_me_e <= (wide_1v1 ? 4900 : 3500)
				|| (dart_flying(o.d[k].st) && dist_mm(me.x, me.y, clouds[k].est_dart.x, clouds[k].est_dart.y) <= (wide_1v1 ? 6200 : 5000))
				|| (o.p[k].st != S_FREE && d_me_e <= (wide_1v1 ? 5600 : 4500))
				|| (wide_1v1 && dart_flying(md.st) && dist_mm(md.x, md.y, clouds[k].est_x, clouds[k].est_y) <= 5000)) {
				close_trigger = true;
			}
		}
		if (!close_trigger || n_ve == 0) return 0;
		double wms0 = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wall_t0).count();
		if (wms0 >= 25.0) return 0;

		const int max_nc = wide_1v1 ? 12 : 10;
		int cidx[16], nc = 0;
		bool used_i[620] = {};
		auto push_cand = [&](int idx) {
			if (idx < 0 || idx >= n_plans || used_i[idx] || nc >= max_nc) return;
			used_i[idx] = true;
			cidx[nc++] = idx;
		};
		push_cand(0);
		double top_sc = plans[0].score;
		if (!wide_1v1) {
			auto plan_fam = [](const Plan& p) -> int {
				if (p.act0.act == A_RECALL) return 5;
				if (p.act0.act == A_DASH) return (p.dash_melee_h >= 1) ? 4 : 3;
				if (p.act0.act == A_MELEE || p.delay_melee_h >= 1) return 2;
				if (p.act0.act == A_THROW || p.delay_throw_h >= 1) return 1;
				return 0;
			};
			bool fam_got[6] = {};
			fam_got[plan_fam(plans[0])] = true;
			for (int i = 1; i < n_plans && nc < max_nc; ++i) {
				if (plans[i].score < top_sc - 26.0) break;
				int fm = plan_fam(plans[i]);
				if (!fam_got[fm]) { fam_got[fm] = true; push_cand(i); }
			}
		}
		for (int i = 1; i < n_plans && nc < max_nc; ++i) {
			if (plans[i].score < top_sc - (wide_1v1 ? 26.0 : 22.0)) break;
			if (used_i[i]) continue;
			const Plan& pi = plans[i];
			bool dup = false;
			for (int j = 0; j < nc; ++j) {
				const Plan& pj = plans[cidx[j]];
				if (pi.act0.act == pj.act0.act && pi.delay_melee_h == pj.delay_melee_h &&
					pi.delay_throw_h == pj.delay_throw_h && pi.dash_melee_h == pj.dash_melee_h) {
					i64 vx1 = (pi.act0.act == A_NONE) ? pi.act0.mx : pi.act0.ax;
					i64 vy1 = (pi.act0.act == A_NONE) ? pi.act0.my : pi.act0.ay;
					i64 vx2 = (pj.act0.act == A_NONE) ? pj.act0.mx : pj.act0.ax;
					i64 vy2 = (pj.act0.act == A_NONE) ? pj.act0.my : pj.act0.ay;
					if ((vx1 == 0 && vy1 == 0 && vx2 == 0 && vy2 == 0) || (vx1 * vx2 + vy1 * vy2 > 750000)) {
						dup = true; break;
					}
				}
			}
			if (!dup) push_cand(i);
		}
		if (nc < 2) return 0;

		int e_focus[MAXP];
		for (int i = 0; i < n_ve; ++i) {
			int k = vis_e[i], ft = o.seat;
			if (alive_e >= 2 && clouds[k].occupied) {
				i64 bd = dist_mm(clouds[k].est_x, clouds[k].est_y, me.x, me.y);
				for (int j = 0; j < n_ve; ++j) {
					int q = vis_e[j];
					if (q == k) continue;
					i64 dq = dist_mm(clouds[k].est_x, clouds[k].est_y, clouds[q].est_x, clouds[q].est_y);
					if (dq < bd) { bd = dq; ft = q; }
				}
			}
			e_focus[k] = ft;
		}

		const i64 t_obs = imax(i64(0), o.t - cf.delay);
		if (hist_t[t_obs % HIST_LEN] != t_obs) return 0;
		Game g0(gi, o);
		g0.t = t_obs; g0.record = false; g0.over = false;
		g0.p[o.seat] = hist_p[t_obs % HIST_LEN];
		g0.p[o.seat].px = g0.p[o.seat].x; g0.p[o.seat].py = g0.p[o.seat].y; g0.p[o.seat].unknown = 0;
		g0.d[o.seat] = hist_d[t_obs % HIST_LEN];
		for (int i = 0; i < n_ve; ++i) {
			int k = vis_e[i];
			g0.p[k] = o.p[k]; g0.p[k].px = o.p[k].x; g0.p[k].py = o.p[k].y; g0.p[k].unknown = 0;
			g0.d[k] = o.d[k];
		}
		g0.LM();

		bool blind_dash_ok = false;
		if (!wide_1v1) {
			for (int i = 0; i < n_ve; ++i) {
				int k = vis_e[i];
				if (o.p[k].st == S_FREE && o.p[k].cd == 0 && !clouds[k].occupied &&
					dist_mm(me.x, me.y, o.p[k].x, o.p[k].y) <= 4900) { blind_dash_ok = true; break; }
			}
		}
		const int n_ws = wide_1v1 ? 2 : (blind_dash_ok ? 5 : 4);
		const double w_prior[5] = {
			wide_1v1 ? 0.68 : (blind_dash_ok ? 0.44 : 0.50),
			wide_1v1 ? 0.32 : (blind_dash_ok ? 0.16 : 0.18),
			blind_dash_ok ? 0.15 : 0.17,
			blind_dash_ok ? 0.14 : 0.15,
			0.11
		};
		Game worlds[5];
		double ww[5] = {0.0, 0.0, 0.0, 0.0, 0.0};
		int nw = 0;
		for (int ws = 0; ws < n_ws; ++ws) {
			Game gw = g0;
			for (i64 s = t_obs; s < o.t && !gw.over; ++s) {
				Action acts[MAXP];
				acts[o.seat] = (hist_t[s % HIST_LEN] == s) ? hist_act[s % HIST_LEN] : Action();
				i64 s_obs = imax(i64(0), s - cf.delay);
				const Player& mp_s = (hist_t[s_obs % HIST_LEN] == s_obs) ? hist_p[s_obs % HIST_LEN] : me;
				const Dart& md_s = (hist_t[s_obs % HIST_LEN] == s_obs) ? hist_d[s_obs % HIST_LEN] : md;
				int w_rp = wide_1v1 ? ws : ((ws == 0) ? 0 : ((ws == 1) ? 1 : ((ws == 2) ? (s >= t_obs + 1 ? 1 : 0) : ((ws == 3) ? (s >= t_obs + 2 ? 3 : 0) : (s == t_obs + 1 ? 2 : 0)))));
				for (int i = 0; i < n_ve; ++i) {
					int k = vis_e[i], ft = e_focus[k];
					if (ft == o.seat) acts[k] = enemy_sim_act(gi, gw, k, o.seat, w_rp, mp_s, md_s, clouds[k]);
					else acts[k] = enemy_sim_act(gi, gw, k, ft, w_rp, gw.p[ft], gw.d[ft], clouds[k]);
				}
				gw.step(acts);
			}
			if (!gw.p[o.seat].alive || gw.p[o.seat].st != me.st || gw.d[o.seat].st != md.st ||
				dist_mm(gw.p[o.seat].x, gw.p[o.seat].y, me.x, me.y) > 110) continue;
			gw.p[o.seat] = me; gw.p[o.seat].px = me.x; gw.p[o.seat].py = me.y; gw.p[o.seat].unknown = 0;
			gw.d[o.seat] = md;
			gw.over = false;
			bool merged = false;
			for (int j = 0; j < nw; ++j) {
				bool same_all = true;
				for (int i = 0; i < n_ve; ++i) {
					int k = vis_e[i];
					if (worlds[j].p[k].st != gw.p[k].st || worlds[j].d[k].st != gw.d[k].st ||
						dist_mm(worlds[j].p[k].x, worlds[j].p[k].y, gw.p[k].x, gw.p[k].y) > 95 ||
						dist_mm(worlds[j].d[k].x, worlds[j].d[k].y, gw.d[k].x, gw.d[k].y) > 95) {
						same_all = false; break;
					}
				}
				if (same_all) { ww[j] += w_prior[ws]; merged = true; break; }
			}
			if (!merged) { worlds[nw] = gw; ww[nw] = w_prior[ws]; ++nw; }
		}
		if (nw == 0) {
			Game gf = g0;
			gf.t = o.t;
			gf.p[o.seat] = me; gf.p[o.seat].px = me.x; gf.p[o.seat].py = me.y; gf.p[o.seat].unknown = 0;
			gf.d[o.seat] = md;
			for (int i = 0; i < n_ve; ++i) {
				int k = vis_e[i];
				gf.p[k].x = clouds[k].est_x; gf.p[k].y = clouds[k].est_y;
				gf.p[k].px = clouds[k].est_x; gf.p[k].py = clouds[k].est_y;
				gf.p[k].st = clouds[k].est_st; gf.p[k].timer = clouds[k].est_timer; gf.p[k].cd = clouds[k].est_cd;
				gf.d[k] = clouds[k].est_dart;
			}
			gf.LM();
			worlds[0] = gf; ww[0] = 1.0; nw = 1;
		} else {
			double ws_tot = 0.0;
			for (int j = 0; j < nw; ++j) ws_tot += ww[j];
			for (int j = 0; j < nw; ++j) ww[j] /= ws_tot;
		}

		bool any_dash_threat = false;
		if (!wide_1v1) {
			for (int i = 0; i < n_ve; ++i) {
				int k = vis_e[i];
				if (clouds[k].est_cd == 0 && !clouds[k].occupied && dist_mm(me.x, me.y, clouds[k].est_x, clouds[k].est_y) <= 4600) {
					any_dash_threat = true; break;
				}
			}
		}
		const int n_rp = (!wide_1v1 && any_dash_threat) ? 3 : 2;
		const double rp_w[3] = {wide_1v1 ? 0.65 : (any_dash_threat ? 0.52 : 0.58), wide_1v1 ? 0.35 : (any_dash_threat ? 0.34 : 0.42), 0.14};
		const int H_G = wide_1v1 ? 5 : 7;
		double g_score[16];
		for (int ci = 0; ci < nc; ++ci) g_score[ci] = 0.0;

		for (int ci = 0; ci < nc; ++ci) {
			double wms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wall_t0).count();
			if (wms >= 28.0) return 0;
			const Plan& pl = plans[cidx[ci]];
			double exp_v = 0.0;
			for (int wi = 0; wi < nw; ++wi) {
				for (int rp = 0; rp < n_rp; ++rp) {
					Game g = worlds[wi];
					Player sim_me[10];
					Dart sim_md[10];
					bool got_stun = false, opp_stun = false, did_blk = false, got_blk = false;
					double rv = 0.0;
					bool me_died = false;
					for (int h = 0; h < H_G && !g.over; ++h) {
						sim_me[h] = g.p[o.seat];
						sim_md[h] = g.d[o.seat];
						i64 t_seen = g.t - cf.delay;
						const Player& mp_seen = (t_seen < o.t)
												? ((hist_t[imax(i64(0), t_seen) % HIST_LEN] == imax(i64(0), t_seen)) ? hist_p[imax(i64(0), t_seen) % HIST_LEN] : me)
												: sim_me[h - int(cf.delay)];
						const Dart& md_seen = (t_seen < o.t)
											 ? ((hist_t[imax(i64(0), t_seen) % HIST_LEN] == imax(i64(0), t_seen)) ? hist_d[imax(i64(0), t_seen) % HIST_LEN] : md)
											 : sim_md[h - int(cf.delay)];
						i64 prev_me_st = g.p[o.seat].st, prev_me_blk = g.p[o.seat].n_block;
						i64 prev_en_st[MAXP], prev_en_blk[MAXP], prev_en_alive[MAXP];
						Action acts[MAXP];
						acts[o.seat] = plan_step_act(gi, pl, g, o.seat, h);
						for (int i = 0; i < n_ve; ++i) {
							int k = vis_e[i];
							prev_en_st[k] = g.p[k].st; prev_en_blk[k] = g.p[k].n_block; prev_en_alive[k] = g.p[k].alive;
							if (!g.p[k].alive) continue;
							int ft = e_focus[k];
							int rpu = (rp == 2) ? (h == 0 ? 2 : 0) : (h <= 1 ? rp : 0);
							if (ft == o.seat) acts[k] = enemy_sim_act(gi, g, k, o.seat, rpu, mp_seen, md_seen, clouds[k]);
							else acts[k] = enemy_sim_act(gi, g, k, ft, rpu, g.p[ft], g.d[ft], clouds[k]);
						}
						g.step(acts);

						if (g.p[o.seat].st == S_STUN && prev_me_st != S_STUN) got_stun = true;
						if (g.p[o.seat].n_block > prev_me_blk) did_blk = true;
						int my_kills_h = 0;
						for (int i = 0; i < n_ve; ++i) {
							int k = vis_e[i];
							if (!prev_en_alive[k]) continue;
							if (g.p[k].st == S_STUN && prev_en_st[k] != S_STUN && g.p[k].kicked_by == o.seat) opp_stun = true;
							if (g.p[k].n_block > prev_en_blk[k]) got_blk = true;
							if (!g.p[k].alive && (alive_e == 1 || g.p[k].killer == o.seat)) ++my_kills_h;
						}
						bool me_dead = !g.p[o.seat].alive;
						if (alive_e == 1) {
							if (me_dead && my_kills_h > 0) { rv = -22.0; me_died = true; break; }
							if (me_dead) { rv = -135.0 + 2.0 * double(h); me_died = true; break; }
							if (my_kills_h > 0) { rv = 32.0 - 1.0 * double(h); me_died = true; break; }
						} else {
							if (my_kills_h > 0) rv += (32.0 - 0.8 * double(h)) * double(my_kills_h);
							if (me_dead) { rv -= (152.0 - 1.8 * double(h)); me_died = true; break; }
						}
					}
					if (!me_died) {
						const Player& gm = g.p[o.seat];
						const Dart& gd = g.d[o.seat];
						bool me_pit_stun = (gm.st == S_STUN && gm.timer > 0 &&
											field.stun_slides_into_pit(cf, g.t, gm.x, gm.y, gm.vx, gm.vy, gm.timer));
						int opp_pit_kills = 0;
						for (int i = 0; i < n_ve; ++i) {
							int k = vis_e[i];
							if (g.p[k].alive && g.p[k].st == S_STUN && g.p[k].kicked_by == o.seat && g.p[k].timer > 0 &&
								field.stun_slides_into_pit(cf, g.t, g.p[k].x, g.p[k].y, g.p[k].vx, g.p[k].vy, g.p[k].timer)) {
								++opp_pit_kills;
							}
						}
						if (me_pit_stun) {
							rv += (alive_e == 1 ? -128.0 : -144.0);
							if (opp_pit_kills > 0) rv += (alive_e == 1 ? 105.0 : 28.0 * double(opp_pit_kills));
						} else if (alive_e == 1 && opp_pit_kills > 0) {
							rv += 30.0;
						} else {
							if (opp_pit_kills > 0) rv += 30.0 * double(opp_pit_kills);
							if (got_stun) rv -= (alive_e >= 2 ? 64.0 : 58.0);
							if (opp_stun && opp_pit_kills == 0) rv += (alive_e >= 2 ? 12.0 : 14.0);
							if (did_blk) rv += (alive_e >= 2 ? 9.0 : 10.0);
							if (got_blk) rv -= 10.0;
							double lf = eval_state(gi, o, clouds, gm.x, gm.y, g.t, gd.st, gd.x, gd.y, target_k, alive_e);
							if (nn_ffa.active && alive_e >= 2 && P_VFFA > 0.0)
								lf += P_VFFA * eval_val_leaf(gi, o, clouds, gm.x, gm.y, gd.st, gd.x, gd.y, gm.cd, gm.expose, H_G);
							else if (nn_duel.active && alive_e == 1 && target_k >= 0 && clouds[target_k].valid) {
								double vd_w = (cf.mode == M_FFA) ? P_VDUEL_2P : P_VDUEL;
								if (vd_w > 0.0) lf += vd_w * eval_duel_leaf(gi, o, clouds, target_k, gm.x, gm.y, gd.st, gd.x, gd.y, gm.cd, gm.expose, H_G);
							}
							rv += 0.65 * lf;
						}
					}
					exp_v += ww[wi] * rp_w[rp] * rv;
				}
			}
			g_score[ci] = exp_v;
		}

		int best_ci = 0;
		double best_comb = plans[cidx[0]].score;
		const double bw_comb = wide_1v1 ? 0.30 : 0.45;
		for (int ci = 1; ci < nc; ++ci) {
			double comb = plans[cidx[ci]].score + bw_comb * (g_score[ci] - g_score[0]);
			if (comb > best_comb) { best_comb = comb; best_ci = ci; }
		}
		return cidx[best_ci];
	}

	Action decide(const Obs& o) {
		const GameInfo& gi = gi_;
		const auto wall_t0 = std::chrono::steady_clock::now();
		const Config& cf = gi.cfg;
		const Player& me = o.me();
		const Dart& md = o.my_dart();

		field.sync_wave(o.t);
		hist_t[o.t % HIST_LEN] = o.t;
		hist_p[o.t % HIST_LEN] = me;
		hist_d[o.t % HIST_LEN] = md;
		if (!me.alive) return Action();

		EnemyCloud clouds[MAXP];
		build_clouds(gi, o, clouds);

		int alive_e = 0, target_k = -1;
		double best_ts = 1e18;
		for (int k = 0; k < o.n; ++k) {
			if (!clouds[k].valid) continue;
			++alive_e;
			double d = double(dist_mm(me.x, me.y, clouds[k].est_x, clouds[k].est_y));
			if (clouds[k].invisible) d += 3200.0;
			if (clouds[k].ready_t >= 3) d -= 1400.0;
			if (cf.mode == M_FFA && clouds[k].occupied) d -= 800.0;
			if (d < best_ts) { best_ts = d; target_k = k; }
		}
		if (md.st == D_GROUND) field.bfs_from(field.cur(), md.x, md.y, field.bfs_dart);
		i64 bfs_tx = 0, bfs_ty = 0;
		if (alive_e == 1 && target_k >= 0 && clouds[target_k].valid) {
			bool sweep_g = (clouds[target_k].invisible && clouds[target_k].n_grass > 2 && opp_invis_steps[target_k] >= 26);
			bfs_tx = sweep_g ? clouds[target_k].gr_x[2] : clouds[target_k].est_x;
			bfs_ty = sweep_g ? clouds[target_k].gr_y[2] : clouds[target_k].est_y;
			field.bfs_from(field.cur(), bfs_tx, bfs_ty, field.bfs_target);
		}
		update_strategic_field(gi, o, clouds, alive_e);
		if (nn_ffa.active && alive_e >= 2) precompute_val_ctx(gi, o, clouds, alive_e);
		else if (nn_duel.active && alive_e == 1 && target_k >= 0) precompute_duel_ctx(gi, o, clouds, target_k);

		ThreatField tf;
		build_threats(gi, o, clouds, tf, alive_e);

		AimCand aims[3];
		if (md.st == D_HAND && me.st == S_FREE) {
			i64 rx, ry;
			exact_throw_release_pos(gi, me, o.t, 0, 0, rx, ry);
			find_best_aims(gi, o, clouds, rx, ry, alive_e, aims);
		}

		int eval_cnt = 0;
		const int max_evals = (cf.mode == M_TEAM) ? 220 : ((cf.mode == M_FFA) ? 500 : 520);
		bool time_out = false;
		auto over_budget = [&]() -> bool {
			if (time_out || eval_cnt >= max_evals) return true;
			if ((eval_cnt & 15) == 15) {
				double wms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - wall_t0).count();
				if (wms >= 28.0) { time_out = true; return true; }
			}
			return false;
		};

		Plan plans[620];
		int n_plans = 0;
		auto add_eval = [&](Plan pl) {
			if (n_plans >= 615 || over_budget()) return;
			pl.score = eval_plan(gi, o, clouds, tf, pl, target_k, alive_e);
			++eval_cnt;
			plans[n_plans++] = pl;
		};

		const bool can_free = (me.st == S_FREE || me.st == S_RECALL);
		const bool in_dash_mv = (me.st == S_DASH && me.timer > cf.dash_post && me.timer <= cf.dash_t + cf.dash_post);
		const bool can_melee = (can_free || (cf.dash_slash && in_dash_mv));

		{
			Plan sp; add_eval(sp);
			if (md.st == D_HAND && me.st == S_FREE) {
				for (int ai = 0; ai < 3; ++ai) {
					if (!aims[ai].valid) continue;
					Plan tp; tp.act0.act = A_THROW; tp.act0.ax = aims[ai].ax; tp.act0.ay = aims[ai].ay; add_eval(tp);
				}
			}
		}

		i64 wx_l[28], wy_l[28]; int nw = 0;
		auto add_w = [&](i64 dx, i64 dy) {
			if (nw >= 26) return;
			i64 ux, uy;
			if (!scale_to(dx, dy, 1000, ux, uy)) return;
			for (int i = 0; i < nw; ++i) if (wx_l[i] * ux + wy_l[i] * uy > 988000) return;
			wx_l[nw] = ux; wy_l[nw] = uy; ++nw;
		};
		if (target_k >= 0 && clouds[target_k].valid) {
			i64 tx = (alive_e == 1 ? bfs_tx : clouds[target_k].est_x) - me.x;
			i64 ty = (alive_e == 1 ? bfs_ty : clouds[target_k].est_y) - me.y;
			add_w(tx, ty); add_w(-tx, -ty); add_w(-ty, tx); add_w(ty, -tx);
			if (alive_e == 1 && wall_between(field.cur().live, me.x, me.y, bfs_tx, bfs_ty)) {
				int mc = field.cell_of(me.x, me.y), mx_c = mc % field.W, my_c = mc / field.W;
				int best_b = field.bfs_target[mc], gx_c = mx_c, gy_c = my_c;
				for (int dy = -1; dy <= 1; ++dy)
					for (int dx = -1; dx <= 1; ++dx) {
						int nx = mx_c + dx, ny = my_c + dy;
						if (nx < 0 || ny < 0 || nx >= field.W || ny >= field.H) continue;
						int bd = field.bfs_target[ny * field.W + nx];
						if (bd < best_b) { best_b = bd; gx_c = nx; gy_c = ny; }
					}
				if (gx_c != mx_c || gy_c != my_c) add_w(cell_center(gx_c) - me.x, cell_center(gy_c) - me.y);
			}
		}
		if (md.st == D_GROUND) add_w(md.x - me.x, md.y - me.y);
		add_w(field.perm_cx - me.x, field.perm_cy - me.y);
		if (alive_e >= 2 && !field.grass_cells.empty()) {
			i64 bg_d = 3800, bg_x = 0, bg_y = 0;
			const WaveData& wdg = field.cur();
			for (int idx : field.grass_cells) {
				int gx_c = idx % field.W, gy_c = idx / field.W;
				if (wdg.live.at(gx_c, gy_c) != C_GRASS) continue;
				i64 gx = cell_center(gx_c), gy = cell_center(gy_c);
				i64 dm = dist_mm(me.x, me.y, gx, gy);
				if (dm < 250 || dm >= bg_d || point_fall_step(cf, gi.M(), gx, gy) <= o.t + 65) continue;
				bool hid_ok = true;
				for (int k = 0; k < o.n; ++k)
					if (clouds[k].valid && dist_mm(gx, gy, clouds[k].est_x, clouds[k].est_y) <= cf.see_r + 250) { hid_ok = false; break; }
				if (hid_ok) { bg_d = dm; bg_x = gx; bg_y = gy; }
			}
			if (bg_d < 3800) add_w(bg_x - me.x, bg_y - me.y);
		}
		for (int ti = 0; ti < tf.cnt[0] && ti < 6; ++ti) {
			const ThreatSeg& ts = tf.segs[0][ti];
			if (ts.kind == 0) {
				i64 dvx = ts.x1 - ts.x0, dvy = ts.y1 - ts.y0;
				add_w(-dvy, dvx); add_w(dvy, -dvx);
			}
		}
		int step_d = (cf.mode == M_TEAM) ? 2 : 1;
		for (int i = 0; i < 16; i += step_d) add_w(D16X[i], D16Y[i]);

		for (int i = 0; i < nw && !over_budget(); ++i) {
			Plan wp; wp.act0.mx = wx_l[i]; wp.act0.my = wy_l[i]; wp.mv1x = wx_l[i]; wp.mv1y = wy_l[i];
			add_eval(wp);
			if (i < 6 && field.cur().pit_dist[field.cell_of(me.x, me.y)] <= 2) {
				Plan hp = wp; hp.half_speed = true; hp.act0.mx /= 2; hp.act0.my /= 2;
				add_eval(hp);
			}
			if (can_free && md.st == D_HAND && aims[0].valid && (i < 10 || (i & 1) == 0)) {
				Plan tp = wp; tp.act0.act = A_THROW; tp.act0.ax = aims[0].ax; tp.act0.ay = aims[0].ay;
				add_eval(tp);
				if (aims[1].valid && i < 6) {
					Plan tp2 = wp; tp2.act0.act = A_THROW; tp2.act0.ax = aims[1].ax; tp2.act0.ay = aims[1].ay;
					add_eval(tp2);
				}
				if (aims[2].valid && i < 4) {
					Plan tp3 = wp; tp3.act0.act = A_THROW; tp3.act0.ax = aims[2].ax; tp3.act0.ay = aims[2].ay;
					add_eval(tp3);
				}
			}
		}

		if (can_melee && !over_budget()) {
			i64 sx = me.x, sy = me.y;
			if (in_dash_mv && me.timer < cf.dash_t + cf.dash_post) { sx += rdiv(me.ax * 750, UNIT); sy += rdiv(me.ay * 750, UNIT); }
			if (in_dash_mv && cf.dash_slash) {
				Player dp = me;
				bool dash_pit_die = false;
				for (int s = 0; s <= int(me.timer - cf.dash_post); ++s) {
					bool np = false;
					advance_player(cf, gi.M(), dp, o.t + s, 0, 0, np);
					if (!dp.alive) { dash_pit_die = true; break; }
				}
				if (dash_pit_die) {
					Plan brk; brk.act0.act = A_MELEE;
					brk.act0.ax = me.ax ? me.ax : 1000; brk.act0.ay = me.ay;
					add_eval(brk);
				}
			}
			for (int k = 0; k < o.n && !over_budget(); ++k) {
				if (!clouds[k].valid || clouds[k].invisible) continue;
				i64 reach = (md.st == D_HAND) ? cf.slash_reach : cf.kick_reach;
				if (dist_mm(sx, sy, clouds[k].br[0].x[2], clouds[k].br[0].y[2]) > reach + (in_dash_mv ? 1050 : 480)) continue;
				i64 adx = clouds[k].br[0].x[2] - sx, ady = clouds[k].br[0].y[2] - sy;
				static constexpr double SA[3] = {0.0, 25.0, -25.0};
				int na = (md.st == D_HAND) ? 3 : 1;
				for (int ai = 0; ai < na; ++ai) {
					i64 rx = adx, ry = ady;
					if (ai > 0) rot_vec(adx, ady, SA[ai], rx, ry);
					Plan mp; mp.act0.act = A_MELEE;
					if (scale_to(rx, ry, 1000, mp.act0.ax, mp.act0.ay)) add_eval(mp);
				}
			}
			if (md.st == D_HAND && cf.block) {
				for (int ti = 0; ti < tf.cnt[1] && !over_budget(); ++ti) {
					const ThreatSeg& ts = tf.segs[1][ti];
					if (ts.kind == 0 && ts.can_block && dist_mm(sx, sy, ts.x0, ts.y0) <= cf.slash_reach + 150) {
						Plan bp; bp.act0.act = A_MELEE;
						if (scale_to(ts.x0 - sx, ts.y0 - sy, 1000, bp.act0.ax, bp.act0.ay)) add_eval(bp);
					}
				}
				for (int k = 0; k < o.n && !over_budget(); ++k) {
					if (!clouds[k].valid || clouds[k].est_dart.st != D_RISE || clouds[k].est_st != S_RECALL || clouds[k].est_timer > 2) continue;
					if (o.d[k].st != D_RISE || o.p[k].st != S_RECALL || o.p[k].timer > 9) continue;
					i64 bx = clouds[k].est_dart.x, by = clouds[k].est_dart.y;
					if (dist_mm(sx, sy, bx, by) <= cf.slash_reach + 160) {
						Plan bp; bp.act0.act = A_MELEE;
						if (scale_to(bx - sx, by - sy, 1000, bp.act0.ax, bp.act0.ay)) add_eval(bp);
					}
				}
			}
		}

		if (can_free && md.st == D_HAND && cf.block && !over_budget()) {
			auto try_ib = [&](i64 bx, i64 by, int tb, i64 dvx, i64 dvy) {
				int w = tb - int(cf.slash_pre - 1);
				if (w < 1 || w > 6 || over_budget()) return;
				if (dist_mm(me.x, me.y, bx, by) > w * cf.run_v + cf.slash_reach - 60) return;
				auto run_st = [&](i64 sx, i64 sy) {
					i64 wmx = 0, wmy = 0, dw = dist_mm(me.x, me.y, sx, sy);
					int stop_h = 0;
					if (dw > 150) {
						scale_to(sx - me.x, sy - me.y, 1000, wmx, wmy);
						stop_h = imin(w, int((dw + cf.run_v / 2) / cf.run_v));
						if (stop_h == 0) stop_h = 1;
					}
					i64 tr = imin(dw, i64(stop_h) * cf.run_v);
					i64 ex = me.x + rdiv(wmx * tr, 1000), ey = me.y + rdiv(wmy * tr, 1000);
					if (dist_mm(ex, ey, bx, by) > cf.slash_reach + 120) return;
					Plan ip; ip.act0.mx = wmx; ip.act0.my = wmy; ip.mv1x = wmx; ip.mv1y = wmy;
					ip.delay_melee_h = w; ip.dm_stop_h = stop_h;
					if (scale_to(bx - ex, by - ey, 1000, ip.dm_ax, ip.dm_ay)) add_eval(ip);
				};
				i64 udx, udy;
				if (dist_mm(me.x, me.y, bx, by) <= cf.slash_reach - 15) run_st(me.x, me.y);
				if (dist_mm(me.x, me.y, bx, by) >= 900 && scale_to(me.x - bx, me.y - by, 1100, udx, udy)) run_st(bx + udx, by + udy);
				if ((dvx || dvy) && scale_to(-dvy, dvx, 1120, udx, udy)) {
					i64 s1x = bx + udx, s1y = by + udy, s2x = bx - udx, s2y = by - udy;
					run_st(s1x, s1y);
					run_st(s2x, s2y);
				}
			};
			for (int tb = 2; tb <= 7 && !over_budget(); ++tb) {
				for (int ti = 0; ti < tf.cnt[tb] && !over_budget(); ++ti) {
					const ThreatSeg& ts = tf.segs[tb][ti];
					if (ts.kind == 0 && ts.can_block && ts.weight >= 0.25)
						try_ib(ts.x0, ts.y0, tb, ts.x1 - ts.x0, ts.y1 - ts.y0);
				}
			}
			{
				int w_ord[64], wc = 0;
				for (int i = 0; i < n_plans && wc < 64; ++i)
					if (plans[i].act0.act == A_NONE && plans[i].delay_melee_h < 0 && (plans[i].mv1x || plans[i].mv1y))
						w_ord[wc++] = i;
				std::sort(w_ord, w_ord + wc, [&](int a, int b) { return plans[a].score > plans[b].score; });
				for (int wi = 0; wi < imin(wc, 10) && !over_budget(); ++wi) {
					const Plan& wp = plans[w_ord[wi]];
					Player P = me;
					for (int w = 1; w <= 5 && !over_budget(); ++w) {
						i64 smx = wp.mv1x, smy = wp.mv1y;
						safe_step_dir(cf, gi.M(), field.wave_at(o.t + w - 1), P.x, P.y, o.t + w - 1, smx, smy);
						bool np = false;
						advance_player(cf, gi.M(), P, o.t + w - 1, smx, smy, np);
						if (!P.alive) break;
						int tb = w + int(cf.slash_pre - 1);
						if (tb >= HORIZON) break;
						for (int ti = 0; ti < tf.cnt[tb] && !over_budget(); ++ti) {
							const ThreatSeg& ts = tf.segs[tb][ti];
							if (ts.kind != 0 || !ts.can_block || ts.weight < 0.25) continue;
							i64 dd = dist_mm(P.x, P.y, ts.x0, ts.y0);
							if (dd >= 320 && dd <= cf.slash_reach - 20) {
								Plan ip; ip.act0.mx = wp.mv1x; ip.act0.my = wp.mv1y; ip.mv1x = wp.mv1x; ip.mv1y = wp.mv1y;
								ip.delay_melee_h = w; ip.dm_stop_h = w;
								if (scale_to(ts.x0 - P.x, ts.y0 - P.y, 1000, ip.dm_ax, ip.dm_ay)) add_eval(ip);
								break;
							}
						}
					}
				}
			}
			for (int k = 0; k < o.n && !over_budget(); ++k) {
				if (!clouds[k].valid || clouds[k].est_dart.st != D_RISE || clouds[k].est_st != S_RECALL) continue;
				if (o.d[k].st != D_RISE || o.p[k].st != S_RECALL || o.p[k].timer > 11) continue;
				int tm = int(clouds[k].est_timer);
				if (tm >= 3 && tm <= 7) {
					i64 bx = clouds[k].est_dart.x, by = clouds[k].est_dart.y;
					try_ib(bx, by, tm - 1, 0, 0);
					i64 gx0, gy0;
					if (scale_to(clouds[k].est_x - bx, clouds[k].est_y - by, cf.recall_v, gx0, gy0))
						try_ib(bx + gx0, by + gy0, tm, gx0, gy0);
				}
			}
		}

		if (can_free && !over_budget()) {
			int w_ord[64], wc = 0;
			for (int i = 0; i < n_plans && wc < 64; ++i)
				if (plans[i].act0.act == A_NONE && plans[i].delay_melee_h < 0 && plans[i].delay_throw_h < 0 && (plans[i].mv1x || plans[i].mv1y))
					w_ord[wc++] = i;
			std::sort(w_ord, w_ord + wc, [&](int a, int b) { return plans[a].score > plans[b].score; });
			const bool tgt_walled = (target_k >= 0 && clouds[target_k].valid && !clouds[target_k].invisible &&
									 wall_between(field.cur().live, me.x, me.y, clouds[target_k].est_x, clouds[target_k].est_y));
			const bool near_rearm = (md.st == D_GROUND && dist_mm(me.x, me.y, md.x, md.y) <= cf.run_v * 2 + cf.pick_r + 120)
									|| (md.st == D_BACK || md.st == D_CALL);
			if (tf.has_known_soon || tgt_walled || near_rearm) {
				static constexpr i64 CUM_DT[10] = {0, 900, 1750, 2550, 3300, 4000, 4650, 5250, 5800, 6300};
				for (int wi = 0; wi < imin(wc, 6) && !over_budget(); ++wi) {
					const Plan& wp = plans[w_ord[wi]];
					Player P = me; Dart D = md;
					for (int w = 1; w <= 2 && !over_budget(); ++w) {
						bool np = false;
						advance_player(cf, gi.M(), P, o.t + w - 1, wp.mv1x, wp.mv1y, np);
						if (!P.alive) break;
						if (D.st == D_GROUND && dist_mm(P.x, P.y, D.x, D.y) <= cf.pick_r) {
							D.st = D_HAND; D.x = P.x; D.y = P.y;
						} else if (D.st == D_BACK || D.st == D_CALL) {
							i64 sp = dart_step_len(cf, D);
							if (sp > 0) {
								i64 gx = P.x - D.x, gy = P.y - D.y, gl = ilen(gx, gy);
								if (gl <= sp + cf.catch_r) { D.st = D_HAND; D.x = P.x; D.y = P.y; }
								else { D.x += rdiv(gx * sp, gl); D.y += rdiv(gy * sp, gl); ++D.age; }
							} else { ++D.age; }
						}
						if (P.st != S_FREE || D.st != D_HAND) continue;
						bool trig = (md.st != D_HAND) || tf.has_known_soon;
						int bk = -1; i64 bd = INF_L;
						const WaveData& wdw = field.wave_at(o.t + w);
						for (int k = 0; k < o.n; ++k) {
							if (!clouds[k].valid || clouds[k].invisible) continue;
							i64 ex = clouds[k].br[0].x[w], ey = clouds[k].br[0].y[w];
							i64 dk = dist_mm(P.x, P.y, ex, ey);
							if (dk > cf.range + 500 || wall_between(wdw.live, P.x, P.y, ex, ey)) continue;
							if (tgt_walled && k == target_k) trig = true;
							i64 sc_d = dk - (clouds[k].ready_t >= w + 3 ? 1400 : 0);
							if (sc_d < bd) { bd = sc_d; bk = k; }
						}
						if (!trig || bk < 0) continue;
						const EnemyBranch& B0 = clouds[bk].br[0];
						int bf = 1; i64 berr = INF_L;
						for (int f = 1; f <= 9 && w + int(cf.throw_pre) + f <= CLOUD_H; ++f) {
							int ti = w + int(cf.throw_pre) + f;
							if (!B0.alive[ti]) break;
							i64 err = iabs(dist_mm(P.x, P.y, B0.x[ti], B0.y[ti]) - CUM_DT[f]);
							if (err < berr) { berr = err; bf = f; }
						}
						int ti = imin(CLOUD_H, w + int(cf.throw_pre) + bf);
						Plan dtp; dtp.act0.mx = wp.mv1x; dtp.act0.my = wp.mv1y; dtp.mv1x = wp.mv1x; dtp.mv1y = wp.mv1y;
						dtp.delay_throw_h = w;
						if (scale_to(B0.x[ti] - P.x, B0.y[ti] - P.y, 1000, dtp.dt_ax, dtp.dt_ay)) add_eval(dtp);
					}
				}
			}
		}

		if (can_free && !over_budget()) {
			const bool can_pick_slash = (md.st == D_GROUND && dist_mm(me.x, me.y, md.x, md.y) <= cf.run_v * 4 + cf.pick_r)
									 || (md.st == D_BACK || md.st == D_CALL);
			for (int k = 0; k < o.n && !over_budget(); ++k) {
				if (!clouds[k].valid || clouds[k].invisible) continue;
				bool k_near_pit = (field.cur().pit_dist[field.cell_of(clouds[k].est_x, clouds[k].est_y)] <= 6);
				bool allow_kick = (clouds[k].est_st != S_STUN) &&
									(clouds[k].ready_t >= 2 || clouds[k].br[0].locked[0] || clouds[k].occupied || k_near_pit);
				if (md.st != D_HAND && !allow_kick && !can_pick_slash) continue;
				for (int w : {1, 2, 3, 4}) {
					int tr = w + int(cf.slash_pre);
					i64 ex = clouds[k].br[0].x[tr], ey = clouds[k].br[0].y[tr];
					i64 d0 = dist_mm(me.x, me.y, ex, ey);
					i64 reach = (md.st == D_HAND || can_pick_slash) ? cf.slash_reach : cf.kick_reach;
					if (d0 > reach - 200 && d0 <= w * cf.run_v + reach - 60) {
						i64 wmx, wmy;
						if (scale_to(ex - me.x, ey - me.y, 1000, wmx, wmy)) {
							Plan mp; mp.act0.mx = wmx; mp.act0.my = wmy; mp.mv1x = wmx; mp.mv1y = wmy;
							mp.delay_melee_h = w; mp.dm_stop_h = w;
							mp.dm_ax = wmx; mp.dm_ay = wmy;
							add_eval(mp);
						}
					}
					if (md.st == D_GROUND && dist_mm(me.x, me.y, md.x, md.y) <= i64(w) * cf.run_v + cf.pick_r) {
						i64 d_md_e = dist_mm(md.x, md.y, ex, ey);
						if (d_md_e <= cf.slash_reach + i64(w) * cf.run_v) {
							i64 wmx, wmy, ax_s, ay_s;
							if (scale_to(md.x - me.x, md.y - me.y, 1000, wmx, wmy) &&
								scale_to(ex - md.x, ey - md.y, 1000, ax_s, ay_s)) {
								Plan mp; mp.act0.mx = wmx; mp.act0.my = wmy; mp.mv1x = wmx; mp.mv1y = wmy;
								mp.delay_melee_h = w; mp.dm_stop_h = w;
								mp.dm_ax = ax_s; mp.dm_ay = ay_s;
								add_eval(mp);
							}
						}
					}
				}
			}
		}

		if (can_free && me.cd == 0 && !over_budget()) {
			i64 dx_l[26], dy_l[26]; int nd = 0;
			auto add_d = [&](i64 dx, i64 dy) {
				if (nd >= 24) return;
				i64 ux, uy;
				if (!scale_to(dx, dy, 1000, ux, uy)) return;
				for (int i = 0; i < nd; ++i) if (dx_l[i] * ux + dy_l[i] * uy > 965000) return;
				dx_l[nd] = ux; dy_l[nd] = uy; ++nd;
			};
			if (target_k >= 0 && clouds[target_k].valid && !clouds[target_k].invisible) {
				add_d(clouds[target_k].br[0].x[5] - me.x, clouds[target_k].br[0].y[5] - me.y);
				add_d(me.x - clouds[target_k].est_x, me.y - clouds[target_k].est_y);
			}
			for (int k = 0; k < o.n; ++k) {
				if (k == target_k || !clouds[k].valid || clouds[k].invisible) continue;
				i64 dk = dist_mm(me.x, me.y, clouds[k].br[0].x[4], clouds[k].br[0].y[4]);
				if (dk > 4800) continue;
				bool k_pit = (field.cur().pit_dist[field.cell_of(clouds[k].br[0].x[4], clouds[k].br[0].y[4])] <= 5);
				if (clouds[k].ready_t >= 2 || clouds[k].br[0].locked[3] || clouds[k].occupied || k_pit) {
					add_d(clouds[k].br[0].x[5] - me.x, clouds[k].br[0].y[5] - me.y);
				}
			}
			int na_k = -1; i64 na_d = INF_L;
			for (int k = 0; k < o.n; ++k) {
				if (!clouds[k].valid || clouds[k].invisible || clouds[k].ready_t > 3) continue;
				i64 dk = dist_mm(me.x, me.y, clouds[k].est_x, clouds[k].est_y);
				if (dk < na_d) { na_d = dk; na_k = k; }
			}
			if (na_k >= 0) {
				i64 ex = me.x - clouds[na_k].est_x, ey = me.y - clouds[na_k].est_y;
				add_d(ex, ey); add_d(-ey, ex); add_d(ey, -ex);
			}
			if (md.st == D_GROUND && dist_mm(me.x, me.y, md.x, md.y) <= 4400) add_d(md.x - me.x, md.y - me.y);
			add_d(field.perm_cx - me.x, field.perm_cy - me.y);
			int u0 = field.cell_of(me.x, me.y);
			const WaveData& wd0 = field.cur();
			for (int ei = wd0.gap_head[u0]; ei < wd0.gap_head[u0 + 1]; ++ei) {
				int v = wd0.gap_edges[ei].to;
				add_d(cell_center(v % field.W) - me.x, cell_center(v / field.W) - me.y);
			}
			for (int i = 0; i < 8; ++i) add_d(D8X[i], D8Y[i]);

			for (int i = 0; i < nd && !over_budget(); ++i) {
				Plan dp; dp.act0.act = A_DASH; dp.act0.ax = dx_l[i]; dp.act0.ay = dy_l[i];
				dp.mv1x = dx_l[i]; dp.mv1y = dy_l[i];
				add_eval(dp);
				if (cf.dash_slash) {
					for (int k = 0; k < o.n && !over_budget(); ++k) {
						if (!clouds[k].valid || clouds[k].invisible) continue;
						bool k_pit = (field.cur().pit_dist[field.cell_of(clouds[k].br[0].x[4], clouds[k].br[0].y[4])] <= 6);
						if (md.st != D_HAND && (clouds[k].est_st == S_STUN ||
							(clouds[k].ready_t <= 2 && !clouds[k].occupied && !clouds[k].br[0].locked[3] && !k_pit))) continue;
						i64 rdx = clouds[k].br[0].x[4] - me.x, rdy = clouds[k].br[0].y[4] - me.y, rd = ilen(rdx, rdy);
						if (rd < 900 || rd > 4800 || (rdx * dx_l[i] + rdy * dy_l[i]) < 550 * rd) continue;
						i64 m_reach = (md.st == D_HAND) ? cf.slash_reach : cf.kick_reach;
						for (int dh = 3; dh <= 5 && !over_budget(); ++dh) {
							i64 travel = i64(dh - 2) * cf.dash_v + 750;
							i64 sx = me.x + rdiv(dx_l[i] * travel, UNIT), sy = me.y + rdiv(dy_l[i] * travel, UNIT);
							i64 tx = clouds[k].br[0].x[dh + 2], ty = clouds[k].br[0].y[dh + 2];
							if (dist_mm(sx, sy, tx, ty) > m_reach + 360) continue;
							Plan dsp = dp; dsp.dash_melee_h = dh;
							if (scale_to(tx - sx, ty - sy, 1000, dsp.dm_ax, dsp.dm_ay)) add_eval(dsp);
						}
					}
				}
			}
		}

		if (((me.st == S_FREE && cf.recall && md.st == D_GROUND) || me.st == S_RECALL) && !over_budget()) {
			Plan rp; rp.act0.act = A_RECALL;
			add_eval(rp);
		}

		std::sort(plans, plans + n_plans, [](const Plan& a, const Plan& b) { return a.score > b.score; });
		if (n_plans > 0 && can_free && !over_budget()) {
			double top_sc = plans[0].score;
			Plan seeds[7]; int sc = 0;
			for (int i = 0; i < n_plans && sc < 7; ++i) {
				if ((plans[i].act0.act == A_NONE || plans[i].act0.act == A_THROW) && plans[i].delay_melee_h < 0) {
					if (plans[i].score >= top_sc - 8.5 || tf.has_known_soon) seeds[sc++] = plans[i];
				}
			}
			int th1 = tf.has_known_soon ? 2 : 4;
			for (int si = 0; si < sc && !over_budget(); ++si) {
				for (int di = 0; di < 8 && !over_budget(); ++di) {
					Plan tp = seeds[si]; tp.turn_h = th1; tp.mv2x = D8X[di]; tp.mv2y = D8Y[di];
					add_eval(tp);
				}
			}
			if (tf.has_known_soon) {
				for (int si = 0; si < imin(sc, 4) && !over_budget(); ++si) {
					for (int di = 0; di < 8 && !over_budget(); ++di) {
						Plan tp = seeds[si]; tp.turn_h = 4; tp.mv2x = D8X[di]; tp.mv2y = D8Y[di];
						add_eval(tp);
					}
				}
			}
			std::sort(plans, plans + n_plans, [](const Plan& a, const Plan& b) { return a.score > b.score; });
		}

		int best_idx = 0;
		if (n_plans >= 2 && alive_e >= 1 && cf.mode != M_TEAM) {
			best_idx = verify_close_with_game(gi, o, clouds, plans, n_plans, target_k, alive_e, wall_t0);
		}
		Action best = (n_plans > 0) ? plans[best_idx].act0 : Action();

		if (best.act == A_THROW && md.st == D_HAND && !over_budget()) {
			i64 rx, ry;
			exact_throw_release_pos(gi, me, o.t, best.mx, best.my, rx, ry);
			AimCand pa[3];
			find_best_aims(gi, o, clouds, rx, ry, alive_e, pa);
			for (int j = 0; j < 3; ++j) {
				if (pa[j].valid && pa[j].est_hit >= 0.14 && (pa[j].ax * best.ax + pa[j].ay * best.ay) >= 920000) {
					best.ax = pa[j].ax; best.ay = pa[j].ay;
					break;
				}
			}
		}

		const i64 t_obs_s = imax(i64(0), o.t - cf.delay);
		for (int k = 0; k < o.n; ++k) {
			if (k == o.seat) continue;
			if (dart_flying(o.d[k].st)) { prev_dart_t[k] = t_obs_s; prev_dart_x[k] = o.d[k].x; prev_dart_y[k] = o.d[k].y; }
			else prev_dart_t[k] = -10;
		}
		hist_act[o.t % HIST_LEN] = best;
		return best;
	}
};

}

DART_MAIN(Bot)
