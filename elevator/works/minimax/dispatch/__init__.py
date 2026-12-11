# -*- coding: utf-8 -*-
"""写字楼群控调度程序（20 层 / 3 部电梯 / 20 楼老板层）。

模块分工：
    config      常量与可调参数
    util        方向换算、分区查表、滑动窗口
    model       厅外呼叫 / 车内呼叫 / 车的状态
    callboard   厅外呼叫簿：去抖、排队估计、销账、老板层门禁
    traffic     客流模型：按键滑窗、楼层热度、早高峰识别
    history     上下人历史：每层上下人数量的衰减统计
    sector      分区与空梯回防
    capacity    载重模型：满载判断、上下人观察
    vip         老板状态：谁在车上、要去哪层
    maint       报修状态机
    dispatcher  派梯打分：呼叫 -> 车
    motion      运动层：每部车每一步的动作（停不停、报站、方向灯、门）
    telemetry   遥测与屏显
    selfcheck   内部状态一致性自检（只计数，不改行为）

控制器只看得到硬件快照（楼层、方向、状态、载重、人数、方向灯），看不到乘客名单，
所有判断都从"按键 + 载重 + 人数"推出来。
"""
from __future__ import annotations

from .callboard import HallCallBoard
from .capacity import LoadModel
from .config import BOSS_FLOOR, CAR_NAMES, FLOORS, N_CARS
from .dispatcher import Dispatcher
from .history import RideHistory
from .maint import MaintenanceBoard
from .model import CarCall, CarState
from .motion import MotionPlanner
from .sector import SectorPlanner
from .selfcheck import SelfCheck
from .telemetry import Telemetry
from .traffic import TrafficModel
from .vip import VipTracker

DOOR_STATES = ('OPEN', 'OPENING', 'CLOSING')


class Controller(object):
    """电梯群控控制器。"""

    def __init__(self):
        self.cars = [CarState(index=i, name=CAR_NAMES[i]) for i in range(N_CARS)]
        self.traffic = TrafficModel()
        self.history = RideHistory()
        self.board = HallCallBoard()
        self.vip = VipTracker(N_CARS)
        self.maint = MaintenanceBoard(N_CARS)
        self.capacity = LoadModel()
        self.sector = SectorPlanner(self.traffic, self.history)
        self.selfcheck = SelfCheck(self.cars, self.board, self.vip, self.maint)
        self.telemetry = Telemetry(self.cars, self.traffic, self.board, self.vip, self.maint,
                                   self.selfcheck, self.history)
        self.dispatcher = Dispatcher(self.cars, self.board, self.vip, self.maint,
                                     self.capacity, self.traffic)
        self.motion = MotionPlanner(self.cars, self.board, self.vip, self.maint,
                                    self.capacity, self.dispatcher, self.sector,
                                    self.traffic, self.telemetry, self.history)

    # ------------------------------------------------------------ 开机
    def on_start(self, views):
        for i, view in enumerate(views):
            self.cars[i].last_floor = view.floor
        self.traffic.tick(0)

    # ------------------------------------------------------------ 事件
    def on_hall_call(self, t, floor, direction, vip, views):
        self.traffic.note_press(t, floor, direction)
        self.board.press(t, floor, direction, vip)

    def on_car_call(self, t, car, floor, vip, views):
        if not 1 <= floor <= FLOORS:
            return
        if floor == BOSS_FLOOR and not vip:
            # 老板层只认卡：车里的普通按钮按到 20 楼不算数
            return
        st = self.cars[car]
        view = views[car]
        if vip:
            self.vip.board(car, floor)
        if view.floor == floor and view.state in DOOR_STATES:
            # 门正开在这一层：这一层的车内按钮没有意义
            return
        call = st.car_calls.get(floor)
        if call is None:
            st.car_calls[floor] = CarCall(floor=floor, vip=vip, first_t=t)
        else:
            call.presses += 1
            if vip:
                call.vip = True
        if vip:
            # 老板上车：这部车改跑专梯，顺路的厅外任务让给别的车
            self.dispatcher.release(car)

    def on_maintenance(self, t, car, on, views):
        st = self.cars[car]
        self.maint.on_maintenance(t, car, on, views[car])
        if on:
            self.dispatcher.release(car)
            if self.maint.in_drain(car):
                self.motion.enter_drain(st)
        else:
            self.motion.leave_drain(st)

    def on_mode(self, t, mode, views):
        self.traffic.set_mode(t, mode)

    # ------------------------------------------------------------ 每秒
    def on_tick(self, t, views):
        self.traffic.tick(t)
        self.history.tick(t)
        self.capacity.track(t, views, self.cars)
        for i, st in enumerate(self.cars):
            st.drain = self.maint.in_drain(i)
        self.dispatcher.replan(t, views)
        self.telemetry.tick(t, views)
        self.selfcheck.scan(t, views)

    # ------------------------------------------------------------ 车的动作
    def at_floor(self, t, car, view):
        return self.motion.at_floor(t, car, view)

    def when_idle(self, t, car, view):
        return self.motion.when_idle(t, car, view)

    def door_open(self, t, car, view):
        return self.motion.door_open(t, car, view)

    def display(self, t, car, view):
        return self.telemetry.display(t, car, view)
