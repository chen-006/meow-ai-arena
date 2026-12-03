"""Deterministic six-step simulator and replay export."""

from __future__ import annotations

from collections import deque
from collections.abc import Iterable
from copy import deepcopy
from dataclasses import asdict
from hashlib import sha256
import json
from pathlib import Path

from .config import (
    AMBUSH_RANGE, BOMB_DAMAGE, BOMB_FUSE, BOUNCE_DIRECTIONS, CRUSHABLE, DIRECTIONS,
    DORMANT_TYPES, ENEMY_SPIKE_DAMAGE, FLOATING_TYPES, FOOD_HEAL, GRAB_HP, MOVE_DIRECTIONS,
    PLAYER_SPIKE_DAMAGE, SCHEMA_VERSION, TIMEOUT_LIMIT, VECTORS, WALKABLE, WATER_IMMUNE,
    Action, BombSource, Direction, EnemyType, GameReason, ItemKind, Mode, Tile, TrapType, Weapon,
)
from .models import (
    Bomb, Chest, DepthState, GroundItem, Enemy, Player, Pos, ReplayFrame, TurnDecision, advance,
)
from .enemy_ai import GUARD_TYPES, distance, resolve_enemies, shade_is_phased, toward
from .rng import EngineRng
from .visibility import Sight, Visibility


def _json_bytes(value: object) -> bytes:
    return json.dumps(
        value, sort_keys=True, separators=(",", ":"), ensure_ascii=False, allow_nan=False,
    ).encode("utf-8")


def _digest(value: object) -> str:
    return "sha256:" + sha256(_json_bytes(value)).hexdigest()


def _depth_payload(depth: DepthState) -> dict:
    return {
        "depth": depth.depth,
        "spawn": depth.spawn,
        "max_beats": depth.max_beats,
        "ambush_quota": depth.ambush_quota,
        "ambush_start_beat": depth.ambush_start_beat,
        "ambush_interval": depth.ambush_interval,
        "tiles": depth.tile_rows(),
        "rooms": [asdict(room) for room in depth.rooms],
        "traps": [asdict(trap) for trap in depth.traps],
        "chests": [asdict(chest) for chest in depth.chests],
        "ground_items": [item.to_dict() for item in depth.ground_items],
        "active_bombs": [asdict(bomb) for bomb in depth.active_bombs],
        "enemies": [asdict(enemy) for enemy in sorted(depth.enemies, key=lambda enemy: enemy.id)],
    }


