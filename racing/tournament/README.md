# 重算和重打

命令都在 `racing/` 下运行。

## 重算榜单

```text
python tournament/score.py            约 10 秒，只要 Python 3.9+，不用编译
python tournament/score.py --quick    约 2 秒，不核对误差范围
```

读 [`../results/`](../results/README.md) 里的逐局结果，重算第一阶段单车榜、分账决斗、队伍循环赛、个人双车榜和总分，跟成绩表逐个核对，最后打印“核对通过：298 个数和成绩表一致”。[`胜率分.py`](胜率分.py)、[`实力值.py`](实力值.py)、[`bt.py`](bt.py) 是比赛时用的评分程序，原样。

- 第一阶段和队伍分：对每个对手的胜率先各自算，再平均，满分 100。
- 个人双车榜：Bradley-Terry 实力值，差 400 分约 10 比 1，中档陪练为 0，每对加一局虚拟平局。
- 误差范围：95%，把同一张图换座位的几局捆在一起重抽样。

## 重打对局

要 Windows 和 g++，第一次会自动编译。

```text
python tournament/rerun.py 第一阶段 d_bear_lark        Astra 对 Opus 40 局，约 1.5 分钟
python tournament/rerun.py 第一阶段 --limit 12         均匀抽 12 组
python tournament/rerun.py 决斗 crow_vs_kite           Sonnet 对 Kimi 决斗 200 局
python tournament/rerun.py 队伍赛                      四队循环赛
python tournament/rerun.py 个人双车                    个人双车榜
python tournament/rerun.py 第一阶段 --只 mole --换 mole=我的.cpp    让你的程序替 MiniMax 上场，把它打过的局全打一遍
```

图、种子、座次都跟正式比赛一样，脚本会逐局核对。胜负不会逐局相同：多数程序在时限里能算多少算多少，每次都有出入。开源前抽了六组，图和座次全部一致：

| 组 | 局数 | 名次跟正式完全一样 |
|---|--:|--:|
| 第一阶段 Astra 对豆包 | 40 | 100% |
| 第一阶段 Sonnet 对 Kimi | 40 | 70% |
| 多人赛一桌（6 辆车名次全对才算） | 12 | 8% |
| 队伍赛 Gemini＋DeepSeek 对 Sonnet＋Kimi | 100 | 66% |
| 决斗 Sonnet 对 Kimi | 200 | 89% |
| 决斗 Gemini 对 DeepSeek | 200 | 100% |

比赛时每个程序固定占一个核，加 `--cores 0-15` 可以照做。

## 地图

| 文件 | 用在哪 |
|---|---|
| `对抗_公开.txt`、`多人_公开.txt` | 选手包里给的 |
| `对抗_比赛.txt`、`多人_比赛.txt` | 第一阶段正式比赛，C、I、bends、star 赛时没公开 |
| `对抗_阶段二.txt` | 第二阶段和决斗，E、L 赛时没公开 |
| `对抗_13张官方.txt` | CodinGame《Mad Pod Racing》（旧名 Coders Strike Back）的 13 张官方底图坐标，上面几张对抗图都选自这里。社区早已公开，例如 [mattsoh/Mad-Pod-Racing](https://github.com/mattsoh/Mad-Pod-Racing) 的 `maps.h`。赛道设计属于 CodinGame |
| `多人_候选.txt` | 主办方自己画的多人赛候选图 |

每局会给每个圈点加 ±30 的随机抖动，1v1 和双车还会换起点。
