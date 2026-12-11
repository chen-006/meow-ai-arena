# -*- coding: utf-8 -*-
"""客流估计：滑动窗口统计，给派梯和门控提供"现场有多忙"的量化依据。

真实群控系统不会只看当前一两个按钮，而是维护最近若干分钟的客流画像。
本模块用固定长度的事件流水做窗口统计，所有计算只依赖场景事件，结果完全确定。
"""
from collections import defaultdict
from typing import Dict, List, Tuple

from . import config
from .types import Direction, HallCall, Mode


class TrafficEstimator:

    def __init__(self) -> None:
        # (楼层, 方向) → 最近的按灯时刻流水
        self._press_log: Dict[Tuple[int, Direction], List[int]] = defaultdict(list)
        # 大堂上行呼叫的短窗口流水
        self._lobby_log: List[int] = []
        # 各楼层被召唤的总次数（全程画像，只用于分区热度）
        self._floor_heat: Dict[int, int] = defaultdict(int)
        self._mode: Mode = Mode.NORMAL
        self._mode_since: int = 0

    # ---------------- 事件入口 ----------------
    def note_hall_call(self, now: int, call: HallCall) -> None:
        key = call.key
        self._press_log[key].append(now)
        self._floor_heat[call.floor] += 1
        if call.floor == config.LOBBY_FLOOR and call.direction == Direction.UP:
            self._lobby_log.append(now)
        self._prune(now)

    def note_mode(self, now: int, mode: Mode) -> None:
        if mode != self._mode:
            self._mode = mode
            self._mode_since = now

    def _prune(self, now: int) -> None:
        horizon = now - config.TRAFFIC_WINDOW
        for key, stamps in self._press_log.items():
            if stamps and stamps[0] < horizon:
                self._press_log[key] = [t for t in stamps if t >= horizon]
        lobby_horizon = now - config.LOBBY_WINDOW
        if self._lobby_log:
            self._lobby_log = [t for t in self._lobby_log if t >= lobby_horizon]

    # ---------------- 查询接口 ----------------
    def lobby_pressure(self, now: int) -> int:
        """大堂短窗口内的上行呼叫数：早高峰决定要不要多停一拍等后来的人。"""
        lobby_horizon = now - config.LOBBY_WINDOW
        return len([t for t in self._lobby_log if t >= lobby_horizon])

    def lobby_congested(self, now: int) -> bool:
        return self.lobby_pressure(now) >= config.LOBBY_HOLD_THRESHOLD

    def floor_heat(self, floor: int) -> int:
        return self._floor_heat.get(floor, 0)

    def call_rate(self, now: int, floor: int, direction: Direction) -> float:
        """该召唤点在窗口内的平均来呼频率（次/分钟），用于派梯时估计"去了还会不会再来"。"""
        stamps = self._press_log.get((floor, direction), [])
        horizon = now - config.TRAFFIC_WINDOW
        fresh = [t for t in stamps if t >= horizon]
        if len(fresh) < 2:
            return 0.0
        span = max(1, fresh[-1] - fresh[0])
        return len(fresh) * 60.0 / span

    def uppeak_active(self, now: int) -> bool:
        return self._mode == Mode.UPPEAK

    def mode_age(self, now: int) -> int:
        return now - self._mode_since

    def busy_direction(self, now: int) -> Direction:
        """当前窗口内上行、下行呼叫的数量对比，给出"主流向"。"""
        up = down = 0
        horizon = now - config.TRAFFIC_WINDOW
        for (floor, direction), stamps in self._press_log.items():
            n = len([t for t in stamps if t >= horizon])
            if direction == Direction.UP:
                up += n
            else:
                down += n
        if up > down:
            return Direction.UP
        if down > up:
            return Direction.DOWN
        return Direction.NONE
