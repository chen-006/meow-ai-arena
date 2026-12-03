// envlib.cpp —— 高速批量训练环境（编成 soccer_env.dll，Python 用 ctypes 调；接口见 soccer_env.py）。
// 物理全部用裁判同一份 soccer.hpp，所以环境里练出来的东西到裁判里表现一致。
// 一个环境里并行 n 局，每局 4 名球员；所有观察都是"自己向右进攻"视角（soccer::Game::observe），左右天然公平。
// 每局可以指定 B 队（2、3 号）由内置 bot 控制（陪练 bots.hpp：roles / plan16 = 第 8 集"基准" / plan32_b1.5 = "中档陪练" /
// pro_b0_n128 = "陪练"），也可以留空由 Python 控制（自我对弈）。
// 编译：python build_env.py
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "bots.hpp"
#include "nnfeat.hpp"
#include "soccer.hpp"

#define API extern "C" __declspec(dllexport)

namespace {

constexpr int RAW_DIM = 30;  // 原始视角局面：t left my opp mate_msg | bx by bvx bvy | 4×(x y vx vy cd) | idx

struct Env {
    int n = 0;
    int nthreads = 1;
    soccer::Config cfg;
    std::vector<soccer::Game> games;
    std::vector<std::string> opp;  // 每局 B 队的内置 bot 名（空 = 外部控制）
    std::vector<std::unique_ptr<sbot::Bot>> bots;  // [g*2 + k]
    std::vector<std::unique_ptr<sbot::Bot>> expert_bots;  // [g*4 + p]，本实例独占，避免多实例/多线程竞态
    std::string expert_name;
    std::vector<int> next_first;
    soccer::SplitMix64 rng{1};
};

void reset_game(Env* e, int g, unsigned long long seed, int first_kick) {
    e->games[g] = soccer::Game(e->cfg, seed, first_kick, false);
    for (int k = 0; k < 2; ++k) {
        e->bots[g * 2 + k].reset(e->opp[g].empty() ? nullptr : sbot::make_bot(e->opp[g], e->cfg));
    }
}

}  // namespace

API void* env_create(int n, unsigned long long seed, int nthreads) {
    auto* e = new Env();
    e->n = n;
    e->nthreads = nthreads < 1 ? 1 : nthreads;
    e->rng = soccer::SplitMix64(seed);
    e->games.resize(n);
    e->opp.assign(n, "");
    e->bots.resize(size_t(n) * 2);
    e->next_first.assign(n, 0);
    for (int g = 0; g < n; ++g) {
        reset_game(e, g, e->rng.next() & 0x7fffffffULL, g & 1);
        e->next_first[g] = 1 - (g & 1);
    }
    return e;
}

API void env_free(void* h) { delete static_cast<Env*>(h); }

API int env_obs_dim() { return nnf::OBS_DIM; }
API int env_raw_dim() { return RAW_DIM; }
API int env_n_move() { return nnf::N_MOVE; }
API int env_n_kick() { return nnf::N_KICK; }

// 设定第 g 局 B 队对手（空串 = 外部控制）。下一次重开这局时生效；immediate=1 时立即重开。返回 0 成功，-1 名字不认识。
API int env_set_opp(void* h, int g, const char* name, int immediate) {
    auto* e = static_cast<Env*>(h);
    std::string s = name ? name : "";
    if (!s.empty()) {
        std::unique_ptr<sbot::Bot> b(sbot::make_bot(s, e->cfg));
        if (!b) return -1;
    }
    e->opp[g] = s;
    if (immediate) {
        reset_game(e, g, e->rng.next() & 0x7fffffffULL, e->next_first[g]);
        e->next_first[g] ^= 1;
    }
    return 0;
}

API void env_reset(void* h, int g, unsigned long long seed, int first_kick) {
    auto* e = static_cast<Env*>(h);
    reset_game(e, g, seed, first_kick);
}

// 官方特征 [n,4,OBS_DIM]（float32）
API void env_obs(void* h, float* out) {
    auto* e = static_cast<Env*>(h);
#pragma omp parallel for num_threads(e->nthreads) schedule(static)
    for (int g = 0; g < e->n; ++g)
        for (int p = 0; p < 4; ++p)
            nnf::features(e->cfg, e->games[g].observe(p), out + (size_t(g) * 4 + p) * nnf::OBS_DIM);
}

// 原始局面 [n,4,RAW_DIM]（int64，每人自己视角，与裁判发给选手程序的数完全相同），想自己设计特征的用这个
API void env_raw(void* h, long long* out) {
    auto* e = static_cast<Env*>(h);
    for (int g = 0; g < e->n; ++g)
        for (int p = 0; p < 4; ++p) {
            const soccer::Obs o = e->games[g].observe(p);
            long long* r = out + (size_t(g) * 4 + p) * RAW_DIM;
            int k = 0;
            r[k++] = o.t; r[k++] = o.left; r[k++] = o.my_score; r[k++] = o.opp_score; r[k++] = o.mate_msg;
            r[k++] = o.bx; r[k++] = o.by; r[k++] = o.bvx; r[k++] = o.bvy;
            for (int i = 0; i < 4; ++i) {
                r[k++] = o.pl[i].x; r[k++] = o.pl[i].y; r[k++] = o.pl[i].vx; r[k++] = o.pl[i].vy; r[k++] = o.pl[i].cd;
            }
            r[k++] = o.idx;
        }
}

