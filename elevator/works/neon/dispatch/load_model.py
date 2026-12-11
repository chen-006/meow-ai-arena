# -*- coding: utf-8 -*-
"""轿厢载重估计与沿程负载预测模块。

基于实时称重快照、人数变化和指数滑动平均单人体重，预测轿厢沿当前扫掠方向
到达各未来楼层时的预期载重，用于派梯容量准入判定和满载直通（bypass）决策。
"""
from __future__ import annotations

from typing import Dict

from .constants import (
    DEFAULT_CONFIG,
    DEFAULT_RIDER_KG,
    DIR_DOWN,
    DIR_NONE,
    DIR_UP,
    DispatchConfig,
    FULL_LOAD_KG,
    HEAVY_LOAD_KG,
    LOBBY_FLOOR,
    MAX_RIDER_KG,
    MIN_RIDER_KG,
    NUM_FLOORS,
    RATED_CAPACITY_KG,
    direction_sign,
)
from .models import CarState


class LoadEstimator:
    """载重状态追踪与沿程容量预测器。"""

    def __init__(self, config: DispatchConfig = DEFAULT_CONFIG) -> None:
        self.config = config

    def on_car_call_recorded(
        self,
        car: CarState,
        view,
        floor: int,
        is_new_stop: bool,
    ) -> None:
        """轿内新增或重复按层时刷新实测体重均值与沿程负载缓存。"""
        delta_count = view.count - car.observed_count
        delta_load = view.load - car.observed_load
        if delta_count > 0 and delta_load > 0:
            sample_w = delta_load / float(delta_count)
            sample_w = max(float(MIN_RIDER_KG), min(float(MAX_RIDER_KG), sample_w))
            alpha = self.config.rider_weight_ema_alpha
            car.avg_rider_kg = (1.0 - alpha) * car.avg_rider_kg + alpha * sample_w

        car.observed_load = view.load
        car.observed_count = view.count

        if is_new_stop or not car.projected_load:
            self.rebuild_projection(car, view)

    def on_door_closing(self, car: CarState, view) -> None:
        """关门离站前同步实测载重，在载重变化或缓存缺失时重建沿程预测曲线。"""
        if view.count == 0:
            car.projected_load.clear()
            car.projection_dir = DIR_NONE
            car.observed_load = 0
            car.observed_count = 0
            return

        if view.load != car.observed_load or not car.projected_load:
            self.rebuild_projection(car, view)
            car.observed_load = view.load
            car.observed_count = view.count

    def rebuild_projection(self, car: CarState, view) -> None:
        """沿当前服务方向构建每个楼层的预期载重曲线。"""
        if view.count <= 0:
            car.projected_load.clear()
            car.projection_dir = DIR_NONE
            return

        active_dir = self._infer_sweep_direction(car, view)
        car.projection_dir = active_dir
        base_load = float(view.load)

        if active_dir == DIR_NONE:
            car.projected_load = {f: base_load for f in range(LOBBY_FLOOR, NUM_FLOORS + 1)}
            return

        sign = direction_sign(active_dir)
        ahead_stops = sorted(
            [f for f in car.car_calls if (f - view.floor) * sign > 0],
            reverse=(sign < 0),
        )
        n_total_stops = max(1, len(car.car_calls))
        est_drop_per_stop = base_load / float(n_total_stops)
        # 保守折扣：沿途下客估算留出 15% 安全裕度，避免过早低估载重
        conservative_drop = est_drop_per_stop * 0.85

        profile: Dict[int, float] = {}
        running_load = base_load
        stop_set = set(ahead_stops)

        if sign > 0:
            for f in range(LOBBY_FLOOR, view.floor):
                profile[f] = running_load
            for f in range(view.floor, NUM_FLOORS + 1):
                if f in stop_set:
                    running_load = max(0.0, running_load - conservative_drop)
                profile[f] = running_load
        else:
            for f in range(view.floor + 1, NUM_FLOORS + 1):
                profile[f] = running_load
            for f in range(view.floor, LOBBY_FLOOR - 1, -1):
                if f in stop_set:
                    running_load = max(0.0, running_load - conservative_drop)
                profile[f] = running_load

        car.projected_load = profile

    def _infer_sweep_direction(self, car: CarState, view) -> str:
        if view.moving > 0:
            return DIR_UP
        if view.moving < 0:
            return DIR_DOWN
        if car.service_dir in (DIR_UP, DIR_DOWN):
            return car.service_dir
        if car.car_calls:
            if any(f > view.floor for f in car.car_calls):
                return DIR_UP
            if any(f < view.floor for f in car.car_calls):
                return DIR_DOWN
        return DIR_NONE

    def projected_load_at(self, car: CarState, view, floor: int) -> float:
        """查询轿厢到达指定楼层时的预期载重（kg）。"""
        if view.count == 0:
            return 0.0
        if car.projected_load and floor in car.projected_load:
            return car.projected_load[floor]
        return float(view.load)

    def can_accept_hall_call(self, car: CarState, view, floor: int) -> bool:
        """判断轿厢到达 floor 时是否仍有足够余量承接新的厅外呼叫（避免满载空停）。"""
        if view.load >= RATED_CAPACITY_KG - MIN_RIDER_KG:
            return False
        est = self.projected_load_at(car, view, floor)
        return est < float(FULL_LOAD_KG)

    def is_physically_full(self, view) -> bool:
        """基于瞬时载重判断轿厢是否已达到满载直通阈值。"""
        return view.load >= FULL_LOAD_KG

    def is_heavy_load(self, view) -> bool:
        return view.load >= HEAVY_LOAD_KG

    def load_penalty(self, car: CarState, view, target_floor: int) -> float:
        """为派梯评分输出非线性载重惩罚项。"""
        est = self.projected_load_at(car, view, target_floor)
        ratio = max(0.0, min(1.0, est / float(RATED_CAPACITY_KG)))
        if ratio < 0.45:
            return 0.0
        return self.config.load_penalty_scale * ((ratio - 0.45) / 0.55) ** 2

    def remaining_capacity_estimate(self, car: CarState, view, floor: int) -> float:
        est = self.projected_load_at(car, view, floor)
        return max(0.0, float(RATED_CAPACITY_KG) - est)

    def expected_riders_capacity(self, car: CarState, view, floor: int) -> int:
        rem = self.remaining_capacity_estimate(car, view, floor)
        avg_w = max(float(MIN_RIDER_KG), car.avg_rider_kg or DEFAULT_RIDER_KG)
        return int(rem // avg_w)
