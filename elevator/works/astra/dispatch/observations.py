"""Per-car observations. Measurements use the clock of the callback."""

from collections import deque
from dataclasses import dataclass

from .building import FLOOR_TIME


@dataclass
class DoorCycle:
    floor: int
    start: int
    light: str
    entering: int = 0
    leaving: int = 0
    last_exchange: int = -1

    def changed(self, now, delta):
        if delta > 0:
            self.entering += delta
        elif delta < 0:
            self.leaving -= delta
        if delta:
            self.last_exchange = now

    def quiet(self, now):
        if self.last_exchange < 0:
            return now - self.start
        return now - self.last_exchange


class StopTimes:
    """Track recent elapsed stop times from command to start of closing.

    Trim large boarding parties when estimating ordinary en-route stops.
    The final closing movement and the next start take three more ticks.
    """

    def __init__(self):
        self._recent = deque(maxlen=12)
        self.allowance = 8

    def record(self, elapsed):
        self._recent.append(min(18, max(4, elapsed)) + 3)
        sample = sorted(self._recent)
        middle = len(sample) // 2
        if len(sample) % 2:
            self.allowance = sample[middle]
        else:
            self.allowance = (sample[middle - 1] + sample[middle]) // 2


class CarObserver:
    """The pre-step count separates a boarding button from a wall-panel
    repeat. A later event in the same callback phase can use the same sample.
    """

    def __init__(self):
        self.tick = -1
        self.count = 0
        self.load = 0
        self.last_floor = None
        self.floor_since = 0
        self.state = None
        self.state_since = 0
        self.cycle = None
        self.stops = StopTimes()

    def begin_cycle(self, now, floor, light):
        self.cycle = DoorCycle(floor, now, light)

    def sample(self, now, view):
        """Return the completed door cycle once, at the closing edge."""
        cycle = self.cycle
        if cycle:
            cycle.changed(max(0, now - 1), view.count - self.count)
        if view.floor != self.last_floor:
            self.last_floor = view.floor
            self.floor_since = now
        if view.state != self.state:
            self.state = view.state
            self.state_since = now
        self.tick = now
        self.count = view.count
        self.load = view.load
        if cycle and view.state in ("CLOSING", "IDLE"):
            self.stops.record(now - 1 - cycle.start)
            self.cycle = None
            return cycle
        return None

    def is_boarding(self, now, view):
        return self.tick == now and view.state == "OPEN" and view.count > self.count

    def remaining_door_time(self, now, view):
        age = max(0, now - self.state_since)
        if view.state == "CLOSING":
            return max(1, 2 - age)
        if view.state == "OPENING":
            return max(1, 2 - age) + 5
        if view.state == "OPEN":
            return 3 if self.cycle and self.cycle.quiet(now) >= 2 else 5
        return 0

    def motion_credit(self, now, view):
        if view.state != "MOVING":
            return 0
        # A floor sensor only changes after crossing a sill. Credit at most
        # the unfinished part of the next floor movement.
        return min(FLOOR_TIME - 1, now - max(self.state_since, self.floor_since))
