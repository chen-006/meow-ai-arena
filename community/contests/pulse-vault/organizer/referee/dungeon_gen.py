"""Generate private three-depth tournament layouts from an integer seed."""

from __future__ import annotations

from collections import Counter
from enum import Enum
from random import Random

from engine.config import (
    BOUNCE_DIRECTIONS, DORMANT_TYPES, VECTORS, Direction, EnemyType, EnemyVariant, ItemKind, Tile, TrapType, Weapon,
)
from engine.models import Chest, DepthState, Enemy, GroundItem, ItemDrop, Pos, Room, Trap
from referee._dungeon_layout import NEIGHBORS, Layout, center, distance as _distance, place_main, points as _points

E = EnemyType
V = EnemyVariant

BOSS_ROSTERS = {
    1: ((E.CHAOS_WISP_KING, V.STANDARD), (E.RAM_WARDEN, V.STANDARD), (E.BEAM_WYRM, V.BRAWLER)),
    2: ((E.CHAOS_WISP_KING, V.HEAVY), (E.RAM_WARDEN, V.HEAVY), (E.BEAM_WYRM, V.STANDARD)),
    3: ((E.RAM_WARDEN, V.HEAVY), (E.BEAM_WYRM, V.STANDARD)),
}

# Calibrated for this arena. A room selects its own encounter size and gets
# independent, weighted draws, with a bias towards its room theme.
REGULAR_WEIGHTS = {
    1: {E.STATIC_CORE: 23, E.AXIS_HOPPER: 21, E.CADENCE_GUARD: 22,
        E.PATROL_HUSK: 16, E.DRIFT_WISP: 16, E.CLING_STALKER: 2},
    2: {E.STATIC_CORE: 11, E.AXIS_HOPPER: 16, E.CADENCE_GUARD: 21,
        E.PATROL_HUSK: 15, E.DRIFT_WISP: 15, E.ORBIT_CUBE: 8,
        E.SPLIT_GUARD: 8, E.SHY_SHADE: 4, E.CLING_STALKER: 2},
    3: {E.STATIC_CORE: 7, E.AXIS_HOPPER: 12, E.CADENCE_GUARD: 18,
        E.PATROL_HUSK: 12, E.DRIFT_WISP: 15, E.ORBIT_CUBE: 9,
        E.SPLIT_GUARD: 12, E.ARMORED_SPLIT: 6, E.SHY_SHADE: 5,
        E.CLING_STALKER: 2, E.PALE_STALKER: 2},
}
ROOM_THEMES = (
    (),
    (E.CADENCE_GUARD, E.SPLIT_GUARD, E.ARMORED_SPLIT),
    (E.DRIFT_WISP, E.PATROL_HUSK),
    (E.STATIC_CORE, E.AXIS_HOPPER, E.ORBIT_CUBE),
)
COMBAT_COUNTS = {1: (2, 2, 3, 3, 4), 2: (2, 3, 3, 4, 5), 3: (3, 3, 4, 5, 6)}
EXIT_COUNTS = {1: (2, 2, 3), 2: (3, 3, 4, 4), 3: (4, 4, 5, 5)}
EXIT_STALKERS = {1: (E.CLING_STALKER, 0.24), 3: (E.PALE_STALKER, 0.34)}
BONE_NESTS = {1: (E.CADENCE_GUARD,), 2: (E.CADENCE_GUARD, E.SPLIT_GUARD),
              3: (E.CADENCE_GUARD, E.SPLIT_GUARD, E.ARMORED_SPLIT)}
RARE_COINS = {1: (25, 37), 2: (37, 51), 3: (49, 67)}
SIDE_COINS = {1: (13, 22), 2: (20, 30), 3: (28, 42)}


class TreasurePolicy(Enum):
    ARENA = "arena"
    PRACTICE = "practice"


