// 例子_推理模板.cpp —— 例子_最简训练.py 用的 C++ 模板：全连接网络（隐藏层 tanh），输入环境自带的 48 维特征，
// 输出 58 个 logit（9 个移动 + 49 个踢球，各取最大）。这只是一个例子：特征、网络、动作、要不要搜索，全都可以换。
// 打包时下面两个占位符（NNFEAT、WEIGHTS）分别换成 环境/nnfeat.hpp 的内容和 pack_tensors.py 生成的权重区。
// 权重按 l0.w, l0.b, l1.w, l1.b … 的顺序存（w 的形状 [输出, 输入]，和 PyTorch 的 nn.Linear 一样）。
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

#include "soccer.hpp"

// ---------------------------------------------------------------- 环境自带特征（nnfeat.hpp 原样内联）
//@@NNFEAT@@

// ---------------------------------------------------------------- 权重
//@@WEIGHTS@@

struct Layer { const weights::Tensor* w; const weights::Tensor* b; };
static std::vector<Layer> NET;

static std::vector<float> forward(const float* in, int n_in) {
    std::vector<float> x(in, in + n_in), y;
    for (size_t l = 0; l < NET.size(); ++l) {
        const int no = NET[l].w->rows, ni = NET[l].w->cols;
        const float* W = NET[l].w->data.data();
        const float* B = NET[l].b->data.data();
        y.assign(no, 0.f);
        for (int o = 0; o < no; ++o) {
            float s = B[o];
            const float* row = W + size_t(o) * ni;
            for (int i = 0; i < ni; ++i) s += row[i] * x[i];
            y[o] = l + 1 < NET.size() ? std::tanh(s) : s;
        }
        x.swap(y);
    }
    return x;
}

int main() {
    std::ios::sync_with_stdio(false);
    std::string magic;
    long long ver;
    if (!(std::cin >> magic >> ver)) return 0;
    soccer::Config c;
    long long msg_max, idx, step_ms, first_ms;
    std::cin >> c.w >> c.h >> c.goal >> c.chamfer >> c.rp >> c.rb >> c.acc_max >> c.pf_n >> c.pf_d >> c.bf_n >> c.bf_d >>
        c.kick_max >> c.kick_reach >> c.kick_cooldown >> c.e_wall_n >> c.e_wall_d >> c.e_ball_n >> c.e_ball_d >> c.e_pp_n >>
        c.e_pp_d >> c.steps >> c.stall >> msg_max >> idx >> step_ms >> first_ms;
    c.msg_max = msg_max;

    weights::init();
    for (int l = 0;; ++l) {
        const std::string w = "l" + std::to_string(l) + ".w", b = "l" + std::to_string(l) + ".b";
        bool found = false;
        for (const auto& t : weights::ALL) found = found || w == t.name;
        if (!found) break;
        NET.push_back({weights::find(w.c_str()), weights::find(b.c_str())});
    }

    soccer::Obs o;
    o.idx = int(idx);
    float f[nnf::OBS_DIM];
    char buf[96];
    while (std::cin >> o.t >> o.left >> o.my_score >> o.opp_score >> o.mate_msg >> o.bx >> o.by >> o.bvx >> o.bvy) {
        for (auto& p : o.pl) std::cin >> p.x >> p.y >> p.vx >> p.vy >> p.cd;
        nnf::features(c, o, f);
        const std::vector<float> z = forward(f, nnf::OBS_DIM);
        int mv = 0, kk = 0;
        for (int i = 1; i < nnf::N_MOVE; ++i)
            if (z[i] > z[mv]) mv = i;
        for (int i = 1; i < nnf::N_KICK; ++i)
            if (z[nnf::N_MOVE + i] > z[nnf::N_MOVE + kk]) kk = i;
        const soccer::Action a = nnf::decode(mv, kk);
        std::snprintf(buf, sizeof buf, "%lld %lld %lld %lld 0\n", a.ax, a.ay, a.kx, a.ky);
        std::fputs(buf, stdout);
        std::fflush(stdout);
    }
    return 0;
}
