"""Compile C++ entries and run the private, offline Classic Arena pool."""

from __future__ import annotations

import argparse
from collections import Counter
from concurrent.futures import ProcessPoolExecutor, as_completed
from dataclasses import dataclass, replace
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shutil
from tempfile import TemporaryDirectory, mkdtemp
from time import monotonic, monotonic_ns

from engine.config import FIRST_TURN_MS, TIMEOUT_LIMIT, TURN_MS
from referee.classic_simulator.encounter_roster import (
    BALANCED_STAGE_RULES_VERSIONS, CLASSIC_RULES_VERSIONS, FINAL_ROSTER_RULES_VERSIONS,
    FINAL_V5_RULES_VERSION, FINAL_V6_RULES_VERSION,
    LEGACY_CLASSIC_RULES_VERSION, STAGES, V7_LAYOUT_RULES_VERSIONS, V7_RULES_VERSION, V8_ROSTER_RULES_VERSIONS,
    V8_RULES_VERSION, rules_version_for_stage, supports_stage_rules_version,
)
from referee.classic_simulator.spectator import export_native_html
from referee.classic_simulator.standalone import ClassicBotProcess, verify_replay, write_action_tape
from referee.evaluator import COMPILE_TIMEOUT_S, SOURCE_SUFFIXES, CompileError, Submission
from referee.export_necro_html import spectator_path
from tournament.classic_isolation import isolated_bot, isolated_toolchain

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_POOL = ROOT / "referee" / "classic_arena" / "manifest.json"
HISTORICAL_POOL = DEFAULT_POOL.parent / "history" / "v1" / "manifest.json"
FRESH_POOL = DEFAULT_POOL.parent / "pools" / "fresh100" / "manifest.json"
MID_POOL = DEFAULT_POOL.parent / "pools" / "halftime" / "manifest.json"
FINAL250_POOL = DEFAULT_POOL.parent / "pools" / "final250" / "manifest.json"
HALFTIME25_POOL = DEFAULT_POOL.parent / "pools" / "halftime25" / "manifest.json"
FINAL250_V8_POOL = DEFAULT_POOL.parent / "pools" / "final250-v8" / "manifest.json"
HALFTIME25_V8_POOL = DEFAULT_POOL.parent / "pools" / "halftime25-v8" / "manifest.json"
GENERATED_V5_POOL = DEFAULT_POOL.parent / "pools" / "final-v5" / "manifest.json"
GENERATED_V5_SMALL_POOL = DEFAULT_POOL.parent / "pools" / "final-v5-20" / "manifest.json"
GENERATED_V6_POOL = DEFAULT_POOL.parent / "pools" / "final-v6" / "manifest.json"
GENERATED_V6_SMALL_POOL = DEFAULT_POOL.parent / "pools" / "final-v6-20" / "manifest.json"
GENERATED_V7_POOL = DEFAULT_POOL.parent / "pools" / "final-v7" / "manifest.json"
GENERATED_V7_SMALL_POOL = DEFAULT_POOL.parent / "pools" / "final-v7-20" / "manifest.json"
GENERATED_V8_POOL = DEFAULT_POOL.parent / "pools" / "final-v8" / "manifest.json"
GENERATED_V8_SMALL_POOL = DEFAULT_POOL.parent / "pools" / "final-v8-20" / "manifest.json"
DEFAULT_SUBMISSIONS = ROOT / "submissions" / "classic"
TOOLCHAIN_FALLBACK = ROOT.parent / "tools" / "w64devkit" / "bin" / "g++.exe"
POOL_SIZE = 20
FRESH_POOL_SIZE = 100
MID_POOL_SIZE = 5
FINAL250_POOL_SIZE = 250
HALFTIME25_POOL_SIZE = 25
IDENTIFIER = re.compile(r"[\w-][\w.-]{0,79}\Z")
SHA256 = re.compile(r"[0-9a-f]{64}\Z")
NATURAL_OUTCOMES = {"CLEARED": "STAIRS", "DIED": "DEATH", "SONG_END": "SONG_END", "TRAPDOOR": "TRAPDOOR"}
BOT_OUTCOMES = frozenset({"BOT_CRASH", "BOT_EOF", "BOT_IO_TIMEOUT"})
PRESENTATION = {
    "CLEARED": "正常通关", "DIED": "死亡", "SONG_END": "曲终", "TRAPDOOR": "活板门",
    "BOT_CRASH": "进程崩溃", "BOT_EOF": "提前结束输出", "BOT_IO_TIMEOUT": "累计超时淘汰",
}


@dataclass(frozen=True)
class Opening:
    opening_id: str
    digest: str
    source: dict
    stage: str = "classic"
    yellow_to_black: int | None = None


