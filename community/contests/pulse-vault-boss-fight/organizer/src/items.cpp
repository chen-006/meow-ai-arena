#include "items.hpp"

#include "combat.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <set>
#include <stdexcept>

namespace duet {
namespace {

struct Item {
    std::string_view id;
    std::string_view slot;
    int cost;
    int bonusHp;
    int armor;
    int bonusDamage;
    int heal;
    int extraConsumableSlots = 0;
    int countPerPurchase = 0;

    bool labOnly() const { return id.starts_with("titanium_"); }
    bool isConsumable() const { return heal > 0 || countPerPurchase > 0; }
    bool stacks() const { return countPerPurchase > 1; }
};

constexpr std::array items{
    Item{"basic", "weapon", 0, 0, 0, 0, 0},
    Item{"spear", "weapon", 150, 0, 0, 0, 0},
    Item{"longsword", "weapon", 175, 0, 0, 0, 0},
    Item{"broadsword", "weapon", 150, 0, 0, 0, 0},
    Item{"rapier", "weapon", 275, 0, 0, 0, 0},
    Item{"cat", "weapon", 200, 0, 0, 0, 0},
    Item{"whip", "weapon", 100, 0, 0, 0, 0},
    Item{"flail", "weapon", 300, 0, 0, 0, 0},
    Item{"blade", "weapon", 175, 0, 0, 1, 0},
    Item{"titanium_spear", "weapon", 250, 0, 0, 1, 0},
    Item{"titanium_longsword", "weapon", 300, 0, 0, 1, 0},
    Item{"titanium_broadsword", "weapon", 188, 0, 0, 1, 0},
    Item{"titanium_rapier", "weapon", 300, 0, 0, 1, 0},
    Item{"titanium_cat", "weapon", 300, 0, 0, 1, 0},
    Item{"titanium_whip", "weapon", 125, 0, 0, 1, 0},
    Item{"titanium_flail", "weapon", 300, 0, 0, 1, 0},
    Item{"heart", "charm", 125, 2, 0, 0, 0},
    Item{"armor", "armor", 50, 0, 1, 0, 0},
    Item{"chainmail", "armor", 150, 0, 2, 0, 0},
    Item{"platemail", "armor", 350, 0, 3, 0, 0},
    Item{"heavyplate", "armor", 600, 0, 4, 0, 0},
    Item{"apple", "food", 25, 0, 0, 0, 2},
    Item{"cheese", "food", 63, 0, 0, 0, 4},
    Item{"chicken", "food", 100, 0, 0, 0, 6},
    Item{"ham", "food", 163, 0, 0, 0, 8},
    Item{"backpack", "bag", 40, 0, 0, 0, 0, 1},
    Item{"bomb", "bomb", 50, 0, 0, 0, 0},
    Item{"throwing_stars", "consumable", 100, 0, 0, 0, 0, 0, 3},
    Item{"scroll_fireball", "consumable", 125, 0, 0, 0, 0, 0, 1},
    Item{"scroll_fear", "consumable", 175, 0, 0, 0, 0, 0, 1},
};

const Item& itemById(std::string_view id) {
    for (const Item& item : items) {
        if (item.id == id) return item;
    }
    throw std::invalid_argument("unknown equipment: " + std::string(id));
}

void hitWithConsumable(Game& game, Enemy& enemy, int damage, std::string_view source, Point direction) {
    if (enemy.encounterManaged || enemy.kind == "BELL_WARDEN" || enemy.kind == "CONDUCTOR" ||
        phaseableEnemy(enemy.kind)) {
        game.event("BLOCKED_HIT", {{"enemy", enemy.id}, {"source", source}});
        return;
    }
    game.hurtEnemy(enemy, damage, source, direction);
}

void throwStar(Game& game, const Player& player) {
    const Point direction = player.lastMove;
    for (Point cell = player.pos + direction; game.canEnter(cell); cell = cell + direction) {
        if (Enemy* target = game.enemyAt(cell)) {
            hitWithConsumable(game, *target, 3, "THROWING_STARS", direction);
            return;
        }
    }
}

void castFireball(Game& game, const Player& player) {
    struct Target {
        Enemy* enemy;
        Point direction;
    };
    std::vector<Target> targets;
    for (const Point direction : {Point{-1, 0}, Point{1, 0}}) {
        for (Point cell = player.pos + direction; game.canEnter(cell); cell = cell + direction) {
            if (Enemy* enemy = game.enemyAt(cell)) targets.push_back({enemy, direction});
        }
    }
    for (const auto& target : targets) {
        hitWithConsumable(game, *target.enemy, 8, "SCROLL_FIREBALL", target.direction);
    }
}

} // namespace

Json equipmentCatalog() {
    Json catalog = Json::array();
    for (const Item& item : items) {
        Json levels = {"lab"};
        if (!item.labOnly()) {
            levels.push_back("ringer");
            levels.push_back("duet");
            levels.push_back("relay");
        }
        Json entry = {{"id", item.id}, {"slot", item.slot}, {"cost", item.cost},
                           {"bonus_hp", item.bonusHp}, {"armor", item.armor},
                           {"bonus_damage", item.bonusDamage}, {"heal", item.heal},
                           {"extra_food_slots", item.extraConsumableSlots}, {"levels", std::move(levels)}};
        if (item.countPerPurchase > 0) entry["count_per_purchase"] = item.countPerPurchase;
        catalog.push_back(std::move(entry));
    }
    return {{"experimental", true}, {"items", std::move(catalog)}};
}

int validateLoadout(const Json& loadout, std::string_view level) {
    if (!loadout.is_object()) throw std::invalid_argument("loadout must be an object");
    int cost = 0;
    for (auto field = loadout.begin(); field != loadout.end(); ++field) {
        if (field.key() != "lead" && field.key() != "partner") {
            throw std::invalid_argument("unknown player in loadout: " + field.key());
        }
        if (!field->is_array()) throw std::invalid_argument("player loadout must be an array");
        std::set<std::string_view> occupied;
        int consumableCount = 0;
        int capacity = 1;
        for (const Json& id : *field) {
            if (!id.is_string()) throw std::invalid_argument("equipment ID must be a string");
            const Item& item = itemById(id.get_ref<const std::string&>());
            if (item.labOnly() && level != "lab") {
                throw std::invalid_argument("equipment is unavailable in " + std::string(level) +
                                            ": " + std::string(item.id));
            }
            if ((item.isConsumable() || item.extraConsumableSlots > 0) && field.key() != "lead") {
                throw std::invalid_argument("only Lead can carry consumables or a backpack");
            }
            if (item.slot == "bomb" && field.key() != "lead") {
                throw std::invalid_argument("only Lead can carry bombs");
            }
            if (item.isConsumable()) {
                if (!item.stacks() || occupied.insert(item.id).second) ++consumableCount;
            } else if (item.slot != "bomb" && !occupied.insert(item.slot).second) {
                throw std::invalid_argument("conflicting equipment slot: " + std::string(item.slot));
            }
            capacity += item.extraConsumableSlots;
            if (item.cost > std::numeric_limits<int>::max() - cost) {
                throw std::invalid_argument("loadout cost exceeds the supported range");
            }
            cost += item.cost;
        }
        if (consumableCount > capacity) throw std::invalid_argument("too many consumables for available slots");
    }
    return cost;
}

void equip(Player& player, const Json& loadout, int leadBaseHp) {
    player.maxHp = player.id == "partner" ? 10 : leadBaseHp;
    player.armor = 0;
    player.damage = 1;
    player.items.clear();
    player.weapon = "basic";
    player.consumables = {};
    player.bombs = 0;
    const auto equipment = loadout.find(player.id);
    if (equipment != loadout.end()) {
        std::size_t nextSlot = 0;
        for (const Json& id : *equipment) {
            const Item& item = itemById(id.get_ref<const std::string&>());
            if (item.isConsumable()) {
                if (item.stacks()) {
                    const auto stack = std::ranges::find(player.consumables, item.id, &ConsumableSlot::id);
                    if (stack != player.consumables.end()) {
                        stack->count += item.countPerPurchase;
                        continue;
                    }
                }
                player.consumables.at(nextSlot++) = {std::string(item.id), std::max(1, item.countPerPurchase)};
            }
            player.maxHp += item.bonusHp;
            player.damage += item.bonusDamage;
            player.armor += item.armor;
            player.items.emplace_back(item.id);
            if (item.slot == "weapon") player.weapon = item.id;
            if (item.slot == "bomb") ++player.bombs;
        }
    }
    player.hp = player.maxHp;
}

bool isFood(std::string_view id) {
    return !id.empty() && itemById(id).heal > 0;
}

void useItem(Game& game, Player& player, std::size_t slot, bool foodOnly) {
    ConsumableSlot& carried = player.consumables.at(slot);
    if (player.hp <= 0 || game.turn <= player.frozenUntil || carried.count <= 0) return;
    const Item& item = itemById(carried.id);
    if (foodOnly && item.heal <= 0) return;
    if (item.id == "throwing_stars" && player.lastMove == Point{}) return;

    Json details = {{"player", player.id}, {"item", item.id}, {"slot", slot + 1}};
    if (item.heal > 0) {
        const int healed = std::min(item.heal, player.maxHp - player.hp);
        player.hp += healed;
        player.invulnerableUntil = std::max(player.invulnerableUntil, game.turn);
        details["healed"] = healed;
        game.event("FOOD_USED", std::move(details));
    } else {
        game.event("ITEM_USED", std::move(details));
        if (item.id == "throwing_stars") throwStar(game, player);
        else if (item.id == "scroll_fireball") castFireball(game, player);
        else if (item.id == "scroll_fear") frightenCommonEnemies(game);
    }
    if (--carried.count == 0) {
        const auto inventoryEntry = std::ranges::find(player.items, carried.id);
        if (inventoryEntry != player.items.end()) player.items.erase(inventoryEntry);
        carried.id.clear();
    }
}

} // namespace duet
