# -*- coding: utf-8 -*-
"""运行安全监测：检修可用性、门周期和载重趋势。"""

from dataclasses import dataclass, field
from typing import Dict, List, Optional

from dispatch.constants import (CLOSING, FULL_KG, IDLE, MOVING, OPEN, OPENING)


@dataclass
class DoorCycle:
    floor: int
    started: int
    indicator: str
    initial_count: int
    initial_load: int
    closed: Optional[int] = None
    minimum_count: int = 0
    maximum_load: int = 0

    def observe(self, view):
        self.minimum_count = min(self.minimum_count, view.count)
        self.maximum_load = max(self.maximum_load, view.load)

    @property
    def alighted(self):
        return self.initial_count - self.minimum_count


@dataclass
class CarHealth:
    accepting: bool = True
    maintenance_transitions: int = 0
    full_ticks: int = 0
    moving_ticks: int = 0
    idle_ticks: int = 0
    maximum_load: int = 0
    maximum_passengers: int = 0
    completed_doors: int = 0
    empty_doors: int = 0
    current_door: Optional[DoorCycle] = None
    last_state: str = IDLE
    last_count: int = 0
    last_load: int = 0

    def observe(self, now, view, maintenance):
        self.accepting = not maintenance and view.load < FULL_KG
        self.maximum_load = max(self.maximum_load, view.load)
        self.maximum_passengers = max(self.maximum_passengers, view.count)
        if view.load >= FULL_KG:
            self.full_ticks += 1
        if view.state == MOVING:
            self.moving_ticks += 1
        elif view.state == IDLE:
            self.idle_ticks += 1
        if self.current_door is not None:
            self.current_door.observe(view)
        if view.state == CLOSING and self.last_state == OPEN:
            self.close_door(now)
        self.last_state = view.state
        self.last_count = view.count
        self.last_load = view.load

    def begin_door(self, now, floor, indicator, view):
        self.current_door = DoorCycle(
            floor=floor,
            started=now,
            indicator=indicator,
            initial_count=view.count,
            initial_load=view.load,
            minimum_count=view.count,
            maximum_load=view.load,
        )

    def close_door(self, now):
        if self.current_door is None:
            return
        cycle = self.current_door
        cycle.closed = now
        self.completed_doors += 1
        if cycle.initial_count == cycle.minimum_count and cycle.maximum_load == cycle.initial_load:
            self.empty_doors += 1
        self.current_door = None

    def note_maintenance(self, enabled):
        self.maintenance_transitions += 1
        if enabled:
            self.accepting = False


class SafetyMonitor:
    """每 tick 更新一次；派梯前可直接查询是否允许接受新乘客。"""

    def __init__(self):
        self.cars = [CarHealth() for _ in range(3)]
        self.last_tick = -1
        self.observations = 0

    def reset(self, views):
        self.cars = [CarHealth() for _ in range(3)]
        self.last_tick = -1
        self.observations = 0
        for index, view in enumerate(views):
            self.cars[index].last_state = view.state
            self.cars[index].last_count = view.count
            self.cars[index].last_load = view.load

    def observe(self, now, views, memories):
        self.last_tick = now
        self.observations += 1
        for index, view in enumerate(views):
            self.cars[index].observe(now, view, memories[index].maintenance)

    def accepts_new(self, car, view, memory):
        if not 0 <= car < len(self.cars):
            return False
        health = self.cars[car]
        return health.accepting and not memory.maintenance and view.load < FULL_KG

    def note_maintenance(self, car, enabled):
        if 0 <= car < len(self.cars):
            self.cars[car].note_maintenance(enabled)

    def note_stop(self, now, car, floor, indicator, view):
        if 0 <= car < len(self.cars):
            self.cars[car].begin_door(now, floor, indicator, view)

    def note_close(self, now, car):
        if 0 <= car < len(self.cars):
            self.cars[car].close_door(now)

    def full_ratio(self, car):
        health = self.cars[car]
        ticks = health.full_ticks + health.moving_ticks + health.idle_ticks
        return health.full_ticks / ticks if ticks else 0.0

    def door_efficiency(self, car):
        health = self.cars[car]
        if not health.completed_doors:
            return 1.0
        useful = health.completed_doors - health.empty_doors
        return useful / health.completed_doors

    def availability_mask(self):
        return tuple(health.accepting for health in self.cars)

    def load_headroom(self, car, view):
        return max(0, 1000 - view.load)

    def status_code(self, car, view, memory):
        if memory.maintenance:
            return 'M' if view.count == 0 else 'M-DRAIN'
        if view.load >= FULL_KG:
            return 'FULL'
        if not self.cars[car].accepting:
            return 'HOLD'
        return 'READY'
