# -*- coding: utf-8 -*-
"""Single-car motion and door actuator with hard safety & business-rule guards."""
from __future__ import annotations

from typing import List, Optional, Tuple

from .demand import DemandTracker
from .planner import DispatchPlanner
from .specs import (
    BYPASS_KG,
    DIRS,
    DOWN,
    EXEC_FLOOR,
    LOBBY_FLOOR,
    MAX_FLOOR,
    MIN_FLOOR,
    NONE,
    OUT,
    PUBLIC_TOP,
    ST_MOVING,
    ST_OPEN,
    ST_OPENING,
    UP,
    VALID_LIGHTS,
    dir_delta,
    dir_from_to,
    flip_dir,
    is_ahead,
)
from .state import CabinState


class CarActuator:
    """Executes at_floor, when_idle, and door_open for each elevator car."""

    def __init__(self, planner: DispatchPlanner, demand: DemandTracker) -> None:
        self.planner = planner
        self.demand = demand

    # ---------- Moving: at_floor ----------

    def at_floor(self, now: int, car: CabinState, view, cars: List[CabinState]):
        f = view.floor
        travel = UP if view.moving > 0 else DOWN
        car.heading = travel

        # 1. Maintenance mode: drop off existing riders ONLY, always OUT indicator
        if car.in_maint:
            return self._maint_at_floor(now, car, view, f, travel, cars)

        # 2. VIP onboard EXPRESS: stop ONLY at VIP destinations
        if car.has_vip_onboard():
            return self._vip_express_at_floor(now, car, view, f, travel, cars)

        # 3. VIP dedicated pickup: fly straight to vip_pickup floor (no ordinary hall stops)
        if car.vip_pickup is not None:
            return self._vip_pickup_at_floor(now, car, view, f, travel, cars)

        # 4. Boss Floor 20 hard gate (no unauthorized access)
        if f == EXEC_FLOOR and EXEC_FLOOR not in car.vip_stops:
            car.heading = NONE
            return 'HALT'

        # 5. Normal collective operation
        stops = car.active_car_stops()
        has_car_stop = f in stops
        full_now = view.load >= BYPASS_KG
        ahead_work = self._work_ahead(car, f, travel)

        # Hall stop eligibility (never stop solely for hall when full!)
        want_hall_same = False
        want_hall_opp = False
        opp = flip_dir(travel)

        if not full_now and f != EXEC_FLOOR:
            express_priority = self._heading_to_priority_order(now, car, view, f, travel, cars)
            if (f, travel) in car.hall_orders:
                want_hall_same = True
            elif not express_priority and self._opportunistic_ok(now, car, f, travel, cars):
                want_hall_same = True
            elif not ahead_work and not has_car_stop:
                if (f, opp) in car.hall_orders or (
                    not express_priority and self._opportunistic_ok(now, car, f, opp, cars)
                ):
                    want_hall_opp = True
        elif full_now and not has_car_stop:
            # Bypass full: release any hall order at this floor
            if (f, travel) in car.hall_orders:
                self.planner.release_single((f, travel), cars)
            if (f, opp) in car.hall_orders:
                self.planner.release_single((f, opp), cars)

        if has_car_stop or want_hall_same or want_hall_opp:
            ind = self._choose_moving_indicator(
                now, car, view, f, travel, has_car_stop, want_hall_same, want_hall_opp, ahead_work, cars
            )
            return self._commit_open(now, car, view, f, ind, cars, moving=True)

        # Decide continue vs halt
        nxt = f + dir_delta(travel)
        if not (MIN_FLOOR <= nxt <= MAX_FLOOR):
            return 'HALT'
        if nxt == EXEC_FLOOR and EXEC_FLOOR not in car.vip_stops:
            return 'HALT'
        if ahead_work:
            return 'CONTINUE'

        # Standby travel (or dedicated lobby express staging)
        if car.lobby_express and view.count == 0:
            if f == LOBBY_FLOOR:
                car.heading = NONE
                return 'HALT'
            if travel == DOWN and f > LOBBY_FLOOR:
                return 'CONTINUE'
        if car.standby_floor is not None and not car.has_any_work() and view.count == 0:
            tgt = max(LOBBY_FLOOR, min(PUBLIC_TOP, car.standby_floor))
            if tgt == f:
                car.standby_floor = None
                car.heading = NONE
                return 'HALT'
            if is_ahead(f, tgt, travel):
                return 'CONTINUE'
        return 'HALT'

    # ---------- Idle: when_idle ----------

    def when_idle(self, now: int, car: CabinState, view, cars: List[CabinState]):
        f = view.floor

        # Anti-nuisance: empty cabin with door closed clears leftover prank stops
        if view.count == 0:
            car.clear_empty_cabin()

        # 1. Maintenance mode
        if car.in_maint:
            return self._maint_when_idle(now, car, view, f, cars)

        # 2. VIP onboard EXPRESS
        if car.has_vip_onboard():
            return self._vip_express_when_idle(now, car, view, f, cars)

        # 3. VIP dedicated pickup
        if car.vip_pickup is not None:
            return self._vip_pickup_when_idle(now, car, view, f, cars)

        # 4. Boss Floor 20 hard gate
        if f == EXEC_FLOOR and EXEC_FLOOR not in car.vip_stops:
            car.clear_stop(EXEC_FLOOR)

        # 5. Cabin stop at current floor
        stops = car.active_car_stops()
        if f in stops:
            ind = self._choose_idle_car_indicator(car, view, f, cars)
            return self._commit_open(now, car, view, f, ind, cars, moving=False)

        # 6. Hall call at current floor (only if not full and compatible with cabin stops)
        if view.load < BYPASS_KG and f != EXEC_FLOOR:
            allowed_dirs = self._compatible_idle_dirs(car, f)
            chosen_dir = self._pick_hall_dir_here(now, car, f, allowed_dirs, cars)
            if chosen_dir is not None:
                return self._commit_open(now, car, view, f, chosen_dir, cars, moving=False)

        # 7. Move toward cabin stops first (maintaining LOOK direction)
        if stops:
            d = self._pick_step_direction(f, car.heading, stops)
            if d in DIRS and self._legal_move(f, d, allow_exec=(EXEC_FLOOR in car.vip_stops)):
                car.heading = d
                return d

        # 8. Move toward assigned hall orders
        if car.hall_orders:
            d = self.planner.best_idle_hall_dir(now, car, view)
            if d in DIRS and self._legal_move(f, d, allow_exec=False):
                car.heading = d
                return d

        # 9. Standby repositioning (or dedicated lobby express staging)
        if car.lobby_express and view.count == 0 and f > LOBBY_FLOOR:
            if self._legal_move(f, DOWN, allow_exec=False):
                car.heading = DOWN
                return DOWN
        if car.standby_floor is not None and view.count == 0:
            tgt = max(LOBBY_FLOOR, min(PUBLIC_TOP, car.standby_floor))
            if tgt == f:
                car.standby_floor = None
                car.heading = NONE
                return 'WAIT'
            d = dir_from_to(f, tgt)
            if d in DIRS and self._legal_move(f, d, allow_exec=False):
                car.heading = d
                return d
            car.standby_floor = None

        car.heading = NONE
        return 'WAIT'

    # ---------- Door Open ----------

    def door_open(self, now: int, car: CabinState, view, cars: List[CabinState]) -> str:
        # Never delay closing during maintenance, VIP, or full load
        if (
            not car.in_maint
            and not car.has_vip_onboard()
            and car.vip_pickup is None
            and view.floor == LOBBY_FLOOR
            and view.indicator == UP
            and self.demand.lobby_surge_active(now)
            and car.door_boarded >= 2
            and view.load < 680
            and view.door_ticks < 12
            and (car.door_last_board_t < 0 or now - car.door_last_board_t < 4)
            and not any(
                c.idx != car.idx and not c.in_maint and c.floor == LOBBY_FLOOR and c.state in (ST_OPENING, ST_OPEN)
                for c in cars
            )
        ):
            # Hold briefly at lobby during UPPEAK / lobby surge to bundle arriving stream into fuller trips
            return 'HOLD'
        self.planner.note_door_close(now, view.floor, view.indicator, car.door_boarded, view.load)
        self._finish_door_cycle(now, car)
        return 'CLOSE'

    def _finish_door_cycle(self, now: int, car: CabinState) -> None:
        if car.door_had_hall and car.door_floor is not None and car.door_light in DIRS:
            self.demand.note_hall_stop_result(now, car.door_floor, car.door_light, car.door_boarded)
        car.door_had_hall = False

    # ---------- Specialized Mode Handlers ----------

    def _maint_at_floor(self, now: int, car: CabinState, view, f: int, travel: str, cars: List[CabinState]):
        targets = set(car.vip_stops) if car.has_vip_onboard() else car.active_car_stops()
        if f in targets:
            return self._commit_open(now, car, view, f, OUT, cars, moving=True)
        if any(is_ahead(f, x, travel) for x in targets) and self._legal_move(f, travel, allow_exec=True):
            return 'CONTINUE'
        return 'HALT'

    def _maint_when_idle(self, now: int, car: CabinState, view, f: int, cars: List[CabinState]):
        targets = set(car.vip_stops) if car.has_vip_onboard() else car.active_car_stops()
        if not targets:
            car.heading = NONE
            return 'WAIT'
        if f in targets:
            return self._commit_open(now, car, view, f, OUT, cars, moving=False)
        d = self._pick_step_direction(f, car.heading, targets)
        if d in DIRS and self._legal_move(f, d, allow_exec=True):
            car.heading = d
            return d
        return 'WAIT'

    def _vip_express_at_floor(self, now: int, car: CabinState, view, f: int, travel: str, cars: List[CabinState]):
        targets = set(car.vip_stops)
        if f in targets:
            ind = self._vip_stop_indicator(car, view, f, travel, targets)
            return self._commit_open(now, car, view, f, ind, cars, moving=True)
        if any(is_ahead(f, x, travel) for x in targets) and self._legal_move(f, travel, allow_exec=True):
            return 'CONTINUE'
        return 'HALT'

    def _vip_express_when_idle(self, now: int, car: CabinState, view, f: int, cars: List[CabinState]):
        targets = set(car.vip_stops)
        if f in targets:
            ind = self._vip_stop_indicator(car, view, f, car.heading, targets)
            return self._commit_open(now, car, view, f, ind, cars, moving=False)
        d = self._pick_step_direction(f, car.heading, targets)
        if d in DIRS and self._legal_move(f, d, allow_exec=True):
            car.heading = d
            return d
        return 'WAIT'

    def _vip_stop_indicator(self, car: CabinState, view, floor: int, travel: str, targets: set) -> str:
        remaining_vip = targets - {floor}
        if remaining_vip:
            return OUT
        if floor == EXEC_FLOOR:
            return DOWN if self.planner.has_request(EXEC_FLOOR, DOWN) else OUT
        # Final VIP destination on 1..19: VIP exits first, then allow compatible boarding immediately
        rem_car = car.active_car_stops() - {floor}
        if rem_car:
            if any(x > floor for x in rem_car) and not any(x < floor for x in rem_car):
                return UP
            if any(x < floor for x in rem_car) and not any(x > floor for x in rem_car):
                return DOWN
            if travel in DIRS and any(is_ahead(floor, x, travel) for x in rem_car):
                return travel
        if floor == LOBBY_FLOOR:
            return UP
        if floor == PUBLIC_TOP:
            return DOWN
        for d in (UP, DOWN):
            if self.planner.has_request(floor, d):
                return d
        return OUT

    def _vip_pickup_at_floor(self, now: int, car: CabinState, view, f: int, travel: str, cars: List[CabinState]):
        p_floor, p_dir = car.vip_pickup
        if f == p_floor:
            return self._commit_open(now, car, view, f, p_dir, cars, moving=True)
        # If carrying existing riders who happen to get off at f on the way? Better go direct to VIP!
        want_dir = dir_from_to(f, p_floor)
        if want_dir == travel and self._legal_move(f, travel, allow_exec=(p_floor == EXEC_FLOOR)):
            return 'CONTINUE'
        return 'HALT'

    def _vip_pickup_when_idle(self, now: int, car: CabinState, view, f: int, cars: List[CabinState]):
        p_floor, p_dir = car.vip_pickup
        if f == p_floor:
            return self._commit_open(now, car, view, f, p_dir, cars, moving=False)
        d = dir_from_to(f, p_floor)
        if d in DIRS and self._legal_move(f, d, allow_exec=(p_floor == EXEC_FLOOR)):
            car.heading = d
            return d
        return 'WAIT'

    # ---------- Helpers ----------

    def _commit_open(
        self,
        now: int,
        car: CabinState,
        view,
        floor: int,
        indicator: str,
        cars: List[CabinState],
        moving: bool,
    ):
        if indicator not in VALID_LIGHTS:
            indicator = OUT if car.in_maint else NONE
        if car.in_maint:
            indicator = OUT

        had_hall = (
            indicator in DIRS and self.planner.has_request(floor, indicator)
        ) or (indicator == NONE and self.planner.has_any_at(floor))

        car.clear_stop(floor)
        car.standby_floor = None
        if indicator != OUT:
            self.planner.clear_at_open(now, floor, indicator, cars)
            if indicator in DIRS:
                car.heading = indicator
            else:
                car.heading = NONE
        if car.vip_pickup is not None and car.vip_pickup[0] == floor and indicator in (car.vip_pickup[1], NONE):
            car.vip_pickup = None

        car.door_floor = floor
        car.door_light = indicator
        car.door_start_t = now
        car.door_had_hall = had_hall
        car.door_boarded = 0
        car.door_alighted = 0
        car.door_last_board_t = -1

        op = 'STOP' if moving else 'OPEN'
        return (op, floor, indicator)

    def _heading_to_priority_order(
        self,
        now: int,
        car: CabinState,
        view,
        floor: int,
        travel: str,
        cars: List[CabinState],
    ) -> bool:
        """Protect dedicated lobby-express cars on their DOWN return leg (never block UP deliveries)."""
        if travel != DOWN:
            return False
        active_cars = sum(1 for c in cars if not c.in_maint)
        if active_cars <= 1:
            return False
        if car.lobby_express:
            return True
        if view.count == 0 and car.standby_floor == LOBBY_FLOOR and self.demand.lobby_surge_active(now):
            return True
        return False

    def _opportunistic_ok(
        self,
        now: int,
        car: CabinState,
        floor: int,
        direction: str,
        cars: List[CabinState],
    ) -> bool:
        req = self.planner.requests.get((floor, direction))
        if req is None or req.vip or floor == EXEC_FLOOR:
            return False
        # Don't steal if another car is already opening/open at this exact landing+dir
        for other in cars:
            if other.idx != car.idx and other.floor == floor and other.state in (ST_OPENING, ST_OPEN):
                if other.indicator in (direction, NONE):
                    return False
        # Avoid conga-line bunching when another assigned car is right behind/next to this floor
        if req.owner is not None and req.owner != car.idx:
            oc = cars[req.owner]
            if not oc.in_maint and oc.load < BYPASS_KG and abs(oc.floor - floor) <= 2:
                if car.count >= 3 or car.load >= 450:
                    return False
        return True

    def _work_ahead(self, car: CabinState, floor: int, direction: str) -> bool:
        for f in car.active_car_stops():
            if is_ahead(floor, f, direction):
                return True
        if not car.in_maint and not car.has_vip_onboard():
            for f, _ in car.hall_orders:
                if is_ahead(floor, f, direction):
                    return True
        return False

    def _choose_moving_indicator(
        self,
        now: int,
        car: CabinState,
        view,
        floor: int,
        travel: str,
        has_car_stop: bool,
        want_hall_same: bool,
        want_hall_opp: bool,
        ahead_work: bool,
        cars: List[CabinState],
    ) -> str:
        if car.in_maint:
            return OUT
        if floor == EXEC_FLOOR:
            return DOWN if self.planner.has_request(EXEC_FLOOR, DOWN) else OUT
        opp = flip_dir(travel)
        if want_hall_same:
            return travel
        if want_hall_opp:
            return opp

        # Pure car stop: check remaining load after unloading at this floor
        after_load = max(0, view.load - car.confirmed_stops.get(floor, 0))
        rem_stops = car.active_car_stops() - {floor}
        if after_load >= 960 and rem_stops:
            return OUT

        if ahead_work:
            if (travel == UP and floor < PUBLIC_TOP) or (travel == DOWN and floor > LOBBY_FLOOR):
                return travel

        # No remaining work ahead in travel direction: match local waiting calls
        if after_load < 960:
            has_same = self._opportunistic_ok(now, car, floor, travel, cars) or (floor, travel) in car.hall_orders
            has_opp = self._opportunistic_ok(now, car, floor, opp, cars) or (floor, opp) in car.hall_orders
            if has_same and not has_opp:
                return travel
            if has_opp and not has_same:
                return opp
            if has_same and has_opp:
                # Pick the older / larger waiting call's direction
                r_same = self.planner.requests.get((floor, travel))
                r_opp = self.planner.requests.get((floor, opp))
                if r_same and r_opp:
                    if r_same.queue_est != r_opp.queue_est:
                        return travel if r_same.queue_est > r_opp.queue_est else opp
                    return travel if r_same.first_t <= r_opp.first_t else opp
                return travel

        if rem_stops:
            if any(is_ahead(floor, x, opp) for x in rem_stops):
                return opp
        if floor == LOBBY_FLOOR:
            return UP
        if floor == PUBLIC_TOP:
            return DOWN
        return OUT if after_load >= 960 else NONE

    def _choose_idle_car_indicator(self, car: CabinState, view, floor: int, cars: List[CabinState]) -> str:
        if car.in_maint:
            return OUT
        if floor == EXEC_FLOOR:
            return DOWN if self.planner.has_request(EXEC_FLOOR, DOWN) else OUT
        after_load = max(0, view.load - car.confirmed_stops.get(floor, 0))
        rem = car.active_car_stops() - {floor}
        if after_load >= 960 and rem:
            return OUT
        has_above = any(x > floor for x in rem)
        has_below = any(x < floor for x in rem)
        if has_above and not has_below:
            return UP
        if has_below and not has_above:
            return DOWN
        if not rem and after_load < BYPASS_KG:
            for d in (car.heading, UP, DOWN):
                if d in DIRS and self.planner.has_request(floor, d):
                    return d
        if floor == LOBBY_FLOOR:
            return UP
        if floor == PUBLIC_TOP:
            return DOWN
        return NONE

    def _compatible_idle_dirs(self, car: CabinState, floor: int) -> Tuple[str, ...]:
        stops = car.active_car_stops()
        if not stops:
            return (UP, DOWN)
        above = any(x > floor for x in stops)
        below = any(x < floor for x in stops)
        if above and not below:
            return (UP,)
        if below and not above:
            return (DOWN,)
        if car.heading in DIRS:
            return (car.heading,)
        return (UP, DOWN)

    def _pick_hall_dir_here(
        self,
        now: int,
        car: CabinState,
        floor: int,
        allowed_dirs: Tuple[str, ...],
        cars: List[CabinState],
    ) -> Optional[str]:
        # Prefer assigned hall calls first, then opportunistic
        cands = []
        for d in allowed_dirs:
            req = self.planner.requests.get((floor, d))
            if req is None or req.vip:
                continue
            if (floor, d) in car.hall_orders or self._opportunistic_ok(now, car, floor, d, cars):
                owned_rank = 0 if (floor, d) in car.hall_orders else 1
                cands.append((owned_rank, req.first_t, d))
        if not cands:
            return None
        cands.sort()
        return cands[0][2]

    @staticmethod
    def _pick_step_direction(floor: int, heading: str, targets: set) -> str:
        above = [x for x in targets if x > floor]
        below = [x for x in targets if x < floor]
        if heading == UP and above:
            return UP
        if heading == DOWN and below:
            return DOWN
        if above and below:
            return UP if (min(above) - floor) <= (floor - max(below)) else DOWN
        if above:
            return UP
        if below:
            return DOWN
        return NONE

    def _pick_hall_step_direction(self, now: int, floor: int, car: CabinState) -> str:
        above_reqs = []
        below_reqs = []
        for key in car.hall_orders:
            req = self.planner.requests.get(key)
            if req is None or req.floor == floor or req.floor == EXEC_FLOOR:
                continue
            if req.floor > floor:
                above_reqs.append(req)
            else:
                below_reqs.append(req)
        if above_reqs and not below_reqs:
            return UP
        if below_reqs and not above_reqs:
            return DOWN
        if not above_reqs and not below_reqs:
            return NONE

        # Both sides have hall orders: compare weighted sweep throughput
        up_w = sum(r.queue_est * (1.0 + min(1.0, r.wait_time(now) / 140.0)) for r in above_reqs)
        dn_w = sum(r.queue_est * (1.0 + min(1.0, r.wait_time(now) / 140.0)) for r in below_reqs)
        up_span = max(r.floor for r in above_reqs) - floor
        dn_span = floor - min(r.floor for r in below_reqs)
        up_score = up_w / max(1.0, float(up_span))
        dn_score = dn_w / max(1.0, float(dn_span))
        if car.heading == UP:
            up_score *= 1.15
        elif car.heading == DOWN:
            dn_score *= 1.15
        return UP if up_score >= dn_score else DOWN

    @staticmethod
    def _legal_move(floor: int, direction: str, allow_exec: bool) -> bool:
        nxt = floor + dir_delta(direction)
        top = EXEC_FLOOR if allow_exec else PUBLIC_TOP
        return MIN_FLOOR <= nxt <= top
