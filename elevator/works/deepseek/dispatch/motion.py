# -*- coding: utf-8 -*-
"""轿厢运动与停靠决策。

模拟器只问两个问题：行驶到某层要不要停（at_floor），停着门关时下一步
做什么（when_idle）。这里负责把"车内请求 + 厅外任务 + 老板专程 + 维护
隔离 + 满载保护"翻译成停靠命令，并决定开门时的报站楼层和方向灯。

几个必须守住的现场规则：
- 报站楼层必须是轿厢实际所在层，否则乘客会提前下错；
- 老板上车后尽量直达，不为了普通任务中途停靠；
- 报修梯只送车上的人，不再接新客，开门应亮"停止服务"灯；
- 满载且无人下梯时不为厅外任务停靠，避免空开门。
"""
from . import config, zones
from .models import UP, DOWN, NONE, OUT, direction_to, opposite


class MotionPlanner:
    """把调度意图解释成电梯可执行的停靠/发车命令。"""

    def __init__(self, owner):
        self.owner = owner
        self.plans = owner.plans
        self.registry = owner.registry
        self.traffic = owner.traffic
        self.telemetry = owner.telemetry

    # ==================================================================
    # 行驶到站
    # ==================================================================
    def at_floor(self, t, index, view):
        plan = self.plans[index]
        floor = view.floor
        heading = UP if view.moving > 0 else DOWN
        plan.last_floor = floor

        if plan.maintenance:
            return self._arrive_maintenance(t, plan, view, floor, heading)

        if plan.priority_floor >= 0:
            return self._arrive_priority(t, plan, view, floor, heading)

        if plan.vip_targets:
            return self._arrive_vip(t, plan, view, floor, heading)

        return self._arrive_normal(t, plan, view, floor, heading)

    # ------------------------------------------------------------------
    # 维护隔离
    # ------------------------------------------------------------------
    def _arrive_maintenance(self, t, plan, view, floor, heading):
        """报修梯只服务车内乘客：目的地到了就开，否则继续/停下等指令。"""
        if floor in plan.calls or floor in plan.vip_targets:
            indicator = self._indicator(plan, floor, heading)
            return self._commit_stop(t, plan, view, floor, indicator,
                                     'maintenance_disembark', consume=False)
        if self._rider_ahead(plan, floor, heading):
            return 'CONTINUE'
        return 'HALT'

    # ------------------------------------------------------------------
    # VIP 专程接送
    # ------------------------------------------------------------------
    def _arrive_priority(self, t, plan, view, floor, heading):
        target = plan.priority_floor
        if floor == target:
            indicator = self._indicator(plan, floor, heading)
            return self._commit_stop(t, plan, view, floor, indicator,
                                     'vip_pickup', consume=True)
        # 目标在身后：先停到下一层再换向，不能越过顶/底。
        if (target > floor and heading == UP) or (target < floor and heading == DOWN):
            if target <= config.BOSS_FLOOR and target >= config.LOBBY:
                return 'CONTINUE'
        return 'HALT'

    def _arrive_vip(self, t, plan, view, floor, heading):
        """老板在车上时，只停老板的目的楼层。"""
        if floor in plan.vip_targets:
            indicator = self._indicator(plan, floor, heading)
            return self._commit_stop(t, plan, view, floor, indicator,
                                     'vip_dropoff', consume=True)
        # 顺路响应已经派给自己的厅外任务，减少老板下车后的空驶。
        rec = self.registry.active(floor, heading)
        if rec is not None and rec.car == plan.index:
            return self._commit_stop(t, plan, view, floor, heading,
                                     'vip_waypoint', consume=True)
        if self._target_ahead(plan.vip_targets, floor, heading):
            return 'CONTINUE'
        return 'HALT'

    # ------------------------------------------------------------------
    # 普通群控
    # ------------------------------------------------------------------
    def _arrive_normal(self, t, plan, view, floor, heading):
        # 车内有人要下：任何载重下都必须停。
        if floor in plan.calls:
            indicator = self._indicator(plan, floor, heading)
            return self._commit_stop(t, plan, view, floor, indicator,
                                     'car_call', consume=True)

        # 门开着才会有人下；这里先看厅外任务。
        here_same = self.registry.active(floor, heading)
        here_other = self.registry.active(floor, opposite(heading))

        if view.count >= config.MAX_BOARDING_COUNT:
            # 满载保护：即使任务已经派给自己，也不再为它停靠；
            # 交回任务池让其它轿厢接走，避免调度上"占着不办"。
            released = False
            for rec in (here_same, here_other):
                if rec is not None and rec.car == plan.index:
                    self.registry.decline(rec, plan.index, t)
                    released = True
            if released:
                plan.skips_full += 1
                self.telemetry.note_full_skip(plan.index, floor)
        else:
            # 同方向的厅外任务：方向灯就是当前行车方向。
            if here_same is not None and here_same.car == plan.index:
                return self._commit_stop(t, plan, view, floor, heading,
                                         'hall_same', consume=True)

            # 折返点的反方向任务：前方没有别的需求时才停。
            if (here_other is not None and here_other.car == plan.index
                    and not self._demand_ahead(plan, floor, heading)):
                return self._commit_stop(t, plan, view, floor, opposite(heading),
                                         'hall_reverse', consume=True)

        # 前方还有目标就继续，否则在本层变为待命，等待换向。
        if self._demand_ahead(plan, floor, heading):
            return 'CONTINUE'
        return 'HALT'

    # ==================================================================
    # 待命/发车
    # ==================================================================
    def when_idle(self, t, index, view):
        plan = self.plans[index]
        floor = view.floor
        plan.last_floor = floor
        plan.idle_ticks += 1

        if plan.maintenance:
            if floor in plan.calls or floor in plan.vip_targets:
                indicator = self._indicator(plan, floor, plan.heading)
                return self._commit_stop(t, plan, view, floor, indicator,
                                         'maintenance_idle', consume=False, opening=True)
            # 报修前已经上梯的乘客仍要送到：按车内目的地继续运行。
            riders = set(plan.calls) | set(plan.vip_targets)
            target = self._nearest(riders, floor, plan.heading)
            if target is not None and target != floor:
                return self._depart_toward(plan, floor, target)
            plan.heading = NONE
            plan.priority_floor = -1
            return 'WAIT'

        if plan.priority_floor >= 0:
            target = plan.priority_floor
            if target == floor:
                indicator = self._indicator(plan, floor, plan.heading)
                return self._commit_stop(t, plan, view, floor, indicator,
                                         'vip_pickup_idle', consume=True, opening=True)
            return self._depart_toward(plan, floor, target)

        if plan.vip_targets:
            if floor in plan.vip_targets:
                indicator = self._indicator(plan, floor, plan.heading)
                return self._commit_stop(t, plan, view, floor, indicator,
                                         'vip_dropoff_idle', consume=True, opening=True)
            target = self._nearest(plan.vip_targets, floor, plan.heading)
            if target is not None:
                return self._depart_toward(plan, floor, target)

        if floor in plan.calls:
            indicator = self._indicator(plan, floor, plan.heading)
            return self._commit_stop(t, plan, view, floor, indicator,
                                     'car_call_idle', consume=True, opening=True)

        # 停在本层且本层有自己的厅外任务：直接开门。
        here = [rec for rec in self.registry.assigned_to(index) if rec.floor == floor]
        if here and view.load >= config.SKIP_PICKUP_LOAD:
            for rec in here:
                self.registry.decline(rec, index, t)
                plan.skips_full += 1
            here = []
        if here:
            allowed = self._idle_hall_directions(plan, floor, here)
            # 和车内方向冲突的任务交回池子，避免开门后反复开合。
            for rec in here:
                if rec.direction not in allowed:
                    self.registry.decline(rec, index, t)
            if allowed:
                if plan.heading in allowed:
                    direction = plan.heading
                else:
                    direction = sorted(allowed)[0]
                return self._commit_stop(t, plan, view, floor, direction,
                                         'hall_idle', consume=True, opening=True)

        target = self._choose_target(plan, floor)
        if target is not None and target != floor:
            return self._depart_toward(plan, floor, target)

        target = self._parking_target(plan, floor, t)
        if target is not None and target != floor:
            return self._depart_toward(plan, floor, target)

        plan.heading = NONE
        return 'WAIT'

    # ==================================================================
    # 停靠执行
    # ==================================================================
    def _commit_stop(self, t, plan, view, floor, indicator, reason, consume=True, opening=False):
        """统一处理停靠副作用并返回模拟器命令。"""
        if indicator not in (UP, DOWN, NONE, OUT):
            indicator = NONE
        if consume and indicator != OUT:
            self.registry.consume(floor, indicator, t)
        plan.reset_after_drop(floor)
        plan.note_stop(indicator)
        self.telemetry.note_served(plan.index, floor)
        if opening:
            return ('OPEN', floor, indicator)
        return ('STOP', floor, indicator)

    # ------------------------------------------------------------------
    # 方向灯
    # ------------------------------------------------------------------
    def _indicator(self, plan, floor, heading):
        """决定开门时亮什么灯。

        方向灯不是装饰：乘客只会上方向相容的梯。规则是优先表示轿厢
        接下来要去的方向；如果本层有反方向任务而前方已无目标，则直接
        亮反方向，方便折返。
        """
        if plan.priority_floor == floor:
            dirs = self.registry.directions_at(floor)
            if heading in dirs:
                return heading
            if UP in dirs:
                return UP
            if DOWN in dirs:
                return DOWN
            return NONE

        if plan.vip_targets:
            if floor in plan.vip_targets:
                nxt = self._nearest(plan.vip_targets, floor, heading)
                if nxt is not None:
                    return direction_to(nxt - floor)
            return NONE

        if self._demand_ahead(plan, floor, heading):
            return heading
        other = opposite(heading)
        if self._demand_ahead(plan, floor, other):
            return other

        dirs = self.registry.directions_at(floor)
        if heading in dirs:
            return heading
        if other in dirs:
            return other
        return NONE

    # ==================================================================
    # 目标与需求
    # ==================================================================
    def _demand_ahead(self, plan, floor, direction):
        """该方向上（不含本层）是否还有任何值得继续走的目标。"""
        if direction == UP:
            for f in plan.calls:
                if f > floor:
                    return True
            for f in plan.vip_targets:
                if f > floor:
                    return True
            if plan.priority_floor > floor:
                return True
            for rec in self.registry.assigned_to(plan.index):
                if rec.floor > floor:
                    return True
            return False
        for f in plan.calls:
            if f < floor:
                return True
        for f in plan.vip_targets:
            if f < floor:
                return True
        if 0 < plan.priority_floor < floor:
            return True
        for rec in self.registry.assigned_to(plan.index):
            if rec.floor < floor:
                return True
        return False

    def _rider_ahead(self, plan, floor, direction):
        """只统计车内乘客的目的楼层（维护时不再理会厅外任务）。"""
        if direction == UP:
            return any(f > floor for f in plan.calls) or any(f > floor for f in plan.vip_targets)
        return any(f < floor for f in plan.calls) or any(f < floor for f in plan.vip_targets)

    def _idle_hall_directions(self, plan, floor, here):
        """待命开门时允许服务的厅外方向。

        如果轿厢马上要向上走（车内有更高层请求），就不应该在本层开门
        接反方向的乘客；否则乘客会上错方向，门也会反复开合。
        """
        up_work = any(f > floor for f in plan.calls)
        down_work = any(f < floor for f in plan.calls)
        if up_work and not down_work:
            allowed = {UP}
        elif down_work and not up_work:
            allowed = {DOWN}
        else:
            allowed = {UP, DOWN}
        dirs = {rec.direction for rec in here}
        return allowed & dirs

    def _target_ahead(self, targets, floor, direction):
        if direction == UP:
            return any(f > floor for f in targets)
        return any(f < floor for f in targets)

    def _nearest(self, targets, floor, heading):
        """在目标集合里挑一个最近的；同距时优先当前方向。"""
        if not targets:
            return None
        best = None
        best_key = None
        for f in sorted(targets):
            dist = abs(f - floor)
            forward = 0
            if heading == UP and f > floor:
                forward = 0
            elif heading == DOWN and f < floor:
                forward = 0
            else:
                forward = 1
            key = (dist, forward, f)
            if best_key is None or key < best_key:
                best_key = key
                best = f
        return best

    def _choose_target(self, plan, floor):
        """没有 VIP 业务时，从所有已承诺的目标里挑下一站。"""
        cand = set()
        for f in plan.calls:
            cand.add(f)
        for f in plan.vip_targets:
            cand.add(f)
        if plan.priority_floor >= 0:
            cand.add(plan.priority_floor)
        for rec in self.registry.assigned_to(plan.index):
            cand.add(rec.floor)
        cand.discard(floor)
        if not cand:
            return None
        return self._nearest(cand, floor, plan.heading)

    def _depart_toward(self, plan, floor, target):
        if target == floor:
            return 'WAIT'
        if target > floor:
            if floor >= config.BOSS_FLOOR:
                return 'WAIT'
            plan.heading = UP
            plan.idle_ticks = 0
            return 'UP'
        if floor <= config.LOBBY:
            return 'WAIT'
        plan.heading = DOWN
        plan.idle_ticks = 0
        return 'DOWN'

    # ==================================================================
    # 分区待机
    # ==================================================================
    def _parking_target(self, plan, floor, t):
        """没有任务时的待机策略。

        早高峰所有梯回大堂待命；平峰按分区回到各自的守备层，避免三台
        梯一起挤在大堂，楼上要车时再从底层长途奔袭。
        """
        if plan.maintenance:
            return None
        if self.traffic.peak_mode:
            if plan.idle_ticks >= config.PEAK_PARK_TICKS and floor != config.LOBBY:
                return config.LOBBY
            return None
        if plan.idle_ticks < config.IDLE_PARK_TICKS:
            return None
        target = zones.standby_floor(plan.index)
        if target >= config.BOSS_FLOOR:
            target = config.BOSS_FLOOR - 1
        return target

    # ==================================================================
    # 门与显示
    # ==================================================================
    def door_open(self, t, index, view):
        """门开着时不再人为拖延：模拟器已经保证最后一人进出后还有停留。"""
        return 'CLOSE'

    def current_floor(self, index, view):
        return view.floor
