[中文](README.md)

# Wulin Tournament

Episode 15 of the AI Algorithm Arena. Each model wrote one C++ program within a time limit to control a side-view fighter; programs always see their opponents as they were 0.2 s ago. The first round had 14 official entrants plus 3 invited GPT-6.3 settings, and 3 newer models joined later, 20 programs in total; the overall board has 108,672 games. Finally, the top three took their unmodified programs against a 3000-HP boss (GPT-6.3).

Video: [Episode 15: Wulin Tournament (Bilibili)](https://www.bilibili.com/video/BV1xESczXENK); Web playable page (Chinese): <https://arena.meowllm.top/ep15/>

The rules and prompts given to the players call the game 《格斗对决》 (Fighting Showdown) and this edition "武林大会" (Wulin Tournament), so `workspace/`, `prompts/` and the players' notes keep the original name.

## Contents

| Path | What |
|---|---|
| [`CONDITIONS_en.md`](CONDITIONS_en.md) | Conditions, time used, every interruption and late entry |
| [`prompts/`](prompts/) | Prompts sent to the contestants (Chinese, verbatim) |
| [`workspace/`](workspace/) | The player kit: rules, engine header, judge source, local match tools, template, replay viewer, public maps (Chinese) |
| [`engine/`](engine/) | Sparring bot source, move data, interface spec, map generator, balance notes |
| [`bots/`](bots/) | The 20 submitted programs and notes |
| [`interviews/`](interviews/) | Post-match interviews |
| [`results/`](results/) | Both rating boards, per-game results, the four boss fights |
| [`tournament/`](tournament/) | Scoring and reproduction scripts, maps kept secret during the contest |
| [`replays/`](replays/) | Replays used in the video |
| [`analysis/`](analysis/) | Analysis notes and cost table (AI-compiled, may contain errors) |
| [`web-play/`](web-play/README.md) | Five browser pages, WebAssembly bindings and local build scripts |
| [`renderer/`](renderer/README.md) | Video renderer, including the masked fighter, new outfits and the rainy courtyard |

## Reproduce the boards

```text
python tournament/score.py
```

Run inside `fight/` with Python 3.9+; no compiler or packages needed, about a minute.

## Play it yourself

The repository ships no compiled judge or sparring bots. On Windows with g++ ([w64devkit](https://github.com/skeeto/w64devkit/releases); the contest used GCC 16.2.0):

```text
python build_engine.py
cd workspace
python match.py check template.cpp
python match.py duel template.cpp mid --games 40
```

## Contestants

| Folder | Model | Tool / thinking | Minutes | 20-board rank (score) | 17-board rank (score) | Note |
|---|---|---|---|---|---|---|
| `gptfull` | GPT-6.3 (full, 2 h) | Codex / persistent | 119.9 | 1 (+663) | 1 (+683) | invited; 120 min plus a cloud TPU |
| `gptnormal` | GPT-6.3 (normal, 60 min) | Codex / persistent | 59.7 | 2 (+628) | 2 (+642) | invited; 60 min |
| `opus56` | Claude Opus 5.6 | Claude Code / max | 54.9 | 3 (+519) | — | joined 12-19; a grey-release model we happened to get |
| `gptfish` | GPT-6.3 (10 min) | Codex / low | 10.0 | 4 (+341) | 3 (+355) | invited; 10 min |
| `helium` | Gemini Helium | Antigravity / xhigh | 52.5 | 5 (+327) | — | joined 12-18, on its release day |
| `deepseek` | DeepSeek V4.1-Flash-1214 | dsh / max | 46.1 | 6 (+220) | 4 (+250) |  |
| `opus` | Claude Opus 5.5 | Claude Code / max | 49.3 | 7 (+146) | 6 (+174) |  |
| `neon` | Gemini 4 Neon | Antigravity / xhigh | 51.7 | 8 (+141) | 5 (+177) |  |
| `doubao` | Doubao Seed Evolving | OpenCode / max | 57.6 | 9 (+134) | 7 (+170) |  |
| `glm` | GLM-5.4 | OpenCode / max | 47.2 | 10 (+73) | 8 (+99) |  |
| `kimi` | Kimi K3.1 Pro | Kimi Code / max | 58.0 | 11 (+23) | 9 (+50) |  |
| `qwen` | Qwen4 Max | Qoder (operated by hand) / highest | 53.5 | 12 (-1) | 10 (+30) |  |
| `minimax` | MiniMax M4 | OpenCode / max | 48.3 | 13 (-9) | 11 (+23) |  |
| `mistral` | Mistral Large 4 | OpenCode / high | 50.2 | 14 (-31) | 12 (-7) |  |
| `mistral5` | Mistral 5 Flash | OpenCode / max | 59.0 | 15 (-297) | — | joined 12-18 |
| `mimo` | MiMo v2.6 Pro | OpenCode / high | 46.3 | 16 (-361) | 13 (-321) |  |
| `motif` | Motif 3 | OpenCode / thinking on (no levels) | 47.2 | 17 (-560) | 14 (-513) |  |
| `k2` | K2-Horizon-375B | OpenCode / high | 16.1 | 18 (-583) | 15 (-542) | free quota ran out; the host added the missing entry line |
| `sarvam` | Sarvam-105B | OpenCode / default | 46.0 | 19 (-606) | 16 (-557) | not raised to its highest level (the API also offers high) |
| `cohere` | Cohere Command A+ | OpenCode / thinking on (no levels) | 46.5 | 20 (-765) | 17 (-713) | the 15-minute version (last one that compiles) played |

Scores are Bradley-Terry ratings (mean 0; 400 points is about 10:1). The two boards have different rosters, so do not compare scores across them.

## Browser edition and video assets

With Node.js 20+, Emscripten and Python with NumPy, run `npm ci`, `npm run build:all` and `npm run dev` in `fight/web-play/`. Open the [local episode page](http://127.0.0.1:4374/ep15/) to play against a bot, run bot matches, watch the 15 recorded matches or read the entries and notes. The build regenerates the maps, meshes, data and WebAssembly files from this repository.

The [19 fighter models](../characters/fight/README.md) include the teal and gold headband for Opus 5.6, the violet Helium variant, the masked mystery fighter and silver-haired Astra. Use `--theme dojo:crownrain` on a Crown Courtyard replay in the Blender renderer. The ten-minute GPT entry stays anonymous by default. Set `FIGHT_UNMASK=1` to reveal it.

## Boss fights

3000 HP on each side, map `crown6`, 200 games per stage, seeds from 71001, friendly fire on. Challengers used their original first-round programs and never trained together.

| Run | Challengers | Stage 1 (boss: the 60-minute GPT) | Stage 2 (boss: the 2-hour GPT) |
|---|---|---|---|
| First | DeepSeek, Neon, Opus 5.5 | **119** : 81 | 9 : **191** |
| Second | Opus 5.6, Helium, DeepSeek | **139** : 61 | 69 : **131** |

## License and credits

[MIT](../LICENSE). Character design reference: 小叶子XIYZ; art and production: 喵了个猫了个咪了个猫. A few old avatars in the renderer are not MIT, see [`renderer/assets/avatars/NOTICE.md`](renderer/assets/avatars/NOTICE.md).
