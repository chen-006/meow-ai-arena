# -*- coding: utf-8 -*-
"""Exact trajectory ETA estimator and joint multi-car hall call optimizer."""
from __future__ import annotations

from typing import Dict, List, Optional, Set, Tuple

from .demand import DemandTracker
from .specs import (
    BYPASS_KG,
    CAR_TOTAL,
    DOWN,
    EXEC_FLOOR,
    LOBBY_FLOOR,
    MODE_UPPEAK,
    NONE,
    RATED_KG,
    SEC_AVG_STOP,
    SEC_DOOR_CLOSE,
    SEC_DOOR_OPEN,
    SEC_DWELL,
    SEC_MOVE,
    ST_CLOSING,
    ST_IDLE,
    ST_MOVING,
    ST_OPEN,
    ST_OPENING,
    UP,
    VIP_MAX_BOARD_KG,
    dir_delta,
    flip_dir,
)
from .state import CabinState, HallRequest, ReqKey

INF = 1e9


class DispatchPlanner:
    """Maintains all active hall requests and optimizes car-to-request assignments."""

    def __init__(self, demand: DemandTracker) -> None:
        self.demand = demand
        self.requests: Dict[ReqKey, HallRequest] = {}
        # Recent served call metadata for spillover seniority & queue-size inheritance
        self._last_served: Dict[ReqKey, Tuple[int, int, int]] = {}  # key -> (open_t, orig_first_t, prev_spills)
        self._last_close_info: Dict[ReqKey, Tuple[int, int, int]] = {}  # key -> (close_t, boarded, load)

    # ---------- Request Book Operations ----------

    def note_door_close(self, now: int, floor: int, indicator: str, boarded: int, load: int) -> None:
        if indicator == 'OUT':
            return
        self.demand.note_departure(now, floor, indicator, boarded, load)
        dirs = (UP, DOWN) if indicator == NONE else (indicator,)
        for d in dirs:
            self._last_close_info[(floor, d)] = (now, boarded, load)

    def register(
        self,
        now: int,
        floor: int,
        direction: str,
        vip: bool,
        is_closing_edge: bool = False,
    ) -> Optional[HallRequest]:
        if floor == EXEC_FLOOR and not vip:
            return None
        if (floor == LOBBY_FLOOR and direction == DOWN) or (floor == EXEC_FLOOR and direction == UP):
            return None
        key: ReqKey = (floor, direction)
        req = self.requests.get(key)
        if req is not None:
            gap = now - req.last_t
            req.last_t = now
            req.press_count += 1
            if 1 <= gap < 55:
                req.queue_est = min(12, req.queue_est + 1)
            if vip and not req.vip:
                req.vip = True
            return req

        first_t = now
        queue_est = 1
        spill_count = 0
        if is_closing_edge:
            # Leftover passengers couldn't fit on the car that just closed!
            prev = self._last_served.get(key)
            if prev is not None and now - prev[0] <= 45:
                first_t = prev[1]
                spill_count = prev[2] + 1
            cinfo = self._last_close_info.get(key)
            if cinfo is not None and now - cinfo[0] <= 2:
                boarded, load = cinfo[1], cinfo[2]
                if load >= BYPASS_KG:
                    queue_est = min(10, max(3, boarded))
                else:
                    queue_est = max(2, min(6, boarded))
            else:
                queue_est = 3
            if floor == LOBBY_FLOOR and direction == UP:
                self.demand.note_lobby_spill(now)

        req = HallRequest(
            floor=floor,
            direction=direction,
            first_t=first_t,
            last_t=now,
            vip=bool(vip),
            queue_est=queue_est,
            spill_count=spill_count,
        )
        self.requests[key] = req
        return req

    def clear_at_open(self, now: int, floor: int, indicator: str, cars: List[CabinState]) -> List[HallRequest]:
        if indicator == 'OUT':
            return []
        dirs = (UP, DOWN) if indicator == NONE else (indicator,)
        removed: List[HallRequest] = []
        for d in dirs:
            key = (floor, d)
            req = self.requests.pop(key, None)
            if req is not None:
                removed.append(req)
                self._last_served[key] = (now, req.first_t, req.spill_count)
            for c in cars:
                c.hall_orders.discard(key)
                if c.vip_pickup == key:
                    c.vip_pickup = None
        return removed

    def release_car(self, car: CabinState, include_vip: bool = True) -> None:
        for key in list(car.hall_orders):
            req = self.requests.get(key)
            if req is not None and req.owner == car.idx:
                req.owner = None
                req.assigned_t = -1
        car.hall_orders.clear()
        if include_vip and car.vip_pickup is not None:
            req = self.requests.get(car.vip_pickup)
            if req is not None and req.owner == car.idx:
                req.owner = None
                req.assigned_t = -1
            car.vip_pickup = None

    def release_single(self, key: ReqKey, cars: List[CabinState]) -> None:
        req = self.requests.get(key)
        if req is not None:
            if req.owner is not None:
                cars[req.owner].hall_orders.discard(key)
                if cars[req.owner].vip_pickup == key:
                    cars[req.owner].vip_pickup = None
            req.owner = None
            req.assigned_t = -1

    def has_request(self, floor: int, direction: str) -> bool:
        return (floor, direction) in self.requests

    def has_any_at(self, floor: int) -> bool:
        return (floor, UP) in self.requests or (floor, DOWN) in self.requests

    def active_count(self) -> int:
        return len(self.requests)

    # ---------- Physical Trajectory & Load Prediction ----------

    @staticmethod
    def startup_delay(now: int, car: CabinState, view) -> float:
        age = max(0, now - car.state_enter_t)
        if view.state == ST_IDLE:
            return 0.0
        if view.state == ST_MOVING:
            # Credit 1s if already 1 tick into crossing the next floor
            moved = max(0, now - max(car.state_enter_t, car.floor_enter_t))
            return -1.0 if moved >= 1 else 0.0
        if view.state == ST_CLOSING:
            return float(max(1, SEC_DOOR_CLOSE - age))
        if view.state == ST_OPENING:
            return float(max(1, SEC_DOOR_OPEN - age) + SEC_DWELL + SEC_DOOR_CLOSE)
        if view.state == ST_OPEN:
            return float(SEC_DWELL + SEC_DOOR_CLOSE)
        return 0.0

    @staticmethod
    def effective_dir(car: CabinState, view) -> str:
        if view.moving > 0:
            return UP
        if view.moving < 0:
            return DOWN
        stops = car.active_car_stops()
        if car.heading in (UP, DOWN):
            if stops:
                s = dir_delta(car.heading)
                if any((f - view.floor) * s > 0 for f in stops):
                    return car.heading
            elif car.hall_orders:
                s = dir_delta(car.heading)
                if any((f - view.floor) * s > 0 for f, _ in car.hall_orders):
                    return car.heading
        if stops:
            above = [f for f in stops if f > view.floor]
            below = [f for f in stops if f < view.floor]
            if above and not below:
                return UP
            if below and not above:
                return DOWN
            if above and below:
                return UP if (min(above) - view.floor) <= (view.floor - max(below)) else DOWN
        return NONE

    def projected_load_at(self, car: CabinState, view, target_floor: int, eff_dir: str) -> int:
        """Predict cabin load upon arriving at target_floor along current sweep."""
        if view.count == 0:
            return 0
        load = view.load
        if eff_dir == NONE:
            return load
        sign = dir_delta(eff_dir)
        dist = (target_floor - view.floor) * sign
        if dist >= 0:
            # Unload confirmed riders stopping strictly before or at target_floor in eff_dir
            for f, w in car.confirmed_stops.items():
                d = (f - view.floor) * sign
                if 0 < d <= dist:
                    load -= w
            return max(0, load)
        # Reversal: first unload everything along eff_dir, then along opposite dir up to target
        for f, w in car.confirmed_stops.items():
            d = (f - view.floor) * sign
            if d > 0:
                load -= w
        far = view.floor
        for f in car.confirmed_stops:
            if (f - view.floor) * sign > 0:
                if (sign > 0 and f > far) or (sign < 0 and f < far):
                    far = f
        rev_sign = -sign
        rev_dist = (target_floor - far) * rev_sign
        for f, w in car.confirmed_stops.items():
            if (f - view.floor) * sign <= 0:
                d = (f - far) * rev_sign
                if 0 <= d <= rev_dist:
                    load -= w
        return max(0, load)

    def simulate_sweep_cost(
        self,
        now: int,
        car: CabinState,
        view,
        hall_set: List[HallRequest],
        forced_dir: Optional[str] = None,
    ) -> Tuple[float, Dict[ReqKey, float]]:
        """Simulate LOOK sweep serving car's cabin stops + hall_set; return (total_wait_score, per_req_eta)."""
        if forced_dir is None and view.state != ST_MOVING and len(hall_set) >= 2:
            eff_d = self.effective_dir(car, view)
            if eff_d == NONE:
                pos = view.floor
                has_up = any(r.floor > pos for r in hall_set)
                has_dn = any(r.floor < pos for r in hall_set)
                if has_up and has_dn:
                    s_up, e_up = self.simulate_sweep_cost(now, car, view, hall_set, forced_dir=UP)
                    s_dn, e_dn = self.simulate_sweep_cost(now, car, view, hall_set, forced_dir=DOWN)
                    return (s_up, e_up) if s_up <= s_dn else (s_dn, e_dn)

        base_t = self.startup_delay(now, car, view)
        pos = view.floor
        car_stops = car.active_car_stops()
        eff_dir = forced_dir if forced_dir is not None else self.effective_dir(car, view)

        # Build map of stops: floor -> (has_car_stop, set of hall reqs at floor)
        rem_car = set(car_stops)
        rem_halls: Dict[ReqKey, HallRequest] = {r.key: r for r in hall_set}

        # Immediate open check at current floor if already open and compatible
        etas: Dict[ReqKey, float] = {}
        if view.state in (ST_OPENING, ST_OPEN):
            for key in list(rem_halls.keys()):
                f, d = key
                if f == pos and view.indicator in (NONE, d) and view.load < BYPASS_KG:
                    etas[key] = 0.0
                    del rem_halls[key]

        if not rem_halls:
            return 0.0, etas

        # If moving and currently at pos, first eligible floor in moving dir is pos + moving
        t = max(0.0, base_t)
        cur_floor = pos
        if view.state == ST_MOVING:
            cur_dir = UP if view.moving > 0 else DOWN
            # If no demand ahead in moving dir, we must reach next floor (pos + moving), halt, then reverse
            sign = dir_delta(cur_dir)
            ahead_floors = [f for f in rem_car if (f - pos) * sign > 0] + [
                f for f, _ in rem_halls if (f - pos) * sign > 0
            ]
            if not ahead_floors:
                nxt = pos + sign
                if LOBBY_FLOOR <= nxt <= EXEC_FLOOR:
                    t = max(0.0, SEC_MOVE + base_t)
                    cur_floor = nxt
                cur_dir = flip_dir(cur_dir)
            else:
                # Apply fractional motion credit only on the first leg
                t = base_t
        else:
            cur_dir = eff_dir

        if cur_dir == NONE:
            all_fs = list(rem_car) + [f for f, _ in rem_halls]
            nearest = min(all_fs, key=lambda f: (abs(f - cur_floor), f))
            if nearest > cur_floor:
                cur_dir = UP
            elif nearest < cur_floor:
                cur_dir = DOWN
            else:
                # At same floor while idle: pick direction of hall call
                for f, d in sorted(rem_halls.keys()):
                    if f == cur_floor:
                        cur_dir = d
                        break

        # Simulate up to 3 sweeps (same dir -> reverse -> return)
        rider_delay_pen = 0.0
        n_riders = view.count
        for _pass in range(3):
            if not rem_halls:
                break
            sign = dir_delta(cur_dir)
            if sign == 0:
                cur_dir = UP if cur_floor < EXEC_FLOOR else DOWN
                sign = dir_delta(cur_dir)

            # Collect all stops in cur_dir from cur_floor (including cur_floor if not already moving past it)
            min_step = 1 if (_pass == 0 and view.state == ST_MOVING) else 0
            cand_floors: Set[int] = set()
            for f in rem_car:
                if (f - cur_floor) * sign >= min_step:
                    cand_floors.add(f)
            for (f, d) in rem_halls:
                if (f - cur_floor) * sign >= min_step and d == cur_dir:
                    cand_floors.add(f)

            # Also include furthest opposite-direction hall call in cur_dir if we need to go there to turn around
            opp = flip_dir(cur_dir)
            opp_ahead = [f for (f, d) in rem_halls if d == opp and (f - cur_floor) * sign >= min_step]
            far_stop = None
            if cand_floors:
                far_stop = max(cand_floors) if sign > 0 else min(cand_floors)
            if opp_ahead:
                far_opp = max(opp_ahead) if sign > 0 else min(opp_ahead)
                if far_stop is None or (far_opp - far_stop) * sign > 0:
                    cand_floors.add(far_opp)
                    far_stop = far_opp

            ordered = sorted(cand_floors) if sign > 0 else sorted(cand_floors, reverse=True)
            for f in ordered:
                dist = abs(f - cur_floor)
                t = max(0.0, t + dist * SEC_MOVE)
                cur_floor = f
                had_car = f in rem_car
                if had_car:
                    rem_car.discard(f)
                # Serve same-dir hall call at f
                same_key = (f, cur_dir)
                served_same = same_key in rem_halls
                if served_same:
                    etas[same_key] = t + SEC_DOOR_OPEN
                    del rem_halls[same_key]
                # If this is the turnaround floor (no more stops ahead in cur_dir), also serve opp-dir call
                is_turn = (f == far_stop) and not any(
                    (x - f) * sign > 0 for x in rem_car
                ) and not any(
                    (x - f) * sign > 0 for (x, _) in rem_halls
                )
                opp_key = (f, opp)
                served_opp = False
                if is_turn and opp_key in rem_halls and not served_same:
                    etas[opp_key] = t + SEC_DOOR_OPEN
                    del rem_halls[opp_key]
                    served_opp = True
                if not had_car and (served_same or served_opp) and n_riders > 0:
                    riders_beyond = sum(
                        cnt for cf, cnt in car.confirmed_riders.items() if (cf - f) * sign > 0
                    )
                    if riders_beyond > 0:
                        rider_delay_pen += 0.10 * SEC_AVG_STOP * riders_beyond
                if rem_halls:
                    t += SEC_AVG_STOP
            cur_dir = flip_dir(cur_dir)

        # Any unreached (shouldn't happen)
        for key in rem_halls:
            etas[key] = t + 40.0

        total_score = rider_delay_pen
        for req in hall_set:
            eta = etas[req.key]
            age = req.wait_time(now)
            # Weight by estimated waiting party size (directly matches sum of individual waits!)
            party_w = self.demand.est_waiting_party(
                now, req.floor, req.direction, age, req.queue_est, req.spill_count
            )
            age_mult = 1.0 + (age / 130.0) + max(0.0, (age - 70.0) / 55.0)
            req_score = eta * party_w * age_mult
            # Extra slight priority for lobby UP in UPPEAK
            if self.demand.mode == MODE_UPPEAK and req.floor == LOBBY_FLOOR and req.direction == UP:
                req_score *= 1.25
                if view.count == 0 and view.floor <= 3:
                    req_score -= 6.0
            # Soft load risk penalty
            proj_load = self.projected_load_at(car, view, req.floor, eff_dir)
            if proj_load >= 600:
                req_score += ((proj_load - 550) / 250.0) ** 2 * 14.0
            # Soft ghost floor deprioritization
            req_score += self.demand.ghost_penalty(now, req.floor, req.direction)
            total_score += req_score

        return total_score, etas

    def best_idle_hall_dir(self, now: int, car: CabinState, view) -> str:
        """Compare exact sweep wait cost starting UP vs DOWN for an idle car's hall_orders."""
        reqs = [
            self.requests[k] for k in car.hall_orders
            if k in self.requests and k[0] != view.floor and k[0] != EXEC_FLOOR
        ]
        if not reqs:
            return NONE
        has_up = any(r.floor > view.floor for r in reqs)
        has_dn = any(r.floor < view.floor for r in reqs)
        if has_up and not has_dn:
            return UP
        if has_dn and not has_up:
            return DOWN
        s_up, _ = self.simulate_sweep_cost(now, car, view, reqs, forced_dir=UP)
        s_dn, _ = self.simulate_sweep_cost(now, car, view, reqs, forced_dir=DOWN)
        if car.heading == UP:
            s_up *= 0.94
        elif car.heading == DOWN:
            s_dn *= 0.94
        return UP if s_up <= s_dn else DOWN

    # ---------- Main Assignment Pass ----------

    def rebalance(self, now: int, cars: List[CabinState], views) -> None:
        # 1. Clean invalid assignments (maint, vip express, full load, vanished calls)
        for c in cars:
            if c.vip_pickup is not None and c.vip_pickup not in self.requests:
                c.vip_pickup = None
            if c.in_maint or c.has_vip_onboard():
                self.release_car(c, include_vip=True)
                continue
            v = views[c.idx]
            if v.load >= BYPASS_KG:
                # Release ordinary hall calls where predicted load on arrival is still >= BYPASS_KG
                eff_dir = self.effective_dir(c, v)
                for key in list(c.hall_orders):
                    if self.projected_load_at(c, v, key[0], eff_dir) >= BYPASS_KG:
                        self.release_single(key, cars)

        # Clean orphaned owners in requests
        for req in self.requests.values():
            if req.owner is not None:
                c = cars[req.owner]
                if c.in_maint or c.has_vip_onboard():
                    req.owner = None
                    req.assigned_t = -1
                elif not req.vip and req.key not in c.hall_orders:
                    req.owner = None
                    req.assigned_t = -1
                elif req.vip and c.vip_pickup != req.key:
                    req.owner = None
                    req.assigned_t = -1

        # 2. Assign VIP hall calls FIRST (dedicated fastest pickup!)
        vip_reqs = sorted(
            [r for r in self.requests.values() if r.vip],
            key=lambda r: (r.first_t, r.floor, r.direction),
        )
        vip_busy: Set[int] = {c.idx for c in cars if c.has_vip_onboard()}
        for req in vip_reqs:
            if req.owner is not None and not cars[req.owner].in_maint and not cars[req.owner].has_vip_onboard():
                if views[req.owner].load < VIP_MAX_BOARD_KG:
                    vip_busy.add(req.owner)
                    continue
                self.release_single(req.key, cars)

            best_cid = self._pick_vip_car(now, req, cars, views, vip_busy)
            if best_cid is not None:
                c = cars[best_cid]
                self.release_car(c, include_vip=False)
                c.vip_pickup = req.key
                c.standby_floor = None
                req.owner = best_cid
                req.assigned_t = now
                vip_busy.add(best_cid)

        # 3. Assign ordinary hall calls via joint optimization
        ord_reqs = sorted(
            [r for r in self.requests.values() if not r.vip and r.floor != EXEC_FLOOR],
            key=lambda r: (r.first_t, r.floor, r.direction),
        )
        if not ord_reqs:
            for c in cars:
                c.lobby_express = False
            return

        avail_cars = [c for c in cars if not c.in_maint and c.idx not in vip_busy]
        if not avail_cars:
            for r in ord_reqs:
                if r.owner is not None:
                    self.release_single(r.key, cars)
            return

        # 3a. Dedicated lobby-shuttle reservation for heavy/spilled-over lobby crowds + 2nd-car staging
        reserved_assign: Dict[int, HallRequest] = {}
        staging_lobby_cid: Optional[int] = None
        if len(avail_cars) >= 2:
            lobby_req = self.requests.get((LOBBY_FLOOR, UP))
            if lobby_req is not None and not lobby_req.vip and len(ord_reqs) > 1:
                l_age = lobby_req.wait_time(now)
                l_party = self.demand.est_waiting_party(
                    now, LOBBY_FLOOR, UP, l_age, lobby_req.queue_est, lobby_req.spill_count
                )
                # Trigger when lobby spilled over OR heavy waiting party (>= 5.5)
                if lobby_req.spill_count >= 1 or l_party >= 5.5:
                    best_cid = None
                    best_eta = INF
                    for c in avail_cars:
                        v = views[c.idx]
                        eff_dir = self.effective_dir(c, v)
                        if self.projected_load_at(c, v, LOBBY_FLOOR, eff_dir) >= BYPASS_KG:
                            continue
                        _, etas = self.simulate_sweep_cost(now, c, v, [lobby_req])
                        eta = etas[lobby_req.key]
                        if lobby_req.owner == c.idx or c.lobby_express:
                            eta -= 10.0
                        eta += 1.5 * v.count
                        if eta < best_eta - 1e-6 or (abs(eta - best_eta) <= 1e-6 and (best_cid is None or c.idx < best_cid)):
                            best_eta = eta
                            best_cid = c.idx
                    if best_cid is not None:
                        reserved_assign[best_cid] = lobby_req

            # Pre-stage a 2nd car to 1F while a car is actively loading a heavy wave at 1F (or right after spill)
            if not reserved_assign and len(avail_cars) >= 2:
                car_loading_heavy_1f = any(
                    not c.in_maint
                    and views[c.idx].floor == LOBBY_FLOOR
                    and views[c.idx].state in (ST_OPEN, ST_CLOSING)
                    and views[c.idx].indicator in (UP, NONE)
                    and (c.door_boarded >= 5 or views[c.idx].load >= 680)
                    for c in cars
                )
                recent_spill = (now - self.demand.last_lobby_spill_t <= 55)
                if car_loading_heavy_1f or (recent_spill and self.demand.lobby_surge_active(now)):
                    already_at_1f = any(
                        views[c.idx].floor <= 2 and views[c.idx].count == 0
                        for c in avail_cars
                    )
                    if not already_at_1f:
                        cands_stage = [
                            c for c in avail_cars
                            if not (views[c.idx].floor == LOBBY_FLOOR and views[c.idx].state in (ST_OPENING, ST_OPEN, ST_CLOSING))
                        ]
                        if len(cands_stage) >= 2:
                            best_sc = None
                            best_seta = INF
                            for c in cands_stage:
                                v = views[c.idx]
                                fake_req = HallRequest(floor=LOBBY_FLOOR, direction=UP, first_t=now, last_t=now)
                                _, etas = self.simulate_sweep_cost(now, c, v, [fake_req])
                                seta = etas[(LOBBY_FLOOR, UP)] + 1.5 * v.count
                                if c.lobby_express or c.standby_floor == LOBBY_FLOOR:
                                    seta -= 8.0
                                if seta < best_seta - 1e-6:
                                    best_seta = seta
                                    best_sc = c.idx
                            if best_sc is not None and best_seta <= 75.0:
                                staging_lobby_cid = best_sc

        rem_ord_reqs = [r for r in ord_reqs if r not in reserved_assign.values()]
        pool_cars = [c for c in avail_cars if c.idx not in reserved_assign and c.idx != staging_lobby_cid]
        if not pool_cars:
            staging_lobby_cid = None
            pool_cars = [c for c in avail_cars if c.idx not in reserved_assign]

        # Precompute eligibility matrix: req -> list of eligible cars
        elig: Dict[ReqKey, List[int]] = {}
        for req in rem_ord_reqs:
            cands: List[int] = []
            for c in pool_cars:
                v = views[c.idx]
                eff_dir = self.effective_dir(c, v)
                if v.load >= RATED_KG - 40 and self.projected_load_at(c, v, req.floor, eff_dir) >= BYPASS_KG:
                    continue
                if self.projected_load_at(c, v, req.floor, eff_dir) >= BYPASS_KG:
                    continue
                cands.append(c.idx)
            elig[req.key] = cands

        # Start from current valid assignment (preserving proximity lock to prevent thrash)
        assign: Dict[int, List[HallRequest]] = {c.idx: [] for c in pool_cars}
        unassigned: List[HallRequest] = []
        locked_keys: Set[ReqKey] = set()

        for req in rem_ord_reqs:
            if req.owner is not None and req.owner in assign and req.owner in elig[req.key]:
                assign[req.owner].append(req)
                v = views[req.owner]
                # Lock if car is very close (<= 2 floors) and moving/idle toward it
                if abs(v.floor - req.floor) <= 2 and v.load < BYPASS_KG:
                    locked_keys.add(req.key)
            else:
                unassigned.append(req)

        # Cache per-car costs (with gentle anti-bunching for same-direction nearby cars)
        def eval_car(cid: int, rlist: List[HallRequest]) -> float:
            sc, _ = self.simulate_sweep_cost(now, cars[cid], views[cid], rlist)
            if rlist:
                cv = views[cid]
                if cv.moving != 0:
                    for oc in pool_cars:
                        if oc.idx == cid:
                            continue
                        ov = views[oc.idx]
                        if ov.moving == cv.moving and abs(ov.floor - cv.floor) <= 2 and assign[oc.idx]:
                            sc += 7.0
            return sc

        car_cost: Dict[int, float] = {}
        for cid, rlist in assign.items():
            car_cost[cid] = eval_car(cid, rlist)

        # Greedy insertion of unassigned calls by minimum marginal global cost
        for req in unassigned:
            cands = elig[req.key]
            if not cands:
                req.owner = None
                continue
            best_cid = None
            best_delta = INF
            for cid in cands:
                new_list = assign[cid] + [req]
                new_c = eval_car(cid, new_list)
                delta = new_c - car_cost[cid]
                # Tie-break deterministically by car index
                if best_cid is None or delta < best_delta - 1e-6 or (abs(delta - best_delta) <= 1e-6 and cid < best_cid):
                    best_delta = delta
                    best_cid = cid
            if best_cid is not None:
                assign[best_cid].append(req)
                car_cost[best_cid] += best_delta

        # 1-opt refinement pass (reassign any non-locked call if strictly better by hysteresis margin)
        hysteresis = 3.5
        for _round in range(2):
            improved = False
            for req in rem_ord_reqs:
                if req.key in locked_keys:
                    continue
                cur_cid = None
                for cid, rlist in assign.items():
                    if req in rlist:
                        cur_cid = cid
                        break
                if cur_cid is None:
                    continue
                cands = elig[req.key]
                if len(cands) <= 1:
                    continue
                without_cur = [r for r in assign[cur_cid] if r is not req]
                cost_without_cur = eval_car(cur_cid, without_cur)
                cur_marginal = car_cost[cur_cid] - cost_without_cur

                best_alt = None
                best_alt_marginal = INF
                for cid in cands:
                    if cid == cur_cid:
                        continue
                    with_alt = assign[cid] + [req]
                    cost_with_alt = eval_car(cid, with_alt)
                    alt_marginal = cost_with_alt - car_cost[cid]
                    if alt_marginal < best_alt_marginal:
                        best_alt_marginal = alt_marginal
                        best_alt = cid

                margin = hysteresis if req.owner == cur_cid else 0.5
                if best_alt is not None and best_alt_marginal + margin < cur_marginal:
                    assign[cur_cid] = without_cur
                    car_cost[cur_cid] = cost_without_cur
                    assign[best_alt].append(req)
                    car_cost[best_alt] += best_alt_marginal
                    improved = True
            if not improved:
                break

        # Commit assignments to CabinState and HallRequest
        for c in cars:
            c.lobby_express = False
        for c in avail_cars:
            c.hall_orders.clear()
        if staging_lobby_cid is not None:
            cars[staging_lobby_cid].lobby_express = True
            cars[staging_lobby_cid].standby_floor = LOBBY_FLOOR
        for cid, req in reserved_assign.items():
            c = cars[cid]
            c.lobby_express = True
            c.hall_orders.add(req.key)
            if req.owner != cid:
                req.owner = cid
                req.assigned_t = now
            c.standby_floor = None
        for cid, rlist in assign.items():
            c = cars[cid]
            for req in rlist:
                c.hall_orders.add(req.key)
                if req.owner != cid:
                    req.owner = cid
                    req.assigned_t = now
                c.standby_floor = None

        # Any request still not in any car's hall_orders becomes unassigned
        for req in ord_reqs:
            if req.owner is not None and req.key not in cars[req.owner].hall_orders:
                req.owner = None
                req.assigned_t = -1

    def _pick_vip_car(
        self,
        now: int,
        req: HallRequest,
        cars: List[CabinState],
        views,
        vip_busy: Set[int],
    ) -> Optional[int]:
        """Select fastest available car for a VIP pickup (strongly prefers empty cars)."""
        candidates: List[Tuple[float, int]] = []
        for c in cars:
            if c.in_maint or c.idx in vip_busy:
                continue
            v = views[c.idx]
            if v.load >= VIP_MAX_BOARD_KG:
                continue
            delay = self.startup_delay(now, c, v)
            dist = abs(v.floor - req.floor)
            eta = max(0.0, delay) + dist * SEC_MOVE
            if v.state == ST_MOVING:
                want_up = req.floor > v.floor
                if (want_up and v.moving < 0) or ((not want_up) and v.moving > 0) and req.floor != v.floor:
                    eta += 2 * SEC_MOVE
            if v.count > 0:
                # Prefer empty cars so VIP gets clean direct pickup without mixing with riders
                eta += 18.0 + 3.0 * v.count
            if v.load >= BYPASS_KG:
                eta += 60.0
            candidates.append((eta, c.idx))
        if not candidates:
            return None
        candidates.sort()
        return candidates[0][1]
