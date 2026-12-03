"""Private deterministic placement of the tournament's staged encounters."""

from __future__ import annotations

from collections import deque
from dataclasses import dataclass

from engine.models import Pos
from .world import WALKABLE, native_raycast, pos_of


STAGES = ("classic", "mid", "final")
LEGACY_CLASSIC_RULES_VERSION = "classic"
UNARMED_CLASSIC_RULES_VERSION = "classic-unarmed/v1"
BALANCED_CLASSIC_RULES_VERSION = "classic-unarmed/v2"
DAGGER_CLASSIC_RULES_VERSION = "classic-unarmed/v3"
V4_CLASSIC_RULES_VERSION = "classic-unarmed/v4"
V5_CLASSIC_RULES_VERSION = "classic-unarmed/v5"
V6_CLASSIC_RULES_VERSION = "classic-unarmed/v6"
CLASSIC_RULES_VERSION = V6_CLASSIC_RULES_VERSION
CLASSIC_RULES_VERSIONS = (V6_CLASSIC_RULES_VERSION, V5_CLASSIC_RULES_VERSION,
                          V4_CLASSIC_RULES_VERSION, DAGGER_CLASSIC_RULES_VERSION,
                          BALANCED_CLASSIC_RULES_VERSION, UNARMED_CLASSIC_RULES_VERSION)
LEGACY_STAGE_RULES_VERSION = "classic-hidden-encounters/v1"
REINFORCED_STAGE_RULES_VERSION = "classic-hidden-encounters/v2"
EXPANDED_STAGE_RULES_VERSION = "classic-hidden-encounters/v3"
FINAL_V4_RULES_VERSION = "classic-hidden-encounters/v4"
FINAL_V5_RULES_VERSION = "classic-hidden-encounters/v5"
FINAL_V6_RULES_VERSION = "classic-hidden-encounters/v6"
V7_RULES_VERSION = "classic-hidden-encounters/v7"
V8_RULES_VERSION = "classic-hidden-encounters/v8"
V9_RULES_VERSION = "classic-hidden-encounters/v9"
V10_RULES_VERSION = "classic-hidden-encounters/v10"
V11_RULES_VERSION = "classic-hidden-encounters/v11"
V12_RULES_VERSION = "classic-hidden-encounters/v12"
V13_RULES_VERSION = "classic-hidden-encounters/v13"
V14_RULES_VERSION = "classic-hidden-encounters/v14"
V15_RULES_VERSION = "classic-hidden-encounters/v15"
V16_RULES_VERSION = "classic-hidden-encounters/v16"
V17_RULES_VERSION = "classic-hidden-encounters/v17"
STAGE_RULES_VERSION = V17_RULES_VERSION
_SHARED_BALANCED_STAGE_RULES_VERSIONS = (
    V10_RULES_VERSION, V11_RULES_VERSION, V12_RULES_VERSION, V13_RULES_VERSION, V14_RULES_VERSION,
    V15_RULES_VERSION, V16_RULES_VERSION,
)
BALANCED_STAGE_RULES_VERSIONS = (*_SHARED_BALANCED_STAGE_RULES_VERSIONS, V17_RULES_VERSION)
V8_ROSTER_RULES_VERSIONS = (V8_RULES_VERSION, V9_RULES_VERSION)
V7_LAYOUT_RULES_VERSIONS = (V7_RULES_VERSION, *V8_ROSTER_RULES_VERSIONS)
FINAL_ROSTER_RULES_VERSIONS = (FINAL_V5_RULES_VERSION, FINAL_V6_RULES_VERSION, *V7_LAYOUT_RULES_VERSIONS)
_SHARED_STAGE_RULES_VERSIONS = (
    LEGACY_STAGE_RULES_VERSION, REINFORCED_STAGE_RULES_VERSION, EXPANDED_STAGE_RULES_VERSION, *V7_LAYOUT_RULES_VERSIONS,
    *_SHARED_BALANCED_STAGE_RULES_VERSIONS,
)
V8_NATIVE_ROSTER = frozenset({0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 14, 15,
                              400, 401, 402, 403, 407, 408, 600})


def filter_v8_native_roster(floor: dict) -> dict:
    return {**floor, "enemies": [
        row for row in floor["enemies"] if row.get("native_id") in V8_NATIVE_ROSTER
        and (row.get("form_id") is None or row["form_id"] in V8_NATIVE_ROSTER)
    ]}
STAGE_RULES_VERSIONS = (
    LEGACY_STAGE_RULES_VERSION, REINFORCED_STAGE_RULES_VERSION, EXPANDED_STAGE_RULES_VERSION,
    FINAL_V4_RULES_VERSION, *FINAL_ROSTER_RULES_VERSIONS, *BALANCED_STAGE_RULES_VERSIONS,
)


def rules_version_for_stage(stage: str) -> str:
    return {"classic": CLASSIC_RULES_VERSION, "mid": V16_RULES_VERSION, "final": STAGE_RULES_VERSION}[stage]


def supports_stage_rules_version(stage: str, version: str | None) -> bool:
    return ((stage == "mid" and version in _SHARED_STAGE_RULES_VERSIONS)
            or (stage == "final" and version in STAGE_RULES_VERSIONS))


_ROSTER = {
    "mid": {2: ("VariantA",)},
    "final": {1: ("VariantA",), 2: ("VariantB", "VariantC")},
}
_CARDINAL = ((0, -1), (-1, 0), (1, 0), (0, 1))


def _neighbors(pos: Pos):
    x, y = pos
    return ((x + dx, y + dy) for dx, dy in _CARDINAL)


