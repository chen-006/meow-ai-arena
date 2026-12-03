"""Mutable terrain and the information available to Cadence on one Classic floor."""

from __future__ import annotations

from collections import Counter
from dataclasses import dataclass
from math import isqrt
from typing import TYPE_CHECKING

from engine.config import Direction
from engine.models import Pos, advance
from .equipment import equipment

if TYPE_CHECKING:
    from .equipment import Cadence
    from .enemy_behavior import ClassicEnemy


WALKABLE = frozenset("./~-<>wif")
DIG_POWER = {"d": 1, "s": 2, "c": 3, "g": 4, "G": 4}
STAIRS = frozenset("<>")


def dagger_throw_cells(origin: Pos, direction: Direction, blocked):
    """Visit the original dagger's weapon flight cells in directional order."""
    pos = origin
    for _ in range(100):
        pos = advance(pos, direction)
        if blocked(pos):
            return
        yield pos


def pos_of(row: dict) -> Pos:
    return row["x"], row["y"]


def is_position(value) -> bool:
    return (isinstance(value, (list, tuple)) and len(value) == 2
            and all(type(coordinate) is int for coordinate in value))


_OCTANTS = (
    (1, 0, 0, 1), (1, 0, 0, -1), (-1, 0, 0, 1), (-1, 0, 0, -1),
    (0, 1, 1, 0), (0, 1, -1, 0), (0, -1, 1, 0), (0, -1, -1, 0),
)


def _angles(low: int, high: int) -> int:
    low = max(0, min(low, 62))
    high = max(0, min(high, 63))
    return ((1 << (high + 1)) - 1) ^ ((1 << low) - 1)


def native_raycast(origin: Pos, opaque, max_extent: int) -> set[Pos]:
    """Cast the executable's 64 discrete rays through each map octant."""
    seen = {origin}
    for ax, ay, bx, by in _OCTANTS:
        rays = (1 << 64) - 1
        for depth in range(1, max_extent + 1):
            blocked = 0
            for offset in range(depth + 1):
                x, y = origin[0] + ax * depth + bx * offset, origin[1] + ay * depth + by * offset
                low = (126 * offset - 63) // (2 * depth + 1) if offset else 0
                high = (126 * offset + 63) // (2 * depth - 1)
                if offset == depth and opaque((x - ax, y - ay)):
                    rays &= (1 << 63) - 1
                if rays & _angles(low - (offset < 11), high - (offset == 0)):
                    seen.add((x, y))
                if opaque((x, y)):
                    blocked |= _angles(max(low, offset), high - 1)
            rays &= ~blocked
            if not rays:
                break
    return seen


def cadence_light(pos: Pos, origin: Pos) -> int:
    """Default Cadence radial light with the engine's fractional tile scale."""
    return _radial_light(pos, origin, 320, 768)


def _radial_light(pos: Pos, origin: Pos, inner: int, outer: int) -> int:
    dx, dy = pos[0] - origin[0], pos[1] - origin[1]
    squared = dx * dx + dy * dy
    if squared << 16 >= outer * outer:
        return 0
    distance = max(inner, isqrt(squared << 16))
    return 25500 * (outer - distance) // (outer - inner)


@dataclass(frozen=True)
class _TorchLight:
    dropped_outer: int
    held_radii: tuple[int, int]
    vision_radius: int


# Captured from v4.2.1 lightSourceRadialHoldable and visionRadial.
_TORCH_LIGHT = {
    "Torch1": _TorchLight(640, (371, 1139), 3),
    "Torch2": _TorchLight(896, (422, 1510), 4),
    "Torch3": _TorchLight(1152, (473, 1881), 5),
}


