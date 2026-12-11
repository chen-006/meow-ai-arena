# -*- coding: utf-8 -*-
"""分区待机。

空闲的梯不要全挤在一处：平时大堂留一部、中低区和中高区各放一部；早高峰全部回大堂。
如果最近某层召唤特别多，中区的待机层向它靠拢。待机只是"去那儿等着"，不开门。
"""
from .config import (LOBBY, FLOORS, BOSS_FLOOR, PARK_ZONES_NORMAL, PARK_ZONES_UPPEAK, PARK_DELAY)


class ParkingPolicy(object):

    def __init__(self, traffic):
        self.traffic = traffic

    def zones(self):
        if self.traffic.is_uppeak:
            return list(PARK_ZONES_UPPEAK)
        zones = list(PARK_ZONES_NORMAL)
        hot = self.traffic.hot_floors(k=2, exclude=(LOBBY, BOSS_FLOOR))
        for k, f in enumerate(sorted(hot)):
            slot = k + 1
            if slot < len(zones) and abs(f - zones[slot]) <= 4:
                zones[slot] = f
        return zones

    def target(self, t, car, plans, views):
        """car 这部空梯该去哪儿待机；None = 原地等。"""
        plan = plans[car]
        if not plan.in_service:
            return None
        if t - plan.idle_since < PARK_DELAY and not self.traffic.is_uppeak:
            return None
        zones = self.zones()
        # 已经被其他空梯占住（或正前往）的待机层
        taken = []
        for p, v in zip(plans, views):
            if p.index == car or not p.in_service:
                continue
            if p.busy:
                continue
            taken.append(p.park_target if p.park_target is not None else v.floor)
        free = list(zones)
        for f in taken:
            if f in free:
                free.remove(f)
        if not free:
            return None
        here = views[car].floor
        if here in free:
            return None
        best = min(free, key=lambda f: (abs(f - here), f))
        if not LOBBY <= best < FLOORS:
            return None
        return best
