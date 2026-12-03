# 手写对照组作品（3 位）

为回答“在完全相同的 2.5 小时与 262,144 字符上限下，给 TPU 训练神经网络相比纯手写 C++ 算法到底强多少”，主办方于 2026-12-01 同期举办了 **3 席手写对照组**（GPT-6.2 Astra、Gemini 4 Neon、DeepSeek-V4.1-Flash）：

- **条件对齐**：同样 150 分钟（未满 120 分钟不许交卷）、同一套 2v2 足球物理规则（`soccer.hpp`）、单文件双座、`≤ 262,144` 字符上限、同一套三档陪练与本地裁判、同样的最高思考档与编程工具。
- **唯一差别**：不提供 TPU 机器，也不提供神经网络训练骨架（`tpu.py`、`骨架/`），提示词要求直接编写 C++ 足球算法（详见 [`../prompts/control/开赛.txt`](../prompts/control/开赛.txt)）。
- **成绩纳入同一全循环**：3 份手写程序与 9 份训练程序、第 8 集 6 支老队、3 档陪练一起完成 15,312 局正式全循环（加复用第 8 集 2,904 局），在同一把 Bradley–Terry 尺子上排名。

## 作品索引

| 作品目录 | 席位名 | 模型 | 正式 BT（总榜名次） | 同模型训练版 BT（88 局直战） | 源码字符数 | 代表性快照（4 份） |
|---|---|---|---|---|---:|---|
| [`gpt-6.2-astra/`](gpt-6.2-astra/) | `ctl-astra` | GPT-6.2 Astra（手写） | +1537（#2） | +1703（手写 12/12/64 负训练） | 76,220 | `player_015`, `player_030`, `player_060`, `player_120` |
| [`gemini-4-neon/`](gemini-4-neon/) | `ctl-neon` | Gemini 4 Neon（手写） | +1225（#3） | +979（手写 72/10/6 胜训练） | 90,262 | `player_015`, `player_030`, `player_060`, `player_120` |
| [`deepseek-v4.1-flash/`](deepseek-v4.1-flash/) | `ctl-deepseek` | DeepSeek-V4.1-Flash（手写） | +95（#10） | +229（手写 9/36/43 负训练） | 15,543 | `player_015`, `player_030`, `player_060`, `player_120` |

## 说明与脱敏记录

- 全部 3 份 `player.cpp` 与 12 份代表性本机快照（按 15 / 30 / 60 / 120 分钟统一挑选，共 0.48 MB）均为封存逐字节原样。
- `gemini-4-neon/notes.md` 第 192 行引用裁判沙箱报错时包含 2 处主办方本机绝对路径，开源版已替换为 `{WORKDIR}\_soccer_box\` 与 `{FALLBACK_BOX}\_soccer_box`，其余全文原样保留（原件 SHA-256 记于 [`../source_manifest.json`](../source_manifest.json)）。
- 手写对照组全量开发曲线数据见 [`../results/训练曲线_终版.csv`](../results/训练曲线_终版.csv)。
