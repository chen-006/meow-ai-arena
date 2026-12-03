"""Private native roster setup shared by V5 and later final games."""

from __future__ import annotations

from copy import deepcopy
from functools import cache
from pathlib import Path

from .encounter_reinforcements import _additional_guard
from .encounter_roster import main_route


@cache
def _registered_plan(manifest: Path) -> dict[tuple[str, int], int]:
    from tournament.run_classic_tournament import _final_roster_plan, _load_openings

    openings = _load_openings(manifest)
    plan = _final_roster_plan(manifest, openings)
    return {(entry.opening_id, entry.source["source"]["provenance"]["seed"]): plan[entry.opening_id]
            for entry in openings}


def yellow_swap_count(source: dict, requested: int | None, *, include_v8_pools: bool = False) -> int:
    from referee.classic_arena.final_roster_plan import TARGET_PER_OPENING, _yellow_enemies

    opening_id = source["arena_clean"]["opening_id"]
    seed = source["provenance"]["seed"]
    if requested is None and source["arena_clean"]["pool"] == "formal":
        from tournament.run_classic_tournament import (
            DEFAULT_POOL, FINAL250_POOL, FINAL250_V8_POOL, FRESH_POOL, GENERATED_V5_POOL, GENERATED_V5_SMALL_POOL,
            GENERATED_V6_POOL, GENERATED_V6_SMALL_POOL,
            GENERATED_V7_POOL, GENERATED_V7_SMALL_POOL, GENERATED_V8_POOL, GENERATED_V8_SMALL_POOL,
        )

        manifests = (FRESH_POOL, DEFAULT_POOL, GENERATED_V5_POOL, GENERATED_V5_SMALL_POOL,
                     GENERATED_V6_POOL, GENERATED_V6_SMALL_POOL, GENERATED_V7_POOL, GENERATED_V7_SMALL_POOL,
                     FINAL250_POOL)
        if include_v8_pools:
            manifests = (*manifests, GENERATED_V8_POOL, GENERATED_V8_SMALL_POOL, FINAL250_V8_POOL)
        for manifest in dict.fromkeys(manifests):
            if not manifest.is_file():
                continue
            match = _registered_plan(manifest).get((opening_id, seed))
            if match is not None:
                return match

    eligible = len(_yellow_enemies(source["floors"][2]))
    if requested is None:
        return min(TARGET_PER_OPENING, eligible)
    if type(requested) is not int or not 0 <= requested <= eligible:
        raise ValueError("yellow skeleton conversion quota exceeds this opening's eligible enemies")
    return requested


def prepare_final_v5(floor: dict, baseline: dict, *, seed: int, yellow_to_black: int):
    from .encounter_placements_v5 import plan_final_v5

    return _prepare_final(floor, baseline, seed=seed, yellow_to_black=yellow_to_black, plan=plan_final_v5)


def prepare_final_v6(floor: dict, baseline: dict, *, seed: int, yellow_to_black: int):
    from .encounter_placements_v6 import plan_final_v6

    return _prepare_final(floor, baseline, seed=seed, yellow_to_black=yellow_to_black, plan=plan_final_v6)


def prepare_final_v7(floor: dict, baseline: dict, *, seed: int, yellow_to_black: int):
    from .encounter_placements_v7 import plan_final_v7

    return _prepare_final(floor, baseline, seed=seed, yellow_to_black=yellow_to_black, plan=plan_final_v7)


def _prepare_final(floor: dict, baseline: dict, *, seed: int, yellow_to_black: int, plan):
    from referee.classic_arena.final_roster_plan import apply_final_roster

    filtered = deepcopy(baseline)
    apply_final_roster(filtered, yellow_to_black=yellow_to_black)
    guard = _additional_guard(filtered, main_route(filtered)) if baseline["depth"] == 3 else None
    reserved = (guard[1],) if guard is not None else ()
    placements = plan(filtered, seed=seed, reserved=reserved)
    prepared = filtered
    if floor["native"]["opening"].get("arena_penalty_guards"):
        prepared = deepcopy(floor)
        apply_final_roster(prepared, yellow_to_black=yellow_to_black)
    return prepared, filtered, tuple((entry.kind, entry.pos) for entry in placements), guard
