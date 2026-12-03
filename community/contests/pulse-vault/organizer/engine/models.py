"""Scenario inputs and in-memory engine state."""

from __future__ import annotations

from dataclasses import asdict, dataclass, field
from math import isfinite
from typing import Any

from .config import (
    Action, AMBUSH_INTERVAL, AMBUSH_START_BEAT, BOMB_FUSE, BombSource, Direction,
    DEPTH_BEATS, ENEMY_VARIANTS, GRAB_HP, MAX_HP, MINIBOSS_TYPES,
    EnemyState, EnemyStats, EnemyType, EnemyVariant, GameReason, ItemKind,
    Tile, TrapType, VECTORS, WALKABLE, Weapon,
)


Pos = tuple[int, int]


def advance(pos: Pos, direction: Direction, distance: int = 1) -> Pos:
    dx, dy = VECTORS[direction]
    return pos[0] + dx * distance, pos[1] + dy * distance


@dataclass
class Position:
    x: int
    y: int

    @property
    def pos(self) -> Pos:
        return self.x, self.y

    def move_to(self, pos: Pos) -> None:
        self.x, self.y = pos


@dataclass
class Player(Position):
    hp: int | None = None
    max_hp: int = MAX_HP
    facing: Direction = Direction.RIGHT
    weapon: Weapon = Weapon.SHORT_BLADE
    dig_power: int = 1
    bombs: int = 1
    foods: int = 0
    coins: int = 0
    chain_streak: int = 0
    multiplier: int = 1
    grabbed_by: int | None = None
    in_water: bool = False

    def __post_init__(self) -> None:
        self.facing = Direction(self.facing)
        self.weapon = Weapon(self.weapon)
        if type(self.max_hp) is not int or not 1 <= self.max_hp <= MAX_HP:
            raise ValueError(f"player max_hp must be an integer from 1 to {MAX_HP}")
        if self.hp is None:
            self.hp = self.max_hp
        if type(self.hp) is not int or not 0 <= self.hp <= self.max_hp:
            raise ValueError(f"player hp must be an integer from 0 to {self.max_hp}")

    def reset_chain(self) -> None:
        self.chain_streak = 0
        self.multiplier = 1

    def advance_chain(self) -> None:
        self.chain_streak += 1
        self.multiplier = min(3, 1 + self.chain_streak // 3)


@dataclass
class Room:
    """Upper-left interior coordinate and interior size, excluding perimeter."""

    x: int
    y: int
    width: int
    height: int

    def contains(self, pos: Pos) -> bool:
        return self.x <= pos[0] < self.x + self.width and self.y <= pos[1] < self.y + self.height

    def perimeter_contains(self, pos: Pos) -> bool:
        return (
            self.x - 1 <= pos[0] <= self.x + self.width
            and self.y - 1 <= pos[1] <= self.y + self.height
            and not self.contains(pos)
        )


@dataclass
class Trap(Position):
    type: TrapType

    def __post_init__(self) -> None:
        self.type = TrapType(self.type)


@dataclass
class ItemDrop:
    kind: ItemKind
    amount: int | None = None
    weapon: Weapon | None = None

    def __post_init__(self) -> None:
        self.kind = ItemKind(self.kind)
        if self.kind == ItemKind.COINS:
            if type(self.amount) is not int or self.amount < 1:
                raise ValueError("coins needs a positive integer amount")
        elif self.amount is not None:
            raise ValueError("only coins has an amount")
        if self.kind == ItemKind.WEAPON:
            self.weapon = Weapon(self.weapon)
        elif self.weapon is not None:
            raise ValueError("only a weapon drop has a weapon")


@dataclass
class GroundItem(ItemDrop, Position):
    @classmethod
    def from_drop(cls, pos: Pos, drop: ItemDrop) -> GroundItem:
        return cls(*pos, drop.kind, drop.amount, drop.weapon)

    def to_dict(self) -> dict:
        return {key: value for key, value in asdict(self).items() if value is not None}


@dataclass
class Chest(Position):
    drop: ItemDrop

    def __post_init__(self) -> None:
        if isinstance(self.drop, dict):
            self.drop = ItemDrop(**self.drop)
        if self.drop.kind == ItemKind.COINS:
            raise ValueError("chests contain a weapon, food, or bomb")


@dataclass
class Bomb(Position):
    fuse: int = BOMB_FUSE
    source: BombSource = BombSource.PLAYER

    def __post_init__(self) -> None:
        self.source = BombSource(self.source)
        if type(self.fuse) is not int or self.fuse < 1:
            raise ValueError("a live bomb must have a positive integer fuse")


@dataclass
class Enemy(Position):
    id: int
    type: EnemyType
    hp: int | None = None
    max_hp: int | None = None
    primed: bool = False
    split: bool = False
    flee_dir: Direction | None = None
    phased_out: bool | None = None
    ai_state: EnemyState = EnemyState.NORMAL
    state_dir: Direction | None = None
    stun_turns: int = 0
    is_boss: bool | None = None
    grabbing: bool = False
    patrol_dir: Direction | None = None
    state_phase: Direction | int | None = None
    awake: bool | None = None
    in_water: bool = False
    variant: EnemyVariant = EnemyVariant.STANDARD
    next_action_beat: int | None = None

    @property
    def stats(self) -> EnemyStats:
        return ENEMY_VARIANTS[self.type, self.variant]

    def __post_init__(self) -> None:
        self.type = EnemyType(self.type)
        self.variant = EnemyVariant(self.variant)
        if (self.type, self.variant) not in ENEMY_VARIANTS:
            raise ValueError(f"unsupported variant {self.variant} for {self.type}")
        self.ai_state = EnemyState(self.ai_state)
        if self.variant == EnemyVariant.BRAWLER and self.ai_state == EnemyState.CHARGING_BEAM:
            raise ValueError("a Brawler cannot charge a beam")
        if self.type == EnemyType.BEAM_WYRM:
            if self.next_action_beat is None:
                self.next_action_beat = 0 if self.ai_state == EnemyState.CHARGING_BEAM else 1
            if type(self.next_action_beat) is not int or self.next_action_beat < 0:
                raise ValueError("next_action_beat must be a nonnegative integer")
        elif self.next_action_beat is not None:
            raise ValueError("only Beam Wyrms have a next_action_beat")
        if self.grabbing and self.type not in GRAB_HP:
            raise ValueError("only Stalkers can grab")
        if self.awake is not None and type(self.awake) is not bool:
            raise ValueError("awake must be a boolean")
        if self.phased_out is not None and type(self.phased_out) is not bool:
            raise ValueError("phased_out must be a boolean")
        initial_hp = GRAB_HP[self.type] if self.grabbing else self.stats.hp
        self.max_hp = initial_hp if self.max_hp is None else self.max_hp
        self.hp = self.max_hp if self.hp is None else self.hp
        if self.is_boss is None:
            self.is_boss = self.type in MINIBOSS_TYPES
        for name in ("flee_dir", "state_dir", "patrol_dir"):
            direction = getattr(self, name)
            if direction is not None:
                setattr(self, name, Direction(direction))
        if self.type == EnemyType.PATROL_HUSK and self.patrol_dir is None:
            self.patrol_dir = Direction.RIGHT
        if self.type == EnemyType.AXIS_HOPPER:
            self.state_phase = Direction.UP if self.state_phase is None else Direction(self.state_phase)
            if self.state_phase not in (Direction.UP, Direction.DOWN):
                raise ValueError("Axis Hopper phase must be UP or DOWN")
        elif self.type == EnemyType.ORBIT_CUBE:
            self.state_phase = 0 if self.state_phase is None else self.state_phase
            if type(self.state_phase) is not int or not 0 <= self.state_phase <= 3:
                raise ValueError("Orbit Cube phase must be an integer from 0 to 3")
        elif self.state_phase is not None:
            raise ValueError("only Axis Hoppers and Orbit Cubes have a state_phase")
        if self.split and self.flee_dir is None:
            raise ValueError("a split enemy must have a flee direction")
        if self.ai_state in (EnemyState.CHARGING, EnemyState.CHARGING_BEAM) and self.state_dir is None:
            raise ValueError("a charging enemy must have a state direction")


@dataclass
class DepthState:
    """Initial depth supplied by a Dojo scenario or a vault generator.

    The simulator copies supplied depths and owns their mutable state. Initial
    tiles are rows of protocol characters or lists of Tile values. The initial
    player position comes from spawn. A custom starting player can supply stats.
    """

    depth: int
    tiles: list[str | list[Tile]]
    spawn: Pos
    max_beats: int | None = None
    rooms: list[Room] = field(default_factory=list)
    traps: list[Trap] = field(default_factory=list)
    chests: list[Chest] = field(default_factory=list)
    ground_items: list[GroundItem] = field(default_factory=list)
    active_bombs: list[Bomb] = field(default_factory=list)
    enemies: list[Enemy] = field(default_factory=list)
    ambush_quota: int | None = None
    ambush_start_beat: int = AMBUSH_START_BEAT
    ambush_interval: int = AMBUSH_INTERVAL

    def __post_init__(self) -> None:
        if type(self.depth) is not int or self.depth not in DEPTH_BEATS:
            raise ValueError("depth must be 1, 2, or 3")
        self.max_beats = DEPTH_BEATS[self.depth] if self.max_beats is None else self.max_beats
        if type(self.max_beats) is not int or self.max_beats < 1:
            raise ValueError("max_beats must be a positive integer")
        if self.ambush_quota is not None and (type(self.ambush_quota) is not int or self.ambush_quota < 0):
            raise ValueError("ambush_quota must be a nonnegative integer")
        if type(self.ambush_start_beat) is not int or self.ambush_start_beat < 0:
            raise ValueError("ambush_start_beat must be a nonnegative integer")
        if type(self.ambush_interval) is not int or self.ambush_interval < 1:
            raise ValueError("ambush_interval must be a positive integer")
        if not self.tiles or not self.tiles[0] or any(len(row) != len(self.tiles[0]) for row in self.tiles):
            raise ValueError("tiles must be a nonempty rectangle")
        self.tiles = [[Tile(tile) for tile in row] for row in self.tiles]
        self.spawn = tuple(self.spawn)
        if len(self.spawn) != 2 or not self.inside(self.spawn) or self.tile_at(self.spawn) not in WALKABLE:
            raise ValueError("spawn must be on a walkable tile")
        for entities in (self.traps, self.chests, self.ground_items, self.active_bombs, self.enemies):
            for entity in entities:
                if not self.inside(entity.pos) or self.tile_at(entity.pos) not in WALKABLE:
                    raise ValueError(f"{type(entity).__name__} must be on a walkable tile")
        if any(
            room.width <= 0 or room.height <= 0
            or not self.inside((room.x, room.y))
            or not self.inside((room.x + room.width - 1, room.y + room.height - 1))
            for room in self.rooms
        ):
            raise ValueError("room interiors must be nonempty and within the map")
        for label, entities in (("enemy", self.enemies), ("trap", self.traps), ("chest", self.chests)):
            if len({entity.pos for entity in entities}) != len(entities):
                raise ValueError(f"duplicate {label} position")
        if len({enemy.id for enemy in self.enemies}) != len(self.enemies):
            raise ValueError("duplicate enemy ID")
        if any(type(enemy.id) is not int or enemy.id < 0 for enemy in self.enemies):
            raise ValueError("enemy IDs must be nonnegative integers")
        chest_positions = {chest.pos for chest in self.chests}
        if self.spawn in chest_positions or any(enemy.pos in chest_positions for enemy in self.enemies):
            raise ValueError("chests cannot share a cell with the player or enemies")
        if any(enemy.pos == self.spawn and not enemy.grabbing for enemy in self.enemies):
            raise ValueError("spawn cannot share a cell with a enemy that is not grabbing")

    @classmethod
    def from_dict(cls, data: dict[str, Any]) -> DepthState:
        """Build a depth from JSON-compatible fields named as in this class."""
        fields = dict(data)
        for key, entity_type in (
            ("rooms", Room), ("traps", Trap), ("chests", Chest), ("ground_items", GroundItem),
            ("active_bombs", Bomb), ("enemies", Enemy),
        ):
            if key in fields:
                fields[key] = [entity_type(**item) for item in fields[key]]
        return cls(**fields)

    @property
    def width(self) -> int:
        return len(self.tiles[0])

    @property
    def height(self) -> int:
        return len(self.tiles)

    def inside(self, pos: Pos) -> bool:
        x, y = pos
        return type(x) is int and type(y) is int and 0 <= x < self.width and 0 <= y < self.height

    def tile_at(self, pos: Pos) -> Tile:
        return self.tiles[pos[1]][pos[0]] if self.inside(pos) else Tile.BEDROCK

    def set_tile(self, pos: Pos, tile: Tile) -> None:
        self.tiles[pos[1]][pos[0]] = tile

    def tile_rows(self) -> list[str]:
        return ["".join(row) for row in self.tiles]


@dataclass(frozen=True)
class TurnDecision:
    """Received input or its adjudication. Inject these for deterministic tests."""

    action: Action = Action.MISS_BEAT
    think_ms: float = 0.0
    timed_out: bool = False
    terminal_reason: GameReason | None = None

    def __post_init__(self) -> None:
        try:
            action = Action(self.action)
        except ValueError:
            action = Action.MISS_BEAT
        object.__setattr__(self, "action", Action.MISS_BEAT if self.timed_out or self.terminal_reason else action)
        if type(self.think_ms) not in (float, int) or not isfinite(self.think_ms) or self.think_ms < 0:
            raise ValueError("think_ms must be finite and nonnegative")
        if self.terminal_reason is not None:
            reason = GameReason(self.terminal_reason)
            if reason not in (GameReason.BOT_EOF, GameReason.BOT_CRASH):
                raise ValueError("a decision can only report process EOF or crash")
            if self.timed_out:
                raise ValueError("EOF or crash is distinct from timeout")
            object.__setattr__(self, "terminal_reason", reason)


@dataclass
class ReplayFrame:
    turn_id: int
    beat: int
    action: Action
    think_ms: float
    timed_out: bool
    player: dict
    true_tiles: list[str]
    explored_mask: list[str]
    visible_mask: list[str]
    traps: list[dict]
    chests: list[dict]
    ground_items: list[dict]
    active_bombs: list[dict]
    enemies: list[dict]
    events: list[dict]
    bot_view: dict
    state_hash: str

    def to_dict(self) -> dict:
        return asdict(self)
