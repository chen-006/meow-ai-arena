# -*- coding: utf-8 -*-
"""多因子派梯评分、厅外呼叫池与全局动态重均衡模块。

综合估计到达时间（ETA）、对在梯乘客造成的边际延误、同向顺路奖励、载重利用惩罚、
分区亲和度、防扎堆惩罚、早高峰大堂偏置以及饥饿老化升级，持续维护每条厅外呼叫的
最优轿厢指派；并结合迟滞防抖与高龄呼叫锁定抑制频繁改派引起的震荡。
"""
from __future__ import annotations

from typing import Dict, List, Optional, Set, Tuple

from .constants import (
    DEFAULT_CONFIG,
    DIR_DOWN,
    DIR_NONE,
    DIR_UP,
    DOOR_CLOSE_SEC,
    DOOR_DWELL_SEC,
    DOOR_OPEN_SEC,
    DispatchConfig,
    EXEC_FLOOR,
    LOBBY_FLOOR,
    MODE_UPPEAK,
    MOVE_SEC_PER_FLOOR,
    PriorityTier,
    STATE_CLOSING,
    STATE_IDLE,
    STATE_MOVING,
    STATE_OPEN,
    STATE_OPENING,
    STOP_OVERHEAD_SEC,
    direction_sign,
    opposite_direction,
)
from .load_model import LoadEstimator
from .models import CarState, HallCall, HallKey
from .traffic import TrafficAnalyzer
from .zoning import ZoningPlanner


