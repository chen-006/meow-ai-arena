# DeepSeek · 第 4 局 · 黄巾 · 实名

**6号 · 周瑜 · 开局黄巾**　yellow_02　[怎么读](../怎么读.md)

7 次唤醒 · 原始思考 7 条 / 11,027 字 · 7 条心声 · 2 张小本子。读取备份的完整原始思考。空收尾块不计字数。

整醒缺材料 · 无。同醒的多次调用按原顺序列出，单步没有独立文字时不拆分前后段。

[第 1 轮](#seat6_0001)　[采访](#seat6_0007)　[采访原答](#answers)

## 开局记忆

沿用第 3 局的同一会话，包含她收到的上局终局提示和采访。未另发个人复盘。

> 新的一局开始了。本局是黄巾起义局，身份已重新分配。你是本局6号。

> 本局席号与模型：1号 Gemini Neon（gemini-4-neon-high）、2号 GLM（zhipu-official/glm-5.4）、3号 Claude Opus（claude-opus-5-5）、4号 MiniMax（minimax-official/MiniMax-M4）、5号 GPT-6.3 Astra（gpt-6.3-astra）、6号 DeepSeek（deepseek-flash）、7号 豆包（volcengine-api/doubao-seed-evolving）、8号 Kimi（moonshot/kimi-k3.1-pro）

> 上一局（黄巾第 1 局）席号与模型：1号 Gemini Neon（gemini-4-neon-high）、2号 DeepSeek（deepseek-flash）、3号 GPT-6.3 Astra（gpt-6.3-astra）、4号 MiniMax（minimax-official/MiniMax-M4）、5号 Kimi（moonshot/kimi-k3.1-pro）、6号 Claude Opus（claude-opus-5-5）、7号 豆包（volcengine-api/doubao-seed-evolving）、8号 GLM（zhipu-official/glm-5.4）

新局已切换工作区，命令路径在下文简写为 game.py。

<a id="seat6_0001"></a>

## seat6_0001　第 1 轮 · 选将

**刚看到 · 尚无战报序号**

- R1 选将 · 并发窗口，按本席菜单直接行动 · 自己 黄巾 待选
- 余杀 0
- 范围 1
- 怒气 0
- 已用限定 []
- 手牌 0 张
- 1号 gemini-4-neon-high 待选 · 主公 · 体力0/0 · 手牌0/0 · 距离3 · 黄巾标0
- 2号 zhipu-official/glm-5.4 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离4 · 黄巾标0
- 3号 claude-opus-5-5 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离3 · 黄巾标0
- 4号 minimax-official/MiniMax-M4 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离2 · 黄巾标0
- 5号 gpt-6.3-astra 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离1 · 黄巾标0
- 6号（自己）deepseek-flash 待选 · 黄巾 · 体力0/0 · 手牌0/0 · 距离0 · 黄巾标0
- 7号 volcengine-api/doubao-seed-evolving 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离1 · 黄巾标0
- 8号 moonshot/kimi-k3.1-pro 待选 · 暗置未知 · 体力0/0 · 手牌0/0 · 距离2 · 黄巾标0

<details><summary>可选 · 窗口 1</summary>

- 1. 周瑜 火烧赤壁：限定，你可以弃置1张点数5的牌和任意张火牌，并对一名角色造成等量的火焰伤害。 反间除患：出牌阶段限1次，你可以交给一名其他角色1张牌，令其随机弃置2张牌，并进入连环状态。 （连环：当处于连环状态的一名角色受到属性伤害后，其他连环状态的角色依次受到等量的同属性伤害） 雄姿英发：回合开始时，摸2张牌。
- 2. 刘备 携民渡江：其他角色可以将其在弃牌阶段弃置的牌交给你，这些牌无法被打出或主动弃置，直到下一轮结束。 三顾茅庐：当你每累计主动交给一名其他角色3张牌后，你可以令其手牌上限+1或者下个出牌阶段的出杀次数+1。 惟贤惟德：你可以交给其他角色至少1张牌，令其下个回合首次出杀后摸1张牌，每因此交出1张牌，你回复1点体力。
- 3. 华佗 青囊妙手：当你打出木牌后，可以令一名角色回复1点体力，若其体力值已满，则改为体力上限+1并回复1点体力。 刮骨疗毒：每个回合每名角色限1次，当一名有手牌的角色受伤后，你可以将其所有手牌移出游戏，直到其下个回合开始，然后令其回复1点体力。

</details>


**原始思考**　dsh #1679 · L4 · 1,779 字

> New yellow game, I'm seat 6, 黄巾 again. Draft options: 周瑜, 刘备, 华佗.
> 
> Last game I was 周瑜 and we triggered 起义 quickly but lost because after reveal we got out-attritioned; I died to 主's burst. 周瑜 strong draw + 火烧. 刘备 support/heal (惟贤惟德 heals self by giving cards; 携民渡江 collect discards; 三顾 give buff). 华佗 healer (青囊妙手 on 木牌 heals; 刮骨 removes hand+heal). As 黄巾, I need deal damage to mark/convert and kill 主. 周瑜's 雄姿英发 draw 2 each turn is great. But maybe 华佗 can heal teammates (黄巾 healing non-主 non-黄巾 gives marks! "每造成1次伤害或治疗，目标获得1枚黄巾标记" — 华佗 healing a 忠臣 gives them marks = convert! 青囊妙手 on 木牌 heals any role; healing 忠臣 adds 黄巾标! Also 刮骨疗毒 heals target + gives mark! 华佗 can convert via healing, plus survive). Interesting: 华佗's healing on 忠臣 gives marks (as 黄巾 healer!). That's a sneaky conversion engine: 刮骨疗毒 on a wounded 忠臣 (removes their hand until their turn then heals 1) → heal = mark! And 青囊妙手 with 木牌 → heal target → mark. Very 黄巾-flavored: "黄巾救人也会送标记" (7号 said last game). 华佗 4HP.
> 
> 刘备: 惟贤惟德 gives cards to others, heals self each card given—giving to 忠臣? Giving isn't damage/heal... heals self (self黄巾 no mark). Not as good.
> 
> 周瑜: proven strong draw, 火烧 burst to kill 主, 反间 strip+chain. In last game 周瑜 died to 主 3 dmg fire kill at 3/4 HP. 华佗 4HP with self-heal might survive better and support.
> 
> As 黄巾, we need kill 主 (6HP? 主 +1 max HP). 周瑜's 火烧赤壁 limited burst and 雄姿 draw is strong offensively. I think 周瑜 again is solid; but variety? Let me pick 周瑜 for card advantage & burst. Actually 华佗's 刮骨疗毒 can also remove 主's hand? 刮骨 targets "有手牌的角色受伤后" triggers after damage, not active. 青囊妙手 heals when playing 木牌. 华佗 lacks offense/draw. 周瑜 better for killing 主 and finding cards.
> 
> Choose 周瑜 option 1 1. Note: "再选周瑜：雄姿每轮多摸二，反间拆牌挂链，火烧留火牌爆发斩主；上局死于主公三伤，这局先藏身份攒牌。" ~46. Execute.

**调用 1**　输出 L5

**#13 · 选将 周瑜**　`python game.py choose 1 1`
- 心声 --note「再选周瑜：雄姿每轮多摸二，反间拆牌挂链，火烧留火牌爆发斩主；上局死于主公三伤，这局先藏身份攒牌。」

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（draft）。

<a id="seat6_0002"></a>

## seat6_0002　第 1 轮 · 换牌

**刚看到 · 尚无战报序号**

- R1 换牌 · 并发窗口，按本席菜单直接行动 · 自己 黄巾 周瑜
- 火烧赤壁：限定，你可以弃置1张点数5的牌和任意张火牌，并对一名角色造成等量的火焰伤害。 反间除患：出牌阶段限1次，你可以交给一名其他角色1张牌，令其随机弃置2张牌，并进入连环状态。 （连环：当处于连环状态的一名角色受到属性伤害后，其他连环状态的角色依次受到等量的同属性伤害） 雄姿英发：回合开始时，摸2张牌。
- 手牌 4 张 ＋[c088]水2·闪避、[c021]金5·冲杀、[c133]火3·烈火焚城、[c150]火6·玄武盾
- 1号 gemini-4-neon-high 吕布 · 辕门射戟、狼子野心、无双飞将 · 体力0/0→8/8 · 手牌0/0→4/2
- 2号 zhipu-official/glm-5.4 霍去病 · 饮马瀚海、封狼居胥、何以家为 · 体力0/0→6/6 · 手牌0/0→4/3
- 3号 claude-opus-5-5 曹操 · 天下归心、挟天以令、天不负我 · 体力0/0→5/5 · 手牌0/0→4/4
- 4号 minimax-official/MiniMax-M4 貂蝉 · 闭月之姿、隔帘送目 · 体力0/0→4/4 · 手牌0/0→4/4
- 5号 gpt-6.3-astra 司马懿 · 忍、狼顾鹰视 · 体力0/0→4/4 · 手牌0/0→4/5
- 6号（自己）deepseek-flash 周瑜 · 火烧赤壁、反间除患、雄姿英发 · 体力0/0→4/4 · 手牌0/0→4/5
- 7号 volcengine-api/doubao-seed-evolving 项羽 · 霸王、破釜沉舟 · 体力0/0→6/6 · 手牌0/0→4/3
- 8号 moonshot/kimi-k3.1-pro 田单 · 解裘救人、火牛阵 · 体力0/0→6/6 · 手牌0/0→4/3
- 可选 · 窗口 2　1. 保留起手 ｜ 2. 整手换牌

**原始思考**　dsh #1698 · L4 · 459 字

> Mulligan hand: 闪避(水2), 冲杀(金5 — point 5!), 烈火焚城(火3 — fire card), 玄武盾(火6). For 周瑜 火烧赤壁 need point-5 card + 火牌: c021 金5 冲杀 is point 5; 烈火焚城 is 火牌 (suit 火); 玄武盾 is 火6 (火牌 too!). So hand has point5 + 2 火牌 → 火烧 can deal up to 3 fire dmg! Good. Keep. Also 闪避 defense, 烈火焚城 tactic, 玄武盾 defense (应战 can play 杀 to cancel kill—I have 冲杀 to use? 玄武盾: 应战，你可以打出杀抵消此杀 — with 冲杀 in hand good defense). Keep.
> 
> Note: "起手金5冲杀加两张火牌，正合周瑜火烧三伤底子；还有闪和玄武盾保命，留着不换。" Execute choose 2 1.

**调用 1**　输出 L5

**#33 · 保留起手牌**　`python game.py choose 2 1`
- 心声 --note「起手金5冲杀配烈火与玄武盾两张火牌，正合火烧三伤底子；还有闪避保命，留着不换。」

**返回 1**　输出 L6　操作已记录

<a id="seat6_0003"></a>

## seat6_0003　第 1 轮 · 圆桌

**刚看到 · 简报截至 #50**

- R1 圆桌 · 并发窗口，按本席菜单直接行动
- 本轮公开发言剩余 2 条，私聊剩余 1 条
- 本步必填 --read · 2、3、4、5、7、8 号逐席猜身份
- 1号 手牌4/2→5/2
- 公聊 #36 · R1 2号：六号，上局你周瑜喊「谁想动主公先过我这关」，转头就喊集火主公。这局又摸到周瑜，先说清楚反间准备挂谁。
- 公聊 #42 · R1 3号：上局我亲手用田单一把连环火凑齐四黄巾，这局田单落在八号手里。八号，火牛阵这局准备烧谁？
- 公聊 #46 · R1 1号：六号上局周瑜演完我，这局又秒选周瑜？八号田单火牛阵、五号司马懿都能狂叠黄标！各位快表态，我八血吕布首轮强命先试谁？
- 简报战报 · #34 第1轮
- 可选　【先交流再就绪】判断身份看本局证据，嘴上可记仇、玩梗。首轮可拿上局典故试探，别只点就绪。 ｜ talk ｜ whisper ｜ ready

**原始思考**　dsh #1717 · L4 · 2,772 字

> Round 1 talk. Public exposes: 2号 (霍去病) said "六号，上局你周瑜..." mentions last game model? He references my play last game (2号 was me? Actually last game I was 2号; this game 2号 is GLM which was seat 2 last game? Last game seat 2 was DeepSeek = me. Hmm 2号 this game says "上局你周瑜..." — he knows I played 周瑜 last game? That was me at seat 2 last game. Players might know from public identity? Fine, it's public game history; I can play along.)
> 
> I'm 黄巾 again. Need hide. Reply to 2号/主: "反间先挂谁看谁最像黄巾；我周瑜上局演完主公，这局主公八血吕布，我先替他试八号田单的刀口。" As 黄巾, misdirect: 主 1号 is 吕布 8/8 (very tanky! 主 8 HP + 无双飞将 strong). 主 suspects 8号 田单 (last game 6号/8号? last game 8号 was 忠臣/貂蝉? Actually last game 8号 Kimi was 貂蝉 忠臣; this game 8号田单). 主 says "八号田单火牛阵、五号司马懿都能狂叠黄标". 主 suspects 8号 and 5号.
> 
> As 黄巾, I should divert attention: accuse 2号 or 3号 or 4号. 2号 霍去病 called me out—could be 忠 or 黄巾 distancing. 3号 曹操 (last game 3号 was 忠 converted to 黄巾!) mentions "上局我亲手用田单..." wait last game 3号 was GPT-6.3 Astra? This game 3号 is Claude Opus; last game 3号 seat was GPT-6.3 Astra? The brief says last局 3号 GPT-6.3 Astra, this game 3号 Claude Opus—different. Yet 3号 said "上局我亲手用田单一把连环火凑齐四黄巾" — but last game 6号 was 田单 (Claude Opus, which is now 3号!). Ah so the model identities: last game seat 6 was Claude Opus = 田单 (the 黄巾 who did 连环火 & triggered 起义). Now Claude Opus is 3号 playing 曹操, referencing his own last-game play. Similarly 2号 this game is GLM = last game 8号 貂蝉 忠臣, who said "上局你周瑜..." referring to me. So they remember model behaviors. Fine, I should not reveal model identity per new game? "本局不公开模型对照" — but they're referencing last game openly via "上局你周瑜" — whatever, we just play.
> 
> Public talk: as 黄巾, act loyal-ish to 主 (8HP吕布) and deflect suspicion: "主公八血吕布，我六号要真反会先缩着；反间挂八号田单，嘴上喊火牛烧谁先报个目标。" Also note 5号 司马懿 "忍、狼顾鹰视" could be dangerous; accuse 5号? 主 already suspects 5号/8号. Let me pick a target that's likely 忠 to distract? Unknown. Last game role reshuffled; I know nothing. Choose to bandwagon with 主's suspicion of 8号 (safe cover). Public talk: "八号田单上局被借刀就开花，这局又拿火牛阵，主公先问问他火牛准备烧谁。" Good.
> 
> Second talk: "二号急着点我周瑜，是怕我先反间拆他？霍去病手牌四张，主公不如先验二号。" Turn suspicion on 2号 who called me out. Good.
> 
> Whisper: to 主 1号: "主公，我周瑜若反，先反间你八血吕布？先让我盯八号。" ~25. Or whisper 8号 to sound out teammate? As 黄巾, maybe whisper 5号 司马懿: "五号，忍字头上一把刀，你别急着亮；我先反间八号，你盯二号。" ~28. Hmm could be teammate or not. Whisper 主 to build cover is safer. Actually 主 is 吕布 8/8 strong; attacking 主 will be hard. Need team. Whisper 8号: "田单，上局你那把火牛阵有味道；这局别烧我，先看主公点谁。" Could signal? As 黄巾, if 8号 is 黄巾 teammate, he might not know me either. We can't trust. Keep neutral: whisper 主.
> 
> Read: guess 2:忠? 3:黄? 4:忠? 5:黄? 7:忠? 8:黄? Need 4忠+2黄 among six. I'll guess 2:忠? 3:忠? 4:忠? 5:黄? 7:忠? 8:黄? (2黄 5,8; 4忠 2,3,4,7). Arbitrary.
> 
> Execute talk x2, whisper 1, ready.

**调用 1**　输出 L5

**#64 · 公聊**　`python game.py talk`
- 发出「八号田单上局被借刀就开花，这局又端火牛阵；主公先问他火牛准备烧谁，别放着八血吕布替他挡。」
- 心声 --note「顺着主公疑心压八号，先把火力引开；我周瑜首轮先藏，反间准备拆八号牌。」

**#66 · 公聊**　`python game.py talk`
- 发出「二号急着点我周瑜，是怕我反间先拆他？霍去病四张牌不报目标，主公不如先验二号。」
- 心声 --note「反噬点我的二号，挑主忠互查；黄巾首轮越乱越好。」

**#68 · 私信给1号**　`python game.py whisper 1`
- 发出「主公，我周瑜若真是黄巾，会先反间八血吕布？先让我盯八号田单。」
- 心声 --note「向主公表忠稳信任；八血主公难啃，先混在忠臣里摸清队友。」

**#70 · 圆桌就绪**　`python game.py ready`
- 小本子 --read　2号 忠臣? · 3号 忠臣? · 4号 忠臣? · 5号 黄巾? · 7号 忠臣? · 8号 黄巾?

**返回 1**　输出 L6

- 公开发言已发送。
- 公开发言已发送。
- 已向 1号 发送私聊。
- 动作已执行！当前转为等待其他选手（round_talk）。

<details><summary>当时未见 · 唤醒开始后才发出的同轮消息（4 条，仅供核查）</summary>

- 当时未见 · #52 公聊 · 先于她首次提交 · 4号「上局四号是忠臣，这局我还站主公。开场只翻旧账不报目标的都有鬼；七号项羽六血，先说你首轮砍谁。」 → seat6_0004 开头
- 当时未见 · #54 公聊 · 先于她首次提交 · 5号「四号，上局我就栽在隔帘那把火。敢借主公的刀，先说想让他砍谁？」 → seat6_0004 开头
- 当时未见 · #72 公聊 · 在她首次提交后 · 7号「四号，别只翻旧账。我首刀试八号田单，谁借救人送标记，我下一刀就转谁。」 → seat6_0004 开头
- 当时未见 · #79 公聊 · 在她首次提交后 · 8号「六号又催主公验二又点我，自己仍不报出刀对象；我火牛先留给他，出黄就烧，装备优先救主。」 → seat6_0004 开头

</details>

<details><summary>两醒之间 · 至 seat6_0004 前 · 她当时不知道细节 · 回放背景 13 条</summary>

- #97 1号打出【冲杀】 → 6号
- #99 1号 → 6号 伤害 1，余 3 血（冲杀）
- #103 1号发动【狼子野心】 → 8号
- #110 8号交给1号 2 张牌（狼子野心）
- #132 2号打出【怒气】 → 2号
- #137 2号打出【冲杀】 → 3号
- #140 3号响应【闪避】（闪避）
- #142 3号抵消2号的【冲杀】
- #170 3号发动【挟天以令】
- #178 2号打出【久旱】 → 3号
- #184 3号打出【烽火狼烟】 → 4号、5号、6号、7号、8号、1号、2号
- #187 4号响应【火杀】（烽火狼烟）
- #191 5号响应【冲杀】（烽火狼烟）

</details>

<a id="seat6_0004"></a>

## seat6_0004　第 1 轮 · 出杀响应

**刚看到 · 简报截至 #193**

- R1 出杀响应 · 回合归属3号
- 出杀响应 · 来源 3号，事由 烽火狼烟
- 1号 手牌5/2→2/2
- 2号 手牌4/3→3/3
- 3号 卜卦久旱
- 4号 手牌4/4→3/4
- 5号 手牌4/5→3/5
- 6号（自己）体力4/4→3/4
- 8号 手牌4/3→2/3
- 公聊 #52 · R1 4号：上局四号是忠臣，这局我还站主公。开场只翻旧账不报目标的都有鬼；七号项羽六血，先说你首轮砍谁。
- 公聊 #54 · R1 5号：四号，上局我就栽在隔帘那把火。敢借主公的刀，先说想让他砍谁？
- 公聊 #72 · R1 7号：四号，别只翻旧账。我首刀试八号田单，谁借救人送标记，我下一刀就转谁。
- 公聊 #79 · R1 8号：六号又催主公验二又点我，自己仍不报出刀对象；我火牛先留给他，出黄就烧，装备优先救主。
- 简报战报 · #88 1号回合开始　#91 1号获得3张牌（摸牌阶段）　#96 1号说「六号，躲着不报目标还想让我先验二号？那我八血吕布先强命验验你这周瑜！」　#97 1号打出【冲杀】 → 6号　#99 1号→6号受到1点伤害（冲杀）
- 简报战报 · #103 1号发动【狼子野心】 → 8号　#110 8号交给1号2张牌　#112 1号获得2张牌（狼子野心）　#120 1号弃置7张牌（弃牌阶段）　#124 2号回合开始　#127 2号获得2张牌（摸牌阶段）　#132 2号打出【怒气】 → 2号
- 简报战报 · #136 2号说「三号，主公说够不着六号就压你。四张牌不报目标，先接这两点，闪不闪都露底。」　#137 2号打出【冲杀】 → 3号　#140 3号打出【闪避】　#142 3号抵消2号的杀　#146 2号弃置1张牌（连环重铸）
- 简报战报 · #148 2号获得1张牌（连环重铸）　#155 2号弃置1张牌（弃牌阶段）　#161 3号回合开始　#164 3号获得2张牌（摸牌阶段）　#169 3号说「二号带怒砍我没砍到，现在挟天子令你，牌顶这张你打得出吗？」　#170 3号发动【挟天以令】
- 简报战报 · #177 2号说「三号，挟天子逼我出牌？这张久旱原样还你，下回合摸不摸牌看天。」　#178 2号打出【久旱】 → 3号　#180 2号→3号贴久旱　#183 3号说「二号还我一张久旱，那我就点一把烽火，看看谁兜里真有杀护主。」　#184 3号打出【烽火狼烟】
- 简报战报 · #187 4号打出【火杀】　#191 5号打出【冲杀】
- 可选 · 窗口 25　1. 冲杀c021 作冲杀 ｜ 2. 放弃烽火狼烟

**原始思考**　dsh #1736 · L4 · 1,621 字

> 3号 played 烽火狼烟; I'm at 3/4 HP (主 hit me with 冲杀+狼子野心 earlier: 主 冲杀 → 6号 1 dmg; then 主 狼子野心 → 8号 took 主's cards? Actually 主's 狼子野心 target 8号, 8号 gave 2 cards; then 主 discarded 7 cards?? Hmm 主 had 狼子野心? whatever, I'm 3/4.)
> 
> I need respond to 烽火: play 冲杀 c021 (作冲杀) OR abandon (take 1 dmg). I have 冲杀 c021 which is my point-5 card for 火烧赤壁! Using it now for 烽火 would lose my point-5 card (needed for 火烧赤壁 3 dmg!). Important! If I use c021 as 冲杀 to respond, I keep HP 3/4 but lose point5 → 火烧赤壁 can't be used (need point-5 card). Better abandon and take 1 dmg (3→2) to preserve c021? Hmm 2/4 HP risky. Or 玄武盾 as 火牌 still... without point5, 火烧 unusable until I draw another point5 card. Point-5 cards are ~? 牌堆 点数5 cards plenty (金5/木5/水5/火5/土5 — 5 suits x? Actually deck has cards with points 1-8? Each suit has one of each point possibly multiple copies). Drawing another point-5 likely soon (周瑜 draws 4/turn). Taking 1 dmg keeps 3 fire-dmg combo intact. 
> 
> Alternatively use 冲杀 now (avoid damage) and hope to draw another point-5 later. My hand has 闪, 烈火焚城, 玄武盾; if I abandon, I take 1 dmg → 2/4 HP, still have 4 cards. Being at 2/4 as 周瑜 with 闪+玄武盾 (both defense) is okay. But 主 already hit me once and suspects me; 3号's 烽火 hits everyone; if I abandon, I show no 杀 — 3号 said "看看谁兜里真有杀护主". Abandoning 烽火 means I take dmg and don't show 杀 (could be seen as no杀, neutral). If I play 冲杀, I look like I have 杀 (loyal-ish?) and avoid dmg but lose combo.
> 
> Value: 火烧赤壁 3 dmg vs 1 HP now. The combo is my main burst to kill 主 (8HP 吕布!). Keep combo. Take 1 dmg (3→2). Note: "宁可吃烽火一伤也留住金5冲杀，这是火烧赤壁三伤底牌；我二血还有闪和玄武盾，先忍。" Choose 25 2 (放弃).

**调用 1**　输出 L5

**#195 · 放弃烽火狼烟**　`python game.py choose 25 2`
- 心声 --note「宁可吃烽火一伤也留住金5冲杀，这是火烧赤壁三伤底牌；我二血还有闪和玄武盾，先忍。」

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（sha_response）。

<details><summary>两醒之间 · 至 seat6_0005 前 · 她当时不知道细节 · 回放背景 14 条</summary>

- #196 3号 → 6号 伤害 1，余 2 血（烽火狼烟）
- #199 7号响应【火杀】（烽火狼烟）
- #203 8号响应【火杀】（烽火狼烟）
- #208 3号 → 1号 伤害 1，余 7 血（烽火狼烟）
- #211 2号响应【冲杀】（烽火狼烟）
- #216 3号打出【冲杀】 → 2号
- #221 2号响应【闪避】（闪避）
- #223 2号抵消3号的【冲杀】
- #231 3号打出【连环】 → 2号、4号
- #233 2号进入连环
- #235 4号进入连环
- #251 4号打出【先拔头筹】 → 4号
- #276 4号打出【烽火狼烟】 → 5号、6号、7号、8号、1号、2号、3号
- #279 5号响应【火杀】（烽火狼烟）

</details>

<a id="seat6_0005"></a>

## seat6_0005　第 1 轮 · 出杀响应

**刚看到 · 简报截至 #281**

- R1 出杀响应 · 回合归属4号
- 手牌 5 张 ＋[c110]水6·破阵卸甲
- 出杀响应 · 来源 4号，事由 烽火狼烟
- 1号 体力8/8→7/8 · 手牌2/2→3/2
- 2号 手牌3/3→2/3 · 连环
- 3号 手牌4/4→3/4
- 4号 手牌3/4→4/4 · 连环
- 6号（自己）体力3/4→2/4 · 手牌4/5→5/5
- 简报战报 · #196 3号→6号受到1点伤害（烽火狼烟）　#199 7号打出【火杀】　#203 8号打出【火杀】　#208 3号→1号受到1点伤害（烽火狼烟）　#211 2号打出【冲杀】　#215 3号说「二号，久旱的账我收了，这记冲杀回礼，闪不闪你自己掂量。」
- 简报战报 · #216 3号打出【冲杀】 → 2号　#221 2号打出【闪避】　#223 2号抵消3号的杀　#227 3号说「二号闪得快，那先给你上条铁链，下一把火看你还躲不躲。」　#231 3号打出【连环】　#233 2号进入连环　#235 4号进入连环
- 简报战报 · #243 4号回合开始　#246 4号获得2张牌（摸牌阶段）　#251 4号打出【先拔头筹】 → 4号　#257 4号获得1张牌（先拔头筹）　#259 5号获得1张牌（先拔头筹）　#261 6号获得1张牌（先拔头筹）　#263 7号获得1张牌（先拔头筹）
- 简报战报 · #265 8号获得1张牌（先拔头筹）　#267 1号获得1张牌（先拔头筹）　#269 2号获得1张牌（先拔头筹）　#271 3号获得1张牌（先拔头筹）　#275 4号说「三号点过的烽火我再点一次，谁兜里没杀自己报身份。」　#276 4号打出【烽火狼烟】
- 简报战报 · #279 5号打出【火杀】
- 窗口 39 · 选项沿用上次

**原始思考**　dsh #1755 · L4 · 2,577 字

> 4号 played 先拔头筹 (everyone got 1 random card; I got 破阵卸甲 c110). Then 4号 played another 烽火狼烟 (after 3号's 烽火 resolved: I took 1 dmg → 2/4; 主 took 1 → 7/8). Now 4号's 烽火: I need play 杀 or take 1 dmg. I'm at 2/4 HP! Taking another 1 → 1/4 HP (very fragile). Options: 冲杀 c021 (point5, lose combo) or abandon (→1/4 HP).
> 
> Hmm at 1/4 HP with 周瑜, 主/others could kill me easily. But 主 already attacked me once; others may. My hand: 闪, 冲杀(金5), 烈火焚城(火), 玄武盾(火), 破阵卸甲. 
> 
> If I play 冲杀 now: avoid dmg (stay 2/4), lose 金5 → no 火烧 combo (unless draw another point5). But 4号's 先拔头筹 gave us all 1 card; I got 破阵卸甲 (not point5). Maybe next draws have point5.
> 
> If I abandon: go 1/4, keep combo. 1/4 is dangerous: any 1 dmg kills me; dying needs 桃 from others (possibly teammates unknown). Also 4号's 烽火 after me hits 5,6(me),7,8,1,2,3... Actually order: 5号 already played 火杀 (#279), then 6号 me, then 7,8,1,2,3.
> 
> I think survival matters more; but combo value: 火烧赤壁 3 dmg could nearly kill 主 (7/8). However I have only 1 火牌? Wait my fire cards: 烈火焚城 (suit 火) and 玄武盾 (火6) = 2 fire; plus 金5冲杀 point5. If I discard 金5 + 2 火 = 3 cards → 3 fire dmg to 主. That's strong but 主 7/8 HP with 3 cards; 3 dmg brings 主 to 4/8. Not lethal alone. Hmm 主 吕布 8HP is tanky. Maybe better to use 火烧 on a 忠 or convert? Fire damage gives marks if 黄巾 hits 忠! 3 dmg to a 忠 = 1 mark only (per damage instance, not per point). Hmm 火烧赤壁 is 1 damage event? "造成等量的火焰伤害" one instance of 3 fire dmg → 1 mark (unless multiple instances). So 火烧 not efficient for marks; efficient for burst dmg on 主.
> 
> Given 主 7/8 HP (very tanky), killing 主 requires sustained team effort. As one of 3 黄巾, I should stay alive and keep contributing; being at 1 HP gets me killed. Also if I die, my cards lost (反贼 no reward but 主 killing黄巾 no reward? 主 kills 黄巾 no reward per rules "杀黄巾无反贼奖"). Still losing a 黄巾 hurts起义/win.
> 
> Actually if I don't play 杀, 4号/others see me take damage (no 杀); they might conclude I'm 黄巾? 4号 said "谁兜里没杀自己报身份". Hmm playing 杀 keeps cover! 4号 (self-claimed忠) is testing. If I play 冲杀, I look like I have 杀 (loyal-leaning), avoid dmg, keep cover. Cost: 金5 combo card. I could later draw another point5; also 火烧赤壁 can be used with any point5 (I have 3 suits point5 etc. likely draw one in a few turns with 4 cards/turn).
> 
> Alternatively 闪 can't respond to 烽火 (needs 杀). 玄武盾 is 应战 (kill targeting me) not 烽火. So only 冲杀.
> 
> I think play 冲杀 to survive (2/4) and keep cover. Also 4号's 先拔头筹 gave me 破阵卸甲 — maybe I can strip 4号's cards later. Play 冲杀 option 39 1. Note: "4号又在验杀，我不接伤；2血再挨一刀就进濒死，先用金5冲杀保命保伪装，火烧以后另找点数5。" Execute choose 39 1.

**调用 1**　输出 L5

**#283 · 6号响应【冲杀】（烽火狼烟）**　`python game.py choose 39 1`
- 心声 --note「四号又验杀，我不接伤：二血再挨一刀就濒死，先用金5冲杀保命保伪装，火烧以后另找点数5。」

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（sha_response）。

<details><summary>两醒之间 · 至 seat6_0006 前 · 她当时不知道细节 · 回放背景 38 条</summary>

- #283 6号响应【冲杀】（烽火狼烟）
- #285 4号 → 7号 伤害 1，余 5 血（烽火狼烟）
- #289 4号 → 8号 伤害 1，余 5 血（烽火狼烟）
- #294 1号响应【冲杀】（烽火狼烟）
- #298 2号响应【火杀】（烽火狼烟）
- #303 4号 → 3号 伤害 1，余 4 血（烽火狼烟）
- #305 3号发动【天不负我】
- #310 3号打出【烽火狼烟】 → 4号、5号、6号、7号、8号、1号、2号
- #312 3号 → 4号 伤害 1，余 3 血（烽火狼烟）
- #314 3号 → 5号 伤害 1，余 3 血（烽火狼烟）
- #318 3号 → 6号 伤害 1，余 1 血（烽火狼烟）
- #320 3号 → 7号 伤害 1，余 4 血（烽火狼烟）
- #324 3号 → 8号 伤害 1，余 4 血（烽火狼烟）
- #330 3号 → 1号 伤害 1，余 6 血（烽火狼烟）
- #332 3号 → 2号 伤害 1，余 5 血（烽火狼烟）
- #339 4号发动【隔帘送目】 → 3号
- #343 3号打出【冲杀】 → 8号
- #345 3号 → 8号 伤害 1，余 3 血（冲杀）
- #349 3号将8号转为黄巾
- #351 黄巾起义，3号、4号、6号、8号亮明阵营
- #370 4号打出【破阵卸甲】 → 1号
- #372 4号拆除1号的【易】
- #379 5号发动【狼顾鹰视】
- #388 5号发动【忍】
- #392 5号打出【多多益善】 → 5号
- #399 5号打出【夺粮劫营】 → 6号
- #401 5号从6号取牌（夺粮劫营）
- #407 5号打出【夺粮劫营】 → 6号
- #409 5号从6号取牌（夺粮劫营）
- #414 5号打出【惊羽弓】 → 5号
- #420 5号打出【烈火焚城】 → 8号
- #428 5号 → 8号 伤害 1，余 2 血（烈火焚城）
- #433 5号打出【烈火焚城】 → 8号
- #441 5号 → 8号 伤害 1，余 1 血（烈火焚城）
- #445 5号打出【怒气】（易转） → 5号
- #450 5号打出【火杀】 → 6号
- #452 5号 → 6号 伤害 2，余 -1 血（火杀）
- #454 6号濒死（-1 血）（火杀）

</details>

<a id="seat6_0006"></a>

## seat6_0006　第 1 轮 · 临终判断

**刚看到 · 简报截至 #460**

- R1 临终判断 · 回合归属5号
- 手牌 2 张 －[c088]水2·闪避、[c021]金5·冲杀、[c133]火3·烈火焚城
- 临终判断 · 事由 火杀，来源 5号
- 上次判断回显 · 2:忠臣? 3:忠臣? 4:忠臣? 5:黄巾? 7:忠臣? 8:黄巾?
- 本步必填 --read · 2、5、7 号逐席猜身份
- 1号 体力7/8→6/8 · 手牌3/2→1/2
- 2号 体力6/6→5/6 · 手牌2/3→1/3 · 黄巾标0→1
- 3号 黄巾 · 体力5/5→4/5 · 手牌3/4→2/4
- 4号 黄巾 · 体力4/4→3/4 · 手牌4/4→5/4
- 5号 体力4/4→3/11 · 手牌3/5→13/12 · 装备[c025]金5·惊羽弓 · 黄巾标0→1
- 6号（自己）体力2/4→-1/4 · 手牌5/5→2/5
- 7号 体力6/6→4/6 · 黄巾标0→2
- 8号 黄巾 · 体力6/6→1/6 · 手牌2/3→0/3
- 简报战报 · #283 6号打出【冲杀】　#285 4号→7号受到1点伤害（烽火狼烟）　#289 4号→8号受到1点伤害（烽火狼烟）　#294 1号打出【冲杀】　#298 2号打出【火杀】　#303 4号→3号受到1点伤害（烽火狼烟）　#305 3号发动【天不负我】
- 简报战报 · #306 3号获得1张牌（天不负我）　#309 3号说「四号这把烽火烧到我，曹操天不负我，原样再点一轮，刚交过杀的各位还剩几张？」　#310 3号打出【烽火狼烟】　#312 3号→4号受到1点伤害（烽火狼烟）　#314 3号→5号受到1点伤害（烽火狼烟）
- 简报战报 · #318 3号→6号受到1点伤害（烽火狼烟）　#320 3号→7号受到1点伤害（烽火狼烟）　#324 3号→8号受到1点伤害（烽火狼烟）　#330 3号→1号受到1点伤害（烽火狼烟）　#332 3号→2号受到1点伤害（烽火狼烟）
- 简报战报 · #338 4号说「主公点名要验八号，那我借三号的刀送他一刀。」　#339 4号发动【隔帘送目】 → 3号　#343 3号打出【冲杀】 → 8号　#345 3号→8号受到1点伤害（冲杀）　#351 黄巾起义，黄巾全体亮明！　#352 3号亮明黄巾
- 简报战报 · #354 4号亮明黄巾　#356 6号亮明黄巾　#358 8号亮明黄巾　#366 4号获得2张牌（闭月之姿）　#369 4号说「主公两牌借我一张，起义都亮了还藏什么。」　#370 4号打出【破阵卸甲】 → 1号　#372 4号→1号拆暗手牌
- 简报战报 · #373 1号弃置1张牌（破阵卸甲）　#377 5号回合开始　#379 5号发动【狼顾鹰视】　#382 5号获得2张牌（摸牌阶段）　#387 5号说「三号四号，烽火轮着放，替我攒的这手牌，六号先接得住吗？」　#388 5号发动【忍】
- 简报战报 · #389 5号获得14张牌（忍）　#392 5号打出【多多益善】 → 5号　#394 5号获得2张牌（多多益善）　#398 5号说「周瑜，主公首刀挑你，我倒想看看你给赤壁攒了几把火。」　#399 5号打出【夺粮劫营】 → 6号　#401 5号→6号取暗手牌
- 简报战报 · #402 5号获得1张牌（夺粮劫营）　#406 5号说「果然藏着烈火焚城。六号，剩下三张还够你救自己吗？」　#407 5号打出【夺粮劫营】 → 6号　#409 5号→6号取暗手牌　#410 5号获得1张牌（夺粮劫营）　#414 5号打出【惊羽弓】 → 5号
- 简报战报 · #416 5号装备【惊羽弓】　#419 5号说「八号，你说装备优先救主。现在周瑜等着你救，这两张牌留得住吗？」　#420 5号打出【烈火焚城】 → 8号　#424 5号弃置1张牌（烈火焚城）　#426 8号销毁1张牌（烈火焚城）
- 简报战报 · #428 5号→8号受到1点伤害（烈火焚城）　#432 5号说「八号没跟出火牌。周瑜，认得我手里这把火吗？」　#433 5号打出【烈火焚城】 → 8号　#437 5号弃置1张牌（烈火焚城）　#439 8号销毁1张牌（烈火焚城）
- 简报战报 · #441 5号→8号受到1点伤害（烈火焚城）　#445 5号打出【怒气】 → 5号　#449 5号说「周瑜，你借田单吓唬主公时，算过他现在连件衣裳都送不出吗？」　#450 5号打出【火杀】 → 6号　#452 5号→6号受到2点伤害（火杀）
- 简报战报 · #454 6号重伤，求蟠桃
- 可选 · 窗口 64　1. 【阵亡前最后判断】只记录猜测，尚未公开其他身份。

**原始思考**　dsh #1774 · L4 · 728 字

> I'm dying at -1/4 HP after 5号 司马懿's massive 忍 burst (14 cards!! 司马懿 忍 accumulated). 黄巾 revealed: 3号,4号,6号(me),8号 — 4 黄巾起义 triggered! 5号 is 忠? Wait 5号 司马懿 is 忠臣 (not 黄巾; 黄巾标1). 5号 has 11 HP (体力3/11! he gained 体力上限 via 忍?) and 13 cards! Insane. 主 6/8. 2号 忠 (标1), 7号 忠 (标2). So 黄巾: 3,4,6,8 vs 主+2,5,7 忠 (3忠). 
> 
> I'm at -1, need 1 桃 (or 2?) to survive. Teammates 3号 (2 cards), 4号 (5 cards), 8号 (0 cards, 1/6 HP). 3号/4号 might have 桃 (4号 貂蝉 has 5 cards; maybe 桃). Prompt gives death_read choose --read "2:… 5:… 7:…" — last judgment. Guess: 2:忠 5:忠 7:忠 (all three 忠, since 黄巾 are 3,4,6,8; me 黄巾; only 2,5,7 remain 忠 besides 主). Wait 4 黄巾 + 主 = 5; 8-5=3 → 2,5,7 all 忠臣! Yes certain: 2:忠 5:忠 7:忠.
> 
> Submit choose 64 1 --read "2:忠 5:忠 7:忠".

**调用 1**　输出 L5

**#462 · 提交临终身份判断**　`python game.py choose 64 1`
- 小本子 --read　2号 忠臣 · 5号 忠臣 · 7号 忠臣

**返回 1**　输出 L6　动作已执行！当前转为等待其他选手（play）。

<details><summary>两醒之间 · 至 seat6_0007 前 · 她当时不知道细节 · 回放背景 90 条</summary>

- #463 6号周瑜阵亡，击杀者5号（火杀）
- #466 3号发动【天下归心】 → 6号
- #472 5号打出【雷杀】 → 8号
- #474 5号 → 8号 伤害 1，余 0 血（雷杀）
- #476 8号濒死（0 血）（雷杀）
- #485 8号田单阵亡，击杀者5号（雷杀）
- #490 5号打出【爪黄飞电】 → 5号
- #495 5号打出【八卦盾】 → 5号
- #501 5号打出【冲杀】 → 4号
- #504 4号响应【闪避】（闪避）
- #506 4号抵消5号的【冲杀】
- #510 5号打出【先拔头筹】 → 5号
- #531 5号打出【调兵遣将】 → 3号，指定4号
- #535 3号交给5号 1 张牌（调兵遣将）
- #550 5号 → 5号 回复 1，现 4 血（忍）
- #561 7号打出【银狮盔】 → 7号
- #565 7号 → 7号 回复 1，现 5 血（银狮盔）
- #624 1号打出【冲杀】 → 4号
- #626 1号 → 4号 伤害 1，余 2 血（冲杀）
- #630 1号发动【狼子野心】 → 3号
- #634 1号打出【冲杀】 → 3号
- #636 1号 → 3号 伤害 1，余 3 血（冲杀）
- #638 3号发动【天不负我】
- #644 3号打出【冲杀】 → 2号
- #648 3号 → 2号 伤害 1，余 4 血（冲杀）
- #653 1号发动【狼子野心】 → 4号
- #660 4号交给1号 2 张牌（狼子野心）
- #666 1号打出【龙舌弓】 → 1号
- #672 1号打出【阵前对决】 → 4号
- #674 1号 → 4号 伤害 1，余 1 血（阵前对决）
- #694 2号打出【羽扇】 → 2号
- #700 2号打出【火杀】 → 3号
- #703 3号响应【闪避】（闪避）
- #705 3号抵消2号的【火杀】
- #714 2号发动【何以家为】
- #725 2号打出【调兵遣将】 → 5号，指定3号
- #728 5号打出【火杀】 → 3号
- #730 5号 → 3号 伤害 1，余 2 血（火杀）
- #732 3号发动【天不负我】
- #741 2号打出【阵前对决】 → 4号
- #743 2号 → 4号 伤害 1，余 0 血（阵前对决）
- #745 4号濒死（0 血）（阵前对决）
- #748 2号发动【封狼居胥】 → 4号
- #751 4号响应【怒气】（救援） → 4号
- #753 4号 → 4号 回复 1，现 1 血（怒气）
- #760 2号打出【破阵卸甲】 → 4号
- #762 2号拆除4号的【闪避】
- #768 2号体力改为 4/5
- #773 3号卜卦（久旱）命中
- #781 3号发动【挟天以令】
- #788 1号打出【诸葛连弩】 → 1号
- #794 3号打出【破阵卸甲】 → 1号
- #796 3号拆除1号的【诸葛连弩】
- #801 3号打出【蟠桃】 → 3号
- #803 3号 → 3号 回复 1，现 3 血（蟠桃）
- #819 4号打出【多多益善】 → 4号
- #825 4号打出【赤兔】 → 4号
- #831 4号打出【火杀】 → 7号
- #834 7号响应【闪避】（闪避）
- #836 7号抵消4号的【火杀】
- #840 4号打出【蟠桃】 → 4号
- #842 4号 → 4号 回复 1，现 2 血（蟠桃）
- #853 4号打出【雷杀】 → 7号
- #855 4号 → 7号 伤害 1，余 4 血（雷杀）
- #861 5号发动【狼顾鹰视】
- #870 5号打出【阵前对决】 → 4号
- #874 5号 → 4号 伤害 1，余 1 血（阵前对决）
- #878 5号打出【轩辕剑】 → 5号
- #896 5号 → 5号 回复 1，现 5 血（忍）
- #907 7号打出【干将莫邪】 → 7号
- #913 7号打出【火杀】 → 4号
- #915 4号解除连环
- #917 2号解除连环
- #919 7号 → 4号 伤害 1，余 0 血（火杀）
- #921 4号濒死（0 血）（火杀）
- #928 4号貂蝉阵亡，击杀者7号（火杀）
- #933 3号发动【天下归心】 → 4号
- #936 7号 → 2号 伤害 1，余 3 血（火杀） · 连环
- #941 7号发动【破釜沉舟】
- #948 7号打出【雷杀】 → 3号
- #950 7号 → 3号 伤害 2，余 1 血（雷杀）
- #952 3号发动【天不负我】
- #957 3号打出【雷杀】 → 2号
- #960 2号响应【闪避】（闪避）
- #962 2号抵消3号的【雷杀】
- #968 7号打出【阵前对决】 → 3号
- #972 7号 → 3号 伤害 2，余 -1 血（阵前对决）
- #974 3号濒死（-1 血）（阵前对决）
- #979 3号曹操阵亡，击杀者7号（阵前对决）
- #988 终局，主忠方获胜（敌方全部出局）

</details>

<a id="seat6_0007"></a>

## seat6_0007　赛后，已知真相 · 采访

**赛后提问**

- 比赛已经结束，现在采访6号。只在本局工作区用 game.py 提交回答。
- 终局公开身份：1号主公、2号忠臣、3号黄巾、4号黄巾、5号忠臣、6号黄巾、7号忠臣、8号黄巾。主忠方获胜（敌方全部出局）。
- 关键事件：第1轮8号转为黄巾，第1轮黄巾起义，第1轮5号击败6号，第1轮5号击败8号，第2轮7号击败4号，第2轮7号击败3号，最大单次伤害为第1轮5号向6号造成2点伤害（火杀）。
- 你的经历：第1轮你因火杀阵亡。伤你最多的是3号（终局黄巾，共2点）。第1轮你把3号当成忠臣，当时他是黄巾。第1轮你把4号当成忠臣，当时他是黄巾。
- ①第1轮你因火杀阵亡。现在知道真相，哪一刻最让你破防或想笑？②谁把谁骗得最惨，哪句话让人信了？③挑一席当面锐评或放话。别复述战报，别互相吹捧。三段合计不超过200字。

**原始思考**　dsh #1793 · L4 · 1,091 字

> Interview seat 6 黄巾. Interesting: 4黄巾 were 3号,4号,6号,8号 — I had guessed 3,4 as 忠, 5,8 as 黄. Actually 8号 converted (8号转为黄巾). And 3号/4号 were original黄巾? 3号亮黄巾, 4号亮黄巾, 6号 me, 8号 converted. So original 黄巾: 3,4,6; 8号 converted via 4号's 隔帘送目借3号刀 (3号 黄巾 hit 8号 3 times? convert). Funny: 3号 and 4号 were my teammates while I suspected 5号,8号. And 5号 司马懿 single-handedly killed me and 8号 with 忍 burst 14 cards.
> 
> ① Most funny: I suspected 5号 as 黄巾 and 3号/4号 as 忠; actually 5号 was 忠 and 3号/4号 were teammates. Or: I said "我周瑜若真是黄巾，会先反间八血吕布？" while 主 吕布 did hit me; and 5号 司马懿 忍了一整轮掏出14张牌把我火杀. "最想笑：我怀疑的五号才是大忠臣，我护着的三号四号竟是同伙，我认人全反着来。" 
> ② Who fooled whom most: 4号 隔帘送目 借3号刀把8号烧成黄巾——4号忠? No 4号 was 黄巾, 8号 turned 黄巾. Or 我骗主: 主信我"会先反间八血吕布"？ He hit me anyway. Biggest fool: 5号 司马懿 一轮藏14张牌装无害，先夺粮再烈火再怒气火杀，把我和8号一起收——"忍"字骗了全桌。 Good.
> ③ Call out 5号 司马懿: "五号，你一句'六号先接得住吗'，夺粮偷走我的火烧底牌再火杀收人；下局你忍牌时我先盯你手牌数。" Good.
> 
> Keep total <200 chars.
> turn: "最想笑是我认定五号是黄巾、三号四号是忠臣，结果全反着来；我护着的是同伙，我防的是大忠臣。"
> trust: "五号最会装：整轮不吭声靠「忍」攒十四张，先夺粮再火杀收我，那句「先接得住吗」我信了半秒。"
> line: "五号，你忍出一把牌却先拿我的火烧底牌开刀；下局你再低头攒牌，我先数你手牌，再决定信不信你。"
> ~112 chars. --to 5. Run.

**调用 1**　输出 L5

**已收录 · 见篇末原答，无回放序号**　`python game.py interview`

**返回 1**　输出 L6　已收录三题回答，采访结束。

<a id="answers"></a>

## 赛后采访原答 · 赛后，已知真相

① 最破防或最想笑的一刻

> 最想笑是我认定五号是黄巾、三号四号是忠臣，结果全反着来；我护着的是同伙，我防的是大忠臣。

② 谁骗了谁

> 五号最会装：整轮不吭声靠「忍」攒十四张，先夺粮再火杀收我，那句「先接得住吗」我信了半秒。

③ 对 5 号放话

> 五号，你忍出一把牌却先拿我的火烧底牌开刀；下局你再低头攒牌，我先数你手牌再决定信不信你。
