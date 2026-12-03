"""Private ground encounters for the V6 final."""

from __future__ import annotations

from collections import Counter, defaultdict
from collections.abc import Collection
from random import Random

from engine.models import Pos

from .encounter_final_v4 import RoomPlacement, _ROOM_PRIORITY, _room_territory
from .encounter_placements_v5 import _away_from_entry, final_v5_counts
from .encounter_roster import FINAL_V6_RULES_VERSION, _distances, _manhattan, _neighbors, _room_cells, main_route
from .world import WALKABLE, native_raycast, pos_of


FINAL_V6_PIN_RANGES = {1: (2, 2), 2: (5, 8), 3: (6, 10)}
_MAX_PINS_PER_ROOM = 3
_LAYOUT_ATTEMPTS = 64


def final_v6_counts(depth: int, *, seed: int) -> dict[str, int]:
    """Keep the V5 mobile counts and draw ground pins independently."""
    counts = final_v5_counts(depth, seed=seed)
    counts["VariantA"] = Random(f"{FINAL_V6_RULES_VERSION}:counts:{seed}:{depth}:VariantA").randint(
        *FINAL_V6_PIN_RANGES[depth]
    )
    return counts


def plan_final_v6(floor: dict, *, seed: int, reserved: Collection[Pos] = ()) -> tuple[RoomPlacement, ...]:
    """Place the full V6 draw on filtered ordinary floors with fixed guard cells."""
    return _plan_ground_encounters(floor, seed=seed, counts=final_v6_counts(floor["depth"], seed=seed),
                                   reserved=reserved, rules_version=FINAL_V6_RULES_VERSION)


def _plan_ground_encounters(floor: dict, *, seed: int, counts: dict[str, int],
                            reserved: Collection[Pos], rules_version: str,
                            ordinary_blocks: Collection[Pos] = (),
                            standard_pin_rooms_only: bool = False) -> tuple[RoomPlacement, ...]:
    depth = floor["depth"]
    route = main_route(floor)
    spawn, stairs = route.spawn, route.stairs
    rooms, protected, owner = _room_territory(floor, route)
    room_priority = {room["id"]: _ROOM_PRIORITY[room["type"]] for room in rooms}
    reserved = set(reserved)
    ordinary_blocks = set(ordinary_blocks)
    guards = {pos_of(enemy) for enemy in floor["enemies"] if enemy.get("is_boss")} | reserved
    occupied = route.occupied | guards | ordinary_blocks
    blocked_approaches = guards | ordinary_blocks | {pos_of(row) for row in floor["chests"] + floor["traps"]}
    floor_cells = {
        pos for pos, distance in route.from_spawn.items()
        if route.tiles[pos] == "." and pos not in occupied | protected and _away_from_entry(pos, spawn)
        and distance >= 7 and _manhattan(pos, stairs) >= 2
        and all(_manhattan(pos, guard) >= 2 for guard in guards)
    }
    pins = {pos for pos in floor_cells if _manhattan(pos, spawn) > 4
            and not any(n in protected for n in _neighbors(pos))}
    if standard_pin_rooms_only:
        pins.intersection_update(route.normal - route.special)
    mobile_cells = floor_cells & owner.keys()
    pin_rooms = defaultdict(set)
    for room in rooms:
        for pos in _room_cells(room):
            if pos in pins:
                pin_rooms[pos].add(room["id"])
    approaches = {
        pos: {n for n in _neighbors(pos) if route.tiles.get(n) in WALKABLE and n not in blocked_approaches | protected
              and (pos not in owner or owner.get(n) == owner[pos])}
        for pos in pins | mobile_cells
    }
    edge = {pos for pos in pins if any(route.tiles.get(n) not in (WALKABLE | {"+", "="}) for n in _neighbors(pos))}
    optical = native_raycast(spawn, lambda pos: route.tiles.get(pos) not in WALKABLE, 16)
    pin_order = ("VariantA",) * counts["VariantA"]
    mobiles = tuple(kind for index in range(max(counts["VariantC"], counts["VariantD"]))
                    for kind in ("VariantC", "VariantD") if index < counts[kind])

    def arrange(kinds: tuple[str, ...], attempt: int) -> tuple[RoomPlacement, ...] | None:
        ranked = sorted(approaches)
        namespace = f"{rules_version}:positions:{seed}:{depth}"
        Random(namespace if not attempt else f"{namespace}:{attempt}").shuffle(ranked)
        ranks = {pos: rank for rank, pos in enumerate(ranked)}
        chosen: list[RoomPlacement] = []
        blocked = reserved | ordinary_blocks
        pin_load = Counter()
        mobile_load = Counter()

        def spacing(pos: Pos) -> int:
            return sum(_manhattan(pos, actor.pos) <= 1 for actor in chosen)

        def clearance(pos: Pos) -> int:
            count = len(approaches[pos])
            return count if attempt % 4 >= 2 else -count

        def pin_priority(pos: Pos):
            return (pos not in owner, max((pin_load[room_id] for room_id in pin_rooms[pos]), default=0),
                    pos in optical, pos not in edge, spacing(pos), clearance(pos), ranks[pos])

        def mobile_priority(pos: Pos):
            return (mobile_load[owner[pos]], room_priority[owner[pos]], bool(attempt and pos in edge),
                    spacing(pos), pos in optical, clearance(pos), ranks[pos])

        for kind in kinds:
            is_pin = kind == "VariantA"
            if is_pin:
                candidates = (pos for pos in pins - blocked
                              if all(pin_load[room_id] < _MAX_PINS_PER_ROOM for room_id in pin_rooms[pos]))
                ordered = sorted(candidates, key=pin_priority)
            else:
                ordered = sorted(mobile_cells - blocked, key=mobile_priority)
            for pos in ordered:
                remaining = route.walkable - blocked - {pos}
                reachable = _distances(spawn, remaining)
                if stairs not in reachable or not (approaches[pos] & reachable.keys()):
                    continue
                if any(not (approaches[actor.pos] & reachable.keys()) for actor in chosen):
                    continue
                if len(guards) > 1:
                    guard_reachable = _distances(spawn, remaining - guards)
                    if any(not any(n in guard_reachable for n in _neighbors(guard)) for guard in guards):
                        continue
                blocked.add(pos)
                chosen.append(RoomPlacement(kind, pos, owner.get(pos)))
                if is_pin:
                    pin_load.update(pin_rooms[pos])
                else:
                    mobile_load[owner[pos]] += 1
                break
            else:
                return None
        return tuple(sorted(chosen, key=lambda actor: actor.kind != "VariantA"))

    # An early position can be legal but consume the only approach to a later
    # actor. Alternate which group and which degree of clearance go first.
    if len(pins) >= len(pin_order) and len(mobile_cells) >= len(mobiles):
        for attempt in range(_LAYOUT_ATTEMPTS):
            sequence = pin_order + mobiles if attempt % 2 == 0 else mobiles + pin_order
            if (plan := arrange(sequence, attempt)) is not None:
                return plan
    raise ValueError(f"1-{depth} cannot fit the full ground encounter draw {counts} for seed {seed}")
