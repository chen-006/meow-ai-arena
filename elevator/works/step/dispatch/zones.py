# -*- coding: utf-8 -*-
"""Vertical zoning and idle standby policy.

Zones are soft.  They reduce needless cross-building trips while leaving the
dispatcher free to break zone boundaries for an old call, a VIP, or a car that
has entered maintenance.
"""
from dataclasses import dataclass

from .model import DOWN, LOBBY, NORMAL, UPPEAK


@dataclass(frozen=True)
class Zone:
    code: str
    title: str
    low: int
    high: int
    home: int


ZONES = (
    Zone('L', 'Lobby', 1, 3, 1),
    Zone('A', 'Low', 4, 8, 6),
    Zone('B', 'Middle', 9, 14, 11),
    Zone('C', 'High', 15, 19, 17),
    Zone('X', 'Executive', 20, 20, 20),
)

ZONE_BY_FLOOR = {
    floor: zone
    for zone in ZONES
    for floor in range(zone.low, zone.high + 1)
}


def zone_for(floor):
    return ZONE_BY_FLOOR.get(floor, ZONES[0])


class StandbyPlanner:
    """Chooses a sensible empty-car parking landing.

    The planner intentionally returns a recommendation rather than issuing a
    movement command.  The router remains the only component allowed to start
    a car, which prevents standby rebalancing from fighting an active call.
    """

    def __init__(self):
        self._mode = NORMAL
        self._last_mode = NORMAL
        self._mode_since = 0
        self._manual_bias = [LOBBY, 6, 11]
        self._rebalance_count = 0

    def set_mode(self, tick, mode):
        self._last_mode = self._mode
        self._mode = mode
        self._mode_since = tick
        if mode == UPPEAK:
            self._manual_bias = [LOBBY, LOBBY, 6]
        elif self._last_mode == UPPEAK:
            self._manual_bias = [6, 11, 17]
        self._rebalance_count += 1

    def recommend(self, car, runtime, mode, demand_hotspot=None):
        if runtime.destinations:
            return runtime.nearest_in_direction(runtime.last_floor, runtime.direction)
        if mode == UPPEAK:
            # During the morning surge the lobby is the useful standby point.
            # The third car keeps a low-floor presence for interfloor trips.
            return LOBBY if car != 2 else 6
        if demand_hotspot is not None:
            floor, direction, strength = demand_hotspot
            if strength >= 2.2 and direction == DOWN and floor >= 8:
                return max(6, min(17, floor - 3))
        base = self._manual_bias[car % len(self._manual_bias)]
        current_zone = zone_for(runtime.last_floor)
        home_zone = zone_for(base)
        if current_zone == home_zone:
            return runtime.last_floor
        return base

    def affinity(self, car, floor, mode, current_floor):
        if mode == UPPEAK and floor == LOBBY:
            return 1.6 if car != 2 else 0.8
        home = self._manual_bias[car % len(self._manual_bias)]
        if mode != UPPEAK:
            home_zone = zone_for(home)
            if zone_for(floor) == home_zone:
                return 0.9
            if zone_for(current_floor) == zone_for(floor):
                return 0.45
        return 0.0

    def summary(self):
        return {
            'mode': self._mode,
            'mode_since': self._mode_since,
            'bias': list(self._manual_bias),
            'mode_changes': self._rebalance_count,
        }


class ZoneBalancer:
    """Detects a persistent shortage in one vertical band."""

    def __init__(self, window=180):
        self.window = window
        self.samples = []

    def add(self, tick, pending_by_zone):
        self.samples.append((tick, dict(pending_by_zone)))
        cutoff = tick - self.window
        while self.samples and self.samples[0][0] < cutoff:
            self.samples.pop(0)

    def deficit(self):
        if not self.samples:
            return None
        latest = self.samples[-1][1]
        if not latest:
            return None
        total = sum(latest.values())
        if total < 3:
            return None
        zone = max(latest.keys(), key=lambda z: (latest[z], z))
        if latest[zone] < max(2, total * 0.45):
            return None
        return (zone, latest[zone], total)

    def suggest_break_zone(self):
        deficit = self.deficit()
        if deficit is None:
            return False
        zone, count, total = deficit
        return count >= 3 and count * 2 >= total
