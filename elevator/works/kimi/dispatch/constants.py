# -*- coding: utf-8 -*-
"""大楼、轿厢和调度周期使用的公共常量。"""

UP = 'UP'
DOWN = 'DOWN'
NONE = 'NONE'
OUT = 'OUT'
DIRECTIONS = (UP, DOWN)

IDLE = 'IDLE'
MOVING = 'MOVING'
OPENING = 'OPENING'
OPEN = 'OPEN'
CLOSING = 'CLOSING'

FLOORS = 20
LOBBY = 1
BOSS_FLOOR = 20
CAR_COUNT = 3
CAPACITY_KG = 1000
FULL_KG = 800
MOVE_SECONDS = 2
DOOR_SECONDS = 2
DWELL_SECONDS = 2
REPRESS_SECONDS = 60

NORMAL = 'NORMAL'
UPPEAK = 'UPPEAK'

ASSIGN_REVIEW_SECONDS = 3
ASSIGNMENT_HYSTERESIS = 5.0
AGING_START_SECONDS = 25
AGING_WEIGHT = 0.16
LONG_WAIT_SECONDS = 120
PARK_DELAY_SECONDS = 18
DOOR_EXTRA_HOLD_SECONDS = 2
HISTORY_SECONDS = 300
TREND_WINDOW_SECONDS = 90

CAR_NAMES = 'ABC'


def opposite(direction):
    if direction == UP:
        return DOWN
    if direction == DOWN:
        return UP
    return NONE


def sign(direction):
    if direction == UP:
        return 1
    if direction == DOWN:
        return -1
    return 0


def direction_between(start, end):
    if end > start:
        return UP
    if end < start:
        return DOWN
    return NONE


def ahead(floor, target, direction):
    if direction == UP:
        return target > floor
    if direction == DOWN:
        return target < floor
    return False


def distance_on_way(floor, target, direction):
    """沿 direction 到 target 的距离；反向目标返回 None。"""
    delta = (target - floor) * sign(direction)
    return delta if delta >= 0 else None


def valid_floor(floor):
    return isinstance(floor, int) and LOBBY <= floor <= FLOORS


def zone_of(floor):
    if floor <= 6:
        return 'LOW'
    if floor <= 13:
        return 'MID'
    if floor <= 19:
        return 'HIGH'
    return 'VIP'
