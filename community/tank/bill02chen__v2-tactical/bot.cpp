// 社区投稿单文件 bot：V2 Tactical（战术搜索 + 在线对手建模）。
//
// 本文件由开发期的多个内部模块拼成一个翻译单元，分节注释标出边界：
//   * 内核封装：官方 tank.hpp 的薄转发层（不复制规则）；
//   * 在线对手模型：8 份官方 bot 源码与官方 sparring 策略改造副本（共 9 个内嵌模型），配合贝叶斯后验预测；
//   * 战术搜索引擎：动态寻路缓存、防守阵位、机会成本星分配、同时行动候选/矩阵、
//     2 层嵌套子博弈、终局证书、CPU 预算守卫与预测利用（含锁定联合枚举）；
//   * 独立运行层：init / decide 入口，默认参数即提交参数。
//
// 来源声明（MIT License）：
//   - tank.hpp：官方 meow-ai-arena 仓库的引擎头文件（上游路径 tank/workspace/tank.hpp）。
//     编译时需要该头文件，本仓库不包含它；下方 v2:: 命名空间只做转发。
//   - 内嵌 8 份官方 bot 源码，作为公开 State 下的对手策略预测原型（均 MIT License）：
//       GPT-6 Astra             tank/bots/half2/gpt-6-astra.cpp
//       GPT-6.1 Sol-Ultrafast   tank/bots/half2/gpt-6.1-sol-ultrafast.cpp
//       Gemini 4 Argon          tank/bots/half2/gemini-4-argon.cpp
//       GPT-6.1 Sol             tank/bots/half2/gpt-6.1-sol.cpp
//       Claude Opus 5.5         tank/bots/half2/opus-5.5.cpp
//       Official Baseline       tank/workspace/baseline.cpp
//       Doubao-Seed-Evolving    tank/bots/half2/doubao-seed-evolving.cpp
//       DeepSeek V4.1 Flash     tank/bots/half2/deepseek-v4.1-flash.cpp
//   - 内嵌官方 sparring 策略的改造副本（上游 tank/tournament/sparring.cpp，MIT License），
//     仅用于公开状态下的对手动作预测；移除了默认关闭的 IBR/调试分支以控制体积，并拆分真实根历史推进
//     与带 CPU 预算中止保护的搜索函数。改造说明见下方 sparring 模型分节注释。
//   - 以上官方文件均来自 meow-ai-arena 仓库，本仓库不包含；它们只以对手座位调用 init/decide 来预测对手动作。
//   - 其余代码（战术搜索、同时行动矩阵求解、在线贝叶斯后验、预测利用、锁定联合枚举等）为本投稿原创，按 MIT 发布。
//
// 运行时只使用公开 State、局内历史与预算（另读少量可选环境变量，默认值即提交参数）；
// 不读写文件、不联网、不启动其他进程、不使用线程。

#include "tank.hpp"

#include <string>

namespace v2 {

using tank::BUDGET_CPU;
using tank::BUDGET_FIRST_MS;
using tank::BUDGET_TURN_MS;
using tank::Bullet;
using tank::Cell;
using tank::Cmd;
using tank::Event;
using tank::EventLog;
using tank::N_CMDS;
using tank::Orders;
using tank::State;
using tank::Tank;

// ---- 查询（全部转发）----
inline int legal(const State& s, int tank_id, Cmd* out) { return tank::legal_commands(s, tank_id, out); }
inline bool can_fire(const State& s, int tank_id) { return tank::can_fire(s, tank_id); }
inline int tank_at(const State& s, int cell) { return tank::tank_at(s, cell); }
inline int tank_id(int me, int type) { return tank::tank_id(me, type); }
inline int type_of(int tank_id) { return tank_id % 3; }
inline int seat_of(int tank_id) { return tank_id / 3; }
inline int respawn_in(const State& s, int tank_id) { return tank::respawn_in(s, tank_id); }
inline int bullet_cap(const State& s, int tank_id) { return tank::bullet_cap(s, tank_id); }
inline int reload_turns(const State& s, int tank_id) { return tank::reload_turns(s, tank_id); }
inline int reload_left(const State& s, int tank_id) { return tank::reload_left(s, tank_id); }
inline int bullets_out(const State& s, int tank_id) { return tank::bullets_out(s, tank_id); }
inline bool is_fire(Cmd c) { return tank::is_fire(c); }
inline bool is_move(Cmd c) { return tank::is_move(c); }
inline bool is_move2(Cmd c) { return tank::is_move2(c); }
inline std::string cmd_text(Cmd c) { return tank::cmd_text(c); }
inline std::string turn_text(const State& s) { return tank::turn_text(s); }

// ---- 结算（唯一入口）----
// 所有前推都必须经过这里；它与官方 tank::step 保持完全一致的逐状态结算。
inline void step(State& s, const Orders& a, const Orders& b, EventLog* log = nullptr) {
    tank::step(s, a, b, log);
}

}  // namespace v2
// 在线多原型对手建模与贝叶斯后验预测层（仅使用公开 State，无隐藏信息）。
//
// 来源声明（MIT License）：
//   下方独立命名空间内嵌以下官方公开源码的副本（来自官方 meow-ai-arena 仓库；
//   上游路径 tank/bots/half2/、tank/workspace/baseline.cpp、tank/tournament/sparring.cpp；
//   本仓库不包含这些上游文件），仅用于根据公开局面 State 预测对手动作：
//     0. GPT-6 Astra            (上游 tank/bots/half2/gpt-6-astra.cpp)
//     1. GPT-6.1 Sol-Ultrafast  (上游 tank/bots/half2/gpt-6.1-sol-ultrafast.cpp)
//     2. Gemini 4 Argon         (上游 tank/bots/half2/gemini-4-argon.cpp)
//     3. GPT-6.1 Sol            (上游 tank/bots/half2/gpt-6.1-sol.cpp)
//     4. Claude Opus 5.5        (上游 tank/bots/half2/opus-5.5.cpp)
//     5. Official Baseline      (上游 tank/workspace/baseline.cpp)
//     6. Doubao-Seed-Evolving   (上游 tank/bots/half2/doubao-seed-evolving.cpp)
//     7. DeepSeek V4.1 Flash    (上游 tank/bots/half2/deepseek-v4.1-flash.cpp)
//     8. Official Sparring      (上游 tank/tournament/sparring.cpp；本投稿的改造副本，见下方 sparring 模型分节)
//
// 工作原理：
//   - 首回合（首回合预算 2000 CPU ms）：运行全部 8 个原型（含 Gemini）并尝试运行 sparring 改造副本，
//     记录首回合预测，不在首回合激进利用。
//   - 后续每回合：
//     1) 精确转移校验（~0.01 ms）：用 tank::step_as(prev_state, me, prev_mine, last_pred[k]) == s
//        判断上一回合各模型预测是否精确命中真实状态转移，以 Unknown=0 为固定锚点仅更新已校验模型的
//        对数似然比（+log(0.90/0.18) / log(0.05/0.18)，夹在 [-8, +10]）及 8 回合滚动命中窗口。
//     2) VOC/预算调度：并列消歧期（Turn 1 最多 6 个、Turn 2–5 最多 3 个）按成本从低到高校验多个
//        廉价模型快速破平；锁定期每回合仅运行 1 个主导模型。面对未知对手（如社区 bot）时 1–2 回合后
//        Unknown 占优，此后 0 预测开销，100% 退回纯通用稳健搜索（未知对手零劣化）。
//     3) 利用门控：仅当主导模型（或本回合给出相同预测的高后验模型簇）有效后验 >= 0.45、命中校验 >= 2 次
//        且滚动命中率 >= 60% 时输出 PredInput 供下方战术搜索引擎做聚焦深搜与
//        Delta_exploit 门控贝叶斯混合。
//   - 官方 sparring 策略由独立在线通道探测：首回合尝试运行改造副本；后续回合用去重替代集的转移分辨力
//     校验其预测，连续 3 次相容且至少 2 次强证据后锁定。锁定期只运行 sparring 模型（单次上限 28 ms，
//     至少保留 18 ms 预算），其余 8 个模型仅做轻量状态同步；失配会降级重探，短时间内两次失配则本局关闭
//     该通道。

#include "tank.hpp"
// 官方 sparring 策略的公开状态精确复现模块（独立命名空间，仅作对手动作预测）。
//
// 来源声明（MIT License）：
//   基于官方 meow-ai-arena 仓库的 `tank/tournament/sparring.cpp`（MIT License，上游文件不随本仓库分发；
//   赛事默认宏 SP_BUDGET=14000, SP_STARW=90, SP_LVV=70, SP_STAR_REACH=60, SP_DEPTH=6, SP_FFFIX=1）。
//   本副本的改动：
//     1) 封装入 `namespace v2_opp_models::m_sparring`，避免全局符号与宏污染；
//     2) 移除默认关闭的 `SP_METHOD==1`（IBR）与 `SP_DEBUG` 死代码及冗余注释以控制单文件体积；
//     3) 拆分真实根历史推进 `advance_history` 与搜索 `decide_budgeted`，加入 `last_advanced_turn` 防重入与
//        每 16 次模拟的 CPU 预算中止保护（中止时标记 incomplete 丢弃半棵树，同时保留已完成的真实根历史）。

#include "tank.hpp"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace v2_opp_models {
namespace m_sparring {

using namespace tank;

static constexpr int SP_BUDGET = 14000;
static constexpr int SP_DEPTH = 6;
static constexpr int SP_UCB = 80;
static constexpr int SP_PRIOR_T = 12;
static constexpr int SP_FPU = 0;
static constexpr int SP_STARW = 90;
static constexpr int SP_LVV = 70;
static constexpr int SP_STAR_REACH = 60;
static constexpr int SP_TV = 22;
static constexpr int SP_TV_FIRE = 34;
static constexpr int SP_THREAT = 40;
static constexpr int SP_MAX_HUNTERS = 1;
static constexpr int SP_GUARDS = 1;
static constexpr int SP_GUARD_RANGE = 48;
static constexpr int SP_FAR_COST = 3;
static constexpr int SP_BLOCK_STILL = 0;
static constexpr int SP_HUNT_MAX = 64;
static constexpr int SP_SQUASH = 600;
static constexpr int SP_ROLLOUT_RANDOM = 4;

static constexpr int BIG = 30000;
static constexpr int MAX_ACTS = 22;

struct Maps {
    bool valid = false;
    uint64_t wall_hash = 0;
    int16_t atk[2][CELLS];
    int16_t sup[MAX_SUPPLY][CELLS];
    int n_key[2];
    int16_t key_cell[2][24];
    int16_t key_val[2][24];
};
static Maps M;

static void flood(const State& s, int16_t* dist) {
    static int queue[CELLS * 16];
    int head = 0, tail = 0;
    for (int c = 0; c < CELLS; ++c)
        if (dist[c] < BIG) queue[tail++] = c;
    while (head < tail) {
        const int c = queue[head++ % (CELLS * 16)];
        for (int d = 0; d < 4; ++d) {
            const int n = c + DIR_DELTA[d];
            const uint8_t g = s.grid[n];
            if (g != EMPTY && g != BRICK) continue;
            const int nd = dist[c] + (g == BRICK ? 12 : 4);
            if (nd < dist[n]) { dist[n] = int16_t(nd); queue[tail++ % (CELLS * 16)] = n; }
        }
    }
}

static void build_maps(const State& s) {
    if (M.valid && M.wall_hash == s.wall_hash) return;
    M.valid = true;
    M.wall_hash = s.wall_hash;
    for (int seat = 0; seat < 2; ++seat) {
        int16_t* dist = M.atk[seat];
        for (int c = 0; c < CELLS; ++c) dist[c] = BIG;
        M.n_key[seat] = 0;
        for (int d = 0; d < 4; ++d) {
            int bricks = 0, k = 1;
            for (int c = s.base_pos[1 - seat] + DIR_DELTA[d];; c += DIR_DELTA[d], ++k) {
                const uint8_t g = s.grid[c];
                if (g == BRICK) {
                    if (M.n_key[seat] < 24) {
                        M.key_cell[seat][M.n_key[seat]] = int16_t(c);
                        M.key_val[seat][M.n_key[seat]++] = int16_t(bricks == 0 ? 16 : 8);
                    }
                    dist[c] = int16_t(8 * bricks + 12 + (k > 2 ? 2 * (k - 2) : 0));
                    ++bricks;
                    continue;
                }
                if (g == WATER) continue;
                if (g != EMPTY) break;
                dist[c] = int16_t(8 * bricks + (k > 2 ? 2 * (k - 2) : 0));
            }
        }
        flood(s, dist);
    }
    for (int k = 0; k < s.n_supply; ++k) {
        for (int c = 0; c < CELLS; ++c) M.sup[k][c] = BIG;
        M.sup[k][s.supply[k]] = 0;
        flood(s, M.sup[k]);
    }
}

static uint8_t root_grid[CELLS];
static int soon_mask;
static int16_t atk_of[6][CELLS];
static int still[6], still_pos[6];

static void build_tank_maps(const State& s) {
    for (int j = 0; j < 6; ++j) {
        if (s.tank[j].alive && s.tank[j].pos == still_pos[j]) still[j] += 1;
        else still[j] = 0;
        still_pos[j] = s.tank[j].alive ? s.tank[j].pos : -1;
    }
    for (int i = 0; i < 6; ++i) {
        const int seat = i / 3;
        int16_t* dist = atk_of[i];
        for (int c = 0; c < CELLS; ++c) dist[c] = BIG;
        for (int d = 0; d < 4; ++d) {
            int bricks = 0, k = 1;
            for (int c = s.base_pos[1 - seat] + DIR_DELTA[d];; c += DIR_DELTA[d], ++k) {
                const uint8_t g = s.grid[c];
                if (g == BRICK) {
                    dist[c] = int16_t(8 * bricks + 12 + (k > 2 ? SP_FAR_COST * (k - 2) : 0));
                    ++bricks;
                    continue;
                }
                if (g == WATER) continue;
                if (g != EMPTY) break;
                dist[c] = int16_t(8 * bricks + (k > 2 ? SP_FAR_COST * (k - 2) : 0));
                bool blocked = false;
                for (int j = 0; j < 6; ++j)
                    blocked |= j != i && s.tank[j].alive && s.tank[j].pos == c && still[j] >= SP_BLOCK_STILL;
                if (blocked) break;
            }
        }
        static int queue[CELLS * 16];
        static int16_t extra[CELLS];
        for (int c = 0; c < CELLS; ++c) extra[c] = 0;
        for (int j = 0; j < 6; ++j)
            if (j != i && s.tank[j].alive) extra[s.tank[j].pos] = int16_t(still[j] >= 3 ? 24 : 8);
        int head = 0, tail = 0;
        for (int c = 0; c < CELLS; ++c)
            if (dist[c] < BIG) queue[tail++] = c;
        while (head < tail) {
            const int c = queue[head++ % (CELLS * 16)];
            for (int d = 0; d < 4; ++d) {
                const int n = c + DIR_DELTA[d];
                const uint8_t g = s.grid[n];
                if (g != EMPTY && g != BRICK) continue;
                const int nd = dist[c] + (g == BRICK ? 12 : 4) + extra[c];
                if (nd < dist[n]) { dist[n] = int16_t(nd); queue[tail++ % (CELLS * 16)] = n; }
            }
        }
    }
}

static inline int progress_cost(int i, int pos) {
    int a = atk_of[i][pos];
    if (a > 240) a = 240;
    return i % 3 == FAST ? a * 5 / 8 : a;
}

static int root_me;
static int hunt_target[6];
static int16_t hunt_map[3][CELLS];
static int16_t post_map[CELLS];
static bool holding[6];
static int prev_target[3];

static int stale_turns;
static int stale_hp[2], stale_kills[2];
static uint64_t stale_walls;

static void assign_roles(const State& s, int me) {
    if (s.base_hp[0] != stale_hp[0] || s.base_hp[1] != stale_hp[1] || s.kills[0] != stale_kills[0] ||
        s.kills[1] != stale_kills[1] || s.wall_hash != stale_walls) {
        stale_turns = 0;
        stale_hp[0] = s.base_hp[0]; stale_hp[1] = s.base_hp[1];
        stale_kills[0] = s.kills[0]; stale_kills[1] = s.kills[1];
        stale_walls = s.wall_hash;
    } else {
        stale_turns += 1;
    }
    int max_hunters = SP_MAX_HUNTERS;
    if (stale_turns >= 10 && max_hunters > 1) max_hunters = 1;
    if (stale_turns >= 30) max_hunters = 0;
    int n_hunters = 0;
    root_me = me;
    for (int i = 0; i < 6; ++i) { hunt_target[i] = -1; holding[i] = false; }
    const int foe0 = 3 * (1 - me);
    int threat[3], threat_cost[3], n = 0;
    for (int k = 0; k < 3; ++k) {
        if (!s.tank[foe0 + k].alive) continue;
        int c = M.atk[1 - me][s.tank[foe0 + k].pos];
        if (k == FAST) c = c * 5 / 8;
        if (c > SP_THREAT) continue;
        int at = n++;
        while (at > 0 && threat_cost[at - 1] > c) {
            threat[at] = threat[at - 1];
            threat_cost[at] = threat_cost[at - 1];
            --at;
        }
        threat[at] = k;
        threat_cost[at] = c;
    }
    bool used[3] = {};
    int now_target[3] = {-1, -1, -1};
    for (int q = 0; q < n && n_hunters < max_hunters; ++q) {
        const int k = threat[q], foe = foe0 + k;
        int16_t* dist = hunt_map[k];
        for (int c = 0; c < CELLS; ++c) dist[c] = BIG;
        for (int d = 0; d < 4; ++d) {
            int steps = 1;
            for (int c = s.tank[foe].pos + DIR_DELTA[d]; s.grid[c] == EMPTY || s.grid[c] == WATER;
                 c += DIR_DELTA[d], ++steps)
                if (s.grid[c] == EMPTY) dist[c] = int16_t(steps <= 2 ? 0 : 2 * (steps - 2));
        }
        flood(s, dist);
        int best = -1, best_eta = SP_HUNT_MAX;
        for (int t = 0; t < 3; ++t) {
            if (used[t]) continue;
            const int i = 3 * me + t;
            const bool alive = s.tank[i].alive;
            const int pos = alive ? s.tank[i].pos : s.spawn[i];
            int eta = dist[pos] >= BIG ? BIG : (t == FAST ? dist[pos] * 5 / 8 : dist[pos]);
            if (!alive) eta += 4 * respawn_in(s, i);
            if (alive && progress_cost(i, pos) <= 4 && eta > 8) continue;
            if (prev_target[t] == foe) eta -= 8;
            if (!(t == ARMOR)) eta += 12;
            if (eta < best_eta) { best_eta = eta; best = t; }
        }
        if (best >= 0) {
            ++n_hunters;
            used[best] = true;
            hunt_target[3 * me + best] = foe;
            now_target[best] = foe;
        }
    }
    for (int t = 0; t < 3; ++t) prev_target[t] = now_target[t];
    {
        bool coming = false;
        for (int k = 0; k < 3; ++k) {
            if (!s.tank[foe0 + k].alive) continue;
            int c = M.atk[1 - me][s.tank[foe0 + k].pos];
            if (k == FAST) c = c * 5 / 8;
            coming |= c <= SP_GUARD_RANGE;
        }
        static const int order[3] = {ARMOR, FAST, FIRE};
        const int n_guards = SP_GUARDS;
        for (int q = 0; q < n_guards && q < 3; ++q) {
            const int i = 3 * me + order[q];
            if (coming && hunt_target[i] < 0 && stale_turns < 30) holding[i] = true;
        }
        for (int c = 0; c < CELLS; ++c) post_map[c] = BIG;
        const int fwd = me == 0 ? UP : DOWN;
        const int post = s.base_pos[me] + 3 * DIR_DELTA[fwd];
        for (int d = 0; d < 4; ++d) {
            const int c = post + DIR_DELTA[d];
            if (s.grid[c] == EMPTY) post_map[c] = 0;
        }
        if (s.grid[post] == EMPTY) post_map[post] = 0;
        flood(s, post_map);
    }
}

static inline int tank_cost(const State& s, int i, int pos) {
    const int target = hunt_target[i];
    if (holding[i]) { const int a = post_map[pos]; return a > 240 ? 240 : (i % 3 == FAST ? a * 5 / 8 : a); }
    if (target < 0) return progress_cost(i, pos);
    if (!s.tank[target].alive) return 0;
    int a = hunt_map[target % 3][pos];
    if (a > 240) a = 240;
    return i % 3 == FAST ? a * 5 / 8 : a;
}

static int evaluate(const State& s) {
    if (s.done) {
        if (s.winner < 0) return 0;
        return (s.winner == 0 ? 6000 : -6000) + 10 * (s.base_hp[0] - s.base_hp[1]);
    }
    static const int tv[3] = {SP_TV, SP_TV_FIRE, SP_TV};
    int e[2] = {0, 0};
    for (int seat = 0; seat < 2; ++seat) {
        e[seat] += 100 * s.base_hp[seat] + 8 * s.kills[seat] + 2 * s.stars_eaten[seat];
        for (int k = 0; k < M.n_key[seat]; ++k)
            if (s.grid[M.key_cell[seat][k]] != BRICK && root_grid[M.key_cell[seat][k]] == BRICK)
                e[seat] += M.key_val[seat][k];
    }
    for (int i = 0; i < 6; ++i) {
        const Tank& t = s.tank[i];
        const int seat = i / 3, type = i % 3;
        if (t.alive) {
            e[seat] -= tv[type] * tank_cost(s, i, t.pos) / 4;
            e[seat] += 15 * (t.hp - 1) + SP_LVV * t.level;
        } else {
            e[seat] -= tv[type] * (tank_cost(s, i, s.spawn[i]) + 4 * respawn_in(s, i)) / 4 + 10;
        }
    }
    const int mask = s.star_mask | soon_mask;
    if (mask) {
        for (int k = 0; k < s.n_supply; ++k) {
            if (!((mask >> k) & 1)) continue;
            for (int seat = 0; seat < 2; ++seat) {
                int best = BIG;
                for (int i = 3 * seat; i < 3 * seat + 3; ++i) {
                    if (!s.tank[i].alive || s.tank[i].level >= s.P.max_level) continue;
                    int a = M.sup[k][s.tank[i].pos];
                    if (i % 3 == FAST) a = a * 5 / 8;
                    if (a < best) best = a;
                }
                const int bonus = SP_STARW - best / 2;
                if (bonus > 0) e[seat] += bonus;
            }
        }
    }
    for (int b = 0; b < s.n_bullets; ++b) {
        const Bullet& bl = s.bullet[b];
        int c = bl.pos;
        for (int k = 1; k <= 8; ++k) {
            c += DIR_DELTA[bl.dir];
            const uint8_t g = s.grid[c];
            if (g == WATER) continue;
            if (g == BASE0 || g == BASE1) { e[g - BASE0] -= 70; break; }
            if (g != EMPTY) break;
            int v = -1;
            for (int i = 0; i < 6; ++i)
                if (s.tank[i].alive && s.tank[i].pos == c) v = i;
            if (v >= 0) {
                e[v / 3] -= k <= 2 ? 20 : 5;
                break;
            }
        }
    }
    return e[0] - e[1];
}

struct Scan { bool useful; int prior; bool danger; };

static Scan scan_dir(const State& s, int i, int d) {
    Scan r{false, 0, false};
    const int seat = i / 3;
    int bricks = 0, c = s.tank[i].pos;
    for (int k = 1; k <= 14; ++k) {
        c += DIR_DELTA[d];
        const uint8_t g = s.grid[c];
        if (g == WATER) continue;
        if (g == BRICK) {
            if (bricks == 0) {
                bool key = false;
                for (int q = 0; q < M.n_key[seat]; ++q) key |= M.key_cell[seat][q] == c;
                if (key && k <= 6) { r.useful = true; r.prior = r.prior > 62 ? r.prior : 62; }
                else if (k <= 2) { r.useful = true; r.prior = r.prior > 30 ? r.prior : 30; }
            }
            ++bricks;
            continue;
        }
        if (g == BASE0 + (1 - seat)) {
            if (k <= 6) { r.useful = true; const int p = 96 - 10 * bricks; r.prior = r.prior > p ? r.prior : p; }
            break;
        }
        if (g == STEEL) {
            if (bricks == 0 && k <= 2 && s.tank[i].level >= 2 && s.P.level2_steel) {
                r.useful = true;
                r.prior = r.prior > 25 ? r.prior : 25;
            }
            break;
        }
        if (g != EMPTY) break;
        if (bricks) continue;
        for (int b = 0; b < s.n_bullets; ++b)
            if (s.bullet[b].pos == c && s.bullet[b].dir == (d ^ 1) && k <= 6) {
                r.useful = true;
                r.danger = true;
                r.prior = r.prior > 85 ? r.prior : 85;
            }
        int v = -1;
        for (int j = 0; j < 6; ++j)
            if (s.tank[j].alive && s.tank[j].pos == c) v = j;
        if (v >= 0) {
            if (v / 3 == seat) break;
            r.useful = true;
            const bool armed = can_fire(s, v);
            if (k <= 2 && armed) r.danger = true;
            const int p = k <= 2 ? (armed ? 88 : 99) : (k <= 4 ? 64 : 44);
            r.prior = r.prior > p ? r.prior : p;
            break;
        }
        if (k <= 5 && !r.useful) {
            const int side = (d < 2) ? 1 : STRIDE;
            for (int j = 3 * (1 - seat); j < 3 * (1 - seat) + 3; ++j)
                if (s.tank[j].alive && (s.tank[j].pos == c + side || s.tank[j].pos == c - side)) {
                    r.useful = true;
                    r.prior = 36;
                }
        }
    }
    return r;
}

struct Node {
    int32_t visits;
    float total;
    int32_t child[MAX_ACTS];
    int32_t n[MAX_ACTS];
    float sum[MAX_ACTS];
    float p[MAX_ACTS];
    Cmd act[MAX_ACTS];
    uint8_t n_acts;
};

static int goal_cost(const State& s, int i, int pos) {
    if (hunt_target[i] >= 0) return hunt_map[hunt_target[i] % 3][pos];
    if (holding[i]) return post_map[pos];
    int a = atk_of[i][pos];
    if (s.tank[i].level < s.P.max_level && (s.star_mask | soon_mask)) {
        for (int k = 0; k < s.n_supply; ++k)
            if (((s.star_mask | soon_mask) >> k) & 1) {
                const int b = M.sup[k][pos] + 8;
                if (b < a && M.sup[k][pos] <= SP_STAR_REACH) a = b;
            }
    }
    return a;
}

static void build_actions(Node& nd, const State& s, int i) {
    Cmd list[N_CMDS];
    const int n = legal_commands(s, i, list);
    const Tank& t = s.tank[i];
    Scan sc[4];
    bool danger = false;
    for (int d = 0; d < 4; ++d) { sc[d] = scan_dir(s, i, d); danger |= sc[d].danger; }
    const int here = goal_cost(s, i, t.pos);
    Cmd acts[N_CMDS];
    int prior[N_CMDS], m = 0;
    int ends[N_CMDS], n_ends = 0;
    for (int k = 0; k < n; ++k) {
        const Cmd c = list[k];
        int p;
        if (c == STAY) {
            p = 46;
        } else if (is_fire(c)) {
            if (!sc[c - 5].useful) continue;
            p = sc[c - 5].prior;
        } else if (is_move(c)) {
            const int to = t.pos + DIR_DELTA[c - 1];
            p = 50 + (here - goal_cost(s, i, to)) * 2;
            if (danger && !sc[c - 1].danger && !sc[(c - 1) ^ 1].danger) p += 30;
        } else {
            const int d1 = (c - 9) >> 2, d2 = (c - 9) & 3;
            const int mid = t.pos + DIR_DELTA[d1];
            if (s.grid[mid] != EMPTY) continue;
            const int to = mid + DIR_DELTA[d2];
            if (to == t.pos) {
                if (!danger || sc[d1].danger || sc[d2].danger) continue;
                p = 70;
            } else {
                if (s.grid[to] != EMPTY) continue;
                bool dup = false;
                for (int q = 0; q < n_ends; ++q) dup |= ends[q] == to;
                if (dup) continue;
                ends[n_ends++] = to;
                p = 52 + (here - goal_cost(s, i, to)) * 2;
                if (danger) p += 20;
            }
        }
        acts[m] = c;
        prior[m++] = p;
    }
    for (int a = 1; a < m; ++a)
        for (int b = a; b > 0 && prior[b] > prior[b - 1]; --b) {
            const int tp = prior[b]; prior[b] = prior[b - 1]; prior[b - 1] = tp;
            const Cmd tc = acts[b]; acts[b] = acts[b - 1]; acts[b - 1] = tc;
        }
    if (m > MAX_ACTS) m = MAX_ACTS;
    nd.n_acts = uint8_t(m);
    float z = 0;
    for (int a = 0; a < m; ++a) {
        nd.act[a] = acts[a];
        nd.child[a] = -1;
        nd.n[a] = 0;
        nd.sum[a] = 0;
        nd.p[a] = std::exp(float(prior[a] - prior[0]) / float(SP_PRIOR_T));
        z += nd.p[a];
    }
    for (int a = 0; a < m; ++a) nd.p[a] /= z;
}

static uint64_t rng_state;
static inline uint32_t rng() {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return uint32_t(rng_state >> 16);
}

static Cmd rollout_cmd(const State& s, int i) {
    const Tank& t = s.tank[i];
    const int seat = i / 3;
    const uint32_t r = rng();
    const bool armed = can_fire(s, i);
    if (armed && (r & 7) != 0) {
        for (int d = 0; d < 4; ++d) {
            int c = t.pos, bricks = 0;
            for (int k = 1; k <= 4; ++k) {
                c += DIR_DELTA[d];
                const uint8_t g = s.grid[c];
                if (g == WATER) continue;
                if (g == BRICK) { if (++bricks > 1) break; continue; }
                if (g == BASE0 + (1 - seat)) return cmd_fire(d);
                if (g != EMPTY) break;
                if (bricks) continue;
                int v = -1;
                for (int j = 0; j < 6; ++j)
                    if (s.tank[j].alive && s.tank[j].pos == c) v = j;
                if (v >= 0) {
                    if (v / 3 != seat && k <= 2) return cmd_fire(d);
                    break;
                }
            }
        }
    }
    const int16_t* dist = hunt_target[i] >= 0 ? hunt_map[hunt_target[i] % 3] : (holding[i] ? post_map : atk_of[i]);
    int pos = t.pos, dirs[2] = {-1, -1};
    const int steps = (i % 3 == FAST) ? 2 : 1;
    for (int k = 0; k < steps; ++k) {
        int best = -1, best_cost = dist[pos];
        if (((r >> (8 + 4 * k)) & 15) < 16 / SP_ROLLOUT_RANDOM) {
            const int d = (r >> (16 + 2 * k)) & 3;
            if (s.grid[pos + DIR_DELTA[d]] == EMPTY) best = d;
        } else {
            for (int d = 0; d < 4; ++d) {
                const int to = pos + DIR_DELTA[d];
                if (dist[to] < best_cost) { best_cost = dist[to]; best = d; }
            }
        }
        if (best < 0) break;
        if (s.grid[pos + DIR_DELTA[best]] == BRICK) {
            if (k == 0 && armed) return cmd_fire(best);
            break;
        }
        dirs[k] = best;
        pos += DIR_DELTA[best];
    }
    if (dirs[0] < 0) return STAY;
    if (dirs[1] < 0) return cmd_move(dirs[0]);
    return cmd_move2(dirs[0], dirs[1]);
}

static std::vector<Node> pool;
static int pool_used;
static int last_advanced_turn = -1;
static int last_advanced_seat = -1;
static bool history_broken = false;
static bool has_cached_pred = false;
static int cached_turn = -1;
static Orders cached_pred{};

static inline int new_node() {
    if (pool_used >= int(pool.size())) return -1;
    Node& nd = pool[pool_used];
    nd.visits = 0;
    nd.total = 0;
    nd.n_acts = 0;
    return pool_used++;
}

static inline int select_action(const Node& nd) {
    if (nd.visits == 0) return 0;
    const float sq = std::sqrt(float(nd.visits)) * (SP_UCB / 100.0f);
    const float fpu = nd.total / float(nd.visits) - SP_FPU / 100.0f;
    int best = 0;
    float best_u = -1e9f;
    for (int a = 0; a < nd.n_acts; ++a) {
        const float q = nd.n[a] ? nd.sum[a] / float(nd.n[a]) : fpu;
        const float u = q + sq * nd.p[a] / float(1 + nd.n[a]);
        if (u > best_u) { best_u = u; best = a; }
    }
    return best;
}

inline void init(const State& s, int me) {
    M.valid = false;
    for (int t = 0; t < 3; ++t) prev_target[t] = -1;
    for (int j = 0; j < 6; ++j) { still[j] = 0; still_pos[j] = -1; }
    stale_turns = 0;
    stale_hp[0] = stale_hp[1] = stale_kills[0] = stale_kills[1] = -1;
    stale_walls = 0;
    last_advanced_turn = -1;
    last_advanced_seat = me;
    history_broken = false;
    has_cached_pred = false;
    cached_turn = -1;
    const size_t want = size_t(SP_BUDGET) / SP_DEPTH * 6 + 64;
    if (pool.size() != (want < 600000 ? want : 600000)) pool.assign(want < 600000 ? want : 600000, Node{});
    build_maps(s);
}

inline bool advance_history(const State& s, int me) {
    if (history_broken || me != last_advanced_seat) {
        history_broken = true;
        return false;
    }
    if (s.turn == last_advanced_turn) return true;
    if (last_advanced_turn >= 0 && s.turn != last_advanced_turn + 1) {
        history_broken = true;
        return false;
    }
    build_maps(s);
    build_tank_maps(s);
    assign_roles(s, me);
    last_advanced_turn = s.turn;
    has_cached_pred = false;
    return true;
}

inline Orders decide_budgeted(const State& s, int me, double cap_ms, double min_left_ms, bool& completed) {
    completed = false;
    if (!advance_history(s, me)) return Orders{};
    if (has_cached_pred && cached_turn == s.turn) {
        completed = true;
        return cached_pred;
    }
    const double start_used = tank::budget_used();
    std::memcpy(root_grid, s.grid, sizeof(root_grid));
    soon_mask = 0;
    {
        const int t = s.turn;
        int next = s.P.supply_first;
        if (t >= next) next += ((t - s.P.supply_first) / s.P.supply_period + 1) * s.P.supply_period;
        if (next - t <= 8) soon_mask = ((1 << s.n_supply) - 1) & ~s.star_mask;
    }
    rng_state = 0x9E3779B97F4A7C15ULL ^ (uint64_t(s.turn) * 0x100000001B3ULL) ^ s.wall_hash;
    for (int k = 0; k < 4; ++k) rng();

    pool_used = 0;
    int root[6];
    for (int i = 0; i < 6; ++i) root[i] = new_node();

    int steps = 0, sims = 0;
    struct Visit { int32_t node; int8_t act; };
    Visit path[6][SP_DEPTH];
    int path_len[6];
    for (;;) {
        if (steps + SP_DEPTH > SP_BUDGET) break;
        if ((sims & 15) == 0 && (cap_ms > 0.0 || min_left_ms > 0.0)) {
            if ((cap_ms > 0.0 && tank::budget_used() - start_used >= cap_ms) ||
                (min_left_ms > 0.0 && tank::budget_left() < min_left_ms)) {
                return Orders{};
            }
        }
        State st = s;
        int cur[6];
        bool expanded[6] = {};
        for (int i = 0; i < 6; ++i) { cur[i] = root[i]; path_len[i] = 0; }
        int e_sum = 0, depth_done = 0;
        for (int depth = 0; depth < SP_DEPTH && !st.done; ++depth) {
            Orders o[2];
            for (int i = 0; i < 6; ++i) {
                if (!st.tank[i].alive) continue;
                Cmd c;
                if (cur[i] >= 0) {
                    Node& nd = pool[cur[i]];
                    if (nd.n_acts == 0) build_actions(nd, st, i);
                    const int a = select_action(nd);
                    c = nd.act[a];
                    path[i][path_len[i]++] = Visit{cur[i], int8_t(a)};
                    if (nd.child[a] < 0 && !expanded[i] && nd.n[a] > 0) {
                        nd.child[a] = new_node();
                        expanded[i] = true;
                    }
                    cur[i] = nd.child[a];
                } else {
                    c = rollout_cmd(st, i);
                }
                o[i / 3].cmd[i % 3] = c;
            }
            step(st, o[0], o[1]);
            ++steps;
            ++depth_done;
            e_sum += evaluate(st);
            if (st.done) e_sum += (SP_DEPTH - depth_done) * evaluate(st);
        }
        const int e = e_sum / SP_DEPTH;
        const float v = float(e) / (float(SP_SQUASH) + float(e < 0 ? -e : e));
        for (int i = 0; i < 6; ++i) {
            const float vi = i < 3 ? v : -v;
            for (int k = 0; k < path_len[i]; ++k) {
                Node& nd = pool[path[i][k].node];
                nd.visits += 1;
                nd.total += vi;
                nd.n[path[i][k].act] += 1;
                nd.sum[path[i][k].act] += vi;
            }
        }
        ++sims;
    }

    Orders out;
    for (int type = 0; type < 3; ++type) {
        const Node& nd = pool[root[tank_id(me, type)]];
        int best = -1;
        for (int a = 0; a < nd.n_acts; ++a)
            if (best < 0 || nd.n[a] > nd.n[best] ||
                (nd.n[a] == nd.n[best] && nd.n[a] > 0 && nd.sum[a] > nd.sum[best]))
                best = a;
        if (best >= 0) out.cmd[type] = nd.act[best];
    }
    for (int round = 0; round < 3; ++round) {
        Orders o[2];
        o[me] = out;
        for (int type = 0; type < 3; ++type) {
            const Node& nd = pool[root[tank_id(1 - me, type)]];
            int best = -1;
            for (int a = 0; a < nd.n_acts; ++a)
                if (best < 0 || nd.n[a] > nd.n[best]) best = a;
            if (best >= 0) o[1 - me].cmd[type] = nd.act[best];
        }
        State st = s;
        EventLog log;
        step(st, o[0], o[1], &log);
        int culprit = -1;
        for (const Event& e : log.list)
            if ((e.type == EV_HIT || e.type == EV_HIT_SWAP) && e.a / 3 == me && e.b / 3 == me &&
                is_fire(out.cmd[e.b % 3]))
                culprit = e.b;
        if (culprit < 0) break;
        const Node& nd = pool[root[culprit]];
        int best = -1;
        for (int a = 0; a < nd.n_acts; ++a)
            if (!is_fire(nd.act[a]) && (best < 0 || nd.n[a] > nd.n[best])) best = a;
        out.cmd[culprit % 3] = best >= 0 ? nd.act[best] : STAY;
    }
    completed = true;
    has_cached_pred = true;
    cached_turn = s.turn;
    cached_pred = out;
    return out;
}

inline Orders decide(const State& s, int me) {
    bool ok = false;
    return decide_budgeted(s, me, 0.0, 0.0, ok);
}

}  // namespace m_sparring
}  // namespace v2_opp_models

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <queue>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wall"
#pragma clang diagnostic ignored "-Wextra"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wall"
#pragma GCC diagnostic ignored "-Wextra"
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wshadow"
#endif

