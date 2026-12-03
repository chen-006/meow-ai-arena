"""Arena Clean Opening source transformation and offline Classic reducer."""

from __future__ import annotations

from collections import Counter
from copy import deepcopy
from functools import cache
from hashlib import sha256
import json
from pathlib import Path
import re

from .enemy_behavior import DEFINITIONS, MIMIC_DISGUISES
from .encounter_roster import (
    BALANCED_CLASSIC_RULES_VERSION, BALANCED_STAGE_RULES_VERSIONS, CLASSIC_RULES_VERSION, CLASSIC_RULES_VERSIONS,
    DAGGER_CLASSIC_RULES_VERSION, LEGACY_CLASSIC_RULES_VERSION, V4_CLASSIC_RULES_VERSION, V5_CLASSIC_RULES_VERSION,
    V6_CLASSIC_RULES_VERSION, V9_RULES_VERSION, V12_RULES_VERSION, V13_RULES_VERSION, V14_RULES_VERSION,
    V15_RULES_VERSION, V16_RULES_VERSION, V17_RULES_VERSION,
)
from .equipment import Cadence, equipment
from .native_level_openings import _drop
from .native_levels import NATIVE_SCHEMA, validate_native_level_source
from .native_mappings import type_key
from .native_simulator import NativeClassicSimulator
from .player_view import BOUNCE_FEEDBACK_OBSERVATION_VERSION, PLAYER_OBSERVATION_VERSION
from .world import ClassicVisibility, Floor, WALKABLE, _radial_light, coordinates, pos_of

ARENA_SCHEMA = "arena-clean-opening/v1"
ARENA_POOL_SCHEMA = "arena-clean-pool/v1"
LEGACY_ENTRY_POLICY = "arena-fixed-normal-and-penalty/v1"
ENTRY_POLICY = "arena-fixed-normal-and-penalty/v2"
_SUPPORTED_KINDS = ("WEAPON", "SHOVEL", "ARMOR", "FOOD", "TORCH")
_FLOOR_TILES = frozenset("#./+-=dscgG<>~wif")
_OPENING_FIELDS = {
    "active_bombs", "beat", "beatmap_start_index", "exit_locks", "metal_doors", "player", "song_end_beat",
    "song_end_evidence", "spawn", "stairs", "stairs_interaction", "stairs_locked", "tempo", "turn",
}
_TILE_FIELDS = {"id", "name", "solid", "x", "y"}
_COIN_DEFAULT = re.compile(r"resourcecoin([1-9][0-9]*)")
_MELEE_FAMILIES = ("Dagger", "Broadsword", "Longsword", "Spear", "Rapier", "Cat", "Whip", "Flail")
_ARENA_WEAPONS = frozenset(f"Weapon{family}" for family in _MELEE_FAMILIES) | {"WeaponTitaniumDagger"}
_ARENA_ARMOR = frozenset({"ArmorLeather", "ArmorChainmail"})
_WEAPON_SUBSTITUTES = {
    "blunderbuss": "Broadsword", "rifle": "Longsword", "crossbow": "Longsword",
    "bow": "Spear", "hammer": "Flail", "cutlass": "Broadsword",
}
# Original 4.2.1-b5713 data/necrodancer.xml coinCost values. ShovelBasic has no retail price.
_SHOP_BASE_PRICES = {
    "weapondagger": 1, "weapontitaniumdagger": 10, "weaponbroadsword": 30, "weaponlongsword": 50,
    "weaponspear": 40, "weaponrapier": 60, "weaponcat": 50, "weaponwhip": 20, "weaponflail": 60,
    "armorleather": 20, "armorchainmail": 60, "shoveltitanium": 40, "shovelcrystal": 250,
    "torch1": 3, "torch2": 15, "torch3": 40, "food1": 10, "food2": 25, "food3": 40, "food4": 65,
    "bomb": 20, "bomb3": 60,
}
_ARENA_SHELF_REPLACEMENTS = {
    "food3": {"kind": "FOOD", "native_type": "Food1"},
    "food4": {"kind": "FOOD", "native_type": "Food2"},
    "bomb3": {"kind": "BOMB", "native_type": "Bomb", "amount": 1},
    "torch3": {"kind": "TORCH", "native_type": "Torch2"},
}
_SHRINE_NAMES = ("shrine", "transactiontile")
_ORIGINAL_BUILD = {"v4.2.1-b5713", "4.2.1-b5713"}
_VALID_POOLS = {"formal", "practice"}
_PENALTY_TYPES = {"TRAPDOOR", "SONG_END"}
_PENALTY_CORNERS = {(-2, -2), (-2, 2), (2, -2), (2, 2)}
_RUNE_FREE_RULES_VERSIONS = (V6_CLASSIC_RULES_VERSION, V16_RULES_VERSION, V17_RULES_VERSION)
_TRAVEL_RUNE_NAME = re.compile(r"travelrune[0-9]*")
_TRAVEL_RUNE_RAW_TYPE = re.compile(r"NATIVE_TRAP_8(?:_-?[0-9]+)?", re.IGNORECASE)


def _rows(value) -> list | tuple:
    return list(value.values()) if isinstance(value, dict) else value or ()


def _identity(row: dict) -> str:
    return str(row.get("native_type") or row.get("item") or row.get("weapon") or "")


def _special_item(identity: str) -> bool:
    key = type_key(identity)
    return key.startswith(_SHRINE_NAMES + ("currency",)) or "diamond" in key


def _travel_rune_key(row: dict) -> tuple[str, str] | None:
    subtype = row.get("native_subtype")
    if row.get("native_type") == 8 and type(subtype) is int and row.get("entity_type") == f"TravelRune{subtype}":
        return row["type"], row["entity_type"]
    return None


def is_travel_rune(row: dict) -> bool:
    """Recognize a travel rune in original trap records or their projections."""
    return (row.get("native_type") == 8 or row.get("rawType") == 8
            or _TRAVEL_RUNE_RAW_TYPE.fullmatch(str(row.get("type"))) is not None
            or any(_TRAVEL_RUNE_NAME.fullmatch(type_key(name)) is not None
                   for field in ("type", "entity_type", "native_type")
                   if isinstance(name := row.get(field), str)))


def _without_travel_rune_gaps(gaps: list[dict]) -> list[dict]:
    return [gap for gap in gaps if not (
        gap.get("code") in {"unmapped_trap", "runtime_trap_unmapped"} and is_travel_rune(gap)
    )]


def _supported_drop(row) -> dict | None:
    if not isinstance(row, dict):
        return None
    identity = _identity(row)
    if _special_item(identity):
        return None
    kind = row.get("kind")
    if kind in {"COINS", "BOMB"}:
        amount = row.get("amount")
        if type(amount) is int and amount > 0:
            return {"kind": kind, "amount": amount, **({"native_type": identity} if identity else {})}
        return None
    if (default := _COIN_DEFAULT.fullmatch(type_key(identity))) is not None:
        return {"kind": "COINS", "amount": int(default[1]), "native_type": identity}
    for slot in _SUPPORTED_KINDS:
        if (item := equipment(identity, slot)) is not None:
            result = {"kind": item.kind, "native_type": item.name}
            if item.kind == "WEAPON":
                result["weapon"] = item.weapon
                if type(row.get("weapon_ammo")) is int:
                    result["weapon_ammo"] = row["weapon_ammo"]
            return result
    return None


