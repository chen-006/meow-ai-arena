# NNUE 190 AVX2 R0（测试投稿）

## 这份投稿是什么

**这是一份测试投稿，不是最终模型。** 目的只有一个：验证一个按 AVX2 目标编译的 NNUE 坦克 bot 能否走通社区的自动评测流程（结构检查 → 编译 → 320 局正式模式对战 → 榜单）。

- 名字里的 `190` 是计划中的目标槽数；**本次实际提交的是现行 244 槽框架的精简单文件版**，用于验证流程，不代表新模型的强度。
- 如果自动评测失败、超时或成绩明显偏低，**请直接忽略**，不要据此判断模型或谱系的能力。

## 来源

`bot.cpp` 是我们自己的 NNUE 分支（现行提交物）的**精简单文件版**：删掉了编译期死代码、只写不读的状态、重复宏块，以及 SSE2 通用实现（整个翻译单元本来就在 AVX2 目标下编译，那份"回退"不可达）。行为与现行提交物一致，体积从 248,326 B 降到 242,989 B。

谱系：`community/tank/lite0812__nnue-vanguard`（MIT，作者 Lite0812）→ 我们的 NNUE 分支。骨架、搜索与特征编码思路来自这份 MIT 投稿，权重与调参由内部 pipeline 重新生成。

## 构建方式

单个 `bot.cpp`，不需要任何附加头文件或 `.inc`：

```bash
g++ -O2 -std=c++20 -static \
  -I<官方 tank/workspace> \
  bot.cpp <官方 tank/workspace>/tank_main.cpp -o bot.exe
```

本机 g++ 16.2.0 编译通过，约 10 s，无错误、无警告。

## 预期行为

- 只依赖官方 `tank.hpp` 和 C++ 标准库，只定义 `init` 与 `decide`，没有自己的 `main`。
- 不读写文件、不联网、不启动其他程序、单进程单线程运行。
- 按原生正式预算自行截止：首回合 2000 CPU 毫秒，之后每回合 50 CPU 毫秒。
- 推理路径的 AVX2 只通过函数级 `__attribute__((target("avx2,fma")))` 打开（热点函数 `infer_avx`），**不使用文件级 `#pragma GCC target`**。AVX2 是编译期目标属性，不要求评测机在编译期显式加 `-mavx2`。
- 如果评测机不支持 AVX2，本程序会非法指令退出；这正是本次测试想确认的一点。

## 修正记录

- **2026-12-06（1）**：联合出招哈希表的计数器原名 `jn`，在 Ubuntu/glibc 上与 `<math.h>` 的贝塞尔函数 `double jn(int, double)` 重名，导致 Linux 编译失败（MinGW 不暴露该符号，本地未能复现）。已重命名为 `jcnt`。
- **2026-12-06（2）**：去掉文件级 `#pragma GCC target("avx2,fma,bmi,bmi2,popcnt")`。该 pragma 在 GCC 13/libstdc++ 下与 `always_inline` 的 STL 成员冲突——`std::deque` 的 allocator 析构函数报 `target specific option mismatch`。AVX2 改回只留在热点函数的 attribute 上，这正是 v4 时代能通过评测的形态。
