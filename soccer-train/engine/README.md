# 引擎与训练环境源码

本目录存放第 13 期《训练 AI 踢足球》高速批量训练环境的 C++ 源码，其余引擎文件与第 8 集 [`soccer/`](../../soccer/) 共用，不重复拷贝：

| 组件 | 源码位置 | 说明 |
|---|---|---|
| 规则引擎 | [`../workspace/soccer.hpp`](../workspace/soccer.hpp) | 单头文件物理与规则引擎，与第 8 集 `soccer/workspace/soccer.hpp` 逐字节相同 |
| 本地裁判 | [`../workspace/arena.cpp`](../workspace/arena.cpp) | Windows 裁判源码（移除了主办方本机沙箱回退路径） |
| 三档陪练 | [`../../soccer/sparring/`](../../soccer/sparring/README.md) | 基准（`plan16`）、中档陪练（`plan32_b1.5`）、强档陪练（`pro_b0_n128`），直接复用第 8 集源码 |
| 批量训练环境 | [`envlib.cpp`](envlib.cpp)、[`bots.hpp`](bots.hpp)、[`../workspace/骨架/环境/nnfeat.hpp`](../workspace/骨架/环境/nnfeat.hpp) | OpenMP 多线程并行仿真库，编译为 `workspace/骨架/环境/soccer_env.dll`（Linux 为 `libsoccer_env.so`），内置 `roles` / `baseline` / `midfield` / `sparring` 四个对手 |

在上层 `soccer-train/` 运行：

```bash
python build_engine.py
```

即可一次性编译生成裁判 `workspace/arena.exe`、三档陪练 `workspace/bots/*.exe` 与训练环境库 `workspace/骨架/环境/soccer_env.dll`（Linux 可加 `--env-only` 仅编译 `libsoccer_env.so`）。
