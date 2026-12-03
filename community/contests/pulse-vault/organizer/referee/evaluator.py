"""Compile C++ submissions and evaluate them with private tournament layouts."""

from __future__ import annotations

from concurrent.futures import ProcessPoolExecutor, as_completed
from contextlib import contextmanager
from dataclasses import dataclass
import json
import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
from time import monotonic

from engine import Player, Simulator, TurnDecision
from engine.config import GameReason
from engine.protocol import BotProcess
from referee.dungeon_gen import generate_dungeon
from referee.map_verifier import verify_dungeon

SEED_FILE = Path(__file__).with_name("hidden_seeds.json")
SOURCE_SUFFIXES = {".cpp", ".cc", ".cxx"}
HEADER_SUFFIXES = {".h", ".hh", ".hpp", ".hxx", ".ipp", ".inl", ".inc"}
COMPILE_TIMEOUT_S = 90
GAME_WATCHDOG_S = 120


@dataclass(frozen=True)
class Submission:
    name: str
    source: Path


class CompileError(Exception):
    """A particular submission failed to compile."""


def load_seeds(*, include_reserve: bool = False) -> tuple[int, ...]:
    manifest = json.loads(SEED_FILE.read_text(encoding="utf-8"))
    official, reserve = manifest["official"], manifest["reserve"]
    all_seeds = official + reserve
    if (len(official) != 20 or len(reserve) != 10 or any(type(seed) is not int for seed in all_seeds)
            or len(set(all_seeds)) != 30):
        raise ValueError("invalid tournament seed manifest")
    for seed in all_seeds:
        errors = verify_dungeon(generate_dungeon(seed))
        if errors:
            raise ValueError(f"seed {seed} failed verification: {', '.join(errors)}")
    return tuple(all_seeds if include_reserve else official)


def compile_submission(submission: Submission, build: Path, compiler: str = "g++") -> Path:
    executable = shutil.which(compiler)
    if executable is None:
        raise FileNotFoundError(f"C++ compiler not found: {compiler}")
    source = submission.source
    build.mkdir(parents=True)
    if source.is_symlink() or not source.exists():
        raise CompileError(f"invalid source: {source}")
    if source.is_file():
        source_paths = [source]
        source_parent = source.parent
    else:
        source_paths = sorted(source.rglob("*"))
        source_parent = source
    units = []
    for path in source_paths:
        if path.suffix.lower() not in SOURCE_SUFFIXES | HEADER_SUFFIXES:
            continue
        if path.is_symlink():
            raise CompileError(f"symlink in submission: {path.name}")
        if not path.is_file():
            continue
        relative = path.relative_to(source_parent)
        if any(part.startswith(".") for part in relative.parts):
            continue
        copied = build / relative
        copied.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, copied)
        if path.suffix.lower() in SOURCE_SUFFIXES:
            units.append(str(copied))
    if not units:
        raise CompileError("no C++ translation units")
    target = build / ("entry.exe" if os.name == "nt" else "entry")
    with TemporaryDirectory(prefix="pulse-compile-") as work:
        log = Path(work) / "compiler.log"
        flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
        try:
            with log.open("wb") as output:
                result = subprocess.run([executable, "-O2", "-std=c++20", *units, "-o", str(target)],
                                        cwd=work, stdout=output, stderr=subprocess.STDOUT,
                                        timeout=COMPILE_TIMEOUT_S, creationflags=flags, check=False)
        except subprocess.TimeoutExpired as error:
            raise CompileError(f"compilation exceeded {COMPILE_TIMEOUT_S} seconds") from error
        if result.returncode != 0:
            with log.open("rb") as output:
                diagnostic = output.read(8192).decode(errors="replace")
            raise CompileError(diagnostic.strip() or f"compiler exited {result.returncode}")
    return target


@contextmanager
def _noninteractive_launch():
    if os.name != "nt":
        yield
        return
    # A native crash must terminate the Bot, including on an interactive host.
    # Windows children inherit the process-wide error mode at creation.
    from ctypes import windll

    kernel = windll.kernel32
    sem_failcriticalerrors = 0x0001
    sem_nogpfaulterrorbox = 0x0002
    sem_noopenfileerrorbox = 0x8000
    inherited_flags = kernel.GetErrorMode() | sem_failcriticalerrors | sem_nogpfaulterrorbox | sem_noopenfileerrorbox
    previous = kernel.SetErrorMode(inherited_flags)
    try:
        yield
    finally:
        kernel.SetErrorMode(previous)



