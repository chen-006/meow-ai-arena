"""Demand observed at call stations and doorways, in simulator seconds."""

from collections import deque
from dataclasses import dataclass

from .building import LOBBY, PENTHOUSE, UP
from .lobby import LobbyMeter


@dataclass(frozen=True)
class Pulse:
    time: int
    floor: int
    up: bool
    weight: int


class FlowWindow:
    """A pair of floor histograms with exact expiration at the trailing edge."""

    def __init__(self, width):
        self.width = width
        self._events = deque()
        self.up = [0] * (PENTHOUSE + 1)
        self.down = [0] * (PENTHOUSE + 1)
        self.total = 0

    def _apply(self, pulse, delta):
        counts = self.up if pulse.up else self.down
        counts[pulse.floor] += delta
        self.total += delta

    def append(self, pulse):
        self._events.append(pulse)
        self._apply(pulse, pulse.weight)

    def advance(self, now):
        cutoff = now - self.width
        while self._events and self._events[0].time <= cutoff:
            old = self._events.popleft()
            self._apply(old, -old.weight)

    def demand(self, floor):
        return self.up[floor] + self.down[floor]

    def down_share(self):
        return sum(self.down) / max(1, self.total)

    def lobby_share(self):
        return self.up[LOBBY] / max(1, self.total)


@dataclass(frozen=True)
class TrafficState:
    pattern: str
    property_peak: bool

    @property
    def gather(self):
        return self.property_peak or self.pattern == "INBOUND"

    @property
    def disperse(self):
        return not self.property_peak and self.pattern == "OUTBOUND"


class DemandMonitor:
    """The property switch takes effect immediately. The automatic trend
    waits for multiple agreeing samples before changing the service bands.
    """

    def __init__(self):
        self.recent = FlowWindow(48)
        self.baseline = FlowWindow(180)
        self._last_edge = {}
        self._pattern = "BALANCED"
        self._proposal = self._pattern
        self._consecutive = 0
        self._next_review = 0
        self._peak = False
        self.lobby = LobbyMeter()
        self.state = TrafficState(self._pattern, self._peak)

    def set_mode(self, mode):
        self._peak = mode == "UPPEAK"
        self.state = TrafficState(self._pattern, self._peak)

    def _observe(self, now, floor, up, weight):
        pulse = Pulse(now, floor, up, weight)
        self.recent.append(pulse)
        self.baseline.append(pulse)

    def station_edge(self, now, landing):
        # Contact bounce and the repeated impatient press are distinct. A
        # button edge gives less evidence of demand than an actual boarding.
        last = self._last_edge.get(landing)
        if last is None or now - last >= 5:
            self._observe(now, landing.floor, landing.light == UP, 1)
        self._last_edge[landing] = now

    def boarding(self, now, floor, destination):
        self._observe(now, floor, destination > floor, 3)

    def _sample(self):
        if self.recent.total < 10:
            return "BALANCED"
        lobby = self.recent.lobby_share()
        outbound = self.recent.down_share()
        if lobby >= 0.56 and self.baseline.lobby_share() >= 0.40:
            return "INBOUND"
        if outbound >= 0.70 and self.baseline.down_share() >= 0.53:
            return "OUTBOUND"
        return "BALANCED"

    def advance(self, now):
        self.lobby.advance(now)
        self.recent.advance(now)
        self.baseline.advance(now)
        if now < self._next_review:
            return
        self._next_review = now + 12
        sample = self._sample()
        if sample != self._proposal:
            self._proposal = sample
            self._consecutive = 0
        self._consecutive += 1
        if self._consecutive >= 2 and sample != self._pattern:
            self._pattern = sample
            self.state = TrafficState(self._pattern, self._peak)

    def landing_pressure(self, landing):
        counts = self.recent.up if landing.light == UP else self.recent.down
        return min(8, counts[landing.floor] // 3)

    def standby_floor(self, band, preferred):
        """Weighted median with a fixed prior at the design landing."""
        weights = []
        for floor in range(band.low, band.high + 1):
            live = self.recent.demand(floor)
            steady = self.baseline.demand(floor)
            weight = 1 + min(live, 12) + min(steady, 24) // 4
            if floor == preferred:
                weight += 3 * (band.high - band.low + 1)
            weights.append(weight)
        half = (sum(weights) + 1) // 2
        running = 0
        for floor, weight in enumerate(weights, band.low):
            running += weight
            if running >= half:
                return floor
        return preferred
