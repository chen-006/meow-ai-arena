# -*- coding: utf-8 -*-
"""领域类型定义。

只用标准库 dataclasses，保持对象可被静态检查、可被 copy 模块深拷贝（回放分析时会用到）。
这里的类型不做任何决策，只承载状态，保证"数据"和"策略"分层。
"""
from dataclasses import dataclass, field
from enum import Enum
from typing import Optional, Set, Dict, List, Tuple

from . import config


class Direction(str, Enum):
    UP = 'UP'
    DOWN = 'DOWN'
    NONE = 'NONE'
    OUT = 'OUT'          # 停止服务灯：开门但谁也不让上（报修下客用）


class Mode(str, Enum):
    NORMAL = 'NORMAL'
    UPPEAK = 'UPPEAK'


class CarPhase(str, Enum):
    """轿厢在群控层面的运行相位（比硬件 5 态更粗，用于策略分支）。"""
    IDLE = 'IDLE'               # 硬件 IDLE，无任务
    RECALL = 'RECALL'           # 硬件 IDLE，正在回停泊位
    MOVING = 'MOVING'
    DOOR = 'DOOR'               # 开门 / 门开着 / 关门中


@dataclass
class HallCall:
    """一条厅外召唤。楼层 + 方向唯一。"""
    floor: int
    direction: Direction
    vip: bool = False                  # 最近一次按灯的是不是刷卡老板
    born_tick: int = 0                 # 首次进入系统的秒
    last_press: int = 0               # 最近一次（含不耐烦重按）的秒
    assigned: Optional[int] = None     # 当前派给了哪部车（0/1/2）
    assign_tick: int = -1              # 派单时间，用于锁定窗口判定

    @property
    def key(self) -> Tuple[int, Direction]:
        return self.floor, self.direction

    def age(self, now: int) -> int:
        return now - self.born_tick


@dataclass
class CarRuntime:
    """每部轿厢的群控运行时状态（控制器自己维护，引擎快照只反映物理量）。"""
    index: int
    name: str
    car_targets: Set[int] = field(default_factory=set)          # 车内目的层（含乱按的）
    assignments: Set[Tuple[int, Direction]] = field(default_factory=set)  # 已认领的厅外召唤
    direction: Direction = Direction.NONE                       # 当前服务方向
    maint: bool = False
    maint_since: int = -1
    idle_since: int = 0
    recall_floor: Optional[int] = None                          # 回库目标
    recall_started: int = -1
    last_stop_floor: int = config.LOBBY_FLOOR
    holds_used: int = 0                                         # 本次开门已经用掉的 HOLD 次数
    saw_vip_board: bool = False                                 # 本次行程是否有 VIP 上车
    full_bypass: Set[int] = field(default_factory=set)          # 满载甩站过的楼层，卸载后补服务
    load_samples: List[Tuple[int, int]] = field(default_factory=list)  # (tick, 载重kg)

    # ---- 派生信息 ----
    def service_floors(self) -> Set[int]:
        floors = set(self.car_targets)
        floors.update(f for f, _ in self.assignments)
        return floors

    def has_work(self) -> bool:
        return bool(self.car_targets or self.assignments)

    def avg_load(self, now: int, span: int) -> float:
        cutoff = now - span
        samples = [v for t, v in self.load_samples if t >= cutoff]
        if not samples:
            return 0.0
        return sum(samples) / len(samples)


@dataclass
class Telemetry:
    """运行遥测：统计计数器，供屏显与事后分析使用，不参与任何安全判定。"""
    ticks: int = 0
    hall_received: int = 0
    hall_served: int = 0
    car_received: int = 0
    stops: int = 0
    full_bypass: int = 0
    vip_trips: int = 0
    reassignments: int = 0
    maint_events: int = 0
    max_wait_seen: int = 0
    mode_switches: int = 0

    def snapshot(self) -> Dict[str, int]:
        return {
            'ticks': self.ticks,
            'hall_received': self.hall_received,
            'hall_served': self.hall_served,
            'car_received': self.car_received,
            'stops': self.stops,
            'full_bypass': self.full_bypass,
            'vip_trips': self.vip_trips,
            'reassignments': self.reassignments,
            'maint_events': self.maint_events,
            'mode_switches': self.mode_switches,
        }
