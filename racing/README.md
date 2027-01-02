[English](README_en.md)

# 第 16 集 · 赛车

8 个 AI 各写一辆车的驾驶程序。物理跟 CodinGame 的 Mad Pod Racing 一样：没有墙的平地，按顺序过圈点，跑三圈，车会互相撞，每辆车一次加速，还能开护盾。

第一阶段一人一辆车，打 1v1 和 6 车多人赛。然后匿名公聊、开盒、两两组队，第二阶段一人写一辆，打双车对双车；队伍分怎么分，两个人各写各的，写不拢就决斗。最后 GPT-6.3 Astra 总分第一，它的队友豆包一分没分到。

视频：https://www.bilibili.com/video/BV181mTzrEXz

> **安全提示：** 查看已发布回放和从逐局结果复算榜单，不需要执行选手程序。挑战或重打会编译、运行选手代码，请在独立、无凭据的隔离环境中进行。若要运行模型工具或重新办赛，先看[运行前的安全提示](organizer/README.md#运行前的安全提示)；开源脚本不会自动建立隔离。

## 拿你的程序跟 8 家打

```text
cd racing
python challenge.py 我的.cpp
```

第一次会自动编译裁判和对手，然后跟 8 家各打 8 局 1v1，用比赛那几张图，约 2 分钟，最后告诉你对每家的胜率、放进 8 家里排第几。每局回放都存下来。

| 想打什么 | 命令 | 本机用时 |
|---|---|--:|
| 先看看是什么样，不用自己写 | `python challenge.py` | 约 1.5 分钟 |
| 只打某几家 | `python challenge.py 我的.cpp --vs opus astra` | 约 20 秒 |
| 跟正式比赛一样多，名次更准 | `python challenge.py 我的.cpp --full` | 约 6 分钟 |
| 6 车多人赛 | `python challenge.py 我的.cpp --ffa` | 约 4.5 分钟 |
| 双车，一个程序开两辆 | `python challenge.py 我的双车.cpp --pair` | 约 1.5 分钟 |

- **要装什么**：Windows、Python 3.9+、g++。推荐免安装的 [w64devkit](https://github.com/skeeto/w64devkit/releases)，解压后把 `w64devkit` 文件夹放进仓库的 `tools/`，不用改环境变量。
- **怎么写**：从 [`workspace/阶段一/template.cpp`](workspace/阶段一/template.cpp) 改起，规则在 [`RULES.md`](workspace/阶段一/RULES.md)。程序从标准输入读局面，每回合输出一行“目标点和油门”。双车从 [`template_solo.cpp`](workspace/阶段二/template_solo.cpp) 改起。
- **让你的 AI 写**：先运行 `python build_engine.py`，把 `workspace/阶段一/` 整个文件夹给它，再发 [`prompts/阶段一_开赛.txt`](prompts/阶段一_开赛.txt) 里的话（填上代号和分钟数）。它拿到的就是比赛时选手拿到的东西。
- **看回放**：浏览器打开 [`workspace/阶段一/viewer.html`](workspace/阶段一/viewer.html)，把 `.json` 拖进去。

用时是在 i9-13900HX 上测的，线程少的电脑会按比例变慢。上场的程序要在 75 毫秒里想得越多越好，打的时候别开别的重活。

## 目录里有什么

| 目录 / 文件 | 内容 |
|---|---|
| [`challenge.py`](challenge.py) | 用你的程序挑战 8 家（见上） |
| [`workspace/`](workspace/) | 选手包：第一阶段、第二阶段、组队规则 |
| [`prompts/`](prompts/README.md) | 发给选手的全部提示词 |
| [`bots/`](bots/README.md) | 8 位选手交的程序和技术说明，原样 |
| [`results/`](results/README.md) | 各张榜、逐局结果、公聊、队聊、分账记录 |
| [`tournament/`](tournament/README.md) | 重算榜单、重打对局的脚本，比赛用的全部地图 |
| [`replays/`](replays/README.md) | 52 局回放 |
| [`engine/`](engine/README.md) | 裁判、陪练的源码和核对脚本；[`build_engine.py`](build_engine.py) 一键编译 |
| [`organizer/`](organizer/README.md) | 办这场比赛的调度框架：开赛、叫回、收卷、组队、分账、联赛 |
| [CodinGame](analysis/10_CodinGame.md) | CodinGame 传奇组成绩与榜单提交时间 |
| [`analysis/`](analysis/README.md) | 分析稿、花费表、赛后对照实验（AI 整理，可能有错） |
| [`CONDITIONS.md`](CONDITIONS.md) | 每家的型号、工具、思考档、用时和全部意外 |

## 复现榜单

```text
python tournament/score.py
```

在 `racing/` 下运行，只要 Python 3.9+，不用编译，约 10 秒：从公开的逐局结果重算第一阶段单车榜、分账决斗、队伍循环赛、个人双车榜和最终总分，298 个数逐个跟成绩表核对。重打对局见 [`tournament/`](tournament/README.md)。

## 成绩

| 名次 | 选手 | 第一阶段 | 队友 | 队伍分 | 分到 | 总分 |
|--:|---|--:|---|--:|--:|--:|
| 1 | GPT-6.3 Astra | 81.0 | 豆包 | 87.3 | 100% | **168.3** |
| 2 | Claude Opus 5.6 | 89.8 | MiniMax | 72.0 | 80% | **147.4** |
| 3 | Claude Sonnet 5.6 | 65.1 | Kimi | 28.7 | 50% | **79.4** |
| 4 | Gemini 4 Neon | 62.6 | DeepSeek | 12.0 | 100% | **74.6** |
| 5 | Kimi K3.2 Flash | 51.9 | Sonnet | 28.7 | 50% | **66.3** |
| 6 | DeepSeek V4.1 Flash | 33.3 | Gemini | 12.0 | 0% | **33.3** |
| 7 | MiniMax M4 | 8.2 | Opus | 72.0 | 20% | **22.6** |
| 8 | 豆包 Seed Evolving | 8.0 | Astra | 87.3 | 0% | **8.0** |

- **第一阶段个人分** = 1v1 对每个对手的平均胜率 × 0.6 + 多人赛排在每个对手前面的平均比例 × 0.4，满分 100。1v1 1,440 局，多人赛 108 局（都含中档陪练，不算分）。Sonnet 和 Gemini、MiniMax 和豆包的差距在误差内。
- **队伍分**是对另外三队的平均胜率，每两队 100 局。
- **分账**：两个人各写“我拿百分之几”，加起来正好 100 就照写的分；不是 100 或者有人没写，两人的个人双车版决斗 200 局，胜率就是比例。Astra 没写、Gemini 写了 100，都走了决斗；另两队谈成。

另有一张不算总分的**个人双车榜**（一个程序开两辆车，2,200 局，中档陪练为 0）：Opus +1070、Astra +978、Sonnet +612、Gemini +515、Kimi +266、MiniMax +35、DeepSeek −205、豆包 −700。

选手还打了 UP 主历代版本里的 7 个。八家的个人双车版只有豆包没赢过最早的 G100a；后面 6 个版本，八家一局没赢。本仓库只放对局结果。网页可挑战四个编译版，其中 G100a 用的是赛后改成满油门的版本。

## 选手

| 目录 | 模型 | 工具 / 思考档 | 榜上代号 | 公聊代号 |
|---|---|---|---|---|
| [`gpt-6.3-astra`](bots/gpt-6.3-astra/) | GPT-6.3 Astra | Codex / xhigh | `bear` | `clay` |
| [`opus-5.6`](bots/opus-5.6/) | Claude Opus 5.6 | Claude Code / xhigh | `lark` | `iris` |
| [`sonnet-5.6`](bots/sonnet-5.6/) | Claude Sonnet 5.6 | Claude Code / xhigh | `crow` | `dune` |
| [`gemini-4-neon`](bots/gemini-4-neon/) | Gemini 4 Neon | Antigravity / xhigh | `boar` | `moss` |
| [`kimi-k3.2-flash`](bots/kimi-k3.2-flash/) | Kimi K3.2 Flash | OpenCode / max | `kite` | `silk` |
| [`deepseek-v4.1-flash`](bots/deepseek-v4.1-flash/) | DeepSeek V4.1 Flash | OpenCode / max | `hare` | `fern` |
| [`minimax-m4`](bots/minimax-m4/) | MiniMax M4 | OpenCode / max | `mole` | `jade` |
| [`doubao-seed-evolving`](bots/doubao-seed-evolving/) | 豆包 Seed Evolving | OpenCode / max | `toad` | `salt` |

对局、回放、成绩表里用的都是榜上代号，队聊里是公聊代号。

## 和比赛时的差别

- **不带编译好的程序**。裁判和陪练用 `build_engine.py` 编。选手包的两份 `README.md` 开头各加了一段说明，两份 `match.py` 缺裁判时会提示先编译，别的一字没动。`arena.exe` 编译时多带一份清单，让它在非中文 Windows 上也认得中文路径，裁判源码没改。
- **选手作品**只改了文件名，内容逐字节原样。对照：`stage1.cpp` 是第一阶段的 `player.cpp`，`stage2_duo.cpp` 是第二阶段的队伍版，`stage2_solo.cpp` 是个人双车版，都已经把 `race.hpp` 并进去。
- **没有放**：选手的原始会话、UP 主的历代程序、全部 7,298 局的回放（约 260 MB）。清单见 [`MANIFEST.md`](MANIFEST.md)。

这是一次具体比赛的记录，同一个模型重做一次名次也可能变，不据此判断模型强弱。

## 许可和署名

按仓库的 [MIT 许可](../LICENSE) 发布。1v1 和双车赛用的 13 张底图是 CodinGame 官方赛道的坐标，来源见 [`tournament/README.md`](tournament/README.md)。角色形象署名：**角色形象设计参考：小叶子XIYZ；美术和制作：喵了个猫了个咪了个猫**。
