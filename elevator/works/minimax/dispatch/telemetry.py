# -*- coding: utf-8 -*-
"""运行遥测与门口屏显。

屏显（display）是给乘客看的：楼层、方向、载重百分比，外加一个状态标签
（专梯 / 报修 / 满载 / 载客 / 空闲）。遥测部分把停靠、销账、载重峰值记下来，
既给屏显提供素材，也方便现场排查"某部车今天为什么这么慢"。
"""
from __future__ import annotations

from .config import (ARROWS, CAPACITY_KG, DISPLAY_WIDTH, FULL_LOAD_KG, N_CARS, NONE, UP,
                     DOWN)
from .util import Rolling


class Telemetry(object):
    """运行统计 + 屏显。"""

    def __init__(self, cars, traffic, board, vip, maint, selfcheck=None, history=None):
        self.cars = cars
        self.traffic = traffic
        self.board = board
        self.vip = vip
        self.maint = maint
        self.selfcheck = selfcheck
        self.history = history
        self.waits = Rolling(600)          # 最近销账的呼叫等了多久
        self.peak_load = [0] * N_CARS
        self.stops_by_car = [0] * N_CARS
        self.served = 0
        self.last_stop = [None] * N_CARS   # (t, 楼层, 方向灯)

    # ------------------------------------------------------------ 事件
    def on_stop(self, t, st, view, ind):
        self.stops_by_car[st.index] += 1
        self.last_stop[st.index] = (t, view.floor, ind)

    def on_retire(self, t, call):
        self.waits.add(t, t - call.first_t)
        self.served += 1

    def tick(self, t, views):
        self.waits.prune(t)
        for i, view in enumerate(views):
            if view.load > self.peak_load[i]:
                self.peak_load[i] = view.load

    # ------------------------------------------------------------ 屏显
    def status(self, car, view):
        if self.maint.in_drain(car):
            return '报修'
        if self.vip.is_express(car):
            return '专梯'
        if view.load >= FULL_LOAD_KG:
            return '满载'
        if view.count > 0:
            return '载客'
        if self.board.count() > 0:
            return '待命'
        return '空闲'

    def display(self, t, car, view):
        st = self.cars[car]
        d = st.dir if st.dir in (UP, DOWN) else NONE
        arrow = ARROWS.get(d, '·')
        pct = int(round(view.load * 100.0 / CAPACITY_KG))
        text = '%s%s%02d %s %d%%' % (st.name, arrow, view.floor, self.status(car, view), pct)
        return text[:DISPLAY_WIDTH]

    # ------------------------------------------------------------ 汇总
    def avg_wait(self):
        values = self.waits.values()
        if not values:
            return 0.0
        return sum(values) / float(len(values))

    def report(self):
        out = dict(served=self.served, avg_wait=round(self.avg_wait(), 1),
                   stops=list(self.stops_by_car), peak_load=list(self.peak_load),
                   pending=self.board.count())
        if self.selfcheck is not None:
            out['anomalies'] = self.selfcheck.anomalies()
        if self.history is not None:
            out['floors'] = self.history.snapshot()
        return out
