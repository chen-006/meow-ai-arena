# RL Boomerang MLP

从零训练的**纯神经网络强化学习**单文件 C++17 参赛程序（零树搜索，仅 `#include "dart.hpp"` 与标准库，体积 243.7 KB ≤ 256 KB 上限，权重采用逐行对称 INT8 量化 + Base85 编码）。

## 训练与蒸馏流水线

1. **高速 C++ 内存强化学习环境（`pybind11` + OpenMP）**
   - 严格调用 `dart::Game::observe(seat)` 保持 `cf.delay = 4` 延迟与草丛视野遮挡。
   - **176 维特征**：96 维基础相对状态 + 10 维敌方 4/8 步延迟外推 + 6 维敌方飞镖 8 步物理弹道预测 + 9 维九方向 2 步防坑/躲镖安全预演 + 7 维战术交战指标 + 48 维 7×7 自中心 2D 局部地形网格。
   - **MultiDiscrete `[9, 5, 24]` 动作空间**：9 方向移动 + 5 技能（带合法性掩码）+ 16 绝对方向与 8 相对目标偏角瞄准。
2. **大尺寸 Teacher PPO 训练（4×RTX 4090 DDP，1 亿步）**
   - 4.84M 参数 768 宽 3-Block Residual MLP Actor + Asymmetric Privileged Critic。
   - 三阶段课程 + 自博弈联赛，99.61M 步达到对 `GPT-6.2 Astra` 62.5%、对 `Claude Fable 5.2` 58.3%、对 `Mid / Doubao` 95.8%，掉坑自杀率降至 1.0%–2.6%。
3. **在线 DAgger 蒸馏 + 最强对手池 PPO 强化（148K Student）**
   - Student 结构：`176 → 256 → 256 → 128 → 38`（tanh，148,902 Actor 参数）。
   - 先用 99.61M Teacher 做 5M 步在线 DAgger 软标签 KL 蒸馏与 Critic 热启动，再用 8M 步 PPO 直接对抗 `Teacher + Undertow + Neon ML + Astra + Fable + Mid + Weak`。

## 离线验证（Linux 官方协议 `dart.hpp`，6 张海选图 × 4 局 = 24 局/对手）

- **Python vs C++ 前向一致性单测**：50 步真实对局最大 logits 误差 `4.768e-6`（`< 1e-4`）。
- **单步耗时**：第 0 步峰值 `3.36 ms`（上限 1000 ms），后续均值 `0.30–0.47 ms`（上限 10 ms）。
- **4 人混战（FFA）稳定性测试**：12 局 4 人压测 0 崩溃、0 非法动作。
- **1v1 对战成绩（24 局换边）**：
  - vs `Undertow`（社区 #1）：`12-0-12`（`50.0%`）
  - vs `GPT-6.2 Astra`（官方 #1）：`13-0-11`（`54.2%`）
  - vs `Neon ML`（社区 #3）：`9-1-14`（`39.6%`）
  - vs `Claude Fable 5.2`（官方 #2）：`9-0-15`（`37.5%`）
  - vs `Doubao Seed-Evolving`：`24-0-0`（`100.0%`）
  - vs `Mid` / `Weak`：`24-0-0`（`100.0%`）/ `23-0-1`（`95.8%`）
