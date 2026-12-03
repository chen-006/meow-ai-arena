# Generated from the shared practice rules.
from __future__ import annotations
from dataclasses import dataclass
from .config import Direction, VECTORS
Pos = tuple[int, int]

def advance(pos: Pos, direction: Direction, distance: int=1) -> Pos:
    dx, dy = VECTORS[direction]
    return (pos[0] + dx * distance, pos[1] + dy * distance)

@dataclass
class Position:
    x: int
    y: int

    @property
    def pos(self) -> Pos:
        return (self.x, self.y)

    def move_to(self, pos: Pos) -> None:
        self.x, self.y = pos
