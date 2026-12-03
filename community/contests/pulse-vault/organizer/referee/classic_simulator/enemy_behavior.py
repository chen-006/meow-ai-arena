"""Zone 1 enemy state and action handlers for the native classic rules."""

from __future__ import annotations

from dataclasses import dataclass
from typing import TYPE_CHECKING

from engine.config import Direction, OPPOSITE, VECTORS
from engine.models import Pos, Position, advance

if TYPE_CHECKING:
    from .native_simulator import NativeClassicSimulator as ClassicKernel


@dataclass(frozen=True)
class EnemyDefinition:
    name: str
    hp: int
    damage: int
    gold: int
    interval: int
    priority: int


# The Base XML priority belongs to the native form, including equal-priority
# pairs. The encounter ID is local and has no bearing on those priority values.
DEFINITIONS = {
    0: EnemyDefinition("Green Slime", 1, 100, 1, 1, 19901101),
    1: EnemyDefinition("Blue Slime", 2, 2, 2, 2, 10202202),
    2: EnemyDefinition("Orange Slime", 1, 1, 2, 1, 10101102),
    3: EnemyDefinition("White Skeleton", 1, 1, 2, 2, 10101202),
    4: EnemyDefinition("Yellow Skeleton", 2, 3, 3, 2, 10302203),
    5: EnemyDefinition("Black Skeleton", 3, 4, 4, 2, 10403204),
    6: EnemyDefinition("Blue Bat", 1, 1, 2, 2, 10101202),
    7: EnemyDefinition("Red Bat", 1, 2, 3, 1, 10201103),
    8: EnemyDefinition("Green Bat", 1, 3, 20, 1, 10301120),
    9: EnemyDefinition("Purple Monkey", 1, 0, 1, 1, 10004101),
    10: EnemyDefinition("White Monkey", 2, 0, 3, 1, 10006103),
    11: EnemyDefinition("Ghost", 1, 2, 2, 1, 10201102),
    12: EnemyDefinition("Zombie", 1, 2, 1, 2, 10201201),
    13: EnemyDefinition("Wraith", 1, 1, 2, 1, 10101102),
    14: EnemyDefinition("Chest Mimic", 1, 2, 0, 1, 10201100),
    15: EnemyDefinition("Locked Chest Mimic", 1, 3, 0, 1, 10301100),
    16: EnemyDefinition("White Chest Mimic", 1, 3, 0, 1, 10301100),
    102: EnemyDefinition("Black Armored Skeleton", 3, 5, 6, 2, 10503206),
    105: EnemyDefinition("Black Skeleton Mage", 3, 5, 6, 2, 10503206),
    204: EnemyDefinition("Black Skeleton Knight", 3, 6, 6, 1, 10603106),
    400: EnemyDefinition("Yellow DireBat", 2, 3, 10, 2, 30302210),
    401: EnemyDefinition("Brown DireBat", 3, 4, 15, 2, 30403215),
    402: EnemyDefinition("Green Dragon", 4, 4, 10, 2, 30404210),
    403: EnemyDefinition("Red Dragon", 6, 6, 20, 2, 99999999),
    407: EnemyDefinition("Light Minotaur", 3, 4, 10, 1, 30403110),
    408: EnemyDefinition("Dark Minotaur", 5, 5, 15, 1, 30505115),
    600: EnemyDefinition("Shopkeeper", 9, 20, 0, 1, 99999997),
    605: EnemyDefinition("Monstrous Shopkeeper", 5, 5, 0, 1, 109999998),
}
BATS = frozenset({6, 7, 8, 400, 401})
FLYING = BATS | {11, 13}
MIMIC_DISGUISES = {14: "Chest", 15: "ChestLocked", 16: "ChestWhite"}
MONKEY_HEALTH = {9: (4, 4), 10: (3, 6)}
SKELETONS = frozenset({3, 4, 5})
DRAGONS = frozenset({402, 403})
MINOTAURS = frozenset({407, 408})
SHOPS = frozenset({600, 605})
GUARDIANS = {400, 401} | DRAGONS | MINOTAURS
ACTIVATION_RADII = {402: 0, 403: 10, 407: 7, 408: 7}
CARDINALS = (Direction.RIGHT, Direction.DOWN, Direction.LEFT, Direction.UP)
NATIVE_DIRECTIONS = (*CARDINALS, (1, 1), (-1, 1), (-1, -1), (1, -1))
AI_CARDINALS = (Direction.LEFT, Direction.UP, Direction.DOWN, Direction.RIGHT)
AI_OCTANTS = ((-1, -1), Direction.LEFT, (-1, 1), Direction.UP, Direction.DOWN,
              (1, -1), Direction.RIGHT, (1, 1))
WALKABLE = frozenset("./~-<>wif")
SLIME_ROUTES = {1: (Direction.DOWN, Direction.UP), 2: CARDINALS}
EXPLOSIVE_HITS = frozenset({"bomb", "player_bomb", "trap_bomb"})
DirectionLike = Direction | Pos


def _decode_facing(value: int | str | list[int] | Pos | None) -> DirectionLike | None:
    if type(value) is int:
        return NATIVE_DIRECTIONS[value] if 0 <= value < len(NATIVE_DIRECTIONS) else None
    if isinstance(value, (list, tuple)):
        dx, dy = value
        return dx, dy
    return Direction(value) if value is not None else None


