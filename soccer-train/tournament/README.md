# 复现正式榜（`tournament/`）

## 一条命令复现正式榜

在 `soccer-train/` 目录下运行（仅需 Python 3.9+ 标准库，无第三方依赖）：

```bash
cd soccer-train
python tournament/score.py
```

脚本会：

1. 读取本期正式评估逐局数据 [`results/games.jsonl.gz`](../results/games.jsonl.gz)（15,312 局，0 故障，含 MiniMax M4 补赛 1,760 局）；
2. 直接复用第 8 集终场赛逐局数据 [`../soccer/results/final/results.json.gz`](../../soccer/results/final/results.json.gz)（2,904 局，6 支第 8 集战队之间及对三档陪练的原始对局，不重复拷贝）；
3. 用比赛原版 [`bt.py`](bt.py) 对全部 **18,216 局**拟合 21 方联合 Bradley–Terry 实力值（`ref-baseline = 0`，强 10 倍 = `+400`，每对加 1 局虚拟平局，按 44 个随机种子整块重抽样 1,000 次，相邻两名差值 95% 区间含 0 判并列）；
4. 同步校验 [`results/evo_games.jsonl.gz`](../results/evo_games.jsonl.gz) 中前 8 位训练选手的快照进化评分（按补赛前 20 方锚点复算核对）；
5. 与 [`results/榜单.json`](../results/榜单.json) 和 [`results/进化.csv`](../results/进化.csv) 逐项比对，误差超过 `1e-6` 即报错。

实测耗时约 **90 秒**（1,000 次种子整块重抽样；若只需快速核对点估计与大致区间，可加 `--boot 100`，约 10 秒）。

## 文件说明

| 文件 | 作用 |
|---|---|
| [`score.py`](score.py) | 正式榜与进化曲线复算核对入口（加 `--write-matrix` 可重新导出 21×21 `results/对阵矩阵.csv`） |
| [`bt.py`](bt.py) | 比赛原版 Bradley–Terry 拟合与种子整块重抽样模块 |
