# -*- coding: utf-8 -*-
"""异常按键防护（防恶作剧/幽灵呼叫）、遥测指标汇总与轿厢屏显模块。

包含三个运营支撑组件：
1. GhostCallMonitor：统计空停厅外呼叫并实施临时防抖抑制，降低恶意乱按外呼造成的空跑；
2. CarCallValidator：检测轿厢行驶途中与人数明显不符的高频乱按爆发；
3. TelemetryHub & DisplayRenderer：维护运行遥测计数并生成 ≤24 字符的轿厢门口显示屏文案。
"""
from __future__ import annotations

from collections import deque
from typing import Deque, Dict, Optional

from .constants import (
    CAR_NAMES,
    DEFAULT_CONFIG,
    DIR_DOWN,
    DIR_UP,
    DispatchConfig,
    FULL_LOAD_KG,
    MODE_UPPEAK,
    MaintStage,
    STATE_OPEN,
)
from .models import CarState, HallKey, StopRecord


class GhostCallMonitor:
    """厅外空停（幽灵呼叫）检测与临时防抖抑制器。"""

    def __init__(self, config: DispatchConfig = DEFAULT_CONFIG) -> None:
        self.config = config
        self._strikes: Dict[HallKey, Deque[int]] = {}
        self._suppressed_until: Dict[HallKey, int] = {}
        self.suppressed_events: int = 0

    def record_stop_outcome(
        self,
        tick: int,
        stop_rec: StopRecord,
        close_count: int,
        close_load: int,
    ) -> None:
        """关门时复盘本次厅外停靠是否出现零登梯净增量。"""
        if not stop_rec.had_hall_stop or stop_rec.had_vip_stop:
            return
        if stop_rec.indicator not in (DIR_UP, DIR_DOWN):
            return

        key: HallKey = (stop_rec.floor, stop_rec.indicator)
        if close_count > stop_rec.open_count:
            # 确认有乘客净增登梯，清空该层历史嫌疑记录
            self._strikes.pop(key, None)
            self._suppressed_until.pop(key, None)
            return

        # 本次停靠未观测到新增客流，记入空停嫌疑窗口
        dq = self._strikes.setdefault(key, deque())
        cutoff = tick - self.config.ghost_strike_window_sec
        while dq and dq[0] < cutoff:
            dq.popleft()
        dq.append(tick)

        if len(dq) >= self.config.ghost_strike_threshold:
            self._suppressed_until[key] = tick + self.config.ghost_suppress_sec

    def is_hall_call_suppressed(
        self,
        tick: int,
        floor: int,
        direction: str,
        vip: bool,
    ) -> bool:
        """检查某条普通厅外呼叫当前是否处于幽灵呼叫冷却抑制期内。"""
        if vip:
            return False
        key: HallKey = (floor, direction)
        until = self._suppressed_until.get(key)
        if until is None:
            return False
        if tick < until:
            # 处于防抖冷却期内，延续窗口并过滤重复外呼
            self._suppressed_until[key] = tick + self.config.ghost_suppress_sec
            self.suppressed_events += 1
            return True
        # 冷却期满，解除抑制
        self._suppressed_until.pop(key, None)
        self._strikes.pop(key, None)
        return False


class CarCallValidator:
    """轿内按键异常爆发检测器。"""

    def __init__(self, config: DispatchConfig = DEFAULT_CONFIG) -> None:
        self.config = config
        self._midflight_presses: Dict[int, Deque[int]] = {0: deque(), 1: deque(), 2: deque()}
        self.filtered_prank_car_calls: int = 0

    def validate_car_call(
        self,
        tick: int,
        car: CarState,
        view,
        floor: int,
        vip: bool,
    ) -> bool:
        """校验轿内选层：开门登梯期间与 VIP/已有目的层一律放行，仅拦截行驶中异常爆发。"""
        if vip:
            return True
        if floor in car.car_calls:
            return True
        # 引擎在乘客登梯时必然处于 OPEN 状态，因此 OPEN 态按层无条件放行
        if view.state == STATE_OPEN:
            return True

        dq = self._midflight_presses[car.index]
        cutoff = tick - self.config.car_burst_window_sec
        while dq and dq[0] < cutoff:
            dq.popleft()
        dq.append(tick)

        # 行驶中既有停靠数已不少于车内人数且短窗内出现连按爆发，视为乱按
        if len(car.car_calls) >= max(1, view.count) and len(dq) >= self.config.car_burst_limit:
            self.filtered_prank_car_calls += 1
            return False
        return True

    def reset_car(self, car_idx: int) -> None:
        self._midflight_presses[car_idx].clear()


