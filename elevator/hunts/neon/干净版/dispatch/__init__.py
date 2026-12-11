# -*- coding: utf-8 -*-
"""Clean, deterministic 3-car elevator group controller for a 20-floor office tower."""
from __future__ import annotations

from typing import List

from .actuator import CarActuator
from .demand import DemandTracker
from .panel import format_display
from .planner import DispatchPlanner
from .specs import (
    CAR_LABELS,
    CAR_TOTAL,
    DOOR_ACTIVE,
    EXEC_FLOOR,
    ST_OPEN,
    in_bounds,
)
from .state import CabinState


class Controller:
    """Public simulator interface implementation."""

    def __init__(self) -> None:
        self.cars: List[CabinState] = [
            CabinState(idx=i, label=CAR_LABELS[i]) for i in range(CAR_TOTAL)
        ]
        self.demand = DemandTracker()
        self.planner = DispatchPlanner(self.demand)
        self.actuator = CarActuator(self.planner, self.demand)
        self._tick_now: int = -1

    def _sync_all(self, now: int, views) -> None:
        for i, v in enumerate(views):
            self.cars[i].sync_snapshot(now, v)

    # ---------- Simulator Event Callbacks ----------

    def on_start(self, views) -> None:
        self._tick_now = -1
        self._sync_all(0, views)

    def on_hall_call(self, t: int, floor: int, direction: str, vip: bool, views) -> None:
        is_closing_edge = (self._tick_now == t)
        self._sync_all(t, views)
        if not in_bounds(floor):
            return
        req = self.planner.register(t, floor, direction, vip, is_closing_edge=is_closing_edge)
        if req is None:
            return
        self.demand.record_hall(t, floor, direction)
        self.planner.rebalance(t, self.cars, views)

    def on_car_call(self, t: int, car: int, floor: int, vip: bool, views) -> None:
        if not (0 <= car < CAR_TOTAL) or not in_bounds(floor):
            return
        cs = self.cars[car]
        v = views[car]

        # Detect genuine boarding call: occurs during step_car (after on_tick(t)) with count increase
        is_boarding = (self._tick_now == t and v.state == ST_OPEN and v.count > cs.count)
        added_kg = max(0, v.load - cs.load) if is_boarding else 0

        self._sync_all(t, views)

        # 20F Boss Floor hard gate: reject non-VIP unless an existing VIP is already bound for 20F
        if floor == EXEC_FLOOR and not vip:
            if EXEC_FLOOR not in cs.vip_stops:
                return

        # Ignore duplicate/repress button for the floor whose doors are already active
        if floor == v.floor and v.state in DOOR_ACTIVE:
            return

        if is_boarding:
            self.demand.record_boarding(t, v.floor, floor)
            cs.confirmed_stops[floor] = cs.confirmed_stops.get(floor, 0) + added_kg
            cs.confirmed_riders[floor] = cs.confirmed_riders.get(floor, 0) + 1
        elif vip:
            cs.confirmed_stops.setdefault(floor, cs.confirmed_stops.get(floor, 0))
            cs.confirmed_riders.setdefault(floor, max(1, cs.confirmed_riders.get(floor, 0)))
        else:
            # Unconfirmed mid-flight CARBTN (prank or 60s repress of an existing stop)
            if floor not in cs.confirmed_stops:
                cs.unconfirmed_stops.add(floor)

        if vip:
            cs.vip_stops.add(floor)
            cs.standby_floor = None
            # Immediately release ordinary hall orders when VIP boards (even via already-open door!)
            self.planner.release_car(cs, include_vip=True)
            self.planner.rebalance(t, self.cars, views)

    def on_maintenance(self, t: int, car: int, on: bool, views) -> None:
        self._sync_all(t, views)
        if not (0 <= car < CAR_TOTAL):
            return
        cs = self.cars[car]
        cs.in_maint = bool(on)
        cs.standby_floor = None
        if cs.in_maint:
            self.planner.release_car(cs, include_vip=True)
        self.planner.rebalance(t, self.cars, views)

    def on_mode(self, t: int, mode: str, views) -> None:
        self._sync_all(t, views)
        self.demand.set_mode(t, mode)
        for c in self.cars:
            c.standby_floor = None
        self.planner.rebalance(t, self.cars, views)

    def on_tick(self, t: int, views) -> None:
        self._tick_now = t
        self._sync_all(t, views)
        for c in self.cars:
            if c.count == 0 and c.state in ('IDLE', 'MOVING'):
                c.clear_empty_cabin()
        self.demand.tick(t)
        self.planner.rebalance(t, self.cars, views)
        self.demand.assign_standby(t, self.cars, has_pending_calls=(self.planner.active_count() > 0))

    # ---------- Decision Callbacks ----------

    def at_floor(self, t: int, car: int, view):
        cs = self.cars[car]
        cs.sync_snapshot(t, view)
        return self.actuator.at_floor(t, cs, view, self.cars)

    def when_idle(self, t: int, car: int, view):
        cs = self.cars[car]
        cs.sync_snapshot(t, view)
        return self.actuator.when_idle(t, cs, view, self.cars)

    def door_open(self, t: int, car: int, view):
        cs = self.cars[car]
        cs.sync_snapshot(t, view)
        return self.actuator.door_open(t, cs, view, self.cars)

    def display(self, t: int, car: int, view) -> str:
        cs = self.cars[car]
        cs.sync_snapshot(t, view)
        return format_display(cs, view, self.demand.mode)


__all__ = ['Controller']
