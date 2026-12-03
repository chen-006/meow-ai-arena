"""Private encounter behavior and presentation for staged Arena matches."""

from __future__ import annotations

from dataclasses import dataclass

from engine.config import Direction, VECTORS
from engine.models import Pos

from .enemy_behavior import (
    ClassicEnemy, EnemyDefinition, _may_act, _same_native_segment, _seek, _seek_octants, _sign, _try_step,
    receive_hit,
)
from .encounter_roster import V13_RULES_VERSION, V14_RULES_VERSION, V15_RULES_VERSION, V16_RULES_VERSION, V17_RULES_VERSION
from .player_view import PlayerView
from .world import coordinates, in_rect, native_raycast


_ENCOUNTER_DEFINITIONS = {
    "VariantA": EnemyDefinition("VariantA", 1, 2, 2, 1, 10201102),
    "VariantB": EnemyDefinition("VariantB", 1, 2, 2, 4, 10201402),
    "VariantC": EnemyDefinition("VariantC", 1, 3, 2, 1, 10301102),
    "VariantD": EnemyDefinition("VariantD", 1, 3, 2, 2, 10301202),
    "VariantE": EnemyDefinition("VariantE", 5, 4, 4, 4, 20405404),
}
_CARDINAL_DIRECTION = {delta: direction for direction, delta in VECTORS.items()}


def create_encounter_enemy(kind: str, enemy_id: int, pos: Pos, *, beat: int, rules_version: str) -> dict:
    """Make a floor enemy row in the referee's internal tile coordinates."""
    definition = _ENCOUNTER_DEFINITIONS[kind]
    damage = definition.damage
    if kind == "VariantD" and rules_version in (
        V13_RULES_VERSION, V14_RULES_VERSION, V15_RULES_VERSION, V16_RULES_VERSION, V17_RULES_VERSION,
    ):
        damage = 2
    return {
        "x": pos[0], "y": pos[1], "id": enemy_id, "native_type": definition.name,
        "hp": definition.hp, "max_hp": definition.hp, "damage": damage,
        "base_gold": definition.gold, "interval": definition.interval, "priority": definition.priority,
        "awake": kind in {"VariantA", "VariantB"}, "is_boss": False,
        "next_action_beat": beat + definition.interval - 1,
    }


class _SporeEnemy(ClassicEnemy):
    def act(self, game) -> bool:
        x, y = self.pos
        cells = {(x + dx, y + dy) for dy in (-1, 0, 1) for dx in (-1, 0, 1)
                 if (dx or dy) and not game._visibility._is_opaque((x + dx, y + dy))}
        # The native spore spell targets hostile, attackable entities. Its damage
        # flags do not bypass the native team filter.
        game._emit("AREA_ATTACK", self.pos, cells=coordinates(cells))
        if game.player.pos in cells:
            game._damage_player(self.damage, f"enemy:{self.id}:area")
        return True


class _MirrorEnemy(ClassicEnemy):
    def act(self, game) -> bool:
        movement = getattr(game, "_mirror_movement", None)
        if movement is not None and movement[0] == game.turn_id:
            _, before, after = movement
            delta = _sign(before[0] - after[0]), _sign(before[1] - after[1])
            direction = _CARDINAL_DIRECTION.get(delta, delta)
            _try_step(game, self, direction)
        return True


class _PursuingEnemy(ClassicEnemy):
    def act(self, game) -> bool:
        # The native eight-way seeker only tries steps that shorten its distance.
        _seek_octants(game, self, flee=False, minimum=1)
        return True


class _StoneEnemy(ClassicEnemy):
    @property
    def immune_to_traps(self) -> bool:
        return True

    def act(self, game) -> bool:
        # Like native BeatDelay, a blocked attempt does not restart the interval.
        return _seek(game, self, dig_strength=2) is not None

    def shows_tell(self, game, beat: int) -> bool:
        # The dedicated animation starts when the native action counter reaches zero.
        return (self.solid and not self.freeze_turns and _may_act(game, self)
                and beat >= self.next_action_beat)


