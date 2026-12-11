"""Settle one dispatch pass for a small group of independent cars.

A locally cheap pickup can occupy the only car that can collect a second
line. Consider complete offers together before publishing any of the orders.
"""

from dataclasses import dataclass

from .itinerary import DRAIN


@dataclass(frozen=True)
class Offer:
    car: int
    signal: object
    approach: str
    tier: int
    cost: float
    eta: int

    def needs_relief_car(self):
        return self.approach == DRAIN and not self.signal.priority


@dataclass(frozen=True)
class Slate:
    cars: int
    relief: bool
    credit: int
    seconds: float
    offers: tuple

    def extend(self, offer, credit):
        return Slate(
            self.cars | (1 << offer.car),
            self.relief or offer.needs_relief_car(),
            self.credit + credit,
            self.seconds + offer.cost,
            self.offers + (offer,),
        )

    def better_than(self, previous):
        if previous is None:
            return True
        if self.credit != previous.credit:
            return self.credit > previous.credit
        return self.seconds < previous.seconds


class GroupMatch:
    """Dynamic program over the set of engaged cars.

    Each input row represents one waiting line. Extending only the slates
    from before that row prevents two cars from claiming the same line.
    The ordinary drain reservation has one slot so other cars may continue
    collecting compatible passengers instead of all running discharge-only.
    """

    def __init__(self, size):
        base = size + 1
        self._credit = tuple(base ** (5 - tier) for tier in range(6))

    def settle(self, rows, fixed):
        empty = Slate(0, False, 0, 0, ())
        starting = empty.extend(fixed, self._credit[0]) if fixed else empty
        slates = {(starting.cars, starting.relief): starting}
        for offers in rows:
            if not offers:
                continue
            previous = tuple(slates.values())
            for offer in offers:
                bit = 1 << offer.car
                credit = self._credit[offer.tier]
                relief = offer.needs_relief_car()
                for slate in previous:
                    if slate.cars & bit or (relief and slate.relief):
                        continue
                    key = slate.cars | bit, slate.relief or relief
                    incumbent = slates.get(key)
                    if incumbent and incumbent.credit > slate.credit + credit:
                        continue
                    candidate = slate.extend(offer, credit)
                    if candidate.better_than(incumbent):
                        slates[key] = candidate
        best = starting
        for slate in slates.values():
            if slate.better_than(best):
                best = slate
        return best.offers
