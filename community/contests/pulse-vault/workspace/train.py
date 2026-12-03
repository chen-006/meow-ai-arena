"""Run the Pulse Vault drills and practice floors."""

from collections import deque
from contextlib import suppress
from copy import deepcopy
import argparse
import json
from pathlib import Path
from queue import Empty, Queue
import subprocess
from threading import Thread
from time import monotonic

from practice_rules.config import Direction
from practice_rules.equipment import equipment
from practice_rules.native_simulator import DAGGER_THROW_RULE
from practice_rules.world import WALKABLE, dagger_throw_cells

TURN_SCHEMA = "classic-player-turn/v1"
REPLAY_SCHEMA = "classic-training-replay/v1"
PRACTICE_RULES_VERSION = "zero-damage-fists/v1"
COURSE_PRACTICE_RULES_VERSION = "mixed-penalty-room/v2"
SHARED_PRACTICE_RULES_VERSION = "shared-rules/v5"
WATER_SHARED_PRACTICE_RULES_VERSION = "shared-rules/v4"
DRY_SHARED_PRACTICE_RULES_VERSION = "shared-rules/v3"
LEGACY_SHARED_PRACTICE_RULES_VERSION = "shared-rules/v2"
CUE_PRACTICE_RULES_VERSION = "diagonal-and-bounce/v1"
MOVES = {"UP": (0, -1), "DOWN": (0, 1), "LEFT": (-1, 0), "RIGHT": (1, 0)}
ACTIONS = {"WAIT", "MISS_BEAT", "RELOAD", "PREPARE_THROW", "USE_BOMB", "USE_FOOD", "USE_STAIRS",
           *(f"{verb}_{direction}" for verb in ("MOVE", "THROW") for direction in MOVES)}
SHORTCUTS = {"w": "MOVE_UP", "s": "MOVE_DOWN", "a": "MOVE_LEFT", "d": "MOVE_RIGHT", "p": "PREPARE_THROW",
             ".": "WAIT", "e": "USE_STAIRS"}
TUTORIALS = {"contact": "单怪和掉金", "market": "普通商店", "throw": "投矛与拾回武器"}
FLOORS = {"floor-a": "练习 1-1 · A", "floor-b": "练习 1-1 · B", "floor-c": "练习 1-1 · C"}
SCENARIOS = {**TUTORIALS, "trapdoor": "活板门与坠落中的敌人", "cues": "斜向近战与弹板",
             **FLOORS, "course": "三层串联练习"}
TRANSPORT_ENDINGS = {"INPUT_EOF", "BOT_EOF", "BOT_CRASH", "BOT_IO_TIMEOUT"}
DAGGER = {"kind": "WEAPON", "weapon": "SHORT_BLADE", "item": "WeaponDagger"}
SPEAR = {"kind": "WEAPON", "weapon": "PIKE", "item": "WeaponSpear"}
DAGGER_WEAPONS = {"SHORT_BLADE", "HEAVY_BLADE"}
THROWABLE_WEAPONS = {*DAGGER_WEAPONS, "PIKE"}


def point(pos):
    return {"x": pos[0], "y": pos[1]}


def shift(pos, direction, distance=1):
    dx, dy = MOVES[direction]
    return pos[0] + dx * distance, pos[1] + dy * distance


def ordered(positions):
    return sorted(positions, key=lambda pos: (pos[1], pos[0]))


def wire(payload):
    return json.dumps(payload, ensure_ascii=False, separators=(",", ":")) + "\n"


def invalid_constant(value):
    raise ValueError(f"invalid JSON constant {value}")


