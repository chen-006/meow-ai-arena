# -*- coding: utf-8 -*-
"""看门狗：发现"有活却原地不动"的梯，把它的行车计划理顺一次。

正常情况下不会触发——它是给线上兜底用的：传感器抖动、派梯和行车计划短暂不一致时，
一部梯可能停在某层既不开门也不走。看门狗只做温和的复位：
清掉服务方向、待机目标和出车锁定，把它手上的厅外召唤交还给派梯重新分配；
车内登记和老板直达不动（车里的人要送到）。
"""
from .config import N_CARS

STUCK_AFTER = 45          # 有活、停着门关、这么久没动过，就认为卡住了
COOLDOWN = 120            # 同一部梯两次复位之间至少间隔


class Watchdog(object):

    def __init__(self, plans, book, motion, telemetry):
        self.plans = plans
        self.book = book
        self.motion = motion
        self.tm = telemetry
        self._last_pos = [None] * N_CARS        # (楼层, 状态)
        self._since = [0] * N_CARS
        self._last_reset = [-COOLDOWN] * N_CARS
        self.resets = 0

    def tick(self, t, views):
        for v in views:
            i = v.index
            pos = (v.floor, v.state)
            if pos != self._last_pos[i] or v.state != 'IDLE':
                self._last_pos[i] = pos
                self._since[i] = t
                continue
            if not self._has_work(i):
                self._since[i] = t
                continue
            if t - self._since[i] >= STUCK_AFTER and t - self._last_reset[i] >= COOLDOWN:
                self._reset(t, i)

    def _has_work(self, i):
        p = self.plans[i]
        return bool(p.calls or p.express or self.motion.hall_targets(i))

    def _reset(self, t, i):
        p = self.plans[i]
        p.direction = 'NONE'
        p.park_target = None
        p.latch = None
        n = self.book.release_car(i) if p.vip_pickup is None else 0
        self._last_reset[i] = t
        self._since[i] = t
        self.resets += 1
        if self.tm:
            self.tm.bump('watchdog_reset', car=i)
            self.tm.record(t, i, 'watchdog', n)
