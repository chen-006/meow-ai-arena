# -*- coding: utf-8 -*-
"""
电梯群控调度器：模拟器（硬件）通过下面这些回调和我们打交道。

    on_start(views)                         开机
    on_hall_call(t, floor, dir, vip, views) 厅外按钮被按（vip = 刷了卡）
    on_car_call(t, car, floor, vip, views)  车里按了楼层（vip = 刷了卡）
    on_maintenance(t, car, on, views)       报修 / 修好
    on_mode(t, mode, views)                 物业切换运行模式
    on_tick(t, views)                       每秒开头（处理完这一秒的按钮事件之后）调一次
    at_floor(t, car, view)                  行驶中到达一层：停不停？
    when_idle(t, car, view)                 停着、门关着：往哪走？
    door_open(t, car, view)                 门开着、人进出完了：关不关？
    display(t, car, view)                   显示屏写什么（每秒每部梯问一次）

views 是三部电梯的最新状态（CarView），view 是这一部的。我们每次都先把它记下来。
所有决策必须是确定的：同样的事件序列每次都要得到同样的结果（测试组按这个做回归）。
"""

from .constants import CAR_COUNT, CAR_NAMES, BOSS_FLOOR
from .hall_calls import HallCallBook
from .car_state import CarState
from .modes import Modes
from .vip import VipService
from . import dispatcher
from . import motion
from . import door
from . import display as display_mod


class Controller(object):

    def __init__(self):
        self.cars = [CarState(i, CAR_NAMES[i]) for i in range(CAR_COUNT)]
        self.book = HallCallBook()
        self.modes = Modes()
        self.vip = VipService(self.cars, self.book)

    # ---------------- 状态同步 ----------------
    def _sync(self, views):
        for v in views:
            self.cars[v.index].view = v

    def _sync_one(self, view):
        self.cars[view.index].view = view

    # ---------------- 事件回调 ----------------
    def on_start(self, views):
        self._sync(views)

    def on_hall_call(self, t, floor, direction, vip, views):
        self._sync(views)
        call = self.book.get(floor, direction)
        if call is not None:
            if vip and not call.vip:
                self.vip.upgrade(call)
            return                       # 重复按：灯已经亮了，什么都不做
        call = self.book.register(floor, direction, t, vip)
        if vip:
            self.vip.assign(call)
        else:
            dispatcher.assign(call, self.cars, self.book)

    def on_car_call(self, t, car_index, floor, vip, views):
        self._sync(views)
        car = self.cars[car_index]
        if floor == BOSS_FLOOR and not vip:
            return                       # 20 楼要刷卡，不刷卡按了也不亮
        if vip:
            self.vip.boss_boarded(car, floor)
            return
        if floor == car.view.floor and car.door_is_open():
            return                       # 就在这层、门还开着，按了不算
        car.car_calls.add(floor)

    def on_maintenance(self, t, car_index, on, views):
        self._sync(views)
        car = self.cars[car_index]
        if on:
            car.maintenance = True
            car.parking = False
            self.book.release_car(car.index)
            if car.vip_phase == 'PICKUP':
                car.reset_vip()          # 接驾中报修：老板的呼叫挂起，下一秒派别的车
        else:
            car.maintenance = False

    def on_mode(self, t, mode, views):
        self._sync(views)
        self.modes.set(t, mode, self.cars)

    def on_tick(self, t, views):
        self._sync(views)
        dispatcher.release_full_cars(self.cars, self.book)
        dispatcher.reassign_pending(self.cars, self.book, self.vip.assign)

    # ---------------- 运行决策 ----------------
    def at_floor(self, t, car_index, view):
        self._sync_one(view)
        return motion.at_floor(self, self.cars[car_index], view.floor, view.moving)

    def when_idle(self, t, car_index, view):
        self._sync_one(view)
        return motion.when_idle(self, self.cars[car_index], view.floor)

    def door_open(self, t, car_index, view):
        self._sync_one(view)
        return door.decide(self, self.cars[car_index], view)

    def display(self, t, car_index, view):
        self._sync_one(view)
        return display_mod.text_for(self, self.cars[car_index], view)