@dataclass
class Floor:
    depth: int
    origin: Pos
    max_beats: int
    spawn: Pos
    tiles: list[list[str]]
    rooms: list[dict]
    traps: list[dict]
    chests: list[dict]
    ground_items: list[dict]
    stock: list[dict]
    enemies: list[ClassicEnemy]
    wall_gold: dict[Pos, int]
    active_bombs: list[dict]
    opening: dict
    native: dict

    @property
    def width(self) -> int:
        return len(self.tiles[0])

    @property
    def height(self) -> int:
        return len(self.tiles)

    def inside(self, pos: Pos) -> bool:
        return 0 <= pos[0] < self.width and 0 <= pos[1] < self.height

    def tile_at(self, pos: Pos) -> str:
        return self.tiles[pos[1]][pos[0]] if self.inside(pos) else "#"

    def write_tile(self, pos: Pos, tile: str) -> None:
        x, y = pos
        self.tiles[y][x] = tile

    def rows(self) -> list[str]:
        return ["".join(row) for row in self.tiles]


def cells(rows: list[list[int]] | None, floor: Floor) -> set[Pos] | None:
    if rows is None:
        return None
    if not isinstance(rows, list) or any(not is_position(pos) or not floor.inside(tuple(pos)) for pos in rows):
        raise ValueError("opening visibility requires a list of in-bounds local positions")
    return {tuple(pos) for pos in rows}


def coordinates(positions: set[Pos]) -> list[list[int]]:
    return [list(pos) for pos in sorted(positions, key=lambda pos: (pos[1], pos[0]))]


def in_rect(pos: Pos, rectangle: tuple[int, int, int, int]) -> bool:
    left, top, right, bottom = rectangle
    return left <= pos[0] < right and top <= pos[1] < bottom


