"""Private room-aware placement for the V4 final."""

from __future__ import annotations

from collections import Counter, defaultdict
from dataclasses import dataclass

from engine.models import Pos

from .encounter_reinforcements import _additional_guard
from .encounter_roster import MainRoute, _distances, _manhattan, _neighbors, _room_cells, main_route
from .world import WALKABLE, native_raycast, pos_of


REMOVED_NATIVE_IDS = frozenset({0, 3, 6})
FINAL_V4_COUNTS = {
    2: {"VariantA": 10, "VariantC": 4, "VariantD": 4},
    3: {"VariantA": 10, "VariantC": 5, "VariantD": 5},
}
_ROOM_PRIORITY = {"STANDARD": 0, "EXIT": 1, "START": 2}


@dataclass(frozen=True)
class RoomPlacement:
    kind: str
    pos: Pos
    room_id: int | None


def filtered_enemies(floor: dict) -> dict:
    """Replace baseline regular spawns while retaining guards on generated entry."""
    opening = floor["native"]["opening"]
    protected = set(opening.get("arena_penalty_guards", ()))
    return {**floor, "enemies": [
        enemy for enemy in floor["enemies"]
        if enemy["native_id"] not in REMOVED_NATIVE_IDS or enemy["id"] in protected or enemy.get("is_boss")
    ]}


def _on_outer_ring(pos: Pos, room: dict) -> bool:
    left, top = room["x"], room["y"]
    right, bottom = left + room["width"] - 1, top + room["height"] - 1
    x, y = pos
    return (left - 1 <= x <= right + 1 and top - 1 <= y <= bottom + 1
            and not (left < x < right and top < y < bottom))


def _room_territory(floor: dict, route: MainRoute) -> tuple[list[dict], set[Pos], dict[Pos, int]]:
    rooms = sorted((room for room in floor["rooms"] if room["type"] in _ROOM_PRIORITY),
                   key=lambda room: (_ROOM_PRIORITY[room["type"]], room["id"]))
    protected = {pos for room in floor["rooms"] if room["type"] not in _ROOM_PRIORITY
                 for pos in _room_cells(room)}
    # Distinct territories keep shared edges and overlapping boxes from
    # granting two room quotas to a single tile.
    owner = {}
    for room in rooms:
        for pos in _room_cells(room):
            if pos not in protected and route.tiles.get(pos) in WALKABLE and pos in route.from_spawn:
                owner.setdefault(pos, room["id"])
    return rooms, protected, owner


