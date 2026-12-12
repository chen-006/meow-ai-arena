# 脉冲地宫·双人首领赛主持指南

本工具从源码构建 v0.9.7-planA 裁判，准备独立练习包，采集 90 分钟终稿，并在同一批种子上按方案 A 评分和复验。需要 Python 3.11 或更新版本，以及支持 C++20 的 g++。以下 PowerShell 命令从本比赛目录（`community/contests/pulse-vault-boss-fight/`）运行。

## 赛前准备

在主持人专用目录中构建裁判、抽取种子。示例中的路径请按现场环境填写，所有输出必须使用新路径。

```powershell
$cc = 'g++'
$private = 'path/to/private-round'
$kit = Join-Path $private 'build'
$seeds = Join-Path $private 'seeds.json'
python -B -X utf8 organizer/judge.py prepare --out $kit --compiler $cc
python -B -X utf8 organizer/judge.py seeds --out $seeds
```

若 g++ 不在 PATH，将 $cc 设为编译器的完整路径。构建会核对装备表，生成本机裁判和样例 Bot，并在 $kit/pins.json 记录源码、程序与练习文件的 SHA-256。同一轮应保留这份构建，供选手练习、正式评审和复验使用。每轮用 seeds 命令新抽 500 个互不重复的 64 位无符号整数，保存原始文件和命令打印的 SHA-256。

每位选手分别导出一份练习包。以下使用两名选手举例，可按需继续添加。

```powershell
$seatA = 'path/to/isolated-seat-a'
$seatB = 'path/to/isolated-seat-b'
python -B -X utf8 organizer/judge.py export --kit $kit --out $seatA
python -B -X utf8 organizer/judge.py export --kit $kit --out $seatB
```

请向选手仅提供各自的导出目录、编译器路径和统一的开赛与截止时间。开赛后先读练习包内的《开赛说明》。赛中仅授予选手各自练习目录的访问权限。参赛环境应隔离仓库、裁判源码、历史 Bots、主办资料及其他席位，并禁用联网。公开仓库可获得源码，盲赛依赖上述环境隔离。正式评审会运行参赛者的 C++ 程序，主持工具负责校验评审文件。评审陌生提交应使用专用环境和低权限账号，并隔离主机账号、凭据及其他工作目录。

## 90 分钟正式赛

在约定时间前启动采集，保持窗口与机器运行至出现终稿收卷记录。请勿在开赛前向选手开放目录。示例安排五分钟后开赛，发给选手的时间应与 schedule.json 一致。

```powershell
$start = [DateTimeOffset]::Now.AddMinutes(5).ToString('yyyy-MM-ddTHH:mm:sszzz')
$capture = Join-Path $private 'capture'
python -B -X utf8 organizer/judge.py capture --kit $kit --seeds $seeds --start $start --out $capture --entrant '选手甲' (Join-Path $seatA 'submission') --entrant '选手乙' (Join-Path $seatB 'submission')
```

开赛时间必须在未来并带时区。主持端每五分钟自动尝试采集 bot.cpp 和 loadout.json。第 5 至 85 分钟的快照用于留档，最后只评第 90 分钟的 sealed 版本。选手无需中途汇报。每次采集会记录计划时间、实际读写时间及文件指纹。按时交卷前请先确认两个提交文件已保存，截止即停止改动。capture.json 只在全部终稿收齐时生成，绑定终稿、时间表、裁判构建及开赛时的种子文件。

收卷成功后评审，只使用该次开赛所绑定的原始种子数组与裁判构建。每个种子跑单人战 ringer、双人战 duet 和连战 relay，每位选手共 1,500 局。

```powershell
$match = Join-Path $private 'match'
python -B -X utf8 organizer/judge.py match --kit $kit --seeds $seeds --capture $capture --out $match --compiler $cc --jobs 4
```

等所有对局完成复验后，在输出根目录查看 leaderboard.json 和 leaderboard.txt。每位选手的评分记录和重放结果在 sealed/entrant-001/ 等目录。缺失终稿、无效配装、超预算、编译失败、裁判故障和复验不一致会使评审失败。已开始试跑的失败记录保存在 failure.json、contest.log 等文件中。Bot 崩溃、超时或回复无效的个别局按未胜计，已执行动作仍会重放。

## 只评已有 Bot

用 judge 直接评审现有目录中的 bot.cpp 和 loadout.json，可跳过计时和收卷。各方仍使用同一份有序种子数组。正式口径使用新生成的 500 个共享种子，快速试跑可自备较少种子的 JSON 数组，例如 [1, 17, 9907]。正式种子文件应始终留在主持端，首次练习或调试请使用不同的种子文件。

```powershell
$review = Join-Path $private 'review'
python -B -X utf8 organizer/judge.py judge --kit $kit --seeds $seeds --out $review --compiler $cc --jobs 4 --entrant 'Astra62' bots/Astra62 --entrant 'Sol' bots/Sol --entrant 'Neon' bots/Neon --entrant 'Astra63' bots/Astra63
```

judge 将第一个选手的结果写入 entrant-001/，其余按参数中的顺序编号。省略评审或收卷命令的 --out 时，输出在 build/duet/ 的带时间戳子目录。--jobs 控制每位选手的并发种子与重放数，选手依次评审。

## 计分与复验

设每关打 N 局，P =（单人战胜场 + 双人战胜场 + 2 × 连战胜场）÷ 4N。连战连过两个阶段才计一胜。C 是三套装备的合计花费，最高为 2,000 金。总分为 4,000 × P + (2,000 − C) × P²。依次按精确总分、总胜场、三关中最少的单关胜场排序，均相同则并列。

复验使用输出目录自带的同一份裁判。完整终局应出现 MATCH，Bot 失败局的动作前缀应出现 PREFIX_MATCH。以下命令复验一份正式赛记录，去掉 --case 1 可复验该人的全部对局。已有 Bot 评审的路径省略 sealed/。

```powershell
python -B -X utf8 (Join-Path $match 'kit/practice.py') replay (Join-Path $match 'sealed/entrant-001/contest.json') --case 1
```

赛前保管原始种子、裁判构建、收卷和评审目录。公开发布榜单或回放前，先完成赛程并核对发布范围，评审目录含种子、Bot 源码和完整试跑记录。每个结果中的模拟器指纹绑定本次构建，复验应保留同一份可执行文件。
