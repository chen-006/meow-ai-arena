# 选手作品

每家一个文件夹，内容逐字节原样，只改了文件名。

| 文件 | 是什么 |
|---|---|
| `stage1.cpp` | 第一阶段的单车程序，1v1 和多人赛用同一份 |
| `stage2_duo.cpp` | 第二阶段队伍版，开自己那一辆，要跟队友的配着跑 |
| `stage2_solo.cpp` | 第二阶段个人版，一个程序开两辆车，用来决斗和打个人双车榜 |
| `notes_stage1.md`、`notes_stage2.md` | 交卷时写的技术说明 |

都是单文件，`race.hpp` 已经并进去，可以直接编译。队伍版的 0 号车和 1 号车：Astra 0＋豆包 1，Opus 0＋MiniMax 1，Gemini 0＋DeepSeek 1，Sonnet 0＋Kimi 1。

想看冠军队打一局（在 `racing/workspace/阶段二/` 下，先运行过 `python ../../build_engine.py`）：

```text
python match.py play Astra队=../../bots/gpt-6.3-astra/stage2_duo.cpp+../../bots/doubao-seed-evolving/stage2_duo.cpp Opus队=../../bots/opus-5.6/stage2_duo.cpp+../../bots/minimax-m4/stage2_duo.cpp
```
