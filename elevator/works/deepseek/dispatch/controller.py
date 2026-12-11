# -*- coding: utf-8 -*-
"""群控主控制器。

这里是模拟器唯一认识的入口：把 on_* 事件翻译成调度侧状态，再把
at_floor / when_idle / door_open 的决策委托给运动规划器。所有子模块
共享同一份 CarPlan，任何跨 tick 的意图都只存在 Controller 里，避免
隐藏的全局状态导致回放不一致。
"""
from . import config
from .allocator import HallCallRegistry
from .display import ScreenFormatter
from .guard import CommandGuard
from .models import CarPlan, UP, DOWN, NONE, OUT
from .motion import MotionPlanner
from .safety import AccessAudit, FloorAccessPolicy
from .scoring import DispatchScorer, AssignmentPolicy
from .telemetry import Telemetry
from .traffic import TrafficProfiler


class Controller:
    """三梯群控控制器。"""

    def __init__(self):
        self.plans = [CarPlan(i) for i in range(config.N_CARS)]
        self.registry = HallCallRegistry()
        self.registry.bind(self.plans)
        self.access = FloorAccessPolicy()
        self.audit = AccessAudit(self.registry, self.plans, self.access)
        self.traffic = TrafficProfiler()
        self.scorer = DispatchScorer()
        self.policy = AssignmentPolicy()
        self.telemetry = Telemetry()
        self.screen = ScreenFormatter()
        self.guard = CommandGuard()
        self.motion = MotionPlanner(self)
        self.mode = 'NORMAL'
        self.booted = False
        self.last_tick = 0

    # ==================================================================
    # 生命周期与事件
    # ==================================================================
    def on_start(self, views):
        self.booted = True
        self.telemetry.boot(0)
        for i, view in enumerate(views):
            self.plans[i].last_floor = view.floor

    def on_hall_call(self, t, floor, direction, vip, views):
        self.last_tick = t
        self.telemetry.note_hall(vip)
        self.traffic.note_hall(t, floor, direction)
        rec = self.registry.register(t, floor, direction, vip, self.traffic)
        if rec is None:
            # 20 楼未刷卡：按误按处理，不生成任务，也不点亮任何轿厢。
            self.telemetry.note_rejected('boss_floor_hall')
            return
        self._dispatch(t, views)

    def on_car_call(self, t, car, floor, vip, views):
        self.last_tick = t
        plan = self.plans[car]
        self.traffic.note_car_call(t, floor, vip)
        if not self.access.car_allowed(floor, vip):
            # 车内未授权的老板层按键 / 越界楼层：不进入停靠计划。
            plan.rejections += 1
            if floor == config.BOSS_FLOOR:
                self.telemetry.note_rejected('boss_floor_car')
            return
        view = views[car]
        if view.state != 'MOVING' and view.floor == floor:
            # 已经在本层（开门、关门或待命）时重复按目的层，不再生成
            # 新的停靠请求，避免刚送完人又被一个迟到按键拉回同层空停。
            return
        plan.remember_call(floor)
        if vip:
            plan.remember_vip(floor)
            self.telemetry.alarm('%s梯 VIP 目的地 %02d' % (config.CAR_NAMES[car], floor))
        self._dispatch(t, views)

    def on_maintenance(self, t, car, on, views):
        self.last_tick = t
        plan = self.plans[car]
        if on:
            if plan.maintenance:
                return
            plan.maintenance = True
            plan.maintenance_since = t
            plan.clear_service()
            self.telemetry.alarm('%s梯报修，转隔离运行' % config.CAR_NAMES[car])
        else:
            plan.maintenance = False
            plan.maintenance_since = -1
            plan.clear_service()
            self.telemetry.alarm('%s梯修复，恢复群控' % config.CAR_NAMES[car])
        self._dispatch(t, views)

    def on_mode(self, t, mode, views):
        self.last_tick = t
        self.mode = mode
        self.traffic.on_mode(t, mode)
        self.telemetry.note_mode(mode)
        self._dispatch(t, views)

    def on_tick(self, t, views):
        self.last_tick = t
        self.traffic.tick(t)
        self.telemetry.tick(t)
        dropped = self.audit.audit(t)
        if dropped:
            self.telemetry.alarm('清理越权厅外任务 %d 条' % dropped)
        self._dispatch(t, views)

    # ==================================================================
    # 模拟器决策回调
    # ==================================================================
    def at_floor(self, t, car, view):
        return self.guard.at_floor(self.motion.at_floor(t, car, view), view)

    def when_idle(self, t, car, view):
        return self.guard.when_idle(self.motion.when_idle(t, car, view), view)

    def door_open(self, t, car, view):
        self.telemetry.note_door()
        return self.guard.door(self.motion.door_open(t, car, view))

    def display(self, t, car, view):
        try:
            return self.screen.render(t, car, view, self.plans[car], self.traffic)
        except Exception:
            # 屏显是辅助设备，任何异常都不能影响电梯运行。
            return '--'

    # ==================================================================
    # 内部
    # ==================================================================
    def _dispatch(self, t, views):
        """把当前待派任务分给各轿厢。"""
        self.registry.assign_round(t, views, self.traffic, self.scorer)

    def plan_of(self, car):
        return self.plans[car]
