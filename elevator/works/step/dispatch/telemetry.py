# -*- coding: utf-8 -*-
"""Deterministic traffic estimation and controller telemetry.

No wall clock or random source is used.  All windows advance with simulator
ticks, which makes a replay produce exactly the same estimates and decisions.
"""
from collections import deque

from .model import (
    CAPACITY_KG,
    DOWN,
    LOBBY,
    OPEN,
    UP,
    ControllerReport,
    DemandBucket,
    TransferSample,
)


class TrafficWindow:
    def __init__(self, seconds=300):
        self.seconds = seconds
        self._events = deque()
        self._by_floor = {}
        self.total = 0

    def add(self, tick, floor, direction, vip=False):
        self._events.append((tick, floor, direction, bool(vip)))
        key = (floor, direction)
        self._by_floor[key] = self._by_floor.get(key, 0) + 1
        self.total += 1
        self._expire(tick)

    def _expire(self, tick):
        cutoff = tick - self.seconds
        while self._events and self._events[0][0] < cutoff:
            _, floor, direction, _ = self._events.popleft()
            key = (floor, direction)
            value = self._by_floor.get(key, 0) - 1
            if value <= 0:
                self._by_floor.pop(key, None)
            else:
                self._by_floor[key] = value

    def count(self, tick, floor=None, direction=None):
        self._expire(tick)
        if floor is None:
            return len(self._events)
        if direction is None:
            return sum(1 for event in self._events if event[1] == floor)
        return self._by_floor.get((floor, direction), 0)

    def vip_count(self, tick):
        self._expire(tick)
        return sum(1 for event in self._events if event[3])

    def rate(self, tick):
        self._expire(tick)
        return len(self._events) / float(max(1, min(self.seconds, tick + 1)))

    def floor_rates(self, tick):
        self._expire(tick)
        span = float(max(1, min(self.seconds, tick + 1)))
        return {key: value / span for key, value in self._by_floor.items()}

    def directional_balance(self, tick, floor):
        up = self.count(tick, floor, UP)
        down = self.count(tick, floor, DOWN)
        total = up + down
        if total == 0:
            return 0.0
        return (up - down) / float(total)

    def summary(self, tick):
        return {
            'window': self.seconds,
            'events': self.count(tick),
            'vip_events': self.vip_count(tick),
            'rate': round(self.rate(tick), 4),
        }


class DemandEstimator:
    """Two-timescale demand estimate used by the dispatch scorer."""

    def __init__(self):
        self._buckets = {}
        self._last_tick = 0
        self.observed_calls = 0
        self.observed_vip_calls = 0

    def _bucket(self, floor, direction):
        key = (floor, direction)
        bucket = self._buckets.get(key)
        if bucket is None:
            bucket = DemandBucket(floor, direction)
            self._buckets[key] = bucket
        return bucket

    def observe(self, tick, floor, direction, vip=False):
        elapsed = max(0, tick - self._last_tick)
        if elapsed:
            self._decay(elapsed)
        self._last_tick = tick
        bucket = self._bucket(floor, direction)
        bucket.observe(tick, vip)
        self.observed_calls += 1
        self.observed_vip_calls += 1 if vip else 0

    def _decay(self, elapsed):
        # Integer exponents keep the calculation reproducible across Python
        # builds while avoiding a loop over every elapsed second.
        short_factor = 0.995 ** elapsed
        long_factor = 0.9995 ** elapsed
        for bucket in self._buckets.values():
            bucket.short_rate *= short_factor
            bucket.long_rate *= long_factor

    def advance(self, tick):
        elapsed = max(0, tick - self._last_tick)
        if elapsed:
            self._decay(elapsed)
            self._last_tick = tick

    def pressure(self, tick, floor, direction=None):
        self.advance(tick)
        if direction is None:
            buckets = [b for (f, _), b in self._buckets.items() if f == floor]
        else:
            bucket = self._buckets.get((floor, direction))
            buckets = [bucket] if bucket is not None else []
        if not buckets:
            return 0.0
        return sum(0.72 * b.short_rate + 0.28 * b.long_rate for b in buckets)

    def hotspot(self, tick):
        self.advance(tick)
        if not self._buckets:
            return None
        key = max(
            self._buckets.keys(),
            key=lambda k: (
                self._buckets[k].short_rate,
                self._buckets[k].vip_total,
                -k[0],
                k[1],
            ),
        )
        bucket = self._buckets[key]
        return (bucket.floor, bucket.direction, round(bucket.short_rate, 3))

    def summary(self, tick):
        self.advance(tick)
        return {
            'buckets': len(self._buckets),
            'calls': self.observed_calls,
            'vip_calls': self.observed_vip_calls,
            'hotspot': self.hotspot(tick),
        }


