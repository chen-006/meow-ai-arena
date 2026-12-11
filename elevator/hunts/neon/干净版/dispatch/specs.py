# -*- coding: utf-8 -*-
"""Physical parameters, operating modes, and direction utilities."""
from __future__ import annotations

MIN_FLOOR = 1
MAX_FLOOR = 20
LOBBY_FLOOR = 1
PUBLIC_TOP = 19
EXEC_FLOOR = 20
CAR_TOTAL = 3
CAR_LABELS = ('A', 'B', 'C')

RATED_KG = 1000
BYPASS_KG = 800
VIP_MAX_BOARD_KG = 880
MIN_WEIGHT_KG = 40

SEC_MOVE = 2
SEC_DOOR_OPEN = 2
SEC_DOOR_CLOSE = 2
SEC_DWELL = 2
SEC_AVG_STOP = 7.5

UP = 'UP'
DOWN = 'DOWN'
NONE = 'NONE'
OUT = 'OUT'
VALID_LIGHTS = (UP, DOWN, NONE, OUT)
DIRS = (UP, DOWN)

ST_IDLE = 'IDLE'
ST_MOVING = 'MOVING'
ST_OPENING = 'OPENING'
ST_OPEN = 'OPEN'
ST_CLOSING = 'CLOSING'
DOOR_ACTIVE = (ST_OPENING, ST_OPEN, ST_CLOSING)

MODE_NORMAL = 'NORMAL'
MODE_UPPEAK = 'UPPEAK'


def flip_dir(d: str) -> str:
    if d == UP:
        return DOWN
    if d == DOWN:
        return UP
    return NONE


def dir_delta(d: str) -> int:
    if d == UP:
        return 1
    if d == DOWN:
        return -1
    return 0


def dir_from_to(src: int, dst: int) -> str:
    if dst > src:
        return UP
    if dst < src:
        return DOWN
    return NONE


def in_bounds(floor: int) -> bool:
    return isinstance(floor, int) and MIN_FLOOR <= floor <= MAX_FLOOR


def is_ahead(origin: int, target: int, direction: str) -> bool:
    if direction == UP:
        return target > origin
    if direction == DOWN:
        return target < origin
    return False
