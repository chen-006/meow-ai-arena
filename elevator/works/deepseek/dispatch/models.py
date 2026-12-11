# -*- coding: utf-8 -*-
"""群控系统运行时数据结构。

这里只定义数据载体和纯函数，不包含调度决策，方便单测和日志回放。
"""
from dataclasses import dataclass, field

from . import config

UP = 'UP'
DOWN = 'DOWN'
NONE = 'NONE'
OUT = 'OUT'          # 停止服务灯：门可以开，但不载新客


def opposite(direction):
    """返回反方向；NONE/OUT 原样返回。"""
    if direction == UP:
        return DOWN
    if direction == DOWN:
        return UP
    return direction


def direction_to(delta):
    """位移（层）转方向。"""
    if delta > 0:
        return UP
    if delta < 0:
        return DOWN
    return NONE


def clamp_floor(floor):
    """把楼层夹到合法范围，防止上游脏数据把轿厢导出井道。"""
    if floor < config.LOBBY:
        return config.LOBBY
    if floor > config.BOSS_FLOOR:
        return config.BOSS_FLOOR
    return floor


@dataclass
class HallCall:
    """一个厅外呼叫任务。

    同一楼层同一方向无论被按多少次都只保留一个任务；presses 记录合并了
    多少次按下，first_t 用于计算真实等待时长，last_t 供防抖逻辑使用。
    """
    floor: int
    direction: str
    first_t: int
    last_t: int
    vip: bool
    presses: int = 1
    car: int = -1            # 已派给的轿厢编号；-1 表示尚未派梯
    queued: bool = False     # 是否还在待派队列里
    claim_t: int = -1        # 最近一次派梯时刻
    declined_by: dict = field(default_factory=dict)   # 轿厢 -> 最近一次跳停时间

    def age(self, now):
        """从第一次按下算起的等待秒数，至少为 0。"""
        return max(0, now - self.first_t)

    @property
    def key(self):
        return (self.floor, self.direction)

    def note_decline(self, car, now):
        self.declined_by[car] = now

    def declined_recently(self, car, now):
        at = self.declined_by.get(car)
        if at is None:
            return False
        return now - at < config.DECLINE_COOLDOWN


@dataclass
class CarPlan:
    """单台电梯的调度侧状态。

    CarView 是模拟器给的只读快照；CarPlan 保存控制器需要跨 tick 记住的
    意图：车内呼叫、老板目的地、维护状态、当前服务方向等。
    """
    index: int
    calls: set = field(default_factory=set)        # 车内请求的目的楼层
    vip_targets: set = field(default_factory=set)  # 车上老板要去的目的楼层
    priority_floor: int = -1                       # 需要专程去接的 VIP 楼层
    maintenance: bool = False
    maintenance_since: int = -1
    idle_ticks: int = 0
    heading: str = NONE
    last_floor: int = config.LOBBY
    stops_served: int = 0
    skips_full: int = 0
    rejections: int = 0

    def clear_service(self):
        """维护或换向时清空短程服务意图。"""
        self.priority_floor = -1
        self.heading = NONE

    def remember_call(self, floor):
        self.calls.add(floor)

    def remember_vip(self, floor):
        self.vip_targets.add(floor)
        self.calls.add(floor)

    def reset_after_drop(self, floor):
        """开门服务完某一层后，同步清理该层的所有意图。"""
        self.calls.discard(floor)
        self.vip_targets.discard(floor)
        if self.priority_floor == floor:
            self.priority_floor = -1

    def note_stop(self, indicator):
        self.stops_served += 1
        self.idle_ticks = 0
        if indicator in (UP, DOWN):
            self.heading = indicator
