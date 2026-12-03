# Generated from the shared practice rules.
from enum import Enum
from types import MappingProxyType

class ValueEnum(str, Enum):

    def __str__(self) -> str:
        return self.value

class Direction(ValueEnum):
    UP = 'UP'
    DOWN = 'DOWN'
    LEFT = 'LEFT'
    RIGHT = 'RIGHT'
DIRECTIONS = tuple(Direction)
VECTORS = MappingProxyType(dict(zip(DIRECTIONS, [(0, -1), (0, 1), (-1, 0), (1, 0)])))
OPPOSITE = MappingProxyType(dict(zip(DIRECTIONS, [Direction.DOWN, Direction.UP, Direction.RIGHT, Direction.LEFT])))

class Action(ValueEnum):
    MOVE_UP = 'MOVE_UP'
    MOVE_DOWN = 'MOVE_DOWN'
    MOVE_LEFT = 'MOVE_LEFT'
    MOVE_RIGHT = 'MOVE_RIGHT'
    USE_BOMB = 'USE_BOMB'
    USE_FOOD = 'USE_FOOD'
    WAIT = 'WAIT'
    MISS_BEAT = 'MISS_BEAT'
MOVE_DIRECTIONS = MappingProxyType({Action(f'MOVE_{direction}'): direction for direction in DIRECTIONS})
