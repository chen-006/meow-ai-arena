# -*- coding: utf-8 -*-
"""厅外召唤登记台。

统一管理所有"还没被消化掉"的厅外按钮：登记、重按刷新、派单、消号。
派梯器只跟登记台打交道，不直接碰集合，便于以后换成带优先级的实现。
"""
from typing import Dict, Iterable, List, Optional, Tuple

from .types import Direction, HallCall


class HallCallRegistry:

    def __init__(self) -> None:
        self._calls: Dict[Tuple[int, Direction], HallCall] = {}

    # ---------------- 登记 / 刷新 ----------------
    def register(self, now: int, floor: int, direction: Direction, vip: bool) -> Optional[HallCall]:
        """登记一次厅外按灯。已存在则只刷新（老板重按时升级 vip 标记）。返回召唤对象；被忽略返回 None。"""
        key = (floor, direction)
        call = self._calls.get(key)
        if call is None:
            call = HallCall(floor=floor, direction=direction, vip=vip,
                            born_tick=now, last_press=now)
            self._calls[key] = call
            return call
        call.last_press = now
        if vip:
            call.vip = True
        return call

    def get(self, floor: int, direction: Direction) -> Optional[HallCall]:
        return self._calls.get((floor, direction))

    def all_calls(self) -> List[HallCall]:
        return list(self._calls.values())

    def pending(self) -> List[HallCall]:
        """尚未派单的召唤，按楼层、方向稳定排序，保证决策确定。"""
        out = [c for c in self._calls.values() if c.assigned is None]
        out.sort(key=lambda c: (c.born_tick, c.floor, c.direction.value))
        return out

    def open_calls(self) -> List[HallCall]:
        """所有未消号的召唤（含已派单的）。"""
        return sorted(self._calls.values(), key=lambda c: (c.floor, c.direction.value))

    # ---------------- 派单 ----------------
    def assign(self, call: HallCall, car: int, now: int) -> None:
        call.assigned = car
        call.assign_tick = now

    def unassign(self, call: HallCall) -> None:
        call.assigned = None
        call.assign_tick = -1

    def reassign(self, call: HallCall, car: int, now: int) -> None:
        call.assigned = car
        call.assign_tick = now

    def assigned_to(self, car: int) -> List[HallCall]:
        return [c for c in self._calls.values() if c.assigned == car]

    def has_at(self, floor: int) -> bool:
        return any(f == floor for f, _ in self._calls)

    def calls_at(self, floor: int) -> List[HallCall]:
        return [c for (f, _), c in self._calls.items() if f == floor]

    # ---------------- 消号 ----------------
    def clear(self, floor: int, direction: Direction) -> Optional[HallCall]:
        """开门消号：返回被消掉的召唤（若有），同时清掉派单关系。"""
        return self._calls.pop((floor, direction), None)

    def clear_floor(self, floor: int, directions: Iterable[Direction]) -> List[HallCall]:
        removed: List[HallCall] = []
        for d in directions:
            call = self.clear(floor, d)
            if call is not None:
                removed.append(call)
        return removed

    def drop_car(self, car: int) -> List[HallCall]:
        """把某部车名下的派单全部释放回未派单状态（报修时调用）。"""
        freed: List[HallCall] = []
        for call in self._calls.values():
            if call.assigned == car:
                call.assigned = None
                call.assign_tick = -1
                freed.append(call)
        return freed

    def is_empty(self) -> bool:
        return not self._calls

    def __len__(self) -> int:
        return len(self._calls)