class TelemetryHub:
    """群控运行指标汇总器。"""

    def __init__(self) -> None:
        self.hall_calls_received: int = 0
        self.car_calls_received: int = 0
        self.stops_completed: int = 0
        self.full_bypasses: int = 0
        self.vip_dispatches: int = 0
        self.maint_activations: int = 0
        self.mode_switches: int = 0
        self._recent_stops: Deque[int] = deque()

    def record_stop(self, tick: int) -> None:
        self.stops_completed += 1
        self._recent_stops.append(tick)
        cutoff = tick - 60
        while self._recent_stops and self._recent_stops[0] < cutoff:
            self._recent_stops.popleft()

    def stops_per_minute(self, tick: int) -> int:
        cutoff = tick - 60
        while self._recent_stops and self._recent_stops[0] < cutoff:
            self._recent_stops.popleft()
        return len(self._recent_stops)


class DisplayRenderer:
    """轿厢门口 24 字符状态屏显渲染器。"""

    @staticmethod
    def render(
        tick: int,
        car: CarState,
        view,
        explicit_mode: str,
        vip_express: bool,
        vip_dispatched: bool,
    ) -> str:
        """生成紧凑、可读且长度严格不超过 24 字符的轿厢显示屏字符串。"""
        if view.moving > 0:
            arrow = '▲'
        elif view.moving < 0:
            arrow = '▼'
        elif view.indicator == DIR_UP:
            arrow = '▲'
        elif view.indicator == DIR_DOWN:
            arrow = '▼'
        elif car.service_dir == DIR_UP:
            arrow = '△'
        elif car.service_dir == DIR_DOWN:
            arrow = '▽'
        else:
            arrow = '·'

        tag = ''
        if car.maint_stage == MaintStage.PARKED_OUT:
            tag = 'MAINT'
        elif car.maint_stage == MaintStage.DRAINING:
            tag = 'DRAIN'
        elif vip_express:
            tag = 'VIP-EXP'
        elif vip_dispatched:
            tag = 'VIP'
        elif view.load >= FULL_LOAD_KG:
            tag = 'FULL'
        elif car.is_lobby_feeder and explicit_mode == MODE_UPPEAK:
            tag = 'PEAK-L'
        elif explicit_mode == MODE_UPPEAK:
            tag = 'PEAK'
        else:
            tag = f'Z{car.zone_id + 1}'

        load_pct = min(99, int(view.load * 100 // 1000))
        next_hint = DisplayRenderer._next_target_hint(car, view)
        if next_hint is not None:
            text = f'{CAR_NAMES[car.index]} {arrow}{view.floor:02d}->{next_hint:02d} {tag} {load_pct:02d}%'
        else:
            text = f'{CAR_NAMES[car.index]} {arrow}{view.floor:02d} {tag} {load_pct:02d}%'
        return text[:24]

    @staticmethod
    def _next_target_hint(car: CarState, view) -> Optional[int]:
        if car.vip_floors:
            return min(car.vip_floors, key=lambda f: (abs(f - view.floor), f))
        if car.car_calls:
            if view.moving > 0 or car.service_dir == DIR_UP:
                above = [f for f in car.car_calls if f >= view.floor]
                if above:
                    return min(above)
            if view.moving < 0 or car.service_dir == DIR_DOWN:
                below = [f for f in car.car_calls if f <= view.floor]
                if below:
                    return max(below)
            return min(car.car_calls, key=lambda f: (abs(f - view.floor), f))
        if car.assigned_halls:
            floors = sorted({f for f, _ in car.assigned_halls})
            return min(floors, key=lambda f: (abs(f - view.floor), f))
        if car.park_target is not None and car.park_target != view.floor:
            return car.park_target
        return None
