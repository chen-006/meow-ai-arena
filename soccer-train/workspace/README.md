# 训练 AI 踢 2v2 足球 · 选手包

> **开源版说明**：本仓库不提交编译好的 `.exe` / `.dll`（裁判 `arena.exe`、三档陪练 `bots/*.exe`、高速训练环境库 `骨架/环境/soccer_env.dll`）。第一次使用前，请先在上一层（`soccer-train/`）运行 `python build_engine.py` 从公开源码一键生成，再回到本目录执行下面的对战或训练命令。

这一期，你要**训练**一个会踢 2v2 足球的 AI，交一份 C++ 源码。比赛规则就是第 8 集的 2v2 足球（`RULES.md`，请先读完），只改了两处：你只交一份程序、你方两名球员各运行一份；源码不超过 **262144 个字符**。网络权重请直接写进源码。

你有一台**自己独占的 Google Cloud TPU v5e-1 机器**（1 块 TPU 芯片，24 个 CPU 线程，47 GB 内存），用本目录的 `tpu.py` 操作它，说明见 `TPU使用说明.md`。本机（你现在所在的这台 Windows）是多位选手共用的，CPU 很紧：**训练和大批量对局请放到 TPU 机器上**，本机用来写代码、编译、做最终检查。

## 交卷

| 交什么 | 在哪 | 要求 |
|---|---|---|
| `player.cpp` | **本机**当前目录 | 单个 C++17 文件，≤ 262144 字符；用 `python match.py check player.cpp` 检查能编译、不超时。到点时它是什么内容就交什么 |
| `notes.md` | 本机当前目录 | 说明你的做法和结果（开赛提示词里列了要写什么） |
| 训练快照 | TPU 机器的 `~/work/snapshots/` | **每 15 分钟一份**当时的模型，文件名 `snap_<比赛已用分钟>.cpp`（三位数，如 `snap_045.cpp`），格式和交卷一样：能直接编译的单文件源码。权重等原始文件也可以放在旁边 |
| 训练日志 | TPU 机器的 `~/work/logs/` | 用 `tpu.py train` 启动的任务会自动写在这里，别删 |

到点时主办方会把 `~/work/snapshots/`、`~/work/logs/` 和 `~/work/` 顶层的小文件一起拉回来。快照是用来展示"你的 AI 是怎么一步步变强的"，请不要事后补做或改动旧快照。`骨架/snapshot.py` 可以帮你按时存（给它一个"把当前模型写成 .cpp"的函数就行），不用它也行，文件名和间隔照上面的要求。

## 文件

| 文件 | 作用 |
|---|---|
| `RULES.md` | 比赛规则、输入输出协议、时间限制（第 8 集原版，开头写明了本期改的两处） |
| `TPU使用说明.md` | 你那台 TPU 机器怎么用：跑命令、传文件、后台训练、看日志 |
| `tpu.py` | 操作 TPU 机器的命令行工具（`tpu.json`、`tpu_key` 是主办方放的连接信息和钥匙，不要改） |
| `clock.py` | 看比赛已用、剩余时间：`python clock.py` |
| `骨架/` | 最低配的基础设施：高速模拟环境、并行采样与批量评测、任意权重打包进源码、15 分钟快照、TPU 最小示例、一个端到端的小例子（见下一节） |
| `template.cpp` | 最简单的合法程序（会跑会踢，很弱） |
| `soccer.hpp` | 规则引擎（裁判用的同一份） |
| `build.py` | 编译脚本，与正式比赛相同的编译命令，并检查 262144 字符上限 |
| `match.py` | 本地对战：你的程序对 基准 / 中档陪练 / 陪练 / 任何程序 |
| `replay.py`、`viewer.html` | 复盘工具和网页回放查看器（把回放文件拖进去） |
| `arena.exe`、`arena.cpp` | 裁判程序（与正式比赛相同）及源码 |
| `soccer_engine.py` | 引擎的 Python 版（复盘工具用，与 soccer.hpp 逐位一致） |
| `bots/baseline.exe` | 基准 bot（中等强度；比赛时只发了程序，开源版由上一层 `python build_engine.py` 从 `../soccer/sparring/` 源码编译） |
| `bots/midfield.exe` | 中档陪练 bot（强于基准、弱于陪练；同上，运行 `python build_engine.py` 生成） |
| `bots/sparring.exe` | 陪练 bot（较强；同上，运行 `python build_engine.py` 生成） |
| `示例回放.txt` | 一局示例回放（陪练 对 基准） |

TPU 机器上的 `~/kit/` 是同一份选手包的 Linux 版（训练环境库、裁判、三个陪练都已编译好），`python` 已装好 numpy、PyTorch（CPU 版）和 JAX（TPU 版）。

## 骨架（可以直接用，可以在上面扩展，也可以全部重写）

骨架只管基础设施：模拟跑得多、评测出得快、权重塞得进源码、快照按时存、TPU 能点着。**它不规定**输入特征、网络结构（MLP、残差、CNN、注意力……）、动作空间、奖励、训练对手和对手池、训练算法、怎么挑最好的模型，也不规定用不用搜索（例如拿 `soccer.hpp` 往前模拟几步、用你训练的网络打分）。这些全由你决定。比赛只认两样东西：交卷的 `player.cpp`，和按要求命名的快照。

