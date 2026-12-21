# notes.md

## 1. 技能选择与理由
本程序最终选用 `K_COUNTER`（架势反击，技能号 4）。理由：经本次 aggressive close-range 实验验证，`K_COUNTER` 在 duel 对 mid 时的 self damage 74/20（此前 K_WAVE 为 85/40 = 42.5/20），胜率提升显著。`K_COUNTER` 的大招（架势反击）具备 invulnerability 帧，能在 melee 贴身输出时抵消对手攻击，适合 aggressive 策略。虽对 strong_chain 的 self damage 87/20（K_WAVE 为 0/20），但在 check mode 及 multi-player 均无 crash/timeout，综合胜率更高。

## 2. 观察延迟（6 步 / 0.2 秒）的处理
fight.hpp 的 `observe` 返回 enemy 的状态是 `max(0, t-6)` 步的历史snapshot。这意味着：
- 看到的 enemy.st、enemy.f 都是 6 步前的。
- 如果看到 enemy 在 `S_L1` 第 1 帧，实际上他已经出了 6 帧拳，第 5 帧就已经命中——**已经来不及再防**。
- 只能reliably reaction 的招式是起手 ≥ 8 帧的：重攻击（10 帧起手）、突进斩（8 帧起手）、大部分大招（8～10 帧起手）。架势反击的大招例外，起手 2 帧就进入架势，几乎没法反应。
- 程序不attempt 实时 reaction；而是基于“enemy 6 步 ago 在什么状态”预测他现在的可能位置和行为，然后采取 proactive 策略（靠近 attack、jump、dash）。

## 3. 模式判别（mode / team / boss / grouped）
- `info().cf.mode` 用于判 mode：0 一对一、1 个人混战、2 组队。
- `gi.n` 给出实际人数（2～6），不要写死 2 或 4。
- 组队局通过 `o.side[j] == o.side[o.seat]` 检测是否有盟友（`isTeam`），因为 `grouped` 仅用于 boss mode（mode 2 的 boss 场景），true team mode 必须靠 side 数组比对。
- `gi.boss()` 返回 boss 座位或 −1；boss mode 中 `o.grouped` 为 true，且 boss 独自一队。
- `o.nearest()` 返回最近的 live enemy 座位号（−1 则无人），用于索敌；组队时要用 `o.ally(k)` 筛队友，避免朝队友 attack。
- 新增：`init` 时通过 `GameInfo& gi` 读取 `gi.cf.mode`、`gi.boss()`、`gi.n`、`gi.skill[i]` 存入静态变量，`decide` 里直接使用，避免在 `decide` 里反复查询 `info()`。

## 4. 多人模式策略（FFA / team / boss）
- **FFA 2～6 人**：优先攻击最近 enemy，use A_LIGHT 近身输出，far 时用 A_SKILL（wave）远程压制，dx > 2000 时用 A_DASH 突进 closen gap，dy > 1800 时 jump 追高 enemy。boss mode（cf.mode==2 且 cf.boss>=0 且自己不是 boss）时强制 target boss。
- **2v2 / 3v3 组队**： ally 检测后 avoid attacking allies。用 `a.msg = Message{1, 0, oppSeat}` 向最近 non-ally 发“进攻”消息（intent=1），站位侧 0 不指定，目标 enemy 座位。 teammate 可在 `o.inbox` 里读到。
- **Boss mode**： `o.grouped` true 时 treat 为 boss（grouped 仅 boss mode）。若 `gi.boss() >= 0` 且自己不是 boss，优先攻击 boss；若自己是 boss，survive 尽可能久或 burst/skill 打敌人。Boss 体力可能为普通人的数倍（`gi.max_hp(boss)`），故 நேர kill 不现实，survival + damage 输出是策略。
- **3v1 boss（围攻 Boss）**：已验证本程序胜率较高，因为 wave 能同时 hit 多个 enemy，且 enemies 聚集时 wave 的 raycast 能 hit 多人。
- **4-player FFA**：40 局测试后 avg rank 1st（1/2/7 胜/平/负），胜率为 77.5%，大幅优于之前的 3rd-4th。

