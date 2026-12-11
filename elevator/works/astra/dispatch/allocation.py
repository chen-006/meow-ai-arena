"""Group assignment. Each car receives one hall order in addition to its
own cabin route. Incidental door service can settle a different car's order.
"""

from dataclasses import dataclass

from .building import CAPACITY, RESERVE_WAIT, STANDARD_RIDER, WATCH_WAIT
from .itinerary import DRAIN, INLINE, ServiceForecast
from .lobby import ENTRANCE, STAGE
from .matching import GroupMatch, Offer
from .relief import ReliefDuty


@dataclass(frozen=True)
class Order:
    car: int
    signal: object
    approach: str
    since: int
    expected_at: int
    protected: bool

    @property
    def landing(self):
        return ENTRANCE if self.staging else self.signal.landing

    @property
    def staging(self):
        return self.approach == STAGE

    @property
    def priority(self):
        return self.signal is not None and self.signal.priority

    @property
    def single_purpose(self):
        return self.protected or self.priority or self.staging or self.approach == DRAIN

    def continues(self, car, signal):
        return self.car == car and self.signal is signal


def service_tier(signal, age, traffic):
    if age >= 2 * RESERVE_WAIT:
        return 0
    if signal.priority:
        return 1
    if age >= RESERVE_WAIT:
        return 2
    if age >= WATCH_WAIT:
        return 3
    if traffic.state.property_peak and signal.landing.lobby_departure:
        return 4
    return 5


class PriceSheet:
    """All additions are in equivalent seconds of pickup delay."""

    def __init__(self, now, signal, traffic):
        self.now = now
        self.signal = signal
        self.age = signal.age(now)
        self.tier = service_tier(signal, self.age, traffic)
        self.pressure = traffic.landing_pressure(signal.landing)
        self.reserve = signal.priority or self.age >= RESERVE_WAIT
        if signal.carried:
            self.reserve = True
            repeated_spill = signal.line != signal.edition
            self.tier = min(self.tier, 2 if repeated_spill else 3)
        self.party = 1
        if signal.landing.lobby_departure:
            self.party = traffic.lobby.party(now, self.age, traffic.state)
            if self.party >= 4:
                self.reserve = True
                self.tier = min(3, self.tier)
            if self.party >= 8:
                self.tier = min(2, self.tier)

    def quote(self, forecast, estimate, band_rank, standing):
        view = forecast.view
        cost = estimate.eta + min(4, band_rank * 2)
        if estimate.approach == INLINE:
            spare_places = (CAPACITY - view.load) // STANDARD_RIDER
            cost += max(0, 5 - spare_places) * 2
            cost += min(5, view.count) + estimate.stops_before
        if estimate.approach == DRAIN:
            cost += 5
        if standing and standing.continues(view.index, self.signal):
            distance = abs(self.signal.landing.floor - view.floor)
            cost -= 7 + min(7, self.now - standing.since)
            if distance <= 2:
                cost -= 8
        cost -= self.age * (0.75 if self.reserve else 0.4)
        cost += 0.45 * (self.party - 1) * (estimate.eta - self.age)
        cost -= min(5, self.signal.presses - 1) + self.pressure
        return Offer(view.index, self.signal, estimate.approach,
                     self.tier, cost, estimate.eta)


class AssignmentBoard:
    def __init__(self, size):
        self._orders = {}
        self._match = GroupMatch(size)
        self._relief = ReliefDuty()
        self._dirty = True
        self._review_at = 0

    def wake(self):
        self._dirty = True

    def order_for(self, car, desk):
        order = self._orders.get(car)
        if order is not None and (order.staging or desk.available(order.signal)):
            return order
        return None

    def has_near_pickup(self, signal, except_car, cutoff):
        for car, order in self._orders.items():
            if car != except_car and order.signal is signal and order.expected_at <= cutoff:
                return True
        return False

    def _bids(self, now, signals, forecasts, coverage, traffic):
        for signal in signals:
            bids = []
            sheet = PriceSheet(now, signal, traffic)
            cars = coverage.candidates(signal.landing.floor)
            for rank, car in enumerate(cars):
                forecast = forecasts[car]
                estimate = forecast.offer(signal, sheet.reserve)
                if estimate is None:
                    continue
                standing = self._orders.get(car)
                bid = sheet.quote(forecast, estimate, rank, standing)
                bids.append(bid)
            yield bids
        stages = traffic.lobby.staging_offers(now, forecasts, coverage, traffic.state)
        if stages:
            yield [Offer(car, None, STAGE, 4, eta, eta) for car, eta in stages]

    def review(self, now, cars, views, desk, coverage, traffic):
        if not self._dirty and now < self._review_at:
            return
        self._review_at = now + 3
        self._dirty = False
        pending = desk.pending()
        if not pending and not traffic.lobby.needs_second(now, traffic.state):
            self._orders.clear()
            return
        forecasts = [ServiceForecast(now, car, view) for car, view in zip(cars, views)]
        assigned = {}
        fixed = self._relief.choose(now, pending, forecasts, coverage)
        if fixed:
            pending = [s for s in pending if s is not fixed.signal]
        bids = self._bids(now, pending, forecasts, coverage, traffic)
        for bid in self._match.settle(bids, fixed):
            since = now
            previous = self._orders.get(bid.car)
            if previous and previous.continues(bid.car, bid.signal):
                since = previous.since
            assigned[bid.car] = Order(bid.car, bid.signal, bid.approach,
                                      since, now + bid.eta, bid is fixed)
        self._orders = assigned
