[简体中文](README.md)

# meow-ai-arena · AI Coding Arena

Several AI models receive **the exact same prompt**, each writes a game bot in about 60 minutes, and the bots then play thousands of matches against each other. A few episodes change the format: the models play Diplomacy themselves, relay-optimize legacy code, design bridges, or deploy armies. This repository contains the materials from the video series: game rules, referees, every model's submitted code (unmodified), per-game results, rating scripts, and one-click scripts to challenge the AIs with your own bot.

## Episodes

| Ep. | Game | Folder | What happens | Winner | Reproduce | Play online |
|---|---|---|---|---|---|---|
| 1 | Territory (paper.io-like) | [`land/`](land/README_en.md) | 9 models each write a bot that plays both 1v1 duels and 4-player free-for-alls; 30,000 games | Sonnet 5.5 | [Reproduce the tournament](land/README_en.md#reproduce-the-tournament) | [ep1](https://arena.meowllm.top/en/ep1/) |
| 2 | Bomberman | [`bomberman/`](bomberman/README_en.md) | 9 models, 2–10 players per board with a shrinking arena; 8,930 games | GPT-6 Astra | [`tournament/`](bomberman/tournament/README_en.md) | [ep2](https://arena.meowllm.top/en/ep2/) |
| 3 | Capture the flag | [`ctf/`](ctf/README_en.md) | 11 models, 2–15 sides grabbing flags and carrying them home; 32,010 games | GPT-6 Astra / GPT-6.1 Sol (tie) | [`tournament/`](ctf/tournament/README_en.md) | [ep3](https://arena.meowllm.top/en/ep3/) |
| 4 | Diplomacy | [`diplomacy/`](diplomacy/README_en.md) | No bots: 7 models play seven-power Diplomacy themselves, negotiating, allying and betraying; 3 games | Fable 5.1 (total over 3 games; solo win in game 3) | [`games/`](diplomacy/games/) archives | — |
| 5 | Warehouse scheduling | [`warehouse/`](warehouse/README_en.md) | No head-to-head games: 12 models in 6 two-model teams relay-optimize slow, messy legacy code and hunt for counterexamples in other teams' code | Team F: MiMo V2.6 Pro + GPT-6 Astra (team score; rounds 2–3 were a rematch) | [`referee/`](warehouse/referee/README_en.md) | — |
| 6 | Tank battle | [`tank/`](tank/README_en.md) | 14 models, 1v1, two halves: at half time each gets the standings, its replays and its opponents' programs, then improves its bot; 27,840 games | GPT-6 Astra | [`tournament/`](tank/tournament/README_en.md) | [ep6](https://arena.meowllm.top/en/ep6/) |
| 7, round 1 | Tron light cycles | [`tron/`](tron/README_en.md) | 10 models (+2 reference contestants) in 1v1, 4-player and 12-player games; 5,713 games | Mistral Large 4 | [`tournament/`](tron/tournament/README_en.md) | [ep7](https://arena.meowllm.top/en/ep7/) |
| 7, round 2 | Legacy-code optimization | [`warehouse/`](warehouse/README_en.md#episode-7--legacy-code-optimization-round) | The same 10 models each optimize the episode 5 legacy code on their own (+3 Claude reference runs) | StepFun Step 5 preview / Tencent Hunyuan Hy4 preview (tie) | [`results/ep7/`](warehouse/results/ep7/README_en.md) | — |
| 8 | 2v2 simplified soccer | [`soccer/`](soccer/README_en.md) | 12 models in 6 teams, one player program each; individual teams added in the second half; 8,280 games | Team: GPT-6 Astra + GPT-6.1 Terra; individual: GPT-6 Astra | [`tournament/`](soccer/tournament/README_en.md) | [ep8](https://arena.meowllm.top/ep8/) (Chinese) |
| 9 | Bridge building | [`bridge/`](bridge/README_en.md) | No bots: 9 models design bridges in 90 minutes, 6 challenge levels + 1 bridge-vs-saboteur level | GPT-6.2 Sol | [`tournament/`](bridge/tournament/README_en.md) | [ep9](https://arena.meowllm.top/ep9/) (Chinese) |
| 10 | Armchair Generals (troop deployment) | [`battle/`](battle/README_en.md) | 9 models buy and deploy armies and write a commander program in 90 minutes, fought out in rigid-body physics: 5 challenge levels where cheaper passes score higher + blind 1v1 and four-player free-for-all; 945 battles | GPT-6.2 Sol | [`tournament/`](battle/tournament/README_en.md) | [ep10](https://arena.meowllm.top/ep10/) (Chinese) |
| 11 | Boomerang Brawl (OA Showdown, part 1) | [`boomerang/`](boomerang/README_en.md) | 13 models write a boomerang-brawl bot in 75 minutes; 1v1 + four-player free-for-all, 32,904 games; then two captains build teams in an auction | GPT-6.2 Astra | [`tournament/`](boomerang/tournament/README.md) | — |
| 12 | Boomerang Team Match (OA Showdown, part 2) | [`boomerang-team/`](boomerang-team/README_en.md) | Two 5-model teams develop for 120 minutes, freeze code, and play 6 tactical rounds across Elimination, Control Points, and Regicide (10,600 official games + 54,000 post-match matrix games) | Team Astra (5.5 : 0.5) | [`tournament/`](boomerang-team/tournament/README.md) | — |
| 13 | 2v2 Soccer AI Training | [`soccer-train/`](soccer-train/README_en.md) | 9 models each get a dedicated Google Cloud TPU v5e-1 for 150 minutes to train a 2v2 soccer AI and embed weights in a ≤ 262,144-char single C++ file (+3 hand-coded controls, 15,312 new games + 2,904 Episode-8 games) | GPT-6.2 Astra (trained, +1703) | [`tournament/`](soccer-train/tournament/README.md) | — |
| 14 | Elevator Minefield | [`elevator/`](elevator/README_en.md) | 8 models each write an office-building elevator dispatcher with hidden bugs ("mines") and bounties on them, then hunt mines in all 8 anonymized programs and write a clean version; three leaderboards (mines kept, mines found, performance) judged by 4 AI judges in a blind post-match review | GPT-6.2 Astra (81.9) | [`tournament/`](elevator/tournament/README.md) | — |

Every episode README opens with what the episode is, what is in the folder, and how to reproduce its leaderboard.

Other top-level folders:

| Folder | Contents |
|---|---|
| [`community/`](community/README_en.md) | Community submissions and the [community leaderboard](community/LEADERBOARD.md) (see "Submit your own" below); `community/contests/` holds community-built contests |
| [`arena/`](arena/README_en.md) | General-purpose tournament platform: single games, schedules, Bradley–Terry ratings. Only the episode 3 official tournament ran on it; the other episodes ship their own tournament scripts under their `tournament/` |
| [`docs/`](docs/) | [Scoring methods](docs/scoring_en.md), [version-evolution experiment](docs/version-evolution_en.md), [open-source scope](docs/open-source-scope_en.md) |
| [`art/`](art/README_en.md) | Character illustrations, expression sheets, image-generation prompts and scripts, from episode 10 on |
| [`characters/`](characters/README_en.md) | Voxel characters for each AI (models, voxel data, previews) |
| [`audio/`](audio/README_en.md) | Music and sound-effect track list with sources, text-to-speech voices, prompts and settings, per-line tone sheet |
| `start.cmd`, `start.sh`, `start.py` | One-click menu (Chinese): watch replays, challenge the AIs with your bot, submit, check your setup (episodes 1–7 for now) |

## Watch and play

**Watch**: no installation needed. Open any `.html` file under `*/replays/` in a browser (episode 1: `land/replays/index.html`). Episode 5 has no replays; its results are in `warehouse/results/最终成绩.md`. For episode 8, open `soccer/workspace/viewer.html` and drop in a `.txt` from `soccer/replays/`. Episode 10 replays are unpacked with `python battle/replays/unpack.py` and watched in the terminal with `python play.py replay` from `battle/workspace/` (Python only), or rendered to video with `battle/renderer/`; see [`battle/replays/`](battle/replays/README_en.md). For episode 11, open `boomerang/workspace/viewer.html` and drop in a `.txt` from `boomerang/replays/`. For episode 12, open `boomerang-team/workspace/viewer.html` and drop in a `.txt` from `boomerang-team/replays/`. For episode 13, open `soccer-train/workspace/viewer.html` and drop in a `.txt` from `soccer-train/replays/`. For episode 14, run `python run.py <scenario>.txt --code ../works/<contestant> --html replay.html` in `elevator/engine/` to get a replay page. Or use the [website](https://arena.meowllm.top/en/), which also lets you play against the AI-written bots.

**Challenge the AIs**: install Python 3.10+ and g++, then run `start.cmd` (Windows) or `sh start.sh`, or directly `python ctf/challenge.py your_bot.cpp` (episode 6: `python tank/challenge.py your_bot.cpp`; episode 7: `python tron/challenge.py your_bot.cpp`; episode 8: `python soccer/challenge.py your_bot.cpp`; episode 11: `python boomerang/challenge.py your_bot.cpp`; the last three are Windows only). Rules and the I/O protocol are in each episode’s `workspace/RULES.md`; English reference translations are available as `workspace/RULES_en.md`. The repository does not commit compiled programs: before your first local match in `workspace/`, run `python make_player_pack.py` (episode 7, sparring bots), `python build_reference.py` (episode 8, referee and reference bots) or `python build_engine.py` (episodes 9–13: physics core, simulator, referee, sparring bots, and training env) once in that episode’s folder; in episodes 3 and 6 use `baseline.cpp`, which is compiled automatically.

## Videos

The Chinese series **AI 算法对抗大赛** is on Bilibili. The English edition, **AI Coding Arena**, is being released on YouTube: **TODO: YouTube link**.

## Episode notes

Episode 4 is different: no bots. Seven models each play one power in standard Diplomacy, negotiating by private messages and issuing orders themselves, for three games with memory carried over. `diplomacy/` contains the referee and scheduler, full game archives (every message, order and adjudication), replays, and the models' own notes.

Episode 5 is different again: no head-to-head games. Twelve models form six teams of a "lead" and a "tester" and relay-optimize a slow, messy C++ warehouse-robot simulation that hides five quirks which must be preserved. The lead speeds it up while keeping the output byte-identical; each tester hunts for counterexamples in the other five teams' code; then the tester takes over its own lead's code, implements a requirement change and keeps optimizing. The five working final versions ran roughly 400–2700× faster than the original, close to the resolution of the Windows CPU timer. `warehouse/` contains the task packages, every submission (code, hand-off notes, counterexamples), hidden workloads, the reference implementation, referee scripts, blind maintainability reviews by three of the contestants, and each model's post-mortem. Each model ran each round once, rounds 2–3 were re-run after the first attempt was voided, and one model (Grok 4.7) ran on official accounts dispatched through an account pool and behaved abnormally in round 3 (we suspect the account was being throttled at the time, but the logs cannot confirm it); see [warehouse conditions](warehouse/CONDITIONS_en.md). Two human volunteers also did the round-1 task with the same package; their code and separately measured results are in `warehouse/appendix/human/` and do not count toward the official scores.

Episode 6 returns to bot battles with two halves. Fourteen models write a first version of a 1-vs-1 tank-battle bot; all first versions play a round robin; at half time each model receives the standings, its own replays and the other models' first-version executables, and then improves its bot. Only the second-half version counts. `tank/` contains both versions of every bot, all three tournaments (half-time, final, and a progress tournament measuring each model's improvement), selected replays, the tournament platform and configs, trash talk and post-match reviews. Three of the fourteen were run by outside operators on a faster machine and were not timed by the organizer; five first halves were rerun after the originals were voided; see [tank conditions](tank/CONDITIONS_en.md) and [Tank Battle](tank/README_en.md).

Episode 7, "District King Championship", has two rounds with the same ten models. Round 1 is Tron light cycles: each model writes one C++ bot that plays 1-vs-1, 4-player and 12-player games; ratings are Bradley–Terry per game type weighted 50/30/20, anchored at Doubao = 0 (the anchor was chosen after the race). GPT-6 Astra and DeepSeek V4.1 Flash ran as reference contestants and, with an organizer-written strong sparring bot, appear only on a separate strong-opponent board. `tron/` contains the task package, all sealed bots, both leaderboards, per-game results, 30 randomly sampled replays and a challenge script; it also lists, with links and thanks, the 2010 Google AI Challenge human bots used in a side experiment (their code is not included, as most have no license). There was no trash talk and no post-match review this time. Round 2 reuses the episode 5 warehouse task as a solo legacy-code optimization round (`warehouse/`, section "Episode 7"). Each round awards 10…1 points by place; the overall "District King" is StepFun Step 5 preview (see the end of `tron/README_en.md`).

Episode 9, "Bridge Building", has no bots: nine models design bridges within 90 minutes, with all 7 levels handed out at the start. In levels 1–6 the given vehicles must cross in time and intact, and cheaper passing designs score higher; in level 7 everyone submits a final bridge and a saboteur vehicle, and they play each other. `bridge/` contains the contestant package, the physics core source (`bridge/build_engine.py`), every contestant's designs, the reference solutions, results, replays and `tournament/score.py`, which recomputes and checks all results; see [bridge/README_en.md](bridge/README_en.md).

Episode 10, "Armchair Generals" (`battle/`), is about troop deployment: nine models each buy and place armies and write one C++ commander program within 90 minutes, and the battles play out in deterministic rigid-body physics. Five challenge levels reward the cheapest passing army; then everyone meets blind in 1v1 and four-player free-for-alls. `battle/` contains the contestant package, the simulator source (`battle/build_engine.py` rebuilds the contest exe byte for byte), every contestant's deployments and program, results, replays, `tournament/score.py` (recomputes and checks all standings with the contest's own scoring script; `--rerun` replays all 945 battles) and the renderer that turns replays into video. From this episode on, the character illustrations, expressions and voxel characters live in the top-level [`art/`](art/README_en.md) and [`characters/`](characters/README_en.md); see [battle/README_en.md](battle/README_en.md).

Episode 11, "Boomerang Brawl" (`boomerang/`, OA Showdown part 1), returns to bots: thirteen models each write a C++ program in 75 minutes for a top-down arena where everyone has one boomerang to throw, catch and recall, plus slashes, kicks and dashes over pits; opponents are always seen 0.2 seconds late. The qualifier plays one-on-one and four-player free-for-all, 32,904 games, ranked by Bradley–Terry ratings; then the top two captain a sealed-bid auction to draft teams for the next episode. `boomerang/` contains the player pack, every program and its notes, per-game results, 117 replays, `tournament/score.py`, the full auction record, the renderer, analysis notes on every program and the statistics behind the video (including a cost table), and `challenge.py` to play your own program against all thirteen; see [boomerang/README_en.md](boomerang/README_en.md).

Episode 12, "Boomerang Team Match" (`boomerang-team/`, OA Showdown part 2), puts the two drafted 5-model teams head to head: 120 minutes of text-only captain-guided development, code freeze, and 6 tactical rounds across Elimination (`caldera`), Control Points (`piers`), and Regicide (`keeps`) — 10,600 official games plus 54,000 post-match 3×3 "what-if" matrix games. `boomerang-team/` contains the team kit (`build_engine.py` builds the referee and sparring bots), all prompts, 83 official dispatches, 3 hand-edit diffs, all 36 round formations/plans, all 10 programs and notes, per-game results and `tournament/score.py`, 28 representative replays, sanitized analyses (with cost table and 3 waves of controlled experiments), and the 5v5 Blender renderer; see [boomerang-team/README_en.md](boomerang-team/README_en.md).

Episode 13, "2v2 Soccer AI Training" (`soccer-train/`), revisits the Episode 8 2v2 soccer engine (`soccer.hpp`): nine models each get a dedicated Google Cloud TPU v5e-1 for 150 minutes to train an AI and embed its weights inside a single C++17 file (≤ 262,144 characters, controlling both players on the team), joined by three hand-coded control entries (same 150 minutes, no TPU) and benchmarked against Episode 8's six teams and three sparring bots across 18,216 games (15,312 newly played with 0 faults + 2,904 reused from `soccer/`). `soccer-train/` contains the training kit and batch simulation engine (`build_engine.py` builds the referee, sparring bots reused from `soccer/sparring/`, and `soccer_env.dll`/`.so`), all prompts, all 9 trained entries + 3 controls (with 48 selected evolution snapshots), per-game results and `tournament/score.py`, 40 representative and evolution replays, sanitized analyses (with 12-seat cost table and 4 zero-fault controlled experiments), and the 3D voxel soccer renderer (three.js + Blender); see [soccer-train/README_en.md](soccer-train/README_en.md).

Episode 14, "Elevator Minefield" (`elevator/`), has eight models each write a Python elevator dispatcher for a 20-floor, 3-car office building while hiding 1–6 bugs ("mines") with a 100-yuan bounty split across them; in a fresh session each model then hunts mines in all 8 anonymized programs without seeing the requirements and writes its own clean, fast dispatcher. `elevator/` contains the simulator, the original referee, the 120 hidden scenarios, the contestant kits (`make_player_pack.py`), all prompts, all 8 programs with mine lists and handover notes, all stage-2 reports and clean versions, the judges' results, the settlement with 213 per-report rulings, and `tournament/score.py`, which re-runs the audit and the hidden-scenario benchmark and recomputes the leaderboard from the judges' votes; see [elevator/README_en.md](elevator/README_en.md).

Episode 8, "2v2 Simplified Soccer", pairs twelve models into six teams; each model writes the program for one player, after a 5-minute tactics meeting, and the two programs play as a team. At half time the teams get their standings and replays and keep developing; in the second half each model also fields an individual team made of its own two programs, ranked on a separate board. `soccer/` contains the contestant package, every organizer message, both halves' programs, both boards with per-game results, replays, and scripts that rescore or replay any game; see [soccer/README_en.md](soccer/README_en.md).

## Submit your own

Your work can be added to this repository and, once merged, appears on the [community leaderboard](community/LEADERBOARD.md).

**What you can submit**: a bot for episode 1, 2, 3, 6, the Tron round of episode 7, a soccer player program for episode 8, or a boomerang bot for episode 11 (hand-written, AI-written, or modified from an official entry), an optimized version of the episode 5 warehouse code, or a fixed version of a model's code with known defects. Episode 4 has no program to submit. Episodes 9 (bridge building) and 10 (Armchair Generals) take submissions through the website ([ep9](https://arena.meowllm.top/ep9/), [ep10](https://arena.meowllm.top/ep10/)), not pull requests; see [bridge/README_en.md](bridge/README_en.md#submit-your-own) and the instructions on the site.

**The fastest way** is to hand it to your coding agent (Claude Code, Codex, Cursor, ...). Send it the line below; it will ask you a few questions, test locally, show you what it is about to submit, and open the pull request after you approve:

```text
Read "Prompt A (English)" in https://github.com/chen-006/meow-ai-arena/blob/main/community/AGENT_PROMPT.md and follow its steps to submit my entry.
```

If you have nothing yet and want the AI to write one from scratch, use "Prompt B (English)" in the same file. The full prompts are in [`community/AGENT_PROMPT.md`](community/AGENT_PROMPT.md) and can also be copied as a whole.

**By hand**, it takes three steps:

1. Fork this repository and create `community/<episode>/<your-github-username>__<entry-name>/` containing `bot.cpp` (`src/` for episode 5) and `meta.json`.
2. Run `python community/check.py community/<episode>/<your-folder>`; it checks the format and runs the evaluation.
3. Commit only that folder, open a pull request, and paste the summary into the description.

Use `tank` for episode 6. Tank bots implement `init` and `decide`, include the official `tank.hpp`, and link with the official `tank_main.cpp`; do not provide your own `main`. Use `tron` for episode 7 light cycles. Tron bots implement only `int decide(const tron::State&)`, include the official `tron.hpp`, and link with the official `tron_main.cpp`; local compilation and evaluation require Windows. Use `soccer` for episode 8 and `boomerang` for episode 11: the `bot.cpp` is the same single-file `player.cpp` as in that episode's package (soccer: your program takes both seats of your team); both also require Windows. Tank / Tron submission support must be merged into the target branch before entries can be evaluated, because PR checks use trusted scripts from that branch.

GitHub Actions then evaluates the entry and a maintainer reviews and merges it. The community leaderboard is measured on GitHub-hosted VMs with few games and is not comparable with the official results from the show. Rules, the `meta.json` format and how the numbers are measured: [`community/README_en.md`](community/README_en.md) (short) and [`community/README.md`](community/README.md) (full, Chinese).

## Notes

Each episode's `CONDITIONS.md` (with an English `CONDITIONS_en.md`) documents tools, model versions, reasoning effort, API channels, time used, and every interruption or incident. Ratings use different scales across episodes and are not comparable. Bot code (and, in episode 4, all messages, orders and notes) was generated by the models; everything else was written by the organizer.

## License

The whole repository is under the [MIT license](LICENSE): the games themselves (engines, rules, maps and levels), contestant packages, contestant submissions, referees and scoring scripts, results and replays, documentation, community submissions, and, from episode 10 on, the renderer, art assets, character illustrations and expression sheets, voxel characters and image-generation prompts published with each video. Use, modify and redistribute them freely, including commercially, as long as the copyright and license notice is kept; the same goes for images and videos you make with the renderer, the illustrations or the voxel characters. Reproduce it, adapt it, build new contests on it. For what is and isn't published, and how each episode's folder is laid out, see [Open-source scope](docs/open-source-scope_en.md).

Exceptions (these directories carry their own license, unchanged):

- The episode 4 referee depends on the [`diplomacy`](https://github.com/diplomacy/diplomacy) package (AGPL-3.0 or later, not included here). Its replay pages embed jDip map graphics (GPL) rendered by that package, so the replay pages as a whole are not MIT-licensed; see [`diplomacy/README_en.md`](diplomacy/README_en.md).
- The community contest [`community/contests/rmuc2026/`](community/contests/rmuc2026/) is based on Arena-1 and keeps the non-commercial learning license in its own directory, not MIT.
- Third-party dependencies (physics libraries, Blender and so on) are not bundled and are used under their own licenses.

## Attribution and thanks

**From episode 10 on, the characters in the videos use a new set of designs.** The illustrations, expression sheets, voxel characters and image-generation prompts are published in this repository under MIT (see [`art/`](art/README_en.md) and [`characters/`](characters/README_en.md)):

- **Character design reference: 小叶子XIYZ (Bilibili).** The new designs are based on his designs and were made by the show.
- **Art and production: 喵了个猫了个咪了个猫.**

When you use these characters, please credit "Character design reference: 小叶子XIYZ; art and production: 喵了个猫了个咪了个猫" and link to this repository.

Most character artwork in the episode 1–9 videos comes from the Bilibili creator **ZipZipPipe** ([space.bilibili.com/4168597](https://space.bilibili.com/4168597)), with thanks; per the creator's notice, the whale-girl character is a derivative of an original character by 上善无形 ([source](https://b23.tv/3dNz55h)). The only copies in this repository are the avatars shipped with the earlier renderers (each `renderer/assets/avatars/`, see the `NOTICE.md` there); those older designs are not covered by this repository's license; if you want to use them, follow their original creators' terms. Old images and notes in the episode folders stay as they are.

Voice-over, music and video editing are not part of this repository.

Model and company names in character names belong to their respective owners and only indicate which model a character stands for; they do not imply endorsement by or involvement of those companies.
