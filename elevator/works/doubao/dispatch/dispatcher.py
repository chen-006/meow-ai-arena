# -*- coding: utf-8 -*-
"""多因子派梯器。

每个调度秒，登记台里未派单（或锁定期满需要复评）的厅外召唤会在这里被打分派给
最合适的轿厢。评分由四类因子合成：
  1. 预估接驾时间（距离 + 沿途停靠折算 + 开关门）；
  2. 载重压力（越重的车越少派新活，避免"来了也装不下"）；
  3. 分区亲和（责任区里的召唤优先给责任梯）；
  4. 等待时长与 VIP 优待。
为了抑制多部梯来回抢单，派单有一个锁定窗口，窗口内只允许显著更优的候选改派。
"""
from typing import Dict, List, Optional

from . import config
from .building import BuildingProfile
from .registry import HallCallRegistry
from .traffic import TrafficEstimator
from .types import CarRuntime, Direction, HallCall, Mode


class Dispatcher:

    def __init__(self, building: BuildingProfile, registry: HallCallRegistry,
                 traffic: TrafficEstimator) -> None:
        self.building = building
        self.registry = registry
        self.traffic = traffic

    # ---------------- 预估接驾时间 ----------------
    def estimate_travel(self, car: CarRuntime, floor_now: int, call: HallCall) -> int:
        """从当前位置去接某个召唤，折算成秒（含沿途停靠代价）。"""
        target = call.floor
        base = self.building.travel_seconds(floor_now, target)
        # 沿途还要服务的点，每停一次折算停靠 + 一次开关门的代价
        waypoints = 0
        for f in car.service_floors():
            if f == floor_now or f == target:
                continue
            lo, hi = sorted((floor_now, target))
            if lo < f < hi:
                waypoints += 1
        base += waypoints * (config.SCAN_DWELL_PENALTY + config.DOOR_SECONDS * 2)
        # 门正开着，至少要把这次开关门走完
        base += car.holds_used * config.DOOR_SECONDS
        return base

    # ---------------- 载重压力 ----------------
    @staticmethod
    def load_pressure(car: CarRuntime, now: int) -> float:
        """0（空车）～1（逼近满载线）。"""
        avg = car.avg_load(now, config.TRAFFIC_WINDOW)
        live = max(avg, car.load_samples[-1][1] if car.load_samples else 0)
        return min(1.0, live / config.FULL_LOAD_KG)

    # ---------------- 单车评分 ----------------
    def score(self, car: CarRuntime, view, call: HallCall, now: int) -> float:
        travel = self.estimate_travel(car, view.floor, call)
        pressure = self.load_pressure(car, now)
        affinity = self.building.zone_affinity(car.index, call.floor)
        age = call.age(now)

        value = (config.W_TRAVEL * travel
                 + config.W_LOAD * pressure
                 + config.W_ZONE * affinity
                 - config.W_AGE * age)

        # VIP 优待：空车优先，顺路车次之，避免老板被满载车接走后一路甩不开
        if call.vip:
            if view.count == 0:
                value -= config.W_VIP_EMPTY
            else:
                same_way = (call.direction == car.direction
                            and self.building.is_ahead(view.floor, call.floor, car.direction))
                if same_way:
                    value -= config.W_VIP_DIRECT
        return value

    def eligible(self, car: CarRuntime, view, call: HallCall, now: int = 0, views=None) -> bool:
        """硬约束：报修车、已到群控满载线（或逼近硬件超载线）的车不接新单。

        满载车即使顺路也派不动——停了上不来人，反而拖慢召唤响应，
        因此在派单入口就排除，把机会让给另外两部车。
        """
        if car.maint:
            return False
        # 报修恢复防抖：修好后的一段宽限期内不参与派单，给机械自检留出时间，
        # 避免刚恢复就接到重单再次触发保护
        if car.maint_since > 0 and (now - car.maint_since) < config.MAINT_DRAIN_GRACE:
            return False
        if view.load >= config.FULL_LOAD_KG:
            return False
        if view.load >= config.CAPACITY_KG - config.MIN_RIDER_KG:
            return False
        if views is not None and view.count == 0:
            if any(v is not view and v.count > 0 for v in views):
                import sys as _s
                print('DBG exclude car=%s t=%d others=%s'
                      % (car.name, now, [v.count for v in views]), file=_s)
                return False
        return True

    # ---------------- 派单主流程 ----------------
    def assign_pending(self, now: int, cars: List[CarRuntime], views, mode: Mode) -> int:
        """处理一轮派单/复评，返回本轮发生的改派次数。"""
        reassignments = 0
        for call in self.registry.open_calls():
            candidates = [c for c in cars if self.eligible(c, views[c.index], call, now, views)]
            if not candidates:
                # 全都不可用（例如集体报修）：保持原派单，等下一轮再试
                continue
            ranked = sorted(candidates,
                            key=lambda c: (self.score(c, views[c.index], call, now),
                                           c.index))
            best = ranked[0]
            current = call.assigned
            if current is None:
                self.registry.assign(call, best.index, now)
                best.assignments.add(call.key)
                continue
            if current == best.index:
                continue
            # 老板层召唤一经派单即锁定给原车：老板在 20 楼的等待不能被群控抖动，
            # 也避免两辆车同时奔 20 楼、一辆接走老板后另一辆拿着残留派单空跑开门
            if call.floor == config.BOSS_FLOOR and not cars[current].maint:
                continue
            # 已派单给别的车：锁定期内、或原车已经快到场时，禁止抢单抖动
            cur_car = cars[current]
            locked = now - call.assign_tick < config.ASSIGN_LOCK_TICKS
            near = (self.building.distance(views[current].floor, call.floor) * config.MOVE_SECONDS
                    <= config.ARRIVE_NEAR_TICKS)
            if not cur_car.maint and (locked or near):
                continue
            gain = (self.score(cur_car, views[current], call, now)
                    - self.score(best, views[best.index], call, now))
            if cur_car.maint or gain >= config.REASSIGN_MARGIN:
                self._switch(call, cur_car, best, now)
                reassignments += 1
        return reassignments

    def _switch(self, call: HallCall, old: CarRuntime, new: CarRuntime, now: int) -> None:
        old.assignments.discard(call.key)
        new.assignments.add(call.key)
        self.registry.reassign(call, new.index, now)

    # ---------------- 报修协调 ----------------
    def handle_maintenance(self, car: CarRuntime) -> List[HallCall]:
        """报修车放弃所有未完成的厅外派单，交回登记台重新分配。"""
        freed = self.registry.drop_car(car.index)
        car.assignments.clear()
        return freed

    # ---------------- 召回归属 ----------------
    def pick_recall_car(self, cars: List[CarRuntime], views) -> Optional[int]:
        """多部车同时空闲时，选谁回停泊位：负载最轻（都空则编号最小），保证确定性。"""
        idle = [c for c in cars if not c.has_work() and not c.maint]
        if not idle:
            return None
        idle.sort(key=lambda c: (views[c.index].load, c.index))
        return idle[0].index
