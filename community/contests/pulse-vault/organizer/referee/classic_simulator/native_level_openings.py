"""Normalize observed Level.Data and ECS openings as portable native scenes."""

from __future__ import annotations

from referee.classic_simulator.equipment import equipment
from referee.classic_simulator.native_levels import BEATMAPS, NATIVE_SCHEMA, _local, _positions, _raw_enemy, _raw_trap
from referee.classic_simulator.native_mappings import BOUNCE_TYPES, RAW_TILE_PROJECTION, type_key
from referee.classic_simulator.raw_capture import _rect, _slots, _tile_names


TILES_BY_NAME = {type_key(name): projection for name, projection in RAW_TILE_PROJECTION.values()}
TILES_BY_NAME.update({
    "floorbase": ".", "ground": ".", "levelborder": "#", "door": "+", "doorclosed": "+", "dooropen": "/",
    "stairslocked": "<", "stairsopen": ">", "wallunbreakable": "#", "unbreakablewall": "#",
    "metaldoor": "=", "metaldoorvertical": "=", "metaldooropen": "-", "metaldoorhorizontalopen": "-",
    "metaldoorverticalopen": "-", "doorvertical": "+", "lockeddoorvertical": "k", "ice": "i",
    "fire": "f", "dirtwallcracked": "d", "dirtwalldamaged": "d", "stonewallcracked": "s", "stonewalldamaged": "s",
    "catacombwallcracked": "c", "catacombwalldamaged": "c",
})
ROOM_NAMES = {0: "UNKNOWN", 1: "STANDARD", 2: "SECRET", 3: "SHOP", 4: "SECRET_SHOP", 5: "SPAWN",
              6: "EXIT", 7: "BOSS", 8: "VAULT"}
TRAPS_BY_NAME = {f"bouncetrap{type_key(kind[7:])}": (1, subtype) for subtype, kind in enumerate(BOUNCE_TYPES[:8])}
TRAPS_BY_NAME.update({"bouncetrapomni": (1, 8), "bouncetraprotating": (1, 9), "bouncetraprotatingcw": (1, 10),
                      "spiketrap": (2, 0), "trapdoor": (3, 0), "tempodowntrap": (6, 0),
                      "tempouptrap": (7, 0), "bombtrap": (9, 0)})
BOMB_ITEMS = {"itembomb": 1, "itembomb3": 3, "bomb": 1, "bomb3": 3}
PLAYER_NAMES = {"cadence", "playercadence"}
FACING = {1: "RIGHT", 3: "UP", 5: "LEFT", 7: "DOWN"}


def _captured_flags(provenance: dict, options: dict) -> tuple:
    return tuple(provenance.get(field, options.get(field))
                 for field in ("amplified", "synchrony", "singleZone", "hardMode"))


