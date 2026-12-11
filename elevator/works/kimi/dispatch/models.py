# -*- coding: utf-8 -*-
"""调度域对象；只保存从公开接口能够观测到的信息。"""

from dataclasses import dataclass, field
from typing import Dict, Optional, Set, Tuple

from dispatch.constants import IDLE, NONE


@dataclass
class HallCall:
    floor: int
    direction: str
    created: int
    last_press: int
    vip: bool = False
    assigned: int = -1
    assigned_at: int = -1
    revisions: int = 0
    served_by: int = -1

    @property
    def key(self) -> Tuple[int, str]:
        return self.floor, self.direction

    def age(self, now: int) -> int:
        return max(0, now - self.created)

    def press(self, now: int, vip: bool) -> None:
        self.last_press = now
        if vip:
            self.vip = True

    def assign(self, car: int, now: int) -> bool:
        if self.assigned == car:
            return False
        self.assigned = car
        self.assigned_at = now
        self.revisions += 1
        return True

    def release(self) -> None:
        self.assigned = -1
        self.assigned_at = -1


@dataclass
class CarMemory:
    index: int
    car_stops: Set[int] = field(default_factory=set)
    vip_stops: Set[int] = field(default_factory=set)
    direction: str = NONE
    maintenance: bool = False
    maintenance_since: Optional[int] = None
    park_target: Optional[int] = None
    last_floor: int = 1
    last_count: int = 0
    last_load: int = 0
    last_state: str = IDLE
    idle_since: int = 0
    last_stop_tick: int = -1000
    last_stop_floor: int = 0
    last_indicator: str = NONE
    completed_trips: int = 0
    observed_boards: int = 0
    observed_alights: int = 0
    door_releases: int = 0

    def observe(self, now: int, view) -> None:
        if view.count > self.last_count:
            self.observed_boards += view.count - self.last_count
        elif view.count < self.last_count:
            self.observed_alights += self.last_count - view.count
            self.completed_trips += self.last_count - view.count
        if view.state == IDLE and self.last_state != IDLE:
            self.idle_since = now
        elif view.state != IDLE:
            self.idle_since = now
        self.last_floor = view.floor
        self.last_count = view.count
        self.last_load = view.load
        self.last_state = view.state

    def set_maintenance(self, now: int, enabled: bool) -> None:
        self.maintenance = enabled
        self.maintenance_since = now if enabled else None
        if not enabled:
            self.direction = NONE

    def note_stop(self, now: int, floor: int, indicator: str) -> None:
        self.last_stop_tick = now
        self.last_stop_floor = floor
        self.last_indicator = indicator
        if indicator in ('UP', 'DOWN'):
            self.direction = indicator

    def note_close(self) -> None:
        self.door_releases += 1

    def clear_stop(self, floor: int) -> None:
        self.car_stops.discard(floor)
        self.vip_stops.discard(floor)

    def has_vip_work(self) -> bool:
        return bool(self.vip_stops)

    def onboard_targets(self, vip_first: bool = True) -> Set[int]:
        if vip_first and self.vip_stops:
            return set(self.vip_stops)
        return set(self.car_stops)


@dataclass(frozen=True)
class TrafficSnapshot:
    now: int
    mode: str
    lobby_up: int
    lobby_down: int
    upper_down: int
    vip_calls: int
    recent_calls: int
    hot_floor: int
    hot_floor_calls: int
    up_ratio: float


@dataclass(frozen=True)
class AssignmentScore:
    car: int
    total: float
    travel: float
    interruption: float
    balance: float
    priority: float

    def explain(self) -> str:
        return '%s: %.1f (路程 %.1f 停靠 %.1f 均衡 %.1f 优先 %.1f)' % (
            'ABC'[self.car], self.total, self.travel, self.interruption,
            self.balance, self.priority)


@dataclass
class StopPlan:
    floor: int
    indicator: str
    reason: str
    vip: bool = False


@dataclass
class CarTelemetry:
    index: int
    last_message: str = ''
    last_change: int = -1
    stops: int = 0
    commands: Dict[str, int] = field(default_factory=dict)

    def command(self, name: str) -> None:
        self.commands[name] = self.commands.get(name, 0) + 1
