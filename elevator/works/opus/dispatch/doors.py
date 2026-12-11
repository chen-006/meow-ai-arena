# -*- coding: utf-8 -*-
"""门机策略：人走完了关不关门。

默认马上关（模拟器已经保证最后一个人进出后至少再开 2 秒）。
早高峰在大堂、往上走、还没装多少人的时候多开几秒凑一凑，减少空跑。
"""
from .config import LOBBY, UP, NONE, LOBBY_HOLD_UPPEAK, BYPASS_KG

CLOSE, HOLD = 'CLOSE', 'HOLD'


class DoorPolicy(object):

    def __init__(self, traffic, book):
        self.traffic = traffic
        self.book = book

    def decide(self, t, view, plan):
        if not plan.in_service or plan.express is not None:
            return CLOSE
        if self._lobby_gather(view, plan):
            return HOLD
        return CLOSE

    def _lobby_gather(self, view, plan):
        if not self.traffic.is_uppeak:
            return False
        if view.floor != LOBBY or view.indicator not in (UP, NONE):
            return False
        if view.load >= BYPASS_KG:
            return False
        if view.count == 0:
            return False
        return view.door_ticks < LOBBY_HOLD_UPPEAK
