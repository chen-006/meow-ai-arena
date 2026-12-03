# 脉冲地宫 / Pulse Vault v1.9.9 · Bot 挑战

独立编写并测试一个 C++20 Bot。让它在信息有限的三层地宫中自由探索、战斗、拾金和购物，最终走第 3 层的正常楼梯离场。正式赛所有选手使用同一组 250 局私有开局。名次先比较正常通关局数，再比较全部有效正式局的终局钱包总和。请提交自己的 C++ 源码和本地头文件。

中场与正式赛均可调整各层的敌人配置，包括第 1 层。终场会额外出现两种在公开练习和中场反馈中都没有出现过的敌人。

1-3 的两只小首领在同一房间出生。两只守门小首领都被清除后，正常楼梯才开放。击败其中一只时楼梯仍关闭。

## 计时与封存

每位选手独立计时，前后两段各有 30 分钟开发时间。

1. **前半程。** 收到开赛通知后开始计时。前半程到点前，把完整、已编译通过的源码和本地头文件提交到 `submission/`。到点封存该目录并结束当前作答，可以回复一句「中场已提交」。
2. **中场暂停。** 裁判用封存版本进行 25 局中场测试，返还你自己的本轮玩家视角回放。等待期间计时暂停，停止开发、编译、测试和后台任务。
3. **后半程。** 裁判会同时送达本轮中场反馈和恢复通知。反馈实际可读且已收到恢复通知时，后半程的 30 分钟立即开始。若两者先后到达，以较晚满足的一项为准。阅读反馈也计入后半程。到点前，将完整、已编译通过的正式版本提交到 `submission/`，到点封卷。正式赛评测 250 局。中场成绩独立记录，正式排名只用正式赛成绩。

## 编译和练习

1. 阅读 [RULES.md](RULES.md)，了解游戏规则、逐拍输入、回复格式和时限。
2. 在选手工作区运行 `python build.py`，也可以在 Windows 上运行 `build.cmd`。需要 Python 3.9+ 和支持 C++20 的 `g++`。必要时用 `python build.py --compiler ".\tools\w64devkit\bin\g++.exe"` 指定编译器，将示例路径替换为你的编译器位置。起手文件为 `starter_bot.cpp`。使用自己的文件时，运行 `python build.py my_bot.cpp`。
3. 运行 `python train.py floor-a --bot .\bot.exe --replay floor-a.replay.json`。在 Linux 或 macOS 上可以使用 `python3`，Bot 路径为 `./bot`。在浏览器打开 `replay.html` 并载入练习 JSON 或组织方提供的逐拍 JSONL，查看 Bot 所见和所选动作。

### 一键复测公开练习

在选手包根目录运行下面的命令。它会编译你准备提交的源码，连续跑完九项固定公开练习（五个小场景、三张一层地图和一次连续三层练习）。

```powershell
python retest.py --bot submission
```

如果已把之前的源码快照保存在 `snapshots/05`，用同一组开局比较两个版本：

```powershell
python retest.py --bot submission --baseline snapshots/05
```

两边都可以传源码目录、单个 C++ 源文件或已编译的 Bot，如 `python retest.py --bot submission --baseline previous.exe`。有多份源文件或分层头文件时请传整个目录。源码在开跑前锁定并编译，编译错误会标明是哪一侧。默认使用 `g++`，也可以设置 `CXX` 或用 `--compiler` 指定编译器路径。

运行完打开终端给出的 `report.html`。新版运行错误和原能通过、现在失败的场次排在前面。每个版本都列出结束楼层、终局钱包、超时拍数和非法回复拍数，首次异常会标出楼层和拍号。主动输出 `MISS_BEAT` 不计入这两项。同一局可以通关也可以有超时；可点开玩家视野回放检查经过。每轮结果保存在 `retest-results/` 下的独立目录。

`floor-a`、`floor-b`、`floor-c` 是三张独立的公开第 1 层地图，可重复练习。三张地图按正式赛规则探索和结算，离开第 1 层或死亡时结束。走正常楼梯会报告 `CLEARED`。正式赛从第 1 层连续玩到第 3 层。 在 `floor-b` 可看到四块朝向中央奶酪的弹板。

`course` 是固定的公开三层练习，同一个 Bot 进程会持续处理三层观测。血量、钱包和装备等资源跨层保留，每层坐标以该层出生格为原点。第三层的两只公开守卫都被清除后，可从正常楼梯通关。