namespace v2_opp_models {

namespace m_astra {
// Final entry: coordinated opening supply routes, marginal terrain-clearing
// value, selective projectile pressure, and joint attack/defense allocation.
// Exact simultaneous-action matrices with three-turn tactical rollouts;
// CPU-budget guard retains a legal one-turn fallback.
#include "tank.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <queue>
#include <vector>
#include <cstdio>
using namespace tank;
namespace ai {
constexpr float INF=10000;
struct Context { float field[6][CELLS]; float grad[6]; float attack[2][2][CELLS]; float sd[2][MAX_SUPPLY][CELLS]; float ed[6][CELLS]; int occ[CELLS]; float wallval[CELLS]; int walls[CELLS],nw; uint64_t wh; int me; } ctx;
int hist[6][CELLS];int opening[6];
unsigned rng=7123671;
unsigned rnd(){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
int md(int a,int b){return std::abs(cell_x(a)-cell_x(b))+std::abs(cell_y(a)-cell_y(b));}
void dijkstra(const State&s,float* d,bool steel,float speed){
 using P=std::pair<float,int>;std::priority_queue<P,std::vector<P>,std::greater<P>>q;
 for(int y=0;y<s.P.size;y++)for(int x=0;x<s.P.size;x++){int c=cell_of(x,y);if(d[c]<INF)q.push({d[c],c});}
 while(!q.empty()){auto [v,c]=q.top();q.pop();if(v>d[c]+.001)continue;
  int gc=s.grid[c];float cost=1/speed+(gc==BRICK?1.8f:gc==STEEL?2.0f:0);
  for(int k=0;k<4;k++){int n=c+DIR_DELTA[k],g=s.grid[n];if(g!=EMPTY&&g!=BRICK&&!(g==STEEL&&steel))continue;
   float nv=v+cost;if(nv<d[n]){d[n]=nv;q.push({nv,n});}}
 }
}
void setup(const State&s,int me){
 ctx.me=me;ctx.nw=0;ctx.wh=s.wall_hash;std::fill(ctx.occ,ctx.occ+CELLS,-1);for(int i=0;i<6;i++)if(s.tank[i].alive)ctx.occ[s.tank[i].pos]=i;
 for(int seat=0;seat<2;seat++)for(int st=0;st<2;st++){
  float* d=ctx.attack[seat][st];std::fill(d,d+CELLS,INF);
  int base=s.base_pos[1-seat];
  for(int dir=0;dir<4;dir++){float cost=0;int len=0;for(int c=base+DIR_DELTA[dir];s.grid[c]!=OUTSIDE;c+=DIR_DELTA[dir]){
   int g=s.grid[c];if(g==BASE0||g==BASE1||(g==STEEL&&!st))break;len++;cost+=(g==BRICK||g==STEEL)?1.9f:0;
   if(g!=WATER)d[c]=cost+len*.75f;
   int blocker=ctx.occ[c];if(blocker>=0)cost+=(blocker/3==seat?2.0f:6.0f);}}
  dijkstra(s,d,st,1);
 }
 for(int st=0;st<2;st++)for(int k=0;k<s.n_supply;k++){float*d=ctx.sd[st][k];std::fill(d,d+CELLS,INF);d[s.supply[k]]=0;dijkstra(s,d,st,1);}

 if(s.turn==0){for(int seat=0;seat<2;seat++){
  float best=1e9;for(int a=0;a<3;a++)for(int b=0;b<3;b++)for(int c=0;c<3;c++)if(a!=b&&a!=c&&b!=c){
   int z[3]={a,b,c};float sum=0,mx=0;
   for(int t=0;t<3;t++){float d=ctx.sd[0][z[t]][s.spawn[seat*3+t]]/(t==0?1.65f:1.f);sum+=d;mx=std::max(mx,d);}
   if(sum+.5f*mx<best){best=sum+.5f*mx;for(int t=0;t<3;t++)opening[seat*3+t]=z[t]+1;}
  }
 }}
 for(int j=0;j<6;j++){
  float*d=ctx.ed[j];std::fill(d,d+CELLS,INF);if(!s.tank[j].alive)continue;
  int p=s.tank[j].pos;d[p]=1;
  for(int k=0;k<4;k++)for(int n=1,c=p+DIR_DELTA[k];n<=5;n++,c+=DIR_DELTA[k]){
   if(s.grid[c]!=EMPTY&&s.grid[c]!=WATER)break;
   if(s.grid[c]==EMPTY)d[c]=n*.65f;
  }
  dijkstra(s,d,false,1);
 }
 for(int seat=0;seat<2;seat++){
  float util[3][8];
  for(int t=0;t<3;t++){int i=3*seat+t;const Tank&a=s.tank[i];int p=a.alive?a.pos:s.spawn[i];float speed=t==0?1.65f:1;
   util[t][0]=34-1.6f*ctx.attack[seat][a.level>=2][p]/speed;
   for(int k=0;k<s.n_supply;k++){
    float dis=ctx.sd[a.level>=2][k][p]/speed;
    int wait=(s.star_mask>>k&1)?0:(s.turn<10?11-s.turn:21-(s.turn-10)%20);
    float val=33-2.25f*dis-3.6f*std::max(0.0f,wait-dis);
    if(a.level>=2)val=-1000;
    if(a.level==0)val+=7;else val-=12;
    if(t==0)val+=3;
    util[t][k+1]=val;
   }
   for(int e=0;e<3;e++){
    int j=(1-seat)*3+e;float bd=ctx.attack[1-seat][s.tank[j].level>=2][s.tank[j].pos];
    int home=md(s.tank[j].pos,s.base_pos[seat]);float threat=std::max(0,8-home)*4.5f;
    float dis=ctx.ed[j][p]/speed;
    util[t][s.n_supply+1+e]=s.tank[j].alive&&home<=7?40+threat-2.5f*dis:-1000;
   }
  }
  int goals[3]={};float best=-1e9;
  for(int a=0;a<=s.n_supply+3;a++)for(int b=0;b<=s.n_supply+3;b++)for(int c=0;c<=s.n_supply+3;c++){
   if((a&&a==b)||(a&&a==c)||(b&&b==c))continue;
   int nd=(a>s.n_supply)+(b>s.n_supply)+(c>s.n_supply);
   float v=util[0][a]+util[1][b]+util[2][c]-std::max(0,nd-1)*24;if(v>best){best=v;goals[0]=a;goals[1]=b;goals[2]=c;}}
  for(int t=0;t<3;t++){int i=seat*3+t;const Tank&a=s.tank[i];float speed=t==0?1.65f:1;int goal=goals[t];if(s.turn<11||(s.turn<17&&a.level==0&&(s.star_mask>>(opening[i]-1)&1)))goal=opening[i];ctx.grad[i]=(goal==0?1.6f:goal<=s.n_supply?2.25f:2.5f)/speed;
   for(int c=0;c<CELLS;c++){
    float atk=34-1.6f*std::min(40.f,ctx.attack[seat][a.level>=2][c]/speed);
    float v=atk;
    if(goal&&goal<=s.n_supply){int k=goal-1;float dis=ctx.sd[a.level>=2][k][c]/speed;v=47-2.25f*std::min(40.f,dis);}
    if(goal>s.n_supply){int j=(1-seat)*3+goal-s.n_supply-1;v=50-2.5f*std::min(40.f,ctx.ed[j][c]/speed);}
    ctx.field[i][c]=v;
   }
  }
 }
 // Credit terrain changes immediately, including bullets consumed this turn.
 for(int c=0;c<CELLS;c++)if(s.grid[c]==BRICK||s.grid[c]==STEEL){
  ctx.walls[ctx.nw++]=c;float vv[2]={};
  for(int i=0;i<6;i++)if(s.tank[i].alive){int p=s.tank[i].pos;int d=md(p,c);float gain=ctx.field[i][c]-ctx.field[i][p];
   if(d<=6&&gain>0)vv[i/3]=std::max(vv[i/3],std::max(0.f,(gain-ctx.grad[i]*d)*1.2f+.3f));
  }
  if(md(c,s.base_pos[0])<=2)vv[1]+=7;
  if(md(c,s.base_pos[1])<=2)vv[0]+=7;
  ctx.wallval[c]=vv[0]-vv[1];
 }
}
float bulletval(const State&s,const Bullet&b){
 int seat=seat_of(b.owner),pos=b.pos;
 float val=0;
 for(int n=1;n<=s.P.size+1;n++){
  pos+=DIR_DELTA[b.dir];int g=s.grid[pos];if(g==OUTSIDE)break;
  if(g==BRICK||(g==STEEL&&b.steel)){
   float gain=ctx.wallval[pos]*(seat==0?1:-1);
   val=gain;break;
  }
  if(g==STEEL)break;
  if(g==BASE0||g==BASE1){int side=g-BASE0;val=(side!=seat?1.f:-1.f)*135.f/(1+.035f*n);break;}
  int hit=tank_at(s,pos);
  if(hit>=0){
   int free=0;for(int k=0;k<4;k++)if((k/2)!=(b.dir/2)&&s.grid[pos+DIR_DELTA[k]]==EMPTY&&tank_at(s,pos+DIR_DELTA[k])<0)free++;
   float p=(n<=2?.22f:.025f);if(free==0)p=(n<=2?.7f:.12f);
   if(can_fire(s,hit))p*=.55f;
   float damage=16+(s.tank[hit].hp==1?45.f:0);
   val=damage*p*(seat_of(hit)==seat?-1.f:1.f);break;
  }
 }
 return seat==0?val:-val;
}
float eval(const State&s){
 if(s.done)return s.winner==0?1e6f:s.winner==1?-1e6f:0;
 float z=(s.base_hp[0]-s.base_hp[1])*180.f+(s.kills[0]-s.kills[1])*28.f+(s.stars_eaten[0]-s.stars_eaten[1])*2;
 for(int i=0;i<6;i++){
  const Tank&t=s.tank[i];float v;
  if(!t.alive)v=-3*respawn_in(s,i);
  else {
   v=40+t.hp*15+t.level*8+ctx.field[i][t.pos];
   if(can_fire(s,i))v+=1.4f;
   int base=s.base_pos[1-i/3];int dir=-1;
   if(cell_x(base)==cell_x(t.pos))dir=base>t.pos?DOWN:UP;
   if(cell_y(base)==cell_y(t.pos))dir=base>t.pos?RIGHT:LEFT;
   if(dir>=0){
    bool clear=true;int dis=md(base,t.pos);
    for(int c=t.pos+DIR_DELTA[dir];c!=base;c+=DIR_DELTA[dir])if(s.grid[c]==BRICK||s.grid[c]==STEEL||tank_at(s,c)>=0){clear=false;break;}
    if(clear)v+=100.f/(1+dis*.35f)*(t.level==0&&i%3!=FIRE?.8f:1.f);
   }
   for(int j=0;j<6;j++)if(seat_of(j)!=seat_of(i)&&!s.tank[j].alive&&s.spawn[j]==t.pos)v-=respawn_in(s,j)<=1?100:15;
   // Only a modest exploration penalty; do not abandon productive siege squares.
   v-=std::min(8,hist[i][t.pos])*.11f;
  }
  z+=(i<3?v:-v);
 }
 if(s.wall_hash!=ctx.wh)for(int k=0;k<ctx.nw;k++){int c=ctx.walls[k];if(s.grid[c]==EMPTY)z+=ctx.wallval[c];}
 for(int k=0;k<s.n_bullets;k++)z+=bulletval(s,s.bullet[k]);
 return z;
}
float value(const State&s,int seat,const Orders&a,const Orders&b){State n=s;step_as(n,seat,a,b);float v=eval(n);return seat==0?v:-v;}
struct Choice {Cmd c;float v;};
struct Pool{std::vector<Orders> a;void add(Orders x){for(auto y:a)if(x==y)return;a.push_back(x);}};
Orders improve(const State&s,int seat,Orders own,const Orders&enemy, std::array<std::vector<Choice>,3>*rank=nullptr){
 for(int t=0;t<3;t++){
  Cmd cmds[N_CMDS];int n=legal_commands(s,seat*3+t,cmds);float best=-1e20;Cmd bc=0;std::vector<Choice>ls;
  for(int k=0;k<n;k++){Orders a=own;a.cmd[t]=cmds[k];float v=value(s,seat,a,enemy);ls.push_back({cmds[k],v});if(v>best+1e-4){best=v;bc=cmds[k];}}
  own.cmd[t]=bc;
  if(rank){std::sort(ls.begin(),ls.end(),[](Choice a,Choice b){return a.v>b.v;});(*rank)[t]=ls;}
 }
 return own;
}
}
void init(const State&s,int me){using namespace ai;for(auto &row:hist)std::fill(row,row+CELLS,0);rng=7123671+me;}
Orders decide(const State&s,int me){
 using namespace ai;setup(s,me);
 for(int i=0;i<6;i++)if(s.tank[i].alive)hist[i][s.tank[i].pos]++;
 Orders a,b;
 a=improve(s,me,a,b);b=improve(s,1-me,b,a);
 Pool pa,pb;pa.add(a);pb.add(b);pb.add(Orders{});
 std::array<std::vector<Choice>,3> ra,rb;
 for(int it=0;it<3;it++){
  a=improve(s,me,a,b,&ra);pa.add(a);
  b=improve(s,1-me,b,a,&rb);pb.add(b);
 }
 for(int t=0;t<3;t++){
  for(int k=0;k<std::min(4,(int)ra[t].size());k++){Orders x=a;x.cmd[t]=ra[t][k].c;pa.add(x);}
  for(int k=0;k<std::min(4,(int)rb[t].size());k++){Orders x=b;x.cmd[t]=rb[t][k].c;pb.add(x);}
 }
 // Include coordinated variants; a single best reply cannot express simultaneous dodges.
 for(int k=0;k<9;k++){
  Orders x=a,y=b;for(int t=0;t<3;t++){int r=(k/(t==0?1:t==1?3:1)+t)%3;if(r<(int)ra[t].size())x.cmd[t]=ra[t][r].c;if(r<(int)rb[t].size())y.cmd[t]=rb[t][r].c;}pa.add(x);pb.add(y);
 }
 int na=pa.a.size(),nb=pb.a.size();float mat[32][32];
 for(int i=0;i<na;i++)for(int j=0;j<nb;j++)mat[i][j]=value(s,me,pa.a[i],pb.a[j]);
 // Fictitious play gives a robust mixed policy for the simultaneous-action game.
 float sa[32]={},sb[32]={};int ca[32]={},cb[32]={};int bi=0,bj=0;
 for(int it=0;it<160;it++){
  ca[bi]++;cb[bj]++;
  for(int i=0;i<na;i++)sa[i]+=mat[i][bj];
  for(int j=0;j<nb;j++)sb[j]+=mat[bi][j];
  bi=0;bj=0;for(int i=1;i<na;i++)if(sa[i]>sa[bi])bi=i;for(int j=1;j<nb;j++)if(sb[j]<sb[bj])bj=j;
 }
 int sel=0;float bv=-1e20;
 for(int i=0;i<na;i++){
  float v=0,w=1e20;for(int j=0;j<nb;j++){v+=mat[i][j]*cb[j]/160.f;w=std::min(w,mat[i][j]);}
  v=.85f*v+.15f*w;
  if(v>bv){bv=v;sel=i;}
 }

 // Extend the most relevant simultaneous choices through three full turns.
 std::vector<int> ia,ib;
 for(int i=0;i<na;i++)ia.push_back(i);
 for(int j=0;j<nb;j++)ib.push_back(j);
 float ar[64]={},br[64]={};
 for(int i=0;i<na;i++){float w=1e20;for(int j=0;j<nb;j++){ar[i]+=mat[i][j]*cb[j]/160.f;w=std::min(w,mat[i][j]);}ar[i]=ar[i]*.85f+.15f*w;}
 for(int j=0;j<nb;j++){float w=-1e20;for(int i=0;i<na;i++){br[j]+=mat[i][j]*ca[i]/160.f;w=std::max(w,mat[i][j]);}br[j]=br[j]*.85f+.15f*w;}
 std::sort(ia.begin(),ia.end(),[&](int x,int y){return ar[x]>ar[y];});
 std::sort(ib.begin(),ib.end(),[&](int x,int y){return br[x]<br[y];});
 ia.erase(std::remove(ia.begin(),ia.end(),sel),ia.end());ia.insert(ia.begin(),sel);
 ia.resize(std::min(12,(int)ia.size()));ib.resize(std::min(10,(int)ib.size()));
 float deep[12][12];int nr=ia.size(),nc=ib.size();
 for(int x=0;x<nr;x++)for(int y=0;y<nc;y++){
  if(budget_left()<6)return pa.a[sel];
  State n=s;step_as(n,me,pa.a[ia[x]],pb.a[ib[y]]);
  float v=eval(n)*(me==0?1:-1)*.25f;
  for(int depth=0;depth<2&&!n.done;depth++){
   Orders aa,bb;
   aa=improve(n,me,aa,bb);bb=improve(n,1-me,bb,aa);
   Orders aa2=improve(n,me,aa,bb);
   step_as(n,me,aa2,bb);
   v+=eval(n)*(me==0?1:-1)*(depth==0?.30f:.45f);
  }
  deep[x][y]=n.done?eval(n)*(me==0?1:-1):v;
 }
 std::fill(sa,sa+32,0);std::fill(sb,sb+32,0);std::fill(ca,ca+32,0);std::fill(cb,cb+32,0);bi=bj=0;
 for(int it=0;it<200;it++){
  ca[bi]++;cb[bj]++;
  for(int i=0;i<nr;i++)sa[i]+=deep[i][bj];
  for(int j=0;j<nc;j++)sb[j]+=deep[bi][j];
  bi=bj=0;for(int i=1;i<nr;i++)if(sa[i]>sa[bi])bi=i;for(int j=1;j<nc;j++)if(sb[j]<sb[bj])bj=j;
 }
 bv=-1e20;
 for(int i=0;i<nr;i++){
  float v=0,w=1e20;for(int j=0;j<nc;j++){v+=deep[i][j]*cb[j]/200.f;w=std::min(w,deep[i][j]);}
  v=.85f*v+.15f*w;if(v>bv){bv=v;sel=ia[i];}
 }
 return pa.a[sel];
}
}  // namespace m_astra

namespace m_soluf {
inline double g_start_used = 0.0;
inline double g_cap_ms = 35.0;
inline double g_virt_budget = 50.0;
inline bool g_aborted = false;
inline double budget_left() {
    const double real_left = tank::budget_left();
    const double elapsed = tank::budget_used() - g_start_used;
    if (elapsed >= g_cap_ms || real_left < 11.0) {
        g_aborted = true;
        return 0.0;
    }
    const double priv = g_virt_budget - elapsed;
    return priv > 0.0 ? priv : 0.0;
}
// Coordinated tank bot: supply control, a committed fast flanker, and adaptive support.
// Supply assignments account for opposing arrival times and chassis-specific contest risk.
// Fire tanks discount incidental chases while retaining critical defensive interceptions.
// Exact joint-action simulation combines strategic rollouts with nested simultaneous games.
// Shared action rankings avoid repeated work; every search retains a legal budget fallback.
#include "tank.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <queue>
#include <utility>
#include <vector>
#include <cstdio>
#include <unordered_map>
using namespace tank;
namespace bot {
constexpr float INF=10000;
float bd[6][CELLS], sd[6][MAX_SUPPLY][CELLS], hd[6][3][CELLS], field[6][CELLS];
int goal[6], previous[6];float anchor[6];
uint64_t rng=123456789;
uint64_t random64(){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;return rng;}
float rand01(){return (random64()>>40)*(1.0f/16777216);}
int md(int a,int b){return std::abs(cell_x(a)-cell_x(b))+std::abs(cell_y(a)-cell_y(b));}
int direction(int a,int b){if(a==b)return -1;if(cell_x(a)==cell_x(b))return a>b?0:1;if(cell_y(a)==cell_y(b))return a>b?2:3;return -1;}
bool clear(const State&s,int a,int b){int d=direction(a,b);if(d<0)return false;for(int p=a+DIR_DELTA[d];p!=b;p+=DIR_DELTA[d])if(s.grid[p]!=EMPTY&&s.grid[p]!=WATER)return false;return true;}
void dijkstra(const State&s,int i,float *dist,const std::vector<std::pair<int,float>>& seeds){
 for(int p=0;p<CELLS;p++)dist[p]=INF;
 using Node=std::pair<float,int>;
 std::priority_queue<Node,std::vector<Node>,std::greater<Node>>q;
 for(auto [p,v]:seeds)if(v<dist[p]){dist[p]=v;q.emplace(v,p);}
 float walk=type_of(i)==FAST?.58f:1.f;
 while(!q.empty()){
  auto [v,p]=q.top();q.pop();if(v>dist[p]+.001f)continue;
  int g=s.grid[p];float extra=g==BRICK?2.f:g==STEEL?3.f:0.f;
  for(int d=0;d<4;d++){
   int n=p+DIR_DELTA[d];if(n<0||n>=CELLS)continue;
   int ng=s.grid[n];if(ng==OUTSIDE||ng==WATER||ng==BASE0||ng==BASE1||(ng==STEEL&&s.tank[i].level<2))continue;
   float nv=v+walk+extra;
   if(nv<dist[n]){dist[n]=nv;q.emplace(nv,n);}
  }
 }
}
void prepare(const State&s){
 for(int i=0;i<6;i++){
  int side=seat_of(i),base=s.base_pos[1-side];std::vector<std::pair<int,float>> seeds;
  for(int d=0;d<4;d++){
   int walls=0,range=0;
   for(int p=base+DIR_DELTA[d];p>=0&&p<CELLS;p+=DIR_DELTA[d]){
    int g=s.grid[p];if(g==OUTSIDE||g==BASE0||g==BASE1||(g==STEEL&&s.tank[i].level<2))break;
    range++;if(g==BRICK||g==STEEL)walls++;
    if(g!=WATER)seeds.emplace_back(p,range*(type_of(i)==FAST?1.45f:.85f)+walls*2.0f+((type_of(i)==FAST&&d<2)?5.f:0.f));
   }
  }
  dijkstra(s,i,bd[i],seeds);
  for(int k=0;k<s.n_supply;k++)dijkstra(s,i,sd[i][k],{{s.supply[k],0}});
 }
 for(int i=0;i<6;i++)for(int t=0;t<3;t++){
  int j=(1-seat_of(i))*3+t,p=s.tank[j].pos;
  std::vector<std::pair<int,float>> seeds;
  if(s.tank[j].alive)for(int d=0;d<4;d++)for(int range=1;range<=5;range++){
   int q=p+DIR_DELTA[d]*range;if(q<0||q>=CELLS||s.grid[q]==OUTSIDE)break;
   int g=s.grid[q];if(g==BASE0||g==BASE1)break;if(g==STEEL&&s.tank[i].level<2)break;
   if(g==EMPTY||g==BRICK||g==STEEL)seeds.emplace_back(q,1.0f*range+(g==EMPTY?0.f:2.f));
   if(g==BRICK||g==STEEL)break;
  }
  dijkstra(s,i,hd[i][t],seeds);
 }
 for(int side=0;side<2;side++){
  float options[3][7];int next=s.turn<10?10-s.turn:20-(s.turn-10)%20;
  for(int t=0;t<3;t++){
   int i=side*3+t;int p=s.tank[i].alive?s.tank[i].pos:s.spawn[i];
   options[t][0]=-bd[i][p]*.65f;
   for(int k=0;k<s.n_supply;k++){
    float wait=(s.star_mask&(1<<k))?0.f:float(next+1);
    float eta=sd[i][k][p],enemy=INF;
    for(int j=(1-side)*3;j<(1-side)*3+3;j++)if(s.tank[j].alive&&s.tank[j].level<2)enemy=std::min(enemy,sd[j][k][s.tank[j].pos]);
    float value=(s.tank[i].level==0?17.f:0.f)-1.5f*std::max(eta,wait);
    if(enemy+.5f<eta)value-=std::min(18.f,(eta-enemy)*(t==0?4.f:t==2?1.f:2.f));
    if(!s.tank[i].alive)value=-INF;
    if(s.tank[i].level>=2)value=-INF;
    options[t][k+1]=value;
   }
   for(int e=0;e<3;e++){
    int j=(1-side)*3+e;
    float threat=-INF;
    if(s.tank[j].alive){
     int dist=md(s.tank[j].pos,s.base_pos[side]);
     if(dist<=7){threat=27.f-2.f*dist+3.f*s.tank[j].level;
      if(clear(s,s.tank[j].pos,s.base_pos[side]))threat+=18.f;
     }
    }
    options[t][4+e]=threat-1.5f*hd[i][e][p]-(t==1?8.f:0.f);
    if(t==0||!s.tank[i].alive)options[t][4+e]=-INF;
   }
  }
  float best=-INF*10;int choice[3]={};
  for(int a=0;a<7;a++)for(int b=0;b<7;b++)for(int c=0;c<7;c++){
   if((a&&a==b)||(a&&a==c)||(b&&b==c))continue;
   float v=options[0][a]+options[1][b]+options[2][c];
   if(v>best){best=v;choice[0]=a;choice[1]=b;choice[2]=c;}
  }
  for(int t=0;t<3;t++){
   int i=side*3+t;goal[i]=choice[t]-1;
   for(int p=0;p<CELLS;p++)field[i][p]=goal[i]<0?-bd[i][p]:goal[i]<3?-sd[i][goal[i]][p]:-hd[i][goal[i]-3][p];
  }
 }
}
float projectile(const State&s,const Bullet&b){
 int side=seat_of(b.owner),p=b.pos,steps=0;
 for(;;){
  if(p<0||p>=CELLS)return 0;
  int g=s.grid[p];
  if(g==OUTSIDE||g==BRICK||g==STEEL)return 0;
  if(g==BASE0||g==BASE1){
   float value=60.f/(1.f+.08f*steps);
   for(int j=0;j<6;j++)if(seat_of(j)!=side&&s.tank[j].alive){int dd=md(s.tank[j].pos,p);if(dd<steps/2+2)value*=.72f;}
   return (g-BASE0==side?-1.f:1.f)*value;
  }
  for(int j=0;j<6;j++)if(s.tank[j].alive&&s.tank[j].pos==p){
   int escapes=0;for(int d=0;d<4;d++){int n=p+DIR_DELTA[d];if(s.grid[n]==EMPTY&&tank_at(s,n)<0)escapes++;}
   float value=(s.tank[j].hp==1?19.f:9.f)/(1.f+.35f*steps);
   if(steps>0)value*=escapes? .3f:.9f;
   if(steps>0&&can_fire(s,j)&&direction(p,b.pos)>=0)value*=.6f;
   return (seat_of(j)==side?-1.f:1.f)*value;
  }
  p+=DIR_DELTA[b.dir];steps++;
 }
}
float evaluate(const State&s,int side){
 if(s.done)return s.winner<0?0.f:(s.winner==side?100000.f:-100000.f);
 float v=140.f*(s.base_hp[side]-s.base_hp[1-side])+30.f*(s.kills[side]-s.kills[1-side])+4.f*(s.stars_eaten[side]-s.stars_eaten[1-side]);
 for(int i=0;i<6;i++){
  auto&t=s.tank[i];float val;
  if(t.alive){
   val=34.f+11.f*t.hp+14.f*t.level;
   val+=5.f*(std::max(-45.f,field[i][t.pos])-anchor[i]);
   if(clear(s,t.pos,s.base_pos[1-seat_of(i)]))val+=25.f/(1.f+.18f*md(t.pos,s.base_pos[1-seat_of(i)]));
  }else val=-4.f*respawn_in(s,i)-20.f;
  v+=(seat_of(i)==side?1.f:-1.f)*val;
 }
 for(int k=0;k<s.n_bullets;k++)v+=(seat_of(s.bullet[k].owner)==side?1.f:-1.f)*projectile(s,s.bullet[k]);
 return v;
}
void path(const State&s,int i,Cmd c,int&p1,int&p2){
 p1=p2=s.tank[i].pos;
 int d1=-1,d2=-1;if(is_move(c))d1=c-1;else if(is_move2(c)){d1=(c-9)/4;d2=(c-9)%4;}
 if(d1>=0){int n=p1+DIR_DELTA[d1];if(s.grid[n]==EMPTY&&tank_at(s,n)<0)p1=n;}
 p2=p1;if(d2>=0){int n=p2+DIR_DELTA[d2];if(s.grid[n]==EMPTY&&tank_at(s,n)<0)p2=n;}
}
float shot_value(const State&s,int i,int d){
 int p=s.tank[i].pos,side=seat_of(i),steps=0;
 for(int n=p+DIR_DELTA[d];;n+=DIR_DELTA[d]){
  steps++;int g=s.grid[n];if(g==OUTSIDE)return 0;
  if(g==BASE0||g==BASE1)return g-BASE0==side?-200.f:70.f/(1.f+.08f*steps);
  int j=tank_at(s,n);
  if(j>=0){
   if(seat_of(j)==side)return -25.f/(1.f+.1f*steps);
   int exits=0;for(int k=0;k<4;k++)if(s.grid[n+DIR_DELTA[k]]==EMPTY&&tank_at(s,n+DIR_DELTA[k])<0)exits++;
   float value=(s.tank[j].hp==1?20.f:13.f)/(1+.35f*steps);
   if(exits>1)value*=.65f;
   if(can_fire(s,j))value*=.65f;
   return value;
  }
  if(g==BRICK||g==STEEL){
   if(g==STEEL&&s.tank[i].level<2)return 0;
   float gain=field[i][n]-field[i][p];
   float value=std::max(0.f,2.0f*gain-1.f)/(1.f+.2f*steps);
   int base=s.base_pos[1-side];
   if(direction(p,base)==d){
    bool line=true;for(int q=n+DIR_DELTA[d];q!=base;q+=DIR_DELTA[d]){if(s.grid[q]==OUTSIDE||(s.grid[q]==STEEL&&s.tank[i].level<2)){line=false;break;}}
    if(line)value+=12.f/(1.f+.1f*md(p,base));
   }
   int own=s.base_pos[side];if(md(n,own)<=2&&md(p,own)<6)value-=8.f;
   return value;
  }
 }
}
float primitive(const State&s,int i,Cmd c){
 if(!s.tank[i].alive)return 0;
 int p=s.tank[i].pos,p1,p2;path(s,i,c,p1,p2);
 float val=3.2f*(field[i][p2]-field[i][p]);
 bool fire=is_fire(c)&&can_fire(s,i);int fd=fire?c-5:-1;
 if(fire)val+=shot_value(s,i,fd);
 if(c==STAY)val-=.12f;
 if(p2==p&&is_move(c))val-=.4f;
 int damage=0;
 for(int k=0;k<s.n_bullets;k++){
  const auto&b=s.bullet[k];int n=b.pos+DIR_DELTA[b.dir],nn=n+DIR_DELTA[b.dir];
  bool cancel=false;
  if(fire){int f1=p+DIR_DELTA[fd],f2=f1+DIR_DELTA[fd];cancel=(f1==n)||(f1==b.pos&&n==p)||(f2==nn)||(f2==n&&nn==f1);}
  if(cancel)continue;
  bool hit=n==p1||(n==p&&b.pos==p1);
  if(!hit&&s.grid[n]!=BRICK&&s.grid[n]!=STEEL&&s.grid[n]!=OUTSIDE&&tank_at(s,n)<0)hit=nn==p2||(nn==p1&&n==p2);
  if(hit)damage++;
 }
 if(damage)val-=damage*17.f+(damage>=s.tank[i].hp?65.f+15*s.tank[i].level:0.f);
 for(int j=0;j<6;j++)if(seat_of(i)!=seat_of(j)&&s.tank[j].alive&&can_fire(s,j)){
  int e=s.tank[j].pos;
  for(int d=0;d<4;d++){
   int n=e+DIR_DELTA[d],nn=n+DIR_DELTA[d];
   bool hit=(n==p1)||(nn==p2&&s.grid[n]!=BRICK&&s.grid[n]!=STEEL&&tank_at(s,n)<0)||(p1==e&&n==p);
   if(hit){if(fire&&fd==(d^1)&&direction(p,e)==fd)continue;val-=(s.tank[i].hp==1?17.f:7.f);}
  }
 }
 for(int j=0;j<6;j++)if(seat_of(j)!=seat_of(i)&&!s.tank[j].alive&&s.spawn[j]==p2&&respawn_in(s,j)<=1)val-=200;
 if(goal[i]>=0&&goal[i]<3&&p2==s.supply[goal[i]]&&s.tank[i].level<2&&(s.star_mask&(1<<goal[i])))val+=28;
 if(p2==previous[i]&&p2!=p)val-=.18f;
 return val;
}
struct Rated {Cmd c;float v;};
struct Plan {Orders o;float v;};
std::vector<Rated> ranked(const State&s,int i){
 Cmd a[N_CMDS];int n=legal_commands(s,i,a);std::vector<Rated>r;
 for(int k=0;k<n;k++)r.push_back({a[k],primitive(s,i,a[k])});
 std::stable_sort(r.begin(),r.end(),[](auto&a,auto&b){return a.v>b.v;});return r;
}
Orders policy_from_r(const State&s,int side,const std::vector<Rated>* rs){
 Orders o;int p1[3],p2[3];
 for(int t=0;t<3;t++){
  int i=side*3+t;const auto&r=rs[t];float best=-INF;
  for(auto x:r){int a,b;path(s,i,x.c,a,b);float v=x.v;
   for(int j=0;j<t;j++)if(s.tank[side*3+j].alive&&s.tank[i].alive){if(a==p1[j])v-=20;if(b==p2[j])v-=20;}
   if(v>best){best=v;o.cmd[t]=x.c;p1[t]=a;p2[t]=b;}
  }
 }
 return o;
}
Orders policy(const State&s,int side){
 std::vector<Rated> rs[3];for(int t=0;t<3;t++)rs[t]=ranked(s,side*3+t);
 return policy_from_r(s,side,rs);
}
std::vector<Orders> plans(const State&s,int side){
 std::vector<Rated> r[3];for(int t=0;t<3;t++)r[t]=ranked(s,side*3+t);
 std::vector<Plan> all;
 for(int a=0;a<std::min(4,(int)r[0].size());a++)for(int b=0;b<std::min(4,(int)r[1].size());b++)for(int c=0;c<std::min(4,(int)r[2].size());c++){
  Orders o;o.cmd[0]=r[0][a].c;o.cmd[1]=r[1][b].c;o.cmd[2]=r[2][c].c;
  int p1[3],p2[3];float v=r[0][a].v+r[1][b].v+r[2][c].v;
  for(int t=0;t<3;t++)path(s,side*3+t,o.cmd[t],p1[t],p2[t]);
  for(int t=0;t<3;t++)for(int j=t+1;j<3;j++)if(s.tank[side*3+t].alive&&s.tank[side*3+j].alive){if(p1[t]==p1[j])v-=20;if(p2[t]==p2[j])v-=20;}
  all.push_back({o,v});
 }
 std::stable_sort(all.begin(),all.end(),[](auto&a,auto&b){return a.v>b.v;});
 std::vector<Orders>out;
 auto add=[&](Orders o){for(auto q:out)if(q==o)return;out.push_back(o);};
 add(policy_from_r(s,side,r));for(int k=0;k<std::min(14,(int)all.size());k++)add(all[k].o);
 Orders best=out[0];
 for(int t=0;t<3;t++)for(int a=0;a<std::min(7,(int)r[t].size());a++){Orders o=best;o.cmd[t]=r[t][a].c;add(o);}
 add(Orders{});return out;
}
std::vector<Orders> smallplans(const State&s,int side){
 std::vector<Rated> rs[3];for(int t=0;t<3;t++)rs[t]=ranked(s,side*3+t);
 Orders base=policy_from_r(s,side,rs);std::vector<Orders> a{base};
 for(int t=0;t<3;t++){
  const auto&r=rs[t];int got=0;
  for(auto x:r)if(x.c!=base.cmd[t]){Orders q=base;q.cmd[t]=x.c;if(std::find(a.begin(),a.end(),q)==a.end())a.push_back(q);if(++got>=2)break;}
 }
 return a;
}
float subgame(const State&s,int side){
 if(s.done)return evaluate(s,side);
 auto a=smallplans(s,side),b=smallplans(s,1-side);int n=a.size(),m=b.size();
 float M[8][8];for(int i=0;i<n;i++)for(int j=0;j<m;j++){State z=s;step_as(z,side,a[i],b[j]);M[i][j]=evaluate(z,side);}
 double u[8]={},v[8]={},ca[8]={},cb[8]={};int x=0,y=0;
 for(int it=0;it<160;it++){
  if(it>=40){ca[x]++;cb[y]++;}
  for(int i=0;i<n;i++)u[i]+=M[i][y];
  for(int j=0;j<m;j++)v[j]+=M[x][j];
  x=std::max_element(u,u+n)-u;y=std::min_element(v,v+m)-v;
 }
 double ans=0;for(int i=0;i<n;i++)for(int j=0;j<m;j++)ans+=ca[i]*cb[j]*M[i][j];return ans/14400;
}
struct GameMix {std::vector<double> a,b;};
GameMix solvegame(const std::vector<std::vector<float>>&M){
 int n=M.size(),m=M[0].size();
 std::vector<double>u(n,0),v(m,0),ca(n,0),cb(m,0);int x=0,y=0;
 for(int it=0;it<1200;it++){
  if(it>=300){ca[x]++;cb[y]++;}
  for(int j=0;j<n;j++)u[j]+=M[j][y];
  for(int j=0;j<m;j++)v[j]+=M[x][j];
  x=std::max_element(u.begin(),u.end())-u.begin();y=std::min_element(v.begin(),v.end())-v.begin();
 }
 for(double &x:ca)x/=900;
 for(double &x:cb)x/=900;
 return {ca,cb};
}
uint64_t code(Orders o){return o.cmd[0]|(uint64_t(o.cmd[1])<<8)|(uint64_t(o.cmd[2])<<16);}
Orders choose_oracle(const State&s,int side){
 prepare(s);for(int i=0;i<6;i++)anchor[i]=std::max(-45.f,field[i][s.tank[i].alive?s.tank[i].pos:s.spawn[i]]);auto a=plans(s,side),b=plans(s,1-side);
 std::unordered_map<uint64_t,float>cache;cache.reserve(4000);
 auto ev=[&](Orders a,Orders b){
  uint64_t key=code(a)|(code(b)<<24);auto it=cache.find(key);if(it!=cache.end())return it->second;
  State z=s;step_as(z,side,a,b);float first=evaluate(z,side);
  for(int h=0;h<2&&!z.done;h++){Orders u=policy(z,side),v=policy(z,1-side);step_as(z,side,u,v);}
  float ans=.3f*first+.7f*evaluate(z,side);cache.emplace(key,ans);return ans;
 };
 GameMix mix;
 for(int round=0;round<3;round++){
  std::vector<std::vector<float>>M(a.size(),std::vector<float>(b.size()));
  for(int x=0;x<(int)a.size();x++)for(int y=0;y<(int)b.size();y++)M[x][y]=ev(a[x],b[y]);
  mix=solvegame(M);if(round==2||budget_left()<18)break;
  std::vector<std::pair<double,Orders>>sa,sb;
  for(int x=0;x<(int)a.size();x++)if(mix.a[x]>.001)sa.emplace_back(mix.a[x],a[x]);
  for(int y=0;y<(int)b.size();y++)if(mix.b[y]>.001)sb.emplace_back(mix.b[y],b[y]);
  auto prep=[](auto&v){std::sort(v.begin(),v.end(),[](auto&a,auto&b){return a.first>b.first;});if(v.size()>6)v.resize(6);double sum=0;for(auto &x:v)sum+=x.first;for(auto &x:v)x.first/=sum;};prep(sa);prep(sb);
  auto response=[&](int who,Orders best,const std::vector<std::pair<double,Orders>>&support){
   auto val=[&](Orders o){double v=0;for(auto &[p,e]:support)v+=p*(who==side?ev(o,e):-ev(e,o));return v;};
   double current=val(best);
   for(int pass=0;pass<2;pass++)for(int t=0;t<3;t++){
    if(budget_left()<7)return best;
    Cmd list[N_CMDS];int n=legal_commands(s,who*3+t,list);Orders old=best;
    for(int c=0;c<n;c++){Orders trial=old;trial.cmd[t]=list[c];double v=val(trial);if(v>current+.001){current=v;best=trial;}}
   }
   return best;
  };
  int ai=std::max_element(mix.a.begin(),mix.a.end())-mix.a.begin(),bi=std::max_element(mix.b.begin(),mix.b.end())-mix.b.begin();
  Orders ar=response(side,a[ai],sb),br=response(1-side,b[bi],sa);
  if(std::find(a.begin(),a.end(),ar)==a.end())a.push_back(ar);
  if(std::find(b.begin(),b.end(),br)==b.end())b.push_back(br);
 }
 double target=rand01(),sum=0;for(int x=0;x<(int)a.size();x++){sum+=mix.a[x];if(sum>=target)return a[x];}
 return a.back();
}
Orders choose_nested(const State&s,int side){
 prepare(s);for(int i=0;i<6;i++)anchor[i]=std::max(-45.f,field[i][s.tank[i].alive?s.tank[i].pos:s.spawn[i]]);
 auto a=plans(s,side),b=plans(s,1-side);
 int n=a.size(),m=b.size();std::vector<float>matrix(n*m);
 for(int x=0;x<n;x++)for(int y=0;y<m;y++){
  if((y&3)==0&&budget_left()<5)return policy(s,side);
  State z=s;step_as(z,side,a[x],b[y]);float first=evaluate(z,side);
  matrix[x*m+y]=.15f*first+.85f*subgame(z,side);
 }
 std::vector<double>u(n,0),v(m,0),counts(n,0),opp(m,0);int x=0,y=0;
 for(int it=0;it<220;it++){
  counts[x]++;opp[y]++;
  for(int j=0;j<n;j++)u[j]+=matrix[j*m+y];
  for(int j=0;j<m;j++)v[j]+=matrix[x*m+j];
  x=std::max_element(u.begin(),u.end())-u.begin();y=std::min_element(v.begin(),v.end())-v.begin();
 }
 double target=rand01()*220,acc=0;int chosen=n-1;
 for(int j=0;j<n;j++){acc+=counts[j];if(acc>target){chosen=j;break;}}
 return a[chosen];
}
Orders choose(const State&s,int side){
 bool combat=false;
 for(int i=side*3;i<side*3+3;i++)if(s.tank[i].alive){
  for(int j=(1-side)*3;j<(1-side)*3+3;j++)if(s.tank[j].alive){
   int d=md(s.tank[i].pos,s.tank[j].pos);
   if(d<=3||(d<=6&&clear(s,s.tank[i].pos,s.tank[j].pos)))combat=true;
  }
  for(int k=0;k<s.n_bullets;k++)if(md(s.bullet[k].pos,s.tank[i].pos)<=4)combat=true;
 }
 return combat?choose_nested(s,side):choose_oracle(s,side);
}
}
void init(const State&s,int me){bot::rng=0x7d2543a71b9ULL^s.wall_hash^(me*987654321ULL);for(int i=0;i<6;i++)bot::previous[i]=-1;}
Orders decide(const State&s,int me){Orders o=bot::choose(s,me);for(int i=0;i<6;i++)bot::previous[i]=s.tank[i].alive?s.tank[i].pos:-1;return o;}
}  // namespace m_soluf

namespace m_gemini {
inline double g_start_used = 0.0;
inline double g_cap_ms = 24.0;
inline double budget_left() {
    const double real_left = tank::budget_left();
    const double elapsed = tank::budget_used() - g_start_used;
    // 未达上限且剩余预算充裕时返回 30.0，避免 gemini 在 18ms 附近因 budget_left()<=10 提前关掉 3-ply 而失配；
    // 一旦到达 g_cap_ms 或实剩不足 12ms 则返回 0.0 立即收尾，确保 50ms 绝对安全。
    if (elapsed >= g_cap_ms || real_left < 12.0) return 0.0;
    return 30.0;
}
#include "tank.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

using namespace tank;

namespace {

constexpr int INF = 1000000;

struct MapCache {
    // 3 attack lanes per enemy base: 0=Left flank, 1=Center, 2=Right flank
    int dist_lane[6][3][CELLS];
    // Minimum across all 3 lanes
    int dist_atk[6][CELLS];
    // Distance from tank's current pos (or spawn) to cell c
    int dist_from_tank[6][CELLS];
    // Distance from supply k to cell c
    int dist_supply[MAX_SUPPLY][CELLS];
    // Is cell part of seat's base protective ring/wall?
    bool is_base_shield[2][CELLS];
    int base_ray_dist[2][CELLS];
    int base_ray_dir[2][CELLS]; // direction from c toward base[seat]
    int base_ray_lane[2][CELLS]; // 0=left, 1=center, 2=right, -1=none