class AssignmentPlanner:
    """厅外呼叫管理与多因子派梯优化器。"""

    def __init__(
        self,
        load_model: LoadEstimator,
        traffic: TrafficAnalyzer,
        zoning: ZoningPlanner,
        config: DispatchConfig = DEFAULT_CONFIG,
    ) -> None:
        self.load_model = load_model
        self.traffic = traffic
        self.zoning = zoning
        self.config = config

        self.calls: Dict[HallKey, HallCall] = {}
        self._last_rebalance_tick: int = -100
        self.total_served_calls: int = 0
        self.total_reassignments: int = 0

    # ---------- 呼叫池操作 ----------

    def register_call(self, tick: int, floor: int, direction: str, vip: bool) -> HallCall:
        """登记或刷新厅外呼叫；重复按键保留最初等待时间戳以准确计算老化时长。"""
        key: HallKey = (floor, direction)
        existing = self.calls.get(key)
        if existing is not None:
            existing.last_seen = tick
            existing.press_count += 1
            if vip:
                existing.vip = True
                existing.tier = PriorityTier.EXECUTIVE
            return existing

        call = HallCall(
            floor=floor,
            direction=direction,
            first_seen=tick,
            last_seen=tick,
            vip=vip,
            press_count=1,
            tier=PriorityTier.EXECUTIVE if vip else PriorityTier.STANDARD,
        )
        self.calls[key] = call
        return call

    def mark_served(
        self,
        floor: int,
        indicator: str,
        cars: List[CarState],
    ) -> List[HallCall]:
        """轿厢开门熄灯时清除对应方向的活跃呼叫及所有轿厢的关联指派。"""
        dirs: Tuple[str, ...]
        if indicator == DIR_NONE:
            dirs = (DIR_UP, DIR_DOWN)
        elif indicator in (DIR_UP, DIR_DOWN):
            dirs = (indicator,)
        else:
            return []

        removed: List[HallCall] = []
        for d in dirs:
            key = (floor, d)
            call = self.calls.pop(key, None)
            if call is not None:
                removed.append(call)
                self.total_served_calls += 1
            for c in cars:
                c.assigned_halls.discard(key)
        return removed

    def release_car_assignments(self, car_idx: int, cars: List[CarState]) -> None:
        """当轿厢进入报修或被 VIP 征用时，释放其名下全部普通厅外指派以便改派。"""
        cars[car_idx].assigned_halls.clear()
        for call in self.calls.values():
            if call.assigned_car == car_idx:
                call.assigned_car = None
                call.assigned_at = -1

    def release_single_call(self, key: HallKey, cars: List[CarState]) -> None:
        """当轿厢因满载直通等原因跳过某条已指派呼叫时，解除其单条绑定。"""
        call = self.calls.get(key)
        if call is not None:
            if call.assigned_car is not None:
                cars[call.assigned_car].assigned_halls.discard(key)
            call.assigned_car = None
            call.assigned_at = -1
            call.locked = False

    def has_call(self, floor: int, direction: str) -> bool:
        return (floor, direction) in self.calls

    def has_any_call_at(self, floor: int) -> bool:
        return (floor, DIR_UP) in self.calls or (floor, DIR_DOWN) in self.calls

    def has_unassigned_upper_calls(self) -> bool:
        for (f, _), call in self.calls.items():
            if f > LOBBY_FLOOR and call.assigned_car is None and not call.vip:
                return True
        return False

    def active_count(self) -> int:
        return len(self.calls)

    # ---------- 老化升级与全局重均衡 ----------

    def update_aging_tiers(self, tick: int) -> None:
        """更新每条呼叫的等待分级，对超时高龄呼叫施加指派锁定防止反复改派抖动。"""
        for call in self.calls.values():
            if call.vip:
                call.tier = PriorityTier.EXECUTIVE
                continue
            age = call.age(tick)
            if age >= self.config.starvation_lock_sec:
                call.tier = PriorityTier.STARVATION
                if call.assigned_car is not None:
                    call.locked = True
            elif age >= self.config.starvation_warn_sec:
                call.tier = PriorityTier.ELEVATED
            else:
                call.tier = PriorityTier.STANDARD

    def rebalance(
        self,
        tick: int,
        cars: List[CarState],
        views,
        vip_busy_cars: Set[int],
        force: bool = False,
    ) -> None:
        """周期性或事件驱动重算全部普通厅外呼叫的最优轿厢指派。"""
        self.update_aging_tiers(tick)
        if not force and tick - self._last_rebalance_tick < self.config.rebalance_interval_sec:
            # 即使未到重均衡周期，若有尚未指派的普通呼叫也应立即派梯
            if not any(c.assigned_car is None and not c.vip and not c.locked for c in self.calls.values()):
                return
        self._last_rebalance_tick = tick

        # 先按优先级（高龄饥饿优先）与到达先后排序，确保长等待呼叫优先获得最近空梯
        ordered_calls = sorted(
            self.calls.values(),
            key=lambda c: (-int(c.tier), c.first_seen, c.floor, c.direction),
        )

        # 清理失效的轿厢归属以便重排
        for call in ordered_calls:
            if call.vip:
                continue
            if call.locked:
                continue
            cid = call.assigned_car
            if cid is not None:
                car = cars[cid]
                if (
                    car.is_maint_active
                    or cid in vip_busy_cars
                    or not self.load_model.can_accept_hall_call(car, views[cid], call.floor)
                ):
                    car.assigned_halls.discard(call.key)
                    call.assigned_car = None
                    call.assigned_at = -1

        for call in ordered_calls:
            if call.vip:
                continue
            if call.floor == EXEC_FLOOR:
                continue
            if call.locked:
                continue

            cur_cid = call.assigned_car
            # 距目标楼层极近时保持粘性，避免临门一脚改派
            if cur_cid is not None:
                cur_car = cars[cur_cid]
                if (
                    not cur_car.is_maint_active
                    and cur_cid not in vip_busy_cars
                    and abs(views[cur_cid].floor - call.floor) <= self.config.commit_lock_distance
                    and self.load_model.can_accept_hall_call(cur_car, views[cur_cid], call.floor)
                ):
                    continue

            scored: List[Tuple[float, int]] = []
            for car in cars:
                if car.is_maint_active or car.index in vip_busy_cars or car.has_vip_riders:
                    continue
                v = views[car.index]
                if not self.load_model.can_accept_hall_call(car, v, call.floor):
                    continue
                cost = self.score_car_for_call(tick, car, v, call, cars, views)
                scored.append((cost, car.index))

            if not scored:
                continue
            scored.sort()
            best_cost, best_cid = scored[0]

            if cur_cid is None:
                self._bind_call(tick, call, best_cid, cars)
            elif cur_cid != best_cid:
                cur_score = self._find_score(scored, cur_cid)
                # 满足改派迟滞门槛才切换归属，降低系统震荡
                margin = self.config.reassign_margin_sec
                if call.tier == PriorityTier.ELEVATED:
                    margin *= 0.5
                if cur_score is None or best_cost + margin < cur_score:
                    cars[cur_cid].assigned_halls.discard(call.key)
                    self._bind_call(tick, call, best_cid, cars)
                    self.total_reassignments += 1

    def _bind_call(self, tick: int, call: HallCall, car_idx: int, cars: List[CarState]) -> None:
        call.assigned_car = car_idx
        call.assigned_at = tick
        cars[car_idx].assigned_halls.add(call.key)
        cars[car_idx].park_target = None

    @staticmethod
    def _find_score(scored: List[Tuple[float, int]], car_idx: int) -> Optional[float]:
        for cost, cid in scored:
            if cid == car_idx:
                return cost
        return None

    # ---------- 多因子派梯打分核心 ----------

    def score_car_for_call(
        self,
        tick: int,
        car: CarState,
        view,
        call: HallCall,
        cars: List[CarState],
        views,
    ) -> float:
        """评估将某条厅外呼叫分配给指定轿厢的综合成本（越低越优）。"""
        eta = self.estimate_eta(car, view, call.floor, call.direction)
        marginal = self._estimate_marginal_delay(car, view, call)
        load_pen = self.load_model.load_penalty(car, view, call.floor)

        score = (
            self.config.eta_weight * eta
            + self.config.marginal_delay_weight * marginal
            + load_pen
        )

        # 同楼层顺路重合奖励（已计划停靠该楼层）
        if call.floor in car.car_calls:
            score -= self.config.coincidence_bonus

        # 方向一致顺路奖励
        eff_dir = self._effective_direction(car, view)
        if eff_dir == call.direction and self._is_ahead_or_here(view.floor, call.floor, eff_dir):
            score -= self.config.direction_alignment_bonus

        # 分区亲和度奖励（高龄呼叫弱化分区束缚，优先速度）
        if call.tier == PriorityTier.STANDARD and self.zoning.floor_in_car_zone(car.index, call.floor):
            score -= self.config.zone_affinity_bonus

        # 早高峰大堂偏置：优先用靠近大堂的空闲梯响应 1 楼呼叫
        if (
            self.traffic.explicit_mode == MODE_UPPEAK
            and call.floor == LOBBY_FLOOR
            and call.direction == DIR_UP
            and view.count == 0
            and view.floor <= 4
        ):
            score -= self.config.uppeak_lobby_bonus

        # 负载均衡与防扎堆惩罚
        other_assigned = len(car.assigned_halls - {call.key})
        score += other_assigned * 2.8

        for other in cars:
            if other.index == car.index or other.is_maint_active:
                continue
            ov = views[other.index]
            if (
                abs(ov.floor - view.floor) <= 1
                and ov.moving == view.moving
                and ov.moving != 0
                and other.assigned_halls
            ):
                score += self.config.bunching_penalty * 0.4

        # 饥饿老化加权：等待越久，对短 ETA 梯的敏感度越高
        age = call.age(tick)
        if age >= self.config.starvation_warn_sec:
            score += eta * 0.35

        # 轻微偏向已有确定性编号次序打破完全平局
        score += car.index * 0.01
        return score

    def estimate_eta(
        self,
        car: CarState,
        view,
        target_floor: int,
        target_dir: str,
    ) -> float:
        """按标准 SCAN/LOOK 扫掠轨迹估算轿厢到达 (target_floor, target_dir) 的时间（秒）。"""
        cur_floor = view.floor
        base_delay = self._state_startup_delay(view)

        if cur_floor == target_floor:
            if view.state in (STATE_OPENING, STATE_OPEN) and view.indicator in (DIR_NONE, target_dir):
                return 0.0
            if view.state == STATE_IDLE and not car.has_car_stops:
                return float(DOOR_OPEN_SEC)

        eff_dir = self._effective_direction(car, view)
        if eff_dir == DIR_NONE:
            return base_delay + abs(target_floor - cur_floor) * MOVE_SEC_PER_FLOOR

        stops_same = self._collect_stops_in_dir(car, cur_floor, eff_dir)
        sign = direction_sign(eff_dir)

        # 情况 1：目标与当前扫掠方向一致且位于前方
        if eff_dir == target_dir and (target_floor - cur_floor) * sign >= 0:
            if cur_floor == target_floor and view.state == STATE_MOVING:
                # 已处于同层行驶态，需先完成当前扫掠再回绕
                pass
            else:
                inter_stops = sum(
                    1 for f in stops_same
                    if (f - cur_floor) * sign > 0 and (target_floor - f) * sign > 0
                )
                return base_delay + abs(target_floor - cur_floor) * MOVE_SEC_PER_FLOOR + inter_stops * STOP_OVERHEAD_SEC

        # 计算当前扫掠端点
        far_same = self._farthest_in_dir(stops_same, cur_floor, eff_dir)
        leg1_dist = abs(far_same - cur_floor)
        leg1_stops = sum(1 for f in stops_same if (f - cur_floor) * sign > 0)
        t_leg1 = base_delay + leg1_dist * MOVE_SEC_PER_FLOOR + leg1_stops * STOP_OVERHEAD_SEC

        rev_dir = opposite_direction(eff_dir)
        rev_sign = direction_sign(rev_dir)
        all_other_stops = set(car.car_calls.keys()) | {f for f, _ in car.assigned_halls}

        # 情况 2：反方向扫掠即可顺路接走
        if target_dir == rev_dir and (target_floor - far_same) * rev_sign >= 0:
            inter_rev = sum(
                1 for f in all_other_stops
                if (f - far_same) * rev_sign > 0 and (target_floor - f) * rev_sign > 0
            )
            return t_leg1 + abs(target_floor - far_same) * MOVE_SEC_PER_FLOOR + inter_rev * STOP_OVERHEAD_SEC

        # 情况 3：需折返至另一端点后再折返同向
        far_rev = self._farthest_in_dir(all_other_stops | {target_floor}, far_same, rev_dir)
        leg2_dist = abs(far_rev - far_same)
        leg3_dist = abs(target_floor - far_rev)
        return t_leg1 + (leg2_dist + leg3_dist) * MOVE_SEC_PER_FLOOR + max(1, len(all_other_stops)) * (STOP_OVERHEAD_SEC * 0.5)

    def _estimate_marginal_delay(self, car: CarState, view, call: HallCall) -> float:
        """估算新增一次停靠对当前轿内乘客造成的总附加时间损耗。"""
        if view.count == 0 or call.floor in car.car_calls:
            return 0.0
        eff_dir = self._effective_direction(car, view)
        if eff_dir == DIR_NONE:
            return 0.0
        sign = direction_sign(eff_dir)
        riders_beyond = sum(1 for f in car.car_calls if (f - call.floor) * sign > 0)
        if riders_beyond == 0:
            return 0.0
        return float(riders_beyond) * (STOP_OVERHEAD_SEC * 0.45)

    @staticmethod
    def _state_startup_delay(view) -> float:
        if view.state == STATE_IDLE:
            return 0.0
        if view.state == STATE_MOVING:
            return 1.0
        if view.state == STATE_OPENING:
            return float(DOOR_OPEN_SEC + DOOR_DWELL_SEC + DOOR_CLOSE_SEC)
        if view.state == STATE_OPEN:
            return float(DOOR_DWELL_SEC + DOOR_CLOSE_SEC)
        if view.state == STATE_CLOSING:
            return float(DOOR_CLOSE_SEC)
        return 0.0

    @staticmethod
    def _effective_direction(car: CarState, view) -> str:
        if view.moving > 0:
            return DIR_UP
        if view.moving < 0:
            return DIR_DOWN
        if car.service_dir in (DIR_UP, DIR_DOWN) and (car.has_car_stops or car.assigned_halls):
            return car.service_dir
        if car.car_calls:
            if any(f > view.floor for f in car.car_calls):
                return DIR_UP
            if any(f < view.floor for f in car.car_calls):
                return DIR_DOWN
        return DIR_NONE

    @staticmethod
    def _is_ahead_or_here(cur_floor: int, target_floor: int, direction: str) -> bool:
        if direction == DIR_UP:
            return target_floor >= cur_floor
        if direction == DIR_DOWN:
            return target_floor <= cur_floor
        return False

    @staticmethod
    def _collect_stops_in_dir(car: CarState, cur_floor: int, direction: str) -> Set[int]:
        sign = direction_sign(direction)
        stops: Set[int] = set()
        for f in car.car_calls:
            if (f - cur_floor) * sign > 0:
                stops.add(f)
        for f, d in car.assigned_halls:
            if (f - cur_floor) * sign > 0 and d == direction:
                stops.add(f)
        return stops

    @staticmethod
    def _farthest_in_dir(stops: Set[int], cur_floor: int, direction: str) -> int:
        if not stops:
            return cur_floor
        if direction == DIR_UP:
            return max(max(stops), cur_floor)
        if direction == DIR_DOWN:
            return min(min(stops), cur_floor)
        return cur_floor

    def can_opportunistic_pickup(self, car: CarState, floor: int, direction: str) -> bool:
        """判断行驶中的轿厢是否可顺路捎带某条厅外呼叫（不抢占已锁定的他梯高龄单）。"""
        call = self.calls.get((floor, direction))
        if call is None:
            return False
        if call.vip:
            return False
        if call.locked and call.assigned_car != car.index:
            return False
        return True
