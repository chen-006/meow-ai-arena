# -*- coding: utf-8 -*-
"""内部状态一致性自检。

这套调度器的状态分散在好几个模块里：呼叫簿、各车的任务表、老板跟踪、报修状态机。
它们靠事件回调和每秒一次的 tick 保持同步，状态机一旦漏了分支，就会出现
"车名下的呼叫其实已经销账了""报修车还挂着厅外任务""老板的目的层没进车内呼叫表"
这类互相矛盾的状态，而外部表现往往只是"某部车今天特别慢"，很难从日志里一眼看出来。

这里每秒扫一遍，只计数、不改任何行为。正常运行所有计数应该一直是 0；
哪个计数涨了，就去对应的模块找漏掉的分支。
"""
from __future__ import annotations

from .config import FLOORS

DRAIN_HAS_TASKS = 'drain_has_tasks'          # 报修中的车还挂着厅外任务
ASSIGNED_UNAVAILABLE = 'assigned_unavailable'  # 呼叫派给了接不了它的车
GATE_LEAK = 'gate_leak'                      # 老板层的普通按键被派了车
QUEUE_UNDERFLOW = 'queue_underflow'          # 排队人数估计被扣成了 0 以下
VIP_WITHOUT_CALL = 'vip_without_call'        # 老板的目的层没进车内呼叫表
FLOOR_DESYNC = 'floor_desync'                # 调度侧记的楼层和硬件快照对不上
BAD_CAR_CALL = 'bad_car_call'                # 车内呼叫表里出现了非法楼层
DUP_ASSIGN = 'dup_assign'                    # 主责车和备车是同一部
STALE_TASK = 'stale_task'                    # 任务表里的呼叫在呼叫簿里已经没了

CHECKS = (DRAIN_HAS_TASKS, ASSIGNED_UNAVAILABLE, GATE_LEAK, QUEUE_UNDERFLOW,
          VIP_WITHOUT_CALL, FLOOR_DESYNC, BAD_CAR_CALL, DUP_ASSIGN, STALE_TASK)


class SelfCheck(object):
    """状态一致性扫描。"""

    def __init__(self, cars, board, vip, maint):
        self.cars = cars
        self.board = board
        self.vip = vip
        self.maint = maint
        self.counts = dict((name, 0) for name in CHECKS)
        self.scans = 0
        self.last_t = None

    # ------------------------------------------------------------ 扫描
    def scan(self, t, views):
        self.scans += 1
        self.last_t = t
        for i, st in enumerate(self.cars):
            self._scan_car(t, i, st, views[i])
        self._scan_board(t)

    def _scan_car(self, t, i, st, view):
        if self.maint.in_drain(i) and st.hall_tasks:
            self.counts[DRAIN_HAS_TASKS] += 1
        for floor in st.car_calls:
            if not 1 <= floor <= FLOORS:
                self.counts[BAD_CAR_CALL] += 1
        for target in self.vip.targets(i):
            if target not in st.car_calls:
                self.counts[VIP_WITHOUT_CALL] += 1
        if view.floor != st.last_floor:
            self.counts[FLOOR_DESYNC] += 1
        for key in st.hall_tasks:
            if self.board.get(key[0], key[1]) is None:
                self.counts[STALE_TASK] += 1

    def _scan_board(self, t):
        for call in self.board.active():
            if call.est_queue < 0:
                self.counts[QUEUE_UNDERFLOW] += 1
            if call.assigned is not None and call.backup == call.assigned:
                self.counts[DUP_ASSIGN] += 1
            for car in (call.assigned, call.backup):
                if car is None:
                    continue
                if not self.maint.available(car) or self.vip.is_express(car):
                    self.counts[ASSIGNED_UNAVAILABLE] += 1
            if call.assigned is not None and not call.servable():
                self.counts[GATE_LEAK] += 1

    # ------------------------------------------------------------ 汇总
    def anomalies(self):
        """异常总数。"""
        return sum(self.counts.values())

    def dirty(self):
        """哪些检查项涨过。"""
        return dict((k, v) for k, v in self.counts.items() if v)

    def report(self):
        return dict(scans=self.scans, anomalies=self.anomalies(), dirty=self.dirty())
