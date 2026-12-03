"""Zone 1 Cadence equipment loaded from resolved original item identities."""

from __future__ import annotations

from dataclasses import dataclass, replace

from engine.config import Direction
from engine.models import Pos


def item_key(identity: str) -> str:
    return "".join(character for character in identity.casefold() if character.isalnum())


@dataclass(frozen=True)
class Item:
    kind: str
    name: str
    power: int
    weapon: str | None = None
    pattern: str = "melee"
    throwable: bool = False
    ammo_capacity: int = 0
    ammo_start: int | None = None
    ammo_per_reload: int = 1
    unloaded_power: int | None = None
    material: str = "standard"

    def ammunition(self, ammo: int | None = None) -> int:
        if ammo is None:
            ammo = self.ammo_capacity if self.ammo_start is None else self.ammo_start
        if type(ammo) is not int or not 0 <= ammo <= self.ammo_capacity:
            raise ValueError(f"invalid ammunition for {self.name}: {ammo!r}")
        return ammo


GI = Item("ARMOR", "ArmorGi", 0)


_ITEMS = (
    Item("WEAPON", "WeaponDagger", 1, "SHORT_BLADE", throwable=True),
    Item("WEAPON", "WeaponTitaniumDagger", 2, "HEAVY_BLADE", throwable=True),
    Item("WEAPON", "WeaponBroadsword", 1, "CLEAVER", "sweep"),
    Item("WEAPON", "WeaponLongsword", 1, "LONGSWORD", "line"),
    Item("WEAPON", "WeaponSpear", 1, "PIKE", "reach", throwable=True),
    Item("WEAPON", "WeaponRapier", 1, "LANCE", "lunge"),
    Item("WEAPON", "WeaponCat", 1, "CAT", "cat"),
    Item("WEAPON", "WeaponWhip", 1, "WHIP", "whip"),
    Item("WEAPON", "WeaponFlail", 1, "FLAIL", "flail"),
    Item("WEAPON", "WeaponBow", 1, "BOW", "bow"),
    Item("WEAPON", "WeaponCrossbow", 1, "CROSSBOW", "crossbow", ammo_capacity=3, ammo_per_reload=3),
    Item("WEAPON", "WeaponBlunderbuss", 2, "BLUNDERBUSS", "blunderbuss", ammo_capacity=1),
    Item("WEAPON", "WeaponRifle", 3, "RIFLE", "rifle", ammo_capacity=3, ammo_start=0, unloaded_power=1),
    Item("SHOVEL", "ShovelBasic", 1),
    Item("SHOVEL", "ShovelTitanium", 2),
    Item("SHOVEL", "ShovelCrystal", 3),
    Item("ARMOR", "ArmorLeather", 1),
    Item("ARMOR", "ArmorChainmail", 2),
    Item("ARMOR", "ArmorPlatemail", 3),
    Item("ARMOR", "ArmorHeavyplate", 4),
    GI,
    Item("TORCH", "Torch1", 0),
    Item("TORCH", "Torch2", 0),
    Item("TORCH", "Torch3", 0),
    Item("FOOD", "Food1", 2),
    Item("FOOD", "Food2", 4),
    Item("FOOD", "Food3", 6),
    Item("FOOD", "Food4", 8),
)
ITEMS = {item_key(item.name): item for item in _ITEMS}
ITEMS.update({item_key(item.weapon): item for item in _ITEMS if item.weapon})
for base in _ITEMS:
    if not base.weapon or base.name in {"WeaponTitaniumDagger", "WeaponBlunderbuss", "WeaponRifle"}:
        continue
    form = base.name.removeprefix("Weapon")
    for material, power in (("Titanium", 2), ("Obsidian", 1)):
        if form == "Dagger" and material == "Titanium":
            continue
        variant = replace(base, name=f"Weapon{material}{form}", power=power, material=material.casefold())
        ITEMS[item_key(variant.name)] = variant
        ITEMS[item_key(f"Weapon{form}{material}")] = variant
