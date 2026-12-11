# -*- coding: utf-8 -*-
"""写字楼三梯群控调度包入口（导出 Controller）。

将客流滑动窗口分析、动态分区与早高峰大堂预停靠、沿程载重预测、VIP 专梯与
20 层门禁控制、报修清客管理、多因子派梯优化、异常按键防抖以及单梯运动执行
组织为松耦合协同架构，严格实现模拟器规定的全部回调接口。
"""
from __future__ import annotations

from typing import List

from .constants import (
    CAR_NAMES,
    DEFAULT_CONFIG,
    DispatchConfig,
    LOBBY_FLOOR,
    NUM_CARS,
    NUM_FLOORS,
    STATE_CLOSING,
    STATE_IDLE,
    STATE_OPEN,
    STATE_OPENING,
)
from .load_model import LoadEstimator
from .maintenance import MaintenanceManager
from .models import CarCall, CarState
from .motion import MotionExecutor
from .scorer import AssignmentPlanner
from .telemetry import CarCallValidator, DisplayRenderer, GhostCallMonitor, TelemetryHub
from .traffic import TrafficAnalyzer
from .vip_manager import VipCoordinator
from .zoning import ZoningPlanner


class Controller:
    """20 层 3 梯写字楼群控主控制器。"""

    def __init__(self, config: DispatchConfig = DEFAULT_CONFIG) -> None:
        self.config = config
        self.cars: List[CarState] = [
            CarState(index=i, name=CAR_NAMES[i], zone_id=i)
            for i in range(NUM_CARS)
        ]

        # 实例化各业务子系统
        self.traffic = TrafficAnalyzer(config=config)
        self.zoning = ZoningPlanner(traffic=self.traffic, config=config)
        self.load_model = LoadEstimator(config=config)
        self.maint = MaintenanceManager()
        self.vip = VipCoordinator()
        self.planner = AssignmentPlanner(
            load_model=self.load_model,
            traffic=self.traffic,
            zoning=self.zoning,
            config=config,
        )
        self.ghost_monitor = GhostCallMonitor(config=config)
        self.car_validator = CarCallValidator(config=config)
        self.telemetry = TelemetryHub()
        self.motion = MotionExecutor(
            maint=self.maint,
            vip=self.vip,
            load_model=self.load_model,
            planner=self.planner,
            zoning=self.zoning,
            ghost_monitor=self.ghost_monitor,
            telemetry=self.telemetry,
        )

    # ---------- 内部状态同步 ----------

    def _sync_all(self, tick: int, views) -> None:
        for i, v in enumerate(views):
            car = self.cars[i]
            prev_state = car.state
            car.sync_view(tick, v)
            if prev_state == STATE_CLOSING and v.state == STATE_IDLE:
                self._on_door_fully_closed(tick, car, v)

    def _sync_one(self, tick: int, car_idx: int, view) -> CarState:
        car = self.cars[car_idx]
        prev_state = car.state
        car.sync_view(tick, view)
        if prev_state == STATE_CLOSING and view.state == STATE_IDLE:
            self._on_door_fully_closed(tick, car, view)
        return car

    def _on_door_fully_closed(self, tick: int, car: CarState, view) -> None:
        self.vip.on_door_closed(tick, car, view)
        self.maint.sync_drain_state(tick, car, view)
        if view.count == 0:
            car.clear_empty_cabin_state()
            self.car_validator.reset_car(car.index)
            if self.zoning.lobby_feeder_car == car.index and car.is_maint_active:
                self.zoning.lobby_feeder_car = None
                car.is_lobby_feeder = False

    # ---------- 模拟器回调接口 ----------

    def on_start(self, views) -> None:
        """开机初始化：同步全部轿厢状态并初始化分区表。"""
        self._sync_all(0, views)
        self.zoning.recompute_zones(0, self.cars, force=True)

    def on_hall_call(self, t: int, floor: int, direction: str, vip: bool, views) -> None:
        """受理厅外按钮事件。"""
        self._sync_all(t, views)
        if not (LOBBY_FLOOR <= floor <= NUM_FLOORS):
            return
        if not self.vip.validate_hall_access(floor, vip):
            return
        if self.ghost_monitor.is_hall_call_suppressed(t, floor, direction, vip):
            return

        self.telemetry.hall_calls_received += 1
        self.traffic.record_hall_call(t, floor, direction, vip)
        self.planner.register_call(t, floor, direction, vip)

        if vip:
            assigned_cid = self.vip.register_vip_hall_call(t, floor, direction, self.cars, views)
            if assigned_cid is not None:
                self.telemetry.vip_dispatches += 1
                self.planner.release_car_assignments(assigned_cid, self.cars)
            self.planner.rebalance(t, self.cars, views, self.vip.busy_car_indices(), force=True)
        else:
            self.planner.rebalance(t, self.cars, views, self.vip.busy_car_indices(), force=True)

    def on_car_call(self, t: int, car: int, floor: int, vip: bool, views) -> None:
        """受理轿内楼层按键事件。"""
        self._sync_all(t, views)
        if not (LOBBY_FLOOR <= floor <= NUM_FLOORS):
            return
        car_state = self.cars[car]
        view = views[car]

        if not self.vip.validate_car_access(floor, vip, car_state):
            return
        # 若轿厢正在目的层开门/开着门，该层在梯乘客将在本次开门周期内下梯，忽略不耐烦重按避免二次开门
        if floor == view.floor and view.state in (STATE_OPENING, STATE_OPEN):
            return
        if not self.car_validator.validate_car_call(t, car_state, view, floor, vip):
            return

        self.telemetry.car_calls_received += 1
        is_new = floor not in car_state.car_calls
        if is_new:
            car_state.car_calls[floor] = CarCall(
                floor=floor,
                first_seen=t,
                last_seen=t,
                vip=vip,
                press_count=1,
                confirmed_boarding=(view.state == STATE_OPEN),
            )
        else:
            rec = car_state.car_calls[floor]
            rec.last_seen = t
            rec.press_count += 1
            if vip:
                rec.vip = True
            if view.state == STATE_OPEN:
                rec.confirmed_boarding = True

        if vip:
            self.vip.on_vip_car_call(t, car_state, floor)

        self.load_model.on_car_call_recorded(car_state, view, floor, is_new_stop=is_new)

    def on_maintenance(self, t: int, car: int, on: bool, views) -> None:
        """受理报修开启或修复恢复事件。"""
        self._sync_all(t, views)
        car_state = self.cars[car]
        view = views[car]

        if on:
            self.telemetry.maint_activations += 1
            self.planner.release_car_assignments(car, self.cars)

        self.maint.on_maintenance(t, car_state, on, view)
        self.vip.on_maintenance(t, car_state, on, self.cars, views)
        self.zoning.on_maintenance(t, car_state, on, self.cars)
        self.planner.rebalance(t, self.cars, views, self.vip.busy_car_indices(), force=True)

    def on_mode(self, t: int, mode: str, views) -> None:
        """受理物业运行模式切换事件（NORMAL / UPPEAK）。"""
        self._sync_all(t, views)
        self.telemetry.mode_switches += 1
        self.traffic.on_mode(t, mode)
        self.zoning.on_mode_change(t, mode, self.cars)
        self.planner.rebalance(t, self.cars, views, self.vip.busy_car_indices(), force=True)

    def on_tick(self, t: int, views) -> None:
        """每秒周期性调度：刷新清客状态、客流画像、待派 VIP、分区及重均衡。"""
        self._sync_all(t, views)

        for car in self.cars:
            self.maint.sync_drain_state(t, car, views[car.index])

        # 若有排队的 VIP 请求，优先为刚空闲的轿厢派发并腾出其普通呼叫
        newly_assigned_vip = self.vip.dispatch_pending(t, self.cars, views)
        for cid in newly_assigned_vip:
            self.telemetry.vip_dispatches += 1
            self.planner.release_car_assignments(cid, self.cars)

        self.traffic.update(t, self.cars, self.planner.active_count())
        vip_busy = self.vip.busy_car_indices()
        self.planner.rebalance(t, self.cars, views, vip_busy, force=bool(newly_assigned_vip))
        self.zoning.update(
            tick=t,
            cars=self.cars,
            has_pending_halls=(self.planner.active_count() > 0),
            vip_busy_cars=vip_busy,
        )

    def at_floor(self, t: int, car: int, view):
        """轿厢行驶到达某楼层时的控制决策。"""
        car_state = self._sync_one(t, car, view)
        return self.motion.decide_at_floor(t, car_state, view, self.cars)

    def when_idle(self, t: int, car: int, view):
        """轿厢停稳关门时的控制决策。"""
        car_state = self._sync_one(t, car, view)
        return self.motion.decide_when_idle(t, car_state, view, self.cars)

    def door_open(self, t: int, car: int, view):
        """门开静默超时后的关门或保持决策。"""
        car_state = self._sync_one(t, car, view)
        return self.motion.decide_door_open(t, car_state, view, self.cars)

    def display(self, t: int, car: int, view) -> str:
        """返回轿厢门口 24 字符实时状态显示文案。"""
        car_state = self._sync_one(t, car, view)
        return DisplayRenderer.render(
            tick=t,
            car=car_state,
            view=view,
            explicit_mode=self.traffic.explicit_mode,
            vip_express=self.vip.is_car_in_express(car),
            vip_dispatched=self.vip.is_car_dispatched_for_vip(car),
        )
