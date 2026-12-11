# -*- coding: utf-8 -*-
"""Latched call books.

Hall lamps are edge-triggered in the field, while the controller receives every
press.  Keeping the two kinds of information separate avoids losing a real
passenger merely because another passenger already lit the same lamp.
"""
from collections import OrderedDict

from .model import (
    BOSS_FLOOR,
    DOWN,
    LOBBY,
    NONE,
    OUT,
    UP,
    HallCall,
)


class HallLedger:
    def __init__(self):
        self._calls = OrderedDict()
        self._sequence = 0
        self.served_count = 0
        self.ignored_count = 0
        self.vip_served_count = 0
        self.last_served = None

    def __len__(self):
        return len(self._calls)

    def __iter__(self):
        return iter(self._calls.values())

    def get(self, floor, direction):
        return self._calls.get((floor, direction))

    def contains(self, key):
        return key in self._calls

    def keys(self):
        return set(self._calls.keys())

    def note(self, tick, floor, direction, vip=False):
        # Unauthenticated top-floor calls are lobby-button mistakes.  A VIP
        # descent from the executive floor is a genuine, latched call.
        if floor == BOSS_FLOOR and not vip:
            self.ignored_count += 1
            return None
        if floor <= LOBBY and direction == DOWN:
            self.ignored_count += 1
            return None
        if floor >= BOSS_FLOOR and direction == UP:
            self.ignored_count += 1
            return None
        key = (floor, direction)
        call = self._calls.get(key)
        if call is None:
            self._sequence += 1
            call = HallCall(floor, direction, tick, tick, 1, bool(vip))
            self._calls[key] = call
        else:
            call.touch(tick, vip)
            # Reinsertion makes iteration follow the most recent press.  The
            # dispatcher still uses first_seen when applying anti-starvation.
            self._calls.move_to_end(key)
        return call

    def mark_served(self, tick, floor, indicator, car_name=''):
        if indicator == OUT:
            return ()
        if indicator == NONE:
            directions = (UP, DOWN)
        else:
            directions = (indicator,)
        removed = []
        for direction in directions:
            key = (floor, direction)
            call = self._calls.pop(key, None)
            if call is None:
                continue
            call.served_by = car_name
            call.last_served_attempt = tick
            removed.append(call)
            self.served_count += 1
            if call.vip:
                self.vip_served_count += 1
        if removed:
            self.last_served = (tick, floor, indicator, car_name)
        return tuple(removed)

    def release(self, key):
        return self._calls.pop(key, None)

    def vip_calls(self):
        return [call for call in self._calls.values() if call.vip]

    def ordinary_calls(self):
        return [call for call in self._calls.values() if not call.vip]

    def calls_at(self, floor):
        return [call for call in self._calls.values() if call.floor == floor]

    def oldest(self, limit=None):
        calls = sorted(
            self._calls.values(),
            key=lambda c: (0 if c.vip else 1, c.first_seen, c.floor, c.direction),
        )
        return calls if limit is None else calls[:limit]

    def summary(self):
        return {
            'latched': len(self._calls),
            'served': self.served_count,
            'ignored': self.ignored_count,
            'vip_served': self.vip_served_count,
        }

    def oldest_age(self, tick):
        if not self._calls:
            return 0
        return max(0, tick - min(call.first_seen for call in self._calls.values()))


class CarCallLedger:
    """Destinations learned from authenticated and repeated car calls."""

    def __init__(self, car_count):
        self.car_count = car_count
        self._stops = [set() for _ in range(car_count)]
        self._vip = [set() for _ in range(car_count)]
        self._last_press = [{} for _ in range(car_count)]
        self._press_count = [{} for _ in range(car_count)]
        self.total_calls = 0
        self.vip_calls = 0
        self.served_destinations = 0

    def destinations(self, car):
        return self._stops[car]

    def vip_destinations(self, car):
        return self._vip[car]

    def note(self, tick, car, floor, vip=False):
        if not 0 <= car < self.car_count or not LOBBY <= floor <= BOSS_FLOOR:
            return False
        if floor == BOSS_FLOOR and not vip:
            return False
        self._stops[car].add(floor)
        if vip:
            self._vip[car].add(floor)
            self.vip_calls += 1
        self.total_calls += 1
        self._last_press[car][floor] = tick
        self._press_count[car][floor] = self._press_count[car].get(floor, 0) + 1
        return True

    def begin_service(self, car, floor):
        existed = floor in self._stops[car]
        self._stops[car].discard(floor)
        had_vip = floor in self._vip[car]
        self._vip[car].discard(floor)
        self._last_press[car].pop(floor, None)
        self._press_count[car].pop(floor, None)
        if existed:
            self.served_destinations += 1
        return existed, had_vip

    def forget_car(self, car):
        self._stops[car].clear()
        self._vip[car].clear()
        self._last_press[car].clear()
        self._press_count[car].clear()

    def last_press(self, car, floor):
        return self._last_press[car].get(floor)

    def presses(self, car, floor):
        return self._press_count[car].get(floor, 0)

    def any_vip(self):
        return any(self._vip)

    def summary(self):
        return {
            'destinations': sum(len(s) for s in self._stops),
            'vip_destinations': sum(len(s) for s in self._vip),
            'car_calls': self.total_calls,
            'served_destinations': self.served_destinations,
        }


class AssignmentBook:
    """Soft leases for hall calls.

    A lease is an optimisation hint, not ownership.  Another car may clear a
    call when it is already at the landing; the lease is then released by the
    normal synchronisation pass.
    """

    def __init__(self, car_count):
        self.car_count = car_count
        self._by_car = [None for _ in range(car_count)]
        self._by_call = {}
        self._issued = 0
        self._released = 0

    def target(self, car):
        return self._by_car[car]

    def owner(self, key):
        return self._by_call.get(key)

    def taken(self):
        return set(self._by_call.keys())

    def assign(self, car, key, tick):
        old = self._by_car[car]
        if old is not None:
            self._by_call.pop(old, None)
        previous = self._by_call.get(key)
        if previous is not None and previous != car:
            self._by_car[previous] = None
        self._by_car[car] = key
        self._by_call[key] = car
        self._issued += 1
        return previous

    def release_car(self, car):
        key = self._by_car[car]
        if key is None:
            return None
        self._by_car[car] = None
        self._by_call.pop(key, None)
        self._released += 1
        return key

    def release_call(self, key):
        car = self._by_call.pop(key, None)
        if car is None:
            return None
        if self._by_car[car] == key:
            self._by_car[car] = None
        self._released += 1
        return car

    def synchronise(self, valid_keys, busy_cars):
        for car in range(self.car_count):
            key = self._by_car[car]
            if key is None:
                continue
            if key not in valid_keys or car in busy_cars:
                self.release_car(car)

    def summary(self):
        return {
            'leases': len(self._by_call),
            'issued': self._issued,
            'released': self._released,
        }
