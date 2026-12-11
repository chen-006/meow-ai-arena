"""Local authority to answer a compatible lamp while passing its floor."""

from collections import deque

from .building import PENTHOUSE, WATCH_WAIT, arrow, direction_between


class RideBudget:
    """Recent extra dwell charged to the passengers already in the car."""

    def __init__(self):
        self._charges = deque()
        self._seconds = 0

    def advance(self, now, occupied):
        if not occupied:
            self._charges.clear()
            self._seconds = 0
            return
        while self._charges and self._charges[0][0] <= now - 50:
            _, cost = self._charges.popleft()
            self._seconds -= cost

    def allows(self, dwell, view, age):
        ceiling = 18 if view.count <= 4 else 12
        if age >= WATCH_WAIT:
            ceiling += 5
        return self._seconds + dwell <= ceiling

    def charge(self, now, dwell):
        self._charges.append((now, dwell))
        self._seconds += dwell


class CorridorService:
    """A primary order survives a short in-path pickup. An order allocated
    to drain the car, or one to collect a cardholder, keeps its own itinerary.
    """

    def __init__(self, desk, board):
        self.desk = desk
        self.board = board

    def passing(self, now, car, view, sweep, order):
        if not view.moving or view.moving != sweep.step or view.floor == PENTHOUSE:
            return None
        if order and (order.priority or (order.single_purpose and not car.solo)):
            return None
        signal = self.desk.at(view.floor, arrow(sweep.step))
        if signal is None or signal.priority:
            return None
        dwell = car.observer.stops.allowance
        if not car.solo and not car.ride_budget.allows(dwell, view, signal.age(now)):
            return None
        if self.board.has_near_pickup(signal, car.index, now + dwell):
            return None
        return signal.landing

    def on_empty_return(self, car, view, order):
        """In single-car service the empty return leg is also a public sweep.
        Admit an actual line on that leg. A card pickup remains uninterrupted.
        """
        if not car.solo or order.priority or view.floor == order.landing.floor:
            return None
        step = direction_between(view.floor, order.landing.floor)
        if view.moving and view.moving != step:
            return None
        signal = self.desk.at(view.floor, arrow(step))
        if signal is None or signal.priority:
            return None
        return signal.landing
