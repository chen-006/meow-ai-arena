[English](README_en.md)

# 第 13 期 · 训练 AI 踢足球

让 **9 个顶尖 AI 模型**各自独占一台 **Google Cloud TPU v5e-1**（1 块 TPU 芯片、24 CPU 线程、47 GB 内存），在 **150 分钟**内训练一个会踢 2v2 简化足球的 AI，把权重直接写进单个 `≤ 262,144` 字符的 C++17 源码交卷。同时另设 **3 席手写对照组**（不给 TPU、同样 150 分钟纯写 C++ 算法），与 **第 8 集 6 支终场战队**及**三档内置陪练**合并打完 **15,312 局（0 故障）**正式全循环（加复用第 8 集终场赛 **2,904 局**，共 **18,216 局**联合拟合 Bradley–Terry 实力值）。最终 **GPT-6.2 Astra（训练版）以 `+1703` 夺冠**，对其余 8 位训练选手 **704 胜 0 平 0 负**。

- **目录里有什么**：[`workspace/`](workspace/README.md) 选手包（不含 `.exe`/`.dll`） · [`engine/`](engine/README.md) 高速批量训练环境 C++ 源码 · [`build_engine.py`](build_engine.py) 一键编译裁判、陪练与训练环境库 · [`prompt.md`](prompt.md) 与 [`prompts/`](prompts/README.md) 全部提示词原文 · [`bots/`](bots/README.md) 9 位训练选手交卷原样与 36 份代表性进化快照 · [`control/`](control/README.md) 3 位手写对照组交卷原样与 12 份快照 · [`results/`](results/README.md) 正式榜、15,312 局逐局结果、21×21 对阵矩阵与训练曲线 · [`tournament/`](tournament/README.md) 一条命令复现正式榜 · [`replays/`](replays/README.md) 40 局代表性与开场进化回放 · [`analysis/`](analysis/README.md) 脱敏分析稿、花费表、4 份 0 故障控制变量实验与高清图表 · [`renderer/`](renderer/README.md) 体素 3D 足球渲染器（three.js 实时管线 + Blender 管线） · [`CONDITIONS.md`](CONDITIONS.md) 比赛条件与全部中断/补时/重赛/补赛记录
- **复现正式榜**：`cd soccer-train && python tournament/score.py`：仅需 Python 3.9+ 标准库，直接读取 `results/games.jsonl.gz`（15,312 局）并复用第 8 集 `../soccer/results/final/results.json.gz`（2,904 局），重算 21 方联合 Bradley–Terry 实力值（1,000 次种子整块重抽样）、12 席名次/并列分组及快照进化曲线，逐项与 `results/榜单.json`、`results/进化.csv` 核对并输出“核对通过”（实测约 90 秒；加 `--boot 100` 约 10 秒）。

## 与第 8 集 [`soccer/`](../soccer/README.md) 的关系

本期比赛完全沿用第 8 集的 2v2 足球物理规则与裁判（同一个 [`soccer.hpp`](workspace/soccer.hpp)、12000×8000 切角球场、1200 步、每步 CPU 10 ms、第 0 步 1000 ms、1 GB 内存），**只改动两条规则**：① 你方两名球员运行同一份单文件 C++ 程序；② 提交源码不超过 **262,144 个字符**（UTF-8 解码后 Unicode 码点数，权重直接嵌入源码）。

为避免重复拷贝大文件，本目录直接复用 [`../soccer/`](../soccer/) 中的共用资产：
- 三档内置陪练（`baseline`、`midfield`、`sparring`）由 [`build_engine.py`](build_engine.py) 直接从 [`../soccer/sparring/`](../soccer/sparring/README.md) 编译；
- 联合 BT 榜单复现由 [`tournament/score.py`](tournament/score.py) 直接读取 [`../soccer/results/final/results.json.gz`](../soccer/results/final/results.json.gz) 中的第 8 集终场 2,904 局；
- 渲染器角色头像直接复用 [`../boomerang/renderer/assets/avatars/`](../boomerang/renderer/assets/avatars/NOTICE.md)。

