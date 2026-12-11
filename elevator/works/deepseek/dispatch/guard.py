# -*- coding: utf-8 -*-
"""命令守卫。

控制器算出的动作最终要交给硬件执行，硬件对非法命令的惩罚是"原地停梯
并记一次硬件报错"。运动规划层理论上只会给出合法命令，但为了不让一次
边界条件疏漏直接变成停梯事故，所有回调出口再过一道校验：

- 报站楼层必须等于轿厢当前楼层；
- 方向灯只能是 UP/DOWN/NONE/OUT；
- 不允许在顶层继续上行、在底层继续下行；
- 门控只接受 CLOSE/HOLD。

守卫只修正非法命令，合法命令原样透传，因此不改变正常调度行为。
"""
from . import config
from .models import UP, DOWN, NONE, OUT


VALID_INDICATORS = (UP, DOWN, NONE, OUT)


class CommandGuard:
    """回调出口的最后一道硬约束。"""

    def __init__(self):
        self.corrections = 0
        self.last_reason = ''

    # ------------------------------------------------------------------
    # 行驶到站
    # ------------------------------------------------------------------
    def at_floor(self, cmd, view):
        if isinstance(cmd, tuple):
            if len(cmd) >= 3 and cmd[0] == 'STOP':
                floor, indicator = cmd[1], cmd[2]
                if not isinstance(floor, int) or not config.LOBBY <= floor <= config.FLOORS:
                    self._fix('bad_stop_floor')
                    floor = view.floor
                if floor != view.floor:
                    # 报站必须跟实际楼层一致，否则乘客会提前/错层下梯。
                    self._fix('announce_mismatch')
                    floor = view.floor
                if indicator not in VALID_INDICATORS:
                    self._fix('bad_indicator')
                    indicator = NONE
                return ('STOP', floor, indicator)
            self._fix('bad_at_floor_command')
            return 'HALT'
        if cmd == 'CONTINUE':
            nxt = view.floor + view.moving
            if view.moving not in (-1, 1) or not config.LOBBY <= nxt <= config.FLOORS:
                self._fix('continue_out_of_range')
                return 'HALT'
            return 'CONTINUE'
        if cmd == 'HALT':
            return 'HALT'
        self._fix('unknown_at_floor_command')
        return 'HALT'

    # ------------------------------------------------------------------
    # 待命发车
    # ------------------------------------------------------------------
    def when_idle(self, cmd, view):
        if isinstance(cmd, tuple):
            if len(cmd) >= 3 and cmd[0] == 'OPEN':
                floor, indicator = cmd[1], cmd[2]
                if not isinstance(floor, int) or not config.LOBBY <= floor <= config.FLOORS:
                    self._fix('bad_open_floor')
                    floor = view.floor
                if floor != view.floor:
                    self._fix('open_floor_mismatch')
                    floor = view.floor
                if indicator not in VALID_INDICATORS:
                    self._fix('bad_open_indicator')
                    indicator = NONE
                return ('OPEN', floor, indicator)
            self._fix('bad_idle_command')
            return 'WAIT'
        if cmd in ('UP', 'DOWN'):
            nxt = view.floor + (1 if cmd == 'UP' else -1)
            if not config.LOBBY <= nxt <= config.FLOORS:
                self._fix('depart_out_of_range')
                return 'WAIT'
            return cmd
        if cmd != 'WAIT':
            self._fix('unknown_idle_command')
        return 'WAIT'

    # ------------------------------------------------------------------
    # 门控
    # ------------------------------------------------------------------
    def door(self, cmd):
        if cmd == 'HOLD':
            return 'HOLD'
        if cmd != 'CLOSE':
            self._fix('bad_door_command')
        return 'CLOSE'

    # ------------------------------------------------------------------
    def _fix(self, reason):
        self.corrections += 1
        self.last_reason = reason

    def report(self):
        return {'corrections': self.corrections, 'last': self.last_reason}