def _equipment_allowed(item) -> bool:
    return ((item.kind != "WEAPON" or item.name in _ARENA_WEAPONS)
            and (item.kind != "ARMOR" or item.name in _ARENA_ARMOR))


def _restricted_slot(identity: str) -> str | None:
    key = type_key(identity).removeprefix("item")
    for slot in ("WEAPON", "ARMOR"):
        if key.startswith(slot.lower()) or equipment(identity, slot) is not None:
            return slot
    return None


def _arena_drop_allowed(drop: dict) -> bool:
    resolved = _supported_drop(drop)
    if resolved is None or resolved["kind"] != drop.get("kind"):
        return False
    kind = resolved["kind"]
    restricted_slot = _restricted_slot(_identity(drop))
    if restricted_slot is not None and restricted_slot != kind:
        return False
    if kind in {"COINS", "BOMB"}:
        return True
    item = NativeClassicSimulator._item_equipment(drop)
    return (item is not None and _equipment_allowed(item)
            and (kind != "WEAPON" or drop.get("weapon") in (None, item.weapon)))


def _replacement_drop(identity: str, kind: str | None, price: int | None) -> tuple[str, dict]:
    """Pick an executable substitute in the same equipment slot where possible."""
    key = type_key(identity).removeprefix("item")
    slot = _restricted_slot(identity) or kind
    band = price or 0
    if slot == "WEAPON":
        family = next((family for family in _MELEE_FAMILIES if family.lower() in key), None)
        if family:
            category = "base_weapon_family"
        else:
            category = "melee_weapon_substitute"
            family = next((family for banned, family in _WEAPON_SUBSTITUTES.items() if banned in key), "Broadsword")
        item = equipment(f"Weapon{family}", "WEAPON")
        return category, {"kind": "WEAPON", "native_type": item.name, "weapon": item.weapon}
    if key.startswith("torch"):
        return "standard_torch", {"kind": "TORCH", "native_type": "Torch2" if band >= 38 else "Torch1"}
    if key.startswith(("shovel", "pickaxe")):
        return "standard_shovel", {"kind": "SHOVEL", "native_type": "ShovelTitanium" if band >= 100 else "ShovelBasic"}
    if slot == "ARMOR":
        armor = "ArmorLeather" if "leather" in key or "glass" in key else "ArmorChainmail"
        return "standard_armor", {"kind": "ARMOR", "native_type": armor}
    if key.startswith(("scroll", "spell")) and "heal" not in key or key in {"holywater", "wardrum"}:
        return "utility_bomb", {"kind": "BOMB", "native_type": "Bomb", "amount": 1}
    return "standard_food", {"kind": "FOOD", "native_type": "Food2" if band >= 63 else "Food1"}


def _clean_drop(drop, note, location: str, entity: dict, *, price: int | None = None,
                allow_coins: bool = True) -> dict:
    identity = _identity(drop) if isinstance(drop, dict) else ""
    resolved = _supported_drop(drop)
    if (resolved is not None and (allow_coins or resolved["kind"] != "COINS")
            and _restricted_slot(identity) in (None, resolved["kind"]) and _arena_drop_allowed(resolved)):
        if resolved["kind"] == "COINS" and (drop.get("kind") != "COINS" or "amount" not in drop):
            note("decode_original_gold", location, entity, original=identity, amount=resolved["amount"])
        return resolved
    category, replacement = _replacement_drop(identity, drop.get("kind") if isinstance(drop, dict) else None, price)
    note("replace_uncovered_payload", location, entity, original=identity or None, price=price,
         replacement=replacement["native_type"], category=category)
    return replacement


def _clean_container_drops(row: dict, note, location: str) -> list[dict]:
    captured = row.get("contents") or [row.get("drop")]
    cleaned = [_clean_drop(item, note, location, row) for item in captured]
    gold = [item for item in cleaned if item["kind"] == "COINS"]
    if not gold:
        return cleaned
    remaining = [item for item in cleaned if item["kind"] != "COINS"]
    coins = {**gold[0], "amount": sum(item["amount"] for item in gold)}
    if len(gold) > 1:
        coins.pop("native_type", None)
        note("combine_original_gold_portions", location, row, portions=[item["amount"] for item in gold],
             amount=coins["amount"])
    return [coins, *remaining]


def _cracked_shop_rooms(floor: dict, runtime: dict) -> list[dict]:
    ox, oy = floor["native"]["origin"]
    cracked_walls = [(tile["x"] - ox, tile["y"] - oy) for tile in _rows(runtime.get("tiles"))
                     if type_key(tile.get("name") or "") == "shopwallcracked"]
    sealed_rooms = []
    for room in floor["rooms"]:
        if room["type"] != "SHOP":
            continue
        left, top = room["x"] - 1, room["y"] - 1
        right, bottom = left + room["width"] + 1, top + room["height"] + 1
        if any(left <= x <= right and top <= y <= bottom and (x in (left, right) or y in (top, bottom))
               for x, y in cracked_walls):
            sealed_rooms.append(room)
    return sealed_rooms


def _shop_discount(offer: dict, keeper: dict, sealed_rooms: list[dict]) -> str | None:
    # In the original InitialItems.lua, glass shops and sealed normal shops
    # halve base price before PriceTag.lua applies the All Zones multiplier.
    keeper_type = type_key(keeper.get("type") or "")
    keeper_xml = ((keeper.get("components") or {}).get("enemyXMLMapping") or {}).get("id")
    if keeper_type == "shopkeeper3" or keeper_xml == 602:
        return "glass_shop"
    if any(room["x"] <= offer["x"] < room["x"] + room["width"]
           and room["y"] <= offer["y"] < room["y"] + room["height"] for room in sealed_rooms):
        return "sealed_shop"
    return None


def _stock_identity(drop: dict) -> str:
    return type_key(_identity(_supported_drop(drop) or drop)).removeprefix("item")


def _shop_price(base_price: int, *, discount: str | None = None) -> int:
    divisor = {"glass_shop": 4, "sealed_shop": 4, "medic": 20}.get(discount, 2)
    # Every floor here is Zone 1 in All Zones. Round once after both factors.
    return (5 * base_price + divisor - 1) // divisor


def _shelf_replacement_key(drop: dict) -> str:
    identity = _stock_identity(drop)
    if drop.get("kind") == "BOMB" and drop.get("amount") == 3:
        return "bomb3"
    return identity


def needs_arena_shop_balance(drop: dict) -> bool:
    """Whether an offer payload is replaced by the current Arena shelf rules."""
    return _shelf_replacement_key(drop) in _ARENA_SHELF_REPLACEMENTS


