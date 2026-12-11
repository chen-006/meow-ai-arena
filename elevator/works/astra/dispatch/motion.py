"""Translate a live service order into decisions at the next level sensor."""

from dataclasses import dataclass

from .building import LANDING_LIGHTS, OUT, Landing, arrow, direction_between, polarity
from .corridor import CorridorService
from .itinerary import DRAIN


@dataclass(frozen=True)
class Waypoint:
    floor: int
    purpose: str
    light: str = OUT

    @property
    def parking(self):
        return self.purpose == "STANDBY"


class MotionDesk:
    def __init__(self, desk, board, doors, coverage, traffic):
        self.desk = desk
        self.board = board
        self.doors = doors
        self.coverage = coverage
        self.traffic = traffic
        self.corridor = CorridorService(desk, board)

    def _cabin_work(self, now, car, view, order):
        route = car.panel.route()
        card_stop = route.next_card_stop(view.floor)
        if card_stop is not None:
            return Waypoint(card_stop, "DIRECT")
        sweep = car.sweep(view, route, discharge=bool(order and order.single_purpose))
        next_floor = sweep.next_floor()
        if next_floor is None:
            return None
        if next_floor == view.floor or car.heavy or car.withdrawn:
            return Waypoint(next_floor, "CABIN")
        passing = self.corridor.passing(now, car, view, sweep, order)
        if passing:
            return Waypoint(passing.floor, "PASSING", passing.light)
        if order and not order.staging and order.approach != DRAIN and not order.priority:
            landing = order.landing
            if sweep.accepts(landing):
                cabin_distance = abs(next_floor - view.floor)
                if abs(landing.floor - view.floor) < cabin_distance:
                    return Waypoint(landing.floor, "LANDING", landing.light)
        return Waypoint(next_floor, "CABIN")

    def _next(self, now, car, view, order):
        if view.count:
            return self._cabin_work(now, car, view, order)
        if car.withdrawn:
            return None
        if order:
            car.parking.release(now)
            if order.staging:
                return Waypoint(order.landing.floor, "STANDBY")
            intercept = self.corridor.on_empty_return(car, view, order)
            if intercept:
                return Waypoint(view.floor, "LANDING", intercept.light)
            return Waypoint(order.landing.floor, "LANDING", order.landing.light)
        station = self.coverage.plan.station(car.index)
        floor = car.parking.destination(now, view, station, self.traffic)
        return Waypoint(floor, "STANDBY") if floor is not None else None

    def _open(self, now, car, view, point, order):
        if point.purpose in ("LANDING", "PASSING"):
            light = point.light
            if point.purpose == "PASSING":
                car.ride_budget.charge(now, car.observer.stops.allowance)
        else:
            light = self.doors.at_cabin_stop(car, view, car.panel.route(), order)
        if light in LANDING_LIGHTS:
            self.desk.begin_visit(car.index, Landing(view.floor, light))
            car.heading = polarity(light)
        car.panel.acknowledge(view.floor)
        car.observer.begin_cycle(now, view.floor, light)
        car.parking.release(now)
        self.board.wake()
        operation = "STOP" if view.moving else "OPEN"
        return operation, view.floor, light

    def command(self, now, car, view):
        order = self.board.order_for(car.index, self.desk)
        point = self._next(now, car, view, order)
        resting = "HALT" if view.moving else "WAIT"
        if point is None:
            return resting
        step = direction_between(view.floor, point.floor)
        if not step:
            if point.parking:
                return resting
            return self._open(now, car, view, point, order)
        if view.moving:
            return "CONTINUE" if step == view.moving else "HALT"
        if not point.parking:
            car.heading = step
        return arrow(step)
