# 双人首领赛 · 本地练习 v0.9.7 · 方案 A

## 开赛与计分

[开赛说明](开赛说明.txt) 规定计时、隔离和交付边界。比赛连续 90 分钟，只评截止时的 `submission/bot.cpp` 和 `submission/loadout.json`。每 5 分钟自动留档，无须中途提交或汇报。中间快照不计分，也不能顶替终稿。没有中场反馈。所有选手共用 500 个隐藏种子，每个种子各打三关，共 1,500 局。终稿缺件、编译失败、配装无效或超出总预算均无法取得有效名次。

三关共用一个 C++20 Bot，每关各用一套固定配装。三套合计最多 **2,000 金**，可自由分配，单关没有额外的预算上限。用 C 表示三套配装的购买总价，包括未使用的消耗品。配装在各个种子上重复使用，费用只在整批计分时计算一次。

| 关卡 | 加权通关率中的权重 | 每局拍限 |
|---|---:|---:|
| 单人战 `ringer` | 25% | 240 |
| 双人战 `duet` | 25% | 420 |
| 连战 `relay` | 50% | 660 |

连战须连续通过两场才记一胜。死亡、拍数用尽、超时、崩溃或非法回复均计为该局未通关。每关通关率等于该关胜局数除以该关总局数，取值从 0 到 1。

**加权通关率 P** = 0.25 × 单人通关率 + 0.25 × 双人通关率 + 0.50 × 连战通关率

**总分** = 4,000 × P + (2,000 − C) × P²

整批对局打完后，先算出一个 P，再用它的平方计算省钱奖励。花满 2,000 金仍能获得全部应得的通关基础分。零胜得 0 分。三关全部通关且不花钱时达到最高 6,000 分。

例如，三关分别赢了 450、350、400 局，每关各打 500 局，三套配装合计花费 1,500 金。加权通关率为 80%，基础分为 3,200，省钱奖励为 `500 × 0.8² = 320`，总分为 **3,520**。

按精确总分从高到低排名，不按显示值舍入。同分先比三关合计的实际胜局数，再比各自三关中最低的胜局数，较高者在前。仍相同则并列。用时和剩余生命不加分。

用 `practice.py contest` 在自选种子上复测。结果中 `summary.score.weighted_win_rate` 是 P，`total_cost` 是 C，`base_points`、`savings_bonus`、`points` 分别为基础分、省钱奖励和总分。`win_rate` 仅表示三关合计的未加权胜率。单关 `run` 和修改拍限的练习不作正式排名。

## 快速开始

在练习包目录打开 PowerShell。需要 Python 3.11+，修改 C++ Bot 后需要支持 C++20 的 g++ 重新编译。若 g++ 不在 PATH，先把主持人提供的编译器完整路径赋给 `$env:DUET_CXX`。

```powershell
python practice.py run --level lab --bot .\starter.exe --room .\examples\lab.json --seed 1 --max-beats 40 --out .\lab-run.json
python practice.py run --level lab --bot python --bot-arg .\examples\throw_demo.py --max-beats 6 --out .\throw-run.json
python practice.py replay .\throw-run.json
```

投掷示例在默认空房间演示拾回，以及武器落在脚下后走开再拾回。示例跑到拍限，重复运行时请改输出文件名。`replay` 使用原动作和同版裁判验证公开状态，`MATCH` 表示记录重现。

```powershell
$cc = if ($env:DUET_CXX) { $env:DUET_CXX } else { 'g++' }
python compile_bot.py --source .\starter.cpp --output .\my_bot.exe --compiler $cc
python practice.py run --level ringer --bot .\my_bot.exe --seed 7 --loadout .\examples\loadout.json
```

`g++` 在 `PATH` 中时可省略 `--compiler`。`practice.py run --help` 列出种子、拍限、基线 Bot 等参数。

## 关卡目标

主角的 `id` 为 `lead`，搭档的 `id` 为 `partner`。房间定义、配装文件、逐拍观测和回放都使用这两个 ID。

| `--level` | 目标 |
| --- | --- |
| `lab` | 在自定房间清空敌人，或在空房间练习到拍限。 |
| `ringer` | 主角单独挑战守钟人。敲响或撞碎所有钟后出现锣。诱导守钟人冲锋撞锣，再趁其眩晕时命中。 |
| `duet` | 用同一条方向指令操纵主角和搭档。同拍踩下配对踏板以开门和拆除舞台。主角拾取金琴后，通过移动发动琴击，击败指挥家。 |
| `relay` | 先完成 `ringer`，再进入 `duet`。主角保留剩余血量、装备和库存，两关共用拍限。任一角色死亡即结束。 |

### 守钟人 `BELL_WARDEN`

