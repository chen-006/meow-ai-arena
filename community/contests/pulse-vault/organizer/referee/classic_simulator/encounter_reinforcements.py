"""Private reinforcements for the second staged Arena ruleset."""

from __future__ import annotations

from collections import Counter
from random import Random

from engine.models import Pos, advance

from .encounter_roster import MainRoute, _distances, _manhattan, _neighbors, _room_cells, main_route
from .enemy_behavior import BATS, DEFINITIONS, SLIME_ROUTES
from .world import WALKABLE, native_raycast, pos_of


_MIN_ORDINARY_ADDITIONS = {2: 4, 3: 6}
ENCOUNTER_COUNTS = {
    "mid": {2: {"VariantA": 2}, 3: {"VariantA": 2}},
    "final": {1: {"VariantA": 2}, 2: {"VariantA": 2, "VariantC": 2, "VariantD": 2},
              3: {"VariantA": 2, "VariantC": 2, "VariantD": 3}},
}
_ORDINARY = frozenset(range(14)) | {102, 105, 204}
_GUARD_NAMES = {401: "BatMiniboss2", 403: "Dragon2", 408: "Minotaur2"}
_OTHER_HEAVY_GUARDS = {403: (401, 408), 408: (401, 403)}


def _approaches(pos: Pos, route: MainRoute, reachable: dict[Pos, int]) -> int:
    return sum(p in reachable and p not in route.occupied and route.tiles[p] in WALKABLE
               for p in _neighbors(pos))


def _additional_guard(floor: dict, route: MainRoute) -> tuple[dict, Pos]:
    original, = [enemy for enemy in floor["enemies"] if enemy.get("is_boss")]
    origin = pos_of(original)
    for room in floor["rooms"]:
        cells = set(_room_cells(room))
        if room["type"] == "EXIT" and origin in cells and route.stairs in cells:
            break
    else:
        raise ValueError("1-3 needs an original guardian in the exit room")

    candidates = []
    original_path = _distances(route.spawn, route.walkable - {origin})
    original_approaches = sum(p in original_path for p in _neighbors(origin))
    for pos in cells - route.occupied:
        spacing = _manhattan(origin, pos)
        if route.tiles.get(pos) != "." or spacing < 3 or pos not in route.from_spawn:
            continue
        if route.stairs not in _distances(route.spawn, route.walkable - {pos}):
            continue
        # The original guard often starts on the stairs. Preserve the ability
        # to approach it while both occupied cells remain blocked.
        reachable = _distances(route.spawn, route.walkable - {pos, origin})
        approaches = sum(p in reachable for p in _neighbors(pos))
        preserved = sum(p in reachable for p in _neighbors(origin))
        if not approaches or not preserved:
            continue
        open_approaches = _approaches(pos, route, reachable)
        aligned = pos[0] == origin[0] or pos[1] == origin[1]
        score = (preserved < min(2, original_approaches), approaches < 2, open_approaches == 0,
                 aligned, abs(spacing - 4), -open_approaches, -approaches, pos[1], pos[0])
        candidates.append((score, pos))
    if not candidates:
        raise ValueError("1-3 exit room has no second guard location without blocking the approach")
    return original, min(candidates)[1]


def _ordinary_positions(floor: dict, route: MainRoute, blocked: set[Pos], count: int,
                        guard_positions: tuple[Pos, ...], *, shadow_first: int = 0) -> list[Pos]:
    # Count room load separately from terrain so additions stay spread across
    # ordinary rooms even when a map starts with an uneven native roster.
    room_at = {pos: room["id"] for room in floor["rooms"] if room["type"] == "STANDARD"
               for pos in _room_cells(room)}
    existing = Counter(room_at.get(pos_of(enemy)) for enemy in floor["enemies"] if not enemy.get("npc"))
    added = Counter(room_at.get(pos) for pos in blocked)
    candidates = {pos for pos in route.normal - route.special - route.occupied
                  if route.tiles.get(pos) == "." and pos in route.from_spawn and pos in route.from_stairs
                  and route.from_spawn[pos] >= 8 and route.from_stairs[pos] >= 3
                  and max(abs(pos[0] - route.spawn[0]), abs(pos[1] - route.spawn[1])) > 3
                  and all(_manhattan(pos, guard) >= 3 for guard in guard_positions)
                  and _approaches(pos, route, route.from_spawn)}
    optical = native_raycast(route.spawn, lambda pos: route.tiles.get(pos) not in WALKABLE, 16) if shadow_first else set()
    positions = []
    while len(positions) < count:
        def preference(pos: Pos):
            room = room_at[pos]
            detour = route.from_spawn[pos] + route.from_stairs[pos] - route.from_spawn[route.stairs]
            nearby = sum(_manhattan(pos, p) <= 2 for p in route.occupied)
            close = any(_manhattan(pos, other) < 3 for other in blocked)
            tight = _approaches(pos, route, route.from_spawn) < 2
            exposed_shadow = len(positions) < shadow_first and pos in optical
            return (exposed_shadow, close, tight, added[room], max(0, detour - 8), nearby, existing[room],
                    detour, pos[1], pos[0])

        for pos in sorted(candidates - blocked, key=preference):
            if any(_manhattan(pos, other) < 2 for other in blocked):
                continue
            reachable = _distances(route.spawn, route.walkable - (blocked - {route.stairs}) - {pos})
            if route.stairs not in reachable or not _approaches(pos, route, reachable):
                continue
            positions.append(pos)
            blocked.add(pos)
            added[room_at[pos]] += 1
            break
        else:
            raise ValueError(f"1-{floor['depth']} cannot fit {count} dispersed ordinary reinforcements")
    return positions


