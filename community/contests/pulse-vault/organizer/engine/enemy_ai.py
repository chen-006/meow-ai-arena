"""Per-spec enemy movement and Step 4 action order."""

from __future__ import annotations

from typing import TYPE_CHECKING

from .config import (
    BEAM_DAMAGE, CRUSHABLE, DIRECTIONS, GRAB_HP, OPPOSITE, ORBIT_CYCLE, SOFT_BARRIERS,
    VECTORS, WALKABLE, Direction, EnemyState, EnemyType, EnemyVariant, Tile,
)
from .models import Enemy, Player, Pos, advance

if TYPE_CHECKING:
    from .simulator import Simulator


GUARD_TYPES = frozenset({
    EnemyType.CADENCE_GUARD, EnemyType.SPLIT_GUARD, EnemyType.ARMORED_SPLIT,
})


def toward(start: Pos, end: Pos) -> tuple[Direction, ...]:
    dx, dy = end[0] - start[0], end[1] - start[1]
    horizontal = Direction.RIGHT if dx > 0 else Direction.LEFT
    vertical = Direction.DOWN if dy > 0 else Direction.UP
    axes = ((horizontal, dx), (vertical, dy)) if abs(dx) > abs(dy) else ((vertical, dy), (horizontal, dx))
    return tuple(direction for direction, distance in axes if distance != 0)


def distance(first: Pos, second: Pos) -> int:
    return abs(first[0] - second[0]) + abs(first[1] - second[1])


def shade_is_phased(player: Player, enemy: Enemy) -> bool:
    dx, dy = VECTORS[player.facing]
    return (enemy.x - player.x) * dx + (enemy.y - player.y) * dy > 0


def _strike_player(game: Simulator, enemy: Enemy) -> None:
    game._damage_player(enemy.stats.damage, f"enemy:{enemy.id}")


def _greedy_move(game: Simulator, enemy: Enemy, *, crush: bool = False) -> None:
    for direction in toward(enemy.pos, game.player.pos):
        destination = advance(enemy.pos, direction)
        if destination == game.player.pos:
            _strike_player(game, enemy)
            return
        if crush and game.depth.tile_at(destination) in CRUSHABLE:
            game._change_tile(destination, Tile.GROUND, "WALL_BROKEN")
        if game._can_enter(destination):
            game._move_enemy(enemy, destination)
            return


def _route_move(game: Simulator, enemy: Enemy) -> None:
    is_axis_hopper = enemy.type == EnemyType.AXIS_HOPPER
    if is_axis_hopper and game.beat % 2 == 0:
        return
    direction = enemy.state_phase if is_axis_hopper else ORBIT_CYCLE[enemy.state_phase]
    destination = advance(enemy.pos, direction)
    if destination == game.player.pos:
        _strike_player(game, enemy)
        return
    if game._can_enter(destination):
        enemy.state_phase = OPPOSITE[direction] if is_axis_hopper else (enemy.state_phase + 1) % 4
        game._move_enemy(enemy, destination)
    elif is_axis_hopper:
        enemy.state_phase = OPPOSITE[direction]


def _guard(game: Simulator, enemy: Enemy) -> None:
    if enemy.split:
        destination = advance(enemy.pos, enemy.flee_dir)
        if game._can_enter(destination):
            game._move_enemy(enemy, destination)
    else:
        enemy.primed = game.beat % 2 == 0
        if enemy.primed:
            game._emit("PRIMED", enemy.pos, enemy_id=enemy.id)
        else:
            _greedy_move(game, enemy)


def _patrol(game: Simulator, enemy: Enemy) -> None:
    destination = advance(enemy.pos, enemy.patrol_dir)
    if destination == game.player.pos:
        _strike_player(game, enemy)
    elif game._can_enter(destination):
        game._move_enemy(enemy, destination)
    else:
        enemy.patrol_dir = OPPOSITE[enemy.patrol_dir]


def _wisp(game: Simulator, enemy: Enemy) -> None:
    if distance(enemy.pos, game.player.pos) == 1:
        _strike_player(game, enemy)
        return
    neighbors = [advance(enemy.pos, direction) for direction in DIRECTIONS]
    moves = [pos for pos in neighbors if game._can_enter(pos)]
    if moves:
        game._move_enemy(enemy, game._rng.choice(moves))


def _stalker(game: Simulator, enemy: Enemy) -> None:
    if distance(enemy.pos, game.player.pos) != 1:
        _greedy_move(game, enemy)
    elif game.player.grabbed_by is None:
        enemy.move_to(game.player.pos)
        enemy.grabbing = True
        enemy.hp = enemy.max_hp = GRAB_HP[enemy.type]
        game.player.grabbed_by = enemy.id
        game.player.reset_chain()
        game._emit("GRAB", enemy.pos, enemy_id=enemy.id, perceived=True)


def _normal(enemy: Enemy) -> None:
    enemy.ai_state = EnemyState.NORMAL
    enemy.state_dir = None


def _stun(game: Simulator, enemy: Enemy) -> None:
    enemy.ai_state = EnemyState.STUNNED
    enemy.state_dir = None
    enemy.stun_turns = 2
    if not game.done:
        game._emit("STUNNED", enemy.pos, enemy_id=enemy.id)