class Lesson:
    fists_can_attack = False
    _dagger_throw_rule = True

    def __init__(self, name):
        self.name = name
        self.position = (0, 0)
        self.turn_id = 0
        self.reason = None
        self.exit_reason = None
        self.streak = 0
        self.events = []
        self.known = {}
        self.player = {"hp": 6, "max_hp": 6, "facing": "RIGHT", "weapon": "SHORT_BLADE",
                       "weapon_item": "WeaponDagger", "shovel": "ShovelBasic", "armor": None, "food": None,
                       "foods": 0, "bombs": 1, "coins": 0, "multiplier": 1, "in_water": False,
                       "invulnerable": False, "throw_prepared": False, "grabbed": False}
        end = 5 if name == "throw" else 4
        self.tiles = {(x, y): "." for x in range(end + 1) for y in (0, 1)}
        self.tiles[(end, 0)] = ">"
        self.tiles.update({(x, y): "#" for x in range(-1, end + 2) for y in (-1, 2)})
        self.tiles.update({(x, y): "#" for x in (-1, end + 1) for y in (0, 1)})
        self.enemies = {(2, 0): 1} if name != "market" else {}
        self.items = {(1, 0): [{"kind": "COINS", "amount": 130}]} if name == "market" else {}
        self.stock = {(2, 0): {"drop": SPEAR, "price": 100, "currency": "gold"}} if name == "market" else {}
        self.bombs = {}
        if name == "throw":
            self.player.update(weapon=SPEAR["weapon"], weapon_item=SPEAR["item"])

    def _visible(self):
        x, y = self.position
        return {pos for pos in self.tiles if abs(x - pos[0]) + abs(y - pos[1]) <= 3}

    def observe(self):
        visible = self._visible()
        self.known.update((pos, self.tiles[pos]) for pos in visible)
        sub = lambda positions: ordered(visible.intersection(positions))
        items = []
        for pos in sub(self.items):
            for drop in self.items[pos]:
                item = dict(drop)
                if item["kind"] == "COINS" and item["amount"] < 11:
                    item.pop("amount")
                items.append({**point(pos), **item})
        return {
            "type": "turn", "schema_version": TURN_SCHEMA, "mode": "classic-local", "coordinate_basis": "floor-spawn",
            "turn_id": self.turn_id, "depth": 1, "beat": self.turn_id + 1, "max_beats": 40,
            "beatmap_index": self.turn_id, "descending": False, "tempo": 1,
            "player": {**point(self.position), **self.player},
            "tiles": [{**point(pos), "tile": self.known[pos]} for pos in ordered(self.known)],
            "visible": [list(pos) for pos in ordered(visible)],
            "minimap": [{**point(pos), "kind": {"#": "LEVEL_BORDER", ">": "STAIRS"}.get(self.known[pos], "FLOOR"),
                         "visibility": "visible" if pos in visible else "remembered"} for pos in ordered(self.known)],
            "enemies": [{**point(pos), "type": "Slime"} for pos in sub(self.enemies)],
            "chests": [], "silhouettes": [], "traps": [], "objects": [], "ground_items": items,
            "shop_stock": [{**point(pos), **self.stock[pos]} for pos in sub(self.stock)],
            "active_bombs": [point(pos) for pos in sub(self.bombs)], "last_events": deepcopy(self.events),
        }

    def emit(self, kind, pos, **fields):
        self.events.append({"kind": kind, **point(pos), **fields})

    def _miss(self):
        self.player["multiplier"] = 1
        self.streak = 0
        self.emit("MISS_BEAT", self.position)

    def _strike(self, pos, *, report=True):
        del self.enemies[pos]
        self.items.setdefault(pos, []).append({"kind": "COINS", "amount": self.player["multiplier"]})
        self.streak += 1
        self.player["multiplier"] = 2 if self.streak < 5 else 3
        if report:
            self.emit("DEATH", pos)

    def _equip(self, drop):
        old = {"kind": "WEAPON", "weapon": self.player["weapon"], "item": self.player["weapon_item"]}
        self.player.update(weapon=drop["weapon"], weapon_item=drop["item"], throw_prepared=False)
        if old["weapon"] != "FISTS":
            self.items.setdefault(self.position, []).append(old)

    def _collect(self):
        drops = self.items.pop(self.position, [])
        swapped = False
        for item in drops:
            if item["kind"] == "COINS":
                self.player["coins"] += item["amount"]
                self.emit("PICKUP", self.position, item=item)
            elif not swapped and item["item"] != self.player["weapon_item"]:
                self._equip(item)
                swapped = True
                self.emit("PICKUP", self.position, item=item)
            else:
                self.items.setdefault(self.position, []).append(item)

    def _target(self, direction, reach):
        for distance in range(1, reach + 1):
            pos = shift(self.position, direction, distance)
            if self.tiles.get(pos, "#") == "#":
                return None
            if pos in self.enemies:
                return pos
        return None

    def _move(self, direction):
        self.player["facing"] = direction
        weapon = self.player["weapon"]
        reach = 2 if weapon == "PIKE" else 1
        target = self._target(direction, reach)
        if target is not None:
            if weapon != "FISTS" or self.fists_can_attack:
                self._strike(target)
            return
        new = shift(self.position, direction)
        if self.tiles.get(new, "#") == "#":
            self._miss()
            return
        offer = self.stock.get(new)
        if offer is not None and self.player["coins"] < offer["price"]:
            self.emit("SHOP_UNAFFORDABLE", new, price=offer["price"])
            return
        self.position = new
        self.emit("PLAYER_MOVE", new)
        self._collect()
        if offer is not None:
            self.player["coins"] -= offer["price"]
            self._equip(offer["drop"])
            del self.stock[new]
            self.emit("SHOP_PURCHASE", new, price=offer["price"])
        if self.tiles[new] == ">":
            self._exit_stairs()

    def _exit_stairs(self):
        self.reason, self.exit_reason = "CLEARED", "STAIRS"
        self.emit("STAIRS", self.position)

    def _throw_dagger(self, direction):
        self.player.update(facing=direction, throw_prepared=False)
        held = equipment(self.player["weapon_item"], "WEAPON")
        visible = self._visible()
        landing = self.position
        for landing in dagger_throw_cells(self.position, Direction(direction),
                                          lambda pos: self.tiles.get(pos) not in WALKABLE):
            hp = self.enemies.get(landing)
            if hp is not None:
                if hp <= held.power:
                    self._strike(landing, report=landing in visible)
                else:
                    self.enemies[landing] = hp - held.power
        self.items.setdefault(landing, []).append({"kind": "WEAPON", "weapon": held.weapon, "item": held.name})
        self.player.update(weapon="FISTS", weapon_item="Fists")
        self.emit("THROW", self.position, direction=direction, weapon=held.name)

    def step(self, action):
        self.events = []
        weapon = self.player["weapon"]
        throwable = THROWABLE_WEAPONS if self._dagger_throw_rule else {"PIKE", "SHORT_BLADE"}
        if action.startswith("MOVE_") and self.player["throw_prepared"]:
            action = "THROW_" + action.removeprefix("MOVE_")
        if action.startswith("MOVE_"):
            self._move(action.removeprefix("MOVE_"))
        elif action == "PREPARE_THROW" and weapon in throwable:
            self.player["throw_prepared"] = not self.player["throw_prepared"]
            self.emit("THROW_PREPARED", self.position, active=self.player["throw_prepared"])
        elif action.startswith("THROW_") and weapon in throwable:
            direction = action.removeprefix("THROW_")
            if self._dagger_throw_rule and weapon in DAGGER_WEAPONS:
                self._throw_dagger(direction)
            else:
                target = self._target(direction, 5)
                landing = self.position
                for distance in range(1, 6):
                    next_cell = shift(self.position, direction, distance)
                    if self.tiles.get(next_cell, "#") == "#":
                        break
                    landing = next_cell
                    if landing == target:
                        self._strike(target)
                        break
                self.items.setdefault(landing, []).append({**DAGGER} if weapon == "SHORT_BLADE" else {**SPEAR})
                self.player.update(weapon="FISTS", weapon_item="Fists", throw_prepared=False)
                self.emit("THROW", self.position, direction=direction, weapon=weapon)
        elif action == "USE_STAIRS" and self.tiles[self.position] == ">":
            self._exit_stairs()
        elif action == "USE_BOMB" and self.player["bombs"]:
            self.player["bombs"] -= 1
            self.bombs[self.position] = self.turn_id + 4
            self.emit("BOMB_PLACED", self.position)
        elif action == "WAIT":
            self.streak = 0
            self.player["multiplier"] = 1
        else:
            self._miss()
        self.turn_id += 1
        for pos, fuse in tuple(self.bombs.items()):
            if fuse != self.turn_id:
                continue
            cells = {(pos[0] + x, pos[1] + y) for x in (-1, 0, 1) for y in (-1, 0, 1)}
            del self.bombs[pos]
            self.events.append({"kind": "EXPLOSION", "cells": [list(cell) for cell in ordered(cells & self.known.keys())]})
            for target in ordered(cells & self.enemies.keys()):
                self._strike(target)
            if self.position in cells:
                self.player["hp"] = max(0, self.player["hp"] - 4)
                self.emit("DAMAGE", self.position, amount=4)
        if self.player["hp"] == 0:
            self.reason, self.exit_reason = "DIED", "DEATH"
        elif self.reason is None and self.turn_id >= 40:
            self.reason, self.exit_reason = "SONG_END", "SONG_END"

    def final(self):
        return {"type": "game_over", "schema_version": TURN_SCHEMA, "cleared": self.reason == "CLEARED",
                "reason": self.reason, "exit_reason": self.exit_reason, "final_coins": self.player["coins"],
                "depth": 1, "total_beats": self.turn_id}


