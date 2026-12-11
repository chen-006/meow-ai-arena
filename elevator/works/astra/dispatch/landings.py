"""Landing register. Several button edges may belong to one waiting line."""

from dataclasses import dataclass

from .building import Landing, PENTHOUSE
from .credentials import CredentialWindow


@dataclass
class Signal:
    landing: Landing
    line: int
    edition: int
    since: int
    issued: int
    last_edge: int
    priority: bool
    presses: int = 1

    def age(self, now):
        return now - self.since

    def reinforce(self, now, priority):
        if self.last_edge != now:
            self.presses += 1
        self.last_edge = now
        self.priority |= priority

    @property
    def carried(self):
        return self.issued > self.since

    def successor(self, edition, now, priority, spill):
        # Only the closing edge confirms a residual queue. An earlier edge
        # arrives while transfers are still possible. Take its own timestamp.
        return Signal(
            self.landing,
            self.line if spill and self.carried else edition,
            edition,
            self.since if spill else now,
            now,
            now,
            priority,
            self.presses + 1 if spill else 1,
        )


@dataclass(frozen=True)
class Receipt:
    landing: Landing
    line: int
    edition: int


class LandingDesk:
    """Owns hall signals and their outstanding door-service receipts.

    A visit covers one direction. Calls remain in the register until the
    corresponding door closes, so that a spill can inherit queue seniority.
    """

    def __init__(self):
        self._signals = {}
        self._visits = {}
        self._serial = 0
        self._cards = CredentialWindow()

    def _issue(self):
        self._serial += 1
        return self._serial

    def _covering(self, landing):
        for receipt in self._visits.values():
            if receipt.landing == landing:
                return receipt
        return None

    def press(self, now, floor, light, priority, closing_edge):
        if floor == PENTHOUSE:
            if not priority:
                return None
            self._cards.register(now, closing_edge)
        landing = Landing(floor, light)
        current = self._signals.get(landing)
        if current is None:
            serial = self._issue()
            signal = Signal(landing, serial, serial, now, now, now, priority)
        else:
            receipt = self._covering(landing)
            if receipt and receipt.edition == current.edition:
                signal = current.successor(self._issue(), now, priority, closing_edge)
            else:
                current.reinforce(now, priority)
                return current
        self._signals[landing] = signal
        return signal

    def begin_visit(self, car, landing):
        # Incidental pickups also cover the matching side of the landing.
        signal = self._signals.get(landing)
        if signal is None:
            serial = self._issue()
            receipt = Receipt(landing, serial, serial)
        else:
            receipt = Receipt(landing, signal.line, signal.edition)
        self._visits[car] = receipt

    def end_visit(self, car):
        receipt = self._visits.pop(car, None)
        if receipt is None:
            return
        current = self._signals.get(receipt.landing)
        if current and current.line == receipt.line:
            del self._signals[receipt.landing]

    def _confirm_card_edition(self, car):
        receipt = self._visits.get(car)
        if receipt is None or receipt.landing.floor != PENTHOUSE:
            return
        signal = self._signals.get(receipt.landing)
        if signal:
            self._visits[car] = Receipt(signal.landing, signal.line, signal.edition)

    def card_boarded(self, now, car):
        if not self._cards.board(now):
            self._confirm_card_edition(car)

    def card_queue_empty(self, car):
        self._confirm_card_edition(car)
        self._cards.empty()

    def available(self, signal):
        current = self._signals.get(signal.landing)
        return current is signal and self._covering(signal.landing) is None

    def pending(self):
        covered = {receipt.landing for receipt in self._visits.values()}
        return [s for key, s in self._signals.items() if key not in covered]

    def at(self, floor, light):
        landing = Landing(floor, light)
        if self._covering(landing) is None:
            return self._signals.get(landing)
        return None

    def covered(self, floor, light):
        return self._covering(Landing(floor, light)) is not None