    // Role assignments per tank 0..5
    int assigned_lane[6];
    int assigned_supply[6];
    int assigned_def_enemy[6];
    int assigned_def_urgency[6];

    // Snapshot of root grid to detect broken walls during lookahead
    uint8_t root_grid[CELLS];
    bool is_atk_wall[2][CELLS];
};

static MapCache G;
static int last_pos_hist[6][6];
static int hist_turn = -1;

inline int manhattan(int c1, int c2) {
    return std::abs(cell_x(c1) - cell_x(c2)) + std::abs(cell_y(c1) - cell_y(c2));
}

inline bool is_enemy_spawn_soon(const State& s, int seat, int cell) {
    int op = 1 - seat;
    for (int t = 0; t < 3; ++t) {
        int i = tank_id(op, t);
        if (s.spawn[i] == cell && !s.tank[i].alive && respawn_in(s, i) <= 1) {
            return true;
        }
    }
    return false;
}

inline bool is_ally_spawn_soon(const State& s, int seat, int self_id, int cell) {
    for (int t = 0; t < 3; ++t) {
        int i = tank_id(seat, t);
        if (i != self_id && s.spawn[i] == cell && !s.tank[i].alive && respawn_in(s, i) <= 1) {
            return true;
        }
    }
    return false;
}

inline void count_ray_obstacles(const State& s, int seat, int c, int& bricks, int& steels) {
    bricks = 0;
    steels = 0;
    int dist = G.base_ray_dist[seat][c];
    if (dist <= 0) return;
    int dir = G.base_ray_dir[seat][c];
    for (int st = 1; st < dist; ++st) {
        uint8_t g = s.grid[c + st * DIR_DELTA[dir]];
        if (g == BRICK) bricks++;
        else if (g == STEEL) steels++;
    }
}

int enemy_base_threat_level(const State& s, int seat, int e) {
    if (!s.tank[e].alive) return 0;
    int epos = s.tank[e].pos;
    if (G.base_ray_dist[seat][epos] > 0) {
        int bricks = 0, steels = 0;
        count_ray_obstacles(s, seat, epos, bricks, steels);
        bool can_st = (s.tank[e].level >= 2 && s.P.level2_steel);
        if (steels == 0 || can_st) {
            if (bricks == 0 && G.base_ray_dist[seat][epos] <= 7) return 3;
            if (bricks <= 1 && G.base_ray_dist[seat][epos] <= 6) return 3;
            if (bricks <= 2 && G.base_ray_dist[seat][epos] <= 6) return 2;
        }
    }
    int eatk = G.dist_atk[e][epos];
    int ey = cell_y(epos);
    bool in_my_half = (seat == 0) ? (ey >= 7) : (ey <= 7);
    bool deep_in_my_half = (seat == 0) ? (ey >= 10) : (ey <= 4);
    if (eatk <= 7 || deep_in_my_half || manhattan(epos, s.base_pos[seat]) <= 5) return 3;
    if (eatk <= 14 || in_my_half) return 2;
    return 0;
}

void spfa_run(int* dist, int* q, bool* in_q, int& head, int& tail,
              const State& s, int seat, int self_id, int move_cost, int wall_cost, bool can_steel, bool add_congestion) {
    int op = 1 - seat;
    while (head != tail) {
        int u = q[head++];
        if (head == CELLS) head = 0;
        in_q[u] = false;
        int du = dist[u];
        for (int dir = 0; dir < 4; ++dir) {
            int v = u + DIR_DELTA[dir];
            uint8_t g = s.grid[v];
            if (g == OUTSIDE || g == WATER || g == BASE0 || g == BASE1) continue;
            if (g == STEEL && !can_steel) continue;
            if (G.is_base_shield[seat][v] && (g == BRICK || g == STEEL)) continue;
            int step_c = (g == EMPTY) ? move_cost : wall_cost;

            if (add_congestion && v != s.tank[self_id].pos) {
                int occ = tank_at(s, v);
                if (occ >= 0 && occ != self_id) {
                    step_c += (seat_of(occ) == seat) ? 5 : 4;
                }
                for (int et = 0; et < 3; ++et) {
                    int eid = tank_id(op, et);
                    if (s.tank[eid].alive && can_fire(s, eid) && manhattan(v, s.tank[eid].pos) == 1) {
                        if (s.tank[self_id].hp <= s.tank[eid].hp) step_c += 3;
                    }
                }
            }

            if (du + step_c < dist[v]) {
                dist[v] = du + step_c;
                if (!in_q[v]) {
                    in_q[v] = true;
                    q[tail++] = v;
                    if (tail == CELLS) tail = 0;
                }
            }
        }
    }
}

void precompute(const State& s) {
    std::memset(&G, 0, sizeof(G));
    std::memcpy(G.root_grid, s.grid, sizeof(s.grid));
    for (int seat = 0; seat < 2; ++seat) {
        for (int c = 0; c < CELLS; ++c) G.base_ray_lane[seat][c] = -1;
    }

    const int n = s.P.size;
    const int R = s.P.ring;

    for (int seat = 0; seat < 2; ++seat) {
        int bpos = s.base_pos[seat];
        int bx = cell_x(bpos), by = cell_y(bpos);
        for (int y = std::max(0, by - R); y <= std::min(n - 1, by + R); ++y) {
            for (int x = std::max(0, bx - R); x <= std::min(n - 1, bx + R); ++x) {
                int c = cell_of(x, y);
                if (c != bpos) G.is_base_shield[seat][c] = true;
            }
        }
        for (int d = 0; d < 4; ++d) {
            int to_base_dir = d ^ 1;
            int lane = (d == LEFT) ? 0 : (d == RIGHT ? 2 : 1);
            for (int k = 1;; ++k) {
                int c = bpos + k * DIR_DELTA[d];
                uint8_t g = s.grid[c];
                if (g == OUTSIDE || g == BASE0 || g == BASE1) break;
                if (k <= 3 && (g == BRICK || g == STEEL)) {
                    G.is_base_shield[seat][c] = true;
                }
                G.base_ray_dist[seat][c] = k;
                G.base_ray_dir[seat][c] = to_base_dir;
                G.base_ray_lane[seat][c] = lane;
            }
        }
    }

    int q[CELLS];
    bool in_q[CELLS] = {};

    // Supply distances
    for (int k = 0; k < s.n_supply; ++k) {
        for (int c = 0; c < CELLS; ++c) G.dist_supply[k][c] = INF;
        int src = s.supply[k];
        int head = 0, tail = 0;
        G.dist_supply[k][src] = 0;
        q[tail++] = src;
        in_q[src] = true;
        while (head != tail) {
            int u = q[head++];
            if (head == CELLS) head = 0;
            in_q[u] = false;
            int du = G.dist_supply[k][u];
            for (int d = 0; d < 4; ++d) {
                int v = u + DIR_DELTA[d];
                uint8_t g = s.grid[v];
                if (G.is_base_shield[0][v] || G.is_base_shield[1][v]) {
                    if (g == BRICK || g == STEEL) continue;
                }
                int w = (g == EMPTY) ? 1 : (g == BRICK ? 3 : INF);
                if (w < INF && du + w < G.dist_supply[k][v]) {
                    G.dist_supply[k][v] = du + w;
                    if (!in_q[v]) {
                        in_q[v] = true;
                        q[tail++] = v;
                        if (tail == CELLS) tail = 0;
                    }
                }
            }
        }
    }

    // Per-tank Dijkstra for the 3 lanes of enemy base and distance from tank
    for (int i = 0; i < 6; ++i) {
        int seat = seat_of(i);
        int op = 1 - seat;
        int spd = s.P.types[type_of(i)].speed;
        int rl = reload_turns(s, i);
        bool can_steel = (s.tank[i].level >= 2 && s.P.level2_steel);
        int move_cost = (spd >= 2) ? 1 : 2;
        int wall_cost = move_cost + 2 + 2 * rl;

        for (int c = 0; c < CELLS; ++c) {
            G.dist_atk[i][c] = INF;
            G.dist_from_tank[i][c] = INF;
            for (int l = 0; l < 3; ++l) G.dist_lane[i][l][c] = INF;
        }

        int bpos = s.base_pos[op];

        for (int d = 0; d < 4; ++d) {
            int check_c = bpos + DIR_DELTA[d];
            if (s.grid[check_c] == OUTSIDE) continue;
            int lane = (d == LEFT) ? 0 : (d == RIGHT ? 2 : 1);
            int head = 0, tail = 0;

            int bricks_b = 0, steels_b = 0;
            for (int k = 1;; ++k) {
                int c = bpos + k * DIR_DELTA[d];
                uint8_t g = s.grid[c];
                if (g == OUTSIDE || g == BASE0 || g == BASE1) break;
                if (steels_b > 0 && !can_steel) break;

                if (g != WATER && (g != STEEL || can_steel)) {
                    int walls_b = bricks_b + steels_b;
                    int shot_interval = 2 + 2 * rl + (k > 2 ? (k - 1) : 0);
                    int post_cost = walls_b * shot_interval;
                    if (k == 1) post_cost += 0;
                    else if (k == 2) post_cost += 1;
                    else post_cost += 2 + (k - 2) * 3;

                    for (int t = 0; t < 3; ++t) {
                        int sp = s.spawn[tank_id(op, t)];
                        if (sp == c) post_cost += 5;
                        else if (c == bpos + DIR_DELTA[d] && sp == bpos + 2 * DIR_DELTA[d]) {
                            post_cost += 3;
                        }
                    }
                    if (g == BRICK || g == STEEL) {
                        post_cost += 2 + 2 * rl;
                    }
                    if (post_cost < G.dist_lane[i][lane][c]) {
                        G.dist_lane[i][lane][c] = post_cost;
                        if (!in_q[c]) {
                            in_q[c] = true;
                            q[tail++] = c;
                            if (tail == CELLS) tail = 0;
                        }
                    }
                }
                if (g == BRICK) bricks_b++;
                else if (g == STEEL) steels_b++;
            }

            spfa_run(G.dist_lane[i][lane], q, in_q, head, tail, s, seat, i, move_cost, wall_cost, can_steel, true);
        }

        for (int c = 0; c < CELLS; ++c) {
            G.dist_atk[i][c] = std::min({G.dist_lane[i][0][c], G.dist_lane[i][1][c], G.dist_lane[i][2][c]});
        }

        int start_c = s.tank[i].alive ? s.tank[i].pos : s.spawn[i];
        int head = 0, tail = 0;
        G.dist_from_tank[i][start_c] = 0;
        q[tail++] = start_c;
        in_q[start_c] = true;
        spfa_run(G.dist_from_tank[i], q, in_q, head, tail, s, seat, i, move_cost, wall_cost, can_steel, false);
    }

    // Role Assignment for each seat
    int next_turn = s.turn + 1;
    int turns_to_spawn = INF;
    if (next_turn <= s.P.supply_first) {
        turns_to_spawn = s.P.supply_first - next_turn;
    } else {
        int rem = (next_turn - s.P.supply_first) % s.P.supply_period;
        turns_to_spawn = (rem == 0) ? 0 : (s.P.supply_period - rem);
    }

    for (int seat = 0; seat < 2; ++seat) {
        int op = 1 - seat;
        for (int tp = 0; tp < 3; ++tp) {
            int i = tank_id(seat, tp);
            G.assigned_lane[i] = 1;
            G.assigned_supply[i] = -1;
            G.assigned_def_enemy[i] = -1;
            G.assigned_def_urgency[i] = 0;
        }

        // 1. Ironclad Defense Assignment
        for (int et = 0; et < 3; ++et) {
            int e = tank_id(op, et);
            int th = enemy_base_threat_level(s, seat, e);
            if (th >= 2) {
                int best_t = -1, second_t = -1;
                int best_d = INF, second_d = INF;
                for (int tp = 0; tp < 3; ++tp) {
                    int i = tank_id(seat, tp);
                    int pos = s.tank[i].alive ? s.tank[i].pos : s.spawn[i];
                    if (s.tank[i].alive && G.dist_atk[i][pos] <= 1 && s.base_hp[op] <= 4 && s.base_hp[seat] >= s.base_hp[op] + 3) {
                        continue;
                    }
                    int d = G.dist_from_tank[e][pos] + (s.tank[i].alive ? 0 : respawn_in(s, i) * 3);
                    if (s.tank[i].alive && G.dist_atk[i][pos] <= 2) d += 10;
                    if (d < best_d) {
                        second_d = best_d; second_t = best_t;
                        best_d = d; best_t = i;
                    } else if (d < second_d) {
                        second_d = d; second_t = i;
                    }
                }
                if (best_t >= 0 && (th == 3 || best_d <= 24)) {
                    if (th > G.assigned_def_urgency[best_t]) {
                        G.assigned_def_enemy[best_t] = e;
                        G.assigned_def_urgency[best_t] = th;
                    }
                }
                if (th == 3 && (s.tank[e].level >= 1 || s.tank[e].hp >= 2) && second_t >= 0 && second_d <= 14) {
                    if (th > G.assigned_def_urgency[second_t]) {
                        G.assigned_def_enemy[second_t] = e;
                        G.assigned_def_urgency[second_t] = th;
                    }
                }
            }
        }

        // 2. Supply / Star assignment
        bool sup_taken[MAX_SUPPLY] = {};
        for (int step_match = 0; step_match < 3; ++step_match) {
            int best_i = -1, best_k = -1, best_d = INF;
            for (int tp = 0; tp < 3; ++tp) {
                int i = tank_id(seat, tp);
                if (!s.tank[i].alive || s.tank[i].level >= s.P.max_level) continue;
                if (G.assigned_supply[i] >= 0) continue;
                if (G.assigned_def_urgency[i] >= 3) continue;
                if (G.dist_atk[i][s.tank[i].pos] <= 2) continue;

                for (int k = 0; k < s.n_supply; ++k) {
                    if (sup_taken[k]) continue;
                    bool has_star = ((s.star_mask >> k) & 1) != 0;
                    if (!has_star && turns_to_spawn > 9) continue;
                    int ds = G.dist_supply[k][s.tank[i].pos];
                    int max_reach = has_star ? 10 : (turns_to_spawn + 3);
                    if (ds <= max_reach && ds < best_d) {
                        best_d = ds;
                        best_i = i;
                        best_k = k;
                    }
                }
            }
            if (best_i >= 0 && best_k >= 0) {
                G.assigned_supply[best_i] = best_k;
                sup_taken[best_k] = true;
            }
        }

        // 3. Multi-Lane Attack Assignment
        int best_l[3] = {0, 1, 2};
        int best_total_cost = INF;
        for (int l0 = 0; l0 < 3; ++l0) {
            for (int l1 = 0; l1 < 3; ++l1) {
                for (int l2 = 0; l2 < 3; ++l2) {
                    int ls[3] = {l0, l1, l2};
                    int cost = 0;
                    for (int tp = 0; tp < 3; ++tp) {
                        int i = tank_id(seat, tp);
                        int pos = s.tank[i].alive ? s.tank[i].pos : s.spawn[i];
                        int d = G.dist_lane[i][ls[tp]][pos];
                        if (d >= INF / 2) d = 200;
                        if (ls[tp] != 1) d -= 2;
                        cost += d;
                    }
                    if (l0 == l1) cost += 16;
                    if (l0 == l2) cost += 16;
                    if (l1 == l2) cost += 16;
                    if (cost < best_total_cost) {
                        best_total_cost = cost;
                        best_l[0] = l0; best_l[1] = l1; best_l[2] = l2;
                    }
                }
            }
        }
        for (int tp = 0; tp < 3; ++tp) {
            G.assigned_lane[tank_id(seat, tp)] = best_l[tp];
        }

        for (int c = 0; c < CELLS; ++c) {
            if (s.grid[c] != BRICK && s.grid[c] != STEEL) continue;
            if (G.is_base_shield[seat][c]) continue;
            if (G.is_base_shield[op][c] || G.base_ray_dist[op][c] > 0) {
                G.is_atk_wall[seat][c] = true;
                continue;
            }
            for (int tp = 0; tp < 3; ++tp) {
                int i = tank_id(seat, tp);
                if (!s.tank[i].alive) continue;
                int pos = s.tank[i].pos;
                if (manhattan(pos, c) <= 2) {
                    int lane = G.assigned_lane[i];
                    if (G.dist_lane[i][lane][c] < G.dist_lane[i][lane][pos] ||
                        G.dist_atk[i][c] < G.dist_atk[i][pos]) {
                        G.is_atk_wall[seat][c] = true;
                    }
                    int sup = G.assigned_supply[i];
                    if (sup >= 0 && G.dist_supply[sup][c] < G.dist_supply[sup][pos]) {
                        G.is_atk_wall[seat][c] = true;
                    }
                    int def_e = G.assigned_def_enemy[i];
                    if (def_e >= 0 && G.dist_from_tank[def_e][c] < G.dist_from_tank[def_e][pos]) {
                        G.is_atk_wall[seat][c] = true;
                    }
                }
            }
        }
    }
}

struct RayHit {
    int kind; // 0=none/outside, 1=brick, 2=steel, 3=my_base, 4=op_base, 5=ally_tank, 6=enemy_tank, 7=enemy_bullet
    int dist;
    int target_id;
    int cell;
};

RayHit trace_shot(const State& s, int seat, int self_id, int pos, int dir) {
    int opp_dir = dir ^ 1;
    for (int step = 1;; ++step) {
        int c = pos + step * DIR_DELTA[dir];
        for (int k = 0; k < s.n_bullets; ++k) {
            if (s.bullet[k].pos == c && s.bullet[k].dir == opp_dir) {
                return RayHit{7, step, k, c};
            }
        }
        uint8_t g = s.grid[c];
        if (g == OUTSIDE) return RayHit{0, step, -1, c};
        if (g == BASE0 + seat) return RayHit{3, step, seat, c};
        if (g == BASE0 + (1 - seat)) return RayHit{4, step, 1 - seat, c};
        if (g == BRICK) return RayHit{1, step, -1, c};
        if (g == STEEL) return RayHit{2, step, -1, c};
        if (g == EMPTY) {
            int tid = tank_at(s, c);
            if (tid >= 0 && tid != self_id) {
                if (seat_of(tid) == seat) return RayHit{5, step, tid, c};
                else return RayHit{6, step, tid, c};
            }
        }
    }
}

struct MoveSafety {
    int p1, p2;
    int existing_bullet_hits;
    int direct_enemy_threat;
    int cross_enemy_threat;
    int cancels_enemy_bullet;
    int cancels_base_bullet;
    int intercepts_enemy_fire;
};

MoveSafety check_cmd_safety(const State& s, int i, Cmd c) {
    MoveSafety ms{};
    const Tank& t = s.tank[i];
    int seat = seat_of(i);
    int op = 1 - seat;
    int pos = t.pos;
    ms.p1 = pos;
    ms.p2 = pos;

    bool fired = false;
    int fire_dir = -1;
    int f1 = NO_CELL, f2 = NO_CELL;
    if (is_move(c)) {
        int d1 = c - 1;
        int n1 = pos + DIR_DELTA[d1];
        if (s.grid[n1] == EMPTY && tank_at(s, n1) < 0) ms.p1 = n1;
        ms.p2 = ms.p1;
    } else if (is_move2(c)) {
        int d1 = (c - 9) >> 2, d2 = (c - 9) & 3;
        int n1 = pos + DIR_DELTA[d1];
        if (s.grid[n1] == EMPTY && tank_at(s, n1) < 0) ms.p1 = n1;
        int n2 = ms.p1 + DIR_DELTA[d2];
        if (s.grid[n2] == EMPTY && (n2 == pos || tank_at(s, n2) < 0)) ms.p2 = n2;
    } else if (is_fire(c) && can_fire(s, i)) {
        fired = true;
        fire_dir = c - 5;
        f1 = pos + DIR_DELTA[fire_dir];
        if ((s.grid[f1] == EMPTY || s.grid[f1] == WATER) && tank_at(s, f1) < 0) {
            f2 = f1 + DIR_DELTA[fire_dir];
        }
    }

    // 1. Existing bullets on board
    for (int k = 0; k < s.n_bullets; ++k) {
        const Bullet& b = s.bullet[k];
        int b1 = b.pos + DIR_DELTA[b.dir];
        if (fired) {
            bool cancel1 = (b.dir == (fire_dir ^ 1) && b.pos == f1) || (b1 == f1 && (s.grid[f1] == EMPTY || s.grid[f1] == WATER));
            if (cancel1) {
                if (seat_of(b.owner) != seat) {
                    ms.cancels_enemy_bullet++;
                    if (G.base_ray_dist[seat][b.pos] > 0 && G.base_ray_dir[seat][b.pos] == b.dir) {
                        ms.cancels_base_bullet++;
                    }
                }
                continue;
            }
        }
        if (ms.p1 != pos && b1 == pos && ms.p1 == b.pos) {
            ms.existing_bullet_hits++;
            continue;
        }
        if (b1 == ms.p1 && s.grid[b1] == EMPTY) {
            ms.existing_bullet_hits++;
            continue;
        }
        uint8_t g1 = s.grid[b1];
        if (g1 != EMPTY && g1 != WATER) continue;
        int v1 = tank_at(s, b1);
        if (v1 >= 0 && v1 != i) continue;

        int b2 = b1 + DIR_DELTA[b.dir];
        if (fired && f2 != NO_CELL) {
            bool cancel2 = (b.dir == (fire_dir ^ 1) && b1 == f2) || (b2 == f2 && (s.grid[f2] == EMPTY || s.grid[f2] == WATER));
            if (cancel2) {
                if (seat_of(b.owner) != seat) {
                    ms.cancels_enemy_bullet++;
                    if (G.base_ray_dist[seat][b.pos] > 0 && G.base_ray_dir[seat][b.pos] == b.dir) {
                        ms.cancels_base_bullet++;
                    }
                }
                continue;
            }
        }
        if (ms.p2 != ms.p1 && b2 == ms.p1 && ms.p2 == b1) {
            ms.existing_bullet_hits++;
            continue;
        }
        if (b2 == ms.p2 && s.grid[b2] == EMPTY) {
            ms.existing_bullet_hits++;
            continue;
        }
    }

    // 2. Potential shots from armed enemy tanks (lazy trace_shot only when cancel or hit occurs!)
    for (int t_idx = 0; t_idx < 3; ++t_idx) {
        int e = tank_id(op, t_idx);
        if (!s.tank[e].alive || !can_fire(s, e)) continue;
        int epos = s.tank[e].pos;
        for (int ed = 0; ed < 4; ++ed) {
            int eb1 = epos + DIR_DELTA[ed];
            if (fired) {
                bool cancel1 = (ed == (fire_dir ^ 1) && epos == f1) || (eb1 == f1 && (s.grid[f1] == EMPTY || s.grid[f1] == WATER));
                if (cancel1) {
                    RayHit erh = trace_shot(s, op, e, epos, ed);
                    if (erh.kind == 6 || erh.kind == 4 || (erh.kind == 1 && erh.dist <= 2)) {
                        ms.intercepts_enemy_fire++;
                    }
                    continue;
                }
            }
            bool hit = false;
            if (eb1 == ms.p1 && s.grid[eb1] == EMPTY) {
                hit = true;
            } else {
                uint8_t g1 = s.grid[eb1];
                int v1 = tank_at(s, eb1);
                if ((g1 == EMPTY || g1 == WATER) && (v1 < 0 || v1 == i)) {
                    int eb2 = eb1 + DIR_DELTA[ed];
                    bool cancelled2 = false;
                    if (fired && f2 != NO_CELL) {
                        if ((ed == (fire_dir ^ 1) && eb1 == f2) || (eb2 == f2 && (s.grid[f2] == EMPTY || s.grid[f2] == WATER))) {
                            cancelled2 = true;
                            RayHit erh = trace_shot(s, op, e, epos, ed);
                            if (erh.kind == 6 || erh.kind == 4 || (erh.kind == 1 && erh.dist <= 2)) {
                                ms.intercepts_enemy_fire++;
                            }
                        }
                    }
                    if (!cancelled2 && eb2 == ms.p2 && s.grid[eb2] == EMPTY) {
                        hit = true;
                    }
                }
            }
            if (hit) {
                RayHit erh = trace_shot(s, op, e, epos, ed);
                if (erh.kind == 6 || erh.kind == 4 || (erh.kind == 1 && erh.dist <= 2)) {
                    ms.direct_enemy_threat++;
                } else {
                    ms.cross_enemy_threat++;
                }
            }
        }
    }

    return ms;
}

double score_single_cmd(const State& s, int i, Cmd c, bool use_global_maps = true) {
    const Tank& t = s.tank[i];
    if (!t.alive) return 0.0;
    int seat = seat_of(i);
    int op = 1 - seat;
    int pos = t.pos;

    MoveSafety ms = check_cmd_safety(s, i, c);

    if (is_move2(c)) {
        if (ms.p1 == pos && ms.p2 == pos) return -50000.0;
        if (ms.p2 == pos && ms.p1 != pos) return -400.0;
    }

    double score = 0.0;

    // 1. Survival against existing bullets and telefrags
    if (ms.existing_bullet_hits > 0) {
        if (ms.existing_bullet_hits >= t.hp) {
            score -= 6500.0 + 1800.0 * t.level;
        } else {
            score -= 2200.0 * ms.existing_bullet_hits;
        }
    }
    if (ms.direct_enemy_threat > 0) {
        if (ms.direct_enemy_threat >= t.hp) {
            score -= 1350.0 + 500.0 * t.level;
        } else {
            score -= 380.0 * ms.direct_enemy_threat;
        }
    }
    if (ms.cross_enemy_threat > 0) {
        if (t.hp == 1) score -= 180.0 * ms.cross_enemy_threat;
        else score -= 45.0 * ms.cross_enemy_threat;
    }
    if (ms.cancels_enemy_bullet > 0) {
        score += 240.0 * ms.cancels_enemy_bullet;
    }
    if (ms.cancels_base_bullet > 0) {
        score += 1350.0 * ms.cancels_base_bullet;
    }
    if (ms.intercepts_enemy_fire > 0) {
        score += 320.0 * ms.intercepts_enemy_fire;
    }

    if (is_enemy_spawn_soon(s, seat, ms.p2)) {
        score -= 9000.0;
    }
    if (is_ally_spawn_soon(s, seat, i, ms.p2)) {
        score -= 1200.0;
    }

    bool is_stuck = (last_pos_hist[i][0] == pos && last_pos_hist[i][1] == pos && last_pos_hist[i][2] == pos);

    // 2. Firing evaluation
    if (is_fire(c)) {
        if (!can_fire(s, i)) return -1e9;
        int d = c - 5;
        RayHit rh = trace_shot(s, seat, i, pos, d);

        if (rh.kind == 3) {
            return -100000.0;
        }
        if (rh.kind == 5) {
            return -25000.0;
        }
        if (rh.kind == 1) {
            if (G.is_base_shield[seat][rh.cell]) {
                return -25000.0;
            } else if (G.is_base_shield[op][rh.cell] || (G.base_ray_dist[op][pos] > 0 && G.base_ray_dir[op][pos] == d)) {
                if (rh.dist <= 2) score += 620.0;
                else if (rh.dist <= 4) score += 350.0;
                else score += 80.0;
            } else if (rh.dist <= 2) {
                int lane = G.assigned_lane[i];
                if (!use_global_maps || G.is_atk_wall[seat][rh.cell] ||
                    G.dist_lane[i][lane][rh.cell] < G.dist_lane[i][lane][pos] ||
                    G.dist_atk[i][rh.cell] < G.dist_atk[i][pos]) {
                    score += 360.0;
                } else {
                    score += 50.0;
                }
            } else {
                score -= (ms.intercepts_enemy_fire > 0 ? 0.0 : 160.0);
            }
        } else if (rh.kind == 2) {
            if (t.level >= 2 && s.P.level2_steel) {
                if (G.is_base_shield[seat][rh.cell]) {
                    return -25000.0;
                }
                int lane = G.assigned_lane[i];
                if (rh.dist <= 3 && (!use_global_maps || G.is_atk_wall[seat][rh.cell] ||
                    G.dist_lane[i][lane][rh.cell] < G.dist_lane[i][lane][pos] ||
                    G.dist_atk[i][rh.cell] < G.dist_atk[i][pos] || G.base_ray_dist[op][pos] > 0)) {
                    score += 420.0;
                } else {
                    score -= (ms.intercepts_enemy_fire > 0 ? 0.0 : 100.0);
                }
            } else {
                score -= (ms.intercepts_enemy_fire > 0 ? 0.0 : 250.0);
            }
        } else if (rh.kind == 4) {
            int next_c = pos + DIR_DELTA[d];
            bool can_walk_closer = (s.grid[next_c] == EMPTY && tank_at(s, next_c) < 0);
            if (rh.dist <= 2) {
                score += 1300.0;
            } else if (rh.dist <= 4) {
                score += can_walk_closer ? 620.0 : 980.0;
            } else {
                score += can_walk_closer ? 60.0 : 620.0;
            }
        } else if (rh.kind == 6) {
            int enemy_id = rh.target_id;
            const Tank& et = s.tank[enemy_id];
            bool enemy_can_fire = can_fire(s, enemy_id);
            int next_c = pos + DIR_DELTA[d];
            bool can_advance = (s.grid[next_c] == EMPTY && tank_at(s, next_c) < 0);
            int ethreat = enemy_base_threat_level(s, seat, enemy_id);
            double priority_bonus = ethreat * 320.0 + et.level * 240.0 + (type_of(enemy_id) == FIRE ? 120.0 : 0.0);
            if (G.base_ray_dist[op][pos] > 0 && G.base_ray_dir[op][pos] == d) {
                priority_bonus += 450.0;
            }

            if (rh.dist == 1) {
                score += (enemy_can_fire ? 750.0 : 1200.0) + priority_bonus;
                if (et.hp == 1) score += 450.0;
            } else if (rh.dist == 2) {
                score += (enemy_can_fire ? 600.0 : 1000.0) + priority_bonus;
                if (et.hp == 1) score += 350.0;
            } else if (rh.dist == 3) {
                if (is_stuck && can_advance) score -= 150.0;
                else score += (can_advance ? 30.0 : 180.0) + priority_bonus * 0.25;
            } else {
                if (can_advance) score -= 180.0;
                else if (bullet_cap(s, i) > 1) score += 60.0;
                else score -= 100.0;
            }
        } else if (rh.kind == 7) {
            if (rh.dist <= 3) score += 260.0;
            else score -= 60.0;
        } else {
            score -= (ms.intercepts_enemy_fire > 0 ? 0.0 : 240.0);
        }
    }

    // 3. Role-based positional evaluation of `ms.p2`
    if (use_global_maps) {
        int def_e = G.assigned_def_enemy[i];
        int def_urg = G.assigned_def_urgency[i];
        int sup_k = G.assigned_supply[i];
        int lane = G.assigned_lane[i];

        // A. Defense role
        if (def_e >= 0 && s.tank[def_e].alive) {
            int de_now = G.dist_from_tank[def_e][pos];
            int de_next = G.dist_from_tank[def_e][ms.p2];
            double w = (def_urg == 3) ? 125.0 : 75.0;
            if (de_next < INF) {
                score += (de_now - de_next) * w - de_next * 4.0;
            }
        }

        // B. Star collection role
        if (sup_k >= 0 && t.level < s.P.max_level) {
            bool has_star = ((s.star_mask >> sup_k) & 1) != 0;
            int sup_cell = s.supply[sup_k];
            int ds_now = G.dist_supply[sup_k][pos];
            int ds_next = G.dist_supply[sup_k][ms.p2];
            if (has_star && ms.p2 == sup_cell) {
                score += 1050.0;
            } else {
                double w = has_star ? 68.0 : 48.0;
                score += (ds_now - ds_next) * w - ds_next * 4.0;
                if (ms.p2 == sup_cell) score += 180.0;
            }
        }

        // C. Assigned Attack Lane progress
        int dl_now = G.dist_lane[i][lane][pos];
        int dl_next = G.dist_lane[i][lane][ms.p2];
        int da_now = G.dist_atk[i][pos];
        int da_next = G.dist_atk[i][ms.p2];

        double lane_w = (def_e >= 0 && def_urg == 3) ? 0.0 : (def_e >= 0 ? 12.0 : (sup_k >= 0 ? 22.0 : 42.0));
        double atk_w  = (def_e >= 0 && def_urg == 3) ? 0.0 : (def_e >= 0 ?  8.0 : (sup_k >= 0 ? 12.0 : 20.0));

        if (dl_next < INF) {
            score += (dl_now - dl_next) * lane_w - dl_next * (lane_w > 0 ? 1.5 : 0.0);
        }
        if (da_next < INF) {
            score += (da_now - da_next) * atk_w - da_next * (atk_w > 0 ? 1.0 : 0.0);
        }

        if (is_stuck && ms.p2 == pos && !is_fire(c)) {
            score -= 120.0;
        }
        for (int h = 0; h < 4; ++h) {
            if (ms.p2 == last_pos_hist[i][h] && ms.p2 != pos) {
                score -= 18.0;
            }
        }
    }

    return score;
}

Orders fast_rollout_orders(const State& s, int seat) {
    Orders ord;
    int chosen_p1[3] = {-1, -1, -1};
    int chosen_p2[3] = {-1, -1, -1};
    bool base_shot_taken = false;
    int op = 1 - seat;

    for (int type = 0; type < 3; ++type) {
        int i = tank_id(seat, type);
        if (!s.tank[i].alive) {
            ord.cmd[type] = STAY;
            continue;
        }
        Cmd list[N_CMDS];
        int n = legal_commands(s, i, list);
        double best_sc = -1e18;
        Cmd best_c = STAY;

        for (int k = 0; k < n; ++k) {
            Cmd c = list[k];
            double sc = score_single_cmd(s, i, c, true);
            MoveSafety ms = check_cmd_safety(s, i, c);

            for (int prev = 0; prev < type; ++prev) {
                if (ms.p1 == chosen_p1[prev] || ms.p2 == chosen_p2[prev]) {
                    sc -= 600.0;
                }
            }
            if (is_fire(c) && base_shot_taken) {
                int d = c - 5;
                int pos = s.tank[i].pos;
                if (G.base_ray_dist[op][pos] > 0 && G.base_ray_dir[op][pos] == d) {
                    int b_cnt = 0, s_cnt = 0;
                    count_ray_obstacles(s, op, pos, b_cnt, s_cnt);
                    if (b_cnt == 0 && s_cnt == 0) sc -= 950.0;
                }
            }

            if (sc > best_sc) {
                best_sc = sc;
                best_c = c;
            }
        }
        ord.cmd[type] = best_c;
        MoveSafety ms = check_cmd_safety(s, i, best_c);
        chosen_p1[type] = ms.p1;
        chosen_p2[type] = ms.p2;
        if (is_fire(best_c)) {
            int d = best_c - 5;
            int pos = s.tank[i].pos;
            if (G.base_ray_dist[op][pos] > 0 && G.base_ray_dir[op][pos] == d && G.base_ray_dist[op][pos] <= 2) {
                int b_cnt = 0, s_cnt = 0;
                count_ray_obstacles(s, op, pos, b_cnt, s_cnt);
                if (b_cnt == 0 && s_cnt == 0) base_shot_taken = true;
            }
        }
    }
    return ord;
}

double evaluate_state(const State& s, int me) {
    int op = 1 - me;
    if (s.done) {
        if (s.winner == me) {
            return 1000000.0 + (300 - s.turn) * 500.0 + (s.base_hp[me] - s.base_hp[op]) * 2000.0 + (s.kills[me] - s.kills[op]) * 200.0;
        } else if (s.winner == op) {
            return -1000000.0 - (300 - s.turn) * 500.0 + (s.base_hp[me] - s.base_hp[op]) * 2000.0 + (s.kills[me] - s.kills[op]) * 200.0;
        } else {
            return 0.0;
        }
    }

    double val = 0.0;

    // 1. Base HP
    int my_bhp = s.base_hp[me];
    int op_bhp = s.base_hp[op];
    val += (my_bhp - op_bhp) * 3800.0;
    if (my_bhp <= 6) val -= (7 - my_bhp) * 1400.0;
    if (op_bhp <= 6) val += (7 - op_bhp) * 1400.0;

    // 2. Kills and Stars Eaten
    val += (s.kills[me] - s.kills[op]) * 950.0;
    val += (s.stars_eaten[me] - s.stars_eaten[op]) * 850.0;

    // 3. Base shield walls & attack walls destroyed since root
    for (int seat = 0; seat < 2; ++seat) {
        double sgn = (seat == me) ? 1.0 : -1.0;
        int bpos = s.base_pos[seat];
        for (int d = 0; d < 4; ++d) {
            int c1 = bpos + DIR_DELTA[d];
            if (s.grid[c1] == BRICK) val += sgn * 360.0;
        }
    }
    if (s.wall_hash != 0) {
        for (int c = 0; c < CELLS; ++c) {
            if (G.root_grid[c] != EMPTY && s.grid[c] == EMPTY) {
                if (G.is_base_shield[me][c]) val -= 500.0;
                else if (G.is_base_shield[op][c]) val += 420.0;
                else {
                    if (G.is_atk_wall[me][c]) val += 260.0;
                    if (G.is_atk_wall[op][c]) val -= 220.0;
                }
            }
        }
    }

    // 4. Bullets currently flying toward either base
    for (int k = 0; k < s.n_bullets; ++k) {
        const Bullet& b = s.bullet[k];
        for (int seat = 0; seat < 2; ++seat) {
            if (G.base_ray_dist[seat][b.pos] > 0 && G.base_ray_dir[seat][b.pos] == b.dir) {
                int dist = G.base_ray_dist[seat][b.pos];
                int bricks_in_way = 0, steels_in_way = 0;
                count_ray_obstacles(s, seat, b.pos, bricks_in_way, steels_in_way);
                if (steels_in_way == 0 || b.steel) {
                    double sgn = (seat == me) ? -1.0 : 1.0;
                    if (bricks_in_way == 0 && dist <= 6) {
                        val += sgn * (1650.0 - dist * 180.0);
                    } else if (bricks_in_way == 1 && dist <= 4) {
                        val += sgn * 340.0;
                    }
                }
            }
        }
    }

    // 5. Tank alive status, HP, level, reload/ammo readiness, and bullet danger
    int best_supply_dist[2][MAX_SUPPLY];
    for (int k = 0; k < s.n_supply; ++k) {
        best_supply_dist[0][k] = INF;
        best_supply_dist[1][k] = INF;
    }

    int best_atk_dist[2] = {INF, INF};
    int second_atk_dist[2] = {INF, INF};
    int lanes_occupied[2][3] = {};

    for (int i = 0; i < 6; ++i) {
        int seat = seat_of(i);
        int op_seat = 1 - seat;
        double sgn = (seat == me) ? 1.0 : -1.0;
        const Tank& t = s.tank[i];

        if (!t.alive) {
            int wait = respawn_in(s, i);
            int sp_dist = G.dist_atk[i][s.spawn[i]];
            if (sp_dist >= INF / 2) sp_dist = 30;
            val -= sgn * (900.0 + wait * 260.0 + sp_dist * 16.0);
            continue;
        }

        double tank_val = 1150.0 + t.hp * 580.0;
        if (t.level == 1) tank_val += 1350.0;
        else if (t.level >= 2) tank_val += 2700.0;

        if (can_fire(s, i)) {
            tank_val += 110.0;
        } else {
            for (int k = 0; k < s.n_bullets; ++k) {
                if (s.bullet[k].owner == i) {
                    int bp = s.bullet[k].pos;
                    int bd = s.bullet[k].dir;
                    int steps_left = 0;
                    for (int st = 1; st <= 12; ++st) {
                        int nc = bp + st * DIR_DELTA[bd];
                        uint8_t g = s.grid[nc];
                        if (g != EMPTY && g != WATER) break;
                        if (tank_at(s, nc) >= 0) break;
                        steps_left++;
                    }
                    if (steps_left >= 3 && bullet_cap(s, i) == 1) {
                        tank_val -= steps_left * 35.0;
                    }
                }
            }
        }

        int survival_options = 0;
        Cmd list[N_CMDS];
        int nc = legal_commands(s, i, list);
        for (int k = 0; k < nc; ++k) {
            MoveSafety ms = check_cmd_safety(s, i, list[k]);
            if (ms.existing_bullet_hits == 0 && !is_enemy_spawn_soon(s, seat, ms.p2)) {
                survival_options++;
            }
        }
        if (survival_options == 0) {
            if (t.hp <= 1) tank_val -= (1150.0 + t.hp * 580.0 + t.level * 1350.0 + 750.0);
            else tank_val -= 650.0;
        } else if (survival_options <= 2) {
            tank_val -= 120.0;
        }

        int th = enemy_base_threat_level(s, op_seat, i);
        if (th == 3) {
            tank_val += 550.0 + t.hp * 200.0 + (can_fire(s, i) ? 200.0 : 0.0);
        } else if (th == 2) {
            tank_val += 240.0 + t.hp * 100.0;
        }

        val += sgn * tank_val;

        int d_atk = G.dist_atk[i][t.pos];
        if (G.base_ray_dist[op_seat][t.pos] > 0) {
            int rdist = G.base_ray_dist[op_seat][t.pos];
            int rbricks = 0, rsteels = 0;
            count_ray_obstacles(s, op_seat, t.pos, rbricks, rsteels);
            bool can_st = (t.level >= 2 && s.P.level2_steel);
            if (rsteels == 0 || can_st) {
                int cur_walls = rbricks + rsteels;
                int dynamic_d = cur_walls * 4 + (rdist <= 2 ? 0 : (rdist - 2) * 2);
                if (dynamic_d < d_atk) d_atk = dynamic_d;
                int rlane = G.base_ray_lane[op_seat][t.pos];
                if (rlane >= 0 && rdist <= 6 && cur_walls <= 1) {
                    lanes_occupied[seat][rlane]++;
                }
            }
        }
        if (d_atk < best_atk_dist[seat]) {
            second_atk_dist[seat] = best_atk_dist[seat];
            best_atk_dist[seat] = d_atk;
        } else if (d_atk < second_atk_dist[seat]) {
            second_atk_dist[seat] = d_atk;
        }

        int def_e = G.assigned_def_enemy[i];
        int def_urg = G.assigned_def_urgency[i];
        if (def_e >= 0 && def_urg >= 2 && s.tank[def_e].alive) {
            int dd = G.dist_from_tank[def_e][t.pos];
            if (dd < INF / 2) {
                val += sgn * (-dd * (def_urg == 3 ? 45.0 : 25.0));
            }
        } else {
            int lane = G.assigned_lane[i];
            int dl = G.dist_lane[i][lane][t.pos];
            if (dl < INF / 2) {
                val += sgn * (-dl * 14.0);
            } else if (d_atk < INF / 2) {
                val += sgn * (-d_atk * 14.0);
            }
        }

        if (t.level < s.P.max_level) {
            for (int k = 0; k < s.n_supply; ++k) {
                int ds = G.dist_supply[k][t.pos];
                if (ds < best_supply_dist[seat][k]) {
                    best_supply_dist[seat][k] = ds;
                }
            }
        }
    }

    // 6. Base Attack Progress & Multi-Angle Surround Bonus
    for (int seat = 0; seat < 2; ++seat) {
        double sgn = (seat == me) ? 1.0 : -1.0;
        if (best_atk_dist[seat] < INF / 2) {
            val += sgn * (1200.0 - best_atk_dist[seat] * 40.0);
        }
        if (second_atk_dist[seat] < INF / 2) {
            val += sgn * (650.0 - second_atk_dist[seat] * 24.0);
        }
        int active_lanes = (lanes_occupied[seat][0] > 0) + (lanes_occupied[seat][1] > 0) + (lanes_occupied[seat][2] > 0);
        if (active_lanes >= 2) {
            val += sgn * 380.0 * (active_lanes - 1);
        }
    }

    // 7. Star Control evaluation
    int turns_to_spawn = INF;
    if (s.turn < s.P.supply_first) {
        turns_to_spawn = s.P.supply_first - s.turn;
    } else {
        int rem = (s.turn - s.P.supply_first) % s.P.supply_period;
        turns_to_spawn = (rem == 0) ? s.P.supply_period : (s.P.supply_period - rem);
    }

    for (int k = 0; k < s.n_supply; ++k) {
        bool has_star = ((s.star_mask >> k) & 1) != 0;
        if (has_star || turns_to_spawn <= 8) {
            double weight = has_star ? 55.0 : (9 - turns_to_spawn) * 5.5;
            if (best_supply_dist[me][k] < INF) {
                val += std::max(0.0, (13.0 - best_supply_dist[me][k]) * weight);
            }
            if (best_supply_dist[op][k] < INF) {
                val -= std::max(0.0, (13.0 - best_supply_dist[op][k]) * weight);
            }
        }
    }

    // 8. Defensive Interception & Anti-Crowding
    for (int seat = 0; seat < 2; ++seat) {
        double sgn = (seat == me) ? 1.0 : -1.0;
        int enemy = 1 - seat;
        for (int et = 0; et < 3; ++et) {
            int eid = tank_id(enemy, et);
            if (!s.tank[eid].alive) continue;
            int th = enemy_base_threat_level(s, seat, eid);
            if (th >= 2) {
                int min_def_dist = INF;
                for (int mt = 0; mt < 3; ++mt) {
                    int mid = tank_id(seat, mt);
                    if (s.tank[mid].alive) {
                        int d = G.dist_from_tank[eid][s.tank[mid].pos];
                        if (d < min_def_dist) min_def_dist = d;
                    }
                }
                if (min_def_dist < INF / 2) {
                    double urgency = (th == 3) ? 75.0 : 40.0;
                    val -= sgn * min_def_dist * urgency;
                }
            }
        }

        for (int a = 0; a < 3; ++a) {
            int ia = tank_id(seat, a);
            if (!s.tank[ia].alive) continue;
            for (int b = a + 1; b < 3; ++b) {
                int ib = tank_id(seat, b);
                if (!s.tank[ib].alive) continue;
                int md = manhattan(s.tank[ia].pos, s.tank[ib].pos);
                if (md == 1) val -= sgn * 45.0;
                else if (md == 2 && (cell_x(s.tank[ia].pos) == cell_x(s.tank[ib].pos) ||
                                     cell_y(s.tank[ia].pos) == cell_y(s.tank[ib].pos))) {
                    val -= sgn * 25.0;
                }
            }
        }
    }

    return val;
}

struct ScoredCmd {
    Cmd c;
    double sc;
    MoveSafety ms;
};

struct ScoredOrders {
    Orders ord;
    double prior;
};

int generate_candidate_orders(const State& s, int seat, ScoredOrders* out, int max_out) {
    ScoredCmd top_cmds[3][8];
    int n_top[3] = {0, 0, 0};

    for (int type = 0; type < 3; ++type) {
        int i = tank_id(seat, type);
        if (!s.tank[i].alive) {
            top_cmds[type][0] = ScoredCmd{STAY, 0.0, MoveSafety{}};
            n_top[type] = 1;
            continue;
        }
        Cmd list[N_CMDS];
        int n = legal_commands(s, i, list);
        ScoredCmd all[N_CMDS];
        int valid_n = 0;
        for (int k = 0; k < n; ++k) {
            double sc = score_single_cmd(s, i, list[k], true);
            if (sc <= -40000.0) continue;
            all[valid_n].c = list[k];
            all[valid_n].sc = sc;
            all[valid_n].ms = check_cmd_safety(s, i, list[k]);
            valid_n++;
        }
        if (valid_n == 0) {
            top_cmds[type][0] = ScoredCmd{STAY, 0.0, check_cmd_safety(s, i, STAY)};
            n_top[type] = 1;
            continue;
        }
        std::sort(all, all + valid_n, [](const ScoredCmd& a, const ScoredCmd& b) {
            return a.sc > b.sc;
        });

        int keep = std::min(valid_n, (type == FAST ? 5 : 4));
        for (int k = 0; k < keep; ++k) {
            top_cmds[type][k] = all[k];
        }
        n_top[type] = keep;
    }

    ScoredOrders pool[120];
    int n_pool = 0;
    int op = 1 - seat;

    for (int a = 0; a < n_top[0]; ++a) {
        for (int b = 0; b < n_top[1]; ++b) {
            for (int c = 0; c < n_top[2]; ++c) {
                const ScoredCmd* scs[3] = {&top_cmds[0][a], &top_cmds[1][b], &top_cmds[2][c]};
                double total = scs[0]->sc + scs[1]->sc + scs[2]->sc;

                for (int u = 0; u < 3; ++u) {
                    int iu = tank_id(seat, u);
                    if (!s.tank[iu].alive) continue;
                    for (int v = u + 1; v < 3; ++v) {
                        int iv = tank_id(seat, v);
                        if (!s.tank[iv].alive) continue;
                        if (scs[u]->ms.p1 == scs[v]->ms.p1 || scs[u]->ms.p2 == scs[v]->ms.p2) {
                            total -= 750.0;
                        }
                        if (scs[u]->ms.p1 == s.tank[iv].pos && scs[v]->ms.p1 == s.tank[iu].pos) {
                            total -= 750.0;
                        }
                        if (is_fire(scs[u]->c)) {
                            int fd = scs[u]->c - 5;
                            int p = s.tank[iu].pos;
                            if (p + DIR_DELTA[fd] == scs[v]->ms.p1 || p + 2 * DIR_DELTA[fd] == scs[v]->ms.p2) {
                                total -= 5000.0;
                            }
                        }
                        if (is_fire(scs[v]->c)) {
                            int fd = scs[v]->c - 5;
                            int p = s.tank[iv].pos;
                            if (p + DIR_DELTA[fd] == scs[u]->ms.p1 || p + 2 * DIR_DELTA[fd] == scs[u]->ms.p2) {
                                total -= 5000.0;
                            }
                        }
                    }
                }

                int base_shots = 0;
                for (int u = 0; u < 3; ++u) {
                    int iu = tank_id(seat, u);
                    if (!s.tank[iu].alive || !is_fire(scs[u]->c)) continue;
                    int d = scs[u]->c - 5;
                    int pos = s.tank[iu].pos;
                    if (G.base_ray_dist[op][pos] > 0 && G.base_ray_dir[op][pos] == d && G.base_ray_dist[op][pos] <= 2) {
                        int b_cnt = 0, s_cnt = 0;
                        count_ray_obstacles(s, op, pos, b_cnt, s_cnt);
                        if (b_cnt == 0 && s_cnt == 0) base_shots++;
                    }
                }
                if (base_shots >= 2) total -= 850.0 * (base_shots - 1);

                Orders ord;
                ord.cmd[0] = scs[0]->c;
                ord.cmd[1] = scs[1]->c;
                ord.cmd[2] = scs[2]->c;
                pool[n_pool++] = ScoredOrders{ord, total};
            }
        }
    }

    std::sort(pool, pool + n_pool, [](const ScoredOrders& x, const ScoredOrders& y) {
        return x.prior > y.prior;
    });

    int res = std::min(n_pool, max_out);
    for (int k = 0; k < res; ++k) out[k] = pool[k];
    return res;
}

} // namespace

void init(const State& s, int me) {
    (void)me;
    std::memset(last_pos_hist, -1, sizeof(last_pos_hist));
    hist_turn = -1;
    precompute(s);
}

Orders decide(const State& s, int me) {
    int op = 1 - me;
    if (s.turn != hist_turn) {
        for (int i = 0; i < 6; ++i) {
            for (int h = 5; h > 0; --h) last_pos_hist[i][h] = last_pos_hist[i][h - 1];
            last_pos_hist[i][0] = s.tank[i].alive ? s.tank[i].pos : -1;
        }
        hist_turn = s.turn;
    }

    precompute(s);

    constexpr int MAX_MY = 32;
    constexpr int MAX_OP = 22;
    ScoredOrders my_cands[MAX_MY];
    ScoredOrders op_cands[MAX_OP];

    int n_my = generate_candidate_orders(s, me, my_cands, MAX_MY);
    int n_op = generate_candidate_orders(s, op, op_cands, MAX_OP);

    if (n_my <= 0) return Orders{};
    if (n_my == 1) return my_cands[0].ord;

    double op_weights[MAX_OP];
    double max_op_p = op_cands[0].prior;
    double sum_op_w = 0.0;
    for (int j = 0; j < n_op; ++j) {
        op_weights[j] = std::exp(std::max(-10.0, (op_cands[j].prior - max_op_p) / 420.0));
        sum_op_w += op_weights[j];
    }
    for (int j = 0; j < n_op; ++j) op_weights[j] /= sum_op_w;

    static double mat[MAX_MY][MAX_OP];
    static State s1_cache[MAX_MY][MAX_OP];

    for (int i = 0; i < n_my; ++i) {
        for (int j = 0; j < n_op; ++j) {
            State& s1 = s1_cache[i][j];
            s1 = s;
            step_as(s1, me, my_cands[i].ord, op_cands[j].ord);
            mat[i][j] = evaluate_state(s1, me) + my_cands[i].prior * 0.06;
        }
    }

    for (int i = 0; i < n_my; ++i) {
        if (budget_left() < 6.0) break;
        for (int j = 0; j < std::min(n_op, 14); ++j) {
            if (budget_left() < 5.0) break;
            const State& s1 = s1_cache[i][j];
            if (s1.done) continue;
            State s2 = s1;
            Orders r0 = fast_rollout_orders(s2, 0);
            Orders r1 = fast_rollout_orders(s2, 1);
            step(s2, r0, r1);
            double v2 = evaluate_state(s2, me);

            if (!s2.done && j < 8 && budget_left() > 10.0) {
                State s3 = s2;
                Orders r30 = fast_rollout_orders(s3, 0);
                Orders r31 = fast_rollout_orders(s3, 1);
                step(s3, r30, r31);
                double v3 = evaluate_state(s3, me);
                mat[i][j] = 0.40 * mat[i][j] + 0.35 * v2 + 0.25 * v3;
            } else {
                mat[i][j] = 0.50 * mat[i][j] + 0.50 * v2;
            }
        }
    }

    int best_idx = 0;
    double best_total = -1e18;
    int top_op_k = std::min(n_op, 8);

    for (int i = 0; i < n_my; ++i) {
        double worst_top = 1e18;
        double expected = 0.0;

        for (int j = 0; j < n_op; ++j) {
            double v = mat[i][j];
            if (j < top_op_k && v < worst_top) worst_top = v;
            expected += op_weights[j] * v;
        }

        double softmin_num = 0.0;
        double softmin_den = 0.0;
        for (int j = 0; j < n_op; ++j) {
            double v = mat[i][j];
            double w = op_weights[j] * std::exp(std::min(12.0, (worst_top - v) / 600.0));
            softmin_num += w * v;
            softmin_den += w;
        }
        double softmin = (softmin_den > 0.0) ? (softmin_num / softmin_den) : worst_top;

        double combined = 0.45 * expected + 0.35 * softmin + 0.20 * worst_top;
        if (combined > best_total) {
            best_total = combined;
            best_idx = i;
        }
    }

    return my_cands[best_idx].ord;
}
}  // namespace m_gemini

namespace m_sol {
// Final second-half bot. Rapid upgrade and siege, two flexible defenders.
// Supply assignment distinguishes travel from waiting, including before turn 10.
// A destructible cell can itself be a future firing position: seed its ray cost
// BEFORE charging for that wall, then charge demolition when walking into it.
// Enemy-occupied firing cells are excluded, and blockers add siege-ray cost.
// Distant shots at mobile tanks have exponentially declining expected value.
// Weighted path fields include the cost of opening brick/steel corridors.
// All tactical transitions use the authoritative simultaneous-action engine.
// Opponent response weights come from regret matching; risk tolerance follows
// its demonstrated upgrade progress. The final choice includes a second turn.
#include "tank.hpp"
#include <algorithm>
#include <cmath>
#include <queue>
#include <utility>
#include <vector>
using namespace tank;
namespace {
constexpr float INF=10000;
struct Context { const State* root; float attack[6][CELLS],supply[6][MAX_SUPPLY][CELLS],wall[2][CELLS],defend[6][CELLS]; int goal[6],threat[6]; };
static Context ctx;
static int priorGoal[6],visits[6][CELLS];
float walkCost(const State&s,int i,int c){int g=s.grid[c];float v=i%3==FAST?.56f:1.f;if(g==EMPTY)return v;if(g==BRICK||(g==STEEL&&s.tank[i].level>=2))return v+3.4f;return INF;}
void flood(const State&s,int i,float*dis){using Node=std::pair<float,int>;std::priority_queue<Node,std::vector<Node>,std::greater<Node>>q;for(int y=0;y<s.P.size;y++)for(int x=0;x<s.P.size;x++){int c=cell_of(x,y);if(dis[c]<INF)q.push({dis[c],c});}while(!q.empty()){auto[v,c]=q.top();q.pop();if(v!=dis[c])continue;float cost=walkCost(s,i,c);if(cost>=INF)continue;for(int d=0;d<4;d++){int n=c+DIR_DELTA[d];if(walkCost(s,i,n)>=INF)continue;float z=v+cost;if(z<dis[n]){dis[n]=z;q.push({z,n});}}}}
// Goals: -1 attacks the base; -2 intercepts an assigned threat; 0..2 seek supplies.
void prepare(const State&s){ctx.root=&s;for(int i=0;i<6;i++){float*a=ctx.attack[i];std::fill(a,a+CELLS,INF);int base=s.base_pos[1-i/3];for(int d=0;d<4;d++){float walls=0;int r=0;for(int c=base+DIR_DELTA[d];s.grid[c]!=OUTSIDE;c+=DIR_DELTA[d]){r++;int g=s.grid[c];if(g==BASE0||g==BASE1||(g==STEEL&&s.tank[i].level<2))break;int j=tank_at(s,c);
if((g==EMPTY||g==BRICK||g==STEEL)&&(j<0||j==i))a[c]=walls+.85f*r;
if(g==BRICK||g==STEEL)walls+=3.4f;
if(j>=0&&j!=i)walls+=j/3==i/3?2.f:5.f+1.5f*s.tank[j].hp;}}flood(s,i,a);for(int k=0;k<s.n_supply;k++){float*b=ctx.supply[i][k];std::fill(b,b+CELLS,INF);b[s.supply[k]]=0;flood(s,i,b);}}
int wait=s.turn<10?10-s.turn:20-(s.turn-10)%20;
for(int seat=0;seat<2;seat++){float best=-1e9;int bg[3]={-1,-1,-1};for(int a=-1;a<s.n_supply;a++)for(int b=-1;b<s.n_supply;b++)for(int c=-1;c<s.n_supply;c++){int gs[3]={a,b,c};if((a>=0&&a==b)||(a>=0&&a==c)||(b>=0&&b==c))continue;float v=0;bool valid=true;for(int t=0;t<3;t++){int i=3*seat+t,k=gs[t];const auto&tk=s.tank[i];int p=tk.alive?tk.pos:s.spawn[i];float av=18-1.35f*ctx.attack[i][p];if(k<0){v+=av*(t==0?2.5f:1.f);continue;}if(tk.level>=2||(t==0&&tk.level>=1)){valid=false;break;}float dis=ctx.supply[i][k][p];int w=(s.star_mask>>k&1)?0:wait;float sv=(tk.level==0?30.f:24.f)-2.4f*dis-(s.turn<10?.7f:2.4f)*std::max(0.f,float(w)-dis)-.6f*dis;if(priorGoal[i]==k)sv+=1.1f;if(!tk.alive)sv-=4;v+=sv*(t==0?2.5f:1.f);}if(valid&&v>best){best=v;for(int t=0;t<3;t++)bg[t]=gs[t];}}for(int t=0;t<3;t++)ctx.goal[3*seat+t]=bg[t];}
for(int seat=0;seat<2;seat++) {
 std::vector<std::pair<float,int>> threats;
 for(int i=3*seat;i<3*seat+3;i++)ctx.threat[i]=-1;
 for(int j=3*(1-seat);j<3*(1-seat)+3;j++)if(s.tank[j].alive) {
  int p=s.tank[j].pos,base=s.base_pos[seat],dy=std::abs(cell_y(p)-cell_y(base));float severity=8-dy;
  if(cell_x(p)==cell_x(base)||cell_y(p)==cell_y(base)) {
   int de=cell_x(p)==cell_x(base)?(base>p?STRIDE:-STRIDE):(base>p?1:-1);int walls=0;
   for(int c=p+de;c!=base;c+=de){if(s.grid[c]==BRICK)walls++;if(s.grid[c]==STEEL)walls+=5;}if(walls<=1)severity+=9;
  }if(dy<8&&severity>0)threats.push_back({severity,j});
 }std::sort(threats.rbegin(),threats.rend());
 for(int k=0;k<std::min(2,int(threats.size()));k++){
  int threat=threats[k].second;if(k>0&&threats[k].first<4)break;
  int besti=-1;float bestcost=1e9;
  for(int i=3*seat;i<3*seat+3;i++)if(ctx.goal[i]!=-2){
   float dis[CELLS];std::fill(dis,dis+CELLS,INF);int target=s.tank[threat].pos;
   for(int d=0;d<4;d++){float walls=0;for(int c=target+DIR_DELTA[d],r=1;r<=8;c+=DIR_DELTA[d],r++) {
    int g=s.grid[c];if(g==OUTSIDE||g==BASE0||g==BASE1||(g==STEEL&&s.tank[i].level<2))break;
    if(g==BRICK||g==STEEL)walls+=3.4f;if(g==EMPTY)dis[c]=walls+.6f*r;
   }}flood(s,i,dis);int p=s.tank[i].alive?s.tank[i].pos:s.spawn[i];float cost=dis[p];
   if(!s.tank[i].alive)cost+=respawn_in(s,i);if(ctx.attack[i][p]<2.5f&&s.tank[i].level>=1)cost+=16;if(i%3==FAST)cost+=20;
   if(cost<bestcost){bestcost=cost;besti=i;std::copy(dis,dis+CELLS,ctx.defend[i]);}
  }if(besti>=0&&bestcost<20){ctx.goal[besti]=-2;ctx.threat[besti]=threat;}
 }
}
for(int seat=0;seat<2;seat++){std::fill(ctx.wall[seat],ctx.wall[seat]+CELLS,0);for(int i=3*seat;i<3*seat+3;i++){int p=s.tank[i].alive?s.tank[i].pos:s.spawn[i];const float*dis=ctx.goal[i]==-2?ctx.defend[i]:(ctx.goal[i]<0?ctx.attack[i]:ctx.supply[i][ctx.goal[i]]);for(int d=0;d<4;d++){int n=p+DIR_DELTA[d];if(s.grid[n]==BRICK||(s.grid[n]==STEEL&&s.tank[i].level>=2))ctx.wall[seat][n]=std::max(ctx.wall[seat][n],std::max(0.f,dis[p]-dis[n])*.85f);}int base=ctx.goal[i]==-2?s.tank[ctx.threat[i]].pos:s.base_pos[1-seat];if(cell_x(p)==cell_x(base)||cell_y(p)==cell_y(base)){int delta=cell_x(p)==cell_x(base)?(base>p?STRIDE:-STRIDE):(base>p?1:-1);for(int c=p+delta;c!=base;c+=delta){if(s.grid[c]==OUTSIDE||(s.grid[c]==STEEL&&s.tank[i].level<2))break;if(s.grid[c]==BRICK||s.grid[c]==STEEL)ctx.wall[seat][c]=std::max(ctx.wall[seat][c],ctx.goal[i]==-2?12.f:4.5f);}}}}}
float position(const State&s,int i){const auto&t=s.tank[i];if(!t.alive)return -3.f*respawn_in(s,i);float v=18-1.35f*ctx.attack[i][t.pos];int k=ctx.goal[i];if(k==-2)v=60-4.2f*ctx.defend[i][t.pos];if(k>=0&&t.level<2&&t.level==ctx.root->tank[i].level)v=(t.level==0?30.f:24.f)-2.4f*ctx.supply[i][k][t.pos];v=std::max(-35.f,v);if(t.pos!=ctx.root->tank[i].pos)v-=std::min(2.f,visits[i][t.pos]*.12f);for(int j=3*(1-i/3);j<3*(1-i/3)+3;j++)if(!s.tank[j].alive&&s.spawn[j]==t.pos&&respawn_in(s,j)<=2)v-=280;return v;}
float evaluation(const State&s,int me){if(s.done)return s.winner<0?0:(s.winner==me?100000.f:-100000.f);float vals[2]={};for(int seat=0;seat<2;seat++){vals[seat]=70.f*s.base_hp[seat]+10.f*s.kills[seat]+1.5f*s.stars_eaten[seat];for(int i=3*seat;i<3*seat+3;i++){const Tank&t=s.tank[i];if(t.alive)vals[seat]+=35+48.f*t.level+18.f*t.hp+position(s,i);else vals[seat]+=position(s,i);}}
int occ[CELLS];std::fill(occ,occ+CELLS,-1);for(int i=0;i<6;i++)if(s.tank[i].alive)occ[s.tank[i].pos]=i;for(int b=0;b<s.n_bullets;b++){const auto&bl=s.bullet[b];int seat=bl.owner/3;for(int c=bl.pos+DIR_DELTA[bl.dir],r=1;r<=s.P.size+1;c+=DIR_DELTA[bl.dir],r++){int g=s.grid[c];if(g==OUTSIDE)break;if(g==BRICK||g==STEEL){if(g==BRICK||bl.steel)vals[seat]+=ctx.wall[seat][c]/(1+.12f*r);break;}if(g==BASE0||g==BASE1){int target=g-BASE0;vals[target]-=30.f/(1+.18f*r);break;}int j=occ[c];if(j>=0){float danger=(s.tank[j].hp<=1?25.f:12.f)*std::pow(.55f,float(r-1));int exits=0;for(int d=0;d<4;d++)if((d/2)!=(bl.dir/2)&&s.grid[c+DIR_DELTA[d]]==EMPTY&&occ[c+DIR_DELTA[d]]<0)exits++;if(exits==0)danger=std::max(danger,(s.tank[j].hp<=1?20.f:10.f)/(1+.25f*r));vals[j/3]-=danger;break;}}}
if(s.wall_hash!=ctx.root->wall_hash)for(int c=0;c<CELLS;c++)if((ctx.root->grid[c]==BRICK||ctx.root->grid[c]==STEEL)&&s.grid[c]==EMPTY)for(int seat=0;seat<2;seat++)vals[seat]+=ctx.wall[seat][c];return vals[me]-vals[1-me];}
struct Choice{Orders o;float value;};
std::vector<Choice>choices(const State&s,int seat,int limit,const Orders&other){std::vector<std::pair<float,Cmd>>ls[3];for(int t=0;t<3;t++){Cmd legal[N_CMDS];int n=legal_commands(s,3*seat+t,legal);for(int j=0;j<n;j++){Orders o;o.cmd[t]=legal[j];State z=s;step_as(z,seat,o,other);ls[t].push_back({evaluation(z,seat),legal[j]});}std::stable_sort(ls[t].begin(),ls[t].end(),[](auto a,auto b){return a.first>b.first;});if(ls[t].size()>7)ls[t].resize(7);}std::vector<Choice>out;for(auto a:ls[0])for(auto b:ls[1])for(auto c:ls[2]){Orders o;o.cmd[0]=a.second;o.cmd[1]=b.second;o.cmd[2]=c.second;State z=s;step_as(z,seat,o,other);out.push_back({o,evaluation(z,seat)});}std::stable_sort(out.begin(),out.end(),[](const Choice&a,const Choice&b){return a.value>b.value;});if(int(out.size())>limit)out.resize(limit);return out;}
Orders greedy(const State&s,int seat,const Orders&other){Orders o;for(int pass=0;pass<2;pass++)for(int t=0;t<3;t++){Cmd legal[N_CMDS];int n=legal_commands(s,3*seat+t,legal);float best=-1e9;Cmd bc=0;for(int k=0;k<n;k++){Orders a=o;a.cmd[t]=legal[k];State z=s;step_as(z,seat,a,other);float v=evaluation(z,seat);if(v>best){best=v;bc=legal[k];}}o.cmd[t]=bc;}return o;}
}
void init(const State&,int){std::fill(priorGoal,priorGoal+6,-1);for(auto&row:visits)std::fill(row,row+CELLS,0);}
Orders decide(const State&s,int me){prepare(s);float sophistication=std::clamp((s.stars_eaten[1-me]-1)*.5f,0.f,1.f); float rootRisk=.75f-.45f*sophistication, continuationRisk=.8f-.4f*sophistication;Orders idle;auto enemy=choices(s,1-me,24,idle);auto seeds=enemy;
for(int b=0;b<std::min(2,int(seeds.size()));b++)for(int t=0;t<3;t++) {
 Cmd legal[N_CMDS];int n=legal_commands(s,3*(1-me)+t,legal);
 for(int k=0;k<n;k++){Orders o=seeds[b].o;o.cmd[t]=legal[k];
  if(std::none_of(enemy.begin(),enemy.end(),[&](const Choice&z){return z.o==o;}))enemy.push_back({o,0});
 }
}
auto mine=choices(s,me,60,enemy[0].o);auto quiet=choices(s,me,10,idle);for(auto a:quiet)if(std::none_of(mine.begin(),mine.end(),[&](const Choice&b){return a.o==b.o;}))mine.push_back(a);struct Ranked{int index;float value;int response;};std::vector<Ranked>rank;
 int n=mine.size(),m=enemy.size();std::vector<float> matrix(n*m);
 for(int a=0;a<n;a++)for(int b=0;b<m;b++){State z=s;step_as(z,me,mine[a].o,enemy[b].o);matrix[a*m+b]=evaluation(z,me);}
 std::vector<float> r1(n),r2(m),p1(n),p2(m),avg2(m),u1(n),u2(m);
 for(int iter=0;iter<80;iter++) {
  float sum1=0,sum2=0;for(int a=0;a<n;a++)sum1+=std::max(0.f,r1[a]);for(int b=0;b<m;b++)sum2+=std::max(0.f,r2[b]);
  for(int a=0;a<n;a++)p1[a]=sum1>1e-5?std::max(0.f,r1[a])/sum1:1.f/n;
  for(int b=0;b<m;b++){p2[b]=sum2>1e-5?std::max(0.f,r2[b])/sum2:1.f/m;avg2[b]+=p2[b];}
  std::fill(u1.begin(),u1.end(),0);std::fill(u2.begin(),u2.end(),0);float v=0;
  for(int a=0;a<n;a++)for(int b=0;b<m;b++){float x=matrix[a*m+b];u1[a]+=p2[b]*x;u2[b]-=p1[a]*x;}
  for(int a=0;a<n;a++)v+=p1[a]*u1[a];for(int a=0;a<n;a++)r1[a]+=u1[a]-v;for(int b=0;b<m;b++)r2[b]+=u2[b]+v;
 }
 for(int a=0;a<n;a++){float worst=1e9,sum=0;int wi=0;for(int b=0;b<m;b++){float v=matrix[a*m+b];if(v<worst){worst=v;wi=b;}sum+=v*avg2[b]/80;}
 rank.push_back({a,rootRisk*worst+(1-rootRisk)*sum,wi});}
 std::stable_sort(rank.begin(),rank.end(),[](auto a,auto b){return a.value>b.value;});Orders result=mine[rank[0].index].o;float best=-1e9;for(int k=0;k<std::min(8,int(rank.size()));k++){if(budget_left()<12)break;auto r=rank[k];float worst=1e9,sum=0;int responses[3]={r.response,0,int(enemy.size())>1?1:0};for(int b:responses){if(budget_left()<6)return result;State z=s;step_as(z,me,mine[r.index].o,enemy[b].o);float v=evaluation(z,me);if(!z.done){Orders eo=greedy(z,1-me,idle),mo=greedy(z,me,eo);eo=greedy(z,1-me,mo);mo=greedy(z,me,eo);State q=z;step_as(q,me,mo,eo);v=.35f*v+.65f*evaluation(q,me);}worst=std::min(worst,v);sum+=v;}float value=.8f*(continuationRisk*worst+(1-continuationRisk)*sum/3)+.2f*r.value;if(value>best){best=value;result=mine[r.index].o;}}for(int i=0;i<6;i++){priorGoal[i]=ctx.goal[i];if(s.tank[i].alive)visits[i][s.tank[i].pos]++;}return result;}
}  // namespace m_sol

namespace m_opus {
// 策略：每辆车逐条枚举合法命令，用 tank::step 精确前推一回合（对手取三种模型：不动 / 见线就打 /
// 预判我落点开炮），再做第二层"是否存在安全应对"的检查；局面评估 = 基地血量差 + 坦克得失 + 到目标的距离场。
// 目标：攻击手走到离敌方基地 2 格内的炮位；敌人逼近我方基地时最近的车转为猎杀。
#include "tank.hpp"
#include <queue>
#include <vector>
#include <cstring>
#include <algorithm>

using namespace tank;

#define FIXED_PASSES 0

static const int INF = 100000;
static int ME, OP;
static int atkField[2][CELLS];      // atkField[seat]：seat 方去打对方基地的代价场
static int huntField[3][CELLS];     // 针对敌方第 k 辆车的猎杀场
static int starField[CELLS];
static int goalOf[3];               // 0 = 攻击，1..3 = 猎杀敌车 k-1，4 = 吃星
static const int* goalField[3];

// 调参
static int FAR_ATK = 1000, FAR_K = 5, HUNT_KEEP = 4;
static double L2 = 0.5;
static int PREP_T1 = 10, PREP_T = 4, PREP_LIM1 = 9, PREP_LIM = 5, PREP_N1 = 3, PREP_N = 3;
static int BRICK_K = 2;
static int W_HUNT = 14, W_HUNT_HOT = 40;
static int W_STEP = 10, V_BASE = 100, V_MYBASE = 110, V_DEATH = 400, V_UNSAFE = 150, V_KILL = 20, V_KILLY = 12;
static int V_HP = 40, V_LEVEL = 120, B_BRICK = 6, B_FAR = 5, B_FARSTILL = 15, B_BASEFAR = 8;
static double M_STAY = 0.55, M_THREAT = 0.45, M_ANT = 0.0;

static int danger[CELLS];            // 敌车视线内的格子，寻路时加代价
static bool useDanger = false;
static int wStep[3] = {10, 10, 10};
static int DANGER_NEAR = 0, DANGER_FAR = 0;
static uint8_t lane[CELLS];          // 敌方炮线（打我基地的线、飞行中的敌弹前方）
static void dijkstra(const State& s, int* f, bool useLane = false) {
    typedef std::pair<int, int> PI;
    std::priority_queue<PI, std::vector<PI>, std::greater<PI>> pq;
    for (int c = 0; c < CELLS; ++c) if (f[c] < INF) pq.push({f[c], c});
    while (!pq.empty()) {
        PI p = pq.top(); pq.pop();
        if (p.first > f[p.second]) continue;
        for (int d = 0; d < 4; ++d) {
            int n = p.second + DIR_DELTA[d];
            uint8_t g = s.grid[n];
            int w;
            if (g == EMPTY) w = 1; else if (g == BRICK) w = 3; else continue;
            if (useLane && lane[n]) w += 8;
            if (useDanger) w += danger[n];
            if (f[n] > p.first + w) { f[n] = p.first + w; pq.push({f[n], n}); }
        }
    }
}

static bool buildAtk(const State& s, int seat, int* f, int only = -1) {
    for (int c = 0; c < CELLS; ++c) f[c] = INF;
    int B = s.base_pos[1 - seat];
    bool any = false;
    for (int d = 0; d < 4; ++d) {
        if (only >= 0 && d != only) continue;
        int bricks = 0;
        for (int k = 1; k <= 9; ++k) {
            int c = B + k * DIR_DELTA[d];
            uint8_t g = s.grid[c];
            int far = k > 2 ? (k - 2) * 2 : 0;
            if (g == EMPTY) { f[c] = std::min(f[c], 2 * bricks + far); any = true; }
            else if (g == BRICK) { f[c] = std::min(f[c], 2 * bricks + far + 2); ++bricks; any = true; }
            else if (g == WATER) continue;
            else break;
        }
    }
    useDanger = only >= 0;
    dijkstra(s, f);
    useDanger = false;
    return any;
}
static int sideField[3][CELLS];
static bool sideOk[3];
static int sideOf[3] = {-1, -1, -1};
static int lastBest[3] = {INF, INF, INF}, stuckCnt[3];
static int sidePen[3][3], sidePenUntil[3][3];

static void buildHunt(const State& s, int e, int* f) {
    for (int c = 0; c < CELLS; ++c) f[c] = INF;
    int P = s.tank[e].pos;
    for (int d = 0; d < 4; ++d) {
        for (int k = 1; k <= 7; ++k) {
            int c = P + k * DIR_DELTA[d];
            uint8_t g = s.grid[c];
            if (g == EMPTY) { if (!lane[c]) f[c] = (k == 1 ? 2 : (k == 2 ? 0 : (k - 2))); }
            else if (g == WATER) continue;
            else break;
        }
    }
    dijkstra(s, f, true);
}

static void buildLane(const State& s) {
    memset(lane, 0, sizeof lane);
    memset(danger, 0, sizeof danger);
    for (int t = 0; t < 3; ++t) {
        int e = tank_id(OP, t);
        if (!s.tank[e].alive) continue;
        for (int d = 0; d < 4; ++d)
            for (int k = 1; k <= 5; ++k) {
                int c = s.tank[e].pos + k * DIR_DELTA[d];
                if (s.grid[c] != EMPTY && s.grid[c] != WATER) break;
                danger[c] += k <= 2 ? DANGER_NEAR : DANGER_FAR;
            }
    }
    for (int t = 0; t < 3; ++t) {
        int e = tank_id(OP, t);
        if (!s.tank[e].alive) continue;
        for (int d = 0; d < 4; ++d) {
            int k = 1; bool hit = false;
            for (; k <= 14; ++k) {
                uint8_t g = s.grid[s.tank[e].pos + k * DIR_DELTA[d]];
                if (g == BASE0 + ME) { hit = true; break; }
                if (g != EMPTY && g != WATER && g != BRICK) break;
            }
            if (hit) for (int j = 1; j < k; ++j) lane[s.tank[e].pos + j * DIR_DELTA[d]] = 1;
        }
    }
    for (int b = 0; b < s.n_bullets; ++b) {
        if (seat_of(s.bullet[b].owner) == ME) continue;
        for (int k = 1; k <= 6; ++k) {
            int c = s.bullet[b].pos + k * DIR_DELTA[s.bullet[b].dir];
            if (s.grid[c] != EMPTY && s.grid[c] != WATER) break;
            lane[c] = 1;
        }
    }
}

// 敌车 e（任意一方的车）"见线就打"的命令：打 foe 方的车或基地
static Cmd threatCmd(const State& s, int e) {
    const Tank& t = s.tank[e];
    if (!t.alive || !can_fire(s, e)) return STAY;
    int side = seat_of(e);
    int best = -1, bestP = 0;
    for (int d = 0; d < 4; ++d) {
        int bricks = 0;
        for (int k = 1; k <= 14; ++k) {
            int c = t.pos + k * DIR_DELTA[d];
            uint8_t g = s.grid[c];
            if (g == WATER) continue;
            if (g == BRICK) { ++bricks; continue; }
            if (g == BASE0 + (1 - side)) { int p = 20 - bricks; if (p > bestP) { bestP = p; best = d; } break; }
            if (g != EMPTY) break;
            int v = tank_at(s, c);
            if (v >= 0) {
                if (seat_of(v) != side && bricks == 0 && k <= 8) { int p = 100 - k; if (p > bestP) { bestP = p; best = d; } }
                break;
            }
        }
    }
    return best < 0 ? STAY : cmd_fire(best);
}

static Orders threatOrders(const State& s, int side) {
    Orders o;
    for (int t = 0; t < 3; ++t) o.cmd[t] = threatCmd(s, tank_id(side, t));
    return o;
}

static int destOf(const State& s, int i, Cmd c) {
    int p = s.tank[i].pos;
    auto go = [&](int d) { int n = p + DIR_DELTA[d]; if (s.grid[n] == EMPTY && tank_at(s, n) < 0) p = n; };
    if (is_move(c)) go(c - 1);
    else if (is_move2(c)) { go((c - 9) / 4); go((c - 9) % 4); }
    return p;
}

// 预判模型：能开炮的敌车朝我车 i 的落点（2 格内同线）开炮
static Orders anticipateOrders(const State& s, int side, int i, int dest) {
    Orders o = threatOrders(s, side);
    for (int t = 0; t < 3; ++t) {
        int e = tank_id(side, t);
        if (!s.tank[e].alive || !can_fire(s, e)) continue;
        for (int d = 0; d < 4; ++d) {
            for (int k = 1; k <= 2; ++k) {
                int c = s.tank[e].pos + k * DIR_DELTA[d];
                uint8_t g = s.grid[c];
                if (g != EMPTY && g != WATER) break;
                if (c == dest) { o.cmd[t] = cmd_fire(d); break; }
                int v = tank_at(s, c);
                if (v >= 0 && v != i) break;
            }
        }
    }
    return o;
}

static double evalState(const State& s0, const State& s) {
    double v = 0;
    if (s.done) {
        if (s.winner == ME) v += 100000; else if (s.winner == OP) v -= 100000;
    }
    v += V_BASE * (s0.base_hp[OP] - s.base_hp[OP]);
    v -= V_MYBASE * (s0.base_hp[ME] - s.base_hp[ME]);
    for (int t = 0; t < 3; ++t) {
        int i = tank_id(ME, t), e = tank_id(OP, t);
        const Tank& a0 = s0.tank[i]; const Tank& a = s.tank[i];
        if (a0.alive) {
            if (!a.alive) v -= V_DEATH + 60 * a0.level;
            else {
                int dh = a.hp - 2 * (a.level - a0.level) - a0.hp;
                v += V_HP * dh;
                v += V_LEVEL * (a.level - a0.level);
                int f = goalField[t][a.pos];
                if (f >= INF) f = 60;
                v -= wStep[t] * f;
            }
        }
        const Tank& b0 = s0.tank[e]; const Tank& b = s.tank[e];
        if (b0.alive) {
            if (!b.alive) {
                int dy = std::abs(cell_y(b0.pos) - cell_y(s.spawn[e]));
                v += V_KILL + V_KILLY * dy + 60 * b0.level;
            } else {
                int dh = b.hp - 2 * (b.level - b0.level) - b0.hp;
                v -= V_HP * dh;
                v -= V_LEVEL * (b.level - b0.level);
            }
        }
    }
    return v;
}

// 命令本身的启发加分（前推一回合看不到的远期收益）
static double cmdBonus(const State& s, int i, Cmd c, const int* field) {
    if (!is_fire(c)) return 0;
    int d = c - 5;
    const Tank& t = s.tank[i];
    for (int k = 1; k <= 14; ++k) {
        int cc = t.pos + k * DIR_DELTA[d];
        uint8_t g = s.grid[cc];
        if (g == WATER) continue;
        if (g == BRICK) {
            if (k <= BRICK_K && field[cc] <= field[t.pos] && field[cc] < INF) return B_BRICK;
            // 炮线后面是敌方基地
            for (int kk = k + 1; kk <= 14; ++kk) {
                uint8_t g2 = s.grid[t.pos + kk * DIR_DELTA[d]];
                if (g2 == BASE0 + OP) return B_BRICK;
                if (g2 != EMPTY && g2 != WATER && g2 != BRICK) break;
            }
            return -3;
        }
        if (g == BASE0 + OP) return k > 2 ? B_BASEFAR : 0;
        if (g == BASE0 + ME) return -400;
        if (g != EMPTY) return -3;
        int v = tank_at(s, cc);
        if (v >= 0) {
            if (seat_of(v) == ME) return -300;
            if (k <= 2) return 0;
            if (field[t.pos] <= FAR_ATK && k > FAR_K) return -3;
            bool still = s.tank[v].last_fire >= s.turn - 1;
            return (still ? B_FARSTILL : B_FAR) - k;
        }
    }
    return -3;
}

static bool safeNext(const State& s1, int i) {
    const Tank& t = s1.tank[i];
    if (!t.alive) return true;
    Orders eo = threatOrders(s1, OP);
    Cmd list[N_CMDS];
    int n = legal_commands(s1, i, list);
    for (int k = 0; k < n; ++k) {
        State s2 = s1;
        Orders mo; mo.cmd[type_of(i)] = list[k];
        step_as(s2, ME, mo, eo);
        if (s2.tank[i].alive && s2.tank[i].hp >= t.hp) return true;
        if (s2.done && s2.winner == ME) return true;
    }
    return false;
}

void init(const State& s, int me) { ME = me; OP = 1 - me; }

Orders decide(const State& s, int me) {
    ME = me; OP = 1 - me;
    Orders orders;
    buildAtk(s, ME, atkField[ME]);
    buildAtk(s, OP, atkField[OP]);
    buildLane(s);

    // 吃星场
    bool anyStar = false;
    for (int c = 0; c < CELLS; ++c) starField[c] = INF;
    for (int k = 0; k < s.n_supply; ++k) if (s.star_mask >> k & 1) { starField[s.supply[k]] = 0; anyStar = true; }
    if (anyStar) dijkstra(s, starField);

    // 三个方向的炮位分配：尽量一车一个方向，避免挤在同一条路上互相挡
    {
        const int sd[3] = {ME == 0 ? DOWN : UP, LEFT, RIGHT};
        for (int k = 0; k < 3; ++k) sideOk[k] = buildAtk(s, ME, sideField[k], sd[k]);
        for (int t = 0; t < 3; ++t) {
            int i = tank_id(ME, t);
            if (!s.tank[i].alive) { stuckCnt[t] = 0; lastBest[t] = INF; continue; }
            if (sideOf[t] >= 0) {
                int f = sideField[sideOf[t]][s.tank[i].pos];
                if (f < lastBest[t]) { lastBest[t] = f; stuckCnt[t] = 0; }
                else if (f > 0 && ++stuckCnt[t] >= 8) {
                    sidePen[t][sideOf[t]] = 25; sidePenUntil[t][sideOf[t]] = s.turn + 30;
                    stuckCnt[t] = 0; lastBest[t] = INF;
                }
            }
        }
        int bestTot = INF, bestA[3] = {0, 0, 0};
        for (int a = 0; a < 27; ++a) {
            int as[3] = {a % 3, a / 3 % 3, a / 9};
            int tot = 0, cnt[3] = {0, 0, 0};
            for (int t = 0; t < 3; ++t) {
                int i = tank_id(ME, t);
                int k = as[t];
                if (!sideOk[k]) { tot += 1000; continue; }
                cnt[k]++;
                int pos = s.tank[i].alive ? s.tank[i].pos : s.spawn[i];
                int f = sideField[k][pos]; if (f >= INF) f = 200;
                if (t == FAST) f = (f + 1) / 2;
                if (s.turn < sidePenUntil[t][k]) f += sidePen[t][k];
                if (k != sideOf[t]) f += 3;
                tot += f;
            }
            for (int k = 0; k < 3; ++k) if (cnt[k] > 1) tot += 12 * (cnt[k] - 1);
            if (tot < bestTot) { bestTot = tot; for (int t = 0; t < 3; ++t) bestA[t] = as[t]; }
        }
        for (int t = 0; t < 3; ++t) {
            if (bestA[t] != sideOf[t]) { sideOf[t] = bestA[t]; stuckCnt[t] = 0; lastBest[t] = INF; }
            goalOf[t] = 0;
            goalField[t] = sideOk[sideOf[t]] ? sideField[sideOf[t]] : atkField[ME];
        }
    }

    // 猎杀分配
    for (int t = 0; t < 3; ++t) wStep[t] = W_STEP;
    bool huntBuilt[3] = {false, false, false};
    int order[3] = {0, 1, 2};
    std::sort(order, order + 3, [&](int a, int b) {
        int ea = tank_id(OP, a), eb = tank_id(OP, b);
        int fa = s.tank[ea].alive ? atkField[OP][s.tank[ea].pos] : INF;
        int fb = s.tank[eb].alive ? atkField[OP][s.tank[eb].pos] : INF;
        return fa < fb;
    });
    bool used[3] = {false, false, false};
    int nHunt = 0;
    for (int oi = 0; oi < 3; ++oi) {
        int k = order[oi], e = tank_id(OP, k);
        if (!s.tank[e].alive) continue;
        int thr = atkField[OP][s.tank[e].pos];
        if (thr > 7) continue;
        buildHunt(s, e, huntField[k]); huntBuilt[k] = true;
        int best = -1, bd = INF;
        for (int t = 0; t < 3; ++t) {
            int i = tank_id(ME, t);
            if (used[t] || !s.tank[i].alive) continue;
            int dd = huntField[k][s.tank[i].pos];
            if (t == FAST) dd = (dd + 1) / 2;
            if (goalField[t][s.tank[i].pos] <= HUNT_KEEP && dd > 2) continue;
            if (dd < bd) { bd = dd; best = t; }
        }
        if (best >= 0 && bd <= 14 && nHunt < (s.base_hp[ME] > s.base_hp[OP] + 6 ? 0 : 1)) { ++nHunt; used[best] = true; goalOf[best] = 1 + k; goalField[best] = huntField[k]; wStep[best] = thr <= 1 ? W_HUNT_HOT : W_HUNT; }
    }
    // 出星前抢占补给点（每批出星前 PREP_T 回合起）
    {
        int W = s.turn < 10 ? 10 : 10 + ((s.turn - 10 + 19) / 20) * 20;
        bool first = W == 10;
        if (W - s.turn <= (first ? PREP_T1 : PREP_T) && W <= 290) {
            static int spf[MAX_SUPPLY][CELLS];
            for (int k = 0; k < s.n_supply; ++k) {
                for (int c = 0; c < CELLS; ++c) spf[k][c] = INF;
                spf[k][s.supply[k]] = 0;
                dijkstra(s, spf[k]);
            }
            int lim = first ? PREP_LIM1 : PREP_LIM;
            int maxN = first ? PREP_N1 : PREP_N;
            int bestTot = INF, bestA[3] = {-1, -1, -1};
            // 每辆车选一个补给点或不去（-1）
            for (int a = 0; a < 64; ++a) {
                int as[3] = {a % 4 - 1, a / 4 % 4 - 1, a / 16 % 4 - 1};
                int tot = 0, cnt = 0; bool ok = true;
                for (int t = 0; t < 3 && ok; ++t) {
                    int k = as[t];
                    if (k < 0) { tot += lim + 1; continue; }
                    int i = tank_id(ME, t);
                    if (k >= s.n_supply || !s.tank[i].alive || goalOf[t] != 0 || s.tank[i].level >= 2) { ok = false; break; }
                    for (int u = 0; u < t; ++u) if (as[u] == k) ok = false;
                    int d = spf[k][s.tank[i].pos];
                    if (t == FAST) d = (d + 1) / 2;
                    if (d > lim) ok = false;
                    tot += d; ++cnt;
                }
                if (!ok || cnt > maxN) continue;
                if (tot < bestTot) { bestTot = tot; for (int t = 0; t < 3; ++t) bestA[t] = as[t]; }
            }
            static int prepF[3][CELLS];
            for (int t = 0; t < 3; ++t) if (bestA[t] >= 0) {
                memcpy(prepF[t], spf[bestA[t]], sizeof prepF[t]);
                goalOf[t] = 4; goalField[t] = prepF[t];
            }
        }
    }
    // 吃星：星近就顺路吃
    if (anyStar) {
        for (int t = 0; t < 3; ++t) {
            int i = tank_id(ME, t);
            if (!s.tank[i].alive || goalOf[t] != 0 || s.tank[i].level >= 2) continue;
            int sd = starField[s.tank[i].pos];
            int lim = s.tank[i].level == 0 ? 5 : 3;
            if (sd <= lim && goalField[t][s.tank[i].pos] > 0) { goalOf[t] = 4; goalField[t] = starField; }
        }
    }

    const int seq[3] = {FIRE, ARMOR, FAST};
    int passes = 0;
    for (int pass = 0; pass < 2; ++pass) {
        if (pass > 0) {
            if (FIXED_PASSES ? pass >= FIXED_PASSES : budget_left() < 25) break;
        }
        ++passes;
        bool changed = false;
        for (int si = 0; si < 3; ++si) {
            int t = seq[si], i = tank_id(ME, t);
            if (!s.tank[i].alive) continue;
            Cmd list[N_CMDS];
            int n = legal_commands(s, i, list);
            bool cf = can_fire(s, i);
            Orders eStay, eThr = threatOrders(s, OP);
            double bestV = -1e18; Cmd bestC = STAY;
            for (int k = 0; k < n; ++k) {
                Cmd c = list[k];
                if (is_fire(c) && !cf) continue;
                Orders mo = orders; mo.cmd[t] = c;
                double v = cmdBonus(s, i, c, goalField[t]);
                Orders eAnt = anticipateOrders(s, OP, i, destOf(s, i, c));
                const Orders* models[3] = {&eStay, &eThr, &eAnt};
                const double wts[3] = {M_STAY, M_THREAT, M_ANT};
                for (int m = 0; m < 3; ++m) {
                    State s1 = s;
                    step_as(s1, ME, mo, *models[m]);
                    double ev = evalState(s, s1);
                    if (wts[m] <= 0) continue;
                    if (!s1.done && s1.tank[i].alive && L2 > 0) {
                        Cmd l2[N_CMDS];
                        int n2 = legal_commands(s1, i, l2);
                        bool cf2 = can_fire(s1, i);
                        Orders e2; if (m >= 1) e2 = threatOrders(s1, OP);
                        double b2 = -1e18;
                        for (int k2 = 0; k2 < n2; ++k2) {
                            if (is_fire(l2[k2]) && !cf2) continue;
                            State s2 = s1;
                            Orders m2; m2.cmd[t] = l2[k2];
                            step_as(s2, ME, m2, e2);
                            double e = evalState(s, s2) + cmdBonus(s1, i, l2[k2], goalField[t]);
                            if (e > b2) b2 = e;
                        }
                        ev = (1 - L2) * ev + L2 * b2;
                    }
                    if (!s1.done && s1.tank[i].alive && !safeNext(s1, i)) ev -= V_UNSAFE;
                    v += wts[m] * ev;
                }
                if (v > bestV) { bestV = v; bestC = c; }
            }
            if (bestC != orders.cmd[t]) changed = true;
            orders.cmd[t] = bestC;
        }
        if (!changed) break;
    }
#ifdef DBG
    for (int t = 0; t < 3; ++t) { int i = tank_id(ME, t); fprintf(stderr, "t%d goal%d side%d f%d w%d | ", t, goalOf[t], sideOf[t], s.tank[i].alive ? goalField[t][s.tank[i].pos] : -1, wStep[t]); }
    fputc(10, stderr);
#endif
    return orders;
}
#ifdef FIXED_PASSES
#undef FIXED_PASSES
#endif
}  // namespace m_opus

namespace m_baseline {
// baseline.cpp —— 基准（正式比赛的 0 分线）。
//
// 规则型，思路常规，完全确定（不看时间，不用随机数）：
//   分工：火力型主攻，走一条侧路；快速型有星星先抢星，然后走另一条侧路进攻；
//         装甲型走正面，但有敌车闯到家门口而自己离得不远时回防去打它。刚复活的车也先打家门口的敌车。
//   每辆车把自己的每条合法命令都用引擎前推一回合（假设对方不动、子弹照飞），
//   看会不会挨打、会不会误伤，再加上"离目标近了多少""这一炮打得到什么"的规则分，取最高的。
//   这样自然就会躲已经在飞的子弹；另外单独处理"近处有敌车能开炮正对着我"的情况。
//   装填：开不了炮时合法命令里没有开炮，自然会去走位；贴脸又开不了炮时会让开炮线。
// 最多前推一回合，没有搜索。
#include "tank.hpp"

using namespace tank;

static const int FAR = 9999;
#ifndef BL_GUARD
#define BL_GUARD 0              // 1 = 装甲型专职守家：没有敌车闯进来时站在基地正前方第 3 格，不去进攻
#endif
#ifndef BL_ALLSTAR
#define BL_ALLSTAR 0            // 1 = 三辆车都先吃星（升级值钱的规则下用）
#endif
#ifndef BL_NOSTAR
#define BL_NOSTAR 0             // 1 = 快速型不绕路吃星
#endif
#ifndef GUARD_REACH
#define GUARD_REACH 10          // 装甲型离闯入的敌车不超过这么多格就回防
#endif
static int my_seat;
static int last_pos[3], last_cmd[3], stuck[3];     // 上一回合的位置和命令：同一步连着走不成就降权，免得卡死
static int lane_of[3];                              // 每辆车进攻走哪条炮线（方向位掩码），开局定好
static int far_shots[3], kills_then[3], bored_until[3];   // 朝敌车连开几炮都没打掉（多半是互相抵消）：先不打了，绕路

// 带权最短路。dist 里事先填好起点代价（其余 FAR）；空地一步 1，砖墙 brick_cost（要先打掉），其他不可走。
static bool crowded[CELLS];                         // 队友占着的格子：寻路时加代价，免得排队堵在一条道上
static void flood(const State& s, int* dist, int brick_cost) {
    static int queue[CELLS * 8];
    int head = 0, tail = 0;
    for (int c = 0; c < CELLS; ++c)
        if (dist[c] < FAR) queue[tail++] = c;
    while (head < tail) {
        const int c = queue[head++ % (CELLS * 8)];
        for (int d = 0; d < 4; ++d) {
            const int n = c + DIR_DELTA[d];
            const uint8_t g = s.grid[n];
            if (g != EMPTY && g != BRICK) continue;
            const int nd = dist[c] + (g == BRICK ? brick_cost : 1) + (crowded[n] ? 4 : 0);
            if (nd < dist[n]) { dist[n] = nd; queue[tail++ % (CELLS * 8)] = n; }
        }
    }
}

// 进攻图：到"能打到对方基地的格子"的代价。基地只能沿它所在的行和列被打到，所以一共三条炮线：
// 正面一列、左右两条沿底边的行。lanes 是允许走的炮线（按方向的位掩码），两辆进攻的车各走一边。
static void attack_map(const State& s, int me, int lanes, int* dist) {
    for (int c = 0; c < CELLS; ++c) dist[c] = FAR;
    for (int d = 0; d < 4; ++d) {
        if (!((lanes >> d) & 1)) continue;
        int bricks = 0, k = 1;
        for (int c = s.base_pos[1 - me] + DIR_DELTA[d];; c += DIR_DELTA[d], ++k) {
            const uint8_t g = s.grid[c];
            const int far = k <= 4 ? 0 : k - 4;            // 4 格内算到位；更远的还得往前走
            if (g == BRICK) {                              // 炮线上的砖：打掉之后站进去也是射击位
                dist[c] = 2 * bricks + 3 + far;            // （两侧被钢墙封住时，围墙那一格是唯一的侧面射击位）
                ++bricks;
                continue;
            }
            if (g == WATER) continue;
            if (g != EMPTY) break;
            dist[c] = 2 * bricks + far;                    // 中间每块砖要多打一炮
        }
    }
    flood(s, dist, 3);
}

// 到某些格子的距离图。
static void target_map(const State& s, const int* cells, int n, int* dist) {
    for (int c = 0; c < CELLS; ++c) dist[c] = FAR;
    for (int k = 0; k < n; ++k) dist[cells[k]] = 0;
    flood(s, dist, 3);
}

// 追击图：到"和敌车 e 在同一条畅通炮线上"的格子的距离。
static void hunt_map(const State& s, int e, int* dist) {
    for (int c = 0; c < CELLS; ++c) dist[c] = FAR;
    for (int d = 0; d < 4; ++d) {
        int k = 1;
        for (int c = s.tank[e].pos + DIR_DELTA[d]; s.grid[c] == EMPTY || s.grid[c] == WATER; c += DIR_DELTA[d], ++k)
            if (s.grid[c] == EMPTY) dist[c] = k / 2;
    }
    flood(s, dist, 3);
}

static int manhattan(int a, int b) {
    const int dx = cell_x(a) - cell_x(b), dy = cell_y(a) - cell_y(b);
    return (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
}

// a、b 在同一行或同一列，中间没有墙和坦克（水不挡子弹）：返回距离，否则 0。
static int clear_line(const State& s, int a, int b) {
    for (int d = 0; d < 4; ++d) {
        int k = 1;
        for (int c = a + DIR_DELTA[d]; s.grid[c] == EMPTY || s.grid[c] == WATER; c += DIR_DELTA[d], ++k) {
            if (c == b) return k;
            if (tank_at(s, c) >= 0) break;
        }
    }
    return 0;
}

// 朝方向 d 开一炮值多少分：看炮线上先碰到什么。
static int fire_value(const State& s, int me, int i, int d, bool brick_on_path, bool bored, bool* far_tank) {
    int bricks = 0, k = 1;
    for (int c = s.tank[i].pos + DIR_DELTA[d];; c += DIR_DELTA[d], ++k) {
        const uint8_t g = s.grid[c];
        if (g == WATER) continue;
        if (g == BRICK) { ++bricks; continue; }
        if (g == BASE0 + (1 - me)) {                                  // 对方基地（隔着砖也值得打）：比打车优先，车三回合就复活，基地血不会回
            if (k <= 4) return 700 - 40 * bricks;
            break;                                                    // 太远不打：子弹飞到之前不能再开炮，还容易被挡
        }
        if (g == BASE0 + me) return bricks ? -500 : -1000;            // 自己的基地
        if (g != EMPTY) break;                                        // 钢墙、界外
        if (bricks) continue;                                         // 砖后面的车和子弹先不管
        for (int b = 0; b < s.n_bullets; ++b)                         // 正对着飞来的敌方子弹：开炮能把它抵消掉
            if (s.bullet[b].pos == c && s.bullet[b].dir == (d ^ 1) && seat_of(s.bullet[b].owner) != me && k <= 6) return 150;
        const int v = tank_at(s, c);
        if (v < 0) continue;
        if (seat_of(v) == me) return -1000;                           // 队友
        *far_tank = true;                                             // 这一炮是朝敌车打的（记数用）
        if (k <= 2 && !can_fire(s, v)) return 600;                    // 2 格内而且它正在装填：抵消不了，最值得打
        if (bored) return -5;                                         // 对着打了几炮都被抵消：先不打，绕开
        if (k <= 2) return 500;                                       // 2 格内：当回合就到
        return k <= 4 ? 200 : -5;                                     // 远一些：对方来得及躲或者开炮抵消，再远就不浪费时间了
    }
    return (bricks && brick_on_path) ? 120 : -5;                      // 挡路的砖 / 空炮
}

void init(const State& s, int me) {
    my_seat = me;
    // 火力型走离自己出生点近的那一侧，快速型走另一侧；正面那一列对着对方的出生点，容易被堵，不走。
    const int fire_side = cell_x(s.spawn[tank_id(me, FIRE)]) <= cell_x(s.base_pos[me]) ? LEFT : RIGHT;
    lane_of[FIRE] = 1 << fire_side;
    lane_of[FAST] = 1 << (fire_side ^ 1);
    lane_of[ARMOR] = 1 << (me == 0 ? DOWN : UP);            // 装甲型走正面（从对方基地看过来的那一列）
    for (int k = 0; k < 3; ++k) { last_pos[k] = -1; last_cmd[k] = STAY; stuck[k] = 0; far_shots[k] = 0; kills_then[k] = 0; bored_until[k] = 0; }
}

Orders decide(const State& s, int me) {
    static int goal[CELLS];
    Orders mine, theirs;
    const int home = s.base_pos[me];


    for (int type = 0; type < 3; ++type) {
        const int i = tank_id(me, type);
        const Tank& t = s.tank[i];
        if (!t.alive) { last_pos[type] = -1; stuck[type] = 0; continue; }

        // 上一回合下了移动命令却没动：记一次，同一条命令这回合降权。
        if (last_pos[type] == t.pos && last_cmd[type] != STAY && !is_fire(Cmd(last_cmd[type]))) stuck[type] += 1;
        else stuck[type] = 0;

        // ---- 这辆车的目标：填好 goal[] ----
        for (int c = 0; c < CELLS; ++c) crowded[c] = false;
        for (int j = 3 * me; j < 3 * me + 3; ++j)
            if (j != i && s.tank[j].alive) crowded[s.tank[j].pos] = true;
        // 闯到我方基地附近（7 格内）的敌车：装甲型离它不太远就回防去追；另外两辆只有自己还在家门口（比如刚复活）
        // 时才先去打它，出了门就不回头，免得在半路来回摇摆。
        int intruder = -1, intruder_dist = FAR;
        for (int e = 3 * (1 - me); e < 3 * (1 - me) + 3; ++e) {
            if (!s.tank[e].alive || manhattan(s.tank[e].pos, home) > 7) continue;
            const int gap = manhattan(s.tank[e].pos, t.pos);
            if ((type == ARMOR ? (BL_GUARD || gap <= GUARD_REACH) : manhattan(t.pos, home) <= 5) && gap < intruder_dist) { intruder = e; intruder_dist = gap; }
        }
        if (intruder >= 0) {
            hunt_map(s, intruder, goal);                             // 去和它对上炮线
        } else if (BL_GUARD && type == ARMOR) {
            int post = home + 3 * DIR_DELTA[me == 0 ? UP : DOWN];
            if (s.grid[post] != EMPTY) post = s.spawn[i];
            target_map(s, &post, 1, goal);
        } else {
            attack_map(s, me, lane_of[type], goal);
            if (goal[t.pos] >= FAR) attack_map(s, me, 15, goal);      // 这条炮线被钢墙封死了：哪条都行
            // 快速型：有星星、自己没满级、而且还没打到对方家门口（进攻图上还差 4 步以上）时，先去吃星。
            if (!BL_NOSTAR && (type == FAST || BL_ALLSTAR) && s.star_mask && t.level < s.P.max_level && goal[t.pos] > 3) {
                int stars[MAX_SUPPLY], n = 0;
                for (int k = 0; k < s.n_supply; ++k)
                    if ((s.star_mask >> k) & 1) stars[n++] = s.supply[k];
                target_map(s, stars, n, goal);
            }
        }
        int best_step = -1;                                           // 朝目标最近的邻格方向（判断"挡路的砖"用）
        for (int d = 0, best = goal[t.pos]; d < 4; ++d)
            if (goal[t.pos + DIR_DELTA[d]] < best) { best = goal[t.pos + DIR_DELTA[d]]; best_step = d; }

        // ---- 逐条命令打分 ----
        Cmd list[N_CMDS];
        const int n = legal_commands(s, i, list);
        int best_score = -1000000;
        Cmd best_cmd = STAY;
        bool best_far = false;
        for (int k = 0; k < n; ++k) {
            const Cmd c = list[k];
            Orders trial = mine;                                      // 前面的车已经定下的命令也带上
            trial.cmd[type] = c;
            State next = s;
            step_as(next, me, trial, theirs);                         // 前推一回合：对方不动，子弹照飞

            int score = 0;
            // 挨打、误伤、打中：直接看前推结果。
            for (int j = 3 * me; j < 3 * me + 3; ++j)
                if (s.tank[j].alive) score -= 1000 * (s.tank[j].hp - (next.tank[j].alive ? next.tank[j].hp : 0));
            for (int e = 3 * (1 - me); e < 3 * (1 - me) + 3; ++e)
                if (s.tank[e].alive) score += 400 * (s.tank[e].hp - (next.tank[e].alive ? next.tank[e].hp : 0));
            score -= 1000 * (s.base_hp[me] - next.base_hp[me]);
            score += 300 * (s.base_hp[1 - me] - next.base_hp[1 - me]);

            const int pos = next.tank[i].alive ? next.tank[i].pos : t.pos;
            // 近处（2 格内，子弹当回合就到）有能开炮的敌车正对着我：除非我朝它开炮（两发会抵消），否则危险。
            for (int e = 3 * (1 - me); e < 3 * (1 - me) + 3; ++e) {
                if (!s.tank[e].alive || !can_fire(s, e)) continue;
                const int gap = clear_line(s, s.tank[e].pos, pos);
                if (gap == 0 || gap > 2) continue;
                bool answering = false;
                if (is_fire(c)) {
                    int probe = t.pos;
                    for (int step_k = 0; step_k < gap; ++step_k) probe += DIR_DELTA[c - 5];
                    answering = probe == s.tank[e].pos;
                }
                if (!answering) score -= 250;
            }
            // 前推之后还有子弹正对着我飞来（下一回合到）：尽量别待在这条线上。
            for (int b = 0; b < next.n_bullets; ++b) {
                int probe = next.bullet[b].pos;
                for (int step_k = 0; step_k < 4; ++step_k) {
                    probe += DIR_DELTA[next.bullet[b].dir];
                    if (next.grid[probe] != EMPTY && next.grid[probe] != WATER) break;
                    if (probe == pos) { score -= 40; break; }
                }
            }
            // 规则分：开炮看打得到什么，移动看离目标近了多少。
            bool far_tank = false;
            if (is_fire(c))
                score += fire_value(s, me, i, c - 5, best_step == c - 5 && s.grid[t.pos + DIR_DELTA[c - 5]] == BRICK,
                                    s.turn < bored_until[type], &far_tank);
            score -= 10 * (goal[pos] < FAR ? goal[pos] : 200);
            if (c == STAY) score -= 1;
            if (c == last_cmd[type]) score -= 30 * stuck[type];
            if (score > best_score) { best_score = score; best_cmd = c; best_far = far_tank; }
        }
        // 朝敌车连开 3 炮没有战果（多半是面对面互相抵消）：歇 8 回合，期间只打正在装填的敌车。
        if (s.kills[me] != kills_then[type]) { kills_then[type] = s.kills[me]; far_shots[type] = 0; }
        if (best_far && ++far_shots[type] >= 3) { far_shots[type] = 0; bored_until[type] = s.turn + 8; }
        mine.cmd[type] = best_cmd;
        last_pos[type] = t.pos;
        last_cmd[type] = best_cmd;
    }
    return mine;
}
#ifdef BL_GUARD
#undef BL_GUARD
#endif
#ifdef BL_ALLSTAR
#undef BL_ALLSTAR
#endif
#ifdef BL_NOSTAR
#undef BL_NOSTAR
#endif
#ifdef GUARD_REACH
#undef GUARD_REACH
#endif
}  // namespace m_baseline

namespace m_doubao {
// bot.cpp —— 坦克大战 bot（下半场：baseline 式可靠推进 + 躲闪 + 抢星 + 专守装甲）
//
// 上半场教训：联合 maximin 过度保守，三辆车在中线反复横跳、从不点基地（很多图中轴有钢墙，
// 必须绕侧翼），被对手慢慢磨掉基地。本版用"已被证明能走到基地"的 BFS 推进核：
//   距离场 = 从敌方基地做 BFS，空地、砖都可走（砖能打掉），钢/水/基地不可走。
//   沿距离场下降方向走；下一格是砖就先开炮；炮线能到基地就点基地。
// 在这个核上叠加：
//   - FAST：开局直冲中线抢第一批星（速度 2，约 T3 到、T11 吃到），之后变侧翼攻击手；
//   - FIRE：主攻，沿场推进、清砖、点基地；
//   - ARMOR：默认一起进攻；当敌车逼近我方基地时回防，朝最危险敌车 EMPTY-BFS 拦截并击杀；
//   - 所有车：本回合会被在飞子弹命中时，优先选"仍朝目标前进"的安全躲闪；躲不掉才开炮抵消或硬扛最小损失；
//   - 开炮优先级：能直接点基地（炮线无钢）> 打威胁我方基地/高等级的敌车 > 清挡路砖；不朝队友炮线开炮。
#include "tank.hpp"

#include <algorithm>

using namespace tank;

namespace {

constexpr int INF = 1000000;
int G_ME;

int g_atk[2][CELLS];              // 从基地出发、穿空地+砖的 BFS
int g_starBfs[MAX_SUPPLY][CELLS]; // 从补给点出发、只走空地的 BFS
uint64_t g_wall_hash = ~0ULL;

// 从 src 做 BFS：passBrick=true 时空地与砖都可走（砖代价1），否则只走空地。
void bfs_from(const State& s, int src, int* dist, bool passBrick) {
    for (int c = 0; c < CELLS; ++c) dist[c] = INF;
    int q[CELLS], hh = 0, tt = 0;
    dist[src] = 0; q[tt++] = src;
    while (hh < tt) {
        const int c = q[hh++];
        for (int d = 0; d < 4; ++d) {
            const int n = c + DIR_DELTA[d];
            const uint8_t g = s.grid[n];
            const bool ok = (g == EMPTY) || (passBrick && g == BRICK);
            if (ok && dist[n] == INF) { dist[n] = dist[c] + 1; q[tt++] = n; }
        }
    }
}

void ensure_dist(const State& s) {
    if (s.wall_hash == g_wall_hash) return;
    g_wall_hash = s.wall_hash;
    bfs_from(s, s.base_pos[0], g_atk[0], true);
    bfs_from(s, s.base_pos[1], g_atk[1], true);
    for (int k = 0; k < s.n_supply; ++k) bfs_from(s, s.supply[k], g_starBfs[k], false);
}

inline int adist(int base, int c) { int d = g_atk[base][c]; return d >= INF ? 999 : d; }

// ---------------- 射线 ----------------
struct Ray { int kind, tank, seat, cell, dist; };
Ray raycast(const State& s, int pos, int d) {
    int c = pos;
    for (int k = 1; k <= 16; ++k) {
        c += DIR_DELTA[d];
        const int tv = tank_at(s, c);
        if (tv >= 0) return {1, tv, -1, c, k};
        const uint8_t g = s.grid[c];
        if (g == BASE0 || g == BASE1) return {2, -1, g - BASE0, c, k};
        if (g == BRICK) return {3, -1, -1, c, k};
        if (g == STEEL) return {4, -1, -1, c, k};
        if (g == OUTSIDE) return {6, -1, -1, c, k};
    }
    return {0, -1, -1, NO_CELL, 0};
}

// 不考虑坦克，炮线能否打到某基地（中间只有空/水/砖，无钢、无界外、无另一基地）
bool base_lane(const State& s, int pos, int d, int baseSeat) {
    for (int c = pos + DIR_DELTA[d];; c += DIR_DELTA[d]) {
        const uint8_t g = s.grid[c];
        if (g == BASE0 + baseSeat) return true;
        if (g == STEEL || g == OUTSIDE || g == BASE0 + (1 - baseSeat)) return false;
    }
}

// 仅这辆车行动（其余全部 STAY，敌方不开新炮）后是否挨打——用于判断"在飞子弹"的威胁。
bool would_hit(const State& s, int i, Cmd c) {
    State t = s;
    Orders o[2];
    o[seat_of(i)].cmd[type_of(i)] = c;
    step(t, o[0], o[1]);
    return !t.tank[i].alive || t.tank[i].hp < s.tank[i].hp;
}

bool safe_cmd(const State& s, int i, Cmd c) { return !would_hit(s, i, c); }

// 敌车这一回合若原地朝 target 开火能否命中 target 格（不考虑它会不会真的开，只看几何）。
bool enemy_aims_cell(const State& s, int j, int target) {
    if (!s.tank[j].alive || !can_fire(s, j)) return false;
    const int from = s.tank[j].pos;
    if (from == target) return false;
    const int fx = cell_x(from), fy = cell_y(from), tx = cell_x(target), ty = cell_y(target);
    if (fx != tx && fy != ty) return false;
    const int d = fx == tx ? (ty < fy ? UP : DOWN) : (tx < fx ? LEFT : RIGHT);
    for (int c = from + DIR_DELTA[d]; c != target; c += DIR_DELTA[d]) {
        const uint8_t g = s.grid[c];
        if (g == STEEL || g == OUTSIDE || g == BASE0 || g == BASE1) return false;
        if (tank_at(s, c) >= 0) return false;
    }
    return true;
}

// ---------------- 角色 ----------------
// 0=攻击（沿 g_atk[foe]），1=抢星，2=专守基地
int role_of(const State& s, int i) {
    const int ty = type_of(i), me = seat_of(i), foe = 1 - me;
    if (ty == ARMOR) {
        int threat = INF;
        for (int j = 3 * foe; j < 3 * foe + 3; ++j)
            if (s.tank[j].alive) threat = std::min(threat, adist(me, s.tank[j].pos));
        return threat <= 16 ? 2 : 0;
    }
    if (ty == FIRE) return 0;
    // FAST
    if (s.tank[i].level >= 2) return 0;
    bool starSoon = false;
    if (s.star_mask) {
        for (int k = 0; k < s.n_supply; ++k) if ((s.star_mask >> k) & 1) starSoon = true;
    } else {
        for (int kk = s.turn + 1; kk <= s.turn + 7; ++kk)
            if (kk >= s.P.supply_first && (kk - s.P.supply_first) % s.P.supply_period == 0) { starSoon = true; break; }
    }
    return starSoon ? 1 : 0;
}

// 选目标距离场（防守时动态算到最危险敌车的 EMPTY BFS）
const int* role_field(const State& s, int i, int role, int tmp[CELLS]) {
    const int me = seat_of(i), foe = 1 - me;
    if (role == 0) return g_atk[foe];
    if (role == 1) {
        int sk = -1;
        for (int k = 0; k < s.n_supply; ++k)
            if (((s.star_mask >> k) & 1) && (sk < 0 || g_starBfs[k][s.tank[i].pos] < g_starBfs[sk][s.tank[i].pos])) sk = k;
        if (sk < 0)
            for (int k = 0; k < s.n_supply; ++k)
                if (sk < 0 || g_starBfs[k][s.tank[i].pos] < g_starBfs[sk][s.tank[i].pos]) sk = k;
        return sk >= 0 ? g_starBfs[sk] : g_atk[foe];
    }
    // 专守：驻到基地侧翼的守卫格；有敌车在我方基地炮线上时，优先走到能打它的位置。
    const int myBase = s.base_pos[me];
    int target = -1;
    int laneThreat = INF;
    for (int j = 3 * foe; j < 3 * foe + 3; ++j) {
        if (!s.tank[j].alive) continue;
        const int d = adist(me, s.tank[j].pos);
        // 已能点我方基地（与基地同行/列且无钢），或已压入我方半场很深
        bool canHitBase = false;
        const int ex = cell_x(s.tank[j].pos), ey = cell_y(s.tank[j].pos);
        const int bx = cell_x(myBase), by = cell_y(myBase);
        if (ex == bx || ey == by) {
            canHitBase = true;
            const int dd = (ex == bx) ? (ey < by ? UP : DOWN) : (ex < bx ? LEFT : RIGHT);
            for (int c = s.tank[j].pos + DIR_DELTA[dd]; c != myBase; c += DIR_DELTA[dd]) {
                const uint8_t g = s.grid[c];
                if (g == STEEL || g == OUTSIDE) { canHitBase = false; break; }
            }
        }
        const bool deep = me == 0 ? ey >= 10 : ey <= 4;
        if ((canHitBase || deep) && d < laneThreat) { laneThreat = d; target = j; }
    }
    if (target >= 0) {
        // 只走到敌车附近、不越过中线；用 EMPTY BFS 靠近
        const int ey = cell_y(s.tank[target].pos);
        const bool myHalf = me == 0 ? ey >= 6 : ey <= 8;
        if (myHalf) { bfs_from(s, s.tank[target].pos, tmp, false); return tmp; }
    }
    // 守卫格：与基地同行的侧翼空格（左/右 k 格），选最近且当前可站的
    const int bx = cell_x(myBase), by = cell_y(myBase);
    int guard = -1, gd = INF;
    for (int k = 2; k <= 6; ++k)
        for (int sx : {-1, 1}) {
            const int xx = bx + sx * k;
            if (xx < 0 || xx > 14) continue;
            const int c = cell_of(xx, by);
            if (s.grid[c] != EMPTY && s.grid[c] != BRICK) continue;
            bfs_from(s, c, tmp, false);
            const int dd = tmp[s.tank[i].pos];
            if (dd < gd) { gd = dd; guard = c; }
        }
    if (guard < 0) return g_atk[me];
    bfs_from(s, guard, tmp, false);
    return tmp;
}

// 朝场下降方向移动：返回命令；要求安全。快速型走两步。允许第一步/第二步踩砖（第二步砖可能本回合被打掉则走 canonical 等步）。
// 这里只走当前确为空地的格；砖由开炮处理。
bool move_along(const State& s, int i, const int* field, Cmd& out, bool requireSafe, bool allowSide) {
    const int pos = s.tank[i].pos;
    const bool fast = type_of(i) == FAST;
    struct O { int d1, d2, cell; int gain; };
    O list[40]; int n = 0;
    auto occ = [&](int c) { return s.grid[c] != EMPTY || tank_at(s, c) >= 0; };
    for (int d1 = 0; d1 < 4; ++d1) {
        const int p1 = pos + DIR_DELTA[d1];
        if (occ(p1)) continue;
        int gain1 = field[pos] - field[p1];
        list[n++] = {d1, -1, p1, gain1};
        if (fast) {
            for (int d2 = 0; d2 < 4; ++d2) {
                const int p2 = p1 + DIR_DELTA[d2];
                if (occ(p2)) continue;
                list[n++] = {d1, d2, p2, field[pos] - field[p2]};
            }
        }
    }
    // 先严格按 gain 排序；gain<=0 时若 allowSide，保留横向（gain==0）用于躲闪/绕路
    std::sort(list, list + n, [](const O& a, const O& b) { return a.gain > b.gain; });
    for (int k = 0; k < n; ++k) {
        if (!allowSide && list[k].gain <= 0) break;
        if (allowSide && list[k].gain < 0) break;
        Cmd c = list[k].d2 < 0 ? cmd_move(list[k].d1) : cmd_move2(list[k].d1, list[k].d2);
        if (!requireSafe || safe_cmd(s, i, c)) { out = c; return true; }
    }
    return false;
}

// 最佳开炮方向。优先级：敌基地 > 危险敌车 > 普通敌车 > 挡路砖。返回 -1 无。
int aim(const State& s, int i, int role, const int* field) {
    const int me = seat_of(i), foe = 1 - me;
    int best = -1; double bv = -1e18;
    for (int d = 0; d < 4; ++d) {
        double v = -1e18;
        // 基地炮线（无钢）：先看这条线上会不会先碰到坦克
        if (base_lane(s, s.tank[i].pos, d, foe)) {
            const Ray r = raycast(s, s.tank[i].pos, d);
            if (r.kind == 2 && r.seat == foe) v = 5000 - r.dist;
            else if (r.kind == 1 && seat_of(r.tank) == foe) v = 3500 - r.dist;            // 敌车堵在炮线上，清掉它
            else if (r.kind == 3) v = 3200 - r.dist;                                       // 围墙/挡路砖
        } else {
            const Ray r = raycast(s, s.tank[i].pos, d);
            if (r.kind == 1) {
                const int tv = r.tank;
                if (seat_of(tv) == foe) {
                    double pri = 2500 - r.dist * 6 + s.tank[tv].level * 80;
                    pri += (120 - std::min(120, adist(me, s.tank[tv].pos))) * 8;          // 越接近我方基地越该打
                    if (role == 2) pri += 2000;                                            // 防守车专注打敌车
                    v = pri;
                }
            } else if (r.kind == 3 && field && field[r.cell] < field[s.tank[i].pos]) {
                v = 900 - r.dist;                                                          // 清去路上的砖
            }
        }
        if (v > bv) { bv = v; best = d; }
    }
    return bv > 0 ? best : -1;
}

Cmd decide_tank(const State& s, int i) {
    if (!s.tank[i].alive) return STAY;
    const int me = seat_of(i);
    int tmp[CELLS];
    const int role = role_of(s, i);
    const int* field = role_field(s, i, role, tmp);
    const bool threatened = would_hit(s, i, STAY);

    // 1) 受威胁：优先沿目标方向安全躲闪
    if (threatened) {
        Cmd dodge = STAY;
        if (move_along(s, i, field, dodge, true, true)) return dodge;
        // 尝试开炮抵消/反杀（结算后不掉血）
        if (can_fire(s, i))
            for (int d = 0; d < 4; ++d) { Cmd fc = cmd_fire(d); if (safe_cmd(s, i, fc)) return fc; }
        // 都不行：选结算后血量最高的命令
        Cmd leg[N_CMDS]; int L = legal_commands(s, i, leg), best = STAY, bsc = -100000;
        for (int k = 0; k < L; ++k) {
            State t = s; Orders o[2]; o[me].cmd[type_of(i)] = leg[k]; step(t, o[0], o[1]);
            int sc = t.tank[i].alive ? 1000 + t.tank[i].hp : t.tank[i].hp;
            if (sc > bsc) { bsc = sc; best = leg[k]; }
        }
        return best;
    }

    // 2) 能开高价值炮就开（点基地 / 敌车）
    if (can_fire(s, i)) {
        const int fd = aim(s, i, role, field);
        if (fd >= 0) { Cmd fc = cmd_fire(fd); if (safe_cmd(s, i, fc)) return fc; }
    }

    // 3) 沿目标推进
    Cmd mv = STAY;
    if (move_along(s, i, field, mv, true, false)) return mv;
    // 推进方向被砖挡：开炮清砖
    if (can_fire(s, i)) {
        for (int d = 0; d < 4; ++d) {
            const int n = s.tank[i].pos + DIR_DELTA[d];
            if (s.grid[n] == BRICK && field[n] < field[s.tank[i].pos]) { Cmd fc = cmd_fire(d); if (safe_cmd(s, i, fc)) return fc; }
        }
    }
    // 被车/地形卡住：横向换一格（安全）
    if (move_along(s, i, field, mv, true, true)) return mv;
    return STAY;
}

}  // namespace

void init(const State&, int me) { G_ME = me; g_wall_hash = ~0ULL; }

Orders decide(const State& s, int me) {
    G_ME = me;
    ensure_dist(s);
    Orders o;
    for (int ty = 0; ty < 3; ++ty) o.cmd[ty] = decide_tank(s, tank_id(me, ty));
    return o;
}
}  // namespace m_doubao

namespace m_deepseek {
// bot.cpp —— 坦克大战 bot
//
// 结构：
//   1) 评估函数：基地血量差为主，加上坦克血量/等级、击毁、吃星、以及两个势场——
//      "我方最快那辆车还要几个动作才能打到对方基地"（进攻）和"敌方最靠近我基地的那辆车
//      还要几个动作"（防守），再加追击项（逼近威胁我基地的敌车）和暴露度。
//   2) 搜索：用真实引擎 step 前推。先做几轮 best-response 迭代得到基准计划，
//      再枚举我方每辆车的前 K 条命令组成候选，对每个候选算对手的最佳应对，
//      取"最坏情况最好"的那个（一层 minimax）。
#include "tank.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace tank;

static const int INF = 1 << 20;

// ==================== 权重 ====================
static double W_BASE = 250.0;   // 每点基地血量差
static double W_DMG = 120;    // 预期未来伤害（基地血量单位）
static double W_HP = 120.0;     // 每点坦克血量
static double W_LVL = 100.0;    // 每级
static double W_DEAD = 200.0;   // 一辆车不在场的固定惩罚
static double W_RESPAWN = 35.0; // 每多等一回合
static double W_KILL = 120.0;   // 每次击毁
static double W_STAR = 180.0;   // 每颗吃到的星
static double W_POT = 14.0;     // 每"半回合"的势能（进攻主车 / 防守）
static double W_POT2 = 5.0;     // 其余车的进攻势能
static double W_CHASE = 60;   // 追击威胁我基地的敌车
static double W_EXP = 10;     // 每辆敌人有清晰炮线指着我
static double W_STARP = 6.0;    // 靠近星星

// ==================== 全局 ====================
static int g_me = 0;
static int g_opp = 1;

// g_potTo[b][c]：一辆坦克在格子 c，要开始对基地 b 造成伤害还需要多少"半回合"
static int g_potTo[2][CELLS];
static uint64_t g_potHash = 0;
static bool g_potValid = false;

// 到最近一颗星星的走位代价
static int g_starDist[CELLS];
static uint64_t g_starHash = 0;
static uint8_t g_starMask = 0;
static bool g_starValid = false;

static bool passable(uint8_t g) { return g == EMPTY || g == BRICK; }

// 从 cell 沿直线看 base：返回中间砖墙数；有钢墙/别的挡路（非基地）则不可用。
static int lineBricksTo(const State& s, int cell, int base) {
    const int x0 = cell_x(cell), y0 = cell_y(cell);
    const int x1 = cell_x(base), y1 = cell_y(base);
    if (x0 != x1 && y0 != y1) return INF;
    if (x0 == x1 && y0 == y1) return INF;
    int step;
    if (y0 == y1) step = (x1 > x0) ? 1 : -1;
    else step = (y1 > y0) ? STRIDE : -STRIDE;
    int bricks = 0;
    for (int c = cell + step; c != base; c += step) {
        const uint8_t g = s.grid[c];
        if (g == BRICK) ++bricks;
        else if (g == STEEL) return INF;
        else if (g != EMPTY && g != WATER) return INF;
    }
    return bricks;
}

static void computePot(const State& s, int base, int* out) {
    for (int c = 0; c < CELLS; ++c) out[c] = INF;
    static int head[1024];
    static int nxt[CELLS];
    for (int i = 0; i < 1024; ++i) head[i] = -1;
    int maxc = 0;
    auto push = [&](int c, int cost) {
        if (cost < 0 || cost >= 1024) return;
        nxt[c] = head[cost];
        head[cost] = c;
        if (cost > maxc) maxc = cost;
    };
    const int xb = cell_x(base), yb = cell_y(base);
    for (int c = 0; c < CELLS; ++c) {
        const int x = cell_x(c), y = cell_y(c);
        if (x < 0 || y < 0 || x >= s.P.size || y >= s.P.size) continue;
        if (x != xb && y != yb) continue;
        if (c == base) continue;
        const uint8_t g = s.grid[c];
        if (!passable(g)) continue;
        const int lb = lineBricksTo(s, c, base);
        if (lb >= INF) continue;
        const int L = std::abs(x - xb) + std::abs(y - yb);
        // 单位是"半回合"：子弹每回合飞 2 格，第一发要 L/2 回合；每多一堵砖墙多打一发。
        int cost = (lb + 1) * L;
        if (g == BRICK) cost += 4;
        if (cost < out[c]) { out[c] = cost; push(c, cost); }
    }
    for (int d = 0; d <= maxc; ++d) {
        for (int c = head[d]; c != -1; c = nxt[c]) {
            if (out[c] != d) continue;
            const int ec = (s.grid[c] == BRICK) ? 4 : 2;
            for (int k = 0; k < 4; ++k) {
                const int n = c + DIR_DELTA[k];
                if (!passable(s.grid[n])) continue;
                if (out[c] + ec < out[n]) { out[n] = out[c] + ec; push(n, out[n]); }
            }
        }
    }
}

static void ensurePot(const State& s) {
    if (g_potValid && g_potHash == s.wall_hash) return;
    computePot(s, s.base_pos[0], g_potTo[0]);
    computePot(s, s.base_pos[1], g_potTo[1]);
    g_potHash = s.wall_hash;
    g_potValid = true;
}

static void ensureStar(const State& s) {
    if (g_starValid && g_starHash == s.wall_hash && g_starMask == s.star_mask) return;
    g_starMask = s.star_mask;
    for (int c = 0; c < CELLS; ++c) g_starDist[c] = INF;
    if (s.star_mask) {
        static int head[1024];
        static int nxt[CELLS];
        for (int i = 0; i < 1024; ++i) head[i] = -1;
        int maxc = 0;
        auto push = [&](int c, int cost) {
            if (cost < 0 || cost >= 1024) return;
            nxt[c] = head[cost];
            head[cost] = c;
            if (cost > maxc) maxc = cost;
        };
        for (int k = 0; k < s.n_supply; ++k) {
            if (!((s.star_mask >> k) & 1)) continue;
            const int c = s.supply[k];
            if (g_starDist[c] > 0) { g_starDist[c] = 0; push(c, 0); }
        }
        for (int d = 0; d <= maxc; ++d) {
            for (int c = head[d]; c != -1; c = nxt[c]) {
                if (g_starDist[c] != d) continue;
                const int ec = (s.grid[c] == BRICK) ? 4 : 2;
                for (int k = 0; k < 4; ++k) {
                    const int n = c + DIR_DELTA[k];
                    if (!passable(s.grid[n])) continue;
                    if (g_starDist[c] + ec < g_starDist[n]) { g_starDist[n] = g_starDist[c] + ec; push(n, g_starDist[n]); }
                }
            }
        }
    }
    g_starHash = s.wall_hash;
    g_starValid = true;
}

static bool clearShot(const State& s, int from, int to) {
    if (from == to) return false;
    const int x0 = cell_x(from), y0 = cell_y(from);
    const int x1 = cell_x(to), y1 = cell_y(to);
    if (x0 != x1 && y0 != y1) return false;
    int step;
    if (y0 == y1) step = (x1 > x0) ? 1 : -1;
    else step = (y1 > y0) ? STRIDE : -STRIDE;
    for (int c = from + step; c != to; c += step) {
        const uint8_t g = s.grid[c];
        if (g == BRICK || g == STEEL || g == BASE0 || g == BASE1 || g == OUTSIDE) return false;
    }
    return true;
}

// ==================== 评估 ====================
static double evalState(const State& s, int seat) {
    if (s.done) return s.winner == seat ? 1e9 : (s.winner < 0 ? 0.0 : -1e9);
    const int opp = 1 - seat;
    ensurePot(s);
    double v = 0.0;
    v += W_BASE * double(s.base_hp[seat] - s.base_hp[opp]);
    for (int i = 0; i < 6; ++i) {
        double m;
        if (s.tank[i].alive) m = W_HP * s.tank[i].hp + W_LVL * s.tank[i].level;
        else m = -(W_DEAD + W_RESPAWN * respawn_in(s, i));
        v += (seat_of(i) == seat) ? m : -m;
    }
    v += W_KILL * double(s.kills[seat] - s.kills[opp]);
    v += W_STAR * double(s.stars_eaten[seat] - s.stars_eaten[opp]);

    const int* potToEnemy = g_potTo[opp];   // 我方坦克用
    const int* potToMine = g_potTo[seat];   // 敌方坦克用

    // 预期还能对基地打出多少伤害：越早到位、射速越高越好。
    // 0 级的快速型/装甲型开炮后要装填，射速只有火力型的一半——所以火力型才是主攻手。
    const double T = double(std::max(0, s.P.max_turns - s.turn));
    double offMe = 0.0, offOpp = 0.0;
    {
        double b1 = 0.0, b2 = 0.0;
        for (int i = 0; i < 6; ++i) {
            if (seat_of(i) != seat || !s.tank[i].alive) continue;
            const double setup = std::min(potToEnemy[s.tank[i].pos], 160) / 2.0;
            const double rate = 1.0 / (1.0 + double(reload_turns(s, i)));
            const double val = std::max(0.0, T - setup) * rate;
            if (val > b1) { b2 = b1; b1 = val; }
            else if (val > b2) b2 = val;
        }
        offMe = b1 + 0.25 * b2;
    }
    {
        double b1 = 0.0, b2 = 0.0;
        for (int i = 0; i < 6; ++i) {
            if (seat_of(i) == seat || !s.tank[i].alive) continue;
            const double setup = std::min(potToMine[s.tank[i].pos], 160) / 2.0;
            const double rate = 1.0 / (1.0 + double(reload_turns(s, i)));
            const double val = std::max(0.0, T - setup) * rate;
            if (val > b1) { b2 = b1; b1 = val; }
            else if (val > b2) b2 = val;
        }
        offOpp = b1 + 0.25 * b2;
    }
    v += W_DMG * (offMe - offOpp);

    // 追击：逼近那些威胁我基地的敌车
    for (int j = 0; j < 6; ++j) {
        if (seat_of(j) == seat || !s.tank[j].alive) continue;
        const int pj = potToMine[s.tank[j].pos];
        if (pj >= 14) continue;
        int dmin = 99;
        for (int i = 0; i < 6; ++i) {
            if (seat_of(i) != seat || !s.tank[i].alive) continue;
            const int d = std::abs(cell_x(s.tank[i].pos) - cell_x(s.tank[j].pos)) +
                          std::abs(cell_y(s.tank[i].pos) - cell_y(s.tank[j].pos));
            dmin = std::min(dmin, d);
        }
        v -= W_CHASE * double(14 - pj) / 14.0 * double(std::min(dmin, 15));
    }
    // 暴露度
    for (int i = 0; i < 6; ++i) {
        if (seat_of(i) != seat || !s.tank[i].alive) continue;
        int cnt = 0;
        for (int j = 0; j < 6; ++j) {
            if (seat_of(j) == seat || !s.tank[j].alive) continue;
            if (clearShot(s, s.tank[j].pos, s.tank[i].pos)) ++cnt;
        }
        v -= W_EXP * double(cnt);
    }
    // 星星
    if (s.star_mask) {
        ensureStar(s);
        for (int i = 0; i < 6; ++i) {
            if (!s.tank[i].alive) continue;
            const int d = std::min(g_starDist[s.tank[i].pos], 40);
            if (seat_of(i) == seat) v -= W_STARP * double(d);
            else v += W_STARP * double(d);
        }
    }
    return v;
}

// ==================== 搜索 ====================
static double planEval(const State& root, int seat, const Orders& mine, const Orders& theirs) {
    State t = root;
    step_as(t, seat, mine, theirs);
    return evalState(t, seat);
}

static Orders bestResponse(const State& root, int seat, const Orders& other, int rounds, Orders cur = Orders{}) {
    for (int r = 0; r < rounds; ++r) {
        bool changed = false;
        for (int ty = 0; ty < 3; ++ty) {
            const int i = tank_id(seat, ty);
            if (!root.tank[i].alive) { cur.cmd[ty] = STAY; continue; }
            Cmd list[N_CMDS];
            const int n = legal_commands(root, i, list);
            const Cmd keep = cur.cmd[ty];
            double bestv = -1e18;
            Cmd bestc = keep;
            for (int k = 0; k < n; ++k) {
                cur.cmd[ty] = list[k];
                const double v = planEval(root, seat, cur, other);
                if (v > bestv) { bestv = v; bestc = list[k]; }
            }
            cur.cmd[ty] = bestc;
            if (bestc != keep) changed = true;
        }
        if (!changed) break;
    }
    return cur;
}

// 每辆车按"其它车不动"的评估排序，取前 K 条
static void topCommands(const State& root, int seat, const Orders& other, Cmd out[3][8], int K, int cnt[3]) {
    for (int ty = 0; ty < 3; ++ty) {
        const int i = tank_id(seat, ty);
        cnt[ty] = 1;
        if (!root.tank[i].alive) { out[ty][0] = STAY; continue; }
        Cmd list[N_CMDS];
        const int n = legal_commands(root, i, list);
        double sc[N_CMDS];
        Orders probe;
        for (int k = 0; k < n; ++k) {
            probe.cmd[ty] = list[k];
            sc[k] = planEval(root, seat, probe, other);
        }
        int idx[N_CMDS];
        for (int k = 0; k < n; ++k) idx[k] = k;
        const int kk = std::min(n, K);
        for (int a = 0; a < kk; ++a) {
            int best = a;
            for (int b = a + 1; b < n; ++b)
                if (sc[idx[b]] > sc[idx[best]]) best = b;
            std::swap(idx[a], idx[best]);
            out[ty][a] = list[idx[a]];
        }
        cnt[ty] = kk;
    }
}

// 主攻手策略：对着对方基地推进/开炮。搜索有时候会让所有车都"等"，
// 所以给指定的一辆车留一条明确的进攻指令作为兜底。
static int dirToBase(const State& s, int pos, int tgt) {
    const int x0 = cell_x(pos), y0 = cell_y(pos), x1 = cell_x(tgt), y1 = cell_y(tgt);
    if (x0 == x1 && y0 != y1) return (y1 > y0) ? DOWN : UP;
    if (y0 == y1 && x0 != x1) return (x1 > x0) ? RIGHT : LEFT;
    return -1;
}

static Cmd attackerCmd(const State& s, int me, int i) {
    if (!s.tank[i].alive) return STAY;
    const int tgt = s.base_pos[1 - me];
    const int pos = s.tank[i].pos;
    const int d = dirToBase(s, pos, tgt);
    if (d >= 0) {
        const int lb = lineBricksTo(s, pos, tgt);
        if (lb < INF && can_fire(s, i)) return cmd_fire(d);   // 打砖或直接打基地
    }
    // 朝"能打到基地"代价最小的邻格走；那一格是砖就先打掉
    int bestd = -1, bestv = g_potTo[1 - me][pos];
    for (int k = 0; k < 4; ++k) {
        const int n = pos + DIR_DELTA[k];
        const uint8_t g = s.grid[n];
        if (g != EMPTY && g != BRICK) continue;
        if (tank_at(s, n) >= 0) continue;
        if (g_potTo[1 - me][n] < bestv) { bestv = g_potTo[1 - me][n]; bestd = k; }
    }
    if (bestd < 0) return STAY;
    if (s.grid[pos + DIR_DELTA[bestd]] == BRICK) {
        if (can_fire(s, i)) return cmd_fire(bestd);
        return STAY;
    }
    return cmd_move(bestd);
}

void init(const State& s, int me) {
    g_me = me;
    g_opp = 1 - me;
    g_potValid = false;
    g_starValid = false;
    (void)s;
}

Orders decide(const State& s, int me) {
    g_me = me;
    g_opp = 1 - me;
    g_potValid = false;
    g_starValid = false;
    ensurePot(s);

    const Orders stay;
    // 1) 基准：几轮 best-response 迭代
    Orders opp = bestResponse(s, g_opp, stay, 2);
    Orders mine = bestResponse(s, me, opp, 3);
    for (int it = 0; it < 3; ++it) {
        Orders no = bestResponse(s, g_opp, mine, 2, opp);
        if (no == opp) break;
        opp = no;
        mine = bestResponse(s, me, opp, 3, mine);
    }

    // 2) 一层 minimax：枚举我方候选组合，每个都算对手的最佳应对
    const int K = 5;
    Cmd cand[3][8];
    int cnt[3];
    topCommands(s, me, opp, cand, K, cnt);
    const int n0 = cnt[0], n1 = cnt[1], n2 = cnt[2];

    double bestv = -1e18;
    Orders best = mine;
    int evals = 0;
    bool stop = false;
    for (int a = 0; a < n0 && !stop; ++a)
        for (int b = 0; b < n1 && !stop; ++b)
            for (int c = 0; c < n2; ++c) {
                Orders M;
                M.cmd[0] = cand[0][a];
                M.cmd[1] = cand[1][b];
                M.cmd[2] = cand[2][c];
                Orders R = bestResponse(s, g_opp, M, 1, opp);
                const double v = planEval(s, me, M, R);
                ++evals;
                if (v > bestv) { bestv = v; best = M; }
                if ((evals & 7) == 0 && tank::budget_left() < 6.0) { stop = true; break; }
            }

    // 3) 兜底：如果搜索让主攻手原地不动，就让它按进攻策略走
    int atk = -1;
    double atkScore = -1e18;
    for (int ty = 0; ty < 3; ++ty) {
        const int i = tank_id(me, ty);
        if (!s.tank[i].alive) continue;
        const double rate = 1.0 / (1.0 + double(reload_turns(s, i)));
        const double score = rate * double(200 - std::min(g_potTo[1 - me][s.tank[i].pos], 200));
        if (score > atkScore) { atkScore = score; atk = i; }
    }
    if (atk >= 0) {
        const int ty = type_of(atk);
        if (best.cmd[ty] == STAY) {
            const Cmd pol = attackerCmd(s, me, atk);
            if (pol != STAY) {
                Orders probe = best;
                probe.cmd[ty] = pol;
                const Orders R = bestResponse(s, g_opp, probe, 1, opp);
                if (planEval(s, me, probe, R) > planEval(s, me, best, R)) best = probe;
            }
        }
    }
    return best;
}
}  // namespace m_deepseek

}  // namespace v2_opp_models

#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace v2 {

struct PredInput {
    bool active = false;
    tank::Orders pred{};
    int strength_pm = 0;  // 0..1000（posterior * rolling_accuracy）
    int model_id = -1;
    bool deterministic = false;  // 该预测模型是否为固定步数/确定性策略
};

#ifndef V2_SP_MODE_DEFAULT
#define V2_SP_MODE_DEFAULT 3
#endif

struct OppPredictState {
    static constexpr int N_MODELS = 8;
    static constexpr int HIT_WIN = 8;

