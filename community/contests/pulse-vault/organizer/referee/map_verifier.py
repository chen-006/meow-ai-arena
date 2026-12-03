"""Independently verify the geometry and contents of a private dungeon."""

from __future__ import annotations

import argparse
from collections import Counter, deque
from heapq import heappop, heappush

from engine.config import (
    AMBUSH_INTERVAL, AMBUSH_START_BEAT, BOUNCE_DIRECTIONS, DEPTH_BEATS, DORMANT_TYPES,
    ENEMY_VARIANTS, MINIBOSS_TYPES, SOFT_BARRIERS, VECTORS, WALKABLE, EnemyState,
    EnemyType, EnemyVariant, ItemKind, Tile,
)
from engine.models import DepthState, Pos, Room

CLOSED_DOORS = {Tile.DOOR_CLOSED, Tile.SPRING_DOOR_CLOSED}
INITIAL_PASSABLE = WALKABLE | CLOSED_DOORS
HARD_WALLS = {Tile.STONE_WALL, Tile.BEDROCK}
MAIN_HOPS = {1: 3, 2: 4, 3: 4}
SECRET_MIN_COINS = {1: 20, 2: 30, 3: 40}
SIDE_MIN_COINS = {1: 12, 2: 18, 3: 20}
SUPPLY_KINDS = {ItemKind.FOOD, ItemKind.BOMB, ItemKind.WEAPON}
# Independent acceptance bounds for room-local arena calibration.
ROOM_COUNTS = {1: (2, 4), 2: (2, 5), 3: (3, 6)}
GUARD_COUNTS = {1: (2, 3), 2: (3, 4), 3: (4, 5)}
NEST_TYPES = {EnemyType.DRIFT_WISP, EnemyType.CADENCE_GUARD, EnemyType.SPLIT_GUARD, EnemyType.ARMORED_SPLIT}


def _valid_boss(kind: EnemyType, variant: EnemyVariant, number: int) -> bool:
    if kind == EnemyType.BEAM_WYRM:
        return variant == (EnemyVariant.BRAWLER if number == 1 else EnemyVariant.STANDARD)
    if kind == EnemyType.CHAOS_WISP_KING and number == 3:
        return False
    return kind in MINIBOSS_TYPES and variant == (EnemyVariant.STANDARD if number == 1 else EnemyVariant.HEAVY)


def _adjacent(pos: Pos) -> tuple[Pos, Pos, Pos, Pos]:
    x, y = pos
    return ((x - 1, y), (x + 1, y), (x, y - 1), (x, y + 1))


def _distance(a: Pos, b: Pos) -> int:
    return abs(a[0] - b[0]) + abs(a[1] - b[1])


def _points(room: Room) -> set[Pos]:
    return {(x, y) for y in range(room.y, room.y + room.height) for x in range(room.x, room.x + room.width)}


def _floor_size(floor: set[Pos]) -> tuple[int, int]:
    xs, ys = zip(*floor)
    return max(xs) - min(xs) + 1, max(ys) - min(ys) + 1


def _component(start: Pos, allowed: set[Pos]) -> set[Pos]:
    if start not in allowed:
        return set()
    found = {start}
    pending = [start]
    while pending:
        for point in _adjacent(pending.pop()):
            if point in allowed and point not in found:
                found.add(point)
                pending.append(point)
    return found


def _components(points: set[Pos]):
    remaining = points.copy()
    while remaining:
        component = _component(min(remaining), remaining)
        remaining.difference_update(component)
        yield component


def _reachable(depth: DepthState, *, allow_dig: bool = True, allow_water: bool = True) -> dict[Pos, int]:
    """Minimum trap-free travel cost, with separate beats for each dig/open and move."""
    traps = {trap.pos for trap in depth.traps}
    chests = {chest.pos for chest in depth.chests}
    permitted = INITIAL_PASSABLE | ({Tile.DIRT_WALL} if allow_dig else set())
    if not allow_water:
        permitted -= {Tile.WATER}
    distances = {depth.spawn: 0}
    queue = [(0, depth.spawn)]
    while queue:
        cost, pos = heappop(queue)
        if cost != distances[pos]:
            continue
        for nxt in _adjacent(pos):
            tile = depth.tile_at(nxt)
            if nxt in traps or tile not in permitted:
                continue
            step_cost = 1 + (tile in SOFT_BARRIERS) + (nxt in chests) + (depth.tile_at(pos) == Tile.WATER)
            if nxt not in distances or cost + step_cost < distances[nxt]:
                distances[nxt] = cost + step_cost
                heappush(queue, (cost + step_cost, nxt))
    return distances


