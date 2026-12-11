# -*- coding: utf-8 -*-
"""群控主控制器：把各模块串起来，对接模拟器的 Controller 接口。

模块分工：
  hallcalls  厅外召唤登记簿           carplan   每部梯的行车计划
  loadwatch  称重监视 / 满载旁路       traffic   客流滑动窗口 / 早高峰判断
  scoring    多因子派梯打分            vip       老板门禁、接驾、直达
  motion     到站/停车/方向灯决策      parking   分区待机
  doors      门机策略                  display   屏显
  watchdog   卡梯兜底复位              telemetry 运行遥测 / 决策流水
"""
from .config import N_CARS, CAR_NAMES, LOBBY
from .hallcalls import HallCallBook
from .carplan import CarPlan
from .loadwatch import LoadMonitor
from .traffic import TrafficEstimator
from .scoring import Assigner
from .vip import VipDesk
from .motion import MotionPlanner
from .parking import ParkingPolicy
from .doors import DoorPolicy
from .display import DisplayBoard
from .telemetry import Telemetry
from .watchdog import Watchdog


class GroupController(object):

    def __init__(self):
        self.telemetry = Telemetry(N_CARS)
        self.plans = [CarPlan(i, CAR_NAMES[i]) for i in range(N_CARS)]
        self.book = HallCallBook(self.telemetry)
        self.loads = LoadMonitor()
        self.traffic = TrafficEstimator()
        self.vip = VipDesk(self.telemetry)
        self.assigner = Assigner(self.loads, self.telemetry)
        self.parking = ParkingPolicy(self.traffic)
        self.motion = MotionPlanner(self.plans, self.book, self.loads, self.vip, self.parking,
                                    self.traffic, self.telemetry)
        self.doors = DoorPolicy(self.traffic, self.book)
        self.board = DisplayBoard(self.loads)
        self.watchdog = Watchdog(self.plans, self.book, self.motion, self.telemetry)
        self.t = 0

    # ------------------------------------------------------------ 事件
    def on_start(self, views):
        self.loads.sample(views)
        self.motion.snapshot = views

    def on_hall_call(self, t, floor, direction, vip, views):
        if not self.vip.hall_allowed(floor, direction, vip):
            return
        self.traffic.hall_call(t, floor, direction)
        self.book.press(t, floor, direction, vip, views)

    def on_car_call(self, t, car, floor, vip, views):
        if not self.vip.car_allowed(floor, vip):
            return
        view = views[car]
        plan = self.plans[car]
        if floor == view.floor and view.state in ('OPENING', 'OPEN'):
            return
        if vip:
            self.vip.boarded(t, plan, view.floor, floor)
        plan.add_call(floor, t)
        self.telemetry.bump('car_calls', car=car)

    def on_maintenance(self, t, car, on, views):
        plan = self.plans[car]
        if on:
            plan.go_out_of_service(t)
            self.book.release_car(car)
            self.telemetry.bump('maint_on', car=car)
        else:
            plan.back_in_service(t)
            self.telemetry.bump('maint_off', car=car)

    def on_mode(self, t, mode, views):
        self.traffic.set_mode(t, mode)

    def on_tick(self, t, views):
        self.t = t
        self.telemetry.tick(t)
        self.loads.sample(views)
        self.traffic.tick(t)
        self.motion.snapshot = views
        for p, v in zip(self.plans, views):
            if p.latch is not None and p.latch not in self.book:
                p.latch = None
            self._anti_nuisance(t, p, v)
            if p.busy or v.state != 'IDLE':
                p.idle_since = t
        self.watchdog.tick(t, views)
        self.assigner.run(t, self.book, self.plans, views)

    def _anti_nuisance(self, t, plan, view):
        """防捣乱：门关着、车里一个人都没有，车内登记却还挂着，说明是有人乱按后下了车——全部撤销。"""
        if view.count or not plan.calls or view.state not in ('IDLE', 'MOVING'):
            return
        if plan.express is not None:
            return
        n = len(plan.calls)
        plan.calls.clear()
        self.telemetry.bump('nuisance_cleared', n, car=plan.index)

    # ------------------------------------------------------------ 轿厢
    def at_floor(self, t, car, view):
        cmd = self.motion.at_floor(t, car, view)
        if cmd != 'CONTINUE':
            self.telemetry.record(t, car, 'at_floor', cmd)
        return cmd

    def when_idle(self, t, car, view):
        cmd = self.motion.when_idle(t, car, view)
        if cmd != 'WAIT':
            self.telemetry.record(t, car, 'idle', cmd)
        return cmd

    def door_open(self, t, car, view):
        return self.doors.decide(t, view, self.plans[car])

    def display(self, t, car, view):
        return self.board.render(t, view, self.plans[car], self.traffic.mode)

    # ------------------------------------------------------------ 物业后台
    def diagnostics(self):
        """给物业后台看的运行快照（不参与调度）。"""
        t = self.t
        cars = []
        for p in self.plans:
            cars.append(dict(name=p.name, in_service=p.in_service, direction=p.direction,
                             calls=sorted(p.calls), latch=p.latch, vip=VipDesk.state(p),
                             stops=p.stops, load=self.loads.stats(p.index),
                             load_ratio=round(self.loads.ratio(p.index), 2)))
        return dict(t=t, traffic=self.traffic.summary(), cars=cars,
                    hall=dict(pending=len(self.book), unassigned=len(self.book.unassigned()),
                              oldest=self.book.oldest_age(t), recent_wait=round(self.book.recent_wait(t), 1),
                              lobby_wait=round(self.book.recent_wait(t, floor=LOBBY), 1)),
                    vip=dict(rides=self.vip.rides, denied=self.vip.denied, history=list(self.vip.history[-5:])),
                    watchdog_resets=self.watchdog.resets,
                    telemetry=self.telemetry.snapshot())