class CarObserver:
    """Infers boarding/alighting counts from public load-cell snapshots."""

    def __init__(self, car_count):
        self.car_count = car_count
        self.previous = [None for _ in range(car_count)]
        self.samples = deque(maxlen=600)
        self.boardings = [0 for _ in range(car_count)]
        self.alightings = [0 for _ in range(car_count)]
        self.boarded_weight = [0 for _ in range(car_count)]
        self.alighted_weight = [0 for _ in range(car_count)]
        self.door_open_observations = [0 for _ in range(car_count)]

    def observe(self, tick, views):
        for view in views:
            old = self.previous[view.index]
            if old is not None and view.state == OPEN:
                self.door_open_observations[view.index] += 1
                count_delta = view.count - old.count
                load_delta = view.load - old.load
                if count_delta or load_delta:
                    sample = TransferSample(
                        tick,
                        view.index,
                        view.floor,
                        count_delta,
                        load_delta,
                    )
                    self.samples.append(sample)
                    if count_delta > 0:
                        self.boardings[view.index] += count_delta
                        self.boarded_weight[view.index] += max(0, load_delta)
                    elif count_delta < 0:
                        self.alightings[view.index] += abs(count_delta)
                        self.alighted_weight[view.index] += max(0, -load_delta)
            self.previous[view.index] = view

    def recent_mean_weight(self, car, limit=12):
        values = [
            abs(sample.load_delta)
            for sample in list(self.samples)[-limit:]
            if sample.car == car and sample.count_delta > 0 and sample.load_delta > 0
        ]
        if not values:
            return 75.0
        return sum(values) / float(len(values))

    def utilisation(self, car, view):
        if view is None:
            return 0.0
        return min(1.0, view.load / float(CAPACITY_KG))

    def summary(self):
        return {
            'boardings': sum(self.boardings),
            'alightings': sum(self.alightings),
            'by_car': [
                {
                    'car': car,
                    'boardings': self.boardings[car],
                    'alightings': self.alightings[car],
                    'boarded_kg': self.boarded_weight[car],
                    'alighted_kg': self.alighted_weight[car],
                }
                for car in range(self.car_count)
            ],
        }


class HealthMonitor:
    """Lightweight consistency checks for operator-facing diagnostics."""

    def __init__(self):
        self.warnings = deque(maxlen=32)
        self.last_report_tick = -1

    def check(self, tick, runtimes, assignments, hall_calls):
        for runtime in runtimes:
            target = assignments.target(runtime.index)
            if target is not None and not hall_calls.contains(target):
                self.warn(tick, runtime.name + ' stale lease')
            if runtime.idle_since and tick - runtime.idle_since > 240:
                if runtime.destinations:
                    self.warn(tick, runtime.name + ' idle with destinations')
        return tuple(self.warnings)[-4:]

    def warn(self, tick, message):
        item = (tick, message)
        if not self.warnings or self.warnings[-1] != item:
            self.warnings.append(item)


class Telemetry:
    def __init__(self, car_count):
        self.window = TrafficWindow(300)
        self.demand = DemandEstimator()
        self.observer = CarObserver(car_count)
        self.health = HealthMonitor()
        self.mode_history = deque(maxlen=80)
        self.maintenance_history = deque(maxlen=120)
        self.last_mode = 'NORMAL'

    def note_hall(self, tick, floor, direction, vip):
        self.window.add(tick, floor, direction, vip)
        self.demand.observe(tick, floor, direction, vip)

    def note_car(self, tick, car, floor, vip):
        self.demand.observe(tick, floor, UP if floor > LOBBY else DOWN, vip)

    def note_mode(self, tick, mode):
        self.last_mode = mode
        self.mode_history.append((tick, mode))

    def note_maintenance(self, tick, car, on):
        self.maintenance_history.append((tick, car, bool(on)))

    def observe(self, tick, views):
        self.demand.advance(tick)
        self.observer.observe(tick, views)

    def report(self, tick, mode, hall_calls, runtimes, assignments):
        waits = sorted(max(0, tick - call.first_seen) for call in hall_calls)
        if not waits:
            estimated_wait = 0.0
        else:
            middle = len(waits) // 2
            if len(waits) % 2:
                estimated_wait = float(waits[middle])
            else:
                estimated_wait = (waits[middle - 1] + waits[middle]) / 2.0
        notes = self.health.check(tick, runtimes, assignments, hall_calls)
        return ControllerReport(
            tick=tick,
            mode=mode,
            pending_calls=len(hall_calls),
            pending_vip_calls=len(hall_calls.vip_calls()),
            active_cars=sum(1 for runtime in runtimes if runtime.available),
            maintenance_cars=sum(1 for runtime in runtimes if runtime.under_maintenance),
            total_boardings=sum(self.observer.boardings),
            total_alightings=sum(self.observer.alightings),
            estimated_wait=estimated_wait,
            notes=notes,
        )
