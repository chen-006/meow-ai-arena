"""LOOK sweep and pickup-time estimates used by cars and group dispatch."""

from dataclasses import dataclass

from .building import FLOOR_TIME, HEAVY_LOAD, direction_between


@dataclass(frozen=True)
class Sweep:
    origin: int
    step: int
    ordered: tuple

    @classmethod
    def build(cls, floor, preferred, destinations):
        floors = sorted(destinations)
        if not floors:
            return cls(floor, preferred, ())
        above = [f for f in floors if f > floor]
        below = [f for f in reversed(floors) if f < floor]
        here = [floor] if floor in floors else []
        step = preferred
        if not above:
            step = -1 if below else preferred
        elif not below:
            step = 1
        elif not step:
            step = 1 if above[0] - floor <= floor - below[0] else -1
        ordered = above + below if step > 0 else below + above
        return cls(floor, step, tuple(here + ordered))

    def accepts(self, landing):
        if landing.step != self.step or not self.ordered:
            return False
        distance = (landing.floor - self.origin) * self.step
        limit = max((f - self.origin) * self.step for f in self.ordered)
        return 0 <= distance <= limit

    def calls_before(self, landing):
        distance = (landing.floor - self.origin) * self.step
        return sum(1 for floor in self.ordered
                   if 0 <= (floor - self.origin) * self.step < distance)

    def after_drain(self, destination, service_time):
        distance = 0
        previous = self.origin
        for floor in self.ordered:
            distance += abs(floor - previous)
            previous = floor
        distance += abs(destination - previous)
        prior_stops = len(self.ordered) - int(bool(self.ordered) and previous == destination)
        return distance * FLOOR_TIME + prior_stops * service_time

    def next_floor(self):
        return self.ordered[0] if self.ordered else None


INLINE = "INLINE"
COLLECT = "COLLECT"
DRAIN = "DRAIN"


@dataclass(frozen=True)
class Estimate:
    eta: int
    approach: str
    stops_before: int


def empty_eta(car, view, floor, now):
    direction = direction_between(view.floor, floor)
    delay = car.observer.remaining_door_time(now, view)
    travel = abs(floor - view.floor) * FLOOR_TIME
    if view.moving:
        if direction == view.moving:
            travel = max(0, travel - car.observer.motion_credit(now, view))
        else:
            # Brake at the next sill, reverse, and retrace that floor.
            travel += 2 * FLOOR_TIME + 1
    return Estimate(delay + travel, COLLECT, 0)


class ServiceForecast:
    """One snapshot per car per dispatch pass. Costing a second hall call
    uses the same cabin sweep and door allowance as the first.
    """

    def __init__(self, now, car, view):
        self.now = now
        self.car = car
        self.view = view
        self.route = car.panel.route()
        self.sweep = car.sweep(view, self.route)
        self.discharge = car.sweep(view, self.route, discharge=True)
        self.stop_time = car.observer.stops.allowance
        self.door_time = car.observer.remaining_door_time(now, view)

    def offer(self, signal, reserve):
        if self.car.withdrawn:
            return None
        if self.view.count == 0:
            return empty_eta(self.car, self.view, signal.landing.floor, self.now)
        if self.route.express:
            return None
        if signal.priority:
            return self._relief(signal) if reserve else None
        floor = signal.landing.floor
        if self.discharge.ordered and self.discharge.ordered[-1] == floor:
            terminal = self._relief(signal)
            return Estimate(terminal.eta, INLINE, max(0, terminal.stops_before - 1))
        if self.sweep.accepts(signal.landing) and self._room_on_arrival(floor):
            return self._along_route(signal)
        if reserve:
            return self._relief(signal)
        return None

    def _room_on_arrival(self, floor):
        if not self.car.heavy:
            return True
        load = self.view.load
        distance = (floor - self.view.floor) * self.sweep.step
        for stop in self.sweep.ordered:
            ahead = (stop - self.view.floor) * self.sweep.step
            if 0 <= ahead <= distance:
                load -= self.car.panel.release_load(stop)
        return load <= HEAVY_LOAD - 40

    def standby_eta(self, floor):
        if self.car.withdrawn or self.route.express:
            return None
        if not self.view.count:
            return empty_eta(self.car, self.view, floor, self.now).eta
        if not self.discharge.ordered:
            return None
        return self.door_time + self.discharge.after_drain(floor, self.stop_time)

    def _relief(self, signal):
        if not self.discharge.ordered:
            return None
        cost = self.discharge.after_drain(signal.landing.floor, self.stop_time)
        return Estimate(self.door_time + cost, DRAIN, len(self.discharge.ordered))

    def _along_route(self, signal):
        stops = self.sweep.calls_before(signal.landing)
        floor = signal.landing.floor
        travel = abs(floor - self.view.floor) * FLOOR_TIME
        if self.sweep.step == self.view.moving:
            travel = max(0, travel - self.car.observer.motion_credit(self.now, self.view))
        if self.view.state in ("OPENING", "OPEN", "CLOSING") and self.view.floor == floor:
            # A ticket still outstanding behind a door gets another cycle.
            travel += 2
        return Estimate(self.door_time + travel + stops * self.stop_time, INLINE, stops)
