"""Normalized Classic inputs and the independently labeled practice generator."""

from __future__ import annotations

from dataclasses import dataclass, field
import json
from pathlib import Path

from engine.config import ItemKind, Tile
from engine.models import Chest, DepthState, Enemy, ItemDrop, Pos
from referee.dungeon_gen import TreasurePolicy, generate_dungeon

INPUT_SCHEMA = "classic-cadence-zone1/v1"


class UnsupportedCapture(ValueError):
    """The captured run needs rules or state the local kernel cannot represent."""


class CapturedEnemy(Enemy):
    """Expose the recorded base gold to the shared death and drop code."""

    def __init__(self, *, base_gold: int, **fields):
        if type(base_gold) is not int or base_gold < 1:
            raise UnsupportedCapture("enemy base_gold must be a positive, recorded integer")
        self.base_gold = base_gold
        super().__init__(**fields)

    @property
    def stats(self):
        return super().stats._replace(coins=self.base_gold)


class ClassicChest(Chest):
    """Ordinary chest with a known payload, including fixed gold."""

    def __post_init__(self) -> None:
        if isinstance(self.drop, dict):
            self.drop = ItemDrop(**self.drop)


@dataclass
class ShopStock:
    id: str
    x: int
    y: int
    price: int
    drop: ItemDrop

    @property
    def pos(self) -> Pos:
        return self.x, self.y

    def public(self) -> dict:
        item = {"kind": self.drop.kind}
        if self.drop.weapon is not None:
            item["weapon"] = self.drop.weapon
        return {"id": self.id, "x": self.x, "y": self.y, "price": self.price, "drop": item}


@dataclass
class ClassicScenario:
    seed: int
    depths: list[DepthState]
    stock: dict[int, list[ShopStock]]
    source: dict
    wall_gold: dict[int, dict[Pos, int]] = field(default_factory=dict)


def _entity_fields(record: dict) -> dict:
    """Keep record-level provenance outside the engine payload."""
    return {key: value for key, value in record.items() if key != "source"}


def _shop_items(records: list[dict], depth: DepthState) -> list[ShopStock]:
    stock = []
    occupied = {depth.spawn, *(entity.pos for group in
                             (depth.traps, depth.chests, depth.ground_items, depth.enemies, depth.active_bombs)
                             for entity in group)}
    ids = set()
    for record in records:
        fields = _entity_fields(record)
        supported = set(fields) == {"id", "x", "y", "price", "drop"}
        if not supported:
            raise UnsupportedCapture("only individually priced, walk-on ordinary stock is supported")
        drop = ItemDrop(**fields.pop("drop"))
        offer = ShopStock(drop=drop, **fields)
        if (not isinstance(offer.id, str) or not offer.id or offer.id in ids
                or type(offer.price) is not int or offer.price < 1 or drop.kind == ItemKind.COINS
                or offer.pos in occupied or depth.tile_at(offer.pos) != Tile.GROUND):
            raise UnsupportedCapture(f"unsupported ordinary stock {record!r} on floor {depth.depth}")
        occupied.add(offer.pos)
        ids.add(offer.id)
        stock.append(offer)
    return stock


def _wall_coins(records: list[dict], depth: DepthState) -> dict[Pos, int]:
    gold = {}
    for record in records:
        fields = _entity_fields(record)
        if set(fields) != {"x", "y", "amount"}:
            raise UnsupportedCapture(f"invalid wall gold entry on floor {depth.depth}")
        pos = fields["x"], fields["y"]
        amount = fields["amount"]
        if (type(amount) is not int or amount < 1 or pos in gold
                or depth.tile_at(pos) not in (Tile.DIRT_WALL, Tile.STONE_WALL)):
            raise UnsupportedCapture(f"unsupported wall gold {record!r} on floor {depth.depth}")
        gold[pos] = amount
    return gold


