# -*- coding: utf-8 -*-
"""群控控制器：把事件、派梯策略和电梯状态机连接起来。"""

from dispatch.constants import (BOSS_FLOOR, DOWN, FULL_KG, IDLE, LOBBY,
                                MOVING, NONE, NORMAL, OUT, PARK_DELAY_SECONDS,
                                UP, UPPEAK, ahead, direction_between, opposite,
                                valid_floor)
from dispatch.models import CarMemory, HallCall
from dispatch.policy import AssignmentPolicy
from dispatch.routing import (nearest_target, select_next_target, targets_ahead)
from dispatch.safety import SafetyMonitor
from dispatch.telemetry import Telemetry
from dispatch.traffic import TrafficModel


class BuildingController:
    """三部电梯共享一个确定性的呼叫分配器。"""

    def __init__(self):
        self.calls = {}
        self.memories = [CarMemory(i) for i in range(3)]
        self.policy = AssignmentPolicy()
        self.safety = SafetyMonitor()
        self.traffic = TrafficModel()
        self.telemetry = Telemetry()
        self.mode = NORMAL
        self.now = 0
        self.started = False

    def on_start(self, views):
        self.calls = {}
        self.memories = [CarMemory(i) for i in range(3)]
        self.policy.reset()
        self.traffic.reset(0)
        self.telemetry.reset()
        self.mode = NORMAL
        self.now = 0
        self.started = True
        self.safety.reset(views)
        for memory, view in zip(self.memories, views):
            memory.observe(0, view)

    def on_hall_call(self, t, floor, direction, vip, views):
        self.now = t
        if not valid_floor(floor) or direction not in (UP, DOWN):
            return
        if floor == BOSS_FLOOR and not vip:
            return
        if (floor == LOBBY and direction == DOWN) or (floor == BOSS_FLOOR and direction == UP):
            return
        self.traffic.hall_call(t, floor, direction, vip)
        for memory in self.memories:
            memory.park_target = None
        key = (floor, direction)
        call = self.calls.get(key)
        if call is None:
            call = HallCall(floor, direction, t, t, bool(vip))
            self.calls[key] = call
        else:
            was_vip = call.vip
            call.press(t, vip)
            if call.vip and not was_vip:
                call.release()
        if call.assigned < 0:
            self.policy.assign_new(t, call, views, self.memories, self.calls)
        elif vip:
            self.policy.rebalance(t, self.calls, views, self.memories)

    def on_car_call(self, t, car, floor, vip, views):
        self.now = t
        if not 0 <= car < len(self.memories) or not valid_floor(floor):
            return
        memory = self.memories[car]
        memory.park_target = None
        memory.car_stops.add(floor)
        if vip:
            memory.vip_stops.add(floor)
        self.traffic.car_call(t, car, floor, vip)
        view = views[car]
        if view.state == 'OPEN' and view.count > memory.last_count:
            origin = view.floor
            direction = direction_between(origin, floor)
            self.calls.pop((origin, direction), None)

    def on_maintenance(self, t, car, on, views):
        self.now = t
        if not 0 <= car < len(self.memories):
            return
        self.memories[car].set_maintenance(t, bool(on) and views[car].state != 'OPEN')
        self.safety.note_maintenance(car, self.memories[car].maintenance)
        self.policy.rebalance(t, self.calls, views, self.memories)

    def on_mode(self, t, mode, views):
        self.now = t
        if mode not in (NORMAL, UPPEAK):
            return
        self.mode = mode
        self.traffic.set_mode(t, mode)
        self.telemetry.set_mode(mode)
        self.policy.rebalance(t, self.calls, views, self.memories)

    def on_tick(self, t, views):
        self.now = t
        for memory, view in zip(self.memories, views):
            memory.observe(t, view)
        self.safety.observe(t, views, self.memories)
        self.traffic.snapshot(t)
        self.policy.rebalance(t, self.calls, views, self.memories)

    def _owned(self, car, calls=None):
        source = self.calls if calls is None else calls
        return [call for call in source.values() if call.assigned == car]

    def _owned_here(self, car, floor):
        return sorted((call for call in self.calls.values()
                       if call.assigned == car and call.floor == floor),
                      key=lambda call: (not call.vip, call.created, call.direction))

    def _pickup_calls(self, car, view):
        memory = self.memories[car]
        if memory.maintenance or memory.vip_stops or view.load >= FULL_KG:
            return []
        if not self.safety.accepts_new(car, view, memory):
            return []
        return sorted(self._owned(car), key=lambda call: (
            not call.vip, call.floor, call.direction))

    def _work_targets(self, car, view):
        memory = self.memories[car]
        if memory.maintenance:
            return set(memory.car_stops)
        if memory.vip_stops:
            return set(memory.vip_stops)
        targets = set(memory.car_stops)
        targets.update(call.floor for call in self._pickup_calls(car, view))
        if not targets and view.count == 0 and memory.park_target is not None:
            targets.add(memory.park_target)
        return targets

    def _travel_direction(self, car, view):
        if view.moving > 0:
            return UP
        if view.moving < 0:
            return DOWN
        return self.memories[car].direction

    def _indicator(self, t, car, view, travel):
        floor = view.floor
        memory = self.memories[car]
        if memory.maintenance:
            return OUT
        if memory.vip_stops:
            remaining = set(memory.vip_stops)
            remaining.discard(floor)
            if remaining:
                target = select_next_target(floor, travel, remaining)
                return direction_between(floor, target)
            return OUT
        remaining = set(memory.car_stops)
        remaining.discard(floor)
        if remaining:
            target = select_next_target(floor, travel, remaining)
            direction = direction_between(floor, target)
            if direction != NONE:
                return direction
        here = self._owned_here(car, floor)
        if here and view.load < FULL_KG:
            vip_calls = [call for call in here if call.vip]
            if vip_calls:
                return vip_calls[0].direction
            directions = {call.direction for call in here}
            if len(directions) == 2 and view.count == 0:
                return NONE
            if travel in directions:
                return travel
            return here[0].direction
        return OUT

    def _clear_calls_at_open(self, car, floor, indicator, now):
        if indicator == OUT:
            return
        directions = (UP, DOWN) if indicator == NONE else (indicator,)
        for direction in directions:
            key = (floor, direction)
            call = self.calls.get(key)
            if call is not None:
                call.served_by = car
                del self.calls[key]

    def _open(self, t, car, view, travel, moving):
        floor = view.floor
        indicator = self._indicator(t, car, view, travel)
        memory = self.memories[car]
        memory.clear_stop(floor)
        self._clear_calls_at_open(car, floor, indicator, t)
        memory.note_stop(t, floor, indicator)
        self.safety.note_stop(t, car, floor, indicator, view)
        self.telemetry.note_stop(car)
        command = ('STOP' if moving else 'OPEN', floor, indicator)
        self.telemetry.note_command(car, command)
        return command

    @staticmethod
    def _move_toward(floor, target):
        direction = direction_between(floor, target)
        return direction if direction != NONE else 'WAIT'

    def _maintenance_floor(self, t, car, view, moving):
        memory = self.memories[car]
        targets = set(memory.car_stops)
        travel = self._travel_direction(car, view)
        if view.floor in targets:
            return self._open(t, car, view, travel, moving)
        if moving and targets_ahead(view.floor, travel, targets):
            if 1 <= view.floor + (1 if travel == UP else -1) <= 20:
                return 'CONTINUE'
        if moving:
            return 'HALT'
        target = select_next_target(view.floor, travel, targets)
        if target is None:
            return 'WAIT'
        return self._move_toward(view.floor, target)

    def _vip_floor(self, t, car, view, moving):
        memory = self.memories[car]
        targets = set(memory.car_stops)
        travel = self._travel_direction(car, view)
        if view.floor in targets:
            return self._open(t, car, view, travel, moving)
        if moving and targets_ahead(view.floor, travel, targets):
            next_floor = view.floor + (1 if travel == UP else -1)
            if 1 <= next_floor <= 20:
                return 'CONTINUE'
        if moving:
            return 'HALT'
        target = select_next_target(view.floor, travel, targets)
        if target is None:
            return self._normal_floor(t, car, view, moving)
        return self._move_toward(view.floor, target)

    def _normal_floor(self, t, car, view, moving):
        memory = self.memories[car]
        floor = view.floor
        travel = self._travel_direction(car, view)
        car_stop = floor in memory.car_stops
        here = self._owned_here(car, floor)
        can_pickup = view.load < FULL_KG and not memory.maintenance
        hall_stop = False
        if can_pickup and here:
            if not moving:
                hall_stop = not memory.car_stops
            else:
                onboard_ahead = targets_ahead(floor, travel, memory.car_stops)
                hall_stop = any(call.direction == travel or not onboard_ahead
                                for call in here)
        if car_stop or hall_stop:
            return self._open(t, car, view, travel, moving)
        if moving:
            targets = self._work_targets(car, view)
            if targets_ahead(floor, travel, targets):
                next_floor = floor + (1 if travel == UP else -1)
                if 1 <= next_floor <= 20:
                    return 'CONTINUE'
            return 'HALT'
        if memory.maintenance:
            return 'WAIT'
        if memory.park_target == floor:
            memory.park_target = None
        targets = set(memory.car_stops) if memory.car_stops else self._work_targets(car, view)
        target = select_next_target(floor, travel, targets)
        if target is not None and target != floor:
            return self._move_toward(floor, target)
        if target == floor and floor in memory.car_stops:
            return self._open(t, car, view, travel, False)
        if view.count == 0 and t - memory.idle_since >= PARK_DELAY_SECONDS:
            park = self.traffic.parking_floor(t, car, self._last_views)
            if park != floor and not self.calls:
                memory.park_target = park
                return self._move_toward(floor, park)
        return 'WAIT'

    def at_floor(self, t, car, view):
        self.now = t
        if not 0 <= car < len(self.memories) or view.state != MOVING:
            return 'HALT'
        memory = self.memories[car]
        if memory.maintenance:
            return self._maintenance_floor(t, car, view, True)
        if memory.vip_stops:
            return self._vip_floor(t, car, view, True)
        return self._normal_floor(t, car, view, True)

    def when_idle(self, t, car, view):
        self.now = t
        if not 0 <= car < len(self.memories):
            return 'WAIT'
        memory = self.memories[car]
        if memory.maintenance:
            return self._maintenance_floor(t, car, view, False)
        if memory.vip_stops:
            return self._vip_floor(t, car, view, False)
        return self._normal_floor(t, car, view, False)

    def door_open(self, t, car, view):
        self.now = t
        if 0 <= car < len(self.memories):
            self.memories[car].note_close()
            self.safety.note_close(t, car)
        return 'CLOSE'

    def display(self, t, car, view):
        if not 0 <= car < len(self.memories):
            return ''
        return self.telemetry.format(t, car, view, self.memories[car],
                                     self.calls, self.traffic)

    def _remember_views(self, views):
        self._last_views = views

    @property
    def _last_views(self):
        views = getattr(self, '_views_snapshot', None)
        if views is not None:
            return views
        return tuple(type('ParkingView', (), {
            'floor': memory.last_floor,
            'state': memory.last_state,
        })() for memory in self.memories)

    @_last_views.setter
    def _last_views(self, views):
        self._views_snapshot = views


class Controller(BuildingController):
    """模拟器入口使用的具体控制器。"""

    def on_start(self, views):
        super().on_start(views)
        self._remember_views(views)

    def on_hall_call(self, t, floor, direction, vip, views):
        self._remember_views(views)
        super().on_hall_call(t, floor, direction, vip, views)

    def on_car_call(self, t, car, floor, vip, views):
        self._remember_views(views)
        super().on_car_call(t, car, floor, vip, views)

    def on_maintenance(self, t, car, on, views):
        self._remember_views(views)
        super().on_maintenance(t, car, on, views)

    def on_mode(self, t, mode, views):
        self._remember_views(views)
        super().on_mode(t, mode, views)

    def on_tick(self, t, views):
        self._remember_views(views)
        super().on_tick(t, views)
