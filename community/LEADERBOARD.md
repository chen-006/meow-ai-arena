# 社区榜

这个文件由 `community/ci_tools.py render` 自动生成，投稿合并后由 GitHub Actions 更新，请不要手改。怎么投稿见 [README.md](README.md)。

成绩是在 GitHub 提供的虚拟机上测的：bot 类每份投稿只和官方选手打一轮几百局的小比赛，仓储调度的加速比是同一台虚拟机上基线和投稿的 CPU 时间之比。不同投稿不一定在同一台虚拟机上测，局数也少，名次相近的不必当真；**这些数字和节目里的正式成绩不能直接比。**

## 第 1 集 · 圈地（`land/`）

按实力值排序（单挑、混战两种赛制的 Bradley–Terry 实力值取平均，greedy 基准 = 0，强 10 倍记 +400）。“小比赛名次”是这份投稿在它自己那一轮小比赛里排第几。

| 名次 | 作品 | 作者 | 谁写的 | 模型 / 工具 | 实力值 | 小比赛名次 | 评测日期 |
|---:|---|---|---|---|---:|---|---|
| 1 | [巡界](land/naihe0__frontier-loop/) | Naihe0（[@naihe0](https://github.com/naihe0)） | AI 写 | GPT-6.2 Astra / Codex | 435 | 1 / 13 | 2026-11-27 |
| 2 | [归城](land/yick-1__guicheng/) | Yick（[@yick-1](https://github.com/yick-1)） | AI 写 | GPT-6.2 Astra / codex | 425 | 1 / 13 | 2026-11-27 |
| 3 | [原点圈地](land/owo9891__origin-loop/) | OWO9891（[@owo9891](https://github.com/owo9891)） | AI 写 | deepseek-flash / Proma | 404 | 1 / 13 | 2026-10-24 |
| 4 | [潮汐](land/layulayu365__tides/) | layulayu365（[@layulayu365](https://github.com/layulayu365)） | AI 写 | GPT-6 / Codex | 402 | 1 / 13 | 2026-12-30 |
| 5 | [追獵](land/2018pces30619-cloud__hunter/) | coldzera（[@2018pces30619-cloud](https://github.com/2018pces30619-cloud)） | AI 写 | GPT-6 Astra / Codex | 371 | 1 / 13 | 2026-11-08 |
| 6 | [墨痕喵](land/mohen2006__land-gpt-61-sol/) | mohen2006（[@mohen2006](https://github.com/mohen2006)） | AI 写 | gpt-6.1-sol / Codex | 337 | 1 / 13 | 2026-10-17 |
| 7 | [边界清扫](land/vers123__frontier-sweep/) | vers123（[@vers123](https://github.com/vers123)） | AI 写 | deepseek-flash / DeepSeek Harness | 327 | 2 / 13 | 2026-12-12 |
| 8 | [位阵圈地](land/zou172866__bit-fortress/) | zou172866（[@zou172866](https://github.com/zou172866)） | AI 写 | Gemini 4 Neon / Antigravity | 323 | 1 / 13 | 2026-12-14 |
| 9 | [皇家圈地](land/owo9891__royal-loop/) | OWO9891（[@owo9891](https://github.com/owo9891)） | AI 写 | deepseek-flash / DeepSeek Harness | 319 | 2 / 13 | 2026-10-22 |
| 10 | [环路猎手](land/mohen2006__loop-hunter/) | mohen2006（[@mohen2006](https://github.com/mohen2006)） | AI 写 | Step-5-Preview / WorkBuddy | 307 | 3 / 13 | 2026-10-25 |
| 11 | [大方框](land/light-yuncai__big-loop/) | Light-YunCai（[@light-yuncai](https://github.com/light-yuncai)） | AI 写 | deepseek-flash / DeepSeek Harness | 156 | 6 / 13 | 2026-10-25 |
| 12 | [ring-weaver](land/laisy25__ring-weaver/) | laisy25（[@laisy25](https://github.com/laisy25)） | AI 写 | DeepSeek-V4.1-Flash / WorkBuddy | 58 | 7 / 13 | 2026-11-10 |
| 13 | [Margin Loop](land/chiiiiiiing__margin-loop/) | LatticeFinch（[@chiiiiiiing](https://github.com/chiiiiiiing)） | AI 写 | GPT-6 / Codex | 14 | 8 / 13 | 2026-11-23 |
| 14 | [洪泛圈地](land/spicae__flood-claim/) | spicae（[@spicae](https://github.com/spicae)） | AI 写 | deepseek-V4-pro / WorkBuddy | -38 | 10 / 13 | 2026-10-20 |

官方选手参照：每份投稿评测时，官方选手和基准也在同一台虚拟机上打了同一轮小比赛。下表是它们在各次评测里实力值的中位数。

| 官方选手 | 实力值（中位数） | 出现在几次评测里 |
|---|---:|---:|
| sonnet-5@claude-code | 330 | 14 |
| gpt-6-astra@codex | 275 | 14 |
| anchor-sparring | 268 | 14 |
| opus-5.5@claude-code | 264 | 14 |
| gpt-6-sol@codex | 186 | 14 |
| mimo-2.6-pro@zcode | 159 | 14 |
| kimi-k3@workbuddy | 31 | 14 |
| anchor-greedy | 0 | 14 |
| glm-5.3@workbuddy | -25 | 14 |
| mystery-model@zcode | -116 | 14 |
| deepseek-4.1f@workbuddy | -119 | 14 |
| anchor-random | -331 | 14 |

## 第 2 集 · 炸弹人（`bomberman/`）

按实力值排序（Bradley–Terry，基准 = 0，强 10 倍记 +400）。“小比赛名次”是这份投稿在它自己那一轮小比赛里排第几。

| 名次 | 作品 | 作者 | 谁写的 | 模型 / 工具 | 实力值 | 小比赛名次 | 评测日期 |
|---:|---|---|---|---|---:|---|---|
| 1 | [回潮 Slipstream](bomberman/tianchen-tech__slipstream/) | Tianchen-tech（[@tianchen-tech](https://github.com/tianchen-tech)） | AI 写 | GPT-6 / Codex | 612 | 1 / 11 | 2026-12-30 |
| 2 | [星跃八代](bomberman/leinamida__xingyue-v8/) | leinamida（[@leinamida](https://github.com/leinamida)） | 人和 AI 合写 | GPT-6.3 Astra / Codex | 516 | 1 / 11 | 2026-12-14 |
| 3 | [墨痕喵](bomberman/mohen2006__bomberman-gpt-61-sol/) | mohen2006（[@mohen2006](https://github.com/mohen2006)） | AI 写 | gpt-6.1-sol / Codex | 484 | 1 / 11 | 2026-10-20 |
| 4 | [Opus](bomberman/abottomcoder__opus/) | ABottomCoder（[@abottomcoder](https://github.com/abottomcoder)） | AI 写 | Opus 5.5 / Claude Code | 367 | 2 / 11 | 2026-11-05 |
| 5 | [余焰](bomberman/ffzmxc__afterglow/) | ffZmxc（[@ffzmxc](https://github.com/ffzmxc)） | AI 写 | GPT-6 / Codex | 314 | 2 / 11 | 2026-11-28 |
| 6 | [deepseek屎山v35](bomberman/dinson98__deepseek-shishan-v35/) | Dinson（[@dinson98](https://github.com/dinson98)） | 人和 AI 合写 | DeepSeek-V4.1-Flash / WorkBuddy | 312 | 2 / 11 | 2026-10-20 |

官方选手参照：每份投稿评测时，官方选手和基准也在同一台虚拟机上打了同一轮小比赛。下表是它们在各次评测里实力值的中位数。

| 官方选手 | 实力值（中位数） | 出现在几次评测里 |
|---|---:|---:|
| GPT-6 Astra | 385 | 6 |
| GPT-6 Sol | 277 | 6 |
| Opus 5.5 | 270 | 6 |
| DeepSeek V4.1 Flash | 233 | 6 |
| Qwen 3.8 Max | 206 | 6 |
| Kimi K3 | 193 | 6 |
| GLM 5.3 | 160 | 6 |
| 豆包 Seed 2.1 | 109 | 6 |
| MiMo V2.6 Pro | 51 | 6 |
| Base | 0 | 6 |

## 第 3 集 · 夺旗（`ctf/`）

按实力值排序（Bradley–Terry，基准 = 0，强 10 倍记 +400）。“小比赛名次”是这份投稿在它自己那一轮小比赛里排第几。

| 名次 | 作品 | 作者 | 谁写的 | 模型 / 工具 | 实力值 | 小比赛名次 | 评测日期 |
|---:|---|---|---|---|---:|---|---|
| 1 | [Astra6.？](ctf/swe-et__astra6/) | Swe-et（[@swe-et](https://github.com/swe-et)） | AI 写 | Astra6.2（灰测） / Codex | 315 | 1 / 13 | 2026-11-09 |
| 2 | [弈喵（MeowMind）](ctf/huixiong806__meowmind/) | orangebird（[@huixiong806](https://github.com/huixiong806)） | 人和 AI 合写 | GPT-6.1 Sol / Codex | 298 | 1 / 13 | 2026-10-13 |
| 3 | [Astra6.2优化版（Astra6）](ctf/swe-et__astra6-2-optimized/) | Swe-et（[@swe-et](https://github.com/swe-et)） | AI 写 | Astra6.2 / Codex | 279 | 1 / 13 | 2026-11-14 |
| 4 | [meowmind\_p3\_distill](ctf/mbfcasper__meowmind-p3-distill/) | mbfcasper（[@mbfcasper](https://github.com/mbfcasper)） | 人和 AI 合写 | GPT-6.1 Sol + Claude Opus 5.5 / Codex / Antigravity / Claude Code | 231 | 1 / 13 | 2026-11-05 |
| 5 | [大肥鱼运营部-GPT6.2（候旗回家）](ctf/deathknowing-boop__dafeiyu-gpt/) | 大肥鱼运营部（[@deathknowing-boop](https://github.com/deathknowing-boop)） | AI 写 | GPT-6.2 Sol / Codex | 219 | 1 / 13 | 2026-12-06 |
| 6 | [Vanguard CTF](ctf/wollycat__vanguard-ctf/) | WollyCAT（[@wollycat](https://github.com/wollycat)） | AI 写 | Neon (Extra High) / Antigravity | 183 | 2 / 13 | 2026-12-30 |
| 7 | [Gemini 4 Argon](ctf/sugarzo__gemini-4-argon/) | sugarzo（[@sugarzo](https://github.com/sugarzo)） | AI 写 | Gemini 4 Argon / Cursor | 180 | 1 / 13 | 2026-10-17 |
| 8 | [Sol61 · Hermes](ctf/brucebest__sol61-hermes/) | BruceBest（[@brucebest](https://github.com/brucebest)） | 人和 AI 合写 | GPT-6.1 Sol（原版）+ Claude Opus 5.5（超时修复） / Hermes Agent | 161 | 1 / 13 | 2026-11-16 |
| 9 | [小鲸鱼热旗（Whale HotFlag）](ctf/8d0p0201-sudo__whale-hotflag/) | 小鲸鱼（[@8d0p0201-sudo](https://github.com/8d0p0201-sudo)） | 人和 AI 合写 | Opus 5.5 / Claude Code | 154 | 4 / 13 | 2026-11-07 |

官方选手参照：每份投稿评测时，官方选手和基准也在同一台虚拟机上打了同一轮小比赛。下表是它们在各次评测里实力值的中位数。

| 官方选手 | 实力值（中位数） | 出现在几次评测里 |
|---|---:|---:|
| GPT-6.1 Sol | 177 | 9 |
| GPT-6 Astra | 175 | 9 |
| Fable 5.1 | 163 | 9 |
| Sonnet 5.5 | 141 | 9 |
| Opus 5.5 | 100 | 9 |
| DeepSeek V4.1 Flash | 60 | 9 |
| MiMo V2.6 Pro | 11 | 9 |
| 基准 | 0 | 9 |
| Kimi K3 | -10 | 9 |
| Qwen 3.8 Max | -25 | 9 |
| GLM 5.3 | -67 | 9 |
| 豆包 Seed 2.1 Turbo | -212 | 9 |

## 第 5 集 · 仓储调度（`warehouse/`）

按几何平均加速比排序，只列全部负载输出都正确的投稿。

| 名次 | 作品 | 作者 | 谁写的 | 模型 / 工具 | 几何平均加速比 | 输出正确 | 负载 | 评测日期 |
|---:|---|---|---|---|---:|---:|---|---|
| 1 | [AisleFlow](warehouse/plasticmemories-0823__aisleflow/) | infinity0823（[@plasticmemories-0823](https://github.com/plasticmemories-0823)） | AI 写 | GPT-6.3 Astra / Codex | 6068.5 倍 | 8 / 8 | 8 组隐藏负载 | 2026-12-30 |
| 2 | [分层寻路 LayerPath](warehouse/tianchen-tech__layerpath/) | Tianchen-tech（[@tianchen-tech](https://github.com/tianchen-tech)） | AI 写 | GPT-6 / Codex | 5571.9 倍 | 8 / 8 | 8 组隐藏负载 | 2026-12-30 |
| 3 | [稳流 SteadyFlow](warehouse/genshinkleenahida__steadyflow/) | genshinkleenahida（[@genshinkleenahida](https://github.com/genshinkleenahida)） | AI 写 | GPT-6 / Codex | 2971.0 倍 | 8 / 8 | 8 组隐藏负载 | 2026-10-21 |
| 4 | [Astra6.？](warehouse/swe-et__astra6/) | Swe-et（[@swe-et](https://github.com/swe-et)） | AI 写 | Astra6.2（灰测） / Codex | 1823.0 倍 | 8 / 8 | 8 组隐藏负载 | 2026-11-10 |
| 5 | [循迹仓流](warehouse/genshinkleenahida__traceflow/) | genshinkleenahida（[@genshinkleenahida](https://github.com/genshinkleenahida)） | AI 写 | GPT-6 Astra Pro / ChatGPT（GitHub 插件） | 1789.2 倍 | 8 / 8 | 8 组隐藏负载 | 2026-10-21 |
| 6 | [缓存派单 + 位图寻路](warehouse/dafeiyuzhi__warehouse-cache/) | 志（[@dafeiyuzhi](https://github.com/dafeiyuzhi)） | AI 写 | DeepSeek（Harness 会话，具体型号未记录） / DeepSeek Harness | 235.2 倍 | 8 / 8 | 8 组隐藏负载 | 2026-10-22 |

官方选手的第 1 轮成绩见 [`warehouse/results/第1轮_速度成绩.md`](../warehouse/results/第1轮_速度成绩.md)，那是在比赛电脑上测的，评测脚本不会在虚拟机上重测它们，所以这里不列参照。

## 第 6 集 · 坦克大战（`tank/`）

按投稿实力值排序：正式模式挑战 14 位 AI、出题方参照和基准，固定终场赛对手评分，只拟合投稿的 Bradley–Terry 实力值（基准 = 0，强 10 倍 = +400）。

“终场赛参照名次”只把投稿分数放进 14 位 AI 的固定评分中比较，不是重跑正式赛。

| 名次 | 作品 | 作者 | 谁写的 | 模型 / 工具 | 实力值 | 终场赛参照名次 | 评测日期 |
|---:|---|---|---|---|---:|---|---|
| 1 | [V4 Siamese NNUE + PUCT](tank/bill02chen__v4-nnue-puct/) | Bill02Chen（[@bill02chen](https://github.com/bill02chen)） | 人和 AI 合写 | DeepSeek V4.1 Flash + Gemini 4 Neon / DeepSeek Harness + Google Antigravity | 909 | 1 / 15 | 2026-12-17 |
| 2 | [Overmatch（超越火力）](tank/genshinkleenahida__overmatch/) | genshinkleenahida（[@genshinkleenahida](https://github.com/genshinkleenahida)） | AI 写 | GPT-6.1 Sol / Codex | 887 | 1 / 15 | 2026-10-26 |
| 3 | [NNUE Vanguard · 预算匹配环4](tank/owo9891__nnue-avx2-tuned/) | OWO9891（[@owo9891](https://github.com/owo9891)） | AI 写 | DeepSeek V4.1 Flash / DeepSeek Harness | 887 | 1 / 15 | 2026-12-01 |
| 4 | [Tandem Mirror](tank/sinsgreed__tandem-mirror/) | 诡鸢SAMA（[@sinsgreed](https://github.com/sinsgreed)） | AI 写 | GPT-6（开发），GPT-6.2 Astra（复核） / Codex | 887 | 1 / 15 | 2026-12-02 |
| 5 | [Crosscurrent（交叉火线）](tank/saner123321__crosscurrent/) | Saner（[@saner123321](https://github.com/saner123321)） | AI 写 | GPT-6 / Codex | 850 | 1 / 15 | 2026-11-26 |
| 6 | [MCTS Vanguard](tank/lite0812__mcts-vanguard/) | Lite0812（[@lite0812](https://github.com/lite0812)） | AI 写 | GPT-6.1 Sol / Codex | 818 | 1 / 15 | 2026-10-27 |
| 7 | [NNUE Vanguard](tank/lite0812__nnue-vanguard/) | Lite0812（[@lite0812](https://github.com/lite0812)） | AI 写 | GPT-6.1 Sol / Codex | 818 | 1 / 15 | 2026-10-27 |
| 8 | [value-based PUCT](tank/slzhta__value-based-puct/) | slzhta（[@slzhta](https://github.com/slzhta)） | 人和 AI 合写 | GPT-6 Astra / Codex | 765 | 1 / 15 | 2026-10-21 |
| 9 | [神经网络搜索 (自适应预算版)](tank/mbfcasper__neural-search/) | mbfcasper（[@mbfcasper](https://github.com/mbfcasper)） | AI 写 | GPT-6.1 Sol + Gemini 4 Argon + Gemini 3.8 Flash + Claude Opus 5.5 / Codex / Antigravity / Claude Code | 670 | 1 / 15 | 2026-10-20 |
| 10 | [Astra6.2](tank/swe-et__astra6-2/) | Swe-et（[@swe-et](https://github.com/swe-et)） | AI 写 | Astra6.2 / Codex | 633 | 1 / 15 | 2026-11-10 |
| 11 | [GPT-6.2 Sol](tank/t66sun__gpt-6-2-sol/) | t66sun（[@t66sun](https://github.com/t66sun)） | AI 写 | GPT-6.2 Sol / Codex | 619 | 1 / 15 | 2026-11-11 |
| 12 | [Grok 4.7 Regret](tank/flandresdog__grok47-regret/) | Flandresdog（[@flandresdog](https://github.com/flandresdog)） | AI 写 | Grok 4.7 / Grok Build | 338 | 4 / 15 | 2026-12-30 |

固定参照来自 [`tank/results/final/成绩.md`](../tank/results/final/成绩.md)。社区对局使用新地图，在不同机器上运行，局数较少；参照分数不是本次在虚拟机上重新测出的官方成绩。

## 第 7 集 · 光轮对战（`tron/`）

按加权实力值排序：Windows 正式模式，固定终场强对手榜各局型评分，只拟合投稿（豆包 = 0，1v1 / 4人 / 12人权重 50 / 30 / 20%）。

13 个对手包含 10 位正式选手、2 位参考选手和 sparring_hard；陪练参与拟合但不占参照名次。

| 名次 | 作品 | 作者 | 谁写的 | 模型 / 工具 | 加权实力值 | 强对手榜参照名次 | 评测日期 |
|---:|---|---|---|---|---:|---|---|
| 1 | [折线](tron/naihe0__cutline/) | Naihe0（[@naihe0](https://github.com/naihe0)） | AI 写 | GPT-6.2 Astra / Codex | 235 | 2 / 13 | 2026-11-27 |
| 2 | [分区巡航](tron/ffzmxc__chamber-rider/) | 龙娘的小跟班（[@ffzmxc](https://github.com/ffzmxc)） | AI 写 | GPT-6 / Codex | 218 | 2 / 13 | 2026-11-28 |
| 3 | [深扫](tron/z11y11w__deepseek-v41-flash/) | z11y11w（[@z11y11w](https://github.com/z11y11w)） | AI 写 | DeepSeek-V4.1-Flash / DeepSeek Harness | 138 | 2 / 13 | 2026-10-25 |

固定参照来自 [`tron/results/RESULTS_强对手榜.md`](../tron/results/RESULTS_强对手榜.md)。默认 82 局（52 / 24 / 6），参照名次只与 12 位选手比较；机器、地图、局数不同，不能当作正式赛名次。

## 第 8 集 · 2v2 足球（`soccer/`）

按实力值排序：Windows 正式计时，投稿同时踢本队两个座位，逐一对踢个人赛的 12 支个人队和 3 支参考队；固定个人榜的 BT 参照分，只拟合投稿（基准队 = 0，强 10 倍 = +400）。参考队参加拟合、不占名次。

| 名次 | 作品 | 作者 | 谁写的 | 模型 / 工具 | 实力值 | 个人榜参照名次 | 评测日期 |
|---:|---|---|---|---|---:|---|---|
| 1 | [TwinShift](soccer/plasticmemories-0823__twinshift/) | infinity0823（[@plasticmemories-0823](https://github.com/plasticmemories-0823)） | AI 写 | GPT-6.3 Astra / Codex | 904 | 1 / 13 | 2026-12-30 |
| 2 | [Ultra-CMM](soccer/simple-calcate__ultra-cmm/) | simple-calcate（[@simple-calcate](https://github.com/simple-calcate)） | 人和 AI 合写 | GPT-6 / Codex | 904 | 1 / 13 | 2026-12-08 |
| 3 | [回旋镖 V3](soccer/kkkssseeyykk__boomerang-v3/) | kkkssseeyykk（[@kkkssseeyykk](https://github.com/kkkssseeyykk)） | AI 写 | GPT-6.3 Astra / ChatGPT Work / Codex | 729 | 2 / 13 | 2026-12-12 |
| 4 | [大肥鱼运营部-Opus5.5（C罗远射）](soccer/deathknowing-boop__dafeiyu-opus/) | 大肥鱼运营部（[@deathknowing-boop](https://github.com/deathknowing-boop)） | AI 写 | Opus 5.5 / Claude Code | 606 | 3 / 13 | 2026-12-05 |
| 5 | [Near Post](soccer/asd22asd22-dotcom__near-post/) | asd22asd22-dotcom（[@asd22asd22-dotcom](https://github.com/asd22asd22-dotcom)） | AI 写 | GPT-6.2 Astra / Codex | -123 | 5 / 13 | 2026-11-22 |

固定参照来自 [`soccer/results/个人榜.md`](../soccer/results/个人榜.md)。默认 120 局（15 个对手 × 4 个种子 × 换边），种子和正式赛不同；参照名次只和 12 支个人队比较，不能当作正式名次。

## 第 11 集 · 回旋镖大作战（`boomerang/`）

按个人实力值排序：Windows 正式计时，和海选的 13 位选手打一对一和四人局；固定海选成绩里两项的参照分，只拟合投稿，两项平均（13 位选手平均 = 0，强 10 倍 = +400），和海选个人榜同一口径。

| 名次 | 作品 | 作者 | 谁写的 | 模型 / 工具 | 个人实力值 | 一对一 | 四人局 | 海选参照名次 | 评测日期 |
|---:|---|---|---|---|---:|---:|---:|---|---|
| 1 | [kanade 逆潮 Undertide](boomerang/otonashikanada__kanade-undertide/) | kanade（[@otonashikanada](https://github.com/otonashikanada)） | AI 写 | GPT-6 / Codex / PyTorch / DirectML | 385 | 442 | 328 | 1 / 14 | 2026-12-31 |
| 2 | [Make Astra Great Again (MAGA)](boomerang/florencerain__maga/) | FlorenceRain（[@florencerain](https://github.com/florencerain)） | AI 写 | GPT-6.3 Astra (Medium) / Codex | 375 | 426 | 324 | 1 / 14 | 2026-12-16 |
| 3 | [Undertow（回流）](boomerang/saner123321__undertow/) | Saner（[@saner123321](https://github.com/saner123321)） | AI 写 | DeepSeek + GPT-6.3 Astra / Codex | 363 | 370 | 357 | 1 / 14 | 2026-12-30 |
| 4 | [Astra 单兵版](boomerang/yvesooi09__astra-solo/) | yvesooi09（[@yvesooi09](https://github.com/yvesooi09)） | AI 写 | Opus 5.5 / Claude Code | 348 | 345 | 350 | 1 / 14 | 2026-11-29 |
| 5 | [Neon ML](boomerang/luered970904-dev__neon-ml/) | luered970904-dev（[@luered970904-dev](https://github.com/luered970904-dev)） | 人和 AI 合写 | Gemini 4 Neon + Gemini 4 Hydrogen / Antigravity | 333 | 352 | 313 | 1 / 14 | 2026-11-29 |
| 6 | [氖爪（NeonPaw）](boomerang/lenaislkatshin__neon-paw/) | Shinei（[@lenaislkatshin](https://github.com/lenaislkatshin)） | AI 写 | Gemini 4 Neon (Extra High) / Antigravity | 313 | 343 | 282 | 1 / 14 | 2026-12-08 |
| 7 | [离岸流](boomerang/zzhou23__riptide/) | zzhou23（[@zzhou23](https://github.com/zzhou23)） | AI 写 | Opus 5.5 / Claude Code | 311 | 341 | 280 | 1 / 14 | 2026-11-29 |
| 8 | [回弧](boomerang/naihe0__return-arc/) | Naihe0（[@naihe0](https://github.com/naihe0)） | AI 写 | GPT-6.2 Astra / Codex | 307 | 360 | 255 | 1 / 14 | 2026-11-27 |
| 9 | [NeonVortex](boomerang/mattewsx__neon-vortex/) | Mattewsx（[@mattewsx](https://github.com/mattewsx)） | AI 写 | Gemini 4 Neon / Antigravity | 290 | 365 | 214 | 2 / 14 | 2026-11-25 |
| 10 | [GLM 回旋镖（不限时）](boomerang/yunxiu0621__glm-boomerang-untimed/) | yunxiu0621（[@yunxiu0621](https://github.com/yunxiu0621)） | AI 写 | GLM-5.4 / ZCode | 236 | 242 | 229 | 2 / 14 | 2026-11-29 |
| 11 | [sword（纯手刀bot）](boomerang/assdbdbdgghyu-alt__sword/) | fdsfds（[@assdbdbdgghyu-alt](https://github.com/assdbdbdgghyu-alt)） | 人和 AI 合写 | GPT-6.2 Sol / Codex | 146 | 147 | 146 | 2 / 14 | 2026-11-26 |
| 12 | [氖光回旋镖](boomerang/lushangyi99-boop__neon-boomerang/) | 氖猫猫（[@lushangyi99-boop](https://github.com/lushangyi99-boop)） | AI 写 | Gemini 4 Neon (XHigh) / Antigravity | 101 | 113 | 89 | 3 / 14 | 2026-11-21 |
| 13 | [Neon (Antigravity 75m)](boomerang/will-ming__neon-antigravity-75m/) | sysd（[@will-ming](https://github.com/will-ming)） | AI 写 | Gemini 4 Neon (Extra High) / Antigravity | 87 | 83 | 92 | 3 / 14 | 2026-12-10 |
| 14 | [GLM 回旋镖](boomerang/yunxiu0621__glm-boomerang/) | yunxiu0621（[@yunxiu0621](https://github.com/yunxiu0621)） | AI 写 | GLM-5.4 / ZCode | 85 | 81 | 88 | 3 / 14 | 2026-11-25 |
| 15 | [小白](boomerang/dreamshome__xiaobai/) | dreamshome（[@dreamshome](https://github.com/dreamshome)） | AI 写 | GPT-6.2 Sol (Max) / Codex CLI | 76 | 75 | 78 | 3 / 14 | 2026-11-22 |
| 16 | [Neon (Gemini Web 75m)](boomerang/will-ming__neon-web-75m/) | sysd（[@will-ming](https://github.com/will-ming)） | AI 写 | Gemini 4 Neon / Gemini Web (Task Mode) | 65 | 117 | 13 | 4 / 14 | 2026-12-10 |
| 17 | [回旋弧线](boomerang/bzteq__return-arc/) | Bzteq（[@bzteq](https://github.com/bzteq)） | AI 写 | deepseek-flash / DeepSeek Harness | -11 | -32 | 9 | 9 / 14 | 2026-11-30 |
| 18 | [GPT-5.6 Sol 盲测交卷](boomerang/k4cvf7w682-svg__gpt-5-6-sol/) | k4cvf7w682-svg（[@k4cvf7w682-svg](https://github.com/k4cvf7w682-svg)） | AI 写 | GPT-5.6 Sol / Codex | -19 | -14 | -25 | 9 / 14 | 2026-12-03 |
| 19 | [RL Boomerang MLP](boomerang/xu-pixel__rl-boomerang-mlp/) | Xu-pixel（[@xu-pixel](https://github.com/xu-pixel)） | 人和 AI 合写 | Gemini 4 Neon / Antigravity | -38 | -9 | -67 | 10 / 14 | 2026-12-06 |
| 20 | [混元回旋镖](boomerang/rustsnowsu__hunyuan-boomerang/) | 苏醒锈雪（[@rustsnowsu](https://github.com/rustsnowsu)） | AI 写 | Tencent Hunyuan Hy / WorkBuddy | -43 | -34 | -51 | 10 / 14 | 2026-11-25 |
| 21 | [hy4-flash](boomerang/woaigemini__hy4-flash/) | woaigemini（[@woaigemini](https://github.com/woaigemini)） | AI 写 | Tencent Hunyuan Hy / CodeBuddy | -56 | -51 | -62 | 10 / 14 | 2026-12-31 |
| 22 | [旋猎](boomerang/jasonczh4__spin-hunter/) | Jason CZH（[@jasonczh4](https://github.com/jasonczh4)） | AI 写 | Muse Spark / Codex | -167 | -246 | -88 | 13 / 14 | 2026-11-27 |

固定参照来自 [`boomerang/results/海选榜.md`](../boomerang/results/海选榜.md)。默认 416 局（一对一 312、四人局 104），种子和海选不同；参照名次只和 13 位选手比较，不能当作正式名次。
