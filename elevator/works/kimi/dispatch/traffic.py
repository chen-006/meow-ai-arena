# -*- coding: utf-8 -*-
"""用按钮事件维护滑动窗口客流画像，并提供确定性待机建议。"""

from collections import deque

from dispatch.constants import (DOWN, HISTORY_SECONDS, LOBBY, NORMAL, UP,
                                UPPEAK)
from dispatch.models import TrafficSnapshot
from dispatch.forecast import DemandForecast


class TrafficModel:
    def __init__(self):
        self.forecast = DemandForecast()
        self.mode = NORMAL
        self.mode_since = 0
        self.events = deque()
        self.car_events = deque()
        self.mode_changes = []
        self.last_snapshot = None

    def reset(self, now=0):
        self.forecast.reset()
        self.mode = NORMAL
        self.mode_since = now
        self.events.clear()
        self.car_events.clear()
        self.mode_changes = []
        self.last_snapshot = None

    def set_mode(self, now, mode):
        if mode in (NORMAL, UPPEAK) and mode != self.mode:
            self.mode_changes.append((now, self.mode, mode))
            self.mode = mode
            self.mode_since = now

    def hall_call(self, now, floor, direction, vip):
        self.events.append((now, floor, direction, bool(vip)))
        self.forecast.record_hall(now, floor, direction, vip)
        self._trim(now)

    def car_call(self, now, car, floor, vip):
        self.car_events.append((now, car, floor, bool(vip)))
        while self.car_events and now - self.car_events[0][0] > HISTORY_SECONDS:
            self.car_events.popleft()

    def _trim(self, now):
        while self.events and now - self.events[0][0] > HISTORY_SECONDS:
            self.events.popleft()
        while self.car_events and now - self.car_events[0][0] > HISTORY_SECONDS:
            self.car_events.popleft()

    def snapshot(self, now):
        self._trim(now)
        lobby_up = 0
        lobby_down = 0
        upper_down = 0
        vip_calls = 0
        floor_counts = {}
        ups = 0
        for _, floor, direction, vip in self.events:
            if floor == LOBBY and direction == UP:
                lobby_up += 1
            elif floor == LOBBY:
                lobby_down += 1
            if floor > LOBBY and direction == DOWN:
                upper_down += 1
            if vip:
                vip_calls += 1
            if direction == UP:
                ups += 1
            floor_counts[floor] = floor_counts.get(floor, 0) + 1
        hot_floor = LOBBY
        hot_count = 0
        for floor in sorted(floor_counts):
            count = floor_counts[floor]
            if count > hot_count:
                hot_floor, hot_count = floor, count
        total = len(self.events)
        snap = TrafficSnapshot(
            now=now,
            mode=self.mode,
            lobby_up=lobby_up,
            lobby_down=lobby_down,
            upper_down=upper_down,
            vip_calls=vip_calls,
            recent_calls=total,
            hot_floor=hot_floor,
            hot_floor_calls=hot_count,
            up_ratio=(ups / total) if total else 0.0,
        )
        self.last_snapshot = snap
        return snap

    def lobby_pressure(self, now):
        cutoff = now - 120
        return sum(1 for t, floor, direction, _ in self.events
                   if t >= cutoff and floor == LOBBY and direction == UP)

    def should_return_to_lobby(self, now, car, views):
        if self.mode == UPPEAK:
            return car == 0
        pressure = self.lobby_pressure(now)
        if pressure < 4:
            return False
        idle_at_lobby = sum(1 for v in views if v.floor == LOBBY and v.state == 'IDLE')
        return idle_at_lobby == 0 and car == 0

    def parking_floor(self, now, car, views):
        snap = self.snapshot(now)
        if self.should_return_to_lobby(now, car, views):
            return LOBBY
        if snap.upper_down >= 5 and car == 2:
            candidates = [f for f in range(8, 20)
                          if not any(v.floor == f and v.state == 'IDLE' for v in views)]
            if candidates:
                preferred = self.forecast.preferred_upper_floor(now, snap.hot_floor)
                return min(candidates, key=lambda f: (abs(f - preferred), -f))
        return views[car].floor

    def demand_label(self, now):
        snap = self.snapshot(now)
        if self.forecast.likely_lobby_wave(now, self.mode) or snap.lobby_up >= 6:
            return '上班客流'
        if snap.upper_down > snap.lobby_up + 3:
            return '下行客流'
        if snap.vip_calls:
            return 'VIP服务'
        return '常态客流'
