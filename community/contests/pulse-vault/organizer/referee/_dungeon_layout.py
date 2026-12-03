"""Place main rooms and route their short door corridors."""

from __future__ import annotations

from collections import Counter, deque
from dataclasses import dataclass
from itertools import combinations
from random import Random

from engine.models import Pos, Room

NEIGHBORS = ((0, -1), (0, 1), (-1, 0), (1, 0))
MAX_HALL = 10


def points(room: Room) -> list[Pos]:
    return [(x, y) for y in range(room.y, room.y + room.height) for x in range(room.x, room.x + room.width)]


def distance(first: Pos, second: Pos) -> int:
    return abs(first[0] - second[0]) + abs(first[1] - second[1])


def adjacent(pos: Pos):
    x, y = pos
    return ((x, y - 1), (x, y + 1), (x - 1, y), (x + 1, y))


def center(room: Room) -> Pos:
    return (room.x + room.width // 2, room.y + room.height // 2)


def _gap(a: Room, b: Room) -> int:
    dx = max(0, a.x - b.x - b.width + 1, b.x - a.x - a.width + 1)
    dy = max(0, a.y - b.y - b.height + 1, b.y - a.y - a.height + 1)
    return dx + dy - 1


def _pack(rng: Random, width: int, height: int, count: int) -> list[Room] | None:
    sizes = [(rng.randint(7, 9), rng.randint(5, 6)), (rng.randint(5, 6), rng.randint(7, 9))]
    square = rng.randint(7, 8)
    sizes += [(square, square), (rng.randint(7, 8), rng.randint(7, 8))]
    sizes += [(rng.randint(5, 8), rng.randint(5, 8)) for _ in range(count - len(sizes))]
    rng.shuffle(sizes)
    rooms = []
    for w, h in sizes:
        chosen = []
        for _ in range(120):
            candidate = Room(rng.randint(1, width - w - 1), rng.randint(1, height - h - 1), w, h)
            gaps = [_gap(candidate, room) for room in rooms]
            if not gaps or min(gaps) >= 2 and min(gaps) <= 4:
                chosen.append(candidate)
                if len(chosen) == 5:
                    break
        if not chosen:
            return None
        rooms.append(rng.choice(chosen))
    # Sparse corner cuts and interior pillars preserve these axis projections.
    for covered, limit in (
        ({x for room in rooms for x in range(room.x, room.x + room.width)}, width),
        ({y for room in rooms for y in range(room.y, room.y + room.height)}, height),
    ):
        framed = [0, *sorted(covered), limit - 1]
        if any(b - a > 5 for a, b in zip(framed, framed[1:])):
            return None
    return rooms


def _corners(room: Room) -> tuple[Pos, ...]:
    return ((room.x, room.y), (room.x + room.width - 1, room.y),
            (room.x, room.y + room.height - 1), (room.x + room.width - 1, room.y + room.height - 1))


def _cuts(rooms: list[Room], rng: Random) -> set[Pos]:
    chosen = [room for room in rooms if rng.random() < 0.46] or [rng.choice(rooms)]
    return {pos for room in chosen for pos in rng.sample(_corners(room), rng.randint(1, 3))}


@dataclass(frozen=True)
class Route:
    cells: tuple[Pos, ...]
    buffer: frozenset[Pos]
    bent: bool


@dataclass(frozen=True)
class Edge:
    first: int
    second: int
    routes: tuple[Route, ...]

    @property
    def weight(self) -> int:
        return len(self.routes[0].cells)


def _near_pairs(rooms: list[Room], floor: list[set[Pos]]) -> set[tuple[int, int]]:
    return {(a, b) for a, b in combinations(range(len(rooms)), 2)
            if 2 <= _gap(rooms[a], rooms[b]) <= 4
            and any(distance(first, second) <= 5 for first in floor[a] for second in floor[b])}


def _route_candidates(rooms: list[Room], cut: set[Pos], width: int, height: int, rng: Random) -> list[Edge]:
    floors = [set(points(room)) - cut for room in rooms]
    pairs = _near_pairs(rooms, floors)
    if len(pairs) < len(rooms) + 1:
        return []
    occupied = set().union(*(points(room) for room in rooms))
    contacts = {}
    doors = [[] for room in rooms]
    for index, floor in enumerate(floors):
        for x, y in sorted(floor):
            for dx, dy in NEIGHBORS:
                pos = (x + dx, y + dy)
                if pos not in occupied and 0 < pos[0] < width - 1 and 0 < pos[1] < height - 1:
                    contacts.setdefault(pos, []).append(index)
                    doors[index].append((pos, (dx, dy)))
    needles = {}
    for first, start_doors in enumerate(doors):
        targets = {b for a, b in pairs if a == first}
        if not targets:
            continue
        for start, heading in start_doors:
            if len(contacts[start]) != 1:
                continue

            def walk(path: tuple[Pos, ...], heading: Pos, turns: int) -> None:
                x, y = path[-1]
                dx, dy = heading
                directions = (heading, (-dy, dx), (dy, -dx)) if turns < 2 and len(path) > 1 else (heading,)
                for move in directions:
                    nx, ny = x + move[0], y + move[1]
                    nxt = (nx, ny)
                    if not (0 < nx < width - 1 and 0 < ny < height - 1) or nxt in occupied:
                        continue
                    if nxt in path or any(distance(nxt, pos) == 1 for pos in path[:-1]):
                        continue
                    new_turns = turns + (move != heading)
                    hits = contacts.get(nxt, ())
                    if hits:
                        if len(hits) == 1 and hits[0] in targets:
                            cells = (*path, nxt)
                            buffer = frozenset(pos for cell in cells for pos in adjacent(cell))
                            needles.setdefault((first, hits[0]), []).append(Route(cells, buffer, bool(new_turns)))
                    elif len(path) + 1 < MAX_HALL:
                        walk((*path, nxt), move, new_turns)

            walk((start,), heading, 0)
    edges = []
    for (first, second), routes in sorted(needles.items()):
        rng.shuffle(routes)
        routes.sort(key=lambda route: len(route.cells))
        edges.append(Edge(first, second, tuple(routes)))
    return edges


def _mst(count: int, edges: list[Edge]) -> tuple[list[Edge], list[Edge]]:
    parent = list(range(count))

    def root(index: int) -> int:
        while parent[index] != index:
            index = parent[index]
        return index

    tree, remaining = [], []
    for edge in sorted(edges, key=lambda candidate: candidate.weight):
        a, b = root(edge.first), root(edge.second)
        if a == b:
            remaining.append(edge)
        else:
            parent[a] = b
            tree.append(edge)
    return tree, remaining


def _paths(graph: list[list[int]], start: int, *, omit: int | None = None) -> dict[int, list[int]]:
    paths = {start: [start]}
    pending = deque([start])
    while pending:
        node = pending.popleft()
        for neighbor in graph[node]:
            if neighbor != omit and neighbor not in paths:
                paths[neighbor] = [*paths[node], neighbor]
                pending.append(neighbor)
    return paths


def _roles(rooms: list[Room], edges: list[Edge], depth: int, rng: Random) -> tuple[list[int], int] | None:
    graph = [[] for room in rooms]
    for edge in edges:
        graph[edge.first].append(edge.second)
        graph[edge.second].append(edge.first)
    pairs = []
    for start, spawn_room in enumerate(rooms):
        paths = _paths(graph, start)
        for boss, boss_room in enumerate(rooms):
            hops = len(paths[boss]) - 1
            if min(boss_room.width, boss_room.height) < 7 or hops < (3 if depth == 1 else 4):
                continue
            if distance(center(spawn_room), center(boss_room)) < (18 if depth == 1 else 24):
                continue
            reverse_paths = _paths(graph, boss)
            side_rooms = [i for i in range(len(rooms)) if len(paths[i]) + len(reverse_paths[i]) - 2 > hops]
            if side_rooms:
                pairs.append((paths[boss], rng.choice(side_rooms)))
    return rng.choice(pairs) if pairs else None


def _embed(edges: list[Edge]) -> list[tuple[Edge, Route]] | None:
    """Choose alternatives with one layer of mud between distinct corridors."""
    budget = 180

    def solve(pending: list[tuple[Edge, tuple[Route, ...]]], selected: list[tuple[Edge, Route]],
              has_bend: bool, has_straight: bool) -> list[tuple[Edge, Route]] | None:
        nonlocal budget
        if not pending:
            return selected if has_bend and has_straight else None
        if budget <= 0:
            return None
        budget -= 1
        pending.sort(key=lambda entry: len(entry[1]))
        edge, routes = pending[0]
        if not has_bend:
            routes = sorted(routes, key=lambda route: not route.bent)
        for route in routes:
            blocked = route.buffer.union(route.cells)
            options = [(other, tuple(choice for choice in alternatives if blocked.isdisjoint(choice.cells)))
                       for other, alternatives in pending[1:]]
            if any(not alternatives for _, alternatives in options):
                continue
            result = solve(options, [*selected, (edge, route)], has_bend or route.bent,
                           has_straight or not route.bent)
            if result is not None:
                return result
        return None

    return solve([(edge, edge.routes) for edge in edges], [], False, False)


@dataclass
class Layout:
    rooms: list[Room]
    spine: list[int]
    side: int
    cut: set[Pos]
    corridors: list[tuple[Edge, Route]]


def place_main(rng: Random, width: int, height: int, count: int, depth: int,
               failures: Counter[str]) -> Layout | None:
    rooms = _pack(rng, width, height, count)
    if rooms is None:
        failures["packing"] += 1
        return None
    cut = _cuts(rooms, rng)
    edges = _route_candidates(rooms, cut, width, height, rng)
    rng.shuffle(edges)
    tree, extras = _mst(len(rooms), edges)
    if len(tree) != len(rooms) - 1 or len(extras) < 2:
        failures["candidate graph"] += 1
        return None
    loops = list(combinations(extras, 2))
    if len(extras) >= 3 and rng.random() < 0.45:
        loops.extend(combinations(extras, 3))
    rng.shuffle(loops)
    for extra in loops:
        chosen = [*tree, *extra]
        roles = _roles(rooms, chosen, depth, rng)
        if roles is None:
            continue
        corridors = _embed(chosen)
        if corridors is not None:
            return Layout(rooms, *roles, cut, corridors)
    failures["tree and loops"] += 1
    return None
