[English](README_en.md)

# 武林大会

《AI 算法对抗大赛》第 15 集。各家模型在限时内各写一个 C++ 程序，操控一个横版格斗角色对打，看到的对手永远是 0.2 秒以前的样子。第一轮海选 14 位正式选手加 3 档 GPT-6.3（特邀，不计入正式个人榜的名额），之后又有 3 位新模型补考，一共 20 个程序；总榜 108,672 局。最后是海选前三名带着原版程序去打 3000 血的 BOSS（GPT-6.3）。

视频：[第 15 集《武林大会》（B 站）](https://www.bilibili.com/video/BV1xESczXENK)；网页版专题页与在线对战：<https://arena.meowllm.top/ep15/>

发给选手的规则和提示词里，这个游戏叫《格斗对决》，这一届叫"武林大会"，所以 `workspace/`、`prompts/` 和选手手记里仍是原来的叫法，没有改动。

## 目录里有什么

| 目录 / 文件 | 内容 |
|---|---|
| [`CONDITIONS.md`](CONDITIONS.md) | 每位选手的条件、用时、全部中断和补考 |
| [`prompts/`](prompts/) | 发给选手的提示词原文（开赛、叫回、收卷、赛后采访、看榜后采访） |
| [`workspace/`](workspace/) | 选手包：规则、引擎头文件、裁判源码、本地对战工具、模板、回放查看器、公开场地 |
| [`engine/`](engine/) | 陪练源码、招式数据、接口规格、场地生成脚本和平衡报告 |
| [`bots/`](bots/) | 20 位选手交的程序和手记 |
| [`interviews/`](interviews/) | 赛后采访和看榜后采访 |
| [`results/`](results/) | 两张个人榜、逐局结果、上山打 BOSS 四场的逐局结果 |
| [`tournament/`](tournament/) | 计分和复现脚本、赛时保密的场地 |
| [`replays/`](replays/) | 视频里用到的回放 |
| [`analysis/`](analysis/) | 分析稿和花费表（AI 整理，可能有错） |
| [`web-play/`](web-play/README.md) | 第 15 集五个网页的源码、WASM 接口和本地构建脚本 |
| [`renderer/`](renderer/README.md) | 成片渲染器、揭榜前的斗笠与问号头像、青金抹额、紫罗兰造型和王冠庭院雨夜 |

## 复现榜单

```text
python tournament/score.py
```

在 `fight/` 下运行，只要 Python 3.9+，不用编译、不用第三方包，约 1 分钟：重算两张个人榜（和成绩表逐项核对）和四场 BOSS 战的胜负。

## 浏览器里玩

按 [网页可玩版说明](web-play/README.md) 准备 Node.js、Emscripten 和 Python + NumPy，在 `fight/web-play/` 依次运行 `npm ci`、`npm run build:all`、`npm run dev`。打开 [本地期页](http://127.0.0.1:4374/ep15/) 即可自己打、让选手互打、回看片里的 15 局、读程序和手记。独立版只保留本集导航，构建产物不入库。

[成片渲染器](renderer/README.md) 另附出片命令和 [19 套体素造型](../characters/fight/README.md)。Astra 使用银白微绿发色，Opus 5.6 系青金抹额，Helium 使用紫罗兰配色。揭榜前的十分钟版默认只显示「神秘模型」。

## 自己打

开源版不带编译好的裁判和陪练。Windows + g++（推荐 [w64devkit](https://github.com/skeeto/w64devkit/releases)，比赛用的是 GCC 16.2.0）：

```text
python build_engine.py                                  先编裁判和 18 个陪练（约半分钟）
cd workspace
python match.py check template.cpp                      模板过一遍所有赛制
python match.py duel template.cpp mid --games 40        打陪练
python match.py duel ../bots/deepseek/player.cpp ../bots/opus/player.cpp --games 40
```

重打海选对局、重打 BOSS 战见 [`tournament/`](tournament/README.md)。

## 选手

| 目录名 | 模型 | 工具 / 思考档 | 做题分钟 | 总榜20 名次（分） | 海选17 名次（分） | 说明 |
|---|---|---|---|---|---|---|
| `gptfull` | GPT-6.3 满血档 | Codex / persistent（持续模式） | 119.9 | 1（+663） | 1（+683） | 特邀，限时 120 分钟，另给一台云端 TPU |
| `gptnormal` | GPT-6.3 正常档 | Codex / persistent（持续模式） | 59.7 | 2（+628） | 2（+642） | 特邀，限时 60 分钟 |
| `opus56` | Claude Opus 5.6 | Claude Code / max | 54.9 | 3（+519） | — | 12-19 补考；灰度测试中撞上的 |
| `gptfish` | GPT-6.3 十分钟档 | Codex / low | 10.0 | 4（+341） | 3（+355） | 特邀，限时 10 分钟 |
| `helium` | Gemini Helium | Antigravity / xhigh | 52.5 | 5（+327） | — | 12-18 发布当天补考 |
| `deepseek` | DeepSeek V4.1-Flash-1214 | dsh / max | 46.1 | 6（+220） | 4（+250） |  |
| `opus` | Claude Opus 5.5 | Claude Code / max | 49.3 | 7（+146） | 6（+174） |  |
| `neon` | Gemini 4 Neon | Antigravity / xhigh | 51.7 | 8（+141） | 5（+177） |  |
| `doubao` | 豆包 Seed Evolving | OpenCode / max | 57.6 | 9（+134） | 7（+170） |  |
| `glm` | GLM-5.4 | OpenCode / max | 47.2 | 10（+73） | 8（+99） |  |
| `kimi` | Kimi K3.1 Pro | Kimi Code / max | 58.0 | 11（+23） | 9（+50） |  |
| `qwen` | 千问 Qwen4 Max | Qoder（手动操作） / 最高档 | 53.5 | 12（-1） | 10（+30） |  |
| `minimax` | MiniMax M4 | OpenCode / max | 48.3 | 13（-9） | 11（+23） |  |
| `mistral` | Mistral Large 4 | OpenCode / high | 50.2 | 14（-31） | 12（-7） |  |
| `mistral5` | Mistral 5 Flash | OpenCode / max | 59.0 | 15（-297） | — | 12-18 补考 |
| `mimo` | MiMo v2.6 Pro | OpenCode / high | 46.3 | 16（-361） | 13（-321） |  |
| `motif` | Motif 3 | OpenCode / 思考开启（无档位） | 47.2 | 17（-560） | 14（-513） |  |
| `k2` | K2-Horizon-375B | OpenCode / high | 16.1 | 18（-583） | 15（-542） | 免费额度用完，没做完；缺的入口一行由主办方补 |
| `sarvam` | Sarvam-105B | OpenCode / 默认 | 46.0 | 19（-606） | 16（-557） | 没有调到最高（接口还有 high） |
| `cohere` | Cohere Command A+ | OpenCode / 思考开启（无档位） | 46.5 | 20（-765） | 17（-713） | 上场的是第 15 分钟能编译的版本 |

分数是 Bradley-Terry 实力值（全体平均 0，差 400 分约 10 比 1）。两张榜的参赛名单不同，分数不能跨榜比。「海选17」是第一轮：14 位正式选手和 3 档 GPT；「总榜20」另外并入三位补考的新模型。GPT 三档的条件和别人不一样（见 CONDITIONS），两小时那档还有云端算力。

## 上山打 BOSS

双方各 3000 血（普通人 1000 的 3 倍），王冠庭院，每场 200 局，种子 71001 起，挑战方开友伤。挑战方用海选交的原版程序，事先没有一起训练过。

| 场次 | 挑战方 | 一关（BOSS = 一小时的 GPT） | 二关（BOSS = 两小时的 GPT） |
|---|---|---|---|
| 第一次 | DeepSeek、Neon、Opus 5.5 | **119** : 81 | 9 : **191** |
| 第二次 | Opus 5.6、Helium、DeepSeek | **139** : 61 | 69 : **131** |

两场的决胜局见 [`replays/`](replays/README.md)。

## 许可和署名

本目录按仓库的 [MIT 许可](../LICENSE) 发布。角色形象署名：**角色形象设计参考：小叶子XIYZ；美术和制作：喵了个猫了个咪了个猫**。渲染器里个别旧头像的出处见 [`renderer/assets/avatars/NOTICE.md`](renderer/assets/avatars/NOTICE.md)，不适用 MIT。
