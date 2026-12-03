"""Inspect and convert Synchrony Level.Data captures without regenerating maps."""

from __future__ import annotations

import argparse
import json
from pathlib import Path

from engine.config import MINIBOSS_TYPES
from referee.classic_simulator.native_mappings import TRAPS_BY_NAME, enemy_mapping, type_key as _key
from referee.classic_simulator.source import INPUT_SCHEMA

RAW_SCHEMA = "necro-original-level/v1"
INSPECTOR = Path(__file__).with_name("native_inspector.html")
INSPECTOR_DATA = '<script id="native-capture" type="application/json"></script>'

# Native identities map to only the small set of behaviors implemented locally.
# Untested behaviors and everything absent here stay in the inspection records.
TILES = {
    "floor": ".", "floorbase": ".", "ground": ".",
    "dirt": "d", "walldirt": "d", "dirtwall": "d",
    "wallstone": "s", "stonewall": "s", "wallhard": "s",
    "void": "#", "empty": "#", "bedrock": "#", "wallunbreakable": "#",
    "door": "+", "doorclosed": "+", "dooropen": "/", "water": "~",
    "stairslocked": "<", "stairsopen": ">",
}
# Compare only tiles with definite solidity. A locked exit's traversal rules
# need the native lock state and cannot be inferred from this bit alone.
TILE_SOLIDITY = {".": False, "/": False, "~": False, ">": False, "d": True, "s": True, "#": True, "+": True}
ITEMS = {
    "itembomb": {"kind": "BOMB"}, "bomb": {"kind": "BOMB"},
    "itemweapondagger": {"kind": "WEAPON", "weapon": "SHORT_BLADE"},
    "itemweapontitaniumdagger": {"kind": "WEAPON", "weapon": "HEAVY_BLADE"},
}
SPEARS = {"itemweaponspear", "weaponspear", "spear"}
COINS = {"itemgold", "gold", "goldpile", "itemgoldpile", "currencygold"}
CHESTS = {"chest", "chestnormal", "treasurechest"}
PLAYER = {"playercadence", "cadence"}
MARKERS = {"markergenericspawn", "markerspawn", "playerspawn", "playerspawnpoint"}
DECORATIONS = {"walltorch", "walltorchdecoration", "shopkeepersign", "itemlabel"}
BOUNCE_TYPES = {"trapbounce", "bouncetrap", "trapbouncedirectional"}


def _slots(value):
    if isinstance(value, list):
        return dict(enumerate(value, 1))
    if isinstance(value, dict):
        return dict(sorted((int(slot), entry) for slot, entry in value.items()))
    raise ValueError("expected a native array or integer-keyed object")


def _rect(bounds: dict) -> tuple[int, int, int, int]:
    rect = (bounds["x"], bounds["y"], bounds.get("width", bounds.get("w")),
            bounds.get("height", bounds.get("h")))
    if not all(type(number) is int for number in rect) or min(rect[2:]) < 1:
        raise ValueError("invalid native segment rectangle")
    return rect


def _tile_names(level: dict) -> dict[int, dict]:
    mapping = level.get("tileMapping") or {}
    tile_names = _slots(mapping.get("tileNames") or [])
    slots = _slots(mapping.get("tilesets") or [])
    tileset_names = _slots(mapping.get("tilesetNames") or [])
    return {index: {"id": index, "name": name, "tileset": tileset_names.get(slots.get(index))}
            for index, name in tile_names.items()}


