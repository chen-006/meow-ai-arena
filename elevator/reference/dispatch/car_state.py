# -*- coding: utf-8 -*-
"""
每部电梯在调度系统里的"账本"。

注意区分两种状态：
  * 硬件状态（在哪层、门开没开、载重多少）——由模拟器每秒推给我们，存在 self.view 里，只读。
  * 调度状态（往哪个方向服务、车里按了哪些层、是不是在接老板）——我们自己记，就是这个类。
"""

from .constants import UP, DOWN, NONE, LOBBY, FULL_LOAD_KG


class CarState(object):

    def __init__(self, index, name):
        self.index = index
        self.name = name
        self.view = None                # 模拟器给的最新快照（CarView）
        self.direction = NONE           # 服务方向（不是物理运动方向，停着的时候也可能是 UP）
        self.car_calls = set()          # 车内按下的楼层
        self.maintenance = False        # 报修中
        self.parking = False            # 早高峰回大堂
        # ---- 老板直达（见 vip.py）----
        self.vip_phase = None           # None / 'PICKUP'（去接）/ 'DELIVER'（送）
        self.vip_floor = None
        self.vip_dir = None
        self.vip_dest = None
        self.vip_door_opened = False    # 接驾时门已经在老板那层开过一次

    # ---------------- 硬件状态的便捷读取 ----------------
    @property
    def floor(self):
        return self.view.floor

    @property
    def load(self):
        return self.view.load

    def is_full(self):
        return self.view.load >= FULL_LOAD_KG

    def position(self):
        """估算用的位置：在走的电梯已经停不下当前这一段了，按下一层算。"""
        return self.view.floor + self.view.moving

    def door_is_open(self):
        return self.view.state in ('OPENING', 'OPEN')

    # ---------------- 目标楼层 ----------------
    def targets(self, book):
        """这部电梯眼下要去的所有楼层。"""
        if self.vip_phase == 'PICKUP':
            return {self.vip_floor}
        if self.vip_phase == 'DELIVER':
            return {self.vip_dest}
        t = set(self.car_calls)
        if self.maintenance:
            # 报修：只送车里的人，送完回大堂
            if not t:
                t.add(LOBBY)
            return t
        t |= book.floors_of(self.index)
        if self.parking:
            t.add(LOBBY)
        return t

    def has_ahead(self, book, floor, direction, exclude_here=True):
        """在 direction 方向上（不含本层）还有没有目标。"""
        for f in self.targets(book):
            if direction == UP and f > floor:
                return True
            if direction == DOWN and f < floor:
                return True
            if not exclude_here and f == floor:
                return True
        return False

    def nearest_target(self, book, floor):
        """离 floor 最近的目标；一样近时取上面那个。没有目标返回 None。"""
        best = None
        for f in sorted(self.targets(book), reverse=True):    # 先看高的，一样近时保留高的
            if best is None or abs(f - floor) < abs(best - floor):
                best = f
        return best

    def reset_vip(self):
        self.vip_phase = None
        self.vip_floor = self.vip_dir = self.vip_dest = None
        self.vip_door_opened = False

    def __repr__(self):
        return 'Car%s(dir=%s calls=%s vip=%s maint=%s)' % (
            self.name, self.direction, sorted(self.car_calls), self.vip_phase, self.maintenance)
