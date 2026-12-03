"""Apply Classic-local economy at the shared kernel's game-state boundaries."""

from __future__ import annotations

from copy import deepcopy

from engine import Player, Simulator
from engine.config import ItemKind, Tile
from engine.models import Enemy, GroundItem, Pos
from engine.simulator import _digest
from referee.classic_simulator.economy import GoldLedger
from referee.classic_simulator.source import ClassicScenario

OBSERVATION_SCHEMA = "classic-local-turn/v1"
REPLAY_SCHEMA = "classic-local-replay/v1"
LEDGER_SCHEMA = "classic-local-economy/v1"
LOCAL_MODE = "classic-local"


class ClassicPlayer(Player):
    def advance_chain(self) -> None:
        self.chain_streak += 1
        self.multiplier = 2 + (self.chain_streak >= 5)


class ClassicSimulator(Simulator):
    def __init__(self, scenario: ClassicScenario, *, bot_name: str = "scripted"):
        self.source = deepcopy(scenario.source)
        self.source_hash = _digest(self.source)
        self.source_kind = self.source["provenance"]["source_kind"]
        self._initial_stock = deepcopy(scenario.stock)
        self._initial_wall_gold = deepcopy(scenario.wall_gold)
        self.ledger = GoldLedger()
        player = ClassicPlayer(*scenario.depths[0].spawn, max_hp=6)
        super().__init__(scenario.depths, seed=scenario.seed, mode="vault", player=player, bot_name=bot_name)

    def _enter_depth(self, *, initial: bool = False) -> None:
        if not initial:
            self.ledger.close(self.depth, self.player.coins)
        super()._enter_depth(initial=initial)
        self._stock = {offer.pos: offer for offer in self._initial_stock.get(self.depth.depth, ())}
        self.ledger.open(self.depth, self.player.coins, self._initial_wall_gold.get(self.depth.depth, {}))

    def _kill(self, enemy: Enemy, cause: str) -> None:
        # Capture the multiplier before the shared death path advances the chain.
        multiplier = 1 if cause in ("spike", "beam") else self.player.multiplier
        super()._kill(enemy, cause)
        self.ledger.drop(self.turn_id, enemy.pos, enemy.id, cause, enemy.stats.coins, multiplier)

    def _damage_player(self, damage: int, attacker: str) -> None:
        chain = self.player.chain_streak, self.player.multiplier
        super()._damage_player(damage, attacker)
        if attacker == "player_bomb":
            self.player.chain_streak, self.player.multiplier = chain

    def _pickup(self) -> None:
        before = self.player.coins
        super()._pickup()
        self.ledger.collect(self.turn_id, self.player.pos, before, self.player.coins)

    def _emit(self, kind: str, pos: Pos | None = None, **fields) -> None:
        super()._emit(kind, pos, **fields)
        if kind == "CHEST_OPENED":
            self.ledger.open_container(self.turn_id, pos)

    def _change_tile(self, pos: Pos, tile: Tile, event: str) -> None:
        super()._change_tile(pos, tile, event)
        if tile == Tile.GROUND:
            amount = self.ledger.release_wall(self.turn_id, pos, event)
            if amount is not None:
                self.depth.ground_items.append(GroundItem(*pos, ItemKind.COINS, amount))
                self._emit("WALL_COIN_DROP", pos, amount=amount, cause=event)

    def _entry(self, pos: Pos, enemy: Enemy | None = None, *, bounced: bool = False) -> None:
        offer = self._stock.get(pos) if enemy is None else None
        if offer is not None:
            before = self.player.coins
            if before >= offer.price:
                self.player.coins -= offer.price
                self._stock.pop(pos)
                self.depth.ground_items.append(GroundItem.from_drop(pos, offer.drop))
                self._emit("SHOP_PURCHASE", pos, stock_id=offer.id, price=offer.price, perceived=True)
            else:
                self._emit("SHOP_UNAFFORDABLE", pos, stock_id=offer.id, price=offer.price, perceived=True)
            self.ledger.shop(self.turn_id, pos, offer.id, offer.price, before, self.player.coins)
        super()._entry(pos, enemy, bounced=bounced)

    def _visible_stock(self, *, visible: bool) -> list[dict]:
        return [offer.public() for pos, offer in self._stock.items()
                if not visible or pos in self._visibility.visible]

    def _view(self, turn_id: int, beat: int) -> dict:
        view = super()._view(turn_id, beat)
        view.update(schema_version=OBSERVATION_SCHEMA, mode=LOCAL_MODE,
                    source_kind=self.source_kind, shop_stock=self._visible_stock(visible=True))
        return view

    def compute_state_hash(self) -> str:
        return _digest({
            "kernel": super().compute_state_hash(),
            "schema": REPLAY_SCHEMA,
            "source": self.source_hash,
            "shop_stock": self._visible_stock(visible=False),
            "wall_gold": sorted(self.ledger.walls.items()),
        })

    def step(self, decision):
        replay_depth, stock = self._replay_depths[-1], self._stock
        frame = super().step(decision)
        replay_depth["frames"][-1]["shop_stock"] = [offer.public() for offer in stock.values()]
        if self.done:
            self.ledger.close(self.depth, self.player.coins)
        return frame

    def game_over(self) -> dict:
        end = super().game_over()
        end.update(schema_version=OBSERVATION_SCHEMA, mode=LOCAL_MODE)
        return end

    def replay(self) -> dict:
        replay = super().replay()
        replay["schema_version"] = REPLAY_SCHEMA
        replay["meta"].update(mode=LOCAL_MODE, source_kind=self.source_kind, source_hash=self.source_hash)
        return replay

    def economy_report(self) -> dict:
        if not self.done:
            raise RuntimeError("game is still running")
        return {"schema_version": LEDGER_SCHEMA, "source_hash": self.source_hash,
                "floors": deepcopy(self.ledger.floors)}
