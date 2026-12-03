"""Private counts and room or corridor placement for the V5 final."""

from __future__ import annotations

from collections import Counter, defaultdict
from collections.abc import Collection
from random import Random

from engine.models import Pos

from .encounter_final_v4 import RoomPlacement, _ROOM_PRIORITY, _on_outer_ring, _room_territory
from .encounter_roster import MainRoute, _distances, _manhattan, _neighbors, _room_cells, main_route
from .world import WALKABLE, native_raycast, pos_of


FINAL_V5_RANGES = {
    1: {"VariantA": (2, 2), "VariantC": (0, 0), "VariantD": (0, 0)},
    2: {"VariantA": (7, 12), "VariantC": (3, 6), "VariantD": (3, 6)},
    3: {"VariantA": (8, 14), "VariantC": (4, 8), "VariantD": (4, 8)},
}
_MAX_PINS_PER_ROOM = 3


def final_v5_counts(depth: int, *, seed: int) -> dict[str, int]:
    """Draw each count from its own reproducible stream."""
    return {
        kind: Random(f"classic-hidden-encounters/v5:counts:{seed}:{depth}:{kind}").randint(low, high)
        for kind, (low, high) in FINAL_V5_RANGES[depth].items()
    }


def _away_from_entry(pos: Pos, spawn: Pos) -> bool:
    return max(abs(pos[0] - spawn[0]), abs(pos[1] - spawn[1])) > 3


def _wall_frontage(
    floor: dict, route: MainRoute, rooms: list[dict], protected: set[Pos], owner: dict[Pos, int],
    occupied: set[Pos], blocked_approaches: set[Pos], guards: set[Pos], *, corridor_distance: int = 7,
    door_approaches: bool = False,
) -> dict[Pos, dict[int | None, set[Pos]]]:
    room_by_id = {room["id"]: room for room in rooms}
    walkable_approaches = WALKABLE | {"+", "="} if door_approaches else WALKABLE
    wall_sides = defaultdict(lambda: defaultdict(set))
    for approach, distance in route.from_spawn.items():
        room = owner.get(approach)
        if (distance < (7 if room is not None else corridor_distance)
                or approach in blocked_approaches or approach in protected
                or route.tiles[approach] not in walkable_approaches or not _away_from_entry(approach, route.spawn)):
            continue
        for wall in _neighbors(approach):
            if (route.tiles.get(wall) != "d" or wall in occupied or not _away_from_entry(wall, route.spawn)
                    or not (0 < wall[0] < floor["width"] - 1 and 0 < wall[1] < floor["height"] - 1)
                    or any(pos in protected for pos in (wall, *_neighbors(wall)))
                    or any(_manhattan(wall, guard) < 2 for guard in guards)
                    or (room is not None and not _on_outer_ring(wall, room_by_id[room]))):
                continue
            wall_sides[wall][room].add(approach)
    return wall_sides


def _wall_ownership(rooms: list[dict], wall_sides: dict[Pos, dict[int | None, set[Pos]]]) -> dict[Pos, int | None]:
    # Prefer the canonical room frontage when a tile has multiple approach sides.
    room_order = {room["id"]: rank for rank, room in enumerate(rooms)}
    wall_owner = {}
    for pos, sides in wall_sides.items():
        room_sides = [room for room in sides if room is not None]
        wall_owner[pos] = min(room_sides, key=lambda room: (-len(sides[room]), room_order[room]), default=None)
    return wall_owner


def _wall_room_faces(route: MainRoute, rooms: list[dict]) -> dict[Pos, set[int]]:
    faces = defaultdict(set)
    for room in rooms:
        for pos in _room_cells(room):
            if route.tiles.get(pos) in WALKABLE:
                for wall in _neighbors(pos):
                    if route.tiles.get(wall) == "d":
                        faces[wall].add(room["id"])
    return faces


