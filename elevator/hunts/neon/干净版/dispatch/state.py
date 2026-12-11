# -*- coding: utf-8 -*-
"""Core state records for hall requests and individual elevator cabins."""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Dict, Optional, Set, Tuple

from .specs import LOBBY_FLOOR, NONE, ST_IDLE

ReqKey = Tuple[int, str]


@dataclass
class HallRequest:
    floor: int
    direction: str
    first_t: int
    last_t: int
    vip: bool = False
    press_count: int = 1
    queue_est: int = 1
    spill_count: int = 0
    owner: Optional[int] = None
    assigned_t: int = -1

    @property
    def key(self) -> ReqKey:
        return (self.floor, self.direction)

    def wait_time(self, now: int) -> int:
        return max(0, now - self.first_t)


@dataclass
class CabinState:
    idx: int
    label: str
    floor: int = LOBBY_FLOOR
    state: str = ST_IDLE
    moving: int = 0
    load: int = 0
    count: int = 0
    indicator: str = NONE
    door_ticks: int = 0

    # Motion timing observation
    last_tick: int = -1
    state_enter_t: int = 0
    floor_enter_t: int = 0
    idle_enter_t: int = 0
    prev_count: int = 0
    prev_load: int = 0

    # Scheduling state
    heading: str = NONE
    in_maint: bool = False
    confirmed_stops: Dict[int, int] = field(default_factory=dict)  # floor -> est unloading kg
    confirmed_riders: Dict[int, int] = field(default_factory=dict)  # floor -> rider count
    unconfirmed_stops: Set[int] = field(default_factory=set)
    vip_stops: Set[int] = field(default_factory=set)
    vip_pickup: Optional[ReqKey] = None
    hall_orders: Set[ReqKey] = field(default_factory=set)
    standby_floor: Optional[int] = None
    lobby_express: bool = False

    # Active door observation (for ghost hall detection / telemetry)
    door_floor: Optional[int] = None
    door_light: str = NONE
    door_start_t: int = -1
    door_had_hall: bool = False
    door_boarded: int = 0
    door_alighted: int = 0
    door_last_board_t: int = -1

    def sync_snapshot(self, now: int, view) -> None:
        if self.last_tick >= 0:
            dc = view.count - self.count
            if dc > 0:
                self.door_boarded += dc
                self.door_last_board_t = now
            elif dc < 0:
                self.door_alighted += -dc
        if view.floor != self.floor:
            self.floor_enter_t = now
        if view.state != self.state:
            self.state_enter_t = now
            if view.state == ST_IDLE:
                self.idle_enter_t = now
        self.prev_count = self.count
        self.prev_load = self.load
        self.floor = view.floor
        self.state = view.state
        self.moving = view.moving
        self.load = view.load
        self.count = view.count
        self.indicator = view.indicator
        self.door_ticks = view.door_ticks
        self.last_tick = now

    def active_car_stops(self) -> Set[int]:
        """Confirmed stops; fall back to unconfirmed only if riders exist without confirmed stops."""
        if self.confirmed_stops or self.vip_stops:
            return set(self.confirmed_stops.keys()) | set(self.vip_stops)
        if self.count > 0:
            return set(self.unconfirmed_stops)
        return set()

    def clear_empty_cabin(self) -> None:
        if self.count == 0:
            self.confirmed_stops.clear()
            self.confirmed_riders.clear()
            self.unconfirmed_stops.clear()
            self.vip_stops.clear()

    def clear_stop(self, floor: int) -> None:
        self.confirmed_stops.pop(floor, None)
        self.confirmed_riders.pop(floor, None)
        self.unconfirmed_stops.discard(floor)
        self.vip_stops.discard(floor)

    def has_vip_onboard(self) -> bool:
        return bool(self.vip_stops)

    def has_any_work(self) -> bool:
        return bool(
            self.vip_stops
            or self.vip_pickup is not None
            or self.active_car_stops()
            or self.hall_orders
        )