def _load_openings(manifest: Path, *, historical: bool = False, midpoint: bool = False) -> list[Opening]:
    from referee.classic_simulator.arena_clean import ENTRY_POLICY, LEGACY_ENTRY_POLICY, load_arena_opening

    manifest = manifest.resolve()
    document = json.loads(manifest.read_bytes())
    if not isinstance(document, dict) or document.get("schema_version") != "arena-clean-pool/v1":
        raise ValueError("expected arena-clean-pool/v1 manifest")
    entry_policy = LEGACY_ENTRY_POLICY if historical else ENTRY_POLICY
    if document.get("entry_policy") != entry_policy:
        raise ValueError(f"opening manifest must use entry policy {entry_policy}")
    if (document.get("pool") == "mid") != midpoint or (historical and midpoint):
        raise ValueError("a midpoint manifest is required for the midpoint pool")
    official_count = document.get("official_count", POOL_SIZE)
    allowed_counts = ((MID_POOL_SIZE, HALFTIME25_POOL_SIZE) if midpoint
                      else (POOL_SIZE, FRESH_POOL_SIZE, FINAL250_POOL_SIZE))
    if type(official_count) is not int or official_count not in allowed_counts:
        raise ValueError("official_count must be " + " or ".join(map(str, allowed_counts)))
    small_pools = (DEFAULT_POOL, GENERATED_V5_SMALL_POOL, GENERATED_V6_SMALL_POOL,
                   GENERATED_V7_SMALL_POOL, GENERATED_V8_SMALL_POOL)
    large_pools = (FRESH_POOL, GENERATED_V5_POOL, GENERATED_V6_POOL, GENERATED_V7_POOL, GENERATED_V8_POOL)
    if (historical or manifest in {pool.resolve() for pool in small_pools}) and official_count != POOL_SIZE:
        raise ValueError(f"the original pool must contain exactly {POOL_SIZE} openings")
    if manifest in {pool.resolve() for pool in large_pools} and official_count != FRESH_POOL_SIZE:
        raise ValueError(f"the fresh pool manifest must declare official_count {FRESH_POOL_SIZE}")
    registered_counts = {MID_POOL.resolve(): MID_POOL_SIZE, HALFTIME25_POOL.resolve(): HALFTIME25_POOL_SIZE,
                         HALFTIME25_V8_POOL.resolve(): HALFTIME25_POOL_SIZE,
                         FINAL250_POOL.resolve(): FINAL250_POOL_SIZE, FINAL250_V8_POOL.resolve(): FINAL250_POOL_SIZE}
    if manifest in registered_counts and official_count != registered_counts[manifest]:
        raise ValueError(f"the registered pool manifest must declare official_count {registered_counts[manifest]}")
    expanded = official_count in (HALFTIME25_POOL_SIZE, FINAL250_POOL_SIZE)
    if official_count == FINAL250_POOL_SIZE and document.get("pool") != "formal":
        raise ValueError("the 250-opening manifest must be a formal pool")
    if expanded and document.get("admission_rules_version") not in V7_LAYOUT_RULES_VERSIONS:
        raise ValueError("expanded pools require sealed V7 or V8 admission")
    if expanded:
        archive, preserved = (MID_POOL, MID_POOL_SIZE) if midpoint else (FRESH_POOL, FRESH_POOL_SIZE)
        if (type(document.get("preserved_count")) is not int or document["preserved_count"] != preserved
                or document.get("preserved_manifest_sha256") != sha256(archive.read_bytes()).hexdigest()):
            raise ValueError(f"expanded pool does not bind the sealed {archive.parent.name} manifest")
    records = document.get("openings")
    if not isinstance(records, list) or len(records) != official_count:
        raise ValueError(f"the official pool must contain exactly {official_count} openings")
    ids, digests, seeds = set(), set(), set()
    layouts = set()
    result = []
    root = manifest.parent
    for entry in records:
        if not isinstance(entry, dict):
            raise ValueError("manifest opening records must be JSON objects")
        opening_id, relative, wanted = (entry.get(key) for key in ("opening_id", "path", "sha256"))
        if not isinstance(opening_id, str) or not IDENTIFIER.fullmatch(opening_id) or opening_id.endswith("."):
            raise ValueError("invalid opening ID")
        if not isinstance(relative, str) or not relative or Path(relative).is_absolute():
            raise ValueError(f"{opening_id}: expected relative path")
        if not isinstance(wanted, str) or not SHA256.fullmatch(wanted):
            raise ValueError(f"{opening_id}: expected lowercase SHA-256")
        path = (root / relative).resolve(strict=True)
        if not path.is_relative_to(root) or sha256(path.read_bytes()).hexdigest() != wanted:
            raise ValueError(f"{opening_id}: opening path or SHA-256 differs from the manifest")
        opening = load_arena_opening(path, allow_legacy=historical)
        if sha256(path.read_bytes()).hexdigest() != wanted:
            raise ValueError(f"{opening_id}: opening changed while it was being loaded")
        opening_pool = "practice" if midpoint else "formal"
        if opening.get("opening_id") != opening_id or opening.get("pool") != opening_pool:
            raise ValueError(f"{opening_id}: opening ID or pool qualification differs")
        if opening["source"]["arena_clean"]["policy"] != entry_policy:
            raise ValueError(f"{opening_id}: opening entry policy differs from the manifest")
        seed = opening["source"]["provenance"]["seed"]
        if midpoint or expanded:
            checked_layouts = _opening_layouts(opening)
            if (type(entry.get("seed")) is not int or entry["seed"] != seed
                    or entry.get("layout_sha256") != checked_layouts):
                raise ValueError(f"{opening_id}: opening seed or layout differs from the manifest")
            if expanded:
                fingerprints = set(checked_layouts.values())
                if not layouts.isdisjoint(fingerprints) or len(fingerprints) != len(checked_layouts):
                    raise ValueError(f"{opening_id}: duplicate floor layout in the expanded pool")
                layouts.update(fingerprints)
        if type(seed) is not int or seed in seeds or opening_id.casefold() in ids or wanted in digests:
            raise ValueError(f"{opening_id}: duplicate or invalid opening identity")
        ids.add(opening_id.casefold())
        digests.add(wanted)
        seeds.add(seed)
        result.append(Opening(opening_id, wanted, opening))
    if expanded:
        _require_archive_prefix(result, archive, preserved)
    return result