def _normal_templates(floor: dict, route: MainRoute, rng: Random) -> list[dict]:
    templates = {}
    for enemy in floor["enemies"]:
        pos = pos_of(enemy)
        if (enemy["native_id"] in _ORDINARY and not enemy.get("npc") and not enemy.get("is_boss")
                and not enemy.get("hidden") and pos in route.normal - route.special
                and pos in route.from_spawn):
            templates.setdefault(enemy["native_id"], enemy)
    if not templates:
        raise ValueError(f"1-{floor['depth']} lacks regular enemies for reinforcements")
    rows = [templates[key] for key in sorted(templates)]
    rng.shuffle(rows)
    return rows


def _slime_start(route: MainRoute, pos: Pos, pattern, rng: Random) -> int:
    for start in range(len(pattern)):
        step = pos
        for offset in range(len(pattern) - 1):
            step = advance(step, pattern[(start + offset) % len(pattern)])
            if route.tiles.get(step) not in WALKABLE:
                break
        else:
            return start
    return rng.randrange(len(pattern))


def _actor(native_id: int, native_type: str, pos: Pos, enemy_id: int, rng: Random, *,
           awake: bool, facing: int, guard: bool = False) -> dict:
    definition = DEFINITIONS[native_id]
    row = {"id": enemy_id, "x": pos[0], "y": pos[1], "native_id": native_id, "native_type": native_type,
           "hp": definition.hp, "max_hp": definition.hp, "base_gold": definition.gold,
           "is_boss": guard, "awake": awake, "beat_delay": 0, "facing": facing}
    if native_id in BATS or native_id == 403:
        row["random_state"] = [rng.randrange(1, 1 << 24) for _ in range(3)]
    return row


def expand_encounters(floors: list[dict], stage: str, anchors: dict[int, tuple]) -> dict[int, tuple]:
    placements = {}
    for floor in floors:
        depth = floor["depth"]
        if not (counts := ENCOUNTER_COUNTS[stage].get(depth)):
            continue
        initial = tuple((kind, pos) for kind, pos in anchors.get(depth, ()) if kind in counts)
        taken = Counter(kind for kind, _ in initial)
        missing = [kind for kind, count in counts.items() for _ in range(count - taken[kind])]
        occupied = {pos for _, pos in initial}
        route = main_route(floor)
        guards = [pos_of(enemy) for enemy in floor["enemies"] if enemy.get("is_boss")]
        if depth == 3:
            _, guard = _additional_guard(floor, route)
            guards.append(guard)
            occupied.update(guards)
        positions = _ordinary_positions(floor, route, occupied, len(missing), tuple(guards),
                                        shadow_first=missing.count("VariantA"))
        placements[depth] = initial + tuple(zip(missing, positions))
    return placements


def add_reinforcements(floor: dict, baseline: dict, *, seed: int,
                       reserved: set[Pos], next_id: int,
                       fixed_guard_placement: tuple[dict, Pos] | None = None) -> dict:
    depth = baseline["depth"]
    if depth not in _MIN_ORDINARY_ADDITIONS:
        return floor
    count = max(0, _MIN_ORDINARY_ADDITIONS[depth] - len(reserved))

    route = main_route(baseline)
    rng = Random(f"classic-encounters-v2:{seed}:{depth}")
    new_guard = None
    blocked = reserved.copy()
    guard_positions = ()
    if depth == 3:
        if fixed_guard_placement is None:
            original, guard_pos = _additional_guard(baseline, route)
            guard_type = rng.choice(_OTHER_HEAVY_GUARDS[original["native_id"]])
        else:
            original, guard_pos = fixed_guard_placement
            try:
                guard_type = {403: 408, 408: 403}[original["native_id"]]
            except KeyError:
                raise ValueError("final floor 1-3 needs a captured Red Dragon or Dark Minotaur") from None
        new_guard = _actor(guard_type, _GUARD_NAMES[guard_type], guard_pos, next_id + count, rng,
                           awake=False, facing=3, guard=True)
        blocked.update((pos_of(original), guard_pos))
        guard_positions = (pos_of(original), guard_pos)
    else:
        guard_positions = tuple(pos_of(enemy) for enemy in baseline["enemies"] if enemy.get("is_boss"))

    positions = _ordinary_positions(baseline, route, blocked, count, guard_positions) if count else ()
    templates = _normal_templates(baseline, route, rng) if positions else ()
    actors = []
    for index, pos in enumerate(positions):
        template = templates[index % len(templates)]
        native_id = template["native_id"]
        row = _actor(native_id, template["native_type"], pos, next_id + index, rng,
                     awake=bool(template.get("awake")), facing=template.get("facing") or 3)
        if pattern := SLIME_ROUTES.get(native_id):
            row["path_index"] = _slime_start(route, pos, pattern, rng)
        actors.append(row)
    if new_guard is None:
        return {**floor, "enemies": [*floor["enemies"], *actors]}

    native = floor["native"]
    opening = native["opening"]
    remaining_locks = [lock for lock in opening.get("exit_locks", ()) if tuple(lock["pos"]) != route.stairs]
    locks = [*remaining_locks, {"pos": list(route.stairs), "guards": [original["id"], new_guard["id"]]}]
    return {**floor, "enemies": [*floor["enemies"], *actors, new_guard],
            "native": {**native, "opening": {**opening, "exit_locks": locks}}}