    int me = 0;
    int sp_mode = V2_SP_MODE_DEFAULT;  // 0=关闭, 1=仅运行并丢弃, 2=强制 sparring, 3=在线
    bool initialized = false;
    bool has_prev = false;
    tank::State prev_state{};
    tank::Orders prev_mine{};

    double logp[N_MODELS] = {};
    double logp_unk = 0.0;
    double post[N_MODELS] = {};
    double post_unk = 1.0;

    bool has_pred[N_MODELS] = {};
    tank::Orders last_pred[N_MODELS] = {};
    int hit_buf[N_MODELS][HIT_WIN] = {};
    int hit_cnt[N_MODELS] = {};
    int hit_sum[N_MODELS] = {};
    int hit_pos[N_MODELS] = {};

    // 独立的 Sparring 在线探测通道（不扰动前 8 个模型的后验归一化）
    bool sp_disabled = false;
    bool sp_locked = false;
    bool sp_has_pred = false;
    tank::Orders sp_last_pred{};
    int sp_consec_hits = 0;
    int sp_strong_hits = 0;
    int sp_reprobe_left = 0;
    int sp_hist[4] = {};
    int sp_hist_cnt = 0;
    int sp_hist_pos = 0;
    int last_other_hits = 0;

    static void init_model(int k, const tank::State& s0, int opp_seat) {
        switch (k) {
            case 0: v2_opp_models::m_astra::init(s0, opp_seat); break;
            case 1: v2_opp_models::m_soluf::init(s0, opp_seat); break;
            case 2: v2_opp_models::m_gemini::init(s0, opp_seat); break;
            case 3: v2_opp_models::m_sol::init(s0, opp_seat); break;
            case 4: v2_opp_models::m_opus::init(s0, opp_seat); break;
            case 5: v2_opp_models::m_baseline::init(s0, opp_seat); break;
            case 6: v2_opp_models::m_doubao::init(s0, opp_seat); break;
            case 7: v2_opp_models::m_deepseek::init(s0, opp_seat); break;
            default: break;
        }
    }

