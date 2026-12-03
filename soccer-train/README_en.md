[简体中文](README.md)

# Episode 13 · 2v2 Soccer AI Training

Nine frontier AI models each received a dedicated **Google Cloud TPU v5e-1** VM (1 TPU v5e chip, 24 CPU threads, 47 GB RAM) and **150 minutes** to train a 2v2 soccer AI and embed its weights inside a single C++17 source file (`≤ 262,144` Unicode characters). Alongside them, **three hand-coded control entries** (same 150 minutes, no TPU) competed in the same full round-robin against **six Episode 8 final teams** and **three built-in sparring bots** — **15,312 newly played games (0 faults)** plus **2,904 reused Episode 8 games** (**18,216 games total**) fitted on a unified Bradley–Terry scale. **GPT-6.2 Astra (trained)** won with **+1703**, going **704–0–0** against all eight other trained entries.

- **What's inside**: [`workspace/`](workspace/README.md) contestant kit (no prebuilt `.exe`/`.dll`) · [`engine/`](engine/README.md) high-speed batch training environment C++ source · [`build_engine.py`](build_engine.py) one-command builder for referee, sparring bots, and training env · [`prompt.md`](prompt.md) & [`prompt_en.md`](prompt_en.md) / [`prompts/`](prompts/README.md) all contest prompts · [`bots/`](bots/README.md) all 9 trained submissions + 36 representative evolution snapshots · [`control/`](control/README.md) 3 hand-coded control submissions + 12 snapshots · [`results/`](results/README.md) official leaderboard, 15,312 per-game logs, 21×21 matrix, and training curves · [`tournament/`](tournament/README.md) one-command leaderboard verifier · [`replays/`](replays/README.md) 40 representative & evolution replays · [`analysis/`](analysis/README.md) sanitized analyses, 12-seat cost table, 4 zero-fault controlled experiments, and charts · [`renderer/`](renderer/README.md) 3D voxel soccer renderer (three.js + Blender) · [`CONDITIONS_en.md`](CONDITIONS_en.md) full conditions & incident log.
- **Reproduce the leaderboard**: run `cd soccer-train && python tournament/score.py` (Python 3.9+ stdlib only, ~90 s for 1,000 seed-block bootstraps; pass `--boot 100` for ~10 s). It reads `results/games.jsonl.gz` (15,312 games) and reuses `../soccer/results/final/results.json.gz` (2,904 games), recomputing all 21 Bradley–Terry ratings, 95% confidence intervals, 12-seat standings, and snapshot evolution ratings and checking them against `results/榜单.json` and `results/进化.csv`.

## Relation to Episode 8 ([`soccer/`](../soccer/README_en.md))

Episode 13 uses the exact same 2v2 soccer physics engine (`soccer.hpp`), 12000×8000 pitch, 1,200 steps, 10 ms/step CPU limit, and Windows referee as Episode 8, with only **two rule changes**: (1) one single C++17 file controls both players on a team; (2) source code is capped at **262,144 characters** (weights embedded directly in source).

To avoid duplicating large files, `soccer-train/` reuses shared assets from existing directories:
- Built-in sparring bots (`baseline`, `midfield`, `sparring`) are compiled from [`../soccer/sparring/`](../soccer/sparring/README.md) by `build_engine.py`.
- Official leaderboard recomputation reads Episode 8's 2,904 games directly from [`../soccer/results/final/results.json.gz`](../soccer/results/final/results.json.gz).
- Renderer avatars reuse [`../boomerang/renderer/assets/avatars/`](../boomerang/renderer/assets/avatars/NOTICE.md).

## Official Standings (18,216 Games · 0 Faults)

Anchor: `ref-baseline = 0`, 10× stronger = `+400`; 95% CIs from 1,000 seed-block bootstraps; adjacent entries whose difference CI includes 0 are tied.

