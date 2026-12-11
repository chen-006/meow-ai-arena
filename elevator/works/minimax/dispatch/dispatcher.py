# -*- coding: utf-8 -*-
"""派梯：把厅外呼叫分给最合适的车。

每个 tick 重新算一遍（呼叫很少，三部车，算得过来）：
  1. 给每条可服务的呼叫打分——预计到达时间 + 载重 / 掉头 / 手上任务数的惩罚；
  2. 已经指派过的呼叫，只有新方案明显更好（超过 HYSTERESIS）才改派，防止抖动；
  3. 等太久的呼叫加派一部备车，谁先到谁接；
  4. 把最终结果同步到各车的任务表里。

打分只决定"谁去接"，不决定"到了开不开门"——后者由 motion 按呼叫簿现场判断，
所以就算派错了，只要车路过、车上还有空位，照样会停下来把人接走。
"""
from __future__ import annotations

from .config import (BACKUP_ETA, CAPACITY_KG, FULL_LOAD_KG, HYSTERESIS, LOBBY, MOVE_TICKS,
                     N_CARS, STARVE_TICKS, STOP_COST, UP, DOWN, W_FULL, W_LOAD, W_LOBBY,
                     W_REVERSE, W_TASKS, Mode)
from .util import ahead


class Dispatcher(object):
    """厅外呼叫 -> 电梯 的指派。"""

    def __init__(self, cars, board, vip, maint, capacity, traffic):
        self.cars = cars
        self.board = board
        self.vip = vip
        self.maint = maint
        self.capacity = capacity
        self.traffic = traffic
        self.replans = 0
        self.backups = 0

    # ------------------------------------------------------------ 主流程
    def replan(self, t, views):
        calls = [c for c in self.board.active() if c.servable()]
        counts = [0] * N_CARS
        for call in calls:
            if call.assigned is not None:
                counts[call.assigned] += 1
        for call in calls:
            self._plan_one(t, call, views, counts)
        self._sync_tasks(calls)
        for call in calls:
            self._maybe_backup(t, call, views)
        self._sync_tasks(calls)
        self.replans += 1

    def _plan_one(self, t, call, views, counts):
        best, best_score = None, None
        for i in range(N_CARS):
            if not self._eligible(i, views[i], call):
                continue
            score = self._score(t, call, i, views[i], counts)
            if best_score is None or score < best_score:
                best, best_score = i, score
        cur = call.assigned
        if cur is not None and cur != best and self._eligible(cur, views[cur], call):
            # 改派只看"车本身的条件"（到达时间、载重、掉头），不看手上任务数——
            # 任务数会随指派变化，用它比大小会让两部车来回抢同一条呼叫。
            if (self._base_score(call, cur, views[cur]) - self._base_score(call, best, views[best])
                    < HYSTERESIS):
                best = cur
        if best != cur:
            if cur is not None:
                counts[cur] -= 1
            if best is not None:
                counts[best] += 1
        call.assigned = best

    def _maybe_backup(self, t, call, views):
        """呼叫等太久了：再加派一部离得近的车。"""
        if call.backup is not None:
            if not self._eligible(call.backup, views[call.backup], call):
                call.backup = None
            elif call.backup == call.assigned:
                # 备车已经被改派成主责车了：这条呼叫等于没备车，重新挑一部
                call.backup = None
        if call.age(t) < STARVE_TICKS:
            return
        best, best_eta = None, None
        for i in range(N_CARS):
            if i == call.assigned or not self._eligible(i, views[i], call):
                continue
            eta = self._eta(views[i], self.cars[i], call)
            if best_eta is None or eta < best_eta:
                best, best_eta = i, eta
        if best is not None and best_eta <= BACKUP_ETA:
            call.backup = best
            self.backups += 1

    def _sync_tasks(self, calls):
        for st in self.cars:
            st.hall_tasks = set()
        for call in calls:
            if call.assigned is not None:
                self.cars[call.assigned].hall_tasks.add(call.key)
            if call.backup is not None and call.backup != call.assigned:
                self.cars[call.backup].hall_tasks.add(call.key)

    # ------------------------------------------------------------ 资格与打分
    def _eligible(self, i, view, call):
        st = self.cars[i]
        if not self.maint.available(i):
            return False
        if self.vip.is_express(i):
            return False
        if view.load >= FULL_LOAD_KG and view.floor == call.floor:
            # 满载的车就停在这一层：它腾不出位置，别把呼叫压在它身上
            return False
        return True

    def _score(self, t, call, i, view, counts):
        st = self.cars[i]
        score = self._base_score(call, i, view)
        mine = 1 if call.assigned == i else 0
        score += W_TASKS * max(0, counts[i] - mine)
        if self.traffic.mode == Mode.UPPEAK and call.floor == LOBBY and view.floor <= 3:
            score -= W_LOBBY
        return score

    def _base_score(self, call, i, view):
        """只看车本身：到达时间 + 载重 + 掉头。"""
        st = self.cars[i]
        score = self._eta(view, st, call)
        score += W_LOAD * (view.load / float(CAPACITY_KG))
        if view.load >= FULL_LOAD_KG:
            score += W_FULL
        if self._must_reverse(view, st, call):
            score += W_REVERSE
        return score

    def _must_reverse(self, view, st, call):
        """车正在往一个方向跑，呼叫却在它身后：得先跑完再掉头。"""
        if st.dir not in (UP, DOWN):
            return False
        if view.floor == call.floor:
            return False
        if st.dir == UP:
            return call.floor < view.floor
        return call.floor > view.floor

    # ------------------------------------------------------------ 预计到达时间
    def _eta(self, view, st, call):
        """估算这部车到 call.floor 开门要多久。"""
        f, target = view.floor, call.floor
        d = st.dir
        if view.state != 'MOVING' or d not in (UP, DOWN):
            return STOP_COST + MOVE_TICKS * abs(target - f)
        sign = 1 if d == UP else -1
        if (target - f) * sign >= 0:
            stops = self._stops_between(st, f, target, d)
            return MOVE_TICKS * abs(target - f) + STOP_COST * (stops + 1)
        far = self._farthest(st, f, d)
        if far is None:
            far = f
        stops = self._stops_between(st, f, far, d)
        return MOVE_TICKS * (abs(far - f) + abs(far - target)) + STOP_COST * (stops + 1)

    def _stops_between(self, st, f, target, d):
        """从 f 往 d 方向走到 target 之前，途中还要停几层。"""
        n = 0
        for x in st.car_calls:
            if x != target and ahead(f, x, d) and not ahead(target, x, d):
                n += 1
        for (x, cd) in st.hall_tasks:
            if cd == d and x != target and ahead(f, x, d) and not ahead(target, x, d):
                n += 1
        return n

    def _farthest(self, st, f, d):
        """当前方向上最远的一个任务楼层。"""
        best = None
        for x in st.car_calls:
            if ahead(f, x, d) and (best is None or (x > best if d == UP else x < best)):
                best = x
        for (x, cd) in st.hall_tasks:
            if cd == d and ahead(f, x, d) and (best is None or (x > best if d == UP else x < best)):
                best = x
        return best

    # ------------------------------------------------------------ 给运动层用
    def next_target(self, car, view, t):
        """空车下一步往哪层去接人；没有任务返回 None。"""
        st = self.cars[car]
        tasks = st.hall_tasks
        if not tasks:
            return None
        f = view.floor
        if st.dir == UP:
            ups = [x for (x, _) in tasks if x > f]
            if ups:
                return min(ups)
        elif st.dir == DOWN:
            downs = [x for (x, _) in tasks if x < f]
            if downs:
                return max(downs)
        return min((x for (x, _) in tasks), key=lambda x: (abs(x - f), x))

    def release(self, car):
        """这部车不再接单：把它名下的呼叫放回待派池。"""
        self.board.drop_assigned(car)
        self.cars[car].clear_tasks()
