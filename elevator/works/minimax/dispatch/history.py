# -*- coding: utf-8 -*-
"""上下人历史：每层"有人上车 / 有人下车"的衰减统计。

呼叫簿只知道"有人在按按钮"，不知道"这层平时有多少人进出"。硬件给的载重和人数
变化能反推出每次停靠的上下人数量，这里把它按楼层记下来并随时间衰减：
  * 回防选层时，除了看按键热度，还可以看哪层最近老有人上下车；
  * 报表里能直接看到各层的客流分布，方便判断分区是不是划歪了。
"""
from __future__ import annotations

from .config import FLOORS, HISTORY_DECAY, WINDOW_TICKS
from .util import Rolling

BOARD = 'BOARD'
ALIGHT = 'ALIGHT'


class RideHistory(object):
    """每层上下人数量的衰减累计。"""

    def __init__(self):
        self.boardings = [0.0] * (FLOORS + 1)
        self.alightings = [0.0] * (FLOORS + 1)
        self.window = Rolling(WINDOW_TICKS)      # (楼层, 类型, 人数)
        self.total_boarded = 0
        self.total_alighted = 0
        self.last_board = [-100000] * (FLOORS + 1)
        self.last_alight = [-100000] * (FLOORS + 1)

    # ------------------------------------------------------------ 采样
    def note_boarding(self, t, floor, n):
        """这一层刚上去了 n 个人。"""
        if n <= 0 or not 1 <= floor <= FLOORS:
            return
        self.boardings[floor] += n
        self.total_boarded += n
        self.last_board[floor] = t
        self.window.add(t, (floor, BOARD, n))

    def note_alighting(self, t, floor, n):
        """这一层刚下来了 n 个人。"""
        if n <= 0 or not 1 <= floor <= FLOORS:
            return
        self.alightings[floor] += n
        self.total_alighted += n
        self.last_alight[floor] = t
        self.window.add(t, (floor, ALIGHT, n))

    def tick(self, t):
        self.window.prune(t)
        for f in range(1, FLOORS + 1):
            self.boardings[f] *= HISTORY_DECAY
            self.alightings[f] *= HISTORY_DECAY

    # ------------------------------------------------------------ 指标
    def activity(self, floor):
        """这一层最近的热度：上车算一份，下车算半份。"""
        return self.boardings[floor] + 0.5 * self.alightings[floor]

    def busiest(self, lo, hi, skip=()):
        """[lo, hi] 区间里最近最热闹的楼层；都很冷时返回 None。"""
        best, best_v = None, 0.0
        for f in range(lo, hi + 1):
            if f in skip:
                continue
            v = self.activity(f)
            if v > best_v:
                best, best_v = f, v
        return best

    def recent(self, floor, kind=None):
        """滑窗里这一层（某一类）上下人的总人数。"""
        n = 0
        for _, (f, k, c) in self.window.items():
            if f == floor and (kind is None or k == kind):
                n += c
        return n

    def flows(self):
        """滑窗里各层的 (上车, 下车) 人数，给报表用。"""
        table = {}
        for _, (f, k, c) in self.window.items():
            row = table.setdefault(f, [0, 0])
            row[0 if k == BOARD else 1] += c
        return table

    def snapshot(self):
        top = sorted(range(1, FLOORS + 1), key=lambda f: -self.activity(f))[:3]
        return dict(boarded=self.total_boarded, alighted=self.total_alighted,
                    hot=[(f, round(self.activity(f), 2)) for f in top])
