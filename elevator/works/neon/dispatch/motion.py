# -*- coding: utf-8 -*-
"""单梯运动控制、停靠裁决、方向灯选择与门控执行模块。

综合报修清客、VIP 专梯护航、轿内选层扫掠、已指派/顺路厅外呼叫、满载直通、
以及空闲分区待机目标，输出符合硬件安全边界的 at_floor / when_idle / door_open 指令。
"""
from __future__ import annotations

from typing import List, Optional, Tuple

from .constants import (
    DIR_DOWN,
    DIR_NONE,
    DIR_UP,
    EXEC_FLOOR,
    IND_OUT,
    LOBBY_FLOOR,
    NUM_FLOORS,
    PUBLIC_MAX_FLOOR,
    direction_sign,
    opposite_direction,
)
from .load_model import LoadEstimator
from .maintenance import MaintenanceManager
from .models import CarState, StopRecord
from .scorer import AssignmentPlanner
from .telemetry import GhostCallMonitor, TelemetryHub
from .vip_manager import VipCoordinator
from .zoning import ZoningPlanner


class MotionExecutor:
    """轿厢运动与门机决策执行器。"""

    def __init__(
        self,
        maint: MaintenanceManager,
        vip: VipCoordinator,
        load_model: LoadEstimator,
        planner: AssignmentPlanner,
        zoning: ZoningPlanner,
        ghost_monitor: GhostCallMonitor,
        telemetry: TelemetryHub,
    ) -> None:
        self.maint = maint
        self.vip = vip
        self.load_model = load_model
        self.planner = planner
        self.zoning = zoning
        self.ghost_monitor = ghost_monitor
        self.telemetry = telemetry

    # ---------- 行驶到层决策 ----------

    def decide_at_floor(self, tick: int, car: CarState, view, cars: List[CarState]):
        """行驶中抵达某层时返回 'CONTINUE' / ('STOP', 报站层, 方向灯) / 'HALT'。"""
        floor = view.floor
        moving_dir = DIR_UP if view.moving > 0 else DIR_DOWN

        # 1. 报修清客拥有最高安全优先级
        if self.maint.is_under_maintenance(car):
            cmd = self.maint.decide_at_floor(tick, car, view)
            if isinstance(cmd, tuple) and cmd[0] == 'STOP':
                self._commit_stop(
                    tick, car, view, cmd[1], cmd[2], cars,
                    had_car=(floor in car.car_calls),
                    had_hall=False,
                    had_vip=(floor in car.vip_floors),
                )
            return cmd

        # 2. VIP 专梯护航（接驾或直达）
        vip_cmd = self.vip.decide_at_floor(tick, car, view, self.planner.has_call)
        if vip_cmd is not None:
            if isinstance(vip_cmd, tuple) and vip_cmd[0] == 'STOP':
                ind = vip_cmd[2]
                self._commit_stop(
                    tick, car, view, vip_cmd[1], ind, cars,
                    had_car=(floor in car.car_calls),
                    had_hall=(ind in (DIR_UP, DIR_DOWN, DIR_NONE)),
                    had_vip=True,
                )
            return vip_cmd

        # 3. 20 层非授权硬拦截：非 VIP 任务且无 20 层合法轿内目标时严禁在 20 层停靠开门
        if floor == EXEC_FLOOR and EXEC_FLOOR not in car.car_calls and EXEC_FLOOR not in car.vip_floors:
            car.service_dir = DIR_NONE
            return 'HALT'

        has_car_stop = floor in car.car_calls
        can_accept = self.load_model.can_accept_hall_call(car, view, floor)

        has_assigned_same = (floor, moving_dir) in car.assigned_halls
        has_opp_same = self.planner.can_opportunistic_pickup(car, floor, moving_dir)

        if has_assigned_same and not can_accept and not has_car_stop:
            self.telemetry.full_bypasses += 1
            self.planner.release_single_call((floor, moving_dir), cars)
            has_assigned_same = False

        want_hall_same = can_accept and (has_assigned_same or has_opp_same) and floor != EXEC_FLOOR
        ahead_demand = self._has_demand_ahead(car, floor, moving_dir)

        opp_dir = opposite_direction(moving_dir)
        want_hall_rev = False
        if not ahead_demand and not has_car_stop and not want_hall_same and floor != EXEC_FLOOR:
            has_assigned_rev = (floor, opp_dir) in car.assigned_halls
            has_opp_rev = self.planner.can_opportunistic_pickup(car, floor, opp_dir)
            if has_assigned_rev and not can_accept:
                self.telemetry.full_bypasses += 1
                self.planner.release_single_call((floor, opp_dir), cars)
                has_assigned_rev = False
            want_hall_rev = can_accept and (has_assigned_rev or has_opp_rev)

        if has_car_stop or want_hall_same or want_hall_rev:
            ind = self._choose_stop_indicator(
                car=car,
                view=view,
                floor=floor,
                moving_dir=moving_dir,
                ahead_demand=ahead_demand,
                want_hall_same=want_hall_same,
                want_hall_rev=want_hall_rev,
                can_accept=can_accept,
            )
            self._commit_stop(
                tick, car, view, floor, ind, cars,
                had_car=has_car_stop,
                had_hall=(want_hall_same or want_hall_rev or ind in (DIR_UP, DIR_DOWN)),
                had_vip=(floor in car.vip_floors),
            )
            return ('STOP', floor, ind)

        # 不停靠：决定继续前行还是停机
        next_floor = floor + (1 if moving_dir == DIR_UP else -1)
        if not (LOBBY_FLOOR <= next_floor <= NUM_FLOORS):
            return 'HALT'
        if next_floor == EXEC_FLOOR and EXEC_FLOOR not in car.car_calls and EXEC_FLOOR not in car.vip_floors:
            return 'HALT'

        if ahead_demand:
            car.service_dir = moving_dir
            return 'CONTINUE'

        # 检查待机停泊移动
        if car.park_target is not None and not car.has_car_stops and not car.assigned_halls:
            target = max(LOBBY_FLOOR, min(PUBLIC_MAX_FLOOR, car.park_target))
            if target == floor:
                car.park_target = None
                car.service_dir = DIR_NONE
                return 'HALT'
            if (target - floor) * direction_sign(moving_dir) > 0:
                return 'CONTINUE'

        return 'HALT'

    # ---------- 空闲起步/就地开门决策 ----------

    def decide_when_idle(self, tick: int, car: CarState, view, cars: List[CarState]):
        """停稳关门时返回 'UP' / 'DOWN' / ('OPEN', 报站层, 方向灯) / 'WAIT'。"""
        floor = view.floor

        # 确认空梯状态时清理残留虚拟按键，防止恶作剧空跑
        if view.count == 0 and not car.is_maint_active:
            car.clear_empty_cabin_state()

        # 1. 报修模式处理
        if self.maint.is_under_maintenance(car):
            cmd = self.maint.decide_when_idle(tick, car, view)
            if isinstance(cmd, tuple) and cmd[0] == 'OPEN':
                self._commit_stop(
                    tick, car, view, cmd[1], cmd[2], cars,
                    had_car=(floor in car.car_calls),
                    had_hall=False,
                    had_vip=(floor in car.vip_floors),
                )
            return cmd

        # 2. VIP 专梯任务处理
        vip_cmd = self.vip.decide_when_idle(tick, car, view, self.planner.has_call)
        if vip_cmd is not None:
            if isinstance(vip_cmd, tuple) and vip_cmd[0] == 'OPEN':
                ind = vip_cmd[2]
                self._commit_stop(
                    tick, car, view, vip_cmd[1], ind, cars,
                    had_car=(floor in car.car_calls),
                    had_hall=(ind in (DIR_UP, DIR_DOWN, DIR_NONE)),
                    had_vip=True,
                )
            return vip_cmd

        # 3. 优先服务轿内已有选层
        if car.car_calls:
            if floor in car.car_calls:
                ind = self._choose_idle_open_indicator(car, view, floor)
                self._commit_stop(
                    tick, car, view, floor, ind, cars,
                    had_car=True,
                    had_hall=(ind in (DIR_UP, DIR_DOWN)),
                    had_vip=(floor in car.vip_floors),
                )
                return ('OPEN', floor, ind)

            step_dir = self._pick_car_call_direction(car, floor)
            if step_dir is not None:
                car.service_dir = step_dir
                return step_dir
            return 'WAIT'

        # 4. 服务已指派给本梯的厅外呼叫
        if car.assigned_halls:
            can_accept = self.load_model.can_accept_hall_call(car, view, floor)
            here_assigned = sorted([key for key in car.assigned_halls if key[0] == floor])
            if here_assigned:
                if can_accept:
                    call_dir = here_assigned[0][1]
                    car.service_dir = call_dir
                    self._commit_stop(
                        tick, car, view, floor, call_dir, cars,
                        had_car=False,
                        had_hall=True,
                        had_vip=False,
                    )
                    return ('OPEN', floor, call_dir)
                for key in here_assigned:
                    self.telemetry.full_bypasses += 1
                    self.planner.release_single_call(key, cars)

            if car.assigned_halls:
                step_dir = self._pick_assigned_hall_direction(car, floor)
                if step_dir is not None:
                    car.service_dir = step_dir
                    return step_dir

        # 5. 本层恰好有未占用且容量允许的厅外呼叫时直接开门接人
        if floor != EXEC_FLOOR and self.load_model.can_accept_hall_call(car, view, floor):
            for cand_dir in (DIR_UP, DIR_DOWN):
                if self.planner.can_opportunistic_pickup(car, floor, cand_dir):
                    car.service_dir = cand_dir
                    self._commit_stop(
                        tick, car, view, floor, cand_dir, cars,
                        had_car=False,
                        had_hall=True,
                        had_vip=False,
                    )
                    return ('OPEN', floor, cand_dir)

        # 6. 执行分区待机停泊移动
        if car.park_target is not None:
            target = max(LOBBY_FLOOR, min(PUBLIC_MAX_FLOOR, car.park_target))
            if target == floor:
                car.park_target = None
                car.service_dir = DIR_NONE
                return 'WAIT'
            if target > floor and floor < PUBLIC_MAX_FLOOR:
                car.service_dir = DIR_UP
                return DIR_UP
            if target < floor and floor > LOBBY_FLOOR:
                car.service_dir = DIR_DOWN
                return DIR_DOWN
            car.park_target = None

        car.service_dir = DIR_NONE
        return 'WAIT'

    # ---------- 开门保持 / 关门决策 ----------

    def decide_door_open(self, tick: int, car: CarState, view, cars: List[CarState]) -> str:
        """门开且静默达标后决定 'HOLD' 还是 'CLOSE'。"""
        if self.maint.is_out_of_service(car):
            self._prepare_door_close(tick, car, view)
            return 'CLOSE'

        if self.vip.has_mission(car.index) or car.has_vip_riders:
            self._prepare_door_close(tick, car, view)
            return 'CLOSE'

        if self.zoning.should_hold_lobby_feeder(
            tick, car, view, self.planner.has_unassigned_upper_calls()
        ):
            return 'HOLD'

        self._prepare_door_close(tick, car, view)
        return 'CLOSE'

    def _prepare_door_close(self, tick: int, car: CarState, view) -> None:
        """关门前刷新负载预测曲线并向幽灵呼叫监控上报本次停靠结果。"""
        self.load_model.on_door_closing(car, view)
        if car.active_stop is not None:
            self.ghost_monitor.record_stop_outcome(
                tick=tick,
                stop_rec=car.active_stop,
                close_count=view.count,
                close_load=view.load,
            )
            car.active_stop = None

    # ---------- 停靠记账与方向灯辅助 ----------

    def _commit_stop(
        self,
        tick: int,
        car: CarState,
        view,
        floor: int,
        indicator: str,
        cars: List[CarState],
        had_car: bool,
        had_hall: bool,
        had_vip: bool,
    ) -> None:
        car.car_calls.pop(floor, None)
        car.park_target = None
        car.last_stop_floor = floor
        car.last_stop_tick = tick
        car.total_stops += 1

        if indicator in (DIR_UP, DIR_DOWN):
            car.service_dir = indicator
        elif indicator == IND_OUT:
            pass
        else:
            car.service_dir = DIR_NONE

        actual_hall = (
            (indicator == DIR_NONE and self.planner.has_any_call_at(floor))
            or (indicator in (DIR_UP, DIR_DOWN) and self.planner.has_call(floor, indicator))
        )

        self.planner.mark_served(floor, indicator, cars)
        self.vip.on_car_stop(tick, car, floor, indicator)
        self.telemetry.record_stop(tick)

        car.active_stop = StopRecord(
            floor=floor,
            indicator=indicator,
            opened_at=tick,
            open_count=view.count,
            open_load=view.load,
            had_car_stop=had_car,
            had_hall_stop=(had_hall and actual_hall),
            had_vip_stop=had_vip,
        )

    def _has_demand_ahead(self, car: CarState, floor: int, direction: str) -> bool:
        sign = direction_sign(direction)
        for f in car.car_calls:
            if (f - floor) * sign > 0:
                return True
        for f, _ in car.assigned_halls:
            if (f - floor) * sign > 0:
                return True
        return False

    def _choose_stop_indicator(
        self,
        car: CarState,
        view,
        floor: int,
        moving_dir: str,
        ahead_demand: bool,
        want_hall_same: bool,
        want_hall_rev: bool,
        can_accept: bool,
    ) -> str:
        if floor == EXEC_FLOOR:
            if self.planner.has_call(EXEC_FLOOR, DIR_DOWN):
                return DIR_DOWN
            return IND_OUT

        opp_dir = opposite_direction(moving_dir)
        if want_hall_same:
            return moving_dir
        if want_hall_rev:
            return opp_dir

        # 纯轿内下客停靠：决定是否同时开放同向或反向登梯
        if ahead_demand:
            if moving_dir == DIR_UP and floor < PUBLIC_MAX_FLOOR:
                return DIR_UP
            if moving_dir == DIR_DOWN and floor > LOBBY_FLOOR:
                return DIR_DOWN

        # 无后续同向需求时，优先匹配本层已有厅外呼叫
        if can_accept:
            if (floor, moving_dir) in car.assigned_halls or self.planner.can_opportunistic_pickup(car, floor, moving_dir):
                return moving_dir
            if (floor, opp_dir) in car.assigned_halls or self.planner.can_opportunistic_pickup(car, floor, opp_dir):
                return opp_dir

        if floor == LOBBY_FLOOR:
            return DIR_UP
        if floor == PUBLIC_MAX_FLOOR:
            return DIR_DOWN
        if self.load_model.is_physically_full(view):
            return moving_dir if ahead_demand else IND_OUT
        return moving_dir if ahead_demand else DIR_NONE

    def _choose_idle_open_indicator(self, car: CarState, view, floor: int) -> str:
        if floor == EXEC_FLOOR:
            if self.planner.has_call(EXEC_FLOOR, DIR_DOWN):
                return DIR_DOWN
            return IND_OUT
        remaining = [f for f in car.car_calls if f != floor]
        if any(f > floor for f in remaining) and not any(f < floor for f in remaining):
            return DIR_UP
        if any(f < floor for f in remaining) and not any(f > floor for f in remaining):
            return DIR_DOWN
        if floor == LOBBY_FLOOR:
            return DIR_UP
        if floor == PUBLIC_MAX_FLOOR:
            return DIR_DOWN
        return DIR_NONE

    @staticmethod
    def _pick_car_call_direction(car: CarState, floor: int) -> Optional[str]:
        targets = sorted(car.car_calls.keys())
        if not targets:
            return None
        if car.service_dir == DIR_UP and any(f > floor for f in targets) and floor < NUM_FLOORS:
            return DIR_UP
        if car.service_dir == DIR_DOWN and any(f < floor for f in targets) and floor > LOBBY_FLOOR:
            return DIR_DOWN
        nearest = min(targets, key=lambda f: (abs(f - floor), f))
        if nearest > floor and floor < NUM_FLOORS:
            return DIR_UP
        if nearest < floor and floor > LOBBY_FLOOR:
            return DIR_DOWN
        return None

    def _pick_assigned_hall_direction(self, car: CarState, floor: int) -> Optional[str]:
        halls = sorted(car.assigned_halls)
        if not halls:
            return None

        # 若有高龄饥饿呼叫，优先驶向该呼叫所在楼层
        best_target: Optional[Tuple[int, int, int]] = None
        for key in halls:
            f, _ = key
            if f == floor or f == EXEC_FLOOR:
                continue
            call = self.planner.calls.get(key)
            tier = int(call.tier) if call is not None else 0
            # 同方向顺路加分
            same_dir_rank = 0
            if car.service_dir == DIR_UP and f > floor:
                same_dir_rank = -1
            elif car.service_dir == DIR_DOWN and f < floor:
                same_dir_rank = -1
            cand = (-tier, same_dir_rank, abs(f - floor), f)
            if best_target is None or cand < best_target:
                best_target = cand

        if best_target is None:
            return None
        target_floor = best_target[3]
        if target_floor > floor and floor < PUBLIC_MAX_FLOOR:
            return DIR_UP
        if target_floor < floor and floor > LOBBY_FLOOR:
            return DIR_DOWN
        return None
