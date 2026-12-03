"""Rule constants and protocol enums for SPEC v1.4."""

from enum import Enum
from types import MappingProxyType
from typing import NamedTuple


class ValueEnum(str, Enum):
    def __str__(self) -> str:
        return self.value


class Direction(ValueEnum):
    UP = "UP"
    DOWN = "DOWN"
    LEFT = "LEFT"
    RIGHT = "RIGHT"


# Stable order for the Wisps' PRNG draw.
DIRECTIONS = tuple(Direction)
VECTORS = MappingProxyType(dict(zip(DIRECTIONS, [(0, -1), (0, 1), (-1, 0), (1, 0)])))
OPPOSITE = MappingProxyType(dict(zip(DIRECTIONS, [
    Direction.DOWN, Direction.UP, Direction.RIGHT, Direction.LEFT,
])))
ORBIT_CYCLE = (Direction.RIGHT, Direction.DOWN, Direction.LEFT, Direction.UP)


class Tile(ValueEnum):
    GROUND = "."
    DOOR_OPEN = "/"
    DOOR_CLOSED = "+"
    WATER = "~"
    SPRING_DOOR_CLOSED = "="
    SPRING_DOOR_OPEN = "-"
    DIRT_WALL = "d"
    STONE_WALL = "s"
    BEDROCK = "#"
    STAIRS_LOCKED = "<"
    STAIRS_OPEN = ">"


UNKNOWN_TILE = "?"
WALKABLE = frozenset({
    Tile.GROUND, Tile.DOOR_OPEN, Tile.SPRING_DOOR_OPEN, Tile.WATER, Tile.STAIRS_LOCKED, Tile.STAIRS_OPEN,
})
SPRING_DOORS = frozenset({Tile.SPRING_DOOR_OPEN, Tile.SPRING_DOOR_CLOSED})
SOFT_BARRIERS = frozenset({Tile.DOOR_CLOSED, Tile.DIRT_WALL}) | SPRING_DOORS
HARD_BARRIERS = frozenset({Tile.STONE_WALL, Tile.BEDROCK})
CRUSHABLE = SOFT_BARRIERS | {Tile.STONE_WALL}


class Weapon(ValueEnum):
    SHORT_BLADE = "SHORT_BLADE"
    HEAVY_BLADE = "HEAVY_BLADE"
    CLEAVER = "CLEAVER"
    PIKE = "PIKE"
    LANCE = "LANCE"

    @property
    def base_damage(self) -> int:
        return 2 if self == Weapon.HEAVY_BLADE else 1


class Action(ValueEnum):
    MOVE_UP = "MOVE_UP"
    MOVE_DOWN = "MOVE_DOWN"
    MOVE_LEFT = "MOVE_LEFT"
    MOVE_RIGHT = "MOVE_RIGHT"
    USE_BOMB = "USE_BOMB"
    USE_FOOD = "USE_FOOD"
    WAIT = "WAIT"
    MISS_BEAT = "MISS_BEAT"


MOVE_DIRECTIONS = MappingProxyType({Action(f"MOVE_{direction}"): direction for direction in DIRECTIONS})
BOT_ACTIONS = frozenset(Action) - {Action.MISS_BEAT}


class TrapType(ValueEnum):
    SPIKE = "SPIKE"
    BOUNCE_UP = "BOUNCE_UP"
    BOUNCE_DOWN = "BOUNCE_DOWN"
    BOUNCE_LEFT = "BOUNCE_LEFT"
    BOUNCE_RIGHT = "BOUNCE_RIGHT"
    BOMB_TRAP = "BOMB_TRAP"


BOUNCE_DIRECTIONS = MappingProxyType({TrapType(f"BOUNCE_{direction}"): direction for direction in DIRECTIONS})


class ItemKind(ValueEnum):
    COINS = "COINS"
    WEAPON = "WEAPON"
    FOOD = "FOOD"
    BOMB = "BOMB"


class BombSource(ValueEnum):
    PLAYER = "player"
    TRAP = "trap"


class EnemyType(ValueEnum):
    STATIC_CORE = "STATIC_CORE"
    AXIS_HOPPER = "AXIS_HOPPER"
    ORBIT_CUBE = "ORBIT_CUBE"
    CADENCE_GUARD = "CADENCE_GUARD"
    PATROL_HUSK = "PATROL_HUSK"
    DRIFT_WISP = "DRIFT_WISP"
    SPLIT_GUARD = "SPLIT_GUARD"
    ARMORED_SPLIT = "ARMORED_SPLIT"
    SHY_SHADE = "SHY_SHADE"
    CLING_STALKER = "CLING_STALKER"
    PALE_STALKER = "PALE_STALKER"
    DUSK_CHASER = "DUSK_CHASER"
    CHAOS_WISP_KING = "CHAOS_WISP_KING"
    RAM_WARDEN = "RAM_WARDEN"
    BEAM_WYRM = "BEAM_WYRM"


