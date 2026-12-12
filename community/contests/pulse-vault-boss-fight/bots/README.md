# 脉冲地宫·双人首领赛选手终稿

每份终稿的开发窗口均为 90 分钟。每个目录包含封存时的 `bot.cpp` 与 `loadout.json` 原始字节。

| 选手 | 批次 | 启动时的模型 ID | 推理档位 | 开发工具 |
| --- | --- | --- | --- | --- |
| [Astra 6.2](Astra62/) | 12 月 11 日三人正式赛 | `gpt-6.2-astra` | `xhigh` | Codex CLI |
| [Sol](Sol/) | 12 月 11 日三人正式赛 | `gpt-6.2-sol` | `xhigh` | Codex CLI |
| [Neon](Neon/) | 12 月 11 日三人正式赛 | `gemini-4-neon-xhigh` | `xhigh` | Antigravity CLI |
| [Astra 6.3](Astra63/) | 12 月 12 日独立补测 | `gpt-6.3-astra` | `xhigh` | Codex CLI |

模型 ID 取自两轮的 `round.json`，并与对应选手的进程启动记录核对。推理档位取自同一轮的 `round.json` 和启动脚本。Codex CLI 使用 `model_reasoning_effort="xhigh"`，Antigravity CLI 使用 `--effort xhigh`。

源码使用 C++20 和 `nlohmann/json.hpp`。使用赛事工具包的 `compile_bot.py`，把 `--source` 指向选手的 `bot.cpp`，再以 `--output` 指定二进制文件。每份源码均用该工具重新编译。两文件的 SHA-256 见[赛果记录](../results/)。