| Place | Entry | Group | Model / Tool (Effort) | BT Rating (95% CI) | Score Rate vs Peers | vs Ep8 6 Teams | Source Chars | Folder |
|---:|---|---|---|---|---|---:|---:|---|
| **1** | **Astra** | Trained | GPT-6.2 Astra · Codex (`max`) | **+1703** (+1647..+1769) | 97.2% (935/18/15) | 528/0/0 | 245,293 | [`bots/gpt-6.2-astra/`](bots/gpt-6.2-astra/) |
| **2** | **Astra (Control)** | Hand-coded | GPT-6.2 Astra · Codex (`max`) | **+1537** (+1491..+1584) | 91.7% (882/18/68) | 528/0/0 | 76,220 | [`control/gpt-6.2-astra/`](control/gpt-6.2-astra/) |
| **3** | **Neon (Control)** | Hand-coded | Gemini 4 Neon · Antigravity (`xhigh`) | **+1225** (+1180..+1280) | 78.9% (755/27/186) | 526/2/0 | 90,262 | [`control/gemini-4-neon/`](control/gemini-4-neon/) |
| **4** | **Opus** | Trained | Claude Opus 5.5 · Claude Code (`max`) | **+1037** (+1007..+1071) | 67.9% (625/97/246) | 527/1/0 | 222,897 | [`bots/claude-opus-5.5/`](bots/claude-opus-5.5/) |
| **5** | **Neon** | Trained | Gemini 4 Neon · Antigravity (`xhigh`) | **+979** (+950..+1009) | 65.8% (626/33/309) | 525/2/1 | 257,008 | [`bots/gemini-4-neon/`](bots/gemini-4-neon/) |
| **6** | **Qwen** | Trained | Qwen4-Max-Preview · Qoder (highest) | **+565** (+538..+592) | 47.7% (445/50/473) | 399/30/99 | 144,314 | [`bots/qwen4-max-preview/`](bots/qwen4-max-preview/) |
| **7** | **MiniMax M4 (Makeup)** | Trained | MiniMax-M4 · OpenCode / Official API (`max`) | **+523** (+498..+553) | 44.6% (402/88/478) | 358/54/116 | 170,774 | [`bots/minimax-m4/`](bots/minimax-m4/) |
| **8** | **DeepSeek** | Trained | DeepSeek-V4.1-Flash · dsh (`max`) | **+229** (+203..+257) | 27.1% (151/334/483) | 107/183/238 | 128,712 | [`bots/deepseek-v4.1-flash/`](bots/deepseek-v4.1-flash/) |
| **9** | **Kimi** | Trained | Kimi K3.1 Pro · Kimi Code (`max`) | **+201** (+180..+220) | 21.5% (157/154/657) | 168/67/293 | 259,513 | [`bots/kimi-k3.1-pro/`](bots/kimi-k3.1-pro/) |
| **10** | **DeepSeek (Control)** | Hand-coded | DeepSeek-V4.1-Flash · dsh (`max`) | **+95** (+67..+124) | 18.3% (139/114/715) | 175/85/268 | 15,543 | [`control/deepseek-v4.1-flash/`](control/deepseek-v4.1-flash/) |
| **11** | **GLM (Rematch)** | Trained | GLM-5.4 · OpenCode (`max`) | **+48** (+25..+73) | 14.2% (62/226/680) | 19/125/384 | 149,888 | [`bots/glm-5.4/`](bots/glm-5.4/) |
| **12** | **Doubao (Rematch)** | Trained | Doubao Seed Evolving · OpenCode (`high`) | **−394** (−418..−373) | 4.0% (17/65/886) | 0/0/528 | 104,867 | [`bots/doubao-seed-evolving/`](bots/doubao-seed-evolving/) |

See [`CONDITIONS_en.md`](CONDITIONS_en.md) for all interruptions, time compensations, the GLM / Doubao rematch, and the MiniMax M4 makeup run details.

## Quick Start

> The open-source repository omits compiled binaries (`.exe`/`.dll`). Run `python build_engine.py` once before playing matches or launching the batch training environment.

```bash
cd soccer-train
python build_engine.py
cd workspace
python match.py check ../bots/gpt-6.2-astra/player.cpp
python match.py play ../bots/gpt-6.2-astra/player.cpp ../bots/gpt-6.2-astra/player.cpp ../control/gpt-6.2-astra/player.cpp ../control/gpt-6.2-astra/player.cpp --seed 1
```

To watch replays in a browser with zero setup, open [`workspace/viewer.html`](workspace/viewer.html) and drag in any `.txt` file from [`replays/`](replays/README.md).

## Video

Bilibili: `<B站链接>`

## License & Attribution

Published under the repository's [MIT license](../LICENSE). Character artwork credit: **Character design reference: 小叶子XIYZ; art and production: 喵了个猫了个咪了个猫**.
