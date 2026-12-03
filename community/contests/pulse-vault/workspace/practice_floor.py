"""Run public practice floors and drills with the shared practice rules."""

from copy import deepcopy
from pathlib import Path
from random import Random
import json

from practice_rules.arena_clean import ArenaCleanSimulator, _prepare_entry
from practice_rules.enemy_behavior import BATS, ClassicEnemy
from practice_rules.player_view import PLAYER_OBSERVATION_VERSION, PLAYER_OBSERVATION_VERSIONS, PlayerView
from practice_rules.world import WALKABLE, coordinates, pos_of


def _trapdoor_drill():
    """Hand-built corridor with one skeleton and one trapdoor."""
    tiles = ["######", "#...>#", "######"]
    spawn = [1, 1]
    return {
        "depth": 1, "tiles": tiles, "max_beats": 20,
        "rooms": [], "chests": [], "ground_items": [], "shop_stock": [], "objects": [],
        "traps": [{"x": 2, "y": 1, "type": "TRAPDOOR"}],
        "enemies": [{"x": 3, "y": 1, "id": 1, "native_id": 3, "native_type": "Skeleton",
                     "awake": True, "next_action_beat": 2}],
        "native": {
            "origin": [0, 0],
            "opening": {
                "beat": 1, "song_end_beat": 21, "spawn": spawn, "visible": [spawn],
                "player": {"hp": 6, "max_hp": 6, "weapon": "WeaponSpear", "shovel": "ShovelBasic",
                           "armor": None, "food": None, "bombs": 1, "coins": 0, "chain_streak": 0,
                           "multiplier": 1, "facing": "RIGHT", "in_water": False, "invulnerable_turns": 2},
            },
            "runtime": {"tiles": [{"x": x, "y": y} for y, row in enumerate(tiles) for x in range(len(row))]},
        },
    }


def _enemy(x, y, identity, *, boss=False):
    native_id, native_type = identity
    return {"x": x, "y": y, "native_id": native_id, "native_type": native_type, "is_boss": boss}


def _course_floor(depth, tiles, spawn, enemies, *, beats, items=(), stock=(), trapdoor=None):
    appearances = {"#": "Bedrock", ".": "Floor", "~": "Water", ">": "Stairs", "<": "StairsLocked"}
    return {
        "depth": depth, "tiles": tiles, "max_beats": beats,
        "rooms": [], "chests": [], "ground_items": list(items), "shop_stock": list(stock), "objects": [],
        "traps": [] if trapdoor is None else [{"x": trapdoor[0], "y": trapdoor[1], "type": "TRAPDOOR"}],
        "enemies": [{**enemy, "id": index} for index, enemy in enumerate(enemies, 1)],
        "native": {
            "origin": [0, 0],
            "opening": {
                "beat": 1, "song_end_beat": beats + 1, "spawn": list(spawn), "visible": [list(spawn)],
                "player": {"hp": 6, "max_hp": 6, "weapon": "WeaponDagger", "shovel": "ShovelBasic",
                           "armor": None, "food": None, "bombs": 1, "coins": 0, "chain_streak": 0,
                           "multiplier": 1, "facing": "RIGHT", "in_water": False, "invulnerable_turns": 2},
            },
            "runtime": {"tiles": [
                {"x": x, "y": y, "name": appearances[tile], "solid": tile == "#"}
                for y, row in enumerate(tiles) for x, tile in enumerate(row)
            ]},
        },
    }


def _cues_drill():
    """Let the player compare a diagonal strike with a bounce back to spawn."""
    floor = _course_floor(1, [
        "#########",
        "#.......#",
        "#.......#",
        "#....#..#",
        "#...#...#",
        "#.......#",
        "#.......#",
        "#......>#",
        "#########",
    ], (4, 5), [{"x": 4, "y": 3, "native_type": "PracticeWeaver", "max_hp": 3,
                  "damage": 2, "awake": True}], beats=24)
    floor["traps"].append({"x": 5, "y": 5, "type": "BOUNCE_LEFT",
                           "native_type": 1, "native_subtype": 1, "direction": "LEFT"})
    return floor