def evaluate_game(bot_name: str, executable: Path, seed: int, replay_path: Path, *,
                  starting_max_hp: int | None = None) -> dict:
    """Run a fresh process and persist a replay, using arena HP by default."""
    depths = generate_dungeon(seed)
    player = None if starting_max_hp is None else Player(*depths[0].spawn, max_hp=starting_max_hp)
    game = Simulator(depths, mode="vault", seed=seed, bot_name=bot_name, player=player)
    return evaluate_simulator(game, executable, replay_path)


def evaluate_simulator(game: Simulator, executable: Path, replay_path: Path) -> dict:
    """Run an initialized game with the shared C++ bot process and persistence."""
    with TemporaryDirectory(prefix="pulse-game-") as work:
        try:
            with _noninteractive_launch():
                bot = BotProcess([executable.resolve()], cwd=work)
        except OSError:
            game.step(TurnDecision(terminal_reason=GameReason.BOT_CRASH))
        else:
            with bot:
                deadline = monotonic() + GAME_WATCHDOG_S
                while not game.done:
                    if monotonic() >= deadline:
                        # This limit concerns the whole evaluator, rather than a game rule.
                        raise RuntimeError(f"game watchdog exceeded for {game.bot_name!r}, seed {game.seed}")
                    game.step(bot.decide(game.observe()))
                bot.finish(game.game_over())
    replay_path.parent.mkdir(parents=True, exist_ok=True)
    replay = game.replay()
    temporary = replay_path.with_suffix(".tmp")
    try:
        with temporary.open("w", encoding="utf-8", newline="\n") as output:
            json.dump(replay, output, ensure_ascii=False, allow_nan=False, separators=(",", ":"), sort_keys=True)
            output.write("\n")
        temporary.replace(replay_path)
    finally:
        temporary.unlink(missing_ok=True)
    return replay["meta"]


def evaluate_tournament(
    submissions: list[Submission], seeds: tuple[int, ...], output: Path, *, jobs: int, compiler: str = "g++"
) -> list[dict]:
    """Compile each entry once and schedule every eligible bot on the same seed list."""
    if not submissions or not seeds or jobs < 1:
        raise ValueError("submissions, seeds, and a positive job count are required")
    if len({entry.name.casefold() for entry in submissions}) != len(submissions):
        raise ValueError("submission names must be unique ignoring case")
    if len(set(seeds)) != len(seeds):
        raise ValueError("evaluation seeds must be unique")
    output = output.resolve()
    rows = []
    with TemporaryDirectory(prefix="pulse-builds-") as work:
        games = []
        for index, submission in enumerate(submissions):
            name = submission.name
            row = {"bot_name": name, "compile_error": None, "games": []}
            rows.append(row)
            try:
                entry = compile_submission(submission, Path(work) / f"bot-{index + 1:03}", compiler)
            except CompileError as error:
                row["compile_error"] = str(error)
                continue
            for seed in seeds:
                relative = Path("replays") / f"bot-{index + 1:03}" / f"{seed}.replay.json"
                games.append((index, name, entry, seed, relative))

        def record(index: int, relative: Path, metadata: dict) -> None:
            rows[index]["games"].append({**metadata, "replay": relative.as_posix()})

        if games and jobs > 1:
            with ProcessPoolExecutor(max_workers=min(jobs, len(games))) as pool:
                waiting = {
                    pool.submit(evaluate_game, name, entry, seed, output / relative): (index, relative)
                    for index, name, entry, seed, relative in games
                }
                for completed in as_completed(waiting):
                    index, relative = waiting[completed]
                    record(index, relative, completed.result())
        else:
            for index, name, entry, seed, relative in games:
                record(index, relative, evaluate_game(name, entry, seed, output / relative))
    seed_order = {seed: index for index, seed in enumerate(seeds)}
    for row in rows:
        row["games"].sort(key=lambda game: seed_order[game["seed"]])
    return rows