def _require_archive_prefix(openings: list[Opening], archive: Path, count: int) -> list[str]:
    records = json.loads(archive.read_bytes())["openings"]
    expected = [(row["opening_id"], row["sha256"], row["seed"]) for row in records]
    actual = [(opening.opening_id, opening.digest, opening.source["source"]["provenance"]["seed"])
              for opening in openings[:count]]
    if actual != expected:
        raise ValueError(f"expanded pool differs from the sealed {archive.parent.name} openings")
    return [row["opening_id"] for row in records]


def _stage_manifest(stage: str) -> Path:
    return {"classic": DEFAULT_POOL, "mid": HALFTIME25_POOL, "final": FINAL250_POOL}[stage]


def _generated_final_pools(rules_version: str | None) -> tuple[Path, ...]:
    if rules_version in (*V8_ROSTER_RULES_VERSIONS, *BALANCED_STAGE_RULES_VERSIONS):
        return (GENERATED_V8_POOL, GENERATED_V8_SMALL_POOL, GENERATED_V7_POOL, GENERATED_V7_SMALL_POOL)
    return {
        FINAL_V5_RULES_VERSION: (GENERATED_V5_POOL, GENERATED_V5_SMALL_POOL),
        FINAL_V6_RULES_VERSION: (GENERATED_V6_POOL, GENERATED_V6_SMALL_POOL),
        V7_RULES_VERSION: (GENERATED_V7_POOL, GENERATED_V7_SMALL_POOL),
    }.get(rules_version, ())


def _final_roster_plan(manifest: Path, openings: list[Opening]) -> dict[str, int]:
    from referee.classic_simulator.arena_clean import ARENA_SCHEMA

    packages = [opening.source for opening in openings if opening.source.get("schema_version") == ARENA_SCHEMA]
    if not packages:
        return {}

    from referee.classic_arena.final_roster_plan import final_roster_manifest, plan_final_rosters

    document = json.loads(manifest.read_bytes())
    admission = document.get("final_admission_rules_version")
    if "final_admission_rules_version" in document and admission not in FINAL_ROSTER_RULES_VERSIONS:
        raise ValueError("unsupported final pool admission rules version")
    if (admission in V7_LAYOUT_RULES_VERSIONS
            and (document.get("final_roster_plan") is None or "final_roster_sha256" not in document)):
        raise ValueError("V7 and V8 final pool admission requires sealed roster hashes and conversion quotas")
    groups = document.get("final_roster_groups")
    if len(openings) == FINAL250_POOL_SIZE:
        if admission not in V7_LAYOUT_RULES_VERSIONS or admission != document.get("admission_rules_version"):
            raise ValueError("the 250-opening final pool requires matching sealed V7 or V8 admission")
        expected_groups = [_require_archive_prefix(openings, FRESH_POOL, FRESH_POOL_SIZE),
                           [opening.opening_id for opening in openings[FRESH_POOL_SIZE:]]]
        if groups != expected_groups:
            raise ValueError("the 250-opening final pool requires the sealed 100 and supplemental 150 roster groups")
    elif "final_roster_groups" in document:
        raise ValueError("final roster groups are reserved for the 250-opening pool")
    if "final_roster_sha256" in document:
        computed = final_roster_manifest(packages, groups=groups, rules_version=admission or V7_RULES_VERSION)
        if document["final_roster_sha256"] != computed["final_roster_sha256"]:
            raise ValueError("final manifest roster SHA-256 differs from the sealed openings")
        plan = computed["final_roster_plan"]
    else:
        plan = plan_final_rosters(packages)
    declared = document.get("final_roster_plan")
    if declared is not None and (not isinstance(declared, dict)
                                 or any(type(amount) is not int for amount in declared.values())
                                 or declared != plan):
        raise ValueError("final manifest conversion quotas differ from the sealed opening plan")
    return plan


def _opening_layouts(opening: dict) -> dict[str, str]:
    from referee.classic_simulator.arena_clean import _digest_json

    return {str(floor["depth"]): _digest_json({key: floor[key] for key in ("tiles", "spawn", "stairs")})
            for floor in opening["source"]["floors"]}


def _require_disjoint_seeds(openings: list[Opening], manifests: tuple[Path, ...]) -> None:
    seeds = {row["seed"] for manifest in manifests for row in json.loads(manifest.read_bytes())["openings"]}
    for opening in openings:
        if opening.source["source"]["provenance"]["seed"] in seeds:
            raise ValueError(f"{opening.opening_id}: seed overlap between the midpoint and formal pools")


def _submissions_in(directory: Path) -> list[Submission]:
    return [
        Submission(path.stem if path.is_file() else path.name, path)
        for path in sorted(directory.iterdir())
        if not path.name.startswith(".") and not path.is_symlink()
        and (path.is_dir() or path.suffix.lower() in SOURCE_SUFFIXES)
    ]