def _charge(game: Simulator, enemy: Enemy) -> None:
    origin = enemy.pos
    destination = advance(origin, enemy.state_dir)
    if destination == game.player.pos:
        _strike_player(game, enemy)
        _stun(game, enemy)
        return
    passable = game._can_enter(destination)
    if game.depth.tile_at(destination) in SOFT_BARRIERS:
        game._change_tile(destination, Tile.GROUND, "WALL_BROKEN")
    if not passable:
        _stun(game, enemy)
        return
    game._move_enemy(enemy, destination)
    if enemy.x != origin[0]:
        enemy.state_dir = Direction.RIGHT if enemy.x > origin[0] else Direction.LEFT
    elif enemy.y != origin[1]:
        enemy.state_dir = Direction.DOWN if enemy.y > origin[1] else Direction.UP


def _ram_warden(game: Simulator, enemy: Enemy) -> None:
    if enemy.ai_state == EnemyState.STUNNED:
        enemy.stun_turns -= 1
        if enemy.stun_turns == 0:
            _normal(enemy)
        return
    if enemy.ai_state == EnemyState.CHARGING:
        _charge(game, enemy)
        return
    directions = toward(enemy.pos, game.player.pos)
    separation = distance(enemy.pos, game.player.pos)
    if len(directions) == 1 and separation <= 6:
        direction = directions[0]
        if all(
            game._can_enter(advance(enemy.pos, direction, step))
            for step in range(1, separation)
        ):
            enemy.ai_state = EnemyState.CHARGING
            enemy.state_dir = direction
            game._emit("CHARGE", enemy.pos, enemy_id=enemy.id, direction=direction)
            _charge(game, enemy)
            return
    _greedy_move(game, enemy)


def _release_beam(game: Simulator, wyrm: Enemy) -> None:
    direction = wyrm.state_dir
    origin = wyrm.pos
    beam = []
    destination = advance(origin, direction)
    while game.depth.tile_at(destination) in WALKABLE:
        beam.append(destination)
        destination = advance(destination, direction)
    _normal(wyrm)
    game._emit("PULSE_BEAM", cells=beam)
    affected = set(beam)
    for target in game._live_enemies():
        if target.pos in affected:
            game._damage_enemy(target, BEAM_DAMAGE, "beam", origin=origin, attacker=f"enemy:{wyrm.id}")
    if game.player.pos in affected:
        game._damage_player(BEAM_DAMAGE, f"enemy:{wyrm.id}")


def _beam_wyrm(game: Simulator, enemy: Enemy) -> None:
    elapsed = game.beat - enemy.next_action_beat
    if elapsed < 0:
        return
    if enemy.ai_state == EnemyState.CHARGING_BEAM:
        enemy.next_action_beat = game.beat + 2
        _release_beam(game, enemy)
        return
    if elapsed % 2:
        return
    enemy.next_action_beat = game.beat + 2
    px, py = game.player.pos
    if enemy.variant != EnemyVariant.BRAWLER and py == enemy.y and 2 <= abs(px - enemy.x) <= 8:
        direction = Direction.RIGHT if px > enemy.x else Direction.LEFT
        if all(
            game.depth.tile_at(advance(enemy.pos, direction, step)) in WALKABLE
            for step in range(1, abs(px - enemy.x))
        ):
            enemy.ai_state = EnemyState.CHARGING_BEAM
            enemy.state_dir = direction
            enemy.next_action_beat = game.beat + 1
            game._emit("CHARGE_BEAM", enemy.pos, enemy_id=enemy.id, direction=direction)
            return
    _greedy_move(game, enemy, crush=True)


def _water_action_beat(enemy: Enemy, beat: int) -> bool:
    if enemy.type == EnemyType.STATIC_CORE:
        return False
    if enemy.type in (EnemyType.AXIS_HOPPER, EnemyType.PATROL_HUSK) or (
        enemy.type in GUARD_TYPES and not enemy.split
    ):
        return beat % 2 == 1
    return True


def resolve_enemies(game: Simulator) -> None:
    for enemy in game._live_enemies():
        if enemy.hp <= 0 or enemy.grabbing or not enemy.awake or enemy.id in game._knocked_back:
            continue
        kind = enemy.type
        if enemy.in_water and _water_action_beat(enemy, game.beat):
            game._escape_water(enemy)
            enemy.primed = False
            continue
        if kind in GUARD_TYPES:
            _guard(game, enemy)
        elif kind in (EnemyType.AXIS_HOPPER, EnemyType.ORBIT_CUBE):
            _route_move(game, enemy)
        elif kind == EnemyType.PATROL_HUSK and game.beat % 2 == 1:
            _patrol(game, enemy)
        elif kind in (EnemyType.DRIFT_WISP, EnemyType.CHAOS_WISP_KING):
            if enemy.variant == EnemyVariant.RAPID or game.beat % 2 == 1:
                _wisp(game, enemy)
        elif kind == EnemyType.SHY_SHADE and not enemy.phased_out:
            _greedy_move(game, enemy)
        elif kind in GRAB_HP:
            _stalker(game, enemy)
        elif kind == EnemyType.DUSK_CHASER:
            _greedy_move(game, enemy)
        elif kind == EnemyType.RAM_WARDEN:
            _ram_warden(game, enemy)
        elif kind == EnemyType.BEAM_WYRM:
            _beam_wyrm(game, enemy)
        if game.player.hp <= 0:
            return

    for enemy in game._live_enemies():
        if enemy.type == EnemyType.SHY_SHADE:
            enemy.phased_out = shade_is_phased(game.player, enemy)