@dataclass
class ClassicEnemy(Position):
    id: int
    native_id: int | None
    native_type: str
    hp: int
    max_hp: int
    base_gold: int
    damage: int
    interval: int
    priority: int
    facing: DirectionLike | None = None
    raw_facing: int | str | None = None
    beat_delay: int = 1
    next_action_beat: int = 0
    is_boss: bool = False
    hidden: bool = False
    spawn_type: int | None = None
    storage: object | None = None
    awake: bool = False
    revealed: bool = False
    aggro_on_reveal: bool = False
    activation_radius: int = 3
    appeared: bool = True
    active: bool = True
    disguise: str | None = None
    primed: bool = False
    phased_out: bool = False
    grabbing: bool = False
    in_water: bool = False
    headless: bool = False
    shield: bool = False
    form_id: int | None = None
    path_index: int | None = None
    state_dir: DirectionLike | None = None
    phase: str = "idle"
    last_player_move: Pos | None = None
    apparition_proximity_pending: bool = True
    apparition_flip: bool = False
    spirit_ready_beat: int | None = None
    freeze_turns: int = 0
    seek_vertical: bool = False
    previous_pos: Pos | None = None
    fire_cooldown: int = 0
    source_order: int = 0

    @classmethod
    def from_record(cls, record: dict, *, spawn_beat: int = 0) -> ClassicEnemy:
        native_id = record.get("native_id")
        definition = DEFINITIONS.get(native_id)
        if definition is None and record.get("native_type") in {"Leprechaun", "LeprechaunAngry"}:
            definition = EnemyDefinition("Leprechaun", 4, 0, 0, 1, 80000000)
        if definition is None:
            definition = EnemyDefinition(record.get("native_type", "Unknown"), 1, 0, 0, 1, 0)
        max_hp = record.get("max_hp", definition.hp)
        beat_delay = record.get("beat_delay", 1)
        components = record.get("native_components") or {}
        runtime_delay = (components.get("beatDelay") or {}).get("counter")
        game_object = components.get("gameObject") or {}
        apparition = components.get("apparition") or {}
        initial_delay = runtime_delay if type(runtime_delay) is int else max(0, beat_delay - 1)
        return cls(
            x=record["x"], y=record["y"], id=record["id"], native_id=native_id,
            native_type=record.get("native_type", definition.name), hp=record.get("hp", max_hp),
            max_hp=max_hp, base_gold=record.get("base_gold", definition.gold),
            damage=record.get("damage", definition.damage), interval=record.get("interval", definition.interval),
            priority=record.get("priority", definition.priority),
            facing=_decode_facing(record.get("facing")) or (Direction.DOWN if native_id in (102, 204) else None),
            raw_facing=record.get("facing"), beat_delay=beat_delay,
            next_action_beat=record.get("next_action_beat", spawn_beat + initial_delay),
            is_boss=record.get("is_boss", native_id in GUARDIANS), hidden=record.get("hidden", False),
            spawn_type=record.get("spawn_type"), storage=record.get("storage"),
            awake=record.get("awake", native_id in (0, 1, 2)),
            appeared=record.get("appeared", apparition.get("appeared", game_object.get("tangible", native_id != 13))),
            active=record.get("active", game_object.get("active", True)),
            revealed=bool((components.get("visibility") or {}).get("revealed", False)),
            aggro_on_reveal=record.get("aggro_on_reveal", "aggroOnReveal" in components
                                      or native_id in DRAGONS | MINOTAURS),
            activation_radius=(components.get("activationRange") or {}).get(
                "radius", ACTIVATION_RADII.get(native_id, 3)),
            disguise=record.get("disguise", MIMIC_DISGUISES.get(native_id)),
            phased_out=record.get("phased_out", bool((components.get("stasis") or {}).get("active", False))
                                  if native_id == 11 else False),
            path_index=record.get("path_index",
                                  (components["aiPattern"]["index"] - 1)
                                  if "index" in (components.get("aiPattern") or {}) else None),
            shield=record.get("shield", native_id in (102, 204)),
            primed=record.get("primed", False), grabbing=record.get("grabbing", False),
            in_water=record.get("in_water", False), headless=record.get("headless", False),
            form_id=record.get("form_id"), phase=record.get("phase", "idle"),
            state_dir=_decode_facing(record.get("state_dir")),
            apparition_proximity_pending=record.get("apparition_proximity_pending", True),
            apparition_flip=record.get("apparition_flip", False),
            spirit_ready_beat=record.get("spirit_ready_beat"),
            freeze_turns=record.get("freeze_turns", 0),
            seek_vertical=bool(record.get("seek_vertical", (components.get("aiBasicSeek") or {}).get("vertical", 0))),
            fire_cooldown=record.get("fire_cooldown", 3 if native_id == 403 else 0),
            source_order=record.get("source_order", record["id"]),
        )

    @property
    def kind(self) -> int | None:
        return self.native_id if self.form_id is None else self.form_id

    @property
    def solid(self) -> bool:
        return self.hp > 0 and self.appeared

    @property
    def floating(self) -> bool:
        return self.native_id in FLYING

    @property
    def immune_to_traps(self) -> bool:
        # Both dragon variants lack the native TRAP attackability flag.
        return self.floating or self.native_id in DRAGONS

    def act(self, game: ClassicKernel) -> bool:
        return _act(game, self)

    def observation(self) -> dict | None:
        if not self.solid:
            return None
        observable = {"id": self.id, "x": self.x, "y": self.y}
        if self.disguise:
            return {**observable, "type": self.disguise}
        form = DEFINITIONS[self.form_id].name if self.form_id in DEFINITIONS else self.native_type
        return {
            **observable, "native_id": self.kind,
            "native_type": form, "type": form, "hp": self.hp, "max_hp": self.max_hp,
            "facing": self.facing, "is_boss": self.is_boss, "primed": self.primed,
            "headless": self.headless, "shield": self.shield, "phased_out": self.phased_out,
            "grabbing": self.grabbing, "phase": self.phase, "frozen": self.freeze_turns > 0,
        }