class EnemyVariant(ValueEnum):
    STANDARD = "STANDARD"
    RAPID = "RAPID"
    HEAVY = "HEAVY"
    BRAWLER = "BRAWLER"


class EnemyState(ValueEnum):
    NORMAL = "NORMAL"
    CHARGING = "CHARGING"
    STUNNED = "STUNNED"
    CHARGING_BEAM = "CHARGING_BEAM"


class EnemyStats(NamedTuple):
    hp: int
    damage: int
    coins: int
    first_depth: int


ENEMY_STATS = MappingProxyType({
    EnemyType.STATIC_CORE: EnemyStats(1, 0, 1, 1),
    EnemyType.AXIS_HOPPER: EnemyStats(2, 2, 2, 1),
    EnemyType.ORBIT_CUBE: EnemyStats(1, 1, 2, 2),
    EnemyType.CADENCE_GUARD: EnemyStats(1, 1, 2, 1),
    EnemyType.PATROL_HUSK: EnemyStats(1, 2, 1, 1),
    EnemyType.DRIFT_WISP: EnemyStats(1, 1, 2, 1),
    EnemyType.SPLIT_GUARD: EnemyStats(2, 3, 3, 2),
    EnemyType.ARMORED_SPLIT: EnemyStats(3, 4, 4, 3),
    EnemyType.SHY_SHADE: EnemyStats(1, 2, 2, 2),
    EnemyType.CLING_STALKER: EnemyStats(1, 0, 1, 1),
    EnemyType.PALE_STALKER: EnemyStats(2, 0, 3, 3),
    EnemyType.DUSK_CHASER: EnemyStats(1, 1, 2, 1),
    EnemyType.CHAOS_WISP_KING: EnemyStats(2, 3, 10, 1),
    EnemyType.RAM_WARDEN: EnemyStats(3, 4, 10, 1),
    EnemyType.BEAM_WYRM: EnemyStats(6, 6, 20, 2),
})
ENEMY_VARIANTS = MappingProxyType({
    **{(kind, EnemyVariant.STANDARD): stats for kind, stats in ENEMY_STATS.items()},
    (EnemyType.DRIFT_WISP, EnemyVariant.RAPID): EnemyStats(1, 2, 3, 2),
    (EnemyType.CHAOS_WISP_KING, EnemyVariant.HEAVY): EnemyStats(3, 4, 15, 2),
    (EnemyType.RAM_WARDEN, EnemyVariant.HEAVY): EnemyStats(5, 5, 15, 2),
    (EnemyType.BEAM_WYRM, EnemyVariant.BRAWLER): EnemyStats(4, 4, 10, 1),
})
MINIBOSS_TYPES = frozenset({EnemyType.CHAOS_WISP_KING, EnemyType.RAM_WARDEN, EnemyType.BEAM_WYRM})
GRAB_HP = MappingProxyType({EnemyType.CLING_STALKER: 4, EnemyType.PALE_STALKER: 6})
DORMANT_TYPES = frozenset({
    EnemyType.CADENCE_GUARD, EnemyType.SPLIT_GUARD, EnemyType.ARMORED_SPLIT, EnemyType.SHY_SHADE,
    EnemyType.CLING_STALKER, EnemyType.PALE_STALKER, EnemyType.RAM_WARDEN, EnemyType.BEAM_WYRM,
})
FLOATING_TYPES = frozenset({
    EnemyType.DRIFT_WISP, EnemyType.CHAOS_WISP_KING, EnemyType.SHY_SHADE, EnemyType.DUSK_CHASER,
})
WATER_IMMUNE = FLOATING_TYPES | {EnemyType.BEAM_WYRM}
AMBUSH_START_BEAT = 24
AMBUSH_INTERVAL = 32
AMBUSH_RANGE = 6
DEPTH_BOSSES = MappingProxyType({
    1: EnemyType.CHAOS_WISP_KING, 2: EnemyType.RAM_WARDEN, 3: EnemyType.BEAM_WYRM,
})
DEPTH_BEATS = MappingProxyType({1: 337, 2: 350, 3: 404})
MAX_HP = 10
FOOD_HEAL = 4
BOMB_FUSE = 2
BOMB_DAMAGE = 4
BEAM_DAMAGE = 5
PLAYER_SPIKE_DAMAGE = 2
ENEMY_SPIKE_DAMAGE = 1
SIGHT_RADIUS = 5
FIRST_TURN_MS = 1000
TURN_MS = 50
TIMEOUT_LIMIT = 20
SCHEMA_VERSION = "1.4"


class GameReason(ValueEnum):
    CLEARED = "CLEARED"
    DEAD = "DEAD"
    TIMEOUT_DEPTH = "TIMEOUT_DEPTH"
    BOT_TIMEOUT = "BOT_TIMEOUT"
    BOT_EOF = "BOT_EOF"
    BOT_CRASH = "BOT_CRASH"


class Mode(ValueEnum):
    DOJO = "dojo"
    VAULT = "vault"
