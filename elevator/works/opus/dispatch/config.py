# -*- coding: utf-8 -*-
"""楼宇与群控参数。

所有"调参"类常量集中在这里，现场调试时只改这个文件。
时间单位一律是秒（= 模拟器 tick），重量单位是 kg。
"""

# ---------------------------------------------------------------- 楼宇
FLOORS = 20
LOBBY = 1
BOSS_FLOOR = 20
N_CARS = 3
CAR_NAMES = 'ABC'

# ---------------------------------------------------------------- 轿厢物理（与硬件一致，用于估算）
RATED_LOAD = 1000          # 额定载重
MIN_PASSENGER_KG = 40      # 最轻的乘客
SEC_PER_FLOOR = 2
SEC_DOOR_OPEN = 2
SEC_DOOR_CLOSE = 2
SEC_PER_TRANSFER = 1
SEC_MIN_DWELL = 2

# 一次停站的大致耗时：开门 + 至少一人进出 + 驻留 + 关门
SEC_PER_STOP = SEC_DOOR_OPEN + SEC_PER_TRANSFER + SEC_MIN_DWELL + SEC_DOOR_CLOSE

# ---------------------------------------------------------------- 方向与灯
UP, DOWN, NONE, OUT = 'UP', 'DOWN', 'NONE', 'OUT'
DIRS = (UP, DOWN)


def opposite(d):
    return DOWN if d == UP else (UP if d == DOWN else NONE)


def sign(d):
    return 1 if d == UP else (-1 if d == DOWN else 0)


def dir_toward(src, dst):
    if dst > src:
        return UP
    if dst < src:
        return DOWN
    return NONE


# ---------------------------------------------------------------- 满载旁路
BYPASS_RATIO = 0.80                    # 载重达到额定 80% 即不再响应厅外召唤
BYPASS_KG = int(RATED_LOAD * BYPASS_RATIO)
LOAD_STABLE_SAMPLES = 8                # 称重传感器连续 N 次读数一致才认为稳定（防开门晃动抖动）

# ---------------------------------------------------------------- 派梯打分
COST_FULL_PENALTY = 120                # 满载梯接新召唤的惩罚（秒当量）
COST_PER_RIDER = 4                     # 车里每多一个人，多一点停站风险
COST_REVERSAL = 8                      # 需要掉头才能接到的额外惩罚
COST_VIP_BUSY = 40                     # 老板召唤：车里已经有人的梯额外惩罚
REASSIGN_HYSTERESIS = 6                # 改派必须至少好这么多秒，防止来回改派

# ---------------------------------------------------------------- 门
LOBBY_HOLD_UPPEAK = 6                  # 早高峰大堂多等几秒凑人

# ---------------------------------------------------------------- 客流统计
TRAFFIC_WINDOW = 300                   # 滑动窗口（秒）
UPPEAK_AUTO_ON = 10                    # 窗口内大堂上行召唤/上车次数 ≥ 这个值，自动进入高峰
UPPEAK_AUTO_OFF = 4                    # 低于这个值退出自动高峰
UPPEAK_HOLD = 120                      # 自动高峰至少维持这么久（防抖）

# ---------------------------------------------------------------- 待机分区
PARK_ZONES_NORMAL = (LOBBY, 8, 14)     # 平时：大堂一部、中低区一部、中高区一部
PARK_ZONES_UPPEAK = (LOBBY, LOBBY, LOBBY)
PARK_DELAY = 15                        # 空闲这么久以后才去待机层