def _tile_grid(level: dict, note) -> tuple[list[str], dict, tuple[int, int]]:
    mapping = _tile_names(level)
    segments = [(_rect(segment["bounds"]), segment) for segment in _slots(level["segments"]).values()]
    min_x = min(bounds[0] for bounds, _ in segments)
    min_y = min(bounds[1] for bounds, _ in segments)
    max_x = max(x + width for (x, _, width, _), _ in segments)
    max_y = max(y + height for (_, y, _, height), _ in segments)
    if (max_x - min_x) * (max_y - min_y) > 65_536:
        raise ValueError("native tile bounds exceed local inspection capacity")
    cells = {}
    for (x, y, width, height), segment in segments:
        ids = _slots(segment["tiles"])
        if len(ids) != width * height:
            raise ValueError("native segment dimensions do not match tile count")
        start = min(ids)
        for offset in range(width * height):
            pos = x + offset % width, y + offset // width
            index = ids[start + offset]
            if type(index) is not int:
                raise ValueError("native tile index must be an integer")
            if pos in cells and cells[pos] != index:
                note("tile", "overlapping segments disagree", x=pos[0], y=pos[1])
            cells[pos] = index
        if any(_slots(segment.get("wires") or []).values()):
            note("tile", "wire interactions are unsupported", x=x, y=y)

    native, projected = [], []
    unresolved = set()
    for y in range(min_y, max_y):
        native_row, kernel_row = [], []
        for x in range(min_x, max_x):
            index = cells.get((x, y), level.get("borderTile"))
            tile = mapping.get(index, {"id": index})
            native_row.append(index)
            char = TILES.get(_key(tile.get("name") or ""))
            if char is None and index not in unresolved:
                unresolved.add(index)
                note("tile", "unsupported native tile type", tile=tile, first_x=x, first_y=y)
            kernel_row.append(char or "?")
        native.append(native_row)
        projected.append("".join(kernel_row))
    return projected, {"origin": [min_x, min_y], "tile_ids": native, "mapping": mapping}, (min_x, min_y)


def _runtime_tile_grid(runtime: dict) -> dict:
    tiles = _slots(runtime.get("tiles") or []).values()
    cells = {(cell["x"], cell["y"]): cell for cell in tiles}
    if not cells or any(type(x) is not int or type(y) is not int for x, y in cells):
        return {}
    min_x, max_x = min(x for x, _ in cells), max(x for x, _ in cells)
    min_y, max_y = min(y for _, y in cells), max(y for _, y in cells)
    if (max_x - min_x + 1) * (max_y - min_y + 1) > 65_536:
        return {}
    return {
        "origin": [min_x, min_y],
        "tile_ids": [[cells.get((x, y), {}).get("id") for x in range(min_x, max_x + 1)]
                     for y in range(min_y, max_y + 1)],
        "mapping": {cell["id"]: {"id": cell["id"], "solid": cell.get("solid")} for cell in cells.values()},
        "runtime_tile_ids": True,
    }


def _attrs(entity: dict) -> dict[tuple[str, str], object]:
    return {(str(attribute["component"]), str(attribute["field"])): attribute["value"]
            for attribute in _slots(entity.get("attributes") or []).values()}


def _drop(entity: dict) -> dict | None:
    name = _key(entity["type"])
    attributes = _attrs(entity)
    quantity = attributes.get(("itemStack", "quantity"), attributes.get(("itemQuantity", "quantity")))
    if name in COINS:
        amount = entity.get("amount", quantity)
        if type(amount) is int and amount > 0:
            return {"kind": "COINS", "amount": amount}
    elif quantity is not None and (type(quantity) is not int or quantity != 1):
        return None
    elif name in ITEMS:
        return ITEMS[name]
    elif name in SPEARS:
        return {"kind": "WEAPON", "weapon": "PIKE"}
    return None


def _position(entity: dict, origin: tuple[int, int]) -> tuple[int, int]:
    x, y = entity["x"], entity["y"]
    if type(x) is not int or type(y) is not int:
        raise ValueError("native entity coordinates must be integers")
    return x - origin[0], y - origin[1]


def _tile_at(floor: dict, x: int, y: int) -> str | None:
    tiles = floor["tiles"]
    return tiles[y][x] if 0 <= y < len(tiles) and 0 <= x < len(tiles[y]) else None