def _secret_candidates(tiles: list[list[Tile]], rooms: list[Room], rng: Random) -> list[Room]:
    width, height = len(tiles[0]), len(tiles)
    bounds = {pos for room in rooms for pos in _points(room)}
    main_floor = {(x, y) for x, y in bounds if tiles[y][x] == Tile.GROUND}
    candidates = []
    for w, h in ((2, 2), (2, 3), (3, 2), (3, 3)):
        for y in range(1, height - h):
            for x in range(1, width - w):
                room = Room(x, y, w, h)
                if any((px, py) in bounds or tiles[py][px] != Tile.DIRT_WALL for px, py in _points(room)):
                    continue
                faces = [(px, py, dx, dy) for px, py in _points(room) for dx, dy in NEIGHBORS
                         if not room.contains((px + dx, py + dy))]
                if any(tiles[py + dy][px + dx] not in (Tile.DIRT_WALL, Tile.BEDROCK)
                       for px, py, dx, dy in faces):
                    continue
                if any(
                    tiles[py + dy][px + dx] == Tile.DIRT_WALL
                    and ((px + 2 * dx, py + 2 * dy) in main_floor or (
                        (px + 3 * dx, py + 3 * dy) in main_floor
                        and tiles[py + 2 * dy][px + 2 * dx] == Tile.DIRT_WALL
                    ))
                    for px, py, dx, dy in faces
                ):
                    candidates.append(room)
    rng.shuffle(candidates)
    return candidates


def _equipment(rng: Random, depth: int, *, secret: bool = False) -> ItemDrop:
    heavy_chance = {1: 0.68, 2: 0.82, 3: 0.74}[depth]
    weapon = Weapon.HEAVY_BLADE if not secret and rng.random() < heavy_chance else rng.choice(
        (Weapon.PIKE, Weapon.LANCE, Weapon.CLEAVER, Weapon.HEAVY_BLADE)
    )
    return ItemDrop(ItemKind.WEAPON, weapon=weapon)


def _carve(layout: Layout, width: int, height: int, rng: Random):
    rooms, boss = layout.rooms, layout.spine[-1]
    tiles = [[Tile.BEDROCK if x in (0, width - 1) or y in (0, height - 1) else Tile.DIRT_WALL
              for x in range(width)] for y in range(height)]
    for room in rooms:
        for x, y in _points(room):
            if (x, y) not in layout.cut:
                tiles[y][x] = Tile.GROUND

    boss_room = rooms[boss]
    openings = []
    boss_routes = [route for edge, route in layout.corridors if boss in (edge.first, edge.second)]
    exit_spring = rng.choice(boss_routes)
    spring_additions = rng.sample(
        [route for _, route in layout.corridors if route != exit_spring], rng.randint(1, 2),
    )
    for edge, route in layout.corridors:
        for x, y in route.cells[1:-1]:
            tiles[y][x] = Tile.GROUND
        ends = (route.cells[0], route.cells[-1])
        spring_at = None
        if route == exit_spring:
            spring_at = ends[0] if boss == edge.first else ends[1]
        elif route in spring_additions:
            spring_at = rng.choice(ends)
        for x, y in ends:
            tiles[y][x] = Tile.SPRING_DOOR_CLOSED if (x, y) == spring_at else Tile.DOOR_CLOSED
        if boss in (edge.first, edge.second):
            openings.append(route.cells[0] if boss == edge.first else route.cells[-1])
    for y in range(boss_room.y - 1, boss_room.y + boss_room.height + 1):
        for x in range(boss_room.x - 1, boss_room.x + boss_room.width + 1):
            if boss_room.perimeter_contains((x, y)) and tiles[y][x] == Tile.DIRT_WALL:
                tiles[y][x] = Tile.STONE_WALL
    cx, cy = center(boss_room)
    for x, y in rng.sample([(cx - 1, cy - 1), (cx + 1, cy + 1)], rng.randint(1, 2)):
        tiles[y][x] = Tile.BEDROCK
    for index, room in enumerate(rooms):
        if index not in (layout.spine[0], boss) and rng.random() < 0.24:
            cx, cy = center(room)
            tiles[cy - 1][cx - 1] = Tile.STONE_WALL

    secret_count = rng.randint(2, 3)
    candidates = _secret_candidates(tiles, rooms, rng)
    secrets = []
    for candidate in candidates:
        if any(room.perimeter_contains(pos) or room.contains(pos) for room in secrets for pos in _points(candidate)):
            continue
        secrets.append(candidate)
        if len(secrets) == secret_count:
            break
    if len(secrets) < 2:
        return None
    for room in secrets:
        for x, y in _points(room):
            tiles[y][x] = Tile.GROUND
    return tiles, openings, secrets


