"""Choose the direction lantern before issuing the door command.

The hardware latches the lantern throughout opening, transfer and closing.
Only a new door cycle can admit traffic in a different direction.
"""

from .building import DOWN, HEAVY_LOAD, LOBBY, OUT, PENTHOUSE, UP, arrow
from .itinerary import INLINE, Sweep


class DoorPolicy:
    def __init__(self, desk):
        self.desk = desk

    def _waiting_light(self, floor):
        signals = [self.desk.at(floor, light) for light in (UP, DOWN)]
        pending = [s for s in signals if s]
        if not pending:
            return None
        first = min(pending, key=lambda s: (not s.priority, s.since, s.edition))
        return first.landing.light

    def _at_cabin_stop(self, car, view, route, order):
        floor = view.floor
        if car.withdrawn:
            return OUT
        continuing = tuple(f for f in route.certain if f != floor)
        if route.express and any(f != floor for f in route.express):
            return OUT
        after_unloading = view.load - car.panel.release_load(floor)
        if car.heavy and continuing and after_unloading >= HEAVY_LOAD:
            return OUT
        if floor == PENTHOUSE:
            return DOWN if self.desk.at(floor, DOWN) else OUT
        if order and (order.priority or order.staging or (order.protected and not car.solo)):
            if order.landing.floor != floor or (continuing and order.approach != INLINE):
                return OUT
        if continuing:
            onward = Sweep.build(floor, car.heading, continuing)
            return arrow(onward.step)
        if order and order.landing.floor == floor:
            return order.landing.light
        waiting = self._waiting_light(floor)
        if waiting:
            return waiting
        if floor == LOBBY:
            return UP
        if car.heading:
            return arrow(car.heading)
        return OUT

    def at_cabin_stop(self, car, view, route, order):
        light = self._at_cabin_stop(car, view, route, order)
        if light != OUT and self.desk.covered(view.floor, light):
            return OUT
        return light

    def closing(self, now, car, view, traffic, order):
        cycle = car.observer.cycle
        if not cycle or car.withdrawn or car.heavy or car.panel.route().express:
            return "CLOSE"
        if order and order.single_purpose:
            return "CLOSE"
        if not traffic.state.gather or cycle.floor != LOBBY or cycle.light != UP:
            return "CLOSE"
        # Allow one short gap in a stream of arriving lobby passengers. Bound
        # the extension from both the last transfer and the initial opening.
        if cycle.entering >= 2 and cycle.quiet(now) < 4 and now - cycle.start < 14:
            return "HOLD"
        return "CLOSE"
