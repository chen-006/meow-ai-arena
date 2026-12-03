"""Prepare native-generator and resolved original-session scenes for the Classic kernel."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import subprocess
import sys

from referee.classic_simulator.native_mappings import (
    BOUNCE_DIRECTIONS, BOUNCE_TYPES, ENEMIES_BY_XML_ID, EXTRA_ENEMY_TYPES, RAW_ITEM_PLACEHOLDERS,
    RAW_MINIBOSSES, RAW_SHOPKEEPERS, RAW_TILE_PROJECTION, RAW_TRAPS, ROOM_SHAPES, ROOM_TYPES,
)


NATIVE_SCHEMA = "classic-native-zone1/v1"
BEATMAPS = ((337, 175304), (350, 161089), (404, 172739))
PROJECT_ROOT = Path(__file__).resolve().parents[2]


def _known_installation(path: Path | None) -> Path:
    from referee.classic_simulator.native_level_dll import INSTALLATION

    override = os.environ.get("NECRODANCER_INSTALLATION")
    candidate = Path(path or override or INSTALLATION).expanduser().resolve()
    if (candidate / "Necrodancer64").is_dir():
        candidate /= "Necrodancer64"
    if all((candidate / name).is_file() for name in ("NecroDancer.wsp", "necrolevel.dll")):
        return candidate
    raise ValueError(f"native generator files missing in {candidate}; set NECRODANCER_INSTALLATION")


def _signed_seed(seed: int) -> int:
    if type(seed) is not int or not -(2**31) <= seed < 2**32:
        raise ValueError("the native level generator accepts a 32-bit integer seed")
    return seed - 2**32 if seed >= 2**31 else seed


def _local(record: dict, origin: list[int]) -> dict:
    return {"x": record["x"] - origin[0], "y": record["y"] - origin[1]}


def _raw_enemy(record: dict, order: int, origin: list[int]) -> dict:
    native_id = record["id"]
    kind, variant, _, _ = ENEMIES_BY_XML_ID.get(
        native_id, (EXTRA_ENEMY_TYPES.get(native_id, f"NATIVE_ENEMY_{native_id}"), "STANDARD", None, None))
    return {**_local(record, origin), "id": order, "type": kind, "variant": variant,
            "native_id": native_id, "native_type": record.get("name", kind), "native_xml_tag": record.get("xml_tag"),
            "hp": record.get("hp"), "max_hp": record.get("hp"), "base_gold": record.get("base_gold"),
            "damage": record.get("damage"), "interval": record.get("interval"), "is_boss": native_id in RAW_MINIBOSSES,
            "npc": native_id in RAW_SHOPKEEPERS, "beat_delay": record["beatDelay"],
            "hidden": record["inSecretRoom"], "facing": record["facing"], "spawn_type": record["spawnType"]}


def _raw_trap(record: dict, origin: list[int]) -> dict:
    kind, subtype = record["rawType"], record["rawSubtype"]
    direction = None
    if kind == 1 and 0 <= subtype < len(BOUNCE_TYPES):
        name = BOUNCE_TYPES[subtype]
        direction = BOUNCE_DIRECTIONS[subtype] if subtype < len(BOUNCE_DIRECTIONS) else None
        if subtype in (9, 10):
            direction = "RIGHT"
    elif subtype == 0 and kind in RAW_TRAPS:
        name = RAW_TRAPS[kind]
    else:
        name = f"NATIVE_TRAP_{kind}_{subtype}"
    return {**_local(record, origin), "type": name, "native_type": kind, "native_subtype": subtype,
            "direction": direction}


def _raw_room(record: dict, order: int, origin: list[int]) -> dict:
    x, y = record["x"] + 1 - origin[0], record["y"] + 1 - origin[1]
    raw_type = record["rawType"]
    return {"id": order, "x": x, "y": y, "width": record["w"] - 1, "height": record["h"] - 1,
            "raw_type": raw_type, "type": "EXIT" if record["hasExit"] else ROOM_TYPES.get(raw_type, "UNKNOWN"),
            "shape": ROOM_SHAPES.get(raw_type, "RECTANGLE"), "has_exit": record["hasExit"]}


def _positions(rows, *chars: str) -> list[list[int]]:
    return [[x, y] for y, row in enumerate(rows) for x, tile in enumerate(row) if tile in chars]


def _normalize_native_floor(raw: dict, gaps: list[dict]) -> dict:
    settings = raw["input"]
    number = settings["level"]
    bounds = raw["rawBounds"]
    origin = [bounds["x"], bounds["y"]]
    grid = raw["tileRows"]
    ids = sorted({cell[0] for row in grid for cell in row})
    names = {str(tile_id): RAW_TILE_PROJECTION[tile_id][0] for tile_id in ids if tile_id in RAW_TILE_PROJECTION}
    rows = ["".join(RAW_TILE_PROJECTION.get(cell[0], (None, "?"))[1] for cell in row) for row in grid]
    spawn = [-origin[0], -origin[1]]
    exits = _positions(rows, "<", ">")
    if len(exits) != 1 or not (0 <= spawn[0] < bounds["width"] and 0 <= spawn[1] < bounds["height"]
                              and rows[spawn[1]][spawn[0]] == "."):
        raise ValueError(f"native floor 1-{number} has no unique main stairs or origin floor")

    enemies = [_raw_enemy(entry, order, origin) for order, entry in enumerate(raw["enemies"], 1)]
    rooms = [_raw_room(entry, order, origin) for order, entry in enumerate(raw["rooms"], 1)]
    traps = [_raw_trap(entry, origin) for entry in raw["traps"]]
    placeholders = [{**_local(entry, origin), "native_type": entry["rawType"],
                     "type": RAW_ITEM_PLACEHOLDERS.get(entry["rawType"], "UNKNOWN")}
                    for entry in raw["itemPlaceholders"]]
    shrines = [{**_local(entry, origin), "native_type": entry["rawType"], "type": "SHRINE_PLACEHOLDER"}
               for entry in raw["shrinePlaceholders"]]
    wall_gold = [{"x": x, "y": y, "amount": 25, "native_type": "DirtWallWithGold"}
                 for y, row in enumerate(grid) for x, tile in enumerate(row) if tile[0] == 150]
    shopkeepers = [enemy for enemy in enemies if enemy["npc"]]
    if ids and (unknown_ids := sorted(set(ids) - RAW_TILE_PROJECTION.keys())):
        gaps.append({"floor": number, "code": "unmapped_tile", "native_ids": unknown_ids})
    for enemy in enemies:
        if enemy["hp"] is None:
            gaps.append({"floor": number, "code": "missing_entity_definition", "native_id": enemy["native_id"]})
    for trap in traps:
        if trap["type"].startswith("NATIVE_TRAP_"):
            gaps.append({"floor": number, "code": "unmapped_trap", **trap})
    for group, code in ((placeholders, "unresolved_item_placeholders"), (shrines, "unresolved_shrine_placeholders"),
                        (shopkeepers, "unresolved_shop_stock")):
        if group:
            gaps.append({"floor": number, "code": code, "count": len(group)})

    beats, last_ms = BEATMAPS[number - 1]
    return {"zone": 1, "depth": number, "width": bounds["width"], "height": bounds["height"],
            "level_seed": settings["seed"], "max_beats": beats, "spawn": spawn, "stairs": exits[0],
            "tiles": rows, "rooms": rooms, "enemies": enemies, "traps": traps, "wall_gold": wall_gold,
            "shopkeepers": shopkeepers, "chests": [], "ground_items": [], "shop_stock": [],
            "objects": placeholders + shrines, "item_placeholders": placeholders, "shrine_placeholders": shrines,
            "native": {"origin": origin, "tile_ids": [[cell[0] for cell in row] for row in grid],
                       "tile_names": names, "last_beat_ms": last_ms, "opening": None,
                       "spawn_basis": "procedural native coordinate origin", **raw}}


def generate_native_level_source(seed: int, installation: Path | None = None, *,
                                 level_seeds: tuple[int, int, int] | None = None) -> dict:
    """Generate all three native raw floors with carried native generation state.

    ``seed`` labels the input. The default repeats that direct integer for all
    levels. Explicit ``level_seeds`` may replay observed generator inputs.
    Neither path derives anything from an original run's dungeon seed.
    """
    _signed_seed(seed)
    seeds = [_signed_seed(number) for number in (level_seeds if level_seeds is not None else (seed,) * 3)]
    if len(seeds) != 3:
        raise ValueError("provide three direct floor seeds for Zone 1")
    path = _known_installation(installation)
    process = subprocess.run(
        [sys.executable, "-B", "-m", "referee.classic_simulator.native_level_dll", str(path), *map(str, seeds)],
        cwd=PROJECT_ROOT, capture_output=True, encoding="utf-8", timeout=35, check=False,
        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
    )
    if process.returncode:
        raise ValueError(f"native generator failed ({process.returncode}): {process.stderr.strip()}")
    raw = json.loads(process.stdout)
    gaps = [{"code": "runtime_opening_unobserved"}, {"code": "unlock_state_unobserved"},
            {"code": "gameplay_rng_state_unobserved"}]
    floors = [_normalize_native_floor(floor, gaps) for floor in raw.pop("floors")]
    return {"schema_version": NATIVE_SCHEMA,
            "provenance": {"source_kind": "native_generator", "stage": "native_raw", "character": "Cadence",
                           "mode": "all_zones", "classic": True, "zone": 1, "depth": 1, "difficulty": "normal",
                           "amplified": False, "synchrony": False, "seed": seed,
                           "seed_kind": "direct_level_seed" if level_seeds is None else "explicit_level_seeds",
                           "dungeon_seed": None, "floor_seeds": seeds, "unlock_state": None, **raw},
            "unsupported": gaps, "floors": floors}


def load_native_level_source(path: Path) -> dict:
    """Read a portable native scene or original opening JSONL."""
    with Path(path).open(encoding="utf-8-sig") as stream:
        try:
            source = json.load(stream)
        except json.JSONDecodeError:
            stream.seek(0)
            source = [json.loads(line) for line in stream if line.strip()]
    if isinstance(source, dict) and source.get("schema_version") == NATIVE_SCHEMA:
        return validate_native_level_source(source)
    if isinstance(source, dict):
        source = [source]
    if isinstance(source, list) and source and all(
            isinstance(record, dict) and record.get("schema", record.get("schema_version")) == "necro-original-level/v1"
            for record in source):
        from referee.classic_simulator.native_level_openings import normalize_runtime_openings

        return validate_native_level_source(normalize_runtime_openings(source))
    raise ValueError(f"expected {NATIVE_SCHEMA} source or original level opening records")


def semantic_native_provenance(provenance: dict) -> dict:
    """Exclude exact observer and native wire identities from gameplay fingerprints."""
    result = {key: value for key, value in provenance.items() if key != "run_id"}
    if "opening_provenance" in result:
        result["opening_provenance"] = [{key: value for key, value in item.items() if key != "runID"}
                                        for item in result["opening_provenance"]]
    if isinstance(result.get("oracle_tape"), dict):
        result["oracle_tape"] = {key: value for key, value in result["oracle_tape"].items() if key != "tape_sha256"}
    return result


def semantic_native_floor(floor: dict) -> dict:
    """Ignore native audit and resource-instance IDs while preserving the recorded floor."""
    if "native" not in floor:
        return floor
    native = floor["native"].copy()
    opening = native.get("opening")
    if isinstance(opening, dict) and isinstance(opening.get("entry_context"), dict):
        context = {key: value for key, value in opening["entry_context"].items() if key != "tape_sha256"}
        native["opening"] = {**opening, "entry_context": context}
    for phase in ("loading", "generated"):
        record = native.get(phase)
        if not isinstance(record, dict):
            continue
        record = record.copy()
        if isinstance(record.get("provenance"), dict):
            record["provenance"] = {key: value for key, value in record["provenance"].items() if key != "runID"}
        if isinstance(record.get("level"), dict):
            record["level"] = {key: value for key, value in record["level"].items() if key != "uniqueID"}
        native[phase] = record
    return {**floor, "native": native}


def semantic_native_source(source: dict) -> dict:
    """Project a gameplay identity from an unmodified, fully auditable source."""
    initial = {key: value for key, value in source.items() if key != "acquired_openings"}
    return {**initial, "provenance": semantic_native_provenance(source["provenance"]),
            "floors": [semantic_native_floor(floor) for floor in source["floors"]]}


def validate_native_level_source(source: dict) -> dict:
    """Validate the coordinate and provenance contract used by the native kernel."""
    try:
        provenance = source["provenance"]
        stage = provenance["stage"]
        stage_source = {"native_raw": "native_generator", "runtime_opening": "original_game"}
        if (stage not in stage_source or provenance["source_kind"] != stage_source[stage]
                or provenance["character"] != "Cadence" or provenance["mode"] != "all_zones"
                or provenance.get("classic") is not True or type(provenance["seed"]) is not int):
            raise ValueError("unsupported native scene profile")
        if not isinstance(source["unsupported"], list):
            raise ValueError("missing native scene evidence gaps")
        floors = source["floors"]
        depths = [floor["depth"] for floor in floors]
        observed_prefix = stage == "runtime_opening" and provenance.get("scope") == "observed_prefix"
        if not (depths == [1, 2, 3] or observed_prefix and depths in ([1], [1, 2])):
            raise ValueError("expected Zone 1 floors in order, or a contiguous observed opening prefix")
        if [floor["level_seed"] for floor in floors] != provenance["floor_seeds"]:
            raise ValueError("floor seeds disagree with the recorded provenance")
        if stage == "native_raw" and provenance["dungeon_seed"] is not None:
            raise ValueError("native raw input cannot attest the original dungeon seed")
        if stage == "runtime_opening" and provenance["dungeon_seed"] != provenance["seed"]:
            raise ValueError("original opening seed must be the recorded dungeon seed")
        for floor in floors:
            width, height = floor["width"], floor["height"]
            if (floor["zone"] != 1 or width < 1 or height < 1 or width * height > 65_536
                    or len(floor["tiles"]) != height or any(len(row) != width for row in floor["tiles"])
                    or type(floor["max_beats"]) is not int or floor["max_beats"] < 1):
                raise ValueError(f"invalid map dimensions or beat count on 1-{floor['depth']}")
            if stage == "runtime_opening" and not isinstance(floor["native"].get("opening"), dict):
                raise ValueError(f"opening metadata missing on 1-{floor['depth']}")
            for x, y in (floor["spawn"], floor["stairs"]):
                if type(x) is not int or type(y) is not int or not (0 <= x < width and 0 <= y < height):
                    raise ValueError(f"invalid spawn or stairs on 1-{floor['depth']}")
    except (KeyError, TypeError) as error:
        raise ValueError(f"invalid native scene: {error}") from error
    return source


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--direct-seed", type=int)
    group.add_argument("--source", type=Path)
    parser.add_argument("--installation", type=Path)
    parser.add_argument("--level-seeds", type=int, nargs=3)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if args.source and (args.installation or args.level_seeds):
        parser.error("--installation and --level-seeds require --direct-seed")
    if args.source:
        source = load_native_level_source(args.source)
    else:
        source = generate_native_level_source(args.direct_seed, args.installation, level_seeds=args.level_seeds)
    args.output.write_text(json.dumps(source, ensure_ascii=False, separators=(",", ":")) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