// 走一步。
//   act_idx [n,4,2] int32：官方离散动作（移动 0..8，踢球 0..48），act_raw 为空时使用
//   act_raw [n,4,5] int64：原始动作 AX AY KX KY MSG（自己视角），不为空时优先使用（自定义动作空间用）
//   内置 bot 控制的球员忽略外部动作。
//   rew  [n,4,3] float32：进球（本队 +1 / 失球 -1）、球向对方推进量（自己视角 Δx/12000，不含开球重置）、本步有效踢球（0/1）
//   done [n] int32：本步这局结束（1200 步）；结束的局自动用新种子重开，score [n,2] 写入终局比分（A 队, B 队）
API void env_step(void* h, const int* act_idx, const long long* act_raw, float* rew, int* done, int* score) {
    auto* e = static_cast<Env*>(h);
#pragma omp parallel for num_threads(e->nthreads) schedule(dynamic, 4)
    for (int g = 0; g < e->n; ++g) {
        soccer::Game& G = e->games[g];
        soccer::Action acts[4];
        for (int p = 0; p < 4; ++p) {
            const size_t i = size_t(g) * 4 + p;
            if (p >= 2 && e->bots[g * 2 + (p - 2)]) {
                const sbot::Act a = e->bots[g * 2 + (p - 2)]->act(G.observe(p));
                acts[p].ax = a.ax; acts[p].ay = a.ay; acts[p].kx = a.kx; acts[p].ky = a.ky; acts[p].msg = a.msg;
            } else if (act_raw) {
                const long long* r = act_raw + i * 5;
                acts[p].ax = r[0]; acts[p].ay = r[1]; acts[p].kx = r[2]; acts[p].ky = r[3]; acts[p].msg = r[4];
            } else {
                acts[p] = nnf::decode(act_idx[i * 2], act_idx[i * 2 + 1]);
            }
        }
        const long long bx0 = G.bx, stalls0 = G.stalls;
        long long k0[4];
        for (int p = 0; p < 4; ++p) k0[p] = G.kicks[p];
        const int scored = G.step(acts);
        // 开球 / 久无踢球重开会让球瞬移到中点，这一步的推进量不算
        const bool reset_pos = scored >= 0 || G.stalls > stalls0;
        const double dbx = reset_pos ? 0.0 : double(G.bx - bx0) / 12000.0;
        for (int p = 0; p < 4; ++p) {
            float* r = rew + (size_t(g) * 4 + p) * 3;
            const int team = p / 2;
            r[0] = scored < 0 ? 0.f : (scored == team ? 1.f : -1.f);
            r[1] = float(team == 0 ? dbx : -dbx);
            r[2] = G.kicks[p] > k0[p] ? 1.f : 0.f;
        }
        done[g] = G.over ? 1 : 0;
        if (G.over) {
            score[g * 2] = int(G.score[0]);
            score[g * 2 + 1] = int(G.score[1]);
        }
    }
    for (int g = 0; g < e->n; ++g)
        if (done[g]) {
            reset_game(e, g, e->rng.next() & 0x7fffffffULL, e->next_first[g]);
            e->next_first[g] ^= 1;
        }
}

// 当前比分 [n,2] 和步数 [n]
API void env_state(void* h, int* score, int* t) {
    auto* e = static_cast<Env*>(h);
    for (int g = 0; g < e->n; ++g) {
        score[g * 2] = int(e->games[g].score[0]);
        score[g * 2 + 1] = int(e->games[g].score[1]);
        t[g] = int(e->games[g].t);
    }
}

// 示范动作：内置 bot `name` 在当前局面下会给 4 名球员各出什么动作 [n,4,5]（自己视角原始动作），模仿学习用。
// 每局每人各用一个独立的 bot 实例（存放在本 Env 实例内，第一次调用时建立，之后复用；换 name 会重建）。
API int env_expert(void* h, const char* name, long long* out) {
    auto* e = static_cast<Env*>(h);
    std::string s = name ? name : "";
    if (s != e->expert_name || e->expert_bots.size() != size_t(e->n) * 4) {
        e->expert_bots.clear();
        for (int i = 0; i < e->n * 4; ++i) {
            e->expert_bots.emplace_back(sbot::make_bot(s, e->cfg));
            if (!e->expert_bots.back()) {
                e->expert_bots.clear();
                e->expert_name.clear();
                return -1;
            }
        }
        e->expert_name = s;
    }
#pragma omp parallel for num_threads(e->nthreads) schedule(dynamic, 4)
    for (int g = 0; g < e->n; ++g)
        for (int p = 0; p < 4; ++p) {
            const sbot::Act a = e->expert_bots[size_t(g) * 4 + p]->act(e->games[g].observe(p));
            long long* r = out + (size_t(g) * 4 + p) * 5;
            r[0] = a.ax; r[1] = a.ay; r[2] = a.kx; r[3] = a.ky; r[4] = a.msg;
        }
    return 0;
}