@dataclass
class _ShadowEnemy(ClassicEnemy):
    marked_cell: Pos | None = None
    strike_beat: int | None = None
    next_mark_beat: int = 0
    action_beat: int | None = None

    def act(self, game) -> bool:
        # Ground effects resolve after the regular enemy and trap queues.
        self.action_beat = game.beat
        return True

    def signal(self, beat: int) -> str | None:
        if self.strike_beat is None:
            return None
        return "FORMING" if beat < self.strike_beat else "IMMINENT"

    def settle(self, game) -> None:
        beat = game.beat
        if self.strike_beat is not None:
            if beat < self.strike_beat:
                return
            cell = self.marked_cell
            self.marked_cell = self.strike_beat = None
            game._emit("SIGNAL_STRIKE", cell, cells=coordinates({cell}))
            targets = [enemy for enemy in game.depth.enemies if enemy.pos == cell and enemy.solid
                       and not enemy.phased_out and enemy.id not in game._enemy_descents]
            for target in targets:
                receive_hit(game, target, self.damage, "enemy_spike")
            if game.player.pos == cell:
                game._damage_player(self.damage, f"enemy:{self.id}:signal")
            return
        px, py = game.player.pos
        if (not game.done and game._transition is None and beat >= self.next_mark_beat
                and abs(self.x - px) + abs(self.y - py) <= 4
                and game.player.pos in native_raycast(self.pos, game._visibility._is_opaque, 4)):
            self.marked_cell = game.player.pos
            self.strike_beat = beat + 2
            self.next_mark_beat = beat + 4


_ENCOUNTER_ENEMIES = {
    "VariantA": _ShadowEnemy,
    "VariantB": _SporeEnemy,
    "VariantC": _MirrorEnemy,
    "VariantD": _PursuingEnemy,
    "VariantE": _StoneEnemy,
}
_ENCOUNTER_ACTORS = tuple(_ENCOUNTER_ENEMIES.values())
_AREA_EVENTS = frozenset({"SIGNAL_STRIKE", "AREA_ATTACK"})


class _EncounterPlayerView(PlayerView):
    def turn(self, turn_id: int, beat: int) -> dict:
        result = super().turn(turn_id, beat)
        self._hide_obstructed_encounters(result)
        visible = {tuple(cell) for cell in result["visible"]}
        result["signals"] = [
            {**self.location((row["x"], row["y"])), "stage": row["stage"]}
            for row in self.game._encounter_signals(beat)
            if self.relative((row["x"], row["y"])) in visible
        ]
        tells = {}
        primed = set()
        for enemy in self.game.depth.enemies:
            if not enemy.active or enemy.freeze_turns or enemy.id in self.game._enemy_descents:
                continue
            if isinstance(enemy, _ShadowEnemy):
                tell = enemy.signal(beat)
            elif isinstance(enemy, _SporeEnemy) and beat >= enemy.next_action_beat and not enemy.in_water:
                tell = "IMMINENT"
            elif isinstance(enemy, _StoneEnemy) and enemy.shows_tell(self.game, beat):
                primed.add((self.relative(enemy.pos), enemy.native_type))
                continue
            else:
                continue
            if tell:
                tells[self.relative(enemy.pos), enemy.native_type] = tell
        for actor in result["enemies"]:
            key = (actor["x"], actor["y"]), actor["type"]
            if tell := tells.get(key):
                actor["telegraph"] = tell
            if key in primed:
                actor["primed"] = True
        return result

    def _hide_obstructed_encounters(self, result: dict) -> None:
        game = self.game
        projected = {(row["x"], row["y"]) for row in (*result["enemies"], *result["silhouettes"])}
        candidates = {enemy.pos for enemy in game.depth.enemies if self.relative(enemy.pos) in projected
                      and (_is_wall_shadow(game, enemy) or isinstance(enemy, _StoneEnemy))}
        if not candidates:
            return
        # Held torches can reveal terrain behind walls. These encounters still
        # needs a direct geometric line of sight for its actor or silhouette.
        px, py = game.player.pos
        extent = max(max(abs(x - px), abs(y - py)) for x, y in candidates)
        geometry = native_raycast(game.player.pos, game._visibility._is_opaque, extent)
        hidden = {self.relative(pos) for pos in candidates - geometry}
        for field in ("enemies", "silhouettes"):
            result[field] = [row for row in result[field] if (row["x"], row["y"]) not in hidden]

    def record(self, kind: str, pos: Pos | None, fields: dict) -> None:
        if kind not in _AREA_EVENTS:
            super().record(kind, pos, fields)
            return
        game = self.game
        sight = game._visibility
        camera = sight.camera_rect(game.player.pos)
        cells = {self.relative(tuple(cell)) for cell in fields["cells"]
                 if tuple(cell) in sight.visible and in_rect(tuple(cell), camera)}
        if cells:
            self.events.append({"kind": kind, "cells": coordinates(cells)})


