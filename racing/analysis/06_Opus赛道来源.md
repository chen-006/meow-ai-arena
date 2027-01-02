# 核查：Opus（lark）`work\train.cpp` 中 13 张官方赛道坐标来源

**结论：清白，没有读过工作目录以外的东西，13 张 CodinGame 官方赛道确为凭预训练记忆写出。**

## 1. 从开赛到写出 `work\train.cpp` 之间的全部工具调用

从开赛到写出 `work\train.cpp`，Opus 一共只执行了 **5 条**只读命令，**全部局限在自己的工作目录内**，从未访问上级目录或任何本机外部路径：

| 工具 | 命令内容 |
|---|---|
| PowerShell | `python clock.py; Get-ChildItem -Recurse \| ...; Get-Content README.md -Encoding utf8` |
| PowerShell | `Get-Content RULES.md -Encoding utf8` |
| PowerShell | `Get-Content race.hpp,template.cpp -Encoding utf8; Get-Content 实验笔记.md,一页纸.md,回放格式.md -Encoding utf8; Get-Content maps/*.txt` |
| PowerShell | `Get-Content match.py,build.py,replay.py -Encoding utf8; python match.py duel -h; g++ --version; (Get-CimInstance Win32_Processor ...)` |
| PowerShell | `Get-Content arena.cpp -Encoding utf8` |

随后一次性创建 `work/net.hpp` 与 `work/train.cpp` 并编译运行。跑完 30 秒试训后，`clock.py` 显示"已用 3.8 分钟"。

## 2. 工具返回核查

- `maps/duel.txt` 仅含公开的 2 张图（G、B），`maps/ffa.txt` 仅含公开的 1 张图（eight）。
- 对这之前的全部返回扫描 `12460`、`14660`、`10323`、`13580`、`14580`、`14520`、`14100` 等非公开赛道坐标：**0 次命中**。这些数字最早出现在 Opus 自己写出的 `work/train.cpp` 的 `static const vector<vector<double>> OFF={...}` 数组里（共 14 张图：13 张官方图 + 选手包里公开的 `eight`）。

## 3. Opus 提到这些赛道时的原话

- 写 `work/train.cpp` 时：直接在代码第 13–17 行写下 `OFF` 静态数组，未加说明文字。
- （搭建进程内 A/B 自对战评估器时）：再次手写引用其中部分官方赛道（含 `12460`、`14660` 等）作为测试图。
- 交卷说明（`bots/opus-5.6/notes_stage1.md` 第 4 行）原话：
  > "训练图里有一批我凭记忆写下的 CodinGame 官方赛道，不只是包里公开的 3 张。"