## 参赛选手与正式榜（18,216 局 · 0 故障）

基准 `ref-baseline = 0`，强 10 倍 = `+400`；括号为按 44 粒种子整块重抽样 1,000 次的 95% 区间；相邻两名差值区间含 0 判并列。完整 21 方表（含第 8 集 6 队与三档陪练）见 [`results/榜单.md`](results/榜单.md)。

| 正式名次 | 选手 | 类别 | 模型 / 工具（思考档） | 正式 BT（95% 区间） | 选手间得分率（胜/平/负） | 对第 8 集 6 队（528 局） | 源码字符 | 作品目录 |
|---:|---|---|---|---|---|---:|---:|---|
| **1** | **Astra** | 训练 | GPT-6.2 Astra · Codex (`max`) | **+1703**（+1647～+1769） | 97.2%（935/18/15） | 528/0/0 | 245,293 | [`bots/gpt-6.2-astra/`](bots/gpt-6.2-astra/) |
| **2** | **手写 Astra** | 手写对照 | GPT-6.2 Astra · Codex (`max`) | **+1537**（+1491～+1584） | 91.7%（882/18/68） | 528/0/0 | 76,220 | [`control/gpt-6.2-astra/`](control/gpt-6.2-astra/) |
| **3** | **手写 Neon** | 手写对照 | Gemini 4 Neon · Antigravity (`xhigh`) | **+1225**（+1180～+1280） | 78.9%（755/27/186） | 526/2/0 | 90,262 | [`control/gemini-4-neon/`](control/gemini-4-neon/) |
| **4** | **Opus** | 训练 | Claude Opus 5.5 · Claude Code (`max`) | **+1037**（+1007～+1071） | 67.9%（625/97/246） | 527/1/0 | 222,897 | [`bots/claude-opus-5.5/`](bots/claude-opus-5.5/) |
| **5** | **Neon** | 训练 | Gemini 4 Neon · Antigravity (`xhigh`) | **+979**（+950～+1009） | 65.8%（626/33/309） | 525/2/1 | 257,008 | [`bots/gemini-4-neon/`](bots/gemini-4-neon/) |
| **6** | **千问** | 训练 | Qwen4-Max-Preview · Qoder（最高档） | **+565**（+538～+592） | 47.7%（445/50/473） | 399/30/99 | 144,314 | [`bots/qwen4-max-preview/`](bots/qwen4-max-preview/) |
| **7** | **MiniMax M4（补赛）** | 训练 | MiniMax-M4 · OpenCode / 官方 API (`max`) | **+523**（+498～+553） | 44.6%（402/88/478） | 358/54/116 | 170,774 | [`bots/minimax-m4/`](bots/minimax-m4/) |
| **8** | **DeepSeek** | 训练 | DeepSeek-V4.1-Flash · dsh (`max`) | **+229**（+203～+257） | 27.1%（151/334/483） | 107/183/238 | 128,712 | [`bots/deepseek-v4.1-flash/`](bots/deepseek-v4.1-flash/) |
| **9** | **Kimi** | 训练 | Kimi K3.1 Pro · Kimi Code (`max`) | **+201**（+180～+220） | 21.5%（157/154/657） | 168/67/293 | 259,513 | [`bots/kimi-k3.1-pro/`](bots/kimi-k3.1-pro/) |
| **10** | **手写 DeepSeek** | 手写对照 | DeepSeek-V4.1-Flash · dsh (`max`) | **+95**（+67～+124） | 18.3%（139/114/715） | 175/85/268 | 15,543 | [`control/deepseek-v4.1-flash/`](control/deepseek-v4.1-flash/) |
| **11** | **GLM（重赛）** | 训练 | GLM-5.4 · OpenCode (`max`) | **+48**（+25～+73） | 14.2%（62/226/680） | 19/125/384 | 149,888 | [`bots/glm-5.4/`](bots/glm-5.4/) |
| **12** | **豆包（重赛）** | 训练 | 豆包 Seed Evolving · OpenCode (`high`) | **−394**（−418～−373） | 4.0%（17/65/886） | 0/0/528 | 104,867 | [`bots/doubao-seed-evolving/`](bots/doubao-seed-evolving/) |