def _compiler(name: str | None) -> str:
    if name:
        return name
    configured = os.environ.get("CXX")
    if configured:
        return configured
    if path := shutil.which("g++"):
        return path
    if TOOLCHAIN_FALLBACK.is_file():
        return str(TOOLCHAIN_FALLBACK)
    raise FileNotFoundError("找不到支持 C++20 的 MinGW-w64 g++，可通过 --compiler 指定。")


def _json(path: Path, value: dict | list) -> None:
    temporary = path.with_suffix(path.suffix + ".tmp")
    try:
        temporary.write_text(json.dumps(value, ensure_ascii=False, allow_nan=False, indent=2) + "\n",
                             encoding="utf-8", newline="\n")
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


def _drive(game, executable: Path, launcher: Path) -> list[dict]:
    timings = []
    timeouts = 0
    # Include the maximum possible spent decision budgets, plus a separate
    # infrastructure allowance for the simulator. A watchdog is not a Bot loss.
    deadline = monotonic() + 120 + FIRST_TURN_MS / 1000 + TIMEOUT_LIMIT * TURN_MS / 1000
    with isolated_bot(launcher, executable) as process:
        with ClassicBotProcess(process.command, cwd=process.cwd) as bot:
            while not game.done:
                if monotonic() >= deadline:
                    raise RuntimeError("classic simulator game watchdog exceeded")
                observation = game.observe_player()
                turn_id = observation["turn_id"]
                budget = FIRST_TURN_MS if turn_id == 0 else TURN_MS
                started = monotonic_ns()
                action, reason = bot.classic_decide(observation, budget / 1000)
                elapsed = (monotonic_ns() - started) / 1_000_000
                timed_out = reason == "BOT_IO_TIMEOUT"
                timings.append({"turn_id": turn_id, "budget_ms": budget, "elapsed_ms": elapsed,
                                "timed_out": timed_out, "action": action, "transport_reason": reason})
                if timed_out:
                    timeouts += 1
                    if timeouts == TIMEOUT_LIMIT:
                        game.finish(reason)
                    else:
                        game.step("MISS_BEAT")
                elif reason in BOT_OUTCOMES:
                    game.finish(reason)
                elif reason is not None:
                    raise RuntimeError(f"unrecognized Bot transport outcome {reason!r}")
                else:
                    game.step(action)
            process.assert_started()
            bot.finish(game.player_game_over())
    return timings


def _scoreable_game(meta: dict, start_floor: int) -> str | None:
    reason = meta["reason"]
    if reason not in NATURAL_OUTCOMES and reason not in BOT_OUTCOMES:
        return f"裁判停局 · {reason}"
    if reason in NATURAL_OUTCOMES and meta["exit_reason"] != NATURAL_OUTCOMES[reason]:
        return f"终局原因与离层方式不一致 · {reason} / {meta['exit_reason']}"
    if meta["cleared"] != (reason == "CLEARED") or (meta["cleared"] and meta["depth"] != 3):
        return "正常通关标记与终局不一致"
    if (any(type(meta[key]) is not int or meta[key] < 0 for key in ("depth", "total_kills", "final_coins"))
            or not start_floor <= meta["depth"] <= 3):
        return "裁判终局计数无效"
    return None


def _run_game(executable: Path, launcher: Path, name: str, opening: Opening, start_floor: int, output: Path,
              relative: Path, *, verify: bool, compact: bool = False) -> dict:
    row = {"opening_id": opening.opening_id, "start_floor": start_floor}
    if opening.stage != "classic":
        row.update(stage=opening.stage, rules_version=rules_version_for_stage(opening.stage))
    stage = "setup"
    try:
        from referee.classic_simulator.arena_clean import make_arena_game

        game = make_arena_game(opening.source, bot_name=name, start_floor=start_floor, stage=opening.stage,
                               yellow_to_black=opening.yellow_to_black)
        stage = "simulation"
        timings = _drive(game, executable, launcher)
        meta = game.replay()["meta"]
        if "yellow_to_black" in meta:
            row["yellow_to_black"] = meta["yellow_to_black"]
        row["runtime_gaps"] = meta.get("runtime_gaps", [])
        stage = "replay"
        directory = output / relative
        directory.mkdir(parents=True)
        replay = directory / "game.classic.replay.json"
        tape = directory / "classic.actions.jsonl"
        timing = directory / "classic.timing.json"
        html = spectator_path(replay)
        game.write_replay(replay)
        write_action_tape(game, tape)
        _json(timing, timings)
        row.update({"replay": replay.relative_to(output).as_posix(), "actions": tape.relative_to(output).as_posix(),
                    "timing": timing.relative_to(output).as_posix()})
        if not compact:
            stage = "html"
            export_native_html(replay, html)
            row["html"] = html.relative_to(output).as_posix()
        if error := _scoreable_game(meta, start_floor):
            return {**row, "reason": "REFEREE_ERROR", "simulator_reason": meta["reason"],
                    "referee_error": {"stage": "terminal", "message": error}}
        if verify:
            stage = "verification"
            repeat = make_arena_game(opening.source, bot_name=name, start_floor=start_floor, stage=opening.stage,
                                     yellow_to_black=opening.yellow_to_black)
            verify_replay(repeat, replay)
        if compact:
            # Midpoint feedback still needs the verified player observations.
            row["replay_sha256"] = sha256(replay.read_bytes()).hexdigest()
            if opening.stage == "final":
                replay.unlink()
                del row["replay"]
        return {**row, "reason": meta["reason"], "exit_reason": meta["exit_reason"], "depth": meta["depth"],
                "cleared": meta["cleared"], "final_coins": meta["final_coins"],
                "score_coins": meta["final_coins"] if meta["reason"] in NATURAL_OUTCOMES else 0,
                "total_kills": meta["total_kills"],
                "total_beats": meta["total_beats"], "timeouts": sum(turn["timed_out"] for turn in timings),
                "replay_verified": verify}
    except Exception as error:
        return {**row, "reason": "REFEREE_ERROR", "referee_error": {
            "stage": stage, "message": f"{type(error).__name__}: {error}",
        }}


