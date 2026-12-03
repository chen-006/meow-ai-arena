"""UTF-8 NDJSON transport with a single monotonic deadline per decision."""

from __future__ import annotations

from collections.abc import Sequence
from dataclasses import dataclass
import json
import os
from pathlib import Path
from queue import Empty, Full, Queue
import subprocess
from threading import Event, Thread
from time import monotonic, monotonic_ns

from .config import BOT_ACTIONS, FIRST_TURN_MS, TURN_MS, Action, GameReason
from .models import TurnDecision
from .simulator import Simulator


@dataclass(frozen=True)
class _Line:
    received_ns: int
    data: bytes | None  # None signals an EOF or a broken pipe.


def _invalid_constant(value: str):
    raise ValueError(f"invalid JSON constant {value}")


def _parse_reply(line: bytes, turn_id: int) -> Action | None:
    """Return None only for a well-identified obsolete reply."""
    try:
        value = json.loads(line.decode("utf-8"), parse_constant=_invalid_constant)
    except (ValueError, RecursionError):
        return Action.MISS_BEAT
    if not isinstance(value, dict) or type(value.get("turn_id")) is not int:
        return Action.MISS_BEAT
    if value["turn_id"] < turn_id:
        return None
    if value["turn_id"] > turn_id or not isinstance(value.get("action"), str):
        return Action.MISS_BEAT
    return Action(value["action"]) if value["action"] in BOT_ACTIONS else Action.MISS_BEAT


def _message(value: dict) -> bytes:
    return json.dumps(value, ensure_ascii=False, allow_nan=False, separators=(",", ":")).encode("utf-8") + b"\n"


class BotProcess:
    """Own one executable with independent pipe workers.

    The synchronous caller never blocks on a pipe. Each worker owns its end
    of the pipe until exit. The stdout queue applies backpressure to a process
    which emits more than the caller is consuming.
    """

    def __init__(self, command: Sequence[str | Path], *, cwd: str | Path | None = None):
        if isinstance(command, (str, bytes)) or not command:
            raise ValueError("command must be a nonempty argv sequence")
        self._process = subprocess.Popen(
            [os.fspath(part) for part in command],
            cwd=cwd,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            bufsize=0,
            creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0,
        )
        self._outgoing: Queue[bytes | None] = Queue()
        self._incoming: Queue[_Line] = Queue(maxsize=128)
        self._deferred_line: _Line | None = None
        self._stop = Event()
        self._write_failed = Event()
        self._stdin_closed = Event()
        self._finished = False
        self._workers = (
            Thread(target=self._read_stdout, name="pulse-vault-bot-stdout", daemon=True),
            Thread(target=self._write_stdin, name="pulse-vault-bot-stdin", daemon=True),
        )
        for worker in self._workers:
            worker.start()

    def __enter__(self) -> BotProcess:
        return self

    def __exit__(self, exc_type, exc, traceback) -> None:
        self.close()

    def _publish(self, line: _Line) -> None:
        while not self._stop.is_set():
            try:
                self._incoming.put(line, timeout=0.01)
                return
            except Full:
                pass

    def _read_stdout(self) -> None:
        with self._process.stdout as pipe:
            pending = bytearray()
            try:
                while not self._stop.is_set():
                    chunk = os.read(pipe.fileno(), 8192)
                    if not chunk:
                        break
                    arrived = monotonic_ns()
                    parts = chunk.split(b"\n")
                    for part in parts[:-1]:
                        pending.extend(part)
                        self._publish(_Line(arrived, bytes(pending)))
                        pending.clear()
                    pending.extend(parts[-1])
            except OSError:
                pass
            self._publish(_Line(monotonic_ns(), None))

    def _write_stdin(self) -> None:
        try:
            with self._process.stdin as pipe:
                while not self._stop.is_set():
                    data = self._outgoing.get()
                    if data is None:
                        break
                    remaining = memoryview(data)
                    while remaining:
                        written = os.write(pipe.fileno(), remaining)
                        if written == 0:
                            raise BrokenPipeError
                        remaining = remaining[written:]
        except OSError:
            # Stdout can still contain a legal reply even if a bot has closed
            # stdin. Let the reader preserve its line ordering.
            self._write_failed.set()
        finally:
            self._stdin_closed.set()

    def _process_end(self, start_ns: int, observed_ns: int) -> TurnDecision:
        try:
            code = self._process.wait(timeout=0.005)
        except subprocess.TimeoutExpired:
            code = None
        reason = GameReason.BOT_CRASH if code not in (None, 0) else GameReason.BOT_EOF
        return TurnDecision(think_ms=max(0, observed_ns - start_ns) / 1_000_000, terminal_reason=reason)

    def decide(self, observation: dict) -> TurnDecision:
        if self._finished or self._stop.is_set():
            raise RuntimeError("bot input is closed")
        turn_id = observation["turn_id"]
        budget_ms = FIRST_TURN_MS if turn_id == 0 else TURN_MS
        payload = _message(observation)
        started = monotonic_ns()
        deadline = started + budget_ms * 1_000_000
        self._outgoing.put_nowait(payload)
        while True:
            remaining_ns = deadline - monotonic_ns()
            if remaining_ns <= 0:
                break
            if self._deferred_line is not None:
                line, self._deferred_line = self._deferred_line, None
            else:
                try:
                    line = self._incoming.get_nowait()
                except Empty:
                    if self._write_failed.is_set():
                        return self._process_end(started, monotonic_ns())
                    try:
                        # Brief polling also detects stdin failure with stdout open.
                        line = self._incoming.get(timeout=min(remaining_ns / 1_000_000_000, 0.005))
                    except Empty:
                        continue
            if line.received_ns > deadline:
                self._deferred_line = line
                break
            if line.data is None:
                return self._process_end(started, line.received_ns)
            action = _parse_reply(line.data, turn_id)
            if action is not None:
                return TurnDecision(action, max(0, line.received_ns - started) / 1_000_000)
        return TurnDecision(think_ms=(monotonic_ns() - started) / 1_000_000, timed_out=True)

    def finish(self, game_over: dict) -> None:
        """Queue the final line and EOF, with a bounded wait for delivery."""
        if self._finished or self._stop.is_set():
            return
        self._finished = True
        self._outgoing.put_nowait(_message(game_over))
        self._outgoing.put_nowait(None)
        deadline = monotonic() + 0.1
        if self._stdin_closed.wait(timeout=0.1):
            try:
                self._process.wait(timeout=max(0, deadline - monotonic()))
            except subprocess.TimeoutExpired:
                pass

    def close(self) -> None:
        if self._stop.is_set():
            return
        self._stop.set()
        self._outgoing.put_nowait(None)
        if self._process.poll() is None:
            try:
                self._process.kill()
            except ProcessLookupError:
                pass
        try:
            self._process.wait(timeout=0.5)
        except subprocess.TimeoutExpired:
            pass
        for worker in self._workers:
            worker.join(timeout=0.05)


def run_bot(game: Simulator, command: Sequence[str | Path], *, cwd: str | Path | None = None) -> dict:
    """Run a game to completion with a real process and return its replay."""
    if game.done:
        raise ValueError("game is already over")
    try:
        bot = BotProcess(command, cwd=cwd)
    except OSError:
        game.step(TurnDecision(terminal_reason=GameReason.BOT_CRASH))
    else:
        with bot:
            while not game.done:
                game.step(bot.decide(game.observe()))
            bot.finish(game.game_over())
    return game.replay()
