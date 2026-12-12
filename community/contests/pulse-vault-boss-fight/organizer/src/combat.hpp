#pragma once

#include "game.hpp"

namespace duet {

int enemyBaseHp(std::string_view kind);
int commonEnemyPriority(const Enemy& enemy);
void initCommonEnemy(Game& game, Enemy& enemy);
void actCommonEnemy(Game& game, Enemy& enemy);
void frightenCommonEnemies(Game& game);
void finishCommonEnemyActions(Game& game, const std::vector<Enemy*>& ordered);
void decorateCommonEnemy(const Game& game, const Enemy& enemy, Json& observation);
bool interceptCommonEnemyHit(Game& game, Enemy& enemy, int damage, std::string_view source,
                             Point incoming);
void onCommonEnemyDamaged(Game& game, Enemy& enemy, std::string_view source, Point incoming);
void onCommonEnemyForcedMove(Enemy& enemy, Point direction);
bool resolveGrabbedInput(Game& game, Player& player, Point direction);
void releaseMonkeyGrab(Game& game, Enemy& enemy);
bool monkeyCoversHazard(const Game& game, const Player& player);
void beheadSkeleton(Game& game, Enemy& enemy, Point direction);
bool specterSheltered(const Game& game, const Enemy& enemy);
bool phaseableTile(char tile);
bool phaseableEnemy(std::string_view kind);

} // namespace duet