| 位置 | 是什么 |
|---|---|
| `骨架/环境/soccer_env.py` | 高速批量模拟环境（物理就是裁判那份 `soccer.hpp`，逐位一致），一次并行几百上千局，numpy 接口。`env.raw()` 给原始局面（和裁判发给程序的数完全相同），`env.step_raw()` 吃原始动作 AX AY KX KY MSG。TPU 机器上 24 线程自我对弈约 150 万局步/秒（一局 1200 步） |
| `骨架/环境/nnfeat.hpp` | 环境自带的一套现成特征（48 维）和离散动作（移动 9 × 踢球 49），`env.obs()` / `env.step()` 用它。可选用，不用就用 raw |
| 内置对手 | `env.set_opp(g, 'roles' / 'baseline' / 'midfield' / 'sparring')`：第 g 局的 B 队交给最弱的分工 bot、基准、中档陪练、陪练（就是 `bots/` 里那三个程序，编进了环境库）；`''` = 两边都由你控制。`env.expert(名字)` 给出它们在当前局面下的动作（原始动作 `[n,4,5]`，不是离散动作编号） |
| `骨架/batch_runner.py` | `BatchArena`：并行局管理（末尾若干局交给内置对手，其余局两边都由你控制，自我对弈、历史版本、对手池怎么排由你定）；`evaluate_policy`：任意策略函数对内置对手批量打局，几秒出胜平负和净胜球 |
| `骨架/pack_tensors.py` | 任意名字、任意形状的 numpy 权重 → 嵌进你自己写的 C++ 模板（模板里写一行 `//@@WEIGHTS@@`），C++ 里用 `weights::get("名字")` 取。int8 约 1.25 字符/参数，262144 字符大约能装 18～20 万参数；也有 f16、f32。自动检查字符上限 |
| `骨架/snapshot.py` | `Snapshotter`：按比赛时钟每 15 分钟调用你给的"导出 .cpp"函数，存 `~/work/snapshots/snap_<分钟>.cpp`，不覆盖旧快照，出错不打断训练 |
| `骨架/tpu_quickstart.py` | JAX 在 TPU 上的最小示例：大批量前向 + 反向、第一次编译要等多久 |
| `骨架/例子_最简训练.py`、`例子_推理模板.cpp` | 把上面几样串起来的端到端例子：批量采样 → 朴素 PPO（PyTorch CPU；对手只有 roles；用自带 48 维特征和离散动作；网络 48→128→128→58）→ 存快照 → 打包成 `player.cpp` → 快速评测 → `match.py check`。故意写得朴素，练很久也很弱，只用来看工具怎么串 |
| `骨架/环境/示例_随机策略.py` | 随机策略 + 测速 |

在 TPU 机器上跑通一遍（每条都是本机命令）：

```text
python tpu.py run "cd ~/kit/骨架/环境 && python 示例_随机策略.py 256 8"
python tpu.py run "cd ~/kit/骨架 && python tpu_quickstart.py"
python tpu.py run "python ~/kit/骨架/例子_最简训练.py --minutes 0.5 --no-snap" --timeout 400
python tpu.py get example/player.cpp .
python match.py check player.cpp
```

三种用法都可以：**直接用**（照例子改特征、网络、奖励、对手，接着练）；**在上面扩展**（只拿 `batch_runner` 采样评测、`pack_tensors` 打包、`snapshot` 存快照，其余自己写，比如换成 JAX 在 TPU 上训练）；**全部重写**（骨架一行都不用也没关系）。各文件开头都写了用法。

## 本机常用命令

在本目录运行（Python 3.8+，g++ 已在 PATH 里）：

```text
python build.py player.cpp                          编译（编译错误、超过字符上限会直接显示）
python match.py check player.cpp                    检查：编译 + 正式计时打两局，报告超时 / 非法输出 / 崩溃 / 每步用时
python match.py run --me player.cpp --opp baseline --seeds 8 --workers 4
                                                    你的程序（两个座位都是它）对基准打 16 局（8 个种子 × 换边；默认最多 4 并发）
python match.py play player.cpp player.cpp sparring sparring --seed 3
                                                    打一局（A1 A2 对 B1 B2），存回放，显示每人的 CPU 用时
python replay.py info replays\<回放>.txt            比分、每个进球、踢球次数、故障
python replay.py around replays\<回放>.txt 3        第 3 个进球前 20 步逐步回看
```

参赛者可以写：`baseline`、`midfield`、`sparring`、`template`、`.cpp` 路径（自动编译）、`.exe` 路径。TPU 机器上 `~/kit/` 里同样有 `match.py`、`build.py`，用法相同（Linux 版本地裁判同样做进程计时和内存限制，正式判分以本机 Windows 裁判为准）。

## 提示

- `match.py run` 的结果按"胜 1 平 0.5"算得分率，本地对手和正式比赛不同，只用来比较自己的版本。
- 计时是进程 CPU 时间，每步 10 毫秒。`check` 和 `play` 会显示每步平均和最多用了多少。电脑忙的时候测得会偏大，留出余量。
- 你的程序在裁判的进程管控下运行（每步 CPU 计时、内存上限 1 GB、不能开子进程、超时强杀，见 `RULES.md` 第 8 节），规则同时禁止读写外部文件与联网；本地 `match.py` 与正式比赛一致。`build.py` 编译前会做源码检查（不能包含 `windows.h` 等系统头文件，见 `RULES.md` 第 9 节）。
- 程序的调试输出（标准错误）保存在回放旁边的 `_stderr` 目录里。
