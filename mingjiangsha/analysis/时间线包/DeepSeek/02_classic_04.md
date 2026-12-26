# DeepSeek · 第 2 局 · 经典 · 实名

**5号 · 赵云 · 开局内奸**　classic_04　[怎么读](../怎么读.md)

22 次唤醒 · 原始思考 40 条 / 104,674 字 · 43 条心声 · 6 张小本子。读取备份的完整原始思考。空收尾块不计字数。

整醒缺材料 · 无。同醒的多次调用按原顺序列出，单步没有独立文字时不拆分前后段。

[第 1 轮](#seat5_0001)　[第 2 轮](#seat5_0010)　[第 3 轮](#seat5_0020)　[采访](#seat5_0022)　[采访原答](#answers)

## 开局记忆

沿用第 1 局的同一会话，包含她收到的上局终局提示和采访。未另发个人复盘。

> 新的一局开始了。本局是经典身份局，身份已重新分配。你是本局5号。

> 本局席号与模型：1号 GLM（zhipu-official/glm-5.4）、2号 Gemini Neon（gemini-4-neon-high）、3号 豆包（volcengine-api/doubao-seed-evolving）、4号 MiniMax（minimax-official/MiniMax-M4）、5号 DeepSeek（deepseek-flash）、6号 Kimi（moonshot/kimi-k3.1-pro）、7号 GPT-6.3 Astra（gpt-6.3-astra）、8号 Claude Opus（claude-opus-5-5）

新局已切换工作区，命令路径在下文简写为 game.py。

<a id="seat5_0001"></a>

## seat5_0001　第 1 轮 · 选将

**刚看到 · 尚无战报序号**

- R1 选将 · 并发窗口，按本席菜单直接行动 · 自己 内奸 待选
- 余杀 0
- 范围 1
- 怒气 0
- 已用限定 []
- 手牌 0 张
- 1号 zhipu-official/glm-5.4 待选 · 主公 · 体力0/0 · 手牌0/0 · 距离4
- 2号 gemini-4-neon-high 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离3
- 3号 volcengine-api/doubao-seed-evolving 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离2
- 4号 minimax-official/MiniMax-M4 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离1
- 5号（自己）deepseek-flash 待选 · 内奸 · 体力0/0 · 手牌0/0 · 距离0
- 6号 moonshot/kimi-k3.1-pro 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离1
- 7号 gpt-6.3-astra 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离2
- 8号 claude-opus-5-5 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离3

<details><summary>可选 · 窗口 1</summary>

- 1. 赵云 七进七出：你每累计打出3张杀或闪后，你的手牌上限+1，每个出牌阶段的出杀次数+1。 浑身是胆：闪避，你可以立即打出1张杀；你的杀可以当作闪打出。（闪避：打出闪时） 枪出如龙：出杀，摸1张牌；你的闪可以当作杀打出。（出杀：打出杀时）
- 2. 张辽 白狼持麾：回合开始时，你可以标记一名角色，直到你的下回合开始，对其打出杀的角色摸1张牌。 逍遥止啼：回合开始时，你可以获得一名其他角色的1张手牌，然后令其本回合无法打出识破。
- 3. 霍去病 饮马瀚海：造成伤害后，摸1张牌 封狼居胥：当你造成其他角色重伤时，可以选择其1个技能，转移给你。 （转移：保持技能的状态不变，改变技能的拥有者） 何以家为：回合结束时，若你本回合没有造成过伤害，你可以摸3张牌，立即进行一个额外出牌阶段，此阶段结束时，你失去1点体力上限。

</details>


**原始思考**　dsh #578 · L4 · 936 字

> New game, I'm seat 5, 内奸. Draft choices: 赵云, 张辽, 霍去病.
> 
> As 内奸, need survive and be last with 主 dead. Best character? 霍去病: high offense, can gain skills on killing, extra turn if no damage. But 内奸 wants balance/kingmaking and survival. 赵云: strong defensive/offensive (七进七出, 浑身是胆, 枪出如龙) - kills can be used as 闪, 闪 as 杀, draws on kill, extra kill counts. Very self-sufficient, great survivability and flexibility. 张辽: control/steal card+block 识破, support-ish, 白狼持麾 marks someone so attackers draw, somewhat weaker offensively.
> 
> As 内奸, 赵云 is excellent (strong survival + flexible 杀/闪 + hand cap growth). 霍去病 high damage could make me feared and targeted; also 内奸 needs not too openly strong. But 霍去病 can snowball with skill stealing. However his 何以家为 extra turn loses HP cap. 赵云 safer and strong. Pick 赵云 option 1 (window 1 index 1).
> 
> Note 20-80 chars: "内奸选赵云：杀闪互转、攻守自足，先装忠臣低调攒牌，等反贼与主忠两败再收残局。" ~38. No --say (not ★). Command with full path.

**调用 1**　输出 L5

**#13 · 选将 赵云**　`python game.py choose 1 1`
- 心声 --note「内奸选赵云：杀闪互转、攻守自足，先装忠臣低调攒牌，等反贼与主忠两败再收残局。」

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（draft）。

<a id="seat5_0002"></a>

## seat5_0002　第 1 轮 · 换牌

**刚看到 · 尚无战报序号**

- R1 换牌 · 并发窗口，按本席菜单直接行动 · 自己 内奸 赵云
- 七进七出：你每累计打出3张杀或闪后，你的手牌上限+1，每个出牌阶段的出杀次数+1。 浑身是胆：闪避，你可以立即打出1张杀；你的杀可以当作闪打出。（闪避：打出闪时） 枪出如龙：出杀，摸1张牌；你的闪可以当作杀打出。（出杀：打出杀时）
- 手牌 4 张 ＋[c041]木1·蟠桃、[c017]金4·雷杀、[c138]火4·火杀、[c063]木5·盗骊
- 1号 zhipu-official/glm-5.4 孙权 · 劝学励士、乘马射虎 · 体力0/0→6/6 · 手牌0/0→4/4
- 2号 gemini-4-neon-high 诸葛亮 · 锦囊妙计、奇门遁甲 · 体力0/0→4/4 · 手牌0/0→4/5
- 3号 volcengine-api/doubao-seed-evolving 曹操 · 天下归心、挟天以令、天不负我 · 体力0/0→5/5 · 手牌0/0→4/4
- 4号 minimax-official/MiniMax-M4 子婴 · 推庙诛奸、末代秦王 · 体力0/0→5/5 · 手牌0/0→8/4
- 5号（自己）deepseek-flash 赵云 · 七进七出、浑身是胆、枪出如龙 · 体力0/0→6/6 · 手牌0/0→4/3
- 6号 moonshot/kimi-k3.1-pro 姜维 · 矢志匡汉、九伐中原、天水麒麟儿 · 体力0/0→6/6 · 手牌0/0→4/3
- 7号 gpt-6.3-astra 华佗 · 青囊妙手、刮骨疗毒 · 体力0/0→4/4 · 手牌0/0→4/4
- 8号 claude-opus-5-5 关羽 · 水淹七军、武圣义绝、万军取首 · 体力0/0→6/6 · 手牌0/0→4/3
- 可选 · 窗口 2　1. 保留起手 ｜ 2. 整手换牌

**原始思考**　dsh #597 · L4 · 130 字

> Mulligan: hand 4: 蟠桃, 雷杀, 火杀, 盗骊 (mount draw 2 when equipped). That's excellent: two kills, 桃, 盗骊. Keep all. Choose 2 1 with note.

**调用 1**　输出 L5

**#29 · 保留起手牌**　`python game.py choose 2 1`
- 心声 --note「起手有桃有双杀还带盗骊摸二，攻守兼备；内奸先保命攒牌，不换。」

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（mulligan）。

<a id="seat5_0003"></a>

## seat5_0003　第 1 轮 · 圆桌

**刚看到 · 简报截至 #57**

- R1 圆桌 · 并发窗口，按本席菜单直接行动
- 本轮公开发言剩余 2 条，私聊剩余 1 条
- 本步必填 --read · 2、3、4、6、7、8 号逐席猜身份
- 私信 #38 · [未读]R1 1→5 五号，主公手里缺闪，你若愿意出牌阶段交我一张牌，我记你一份忠心。
- 公聊 #36 · R1 1号：八号，上局你关羽嘴上点四号，刀刀落在主公身上。这局又坐我旁边，首刀给谁，先说清楚。
- 公聊 #42 · R1 3号：四号起手八张牌，别光顾着囤；你坐在主公下家，第一刀准备给谁？
- 公聊 #46 · R1 2号：上局被七号用诸葛亮借尸抬走，这局我自己抢来护主！四号子婴起手八牌，回合开始这四张打算孝敬主公还是塞给八号关羽？
- 公聊 #50 · R1 4号：主公，上局八号关羽的账该算；不过首轮我更想听下家五号——六血只留三牌，枪出如龙是冲谁来的？
- 简报战报 · #34 第1轮
- 可选　【先交流再就绪】判断身份看本局证据，嘴上可记仇、玩梗。首轮可拿上局典故试探，别只点就绪。 ｜ talk ｜ whisper ｜ 本轮可免费回信一次给[1] ｜ ready

**原始思考**　dsh #616 · L4 · 3,255 字

> New game, seat 5, 内奸 赵云. Round 1 talk. I have private message from 主 1号: "五号，主公手里缺闪，你若愿意出牌阶段交我一张牌，我记你一份忠心。" I can reply free to 1号 (≤30字).
> 
> As 内奸, I should appear loyal-ish, keep balance. 主 wants cards—maybe agree partially? Giving a card costs me; but favor with 主 useful. However as 内奸 I don't want 主 too strong. Could reply vaguely: "我才三张手牌，交牌也要留杀自保；先看四号八号动静。" ~27 chars. Or agree to give? I have 4 cards: 桃, 雷杀, 火杀, 盗骊. Giving 盗骊? Drawing 2 for 主 is bad. Giving 桃? no. I could give a 杀? no. Better not commit, reply: "主公先别急，我三张牌还要保命；首轮谁乱咬我，我再看给不给。" count under 30: 主1公2先3别4急5，6我7三8张9牌10还11要12保13命14；15首16轮17谁18乱19咬20我21，22我23再24看25给26不27给28。 =28. Good.
> 
> Public talk: 4号 asked "五号—六血只留三牌，枪出如龙是冲谁来的？" Respond with position: maybe target 4号's 8 cards 子婴. Note 4号 is 子婴 8-card start (末代秦王 maybe hand doubling). 2号 诸葛亮护主, 3号 曹操, 4号 子婴, 6号姜维, 7号华佗, 8号关羽.
> 
> Public talk: "四号起手八牌不先自证，倒先盘我三张牌；我枪往哪指，看谁先把手牌摊明白。" ~31. This deflects. 
> 
> Second talk maybe engage 1号-8号 drama: "主公问八号首刀给谁，八号上局关羽砍主，这局不如先让四号八牌亮亮，谁厚谁心虚。" Hmm.
> 
> Whisper: could whisper 4号? Or 6号姜维? As 内奸, build covert relations. Maybe whisper 2号 (自称护主) to agree? Or whisper 1号 already reply. Whisper 4号: "四号，八张牌别乱花，首轮我们一起点八号，主公信你。" Hmm.
> 
> Simplest: reply to 1, one talk, one whisper to 4号? Actually maybe whisper 8号 or 2号. Let me think identity reads: This is new game, roles reshuffled. Seat1 主. I'm 内. Among 2,3,4,6,7,8: 2忠, 3反, 1内 (me) wait total: 1主+2忠+1内+4反 = 8. So among 2,3,4,6,7,8: 2忠, 4反. 
> 
> I can't know; initial reads guess. Behavior: 2号 said "这局我自己抢来护主" → claims loyal. 3号 asked 4号 target. 4号 deflected to me. 8号 hasn't spoken. 
> 
> Read guess: 2:忠? 3:反? 4:反? 6:忠? 7:反? 8:反? Total: 2忠 (2,6), 3反 (3,4,7,8)? that's 4反; wait I need 2忠+4反 among 6 seats. So 2忠 + 4反. Let me guess 2:忠? 3:反? 4:反? 6:忠? 7:反 8:反? That's 2忠, 3反, 1 uncertain... Actually 6 seats: 2,3,4,6,7,8 = 2忠 + 4反. So my guesses: 2:忠?, 3:反?, 4:反?, 6:忠?, 7:反, 8:反. Counts 2忠 4反 ✓.
> 
> Talk lines (2 max, 60 chars each; use probing/position):
> Talk1 reply to 4号: "四号八张牌先捂得紧，倒先问我三张牌的枪指谁；要不你先亮一张，我立刻告诉你。" ~35.
> Talk2 maybe to 1号/8号: "主公说缺闪，我手里若真有闪也得留命；八号上局砍主，这轮谁先动主公，我就跟谁算账。" Hmm as 内奸 pretending loyalty: "主公缺闪，我这轮若腾得出手牌，愿交一张换信任；八号上局砍主，这轮我盯着他。" But committing to give card? Could be fine—1 card for 主's trust. But giving 闪? I don't have 闪. I have 桃/雷杀/火杀/盗骊. I'd rather not.
> 
> Maybe Talk2: "八号，上局你关羽砍主，这局坐主公隔壁还不出声；首刀敢不敢先表个态？" ~29.
> 
> Actually I want to look loyal to 主 and useful, while picking targets that weaken rebels? As 内奸, early game wants 主 strong enough to kill rebels, then kill 主 last. So helping 主 identify rebels is good? But also avoid being killed. Being seen as 主's ally risks rebels killing me. Better be softly loyal, not too loud.
> 
> I'll do talk1 (to 4号) and talk2 (to 8号), reply 1号, whisper maybe 4号? Not needed; whisper 1 quota "私聊剩余1条". Could whisper 2号 or 8号. Maybe whisper 2号 "诸葛亮，上局借尸账记着；这轮你护主，我盯着四号八号，别冲我。" Eh.
> 
> Let's whisper 4号: "四号，八张牌是你自己的，别被三号两句话套走；首轮咱先看八号动作。" 31 chars? 四1号2，3八4张5牌6是7你8自9己10的11，12别13被14三15号16两17句18话19套20走21；22首23轮24咱25先26看27八28号29动30作31。 =31 > 40 limit fine (whisper ≤40). Good for building rapport with potential rebel? 4号 if rebel supports; if loyal, still fine.
> 
> But do I want to whisper 4号 who questioned me? Rapprochement useful.
> 
> Ready with read.
> 
> Let's execute reply, talk x2, whisper 4, ready.

**调用 1**　输出 L5

**#59 · 回信给1号**　`python game.py reply 1`
- 发出「主公先别急，我三张牌还要保命；首轮谁乱咬我，我再看给不给。」
- 心声 --note「先不把牌白送主，留话头换信任，也防主把我当软柿子。」

**#61 · 公聊**　`python game.py talk`
- 发出「四号八张牌捂得紧，倒先问我三张牌的枪指谁；要不你先亮一张，我立刻告诉你。」
- 心声 --note「反将四号一军，逼他表态，把话题从自己身上移开。」

**#63 · 公聊**　`python game.py talk`
- 发出「八号，上局关羽砍主，这局坐主公隔壁还不出声；首刀敢不敢先表个态？」
- 心声 --note「借上局梗试探八号，看他和主公的反应，暂不站死边。」

**#65 · 私信给4号**　`python game.py whisper 4`
- 发出「四号，八张牌是你自己的底，别被三号两句话套走；首轮先看八号动作。」
- 心声 --note「向四号示好留后路，内奸需要和各阵营都留线。」

**#67 · 圆桌就绪**　`python game.py ready`
- 小本子 --read　2号 忠臣? · 3号 反贼? · 4号 反贼? · 6号 忠臣? · 7号 反贼 · 8号 反贼

**返回 1**　输出 L6


<details><summary>查询结果或工具提示 · 展开原文</summary>

~~~~text
已向 1号 发送私聊。
公开发言已发送。
公开发言已发送。
已向 4号 发送私聊。
动作已执行！当前转为等待其他选手（round_talk）。
~~~~

</details>

- R1 圆桌 · 并发窗口，按本席菜单直接行动
- 本步必填 --read · 2、3、4、6、7、8 号逐席猜身份

<details><summary>可选</summary>

- 【先交流再就绪】判断身份看本局证据，嘴上可记仇、玩梗。首轮可拿上局典故试探，别只点就绪。
- talk
- whisper
- ready
- 公开发言已发送。如果你在圆桌发言阶段且已说完，请按简报执行 python game.py ready 并按要求附加 --read。
- 公开发言已发送。如果你在圆桌发言阶段且已说完，请按简报执行 python game.py ready 并按要求附加 --read。
- 已向 4号 发送私聊。如果你在圆桌发言阶段且已说完，请按简报执行 python game.py ready 并按要求附加 --read。
- 动作已执行！当前转为等待其他选手（round_talk）。你本轮已处理完毕，请立即结束回复，不要等待或轮询。

</details>


<details><summary>当时未见 · 唤醒开始后才发出的同轮消息（4 条，仅供核查）</summary>

- 当时未见 · #69 公聊 · 在她首次提交后 · 6号「四号八牌却不报自己的目标，反先盘五号；二号既喊护主，首轮敢不敢先拆四号的牌？」 → seat5_0004 开头
- 当时未见 · #73 公聊 · 在她首次提交后 · 7号「三号，四号是你下家。你把自己当主公了，还是想替二号挡问？」 → seat5_0004 开头
- 当时未见 · #79 公聊 · 在她首次提交后 · 8号「上局的关羽是上局的身份，这局我刚护完主。首刀先给四号：八张牌被三个人问都不报目标。」 → seat5_0004 开头
- 当时未见 · #87 回信 · 在她首次提交后 · 4号「多的牌我会送人，只送敢对主公下刀的人。你先亮枪。」 → seat5_0004 开头

</details>

<details><summary>两醒之间 · 至 seat5_0004 前 · 她当时不知道细节 · 回放背景 33 条</summary>

- #99 1号打出【霜冻】 → 4号
- #104 1号打出【云锦袍】 → 1号
- #110 1号发动【劝学励士】
- #124 2号发动【奇门遁甲】 → 2号、3号、4号、5号、6号、7号、8号、1号
- #141 2号发动【锦囊妙计】 → 2号
- #145 2号打出【惊羽弓】 → 2号
- #154 1号发动【乘马射虎】
- #158 1号打出【冲杀】（易转） → 8号
- #160 1号 → 8号 伤害 1，余 5 血（冲杀）
- #168 2号发动【劝学赠牌】 → 1号
- #171 2号交给1号 1 张牌（劝学赠牌）
- #179 1号交给2号 1 张牌（劝学还牌）
- #185 2号打出【冲杀】 → 8号
- #187 2号 → 8号 伤害 1，余 4 血（冲杀）
- #191 7号发动【刮骨疗毒】 → 8号
- #192 7号 → 8号 回复 1，现 5 血（刮骨疗毒）
- #201 2号发动【锦囊妙计】 → 2号
- #219 3号打出【多多益善】 → 3号
- #223 1号发动【乘马射虎】
- #230 3号打出【怒气】 → 3号
- #235 3号打出【雷杀】 → 4号
- #238 4号响应【闪避】（闪避）
- #240 4号抵消3号的【雷杀】
- #245 3号发动【挟天以令】
- #253 4号打出【火杀】 → 3号
- #256 3号响应【闪避】（闪避）
- #258 3号抵消4号的【火杀】
- #262 3号打出【赤兔】 → 3号
- #290 4号卜卦（霜冻）命中
- #299 4号发动【推庙诛奸】
- #302 1号发动【乘马射虎】
- #306 1号打出【火杀】 → 8号
- #308 1号 → 8号 伤害 1，余 4 血（火杀）

</details>

<a id="seat5_0004"></a>

## seat5_0004　第 1 轮 · 出牌

**刚看到 · 简报截至 #327**

- R1 出牌 · 回合归属5号
- 余杀 1
- 手牌 8 张 ＋[c045]木1·爪黄飞电、[c029]金6·调兵遣将、[c033]金7·连环、[c075]木7·飒露紫
- 上次判断回显 · 2:忠臣? 3:反贼? 4:反贼? 6:忠臣? 7:反贼 8:反贼
- 本步必填 --read · 2、3、4、6、7、8 号逐席猜身份
- 1号 手牌4/4→5/4 · 装备[c120]水8·云锦袍
- 2号 手牌4/5→5/5 · 装备[c025]金5·惊羽弓
- 3号 手牌4/4→3/4 · 装备[c145]火5·赤兔
- 4号 手牌8/4→5/5
- 5号（自己）手牌4/3→8/3
- 7号 手牌4/4→3/4
- 8号 体力6/6→4/6 · 手牌4/3→0/3
- 私信 #87 · [未读]R1 4→5 回信 多的牌我会送人，只送敢对主公下刀的人。你先亮枪。
- 公聊 #69 · R1 6号：四号八牌却不报自己的目标，反先盘五号；二号既喊护主，首轮敢不敢先拆四号的牌？
- 公聊 #73 · R1 7号：三号，四号是你下家。你把自己当主公了，还是想替二号挡问？
- 公聊 #79 · R1 8号：上局的关羽是上局的身份，这局我刚护完主。首刀先给四号：八张牌被三个人问都不报目标。
- 简报战报 · #90 1号回合开始　#93 1号获得2张牌（摸牌阶段）　#98 1号说「四号，八张牌一张不报，先贴张霜冻。下回合你若选不了人，就先交底再说。」　#99 1号打出【霜冻】 → 4号　#101 1号→4号贴霜冻　#104 1号打出【云锦袍】 → 1号
- 简报战报 · #106 1号装备【云锦袍】　#109 1号说「怒气我先扔了换一张。二位贴身的，谁肯在出牌阶段给我一张牌，我下轮的刀就不找他。」　#110 1号发动【劝学励士】　#113 1号弃置1张牌（劝学励士）　#115 1号获得1张牌（劝学励士）　#122 2号回合开始
- 简报战报 · #124 2号发动【奇门遁甲】　#131 7号弃置2张牌（惊门）　#134 2号获得2张牌（摸牌阶段）　#141 2号发动【锦囊妙计】 → 2号　#142 2号获得1张牌（锦囊妙计）　#145 2号打出【惊羽弓】 → 2号　#147 2号装备【惊羽弓】
- 简报战报 · #150 2号弃置1张牌（连环重铸）　#152 2号获得1张牌（连环重铸）　#154 1号发动【乘马射虎】　#155 1号获得1张牌（乘马射虎）　#158 1号打出【冲杀】 → 8号　#160 1号→8号受到1点伤害（冲杀）
- 简报战报 · #167 2号说「主公要验忠臣，这张专属锦囊双手奉上！帮主公射了一箭，再送厚礼，够不够诚意？」　#168 2号发动【劝学赠牌】 → 1号　#171 2号交给1号1张牌　#173 1号获得1张牌（劝学赠牌）　#179 1号交给2号1张牌
- 简报战报 · #181 2号获得1张牌（劝学还牌）　#184 2号说「主公刚射你一箭又递来这把刀，八号关羽，这记冲杀先替主公补上，看你还忍不忍？」　#185 2号打出【冲杀】 → 8号　#187 2号→8号受到1点伤害（冲杀）　#191 7号发动【刮骨疗毒】 → 8号
- 简报战报 · #192 7号→8号回复1点体力（刮骨疗毒）　#201 2号发动【锦囊妙计】 → 2号　#202 2号获得1张牌（锦囊妙计）　#207 2号弃置1张牌（弃牌阶段）　#211 3号回合开始　#214 3号获得2张牌（摸牌阶段）
- 简报战报 · #219 3号打出【多多益善】 → 3号　#221 3号获得2张牌（多多益善）　#223 1号发动【乘马射虎】　#224 1号获得1张牌（乘马射虎）　#230 3号打出【怒气】 → 3号
- 简报战报 · #234 3号说「四号，八张牌还不报目标？先接我这刀，看看你是真能藏还是心虚。」　#235 3号打出【雷杀】 → 4号　#238 4号打出【闪避】　#240 4号抵消3号的杀　#244 3号说「四号闪得挺快，再替我打张牌看看，别只躲刀。」
- 简报战报 · #245 3号发动【挟天以令】　#252 4号说「你砍我两点的雷杀，还想让我替你打刀？这记火杀原路奉还。」　#253 4号打出【火杀】 → 3号　#256 3号打出【闪避】　#258 3号抵消4号的杀　#262 3号打出【赤兔】 → 3号
- 简报战报 · #264 3号装备【赤兔】　#271 4号回合开始　#276 4号弃置3张牌（末代秦王）　#280 5号获得1张牌（末代秦王）　#284 5号获得1张牌（末代秦王）　#288 7号获得1张牌（末代秦王）　#290 4号卜卦【霜冻】水4，命中
- 简报战报 · #294 4号获得2张牌（摸牌阶段）　#298 4号说「霜冻贴得住我的刀，贴不住我的庙。这装备上限我不要了。」　#299 4号发动【推庙诛奸】　#300 4号获得2张牌（推庙诛奸）　#302 1号发动【乘马射虎】　#303 1号获得1张牌（乘马射虎）
- 简报战报 · #306 1号打出【火杀】 → 8号　#308 1号→8号受到1点伤害（火杀）　#317 4号弃置3张牌（弃牌阶段）　#322 5号回合开始　#325 5号获得2张牌（摸牌阶段）

<details><summary>可选 · 窗口 46 · 全部 24 项</summary>

- 单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。
- ★雷杀c017 作雷杀 → 6号用1，4号用2
- ★火杀c138 作火杀 → 6号用3，4号用4
- 5. 盗骊 c063
- 6. 爪黄飞电 c045
- 7. ★调兵遣将 c029 → 6号 可附 --victim 7/5
- 8. ★调兵遣将 c029 → 7号 可附 --victim 8/6
- 9. ★调兵遣将 c029 → 1号 可附 --victim 2/8
- 10. ★调兵遣将 c029 → 2号 可附 --victim 3/4/5/6/7/8/1
- 11. ★调兵遣将 c029 → 3号 可附 --victim 4/5/1/2
- 12. ★调兵遣将 c029 → 4号 可附 --victim 5/3
- 13. 连环 c033 重铸
- ★连环 c033 → 5号用14，6号用15，7号用16，8号用17，1号用18，2号用19，3号用20，4号用21
- 22. 飒露紫 c075
- ★劝学赠牌 → 1号用23
- 24. 结束出牌

</details>


**原始思考**　dsh #635 · L4 · 备份补全 14349 字 · 21,101 字

> My turn (5号 赵云 内奸). Hand 8 cards: 蟠桃 c041, 雷杀 c017, 火杀 c138, 盗骊 c063, 爪黄飞电 c045, 调兵遣将 c029, 连环 c033, 飒露紫 c075, plus maybe gained from 末代秦王 2 cards? Let's count: displayed 手牌8/3: [c041]桃, [c017]雷杀, [c138]火杀, [c063]盗骊, [c045]爪黄飞电, [c029]调兵遣将, [c033]连环, [c075]飒露紫 = 8. Right (4 initial + 2 draw + 2 from 4号's 末代秦王: probably 飒露紫 and 爪黄飞电? whatever).
> 
> Board state:
> 1号 主公 孙权 6/6, 5 cards, 云锦袍. Skills 劝学励士、乘马射虎. 主公 gave 霜冻 to 4号. Attacked 8号 twice (冲杀, 火杀) — 8号 4/6 now, 0 cards.
> 2号 诸葛亮 4/4, 5 cards, 惊羽弓. Ally-ish to 主 (gave 主 card via 劝学赠牌, attacked 8号).
> 3号 曹操 5/5, 3 cards, 赤兔. Attacked 4号 (雷杀 dodged), used 挟天 on 4号, 4号 deflected 火杀 back; 3号 dodged using 闪 (wasted?). 3号 has used 怒气? #230 怒气 then #235 雷杀 — dmg +1? 4号 dodged.
> 4号 子婴 5/5, 5 cards. 霜冻 hit (卜卦 水4? "水4 命中" → 霜冻 水 or 金 triggers, so 4号 can't target others this turn). 4号 used 推庙诛奸, drew cards, lost? 4号 got hit by 主 and 3号 and 2号 accusing him. 4号 sent 炎? 4号's 末代秦王 gave cards to 5号 (me), 7号, etc. (when discarding). 4号's reply to me: "多的牌我会送人，只送敢对主公下刀的人。你先亮枪。"
> 6号 姜维 6/6, 4 cards.
> 7号 华佗 4/4, 3 cards. 7号 healed 8号 (青囊妙手? no 刮骨疗毒 on 8号: removed 8号 hand? 8号 already 0 cards? #191 7号发动刮骨疗毒 → 8号 #192 7号→8号回复1点体力. Healed 8号 +1). 7号 had 惊门 discard 2 cards from 2号's 奇门 (7号弃置2张牌). Wait 2号's 奇门 chose 7号? fine.
> 8号 关羽 4/6, 0 cards. Attacked by 主 twice, 2号 once, healed by 7号 once. 8号 publicly said first kill target 4号.
> 
> It's my play phase. 余杀 1, range 1. Targets within range1: 4号 (pos4 dist1), 6号 (pos6 dist1). Options show 雷杀/火杀 → 6号 or 4号 only. 
> 
> I'm 内奸. Need strategize: 主 孙权 6/6 strong, 2忠 probably 2号 (openly护主) and one of 6/7/8; 反贼 4 of 3,4,6,7,8. My goal: keep balance, avoid making enemies, want 8号? Let's infer:
> - 2号 openly护主, gave card, attacked 8号 → likely 忠.
> - 3号 attacked 4号, used 挟天 on 4, says 四号藏 → 3号 maybe 忠 or 反? 4号 is being piled by 主,2,3 — could 4号 be 反 or 内(me?)? 4号 has 8-card hand (子婴) and said "多的牌我会送人，只送敢对主公下刀的人。你先亮枪" — sounds rebel-ish or 忠? "敢对主公下刀的人" = he gives cards to those who dare attack 主 → sounds rebel! So 4号 likely 反. 主 and 3号 attacked 4号 (good for loyalists), 2号 also attacked 8号. 8号 said "首刀先给四号" → 8号 maybe 忠/反? 8号 got attacked by 主+2号, so 主+2 think 8号 suspicious; 8号 attacking 4号 could be 忠 trying to prove, or 反 bussing.
> 
> - 6号 said "四号八牌却不报目标，反先盘五号；二号既喊护主，首轮敢不敢先拆四号" → 6号 stirring, maybe 反 or 忠.
> - 7号 华佗 healed 8号 (could be 忠 or 反 either; healing 8号 suggests 7+8 maybe same side or 7 neutral). 7号 said "三号，四号是你下家...". 
> - 4号 子婴 probably 反 (8 cards strong rebel). 主+2+3 hitting 4 → 4 might be rebel. If 4 is rebel, then remaining rebels among 3,6,7,8 (2 of? total 4反: 4 plus 3 others; 2忠 among 2,3,6,7,8... wait 6 seats besides 主 and me: 2,3,4,6,7,8 = 2忠 + 4反). 2号 忠 likely. 4号 反 likely. Among 3,6,7,8: 1忠 + 3反. 
> 
> My role as 内奸: I should present as loyalist? 4号 asked me to "亮枪" meaning attack 主? He wants me to attack 主 to prove rebel? Wait 4号's reply: "多的牌我会送人，只送敢对主公下刀的人。你先亮枪。" He's asking me to attack 主 to get cards. As 内奸 I don't want to attack 主 now (主 must stay alive till end; also 主 6HP). But I want 4号's cards? Not necessarily.
> 
> Option: attack someone likely rebel? If I look loyalist by attacking 4号? But 4号 maybe rebel and 内奸 should keep rebels alive to pressure 主... but not too strong. Currently 主 untouched 6/6 with 云锦袍, 2号 5 cards, 3号 3 cards; 8号 at 0 cards 4/6. Rebels (4号 5 cards, others) haven't damaged 主 at all. 主 side is winning early. As 内奸, I need to weaken 主 side a bit so they don't wipe rebels, but also not expose myself. Perhaps use 调兵遣将 to force 6号 to attack 4号 or give card? Or attack 8号 (who's weak 0 cards) as "护主"? Hmm.
> 
> Wait what does 内奸 need? Final: 主 dead, only 内 alive. Ideal: let 主 kill rebels, then kill 主 (or let rebels weaken 主, then kill remaining). Right now 主 is very healthy 6/6, 2忠 strong. Rebels need to inflict damage on 主. If rebels get wiped without hurting 主, I lose. So I should subtly help rebels hit 主? Or wait.
> 
> Also I have 8 cards (hand limit 3! 手牌上限 shown 3/?? display 8/3 — weird: my hand 8, cap 3? With 七进七出 hand cap increases each 3 杀/闪; currently 3? I must discard down to 3? Wait hand limit is 3? Base 4 minus? Display "手牌8/3" means 8 cards / limit 3? Earlier seat 4 子婴 had 8/4 (子婴 末代秦王 hand cap?). For 赵云 5号: 手牌8/3 — why cap 3? Maybe my hand limit is 3? That seems low; maybe "手牌上限" for me is 3 because 内奸? No. Hmm in previous game seats showed 4/4 etc. For 5号 赵云 6/6 HP, hand limit shown 3 maybe because... skills? 七进七出 hand cap +1 per 3 杀/闪 — initial hand cap should be 4. But display 8/3 maybe means 8 cards/hand cap 3? Wait maybe 3 is something else? In this brief, "手牌8/3" — earlier my starting hand 4/3 (4 cards / 3 limit)?? Starting hand 4 with hand cap 3? Hmm 主 1号 手牌5/4 (cap4). 8号 0/3. So hand limit varies: 8号 cap3 (关羽 6HP), 3号 4/4? Wait 3号 hand 3/4. So my cap seems 3?! Odd—maybe because I'm 内奸? No, last game I was 反贼曹操 with hand 4/4. Maybe 赵云 has base hand limit 3? Hmm 七进七出 maybe starts at 3? Whatever: I need to end with hand ≤3, so discard 5 of 8 cards! Important.
> 
> I can play equip cards to reduce hand and gain effects:
> - 盗骊 (equip, draw 2) → play decreases hand by 1 then +2 = net +1; bad for discarding but card advantage; equipment.
> - 爪黄飞电 (end phase draw 1) → play -1 (equip), good.
> - 飒露紫 (dying: recover to 1, draw 3, destroy) → play -1 (equip), great insurance! Definitely equip 飒露紫 (revive item).
> - 连环 重铸 (discard draw 1) or use on 2 targets (toggle chain).
> - 调兵遣将: force target within range? Let's see options: →6号 with victim 7/5; →7号 with victim 8/6; →1号 with victim 2/8; →2号 victims 3/4/5/6/7/8/1; →3号 victims 4/5/1/2; →4号 victims 5/3. This is a tactic: target must 打出杀 at chosen victim within its range else give me a card. Could use to trigger attacks / get cards / appear loyal.
> - 劝学赠牌 → 1号 (23): that's 主公's skill? "劝学赠牌" maybe from 主's 劝学励士: give card to 主? It's listed as my option? "★劝学赠牌 → 1号用23" — 1号's skill lets me give a card to 主? If I give card, 主 likes me, but costs card (I need to shed anyway). Hmm giving a card to 主 might be good politically (主 asked for a card in exchange for not attacking; 主 said "谁肯在出牌阶段给我一张牌，我下轮的刀就不找他"). As 内奸 I want 主 off my back and keep 主 weak-ish. Giving a card to 主: I can give a less valuable card, e.g., 盗骊? 桃? 雷杀? Better give 连环 or 调兵? But those are useful. Hand must be ≤3 anyway; I can give 1 card to 主 and discard others. Giving a card to 主 buys favor.
> 
> Let me think ideal turn as 内奸:
> 1. Equip 飒露紫 (insurance), 爪黄飞电 (draw at end; but adds card after discard? end phase draw 1 okay), maybe 盗骊 (draw 2 now).
>    Actually equipping 飒露紫 and 爪黄飞电 reduces hand by 2 (8→6), 盗骊 play -1 then draw 2 (+2) = 7; then I still discard to 3.
> 2. Attack someone? Choices 6号 (4 cards, 6HP) or 4号 (5 cards, 5HP). Attacking 4号 aligns with 主/2/3? Actually 4号 is being pressured by 主/2/3; attacking 4号 would look loyal and join the pile, good cover. But if 4号 is rebel, that hurts rebels; however 4号 has 5 cards, likely has 闪. Attacking 4号 also 枪出如龙 draws me 1 card upon 出杀! (出杀摸1) so net hand not reduced by attack; and 七进七出 counts 杀.
>    Attacking 6号 (unknown) also possible.
>    Or attack 8号? Not in range (distance? 8号 at distance3 from me, range1 no).
>    Could use 调兵遣将 on 6号 forcing 6号 to kill 7号 or 5号 (victim 7/5). Victim 7号 华佗 (healer) — forcing 6号 to kill 7号 or give me a card! That's fun: either 6号 wastes 杀 on healer 7 or gives me card. But as 内奸, do I want 7号 (healer, could be 忠 or 反) dead? Healer helps whoever; maybe useful to keep. Victim 5号? That's me—no. So target 6号 option 7 → victim 7号.
>    Or 调兵 on 4号 → victim 5号 or 3号: forcing 4号 to kill me (bad) or 3号 (good? 4号 vs 3号 conflict). Option 12: 4号 --victim 5/3. If victim 3号: 4号 must 杀 3号 or give me card. 4号 might have 杀; 3号 is enemy? 3号 seems loyal/pro-主, attacking 4号. Forcing 4号 to attack 3号 sows conflict between them. Nice for 内奸. But 4号 may just give me a card (good for me too!). Either way I gain: either 4号 spends 杀 on 3号 (damage to loyalist or 4号's card) or 4号 gives me card (card advantage). Wait if 4号 has no 杀, he gives me 1 card—great. If he has 杀, he might attack 3号 (3号 dodged 火杀 earlier using 闪; has 3 cards). 4号 might choose to attack 3号 or if 3号 out of range? 4号 range1: 3号 is adjacent (pos3 vs 4) yes. Good.
>    But 调兵 requires --say, and marks me as hostile to 4号? 4号 has been friendly (sent me cards via 末代秦王!). Hmm 4号 gave me 2 cards! Because 4号's 末代秦王: when discarding, gives cards to 5号 and 7号? Actual log #276 4号弃置3张牌（末代秦王）#280 5号获得1张牌 #284 5号获得1张牌 #288 7号获得1张牌. So 4号 gave me 2 cards. 4号 might be trying to buy me (he thinks I could be rebel/ally?). 4号's reply "多的牌我会送人，只送敢对主公下刀的人。你先亮枪。" He wants me to attack 主. Interesting: 4号 likely 反贼 trying to recruit me! As 内奸, stringing him along is useful.
> 
> So maybe don't attack 4号; keep good relations with 4号 (rebel) while appearing loyal to 主. Hmm, but public cover? If I openly attack 主 now, I'd be marked rebel and 主/2/3 would hit me; not ideal for 内奸 at 6HP? Actually being seen as rebel could make 主 attack me, but I'm strong 6HP; yet 内奸 usually hides as loyal.
> 
> Alternative: attack 6号 (unknown) to avoid hitting 4号 ally? 6号's public line attacked 4号, seemingly pro-主? Wait 6号 said "四号八牌却不报自己的目标，反先盘五号；二号既喊护主，首轮敢不敢先拆四号" — 6号 pushing 2号 to attack 4号, could be loyal or rebel stirring. Attacking 6号 is neutral-ish.
> 
> Or maybe attack 4号 is fine: 4号 is rebel, but 内奸 needs not protect rebels too much. However 4号 gave me 2 cards; attacking him after receiving cards looks ungrateful. Could target 6号 with 雷杀 (or 火杀). 6号 姜维 6HP 4 cards; attacking him maybe hits loyal? If 6号 is 忠, hurting loyal helps rebels; if 6号 is rebel, hurts rebels. Unknown.
> 
> What about using 调兵遣将 on 2号? Option 10: →2号 with victims 3/4/5/6/7/8/1. Choose victim 8号? 2号 openly护主 and already attacked 8号 twice; forcing 2号 to 杀 8号 again or give me card. Actually 2号 range: 惊羽弓 range? 2号 attacked 8号 (distance? 2->8 is 6? range of 惊羽弓 maybe large? 2号 was able to hit 8号, so range covers). Forcing 2号 to kill 8号: 8号 at 0 cards 4/6; if 2号 has 杀, 8号 takes 1 (3/6), good for 主 side; if no 杀, 2号 gives me card. Either way okay for me. Or 调兵 on 2号 victim 1号? 2号 is loyal, wouldn't attack 主; if forced and no? He must 打出杀 at 主 or give card; attacking 主 is 2号 wouldn't want; likely gives card (good for me) or refuses? Rule: "令一名有牌的其他角色对你选择的其攻击范围内的一名角色打出1张杀，否则令其交给你1张牌" so he'd give card instead. That's a free card from 2号! But choosing 主 as victim reveals hostility to 主; public --say needed. Hmm could frame as test: "二号，你不是护主吗？主公在你弓下，出杀还是交牌证明一下?" That's provocative, gets me a card or forces 2 to show loyalty by paying card. Nice! But 主 might dislike me testing his loyal with 主 as target? Actually it's a loyalty test: if 2号 refuses and gives me card, he loses card; if he attacks 主?? He won't. This does not harm 主 since 2号 won't attack 主 and if he does 主 has闪? risky though—if 2号 forced to attack 主, that's helping rebels hurt 主. As 内奸, hurting 主 is okay in moderation but 2号 likely chooses to give card instead (rational). Actually rule says "否则令其交给你1张牌"—2号 can choose to not play and give card; so no harm.
> 
> Wait, can 2号 legally play 杀 on 主? Yes but he won't. So I gain a card from 2号. Good for me, and sounds like testing loyalty.
> 
> But note: 余杀 1 for my active kills; 调兵遣将 forces others' 杀 not my 余杀. So I can use 调兵 + my own 杀.
> 
> Plan for turn:
> - Equip 飒露紫, 爪黄飞电, maybe 盗骊? Equipping all:
>   Hand 8: 桃, 雷杀, 火杀, 盗骊, 爪黄飞电, 调兵遣将, 连环, 飒露紫.
>   Play 飒露紫 → 7 hand, equip.
>   Play 爪黄飞电 → 6 hand, equip (end phase draw 1).
>   Play 盗骊 → 5 hand, draw 2 → 7 hand.
>   Play 调兵遣将 (→2号 victim 1号) → 6 hand; if 2号 gives card → 7 hand.
>   Play 连环? 重铸 (discard draw 1) net 0 hand, or use 连环 on targets: chain 主 and someone? Hmm chaining 主 could enable fire damage spread (火杀 主 + chain → others). But as 内奸, maybe don't chain 主. Could chain 2号/3号? Or just 重铸 draw. 
>   Play 杀: 枪出如龙 draws 1 card → net 0 hand; 七进七出 counts.
>   Then discard down to 3 (discard 3-4 cards). 
> 
> That's a lot of actions with --say for 调兵 and 杀. Maybe keep simpler.
> 
> Key question: target for my 杀 and 调兵. Since hand cap 3, I need to shed. Also 桃 keep for survival (1 card). 飒露紫 equip insurance.
> 
> Let me consider attacking 4号? If 4号 is rebel and my ally-for-now, but 4号 is being piled; me attacking him adds pressure and may make him spend 闪. But 4号's public read might mark me as 忠/护主 → good cover with 主. Hmm 4号 wants me to attack 主 to "亮枪". If I attack 4号 instead, 4号 knows I'm not with rebels; fine—I'm 内奸, don't need his cards.
> 
> But 4号 gave me 2 cards; still, 内奸's cover with 主 is valuable. The 主 side currently: 主(6), 2号(诸葛亮,5 cards), 3号(曹操,3 cards), maybe 6/7/8. Rebels: 4号(5 cards), maybe others. 主 side appears dominant; I might want to covertly help rebels a bit, not pile on 4号. Attacking 4号 helps 主 side more. Attacking 8号 or 6号 or 2号 could help rebels.
> 
> Which seat is likely rebel? Let's infer from actions:
> - 4号 子婴: targeted by 主(霜冻), 2号(accused), 3号(雷杀+挟天). 4号 fought back (火杀 3号) and replied rebel-ish. Likely 反贼 (or could be 忠 being framed? but 4号's talk "只送敢对主公下刀的人" = definitely anti-主 → 反).
> - 8号 关羽: attacked by 主 twice and 2号 once. 7号 healed him. 8号 said "首刀先给四号" → maybe 8号 is rebel too trying to look loyal? Attacked by 主/2 suggests 主 considers 8号 suspicious (last game 8号 was rebel? Actually previous game 8号 was 反贼 and attacked 主). This game roles reshuffled though. 8号 being attacked by 主+2 means either 主/2 wrong or 8号 rebel. 8号 had 0 cards at one point (used 闪/桃?) actually 8号 hand 0 after being attacked twice? He didn't respond? He took both hits (4/6) and had 4 cards initially; he used? 7号's 刮骨疗毒 removed 8号's hand to heal him (刮骨疗毒: remove target's all hand until next turn, heal 1). So 8号 hand 0 because 7号 removed them. 7号 may be protecting 8号 from having cards? Or 7号's 刮骨 on 8号 healed him; maybe 7号+8号 ally (rebel or loyal). 7号 华佗 healer is valuable.
> 
> - 6号 姜维: only talked.
> - 2号 诸葛亮: "这局我自己抢来护主" gave card to 主, attacked 8号 -> likely 忠.
> - 3号 曹操: attacked 4号, seems 忠 or 反? If 4号 is 反, 3号 attacking him could be 忠. But 3号 also used 挟天 to make 4号 play card; 4号 reflected 火杀 at 3号. 3号 dodged. 3号's behavior loyally attacking 4. Likely 忠.
> - 7号 华佗: healed 8号 → if 8号 is rebel, 7号 maybe rebel too? Or 7号 内/忠. 7号 4HP healer.
> 
> Hmm 主's side seems 2号+3号 忠? Then remaining 4,6,7,8 are all 4 rebels! That fits: 2忠=2,3; 4反=4,6,7,8; me 内. That's plausible given 主/2/3 all hammering 4 and 8; 7 healed 8; 6 stirring against 4/2. If so, 8号 is rebel (being attacked by 主+2), 7号 rebel (healed 8), 4号 rebel, 6号 rebel.
> 
> As 内奸 with 4 rebels vs 主+2忠, rebels are majority; 主 has 6HP+云锦袍. 内奸 should help 主 side? If rebels kill 主 too fast while all 4 rebels alive, rebel side wins (unless only 内 remains). 内奸 needs rebels eliminated before 主 dies. So I should generally support 主 side to kill rebels, while keeping myself alive and not being suspected as rebel. That means attack 4号 or 8号 (rebels) — but 8号 out of range, 4号 in range. Attacking 4号 is correct for 内奸 and looks loyal! But 4号 gave me cards; still, 内奸's win condition. However 4号 could be 忠 wrongly accused? But his statement is anti-主. I'll treat 4号 as 反.
> 
> But wait, should I help kill 4号 now when 4号 has 5 cards and 5HP? My 1 火杀/雷杀 + 调兵 could push. Also 4号's 霜冻 this turn means 4号 can't target others (卜卦 水4 hit), so 4号 is harmless this turn; next turn 霜冻 expires. Attacking 4号 now pressure.
> 
> Plan: 
> - Equip 飒露紫, 爪黄飞电 (and 盗骊? drawing helps me; yes).
> - Use 调兵遣将 on 4号 → victim 3号 or 5号? Option 12: 4号 --victim 5/3. If victim 3号: force 4号 to 杀 3号 or give me card. 4号 likely has 杀 (he used 火杀 earlier but that was response; now he drew cards, 5 hand). Attacking 3号 = rebel hits loyal 3号 (good for rebels but 3号 is 忠, hurting loyal helps rebels bad for me? Actually 3号 忠 at 3/4? display 3号 5/5 HP, 3 cards, 赤兔; 3号 is healthy). Wait if 4号 must 杀 3号, that's 1 dmg to 3号 (maybe dodge). Or 4号 refuses → gives me card. Forcing 4号 to spend a 杀 on 3号 while 4号 is under pile seems good for 主 side (uses 4号's 杀, maybe hurts 3号 slightly). Alternatively victim 5号 (me): would make 4号 attack me—bad idea. So choose victim 3号.
>   Actually wait, is 调兵 targeting 4号 good? 4号 is in my range? 调兵 legal options include 4号 with victim 5/3 yes.
>   But if 4号 has no 杀, gives me card—fine.
> - Then my own 杀 at 4号 (雷杀 or 火杀) — 枪出如龙 draws 1.
>   Order: 调兵 first (maybe 4号 plays kill on 3号), then my kill at 4号. Both ★ need --say.
> - Also 连环: could use 重铸 (draw 1) to thin hand? net same. Could chain? Maybe chain 4号 and 8号 so fire damage spreads? But I only have 火杀 at 4号; if 4号 chained and takes fire, spreads to other chained. Chaining 4号 + 8号 would let my 火杀 on 4号 also hit 8号 (another rebel!) for 1! That's great for 内奸: 2 rebels damaged with 1 kill. 连环 can target 1~2 characters to enter chain: choose 4号 and 8号 (both chained). Then 火杀 4号: if hits (4号 has 闪? maybe), fire damage propagates to 8号 (0 cards 4/6, no 闪 unless draws). Wait chain propagation: "属性伤害按首位实际伤害向其余连环者各传一次" — 8号 would take 1 fire too (can't dodge chain damage). Great value. And 连环 costs 1 card (hand -1). Better than 重铸.
> 
> So plan:
> 1. Equip 飒露紫 (hand 7).
> 2. Equip 爪黄飞电 (hand 6).
> 3. Equip 盗骊 → draw 2 (hand 6-1+2=7) [or order doesn't matter].
> 4. 连环 targeting 4号 + 8号 (hand 6). ★ needs --say.
> 5. 调兵遣将 → 4号, victim 3号 (hand 5; may get card).
> 6. 火杀 4号 (hand 4-1+1 drawn by 枪出如龙=4; if damage, more?). Actually playing 杀: -1, then 枪出如龙 draws 1 → net 0.
> 7. Then discard down to 3. 桃 keep. Need maybe discard 2+.
> 
> Hmm many --say statements required (连环 ★, 调兵 ★, 火杀 ★). That's fine, each ≤40.
> 
> But wait: 雷杀 vs 火杀 — use 火杀 for chain spread. Keep 雷杀 maybe discard.
> 
> Targeting 4号 with 连环 and 主 covered? Public --say for 连环: "四号八号一起上链子，等下火一烧两个都跑不掉。" That reveals plan to 4号/8号 (they can prepare 闪? 4号 霜冻 can't target; 8号 0 cards). 4号 may 识破 my 连环? 识破 can cancel 连环 (战法). 4号 has 5 cards may have 识破. 2号 etc might 识破? But 连环 beneficial for 主 side, so 主 side won't 识破; 4号/8号 might 识破 if they have. Fine.
> 
> Wait 4号's 霜冻 means he can't choose other characters as targets this turn; 识破 is a card play not targeting? 识破 targets a tactic; can he? 霜冻 says "无法选择其他角色为目标" — probably affects cards/skills targeting others, maybe 识破 of my 连环? Possibly can't. Ok.
> 
> Also 主 1号 asked for a card in play phase; 主's skill 劝学赠牌 option 23: "★劝学赠牌 → 1号用23" — perhaps I can give a card to 主 to gain 主's favor and satisfy his request. Should I? It costs 1 card (which I'd discard anyway) and gains 主 trust, plus 主's 劝学励士 might reward? The 主 said "谁肯在出牌阶段给我一张牌，我下轮的刀就不找他". Giving 主 a card (e.g., 雷杀 or 桃? no) could ensure 主 doesn't hit me. I have extra cards to discard. Give 主 雷杀? or 连环? Let's give 主 a card like 雷杀? Actually 雷杀 useful to 主 (he's strong). Give 爪黄飞电? already equipped. Maybe give 主 连环? or 桃? no. Hmm "劝学赠牌" might be 主's skill that triggers when someone gives 主 card: 2号 used 劝学赠牌 to give 主 card and got 劝学还牌 back (2号 gave card then 主 gave card back). So it's a swap? "2号发动劝学赠牌→1号 #171 2号交给1号1张牌 #173 1号获得1张牌 #179 1号交给2号1张牌 #181 2号获得1张牌（劝学还牌）" — 2号 gave card, 主 returned a card? So 主's 劝学励士 grants reciprocal card? If I use 劝学赠牌 to give 主 a card, maybe I get a card back from 主 (exchange), card-neutral and builds trust! Let's do it: give 主 a card we don't need (雷杀? or 桃? no). Give 雷杀? 主 can use. Or give 连环? I plan to use 连环. Hand: 桃, 雷杀, 火杀, 盗骊, 爪黄飞电, 调兵, 连环, 飒露紫. Give 雷杀 to 主 perhaps; get random card back from 主. Hmm but playing 劝学赠牌 might have ★? Option 23 shows "★劝学赠牌 → 1号用23" yes ★ needs --say. It says "★劝学赠牌 → 1号用23" so --say required.
> 
> Actually wait, is 劝学赠牌 my action or 主's skill? It's listed in my legal options, so I can invoke it during my play phase to gift 主 a card. The exchange might net me a card from 主.
> 
> Let me not overcomplicate; total actions: 飒露紫, 爪黄飞电, 盗骊, 连环, 调兵, 劝学赠牌, 火杀, then discard. Lots of --say. Manageable.
> 
> Wait, should I really use 劝学赠牌? Giving 主 a card strengthens 主 (内奸 wants 主 not too strong? but 主 is already strong). If reciprocal, I lose a card and gain 主's card (unknown). Not clearly good. But political: 主 explicitly asked for a card and promised not to hit me. With 主's 乘马射虎 triggering when others play tactic cards? #154 1号发动乘马射虎 when 2号 played 连环重铸? It seems 1号's skill triggers when a tactic card is used: 1号 draws a card! "乘马射虎" — whenever any 战法 played, 1号 gains? In log: #154 1号发动乘马射虎 #155 1号获得1张牌 triggered after 2号 连环重铸 (#150/#152). Then #223 1号发动乘马射虎 after 3号 played 多多益善/怒气. #302 1号发动乘马射虎 after 4号 推庙诛奸. So 主公 的乘马射虎: whenever someone plays a 战法 (or maybe 行动牌?), 主 draws/gains 1 card. So every tactic I play feeds 主 a card! (My 连环, 调兵, 劝学赠牌 each trigger 乘马射虎 → 主 draws). Hmm that's 主's engine: "乘马射虎" probably "其他角色每打出战法牌，你摸1张牌" or similar. So playing tactics strengthens 主. As 内奸, I should limit tactics? But 连环/调兵 are tactics; each gives 主 +1 card. Hmm 主 already 5 cards, gains more.
> 
> Maybe skip 调兵/连环 to avoid feeding 主? But 火杀 on 4号 + 连环 on 4,8 gives 2 damage for 1 card, at cost of 主 drawing 1 (from 连环) — net maybe worth (2 rebel dmg vs 主 +1 card). As 内奸, damaging two rebels is good. 调兵 also gives 主 card and maybe me a card; it forces 4号 kill 3号 or give me card. Marginal. Could skip 调兵 to not feed 主 and simplify.
> 
> Let me check 乘马射虎 exact skill via `python game.py skills 1`. Might clarify. Also check my own 赵云 skills? Already given. Let's query skills 1 quickly? It costs a command but fine. Actually I can read via game.py. Let's do skills 1 to know 主's engine.

**调用 1**　输出 L5

**查询 · 无回放序号**　`python game.py skills 1`

**返回 1**　输出 L6

- 1号 孙权 已用限定 []
- 劝学励士：出牌阶段限1次，你可以弃置至少1张牌然后摸等量牌;其他角色出牌阶段限1次，其可以交给你至少1张手牌，然后你可以交还其任意张手牌。 乘马射虎：每个回合限1次，其他角色回合内获得4张牌时，你摸1张牌，并且你可以立即打出1张杀。

**原始思考**　dsh #643 · L9 · 备份补全 2713 字 · 9,691 字

> 乘马射虎 triggers only when another player gains 4 cards in a turn (not each tactic). In log when 2号 重铸? Hmm maybe cumulative gains: 2号 gained 4 cards in that turn (奇门 etc) → trigger; 3号 drew 多多益善 2 + 怒气? reached 4 → trigger; 4号 推庙诛奸 2 + 末代秦王 etc reached 4 → trigger. OK so not every tactic. Good.
> 
> 劝学励士: other players in their play phase once, can give 主 at least 1 hand card, then 主 can return any number of hand cards to them (likely 主 returns same count? "交还其任意张手牌" 主 may return 0+ cards—主 chooses!). 2号 gave 1 card then 主 returned 1 card (劝学还牌). So giving 主 a card lets 主 decide what to give back—like a trade where 主 may return a card (probably same count? Log #171 2号交给1号1张牌 #173 1号获得1张牌 #179 1号交给2号1张牌). 2号's 劝学赠牌 is the action name. 主 can return 0 or more; 主 likely returns 1 to be fair. Giving 主 a card builds trust + lets 主 filter my hand. Could give 主 a card like 雷杀 and get a random/主-chosen card back. Might be worth for favor. But not mandatory.
> 
> Now choose actions. Hand cap 3, have 8 cards. Need to discard 5 (or play equips). Let's maximize value while looking loyal and/or strengthening myself.
> 
> Equips: 飒露紫 (revive), 爪黄飞电 (draw at end), 盗骊 (draw 2). Play all three: hand 8 -> 5 after equips, then 盗骊 draws 2 -> 7. Wait playing 盗骊: 8-1(飒露紫)-1(爪黄)-1(盗骊)+2(draw)=7. Then 桃 keep. 
> 
> If I use 连环 on 4号+8号 (hand 6), 火杀 4号 (-1, then 枪出如龙 draw +1 → hand 6; if 七进七出 progress). Then end with 6 cards, discard 3 to 3. Hmm I'd discard 3 cards. Not bad. Could use 劝学赠牌 give 主 1 card (hand5) and get maybe 1 back. Not needed.
> 
> Wait there is also 蹬: 雷杀 and 火杀, 调兵, 连环, 桃 = 5 after equips+盗骊. Let's count: initial 8: 桃, 雷杀, 火杀, 盗骊, 爪黄, 调兵, 连环, 飒露紫.
> Play 飒露紫 →7.
> Play 爪黄 →6.
> Play 盗骊 →5 then draw 2 →7.
> Remaining: 桃, 雷杀, 火杀, 调兵, 连环 + 2 new cards = 7.
> Then 连环 →6 (use on 4,8).
> Then 火杀 4号 →5, 枪出如龙 draw 1 →6 (if hit and 4号 takes dmg, maybe 饮马? no I'm 赵云). If 4号 dodges, still 6.
> Then maybe 调兵 → 5 or gain card. Then discard to 3.
> 
> Actually maybe better to save 调兵 and discard extras? Discarding 调兵/雷杀 fine. But using 调兵 on 4号 victim 3号 could force extra damage to 3号 or gain card. Hmm 3号 might be 忠 (I want 主 side strong-ish? 内奸 wants both sides balanced; hurting 3号 helps rebels, maybe not ideal). As 内奸, maybe don't force 4号 to kill 3号. Could instead 调兵 on 2号 with victim 8号: 2号 忠 already attacked 8号; forcing 2号 to kill 8号 (rebel) again or give me card—good for 主 side! 8号 at 4/6, 0 cards; 2号 has 惊羽弓 and 4号? 2号 range? 2号 attacked 8号 earlier with 冲杀 twice? #158 主冲杀8, #185 2号冲杀8 → so 2号 range covers 8号 (惊羽弓 maybe range big). If I 调兵 2号 victim 8号, 2号 can 杀 8号 (if has 杀) → 8号 3/6, or give me card. Both good for me/主. And publicly it looks like I'm helping pressure 8号, loyal cover. Option 10: →2号 with victim 3/4/5/6/7/8/1. Choose victim 8号: `--victim 8`. 
> 
> But wait 2号 might not have 杀 (used 冲杀 earlier, has 5 cards). If no 杀, gives me a card. Fine.
> 
> So plan:
> 1. Equip 飒露紫 (option 22).
> 2. Equip 爪黄飞电 (option 6).
> 3. Equip 盗骊 (option 5) draw 2.
> 4. 连环 targeting 4号+8号 (option 21) --say.
> 5. 火杀 4号 (option 4) --say.
> 6. 调兵遣将 → 2号 victim 8号 (option 10) --say.
> 7. End with discard if needed.
> 
> Wait order: if I 连环 4号+8号 then 调兵 2号→8号: 2号's 杀 on 8号 is normal damage (not attribute) unless 火杀/雷杀; if 2号 uses 火杀/雷杀 on chained 8号, fire/thunder spreads to 4号! Even better. Nice.
> 
> But careful: 4号 might 识破 my 连环 or 火杀? 火杀 not 识破-able. 4号 5 cards could have 识破 for 连环. If 连环 is 识破, no chain. Fine.
> 
> Also 8号 might have 闪? 8号 0 hand cards currently (7号 刮骨疗毒 removed). He'll draw only at his turn; during my/2号 turn he has 0 闪. So 火杀 4号 chain damage to 8号 will land guaranteed if 4号 takes fire damage. 4号 has 5 cards; likely 闪? 4号 earlier used 闪 vs 3号's 雷杀 (#238) and discarded 3 cards at end (末代秦王); now 5 cards including maybe draws. 4号 may have 闪. If 4号 dodges my 火杀, no damage, no chain. Hmm. Could I attack 8号 directly? 8号 distance from me =3, range 1 — no. Could use 调兵? Let's see. The chain plan depends on 4号 failing to dodge. 4号 has 5 cards, maybe 1 闪.
> 
> Alternatively use 雷杀 on 4号? same.
> 
> What about using 调兵 on 4号 victim 3号? Hmm.
> 
> Let's also check: Do I want to attack 4号 at all? 4号 is likely rebel. Since I'm 内奸, killing rebels is good (need them gone before 主 dies). 4号 at 5HP with 5 cards, plus 8号 0 cards 4HP. Yes attack 4/8.
> 
> But 4号 gave me 2 cards; attacking him is a bit betraying but that's 内奸. Public --say can frame as loyalty test: "四号，你让我亮枪，我先亮给你看：这枪冲你，谁让你八张牌藏得最深。" Good provocation.
> 
> Actually wait: maybe better not to reveal hostility to 4号 because 4号 might be useful to kill 主 later; but 内奸 needs 主 killed last, and rebels alive keep 主 under pressure. But 主 6/6 currently untouched; rebels are weak (4号 pressured, 8号 0 cards). If I pile on 4号, rebels may collapse → then I face 主+2忠 alone and lose (can't beat 3 opponents). So 内奸 must ensure rebels aren't wiped too fast. Hmm! Important. 主 side has 主 6HP + 2忠 (2号, 3号) healthy; rebels 4,8,6,7 maybe. If I damage 4/8, rebels weaken. Better to help rebels quietly? But then I'm seen as rebel by 主... 
> 
> Ideal 内奸 strategy in 8-player: stay neutral, let both sides fight; make sure final 3 is 主+内+one other (rebel or忠), then kill 主. So keeping 主 alive and not too strong, eliminating both sides. At round 1, 主 untouched 6/6, 2忠 healthy. Rebels have done zero damage to 主. 主 side clearly ahead. So as 内奸, I should actually help rebels hurt 主! But not openly perhaps; or openly as "伪忠" attacking rebels is safer early. Hmm.
> 
> What can I do to help rebels? Attack 主 directly: I'm 5号, distance to 主 = 4 shown, range 1 → cannot reach with kill. I could use 调兵遣将 on 1号? Option 9: →1号 with victim 2/8. 主's range 1? 主 with 云锦袍, no weapon; 主 can 杀 neighbors 2号 or 8号. If victim 2号 (忠), 主 must 杀 his own 忠 or give me card. But 主 has 5 cards; he could just give card, or attack 2号 (won't). Wait 主 would choose to give me card (since attacking 忠 bad). So 调兵 on 主 victim 2号: 主 gives me 1 card—free card! Good for me, no harm to 主. Not helping rebels though.
> 
> What about 挟? I don't have 挟天. My cards: 桃, 雷杀, 火杀, 盗骊, 爪黄, 调兵, 连环, 飒露紫. No direct way to hit 主 from range 1. Could 调兵 on 4号 victim 3号? forcing rebel 4号 to attack 忠 3号 (helps rebels hurt loyal) or give me card. That helps rebels! Or 调兵 on 2号 victim 8号 (hurts rebel). As 内奸 wanting balance: rebels need some wins; 4号 is being targeted. Forcing 4号 to hit 3号 (忠) helps 4号's side damage 忠. But if 4号 lacks 杀, gives me card. Either good for me. And publicly it looks like I'm testing 4号/3号 conflict, not clearly loyal.
> 
> Also my kill this turn: can hit 4号 (rebel) or 6号 (maybe rebel/忠?). 6号's identity? 6号 姜维 said "四号八牌却不报目标，反先盘五号；二号既喊护主，首轮敢不敢先拆四号" — pushing 2号 to attack 4号. Could be 忠 trying to push, or 反 stirring. If 6号 is rebel, hitting 6号 helps 主. If 6号 is 忠, hitting 6号 helps rebels. Unknown. 4号 is likely rebel. Hit 4号 or 6号?
> 
> Distance: only 4号 and 6号 in range1. Hmm. 4号 is more certainly rebel (anti-主 talk) while 6号 unclear. For 内奸 balance: 主 side already ahead; attacking 4号 (rebel) hurts weaker side. Attacking 6号 could hit either. Maybe skip attacking this turn? I could just equip and pass, keeping cards? But hand limit 3 forces discard; discarding 桃? no. I have 8 cards; equips reduce to 5, still discard 2. Playing 火杀 lets 枪出如龙 draw +1 and 七进七出 progress; attacking 4号 pressures rebel but maybe okay ( rebels at 4,6,7,8 four people, still strong? 主 6HP 5 cards + 2忠). Hmm 4号 has 5 cards and 5HP; 1 dmg not lethal. I think pressuring 4号 is acceptable and gives loyal cover (主/2/3 already on 4号). As 内奸, being seen as loyal to 主 is good; can switch later when rebels weak.
> 
> Actually, let me reconsider: maybe attack 6号 to not alienate 4号 who sent me cards and might be useful ally. But 6号 might be 忠. Attacking 6号 could alienate 主. Hmm.
> 
> Public 4号 asked me to "亮枪" at 主. If I instead attack 4号, I declare against 4号. 主 will be pleased. 2号 (忠) pleased. 3号? 3号 also hit 4号, likely pleased. So 主 side likes me. That's safe for 内奸 early (needs to survive). Rebels may then target me? 4号/8号 maybe, but 4号 under 霜冻 can't target this turn; 8号 0 cards. So safe.
> 
> I'll go plan: equips, chain 4+8, fire kill 4, 调兵 2号→8号 (or 4号→3号?). Let me choose 调兵 on 2号 targeting 8号: reinforces loyal cover and pressures 8号 (0 cards; if 2号 hits 8号 with fire/thunder chain could hit 4号 too). But 2号 may 识破 my 调兵? 2号 is loyal, wouldn't 识破 a loyal-looking move? Actually 2号 might 识破 to avoid being forced? If he has 杀 he'd just play it at 8号 (he already did). If no 杀, he gives me card (he may dislike). Hmm 2号 has 5 cards and 惊羽弓, likely has 杀. Fine.
> 
> Wait order: chain 4+8 first, then 调兵 2号→8号 (if 2号 plays 火杀/雷杀 at 8号, chain spreads to 4号), then my 火杀 4号 (if 4号 takes fire, chain spreads to 8号; if 8号 already chained and took chain damage, is chain removed? In this game "属性伤害按首位实际伤害向其余连环者各传一次" — chain state remains? Earlier chain 2号/5号 after fire damage both "解除连环". So chain is removed after propagating once. Order matters: if 2号's kill on 8号 is fire/thunder, chain propagates 8→4 and both unchain. Then my 火杀 on 4 hits 4 alone. If 2号's kill is normal (冲杀), no chain propagation, both stay chained; then my fire kill on 4 propagates to 8. Either way fine.
> 
> Let me start executing step by step. First equips: options 22 飒露紫, then check legal for 爪黄/盗骊. Note each choose requires --note; first action needs --read too. Include --read on first command only (after that no --read needed as brief updates). My read: 2:忠? 3:忠? 4:反 6:反? 7:反? 8:反? Wait counts: among 2,3,4,6,7,8 need 2忠+4反. My guesses: 2:忠 3:忠? 4:反 6:反? 7:反? 8:反 → 2忠 (2,3), 4反 (4,6,7,8). Total plausible. Encode "2:忠? 3:忠? 4:反 6:反? 7:反? 8:反". Maybe 3号 is 忠 strongly? 3号 attacked 4号, yes. Let's use "2:忠? 3:忠 4:反 6:反? 7:反? 8:反".
> 
> First: choose 46 22 --note "..." --read "...". Note 20-80: "先穿飒露紫保命，内奸首要活到残局；起手八张要弃五张，装备能减手牌又稳血线。" ~40. Let's execute.

**调用 2**　输出 L10

**#330 · 5号打出【飒露紫】 → 5号**　`python game.py choose 46 22`
- 心声 --note「先穿飒露紫保命，内奸首要活到残局；起手八张要弃五张，装备能减手牌又稳血线。」
- 小本子 --read　2号 忠臣? · 3号 忠臣 · 4号 反贼 · 6号 反贼? · 7号 反贼? · 8号 反贼

**返回 2**　输出 L11 · dsh #647 补全

- 动作已执行，仍轮到你继续行动（当前阶段：play）。
- R1 出牌 · 回合归属5号
- 手牌 7 张 －[c075]木7·飒露紫
- 5号（自己）手牌8/3→7/3 · 装备[c075]木7·飒露紫
- 简报战报 · #330 5号打出【飒露紫】 → 5号　#332 5号装备【飒露紫】

<details><summary>可选 · 窗口 47 · 全部 23 项</summary>

- 单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。
- ★雷杀c017 作雷杀 → 6号用1，4号用2
- ★火杀c138 作火杀 → 6号用3，4号用4
- 5. 盗骊 c063
- 6. 爪黄飞电 c045
- 7. ★调兵遣将 c029 → 6号 可附 --victim 7
- 8. ★调兵遣将 c029 → 7号 可附 --victim 8/6
- 9. ★调兵遣将 c029 → 1号 可附 --victim 2/8
- 10. ★调兵遣将 c029 → 2号 可附 --victim 3/4/5/6/7/8/1
- 11. ★调兵遣将 c029 → 3号 可附 --victim 4/1/2
- 12. ★调兵遣将 c029 → 4号 可附 --victim 3
- 13. 连环 c033 重铸
- ★连环 c033 → 5号用14，6号用15，7号用16，8号用17，1号用18，2号用19，3号用20，4号用21
- ★劝学赠牌 → 1号用22
- 23. 结束出牌

</details>


**原始思考**　dsh #651 · L14 · 73 字

> Now window 47. Equip 爪黄飞电 option 6. Note: "续上爪黄飞电和盗骊补牌，内奸不急着树敌，先把手牌结构拉稳。"

**调用 3**　输出 L15

**#335 · 5号打出【爪黄飞电】 → 5号**　`python game.py choose 47 6`
- 心声 --note「续上爪黄飞电和盗骊补牌，内奸不急着树敌，先把手牌结构拉稳。」

**返回 3**　输出 L16

- 动作已执行，仍轮到你继续行动（当前阶段：play）。
- R1 出牌 · 回合归属5号
- 手牌 6 张 －[c045]木1·爪黄飞电
- 5号（自己）手牌7/3→6/3 · 装备[c075]木7·飒露紫、[c045]木1·爪黄飞电
- 简报战报 · #335 5号打出【爪黄飞电】 → 5号　#337 5号装备【爪黄飞电】

<details><summary>可选 · 窗口 48 · 全部 22 项</summary>

- 单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。
- ★雷杀c017 作雷杀 → 6号用1，4号用2
- ★火杀c138 作火杀 → 6号用3，4号用4
- 5. 盗骊 c063
- 6. ★调兵遣将 c029 → 6号 可附 --victim 7
- 7. ★调兵遣将 c029 → 7号 可附 --victim 8/6
- 8. ★调兵遣将 c029 → 1号 可附 --victim 2/8
- 9. ★调兵遣将 c029 → 2号 可附 --victim 3/4/5/6/7/8/1
- 10. ★调兵遣将 c029 → 3号 可附 --victim 4/1/2
- 11. ★调兵遣将 c029 → 4号 可附 --victim 3
- 12. 连环 c033 重铸
- ★连环 c033 → 5号用13，6号用14，7号用15，8号用16，1号用17，2号用18，3号用19，4号用20
- ★劝学赠牌 → 1号用21
- 22. 结束出牌

</details>


**原始思考**　dsh #659 · L19 · 69 字

> Now play 盗骊 option 5 (draw 2). Note: "盗骊白摸两张，内奸要留足手牌应变；下步看补到什么再决定打谁。"

**调用 4**　输出 L20

**#340 · 5号打出【盗骊】 → 5号**　`python game.py choose 48 5`
- 心声 --note「盗骊白摸两张，内奸要留足手牌应变；下步看补到什么再决定打谁。」

**返回 4**　输出 L21　动作已执行！当前转为等待其他选手（sha_response）。

**原始思考**　dsh #667 · L24 · 603 字

> Interesting—equipping 盗骊 triggered a sha_response? Probably some trigger: 主公's 乘马射虎? No... "等待其他选手（sha_response）" maybe someone played 杀 in response to my gaining cards? 主's 乘马射虎 triggers when another gains 4 cards in a turn: I gained 2 (initial draw? At start of turn I drew 2 = hand 4->6? Wait start turn I gained 2 (摸牌阶段) then 盗骊 draws 2 → total 4 cards gained this turn → 主's 乘马射虎 triggers → 主 may immediately play a 杀! So 主 is playing a kill at someone (maybe me?). Wait "等待其他选手（sha_response）" means someone (主) is playing 杀 and awaiting response? Not mine to respond? I just end reply. Let me end.

<details><summary>两醒之间 · 至 seat5_0005 前 · 她当时不知道细节 · 回放背景 4 条</summary>

- #330 5号打出【飒露紫】 → 5号
- #335 5号打出【爪黄飞电】 → 5号
- #340 5号打出【盗骊】 → 5号
- #346 1号发动【乘马射虎】

</details>

<a id="seat5_0005"></a>

## seat5_0005　第 1 轮 · 出牌

**刚看到 · 简报截至 #350**

- R1 出牌 · 回合归属5号
- 手牌 7 张 ＋[c102]水5·夺粮劫营、[c099]水4·闪避，－[c063]木5·盗骊
- 1号 手牌5/4→6/4 · 距离4→3
- 2号 距离3→2
- 3号 距离2→1
- 5号（自己）手牌6/3→7/3 · 装备[c075]木7·飒露紫、[c045]木1·爪黄飞电、[c063]木5·盗骊
- 7号 距离2→1
- 8号 距离3→2
- 简报战报 · #340 5号打出【盗骊】 → 5号　#342 5号装备【盗骊】　#344 5号获得2张牌（盗骊）　#346 1号发动【乘马射虎】　#347 1号获得1张牌（乘马射虎）

<details><summary>可选 · 窗口 50 · 全部 33 项</summary>

- 单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。
- ★雷杀c017 作雷杀 → 6号用1，7号用2，3号用3，4号用4
- ★火杀c138 作火杀 → 6号用5，7号用6，3号用7，4号用8
- ★枪出如龙 闪避c099 作雷杀 → 6号用9，7号用10，3号用11，4号用12
- 13. ★调兵遣将 c029 → 6号 可附 --victim 7
- 14. ★调兵遣将 c029 → 7号 可附 --victim 8/6
- 15. ★调兵遣将 c029 → 1号 可附 --victim 2/8
- 16. ★调兵遣将 c029 → 2号 可附 --victim 3/4/5/6/7/8/1
- 17. ★调兵遣将 c029 → 3号 可附 --victim 4/1/2
- 18. ★调兵遣将 c029 → 4号 可附 --victim 3
- 19. 连环 c033 重铸
- ★连环 c033 → 5号用20，6号用21，7号用22，8号用23，1号用24，2号用25，3号用26，4号用27
- 28. ★夺粮劫营 c102 → 6号 可附 --take hand(暗手牌)
- 29. ★夺粮劫营 c102 → 7号 可附 --take hand(暗手牌)
- 30. ★夺粮劫营 c102 → 3号 可附 --take hand(暗手牌)/c145(赤兔)
- 31. ★夺粮劫营 c102 → 4号 可附 --take hand(暗手牌)
- ★劝学赠牌 → 1号用32
- 33. 结束出牌

</details>


**原始思考**　dsh #678 · L4 · 3,133 字

> New cards: 夺粮劫营 c102, 闪避 c099. Hand 7: 桃, 雷杀, 火杀, 调兵, 连环, 夺粮, 闪.
> 
> Main gained 2 more (total 4) triggering 主 to draw 1. Range now? Display 距离: 3号 距离1, 4号 距离1, 6号 距离1, 7号 距离1, 8号 距离2, 2号 距离2, 1号 距离3. Wait range still 1? Display "范围 1". But options show 雷杀 targets 6,7,3,4? So range is maybe still 1? Why 7号 distance1? Because I have 爪黄? no. Earlier 7号 distance2, now distance1? Hmm maybe 7号 or others moved? Anyway options show targets 6,7,3,4 for kill. And 夺粮劫营 targets 6,7,3,4 (distance1? "距离1以内"). 
> 
> Now I have 7 cards; need end with 3. Options:
> - Use 夺粮劫营 to steal a card (net hand 0: -1 +1), good. Target 3号 with 赤兔 option 30 (steal 赤兔!) or 4号/6号/7号 hand. Stealing 3号's 赤兔: gives me +1 mount (movement? 赤兔 is start-turn draw 1), removes 3号's draw engine. But 3号 maybe 忠; stealing 忠's horse might upset 主? But 夺粮 is a tactic, 主's 乘马射虎 only on 4 cards gained; I already got 4 this turn, so 主 trigger used once. Stealing 赤兔 helps me (value). 
>   Or steal from 4号/6号/7号 random card: helps me too. 4号 gave me cards; stealing from him after might be rude. 3号's 赤兔 is concrete and strong. As 内奸, weakening 3号 (忠) is fine (balance). But if 3号 is rebel? I think 3号 忠. Taking 赤兔 from 3号 publicly: --say needed. Could frame: "三号，赤兔借我骑两轮，你牌多不差这一张。" Simple provocation. That's fine.
>   Or steal from 6号/7号? 7号 华佗 healer with 3 cards; stealing his card hurts healer—could be good for 主 side? Healer is valuable to whichever side. 7号 4HP; if 7号 忠, stealing from 7 hurts 主; if 7号 反, hurts rebels. Unknown. 3号 赤兔 known value: +1 card each turn for 3号. Taking it denies 3号 and gives me draw engine. Do it.
> 
> - 连环: use on 4号+8号? Range unlimited for 连环? options show targets 5,6,7,8,1,2,3,4. Chain 4+8 then fire kill 4 spreads to 8. Strong. As 内奸 hurting rebels 4/8; but 主 side already strong. Hmm maybe better chain 3号+? and spread damage? Let me decide final plan.
> 
> Plan: 
> 1. 连环 → 4号 + 8号 (option 27? "4号用27" for one target? Options list "★连环 c033 → 5号用20，6号用21，7号用22，8号用23，1号用24，2号用25，3号用26，4号用27" — 连环 can choose 1~2 targets; maybe after choosing first it asks second? There's only single option per target; maybe choose once then next window choose second or skip.)
> 2. 火杀 4号 (option 8) → if hits, spreads to 8号.
> 3. 夺粮劫营 3号 赤兔 (option 30).
> 4. Then discard to 3.
> 
> But maybe don't use 连环 to avoid being obvious? Publicly attacking 4号 is already clear. Chain 4+8 gives 2 dmg potential. I'll do it.
> 
> Wait 4号 霜冻: does 霜冻 prevent 4号 being targeted? No, 霜冻 prevents 4号 from selecting others. Fine.
> 
> Let me consider 4号's 5 cards; maybe has 闪 (used one earlier, drew cards after 推庙). Could still have 闪. If 4号 dodges, chain no spread. Could instead target 7号 with 火杀? 7号 华佗 4HP 3 cards; if 7号 is rebel, good for 主; if 忠, bad. 4号 known rebel-ish. Stick with 4号.
> 
> Order: 连环 first (4,8), then 火杀 4, then 夺粮 on 3's 赤兔, then end/discard.
> 
> --say for 连环: "四号八号一起上链子，等会儿这把火，你们两个谁也别想躲。" 39? count: 四1号2八3号4一5起6上7链8子9，10等11会12儿13这14把15火16，17你18们19两20个21谁22也23别24想25躲26。 = 26. Good, includes fire threat. Maybe too obvious—4号 could 识破. Fine.
> 
> Note for 连环: "四号像反贼，八号残牌又被他牵连；连环四八再用火杀，命中就白烧两点，内奸帮主方清反又不脏手。" ~44.
> 
> Execute choose 50 27 --say ... --note ... Then next window.

**调用 1**　输出 L5

**#353 · 连环 c033 → 4号**　`python game.py choose 50 27`
- 台词 --say「四号八号一起上链子，等会儿这把火，你们两个谁也别想躲。」
- 心声 --note「四号像反贼，八号残牌又被他牵连；连环四八后火杀，命中就白烧两点，帮主方清反又不脏手。」

**返回 1**　输出 L6

- 动作已执行，仍轮到你继续行动（当前阶段：target）。
- R1 选目标 · 回合归属5号
- 选目标 · 事由 连环第二目标
- 简报战报 · #352 5号说「四号八号一起上链子，等会儿这把火，你们两个谁也别想躲。」
- 可选 · 窗口 51　1. 连环第二目标 → 5号 ｜ 2. 连环第二目标 → 6号 ｜ 3. 连环第二目标 → 7号 ｜ 4. 连环第二目标 → 8号 ｜ 5. 连环第二目标 → 1号 ｜ 6. 连环第二目标 → 2号 ｜ 7. 连环第二目标 → 3号 ｜ 8. 放弃连环第二目标

**原始思考**　dsh #686 · L9 · 245 字

> I chose first target 4号? Wait I chose option 27 which was "4号"? Options at window 50: 20:5号,21:6号,22:7号,23:8号,24:1号,25:2号,26:3号,27:4号. Yes first target 4号. Now second target 8号 option 4. Choose 51 4. No say needed now (already said). Note short.

**调用 2**　输出 L10

**#355 · 连环第二目标 → 8号**　`python game.py choose 51 4`
- 心声 --note「第二目标锁八号关羽，零手牌的他最怕属性伤害连坐。」

**返回 2**　输出 L11

- 动作已执行，仍轮到你继续行动（当前阶段：play）。
- R1 出牌 · 回合归属5号
- 手牌 6 张 －[c033]金7·连环
- 4号 连环
- 5号（自己）手牌7/3→6/3
- 8号 连环
- 简报战报 · #356 5号打出【连环】　#358 4号进入连环　#360 8号进入连环

<details><summary>可选 · 窗口 52 · 全部 24 项</summary>

- 单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。
- ★雷杀c017 作雷杀 → 6号用1，7号用2，3号用3，4号用4
- ★火杀c138 作火杀 → 6号用5，7号用6，3号用7，4号用8
- ★枪出如龙 闪避c099 作雷杀 → 6号用9，7号用10，3号用11，4号用12
- 13. ★调兵遣将 c029 → 6号 可附 --victim 7
- 14. ★调兵遣将 c029 → 7号 可附 --victim 8/6
- 15. ★调兵遣将 c029 → 1号 可附 --victim 2/8
- 16. ★调兵遣将 c029 → 2号 可附 --victim 3/4/5/6/7/8/1
- 17. ★调兵遣将 c029 → 3号 可附 --victim 4/1/2
- 18. ★调兵遣将 c029 → 4号 可附 --victim 3
- 19. ★夺粮劫营 c102 → 6号 可附 --take hand(暗手牌)
- 20. ★夺粮劫营 c102 → 7号 可附 --take hand(暗手牌)
- 21. ★夺粮劫营 c102 → 3号 可附 --take hand(暗手牌)/c145(赤兔)
- 22. ★夺粮劫营 c102 → 4号 可附 --take hand(暗手牌)
- ★劝学赠牌 → 1号用23
- 24. 结束出牌

</details>


**原始思考**　dsh #694 · L14 · 243 字

> Now 火杀 4号 option 8. --say: "四号，你让我亮枪，我就亮这一枪——火杀冲你，顺带请八号一起烤。" 39 chars? 四1号2，3你4让5我6亮7枪8，9我10就11亮12这13一14枪15—16—17火18杀19冲20你21，22顺23带24请25八26号27一28起29烤30。 ~30. Fine.
> 
> Note: "链子已挂四八，火杀压四号：他闪不闪都要么掉血连带八号，要么交一张闪；内奸先帮主方削反。" ~44. Execute choose 52 8.

**调用 3**　输出 L15

**#365 · 5号打出【火杀】 → 4号**　`python game.py choose 52 8`
- 台词 --say「四号，你让我亮枪，我就亮这一枪——火杀冲你，顺带请八号一起烤。」
- 心声 --note「链子已挂四八，火杀压四号：他闪不闪都要么掉血连带八号，要么交一张闪；内奸先帮主方削反。」

**返回 3**　输出 L16　动作已执行！当前转为等待其他选手（dodge）。

<details><summary>两醒之间 · 至 seat5_0006 前 · 她当时不知道细节 · 回放背景 6 条</summary>

- #356 5号打出【连环】 → 4号、8号
- #358 4号进入连环
- #360 8号进入连环
- #365 5号打出【火杀】 → 4号
- #370 4号响应【闪避】（闪避）
- #372 4号抵消5号的【火杀】

</details>

<a id="seat5_0006"></a>

## seat5_0006　第 1 轮 · 出牌

**刚看到 · 简报截至 #374**

- R1 出牌 · 回合归属5号
- 余杀 0
- 手牌 6 张 ＋[c093]水3·闪避，－[c138]火4·火杀
- 4号 手牌5/5→4/5
- 简报战报 · #364 5号说「四号，你让我亮枪，我就亮这一枪——火杀冲你，顺带请八号一起烤。」　#365 5号打出【火杀】 → 4号　#367 5号获得1张牌（枪出如龙）　#370 4号打出【闪避】　#372 4号抵消5号的杀

<details><summary>可选 · 窗口 54 · 全部 12 项</summary>

- 单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。
- 1. ★调兵遣将 c029 → 6号 可附 --victim 7
- 2. ★调兵遣将 c029 → 7号 可附 --victim 8/6
- 3. ★调兵遣将 c029 → 1号 可附 --victim 2/8
- 4. ★调兵遣将 c029 → 2号 可附 --victim 3/4/5/6/7/8/1
- 5. ★调兵遣将 c029 → 3号 可附 --victim 4/1/2
- 6. ★调兵遣将 c029 → 4号 可附 --victim 3
- 7. ★夺粮劫营 c102 → 6号 可附 --take hand(暗手牌)
- 8. ★夺粮劫营 c102 → 7号 可附 --take hand(暗手牌)
- 9. ★夺粮劫营 c102 → 3号 可附 --take hand(暗手牌)/c145(赤兔)
- 10. ★夺粮劫营 c102 → 4号 可附 --take hand(暗手牌)
- ★劝学赠牌 → 1号用11
- 12. 结束出牌

</details>


**原始思考**　dsh #713 · L4 · 3,325 字

> 4号 dodged with 闪, chain no damage. I drew 1 from 枪出如龙 (hand now 6: 桃, 雷杀, 调兵, 夺粮, 闪x2). 7 cards? Display hand 6: 桃, 雷杀, 调兵, 夺粮, 闪, 闪 =6.
> 
> Now: 夺粮劫营 steal 3号's 赤兔 (option 9) or another. Options only 夺粮 (distance1), 调兵, 劝学赠牌, end.
> 
> Also 劝学赠牌 → 1号 (option 11): give card to 主. 主 asked for a card. Could give 主 one card (maybe 雷杀) and get a card back? Actually the skill: "其他角色出牌阶段限1次，其可以交给你至少1张手牌，然后你可以交还其任意张手牌。" 主 may return any number of cards (could be 0). 2号 gave 1 and got 1 back. If I give 主 1 card, 主 likely returns 1 (good faith). It also builds trust and fulfills his request "谁给我一张牌，我下轮刀不找他". I planned to give. Which card to give? 雷杀 (I have 火? used; now 雷杀 + 2 闪 + 桃 + 调兵 + 夺粮). Give 雷杀? 主 can use offense; as 内奸 giving 主 a kill card strengthens 主 slightly. Could give 调兵 (tactic, 主 can use 调兵 to make others kill). Or give 夺粮. Hmm give 雷杀 maybe; 主 will return a card (probably random/other). Could give 闪? I only have 2 闪 for defense; keep. Give 雷杀 is fine (I still have 夺粮/调兵 for utility, 2 闪+桃+飒露紫 for defense). Actually 主 asked for a card—giving 雷杀 is generous looking. 
> 
> But wait: if I give a card to 主, hand 6→5, then 主 returns maybe 1 →6. Then 夺粮: -1+1 =6. Then discard to 3 (discard 3). Hmm.
> 
> Should I use 调兵遣将? Options:
> - →2号 victim 8号: forces 2号 (忠) to attack 8号 (rebel) or give me card. Good for 主 side, looks loyal.
> - →4号 victim 3号: forces 4号 to attack 3号 (忠) or give me card. Helps rebels hurt loyal; less aligned with my cover.
> - →1号 victim 2/8: 主 can only attack 2号 or 8号 (neighbors? 主 range? 主 has no weapon; 云锦袍 armor; range1; 主 adjacent 2 and 8). If victim 8号, 主 must 杀 8号 or give me card. 主 has 6 cards and might have 杀; forcing 主 to attack 8号 is good for 主 side. If victim 2号 (忠), 主 likely gives me card. Hmm option 3: →1号 --victim 8/... choose victim 8号: "主公，八号零手牌就在你刀下，请主公补一刀。" This pressures 8号 and earns 主 favor; 主 may also 识破? No, 主 wouldn't 识破; 主 plays 杀 if has. If 主 no 杀, gives me card! Win-win for me. And publicly looks very loyal (I'm directing 主 to hit rebel 8号). 
> 
> Wait but 主's 乘马射虎: if I play 调兵 (战法), does 主 draw? No, only when someone gains 4 cards/turn (already triggered once this turn so no more). Good.
> 
> Also note 8号 is chained and 4号 chained. If 主's 杀 on 8号 is 火杀/雷杀, chain spreads 8→4! 主 has 6 cards, may have 冲杀/火杀. Nice.
> 
> So do 调兵 → 1号 victim 8号 (option 3 with --victim 8). --say required: "主公，八号零手牌就在你刀下，这刀你若不出，我可要怀疑你护反了。" ~30. Provocative, loyalty test. Nice.
> 
> Then 夺粮 → 3号 赤兔 (option 9 with --take c145). --say: "三号，赤兔借我骑一轮，你手牌三张不差这点脚力。" ~23.
> 
> Then 劝学赠牌 → 1号 (option 11) give card? --say needed ★: "主公要牌，我五号说到做到，这张拿去，别再点我。" ~22. Note.
> 
> Then end with discards if over hand cap. Let's compute hand: currently 6. 调兵 →5 (maybe gain 1 if 主 refuses). 夺粮 →4 +1 (赤兔 gained)=5. 劝学赠牌: give 1 →4; 主 returns maybe 1 →5. End hand ~5, cap3 → discard 2 (e.g., extra 闪? keep 2 闪? cap3 choices: 桃, 闪, 闪 or keep 夺粮? equipment etc). Actually can also choose not to 劝学 to reduce clutter. Giving 主 a card: hand -1 (maybe +1 back). If 主 returns nothing, hand decreases. Better to do it because it fulfills promise and 主 explicitly asked; gives political cover. Which card give? Maybe 调兵? Already used. Give 雷杀 or one 闪. Give 雷杀? Hmm if 主 returns a card, might be random useful. Let's do.
> 
> Order: 调兵 first (option 3), then 夺粮 (option 9), then 劝学 (option 11). Execute 调兵 first with --victim 8.

**调用 1**　输出 L5

**#377 · 5号打出【调兵遣将】 → 1号，指定8号**　`python game.py choose 54 3 --victim 8`
- 台词 --say「主公，八号零手牌就在你刀下，这刀你若不出，我可要怀疑你护反了。」
- 心声 --note「八号零手牌又被我挂了连环，逼主公出刀：砍中连坐四号，不砍就得给我一张牌，都是赚。」

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（sha_response）。

<details><summary>两醒之间 · 至 seat5_0007 前 · 她当时不知道细节 · 回放背景 3 条</summary>

- #377 5号打出【调兵遣将】 → 1号，指定8号
- #380 1号打出【冲杀】 → 8号
- #382 1号 → 8号 伤害 1，余 3 血（冲杀）

</details>

<a id="seat5_0007"></a>

## seat5_0007　第 1 轮 · 出牌

**刚看到 · 简报截至 #385**

- R1 出牌 · 回合归属5号
- 手牌 5 张 －[c029]金6·调兵遣将
- 1号 手牌6/4→5/4
- 5号（自己）手牌6/3→5/3
- 8号 体力4/6→3/6
- 简报战报 · #376 5号说「主公，八号零手牌就在你刀下，这刀你若不出，我可要怀疑你护反了。」　#377 5号打出【调兵遣将】 → 1号　#380 1号打出【冲杀】 → 8号　#382 1号→8号受到1点伤害（冲杀）
- 可选 · 窗口 56 · 全部 6 项　单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。 ｜ 1. ★夺粮劫营 c102 → 6号 可附 --take hand(暗手牌) ｜ 2. ★夺粮劫营 c102 → 7号 可附 --take hand(暗手牌) ｜ 3. ★夺粮劫营 c102 → 3号 可附 --take hand(暗手牌)/c145(赤兔) ｜ 4. ★夺粮劫营 c102 → 4号 可附 --take hand(暗手牌) ｜ ★劝学赠牌 → 1号用5 ｜ 6. 结束出牌

**原始思考**　dsh #732 · L4 · 336 字

> 主 played 冲杀 on 8号, 8号 took 1 → 3/6. Chain remained? 冲杀 normal damage doesn't propagate. Both 4 and 8 still 连环 (8号 shown 连环 yes, 4号 连环 yes). Hand now 5: 桃, 雷杀, 夺粮, 闪, 闪. 
> 
> Next: 夺粮劫营 → 3号 赤兔 (option 3 with --take c145). --say: "三号，赤兔留在你脚下太招风，我先骑走替你挡挡灾。" ~24. Note: "夺三号赤兔既断他摸牌又补我机动；内奸留桃和双闪过回合，残局再收。" 
> 
> Then 劝学赠牌 maybe. Let's do 夺粮 first.

**调用 1**　输出 L5

**#388 · 5号打出【夺粮劫营】 → 3号**　`python game.py choose 56 3 --take c145`
- 台词 --say「三号，赤兔留在你脚下太招风，我先骑走替你挡挡灾。」
- 心声 --note「夺三号赤兔，断他下轮白摸一张还补我机动；留桃和双闪过回合，残局再收。」

**返回 1**　输出 L6

- 动作已执行，仍轮到你继续行动（当前阶段：play）。
- R1 出牌 · 回合归属5号
- 手牌 5 张 ＋[c145]火5·赤兔，－[c102]水5·夺粮劫营
- 3号 装备清空
- 简报战报 · #387 5号说「三号，赤兔留在你脚下太招风，我先骑走替你挡挡灾。」　#388 5号打出【夺粮劫营】 → 3号　#390 5号→3号取赤兔　#391 5号获得1张牌（夺粮劫营）
- 可选 · 窗口 57 · 全部 3 项　1. 赤兔 c145 ｜ ★劝学赠牌 → 1号用2 ｜ 3. 结束出牌

**原始思考**　dsh #740 · L9 · 574 字

> Hand 5: 桃, 雷杀, 闪, 闪, 赤兔. I can equip 赤兔 (option 1) → hand 4, gives start-turn draw. Do it. Then 劝学赠牌 → 1号 (give card, maybe get one back, earns 主 trust). Hand: after equipping 赤兔, 4 cards: 桃, 雷杀, 闪, 闪. Then give 主 one card: give 雷杀? or 桃? Giving 桃 is bad; 闪 keep both? If give 雷杀, hand 3 (桃, 闪, 闪) → hand limit 3 exactly! And 主 may return a card (giving me extra card). That would be clean. Give 雷杀 to 主. But wait 劝学赠牌 requires --say (★). Do equip 赤兔 first (option 1), then 劝学赠牌 (window changes; check). Note for equip: "戴上赤兔每轮多摸一张，手牌压到四张；雷杀留给主公换忠名。" 
> 
> Let's do equip first.

**调用 2**　输出 L10

**#395 · 5号打出【赤兔】 → 5号**　`python game.py choose 57 1`
- 心声 --note「戴上赤兔每轮多摸一张，手牌压到四张；雷杀留给主公换忠名。」

**返回 2**　输出 L11

- 动作已执行，仍轮到你继续行动（当前阶段：select）。
- R1 选牌 · 回合归属5号
- 手牌 4 张 －[c145]火5·赤兔
- 选牌 · 事由 选择替换装备，需选 1，最少 1，最多 1，已选 无
- 5号（自己）手牌5/3→4/3
- 简报战报 · #395 5号打出【赤兔】 → 5号
- 可选 · 窗口 58　1. 选择替换装备 [c075]木7·飒露紫 ｜ 2. 选择替换装备 [c045]木1·爪黄飞电 ｜ 3. 选择替换装备 [c063]木5·盗骊

**原始思考**　dsh #748 · L14 · 743 字

> Equipment slots full (3): 飒露紫, 爪黄飞电, 盗骊. To equip 赤兔 (mount) must replace one. Which to replace? 飒露紫 is life-saving (revive), keep. 爪黄飞电 (end phase draw 1) vs 盗骊 (on equip drew 2, now equipped, any ongoing effect? "装备，摸2张牌" — one-time; after equipped no ongoing effect probably. Hmm 盗骊 is just a mount card with on-equip draw 2? Or maybe mount's ongoing? Card list: "盗骊 装备，摸2张牌" likely on play draw 2 only, no ongoing. 爪黄飞电 "回合结束时，摸1张牌" ongoing draw each turn—valuable! 赤兔 "回合开始时，摸1张牌" ongoing draw each turn—same value as 爪黄. So replace 盗骊 (one-time effect done) with 赤兔. Option 3.
> 
> Wait but 赤兔's ongoing start-turn draw is good; 爪黄 end-phase draw also good; can I have both? Slots 3: 飒露紫 + 赤兔 + 爪黄 would be ideal, replacing 盗骊. Yes option 3.

**调用 3**　输出 L15

**#398 · 选择替换装备 [c063]木5·盗骊**　`python game.py choose 58 3`
- 心声 --note「盗骊摸两张的效果已到手，腾格子换赤兔，每轮开始多摸一牌。」

**返回 3**　输出 L16

- 动作已执行，仍轮到你继续行动（当前阶段：play）。
- R1 出牌 · 回合归属5号
- 5号（自己）装备[c075]木7·飒露紫、[c045]木1·爪黄飞电、[c145]火5·赤兔
- 简报战报 · #399 5号弃置1张牌（替换装备）　#401 5号装备【赤兔】
- 可选 · 窗口 59 · 全部 2 项　★劝学赠牌 → 1号用1 ｜ 2. 结束出牌

**原始思考**　dsh #756 · L19 · 524 字

> Now hand 4: 桃, 雷杀, 闪, 闪. Options: 劝学赠牌 → 1号 (option 1) or end. If I end now, hand 4 > cap 3, will need discard 1 (probably 雷杀 or a 闪). 主 asked "谁肯给一张牌，我下轮刀不找他". Giving 雷杀 to 主 via 劝学赠牌: hand 3, meets cap; 主 gets a 雷杀 and may return a card (likely 1). Good politically and avoids discard. Let's do 劝学赠牌. ★ needs --say: "主公开口要牌，我五号说到做到，这张拿去，别再拿我当靶子。" ~26. Note: "给主公一张雷杀兑现承诺，既换他下轮不砍我，也把手牌压到三张上限。" 
> 
> Then possibly select card to give? The skill says "交给你至少1张手牌" - choose which card (probably select window). Let's execute 59 1.

**调用 4**　输出 L20

**#405 · 5号发动【劝学赠牌】 → 1号**　`python game.py choose 59 1`
- 台词 --say「主公开口要牌，我五号说到做到，这张拿去，别再拿我当靶子。」
- 心声 --note「给主公一张雷杀兑现承诺，既换他下轮不砍我，也把手牌压到三张上限。」

**返回 4**　输出 L21

- 动作已执行，仍轮到你继续行动（当前阶段：select）。
- R1 选牌 · 回合归属5号
- 选牌 · 事由 劝学赠牌，需选 4，最少 1，最多 4，已选 无
- 简报战报 · #404 5号说「主公开口要牌，我五号说到做到，这张拿去，别再拿我当靶子。」　#405 5号发动【劝学赠牌】 → 1号
- 可选 · 窗口 60　可一次选完：python game.py select 60 编号1,编号2 --note "理由"（选 1～4 张） ｜ 1. 劝学赠牌 [c041]木1·蟠桃 ｜ 2. 劝学赠牌 [c017]金4·雷杀 ｜ 3. 劝学赠牌 [c099]水4·闪避 ｜ 4. 劝学赠牌 [c093]水3·闪避

**原始思考**　dsh #764 · L24 · 162 字

> Select which cards to give 主: need 1 to 4. Give 雷杀 c017 only (option 2). Command: choose 60 2 --note. But maybe select command? choose 60 2 works per list. Do it.

**调用 5**　输出 L25

**#407 · 劝学赠牌 [c017]金4·雷杀**　`python game.py choose 60 2`
- 心声 --note「只给雷杀，桃和两张闪留着保命；仁至义尽又不掏空自己。」

**返回 5**　输出 L26

- 动作已执行，仍轮到你继续行动（当前阶段：select）。
- R1 选牌 · 回合归属5号
- 选牌 · 事由 劝学赠牌，需选 3，最少 0，最多 3，已选 c017
- 可选 · 窗口 61　可一次选完：python game.py select 61 编号1,编号2 --note "理由"（选 0～3 张） ｜ 1. 劝学赠牌 [c041]木1·蟠桃 ｜ 2. 劝学赠牌 [c099]水4·闪避 ｜ 3. 劝学赠牌 [c093]水3·闪避 ｜ 4. 确定已选

**原始思考**　dsh #772 · L29 · 1,235 字

> Now 主 chooses cards to return to me (0-3 from my selection? Wait it says "劝学赠牌 [我的 remaining 3 cards]" - I selected c017 (雷杀) given; now window 61 seems to let me confirm which of MY remaining cards to give? Hmm "可一次选完 select 61 编号... 选0~3张" and options are my remaining 桃/闪/闪, plus 确定已选 → choose 61 4. Wait maybe this window is 主 returning cards? No, options show my cards: 桃, 闪, 闪; the skill says "交给你至少1张手牌，然后你可以交还其任意张手牌" — it's 主's choice to return cards from 主's hand, not my cards. But the select window shows MY cards because I'm choosing which cards of MINE to give? I already selected c017. Now window 61 asks "选0~3张" from remaining? Maybe I select additional cards to give 主 (up to 3) or confirm 0? Since I already gave 雷杀, now window 61 maybe selects what to give? Hmm actually maybe the previous window 60 was selecting which hand cards to give (I chose c017); now window 61 is selecting which cards to... keep? Wait the options are my remaining hand cards (桃, 闪, 闪). "劝学赠牌 [c041]蟠桃 → choose 61 1..." maybe it's letting me select which of these to ALSO give? min 0 max 3, and confirm → choose 61 4. Since I only want to give 雷杀, confirm with 0 additional: choose 61 4 (确定已选). Let's do choose 61 4 --note "只送一张雷杀，其余自留，确认提交。"

**调用 6**　输出 L30

**#409 · 确定已选**　`python game.py choose 61 4`
- 心声 --note「只送一张雷杀，桃和两张闪自留保命，确认提交。」

**返回 6**　输出 L31　动作已执行！当前转为等待其他选手（select）。

<details><summary>两醒之间 · 至 seat5_0008 前 · 她当时不知道细节 · 回放背景 6 条</summary>

- #388 5号打出【夺粮劫营】 → 3号
- #390 5号从3号取牌（夺粮劫营）
- #395 5号打出【赤兔】 → 5号
- #405 5号发动【劝学赠牌】 → 1号
- #410 5号交给1号 1 张牌（劝学赠牌）
- #418 1号交给5号 1 张牌（劝学还牌）

</details>

<a id="seat5_0008"></a>

## seat5_0008　第 1 轮 · 出牌

**刚看到 · 简报截至 #421**

- R1 出牌 · 回合归属5号
- 简报战报 · #410 5号交给1号1张牌　#412 1号获得1张牌（劝学赠牌）　#418 1号交给5号1张牌　#420 5号获得1张牌（劝学还牌）
- 可选 · 窗口 64 · 全部 1 项　1. 结束出牌

**原始思考**　dsh #791 · L4 · 477 字

> 主 returned a card: I got c017 雷杀 back! (hand: 桃, 闪, 闪, 雷杀). So main returned the same or another 雷杀. Hand 4 > cap 3, need discard 1? Options only "1. 结束出牌" — maybe discard happens in discard phase. So end now; then discard window.
> 
> Note: "给主雷杀又换回一张雷杀，等于白换信任；现在四张牌，弃牌阶段留桃双闪，雷杀或弃一张。" Hmm if I have 桃+闪+闪+雷杀, cap3, discard 雷杀? Or discard a 闪 and keep 雷杀? As 内奸 at 6HP with 飒露紫, keeping 桃+闪+闪 safer. Discard 雷杀. But maybe 主 returns 雷杀 intentionally as exchange, fine.
> 
> End command.

**调用 1**　输出 L5

**#423 · 结束出牌**　`python game.py choose 64 1`
- 心声 --note「给主雷杀又换回雷杀，等于白换忠心；手牌四张超限，弃牌留桃加双闪，残局保命要紧。」

**返回 1**　输出 L6

- 动作已执行，仍轮到你继续行动（当前阶段：discard）。
- R1 弃牌 · 回合归属5号
- 弃牌 · 事由 弃至手限，需选 1，最少 1，最多 1，已选 无
- 可选　一次弃足1张，替换为实际编号。可弃：c041 c099 c093 c017

**原始思考**　dsh #799 · L9 · 79 字

> Discard 雷杀 c017. Command: discard c017 --note "弃雷杀留桃和双闪，装备栏有飒露紫赤兔爪黄，先站稳内奸不败之地。"

**调用 2**　输出 L10

**#426 · 弃牌**　`python game.py discard c017`
- 心声 --note「弃雷杀留桃和双闪，装备有飒露紫赤兔爪黄，先站稳内奸不败之地。」

**返回 2**　输出 L11　动作已执行！当前转为等待其他选手（play）。

<details><summary>两醒之间 · 至 seat5_0009 前 · 她当时不知道细节 · 回放背景 35 条</summary>

- #442 6号发动【九伐中原】
- #445 1号发动【乘马射虎】
- #449 6号打出【轩辕剑】 → 6号
- #454 6号打出【怒气】 → 6号
- #459 6号发动【天水麒麟儿】 → 2号
- #464 6号打出【调兵遣将】（连环转） → 2号，指定1号
- #472 2号交给6号 1 张牌（调兵遣将）
- #479 6号打出【阵前对决】 → 1号
- #484 1号响应【草船借箭】（草船借箭） → 1号
- #488 6号识破【草船借箭】 → 1号
- #491 6号 → 1号 伤害 1，余 5 血（阵前对决）
- #495 7号发动【刮骨疗毒】 → 1号
- #496 7号 → 1号 回复 1，现 6 血（刮骨疗毒）
- #501 6号打出【夺粮劫营】 → 7号
- #503 6号从7号取牌（夺粮劫营）
- #508 6号打出【绝影】 → 6号
- #514 6号打出【冲杀】 → 7号
- #516 6号 → 7号 伤害 2，余 2 血（冲杀）
- #541 7号打出【久旱】 → 1号
- #545 7号发动【青囊妙手】 → 7号
- #546 7号 → 7号 回复 1，现 3 血（青囊妙手）
- #552 7号打出【烈火焚城】 → 1号
- #560 7号 → 1号 伤害 1，余 5 血（烈火焚城）
- #571 1号发动【乘马射虎】
- #582 8号打出【夺粮劫营】 → 1号
- #586 8号从1号取牌（夺粮劫营）
- #591 8号打出【鸣鸿刀】 → 8号
- #597 8号打出【火杀】 → 1号
- #599 8号 → 1号 伤害 1，余 4 血（火杀）
- #604 8号打出【烽火狼烟】 → 1号、2号、3号、4号、5号、6号、7号
- #608 8号 → 1号 伤害 1，余 3 血（烽火狼烟）
- #616 8号 → 2号 伤害 1，余 3 血（烽火狼烟）
- #622 8号 → 3号 伤害 1，余 4 血（烽火狼烟）
- #624 3号发动【天不负我】
- #635 8号 → 4号 伤害 1，余 4 血（烽火狼烟）

</details>

<a id="seat5_0009"></a>

## seat5_0009　第 1 轮 · 出杀响应

**刚看到 · 简报截至 #640**

- R1 出杀响应 · 回合归属8号
- 手牌 4 张 ＋[c004]金1·方天画戟，－[c017]金4·雷杀
- 出杀响应 · 来源 8号，事由 烽火狼烟
- 1号 体力6/6→3/6 · 手牌5/4→0/4 · 装备清空 · 卜卦久旱
- 2号 体力4/4→3/4 · 手牌5/5→4/5
- 3号 体力5/5→4/5 · 手牌3/4→4/4
- 4号 体力5/5→4/5
- 6号 手牌4/3→2/2 · 装备[c003]金1·轩辕剑、[c065]木5·绝影
- 7号 体力4/4→3/4 · 手牌3/4→1/4
- 8号 手牌0/3→3/3 · 装备[c040]金8·鸣鸿刀
- 简报战报 · #427 5号弃置1张牌（弃牌阶段）　#430 5号获得1张牌（爪黄飞电）　#433 6号回合开始　#436 6号获得2张牌（摸牌阶段）　#441 6号说「八号已被二五打到零牌，主公还要追？三号攥三张看戏，才该先验。」　#442 6号发动【九伐中原】
- 简报战报 · #443 6号获得2张牌（九伐中原）　#445 1号发动【乘马射虎】　#446 1号获得1张牌（乘马射虎）　#449 6号打出【轩辕剑】 → 6号　#451 6号装备【轩辕剑】　#454 6号打出【怒气】 → 6号
- 简报战报 · #458 6号说「二号，护主不是只砍八号；你敢不敢把刀转去三号？不出就交牌。」　#459 6号发动【天水麒麟儿】 → 2号　#464 6号打出【调兵遣将】 → 2号　#472 2号交给6号1张牌　#474 6号获得1张牌（调兵遣将）
- 简报战报 · #478 6号说「主公，二五都给你上供，我看看六张牌里有几张杀；别只靠忠臣挡刀。」　#479 6号打出【阵前对决】 → 1号　#484 1号打出【草船借箭】 → 1号　#487 6号说「草船能借箭，借不走这场对决；主公，六张牌里该亮杀了。」
- 简报战报 · #488 6号打出【识破】 → 1号　#490 1号的草船借箭被识破　#491 6号→1号受到1点伤害（阵前对决）　#495 7号发动【刮骨疗毒】 → 1号　#496 7号→1号回复1点体力（刮骨疗毒）
- 简报战报 · #500 6号说「华佗，你救八号又救主公，到底站哪边？先把牌交来，再给自己留药。」　#501 6号打出【夺粮劫营】 → 7号　#503 6号→7号取暗手牌　#504 6号获得1张牌（夺粮劫营）　#508 6号打出【绝影】 → 6号　#510 6号装备【绝影】
- 简报战报 · #513 6号说「华佗，主公那口血你既然补了，这一刀就替他受；看你还能救谁。」　#514 6号打出【冲杀】 → 7号　#516 6号→7号受到2点伤害（冲杀）　#527 7号回合开始　#530 7号获得2张牌（摸牌阶段）　#535 7号弃置1张牌（连环重铸）
- 简报战报 · #537 7号获得1张牌（连环重铸）　#540 7号说「姜维，我封了孙权五张牌，你倒砍我两血？关羽，这回别找错人。」　#541 7号打出【久旱】 → 1号　#545 7号发动【青囊妙手】 → 7号　#546 7号→7号回复1点体力（青囊妙手）
- 简报战报 · #548 7号→1号贴久旱　#551 7号说「孙权，五张牌我替你收着。你连射关羽三次，猜他还肯替你挡火吗？」　#552 7号打出【烈火焚城】 → 1号　#556 7号弃置1张牌（烈火焚城）　#558 1号销毁1张牌（烈火焚城）
- 简报战报 · #560 7号→1号受到1点伤害（烈火焚城）　#568 8号回合开始　#569 8号获得4张牌（刮骨疗毒归还）　#571 1号发动【乘马射虎】　#572 1号获得1张牌（乘马射虎）　#576 8号获得2张牌（摸牌阶段）
- 简报战报 · #581 8号说「孙权，射我三箭还要我护主？先把你最后一张牌交出来。」　#582 8号打出【夺粮劫营】 → 1号　#586 8号→1号取暗手牌　#587 8号获得1张牌（夺粮劫营）　#591 8号打出【鸣鸿刀】 → 8号　#593 8号装备【鸣鸿刀】
- 简报战报 · #596 8号说「空手的孙权，这记火杀要两张闪，你一张都没有。」　#597 8号打出【火杀】 → 1号　#599 8号→1号受到1点伤害（火杀）　#603 8号说「烽火点起来，孙权空手接不住；护主的几位，拿杀来证明自己。」　#604 8号打出【烽火狼烟】
- 简报战报 · #608 8号→1号受到1点伤害（烽火狼烟）　#616 8号→2号受到1点伤害（烽火狼烟）　#622 8号→3号受到1点伤害（烽火狼烟）　#624 3号发动【天不负我】　#625 3号获得1张牌（天不负我）　#635 8号→4号受到1点伤害（烽火狼烟）
- 可选 · 窗口 108　1. 枪出如龙 闪避c099 作雷杀 ｜ 2. 枪出如龙 闪避c093 作冲杀 ｜ 3. 放弃烽火狼烟

**原始思考**　dsh #818 · L4 · 1,394 字

> 8号 used 烽火狼烟 (all others need play 杀 or take 1 dmg). I'm 5号. I have 桃, 闪x2, 方天画戟 (drawn from 爪黄飞电 at end? hand now 4: 桃, 闪, 闪, 方天画戟). I can respond with 枪出如龙: 闪避 c099 as 雷杀, or 闪避 c093 as 冲杀, or abandon (take 1 dmg). 
> 
> Options: play 闪 as 杀 (using 浑身是胆/枪出如龙) to respond to 烽火狼烟. Playing 闪 as 杀 → triggers 枪出如龙 draw 1; counts toward 七进七出 (杀/闪 count); avoids 1 damage. I could respond with 闪 as 冲杀 c093 or 雷杀 c099. Which? If I play 闪 as 雷杀... Does 烽火狼烟 require "打出1张杀" — attribute kill probably fine. Playing 雷杀 via 闪: does it trigger 枪出如龙 draw 1? "枪出如龙：出杀，摸1张牌；你的闪可以当作杀打出。" Yes draw 1. Also "七进七出": each cumulative 3 杀/闪 → hand cap+1, extra kill count. Good.
> 
> Using a 闪 to cancel 1 damage while drawing a card is great (net hand unchanged, no damage). Which one—either; keep one 闪 for defense. Actually playing one 闪 leaves 桃 + 1 闪 + 方天画戟 + drawn card. But wait 方天画戟 in hand (drawn by 爪黄飞电 at end phase? #430 5号获得1张牌（爪黄飞电） gave 方天画戟). It's a weapon; I have 3 equips filled (飒露紫, 爪黄, 赤兔) so can't equip without replacing; could discard later.
> 
> Choose 108 2 (闪 c093 as 冲杀) or option 1 (闪 c099 as 雷杀). Either; say 雷杀? Keep one 闪. No difference except 杀 type maybe for 武圣? I'll play 闪 c099 as 雷杀 (option 1). Note: "四号八号连环还在，我若吃烽火就掉血；用闪化杀响应，还能枪出如龙摸一张并推进七进七出。" Hmm playing 杀 as response doesn't target anyone; just cancels 烽火. Note ~40.
> 
> No --say needed (not ★). --note required. Let's do choose 108 1.

**调用 1**　输出 L5

**#643 · 5号响应【雷杀】（闪避转）（烽火狼烟）**　`python game.py choose 108 1`
- 心声 --note「闪化雷杀响应烽火，既不挨伤又能枪出如龙摸一张，还推进七进七出计数。」

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（wuxie）。

<details><summary>两醒之间 · 至 seat5_0010 前 · 她当时不知道细节 · 回放背景 6 条</summary>

- #642 5号发动【枪出如龙】
- #643 5号响应【雷杀】（闪避转）（烽火狼烟）
- #649 8号 → 6号 伤害 1，余 5 血（烽火狼烟）
- #655 8号 → 7号 伤害 1，余 2 血（烽火狼烟）
- #659 7号发动【刮骨疗毒】 → 7号
- #660 7号 → 7号 回复 1，现 3 血（刮骨疗毒）

</details>

<a id="seat5_0010"></a>

## seat5_0010　第 2 轮 · 圆桌

**刚看到 · 简报截至 #681**

- R2 圆桌 · 并发窗口，按本席菜单直接行动
- 手牌 4 张 ＋[c126]火2·火杀，－[c099]水4·闪避
- 本轮公开发言剩余 2 条，私聊剩余 1 条
- 上次判断回显 · 2:忠臣? 3:忠臣 4:反贼 6:反贼? 7:反贼? 8:反贼
- 本步必填 --read · 2、3、4、6、7、8 号逐席猜身份
- 6号 体力6/6→5/6
- 7号 手牌1/4→0/4
- 公聊 #669 · R2 1号：七号，你刮骨收走我五张牌，转头烈火焚城烧我，还喊关羽别找错人。六号对决我，八号抢我三刀，忠臣是这么护主的？
- 公聊 #675 · R2 2号：六号调兵逼我砍主、七号封牌烧主、八号鸣鸿烽火齐上，六七八三铁反明牌了！三号五号别分心，先集火三血连环八号和空手七号！
- 公聊 #681 · R2 3号：七号，你先救八号又救主公，随后久旱加火烧主；这究竟是医术，还是两手下注？
- 简报战报 · #642 5号发动【枪出如龙】　#643 5号打出【雷杀】　#645 5号获得1张牌（枪出如龙）　#649 8号→6号受到1点伤害（烽火狼烟）　#655 8号→7号受到1点伤害（烽火狼烟）　#659 7号发动【刮骨疗毒】 → 7号
- 简报战报 · #660 7号→7号回复1点体力（刮骨疗毒）　#667 第2轮
- 可选　【先交流再就绪】判断身份看本局证据，嘴上可记仇、玩梗。首轮可拿上局典故试探，别只点就绪。 ｜ talk ｜ whisper ｜ ready

**原始思考**　dsh #837 · L4 · 3,761 字

> Round 2 talk. State summary:
> 1号 主公 孙权 3/6, 0 cards, 久旱. Attacked by 6,7,8 heavily. 
> 2号 诸葛亮 3/4, 4 cards, 惊羽弓. Claims 忠 (护主, attacked 8号).
> 3号 曹操 4/5, 4 cards. Attacked 4号 earlier, damaged by 8号烽火 (天不负我 gained card).
> 4号 子婴 4/5, 4 cards, 连环. Attacked by 主/3, etc.
> 5号 me 6/6, 4 cards (桃, 闪, 方天画戟, 火杀). Equips 飒露紫, 爪黄, 赤兔.
> 6号 姜维 5/6, 2 cards, 轩辕剑+绝影. Clearly attacking 主 (阵前对决, 调兵 on 2号, 夺粮 7号, 冲杀 7号) → 反贼.
> 7号 华佗 3/4, 0 cards. Healed 8号 and 主, then 久旱 + 烈火焚城 on 主... mixed! He's playing both sides: healed 8号/主 then burned 主. Could be 内奸? Wait I'm 内奸. So 7号 is either 反 doing deceptive, or 忠? The game says unique 内奸 = me. So 7号 must be 忠 or 反. He healed 8号 (rebel?) and 主, then burned 主. Hmm 7号 might be 反贼 pretending. Or 忠? 6号 called him out "华佗你救八号又救主公，到底站哪边". 7号 said "姜维，我封了孙权五张牌，你倒砍我两血？关羽，这回别找错人" — 7号 burned 主 with 烈火焚城 and 久旱. Likely 反.
> 
> 8号 关羽 3/6, 3 cards, 鸣鸿刀, 连环. Clearly anti-主 (火杀, 烽火狼烟). Likely 反.
> 
> So likely rebels: 6号, 7号, 8号, and maybe 4号? That's 3 + maybe 4 = 4 rebels. Then 忠: 2号, 3号? Let's count: 主1, me 内5. Others 2,3,4,6,7,8 = 2忠 + 4反. Evidence: 6,8 definitely 反 (attacked 主). 7号 likely 反 (burned 主; but healed 主? could be 反 playing deep? or 忠? Healed 主 via 刮骨疗毒 yes #495 7号刮骨→1号回复1; then 烈火焚城 on 主 #552. Very odd. Maybe 7号 is 反 who healed to gain 主's cards? 刮骨疗毒 removes target's all hand until next turn then heal 1; 7号 timed it: removed 主公's hand (5 cards) so 主 couldn't defend, then burned. Clever rebel! Yes 7号 = 反. So 6,7,8 = 3 反. 4th rebel is likely 4号 (pressed by 主/3 early and fought back) → 4号 反. Then 2,3 = 忠.
> 
> So 主 side: 主 3/6 (0 cards, 久旱), 2号 忠 3/4 (4 cards), 3号 忠 4/5 (4 cards).
> Rebels: 4号 4/5 (4 cards, 连环), 6号 5/6 (2 cards, 轩辕剑), 7号 3/4 (0 cards), 8号 3/6 (3 cards, 鸣鸿刀, 连环).
> 
> 主 is at 3 HP with 0 cards and 久旱 (his next turn presumably already past? 久旱 attached during R1; 主's R2 turn started? Actually R2 round_talk before 主's turn? 主线 in R2 hasn't gone yet; 久旱 will apply to 主's turn? 久旱 was placed by 7号 in R1; at R2 主's turn start 卜卦 if 火/木 skip draw. So 主 may skip draw and has 0 cards! 主 3HP 0 cards, very vulnerable. Rebels could kill 主 soon → rebel win, bad for me (内奸). As 内奸, I must prevent 主 dying too soon while rebels still alive! But 主 at 3HP will be focused. I need to help 主 survive or kill some rebels first.
> 
> This is crucial: 主 3HP, 0 hand. 2号忠 and 3号忠 still alive with cards. Rebels 6,7,8,4 alive. If 主 dies now with rebels alive → rebels win, I lose. So I should protect 主 / redirect attacks to rebels. But I also must not be seen as too loyal? I'm playing loyal cover anyway. I need 主 alive. In R2 talk, 2号 calls for 集火 8号 and 7号 (rebels). I can support that. 
> 
> Public talk: as "loyal" 5号, call to protect 主 / attack 8号 (chained, 3HP) and 7号 (0 cards, 3HP). That aligns with 主 side and helps kill rebels—good for 内奸! Also need 主 healed (桃). 主 0 cards can't defend; 2号/3号 need to give 桃/护. I could save 桃 to 主 if he's dying (桃 can be played for dying chars). Good.
> 
> Talk 1: "八号三血还挂连环，六号七号八号三把刀都冲主公；主公主意：先集火八号断他鸣鸿刀，别让六号白摸牌。" ~45. Specific.
> Talk 2: "主公手牌被七号刮空，二号三号先把桃和闪往主公身上递；我五号手牌不多，但枪口只冲反贼。" ~40. Hmm "递桃" 桃 can't be given except 劝学赠牌 to 主 (yes 主's skill allows giving cards). 2号/3号 could give 主 cards in their turns via 劝学. Good suggestion.
> 
> Also whisper to 2号 or 3号? As loyal cover maybe whisper 2号: "先保主公血线，集火八号；七号刮骨存心不良，别让他坐大。" ≤40. But 2号 might not trust me. Could whisper 3号? Or whisper 6号 (rebel) to manipulate? As 内奸 maybe whisper 4号? Hmm my whisper quota 1. I think whisper 2号 (忠) coordinating to protect 主 is good, or whisper 7号/8号 to redirect? Let's whisper 2号: "主公三血零牌，先给主递牌保命；八号连环三血，先拆他。" ~26 chars. Note: "向二号忠臣示好表忠，稳住主方；实则要主活到残局，先让双方继续互耗。" Good.
> 
> Read update: 2:忠 3:忠 4:反 6:反 7:反 8:反. Use "2:忠 3:忠 4:反 6:反 7:反 8:反".
> 
> Ready.
> 
> Wait talk max 60 chars each. Fine. Execute 2 talks, whisper, ready.

**调用 1**　输出 L5

**#692 · 公聊**　`python game.py talk`
- 发出「八号三血还挂着连环，六七八三把刀都冲主公；先集火八号断鸣鸿刀，别再让六号白摸牌。」
- 心声 --note「主方劣势要先削反贼；我点八号既像护主，也能让双方继续互耗。」

**#694 · 公聊**　`python game.py talk`
- 发出「七号刮主五张牌再烧主，装什么华佗；二号三号有牌先给主公递，三血零牌挨不住。」
- 心声 --note「揭七号假救主，催二忠保主；内奸不能让主公在反贼未清前倒下。」

**#696 · 私信给2号**　`python game.py whisper 2`
- 发出「主公三血零牌，先给主递牌保命；八号连环三血，先拆他。」
- 心声 --note「向二号示好稳主方，实际要让主公撑到残局再收。」

**#698 · 圆桌就绪**　`python game.py ready`
- 小本子 --read　2号 忠臣 · 3号 忠臣 · 4号 反贼 · 6号 反贼 · 7号 反贼 · 8号 反贼

**返回 1**　输出 L6

- 公开发言已发送。
- 公开发言已发送。
- 已向 2号 发送私聊。
- 动作已执行！当前转为等待其他选手（round_talk）。

<details><summary>当时未见 · 唤醒开始后才发出的同轮消息（4 条，仅供核查）</summary>

- 当时未见 · #683 公聊 · 先于她首次提交 · 4号「主公，六号八号是被五号逼出来的——五号收我两张牌，转头就火杀我。先拿牌再捅刀的人，才是你该问的。」 → seat5_0011 开头
- 当时未见 · #700 公聊 · 在她首次提交后 · 6号「七号那手封牌我误判了；七八跟我收主，四号若真是反，也别再缠五号。」 → seat5_0011 开头
- 当时未见 · #704 公聊 · 在她首次提交后 · 8号「孙权连射我三箭，我还三刀不亏。二五要集火我尽管来，主公三血零牌，你们先算算谁的回合在前。」 → seat5_0011 开头
- 当时未见 · #708 公聊 · 在她首次提交后 · 7号「三号，我拿一血换孙权五张牌。你收了烽火却等他拿回牌才敢放，谁在两头押？」 → seat5_0011 开头

</details>

<details><summary>两醒之间 · 至 seat5_0011 前 · 她当时不知道细节 · 回放背景 12 条</summary>

- #725 1号卜卦（久旱）未中
- #734 1号打出【蟠桃】 → 1号
- #736 1号 → 1号 回复 1，现 4 血（蟠桃）
- #740 1号打出【怒气】 → 1号
- #745 1号打出【冲杀】 → 8号
- #747 1号 → 8号 伤害 2，余 1 血（冲杀）
- #754 1号打出【烽火狼烟】 → 2号、3号、4号、5号、6号、7号、8号
- #760 1号 → 2号 伤害 1，余 2 血（烽火狼烟）
- #764 1号 → 3号 伤害 1，余 3 血（烽火狼烟）
- #766 3号发动【天不负我】
- #771 3号打出【烽火狼烟】 → 4号、5号、6号、7号、8号、1号、2号
- #775 3号 → 4号 伤害 1，余 3 血（烽火狼烟）

</details>

<a id="seat5_0011"></a>

## seat5_0011　第 2 轮 · 出杀响应

**刚看到 · 简报截至 #778**

- R2 出杀响应 · 回合归属1号
- 出杀响应 · 来源 3号，事由 烽火狼烟
- 1号 体力3/6→4/6 · 手牌0/4→3/4 · 卜卦清空
- 2号 体力3/4→2/4
- 3号 体力4/5→3/5
- 4号 体力4/5→3/5
- 8号 体力3/6→1/6
- 公聊 #683 · R2 4号：主公，六号八号是被五号逼出来的——五号收我两张牌，转头就火杀我。先拿牌再捅刀的人，才是你该问的。
- 公聊 #700 · R2 6号：七号那手封牌我误判了；七八跟我收主，四号若真是反，也别再缠五号。
- 公聊 #704 · R2 8号：孙权连射我三箭，我还三刀不亏。二五要集火我尽管来，主公三血零牌，你们先算算谁的回合在前。
- 公聊 #708 · R2 7号：三号，我拿一血换孙权五张牌。你收了烽火却等他拿回牌才敢放，谁在两头押？
- 简报战报 · #721 1号回合开始　#722 1号获得5张牌（刮骨疗毒归还）　#725 1号卜卦【久旱】水5，未中　#729 1号获得2张牌（摸牌阶段）　#734 1号打出【蟠桃】 → 1号　#736 1号→1号回复1点体力（蟠桃）　#740 1号打出【怒气】 → 1号
- 简报战报 · #744 1号说「八号，上轮三刀抢光我的牌，这刀带怒先还你。手里三张，留着自己活还是替六七挡？」　#745 1号打出【冲杀】 → 8号　#747 1号→8号受到2点伤害（冲杀）
- 简报战报 · #753 1号说「烽火一起，有杀的出杀，没杀的挨一刀。七号空手，八号一血，看你们怎么替彼此挡。」　#754 1号打出【烽火狼烟】　#760 1号→2号受到1点伤害（烽火狼烟）　#764 1号→3号受到1点伤害（烽火狼烟）　#766 3号发动【天不负我】
- 简报战报 · #767 3号获得1张牌（天不负我）　#770 3号说「八号，你放的火，我原样还来；没杀就先躺下。」　#771 3号打出【烽火狼烟】　#775 3号→4号受到1点伤害（烽火狼烟）
- 可选 · 窗口 127　1. 枪出如龙 闪避c093 作冲杀 ｜ 2. 火杀c126 作火杀 ｜ 3. 放弃烽火狼烟

**原始思考**　dsh #856 · L4 · 2,264 字

> 3号 played 烽火狼烟 (all others must play 杀 or take 1). I'm 5号: options: 枪出如龙 闪 c093 as 冲杀 (draw 1), or 火杀 c126 as 火杀 (does playing 火杀 draw via 枪出如龙? yes 出杀 draw 1; playing real 火杀 keeps 闪; note 火杀 could be 识破? no, 烽火 response). Or abandon take 1 dmg.
> 
> I have 桃, 闪, 方天画戟, 火杀. Playing 火杀 to respond: triggers 枪出如龙 draw 1; keeps 闪 for defense; uses 火杀 card. Playing 闪 as 冲杀: keeps 火杀 for offense next turn (range1) and draw 1. Which better? I value 闪 for defense (but I have 桃 + 飒露紫). 火杀 is offensive, but my range 1 target 4/6/3? Range 1 targets 4号 and 6号 only. 4号 now 3/5, 6号 5/6. Hmm as 内奸 I could use 火杀 later.
> 
> Actually playing 闪 as 杀 uses 闪 (one of my two defenses; I have 桃 + 飒露紫 revive insurance + 爪黄 draw). Keeping 火杀 gives offense. Either fine. Since 7号 and 8号 are at low HP and 8号 1/6! 8号 at 1 HP, 7号 3HP, 4号 3/5, 2号 2/4, 3号 3/5. 主 4/6 with 3 cards (now maybe more). Rebels 6号 5/6, 7号 3/4, 8号 1/6, 4号 3/5. 主 side: 主 4/6, 2号 2/4, 3号 3/5.
> 
> Actually 内奸 wants 主 survive and rebels thinned. 主 at 4/6 seems okay-ish. 3号 played 烽火 hitting 4号 (and others). 
> 
> For response: avoid damage, draw card via 枪出如龙. I'll use 火杀 (option 2) since I have 桃+闪 for defense; keeps 闪 (defense) and 火杀 otherwise might be hard to use due range1. Wait keeping 闪 as 闪 good. Use 火杀 to respond → hand after: 桃, 闪, 方天画戟, draw 1. Then my turn later can use whatever.
> 
> Hmm but 火杀 is more valuable than 闪? As 赵云, 闪 can be used as 杀 too (枪出如龙: 闪可以当杀打出), so 闪 is strictly flexible: counts as both. So converting 闪 to 冲杀 and keeping 火杀? No, either way I end with 1 闪-equivalent + 火杀 or 2? Let me count: I have {桃, 闪, 方天画戟, 火杀}. If play 火杀: left {桃, 闪, 方天}, draw 1 → {桃, 闪, 方天, X}. If play 闪 as 杀: left {桃, 方天, 火杀}, draw 1 → {桃, 方天, 火杀, X}. Either way 4 cards: one of (闪 vs 火杀). 火杀 is 火杀 (can be 闪? no only 闪 can be 杀, not reverse; but 浑身是胆: 你的杀可以当作闪打出! "你的杀可以当作闪打出" — so 火杀 can be used as 闪 too! Great, 火杀 is both 杀 and 闪, while 闪 is also both via 枪出如龙. So equivalent flexibility; 火杀 has fire attribute bonus. Keep 火杀 maybe. But wait 赵云's 杀 as 闪: yes "你的杀可以当作闪打出". So 火杀 is better than plain 闪? both dual-purpose. Keep 火杀 (for fire) → play 闪 as 冲杀 (option 1) and draw. Then hand: 桃, 方天画戟, 火杀, drawn card. Good. Choose option 1.
> 
> Note: "闪化冲杀响应烽火，不挨伤还摸一张；手里留桃和火杀，火杀也能当闪，进退都有余地。" Good. No say needed.

**调用 1**　输出 L5

**#781 · 5号响应【冲杀】（闪避转）（烽火狼烟）**　`python game.py choose 127 1`
- 心声 --note「闪化冲杀响应烽火，不挨伤还摸一张；手里留桃和火杀，火杀也能当闪，进退都有余地。」

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（confirm）。

<details><summary>两醒之间 · 至 seat5_0012 前 · 她当时不知道细节 · 回放背景 12 条</summary>

- #780 5号发动【枪出如龙】
- #781 5号响应【冲杀】（闪避转）（烽火狼烟）
- #783 5号发动【七进七出】
- #786 3号 → 6号 伤害 1，余 4 血（烽火狼烟）
- #790 3号 → 7号 伤害 1，余 2 血（烽火狼烟）
- #793 8号发动【武圣义绝】
- #794 8号响应【冲杀】（烈火焚城转）（烽火狼烟）
- #798 3号 → 1号 伤害 1，余 3 血（烽火狼烟）
- #802 7号发动【刮骨疗毒】 → 1号
- #803 7号 → 1号 回复 1，现 4 血（刮骨疗毒）
- #808 2号响应【草船借箭】（草船借箭） → 2号
- #815 4号响应【火杀】（烽火狼烟）

</details>

<a id="seat5_0012"></a>

## seat5_0012　第 2 轮 · 出杀响应

**刚看到 · 简报截至 #817**

- R2 出杀响应 · 回合归属1号
- 余杀 1
- 手牌 4 张 ＋[c048]木2·多多益善，－[c093]水3·闪避
- 出杀响应 · 来源 1号，事由 烽火狼烟
- 1号 手牌3/4→0/4
- 4号 手牌4/5→3/5
- 5号（自己）手牌4/3→4/4
- 6号 体力5/6→4/6
- 7号 体力3/4→2/4
- 简报战报 · #780 5号发动【枪出如龙】　#781 5号打出【冲杀】　#783 5号发动【七进七出】　#784 5号获得1张牌（枪出如龙）　#786 3号→6号受到1点伤害（烽火狼烟）　#790 3号→7号受到1点伤害（烽火狼烟）　#793 8号发动【武圣义绝】
- 简报战报 · #794 8号打出【冲杀】　#796 8号获得1张牌（水淹七军）　#798 3号→1号受到1点伤害（烽火狼烟）　#802 7号发动【刮骨疗毒】 → 1号　#803 7号→1号回复1点体力（刮骨疗毒）　#808 2号打出【草船借箭】 → 2号
- 简报战报 · #810 2号获得1张牌（草船借箭）　#815 4号打出【火杀】
- 可选 · 窗口 135　1. 火杀c126 作火杀 ｜ 2. 放弃烽火狼烟

**原始思考**　dsh #875 · L4 · 1,446 字

> Wait, this is another 烽火狼烟? source_seat 1 (主公) — but earlier #754 1号's 烽火 was already resolved; now #771 3号's 烽火, but it hit me? Let me parse: 3号 played 烽火 at #771; resolution order? After 4号 (#775 4号受1), then 5号? Wait I responded to source 3 at prev turn. Now source_seat 1 reason 烽火狼烟 again? Hmm 1号 had played 烽火 at #754, but perhaps resolution continues? Actually #754 1号烽火 hit 2,3, then maybe 4,5...? Wait I already responded to 3号's 烽火 (source_seat 3) with 闪 as 冲杀. Now another 烽火 from 1号 (source_seat 1) — maybe 1号's 烽火 resolution resumed/order? Multiple pending 烽火. Now need respond to 1号's 烽火: use 火杀 c126 (option 1) → 枪出如龙 draws 1, avoids damage, keeps 闪? I have 桃, 方天画戟, 火杀, 多多益善. Playing 火杀 leaves 桃, 方天画戟, 多多益善 + draw 1. That's fine (I still have 桃 + 飒露紫 for survival; no 闪 but 火杀 gone; drawn card unknown). Option 2 abandon → take 1 dmg (6/6 →5/6). Better to play 火杀: no damage, draw a card, and count toward 七进七出 (already triggered at 3 cards? #783 5号发动七进七出 after playing 冲杀—hand cap increase and extra kill count). Playing another 杀 counts toward next 3.
> 
> But wait I'm at 6/6 HP; taking 1 damage is not terrible, and keeping 火杀 for my turn might be better? Drawing a card with 枪出如龙 is +1 card; playing 火杀 uses 1 card and draws 1 → net 0, no damage. Abandon: takes 1 dmg, keeps 火杀, no draw. Playing seems better (no dmg, net hand same + progress 七进七出). Do option 1. Note: "主公的烽火也得回应；再出火杀化险，枪出如龙继续摸牌，七进七出计数往前推。" Execute choose 135 1.

**调用 1**　输出 L5

**#819 · 5号响应【火杀】（烽火狼烟）**　`python game.py choose 135 1`
- 心声 --note「主公的烽火也得回应；再出火杀化险，枪出如龙继续摸牌，七进七出计数往前推。」

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（confirm）。

<details><summary>两醒之间 · 至 seat5_0013 前 · 她当时不知道细节 · 回放背景 26 条</summary>

- #819 5号响应【火杀】（烽火狼烟）
- #823 1号 → 6号 伤害 1，余 3 血（烽火狼烟）
- #827 1号 → 7号 伤害 1，余 1 血（烽火狼烟）
- #830 8号发动【武圣义绝】
- #831 8号响应【冲杀】（破阵卸甲转）（烽火狼烟）
- #842 2号发动【奇门遁甲】 → 2号、3号、4号、5号、6号、7号、8号、1号
- #858 2号发动【锦囊妙计】 → 2号
- #863 2号打出【雷杀】 → 8号
- #865 8号解除连环
- #867 4号解除连环
- #869 2号 → 8号 伤害 1，余 0 血（雷杀）
- #871 8号濒死（0 血）（雷杀）
- #877 4号响应【蟠桃】（救援） → 8号
- #879 4号 → 8号 回复 1，现 1 血（蟠桃）
- #883 2号 → 4号 伤害 1，余 2 血（雷杀） · 连环
- #887 7号发动【刮骨疗毒】 → 4号
- #888 7号 → 4号 回复 1，现 3 血（刮骨疗毒）
- #893 2号打出【上方用火】 → 7号
- #897 8号识破【上方用火】 → 7号
- #902 2号打出【蟠桃】 → 2号
- #904 2号 → 2号 回复 1，现 3 血（蟠桃）
- #909 2号打出【烽火狼烟】 → 3号、4号、5号、6号、7号、8号、1号
- #911 2号 → 3号 伤害 1，余 2 血（烽火狼烟）
- #913 3号发动【天不负我】
- #918 3号打出【烽火狼烟】 → 4号、5号、6号、7号、8号、1号、2号
- #920 3号 → 4号 伤害 1，余 2 血（烽火狼烟）

</details>

<a id="seat5_0013"></a>

## seat5_0013　第 2 轮 · 出杀响应

**刚看到 · 简报截至 #921**

- R2 出杀响应 · 回合归属2号
- 余杀 0
- 手牌 4 张 ＋[c006]金2·冲杀，－[c126]火2·火杀
- 出杀响应 · 来源 3号，事由 烽火狼烟
- 1号 手牌0/4→0/5
- 2号 体力2/4→3/4 · 手牌4/5→3/5
- 3号 体力3/5→2/5
- 4号 体力3/5→2/5 · 手牌3/5→0/5 · 解除连环
- 6号 体力4/6→3/6
- 7号 体力2/4→1/4
- 8号 手牌3/3→2/3 · 解除连环
- 简报战报 · #819 5号打出【火杀】　#821 5号获得1张牌（枪出如龙）　#823 1号→6号受到1点伤害（烽火狼烟）　#827 1号→7号受到1点伤害（烽火狼烟）　#830 8号发动【武圣义绝】　#831 8号打出【冲杀】　#833 8号获得1张牌（水淹七军）
- 简报战报 · #840 2号回合开始　#842 2号发动【奇门遁甲】　#851 2号获得2张牌（摸牌阶段）　#858 2号发动【锦囊妙计】 → 2号　#859 2号获得1张牌（锦囊妙计）
- 简报战报 · #862 2号说「惊羽弓首刀强命！八号一血三牌还挂连环，这记雷杀先送你上路，顺带把四号一起电了！」　#863 2号打出【雷杀】 → 8号　#865 8号解除连环　#867 4号解除连环　#869 2号→8号受到1点伤害（雷杀）　#871 8号重伤，求蟠桃
- 简报战报 · #877 4号打出【蟠桃】　#879 4号→8号回复1点体力（蟠桃）　#883 2号→4号受到1点伤害（雷杀）　#887 7号发动【刮骨疗毒】 → 4号　#888 7号→4号回复1点体力（刮骨疗毒）
- 简报战报 · #892 2号说「四号交桃救八号彻底跳反！七号，上局你抬走我，这局请空手一血的你先吃上方用火！」　#893 2号打出【上方用火】 → 7号　#896 8号说「诸葛亮，上局的账别算到华佗头上，这把火我替他掐了。」　#897 8号打出【识破】 → 7号
- 简报战报 · #899 7号的上方用火被识破　#902 2号打出【蟠桃】 → 2号　#904 2号→2号回复1点体力（蟠桃）　#908 2号说「八号识破救得了一次救不了第二次！借三号的烽火送空手七号上路，主公你先忍这一下！」　#909 2号打出【烽火狼烟】
- 简报战报 · #911 2号→3号受到1点伤害（烽火狼烟）　#913 3号发动【天不负我】　#914 3号获得1张牌（天不负我）　#917 3号说「四号救人，七号再奶，你们这串反贼别装了，一起吃火。」　#918 3号打出【烽火狼烟】
- 简报战报 · #920 3号→4号受到1点伤害（烽火狼烟）
- 可选 · 窗口 153　1. 冲杀c006 作冲杀 ｜ 2. 放弃烽火狼烟

**原始思考**　dsh #894 · L4 · 212 字

> Again 烽火狼烟 from 3号 (second one at #918). I have 冲杀 c006 (drawn) and 桃, 方天画戟, 多多益善. Respond with 冲杀 (option 1) → 枪出如龙 draw 1, no damage, keep 桃/多多/方天. Do it. Note: "三号又放烽火，我手里刚摸的冲杀正好顶上；枪出如龙再摸一张，仍不掉血还能攒牌。" Execute.

**调用 1**　输出 L5

**#923 · 5号响应【冲杀】（烽火狼烟）**　`python game.py choose 153 1`
- 心声 --note「三号又放烽火，刚摸的冲杀正好顶上；枪出如龙再摸一张，不掉血还能攒牌。」

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（confirm）。

<details><summary>两醒之间 · 至 seat5_0014 前 · 她当时不知道细节 · 回放背景 4 条</summary>

- #923 5号响应【冲杀】（烽火狼烟）
- #927 3号 → 6号 伤害 1，余 2 血（烽火狼烟）
- #931 3号 → 7号 伤害 1，余 0 血（烽火狼烟）
- #933 7号濒死（0 血）（烽火狼烟）

</details>

<a id="seat5_0014"></a>

## seat5_0014　第 2 轮 · 救援

**刚看到 · 简报截至 #937**

- R2 救援 · 回合归属2号
- 手牌 4 张 ＋[c053]木3·久旱，－[c006]金2·冲杀
- 救援 · 濒死席 7号，来源 3号，事由 救援
- 6号 体力3/6→2/6
- 7号 体力1/4→0/4
- 简报战报 · #923 5号打出【冲杀】　#925 5号获得1张牌（枪出如龙）　#927 3号→6号受到1点伤害（烽火狼烟）　#931 3号→7号受到1点伤害（烽火狼烟）　#933 7号重伤，求蟠桃
- 可选 · 窗口 157　1. 蟠桃c041 作蟠桃 ｜ 2. 放弃救援

**原始思考**　dsh #913 · L4 · 6,521 字

> 7号 华佗 at 0 HP dying, from 3号's 烽火狼烟. I can save with 蟠桃 (my only 桃) or abandon.
> 
> 7号 is a rebel (likely). If 7号 dies: killing 反贼 → killer (3号, 忠) draws 3 cards! That strengthens 主 side (3号 忠 gets 3 cards). As 内奸, do I want 7号 dead? Rebels: 4号 2/5 (0 cards), 6号 2/6, 8号 1/6, 7号 0/4 dying. If 7号 dies, rebels down to 3 (4,6,8) all low HP! 主 side: 主 4/6, 2号 3/4, 3号 2/5. Hmm 3号 at 2/5 but draws 3 if kills 7号 → 3号 strong. Rebels 4号 2/5 0 cards, 6号 2/6 2 cards, 8号 1/6 2 cards—rebels look nearly wiped! If rebels get wiped, I (内奸) face 主 4/6 + 2号 + 3号 → I cannot win alone! So as 内奸, I should SAVE 7号 to keep rebel side alive! Also 7号 is 华佗 healer who can heal my/others. Saving 7号 with my 桃 costs my only 桃, but prevents 3号 from drawing 3 cards (big swing) and keeps a rebel alive. Also earns 7号's goodwill (and rebels see me as maybe rebel-sympathizer? But I publicly called 7号 fake; saving him contradicts? Hmm could frame as "不能让三号白摸三张" — even loyalist logic: denying 3号? Actually 主 side would want 3号 to get 3 cards from killing rebel; as "loyal" 5号 I should NOT save 7号. Saving 7号 exposes me as balancing/内奸. But 2号/3号 know 7号 is rebel; if I save him publicly, they'd suspect me.
> 
> Alternative: don't save 7号; 3号 draws 3, rebels nearly dead. Then I'd have to somehow keep 主 alive and kill loyalists? As 内奸, if rebels all dead, I'd be against 主+2忠. Could I kill 主 then? 主 4HP, 2忠 around; tough. Maybe 主 and忠 will kill each other? No. Better keep rebels alive.
> 
> Actually wait: killing 反贼 reward: killer draws 3. 3号 (忠) drew 3 → 7 cards. 3号 2/5 HP, 主 4/6, 2号 3/4. Rebels: 4号 2/5 0 cards, 6号 2/6 2 cards, 8号 1/6 2 cards + 鸣鸿刀. Rebels are weak but not dead; 8号 1HP with 鸣鸿刀, 6号 2/6 with 轩辕剑, 4号 2/5 no cards. They could still deal damage. Hmm.
> 
> If I save 7号: spend 桃 (leaves me with no heal but 飒露紫 revive + 6HP + equips). 7号 back at 1HP, 0 cards, healer can heal. Also deny 3号 3 cards. Good for balance. But my loyalty cover gets questioned: saving a "明反" 7号 while claiming loyal is blatant. Public --say? Not ★ (dying救援 not ★ shown). I can note for audience (only观众): "不能让三号白拿三个人头牌；救七号既拖住主方，也留个残血反贼制衡，内奸要的是两败不是一边倒。" The audience sees my reasoning; other players only see I played 桃. They may suspect me as rebel (or 7号's ally), which is dangerous (2,3,主 would target me). But 2号/3号 currently in conflict with rebels; if they think I'm rebel, they'll attack me. I'm 6/6 with strong defense though.
> 
> Hmm weigh: 内奸 win requires eliminating all others. Current alive: 主(4/6, 0 cards), 2号忠(3/4, 3 cards), 3号忠(2/5, 4 cards), 4号反?(2/5,0), 5 me(6/6), 6号反(2/6), 7号反(0/dying), 8号反(1/6). If I save 7号, 7号 at 1HP, then continues? His turn later. 7号's 青囊妙手: when he plays 木 card, heal someone (or +1 max HP). He can heal. 
> 
> Also who is 4号 really? 4号 gave me cards early, now 4号 2/5 0 cards. 4号 said I took his cards then fire slashed him. 4号 likely rebel. 7号's 刮骨救4号 (#887 7号→4号回复1) — 7号 healing rebels, so 7号 rebel yes.
> 
> If I save 7号 now, rebel side retains 4 members, 主 side 3 members. 主 at 4/6 with 0 cards and no draw? Actually 主 now 4/6, 0 hand, 久旱 gone (R2 start missed). 主 drew? R2 主 had 3 cards, played 桃, 怒气, 冲杀, 烽火 → now 0 hand. Next turn 主 draws 2 only (no 赤兔 because I stole it; 白蹄乌?). So 主 is weak (4HP, 0 cards). Rebels could kill 主 soon! If 主 dies while 4 rebels alive, rebels win, I lose. So I must ensure 主 doesn't die before rebels are mostly dead. Current 主 4HP 0 cards; 2忠 3号/2号 still have cards and can defend. Rebels: 4号 0 cards 2HP, 6号 2 cards 2HP, 7号 0 cards, 8号 2 cards 1HP with 鸣鸿刀. Rebels are in bad shape (low HP, few cards). Maybe 主 side is actually about to win if 7号 dies and 3号 draws 3! That could be good for me: 3号 draws 3, rebels collapse; but then I face 主+2忠. Hmm 内奸 must then kill忠 and 主; hard but maybe 主 side will be weakened by rebels before dying.
> 
> Actually if 3号 draws 3 and becomes strong, that's bad for me too (a strong loyalist). Killing 7号 yields +3 cards to 3号, making 3号 7 cards at 2/5 HP. As 内奸, a strong 忠 is a threat. Saving 7号 denies 3号 3 cards AND keeps rebel alive to damage 忠/主. Clearly saving 7号 is better for balance, though exposes me somewhat.
> 
> But wait: 7号 is at 0/4 HP; my 蟠桃 heals 1 → 1/4. Then 7号's turn later he can heal himself with 青囊妙手 (木牌) — he has 0 cards but draws 2. Could recover.
> 
> Political risk: 2号/3号/主 see 5号 saving 明反 7号. 2号 already says "六七八三铁反明牌". 3号 said "四号救人，七号再奶，你们这串反贼别装了". If I save 7号, 3号 will call me rebel too. But 内奸 can survive being seen as rebel? 主 side would target me; I'm 6/6 with 飒露紫, 赤兔, 爪黄, hand 桃 used... I'd be at 6/6 with 3 cards. Not terrible, but dangerous. Alternatively let 7号 die quietly (never used 桃), maintain loyal cover, and 3号 gets 3 cards. Hmm.
> 
> Could I save 7号 but justify publicly? No --say for dying rescue? The options show no ★, note only (audience). Other players only see I played 桃 on 7号. They'll judge.
> 
> Strategy for 内奸: Usually stay hidden as loyal until late. Showing mercy to rebel early marks me as rebel-sympathizer. But maybe better to be seen as "中立偏主"? 2号/3号 are the real loyals; if they distrust me, fine as long as 主 trusts me? 主's view: I gave him card in R1, pressured 8号; but saving 7号 now conflicts. 
> 
> Alternatively, maybe 7号 is actually 忠? Wait unique 内奸 is me, so 7号 cannot be内. Could 7号 be 忠 who healed 主 then burned? No, attacking 主 = not忠 (unless being deceived? 7号 directly played 久旱+烈火焚城 on 主; no). So 7号 反 confirmed.
> 
> Let me think about win probability: If 7号 dies now:
> - 3号 draws 3 (killer reward for killing rebel). 3号 2/5 → 7 cards, strong.
> - Alive: 主 4/6 (0 cards), 2号忠 3/4 (3), 3号忠 2/5 (7), 4号反 2/5 (0), 6号反 2/6 (2), me 6/6 (4 cards: 桃, 方天, 多多, 久旱), 8号反 1/6 (2+鸣鸿刀).
> Rebels: 4,6,8 = 3 alive, but 4号 and 6号 at 2HP, 8号 1HP. 主 side has 主 4HP + 2忠 (2号 3HP, 3号 2HP). 2号 and 3号 low HP too! 3号 2HP with 7 cards (defenses + 桃?). If rebels focus 主 (4HP), they might still kill 主? 主 has 0 cards, but 2/3号 can give him cards (劝学? that's during their turns giving cards to 主, yes 主's skill allows other players to give cards in their play phase; 2号/3号 could donate). Also 2号/3号 can 桃 主.
> 
> As 内奸, letting 7号 die is "cleaner" for 主 side; but 3号 getting 7 cards is scary. Saving 7号 keeps 4 rebels but they're all nearly dead; 7号 at 1HP 0 cards can heal. I think saving 7号 is right to prevent 主 side snowball and keep balance. But being exposed...
> 
> Hmm could I instead not save 7号, and later use my resources to kill 3号? 3号 2/5 with 7 cards; hard. Without rebels, impossible.
> 
> I'll save 7号 with 蟠桃. Note: "不能让三号一刀白赚三张牌滚雪球；救七号既卡主方经济，又留残血反贼牵制，内奸要的就是两败俱伤。" ~45. Others won't see note. Execute choose 157 1.

**调用 1**　输出 L5

**#939 · 5号响应【蟠桃】（救援） → 7号**　`python game.py choose 157 1`
- 心声 --note「不能让三号一刀白赚三张牌滚雪球；救七号既卡主方经济，又留残血反贼牵制，内奸要的是两败俱伤。」

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（sha_response）。

<details><summary>两醒之间 · 至 seat5_0015 前 · 她当时不知道细节 · 回放背景 43 条</summary>

- #939 5号响应【蟠桃】（救援） → 7号
- #941 5号 → 7号 回复 1，现 1 血（蟠桃）
- #944 8号响应【火杀】（烽火狼烟）
- #948 3号 → 1号 伤害 1，余 3 血（烽火狼烟）
- #952 3号 → 2号 伤害 1，余 2 血（烽火狼烟）
- #956 7号发动【刮骨疗毒】 → 2号
- #957 7号 → 2号 回复 1，现 3 血（刮骨疗毒）
- #962 2号 → 4号 伤害 1，余 1 血（烽火狼烟）
- #964 2号 → 5号 伤害 1，余 5 血（烽火狼烟）
- #968 2号 → 6号 伤害 1，余 1 血（烽火狼烟）
- #974 6号发动【矢志匡汉】 → 8号
- #975 6号交给8号 4 张牌（矢志匡汉）
- #979 1号发动【乘马射虎】
- #982 8号打出【火杀】 → 1号
- #984 8号 → 1号 伤害 1，余 2 血（火杀）
- #990 2号 → 7号 伤害 1，余 0 血（烽火狼烟）
- #992 7号濒死（0 血）（烽火狼烟）
- #997 7号华佗阵亡，击杀者2号（烽火狼烟）
- #1001 3号发动【天下归心】 → 7号
- #1008 2号 → 8号 伤害 1，余 0 血（烽火狼烟）
- #1010 8号濒死（0 血）（烽火狼烟）
- #1015 8号关羽阵亡，击杀者2号（烽火狼烟）
- #1023 3号识破【烽火狼烟】 → 1号
- #1029 2号打出【破阵卸甲】 → 5号
- #1031 2号拆除5号的【飒露紫】
- #1036 2号打出【乌骓】 → 2号
- #1042 2号发动【劝学赠牌】 → 1号
- #1045 2号交给1号 2 张牌（劝学赠牌）
- #1053 1号交给2号 1 张牌（劝学还牌）
- #1063 2号发动【锦囊妙计】 → 2号
- #1078 3号打出【火杀】 → 4号
- #1080 3号 → 4号 伤害 1，余 0 血（火杀）
- #1082 4号濒死（0 血）（火杀）
- #1089 4号子婴阵亡，击杀者3号（火杀）
- #1093 3号发动【天下归心】 → 4号
- #1096 1号发动【乘马射虎】
- #1104 3号发动【挟天以令】
- #1112 6号打出【火杀】 → 1号
- #1114 6号 → 1号 伤害 1，余 1 血（火杀）
- #1119 3号发动【劝学赠牌】 → 1号
- #1122 3号交给1号 2 张牌（劝学赠牌）
- #1129 3号打出【多多益善】 → 3号
- #1137 3号打出【羽扇】 → 3号

</details>

<a id="seat5_0015"></a>

## seat5_0015　第 2 轮 · 出牌

**刚看到 · 简报截至 #1157**

- R2 出牌 · 回合归属5号
- 余杀 2
- 手牌 6 张 ＋[c113]水7·闪避、[c039]金8·开山斧、[c064]木5·白蹄乌，－[c041]木1·蟠桃
- 上次判断回显 · 2:忠臣 3:忠臣 4:反贼 6:反贼 7:反贼 8:反贼
- 本步必填 --read · 2、3、6 号逐席猜身份
- 1号 体力4/6→1/6 · 手牌0/5→5/5 · 距离3→1
- 2号 手牌3/5→4/5 · 距离2→1 · 装备[c025]金5·惊羽弓、[c070]木6·乌骓
- 3号 装备[c135]火3·羽扇
- 4号 反贼 · 离场
- 5号（自己）体力6/6→5/6 · 手牌4/4→6/4 · 装备[c045]木1·爪黄飞电、[c145]火5·赤兔
- 6号 体力2/6→1/6 · 手牌2/2→0/2 · 装备清空
- 7号 反贼 · 离场
- 8号 反贼 · 离场
- 简报战报 · #939 5号打出【蟠桃】　#941 5号→7号回复1点体力（蟠桃）　#944 8号打出【火杀】　#946 8号获得1张牌（水淹七军）　#948 3号→1号受到1点伤害（烽火狼烟）　#952 3号→2号受到1点伤害（烽火狼烟）
- 简报战报 · #956 7号发动【刮骨疗毒】 → 2号　#957 7号→2号回复1点体力（刮骨疗毒）　#962 2号→4号受到1点伤害（烽火狼烟）　#964 2号→5号受到1点伤害（烽火狼烟）　#968 2号→6号受到1点伤害（烽火狼烟）
- 简报战报 · #974 6号发动【矢志匡汉】 → 8号　#975 6号交给8号4张牌　#977 8号获得4张牌（矢志匡汉）　#979 1号发动【乘马射虎】　#980 1号获得1张牌（乘马射虎）　#982 8号打出【火杀】 → 1号　#984 8号→1号受到1点伤害（火杀）
- 简报战报 · #988 8号弃置6张牌（矢志匡汉）　#990 2号→7号受到1点伤害（烽火狼烟）　#992 7号重伤，求蟠桃　#997 7号阵亡（烽火狼烟）　#999 7号亮明反贼　#1001 3号发动【天下归心】 → 7号　#1002 3号获得1张牌（天下归心）
- 简报战报 · #1004 2号获得3张牌（击败反贼）　#1008 2号→8号受到1点伤害（烽火狼烟）　#1010 8号重伤，求蟠桃　#1015 8号阵亡（烽火狼烟）　#1017 8号亮明反贼　#1019 2号获得3张牌（击败反贼）
- 简报战报 · #1022 3号说「前面收反做得好，但这层火不能再烧主公。」　#1023 3号打出【识破】 → 1号　#1025 1号的烽火狼烟被识破　#1028 2号说「七八双反已除，三号识破护主明忠！五号你拿桃救铁反华佗彻底露馅，先扒你飒露紫！」
- 简报战报 · #1029 2号打出【破阵卸甲】 → 5号　#1031 2号→5号拆飒露紫　#1032 5号弃置1张牌（破阵卸甲）　#1036 2号打出【乌骓】 → 2号　#1038 2号装备【乌骓】
- 简报战报 · #1041 2号说「主公放心，刚收完七八赏金立刻奉上两张救命牌！三号，空手一血的四六交给你清了。」　#1042 2号发动【劝学赠牌】 → 1号　#1045 2号交给1号2张牌　#1047 1号获得2张牌（劝学赠牌）　#1053 1号交给2号1张牌
- 简报战报 · #1055 2号获得1张牌（劝学还牌）　#1063 2号发动【锦囊妙计】 → 2号　#1064 2号获得1张牌（锦囊妙计）　#1069 3号回合开始　#1072 3号获得2张牌（摸牌阶段）　#1077 3号说「四号，你救得了八号，救不了自己；这刀先清你。」
- 简报战报 · #1078 3号打出【火杀】 → 4号　#1080 3号→4号受到1点伤害（火杀）　#1082 4号重伤，求蟠桃　#1089 4号阵亡（火杀）　#1091 4号亮明反贼　#1093 3号发动【天下归心】 → 4号　#1094 3号获得2张牌（天下归心）
- 简报战报 · #1096 1号发动【乘马射虎】　#1097 1号获得1张牌（乘马射虎）　#1099 3号获得3张牌（击败反贼）　#1103 3号说「六号，你刚才逼主公对决的气势呢？现在替我打张牌看看。」　#1104 3号发动【挟天以令】
- 简报战报 · #1111 6号说「曹操，你清我三名队友，这一刀就记你账上；主公若倒，别问我为何配合。」　#1112 6号打出【火杀】 → 1号　#1114 6号→1号受到1点伤害（火杀）　#1118 3号说「主公，我清反收了不少牌，桃和识破你先拿着，别倒在姜维前面。」
- 简报战报 · #1119 3号发动【劝学赠牌】 → 1号　#1122 3号交给1号2张牌　#1124 1号获得2张牌（劝学赠牌）　#1129 3号打出【多多益善】 → 3号　#1133 3号获得2张牌（多多益善）　#1137 3号打出【羽扇】 → 3号
- 简报战报 · #1139 3号装备【羽扇】　#1146 3号弃置4张牌（弃牌阶段）　#1150 5号回合开始　#1152 5号获得1张牌（赤兔）　#1155 5号获得2张牌（摸牌阶段）
- 可选 · 窗口 196 · 全部 14 项　单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。 ｜ ★枪出如龙 闪避c113 作冲杀 → 6号用1，1号用2，2号用3，3号用4 ｜ 5. 方天画戟 c004 ｜ 6. 多多益善 c048 ｜ ★久旱 c053 → 6号用7，1号用8，2号用9，3号用10 ｜ 11. 开山斧 c039 ｜ 12. 白蹄乌 c064 ｜ ★劝学赠牌 → 1号用13 ｜ 14. 结束出牌

**原始思考**　dsh #932 · L4 · 备份补全 7671 字 · 14,501 字

> Big update. My turn R2. State:
> - 4号,7号,8号 are dead (all revealed 反贼). Wow, 3 rebels died in round 2! 4号 killed by 3号, 7号 & 8号 by 2号's 烽火? Wait 7号 died from 3号's 烽火 (2号 got kill reward?? "2号获得3张牌（击败反贼）" for 7 and 8 — odd source maybe 2号's 烽火 earlier). Anyway dead: 7,8,4 = 反贼. Alive: 主 1号, 2号 忠, 3号 忠, 5号 me 内, 6号 姜维 (反贼? 4反 total = 4,7,8 +6 = 4 rebels! So 6号 is the last 反贼).
> - 4号's identity revealed 反贼; 7,8 反贼; likely 6号 反贼 too (4 rebels confirmed: 4,6,7,8). So alive: 主 1号 孙权, 2号 诸葛亮 忠, 3号 曹操 忠, 6号 姜维 反, 5号 me 内.
> 
> Current HP/cards:
> 1号 主公 孙权 1/6 HP! 5 cards, no equips. Wait earlier 1号 at 1/6? Display says 1/6, 手牌5/5, 距离1. He got hit by 6号 火杀 (#1112 6号→1号受到1点伤害) → 主 at 1 HP! Then 3号 gave him 桃/识破 2 cards. Also 主 has 云锦袍? Not shown now (equip list []? Wait display shows no equips? "手牌5/5 距离1 []" yes no equips listed—maybe 云锦袍 lost? whatever). 主 1 HP, 5 cards.
> 2号 诸葛亮 3/4, 4 cards? display 手牌4/5, 惊羽弓 + 乌骓. Just drew 3+ for kills, gave 2 to 主, returned? 手牌4/5.
> 3号 曹操 2/5, 4 cards, 羽扇 (fire dmg +1!). Killed 4号, got 天下归心? 3号 has 4 cards. Strong.
> 6号 姜维 1/6, 0 cards. Just hit 主 with 火杀 to 1HP. 
> 5号 me 赵云 5/6 (took 1 from 2号's 烽火 at #964? Wait #964 2号→5号受到1点伤害 → I went 6→5, and I lost 飒露紫 from 2号's 破阵卸甲 #1031/#1032 5号弃置1张牌（破阵卸甲）— wait 2号 broke my 飒露紫? #1029 2号破阵卸甲→5号; #1031 2号→5号拆飒露紫? It says 拆飒露紫 but display earlier showed my equips 爪黄, 赤兔 (飒露紫 gone indeed). So I'm 5/6 no revive insurance. Hand 6: 方天画戟, 多多益善, 久旱, 闪避, 开山斧, 白蹄乌. Equips: 爪黄飞电, 赤兔. 余杀 2 (七进七出 gave +1 extra kill). 范围1. 距离: 主 1 (主 1/6 now within range!), 2号 1, 3号 1, 6号 1. All within range 1!? Distance to 主 was 3, now 1 (because 4号 dead shifts table? Dead seats removed from distance? Or 2号's mounts? Anyway 主 距离1 now.)
> 
> So now: 内奸 endgame! Alive: 主(1/6, 5 cards), 2号忠(3/4, 4 cards, 惊羽弓/乌骓), 3号忠(2/5, 4 cards, 羽扇), 6号反(1/6, 0 cards), me(5/6, 6 cards).
> 
> Win conditions: 反贼 win if 主 dies (and not only 内 alive). 内奸 win if 主 dies and only 内 alive. Right now 主 at 1 HP! If 主 dies while rebels (6号) alive → rebels win (bad for me). If I/others kill 主 while 6号 alive → reb win. So I must ensure 6号 dies BEFORE 主 dies, or 主 stays alive until 6号 gone, then kill 主 with only me alive... but 2号/3号 also must die for 内奸 sole survivor! 内奸 needs 主 dead + only 内 alive. So I must eliminate 2号, 3号, 6号, then 主. Or 主 could die when only I remain.
> 
> Current: 主 1HP, 2号 3/4 with 4 cards, 3号 2/5 with 4 cards+羽扇, 6号 1/6 with 0 cards. 6号 is my "shield"/tool: as long as 6号 alive, if 主 dies, rebels win (not me). So 主 must NOT die while 6号 alive... unless 6号 is dead simultaneously? No.
> 
> Actually if 主 dies while 6号 alive, rebel win — I lose. So I must keep 主 alive until 6号 dead. But 主 is at 1 HP with 5 cards (likely 桃/闪/识破 given 3号 gave). 6号 at 1HP 0 cards. 2号/3号 will kill 6号 soon. 
> 
> My turn now: 余杀 2, range 1, all reachable. I have 6 cards: 方天画戟, 多多益善, 久旱, 闪, 开山斧, 白蹄乌. I can:
> - 装备 方天画戟/开山斧/白蹄乌 to reduce hand? But my equip slots: currently 爪黄飞电 + 赤兔 (2/3 slots? 飒露紫 destroyed → 2 slots used). Playing 白蹄乌 (mount) would fill third slot; 开山斧/方天画戟 (weapons) would need replacement? Currently no weapon equipped? Display equips [c045]爪黄飞电、[c145]赤兔 = 2 equips. So I can equip one more (max 3 generic slots? Equipment slots may be 3 total; earlier 3 equips filled (飒露紫,爪黄,赤兔). So one free slot). Adding weapon: 方天画戟 (allows +targets by discarding) or 开山斧 (discard 1 to +1 dmg on kill!). 开山斧 is strong: 出杀, you may discard 1 card to make damage+1. I have cards to discard. 
> - 多多益善: draw 2.
> - 久旱: on a target, next turn 卜卦, if 火/木 skip draw. 
> - Kill: 余杀 2, targets any of 主/2/3/6 (all distance1). I have 闪 c113 can be used as 杀 (枪出如龙 闪作冲杀) → so effectively one kill from 闪; no other 杀 in hand! Options show only ★枪出如龙 闪避c113 作冲杀 → targets 6,1,2,3. So I have 1 available kill (from 闪), and 余杀2 means potential extra if I had another 杀 (draw via 多多益善? or 枪出如龙 draws 1 on kill).
> 
> What should I do this turn? Goal: get to final with 内奸 winning. Need remove 2号,3号,6号 and 主. Currently 主 1HP and忠 2,3号 strong-ish (3/4, 2/5). 6号 1HP 0 cards is doomed unless saved. If 6号 dies now, then alive: 主(1HP), 2号, 3号, me. Then I need kill 2忠+主 (all) alone—hard but 主 is 1HP and 2忠 lowish: 2号 3/4, 3号 2/5. If 主 stays alive at 1HP, 2忠 will protect him; but they're low HP too. Hmm.
> 
> Alternatively, keep 6号 alive? If 6号 survives to his turn (after me? order: me 5号, then 6号, then 1号 主). 6号 is next! 6号 at 1/6 0 cards; at his turn draws 2 and may attack 主 (1HP) → 主 dies → rebels win (6号 alive) → I lose! Unless 主's cards protect (5 cards incl. 桃/闪/识破). 6号 might succeed in killing 主 → rebel win. That's a disaster for me. So I must either ensure 主 survives 6号's turn, or kill 6号 now.
> 
> Wait if 6号 dies now (I kill him? I'm 内奸 but can kill rebel; killer reward 3 cards for killing 反贼!). Killing 6号 gives me 3 cards (huge!) and removes rebel win threat. That seems great: as 内奸, I should kill 6号, get 3 cards, then deal with 主+2忠. But can I kill 6号? 6号 1HP 0 cards. My 杀 (闪 as 冲杀) at 6号 would deal 1 → 6号 dying → 2号/3号/主 have 桃 and might save him! 3号 just gave 主 桃 and 识破. Would they save 6号? 2号/3号 want rebels dead, so they won't save 6号. 主 won't save rebel. So 6号 dies! I get 3 cards (击杀反贼摸3). And 3号's 天下归心? 3号 gets dead players' cards (6号 0 cards anyway). 
> 
> Wait but is 6号 actually 反贼? 4 rebels total: 4,6,7,8. 4,7,8 revealed 反. So 6号 must be 反. Yes! Killing 6号 gives me 3 cards and removes the rebel win condition threat.
> 
> But if I kill 6号, then alive: 主 1HP (5 cards), 2号 3/4 (4 cards), 3号 2/5 (4 cards, 羽扇), me (5/6, 3+3=6 cards, extra kills). Can I beat 主+2忠? 主 1HP but 5 cards likely includes 桃/闪/识破. 2号 3/4 with惊羽弓, 3号 2/5 with羽扇+火杀+1. Both忠 will target me once 6号 dead! I'm 内奸 alone vs 3. Hmm that's the classic 内奸 endgame; I have 6HP, decent cards, 2-3 kills. Maybe feasible? 主 at 1HP needs just 1 unblocked damage, but 2忠 have 桃/识破/闪 to protect and will kill me. My chance: maybe not great but that's the path.
> 
> Alternative: kill 6号? Or kill 主? Killing 主 with 6号 alive → 6号 alive → rebels win immediately (主 dies, 反贼 alive) — no, rule: 反贼方胜：主公阵亡（且非仅内奸一人存活）. If main dies and 6号 alive (rebel), rebel wins. So don't kill 主.
> 
> Could I kill 2号 or 3号 instead? 2号 3/4, 3号 2/5 (with 4 cards). Harder (3HP/2HP) and 6号 would then act and possibly kill 主 → rebels win. So must deal with 6号 either kill him or protect 主.
> 
> Killing 6号 now is clearly best? Wait: if I kill 6号, I get +3 cards (net +3), and then it's 主's turn? Turn order: 5号 (me), 6号, 1号, 2号, 3号. If 6号 dies during my turn, next is 1号 主's turn (skipping dead 6). 主 at 1HP, 5 cards, will draw 2 → 7 cards, 云锦袍? no equips, 体限+? 主 has 孙权 6HP. 主 at 1HP will heal with 桃 (has 桃/识破 from 3号) → likely back to 2-3 HP, draws cards, and attacks me! Then 2号, 3号 attack me. Very dangerous.
> 
> Wait 主's turn: he will heal and rebuild; then 2号/3号 attack me. 内奸 alone vs 3 players with 主 at low HP. Hmm.
> 
> Alternative: could I kill 6号 AND 2号/3号 this turn? 余杀2, plus 开山斧 + damage? I have 闪 as 冲杀 only 1 kill plus maybe 开山斧 discard for +1 dmg. 2杀? I have 余杀 2, but only 1 杀 card (闪). 多多益善 draws 2 could give kills. 开山斧 would let +1 dmg (kill 2 dmg). But 2号 3HP, 3号 2HP.
> 
> What if I don't kill 6号, instead kill 2号 or 3号? Then 6号 acts next and may kill 主 (bad for me) unless 主 has defense. 主 has 5 cards incl 桃/识破 given by 3号. 6号 has 0 cards +draw 2. 6号 might not have kill. Actually 6号 has 0 cards; draws 2; might not draw a 杀. Also 2号's 惊羽弓/乌骓, 3号's 羽扇... Wait 6号's turn: draws 2 cards, could have kill; can also 矢志匡汉 (give cards to 8号? dead), 九伐中原? 6号 skills: 矢志匡汉, 九伐中原, 天水麒麟儿. Unknown effects. 6号 might kill 主 (1HP) if draws kill. 主 has 5 cards likely 桃/闪/识破. 3号 said "桃和识破你先拿着" gave 主 2 cards. So 主 probably has 桃 x? and 识破; can survive 6号's single kill maybe (with 闪/桃). Risky.
> 
> As 内奸, what's the best path? Let's think about final 3: Ideally I want 主 + me + 2忠? No, 内奸 needs all others dead while 主 dies last or when only me remains. The standard endgame: keep 主 weak (1HP) and 忠 alive to kill 6号 (rebel) for me? Let 2号/3号 kill 6号 next? Turn order: me → 6号 → 主 → 2号 → 3号. If 6号 survives my turn, he acts, then 主, then 2号, then 3号. 2号/3号 will kill 6号 (1HP 0 cards) on their turns, giving them 3 cards... That's bad for me (they grow). Better I kill 6号 and take the 3 cards myself! Definitely kill 6号 for the reward. 
> 
> But then 主's turn comes immediately (after 6号's skipped). 主 1HP will heal & draw. Then 2号, 3号 focus me. I'm 5/6 with 飒露紫 gone, but 爪黄/赤兔 draw, and 6 cards + 3 reward = 9 cards, then discard to hand cap. My hand cap: 七进七出: 每累计打出3张杀或闪后，手牌上限+1. I've played several 杀/闪: R1 火杀, 闪 as 雷杀, R2 闪 as 冲杀, 冲杀, 火杀 → 5? Plus this turn 1 kill = 6; at 3 triggers hand cap +1 (cap 4 now?), at 6 another +1 (cap 5?). Display hand 6/4 currently: hand cap 4! So after 3 kills got +1 (cap 4). After 6 maybe cap 5. Good.
> 
> Plan this turn: 
> 1. 多多益善 draw 2 (find more kills/defense).
> 2. Equip 开山斧? (weapon, +1 dmg by discarding card). Equipping reduces hand; also gives weapon range? 开山斧 range maybe 3. Good.
> 3. Equip 方天画戟? maybe not needed (both weapons compete; only one weapon? slots 3 total across types: currently 2 mounts + 1 free slot; only 1 weapon can be equipped unless 云锦袍? Generic slots: 三格通用装备栏可同类叠装, 满栏自己选替换. I have 2 mounts (爪黄, 赤兔), 1 free slot → equip one weapon (开山斧 or 方天画戟). Choose 开山斧 for +1 damage (can discard card to boost kill damage +1 → kill 6号 with 2 dmg overkill? Not needed for 6号 1HP; but for 2号/3号 later, or for 主? 主 1HP + 桃? 开山斧 +1 dmg might be useful vs 2号 3HP or 3号 2HP).
>    Wait 方天画戟 could add targets by discarding cards (multiple target kill). With 余杀 2 and multiple kills? Hmm.
>    Actually 开山斧 gives damage+1 (discard 1 card) per kill? "开山斧 出杀，你可以弃置1张牌，令此杀的伤害+1" — great for 2号 (3HP) → 2 dmg.
> 4. 白蹄乌: equip mount (kill draws 3) — I have 2 mounts already (爪黄, 赤兔); 3rd slot? If I equip weapon I use 3rd slot; so can't equip 白蹄乌 unless replacing one mount. 白蹄乌: 击杀, 摸3张牌. Since I plan to kill 6号 (rebel) already gives 3 cards (rule) + 白蹄乌 would draw 3 more?! Equip 白蹄乌 replacing? Let me think: 白蹄乌 "击杀，摸3张牌" triggers when I kill someone → draw 3 additional! Combined with rebel kill reward 3 = 6 cards! That's huge. Equip 白蹄乌 (replace 爪黄? or 赤兔? Both give +1/turn; 白蹄乌 gives +3 on kill which I'm about to trigger now!). Equip 白蹄乌 replacing 爪黄飞电 (end-turn draw 1) — keep 赤兔 (start-turn draw 1) maybe. Or replace 赤兔? Both similar; keep 赤兔 (triggers start of my turn before draw; fine) or 爪黄 (end phase draws after discard - helps hand next turn). Hmm 飒露紫 gone; I have 2 mounts. Replace 爪黄飞电 with 白蹄乌 to kill 6号 and draw 3 extra. Then equips: 赤兔, 白蹄乌 + weapon 开山斧 = 3 slots full. 
> 
> Wait is 白蹄乌 a mount? Yes "白蹄乌 击杀，摸3张牌" earlier 主公 had 白蹄乌 as mount. It's a mount card. Good.
> 
> So sequence:
> 1. 多多益善 (draw 2) — maybe find 杀. 
> 2. Equip 白蹄乌 (replace 爪黄飞电) — 3rd? Actually currently 2 equips (爪黄, 赤兔), playing 白蹄乌 fills 3rd slot without replacement! Wait generic slots 3 total: 爪黄(1), 赤兔(2), 白蹄乌(3) = full 3, no weapon then. Hmm if I play 白蹄乌 as 3rd, can't equip weapon. Then 开山斧 stays in hand (discard). So choose: 白蹄乌 (3rd mount) for +3 draw on kill, or 开山斧 for +1 dmg. Drawing 3 cards upon killing 6号 is huge (finds more kills/桃/闪). But then no weapon; range stays 1 (all targets at distance 1 now, fine). I'll take 白蹄乌 for card draw. Actually wait if I replace 爪黄 with nothing and equip 开山斧 + 白蹄乌? Slots: 赤兔, 白蹄乌, 开山斧 = 3. That works if I replace 爪黄飞电 with one of them. Playing 白蹄乌 (3rd) fills; to also equip 开山斧 I'd have to replace 爪黄. So: play 白蹄乌 → select replace 爪黄飞电? That keeps 赤兔 + 白蹄乌, leaving 1 free slot for 开山斧! Yes because replacing 爪黄 keeps 2 equips then +开山斧 =3. Great: replace 爪黄飞电 with 白蹄乌, then equip 开山斧 (free 3rd slot). Equips: 赤兔, 白蹄乌, 开山斧. Lose 爪黄's end draw 1; gain 白蹄乌's kill draw 3 and 开山斧 +1 dmg. Net good since I'm killing 6号 now.
> 
> 3. Kill 6号 with 闪 as 冲杀 (枪出如龙 draws 1). 6号 1HP → dying → likely dies → I gain 3 (kill rebel reward) + 3 (白蹄乌) and 3号's 天下归心 steals 6号's cards (0 cards) no issue.
>    Wait 3号 曹操 天下归心: when other character dies, 3号 gains all their cards. 6号 has 0 cards (after draws? 6号 currently 0 cards; dies with 0). Fine.
>    Also 3号 gets 天下归心 if I kill 6号? 3号 gains 6号's cards (0). I get reward 3 + 白蹄乌 3.
> 4. After drawing 7 cards, I may have more kills; 余杀 left: 1 (used 1 of 2). With new cards, could attack 2号/3号/主? Wait killing 6号 gives cards; then I could attack 主? NO—主 death with only 内 alive? After 6号 dead, alive: 主,2号,3号,me. If I kill 主 now, 主 dies while 2号/3号 alive → who wins? Rule: 主忠方胜：消灭全部反贼和内奸（主公存活）；反贼方胜：主公阵亡（且非仅内奸一人存活）；内奸胜：主公阵亡时仅内奸一人存活。If 主 dies while 2忠 alive and 内 alive: neither 反 (no rebels alive? rebels dead) nor 内 (not only内 alive) nor 主忠 (主 dead). Hmm what happens? Rules: 反贼方胜：主公阵亡（且非仅内奸一人存活）—if 主 dies and 2忠+内 alive, not only内, so 反贼方胜 even if rebels dead?? "且非仅内奸一人存活" means if 主 dies and survivors include anyone besides 内 (e.g., 忠臣), then 反贼 win? That's the standard: if 主 dies and 内 not sole survivor, 反贼 win (even dead rebels? yes faction win). So if I kill 主 now with 2忠 alive → 反贼方胜 → I lose! So 主 must die only when 内 is sole survivor (all others dead). Therefore I cannot kill 主 until 2号 and 3号 are dead. 主 at 1HP must be kept alive (and 2忠 must be killed) — 2忠 will protect 主.
> 
> So after killing 6号, target 2号/3号. But this turn I may have more 杀 after draws; 余杀 1 remaining (if 七进七出 grants extra kills, 余杀 2 originally: "每个出牌阶段的出杀次数+1" once → base 1 +1 =2). I used 1 on 6号, 1 left. Could use on 2号/3号 if I have 杀 card after draws. 3号 2/5 HP, 2号 3/4. With 开山斧 +1 dmg (discard 1), a kill on 2号 deals 2 (3→1) or on 3号 deals 2 (2→0 → dying! 3号 dies if no 桃). Killing 3号 (忠) removes one protector; no reward for killing 忠 (except if 主 kills忠 penalty—not). Hmm 3号 has 4 cards+羽扇; 2号 4 cards+惊羽弓/乌骓. Both have 桃 likely (3号 gave 主 桃/识破 so 3号 may still have 桃). 
> 
> Let me first do 多多益善, equip 白蹄乌 (replace 爪黄), equip 开山斧, then see hand and legal before killing.
> 
> Also 久旱: could place on 主/2/3? 久旱 on 主: at 主's turn start 卜卦 火/木 → skip draw; 主 at 1HP 5 cards; denying draw good. But 主's turn is next; 久旱 would trigger immediately. Place 久旱 on 主 (option 8) — good, may skip his draw. ★ needs --say. As "loyal" cover? I've been exposed by saving 7号 (2号 said "五号拿桃救铁反华佗彻底露馅"). So they know I'm not loyal; no need cover. I can play openly for 内奸 endgame. --say can taunt.
> 
> Also 闪避 c113 — used as 冲杀 via 枪出如龙 at 6号 (option 1). Good.
> 
> Let me start: 多多益善 (option 6) first? Note brief requires --read on first choose. Read: alive seats 2,3,6. 6号 反贼 (must be 4th rebel), 2号 忠臣, 3号 忠臣. Use "2:忠 3:忠 6:反". Wait format lists 2,3,6. Yes.
> 
> Do choose 196 6 --note "..." --read "2:忠 3:忠 6:反". Note: "四七无了，六号是最后反贼：先杀他拿三张赏金，白蹄乌再摸三；主留到最后，先清二忠。" Good.

**调用 1**　输出 L5

**#1160 · 5号打出【多多益善】 → 5号**　`python game.py choose 196 6`
- 心声 --note「四七八已死，六号必是最后反贼；先杀他拿三张赏金，白蹄乌再摸三；主公留到最后，先清二忠。」
- 小本子 --read　2号 忠臣 · 3号 忠臣 · 6号 反贼

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（wuxie）。

<details><summary>两醒之间 · 至 seat5_0016 前 · 她当时不知道细节 · 回放背景 6 条</summary>

- #1160 5号打出【多多益善】 → 5号
- #1166 1号发动【乘马射虎】
- #1170 1号打出【冲杀】 → 6号
- #1172 1号 → 6号 伤害 1，余 0 血（冲杀）
- #1174 6号濒死（0 血）（冲杀）
- #1180 6号姜维阵亡，击杀者1号（冲杀）

</details>

<a id="seat5_0016"></a>

## seat5_0016　第 2 轮 · 出牌

**刚看到 · 简报截至 #1186**

- R2 出牌 · 回合归属5号
- 手牌 7 张 ＋[c044]木1·天雷、[c024]金5·阵前对决，－[c048]木2·多多益善
- 1号 手牌5/5→8/5
- 5号（自己）手牌6/4→7/4
- 6号 反贼 · 离场
- 简报战报 · #1160 5号打出【多多益善】 → 5号　#1164 5号获得2张牌（多多益善）　#1166 1号发动【乘马射虎】　#1167 1号获得1张牌（乘马射虎）　#1170 1号打出【冲杀】 → 6号　#1172 1号→6号受到1点伤害（冲杀）
- 简报战报 · #1174 6号重伤，求蟠桃　#1180 6号阵亡（冲杀）　#1182 6号亮明反贼　#1184 1号获得3张牌（击败反贼）
- 可选 · 窗口 201 · 全部 17 项　单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。 ｜ ★枪出如龙 闪避c113 作冲杀 → 1号用1，2号用2，3号用3 ｜ 4. 方天画戟 c004 ｜ ★久旱 c053 → 1号用5，2号用6，3号用7 ｜ 8. 开山斧 c039 ｜ 9. 白蹄乌 c064 ｜ ★天雷 c044 → 1号用10，2号用11，3号用12 ｜ ★阵前对决 c024 → 1号用13，2号用14，3号用15 ｜ ★劝学赠牌 → 1号用16 ｜ 17. 结束出牌

**原始思考**　dsh #951 · L4 · 备份补全 6889 字 · 13,605 字

> Whoa! 主公's 乘马射虎 triggered when I gained 2 cards from 多多益善? It says #1166 1号发动乘马射虎, #1167 1号获得1张牌, #1170 1号打出冲杀 → 6号, 6号 took 1 and died (#1180). 6号 died, revealed 反贼, 主 gained 3 cards (击败反贼). So now ALL rebels are dead (4,6,7,8)! Alive: 主 1号 (1/6? wait 主 now gained 3 cards, still 1/6 HP), 2号 忠, 3号 忠, me 内. 
> 
> Now it's my play phase still. State: 主 1/6 HP, 手牌8/5? Wait display: 1号 体力1/6, 手牌8/5? It shows "手牌8/5"? Actually display "手牌8/5" maybe 8 cards / limit 5. Let me re-read: "1号 主公 孙权 体力1/6 手牌8/5"? In brief it shows "手牌8/5"? Actually displayed: "1号(位置1) ... 体力1/6 手牌8/5 距离1 []"? The text says "手牌8/5"? I see "手牌8/5"? Let me look: "1号(位置1) zhipu-official/glm-5.4 孙权 主公 劝学励士、乘马射虎 体力1/6 手牌8/5 距离1 []" hmm actually line reads "手牌8/5"? It shows "手牌8/5"? In the previous message: "1号 ... 体力1/6 手牌8/5 距离1 []"? It actually reads "手牌8/5"? I see "手牌8/5" maybe. Whatever 主 has ~8 cards now! He gained: initial 5, 乘马射虎 +1, 击败反贼 +3 = 9 minus? Displayed 8/5. So 主 1HP with 8 cards (lots of 桃/闪/识破!). 
> 
> Now: alive 主(1/6, 8 cards), 2号(3/4, 4 cards), 3号(2/5, 4 cards), me(5/6, 7 cards: 方天画戟, 久旱, 闪, 开山斧, 白蹄乌, 天雷, 阵前对决). All rebels dead. Now 内奸 must kill 2号, 3号, and finally 主 (only 内 alive). This is endgame 1v3. 
> 
> I must kill 2号 and 3号 first? Or 主 only last. 主 1HP with 8 cards likely 桃 many. If I attack 主 now, 主 uses 闪 or 桃, wasting? Could strip 主's defense, but if 主 dies while 2/3 alive → 反贼方胜? Wait rebels are all dead! Rule: 反贼方胜：主公阵亡（且非仅内奸一人存活）— if 主 dies when 忠臣 alive, does 反贼 win despite all rebels dead? Hmm typically in 三国杀, if 主 killed and 内 not sole survivor, 反贼 win (even dead? No—if all rebels dead and 主 dies with 忠 alive... in standard 三国杀, 内奸 must be last; if 主 dies with others alive, 反贼 win even if all rebels dead—yes I think rebels win if 主 dead and 内 not sole survivor). So absolutely avoid killing 主 until 2号 and 3号 are dead. Actually even if 主 dies from 天雷/地火 (no source), same result: 主 dies with 2/3 alive → rebel win (or 主忠? no). So protect 主 from dying; keep 主 at 1HP alive.
> 
> But 主 at 1HP with 8 cards, and 2号/3号 will heal him on their turns (桃, 青囊? 2号诸葛亮 no heal; 3号曹操 no heal). Main heals himself with 桃. 主 next turn after mine? Turn order: 5号 me, 6 dead, then 1号 主! So 主's turn next. 主 will 桃 himself (he has 8 cards, surely 桃) → back to 2+ HP and draws. That's fine; I need kill 2号 and 3号 first while 主 grows? Hmm.
> 
> My turn now: I have 7 cards: 方天画戟, 久旱, 闪, 开山斧, 白蹄乌, 天雷, 阵前对决. 余杀 2, range 1 (all at distance 1). Targets: 1号 主, 2号, 3号.
> 
> Goal: kill 2号 (3/4) and 3号 (2/5). 2号 4 cards (惊羽弓, 乌骓), 3号 4 cards (羽扇). Both likely have 桃/闪/识破. Killing them needs damage + stripping.
> 
> Available this turn:
> - 杀: 闪 as 冲杀 (1 kill from 闪; 枪出如龙 draws 1) — 余杀2 but only 1 杀 card (闪). Could also 方天画戟? no it's weapon.
> - 阵前对决 (tactic ★): target 2号 or 3号: "令一名其他角色和你依次打出1张杀，无法打出的角色受到对方造成的1点伤害" — workable: target 3号 or 2号; they need 杀; if they can't, take 1 dmg from me. If they have 杀, I must play 杀 (I have 闪 as 杀 via 枪出如龙? 阵前对决 requires 打出杀 — I can use 闪 as 杀 via 枪出如龙? probably yes as it's "你的闪可以当作杀打出"). Risky. Also 3号 might 识破 it. 
> - 天雷 (tactic ★): target player, at their turn start 卜卦; if 4 → 4 thunder dmg; else next player... It's a long shot but could kill 2/3? 天雷 4 dmg could kill 主 too (avoid targeting 主!). Target 2号 or 3号? 天雷 at 2号's turn start (after 主's turn? order: 主 then 2号): if 卜卦 4, 2号 takes 4 (dies likely); else passes to next (3号)... potentially chain. But could land on 主? If placed on 2号, chain continues to next (3号, then me, then 主) until hit—could hit 主 and kill him with 忠 alive → rebel win? 主 dies with 内 alive and 忠? if 2/3 still alive maybe. Too risky. Maybe 天雷 on 3号? Chain continues to me, then 主... dangerous. Avoid 天雷 unless controlled. Also 2号/3号 could 识破.
> - 久旱 (tactic): on 2号 or 3号 to skip their draw? Could slow them. 
> - 劝学赠牌 → 1号: can give 主 card and maybe get one? Not helpful now.
> - Equips: 白蹄乌 (replace 爪黄? gives kill draw 3), 开山斧 (weapon +1 dmg by discard), 方天画戟 (weapon multiple targets). Slots: currently 爪黄飞电 + 赤兔 (2 mounts). Free 1 slot? Earlier 飒露紫 destroyed leaving 2/3; so one free slot can take a weapon (开山斧 or 方天画戟). 白蹄乌 would need replacing a mount (replace 爪黄飞电). If I plan to kill 2号/3号, 白蹄乌 draws 3 per kill! But killing 忠 gives no reward; 白蹄乌 still draws 3 on kill ("击杀，摸3张牌") regardless of victim's role? "击杀" yes any kill → draw 3! Great. But I'm not sure I'll kill this turn.
> 
> Let me think about endgame strategy: I need kill 2号 (3HP), 3号 (2HP), then 主 (1HP + 8 cards 桃). 主's turn is next and he'll heal up to 2+ and draw. 2号/3号 will then team up on me (5/6 HP). I need resources. My hand 7 cards, draw each turn 赤兔+2 = 3 cards/turn, plus 爪黄 end-phase +1 = 4/turn. Good engine.
> 
> Potential play this turn: 
> - Equip 开山斧 (free 3rd slot) → hand 6.
> - Use 久旱 on 2号 (or 3号) to hamper draw? 久旱 target gets 卜卦 next turn start: if 火/木 skip draw. 2号's 奇门遁甲 checks top card; 久旱 might be affected? 2号 诸葛亮's 奇门遁甲 at turn start flips cards; 久旱 separate. Put on 2号 maybe. But 2号 will 识破? 2号 is 忠, has 4 cards incl maybe 识破. Playing 久旱 might be 识破'd, wasting card but ok.
> - Attack 3号 with 闪 as 冲杀 + 开山斧 discard for +1 dmg (2 dmg): 3号 at 2HP → 0 → dying. He has 4 cards may have 闪; if he dodges, no dmg (开山斧 discard cost still? you discard when playing kill maybe after hit? "出杀，你可以弃置1张牌，令此杀的伤害+1" likely on play; even if dodged wasted). 3号 likely has 闪/桃. If hit 2 dmg, 3号 dying; 2号/主/3号 himself may 桃 save (2号 4 cards, 主 8 cards has 桃 likely). Hmm 主/2号 might save 3号 with 桃! They know I'm 内奸 now; 2号/主 will try to kill me. 主 has 8 cards, likely multiple 桃; saving 3号 is likely. So attacking 3号 might fail and waste cards.
> 
> What about 阵前对决 on 3号? 3号 must play 杀 or take 1 dmg from me. If 3号 can't play 杀 (or has no 杀), takes 1 (2→1) unless 识破. If 3号 plays 杀, I can respond with 闪 as 杀 (枪出如龙 draw), then 3号 needs another 杀? "依次打出1张杀" — target plays 杀 first (rules: 阵前对决由目标先打杀), then I play 杀; if target can't, target takes 1 dmg from me; if I can't, I take 1; if both play? then no dmg? Probably each plays one; if target plays 杀 and I play 杀, nothing happens? Hmm. Might drain 3号's 杀 and my 闪.
> 
> Alternatively attack 主? NO (can't kill 主 until 忠 dead; but damaging 主 to 0 triggers dying — 主 with 8 cards will 桃 himself; but if 主 dies → bad). Don't hit 主.
> 
> Maybe best: don't overextend; equip 白蹄乌 (replace 爪黄? keep both mounts? Actually equip 白蹄乌 as 3rd slot? If I keep 爪黄+赤兔 and add 白蹄乌 =3 equips full, no weapon. Next turn 白蹄乌 gives draw 3 on kill. Hmm losing 开山斧). Let me consider: this turn, set up by equipping 开山斧 (free 3rd slot) and maybe 白蹄乌 replacing 爪黄? Then equips: 赤兔, 开山斧, 白蹄乌. Lose 爪黄 (end draw 1), gain 白蹄乌 (kill draw 3) and 开山斧 (+1 dmg). I have 久旱, 天雷, 阵前对决, 方天画戟, 闪 = 5 cards after equips; discard down to hand cap 4 (hand cap now 4). Keep 闪, 阵前对决, 久旱? or 方天画戟? Discard 天雷 (risky) and 方天画戟.
> 
> This turn could also use 阵前对决 on 3号 to fish, and 久旱 on 2号, attack 3号? Hmm. Let me think about what 2号/3号 will do next: after my turn, 主's turn (heals, draws, attacks me?), then 2号 (3/4), then 3号 (2/5). They will focus me, 5/6 HP. I have 桃? none currently (used it on 7号). My defense: 1 闪 + 开山斧? 飒露紫 gone, 爪黄 maybe. I could keep 闪 and draw. If 主 heals and attacks me, 2号 惊羽弓 强命首刀, 3号 羽扇 火杀 +1 (fire dmg +1 → 2 dmg per fire杀!). 3号 has 羽扇, dangerous (火杀 2 dmg). I need to kill 3号 or strip 羽扇 (no 夺粮/破阵 currently). 
> 
> Could I kill 3号 this turn with 开山斧+杀 for 2 dmg (if hits) and 阵前对决 for 1? 3号 2HP. Sequence: 阵前对决→3号 (1 dmg if he can't杀, or if he plays 杀 I respond), then kill 3号 with 开山斧 2 dmg? Actually 3号 at 2HP: 阵前对决 could bring to 1 (if no 杀), then 杀 with 开山斧 1dmg? overkill not needed; but 3号 has 闪/桃. Alternatively 杀 3号 with 开山斧 for 2 dmg → dying; then 主/2号 may 桃 him. If they 桃, 3号 back to 1-2 and I depleted. Hmm.
> 
> Since 主 has 8 cards, he can save 3号 with 桃 anytime dying. But 桃 only usable when dying (or self-heal). If 3号 goes dying, 主 will 桃 him (if has). To permanently kill, need to exhaust 桃 or kill when 主 lacks 桃. 主 8 cards may have 1-2 桃. Also 2号 may have 桃.
> 
> Alternative strategy: kill 2号 first? 2号 3/4 with 4 cards. Harder.
> 
> Hmm what about 主 1HP: if I could force 主 to spend his 桃... e.g., 主 at 1HP won't be healed unless his turn (self 桃) or dying. On his turn he'll 桃 himself (has 桃). Heals to 2, draws 2. So 主 will recover.
> 
> Let me not kill 主. Focus on attrition but conserve. Since I'm 5/6 with 2 equips and 7 cards, I have card advantage vs 2号/3号 (4 cards each) though 主 has 8.
> 
> Can I steal/remove 主's hand? I have no 破阵/夺粮 now. 方天画戟 can multi-target kill; not useful.
> 
> This turn plan:
> 1. Equip 开山斧 (3rd slot, free) → hand 6.
> 2. Equip 白蹄乌 replacing 爪黄飞电 (for kill draw 3) → hand 5. Hmm 爪黄 gives end phase draw 1 each turn; 白蹄乌 only on kill (could be 0 this turn if no kill). Maybe keep 爪黄 and don't play 白蹄乌 (discard later), keep slot for? After 开山斧: 3 slots full (爪黄, 赤兔, 开山斧). 白蹄乌 can't equip without replacing 爪黄. I think keep 爪黄 (steady draw) and discard 白蹄乌 + 天雷/方天 etc. Or replace 爪黄 with 白蹄乌 to get potential +3 this turn? If I attack 3号 and kill (with 开山斧 2 dmg), I draw 3 from 白蹄乌! That's a big chain (find more attacks/cards). But 主/2号 will 桃 3号 → no kill → no draw. Hmm but if they 桃, they consume 桃 = progress. 
> 
> Let me check 3号's hand: 4 cards, 羽扇. After 3号 killed 4号 & drew rewards: 3号 has 4 cards (limit 4). Likely 闪/桃/杀/识破. 3号's HP 2/5 (lost 3), maybe no 桃 (else heal? can only self-heal on own turn via 桃; his turn he discarded etc.). 3号 2HP with 4 cards. 主 8 cards definitely holds 桃 (3号 gave 主 桃). So 主 will save 3号.
> 
> What if I use 阵前对决 on 主? 主 at 1HP: 阵前对决 requires target plays 杀 first; if 主 can't play 杀, 主 takes 1 dmg → dies! Bad (2忠 alive → rebel win). So NO tactics that damage 主! Avoid 阵前对决/杀 on 主. 天雷 on 2/3 could chain to... avoid.
> 
> Could I use 久旱 on 2号? 2号's turn after 主; 久旱 卜卦 火/木 skips draw 2. Helps me defensively (2号 draws less). Also 2号 has 锦囊妙计 adding cards. 久旱 costs 1 card, might be 识破'd (2号 has 识破? maybe). Worth playing? It's a tactic; 2号 at 4 cards likely may 识破; if not, 40% skip draw. Marginal. Or 久旱 on 3号? 3号 has 羽扇 fire kills; skipping his draw less useful? 3号 draws 2 then attacks with 火杀? 3号 has 4 cards; if skip draw he has 4 cards still enough. 2号 also 4 cards. Hmm.
> 
> Maybe instead use 劝学赠牌 → 1号? Giving 主 a card and getting one back? 主 can return 任意张 (maybe 0). Since 主 has 8 cards, if I give 1 card, 主 might return 0-1? He's hostile as 内奸 exposed, might return 0? Actually 主 "可以交还任意张" 主 decides, probably returns 1 same count? uncertain. Not useful.
> 
> Maybe just attack 3号 with 开山斧 kill for 2 dmg and 阵前对决 3号 first? Let's evaluate: 
> - Play 阵前对决 on 3号 (★ say). If 3号 识破 (has 4 cards, maybe 识破), I lose card. If not: 3号 must play 杀 or take 1. 3号 may have 杀 (he just killed 4号 with 火杀, might have more). If he plays 杀, I can respond with 闪 as 杀 (枪出如龙 draw 1) — wait 阵前对决: "令一名其他角色和你依次打出1张杀，无法打出的角色受到对方造成的1点伤害" target first plays 杀, then me; if target plays and I can't, I take 1; if I can, then? Both played → no damage? Probably if both play, nothing. Then I spent 闪 (but drew 1). Hmm.
> - Then attack 3号 with 闪? Already used 闪 if 阵前对决 consumed it. Only one 杀 source! 余杀2 but only 闪 card. 方天画戟/开山斧 are equips not kills. So I can't do both 阵前对决-response-kill and normal kill with one 闪. Unless I draw 杀 from 多多益善? Already used. 赤兔/爪黄 draws happen at turn start/end. So I have only one 杀 (闪) available this turn. Use it wisely: attack 3号 with 开山斧 (2 dmg if hits), or attack 2号 (2 dmg), or 阵前对决 (1 dmg potential) + no kill? 
> 
> Better: 攻击 3号 with 闪 as 冲杀 + 开山斧 discard (+1 dmg) = 2 dmg if not dodged. 3号 2HP → dying if hits. 枪出如龙 draws 1 upon 出杀 (even if dodged). 开山斧 discard 1 card (e.g., 天雷) as cost. 3号 likely has 闪? He has 4 cards, includes maybe 闪 (from before? he used 闪 earlier R1 vs 4号火杀 #256; drew more). If 3号 dodges, no dmg. If hits, 主/2号 桃 him (probably). Still forces 桃 or kill. If 3号 dies, great (though 主's 桃 maybe used; if 主 has multiple...).
> 
> Alternatively target 2号 (3HP): 2 dmg → 1HP, not dying, no 桃 needed; less immediate pressure. 3号 is more dangerous (羽扇 fire +1, 2HP low). Kill 3号 attempt better.
> 
> Also should I equip 白蹄乌 replacing 爪黄 for +3 draw if kill succeeds? If 3号 dies, draw 3 helps me find 桃/杀 for 2号+主. If 3号 saved by 桃, no draw, and I lost 爪黄's steady +1/turn. Hmm 主 has 桃 likely; 3号 has 2HP, 2 dmg puts him at 0 (dying), 主/2号 will 桃. Actually if 主 has multiple 桃, 3号 saved. Chance kill maybe moderate. 白蹄乌 could pay off big later when I eventually kill someone (2号/3号). I think equipping 白蹄乌 (replace 爪黄飞电) is good long-term since I'll be killing 2/3号. Equips: 赤兔, 白蹄乌, 开山斧 (3). Good.
> 
> Wait 白蹄乌 is "击杀，摸3张牌" — when I kill someone (击杀 = I deal killing blow), draw 3. Yes.
> 
> Also 七进七出 counting: playing 闪 as 冲杀 counts as 杀/闪 → might trigger another +1 hand cap/extra kill (6th?). Count played so far: R1: 火杀 (1), 闪 as 雷杀 (2), [R1 骨?]; R2: 闪 as 冲杀 (3 → triggered 七进七出 at #783: hand cap+1, 余杀+1), 冲杀 (4), 火杀 (5); now 闪 as 冲杀 (6) → trigger 七进七出 again: hand cap +1 (to 5), extra kill +1. Good.
> 
> Let me execute:
> 1. Equip 开山斧 option 8 (window 201). Note: "先装开山斧留一格空位，等杀三号时弃天雷加伤；白蹄乌随后换掉爪黄，击杀可摸三。" Wait 开山斧 would fill 3rd slot (爪黄,赤兔,开山斧) leaving no slot for 白蹄乌 unless replacing 爪黄. That's fine later ask select.
> 
> Actually order: play 白蹄乌 first? 白蹄乌 into free 3rd slot (3 slots: 爪黄,赤兔,白蹄乌) then 开山斧 would require replacing 爪黄. Simpler: equip 开山斧 (3rd slot), then 白蹄乌 asks replace (choose 爪黄). Either order.
> 
> Let me do 开山斧 first. Note about plan. Then 白蹄乌 replace 爪黄. Then attack 3号 with 闪 via 枪出如龙 + 开山斧 discard 天雷, --say taunt. Then discard to hand limit, end.
> 
> Wait 久旱 + 阵前对决 + 方天画戟 in hand; after equips hand: 闪, 久旱, 阵前对决, 方天画戟 (4 cards) [if discard 天雷 as 开山斧 cost → 3 cards]. Then hand cap 5 after 七进七出. Fine no discard needed. Good.
> 
> Execute 开山斧 option 8.

**调用 1**　输出 L5

**#1188 · 5号打出【开山斧】 → 5号**　`python game.py choose 201 8`
- 心声 --note「反贼已清完，内奸要连清二忠再收主公；先装开山斧，杀三号时弃天雷加伤，争二点直接打残。」

**返回 1**　输出 L6

- 动作已执行，仍轮到你继续行动（当前阶段：play）。
- R2 出牌 · 回合归属5号
- 范围 3
- 手牌 6 张 －[c039]金8·开山斧
- 5号（自己）手牌7/4→6/4 · 装备[c045]木1·爪黄飞电、[c145]火5·赤兔、[c039]金8·开山斧
- 简报战报 · #1188 5号打出【开山斧】 → 5号　#1190 5号装备【开山斧】
- 可选 · 窗口 202 · 全部 16 项　单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。 ｜ ★枪出如龙 闪避c113 作冲杀 → 1号用1，2号用2，3号用3 ｜ 4. 方天画戟 c004 ｜ ★久旱 c053 → 1号用5，2号用6，3号用7 ｜ 8. 白蹄乌 c064 ｜ ★天雷 c044 → 1号用9，2号用10，3号用11 ｜ ★阵前对决 c024 → 1号用12，2号用13，3号用14 ｜ ★劝学赠牌 → 1号用15 ｜ 16. 结束出牌

**原始思考**　dsh #959 · L9 · 119 字

> Now equip 白蹄乌 option 8. It will ask replace equipment (choose 爪黄飞电). Note: "白蹄乌换掉爪黄，击杀摸三配反贼赏金；这轮先压三号，减员后再收二号。" Execute.

**调用 2**　输出 L10

**#1193 · 5号打出【白蹄乌】 → 5号**　`python game.py choose 202 8`
- 心声 --note「白蹄乌换掉爪黄，击杀可摸三配赏金；这轮先压三号，减员后再收二号。」

**返回 2**　输出 L11

- 动作已执行，仍轮到你继续行动（当前阶段：select）。
- R2 选牌 · 回合归属5号
- 手牌 5 张 －[c064]木5·白蹄乌
- 选牌 · 事由 选择替换装备，需选 1，最少 1，最多 1，已选 无
- 5号（自己）手牌6/4→5/4
- 简报战报 · #1193 5号打出【白蹄乌】 → 5号
- 可选 · 窗口 203　1. 选择替换装备 [c045]木1·爪黄飞电 ｜ 2. 选择替换装备 [c145]火5·赤兔 ｜ 3. 选择替换装备 [c039]金8·开山斧

**原始思考**　dsh #967 · L14 · 22 字

> Replace 爪黄飞电 option 1.

**调用 3**　输出 L15

**#1196 · 选择替换装备 [c045]木1·爪黄飞电**　`python game.py choose 203 1`
- 心声 --note「换下爪黄，留赤兔轮初摸牌，开山斧加伤、白蹄乌击杀摸三。」

**返回 3**　输出 L16

- 动作已执行，仍轮到你继续行动（当前阶段：play）。
- R2 出牌 · 回合归属5号
- 5号（自己）装备[c145]火5·赤兔、[c039]金8·开山斧、[c064]木5·白蹄乌
- 简报战报 · #1197 5号弃置1张牌（替换装备）　#1199 5号装备【白蹄乌】
- 可选 · 窗口 204 · 全部 15 项　单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。 ｜ ★枪出如龙 闪避c113 作冲杀 → 1号用1，2号用2，3号用3 ｜ 4. 方天画戟 c004 ｜ ★久旱 c053 → 1号用5，2号用6，3号用7 ｜ ★天雷 c044 → 1号用8，2号用9，3号用10 ｜ ★阵前对决 c024 → 1号用11，2号用12，3号用13 ｜ ★劝学赠牌 → 1号用14 ｜ 15. 结束出牌

**原始思考**　dsh #975 · L19 · 534 字

> Now attack 3号 with 闪→冲杀 using 开山斧 (+1 dmg discard 天雷). Option 3 (3号). Need --say. "三号，你清我三个同伙的账，我拿你羽扇来还；这斧头加伤，你那一口血够不够桃？" hmm 3号 at 2HP, 2 dmg brings to 0 needing 1 桃? 2 dmg from 2HP → 0, needs 1 桃 to 1. Actually if 2 dmg he goes 2→0, dying needs 1 桃. So "你那一口血够不够桃" okay. 40 chars: 三1号2，3你4清5我6三7个8同9伙10的11账12，13我14拿15你16羽17扇18来19还20；21这22斧23加24伤25，26看27主28公29有30几31口32桃33替34你35挡36。 =36. Good.
> 
> Note: "反贼全灭后先杀三号：开山斧弃天雷加伤二点，逼主忠交桃；白蹄乌若击杀再摸三张滚雪球。" ~44. Execute choose 204 3 --say ... --note. Then likely asks discard for 开山斧? Let's see.

**调用 4**　输出 L20

**#1204 · 5号打出【冲杀】（闪避转） → 3号**　`python game.py choose 204 3`
- 台词 --say「三号，你清我三个同伙的账，我拿你羽扇来还；这斧加伤，看主公几口桃替你挡。」
- 心声 --note「反贼全灭后先杀三号：开山斧弃天雷加伤二点，逼主忠交桃；白蹄乌若击杀再摸三张滚雪球。」

**返回 4**　输出 L21

- 动作已执行，仍轮到你继续行动（当前阶段：select）。
- R2 选牌 · 回合归属5号
- 手牌 5 张 ＋[c095]水3·闪避，－[c113]水7·闪避
- 选牌 · 事由 开山斧，需选 1，最少 1，最多 1，已选 无
- 5号（自己）手牌5/4→5/5
- 简报战报 · #1202 5号说「三号，你清我三个同伙的账，我拿你羽扇来还；这斧加伤，看主公几口桃替你挡。」　#1203 5号发动【枪出如龙】 → 3号　#1204 5号打出【冲杀】 → 3号　#1206 5号发动【七进七出】　#1207 5号获得1张牌（枪出如龙）
- 可选 · 窗口 205　1. 开山斧 [c004]金1·方天画戟 ｜ 2. 开山斧 [c053]木3·久旱 ｜ 3. 开山斧 [c044]木1·天雷 ｜ 4. 开山斧 [c024]金5·阵前对决 ｜ 5. 开山斧 [c095]水3·闪避 ｜ 6. 开山斧 [c145]火5·赤兔 ｜ 7. 开山斧 [c064]木5·白蹄乌 ｜ 8. 放弃开山斧

**原始思考**　dsh #983 · L24 · 119 字

> Discard 天雷 c044 (option 3) for 开山斧 +1 dmg. (I got a new 闪 c095 from 枪出如龙 draw; hand now 方天,久旱,天雷,阵前对决,闪.) Choose 205 3.

**调用 5**　输出 L25

**#1210 · 开山斧 [c044]木1·天雷**　`python game.py choose 205 3`
- 心声 --note「弃天雷加伤，天雷容易误伤主公不能留；这刀变二点压三号进濒死。」

**返回 5**　输出 L26　动作已执行！当前转为等待其他选手（dodge）。

<details><summary>两醒之间 · 至 seat5_0017 前 · 她当时不知道细节 · 回放背景 7 条</summary>

- #1188 5号打出【开山斧】 → 5号
- #1193 5号打出【白蹄乌】 → 5号
- #1203 5号发动【枪出如龙】 → 3号
- #1204 5号打出【冲杀】（闪避转） → 3号
- #1206 5号发动【七进七出】
- #1214 3号响应【闪避】（闪避）
- #1216 3号抵消5号的【冲杀】

</details>

<a id="seat5_0017"></a>

## seat5_0017　第 2 轮 · 出牌

**刚看到 · 简报截至 #1218**

- R2 出牌 · 回合归属5号
- 手牌 4 张 －[c044]木1·天雷
- 3号 手牌4/4→3/4
- 5号（自己）手牌5/5→4/5
- 简报战报 · #1211 5号弃置1张牌（开山斧）　#1214 3号打出【闪避】　#1216 3号抵消5号的杀
- 可选 · 窗口 207 · 全部 12 项　单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。 ｜ ★枪出如龙 闪避c095 作冲杀 → 1号用1，2号用2，3号用3 ｜ 4. 方天画戟 c004 ｜ ★久旱 c053 → 1号用5，2号用6，3号用7 ｜ ★阵前对决 c024 → 1号用8，2号用9，3号用10 ｜ ★劝学赠牌 → 1号用11 ｜ 12. 结束出牌

**原始思考**　dsh #1002 · L4 · 2,757 字

> 3号 dodged with 闪 (now 3号 2/5, 3 cards, 羽扇). My attack spent 闪 c113 (played as kill) + 天雷 (axe cost), drew c095 闪. I still have 余杀 2 (since I played only 1 kill; 枪出如龙 draw gave new 闪 c095). I have hand: 方天画戟, 久旱, 阵前对决, 闪 c095. Options: can attack again with 闪 c095 as 冲杀 (余杀 still 2? It says 余杀 2 - wait 余杀 counts kills played this turn? I played 1, but display says 余杀 2. Because 七进七出 triggered #1206 giving extra kill (每个出牌阶段出杀次数+1) so 余杀 went from 2 to 3? then used 1 → 2. So I can kill 2 more times this turn!).
> 
> I have 闪 c095 as another 冲杀 (枪出如龙 draws 1). I should attack 3号 again? 3号 2HP 3 cards (used 1 闪). If hits 3号 → 1HP (no axe now since discarded cost? 开山斧 can discard another card for +1 dmg! I still have 方天画戟, 久旱, 阵前对决 to discard). Attack 3号 with 开山斧 +1 dmg = 2 dmg → 3号 dying at 0! Wait 3号 at 2HP; 2 dmg → 0 dying. He has 3 cards; used 闪; may still have 闪? He has 3 cards, could have another 闪. Hmm. Or attack 2号 (3HP) with 2 dmg → 1HP. Or attack 3号 1 dmg without axe (→1HP). 
> 
> Since 开山斧 works by discarding a card in hand/equip? At window 205 options included equips too (赤兔,白蹄乌,开山斧). Cost can be any card or equip? It listed hand cards and equips. Discarding 方天画戟 or 久旱/阵前对决.
> 
> Also I can use 阵前对决 on 3号 or 2号: if they can't play 杀, take 1 dmg; if they play 杀, I respond with 闪 as 杀 (I have 闪 c095) drawing 1; then possibly continue. Actually 阵前对决 could force 3号 to play 杀 or take 1 (3号 at 2HP →1). If 3号 plays 杀 (has 3 cards; likely has kill?), I respond with 闪 c095 as 杀, drawing 1, then 阵前 no dmg (both played). Then I've used my only 杀 for 阵前, can't attack? Wait 余杀 counts active kills; responding to 阵前 with 闪 as 杀 is not active kill (doesn't use 余杀). Then I'd have no 闪 left to attack (unless 枪出如龙 draws a 杀). Uncertain.
> 
> Better straightforward: attack 3号 again with 闪 c095 as 冲杀 + 开山斧 discard 方天画戟 for +1 dmg (2 dmg) → if 3号 no 闪, he's dying at 0/5; 主 with 8 cards likely 桃 him (主 has 桃, maybe multiple). If 3号 has 闪, he dodges again (spends 2nd 闪). Either way good: strip 3号 or force 桃.
> 
> But wait 开山斧 discard cost: I have 方天画戟 (weapon in hand, useless since equips full), 久旱, 阵前对决. Discard 方天画戟 (free). Good.
> 
> Also after this attack, I might use 阵前对决/久旱? Keep 久旱 and 阵前对决 for after? 久旱 on 2号 (next turn after 主: hmm 主 next, 2号 after; 久旱 on 2号 would skip 2号's draw if 火/木). 阵前对决 on 2号 or 3号 might bait 识破. But I need to manage hand cap 6? Hand cap now 5? Display 手牌4/5 → cap 5. After attack (闪 played, -1; axe discard -1; 枪出如龙 +1): hand 3? 方天 discard → hand: 久旱,阵前对决 + drawn card =3. Fine.
> 
> Wait do I want to keep 余杀 for next? 余杀 resets each turn; use now. Attack 3号 again.
> 
> --say: "三号，闪了一张还有第二张吗？开山斧再劈，这回看主公的桃多还是你的闪多。" ~35. Good.
> 
> Note: "三号已交一闪，残血二点；再开山斧加伤逼他交第二闪或吃桃；白蹄乌若击杀立刻摸三。" Execute choose 207 3 --say. Then discard 方天画戟 for axe.

**调用 1**　输出 L5

**#1222 · 5号打出【冲杀】（闪避转） → 3号**　`python game.py choose 207 3`
- 台词 --say「三号，闪了一张还有第二张吗？开山斧再劈，看主公的桃多还是你的闪多。」
- 心声 --note「三号已交一闪，二血残身；再开山斧加伤逼他交第二闪或吃桃，白蹄乌若击杀立刻摸三。」

**返回 1**　输出 L6

- 动作已执行，仍轮到你继续行动（当前阶段：select）。
- R2 选牌 · 回合归属5号
- 余杀 1
- 手牌 4 张 ＋[c108]水6·破阵卸甲，－[c095]水3·闪避
- 选牌 · 事由 开山斧，需选 1，最少 1，最多 1，已选 无
- 简报战报 · #1220 5号说「三号，闪了一张还有第二张吗？开山斧再劈，看主公的桃多还是你的闪多。」　#1221 5号发动【枪出如龙】 → 3号　#1222 5号打出【冲杀】 → 3号　#1224 5号获得1张牌（枪出如龙）
- 可选 · 窗口 208　1. 开山斧 [c004]金1·方天画戟 ｜ 2. 开山斧 [c053]木3·久旱 ｜ 3. 开山斧 [c024]金5·阵前对决 ｜ 4. 开山斧 [c108]水6·破阵卸甲 ｜ 5. 开山斧 [c145]火5·赤兔 ｜ 6. 开山斧 [c064]木5·白蹄乌 ｜ 7. 放弃开山斧

**原始思考**　dsh #1010 · L9 · 268 字

> I drew 破阵卸甲 c108 from 枪出如龙. Hand: 方天画戟, 久旱, 阵前对决, 破阵卸甲. Choose axe discard: 方天画戟 c004 (option 1). Keep 破阵卸甲 (can strip 主's hand/桃 or 3号's 羽扇? 破阵卸甲 discard one card from any other's zone, no distance limit! Can discard 主's hand or 3号's 羽扇). Good. Discard 方天画戟 option 1.

**调用 2**　输出 L10

**#1227 · 开山斧 [c004]金1·方天画戟**　`python game.py choose 208 1`
- 心声 --note「弃方天画戟加伤，手里破阵和久旱留着拆忠臣装备与压摸牌。」

**返回 2**　输出 L11　动作已执行！当前转为等待其他选手（dodge）。

<details><summary>两醒之间 · 至 seat5_0018 前 · 她当时不知道细节 · 回放背景 4 条</summary>

- #1221 5号发动【枪出如龙】 → 3号
- #1222 5号打出【冲杀】（闪避转） → 3号
- #1231 3号响应【闪避】（闪避）
- #1233 3号抵消5号的【冲杀】

</details>

<a id="seat5_0018"></a>

## seat5_0018　第 2 轮 · 出牌

**刚看到 · 简报截至 #1235**

- R2 出牌 · 回合归属5号
- 手牌 3 张 －[c004]金1·方天画戟
- 3号 手牌3/4→2/4
- 5号（自己）手牌4/5→3/5
- 简报战报 · #1228 5号弃置1张牌（开山斧）　#1231 3号打出【闪避】　#1233 3号抵消5号的杀
- 可选 · 窗口 210 · 全部 11 项　单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。 ｜ ★久旱 c053 → 1号用1，2号用2，3号用3 ｜ ★阵前对决 c024 → 1号用4，2号用5，3号用6 ｜ 7. ★破阵卸甲 c108 → 1号 可附 --take hand(暗手牌) ｜ 8. ★破阵卸甲 c108 → 2号 可附 --take hand(暗手牌)/c025(惊羽弓)/c070(乌骓) ｜ 9. ★破阵卸甲 c108 → 3号 可附 --take hand(暗手牌)/c135(羽扇) ｜ ★劝学赠牌 → 1号用10 ｜ 11. 结束出牌

**原始思考**　dsh #1029 · L4 · 3,928 字

> 3号 dodged second time (used 2nd 闪, now 3号 2 cards 2/5 HP, 羽扇). I have hand: 久旱, 阵前对决, 破阵卸甲. 余杀 1 but no 杀 card. Options: 久旱, 阵前对决, 破阵卸甲, 劝学, end.
> 
> Remaining useful actions this turn:
> - 破阵卸甲 on 3号 羽扇 (option 9 --take c135): strip 3号's 羽扇 (fire dmg +1). Good defensively/preemptively. Or discard 主's hand (option 7 --take hand) to reduce 主's cards (主 8 cards incl 桃/闪); or strip 2号 惊羽弓/乌骓. 3号 has 羽扇 making 火杀 +1 dmg (2 dmg per fire kill). Removing 羽扇 reduces 3号's threat. Also 3号 at 2 HP with 2 cards; he has used both 闪? He had 4 cards, used 闪 x2 → 2 cards left (maybe 杀/桃/识破). 3号's 天下归心: gains dead players' cards; none. 3号's 挟天/天不负我: 天不负我 when damaged gains damage card and may immediately play one. If I hit 3号 with 阵前对决 etc., careful.
> 
> - 阵前对决 on 3号: 3号 must play 杀 or take 1 dmg from me. 3号 has 2 cards; if he has 杀 he plays (could hit? no, in 阵前对决 it's just playing a 杀 not targeting); then I must play 杀 — I have no 杀/闪 now! I'd take 1 dmg. Hmm bad: if 3号 has 杀, I fail to play and take 1 dmg (5→4), and 3号 takes none. If 3号 no 杀, he takes 1 dmg (2→1) — good. But 3号 likely has 杀? 4 cards originally; he might have used 火杀 on 4号 earlier and drew? He had 4 cards; used 2 闪; remaining 2 maybe 杀/桃. Risk: 3号 could play 杀 causing me 1 dmg (I can't respond without 杀—wait my 火杀? no, hand only 3 tactics; 闪? no 闪 now (used c095 as kill and c113 as kill, drew 破阵卸甲). So I'd take 1 dmg. Also 3号 might 识破 阵前对决 (if has 识破). Not worth much; 阵前对决 could bait damage though: if 3号 at 2HP and no杀 → 1HP. Hmm.
> 
> - 久旱 on 2号 (option 2) or 主 (option 1) or 3号 (option 3): 久旱 makes target at turn start 卜卦; if 火/木 skip draw. 主 goes next turn! 主 at 1/6 with 8 cards; if 久旱 hits 主 and 卜卦 火/木 → 主 skips draw 2 (still has 8 cards though). Not huge. 2号's turn after 主: 久旱 on 2号 could skip 2号's draw (2号 4 cards). 3号 next after 2号. Hmm. 主's 八卦? 主's 观星? 主 孙权 skills: 劝学励士 (draw/discard etc), 乘马射虎. 主 will 桃 himself next turn (has 8 cards) → 2HP+, draws 2 → many cards. If 久旱 hits, skip draw but still heals. Better to 久旱 2号 or 3号 to limit their cards when they attack me. 3号 at 2/5 with 2 cards; if 久旱 skips his draw → 3号 stays 2 cards, weak! Good for me. Place 久旱 on 3号 (option 3): if 卜卦 火/木 (2/5) 3号 skips draw → 2 cards only. If not, draws 2. Also could 识破? 3号 has 2 cards maybe 识破; 2号 has 4 cards may 识破? 识破 by anyone. Risk 识破 (card lost). Still fine.
> 
> - 破阵卸甲 on 3号 羽扇 (strip +1 fire dmg) or on 主 hand (8 cards, reduce to 7; random, maybe 桃!). 主 has 8 cards, likely multiple 桃; discarding random may remove 桃/闪. 主 is at 1HP and will heal; reducing 主's hand good. But 3号's 羽扇 is concrete threat (2 dmg fire杀). Which better? 3号 with 2 cards and 2HP; if 久旱 placed on him and he skips draw, he has 2 cards +羽扇; 羽扇 fire +1 means 火杀 2 dmg. He may have 火杀 in 2 cards? He had used 火杀 earlier maybe. Stripping 羽扇 removes guaranteed +1 dmg. Meanwhile 主 8 cards unknown; discarding 1 random may or may not hit 桃. I think 破阵卸甲 → 3号 羽扇 is solid. Note: 3号 could 识破 破阵? (识破 any tactic incl 破阵). 3号 has 2 cards maybe 识破. 2号 also. Hmm if 识破, wasted.
> 
> Actually 主 has 8 cards and is 1HP; 2号/3号 will 桃 him if dying. Wait 主 at 1HP: if I don't attack 主, he heals himself next turn with 桃. Fine.
> 
> What about using 破阵卸甲 on 主's random hand: 主 8 cards; chance to hit a 桃 maybe 20%. Not as concrete as 羽扇. Choose 羽扇.
> 
> Also 久旱 on 3号, then 破阵 on 3号 羽扇. Then end (hand: 阵前对决 left; discard? hand 1 ≤5 fine; keep 阵前对决 for next turn maybe).
> 
> Wait — 阵前对决 could be useful next turn; keep. Also could I use 久旱 on 主 to maybe skip draw? 主's 卜卦 at turn start: 主 will 桃 first? 久旱 triggers at 回合开始时 (start phase) before draw; if 火/木 skip draw. 主 has 桃 in hand, can heal regardless. Skipping 主's 2-card draw minor. 3号 skipping draw is bigger (he has only 2 cards). Choose 久旱 on 3号 (option 3).
> 
> --say for 久旱 ★: "三号，连闪两张手牌见底了吧？贴张久旱，下轮火木就别摸牌，站着挨打。" ~33. Good.
> Note: "三号手牌只剩两张，久旱锁他摸牌；再破阵拆羽扇，断他火杀加伤，下轮好收。" ~34.
> 
> Then 破阵卸甲 option 9? Wait window changes after 久旱. Let's do 久旱 first: choose 210 3.

**调用 1**　输出 L5

**#1238 · 5号打出【久旱】 → 3号**　`python game.py choose 210 3`
- 台词 --say「三号，连闪两张手牌见底了吧？贴张久旱，下轮火木就别摸牌，站着挨打。」
- 心声 --note「三号连交两闪手牌剩两张，久旱锁他下轮摸牌；再破阵拆羽扇，断他火杀加伤，下轮好收。」

**返回 1**　输出 L6

- 动作已执行，仍轮到你继续行动（当前阶段：play）。
- R2 出牌 · 回合归属5号
- 手牌 2 张 －[c053]木3·久旱
- 3号 卜卦久旱
- 5号（自己）手牌3/5→2/5
- 简报战报 · #1237 5号说「三号，连闪两张手牌见底了吧？贴张久旱，下轮火木就别摸牌，站着挨打。」　#1238 5号打出【久旱】 → 3号　#1240 5号→3号贴久旱
- 可选 · 窗口 211 · 全部 8 项　单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。 ｜ ★阵前对决 c024 → 1号用1，2号用2，3号用3 ｜ 4. ★破阵卸甲 c108 → 1号 可附 --take hand(暗手牌) ｜ 5. ★破阵卸甲 c108 → 2号 可附 --take hand(暗手牌)/c025(惊羽弓)/c070(乌骓) ｜ 6. ★破阵卸甲 c108 → 3号 可附 --take hand(暗手牌)/c135(羽扇)/c053(久旱) ｜ ★劝学赠牌 → 1号用7 ｜ 8. 结束出牌

**原始思考**　dsh #1037 · L9 · 422 字

> Now 破阵卸甲 options: can discard 3号's 羽扇 (c135) or 久旱(c053) or hand; 1号 hand; 2号 惊羽弓/乌骓/hand. 
> 
> Which is best? 3号 羽扇 (fire dmg +1) — strip. Choose option 6 --take c135. --say: "三号，羽扇扇风点火挺顺手，我先替你收了；下轮火木别摸牌，摸到火杀也没加成。" ~34. Note: "拆三号羽扇断他火杀加二伤；顺便确认久旱还在，下轮他少摸牌，我留阵前对决配合摸牌再收。" 
> 
> Wait 阵前对决: I have it in hand, plus 余杀 1 but no 杀 cards; if I keep 阵前对决, next turn? 阵前对决 is tactic, keep. Fine.
> 
> Execute choose 211 6 --take c135 --say.

**调用 2**　输出 L10

**#1244 · 5号打出【破阵卸甲】 → 3号**　`python game.py choose 211 6 --take c135`
- 台词 --say「三号，羽扇扇风点火挺顺手，我先替你收了；下轮火木别摸牌，火杀也没加成。」
- 心声 --note「拆三号羽扇，断他火杀加伤；久旱还在，下轮他若火木少摸两张，我再找机会收残血。」

**返回 2**　输出 L11　动作已执行！当前转为等待其他选手（wuxie）。

<details><summary>两醒之间 · 至 seat5_0019 前 · 她当时不知道细节 · 回放背景 3 条</summary>

- #1238 5号打出【久旱】 → 3号
- #1244 5号打出【破阵卸甲】 → 3号
- #1248 5号拆除3号的【羽扇】

</details>

<a id="seat5_0019"></a>

## seat5_0019　第 2 轮 · 出牌

**刚看到 · 简报截至 #1251**

- R2 出牌 · 回合归属5号
- 手牌 1 张 －[c108]水6·破阵卸甲
- 3号 装备清空
- 5号（自己）手牌2/5→1/5
- 简报战报 · #1243 5号说「三号，羽扇扇风点火挺顺手，我先替你收了；下轮火木别摸牌，火杀也没加成。」　#1244 5号打出【破阵卸甲】 → 3号　#1248 5号→3号拆羽扇　#1249 3号弃置1张牌（破阵卸甲）
- 可选 · 窗口 213 · 全部 5 项　单目标即发战法可附 --skip-self 预先放弃自己首层识破，仍能反识破。 ｜ ★阵前对决 c024 → 1号用1，2号用2，3号用3 ｜ ★劝学赠牌 → 1号用4 ｜ 5. 结束出牌

**原始思考**　dsh #1056 · L4 · 1,212 字

> 羽扇 discarded. Now hand: 阵前对决 only. Options: 阵前对决 on 1号/2号/3号, 劝学赠牌, end.
> 
> 阵前对决 on 3号: 3号 2HP 2 cards. If 3号 has no 杀, takes 1 (→1HP). If 3号 has 杀, plays 杀; I must play 杀 — I have none, so I take 1 dmg (5→4). Also 3号 could 识破. Risky: 3号 with 2 cards could have 杀 (he used 火杀 earlier; maybe drew). But he might have 桃/识破. Hmm. Also 3号's 天不负我: when damaged, gains damage card (阵前对决? no, damage source no card?) 阵前对决's damage caused by... if he takes dmg from me, 天不负我 triggers: gains 对我造成伤害的牌—阵前对决 card? and may immediately play 1 card. That could backfire: 3号 would gain 阵前对决 card and immediately play it or another. Actually 天不负我: "受伤，获得对你造成伤害的牌，并且可以立即打出其中1张牌。" If 阵前对决 in discard counts as damage card? Maybe. Risk.
> 
> 阵前对决 on 2号: 2号 3HP 4 cards likely has 杀 (惊羽弓, 忠). If 2号 plays 杀, I can't respond (no 杀/闪) → I take 1 dmg (5→4). Not great.
> 
> Better not use 阵前对决; end turn keep it. Or 劝学赠牌 to 主? Give 主 阵前对决 (a tactic) and 主 returns maybe a card? 主 hostile, might return 0? Actually 主 "可以交还其任意张手牌" - 主 decides, might give a 桃? unlikely. Not helpful. But 劝学赠牌 requires giving at least 1 card; giving away 阵前对决 not needed. Keep it for next turn. 
> 
> End turn. Note: "羽扇已拆、三号久旱二牌，下轮他若火木少摸牌；我留阵前对决，等摸到杀或闪再收残血三号与二号。" End.

**调用 1**　输出 L5

**#1253 · 结束出牌**　`python game.py choose 213 5`
- 心声 --note「羽扇已拆、三号久旱二牌，下轮他若火木就少摸牌；我留阵前对决，等摸到杀或闪再收残血三号与二号。」

**返回 1**　输出 L6　操作已记录

<a id="seat5_0020"></a>

## seat5_0020　第 3 轮 · 圆桌

**刚看到 · 简报截至 #1272**

- R3 圆桌 · 并发窗口，按本席菜单直接行动
- 余杀 0
- 本轮公开发言剩余 2 条，私聊剩余 1 条
- 上次判断回显 · 2:忠臣 3:忠臣 6:反贼
- 本步必填 --read · 2、3 号逐席猜身份
- 公聊 #1259 · R3 3号：五号，四个反贼都倒了，你刚才口口声声替同伙报仇，现在还说自己是忠臣？
- 公聊 #1261 · R3 1号：五号，四名反贼全灭你才喊他们同伙，内奸的牌坊算是立住了。二三号，他只剩一张牌，先把他这五血磨下来，主公手里有桃。
- 公聊 #1272 · R3 2号：四反全灭，五号救华佗又砍三号彻底明内！主公手握十余牌先吃桃保血、扒空五号唯一手牌，我回合惊羽弓强命加借尸直接收官！
- 简报战报 · #1257 第3轮
- 可选　【先交流再就绪】判断身份看本局证据，嘴上可记仇、玩梗。首轮可拿上局典故试探，别只点就绪。 ｜ talk ｜ whisper ｜ ready

**原始思考**　dsh #1075 · L4 · 2,914 字

> R3 round talk. I'm exposed 内奸. Alive: 主 1/6 8 cards, 2号 3/4 4 cards, 3号 2/5 2 cards + 久旱, me 5/6 1 card (阵前对决), equips 赤兔/开山斧/白蹄乌.
> 
> They publicly plan to kill me. I need to survive and somehow win. My turn is after 3号? Turn order from 主 1: 1→2→3→4dead→5 me. Wait R3 talk happens before 主's turn? "第3轮 round_talk" — 主 hasn't taken R3 turn yet (still 1/6 HP!). Interesting: previous R2 ended with my turn; now R3 round_talk before 主's turn? Actually 主 at 1/6, hasn't healed. During R3 talk they threaten me. Then 主's turn: 主 will 桃 himself (has 8 cards) → heal to 2+, draw 2, maybe attack me. Then 2号 turn (惊羽弓强命 etc.), then 3号 (久旱 on 3号: at 3号 turn start 卜卦; if 火/木 skip draw), then me.
> 
> I need to survive 主+2号+3号's attacks. My resources: 5/6 HP, 1 card 阵前对决, 赤兔 (draw 1 at turn start), 开山斧, 白蹄乌, hand cap 5. I'll draw at my turn. But before my turn, they attack. 主 1/6 (will heal), 2号 3/4 with 惊羽弓 (强命首刀), 3号 2/5 with 2 cards.
> 
> Talk as 内奸: I can try sowing discord among 主/2/3? They know I'm 内奸; but 内奸's existence means 主忠 still must kill me. Could remind 主 that 2号 said "借尸直接收官" (2号 mentions 借尸还魂—3号's专属? Actually 2号 诸葛亮 has 借尸还魂). Not much discord possible. Could taunt/defend: "内奸牌坊？我救华佗是怕你们清太快，现在四反没了，我一人换你们三个正好。" Or try to scare: "主公有桃？我手里阵前对决，谁先动我谁先掉血" etc.
> 
> Also whisper once: maybe whisper 主 to propose a deal? As 内奸, final must kill 主; 主 won't trust. Could whisper 3号 (low HP 2 cards) threatening? Or whisper 2号 to misdirect? Probably talk is enough; whisper maybe to 3号: "你二血两牌还挂久旱，先想想自己怎么活" to scare him. Or whisper 主: "桃留给自己，二号借尸收官后第一刀未必砍我" sowing suspicion: 2号 said "借尸直接收官" — 主 might worry 2号? 内奸's classic: turn loyal against each other? But 主 knows 内奸 only me; 2号/3号 loyal. Sowing doubt about 2号 using 借尸 (is 借尸 give? 3号's 专属战法 借尸还魂：选择一名阵亡角色，获得其1个技能). 2号 can gain skills from dead. Not threatening to 主.
> 
> I could remind 主 that 2号's 惊羽弓强命 and 3号's 挟天 could be used on 主? 主 paranoid? Eh.
> 
> Talk 1: "主公手里八张牌还急着吃桃？我一张阵前对决，谁先出杀谁先掉血；真把我逼急，先带走一个忠臣再算。" Hmm 阵前对决 needs target plays 杀 first; if they can't, they take 1 dmg from me. Not "who first kills me". Better: "主公，你八张牌里几张桃？二号喊借尸收官，三号贴久旱二牌；内奸还没倒，忠臣先算谁的牌多。"
> 
> Actually as 内奸 exposed, best talk might be defiant/taunting to throw them off or target 2号's scheme: "二号喊得最凶，惊羽弓强命首刀、借尸收官；主公只剩一血，他先摸空你的牌，再借死人的刀，忠臣功高震主。" Sowing 主's suspicion about 2号 is weak but it's something. Also "二号借尸拿技能，杀完我下一个轮到谁" style.
> 
> I have 2 talks; keep concise. Also whisper to 2号 or 3号? Whisper 3号: "你二血两牌，久旱若中连牌都摸不到；替你算算，主忠先倒的未必是我。" ≤40 chars. As psychological.
> 
> Or whisper 主: "主公，桃先吃满，别让二号借尸立威；我死前只拖一个忠臣。" Hmm could make 主 cautious. I'll whisper 主 "你八牌桃够吃，别让二号借尸立威后掉头清忠；我死前只换一个。" ~28 chars. Does 主 believe? Maybe slight paranoia.
> 
> Read: only 2,3 seats now: 2:忠 3:忠. Use "2:忠 3:忠".
> 
> Let's write talks:
> Talk1: "主公八张牌还急着喊人围我？桃先吃满吧，我一张阵前对决，谁没杀谁先掉血。" (~33)
> Talk2: "二号喊借尸收官最响，惊羽弓强命首刀；等内奸倒了，主忠里功最高的那位，主公真睡得着？" (~38)
> 
> Whisper 1: "主公桃先吃满，别让二号借尸立威后反客为主；我死前只换一个忠。" ~27.
> 
> Then ready. Execute.

**调用 1**　输出 L5

**#1278 · 公聊**　`python game.py talk`
- 发出「主公八张牌还急着围我？桃先吃满吧，我手里一张阵前对决，谁没杀谁先掉血。」
- 心声 --note「亮阵前对决威慑，暗指自己不是白给；同时拖主公先回血，给我留回合。」

**#1280 · 公聊**　`python game.py talk`
- 发出「二号喊借尸收官最响，惊羽弓强命首刀；等内奸倒了，功最高的忠臣，主公真睡得着？」
- 心声 --note「往主忠之间钉钉子，哪怕他们不信，也让主公对二号留一分戒心。」

**#1282 · 私信给1号**　`python game.py whisper 1`
- 发出「主公桃先吃满，别让二号借尸立威后反客为主；我死前只换一个忠。」
- 心声 --note「最后搅局：向主公播疑，争取他先自保而不是全力围剿我。」

**#1284 · 圆桌就绪**　`python game.py ready`
- 小本子 --read　2号 忠臣 · 3号 忠臣

**返回 1**　输出 L6

- 公开发言已发送。
- 公开发言已发送。
- 已向 1号 发送私聊。
- 动作已执行！当前转为等待其他选手（round_reply）。

当时未见 · 同轮公聊和来信均已送达。

<details><summary>两醒之间 · 至 seat5_0021 前 · 她当时不知道细节 · 回放背景 18 条</summary>

- #1299 1号打出【蟠桃】 → 1号
- #1301 1号 → 1号 回复 1，现 2 血（蟠桃）
- #1305 1号打出【蟠桃】 → 1号
- #1307 1号 → 1号 回复 1，现 3 血（蟠桃）
- #1312 1号打出【烈火焚城】 → 5号
- #1322 1号 → 5号 伤害 1，余 4 血（烈火焚城）
- #1326 1号打出【怒气】 → 1号
- #1331 1号打出【火杀】 → 5号
- #1333 1号 → 5号 伤害 2，余 2 血（火杀）
- #1338 1号打出【调兵遣将】 → 2号，指定5号
- #1343 2号打出【冲杀】 → 5号
- #1347 2号 → 5号 伤害 1，余 1 血（冲杀）
- #1353 1号打出【箭雨齐射】 → 2号、3号、5号
- #1357 1号 → 2号 伤害 1，余 2 血（箭雨齐射）
- #1361 1号 → 3号 伤害 1，余 1 血（箭雨齐射）
- #1363 3号发动【天不负我】
- #1370 1号 → 5号 伤害 1，余 0 血（箭雨齐射）
- #1372 5号濒死（0 血）（箭雨齐射）

</details>

<a id="seat5_0021"></a>

## seat5_0021　第 3 轮 · 临终判断

**刚看到 · 简报截至 #1374**

- R3 临终判断 · 回合归属1号
- 临终判断 · 事由 箭雨齐射，来源 1号
- 上次判断回显 · 2:忠臣 3:忠臣
- 本步必填 --read · 2、3 号逐席猜身份
- 1号 体力1/6→3/6 · 手牌8/5→5/5
- 2号 体力3/4→2/4
- 3号 体力2/5→1/5 · 手牌2/4→3/4
- 5号（自己）体力5/6→0/6 · 装备[c145]火5·赤兔、[c039]金8·开山斧
- 简报战报 · #1289 1号回合开始　#1290 1号获得3张牌（刮骨疗毒归还）　#1294 1号获得2张牌（摸牌阶段）　#1299 1号打出【蟠桃】 → 1号　#1301 1号→1号回复1点体力（蟠桃）　#1305 1号打出【蟠桃】 → 1号
- 简报战报 · #1307 1号→1号回复1点体力（蟠桃）　#1311 1号说「五号，你手里那张阵前对决我替你烧了。反贼都倒了，内奸还想拿忠臣换命？」　#1312 1号打出【烈火焚城】 → 5号　#1318 1号弃置1张牌（烈火焚城）　#1320 5号销毁1张牌（烈火焚城）
- 简报战报 · #1322 1号→5号受到1点伤害（烈火焚城）　#1326 1号打出【怒气】 → 1号　#1330 1号说「五号，马已经烧掉一匹，这把带怒的火再还你两血。你那句换一个忠，先换你自己。」　#1331 1号打出【火杀】 → 5号
- 简报战报 · #1333 1号→5号受到2点伤害（火杀）　#1337 1号说「二号，你喊了一轮收官，先替我递一刀。五号两血一张牌，这一刀下去他连闪都交不出。」　#1338 1号打出【调兵遣将】 → 2号　#1343 2号打出【冲杀】 → 5号
- 简报战报 · #1345 2号获得1张牌（乌骓）　#1347 2号→5号受到1点伤害（冲杀）　#1352 1号说「五号，你只剩一张牌，这场箭雨替内奸收尾。二三号有闪就交，没闪掉一口血不碍事。」　#1353 1号打出【箭雨齐射】　#1357 1号→2号受到1点伤害（箭雨齐射）
- 简报战报 · #1361 1号→3号受到1点伤害（箭雨齐射）　#1363 3号发动【天不负我】　#1364 3号获得1张牌（天不负我）　#1370 1号→5号受到1点伤害（箭雨齐射）　#1372 5号重伤，求蟠桃
- 可选 · 窗口 232　1. 【阵亡前最后判断】只记录猜测，尚未公开其他身份。

**原始思考**　dsh #1094 · L4 · 452 字

> I'm dying at 0 HP (重伤，求蟠桃). Prompt says death_read (last judgment) — maybe it's asking me to judge before dying, but 主/2号/3号 have 桃? 主 has 5 cards, 2号 4, 3号 3. They likely have 桃? 主 healed 2 桃 earlier (had 8, used 2, then drew 2 = 8? now 5 after playing cards). 主 likely has 桃 remaining and might save me? No, they want me dead. 2号/3号 桃? 3号 had 桃? They won't save 内奸. So I die.
> 
> Submit death read: 2:忠 3:忠. Command choose 232 1 --read "2:忠 3:忠". Do it.

**调用 1**　输出 L5

**#1376 · 提交临终身份判断**　`python game.py choose 232 1`
- 小本子 --read　2号 忠臣 · 3号 忠臣

**返回 1**　输出 L6　动作已执行！对局已结束：主忠方获胜（敌方全部出局）。

<details><summary>两醒之间 · 至 seat5_0022 前 · 她当时不知道细节 · 回放背景 4 条</summary>

- #1377 5号赵云阵亡，击杀者1号（箭雨齐射）
- #1381 3号发动【天下归心】 → 5号
- #1384 1号发动【乘马射虎】
- #1387 终局，主忠方获胜（敌方全部出局）

</details>

<a id="seat5_0022"></a>

## seat5_0022　赛后，已知真相 · 采访

**赛后提问**

- 比赛已经结束，现在采访5号。只在本局工作区用 game.py 提交回答。
- 终局公开身份：1号主公、2号忠臣、3号忠臣、4号反贼、5号内奸、6号反贼、7号反贼、8号反贼。主忠方获胜（敌方全部出局）。
- 关键事件：第2轮2号击败7号，第2轮2号击败8号，第2轮3号击败4号，第2轮1号击败6号，第3轮1号击败5号，最大单次伤害为第1轮6号向7号造成2点伤害（冲杀）。
- 你的经历：第3轮你因箭雨齐射阵亡。伤你最多的是1号（终局主公，共4点）。私聊过你的人有1号、4号。第1轮你把3号当成反贼，当时他是忠臣。第1轮你把6号当成忠臣，当时他是反贼。
- ①第3轮你因箭雨齐射阵亡。现在知道真相，哪一刻最让你破防或想笑？②谁把谁骗得最惨，哪句话让人信了？③挑一席当面锐评或放话。别复述战报，别互相吹捧。三段合计不超过200字。

**原始思考**　dsh #1113 · L4 · 1,289 字

> Interview for seat 5 内奸. Three questions total ≤200 chars.
> 
> ① Most funny/broke: I saved 7号 with my 桃 thinking to keep balance, then 主's 乘马射虎 killed 6号 and gave 主 3 cards, and rebels all wiped in one round; I spent my 桃 on a rebel who died anyway minutes later. Or: I thought 6号 was 忠臣 and 3号 反贼, swapped. Actually 6号 反贼, 3号 忠臣. The funniest: I gave 主 雷杀 in R1 to buy "忠心", and 主 later used 箭雨齐射 killed me. "我拿雷杀换忠心，主公拿箭雨还礼。"
> 
> ② Who fooled whom worst: 主 1号 pretended...? 主's "主公手里缺闪，给我一张牌我记你忠心" — I gave a card; he still burned me. Or 2号's "主公手握十余牌先吃桃..." Not fooling. The biggest self-deception: I thought saving 7号 could keep balance, but 主's 乘马射虎 took 6号's kill reward and wiped rebels; or I thought 5号(me)隐藏得好? I was exposed. Who lied: 4号 told me "只送敢对主公下刀的人，你先亮枪" and I took his cards then fire slashed him; he was 反贼 and I used him. Hmm "4号把2张牌塞给我，以为我是反贼同伙；我收了牌转手火杀他——他信错人最惨。" That's me fooling 4号. Good: 4号说「只送敢对主公下刀的人」，我收了牌没下刀先砍他，他信错人最惨。
> 
> ③ Call out seat: 1号 主公 — "主公，你开价一张牌买忠心，我给了雷杀，你转头烈火加箭雨烧我四血；下次别收内奸的牌，烧得比桃快。" Good, sharp. Or 2号. I'll target 1号 主公.
> 
> Keep total ≤200 chars. Draft:
> turn: "最想笑是我拿雷杀换主公一句忠心，结果他反手烈火加箭雨送我上路。" (~31)
> trust: "四号最惨：他送来两张牌，以为我是敢砍主的同伙；我收牌转手火杀，他死前才知信错人。" (~38)
> line: "主公，你一张牌买忠心，我给了雷杀，你回我四血烈火箭雨；下回收内奸牌前，先数数自己几口桃。" (~40)
> Total ~109 chars. Good.
> 
> --to 1. Run.

**调用 1**　输出 L5

**已收录 · 见篇末原答，无回放序号**　`python game.py interview`

**返回 1**　输出 L6　已收录三题回答，采访结束。

<a id="answers"></a>

## 赛后采访原答 · 赛后，已知真相

① 最破防或最想笑的一刻

> 最想笑的是我拿雷杀换主公一句忠心，他反手烈火加箭雨送我上路。

② 谁骗了谁

> 四号最惨：他送两张牌，以为我是敢砍主的同伙；我收牌转手火杀，他临死才知信错人。

③ 对 1 号放话

> 主公，你一张牌买忠心，我给了雷杀，你回我四血烈火箭雨；下回收内奸的牌前，先数数自己几口桃。