def plan_final_v5(floor: dict, *, seed: int, reserved: Collection[Pos] = ()) -> tuple[RoomPlacement, ...]:
    """Place the full V5 draw using the filtered original floor and fixed guard cells."""
    depth = floor["depth"]
    counts = final_v5_counts(depth, seed=seed)
    route = main_route(floor)
    spawn, stairs = route.spawn, route.stairs
    rooms, protected, room_owner = _room_territory(floor, route)
    room_priority = {room["id"]: _ROOM_PRIORITY[room["type"]] for room in rooms}
    room_faces = _wall_room_faces(route, rooms)
    reserved = set(reserved)
    guards = {pos_of(enemy) for enemy in floor["enemies"] if enemy.get("is_boss")} | reserved
    occupied = route.occupied | guards
    blocked_approaches = guards | {pos_of(row) for row in floor["chests"] + floor["traps"]}
    optical = native_raycast(spawn, lambda pos: route.tiles.get(pos) not in WALKABLE, 16)
    def frontage(*, corridor_distance: int = 7, door_approaches: bool = False):
        return _wall_frontage(floor, route, rooms, protected, room_owner, occupied, blocked_approaches,
                              guards, corridor_distance=corridor_distance, door_approaches=door_approaches)

    sides = frontage()
    wall_owner = _wall_ownership(rooms, sides)
    approaches = {pos: sides[pos][room] for pos, room in wall_owner.items()}
    mobile_cells = {
        pos for pos in room_owner
        if route.tiles[pos] == "." and pos not in occupied and _away_from_entry(pos, spawn)
        and route.from_spawn[pos] >= 7 and _manhattan(pos, stairs) >= 2
        and all(_manhattan(pos, guard) >= 2 for guard in guards)
    }
    approaches.update({
        pos: {n for n in _neighbors(pos) if room_owner.get(n) == room_owner[pos]
              and n not in blocked_approaches and route.tiles[n] in WALKABLE}
        for pos in mobile_cells
    })
    order = sorted(approaches)
    Random(f"classic-hidden-encounters/v5:positions:{seed}:{depth}").shuffle(order)
    ranks = {pos: rank for rank, pos in enumerate(order)}

    chosen: list[RoomPlacement] = []
    blocked = reserved.copy()
    pin_load = Counter()
    frontage_load = Counter()
    mobile_load = Counter()
    reach = _distances(spawn, route.walkable - blocked)
    guard_reach = _distances(spawn, route.walkable - guards) if len(guards) > 1 else {}

    def place(kind: str, pos: Pos, room: int | None) -> bool:
        nonlocal reach, guard_reach
        faces = room_faces.get(pos, ()) if kind == "VariantA" else ()
        if any(frontage_load[room_id] >= _MAX_PINS_PER_ROOM for room_id in faces):
            return False
        if pos in route.walkable:
            remaining = route.walkable - blocked - {pos}
            after = _distances(spawn, remaining)
            after_guards = _distances(spawn, remaining - guards) if len(guards) > 1 else {}
        else:
            after, after_guards = reach, guard_reach
        if stairs not in after or not (approaches[pos] & after.keys()):
            return False
        if any(not (approaches[actor.pos] & after.keys()) for actor in chosen):
            return False
        if len(guards) > 1 and any(not any(n in after_guards for n in _neighbors(guard)) for guard in guards):
            return False
        blocked.add(pos)
        chosen.append(RoomPlacement(kind, pos, room))
        frontage_load.update(faces)
        reach, guard_reach = after, after_guards
        return True

    def spacing(pos: Pos) -> int:
        return sum(_manhattan(pos, actor.pos) <= 1 for actor in chosen)

    def place_primary_pin() -> bool:
        pins = (pos for pos, room in wall_owner.items()
                if pos not in blocked and (room is None or pin_load[room] < _MAX_PINS_PER_ROOM))
        for pos in sorted(pins, key=lambda pos: (wall_owner[pos] is None, pin_load[wall_owner[pos]],
                                                pos in optical, spacing(pos), -len(approaches[pos]), ranks[pos])):
            room = wall_owner[pos]
            if place("VariantA", pos, room):
                pin_load[room] += 1
                return True
        return False

    corridors = {}

    def place_overflow_pin() -> bool:
        # The short-path pass still lies outside the penalty perimeter and
        # the source's four-tile lock range. Neither pass relies on pre-digging.
        for minimum in (7, 4):
            if minimum not in corridors:
                exposed = frontage(corridor_distance=minimum, door_approaches=True)
                options = {pos: by_owner[None] for pos, by_owner in exposed.items() if None in by_owner
                           and _manhattan(pos, spawn) > 4}
                order = sorted(options)
                Random(f"classic-hidden-encounters/v5:corridors:{seed}:{depth}:{minimum}").shuffle(order)
                corridors[minimum] = options, order
            options, order = corridors[minimum]
            for pos in sorted(order, key=lambda pos: (pos in optical, spacing(pos), -len(options[pos]))):
                if pos in blocked:
                    continue
                previous = approaches.get(pos)
                approaches[pos] = options[pos]
                if place("VariantA", pos, None):
                    pin_load[None] += 1
                    return True
                if previous is None:
                    del approaches[pos]
                else:
                    approaches[pos] = previous

        return False

    for _ in range(counts["VariantA"]):
        if not place_primary_pin() and not place_overflow_pin():
            raise ValueError(f"1-{depth} cannot fit {counts['VariantA']} wall pins for seed {seed}; placed {len(chosen)}")

    mobiles = (kind for index in range(max(counts["VariantC"], counts["VariantD"]))
               for kind in ("VariantC", "VariantD") if index < counts[kind])
    for kind in mobiles:
        for pos in sorted(mobile_cells - blocked, key=lambda pos: (
                mobile_load[room_owner[pos]], room_priority[room_owner[pos]], spacing(pos),
                pos in optical, -len(approaches[pos]), ranks[pos])):
            room = room_owner[pos]
            if place(kind, pos, room):
                mobile_load[room] += 1
                break
        else:
            raise ValueError(f"1-{depth} cannot fit the full mobile draw {counts} for seed {seed}")
    return tuple(chosen)