def _layout_tiles(level: dict) -> dict:
    names = _tile_names(level)
    result = {}
    for segment in _slots(level.get("segments") or []).values():
        x, y, w, h = _bounds(segment["bounds"])
        tiles = list(_slots(segment["tiles"]).values())
        if len(tiles) != w * h:
            raise ValueError("opening Level.Data segment has an invalid tile count")
        for offset, tile in enumerate(tiles):
            if tile != 0:
                result[x + offset % w, y + offset // w] = names.get(tile, {"id": tile})
    return result


def _bounds(value: dict | list) -> tuple:
    if isinstance(value, list) and len(value) == 4:
        value = dict(zip(("x", "y", "width", "height"), value))
    return _rect(value)


def _grid(runtime: dict, level: dict, note) -> tuple:
    cells = {(tile["x"], tile["y"]): tile for tile in _slots(runtime.get("tiles") or []).values()}
    if not cells:
        raise ValueError("runtime opening has no observed tiles")
    layout = _layout_tiles(level)
    if runtime.get("bounds") is not None:
        x0, y0, width, height = _bounds(runtime["bounds"])
    else:
        covered = cells.keys() | layout.keys()
        x0 = min(x for x, _ in covered)
        y0 = min(y for _, y in covered)
        width = max(x for x, _ in covered) - x0 + 1
        height = max(y for _, y in covered) - y0 + 1
    if width * height > 65_536:
        raise ValueError("runtime bounds exceed Classic inspection capacity")
    rows, ids, missing = [], [], set()
    observed_gold = []
    for y in range(y0, y0 + height):
        row, id_row = [], []
        for x in range(x0, x0 + width):
            tile = cells.get((x, y), {})
            name = str(tile.get("name") or "")
            xml_id = tile.get("xmlID")
            projection = TILES_BY_NAME.get(type_key(name))
            if projection is None and type(xml_id) is int and xml_id in RAW_TILE_PROJECTION:
                projection = RAW_TILE_PROJECTION[xml_id][1]
            if projection is None and tile:
                missing.add((tile.get("id"), name))
                projection = TILES_BY_NAME.get(type_key(layout.get((x, y), {}).get("name") or ""), "?")
            if not tile and (x, y) in layout:
                missing.add((None, "layout cell absent from runtime"))
                projection = TILES_BY_NAME.get(type_key(layout[x, y].get("name") or ""), "?")
            if xml_id == 150 or type_key(name) == "dirtwallwithgold":
                observed_gold.append({"x": x - x0, "y": y - y0, "amount": 25, "native_type": "DirtWallWithGold"})
            row.append(projection or "#")
            id_row.append(tile.get("id"))
        rows.append("".join(row))
        ids.append(id_row)
    for identity, name in sorted(missing, key=repr):
        note("runtime_tile_identity_unresolved", runtime_id=identity, name=name)
    return rows, ids, [x0, y0], observed_gold


def _components(entity: dict) -> dict:
    return entity.get("components") or {}


def _drop(entity: dict, runtime: dict) -> dict:
    name = entity["type"]
    key = type_key(name)
    components = _components(entity)
    quantity = (components.get("itemStack") or components.get("itemQuantity") or {}).get("quantity")
    if key in BOMB_ITEMS:
        return {"kind": "BOMB", "native_type": name, "amount": quantity or BOMB_ITEMS[key]}
    currency = components.get("itemCurrency") or {}
    gold_id = runtime.get("goldCurrencyID", "gold")
    if currency.get("type", currency.get("currency", currency.get("currencyType"))) == gold_id or key.startswith("resourcecoin"):
        amount = currency.get("amount", quantity)
        if type(amount) is int and amount > 0:
            return {"kind": "COINS", "native_type": name, "amount": amount}
    for kind in ("WEAPON", "ARMOR", "SHOVEL", "FOOD", "TORCH"):
        if (item := equipment(name, kind)) is not None:
            result = {"kind": kind, "native_type": name}
            if kind == "WEAPON":
                result["weapon"] = item.weapon
                ammo = (components.get("weaponReloadable") or {}).get("ammo")
                if type(ammo) is int:
                    result["weapon_ammo"] = ammo
            return result
    return {"kind": "NATIVE_ITEM", "native_type": name}


def _container_drops(entity: dict, by_id: dict, runtime: dict) -> list[dict]:
    contents = [by_id.get(item, {"type": "Unknown"}) if type(item) is int else
                {"type": item} if isinstance(item, str) else item
                for item in _slots(entity.get("contents") or []).values()]
    return [_drop(item, runtime) for item in contents if isinstance(item, dict) and "type" in item]


def _stock(entity: dict, by_id: dict, runtime: dict, origin: list[int], drop: dict) -> dict:
    tag_id = _components(entity)["sale"].get("priceTag")
    tag = by_id.get(tag_id, {})
    components = _components(tag)
    currency_component = components.get("priceTagCostCurrency") or {}
    health_component = components.get("priceTagCostHealth") or {}
    currency = currency_component.get("currency")
    gold_id = runtime.get("goldCurrencyID", "gold")
    cost = tag.get("effectivePrice")
    if isinstance(cost, list):
        cost = cost[0] if len(cost) == 1 else None
    cost_source = "PriceTag.getEffectiveCost" if type(cost) is int else None
    if cost_source is None and (components.get("priceTagDepthMultiplier") or {}).get("active") is False:
        inactive = not any(name.startswith("priceTag") and ("discount" in name.lower() or "condition" in name.lower())
                           for name in components)
        if inactive and type(currency_component.get("cost")) is int:
            cost = currency_component["cost"]
            cost_source = "static opening currency tag with inactive depth multiplier"
    keeper_id = (components.get("priceTagShopkeeperProximity") or {}).get("shopkeeper")
    keeper = _components(by_id.get(keeper_id, {}))
    ordinary = ("shopkeeper" in keeper and "secretShopkeeper" not in keeper
                and "priceTagCostHealth" not in components and currency == gold_id
                and components.get("priceTag", {}).get("active") is not False)
    return {**_local(entity, origin), "id": f"native-{entity['id']}", "drop": drop,
            "price": cost if type(cost) is int and cost >= 0 else None,
            "price_source": cost_source, "tagged_cost": currency_component.get("cost", health_component.get("cost")),
            "currency": "gold" if currency == gold_id else currency or ("health" if health_component else None),
            "shop": "ordinary" if ordinary else None, "interaction": "walk_on" if ordinary else None,
            "native_id": entity["id"], "price_tag_id": tag_id, "shopkeeper_id": keeper_id,
            "native_contents": entity.get("contents")}


def _enemy(entity: dict, origin: list[int], out: dict, note, by_id: dict, runtime: dict) -> None:
    components = _components(entity)
    native_id = entity.get("xmlID", (components.get("enemyXMLMapping") or {}).get("id"))
    hp = components.get("health") or {}
    delay = components.get("beatDelay") or {}
    record = _raw_enemy({**entity, "id": native_id, "name": entity["type"], "hp": hp.get("health"),
                         "base_gold": (components.get("dropCurrencyOnDeath") or {}).get("amount"),
                         "beatDelay": delay.get("counter"), "spawnType": entity.get("spawnType"),
                         "inSecretRoom": entity.get("hidden"), "facing": entity.get("nativeFacing")},
                        entity["id"], origin)
    record.update(native_components=components)
    if native_id in (14, 15, 16) and "contents" in entity:
        record["contents"] = _container_drops(entity, by_id, runtime)
    random = components.get("random") or {}
    random_state = entity.get("randomState", [random.get(f"state{i}") for i in (1, 2, 3)])
    if isinstance(random_state, list) and len(random_state) == 3 and all(type(value) is int for value in random_state):
        record["random_state"] = random_state
    if "health" not in hp:
        record.pop("hp")
    if "maxHealth" in hp:
        record["max_hp"] = hp["maxHealth"]
    else:
        record.pop("max_hp")
    for name in ("beat_delay", "hidden", "facing", "damage", "interval", "base_gold", "spawn_type"):
        if record[name] is None:
            record.pop(name)
    awake = entity.get("awake", (components.get("aggro") or {}).get("active"))
    if type(awake) is bool:
        record["awake"] = awake
    sunken = (components.get("sinkable") or {}).get("sunken")
    if type(sunken) is bool:
        record["in_water"] = sunken
    if entity.get("nextActionBeat") is not None:
        record["next_action_beat"] = entity["nextActionBeat"]
    if "enemyPoolMiniboss" in components:
        record["is_boss"] = True
    if "stairLocker" in components:
        record["stair_locker_level"] = components["stairLocker"].get("level")
    if "bypassStairLock" in components:
        record["bypass_stair_lock_level"] = components["bypassStairLock"].get("level")
    if "shopkeeper" in components or record["npc"]:
        record["npc"] = True
        out["shopkeepers"].append(record)
    if native_id is None:
        note("runtime_enemy_xml_id_unresolved", entity_id=entity["id"], native_type=entity["type"], blocking=False)
    out["enemies"].append(record)


def _holder(entity: dict) -> int | None:
    return entity.get("holder", (_components(entity).get("item") or {}).get("holder"))


def _entities(runtime: dict, level: dict, origin: list[int], out: dict, note) -> None:
    entities = list(_slots(runtime.get("entities") or []).values())
    by_id = {entity["id"]: entity for entity in entities}
    loaded = {(entity["type"], entity["x"], entity["y"]): entity
              for entity in _slots(level.get("entities") or []).values()}
    for entity in entities:
        if "x" not in entity or "y" not in entity:
            continue
        components = _components(entity)
        key = type_key(entity["type"])
        position = _local(entity, origin)
        if "playerControlled" in components or key in PLAYER_NAMES:
            continue
        price_tag = (components.get("sale") or {}).get("priceTag")
        if type(price_tag) is int and price_tag > 0 and price_tag != entity["id"]:
            offer = _stock(entity, by_id, runtime, origin, _drop(entity, runtime))
            out["shop_stock"].append(offer)
            if offer["price"] is None or offer["shop"] is None:
                note("runtime_stock_price_or_shop_unresolved", entity_id=entity["id"], blocking=False)
        elif {"enemy", "shopkeeper"}.intersection(components) or ("enemyXMLMapping" in components and "storage" not in components):
            placement = loaded.get((entity["type"], entity["x"], entity["y"]))
            if placement is not None and "hidden" not in entity:
                entity = {**entity, "hidden": placement.get("inSecretRoom", False)}
            _enemy(entity, origin, out, note, by_id, runtime)
        elif key in TRAPS_BY_NAME or "trap" in components:
            kind, subtype = TRAPS_BY_NAME.get(key, (
                (components.get("trapXMLMapping") or {}).get("id"),
                (components.get("trapSubtypeXMLMapping") or {}).get("id", 0)))
            if kind is None:
                note("runtime_trap_unmapped", entity_id=entity["id"], native_type=entity["type"], blocking=False)
                out["objects"].append({**position, "native_type": entity["type"], "id": entity["id"]})
            else:
                out["traps"].append({**_raw_trap({**entity, "rawType": kind, "rawSubtype": subtype}, origin),
                                     "entity_type": entity["type"], "id": entity["id"]})
        elif "chest" in components or key.startswith(("chest", "crate")):
            drops = _container_drops(entity, by_id, runtime)
            out["chests"].append({**position, "id": entity["id"], "native_type": entity["type"],
                                  "locked": entity.get("locked", "locked" in key), "contents": drops,
                                  "container_kind": "crate" if key.startswith("crate") else "chest",
                                  "drop": drops[0] if len(drops) == 1 else None})
            if len(drops) != 1:
                note("chest_effect_or_payload_unresolved", entity_id=entity["id"], blocking=False)
        elif "item" in components and not (type(_holder(entity)) is int and _holder(entity) > 0):
            out["ground_items"].append({**position, **_drop(entity, runtime), "id": entity["id"]})
        else:
            out["objects"].append({**position, "native_type": entity["type"], "id": entity["id"]})


def _observed_player(runtime: dict) -> dict:
    if isinstance(runtime.get("player"), dict):
        return runtime["player"]
    entities = list(_slots(runtime.get("entities") or []).values())
    matches = [entity for entity in entities if type_key(entity["type"]) in PLAYER_NAMES and "x" in entity and "y" in entity]
    if len(matches) != 1:
        raise ValueError("opening is missing a unique observed Cadence entity")
    cadence = matches[0]
    components = _components(cadence)
    hp = components.get("health") or {}
    chain = components.get("grooveChain") or {}
    held = [entity for entity in entities if _holder(entity) == cadence["id"]]
    weapons = {kind: next((entity["type"] for entity in held if equipment(entity["type"], kind.upper())), None)
               for kind in ("shovel", "armor", "food")}
    held_weapons = [entity for entity in held if equipment(entity["type"], "WEAPON")
                    or type_key(entity["type"]).removeprefix("item").startswith("weapon")
                    or "weapon" in _components(entity)]
    if len(held_weapons) > 1:
        raise ValueError("opening has multiple held weapon identities")
    held_weapon = held_weapons[0] if held_weapons else None
    weapons["weapon"] = held_weapon["type"] if held_weapon else None
    if held_weapon:
        ammo = (_components(held_weapon).get("weaponReloadable") or {}).get("ammo")
        if type(ammo) is int:
            weapons["weapon_ammo"] = ammo
    values = {"id": cadence["id"], "x": cadence["x"], "y": cadence["y"], "character": cadence["type"],
              "hp": hp.get("health"), "max_hp": hp.get("maxHealth"), "chain_streak": chain.get("killCount"),
              "gold": (components.get("goldCounter") or {}).get("amount"), "multiplier": chain.get("multiplier"),
              "facing": FACING.get((components.get("facingDirection") or {}).get("direction")),
              "in_water": (components.get("sinkable") or {}).get("sunken"),
              "invulnerable_turns": (components.get("invincibility") or {}).get("remainingTurns"),
              "bombs": sum(_drop(entity, runtime).get("amount", 0) for entity in held
                           if type_key(entity["type"]) in BOMB_ITEMS)}
    torch = next((entity["type"] for entity in held if type_key(entity["type"]).startswith("torch")), None)
    return {**{field: value for field, value in values.items() if value is not None}, **weapons,
            **({"torch": torch} if torch is not None else {})}


def _opening_floor(opening: dict, layout: dict, generated: dict, number: int, gaps: list[dict]) -> dict:
    def note(code, **details):
        gaps.append({"floor": number, "code": code, **details})

    runtime = opening["runtime"]
    level = dict(layout.get("level") or opening.get("level") or {})
    if layout.get("resolvedTileMapping"):
        level["tileMapping"] = layout["resolvedTileMapping"]
    rows, tile_ids, origin, wall_gold = _grid(runtime, level, note)
    stairs = _positions(rows, "<", ">")
    if len(stairs) != 1:
        raise ValueError(f"1-{number} runtime opening has no unique stairs")
    observed_player = _observed_player(runtime)
    spawn = list(_local(observed_player, origin).values())
    player = {**observed_player, **dict(zip(("x", "y"), spawn))}
    for slot in ("weapon", "shovel", "armor", "food", "torch"):
        if player.get(slot) is False:
            player[slot] = None
    if "gold" in player:
        player["coins"] = player["gold"]
    for field in ("visible", "explored", "maxBeats", "beat", "rng_draws"):
        if field not in runtime:
            note(f"opening_{field}_unobserved", blocking=field == "visible")
    state = {"player": player, "spawn": spawn, "stairs": stairs[0],
             "stairs_locked": rows[stairs[0][1]][stairs[0][0]] == "<"}
    for field in ("turn", "beat", "tempo", "rng_draws"):
        if field in runtime:
            state[field] = runtime[field]
    for field in ("visible", "explored"):
        if field in runtime:
            state[field] = [list(_local(cell, origin).values()) for cell in _slots(runtime[field]).values()]
    rooms = []
    for order, room in _slots(level.get("rooms") or []).items():
        x, y, width, height = _bounds(room.get("bounds", room))
        kind = room.get("type")
        rooms.append({"id": order, "x": x - origin[0], "y": y - origin[1], "width": width, "height": height,
                      "type": ROOM_NAMES.get(kind, kind), "shape": room.get("shape"), "raw_type": kind,
                      "has_exit": kind in (6, "EXIT")})
    if not rooms:
        note("opening_room_data_unobserved", blocking=False)
    out = {"depth": number, "zone": 1, "width": len(rows[0]), "height": len(rows), "tiles": rows,
           "rooms": rooms, "spawn": spawn, "stairs": stairs[0], "max_beats": runtime.get("maxBeats", BEATMAPS[number - 1][0]),
           "level_seed": opening["provenance"]["levelSeed"], "wall_gold": wall_gold,
           "shop_stock": [], "enemies": [], "shopkeepers": [], "traps": [], "chests": [], "ground_items": [], "objects": [],
           "native": {"origin": origin, "tile_ids": tile_ids, "runtime": runtime, "opening": state,
                      "loading": layout, "generated": generated}}
    _entities(runtime, level, origin, out, note)
    return out


def _song_end(turns: list[dict], opening: dict) -> dict | None:
    action_count = 0
    for turn in turns:
        action_map = turn.get("actionMap") or {}
        if isinstance(action_map, dict) and "-6" in action_map:
            raw_turn = turn.get("turn")
            beat = opening.get("beat")
            if type(beat) is int and action_count > 0:
                return {"turn": raw_turn, "action_packets": action_count, "local_beat": beat + action_count}
        actions = _slots(turn.get("actions") or []).values()
        if any(type(action.get("id")) is int and action["id"] >= 0 for action in actions):
            action_count += 1
    return None


def _local_turn(turn: dict, origin: list[int]) -> dict:
    visibility = {
        field: [list(_local(cell, origin).values()) for cell in _slots(turn[field]).values()]
        for field in ("visible", "explored") if field in turn
    }
    return {**turn, "local_visibility": visibility} if visibility else turn


def normalize_runtime_openings(records: list[dict]) -> dict:
    """Keep observed runtime data, paired layouts and differences between their phases."""
    openings = [record for record in records if record.get("phase") == "opening"]
    if (not 0 < len(openings) <= 3
            or {record["provenance"]["floor"] for record in openings} != set(range(1, len(openings) + 1))):
        raise ValueError("provide contiguous original openings beginning at 1-1")
    openings.sort(key=lambda record: record["provenance"]["floor"])
    initial = openings[0]["provenance"]
    run_id, seed = initial.get("runID"), initial.get("dungeonSeed")
    build = initial.get("build", initial.get("gameBuild"))
    mode = initial.get("mode")
    if run_id is None or type(seed) is not int or not build:
        raise ValueError("runtime capture lacks run identity, build or original dungeon seed")
    floors, gaps = [], []
    previous_departure = None
    for opening in openings:
        source = opening["provenance"]
        number = source["floor"]
        observed_character = _observed_player(opening["runtime"]).get("character")
        if (source.get("source_kind") != "original_game" or source.get("runID") != run_id
                or source.get("dungeonSeed") != seed or source.get("build", source.get("gameBuild")) != build
                or not (type_key(source.get("character") or "") in PLAYER_NAMES
                        or type_key(observed_character or "") in PLAYER_NAMES)
                or source.get("mode") != mode or type_key(mode or "") not in ("allzones", "allzonesseeded")
                or source.get("zone") != 1 or source.get("depth") != 1 or type(source.get("levelSeed")) is not int):
            raise ValueError(f"runtime floor 1-{number} lacks matching original Cadence run provenance")
        phases = {record["phase"]: record for record in records if record.get("phase") in ("loading", "generated")
                  and record.get("provenance", {}).get("runID") == run_id
                  and record["provenance"].get("floor") == number
                  and record["provenance"].get("levelSeed") == source["levelSeed"]}
        options = (phases.get("generated") or phases.get("loading") or opening).get("generationOptions") or {}
        if (_captured_flags(source, options) != (False, False, False, False)
                or source.get("classic") is not True):
            raise ValueError(f"runtime floor 1-{number} lacks attested normal All Zones without DLC")
        floor = _opening_floor(opening, phases.get("loading") or phases.get("generated") or {},
                               phases.get("generated") or {}, number, gaps)
        beats_and_transitions = [record for record in records if record.get("phase") in ("turn", "transition")
                                 and record.get("provenance", {}).get("runID") == run_id
                                 and record["provenance"].get("floor") == number
                                 and record["provenance"].get("levelSeed") == source["levelSeed"]]
        turns = [_local_turn(record["runtime"], floor["native"]["origin"])
                 for record in beats_and_transitions if record["phase"] == "turn"]
        floor["native"]["turns"] = turns
        floor["native"]["transitions"] = [record["runtime"] for record in beats_and_transitions
                                          if record["phase"] == "transition"]
        if previous_departure is not None:
            if previous_departure.get("name") == "DEATH" and source.get("route") == "original_replay":
                previous_departure["reason"] = "REPLAY_TRANSITION_AFTER_DEATH"
            floor["native"]["opening"]["entry"] = previous_departure
            floor["native"]["opening"]["entry_reason"] = previous_departure.get("reason")
        if previous_departure and previous_departure.get("ambush"):
            gaps.append({"floor": number, "code": "punishment_entry_observed", "blocking": False})
        song_end = _song_end(turns, floor["native"]["opening"])
        if song_end:
            floor["native"]["opening"]["song_end_beat"] = song_end["local_beat"]
            floor["native"]["song_end"] = song_end
        exit_event = next((record["runtime"]["exit"] for record in reversed(beats_and_transitions)
                           if record["runtime"].get("exit")), None)
        if exit_event:
            previous_departure = {**exit_event, "from_floor": number, "reason": exit_event.get("name")}
            if song_end and exit_event.get("name") == "TRAPDOOR" and exit_event.get("ambush"):
                previous_departure["reason"] = "SONG_END"
        else:
            previous_departure = None
        floors.append(floor)
    if initial.get("unlockState") is None:
        gaps.append({"code": "unlock_state_unobserved", "blocking": False})
    if len(floors) < 3:
        gaps.append({"code": "future_openings_unobserved", "blocking": False,
                     "floors": list(range(len(floors) + 1, 4))})
    return {"schema_version": NATIVE_SCHEMA,
            "provenance": {"source_kind": "original_game", "stage": "runtime_opening", "mode": "all_zones",
                           "native_mode": mode, "character": "Cadence", "classic": True, "difficulty": "normal",
                           "amplified": False, "synchrony": False,
                           "seed": seed, "seed_kind": "original_dungeon_seed", "dungeon_seed": seed, "build": build,
                           "run_id": run_id, "scope": "observed_prefix" if len(floors) < 3 else "full_zone1",
                           "floor_seeds": [floor["level_seed"] for floor in floors],
                           "unlock_state": initial.get("unlockState"), "opening_provenance": [r["provenance"] for r in openings]},
            "unsupported": gaps, "floors": floors}
