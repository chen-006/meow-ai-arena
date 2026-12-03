# 你的 TPU 机器

| 项 | 内容 |
|---|---|
| 机器 | Google Cloud TPU v5e-1：1 块 TPU v5e 芯片（16 GB 高带宽内存），AMD EPYC 24 个 CPU 线程，47 GB 内存，约 90 GB 磁盘 |
| 系统 | Ubuntu 22.04，Python 3.10 |
| `python` | 已装好 numpy 2.2、PyTorch 2.7（CPU 版）、JAX 0.6.2（TPU 版）。就是 `~/kit/.venv/bin/python`，`tpu.py` 执行命令时它已在 PATH 最前面 |
| `~/kit/` | 选手包的 Linux 版：`~/kit/骨架/`（训练环境库已编译好）、`~/kit/match.py`、`~/kit/bots/` 三个陪练 |
| `~/work/` | 你的工作目录。`tpu.py` 的命令都在这里执行；快照放 `~/work/snapshots/`，后台任务日志在 `~/work/logs/` |
| 归属 | 这台机器整场比赛只给你一个人用，全程可用；只能通过本目录的 `tpu.py` 连接 |

需要别的软件包可以在机器上用 `pip install` / `sudo apt-get install` 装（机器能上网，只用来装软件包）。

## tpu.py 怎么用（在本机当前目录运行）

```text
python tpu.py run "<命令>" [--timeout 秒]   执行一条命令，等它结束，原样显示输出和退出码（默认最多等 600 秒，超时会被结束）
python tpu.py train <名字> "<命令>"         后台运行，立刻返回；输出写进 ~/work/logs/<名字>.log
python tpu.py logs <名字> [-n 行数]          看后台任务日志的最后几行（默认 40 行）
python tpu.py wait <名字> [--seconds 秒]     等这个后台任务结束，最多等 --seconds 秒（默认 300，最多 600），然后显示日志最后几行
python tpu.py jobs                          后台任务列表：运行中 / 已结束（退出码）、用了多久
python tpu.py stop <名字>                   结束这个后台任务（连同它启动的子进程）
python tpu.py put <本地文件或文件夹> [远端目录]  上传到这个目录里（保留原名，第二个参数总是当目录），默认放进 ~/work/
python tpu.py get <远端文件或文件夹> [本地目录]  下载，默认放进本地当前目录
python tpu.py status                        机器概况：CPU 负载、内存、磁盘、TPU 正被哪个进程占用、后台任务
```

- 远端路径不以 `/` 或 `~` 开头时，按 `~/work/` 下的相对路径算。命令里可以有中文、引号、`&&`、管道。
- **几分钟以上的事一律用 `train`**：训练、大批量对局、长时间评估。`train` 启动的任务和你的会话、网络连接无关，断线了也照样跑；用 `logs`、`jobs` 随时看，想等它一会儿就用 `wait`（任务一结束就返回）。`run` 只用于很快结束的命令。
- 同一个名字同时只能有一个任务在跑；任务结束后可以用同一个名字再起（日志接着往后写）。
- 训练脚本请定时把进度打印出来（`print(..., flush=True)`），并且**定时把模型存盘**：万一任务出错，存过的模型还在。
- 每次 `tpu.py` 调用都要重新连一次机器（约 3～5 秒），一次能做完的事合在一条命令里。连不上会提示（ssh 退出码 255），过一会儿再试。上传大文件比较慢（不能压缩的数据实测约 0.2 MB/秒，下载约 1.3 MB/秒），模型权重尽量在机器上生成、打包，只下载最后的 `.cpp`。

## 要注意的

- **TPU 同一时间只能被一个进程占用**。后台训练正用着 TPU 时，再起一个用 JAX 的脚本会报错说设备被占用；这时其他脚本请加 `JAX_PLATFORMS=cpu` 只用 CPU，或者先 `stop` 掉占用 TPU 的任务。`tpu.py status` 会显示 TPU 正被哪个进程占用。
- JAX 第一次编译一个函数要几百毫秒到几秒（大模型可能几十秒，看着像卡住，别急着结束），之后很快；`~/kit/骨架/tpu_quickstart.py` 是最小示例。模拟环境在 CPU 上，每一批模拟和 TPU 之间来回搬数据有固定开销，批越大越划算。
- 24 个 CPU 线程是模拟环境和 PyTorch 共用的，线程开太多反而变慢（实测 PyTorch 训练用 8 线程比 4 线程快）。
- 机器上 `~/kit/match.py` 打的局，回放存在 `~/kit/replays/` 下（不在 `~/work/`），下载时写全路径，例如 `python tpu.py get ~/kit/replays/<文件夹或文件>`。
- 机器上编译出的程序是 Linux 版，只能在机器上用；交卷的 `player.cpp` 请拿回本机，用本机的 `match.py check` 检查（正式比赛在 Windows 上编译、判分）。
- 比赛结束前不要删 `~/work/snapshots/` 和 `~/work/logs/`。
