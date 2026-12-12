"""Run deterministic local practice and replay recorded actions."""

import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from datetime import datetime, timezone
from fractions import Fraction
import hashlib
import json
import os
from pathlib import Path
import queue
import shutil
import signal
import subprocess
import sys
import tempfile
import threading


KIT = Path(__file__).resolve().parent
LEVELS = ("lab", "ringer", "duet", "relay")
CONTEST_LEVELS = LEVELS[1:]
CONTEST_BUDGET = 2000
CONTEST_BASE_POINTS = 4000
CONTEST_LEVEL_WEIGHTS = {"ringer": 1, "duet": 1, "relay": 2}
ACTIONS = ("UP", "DOWN", "LEFT", "RIGHT", "WAIT", "USE_ITEM", "USE_ITEM_2",
           "USE_FOOD", "USE_FOOD_2", "USE_BOMB",
           "THROW_UP", "THROW_DOWN", "THROW_LEFT", "THROW_RIGHT")
OUTCOMES = ("WIN", "DEATH", "LIMIT")
BOT_FAILURES = ("BOT_START", "BOT_EXIT", "BOT_INVALID", "BOT_TIMEOUT")
LINE_LIMIT = 1024 * 1024
SIM_TIMEOUT = 5.0
REPORT_VERSION = 1


class PracticeError(Exception):
    def __init__(self, code, message):
        super().__init__(message)
        self.code = code


