# 选手包

> 开源版选手包需要先运行 `python make_player_pack.py` 生成：在本目录下得到 `_pack/第一阶段/`（埋雷）和 `_pack/第二阶段/`（找雷）。比赛时发给选手的就是这两个目录的样子，开源版为了不重复存放模拟器和 8 份作品，只放源文件。

```bash
cd elevator/workspace
python make_player_pack.py
```

| 源文件 | 进入哪个包 |
|---|---|
| `第一阶段/README.md`、`第一阶段/需求说明.md` | 第一阶段的规则和物业给的 7 条需求（第二阶段**不给**需求说明） |
| `第二阶段/README.md` | 第二阶段的规则（`{N}`、`{ROSTER}` 等占位符在打包时替换成 8 和参赛名单） |
| `_共用/接口说明.md`、`_共用/clock.py` | 两个阶段都有：调度程序接口；`python clock.py` 看已用和剩余时间（需要主办方写的 `clock.json`，自己玩时没有它会提示找不到） |
| `_共用/tools/` | 第一阶段的自检工具（`smoke.py` 冒烟、`check.py` 雷清单审核、`compare.py` 两份代码同场景对比、`gen.py` 随机场景）；打包时再放入 `../judge/` 的 `judge_lib.py`、`mines.py` 和删掉隐藏需求口径的 `core.py` |
| `_第二阶段tools/` | 第二阶段的自检工具（`check2.py` 检查雷报告格式、`compare.py`、`smoke.py`、`gen.py`、`pub.py`） |
| `示例程序/` | 最小示例调度程序（能送人，但很慢，也不懂老板层和报修） |

第二阶段包里的 `作品/` 来自 [`../works/`](../works/)，`悬赏榜.md` 按 [`../results/审核.json`](../results/审核.json) 里成立的雷算出每份作品的总悬赏。