def _regular_variant(rng: Random, depth: int, kind: EnemyType) -> EnemyVariant:
    if kind == E.DRIFT_WISP and depth >= 2 and rng.random() < (0.20 if depth == 2 else 0.34):
        return V.RAPID
    return V.STANDARD


def _generate_depth(rng: Random, seed: int, depth: int, boss_type: EnemyType, boss_variant: EnemyVariant,
                    boss_supply: ItemKind, secret_bomb: bool, treasure: TreasurePolicy) -> DepthState:
    failures = Counter()
    for _ in range(320):
        width, height = rng.randint(30, 34), rng.randint(26, 28)
        count = rng.choice((6, 7, 7, 8))
        layout = place_main(rng, width, height, count, depth, failures)
        if layout is None:
            continue
        carved = _carve(layout, width, height, rng)
        if carved is None:
            failures["secret chambers"] += 1
            continue
        level = _populate_depth(rng, depth, layout, *carved, boss_type, boss_variant, boss_supply, secret_bomb,
                                treasure)
        if level is not None:
            return level
        failures["safe terrain placement"] += 1
    raise RuntimeError(f"seed {seed}, depth {depth}: could not generate dungeon after 320 attempts ({dict(failures)})")


def _dry_routes_survive(tiles: list[list[Tile]], spawn: Pos, destinations: set[Pos], traps: list[Trap]) -> bool:
    dry = {Tile.GROUND, Tile.STAIRS_LOCKED, Tile.DOOR_CLOSED, Tile.SPRING_DOOR_CLOSED}
    forbidden = {trap.pos for trap in traps}
    reached = {spawn}
    pending = [spawn]
    while pending:
        x, y = pending.pop()
        for dx, dy in NEIGHBORS:
            pos = x + dx, y + dy
            if pos not in reached and pos not in forbidden and tiles[pos[1]][pos[0]] in dry:
                reached.add(pos)
                pending.append(pos)
    return destinations <= reached


