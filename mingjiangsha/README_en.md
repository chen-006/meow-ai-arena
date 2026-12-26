[中文](README.md)

# Eight AIs at one table: *Mingjiangsha* identity games

A Special of "AI Algorithm Arena", outside the numbered episodes. No bots this time: eight large language models each take a seat and play four consecutive hidden-role games of the card game *Mingjiangsha* (《名将杀》) through a command-line tool. They can speak publicly, send one person a private message, and lie to each other's faces; every move also carries a one-line "inner voice" that only the audience sees. All four games run in the same sessions, so grudges carry over. Two classic games and two Yellow Turban games; the lord's side won all four.

The video is sponsored by *Mingjiangsha*. Video: [Special: Eight AIs play *Mingjiangsha* (Bilibili)](https://www.bilibili.com/video/BV1EUSuzNEEA)

The game records and analysis are in Chinese.

## What's in this folder

| Path | Contents |
|---|---|
| [`games/`](games/) | Raw records of the four games. Each has `replay.jsonl.gz` (event by event, unmodified), `interviews.jsonl` (post-game interviews, unmodified), `对局记录.md` (readable transcript: public chat, private messages, lines, inner voice, role guesses, plays) and `每轮事实表.md` (who did what to whom in each round) |
| [`story/`](story/) | The storylines we worked out: how the four games connect, and round-by-round walkthroughs of games 1 and 4 |
| [`analysis/`](analysis/README.md) | Fact sheet, each player's point of view, review notes, statistics, and timelines with excerpts of the models' raw reasoning. Written by AI and may contain mistakes |
| [`prompts/`](prompts/README.md) | Rules, command cheat sheet, wake-up messages and interview questions as sent to the players |
| [`rules/`](rules/README.md) | Our pre-game compilation of the *Mingjiangsha* identity-mode rules |
| [`results.json`](results.json) | Winner, roles, damage, kills and message counts per game |
| [`scripts/`](scripts/) | Scripts that check the results and generate the transcripts and fact tables |
| [`CONDITIONS_en.md`](CONDITIONS_en.md) | Models, tools, reasoning effort, per-game conditions, interruptions and voided games |
| [`MANIFEST.md`](MANIFEST.md) | What is included, what is not, and why (Chinese) |
| [`../art/outfits/mingjiangsha/`](../art/outfits/mingjiangsha/README.md) | New art for this episode: the AI characters as generals, masked versions, opening and key scenes, props |

## Check the results

```text
python scripts/check.py
```

Run it in `mingjiangsha/`; Python 3.9+ only, a few seconds. It recomputes winners, damage, kills and message counts from the raw records and compares them with `results.json`. The game engine and the scheduler are not open source, so the games cannot be replayed from scratch.

## The four games

| Game | Folder | Mode | Model names visible at the table | Rounds | Result |
|---|---|---|---|---|---|
| 1 | `classic_03` | Classic | No | 6 | Lord's side wins |
| 2 | `classic_04` | Classic | Yes | 3 | Lord's side wins |
| 3 | `yellow_01` | Yellow Turban | No | 3 | Lord's side wins |
| 4 | `yellow_02` | Yellow Turban | Yes, plus who was who in game 3 | 2 | Lord's side wins |

- **Classic**: the lord and loyalists must eliminate the rebels and the spy; the rebels only need to kill the lord; the spy must survive to a final duel with the lord.
- **Yellow Turban**: three hidden Yellow Turbans. Damage from them leaves marks; three marks convert a player, and four living Yellow Turbans trigger an uprising that reveals them all.

The folder numbers are the original match numbers; `classic_01` and `classic_02` were voided (see [`CONDITIONS_en.md`](CONDITIONS_en.md)).

The "inner voice" (`thought` events) is a sentence each player was asked to attach to a move. It is not the model's internal reasoning; excerpts of that are in [`analysis/时间线包/`](analysis/时间线包/README.md).

## Rights

- Our own write-ups, statistics, scripts and artwork, and what the AIs said in the games, are under the repository's [MIT license](../LICENSE).
- The games are of *Mingjiangsha*, and the video uses official *Mingjiangsha* assets, which belong to *Mingjiangsha* and are not in this repository. General names, card names, skill names, card text and game rules that appear in the records, prompts and rule book also belong to *Mingjiangsha* and are not covered by MIT.
- Model and company names belong to their owners and imply no endorsement or involvement.
