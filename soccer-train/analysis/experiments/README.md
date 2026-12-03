# 控制变量与反事实专题实验（`analysis/experiments/`）

本目录收录第 13 期赛后围绕关键机制争议所做的 **4 份 0 故障终版控制变量实验报告**、**全部轻量级变体补丁与移植/外卷源码（`patches/`）** 以及 **脱敏后的统计与复现脚本（`scripts/`）**，全部对应结果 JSON 位于 [`../data/`](../data/)。

## 四份专题实验一览

| 报告 | 对应结果数据 | 补丁与脚本 | 干净克隆可复现性 |
|---|---|---|---|
| [`反事实与消融终版.md`](反事实与消融终版.md) | [`../data/补算_反事实终版.json`](../data/补算_反事实终版.json) | [`patches/counterfactual/`](patches/README.md)（24 份 unified diff）+ [`scripts/apply_patch.py`](scripts/apply_patch.py)、[`scripts/fit_cf_final.py`](scripts/fit_cf_final.py) | **可还原并编译全部 24 份纯代码变体**，`fit_cf_final.py --check-base` 可直接复算 16,456 局基线；报告 27 项中 12 项为纯代码改动（对应补丁）、3 项直接用已收录快照、12 项依赖未入库的中间权重检查点（见下）；另 12 份补丁是逐席解析里引用的小样本消融（手写 Astra/Neon 单因素开关、千问网格与精修）。全量重拟合需自行跑出 1,672 局/项逐局文件 |
| [`外卷盲测终版.md`](外卷盲测终版.md) | [`../data/补算_外卷终版.json`](../data/补算_外卷终版.json) | [`patches/external/`](patches/README.md) + [`scripts/build_ext_bots.py`](scripts/build_ext_bots.py)、[`scripts/analyze_ext_final.py`](scripts/analyze_ext_final.py) | **可直接生成并编译 11 个风格对手（A～G、X1～X4）与 `ext_astra6_solo`**，`analyze_ext_final.py --verify-summary` 可直接核对官方方差拆分与外卷汇总相关性；另 2 位评测池外部主考官（`D2RelayCues`、`CrossRoster`）源码与 11,924 局原始外卷逐局未入库 |
| [`移植公平性实验.md`](移植公平性实验.md) | [`../data/坐实_移植公平性.json`](../data/坐实_移植公平性.json) | [`patches/transplant/`](patches/README.md)（3 份 donor diff + 15 个移植外壳 + 微基准源码）+ [`scripts/build_and_run_part1.py`](scripts/build_and_run_part1.py) | **可直接一键生成 3 份 donor 头文件、编译全部 15 个移植变体并在 10 ms 严格计时下与官方 Astra 原版实战对决** |
| [`跨届公平对比实验.md`](跨届公平对比实验.md) | [`../data/坐实_跨届公平对比.json`](../data/坐实_跨届公平对比.json) | [`scripts/run_cross_ep_fair.py`](scripts/run_cross_ep_fair.py) | **可直接调用仓库内第 13 期已收录代表快照与第 8 集 `../../soccer/bots/` 开打**（44 粒种子复用 `../../soccer/results/final/results.json.gz`）；未入库的个别中间快照（如 045m/075m/090m）在运行时自动提示跳过 |

## 怎么复现（先决条件与快捷命令）

1. 如需编译变体或本地开打，先在 `soccer-train/` 目录运行 `python build_engine.py` 生成裁判 `workspace/arena.exe` 和三档陪练。
2. 下面命令均在 `soccer-train/analysis/experiments/` 目录执行（已在干净克隆中实测通过）：

```bash
# 1. 一键应用全部 24 份反事实/消融补丁，并编译验证
python scripts/apply_patch.py --all --out _variants
python scripts/apply_patch.py --only astra_pure_nn opus_no_sure ctl_astra_nomsg --out _variants --compile

# 2. 生成并编译外卷盲测风格对手（A~G + X1~X4）与 Astra6Solo
python scripts/build_ext_bots.py --out _ext_out --only sty_A_sniper ext_X1_twin_bus ext_astra6_solo

# 3. 移植公平性实验：还原 donor 头文件、编译 B_T06_opt_lut 并在 10 ms 下直面官方 Astra
python scripts/build_and_run_part1.py --only B_T06_opt_lut --h2h --seeds 1 --out _part1_out

# 4. 跨届公平对比：编译第 13 期 Astra 60 分钟快照对阵第 8 集冠军 Astra×Terra（正式 10 ms）
python scripts/run_cross_ep_fair.py --only astra@060m:ep8-team4 --seeds 1 --out _cross_ep_out

# 5. 统计脚本口径自检（纯 Python / numpy，无需编译或原始实验大逐局）
python scripts/fit_cf_final.py --check-base --boot 100
python scripts/analyze_ext_final.py --verify-summary
```

## 哪些项不能在仓库内直接一键全量复跑（及原因）

1. **反事实中更换了未入库中间检查点的条目**：`astra_fast64`（`u0064` 权重）、`opus_v4_4500`、`qwen_bp60k`（`snap_150`）、`qwen_v7_bp85k`、`ds_latest_f16`（FP16 重打包权重）、`kimi_ppo11`、`kimi_i8_sm`（`snap_105`）、`glm_snap_045`、`glm_v5_last_sure`、`doubao_v5`、`doubao_v6_f16`、`doubao_pre`（首赛版）的原始权重检查点未打包入库（避免重复存放多份 150～260 KB 权重文件）；而 `opus_snap120`、`neon_snap120`、`ds_best836`（即 `deepseek/snapshots/snap_120.cpp`）已直接收录于 `bots/*/snapshots/`，所有纯代码修改项均已收为 `patches/counterfactual/*.diff`。
2. **45,000+ 局反事实与 11,924 局外卷原始逐局 JSONL**：体积过大未打包，全部汇总结果见 [`../data/补算_反事实终版.json`](../data/补算_反事实终版.json) 与 [`../data/补算_外卷终版.json`](../data/补算_外卷终版.json)；`fit_cf_final.py` 与 `analyze_ext_final.py` 保留完整参数化统计口径供复核或对自跑逐局重算。
3. **外卷主考官 `D2RelayCues`、`CrossRoster`**：属赛后评测池外部程序，未随仓收录源码；其余 12 个外卷对手（A～G、X1～X4、Astra6Solo）均可由 `build_ext_bots.py` 直接生成并编译。
4. **跨届对比中未入库的中间时刻快照**：`bots/*/snapshots/` 每家精选 4 个时间点，其余时刻（如 045m / 075m / 090m）源码未全量入库，`run_cross_ep_fair.py --list` 会清晰标出每组对阵是否可直接在仓内复跑。

更多补丁清单与脚本参数见 [`patches/README.md`](patches/README.md) 与 [`scripts/README.md`](scripts/README.md)。