def _balanced_shelf_price(offer: dict, original_key: str, replacement: dict,
                          sealed_rooms: list[dict], keeper: dict, medic_shelf: bool,
                          repriced_by_cleaning: bool) -> int:
    base_price = _SHOP_BASE_PRICES[_stock_identity(replacement)]
    if type_key(keeper.get("type") or "") == "medic":
        return _shop_price(base_price, discount="medic")
    if discount := _shop_discount(offer, keeper, sealed_rooms):
        return _shop_price(base_price, discount=discount)

    # Cleaned packs omit the keeper and price tag IDs. For ordinary offers the
    # original item and effective price still encode the half-price multiplier.
    original_base = _SHOP_BASE_PRICES[original_key]
    old_bases = {original_base}
    if original_key == "bomb3" and _stock_identity(offer["drop"]) != "bomb3":
        old_bases.add(_SHOP_BASE_PRICES["bomb"])
    if medic_shelf and not keeper and (repriced_by_cleaning
            or offer["price"] in {_shop_price(base, discount="medic") for base in old_bases}):
        return _shop_price(base_price, discount="medic")
    if offer["price"] in {_shop_price(base, discount="glass_shop") for base in old_bases}:
        return _shop_price(base_price, discount="glass_shop")
    return _shop_price(base_price)


def apply_arena_shop_balance(floor: dict, *, native_floor: dict | None = None,
                             cleaning_changes: list[dict] | None = None) -> dict:
    """Apply the current ordinary gold shelf rules without altering the input floor."""
    pricing_floor = floor if native_floor is None else native_floor
    runtime = pricing_floor.get("native", {}).get("runtime", {})
    sealed_rooms = _cracked_shop_rooms(pricing_floor, runtime) if runtime.get("tiles") else []
    native_keepers = {row["id"]: row for row in _rows(runtime.get("entities"))}
    original_offers = {row["id"]: row for row in pricing_floor["shop_stock"]}
    # InitialItems.lua places the Medic offer two tiles south of the holder
    # and applies a 0.1 price multiplier. Older packs retain its position in
    # the cleaning audit despite removing the NPC and its native price tag.
    medic_shelves = set()
    repriced = set()
    for change in cleaning_changes or ():
        if change["code"] == "remove_special_npc" and type_key(change["original"]) == "medic":
            x, y = change["at"]
            medic_shelves.add((x, y + 2))
        elif change["code"] == "reprice_changed_offer" and change["location"] == "shop_stock":
            repriced.add(change["id"])
    stock = []
    for offer in floor["shop_stock"]:
        if (offer.get("currency") == "gold" and offer.get("shop") == "ordinary"
                and offer.get("interaction") == "walk_on" and type(offer.get("price")) is int
                and offer["price"] >= 0 and needs_arena_shop_balance(offer["drop"])):
            original = original_offers.get(offer["id"], {})
            keeper = native_keepers.get(original.get("shopkeeper_id"), {})
            key = _shelf_replacement_key(offer["drop"])
            replacement = _ARENA_SHELF_REPLACEMENTS[key].copy()
            price = _balanced_shelf_price(offer, key, replacement, sealed_rooms, keeper,
                                          pos_of(offer) in medic_shelves, offer["id"] in repriced)
            offer = {**offer, "drop": replacement, "price": price}
        stock.append(offer)
    return {**floor, "shop_stock": stock}


def _sale_drop(offer: dict, runtime: dict, native_entities: dict, sealed_rooms: list[dict], note) -> tuple[dict, int]:
    drop = offer["drop"]
    original = _stock_identity(drop)
    contents = _rows(offer.get("native_contents"))
    if original.startswith(("chest", "crate")) and len(contents) == 1:
        captured = next(iter(contents))
        if isinstance(captured, str):
            captured = {"type": captured}
        elif type(captured) is int:
            captured = native_entities.get(captured)
        if isinstance(captured, dict) and isinstance(captured.get("type"), str):
            drop = _drop(captured, runtime)
            note("resolve_priced_container_payload", "shop_stock", offer,
                 original=_identity(offer["drop"]), cargo=_identity(drop), price=offer["price"])
    cleaned = _clean_drop(drop, note, "shop_stock", offer, price=offer["price"], allow_coins=False)
    if original == _stock_identity(cleaned):
        return cleaned, offer["price"]
    if cleaned["native_type"] == "ShovelBasic":
        note("choose_priced_shovel", "shop_stock", offer, original="ShovelBasic", replacement="ShovelTitanium")
        cleaned = {"kind": "SHOVEL", "native_type": "ShovelTitanium"}
    base_price = _SHOP_BASE_PRICES[_stock_identity(cleaned)]
    keeper = native_entities.get(offer.get("shopkeeper_id"), {})
    discount = _shop_discount(offer, keeper, sealed_rooms)
    price = _shop_price(base_price, discount=discount)
    note("reprice_changed_offer", "shop_stock", offer, original=_identity(offer["drop"]),
         replacement=cleaned["native_type"], original_price=offer["price"], base_price=base_price,
         discount=discount, price=price)
    return cleaned, price


