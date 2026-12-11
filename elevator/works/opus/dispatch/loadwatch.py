# -*- coding: utf-8 -*-
"""称重监视。

轿厢称重传感器在开门上下人的时候读数会来回跳，直接拿原始读数做"满载旁路"
会出现刚判满又判不满、厅外召唤被反复接/放的情况。这里对每部梯维护一个
短的读数窗口，读数连续稳定以后才更新"可信载重"，满载判断只看可信载重。
"""
from collections import deque

from .config import N_CARS, RATED_LOAD, BYPASS_KG, LOAD_STABLE_SAMPLES


class _CarLoad(object):
    __slots__ = ('samples', 'stable', 'stable_count', 'peak', 'raw', 'count', 'trips_full')

    def __init__(self):
        self.samples = deque(maxlen=LOAD_STABLE_SAMPLES)
        self.stable = 0
        self.stable_count = 0
        self.peak = 0
        self.raw = 0
        self.count = 0
        self.trips_full = 0


class LoadMonitor(object):

    def __init__(self):
        self._cars = [_CarLoad() for _ in range(N_CARS)]

    def sample(self, views):
        """每秒调用一次（on_tick）。"""
        for v in views:
            s = self._cars[v.index]
            s.raw, s.count = v.load, v.count
            s.samples.append(v.load)
            if len(s.samples) == s.samples.maxlen and min(s.samples) == max(s.samples):
                if s.stable < BYPASS_KG <= v.load:
                    s.trips_full += 1
                s.stable = v.load
                s.stable_count = v.count
            if v.load > s.peak:
                s.peak = v.load

    # ------------------------------------------------------------ 查询
    def load(self, car):
        return self._cars[car].stable

    def raw(self, car):
        return self._cars[car].raw

    def is_full(self, car):
        """满载旁路：不再为厅外召唤停车。"""
        return self._cars[car].stable >= BYPASS_KG

    def ratio(self, car):
        return self._cars[car].stable / float(RATED_LOAD)

    def stats(self, car):
        s = self._cars[car]
        return dict(stable=s.stable, raw=s.raw, peak=s.peak, trips_full=s.trips_full)
