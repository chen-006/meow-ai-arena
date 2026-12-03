"""Select the final's stone positions from the sealed mirror layout."""

from __future__ import annotations

from collections import Counter
from random import Random

from engine.models import Pos

from .encounter_final_v4 import _room_territory
from .encounter_placements_v5 import FINAL_V5_RANGES
from .encounter_roster import V11_RULES_VERSION, _manhattan, main_route


MIRROR_KIND = "VariantC"
STONE_KIND = "VariantE"
FINAL_STONE_RANGES = {2: (3, 4), 3: (4, 6)}


def final_stone_count(depth: int, mirror_count: int, *, seed: int) -> int:
    old_low, old_high = FINAL_V5_RANGES[depth][MIRROR_KIND]
    low, high = FINAL_STONE_RANGES[depth]
    old_width, width = old_high - old_low + 1, high - low + 1
    # Split each equally likely old count into equally likely subintervals,
    # then group those into equally sized new bins. No new bin needs more
    # positions than its input count.
    subinterval = Random(f"{V11_RULES_VERSION}:final:stone-count:{seed}:{depth}").randrange(width)
    return low + ((mirror_count - old_low) * width + subinterval) // old_width


def replace_final_mirrors(
    floor: dict, placements: tuple[tuple[str, Pos], ...], *, seed: int,
) -> tuple[tuple[int, str, Pos], ...]:
    depth = floor["depth"]
    mirrors = [pos for kind, pos in placements if kind == MIRROR_KIND]
    count = final_stone_count(depth, len(mirrors), seed=seed)
    route = main_route(floor)
    _, _, owner = _room_territory(floor, route)
    shortest = route.from_spawn[route.stairs]
    Random(f"{V11_RULES_VERSION}:final:stone-layout:{seed}:{depth}").shuffle(mirrors)
    ranks = {pos: index for index, pos in enumerate(mirrors)}
    selected: set[Pos] = set()
    room_load: Counter[int] = Counter()

    def priority(pos: Pos) -> tuple[bool, int, bool, int]:
        on_shortest_route = route.from_spawn[pos] + route.from_stairs[pos] == shortest
        close_to_stone = any(_manhattan(pos, stone) < 3 for stone in selected)
        return (on_shortest_route, room_load[owner[pos]], close_to_stone, ranks[pos])

    for _ in range(count):
        pos = min(ranks.keys() - selected, key=priority)
        selected.add(pos)
        room_load[owner[pos]] += 1

    # Preserve ids for both the converted actors and all unaffected slots.
    return tuple((offset, STONE_KIND if kind == MIRROR_KIND else kind, pos)
                 for offset, (kind, pos) in enumerate(placements)
                 if kind != MIRROR_KIND or pos in selected)
