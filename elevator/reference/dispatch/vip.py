# -*- coding: utf-8 -*-
"""
老板直达（VIP）。2021-11 行政部需求，工单号 XZ-2021-117。

需求原文（节选）：
  "董事长刷卡叫梯时，派最快的一部梯专程去接，途中不停；
   接到以后直达目的楼层，途中不停（车里的其他人陪同）；
   20 楼只有刷卡才能按亮。"

实现要点：
  * 刷卡叫梯 = 带 vip 标记的厅外呼叫。普通呼叫已经登记过的，刷卡后升级成 VIP。
  * 接驾的电梯进入 PICKUP：手上其他厅外呼叫全部交出去（下一秒重新分给别人），
    车里已经按的楼层先不管，直奔老板所在楼层。
  * 老板上车刷卡按楼层 → DELIVER：直奔目的层，到了开门，然后恢复正常。
  * 如果老板被别的电梯顺路捎上了，那部电梯同样进入 DELIVER（老板在哪部车里哪部车直达）。
  * 接驾的电梯到了、开了门，老板却没上来（比如已经被别的车捎走），关门后退出 PICKUP。
"""

from . import eta
from .dispatcher import eligible_cars


class VipService(object):

    def __init__(self, cars, book):
        self.cars = cars
        self.book = book

    def assign(self, call):
        """给 VIP 呼叫派车。没车可派就挂起，下一秒再试。"""
        car = eta.best_car(eligible_cars(self.cars), self.book, call.floor, call.direction)
        if car is None:
            call.car = None
            return None
        self.book.release_car(car.index)
        call.car = car.index
        car.vip_phase = 'PICKUP'
        car.vip_floor = call.floor
        car.vip_dir = call.direction
        car.vip_dest = None
        car.vip_door_opened = False
        car.parking = False
        return car

    def upgrade(self, call):
        """已登记的普通呼叫，刷卡后升级成 VIP 并重新派车。"""
        call.vip = True
        call.car = None
        return self.assign(call)

    def boss_boarded(self, car, dest):
        """老板上了 car，按了 dest。"""
        if car.vip_phase == 'DELIVER':
            # 车里已经有一位老板在直达了，后上来的这位排在普通楼层里
            car.car_calls.add(dest)
            return
        # 手上的厅外呼叫全部交出去（包括还没接到的那位老板的呼叫——
        # 万一上来的是另一位老板，原来那位要重新派车）
        self.book.release_car(car.index)
        car.vip_phase = 'DELIVER'
        car.vip_dest = dest
        car.vip_floor = car.vip_dir = None
        car.vip_door_opened = False
        car.parking = False

    def call_removed(self, call, by_car):
        """呼叫被 by_car 开门清掉了。如果它是另一部车的接驾目标，那部车退出接驾。"""
        if call is None or call.car is None or call.car == by_car:
            return
        other = self.cars[call.car]
        if other.vip_phase == 'PICKUP' and other.vip_floor == call.floor and other.vip_dir == call.direction:
            other.reset_vip()

    def cancel_pickup(self, car):
        car.reset_vip()
