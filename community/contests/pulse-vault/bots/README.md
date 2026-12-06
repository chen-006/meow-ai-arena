# 五位选手的正式交卷

这里收录 v1.9.9 的五份 60 分钟终稿，分别来自 2026-12-03 的四人复测和 12 月 6 日 Carbon 的同图补测。每个目录包含该选手封卷时的全部 C++ 源文件及本地头文件。发布前逐文件核对了裁判封存的 SHA-256。每位选手在同一批 250 张开局上的成绩见[分场成绩](../赛后对照/上届成绩.md)。

| 选手 | 主程序 | 同目录头文件数 | 正常通关 | 终局钱包 |
| --- | --- | ---: | ---: | ---: |
| Astra | [Astra/bot.cpp](Astra/bot.cpp) | 3 | 212 / 250 | 61,508 |
| Sol | [Sol/bot.cpp](Sol/bot.cpp) | 4 | 83 / 250 | 42,409 |
| Carbon | [Carbon/bot.cpp](Carbon/bot.cpp) | 1 | 66 / 250 | 55,893 |
| Neon | [Neon/main.cpp](Neon/main.cpp) | 4 | 29 / 250 | 45,177 |
| Hydrogen | [Hydrogen/main.cpp](Hydrogen/main.cpp) | 4 | 17 / 250 | 45,670 |

**复跑时请传整个选手目录。** 例如，在赛事根目录运行下面的命令，可对 Sol 的终稿跑 25 局中场。改用 `--stage final` 可跑 250 局正式图，每次使用新的输出目录。

```powershell
.\host.cmd evaluate --stage mid --submission .\bots\Sol --output "$env:LOCALAPPDATA\PulseVault\sol-mid-01" --jobs 4
```

主持开一场新的限时赛时，把 `host.cmd init` 生成的 `player/` 单独交给选手。这五份历史源码供观众阅读、赛后分析和独立复跑。
