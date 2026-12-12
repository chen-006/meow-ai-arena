#pragma once

#include "game.hpp"

namespace duet {

struct WeaponTarget {
    Point pos;
    Enemy* enemy;
    int damageMultiplier = 1;
    bool knockback = false;
    bool requiresMove = false;
};

struct WeaponAction {
    std::vector<WeaponTarget> targets;
    bool move = false;
    bool moveAfterHit = false;
    bool moveAfterMiss = false;
    bool hitsMultiple = false;
};

bool throwableWeapon(std::string_view weapon);
bool isThrowingSpear(std::string_view weapon);
WeaponAction planWeaponAction(Game& game, const Player& player, Point direction);

} // namespace duet
