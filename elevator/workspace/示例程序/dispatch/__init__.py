# -*- coding: utf-8 -*-
"""最小示例调度程序：能把人送到，但很笨。只用来说明接口，你应该从头写自己的。

做法：每部梯有一份"车内要去的楼层"；厅外呼叫谁都能接；
空闲的梯去接离自己最近、还没有别的梯去接的呼叫；行驶中顺路的同方向呼叫顺便捎上。
没有做的事情很多（需求说明里的几条它一条都没管）。
"""

UP, DOWN, NONE = 'UP', 'DOWN', 'NONE'
TOP = 20


class Controller(object):

    def __init__(self):
        self.calls = set()                      # 厅外呼叫 {(楼层, 方向)}
        self.stops = [set(), set(), set()]      # 每部梯车内要去的楼层
        self.dir = [NONE, NONE, NONE]           # 每部梯的服务方向
        self.goal = [None, None, None]          # 空闲时去接的那个厅外呼叫

    # ---------- 事件 ----------
    def on_start(self, views):
        pass

    def on_hall_call(self, t, floor, direction, vip, views):
        self.calls.add((floor, direction))

    def on_car_call(self, t, car, floor, vip, views):
        self.stops[car].add(floor)

    def on_maintenance(self, t, car, on, views):
        pass

    def on_mode(self, t, mode, views):
        pass

    def on_tick(self, t, views):
        pass

    # ---------- 小工具 ----------
    def _ahead(self, i, floor, d):
        """d 方向上（不含本层）还有没有要去的地方。"""
        fs = set(self.stops[i]) | {f for f, _ in self.calls}
        if self.goal[i]:
            fs.add(self.goal[i][0])
        return any(f > floor for f in fs) if d == UP else any(f < floor for f in fs)

    def _open(self, i, floor, ind):
        self.stops[i].discard(floor)
        for d in ((UP, DOWN) if ind == NONE else (ind,)):
            self.calls.discard((floor, d))
        if self.goal[i] and self.goal[i][0] == floor:
            self.goal[i] = None
        self.dir[i] = ind
        return ('STOP', floor, ind)

    def _indicator(self, i, floor, d):
        if d != NONE and self._ahead(i, floor, d):
            return d
        if self.goal[i] and self.goal[i][0] == floor:
            return self.goal[i][1]
        if (floor, UP) in self.calls:
            return UP
        if (floor, DOWN) in self.calls:
            return DOWN
        return NONE

    # ---------- 决策 ----------
    def at_floor(self, t, i, view):
        f = view.floor
        d = UP if view.moving > 0 else DOWN
        want = (f in self.stops[i] or (f, d) in self.calls
                or (self.goal[i] is not None and self.goal[i][0] == f))
        if not want and not self._ahead(i, f, d) and any(c[0] == f for c in self.calls):
            want = True
        if want:
            return self._open(i, f, self._indicator(i, f, d))
        nxt = f + (1 if d == UP else -1)
        if not self._ahead(i, f, d) or not 1 <= nxt <= TOP:
            return 'HALT'
        return 'CONTINUE'

    def when_idle(self, t, i, view):
        f = view.floor
        if f in self.stops[i]:
            return ('OPEN',) + self._open(i, f, self._indicator(i, f, self.dir[i]))[1:]
        if self.stops[i]:
            d = self.dir[i]
            if d == NONE or not any((s > f) if d == UP else (s < f) for s in self.stops[i]):
                d = UP if any(s > f for s in self.stops[i]) else DOWN
            self.dir[i] = d
            return d
        here = [c for c in self.calls if c[0] == f]
        if here:
            return ('OPEN',) + self._open(i, f, sorted(here)[0][1])[1:]
        taken = {g for k, g in enumerate(self.goal) if k != i and g}
        if self.goal[i] is None or self.goal[i] not in self.calls:
            free = [c for c in self.calls if c not in taken]
            self.goal[i] = min(free, key=lambda c: (abs(c[0] - f), c)) if free else None
        if self.goal[i] is None:
            self.dir[i] = NONE
            return 'WAIT'
        d = UP if self.goal[i][0] > f else DOWN
        self.dir[i] = d
        return d

    def door_open(self, t, i, view):
        return 'CLOSE'

    def display(self, t, i, view):
        arrow = {UP: '▲', DOWN: '▼'}.get(self.dir[i], ' ')
        return '%s%02d' % (arrow, view.floor)
