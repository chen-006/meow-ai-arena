# -*- coding: utf-8 -*-
"""Public simulator interface and subsystem orchestration."""
from .door import DoorCoordinator
from .ledger import AssignmentBook, CarCallLedger, HallLedger
from .model import (
    CAPACITY_KG,
    MAX_PASSENGER_KG,
    NORMAL,
    UP,
    CarMode,
    CarRuntime,
)
from .policy import PickupPolicy
from .router import Router
from .telemetry import Telemetry
from .zones import StandbyPlanner, ZoneBalancer


class Controller:
    def __init__(self):
        self.halls = HallLedger()
        self.car_calls = CarCallLedger(3)
        self.assignments = AssignmentBook(3)
        self.policy = PickupPolicy(CAPACITY_KG, MAX_PASSENGER_KG)
        self.standby = StandbyPlanner()
        self.demand = Telemetry(3)
        self.doors = DoorCoordinator(self.halls, self.car_calls, self.assignments)
        self.router = Router(
            self.halls,
            self.car_calls,
            self.assignments,
            self.policy,
            self.standby,
            self.demand.demand,
            self.doors,
        )
        self.runtimes = [
            CarRuntime(index=0, name='A'),
            CarRuntime(index=1, name='B'),
            CarRuntime(index=2, name='C'),
        ]
        self.router.bind(self.runtimes)
        self.doors.bind(self.runtimes)
        self.mode = NORMAL
        self.tick = 0
        self.last_report = None
        self.zone_balancer = ZoneBalancer(180)
        self.event_counts = {
            'hall': 0,
            'car': 0,
            'maintenance': 0,
            'mode': 0,
        }
        self._post_repair_grace = 75

    def on_start(self, views):
        self.tick = 0
        self.demand.observe(0, views)
        self.router.synchronise(0, views)
        self.last_report = self.demand.report(0, self.mode, self.halls, self.runtimes, self.assignments)

    def on_hall_call(self, t, floor, direction, vip, views):
        self.tick = t
        self.event_counts['hall'] += 1
        call = self.halls.note(t, floor, direction, vip)
        if call is not None:
            self.demand.note_hall(t, floor, direction, vip)

    def on_car_call(self, t, car, floor, vip, views):
        self.tick = t
        self.event_counts['car'] += 1
        view = views[car]
        # A button for the landing at which the doors are already open is a
        # duplicate/no-op.  Latching it would create an endless second cycle.
        if floor == view.floor and view.state in ('OPENING', 'OPEN', 'CLOSING'):
            return
        if self.car_calls.note(t, car, floor, vip):
            runtime = self.runtimes[car]
            runtime.destinations = self.car_calls.destinations(car)
            runtime.vip_destinations = self.car_calls.vip_destinations(car)
            runtime.note_destination(t, floor, vip)
            self.demand.note_car(t, car, floor, vip)

    def on_maintenance(self, t, car, on, views):
        self.tick = t
        self.event_counts['maintenance'] += 1
        runtime = self.runtimes[car]
        if on:
            runtime.mode = CarMode.MAINTENANCE
            runtime.maintenance_since = t
            runtime.available_at = t
            runtime.target = None
            self.assignments.release_car(car)
        else:
            other_maintenance = sum(
                1 for item in self.runtimes if item.index != car and item.under_maintenance
            )
            # Stagger the first car back into service while the bank is degraded.
            if other_maintenance >= 1:
                delay = self._post_repair_grace
            else:
                delay = 0
            runtime.maintenance_since = None
            runtime.available_at = t + delay
            runtime.mode = CarMode.RECOVERING if delay else CarMode.AVAILABLE
        self.demand.note_maintenance(t, car, on)

    def on_mode(self, t, mode, views):
        self.tick = t
        self.event_counts['mode'] += 1
        self.mode = mode if mode in ('NORMAL', 'UPPEAK') else NORMAL
        self.policy.set_mode(self.mode)
        self.standby.set_mode(t, self.mode)
        self.demand.note_mode(t, self.mode)

    def on_tick(self, t, views):
        self.tick = t
        self.demand.observe(t, views)
        self.doors.observe(t, views)
        self.router.synchronise(t, views)
        pending_by_zone = {}
        for call in self.halls:
            zone = self._zone_code(call.floor)
            pending_by_zone[zone] = pending_by_zone.get(zone, 0) + 1
        self.zone_balancer.add(t, pending_by_zone)
        self.router.dispatch_idle(t, views)
        self.last_report = self.demand.report(t, self.mode, self.halls, self.runtimes, self.assignments)

    def at_floor(self, t, car, view):
        self.tick = t
        return self.router.at_floor(t, car, view)

    def when_idle(self, t, car, view):
        self.tick = t
        return self.router.when_idle(t, car, view)

    def door_open(self, t, car, view):
        self.tick = t
        return self.doors.command(t, car, view, self.runtimes[car])

    def display(self, t, car, view):
        runtime = self.runtimes[car]
        arrow = {UP: '▲'}.get(runtime.direction, '')
        if runtime.direction == 'DOWN':
            arrow = '▼'
        status = self.doors.indicator_for_status(runtime, view.indicator)
        occupancy = self.doors.occupancy_label(view)
        if runtime.under_maintenance:
            return '%s %02d 检修 本梯停止载客' % (view.name, view.floor)
        if runtime.mode == CarMode.RECOVERING:
            return '%s %02d 复位 %ds' % (view.name, view.floor, max(0, runtime.available_at - t))
        if runtime.has_vip:
            return '%s%s%02d 贵宾优先 %s' % (view.name, arrow, view.floor, occupancy)
        return '%s%s%02d %s %s' % (view.name, arrow, view.floor, status, occupancy)

    def _zone_code(self, floor):
        if floor <= 3:
            return 'L'
        if floor <= 8:
            return 'A'
        if floor <= 14:
            return 'B'
        if floor <= 19:
            return 'C'
        return 'X'

    def diagnostics(self):
        return {
            'tick': self.tick,
            'mode': self.mode,
            'events': dict(self.event_counts),
            'halls': self.halls.summary(),
            'hall_details': [call.as_dict() for call in self.halls.oldest(12)],
            'car_calls': self.car_calls.summary(),
            'assignments': self.assignments.summary(),
            'policy': self.policy.summary(),
            'standby': self.standby.summary(),
            'standby_recommendations': [
                self.router.recommended_standby(self.tick, runtime.index, runtime, self.mode)
                for runtime in self.runtimes
            ],
            'zone_deficit': self.zone_balancer.deficit(),
            'zone_break_suggested': self.zone_balancer.suggest_break_zone(),
            'traffic': self.demand.window.summary(self.tick),
            'floor_rates': self.demand.window.floor_rates(self.tick),
            'demand': self.demand.demand.summary(self.tick),
            'observer': self.demand.observer.summary(),
            'car_utilisation': [
                round(self.demand.observer.utilisation(car, self.demand.observer.previous[car]), 3)
                for car in range(3)
            ],
            'doors': self.doors.summary(),
            'router': self.router.summary(),
            'report': self.last_report.as_dict() if self.last_report is not None else None,
        }
