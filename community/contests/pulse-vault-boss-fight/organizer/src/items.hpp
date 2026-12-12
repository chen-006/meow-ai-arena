#pragma once

#include "game.hpp"

namespace duet {

Json equipmentCatalog();
int validateLoadout(const Json& loadout, std::string_view level);
void equip(Player& player, const Json& loadout, int leadBaseHp);
bool isFood(std::string_view id);
void useItem(Game& game, Player& player, std::size_t slot, bool foodOnly);

} // namespace duet