    tank::Orders run_model(int k, const tank::State& s, int opp_seat, bool& out_complete) const {
        out_complete = true;
        switch (k) {
            case 0: return v2_opp_models::m_astra::decide(s, opp_seat);
            case 1: {
                const uint64_t rng_before = v2_opp_models::m_soluf::bot::rng;
                v2_opp_models::m_soluf::g_start_used = tank::budget_used();
                v2_opp_models::m_soluf::g_virt_budget = (s.turn == 0) ? 2000.0 : 50.0;
                v2_opp_models::m_soluf::g_cap_ms = (s.turn == 0) ? 150.0 : ((post[1] >= 0.60) ? 35.0 : 28.0);
                v2_opp_models::m_soluf::g_aborted = false;
                const tank::Orders o = v2_opp_models::m_soluf::decide(s, opp_seat);
                if (v2_opp_models::m_soluf::g_aborted) {
                    // 提前中止若跳过了 rand01()，补齐 1 步防止与官方 SolUF 策略的 RNG 永久失步；并标为不完整不采用/不罚后验
                    if (v2_opp_models::m_soluf::bot::rng == rng_before)
                        (void)v2_opp_models::m_soluf::bot::random64();
                    out_complete = false;
                }
                return o;
            }
            case 2:
                v2_opp_models::m_gemini::g_start_used = tank::budget_used();
                v2_opp_models::m_gemini::g_cap_ms = (s.turn == 0) ? 100.0 : ((post[2] >= 0.60) ? 30.0 : 22.0);
                return v2_opp_models::m_gemini::decide(s, opp_seat);
            case 3: return v2_opp_models::m_sol::decide(s, opp_seat);
            case 4: return v2_opp_models::m_opus::decide(s, opp_seat);
            case 5: return v2_opp_models::m_baseline::decide(s, opp_seat);
            case 6: return v2_opp_models::m_doubao::decide(s, opp_seat);
            case 7: return v2_opp_models::m_deepseek::decide(s, opp_seat);
            default: return tank::Orders{};
        }
    }

