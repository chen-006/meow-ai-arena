[简体中文](CONDITIONS.md)

# Competition Conditions & Incident Log (Episode 13 · 2v2 Soccer AI Training)

This document records the exact models, agent harnesses, reasoning efforts, cloud TPU specifications, actual elapsed time, and every interruption, time compensation, rematch, makeup run, and evaluation incident across all 12 entries (9 training entries + 3 hand-coded controls).

## 1. Shared Rules & Hardware

| Item | Specification |
|---|---|
| Game rules | Identical to Episode 8 [`soccer/workspace/RULES.md`](../soccer/workspace/RULES.md) (same `soccer.hpp`, 12000×8000 pitch, 1,200 steps, 10 ms CPU/step, 1,000 ms step 0, 1 GB RAM), with only 2 changes: (1) one single C++17 file controls both players on a team; (2) source size `≤ 262,144` Unicode characters (weights embedded in source). |
| Time limit | **150 minutes** hard limit; contestants may not finish before **120 minutes** (stopping early triggers a callback into the same session with idle waiting time refunded). |
| Reasoning effort | Unified at each tool/model's highest supported reasoning level (Codex `max` without `ultra`; Claude Code `max`; Antigravity `xhigh`; dsh `max`; Kimi Code `max`; OpenCode `max` / Doubao `high` / MiniMax M4 always-on default `max`; Qoder manual highest). |
| Cloud TPU VM (training group) | One dedicated **Google Cloud TPU v5e-1** (`v5litepod-1`, `v2-alpha-tpuv5-lite`) per contestant: 1 TPU v5e chip (16 GB HBM), 24 AMD EPYC CPU threads, 47 GB RAM, ~90 GB disk, Ubuntu 22.04 with Python 3.10, numpy 2.2, PyTorch 2.7 (CPU), JAX 0.6.2 (TPU), and the Linux kit in `~/kit/`. |
| Host & compiler | Windows host, w64devkit GCC (`-std=c++17 -O2 -static -Wl,--stack,67108864`). |
| Official evaluation | 21 entrants total (9 training + 3 controls + 6 Episode 8 final teams + 3 built-in sparring bots); 44 Episode-8 seeds × side swap = 88 games per pair; **15,312 newly played games** (0 faults, including 1,760 MiniMax M4 games) + **2,904 reused Episode-8 games** = **18,216 games** fitted jointly with Bradley–Terry (`ref-baseline = 0`, 10× stronger = `+400`, 1,000 seed-block bootstraps). |

## 2. Contestant Roster (Times in PST, UTC−8)

"Used" = seal time − start time − refunded time (compensation, idle time before a callback); seats with compensation or callbacks also show the adjusted start.

### Training Group (9 Entries)

| Seat | Model | Tool / Channel | Effort | Batch | Start (PST) | Seal (PST) | Used | Finish | Incidents / Callbacks |
|---|---|---|---|---|---:|---:|---:|---|---|
| `astra` | GPT-6.2 Astra | Codex CLI | `max` | Batch 1 | 2026-12-01 09:34:17 | 12:04:19 | 150.0 min | Time limit | None |
| `neon` | Gemini 4 Neon | Antigravity CLI (`agy`) | `xhigh` | Batch 1 | 2026-12-01 09:34:22 | 11:58:11 | 143.8 min | Self-stop | None |
| `deepseek` | DeepSeek-V4.1-Flash | dsh | `max` | Batch 1 | 2026-12-01 09:34:30 | 11:41:14 | 126.7 min | Self-stop | None |
| `kimi` | Kimi K3.1 Pro | Kimi Code CLI | `max` | Batch 2 | 2026-12-01 20:03:41 (counted from 20:17:20 after refunding idle time) | 22:17:35 | 120.2 min | Self-stop (API credit exhausted at 119.9 min; past 120 min floor) | Called back once at 81.3 min with idle time refunded |
| `qwen` | Qwen4-Max-Preview | Qoder (manual) | highest | Batch 2 | 2026-12-01 20:31:17 | 23:01:23 | 150.0 min | Time limit | None |
| `opus` | Claude Opus 5.5 | Claude Code CLI | `max` | Batch 2 | 2026-12-01 20:06:57 (counted from 20:32:57 after the 26-min compensation) | 22:48:28 | 135.5 min | Self-stop | TPU VM OOM freeze (20:16–20:42); rebooted & compensated **+26 min (1,560 s)** |
| `glm` | GLM-5.4 | OpenCode CLI (Git Bash) | `max` | Rematch | 2026-12-02 02:40:37 (counted from 02:43:34 after refunding idle time) | 04:50:18 | 126.7 min | Self-stop | Rematched after Batch-2 shell fault; API 429 at 107.8 min, resumed & refunded 177 s |
| `doubao` | Doubao Seed Evolving | OpenCode CLI (Git Bash) | `high` | Rematch | 2026-12-02 02:40:40 | 05:00:20 | 139.7 min | Self-stop | Rematched after Batch-2 shell fault; 0 interruptions in rematch |
| `minimax` | MiniMax M4 (`MiniMax-M4`) | OpenCode CLI (Git Bash) · MiniMax Official API (pay-as-you-go) | `max` (always-on) | Makeup | 2026-12-03 08:18:55 | 10:42:28 | 143.5 min | Self-stop | None (2026-12-03 same-conditions makeup run) |