- 同期参照：第 8 集第 1 名 Astra×Terra `+718`、第 3 名 Opus×GLM `+369`、第 2 名 Argon×豆包 `+308`、强档陪练 `+299`、中档陪练 `+63`、基准 `0`。
- GLM-5.4 与豆包 Seed Evolving 首场因宿主机 OpenCode 调用 PowerShell 权限错误（`os error 5`）环境受损，更换 Git Bash 后于 2026-12-02 独立重赛；Opus 因 TPU 内存撑爆卡死重启补时 26 分钟；MiniMax M4 于 2026-12-03 同条件追加补赛并入全循环；全部中断与事故明细见 [`CONDITIONS.md`](CONDITIONS.md)。

## 马上看 / 马上玩

**1. 本地编译与 2v2 对战**（Windows；Python 3.9+、g++，推荐 w64devkit）：

> 开源版不带 `.exe` / `.dll` 编译产物，第一次使用请先运行 `python build_engine.py` 生成裁判 `workspace/arena.exe`、三档陪练 `workspace/bots/*.exe` 和训练环境库 `workspace/骨架/环境/soccer_env.dll`。

```bash
cd soccer-train
python build_engine.py
cd workspace
python match.py check ../bots/gpt-6.2-astra/player.cpp
python match.py play ../bots/gpt-6.2-astra/player.cpp ../bots/gpt-6.2-astra/player.cpp ../control/gpt-6.2-astra/player.cpp ../control/gpt-6.2-astra/player.cpp --seed 1
python match.py run --me ../bots/claude-opus-5.5/player.cpp --opp ../bots/gemini-4-neon/player.cpp --seeds 4 --workers 2
```

**2. 浏览器看回放**：打开 [`workspace/viewer.html`](workspace/viewer.html)，把 [`replays/`](replays/README.md) 中任意 `.txt`（36 局训练全对阵 + 4 局开场进化）拖进去即可播放。

**3. 跑高速批量训练环境**（Windows / Linux 均支持，Linux 先运行 `python build_engine.py --env-only`）：

```bash
cd soccer-train/workspace/骨架/环境
python 示例_随机策略.py 64 4
```

**4. 渲染 3D 比赛视频**：详见 [`renderer/README.md`](renderer/README.md)（支持 three.js 实时渲染和 Blender 5.2 两个后端）。

## 目录一览

