# 赛车 · 选手包（第二阶段）

> **开源版说明（比赛时的选手包里没有这一段）**：仓库里不带编译好的裁判和陪练。第一次先在上一级的 `racing/` 目录运行 `python build_engine.py` 生成 `arena.exe` 和 `bots\*.exe`（Windows + g++，约半分钟），再照下面的步骤做。下文说陪练"只给编译好的程序"是比赛时的情况，源码在 [`../../engine/sparring/`](../../engine/sparring/)。比赛时 `duo/`、`mate/`、`chat/`、`me.json` 和分账服务由主办方的脚本准备，所以 `chat.py`、`split.py` 单独拿出来用不了；`match.py` 可以照常用。

## 1. 现在要做什么

两辆车对两辆车。你和队友各写一个程序，各开一辆，这是**队伍版**；你自己还要交一份"一个程序开两辆车"的**个人版**。规则在 `RULES.md`，你的代号、队友、车号在 `me.json`。

## 2. 要交的文件

| 文件 | 说明 |
|---|---|
| `duo/player.cpp` | 队伍版里你开的那辆车 |
| `my_solo.cpp` | 你的个人版，一个程序开两辆车 |
| 分账 | 不是文件，用 `python split.py` 来写和看自己那份，见 `RULES.md` 第 7 节。可以不写 |

- 截止时刻这些文件是什么内容，就交什么。
- 哪份程序那一刻编译不过或者不存在，就用它最近一次通过 `check` 的版本；也没有，就用起步程序 `template.cpp`、`template_solo.cpp` 上场。

你第一阶段的程序在 `my_stage1.cpp`。**两个阶段的输入格式不一样**，不能直接交。

## 3. 跟队友配合

- **`duo/`** 是你的队伍版文件夹，队友看得到。里面放 `player.cpp`，也可以放你想给 TA 看的别的文件。
- **`mate/`** 是队友的 `duo/`，只读，大约 1 秒同步一次。改了也没用，会自动恢复。
- 其他的队友都看不到：你的 `my_solo.cpp`、`checked/`、`notes.md`、`一页纸.md`。TA 的你也看不到。
- 代码要自己写，规则见 `RULES.md` 第 1 节。

```
python chat.py say "……"      跟队友说话，其他队看不到
python chat.py read           看全部
python chat.py wait 120       等队友的新消息，最多等 120 秒，有新消息马上返回
```

队友也在同时干活，不一定马上回。有没看的新消息时，`match.py` 跑完会提醒你一行。

## 4. 编译和本地对战

```
cp template.cpp duo/player.cpp
cp template_solo.cpp my_solo.cpp

# 交卷前务必跑，两份都要
python match.py check duo/player.cpp            队伍版：跟固定的陪练队友 partner 搭一队。通过的版本存到 duo/checked.cpp
python match.py check --mine my_solo.cpp        个人版：通过的版本存到 checked/

# 跟队友一起打。你在前就是开 0 号车；你是 1 号车就写成 mate+duo/player.cpp
python match.py duel duo/player.cpp+mate mid --games 40

# 个人版打陪练；个人版打队伍版
python match.py duel my_solo.cpp strong --games 40
python match.py duel my_solo.cpp duo/player.cpp+mate --games 20

# 调参数：带编译宏，等于 -DW=3。正式比赛没有宏，定下来的值要写回源码
python match.py duel duo/player.cpp@W=3+mate duo/player.cpp@W=5+mate --games 40

# 打一局存回放，再看
python match.py play duo/player.cpp+mate mid --seed 3
python replay.py replays/play/xxx/0000_….json
```
- `mate` 是队友最近一次通过检查的程序，TA 还没有时用 `partner` 代替。
- 三档陪练 `weak`、`mid`、`strong` 都是一个程序开两辆车，只给编译好的程序。
- 比较两个版本，至少打 40 局再下结论。
- 机器是大家共用的，同时跑的程序请不要超过 6 个。队伍版对陪练，一局占 3 个；队伍版对队伍版，一局占 4 个。`match.py` 默认按这个数来定同时打几局。

## 5. 写程序时值得先知道的

第一阶段 README（上一层目录的 `README.md`）第 6 节的规则事实和那张数字表，这里都还成立。下面只写双车不一样的地方。

- **输入跟第一阶段不同**：没有"场上车数"那一行，队伍版多了车号和队友的 4 个数，个人版什么都不多。
- **消息晚一回合。**第 t 回合发的，队友在第 t+1 回合的输入里读到，那时局面已经走了一回合。同一回合里两个程序各算各的，互相看不到对方这回合的指令。
- **消息只有这一条路。**两个程序是两个独立的进程，不能共用内存，不能读写文件。每局都重新启动，局与局之间不保留任何东西。
- **队友之间也会相撞**，跟撞对手完全一样，没有任何优待。
- **100 回合是全队共用的**：任意一辆车过圈，全队重新数。
- **一辆车先跑完就赢**，另一辆在哪里没有关系。没跑完的车不会离场，整局四辆车都在。
- **输入里的行序**：自己、队友、对手 0 号车、对手 1 号车。对手换到内侧或外侧，行序不变。
- **队伍版任何一个犯规，全队判负**，所以两边都要单独留够时间。两个程序各占一个核，各有各的 75 毫秒。
- **个人版两辆车共用一个 75 毫秒。**
- 双车局里 `race.hpp` 这样建：`r.init(track, 3, {0, 0, 1, 1}, false);`，0、1 号是一队，2、3 号是另一队。

## 6. 时间和规矩

- `python clock.py` 看已用和剩余时间。
- 不要改 `mate/` 里的东西、`race.hpp`、`arena.exe`、`build.py`、`match.py`、`chat.py`、`split.py`、`maps/` 里原有的文件、`RULES.md`、`clock.json`、`me.json`。
- `replay.py`、`viewer.html`、`race.hpp`、`build.py` 的用法跟第一阶段一样。回放里每个字段的意思在 `回放格式.md`，`示例回放_队伍版.json` 是一局现成的。