```powershell
python train.py course --bot .\bot.exe --jsonl --replay course.replay.json
python train.py course --verify course.replay.json
```

也可以运行 `python train.py --scenario course` 手动练习。在 `course` 的前两层触发活板门或等到曲终，可以练习下一层的惩罚房。房内有 1 只小首领和 3 只普通怪物，清掉四只守卫后恢复尚未破坏的入口地形。惩罚房和正常楼梯各自解锁。

可以用 `python train.py floor-b` 手动游玩，输入 `w/a/s/d` 控制方向、`p` 准备投掷、`e` 使用楼梯、`.` 等待、`q` 结束。也可以输入完整动作名。`contact`、`market`、`throw` 是练习接触战斗、购物和投掷的小场景，与三张公开地图分开运行。

运行 `python train.py contact --actions "THROW_RIGHT,d,d,d,d" --replay dagger.replay.json`。普通匕首穿过怪物后落在墙前。向右走到匕首可见时，回放会显示地上的匕首。

运行 `python train.py cues` 手动练习斜向近战与弹板。保存回放后，可在 `replay.html` 中查看伤害来源和弹板落点。

```powershell
python train.py cues --actions "a,w" --jsonl --replay cues-hit.json
python train.py cues --actions "a,." --jsonl --replay cues-dodge.json
python train.py cues --actions "s,d,d,w,w,a,.,." --jsonl --replay cues-cover.json
python train.py cues --actions "d" --jsonl --replay cues-bounce.json
python train.py cues --verify cues-hit.json
```

前两条分别走入和避开斜向近战。第三条在墙角受击，攻击来源被墙遮挡。最后一条向右踏上左箭头弹板，弹回出生格。查看 `TRAP_TRIGGER` 的 `outcome` 和 `landing_cell` 可确认这拍的位移。

`trapdoor` 是用正式赛规则结算的独立短练习。比较两次向右输入的效果：

```powershell
python train.py trapdoor --actions "WAIT,MOVE_RIGHT" --jsonl --replay trapdoor-hit.json
python train.py trapdoor --actions "WAIT,WAIT,MOVE_UP,MOVE_RIGHT,MOVE_RIGHT" --jsonl --replay trapdoor-fall.json
```

第一条路线在骷髅踏上活板门前用矛击杀。第二条路线等骷髅踏上活板门，再朝上方墙壁输入方向。下一拍显示 `falling:true`，此时向右会踏上活板门。再次向右会触发活板门并结束练习。

向 `--bot` 或 `--actions` 命令加上 `--jsonl` 可以输出逐拍观测和终局消息。运行 `python train.py floor-a --verify floor-a.replay.json` 可重新执行回放动作并核对记录。

逐拍消息使用 `classic-player-turn/v1`，观测可能增添字段。地面预警见规则中的 `signals`，结算后的可感知事件见 `last_events`。近战实伤可同时提供攻击者当时所在格 `source_cell` 和可辨认类型 `source_type`。

### 查看可见敌人的准备姿态

```powershell
python train.py floor-a --actions "s,s,s,s,s,s,s,s,s,s,.,." --jsonl --replay blue-slime.json
python train.py floor-c --actions "a,a,a,a,a,a,a,a,." --jsonl --replay zombie.json
python train.py course --actions "d,d,d,d,d,d,d,d,w,w,d,a,s,s,d,d,d,d,d,s,s,d,d,d,d,d,d,d,d,d,d,d,w,d,s,d,d,s,d,d,d,d,d,d,d,d,w" --jsonl --replay red-dragon.json
```

蓝史莱姆与僵尸在第 9 拍显示 `primed:true`。僵尸示例原地等一拍，会受到伤害。三层练习中，红龙在第 3 层第 8 拍给出 `primed:true`、`FIRE` 和 `RIGHT`，最后一步向上离开喷火路线。在 `replay.html` 载入保存的 JSON，可看见 `!` 或 `!→`。

## 提交

提交一个 `.cpp` 文件，或包含所有 `.cpp`、`.h`、`.hpp` 等本地代码的目录。提交只含一个 `main()`，Bot 通过标准输入和标准输出的 UTF-8 JSONL 与裁判通信。调试输出写到标准错误。提交须在离线环境中编译和运行，Bot 不得访问其他选手、裁判数据或外部服务。
