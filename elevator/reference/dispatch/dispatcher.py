# -*- coding: utf-8 -*-
"""
厅外呼叫的分配。

规则（设计文档 SPEC.md 第 4 节）：
  1. 能接新呼叫的电梯：没在报修、没在执行老板直达、没满载。
  2. 在能接的电梯里挑 ETA 最小的，一样小挑编号小的。
  3. 一部能接的都没有：先挂着（car = None），之后每一秒开头按顺序重新分（VIP 优先，再按登记先后）。
  4. 满载的电梯每秒开头把手上的厅外呼叫全部交出来，重新分给别人。
"""

from . import eta


def can_take_new_calls(car):
    if car.maintenance:
        return False
    if car.vip_phase is not None:
        return False
    if car.is_full():
        return False
    return True


def eligible_cars(cars):
    return [c for c in cars if can_take_new_calls(c)]


def assign(call, cars, book):
    """给一条普通呼叫找电梯。找到返回那部电梯，找不到返回 None（呼叫挂起）。"""
    car = eta.best_car(eligible_cars(cars), book, call.floor, call.direction)
    call.car = car.index if car is not None else None
    return car


def release_full_cars(cars, book):
    """满载的电梯交出厅外呼叫。老板直达中的电梯手上本来就没有别的呼叫，跳过。"""
    for car in cars:
        if car.vip_phase is None and car.is_full():
            book.release_car(car.index)


def reassign_pending(cars, book, assign_vip):
    """把挂起的呼叫按顺序重新分一遍。VIP 呼叫走老板直达的分配。"""
    for call in book.unassigned():
        if call.vip:
            assign_vip(call)
        else:
            assign(call, cars, book)
