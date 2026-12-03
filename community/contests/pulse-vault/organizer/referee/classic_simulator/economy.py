"""Private accounting for Classic Cadence's gold piles and wallet."""

from __future__ import annotations

from collections import defaultdict

from engine.config import ItemKind
from engine.models import DepthState, Pos


class GoldLedger:
    def __init__(self) -> None:
        self.floors: list[dict] = []
        self.ground: dict[Pos, list[dict]] = defaultdict(list)
        self.containers: dict[Pos, dict] = {}
        self.walls: dict[Pos, int] = {}

    def open(self, depth: DepthState, coins: int, wall_gold: dict[Pos, int]) -> None:
        self.ground.clear()
        self.containers.clear()
        self.walls = dict(wall_gold)
        for index, item in enumerate(depth.ground_items):
            if item.kind == ItemKind.COINS:
                self.ground[item.pos].append({
                    "source": "static", "item_index": index, "amount": item.amount,
                })
        for index, chest in enumerate(depth.chests):
            if chest.drop.kind == ItemKind.COINS:
                self.containers[chest.pos] = {
                    "source": "container", "chest_index": index, "amount": chest.drop.amount,
                }
        self.floors.append({
            "depth": depth.depth,
            "opening": self._snapshot(coins),
            "transactions": [],
        })

    def _snapshot(self, coins: int) -> dict:
        return {
            "wallet": coins,
            "ground": [{"pos": list(pos), "portions": list(parts)}
                       for pos, parts in sorted(self.ground.items())],
            "containers": [{"pos": list(pos), **part} for pos, part in sorted(self.containers.items())],
            "walls": [{"pos": list(pos), "amount": amount} for pos, amount in sorted(self.walls.items())],
        }

    def _record(self, event: str, turn: int, pos: Pos, **fields) -> None:
        self.floors[-1]["transactions"].append({"event": event, "turn_id": turn, "pos": list(pos), **fields})

    def drop(self, turn: int, pos: Pos, enemy_id: int, cause: str, base_gold: int, multiplier: int) -> None:
        part = {
            "source": "kill", "turn_id": turn, "enemy_id": enemy_id, "cause": cause,
            "base_gold": base_gold, "multiplier": multiplier, "amount": base_gold * multiplier,
        }
        self.ground[pos].append(part)
        self._record("kill_drop", turn, pos, portion=part)

    def spawn(self, turn: int, pos: Pos, amount: int, source: str) -> None:
        part = {"source": source, "amount": amount}
        self.ground[pos].append(part)
        self._record("spawn_drop", turn, pos, portion=part)

    def open_container(self, turn: int, pos: Pos) -> None:
        part = self.containers.pop(pos, None)
        if part is not None:
            self.ground[pos].append(part)
            self._record("container_drop", turn, pos, portion=part)

    def move_container(self, turn: int, origin: Pos, destination: Pos) -> None:
        if origin == destination or origin not in self.containers:
            return
        if destination in self.containers:
            raise RuntimeError(f"classic ledger container move collision at {destination}")
        part = self.containers.pop(origin)
        self.containers[destination] = part
        self._record("container_move", turn, destination, origin=list(origin), portion=part)

    def release_wall(self, turn: int, pos: Pos, cause: str) -> int | None:
        amount = self.walls.pop(pos, None)
        if amount is not None:
            part = {"source": "wall", "amount": amount, "cause": cause}
            self.ground[pos].append(part)
            self._record("wall_drop", turn, pos, portion=part)
        return amount

    def destroy_ground(self, turn: int, pos: Pos, indices: set[int]) -> None:
        parts = self.ground[pos]
        removed = [part for index, part in enumerate(parts) if index in indices]
        kept = [part for index, part in enumerate(parts) if index not in indices]
        if len(removed) != len(indices):
            raise RuntimeError(f"classic ledger blast mismatch at {pos}")
        if kept:
            self.ground[pos] = kept
        else:
            del self.ground[pos]
        self._record("destroy", turn, pos, amount=sum(part["amount"] for part in removed), portions=removed)

    def collect(self, turn: int, pos: Pos, before: int, after: int) -> None:
        parts = self.ground.pop(pos, [])
        amount = sum(part["amount"] for part in parts)
        if amount != after - before:
            raise RuntimeError(f"classic ledger collection mismatch at {pos}")
        if amount:
            self._record("collect", turn, pos, amount=amount, portions=parts,
                         wallet_before=before, wallet_after=after)

    def shop(self, turn: int, pos: Pos, stock_id: str, price: int, before: int, after: int) -> None:
        event = "purchase" if before >= price else "unaffordable"
        self._record(event, turn, pos, stock_id=stock_id, price=price, wallet_before=before, wallet_after=after)

    def close(self, depth: DepthState, coins: int) -> None:
        floor = self.floors[-1]
        balance = floor["opening"]["wallet"]
        for entry in floor["transactions"]:
            if entry["event"] == "collect":
                balance += entry["amount"]
            elif entry["event"] == "purchase":
                balance -= entry["price"]
        actual_ground = defaultdict(int)
        for item in depth.ground_items:
            if item.kind == ItemKind.COINS:
                actual_ground[item.pos] += item.amount
        tracked_ground = {pos: sum(part["amount"] for part in parts) for pos, parts in self.ground.items()}
        actual_containers = {chest.pos: chest.drop.amount for chest in depth.chests
                             if chest.drop.kind == ItemKind.COINS}
        tracked_containers = {pos: part["amount"] for pos, part in self.containers.items()}
        if (balance != coins or actual_ground != tracked_ground or actual_containers != tracked_containers):
            raise RuntimeError(f"classic ledger failed to reconcile on floor {depth.depth}")
        floor["closing"] = self._snapshot(coins)