def _clean_floor(floor: dict, *, retire_travel_runes: bool = True) -> tuple[dict, list[dict]]:
    floor = deepcopy(floor)
    audit = []

    def note(code, location, row, **details):
        audit.append({"code": code, "location": location, "id": row.get("id"),
                      "at": [row.get("x"), row.get("y")], **details})

    native = floor["native"]
    original = native["opening"]
    opening = {field: value for field, value in original.items() if field in _OPENING_FIELDS}
    opening["entry_context"] = {"kind": "arena_fixed_normal_opening", "preceding_play_context_verified": False}
    opening["entry_reason"] = "ARENA_FIXED_NORMAL"
    if (type(opening.get("song_end_beat")) is not int or type(opening.get("beat")) is not int
            or opening["song_end_beat"] - opening["beat"] != floor["max_beats"]):
        raise ValueError(f"1-{floor['depth']} needs an attested full Zone 1 chart")
    if not isinstance(opening.get("song_end_evidence"), dict):
        raise ValueError(f"1-{floor['depth']} lacks song-end evidence")
    opening["visible"] = []
    opening["explored"] = []
    for slot in _SUPPORTED_KINDS:
        current = opening["player"].get(slot.lower())
        if current is not None and equipment(current, slot) is None:
            raise ValueError(f"unsupported captured opening slot {slot} on 1-{floor['depth']}")

    clean_objects = []
    for row in floor["objects"]:
        key = type_key(_identity(row))
        if key == "walltorch":
            clean_objects.append(row)
        elif key.startswith(_SHRINE_NAMES):
            note("remove_shrine_or_transaction", "objects", row, original=_identity(row))
        else:
            note("remove_auxiliary_native_object", "objects", row, original=_identity(row))
    floor["objects"] = clean_objects

    clean_enemies = []
    for row in floor["enemies"]:
        native_id = row.get("native_id")
        identity = _identity(row)
        if row.get("npc") and native_id != 600:
            note("remove_special_npc", "enemies", row, original=identity)
            continue
        if native_id == 600:
            row["awake"] = False
        if native_id not in DEFINITIONS:
            raise ValueError(f"uncovered combat enemy on 1-{floor['depth']}: {identity}")
        if native_id in MIMIC_DISGUISES:
            row["contents"] = _clean_container_drops(row, note, "mimic")
            row.pop("drop", None)
        clean_enemies.append(row)
    floor["enemies"] = clean_enemies
    floor["shopkeepers"] = [row for row in clean_enemies if row["native_id"] == 600]

    clean_traps = []
    travel_pairs = Counter()
    if not retire_travel_runes:
        travel_pairs.update(key for row in floor["traps"] if (key := _travel_rune_key(row)) is not None)
    for row in floor["traps"]:
        if retire_travel_runes and is_travel_rune(row):
            note("remove_travel_rune", "traps", row,
                 original=row.get("entity_type", row.get("type", row.get("rawType"))))
            continue
        kind = row["type"]
        if kind.startswith("NATIVE_TRAP_") and travel_pairs[_travel_rune_key(row)] != 2:
            note("remove_uncovered_trap", "traps", row, original=row.get("entity_type", kind))
        else:
            clean_traps.append(row)
    floor["traps"] = clean_traps

    clean_ground = []
    for row in floor["ground_items"]:
        if _special_item(_identity(row)):
            note("remove_special_ground_object", "ground_items", row, original=_identity(row))
            continue
        drop = _clean_drop(row, note, "ground_items", row)
        clean_ground.append({"x": row["x"], "y": row["y"], "id": row.get("id"), **drop})
    floor["ground_items"] = clean_ground

    clean_stock = []
    runtime = native.get("runtime", {})
    native_entities = {row["id"]: row for row in _rows(runtime.get("entities"))}
    sealed_rooms = _cracked_shop_rooms(floor, runtime)
    for offer in floor["shop_stock"]:
        price = offer.get("price")
        if (offer.get("currency") != "gold" or offer.get("shop") != "ordinary"
                or offer.get("interaction") != "walk_on" or type(price) is not int or price < 0):
            note("remove_special_offer", "shop_stock", offer, currency=offer.get("currency"),
                 original=_identity(offer.get("drop") or {}))
            continue
        drop, price = _sale_drop(offer, runtime, native_entities, sealed_rooms, note)
        clean_stock.append({"x": offer["x"], "y": offer["y"], "id": offer["id"], "price": price,
                            "currency": "gold", "shop": "ordinary", "drop": drop, "interaction": "walk_on"})
    floor["shop_stock"] = clean_stock

    for container in floor["chests"]:
        if container.get("locked"):
            note("unlock_uncovered_container", "chests", container, original=_identity(container))
            container["locked"] = False
            container["native_type"] = "ChestRed"
        container["contents"] = _clean_container_drops(container, note, "chests")
        container["drop"] = container["contents"][0]

    for room in floor["rooms"]:
        if any(word in str(room.get("type", "")).casefold() for word in ("shrine", "secret_shop")):
            note("normalize_room_annotation", "rooms", room, original=room["type"])
            room.update(type="SECRET", raw_type=2)

    ox, oy = native["origin"]
    tiles = [list(row) for row in floor["tiles"]]
    tile_ids = native.get("tile_ids") or [[None] * floor["width"] for _ in tiles]
    runtime_tiles = []
    for record in _rows(native.get("runtime", {}).get("tiles")):
        x, y = record["x"] - ox, record["y"] - oy
        if not (0 <= x < floor["width"] and 0 <= y < floor["height"]):
            raise ValueError("native terrain cell outside captured bounds")
        runtime = {key: value for key, value in record.items() if key in _TILE_FIELDS}
        name = type_key(runtime.get("name") or "")
        if "shrine" in name or "transactiontile" in name or "diamond" in name:
            note("normalize_special_tile", "terrain", {"id": runtime.get("id"), "x": x, "y": y},
                 original=runtime.get("name"))
            if runtime.get("solid", tiles[y][x] not in WALKABLE) is False:
                tiles[y][x] = "."
                runtime.update(name="Floor", id=185, solid=False)
            else:
                tiles[y][x] = "d"
                runtime.update(name="DirtWall", id=113, solid=True)
            tile_ids[y][x] = runtime["id"]
        if tiles[y][x] == "k":
            note("normalize_uncovered_door", "terrain", {"id": runtime.get("id"), "x": x, "y": y},
                 original=runtime.get("name"))
            vertical = "vertical" in name
            tiles[y][x] = "+"
            runtime.update(name="DoorVertical" if vertical else "DoorHorizontal", id=169 if vertical else 161, solid=True)
            tile_ids[y][x] = runtime["id"]
        runtime_tiles.append(runtime)
    if not runtime_tiles or len({pos_of(row) for row in runtime_tiles}) != len(runtime_tiles):
        raise ValueError("Arena opening needs unique captured terrain records")
    floor["tiles"] = ["".join(row) for row in tiles]
    if any(set(row) - _FLOOR_TILES for row in floor["tiles"]):
        raise ValueError(f"uncovered terrain on 1-{floor['depth']}")

    geometry = {}
    for phase in ("loading", "generated"):
        level = native.get(phase, {}).get("level", {})
        geometry[phase] = {"level": {
            "segments": [{"bounds": segment["bounds"]} for segment in _rows(level.get("segments"))],
            **({"borderTile": level["borderTile"]} if "borderTile" in level else {}),
        }}
    floor["native"] = {"origin": [ox, oy], "tile_ids": tile_ids, "opening": opening,
                       "runtime": {"tiles": runtime_tiles}, **geometry}

    return floor, audit


def _digest_json(value) -> str:
    return sha256(json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False, allow_nan=False)
                          .encode("utf-8")).hexdigest()


def _valid_opening_id(opening_id) -> bool:
    return (isinstance(opening_id, str) and 1 <= len(opening_id) <= 64
            and all(ch.isascii() and (ch.isalnum() or ch in "_-") for ch in opening_id))


def build_arena_opening(native_source: dict, *, opening_id: str, pool: str = "practice",
                        retire_travel_runes: bool = True) -> dict:
    """Create a portable fixture, with an opt-in for reconstructing archived openings."""
    validate_native_level_source(native_source)
    if native_source.get("schema_version") != NATIVE_SCHEMA or not _valid_opening_id(opening_id):
        raise ValueError("expected a native opening source and safe Arena opening ID")
    if pool not in _VALID_POOLS:
        raise ValueError("Arena pool must be formal or practice")
    provenance = native_source["provenance"]
    if (provenance.get("stage") != "runtime_opening" or provenance.get("classic") is not True
            or provenance.get("difficulty") != "normal" or provenance.get("amplified") is not False
            or provenance.get("synchrony") is not False or provenance.get("build") not in _ORIGINAL_BUILD
            or provenance.get("unlock_state") is None or len(native_source["floors"]) != 3):
        raise ValueError("Arena requires three attested no-DLC original Cadence openings")
    if pool == "formal" and (provenance.get("entry_context") != "fixed_openings" or not provenance.get("oracle")):
        raise ValueError("formal Arena pool requires the private isolated fixed-opening sampler")
    if any(issue.get("blocking", True) for issue in native_source["unsupported"]):
        raise ValueError("unresolved original opening blocks Arena cleaning")

    floors, audits = [], {}
    for native_floor in native_source["floors"]:
        floor, audit = _clean_floor(native_floor, retire_travel_runes=retire_travel_runes)
        floors.append(floor)
        audits[str(floor["depth"])] = audit

    gaps = native_source["unsupported"]
    if retire_travel_runes:
        gaps = _without_travel_rune_gaps(gaps)
    source = {"schema_version": NATIVE_SCHEMA, "provenance": deepcopy(provenance),
              "unsupported": deepcopy(gaps), "floors": floors,
              "arena_clean": {"policy": ENTRY_POLICY, "opening_id": opening_id, "pool": pool}}
    result = {"schema_version": ARENA_SCHEMA, "opening_id": opening_id, "pool": pool, "source": source,
              "cleaning": {"source_sha256": _digest_json(native_source), "changes": audits}}
    return _validate_arena_opening(result)


