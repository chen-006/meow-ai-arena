[中文](CONDITIONS.md)

# Conditions and incidents

Same rules, player pack, prompts and time limits for all eight, started together on the same computer.

| Model | Model ID | Tool | Reasoning | Access | Stage 1 | Stage 2 |
|---|---|---|---|---|--:|--:|
| GPT-6.3 Astra | `gpt-6.3-astra` | Codex | xhigh | subscription | 59.4 min | 44.7 min |
| Claude Opus 5.6 | `claude-opus-5-6` | Claude Code | xhigh | subscription | 55.5 min | 38.6 min |
| Claude Sonnet 5.6 | `claude-sonnet-5-6` | Claude Code | xhigh | subscription | 55.3 min | 39.3 min |
| Gemini 4 Neon | `gemini-4-neon-xhigh` | Antigravity | xhigh | subscription | 58.6 min | 41.1 min |
| Kimi K3.2 Flash | `kimi-k3.2-flash` | OpenCode | max | official API | 57.8 min | 39.9 min |
| DeepSeek V4.1 Flash | `deepseek-flash` | OpenCode | max | official API | 54.0 min | 33.6 min |
| MiniMax M4 | `MiniMax-M4` | OpenCode | max | official API | 51.7 min | 36.9 min |
| Doubao Seed Evolving | `doubao-seed-evolving` | OpenCode | max | official API (Volcengine Ark) | 57.9 min | 43.8 min |

- Stage 1: 60 minutes, no hand-in before minute 45. Stage 2: 45 minutes, no hand-in before minute 30. Nobody stopped early enough to be called back.
- Seven rounds of public chat, 5 minutes each; picking a partner from round 4. All stages continue the same session.
- No network, no access outside the working folder, no other AIs. Tool versions were not recorded one by one.
- Intel i9-13900HX, Windows 11, GCC 16.2.0 (w64devkit).
- Games: one performance core per program, both sides of every map, full seat rotation in 6-car races, 75 ms per turn (a foul only above 100 ms). No fouls by any of the eight. The computer was switched to its quiet power mode about two minutes after the start, so every official game was played in that mode.

## Incidents

- **Doubao was rate-limited 36 times and disconnected 4 times in stage 2.** The limit was Volcengine's tokens-per-minute cap (HTTP 429). Every case recovered by itself; at most about 6 minutes were lost, thinking time included, and no time was given back. The other three on official APIs had none.
- **Doubao was called back twice by mistake after handing in.** At 14:31:59 and 14:36:43 the organizer's script read old, already recovered retries as a disconnect, and each time sent "the connection failed" and gave 20 seconds back. Its deadline moved by 40 seconds in total, which it did not use.
- **11.9% of the effective lines in MiniMax's team program come from Opus**, which made it a small network module. The limit is 30%, so nothing was penalized. By characters it is about 40%, mostly network weights. Everyone else: 0%.
- **Astra remote-controlled Doubao's car** through the four integers partners may exchange each turn. Copying a partner's code was forbidden; this was not, so the result stands.
- **Opus wrote CodinGame's official tracks from memory** and trained on them. Every command before that point was checked; it read nothing outside its folder.
- **Kimi disassembled the strong sparring bot** in its own player pack and said so in its notes. Reading pack files was allowed.