def _distances(start: Pos, walkable: set[Pos]) -> dict[Pos, int]:
    distances = {start: 0}
    pending = deque([start])
    while pending:
        pos = pending.popleft()
        for neighbor in _neighbors(pos):
            if neighbor in walkable and neighbor not in distances:
                distances[neighbor] = distances[pos] + 1
                pending.append(neighbor)
    return distances


def _room_cells(room: dict):
    return ((x, y) for y in range(room["y"], room["y"] + room["height"])
            for x in range(room["x"], room["x"] + room["width"]))


def _manhattan(first: Pos, second: Pos) -> int:
    return abs(first[0] - second[0]) + abs(first[1] - second[1])


@dataclass(frozen=True)
class MainRoute:
    spawn: Pos
    stairs: Pos
    tiles: dict[Pos, str]
    occupied: set[Pos]
    walkable: set[Pos]
    from_spawn: dict[Pos, int]
    from_stairs: dict[Pos, int]
    normal: set[Pos]
    special: set[Pos]


def main_route(floor: dict) -> MainRoute:
    spawn, stairs = tuple(floor["spawn"]), tuple(floor["stairs"])
    tiles = {(x, y): tile for y, row in enumerate(floor["tiles"]) for x, tile in enumerate(row)}
    opening = floor["native"]["opening"]
    occupied = {pos_of(row) for field in ("enemies", "traps", "shop_stock", "ground_items", "chests", "objects")
                for row in floor[field]}
    occupied.update(pos_of(row) for field in ("active_bombs", "metal_doors") for row in opening.get(field, ()))
    # Ordinary doors and chests can be opened in place. Avoid routing through
    # crates that must be pushed or traps that would force a descent.
    walkable = {pos for pos, tile in tiles.items() if tile in WALKABLE or tile in "+="}
    walkable.difference_update(pos_of(chest) for chest in floor["chests"] if chest.get("container_kind") == "crate")
    walkable.difference_update(pos_of(trap) for trap in floor["traps"] if trap["type"] == "TRAPDOOR")
    normal = {pos for room in floor["rooms"] if room["type"] == "STANDARD" for pos in _room_cells(room)}
    special = {pos for room in floor["rooms"] if room["type"] != "STANDARD" for pos in _room_cells(room)}
    from_spawn = _distances(spawn, walkable)
    if stairs not in from_spawn:
        # Some generated routes need a Basic Shovel cut to skirt a trap or crate.
        walkable.update(pos for pos, tile in tiles.items() if tile == "d" and pos not in special | occupied)
        from_spawn = _distances(spawn, walkable)
    from_stairs = _distances(stairs, walkable)
    if stairs not in from_spawn:
        raise ValueError(f"stage placement: no main route on floor 1-{floor['depth']}")
    return MainRoute(spawn, stairs, tiles, occupied, walkable, from_spawn, from_stairs, normal, special)


def _placement(floor: dict, roster: tuple[str, ...]) -> tuple[tuple[str, Pos], ...]:
    route = main_route(floor)
    spawn, stairs = route.spawn, route.stairs
    tiles, occupied, walkable = route.tiles, route.occupied, route.walkable
    from_spawn, from_stairs = route.from_spawn, route.from_stairs
    route_length = from_spawn[stairs]
    opening = floor["native"]["opening"]
    guard_ids = {enemy["id"] for enemy in floor["enemies"] if enemy.get("is_boss")}
    guard_ids.update(guard for lock in opening.get("exit_locks", ()) for guard in lock.get("guards", ()))
    guards = [pos_of(enemy) for enemy in floor["enemies"] if enemy["id"] in guard_ids]
    optical = native_raycast(spawn, lambda pos: tiles.get(pos) not in WALKABLE, 16)
    candidates = {
        pos for pos in route.normal - route.special - occupied
        if tiles.get(pos) == "." and pos in from_spawn and pos in from_stairs
        and max(abs(pos[0] - spawn[0]), abs(pos[1] - spawn[1])) > 3
        and from_spawn[pos] >= 8 and from_stairs[pos] >= 3
        and all(_manhattan(pos, guard) >= 3 for guard in guards)
        and sum(tiles.get(neighbor) == "." and neighbor not in occupied for neighbor in _neighbors(pos)) >= 2
    }
    chosen = []
    blocked = set()
    for index, kind in enumerate(roster):
        target = max(8, route_length * (index + 1) // (len(roster) + 2))

        def preference(pos: Pos):
            detour = from_spawn[pos] + from_stairs[pos] - route_length
            return (pos in optical, max(0, detour - 8), abs(from_spawn[pos] - target),
                    detour, pos[1], pos[0])

        # Verify the primary route survives all selected occupied cells. At
        # least one approach remains available alongside each encounter.
        for pos in sorted(candidates, key=preference):
            if any(_manhattan(pos, other) < 4 for other in blocked):
                continue
            open_route = _distances(spawn, walkable - blocked - {pos})
            if stairs in open_route and sum(neighbor in open_route for neighbor in _neighbors(pos)) >= 2:
                chosen.append((kind, pos))
                blocked.add(pos)
                break
        else:
            raise ValueError(f"stage placement: no ordinary encounter position on floor 1-{floor['depth']}")
    return tuple(chosen)


def place_encounters(floors: list[dict], stage: str) -> dict[int, tuple[tuple[str, Pos], ...]]:
    by_depth = _ROSTER[stage]
    return {floor["depth"]: _placement(floor, roster)
            for floor in floors if (roster := by_depth.get(floor["depth"]))}