ITEMS.update({
    "weapondaggertitanium": ITEMS["weapontitaniumdagger"],
    "titaniumdagger": ITEMS["weapontitaniumdagger"],
    "shovel": ITEMS["shovelbasic"],
    "titaniumshovel": ITEMS["shoveltitanium"],
    "crystalshovel": ITEMS["shovelcrystal"],
    "foodapple": ITEMS["food1"], "foodcheese": ITEMS["food2"],
    "apple": ITEMS["food1"], "cheese": ITEMS["food2"],
    "fooddrumstick": ITEMS["food3"], "foodham": ITEMS["food4"],
    "drumstick": ITEMS["food3"], "ham": ITEMS["food4"],
    "leatherarmor": ITEMS["armorleather"], "chainmail": ITEMS["armorchainmail"],
    "platearmor": ITEMS["armorplatemail"], "armorplate": ITEMS["armorplatemail"],
    "heavyplate": ITEMS["armorheavyplate"],
})
BASE_DAGGER = ITEMS["weapondagger"]
BASE_SHOVEL = ITEMS["shovelbasic"]
FISTS = Item("WEAPON", "Fists", 1, "FISTS")
ITEMS["fists"] = FISTS


def equipment(identity: str | None, kind: str) -> Item | None:
    if not isinstance(identity, str):
        return None
    item = ITEMS.get(item_key(identity).removeprefix("item"))
    return item if item is not None and item.kind == kind else None


@dataclass
class Cadence:
    x: int
    y: int
    hp: int = 6
    max_hp: int = 6
    facing: Direction = Direction.RIGHT
    weapon: Item = BASE_DAGGER
    shovel: Item = BASE_SHOVEL
    armor: Item | None = None
    food: Item | None = None
    bombs: int = 1
    coins: int = 0
    chain_streak: int = 0
    multiplier: int = 1
    grabbed_by: int | None = None
    in_water: bool = False
    invulnerable_turns: int = 0
    throw_prepared: bool = False
    torch: Item | None = None
    weapon_ammo: int = 0

    @property
    def pos(self) -> Pos:
        return self.x, self.y

    @property
    def weapon_damage(self) -> int:
        power = self.multiplier if self.weapon.material == "obsidian" else self.weapon.power
        if self.weapon.unloaded_power is not None and self.weapon_ammo == 0:
            power = self.weapon.unloaded_power
        return power * (2 if self.armor == GI else 1)

    def move_to(self, pos: Pos) -> None:
        self.x, self.y = pos

    def equip_weapon(self, item: Item, ammo: int | None = None) -> None:
        ammo = item.ammunition(ammo)
        self.weapon = item
        self.weapon_ammo = ammo
        self.throw_prepared = False

    def reset_chain(self) -> None:
        self.chain_streak = 0
        self.multiplier = 1

    def advance_chain(self) -> None:
        self.chain_streak += 1
        self.multiplier = 2 + (self.chain_streak >= 5)

    def snapshot(self) -> dict:
        return {
            "x": self.x, "y": self.y, "hp": self.hp, "max_hp": self.max_hp,
            "facing": self.facing, "weapon": self.weapon.weapon, "weapon_item": self.weapon.name,
            "dig_power": self.shovel.power, "shovel": self.shovel.name,
            "armor": self.armor.name if self.armor else None,
            "food": self.food.name if self.food else None, "foods": int(self.food is not None),
            "bombs": self.bombs, "coins": self.coins,
            "chain_streak": self.chain_streak, "multiplier": self.multiplier,
            "grabbed_by": self.grabbed_by, "in_water": self.in_water,
            "invulnerable": self.invulnerable_turns > 0, "invulnerable_turns": self.invulnerable_turns,
            "throw_prepared": self.throw_prepared,
            **({"torch": self.torch.name} if self.torch else {}),
            **({"weapon_ammo": self.weapon_ammo, "weapon_ammo_max": self.weapon.ammo_capacity}
               if self.weapon.ammo_capacity else {}),
        }
