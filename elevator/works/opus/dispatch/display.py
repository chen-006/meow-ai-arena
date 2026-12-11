# -*- coding: utf-8 -*-
"""门口显示屏。格式：方向箭头 + 两位楼层 + 状态提示，最多 24 字。"""
from .config import UP, DOWN, BYPASS_KG

ARROWS = {UP: '▲', DOWN: '▼'}


class DisplayBoard(object):

    def __init__(self, loads):
        self.loads = loads

    def render(self, t, view, plan, mode):
        if view.moving > 0:
            arrow = ARROWS[UP]
        elif view.moving < 0:
            arrow = ARROWS[DOWN]
        else:
            arrow = ARROWS.get(plan.direction, ' ')
        parts = ['%s%02d' % (arrow, view.floor)]
        if not plan.in_service:
            parts.append('暂停服务')
        elif plan.express is not None:
            parts.append('直达%02d' % plan.express.dest)
        elif plan.vip_pickup is not None:
            parts.append('专梯')
        elif view.load >= BYPASS_KG:
            parts.append('满载')
        elif mode == 'UPPEAK' and view.floor == 1 and view.state in ('OPEN', 'OPENING'):
            parts.append('高峰')
        return ' '.join(parts)[:24]