def _arena_source(opening: dict) -> dict:
    if (not isinstance(opening, dict) or opening.get("schema_version") != ARENA_SCHEMA
            or not _valid_opening_id(opening.get("opening_id")) or opening.get("pool") not in _VALID_POOLS):
        raise ValueError(f"expected {ARENA_SCHEMA}")
    source = opening.get("source")
    policy = source.get("arena_clean") if isinstance(source, dict) else None
    if (not isinstance(policy, dict) or policy.get("opening_id") != opening["opening_id"]
            or policy.get("pool") != opening["pool"]):
        raise ValueError("Arena source identity disagrees with the opening")
    return source


def _validate_arena_source(source: dict, *, allow_legacy: bool) -> dict:
    if not isinstance(source, dict) or source.get("schema_version") != NATIVE_SCHEMA or "acquired_openings" in source:
        raise ValueError("invalid Arena native source")
    validate_native_level_source(source)
    policy = source.get("arena_clean")
    if (not isinstance(policy, dict) or not _valid_opening_id(policy.get("opening_id"))
            or policy.get("pool") not in _VALID_POOLS or len(source["floors"]) != 3):
        raise ValueError("invalid Arena source policy")
    legacy = allow_legacy and policy.get("policy") == LEGACY_ENTRY_POLICY
    if policy.get("policy") != ENTRY_POLICY and not legacy:
        raise ValueError("Arena opening requires the current entry policy")
    for floor in source["floors"]:
        _validate_clean_floor(floor, legacy=legacy)
    return policy


def _validate_arena_opening(opening: dict, *, allow_legacy: bool = False) -> dict:
    _validate_arena_source(_arena_source(opening), allow_legacy=allow_legacy)
    return opening


def _validate_starting_equipment(floor: dict) -> None:
    player = floor["native"]["opening"].get("player")
    if not isinstance(player, dict) or any(type(player.get(field)) is not int or player[field] != 6
                                           for field in ("hp", "max_hp")):
        raise ValueError("Arena Cadence must start with 6 half-hearts of health")
    for slot in _SUPPORTED_KINDS:
        identity = player.get(slot.lower())
        if identity is None:
            continue
        item = equipment(identity, slot)
        if item is None or not _equipment_allowed(item):
            raise ValueError(f"Arena Cadence starts with forbidden {slot.lower()}")
        if slot == "WEAPON":
            item.ammunition(player.get("weapon_ammo"))


def _validate_clean_floor(floor: dict, *, legacy: bool = False) -> None:
    travel_pairs = Counter(key for row in floor["traps"] if (key := _travel_rune_key(row)) is not None)
    if (floor["native"]["opening"].get("entry_reason") != "ARENA_FIXED_NORMAL"
            or any(set(row) - _FLOOR_TILES for row in floor["tiles"])
            or any(type_key(_identity(row)) != "walltorch" for row in floor["objects"])
            or any(row["type"].startswith("NATIVE_TRAP_") and travel_pairs[_travel_rune_key(row)] != 2
                   for row in floor["traps"])
            or floor["native"].get("turns") or floor["native"].get("transitions")):
        raise ValueError(f"1-{floor['depth']} is not a clean Arena floor")
    drops = list(floor["ground_items"])
    if not legacy:
        _validate_starting_equipment(floor)
        if floor["native"]["runtime"].get("entities"):
            raise ValueError("Arena floor retains original runtime entities")
    for offer in floor["shop_stock"]:
        if (offer.get("currency") != "gold" or offer.get("shop") != "ordinary"
                or offer.get("interaction") != "walk_on" or type(offer.get("price")) is not int
                or offer["price"] < 0 or not legacy and offer.get("native_contents")):
            raise ValueError("Arena stock must be ordinary gold-priced walk-on stock")
        drop = offer.get("drop")
        if not legacy and isinstance(drop, dict) and drop.get("kind") == "COINS":
            raise ValueError("Arena stock must deliver an item")
        drops.append(drop)
    for chest in floor["chests"]:
        contents = chest.get("contents")
        if (chest.get("locked") or not isinstance(contents, list) or not contents
                or contents[0] != chest.get("drop") or any(not isinstance(item, dict) for item in contents)
                or any(item.get("kind") == "COINS" for item in contents[1:])):
            raise ValueError("Arena container must have supported, unlocked payloads and one reconciled gold pile")
        drops.extend(contents)
    for enemy in floor["enemies"]:
        if (enemy.get("npc") and enemy.get("native_id") != 600) or enemy.get("native_id") not in DEFINITIONS:
            raise ValueError("Arena floor has uncovered enemy interactions")
        if enemy["native_id"] in MIMIC_DISGUISES:
            if (not isinstance(enemy.get("contents"), list) or not enemy["contents"]
                    or not legacy and "drop" in enemy):
                raise ValueError("Arena mimic must have supported cargo")
            drops.extend(enemy["contents"])
    if (any((resolved := _supported_drop(drop)) is None or resolved["kind"] != drop["kind"] for drop in drops)
            if legacy else any(not _arena_drop_allowed(drop) for drop in drops)):
        raise ValueError("Arena floor has an uncovered item")
    if any("shrine" in type_key(str(row.get("name") or ""))
           for row in floor["native"]["runtime"]["tiles"]):
        raise ValueError("Arena floor terrain retains a shrine appearance")


def load_arena_opening(path: str | Path, *, allow_legacy: bool = False) -> dict:
    """Load an offline Arena opening package without starting the original executable."""
    return _validate_arena_opening(json.loads(Path(path).read_text(encoding="utf-8-sig")), allow_legacy=allow_legacy)

