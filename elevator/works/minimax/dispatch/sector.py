# -*- coding: utf-8 -*-
"""分区与空梯回防。

三部车各守一个分区（低 / 中 / 高）。没有呼叫可派时，空梯不能原地发呆：
  * 早高峰：一律回大堂排队等客；
  * 低峰（好一阵没人按键）：回到自己分区里需求热度最高的那一层待命；
  * 其余时候：原地待命。
老板层不作为回防点——那儿只有刷卡的人会按，普通乘客按了也不派车。
"""
from __future__ import annotations

from .config import (BOSS_FLOOR, HISTORY_WEIGHT, LOBBY, PARK_IDLE_TICKS, QUIET_TICKS, ZONES,
                     Mode)
from .util import zone_index


class SectorPlanner(object):
    """分区停靠策略。"""

    def __init__(self, traffic, history):
        self.traffic = traffic
        self.history = history

    def zone_of_car(self, car):
        """车和分区按编号固定绑定：A 低区、B 中区、C 高区。"""
        return car % len(ZONES)

    def home_floor(self, car):
        """这部车的回防楼层：自己分区里最热的一层，没有就取分区中点。

        热度 = 按键热度 + 上下人历史（权重低一些）：按键说明"现在有人等"，
        上下人说明"这层本来就是个热门目的地"，两者一起看更稳。
        """
        lo, hi = ZONES[self.zone_of_car(car)]
        best, best_v = None, 0.0
        for f in range(lo, hi + 1):
            if f in (LOBBY, BOSS_FLOOR):
                continue
            v = self.traffic.demand[f] + HISTORY_WEIGHT * self.history.activity(f)
            if v > best_v:
                best, best_v = f, v
        if best is not None:
            return best
        return (lo + hi) // 2

    def parking_target(self, t, car, view, st, board):
        """这部空梯现在该往哪层挪；None 表示原地待命。"""
        if self.traffic.mode == Mode.UPPEAK:
            return LOBBY if view.floor != LOBBY else None
        if board.count() > 0:
            # 还有呼叫没派完，先别回防
            return None
        if st.idle_since is None or t - st.idle_since < PARK_IDLE_TICKS:
            return None
        if self.traffic.quiet_ticks(t) < QUIET_TICKS:
            # 还不断有人按键：原地待命比回防更划算
            return None
        home = self.home_floor(car)
        if home == view.floor:
            return None
        return home

    def sector_of(self, floor):
        return zone_index(floor)
