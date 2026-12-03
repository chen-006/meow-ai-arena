"""Observed vanilla counterparts of the shared kernel's entity types.

Base HP and gold are taken from the installed necrodancer.xml. The corresponding
movement and collision behaviors are still evaluated by the shared kernel.
"""


def type_key(name: str) -> str:
    return "".join(char for char in name.lower() if char.isalnum())


# XML ID, native name aliases, kernel type/variant, base HP, and base gold.
_ENEMY_TYPES = (
    (0, ("Green Slime", "Slime Green"), "STATIC_CORE", "STANDARD", 1, 1),
    (1, ("Blue Slime", "Slime Blue"), "AXIS_HOPPER", "STANDARD", 2, 2),
    (2, ("Orange Slime", "Slime Orange"), "ORBIT_CUBE", "STANDARD", 1, 2),
    (3, ("White Skeleton", "Skeleton White", "Skeleton"), "CADENCE_GUARD", "STANDARD", 1, 2),
    (4, ("Yellow Skeleton", "Skeleton Yellow"), "SPLIT_GUARD", "STANDARD", 2, 3),
    (5, ("Black Skeleton", "Skeleton Black"), "ARMORED_SPLIT", "STANDARD", 3, 4),
    (6, ("Blue Bat", "Bat Blue"), "DRIFT_WISP", "STANDARD", 1, 2),
    (7, ("Red Bat", "Bat Red"), "DRIFT_WISP", "RAPID", 1, 3),
    (9, ("Purple Monkey", "Monkey Purple"), "CLING_STALKER", "STANDARD", 1, 1),
    (10, ("White Monkey", "Monkey White"), "PALE_STALKER", "STANDARD", 2, 3),
    (11, ("Ghost",), "SHY_SHADE", "STANDARD", 1, 2),
    (12, ("Zombie",), "PATROL_HUSK", "STANDARD", 1, 1),
    (13, ("Wraith",), "DUSK_CHASER", "STANDARD", 1, 2),
    (400, ("Yellow Direbat", "Direbat Yellow", "Bat Miniboss Yellow"), "CHAOS_WISP_KING", "STANDARD", 2, 10),
    (401, ("Brown Direbat", "Direbat Brown", "Grey Direbat", "Gray Direbat", "Bat Miniboss Brown"),
     "CHAOS_WISP_KING", "HEAVY", 3, 15),
    (402, ("Green Dragon", "Dragon Green"), "BEAM_WYRM", "BRAWLER", 4, 10),
    (403, ("Red Dragon", "Dragon Red"), "BEAM_WYRM", "STANDARD", 6, 20),
    (407, ("Light Minotaur", "Minotaur Light"), "RAM_WARDEN", "STANDARD", 3, 10),
    (408, ("Dark Minotaur", "Minotaur Dark"), "RAM_WARDEN", "HEAVY", 5, 15),
)
ENEMIES_BY_NAME = {
    type_key(prefix + alias): (kind, variant, hp, gold)
    for _, aliases, kind, variant, hp, gold in _ENEMY_TYPES
    for alias in aliases
    for prefix in ("", "Enemy")
}
ENEMIES_BY_XML_ID = {id_: (kind, variant, hp, gold) for id_, _, kind, variant, hp, gold in _ENEMY_TYPES}
TRAPS_BY_NAME = {
    "trapspike": "SPIKE", "spiketrap": "SPIKE", "trapspikes": "SPIKE",
    "trapbomb": "BOMB_TRAP", "bombtrap": "BOMB_TRAP",
    **{f"{prefix}{direction.lower()}": f"BOUNCE_{direction}"
       for direction in ("UP", "DOWN", "LEFT", "RIGHT") for prefix in ("trapbounce", "bouncetrap")},
}

# Raw IDs are from the mounted game's tile and trap definitions. The projection
# is for mechanics; the source also keeps the full native identity and flags.
RAW_TILE_PROJECTION = {
    -32768: ("Void", "#"), 0: ("Floor", "."), 1: ("Floor", "."),
    2: ("Stairs", ">"), 3: ("ShopFloor", "."), 4: ("Water", "~"),
    5: ("DeepWater", "w"), 9: ("LockedStairs", "<"), 14: ("Floor", "."),
    19: ("Floor", "."), 100: ("DirtWall", "d"), 101: ("DirtWall", "d"),
    102: ("BorderWall", "#"), 103: ("DoorHorizontal", "+"), 104: ("ShopWall", "G"),
    106: ("LockedDoorHorizontal", "k"), 107: ("StoneWall", "s"),
    108: ("CatacombWall", "c"), 109: ("BossWall", "#"), 110: ("ShopWallCracked", "g"),
    111: ("MetalDoorHorizontal", "="), 150: ("DirtWallWithGold", "d"), 151: ("DirtWallWithDiamonds", "d"),
}

ROOM_TYPES = {0: "STANDARD", 1: "STANDARD", 2: "STANDARD", 3: "SHOP", 4: "SPAWN", 5: "SECRET",
              6: "BOSS", 7: "VAULT", 8: "STANDARD", 10: "SECRET_SHOP"}
ROOM_SHAPES = {1: "PILLARS", 2: "ROUNDED", 8: "CORNER"}
RAW_ITEM_PLACEHOLDERS = {
    1: "CHEST_REGULAR", 2: "CHEST_INVISIBLE", 3: "CHEST_LOCKED", 4: "VAULT", 5: "POTION",
    6: "RAT_TRAP", 7: "LOCKED_SHOP_BOMB", 8: "GOLD_OR_BOMBS", 9: "DIAMONDS", 10: "CHEST_KEY", 11: "NPC_KEY",
}
EXTRA_ENEMY_TYPES = {
    8: "GREEN_BAT", 14: "CHEST_MIMIC", 15: "LOCKED_CHEST_MIMIC", 16: "WHITE_CHEST_MIMIC",
    102: "BLACK_ARMORED_SKELETON", 105: "BLACK_SKELETON_MAGE", 204: "BLACK_SKELETON_KNIGHT",
    600: "SHOPKEEPER", 605: "MONSTROUS_SHOPKEEPER",
}
RAW_MINIBOSSES = frozenset({400, 401, 402, 403, 407, 408})
RAW_SHOPKEEPERS = frozenset({600, 601, 602, 603, 604, 605})
BOUNCE_DIRECTIONS = ("RIGHT", "LEFT", "DOWN", "UP", "DOWN_RIGHT", "DOWN_LEFT", "UP_LEFT", "UP_RIGHT")
BOUNCE_TYPES = (*[f"BOUNCE_{direction}" for direction in BOUNCE_DIRECTIONS],
                "BOUNCE_FORWARD", "BOUNCE_COUNTERCLOCKWISE", "BOUNCE_CLOCKWISE")
RAW_TRAPS = {2: "SPIKE", 3: "TRAPDOOR", 6: "TEMPO_DOWN", 7: "TEMPO_UP", 9: "BOMB_TRAP"}


def enemy_mapping(entity: dict) -> tuple[str, str, int, int] | None:
    if "xmlID" in entity:
        return ENEMIES_BY_XML_ID.get(entity["xmlID"])
    return ENEMIES_BY_NAME.get(type_key(entity["type"]))
