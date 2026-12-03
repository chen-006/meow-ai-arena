# 代表性回放（`replays/`）

本目录收录 **32 局**代表性比赛回放（共 6.45 MB），全部采用与正式比赛完全一致的 10 ms 进程计时与引擎格式。

## 观看方式

- **浏览器 2D 查看（无需安装任何依赖）**：直接用浏览器打开 [`../workspace/viewer.html`](../workspace/viewer.html)，将任意 `.txt` 回放文件拖入窗口即可逐帧播放。
- **终端统计**：在 `workspace/` 下运行 `python replay.py info ../replays/<回放文件名>.txt`。
- **渲染 3D 视频**：见 [`../renderer/README.md`](../renderer/README.md)。

## 挑选规则

按事先确定的无偏分层规则挑选（不按比分悬殊或反杀场面挑局），索引见 [`index.json`](index.json)：

1. **8 位训练选手全对阵覆盖（28 局）**：从正式评估 8 位训练选手两两交锋的 `C(8, 2) = 28` 组对阵中，每组在该对的 88 局（44 种子 × 换边）里用 `random.Random(20261202)` 随机抽 1 局（组合按名字排序依次抽，不看比分和事件），共 28 局，完整覆盖任意两位训练选手的直接交锋。抽法可用 `python replays/pick.py`（在 `soccer-train/` 下运行）从 `results/games.jsonl.gz` 复现并核对。
2. **开场进化对比（[`evolution/`](evolution/)，4 局）**：GPT-6.2 Astra 在训练第 0 分钟、第 15 分钟、第 60 分钟与第 150 分钟（交卷版）分别对阵第 8 集冠军战队（Astra×Terra）的同种子对局（比分由 `0:40` → `3:2` → `23:3` → `20:2`），直观展示从随机初始化到碾压上届冠军的训练过程。