# Relative corner formations measured in original build 4.2.1-b5713.
# The two 1-2 templates have the same four enemies with different placements.
# The original song capture for that template did not attach the bat RNG
# components. The corresponding native bat states come from the trap capture.
_PENALTY_FORMATIONS = {
    "2": {
        "TRAPDOOR": (
            ("Ghost", 11, -2, -2, 1, 2, None),
            ("Dragon", 402, 2, -2, 4, 10, (1057487, 7489628, 10661582)),
            ("Skeleton", 3, -2, 2, 1, 2, None),
            ("Bat", 6, 2, 2, 1, 2, (6914755, 3853258, 11674795)),
        ),
        "SONG_END": (
            ("Skeleton", 3, -2, -2, 1, 2, None),
            ("Ghost", 11, 2, -2, 1, 2, None),
            ("Bat", 6, -2, 2, 1, 2, (6914755, 3853258, 11674795)),
            ("Dragon", 402, 2, 2, 4, 10, (1057487, 7489628, 10661582)),
        ),
    },
    "3": {
        "SONG_END": (
            ("Bat2", 7, -2, -2, 1, 3, (9022435, 5414807, 2203541)),
            ("Skeleton2", 4, 2, -2, 2, 3, None),
            ("BatMiniboss2", 401, -2, 2, 3, 15, (16179438, 8840382, 5909270)),
            ("Ghost", 11, 2, 2, 1, 2, None),
        ),
    },
}
_PENALTY_FORMATIONS["3"]["TRAPDOOR"] = _PENALTY_FORMATIONS["3"]["SONG_END"]

_STONE_PERIMETER = tuple((x, y) for y in range(-3, 4) for x in range(-3, 4) if max(abs(x), abs(y)) == 3)


def _penalty_floor(baseline: dict, reason: str) -> dict:
    floor = deepcopy(baseline)
    spawn_x, spawn_y = floor["spawn"]
    native = floor["native"]
    ox, oy = native["origin"]
    runtime_tiles = {(row["x"] - ox, row["y"] - oy): row for row in native["runtime"]["tiles"]}
    opening = native["opening"]
    opening["entry_context"] = {"kind": "arena_mapped_original_penalty_room",
                                "preceding_play_context_verified": False}
    opening["entry_reason"] = reason
    tiles = [list(row) for row in floor["tiles"]]
    formation = _PENALTY_FORMATIONS[str(floor["depth"])][reason]
    perimeter = {(spawn_x + dx, spawn_y + dy) for dx, dy in _STONE_PERIMETER}
    corners = {(spawn_x + dx, spawn_y + dy) for dx, dy in _PENALTY_CORNERS}
    interiors = {(spawn_x + dx, spawn_y + dy) for dy in range(-2, 3) for dx in range(-2, 3)}
    occupied = {pos_of(row) for row in floor["enemies"]}
    if (not perimeter <= runtime_tiles.keys() or occupied & corners
            or any(tiles[y][x] != "." for x, y in interiors)
            or tuple(floor["stairs"]) in perimeter | interiors):
        raise ValueError(f"1-{floor['depth']} cannot place the sampled penalty room at the original spawn")
    # A native penalty replaces the spawn-wall geometry for its own fight.
    # Preserve original cells and torch records so the full zone remains
    # traversable after the four local guards are defeated.
    opening["arena_penalty_restore"] = [
        {"x": x, "y": y, "tile": tiles[y][x], "appearance": runtime_tiles[x, y].copy()}
        for x, y in sorted(perimeter)
    ]
    floor["objects"] = [row for row in floor["objects"] if pos_of(row) not in perimeter]
    for x, y in perimeter:
        tiles[y][x] = "s"
        runtime_tiles[x, y].update(name="StoneWall", id=444, solid=True)
        native["tile_ids"][y][x] = 444
    floor["tiles"] = ["".join(row) for row in tiles]

    guards = [row["id"] for row in floor["enemies"] if row.get("is_boss")]
    next_id = max((row["id"] for row in floor["enemies"]), default=0) + 1
    penalty_ids = []
    for offset, (name, native_id, dx, dy, hp, gold, rng) in enumerate(formation):
        enemy_id = next_id + offset
        penalty_ids.append(enemy_id)
        enemy = {"id": enemy_id, "native_id": native_id, "native_type": name,
                 "x": spawn_x + dx, "y": spawn_y + dy, "hp": hp, "max_hp": hp,
                 "base_gold": gold, "is_boss": hp >= 3, "awake": True, "beat_delay": 0, "facing": 3}
        if rng is not None:
            enemy["random_state"] = list(rng)
        floor["enemies"].append(enemy)
    if guards:
        opening.setdefault("exit_locks", [{"pos": floor["stairs"], "guards": guards}])
    opening["arena_penalty_guards"] = penalty_ids
    return floor


def _prepare_entry(floor: dict, torch_name: str | None) -> dict:
    """Recompute the opening fog and illumination from the cleaned entities and carried torch."""
    floor = deepcopy(floor)
    native = floor["native"]
    opening = native["opening"]
    spawn = tuple(opening["spawn"])
    cadence = Cadence(*spawn)
    cadence.torch = equipment(torch_name, "TORCH")
    board = Floor(depth=floor["depth"], origin=tuple(native["origin"]), max_beats=floor["max_beats"],
                  spawn=spawn, tiles=[list(row) for row in floor["tiles"]], rooms=floor["rooms"],
                  traps=floor["traps"], chests=floor["chests"], ground_items=floor["ground_items"],
                  stock=floor["shop_stock"], enemies=[
                      NativeClassicSimulator._enemy_from_input(row, opening["beat"]) for row in floor["enemies"]],
                  wall_gold={}, active_bombs=[], opening=opening, native=native)
    sight = ClassicVisibility(board, cadence)
    ox, oy = board.origin
    torches = [pos_of(row) for row in floor["objects"]]
    for row in native["runtime"]["tiles"]:
        pos = row["x"] - ox, row["y"] - oy
        ambient = sum(_radial_light(pos, torch, 0, 1088) for torch in torches)
        row["light"] = ambient + sight._dynamic_light(pos, spawn)
    if not sight.initialize(spawn) or not sight.native_light_recorded:
        raise ValueError("Arena opening light could not be reproduced")
    sight.refresh(spawn)
    opening["visible"] = coordinates(sight.visible)
    opening["explored"] = deepcopy(opening["visible"])
    return floor