def _check_opening_tiles(runtime: dict, floor: dict, structure: dict, note) -> None:
    origin_x, origin_y = structure["origin"]
    for tile in _slots(runtime.get("tiles") or []).values():
        x, y = tile["x"], tile["y"]
        observed = tile.get("solid")
        if type(x) is not int or type(y) is not int or type(observed) is not bool:
            continue
        column, row = x - origin_x, y - origin_y
        projected = _tile_at(floor, column, row)
        expected = TILE_SOLIDITY.get(projected)
        if expected is None or expected == observed:
            continue
        # Level.Data IDs are per-layout indices. The runtime ID is from the
        # active tile table and must be retained separately.
        index = structure["tile_ids"][row][column]
        loaded = structure["mapping"].get(index, {"id": index})
        note("tile", "opening solidity conflicts with the loaded layout",
             code="opening_tile_solidity_conflict", x=x, y=y,
             layout={**loaded, "projected": projected, "solid": expected}, opening=tile)


def _trap_type(key: str, attributes: dict) -> str | None:
    if key not in BOUNCE_TYPES:
        return None if attributes else TRAPS_BY_NAME.get(key)
    direction = attributes.get(("facingDirection", "direction"))
    if len(attributes) == 1 and isinstance(direction, str) and direction.upper() in ("UP", "DOWN", "LEFT", "RIGHT"):
        return f"BOUNCE_{direction.upper()}"
    return None


def _observed_gold_prices(runtime: dict) -> dict[tuple, dict]:
    entities = list(_slots(runtime.get("entities") or []).values())
    by_id = {entity.get("id"): entity for entity in entities}
    prices = {}
    for entity in entities:
        sale = (entity.get("components") or {}).get("sale") or {}
        tag = by_id.get(sale.get("priceTag"), {})
        data = tag.get("components") or {}
        keeper_id = (data.get("priceTagShopkeeperProximity") or {}).get("shopkeeper")
        keeper = (by_id.get(keeper_id, {}).get("components") or {})
        if ("shopkeeper" not in keeper or "secretShopkeeper" in keeper or "priceTagCostHealth" in data
                or (data.get("priceTag") or {}).get("active") is False):
            continue
        currency = (data.get("priceTagCostCurrency") or {}).get("currency")
        cost = tag.get("effectivePrice")
        if isinstance(cost, list) and len(cost) == 1:
            cost = cost[0]
        if str(currency).lower() != "gold" or type(cost) not in (int, float) or not 0 < cost < 2**53:
            continue
        if int(cost) != cost:
            continue
        item = (entity.get("type"), entity.get("x"), entity.get("y"))
        prices[item] = {"currency": "gold", "amount": int(cost), "interaction": "walk_on", "shop": "ordinary"}
    return prices