def _require_complete_games(row: dict, expected: set[tuple[str, int]]) -> None:
    scoreable_reasons = NATURAL_OUTCOMES.keys() | BOT_OUTCOMES
    games = row["games"]
    if (len(games) != len(expected)
            or {(game.get("opening_id"), game.get("start_floor")) for game in games} != expected
            or any("referee_error" in game or game.get("reason") not in scoreable_reasons for game in games)):
        raise ValueError(f"{row['bot_name']}: need {len(expected)} complete, scoreable games, "
                         "one from floor 1 for each opening in the manifest")


def _reached_1_3_count(games: list[dict]) -> int:
    return sum(game.get("start_floor") == 1 and game.get("depth") == 3
               and "referee_error" not in game
               and (game.get("reason") in NATURAL_OUTCOMES or game.get("reason") in BOT_OUTCOMES)
               for game in games)


def _rank(rows: list[dict], openings: list[Opening]) -> list[dict]:
    """Rank valid entrants by normal clears, then the sum of terminal wallets."""
    expected = {(opening.opening_id, 1) for opening in openings}
    eligible = []
    for row in rows:
        if row["compile_error"] is not None:
            continue
        _require_complete_games(row, expected)
        games = row["games"]
        key = (sum(game["cleared"] for game in games), sum(game["score_coins"] for game in games))
        row.update(cleared_count=key[0], final_coins_sum=key[1], reached_1_3_count=_reached_1_3_count(games),
                   outcomes=dict(Counter(game["reason"] for game in games)))
        eligible.append((key, row))
    eligible.sort(key=lambda item: item[1]["bot_name"].casefold())
    eligible.sort(key=lambda item: item[0], reverse=True)
    previous = None
    rank = 0
    for position, (key, row) in enumerate(eligible, start=1):
        if key != previous:
            rank = position
            previous = key
        row["rank"] = rank
    return [row for _, row in eligible] + [row for row in rows if row["compile_error"] is not None]


def _leaderboard(path: Path, rows: list[dict], official_count: int) -> None:
    lines = ["# 经典 AI Arena 正式榜", "", f"每名有效选手共跑同一组 {official_count} 局。", "",
             "| 名次 | 选手 | 通关数 | 有效终局钱包总和 | 抵达 1-3 |",
             "| --- | --- | --- | --- | --- |"]
    for row in rows:
        if row["compile_error"] is None:
            reached = row.get("reached_1_3_count")
            if reached is None:
                reached = _reached_1_3_count(row["games"])
            lines.append(f"| {row['rank']} | {row['bot_name']} | {row['cleared_count']} | "
                         f"{row['final_coins_sum']} | {reached} |")
        else:
            lines.append(f"| — | {row['bot_name']}（编译失败） | — | — | — |")
    if any(g.get("replay_sha256") for row in rows for g in row["games"]):
        lines.extend(["", '从主持包目录运行 `host.cmd replay fresh-064 --results "本榜所在目录"` 可导出指定局。'
                          '多选手归档另加 `--name 选手名`。'])
    lines.extend(["", "## 逐局回放"])
    for row in rows:
        lines.extend(["", f"### {row['bot_name']}", ""])
        if not row["games"]:
            lines.append("编译失败。诊断见 `scores.json`。")
        for game in row["games"]:
            label = game["opening_id"]
            if game.get("html"):
                label = f"[{label}]({game['html']})"
            lines.append(f"- {label} · {PRESENTATION[game['reason']]} · "
                         f"第 {game['depth']} 层 · {game['total_kills']} 击杀 · {game['score_coins']} 计分金")
    staged = path.with_suffix(".tmp")
    try:
        staged.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
        staged.replace(path)
    finally:
        staged.unlink(missing_ok=True)


