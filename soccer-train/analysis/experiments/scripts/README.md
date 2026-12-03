# 实验复现与统计脚本说明（`analysis/experiments/scripts/`）

全部脚本均已清除本机绝对路径，改为相对仓库路径与 CLI 参数。以下命令默认在 `soccer-train/analysis/experiments/` 目录执行。

| 脚本 | 依赖 | 输入来源 | 干净克隆直接运行命令 | 说明 |
|---|---|---|---|---|
| [`apply_patch.py`](apply_patch.py) | Python 3.9+ 标准库（`--compile` 需 g++） | `patches/counterfactual/*.diff`、`patches/transplant/*.diff` 与 `bots/`、`control/` | `python scripts/apply_patch.py --all --out _variants` | `--all` 还原 24 份反事实/消融 `.cpp`，`--transplant` 还原 3 份移植 donor `.hpp`；加 `--compile` 可直接调用 `workspace/build.py` 编译 |
| [`build_ext_bots.py`](build_ext_bots.py) | Python 3.9+、g++（`--gen-only` 仅需 Python） | `patches/external/{fast_game,features,internal_styles}.hpp`、`ext_astra6_solo.cpp` | `python scripts/build_ext_bots.py --out _ext_out --only sty_A_sniper ext_X1_twin_bus` | 生成并编译 11 个风格对手与 `ext_astra6_solo`（另 2 个外部主考官 `D2RelayCues`、`CrossRoster` 未入库） |
| [`build_and_run_part1.py`](build_and_run_part1.py) | Python 3.9+、g++（`--h2h` 需先 `build_engine.py`） | `patches/transplant/`、`bots/`、`../soccer/results/final/results.json.gz` | `python scripts/build_and_run_part1.py --only B_T06_opt_lut --h2h --seeds 1 --out _part1_out` | 自动还原 donor 头文件、编译移植外壳并在 10 ms 下直面官方 Astra |
| [`run_cross_ep_fair.py`](run_cross_ep_fair.py) | Python 3.9+、g++（需先 `build_engine.py`） | `bots/`、`control/`、`../soccer/bots/`、`../soccer/results/final/results.json.gz` | `python scripts/run_cross_ep_fair.py --only astra@060m:ep8-team4 --seeds 1 --out _cross_ep_out` | 按正式 44 粒种子重打跨届对阵；未入库中间快照自动跳过（`--list` 可查明细） |
| [`fit_cf_final.py`](fit_cf_final.py) | Python 3.9+ 标准库 | `results/games.jsonl.gz`、`../soccer/results/final/results.json.gz`、`--cf-dir` | `python scripts/fit_cf_final.py --check-base --boot 100` | 公开反事实 27 项配对 bootstrap 重拟合口径；`--check-base` 可直接验算 16,456 局基线，全量重算需自备 `--cf-dir` 逐局文件 |
| [`analyze_ext_final.py`](analyze_ext_final.py) | Python 3.9+、`numpy` | `results/榜单.json`、`results/games.jsonl.gz`、`analysis/data/补算_外卷终版.json` | `python scripts/analyze_ext_final.py --verify-summary` | 公开外卷 BT、相关性与方差拆分口径；`--verify-summary` 可直接核对正式榜方差拆分与外卷汇总相关性，全量重算 11,924 局需传 `--ext-jsonl` |
