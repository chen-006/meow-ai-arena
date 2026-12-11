# -*- coding: utf-8 -*-
"""电梯报修（Maintenance）与安全清客生命周期管理模块。

管理每部电梯在 ACTIVE / DRAINING / PARKED_OUT 三态间的迁移：
- 收到报修指令后立即停止揽新客，仅服务轿内既有乘客；
- 清客途中所有停靠均点亮 OUT 停止服务灯，阻止厅外乘客登梯；
- 轿厢完全清空后进入停泊态，直至收到修复通知重新投入群控。
"""
from __future__ import annotations

from typing import Dict, List, Optional, Tuple

from .constants import (
    DIR_DOWN,
    DIR_NONE,
    DIR_UP,
    IND_OUT,
    LOBBY_FLOOR,
    MaintStage,
    NUM_FLOORS,
    STATE_IDLE,
)
from .models import CarState


class MaintenanceManager:
    """报修清客协调器。"""

    def __init__(self) -> None:
        self._maint_records: Dict[int, List[Tuple[int, Optional[int]]]] = {0: [], 1: [], 2: []}

    def on_maintenance(self, tick: int, car: CarState, on: bool, view) -> None:
        """处理报修开启或修复恢复事件。"""
        if on:
            car.maint_since = tick
            car.maint_history_count += 1
            car.park_target = None
            car.assigned_halls.clear()
            self._maint_records[car.index].append((tick, None))
            if view.count > 0 or car.has_car_stops:
                car.maint_stage = MaintStage.DRAINING
            else:
                car.maint_stage = MaintStage.PARKED_OUT
                car.service_dir = DIR_NONE
        else:
            car.maint_stage = MaintStage.ACTIVE
            car.maint_since = None
            recs = self._maint_records[car.index]
            if recs and recs[-1][1] is None:
                recs[-1] = (recs[-1][0], tick)

    def sync_drain_state(self, tick: int, car: CarState, view) -> None:
        """每秒巡检清客进度，乘客全部下车后切换至停泊退出状态。"""
        if car.maint_stage == MaintStage.ACTIVE:
            return
        if view.count == 0 and view.state == STATE_IDLE:
            car.clear_empty_cabin_state()
            car.maint_stage = MaintStage.PARKED_OUT
            car.service_dir = DIR_NONE
        elif view.count > 0 and car.maint_stage == MaintStage.PARKED_OUT:
            # 容错：若报修切换瞬间仍有在梯乘客，回切至 DRAINING 确保送达
            car.maint_stage = MaintStage.DRAINING

    def is_under_maintenance(self, car: CarState) -> bool:
        """轿厢是否处于报修状态（含清客中与已停泊）。"""
        return car.maint_stage != MaintStage.ACTIVE

    def is_out_of_service(self, car: CarState) -> bool:
        """轿厢是否已完全退出服务（完成清客并进入停泊态）。"""
        return car.maint_stage == MaintStage.PARKED_OUT

    def is_draining(self, car: CarState) -> bool:
        return car.maint_stage == MaintStage.DRAINING

    def decide_at_floor(self, tick: int, car: CarState, view):
        """清客阶段的行驶到达决策：仅停靠轿内目的层，且一律使用 OUT 指示灯。"""
        floor = view.floor
        moving_dir = DIR_UP if view.moving > 0 else DIR_DOWN

        # 若轿内仍有 VIP 乘客，优先直达其楼层，再清运普通乘客
        target_stops = set(car.vip_floors) if car.has_vip_riders else set(car.car_calls.keys())

        if floor in target_stops:
            car.service_dir = moving_dir
            return ('STOP', floor, IND_OUT)

        has_ahead = self._has_stop_ahead(target_stops, floor, moving_dir)
        next_floor = floor + (1 if moving_dir == DIR_UP else -1)
        if has_ahead and LOBBY_FLOOR <= next_floor <= NUM_FLOORS:
            return 'CONTINUE'
        return 'HALT'

    def decide_when_idle(self, tick: int, car: CarState, view):
        """报修状态下停稳关门后的动作决策。"""
        floor = view.floor
        if view.count == 0 and not car.has_car_stops:
            car.maint_stage = MaintStage.PARKED_OUT
            car.service_dir = DIR_NONE
            return 'WAIT'

        target_stops = set(car.vip_floors) if car.has_vip_riders else set(car.car_calls.keys())
        if not target_stops:
            # 轿内仍有人但暂无登记楼层（等待乘客 60s 重按）
            return 'WAIT'

        if floor in target_stops:
            return ('OPEN', floor, IND_OUT)

        # 优先沿既有方向继续清客，减少急停折返
        if car.service_dir == DIR_UP and any(f > floor for f in target_stops) and floor < NUM_FLOORS:
            return DIR_UP
        if car.service_dir == DIR_DOWN and any(f < floor for f in target_stops) and floor > LOBBY_FLOOR:
            return DIR_DOWN

        nearest = min(target_stops, key=lambda f: (abs(f - floor), f))
        if nearest > floor and floor < NUM_FLOORS:
            car.service_dir = DIR_UP
            return DIR_UP
        if nearest < floor and floor > LOBBY_FLOOR:
            car.service_dir = DIR_DOWN
            return DIR_DOWN
        return 'WAIT'

    @staticmethod
    def _has_stop_ahead(stops: set, floor: int, direction: str) -> bool:
        if direction == DIR_UP:
            return any(f > floor for f in stops)
        if direction == DIR_DOWN:
            return any(f < floor for f in stops)
        return False

    def active_car_count(self, cars: List[CarState]) -> int:
        return sum(1 for c in cars if c.maint_stage == MaintStage.ACTIVE)

    def total_maint_events(self, car_idx: int) -> int:
        return len(self._maint_records.get(car_idx, ()))