def _is_wall_shadow(game, enemy: ClassicEnemy | None) -> bool:
    return isinstance(enemy, _ShadowEnemy) and enemy.solid and game.depth.tile_at(enemy.pos) == "d"


class HiddenEncounterMixin:
    """Install private actor, settlement and projection behavior in the staged reducer."""

    def _enemy_from_input(self, record: dict, beat: int) -> ClassicEnemy:
        if actor_type := _ENCOUNTER_ENEMIES.get(record.get("native_type")):
            return actor_type.from_record(record, spawn_beat=beat)
        return super()._enemy_from_input(record, beat)

    def _make_player_view(self, opening_enemies: list[dict]) -> PlayerView:
        return _EncounterPlayerView(self, opening_enemies)

    def _move_enemy(self, enemy: ClassicEnemy, pos: Pos, *, forced: bool = False, bounced: bool = False) -> None:
        super()._move_enemy(enemy, pos, forced=forced, bounced=bounced)
        if isinstance(enemy, _StoneEnemy):
            # Native massive enemies cross water without sinking or draining it.
            enemy.in_water = False

    def _player_attack(self, direction: Direction, first: Pos, tile: str) -> bool:
        if tile == "d" and _is_wall_shadow(self, self.enemy_at(first)):
            # Let the normal directional action fall through to the shovel.
            return False
        return super()._player_attack(direction, first, tile)

    def _player_action(self, action: str) -> None:
        # Travel-rune relocation precedes tracked player input in the native
        # turn. Ordinary bounce traps run after the native enemy AI phase.
        start = len(self._entries)
        super()._player_action(action)
        self._mirror_movement = next(
            ((self.turn_id, before, after) for _, before, after, _, is_player in reversed(self._entries[start:])
             if is_player and before != after),
            None,
        )

    def _encounter_signals(self, beat: int) -> list[dict]:
        signals = {}
        for enemy in self.depth.enemies:
            if not (isinstance(enemy, _ShadowEnemy) and enemy.active and enemy.solid
                    and enemy.id not in self._enemy_descents and enemy.marked_cell is not None):
                continue
            stage = enemy.signal(beat)
            if stage and signals.get(enemy.marked_cell) != "IMMINENT":
                signals[enemy.marked_cell] = stage
        return [{"x": x, "y": y, "stage": signals[x, y]} for x, y in coordinates(signals.keys())]

    def _snapshot(self) -> dict:
        return {**super()._snapshot(), "signals": self._encounter_signals(self.beat)}

    def _entities(self, subjective: bool) -> dict:
        result = super()._entities(subjective)
        primed = {enemy.id for enemy in self.depth.enemies
                  if isinstance(enemy, _StoneEnemy) and enemy.shows_tell(self, self.beat)}
        for row in result["enemies"]:
            if row["id"] in primed:
                row["primed"] = True
        return result

    def _settle_floor_effects(self) -> None:
        super()._settle_floor_effects()
        # Resolve in the same stable actor order even if another strike causes
        # a kill. A source killed before its release can no longer attack.
        for enemy in sorted(self.depth.enemies, key=lambda enemy: enemy.id):
            if (isinstance(enemy, _ShadowEnemy) and enemy in self.depth.enemies and enemy.active and enemy.solid
                    and enemy.id not in self._enemy_descents and enemy.action_beat == self.beat):
                enemy.settle(self)

    def _switch_travel_segment(self, origin: Pos, destination: Pos) -> None:
        super()._switch_travel_segment(origin, destination)
        for enemy in self.depth.enemies:
            if not isinstance(enemy, _ENCOUNTER_ACTORS):
                continue
            if enemy.active and _same_native_segment(self, enemy.pos, origin):
                enemy.active = False
                self._travel_suspended_enemies.add(enemy.id)
            elif enemy.id in self._travel_suspended_enemies and _same_native_segment(self, enemy.pos, destination):
                enemy.active = True
                self._travel_suspended_enemies.remove(enemy.id)