    // 某模型本回合未实际调用 decide 时，同步其轻量每回合状态（避免 SolUF RNG / Astra hist / Sol visits 失步）
    static void sync_skipped_model(int k, const tank::State& s) {
        switch (k) {
            case 0:
                for (int i = 0; i < 6; ++i)
                    if (s.tank[i].alive) ++v2_opp_models::m_astra::ai::hist[i][s.tank[i].pos];
                break;
            case 1:
                (void)v2_opp_models::m_soluf::bot::random64();
                for (int i = 0; i < 6; ++i)
                    v2_opp_models::m_soluf::bot::previous[i] = s.tank[i].alive ? s.tank[i].pos : -1;
                break;
            case 2:
                if (s.turn != v2_opp_models::m_gemini::hist_turn) {
                    for (int i = 0; i < 6; ++i) {
                        for (int h = 5; h > 0; --h)
                            v2_opp_models::m_gemini::last_pos_hist[i][h] =
                                v2_opp_models::m_gemini::last_pos_hist[i][h - 1];
                        v2_opp_models::m_gemini::last_pos_hist[i][0] = s.tank[i].alive ? s.tank[i].pos : -1;
                    }
                    v2_opp_models::m_gemini::hist_turn = s.turn;
                }
                break;
            case 3:
                for (int i = 0; i < 6; ++i)
                    if (s.tank[i].alive) ++v2_opp_models::m_sol::visits[i][s.tank[i].pos];
                break;
            default:
                break;
        }
    }