def _wall_gap(first: set[Pos], second: set[Pos]) -> int:
    return min(_distance(a, b) for a in first for b in second) - 1


def _room_coverage(depth: DepthState, rooms: list[set[Pos]], check) -> None:
    """A corridor or a secret across a gap cannot fill it with main-room floor."""
    for axis, (size, label) in enumerate(((depth.width, "columns"), (depth.height, "rows"))):
        covered = sorted({0, size - 1} | {pos[axis] for room in rooms for pos in room})
        for before, after in zip(covered, covered[1:]):
            gap = after - before - 1
            check(gap < 5, f"main-room coverage leaves {gap} consecutive empty {label} ({before + 1}–{after - 1})")


def _connections(depth: DepthState, main: set[Pos], rooms: list[set[Pos]], check) -> tuple[list[set[int]], int]:
    """Derive each edge from the exact physical component outside the room interiors."""
    graph = [set() for room in rooms]
    edge_count = 0
    interior = {pos: index for index, floor in enumerate(rooms) for pos in floor}
    check(all(
        nxt not in interior or interior[nxt] == index
        for pos, index in interior.items() for nxt in _adjacent(pos)
    ), "rooms touch without a door corridor")
    check(all(
        interior.get((x + dx, y + dy), index) == index
        for (x, y), index in interior.items() for dx, dy in ((2, 0), (0, 2))
    ), "main rooms face each other across a one-cell wall gap")
    for hall in _components(main - set(interior)):
        contacts = [(pos, interior[nxt]) for pos in hall for nxt in _adjacent(pos) if nxt in interior]
        degrees = {
            pos: sum(nxt in hall or nxt in interior for nxt in _adjacent(pos))
            for pos in hall
        }
        end_doors = {pos for pos, _ in contacts}
        doors = {pos for pos in hall if depth.tile_at(pos) in CLOSED_DOORS}
        valid = (
            2 <= len(hall) <= 10
            and all(degree == 2 for degree in degrees.values())
            and len(contacts) == 2
            and contacts[0][1] != contacts[1][1]
            and len(end_doors) == 2
            and doors == end_doors
        )
        if not valid:
            check(False, f"invalid short door corridor near {min(hall)}")
            continue
        first, second = (contact[1] for contact in contacts)
        gap = _wall_gap(rooms[first], rooms[second])
        check(2 <= gap <= 4, f"corridor near {min(hall)} connects rooms with a {gap}-cell wall gap (requires 2–4)")
        graph[first].add(second)
        graph[second].add(first)
        edge_count += 1
    return graph, edge_count


def _hops(graph: list[set[int]], start: int, *, omit: int | None = None) -> dict[int, int]:
    distance = {start: 0}
    pending = deque([start])
    while pending:
        node = pending.popleft()
        for neighbor in graph[node]:
            if neighbor != omit and neighbor not in distance:
                distance[neighbor] = distance[node] + 1
                pending.append(neighbor)
    return distance


def _tunnel_is_diggable(depth: DepthState, chamber: set[Pos], main_room_floor: set[Pos]) -> bool:
    """Prove a one- or two-dig connection to a main room's floor."""
    walls = {nxt for pos in chamber for nxt in _adjacent(pos) if depth.tile_at(nxt) == Tile.DIRT_WALL}
    for _ in range(2):
        if any(nxt in main_room_floor for wall in walls for nxt in _adjacent(wall)):
            return True
        walls = {nxt for wall in walls for nxt in _adjacent(wall) if depth.tile_at(nxt) == Tile.DIRT_WALL}
    return False


def _coin_total(depth: DepthState, floor: set[Pos]) -> int:
    return sum(item.amount for item in depth.ground_items if item.kind == ItemKind.COINS and item.pos in floor)


def _loot(depth: DepthState) -> list[tuple[Pos, ItemKind]]:
    return ([(item.pos, item.kind) for item in depth.ground_items]
            + [(chest.pos, chest.drop.kind) for chest in depth.chests])


