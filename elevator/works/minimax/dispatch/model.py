# -*- coding: utf-8 -*-
"""数据模型：厅外呼叫、车内呼叫、每部车的运行状态。

控制器看不到乘客名单和排队人数，只能靠"谁按了按钮、车上多重、几个人"去猜。
这里的三种对象就是控制器对外部世界的全部记忆。
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Dict, Optional, Set, Tuple

from .config import BOSS_FLOOR, NONE


@dataclass
class HallCall:
    """一条厅外呼叫（楼层 + 方向）。

    first_t 第一次有人按的时间；last_t 最近一次有人按的时间；
    presses 累计按键次数；est_queue 估计还在排队的人数；
    assigned 主责车；backup 超时后加派的备车。
    """

    floor: int
    direction: str
    first_t: int
    last_t: int
    vip: bool = False
    presses: int = 1
    est_queue: int = 1
    assigned: Optional[int] = None
    backup: Optional[int] = None
    served_t: Optional[int] = None

    @property
    def key(self):
        return (self.floor, self.direction)

    def age(self, now):
        """已经等了多久。"""
        return now - self.first_t

    def servable(self):
        """能不能派车去接。老板层只认刷卡呼叫，普通按键（误按）不派车。"""
        return self.floor != BOSS_FLOOR or self.vip

    def waiting(self):
        """估计的排队人数（至少 1）。"""
        return self.est_queue if self.est_queue > 1 else 1


@dataclass
class CarCall:
    """一条车内呼叫：车上有人要去某层。"""

    floor: int
    vip: bool
    first_t: int
    presses: int = 1


@dataclass
class CarState:
    """一部电梯的调度侧状态。

    dir        当前服务方向（计划方向，不是硬件方向灯）
    car_calls  车内呼叫：楼层 -> CarCall
    hall_tasks 派给这部车的厅外任务 (楼层, 方向)
    drain      报修中：只送车上的人，不接新客
    last_stop_floor / last_stop_t  最近一次开门的位置与时刻
    min_count  本次停靠期间看到的最小人数（用来数上车人数）
    idle_since 从什么时候开始一直闲着
    """

    index: int
    name: str
    dir: str = NONE
    car_calls: Dict[int, CarCall] = field(default_factory=dict)
    hall_tasks: Set[Tuple[int, str]] = field(default_factory=set)
    drain: bool = False
    last_stop_floor: Optional[int] = None
    last_stop_t: int = -100000
    count_seen: int = 0
    min_count: int = 0
    boarded_seen: int = 0
    alighted_seen: int = 0
    load_at_open: int = 0
    idle_since: Optional[int] = None
    last_floor: int = 1
    stops: int = 0
    boardings: int = 0
    floors_run: int = 0

    def has_car_call(self, floor):
        return floor in self.car_calls

    def clear_tasks(self):
        self.hall_tasks = set()

    def note_stop(self, t, floor, view):
        """记一次开门。"""
        self.last_stop_floor = floor
        self.last_stop_t = t
        self.count_seen = view.count
        self.min_count = view.count
        self.boarded_seen = 0
        self.alighted_seen = 0
        self.load_at_open = view.load
        self.idle_since = None
        self.stops += 1