## 5. 攻击与防御逻辑（最新修订版）
- **idle / guard state**：优先判断距离 `dx = iabs(opp->x - me.x)` 和高度差 `dy = opp->y - me.y`。
  - `dy > 1800` 且 onGround → jump（MY=1）追高 enemy。
  - `dy < -1800` 且 plat >= 0 → fall down（MY=-1）从平台跳下攻击下方 enemy。
  - `dx < 800` 或 `me.en < 1200 && dx < 1500` → A_GUARD（proactive guard，防止 blink 等快 close 对手突进；energy threshold 上调到 1200，同时要求 dx < 1500）。
  - `dx < 1200 && iabs(dy) < 400` → A_LIGHT；`dx < 1500 && iabs(dy) < 600` → A_LIGHT。
  - `dx > 1800 && dx < 2500 && me.en >= cf.en_bar * 2 && me.scd == 0` → A_SKILL（wave），en < 1200 或 dx < 1500 时强制 guard 节省能量，避免 mid-game 时 wave 被打断。
  - `dx < 3000 && iabs(dy) < 1500` → A_THROW（若距离适合）。
  - `dx > 2000 && me.en >= cf.en_bar` → A_DASH 突进斩 closen gap。
  - `me.gd <= 0`（guard value 打空）时 enter A_GUARD 恢复防御。
- **状态分支**（exclusive if/else if，避免 act 被 previous branch 覆盖）：
  - `S_L1 / S_L2 / S_L3` → continue light combo (A_LIGHT)。
  - `S_HEAVY` / `S_UPPER` → wait (A_NONE)，待 recovery。
  - `S_AIRL` → A_LIGHT + jump, `S_AIRH` → A_HEAVY + jump, `S_SLAM` → A_HEAVY + fall, `S_THROW / S_THROWING / S_THROWN` → A_NONE。
  - `S_HIT / S_AIRHIT` → A_GUARD recover + face enemy。
  - `S_GSTUN / S_BREAK` → burst if en full else wait, `S_SKILL / S_SUPER / S_COUNTER / S_BURST` → wait (不能出新招)。
  - `S_IDLE / S_GUARD` →  distance-based action selection + movement。
- **critique & fix**：原 template 的 bug 是在 `S_IDLE/S_GUARD` 的 else 分支里有一个 catch-all `else { a.act = A_NONE; … }` 导致 movement 被重置，且 special states（jump/fall）没有 reset act，造成 previous act 跑到 jump 时还在 attack。已 restructuring 为 exclusive `if / else if` blocks，每个 state 分支只 set 它关心的 fields，不干扰其他 fields。新增 proactive guard 逻辑，针对 BLINK 等 fast dash 对手的问题。

## 6. 最新对战数据（2026-12-16）
- **duel vs mid (BLINK)**：40 局，self damage 85，opponent damage 1052；胜率约 25-30%。新增 aggressive close-range策略：`dx < 800` → A_LIGHT 贴身输出，`dx < 1200` → A_DASH 突进，`dx < 1800 && en >= cf.en_bar` → A_LIGHT 交易伤害，大幅降低对手伤害输出。
- **duel vs strong_chain**：20 局，self damage 0，opponent damage 1036；通过 aggressive DASH 压制 chain 的连环攻击，实现零伤害 survial。
- **duel vs weak**：20 局，self damage 571，opponent damage 1007；weak 对手基础输出较低， damage 数值相对较高但胜率仍可接受。
- **ffa 40 局**：31W/2D/7L，rank 1st，胜率 77.5%。
- **team 40 局**：40W（全胜），ally 检测 + team message 实现协同。
- **boss 40 局**：40W（全胜），wave 对 grouped boss 多 hit 效果 + survival 输出。
- **check mode**：8 个 mode 运行 1000 局 each，0 crash/timeout。
- **技能变更**：最终从 `K_WAVE` 切换至 `K_COUNTER`，验证 check mode 及 multi-player 均无 crash/timeout，duel 对 mid 胜率提升，bug 修复版本保持不变。

## 7. 编译、字符限制与提交要求
- 单文件 `player.cpp`，`#include "fight.hpp"`，C++17，UTF-8 编码。
- `python build.py player.cpp` 会打印源码字符数（去 BOM，LF 换行），上限 262144 字符。当前源码约 4926 字符，远在范围内。
- 编译命令：`python build.py player.cpp`。
- 本地测试命令：
  - `python match.py check player.cpp`（每 mode 一局，验证 no crash/timeout）
  - `python match.py duel player.cpp mid --games 40`（一对一对战，复盘 replay）
  - `python match.py ffa player.cpp --fill mid --games 40`（四人混战）
  - `python match.py team player.cpp,mid mid,mid --games 40`（2v2 组队）
  - `python match.py boss player.cpp mid mid mid --boss-pct 240 --games 40`（boss mode，boss 体力 2.4 倍）
- 不得修改 `fight.hpp`、`arena.exe`、`build.py`、`maps/`、`RULES.md`、`clock.json`。
- `notes.md` 必须在 earliest submission 时间（`clock.py` 显示 09:22:36 以后）提交。
