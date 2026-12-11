# -*- coding: utf-8 -*-
"""小工具：方向换算、分区查表、滑动窗口。"""
from __future__ import annotations

from collections import deque

from .config import UP, DOWN, NONE, ZONES


def opposite(direction):
    """方向灯取反。NONE/OUT 取反还是 NONE。"""
    if direction == UP:
        return DOWN
    if direction == DOWN:
        return UP
    return NONE


def step_of(direction):
    """方向对应的楼层增量。"""
    return 1 if direction == UP else -1


def ahead(floor, other, direction):
    """other 楼层是不是在 floor 的 direction 方向上（不含本层）。"""
    if direction == UP:
        return other > floor
    if direction == DOWN:
        return other < floor
    return False


def zone_index(floor):
    """楼层属于哪个分区（0 低区 / 1 中区 / 2 高区）。"""
    for i, (lo, hi) in enumerate(ZONES):
        if lo <= floor <= hi:
            return i
    return len(ZONES) - 1


def clamp(value, lo, hi):
    if value < lo:
        return lo
    if value > hi:
        return hi
    return value


class Rolling(object):
    """按时间滑动的窗口：add 进去的记录只保留 span 秒。

    客流统计、候梯采样都用它。prune 必须在每个 tick 调用。
    """

    def __init__(self, span):
        self.span = span
        self._items = deque()

    def add(self, t, value):
        self._items.append((t, value))

    def prune(self, t):
        limit = t - self.span
        while self._items and self._items[0][0] < limit:
            self._items.popleft()

    def items(self):
        return list(self._items)

    def values(self):
        return [v for _, v in self._items]

    def count(self, pred=None):
        if pred is None:
            return len(self._items)
        return sum(1 for _, v in self._items if pred(v))

    def total(self, key=None):
        if key is None:
            return sum(v for _, v in self._items)
        return sum(key(v) for _, v in self._items)

    def clear(self):
        self._items.clear()

    def __len__(self):
        return len(self._items)
