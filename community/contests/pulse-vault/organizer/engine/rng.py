"""Private, reproducible random stream used only by the game rules."""

from random import Random
from typing import Sequence, TypeVar


T = TypeVar("T")


class EngineRng:
    def __init__(self, seed: int):
        self._random = Random(seed)

    def choice(self, items: Sequence[T]) -> T:
        return self._random.choice(items)

    def getstate(self) -> tuple:
        return self._random.getstate()
