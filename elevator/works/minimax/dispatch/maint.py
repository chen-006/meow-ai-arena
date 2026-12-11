# -*- coding: utf-8 -*-
"""报修状态机。

报修信号（MAINT ON）随时可能到：车可能在跑、可能正开着门。
- 车在跑或停着：立刻进入"送完为止"（drain），之后只下不上。
- 车正开着门：先把这一轮门开完（硬件还要 2 秒才关得上），门一关就切 drain。

修好（MAINT OFF）后立刻恢复接单。
"""
from __future__ import annotations


class MaintenanceBoard(object):
    """三部车的报修状态。"""

    DOOR_STATES = ('OPEN', 'OPENING', 'CLOSING')

    def __init__(self, n_cars):
        self.drain = [False] * n_cars
        self.pending = [False] * n_cars
        self.since = [None] * n_cars

    def on_maintenance(self, t, car, on, view):
        """物业报修 / 修好。"""
        if not on:
            self.drain[car] = False
            self.pending[car] = False
            self.since[car] = None
            return
        self.since[car] = t
        if view.state in self.DOOR_STATES:
            # 门开着：等这扇门走完流程再切
            self.pending[car] = True
        else:
            self.drain[car] = True

    def apply_pending(self, car):
        """门走完了：把挂起的报修落到 drain 上。返回 True 表示这次刚生效。"""
        if not self.pending[car]:
            return False
        self.pending[car] = False
        self.drain[car] = True
        return True

    def available(self, car):
        """能不能派新任务（报修中、报修待生效都不行）。"""
        return not (self.drain[car] or self.pending[car])

    def in_drain(self, car):
        return self.drain[car]
