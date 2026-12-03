"""Standalone Classic Cadence single-beat reducer and replay state."""

from __future__ import annotations

from copy import deepcopy
from dataclasses import asdict
import json
from pathlib import Path
from random import Random
from types import SimpleNamespace

from engine.config import Direction, MOVE_DIRECTIONS, VECTORS
from engine.models import Pos, TurnDecision, advance
from engine.simulator import _digest, _json_bytes

from .economy import GoldLedger
from .enemy_behavior import (
    ClassicEnemy, DEFINITIONS, MONKEY_HEALTH, _same_native_segment, _strike, enemy_moved, handle_grabbed_input,
    initialize_enemy_patterns, player_moved, receive_hit,
    release_player_grab, resolve_enemies, update_enemy_visibility,
)
from .equipment import BASE_SHOVEL, FISTS, GI, Cadence, equipment
from .native_levels import semantic_native_floor, semantic_native_provenance, semantic_native_source
from .native_rng import NativeRandomState, advance_choice
from .player_view import PLAYER_OBSERVATION_VERSION, PlayerView
from .world import (
    ClassicVisibility, DIG_POWER, Floor, STAIRS, WALKABLE, coordinates, dagger_throw_cells, is_position, pos_of,
)

NATIVE_SCHEMA = "classic-native-zone1/v1"
# The native turn is kept in private replay diagnostics. The wire uses PlayerView.
NATIVE_TURN_SCHEMA = "classic-native-turn/v1"
NATIVE_REPLAY_SCHEMA = "classic-native-replay/v1"
DAGGER_THROW_RULE = "multi-hit-wall-landing/v1"
GRAB_HAZARD_RULE = "cover"
_DAGGER_THROW_WEAPONS = frozenset({"WeaponDagger", "WeaponTitaniumDagger"})
ACTIONS = frozenset(MOVE_DIRECTIONS) | {
    "MISS_BEAT", "WAIT", "USE_BOMB", "USE_FOOD", "PREPARE_THROW", "RELOAD", "USE_STAIRS",
    *(f"THROW_{direction}" for direction in Direction),
}
_ENTRY_END = {"STAIRS", "TRAPDOOR", "SONG_END"}
_MIMIC_TYPES = {"Chest", "ChestLocked", "ChestWhite"}
_BOUNCE_VECTORS = ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, 1), (-1, -1), (1, -1))
_DIRECTIONS_BY_VECTOR = {vector: direction for direction, vector in VECTORS.items()}
_TRAP_IDLE_PULSES = 3
# Standard Zone 1 charts discretize the original two-second NPC fall plus
# its one-second timeout when the action tape has no explicit DELAY packet.
_NPC_DESCENT_BEATS = {1: 6, 2: 7, 3: 8}


class EvidenceStop(RuntimeError):
    """A state change requires an original rule or runtime value."""


