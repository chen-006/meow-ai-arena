# -*- coding: utf-8 -*-
"""行车决策：到站停不停、停着往哪走、开门亮什么方向灯。

基本规则是"集选控制"：沿当前方向把车内登记和顺路的同向厅外召唤一路办完，
前方没事了再掉头；空车由派梯结果决定去哪儿接人，没事干就去待机层。
"""
from .config import (UP, DOWN, NONE, OUT, DIRS, LOBBY, opposite, dir_toward)


class MotionPlanner(object):

    def __init__(self, plans, book, loads, vip, parking, traffic, telemetry):
        self.plans = plans
        self.book = book
        self.loads = loads
        self.vip = vip
        self.parking = parking
        self.traffic = traffic
        self.tm = telemetry
        self.snapshot = ()           # 最近一次 on_tick 的三部梯快照

    # ------------------------------------------------------------ 目标
    def hall_targets(self, i, exclude_floor=None):
        """派给本梯、需要本梯专程去的楼层（厅外召唤 + 出车锁定 + 接老板）。"""
        p = self.plans[i]
        fs = []
        if p.in_service:
            fs += [c.floor for c in self.book.assigned_to(i)]
        if p.latch is not None:
            fs.append(p.latch[0])
        if p.vip_pickup is not None:
            fs.append(p.vip_pickup[0])
        if exclude_floor is not None:
            fs = [f for f in fs if f != exclude_floor]
        return fs

    def indicator(self, i, floor, d):
        p = self.plans[i]
        if not p.in_service:
            return OUT
        if p.vip_pickup is not None and p.vip_pickup[0] == floor:
            return p.vip_pickup[1]
        extra = self.hall_targets(i, exclude_floor=floor)
        if d in DIRS and p.ahead(floor, d, extra):
            return d
        if d in DIRS and (floor, d) in self.book:
            return d
        od = opposite(d) if d in DIRS else NONE
        if od != NONE and (floor, od) in self.book:
            return od
        if d == NONE:
            for dd in DIRS:
                if (floor, dd) in self.book:
                    return dd
        if od != NONE and p.ahead(floor, od, extra):
            return od
        return NONE

    # ------------------------------------------------------------ 停站
    def _stop(self, t, i, floor, ind):
        p = self.plans[i]
        if p.express is not None:
            self.vip.arrived(t, p, floor)
        p.record_stop(t, floor, ind)
        served = self.book.clear(floor, ind)
        self.book.note_served(t, served)
        for c in served:
            if p.vip_pickup == c.key:
                p.vip_pickup = None
        if p.vip_pickup is not None and p.vip_pickup[0] == floor:
            p.vip_pickup = None
        p.park_target = None
        if self.tm:
            self.tm.bump('stops', car=i)
        return ('STOP', floor, ind)

    def _express_stop(self, t, i, floor, d):
        p = self.plans[i]
        if floor == p.express.dest:
            self.vip.arrived(t, p, floor)
            return self._stop(t, i, floor, self.indicator(i, floor, d))
        return self._stop(t, i, floor, d if p.in_service else OUT)

    # ------------------------------------------------------------ 行驶中到站
    def at_floor(self, t, i, view):
        f = view.floor
        d = UP if view.moving > 0 else DOWN
        p = self.plans[i]
        legal = p.legal_step(f, d)

        if p.express is not None:
            if self.vip.express_stop_wanted(p, f):
                return self._express_stop(t, i, f, d)
            if self.vip.express_direction(p, f) == d and legal:
                return 'CONTINUE'
            return 'HALT'

        full = self.loads.is_full(i)
        wants_car = f in p.calls
        wants_vip = p.vip_pickup is not None and p.vip_pickup[0] == f
        wants_latch = p.latch is not None and p.latch[0] == f
        if wants_latch and full:
            # 半路捎满了，锁定的召唤交还给派梯
            hc = self.book.get(p.latch)
            if hc is not None and hc.car == i:
                hc.car = None
            p.latch, wants_latch = None, False
        wants_hall = False
        if p.available_for_hall() and not full:
            if (f, d) in self.book:
                wants_hall = True
            else:
                od = opposite(d)
                hc = self.book.get((f, od))
                if hc is not None and hc.car == i and not p.ahead(f, d, self.hall_targets(i, f)):
                    wants_hall = True

        if wants_car or wants_vip or wants_latch or wants_hall:
            if wants_latch and not wants_vip and not p.ahead(f, d):
                ind = p.latch[1]
            else:
                ind = self.indicator(i, f, d)
            return self._stop(t, i, f, ind)

        extra = self.hall_targets(i)
        if p.ahead(f, d, extra) and legal:
            p.park_target = None
            return 'CONTINUE'
        if p.park_target is not None and not p.calls and not extra:
            if p.park_target != f and dir_toward(f, p.park_target) == d and legal:
                return 'CONTINUE'
            p.park_target = None
        return 'HALT'

    # ------------------------------------------------------------ 停着
    def when_idle(self, t, i, view):
        f = view.floor
        p = self.plans[i]

        if p.express is not None:
            nd = self.vip.express_direction(p, f)
            if nd is None:
                return self._open(t, i, f, self.indicator(i, f, NONE))
            return self._depart(t, i, f, nd, view)

        if f in p.calls:
            nd = p.pick_direction(f, self.hall_targets(i, f))
            return self._open(t, i, f, self.indicator(i, f, nd))
        if p.vip_pickup is not None and p.vip_pickup[0] == f:
            return self._open(t, i, f, p.vip_pickup[1])

        extra = self.hall_targets(i, exclude_floor=f)
        if p.available_for_hall() and not self.loads.is_full(i):
            if p.calls:
                order = [p.pick_direction(f)]
            else:
                order = [p.direction] + list(DIRS)
            for dd in order:
                if dd in DIRS and (f, dd) in self.book:
                    return self._open(t, i, f, dd)

        if p.calls or extra:
            nd = p.pick_direction(f, extra)
            if nd in DIRS and p.legal_step(f, nd):
                if not p.calls and p.latch is None and p.in_service:
                    self._latch_nearest(i, f, nd)
                return self._depart(t, i, f, nd, view)

        # 没事可做：待机
        if p.park_target is None:
            p.park_target = self.parking.target(t, i, self.plans, self.snapshot)
        if p.park_target is not None and p.park_target != f:
            nd = dir_toward(f, p.park_target)
            if p.legal_step(f, nd):
                if self.tm:
                    self.tm.bump('park_moves', car=i)
                return self._depart(t, i, f, nd, view)
        p.park_target = None
        p.direction = NONE
        return 'WAIT'

    def _latch_nearest(self, i, f, nd):
        own = [c for c in self.book.assigned_to(i) if dir_toward(f, c.floor) == nd]
        if not own:
            return
        c = min(own, key=lambda c: (abs(c.floor - f), c.floor))
        self.plans[i].latch = c.key
        if self.tm:
            self.tm.bump('latch', car=i)

    def _open(self, t, i, f, ind):
        r = self._stop(t, i, f, ind)
        return ('OPEN', r[1], r[2])

    def _depart(self, t, i, f, nd, view):
        p = self.plans[i]
        p.direction = nd
        if f == LOBBY and nd == UP:
            self.traffic.lobby_departure(t, view.load)
        return nd
