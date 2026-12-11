# -*- coding: utf-8 -*-
"""每部梯的"行车计划"：车内登记的楼层、服务方向、出车锁定、老板直达、报修状态。

计划只记调度程序自己的意图；轿厢的真实位置、门状态、载重一律以模拟器给的快照为准。
"""
from .config import UP, DOWN, NONE, FLOORS, LOBBY, dir_toward


class ExpressRun(object):
    """老板上车后的直达行程。"""
    __slots__ = ('dest', 'since', 'origin')

    def __init__(self, dest, since, origin):
        self.dest = dest
        self.since = since
        self.origin = origin

    def __repr__(self):
        return 'Express(%d->%d @%d)' % (self.origin, self.dest, self.since)


class CarPlan(object):

    def __init__(self, index, name):
        self.index = index
        self.name = name
        self.calls = {}              # 车内登记：楼层 -> 第一次登记的时间
        self.direction = NONE        # 当前服务方向
        self.in_service = True       # False = 报修中
        self.latch = None            # 空车出发去接某个厅外召唤时锁定的 (楼层, 方向)
        self.express = None          # ExpressRun
        self.express_queue = []      # 同车第二位老板的直达，排在当前直达之后
        self.vip_pickup = None       # 正在去接老板的 (楼层, 方向)
        self.park_target = None      # 待机目标层
        self.idle_since = 0
        self.last_stop = None        # (时间, 楼层, 方向灯)
        self.stops = 0
        self.maint_since = None

    # ------------------------------------------------------------ 车内登记
    def add_call(self, floor, t):
        if floor not in self.calls:
            self.calls[floor] = t
            return True
        return False

    def drop_call(self, floor):
        return self.calls.pop(floor, None)

    # ------------------------------------------------------------ 状态
    @property
    def busy(self):
        return bool(self.calls or self.latch or self.express or self.vip_pickup)

    def available_for_hall(self):
        """能不能接新的厅外召唤。"""
        return self.in_service and self.express is None and self.vip_pickup is None

    def start_express(self, dest, t, origin):
        if self.express is not None:
            if self.express.dest == dest or any(e.dest == dest for e in self.express_queue):
                return False
            self.express_queue.append(ExpressRun(dest, t, origin))
            return True
        self.express = ExpressRun(dest, t, origin)
        self.vip_pickup = None
        self.latch = None
        return True

    def end_express(self):
        ex, self.express = self.express, None
        if self.express_queue and ex is not None:
            nxt = min(self.express_queue, key=lambda e: (abs(e.dest - ex.dest), e.dest))
            self.express_queue.remove(nxt)
            self.express = nxt
        return ex

    def go_out_of_service(self, t):
        self.in_service = False
        self.maint_since = t
        self.vip_pickup = None
        self.park_target = None

    def back_in_service(self, t):
        self.in_service = True
        self.maint_since = None

    # ------------------------------------------------------------ 几何
    def ahead(self, floor, d, extra=()):
        """d 方向上（不含本层）有没有要去的地方。extra 是额外的目标层（派给本梯的厅外召唤等）。"""
        fs = list(self.calls) + list(extra)
        if d == UP:
            return any(f > floor for f in fs)
        if d == DOWN:
            return any(f < floor for f in fs)
        return False

    def nearest(self, floor, extra=()):
        fs = [f for f in list(self.calls) + list(extra) if f != floor]
        if not fs:
            return None
        return min(fs, key=lambda f: (abs(f - floor), f))

    def pick_direction(self, floor, extra=()):
        """停着的梯该往哪走：优先沿原方向把事办完，再掉头。"""
        if self.direction in (UP, DOWN) and self.ahead(floor, self.direction, extra):
            return self.direction
        tgt = self.nearest(floor, extra)
        if tgt is None:
            return NONE
        return dir_toward(floor, tgt)

    def record_stop(self, t, floor, indicator):
        self.last_stop = (t, floor, indicator)
        self.stops += 1
        self.drop_call(floor)
        if self.latch is not None and self.latch[0] == floor:
            self.latch = None
        if indicator in (UP, DOWN):
            self.direction = indicator
        elif not self.calls:
            self.direction = NONE

    @staticmethod
    def legal_step(floor, d):
        nxt = floor + (1 if d == UP else -1)
        return LOBBY <= nxt <= FLOORS
