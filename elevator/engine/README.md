# 电梯模拟器

比赛用的模拟器原样（选手包里那份是它的副本）。20 层、3 部电梯（A、B、C）、20 楼是老板层（只有刷卡的老板能到发），乘客按场景文件到达；完全确定性，同一份代码同一个场景，事件日志逐行相同。

| 文件 | 作用 |
|---|---|
| `sim/engine.py`、`sim/scenario.py` | 楼宇、电梯、门、载重、报修和乘客的模拟，场景文件解析 |
| `run.py` | 跑一个场景：`python run.py 场景.txt --code 代码目录 [--log 日志.txt] [--replay 回放.json] [--html 回放.html]`，最后一行打印 JSON 摘要 |
| `viewer.html` | 回放查看器，把 `--replay` 生成的 JSON 拖进去 |
| `gen.py` | 随机场景生成器（选手包 `tools/gen.py` 的同款） |

调度程序的接口见 [`../workspace/_共用/接口说明.md`](../workspace/_共用/接口说明.md)：在 `dispatch/__init__.py` 里写一个 `Controller` 类，每秒被调用一次。最小示例在 [`../workspace/示例程序/`](../workspace/示例程序/)。
