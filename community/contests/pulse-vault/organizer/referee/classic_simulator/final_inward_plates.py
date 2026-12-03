"""Deterministic, optional inward bounce formations for the private final."""

from __future__ import annotations

from collections import Counter
from collections.abc import Iterable
from hashlib import sha256

from engine.models import Pos

from .encounter_roster import V17_RULES_VERSION, _distances, main_route
from .world import WALKABLE, pos_of


_PLATE_DIRECTIONS = ((-1, 0, "RIGHT", 0), (1, 0, "LEFT", 1), (0, -1, "DOWN", 2), (0, 1, "UP", 3))
# A 30% attempt rate yields six eligible additions in the sealed final250 pool.
_SEED_CUTOFF = (1 << 64) * 3 // 10


def _seed_roll(seed: int) -> int:
    digest = sha256(f"{V17_RULES_VERSION}:inward-plates:{seed}".encode()).digest()
    return int.from_bytes(digest[:8], "big")


def _has_inward_plates(floor: dict) -> bool:
    landings = set()
    for trap in floor["traps"]:
        if not trap["type"].startswith("BOUNCE"):
            continue
        subtype = trap.get("native_subtype")
        for dx, dy, direction, fixed_subtype in _PLATE_DIRECTIONS:
            if subtype == fixed_subtype or subtype is None and trap["type"] == f"BOUNCE_{direction}":
                x, y = pos_of(trap)
                landings.add((x - dx, y - dy, direction))
                break
    centers = Counter((x, y) for x, y, _ in landings)
    return any(count == len(_PLATE_DIRECTIONS) for count in centers.values())


def supplements_inward_plates(source: dict) -> bool:
    return (_seed_roll(source["provenance"]["seed"]) < _SEED_CUTOFF
            and not any(_has_inward_plates(floor) for floor in source["floors"]))


def _eligible_centers(floor: dict) -> Iterable[Pos]:
    route = main_route(floor)
    spawn_x, spawn_y = route.spawn
    opening = floor["native"]["opening"]
    opening_objects = {pos_of(row) for field in ("active_bombs", "metal_doors") for row in opening.get(field, ())}
    # A route that needs to dig or step on an existing trap is not a bypass.
    walkable = {pos for pos in route.walkable if route.tiles[pos] in WALKABLE or route.tiles[pos] in "+="}
    walkable.difference_update(opening_objects | {pos_of(row) for row in floor["traps"]})
    before = _distances(route.spawn, walkable)
    if route.stairs not in before:
        return
    ordinary = {
        (x, y) for x, y in (before.keys() & route.normal) - route.special - route.occupied - {route.stairs}
        if route.tiles[x, y] == "." and max(abs(x - spawn_x), abs(y - spawn_y)) > 3
    }
    for center in ordinary:
        x, y = center
        plates = {(x + dx, y + dy) for dx, dy, _, _ in _PLATE_DIRECTIONS}
        approaches = {(x + 2 * dx, y + 2 * dy) for dx, dy, _, _ in _PLATE_DIRECTIONS}
        if not (plates | approaches) <= ordinary:
            continue
        # Treat the center and plates as unavailable. Everything else that
        # was reachable, including all four approaches, must still be reachable.
        unavailable = plates | {center}
        after = _distances(route.spawn, walkable - unavailable)
        if before.keys() - unavailable <= after.keys():
            yield center


def select_inward_plates(seed: int, floors: Iterable[dict]) -> tuple[int, Pos] | None:
    candidates = ((floor["depth"], center) for floor in floors for center in _eligible_centers(floor))

    def order(candidate: tuple[int, Pos]) -> tuple[bytes, tuple[int, Pos]]:
        depth, (x, y) = candidate
        digest = sha256(f"{V17_RULES_VERSION}:inward-plates:{seed}:{depth}:{x}:{y}".encode()).digest()
        return digest, candidate

    return min(candidates, key=order, default=None)


def inward_plates(center: Pos) -> list[dict]:
    x, y = center
    return [
        {"x": x + dx, "y": y + dy, "type": f"BOUNCE_{direction}",
         "native_type": 1, "native_subtype": subtype, "direction": direction}
        for dx, dy, direction, subtype in _PLATE_DIRECTIONS
    ]


def inward_plate_reward(seed: int, center: Pos) -> dict:
    digest = sha256(f"{V17_RULES_VERSION}:inward-plates:reward:{seed}".encode()).digest()
    x, y = center
    return {"x": x, "y": y, "kind": "FOOD", "native_type": ("Food1", "Food2")[digest[0] % 2]}