    // 模型 CPU 开销档位（低到高）：
    // Doubao(0.02ms) < Baseline(0.06ms) < Opus(0.5ms) < DeepSeek(2.5ms) < Sol(3.5ms) < SolUF(12ms) < Astra(7ms) < Gemini(20ms)
    // 注：将 SolUF 放在 Astra 前一位并在 Turn 1 允许跑 6 个（前 5 个合计仅 ~6.6ms），防止 SolUF 被 Opus/Sol 偶然同走法遮蔽。
    static int model_cost_rank(int k) {
        static constexpr int rank[N_MODELS] = {6, 5, 7, 4, 2, 1, 0, 3};
        return rank[k];
    }

    void normalize() {
        double mx = logp_unk;
        for (int k = 0; k < N_MODELS; ++k)
            if (logp[k] > mx) mx = logp[k];
        double sum = std::exp(logp_unk - mx);
        for (int k = 0; k < N_MODELS; ++k) sum += std::exp(logp[k] - mx);
        post_unk = std::exp(logp_unk - mx) / sum;
        for (int k = 0; k < N_MODELS; ++k) post[k] = std::exp(logp[k] - mx) / sum;
    }

    static bool is_valid_game_state(const tank::State& s) {
        return s.base_pos[0] > 0 && s.base_pos[0] < tank::CELLS &&
               s.base_pos[1] > 0 && s.base_pos[1] < tank::CELLS &&
               s.grid[0] == tank::OUTSIDE;
    }

    void reset(const tank::State& s0, int my_seat) {
        me = my_seat;
        has_prev = false;
        if (!is_valid_game_state(s0)) {
            initialized = false;
            return;
        }
        initialized = true;
        const int opp = 1 - my_seat;
        // 初始先验：Unknown 0.20，8 个已知原型各 0.10（以 Unknown=0 为对数锚点）
        logp_unk = 0.0;
        const double init_ll = std::log(0.10 / 0.20);
        for (int k = 0; k < N_MODELS; ++k) {
            logp[k] = init_ll;
            has_pred[k] = false;
            last_pred[k] = tank::Orders{};
            hit_cnt[k] = 0;
            hit_sum[k] = 0;
            hit_pos[k] = 0;
            for (int i = 0; i < HIT_WIN; ++i) hit_buf[k][i] = 0;
            init_model(k, s0, opp);
        }
        sp_disabled = (sp_mode == 0);
        sp_locked = false;
        sp_has_pred = false;
        sp_last_pred = tank::Orders{};
        sp_consec_hits = 0;
        sp_strong_hits = 0;
        sp_reprobe_left = 0;
        sp_hist_cnt = 0;
        sp_hist_pos = 0;
        for (int i = 0; i < 4; ++i) sp_hist[i] = 0;
        last_other_hits = 0;
        if (sp_mode != 0) {
            v2_opp_models::m_sparring::init(s0, opp);
        }
        normalize();
    }

    // 在 prev_state 上构造去重后的对手替代集合，计算产生同一观测 s 的比例 q = n_match / n_alt。
    bool sp_is_strong_evidence(const tank::State& observed) const {
        if (last_other_hits > 0) return false;
        const int opp = 1 - me;
        tank::Orders alts[16];
        int n_alt = 0;
        auto add_alt = [&](const tank::Orders& o) {
            if (o == sp_last_pred || n_alt >= 16) return;
            for (int i = 0; i < n_alt; ++i)
                if (alts[i] == o) return;
            alts[n_alt++] = o;
        };
        for (int k = 0; k < N_MODELS; ++k)
            if (has_pred[k]) add_alt(last_pred[k]);
        add_alt(tank::Orders{});
        for (int t = 0; t < 3 && n_alt < 12; ++t) {
            const int tid = opp * 3 + t;
            if (!prev_state.tank[tid].alive) continue;
            tank::Cmd cmds[tank::N_CMDS];
            const int nc = tank::legal_commands(prev_state, tid, cmds);
            int added = 0;
            const int stride = std::max(1, nc / 4);
            for (int idx = 0; idx < nc && added < 3 && n_alt < 12; idx += stride) {
                if (cmds[idx] == sp_last_pred.cmd[t]) continue;
                tank::Orders o = sp_last_pred;
                o.cmd[t] = cmds[idx];
                const int before = n_alt;
                add_alt(o);
                if (n_alt > before) ++added;
            }
        }
        if (n_alt < 4) return false;
        int n_match = 0;
        for (int i = 0; i < n_alt; ++i) {
            tank::State sim = prev_state;
            tank::step_as(sim, me, prev_mine, alts[i]);
            if (sim == observed) ++n_match;
        }
        return 4 * n_match <= n_alt;  // q <= 0.25
    }

    int sp_recent_misses() const {
        int misses = 0;
        for (int i = 0; i < sp_hist_cnt; ++i)
            if (sp_hist[i] == 0) ++misses;
        return misses;
    }

    void update_observation(const tank::State& s) {
        if (!has_prev || s.done) return;
        // 仅相邻回合校验
        if (s.turn != prev_state.turn + 1) {
            for (int k = 0; k < N_MODELS; ++k) has_pred[k] = false;
            sp_has_pred = false;
            sp_locked = false;
            sp_disabled = true;
            return;
        }
        bool any_checked = false;
        last_other_hits = 0;
        // 以 Unknown 为固定锚点（0.0），仅对本回合实际校验过的模型加对数似然比：
        //   命中：+log(0.90 / 0.18) = +1.6094；未命中：+log(0.05 / 0.18) = -1.2809。
        // 这样正在连续命中的主导模型绝不会被未运行的模型“反向衰减超过”，同时未命中会迅速回落。
        static constexpr double LLR_HIT = 1.6094379124341003;   // log(0.90 / 0.18)
        static constexpr double LLR_MISS = -1.2809338454620642; // log(0.05 / 0.18)

        for (int k = 0; k < N_MODELS; ++k) {
            if (!has_pred[k]) continue;
            any_checked = true;
            tank::State sim = prev_state;
            tank::step_as(sim, me, prev_mine, last_pred[k]);
            const int hit = (sim == s) ? 1 : 0;
            if (hit) ++last_other_hits;
            if (hit_cnt[k] < HIT_WIN) {
                ++hit_cnt[k];
            } else {
                hit_sum[k] -= hit_buf[k][hit_pos[k]];
            }
            hit_buf[k][hit_pos[k]] = hit;
            hit_sum[k] += hit;
            hit_pos[k] = (hit_pos[k] + 1) % HIT_WIN;
            logp[k] = std::clamp(logp[k] + (hit ? LLR_HIT : LLR_MISS), -8.0, 10.0);
        }
        if (any_checked) {
            logp_unk = 0.0;
            normalize();
        }

        // Sparring 通道独立校验
        if (sp_mode == 3 && !sp_disabled && sp_has_pred) {
            tank::State sim = prev_state;
            tank::step_as(sim, me, prev_mine, sp_last_pred);
            const int hit = (sim == s) ? 1 : 0;
            if (sp_hist_cnt < 4) ++sp_hist_cnt;
            sp_hist[sp_hist_pos] = hit;
            sp_hist_pos = (sp_hist_pos + 1) & 3;

            if (hit) {
                ++sp_consec_hits;
                if (sp_is_strong_evidence(s)) ++sp_strong_hits;
                if (!sp_locked && sp_consec_hits >= 3 && sp_strong_hits >= 2) {
                    sp_locked = true;
                    sp_reprobe_left = 0;
                }
            } else {
                const bool was_locked = sp_locked;
                sp_locked = false;
                sp_consec_hits = 0;
                sp_strong_hits = 0;
                if (was_locked) {
                    sp_reprobe_left = 2;
                    if (sp_recent_misses() >= 2) sp_disabled = true;
                } else {
                    if (sp_reprobe_left > 0) --sp_reprobe_left;
                    if (s.turn <= 4 || sp_reprobe_left <= 0 || sp_recent_misses() >= 2) {
                        sp_disabled = true;
                    }
                }
            }
        }
    }

    // 在我方决策前调用：观测上一回合转移、按后验/预算运行必要模型、返回本回合利用信号。
    PredInput prepare(const tank::State& s, int my_seat) {
        PredInput out;
        if (!is_valid_game_state(s) || s.done) return out;
        if (!initialized || me != my_seat) reset(s, my_seat);
        update_observation(s);
        const int opp = 1 - my_seat;

        // 可选调试模式：已知 Sparring 强制注入（禁用其他 8 个模型）
        if (sp_mode == 2) {
            bool ok = false;
            const double cap = (s.turn == 0) ? 0.0 : 24.0;
            const double min_left = (s.turn == 0) ? 200.0 : 22.0;
            const tank::Orders sp_ord = v2_opp_models::m_sparring::decide_budgeted(s, opp, cap, min_left, ok);
            if (ok) {
                out.active = true;
                out.pred = sp_ord;
                out.strength_pm = 1000;
                out.model_id = N_MODELS;
                out.deterministic = true;
            }
            return out;
        }
        // 可选调试模式：仅运行 Sparring 副本但丢弃输出（检查预算扰动）
        if (sp_mode == 1) {
            bool ok = false;
            const double cap = (s.turn == 0) ? 0.0 : 22.0;
            const double min_left = (s.turn == 0) ? 200.0 : 28.0;
            (void)v2_opp_models::m_sparring::decide_budgeted(s, opp, cap, min_left, ok);
        }

        // 清空本回合预测标记
        for (int k = 0; k < N_MODELS; ++k) has_pred[k] = false;
        sp_has_pred = false;

        // Turn 0（2000ms 预算）：运行全部 8 个原型（含 Gemini，首回合总耗时 ~65ms << 1500ms）+ Sparring 副本，
        // 使 Turn 1 即可直接排除不匹配的 Gemini（节省 Turn 1 20ms）并让 Gemini 提前 1 回合锁定。
        if (s.turn == 0) {
            for (int k = 0; k < N_MODELS; ++k) {
                if (tank::budget_left() < 200.0) {
                    sync_skipped_model(k, s);
                    continue;
                }
                bool complete = true;
                last_pred[k] = run_model(k, s, opp, complete);
                has_pred[k] = complete;
            }
            if (sp_mode == 3 && !sp_disabled && tank::budget_left() >= 200.0) {
                bool ok = false;
                const tank::Orders sp_ord = v2_opp_models::m_sparring::decide_budgeted(s, opp, 0.0, 200.0, ok);
                if (ok) {
                    sp_last_pred = sp_ord;
                    sp_has_pred = true;
                }
            }
            return out;
        }

        // 已锁定 Sparring：只运行该重模型，其余 8 个仅轻量同步；
        // 锁定期单次上限 28ms / 实剩 18ms（兼顾较慢 CPU/VM 完整度与 40ms 常规回合上限，后续战术层仍有 10ms 硬守卫）。
        if (sp_mode == 3 && !sp_disabled && sp_locked) {
            for (int k = 0; k < N_MODELS; ++k) {
                if (post[k] >= 0.02) sync_skipped_model(k, s);
            }
            if (tank::budget_left() >= 30.0) {
                bool ok = false;
                const tank::Orders sp_ord = v2_opp_models::m_sparring::decide_budgeted(s, opp, 28.0, 18.0, ok);
                if (ok) {
                    sp_last_pred = sp_ord;
                    sp_has_pred = true;
                    out.active = true;
                    out.pred = sp_ord;
                    out.strength_pm = 1000;
                    out.model_id = N_MODELS;
                    out.deterministic = true;
                }
            } else {
                if (!v2_opp_models::m_sparring::advance_history(s, opp)) sp_disabled = true;
            }
            return out;
        }

        const bool sp_want_probe = (sp_mode == 3 && !sp_disabled &&
                                    ((s.turn <= 4 && sp_consec_hits >= 1) || sp_reprobe_left > 0 ||
                                     sp_consec_hits >= 1));

        // 找后验排序：并列时优先最便宜的模型，避免昂贵的 Gemini 在并列期抢占预算。
        int order[N_MODELS] = {0, 1, 2, 3, 4, 5, 6, 7};
        std::sort(order, order + N_MODELS, [&](int a, int b) {
            if (std::abs(post[a] - post[b]) > 1e-6) return post[a] > post[b];
            return model_cost_rank(a) < model_cost_rank(b);
        });
        const double top_p = post[order[0]];
        const bool tied = (top_p >= 0.06 && post_unk < 0.72 && post[order[1]] >= 0.50 * top_p);
        const int dom0 = order[0];
        const int last_slot = (hit_pos[dom0] + HIT_WIN - 1) % HIT_WIN;
        const bool dom_just_missed = (hit_cnt[dom0] >= 1 && hit_buf[dom0][last_slot] == 0);
        const int max_run = (tied && s.turn == 1) ? 6 : ((tied && s.turn <= 5) ? 3 : (dom_just_missed ? 2 : 1));
        int ran = 0;
        bool ran_gemini = false;
        for (int idx = 0; idx < N_MODELS; ++idx) {
            const int k = order[idx];
            const bool eligible = (post_unk < 0.72 && post[k] >= 0.06 &&
                                   (post[k] >= 0.45 * top_p || (dom_just_missed && idx == 1)));
            // 与昂贵探测互斥：若 Sparring 已有相容命中（sp_want_probe）且 Gemini 尚无命中校验，优先让 Sparring 完成探测
            const bool defer_gemini = (k == 2 && sp_want_probe && hit_cnt[2] == 0);
            const bool allow_extra = (ran == 0) || (k != 2 && (k != 0 || tank::budget_left() > 36.0));
            const double min_budget = (k == 2) ? 32.0 : (ran == 0 ? 20.0 : 32.0);
            if (!defer_gemini && ran < max_run && eligible && allow_extra && tank::budget_left() > min_budget) {
                bool complete = true;
                last_pred[k] = run_model(k, s, opp, complete);
                has_pred[k] = complete;
                if (k == 2) ran_gemini = true;
                ++ran;
            } else if (post[k] >= 0.02) {
                sync_skipped_model(k, s);
            }
        }

        // 利用门控：至少 2 次精确命中校验 + 滚动命中率 >= 60% + 后验 >= 0.45
        const int dom = order[0];
        if (has_pred[dom] && hit_cnt[dom] >= 2 && hit_sum[dom] * 10 >= hit_cnt[dom] * 6) {
            double eff_post = post[dom];
            for (int idx = 1; idx < N_MODELS; ++idx) {
                const int k = order[idx];
                if (has_pred[k] && last_pred[k] == last_pred[dom] &&
                    hit_cnt[k] >= 2 && hit_sum[k] * 10 >= hit_cnt[k] * 6) {
                    eff_post += post[k];
                }
            }
            if (eff_post >= 0.45) {
                const double acc = double(hit_sum[dom]) / double(hit_cnt[dom]);
                const double str = std::clamp(eff_post * acc, 0.0, 1.0);
                out.active = true;
                out.pred = last_pred[dom];
                out.strength_pm = int(str * 1000.0 + 0.5);
                out.model_id = dom;
                out.deterministic = (dom != 1 && dom != 2);
            }
        }

        // 未锁定期间的 Sparring 探测（不抢占已有可靠模型，与 Gemini 互斥；30ms 起步、28/18ms 中止保护）
        if (sp_mode == 3 && !sp_disabled) {
            if (sp_want_probe && !ran_gemini && !(out.active && out.strength_pm >= 600) &&
                tank::budget_left() >= 30.0) {
                bool ok = false;
                const tank::Orders sp_ord = v2_opp_models::m_sparring::decide_budgeted(s, opp, 28.0, 18.0, ok);
                if (ok) {
                    sp_last_pred = sp_ord;
                    sp_has_pred = true;
                }
            } else {
                if (!v2_opp_models::m_sparring::advance_history(s, opp)) sp_disabled = true;
                if (s.turn > 4 && sp_consec_hits == 0 && sp_reprobe_left == 0) sp_disabled = true;
            }
        }
        return out;
    }

    void record_sent(const tank::State& s, const tank::Orders& mine) {
        prev_state = s;
        prev_mine = mine;
        has_prev = true;
    }
};

inline OppPredictState& opp_predict_state() {
    static OppPredictState st;
    return st;
}

}  // namespace v2
// 战术搜索引擎（本投稿原创）。
// 组成：
//   - 动态 wall_hash SPFA 寻路缓存（route）、主动防守阵位（HOLD）、机会成本星分配、
//     直线视线对峙威胁（ready/close）、同时累计遗憾候选生成与 2 层嵌套同时子博弈；
//   - 规则处理：
//     1) 基地同回合限伤 1：在飞子弹按预计到达回合去重；
//     2) 终局精确必胜边界与平局击毁/吃星权重切换，以及终局无效星剪枝；
//   - 保留已完成行保护的安全 CPU 预算守卫（10ms 余量，0 超预算）与 48 轮精确 FP 求解；
//   - 在线对手预测利用（TacticalPred）：预测列强制入浅/深矩阵 + 双起点 Best-Response 及单车变体注入 +
//     锁定预测时聚焦 14×4 2-ply 反制深搜 + 校准刻度的 Delta_exploit 门控贝叶斯混合；
//   - 基地同轴炮线友军挡线处理：被队友挡住射线的坦克不给 close 攻城加分并轻罚拥堵，促使后车主动绕翼；
//     根层风险权重默认 0.15；
//   - 确定性模型的锁定权重：strength_pm ≥ 950 时将预测列混合权重提高到 0.98；
//   - B1 锁定联合枚举：确定性高置信度锁定时，在预算内枚举我方三车合法联合命令，
//     补充全局前 6 + 攻/防/升级存活代表（最多新增 4 行，不替换原稳健最佳行）。


#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace v2 {

#ifndef V2_T_B1_DEFAULT
#define V2_T_B1_DEFAULT 1
#endif
#ifndef V2_T_DET_PRED_W_DEFAULT
#define V2_T_DET_PRED_W_DEFAULT 980
#endif

struct TacticalPred {
    bool active = false;
    tank::Orders pred{};
    int strength_pm = 0;  // 0..1000
    bool deterministic = false;
};

struct TacticalParams {
    int rounds = 12;          // V2_T_ROUNDS：根层同时累计遗憾迭代轮数
    int width3 = 7;           // V2_T_WIDTH3：2 层嵌套子博弈的根行列上限（7×7，避开垃圾列污染 worst）
    int recur = 3;            // V2_T_RECUR：子博弈同时候选迭代轮数
    int risk_pm = 150;        // V2_T_RISK：根层最坏值风险权重（千分比，0.15）
    int weight3_pm = 650;     // V2_T_WEIGHT3：2 层嵌套值修正权重（千分比，0.65）
    int pred_w_pm = 880;      // V2_T_PRED_W：预测利用最大混合权重（千分比）
    int guard = 1;            // V2_T_GUARD：1=启用主动守家分工（FIRE 优先）；0=关
    int budget_guard_ms = 10; // V2_T_BUDGET_GUARD：保留 CPU 余量（毫秒；0=关）
    int b1_enum = V2_T_B1_DEFAULT;              // 锁定联合枚举：确定性高置信度锁定时穷举我方三车联合命令
    int det_pred_w_pm = V2_T_DET_PRED_W_DEFAULT; // 确定性锁定模型时的预测混合权重（0=沿用 pred_w_pm）
};

namespace tac_detail {

inline int env_int(const char* name, int def, int lo, int hi) {
    const char* v = std::getenv(name);
    if (v == nullptr || *v == '\0') return def;
    int x = std::atoi(v);
    if (x < lo) x = lo;
    if (x > hi) x = hi;
    return x;
}

inline int taxi(int a, int b) {
    return std::abs(tank::cell_x(a) - tank::cell_x(b)) +
           std::abs(tank::cell_y(a) - tank::cell_y(b));
}

inline int axis(int a, int b) {
    if (tank::cell_x(a) == tank::cell_x(b)) return a < b ? tank::DOWN : tank::UP;
    if (tank::cell_y(a) == tank::cell_y(b)) return a < b ? tank::RIGHT : tank::LEFT;
    return -1;
}

inline constexpr int FAR_COST = 500;
inline constexpr int WIDTH = 56;

struct Field {
    short dist[tank::CELLS];
    void make(const tank::State& s, int mode, int target, const int* posts = nullptr) {
        const bool steel = (mode & 2) != 0;
        const int stride = (mode & 1) ? 5 : 10;
        int q[1024], first = 0, last = 0;
        bool open[tank::CELLS] = {};
        std::fill_n(dist, tank::CELLS, short(FAR_COST));
        auto enter = [&](int c, int value) {
            if (c < 0 || c >= tank::CELLS) return;
            if (value >= dist[c] || s.grid[c] > (steel ? tank::STEEL : tank::BRICK)) return;
            dist[c] = short(value);
            if (!open[c]) {
                open[c] = true;
                q[last++ & 1023] = c;
            }
        };
        if (posts != nullptr) {
            for (int c = 0; c < tank::CELLS; ++c)
                if (posts[c] < FAR_COST) enter(c, posts[c]);
        } else if (target >= 2) {
            if (target - 2 < s.n_supply) enter(s.supply[target - 2], 0);
        } else {
            for (int delta : tank::DIR_DELTA) {
                int walls = 0;
                for (int c = s.base_pos[target] + delta, d = 1; ; c += delta, ++d) {
                    const int g = s.grid[c];
                    if (g >= tank::BASE0 || (g == tank::STEEL && !steel)) break;
                    if (g == tank::WATER) continue;
                    enter(c, walls + std::max(0, d - 2) * (stride + 1) + (d == 2 ? 1 : 0));
                    if (g != tank::EMPTY) walls += 10;
                }
            }
        }
        while (first < last) {
            const int c = q[first++ & 1023];
            open[c] = false;
            const int v = dist[c] + stride + (s.grid[c] == tank::EMPTY ? 0 : 10);
            for (int delta : tank::DIR_DELTA) enter(c + delta, v);
        }
    }
    float operator[](int c) const { return 0.1f * dist[c]; }
};

inline int mode_of(int i, int level, bool level2_steel) {
    return (tank::type_of(i) == tank::FAST ? 1 : 0) + 2 * (level >= 2 && level2_steel ? 1 : 0);
}

enum Goal : int { PUSH = 0, HOLD = 1, GET = 2 };

struct Task {
    Goal goal = PUSH;
    int supply = -1;
    int level = 0;
    int initial = 0;
    float base = 0.0f;
    Field defence{};
};

struct MapEntry {
    uint64_t key = 0;
    int generation = 0;
    Field field{};
};

struct EngineState {
    MapEntry maps[2048];
    int epoch = 1;
    Task plan[6];
    int last_choice[6] = {-1, -1, -1, -1, -1, -1};

    void reset() {
        std::fill_n(last_choice, 6, -1);
        ++epoch;
    }