def unique_keys(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError(f"duplicate key: {key}")
        result[key] = value
    return result


def reject_constant(value):
    raise ValueError(f"invalid JSON constant: {value}")


def parse_object(data):
    value = json.loads(data, object_pairs_hook=unique_keys, parse_constant=reject_constant)
    if not isinstance(value, dict):
        raise ValueError("expected a JSON object")
    return value


def encode(value):
    return json.dumps(value, ensure_ascii=False, allow_nan=False, separators=(",", ":"),
                      sort_keys=True).encode("utf-8") + b"\n"


def command_for(program, arguments=()):
    path = Path(program).expanduser()
    resolved = str(path.resolve()) if path.is_file() else shutil.which(str(program))
    if not resolved:
        raise OSError(f"executable not found: {program}")
    return [resolved, *arguments]


class JsonLinesProcess:
    def __init__(self, command, role, show_stderr=False, cwd=None):
        self.role = role
        try:
            self.process = subprocess.Popen(
                command, cwd=cwd, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                stderr=None if show_stderr else subprocess.DEVNULL,
                start_new_session=os.name != "nt",
                creationflags=subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0,
            )
        except OSError as error:
            raise PracticeError(f"{role}_START", str(error)) from error
        self.requests = queue.Queue(maxsize=1)
        self.responses = queue.Queue(maxsize=1)
        self.worker = threading.Thread(target=self._exchange, daemon=True)
        self.worker.start()

    def _exchange(self):
        while True:
            data = self.requests.get()
            if data is None:
                return
            try:
                self.process.stdin.write(data)
                self.process.stdin.flush()
                self.responses.put(self._read_response())
            except OSError as error:
                self.responses.put(PracticeError(f"{self.role}_EXIT", str(error)))
                return
            except ValueError as error:
                self.responses.put(PracticeError(f"{self.role}_INVALID", str(error)))
                return
            except PracticeError as error:
                self.responses.put(error)
                return

    def _read_response(self):
        line = bytearray()
        while len(line) < LINE_LIMIT:
            chunk = self.process.stdout.read1(min(65536, LINE_LIMIT - len(line)))
            if not chunk:
                if not line:
                    raise PracticeError(f"{self.role}_EXIT", "process closed stdout")
                break
            line.extend(chunk)
            newline = chunk.find(b"\n")
            if newline >= 0:
                if newline != len(chunk) - 1:
                    raise PracticeError(f"{self.role}_INVALID", "extra stdout after the reply")
                return parse_object(line.decode("utf-8"))
        raise PracticeError(f"{self.role}_INVALID", "expected one JSON line within 1 MiB")

    def request(self, message, timeout):
        self.requests.put_nowait(encode(message))
        try:
            result = self.responses.get(timeout=timeout)
        except queue.Empty as error:
            raise PracticeError(f"{self.role}_TIMEOUT", f"no reply within {timeout:g}s") from error
        if isinstance(result, PracticeError):
            raise result
        return result

    def __enter__(self):
        return self

    def __exit__(self, *_):
        try:
            self.requests.put_nowait(None)
        except queue.Full:
            pass
        self.worker.join(timeout=0.02)
        if not self.worker.is_alive():
            try:
                self.process.stdin.close()
                self.process.wait(timeout=0.15)
            except (OSError, subprocess.TimeoutExpired):
                pass
        if os.name == "nt":
            if self.process.poll() is None:
                try:
                    subprocess.run(
                        ["taskkill.exe", "/pid", str(self.process.pid), "/t", "/f"],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                        timeout=2, check=False,
                    )
                except (OSError, subprocess.TimeoutExpired):
                    pass
        else:
            try:
                os.killpg(self.process.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait()
        self.worker.join(timeout=0.15)
        if not self.worker.is_alive():
            for stream in (self.process.stdin, self.process.stdout):
                try:
                    stream.close()
                except OSError:
                    pass


def check_turn(response, next_turn):
    turn_id = response.get("turn_id")
    if response.get("type") == "turn" and type(turn_id) is int and turn_id == next_turn:
        return
    if response.get("type") == "error":
        raise PracticeError("SIM_ERROR", str(response.get("message", "simulator rejected request")))
    raise PracticeError("SIM_INVALID", f"expected turn {next_turn}")


def check_action(reply, turn_id):
    if (reply.keys() != {"turn_id", "action"} or type(reply["turn_id"]) is not int
            or reply["turn_id"] != turn_id or reply["action"] not in ACTIONS):
        raise PracticeError("BOT_INVALID", f"expected turn_id {turn_id} and a valid action")
    return reply["action"]


def result_summary(response):
    if (response.get("outcome") not in OUTCOMES or type(response.get("beats")) is not int
            or response.get("stage") not in LEVELS[:3] or type(response.get("cost")) is not int):
        raise PracticeError("SIM_INVALID", "incomplete result")
    return {name: response[name] for name in ("outcome", "beats", "stage", "cost")}


def read_cost(response, expected=None):
    cost = response.get("cost")
    if type(cost) is not int or cost < 0:
        raise PracticeError("SIM_INVALID", "expected a nonnegative integer cost")
    if expected is not None and cost != expected:
        raise PracticeError("SIM_INVALID", f"cost {cost} differs from verified cost {expected}")
    return cost


def run_case(sim_command, bot_command, reset, timeout, startup_timeout, show_stderr,
             expected_cost=None, bot_cwd=None):
    digest = hashlib.sha256()
    actions = []
    case = {"reset": reset, "actions": actions}
    try:
        with JsonLinesProcess(sim_command, "SIM", show_stderr) as sim:
            response = sim.request(reset, SIM_TIMEOUT)
            check_turn(response, 1)
            if expected_cost is not None:
                read_cost(response, expected_cost)
            digest.update(encode(response))
            with JsonLinesProcess(bot_command, "BOT", show_stderr, cwd=bot_cwd) as bot:
                while True:
                    turn_id = response["turn_id"]
                    reply = bot.request(response, startup_timeout if turn_id == 1 else timeout)
                    action = check_action(reply, turn_id)
                    response = sim.request({"op": "step", "turn_id": turn_id, "action": action},
                                           SIM_TIMEOUT)
                    if response.get("type") != "result":
                        check_turn(response, turn_id + 1)
                    else:
                        if expected_cost is not None:
                            read_cost(response, expected_cost)
                        case["result"] = result_summary(response)
                    actions.append(action)
                    digest.update(encode(response))
                    if "result" in case:
                        break
    except PracticeError as error:
        case["result"] = {"outcome": error.code, "beats": len(actions), "message": str(error)}
    case["public_sha256"] = digest.hexdigest()
    return case


def replay_case(sim_command, case, show_stderr):
    digest = hashlib.sha256()
    try:
        with JsonLinesProcess(sim_command, "SIM", show_stderr) as sim:
            actions = case["actions"]
            if not isinstance(actions, list) or any(action not in ACTIONS for action in actions):
                raise ValueError("invalid recorded action")
            response = sim.request(case["reset"], SIM_TIMEOUT)
            check_turn(response, 1)
            digest.update(encode(response))
            for turn_id, action in enumerate(actions, 1):
                check_turn(response, turn_id)
                response = sim.request({"op": "step", "turn_id": turn_id, "action": action},
                                       SIM_TIMEOUT)
                if response.get("type") != "result":
                    check_turn(response, turn_id + 1)
                digest.update(encode(response))

            if response.get("type") == "result":
                if result_summary(response) != case["result"]:
                    raise ValueError("final result differs")
                status = "MATCH"
            elif case["result"]["outcome"] in OUTCOMES:
                raise ValueError("recorded terminal result was not reached")
            else:
                status = "PREFIX_MATCH"
            if digest.hexdigest() != case["public_sha256"]:
                raise ValueError("public state digest differs")
            return status
    except (PracticeError, ValueError, KeyError, TypeError) as error:
        return f"MISMATCH ({error})"


def summarize(cases, roles):
    summary = {}
    for role in roles:
        selected = [case for case in cases if case["role"] == role]
        counts = Counter(case["result"]["outcome"] for case in selected)
        summary[role] = {"games": len(selected), "outcomes": dict(counts)}
    if roles == ("bot", "baseline"):
        counts = Counter(
            f"{bot['result']['outcome']}/{baseline['result']['outcome']}"
            for bot, baseline in zip(cases[::2], cases[1::2])
        )
        summary["pairs"] = dict(counts)
    return summary


def contest_score(level_wins, seeds, level_costs):
    """Calculate Plan A points once for the full batch and shared budget."""
    if type(seeds) is not int or seeds <= 0:
        raise ValueError("contest score requires a positive integer seed count")
    if set(level_wins) != set(CONTEST_LEVELS) or set(level_costs) != set(CONTEST_LEVELS):
        raise ValueError("contest score requires wins and costs for ringer, duet, relay")
    if any(type(wins) is not int or not 0 <= wins <= seeds for wins in level_wins.values()):
        raise ValueError("level wins must be integers between zero and seeds")
    if any(type(cost) is not int or cost < 0 for cost in level_costs.values()):
        raise ValueError("level costs must be nonnegative integers")
    total_cost = sum(level_costs.values())
    if total_cost > CONTEST_BUDGET:
        raise ValueError(f"contest cost exceeds budget {CONTEST_BUDGET}")

    wins = sum(level_wins.values())
    games = seeds * len(CONTEST_LEVELS)
    remaining_budget = CONTEST_BUDGET - total_cost
    weighted_wins = sum(level_wins[level] * weight for level, weight in CONTEST_LEVEL_WEIGHTS.items())
    weighted_games = seeds * sum(CONTEST_LEVEL_WEIGHTS.values())
    base_numerator = CONTEST_BASE_POINTS * weighted_wins
    bonus_numerator = remaining_budget * weighted_wins**2
    points_denominator = weighted_games**2
    points_numerator = base_numerator * weighted_games + bonus_numerator
    return {
        "scoring": "plan_a",
        "seeds": seeds,
        "wins": wins,
        "games": games,
        "win_rate": wins / games,
        "level_wins": level_wins,
        "level_win_rates": {level: level_wins[level] / seeds for level in CONTEST_LEVELS},
        "level_costs": level_costs,
        "total_cost": total_cost,
        "remaining_budget": remaining_budget,
        "minimum_level_wins": min(level_wins.values()),
        "weighted_wins": weighted_wins,
        "weighted_games": weighted_games,
        "weighted_win_rate": weighted_wins / weighted_games,
        "base_points": base_numerator / weighted_games,
        "savings_bonus": bonus_numerator / points_denominator,
        "points": points_numerator / points_denominator,
        "points_numerator": points_numerator,
        "points_denominator": points_denominator,
    }


def contest_rank_key(score):
    points = Fraction(score["points_numerator"], score["points_denominator"])
    return (-points, -score["wins"], -score["minimum_level_wins"])


def summarize_contest(cases, level_costs):
    levels = {level: summarize([case for case in cases if case["reset"]["level"] == level],
                               ("bot",))["bot"] for level in CONTEST_LEVELS}
    game_counts = {level["games"] for level in levels.values()}
    if len(game_counts) != 1:
        raise ValueError("inconsistent game counts across contest levels")
    level_wins = {level: levels[level]["outcomes"].get("WIN", 0) for level in CONTEST_LEVELS}
    return {"levels": levels, "score": contest_score(level_wins, game_counts.pop(), level_costs)}


def format_case(case):
    result = case["result"]
    text = (f"{case['role']} seed={case['reset']['seed']} {result['outcome']} "
            f"beats={result['beats']}")
    if "cost" in result:
        return f"{text} stage={result['stage']} cost={result['cost']}"
    return f"{text} ({result['message']})"


def read_object(path):
    return parse_object(Path(path).read_text(encoding="utf-8-sig"))


def default_record(kind="practice"):
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")
    return Path("runs") / f"{kind}-{stamp}.json"


def selected_seeds(args):
    seeds = args.seed or [1]
    if args.games is not None:
        if len(seeds) != 1:
            raise ValueError("--games accepts at most one --seed as its starting seed")
        end = seeds[0] + args.games
        if end > 2**64:
            raise ValueError("--games would exceed the unsigned 64-bit seed range")
        seeds = range(seeds[0], end)
    return seeds


def record_path(args, kind):
    out = args.out or default_record(kind)
    if out.exists():
        raise ValueError(f"record already exists: {out}")
    return out


def save_record(out, report):
    out.parent.mkdir(parents=True, exist_ok=True)
    with out.open("x", encoding="utf-8") as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
        stream.write("\n")
    print(json.dumps(report["summary"], sort_keys=True))
    print(f"Record: {out.resolve()}")
    return int(any(case["result"]["outcome"] not in OUTCOMES for case in report["cases"]))


def run(args, sim_command):
    if args.room and args.level != "lab":
        raise ValueError("--room is only supported with --level lab")
    if not args.baseline and (args.baseline_arg or args.baseline_loadout):
        raise ValueError("--baseline-arg and --baseline-loadout require --baseline")
    seeds = selected_seeds(args)
    loadout = read_object(args.loadout) if args.loadout else {}
    bot = command_for(args.bot, args.bot_arg)
    entrants = {"bot": (bot, loadout)}
    if args.baseline:
        baseline = command_for(args.baseline, args.baseline_arg)
        baseline_loadout = read_object(args.baseline_loadout) if args.baseline_loadout else loadout
        entrants["baseline"] = (baseline, baseline_loadout)
    reset = {"op": "reset", "level": args.level}
    if args.room:
        reset["room"] = read_object(args.room)
    if args.max_beats is not None:
        reset["max_beats"] = args.max_beats

    out = record_path(args, "practice")
    def run_seed(seed):
        games = []
        for role, (command, equipment) in entrants.items():
            case = run_case(sim_command, command, {**reset, "seed": seed, "loadout": equipment},
                            args.timeout_ms / 1000, args.startup_timeout_ms / 1000,
                            args.show_stderr)
            case["role"] = role
            games.append(case)
        return games

    cases = []
    with ThreadPoolExecutor(max_workers=args.jobs) as workers:
        for games in workers.map(run_seed, seeds):
            cases.extend(games)
            for case in games:
                print(format_case(case), flush=True)

    summary = summarize(cases, tuple(entrants))
    return save_record(out, {"version": REPORT_VERSION, "summary": summary, "cases": cases})


def file_sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def verify_files(fingerprints):
    for path, expected in fingerprints.items():
        if file_sha256(path) != expected:
            raise ValueError(f"frozen file changed: {path}")


def contest_costs(sim_command, resets, show_stderr):
    costs = {}
    with JsonLinesProcess(sim_command, "SIM", show_stderr) as sim:
        for reset in resets:
            level = reset["level"]
            try:
                response = sim.request(reset, SIM_TIMEOUT)
                check_turn(response, 1)
                costs[level] = read_cost(response)
            except PracticeError as error:
                raise PracticeError(error.code, f"{level}: {error}") from error
    return costs


def compile_submission(compiler, source, binary):
    compiler = Path(command_for(compiler)[0]).resolve()
    try:
        subprocess.run([sys.executable, str(KIT / "compile_bot.py"), "--compiler", str(compiler),
                        "--source", str(source), "--output", str(binary)],
                       cwd=source.parent, stdout=subprocess.PIPE, check=True)
    except subprocess.CalledProcessError as error:
        raise ValueError(f"bot.cpp compilation failed (exit {error.returncode})") from error


def contest(args, sim_command):
    seeds = selected_seeds(args)
    out = record_path(args, "contest")
    simulator = Path(sim_command[0]).resolve()
    with tempfile.TemporaryDirectory(prefix="duet-contest-") as temporary:
        directory = Path(temporary)
        source, loadout_path, binary = (directory / name for name in ("bot.cpp", "loadout.json", "bot.exe"))
        fingerprints = {simulator: file_sha256(simulator)}
        for path in (source, loadout_path):
            data = (args.submission / path.name).read_bytes()
            path.write_bytes(data)
            fingerprints[path] = hashlib.sha256(data).hexdigest()

        loadouts = read_object(loadout_path)
        if set(loadouts) != set(CONTEST_LEVELS):
            missing = sorted(set(CONTEST_LEVELS) - loadouts.keys())
            extra = sorted(loadouts.keys() - set(CONTEST_LEVELS))
            raise ValueError(f"loadout.json must contain exactly ringer, duet, relay; missing={missing}, extra={extra}")

        resets = {level: {"op": "reset", "level": level, "loadout": loadouts[level]}
                  for level in CONTEST_LEVELS}
        if args.max_beats is not None:
            for reset in resets.values():
                reset["max_beats"] = args.max_beats

        costs = contest_costs(sim_command, ({**reset, "seed": seeds[0]} for reset in resets.values()),
                              args.show_stderr)
        total = sum(costs.values())
        if total > CONTEST_BUDGET:
            detail = ", ".join(f"{level}={cost}" for level, cost in costs.items())
            raise ValueError(f"contest cost {total} exceeds budget {CONTEST_BUDGET} ({detail})")
        verify_files(fingerprints)
        compile_submission(args.compiler, source, binary)
        fingerprints[binary] = file_sha256(binary)
        verify_files(fingerprints)

        def run_seed(seed):
            games = []
            for level, reset in resets.items():
                verify_files(fingerprints)
                with tempfile.TemporaryDirectory(prefix="case-", dir=directory) as cwd:
                    case = run_case(sim_command, [str(binary)], {**reset, "seed": seed},
                                    args.timeout_ms / 1000, args.startup_timeout_ms / 1000,
                                    args.show_stderr, expected_cost=costs[level], bot_cwd=cwd)
                verify_files(fingerprints)
                case["role"] = "bot"
                games.append(case)
            return games

        cases = []
        with ThreadPoolExecutor(max_workers=args.jobs) as workers:
            for games in workers.map(run_seed, seeds):
                cases.extend(games)
                for case in games:
                    print(f"{case['reset']['level']} {format_case(case)}", flush=True)

        summary = summarize_contest(cases, costs)
        details = {"budget": CONTEST_BUDGET, "total_cost": total, "level_costs": costs,
                   "bot_source_sha256": fingerprints[source], "loadout_sha256": fingerprints[loadout_path],
                   "bot_binary_sha256": fingerprints[binary], "sim_sha256": fingerprints[simulator]}
        print(f"Contest cost: {total}/{CONTEST_BUDGET} ({', '.join(f'{level}={cost}' for level, cost in costs.items())})")
        score = summary["score"]
        print(f"Plan A score: {score['points']:.6g} ({score['base_points']:.6g} base + "
              f"{score['savings_bonus']:.6g} savings, {score['weighted_wins']}/{score['weighted_games']} weighted wins)")
        return save_record(out, {"version": REPORT_VERSION, "contest": details, "summary": summary, "cases": cases})


def replay(args, sim_command):
    report = read_object(args.record)
    if report.get("version") != REPORT_VERSION or not isinstance(report.get("cases"), list):
        raise ValueError("unsupported record format")
    if "contest" in report:
        contest_info = report["contest"]
        if not isinstance(contest_info, dict) or not isinstance(contest_info.get("sim_sha256"), str):
            raise ValueError("contest record is missing a simulator fingerprint")
        if file_sha256(Path(sim_command[0])) != contest_info["sim_sha256"]:
            print("MISMATCH (simulator fingerprint differs)")
            return 1
    cases = report["cases"]
    if args.case is not None and args.case > len(cases):
        raise ValueError(f"record contains only {len(cases)} cases")
    results = []
    for index, case in enumerate(cases, 1):
        if args.case is not None and index != args.case:
            continue
        status = replay_case(sim_command, case, args.show_stderr)
        print(f"case {index}: {status}")
        results.append(status)
    return int(not results or any(status.startswith("MISMATCH") for status in results))


def positive_int(argument):
    result = int(argument)
    if result <= 0:
        raise argparse.ArgumentTypeError("expected a positive integer")
    return result


def seed_number(argument):
    result = int(argument)
    if not 0 <= result < 2**64:
        raise argparse.ArgumentTypeError("expected an unsigned 64-bit seed")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)
    run_parser = subparsers.add_parser("run", help="play or compare bots on explicit seeds")
    run_parser.add_argument("--level", choices=LEVELS, required=True)
    run_parser.add_argument("--bot", required=True, help="bot executable or interpreter")
    run_parser.add_argument("--bot-arg", action="append", default=[], help="repeat for each argument")
    run_parser.add_argument("--baseline", help="optional executable for the comparison")
    run_parser.add_argument("--baseline-arg", action="append", default=[])
    run_parser.add_argument("--room", type=Path)
    run_parser.add_argument("--loadout", type=Path,
                            help="loadout JSON; see item levels in equipment.json")
    run_parser.add_argument("--baseline-loadout", type=Path,
                            help="baseline loadout JSON; defaults to --loadout")
    run_parser.set_defaults(handler=run)
    contest_parser = subparsers.add_parser(
        "contest", help="compile one submission and score all three levels with Plan A",
        description="Play every seed on all three levels with a shared 2000-gold budget.",
        epilog="Plan A scores the full batch once as 4000*P + (2000-C)*P^2. C is the total loadout cost. "
               "P is the weighted win rate, with ringer and duet counting once and relay twice.",
    )
    contest_parser.add_argument("--submission", type=Path, default=KIT / "submission",
                                help="directory with bot.cpp and loadout.json")
    contest_parser.add_argument("--compiler", default="g++", help="path or name of a C++20 g++ compiler")
    contest_parser.set_defaults(handler=contest)
    for subparser in (run_parser, contest_parser):
        subparser.add_argument("--seed", type=seed_number, action="append", help="repeat for each seed")
        subparser.add_argument("--games", type=positive_int, help="number of consecutive seeds")
        subparser.add_argument("--jobs", type=positive_int, default=1, help="parallel seeds to run")
        subparser.add_argument("--max-beats", type=positive_int)
        subparser.add_argument("--timeout-ms", type=positive_int, default=500)
        subparser.add_argument("--startup-timeout-ms", type=positive_int, default=2000)
        subparser.add_argument("--out", type=Path, help="new path for the practice record")
    replay_parser = subparsers.add_parser("replay", help="verify public states by replaying actions")
    replay_parser.add_argument("record", type=Path)
    replay_parser.add_argument("--case", type=positive_int, help="replay one case by 1-based index")
    replay_parser.set_defaults(handler=replay)
    for subparser in (run_parser, contest_parser, replay_parser):
        subparser.add_argument("--sim", default=KIT / "boss_sim.exe")
        subparser.add_argument("--show-stderr", action="store_true")
    args = parser.parse_args()
    try:
        return args.handler(args, command_for(args.sim))
    except PracticeError as error:
        parser.exit(1, f"Practice failed: {error.code} ({error})\n")
    except (ValueError, OSError) as error:
        parser.exit(1, f"Practice failed: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
