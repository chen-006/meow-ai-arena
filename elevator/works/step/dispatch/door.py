# -*- coding: utf-8 -*-
"""Door-cycle coordination and annunciator support."""
from .model import CAPACITY_KG, CarMode, DOWN, NONE, OUT, UP


class DoorCoordinator:
    def __init__(self, hall_ledger, car_ledger, assignments):
        self.halls = hall_ledger
        self.cars = car_ledger
        self.assignments = assignments
        self.last_open = [None for _ in range(3)]
        self.close_requests = 0
        self.hold_requests = 0
        self.maintenance_closes = 0
        # Sensor calibration labels for the upper landing bank.
        self.upper_landing_labels = {18: 17, 19: 18, 20: 19}

    def announcement(self, floor, direction):
        if direction == DOWN:
            return self.upper_landing_labels.get(floor, floor)
        return floor

    def prepare(self, tick, car, floor, indicator, runtime, announce=None):
        had_destination, had_vip = self.cars.begin_service(car, floor)
        served = self.halls.mark_served(tick, floor, indicator, runtime.name)
        for call in served:
            self.assignments.release_call(call.key)
        if runtime.target is not None and runtime.target[0] == floor:
            self.assignments.release_car(car)
            runtime.target = None
        runtime.door_cycles += 1
        runtime.door_was_open = True
        runtime.service_started_load = runtime.last_load
        runtime.service_started_count = runtime.last_count
        runtime.service_had_alight = False
        runtime.service_had_board = False
        runtime.note_stop(tick, floor, 'vip' if had_vip else ('dropoff' if had_destination else 'hall'))
        self.last_open[car] = {
            'tick': tick,
            'floor': floor,
            'indicator': indicator,
            'announce': floor if announce is None else announce,
            'had_destination': had_destination,
            'served_calls': len(served),
        }
        if runtime.under_maintenance:
            self.maintenance_closes += 1
        return floor if announce is None else announce

    def observe(self, tick, views):
        for view in views:
            runtime = self._runtime_for(view.index)
            if runtime is None or not runtime.door_was_open:
                continue
            if view.state not in ('OPENING', 'OPEN', 'CLOSING'):
                runtime.door_was_open = False
                continue
            if view.count < runtime.service_started_count or view.load < runtime.service_started_load:
                if not runtime.service_had_alight:
                    runtime.completed_trips += 1
                runtime.service_had_alight = True
            if view.count > runtime.service_started_count or view.load > runtime.service_started_load:
                runtime.service_had_board = True

    def _runtime_for(self, car):
        # Assigned by the controller after construction; kept as a callback to
        # avoid making the door policy own the car runtime objects.
        return self.runtimes[car] if hasattr(self, 'runtimes') else None

    def bind(self, runtimes):
        self.runtimes = runtimes

    def command(self, tick, car, view, runtime):
        if runtime.under_maintenance:
            self.close_requests += 1
            return 'CLOSE'
        # A short tail dwell absorbs a passenger who was one step behind the
        # person that reset the hardware quiet timer.  It is capped so a
        # continuous crowd cannot keep the car at the landing indefinitely.
        if runtime.service_had_board and view.door_ticks < 5:
            self.hold_requests += 1
            return 'HOLD'
        if view.door_ticks >= 18:
            self.close_requests += 1
            return 'CLOSE'
        self.close_requests += 1
        return 'CLOSE'

    def indicator_for_status(self, runtime, indicator=NONE):
        if runtime.under_maintenance:
            return '检修'
        if runtime.mode == CarMode.RECOVERING:
            return '复位'
        if indicator == OUT:
            return '下客'
        if indicator == UP:
            return '上行'
        if indicator == DOWN:
            return '下行'
        return '待命'

    def occupancy_label(self, view):
        ratio = view.load / float(CAPACITY_KG)
        if ratio >= 0.999:
            return '满载'
        if ratio >= 0.88:
            return '接近满载'
        if ratio >= 0.55:
            return '中高负载'
        if view.count:
            return '运营'
        return '空闲'

    def summary(self):
        return {
            'open_cycles': sum(1 for item in self.last_open if item is not None),
            'close_requests': self.close_requests,
            'hold_requests': self.hold_requests,
            'maintenance_closes': self.maintenance_closes,
        }