class LocalBot:
    def __init__(self, executable):
        self.process = subprocess.Popen([executable.resolve()], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.replies = Queue(maxsize=64)
        self.writer = Queue()
        self.failed = False
        self.stopped = False
        self.transport_report = {"timeouts": 0, "invalid_replies": 0,
                                 "first_timeout": None, "first_invalid_reply": None}
        Thread(target=self._read, daemon=True).start()
        Thread(target=self._write, daemon=True).start()

    def _read(self):
        for line in self.process.stdout:
            self.replies.put((monotonic(), line))
        self.replies.put((monotonic(), None))

    def _write(self):
        try:
            while (line := self.writer.get()) is not None:
                self.process.stdin.write(line.encode("utf-8"))
                self.process.stdin.flush()
        except OSError:
            self.failed = True
        finally:
            with suppress(OSError):
                self.process.stdin.close()

    def _record_failure(self, count, first, observation):
        self.transport_report[count] += 1
        if self.transport_report[first] is None:
            self.transport_report[first] = {field: observation[field] for field in ("turn_id", "depth", "beat")}

    def _invalid_reply(self, observation):
        self._record_failure("invalid_replies", "first_invalid_reply", observation)
        return "MISS_BEAT", None

    def action(self, observation):
        turn = observation["turn_id"]
        deadline = monotonic() + (1.0 if turn == 0 else 0.05)
        self.writer.put(wire(observation))
        while (remaining := deadline - monotonic()) > 0:
            try:
                arrival, line = self.replies.get(timeout=remaining)
            except Empty:
                break
            if arrival > deadline:
                break
            if line is None or self.failed:
                code = self.process.poll()
                return None, "BOT_CRASH" if code not in (None, 0) else "BOT_EOF"
            try:
                reply = json.loads(line.decode("utf-8"), parse_constant=invalid_constant)
            except (ValueError, RecursionError):
                return self._invalid_reply(observation)
            if not isinstance(reply, dict) or type(reply.get("turn_id")) is not int:
                return self._invalid_reply(observation)
            if reply["turn_id"] < turn:
                continue
            action = reply.get("action")
            if reply["turn_id"] != turn or not isinstance(action, str) or action not in ACTIONS:
                return self._invalid_reply(observation)
            return action, None
        self._record_failure("timeouts", "first_timeout", observation)
        return (None, "BOT_IO_TIMEOUT") if self.transport_report["timeouts"] >= 20 else ("MISS_BEAT", None)

    def close(self, final):
        self.writer.put(wire(final))
        self.writer.put(None)
        try:
            self.process.wait(timeout=0.2)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()


def bounce_note(event):
    outcome = "弹板受阻" if event["outcome"] == "BLOCKED" else "弹板位移"
    return f"{outcome} · 踏板 {(event['x'], event['y'])} · 落点 {tuple(event['landing_cell'])}"


def show(observation):
    player = observation["player"]
    display = {(row["x"], row["y"]): row["tile"] for row in observation["tiles"]}
    arrows = {"UP": "↑", "DOWN": "↓", "LEFT": "←", "RIGHT": "→",
              "UP_LEFT": "↖", "UP_RIGHT": "↗", "DOWN_LEFT": "↙", "DOWN_RIGHT": "↘"}
    for trap in observation.get("traps", ()):
        if trap["type"].startswith("BOUNCE_"):
            display[trap["x"], trap["y"]] = arrows.get(trap.get("direction", trap["type"][7:]), "△")
    cues = {"FORMING": "?", "IMMINENT": "!"}
    for signal in observation.get("signals", ()):
        if signal["stage"] in cues:
            display[signal["x"], signal["y"]] = cues[signal["stage"]]
    display.update(((row["x"], row["y"]), "v") for row in observation["enemies"] if row.get("falling"))
    for key, glyph in (("ground_items", "$"), ("shop_stock", "S"), ("enemies", "M"), ("active_bombs", "o")):
        display.update(((row["x"], row["y"]), glyph) for row in observation[key] if not row.get("falling"))
    display[(player["x"], player["y"])] = "@"
    xs, ys = zip(*display)
    for y in range(min(ys), max(ys) + 1):
        print("".join(display.get((x, y), " ") for x in range(min(xs), max(xs) + 1)))
    print(f"第 {observation['depth']} 层 · 第 {observation['beat']} 拍 · 半心 {player['hp']} · "
          f"钱包 {player['coins']} · {player['weapon']}")
    for enemy in observation["enemies"]:
        if enemy.get("primed") is True:
            direction = arrows.get(enemy.get("facing"), "")
            fire = f" · FIRE {direction}".rstrip() if enemy.get("telegraph") == "FIRE" else ""
            print(f"  准备 · {enemy['type']} {(enemy['x'], enemy['y'])}{fire}")
    for signal in observation.get("signals", ()):
        if signal["stage"] in cues:
            print(" ", signal["stage"], (signal["x"], signal["y"]))
    if previous := observation.get("previous_floor"):
        for event in previous["last_events"]:
            print(f"  第 {previous['depth']} 层 · {bounce_note(event)}")
    for event in observation["last_events"]:
        if event["kind"] == "SIGNAL_STRIKE":
            print(" ", event["kind"], event.get("cells", ()))
        elif event["kind"] == "TRAP_TRIGGER" and "landing_cell" in event:
            print(" ", bounce_note(event))
        elif event["kind"] == "DAMAGE":
            source = event.get("source_cell")
            origin = "" if source is None else f" · 来源 {tuple(source)} {event.get('source_type', '')}".rstrip()
            print(f"  DAMAGE · 损失 {event['amount']} 半心{origin}")
        else:
            print(" ", event["kind"])


def open_scenario(name, *, legacy_penalty=False, legacy_layout=False, legacy_dry_course=False,
                  historical_opening=False):
    if name in TUTORIALS:
        return Lesson(name)
    from practice_floor import CuePractice, FloorPractice
    return CuePractice() if name == "cues" else FloorPractice(
        name, legacy_penalty=legacy_penalty, legacy_layout=legacy_layout,
        legacy_dry_course=legacy_dry_course, historical_opening=historical_opening)


def act(lesson, observation, action):
    departing_view = lesson.step(action)
    return {"player_observation": observation, "action": action,
            "player_view": departing_view if departing_view is not None else lesson.observe()}


def replay_for(name, lesson, frames):
    if name in TUTORIALS:
        version = PRACTICE_RULES_VERSION
    elif name == "cues":
        version = CUE_PRACTICE_RULES_VERSION
    else:
        version = SHARED_PRACTICE_RULES_VERSION
    replay = {"schema_version": REPLAY_SCHEMA, "scenario": name, "title": SCENARIOS[name],
              "practice_rules_version": version, "dagger_throw_rule": DAGGER_THROW_RULE,
              "frames": frames, "terminal_view": lesson.observe(), "player_game_over": lesson.final()}
    if name not in TUTORIALS:
        replay["player_observation_version"] = lesson.player_observation_version
    return replay


def verify_replay(name, path):
    recorded = json.loads(path.read_text(encoding="utf-8"))
    current_dagger_throw = "dagger_throw_rule" in recorded
    if current_dagger_throw and recorded["dagger_throw_rule"] != DAGGER_THROW_RULE:
        raise ValueError("不支持的匕首投掷规则版本。")
    rules_version = recorded.get("practice_rules_version")
    legacy_fists = "practice_rules_version" not in recorded and name != "cues"
    water_course = rules_version in (SHARED_PRACTICE_RULES_VERSION, WATER_SHARED_PRACTICE_RULES_VERSION)
    red_dragon_layout = water_course or rules_version == DRY_SHARED_PRACTICE_RULES_VERSION
    shared_rules = name not in TUTORIALS and name != "cues" and (
        red_dragon_layout or rules_version == LEGACY_SHARED_PRACTICE_RULES_VERSION)
    mixed_penalty = name == "course" and (shared_rules or rules_version == COURSE_PRACTICE_RULES_VERSION)
    if name == "cues":
        if rules_version != CUE_PRACTICE_RULES_VERSION:
            raise ValueError("请使用录制此练习时的选手包验证。")
    elif not (legacy_fists or mixed_penalty or shared_rules or rules_version == PRACTICE_RULES_VERSION):
        raise ValueError("不支持的练习规则版本。")
    lesson = open_scenario(name, legacy_penalty=name == "course" and not mixed_penalty,
                           legacy_layout=name == "course" and not red_dragon_layout,
                           legacy_dry_course=name == "course" and not water_course,
                           historical_opening=name.startswith("floor-") and rules_version != SHARED_PRACTICE_RULES_VERSION)
    lesson.fists_can_attack = legacy_fists
    lesson._dagger_throw_rule = current_dagger_throw
    if name not in TUTORIALS:
        from practice_rules.player_view import SKELETON_TELL_OBSERVATION_VERSION
        lesson._grab_hazard_cover = shared_rules
        version = recorded.get("player_observation_version", SKELETON_TELL_OBSERVATION_VERSION)
        lesson.use_replay_observation_version(version)
    frames = []
    for step in recorded["frames"]:
        action = step["action"]
        if lesson.reason is not None or action not in ACTIONS:
            raise ValueError("回放的动作或停止位置无效。")
        frames.append(act(lesson, lesson.observe(), action))
    if lesson.reason is None and recorded["player_game_over"]["reason"] in TRANSPORT_ENDINGS:
        lesson.reason = recorded["player_game_over"]["reason"]
    recomputed = replay_for(name, lesson, frames)
    if legacy_fists:
        recomputed.pop("practice_rules_version")
    else:
        recomputed["practice_rules_version"] = rules_version
    if "player_observation_version" not in recorded:
        recomputed.pop("player_observation_version", None)
    if not current_dagger_throw:
        recomputed.pop("dagger_throw_rule")
    if lesson.reason is None or recomputed != recorded:
        raise ValueError("回放与逐拍复算不一致。")
    print(f"验证通过 · {len(frames)} 拍 · {lesson.final()['reason']}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    scenario = parser.add_mutually_exclusive_group(required=True)
    scenario.add_argument("scenario_name", nargs="?", metavar="SCENARIO", help="练习名称")
    scenario.add_argument("--scenario", choices=SCENARIOS)
    input_source = parser.add_mutually_exclusive_group()
    input_source.add_argument("--bot", type=Path, help="用已编译 Bot 代替手动输入")
    input_source.add_argument("--actions", help="逗号分隔动作，用于重复练习")
    input_source.add_argument("--verify", type=Path, help="重跑回放中的动作并比对玩家视野")
    parser.add_argument("--replay", type=Path, default=Path("practice.replay.json"))
    parser.add_argument("--jsonl", action="store_true", help="逐拍打印 Bot 所见 JSONL")
    parser.add_argument("--transport-report", type=Path, metavar="PATH", help="保存 Bot 超时和非法回复统计（需配合 --bot）")
    args = parser.parse_args()
    name = args.scenario if args.scenario is not None else args.scenario_name
    if name not in SCENARIOS:
        parser.error(f"未知练习 {name!r}，请选择 {'、'.join(SCENARIOS)}。")
    if args.transport_report is not None:
        if args.bot is None:
            parser.error("--transport-report 需配合 --bot 使用。")
        if args.transport_report.resolve() == args.replay.resolve():
            parser.error("--transport-report 和 --replay 需使用不同的文件。")
    if args.verify:
        try:
            verify_replay(name, args.verify)
        except (OSError, ValueError, KeyError, TypeError) as error:
            parser.error(str(error))
        return
    if args.jsonl and not args.bot and args.actions is None:
        parser.error("--jsonl 需配合 --bot 或 --actions 使用。")
    lesson = open_scenario(name)
    if name == "cues" and not args.bot and args.actions is None:
        print("练习怪攻击相邻斜格。? 表示预警，! 表示你的下一次回复后攻击。"
              "出生格右侧的 ← 弹板会把你弹回出生格。")
    bot = LocalBot(args.bot) if args.bot else None
    tape = deque(part.strip() for part in args.actions.split(",")) if args.actions is not None else None
    frames = []
    try:
        while lesson.reason is None:
            observation = lesson.observe()
            if args.jsonl:
                print(wire(observation), end="")
            elif bot is None and tape is None:
                show(observation)
            if bot is not None:
                action, stopped = bot.action(observation)
                if stopped is not None:
                    lesson.reason = stopped
                    break
            elif tape is not None:
                if not tape:
                    lesson.reason = "INPUT_EOF"
                    break
                action = tape.popleft()
            else:
                try:
                    action = input("动作 w/a/s/d · p 准备投掷 · e 楼梯 · . 等待 · q 结束 > ").strip()
                except EOFError:
                    action = "q"
                if action.casefold() == "q":
                    lesson.reason = "INPUT_EOF"
                    break
            action = SHORTCUTS.get(action.lower(), action.upper())
            if action not in ACTIONS:
                parser.error(f"未知动作 {action!r}")
            step = act(lesson, observation, action)
            frames.append(step)
            if name == "course" and bot is None and tape is None and observation["depth"] != lesson.depth.depth:
                departure = {"STAIRS": "走下楼梯", "SONG_END": "乐曲结束", "TRAPDOOR": "踩下活板门"}
                print(departure[lesson.exit_reason])
        final = lesson.final()
    finally:
        if bot is not None:
            bot.close(lesson.final())
    replay = replay_for(name, lesson, frames)
    args.replay.write_text(json.dumps(replay, ensure_ascii=False, separators=(",", ":")) + "\n", encoding="utf-8")
    if args.transport_report is not None:
        args.transport_report.write_text(wire(bot.transport_report), encoding="utf-8")
    if args.jsonl:
        print(wire(final), end="")
    else:
        print(f"{SCENARIOS[name]} · {final['reason']} · {final['final_coins']} 金 · {final['total_beats']} 拍")
        print(f"将 {args.replay.resolve()} 载入 replay.html。")


if __name__ == "__main__":
    main()
