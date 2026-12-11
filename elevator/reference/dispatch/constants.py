# -*- coding: utf-8 -*-
"""
常量定义。

历史说明：
  2017-08  初版，那时候只有两部电梯（A、B），C 梯是 2019 年加装的。
  2019-04  C 梯加装后把 CAR_COUNT 改成 3。有些老函数里还写着 "两部梯" 的注释，别信注释，信代码。
  2021-11  行政部要求 20 楼（董事长办公室）刷卡才能到，见 vip.py。
  2023-02  早高峰模式（UPPEAK）上线，见 modes.py。

注意：这里的数值和大楼硬件参数（电梯厂家给的）是一一对应的，改之前先问设备科。
"""

# ---- 方向 ----
UP = 'UP'
DOWN = 'DOWN'
NONE = 'NONE'

DIRECTIONS = (UP, DOWN)

# ---- 大楼 ----
TOP_FLOOR = 20
LOBBY = 1                 # 大堂
BOSS_FLOOR = 20           # 董事长办公室，刷卡才能去
CAR_COUNT = 3
CAR_NAMES = ('A', 'B', 'C')

# ---- 轿厢 ----
RATED_LOAD_KG = 1000      # 额定载重
FULL_LOAD_KG = 800        # 达到 80% 视为"满载"：不再接厅外呼叫
HALF_LOAD_KG = 500        # 早高峰大堂等人的阈值（50%）

# ---- 时间（单位：秒 = 模拟器的 tick）----
SECONDS_PER_FLOOR = 2     # 硬件：走一层 2 秒
STOP_PENALTY = 5          # 估算到达时间时，每个中途停靠按 5 秒算（开门 2 + 上下人约 1 + 关门 2）
LOBBY_HOLD_SECONDS = 10   # 早高峰时大堂最多为后来的人多等 10 秒

# ---- 已废弃，保留是因为旧的报表脚本还 import 这几个名字 ----
OLD_CAPACITY_PERSONS = 13         # 2017 年按人数算载重，现在按公斤
ENERGY_SAVING_ENABLED = False     # 夜间节能模式，2020 年试过一次，物业投诉后关掉了