class ClassicVisibility:
    def __init__(self, floor: Floor, player: Cadence):
        self.floor = floor
        self.player = player
        self.known = [["?"] * floor.width for _ in floor.tiles]
        self.known_traps: dict[Pos, dict] = {}
        self.visible: set[Pos] = set()
        self.field_of_view: set[Pos] = set()
        self.visible_and_lit: set[Pos] = set()
        self._background_light: dict[Pos, int] | None = None
        self._native_opaque: dict[Pos, bool] = {}
        self._tile_appearances: dict[Pos, tuple[str, str]] = {}
        self._segments = self._native_segments(floor)
        self._torches = self._torch_sources()
        self._miniboss_lights = self._miniboss_light_sources()

    @property
    def native_light_recorded(self) -> bool:
        return self._background_light is not None

    @property
    def player_lit(self) -> set[Pos]:
        return self.visible & self.visible_and_lit

    @staticmethod
    def _native_segments(floor: Floor) -> list[tuple[int, int, int, int]]:
        segments = (floor.native.get("generated") or {}).get("level", {}).get("segments") or []
        if isinstance(segments, dict):
            segments = segments.values()
        bounds = []
        ox, oy = floor.origin
        for segment in segments:
            rectangle = segment.get("bounds")
            if isinstance(rectangle, dict):
                rectangle = [rectangle.get(field) for field in ("x", "y", "width", "height")]
            if (isinstance(rectangle, (list, tuple)) and len(rectangle) == 4
                    and all(type(value) is int for value in rectangle)):
                x, y, width, height = rectangle
                bounds.append((x - ox, y - oy, x - ox + width, y - oy + height))
        return bounds

    def camera_rect(self, player: Pos) -> tuple[int, int, int, int]:
        """Settled default no-DLC camera tile window, clipped to the active segment."""
        x, y = player
        left, top, right, bottom = next((bounds for bounds in self._segments if in_rect(player, bounds)),
                                        (0, 0, self.floor.width, self.floor.height))
        return max(left, x - 16), max(top, y - 8), min(right, x + 17), min(bottom, y + 9)

    def has_render_light(self, pos: Pos, player: Pos) -> bool:
        if self._background_light is None:
            return self.known_cell(pos)[0] != "?"
        return self._background_light.get(pos, 0) + self._dynamic_light(pos, player) > 0

    def _torch_sources(self) -> tuple[str | None, tuple[tuple[Pos, str], ...]]:
        floor = self.floor
        drops = [(pos_of(item), torch.name) for item in floor.ground_items
                 if (torch := equipment(item.get("native_type") or item.get("item"), "TORCH"))]
        for offer in floor.stock:
            drop = offer.get("drop")
            if isinstance(drop, dict) and (torch := equipment(drop.get("native_type") or drop.get("item"), "TORCH")):
                drops.append((pos_of(offer), torch.name))
        held = self.player.torch.name if self.player.torch else None
        return held, tuple(sorted(drops))

    def _miniboss_light_sources(self) -> Counter[Pos]:
        return Counter(enemy.pos for enemy in self.floor.enemies if enemy.is_boss and enemy.solid)

    def light_sources_changed(self) -> bool:
        return self._torches != self._torch_sources() or self._miniboss_lights != self._miniboss_light_sources()

    def _dynamic_light(self, pos: Pos, origin: Pos, *, live: bool = False) -> int:
        held, drops = self._torch_sources() if live else self._torches
        miniboss_lights = self._miniboss_light_sources() if live else self._miniboss_lights
        # The native miniboss's half-tile light follows its current cell.
        light = cadence_light(pos, origin) + miniboss_lights[pos] * 25500
        if held:
            light += _radial_light(pos, origin, *_TORCH_LIGHT[held].held_radii)
        return light + sum(_radial_light(pos, drop, 256, _TORCH_LIGHT[torch].dropped_outer)
                           for drop, torch in drops)

    def sees_actor_at(self, pos: Pos, origin: Pos) -> bool:
        """Check the rendered detail and current occlusion at event time without refreshing sight."""
        if (pos not in self.visible or pos not in self.visible_and_lit or self._is_opaque(pos)
                or not self._clear_sight(origin, pos)):
            return False
        if self._background_light is None:
            return True
        # Held torches can expose terrain beyond a wall. An attacker needs direct sight.
        extent = max(abs(pos[0] - origin[0]), abs(pos[1] - origin[1]))
        if pos not in native_raycast(origin, self._is_opaque, extent):
            return False
        background = self._background_light.get(pos)
        # A preceding enemy action can move a light source before the end-of-beat refresh.
        return background is not None and background + self._dynamic_light(pos, origin, live=True) >= 7650

    def initialize(self, origin: Pos) -> bool:
        visible = cells(self.floor.opening.get("visible"), self.floor)
        explored = cells(self.floor.opening.get("explored"), self.floor)
        raw = self.floor.native.get("runtime", {}).get("tiles") or []
        if isinstance(raw, dict):
            raw = raw.values()
        ox, oy = self.floor.origin
        background = {}
        for tile in raw:
            pos = tile["x"] - ox, tile["y"] - oy
            light = tile.get("light")
            if type(light) is int and light >= 0 and self.floor.inside(pos):
                background[pos] = light - self._dynamic_light(pos, origin)
            if type(tile.get("solid")) is bool:
                self._native_opaque[pos] = tile["solid"]
            if self.floor.inside(pos) and isinstance(tile.get("name"), str):
                self._tile_appearances[pos] = self.floor.tile_at(pos), tile["name"]
        if background and min(background.values()) >= 0:
            self._background_light = background
            self._refresh_native_layers(origin)
        if visible is None:
            self.refresh(origin)
        else:
            if self._background_light is None:
                self.field_of_view = visible.copy()
                self.visible_and_lit = visible.copy()
            self.set_visible(visible)
        if explored is not None:
            for pos in explored - self.visible:
                self.known[pos[1]][pos[0]] = self.floor.tile_at(pos)
        return visible is not None

    def set_visible(self, visible: set[Pos]) -> None:
        self.visible = visible
        traps = {pos_of(trap): trap for trap in self.floor.traps}
        for x, y in visible:
            tile = self.floor.tile_at((x, y))
            self.known[y][x] = tile
            trap = traps.get((x, y))
            if trap is not None and (trap.get("native_type") != 8 or tile in WALKABLE):
                self.known_traps[x, y] = trap.copy()
            else:
                self.known_traps.pop((x, y), None)

    def terrain_changed(self, pos: Pos) -> None:
        self._native_opaque.pop(pos, None)

    def extinguish_wall_torch(self, origin: Pos) -> None:
        if self._background_light is None:
            return
        # WallTorch uses the native 1088/256-tile outer radius and zero
        # inner radius. Its light was already included in the opening sample.
        for pos, light in self._background_light.items():
            contribution = _radial_light(pos, origin, 0, 1088)
            if contribution:
                self._background_light[pos] = max(0, light - contribution)

    def refresh(self, origin: Pos) -> None:
        self._torches = self._torch_sources()
        self._miniboss_lights = self._miniboss_light_sources()
        if self._background_light is None:
            self.field_of_view = self._illuminated(origin)
            self.visible_and_lit = self.field_of_view
        else:
            self._refresh_native_layers(origin)
        remembered = {(x, y) for y, row in enumerate(self.known) for x, tile in enumerate(row) if tile != "?"}
        self.set_visible(self.field_of_view & (remembered | self.visible_and_lit))

    def _refresh_native_layers(self, origin: Pos) -> None:
        background = self._background_light
        floor = self.floor
        field_of_view = native_raycast(origin, self._is_opaque, max(floor.width, floor.height))
        if held := self._torches[0]:
            radius = _TORCH_LIGHT[held].vision_radius
            ox, oy = origin
            field_of_view.update((ox + dx, oy + dy)
                                 for dy in range(-radius, radius + 1) for dx in range(-radius, radius + 1)
                                 if dx * dx + dy * dy <= radius * radius)
        self.field_of_view = field_of_view & background.keys()
        self.visible_and_lit = {
            pos for pos in self.field_of_view if background[pos] + self._dynamic_light(pos, origin) >= 7650
        }

    def _is_opaque(self, pos: Pos) -> bool:
        return self._native_opaque.get(pos, self.floor.tile_at(pos) not in WALKABLE)

    def _illuminated(self, origin: Pos) -> set[Pos]:
        """Conservative LOS fallback pending native light/reveal reproduction."""
        ox, oy = origin
        visible = {origin}
        floor = self.floor
        radius = 5
        for y in range(max(0, oy - radius), min(floor.height, oy + radius + 1)):
            for x in range(max(0, ox - radius), min(floor.width, ox + radius + 1)):
                if (x - ox) ** 2 + (y - oy) ** 2 <= radius ** 2 and self._clear_sight(origin, (x, y)):
                    visible.add((x, y))
        return visible

    def _clear_sight(self, start: Pos, end: Pos) -> bool:
        x, y = start
        tx, ty = end
        dx, dy = abs(tx - x), -abs(ty - y)
        sx, sy = 1 if x < tx else -1, 1 if y < ty else -1
        error = dx + dy
        while (x, y) != end:
            twice = 2 * error
            old_x, old_y = x, y
            if twice >= dy:
                error += dy
                x += sx
            if twice <= dx:
                error += dx
                y += sy
            if x != old_x and y != old_y:
                if (self.floor.tile_at((old_x, y)) not in WALKABLE
                        and self.floor.tile_at((x, old_y)) not in WALKABLE):
                    return False
            if (x, y) != end and self.floor.tile_at((x, y)) not in WALKABLE:
                return False
        return True

    def rows(self) -> list[str]:
        return ["".join(row) for row in self.known]

    def known_cell(self, pos: Pos) -> tuple[str, str | None]:
        x, y = pos
        tile = self.known[y][x] if self.floor.inside(pos) else "?"
        original, appearance = self._tile_appearances.get(pos, (None, None))
        return tile, appearance if original == tile else None

    def masks(self) -> tuple[list[str], list[str]]:
        explored = ["".join("0" if tile == "?" else "1" for tile in row) for row in self.known]
        visible = ["".join("1" if (x, y) in self.visible else "0" for x in range(self.floor.width))
                   for y in range(self.floor.height)]
        return explored, visible
