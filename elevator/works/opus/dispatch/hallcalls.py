# -*- coding: utf-8 -*-
"""厅外召唤登记簿。

每个 (楼层, 方向) 最多一条登记。登记记录第一次按下的时间（用于计算"晾了多久"）、
最近一次按下的时间、是否刷卡（老板）、当前派给了哪部梯。

厅外按钮在真实大楼里是很"吵"的：门正开着的时候有人狂按、关门那一下有人扒门按，
所以登记前先过一道冗余过滤（见 HallCallBook.is_redundant）。
"""
from collections import deque

from .config import (FLOORS, LOBBY, UP, DOWN, NONE, OUT, RATED_LOAD,
                     MIN_PASSENGER_KG)


class HallCall(object):
    __slots__ = ('floor', 'direction', 't_first', 't_last', 'vip', 'car', 't_assigned', 'presses')

    def __init__(self, floor, direction, t, vip):
        self.floor = floor
        self.direction = direction
        self.t_first = t
        self.t_last = t
        self.vip = vip
        self.car = None
        self.t_assigned = None
        self.presses = 1

    @property
    def key(self):
        return (self.floor, self.direction)

    def age(self, t):
        return t - self.t_first

    def __repr__(self):
        return 'HallCall(%d%s%s car=%s)' % (self.floor, self.direction[0], '*' if self.vip else '', self.car)


# 轿厢停在本层、门没关严的时候，方向灯还亮着；IDLE 时灯已熄，MOVING 时人在井道里
_PARKED_STATES = ('IDLE', 'MOVING')


class HallCallBook(object):

    def __init__(self, telemetry=None):
        self._calls = {}
        self.tm = telemetry
        self.served = deque(maxlen=200)     # 最近服务掉的召唤：(时间, 楼层, 方向, 等了多久)

    # ------------------------------------------------------------ 查询
    def __contains__(self, key):
        return key in self._calls

    def __len__(self):
        return len(self._calls)

    def get(self, key):
        return self._calls.get(key)

    def all(self):
        return sorted(self._calls.values(), key=lambda c: (c.t_first, c.floor, c.direction))

    def at_floor(self, floor):
        return [c for c in (self._calls.get((floor, UP)), self._calls.get((floor, DOWN))) if c is not None]

    def assigned_to(self, car):
        return [c for c in self.all() if c.car == car]

    def unassigned(self):
        return [c for c in self.all() if c.car is None]

    def oldest_age(self, t):
        return max([c.age(t) for c in self._calls.values()] or [0])

    # ------------------------------------------------------------ 过滤
    @staticmethod
    def is_redundant(floor, direction, views):
        """本层已经有一部梯开着门、方向灯允许、而且还装得下人：这一下按钮是多余的。"""
        for v in views:
            if v.floor != floor or v.state in _PARKED_STATES:
                continue
            if v.indicator not in (direction, NONE):
                continue
            if v.load + MIN_PASSENGER_KG <= RATED_LOAD:
                return True
        return False

    @staticmethod
    def is_valid(floor, direction):
        if not 1 <= floor <= FLOORS:
            return False
        if floor == FLOORS and direction == UP:
            return False
        if floor == LOBBY and direction == DOWN:
            return False
        return True

    # ------------------------------------------------------------ 登记
    def press(self, t, floor, direction, vip, views):
        """返回新登记/更新后的 HallCall；被过滤掉返回 None。"""
        if not self.is_valid(floor, direction):
            return None
        key = (floor, direction)
        c = self._calls.get(key)
        if c is not None:
            c.t_last = t
            c.presses += 1
            if vip:
                c.vip = True
            return c
        if self.is_redundant(floor, direction, views):
            if self.tm:
                self.tm.bump('hall_redundant')
            return None
        c = HallCall(floor, direction, t, vip)
        self._calls[key] = c
        if self.tm:
            self.tm.bump('hall_registered')
        return c

    def clear(self, floor, indicator):
        """轿厢在 floor 开门、方向灯 indicator：熄掉对应召唤，返回被熄掉的登记。"""
        if indicator == OUT:
            return []
        dirs = (UP, DOWN) if indicator == NONE else (indicator,)
        out = []
        for d in dirs:
            c = self._calls.pop((floor, d), None)
            if c is not None:
                out.append(c)
        return out

    def note_served(self, t, calls):
        for c in calls:
            self.served.append((t, c.floor, c.direction, c.age(t)))

    def recent_wait(self, t, window=300, floor=None):
        """最近 window 秒内被服务掉的召唤平均等了多久（遥测/屏显用）。"""
        ws = [w for (ts, f, _, w) in self.served if t - ts <= window and (floor is None or f == floor)]
        return sum(ws) / float(len(ws)) if ws else 0.0

    # ------------------------------------------------------------ 派梯
    def assign(self, call, car, t):
        if call.car != car:
            call.car = car
            call.t_assigned = t

    def release_car(self, car):
        n = 0
        for c in self._calls.values():
            if c.car == car:
                c.car = None
                c.t_assigned = None
                n += 1
        return n

    def drop(self, key):
        return self._calls.pop(key, None)
