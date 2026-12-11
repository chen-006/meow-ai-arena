# -*- coding: utf-8 -*-
"""
关门决策。

硬件会在"最后一个人进出完、再过 2 秒"之后问我们一次：关门（CLOSE）还是再等等（HOLD）。
HOLD 之后硬件每秒再问一次。

规则：
  * 默认关门。
  * 早高峰（UPPEAK）、在大堂、没在报修、没在老板直达、手上没有厅外呼叫时：
      - 车里还没人按楼层：一直开着等人；
      - 已经有人按了楼层：开门满 10 秒或者载重到一半（500kg）就走，否则再等等。
"""

from .constants import LOBBY, LOBBY_HOLD_SECONDS, HALF_LOAD_KG

CLOSE = ('CLOSE',)
HOLD = ('HOLD',)


def decide(ctl, car, view):
    if car.vip_phase is not None:
        return CLOSE
    if car.maintenance:
        return CLOSE
    if ctl.modes.is_uppeak() and view.floor == LOBBY:
        if ctl.book.assigned_to(car.index):
            return CLOSE
        if not car.car_calls:
            return HOLD
        if view.door_ticks < LOBBY_HOLD_SECONDS and view.load < HALF_LOAD_KG:
            return HOLD
    return CLOSE
