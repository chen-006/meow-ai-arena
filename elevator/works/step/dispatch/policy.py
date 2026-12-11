# -*- coding: utf-8 -*-
"""Dispatch scoring and service policies.

The scorer is intentionally explainable: distance, route continuity, load,
zone affinity, demand and age all contribute a bounded penalty.  Hard safety
rules (maintenance, executive access and capacity) are kept in separate
methods so they cannot be accidentally outvoted by a heuristic.
"""
from dataclasses import dataclass

from .model import (
    CAPACITY_KG,
    FULL_LOAD_KG,
    CarMode,
    DOWN,
    LOBBY,
    MAX_PASSENGER_KG,
    NONE,
    NORMAL,
    OUT,
    UP,
    UPPEAK,
)


@dataclass(frozen=True)
class ScoreBreakdown:
    total: float
    distance: float
    continuity: float
    load: float
    zone: float
    demand: float
    age: float
    priority: float
    unavailable: float

    def as_dict(self):
        return {
            'total': round(self.total, 3),
            'distance': round(self.distance, 3),
            'continuity': round(self.continuity, 3),
            'load': round(self.load, 3),
            'zone': round(self.zone, 3),
            'demand': round(self.demand, 3),
            'age': round(self.age, 3),
            'priority': round(self.priority, 3),
            'unavailable': round(self.unavailable, 3),
        }


class PickupPolicy:
    def __init__(self, capacity=CAPACITY_KG, max_passenger=MAX_PASSENGER_KG):
        self.capacity = capacity
        self.max_board_weight = max_passenger
        self.full_load_threshold = FULL_LOAD_KG
        self.mode = NORMAL
        self.last_scores = {}

    def set_mode(self, mode):
        self.mode = mode if mode in (NORMAL, UPPEAK) else NORMAL

    def score(self, tick, call, car, view, runtime, demand, standby):
        distance = abs(view.floor - call.floor)
        distance_cost = 2.15 * distance
        continuity = self._continuity_cost(view, runtime, call.floor, call.direction)
        load = self._load_cost(view)
        zone = -2.4 * standby.affinity(car, call.floor, self.mode, view.floor)
        pressure = demand.pressure(tick, call.floor, call.direction)
        demand_cost = min(7.0, 0.72 * pressure)
        age = min(28.0, max(0, tick - call.first_seen) * 0.16)
        if call.vip:
            age = min(42.0, max(0, tick - call.first_seen) * 0.24)
        priority = -95.0 if call.vip else 0.0
        if self.mode == UPPEAK and call.floor == LOBBY and call.direction == UP:
            priority -= 10.0
            zone -= 2.0
        unavailable = 0.0
        if runtime.under_maintenance or view.state in ('OPENING', 'OPEN', 'CLOSING'):
            unavailable = 10000.0
        elif runtime.mode == CarMode.RECOVERING and tick < runtime.available_at:
            unavailable = 10000.0
        total = (
            distance_cost
            + continuity
            + load
            + zone
            + demand_cost
            - age
            + priority
            + unavailable
        )
        breakdown = ScoreBreakdown(
            total,
            distance_cost,
            continuity,
            load,
            zone,
            demand_cost,
            -age,
            priority,
            unavailable,
        )
        self.last_scores[(car, call.floor, call.direction)] = breakdown
        return total

    def _continuity_cost(self, view, runtime, floor, direction):
        if view.state != 'MOVING' or runtime.direction == NONE:
            if runtime.direction == direction:
                return -2.0
            return 1.5
        travel = runtime.direction
        ahead = floor > view.floor if travel == UP else floor < view.floor
        if ahead and travel == direction:
            return -7.0
        if ahead and travel != direction:
            return 3.0
        if not ahead and travel == direction:
            return 6.0
        return 10.0

    def _load_cost(self, view):
        if view.load >= self.capacity:
            return 18.0
        ratio = view.load / float(self.capacity)
        return 10.0 * ratio * ratio

    def rank(self, tick, calls, car, view, runtime, demand, standby):
        scored = []
        for call in calls:
            value = self.score(tick, call, car, view, runtime, demand, standby)
            scored.append((value, call))
        scored.sort(
            key=lambda item: (
                item[0],
                0 if item[1].vip else 1,
                item[1].first_seen,
                item[1].floor,
                item[1].direction,
            )
        )
        return scored

    def hall_stop_allowed(self, view, runtime):
        if runtime.under_maintenance:
            return False
        if runtime.mode == CarMode.RECOVERING:
            return False
        headroom = self.capacity - view.load
        # Hall stops follow the load-cell full flag; each boarding is still guarded.
        return headroom > 0

    def has_board_headroom(self, view):
        return self.capacity - view.load >= self.max_board_weight

    def express_for_vip(self, runtime, mode=None):
        mode = self.mode if mode is None else mode
        # Peak downward interfloor trips use the shared-route profile.
        if mode == UPPEAK and runtime.direction == DOWN and len(runtime.destinations) == len(runtime.vip_destinations):
            return False
        return bool(runtime.vip_destinations)

    def service_indicator(
        self,
        floor,
        travel_direction,
        car_has_stop,
        hall_call,
        view,
        runtime,
        express=False,
    ):
        if runtime.under_maintenance or runtime.mode == CarMode.RECOVERING:
            return OUT
        if express:
            return OUT
        if car_has_stop:
            if hall_call is not None and self.hall_stop_allowed(view, runtime):
                if travel_direction != NONE:
                    return travel_direction
                return hall_call.direction
            return OUT
        if hall_call is None:
            return OUT
        return hall_call.direction

    def summary(self):
        return {
            'mode': self.mode,
            'capacity': self.capacity,
            'max_board_weight': self.max_board_weight,
            'score_samples': len(self.last_scores),
        }
