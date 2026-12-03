[简体中文](README.md)

# Episode 13 · 2v2 Soccer AI Training

Eight frontier AI models each received a dedicated **Google Cloud TPU v5e-1** VM (1 TPU v5e chip, 24 CPU threads, 47 GB RAM) and **150 minutes** to train a 2v2 soccer AI and embed its weights inside a single C++17 source file (`≤ 262,144` Unicode characters). Alongside them, **three hand-coded control entries** (same 150 minutes, no TPU) competed in the same full round-robin against **six Episode 8 final teams** and **three built-in sparring bots** — **13,552 newly played games (0 faults)** plus **2,904 reused Episode 8 games** (**16,456 games total**) fitted on a unified Bradley–Terry scale. **GPT-6.2 Astra (trained)** won with **+1692**, going **616–0–0** against all seven other trained entries.

- **What's inside**: [`workspace/`](workspace/README.md) contestant kit (no prebuilt `.exe`/`.dll`) · [`engine/`](engine/README.md) high-speed batch training environment C++ source · [`build_engine.py`](build_engine.py) one-command builder for referee, sparring bots, and training env · [`prompt.md`](prompt.md) & [`prompt_en.md`](prompt_en.md) / [`prompts/`](prompts/README.md) all contest prompts · [`bots/`](bots/README.md) all 8 trained submissions + 32 representative evolution snapshots · [`control/`](control/README.md) 3 hand-coded control submissions + 12 snapshots · [`results/`](results/README.md) official leaderboard, 13,552 per-game logs, 20×20 matrix, and training curves · [`tournament/`](tournament/README.md) one-command leaderboard verifier · [`replays/`](replays/README.md) 32 representative & evolution replays · [`analysis/`](analysis/README.md) sanitized analyses, cost table, 4 zero-fault controlled experiments, and charts · [`renderer/`](renderer/README.md) 3D voxel soccer renderer (three.js + Blender) · [`CONDITIONS_en.md`](CONDITIONS_en.md) full conditions & incident log.
- **Reproduce the leaderboard**: run `cd soccer-train && python tournament/score.py` (Python 3.9+ stdlib only, ~95 s for 1,000 seed-block bootstraps; pass `--boot 100` for ~10 s). It reads `results/games.jsonl.gz` (13,552 games) and reuses `../soccer/results/final/results.json.gz` (2,904 games), recomputing all 20 Bradley–Terry ratings, 95% confidence intervals, tie groups, and snapshot evolution ratings and checking them against `results/榜单.json` and `results/进化.csv`.

## Relation to Episode 8 ([`soccer/`](../soccer/README_en.md))

Episode 13 uses the exact same 2v2 soccer physics engine (`soccer.hpp`), 12000×8000 pitch, 1,200 steps, 10 ms/step CPU limit, and Windows referee as Episode 8, with only **two rule changes**: (1) one single C++17 file controls both players on a team; (2) source code is capped at **262,144 characters** (weights embedded directly in source).

To avoid duplicating large files, `soccer-train/` reuses shared assets from existing directories:
- Built-in sparring bots (`baseline`, `midfield`, `sparring`) are compiled from [`../soccer/sparring/`](../soccer/sparring/README.md) by `build_engine.py`.
- Official leaderboard recomputation reads Episode 8's 2,904 games directly from [`../soccer/results/final/results.json.gz`](../soccer/results/final/results.json.gz).
- Renderer avatars reuse [`../boomerang/renderer/assets/avatars/`](../boomerang/renderer/assets/avatars/NOTICE.md).

## Official Standings (16,456 Games · 0 Faults)

Anchor: `ref-baseline = 0`, 10× stronger = `+400`; 95% CIs from 1,000 seed-block bootstraps; adjacent entries whose difference CI includes 0 are tied.

| Place | Entry | Group | Model / Tool (Effort) | BT Rating (95% CI) | Score Rate vs Peers | vs Ep8 6 Teams | Source Chars | Folder |
|---:|---|---|---|---|---|---:|---:|---|
| **1** | **Astra** | Trained | GPT-6.2 Astra · Codex (`max`) | **+1692** (+1633..+1762) | 96.9% (847/18/15) | 528/0/0 | 245,293 | [`bots/gpt-6.2-astra/`](bots/gpt-6.2-astra/) |
| **2** | **Astra (Control)** | Hand-coded | GPT-6.2 Astra · Codex (`max`) | **+1524** (+1478..+1571) | 90.9% (794/18/68) | 528/0/0 | 76,220 | [`control/gpt-6.2-astra/`](control/gpt-6.2-astra/) |
| **3** | **Neon (Control)** | Hand-coded | Gemini 4 Neon · Antigravity (`xhigh`) | **+1209** (+1162..+1263) | 76.8% (667/27/186) | 526/2/0 | 90,262 | [`control/gemini-4-neon/`](control/gemini-4-neon/) |
| **4** | **Opus** | Trained | Claude Opus 5.5 · Claude Code (`max`) | **+1018** (+984..+1055) | 64.7% (537/97/246) | 527/1/0 | 222,897 | [`bots/claude-opus-5.5/`](bots/claude-opus-5.5/) |
| **5** | **Neon** | Trained | Gemini 4 Neon · Antigravity (`xhigh`) | **+958** (+924..+989) | 62.4% (538/33/309) | 525/2/1 | 257,008 | [`bots/gemini-4-neon/`](bots/gemini-4-neon/) |
| **6** | **Qwen** | Trained | Qwen4-Max-Preview · Qoder (highest) | **+566** (+537..+595) | 47.7% (409/32/439) | 399/30/99 | 144,314 | [`bots/qwen4-max-preview/`](bots/qwen4-max-preview/) |
| **7–8 (tie)** | **DeepSeek** | Trained | DeepSeek-V4.1-Flash · dsh (`max`) | **+213** (+187..+241) | 27.4% (149/276/455) | 107/183/238 | 128,712 | [`bots/deepseek-v4.1-flash/`](bots/deepseek-v4.1-flash/) |
| **7–8 (tie)** | **Kimi** | Trained | Kimi K3.1 Pro · Kimi Code (`max`) | **+206** (+185..+226) | 23.7% (157/154/569) | 168/67/293 | 259,513 | [`bots/kimi-k3.1-pro/`](bots/kimi-k3.1-pro/) |
| **9** | **DeepSeek (Control)** | Hand-coded | DeepSeek-V4.1-Flash · dsh (`max`) | **+96** (+68..+126) | 20.0% (139/112/629) | 175/85/268 | 15,543 | [`control/deepseek-v4.1-flash/`](control/deepseek-v4.1-flash/) |
| **10** | **GLM (Rematch)** | Trained | GLM-5.4 · OpenCode (`max`) | **+46** (+22..+70) | 15.2% (62/216/602) | 19/125/384 | 149,888 | [`bots/glm-5.4/`](bots/glm-5.4/) |
| **11** | **Doubao (Rematch)** | Trained | Doubao Seed Evolving · OpenCode (`high`) | **−396** (−420..−375) | 4.4% (17/65/798) | 0/0/528 | 104,867 | [`bots/doubao-seed-evolving/`](bots/doubao-seed-evolving/) |

See [`CONDITIONS_en.md`](CONDITIONS_en.md) for all interruptions, time compensations, and the GLM / Doubao rematch details.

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