def _convert_entities(record: dict, floor: dict, origin: tuple[int, int], note) -> list[dict]:
    runtime = record.get("runtime") or {}
    effective = runtime.get("effectivePrices") or {}
    observed_prices = _observed_gold_prices(runtime)
    inspection = []
    spawn = runtime.get("spawn") or runtime.get("player")
    spawns = [_position(spawn, origin)] if isinstance(spawn, dict) else []
    for index, entity in _slots(record["level"]["entities"]).items():
        name = entity["type"]
        key = _key(name)
        x, y = _position(entity, origin)
        coords = {"x": x, "y": y, "source": {"native_entity_index": index, "native_type": name}}
        inventory = list(_slots(entity.get("inventory") or []).values())
        drop = _drop(entity)
        enemy = enemy_mapping(entity)
        attributes = _attrs(entity)
        extra_attributes = set(attributes) - {("itemStack", "quantity"), ("itemQuantity", "quantity"),
                                              ("dropCurrencyOnDeath", "amount")}
        category = "entity"
        status = "mapped"
        if entity.get("priceTag") is not None:
            category = "shop_stock"
            price = effective.get(str(index), entity.get("effectivePrice")) or observed_prices.get(
                (name, entity["x"], entity["y"])
            )
            if (not isinstance(price, dict) or str(price.get("currency")).lower() != "gold"
                    or type(price.get("amount")) is not int or price["amount"] < 1
                    or price.get("interaction") != "walk_on" or price.get("shop") != "ordinary"):
                status = "ordinary shop classification or effective opening gold price missing"
            elif drop is None or drop["kind"] == "COINS" or inventory or extra_attributes:
                status = "unsupported merchandise or entity attributes"
            else:
                floor["shop_stock"].append({**coords, "id": f"native-{index}", "price": price["amount"], "drop": drop})
        elif key in COINS:
            category = "fixed_gold"
            if drop is None or inventory or extra_attributes:
                status = "gold amount or embedded behavior is unresolved"
            elif _tile_at(floor, x, y) in ("d", "s"):
                floor["wall_gold"].append({**coords, "amount": drop["amount"]})
                category = "wall_gold"
            else:
                floor["ground_items"].append({**coords, **drop})
        elif key in CHESTS:
            category = "container"
            content = _drop(inventory[0]) if len(inventory) == 1 else None
            if content is None or extra_attributes:
                status = "unknown container contents, lock or opening rule"
            else:
                floor["chests"].append({**coords, "drop": content})
        elif key in PLAYER | MARKERS:
            category = "player"
            if not spawns:
                spawns.append((x, y))
            elif spawns[0] != (x, y):
                status = "native player entity disagrees with opening spawn"
        elif enemy is not None:
            category = "enemy"
            kind, variant, hp, default_gold = enemy
            base = attributes.get(("dropCurrencyOnDeath", "amount"), default_gold)
            if type(base) is not int or base < 1 or inventory or extra_attributes:
                status = "enemy base gold, inventory or state override is unsupported"
            else:
                floor["enemies"].append({**coords, "id": index, "type": kind, "variant": variant,
                                         "hp": hp, "max_hp": hp, "base_gold": base,
                                         "is_boss": kind in MINIBOSS_TYPES})
        elif key in TRAPS_BY_NAME or key in BOUNCE_TYPES:
            category = "trap"
            trap = _trap_type(key, attributes)
            if inventory or trap is None:
                status = "trap direction, inventory or state override is unsupported"
            else:
                floor["traps"].append({**coords, "type": trap})
        elif drop is not None and not (inventory or extra_attributes):
            category = "ground_item"
            floor["ground_items"].append({**coords, **drop})
        else:
            if "shopkeeper" in key or "transaction" in key:
                category = "shop"
            elif key in DECORATIONS:
                category = "decoration"
            elif key.startswith("trap"):
                category = "trap"
            elif key.startswith("enemy"):
                category = "enemy"
            status = "native behavior is not mapped"
        inspection.append({"entity_index": index, "type": name, "native_pos": [entity["x"], entity["y"]],
                           "category": category, "mapping": status})
        if status != "mapped":
            note(category, status, entity_index=index, type=name, x=entity["x"], y=entity["y"])
        if key in SPEARS and status == "mapped":
            note("non_walk_action", "Spear purchase and reach are representable, throwing is unsupported",
                 entity_index=index, type=name, x=entity["x"], y=entity["y"])
    if len(spawns) == 1:
        floor["spawn"] = list(spawns[0])
    else:
        note("player", "no opening spawn was recorded")
    return inspection


def _add_opening_entities(structure: dict, runtime: dict, note) -> None:
    entities = structure.setdefault("entities", [])
    mapped = {(entry["type"], *entry["native_pos"]) for entry in entities}
    for index, record in _slots(runtime.get("entities") or []).items():
        kind, x, y = record.get("type"), record.get("x"), record.get("y")
        if type(x) is not int or type(y) is not int or not isinstance(kind, str) or (kind, x, y) in mapped:
            continue
        components = record.get("components") or {}
        category = "player" if _key(kind) in PLAYER else "entity"
        if "sale" in components or "shopkeeper" in components:
            category = "shop"
        status = "mapped" if category == "player" else "runtime entity absent from the mapped opening layout"
        entities.append({"type": kind, "native_pos": [x, y], "category": category, "mapping": status,
                         "runtime_index": index})
        consequential = {"sale", "shopkeeper", "secretShopkeeper", "enemy", "item", "trap", "chest"}
        if status != "mapped" and consequential.intersection(components):
            note(category, status, runtime_index=index, type=kind, x=x, y=y)


