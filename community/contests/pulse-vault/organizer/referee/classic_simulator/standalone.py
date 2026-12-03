"""Classic JSONL player transport and deterministic action-tape replay."""

from __future__ import annotations

from collections.abc import Iterable, Sequence
from itertools import chain, pairwise
import json
from pathlib import Path
from queue import Empty
from time import monotonic_ns

from engine.protocol import BotProcess, _invalid_constant, _message

from .native_simulator import ACTIONS, DAGGER_THROW_RULE, GRAB_HAZARD_RULE, NATIVE_REPLAY_SCHEMA, NativeClassicSimulator
from .player_view import PLAYER_OBSERVATION_VERSIONS


def parse_action(line: bytes, turn_id: int) -> str | None:
    """Classify a reply; return None only for obsolete turn IDs."""
    try:
        row = json.loads(line.decode("utf-8"), parse_constant=_invalid_constant)
    except (ValueError, RecursionError):
        return "MISS_BEAT"
    if not isinstance(row, dict) or type(row.get("turn_id")) is not int:
        return "MISS_BEAT"
    if row["turn_id"] < turn_id:
        return None
    action = row.get("action")
    if row["turn_id"] > turn_id or not isinstance(action, str) or action not in ACTIONS:
        return "MISS_BEAT"
    return action


class ClassicBotProcess(BotProcess):
    def classic_decide(self, observation: dict, seconds: float) -> tuple[str | None, str | None]:
        started = monotonic_ns()
        deadline = started + int(seconds * 1_000_000_000)
        self._outgoing.put_nowait(_message(observation))
        while (remaining := (deadline - monotonic_ns()) / 1_000_000_000) > 0:
            try:
                line = self._incoming.get(timeout=min(0.05, remaining))
            except Empty:
                if self._write_failed.is_set():
                    return None, str(self._process_end(started, monotonic_ns()).terminal_reason)
                continue
            if line.received_ns > deadline:
                break
            if line.data is None:
                return None, str(self._process_end(started, line.received_ns).terminal_reason)
            action = parse_action(line.data, observation["turn_id"])
            if action is not None:
                return action, None
        return None, "BOT_IO_TIMEOUT"


def run_native_bot(game: NativeClassicSimulator, command: Sequence[str], *, timeout: float = 15.0) -> None:
    if not 0 < timeout <= 3600:
        raise ValueError("Bot I/O timeout must be greater than 0 and at most 3600 seconds")
    try:
        bot = ClassicBotProcess(command)
    except OSError:
        game.finish("BOT_CRASH")
        return
    with bot:
        while not game.done:
            action, reason = bot.classic_decide(game.observe_player(), timeout)
            if reason is not None:
                game.finish(reason)
            else:
                game.step(action)
        bot.finish(game.player_game_over())


def drive_jsonl(game: NativeClassicSimulator, incoming, outgoing) -> None:
    def send(payload: dict) -> None:
        outgoing.write(_message(payload))
        outgoing.flush()

    while not game.done:
        send(game.observe_player())
        for line in incoming:
            action = parse_action(line, game.turn_id)
            if action is not None:
                game.step(action)
                break
        else:
            game.finish("INPUT_EOF")
    send(game.player_game_over())


def _tape_rows(path: Path) -> Iterable[dict]:
    with path.open(encoding="utf-8-sig") as stream:
        for line_number, line in enumerate(stream, 1):
            if not line.strip():
                continue
            try:
                entry = json.loads(line, parse_constant=_invalid_constant)
            except ValueError as error:
                raise ValueError(f"{path} line {line_number}: {error}") from error
            if not isinstance(entry, dict):
                raise ValueError(f"{path} line {line_number}: expected a JSON object")
            yield entry


def play_action_tape(game: NativeClassicSimulator, path: Path) -> None:
    for entry, following in pairwise(chain(_tape_rows(path), (None,))):
        if game.done:
            break
        if type(entry.get("turn_id")) is not int or entry["turn_id"] != game.turn_id:
            raise ValueError(f"{path}: expected turn_id {game.turn_id}")
        if entry.get("type") == "game_over":
            game.finish(entry.get("reason"))
            continue
        action = entry.get("action")
        if not isinstance(action, str) or action not in ACTIONS:
            raise ValueError(f"{path}: invalid action for turn {game.turn_id}")
        game.step(action, hold_stairs=entry.get("hold_stairs", False),
                  hold_descent=_hold_descent(entry, following))
    if not game.done:
        game.finish("INPUT_EOF")


def _hold_descent(entry: dict, following: dict | None) -> bool:
    # Original capture clocks schedule inputs without using their resulting states.
    if "floor" not in entry and "native_turn" not in entry:
        return entry.get("hold_descent", False)
    floor, native_turn = entry.get("floor"), entry.get("native_turn")
    if type(floor) is not int or floor < 1 or type(native_turn) is not int or native_turn < 0:
        raise ValueError("action tape requires an integer floor and native_turn for each scheduled input")
    if "hold_stairs" in entry or "hold_descent" in entry:
        raise ValueError("action tape floor and native_turn already specify the descent boundary")
    if following is None or following.get("type") == "game_over":
        return False
    next_floor, next_turn = following.get("floor"), following.get("native_turn")
    if (type(next_floor) is not int or type(next_turn) is not int or next_turn < 0
            or next_floor not in (floor, floor + 1) or (next_floor == floor and next_turn <= native_turn)):
        raise ValueError("action tape must advance native_turn on the same floor or start the next floor")
    return next_floor == floor


