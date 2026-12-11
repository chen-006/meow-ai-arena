"""Physical and operating parameters shared by the group and car controllers."""

from dataclasses import dataclass


LOBBY = 1
OFFICE_TOP = 19
PENTHOUSE = 20
UP = "UP"
DOWN = "DOWN"
OUT = "OUT"
LANDING_LIGHTS = (UP, DOWN)
FLOOR_TIME = 2
HEAVY_LOAD = 800
CAPACITY = 1000
MAX_RIDER = 120
STANDARD_RIDER = 75
WATCH_WAIT = 65
RESERVE_WAIT = 105


def direction_between(origin, target):
    return (target > origin) - (target < origin)


def arrow(step):
    return UP if step > 0 else DOWN


def polarity(light):
    if light == UP:
        return 1
    if light == DOWN:
        return -1
    return 0


@dataclass(frozen=True, order=True)
class Landing:
    floor: int
    light: str

    @property
    def step(self):
        return polarity(self.light)

    @property
    def lobby_departure(self):
        return self.floor == LOBBY and self.light == UP


@dataclass(frozen=True)
class Band:
    """Inclusive group of public floors used for standby coverage."""

    low: int
    high: int

    def clip(self, floor):
        return min(self.high, max(self.low, floor))

    def distance(self, floor):
        return abs(self.clip(floor) - floor)

    @property
    def middle(self):
        return (self.low + self.high) // 2
