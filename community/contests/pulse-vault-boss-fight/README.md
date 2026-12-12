# 脉冲地宫·双人首领赛（Pulse Vault: Boss Fight）

由 [@Laphiala](https://github.com/Laphiala) 投稿的社区独立编程赛，沿用[《脉冲地宫》](../pulse-vault/)的逐拍操作。**90 分钟，写一个 C++20 Bot，用三套合计不超过 2,000 金的配装挑战两位首领。** 你能让它少花多少钱，仍然稳定打完连战？

[十二局精选](viewer/index.html) · [角色与动作图鉴](viewer/art-showcase.html) · [赛果和逐局数据](results/) · [四份选手终稿](bots/) · [自己开赛](organizer/README.md)

![连战第 187 局第 303 拍，搭档在右上角被抓，主角与指挥家之间隔着一片火场](viewer/preview.png)

*补测中，Astra 6.3 没买任何装备。图中搭档刚被抓住，距通关还剩 12 拍。*

## 这场比赛考什么

双人战里，Bot 每拍只能给两人下**同一条方向指令**。想让主角往右追击，又要让搭档避开火焰，可以先让其中一人靠住柱子，再让另一人多走一格。进入反向状态后，同一条指令又会把两人送往相反方向。能预判几拍后的站位，才知道现在该进攻、调整间距，还是退一步保住两人。

开发阶段还得判断哪种失误值得花钱补救。单人战里用掉的食物，到了连战后半程可能正好救命。选手能跑完整练习局、看逐拍观测、自建练习房，最终要在没见过的布局和召唤顺序下检验自己的判断。

| 挑战 | 目标 | 拍数上限 | 权重 |
| --- | --- | ---: | ---: |
| 单人战 `ringer` | 敲钟，引守钟人撞锣，抓住眩晕时机攻击 | 240 | 25% |
| 双人战 `duet` | 同步踩踏板，拿到金琴，移动攻击指挥家 | 420 | 25% |
| 连战 `relay` | 连过两场，主角保留前一场剩余的生命、装备和物资 | 660 | 50% |

## 怎么看回放

下载并保留整个 [viewer](viewer/) 目录，用新版 Chrome 或 Edge 打开 `viewer/index.html`。GitHub 网页上的 HTML 链接显示源文件。播放器可以离线使用，按空格播放或暂停，左右方向键逐拍查看，M 和 S 分别切换音乐与音效。[导出说明](viewer/README.md)介绍了如何把自己打的一局做成单个 HTML。

- [Astra 6.2 · 单人 #282](viewer/replays/astra62-ringer-282.html#step=48)　刚从冰封里脱身，守钟人第二次撞锣。第 62 拍，一把匕首飞过七格收场。
- [Sol · 连战 #496](viewer/replays/sol-relay-496.html#step=300)　第 303 拍仅剩 1 HP，靠一份鸡肉撑到了第 404 拍。
- [Neon · 双人 #005](viewer/replays/neon-duet-005.html#step=410)　双人战限时 420 拍，恰好在最后一拍击倒指挥家。
- [Astra 6.3 · 连战 #187](viewer/replays/astra63-relay-187.html#step=268)　先被冰封，随后搭档被抓。四份终稿中只有这一份赢了这局，两人全程无伤。

## 赛制与计分

每位选手独立开发 **90 分钟**，每 5 分钟留档一次，只评截止时的 `submission/bot.cpp` 和 `submission/loadout.json`。没有中场反馈。同一批 500 个隐藏种子各打三关，每位选手共 1,500 局。首拍限时 2,000 毫秒，后续每拍 500 毫秒。

设三关的加权通关率为 `P`，三套固定配装的合计花费为 `C`。全场共用 2,000 金，各关可以自由分配。配装只算一次，买了却没使用的道具也计入花费。

```text
P = (单人胜场 + 双人胜场 + 2 × 连战胜场) / 2000
总分 = 4000 × P + (2000 − C) × P²
```

通关率越高，省下来的钱越值分。例如同为 80% 的加权通关率，花满 2,000 金得 3,200 分，花 1,500 金得 3,520 分。总分相同先比总胜场，再比表现最差一关的胜场，仍相同则并列。[完整选手规则与通信协议](organizer/practice/README.md)

## v0.9.7 实战记录

| 终稿 | 单人 / 500 | 双人 / 500 | 连战 / 500 | 花费 | 加权通关率 | 总分 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| [Astra 6.2](bots/Astra62/) | 463 | 470 | 460 | 538 | 92.65% | 4960.9841 |
| [Sol](bots/Sol/) | 366 | 346 | 332 | 1978 | 68.80% | 2762.4136 |
| [Neon](bots/Neon/) | 0 | 413 | 0 | 1990 | 20.65% | 826.4264 |
| [Astra 6.3（同图补测）](bots/Astra63/) | 497 | 491 | 490 | 0 | 98.40% | 5872.5120 |

前三份是 2026 年 12 月 11 日的正式赛终稿。Astra 6.3 于次日独立开发，使用同一批开局补测，单列展示。[逐局对照表](results/paired-results.csv)每行对应一个开局的一关，包含四份终稿的结果。四份代码都保留原始字节，模型、推理档位及工具见[选手记录](bots/)。这项独立比赛不计入主仓库社区榜。

## 在本机跑起来

用 Windows x64、Python 3.11+ 和支持 C++20 的 g++ 验证过。第三方依赖 [nlohmann/json 及其 MIT 许可](organizer/third_party/nlohmann/) 随源码提供。无需安装其他游戏。

**先试两张图。** 在本比赛目录打开 PowerShell，确保 `g++` 在 PATH 中，或把下方 `$cc` 换成编译器的完整路径。下面会编译裁判、评测一份终稿、复验六局，并导出第一局连战。

```powershell
$cc = 'g++'
$run = Join-Path $env:TEMP ('pulse-boss-' + [guid]::NewGuid())
$kit = Join-Path $run 'host'
$sample = Join-Path $run 'sample.json'
$out = Join-Path $run 'matches'
python -B -X utf8 organizer/judge.py prepare --out $kit --compiler $cc
'[7, 17]' | Set-Content -Encoding ascii -LiteralPath $sample
python -B -X utf8 organizer/judge.py judge --kit $kit --seeds $sample --entrant Astra62 bots/Astra62 --out $out --compiler $cc --jobs 2
python -B -X utf8 viewer/export_replay.py "$out/entrant-001/contest.json" --sim "$out/kit/boss_sim.exe" --level relay --ordinal 1 --out "$run/relay.html" --name Astra62
Write-Output $run
```

**开一场完整比赛。** 把[这段提示](给主持Agent.txt)交给主持 Agent，或按[主持指南](organizer/README.md)自己操作。每轮在本地新抽 500 个种子。历史数据可以用来复算得分，新抽的开局与历史比赛不同。

只把 `export` 导出的独立练习包交给选手。仓库内有裁判源码、往届解法和回放，应与参赛工作区隔离。评测会实际编译并运行 C++ 代码，请使用独立的低权限环境运行外来提交。