def _course_floors(*, legacy_layout=False, legacy_dry_course=False):
    """Three handwritten boards and public practice encounters."""
    first_tiles = [
        "##################",
        "##################",
        "#######.....######",
        "#######.....######",
        "########.#########",
        "#..~..........####",
        "##.#######..~.####",
        "##.#######.....>##",
        "##################",
    ]
    second_tiles = [
        "##################",
        "##################",
        "##.....####.....##",
        "##.....###......##",
        "#...............##",
        "##.....####..~..>#",
        "##.....####.~~..##",
        "###########.######",
        "###########.######",
        "##################",
    ]
    if legacy_dry_course:
        first_tiles[5:8] = ["#..............>.#", "##.#######....####", "##.#######....####"]
        second_tiles = [row.replace("~", ".") for row in second_tiles]
    first = _course_floor(
        1, first_tiles,
        (2, 5), [_enemy(5, 5, (0, "Slime")), _enemy(13, 7, (3, "Skeleton"))], beats=64, trapdoor=(2, 7),
        items=({"x": 6, "y": 5, "kind": "COINS", "amount": 95},), stock=(
            {"id": 1, "x": 9, "y": 3, "price": 75,
             "drop": {"kind": "WEAPON", "native_type": "WeaponTitaniumDagger"}},
            {"id": 2, "x": 11, "y": 3, "price": 45,
             "drop": {"kind": "ARMOR", "native_type": "ArmorLeather"}},
        ))
    second = _course_floor(
        2, second_tiles,
        (4, 4), [_enemy(12, 4, (4, "Skeleton2")), _enemy(14, 6, (1, "Slime2"))], beats=72, trapdoor=(11, 8),
        items=({"x": 10, "y": 4, "kind": "COINS", "amount": 30},
               {"x": 12, "y": 3, "kind": "FOOD", "native_type": "Food2"}), stock=(
            {"id": 1, "x": 14, "y": 2, "price": 36,
             "drop": {"kind": "WEAPON", "native_type": "WeaponSpear"}},
        ))
    # Keep the original guard available when verifying an older replay.
    if legacy_layout:
        dragon = _enemy(14, 6, (402, "Dragon"), boss=True)
    else:
        dragon = _enemy(14, 6, (403, "Dragon2"), boss=True)
    third = _course_floor(3, [
        "##################",
        "##################",
        "##################",
        "###.....#.......##",
        "###.....#.......##",
        "###.............<#",
        "###.....#.......##",
        "###.....#.......##",
        "############.#####",
        "###########...####",
        "##################",
    ], (5, 5), [_enemy(13, 4, (407, "Minotaur"), boss=True), dragon], beats=84)
    third["native"]["opening"]["exit_locks"] = [{"pos": [16, 5], "guards": [1, 2]}]
    return [first, second, third]


def _course_penalty_guards(depth, spawn_x, spawn_y):
    left, right = spawn_x - 2, spawn_x + 2
    top, bottom = spawn_y - 2, spawn_y + 2
    if depth == 2:
        return [
            _enemy(left, top, (402, "Dragon"), boss=True),
            _enemy(right, top, (3, "Skeleton")),
            _enemy(left, bottom, (11, "Ghost")),
            _enemy(right, bottom, (6, "Bat")),
        ]
    return [
        _enemy(left, top, (4, "Skeleton2")),
        _enemy(right, top, (11, "Ghost")),
        _enemy(left, bottom, (7, "Bat2")),
        _enemy(right, bottom, (401, "BatMiniboss2"), boss=True),
    ]


def _course_penalty_floor(baseline, *, legacy_slimes=False):
    """Add a public practice penalty room to the next floor's entry."""
    floor = deepcopy(baseline)
    native = floor["native"]
    opening = native["opening"]
    spawn_x, spawn_y = opening["spawn"]
    tiles = [list(row) for row in floor["tiles"]]
    restore = []
    for row in native["runtime"]["tiles"]:
        x, y = row["x"], row["y"]
        if max(abs(x - spawn_x), abs(y - spawn_y)) == 3:
            restore.append({"x": x, "y": y, "tile": tiles[y][x], "appearance": row.copy()})
            tiles[y][x] = "s"
            row.update(name="StoneWall", solid=True)
    floor["tiles"] = ["".join(row) for row in tiles]
    next_id = max(enemy["id"] for enemy in floor["enemies"]) + 1
    if legacy_slimes:
        guards = [_enemy(spawn_x + dx, spawn_y + dy, (0, "Slime"))
                  for dy in (-2, 2) for dx in (-2, 2)]
    else:
        guards = _course_penalty_guards(floor["depth"], spawn_x, spawn_y)
        # Use a public practice seed with the shared per-entity generator.
        rng = Random(f"course-penalty-room/v2:{floor['depth']}")
        for guard in guards:
            if guard["native_id"] in BATS:
                guard["random_state"] = [rng.getrandbits(24) for _ in range(3)]
    for index, guard in enumerate(guards, next_id):
        floor["enemies"].append({**guard, "id": index, "awake": True})
    opening["arena_penalty_guards"] = list(range(next_id, next_id + len(guards)))
    opening["arena_penalty_restore"] = restore
    return floor


