"""Project the Classic player interface without serializing simulator internals."""

from __future__ import annotations

from collections import Counter
from copy import deepcopy
from typing import TYPE_CHECKING

from engine.models import Pos

from .enemy_behavior import MINOTAURS, SKELETONS, _may_act
from .equipment import equipment
from .native_mappings import type_key
from .world import coordinates, in_rect, pos_of

if TYPE_CHECKING:
    from .enemy_behavior import ClassicEnemy
    from .native_simulator import NativeClassicSimulator


PLAYER_TURN_SCHEMA = "classic-player-turn/v1"
SKELETON_TELL_OBSERVATION_VERSION = "skeleton-tell/v1"
TRAPDOOR_FALL_OBSERVATION_VERSION = "trapdoor-fall/v1"
COMBAT_CUES_OBSERVATION_VERSION = "combat-cues/v1"
HIT_SOURCE_CELL_OBSERVATION_VERSION = "combat-cues/v2"
HIT_SOURCE_TYPE_OBSERVATION_VERSION = "combat-cues/v3"
BOUNCE_FEEDBACK_OBSERVATION_VERSION = "bounce-feedback/v1"
PLAYER_OBSERVATION_VERSION = "visible-priming/v1"
_BOUNCE_FEEDBACK_VERSIONS = (BOUNCE_FEEDBACK_OBSERVATION_VERSION, PLAYER_OBSERVATION_VERSION)
_HIT_SOURCE_TYPE_VERSIONS = (HIT_SOURCE_TYPE_OBSERVATION_VERSION, *_BOUNCE_FEEDBACK_VERSIONS)
_HIT_SOURCE_VERSIONS = (HIT_SOURCE_CELL_OBSERVATION_VERSION, *_HIT_SOURCE_TYPE_VERSIONS)
_COMBAT_CUE_VERSIONS = (COMBAT_CUES_OBSERVATION_VERSION, *_HIT_SOURCE_VERSIONS)
_TRAPDOOR_FALL_VERSIONS = (TRAPDOOR_FALL_OBSERVATION_VERSION, *_COMBAT_CUE_VERSIONS)
PLAYER_OBSERVATION_VERSIONS = (
    SKELETON_TELL_OBSERVATION_VERSION, *_TRAPDOOR_FALL_VERSIONS,
)
_HUD_FIELDS = (
    "hp", "max_hp", "facing", "weapon", "weapon_item", "shovel", "armor", "food", "foods",
    "bombs", "coins", "multiplier", "in_water", "invulnerable", "throw_prepared",
)
_TELEGRAPHS = {"charge": "CHARGE", "fire_tell": "FIRE", "wind_tell": "WIND", "stunned": "STUNNED"}
_CHEST_APPEARANCES = {"Chest": "ChestRed", "ChestWhite": "ChestPurple"}
_MIRRORED_FORMS = frozenset({102, 204, 402, 403})
_ARM_RAISE_FORMS = SKELETONS | {105}
_BEAT_DELAY_TELL_FORMS = frozenset({1, 12})  # Blue slime and ordinary zombie.
_APPEARANCE_FLAGS = ("headless", "shield", "grabbing", "frozen")
_VISIBLE_PROPS = ("walltorch", "shrineof", "transactiontile", "shopsign", "signpost", "shopentrancesign")
_MAP_TERRAIN = {
    ".": (1, "FLOOR"), "/": (1, "FLOOR"), "-": (1, "FLOOR"), "~": (1, "WATER"),
    "w": (1, "WATER"), "i": (1, "ICE"), "f": (1, "HOT_COALS"),
    ">": (7, "STAIRS"), "<": (7, "STAIRS"),
    "#": (8, "LEVEL_BORDER"), "d": (8, "DIRT"), "s": (8, "STONE"), "c": (8, "CATACOMB"),
    "g": (8, "SHOP"), "G": (8, "SHOP"), "+": (8, "DOOR"), "k": (8, "DOOR"), "=": (8, "METAL_DOOR"),
}
_SELF_EVENTS = {
    "PLAYER_MOVE", "MISS_BEAT", "WATER_ENTER", "WATER_ESCAPE", "SHOP_RETURN", "CRATE_BLOCKED",
    "DAMAGE", "DAMAGE_BLOCKED", "DEATH", "RELEASE", "GRAB", "GRAB_STRUGGLE",
    "FOOD_USED", "PICKUP", "SHOP_PURCHASE", "SHOP_UNAFFORDABLE", "THROW_PREPARED", "THROW", "RELOAD",
    "FORCED_MOVE", "TRAP_ARMED", "TRAP_TRIGGER", "STAIRS", "TRAPDOOR", "SONG_END",
}
_VISUAL_EVENTS = {
    "DOOR_OPENED", "DOOR_CLOSED", "WALL_DUG", "TERRAIN_BLASTED", "ICE_MELTED", "WATER_DRAINED", "STAIRS_UNLOCKED",
    "BOMB_PLACED", "CHEST_OPENED", "CRATE_BROKEN",
}
_LIT_EVENTS = {
    "DEATH", "MIMIC_REVEALED", "TRAP_DESTROYED",
    "ENEMY_DISMOUNTED", "ENEMY_SHIELD_BROKEN", "ENEMY_SHIELD_BLOCKED",
    "ENEMY_BEHEADED", "ENEMY_CHARGE", "DRAGON_FIRE_TELL", "MAGE_WIND_TELL", "WRAITH_APPEARED",
}
_AREA_EFFECTS = {"EXPLOSION": "tiles", "DRAGON_FIREBALL": "cells"}


