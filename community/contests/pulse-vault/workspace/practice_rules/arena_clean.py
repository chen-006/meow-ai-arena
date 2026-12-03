# Generated from the shared practice rules.
from copy import deepcopy
from .equipment import Runner, equipment
from .native_simulator import NativeClassicSimulator
from .world import ClassicVisibility, Floor, WALKABLE, _radial_light, coordinates, pos_of

def _prepare_entry(floor: dict, torch_name: str | None) -> dict:
    """Recompute the opening fog and illumination from the cleaned entities and carried torch."""
    floor = deepcopy(floor)
    native = floor['native']
    opening = native['opening']
    spawn = tuple(opening['spawn'])
    runner = Runner(*spawn)
    runner.torch = equipment(torch_name, 'TORCH')
    board = Floor(depth=floor['depth'], origin=tuple(native['origin']), max_beats=floor['max_beats'], spawn=spawn, tiles=[list(row) for row in floor['tiles']], rooms=floor['rooms'], traps=floor['traps'], chests=floor['chests'], ground_items=floor['ground_items'], stock=floor['shop_stock'], enemies=[NativeClassicSimulator._enemy_from_input(row, opening['beat']) for row in floor['enemies']], wall_gold={}, active_bombs=[], opening=opening, native=native)
    sight = ClassicVisibility(board, runner)
    ox, oy = board.origin
    torches = [pos_of(row) for row in floor['objects']]
    for row in native['runtime']['tiles']:
        pos = (row['x'] - ox, row['y'] - oy)
        ambient = sum((_radial_light(pos, torch, 0, 1088) for torch in torches))
        row['light'] = ambient + sight._dynamic_light(pos, spawn)
    if not sight.initialize(spawn) or not sight.native_light_recorded:
        raise ValueError('Arena opening light could not be reproduced')
    sight.refresh(spawn)
    opening['visible'] = coordinates(sight.visible)
    opening['explored'] = deepcopy(opening['visible'])
    return floor

class ArenaCleanSimulator(NativeClassicSimulator):
    neutral_market = True
    fists_can_attack = False

    def _kill(self, enemy, cause: str) -> None:
        super()._kill(enemy, cause)
        opening = self.depth.opening
        guards = opening.get('arena_penalty_guards', ())
        if enemy.id not in guards or any((other.id in guards for other in self.depth.enemies)):
            return
        for row in opening['arena_penalty_restore']:
            pos = pos_of(row)
            tile = row['tile']
            if self.depth.tile_at(pos) == 's' and tile != 's':
                appearance = row['appearance']
                self._change_tile(pos, tile, 'ARENA_PENALTY_ROOM_OPENED')
                self._visibility._tile_appearances[pos] = (tile, appearance['name'])
                self._visibility._native_opaque[pos] = appearance.get('solid', tile not in WALKABLE)
        self._emit('ARENA_PENALTY_CLEARED', self.player.pos, perceived=True)

    def _open_chest(self, chest: dict, *, explosive: bool=False) -> None:
        super()._open_chest(chest, explosive=explosive)
        if chest not in self.depth.chests:
            for item in chest['contents'][1:]:
                self._drop_at(pos_of(chest), item)

    def _blocked_travel_rune(self, pos: tuple[int, int], native_type: str) -> None:
        self._emit('TRAVEL_RUNE_BLOCKED', pos, native_type=native_type, perceived=True)

    def _blast_shop_stock(self, area: list[tuple[int, int]]) -> None:
        pass