def _source_identity(source: dict) -> tuple:
    return (source.get("source_kind"), source.get("gameBuild", source.get("build")),
            source.get("mode"), source.get("dungeonSeed"), source.get("runID"))


def _floor_number(record: dict):
    return (record.get("provenance") or {}).get("floor", (record.get("level") or {}).get("floor"))


def _group_levels(records: list[dict]):
    groups = {}
    for index, record in enumerate(records):
        if record.get("phase") not in ("generated", "loading", "opening"):
            continue
        provenance = record.get("provenance") or {}
        key = (*_source_identity(provenance), _floor_number(record))
        groups.setdefault(key, []).append((index, record))
    return groups.values()


def normalize_raw_captures(records: list[dict]) -> dict:
    """Return an inspectable manifest, including anything that blocks simulation."""
    if not records or any(not isinstance(record, dict)
                          or record.get("schema", record.get("schema_version")) != RAW_SCHEMA for record in records):
        raise ValueError(f"expected one or more {RAW_SCHEMA} records")
    first = next((record for record in records if record.get("phase") == "opening"), records[0])
    native = first.get("provenance") or {}
    provenance = {
        **native,
        "source_kind": native.get("source_kind"), "mode": native.get("mode"),
        "build": native.get("gameBuild", native.get("build")), "character": native.get("character"),
        "seed": native.get("dungeonSeed"),
        "evidence": native.get("evidence") or {"format": RAW_SCHEMA, "attached_records": len(records)},
    }
    if isinstance(provenance["character"], str) and _key(provenance["character"]) in PLAYER:
        provenance["character"] = "Cadence"
    unsupported, floors, inspection = [], [], []
    seen = set()
    for group in _group_levels(records):
        opening = [pair for pair in group if pair[1].get("phase") == "opening"]
        layout = next((pair for phase in ("opening", "loading", "generated") for pair in group
                       if pair[1].get("phase") == phase and (pair[1].get("level") or {}).get("segments")), None)
        index, primary = (opening or group)[0]
        layout_index, layout_record = layout or (index, primary)
        source = primary.get("provenance") or {}
        level_data = dict(layout_record.get("level") or {})
        if layout_record.get("resolvedTileMapping"):
            level_data["tileMapping"] = layout_record["resolvedTileMapping"]
        record = {**primary, "level": level_data}
        number = _floor_number(primary)

        def note(category, reason, **fields):
            unsupported.append({"category": category, "reason": reason, "record": index, "floor": number, **fields})

        if _source_identity(source) != _source_identity(native):
            note("provenance", "capture records disagree on the source run")
        if not opening:
            note("phase", "generated data requires a paired opening observation for strict use")
        elif len(opening) > 1:
            note("phase", "multiple opening snapshots share this native floor identity")
        level_seeds = {(capture.get("provenance") or {}).get("levelSeed") for _, capture in group}
        if len(level_seeds - {None}) > 1:
            note("provenance", "opening and layout seeds disagree")
        if number in seen or number not in (1, 2, 3) or source.get("zone", level_data.get("zone")) != 1:
            note("floor", "duplicate or outside Zone 1 floors 1–3")
        seen.add(number)
        options = layout_record.get("generationOptions") or record.get("generationOptions") or {}
        if (source.get("source_kind") != "original_game" or source.get("amplified", options.get("amplified")) is not False
                or options.get("hardMode", source.get("hardMode")) is not False
                or source.get("classic") is not True):
            note("provenance", "Classic ruleset and DLC attestation are incomplete")
        provenance["classic"] = native.get("classic") is True
        runtime = record.get("runtime") or {}
        player = runtime.get("player")
        if number == 1 and isinstance(player, dict) and player.get("gold") not in (None, 0):
            note("player", "opening gold is incompatible with the standard zero-gold loadout")
        max_beats = runtime.get("maxBeats")
        floor = {
            "depth": number, "enemies": [], "ground_items": [], "chests": [], "shop_stock": [], "wall_gold": [],
            "traps": [], "rooms": [], "max_beats": max_beats,
        }
        if type(max_beats) is not int or max_beats < 1:
            note("timing", "no effective opening beat limit was recorded")
        structure = {"floor": number, "record_index": index, "layout_record_index": layout_index,
                     "paired_records": [entry_index for entry_index, _ in group]}
        try:
            floor["tiles"], tiles, origin = _tile_grid(level_data, note)
            structure.update(tiles)
            if opening:
                _check_opening_tiles(runtime, floor, structure, note)
            structure["entities"] = _convert_entities(record, floor, origin, note)
            locked = sum(row.count("<") for row in floor["tiles"])
            guardians = sum(enemy["is_boss"] for enemy in floor["enemies"])
            if locked and (locked != 1 or guardians != 1):
                note("exit", "locked stair requires one mapped guardian and exit", locked=locked, guardians=guardians)
            for room in _slots(level_data.get("rooms") or []).values():
                x, y, width, height = _rect(room.get("bounds", room))
                floor["rooms"].append({"x": x - origin[0], "y": y - origin[1], "width": width, "height": height})
        except (AttributeError, KeyError, TypeError, ValueError) as error:
            note("structure", f"unsupported Level.Data encoding: {error}")
        if not structure.get("tile_ids"):
            try:
                structure.update(_runtime_tile_grid(runtime))
            except (KeyError, TypeError, ValueError) as error:
                note("structure", f"unsupported native runtime tile encoding: {error}")
        _add_opening_entities(structure, runtime, note)
        if level_data.get("runState") or level_data.get("customRules"):
            note("rules", "native run-state overrides or custom rules require review")
        for _, capture in group:
            unsupported.extend(capture.get("unsupported") or [])
        floors.append(floor)
        inspection.append(structure)
    if seen != {1, 2, 3}:
        unsupported.append({"category": "floor", "reason": "a three-floor opening sequence is required"})
    return {"schema_version": INPUT_SCHEMA, "provenance": provenance, "floors": sorted(
        floors, key=lambda floor: floor["depth"] if type(floor["depth"]) is int else 0),
        "unsupported": unsupported, "inspection": inspection, "raw_captures": records}


