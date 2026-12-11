"""Estimate group size at the entrance from completed departures.

The hall signal represents an entire queue. A single small party leaves
little evidence. Repeated near-capacity departures warrant allowing a second
car to position behind the one collecting the next party.
"""

from collections import deque
from dataclasses import dataclass

from .building import HEAVY_LOAD, LOBBY, UP, Landing


ENTRANCE = Landing(LOBBY, UP)
STAGE = "STAGE"


@dataclass(frozen=True)
class Departure:
    time: int
    riders: int
    heavy: bool


class LobbyMeter:
    def __init__(self):
        self._loads = deque()
        self._total = 0
        self._large = 0
        self._last_large = None

    def door_completed(self, now, cycle, view):
        if cycle.floor != LOBBY or cycle.light != UP or not cycle.entering:
            return
        heavy = view.load >= HEAVY_LOAD and cycle.entering >= 5
        record = Departure(now, cycle.entering, heavy)
        self._loads.append(record)
        self._total += record.riders
        self._large += int(heavy)
        if heavy:
            self._last_large = now

    def advance(self, now):
        while self._loads and now - self._loads[0].time >= 210:
            record = self._loads.popleft()
            self._total -= record.riders
            self._large -= int(record.heavy)

    def party(self, now, age, traffic):
        if not self._loads:
            return 1 + min(6, age // 10) if traffic.property_peak else 1
        span = max(48, min(210, now - self._loads[0].time + 24))
        rate = self._total / span
        if traffic.property_peak:
            rate = max(rate, 0.10)
        estimate = 1 + int(rate * min(100, age))
        if self._last_large is not None and now - self._last_large < 60:
            estimate += 2
        return min(12, estimate)

    def needs_second(self, now, traffic):
        if self._last_large is None or now - self._last_large > 100:
            return False
        return self._large >= 2 or (traffic.property_peak and self._large >= 1)

    def staging_offers(self, now, forecasts, coverage, traffic):
        if not self.needs_second(now, traffic):
            return ()
        if len(coverage.members) < 2:
            return ()
        offers = []
        for car in coverage.members:
            forecast = forecasts[car]
            cost = forecast.standby_eta(LOBBY)
            if cost is None:
                continue
            if cost <= 100:
                offers.append((car, cost))
        return offers
