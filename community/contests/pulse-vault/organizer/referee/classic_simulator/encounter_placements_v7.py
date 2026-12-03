"""Private V7 ground pin draws for the midpoint and final."""

from __future__ import annotations

from collections.abc import Collection, Sequence
from random import Random

from engine.models import Pos

from .encounter_final_v4 import RoomPlacement
from .encounter_placements_v6 import FINAL_V6_PIN_RANGES, _plan_ground_encounters, final_v6_counts, plan_final_v6
from .encounter_roster import V7_RULES_VERSION
from .world import pos_of


FINAL_V7_PIN_RANGES = {**FINAL_V6_PIN_RANGES, 1: (5, 8)}
MID_V7_PIN_RANGES = {1: (0, 0), 2: (2, 4), 3: (3, 5)}


def _pin_count(stage: str, depth: int, seed: int, bounds: tuple[int, int]) -> int:
    return Random(f"{V7_RULES_VERSION}:{stage}:counts:{seed}:{depth}:VariantA").randint(*bounds)


def final_v7_counts(depth: int, *, seed: int) -> dict[str, int]:
    counts = final_v6_counts(depth, seed=seed)
    if depth == 1:
        counts["VariantA"] = _pin_count("final", depth, seed, FINAL_V7_PIN_RANGES[depth])
    return counts


def mid_v7_pin_count(depth: int, *, seed: int) -> int:
    return _pin_count("mid", depth, seed, MID_V7_PIN_RANGES[depth])


def plan_final_v7(floor: dict, *, seed: int, reserved: Collection[Pos] = ()) -> tuple[RoomPlacement, ...]:
    depth = floor["depth"]
    if depth > 1:
        return plan_final_v6(floor, seed=seed, reserved=reserved)
    return _plan_ground_encounters(floor, seed=seed, counts=final_v7_counts(depth, seed=seed),
                                   reserved=reserved, rules_version=f"{V7_RULES_VERSION}:final")


def plan_mid_v7(floor: dict, *, seed: int, reinforcements: Sequence[dict]) -> tuple[tuple[str, Pos], ...]:
    depth = floor["depth"]
    counts = {"VariantA": mid_v7_pin_count(depth, seed=seed), "VariantC": 0, "VariantD": 0}
    plan = _plan_ground_encounters(
        floor, seed=seed, counts=counts, rules_version=f"{V7_RULES_VERSION}:mid",
        reserved={pos_of(enemy) for enemy in reinforcements if enemy["is_boss"]},
        ordinary_blocks={pos_of(enemy) for enemy in reinforcements if not enemy["is_boss"]},
        standard_pin_rooms_only=True,
    )
    return tuple((entry.kind, entry.pos) for entry in plan)
