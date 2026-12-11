# -*- coding: utf-8 -*-
"""门控策略：引擎在"人走完、门还开着"时每秒问一次 door_open。

绝大多数情况下直接 CLOSE 即可；早高峰大堂会出现"人一波一波涌进来"的情况，
此时在大堂开门多等一拍，能让后面两三步走到的人赶上同一趟，减少整体往返。
为了防止门被无限拖住，每次停靠最多 HOLD 固定次数。
"""
from . import config
from .traffic import TrafficEstimator
from .types import CarRuntime, Mode


class DoorPolicy:

    # 每次停靠最多额外 HOLD 的次数（引擎本身已保证最后一人后至少驻留 2 秒）
    MAX_HOLDS_PER_STOP = 1

    def __init__(self, traffic: TrafficEstimator) -> None:
        self.traffic = traffic

    def door_open(self, now: int, car: CarRuntime, view, mode: Mode) -> str:
        # 报修梯：不主动延留，乘客下完立刻关门去下一个目的层
        if car.maint:
            return 'CLOSE'

        if car.holds_used >= self.MAX_HOLDS_PER_STOP:
            return 'CLOSE'

        # 早高峰大堂、且短窗口内仍有大堂呼叫积压：多等一拍接后来的人。
        # 载重已经过半时不再延留，把运力让给楼上；只有偏空时才 HOLD 等下一波
        if (mode == Mode.UPPEAK
                and view.floor == config.LOBBY_FLOOR
                and self.traffic.lobby_congested(now)
                and view.load > config.FULL_LOAD_KG // 2):
            car.holds_used += 1
            return 'HOLD'

        return 'CLOSE'

    @staticmethod
    def on_door_cycle_start(car: CarRuntime) -> None:
        """每次新的开门周期开始时重置 HOLD 计数（由控制器在 STOP/OPEN 时调用）。"""
        car.holds_used = 0