| 路径 | 内容 |
|---|---|
| [`workspace/`](workspace/README.md) | 赛时训练组选手包（不含 `.exe`/`.dll`）：规则、`soccer.hpp`、`arena.cpp`、`build.py`、`match.py`、`replay.py`、`viewer.html`、`tpu.py`、`骨架/`（批量环境、权重打包、15 分钟快照、TPU 示例与最小训练例子） |
| [`engine/`](engine/README.md) | 高速批量训练环境 C++ 源码（`envlib.cpp`、`bots.hpp`）；三档陪练源码直接复用 `../soccer/sparring/` |
| [`build_engine.py`](build_engine.py) | 一键编译裁判、三档陪练与训练环境动态库 |
| [`prompt.md`](prompt.md)、[`prompts/`](prompts/README.md) | 训练组与手写对照组全部提示词原文（开赛、叫回、中断续接、收卷） |
| [`bots/`](bots/README.md) | 9 位训练选手原样交卷（`player.cpp`、`notes.md`、`收卷记录.json`）及每人 4 份精选代表性训练快照（共 36 份） |
| [`control/`](control/README.md) | 3 位手写对照组原样交卷及每人 4 份精选快照（共 12 份） |
| [`results/`](results/README.md) | 正式榜（`榜单.md` / `榜单.json`）、15,312 局 0 故障逐局数据（`games.jsonl.gz`）、21×21 对阵矩阵、快照进化逐局数据与终版训练曲线 |
| [`tournament/`](tournament/README.md) | 比赛原版 `bt.py` 与一条命令重算核对脚本 `score.py` |
| [`replays/`](replays/README.md) | 40 局代表性回放（36 局训练 9 席全对阵覆盖 + 4 局 Astra 开场进化） |
| [`analysis/`](analysis/README.md) | 脱敏分析稿（AI 整理、经 GPT 核对、可能有误）：数据总汇、十一大横向专题、MiniMax M4 横向补录、全部逐席技术解析（含 M4 档案/讲述/解剖）、12 席花费表、4 份 0 故障控制变量实验、结构化数据（含 M4 9 锚点曲线）与 9 张图表；M4 以外的旧稿按补赛前榜单书写，最新名次与 BT 以 `results/榜单.md` 为准 |
| [`renderer/`](renderer/README.md) | 体素 3D 足球渲染器（three.js r170 + Blender 5.2 双后端） |
| [`CONDITIONS.md`](CONDITIONS.md) | 比赛条件、TPU 规格、工具/思考档与全部中断、补时、重赛和事故记录 |
| [`MANIFEST.md`](MANIFEST.md) | 收录范围：放了什么、不放什么、和比赛时的差别 |
| [`source_manifest.json`](source_manifest.json) | 全部收录关键文件与比赛原件 SHA-256 清单 |

## 和比赛时的差别

- 开源版不提交编译好的 `.exe` / `.dll`（裁判 `arena.exe`、三档陪练 `bots/*.exe`、训练环境库 `骨架/环境/soccer_env.dll`），首次使用前运行 `python build_engine.py` 从公开源码一键编译。`workspace/README.md`、`match.py`、`骨架/环境/soccer_env.py` 补充了缺失编译产物时的清晰指引；`workspace/build.py` 移除主办方私有路径改查仓库 `tools/w64devkit`；`workspace/arena.cpp` 移除本机固定沙箱回退路径。
- 全部 12 份交卷 `player.cpp` 与 48 份代表快照均逐字节原样；仅 `control/gemini-4-neon/notes.md` 第 192 行将 2 处报错信息中的本机绝对路径替换为 `{WORKDIR}` 占位（原件 SHA-256 记于 [`source_manifest.json`](source_manifest.json)）。
- 97 份全量 TPU 快照中精选了 36 份代表快照收录源码（前 8 位选手其余快照的全部逐局成绩保留在 `results/evo_games.jsonl.gz` 与 `results/进化.csv`，MiniMax M4 全部 15 份快照曲线保留在 `analysis/data/曲线_MiniMax.json`）。
- 渲染器移除主办方本机绝对路径与内部一次性批处理脚本，改由环境变量与仓库相对路径解析；Mixkit 音效（`欢呼.mp3`、`终场哨.mp3`）与第三方 `three.js` 不随仓打包，详见 [`renderer/README.md`](renderer/README.md)。
- 不收录：解说稿/字幕/配音成品/成片工程、选手原始会话与思考流、主办方运营脚本（机群/赛场/叫回/TPU 运维/看门狗）、密钥和 `_keys`、选手工作目录全量缓存。详见 [`MANIFEST.md`](MANIFEST.md)。

## 视频

B 站：[让AI训练AI踢足球｜AI算法对抗大赛第13集](https://www.bilibili.com/video/BV1cbCTzUEVC)（P2 为 78 局完整对局纯享版）

## 声明和许可

这是一次具体比赛的记录。模型、工具、随机探索、单次运行波动均会影响结果，不据此对基础模型能力作一般性定论。选手代码与笔记由模型生成；题目、引擎、陪练、训练骨架与评估脚本由主办方提供。

整个仓库采用 [MIT 许可](../LICENSE)。角色形象署名：**角色形象设计参考：小叶子XIYZ；美术和制作：喵了个猫了个咪了个猫**。