def plan_final_v4(floor: dict) -> tuple[RoomPlacement, ...]:
    """Plan without editing the captured floor or assigning runtime actor IDs."""
    baseline = filtered_enemies(floor)
    route = main_route(baseline)
    spawn, stairs = route.spawn, route.stairs
    rooms, protected, owner = _room_territory(floor, route)
    room_by_id = {room["id"]: room for room in rooms}

    original_guards = tuple(pos_of(enemy) for enemy in floor["enemies"] if enemy.get("is_boss"))
    added_guard = _additional_guard(floor, main_route(floor))[1] if floor["depth"] == 3 else None
    guard_cells = set(original_guards) | ({added_guard} if added_guard is not None else set())
    occupied = route.occupied | guard_cells
    blocked_approaches = guard_cells | {pos_of(row) for row in floor["chests"] + floor["traps"]}
    optical = native_raycast(spawn, lambda pos: route.tiles.get(pos) not in WALKABLE, 16)

    def away_from_entry(pos: Pos) -> bool:
        return max(abs(pos[0] - spawn[0]), abs(pos[1] - spawn[1])) > 3

    floor_cells = {
        pos for pos in owner
        if route.tiles[pos] == "." and pos not in occupied and away_from_entry(pos)
        and route.from_spawn[pos] >= 7 and pos != stairs
    }
    mobile_cells = {pos for pos in floor_cells if _manhattan(pos, stairs) >= 2
                    and all(_manhattan(pos, guardian) >= 2 for guardian in guard_cells)}
    wall_candidates = defaultdict(lambda: defaultdict(set))
    for approach, room_id in owner.items():
        if approach in blocked_approaches or not away_from_entry(approach) or route.from_spawn[approach] < 7:
            continue
        for wall in _neighbors(approach):
            if (route.tiles.get(wall) != "d" or wall in occupied or not away_from_entry(wall)
                    or not _on_outer_ring(wall, room_by_id[room_id])
                    or not (0 < wall[0] < floor["width"] - 1 and 0 < wall[1] < floor["height"] - 1)
                    or any(pos in protected for pos in (wall, *_neighbors(wall)))
                    or any(_manhattan(wall, guardian) < 2 for guardian in guard_cells)):
                continue
            wall_candidates[wall][room_id].add(approach)

    # A wall shared by two rooms is attributed to the side with more valid
    # approach cells, then to the earlier ordinary room and its stable ID.
    room_order = {room["id"]: rank for rank, room in enumerate(rooms)}
    wall_side = {
        pos: min(sides, key=lambda room: (-len(sides[room]), room_order[room]))
        for pos, sides in wall_candidates.items()
    }
    approaches = {
        pos: {n for n in _neighbors(pos)
              if owner.get(n) == owner[pos] and n not in blocked_approaches and route.tiles[n] in WALKABLE}
        for pos in floor_cells
    }
    approaches.update({pos: wall_candidates[pos][room_id] for pos, room_id in wall_side.items()})
    owner.update(wall_side)

    chosen: list[RoomPlacement] = []
    blocked = {added_guard} if added_guard is not None else set()
    pinned: list[Pos] = []

    def accessible_after(pos: Pos) -> bool:
        additional = {pos}
        reach = _distances(spawn, route.walkable - blocked - additional)
        if stairs not in reach or any(not (approaches[p] & reach.keys()) for p in pinned):
            return False
        if not (approaches[pos] & reach.keys()):
            return False
        if len(guard_cells) > 1:
            both_blocked = _distances(spawn, route.walkable - blocked - additional - guard_cells)
            if any(not any(n in both_blocked for n in _neighbors(guard)) for guard in guard_cells):
                return False
        return True

    def add(kind: str, pos: Pos) -> None:
        chosen.append(RoomPlacement(kind, pos, owner[pos]))
        blocked.add(pos)
        if kind == "VariantA":
            pinned.append(pos)

    def ordered_pins(candidates: set[Pos], index: int) -> list[Pos]:
        return sorted(candidates - blocked, key=lambda pos: (
            any(_manhattan(pos, other) < 2 for other in pinned), pos in optical,
            any(_manhattan(pos, guardian) < 2 for guardian in guard_cells),
            (route.tiles[pos] == "d") != bool(index), -len(approaches[pos]),
            min(route.from_spawn[n] for n in approaches[pos]), pos[1], pos[0],
        ))

    counts = FINAL_V4_COUNTS[floor["depth"]]
    for room in rooms:
        capacity = min(2, counts["VariantA"] - len(pinned))
        if capacity == 0:
            break
        room_id = room["id"]
        candidates = {pos for pos in approaches if owner[pos] == room_id and approaches[pos]}
        first_options = [pos for pos in ordered_pins(candidates, 0) if accessible_after(pos)]
        if not first_options:
            continue
        if capacity == 1:
            add("VariantA", first_options[0])
            continue
        # A narrow room may support a pair only with a different first
        # position. Pick the first legal pair in deterministic preference order.
        for first in first_options:
            add("VariantA", first)
            second = next((pos for pos in ordered_pins(candidates, 1) if accessible_after(pos)), None)
            if second is not None:
                add("VariantA", second)
                break
            pinned.pop()
            chosen.pop()
            blocked.remove(first)
        else:
            add("VariantA", first_options[0])

    if len(pinned) != counts["VariantA"]:
        raise ValueError(f"1-{floor['depth']} needs {counts['VariantA']} room-assigned pins, found {len(pinned)}")

    mobile_load = Counter()
    mobiles = (
        kind for index in range(max(counts["VariantC"], counts["VariantD"]))
        for kind in ("VariantC", "VariantD") if index < counts[kind]
    )
    for kind in mobiles:
        ordered = sorted(mobile_cells - blocked, key=lambda pos: (
            mobile_load[owner[pos]], _ROOM_PRIORITY[room_by_id[owner[pos]]["type"]],
            sum(_manhattan(pos, earlier.pos) <= 1 for earlier in chosen),
            -len(approaches[pos]), pos in optical, pos[1], pos[0],
        ))
        for pos in ordered:
            if accessible_after(pos):
                add(kind, pos)
                mobile_load[owner[pos]] += 1
                break
        else:
            raise ValueError(f"1-{floor['depth']} cannot fit its full mobile roster")
    return tuple(chosen)
