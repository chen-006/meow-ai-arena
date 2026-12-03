"""Restore one verified match on demand from its action tape."""
from hashlib import sha256
import json
from pathlib import Path
from tempfile import TemporaryDirectory

from referee.classic_simulator.arena_clean import make_arena_game
from referee.classic_simulator.spectator import export_native_html
from referee.classic_simulator.standalone import play_action_tape
from tournament.run_classic_tournament import _load_openings, _stage_manifest


def export_match(results: Path, opening_id: str, name: str | None) -> Path:
    results = results.resolve()
    scores = json.loads((results / "scores.json").read_bytes())
    stage = scores["stage"]
    if stage not in {"mid", "final"}:
        raise ValueError("只支持正式中场或终场归档。")
    rows = [row for row in scores["rows"] if name is None or row["bot_name"] == name]
    if len(rows) != 1:
        raise ValueError("请用 --name 指定归档中的一名选手。")
    row = rows[0]
    games = [g for g in row["games"] if g["opening_id"] == opening_id and g["start_floor"] == 1]
    if len(games) != 1 or not games[0].get("replay_verified"):
        raise ValueError(f"没有找到通过复验的完整开局 {opening_id}。")
    game = games[0]

    def archive_path(relative):
        path = (results / relative).resolve()
        if not path.is_relative_to(results / "replays"):
            raise ValueError("回放路径超出赛事归档。")
        return path

    tape = archive_path(game["actions"])
    target = archive_path(Path(game["actions"]).parent / "game.classic.spectator.html")
    expected = game.get("replay_sha256")
    with TemporaryDirectory(prefix="replay-export-", dir=tape.parent) as tmp:
        source = Path(tmp) / "game.classic.replay.json"
        if expected:
            pool = _load_openings(_stage_manifest(stage), midpoint=(stage == "mid"))
            opening = next((item for item in pool if item.opening_id == opening_id), None)
            digests = {entry["opening_id"]: entry["sha256"] for entry in scores["openings"]}
            if opening is None or opening.digest != digests.get(opening_id):
                raise ValueError("本机赛池与归档中的开局指纹不符。")
            sim = make_arena_game(opening.source, bot_name=row["bot_name"], start_floor=1,
                                  stage=stage, rules_version=game["rules_version"],
                                  yellow_to_black=game.get("yellow_to_black"))
            play_action_tape(sim, tape)
            sim.write_replay(source)
            if sha256(source.read_bytes()).hexdigest() != expected:
                raise ValueError("重建回放的 SHA-256 与封存时不同。请检查动作记录和裁判版本。")
        else:
            # Earlier releases kept the full verified replay.
            source = archive_path(game["replay"])
            if game.get("html") and archive_path(game["html"]).is_file():
                return archive_path(game["html"])
        html = Path(tmp) / target.name
        export_native_html(source, html)
        html.replace(target)
    return target