class ArenaCleanSimulator(NativeClassicSimulator):
    """The strict Classic reducer with predeclared Arena-only entry and shelf rules."""

    neutral_market = True
    fists_can_attack = False
    stage = "classic"

    def __init__(self, source: dict, *, bot_name: str, start_floor: int, allow_legacy: bool = False,
                 rules_version: str | None = None, cleaning_changes: dict[str, list[dict]] | None = None):
        policy = _validate_arena_source(source, allow_legacy=allow_legacy)
        self.opening_id = policy["opening_id"]
        self.arena_pool = policy["pool"]
        self.entry_policy = policy["policy"]
        if self.entry_policy == LEGACY_ENTRY_POLICY:
            if rules_version not in (None, LEGACY_CLASSIC_RULES_VERSION):
                raise ValueError("historical Arena entries require the original Classic rules")
            self.rules_version = LEGACY_CLASSIC_RULES_VERSION
        else:
            self.rules_version = CLASSIC_RULES_VERSION if rules_version is None else rules_version
        self._cleaning_changes = cleaning_changes or {}
        self.fists_can_attack = self.rules_version not in (
            *CLASSIC_RULES_VERSIONS, V9_RULES_VERSION, *BALANCED_STAGE_RULES_VERSIONS,
        )
        self._grab_hazard_cover = self.rules_version in (
            V4_CLASSIC_RULES_VERSION, V5_CLASSIC_RULES_VERSION, V6_CLASSIC_RULES_VERSION,
            V14_RULES_VERSION, V15_RULES_VERSION, V16_RULES_VERSION, V17_RULES_VERSION,
        )
        self._dagger_throw_rule = self._grab_hazard_cover or self.rules_version in (
            DAGGER_CLASSIC_RULES_VERSION, V12_RULES_VERSION, V13_RULES_VERSION,
        )
        observation_version = (PLAYER_OBSERVATION_VERSION if self.rules_version in (
            V5_CLASSIC_RULES_VERSION, V6_CLASSIC_RULES_VERSION, V15_RULES_VERSION, V16_RULES_VERSION, V17_RULES_VERSION,
        ) else BOUNCE_FEEDBACK_OBSERVATION_VERSION)
        super().__init__({**source, "start_floor": start_floor}, bot_name=bot_name,
                         player_observation_version=observation_version)

    def _prepared_floor(self, index: int, *, floor: dict | None = None) -> dict:
        original = self._floor_data[index] if floor is None else floor
        if self.rules_version in _RUNE_FREE_RULES_VERSIONS:
            # Sealed layouts still use the original trap occupancy to place staged enemies.
            original = {**original, "traps": [row for row in original["traps"] if not is_travel_rune(row)]}
        if self.rules_version in (BALANCED_CLASSIC_RULES_VERSION, DAGGER_CLASSIC_RULES_VERSION,
                                  V4_CLASSIC_RULES_VERSION, V5_CLASSIC_RULES_VERSION, V6_CLASSIC_RULES_VERSION,
                                  *BALANCED_STAGE_RULES_VERSIONS):
            original = apply_arena_shop_balance(original, cleaning_changes=self._cleaning_changes.get(str(index + 1)))
        torch = original["native"]["opening"]["player"].get("torch")
        if index != self._start_index:
            torch = self.player.torch.name if self.player.torch else None
        return _prepare_entry(original, torch)

    def _load_floor(self, index: int) -> None:
        original = self._floor_data[index]
        self._floor_data[index] = self._prepared_floor(index)
        try:
            super()._load_floor(index)
        finally:
            self._floor_data[index] = original

    def _verified_next_floor(self, current_action: str) -> dict:
        index = self.depth.depth
        reason = self._transition
        if reason in _PENALTY_TYPES:
            self._floor_data[index] = _penalty_floor(self._floor_data[index], reason)
        following = self._floor_data[index]["native"]["opening"]
        return {**following, "entry_reason": reason}

    def _kill(self, enemy, cause: str) -> None:
        super()._kill(enemy, cause)
        opening = self.depth.opening
        guards = opening.get("arena_penalty_guards", ())
        if enemy.id not in guards or any(other.id in guards for other in self.depth.enemies):
            return
        # Restore untouched original cells. Walls dug or blasted during the
        # fight stay dug. Restoration never changes player resources.
        for row in opening["arena_penalty_restore"]:
            pos = pos_of(row)
            tile = row["tile"]
            if self.depth.tile_at(pos) == "s" and tile != "s":
                appearance = row["appearance"]
                self._change_tile(pos, tile, "ARENA_PENALTY_ROOM_OPENED")
                self._visibility._tile_appearances[pos] = tile, appearance["name"]
                self._visibility._native_opaque[pos] = appearance.get("solid", tile not in WALKABLE)
        self._emit("ARENA_PENALTY_CLEARED", self.player.pos, perceived=True)

    def replay(self) -> dict:
        result = super().replay()
        if self.rules_version in _RUNE_FREE_RULES_VERSIONS:
            result["meta"]["source_gaps"] = _without_travel_rune_gaps(result["meta"]["source_gaps"])
        result["meta"].update(mode="classic_arena_clean", arena_clean=True, opening_id=self.opening_id,
                              arena_pool=self.arena_pool, entry_policy=self.entry_policy,
                              evidence_status="arena_clean_opening")
        if self.rules_version != LEGACY_CLASSIC_RULES_VERSION:
            result["meta"].update(stage=self.stage, rules_version=self.rules_version)
        return result

    def _open_chest(self, chest: dict, *, explosive: bool = False) -> None:
        super()._open_chest(chest, explosive=explosive)
        if chest not in self.depth.chests:
            for item in chest["contents"][1:]:
                self._drop_at(pos_of(chest), item)

    def _blocked_travel_rune(self, pos: tuple[int, int], native_type: str) -> None:
        self._emit("TRAVEL_RUNE_BLOCKED", pos, native_type=native_type, perceived=True)

    def _blast_shop_stock(self, area: list[tuple[int, int]]) -> None:
        # Gold-priced stands are fixed fixtures. Explosions have no effect
        # on sale items and cannot turn an unbought item into a free drop.
        pass