def _verify_depth(depth: DepthState) -> list[str]:
    errors = []
    number = depth.depth

    def check(passed: bool, message: str):
        if not passed:
            errors.append(f"Depth {number}: {message}")

    check(depth.max_beats == DEPTH_BEATS[number], "wrong beat budget")
    check(30 <= depth.width <= 34 and 26 <= depth.height <= 28, "map must be 30–34 columns by 26–28 rows")
    tiles = {(x, y): tile for y, row in enumerate(depth.tiles) for x, tile in enumerate(row)}
    outer = {pos for pos in tiles if pos[0] in (0, depth.width - 1) or pos[1] in (0, depth.height - 1)}
    check(all(tiles[pos] == Tile.BEDROCK for pos in outer), "map edge must be bedrock")
    fixed_walls = [tile for pos, tile in tiles.items() if pos not in outer and tile not in INITIAL_PASSABLE]
    check(fixed_walls.count(Tile.DIRT_WALL) * 2 > len(fixed_walls), "interior walls must be predominantly dirt")
    check(not any(tile in (Tile.DOOR_OPEN, Tile.SPRING_DOOR_OPEN) for tile in tiles.values()),
          "initial doors must be closed")
    check((depth.ambush_quota, depth.ambush_start_beat, depth.ambush_interval) ==
          (number, AMBUSH_START_BEAT, AMBUSH_INTERVAL), "wrong independent ambush quota or timing")
    check(depth.tile_at(depth.spawn) == Tile.GROUND, "spawn must be on ground")
    check(not any(_distance(enemy.pos, depth.spawn) <= 2 for enemy in depth.enemies),
          "enemy within two steps of spawn")
    check(not any(trap.pos == depth.spawn for trap in depth.traps), "trap at spawn")
    check(not any(_distance(trap.pos, depth.spawn) in (1, 2) for trap in depth.traps),
          "trap within two steps of spawn")
    check(not depth.active_bombs, "active bomb in an initial layout")

    passable = {pos for pos, tile in tiles.items() if tile in INITIAL_PASSABLE}
    main = _component(depth.spawn, passable)
    chambers = list(_components(passable - main))
    rooms = []
    footprints = []
    seen = set()
    for room in depth.rooms:
        area = _points(room)
        check(not seen & area, "room interiors overlap")
        check(bool(area) and area <= tiles.keys() - outer, "room interior extends beyond playable map")
        seen.update(area)
        floor = area & main
        if floor:
            rooms.append(room)
            footprints.append(floor)
            check(4 <= room.width <= 9 and 4 <= room.height <= 9 and len(floor) * 4 >= len(area) * 3,
                  f"invalid main room geometry at {(room.x, room.y)}")
            check(_component(min(floor), floor) == floor, f"disconnected main room at {(room.x, room.y)}")
            check(all(depth.tile_at(pos) in WALKABLE for pos in floor), "door in a room interior")
        else:
            check(area in chambers, f"lighting bounds at {(room.x, room.y)} do not match a secret chamber")

    check(6 <= len(rooms) <= 8, "requires six to eight main rooms")
    floor_sizes = [_floor_size(floor) for floor in footprints]
    check(any(w > h for w, h in floor_sizes)
          and any(w < h for w, h in floor_sizes)
          and any(w == h for w, h in floor_sizes),
          "main rooms must include horizontal, vertical, and square footprints")
    _room_coverage(depth, footprints, check)
    graph, edge_count = _connections(depth, main, footprints, check)
    spawn_indices = [index for index, floor in enumerate(footprints) if depth.spawn in floor]
    check(len(spawn_indices) == 1, "spawn must be in one main room")
    paths = {}
    if len(spawn_indices) == 1:
        start = spawn_indices[0]
        paths = _hops(graph, start)
        check(len(paths) == len(rooms), "main room graph is disconnected")
    if paths and len(paths) == len(rooms):
        cycles = edge_count - len(rooms) + 1
        check(2 <= cycles <= 3, f"requires two to three independent cycles in the main room graph (found {cycles})")

    loot = _loot(depth)
    food_count = sum(kind == ItemKind.FOOD for _, kind in loot)
    bomb_count = sum(kind == ItemKind.BOMB for _, kind in loot)
    weapons = [pos for pos, kind in loot if kind == ItemKind.WEAPON]
    check(food_count <= 1, f"requires zero or one food across ground and chests (found {food_count})")
    check(bomb_count <= 1, f"requires zero or one bomb across ground and chests (found {bomb_count})")
    check(1 <= len(weapons) <= 2, f"requires one or two weapons across ground and chests (found {len(weapons)})")
    if len(spawn_indices) == 1:
        spawn_floor = footprints[start]
        check(not any(chest.pos in spawn_floor for chest in depth.chests), "spawn room contains a chest")
        check(not any(pos in spawn_floor and kind in SUPPLY_KINDS for pos, kind in loot),
              "spawn room contains a weapon, food, or bomb")

    check(2 <= len(chambers) <= 3, "requires two to three sealed secret chambers")
    known_rooms = [_points(room) for room in depth.rooms]
    main_room_floor = set().union(*footprints)
    doors = {pos for pos, tile in tiles.items() if tile in CLOSED_DOORS}
    springs = {pos for pos in doors if tiles[pos] == Tile.SPRING_DOOR_CLOSED}
    check(0 < len(springs) < len(doors), "requires both wooden and spring doors in main corridors")
    water = {pos for pos, tile in tiles.items() if tile == Tile.WATER}
    check(bool(water) and water <= main_room_floor, "requires shallow water inside main rooms")
    puddles = list(_components(water))
    check(1 <= len(puddles) <= 3 and all(len(pool) <= 2 for pool in puddles), "water is not in small puddles")
    check(not any(nxt in water for door in doors for nxt in _adjacent(door)), "water blocks a door approach")

    dry_route = _reachable(depth, allow_dig=False, allow_water=False)
    dry_room_floor = main_room_floor & dry_route.keys()
    worthwhile_secret = False
    for chamber in chambers:
        x0 = min(x for x, _ in chamber)
        y0 = min(y for _, y in chamber)
        w, h = _floor_size(chamber)
        label = f"secret chamber at {(x0, y0)}"
        check(sorted((w, h)) in ([2, 2], [2, 3], [3, 3]) and len(chamber) == w * h,
              f"{label} has invalid size or shape")
        check(chamber in known_rooms, f"{label} lacks room lighting bounds")
        check(all(tiles[pos] == Tile.GROUND for pos in chamber), f"{label} has non-ground terrain")
        check(_tunnel_is_diggable(depth, chamber, dry_room_floor),
              f"{label} has no connection of one or two mud digs to a main room")
        occupants = [enemy for enemy in depth.enemies if enemy.pos in chamber]
        rewards = [pos for pos, _ in loot if pos in chamber]
        count = len(occupants)
        if count > 2:
            kinds = {(enemy.type, enemy.variant) for enemy in occupants}
            check(len(kinds) == 1 and all(kind in NEST_TYPES for kind, _ in kinds)
                  and count + len(rewards) == len(chamber),
                  f"{label} has an invalid dense single-type nest or reward slot")
        elif count == 2:
            check({enemy.type for enemy in occupants} == {EnemyType.STATIC_CORE, EnemyType.AXIS_HOPPER},
                  f"{label} has an invalid themed encounter")
        check(len(rewards) <= 1, f"{label} has more than one reward slot")
        check(not any(trap.pos in chamber for trap in depth.traps), f"{label} contains a public-room trap")
        worthwhile_secret |= (_coin_total(depth, chamber) >= SECRET_MIN_COINS[number]
                                or any(pos in chamber and kind in SUPPLY_KINDS for pos, kind in loot))
    check(worthwhile_secret, "requires a worthwhile optional secret reward")

    distances = _reachable(depth)
    check(doors <= dry_route.keys(), "main corridors lack a connected dry, trap-free route")
    for room in rooms:
        check(any(pos in distances for pos in _points(room)), f"room at {(room.x, room.y)} has no safe route")
    initial_occupancy = [depth.spawn]
    for named, entities in (
        ("trap", depth.traps), ("enemy", depth.enemies), ("chest", depth.chests), ("item", depth.ground_items)
    ):
        check(all(depth.tile_at(entity.pos) == Tile.GROUND for entity in entities), f"{named} is off initial dry ground")
        initial_occupancy.extend(entity.pos for entity in entities)
    occupied = set(initial_occupancy)
    check(len(occupied) == len(initial_occupancy), "initial entity or item positions overlap")
    bounces = Counter()
    for trap in depth.traps:
        if trap.type in BOUNCE_DIRECTIONS:
            bounces[trap.type] += 1
            dx, dy = VECTORS[BOUNCE_DIRECTIONS[trap.type]]
            landing = (trap.x + dx, trap.y + dy)
            check(depth.tile_at(landing) == Tile.GROUND and landing not in occupied,
                  f"bounce at {trap.pos} has no free dry landing in its arrow direction")
    facing = [bounces[kind] for kind in BOUNCE_DIRECTIONS]
    check(max(facing) - min(facing) <= 1, "bounce directions cluster on this depth")
    trap_limits = {1: (0, 0), 2: (4, 6), 3: (10, 14)}
    low, high = trap_limits[number]
    check(low <= len(depth.traps) <= high, "wrong depth trap count")
    for chest in depth.chests:
        check(chest.pos in seen, f"chest {chest.pos} blocks a corridor")
        check(chest.pos in distances, f"chest {chest.pos} has no trap-free basic-dig route")
    for item in depth.ground_items:
        if item.kind == ItemKind.WEAPON:
            check(item.pos in seen, f"weapon {item.pos} lies outside a room")

    bosses = [enemy for enemy in depth.enemies if enemy.is_boss or enemy.type in MINIBOSS_TYPES]
    check(len(bosses) == 1 and bosses[0].is_boss and _valid_boss(bosses[0].type, bosses[0].variant, number),
          "wrong boss roster or variant")
    regular = [enemy for enemy in depth.enemies if not enemy.is_boss]
    check(not any(enemy.type == EnemyType.DUSK_CHASER for enemy in regular), "initial DUSK_CHASER is forbidden")
    check(all(enemy.type not in MINIBOSS_TYPES
              and (enemy.type, enemy.variant) in ENEMY_VARIANTS
              and ENEMY_VARIANTS[enemy.type, enemy.variant].first_depth <= number for enemy in regular),
          "regular enemy type or variant is ineligible for this depth")
    check(all((enemy.type, enemy.variant) in ENEMY_VARIANTS
              and enemy.hp == enemy.max_hp == ENEMY_VARIANTS[enemy.type, enemy.variant].hp for enemy in depth.enemies),
          "wrong initial enemy HP for variant")
    check(all(not (enemy.grabbing or enemy.split or enemy.primed or enemy.phased_out or enemy.in_water)
              and enemy.ai_state == EnemyState.NORMAL and enemy.stun_turns == 0
              and enemy.awake == (enemy.type not in DORMANT_TYPES) for enemy in depth.enemies),
          "pre-triggered enemy state")

    stairs = [pos for pos, tile in tiles.items() if tile in (Tile.STAIRS_LOCKED, Tile.STAIRS_OPEN)]
    check(len(stairs) == 1 and depth.tile_at(stairs[0]) == Tile.STAIRS_LOCKED, "requires one locked stair")
    if len(stairs) == 1:
        cost = distances.get(stairs[0])
        check(cost is not None, "no trap-free basic-dig route to stairs")
        check(stairs[0] in dry_route, "no dry, undug trap-free route to stairs")
        check(cost is not None and cost * 100 <= depth.max_beats * 40,
              "route to stairs exceeds 40% of the beat budget")

    boss_indices = [index for index, floor in enumerate(footprints) if len(bosses) == 1 and bosses[0].pos in floor]
    check(len(boss_indices) == 1, "boss must be inside one main room")
    if len(boss_indices) == 1:
        boss_index = boss_indices[0]
        boss_room = rooms[boss_index]
        boss_floor = footprints[boss_index]
        check(min(floor_sizes[boss_index]) >= 7, "boss room must be at least 7x7")
        check(len(stairs) == 1 and stairs[0] in boss_floor, "stairs must be in the boss room")
        supply = [chest for chest in depth.chests if chest.pos in boss_floor]
        check(len(supply) == 1 and supply[0].drop.kind in (ItemKind.FOOD, ItemKind.BOMB),
              "requires one supply chest in the boss room")
        boss_exterior = {nxt for pos in boss_floor for nxt in _adjacent(pos) if not boss_room.contains(nxt)}
        check(all(depth.tile_at(pos) in HARD_WALLS | CLOSED_DOORS for pos in boss_exterior),
              "boss room perimeter must use hard walls and doorways")
        check(bool(springs & boss_exterior), "exit room requires a spring-door entrance")
        guards = sum(enemy.pos in boss_floor for enemy in regular)
        low, high = GUARD_COUNTS[number]
        check(low <= guards <= high, f"wrong exit-room guard count (found {guards})")
        low, high = ROOM_COUNTS[number]
        for index, floor in enumerate(footprints):
            count = sum(enemy.pos in floor for enemy in regular)
            if index != boss_index and index not in spawn_indices:
                check(low <= count <= high, f"wrong regular enemy count in main room at {min(floor)}")
        check(all(enemy.pos in main_room_floor or any(enemy.pos in chamber for chamber in chambers)
                  for enemy in regular), "regular enemy lies outside a room")
        safe_floor = boss_floor & dry_route.keys()
        if bosses[0].type == EnemyType.RAM_WARDEN:
            check(any(
                depth.tile_at((x + dx, y + dy)) in HARD_WALLS and (x - dx, y - dy) in safe_floor
                for x, y in safe_floor for dx, dy in ((-1, 0), (1, 0), (0, -1), (0, 1))
            ), "warden room lacks a hard collision surface")
        if bosses[0].type == EnemyType.BEAM_WYRM and bosses[0].variant == EnemyVariant.STANDARD:
            clear_rows = {y for x, y in safe_floor if {(x + 1, y), (x + 2, y)} <= safe_floor}
            check(len(clear_rows) >= 3 and any(
                (x, y + 1) in safe_floor and y in clear_rows and y + 1 in clear_rows for x, y in safe_floor
            ), "wyrm room lacks traversable rows for beam dodges")

        if number <= 2:
            ordinary_chests = sum(chest.pos in main and chest.pos not in boss_floor for chest in depth.chests)
            check(1 <= ordinary_chests <= 2, "requires one or two regular chests")

        if len(spawn_indices) == 1:
            hops = paths.get(boss_index)
            check(hops is not None and hops >= MAIN_HOPS[number], "spawn-to-boss door path has too few room hops")
            check(_distance(depth.spawn, bosses[0].pos) >= (16 if number == 1 else 22),
                  "boss is too close to the starting position")
            bypassable = {
                index for index in range(len(rooms))
                if index not in (start, boss_index) and hops is not None
                and _hops(graph, start, omit=index).get(boss_index) == hops
            }
            side_floors = [footprints[index] for index in bypassable]
            side_treasure = any(
                _coin_total(depth, floor) >= SIDE_MIN_COINS[number]
                and any(chest.pos in floor for chest in depth.chests)
                and any(enemy.pos in floor for enemy in regular)
                for floor in side_floors
            )
            check(side_treasure, "requires a guarded, bypassable side room with treasure")
            weapon_floor = set().union(*chambers, *side_floors)
            check(all(pos in weapon_floor for pos in weapons), "weapon must be in a bypassable side room or secret chamber")

    return errors


