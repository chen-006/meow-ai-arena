# -*- coding: utf-8 -*-
"""
旧代码，留着备查。**现在没有任何地方调用这里的函数。**

2017 年只有 A、B 两部梯时的调度：谁近派谁（v1）。2019 年加装 C 梯以后
换成了 eta.py 里的 v2。当时说"过渡期结束就删"，一直没删。

还有一段 2018 年的"13 楼跳号"代码：原来的大楼没有 13 层（12 上面直接是 14），
按钮上的数字和真实楼层要换算。搬到现在这栋楼以后不需要了。
"""

from .constants import UP, DOWN, NONE

# 旧楼的楼层换算表：按钮上的数字 -> 真实楼层。现在的楼不跳号，不要再用。
OLD_BUILDING_FLOOR_ALIAS = {14: 13, 15: 14, 16: 15, 17: 16, 18: 17, 19: 18, 20: 19, 21: 20}


def dispatch_v1_nearest(cars, floor):
    """v1：谁近派谁，一样近派编号小的。不看方向，不看载重。"""
    best, best_d = None, None
    for car in cars:
        d = abs(car.position() - floor)
        if best is None or d < best_d:
            best, best_d = car, d
    return best


def old_button_to_floor(button):
    """旧楼：按钮数字换算成真实楼层。"""
    return OLD_BUILDING_FLOOR_ALIAS.get(button, button)


def old_direction_name(d):
    """旧报表里方向写的是中文。"""
    return {UP: '上', DOWN: '下', NONE: '停'}.get(d, '?')