    const Field& route(const tank::State& s, int mode, int target) {
        const uint64_t key = s.wall_hash ^ tank::wall_key(600 + 8 * mode + target);
        MapEntry& e = maps[(key >> 32) & 2047];
        if (e.key != key || e.generation != epoch) {
            e.field.make(s, mode, target);
            e.generation = epoch;
            e.key = key;
        }
        return e.field;
    }
};

inline int pick_time(const tank::State& s, int k) {
    if ((s.star_mask >> k) & 1) return 1;
    int turn = s.P.supply_first;
    while (turn <= s.turn) turn += s.P.supply_period;
    return turn + 1 - s.turn;
}

inline int origin(const tank::State& s, int i) {
    return s.tank[i].alive ? s.tank[i].pos : s.spawn[i];
}

inline float seat_sign(int i) { return i < 3 ? 1.0f : -1.0f; }

inline void defensive_posts(EngineState& es, const tank::State& s, int side, int* posts) {
    const int home = s.base_pos[side];
    const int front = tank::DIR_DELTA[side];  // side=0(下) -> UP(-STRIDE); side=1(上) -> DOWN(+STRIDE)
    std::fill_n(posts, tank::CELLS, FAR_COST);
    for (int dx = -2; dx <= 2; ++dx)
        for (int d = 1; d <= 4; ++d) {
            const int cell = home + dx + d * front;
            if (cell >= 0 && cell < tank::CELLS)
                posts[cell] = 60 + 6 * std::abs(dx) + 5 * std::abs(d - 2);
        }
    for (int j = 3 * (1 - side); j < 3 * (1 - side) + 3; ++j) {
        if (!s.tank[j].alive) continue;
        const int p = s.tank[j].pos;
        const Field& a = es.route(s, mode_of(j, s.tank[j].level, s.P.level2_steel), side);
        if (a[p] > 8.0f) continue;
        for (int z = -1; z < 4; ++z) {
            const int u = (z == -1) ? p : p + tank::DIR_DELTA[z];
            if (u < 0 || u >= tank::CELLS) continue;
            if (s.grid[u] != tank::EMPTY || a[u] > a[p] + 0.2f) continue;
            const int priority = int(a[u] * 9.0f) + (z < 0 ? 0 : 6) - (tank::can_fire(s, j) ? 4 : 0);
            for (int delta : tank::DIR_DELTA) {
                int cost = 0;
                for (int c = u + delta, d = 1; d <= 4; ++d, c += delta) {
                    if (s.grid[c] >= tank::BASE0 || s.grid[c] == tank::STEEL) break;
                    if (s.grid[c] == tank::WATER) continue;
                    const int v = priority + cost + 8 * std::max(0, d - 2) + taxi(c, home);
                    posts[c] = std::min(posts[c], v);
                    if (s.grid[c] == tank::BRICK) cost += 13;
                }
            }
            if (a[u] < 4.0f) posts[u] = std::min(posts[u], priority + 3);
        }
    }
}

inline void allocate(EngineState& es, const tank::State& s, int side, const TacticalParams& tp,
                     bool use_hysteresis) {
    const int start = 3 * side;
    const int n_sup = std::min(3, int(s.n_supply));
    float danger = 20.0f;
    for (int i = 3 - start; i < 6 - start; ++i) {
        danger = std::min(danger,
                          float(tank::respawn_in(s, i)) +
                              es.route(s, mode_of(i, s.tank[i].level, s.P.level2_steel), side)[origin(s, i)]);
    }
    int posts[tank::CELLS];
    defensive_posts(es, s, side, posts);
    float gain[3][5] = {};
    for (int k = 0; k < 3; ++k) {
        const int i = start + k;
        const int p = origin(s, i);
        const int lv = s.tank[i].level;
        const int mode = mode_of(i, lv, s.P.level2_steel);
        const float eta = es.route(s, mode, 1 - side)[p];
        Task& t = es.plan[i];
        t.level = lv;
        t.initial = p;
        t.base = eta;
        t.defence.make(s, mode, -1, posts);

        const float proximity = float(taxi(p, s.base_pos[side])) / (1 + (k == tank::FAST ? 1 : 0)) +
                                float(tank::respawn_in(s, i));
        const float ready = (k == tank::FIRE || lv > 0) ? 2.6f : 0.0f;
        gain[k][1] = 2.3f + ready + std::max(-2.0f, 4.5f - danger) - 0.8f * proximity -
                     std::max(0.0f, 6.0f - eta) - 0.6f * float(lv);
        if (k == tank::FIRE && tp.guard == 1) gain[k][1] += 5.0f;
        if (tp.guard == 0) gain[k][1] = -100.0f;

        for (int j = 0; j < 3; ++j) {
            if (j >= n_sup) {
                gain[k][2 + j] = -100.0f;
                continue;
            }
            const int wait = pick_time(s, j);
            const bool star_now = ((s.star_mask >> j) & 1) != 0;
            const float d = es.route(s, mode, j + 2)[p] + float(tank::respawn_in(s, i));
            const float next = es.route(s, mode_of(i, lv + 1, s.P.level2_steel), 1 - side)[s.supply[j]];
            const float delay = std::max(d, float(wait)) + next - eta;
            float value = (k == tank::FAST ? 8.0f : (k == tank::FIRE ? 3.6f : 6.4f));
            if (lv > 0) value *= 0.48f;
            if (k == tank::FAST && lv == 0 && s.turn < 11) value += 5.0f;
            if (k == tank::ARMOR && s.turn < 11) value += 2.3f;
            if (d < 1.1f && wait <= 2) value += 2.3f;
            value = value - 0.68f * delay - 0.26f * d - std::max(0.0f, d - float(wait) - 3.0f) * 0.36f;
            // 终局星剪枝：若该补给点目前无星且下批刷新已超回合上限，放弃
            if (lv >= s.P.max_level || (!star_now && s.turn + wait >= s.P.max_turns) ||
                float(wait) + next > float(s.base_hp[side]) + 7.0f || eta < 2.0f) {
                value = -100.0f;
            }
            gain[k][2 + j] = value;
        }
        if (use_hysteresis && es.last_choice[i] >= 0 && es.last_choice[i] < 5)
            gain[k][es.last_choice[i]] += 0.55f;
    }
    float best = -1e6f;
    int job[3] = {};
    for (int a = 0; a < 5; ++a)
        for (int b = 0; b < 5; ++b)
            for (int c = 0; c < 5; ++c) {
                if ((a && (a == b || a == c)) || (b && b == c)) continue;
                const float u = gain[0][a] + gain[1][b] + gain[2][c];
                if (u > best) {
                    best = u;
                    job[0] = a;
                    job[1] = b;
                    job[2] = c;
                }
            }
    for (int k = 0; k < 3; ++k) {
        const int i = start + k;
        if (use_hysteresis) es.last_choice[i] = job[k];
        es.plan[i].goal = (job[k] > 1) ? GET : (job[k] ? HOLD : PUSH);
        es.plan[i].supply = job[k] - 2;
    }
}

inline float evaluate_tac(EngineState& es, const tank::State& s) {
    if (s.done) return s.winner < 0 ? 0.0f : (s.winner == 0 ? 100.0f : -100.0f);
    const int rem = std::max(0, s.P.max_turns - s.turn);
    const bool tied_hp = (s.base_hp[0] == s.base_hp[1]);
    const float kill_w = (rem <= 20 && tied_hp) ? 0.25f : 0.035f;
    float score = float(s.base_hp[0] - s.base_hp[1]) + kill_w * float(s.kills[0] - s.kills[1]);
    if (rem <= 20 && tied_hp && s.kills[0] == s.kills[1])
        score += 0.02f * float(s.stars_eaten[0] - s.stars_eaten[1]);

    // 终局精确必胜/必败证书（依据基地限伤与回合上限）
    if (s.P.base_regen == 0 && s.P.base_hit_cap > 0) {
        const int max_swing = rem * s.P.base_hit_cap;
        const int diff = int(s.base_hp[0]) - int(s.base_hp[1]);
        if (diff > max_swing) score += 25.0f;
        else if (-diff > max_swing) score -= 25.0f;
    }

    bool ready[6] = {}, close[6] = {};
    for (int i = 0; i < 6; ++i) {
        const tank::Tank& t = s.tank[i];
        if (!t.alive) {
            score -= seat_sign(i) * float(tank::respawn_in(s, i)) * 0.18f;
            continue;
        }
        const Task& task = es.plan[i];
        const int side = tank::seat_of(i);
        const int mode = mode_of(i, t.level, s.P.level2_steel);
        const int p = t.pos;
        ready[i] = tank::can_fire(s, i);
        const float a = es.route(s, mode, 1 - side)[p];
        // 若己方坦克挡在自己与敌方基地的同轴炮线上，不能直接打基地，不给 close 加分并轻罚拥堵，
        // 迫使后车主动绕翼多点夹击，消除双车排队发呆僵局。
        bool ally_blocked_base = false;
        const int tgt = s.base_pos[1 - side];
        const int bdir = axis(p, tgt);
        if (a < 0.5f && bdir >= 0) {
            const int bd = tank::DIR_DELTA[bdir];
            for (int u = p + bd; u != tgt; u += bd) {
                const int occ = tank::tank_at(s, u);
                if (occ >= 0 && tank::seat_of(occ) == side) {
                    ally_blocked_base = true;
                    break;
                }
            }
        }
        close[i] = (a < 0.5f) && !ally_blocked_base;
        const float rate = (tank::type_of(i) == tank::FIRE || t.level > 0) ? 1.0f : 0.55f;
        float v = 1.15f + 0.58f * float(t.hp - 1) + (t.level > 0 ? 0.62f : 0.0f);
        if (ally_blocked_base) v -= 0.22f;
        if (task.goal == HOLD) {
            v += 0.15f * (task.defence[task.initial] - task.defence[p]);
            if (ready[i]) v += 0.12f;
        } else if (task.goal == GET && t.level == task.level && task.supply >= 0 && task.supply < s.n_supply) {
            const float d = es.route(s, mode, task.supply + 2)[p];
            v += 1.4f - 0.20f * d + (d < 0.1f ? 0.26f : 0.0f) - 0.02f * a;
        } else {
            v += 2.2f - 0.20f * std::min(18.0f, a) + rate * std::max(0.0f, 3.0f - a) * 0.25f;
            if (close[i]) v += (ready[i] ? 0.53f : 0.07f) + 0.36f * rate;
        }
        if (ready[i]) v += 0.06f;
        // 出生点踩踏惩罚：踩敌方出生点被 telefrag，踩己方出生点延误队友复活
        for (int j = 0; j < 6; ++j) {
            if (!s.tank[j].alive && s.spawn[j] == p) {
                const float ri = float(tank::respawn_in(s, j));
                if (tank::seat_of(j) != side) v -= 0.45f / ri;
                else v -= 0.24f / ri;
            }
        }
        score += v * seat_sign(i);
    }

    // 直线清线坦克对峙威胁（装填中的敌车 4 倍脆弱 + 攻城车高优先级拦截）
    for (int i = 0; i < 3; ++i) {
        if (!s.tank[i].alive) continue;
        for (int j = 3; j < 6; ++j) {
            if (!s.tank[j].alive) continue;
            const int p = s.tank[i].pos, q = s.tank[j].pos;
            const int dir = axis(p, q);
            if (dir < 0) continue;
            const int d = taxi(p, q);
            if (d > 4) continue;
            bool clear = true;
            for (int u = p + tank::DIR_DELTA[dir]; u != q; u += tank::DIR_DELTA[dir]) {
                if ((s.grid[u] != tank::EMPTY && s.grid[u] != tank::WATER) || tank::tank_at(s, u) >= 0) {
                    clear = false;
                    break;
                }
            }
            if (!clear) continue;
            const float f = (d <= 2) ? 1.0f : 0.35f;
            if (ready[i]) score += f * ((ready[j] ? 0.08f : 0.32f) + (close[j] ? 0.46f : 0.0f));
            if (ready[j]) score -= f * ((ready[i] ? 0.08f : 0.32f) + (close[i] ? 0.46f : 0.0f));
        }
    }

    // 在飞子弹估值：对同一基地、同一预计到达回合按“基地每回合最多扣 1 血”去重
    float base_best[2][12] = {};
    float base_extra[2][12] = {};
    for (int k = 0; k < s.n_bullets; ++k) {
        const auto& b = s.bullet[k];
        const int owner_seat = tank::seat_of(b.owner);
        const int delta = tank::DIR_DELTA[b.dir];
        for (int p = b.pos + delta, d = 1; d <= s.P.size + 1; p += delta, ++d) {
            const int g = s.grid[p];
            if (g == tank::WATER) continue;
            if (g != tank::EMPTY) {
                if (g == tank::BASE0 || g == tank::BASE1) {
                    const int target_side = g - tank::BASE0;
                    const float bv = (d <= 2) ? 0.78f : 0.45f;
                    if (target_side == owner_seat) {
                        // 自伤己方基地：全额重罚
                        score += (target_side == 0 ? -bv : bv);
                    } else {
                        const int arr = std::min(11, (d + 1) / 2);
                        if (bv > base_best[target_side][arr]) {
                            base_extra[target_side][arr] += base_best[target_side][arr] * 0.20f;
                            base_best[target_side][arr] = bv;
                        } else {
                            base_extra[target_side][arr] += bv * 0.20f;
                        }
                    }
                }
                break;
            }
            const int j = tank::tank_at(s, p);
            if (j < 0) continue;
            const float danger = (ready[j] ? 0.19f : 0.43f) + (close[j] ? 0.34f : 0.0f);
            score -= seat_sign(j) * danger * (d <= 2 ? 1.0f : 0.23f);
            break;
        }
    }
    for (int arr = 0; arr < 12; ++arr) {
        score += (base_best[1][arr] + base_extra[1][arr]);
        score -= (base_best[0][arr] + base_extra[0][arr]);
    }
    return score;
}

inline float trial(EngineState& es, const tank::State& s, const tank::Orders& a, const tank::Orders& b) {
    tank::State next = s;
    tank::step(next, a, b);
    return evaluate_tac(es, next);
}

struct Actions {
    tank::Cmd cmd[tank::N_CMDS];
    float gain[tank::N_CMDS] = {};
    int count = 0;
    void reset(const tank::State& s, int i) {
        count = tank::legal_commands(s, i, cmd);
        for (int k = 0; k < count; ++k) gain[k] = 0.0f;
    }
};

struct Choices {
    int n = 0;
    tank::Orders moves[WIDTH];
    float count[WIDTH] = {};
    int insert(tank::Orders m, float weight) {
        for (int i = 0; i < n; ++i) {
            if (moves[i] == m) {
                count[i] += weight;
                return i;
            }
        }
        if (n >= WIDTH) return -1;
        moves[n] = m;
        count[n] = weight;
        return n++;
    }
    int find(const tank::Orders& m) const {
        for (int i = 0; i < n; ++i)
            if (moves[i] == m) return i;
        return -1;
    }
};

struct Matrix {
    Choices c[2];
    float val[WIDTH][WIDTH];
    int best[2] = {0, 0};
    float mean[2][WIDTH], visits[2][WIDTH], worst[2][WIDTH];

    void solve(float risk) {
        float hist[2][WIDTH] = {}, loss[2][WIDTH] = {};
        float tot[2] = {};
        const int n = c[0].n, m = c[1].n;
        for (int t = 0; t < 2; ++t) {
            std::fill_n(worst[t], WIDTH, 1e6f);
            for (int j = 0; j < c[t].n; ++j) tot[t] += (hist[t][j] = c[t].count[j] + 0.08f);
        }
        for (int a = 0; a < n; ++a)
            for (int b = 0; b < m; ++b) {
                const float q = val[a][b];
                worst[0][a] = std::min(worst[0][a], q);
                worst[1][b] = std::min(worst[1][b], -q);
                loss[0][a] += hist[1][b] * q;
                loss[1][b] -= hist[0][a] * q;
            }
        for (int it = 0; it <= 48; ++it) {
            for (int t = 0; t < 2; ++t) {
                float top = -1e9f;
                int k = 0;
                for (int i = 0; i < c[t].n; ++i) {
                    float q = loss[t][i] / tot[1 - t];
                    if (it == 48) {
                        mean[t][i] = q;
                        visits[t][i] = hist[t][i];
                        q += (worst[t][i] - q) * risk;
                    }
                    if (q > top) {
                        top = q;
                        k = i;
                    }
                }
                best[t] = k;
            }
            if (it == 48) break;
            for (int i = 0; i < n; ++i) loss[0][i] += val[i][best[1]];
            for (int i = 0; i < m; ++i) loss[1][i] -= val[best[0]][i];
            hist[0][best[0]] += 1.0f;
            hist[1][best[1]] += 1.0f;
            tot[0] += 1.0f;
            tot[1] += 1.0f;
        }
    }
};

// 对手给定固定动作 opp 时的逐车 2 轮最优应对（用于在线预测利用注入 A 池）
inline tank::Orders best_response_to(EngineState& es, const tank::State& s, int me,
                                     tank::Orders own, const tank::Orders& opp) {
    const float sgn = (me == 0) ? 1.0f : -1.0f;
    for (int pass = 0; pass < 2; ++pass) {
        bool changed = false;
        for (int t = 0; t < 3; ++t) {
            tank::Cmd cmds[tank::N_CMDS];
            const int n = tank::legal_commands(s, me * 3 + t, cmds);
            float best_v = -1e9f;
            tank::Cmd best_c = own.cmd[t];
            for (int k = 0; k < n; ++k) {
                tank::Orders tr = own;
                tr.cmd[t] = cmds[k];
                const float v = (me == 0 ? trial(es, s, tr, opp) : trial(es, s, opp, tr)) * sgn;
                if (v > best_v) {
                    best_v = v;
                    best_c = cmds[k];
                }
            }
            if (best_c != own.cmd[t]) {
                own.cmd[t] = best_c;
                changed = true;
            }
        }
        if (!changed) break;
    }
    return own;
}

inline void build_candidates(EngineState& es, const tank::State& s, Matrix& mat,
                             int iterations, bool short_search = false) {
    Actions list[6];
    for (int i = 0; i < 6; ++i) list[i].reset(s, i);
    tank::Orders now[2], peak[2];
    for (int it = 0; it < iterations; ++it) {
        tank::Orders next[2] = {now[0], now[1]};
        const float base = trial(es, s, now[0], now[1]);
        for (int i = 0; i < 6; ++i) {
            const int t = tank::seat_of(i), k = tank::type_of(i);
            Actions& a = list[i];
            if (a.count <= 1) continue;
            float top = -1e9f;
            tank::Cmd& m = now[t].cmd[k];
            const tank::Cmd keep = m;
            for (int j = 0; j < a.count; ++j) {
                m = a.cmd[j];
                const float change = (m == keep ? 0.0f : trial(es, s, now[0], now[1]) - base) * seat_sign(i);
                const float f = (a.gain[j] += change);
                if (f > top) {
                    top = f;
                    next[t].cmd[k] = m;
                }
            }
            m = keep;
        }
        for (int t = 0; t < 2; ++t) {
            now[t] = next[t];
            mat.c[t].insert(now[t], it ? 1.0f : 0.30f);
            peak[t] = now[t];
        }
    }
    if (short_search) return;
    for (int i = 0; i < 6; ++i) {
        const int t = tank::seat_of(i), k = tank::type_of(i);
        const Actions& a = list[i];
        for (int j = 0; j < a.count; ++j) {
            tank::Orders x = peak[t];
            x.cmd[k] = a.cmd[j];
            mat.c[t].insert(x, 0.0f);
        }
    }
}

struct Shortlist {
    int n = 0;
    int index[WIDTH];
    float weight[WIDTH] = {};
};

inline Shortlist make_shortlist(const Matrix& m, int side, int width, int force0 = -1, int force1 = -1,
                                int pred_col = -1, float pred_blend = 0.0f) {
    Shortlist out;
    const auto& c = m.c[side];
    out.n = std::min(c.n, width);
    const int first = m.best[side];
    const float sgn = (side == 0) ? 1.0f : -1.0f;
    float top[WIDTH];
    for (int a = 0; a < c.n; ++a) {
        float v = m.mean[side][a] + 0.20f * (m.worst[side][a] - m.mean[side][a]) + 0.015f * m.visits[side][a];
        if (pred_col >= 0 && pred_col < m.c[1 - side].n && pred_blend > 0.0f) {
            const float vb = (side == 0 ? m.val[a][pred_col] : m.val[pred_col][a]) * sgn;
            v = (1.0f - pred_blend) * v + pred_blend * vb;
        }
        if (a == first) v = 1e8f;
        if (a == force1) v = 2e8f;
        if (a == force0) v = 3e8f;
        int j = std::min(a, out.n);
        while (j > 0 && v > top[j - 1]) {
            if (j < out.n) {
                top[j] = top[j - 1];
                out.index[j] = out.index[j - 1];
            }
            --j;
        }
        if (j < out.n) {
            top[j] = v;
            out.index[j] = a;
        }
    }
    for (int i = 0; i < out.n; ++i) out.weight[i] = m.c[side].count[out.index[i]];
    return out;
}

inline bool in_contact(EngineState& es, const tank::State& s) {
    for (int i = 0; i < 3; ++i)
        for (int j = 3; j < 6; ++j)
            if (s.tank[i].alive && s.tank[j].alive && taxi(s.tank[i].pos, s.tank[j].pos) <= 4) return true;
    for (int i = 0; i < 6; ++i)
        if (s.tank[i].alive &&
            es.route(s, mode_of(i, s.tank[i].level, s.P.level2_steel), 1 - tank::seat_of(i))[s.tank[i].pos] <= 3.0f)
            return true;
    return false;
}

// 2 层嵌套同时子博弈求解：返回从 seat0 视角的均衡期望值
inline float follow_subgame(EngineState& es, const tank::State& s, int recur) {
    if (s.done) return evaluate_tac(es, s);
    Matrix g{};
    build_candidates(es, s, g, recur, true);
    for (int a = 0; a < g.c[0].n; ++a)
        for (int b = 0; b < g.c[1].n; ++b)
            g.val[a][b] = trial(es, s, g.c[0].moves[a], g.c[1].moves[b]);
    g.solve(0.06f);
    float q = 0.0f, total = 0.0f;
    for (int a = 0; a < g.c[0].n; ++a)
        for (int b = 0; b < g.c[1].n; ++b) {
            const float w = g.visits[0][a] * g.visits[1][b];
            q += g.val[a][b] * w;
            total += w;
        }
    return total > 0.0f ? (q / total) : g.val[g.best[0]][g.best[1]];
}

// 在给定矩阵（已 solve）上计算 Delta_exploit 门控贝叶斯混合后的我方最优行索引
inline int pick_with_pred(const Matrix& m, int me, int pred_col, float risk,
                          const TacticalPred* pred, int pred_w_pm, int det_pred_w_pm, int& out_best_bay) {
    const int n_me = m.c[me].n;
    const int best_rob = m.best[me];
    out_best_bay = best_rob;
    if (pred == nullptr || !pred->active || pred->strength_pm <= 0 || pred_col < 0 || pred_col >= m.c[1 - me].n)
        return best_rob;

    const float sgn = (me == 0) ? 1.0f : -1.0f;
    float vr[WIDTH], vb[WIDTH];
    int best_bay = 0;
    for (int i = 0; i < n_me; ++i) {
        vr[i] = m.mean[me][i] + (m.worst[me][i] - m.mean[me][i]) * risk;
        vb[i] = (me == 0 ? m.val[i][pred_col] : m.val[pred_col][i]) * sgn;
        if (i == 0 || vb[i] > vb[best_bay]) best_bay = i;
    }
    out_best_bay = best_bay;
    const float delta = vb[best_bay] - vb[best_rob];
    const bool det_lock = (pred->deterministic && pred->strength_pm >= 950 && det_pred_w_pm > 0);
    float gate = 0.0f;
    int eff_w_pm = pred_w_pm;
    if (det_lock) {
        eff_w_pm = det_pred_w_pm;
        if (delta > 0.0f) gate = 1.0f;
    } else if (pred->strength_pm >= 900) {
        if (delta > 0.015f) gate = std::clamp((delta - 0.015f) / 0.14f, 0.55f, 1.0f);
    } else {
        if (delta > 0.03f) gate = std::clamp((delta - 0.03f) / 0.24f, 0.40f, 1.0f);
    }
    const float lam = (float(pred->strength_pm) / 1000.0f) * (float(eff_w_pm) / 1000.0f) * gate;
    int sel = best_rob;
    float best_v = -1e9f;
    for (int i = 0; i < n_me; ++i) {
        const float v = (1.0f - lam) * vr[i] + lam * vb[i];
        if (v > best_v) {
            best_v = v;
            sel = i;
        }
    }
    return sel;
}

// 锁定联合枚举：锁定高置信度预测列后，在预算内穷举我方三车合法联合命令并筛选全局前 6 + 专项代表加入候选池
inline void b1_enumerate_joint(EngineState& es, const tank::State& s, int me, const tank::Orders& b_pred,
                               int budget_guard_ms, Choices& own_pool) {
    if (budget_guard_ms > 0 && tank::budget_left() < double(budget_guard_ms + 12)) return;
    tank::Cmd cmds[3][tank::N_CMDS];
    int nc[3] = {};
    for (int t = 0; t < 3; ++t) nc[t] = tank::legal_commands(s, me * 3 + t, cmds[t]);
    // 超过 1100 组合时仅对 FAST 两步按终点轻度去重，保留所有 1 步/开火/STAY/回晃
    if (nc[0] * nc[1] * nc[2] > 1100 && s.tank[me * 3].alive) {
        const int pos = s.tank[me * 3].pos;
        tank::Cmd kept[tank::N_CMDS];
        int nk = 0, ends[tank::N_CMDS], ne = 0;
        for (int k = 0; k < nc[0]; ++k) {
            const tank::Cmd c = cmds[0][k];
            if (c < 9) {
                kept[nk++] = c;
            } else {
                const int d1 = (c - 9) >> 2, d2 = (c - 9) & 3;
                const int mid = pos + tank::DIR_DELTA[d1];
                if (s.grid[mid] != tank::EMPTY) continue;
                const int to = mid + tank::DIR_DELTA[d2];
                if (to != pos) {
                    if (s.grid[to] != tank::EMPTY) continue;
                    bool dup = false;
                    for (int q = 0; q < ne; ++q) dup |= (ends[q] == to);
                    if (dup) continue;
                    ends[ne++] = to;
                }
                kept[nk++] = c;
            }
        }
        for (int k = 0; k < nk; ++k) cmds[0][k] = kept[k];
        nc[0] = nk;
    }

    const float sgn = (me == 0) ? 1.0f : -1.0f;
    static constexpr int TOPK = 6;
    tank::Orders top_ord[TOPK];
    float top_val[TOPK];
    int n_top = 0;
    bool has_def = false, has_off = false, has_upg = false;
    tank::Orders def_ord{}, off_ord{}, upg_ord{};
    float def_val = -1e9f, off_val = -1e9f, upg_val = -1e9f;

    bool has_upgraded_ally = false;
    for (int t = 0; t < 3; ++t)
        if (s.tank[me * 3 + t].alive && s.tank[me * 3 + t].level > 0) has_upgraded_ally = true;

    for (int i0 = 0; i0 < nc[0]; ++i0) {
        if (budget_guard_ms > 0 && tank::budget_left() < double(budget_guard_ms + 8)) return;
        for (int i1 = 0; i1 < nc[1]; ++i1) {
            for (int i2 = 0; i2 < nc[2]; ++i2) {
                tank::Orders a;
                a.cmd[0] = cmds[0][i0];
                a.cmd[1] = cmds[1][i1];
                a.cmd[2] = cmds[2][i2];
                tank::State next = s;
                tank::step_as(next, me, a, b_pred);
                float v = evaluate_tac(es, next) * sgn;
                if (next.done && next.winner == me)
                    v = 1000.0f + float(next.base_hp[me] - next.base_hp[1 - me]);
                if (n_top < TOPK || v > top_val[n_top - 1]) {
                    int p = std::min(n_top, TOPK - 1);
                    if (n_top < TOPK) ++n_top;
                    while (p > 0 && v > top_val[p - 1]) {
                        top_val[p] = top_val[p - 1];
                        top_ord[p] = top_ord[p - 1];
                        --p;
                    }
                    top_val[p] = v;
                    top_ord[p] = a;
                }
                if (next.base_hp[me] == s.base_hp[me] && v > def_val) {
                    def_val = v; def_ord = a; has_def = true;
                }
                if (next.base_hp[1 - me] < s.base_hp[1 - me] && v > off_val) {
                    off_val = v; off_ord = a; has_off = true;
                }
                if (has_upgraded_ally) {
                    bool upg_ok = true;
                    for (int t = 0; t < 3; ++t) {
                        const int id = me * 3 + t;
                        if (s.tank[id].alive && s.tank[id].level > 0 &&
                            (!next.tank[id].alive || next.tank[id].hp < s.tank[id].hp)) {
                            upg_ok = false;
                            break;
                        }
                    }
                    if (upg_ok && v > upg_val) {
                        upg_val = v; upg_ord = a; has_upg = true;
                    }
                }
            }
        }
    }

    int added = 0;
    auto try_add = [&](const tank::Orders& o, float w) {
        if (added >= 4) return;
        if (own_pool.find(o) >= 0) {
            own_pool.insert(o, w);
            return;
        }
        if (own_pool.n >= WIDTH) return;
        own_pool.insert(o, w);
        ++added;
    };
    for (int k = 0; k < n_top; ++k) try_add(top_ord[k], k == 0 ? 1.8f : 0.4f);
    if (has_off) try_add(off_ord, 0.35f);
    if (has_def) try_add(def_ord, 0.35f);
    if (has_upg) try_add(upg_ord, 0.25f);
}

}  // namespace tac_detail

inline TacticalParams init_tactical_params() {
    using tac_detail::env_int;
    TacticalParams p;
    p.rounds = env_int("V2_T_ROUNDS", 12, 4, 24);
    p.width3 = env_int("V2_T_WIDTH3", 7, 0, 16);
    p.recur = env_int("V2_T_RECUR", 3, 2, 8);
    p.risk_pm = env_int("V2_T_RISK", 150, 0, 1000);
    p.weight3_pm = env_int("V2_T_WEIGHT3", 650, 0, 1000);
    p.pred_w_pm = env_int("V2_T_PRED_W", 880, 0, 1000);
    p.guard = env_int("V2_T_GUARD", 1, 0, 1);
    p.budget_guard_ms = env_int("V2_T_BUDGET_GUARD", 10, 0, 40);
    p.b1_enum = env_int("V2_T_B1", V2_T_B1_DEFAULT, 0, 1);
    p.det_pred_w_pm = env_int("V2_T_DET_PRED_W", V2_T_DET_PRED_W_DEFAULT, 0, 1000);
    return p;
}

inline tac_detail::EngineState& tactical_engine_state() {
    static tac_detail::EngineState st;
    return st;
}

inline void tactical_engine_reset() { tactical_engine_state().reset(); }

inline tank::Orders decide_tactical(const tank::State& s, int me, const TacticalParams& tp,
                                    const TacticalPred* pred = nullptr, bool stateful = true) {
    if (s.done) return tank::Orders{};
    using namespace tac_detail;
    // 无状态调用使用独立静态缓存并重置，避免 ~2MB 栈分配且保证严格确定性
    static EngineState stateless_es;
    if (!stateful) stateless_es.reset();
    EngineState& es = stateful ? tactical_engine_state() : stateless_es;
    allocate(es, s, 0, tp, stateful);
    allocate(es, s, 1, tp, stateful);

    const float risk = float(tp.risk_pm) / 1000.0f;
    const float w3 = float(tp.weight3_pm) / 1000.0f;
    const bool use_pred = (pred != nullptr && pred->active && pred->strength_pm > 0);

    Matrix game{};
    build_candidates(es, s, game, tp.rounds, false);

    // 预测利用注入：把预测列加入对手池，并把双起点 Best-Response（含单车变体）加入我方池
    int pred_col = -1;
    if (use_pred) {
        const int opp = 1 - me;
        pred_col = game.c[opp].find(pred->pred);
        if (pred_col < 0) {
            if (game.c[opp].n >= WIDTH) --game.c[opp].n;
            pred_col = game.c[opp].insert(pred->pred, 1.5f);
        } else {
            game.c[opp].count[pred_col] += 1.5f;
        }
        const tank::Orders seed_own = (game.c[me].n > 0) ? game.c[me].moves[0] : tank::Orders{};
        const tank::Orders br1 = best_response_to(es, s, me, seed_own, pred->pred);
        const tank::Orders br2 = best_response_to(es, s, me, tank::Orders{}, pred->pred);
        game.c[me].insert(br1, 1.5f);
        game.c[me].insert(br2, 0.8f);
        // 围绕 br1 补充单车前 2 名变招，确保 2-ply 才能显形的对策（如侧步埋伏/破墙）一定进池
        const float sgn = (me == 0) ? 1.0f : -1.0f;
        for (int t = 0; t < 3; ++t) {
            tank::Cmd cmds[tank::N_CMDS];
            const int n = tank::legal_commands(s, me * 3 + t, cmds);
            if (n <= 1) continue;
            float top1 = -1e9f, top2 = -1e9f;
            int idx1 = -1, idx2 = -1;
            for (int k = 0; k < n; ++k) {
                if (cmds[k] == br1.cmd[t]) continue;
                tank::Orders tr = br1;
                tr.cmd[t] = cmds[k];
                const float v = (me == 0 ? trial(es, s, tr, pred->pred) : trial(es, s, pred->pred, tr)) * sgn;
                if (v > top1) {
                    top2 = top1; idx2 = idx1;
                    top1 = v; idx1 = k;
                } else if (v > top2) {
                    top2 = v; idx2 = k;
                }
            }
            if (idx1 >= 0) { tank::Orders tr = br1; tr.cmd[t] = cmds[idx1]; game.c[me].insert(tr, 0.25f); }
            if (idx2 >= 0) { tank::Orders tr = br1; tr.cmd[t] = cmds[idx2]; game.c[me].insert(tr, 0.10f); }
        }
        // 锁定联合枚举：确定性高置信度锁定时，固定预测列穷举我方三车联合命令，补充双车同时协同反制
        if (tp.b1_enum != 0 && pred->deterministic && pred->strength_pm >= 950) {
            b1_enumerate_joint(es, s, me, pred->pred, tp.budget_guard_ms, game.c[me]);
        }
    }

    for (int a = 0; a < game.c[0].n; ++a)
        for (int b = 0; b < game.c[1].n; ++b)
            game.val[a][b] = trial(es, s, game.c[0].moves[a], game.c[1].moves[b]);
    game.solve(risk);

    int shallow_bay = game.best[me];
    const int shallow_sel = pick_with_pred(game, me, pred_col, risk, pred, tp.pred_w_pm, tp.det_pred_w_pm, shallow_bay);

    if (tp.width3 <= 0) return game.c[me].moves[shallow_sel];
    if (tp.budget_guard_ms > 0 && tank::budget_left() < double(tp.budget_guard_ms + 3))
        return game.c[me].moves[shallow_sel];

    // 2 层嵌套同时子博弈细化：
    int w_me = tp.width3;
    int w_op = tp.width3;
    int recur = tp.recur;
    float sl_blend = 0.0f;
    if (use_pred) {
        if (pred->strength_pm >= 800) {
            w_me = std::max(w_me, 14);
            w_op = std::min(w_op, 4);
            sl_blend = 0.65f;
        } else {
            w_me = std::max(w_me, 9);
            w_op = std::min(w_op, 6);
            sl_blend = 0.40f;
        }
    }
    if (tp.budget_guard_ms > 0 && tank::budget_left() < 20.0) {
        w_me = std::min(w_me, 7);
        w_op = std::min(w_op, use_pred ? 4 : 6);
        recur = std::min(recur, 3);
    }

    const int f_me0 = shallow_sel;
    const int f_me1 = use_pred ? shallow_bay : -1;
    const int f_op0 = use_pred ? pred_col : -1;
    const Shortlist sa = make_shortlist(game, 0, me == 0 ? w_me : w_op,
                                        me == 0 ? f_me0 : f_op0, me == 0 ? f_me1 : -1,
                                        me == 0 ? pred_col : -1, me == 0 ? sl_blend : 0.0f);
    const Shortlist sb = make_shortlist(game, 1, me == 1 ? w_me : w_op,
                                        me == 1 ? f_me0 : f_op0, me == 1 ? f_me1 : -1,
                                        me == 1 ? pred_col : -1, me == 1 ? sl_blend : 0.0f);

    Matrix out{};
    for (int i = 0; i < sa.n; ++i) out.c[0].insert(game.c[0].moves[sa.index[i]], sa.weight[i]);
    for (int j = 0; j < sb.n; ++j) out.c[1].insert(game.c[1].moves[sb.index[j]], sb.weight[j]);

    // 按我方行为外循环，便于在预算守卫触发时完整保留已完成行
    const int n_outer = (me == 0) ? sa.n : sb.n;
    const int n_inner = (me == 0) ? sb.n : sa.n;
    int done_outer = n_outer;
    for (int ox = 0; ox < n_outer; ++ox) {
        bool cut = false;
        for (int ix = 0; ix < n_inner; ++ix) {
            if (tp.budget_guard_ms > 0 && tank::budget_left() < double(tp.budget_guard_ms)) {
                done_outer = ox;
                cut = true;
                break;
            }
            const int i = (me == 0) ? ox : ix;
            const int j = (me == 0) ? ix : ox;
            const float e = game.val[sa.index[i]][sb.index[j]];
            tank::State next = s;
            tank::step(next, out.c[0].moves[i], out.c[1].moves[j]);
            const float f = follow_subgame(es, next, recur);
            out.val[i][j] = e + w3 * std::clamp(f - e, -4.0f, 4.0f);
        }
        if (cut) break;
    }

    if (done_outer < 2) return game.c[me].moves[shallow_sel];
    if (done_outer < n_outer) {
        out.c[me].n = done_outer;
    }
    out.solve(risk);

    int deep_pred_col = -1;
    if (use_pred) deep_pred_col = out.c[1 - me].find(pred->pred);
    int deep_bay = out.best[me];
    const int deep_sel = pick_with_pred(out, me, deep_pred_col, risk, pred, tp.pred_w_pm, tp.det_pred_w_pm, deep_bay);
    return out.c[me].moves[deep_sel];
}

}  // namespace v2

namespace v2_standalone {

struct Runtime {
    v2::TacticalParams tp;
    bool opp_exploit = true;
    v2::OppPredictState opp;

    void init(const tank::State& s, int me) {
        tp = v2::init_tactical_params();
        opp_exploit = v2::tac_detail::env_int("V2_K_OPP_EXPLOIT", 1, 0, 1) != 0;
        v2::tactical_engine_reset();
        if (opp_exploit) opp.reset(s, me);
    }

    tank::Orders decide(const tank::State& s, int me) {
        if (opp_exploit) {
            const v2::PredInput pi = opp.prepare(s, me);
            v2::TacticalPred tp_in{pi.active, pi.pred, pi.strength_pm, pi.deterministic};
            const tank::Orders mine = v2::decide_tactical(s, me, tp, pi.active ? &tp_in : nullptr, true);
            opp.record_sent(s, mine);
            return mine;
        }
        return v2::decide_tactical(s, me, tp, nullptr, true);
    }
};

inline Runtime& rt() {
    static Runtime r;
    return r;
}

}  // namespace v2_standalone

void init(const tank::State& s, int me) { v2_standalone::rt().init(s, me); }

tank::Orders decide(const tank::State& s, int me) { return v2_standalone::rt().decide(s, me); }
