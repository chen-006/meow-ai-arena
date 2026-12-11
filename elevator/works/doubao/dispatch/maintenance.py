# -*- coding: utf-8 -*-
"""报修协调状态机。

需求：报修的电梯不能再拉新乘客，车上的人送完为止。
落成分成三件事：
  1. 标记报修状态，释放该车名下所有厅外派单，让群控把召唤转给另外两部车；
  2. 车内目的层照常送达，开门只用 OUT 灯（谁也不上）；
  3. 修好后清除标记，车辆回到正常群控并重新参与待机分配。
"""
from typing import List

from .dispatcher import Dispatcher
from .registry import HallCallRegistry
from .types import CarRuntime, HallCall


class MaintenanceCoordinator:

    def __init__(self, registry: HallCallRegistry, dispatcher: Dispatcher) -> None:
        self.registry = registry
        self.dispatcher = dispatcher

    def turn_on(self, now: int, car: CarRuntime) -> List[HallCall]:
        car.maint = True
        car.maint_since = now
        car.recall_floor = None
        # 报修车立刻退出新单竞争，未完成的厅外派单退回登记台
        freed = self.dispatcher.handle_maintenance(car)
        return freed

    def turn_off(self, now: int, car: CarRuntime) -> None:
        car.maint = False
        # 记录恢复时刻，供派梯器做恢复防抖（宽限期内不接重单）
        car.maint_since = now
        # 修好后重新计时空闲，避免立刻被回库逻辑拉走
        car.idle_since = None
        car.recall_floor = None

    @staticmethod
    def blocks_boarding(car: CarRuntime) -> bool:
        return car.maint

    @staticmethod
    def draining(car: CarRuntime) -> bool:
        """报修中但车上还有乘客：处于"只下不上、送完为止"的排水阶段。"""
        return car.maint and bool(car.car_targets)
