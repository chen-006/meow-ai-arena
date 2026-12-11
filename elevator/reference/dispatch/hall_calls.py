# -*- coding: utf-8 -*-
"""
厅外呼叫登记簿。

每个 (楼层, 方向) 最多一条登记。登记以后要么分给某部电梯（car = 0/1/2），
要么暂时没人接（car = None，等下一秒重新分配）。

顺序很重要：重新分配时按登记顺序来（先到先分），VIP 的排在最前面。
所以这里不用 set，用 dict（Python 3.7 起 dict 保持插入顺序）。
"""

from .constants import UP, DOWN


class HallCall(object):
    """一条厅外呼叫。"""

    __slots__ = ('floor', 'direction', 'registered_at', 'seq', 'vip', 'car')

    def __init__(self, floor, direction, registered_at, seq, vip=False):
        self.floor = floor
        self.direction = direction
        self.registered_at = registered_at
        self.seq = seq                  # 登记流水号，越小越早
        self.vip = vip
        self.car = None                 # 分给了哪部电梯，None = 还没分

    @property
    def key(self):
        return (self.floor, self.direction)

    def __repr__(self):
        return 'HallCall(%d%s%s -> %s)' % (
            self.floor, '↑' if self.direction == UP else '↓',
            ' VIP' if self.vip else '', self.car)


class HallCallBook(object):
    """登记簿本体。"""

    def __init__(self):
        self._calls = {}
        self._seq = 0

    # ---- 查询 ----
    def get(self, floor, direction):
        return self._calls.get((floor, direction))

    def has(self, floor, direction):
        return (floor, direction) in self._calls

    def all(self):
        return list(self._calls.values())

    def assigned_to(self, car):
        """分给某部电梯的全部呼叫（按登记顺序）。"""
        return [c for c in self._calls.values() if c.car == car]

    def unassigned(self):
        """还没分出去的呼叫：VIP 在前，其余按登记流水号。"""
        waiting = [c for c in self._calls.values() if c.car is None]
        waiting.sort(key=lambda c: (0 if c.vip else 1, c.seq))
        return waiting

    def floors_of(self, car):
        return set(c.floor for c in self._calls.values() if c.car == car)

    def is_mine(self, car, floor, direction):
        c = self._calls.get((floor, direction))
        return c is not None and c.car == car

    # ---- 修改 ----
    def register(self, floor, direction, now, vip=False):
        self._seq += 1
        call = HallCall(floor, direction, now, self._seq, vip)
        self._calls[(floor, direction)] = call
        return call

    def remove(self, floor, direction):
        return self._calls.pop((floor, direction), None)

    def release_car(self, car):
        """把分给某部电梯的呼叫全部收回（变成没人接），返回收回了几条。"""
        n = 0
        for c in self._calls.values():
            if c.car == car:
                c.car = None
                n += 1
        return n

    def __len__(self):
        return len(self._calls)


def opposite(direction):
    if direction == UP:
        return DOWN
    if direction == DOWN:
        return UP
    return direction
