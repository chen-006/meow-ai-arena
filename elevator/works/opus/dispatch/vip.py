# -*- coding: utf-8 -*-
"""老板（刷卡乘客）服务台。

  * 门禁：20 楼是老板层，没刷卡的 20 楼按钮（厅外、车内）一律不认；
  * 接驾：老板按了厅外召唤，派一部梯专程去接，途中不再接别的厅外召唤；
  * 直达：老板上车后，这部梯直奔老板的目的层，途中不停，到了再处理车里其他人。

状态机（每部梯一份）：
    IDLE --老板厅外召唤派到本梯--> PICKUP --老板上车按楼层--> EXPRESS --到达--> IDLE
"""
from .config import BOSS_FLOOR, UP, DOWN

IDLE, PICKUP, EXPRESS = 'IDLE', 'PICKUP', 'EXPRESS'


class VipDesk(object):

    def __init__(self, telemetry=None):
        self.tm = telemetry
        self.rides = 0
        self.denied = 0
        self.history = []          # (t, car, origin, dest)

    # ------------------------------------------------------------ 门禁
    def hall_allowed(self, floor, direction, vip):
        if floor == BOSS_FLOOR and not vip:
            self.denied += 1
            if self.tm:
                self.tm.bump('gate_denied_hall')
            return False
        return True

    def car_allowed(self, floor, vip):
        if floor == BOSS_FLOOR and not vip:
            self.denied += 1
            if self.tm:
                self.tm.bump('gate_denied_car')
            return False
        return True

    # ------------------------------------------------------------ 状态
    @staticmethod
    def state(plan):
        if plan.express is not None:
            return EXPRESS
        if plan.vip_pickup is not None:
            return PICKUP
        return IDLE

    def boarded(self, t, plan, floor_now, dest):
        """老板上车、按下目的层。"""
        if plan.start_express(dest, t, floor_now):
            self.rides += 1
            self.history.append((t, plan.index, floor_now, dest))
            if self.tm:
                self.tm.bump('vip_express')

    def express_stop_wanted(self, plan, floor):
        """直达途中，本层要不要停。

        老板之后上车的人登记的楼层一律等老板到了再说；老板上车之前就已经在车里、
        早就登记好的楼层是顺路的，照常放人下车，不能因为老板进来就把人拉过站。
        """
        ex = plan.express
        if floor == ex.dest:
            return True
        ts = plan.calls.get(floor)
        return ts is not None and ts < ex.since

    def arrived(self, t, plan, floor):
        ex = plan.express
        if ex is not None and floor == ex.dest:
            plan.end_express()
            return True
        return False

    @staticmethod
    def express_direction(plan, floor):
        ex = plan.express
        if ex.dest > floor:
            return UP
        if ex.dest < floor:
            return DOWN
        return None