class Simulator:
    """Each instance owns one game. Calls are synchronous within a game.

    Vault mode takes depths 1 through 3. Dojo takes a single depth of any
    number. Supplied depths and player are copied. The player's position comes
    from the first depth's spawn. Public state attributes are for inspection.
    """

    def __init__(
        self, depths: Iterable[DepthState], *, seed: int = 0, mode: Mode = Mode.DOJO,
        player: Player | None = None, bot_name: str = "scripted", scenario_name: str | None = None,
    ):
        levels = deepcopy(list(depths))
        self.mode = Mode(mode)
        self.seed = seed
        self.bot_name = bot_name
        self.scenario_name = scenario_name if self.mode == Mode.DOJO else None
        if type(seed) is not int:
            raise ValueError("seed must be an integer")
        if self.mode == Mode.VAULT and [depth.depth for depth in levels] != [1, 2, 3]:
            raise ValueError("vault mode requires depths 1, 2, and 3 in order")
        if self.mode == Mode.DOJO and len(levels) != 1:
            raise ValueError("dojo mode requires one depth")
        self.player = deepcopy(player) if player is not None else Player(*levels[0].spawn)
        for level in levels:
            if level.ambush_quota is None:
                level.ambush_quota = level.depth if self.mode == Mode.VAULT else 0
            for enemy in level.enemies:
                if enemy.type not in DORMANT_TYPES or enemy.grabbing:
                    enemy.awake = True
                elif enemy.awake is None:
                    enemy.awake = self.mode == Mode.DOJO
        self._pending_depths = levels
        self._pending_hashes = [_digest(_depth_payload(depth)) for depth in levels]
        self._rng = EngineRng(seed)
        self._replay_depths: list[dict] = []
        self._events: list[dict] = []
        self._perceived: list[str] = []
        self._next_depth = False
        self.total_beats = 0
        self.total_kills = 0
        self.timeouts = 0
        self.reason: GameReason | None = None
        self._enter_depth(initial=True)

    @property
    def done(self) -> bool:
        return self.reason is not None

    @property
    def cleared(self) -> bool:
        return self.reason == GameReason.CLEARED

    @property
    def turn_id(self) -> int:
        return self.total_beats

    def _enter_depth(self, *, initial: bool = False) -> None:
        self.depth = self._pending_depths.pop(0)
        self._pending_hashes.pop(0)
        self.beat = 0
        self.player.move_to(self.depth.spawn)
        self.player.in_water = self.depth.tile_at(self.player.pos) == Tile.WATER
        self._ambush_remaining = self.depth.ambush_quota
        self._next_ambush_beat = self.depth.ambush_start_beat
        self._next_enemy_id = max((enemy.id for enemy in self.depth.enemies), default=-1) + 1
        self._open_spring_doors = {
            (x, y) for y, row in enumerate(self.depth.tiles)
            for x, tile in enumerate(row) if tile == Tile.SPRING_DOOR_OPEN
        }
        if not initial:
            self.player.facing = Direction.RIGHT
            self.player.grabbed_by = None
        grabbers = [enemy for enemy in self.depth.enemies if enemy.grabbing]
        if grabbers:
            if not initial or len(grabbers) != 1 or grabbers[0].type not in GRAB_HP:
                raise ValueError("only one Stalker may grab at the initial spawn")
            grabber = grabbers[0]
            if grabber.pos != self.player.pos:
                raise ValueError("a grabbing Stalker must share the player's spawn")
            self.player.grabbed_by = grabber.id
        elif self.player.grabbed_by is not None:
            raise ValueError("player grabbed_by requires a grabbing Stalker")
        for enemy in self.depth.enemies:
            enemy.in_water = self._is_trapped_in_water(enemy)
            if enemy.phased_out is None:
                enemy.phased_out = enemy.type == EnemyType.SHY_SHADE and shade_is_phased(self.player, enemy)
        self._next_depth = False
        self._events = []
        self._perceived = []
        self._visibility = Visibility(self.depth.width, self.depth.height)
        self._visibility.refresh(self.depth, self.player.pos)
        self._wake_visible(self._visibility.visible)
        self._replay_depths.append({
            "depth": self.depth.depth,
            "width": self.depth.width,
            "height": self.depth.height,
            "max_beats": self.depth.max_beats,
            "frames": [],
        })

    def _live_enemies(self) -> list[Enemy]:
        return sorted((enemy for enemy in self.depth.enemies if enemy.hp > 0), key=lambda enemy: enemy.id)

    def _enemy_at(self, pos: Pos) -> Enemy | None:
        return next((enemy for enemy in self.depth.enemies if enemy.pos == pos and enemy.hp > 0), None)

    def _chest_at(self, pos: Pos) -> Chest | None:
        return next((chest for chest in self.depth.chests if chest.pos == pos), None)

    def _can_enter(self, pos: Pos, *, for_player: bool = False) -> bool:
        return (
            self.depth.tile_at(pos) in WALKABLE
            and self._chest_at(pos) is None
            and self._enemy_at(pos) is None
            and (for_player or pos != self.player.pos)
        )

    def _emit(
        self, kind: str, pos: Pos | None = None, *, cells: list[Pos] | None = None,
        perceived: bool = False, **fields,
    ) -> None:
        event = {"kind": kind, **fields}
        if pos is not None:
            event.update(x=pos[0], y=pos[1])
        if cells is not None:
            event["tiles"] = [list(cell) for cell in cells]
        self._events.append(event)
        if not perceived and (pos is not None or cells):
            sight = Sight(self.depth, self.player.pos)
            perceived = (pos is not None and sight.sees(pos)) or any(sight.sees(cell) for cell in (cells or ()))
        if perceived:
            self._perceived.append(kind)

    def _wake_visible(self, cells: set[Pos] | None = None) -> None:
        asleep = [enemy for enemy in self.depth.enemies if not enemy.awake]
        if not asleep:
            return
        sees = Sight(self.depth, self.player.pos).sees if cells is None else cells.__contains__
        for enemy in asleep:
            if sees(enemy.pos):
                enemy.awake = True

    def _change_tile(self, pos: Pos, tile: Tile, event: str) -> None:
        old = self.depth.tile_at(pos)
        self.depth.set_tile(pos, tile)
        if old == Tile.SPRING_DOOR_OPEN:
            self._open_spring_doors.discard(pos)
        if tile == Tile.SPRING_DOOR_OPEN:
            self._open_spring_doors.add(pos)
        self._emit(event, pos)
        if old not in WALKABLE and tile in WALKABLE:
            self._wake_visible()

    def _close_spring_doors(self) -> None:
        occupied = {self.player.pos, *(enemy.pos for enemy in self._live_enemies())}
        for pos in sorted(self._open_spring_doors - occupied, key=lambda cell: (cell[1], cell[0])):
            if pos != self._spring_opened_this_turn:
                self._change_tile(pos, Tile.SPRING_DOOR_CLOSED, "DOOR_CLOSED")

    def _is_trapped_in_water(self, enemy: Enemy) -> bool:
        return (
            not enemy.grabbing and enemy.type not in WATER_IMMUNE
            and self.depth.tile_at(enemy.pos) == Tile.WATER
        )

    def _escape_water(self, entrant: Player | Enemy) -> None:
        pos = entrant.pos
        self.depth.set_tile(pos, Tile.GROUND)
        entrant.in_water = False
        if self.player.pos == pos:
            self.player.in_water = False
        enemy = self._enemy_at(pos)
        if enemy is not None:
            enemy.in_water = False
        target = f"enemy:{entrant.id}" if isinstance(entrant, Enemy) else "player"
        self._emit("WATER_EXIT", pos, target=target)

    def _ambush(self) -> None:
        if self._ambush_remaining == 0 or self.beat < self._next_ambush_beat:
            return
        origin = self.player.pos
        sight = Sight(self.depth, origin)
        blocked = {chest.pos for chest in self.depth.chests}
        occupied = blocked | {
            entity.pos
            for entities in (self.depth.enemies, self.depth.ground_items, self.depth.active_bombs, self.depth.traps)
            for entity in entities
        }
        reached = {origin: 0}
        frontier = deque([origin])
        while frontier:
            pos = frontier.popleft()
            steps = reached[pos]
            if steps == AMBUSH_RANGE:
                continue
            for direction in DIRECTIONS:
                neighbor = advance(pos, direction)
                if neighbor not in reached and neighbor not in blocked and self.depth.tile_at(neighbor) in WALKABLE:
                    reached[neighbor] = steps + 1
                    frontier.append(neighbor)
        candidates = [
            pos for pos in reached
            if distance(origin, pos) in (4, 6) and pos not in occupied
            and self.depth.tile_at(pos) == Tile.GROUND and sight.sees(pos)
        ]
        if not candidates:
            return
        x, y = min(candidates, key=lambda pos: (
            not any(room.contains(pos) for room in sight.rooms), reached[pos], pos[1], pos[0],
        ))
        enemy = Enemy(x, y, self._next_enemy_id, EnemyType.DUSK_CHASER, phased_out=False, awake=True)
        self._next_enemy_id += 1
        self._ambush_remaining -= 1
        self._next_ambush_beat = self.beat + self.depth.ambush_interval
        self.depth.enemies.append(enemy)
        self._emit("AMBUSH_SPAWN", enemy.pos, enemy_id=enemy.id, perceived=True)

    def _miss(self) -> None:
        self.player.reset_chain()
        self._emit("MISS_BEAT", perceived=True)

    def _damage_player(self, damage: int, attacker: str) -> None:
        self.player.hp = max(0, self.player.hp - damage)
        self.player.reset_chain()
        self._emit("DAMAGE", self.player.pos, amount=damage, target="player", source=attacker, perceived=True)
        if self.player.hp == 0:
            self.reason = GameReason.DEAD
            self._emit("DEATH", self.player.pos, target="player", perceived=True)

    def _damage_enemy(
        self, enemy: Enemy, damage: int, cause: str, *, origin: Pos | None = None,
        direction: Direction | None = None, attacker: str | None = None,
    ) -> None:
        enemy.awake = enemy.awake or damage > 0
        enemy.hp = max(0, enemy.hp - damage)
        self._emit("DAMAGE", enemy.pos, amount=damage, target=f"enemy:{enemy.id}", source=attacker or cause)
        if enemy.hp == 0:
            self._kill(enemy, cause)
        elif enemy.type in GUARD_TYPES and enemy.hp == 1:
            away = toward(origin, enemy.pos) if origin is not None else ()
            enemy.split = True
            enemy.primed = False
            enemy.flee_dir = direction or (away[0] if away else self.player.facing)
            self._emit("SPLIT", enemy.pos, enemy_id=enemy.id, direction=enemy.flee_dir)
        elif enemy.type == EnemyType.PALE_STALKER and cause == "weapon" and not enemy.grabbing:
            destination = advance(enemy.pos, direction)
            if self._can_enter(destination):
                self._knocked_back.add(enemy.id)
                self._emit("KNOCKBACK", destination, enemy_id=enemy.id, direction=direction)
                self._move_enemy(enemy, destination)

    def _kill(self, enemy: Enemy, cause: str) -> None:
        self.total_kills += 1
        self.depth.enemies.remove(enemy)
        self._emit("DEATH", enemy.pos, target=f"enemy:{enemy.id}")
        if self.player.grabbed_by == enemy.id:
            self.player.grabbed_by = None
            self._emit("RELEASE", self.player.pos, enemy_id=enemy.id, perceived=True)
        multiplier = 1 if cause in ("spike", "beam") else self.player.multiplier
        amount = enemy.stats.coins * multiplier
        existing = next(
            (item for item in self.depth.ground_items if item.pos == enemy.pos and item.kind == ItemKind.COINS),
            None,
        )
        if existing is None:
            self.depth.ground_items.append(GroundItem(*enemy.pos, ItemKind.COINS, amount))
        else:
            existing.amount += amount
        self._emit("COIN_DROP", enemy.pos, amount=amount)
        if cause in ("weapon", "player_bomb"):
            self.player.advance_chain()
        if enemy.is_boss:
            for y, row in enumerate(self.depth.tiles):
                for x, tile in enumerate(row):
                    if tile == Tile.STAIRS_LOCKED:
                        self._change_tile((x, y), Tile.STAIRS_OPEN, "STAIRS_UNLOCKED")

    def _pickup(self) -> None:
        pos = self.player.pos
        # An old weapon dropped by a swap is eligible only on a later entry.
        for item in [item for item in self.depth.ground_items if item.pos == pos]:
            self.depth.ground_items.remove(item)
            self._emit("PICKUP", pos, item=item.to_dict(), perceived=True)
            if item.kind == ItemKind.COINS:
                self.player.coins += item.amount
            elif item.kind == ItemKind.FOOD:
                self.player.foods += 1
            elif item.kind == ItemKind.BOMB:
                self.player.bombs += 1
            else:
                self.depth.ground_items.append(GroundItem(*pos, ItemKind.WEAPON, weapon=self.player.weapon))
                self.player.weapon = item.weapon

    def _place_bomb(self, pos: Pos, source: BombSource) -> None:
        self.depth.active_bombs.append(Bomb(*pos, BOMB_FUSE, source))
        self._emit("BOMB_PLACED", pos, source=source)

    def _entry(self, pos: Pos, enemy: Enemy | None = None, *, bounced: bool = False) -> None:
        player_entry = enemy is None
        entrant = self.player if player_entry else enemy
        entrant.move_to(pos)
        kind = "PLAYER_MOVE" if player_entry else "ENEMY_MOVE"
        target = "player" if player_entry else f"enemy:{enemy.id}"
        self._emit(kind, pos, target=target)
        if player_entry:
            self._wake_visible()
            self._pickup()
            entrant.in_water = self.depth.tile_at(pos) == Tile.WATER
        else:
            entrant.in_water = self._is_trapped_in_water(enemy)
        if entrant.in_water:
            self._emit("WATER_ENTER", pos, target=target)
        if enemy is not None and enemy.type in FLOATING_TYPES:
            return
        trap = next((trap for trap in self.depth.traps if trap.pos == pos), None)
        if trap is None:
            return
        if trap.type == TrapType.SPIKE:
            self._emit("TRAP_TRIGGER", pos, type=trap.type)
            if player_entry:
                self._damage_player(PLAYER_SPIKE_DAMAGE, "spike")
            else:
                self._damage_enemy(enemy, ENEMY_SPIKE_DAMAGE, "spike", origin=pos)
        elif trap.type == TrapType.BOMB_TRAP:
            self._emit("TRAP_TRIGGER", pos, type=trap.type)
            self.depth.traps.remove(trap)
            self._place_bomb(pos, BombSource.TRAP)
        elif not bounced:
            self._emit("TRAP_TRIGGER", pos, type=trap.type)
            landing = advance(pos, BOUNCE_DIRECTIONS[trap.type])
            if self._can_enter(landing, for_player=player_entry):
                self._entry(landing, enemy, bounced=True)

    def _move_enemy(self, enemy: Enemy, pos: Pos) -> None:
        self._entry(pos, enemy)

    def _attack_pattern(self, first: Pos, direction: Direction) -> tuple[list[Enemy], bool]:
        weapon = self.player.weapon
        if weapon == Weapon.CLEAVER:
            dx, dy = VECTORS[direction]
            targets = {first, (first[0] + dy, first[1] - dx), (first[0] - dy, first[1] + dx)}
            return [enemy for enemy in self._live_enemies() if enemy.pos in targets], False
        adjacent = self._enemy_at(first)
        if adjacent is not None:
            return [adjacent], False
        if weapon in (Weapon.PIKE, Weapon.LANCE) and self.depth.tile_at(first) in WALKABLE:
            lunge = weapon == Weapon.LANCE
            target = self._enemy_at(advance(first, direction))
            if target is not None and (not lunge or self._can_enter(first, for_player=True)):
                return [target], lunge
        return [], False

    def _is_open_stairs(self) -> bool:
        return self.depth.tile_at(self.player.pos) == Tile.STAIRS_OPEN

    def _leave(self, event: str) -> None:
        self._emit(event, self.player.pos, perceived=True)
        if self._pending_depths:
            self._next_depth = True
        else:
            self.reason = GameReason.CLEARED

    def _player_move(self, direction: Direction) -> None:
        self.player.facing = direction
        weapon = self.player.weapon
        if self.player.grabbed_by is not None:
            grabber = self._enemy_at(self.player.pos)
            self._damage_enemy(grabber, weapon.base_damage, "weapon", direction=direction)
            return
        if self.player.in_water:
            self._escape_water(self.player)
            return
        ahead = advance(self.player.pos, direction)
        targets, lunge = self._attack_pattern(ahead, direction)
        if targets:
            vulnerable = [target for target in targets if target.type != EnemyType.SHY_SHADE or not target.phased_out]
            if lunge and vulnerable:
                self._entry(ahead)
                if self.done:
                    return
            for target in vulnerable:
                self._damage_enemy(target, 2 if lunge else weapon.base_damage, "weapon", direction=direction)
            if lunge and vulnerable and self._is_open_stairs():
                self._leave("STAIRS")
            return

        tile = self.depth.tile_at(ahead)
        chest = self._chest_at(ahead)
        if tile == Tile.DIRT_WALL:
            self._change_tile(ahead, Tile.GROUND, "WALL_DUG")
        elif tile == Tile.DOOR_CLOSED:
            self._change_tile(ahead, Tile.DOOR_OPEN, "DOOR_OPENED")
        elif tile == Tile.SPRING_DOOR_CLOSED:
            self._spring_opened_this_turn = ahead
            self._change_tile(ahead, Tile.SPRING_DOOR_OPEN, "DOOR_OPENED")
        elif chest is not None:
            self.depth.chests.remove(chest)
            self.depth.ground_items.append(GroundItem.from_drop(ahead, chest.drop))
            self._emit("CHEST_OPENED", ahead)
        elif tile not in WALKABLE:
            self._miss()
        else:
            self._entry(ahead)
            if not self.done and self._is_open_stairs():
                self._leave("STAIRS")

    def _player_action(self, action: Action) -> None:
        if action in MOVE_DIRECTIONS:
            self._player_move(MOVE_DIRECTIONS[action])
        elif self.player.grabbed_by is not None:
            self._miss()
        elif action == Action.USE_BOMB and self.player.bombs > 0:
            self.player.bombs -= 1
            self._place_bomb(self.player.pos, BombSource.PLAYER)
        elif action == Action.USE_FOOD and self.player.foods > 0:
            self.player.foods -= 1
            self.player.hp = min(self.player.max_hp, self.player.hp + FOOD_HEAL)
            self._emit("FOOD_USED", self.player.pos, perceived=True)
        else:
            self._miss()

    def _bomb_step(self, preexisting: tuple[Bomb, ...]) -> None:
        for bomb in preexisting:
            bomb.fuse -= 1
        for bomb in preexisting:
            if bomb.fuse != 0:
                continue
            # Two bombs may have identical fields. Remove this specific instance.
            self.depth.active_bombs = [other for other in self.depth.active_bombs if other is not bomb]
            self._explode(bomb)
            if self.done:
                return

    def _explode(self, bomb: Bomb) -> None:
        area = [
            (x, y)
            for y in range(bomb.y - 1, bomb.y + 2)
            for x in range(bomb.x - 1, bomb.x + 2)
            if self.depth.inside((x, y))
        ]
        self._emit("EXPLOSION", bomb.pos, cells=area, source=bomb.source)
        for pos in area:
            tile = self.depth.tile_at(pos)
            if tile in CRUSHABLE:
                self._change_tile(pos, Tile.GROUND, "WALL_BROKEN")
        cause = "player_bomb" if bomb.source == BombSource.PLAYER else "trap_bomb"
        for enemy in self._live_enemies():
            if enemy.pos in area:
                self._damage_enemy(enemy, BOMB_DAMAGE, cause, origin=bomb.pos)
        if self.player.pos in area:
            self._damage_player(BOMB_DAMAGE, cause)

    def _timing_step(self) -> None:
        self.beat += 1
        if self.beat < self.depth.max_beats:
            return
        if self._pending_depths:
            self.player.reset_chain()
            self._leave("TRAPDOOR")
        else:
            self.reason = GameReason.TIMEOUT_DEPTH
            self._emit("TIMEOUT_DEPTH", perceived=True)

    def _entity_view(self, visible: bool) -> dict:
        def included(entity) -> bool:
            return not visible or entity.pos in self._visibility.visible

        return {
            "chests": [{"x": chest.x, "y": chest.y} for chest in self.depth.chests if included(chest)],
            "ground_items": [item.to_dict() for item in self.depth.ground_items if included(item)],
            "active_bombs": [asdict(bomb) for bomb in self.depth.active_bombs if included(bomb)],
            "enemies": [asdict(enemy) for enemy in self._live_enemies() if included(enemy)],
        }

    def _view(self, turn_id: int, beat: int) -> dict:
        return {
            "type": "turn", "turn_id": turn_id, "mode": self.mode,
            "depth": self.depth.depth, "beat": beat, "max_beats": self.depth.max_beats,
            "width": self.depth.width, "height": self.depth.height,
            "player": asdict(self.player), "tiles": self._visibility.tile_rows(),
            "visible": self._visibility.visible_cells(), "traps": self._visibility.known_traps(),
            **self._entity_view(visible=True), "last_events": list(self._perceived),
        }

    def observe(self) -> dict:
        """Step 1 observation for the next action."""
        if self.done:
            raise RuntimeError("game is over")
        return self._view(self.turn_id, self.beat)

    def compute_state_hash(self) -> str:
        """Hash all deterministic simulation state at the current boundary."""
        return _digest({
            "depth": _depth_payload(self.depth), "pending_depths": self._pending_hashes,
            "next_depth": self._next_depth, "player": asdict(self.player), "mode": self.mode,
            "ambush_remaining": self._ambush_remaining, "next_ambush_beat": self._next_ambush_beat,
            "next_enemy_id": self._next_enemy_id,
            "beat": self.beat, "total_beats": self.total_beats, "total_kills": self.total_kills,
            "timeouts": self.timeouts, "reason": self.reason, "rng": self._rng.getstate(),
            "known_tiles": self._visibility.tile_rows(), "known_traps": self._visibility.known_traps(),
            "visible": self._visibility.visible_cells(), "last_events": self._perceived,
        })

    def step(self, decision: TurnDecision | Action | str) -> ReplayFrame:
        """Settle one action and return its detached Step 6 snapshot."""
        if self.done:
            raise RuntimeError("game is over")
        if not isinstance(decision, TurnDecision):
            decision = TurnDecision(decision)
        turn_id, beat = self.turn_id, self.beat
        self._events = []
        self._perceived = []
        self._knocked_back: set[int] = set()
        self._spring_opened_this_turn: Pos | None = None
        if decision.timed_out:
            self.timeouts += 1

        terminal = decision.terminal_reason
        if self.timeouts >= TIMEOUT_LIMIT:
            terminal = GameReason.BOT_TIMEOUT
        preexisting = tuple(self.depth.active_bombs)
        self._player_action(decision.action)  # Step 2
        if terminal is not None:
            self.reason = terminal
            self._emit(str(terminal), perceived=True)
        if not self.done and not self._next_depth:
            # Remember Step 2 placements separately from older bombs.
            self._bomb_step(preexisting)
        if not self.done and not self._next_depth:
            resolve_enemies(self)  # Step 4
            if not self.done:
                self._close_spring_doors()
                self._ambush()
        if not self.done and not self._next_depth:
            self._timing_step()  # Step 5

        self.total_beats += 1
        self._visibility.refresh(self.depth, self.player.pos)
        self._wake_visible(self._visibility.visible)
        explored, visible = self._visibility.masks()
        frame = ReplayFrame(
            turn_id=turn_id, beat=beat, action=decision.action, think_ms=decision.think_ms,
            timed_out=decision.timed_out, player=asdict(self.player), true_tiles=self.depth.tile_rows(),
            explored_mask=explored, visible_mask=visible,
            traps=[asdict(trap) for trap in self.depth.traps], **self._entity_view(visible=False),
            events=self._events, bot_view=self._view(turn_id, beat), state_hash=self.compute_state_hash(),
        )
        self._replay_depths[-1]["frames"].append(frame.to_dict())
        if self._next_depth:
            self._enter_depth()
        return frame

    def game_over(self) -> dict:
        """Construct the final Bot message."""
        if not self.done:
            raise RuntimeError("game is still running")
        return {
            "type": "game_over", "cleared": self.cleared, "reason": self.reason,
            "final_coins": self.player.coins, "depth": self.depth.depth, "total_beats": self.total_beats,
        }

    def replay(self) -> dict:
        """Get a detached, complete SPEC v1.4 replay after the game ends."""
        if not self.done:
            raise RuntimeError("game is still running")
        return {
            "schema_version": SCHEMA_VERSION,
            "meta": {
                "bot_name": self.bot_name, "mode": self.mode, "seed": self.seed,
                "scenario_name": self.scenario_name, "cleared": self.cleared, "reason": self.reason,
                "final_coins": self.player.coins, "depths_reached": len(self._replay_depths),
                "total_beats": self.total_beats, "total_kills": self.total_kills,
                "timeouts": self.timeouts, "state_hash": self.compute_state_hash(),
            },
            "depths": deepcopy(self._replay_depths),
        }

    def replay_bytes(self) -> bytes:
        """Serialize a finished replay as canonical UTF-8, including think_ms."""
        return _json_bytes(self.replay()) + b"\n"

    def write_replay(self, path: str | Path) -> None:
        Path(path).write_bytes(self.replay_bytes())
