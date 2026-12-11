# -*- coding: utf-8 -*-
"""横切工具函数：载重判定、时间换算、稳定排序等无状态小工具。"""
from . import config
from .types import Direction


def is_full_load(load_kg: int) -> bool:
    """是否达到群控满载线。

    达到满载线后，厅外顺呼不再停靠（需求：满了就别再停了，停了也上不去）。
    用 >= 而不是 >：载重恰好压线时，再来任何一位合规体重（最小 40kg）的乘客
    都必然超载，开门也接不上人，属于纯粹的空停。
    """
    return load_kg >= config.FULL_LOAD_KG


def near_capacity(load_kg: int) -> bool:
    """是否逼近硬件超载线：连最轻的乘客都上不来时，派梯直接排除。"""
    return load_kg + config.MIN_RIDER_KG > config.CAPACITY_KG


def remaining_capacity(load_kg: int) -> int:
    return max(0, config.CAPACITY_KG - load_kg)


def estimated_riders(load_kg: int) -> int:
    """按平均体重粗估车内人数（只用于屏显提示，不用于调度决策）。"""
    if load_kg <= 0:
        return 0
    return max(1, int(round(load_kg / 70.0)))


def clamp(value: int, low: int, high: int) -> int:
    return max(low, min(high, value))


def direction_value(direction: Direction) -> str:
    return direction.value


def format_floor(floor: int) -> str:
    return '%02d' % floor


def safe_int(value, default: int = 0) -> int:
    try:
        return int(value)
    except (TypeError, ValueError):
        return default