def _parse_floor(record: dict) -> tuple[DepthState, list[ShopStock], dict[Pos, int]]:
    fields = _entity_fields(record)
    shop = fields.pop("shop_stock")
    wall_gold = fields.pop("wall_gold", [])
    enemy_records = fields.pop("enemies")
    chest_records = fields.pop("chests")
    for key in ("rooms", "ground_items", "traps", "active_bombs"):
        if key in fields:
            fields[key] = [_entity_fields(item) for item in fields[key]]
    if type(fields["max_beats"]) is not int or fields.get("ambush_quota", 0) != 0:
        raise UnsupportedCapture("each floor needs a beat limit and may not request arena ambushes")
    fields["ambush_quota"] = 0
    depth = DepthState.from_dict(fields)
    depth.enemies = [CapturedEnemy(**_entity_fields(enemy)) for enemy in enemy_records]
    depth.chests = [ClassicChest(**_entity_fields(chest)) for chest in chest_records]
    depth.__post_init__()
    return depth, _shop_items(shop, depth), _wall_coins(wall_gold, depth)


def parse_capture(source: dict, *, allow_fixture: bool = False) -> ClassicScenario:
    """Validate normalized Classic scenario data before launching a bot."""
    try:
        if source["schema_version"] != INPUT_SCHEMA:
            raise UnsupportedCapture(f"expected normalized input {INPUT_SCHEMA!r}")
        provenance = source["provenance"]
        source_kind = provenance["source_kind"]
        if source_kind != "original_game" and not (allow_fixture and source_kind == "test_fixture"):
            raise UnsupportedCapture(f"source kind {source_kind!r} cannot enter capture mode")
        if source["unsupported"] != []:
            raise UnsupportedCapture("capture has unresolved mechanics: "
                                     + json.dumps(source["unsupported"], ensure_ascii=False))
        if (provenance["character"] != "Cadence" or type(provenance["seed"]) is not int
                or not all(provenance[key] for key in ("mode", "build", "evidence"))):
            raise UnsupportedCapture("source needs Classic Cadence mode, build, integer seed, and evidence")
        if source_kind == "original_game" and provenance.get("classic") is not True:
            raise UnsupportedCapture("missing explicit Classic non-DLC, standard difficulty attestation")
        if [floor["depth"] for floor in source["floors"]] != [1, 2, 3]:
            raise UnsupportedCapture("a complete source needs floors 1-1, 1-2, and 1-3 in order")
        parsed = [_parse_floor(record) for record in source["floors"]]
    except UnsupportedCapture:
        raise
    except (AttributeError, KeyError, TypeError, ValueError) as error:
        raise UnsupportedCapture(f"invalid normalized Classic source: {error}") from error
    return ClassicScenario(provenance["seed"], [depth for depth, _, _ in parsed],
                           {depth.depth: stock for depth, stock, _ in parsed}, source,
                           {depth.depth: gold for depth, _, gold in parsed})


def load_capture(path: Path) -> ClassicScenario:
    from referee.classic_simulator.raw_capture import RAW_SCHEMA, normalize_raw_captures, read_raw

    records = read_raw(path)
    if len(records) == 1 and isinstance(records[0], dict) and records[0].get("schema_version") == INPUT_SCHEMA:
        return parse_capture(records[0])
    if not records or any(not isinstance(record, dict) or record.get("schema", record.get("schema_version")) != RAW_SCHEMA
                          for record in records):
        raise UnsupportedCapture(f"expected {INPUT_SCHEMA} or one or more {RAW_SCHEMA} records")
    return parse_capture(normalize_raw_captures(records))


def practice_scenario(seed: int) -> ClassicScenario:
    return ClassicScenario(
        seed, generate_dungeon(seed, treasure=TreasurePolicy.PRACTICE), {},
        {
            "schema_version": INPUT_SCHEMA,
            "provenance": {
                "source_kind": "procedural_practice", "seed": seed, "mode": "practice",
                "generator": "shared arena layout and encounters, practice treasure policy",
            },
            "unsupported": [],
        },
    )