def _write_mid_feedback(output: Path, rows: list[dict], openings: list[Opening]) -> None:
    expected = {(opening.opening_id, 1) for opening in openings}
    for row in rows:
        _require_complete_games(row, expected)
        if any(not game["replay_verified"] for game in row["games"]):
            raise ValueError(f"{row['bot_name']}: midpoint feedback must come from verified replays")
    with TemporaryDirectory(prefix="mid-feedback-", dir=output) as directory:
        staged = Path(directory) / "feedback"
        for row in rows:
            target = staged / row["bot_name"]
            target.mkdir(parents=True)
            lines = ["opening | floor exit reasons in order | wallet"]
            for game in row["games"]:
                replay = json.loads((output / game["replay"]).read_bytes())
                reasons = []
                with (target / f"{game['opening_id']}.jsonl").open("w", encoding="utf-8", newline="\n") as stream:
                    for depth in replay["depths"]:
                        frames = depth["frames"]
                        for frame in frames:
                            record = {"observation": frame["player_observation"], "action": frame["action"]}
                            stream.write(json.dumps(record, ensure_ascii=False, allow_nan=False) + "\n")
                        reason = (frames[-1].get("exit_reason") if frames else None) or game["reason"]
                        reasons.append(reason)
                    stream.write(json.dumps(replay["player_game_over"], ensure_ascii=False, allow_nan=False) + "\n")
                lines.append(f"{game['opening_id']} | {' / '.join(reasons)} | {game['final_coins']}")
            (target / "results.txt").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
        staged.rename(output / "feedback")


def run_tournament(submissions: list[Submission], manifest: Path, output: Path, *, jobs: int = 1,
                   compiler: str | None = None, audit_floors: bool = False, verify: bool = False,
                   stage: str = "classic", compact: bool = False) -> dict:
    if compact and (stage not in {"mid", "final"} or manifest.resolve() != _stage_manifest(stage).resolve() or audit_floors):
        raise ValueError("轻量归档需要标准中场或终场赛池和完整开局。")
    if stage not in STAGES:
        raise ValueError(f"unknown tournament stage {stage!r}")
    if not submissions or jobs < 1:
        raise ValueError("需要至少一名选手与正整数任务数。")
    if (any(not IDENTIFIER.fullmatch(entry.name) or entry.name.endswith(".") for entry in submissions)
            or len({entry.name.casefold() for entry in submissions}) != len(submissions)):
        raise ValueError("选手名称必须唯一，使用字母、数字、点、下划线或横杠，首尾不得为点。")
    output = output.resolve()
    midpoint = stage == "mid"
    report = {
        "schema_version": "classic-arena-scores/v1", "official_valid": False,
        "mode": "audit_floors" if audit_floors else "midpoint" if midpoint else "official",
        "stage": stage, "rules_version": rules_version_for_stage(stage),
        "openings": [], "rows": [], "referee_errors": [],
        "official_count": None,
        "fidelity_notes": {},
        "isolation": {"backend": "windows_appcontainer", "capabilities": [], "compiler_isolated": True,
                      "per_game_profile": True, "bot_process_limit": 1},
        "budget": {"first_turn_ms": FIRST_TURN_MS, "later_turn_ms": TURN_MS, "timeout_limit": TIMEOUT_LIMIT,
                   "compile_timeout_s": COMPILE_TIMEOUT_S, "clock": "monotonic_wall", "jobs": jobs,
                   "scheduling": "serial" if jobs == 1 else "parallel_processes"},
    }
    if midpoint:
        report["midpoint_valid"] = False
    phase = "pool"
    try:
        if midpoint:
            openings = _load_openings(manifest, midpoint=True)
            extra_pools = tuple(path for path in (FINAL250_POOL, FINAL250_V8_POOL, *_generated_final_pools(V8_RULES_VERSION))
                                if path.is_file())
            _require_disjoint_seeds(openings, (DEFAULT_POOL, FRESH_POOL, *extra_pools))
        else:
            openings = _load_openings(manifest)
            if stage == "final":
                _require_disjoint_seeds(openings, (MID_POOL, *(p for p in (HALFTIME25_POOL, HALFTIME25_V8_POOL)
                                                            if p.is_file())))
        plan = _final_roster_plan(manifest, openings) if stage == "final" else {}
        openings = [replace(opening, stage=stage, yellow_to_black=plan.get(opening.opening_id))
                    for opening in openings]
        if plan:
            report["yellow_to_black"] = plan
        report["official_count"] = len(openings)
        report["openings"] = [{"opening_id": entry.opening_id, "sha256": entry.digest} for entry in openings]
        phase = "compiler"
        executable = _compiler(compiler)
        rows = _evaluate(submissions, openings, output, jobs=jobs, compiler=executable,
                         audit_floors=audit_floors, verify=verify or compact or (midpoint and not audit_floors), report=report, compact=compact)
        report["fidelity_notes"] = dict(sorted(Counter(
            note.get("code", "uncategorized") for row in rows for game in row["games"]
            for note in game.get("runtime_gaps", [])
        ).items()))
        if not audit_floors and not report["referee_errors"]:
            valid_rows = [row for row in rows if row["compile_error"] is None]
            if valid_rows and midpoint:
                phase = "feedback"
                _write_mid_feedback(output, valid_rows, openings)
                if compact:
                    for row in valid_rows:
                        for game in row["games"]:
                            (output / game["replay"]).unlink()
                            del game["replay"]
                report["midpoint_valid"] = True
            elif valid_rows:
                phase = "scoring"
                report["rows"] = _rank(rows, openings)
                _leaderboard(output / "leaderboard.md", report["rows"], report["official_count"])
                report["official_valid"] = True
    except Exception as error:
        report["referee_errors"].append({"stage": phase, "message": f"{type(error).__name__}: {error}"})
    _json(output / "scores.json", report)
    return report