def _historical_opening(floor, path):
    changes = json.loads(path.read_text(encoding="utf-8"))
    for layer, delta in changes.items():
        remove = {tuple(pos) for pos in delta["remove"]}
        floor[layer] = [row for row in floor[layer] if pos_of(row) not in remove]
        for index, row in delta["insert"]:
            floor[layer].insert(index, row)
    return floor


class FloorPractice(ArenaCleanSimulator):
    def __init__(self, name, *, drill=None, legacy_penalty=False, legacy_layout=False,
                 legacy_dry_course=False, historical_opening=False):
        self._legacy_penalty = legacy_penalty
        if drill is not None:
            self._floor_data = [drill]
            self.source_kind = "synthetic"
        elif name == "course":
            self._floor_data = _course_floors(legacy_layout=legacy_layout, legacy_dry_course=legacy_dry_course)
            self.source_kind = "synthetic"
        elif name == "trapdoor":
            self._floor_data = [_trapdoor_drill()]
            self.source_kind = "synthetic"
        else:
            root = Path(__file__).resolve().parent
            map_path = root / "practice_maps" / f"{name}.json"
            floor = json.loads(map_path.read_text(encoding="utf-8"))
            if historical_opening:
                floor = _historical_opening(floor, root / "replay_compat" / map_path.name)
            if floor["depth"] != 1:
                raise ValueError("Expected one 1-1 practice opening")
            self._floor_data = [floor]
            self.source_kind = "practice_opening"
        self.allow_unverified = False
        self._player_observation_version = PLAYER_OBSERVATION_VERSION
        self._gaps = []
        self._gap_keys = set()
        self._knocked_back = set()
        self.turn_id = 0
        self.total_beats = 0
        self.reason = self.exit_reason = self._transition = self._attack_source = None
        self._legacy_blast_traps = False
        self._start_index = 0
        self._load_floor(0)

    def _practice_entry(self, index):
        floor = self._floor_data[index]
        if index == self._start_index:
            torch = floor["native"]["opening"]["player"].get("torch")
        else:
            torch = self.player.torch.name if self.player.torch else None
            if self._transition in {"TRAPDOOR", "SONG_END"}:
                floor = _course_penalty_floor(floor, legacy_slimes=self._legacy_penalty)
        return _prepare_entry(floor, torch)

    def observe(self):
        return self._player_view.turn(self.turn_id, self.beat)

    @property
    def player_observation_version(self):
        return self._player_observation_version

    def use_replay_observation_version(self, version):
        if version not in PLAYER_OBSERVATION_VERSIONS:
            raise ValueError("不支持的玩家观测版本。")
        self._player_observation_version = version

    def final(self):
        return self.player_game_over()


class _PracticeWeaver(ClassicEnemy):
    _diagonals = ((-1, -1), (1, -1), (-1, 1), (1, 1))

    def strike_cells(self, game):
        return {(self.x + dx, self.y + dy) for dx, dy in self._diagonals
                if game.depth.tile_at((self.x + dx, self.y + dy)) in WALKABLE}

    def act(self, game):
        if (game.beat - 1) % 6 == 1 and game.player.pos in self.strike_cells(game):
            game._damage_player(self.damage, "practice_melee", melee_attacker=self)
        return True

    def warning(self, game, beat):
        phase = (beat - 1) % 6
        if phase not in (0, 1):
            return None, ()
        return ("FORMING" if phase == 0 else "IMMINENT"), self.strike_cells(game)


class _CuePracticeView(PlayerView):
    def turn(self, turn_id, beat):
        result = super().turn(turn_id, beat)
        visible = {tuple(cell) for cell in result["visible"]}
        result["signals"] = []
        if self.game.depth.enemies:
            weaver, = self.game.depth.enemies
            sight = self.game._visibility
            if not sight.sees_actor_at(weaver.pos, self.game.player.pos):
                result["enemies"] = []
            if not sight._clear_sight(self.game.player.pos, weaver.pos):
                result["silhouettes"] = []
            stage, cells = weaver.warning(self.game, beat)
            result["signals"] = [{"x": x, "y": y, "stage": stage}
                                 for x, y in coordinates({self.relative(cell) for cell in cells} & visible)]
        return result

class CuePractice(FloorPractice):
    def __init__(self):
        super().__init__("cues", drill=_cues_drill())

    def _load_floor(self, index):
        super()._load_floor(index)
        self._player_view = _CuePracticeView(self, self._floor_data[index]["enemies"])

    @staticmethod
    def _enemy_from_input(record, beat):
        return _PracticeWeaver.from_record(record, spawn_beat=beat)
