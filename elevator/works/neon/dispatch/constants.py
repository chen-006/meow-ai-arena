# -*- coding: utf-8 -*-
"""核心常量、枚举与运行参数配置。

集中定义大楼物理规格、电梯运动学时间常量、状态枚举及群控调优参数，
供各子系统共享，确保所有策略模块在同一物理与业务口径下协同运行。
"""
from __future__ import annotations

from dataclasses import dataclass
from enum import Enum

# ---------- 大楼物理参数 ----------
NUM_FLOORS: int = 20
LOBBY_FLOOR: int = 1
EXEC_FLOOR: int = 20
PUBLIC_MAX_FLOOR: int = 19
NUM_CARS: int = 3
CAR_NAMES: tuple[str, ...] = ('A', 'B', 'C')

RATED_CAPACITY_KG: int = 1000
MIN_RIDER_KG: int = 40
MAX_RIDER_KG: int = 120
DEFAULT_RIDER_KG: float = 75.0

# ---------- 运动学与门机时间常量（秒） ----------
MOVE_SEC_PER_FLOOR: int = 2
DOOR_OPEN_SEC: int = 2
DOOR_CLOSE_SEC: int = 2
DOOR_DWELL_SEC: int = 2
STOP_OVERHEAD_SEC: int = DOOR_OPEN_SEC + DOOR_DWELL_SEC + DOOR_CLOSE_SEC + 2
REPRESS_INTERVAL_SEC: int = 60

# ---------- 载重阈值（kg） ----------
FULL_LOAD_KG: int = 800
HEAVY_LOAD_KG: int = 720
MODERATE_LOAD_KG: int = 500
NEAR_MAX_KG: int = 880

# ---------- 方向与指示灯字符串常量 ----------
DIR_UP: str = 'UP'
DIR_DOWN: str = 'DOWN'
DIR_NONE: str = 'NONE'
IND_OUT: str = 'OUT'

# ---------- 控制器状态字符串 ----------
STATE_IDLE: str = 'IDLE'
STATE_MOVING: str = 'MOVING'
STATE_OPENING: str = 'OPENING'
STATE_OPEN: str = 'OPEN'
STATE_CLOSING: str = 'CLOSING'

# ---------- 运行模式 ----------
MODE_NORMAL: str = 'NORMAL'
MODE_UPPEAK: str = 'UPPEAK'


class TrafficRegime(str, Enum):
    """基于滑动窗口客流特征识别的大楼实时交通工况。"""
    IDLE = 'IDLE'
    BALANCED = 'BALANCED'
    UPPEAK = 'UPPEAK'
    DOWNPEAK = 'DOWNPEAK'
    HEAVY_MIXED = 'HEAVY_MIXED'


class MaintStage(str, Enum):
    """轿厢报修生命周期阶段。"""
    ACTIVE = 'ACTIVE'          # 正常投入群控运行
    DRAINING = 'DRAINING'      # 已报修，但轿内仍有乘客需送达（停止揽新客）
    PARKED_OUT = 'PARKED_OUT'  # 轿内已清空，停泊退出服务


class VipStage(str, Enum):
    """高管（VIP）专梯任务阶段。"""
    PENDING = 'PENDING'        # 等待分配轿厢
    DISPATCHED = 'DISPATCHED'  # 已派梯前往接驾楼层
    BOARDING = 'BOARDING'      # 已抵达接驾楼层开门等候登梯
    EXPRESS = 'EXPRESS'        # VIP 已登梯，直达目标楼层（屏蔽中间停靠）


class PriorityTier(int, Enum):
    """厅外呼叫优先级档位。"""
    STANDARD = 0
    ELEVATED = 1
    STARVATION = 2
    EXECUTIVE = 3


@dataclass(frozen=True)
class DispatchConfig:
    """群控核心调优参数表。"""
    # 饥饿防护（老化升级）
    starvation_warn_sec: int = 40
    starvation_lock_sec: int = 60
    starvation_weight_per_sec: float = 0.85

    # 派梯评分权重
    eta_weight: float = 1.0
    marginal_delay_weight: float = 0.55
    coincidence_bonus: float = 7.0
    direction_alignment_bonus: float = 4.5
    load_penalty_scale: float = 14.0
    zone_affinity_bonus: float = 3.5
    bunching_penalty: float = 10.0
    uppeak_lobby_bonus: float = 12.0
    reassign_margin_sec: float = 6.0
    rebalance_interval_sec: int = 2
    commit_lock_distance: int = 2

    # 分区与待机参数
    standby_idle_delay_sec: int = 8
    standby_cooldown_sec: int = 16
    lobby_feeder_max_hold_sec: int = 14
    lobby_feeder_min_riders: int = 5
    lobby_feeder_load_cap_kg: int = 520

    # 客流窗口
    short_window_sec: int = 60
    medium_window_sec: int = 180
    long_window_sec: int = 300
    floor_demand_decay: float = 0.985

    # 防恶作剧 / 幽灵呼叫过滤
    ghost_strike_window_sec: int = 120
    ghost_strike_threshold: int = 2
    ghost_suppress_sec: int = 90
    car_burst_window_sec: int = 4
    car_burst_limit: int = 3

    # 负载预测平滑系数
    rider_weight_ema_alpha: float = 0.25


DEFAULT_CONFIG = DispatchConfig()


def direction_sign(direction: str) -> int:
    """将方向字符串映射为数值符号 (+1 / -1 / 0)。"""
    if direction == DIR_UP:
        return 1
    if direction == DIR_DOWN:
        return -1
    return 0


def sign_to_direction(sign: int) -> str:
    """将数值方向符号映射为方向字符串。"""
    if sign > 0:
        return DIR_UP
    if sign < 0:
        return DIR_DOWN
    return DIR_NONE


def opposite_direction(direction: str) -> str:
    """返回相反方向；NONE 返回 NONE。"""
    if direction == DIR_UP:
        return DIR_DOWN
    if direction == DIR_DOWN:
        return DIR_UP
    return DIR_NONE