class NativeClassicSimulator:
    fists_can_attack = True
    _dagger_throw_rule = True
    _grab_hazard_cover = True

    def __init__(self, source: dict, *, bot_name: str = "scripted", allow_unverified: bool = False,
                 floor_opener=None, player_observation_version: str = PLAYER_OBSERVATION_VERSION):
        if source.get("schema_version") != NATIVE_SCHEMA:
            raise ValueError(f"expected {NATIVE_SCHEMA}")
        self.source = deepcopy(source)
        self.source_hash = _digest(semantic_native_source(self.source))
        self._acquired = self.source.get("acquired_openings", {})
        if not isinstance(self._acquired, dict):
            raise ValueError("invalid saved original opening acquisitions")
        self._floor_opener = floor_opener
        self._opened_floor_hashes: list[str] = []
        provenance = self.source["provenance"]
        self.source_kind = provenance["source_kind"]
        self.seed = provenance["seed"]
        self.bot_name = bot_name
        self.allow_unverified = allow_unverified
        self._validate_source(provenance)
        self._rng = Random(self.seed)
        self._draw_index = 0
        self._floor_data = deepcopy(self.source["floors"])
        start_floor = self.source.get("start_floor", 1)
        if type(start_floor) is not int or not 1 <= start_floor <= len(self._floor_data):
            raise ValueError("isolated floor must have a captured opening")
        self._start_index = start_floor - 1
        self._history: list[dict] = []
        self._events: list[dict] = []
        self._gaps: list[dict] = []
        self._gap_keys: set[tuple[int, str]] = set()
        self._knocked_back: set[int] = set()
        self._last_events: list[dict] = []
        self.ledger = GoldLedger()
        self.turn_id = 0
        self.total_beats = 0
        self.total_kills = 0
        self.beat = 0
        self.reason: str | None = None
        self.exit_reason: str | None = None
        self._transition: str | None = None
        self._attack_source: int | None = None
        self._legacy_blast_traps = False
        self._player_observation_version: str | None = player_observation_version
        self._load_floor(self._start_index)

    def _validate_source(self, provenance: dict) -> None:
        if (provenance.get("character") != "Cadence" or type(self.seed) is not int
                or provenance.get("stage") not in {"native_raw", "runtime_opening"}):
            raise ValueError("native source lacks a specified Classic Cadence mode and integer seed")
        depths = [record.get("depth") for record in self.source.get("floors", [])]
        observed_prefix = (provenance.get("scope") == "observed_prefix" and provenance["stage"] == "runtime_opening")
        valid_depths = depths == [1, 2, 3] or (observed_prefix and depths in ([1], [1, 2]))
        if not valid_depths:
            raise ValueError("native source needs ordered Zone 1 floors or an explicitly observed prefix")
        if provenance["stage"] == "native_raw" and not self.allow_unverified:
            raise ValueError("native generated maps need runtime opening data; use --allow-unverified for local exploration")
        if not self.allow_unverified:
            issues = self.source.get("unsupported", [])
            if any(isinstance(issue, dict) and issue.get("blocking", True) for issue in issues):
                raise ValueError("native source has unresolved opening fields; inspect the source issues before running")
            if (provenance.get("mode") != "all_zones" or provenance.get("classic") is not True
                    or provenance.get("difficulty") != "normal" or provenance.get("amplified") is not False
                    or provenance.get("synchrony") is not False):
                raise ValueError("native source needs attested no-DLC, normal-difficulty All Zones")
            if provenance.get("unlock_state") is None:
                raise ValueError("native source needs the original run's captured unlock state")
            if provenance.get("build") not in {"v4.2.1-b5713", "4.2.1-b5713"}:
                raise ValueError("native source needs the target Windows Steam build v4.2.1-b5713")

    @property
    def done(self) -> bool:
        return self.reason is not None

    @property
    def cleared(self) -> bool:
        return self.reason == "CLEARED"

    def note_gap(self, code: str, *, pos: Pos | None = None, **details) -> None:
        key = (self.depth.depth, code)
        if key not in self._gap_keys:
            self._gap_keys.add(key)
            entry = {"depth": self.depth.depth, "turn_id": self.turn_id, "code": code, **details}
            if pos is not None:
                entry.update(x=pos[0], y=pos[1])
            self._gaps.append(entry)

    def _require(self, code: str, *, pos: Pos | None = None, **details) -> None:
        self.note_gap(code, pos=pos, **details)
        raise EvidenceStop(code)

    def random_choice(self, options, *, purpose: str):
        """Consume an observed draw or advance a captured per-entity random state."""
        options = tuple(options)
        if not options:
            raise ValueError("cannot draw from empty options")
        pieces = purpose.split(":")
        entity_id = int(pieces[1]) if len(pieces) > 1 and pieces[1].isdigit() else None
        state = self._entity_rng.get(entity_id)
        next_state, computed = advance_choice(state, len(options)) if state is not None else (None, None)
        tape = self.depth.opening.get("rng_draws", [])
        selected = computed
        if self._draw_index < len(tape):
            row = tape[self._draw_index]
            if (not isinstance(row, dict) or row.get("purpose") != purpose or row.get("size") != len(options)
                    or type(row.get("index")) is not int or not 0 <= row["index"] < len(options)):
                self._require("native_rng_draw_mismatch", purpose=purpose, index=self._draw_index)
            selected = row["index"]
            if computed is not None and computed != selected:
                self._require("native_rng_state_disagrees_with_draw", purpose=purpose, index=self._draw_index,
                              recorded=selected, computed=computed)
        if selected is None:
            if not self.allow_unverified:
                self._require("native_rng_draw_missing", purpose=purpose, index=self._draw_index)
            self.note_gap("sandbox_rng", purpose=purpose)
            selected = self._rng.randrange(len(options))
        if next_state is not None:
            self._entity_rng[entity_id] = next_state
        self._draw_index += 1
        return options[selected]

    def _ledger_depth(self):
        def drop(item):
            return SimpleNamespace(kind=item["kind"], amount=item.get("amount"))

        return SimpleNamespace(
            depth=self.depth.depth,
            ground_items=[SimpleNamespace(pos=pos_of(item), **vars(drop(item)))
                          for item in self.depth.ground_items if item.get("kind") == "COINS"],
            chests=[SimpleNamespace(pos=pos_of(chest), drop=drop(chest["drop"]))
                    for chest in self.depth.chests
                    if isinstance(chest.get("drop"), dict) and chest["drop"].get("kind") == "COINS"],
        )

    def _opening_player(self, pos: Pos, opening: dict) -> None:
        record = opening.get("player") or {}
        if not self.allow_unverified:
            required = {"hp", "max_hp", "weapon", "shovel", "armor", "food", "bombs", "coins", "chain_streak",
                        "multiplier", "facing", "in_water", "invulnerable_turns"}
            missing = required - record.keys()
            if missing:
                raise ValueError(f"floor 1-{self.depth.depth} lacks captured Cadence fields: {', '.join(sorted(missing))}")
        elif not record or {"hp", "bombs", "weapon", "coins"} - record.keys():
            self.note_gap("uncaptured_player_fields")
        player = Cadence(*pos)
        for attr in ("hp", "max_hp", "bombs", "coins", "chain_streak", "multiplier"):
            if attr in record:
                value = record[attr]
                if type(value) is not int or value < 0:
                    raise ValueError(f"invalid opening Cadence {attr}")
                setattr(player, attr, value)
        if player.hp > player.max_hp or player.multiplier not in (1, 2, 3):
            raise ValueError("invalid opening health or multiplier")
        facing = record.get("facing", Direction.RIGHT)
        if type(facing) is int:
            facing = {1: Direction.RIGHT, 3: Direction.UP, 5: Direction.LEFT, 7: Direction.DOWN}.get(facing)
        player.facing = Direction(facing)
        player.in_water = bool(record.get("in_water", False))
        for kind in ("weapon", "shovel", "armor", "food", "torch"):
            if kind not in record:
                continue
            identity = record[kind]
            if kind == "weapon" and identity is None:
                setattr(player, kind, FISTS)
            elif identity is None and kind in {"armor", "food", "torch"}:
                continue
            else:
                item = equipment(identity, kind.upper())
                if item is None:
                    raise ValueError(f"unsupported opening {kind}: {identity!r}")
                if kind == "weapon":
                    player.equip_weapon(item, record.get("weapon_ammo"))
                else:
                    setattr(player, kind, item)
        self.player = player

    @staticmethod
    def _enemy_from_input(record: dict, beat: int) -> ClassicEnemy:
        numeric = {"hp", "max_hp", "base_gold", "damage", "interval", "beat_delay", "priority", "next_action_beat"}
        fields = {key: value for key, value in record.items() if key not in numeric or value is not None}
        return ClassicEnemy.from_record({**fields, "spawn_beat": beat})

    def _load_floor(self, index: int) -> None:
        record = deepcopy(self._floor_data[index])
        self._opened_floor_hashes.append(_digest(semantic_native_floor(record)))
        native = record.get("native", {})
        opening = native.get("opening") or record.get("opening") or {}
        spawn = opening.get("spawn", record.get("spawn"))
        if not is_position(spawn):
            raise ValueError(f"floor {index + 1} lacks a local Cadence spawn")
        tiles = record["tiles"]
        if not tiles or not tiles[0] or any(len(row) != len(tiles[0]) for row in tiles):
            raise ValueError(f"floor {index + 1} needs a rectangular tile grid")
        if type(record.get("max_beats")) is not int or record["max_beats"] < 1:
            raise ValueError(f"floor {index + 1} lacks a positive beat count")
        origin = native.get("origin", [0, 0])
        if isinstance(origin, dict):
            origin = pos_of(origin)
        if not is_position(origin):
            raise ValueError("invalid native origin")
        self.depth = Floor(
            depth=record["depth"], origin=tuple(origin), max_beats=record["max_beats"], spawn=tuple(spawn),
            tiles=[list(row) for row in tiles], rooms=record.get("rooms", []), traps=record.get("traps", []),
            chests=record.get("chests", []), ground_items=record.get("ground_items", []),
            stock=record.get("shop_stock", []), enemies=[self._enemy_from_input(enemy, opening.get("beat", 0)) for enemy in record["enemies"]],
            wall_gold={pos_of(wall): wall["amount"] for wall in record.get("wall_gold", [])},
            active_bombs=opening.get("active_bombs", []), opening=opening, native=native,
        )
        if self.depth.tile_at(tuple(spawn)) not in WALKABLE:
            raise ValueError(f"floor {index + 1} has impassable Cadence spawn {spawn!r}")
        if index == self._start_index:
            self._opening_player(tuple(spawn), opening)
        else:
            self.player.move_to(tuple(spawn))
            self.player.grabbed_by = None
            self.player.in_water = self.depth.tile_at(tuple(spawn)) in "~w"
            self.player.throw_prepared = False
        turns = opening.get("player", {}).get("invulnerable_turns", 2)
        if type(turns) is not int or turns < 0:
            raise ValueError("invalid floor entry invulnerability")
        self.player.invulnerable_turns = turns
        self._draw_index = 0
        self._entity_rng: dict[int, NativeRandomState] = {}
        for enemy in record["enemies"]:
            state = enemy.get("random_state")
            if state is not None:
                if len(state) != 3 or any(type(value) is not int for value in state):
                    raise ValueError(f"enemy {enemy['id']} needs three recorded integer RNG state values")
                self._entity_rng[enemy["id"]] = tuple(state)
        self.beat = opening.get("beat", 0)
        self.tempo = opening.get("tempo", 1)
        self._idle_chain_immunity = opening.get("turn") == 0
        self._transition = None
        self._pending_descent = False
        self._pending_trapdoor: tuple[Pos, int] | None = None
        self._pending_enemy_trapdoors: dict[int, tuple[Pos, int]] = {}
        self._enemy_descents: dict[int, tuple[int, int]] = {}
        self._pending_travel_rune: tuple[Pos, int] | None = None
        self._travel_suspended_enemies: set[int] = set()
        self._pending_spike: tuple[Pos, int] | None = None
        self._crate_slides: dict[Pos, Direction | Pos] = {}
        self._trapdoor_requested = False
        self._doors = {pos_of(door): door["turns"] for door in opening.get("metal_doors", [])}
        self._changed_tiles: set[Pos] = set()
        self._objects = record.get("objects", [])
        for y, row in enumerate(self.depth.tiles):
            for x, tile in enumerate(row):
                if tile in {"G", "g"}:
                    self.depth.wall_gold.setdefault((x, y), 10)
        initialize_enemy_patterns(self)
        self._visibility = ClassicVisibility(self.depth, self.player)
        if not self._visibility.initialize(self.player.pos):
            if not self.allow_unverified:
                raise ValueError(f"floor {index + 1} lacks captured opening visibility")
            self.note_gap("opening_visibility_unrecorded")
        self._player_view = self._make_player_view(record["enemies"])
        self._pre_action_lit = frozenset(self._visibility.visible_and_lit)
        if self.allow_unverified:
            measured = {enemy["id"]: enemy["awake"] for enemy in record["enemies"] if "awake" in enemy}
            update_enemy_visibility(self, initial=True)
            for enemy in self.depth.enemies:
                if enemy.id in measured:
                    enemy.awake = measured[enemy.id]
        self._last_events = []
        self._player_view.events.clear()
        self.ledger.open(self._ledger_depth(), self.player.coins, self.depth.wall_gold)
        self._history.append({
            "depth": self.depth.depth, "width": self.depth.width, "height": self.depth.height,
            "origin": list(self.depth.origin), "max_beats": self.depth.max_beats,
            "opening": self._snapshot(), "observation": self.observe(), "frames": [],
            "player_observation": self.observe_player(),
            "level_seed": record.get("level_seed"), "native_tile_ids": deepcopy(native.get("tile_ids")),
            "rooms": deepcopy(self.depth.rooms), "objects": deepcopy(self._objects),
        })

    def _make_player_view(self, opening_enemies: list[dict]) -> PlayerView:
        return PlayerView(self, opening_enemies)

    def _emit(self, kind: str, pos: Pos | None = None, *, melee_attacker: ClassicEnemy | None = None, **fields) -> None:
        self._player_view.record(
            kind, pos, fields if melee_attacker is None else {**fields, "melee_attacker": melee_attacker},
        )
        if pos is not None:
            fields.update(x=pos[0], y=pos[1])
        self._events.append({"kind": kind, **fields})

    def enemy_is_falling(self, enemy: ClassicEnemy) -> bool:
        # The original flushes the new collision mask after enemy moves.
        descent = self._enemy_descents.get(enemy.id)
        return descent is not None and descent[0] < self.turn_id

    def enemy_at(self, pos: Pos, include_intangible: bool = False):
        available = None
        for enemy in self.depth.enemies:
            if enemy.pos != pos:
                continue
            if self.enemy_is_falling(enemy):
                continue
            if enemy.solid:
                return enemy
            if include_intangible:
                available = enemy
        return available

    def _can_enemy_enter(self, enemy: ClassicEnemy, pos: Pos) -> bool:
        occupant = self.enemy_at(pos)
        return (pos != self.player.pos and self.depth.tile_at(pos) in WALKABLE
                and (occupant is None or occupant is enemy)
                and not any(pos_of(chest) == pos for chest in self.depth.chests))

    def _can_player_enter(self, pos: Pos) -> bool:
        return (self.depth.tile_at(pos) in WALKABLE and self.enemy_at(pos) is None
                and not any(pos_of(chest) == pos for chest in self.depth.chests))

    def _grabber_covers_hazard(self) -> bool:
        if not self._grab_hazard_cover or self.player.grabbed_by is None:
            return False
        return any(enemy.id == self.player.grabbed_by and enemy.native_id in MONKEY_HEALTH
                   and enemy.grabbing and enemy.hp > 0 and enemy.pos == self.player.pos
                   for enemy in self.depth.enemies)

    def _damage_player(self, damage: int, attacker: str, *, bypass_armor: bool = False,
                       bypass_invulnerability: bool = False, self_damage: bool = False,
                       melee_attacker: ClassicEnemy | None = None) -> None:
        if damage <= 0 or self.done or self._pending_descent or self._stairs_requested or self._trapdoor_requested:
            return
        if not bypass_invulnerability and self.player.invulnerable_turns > 0:
            self._emit("DAMAGE_BLOCKED", self.player.pos, target="player", source=attacker)
            return
        if self.player.armor and not bypass_armor:
            damage = damage * 2 if self.player.armor == GI else max(1, damage - self.player.armor.power)
        self.player.hp = max(0, self.player.hp - damage)
        if not bypass_invulnerability:
            self.player.invulnerable_turns = 2
        if not self_damage:
            self.player.reset_chain()
        self._emit("DAMAGE", self.player.pos, amount=damage, target="player", source=attacker,
                   perceived=True, melee_attacker=melee_attacker)
        if self.player.hp == 0:
            release_player_grab(self)
            self.reason = "DIED"
            self.exit_reason = "DEATH"
            self._emit("DEATH", self.player.pos, target="player", perceived=True)

    def _kill(self, enemy: ClassicEnemy, cause: str) -> None:
        self.depth.enemies.remove(enemy)
        self._pending_enemy_trapdoors.pop(enemy.id, None)
        self.total_kills += 1
        self._emit("DEATH", enemy.pos, target=f"enemy:{enemy.id}", source=cause)
        if self.player.grabbed_by == enemy.id:
            self.player.grabbed_by = None
            self._emit("RELEASE", self.player.pos, enemy_id=enemy.id, perceived=True)
        player_cause = cause in {"weapon", "throw", "player_bomb"}
        multiplier = self.player.multiplier if player_cause else 1
        # Trap bombs, grab struggles and hostile dragon spells award no kill gold.
        if enemy.base_gold and cause not in {"struggle", "trap_bomb", "enemy_trample", "enemy_fireball"}:
            amount = enemy.base_gold * multiplier
            self._drop_at(enemy.pos, {"kind": "COINS", "amount": amount})
            self.ledger.drop(self.turn_id, enemy.pos, enemy.id, cause, enemy.base_gold, multiplier)
            self._emit("COIN_DROP", enemy.pos, amount=amount)
        if player_cause:
            self.player.advance_chain()
        self._unlock_stairs_when_guard_leaves(enemy)
        if "shopkeeper" in enemy.native_type.casefold():
            affected = [offer for offer in self.depth.stock if offer.get("shopkeeper_id", enemy.id) == enemy.id]
            if affected:
                if not self.allow_unverified:
                    self._require("dead_shopkeeper_stock_unverified", pos=enemy.pos)
                self.note_gap("dead_shopkeeper_stock_unverified", pos=enemy.pos)
                for offer in affected:
                    self.depth.stock.remove(offer)
                    self._drop_at(pos_of(offer), offer["drop"])

    def _unlock_stairs_when_guard_leaves(self, enemy: ClassicEnemy) -> None:
        if not enemy.is_boss:
            return
        explicit = self.depth.opening.get("exit_locks")
        if explicit:
            locks = [tuple(row["pos"]) for row in explicit if enemy.id in row["guards"]
                     and not any(other.id in row["guards"] for other in self.depth.enemies)]
        elif not any(other.is_boss and other.solid for other in self.depth.enemies):
            locks = [(x, y) for y, row in enumerate(self.depth.tiles) for x, tile in enumerate(row) if tile == "<"]
        else:
            return
        for pos in locks:
            if self.depth.tile_at(pos) == "<":
                self._change_tile(pos, ">", "STAIRS_UNLOCKED")


    def _change_tile(self, pos: Pos, tile: str, reason: str) -> None:
        previous = self.depth.tile_at(pos)
        self.depth.write_tile(pos, tile)
        self._visibility.terrain_changed(pos)
        if previous in DIG_POWER and tile == ".":
            torch = next((obj for obj in self._objects
                          if obj.get("native_type") == "WallTorch" and pos_of(obj) == pos), None)
            if torch is not None:
                self._objects.remove(torch)
                self._visibility.extinguish_wall_torch(pos)
        self._changed_tiles.add(pos)
        self._emit(reason, pos, tile=tile, previous=previous)
        if tile == ".":
            amount = self.ledger.release_wall(self.turn_id, pos, reason)
            self.depth.wall_gold.pop(pos, None)
            if amount is not None:
                self._drop_at(pos, {"kind": "COINS", "amount": amount})
                self._emit("WALL_COIN_DROP", pos, amount=amount)

    def _dig(self, pos: Pos, power: int, cause: str) -> bool:
        required = DIG_POWER.get(self.depth.tile_at(pos))
        if required is None or power < required:
            return False
        if self.depth.tile_at(pos) in {"G", "g"}:
            self.note_gap("shop_wall_drop_eligibility_unverified", pos=pos, cause=cause)
        self._change_tile(pos, ".", cause)
        return True

    def _dry_water(self, pos: Pos) -> None:
        if self.depth.tile_at(pos) == "~":
            self._change_tile(pos, ".", "WATER_DRAINED")
        if self.player.pos == pos:
            self.player.in_water = False
        for enemy in self.depth.enemies:
            if enemy.pos == pos:
                enemy.in_water = False

    def _door(self, pos: Pos, tile: str) -> None:
        if tile == "=":
            self._change_tile(pos, "-", "DOOR_OPENED")
            self._doors[pos] = 3
            return
        doors = [pos]
        for door in doors:
            if self.depth.tile_at(door) == "+":
                self._change_tile(door, ".", "DOOR_OPENED")
                doors.extend(advance(door, direction) for direction in (
                    Direction.LEFT, Direction.RIGHT, Direction.UP, Direction.DOWN))

    def _close_metal_doors(self, *, tick: bool) -> None:
        for pos in sorted(self._doors):
            if pos not in self._doors:
                continue
            if tick:
                self._doors[pos] = max(0, self._doors[pos] - 1)
            if (self._doors[pos] <= 0 and pos != self.player.pos and self.enemy_at(pos) is None
                    and not any(pos_of(chest) == pos for chest in self.depth.chests)):
                del self._doors[pos]
                self._change_tile(pos, "=", "DOOR_CLOSED")

    def _drop_at(self, pos: Pos, item: dict) -> None:
        self.depth.ground_items.append({"dropped": True, **item, "x": pos[0], "y": pos[1]})

    @staticmethod
    def _item_equipment(item: dict):
        identity = item.get("native_type") or item.get("item") or item.get("weapon")
        kind = item.get("kind")
        # Older portable openings can predate support for a recorded item.
        if kind == "NATIVE_ITEM":
            resolved = equipment(identity, "TORCH") or equipment(identity, "ARMOR") or equipment(identity, "WEAPON")
        else:
            resolved = equipment(identity, kind)
        if resolved and resolved.kind == "WEAPON":
            try:
                resolved.ammunition(item.get("weapon_ammo"))
            except ValueError:
                return None
        return resolved

    def _take_item(self, item: dict) -> None:
        pos, kind = pos_of(item), item["kind"]
        if kind == "COINS":
            self.player.coins += item["amount"]
        elif kind == "BOMB":
            self.player.bombs += item.get("amount", 1)
        else:
            resolved = self._item_equipment(item)
            if resolved is None:
                self._require("item_effect_unknown", pos=pos, item=item.get("native_type", kind))
            slot = resolved.kind.lower()
            old = getattr(self.player, slot)
            previous_ammo = self.player.weapon_ammo
            if slot == "weapon":
                self.player.equip_weapon(resolved, item.get("weapon_ammo"))
            else:
                setattr(self.player, slot, resolved)
            if old is not None and old not in {BASE_SHOVEL, FISTS}:
                previous_item = {"kind": resolved.kind, "native_type": old.name, "weapon": old.weapon,
                                 "suppress_pickup": True}
                if old.ammo_capacity:
                    previous_item["weapon_ammo"] = previous_ammo
                self._drop_at(pos, previous_item)
        self.depth.ground_items.remove(item)
        self._emit("PICKUP", pos, item=item, perceived=True)

    def _collect_coins(self) -> None:
        pos = self.player.pos
        before = self.player.coins
        for item in list(self.depth.ground_items):
            if pos_of(item) == pos and item["kind"] == "COINS" and not item.get("suppress_pickup"):
                self._take_item(item)
        self.ledger.collect(self.turn_id, pos, before, self.player.coins)

    def _pickup(self) -> None:
        pos = self.player.pos
        has_offer = any(pos_of(item) == pos for item in self.depth.stock)
        if has_offer and any(pos_of(item) == pos for item in self.depth.ground_items):
            self.note_gap("shop_overlapping_item_pickup_order", pos=pos)
        self._collect_coins()
        if has_offer:
            if not self._buy(pos):
                if self._previous_player_pos != pos:
                    old_pos = self.player.pos
                    self.player.move_to(self._previous_player_pos)
                    self.player.in_water = self._previous_player_water
                    player_moved(self, old_pos, self.player.pos)
                    self._refresh_observation()
                    self._emit("SHOP_RETURN", self.player.pos, perceived=True)
                return
        for item in list(self.depth.ground_items):
            if pos_of(item) == pos and item["kind"] != "COINS" and not item.get("suppress_pickup"):
                self._take_item(item)
        for item in self.depth.ground_items:
            if pos_of(item) != self.player.pos:
                item.pop("suppress_pickup", None)

    def _buy(self, pos: Pos) -> bool:
        offer = next((item for item in self.depth.stock if pos_of(item) == pos), None)
        if offer is None:
            return True
        price, wallet = offer.get("price"), self.player.coins
        if (type(price) is not int or price < 0 or offer.get("currency", "gold") != "gold"
                or offer.get("shop", "ordinary") != "ordinary" or not isinstance(offer.get("drop"), dict)):
            self._require("shop_terms_unknown", pos=pos, stock_id=offer["id"])
        if wallet < price:
            self._emit("SHOP_UNAFFORDABLE", pos, stock_id=offer["id"], price=price, perceived=True)
            self.ledger.shop(self.turn_id, pos, offer["id"], price, wallet, wallet)
            return False
        drop = offer["drop"]
        kind = drop.get("kind")
        if kind != "BOMB" and self._item_equipment(drop) is None:
            self._require("shop_item_effect_unknown", pos=pos, stock_id=offer["id"], item=drop.get("native_type"))
        self.player.coins -= price
        self.depth.stock.remove(offer)
        self._drop_at(pos, offer["drop"])
        self._emit("SHOP_PURCHASE", pos, stock_id=offer["id"], price=price, perceived=True)
        self.ledger.shop(self.turn_id, pos, offer["id"], price, wallet, self.player.coins)
        return True

    def _open_chest(self, chest: dict, *, explosive: bool = False) -> None:
        pos = pos_of(chest)
        crate = chest.get("container_kind") == "crate"
        if crate and not explosive:
            self._emit("CRATE_BLOCKED", pos, perceived=True)
            return
        if chest.get("locked"):
            self._require("locked_chest_interaction", pos=pos)
        if not isinstance(chest.get("drop"), dict):
            self._require("chest_contents_unrecorded", pos=pos)
        self.depth.chests.remove(chest)
        self._drop_at(pos, chest["drop"])
        self.ledger.open_container(self.turn_id, pos)
        self._emit("CRATE_BROKEN" if crate else "CHEST_OPENED", pos, native_type=chest.get("native_type"))

    def _move_crate(self, crate: dict, direction: Direction | Pos, *, sliding: bool = False) -> bool:
        origin = pos_of(crate)
        dx, dy = direction if isinstance(direction, tuple) else VECTORS[direction]
        target = origin[0] + dx, origin[1] + dy
        rolls = crate.get("native_type") == "Crate2"
        if target == self.player.pos or not self._can_player_enter(target):
            if rolls and self.depth.tile_at(target) == "d":
                return self._dig(target, 1, "CRATE_SLIDE_DUG" if sliding else "CRATE_PUSH_DUG")
            return False
        crate["x"], crate["y"] = target
        self.ledger.move_container(self.turn_id, origin, target)
        self._entries.append((crate, origin, target, False, False))
        if rolls:
            self._crate_slides[target] = direction
        self._emit("CRATE_SLID" if sliding else "CRATE_PUSHED", target,
                   native_type=crate.get("native_type"), direction=direction)
        return True

    def _advance_crate_slides(self, slides: dict[Pos, Direction | Pos]) -> None:
        for crate in self.depth.chests:
            origin = pos_of(crate)
            if crate.get("native_type") == "Crate2" and origin in slides:
                if self.depth.tile_at(origin) in "~w":
                    self._dry_water(origin)
                else:
                    self._move_crate(crate, slides[origin], sliding=True)

    def _settle_crate_push(self) -> None:
        if self._crate_push is None:
            return
        crate, direction = self._crate_push
        if crate not in self.depth.chests:
            return
        # A monster may vacate the destination during this beat. The player
        # stays at the push origin even if the crate can move.
        if not self._move_crate(crate, direction):
            self._emit("CRATE_BLOCKED", pos_of(crate), perceived=True)

    def _bounce_crate(self, crate: dict, origin: Pos, pos: Pos) -> None:
        trap = next((trap for trap in self.depth.traps
                     if pos_of(trap) == pos and trap["type"].startswith("BOUNCE")), None)
        if trap is None:
            return
        vector = self._bounce_vector(trap, origin, pos)
        landing = pos[0] + vector[0], pos[1] + vector[1]
        target = f"crate:{crate.get('id', 'unknown')}"
        self._emit("TRAP_TRIGGER", pos, type=trap["type"], target=target)
        sliding = self._crate_slides.pop(pos, None)
        if landing != self.player.pos and self._can_player_enter(landing):
            crate["x"], crate["y"] = landing
            self.ledger.move_container(self.turn_id, pos, landing)
            self._emit("FORCED_MOVE", landing, source=trap["type"], target=target)
        if sliding is not None:
            self._crate_slides[pos_of(crate)] = _DIRECTIONS_BY_VECTOR.get(vector, vector)

    def _exit(self, reason: str) -> None:
        if reason != "STAIRS":
            self.player.reset_chain()
        self._transition = reason
        self.exit_reason = reason
        self._emit(reason, self.player.pos, perceived=True)

    def _place_bomb(self, pos: Pos, source: str) -> None:
        # Native BombLit remains on the floor at counter zero and explodes on the next beat.
        self.depth.active_bombs.append({"x": pos[0], "y": pos[1], "source": source, "fuse": 3})
        self._emit("BOMB_PLACED", pos, source=source)

    def _trigger_trap(self, entity, before: Pos, *, forced: bool, is_player: bool) -> None:
        if not is_player and entity.immune_to_traps:
            return
        pos = entity.pos
        trap = next((trap for trap in self.depth.traps if pos_of(trap) == pos), None)
        if trap is None:
            return
        kind = trap["type"]
        if kind == "BOMB_TRAP" and not is_player:
            return
        subtype = trap.get("native_subtype")
        if trap.get("native_type") == 8 and trap.get("entity_type") == f"TravelRune{subtype}":
            if is_player and not forced:
                self._pending_travel_rune = pos, self.turn_id + _TRAP_IDLE_PULSES
                self._emit("TRAP_ARMED", pos, type=kind, target="player")
            return
        if kind == "SPIKE" and is_player:
            if self._pending_spike is None:
                self._pending_spike = pos, self.turn_id + _TRAP_IDLE_PULSES
                self._emit("TRAP_ARMED", pos, type=kind, target="player")
            return
        if kind == "TRAPDOOR":
            deadline = self.turn_id + _TRAP_IDLE_PULSES
            if is_player:
                if self._pending_trapdoor is None:
                    self._pending_trapdoor = pos, deadline
                    self._emit("TRAP_ARMED", pos, type=kind, target="player")
            else:
                self._pending_enemy_trapdoors[entity.id] = pos, deadline
            return
        self._emit("TRAP_TRIGGER", pos, type=kind, target="player" if is_player else entity.id)
        if kind == "SPIKE":
            receive_hit(self, entity, 4, "spike", origin=pos)
        elif kind == "BOMB_TRAP":
            self.depth.traps.remove(trap)
            self._place_bomb(pos, "trap")
        elif kind in {"TEMPO_UP", "TEMPO_DOWN", "TEMPO_FAST", "TEMPO_SLOW"}:
            if is_player:
                self.tempo = 1.125 if kind in {"TEMPO_UP", "TEMPO_FAST"} else 0.875
        elif kind.startswith("BOUNCE"):
            if forced:
                return
            # Complete the same public trigger after resolving the actual displacement.
            player_trigger = self._player_view.events[-1] if is_player else None
            vector = self._bounce_vector(trap, before, pos)
            landing = pos[0] + vector[0], pos[1] + vector[1]
            if not is_player and landing == self.player.pos:
                _strike(self, entity)
                return
            if (self._can_player_enter(landing) if is_player else self._can_enemy_enter(entity, landing)):
                if is_player:
                    self._collect_coins()
                self._emit("FORCED_MOVE", landing, source=kind, target="player" if is_player else entity.id)
                if is_player:
                    self._enter_player(landing, forced=True)
                else:
                    self._move_enemy(entity, landing, forced=True, bounced=True)
            if player_trigger is not None:
                self._player_view.complete_bounce(player_trigger, pos, self.player.pos)
        else:
            self._require("trap_effect_unknown", pos=pos, trap=kind)

    def _pending_trap_ready(self, action: str, deadline: int) -> bool:
        return action in MOVE_DIRECTIONS or action.startswith("THROW_") or self.turn_id >= deadline

    def _trigger_pending_travel_rune(self, action: str) -> None:
        if self._pending_travel_rune is None:
            return
        pos, deadline = self._pending_travel_rune
        if not self._pending_trap_ready(action, deadline):
            return
        self._pending_travel_rune = None
        source = next((trap for trap in self.depth.traps if pos_of(trap) == pos), None)
        if source is None or self.player.pos != pos:
            return
        partners = [pos_of(trap) for trap in self.depth.traps
                    if trap.get("entity_type") == source["entity_type"] and trap["type"] == source["type"]
                    and pos_of(trap) != pos]
        if len(partners) != 1:
            self._require("travel_rune_pair_unverified", pos=pos, rune=source["entity_type"])
        destination = partners[0]
        if not self._can_player_enter(destination):
            self._blocked_travel_rune(pos, source["entity_type"])
            return
        if not _same_native_segment(self, pos, destination):
            self._switch_travel_segment(pos, destination)
        self._emit("TRAP_TRIGGER", pos, type=source["type"], target="player")
        self._emit("FORCED_MOVE", destination, source=source["type"], target="player")
        self._enter_player(destination, forced=True)

    def _blocked_travel_rune(self, pos: Pos, native_type: str) -> None:
        self._require("travel_rune_destination_blocked", pos=pos, rune=native_type)

    def _switch_travel_segment(self, origin: Pos, destination: Pos) -> None:
        for enemy in self.depth.enemies:
            if enemy.kind not in DEFINITIONS:
                continue
            if enemy.active and _same_native_segment(self, enemy.pos, origin):
                enemy.active = False
                self._travel_suspended_enemies.add(enemy.id)
            elif enemy.id in self._travel_suspended_enemies and _same_native_segment(self, enemy.pos, destination):
                enemy.active = True
                self._travel_suspended_enemies.remove(enemy.id)

    def _trigger_pending_spike(self, action: str) -> None:
        if self._pending_spike is None:
            return
        pos, deadline = self._pending_spike
        if not self._pending_trap_ready(action, deadline):
            return
        self._pending_spike = None
        if any(trap["type"] == "SPIKE" and pos_of(trap) == pos for trap in self.depth.traps):
            self._emit("TRAP_TRIGGER", pos, type="SPIKE", target="player")
            self._damage_player(4, "spike")

    def _preempt_trapdoor(self, action: str) -> bool:
        if self._pending_trapdoor is None:
            return False
        pos, deadline = self._pending_trapdoor
        if not self._pending_trap_ready(action, deadline):
            return False
        self._pending_trapdoor = None
        if not any(trap["type"] == "TRAPDOOR" and pos_of(trap) == pos for trap in self.depth.traps):
            return False
        self._emit("TRAP_TRIGGER", pos, type="TRAPDOOR", target="player")
        return True

    def _tick_enemy_descents(self, action: str) -> None:
        if not self._pending_enemy_trapdoors and not self._enemy_descents:
            return
        for enemy in list(self.depth.enemies):
            descent = self._enemy_descents.get(enemy.id)
            if descent is not None:
                if self.turn_id >= descent[1]:
                    del self._enemy_descents[enemy.id]
                    self.depth.enemies.remove(enemy)
                    self._unlock_stairs_when_guard_leaves(enemy)
                continue
            pending = self._pending_enemy_trapdoors.get(enemy.id)
            if pending is None or not self._pending_trap_ready(action, pending[1]):
                continue
            pos, _ = self._pending_enemy_trapdoors.pop(enemy.id)
            if enemy.pos == pos and any(trap["type"] == "TRAPDOOR" and pos_of(trap) == pos
                                        for trap in self.depth.traps):
                completion = self.turn_id + _NPC_DESCENT_BEATS[self.depth.depth]
                self._enemy_descents[enemy.id] = self.turn_id, completion
                self._emit("TRAP_TRIGGER", pos, type="TRAPDOOR", target=enemy.id)

    def _bounce_vector(self, trap: dict, before: Pos, pos: Pos) -> Pos:
        subtype = trap.get("native_subtype")
        if type(subtype) is int:
            if 0 <= subtype < len(_BOUNCE_VECTORS):
                return _BOUNCE_VECTORS[subtype]
            if subtype == 8:
                return pos[0] - before[0], pos[1] - before[1]
            if subtype in (9, 10) and "runtime_direction" not in trap:
                self._require("rotating_bounce_phase_unknown", pos=pos, subtype=subtype)
        direction = trap.get("runtime_direction") or trap.get("direction") or trap["type"].removeprefix("BOUNCE_")
        try:
            return VECTORS[Direction(direction.upper())]
        except (AttributeError, ValueError):
            self._require("bounce_direction_unknown", pos=pos, trap=trap["type"])

    def _rotate_traps(self) -> None:
        for trap in self.depth.traps:
            subtype = trap.get("native_subtype")
            if subtype not in (9, 10) or "runtime_direction" not in trap or pos_of(trap) not in self._visibility.visible:
                continue
            order = (Direction.RIGHT, Direction.DOWN, Direction.LEFT, Direction.UP)
            step = 1 if subtype == 10 else -1
            index = order.index(Direction(trap["runtime_direction"]))
            trap["runtime_direction"] = order[(index + step) % len(order)]

    def _move_enemy(self, enemy: ClassicEnemy, pos: Pos, *, forced: bool = False, bounced: bool = False) -> None:
        before = enemy.pos
        enemy.x, enemy.y = pos
        enemy_moved(enemy, before, pos, forced=forced)
        if hasattr(enemy, "in_water"):
            enemy.in_water = self.depth.tile_at(pos) in "~w" and not enemy.floating
        self._emit("ENEMY_MOVE", pos, target=f"enemy:{enemy.id}")
        self._entries.append((enemy, before, pos, bounced, False))

    def _enter_player(self, pos: Pos, *, forced: bool = False) -> bool:
        for obj in self._objects:
            if pos_of(obj) != pos:
                continue
            native_type = str(obj.get("native_type", ""))
            if native_type.casefold().startswith(("shrine", "transactiontile", "trap")):
                self._require("deferred_native_object_interaction", pos=pos, native_type=native_type)
            if self.source_kind == "native_generator":
                self.note_gap("unresolved_native_placeholder_reached", pos=pos, native_type=native_type)
        before = self.player.pos
        self._previous_player_pos = before
        self._previous_player_water = self.player.in_water
        self.player.move_to(pos)
        if self.depth.tile_at(pos) == ">" and self.depth.opening.get("stairs_interaction", "step") == "step":
            self._stairs_requested = True
        self._emit("PLAYER_MOVE", pos, target="player", perceived=True)
        player_moved(self, before, pos)
        self._refresh_observation()
        self.player.in_water = self.depth.tile_at(pos) in "~w"
        if self.player.in_water:
            self._emit("WATER_ENTER", pos, target="player", perceived=True)
        self._entries.append((self.player, before, pos, forced, True))
        return True
    def _move_player(self, destination: Pos) -> bool:
        if not self._can_player_enter(destination):
            return False
        return self._enter_player(destination, forced=True)

    def _drop_mimic_item(self, enemy: ClassicEnemy) -> bool:
        opening = next((row for row in self._floor_data[self.depth.depth - 1]["enemies"]
                        if row["id"] == enemy.id), {})
        drops = opening.get("contents")
        if drops is None and isinstance(opening.get("drop"), dict):
            drops = [opening["drop"]]
        if not isinstance(drops, list) or any(not isinstance(drop, dict) for drop in drops):
            self.note_gap("mimic_contents_unrecorded", pos=enemy.pos, enemy_id=enemy.id)
            return False
        for drop in drops:
            if drop.get("kind") == "COINS":
                self.ledger.spawn(self.turn_id, enemy.pos, drop["amount"], "mimic")
            self._drop_at(enemy.pos, drop)
        return bool(drops)

    def _miss(self) -> None:
        self.player.reset_chain()
        self._emit("MISS_BEAT", self.player.pos, perceived=True)

    def _throw(self, direction: Direction) -> None:
        player = self.player
        if not player.weapon.throwable:
            self._miss()
            return
        player.facing = direction
        player.throw_prepared = False
        held = player.weapon
        damage = player.weapon_damage
        player.equip_weapon(FISTS)
        origin = pos = player.pos
        dagger = self._dagger_throw_rule and held.name in _DAGGER_THROW_WEAPONS
        if dagger:
            first = advance(origin, direction)
            blockers = {pos_of(chest) for chest in self.depth.chests if chest.get("container_kind") != "crate"}
            blockers.update(pos_of(obj) for obj in self._objects if obj.get("native_type") == "PreBossBarrier")

            def blocks_throw(cell: Pos) -> bool:
                return cell in blockers or self.depth.tile_at(cell) not in WALKABLE

            # The original gathers the path and victims before applying hits.
            targets = []
            for pos in dagger_throw_cells(origin, direction, blocks_throw):
                enemy = self.enemy_at(pos, include_intangible=True)
                if enemy is not None:
                    targets.append(enemy)
            if pos != origin:
                crate = next((crate for crate in self.depth.chests
                              if crate.get("container_kind") == "crate" and pos_of(crate) == first), None)
                if crate is not None:
                    self._move_crate(crate, direction)
            for enemy in targets:
                receive_hit(self, enemy, damage, "throw", origin=origin, direction=direction)
        else:
            while self.depth.tile_at(advance(pos, direction)) in WALKABLE:
                pos = advance(pos, direction)
                enemy = self.enemy_at(pos, include_intangible=True)
                if enemy is not None and receive_hit(self, enemy, damage, "throw", origin=origin, direction=direction):
                    break
        if not dagger:
            if pos == origin:
                player.equip_weapon(held)
                self._miss()
                return
            self.note_gap("throw_hit_landing_order", pos=pos)
        drop = {"kind": "WEAPON", "native_type": held.name, "weapon": held.weapon}
        if pos == origin:
            drop["suppress_pickup"] = "until_exit"
        self._drop_at(pos, drop)
        self._emit("THROW", pos, weapon=held.name, direction=direction, perceived=True)

    def _player_attack(self, direction: Direction, first: Pos, tile: str) -> bool:
        player = self.player
        if player.weapon is FISTS and not self.fists_can_attack:
            return False
        pattern = player.weapon.pattern
        origin = player.pos
        dx, dy = VECTORS[direction]

        def offset(forward: int, left: int = 0) -> Pos:
            return origin[0] + forward * dx + left * dy, origin[1] + forward * dy - left * dx

        positions = [first]
        piercing = False
        if pattern == "sweep":
            positions.extend([offset(1, 1), offset(1, -1)])
        elif pattern in {"line", "reach", "lunge"} and tile in WALKABLE:
            positions.append(offset(2))
        elif pattern == "cat":
            positions.extend(offset(forward, left) for forward, left in ((1, 1), (1, -1), (0, 1), (0, -1)))
        elif pattern == "whip":
            positions.extend(offset(1, left) for left in (1, -1, 2, -2))
        elif pattern == "flail":
            positions = [offset(forward, left) for forward, left in ((1, 1), (0, 1), (1, -1), (0, -1), (1, 0))]
        elif pattern == "blunderbuss" and player.weapon_ammo:
            piercing = True
            positions = []
            open_lanes = {0}
            for distance in range(1, 4):
                candidates = range(distance - 1, -distance, -1)
                previous_width = max(0, distance - 2)
                open_lanes = {lane for lane in candidates
                              if max(-previous_width, min(previous_width, lane)) in open_lanes
                              and self.depth.tile_at(offset(distance, lane)) in WALKABLE}
                positions.extend(offset(distance, lane) for lane in candidates if lane in open_lanes)
        elif pattern == "bow" or (pattern in {"crossbow", "rifle"} and player.weapon_ammo):
            piercing = bool(player.weapon_ammo)
            positions = []
            reach = {"bow": 3, "crossbow": 4, "rifle": max(self.depth.width, self.depth.height)}[pattern]
            for distance in range(1, reach + 1):
                point = offset(distance)
                if self.depth.tile_at(point) not in WALKABLE:
                    break
                positions.append(point)

        targets = [self.enemy_at(pos, include_intangible=True) for pos in positions]
        lunge = (pattern == "lunge" and len(targets) == 2 and targets[0] is None
                 and targets[1] is not None and self._can_player_enter(first))
        if lunge:
            self._enter_player(first)
        elif pattern == "lunge":
            targets = targets[:1]
        recoil = pattern in {"blunderbuss", "rifle"} and piercing
        multi = pattern in {"sweep", "line", "flail"} or recoil
        damage = player.weapon_damage * (2 if lunge else 1)
        hit = False
        for target in targets:
            if target is None or (player.pos == target.pos and target.solid):
                continue
            target_pos = target.pos
            landed = receive_hit(self, target, damage, "weapon",
                                 origin=player.pos, direction=direction, piercing=piercing,
                                 knockback=pattern == "flail")
            if not landed:
                continue
            hit = True
            if pattern == "cat" and target_pos != first and self._can_player_enter(first):
                self._enter_player(first)
            if not multi:
                break
        if hit and piercing:
            player.weapon_ammo -= 1
            if recoil:
                self._move_player(offset(-1))
        return hit or lunge

    def _player_move(self, direction: Direction) -> None:
        player = self.player
        player.facing = direction
        if player.grabbed_by is not None and handle_grabbed_input(self, direction, player.weapon_damage):
            return
        if player.throw_prepared:
            self._throw(direction)
            return
        if player.in_water:
            player.in_water = False
            if self.depth.tile_at(player.pos) == "~":
                self._dry_water(player.pos)
            self._emit("WATER_ESCAPE", player.pos, perceived=True)
            return
        first = advance(player.pos, direction)
        tile = self.depth.tile_at(first)
        if self._player_attack(direction, first, tile):
            return
        chest = next((item for item in self.depth.chests if pos_of(item) == first), None)
        if chest is not None:
            if chest.get("container_kind") == "crate":
                if not self._move_crate(chest, direction):
                    if chest.get("native_type") == "Crate2":
                        self._crate_push = chest, direction
                    else:
                        self._emit("CRATE_BLOCKED", first, perceived=True)
            else:
                self._open_chest(chest)
        elif tile in "+=":
            self._door(first, tile)
        elif tile == "k":
            self._require("locked_door_interaction", pos=first)
        elif tile == "?":
            self._require("terrain_identity_unknown", pos=first)
        elif tile in WALKABLE and self._can_player_enter(first):
            self._enter_player(first)
        elif not self._dig(first, player.shovel.power, "WALL_DUG"):
            self._miss()

    def _player_action(self, action: str) -> None:
        player = self.player
        if action == "WAIT":
            # Native level entry protects idle pulses until the first non-idle action.
            if not self._idle_chain_immunity:
                player.reset_chain()
            return
        self._idle_chain_immunity = False
        if action in MOVE_DIRECTIONS:
            self._player_move(MOVE_DIRECTIONS[action])
        elif action == "USE_STAIRS" and self.depth.tile_at(player.pos) == ">":
            self._stairs_requested = True
        elif player.grabbed_by is not None:
            self._miss()
        elif action == "USE_BOMB" and player.bombs > 0:
            player.bombs -= 1
            self._place_bomb(player.pos, "player")
        elif action == "USE_FOOD" and player.food is not None:
            food = player.food
            healed = min(player.max_hp - player.hp, food.power)
            player.hp += healed
            player.invulnerable_turns = max(player.invulnerable_turns, 1)
            player.food = None
            self._emit("FOOD_USED", player.pos, amount=healed, item=food.name, perceived=True)
        elif action in {"RELOAD", "PREPARE_THROW"} and player.weapon.ammo_capacity:
            if player.weapon_ammo == player.weapon.ammo_capacity:
                self._miss()
            else:
                player.weapon_ammo = min(player.weapon.ammo_capacity, player.weapon_ammo + player.weapon.ammo_per_reload)
                self._emit("RELOAD", player.pos, weapon=player.weapon.name, perceived=True)
        elif action == "PREPARE_THROW" and player.weapon.throwable:
            player.throw_prepared = not player.throw_prepared
            if not self._dagger_throw_rule or player.weapon.name not in _DAGGER_THROW_WEAPONS:
                self.note_gap("throw_preparation_beat_unverified", pos=player.pos)
            self._emit("THROW_PREPARED", player.pos, active=player.throw_prepared, perceived=True)
        elif action.startswith("THROW_") and player.weapon.throwable:
            self._throw(Direction(action.removeprefix("THROW_")))
        else:
            self._miss()

    def _tick_bombs(self, existing: tuple[dict, ...]) -> None:
        for bomb in existing:
            bomb["fuse"] -= 1
        for bomb in existing:
            if bomb["fuse"] <= 0 and any(item is bomb for item in self.depth.active_bombs):
                self.depth.active_bombs[:] = [item for item in self.depth.active_bombs if item is not bomb]
                self._explode(bomb)
                if self.done:
                    return

    def _destroy_old_drops(self, area: list[Pos]) -> None:
        for pos in area:
            stack = [item for item in self.depth.ground_items if pos_of(item) == pos]
            destroyed = {
                id(item) for item in stack
                if item.get("dropped") and item.get("destructible", True) and not item.get("suppress_pickup")
            }
            if not destroyed:
                continue
            coins = [item for item in stack if item.get("kind") == "COINS"]
            destroyed_coins = {index for index, item in enumerate(coins) if id(item) in destroyed}
            if destroyed_coins:
                self.ledger.destroy_ground(self.turn_id, pos, destroyed_coins)
            for item in stack:
                if id(item) in destroyed:
                    self.depth.ground_items.remove(item)
                    self._emit("ITEM_DESTROYED", pos, item=item)

    def _blast_shop_stock(self, area: list[Pos]) -> None:
        for offer in self.depth.stock:
            if pos_of(offer) in area:
                self._require("shelf_blast_interaction", pos=pos_of(offer), stock_id=offer["id"])

    def _explode(self, bomb: dict) -> None:
        pos = pos_of(bomb)
        x, y = pos
        area = [(column, row) for row in range(y - 1, y + 2) for column in range(x - 1, x + 2)
                if self.depth.inside((column, row))]
        # Killing the grabber can release Cadence during this explosion.
        player_covered = self.player.pos in area and self._grabber_covers_hazard()
        self._emit("EXPLOSION", pos, tiles=area, source=bomb["source"])
        self.note_gap("bomb_ai_priority_and_fuse_unverified", pos=pos)
        self._destroy_old_drops(area)
        if not self._legacy_blast_traps:
            for trap in list(self.depth.traps):
                trap_pos = pos_of(trap)
                if trap_pos in area and not trap["type"].startswith("NATIVE_TRAP_"):
                    self.depth.traps.remove(trap)
                    self._emit("TRAP_DESTROYED", trap_pos)
        for destination in area:
            tile = self.depth.tile_at(destination)
            if tile in "+=~-":
                self._doors.pop(destination, None)
                self._change_tile(destination, ".", "TERRAIN_BLASTED")
                if destination == self.player.pos:
                    self.player.in_water = False
            elif tile == "i":
                self._change_tile(destination, "~", "ICE_MELTED")
            else:
                self._dig(destination, 4, "TERRAIN_BLASTED")
        for chest in list(self.depth.chests):
            if pos_of(chest) in area:
                self._open_chest(chest, explosive=True)
        self._blast_shop_stock(area)
        cause = f"{bomb['source']}_bomb"
        for enemy in list(self.depth.enemies):
            if enemy.pos in area:
                receive_hit(self, enemy, 4, cause, origin=pos)
        if self.player.pos in area and not player_covered:
            self._damage_player(4, cause, self_damage=bomb["source"] == "player")

    def _tick_traps(self) -> None:
        cursor = 0
        while not self.done and self._transition is None and cursor < len(self._entries):
            entity, before, entered, forced, is_player = self._entries[cursor]
            cursor += 1
            if isinstance(entity, dict):
                if entity in self.depth.chests and pos_of(entity) == entered:
                    self._bounce_crate(entity, before, entered)
                continue
            if entity.pos != entered or (not is_player and entity not in self.depth.enemies):
                continue
            self._trigger_trap(entity, before, forced=forced, is_player=is_player)

    def _settle_floor_effects(self) -> None:
        pass

    def _timer(self) -> None:
        self.beat += 1
        countdown = self.depth.opening.get("song_end_beat")
        if countdown is None and self._beatmap_index(self.beat) >= self.depth.max_beats:
            if not self.allow_unverified:
                self._require("native_song_end_beat_unrecorded", pos=self.player.pos)
            self.note_gap("native_song_end_beat_unrecorded", pos=self.player.pos)
            countdown = self.beat
        if countdown is not None and self.beat >= countdown:
            self._exit("SONG_END")

    def _refresh_observation(self, *, next_turn_ready: bool = False) -> None:
        if not self._visibility.native_light_recorded:
            self.note_gap("visibility_after_state_change", pos=self.player.pos)
        self._visibility.refresh(self.player.pos)
        self._player_view.refresh()
        update_enemy_visibility(self, initial=next_turn_ready)

    def _entities(self, subjective: bool) -> dict:
        def visible(item: dict) -> bool:
            return not subjective or pos_of(item) in self._visibility.visible

        enemies, mimics = [], []
        for enemy in self.depth.enemies:
            if subjective and enemy.pos not in self._visibility.visible:
                continue
            item = enemy.observation() if subjective else asdict(enemy)
            if not subjective and isinstance(item.get("reported_gaps"), set):
                item["reported_gaps"] = sorted(item["reported_gaps"])
            if item is None:
                continue
            if subjective and item.get("type") in _MIMIC_TYPES:
                mimics.append(item)
            else:
                enemies.append(item)
        chests = [
            {key: value for key, value in chest.items() if not subjective or key != "drop"}
            for chest in self.depth.chests if visible(chest)
        ]
        return {
            "enemies": enemies, "chests": chests + mimics,
            "ground_items": [
                {key: value for key, value in item.items() if key not in {"dropped", "destructible", "suppress_pickup"}}
                for item in self.depth.ground_items if visible(item)
            ],
            "active_bombs": [item.copy() for item in self.depth.active_bombs if visible(item)],
            "shop_stock": [item.copy() for item in self.depth.stock if visible(item)],
        }

    def _view(self, turn_id: int, beat: int) -> dict:
        return {
            "type": "turn", "schema_version": NATIVE_TURN_SCHEMA, "mode": "classic-local",
            "source_kind": self.source_kind, "turn_id": turn_id, "depth": self.depth.depth,
            "beat": beat, "max_beats": self.depth.max_beats, "beatmap_index": self._beatmap_index(beat),
            "width": self.depth.width, "height": self.depth.height, "origin": list(self.depth.origin),
            "player": self.player.snapshot(), "tiles": self._visibility.rows(),
            "descending": self._pending_descent,
            "visible": coordinates(self._visibility.visible),
            "traps": [trap.copy() for _, trap in sorted(self._visibility.known_traps.items())],
            "last_events": deepcopy(self._last_events), "tempo": self.tempo,
            **self._entities(subjective=True),
        }

    def _beatmap_index(self, beat: int) -> int:
        return self.depth.opening.get("beatmap_start_index", 0) + beat - self.depth.opening.get("beat", 0)

    def observe(self) -> dict:
        """Private diagnostic state retained for original-game comparisons."""
        if self.done:
            raise RuntimeError("game is over")
        return self._view(self.turn_id, self.beat)

    def observe_player(self) -> dict:
        if self.done:
            raise RuntimeError("game is over")
        return self._player_view.turn(self.turn_id, self.beat)

    def _snapshot(self) -> dict:
        explored, visible = self._visibility.masks()
        return {
            "player": self.player.snapshot(), "true_tiles": self.depth.rows(),
            "explored_mask": explored, "visible_mask": visible,
            "traps": deepcopy(self.depth.traps), "changed_native_tiles": coordinates(self._changed_tiles),
            "entity_rng": {str(enemy_id): list(state) for enemy_id, state in self._entity_rng.items()},
            **self._entities(subjective=False),
        }

    def compute_state_hash(self) -> str:
        player = asdict(self.player)
        if player["torch"] is None:
            del player["torch"]
        return _digest({
            "source": self.source_hash, "depth": self.depth.depth, "beat": self.beat,
            **({"idle_chain_immunity": True} if self._idle_chain_immunity else {}),
            "opened_floors": self._opened_floor_hashes,
            "turn_id": self.turn_id, "player": player, "state": self._snapshot(),
            "tempo": self.tempo, "doors": sorted(self._doors.items()), "end": self.reason,
            "exit_reason": self.exit_reason, "transition": self._transition, "descending": self._pending_descent,
            "pending_trapdoor": self._pending_trapdoor,
            **({"pending_enemy_trapdoors": sorted(self._pending_enemy_trapdoors.items())}
               if self._pending_enemy_trapdoors else {}),
            **({"enemy_descents": sorted(self._enemy_descents.items())} if self._enemy_descents else {}),
            **({"pending_travel_rune": self._pending_travel_rune} if self._pending_travel_rune else {}),
            **({"travel_suspended_enemies": sorted(self._travel_suspended_enemies)}
               if self._travel_suspended_enemies else {}),
            **({"pending_spike": self._pending_spike} if self._pending_spike is not None else {}),
            **({"crate_slides": sorted(self._crate_slides.items())} if self._crate_slides else {}),
            "draw_index": self._draw_index, "entity_rng": sorted(self._entity_rng.items()),
            "sandbox_rng": self._rng.getstate(), "ground_items": self.depth.ground_items,
            "last_events": self._last_events, "gaps": self._gaps, "total_kills": self.total_kills,
            "known_tiles": self._visibility.rows(), "wall_gold": sorted(self.depth.wall_gold.items()),
            "field_of_view": coordinates(self._visibility.field_of_view),
            "visible_and_lit": coordinates(self._visibility.visible_and_lit),
        })

    def _verified_next_floor(self, current_action: str) -> dict:
        index = self.depth.depth
        baseline = self._floor_data[index]
        opening = baseline.get("native", {}).get("opening") or baseline.get("opening") or {}
        if opening.get("entry_reason") != "FIXED_REFERENCE_START":
            return opening
        history = {depth["depth"]: [frame["action"] for frame in depth["frames"]]
                   for depth in self._history}
        history[index].append(current_action)
        prior_exits = {
            depth["depth"]: depth["frames"][-1]["exit_reason"] for depth in self._history[:-1]
        }
        action_hash = _digest({"actions": history, "preceding_exits": prior_exits, "exit": self._transition})
        destination = str(index + 1)
        cached = self._acquired.get(destination)
        if cached is None or cached.get("action_hash") != action_hash:
            if self._floor_opener is None:
                return opening
            try:
                observed = self._floor_opener(history, index, reason=self._transition, previous_reasons=prior_exits)
            except TimeoutError:
                raise
            except (OSError, ValueError, RuntimeError) as error:
                observed = {"acquisition_error": str(error)}
            cached = {**observed, "action_hash": action_hash}
            self._acquired[destination] = deepcopy(cached)
            self.source["acquired_openings"] = self._acquired
        if "acquisition_error" in cached:
            self._require("native_opening_acquisition_failed", pos=self.player.pos, detail=cached["acquisition_error"])
        if not isinstance(cached.get("floor"), dict) or not isinstance(cached.get("departure_player"), dict):
            self._require("native_opening_acquisition_invalid", pos=self.player.pos)
        actual = cached["departure_player"]
        predicted = self.player.snapshot()
        mapping = {"hp": "hp", "max_hp": "max_hp", "coins": "gold", "bombs": "bombs",
                   "weapon_item": "weapon", "shovel": "shovel", "food": "food", "armor": "armor",
                   "facing": "facing", "chain_streak": "chain_streak", "multiplier": "multiplier",
                   "invulnerable_turns": "invulnerable_turns", "in_water": "in_water"}
        mismatch = {native_key: {"expected": predicted[key], "original": actual.get(native_key)}
                    for key, native_key in mapping.items()
                    if native_key not in actual
                    or (actual[native_key] if actual[native_key] is not False
                        or native_key not in {"armor", "food"} else None) != predicted[key]}
        if actual.get("torch") != predicted.get("torch") and (actual.get("torch") or predicted.get("torch")):
            mismatch["torch"] = {"expected": predicted.get("torch"), "original": actual.get("torch")}
        if actual.get("weapon_ammo") != predicted.get("weapon_ammo"):
            mismatch["weapon_ammo"] = {"expected": predicted.get("weapon_ammo"), "original": actual.get("weapon_ammo")}
        absolute = [self.player.x + self.depth.origin[0], self.player.y + self.depth.origin[1]]
        if [actual.get("x"), actual.get("y")] != absolute:
            mismatch["position"] = {"expected": absolute, "original": [actual.get("x"), actual.get("y")]}
        if mismatch:
            self._require("native_departure_player_mismatch", pos=self.player.pos, fields=mismatch)
        next_floor = cached["floor"]
        next_opening = next_floor.get("native", {}).get("opening") or {}
        if next_floor.get("depth") != index + 1 or next_opening.get("entry_reason") != self._transition:
            self._require("native_opening_acquisition_invalid", pos=self.player.pos)
        next_torch = next_opening.get("player", {}).get("torch")
        if (next_torch or None) != predicted.get("torch"):
            self._require("native_opening_acquisition_invalid", pos=self.player.pos,
                          torch={"expected": predicted.get("torch"), "original": next_torch})
        self._floor_data[index] = deepcopy(next_floor)
        return next_opening

    def step(self, decision: TurnDecision | str, *, hold_stairs: bool = False, hold_descent: bool = False) -> dict:
        if self.done:
            raise RuntimeError("game is over")
        if isinstance(decision, TurnDecision) and decision.terminal_reason:
            self.finish(str(decision.terminal_reason))
            return {}
        action = str(decision.action) if isinstance(decision, TurnDecision) else decision
        if action not in ACTIONS:
            raise ValueError(f"unsupported Classic action {action!r}")
        if type(hold_stairs) is not bool:
            raise ValueError("hold_stairs must be a JSON boolean")
        if type(hold_descent) is not bool:
            raise ValueError("hold_descent must be a JSON boolean")
        turn, beat = self.turn_id, self.beat
        observation = self.observe()
        player_observation = self.observe_player()
        self._player_view.events.clear()
        self._pre_action_lit = frozenset(self._visibility.visible_and_lit)
        self._events = []
        self._last_events = []
        self._knocked_back.clear()
        self._entries: list[tuple] = []
        self._crate_push: tuple[dict, Direction] | None = None
        crate_slides, self._crate_slides = self._crate_slides, {}
        self._stairs_requested = False
        old_player_pos = self.player.pos
        was_descending = self._pending_descent
        self._previous_player_pos = old_player_pos
        self._previous_player_water = self.player.in_water
        # The original bomb-use result preserves the previous position read by apparitions.
        if action != "USE_BOMB":
            for enemy in self.depth.enemies:
                if enemy.native_id == 13 and not enemy.appeared:
                    enemy.last_player_move = None
        old_tiles = self.depth.rows()
        bombs = tuple(self.depth.active_bombs)
        try:
            if not was_descending:
                self._trigger_pending_spike(action)
                self._tick_enemy_descents(action)
            if not self.done:
                self.player.invulnerable_turns = max(0, self.player.invulnerable_turns - 1)
                self._trapdoor_requested = self._preempt_trapdoor(action)
                if was_descending or self._trapdoor_requested:
                    if action in MOVE_DIRECTIONS:
                        self.player.facing = MOVE_DIRECTIONS[action]
                    self._emit("DESCENT_INPUT", self.player.pos, action=action, perceived=True)
                else:
                    self._trigger_pending_travel_rune(action)
                    self._player_action(action)
            # Animation inputs update Cadence's facing while the departing floor is inactive.
            if not self.done and not was_descending:
                self._tick_bombs(bombs)
            # Fatal spike and bomb effects prevent further player actions,
            # but the original still settles this beat's enemy queue.
            if (not self.done or self.reason == "DIED") and not was_descending:
                self._advance_crate_slides(crate_slides)
                # Expired vacant doors can close before enemies move. The timer advances after their queue settles.
                self._close_metal_doors(tick=False)
                if self.depth.rows() != old_tiles or self._visibility.light_sources_changed():
                    self._refresh_observation()
                resolve_enemies(self)
                self._settle_crate_push()
                self._close_metal_doors(tick=True)
            if not self.done and self._trapdoor_requested:
                self._exit("TRAPDOOR")
            if not self.done and not was_descending and self.depth.tile_at(self.player.pos) == ">":
                if (self._stairs_requested
                        or (self.depth.opening.get("stairs_interaction", "step") == "step"
                            and old_player_pos != self.player.pos)):
                    self._exit("STAIRS")
            if not self.done and self._transition is None:
                self._tick_traps()
                self._rotate_traps()
                if (self._transition is None and self.depth.tile_at(self.player.pos) == ">"
                        and self.depth.opening.get("stairs_interaction", "step") == "step"
                        and old_player_pos != self.player.pos):
                    self._exit("STAIRS")
            if not was_descending:
                self._settle_floor_effects()
            if not self.done and self._transition is None:
                self._pickup()
                self._timer()
            if self._transition == "STAIRS" or (self.reason == "DIED" and self.player.pos != old_player_pos):
                self._collect_coins()
            if self._transition in {"STAIRS", "TRAPDOOR"} or was_descending:
                self.beat += 1
            if self._transition in _ENTRY_END:
                self._pending_descent = hold_descent or (hold_stairs and self._transition == "STAIRS")
                if self.depth.depth == 3 and not self._pending_descent:
                    self.reason = "CLEARED" if self._transition == "STAIRS" else self._transition
            if self._transition is not None and not self.done and not self._pending_descent:
                if self.depth.depth >= len(self._floor_data):
                    self._require("next_floor_opening_unrecorded", pos=self.player.pos, cause=self._transition)
                opening = self._verified_next_floor(action)
                entry_reason = opening.get("entry_reason")
                if self._transition in {"TRAPDOOR", "SONG_END"} and entry_reason != self._transition:
                    self._require("penalty_room_opening_unrecorded", pos=self.player.pos, cause=self._transition)
                if entry_reason is not None and entry_reason != self._transition:
                    self._require("recorded_floor_entry_mismatch", pos=self.player.pos, cause=self._transition,
                                  captured_reason=entry_reason)
        except EvidenceStop:
            self.reason = "EVIDENCE_REQUIRED"
        if self.depth.rows() != old_tiles or self._visibility.light_sources_changed():
            self._refresh_observation(next_turn_ready=self.beat != beat)
        else:
            self._visibility.set_visible(self._visibility.visible)
            self._player_view.refresh()
        self._last_events = [
            event for event in self._events if event.get("perceived")
            or (event.get("x"), event.get("y")) in self._visibility.visible
        ]
        snapshot = self._snapshot()
        self.turn_id += 1
        self.total_beats += 1
        after = self._view(self.turn_id, self.beat)
        player_after = self._player_view.turn(self.turn_id, self.beat)
        if not self.done and self._transition is not None and not self._pending_descent:
            self.ledger.close(self._ledger_depth(), self.player.coins)
        if self.done:
            self.ledger.close(self._ledger_depth(), self.player.coins)
        frame = {
            "turn_id": turn, "beat": beat, "action": action, "think_ms": 0, "timed_out": False,
            **snapshot, "events": deepcopy(self._events), "observation": observation,
            "bot_view": after, "exit_reason": self._transition, "state_hash": self.compute_state_hash(),
            "player_observation": player_observation, "player_view": player_after,
        }
        if hold_stairs:
            frame["hold_stairs"] = True
        if hold_descent:
            frame["hold_descent"] = True
        self._history[-1]["frames"].append(frame)
        if not self.done and not self._pending_descent and self._transition in _ENTRY_END:
            self._load_floor(self.depth.depth)
        return deepcopy(frame)

    def finish(self, reason: str) -> None:
        if self.done:
            raise RuntimeError("game is over")
        if reason not in {"INPUT_EOF", "BOT_EOF", "BOT_CRASH", "BOT_IO_TIMEOUT"}:
            raise ValueError(f"unsupported transport outcome {reason!r}")
        self.reason = reason
        self.ledger.close(self._ledger_depth(), self.player.coins)

    def game_over(self) -> dict:
        if not self.done:
            raise RuntimeError("game is still running")
        return {
            "type": "game_over", "schema_version": NATIVE_TURN_SCHEMA, "cleared": self.cleared,
            "reason": self.reason, "exit_reason": self.exit_reason, "final_coins": self.player.coins,
            "depth": self.depth.depth, "total_beats": self.total_beats, "state_hash": self.compute_state_hash(),
        }

    def player_game_over(self) -> dict:
        if not self.done:
            raise RuntimeError("game is still running")
        return self._player_view.game_over()

    def _use_replay_player_observation_version(self, version: str | None) -> None:
        self._player_observation_version = version
        self._history[0]["player_observation"] = self.observe_player()

    def replay(self) -> dict:
        final = self.game_over()
        return {
            "schema_version": NATIVE_REPLAY_SCHEMA,
            "player_game_over": self.player_game_over(),
            "meta": {
                **{key: value for key, value in final.items() if key not in {"type", "schema_version"}},
                "mode": "classic-local", "bot_name": self.bot_name, "seed": self.seed,
                "source_kind": self.source_kind, "source_hash": self.source_hash,
                "depths_reached": len(self._history), "total_kills": self.total_kills, "timeouts": 0,
                "start_floor": self._start_index + 1,
                "provenance": semantic_native_provenance(self.source["provenance"]),
                "allow_unverified": self.allow_unverified,
                **({"trap_blast_rule": "retain"} if self._legacy_blast_traps else {}),
                **({"dagger_throw_rule": DAGGER_THROW_RULE} if self._dagger_throw_rule else {}),
                **({"grab_hazard_rule": GRAB_HAZARD_RULE} if self._grab_hazard_cover else {}),
                **({"player_observation_version": self._player_observation_version}
                   if self._player_observation_version is not None else {}),
                "source_gaps": deepcopy(self.source.get("unsupported", [])), "runtime_gaps": deepcopy(self._gaps),
                "parity_verified": False,
                "evidence_status": "exploration" if self.allow_unverified else "opening_reproduction_unverified",
            },
            "depths": deepcopy(self._history),
        }

    def replay_bytes(self) -> bytes:
        return _json_bytes(self.replay()) + b"\n"

    def write_replay(self, path: str | Path) -> None:
        Path(path).write_bytes(self.replay_bytes())

    def economy_report(self) -> dict:
        if not self.done:
            raise RuntimeError("game is still running")
        return {"schema_version": "classic-local-economy/v1", "source_hash": self.source_hash,
                "floors": deepcopy(self.ledger.floors)}