@cache
def _staged_simulator():
    from .encounter_final_v4 import filtered_enemies, plan_final_v4
    from .encounter_final_v5 import prepare_final_v5, prepare_final_v6, prepare_final_v7, yellow_swap_count
    from .encounter_placements_v7 import plan_mid_v7
    from .encounter_placements_v11 import replace_final_mirrors
    from .encounter_reinforcements import add_reinforcements, expand_encounters
    from .final_inward_plates import inward_plate_reward, inward_plates, select_inward_plates, supplements_inward_plates
    from .encounter_roster import (
        EXPANDED_STAGE_RULES_VERSION, FINAL_V4_RULES_VERSION, FINAL_V5_RULES_VERSION, FINAL_V6_RULES_VERSION,
        LEGACY_STAGE_RULES_VERSION, V7_LAYOUT_RULES_VERSIONS, V8_ROSTER_RULES_VERSIONS, V11_RULES_VERSION,
        filter_v8_native_roster, place_encounters, rules_version_for_stage,
        supports_stage_rules_version,
    )
    from .hidden_encounters import HiddenEncounterMixin, create_encounter_enemy

    class StagedArenaSimulator(HiddenEncounterMixin, ArenaCleanSimulator):
        def __init__(self, source: dict, *, bot_name: str, start_floor: int, stage: str,
                     rules_version: str | None, yellow_to_black: int | None,
                     cleaning_changes: dict[str, list[dict]] | None):
            self.stage = stage
            self.rules_version = rules_version_for_stage(stage) if rules_version is None else rules_version
            if not supports_stage_rules_version(stage, self.rules_version):
                raise ValueError(f"unsupported staged Arena rules {self.rules_version!r}")
            encounter_version = (V9_RULES_VERSION if self.rules_version in BALANCED_STAGE_RULES_VERSIONS
                                 else self.rules_version)
            self._final_v4 = stage == "final" and encounter_version == FINAL_V4_RULES_VERSION
            self._final_stones = stage == "final" and self.rules_version in (
                V11_RULES_VERSION, V12_RULES_VERSION, V13_RULES_VERSION, V14_RULES_VERSION, V15_RULES_VERSION,
                V16_RULES_VERSION, V17_RULES_VERSION,
            )
            self._mid_v7_layout = stage == "mid" and encounter_version in V7_LAYOUT_RULES_VERSIONS
            self._v8_roster = encounter_version in V8_ROSTER_RULES_VERSIONS
            self._prepare_final_roster = {
                FINAL_V5_RULES_VERSION: prepare_final_v5, FINAL_V6_RULES_VERSION: prepare_final_v6,
                **dict.fromkeys(V7_LAYOUT_RULES_VERSIONS, prepare_final_v7),
            }.get(encounter_version) if stage == "final" else None
            if yellow_to_black is not None and self._prepare_final_roster is None:
                raise ValueError("yellow skeleton conversions apply only to final games using V5 or later rules")
            self._requested_yellow_swaps = yellow_to_black
            self._yellow_swaps = None
            self._encounter_placements = None
            self._inward_plates_pending = self.rules_version == V17_RULES_VERSION
            self._inward_plates = None
            super().__init__(source, bot_name=bot_name, start_floor=start_floor, rules_version=self.rules_version,
                             cleaning_changes=cleaning_changes)

        def _prepared_floor(self, index: int) -> dict:
            if self._inward_plates_pending:
                if supplements_inward_plates(self.source):
                    self._inward_plates = select_inward_plates(self.seed, self._plate_candidate_floors())
                self._inward_plates_pending = False
            current, encounters = self._staged_floor(index, self._floor_data[index])
            floor = super()._prepared_floor(index, floor=current)
            floor["enemies"].extend(encounters)
            if self._inward_plates is not None:
                depth, center = self._inward_plates
                if floor["depth"] == depth:
                    floor["traps"].extend(inward_plates(center))
                    floor["ground_items"].append(inward_plate_reward(self.seed, center))
            return floor

        def _plate_candidate_floors(self):
            # Base the choice on the sealed floors. Penalty entry changes the
            # spawn room only, which is excluded from the plate footprint.
            for index, original in enumerate(self.source["floors"]):
                floor, encounters = self._staged_floor(index, original)
                yield {**floor, "enemies": [*original["enemies"], *floor["enemies"], *encounters]}

        def _staged_floor(self, index: int, entry: dict) -> tuple[dict, tuple[dict, ...]]:
            original = self.source["floors"][index]
            current = entry
            baseline = original
            fixed_guard = None
            if self._prepare_final_roster is not None:
                if self._yellow_swaps is None:
                    self._yellow_swaps = yellow_swap_count(
                        self.source, self._requested_yellow_swaps,
                        include_v8_pools=self._v8_roster,
                    )
                current, baseline, placements, fixed_guard = self._prepare_final_roster(
                    current, original, seed=self.seed, yellow_to_black=self._yellow_swaps,
                )
            else:
                if self._encounter_placements is None:
                    floors = self.source["floors"][:1] if self._final_v4 else self.source["floors"]
                    self._encounter_placements = place_encounters(floors, self.stage)
                    if (self._mid_v7_layout
                            or self.rules_version in (EXPANDED_STAGE_RULES_VERSION, FINAL_V4_RULES_VERSION)):
                        self._encounter_placements = expand_encounters(floors, self.stage, self._encounter_placements)
                placements = self._encounter_placements.get(original["depth"], ())
                if self._final_v4 and original["depth"] > 1:
                    placements = tuple((entry.kind, entry.pos) for entry in plan_final_v4(original))
                    current = filtered_enemies(current)
            reinforce = self.rules_version != LEGACY_STAGE_RULES_VERSION and original["depth"] > 1
            if not placements and not reinforce:
                if self._v8_roster:
                    return filter_v8_native_roster(entry), ()
                return entry, ()

            fields = ("enemies", "traps", "shop_stock", "ground_items", "chests", "objects")
            ids = (row.get("id") for field in fields for row in original[field])
            # Reserve the same four IDs on normal and penalty entries.
            next_id = max((value for value in ids if type(value) is int), default=0) + len(_PENALTY_CORNERS) + 1
            if reinforce:
                # Minibosses have a native light source. Add the extra guard
                # before entry light is computed, using the original map for placement.
                original_count = len(current["enemies"])
                current = add_reinforcements(current, baseline, seed=self.seed, reserved={pos for _, pos in placements},
                                             next_id=next_id + len(placements), fixed_guard_placement=fixed_guard)
                if self._mid_v7_layout:
                    # Generate the V3 ordinary roster first, keeping its original IDs and positions.
                    added = current["enemies"][original_count:]
                    next_id += len(placements) + len(added)
                    placements = plan_mid_v7(baseline, seed=self.seed, reinforcements=added)
            # Finish placement under the sealed layout rules before dropping retired actors.
            # Actor IDs, placement reservations and the local RNG are already settled.
            if self._v8_roster:
                current = filter_v8_native_roster(current)
            beat = current["native"]["opening"]["beat"]
            # Reinforcement generation above still receives the full v10
            # layout, so its reservations, actor ids and random draws are sealed.
            indexed_placements = (replace_final_mirrors(baseline, placements, seed=self.seed)
                                  if self._final_stones and original["depth"] > 1 else
                                  ((offset, kind, pos) for offset, (kind, pos) in enumerate(placements)))
            encounters = tuple(
                create_encounter_enemy(kind, next_id + offset, pos, beat=beat, rules_version=self.rules_version)
                for offset, kind, pos in indexed_placements
            )
            return current, encounters

        def replay(self) -> dict:
            result = super().replay()
            if self._prepare_final_roster is not None:
                result["meta"]["yellow_to_black"] = self._yellow_swaps
            return result

    return StagedArenaSimulator


def make_arena_game(source: dict, *, bot_name: str = "scripted", start_floor: int = 1,
                    allow_legacy: bool = False, stage: str = "classic",
                    rules_version: str | None = None, yellow_to_black: int | None = None) -> ArenaCleanSimulator:
    """Run public or historical Classic rules, or a private competition stage."""
    if stage == "classic":
        if rules_version not in (None, *CLASSIC_RULES_VERSIONS, LEGACY_CLASSIC_RULES_VERSION):
            raise ValueError(f"unsupported classic Arena rules {rules_version!r}")
        if yellow_to_black is not None:
            raise ValueError("yellow skeleton conversions apply only to final games")
        native_source = _arena_source(source)
        return ArenaCleanSimulator(native_source, bot_name=bot_name, start_floor=start_floor,
                                   allow_legacy=allow_legacy, rules_version=rules_version,
                                   cleaning_changes=(source.get("cleaning") or {}).get("changes"))
    if stage not in ("mid", "final") or allow_legacy:
        raise ValueError(f"unsupported Arena stage {stage!r} for this entry policy")
    native_source = _arena_source(source)
    return _staged_simulator()(native_source, bot_name=bot_name, start_floor=start_floor, stage=stage,
                               rules_version=rules_version, yellow_to_black=yellow_to_black,
                               cleaning_changes=(source.get("cleaning") or {}).get("changes"))
