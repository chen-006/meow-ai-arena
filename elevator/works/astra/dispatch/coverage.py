"""Service bands, fallback order and low-priority positioning."""

from dataclasses import dataclass

from .building import Band, LOBBY, OFFICE_TOP, PENTHOUSE


@dataclass(frozen=True)
class BandTemplate:
    width: int
    inbound: bool
    outbound: bool

    def split(self):
        if self.width == 0:
            return ()
        if self.width == 1:
            return (Band(LOBBY, OFFICE_TOP),)
        if self.width == 2:
            cut = 6 if self.inbound else 9
            return (Band(LOBBY, cut), Band(cut + 1, OFFICE_TOP))
        if self.inbound:
            cuts = (1, 8)
        elif self.outbound:
            cuts = (5, 12)
        else:
            cuts = (6, 13)
        return (Band(1, cuts[0]), Band(cuts[0] + 1, cuts[1]),
                Band(cuts[1] + 1, OFFICE_TOP))


@dataclass(frozen=True)
class Station:
    car: int
    band: Band
    anchor: int
    lobby_cover: bool


class FloorPreferences:
    """Compile floor-by-floor fallback rows independently of standby moves.

    A change in the estimated centre of demand should move the standby car
    without disturbing the order in which other cars are called upon.
    """

    def __init__(self):
        self._columns = None
        self._rows = ()

    def rows(self, stations):
        columns = tuple(station.band for station in stations)
        if columns != self._columns:
            rows = []
            for floor in range(LOBBY, PENTHOUSE + 1):
                order = sorted(stations, key=lambda s: (s.band.distance(floor), s.car))
                rows.append(tuple(station.car for station in order))
            self._rows = tuple(rows)
            self._columns = columns
        return self._rows


class CoverageMap:
    """The first car for a floor is its local cover. All the others are
    alternatives, in order of their distance from the floor's band.
    """

    def __init__(self, stations, preferences):
        self.stations = stations
        self.members = tuple(s.car for s in stations)
        self._by_car = {s.car: s for s in stations}
        self._by_floor = preferences.rows(stations)

    def candidates(self, floor):
        return self._by_floor[floor - LOBBY]

    def station(self, car):
        return self._by_car.get(car)


class CoverageDirector:
    """Publish a common map to dispatch and parking at a review boundary.

    Car withdrawal itself is enforced locally without waiting for a review.
    Mode changes bring the next review forward.
    """

    def __init__(self):
        self._review_at = 0
        self._preferences = FloorPreferences()
        self.plan = None

    def wake(self):
        self._review_at = 0

    def review(self, now, members, traffic):
        if now < self._review_at:
            return
        self._review_at = now + 10
        state = traffic.state
        template = BandTemplate(len(members), state.gather, state.disperse)
        stations = []
        for rank, (car, band) in enumerate(zip(members, template.split())):
            lobby = rank == 0 or (template.inbound and rank == 1)
            preferred = band.high - 1 if template.outbound else band.middle
            anchor = LOBBY if lobby else traffic.standby_floor(band, preferred)
            stations.append(Station(car, band, anchor, lobby))
        roster = tuple(stations)
        if self.plan is None or self.plan.stations != roster:
            self.plan = CoverageMap(roster, self._preferences)


class ParkingOrder:
    """Holds a standby move through small shifts of the demand median."""

    def __init__(self):
        self.target = None
        self.quiet_since = 0
        self.next_survey = 0
        self._band = None

    def release(self, now):
        self.target = None
        self.quiet_since = now
        self.next_survey = now

    def destination(self, now, view, station, traffic):
        if station is None:
            return None
        assignment = station.band, station.lobby_cover
        if self._band != assignment:
            self.target = None
            self._band = assignment
            self.next_survey = now
        if self.target == view.floor:
            self.target = None
            self.next_survey = now + 25
        if self.target is not None:
            return self.target
        delay = 4 if traffic.state.gather and station.lobby_cover else 10
        if now - self.quiet_since < delay or now < self.next_survey:
            return None
        preferred = station.anchor
        self.next_survey = now + 20
        if preferred == view.floor:
            return None
        if not station.lobby_cover and abs(preferred - view.floor) <= 1:
            return None
        self.target = preferred
        return preferred