### Hand-Coded Control Group (3 Entries, No TPU)

| Seat | Model | Tool | Effort | Start (PST) | Seal (PST) | Used | Finish | Incidents |
|---|---|---|---|---:|---:|---:|---|---|
| `ctl-astra` | GPT-6.2 Astra | Codex CLI | `max` | 2026-12-01 05:19:12 | 07:46:24 | 147.2 min | Self-stop | None |
| `ctl-neon` | Gemini 4 Neon | Antigravity CLI (`agy`) | `xhigh` | 2026-12-01 05:19:12 | 07:27:37 | 128.4 min | Self-stop | None |
| `ctl-deepseek` | DeepSeek-V4.1-Flash | dsh | `max` | 2026-12-01 05:19:12 | 07:19:53 | 120.7 min | Self-stop | None |

## 3. Summary of Interruptions, Rematches & Evaluation Incidents

1. **GLM-5.4 & Doubao Batch-2 Host Shell Fault → Full Rematch**: On 2026-12-01 evening, OpenCode CLI invoking Microsoft Store `pwsh.exe` hit Windows `os error 5` (Access Denied) on >70% of shell tool calls for both GLM and Doubao. After switching OpenCode to Git Bash, both contestants received fresh TPU VMs and a clean rematch starting 2026-12-02 02:40 PST (0 `os error 5` errors). Official rankings and repository submissions use the rematch versions.
2. **Claude Opus 5.5 TPU OOM Freeze**: Between 20:16 and 20:42 PST, Opus's TPU VM froze due to RAM exhaustion; the organizer rebooted the VM and compensated **26 minutes (1,560 s)**.
3. **Kimi K3.1 Pro Callback & Credit Exhaustion**: Stopped early at 81.3 min (called back with idle wait refunded), then stopped at 119.9 min due to API credit exhaustion and sealed at 120.2 min. A stray scheduled task triggered a no-op callback at 23:59 without modifying any sealed files and was immediately cancelled.
4. **GLM-5.4 Rematch Mid-Run API 429**: Exited at 107.8 min due to API `429` (insufficient balance); resumed immediately after top-up with 177 s idle time refunded, finishing voluntarily at 126.7 min.
5. **Doubao CPU-Only Training**: Although assigned an identical TPU v5e-1 VM, Doubao's rematch scripts trained strictly on CPU with PyTorch and never invoked the TPU accelerator (contestant design choice, not a hardware fault).
6. **Post-Match Evaluation Fault Reruns**: Initial evaluation runs overlapped with heavy host analysis workloads, producing 259 faulted games (mostly Kimi) and 224 Astra timeout games after merging the GLM/Doubao rematch. All affected games were replayed on an idle host on 2026-12-02 06:26 PST (13,552 games, 0 faults).
7. **2026-12-03 MiniMax M4 Same-Conditions Makeup Run**: On 2026-12-03 at 08:18:55 PST, a 9th training contestant — **MiniMax M4** (`MiniMax-M4`, OpenCode CLI with Git Bash, MiniMax Official API pay-as-you-go, thinking always-on default `max`) — was added under the exact same contestant kit, prompts, 150/120 min clock, and dedicated TPU v5e-1 VM (`us-south1-a`). It finished voluntarily at 143.5 min (10:42:28 PST) with 170,774 chars and 0 interruptions. Preserving all 13,552 earlier official games, 1,760 new games (0 faults) were played against all 20 other entrants, bringing the final official record (`results/games.jsonl.gz`) to **15,312 games (0 faults)** and **18,216 games** jointly fitted with Episode 8.