def read_raw(path: Path) -> list[dict]:
    content = path.read_text(encoding="utf-8-sig")
    try:
        data = json.loads(content)
    except json.JSONDecodeError:
        data = []
        for number, line in enumerate(content.split("\n"), 1):
            if not line.strip():
                continue
            try:
                data.append(json.loads(line))
            except json.JSONDecodeError as error:
                raise ValueError(f"{path}:{number}: invalid capture JSON Lines record") from error
    return data if isinstance(data, list) else [data]


def export_inspector(manifest: dict, path: Path) -> None:
    payload = json.dumps(manifest, ensure_ascii=True, allow_nan=False, separators=(",", ":"))
    template = INSPECTOR.read_text(encoding="utf-8")
    if template.count(INSPECTOR_DATA) != 1:
        raise RuntimeError("native inspector is missing its data slot")
    with path.open("x", encoding="utf-8", newline="\n") as output:
        output.write(template.replace(INSPECTOR_DATA,
                                      INSPECTOR_DATA.replace("</script>", payload.replace("<", r"\u003c")
                                                             + "</script>"), 1))


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", type=Path, nargs="+")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--html", type=Path, help="offline read-only native map inspector")
    args = parser.parse_args()
    try:
        records = [record for path in args.captures for record in read_raw(path)]
        manifest = normalize_raw_captures(records)
        with args.output.open("x", encoding="utf-8", newline="\n") as output:
            json.dump(manifest, output, ensure_ascii=False, indent=2, allow_nan=False)
            output.write("\n")
        if args.html is not None:
            export_inspector(manifest, args.html)
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(f"{len(manifest['floors'])} floors, {len(manifest['unsupported'])} unresolved entries")


if __name__ == "__main__":
    main()
