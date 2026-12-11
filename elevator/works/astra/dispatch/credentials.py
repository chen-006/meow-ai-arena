"""Evidence that an authenticated party is still waiting at the upper lobby."""

from collections import deque


class CredentialWindow:
    """Lower bound on outstanding badges over one button-repeat interval.

    During a window shorter than the repeat interval, one badge produces at
    most one ordinary hall edge. Closing-edge retransmissions can occur at
    any time and are excluded from this count. A boarding consumes one place
    even when the passenger arrived through an already open doorway.
    """

    def __init__(self):
        self._changes = deque()
        self._balance = 0

    def _change(self, now, amount):
        while self._changes and now - self._changes[0][0] >= 60:
            _, expired = self._changes.popleft()
            self._balance -= expired
        self._changes.append((now, amount))
        self._balance += amount

    def register(self, now, closing_edge):
        if not closing_edge:
            self._change(now, 1)

    def board(self, now):
        self._change(now, -1)
        return self._balance > 0

    def empty(self):
        self._changes.clear()
        self._balance = 0