def write_action_tape(game: NativeClassicSimulator, path: Path) -> None:
    replay = game.replay()
    with path.open("wb") as stream:
        for depth in replay["depths"]:
            for frame in depth["frames"]:
                row = {"turn_id": frame["turn_id"], "action": frame["action"]}
                for field in ("hold_stairs", "hold_descent"):
                    if frame.get(field):
                        row[field] = True
                stream.write(_message(row))
        if replay["meta"]["reason"] in {"INPUT_EOF", "BOT_EOF", "BOT_CRASH", "BOT_IO_TIMEOUT"}:
            stream.write(_message({"type": "game_over", "turn_id": game.turn_id, "reason": game.reason}))


def verify_replay(game: NativeClassicSimulator, path: Path) -> None:
    recorded = json.loads(path.read_bytes(), parse_constant=_invalid_constant)
    if recorded.get("schema_version") != NATIVE_REPLAY_SCHEMA:
        raise ValueError(f"{path}: expected {NATIVE_REPLAY_SCHEMA}")
    meta = recorded["meta"]
    if game.source_hash != meta["source_hash"]:
        raise ValueError(f"{path}: replay source hash differs from the supplied map and opening")
    if meta["allow_unverified"] != game.allow_unverified:
        raise ValueError(f"{path}: replay exploration setting differs from the requested run")
    game.bot_name = meta["bot_name"]
    legacy_replay = "player_game_over" not in recorded
    if ("player_observation_version" in meta
            and meta["player_observation_version"] not in PLAYER_OBSERVATION_VERSIONS):
        raise ValueError(f"{path}: unknown player observation version {meta['player_observation_version']!r}")
    game._use_replay_player_observation_version(meta.get("player_observation_version"))
    trap_blast_rule = meta.get("trap_blast_rule")
    if trap_blast_rule not in (None, "retain"):
        raise ValueError(f"{path}: unknown replay trap blast rule {trap_blast_rule!r}")
    dagger_throw_rule = meta.get("dagger_throw_rule")
    if "dagger_throw_rule" in meta and dagger_throw_rule != DAGGER_THROW_RULE:
        raise ValueError(f"{path}: unknown replay dagger throw rule {dagger_throw_rule!r}")
    current_dagger_rule = dagger_throw_rule == DAGGER_THROW_RULE
    if getattr(game, "rules_version", None) is not None and game._dagger_throw_rule != current_dagger_rule:
        raise ValueError(f"{path}: dagger throw rule differs from the Arena rules version")
    game._dagger_throw_rule = current_dagger_rule
    grab_hazard_rule = meta.get("grab_hazard_rule")
    if "grab_hazard_rule" in meta and grab_hazard_rule != GRAB_HAZARD_RULE:
        raise ValueError(f"{path}: unknown replay grab hazard rule {grab_hazard_rule!r}")
    grab_hazard_cover = grab_hazard_rule == GRAB_HAZARD_RULE
    if getattr(game, "rules_version", None) is not None and game._grab_hazard_cover != grab_hazard_cover:
        raise ValueError(f"{path}: grab hazard rule differs from the Arena rules version")
    game._grab_hazard_cover = grab_hazard_cover
    # Re-exports of old action tapes retain the rule used to verify their state hashes.
    game._legacy_blast_traps = legacy_replay or trap_blast_rule == "retain"
    for index, depth in enumerate(recorded["depths"]):
        if game.done or game.depth.depth != depth["depth"]:
            raise ValueError(f"{path}: wrong floor at replay index {index}")
        for frame in depth["frames"]:
            if game.done or frame["turn_id"] != game.turn_id:
                raise ValueError(f"{path}: unexpected turn {frame['turn_id']}")
            result = game.step(frame["action"], hold_stairs=frame.get("hold_stairs", False),
                               hold_descent=frame.get("hold_descent", False))
            if result["state_hash"] != frame["state_hash"]:
                raise ValueError(f"{path}: state hash diverged on turn {frame['turn_id']}")
            if _canonical(result["observation"]) != _canonical(frame["observation"]):
                raise ValueError(f"{path}: observation diverged on turn {frame['turn_id']}")
            if legacy_replay:
                result.pop("player_observation")
                result.pop("player_view")
            if _canonical(result) != _canonical(frame):
                raise ValueError(f"{path}: replay frame diverged on turn {frame['turn_id']}")
    if not game.done:
        game.finish(meta["reason"])
    replay = game.replay()
    if legacy_replay:
        replay.pop("player_game_over")
        replay["meta"].pop("trap_blast_rule")
        for depth in replay["depths"]:
            depth.pop("player_observation")
            for frame in depth["frames"]:
                frame.pop("player_observation")
                frame.pop("player_view")
    if _canonical(replay) != _canonical(recorded):
        raise ValueError(f"{path}: replay envelope or final state diverged")


def _canonical(value: dict) -> bytes:
    return json.dumps(value, ensure_ascii=False, allow_nan=False, sort_keys=True, separators=(",", ":")).encode()
