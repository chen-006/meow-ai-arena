# -*- coding: utf-8 -*-
"""Traffic window estimation and adaptive standby anchor planner."""
from __future__ import annotations

from collections import deque
from itertools import permutations
from typing import Deque, Dict, List, Optional, Tuple

from .specs import (
    DOWN,
    EXEC_FLOOR,
    LOBBY_FLOOR,
    MODE_NORMAL,
    MODE_UPPEAK,
    PUBLIC_TOP,
    UP,
)
from .state import CabinState

WINDOW_SEC = 180
SHORT_WINDOW_SEC = 60


class DemandTracker:
    """Tracks recent hall/boarding flow and computes standby positions."""

    def __init__(self) -> None:
        self.mode: str = MODE_NORMAL
        self.mode_since: int = 0
        self._events: Deque[Tuple[int, int, str, int]] = deque()
        self._ghost_strikes: Dict[Tuple[int, str], int] = {}
        self._ghost_last: Dict[Tuple[int, str], int] = {}
        self.last_lobby_spill_t: int = -999
        self._departures: Dict[Tuple[int, str], Deque[Tuple[int, int]]] = {}
        self._heavy_lobby_t: Deque[int] = deque()

    def note_lobby_spill(self, now: int) -> None:
        self.last_lobby_spill_t = now

    def note_departure(self, now: int, floor: int, indicator: str, boarded: int, load: int) -> None:
        if indicator == 'OUT' or boarded <= 0:
            return
        d = UP if (indicator == UP or floor == LOBBY_FLOOR) else (DOWN if indicator == DOWN else UP)
        key = (floor, d)
        dq = self._departures.get(key)
        if dq is None:
            dq = deque()
            self._departures[key] = dq
        dq.append((now, boarded))
        while dq and now - dq[0][0] > 210:
            dq.popleft()
        if floor == LOBBY_FLOOR and d == UP and (boarded >= 5 or load >= 760):
            self._heavy_lobby_t.append(now)
            while self._heavy_lobby_t and now - self._heavy_lobby_t[0] > 210:
                self._heavy_lobby_t.popleft()

    def est_waiting_party(
        self,
        now: int,
        floor: int,
        direction: str,
        age: int,
        base_est: int,
        spill_count: int,
    ) -> float:
        """Estimate number of people waiting at (floor, direction) from observed boarding rates."""
        key = (floor, direction)
        dq = self._departures.get(key)
        rate = 0.0
        if dq:
            while dq and now - dq[0][0] > 210:
                dq.popleft()
            if dq:
                total_b = sum(b for _, b in dq)
                span = max(45.0, min(210.0, float(now - dq[0][0] + 25)))
                rate = total_b / span
        if floor == LOBBY_FLOOR and direction == UP:
            if self.mode == MODE_UPPEAK:
                rate = max(rate, 0.12)
            elif self._heavy_lobby_t and now - self._heavy_lobby_t[-1] <= 120:
                rate = max(rate, 0.10)
        est = max(float(base_est), 1.0 + rate * min(150.0, float(max(0, age))))
        if spill_count > 0:
            est += 2.5 * min(4, spill_count)
        return min(16.0, est)

    def lobby_surge_active(self, now: int) -> bool:
        while self._heavy_lobby_t and now - self._heavy_lobby_t[0] > 180:
            self._heavy_lobby_t.popleft()
        if self.mode == MODE_UPPEAK:
            return True
        if now - self.last_lobby_spill_t <= 100:
            return True
        return len(self._heavy_lobby_t) >= 2 and (now - self._heavy_lobby_t[-1] <= 100)

    def set_mode(self, now: int, mode: str) -> None:
        if mode in (MODE_NORMAL, MODE_UPPEAK) and mode != self.mode:
            self.mode = mode
            self.mode_since = now

    def record_hall(self, now: int, floor: int, direction: str) -> None:
        if LOBBY_FLOOR <= floor <= PUBLIC_TOP:
            self._events.append((now, floor, direction, 1))
        self._prune(now)

    def record_boarding(self, now: int, floor: int, dst: int) -> None:
        if LOBBY_FLOOR <= floor <= PUBLIC_TOP:
            d = UP if dst > floor else DOWN
            self._events.append((now, floor, d, 2))
        self._prune(now)

    def note_hall_stop_result(self, now: int, floor: int, light: str, boarded: int) -> None:
        key = (floor, light)
        if boarded > 0:
            self._ghost_strikes.pop(key, None)
            self._ghost_last.pop(key, None)
        else:
            prev_t = self._ghost_last.get(key, -999)
            if now - prev_t > 90:
                self._ghost_strikes[key] = 1
            else:
                self._ghost_strikes[key] = min(4, self._ghost_strikes.get(key, 0) + 1)
            self._ghost_last[key] = now

    def ghost_penalty(self, now: int, floor: int, direction: str) -> float:
        """Small soft penalty for floors that repeatedly had zero boardings (never suppresses)."""
        key = (floor, direction)
        strikes = self._ghost_strikes.get(key, 0)
        if strikes < 2:
            return 0.0
        if now - self._ghost_last.get(key, -999) > 90:
            return 0.0
        return 6.0 * (strikes - 1)

    def _prune(self, now: int) -> None:
        cutoff = now - WINDOW_SEC
        while self._events and self._events[0][0] < cutoff:
            self._events.popleft()

    def tick(self, now: int) -> None:
        self._prune(now)

    def is_uppeak(self) -> bool:
        return self.mode == MODE_UPPEAK

    def _traffic_shares(self, now: int) -> Tuple[float, float, int]:
        self._prune(now)
        total = 0
        lobby_up = 0
        upper_down = 0
        for _, f, d, w in self._events:
            total += w
            if f == LOBBY_FLOOR and d == UP:
                lobby_up += w
            elif f > LOBBY_FLOOR and d == DOWN:
                upper_down += w
        if total == 0:
            return 0.0, 0.0, 0
        return lobby_up / float(total), upper_down / float(total), total

    def _weighted_quantile(self, weights: List[float], lo: int, hi: int, q: float) -> int:
        sub = [(f, weights[f]) for f in range(lo, hi + 1)]
        total = sum(w for _, w in sub)
        if total <= 0.0:
            return (lo + hi) // 2
        target = total * q
        acc = 0.0
        for f, w in sub:
            acc += w
            if acc >= target:
                return f
        return hi

    def compute_anchors(self, now: int, active_count: int) -> List[int]:
        """Return `active_count` target standby floors in 1..19 (never 20)."""
        if active_count <= 0:
            return []
        lobby_share, down_share, total = self._traffic_shares(now)
        if self.mode == MODE_UPPEAK:
            if active_count == 1:
                return [LOBBY_FLOOR]
            if active_count == 2:
                return [LOBBY_FLOOR, LOBBY_FLOOR]
            # Keep 2 cars ready at lobby; 3rd covers lobby if pure lobby wave, else mid-low
            if total >= 6 and lobby_share < 0.70:
                return [LOBBY_FLOOR, LOBBY_FLOOR, 8]
            return [LOBBY_FLOOR, LOBBY_FLOOR, LOBBY_FLOOR]

        # Build floor weight distribution with smooth prior
        weights = [0.0] * (EXEC_FLOOR + 1)
        for f in range(LOBBY_FLOOR, PUBLIC_TOP + 1):
            weights[f] = 0.35
        weights[LOBBY_FLOOR] += 1.2
        for _, f, _, w in self._events:
            if LOBBY_FLOOR <= f <= PUBLIC_TOP:
                weights[f] += float(w)

        if total >= 12 and lobby_share >= 0.62:
            if active_count == 1:
                return [LOBBY_FLOOR]
            if active_count == 2:
                return [LOBBY_FLOOR, 9]
            return [LOBBY_FLOOR, LOBBY_FLOOR, 11]

        if total >= 12 and down_share >= 0.62:
            if active_count == 1:
                return [self._weighted_quantile(weights, 4, PUBLIC_TOP, 0.5)]
            if active_count == 2:
                return [
                    self._weighted_quantile(weights, 2, 11, 0.5),
                    self._weighted_quantile(weights, 12, PUBLIC_TOP, 0.5),
                ]
            return [
                self._weighted_quantile(weights, 1, 7, 0.55),
                self._weighted_quantile(weights, 8, 13, 0.5),
                self._weighted_quantile(weights, 14, PUBLIC_TOP, 0.5),
            ]

        if active_count == 1:
            return [self._weighted_quantile(weights, LOBBY_FLOOR, PUBLIC_TOP, 0.45)]
        if active_count == 2:
            return [
                LOBBY_FLOOR if lobby_share >= 0.30 else self._weighted_quantile(weights, 1, 9, 0.45),
                self._weighted_quantile(weights, 10, PUBLIC_TOP, 0.5),
            ]
        return [
            LOBBY_FLOOR,
            self._weighted_quantile(weights, 7, 13, 0.5),
            self._weighted_quantile(weights, 14, PUBLIC_TOP, 0.5),
        ]

    def assign_standby(
        self,
        now: int,
        cars: List[CabinState],
        has_pending_calls: bool,
    ) -> None:
        """Assign optimal non-overlapping standby targets to idle cars."""
        active_cars = [c for c in cars if not c.in_maint]
        if not active_cars:
            return
        anchors = self.compute_anchors(now, len(active_cars))
        if not anchors:
            return

        # Clear standby on busy/maint cars (keep explicit lobby staging if assigned)
        for c in cars:
            if c.in_maint or c.has_any_work() or c.count > 0:
                if not (c.standby_floor == LOBBY_FLOOR and not c.in_maint and not c.has_vip_onboard() and c.vip_pickup is None and not c.hall_orders):
                    c.standby_floor = None

        if has_pending_calls and not self.lobby_surge_active(now):
            # Don't start new normal standby moves while calls wait
            for c in active_cars:
                if c.standby_floor is not None and c.state == 'IDLE':
                    c.standby_floor = None
            return

        idle_delay = 1 if self.lobby_surge_active(now) else 6
        ready = [
            c for c in active_cars
            if not c.has_any_work()
            and c.count == 0
            and (
                (c.state == 'IDLE' and now - c.idle_enter_t >= idle_delay and (self.lobby_surge_active(now) or now >= 12))
                or (c.state == 'MOVING' and c.standby_floor is not None)
            )
        ]
        if not ready:
            return

        if self.lobby_surge_active(now) and self.mode != MODE_UPPEAK:
            # During a heavy lobby spillover surge, pull 1 idle empty car back to lobby immediately
            lobby_present = any(
                c.floor == LOBBY_FLOOR or c.standby_floor == LOBBY_FLOOR
                for c in active_cars if not c.has_any_work() and c.count == 0
            )
            if not lobby_present:
                nearest = min(ready, key=lambda c: (c.floor, c.idx))
                if nearest.floor != LOBBY_FLOOR:
                    nearest.standby_floor = LOBBY_FLOOR
                return

        # Match all active cars to anchors by min distance to get each car's ideal anchor
        best_perm = None
        best_cost = None
        for perm in permutations(range(len(anchors))):
            cost = 0
            for ci, ai in enumerate(perm):
                cost += abs(active_cars[ci].floor - anchors[ai])
            if best_cost is None or cost < best_cost:
                best_cost = cost
                best_perm = perm

        if best_perm is None:
            return

        ready_set = {c.idx for c in ready}
        for ci, ai in enumerate(best_perm):
            car = active_cars[ci]
            if car.idx not in ready_set:
                continue
            target = max(LOBBY_FLOOR, min(PUBLIC_TOP, anchors[ai]))
            if abs(car.floor - target) == 0:
                car.standby_floor = None
            elif self.mode != MODE_UPPEAK and abs(car.floor - target) <= 1 and car.standby_floor is None:
                # Avoid tiny 1-floor standby hops in normal mode
                car.standby_floor = None
            else:
                car.standby_floor = target
