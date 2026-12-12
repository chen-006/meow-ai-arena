#include "weapons.hpp"

#include <array>

namespace duet {
namespace {

enum class Shape { Dagger, Spear, Longsword, Broadsword, Rapier, Cat, Whip, Flail };

Shape weaponShape(std::string_view weapon) {
    constexpr std::string_view material = "titanium_";
    if (weapon.starts_with(material)) weapon.remove_prefix(material.size());
    if (weapon == "spear") return Shape::Spear;
    if (weapon == "longsword") return Shape::Longsword;
    if (weapon == "broadsword") return Shape::Broadsword;
    if (weapon == "rapier") return Shape::Rapier;
    if (weapon == "cat") return Shape::Cat;
    if (weapon == "whip") return Shape::Whip;
    if (weapon == "flail") return Shape::Flail;
    return Shape::Dagger;
}

} // namespace

bool isThrowingSpear(std::string_view weapon) {
    return weapon == "spear" || weapon == "titanium_spear";
}

bool throwableWeapon(std::string_view weapon) {
    return weapon == "basic" || weapon == "blade" || isThrowingSpear(weapon);
}

WeaponAction planWeaponAction(Game& game, const Player& player, Point direction) {
    WeaponAction action;
    if (direction == Point{}) return action;

    const Point left{direction.y, -direction.x};
    const auto offset = [&](int forward, int sideways) {
        return Point{player.pos.x + forward * direction.x + sideways * left.x,
                     player.pos.y + forward * direction.y + sideways * left.y};
    };
    const Point front = offset(1, 0);
    Enemy* frontEnemy = game.enemyAt(front);
    const bool canStepForward = game.canPlayerEnter(front);
    const bool canAdvance = canStepForward && frontEnemy == nullptr;
    if (player.weapon == "fists" && !(frontEnemy && frontEnemy->kind == "BELL")) {
        action.move = canAdvance;
        action.moveAfterMiss = canStepForward && frontEnemy != nullptr;
        return action;
    }
    if (player.weapon == "golden_lute") {
        action.move = canAdvance;
        action.moveAfterMiss = canStepForward && frontEnemy != nullptr;
        return action;
    }
    const auto add = [&](Point pos, bool knockback = false) {
        if (Enemy* target = game.enemyAt(pos)) {
            action.targets.push_back({pos, target, 1, knockback});
            return true;
        }
        return false;
    };

    switch (weaponShape(player.weapon)) {
    case Shape::Dagger:
        add(front);
        break;
    case Shape::Spear:
        add(front);
        if (game.canEnter(front)) add(offset(2, 0));
        break;
    case Shape::Longsword:
        action.hitsMultiple = true;
        add(front);
        if (game.canEnter(front)) add(offset(2, 0));
        break;
    case Shape::Broadsword:
        action.hitsMultiple = true;
        add(front);
        add(offset(1, 1));
        add(offset(1, -1));
        break;
    case Shape::Rapier:
        if (!add(front) && canAdvance && add(offset(2, 0))) {
            action.targets.front().damageMultiplier = 2;
            action.targets.front().requiresMove = true;
            action.move = true;
        }
        break;
    case Shape::Cat: {
        constexpr std::array sideOffsets{Point{1, 1}, Point{1, -1}, Point{0, 1}, Point{0, -1}};
        add(front);
        for (Point side : sideOffsets) {
            add(offset(side.x, side.y));
        }
        action.moveAfterHit = canAdvance;
        break;
    }
    case Shape::Whip:
        for (int sideways : {0, 1, -1, 2, -2}) {
            add(offset(1, sideways));
        }
        break;
    case Shape::Flail: {
        constexpr std::array offsets{Point{1, 1}, Point{0, 1}, Point{1, -1}, Point{0, -1}, Point{1, 0}};
        action.hitsMultiple = true;
        for (Point point : offsets) add(offset(point.x, point.y), true);
        break;
    }
    }

    if (action.targets.empty()) action.move = canAdvance;
    else action.moveAfterMiss = canAdvance;
    return action;
}

} // namespace duet
