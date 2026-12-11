# -*- coding: utf-8 -*-
"""客流估计。

模拟器不告诉我们谁在排队，只能从按钮和载重变化里猜。这里维护一个滑动窗口，统计
最近一段时间里各层上/下行召唤次数和大堂发车载重，用来：
  * 判断是不是早高峰（物业手动切 UPPEAK，或者大堂上行明显偏多时自动进入）；
  * 给待机分区挑"最热"的楼层。
"""
from collections import deque, Counter

from .config import (LOBBY, FLOORS, UP, TRAFFIC_WINDOW, UPPEAK_AUTO_ON, UPPEAK_AUTO_OFF,
                     UPPEAK_HOLD, BYPASS_KG)

NORMAL, UPPEAK = 'NORMAL', 'UPPEAK'


class TrafficEstimator(object):

    def __init__(self):
        self.manual_mode = NORMAL
        self._auto = False
        self._auto_since = None
        self._events = deque()        # (t, floor, direction, weight)
        self._lobby_departures = deque()   # (t, load)
        self._floor_counter = Counter()
        self.peak_entries = 0

    # ------------------------------------------------------------ 输入
    def set_mode(self, t, mode):
        self.manual_mode = UPPEAK if mode == UPPEAK else NORMAL
        if self.manual_mode == NORMAL:
            self._auto = False
            self._auto_since = None

    def hall_call(self, t, floor, direction):
        self._events.append((t, floor, direction))
        self._floor_counter[(floor, direction)] += 1
        self._expire(t)

    def lobby_departure(self, t, load):
        self._lobby_departures.append((t, load))
        self._expire(t)

    def tick(self, t):
        self._expire(t)
        n = self.lobby_up_rate()
        if not self._auto and n >= UPPEAK_AUTO_ON:
            self._auto, self._auto_since = True, t
            self.peak_entries += 1
        elif self._auto and n < UPPEAK_AUTO_OFF and t - self._auto_since >= UPPEAK_HOLD:
            self._auto, self._auto_since = False, None

    def _expire(self, t):
        lo = t - TRAFFIC_WINDOW
        while self._events and self._events[0][0] < lo:
            _, f, d = self._events.popleft()
            self._floor_counter[(f, d)] -= 1
            if self._floor_counter[(f, d)] <= 0:
                del self._floor_counter[(f, d)]
        while self._lobby_departures and self._lobby_departures[0][0] < lo:
            self._lobby_departures.popleft()

    # ------------------------------------------------------------ 输出
    @property
    def mode(self):
        if self.manual_mode == UPPEAK or self._auto:
            return UPPEAK
        return NORMAL

    @property
    def is_uppeak(self):
        return self.mode == UPPEAK

    def lobby_up_rate(self):
        n = self._floor_counter.get((LOBBY, UP), 0)
        n += sum(1 for _, ld in self._lobby_departures if ld >= BYPASS_KG // 2)
        return n

    def hot_floors(self, k=3, exclude=()):
        """最近召唤最多的楼层（不含大堂和排除的楼层），用于待机分区。"""
        per_floor = Counter()
        for (f, d), n in self._floor_counter.items():
            if f == LOBBY or f in exclude or f >= FLOORS:
                continue
            per_floor[f] += n
        return [f for f, _ in sorted(per_floor.items(), key=lambda x: (-x[1], x[0]))[:k]]

    def summary(self):
        return dict(mode=self.mode, manual=self.manual_mode, auto=self._auto,
                    lobby_up=self.lobby_up_rate(), window=len(self._events))
