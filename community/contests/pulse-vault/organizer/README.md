# 脉冲地宫主持裁判

主持人使用。这里含当届正式赛池和完整地图。请另发独立的选手工作区。

在 Windows x64 分发包根运行，解压目录名可含中文和空格。运行依赖同级的 `tools/python/python.exe` 和 `tools/w64devkit/bin/g++.exe`。无需安装原游戏、系统 Python 或连接网络。

```powershell
.\tools\python\python.exe -B .\organizer\judge.py --stage mid --bot "参赛者=参赛者目录\submission" --output .\本轮中场 --jobs 2 --verify-replays --compact
.\tools\python\python.exe -B .\organizer\judge.py --stage final --bot "参赛者=参赛者目录\submission" --output .\本轮终场 --jobs 2 --verify-replays --compact
```

终场同批评测可重复指定 `--bot`，每人指向自己的封存源码。每次使用新的输出目录。中场使用 v16、25 局，给每位选手对应的 `feedback/<选手名>/`。终场使用 v17、250 局，按正常通关数、有效终局钱包总和排序。逐局成绩在 `leaderboard.md` 和 `scores.json`。保留整个结果目录，其中的 `replays/` 保存各局的动作和计时。中场另有 25 份 `feedback/` 玩家记录，供选手在下半程使用。

想看某一局，可从主持包目录用局号导出。裁判用原开局和动作重建逐拍回放，核对归档中的 SHA-256 后写出 HTML。多选手成绩使用 `--name` 选择选手。

```powershell
.\host.cmd replay mid-01 --results .\本轮中场 --name 参赛者
.\host.cmd replay fresh-064 --results .\本轮终场 --name 参赛者
```

`inventory.json` 记录分发文件的 SHA-256。旧池清单用于正式赛池的注册与去重校验。完整 HTML 包含裁判全图数据，播放器内嵌，不依赖本机素材。
