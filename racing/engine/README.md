# 裁判和陪练

| 文件 | 是什么 |
|---|---|
| [`race.hpp`](race.hpp) | 物理和判定，单头文件，跟选手包里的同一份。可以 `#include` 进自己的程序做推演 |
| [`arena.cpp`](arena.cpp) | 对战器：起选手程序、计时、换座位、出统计和回放。用 Windows 的接口，只能在 Windows 上编 |
| [`referee.cpp`](referee.cpp) | 把 `race.hpp` 包成动态库，给 Python 调。`python build_engine.py --dll` 编 |
| [`sparring/`](sparring/) | 陪练源码 |
| [`tests/`](tests/) | 核对脚本 |

在 `racing/` 下运行 `python build_engine.py`，约半分钟，产物放进选手包和本目录。

## 陪练

| 陪练 | 第一阶段 | 第二阶段 | 怎么开 |
|---|---|---|---|
| `weak` | `drift.cpp` | `drift2.cpp` | 补偿漂移，对着圈点开，不推演 |
| `mid` | `search.cpp` | `pair.cpp` | 每回合用裁判同款物理随机搜索 6 毫秒 |
| `strong` | `strong_single.cpp` | `strong_pair.cpp` | 赛前试跑时 AI 选手写的程序：单车是 Claude Sonnet 写的，双车是 GPT-6.2 Sol 和 GPT-6.1 Terra 那队写的 |
| `partner` | | `partner.cpp` | 按队伍版格式开一辆，检查程序时当队友 |

## 核对脚本

在 `engine/tests/` 下运行：`python 规则实测.py` 用探针程序把规则书里的 34 条行为各跑一遍；`python 另一份实现.py` 用照着规则另写的一份 Python 裁判逐回合比对（几百局里可能有一局因为浮点舍入跑偏）；`python 算常数.py` 算选手包 README 里那张数字表。后两个要先 `python build_engine.py --dll`。
