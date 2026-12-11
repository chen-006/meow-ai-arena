# -*- coding: utf-8 -*-
"""运动层：每部车每一秒到底怎么动。

三个入口对应硬件的三个回调：
  at_floor   行驶中到了一层 —— 停不停、报哪一层、方向灯怎么打；
  when_idle  停着门关着     —— 开门、出发、还是原地等；
  door_open  门开着人走完了 —— 关门还是再等一会儿。

停靠判断的几条硬规矩：
  * 车内有人要去这层：停；
  * 报修车：只下车不上人，方向灯一律 OUT；
  * 老板在车上（专梯）：只停老板的目的层，中途一概不停；
  * 满载：不为厅外呼叫开门（停了也上不去）；
  * 老板层：车上没有老板要去、也没有老板在等，就不许在 20 楼开门。
"""
from __future__ import annotations

from .config import (BOSS_FLOOR, DIRECTIONS, FLOORS, FULL_LOAD_KG, MAX_HOLD_TICKS, NONE,
                     OUT, UP, DOWN)
from .util import ahead, opposite, step_of


class MotionPlanner(object):
    """把派梯结果翻译成每部车的动作。"""

    def __init__(self, cars, board, vip, maint, capacity, dispatcher, sector, traffic,
                 telemetry, history):
        self.cars = cars
        self.board = board
        self.vip = vip
        self.maint = maint
        self.capacity = capacity
        self.dispatcher = dispatcher
        self.sector = sector
        self.traffic = traffic
        self.telemetry = telemetry
        self.history = history

    # ============================================================ 行驶中到层
    def at_floor(self, t, car, view):
        st = self.cars[car]
        f = view.floor
        d = UP if view.moving > 0 else DOWN
        self._leave_last_stop(st, view)
        self._count_run(st, view)
        st.dir = d
        st.idle_since = None
        if self._gate_ok(st, f) and self._want_stop(t, st, view, f, d):
            return self._open(t, st, view, f, d, True)
        self._give_up(st, f, d)
        if self._work_ahead(st, f, d):
            nxt = f + step_of(d)
            if 1 <= nxt <= FLOORS:
                return 'CONTINUE'
        return 'HALT'

    # ============================================================ 停着
    def when_idle(self, t, car, view):
        st = self.cars[car]
        f = view.floor
        self._leave_last_stop(st, view)
        self._count_run(st, view)
        if st.idle_since is None:
            st.idle_since = t
        if self.vip.is_express(car):
            return self._express_move(t, st, view)
        if f in st.car_calls:
            return self._open(t, st, view, f, st.dir, False)
        if self.maint.in_drain(car):
            return self._drain_move(t, st, view)
        call = self._call_here(st, view, f)
        if call is not None:
            return self._open(t, st, view, f, st.dir, False)
        target = self._next_car_call(st, f)
        if target is not None:
            st.dir = UP if target > f else DOWN
            return st.dir
        target = self.dispatcher.next_target(car, view, t)
        if target is not None and target != f:
            d = UP if target > f else DOWN
            st.dir = d
            return d
        park = self.sector.parking_target(t, car, view, st, self.board)
        if park is not None and park != f:
            d = UP if park > f else DOWN
            st.dir = d
            return d
        st.dir = NONE
        return 'WAIT'

    # ============================================================ 门开着
    def door_open(self, t, car, view):
        st = self.cars[car]
        if view.count < st.min_count:
            st.min_count = view.count
        # 这一停期间先下车、后上车：人数的谷底就是"下完了、还没上"的那一刻。
        # door_open 可能在门开着的时候被叫好几次，所以只报增量，不重复记。
        alighted = st.count_seen - st.min_count
        if alighted > st.alighted_seen:
            self.history.note_alighting(t, view.floor, alighted - st.alighted_seen)
            st.alighted_seen = alighted
        boarded = view.count - st.min_count
        if boarded > st.boarded_seen:
            gained = boarded - st.boarded_seen
            st.boarded_seen = boarded
            st.boardings += gained
            self.board.on_boarded(view.floor, view.indicator, gained)
            self.history.note_boarding(t, view.floor, gained)
        if self.maint.apply_pending(car):
            self.enter_drain(st)
            return 'CLOSE'
        if self.maint.in_drain(car) or self.vip.is_express(car):
            return 'CLOSE'
        if t < st.last_stop_t + MAX_HOLD_TICKS and boarded > 0:
            waiting = self.board.queue_at(view.floor, view.indicator)
            if waiting > 0 and view.load < FULL_LOAD_KG:
                return 'HOLD'
        return 'CLOSE'

    # ============================================================ 报修
    def enter_drain(self, st):
        """这部车进入"送完为止"：名下的厅外任务全部放回待派池。"""
        st.drain = True
        self.dispatcher.release(st.index)

    def leave_drain(self, st):
        st.drain = False

    # ============================================================ 停不停
    def _want_stop(self, t, st, view, f, d):
        if self.vip.is_express(st.index):
            # 专梯：只停老板的目的层
            return self.vip.going_to(st.index, f)
        if f in st.car_calls:
            return True
        if self.maint.in_drain(st.index):
            return False
        same = self.board.pickup(f, d)
        if same is not None and self.capacity.may_board(view, same):
            return True
        if not self._work_ahead(st, f, d):
            other = self.board.pickup(f, opposite(d))
            if other is not None and self.capacity.may_board(view, other):
                return True
        return False

    def _call_here(self, st, view, f):
        """本层有没有能接的厅外呼叫。

        只有"接了之后这部车真的会往那个方向走"才接：反方向还有事没送完时，
        先去送那边，回头再来接这一层的人。
        """
        for d in (UP, DOWN):
            call = self.board.pickup(f, d)
            if call is None or not self.capacity.may_board(view, call):
                continue
            if self._work_ahead(st, f, opposite(d)):
                continue
            return call
        return None

    def _gate_ok(self, st, f):
        """老板层门禁：20 楼只对老板开门。"""
        if f != BOSS_FLOOR:
            return True
        if self.vip.going_to(st.index, BOSS_FLOOR):
            return True
        return self.board.vip_waiting(BOSS_FLOOR)

    # ============================================================ 前面还有没有事
    def _work_ahead(self, st, f, d):
        if self.vip.is_express(st.index):
            return any(ahead(f, x, d) for x in self.vip.targets(st.index))
        for x in st.car_calls:
            if ahead(f, x, d):
                return True
        if self.maint.in_drain(st.index):
            return False
        for (x, _) in st.hall_tasks:
            if ahead(f, x, d):
                return True
        return False

    def _work_behind(self, st, f, d):
        back = opposite(d)
        if self.vip.is_express(st.index):
            return any(ahead(f, x, back) for x in self.vip.targets(st.index))
        for x in st.car_calls:
            if ahead(f, x, back):
                return True
        if self.maint.in_drain(st.index):
            return False
        for (x, _) in st.hall_tasks:
            if ahead(f, x, back):
                return True
        return False

    def _next_car_call(self, st, f):
        """车上还有人要送：下一站去哪层。"""
        if not st.car_calls:
            return None
        ups = [x for x in st.car_calls if x > f]
        downs = [x for x in st.car_calls if x < f]
        if ups and (not downs or st.dir != DOWN):
            return min(ups)
        if downs:
            return max(downs)
        if ups:
            return min(ups)
        return None

    def _give_up(self, st, f, d):
        """路过自己名下的呼叫却没停（满载、门禁）：放回待派池让别人接。"""
        call = self.board.get(f, d)
        if call is not None and call.assigned == st.index:
            call.assigned = None
            st.hall_tasks.discard(call.key)

    # ============================================================ 开门
    def _open(self, t, st, view, f, d, moving):
        ind = self._indicator(st, view, f, d)
        st.car_calls.pop(f, None)
        self.vip.alight_all(st.index, f)
        self._retire(t, st, f, ind)
        st.note_stop(t, f, view)
        if ind in (UP, DOWN):
            st.dir = ind
        self.telemetry.on_stop(t, st, view, ind)
        return ('STOP' if moving else 'OPEN', f, ind)

    def _retire(self, t, st, f, ind):
        """车在这一层开了门：把这次开门接走的厅外呼叫销账。

        OUT（报修 / 专梯）不接人，灯也不熄，呼叫原样留着。
        """
        if ind == OUT:
            return
        for d in DIRECTIONS:
            call = self.board.get(f, d)
            if call is None:
                continue
            self.board.retire(call, t)
            self.telemetry.on_retire(t, call)

    def _indicator(self, st, view, f, d):
        """这次开门方向灯怎么打。"""
        if self.maint.in_drain(st.index) or self.vip.is_express(st.index):
            return OUT
        up_here = self.board.pickup(f, UP) is not None
        dn_here = self.board.pickup(f, DOWN) is not None
        if d in (UP, DOWN):
            if self._work_ahead(st, f, d):
                return d
            if up_here and dn_here:
                return NONE
            if up_here:
                return UP
            if dn_here:
                return DOWN
            if self._work_behind(st, f, d):
                return opposite(d)
            return d
        if up_here and dn_here:
            return NONE
        if up_here:
            return UP
        if dn_here:
            return DOWN
        if self._work_ahead(st, f, UP):
            return UP
        if self._work_ahead(st, f, DOWN):
            return DOWN
        return NONE

    # ============================================================ 特殊运行状态
    def _express_move(self, t, st, view):
        """专梯：直奔老板的目的层。"""
        f = view.floor
        targets = self.vip.targets(st.index)
        if f in targets:
            return self._open(t, st, view, f, st.dir, False)
        ups = [x for x in targets if x > f]
        downs = [x for x in targets if x < f]
        if ups and (not downs or st.dir != DOWN):
            st.dir = UP
            return UP
        if downs:
            st.dir = DOWN
            return DOWN
        if ups:
            st.dir = UP
            return UP
        return 'WAIT'

    def _drain_move(self, t, st, view):
        """报修车：把车上的人送完为止。"""
        f = view.floor
        target = self._next_car_call(st, f)
        if target is None:
            st.dir = NONE
            return 'WAIT'
        st.dir = UP if target > f else DOWN
        return st.dir

    # ============================================================ 记账
    def _leave_last_stop(self, st, view):
        """车已经离开上一次停靠层。"""
        if st.last_stop_floor is not None and st.last_stop_floor != view.floor:
            st.last_stop_floor = None

    def _count_run(self, st, view):
        if st.last_floor != view.floor:
            st.floors_run += abs(view.floor - st.last_floor)
            st.last_floor = view.floor
