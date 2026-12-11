# -*- coding: utf-8 -*-
"""大楼客流滑动窗口分析与实时交通工况识别模块。

通过对厅外呼叫、大堂请求、轿厢平均负载率和楼层热度 EMA 进行多时间尺度统计，
输出实时 TrafficProfile，用于驱动动态分区、早高峰大堂预停靠及均衡调度。
"""
from __future__ import annotations

from collections import deque
from typing import Deque, Dict, List, Tuple

from .constants import (
    DEFAULT_CONFIG,
    DIR_DOWN,
    DIR_UP,
    DispatchConfig,
    EXEC_FLOOR,
    LOBBY_FLOOR,
    MODE_NORMAL,
    MODE_UPPEAK,
    PUBLIC_MAX_FLOOR,
    RATED_CAPACITY_KG,
    TrafficRegime,
)
from .models import CarState, TrafficProfile


class TrafficAnalyzer:
    """多窗口实时客流分析器。"""

    def __init__(self, config: DispatchConfig = DEFAULT_CONFIG) -> None:
        self.config = config
        self.explicit_mode: str = MODE_NORMAL
        self.mode_changed_at: int = 0

        # 事件记录：(tick, floor, direction, vip)
        self._hall_events: Deque[Tuple[int, int, str, bool]] = deque()
        # 停靠载重采样：(tick, load_ratio)
        self._load_samples: Deque[Tuple[int, float]] = deque()
        # 楼层热度指数移动平均（仅统计 1..19 公共楼层）
        self._floor_ema: Dict[int, float] = {f: 0.0 for f in range(LOBBY_FLOOR, PUBLIC_MAX_FLOOR + 1)}
        self._floor_ema[LOBBY_FLOOR] = 1.0
        self._last_decay_tick: int = 0
        self._profile: TrafficProfile = TrafficProfile()

    def on_mode(self, tick: int, mode: str) -> None:
        """响应物业运行模式切换。"""
        if mode in (MODE_NORMAL, MODE_UPPEAK):
            self.explicit_mode = mode
            self.mode_changed_at = tick

    def record_hall_call(self, tick: int, floor: int, direction: str, vip: bool) -> None:
        """记录有效厅外呼叫用于趋势估计。"""
        self._hall_events.append((tick, floor, direction, vip))
        if LOBBY_FLOOR <= floor <= PUBLIC_MAX_FLOOR:
            boost = 1.5 if floor == LOBBY_FLOOR else 1.0
            self._floor_ema[floor] = self._floor_ema.get(floor, 0.0) + boost

    def record_load_sample(self, tick: int, cars: List[CarState]) -> None:
        """按固定步长采集活跃轿厢的载重利用率。"""
        active = [c for c in cars if not c.is_maint_active]
        if not active:
            return
        avg_ratio = sum(c.load for c in active) / (len(active) * float(RATED_CAPACITY_KG))
        self._load_samples.append((tick, avg_ratio))

    def _prune(self, now: int) -> None:
        cutoff_long = now - self.config.long_window_sec
        while self._hall_events and self._hall_events[0][0] < cutoff_long:
            self._hall_events.popleft()
        cutoff_med = now - self.config.medium_window_sec
        while self._load_samples and self._load_samples[0][0] < cutoff_med:
            self._load_samples.popleft()

    def _apply_decay(self, now: int) -> None:
        if now <= self._last_decay_tick:
            return
        steps = min(60, now - self._last_decay_tick)
        factor = self.config.floor_demand_decay ** steps
        for f in range(LOBBY_FLOOR, PUBLIC_MAX_FLOOR + 1):
            self._floor_ema[f] *= factor
        # 大堂维持轻微基础权重，避免完全归零导致冷启动偏置
        if self._floor_ema[LOBBY_FLOOR] < 0.2:
            self._floor_ema[LOBBY_FLOOR] = 0.2
        self._last_decay_tick = now

    def update(self, now: int, cars: List[CarState], active_hall_count: int) -> TrafficProfile:
        """每秒刷新一次客流画像。"""
        self._prune(now)
        self._apply_decay(now)
        if now % 5 == 0:
            self.record_load_sample(now, cars)

        short_cut = now - self.config.short_window_sec
        med_cut = now - self.config.medium_window_sec

        short_events = [e for e in self._hall_events if e[0] >= short_cut]
        med_events = [e for e in self._hall_events if e[0] >= med_cut]

        calls_per_min = float(len(short_events))
        total_med = len(med_events)

        lobby_up = sum(1 for _, f, d, _ in med_events if f == LOBBY_FLOOR and d == DIR_UP)
        down_calls = sum(1 for _, f, d, _ in med_events if f > LOBBY_FLOOR and d == DIR_DOWN)
        inter_up = sum(1 for _, f, d, _ in med_events if f > LOBBY_FLOOR and d == DIR_UP)

        if total_med > 0:
            lobby_up_ratio = lobby_up / float(total_med)
            down_ratio = down_calls / float(total_med)
            interfloor_ratio = inter_up / float(total_med)
        else:
            lobby_up_ratio = 0.0
            down_ratio = 0.0
            interfloor_ratio = 0.0

        recent_lobby = sum(1 for _, f, d, _ in short_events if f == LOBBY_FLOOR and d == DIR_UP)
        recent_upper = sum(1 for _, f, _, _ in short_events if f >= 10)
        lobby_pressure = min(1.0, recent_lobby / 8.0)
        upper_pressure = min(1.0, recent_upper / 10.0)

        if self._load_samples:
            avg_load_ratio = sum(r for _, r in self._load_samples) / float(len(self._load_samples))
        else:
            avg_load_ratio = 0.0

        regime = self._classify_regime(
            calls_per_min=calls_per_min,
            total_med=total_med,
            lobby_up_ratio=lobby_up_ratio,
            down_ratio=down_ratio,
            avg_load_ratio=avg_load_ratio,
            active_hall_count=active_hall_count,
        )

        self._profile = TrafficProfile(
            tick=now,
            explicit_mode=self.explicit_mode,
            regime=regime,
            calls_per_min=calls_per_min,
            lobby_up_ratio=lobby_up_ratio,
            down_ratio=down_ratio,
            interfloor_ratio=interfloor_ratio,
            lobby_pressure=lobby_pressure,
            upper_pressure=upper_pressure,
            avg_active_load_ratio=avg_load_ratio,
            floor_weights=dict(self._floor_ema),
        )
        return self._profile

    def _classify_regime(
        self,
        calls_per_min: float,
        total_med: int,
        lobby_up_ratio: float,
        down_ratio: float,
        avg_load_ratio: float,
        active_hall_count: int,
    ) -> TrafficRegime:
        if self.explicit_mode == MODE_UPPEAK:
            return TrafficRegime.UPPEAK
        if total_med < 3 and active_hall_count == 0:
            return TrafficRegime.IDLE
        if total_med >= 8 and lobby_up_ratio >= 0.58:
            return TrafficRegime.UPPEAK
        if total_med >= 8 and down_ratio >= 0.58:
            return TrafficRegime.DOWNPEAK
        if calls_per_min >= 10.0 or avg_load_ratio >= 0.55:
            return TrafficRegime.HEAVY_MIXED
        return TrafficRegime.BALANCED

    @property
    def profile(self) -> TrafficProfile:
        return self._profile

    def is_uppeak_active(self) -> bool:
        return self.explicit_mode == MODE_UPPEAK or self._profile.regime == TrafficRegime.UPPEAK

    def compute_weighted_centroid(self, low_floor: int, high_floor: int) -> int:
        """计算指定公共楼层区间内的需求加权质心楼层。"""
        lo = max(LOBBY_FLOOR, low_floor)
        hi = min(PUBLIC_MAX_FLOOR, high_floor)
        if lo >= hi:
            return lo
        num = 0.0
        den = 0.0
        for f in range(lo, hi + 1):
            w = self._floor_ema.get(f, 0.0) + 0.05
            num += f * w
            den += w
        if den <= 0.0:
            return (lo + hi) // 2
        center = int(round(num / den))
        return max(lo, min(hi, center))

    def suggested_split_boundaries(self, n_active_cars: int) -> List[Tuple[int, int]]:
        """根据在线梯数与楼层热度，将 1..19 层划分为等权负载分区。"""
        if n_active_cars <= 1:
            return [(LOBBY_FLOOR, PUBLIC_MAX_FLOOR)]
        if n_active_cars == 2:
            if self.is_uppeak_active():
                return [(LOBBY_FLOOR, 8), (9, PUBLIC_MAX_FLOOR)]
            mid = self._weighted_quantile_floor(0.5)
            mid = max(6, min(14, mid))
            return [(LOBBY_FLOOR, mid), (mid + 1, PUBLIC_MAX_FLOOR)]
        # 3 部在线梯
        if self.is_uppeak_active():
            return [(LOBBY_FLOOR, 6), (7, 13), (14, PUBLIC_MAX_FLOOR)]
        if self._profile.regime == TrafficRegime.DOWNPEAK:
            return [(LOBBY_FLOOR, 7), (8, 14), (15, PUBLIC_MAX_FLOOR)]
        q1 = max(5, min(9, self._weighted_quantile_floor(0.33)))
        q2 = max(q1 + 4, min(15, self._weighted_quantile_floor(0.67)))
        return [(LOBBY_FLOOR, q1), (q1 + 1, q2), (q2 + 1, PUBLIC_MAX_FLOOR)]

    def _weighted_quantile_floor(self, q: float) -> int:
        total = 0.0
        weights: List[Tuple[int, float]] = []
        for f in range(LOBBY_FLOOR, PUBLIC_MAX_FLOOR + 1):
            w = self._floor_ema.get(f, 0.0) + 0.15
            weights.append((f, w))
            total += w
        target = total * q
        acc = 0.0
        for f, w in weights:
            acc += w
            if acc >= target:
                return f
        return PUBLIC_MAX_FLOOR

    def floor_weight(self, floor: int) -> float:
        if floor == EXEC_FLOOR:
            return 0.0
        return self._floor_ema.get(floor, 0.0)