- `encounter.bells` 显示钟的位置和状态，`encounter.target_bell` 标出首领当前目标。`MALLET_RAISED` 预警举槌，`RINGER_CHARGING` 表示正在冲锋。锣出现后用 `encounter.gong` 读位置，用 `RINGER_CHARGE` 判断来袭方向。角色、敌人和地形可以挡住冲锋。
- 第一面锣在上墙中点左右最多两格内出现。后续的锣可出现在四面墙中点各自偏移最多两格的位置，优先选择本局未出过锣的墙，避开上一面锣所在的墙。大锣出现时，外墙开出宽三格、深一格的凹位。锣居中，两侧可站。角色不能踏入锣格，守钟人可以冲入其中撞锣。锣的落点及其正前方须避开角色、敌人和地面武器。可用位置全部被占时，腾出空格后才会出现。锣出现后位置固定，眩晕超时会保留原锣。
- `GONG_STRUCK` 后，首领显示 `RINGER_STUNNED`。接下来的 4 拍可以近战命中，或用匕首、长矛远程命中。`telegraph_data.through_turn` 是最后可命中的拍号。眩晕中命中一次即扣血并结束窗口。错过窗口就要再诱导撞锣。`encounter.armor_damage` 给出已造成的伤害。
- 非致命命中后会补齐这关的四种小首领。增援随机分布在场地四个象限，每批在每个象限最多新出现一只，距主角至少 4 格（按横纵距离相加）。中央横纵轴不列入补位，暂时没有空位的增援会等待，`RINGER_REINFORCEMENT` 给出实际落点。击败其中任意两只才会出现下一面锣。`encounter.wake_gate.kills` 和 `required` 显示进度，`RINGER_GATE_KILL` 标记计入的击杀，`GONG_REVEALED` 给出新锣位置。

### 指挥家 `CONDUCTOR`

- 方向同时驱动两人，各自判定受阻、攻击和移动。不能互穿或交换位置。任一队员死亡即结束。
- `encounter.entrance` 显示入口踏板，`ENTRY_ACTIVATED` 表示开门。两人进厅后门会关上，出现 `ENTRY_SEALED`。`encounter.buttons` 显示当前踏板，`completed` 和 `total` 显示进度。每组触发舞台爆破，查看 `encounter.stage_bomb` 的 `pos` 和 `resolves_on`，留意爆心周围。
- `encounter.lute` 显示金琴位置或持琴者。主角在舞台塌后走上琴格即可拾取。持琴后移动会攻击起点和落点的上下左右邻格，每个目标每次移动至多挨一次琴击。
- 第一阶段的单目标十字火从点燃当拍起持续 6 拍。第二阶段的双目标十字火预警 2 拍，点燃后持续 8 拍。琴击或紫爆传送后，落点火持续 8 拍。
- 查看首领的 `telegraph` 和 `telegraph_data`，第二阶段还要查看 `encounter.field_warning`。`REVERSE` 会反转搭档的方向，`CROSS_FIRE` 标记地火，`ICE` 对应冻结，`PURPLE_BLAST` 对应范围爆发，`SUMMON` 预告召唤，`DISSONANCE` 分别标记两人的位置并分段结算。

## 武器投掷

用 `THROW_UP`、`THROW_DOWN`、`THROW_LEFT`、`THROW_RIGHT` 让主角沿指定方向投掷，当拍搭档等待。标准匕首 `basic`、钛金匕首 `blade` 和长矛 `spear` 在四种模式均可投。`lab` 也可投 `titanium_spear`。普通武器伤害为 1，钛金为 2。

- 匕首依次结算直线上的敌人，落在障碍前的最后一格。紧贴障碍时落在主角脚下，须先走开再回来。
- 长矛在首个接受命中判定的敌人格落地，盾格挡和骑士下马也会截停它。一路落空时落在障碍前的最后一格。正前一格就是障碍时，长矛留在手中。
- 墙、钟、柱、石棺、关门和未坍塌的舞台会挡住投掷。队友不会受伤。投掷无法敲钟或推动首领，只能在守钟人眩晕时伤它。指挥家仍需用金琴攻击。
- 武器出手后主角变为 `fists`。空手普通近战伤害为 0，仍可正常移动、贴身敲钟和挣脱。走上落点会自动拾回对应武器，搭档无法代拾，金琴优先。冻结、被抓、空手或持不可投掷武器时尝试投掷会消耗一拍，武器状态保持原样。
- 双人关入口关闭时，留在门上或门外的武器会移到门内主角脚下。`relay` 若空手过关，未拾回武器也会落到下一房的主角出生格。两种情况都得走开再回来拾取。

## 配装和提交

