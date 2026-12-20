[中文](CONDITIONS.md)

# Conditions and full record

## Common conditions

- Same player kit ([`workspace/`](workspace/); at contest time it shipped with a compiled judge and three tiers of sparring bots) and same opening prompt ([`prompts/开赛提示词_正式选手.txt`](prompts/开赛提示词_正式选手.txt)).
- 60 minutes; no submitting before minute 45. Stopping early gets the model called back; the waiting time is not counted.
- Each contestant reads and writes only its own folder; no network, no other AI.
- One `player.cpp` of at most 262,144 characters; 10 ms CPU per step, 1 GB memory.
- Machine: Windows 11, i9-13900HX; w64devkit GCC 16.2.0.

## Differences for invited and late entrants

- **GPT-6.3, three settings** (invited, their prompt says so): 2 h setting had 120 minutes (min. 90) plus a cloud TPU and used two small neural nets, a clearly better deal than everyone else; 60-minute setting used 59.7; the 10-minute setting ran at `low`.
- **Gemini Helium** joined on 12-18 (its release day), **Mistral 5 Flash** on 12-18, **Claude Opus 5.6** on 12-19 (a grey-release model we happened to hit through Claude Code). All three had the official conditions.
- **Thinking levels**: every entrant ran at the highest level available to it (Motif and Cohere have no levels, only thinking on/off), except **Sarvam**, which ran at its default and was not raised to `high`.

## Interruptions and incidents

| Contestant | What happened |
|---|---|
| GLM | stopped once at minute 42, called back |
| Motif | two API interruptions at minute 28; no notes |
| Cohere | three stops / API errors early on, crashed with an API error at minute 46. Its final file does not compile, so the 15-minute version played (both in [`bots/cohere/`](bots/cohere/)) |
| K2 | ran out of the platform's free hourly quota with no way to top up (16.1 minutes recorded, less actual work). The file lacked the last line `FIGHT_MAIN(Bot)`, which the host added (original in [`bots/k2/`](bots/k2/)) |
| Sarvam | two API interruptions plus many early stops, each called back |
| Qwen | manual client; the timer had a one-off 6-minute correction |

## Matches

- Duels: every pair × 6 maps × 20 seeds × both seats. Four-player free-for-all: fixed draw, 3 maps. Only `dojo` and `arena4` were public.
- **17-board** (96,576 games): 14 official entrants and the 3 GPT settings. **20-board** (108,672 games) adds Helium, Mistral 5 Flash and Opus 5.6; it merges incremental batches (see the `run` field), and 71 games with timeouts in one batch were replayed.
- Some programs search as deep as the clock allows, so replaying a game can change its outcome.
- Boss fights: first run 12-19 (DeepSeek, Neon, Opus 5.5), second 12-20 (Opus 5.6, Helium, DeepSeek), original programs, no joint training; 3000 HP boss against three 1000 HP players; 200 games per stage from seed 71001 on `crown6`.
