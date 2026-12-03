// nnfeat.hpp —— 环境自带的一套现成观察特征（48 维）和离散动作（58 个 logit 解码），可选用。
// 训练环境的 env.obs() / env.step() 用的就是它（编在环境库里，逐位一致）；骨架/例子_推理模板.cpp 把它原样内联进 player.cpp。
// 不想用就用 env.raw() / env.step_raw() 自己设计特征和动作；比赛不限定特征、动作或网络。
//
// 输入 OBS_DIM = 48 个 float，全部来自裁判发给该球员的局面（已经是"自己向右进攻"视角，左右两边天然公平）：
//   [0..19]  4 名球员（自己、队友、对手 0、对手 1）各 5 个：x, y, vx, vy, cd
//            x' = (x-6000)/6000，y' = (y-4000)/4000，v' = v/400，cd' = cd/5
//   [20..23] 球：x', y', vx/800, vy/800
//   [24..39] 球相对 4 名球员各 4 个：dx/6000, dy/6000, 距离/6000, 能否踢（距离≤500 且冷却为 0 → 1，否则 0）
//   [40..43] 球不碰人时 10 步后、25 步后的位置（soccer::predict_ball，含撞墙；进门就停在门里）：x', y', x', y'
//   [44..45] 我是队内 0 号 → (1,0)，1 号 → (0,1)
//   [46]     净胜球 clip(我方-对方, -5, 5)/5
//   [47]     剩余步数 / 1200
// 输出 N_OUT = 58 个 logit，分两组各自取最大（推理时 argmax，确定性）：
//   [0..8]   移动：0 = 不加速；k=1..8 → 方向 (k-1)×45°（0° = 向对方球门，90° = y 增大方向），加速度长度 40
//   [9..57]  踢球：0 = 不踢；k=1..48 → 方向 ((k-1)%24)×15°，力度 (k-1)<24 ? 800 : 400
//   踢球只在够得着且冷却为 0 时生效（裁判规则），所以"一直想踢"不会出错。消息恒为 0（不用通信）。
#pragma once
#include <cmath>
#include <vector>

#include "soccer.hpp"

namespace nnf {

constexpr int OBS_DIM = 48;
constexpr int N_MOVE = 9;
constexpr int N_KICK_DIR = 24;
constexpr int N_KICK = 1 + 2 * N_KICK_DIR;
constexpr int N_OUT = N_MOVE + N_KICK;

inline void features(const soccer::Config& cfg, const soccer::Obs& o, float* f) {
    auto X = [](long long x) { return float((x - 6000) / 6000.0); };
    auto Y = [](long long y) { return float((y - 4000) / 4000.0); };
    int k = 0;
    for (int i = 0; i < 4; ++i) {
        const auto& p = o.pl[i];
        f[k++] = X(p.x);
        f[k++] = Y(p.y);
        f[k++] = float(p.vx / 400.0);
        f[k++] = float(p.vy / 400.0);
        f[k++] = float(p.cd / 5.0);
    }
    f[k++] = X(o.bx);
    f[k++] = Y(o.by);
    f[k++] = float(o.bvx / 800.0);
    f[k++] = float(o.bvy / 800.0);
    for (int i = 0; i < 4; ++i) {
        const auto& p = o.pl[i];
        const double dx = double(o.bx - p.x), dy = double(o.by - p.y);
        const double d = std::sqrt(dx * dx + dy * dy);
        f[k++] = float(dx / 6000.0);
        f[k++] = float(dy / 6000.0);
        f[k++] = float(d / 6000.0);
        f[k++] = (d <= double(cfg.kick_reach) && p.cd == 0) ? 1.f : 0.f;
    }
    std::vector<soccer::BallPt> tr;
    soccer::predict_ball(cfg, o.bx, o.by, o.bvx, o.bvy, 25, tr);
    const int n = int(tr.size());
    const soccer::BallPt b10 = n == 0 ? soccer::BallPt{o.bx, o.by, 0, 0} : tr[std::min(n, 10) - 1];
    const soccer::BallPt b25 = n == 0 ? soccer::BallPt{o.bx, o.by, 0, 0} : tr[n - 1];
    f[k++] = X(b10.x);
    f[k++] = Y(b10.y);
    f[k++] = X(b25.x);
    f[k++] = Y(b25.y);
    f[k++] = o.idx == 0 ? 1.f : 0.f;
    f[k++] = o.idx == 1 ? 1.f : 0.f;
    long long sd = o.my_score - o.opp_score;
    if (sd > 5) sd = 5;
    if (sd < -5) sd = -5;
    f[k++] = float(sd / 5.0);
    f[k++] = float(o.left / 1200.0);
}

inline soccer::Action decode(int move, int kick) {
    soccer::Action a;
    const double PI = 3.14159265358979323846;
    if (move >= 1 && move <= 8) {
        const double ang = (move - 1) * 45.0 * PI / 180.0;
        a.ax = (long long)std::lround(40.0 * std::cos(ang));
        a.ay = (long long)std::lround(40.0 * std::sin(ang));
    }
    if (kick >= 1 && kick <= 2 * N_KICK_DIR) {
        const int d = (kick - 1) % N_KICK_DIR;
        const double pw = (kick - 1) < N_KICK_DIR ? 800.0 : 400.0;
        const double ang = d * (360.0 / N_KICK_DIR) * PI / 180.0;
        a.kx = (long long)std::lround(pw * std::cos(ang));
        a.ky = (long long)std::lround(pw * std::sin(ang));
    }
    return a;
}

}  // namespace nnf
