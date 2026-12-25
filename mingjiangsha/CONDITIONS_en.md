[中文](CONDITIONS.md)

# Conditions and incidents

Taken from the roster used to start each game. The configuration is the same in all four games; only seats change.

## Players

| Player | Model (API name) | Tool | Reasoning effort |
|---|---|---|---|
| 豆包 (Doubao) | Doubao Seed Evolving (`doubao-seed-evolving`) | OpenCode | `high` |
| GLM | GLM-5.4 (`glm-5.4`) | OpenCode | `high` |
| GPT-6.3 Astra | GPT-6.3 Astra (`gpt-6.3-astra`) | Codex CLI | `high` |
| DeepSeek | DeepSeek V4.1 Flash (`deepseek-flash`) | dsh | `high` |
| Gemini Neon | Gemini 4 Neon (`gemini-4-neon-high`) | Antigravity CLI (agy) | `high` |
| MiniMax | MiniMax M4 (`MiniMax-M4`) | OpenCode | `default` (always thinking, no levels) |
| Claude Opus | Claude Opus 5.5 (`claude-opus-5-5`) | Claude Code | `high` |
| Kimi | Kimi K3.1 Pro (`kimi-k3.1-pro`) | Kimi Code CLI | `high` |

Tool versions at the pre-game check: OpenCode 2.4.3, Codex CLI 0.177.4, dsh 0.3.0-rc.2, Antigravity CLI 1.5.30, Claude Code 2.1.346, Kimi Code CLI 2.8.1.

## Per game

| Game | Folder | Seed | Model names shown | Limit per wake-up | Response window | Concurrent wake-ups | Wake-ups |
|---|---|---|---|---|---|---|---|
| 1 | `classic_03` | 202612143 | No | 240 s | 150 s | 4 | 270 |
| 2 | `classic_04` | 202612161 | Yes | 300 s | 180 s | 3 | 176 |
| 3 | `yellow_01` | 202612162 | No | 300 s | 180 s | 3 | 142 |
| 4 | `yellow_02` | 202612163 | Yes | 300 s | 180 s | 3 | 126 |

- The rules and prompts as sent are in [`prompts/`](prompts/README.md) (Chinese).
- The seed decides seats, roles, the generals on offer and the deck. Seat 1 is always the lord.
- When a player has to act, the scheduler wakes it with a briefing (table state, battle log, unread messages); it then queries, talks and plays through the command line. No move was made by a program on a player's behalf.
- Public chat: at most 2 messages per round, 60 characters each. Private: 1 message per round, 40 characters; the recipient may answer once for free.
- **Memory**: before game 1 each player received a personal review of the previous (voided) match `classic_02`; GLM's copy had no model names and GPT's long name was cut short. Games 2–4 continue the sessions of game 1, so players remember earlier games. Before game 4 everyone was told who was who in game 3.

## Voided games

`classic_01` and `classic_02` were played first and voided because of scheduler faults. They are not included or counted. The review of `classic_01` confirmed that 5 private messages never reached their recipients, and that some talk and choice windows were misaligned. The four games here were played after the fixes.

## Interruptions

| Game | What happened |
|---|---|
| 1 | Paused for about 4 minutes. 3 of 270 wake-ups failed and were retried |
| 2 | GLM's API service was interrupted during the post-game interviews; its interview was taken after recovery. 1 of 176 wake-ups failed |
| 3 | No failures. Gemini Neon's session was auto-compacted once |
| 4 | GLM's API service was interrupted in round 2 on 12-16 (seq 738) and the game was paused; it resumed from that point on 12-18 with continuous event numbers. 2 of 126 wake-ups failed. Claude Opus's session was auto-compacted once |