def _evaluate(submissions: list[Submission], openings: list[Opening], output: Path, *, jobs: int,
              compiler: str, audit_floors: bool, verify: bool, report: dict, compact: bool = False) -> list[dict]:
    rows = report["rows"]
    requests = []
    with TemporaryDirectory(prefix="classic-arena-builds-") as directory, isolated_toolchain(compiler) as toolchain:
        for index, submission in enumerate(submissions):
            row = {"bot_name": submission.name, "compile_error": None, "games": []}
            rows.append(row)
            label = f"bot-{index + 1:03}"
            try:
                binary = toolchain.compile(submission, Path(directory) / label / "entry.exe")
            except CompileError as error:
                row["compile_error"] = str(error)
                continue
            for opening in openings:
                for floor in ((1, 2, 3) if audit_floors else (1,)):
                    relative = Path("replays") / label / opening.opening_id
                    if audit_floors:
                        relative /= f"floor-{floor}"
                    requests.append((index, binary, toolchain.launcher, submission.name, opening, floor, output, relative))

        def record(index: int, game: dict) -> None:
            row = rows[index]
            row["games"].append(game)
            if "referee_error" in game:
                report["referee_errors"].append({"bot_name": row["bot_name"], "opening_id": game["opening_id"],
                                                 "start_floor": game["start_floor"], **game["referee_error"]})

        if requests and jobs > 1:
            with ProcessPoolExecutor(max_workers=min(jobs, len(requests))) as pool:
                pending = {pool.submit(_run_game, *request[1:], verify=verify, compact=compact): request for request in requests}
                for completed in as_completed(pending):
                    index, _, _, _, opening, floor, *_ = pending[completed]
                    try:
                        game = completed.result()
                    except Exception as error:
                        game = {"opening_id": opening.opening_id, "start_floor": floor, "reason": "REFEREE_ERROR",
                                "referee_error": {"stage": "worker", "message": f"{type(error).__name__}: {error}"}}
                    record(index, game)
        else:
            for index, *request in requests:
                record(index, _run_game(*request, verify=verify, compact=compact))
    order = {opening.opening_id: i for i, opening in enumerate(openings)}
    for row in rows:
        row["games"].sort(key=lambda game: (order[game["opening_id"]], game["start_floor"]))
    return rows


def _replay_manifests(manifest: Path | None, *, stage: str, rules_version: str | None,
                      historical: bool, opening_id: str) -> tuple[Path, ...]:
    if manifest is not None:
        return (manifest,)
    if stage in ("mid", "final"):
        return (_stage_manifest(stage),)
    if historical:
        return (HISTORICAL_POOL,)
    if stage == "classic" and opening_id in {f"mid-{i:02d}" for i in range(1, MID_POOL_SIZE + 1)}:
        return (MID_POOL,)
    if stage == "classic":
        return (DEFAULT_POOL,)
    if stage == "mid":
        pools = (HALFTIME25_POOL,)
        if rules_version in (*V8_ROSTER_RULES_VERSIONS, *BALANCED_STAGE_RULES_VERSIONS):
            pools = (*pools, HALFTIME25_V8_POOL)
        return (MID_POOL, *(path for path in pools if path.is_file()))
    extra = (*_generated_final_pools(rules_version), DEFAULT_POOL, FINAL250_POOL)
    if rules_version in (*V8_ROSTER_RULES_VERSIONS, *BALANCED_STAGE_RULES_VERSIONS):
        extra = (*extra, FINAL250_V8_POOL)
    return tuple(dict.fromkeys((FRESH_POOL, *(path for path in extra if path.is_file()))))


def reproduce(manifest: Path | None, replay: Path, opening_id: str, *, stage: str | None = None) -> None:
    from referee.classic_simulator.arena_clean import ENTRY_POLICY, LEGACY_ENTRY_POLICY, make_arena_game

    meta = json.loads(replay.read_bytes())["meta"]
    entry_policy = meta.get("entry_policy")
    if entry_policy not in (ENTRY_POLICY, LEGACY_ENTRY_POLICY):
        raise ValueError("回放未记录支持的正式赛开局规则。")
    historical = entry_policy == LEGACY_ENTRY_POLICY
    recorded_stage = meta.get("stage", "classic")
    recorded_rules = meta.get("rules_version")
    if recorded_stage == "classic":
        if "rules_version" not in meta and "stage" not in meta:
            recorded_rules = LEGACY_CLASSIC_RULES_VERSION
        elif historical or "stage" not in meta or recorded_rules not in CLASSIC_RULES_VERSIONS:
            raise ValueError("经典回放的阶段或版本标签无效。")
    elif historical or not supports_stage_rules_version(recorded_stage, recorded_rules):
        raise ValueError("回放未记录支持的比赛阶段和规则版本。")
    if stage is not None and stage != recorded_stage:
        raise ValueError("指定阶段与回放记录的规则不符。")
    if recorded_stage == "mid" and "yellow_to_black" in meta:
        raise ValueError("中场回放不能包含终场黄骷髅转换数。")
    pool_error = None
    for candidate in _replay_manifests(manifest, stage=recorded_stage, rules_version=recorded_rules,
                                       historical=historical, opening_id=opening_id):
        midpoint = json.loads(candidate.read_bytes()).get("pool") == "mid"
        if (recorded_stage == "mid" and not midpoint) or (recorded_stage == "final" and midpoint):
            raise ValueError("开局清单与回放比赛阶段不符。")
        openings = _load_openings(candidate, historical=historical, midpoint=midpoint)
        opening = next((entry for entry in openings if entry.opening_id == opening_id
                        and entry.source["source"]["provenance"]["seed"] == meta["seed"]), None)
        if opening is None:
            continue
        yellow_to_black = None
        if recorded_stage == "final" and recorded_rules in (*FINAL_ROSTER_RULES_VERSIONS, *BALANCED_STAGE_RULES_VERSIONS):
            yellow_to_black = _final_roster_plan(candidate, openings)[opening_id]
            if type(meta.get("yellow_to_black")) is not int or meta["yellow_to_black"] != yellow_to_black:
                pool_error = "回放的黄骷髅转换数与封存赛池配额不符。"
                continue
        game = make_arena_game(opening.source, bot_name=meta["bot_name"], start_floor=meta["start_floor"],
                               allow_legacy=historical, stage=recorded_stage, rules_version=recorded_rules,
                               yellow_to_black=yellow_to_black)
        if game.source_hash != meta["source_hash"]:
            pool_error = "回放的原始开局指纹与封存赛池不符。"
            continue
        verify_replay(game, replay)
        return
    raise ValueError(pool_error or f"清单中没有开局 {opening_id!r} 的对应种子。若使用额外赛池，请通过 --pool 指定原清单。")