class PlayerView:
    """A floor's spawn-relative presentation and perceptible events."""

    def __init__(self, game: NativeClassicSimulator, opening_enemies: list[dict]):
        self.game = game
        self.spawn = game.depth.spawn
        self.events: list[dict] = []
        self.floor_depth = game.depth.depth
        self._arrival_turn_id = game.turn_id
        self._previous_floor = None
        departing = getattr(game, "_player_view", None)
        if departing is not None and departing.floor_depth < self.floor_depth:
            bounces = [event for event in departing.events
                       if event["kind"] == "TRAP_TRIGGER" and "landing_cell" in event]
            if bounces:
                self._previous_floor = {"depth": departing.floor_depth, "last_events": deepcopy(bounces)}
        initial_tell_ids = {
            row["id"] for row in opening_enemies
            if row.get("native_id") in _ARM_RAISE_FORMS
            and ((row.get("native_components") or {}).get("beatDelay") or {}).get("counter") == 0
        }
        self._opening_tell_deadlines = {
            enemy.id: enemy.next_action_beat for enemy in game.depth.enemies if enemy.id in initial_tell_ids
        }
        initial_delay_counters = {
            row["id"]: counter for row in opening_enemies if row.get("native_id") in _BEAT_DELAY_TELL_FORMS
            and type(counter := ((row.get("native_components") or {}).get("beatDelay") or {}).get("counter")) is int
        }
        self._opening_delay_tells = {
            enemy.id: (enemy.next_action_beat, initial_delay_counters[enemy.id] <= 0)
            for enemy in game.depth.enemies if enemy.id in initial_delay_counters
        }
        self._revealed_enemies = {enemy.id for enemy in game.depth.enemies if enemy.revealed}
        self._revealed_containers: set[Pos] = set()
        self._known_tiles: dict[Pos, tuple[str, str | None]] = {}
        self._known_traps: dict[Pos, dict] = {}
        self._known_props: set[tuple[Pos, str]] = set()
        self._minimap: dict[Pos, str] = {}
        self.refresh()

    def visible_props(self, visible: set[Pos], camera: tuple[int, int, int, int]) -> set[tuple[Pos, str]]:
        game = self.game
        sight = game._visibility
        props = set()
        for obj in game._objects:
            name = obj.get("native_type")
            if not isinstance(name, str) or not type_key(name).startswith(_VISIBLE_PROPS):
                continue
            pos = pos_of(obj)
            if (pos in visible or (type_key(name).startswith("walltorch") and in_rect(pos, camera)
                                   and sight.known_cell(pos)[0] != "?" and sight.has_render_light(pos, game.player.pos))):
                props.add((pos, name))
        return props

    def refresh(self) -> None:
        game = self.game
        sight = game._visibility
        camera = sight.camera_rect(game.player.pos)
        visible = {pos for pos in sight.visible if in_rect(pos, camera)}
        lit = visible & sight.visible_and_lit
        self._revealed_enemies.update(
            enemy.id for enemy in game.depth.enemies if enemy.solid and enemy.pos in sight.player_lit
        )
        self._revealed_containers.update(pos_of(chest) for chest in game.depth.chests if pos_of(chest) in sight.player_lit)
        self._known_tiles.update((pos, sight.known_cell(pos)) for pos in visible if sight.known_cell(pos)[0] != "?")
        for pos in lit:
            if pos in sight.known_traps:
                self._known_traps[pos] = sight.known_traps[pos]
            else:
                self._known_traps.pop(pos, None)
        self._known_props = {entry for entry in self._known_props if entry[0] not in visible}
        self._known_props.update(self.visible_props(visible, camera))
        self.refresh_minimap(camera)

    def refresh_minimap(self, camera: tuple[int, int, int, int]) -> None:
        """Compose the no-DLC minimap palette over revealed cells in the camera."""
        game = self.game
        floor = game.depth
        sight = game._visibility
        left, top, right, bottom = camera
        pixels = {}
        for y in range(top, bottom):
            for x in range(left, right):
                pos = x, y
                remembered, _ = sight.known_cell(pos)
                if remembered != "?" and (tile := _MAP_TERRAIN.get(floor.tile_at(pos))) is not None:
                    pixels[pos] = tile

        def paint(pos: Pos, depth: int, color: str) -> None:
            if pos in pixels and pixels[pos][0] < depth:
                pixels[pos] = depth, color

        for item in (*floor.ground_items, *floor.stock):
            paint(pos_of(item), 2, "ITEM")
        for obj in game._objects:
            name = obj.get("native_type")
            if isinstance(name, str) and type_key(name).startswith("shrineof"):
                paint(pos_of(obj), 3, "SHRINE")
        for chest in floor.chests:
            if chest.get("container_kind") == "crate":
                paint(pos_of(chest), 6, "ENEMY")
            else:
                paint(pos_of(chest), 4, "CHEST")
        for trap in floor.traps:
            if not trap["type"].startswith("NATIVE_TRAP_"):
                paint(pos_of(trap), 5, "TRAP")
        for enemy in floor.enemies:
            if not enemy.solid:
                continue
            name = type_key(enemy.native_type)
            color = "NPC" if name.startswith(("shopkeeper", "transmogrifier")) else "ENEMY"
            paint(enemy.pos, 6, "FLOOR" if enemy.disguise else color)

        self._minimap.update((pos, color) for pos, (_, color) in pixels.items())

    def silhouette_visible(self, pos: Pos, revealed: bool) -> bool:
        game = self.game
        sight = game._visibility
        x, y = game.player.pos
        geometric_view = pos in sight.field_of_view
        near = (pos[0] - x) ** 2 + (pos[1] - y) ** 2 <= 16
        return (
            sight.has_render_light(pos, game.player.pos)
            and (revealed and (geometric_view or sight.known_cell(pos)[0] != "?") or (geometric_view and near))
        )

    def relative(self, pos: Pos) -> Pos:
        return pos[0] - self.spawn[0], pos[1] - self.spawn[1]

    def location(self, pos: Pos) -> dict:
        x, y = self.relative(pos)
        return {"x": x, "y": y}

    @staticmethod
    def enemy_type(appearance: dict) -> str:
        form = appearance["type"]
        return "UnknownEnemy" if form.startswith("NATIVE_ENEMY_") else form

    @staticmethod
    def item(item: dict, *, picked_up: bool = False) -> dict:
        result = {field: item[field] for field in ("kind", "native_type", "weapon", "item")
                  if isinstance(item.get(field), str)}
        amount = item.get("amount")
        if type(amount) is int:
            if picked_up or item.get("kind") == "BOMB" or (item.get("kind") == "COINS" and amount >= 11):
                result["amount"] = amount
        if item.get("kind") == "COINS":
            result.pop("native_type", None)
        if item.get("kind") in {"WEAPON", "NATIVE_ITEM"}:
            identity = item.get("native_type") or item.get("item") or item.get("weapon")
            if (weapon := equipment(identity, "WEAPON")) is not None:
                result.update(kind="WEAPON", weapon=weapon.weapon)
                if weapon.ammo_capacity and type(item.get("weapon_ammo")) is int:
                    result["weapon_ammo"] = item["weapon_ammo"]
        return result

    def container(self, pos: Pos, name: str | None, kind: str) -> dict:
        name = _CHEST_APPEARANCES.get(name, name) or ("Crate" if kind == "crate" else "ChestRed")
        return {**self.location(pos), "type": name, "container_kind": kind, "locked": "locked" in type_key(name)}

    @staticmethod
    def trap_type(name: str) -> str:
        if name.startswith("NATIVE_TRAP_"):
            return "UNKNOWN_TRAP"
        if name in {"BOUNCE_CLOCKWISE", "BOUNCE_COUNTERCLOCKWISE"}:
            return "BOUNCE_ROTATING"
        return name

    @staticmethod
    def is_travel_rune(trap: dict) -> bool:
        subtype = trap.get("native_subtype")
        return (
            trap.get("native_type") == 8 and type(subtype) is int
            and trap.get("entity_type") == f"TravelRune{subtype}"
        )

    def turn(self, turn_id: int, beat: int) -> dict:
        game = self.game
        floor = game.depth
        sight = game._visibility
        camera = sight.camera_rect(game.player.pos)
        visible = {pos for pos in sight.visible if in_rect(pos, camera)}
        lit = visible & sight.visible_and_lit
        hud = game.player.snapshot()
        player = {**self.location(game.player.pos), **{field: hud[field] for field in _HUD_FIELDS},
                  "grabbed": game.player.grabbed_by is not None}
        player.update({field: hud[field] for field in ("torch", "weapon_ammo", "weapon_ammo_max") if field in hud})
        enemies, chests, silhouettes = [], [], []
        version = game._player_observation_version
        combat_cues = version in _COMBAT_CUE_VERSIONS
        for enemy in floor.enemies:
            if not in_rect(enemy.pos, camera) or (appearance := enemy.observation()) is None:
                continue
            if enemy.pos not in lit:
                if self.silhouette_visible(enemy.pos, enemy.id in self._revealed_enemies):
                    silhouettes.append(self.location(enemy.pos))
            elif enemy.disguise:
                chests.append(self.container(enemy.pos, enemy.disguise, "chest"))
            else:
                actor = {**self.location(enemy.pos), "type": self.enemy_type(appearance)}
                facing = appearance["facing"]
                if ((enemy.kind in _MIRRORED_FORMS and facing in ("LEFT", "RIGHT"))
                        or (combat_cues and enemy.kind == 102 and enemy.shield and facing in ("UP", "DOWN"))):
                    actor["facing"] = facing
                actor.update({field: True for field in _APPEARANCE_FLAGS if appearance.get(field)})
                # A captured zero counter also selects the native tell sprite before the first scheduled act.
                opening_tell = self._opening_tell_deadlines.get(enemy.id) == enemy.next_action_beat
                if (version in PLAYER_OBSERVATION_VERSIONS
                        and enemy.kind in _ARM_RAISE_FORMS and not enemy.headless
                        and (opening_tell or (enemy.primed and enemy.awake))):
                    actor["primed"] = True
                if (version == PLAYER_OBSERVATION_VERSION and actor["type"] != "UnknownEnemy"
                        and self._shows_native_tell(enemy, turn_id, beat)):
                    actor["primed"] = True
                if version in _TRAPDOOR_FALL_VERSIONS and game.enemy_is_falling(enemy):
                    actor["falling"] = True
                if enemy.phased_out:
                    actor["translucent"] = True
                elif enemy.hp < enemy.max_hp:
                    actor.update(hp=enemy.hp, max_hp=enemy.max_hp)
                telegraph = _TELEGRAPHS.get(enemy.phase)
                if combat_cues and enemy.kind in MINOTAURS and telegraph == "STUNNED" and beat >= enemy.next_action_beat:
                    # The private phase is cleared during this beat's action resolution.
                    telegraph = None
                if telegraph:
                    actor["telegraph"] = telegraph
                    if enemy.state_dir is not None:
                        actor["facing"] = enemy.state_dir
                enemies.append(actor)
        for chest in floor.chests:
            pos = pos_of(chest)
            if pos in lit:
                chests.append(self.container(pos, chest.get("native_type"), chest.get("container_kind", "chest")))
            elif in_rect(pos, camera) and self.silhouette_visible(pos, pos in self._revealed_containers):
                silhouettes.append(self.location(pos))

        traps = []
        for pos, trap in self._known_traps.items():
            visibility = "visible" if pos in lit else "remembered"
            if combat_cues and self.is_travel_rune(trap):
                traps.append({**self.location(pos), "type": "TRAVEL_RUNE", "visibility": visibility})
                continue
            trap_type = self.trap_type(trap["type"])
            row = {**self.location(pos), "type": trap_type, "visibility": visibility}
            direction = trap.get("runtime_direction")
            if direction is None and trap_type != "BOUNCE_ROTATING":
                direction = trap.get("direction")
            if direction is not None:
                row["direction"] = direction
            traps.append(row)
        visible_props = self.visible_props(visible, camera)
        objects = [
            {**self.location(pos), "type": name, "visibility": "visible" if (pos, name) in visible_props else "remembered"}
            for pos, name in self._known_props | visible_props
        ]
        items = []
        gold: Counter[Pos] = Counter()
        for item in floor.ground_items:
            pos = pos_of(item)
            if pos not in lit or item.get("suppress_pickup") is True:
                continue
            if item["kind"] == "COINS":
                gold[pos] += item.get("amount", 0)
            else:
                items.append({**self.location(pos), **self.item(item)})
        for pos, amount in gold.items():
            items.append({**self.location(pos), **self.item({"kind": "COINS", "amount": amount})})
        stock = [
            {**self.location(pos_of(offer)), "drop": self.item(offer["drop"]) if isinstance(offer.get("drop"), dict) else {},
             "price": offer.get("price"),
             "currency": offer.get("currency", "gold") if offer.get("currency", "gold") in ("gold", "health") else None}
            for offer in floor.stock if pos_of(offer) in lit
        ]
        bombs = [self.location(pos_of(bomb)) for bomb in floor.active_bombs if pos_of(bomb) in lit]
        return {
            "type": "turn", "schema_version": PLAYER_TURN_SCHEMA, "mode": "classic-local",
            "coordinate_basis": "floor-spawn",
            "turn_id": turn_id, "depth": floor.depth, "beat": beat, "max_beats": floor.max_beats,
            "beatmap_index": game._beatmap_index(beat), "descending": game._pending_descent, "tempo": game.tempo,
            "player": player,
            "tiles": self.sorted_rows([
                {**self.location(pos), "tile": tile, **({"appearance": appearance} if appearance else {})}
                for pos, (tile, appearance) in self._known_tiles.items()
            ]),
            "visible": coordinates({self.relative(pos) for pos in visible}),
            "minimap": self.sorted_rows([
                {**self.location(pos), "kind": color,
                 "visibility": "visible" if in_rect(pos, camera) else "remembered"}
                for pos, color in self._minimap.items()
            ]),
            "enemies": self.sorted_rows(enemies), "chests": self.sorted_rows(chests),
            "silhouettes": self.sorted_rows(silhouettes), "traps": self.sorted_rows(traps),
            "ground_items": self.sorted_rows(items), "shop_stock": self.sorted_rows(stock),
            "active_bombs": self.sorted_rows(bombs), "objects": self.sorted_rows(objects),
            "last_events": deepcopy(self.events),
            **({"previous_floor": deepcopy(self._previous_floor)}
               if turn_id == self._arrival_turn_id and self._previous_floor is not None else {}),
        }

    def _shows_native_tell(self, enemy: ClassicEnemy, turn_id: int, beat: int) -> bool:
        game = self.game
        if not enemy.active or enemy.freeze_turns or enemy.id in game._enemy_descents:
            return False
        if enemy.kind == 403:
            return enemy.phase == "fire_tell"  # The red dragon uses actionDelayAnimation.
        if enemy.kind not in _BEAT_DELAY_TELL_FORMS:
            return False
        opening = self._opening_delay_tells.get(enemy.id)
        if opening and (turn_id == self._arrival_turn_id
                        or (not _may_act(game, enemy) and opening[0] == enemy.next_action_beat)):
            return opening[1]
        # Native tellAnimation selects its frames at settled counter zero,
        # including after a movement failure leaves the counter at zero.
        return beat >= enemy.next_action_beat

    @staticmethod
    def sorted_rows(rows: list[dict]) -> list[dict]:
        return sorted(rows, key=lambda row: (row["y"], row["x"], repr(row)))

    def melee_source(self, enemy: ClassicEnemy, camera: tuple[int, int, int, int]) -> tuple[list[int], str] | None:
        game = self.game
        if (not enemy.active or enemy.disguise or enemy.phased_out
                or (enemy.hidden and not enemy.revealed) or game.enemy_is_falling(enemy)):
            return None
        appearance = enemy.observation()
        if appearance is None:
            return None
        cell = enemy.pos
        if in_rect(cell, camera) and game._visibility.sees_actor_at(cell, game.player.pos):
            return list(self.relative(cell)), self.enemy_type(appearance)
        return None

    def complete_bounce(self, trigger: dict, plate: Pos, landing: Pos) -> None:
        if self.game._player_observation_version in _BOUNCE_FEEDBACK_VERSIONS:
            trigger.update(outcome="MOVED" if landing != plate else "BLOCKED",
                           landing_cell=list(self.relative(landing)))

    def record(self, kind: str, pos: Pos | None, fields: dict) -> None:
        """Collect event cues at emission time, while the corresponding view is current."""
        game = self.game
        sight = game._visibility
        camera = sight.camera_rect(game.player.pos)
        player_target = fields.get("target") == "player"
        self_event = kind in _SELF_EVENTS and (fields.get("perceived") or player_target)
        if kind in _AREA_EFFECTS:
            cells = {self.relative(tuple(cell)) for cell in fields[_AREA_EFFECTS[kind]]
                     if tuple(cell) in sight.visible and in_rect(tuple(cell), camera)}
            if cells:
                self.events.append({"kind": kind, "cells": coordinates(cells)})
            return
        visual_event = (pos is not None and in_rect(pos, camera)
                        and ((kind in _VISUAL_EVENTS and pos in sight.visible)
                             or (kind in _LIT_EVENTS and pos in sight.player_lit)))
        if not self_event and not visual_event:
            return
        event = {"kind": kind}
        if kind == "THROW":
            event.update(self.location(game.player.pos))
        elif pos is not None:
            event.update(self.location(pos))
        for key in ("amount", "price", "tile", "direction", "weapon", "active"):
            if key in fields:
                event[key] = fields[key]
        version = game._player_observation_version
        if kind == "DAMAGE" and player_target and version in _HIT_SOURCE_VERSIONS:
            attacker = fields.get("melee_attacker")
            if attacker is not None and (source := self.melee_source(attacker, camera)) is not None:
                source_cell, source_type = source
                event["source_cell"] = source_cell
                if version in _HIT_SOURCE_TYPE_VERSIONS:
                    event["source_type"] = source_type
        if "type" in fields and kind in {"TRAP_ARMED", "TRAP_TRIGGER"}:
            event["type"] = self.trap_type(fields["type"])
            if (version in _COMBAT_CUE_VERSIONS and player_target
                    and any(pos_of(trap) == pos and trap["type"] == fields["type"] and self.is_travel_rune(trap)
                            for trap in game.depth.traps)):
                event["type"] = "TRAVEL_RUNE"
        if kind == "PICKUP":
            event["item"] = self.item(fields["item"], picked_up=True)
            if event["item"].get("kind") == "COINS" and self.events:
                previous = self.events[-1]
                if (previous["kind"] == "PICKUP" and pos_of(previous) == pos_of(event)
                        and previous["item"].get("kind") == "COINS"):
                    previous["item"]["amount"] += event["item"]["amount"]
                    return
        elif kind == "FOOD_USED":
            event["item"] = fields["item"]
        self.events.append(event)

    def game_over(self) -> dict:
        game = self.game
        terminal = {
            "type": "game_over", "schema_version": PLAYER_TURN_SCHEMA, "cleared": game.cleared,
            "reason": "INTERRUPTED" if game.reason == "EVIDENCE_REQUIRED" else game.reason,
            "exit_reason": game.exit_reason, "final_coins": game.player.coins,
            "depth": game.depth.depth, "total_beats": game.total_beats,
        }
        fatal_hit = game.reason == "DIED" and game._player_observation_version in _HIT_SOURCE_VERSIONS
        final_bounce = game.reason in {"DIED", "CLEARED", "TRAPDOOR", "SONG_END", "EVIDENCE_REQUIRED"}
        events = [event for event in self.events
                  if (fatal_hit and event["kind"] == "DAMAGE")
                  or (final_bounce and event["kind"] == "TRAP_TRIGGER" and "landing_cell" in event)]
        if events:
            terminal["last_events"] = deepcopy(events)
        return terminal