def _populate_depth(rng: Random, depth: int, layout: Layout, tiles: list[list[Tile]],
                    openings: list[Pos], secrets: list[Room], boss_type: EnemyType, boss_variant: EnemyVariant,
                    boss_supply: ItemKind, secret_bomb: bool, treasure: TreasurePolicy) -> DepthState | None:
    rooms, spine, side = layout.rooms, layout.spine, layout.side
    start, boss = spine[0], spine[-1]
    boss_room = rooms[boss]
    spawn_room = rooms[start]
    spawn = center(spawn_room)
    occupied = {spawn}
    chests = []
    enemies = []
    traps = []
    items = []
    doorways = {pos for _, route in layout.corridors for pos in (route.cells[0], route.cells[-1])}
    near_door = doorways | {(x + dx, y + dy) for x, y in doorways for dx, dy in NEIGHBORS}
    combat_slots = [slot for slot in range(len(rooms)) if slot not in (start, boss)]

    def free_ground(room: Room, *, min_spawn_distance: int = 3) -> list[Pos]:
        return [
            pos for pos in _points(room)
            if pos not in occupied and tiles[pos[1]][pos[0]] == Tile.GROUND
            and _distance(pos, spawn) >= min_spawn_distance
        ]

    def interior(room: Room, pos: Pos) -> bool:
        return (room.x < pos[0] < room.x + room.width - 1
                and room.y < pos[1] < room.y + room.height - 1)

    def place(room: Room, *, far_from: list[Pos] | None = None, min_spawn_distance: int = 3) -> Pos:
        candidates = free_ground(room, min_spawn_distance=min_spawn_distance)
        if far_from:
            candidates.sort(key=lambda pos: -min(_distance(pos, opening) for opening in far_from))
            candidates = candidates[:max(1, len(candidates) // 4)]
        pos = rng.choice(candidates)
        occupied.add(pos)
        return pos

    def add_enemy(room: Room, kind: EnemyType, variant: EnemyVariant = V.STANDARD,
                  *, far_from: list[Pos] | None = None, min_spawn_distance: int = 3) -> None:
        pos = place(room, far_from=far_from, min_spawn_distance=min_spawn_distance)
        enemy = Enemy(*pos, len(enemies) + 1, kind, variant=variant, awake=kind not in DORMANT_TYPES)
        if kind == E.AXIS_HOPPER:
            enemy.state_phase = rng.choice((Direction.UP, Direction.DOWN))
        elif kind == E.PATROL_HUSK:
            enemy.patrol_dir = rng.choice(tuple(Direction))
        elif kind == E.ORBIT_CUBE:
            enemy.state_phase = rng.randrange(4)
        enemies.append(enemy)

    stairs = place(boss_room, far_from=openings)
    tiles[stairs[1]][stairs[0]] = Tile.STAIRS_LOCKED
    add_enemy(boss_room, boss_type, boss_variant, far_from=openings, min_spawn_distance=16 if depth == 1 else 22)
    chests.append(Chest(*place(boss_room), ItemDrop(boss_supply)))
    chests.append(Chest(*place(rooms[side]), _equipment(rng, depth)))

    def room_encounter(room: Room, count: int, theme: tuple[EnemyType, ...]) -> None:
        pool = REGULAR_WEIGHTS[depth]
        weights = [2 * weight if kind in theme else weight for kind, weight in pool.items()]
        for kind in rng.choices(tuple(pool), weights=weights, k=count):
            add_enemy(room, kind, _regular_variant(rng, depth, kind))

    guard_count = rng.choice(EXIT_COUNTS[depth])
    if depth in EXIT_STALKERS:
        stalker, chance = EXIT_STALKERS[depth]
        if rng.random() < chance:
            add_enemy(boss_room, stalker)
            guard_count -= 1
    room_encounter(boss_room, guard_count, ROOM_THEMES[1])
    for slot in combat_slots:
        room_encounter(rooms[slot], rng.choice(COMBAT_COUNTS[depth]), rng.choice(ROOM_THEMES))

    def cache(room: Room, drop: ItemDrop) -> None:
        if rng.random() < 0.22:
            kind = rng.choice((E.STATIC_CORE, E.CADENCE_GUARD))
            add_enemy(room, kind, min_spawn_distance=0)
        pos = place(room, min_spawn_distance=0)
        if drop.kind != ItemKind.COINS and rng.randrange(2):
            chests.append(Chest(*pos, drop))
        else:
            items.append(GroundItem.from_drop(pos, drop))

    def coins() -> ItemDrop:
        return ItemDrop(ItemKind.COINS, amount=rng.randint(*RARE_COINS[depth]))

    arena_treasure = treasure == TreasurePolicy.ARENA
    supply_secret = rng.choice(secrets)
    if secret_bomb:
        drop = ItemDrop(ItemKind.BOMB)
    elif not arena_treasure or rng.random() < 0.55:
        drop = _equipment(rng, depth, secret=True)
    else:
        drop = coins()
    cache(supply_secret, drop)
    for room in secrets:
        if room == supply_secret:
            continue
        style = rng.choices(("nest", "cache", "theme"), weights=(75, 19, 6))[0]
        if style == "cache":
            if arena_treasure:
                cache(room, coins())
        elif style == "theme":
            add_enemy(room, E.STATIC_CORE, min_spawn_distance=0)
            add_enemy(room, E.AXIS_HOPPER, min_spawn_distance=0)
            if arena_treasure:
                items.append(GroundItem.from_drop(place(room, min_spawn_distance=0), coins()))
        else:
            kind = rng.choice((E.DRIFT_WISP, rng.choice(BONE_NESTS[depth])))
            variant = _regular_variant(rng, depth, kind)
            reward = arena_treasure and rng.random() < 0.61
            for _ in range(room.width * room.height - (reward or not arena_treasure)):
                add_enemy(room, kind, variant, min_spawn_distance=0)
            if reward:
                items.append(GroundItem.from_drop(place(room, min_spawn_distance=0), coins()))

    if arena_treasure:
        for slot, room in enumerate(rooms):
            if slot != start:
                amount = rng.randint(*SIDE_COINS[depth]) if slot == side else rng.randint(2, 5) + depth
                items.append(GroundItem(*place(room), ItemKind.COINS, amount=amount))
        if depth == 3:
            items.append(GroundItem(*place(rooms[side]), ItemKind.COINS, amount=rng.randint(11, 18)))

    # Keep the previous number of hazards and the per-slot one-in-six chances
    # for each fixed hazard. Shuffle arrows independently of those rolls.
    count = rng.randint(4, 6) if depth == 2 else rng.randint(10, 14) if depth == 3 else 0
    hazard_rooms = [rooms[slot] for slot in combat_slots] + [boss_room]
    landing_cells = set()
    direction_bag = []
    for index in range(count):
        offset = index % len(hazard_rooms)
        ordered_rooms = hazard_rooms[offset:] + hazard_rooms[:offset]
        roll = rng.randrange(6)
        choices = [
            [pos for pos in free_ground(room)
             if interior(room, pos) and pos not in near_door and pos not in landing_cells]
            for room in ordered_rooms
        ]
        if not any(choices):
            return None
        if roll < 2:
            pos = rng.choice(next(group for group in choices if group))
            trap = (TrapType.SPIKE, TrapType.BOMB_TRAP)[roll]
        else:
            if not direction_bag:
                direction_bag.extend(BOUNCE_DIRECTIONS)
                rng.shuffle(direction_bag)
            for trap in direction_bag:
                dx, dy = VECTORS[BOUNCE_DIRECTIONS[trap]]
                valid = [
                    [pos for pos in group
                     if tiles[pos[1] + dy][pos[0] + dx] == Tile.GROUND
                     and (pos[0] + dx, pos[1] + dy) not in occupied]
                    for group in choices
                ]
                if any(valid):
                    break
            else:
                return None
            direction_bag.remove(trap)
            pos = rng.choice(next(group for group in valid if group))
            landing_cells.add((pos[0] + dx, pos[1] + dy))
        occupied.add(pos)
        traps.append(Trap(*pos, trap))

    wet_limit = rng.randint(1, 3)
    puddles = 0
    for slot in rng.sample(combat_slots, len(combat_slots)):
        room = rooms[slot]
        candidates = [pos for pos in free_ground(room)
                      if interior(room, pos) and pos not in near_door and pos not in landing_cells]
        if not candidates:
            continue
        first = rng.choice(candidates)
        tiles[first[1]][first[0]] = Tile.WATER
        neighbors = [pos for pos in candidates if _distance(first, pos) == 1]
        if neighbors and rng.random() < 0.44:
            x, y = rng.choice(neighbors)
            tiles[y][x] = Tile.WATER
        puddles += 1
        if puddles == wet_limit:
            break
    if not puddles or not _dry_routes_survive(tiles, spawn, doorways | {stairs}, traps):
        return None

    return DepthState(depth, tiles, spawn, rooms=[*rooms, *secrets], traps=traps,
                      chests=chests, ground_items=items, enemies=enemies, ambush_quota=depth if arena_treasure else 0)


def generate_dungeon(seed: int, *, treasure: TreasurePolicy = TreasurePolicy.ARENA) -> list[DepthState]:
    """Return fresh engine states with independent layout and combat RNGs."""
    if type(seed) is not int:
        raise TypeError("seed must be an integer")
    rng = Random(seed)
    bomb_depth = rng.choice(tuple(BOSS_ROSTERS))
    extra_bomb = rng.choice([None, *(depth for depth in BOSS_ROSTERS if depth != bomb_depth)])
    dungeon = []
    previous_boss = None
    for depth, roster in BOSS_ROSTERS.items():
        boss, variant = rng.choice([pair for pair in roster if pair[0] != previous_boss])
        supply = ItemKind.BOMB if depth == bomb_depth else ItemKind.FOOD
        level = _generate_depth(rng, seed, depth, boss, variant, supply, depth == extra_bomb, treasure)
        dungeon.append(level)
        previous_boss = boss
    return dungeon
