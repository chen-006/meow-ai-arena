# 第 13 期《训练 AI 踢足球》收录清单（`MANIFEST.md`）

本文件按照仓库统一的 [`docs/open-source-scope.md`](../docs/open-source-scope.md) 列出第 13 期目录 `soccer-train/` 收录了什么、剔除了什么，以及与比赛现场原件的差别。

## 一、收录内容

| 目录 / 文件 | 内容 | 原样 / 适配说明 |
|---|---|---|
| `workspace/` | 赛时训练组选手包全部 25 个源文件（对应发布包 `2c2d5a20…`，不含 `.exe`/`.dll`） | `README.md`、`match.py`、`骨架/环境/soccer_env.py` 增加缺失编译产物指引；`build.py` 改查 `tools/w64devkit`；`arena.cpp` 移除本机沙箱回退路径；其余 20 个文件逐字节原样 |
| `engine/` | 高速批量训练环境源码（`envlib.cpp`、`bots.hpp`、`README.md`） | 源码原样；三档陪练直接复用 `../soccer/sparring/` |
| `build_engine.py` | 一键编译裁判、三档陪练与训练环境动态库 | 开源新增 |
| `prompt.md`、`prompt_en.md`、`prompts/` | 训练组与手写对照组全部提示词原文（开赛、叫回、中断续接、收卷） | 提示词模板逐字原样 |
| `bots/` | 9 位训练选手最终 `player.cpp`、`notes.md`、`收卷记录.json` + 36 份代表性训练快照 | 全部逐字节原样（GLM / 豆包为正式重赛终版，MiniMax M4 为 12-03 同条件补赛终版）；36 份快照按统一 4 节点规则精选 |
| `control/` | 3 位手写对照组最终 `player.cpp`、`notes.md`、`收卷记录.json` + 12 份代表性本机快照 | 源码与快照逐字节原样；`gemini-4-neon/notes.md` 脱敏 2 处本机报错路径 |
| `results/` | 正式榜（`榜单.md`/`榜单.json`）、15,312 局 `games.jsonl.gz`、21×21 `对阵矩阵.csv`、编译检查、`evo_games.jsonl.gz`、快照进化表/图与终版训练曲线 | `榜单.md` 标题统一为对外“第 13 期”；逐局数据 gzip 压缩 |
| `tournament/` | 比赛原版 `bt.py` 与一键复算核对脚本 `score.py` | `bt.py` 原样；`score.py` 直接复用 `../soccer/results/final/results.json.gz` |
| `replays/` | 40 局代表性回放（36 局训练 9 席全对阵覆盖 + 4 局开场进化）与 `index.json` | 逐字节原样 |
| `analysis/` | 脱敏定稿分析稿（数据总汇、十一大横向专题、MiniMax M4 横向补录、全部逐席解析含 M4 档案/讲述/解剖、12 席花费表、4 份 0 故障专题实验）、27 份实验变体/移植 diff 补丁与 6 个脱敏复现/统计脚本（`experiments/patches/`、`scripts/`）、9 份结构化 JSON/CSV（含 `曲线_MiniMax.json`）与 9 张高清图表 | 经 GPT 核对修订；清理了编导写稿指示、原始会话引用、心声原文摘录与本机绝对路径 |
| `renderer/` | 3D 体素足球渲染器（`src/` Blender 管线 + `web/` three.js 管线 + 贴图 + 自制踢球音效） | 本机绝对路径改为环境变量与相对路径；头像复用 `../boomerang/renderer/assets/avatars/`；Mixkit 音效缺省优雅跳过 |
| `CONDITIONS.md`、`CONDITIONS_en.md` | 比赛条件、TPU 规格与全部中断/补时/重赛/事故记录 | 开源新增 |
| `source_manifest.json` | 全部收录关键文件及比赛原件二进制 SHA-256 清单 | 开源新增 |

## 二、明确不收录的内容

- **编译产物与缓存**：任何 `.exe`、`*.dll`、`*.so`、`build/`、`__pycache__/`、`*.pyc`、`_soccer_box/`。
- **解说稿、配音与成片**：全部解说稿、初稿/旁白稿、字幕（`.srt`/`.ass`）、配音成品、成片工程、纯享版大视频（`.mp4`）、渲染中间帧（`_work/`、`样片/`、`样张/`、`web/_out/`）。
- **第三方不可再分发素材**：Mixkit 音效文件（`欢呼.mp3` #462、`终场哨.mp3` #614）、`three.js` 第三方库打包文件（均在 `renderer/THIRD_PARTY_NOTICES.md` 与 `audio/music.md` 写明来源与获取方式）。
- **选手原始会话与思考流**：`logs/*_stdout.jsonl`、`wire.jsonl`、`opencode.db`、会话记录及原始思考内容。
- **主办方运营与运维脚本**：`赛场.py`、`机群.py`、`叫回.py`、`打包选手包.py`、看门狗/监控脚本、GCP 项目 ID、SSH 密钥（`_keys/`）、API 密钥与账号余额记录。
- **选手工作目录全量快照与未入选中间文件**：`工作目录快照.zip`（单份几十至数百 MB）、全量 97 份快照中未入选的其余 61 份（其逐局评估结果保留于 `results/` 与 `analysis/data/曲线_MiniMax.json`）、GLM/豆包重赛前受损场次产物、前期未修订草稿分析文件。
