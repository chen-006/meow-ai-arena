# 实验变体补丁与源码清单（`analysis/experiments/patches/`）

全部变体均以相对仓库原件（`bots/`、`control/`）的精简 unified diff 或公共头文件形式收录，总大小约 280 KB，不含重复的大权重文件。使用 [`../scripts/apply_patch.py`](../scripts/apply_patch.py) 可在无外部依赖下还原任意变体源码。

## 一、反事实与消融补丁（`counterfactual/`，共 24 份）

### 1. 训练选手变体（10 份）

| 补丁文件 | 基准原件（相对 `soccer-train/`） | 实验改动说明 |
|---|---|---|
| `astra_no_movesearch.diff` | `bots/gpt-6.2-astra/player.cpp` | 关闭双人联合协防/接应移动搜索（仅保留踢球搜索） |
| `astra_pure_nn.diff` | `bots/gpt-6.2-astra/player.cpp` | 关闭全部物理搜索，仅交纯双神经网络策略 |
| `opus_no_sure.diff` | `bots/claude-opus-5.5/player.cpp` | 关闭 120 向 `sure_goal` 必进球覆盖（纯 MLP 裸奔） |
| `neon_pol_m1s.diff` | `bots/gemini-4-neon/player.cpp` | 保留 `v3_polish` 权重，关闭 Mode 2 价值前瞻搜索 |
| `qwen_nosym.diff` | `bots/qwen4-max-preview/player.cpp` | 关闭 `USE_SYM` Y 轴对称平均 |
| `qwen_norefine.diff` | `bots/qwen4-max-preview/player.cpp` | 关闭物理踢球精修搜索 |
| `qwen_72x90.diff` | `bots/qwen4-max-preview/player.cpp` | 踢球搜索网格加密为 `72×90` |
| `qwen_snap120_bp85k.diff` | `bots/qwen4-max-preview/snapshots/snap_120.cpp` | 将第 120 分钟快照的被挡惩罚参数同步为 `REFINE_BLOCKPEN=85000` |
| `kimi_f16_nosm.diff` | `bots/kimi-k3.1-pro/player.cpp` | 关闭 3 点局部圆周平滑 |
| `glm_final_no_sure.diff` | `bots/glm-5.4/player.cpp` | 关闭 `±6°` 物理踢球覆盖（纯网络裸奔） |

### 2. 手写对照组消融与历史反事实（14 份）

| 补丁文件 | 基准原件（相对 `soccer-train/`） | 实验改动说明 |
|---|---|---|
| `ctl_astra_nomsg.diff` | `control/gpt-6.2-astra/player.cpp` | 关闭 1 字节队友消息消费 |
| `ctl_astra_noonline.diff` | `control/gpt-6.2-astra/player.cpp` | 关闭在线对手模型估计 |
| `ctl_astra_no3rd.diff` | `control/gpt-6.2-astra/player.cpp` | 关闭 3 脚链式推演 |
| `ctl_astra_nocarry.diff` | `control/gpt-6.2-astra/player.cpp` | 关闭带球盘带分支 |
| `ctl_astra_nodual.diff` | `control/gpt-6.2-astra/player.cpp` | 关闭双人联合评估 |
| `ctl_astra_nojointdef.diff` | `control/gpt-6.2-astra/player.cpp` | 关闭联合防守 |
| `ctl_astra_v38.diff` | `control/gpt-6.2-astra/player.cpp` | 回退至赛中 V38 版本（对比终版 V41） |
| `ctl_neon_notelepathy.diff` | `control/gemini-4-neon/player.cpp` | 关闭双人联合规划“读心”同步 |
| `ctl_neon_no2ply.diff` | `control/gemini-4-neon/player.cpp` | 关闭 2-ply 推演 |
| `ctl_neon_nocliff.diff` | `control/gemini-4-neon/player.cpp` | 关闭门线悬崖保护 |
| `ctl_neon_novelgk.diff` | `control/gemini-4-neon/player.cpp` | 关闭速度前瞻门将站位 |
| `ctl_neon_v18.diff` | `control/gemini-4-neon/player.cpp` | 切换至赛中被弃用的 V18 版本（对比回退终版 V17） |
| `ctl_ds_exp10.diff` | `control/deepseek-v4.1-flash/player.cpp` | 切换至半道微调版 `exp10` |
| `ctl_ds_v3.diff` | `control/deepseek-v4.1-flash/player.cpp` | 回退至未做 82 轮微调的 `v3` |

## 二、移植公平性实验补丁与外壳（`transplant/`）

- `astra_configurable.diff`（相对 `bots/gpt-6.2-astra/player.cpp`）：将 Astra 的搜索核暴露为可配置参数与可插拔移动网络接口。
- `donor_opus.diff`（相对 `bots/claude-opus-5.5/player.cpp`）：导出 Opus 跑位网络的前向推理与优化接口（`bot_opus::infer` / `infer_move_opt`）。
- `donor_neon.diff`（相对 `bots/gemini-4-neon/player.cpp`）：导出 Neon 跑位网络的推理与 `SiLU` 查表优化接口（`bot_neon::infer` / `infer_move_opt`）。
- `src/B_*.cpp`（15 份）：15 个不同搜索预算/裁剪/查表组合的移植驱动外壳，由 `scripts/build_and_run_part1.py` 编译。
- `src/interleaved_bench.cpp`、`src/profile_all.cpp`：2,400 帧交错实盘耗时微基准与逐模块性能剖析源码。

## 三、外卷盲测风格对手源码（`external/`）

- `fast_game.hpp`、`features.hpp`、`internal_styles.hpp`：风格对手公共引擎与策略库，供 `scripts/build_ext_bots.py` 动态打包生成 7 个标准风格对手（`sty_A`～`sty_G`）与 4 个极端风格对手（`ext_X1`～`ext_X4`）。
- `ext_astra6_solo.cpp`：外卷主考官 3（GPT-6 Astra 个人版）单文件源码。
