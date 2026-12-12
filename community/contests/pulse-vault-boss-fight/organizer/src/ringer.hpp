#pragma once

#include "game.hpp"

namespace duet {

void setupRinger(Game& game);
void actRinger(Game& game, Enemy& boss);
bool hitStunnedRinger(Game& game, Enemy& enemy, std::string_view weapon, std::string_view source);
bool interceptRingerHit(Game& game, Player& player, Enemy& enemy);
void onRingerEnemyDefeated(Game& game, const Enemy& enemy);
void finishRingerBeat(Game& game);
void updateCoffins(Game& game);
void updateBellResummons(Game& game);
bool ringEncounterBell(Game& game, Point pos, std::string_view source);

} // namespace duet
