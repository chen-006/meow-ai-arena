"""Continuity of service for the oldest outstanding hall edition."""

from .building import RESERVE_WAIT, WATCH_WAIT
from .matching import Offer


class ReliefDuty:
    """Keep one car on an overdue response until a door takes the ticket.

    Queue age is useful in cost estimates. The response deadline uses the
    edition's issue time, so a bank of long-running lobby queues cannot
    monopolize this duty after each successive pickup.
    """

    def __init__(self):
        self._edition = None
        self._car = None

    def _offers(self, signal, forecasts, coverage):
        candidates = []
        for car in coverage.candidates(signal.landing.floor):
            forecast = forecasts[car]
            estimate = forecast.offer(signal, reserve=True)
            if estimate is None:
                continue
            offer = Offer(car, signal, estimate.approach, 0, estimate.eta, estimate.eta)
            candidates.append(offer)
        return candidates

    def choose(self, now, pending, forecasts, coverage):
        deadline = RESERVE_WAIT + WATCH_WAIT // 2
        overdue = [s for s in pending if now - s.issued >= deadline]
        if len(coverage.members) == 1:
            cards = [s for s in pending if s.priority]
            if cards:
                overdue = cards
        if not overdue:
            self._edition = None
            self._car = None
            return None
        overdue.sort(key=lambda s: (s.edition != self._edition, s.issued, s.edition))
        for signal in overdue:
            offers = self._offers(signal, forecasts, coverage)
            if not offers:
                continue
            fastest = min(offers, key=lambda offer: (offer.eta, offer.car))
            if signal.edition == self._edition:
                for offer in offers:
                    if offer.car == self._car and offer.eta <= fastest.eta + 15:
                        fastest = offer
                        break
            self._edition = signal.edition
            self._car = fastest.car
            return fastest
        return None