def verify_dungeon(depths: list[DepthState]) -> list[str]:
    """Return all violations; an empty list indicates the layout passed."""
    if [depth.depth for depth in depths] != [1, 2, 3]:
        return ["requires depths 1, 2, and 3 in order"]
    errors = [error for depth in depths for error in _verify_depth(depth)]
    for earlier, later in zip(depths, depths[1:]):
        before = {enemy.type for enemy in earlier.enemies if enemy.is_boss}
        after = {enemy.type for enemy in later.enemies if enemy.is_boss}
        if before & after:
            errors.append(f"adjacent depths {earlier.depth} and {later.depth} repeat a boss family")
    loot = [entry for depth in depths for entry in _loot(depth)]
    foods = sum(kind == ItemKind.FOOD for _, kind in loot)
    bombs = sum(kind == ItemKind.BOMB for _, kind in loot)
    if foods != 2:
        errors.append(f"dungeon requires exactly two food across ground and chests (found {foods})")
    if not 1 <= bombs <= 2:
        errors.append(f"dungeon requires one or two bombs across ground and chests (found {bombs})")
    return errors


def main() -> None:
    from referee.dungeon_gen import generate_dungeon

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--start", type=int, default=0)
    parser.add_argument("--count", type=int, default=100)
    parser.add_argument("--include-registered", action="store_true",
                        help="also verify the 20 official and 10 reserve seeds")
    args = parser.parse_args()
    if args.count < 1:
        parser.error("--count must be positive")
    failures = []
    for seed in range(args.start, args.start + args.count):
        failures.extend(f"seed {seed}: {error}" for error in verify_dungeon(generate_dungeon(seed)))
    if args.include_registered:
        from referee.evaluator import load_seeds

        for seed in load_seeds(include_reserve=True):
            failures.extend(f"registered seed {seed}: {error}" for error in verify_dungeon(generate_dungeon(seed)))
    if failures:
        raise SystemExit("\n".join(failures))
    print(f"Verified {args.count} layouts from seed {args.start}")
    if args.include_registered:
        print("Verified 20 official and 10 reserve layouts")


if __name__ == "__main__":
    main()
