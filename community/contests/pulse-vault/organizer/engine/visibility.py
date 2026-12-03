"""Room illumination, Bresenham line of sight, and static tile memory."""

from __future__ import annotations

from .config import SIGHT_RADIUS, SPRING_DOORS, UNKNOWN_TILE, WALKABLE, Tile, TrapType
from .models import DepthState, Pos


def _intermediate_cells(start: Pos, end: Pos):
    x, y = start
    target_x, target_y = end
    dx = abs(target_x - x)
    dy = -abs(target_y - y)
    x_step = 1 if x < target_x else -1
    y_step = 1 if y < target_y else -1
    error = dx + dy
    while (x, y) != end:
        twice = 2 * error
        if twice >= dy:
            error += dy
            x += x_step
        if twice <= dx:
            error += dx
            y += y_step
        if (x, y) != end:
            yield x, y


class Sight:
    """Visibility at a particular location, using the current terrain."""

    def __init__(self, depth: DepthState, origin: Pos):
        self.depth = depth
        self.origin = origin
        self.rooms = [room for room in depth.rooms if room.contains(origin)]

    def sees(self, pos: Pos) -> bool:
        if not self.depth.inside(pos):
            return False
        tile = self.depth.tile_at(pos)
        lights_perimeter = tile not in WALKABLE or tile == Tile.DOOR_OPEN or tile in SPRING_DOORS
        if any(room.contains(pos) or (lights_perimeter and room.perimeter_contains(pos)) for room in self.rooms):
            return True
        x, y = pos
        px, py = self.origin
        return (x - px) ** 2 + (y - py) ** 2 <= SIGHT_RADIUS ** 2 and all(
            self.depth.tile_at(cell) in WALKABLE for cell in _intermediate_cells(self.origin, pos)
        )

    def cells(self) -> set[Pos]:
        px, py = self.origin
        candidates = {
            (x, y)
            for y in range(max(0, py - SIGHT_RADIUS), min(self.depth.height, py + SIGHT_RADIUS + 1))
            for x in range(max(0, px - SIGHT_RADIUS), min(self.depth.width, px + SIGHT_RADIUS + 1))
        }
        for room in self.rooms:
            candidates.update(
                (x, y)
                for y in range(max(0, room.y - 1), min(self.depth.height, room.y + room.height + 1))
                for x in range(max(0, room.x - 1), min(self.depth.width, room.x + room.width + 1))
            )
        return {pos for pos in candidates if self.sees(pos)}


class Visibility:
    def __init__(self, width: int, height: int):
        self.tiles = [[UNKNOWN_TILE] * width for _ in range(height)]
        self.traps: dict[Pos, TrapType] = {}
        self.visible: set[Pos] = set()

    def refresh(self, depth: DepthState, origin: Pos) -> None:
        self.visible = Sight(depth, origin).cells()
        current_traps = {trap.pos: trap.type for trap in depth.traps}
        for x, y in self.visible:
            self.tiles[y][x] = depth.tile_at((x, y)).value
            if (x, y) in current_traps:
                self.traps[x, y] = current_traps[x, y]
            else:
                self.traps.pop((x, y), None)

    def tile_rows(self) -> list[str]:
        return ["".join(row) for row in self.tiles]

    def masks(self) -> tuple[list[str], list[str]]:
        explored = ["".join("0" if tile == UNKNOWN_TILE else "1" for tile in row) for row in self.tiles]
        visible = [
            "".join("1" if (x, y) in self.visible else "0" for x in range(len(row)))
            for y, row in enumerate(self.tiles)
        ]
        return explored, visible

    def visible_cells(self) -> list[list[int]]:
        return [[x, y] for x, y in sorted(self.visible, key=lambda pos: (pos[1], pos[0]))]

    def known_traps(self) -> list[dict]:
        return [
            {"x": x, "y": y, "type": self.traps[x, y]}
            for x, y in sorted(self.traps, key=lambda pos: (pos[1], pos[0]))
        ]
