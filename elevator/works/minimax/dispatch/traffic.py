# -*- coding: utf-8 -*-
"""客流模型：分时段客流估计。

硬件不告诉我们"现在有多少人在等"，只能看到按键。我们把按键按时间滑窗统计：
  * 大堂上行按键占比 —— 判断是不是早高峰（和物业的 MODE 开关互相印证）；
  * 每层的需求热度（指数衰减）—— 决定空梯往哪层回防；
  * 距离上一次按键多久 —— 判断是不是低峰。
"""
from __future__ import annotations

from .config import (DEMAND_DECAY, FLOORS, LOBBY, UP, UPPEAK_LOBBY_SHARE, WINDOW_TICKS,
                     Mode)
from .util import Rolling


class TrafficModel(object):
    """按键流量的滑窗统计。"""

    def __init__(self):
        self.mode = Mode.NORMAL
        self.window = Rolling(WINDOW_TICKS)     # (楼层, 方向)
        self.demand = [0.0] * (FLOORS + 1)      # 每层需求热度
        self.last_press = -100000
        self.lobby_ups = 0
        self.total_presses = 0
        self.mode_since = 0

    # ------------------------------------------------------------ 采样
    def note_press(self, t, floor, direction):
        self.window.add(t, (floor, direction))
        self.demand[floor] += 1.0
        self.last_press = t
        self.total_presses += 1
        if floor == LOBBY and direction == UP:
            self.lobby_ups += 1

    def tick(self, t):
        self.window.prune(t)
        for f in range(1, FLOORS + 1):
            self.demand[f] *= DEMAND_DECAY

    def set_mode(self, t, mode):
        if mode == self.mode:
            return
        self.mode = mode
        self.mode_since = t

    # ------------------------------------------------------------ 指标
    def quiet_ticks(self, t):
        """距离上一次有人按厅外按钮过了多久。"""
        return t - self.last_press

    def lobby_share(self):
        """滑窗里大堂上行按键占的比例。"""
        items = self.window.items()
        if not items:
            return 0.0
        n = sum(1 for _, (f, d) in items if f == LOBBY and d == UP)
        return n / float(len(items))

    def up_share(self):
        """滑窗里上行按键占的比例。"""
        items = self.window.items()
        if not items:
            return 0.0
        n = sum(1 for _, (f, d) in items if d == UP)
        return n / float(len(items))

    def press_rate(self):
        """滑窗里每分钟多少次按键。"""
        return len(self.window) * 60.0 / WINDOW_TICKS

    def is_rush(self):
        """看起来像不像早高峰（MODE 开关 + 流量印证）。"""
        if self.mode == Mode.UPPEAK:
            return True
        return len(self.window) >= 8 and self.lobby_share() >= UPPEAK_LOBBY_SHARE

    def hottest(self, lo, hi, skip=()):
        """[lo, hi] 区间里需求热度最高的楼层。"""
        best, best_v = None, 0.0
        for f in range(lo, hi + 1):
            if f in skip:
                continue
            v = self.demand[f]
            if v > best_v:
                best, best_v = f, v
        return best

    def snapshot(self):
        return dict(mode=self.mode, rate=round(self.press_rate(), 2),
                    lobby=round(self.lobby_share(), 2), quiet=self.quiet_ticks(0))
