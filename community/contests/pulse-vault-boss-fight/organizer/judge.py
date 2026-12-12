"""Prepare, seal, and verify a v0.9.7 Plan A duet-arena tournament locally."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from datetime import datetime, timedelta, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import secrets
import shutil
import stat
import subprocess
import sys
from tempfile import TemporaryDirectory
import time
from types import ModuleType
from uuid import uuid4

from build import (KIT_FILES, PRACTICE_FILES, PROGRAMS, ROOT, SIMULATOR,
                   build_kit, compiler_path, practice_source, simulator_sources)


VERSION = "v0.9.7"
EDITION = "planA"
BUILD_FORMAT = "duet-source-build-v1"
CAPTURE_FORMAT = "duet-90-minute-plan-a-source-v1"
DEFAULT_OUTPUT = ROOT.parent / "build" / "duet"
SHA256 = re.compile(r"[0-9a-f]{64}")
SUBMISSION_FILES = ("bot.cpp", "loadout.json")
MATCH_SEED_COUNT = 500
FINAL_MINUTE = 90


@dataclass(frozen=True)
class Entrant:
    slot: str
    label: str
    source: Path


def check(condition, message):
    if not condition:
        raise ValueError(message)


def unique_keys(pairs):
    result = {}
    for key, value in pairs:
        check(key not in result, f"duplicate key: {key}")
        result[key] = value
    return result


def parse_json(data):
    def reject(value):
        raise ValueError(f"invalid JSON constant: {value}")

    return json.loads(data, object_pairs_hook=unique_keys, parse_constant=reject)


def save_json(path, value):
    with path.open("x", encoding="utf-8", newline="\n") as stream:
        json.dump(value, stream, ensure_ascii=False, indent=2, allow_nan=False)
        stream.write("\n")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def file_digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def verify_files(fingerprints):
    for path, expected in fingerprints.items():
        check(file_digest(path) == expected, f"sealed file changed: {path}")


def write_new(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("xb") as stream:
        stream.write(data)


def sha_string(value):
    return isinstance(value, str) and SHA256.fullmatch(value) is not None


def text_digest(data):
    return digest(data.replace(b"\r\n", b"\n"))


def source_fingerprints():
    return {path.relative_to(ROOT).as_posix(): text_digest(path.read_bytes()) for path in simulator_sources()}


def record_build(compiler, out, stage):
    sources = {path.relative_to(ROOT).as_posix(): path.read_bytes() for path in simulator_sources()}
    compiler_sha = file_digest(compiler)
    kit = build_kit(compiler, stage, sources)
    check(file_digest(compiler) == compiler_sha, "compiler changed during build")
    pins = {
        "format": BUILD_FORMAT,
        "version": VERSION,
        "edition": EDITION,
        "compiler_sha256": compiler_sha,
        "simulator_sources_sha256": {name: text_digest(data) for name, data in sources.items()},
        "files": {name: file_digest(kit / name) for name in KIT_FILES},
    }
    result = stage / "output"
    result.mkdir()
    kit.rename(result / "kit")
    save_json(result / "pins.json", pins)
    read_pins(result)
    check(not out.exists(), f"output already exists: {out}")
    result.rename(out)


def prepare(args):
    compiler = compiler_path(args.compiler)
    out = args.out.resolve()
    check(not out.exists(), f"output already exists: {out}")
    out.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="duet-build-", dir=out.parent) as temporary:
        record_build(compiler, out, Path(temporary))
    print(f"已生成并锁定练习包和模拟器：{out}")


def read_pins(build):
    pin_data = (build / "pins.json").read_bytes()
    info = parse_json(pin_data)
    check(isinstance(info, dict) and info.get("format") == BUILD_FORMAT
          and info.get("version") == VERSION and info.get("edition") == EDITION,
          "expected a local v0.9.7-planA source build")
    check(info.get("simulator_sources_sha256") == source_fingerprints(),
          "local build simulator sources differ from this checkout")
    pins = info.get("files")
    check(isinstance(pins, dict) and set(pins) == set(KIT_FILES)
          and all(sha_string(value) for value in pins.values()), "pin file has an invalid file roster")
    data = {}
    for name, expected in pins.items():
        path = build / "kit" / name
        data[name] = checked_capture_path(path, "file").read_bytes()
        check(digest(data[name]) == expected, f"local build SHA-256 mismatch: {name}")
    for name in PRACTICE_FILES:
        check(text_digest(data[name]) == text_digest(practice_source(name).read_bytes()),
              f"local build practice files differ from this checkout: {name}")
    return pin_data, pins, data


def write_kit(directory, data):
    for name, content in data.items():
        path = directory / name
        write_new(path, content)
        if name in PROGRAMS:
            path.chmod(path.stat().st_mode | stat.S_IXUSR)


def export(args):
    _, _, data = read_pins(args.kit.resolve())
    out = args.out.resolve()
    check(not out.exists(), f"output already exists: {out}")
    out.parent.mkdir(parents=True, exist_ok=True)
    with TemporaryDirectory(prefix="duet-export-", dir=out.parent) as temporary:
        player = Path(temporary) / "practice"
        write_kit(player, data)
        check(not out.exists(), f"output already exists: {out}")
        player.rename(out)
    print(f"已导出独立练习包：{out}")


def generate_seeds(args):
    seeds = {}
    while len(seeds) < MATCH_SEED_COUNT:
        seeds[secrets.randbits(64)] = None
    args.out.parent.mkdir(parents=True, exist_ok=True)
    save_json(args.out, list(seeds))
    print(f"已生成 {MATCH_SEED_COUNT} 个共享种子，SHA-256 {file_digest(args.out)}")


def read_seeds(path):
    data = path.read_bytes()
    seeds = parse_json(data)
    check(isinstance(seeds, list) and seeds, "seed file must be a nonempty JSON array")
    check(all(type(seed) is int and 0 <= seed < 2**64 for seed in seeds),
          "seeds must be unsigned 64-bit integers")
    check(len(seeds) == len(set(seeds)), "seed file contains duplicates")
    return data, seeds


def valid_label(label):
    return isinstance(label, str) and bool(label.strip()) and label.isprintable()


def resolve_entrants(arguments):
    entrants = []
    sources = set()
    labels = set()
    for index, (label, source) in enumerate(arguments, 1):
        check(valid_label(label), "invalid entrant label")
        check(label not in labels, f"duplicate entrant label: {label}")
        source = Path(source).resolve(strict=True)
        check(source.is_dir() and source not in sources, f"invalid or duplicate submission directory: {source}")
        entrants.append(Entrant(f"entrant-{index:03}", label, source))
        sources.add(source)
        labels.add(label)
    return entrants


def submission_bytes(source):
    paths = [source / name for name in SUBMISSION_FILES]
    for path in paths:
        checked_capture_path(path, "file")
    pairs = {path.name: path.read_bytes() for path in paths}
    check(all(path.read_bytes() == pairs[path.name] for path in paths), f"submission changed during capture: {source}")
    return pairs


def snapshot(out, pairs):
    out.mkdir(parents=True, exist_ok=False)
    fingerprints = {}
    for name, data in pairs.items():
        write_new(out / name, data)
        fingerprints[name] = digest(data)
    return fingerprints


def checked_capture_path(path, kind):
    info = path.lstat()
    expected = stat.S_ISDIR if kind == "directory" else stat.S_ISREG
    reparse_flags = getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
    check(expected(info.st_mode) and not reparse_flags, f"invalid or linked capture {kind}: {path}")
    return path


def read_capture(directory):
    required_documents = ("schedule.json", "sealed.json")
    checked_capture_path(directory, "directory")
    receipt = checked_capture_path(directory / "capture.json", "file").read_bytes()
    completion = parse_json(receipt)
    check(isinstance(completion, dict), "expected a completed capture")
    check(completion.get("format") == CAPTURE_FORMAT, f"expected capture format {CAPTURE_FORMAT}")
    check(completion.get("version") == VERSION and completion.get("edition") == EDITION,
          "expected a v0.9.7 Plan A capture")
    capture_id = completion.get("capture_id")
    check(isinstance(capture_id, str) and re.fullmatch(r"[0-9a-f]{32}", capture_id), "invalid capture identity")
    recorded = completion.get("documents")
    check(isinstance(recorded, dict) and set(recorded) == set(required_documents), "invalid capture document roster")
    evidence = {}
    documents = {}
    for name in required_documents:
        data = checked_capture_path(directory / name, "file").read_bytes()
        check(digest(data) == recorded[name], f"capture document SHA-256 mismatch: {name}")
        document = parse_json(data)
        check(isinstance(document, dict) and document.get("capture_id") == capture_id,
              f"capture identity differs: {name}")
        evidence[name] = data
        documents[name] = document

    schedule = documents["schedule.json"]
    check(schedule.get("format") == CAPTURE_FORMAT and schedule.get("version") == VERSION
          and schedule.get("edition") == EDITION, "invalid capture schedule format")
    for name in ("pins_sha256", "seeds_sha256"):
        value = completion.get(name)
        check(sha_string(value) and schedule.get(name) == value, f"capture and schedule differ: {name}")
    start = datetime.fromisoformat(schedule["start"])
    deadline = datetime.fromisoformat(schedule["deadline"])
    check(start.utcoffset() is not None and deadline == start + timedelta(minutes=FINAL_MINUTE),
          "invalid capture deadline")
    entrants = schedule.get("entrants")
    check(isinstance(entrants, list) and entrants, "missing capture entrants")
    labels = set()
    for index, row in enumerate(entrants, 1):
        slot = f"entrant-{index:03}"
        check(isinstance(row, dict) and row.get("slot") == slot and valid_label(row.get("label")),
              f"invalid capture entrant: {slot}")
        check(row["label"] not in labels, f"duplicate capture entrant label: {row['label']}")
        labels.add(row["label"])
        checked_capture_path(directory / slot, "directory")

    document = documents["sealed.json"]
    check(type(document.get("minute")) is int and document["minute"] == FINAL_MINUTE
          and datetime.fromisoformat(document["scheduled"]) == deadline, "capture checkpoint differs: sealed")
    results = document.get("results")
    check(isinstance(results, list) and len(results) == len(entrants), "capture entrant roster differs")
    loaded = []
    for entrant, result in zip(entrants, results):
        slot, label = entrant["slot"], entrant["label"]
        check(isinstance(result, dict) and result.get("slot") == slot and result.get("label") == label,
              f"capture entrant identity differs: {slot}")
        check("error" not in result, f"capture snapshot was incomplete: {slot}")
        hashes = result.get("files")
        check(isinstance(hashes, dict) and set(hashes) == set(SUBMISSION_FILES)
              and all(sha_string(value) for value in hashes.values()), f"invalid capture snapshot hashes: {slot}")
        source = checked_capture_path(directory / slot / "sealed", "directory")
        data = {}
        for name in SUBMISSION_FILES:
            path = checked_capture_path(source / name, "file")
            data[name] = path.read_bytes()
            check(digest(data[name]) == hashes[name], f"capture snapshot SHA-256 mismatch: {path}")
        loaded.append((Entrant(slot, label, source), data))
    return loaded, {"capture.json": receipt, **evidence}


def output_directory(requested, prefix):
    if requested is None:
        stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
        requested = DEFAULT_OUTPUT / f"{prefix}-{stamp}"
    return requested.resolve()


def load_practice(path, data):
    module = ModuleType("locked_practice")
    module.__file__ = str(path)
    exec(compile(data, str(path), "exec"), module.__dict__)
    check(all(hasattr(module, name) for name in ("BOT_FAILURES", "contest_rank_key", "summarize_contest")),
          "pinned practice script lacks contest scoring")
    return module


def get_costs(practice, simulator, loadouts, seed):
    check(isinstance(loadouts, dict) and set(loadouts) == set(practice.CONTEST_LEVELS),
          "loadout.json must contain exactly ringer, duet, relay")
    resets = ({"op": "reset", "level": level, "seed": seed, "loadout": loadouts[level]}
              for level in practice.CONTEST_LEVELS)
    try:
        costs = practice.contest_costs([str(simulator)], resets, False)
    except practice.PracticeError as error:
        raise ValueError(f"simulator/loadout preflight failed: {error.code}: {error}") from error
    check(sum(costs.values()) <= practice.CONTEST_BUDGET,
          f"contest cost {sum(costs.values())} exceeds budget {practice.CONTEST_BUDGET}")
    return costs


def verify_replays(practice, cases, statuses):
    check(len(statuses) == len(cases), "replay roster size differs")
    for index, (case, actual) in enumerate(zip(cases, statuses), 1):
        expected = "PREFIX_MATCH" if case["result"]["outcome"] in practice.BOT_FAILURES else "MATCH"
        reset = case["reset"]
        tag = f"case {index} ({reset['seed']}, {reset['level']})"
        check(actual == expected, f"{tag}: expected {expected}, got {actual}")


def verify_report(practice, record, replay_statuses, returncode, seeds, loadouts, costs, source_sha, loadout_sha, sim_sha):
    check(record.get("version") == practice.REPORT_VERSION, "unsupported contest report version")
    details = record.get("contest")
    check(isinstance(details, dict), "missing contest metadata")
    expected = {"budget": practice.CONTEST_BUDGET, "total_cost": sum(costs.values()), "level_costs": costs,
                "bot_source_sha256": source_sha, "loadout_sha256": loadout_sha, "sim_sha256": sim_sha}
    for key, value in expected.items():
        check(practice.encode(details.get(key)) == practice.encode(value), f"contest field differs: {key}")
    check(sha_string(details.get("bot_binary_sha256")), "missing bot binary fingerprint")
    cases = record.get("cases")
    order = [(seed, level) for seed in seeds for level in practice.CONTEST_LEVELS]
    check(isinstance(cases, list) and len(cases) == len(order), "case roster size differs")
    failures = 0
    for index, ((seed, level), case) in enumerate(zip(order, cases), 1):
        tag = f"case {index} ({seed}, {level})"
        check(isinstance(case, dict) and case.get("role") == "bot", f"{tag}: invalid case")
        reset = {"op": "reset", "level": level, "seed": seed, "loadout": loadouts[level]}
        check(practice.encode(case.get("reset")) == practice.encode(reset), f"{tag}: reset differs")
        check(sha_string(case.get("public_sha256")), f"{tag}: invalid public digest")
        actions = case.get("actions")
        check(isinstance(actions, list) and all(action in practice.ACTIONS for action in actions),
              f"{tag}: invalid actions")
        result = case.get("result")
        check(isinstance(result, dict) and type(result.get("beats")) is int and result["beats"] == len(actions),
              f"{tag}: invalid beat count")
        outcome = result.get("outcome")
        if outcome in practice.OUTCOMES:
            check(result.get("stage") in (("ringer", "duet") if level == "relay" else (level,)),
                  f"{tag}: invalid final stage")
            check(outcome != "WIN" or level != "relay" or result["stage"] == "duet",
                  f"{tag}: relay win ended before duet")
            check(type(result.get("cost")) is int and result["cost"] == costs[level], f"{tag}: cost differs")
        elif outcome in practice.BOT_FAILURES:
            check(isinstance(result.get("message"), str), f"{tag}: missing bot failure message")
            failures += 1
        else:
            raise ValueError(f"{tag}: referee or unknown outcome {outcome!r}")
    check(returncode == int(failures > 0), f"contest returned unexpected exit code {returncode}")
    if replay_statuses is not None:
        verify_replays(practice, cases, replay_statuses)
    summary = practice.summarize_contest(cases, costs)
    check(practice.encode(record.get("summary")) == practice.encode(summary), "contest summary differs")
    return summary


def contest_command(locked_kit, source, compiler, jobs, seeds, out):
    command = [sys.executable, "-B", "-u", str(locked_kit / "practice.py"), "contest",
               "--submission", str(source), "--compiler", str(compiler), "--jobs", str(jobs),
               "--out", str(out)]
    for seed in seeds:
        command.extend(("--seed", str(seed)))
    return command


def rank_entries(entries, score_key):
    rows = sorted(entries, key=lambda row: score_key(row["score"]))
    previous = None
    for index, row in enumerate(rows, 1):
        key = score_key(row["score"])
        if key != previous:
            rank = index
            previous = key
        row["rank"] = rank
    return rows


def write_leaderboard(out, practice, seeds, results, formal):
    rows = rank_entries(results, practice.contest_rank_key)
    title = "方案 A，第 90 分钟" if formal else "方案 A，已有提交评审"
    lines = [f"双人首领赛 {VERSION}（{title}）",
             f"{len(seeds)} 个共享种子，每人 {len(seeds) * len(practice.CONTEST_LEVELS)} 局", ""]
    for row in rows:
        score = row["score"]
        score_text = (f'总分 {score["points"]:.4f}  加权通关率 {score["weighted_win_rate"]:.2%}'
                      f'（{score["weighted_wins"]}/{score["weighted_games"]}）  '
                      f'基础分 {score["base_points"]:.4f}  省钱奖励 {score["savings_bonus"]:.4f}')
        lines.append(f'{row["rank"]}. {row["label"]}  {score_text}  '
                     f'胜局 {score["wins"]}/{score["games"]}（{score["win_rate"]:.2%}）  '
                     f'总花费 {score["total_cost"]} 金  剩余预算 {score["remaining_budget"]} 金  '
                     f'Bot 失败 {row["bot_failures"]}')
        for level in practice.CONTEST_LEVELS:
            wins = score["level_wins"][level]
            rate = score["level_win_rates"][level]
            cost = score["level_costs"][level]
            lines.append(f"   {level}: {wins}/{len(seeds)}（{rate:.2%}），花费 {cost} 金")
    lines.extend(("", "排名依次比较精确总分、总胜局、三关中最少胜局。完全相同并列。",
                  "终局重放 MATCH。Bot 失败按非胜局计入，复验其动作前缀。"))
    report = {"version": VERSION, "edition": EDITION, "seeds": len(seeds), "rows": rows}
    if formal:
        report.update(format=CAPTURE_FORMAT, checkpoint="sealed")
    save_json(out / "leaderboard.json", report)
    text = "\n".join(lines) + "\n"
    write_new(out / "leaderboard.txt", text.encode("utf-8"))
    print(text)


def judge(args):
    entrants = resolve_entrants(args.entrant)
    seeds_data, seeds = read_seeds(args.seeds)
    loaded = [(entrant, submission_bytes(entrant.source)) for entrant in entrants]
    run_judgement(args, seeds_data, seeds, loaded)


def match_seeds(path):
    data, seeds = read_seeds(path)
    check(len(seeds) == MATCH_SEED_COUNT, f"match requires exactly {MATCH_SEED_COUNT} distinct ordered seeds")
    return data, seeds


def match(args):
    seeds_data, seeds = match_seeds(args.seeds)
    submissions, evidence = read_capture(args.capture)
    run_judgement(args, seeds_data, seeds, submissions, evidence)


def run_judgement(args, seeds_data, seeds, submissions, evidence=None):
    pin_data, pins, kit_data = read_pins(args.kit.resolve())
    if evidence is not None:
        captured = parse_json(evidence["capture.json"])
        check(captured.get("pins_sha256") == digest(pin_data), "capture build fingerprint differs from the match")
        check(captured.get("seeds_sha256") == digest(seeds_data), "capture seed fingerprint differs from the match")
    compiler = compiler_path(args.compiler)
    compiler_sha = file_digest(compiler)
    out = output_directory(args.out, "match" if evidence is not None else "judgement")
    out.mkdir(parents=True, exist_ok=False)
    locked_kit = out / "kit"
    write_new(out / "seeds.json", seeds_data)
    write_new(out / "pins.json", pin_data)
    write_kit(locked_kit, kit_data)
    locked = {locked_kit / name: sha for name, sha in pins.items()}
    locked.update({out / "seeds.json": digest(seeds_data), out / "pins.json": digest(pin_data), compiler: compiler_sha})
    root = out / "sealed" if evidence is not None else out
    roster = []
    for entrant, data in submissions:
        sealed = root / entrant.slot / "sealed"
        hashes = snapshot(sealed, data)
        locked.update({sealed / name: sha for name, sha in hashes.items()})
        roster.append({"slot": entrant.slot, "label": entrant.label, "files": hashes})
    metadata = {"version": VERSION, "edition": EDITION, "sealed_at": datetime.now(timezone.utc).isoformat(),
                "seeds_sha256": digest(seeds_data), "pins_sha256": digest(pin_data),
                "kit_files": pins, "compiler_sha256": compiler_sha}
    if evidence is None:
        metadata["entrants"] = roster
    else:
        metadata["checkpoints"] = {"sealed": roster}
        metadata["capture_documents"] = {name: digest(data) for name, data in evidence.items()}
        for name, data in evidence.items():
            path = out / "capture" / name
            write_new(path, data)
            locked[path] = metadata["capture_documents"][name]
    save_json(out / "sealed.json", metadata)
    locked[out / "sealed.json"] = file_digest(out / "sealed.json")

    try:
        verify_files(locked)
        practice = load_practice(locked_kit / "practice.py", kit_data["practice.py"])
        simulator = locked_kit / SIMULATOR
        preflight = []
        for row in roster:
            directory = root / row["slot"]
            loadouts = practice.read_object(directory / "sealed" / "loadout.json")
            costs = get_costs(practice, simulator, loadouts, seeds[0])
            preflight.append((row, directory, loadouts, costs))
        tmp = out / "tmp"
        tmp.mkdir()
        env = {**os.environ, "TEMP": str(tmp), "TMP": str(tmp), "TMPDIR": str(tmp), "PYTHONUTF8": "1"}
        results = []
        for row, directory, loadouts, costs in preflight:
            verify_files(locked)
            record_path = directory / "contest.json"
            with (directory / "contest.log").open("x", encoding="utf-8") as log:
                execution = subprocess.run(contest_command(locked_kit, directory / "sealed", compiler, args.jobs,
                                                          seeds, record_path),
                                           cwd=directory, env=env, stdout=log, stderr=subprocess.STDOUT, check=False)
            verify_files(locked)
            check(record_path.is_file(), f"{row['label']}: contest failed without a report; see {directory / 'contest.log'}")
            report_data = record_path.read_bytes()
            report = practice.parse_object(report_data)
            report_sha = digest(report_data)
            files = row["files"]
            audit = (execution.returncode, seeds, loadouts, costs,
                     files["bot.cpp"], files["loadout.json"], pins[SIMULATOR])
            summary = verify_report(practice, report, None, *audit)
            with ThreadPoolExecutor(max_workers=args.jobs) as pool:
                statuses = list(pool.map(lambda case: practice.replay_case([str(simulator)], case, False), report["cases"]))
            save_json(directory / "verify.json", {"counts": dict(Counter(statuses)), "statuses": statuses,
                                                  "contest_sha256": report_sha})
            verify_replays(practice, report["cases"], statuses)
            locked[record_path] = report_sha
            replay_path = directory / "verify.json"
            locked[replay_path] = file_digest(replay_path)
            results.append({**row, **summary, "bot_failures": statuses.count("PREFIX_MATCH"),
                            "replay": dict(Counter(statuses)), "contest_sha256": report_sha,
                            "bot_binary_sha256": report["contest"]["bot_binary_sha256"]})
            print(f"已复验 {row['label']}，{len(statuses)} 局。", flush=True)
        verify_files(locked)
        write_leaderboard(out, practice, seeds, results, formal=evidence is not None)
    except Exception as error:
        save_json(out / "failure.json", {"status": "invalid", "message": str(error)})
        raise


def parse_start(value):
    try:
        start = datetime.fromisoformat(value)
    except ValueError as error:
        raise argparse.ArgumentTypeError("expected ISO 8601 time with timezone") from error
    if start.utcoffset() is None:
        raise argparse.ArgumentTypeError("expected ISO 8601 time with timezone")
    return start


def wait_until(deadline):
    while (left := (deadline - datetime.now(timezone.utc)).total_seconds()) > 0:
        time.sleep(min(left, 0.25))


def capture(args):
    entrants = resolve_entrants(args.entrant)
    pin_data, _, _ = read_pins(args.kit.resolve())
    seeds_data, _ = match_seeds(args.seeds)
    check(args.start >= datetime.now(timezone.utc), "capture start cannot be in the past")
    contract = {"format": CAPTURE_FORMAT, "version": VERSION, "edition": EDITION, "capture_id": uuid4().hex,
                "pins_sha256": digest(pin_data), "seeds_sha256": digest(seeds_data)}
    out = output_directory(args.out, "capture")
    out.mkdir(parents=True, exist_ok=False)
    deadline = args.start + timedelta(minutes=FINAL_MINUTE)
    save_json(out / "schedule.json", {**contract, "start": args.start.isoformat(), "deadline": deadline.isoformat(),
                                     "entrants": [{"slot": row.slot, "label": row.label} for row in entrants]})
    documents = {"schedule.json": file_digest(out / "schedule.json")}
    print(f"收卷已安排，开赛 {args.start.isoformat()}，截止 {deadline.isoformat()}。", flush=True)
    failures = []
    for minute in range(5, FINAL_MINUTE + 1, 5):
        target = args.start + timedelta(minutes=minute)
        wait_until(target)
        final = minute == FINAL_MINUTE
        suffix = "sealed" if final else f"min{minute:02}"
        results = []
        for entrant in entrants:
            directory = out / entrant.slot / suffix
            result = {"slot": entrant.slot, "label": entrant.label}
            try:
                read_started = datetime.now(timezone.utc).isoformat()
                files = snapshot(directory, submission_bytes(entrant.source))
                result.update(files=files, read_started=read_started, saved_at=datetime.now(timezone.utc).isoformat())
            except (OSError, ValueError) as error:
                result["error"] = str(error)
                if final:
                    failures.append(entrant.slot)
            results.append(result)
        document = out / f"{suffix}.json"
        try:
            save_json(document, {"capture_id": contract["capture_id"], "minute": minute,
                                 "scheduled": target.isoformat(), "results": results})
        except (OSError, ValueError) as error:
            if final:
                raise
            print(f"{suffix} 诊断收据写入失败：{error}", file=sys.stderr, flush=True)
            continue
        if final:
            documents[document.name] = file_digest(document)
        print(f"{suffix} 已记录 {len(results)} 份提交。", flush=True)
    check(not failures, f"scoring snapshots were incomplete: {', '.join(failures)}")
    save_json(out / "capture.json", {**contract, "documents": documents})


def positive_int(value):
    integer = int(value)
    if integer <= 0:
        raise argparse.ArgumentTypeError("expected a positive integer")
    return integer


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    prepare_parser = commands.add_parser("prepare", help="build and lock a new local host kit")
    prepare_parser.add_argument("--compiler", default="g++")
    prepare_parser.set_defaults(handler=prepare)
    export_parser = commands.add_parser("export", help="copy one isolated entrant practice kit")
    export_parser.set_defaults(handler=export)
    seeds_parser = commands.add_parser("seeds", help="generate 500 fresh unique unsigned 64-bit seeds")
    seeds_parser.set_defaults(handler=generate_seeds)
    for command in (prepare_parser, export_parser, seeds_parser):
        command.add_argument("--out", required=True, type=Path, help="new output path")

    contest_parser = commands.add_parser("judge", help="evaluate existing submissions on a shared seed list")
    contest_parser.set_defaults(handler=judge)
    match_parser = commands.add_parser("match", help="evaluate the 90-minute final submissions on 500 shared seeds")
    match_parser.add_argument("--capture", required=True, type=Path)
    match_parser.set_defaults(handler=match)
    capture_parser = commands.add_parser("capture", help="collect a 90-minute session on a 5-minute cadence")
    capture_parser.add_argument("--start", required=True, type=parse_start)
    capture_parser.set_defaults(handler=capture)
    for command in (contest_parser, match_parser, capture_parser, export_parser):
        command.add_argument("--kit", required=True, type=Path, help="private directory produced by prepare")
    for command in (contest_parser, match_parser, capture_parser):
        command.add_argument("--seeds", required=True, type=Path)
        command.add_argument("--out", help="new output directory", type=Path)
    for command in (contest_parser, match_parser):
        command.add_argument("--compiler", default="g++")
        command.add_argument("--jobs", type=positive_int, default=1)
    for command in (contest_parser, capture_parser):
        command.add_argument("--entrant", metavar=("LABEL", "DIRECTORY"), nargs=2, action="append", required=True)
    args = parser.parse_args()
    try:
        args.handler(args)
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        parser.exit(1, f"主持工具失败：{error}\n")


if __name__ == "__main__":
    main()
