"""Private, deterministic final-stage adjustments to the sealed Zone 1 roster."""

from __future__ import annotations

from collections.abc import Iterable

from referee.classic_simulator.enemy_behavior import DEFINITIONS, GUARDIANS
from referee.classic_simulator.encounter_roster import (
    V7_LAYOUT_RULES_VERSIONS, V7_RULES_VERSION, V8_NATIVE_ROSTER, V8_ROSTER_RULES_VERSIONS, V8_RULES_VERSION,
    filter_v8_native_roster,
)
from referee.classic_simulator.native_mappings import ENEMIES_BY_XML_ID


YELLOW_SKELETON = 4
BLACK_SKELETON = 5
TARGET_PER_OPENING = 3
# The native Zone 1 sample includes green bats and white chest mimics.
# The black shield, mage and mounted skeleton trio belong to the special vault.
_ZONE1_REGULAR = frozenset(range(17))
_REMOVED_EVERYWHERE = frozenset({2, 12, 14, 15})
_REMOVED_LATER = frozenset({0, 3, 6})
_PROTECTED_TYPES = frozenset({"VariantA", "VariantC", "VariantD"})


def _penalty_guard_ids(floor: dict) -> set[int]:
    return set(floor["native"]["opening"].get("arena_penalty_guards", ()))


def _yellow_enemies(floor: dict) -> list[dict]:
    guards = _penalty_guard_ids(floor)
    return sorted(
        (enemy for enemy in floor["enemies"]
         if enemy.get("native_id") == YELLOW_SKELETON and enemy["id"] not in guards
         and not enemy.get("is_boss") and not enemy.get("npc")),
        key=lambda enemy: enemy["id"],
    )


def plan_final_rosters(packages: Iterable[dict]) -> dict[str, int]:
    """Compute the exact pool-wide quota while keeping each opening near three."""
    capacities = {}
    for package in packages:
        opening_id = package["opening_id"]
        if opening_id in capacities:
            raise ValueError(f"duplicate opening in final roster plan: {opening_id}")
        floor_three = [floor for floor in package["source"]["floors"] if floor["depth"] == 3]
        if len(floor_three) != 1:
            raise ValueError(f"{opening_id}: expected exactly one 1-3 opening floor")
        capacities[opening_id] = len(_yellow_enemies(floor_three[0]))
    if not capacities:
        raise ValueError("cannot plan the final roster for an empty pool")

    amounts = {opening_id: min(TARGET_PER_OPENING, capacity)
               for opening_id, capacity in sorted(capacities.items())}
    shortfall = TARGET_PER_OPENING * len(amounts) - sum(amounts.values())
    if shortfall:
        # Insert one extra per eligible opening before considering a second.
        slots = sorted(
            (total_this_opening, -capacity, opening_id)
            for opening_id, capacity in capacities.items()
            for total_this_opening in range(TARGET_PER_OPENING + 1, capacity + 1)
        )
        if len(slots) < shortfall:
            raise ValueError(f"final pool lacks {shortfall - len(slots)} eligible 1-3 yellow skeletons")
        for _, _, opening_id in slots[:shortfall]:
            amounts[opening_id] += 1
    return amounts


def _included(enemy: dict, guards: set[int], allowed: frozenset[int]) -> bool:
    native_id = enemy.get("native_id")
    return (
        enemy["id"] in guards
        or native_id in allowed
        or native_id in GUARDIANS
        or native_id == 600
        or native_id is None and enemy.get("native_type") in _PROTECTED_TYPES
    )


def _black_skeleton(source: dict) -> dict:
    definition = DEFINITIONS[BLACK_SKELETON]
    kind, variant, _, _ = ENEMIES_BY_XML_ID[BLACK_SKELETON]
    enemy = {**source, "native_id": BLACK_SKELETON, "native_type": "Skeleton3", "type": kind,
             "variant": variant, "hp": definition.hp, "max_hp": definition.hp,
             "base_gold": definition.gold, "damage": definition.damage, "interval": definition.interval,
             "priority": definition.priority}
    if (components := source.get("native_components")) is not None:
        enemy["native_components"] = {
            **components,
            "enemyXMLMapping": {**components.get("enemyXMLMapping", {}), "id": BLACK_SKELETON},
            "health": {**components.get("health", {}), "health": definition.hp, "maxHealth": definition.hp},
            "dropCurrencyOnDeath": {**components.get("dropCurrencyOnDeath", {}), "amount": definition.gold},
        }
    return enemy


def apply_final_roster(floor: dict, *, yellow_to_black: int | None = None) -> None:
    """Apply the shared final roster, retaining geometry and actor IDs."""
    depth = floor["depth"]
    if depth not in (1, 2, 3):
        raise ValueError(f"final roster applies to Zone 1 floors, got depth {depth}")
    allowed = _ZONE1_REGULAR - _REMOVED_EVERYWHERE
    if depth > 1:
        allowed -= _REMOVED_LATER
    guards = _penalty_guard_ids(floor)
    enemies = [enemy for enemy in floor["enemies"] if _included(enemy, guards, allowed)]
    if depth == 3:
        candidates = _yellow_enemies({**floor, "enemies": enemies})
        if yellow_to_black is None:
            yellow_to_black = min(TARGET_PER_OPENING, len(candidates))
        if type(yellow_to_black) is not int or not 0 <= yellow_to_black <= len(candidates):
            raise ValueError(f"1-3 roster quota {yellow_to_black!r} exceeds {len(candidates)} eligible yellow skeletons")
        changed = {enemy["id"]: _black_skeleton(enemy) for enemy in candidates[:yellow_to_black]}
        enemies = [changed.get(enemy["id"], enemy) for enemy in enemies]
    floor["enemies"] = enemies


