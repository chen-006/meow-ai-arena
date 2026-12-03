# 训练选手作品（9 位）

本目录收录第 13 期《训练 AI 踢足球》全部 9 位训练选手的封存原样作品：最终交卷源码 `player.cpp`、选手自述 `notes.md`、`收卷记录.json`，以及精选代表性训练快照 `snapshots/`。

- **原样收录**：全部 9 份 `player.cpp`、`notes.md`、`收卷记录.json` 与 36 份快照均为封存原件逐字节拷贝（哈希见 [`../source_manifest.json`](../source_manifest.json)）。
- **GLM-5.4 与 豆包 Seed Evolving** 收录的是 2026-12-02 排除宿主机 shell 权限故障后的正式重赛终版；**MiniMax M4** 收录的是 2026-12-03 同条件追加补赛的封存终版（详见 [`../CONDITIONS.md`](../CONDITIONS.md)）。
- **手写对照组**（Astra / Neon / DeepSeek 各 1 份，不给 TPU、同样 150 分钟）另放 [`../control/`](../control/README.md)。

## 选手索引

| 作品目录 | 席位名 | 模型 | 最终 BT（正式名次） | 源码字符数（/ 262,144） | 导出参数量 | 代表性快照（4 份） |
|---|---|---|---|---:|---:|---|
| [`gpt-6.2-astra/`](gpt-6.2-astra/) | `astra` | GPT-6.2 Astra | +1703（#1） | 245,293 | 163,770 | `snap_000`, `snap_015`, `snap_060`, `snap_120` |
| [`claude-opus-5.5/`](claude-opus-5.5/) | `opus` | Claude Opus 5.5 | +1037（#4） | 222,897 | 160,650 | `snap_030`, `snap_046`, `snap_060`, `snap_120` |
| [`gemini-4-neon/`](gemini-4-neon/) | `neon` | Gemini 4 Neon | +979（#5） | 257,008 | 173,583 | `snap_022`, `snap_045`, `snap_075`, `snap_120` |
| [`qwen4-max-preview/`](qwen4-max-preview/) | `qwen` | Qwen4-Max-Preview | +565（#6） | 144,314 | 98,107 | `snap_007`, `snap_030`, `snap_060`, `snap_120` |
| [`minimax-m4/`](minimax-m4/) | `minimax` | MiniMax M4（补赛） | +523（#7） | 170,774 | 110,106 | `snap_009`, `snap_030`, `snap_060`, `snap_120` |
| [`deepseek-v4.1-flash/`](deepseek-v4.1-flash/) | `deepseek` | DeepSeek-V4.1-Flash | +229（#8） | 128,712 | 93,242 | `snap_014`, `snap_030`, `snap_060`, `snap_120` |
| [`kimi-k3.1-pro/`](kimi-k3.1-pro/) | `kimi` | Kimi K3.1 Pro | +201（#9） | 259,513 | 170,342 | `snap_007`, `snap_030`, `snap_060`, `snap_120` |
| [`glm-5.4/`](glm-5.4/) | `glm` | GLM-5.4（重赛） | +48（#11） | 149,888 | 107,634 | `snap_012`, `snap_030`, `snap_060`, `snap_120` |
| [`doubao-seed-evolving/`](doubao-seed-evolving/) | `doubao` | 豆包 Seed Evolving（重赛） | −394（#12） | 104,867 | 74,426 | `snap_014`, `snap_032`, `snap_061`, `snap_120` |

## 进化快照挑选规则

比赛期间 9 位选手共保存了 97 份 TPU 训练快照（前 8 位 82 份 + MiniMax M4 15 份，其中相邻 15 分钟快照有不少权重微调或重复）。为控制仓库体积同时保留完整的成长轨迹，每位选手按统一 4 节点规则精选 **4 份代表性快照**（共 36 份，合计 5.82 MB）：

1. **初始起跑点**：最早一次可编译快照（第 0～30 分钟）。
2. **早期成形点**：约第 15～46 分钟的关键早期跃升节点（Astra 选 `snap_015` 对齐开场进化对比；Opus 最早即 `snap_030` 故取 `snap_046`；Neon 取 `snap_045`；MiniMax M4 取首次跃升的 `snap_030`）。
3. **中段成熟点**：第 60 分钟（Neon 取突破 +592 的 `snap_075`；豆包对应重赛时间点 `snap_061`；MiniMax M4 选现场实存 `snap_060`，避开后期新模板回填重导档）。
4. **120 分钟停赛线**：第 120 分钟快照（可直接与最终 `player.cpp` 对照最后半小时的收敛或回撤）。

前 8 位选手 82 份快照的逐点评估成绩与进化曲线完整数据收录于 [`../results/进化.csv`](../results/进化.csv)、[`../results/训练曲线_终版.csv`](../results/训练曲线_终版.csv) 与 [`../results/evo_games.jsonl.gz`](../results/evo_games.jsonl.gz)；MiniMax M4 全部 15 份快照 + 交卷版在 9 锚点强对手尺子下的完整进化曲线收录于 [`../analysis/data/曲线_MiniMax.json`](../analysis/data/曲线_MiniMax.json)。
