# -*- coding: utf-8 -*-
"""老板（VIP）状态跟踪。

老板上车时会刷自己的目的层，控制器由此知道"这部车里坐着老板、要去哪层"。
老板在车上时这部车按专梯跑：只停老板的目的层，中途一概不停。
下车不需要硬件通知，我们用"车离开了那一层"来判断（见 motion._leave_last_stop）。
"""
from __future__ import annotations


class VipTracker(object):
    """每部车上还坐着几位老板、分别要去哪层。"""

    def __init__(self, n_cars):
        self._aboard = [dict() for _ in range(n_cars)]

    def board(self, car, floor):
        """老板上车并按了目的层。"""
        table = self._aboard[car]
        table[floor] = table.get(floor, 0) + 1

    def alight(self, car, floor):
        """车离开了 floor 层：把去这一层的老板记为已下车。"""
        table = self._aboard[car]
        n = table.get(floor, 0)
        if n <= 1:
            table.pop(floor, None)
        else:
            table[floor] = n - 1

    def alight_all(self, car, floor):
        """车在 floor 开了门：去这一层的老板全部下车。"""
        self._aboard[car].pop(floor, None)

    def targets(self, car):
        """车上老板的目的层集合。"""
        return set(self._aboard[car])

    def going_to(self, car, floor):
        """车上有没有老板要去 floor。"""
        return self._aboard[car].get(floor, 0) > 0

    def is_express(self, car):
        """这部车是不是正在跑专梯。"""
        return bool(self._aboard[car])

    def riders(self, car):
        """车上老板的人数。"""
        return sum(self._aboard[car].values())

    def reset(self, car):
        self._aboard[car] = dict()
