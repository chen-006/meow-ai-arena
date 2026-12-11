# -*- coding: utf-8 -*-
"""门口显示屏文案。

硬件只取返回字符串的前 24 个字符。屏显不参与调度，只给楼里的人看：
当前楼层、运行方向、是否满载、是否报修，以及 VIP 专梯临时提示。
全部使用 ASCII 字符，避免不同现场终端的编码问题。
"""
from . import config
from .types import CarRuntime, Direction
from .util import estimated_riders, is_full_load


ARROW = {
    Direction.UP: '^',
    Direction.DOWN: 'v',
    Direction.NONE: '-',
    Direction.OUT: 'x',
}


class DisplayPanel:

    def render(self, now: int, car: CarRuntime, view) -> str:
        arrow = ARROW.get(car.direction, '-')
        floor = '%02d' % view.floor

        if car.maint:
            tag = 'MAINT'
        elif is_full_load(view.load):
            tag = 'FULL'
        elif car.saw_vip_board:
            tag = 'VIP'
        else:
            tag = ''

        riders = estimated_riders(view.load)
        text = '%s F%s %s load=%dkg n~%d' % (
            arrow, floor, tag, view.load, riders)
        return text[:config.DISPLAY_WIDTH]
