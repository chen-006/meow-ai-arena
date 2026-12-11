# -*- coding: utf-8 -*-
"""动态分区、防聚集待机停泊与早高峰大堂预停靠策略模块。

依据实时客流画像与在线可用电梯数量，将公共楼层（1..19 层）划分为动态服务分区，
为空闲轿厢分配防聚集的待机锚点；在早高峰工况下指定大堂补给梯（lobby feeder），
通过受控延时开门提升大堂批处理吞吐率。
"""
from __future__ import annotations

from typing import Dict, List, Optional, Set

from .constants import (
    DEFAULT_CONFIG,
    DIR_UP,
    DispatchConfig,
    LOBBY_FLOOR,
    MODE_UPPEAK,
    PUBLIC_MAX_FLOOR,
    STATE_IDLE,
    STATE_OPEN,
    STATE_OPENING,
    TrafficRegime,
)
from .models import CarState, ZoneBand
from .traffic import TrafficAnalyzer


class ZoningPlanner:
    """分区与待机规划器。"""

    def __init__(self, traffic: TrafficAnalyzer, config: DispatchConfig = DEFAULT_CONFIG) -> None:
        self.traffic = traffic
        self.config = config
        self.zones: List[ZoneBand] = [
            ZoneBand(zone_id=0, low_floor=1, high_floor=6, home_floor=1),
            ZoneBand(zone_id=1, low_floor=7, high_floor=13, home_floor=10),
            ZoneBand(zone_id=2, low_floor=14, high_floor=19, home_floor=16),
        ]
        self.car_zone: Dict[int, int] = {0: 0, 1: 1, 2: 2}
        self.lobby_feeder_car: Optional[int] = None
        self._last_zone_recompute: int = -100

    def on_maintenance(self, tick: int, car: CarState, on: bool, cars: List[CarState]) -> None:
        """报修状态变化时刷新分区归属与停泊目标。"""
        if on:
            car.park_target = None
            if car.count == 0 and self.lobby_feeder_car == car.index:
                self.lobby_feeder_car = None
                car.is_lobby_feeder = False
        self.recompute_zones(tick, cars, force=True)

    def on_mode_change(self, tick: int, mode: str, cars: List[CarState]) -> None:
        """模式切换时调整分区边界与大堂预停靠策略。"""
        if mode != MODE_UPPEAK:
            self._clear_lobby_feeder(cars)
        self.recompute_zones(tick, cars, force=True)

    def _clear_lobby_feeder(self, cars: List[CarState]) -> None:
        self.lobby_feeder_car = None
        for c in cars:
            c.is_lobby_feeder = False

    def recompute_zones(self, tick: int, cars: List[CarState], force: bool = False) -> None:
        """按在线可用梯数与楼层热度周期性重算分区边界和质心锚点。"""
        if not force and tick - self._last_zone_recompute < 15:
            return
        self._last_zone_recompute = tick

        active_cars = [c for c in cars if not c.is_maint_active]
        if not active_cars:
            return

        bounds = self.traffic.suggested_split_boundaries(len(active_cars))
        new_zones: List[ZoneBand] = []
        profile = self.traffic.profile
        is_uppeak = self.traffic.is_uppeak_active()

        for zid, (lo, hi) in enumerate(bounds):
            if is_uppeak and zid == 0:
                home = LOBBY_FLOOR
            elif is_uppeak and zid == 1 and len(bounds) >= 2:
                home = LOBBY_FLOOR
            elif profile.regime == TrafficRegime.DOWNPEAK and zid == len(bounds) - 1:
                home = min(PUBLIC_MAX_FLOOR, max(hi - 2, self.traffic.compute_weighted_centroid(lo, hi)))
            else:
                home = self.traffic.compute_weighted_centroid(lo, hi)
            home = max(LOBBY_FLOOR, min(PUBLIC_MAX_FLOOR, home))
            new_zones.append(ZoneBand(zone_id=zid, low_floor=lo, high_floor=hi, home_floor=home))

        self.zones = new_zones

        # 按当前楼层与各区锚点距离贪心匹配，减少无谓跨区调动
        unassigned_zids = list(range(len(self.zones)))
        ordered_cars = sorted(active_cars, key=lambda c: (c.floor, c.index))
        for c in ordered_cars:
            if not unassigned_zids:
                c.zone_id = 0
                self.car_zone[c.index] = 0
                continue
            best_zid = min(
                unassigned_zids,
                key=lambda z: (abs(c.floor - self.zones[z].home_floor), z),
            )
            c.zone_id = best_zid
            self.car_zone[c.index] = best_zid
            unassigned_zids.remove(best_zid)

    def update(
        self,
        tick: int,
        cars: List[CarState],
        has_pending_halls: bool,
        vip_busy_cars: Set[int],
    ) -> None:
        """每秒更新分区、大堂补给梯指派与空闲待机目标。"""
        self.recompute_zones(tick, cars, force=False)
        self._update_lobby_feeder(tick, cars, vip_busy_cars)
        self._plan_standby_targets(tick, cars, has_pending_halls, vip_busy_cars)

    def _update_lobby_feeder(self, tick: int, cars: List[CarState], vip_busy_cars: Set[int]) -> None:
        if not self.traffic.is_uppeak_active():
            self._clear_lobby_feeder(cars)
            return

        # 当前补给梯仍在 1 楼开门周期内时保留角色，避免盘中抖动
        if self.lobby_feeder_car is not None:
            cur = cars[self.lobby_feeder_car]
            if (
                cur.floor == LOBBY_FLOOR
                and cur.state in (STATE_OPENING, STATE_OPEN)
                and not cur.is_out_of_service
                and cur.index not in vip_busy_cars
            ):
                cur.is_lobby_feeder = True
                return
            if cur.state == STATE_IDLE and cur.floor == LOBBY_FLOOR and not cur.is_maint_active and cur.index not in vip_busy_cars:
                cur.is_lobby_feeder = True
                return
            cur.is_lobby_feeder = False
            self.lobby_feeder_car = None

        # 挑选位于 1 楼或距 1 楼最近的可用空闲轿厢作为大堂补给梯
        candidates = [
            c for c in cars
            if not c.is_maint_active
            and c.index not in vip_busy_cars
            and not c.assigned_halls
            and not c.has_vip_riders
            and (
                (c.floor == LOBBY_FLOOR and c.state in (STATE_IDLE, STATE_OPENING, STATE_OPEN) and c.count < self.config.lobby_feeder_min_riders)
                or (c.state == STATE_IDLE and c.count == 0)
            )
        ]
        if not candidates:
            return
        chosen = min(
            candidates,
            key=lambda c: (0 if c.floor == LOBBY_FLOOR else 1, c.floor, c.index),
        )
        self.lobby_feeder_car = chosen.index
        for c in cars:
            c.is_lobby_feeder = (c.index == chosen.index)

    def _plan_standby_targets(
        self,
        tick: int,
        cars: List[CarState],
        has_pending_halls: bool,
        vip_busy_cars: Set[int],
    ) -> None:
        is_uppeak = self.traffic.explicit_mode == MODE_UPPEAK
        occupied_targets: Set[int] = set()
        for c in cars:
            if c.park_target is not None:
                occupied_targets.add(c.park_target)

        for c in cars:
            if c.is_maint_active or c.index in vip_busy_cars:
                c.park_target = None
                continue
            if c.has_car_stops or c.assigned_halls or c.has_vip_riders:
                c.park_target = None
                continue
            if c.state != STATE_IDLE:
                continue

            # 早高峰期间空闲空梯优先回归 1 楼待命，无需等待长冷却
            if is_uppeak:
                if c.floor != LOBBY_FLOOR:
                    # 保留最多两部空闲梯回大堂，第三部覆盖中高层
                    lobby_bound = sum(
                        1 for o in cars
                        if o.index != c.index
                        and not o.is_maint_active
                        and (o.floor == LOBBY_FLOOR or o.park_target == LOBBY_FLOOR)
                    )
                    if lobby_bound < 2:
                        c.park_target = LOBBY_FLOOR
                        continue
                else:
                    c.park_target = None
                    continue

            # 平时/午间：若系统无积压呼叫，空梯静默达到滞后时长后分散停泊至各分区质心
            idle_age = tick - c.idle_since
            if idle_age < self.config.standby_idle_delay_sec:
                continue
            if tick - c.last_park_move_at < self.config.standby_cooldown_sec:
                continue
            if has_pending_halls:
                # 存在未分配大厅呼叫时交由派梯模块接管，避免与待机移动冲突
                continue

            target = self.get_zone_home(c.zone_id)
            if abs(c.floor - target) <= 1:
                c.park_target = None
                continue

            # 防聚集：避免两部非高峰待机梯挤在同一楼层
            if target in occupied_targets and target != LOBBY_FLOOR:
                alt = min(PUBLIC_MAX_FLOOR, target + 2) if target < PUBLIC_MAX_FLOOR - 1 else max(LOBBY_FLOOR, target - 2)
                target = alt

            c.park_target = max(LOBBY_FLOOR, min(PUBLIC_MAX_FLOOR, target))
            c.last_park_move_at = tick
            occupied_targets.add(c.park_target)

    def get_zone_home(self, zone_id: int) -> int:
        for z in self.zones:
            if z.zone_id == zone_id:
                return z.home_floor
        return LOBBY_FLOOR

    def get_car_zone(self, car_idx: int) -> Optional[ZoneBand]:
        zid = self.car_zone.get(car_idx, 0)
        for z in self.zones:
            if z.zone_id == zid:
                return z
        return self.zones[0] if self.zones else None

    def floor_in_car_zone(self, car_idx: int, floor: int) -> bool:
        band = self.get_car_zone(car_idx)
        return band is not None and band.contains(floor)

    def should_hold_lobby_feeder(
        self,
        tick: int,
        car: CarState,
        view,
        has_unassigned_upper_calls: bool,
    ) -> bool:
        """判断是否在早高峰大堂继续保持开门以汇集后续通勤乘客。"""
        if not self.traffic.is_uppeak_active():
            return False
        if self.lobby_feeder_car != car.index:
            return False
        if view.floor != LOBBY_FLOOR or view.indicator != DIR_UP:
            return False
        if car.has_vip_riders:
            return False
        if has_unassigned_upper_calls and view.count == 0:
            return False
        if view.count >= self.config.lobby_feeder_min_riders:
            return False
        if view.load >= self.config.lobby_feeder_load_cap_kg:
            return False
        if view.door_ticks >= self.config.lobby_feeder_max_hold_sec:
            return False
        return view.count > 0
