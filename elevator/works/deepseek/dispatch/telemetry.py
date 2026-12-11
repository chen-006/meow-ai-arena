# -*- coding: utf-8 -*-
"""运行遥测与健康度统计。

电梯是强实时设备，现场最怕"看起来在跑、其实已经僵住"。这里记录派梯、
停靠、满载跳停、维护隔离等关键事件，供屏显、交接日志和值班台使用。
所有计数只在内存里滚动，不做持久化（场景是确定性的）。
"""
from collections import deque

from . import config


class Telemetry:
    """轻量运行计数器。"""

    def __init__(self):
        self.boot_tick = 0
        self.last_tick = 0
        self.hall_events = 0
        self.vip_events = 0
        self.assigned = 0
        self.served = 0
        self.full_skips = 0
        self.maint_boards_blocked = 0
        self.rejected_buttons = 0
        self.door_cycles = 0
        self.wrong_floor_guard = 0
        self.peak_switches = 0
        self.alerts = deque(maxlen=12)
        self.car_stats = [dict(stops=0, board_est=0, skips=0) for _ in range(config.N_CARS)]
        self._sample_tick = 0

    # ------------------------------------------------------------------
    # 记录入口
    # ------------------------------------------------------------------
    def boot(self, t):
        self.boot_tick = t
        self.last_tick = t

    def tick(self, t):
        self.last_tick = t
        if t - self._sample_tick >= config.TELEMETRY_SAMPLE_TICKS:
            self._sample_tick = t

    def note_hall(self, vip=False):
        self.hall_events += 1
        if vip:
            self.vip_events += 1

    def note_assignment(self, car):
        self.assigned += 1

    def note_served(self, car, floor):
        self.served += 1
        self.car_stats[car]['stops'] += 1

    def note_full_skip(self, car, floor):
        self.full_skips += 1
        self.car_stats[car]['skips'] += 1

    def note_maint_block(self):
        self.maint_boards_blocked += 1

    def note_rejected(self, reason):
        self.rejected_buttons += 1

    def note_door(self):
        self.door_cycles += 1

    def note_mode(self, mode):
        self.peak_switches += 1
        self.alerts.append('%s 模式切换' % mode)

    def alarm(self, text):
        """记录一条值班台告警（仅用于显示，不参与决策）。"""
        if text not in self.alerts:
            self.alerts.append(text)

    # ------------------------------------------------------------------
    # 输出
    # ------------------------------------------------------------------
    def health(self):
        total = max(1, self.assigned)
        return {
            'assigned': self.assigned,
            'served': self.served,
            'serve_ratio': round(self.served / total, 3),
            'full_skips': self.full_skips,
            'maint_blocks': self.maint_boards_blocked,
            'rejected': self.rejected_buttons,
            'alerts': len(self.alerts),
        }

    def brief_alert(self):
        if not self.alerts:
            return ''
        return self.alerts[-1]

    def car_line(self, car):
        st = self.car_stats[car]
        return 'A%d S%d K%d' % (car, st['stops'], st['skips'])