def validate_final_candidate(package: dict, *, rules_version: str = V8_RULES_VERSION) -> None:
    """Check all three final floors and applicable penalty entries before assigning pool quotas."""
    from referee.classic_simulator.arena_clean import make_arena_game

    floors = package["source"]["floors"]
    version = rules_version.rsplit("/", 1)[-1].upper()
    if [floor["depth"] for floor in floors] != [1, 2, 3]:
        raise ValueError(f"{version} candidate needs exactly 1-1, 1-2 and 1-3 in order")
    # The eventual pool supplement changes only skeleton form at the same cell.
    # Use an explicit local quota so admission does not read any published pool.
    yellow_to_black = min(TARGET_PER_OPENING, len(_yellow_enemies(floors[2])))
    def check_entry(game, floor, *, penalty: bool = False) -> None:
        depth = floor["depth"]
        if (game.done or game.allow_unverified or game.depth.depth != depth or not game._visibility.native_light_recorded
                or not game._visibility.visible):
            raise ValueError("cannot initialize active native visibility")
        guard_ids = set(game.depth.opening.get("arena_penalty_guards", ()))
        enemy_ids = {enemy.id for enemy in game.depth.enemies}
        if len(guard_ids) != (4 if penalty else 0) or not guard_ids <= enemy_ids:
            raise ValueError("penalty entry needs four live penalty guards")
        if rules_version in V8_ROSTER_RULES_VERSIONS and any(
                enemy.native_id is not None and (enemy.native_id not in V8_NATIVE_ROSTER or enemy.kind not in V8_NATIVE_ROSTER)
                for enemy in game.depth.enemies):
            raise ValueError("the staged floor contains a native enemy outside the V8 roster")
        if rules_version in V7_LAYOUT_RULES_VERSIONS:
            from referee.classic_simulator.encounter_placements_v7 import FINAL_V7_PIN_RANGES

            low, high = FINAL_V7_PIN_RANGES[depth]
            pins = [enemy for enemy in game.depth.enemies if enemy.native_type == "VariantA"]
            if not low <= len(pins) <= high or any(game.depth.tile_at(enemy.pos) != "." for enemy in pins):
                raise ValueError(f"expected {low}–{high} pins on ordinary ground")
        if depth == 3:
            stairs = tuple(floor["stairs"])
            guards = {enemy.id for enemy in game.depth.enemies if enemy.is_boss and enemy.id not in guard_ids}
            locks = [row["guards"] for row in game.depth.opening.get("exit_locks", ())
                     if tuple(row["pos"]) == stairs]
            if (len(guards) != 2 or len(locks) != 1 or len(locks[0]) != 2 or set(locks[0]) != guards
                    or game.depth.tile_at(stairs) != "<"):
                raise ValueError("1-3 needs both live guardians on the locked exit")

    for floor in floors:
        depth = floor["depth"]
        try:
            game = make_arena_game(package, stage="final", rules_version=rules_version,
                                   start_floor=depth, yellow_to_black=yellow_to_black)
            check_entry(game, floor)
        except ValueError as error:
            raise ValueError(f"{version} opening 1-{depth}: {error}") from error
        if rules_version not in V7_LAYOUT_RULES_VERSIONS or depth == 1:
            continue
        for reason in ("TRAPDOOR", "SONG_END"):
            try:
                game = make_arena_game(package, stage="final", rules_version=rules_version,
                                       start_floor=depth - 1, yellow_to_black=yellow_to_black)
                # Exercise the entry reducer with a latched exit, independent of bot navigation.
                game._transition = game.exit_reason = reason
                game._pending_descent = True
                if game.step("WAIT")["exit_reason"] != reason:
                    raise ValueError("departure did not preserve its exit reason")
                check_entry(game, floor, penalty=True)
            except ValueError as error:
                raise ValueError(f"{version} {reason} entry 1-{depth}: {error}") from error


def _plan_final_roster_groups(packages: list[dict], groups: list[list[str]]) -> dict[str, int]:
    by_id = {package["opening_id"]: package for package in packages}
    if (not isinstance(groups, list) or not groups
            or any(not isinstance(group, list) or not group
                   or any(not isinstance(opening_id, str) for opening_id in group) for group in groups)
            or [opening_id for group in groups for opening_id in group] != list(by_id)
            or len(by_id) != len(packages)):
        raise ValueError("final roster groups must partition the sealed openings in manifest order")
    plan = {}
    for group in groups:
        plan.update(plan_final_rosters(by_id[opening_id] for opening_id in group))
    return plan


def final_roster_manifest(packages: list[dict], *, groups: list[list[str]] | None = None,
                          rules_version: str = V7_RULES_VERSION) -> dict:
    """Bind the shared final quotas and resulting baseline roster on every floor."""
    from referee.classic_simulator.arena_clean import _digest_json

    plan = plan_final_rosters(packages) if groups is None else _plan_final_roster_groups(packages, groups)
    hashes = {}
    for package in packages:
        opening_id = package["opening_id"]
        floors = {}
        for original in package["source"]["floors"]:
            floor = original.copy()
            apply_final_roster(floor, yellow_to_black=plan[opening_id])
            if rules_version in V8_ROSTER_RULES_VERSIONS:
                floor = filter_v8_native_roster(floor)
            floors[str(floor["depth"])] = _digest_json(floor["enemies"])
        hashes[opening_id] = floors
    return {"final_roster_plan": plan, "final_roster_sha256": hashes}