def main() -> int:
    parser = argparse.ArgumentParser(description="离线编译并运行经典 AI Arena 同池比赛与楼层审核。")
    parser.add_argument("--stage", choices=("mid", "final"), help=(
        f"比赛阶段，默认 final（{FINAL250_POOL_SIZE} 图）。"
        f"mid 默认 {HALFTIME25_POOL_SIZE} 图。复验时默认读取回放元数据。"
    ))
    parser.add_argument("--pool", type=Path, help="选择与阶段匹配的裁判私有清单。复验额外池时指定同一份清单。")
    parser.add_argument("--bot", action="append", metavar="NAME=SOURCE", help="选手名与 C++ 源文件或目录，可重复")
    parser.add_argument("--submissions", "--submissions-dir", type=Path, default=DEFAULT_SUBMISSIONS,
                        help="未提供 --bot 时扫描此目录的 C++ 源文件及子目录")
    parser.add_argument("--output", type=Path, help="全新输出目录，默认在 results/classic-matches 下创建")
    parser.add_argument("--compiler", help="独立 MinGW-w64 工具链的 bin/g++.exe 路径，也可设定 CXX")
    parser.add_argument("--jobs", type=int, default=1, help="同时运行的裁判进程数，默认 1")
    parser.add_argument("--audit-floors", action="store_true", help="逐个从三层固定开局启动诊断")
    parser.add_argument("--compact", action="store_true", help="逐局复验，保留可重建回放的动作和校验值")
    parser.add_argument("--verify-replays", action="store_true", help="逐局重放并验证全部状态哈希和观测")
    parser.add_argument("--verify-replay", type=Path, help="独立重放并检验一局")
    parser.add_argument("--opening-id", help="独立重放所用的开局 ID")
    args = parser.parse_args()
    try:
        if args.verify_replay is not None:
            if args.opening_id is None:
                parser.error("--verify-replay 需要 --opening-id")
            reproduce(args.pool, args.verify_replay, args.opening_id, stage=args.stage)
            print("已逐帧重放并核对状态和玩家观测。")
            return 0
        if args.jobs < 1:
            parser.error("--jobs 必须是正整数")
        submissions = []
        for item in args.bot or ():
            name, separator, source = item.partition("=")
            if not name or not separator or not source:
                parser.error("--bot 使用 NAME=SOURCE")
            submissions.append(Submission(name, Path(source).expanduser().absolute()))
        if not submissions:
            submissions = _submissions_in(args.submissions.expanduser().absolute())
        if not submissions:
            parser.error("找不到 C++ 参赛选手")
        output = args.output
        if output is None:
            parent = ROOT / "results" / "classic-matches"
            parent.mkdir(parents=True, exist_ok=True)
            output = Path(mkdtemp(prefix="classic-", dir=parent))
        else:
            output.mkdir(parents=True)
        stage = args.stage or "final"
        report = run_tournament(submissions, args.pool or _stage_manifest(stage), output,
                                compiler=args.compiler, jobs=args.jobs, audit_floors=args.audit_floors,
                                verify=args.verify_replays, stage=stage, compact=args.compact)
    except (OSError, RuntimeError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    if report["official_valid"]:
        for row in report["rows"]:
            if row["compile_error"] is None:
                print(f"第 {row['rank']} 名 · {row['bot_name']} · {row['cleared_count']}/{report['official_count']} 通关")
            else:
                print(f"{row['bot_name']} · 编译失败")
        print(f"正式榜  {output.resolve() / 'leaderboard.md'}")
    if report.get("midpoint_valid"):
        print(f"中场选手反馈  {output.resolve() / 'feedback'}")
    for error in report["referee_errors"]:
        print(f"裁判错误 · {error['stage']} · {error['message']}")
    print(f"逐局诊断  {output.resolve() / 'scores.json'}")
    ran_games = any(row["games"] for row in report["rows"])
    completed = report["official_valid"] or report.get("midpoint_valid")
    return 0 if completed or (args.audit_floors and ran_games and not report["referee_errors"]) else 1


if __name__ == "__main__":
    raise SystemExit(main())