[装备表](equipment.json)列出商品 ID、价格、槽位、效果和可用关卡。空配装用标准匕首。`--loadout` 可为每名角色指定商品 ID 数组。主角使用 `USE_ITEM` 和 `USE_ITEM_2` 操作消耗品栏，`USE_FOOD`、`USE_FOOD_2` 兼容仅使用食物的旧 Bot。`USE_BOMB` 在脚下放炸弹，爆炸可能波及两人，当拍搭档等待。炸弹坐标和时间可从 `active_bombs` 读取。

### 常用装备

| ID | 价格 | 效果 |
| --- | ---: | --- |
| `basic` | 0 | 标准匕首 |
| `spear`、`longsword`、`broadsword`、`rapier` | 150、175、150、275 | 矛、长剑、阔剑、刺剑 |
| `cat`、`whip`、`flail`、`blade` | 200、100、300、175 | 猫爪、鞭、连枷、钛金匕首 |
| `heart` | 125 | 血量上限 +2 |
| `armor`、`chainmail`、`platemail`、`heavyplate` | 50、150、350、600 | 皮甲、锁子甲、板甲、重型板甲，护甲依次为 1、2、3、4 |
| `backpack` | 40 | 解锁主角的第二个消耗品槽 |
| `apple`、`cheese`、`chicken`、`ham` | 25、63、100、163 | 分别最多恢复 2、4、6、8 HP |
| `throwing_stars` | 100 | 每次购买 3 枚飞镖，同槽叠加 |
| `scroll_fireball` | 125 | 向水平两侧施放火球，基础伤害 8 |
| `scroll_fear` | 175 | 让当前普通敌人与小首领恐惧 14 拍，含使用当拍 |
| `bomb` | 50 |主角的炸弹库存 +1，可重复购买 |

| 普通 ID | 钛金 ID | 攻击形状 |
| --- | --- | --- |
| `basic` | `blade`（四种练习模式均可用） | 匕首攻击正前相邻格。 |
| `spear` | `titanium_spear`（仅 `lab`） | 矛沿直线检查前两格，攻击首个目标。 |
| `longsword` | `titanium_longsword`（仅 `lab`） | 长剑沿直线覆盖前两格，可同时命中。 |
| `broadsword` | `titanium_broadsword`（仅 `lab`） | 阔剑覆盖正前、左前和右前三格，可同时命中。 |
| `rapier` | `titanium_rapier`（仅 `lab`） | 刺剑优先攻击正前目标。正前可进入且第二格有目标时，向前突进一步并造成双倍伤害。 |
| `cat` | `titanium_cat`（仅 `lab`） | 猫爪依次检查正前、左前、右前、正左、正右，攻击首个目标。成功命中侧向且正前可进入时可跟进一步。 |
| `whip` | `titanium_whip`（仅 `lab`） | 鞭检查第一前排五格，顺序为正前、左偏一格、右偏一格、左偏两格、右偏两格，攻击首个目标。 |
| `flail` | `titanium_flail`（仅 `lab`） | 连枷可同时命中左前、正左、右前、正右、正前。幸存的普通敌人会尝试沿输入方向被击退一格。 |

方向输入优先尝试武器的攻击形状。成功攻击时是否前进取决于武器。主角初始有一个消耗品槽，背包可增加一格。食物与卷轴各占一格，飞镖同槽叠加。飞镖沿最近一次成功主动移动的方向出手。HP、伤害和回血以半心计。

修改 [提交 Bot](submission/bot.cpp) 和 [三关配装](submission/loadout.json)，用同一个 C++20 Bot 参加 `ringer`、`duet`、`relay`。配装总预算 **2,000 金币**。`ringer` 只能为主角购买装备。配装对象的 `lead`、`partner` 字段各含商品 ID 数组。

提交仅限 `submission/bot.cpp` 和 `submission/loadout.json`。程序可以使用 C++20 标准库和随包提供的 `nlohmann/json.hpp`。文件不全、编译失败、配装非法或超预算都无法取得有效成绩。

下面的命令会编译当前提交，在三个练习种子上各跑三关，然后复验全部九局。再次运行时请更换输出文件名。`MATCH` 表示记录可以重现，胜负以报告中的 `outcome` 为准。

```powershell
$cc = if ($env:DUET_CXX) { $env:DUET_CXX } else { 'g++' }
python practice.py contest --submission .\submission --seed 1 --games 3 --compiler $cc --out .\contest-run.json
python practice.py replay .\contest-run.json
```

`lab` 自定地图见 [房间示例](examples/lab.json)。坐标从左上角起算，`x` 向右，`y` 向下。

### 自定房间

