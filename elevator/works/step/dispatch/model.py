# -*- coding: utf-8 -*-
"""Shared domain model for the building group controller.

The controller only consumes the public CarView snapshots.  The structures in
this module are therefore deliberately small: they describe what the
controller has learned from buttons, doors and load cells, not the simulator's
private passenger list.
"""
from collections import deque
from dataclasses import dataclass, field
from enum import Enum


FLOORS = 20
LOBBY = 1
BOSS_FLOOR = 20
CAR_COUNT = 3
CAPACITY_KG = 1000
FULL_LOAD_KG = 800
MAX_PASSENGER_KG = 120
MOVE_SECONDS = 2
DOOR_SECONDS = 2
REPRESS_SECONDS = 60
STALL_SECONDS = 600

UP = 'UP'
DOWN = 'DOWN'
NONE = 'NONE'
OUT = 'OUT'

IDLE = 'IDLE'
MOVING = 'MOVING'
OPENING = 'OPENING'
OPEN = 'OPEN'
CLOSING = 'CLOSING'

NORMAL = 'NORMAL'
UPPEAK = 'UPPEAK'


def other_direction(direction):
    if direction == UP:
        return DOWN
    if direction == DOWN:
        return UP
    return NONE


def direction_between(src, dst):
    if dst > src:
        return UP
    if dst < src:
        return DOWN
    return NONE


def clamp_floor(floor):
    return max(LOBBY, min(BOSS_FLOOR, int(floor)))


class CarMode(str, Enum):
    AVAILABLE = 'available'
    MAINTENANCE = 'maintenance'
    RECOVERING = 'recovering'


@dataclass
class HallCall:
    """One latched hall call, including repeated presses."""

    floor: int
    direction: str
    first_seen: int
    last_seen: int
    presses: int = 1
    vip: bool = False
    served_by: str = ''
    last_served_attempt: int = -1000

    @property
    def key(self):
        return (self.floor, self.direction)

    @property
    def age(self):
        return max(0, self.last_seen - self.first_seen)

    def touch(self, tick, vip=False):
        self.last_seen = tick
        self.presses += 1
        self.vip = self.vip or vip

    def as_dict(self):
        return {
            'floor': self.floor,
            'direction': self.direction,
            'first_seen': self.first_seen,
            'last_seen': self.last_seen,
            'presses': self.presses,
            'vip': self.vip,
            'served_by': self.served_by,
        }


@dataclass
class CarRuntime:
    """Controller-side knowledge and route state for one car."""

    index: int
    name: str
    direction: str = NONE
    target: object = None
    destinations: set = field(default_factory=set)
    vip_destinations: set = field(default_factory=set)
    mode: CarMode = CarMode.AVAILABLE
    maintenance_since: object = None
    available_at: int = 0
    last_floor: int = LOBBY
    last_progress_tick: int = 0
    idle_since: int = 0
    completed_trips: int = 0
    door_cycles: int = 0
    rejected_stops: int = 0
    last_load: int = 0
    last_count: int = 0
    last_indicator: str = NONE
    last_state: str = IDLE
    door_was_open: bool = False
    service_started_load: int = 0
    service_started_count: int = 0
    service_had_alight: bool = False
    service_had_board: bool = False
    stop_history: deque = field(default_factory=lambda: deque(maxlen=48))
    destination_history: deque = field(default_factory=lambda: deque(maxlen=48))

    @property
    def available(self):
        return self.mode == CarMode.AVAILABLE

    @property
    def under_maintenance(self):
        return self.mode == CarMode.MAINTENANCE

    @property
    def has_vip(self):
        return bool(self.vip_destinations)

    def note_stop(self, tick, floor, reason):
        self.stop_history.append((tick, floor, reason))
        self.last_progress_tick = tick

    def note_destination(self, tick, floor, vip):
        self.destination_history.append((tick, floor, bool(vip)))

    def clear_floor(self, floor):
        self.destinations.discard(floor)
        self.vip_destinations.discard(floor)

    def nearest_in_direction(self, floor, direction):
        if direction == UP:
            candidates = [f for f in self.destinations if f > floor]
            return min(candidates) if candidates else None
        if direction == DOWN:
            candidates = [f for f in self.destinations if f < floor]
            return max(candidates) if candidates else None
        if not self.destinations:
            return None
        return min(self.destinations, key=lambda f: (abs(f - floor), f))


@dataclass
class TransferSample:
    tick: int
    car: int
    floor: int
    count_delta: int
    load_delta: int


@dataclass
class DemandBucket:
    floor: int
    direction: str
    short_rate: float = 0.0
    long_rate: float = 0.0
    total: int = 0
    vip_total: int = 0
    last_tick: int = 0

    def observe(self, tick, vip=False, short_decay=0.82, long_decay=0.97):
        self.total += 1
        self.vip_total += 1 if vip else 0
        self.last_tick = tick
        self.short_rate = self.short_rate * short_decay + 1.0
        self.long_rate = self.long_rate * long_decay + 1.0


@dataclass
class ControllerReport:
    tick: int
    mode: str
    pending_calls: int
    pending_vip_calls: int
    active_cars: int
    maintenance_cars: int
    total_boardings: int
    total_alightings: int
    estimated_wait: float
    notes: tuple = ()

    def as_dict(self):
        return {
            'tick': self.tick,
            'mode': self.mode,
            'pending_calls': self.pending_calls,
            'pending_vip_calls': self.pending_vip_calls,
            'active_cars': self.active_cars,
            'maintenance_cars': self.maintenance_cars,
            'total_boardings': self.total_boardings,
            'total_alightings': self.total_alightings,
            'estimated_wait': round(self.estimated_wait, 2),
            'notes': list(self.notes),
        }