def _distance_sq(a: Pos, b: Pos) -> int:
    return (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2


def _step(pos: Pos, direction: DirectionLike) -> Pos:
    dx, dy = VECTORS[direction] if isinstance(direction, Direction) else direction
    return pos[0] + dx, pos[1] + dy


def _sign(value: int) -> int:
    return (value > 0) - (value < 0)


def _direction(origin: Pos, target: Pos) -> Direction | None:
    dx, dy = target[0] - origin[0], target[1] - origin[1]
    if abs(dx) >= abs(dy) and dx:
        return Direction.RIGHT if dx > 0 else Direction.LEFT
    if dy:
        return Direction.DOWN if dy > 0 else Direction.UP
    return None


def _note(game: ClassicKernel, enemy: ClassicEnemy, code: str, **details: object) -> None:
    game.note_gap(code, pos=enemy.pos, enemy_id=enemy.id, native_id=enemy.native_id, **details)


def _within_activation_range(game: ClassicKernel, enemy: ClassicEnemy) -> bool:
    return (enemy.activation_radius > 0 and enemy.native_id not in SHOPS
            and _distance_sq(enemy.pos, game.player.pos) <= enemy.activation_radius ** 2)


def _may_act(game: ClassicKernel, enemy: ClassicEnemy) -> bool:
    return (enemy.active and enemy.id not in game._enemy_descents
            and (enemy.awake or _within_activation_range(game, enemy)))


def update_enemy_visibility(game: ClassicKernel, *, initial: bool = False) -> None:
    """Wake revealed enemies, preserving the current turn's actability."""
    sight = game._visibility
    for enemy in game.depth.enemies:
        if enemy.hp <= 0 or not enemy.appeared or enemy.native_id in SHOPS or enemy.disguise:
            continue
        newly_revealed = not enemy.revealed and enemy.pos in sight.visible_and_lit
        enemy.revealed = enemy.revealed or enemy.pos in sight.visible
        if enemy.awake:
            continue
        dx, dy = game.player.x - enemy.x, game.player.y - enemy.y
        active_at_close_range = enemy.native_id != 403 and _within_activation_range(game, enemy)
        activates_from_memory = enemy.revealed and -9 <= dx <= 10 and -5 <= dy <= 6
        reacts_to_reveal = newly_revealed and enemy.aggro_on_reveal
        if not (reacts_to_reveal or activates_from_memory):
            continue
        enemy.awake = True
        if not initial and not reacts_to_reveal and not active_at_close_range:
            if enemy.native_id == 6 and newly_revealed and enemy.next_action_beat > game.beat:
                # Revealing a bat outside its activation radius does not
                # consume its remaining cooldown on the reveal beat.
                enemy.next_action_beat += 1
            enemy.next_action_beat = max(enemy.next_action_beat, game.beat + 1)
        if enemy.appeared and enemy.native_id != 0:
            game._emit("ENEMY_AWAKE", enemy.pos, enemy_id=enemy.id)


def player_moved(game: ClassicKernel, before: Pos, after: Pos) -> None:
    if before == after:
        return
    for enemy in game.depth.enemies:
        if enemy.native_id == 13 and not enemy.appeared:
            enemy.last_player_move = (_sign(before[0] - after[0]), _sign(before[1] - after[1]))
        if enemy.native_id != 11 or not enemy.active or not enemy.solid:
            continue
        previous = _distance_sq(enemy.pos, before)
        current = _distance_sq(enemy.pos, after)
        if current != previous and (enemy.awake or current < 81):
            phased = 0 < current < previous
            if phased != enemy.phased_out:
                enemy.phased_out = phased
                game._emit("ENEMY_PHASE", enemy.pos, enemy_id=enemy.id, phased=phased)


def enemy_moved(enemy: ClassicEnemy, before: Pos, after: Pos, *, forced: bool) -> None:
    enemy.previous_pos = before
    if enemy.native_id == 403:
        enemy.awake = True
    if enemy.headless and enemy.state_dir is not None and forced:
        dx, dy = _sign(after[0] - before[0]), _sign(after[1] - before[1])
        enemy.state_dir = (dx, dy) if dx and dy else _direction(before, after) or enemy.state_dir
    elif enemy.native_id in MINOTAURS and enemy.phase == "charge":
        enemy.state_dir = _direction(before, after) or enemy.state_dir


def _reveal_mimic(game: ClassicKernel, enemy: ClassicEnemy) -> None:
    enemy.disguise = None
    enemy.awake = True
    game._emit("MIMIC_REVEALED", enemy.pos, enemy_id=enemy.id, native_id=enemy.native_id)


def _knockback(game: ClassicKernel, enemy: ClassicEnemy, direction: Direction | None) -> None:
    if direction is not None:
        destination = advance(enemy.pos, direction)
        if game._can_enemy_enter(enemy, destination):
            game._move_enemy(enemy, destination, forced=True)
            game._knocked_back.add(enemy.id)


def _change_form(enemy: ClassicEnemy, form_id: int) -> None:
    definition = DEFINITIONS[form_id]
    enemy.form_id = form_id
    enemy.interval = definition.interval
    enemy.damage = definition.damage
    enemy.priority = definition.priority
    enemy.base_gold = definition.gold
    enemy.shield = form_id == 102


def receive_hit(
    game: ClassicKernel,
    enemy: ClassicEnemy,
    damage: int,
    cause: str,
    *,
    origin: Pos | None = None,
    direction: Direction | None = None,
    piercing: bool = False,
    knockback: bool = False,
) -> bool:
    """Apply native-form damage, returning whether the attack was consumed."""
    if not enemy.solid or enemy.id in game._enemy_descents:
        return False
    if enemy.native_id == 600 and getattr(game, "neutral_market", False):
        return False
    incoming = direction or (_direction(origin, enemy.pos) if origin is not None else None)
    if enemy.phased_out and enemy.freeze_turns == 0 and cause != "phase":
        game._emit("ENEMY_PHASE_MISS", enemy.pos, enemy_id=enemy.id, cause=cause)
        return False
    if enemy.disguise:
        _reveal_mimic(game, enemy)
        # The first weapon hit on a dormant red trapchest provokes it while
        # stasis still protects its health.
        if enemy.native_id == 14 and cause == "weapon" and enemy.freeze_turns == 0:
            return True
        _note(game, enemy, "native_mimic_disguise_attack_order")
    if enemy.native_id in SHOPS and not enemy.awake:
        if enemy.native_id == 600 and cause == "weapon":
            # A neutral merchant blocks movement and supplies no weapon hit.
            return False
        _note(game, enemy, "native_shopkeeper_provocation_and_stock")
        enemy.awake = True
        game._emit("SHOPKEEPER_PROVOKED", enemy.pos, enemy_id=enemy.id)
    if enemy.kind == 204 and damage > 0:
        _note(game, enemy, "native_knight_dismount_hit_resolution")
        _change_form(enemy, 102)
        enemy.next_action_beat = game.beat + enemy.interval
        _knockback(game, enemy, incoming)
        game._emit("ENEMY_DISMOUNTED", enemy.pos, enemy_id=enemy.id, native_id=102)
        if not piercing and cause != "armor_piercing":
            return True
    elif (enemy.shield and incoming is not None and OPPOSITE[incoming] == enemy.facing
          and not piercing and cause not in EXPLOSIVE_HITS | {"armor_piercing"}):
        enemy.next_action_beat = max(enemy.next_action_beat, game.beat + 1)
        _knockback(game, enemy, incoming)
        if damage >= 3:
            _note(game, enemy, "native_shield_conversion_gold")
            _change_form(enemy, 5)
            game._emit("ENEMY_SHIELD_BROKEN", enemy.pos, enemy_id=enemy.id, native_id=5)
        else:
            game._emit("ENEMY_SHIELD_BLOCKED", enemy.pos, enemy_id=enemy.id)
        return True
    if enemy.native_type in {"Leprechaun", "LeprechaunAngry"}:
        if cause.startswith("trap") or cause == "spike":
            damage *= 2
        enemy.phase = "angry"
        _note(game, enemy, "native_leprechaun_escape_anger_and_gold")
    enemy.awake = True
    enemy.hp = max(0, enemy.hp - damage)
    game._emit("ENEMY_HIT", enemy.pos, enemy_id=enemy.id, amount=damage, hp=enemy.hp, cause=cause)
    if enemy.hp == 0:
        if enemy.grabbing:
            enemy.grabbing = False
            game.player.grabbed_by = None
            game._emit("GRAB_RELEASE", enemy.pos, enemy_id=enemy.id)
        game._kill(enemy, cause)
        if enemy.native_id in MIMIC_DISGUISES:
            drop = getattr(game, "_drop_mimic_item", None)
            if drop is not None:
                drop(enemy)
            else:
                _note(game, enemy, "native_mimic_storage_unresolved", spawn_type=enemy.spawn_type)
        if enemy.native_id in SHOPS:
            _note(game, enemy, "native_shopkeeper_death_special_drop")
    elif knockback:
        enemy.next_action_beat = game.beat + 2
        _knockback(game, enemy, incoming)
    elif enemy.native_id == 10 and cause == "weapon" and not enemy.grabbing:
        # The hit delays the monkey even if the tile behind it blocks knockback.
        enemy.next_action_beat = max(enemy.next_action_beat, game.beat + 1)
        _knockback(game, enemy, incoming)
    if enemy.kind in {4, 5} and enemy.hp == 1:
        if not enemy.headless:
            enemy.headless = True
            enemy.primed = False
            enemy.interval = 1
            enemy.next_action_beat = game.beat
            game._emit("ENEMY_BEHEADED", enemy.pos, enemy_id=enemy.id)
        if incoming is not None:
            enemy.state_dir = incoming
            enemy.facing = incoming
    return True


def handle_grabbed_input(game: ClassicKernel, direction: Direction, damage: int) -> bool:
    if game.player.grabbed_by is None:
        return False
    for enemy in game.depth.enemies:
        if enemy.id == game.player.grabbed_by and enemy.grabbing and enemy.hp > 0:
            game._emit("GRAB_STRUGGLE", game.player.pos, enemy_id=enemy.id, direction=direction)
            receive_hit(game, enemy, max(1, damage), "struggle", direction=direction)
            return True
    game.player.grabbed_by = None
    return False


def release_player_grab(game: ClassicKernel) -> None:
    grabber_id = game.player.grabbed_by
    if grabber_id is None:
        return
    for enemy in game.depth.enemies:
        if enemy.id == grabber_id and enemy.grabbing:
            multiplier, _ = MONKEY_HEALTH[enemy.native_id]
            enemy.hp = (enemy.hp + multiplier - 1) // multiplier
            enemy.max_hp = (enemy.max_hp + multiplier - 1) // multiplier
            enemy.grabbing = False
            break
    game.player.grabbed_by = None


def _strike(game: ClassicKernel, enemy: ClassicEnemy) -> None:
    if enemy.native_id in MONKEY_HEALTH:
        if game.player.grabbed_by is None:
            multiplier, limit = MONKEY_HEALTH[enemy.native_id]
            enemy.max_hp = min(enemy.max_hp * multiplier, limit)
            enemy.hp = min(enemy.hp * multiplier, limit)
            enemy.grabbing = True
            enemy.move_to(game.player.pos)
            game.player.grabbed_by = enemy.id
            game.player.reset_chain()
            game._emit("GRAB", enemy.pos, enemy_id=enemy.id, hp=enemy.hp, perceived=True)
    elif enemy.native_type in {"Leprechaun", "LeprechaunAngry"}:
        _note(game, enemy, "native_leprechaun_steal_gold_and_escape")
    else:
        game._damage_player(enemy.damage, f"enemy:{enemy.id}", melee_attacker=enemy)


def _can_take_step(game: ClassicKernel, enemy: ClassicEnemy, destination: Pos) -> bool:
    # CommonShrine registers ShrineOf entities with the native OBJECT mask.
    # A shrine occupies its tile even when its underlying terrain is floor.
    return game._can_enemy_enter(enemy, destination) and not any(
        str(obj.get("native_type", "")).startswith("ShrineOf") and (obj["x"], obj["y"]) == destination
        for obj in game._objects
    )


def _try_step(
    game: ClassicKernel,
    enemy: ClassicEnemy,
    direction: DirectionLike,
    *,
    dig_strength: int = 0,
) -> str | None:
    destination = _step(enemy.pos, direction)
    if destination == game.player.pos:
        enemy.facing = direction
        _strike(game, enemy)
        enemy.previous_pos = enemy.pos
        return "attack"
    if _can_take_step(game, enemy, destination):
        enemy.facing = direction
        game._move_enemy(enemy, destination)
        return "move"
    if not dig_strength:
        return None
    if enemy.native_id in MINOTAURS and game.depth.tile_at(destination) == "+":
        game._door(destination, "+")
    elif not game._dig(destination, dig_strength, f"enemy:{enemy.id}"):
        return None
    enemy.facing = direction
    enemy.previous_pos = enemy.pos
    return "dig"


def _seek(
    game: ClassicKernel,
    enemy: ClassicEnemy,
    *,
    dig_strength: int = 0,
    face_only: bool = False,
) -> str | None:
    target = game.player.pos
    if enemy.kind == 15:
        dx, dy = target[0] - enemy.x, target[1] - enemy.y
        toward = {Direction.RIGHT if dx > 0 else Direction.LEFT} if dx else set()
        if dy:
            toward.add(Direction.DOWN if dy > 0 else Direction.UP)
        candidates = [direction for direction in AI_CARDINALS if direction in toward]
    else:
        dx, dy = target[0] - enemy.x, target[1] - enemy.y
        horizontal = (Direction.RIGHT if dx > 0 else Direction.LEFT) if dx else None
        vertical = (Direction.DOWN if dy > 0 else Direction.UP) if dy else None
        if horizontal is None or vertical is None:
            candidates = [horizontal, vertical]
        else:
            def open_axis(direction: Direction) -> bool:
                pos = advance(enemy.pos, direction)
                return pos == target or _can_take_step(game, enemy, pos)

            horizontal_open = open_axis(horizontal)
            vertical_open = open_axis(vertical)
            prior = getattr(game, "_previous_player_pos", target)
            if horizontal_open != vertical_open:
                vertical_first = vertical_open
            elif not horizontal_open:
                vertical_first = abs(dy) > abs(dx)
            elif prior[1] == enemy.y:
                vertical_first = False
            elif prior[0] == enemy.x:
                vertical_first = True
            else:
                vertical_first = enemy.seek_vertical
                previous = enemy.previous_pos or enemy.pos
                axis = int(vertical_first)
                if previous[axis] in (target[axis], prior[axis]):
                    vertical_first = abs(dx) + axis <= abs(dy)
            candidates = [vertical, horizontal] if vertical_first else [horizontal, vertical]
    if not face_only:
        for direction in candidates:
            if direction is None:
                continue
            result = _try_step(game, enemy, direction, dig_strength=dig_strength)
            if result is not None:
                enemy.seek_vertical = direction in (Direction.UP, Direction.DOWN)
                return result
    attempted = next((direction for direction in candidates if direction is not None), None)
    if attempted is not None and enemy.kind != 15:
        enemy.facing = attempted
        enemy.seek_vertical = attempted in (Direction.UP, Direction.DOWN)
    return None


def _seek_octants(game: ClassicKernel, enemy: ClassicEnemy, *, flee: bool, minimum: int = 0) -> None:
    dx, dy = game.player.x - enemy.x, game.player.y - enemy.y
    choices = []
    for direction in AI_OCTANTS:
        step_x, step_y = _step((0, 0), direction)
        distance = abs(dx - step_x) + abs(dy - step_y)
        distance = -distance if flee else distance
        choices.append((distance, direction))
    starting_distance = abs(dx) + abs(dy)
    threshold = (-starting_distance if flee else starting_distance) - minimum
    for distance, direction in sorted(choices, key=lambda item: item[0]):
        if distance <= threshold and _try_step(game, enemy, direction):
            return


def initialize_enemy_patterns(game: ClassicKernel) -> None:
    """Resolve deterministic slime pattern selection on the opening terrain."""
    for enemy in game.depth.enemies:
        route = SLIME_ROUTES.get(enemy.native_id)
        if not route or enemy.path_index is not None:
            continue
        for start in range(len(route)):
            pos = enemy.pos
            for offset in range(len(route) - 1):
                pos = advance(pos, route[(start + offset) % len(route)])
                if game.depth.tile_at(pos) not in WALKABLE:
                    break
            else:
                enemy.path_index = start
                break


def _slime(game: ClassicKernel, enemy: ClassicEnemy) -> bool:
    route = SLIME_ROUTES[enemy.native_id]
    if enemy.path_index is None:
        _note(game, enemy, "native_slime_spawn_facing_rng_order")
        enemy.path_index = game.random_choice(tuple(range(len(route))), purpose=f"slime_facing:{enemy.id}")
    direction = route[enemy.path_index]
    if enemy.native_id == 1:
        enemy.facing = direction
    result = _try_step(game, enemy, direction)
    if result == "move":
        enemy.path_index = (enemy.path_index + 1) % len(route)
    if enemy.native_id == 2:
        enemy.facing = route[enemy.path_index]
    return result is not None


def _random_step(game: ClassicKernel, enemy: ClassicEnemy, directions, *, purpose: str) -> bool:
    directions = list(directions)
    # The native routine shuffles the entire direction list before collisions.
    for i in range(len(directions) - 1, 0, -1):
        j = game.random_choice(tuple(range(i + 1)), purpose=f"{purpose}:{enemy.id}:{i}")
        directions[i], directions[j] = directions[j], directions[i]
    if not enemy.hidden or enemy.revealed:
        for direction in directions:
            if _try_step(game, enemy, direction):
                return True
    enemy.facing = directions[0]
    return False


def _bat(game: ClassicKernel, enemy: ClassicEnemy) -> bool:
    before = enemy.pos
    resolved = _random_step(game, enemy, AI_OCTANTS if enemy.native_id == 8 else AI_CARDINALS, purpose="bat_shuffle")
    if enemy.native_id == 6 and not enemy.awake and before != enemy.pos and enemy.pos in game._visibility.visible_and_lit:
        enemy.revealed = enemy.awake = True
        game._emit("ENEMY_AWAKE", enemy.pos, enemy_id=enemy.id)
    return resolved


def _zombie(game: ClassicKernel, enemy: ClassicEnemy, *, retry: bool = True) -> bool:
    if not isinstance(enemy.facing, Direction):
        _note(game, enemy, "native_zombie_facing_missing")
        return True
    direction = enemy.facing
    if _try_step(game, enemy, direction) is not None:
        return True
    if retry and game.enemy_at(_step(enemy.pos, direction)) is not None:
        return False
    enemy.facing = OPPOSITE[direction]
    return True


def _line_clear(game: ClassicKernel, enemy: ClassicEnemy, direction: Direction, steps: int) -> bool:
    return all(game._can_enemy_enter(enemy, advance(enemy.pos, direction, i)) for i in range(1, steps))


def _minotaur_charge_direction(game: ClassicKernel, enemy: ClassicEnemy) -> Direction | None:
    direction, max_distance = None, 6
    target = game.player.pos
    previous = game._previous_player_pos
    for pos in (target, previous):
        candidate = _direction(enemy.pos, pos)
        dx, dy = pos[0] - enemy.x, pos[1] - enemy.y
        distance = abs(dx) + abs(dy)
        # The current hostile sits at the end of its ray. For its old cell,
        # the whole ray must be clear; a closer old cell can win the choice.
        if (candidate is not None and not (dx and dy) and distance <= max_distance
                and _line_clear(game, enemy, candidate, distance + (pos != target))):
            direction, max_distance = candidate, distance - 1
    return direction


def _minotaur(game: ClassicKernel, enemy: ClassicEnemy, *, retry: bool = True) -> bool:
    if enemy.phase == "stunned":
        enemy.phase = "idle"
    if enemy.phase != "charge":
        direction = _minotaur_charge_direction(game, enemy)
        if direction is not None:
            _note(game, enemy, "native_minotaur_charge_entry_and_collision")
            enemy.phase, enemy.state_dir = "charge", direction
            game._emit("ENEMY_CHARGE", enemy.pos, enemy_id=enemy.id, direction=direction)
        else:
            return _seek(game, enemy, dig_strength=2) is not None
    result = _try_step(game, enemy, enemy.state_dir, dig_strength=3)
    if result != "move":
        if result is None and retry and game.enemy_at(_step(enemy.pos, enemy.state_dir)) is not None:
            return False
        enemy.phase = "stunned"
        enemy.state_dir = None
        enemy.next_action_beat = game.beat + 3
        game._emit("ENEMY_STUNNED", enemy.pos, enemy_id=enemy.id, turns=2)
    return True


def _red_dragon_trample(game: ClassicKernel, enemy: ClassicEnemy) -> None:
    if enemy.revealed:
        return
    for direction in (Direction.RIGHT, Direction.LEFT, Direction.DOWN, Direction.UP):
        pos = advance(enemy.pos, direction)
        target = game.enemy_at(pos)
        if target is not None:
            receive_hit(game, target, enemy.damage, "enemy_trample", origin=enemy.pos, direction=direction)
        if pos == game.player.pos:
            game._damage_player(enemy.damage, f"enemy:{enemy.id}:trample")
        game._dig(pos, 4, "TERRAIN_BLASTED")
    enemy.awake = True


def _red_dragon_move(game: ClassicKernel, enemy: ClassicEnemy) -> str | None:
    before = enemy.facing
    if enemy.phase == "random":
        enemy.phase = "idle"
        result = "move" if _random_step(game, enemy, AI_CARDINALS, purpose="dragon_shuffle") else None
    else:
        result = _seek(game, enemy)
    if result is not None:
        enemy.state_dir = None
        return result
    direction = enemy.facing
    enemy.facing = before
    if not isinstance(direction, Direction):
        return None
    destination = advance(enemy.pos, direction)
    if game._dig(destination, 4, "TERRAIN_BLASTED"):
        _red_dragon_trample(game, enemy)
        enemy.state_dir = None
        return "dig"
    enemy.state_dir = direction
    return None


def _red_dragon_fire_tell(game: ClassicKernel, enemy: ClassicEnemy) -> None:
    if not enemy.revealed:
        return
    if enemy.fire_cooldown > 0:
        enemy.fire_cooldown -= 1
        return
    dx = game.player.x - enemy.x
    if enemy.y != game.player.y or not 1 <= abs(dx) <= 9:
        return
    direction = Direction.RIGHT if dx > 0 else Direction.LEFT
    if any(game.depth.tile_at(advance(enemy.pos, direction, offset)) not in WALKABLE
           for offset in range(1, abs(dx))):
        return
    enemy.phase, enemy.state_dir = "fire_tell", direction
    enemy.facing = direction
    enemy.fire_cooldown = 3
    enemy.next_action_beat = game.beat + 1
    game._emit("DRAGON_FIRE_TELL", enemy.pos, enemy_id=enemy.id, direction=direction)


def _dragon(game: ClassicKernel, enemy: ClassicEnemy) -> bool:
    if enemy.phase == "fire_tell":
        direction = enemy.state_dir
        cells = []
        for offset in range(1, 10):
            destination = advance(enemy.pos, direction, offset)
            if game.depth.tile_at(destination) not in WALKABLE:
                break
            cells.append(destination)
        enemy.phase, enemy.state_dir = "idle", None
        game._emit("DRAGON_FIREBALL", enemy.pos, enemy_id=enemy.id, cells=cells)
        for destination in cells:
            player_covered = enemy.native_id == 403 and destination == game.player.pos and game._grabber_covers_hazard()
            target = game.enemy_at(destination)
            if target is not None:
                receive_hit(game, target, 5, "enemy_fireball", origin=enemy.pos, direction=direction)
            for crate in tuple(game.depth.chests):
                if crate.get("container_kind") == "crate" and (crate["x"], crate["y"]) == destination:
                    game._open_chest(crate, explosive=True)
            if destination == game.player.pos and not player_covered:
                game._damage_player(5, f"enemy:{enemy.id}:fireball")
            if game.depth.tile_at(destination) in "~w":
                dry = getattr(game, "_dry_water", None)
                if dry is not None:
                    dry(destination)
                else:
                    _note(game, enemy, "native_dragon_fireball_water")
        enemy.fire_cooldown -= 1
        return True
    result = _red_dragon_move(game, enemy) if enemy.native_id == 403 else _seek(game, enemy, dig_strength=4)
    if enemy.native_id == 403 and result is not None:
        _red_dragon_fire_tell(game, enemy)
    return result is not None


def _spirit_cooldown(game: ClassicKernel, ready_beat: int) -> None:
    for enemy in game.depth.enemies:
        if enemy.native_id == 13:
            enemy.spirit_ready_beat = ready_beat


def _same_native_segment(game: ClassicKernel, origin: Pos, destination: Pos) -> bool:
    loading = game.depth.native.get("loading") or {}
    layout = loading.get("level", loading)
    segments = layout.get("segments") or []
    if isinstance(segments, dict):
        segments = list(segments.values())
    if not segments:
        return True
    ox, oy = game.depth.origin
    border = int(bool(layout.get("borderTile")))

    def segment(pos: Pos) -> int:
        px, py = pos[0] + ox, pos[1] + oy
        for index, record in enumerate(segments, 1):
            bounds = record.get("bounds")
            if isinstance(bounds, list) and len(bounds) == 4:
                x, y, width, height = bounds
                if x - border <= px < x + width + border and y - border <= py < y + height + border:
                    return index
        return 0

    return segment(origin) == segment(destination)


def _wraith_apparition(game: ClassicKernel, enemy: ClassicEnemy) -> None:
    if not enemy.active:
        return
    dx, dy = enemy.last_player_move or (0, 0)
    if enemy.apparition_flip:
        dx, dy = dy, dx
    enemy.apparition_flip = not enemy.apparition_flip
    if enemy.apparition_proximity_pending:
        enemy.apparition_proximity_pending = _distance_sq(enemy.pos, game.player.pos) > 2.9 ** 2
        if enemy.apparition_proximity_pending:
            return
    destination = (game.player.x + dx * 5, game.player.y + dy * 5)
    if not game._can_enemy_enter(enemy, destination):
        return
    # The original checks the lighting retained from before the player's action.
    if destination not in getattr(game, "_pre_action_lit", game._visibility.visible_and_lit):
        return
    # The first eligible spirit attempt initializes the native shared cooldown
    # and returns the previous absent value. A success later resets it to 15.
    if enemy.spirit_ready_beat is None:
        _spirit_cooldown(game, game.beat + 14)
        return
    if game.beat < enemy.spirit_ready_beat or not _same_native_segment(game, enemy.pos, destination):
        return
    enemy.appeared = True
    enemy.revealed = True
    enemy.awake = True
    # Original apparition reveals the spirit now. Its first movement is on
    # the following beat, like an enemy which only woke from reveal.
    enemy.next_action_beat = game.beat + 1
    enemy.move_to(destination)
    enemy.previous_pos = destination
    _spirit_cooldown(game, game.beat + 15)
    game._emit("WRAITH_APPEARED", enemy.pos, enemy_id=enemy.id)


def _mage(game: ClassicKernel, enemy: ClassicEnemy) -> None:
    if enemy.phase == "wind_tell":
        enemy.phase = "idle"
        if enemy.state_dir is not None:
            middle = advance(enemy.pos, enemy.state_dir)
            if game.player.pos == advance(enemy.pos, enemy.state_dir, 2) and game._can_enemy_enter(enemy, middle):
                move_player = getattr(game, "_move_player", None)
                if move_player is not None and move_player(middle):
                    game._emit("MAGE_WIND", enemy.pos, enemy_id=enemy.id, target=middle)
        return
    dx, dy = game.player.x - enemy.x, game.player.y - enemy.y
    if (not (dx and dy)) and abs(dx) + abs(dy) == 2:
        direction = _direction(enemy.pos, game.player.pos)
        if _line_clear(game, enemy, direction, 2):
            _note(game, enemy, "native_vault_mage_wind_order")
            enemy.phase, enemy.state_dir = "wind_tell", direction
            enemy.next_action_beat = game.beat + 1
            game._emit("MAGE_WIND_TELL", enemy.pos, enemy_id=enemy.id, direction=direction)
            return
    _seek(game, enemy)


def _act(game: ClassicKernel, enemy: ClassicEnemy) -> bool:
    native_id = enemy.kind
    if native_id in SLIME_ROUTES:
        return _slime(game, enemy)
    elif native_id in BATS:
        return _bat(game, enemy)
    elif native_id == 12:
        return _zombie(game, enemy)
    elif native_id in DRAGONS:
        return _dragon(game, enemy)
    elif native_id in MINOTAURS:
        return _minotaur(game, enemy)
    elif native_id == 105:
        _mage(game, enemy)
    elif native_id == 16:
        _seek_octants(game, enemy, flee=True)
    elif enemy.headless:
        if enemy.state_dir is not None:
            return _try_step(game, enemy, enemy.state_dir) is not None
    elif native_id in SHOPS:
        _note(game, enemy, "native_shopkeeper_provocation_and_stock")
        _seek_octants(game, enemy, flee=False, minimum=1)
    elif native_id in SKELETONS | {9, 10, 11, 13, 14, 15, 102, 204}:
        if not enemy.phased_out:
            return _seek(game, enemy) is not None
        if native_id == 11:
            # A ghost's stasis idle settles its current tile as the previous position.
            enemy.previous_pos = enemy.pos
    elif enemy.native_type in {"Leprechaun", "LeprechaunAngry"}:
        _note(game, enemy, "native_leprechaun_escape_anger_and_gold")
        _seek_octants(game, enemy, flee=enemy.phase != "angry" and enemy.native_type != "LeprechaunAngry")
    elif native_id != 0:
        _note(game, enemy, "unsupported_native_enemy", native_type=enemy.native_type)
    return True


def resolve_enemies(game: ClassicKernel) -> None:
    for enemy in game.depth.enemies:
        if enemy.hp > 0 and enemy.native_id == 13 and not enemy.appeared:
            _wraith_apparition(game, enemy)
    target = game.player.pos
    ordered = sorted(game.depth.enemies, key=lambda enemy: (
        -enemy.priority, _distance_sq(enemy.pos, target),
        _distance_sq(enemy.previous_pos or enemy.pos, target), enemy.id,
    ))
    pending = []
    for enemy in ordered:
        if not enemy.solid:
            continue
        if enemy.disguise:
            if enemy.native_id == 14:
                # Proximity reacts to an adjacency established before this
                # input. Stepping up to a dormant trapchest does not wake it
                # for the enemy phase of that same input.
                if _distance_sq(enemy.pos, game._previous_player_pos) == 1:
                    _reveal_mimic(game, enemy)
            elif enemy.pos in game._visibility.visible and _distance_sq(enemy.pos, game.player.pos) == 1:
                _note(game, enemy, "native_mimic_disguise_attack_order")
                _reveal_mimic(game, enemy)
        if not _may_act(game, enemy):
            # BeatDelay only counts down on beats when Character.canAct is set.
            if game.beat < enemy.next_action_beat:
                enemy.next_action_beat += 1
            continue
        if enemy.grabbing or enemy.disguise or enemy.id in game._knocked_back:
            continue
        pending.append(enemy)
    while pending:
        deferred = []
        for enemy in pending:
            if not _resolve_enemy_action(game, enemy):
                deferred.append(enemy)
        if len(deferred) == len(pending):
            # The remaining blocked actions have no dependency that can move.
            for enemy in deferred:
                if enemy.kind == 12:
                    _zombie(game, enemy, retry=False)
                    enemy.next_action_beat = game.beat + enemy.interval
                elif enemy.kind in MINOTAURS and enemy.phase == "charge":
                    _minotaur(game, enemy, retry=False)
                else:
                    if enemy.kind == 403 and enemy.state_dir is not None:
                        collision = advance(enemy.pos, enemy.state_dir)
                        if not enemy.revealed and game.depth.tile_at(collision) in WALKABLE:
                            enemy.phase = "random"
                        enemy.state_dir = None
                        _red_dragon_trample(game, enemy)
                    enemy.next_action_beat = game.beat + 1
                    if enemy.kind == 403:
                        _red_dragon_fire_tell(game, enemy)
                enemy.previous_pos = enemy.pos
            break
        pending = deferred


def _resolve_enemy_action(game: ClassicKernel, enemy: ClassicEnemy) -> bool:
    if enemy.hp <= 0:
        return True
    if enemy.freeze_turns:
        enemy.freeze_turns -= 1
        return True
    if game.beat < enemy.next_action_beat:
        if enemy.kind == 403 and enemy.phase != "fire_tell":
            _red_dragon_fire_tell(game, enemy)
        if enemy.kind in SKELETONS | {102, 105} and not enemy.headless and not enemy.primed:
            enemy.primed = True
            game._emit("ENEMY_TELL", enemy.pos, enemy_id=enemy.id)
        return True
    enemy.primed = False
    # These minibosses become sunken but their regular AI step still crosses water.
    if enemy.in_water and not enemy.floating and enemy.native_id not in MINOTAURS | {403}:
        enemy.in_water = False
        if game.depth.tile_at(enemy.pos) == "~":
            game._dry_water(enemy.pos)
        if enemy.native_id in SLIME_ROUTES and enemy.path_index is not None:
            enemy.facing = SLIME_ROUTES[enemy.native_id][enemy.path_index]
        elif enemy.native_id == 12 and isinstance(enemy.facing, Direction):
            enemy.facing = OPPOSITE[enemy.facing]
        elif enemy.kind in SKELETONS and not enemy.headless:
            _seek(game, enemy, face_only=True)
        game._emit("ENEMY_EXIT_WATER", enemy.pos, enemy_id=enemy.id)
    else:
        action_deadline = enemy.next_action_beat
        if not enemy.act(game):
            return False
        if enemy.next_action_beat != action_deadline:
            return True
    enemy.next_action_beat = game.beat + enemy.interval
    return True
