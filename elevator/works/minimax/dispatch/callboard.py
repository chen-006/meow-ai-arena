# -*- coding: utf-8 -*-
"""厅外呼叫簿。

硬件每按一次厅外按钮就会回调一次 on_hall_call：同一个按钮可能被不同的乘客
反复按（不耐烦的人每 60 秒还会再按一次），也可能根本没人坐（误按）。
这里负责：
  * 去抖：极短时间内同一层同一方向的重复按键不重复建档；
  * 排队估计：按键次数近似等于还在等的人数（重按不算新客）；
  * 销账：某层某方向被车接走之后把这条呼叫划掉；
  * 门禁：老板层的普通按键（没刷卡的误按）不派车。
"""
from __future__ import annotations

from .config import (BOSS_FLOOR, DEBOUNCE_TICKS, DIRECTIONS, NONE, OUT, QUEUE_CAP,
                     REPRESS_GUESS, UP)
from .model import HallCall


class HallCallBoard(object):
    """全楼厅外呼叫的登记簿。"""

    def __init__(self):
        self._calls = {}          # (楼层, 方向) -> HallCall
        self._last_press = {}     # (楼层, 方向) -> 最近一次被接受的按键时刻
        self.retired = 0          # 累计销账条数

    # ------------------------------------------------------------ 按键
    def press(self, t, floor, direction, vip):
        """有人按了厅外按钮。返回这条呼叫（去抖丢弃时返回 None）。"""
        key = (floor, direction)
        last = self._last_press.get(key)
        if last is not None and t - last < DEBOUNCE_TICKS:
            return None
        self._last_press[key] = t
        call = self._calls.get(key)
        if call is None:
            call = HallCall(floor=floor, direction=direction, first_t=t, last_t=t, vip=vip)
            self._calls[key] = call
            return call
        gap = t - call.last_t
        call.presses += 1
        call.last_t = t
        if gap < REPRESS_GUESS:
            # 短时间内又有人按：多半是新来的人排队（隔了快一分钟的才像重按）
            call.est_queue = min(QUEUE_CAP, call.est_queue + 1)
        if vip and not call.vip:
            call.vip = True
        return call

    # ------------------------------------------------------------ 查询
    def get(self, floor, direction):
        return self._calls.get((floor, direction))

    def active(self):
        return list(self._calls.values())

    def count(self):
        return len(self._calls)

    def pickup(self, floor, direction):
        """这一层这个方向现在有没有呼叫（不管是谁的、能不能派车）。"""
        return self._calls.get((floor, direction))

    def vip_waiting(self, floor):
        """这一层有没有老板在等。"""
        for d in DIRECTIONS:
            call = self._calls.get((floor, d))
            if call is not None and call.vip:
                return True
        return False

    def queue_at(self, floor, indicator):
        """这一层在给定方向灯下还排着多少人（估计值）。"""
        if indicator == OUT:
            return 0
        n = 0
        for d in DIRECTIONS:
            if indicator in (d, NONE):
                call = self._calls.get((floor, d))
                if call is not None:
                    n += call.est_queue
        return n

    def calls_at(self, floor):
        """这一层所有呼叫。"""
        return [self._calls[(floor, d)] for d in DIRECTIONS if (floor, d) in self._calls]

    # ------------------------------------------------------------ 销账
    def retire(self, call, t):
        """这条呼叫被接走了。"""
        if call is None:
            return
        if self._calls.get(call.key) is call:
            del self._calls[call.key]
        call.served_t = t
        call.assigned = None
        call.backup = None
        self.retired += 1

    def on_boarded(self, floor, indicator, n):
        """观察到有 n 个人在这一层上了车：把排队估计往下修。"""
        if n <= 0 or indicator == OUT:
            return
        left = n
        for d in DIRECTIONS:
            if indicator not in (d, NONE):
                continue
            call = self._calls.get((floor, d))
            if call is None:
                continue
            take = min(left, call.est_queue)
            call.est_queue -= take
            left -= take
            if left <= 0:
                break

    def drop_assigned(self, car):
        """某部车不再接单（报修、专梯）：把它名下的呼叫放回待派池。"""
        for call in self._calls.values():
            if call.assigned == car:
                call.assigned = None
            if call.backup == car:
                call.backup = None

    def oldest_age(self, now):
        best = 0
        for call in self._calls.values():
            age = call.age(now)
            if age > best:
                best = age
        return best

    def boss_floor_noise(self):
        """老板层上那些没刷卡的按键（只是给屏显和日志用的）。"""
        return [c for c in self._calls.values() if c.floor == BOSS_FLOOR and not c.vip]

    def clear(self):
        self._calls.clear()
        self._last_press.clear()
