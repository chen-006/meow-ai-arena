# -*- coding: utf-8 -*-
"""Route construction and collective hall-call control."""
from .model import (
    CarMode,
    DOWN,
    IDLE,
    MOVING,
    NONE,
    UP,
    direction_between,
)


class Router:
    def __init__(self, halls, car_calls, assignments, policy, standby, demand, doors):
        self.halls = halls
        self.car_calls = car_calls
        self.assignments = assignments
        self.policy = policy
        self.standby = standby
        self.demand = demand
        self.doors = doors
        self.runtimes = []
        self.last_decisions = {}

    def bind(self, runtimes):
        self.runtimes = runtimes

    def synchronise(self, tick, views):
        for view in views:
            runtime = self.runtimes[view.index]
            if view.floor != runtime.last_floor:
                runtime.last_floor = view.floor
                runtime.last_progress_tick = tick
            if view.state == MOVING and view.moving:
                runtime.direction = UP if view.moving > 0 else DOWN
            if view.state == IDLE:
                if runtime.last_state != IDLE:
                    runtime.idle_since = tick
            else:
                runtime.idle_since = 0
            runtime.last_state = view.state
            runtime.last_load = view.load
            runtime.last_count = view.count
            runtime.last_indicator = view.indicator
            if runtime.mode == CarMode.RECOVERING and tick >= runtime.available_at:
                runtime.mode = CarMode.AVAILABLE
                runtime.available_at = tick
            target = runtime.target
            if target is not None and not self.halls.contains(target):
                runtime.target = None
                self.assignments.release_car(view.index)
            if runtime.under_maintenance and target is not None:
                runtime.target = None
                self.assignments.release_car(view.index)
        self.assignments.synchronise(self.halls.keys(), set())

    def dispatch_idle(self, tick, views):
        idle = [
            view
            for view in views
            if view.state == IDLE
            and self.runtimes[view.index].available
            and not self.runtimes[view.index].destinations
        ]
        if not idle:
            return
        calls = list(self.halls)
        if not calls:
            return
        taken = self.assignments.taken()
        vip_calls = [call for call in calls if call.vip]
        ordinary_calls = [call for call in calls if not call.vip]

        # Executive calls are allocated first across the whole bank.  This is
        # a bank-level decision rather than a per-car tie breaker.
        for call in vip_calls:
            choices = []
            for view in idle:
                runtime = self.runtimes[view.index]
                if runtime.target is not None and runtime.target != call.key:
                    continue
                score = self.policy.score(
                    tick, call, view.index, view, runtime, self.demand, self.standby
                )
                choices.append((score, view.index, view))
            if not choices:
                continue
            choices.sort(key=lambda item: (item[0], item[1]))
            _, car, view = choices[0]
            runtime = self.runtimes[car]
            if runtime.target is not None and runtime.target != call.key:
                self.assignments.release_car(car)
            self.assignments.assign(car, call.key, tick)
            runtime.target = call.key
            taken.add(call.key)
            self.last_decisions[car] = ('vip-pickup', call.key, choices[0][0])

        for view in idle:
            car = view.index
            runtime = self.runtimes[car]
            if runtime.target is not None:
                continue
            ranked = self.policy.rank(
                tick,
                ordinary_calls,
                car,
                view,
                runtime,
                self.demand,
                self.standby,
            )
            selected = None
            for score, call in ranked:
                if call.key in taken:
                    continue
                selected = (score, call)
                break
            if selected is None:
                continue
            score, call = selected
            self.assignments.assign(car, call.key, tick)
            runtime.target = call.key
            taken.add(call.key)
            self.last_decisions[car] = ('pickup', call.key, score)

    def at_floor(self, tick, car, view):
        runtime = self.runtimes[car]
        floor = view.floor
        travel = UP if view.moving > 0 else DOWN
        runtime.direction = travel
        runtime.last_floor = floor
        runtime.last_progress_tick = tick

        allowed_destination = floor in runtime.destinations and self._destination_allowed(view, runtime)
        express = self.policy.express_for_vip(runtime)
        if express and floor not in runtime.vip_destinations:
            allowed_destination = False
        hall_call = None
        if not express and not runtime.under_maintenance and runtime.mode != CarMode.RECOVERING:
            hall_call = self.halls.get(floor, travel)
            if hall_call is None and runtime.target is not None and runtime.target[0] == floor:
                hall_call = self.halls.get(floor, runtime.target[1])
        if hall_call is not None and not self.policy.hall_stop_allowed(view, runtime):
            runtime.rejected_stops += 1
            hall_call = None

        if allowed_destination or hall_call is not None:
            indicator = self.policy.service_indicator(
                floor,
                travel,
                allowed_destination,
                hall_call,
                view,
                runtime,
                express,
            )
            announce = self.doors.announcement(floor, travel)
            announce = self.doors.prepare(
                tick, car, floor, indicator, runtime, announce
            )
            self.last_decisions[car] = (
                'stop',
                floor,
                indicator,
                'dropoff' if allowed_destination else 'hall',
            )
            return ('STOP', announce, indicator)

        if self._work_ahead(view, runtime, travel, express):
            self.last_decisions[car] = ('continue', floor, travel)
            return 'CONTINUE'
        self.last_decisions[car] = ('halt', floor, travel)
        return 'HALT'

    def _destination_allowed(self, view, runtime):
        if runtime.under_maintenance:
            # Maintenance keeps the door-enable interlock active.
            return self.policy.has_board_headroom(view)
        return True

    def _work_ahead(self, view, runtime, travel, express):
        floor = view.floor
        if travel == UP:
            if express:
                if any(f > floor for f in runtime.vip_destinations):
                    return True
                if runtime.target is not None and runtime.target[0] > floor:
                    return True
                return False
            if any(f > floor for f in runtime.destinations):
                return True
            if runtime.target is not None and runtime.target[0] > floor:
                return True
            if runtime.under_maintenance or runtime.mode == CarMode.RECOVERING:
                return False
            if not self.policy.hall_stop_allowed(view, runtime):
                return False
            return any(f > floor and d == travel for f, d in self.halls.keys())
        if travel == DOWN:
            if express:
                if any(f < floor for f in runtime.vip_destinations):
                    return True
                if runtime.target is not None and runtime.target[0] < floor:
                    return True
                return False
            if any(f < floor for f in runtime.destinations):
                return True
            if runtime.target is not None and runtime.target[0] < floor:
                return True
            if runtime.under_maintenance or runtime.mode == CarMode.RECOVERING:
                return False
            if not self.policy.hall_stop_allowed(view, runtime):
                return False
            return any(f < floor and d == travel for f, d in self.halls.keys())
        return False

    def when_idle(self, tick, car, view):
        runtime = self.runtimes[car]
        floor = view.floor
        runtime.last_floor = floor
        runtime.last_progress_tick = tick
        runtime.last_load = view.load
        runtime.last_count = view.count

        destination_here = floor in runtime.destinations and self._destination_allowed(view, runtime)
        express = self.policy.express_for_vip(runtime)
        if express and floor not in runtime.vip_destinations:
            destination_here = False
        hall_call = None
        if not express and not runtime.under_maintenance and runtime.mode != CarMode.RECOVERING:
            here = self.halls.calls_at(floor)
            if runtime.target is not None and runtime.target[0] == floor:
                preferred = self.halls.get(floor, runtime.target[1])
                if preferred is not None:
                    here = [preferred] + [c for c in here if c.key != preferred.key]
            if self.policy.hall_stop_allowed(view, runtime):
                hall_call = here[0] if here else None

        if destination_here or hall_call is not None:
            indicator = self.policy.service_indicator(
                floor,
                runtime.direction,
                destination_here,
                hall_call,
                view,
                runtime,
                express,
            )
            announce = self.doors.announcement(floor, runtime.direction)
            announce = self.doors.prepare(
                tick, car, floor, indicator, runtime, announce
            )
            self.last_decisions[car] = (
                'open',
                floor,
                indicator,
                'dropoff' if destination_here else 'hall',
            )
            return ('OPEN', announce, indicator)

        if runtime.destinations:
            direction = self._direction_to_destination(floor, runtime, express)
            if direction == NONE:
                runtime.direction = NONE
                self.last_decisions[car] = ('wait-blocked', floor)
                return 'WAIT'
            runtime.direction = direction
            self.last_decisions[car] = ('to-destination', floor, direction)
            return direction

        if runtime.target is not None and self.halls.contains(runtime.target):
            target = runtime.target
            if target[0] == floor:
                # This can happen when a call is re-latched during the same
                # tick in which the car arrives at an idle landing.
                hall_call = self.halls.get(floor, target[1])
                if hall_call is not None and self.policy.hall_stop_allowed(view, runtime):
                    indicator = hall_call.direction
                    announce = self.doors.announcement(floor, runtime.direction)
                    announce = self.doors.prepare(
                        tick, car, floor, indicator, runtime, announce
                    )
                    return ('OPEN', announce, indicator)
            direction = direction_between(floor, target[0])
            if direction != NONE:
                runtime.direction = direction
                self.last_decisions[car] = ('to-pickup', floor, target, direction)
                return direction

        runtime.direction = NONE
        runtime.target = None
        self.assignments.release_car(car)
        self.last_decisions[car] = ('standby', floor)
        return 'WAIT'

    def _direction_to_destination(self, floor, runtime, express=False):
        source = runtime.vip_destinations if express else runtime.destinations
        candidates = [f for f in source if f != floor]
        if not candidates:
            return NONE
        nearest = min(candidates, key=lambda f: (abs(f - floor), f))
        return direction_between(floor, nearest)

    def recommended_standby(self, tick, car, runtime, mode):
        return self.standby.recommend(car, runtime, mode, self.demand.hotspot(tick))

    def summary(self):
        return {
            'decisions': len(self.last_decisions),
            'targets': [runtime.target for runtime in self.runtimes],
            'directions': [runtime.direction for runtime in self.runtimes],
            'completed_trips': [runtime.completed_trips for runtime in self.runtimes],
            'rejected_stops': [runtime.rejected_stops for runtime in self.runtimes],
        }
