# -*- coding: utf-8 -*-
"""轿厢屏显与轿内广播文案。

屏显只允许 24 个字符，且必须每次 tick 都稳定输出；这里把运行状态
压成"方向 + 楼层 + 载重提示"三段式，方便乘客远远看一眼就明白。
"""
from . import config, zones
from .models import UP, DOWN, NONE, OUT


class ScreenFormatter:
    """三台梯共用的屏显格式器。"""

    def __init__(self):
        self.version = config.SYSTEM_TAG
        self._last_floor = [0, 0, 0]

    def render(self, t, car, view, plan, traffic):
        arrow = ' '
        if view.moving > 0:
            arrow = '↑'
        elif view.moving < 0:
            arrow = '↓'
        elif view.indicator == UP:
            arrow = '△'
        elif view.indicator == DOWN:
            arrow = '▽'

        if plan.maintenance:
            state = '维护'
        elif view.state in ('OPEN', 'OPENING'):
            state = '开门'
        elif view.state == 'CLOSING':
            state = '关门'
        elif view.moving != 0:
            state = traffic.phase_label(t)[:2]
        else:
            # 平层待命时显示所在分区，方便乘客判断这部梯的守备范围。
            state = zones.zone_name(view.floor)

        if view.load >= config.SKIP_PICKUP_LOAD:
            load = '满'
        elif view.count >= config.NEAR_FULL_COUNT:
            load = '近满'
        elif view.count <= 0:
            load = '空'
        else:
            load = '%d人' % view.count

        text = '%s%02d %s %s' % (arrow, view.floor, state, load)
        if len(text) > config.DISPLAY_WIDTH:
            text = text[:config.DISPLAY_WIDTH]
        return text

    def render_alert(self, plan, view):
        """维护或异常时的简短检修屏。"""
        if plan.maintenance:
            return '检修中 请勿乘'
        return ''
