"""The cabin register and its immutable, ordered route projection."""

from dataclasses import dataclass

from .building import PENTHOUSE


@dataclass
class StopEntry:
    floor: int
    first: int
    confirmed: bool = False
    card_time: int = -1
    registered_load: int = 0

    def record(self, now, weight, card):
        self.registered_load += weight
        if (weight or card) and not self.confirmed:
            self.confirmed = True
            self.first = now
        if card and self.card_time < 0:
            self.card_time = now

    def schedule_key(self):
        return self.confirmed, self.first


@dataclass(frozen=True)
class CabinRoute:
    floors: tuple
    certain: tuple
    express: tuple

    def next_card_stop(self, floor):
        if not self.express:
            return None
        oldest = self.express[0]
        if oldest >= floor:
            return min(f for f in self.express if floor <= f <= oldest)
        return max(f for f in self.express if oldest <= f <= floor)

    def destinations(self, passenger_only):
        return self.certain if passenger_only else self.floors


class CabinRegister:
    """Cabin-only buttons share lamps with genuine boarding registrations.

    Keep a separate confirmation bit so high-load and withdrawal routes can
    use the list of observed boarding destinations. Card events carry their
    own confirmation even on a later repeat.
    """

    def __init__(self):
        self._entries = {}
        self._route = None

    def touch(self, now, floor, weight, card):
        if floor == PENTHOUSE and not card:
            return
        item = self._entries.get(floor)
        if item is None:
            item = StopEntry(floor, now)
            self._entries[floor] = item
            self._route = None
        signature = item.schedule_key()
        item.record(now, weight, card)
        if signature != item.schedule_key():
            self._route = None

    def route(self):
        if self._route is None:
            entries = sorted(self._entries.values(), key=lambda item: item.floor)
            cards = sorted(
                (item.card_time, item.first, item.floor)
                for item in entries if item.card_time >= 0
            )
            self._route = CabinRoute(
                floors=tuple(item.floor for item in entries),
                certain=tuple(item.floor for item in entries if item.confirmed),
                express=tuple(floor for _, _, floor in cards),
            )
        return self._route

    def acknowledge(self, floor):
        if self._entries.pop(floor, None) is not None:
            self._route = None

    def release_load(self, floor):
        entry = self._entries.get(floor)
        return entry.registered_load if entry else 0

    def reset(self):
        if self._entries:
            self._entries.clear()
            self._route = None
