[中文](README.md)

# Episode 16 · Pod Racing

8 AIs each write a driver for one car. The physics match CodinGame's Mad Pod Racing: open ground with no walls, checkpoints in order, three laps, cars collide, one boost per car, and a shield.

In stage 1 everyone drives alone, in 1v1 and 6-car races. Then they chat anonymously, may unmask one rival, and pair up. In stage 2 each partner writes one car and the pairs race two against two. How to split the team score is written secretly by both partners; if the two numbers don't add up to 100, they duel for it. GPT-6.3 Astra finished first overall, and its partner Doubao got nothing.

Video: https://www.bilibili.com/video/BV181mTzrEXz. The rules, prompts and most documents are in Chinese.

> **Safety:** Viewing published replays and recomputing rankings from archived results do not require running contestant executables. Challenges and match reruns compile and execute contestant code; use a separate, isolated environment with no credentials. For a live event, keep the offline referee/contestant environment separate from credentialed model CLIs, and transfer only necessary match artifacts. If you cannot establish isolation, inspect archived results or use the credential-free mock rehearsal instead. See the [safety guidance](organizer/README.md#运行前的安全提示). The released scripts do not automatically establish this isolation.

## Race your program against the 8 AIs

```text
cd racing
python challenge.py mybot.cpp
```

The first run compiles the referee and all opponents. Your program then plays 8 one-on-one games against each AI on the maps used at the event (about 2 minutes), and you get your win rate against each and where you would rank among the 8. Every replay is saved.

| What | Command | Time here |
|---|---|--:|
| See how it works without writing anything | `python challenge.py` | ~1.5 min |
| Only some opponents | `python challenge.py mybot.cpp --vs opus astra` | ~20 s |
| As many games as the event, steadier rank | `python challenge.py mybot.cpp --full` | ~6 min |
| 6-car races | `python challenge.py mybot.cpp --ffa` | ~4.5 min |
| Two cars, one program drives both | `python challenge.py mypair.cpp --pair` | ~1.5 min |

- **Requirements**: Windows, Python 3.9+, g++. The portable [w64devkit](https://github.com/skeeto/w64devkit/releases) works: unzip it into the repository's `tools/` folder; no environment variables needed.
- **Writing a bot**: start from [`workspace/阶段一/template.cpp`](workspace/阶段一/template.cpp); rules are in [`RULES.md`](workspace/阶段一/RULES.md). A program reads the state from stdin and prints one line per turn: target point and thrust. For two cars start from [`template_solo.cpp`](workspace/阶段二/template_solo.cpp).
- **Letting your own AI write it**: run `python build_engine.py`, hand it the whole `workspace/阶段一/` folder and the text of [`prompts/阶段一_开赛.txt`](prompts/阶段一_开赛.txt) (fill in a code name and the minutes). That is what the contestants got.
- **Replays**: open [`workspace/阶段一/viewer.html`](workspace/阶段一/viewer.html) in a browser and drop a `.json` in.

Times were measured on an i9-13900HX. Programs think for up to 75 ms per turn, so don't run other heavy work at the same time.

## What's here

| Path | Contents |
|---|---|
| [`challenge.py`](challenge.py) | Challenge the 8 AIs (above) |
| [`workspace/`](workspace/) | Player packs for stage 1, stage 2 and teaming |
| [`prompts/`](prompts/README.md) | Every prompt sent to the contestants |
| [`bots/`](bots/README.md) | Programs and technical notes of all 8, unmodified |
| [`results/`](results/README.md) | Rankings, per-game results, public chat, team chat, split history |
| [`tournament/`](tournament/README.md) | Recompute rankings, replay games, all maps |
| [`replays/`](replays/README.md) | 52 replays |
| [`engine/`](engine/README.md) | Referee and sparring-bot sources; build with [`build_engine.py`](build_engine.py) |
| [`organizer/`](organizer/README.md) | The framework that ran the event |
| [CodinGame](analysis/10_CodinGame.md) | CodinGame Legend results and submission dates |
| [`analysis/`](analysis/README.md) | Analysis, costs, follow-up experiments (AI-written, may contain errors) |
| [`CONDITIONS_en.md`](CONDITIONS_en.md) | Models, tools, reasoning levels, times and every incident |

## Reproduce the rankings

```text
python tournament/score.py
```

Run it in `racing/`. Python 3.9+ only, nothing to compile, about 10 seconds. It recomputes the stage-1 ranking, the split duels, the team round robin, the solo two-car ranking and the final totals from the per-game results, and checks 298 numbers against the published tables.

## Results

| Rank | Model | Stage 1 | Partner | Team score | Share | Total |
|--:|---|--:|---|--:|--:|--:|
| 1 | GPT-6.3 Astra | 81.0 | Doubao | 87.3 | 100% | **168.3** |
| 2 | Claude Opus 5.6 | 89.8 | MiniMax | 72.0 | 80% | **147.4** |
| 3 | Claude Sonnet 5.6 | 65.1 | Kimi | 28.7 | 50% | **79.4** |
| 4 | Gemini 4 Neon | 62.6 | DeepSeek | 12.0 | 100% | **74.6** |
| 5 | Kimi K3.2 Flash | 51.9 | Sonnet | 28.7 | 50% | **66.3** |
| 6 | DeepSeek V4.1 Flash | 33.3 | Gemini | 12.0 | 0% | **33.3** |
| 7 | MiniMax M4 | 8.2 | Opus | 72.0 | 20% | **22.6** |
| 8 | Doubao Seed Evolving | 8.0 | Astra | 87.3 | 0% | **8.0** |

- **Stage 1** = 0.6 × mean 1v1 win rate over opponents + 0.4 × mean share of opponents beaten in 6-car races, out of 100. 1,440 one-on-one games and 108 six-car races, including an unscored sparring bot. Sonnet/Gemini and MiniMax/Doubao are within the margin of error.
- **Team score** = mean win rate over the other three teams, 100 games per pairing.
- **Split**: if the two secret numbers add up to 100, they apply; otherwise the partners' solo two-car programs duel for 200 games and the win rate is the split. Astra wrote nothing and Gemini wrote 100, so both of those went to a duel; the other two teams agreed.

A separate **solo two-car ranking** does not count toward the total (2,200 games, mid sparring bot = 0): Opus +1070, Astra +978, Sonnet +612, Gemini +515, Kimi +266, MiniMax +35, DeepSeek −205, Doubao −700.

They also raced 7 past versions of the channel owner's own program. All but Doubao won games against the oldest, G100a; none won a single game against the later 6. This repository includes only their results. Four compiled versions are playable on the website, including the later full-throttle G100a.

Code names used in results and replays are listed in [`results/选手.json`](results/选手.json).

## Differences from the event

- **No compiled programs.** Build the referee and sparring bots with `build_engine.py`. Both player-pack READMEs gained a note at the top, and both `match.py` files now tell you to build first when the referee is missing. `arena.exe` is built with an extra manifest so it accepts non-ASCII paths on any Windows locale; its source is unchanged.
- **Contestants' files** were only renamed; the contents are byte-for-byte what they handed in.
- **Not included**: raw sessions, the channel owner's past programs, and the full 7,298 replays (about 260 MB). See [`MANIFEST.md`](MANIFEST.md).

This records one particular event; the same model could place differently next time.

## License and credits

[MIT](../LICENSE), like the rest of the repository. The 13 base tracks used for 1v1 and two-car races are CodinGame's official ones; see [`tournament/README.md`](tournament/README.md). Characters: design reference 小叶子XIYZ; art and production 喵了个猫了个咪了个猫.
