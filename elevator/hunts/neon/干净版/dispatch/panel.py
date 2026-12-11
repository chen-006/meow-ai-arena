# -*- coding: utf-8 -*-
"""Doorfront display formatter (<= 24 chars, ASCII/CJK concise)."""
from __future__ import annotations

from .specs import BYPASS_KG, DOWN, MODE_UPPEAK, RATED_KG, UP
from .state import CabinState


def format_display(car: CabinState, view, mode: str) -> str:
    if view.moving > 0:
        arrow = '▲'
    elif view.moving < 0:
        arrow = '▼'
    elif view.indicator == UP:
        arrow = '▲'
    elif view.indicator == DOWN:
        arrow = '▼'
    elif car.heading == UP:
        arrow = '△'
    elif car.heading == DOWN:
        arrow = '▽'
    else:
        arrow = '·'

    if car.in_maint:
        tag = 'DRAIN' if view.count > 0 else 'MAINT'
    elif car.has_vip_onboard():
        tag = 'VIP-EXP'
    elif car.vip_pickup is not None:
        tag = 'VIP'
    elif view.load >= BYPASS_KG:
        tag = 'FULL'
    elif mode == MODE_UPPEAK:
        tag = 'PEAK'
    elif view.count > 0:
        tag = 'RUN'
    else:
        tag = 'IDLE'

    pct = min(100, (view.load * 100) // RATED_KG)
    text = '%s%s%02d %s %d%%' % (car.label, arrow, view.floor, tag, pct)
    return text[:24]