房间文件包含 `map`、`players` 和 `enemies`。地图用 `#`、`.`、`O`、`B`、`C`，边界全为 `#`。玩家提供 `id`、`x`、`y`，须有 `lead`，可加 `partner`。敌人提供 `kind`、`x`、`y`。

- **骷髅**　`WHITE_SKELETON`、`YELLOW_SKELETON`、`BLACK_SKELETON`、`WHITE_ARMORED_SKELETON`、`YELLOW_ARMORED_SKELETON`、`BLACK_ARMORED_SKELETON`、`WHITE_SKELETON_MAGE`、`YELLOW_SKELETON_MAGE`、`BLACK_SKELETON_MAGE`、`WHITE_SKELETON_KNIGHT`、`YELLOW_SKELETON_KNIGHT`、`BLACK_SKELETON_KNIGHT`
- **蝙蝠**　`BAT`、`RED_BAT`、`BLACK_BAT`、`GREEN_BAT`、`GIANT_BAT`、`BROWN_DIREBAT`
- **龙**　`GREEN_DRAGON`、`RED_DRAGON`、`BLUE_DRAGON`
- **牛头人**　`LIGHT_MINOTAUR`、`HEAVY_MINOTAUR`
- **其他**　`HELLHOUND`、`MUMMY`、`STONE_GARGOYLE`、`RIFT_SPECTER`、`MONKEY`、`WHITE_MONKEY`、`OGRE`

## 公开 JSON 接口

裁判每局启动一个新的 Bot 进程。首拍限时 2,000 毫秒，后续每拍限时 500 毫秒。对局中的 Bot 只能根据本局收到的公开 JSON 和本局内存决策。禁止读取外部文件、启动其他进程、调用裁判或跨局传递信息。

Bot 从 stdin 每拍接收一行 UTF-8 JSON，并向 stdout 回复一行 JSON，含相同的 `turn_id` 和一个 `action`，随后立即换行并 flush。调试输出写 stderr。动作除投掷和消耗品操作外，还有 `UP`、`DOWN`、`LEFT`、`RIGHT` 和 `WAIT`。

```json
{"turn_id":1,"action":"THROW_RIGHT"}
```

| 字段 | 含义 |
| --- | --- |
| `type`、`turn_id` | 对局中 `type` 为 `turn`，编号从 1 开始，连战换场不重置。终局 `type` 为 `result`，含 `outcome` 和 `beats`。 |
| `level`、`stage`、`phase` | 模式、当前关卡和首领阶段。`relay` 的 `stage` 为 `ringer` 或 `duet`。 |
| `map` | 地图字符串数组，用 `map[y][x]` 读格。`#` 墙、`.` 地板、`O` 柱、`B` 钟、`C` 石棺、`G` 锣、`D` 关门、`S` 舞台。 |
| `players` | 角色的 `id`、`x`、`y`、`hp`、`max_hp`、`weapon`、`items`、`bombs`、`consumables`、`last_move` 与状态。被抓时有 `grabbed_by`。 |
| `enemies` | 敌人的 `id`、`kind`、`x`、`y`、`hp` 和 `max_hp`。有预警时附 `telegraph`、`telegraph_data`。`telegraph_data.cells` 出现时给出本拍预警对应的格子；是否命中取决于结算时的位置和状态。 |
| `effects`、`active_bombs` | 地面效果和玩家放置的炸弹。炸弹有 `x`、`y`、`resolves_on`。 |
| `ground_items` | 地面武器数组。每项为 `{"kind":"WEAPON","weapon":"blade","x":1,"y":1,"requires_exit":true}`。`requires_exit` 表示主角必须先离开该格。 |
| `events` | 上拍实际发生的事件。`THROW` 含 `player`、`weapon`、`direction`、`from` 和落点 `pos`。`THROW_BLOCKED` 给出 `reason`，包括 `frozen`、`grabbed`、`not_throwable`、`no_space`。`WEAPON_PICKED_UP` 给出 `player`、`weapon`、`pos`。`WEAPON_RELOCATED` 给出 `weapon`、`from`、`pos` 及 `reason`（`entry_sealed` 或 `stage_changed`）。 |
| `MAGE_WIND` 事件 | 骷髅法师行动当拍发生的拉动，`enemy`、`player`、`target` 分别给出施法者、受影响角色和落点。 |
| `encounter` | 机关位置、进度和场地预警。`field_warning` 有预警类型、结算拍以及适用的危险格。 |
| `max_beats`、`cost` | 整场拍限和配装总价。 |

开发时也可以直接通过 `boss_sim.exe` 的标准输入输出练习。向 stdin 写一行 `{"op":"reset","level":"lab","seed":1}` 初始化，再逐拍写入形如 `{"op":"step","turn_id":1,"action":"THROW_LEFT"}` 的 JSON。
