# -*- coding: utf-8 -*-
"""载重模型：满载判断与上下人观察。

硬件只给载重和人数。派梯时最关心两件事：
  * 这部车还能不能再接人（满载了就别为厅外呼叫开门，停了也上不去）；
  * 这一层刚刚上去了几个人（用来修正排队估计、决定门要不要多开一会儿）。
"""
from __future__ import annotations

from .config import CAPACITY_KG, FULL_LOAD_KG


class LoadModel(object):
    """载重与满载判断。"""

    def is_full(self, view):
        return view.load >= FULL_LOAD_KG

    def room(self, view):
        """还剩多少载重空间。"""
        room = CAPACITY_KG - view.load
        return room if room > 0 else 0

    def may_board(self, view, call):
        """要不要为这条厅外呼叫开门。

        判定满载的车不再为普通厅外呼叫开门——停了也上不去，白白耽误车上的人；
        老板例外：老板的时间比一趟空停贵得多，车照常停，能不能挤上去看他自己。
        """
        if view.load < FULL_LOAD_KG:
            return True
        return call is not None and call.vip

    def track(self, t, views, cars):
        """每个 tick 观察一次：这一停期间车上最少到过几个人。"""
        for i, view in enumerate(views):
            st = cars[i]
            if st.last_stop_floor != view.floor:
                continue
            if view.state not in ('OPEN', 'OPENING', 'CLOSING'):
                continue
            if view.count < st.min_count:
                st.min_count = view.count
