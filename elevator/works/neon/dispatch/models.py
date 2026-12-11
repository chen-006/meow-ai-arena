# -*- coding: utf-8 -*-
"""领域状态模型定义。

封装厅外呼叫、轿内选层、VIP 任务、轿厢运行态、客流画像与分区边界等
结构化状态对象，作为各策略模块之间交互的统一数据契约。
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Dict, List, Optional, Set, Tuple

from .constants import (
    DEFAULT_RIDER_KG,
    DIR_NONE,
    LOBBY_FLOOR,
    MaintStage,
    PriorityTier,
    STATE_IDLE,
    TrafficRegime,
    VipStage,
)

HallKey = Tuple[int, str]


@dataclass
class HallCall:
    """单条活跃厅外呼叫记录。"""
    floor: int
    direction: str
    first_seen: int
    last_seen: int
    vip: bool = False
    press_count: int = 1
    assigned_car: Optional[int] = None
    assigned_at: int = -1
    locked: bool = False
    tier: PriorityTier = PriorityTier.STANDARD

    @property
    def key(self) -> HallKey:
        return (self.floor, self.direction)

    def age(self, now: int) -> int:
        return max(0, now - self.first_seen)


@dataclass
class CarCall:
    """轿内单个目的楼层登记记录。"""
    floor: int
    first_seen: int
    last_seen: int
    vip: bool = False
    press_count: int = 1
    confirmed_boarding: bool = False
    deferred_for_vip: bool = False


@dataclass
class VipMission:
    """高管专梯调度任务。"""
    mission_id: int
    pickup_floor: int
    pickup_dir: str
    created_at: int
    assigned_car: Optional[int] = None
    stage: VipStage = VipStage.PENDING
    boarded_at: Optional[int] = None
    target_floors: Set[int] = field(default_factory=set)

    @property
    def pickup_key(self) -> HallKey:
        return (self.pickup_floor, self.pickup_dir)


@dataclass
class StopRecord:
    """单次停靠开门周期内的上下客观测上下文。"""
    floor: int
    indicator: str
    opened_at: int
    open_count: int
    open_load: int
    had_car_stop: bool
    had_hall_stop: bool
    had_vip_stop: bool


@dataclass
class ZoneBand:
    """电梯待机与服务分区定义。"""
    zone_id: int
    low_floor: int
    high_floor: int
    home_floor: int
    weight_share: float = 1.0

    def contains(self, floor: int) -> bool:
        return self.low_floor <= floor <= self.high_floor


@dataclass
class TrafficProfile:
    """实时大楼交通画像快照。"""
    tick: int = 0
    explicit_mode: str = 'NORMAL'
    regime: TrafficRegime = TrafficRegime.IDLE
    calls_per_min: float = 0.0
    lobby_up_ratio: float = 0.0
    down_ratio: float = 0.0
    interfloor_ratio: float = 0.0
    lobby_pressure: float = 0.0
    upper_pressure: float = 0.0
    avg_active_load_ratio: float = 0.0
    floor_weights: Dict[int, float] = field(default_factory=dict)


@dataclass
class CarState:
    """单部电梯的完整内部调度状态镜像。"""
    index: int
    name: str
    floor: int = LOBBY_FLOOR
    moving: int = 0
    state: str = STATE_IDLE
    load: int = 0
    count: int = 0
    indicator: str = DIR_NONE
    door_ticks: int = 0

    # 服务方向与停靠集合
    service_dir: str = DIR_NONE
    car_calls: Dict[int, CarCall] = field(default_factory=dict)
    vip_floors: Set[int] = field(default_factory=set)
    assigned_halls: Set[HallKey] = field(default_factory=set)

    # 报修状态
    maint_stage: MaintStage = MaintStage.ACTIVE
    maint_since: Optional[int] = None
    maint_history_count: int = 0

    # 分区与待机停泊
    zone_id: int = 0
    park_target: Optional[int] = None
    idle_since: int = 0
    last_park_move_at: int = -100
    is_lobby_feeder: bool = False

    # 载重与预测缓存
    observed_load: int = 0
    observed_count: int = 0
    avg_rider_kg: float = DEFAULT_RIDER_KG
    projected_load: Dict[int, float] = field(default_factory=dict)
    projection_dir: str = DIR_NONE

    # 停靠追踪
    active_stop: Optional[StopRecord] = None
    last_stop_floor: int = LOBBY_FLOOR
    last_stop_tick: int = -1
    total_stops: int = 0
    last_sync_tick: int = -1

    def sync_view(self, tick: int, view) -> None:
        """从引擎只读快照 CarView 同步物理观测值。"""
        prev_state = self.state
        self.floor = view.floor
        self.moving = view.moving
        self.state = view.state
        self.load = view.load
        self.count = view.count
        self.indicator = view.indicator
        self.door_ticks = view.door_ticks
        self.last_sync_tick = tick
        if self.state == STATE_IDLE and prev_state != STATE_IDLE:
            self.idle_since = tick

    @property
    def is_maint_active(self) -> bool:
        return self.maint_stage != MaintStage.ACTIVE

    @property
    def is_out_of_service(self) -> bool:
        return self.maint_stage == MaintStage.PARKED_OUT

    @property
    def has_car_stops(self) -> bool:
        return bool(self.car_calls)

    @property
    def has_vip_riders(self) -> bool:
        return bool(self.vip_floors)

    def sorted_car_floors(self) -> List[int]:
        return sorted(self.car_calls.keys())

    def sorted_vip_floors(self) -> List[int]:
        return sorted(self.vip_floors)

    def sorted_assigned_halls(self) -> List[HallKey]:
        return sorted(self.assigned_halls)

    def clear_empty_cabin_state(self) -> None:
        """当确认轿厢完全为空且门已关闭时，清理残留的虚拟选层与预测缓存。"""
        if self.count == 0:
            self.car_calls.clear()
            self.vip_floors.clear()
            self.projected_load.clear()
            self.projection_dir = DIR_NONE
            self.observed_load = 0
            self.observed_count = 0
