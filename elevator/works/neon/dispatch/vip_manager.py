# -*- coding: utf-8 -*-
"""高管（VIP）专梯调度与 20 层门禁访问控制模块。

核心职责：
1. 20 层门禁安全校验：严格拦截未刷卡（vip=False）的 20 层厅外与轿内呼叫；
2. 专梯派单状态机：管理 PENDING -> DISPATCHED -> BOARDING -> EXPRESS 全周期；
3. 直达护航策略：VIP 登梯进入 EXPRESS 后屏蔽沿途普通停靠与非 VIP 选层，
   优先直达高管目的层，待全部高管下梯后再恢复服务同乘普通乘客。
"""
from __future__ import annotations

from collections import deque
from typing import Deque, Dict, List, Optional, Set, Tuple

from .constants import (
    DIR_DOWN,
    DIR_NONE,
    DIR_UP,
    EXEC_FLOOR,
    FULL_LOAD_KG,
    IND_OUT,
    LOBBY_FLOOR,
    NUM_FLOORS,
    STATE_IDLE,
    STATE_OPEN,
    STATE_OPENING,
    VipStage,
)
from .models import CarState, HallKey, VipMission


class VipCoordinator:
    """高管专梯与 20 层访问协调器。"""

    def __init__(self) -> None:
        self._next_mission_id: int = 1
        self.car_missions: Dict[int, VipMission] = {}
        self.pending_missions: Deque[VipMission] = deque()
        self.rejected_gate_attempts: int = 0
        self.completed_missions: int = 0

    # ---------- 20 层访问门禁 ----------

    def validate_hall_access(self, floor: int, vip: bool) -> bool:
        """校验厅外呼叫权限：20 层仅允许刷卡 VIP 触发。"""
        if floor == EXEC_FLOOR and not vip:
            self.rejected_gate_attempts += 1
            return False
        return True

    def validate_car_access(self, floor: int, vip: bool, car: CarState) -> bool:
        """校验轿内选层权限：20 层仅允许刷卡 VIP 或该轿厢既有合法 VIP 目的层续按。"""
        if floor == EXEC_FLOOR and not vip:
            if EXEC_FLOOR in car.vip_floors:
                # 允许既有 VIP 目标保持有效，但不额外升级权限
                return True
            self.rejected_gate_attempts += 1
            return False
        return True

    # ---------- 任务注册与状态迁移 ----------

    def register_vip_hall_call(
        self,
        tick: int,
        floor: int,
        direction: str,
        cars: List[CarState],
        views,
    ) -> Optional[int]:
        """受理刷卡 VIP 厅外呼叫并立即尝试指派专梯。返回被派梯编号（若有）。"""
        key: HallKey = (floor, direction)
        # 检查是否已有同类在途接驾任务（防止 60s 不耐烦重按重复建单）
        for m in self.car_missions.values():
            if m.stage in (VipStage.DISPATCHED, VipStage.BOARDING) and m.pickup_key == key:
                return m.assigned_car
        for pm in self.pending_missions:
            if pm.pickup_key == key:
                return None

        mission = VipMission(
            mission_id=self._next_mission_id,
            pickup_floor=floor,
            pickup_dir=direction,
            created_at=tick,
            stage=VipStage.PENDING,
        )
        self._next_mission_id += 1
        assigned = self._assign_mission(mission, cars, views)
        if assigned is None:
            self.pending_missions.append(mission)
        return assigned

    def on_vip_car_call(self, tick: int, car: CarState, floor: int) -> None:
        """VIP 在轿内按下目的楼层时登记直达目标并切换 EXPRESS 状态。"""
        car.vip_floors.add(floor)
        mission = self.car_missions.get(car.index)
        if mission is not None:
            mission.stage = VipStage.EXPRESS
            if mission.boarded_at is None:
                mission.boarded_at = tick
            mission.target_floors.add(floor)

    def on_car_stop(
        self,
        tick: int,
        car: CarState,
        floor: int,
        indicator: str,
    ) -> None:
        """轿厢在某层停靠开门时同步该轿厢的 VIP 任务阶段。"""
        mission = self.car_missions.get(car.index)
        if floor in car.vip_floors:
            car.vip_floors.discard(floor)
        if mission is None:
            return

        if mission.stage == VipStage.DISPATCHED and floor == mission.pickup_floor:
            if indicator in (mission.pickup_dir, DIR_NONE):
                mission.stage = VipStage.BOARDING
                return

        if mission.stage == VipStage.EXPRESS:
            mission.target_floors.discard(floor)
            if not mission.target_floors and not car.vip_floors:
                self.completed_missions += 1
                del self.car_missions[car.index]

    def on_door_closed(self, tick: int, car: CarState, view) -> None:
        """关门完成后清理空接驾或已完成但滞留的任务句柄。"""
        mission = self.car_missions.get(car.index)
        if mission is None:
            if view.count == 0:
                car.vip_floors.clear()
            return

        if mission.stage == VipStage.BOARDING:
            if car.vip_floors:
                mission.stage = VipStage.EXPRESS
                mission.boarded_at = tick
                mission.target_floors.update(car.vip_floors)
            else:
                # 接驾开门周期内未检测到 VIP 刷卡选层，结束该次空接驾
                del self.car_missions[car.index]
        elif mission.stage == VipStage.EXPRESS:
            if view.count == 0 or (not car.vip_floors and not mission.target_floors):
                car.vip_floors.clear()
                self.completed_missions += 1
                del self.car_missions[car.index]

    def on_maintenance(self, tick: int, car: CarState, on: bool, cars: List[CarState], views) -> None:
        """轿厢报修时立即撤回未登梯的 VIP 接驾单并改派其他正常梯。"""
        if not on:
            self.dispatch_pending(tick, cars, views)
            return
        mission = self.car_missions.get(car.index)
        if mission is None:
            return
        if mission.stage in (VipStage.DISPATCHED, VipStage.BOARDING) and not car.vip_floors:
            del self.car_missions[car.index]
            mission.assigned_car = None
            mission.stage = VipStage.PENDING
            self.pending_missions.appendleft(mission)
            self.dispatch_pending(tick, cars, views)

    def dispatch_pending(self, tick: int, cars: List[CarState], views) -> List[int]:
        """尝试为排队中的 VIP 任务分配刚刚空闲的可用轿厢。"""
        assigned_cars: List[int] = []
        remaining: Deque[VipMission] = deque()
        while self.pending_missions:
            mission = self.pending_missions.popleft()
            cid = self._assign_mission(mission, cars, views)
            if cid is not None:
                assigned_cars.append(cid)
            else:
                remaining.append(mission)
        self.pending_missions = remaining
        return assigned_cars

    def _assign_mission(
        self,
        mission: VipMission,
        cars: List[CarState],
        views,
    ) -> Optional[int]:
        candidates: List[Tuple[float, int]] = []
        for c in cars:
            if c.is_maint_active:
                continue
            if c.index in self.car_missions:
                continue
            if c.has_vip_riders:
                continue
            v = views[c.index]
            if v.load >= FULL_LOAD_KG:
                continue

            dist = abs(v.floor - mission.pickup_floor)
            score = float(dist * 2)
            # 优先选择空梯与静止梯，避免混乘或中途清客延迟
            if v.count > 0:
                score += 22.0 + v.count * 4.0
            if v.state != STATE_IDLE:
                score += 4.0
            if c.assigned_halls:
                score += 3.0 * len(c.assigned_halls)
            # 若梯正好在同层开门且方向兼容，极高优先
            if v.floor == mission.pickup_floor and v.state in (STATE_OPENING, STATE_OPEN):
                if v.indicator in (DIR_NONE, mission.pickup_dir):
                    score -= 10.0
            candidates.append((score, c.index))

        if not candidates:
            return None
        candidates.sort()
        best_idx = candidates[0][1]
        mission.assigned_car = best_idx
        mission.stage = VipStage.DISPATCHED
        self.car_missions[best_idx] = mission
        cars[best_idx].park_target = None
        return best_idx

    # ---------- 状态查询 ----------

    def get_mission(self, car_idx: int) -> Optional[VipMission]:
        return self.car_missions.get(car_idx)

    def has_mission(self, car_idx: int) -> bool:
        return car_idx in self.car_missions

    def is_car_in_express(self, car_idx: int) -> bool:
        mission = self.car_missions.get(car_idx)
        return mission is not None and mission.stage == VipStage.EXPRESS

    def is_car_dispatched_for_vip(self, car_idx: int) -> bool:
        mission = self.car_missions.get(car_idx)
        return mission is not None and mission.stage in (VipStage.DISPATCHED, VipStage.BOARDING)

    def busy_car_indices(self) -> Set[int]:
        return set(self.car_missions.keys())

    def has_active_vip_pickup_at(self, floor: int, direction: str) -> bool:
        for m in self.car_missions.values():
            if m.stage in (VipStage.DISPATCHED, VipStage.BOARDING):
                if m.pickup_floor == floor and m.pickup_dir == direction:
                    return True
        for pm in self.pending_missions:
            if pm.pickup_floor == floor and pm.pickup_dir == direction:
                return True
        return False

    # ---------- 专梯运动控制决策 ----------

    def decide_at_floor(self, tick: int, car: CarState, view, has_hall_at_floor_dir):
        """VIP 专梯行驶到层决策；非 VIP 专梯或交回普通逻辑时返回 None。"""
        mission = self.car_missions.get(car.index)
        if mission is None:
            return None

        floor = view.floor
        moving_dir = DIR_UP if view.moving > 0 else DIR_DOWN

        if mission.stage == VipStage.EXPRESS:
            targets = mission.target_floors | car.vip_floors
            if floor in targets:
                ind = self._express_stop_indicator(floor, targets, has_hall_at_floor_dir)
                car.service_dir = moving_dir
                return ('STOP', floor, ind)
            ahead = any(f > floor for f in targets) if moving_dir == DIR_UP else any(f < floor for f in targets)
            nxt = floor + (1 if moving_dir == DIR_UP else -1)
            if ahead and LOBBY_FLOOR <= nxt <= NUM_FLOORS:
                return 'CONTINUE'
            return 'HALT'

        if mission.stage == VipStage.DISPATCHED:
            if floor == mission.pickup_floor:
                car.service_dir = mission.pickup_dir
                return ('STOP', floor, mission.pickup_dir)
            want_up = mission.pickup_floor > floor
            same_dir = (want_up and moving_dir == DIR_UP) or ((not want_up) and moving_dir == DIR_DOWN)
            nxt = floor + (1 if moving_dir == DIR_UP else -1)
            if same_dir and LOBBY_FLOOR <= nxt <= NUM_FLOORS:
                return 'CONTINUE'
            return 'HALT'

        return None

    def decide_when_idle(self, tick: int, car: CarState, view, has_hall_at_floor_dir):
        """VIP 专梯空闲起步或就地开门决策；无任务时返回 None。"""
        mission = self.car_missions.get(car.index)
        if mission is None:
            return None

        floor = view.floor

        if mission.stage == VipStage.EXPRESS:
            targets = mission.target_floors | car.vip_floors
            if not targets:
                del self.car_missions[car.index]
                return None
            if floor in targets:
                ind = self._express_stop_indicator(floor, targets, has_hall_at_floor_dir)
                return ('OPEN', floor, ind)
            nearest = min(targets, key=lambda f: (abs(f - floor), f))
            if nearest > floor and floor < NUM_FLOORS:
                car.service_dir = DIR_UP
                return DIR_UP
            if nearest < floor and floor > LOBBY_FLOOR:
                car.service_dir = DIR_DOWN
                return DIR_DOWN
            return 'WAIT'

        if mission.stage in (VipStage.DISPATCHED, VipStage.BOARDING):
            if floor == mission.pickup_floor:
                car.service_dir = mission.pickup_dir
                return ('OPEN', floor, mission.pickup_dir)
            if mission.pickup_floor > floor and floor < NUM_FLOORS:
                car.service_dir = DIR_UP
                return DIR_UP
            if mission.pickup_floor < floor and floor > LOBBY_FLOOR:
                car.service_dir = DIR_DOWN
                return DIR_DOWN
            return 'WAIT'

        return None

    @staticmethod
    def _express_stop_indicator(floor: int, targets: Set[int], has_hall_at_floor_dir) -> str:
        """VIP 下梯停靠时的指示灯：若还有其他 VIP 目标则用 OUT，否则可顺便衔接 20 层下行 VIP 呼叫。"""
        remaining = targets - {floor}
        if remaining:
            return IND_OUT
        if floor == EXEC_FLOOR and has_hall_at_floor_dir(EXEC_FLOOR, DIR_DOWN):
            return DIR_DOWN
        return IND_OUT
