# -*- coding: utf-8 -*-
"""
轿厢外的显示屏（每层门口那块）。

优先级从高到低：
  维修中 > 老板直达 > 满载 > 早高峰大堂等人 > 方向箭头 + 两位楼层号
"""

from .constants import UP, DOWN, LOBBY, FULL_LOAD_KG

ARROWS = {UP: '▲', DOWN: '▼'}


def text_for(ctl, car, view):
    if car.maintenance:
        return '维修中'
    if car.vip_phase is not None:
        return 'VIP 直达'
    if view.load >= FULL_LOAD_KG:
        return '满载'
    floor_text = '%s%02d' % (ARROWS.get(car.direction, ' '), view.floor)
    if ctl.modes.is_uppeak() and view.floor == LOBBY and view.state == 'OPEN':
        return '早高峰 ' + floor_text
    return floor_text
