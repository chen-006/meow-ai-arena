# -*- coding: utf-8 -*-
"""短时客流预测。

按钮流先按分钟入桶，再聚合成五分钟画像。这样既能看出刚形成的大堂
波次，也不会让很久以前的高楼层按钮永远影响待机位置。
"""

from dataclasses import dataclass, field
from typing import Deque, Dict, List
from collections import deque

from dispatch.constants import DOWN, LOBBY, UP, UPPEAK, zone_of


@dataclass
class FlowBucket:
    start: int
    total: int = 0
    up: int = 0
    down: int = 0
    lobby_up: int = 0
    upper_down: int = 0
    vip: int = 0
    floors: Dict[int, int] = field(default_factory=dict)
    zones: Dict[str, int] = field(default_factory=dict)

    def add(self, floor, direction, vip):
        self.total += 1
        if direction == UP:
            self.up += 1
        elif direction == DOWN:
            self.down += 1
        if floor == LOBBY and direction == UP:
            self.lobby_up += 1
        if floor > LOBBY and direction == DOWN:
            self.upper_down += 1
        if vip:
            self.vip += 1
        self.floors[floor] = self.floors.get(floor, 0) + 1
        zone = zone_of(floor)
        self.zones[zone] = self.zones.get(zone, 0) + 1


@dataclass(frozen=True)
class ForecastSnapshot:
    total: int
    up: int
    down: int
    lobby_up: int
    upper_down: int
    vip: int
    recent_lobby: int
    previous_lobby: int
    hot_floor: int
    hot_count: int
    zone: str

    @property
    def up_ratio(self):
        return self.up / self.total if self.total else 0.0

    @property
    def lobby_acceleration(self):
        return self.recent_lobby - self.previous_lobby


class DemandForecast:
    BUCKET_SECONDS = 60
    KEEP_SECONDS = 360

    def __init__(self):
        self.buckets: Deque[FlowBucket] = deque()
        self.last_snapshot = None

    def reset(self):
        self.buckets.clear()
        self.last_snapshot = None

    def _advance(self, now):
        start = now - now % self.BUCKET_SECONDS
        if not self.buckets or self.buckets[-1].start != start:
            if self.buckets and start < self.buckets[-1].start:
                return None
            self.buckets.append(FlowBucket(start))
        cutoff = now - self.KEEP_SECONDS
        while self.buckets and self.buckets[0].start < cutoff:
            self.buckets.popleft()
        return self.buckets[-1]

    def record_hall(self, now, floor, direction, vip):
        bucket = self._advance(now)
        if bucket is not None:
            bucket.add(floor, direction, bool(vip))

    def _aggregate(self, now):
        self._advance(now)
        selected = [bucket for bucket in self.buckets
                    if now - bucket.start <= 300]
        total = sum(bucket.total for bucket in selected)
        up = sum(bucket.up for bucket in selected)
        down = sum(bucket.down for bucket in selected)
        lobby_up = sum(bucket.lobby_up for bucket in selected)
        upper_down = sum(bucket.upper_down for bucket in selected)
        vip = sum(bucket.vip for bucket in selected)
        floors: Dict[int, int] = {}
        zones: Dict[str, int] = {}
        for bucket in selected:
            for floor, count in bucket.floors.items():
                floors[floor] = floors.get(floor, 0) + count
            for zone, count in bucket.zones.items():
                zones[zone] = zones.get(zone, 0) + count
        hot_floor = LOBBY
        hot_count = 0
        for floor in sorted(floors):
            if floors[floor] > hot_count:
                hot_floor, hot_count = floor, floors[floor]
        zone = 'LOW'
        zone_count = 0
        for name in ('LOW', 'MID', 'HIGH', 'VIP'):
            if zones.get(name, 0) > zone_count:
                zone, zone_count = name, zones[name]
        current_start = now - now % self.BUCKET_SECONDS
        recent = sum(bucket.lobby_up for bucket in selected
                     if bucket.start >= current_start - 60)
        previous = sum(bucket.lobby_up for bucket in selected
                       if current_start - 180 <= bucket.start < current_start - 60)
        snap = ForecastSnapshot(total, up, down, lobby_up, upper_down, vip,
                                recent, previous, hot_floor, hot_count, zone)
        self.last_snapshot = snap
        return snap

    def snapshot(self, now):
        return self._aggregate(now)

    def likely_lobby_wave(self, now, mode):
        snap = self._aggregate(now)
        if mode == UPPEAK:
            return True
        if snap.recent_lobby >= 4 and snap.recent_lobby >= snap.previous_lobby:
            return True
        return snap.lobby_acceleration >= 3

    def preferred_upper_floor(self, now, fallback=12):
        """高区下行待机点，偏向近期按钮多且靠近高区中心的楼层。"""
        snap = self._aggregate(now)
        if not snap.total:
            return fallback
        candidates = []
        for bucket in self.buckets:
            age = max(0, now - bucket.start)
            weight = max(1, 6 - age // 60)
            for floor, count in bucket.floors.items():
                if 8 <= floor <= 19:
                    candidates.append((floor, count * weight))
        if not candidates:
            return fallback
        scores: Dict[int, int] = {}
        for floor, score in candidates:
            scores[floor] = scores.get(floor, 0) + score
        return min(sorted(scores), key=lambda floor: (-scores[floor], abs(floor - 13), floor))

    def zone_pressures(self, now):
        snap = self._aggregate(now)
        result = {'LOW': 0, 'MID': 0, 'HIGH': 0, 'VIP': 0}
        for bucket in self.buckets:
            if now - bucket.start > 300:
                continue
            for name, count in bucket.zones.items():
                result[name] = result.get(name, 0) + count
        return result

    def directional_balance(self, now):
        snap = self._aggregate(now)
        if not snap.total:
            return 0.0
        return (snap.up - snap.down) / snap.total

    def describe(self, now, mode):
        snap = self._aggregate(now)
        if self.likely_lobby_wave(now, mode):
            return '大堂上行 %d/%d' % (snap.recent_lobby, snap.lobby_up)
        if snap.upper_down:
            return '高区下行 %d' % snap.upper_down
        return '五分钟按钮 %d' % snap.total
