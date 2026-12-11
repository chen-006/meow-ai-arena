# -*- coding: utf-8 -*-
"""轿厢屏显和轻量运行遥测。"""

from dispatch.constants import (CLOSING, DOWN, IDLE, MOVING, NONE, OPEN,
                                OPENING, OUT, UP)
from dispatch.models import CarTelemetry


class Telemetry:
    def __init__(self):
        self.cars = [CarTelemetry(i) for i in range(3)]
        self.mode = 'NORMAL'
        self.last_demand = '常态客流'

    def reset(self):
        self.cars = [CarTelemetry(i) for i in range(3)]
        self.mode = 'NORMAL'
        self.last_demand = '常态客流'

    def set_mode(self, mode):
        self.mode = mode

    def note_command(self, car, command):
        if isinstance(command, tuple):
            name = command[0]
        else:
            name = str(command)
        self.cars[car].command(name)

    def note_stop(self, car):
        self.cars[car].stops += 1

    def format(self, now, car, view, memory, calls, traffic):
        maintenance = memory.maintenance
        if maintenance:
            state_text = '检修' if view.count == 0 else '检修-送客'
        elif view.state == MOVING:
            state_text = '上行' if view.moving > 0 else '下行'
        elif view.state in (OPENING, OPEN):
            state_text = '开门'
        elif view.state == CLOSING:
            state_text = '关门'
        elif view.load >= 800:
            state_text = '满载'
        else:
            state_text = '待机'
        if view.indicator == OUT:
            arrow = '-'
        elif view.state == MOVING:
            arrow = '▲' if view.moving > 0 else '▼'
        elif memory.direction == UP:
            arrow = '▲'
        elif memory.direction == DOWN:
            arrow = '▼'
        else:
            arrow = ' '
        owned = sum(1 for call in calls.values() if call.assigned == car)
        if owned and view.state == IDLE:
            state_text = '调度'
        text = '%s%s %02dF %s' % (view.name, arrow, view.floor, state_text)
        if memory.vip_stops:
            text += ' VIP'
        elif view.load >= 800:
            text += ' FULL'
        message = text[:24]
        if message != self.cars[car].last_message:
            self.cars[car].last_message = message
            self.cars[car].last_change = now
        return message
