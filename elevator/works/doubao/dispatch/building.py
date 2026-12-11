# -*- coding: utf-8 -*-
"""楼宇档案：楼层几何、责任分区、待机停泊位。

把"这栋楼长什么样"与"电梯怎么调度"解耦：换一栋楼只改本模块和 config，
策略模块全部面向这里的接口编程。
"""
from typing import Dict, List, Optional, Tuple

from . import config
from .types import Direction


class BuildingProfile:

    def __init__(self) -> None:
        self.top = config.TOP_FLOOR
        self.lobby = config.LOBBY_FLOOR
        self.boss_floor = config.BOSS_FLOOR
        self.car_count = config.CAR_COUNT
        self.zones: Tuple[Tuple[int, int], ...] = config.ZONES
        self.standby_posts: Tuple[int, ...] = config.STANDBY_POSTS

    # ---------------- 基础几何 ----------------
    def distance(self, a: int, b: int) -> int:
        return abs(a - b)

    def travel_seconds(self, a: int, b: int) -> int:
        """纯行驶耗时（不含开关门和停靠）。"""
        return self.distance(a, b) * config.MOVE_SECONDS

    def clamp_floor(self, floor: int) -> int:
        if floor < self.lobby:
            return self.lobby
        if floor > self.top:
            return self.top
        return floor

    def valid_move(self, floor: int, direction: Direction) -> bool:
        if direction == Direction.UP:
            return floor < self.top
        if direction == Direction.DOWN:
            return floor > self.lobby
        return False

    def direction_between(self, src: int, dst: int) -> Direction:
        if dst > src:
            return Direction.UP
        if dst < src:
            return Direction.DOWN
        return Direction.NONE

    # ---------------- 责任分区 ----------------
    def zone_of_car(self, car: int) -> Tuple[int, int]:
        return self.zones[car % len(self.zones)]

    def zone_of_floor(self, floor: int) -> int:
        for i, (lo, hi) in enumerate(self.zones):
            if lo <= floor <= hi:
                return i
        return len(self.zones) - 1

    def zone_affinity(self, car: int, floor: int) -> int:
        """分区亲和度：责任区车辆就近保留给本区高峰，跨区车辆优先消化外区召唤。

        早高峰实测本区车容易被自己分区的短途单钉住，导致跨区长距离召唤无人应答；
        因此亲和度按"跨区优先"折算：目标落在本车责任区返回 2，相邻区返回 1，
        跨区返回 0，让闲在邻区的车先接外区单、本区车留给本区客流。
        """
        my_zone = car % len(self.zones)
        target_zone = self.zone_of_floor(floor)
        return (len(self.zones) - 1) - abs(my_zone - target_zone)

    # ---------------- 待机停泊 ----------------
    def standby_post(self, car: int) -> int:
        return self.standby_posts[car % len(self.standby_posts)]

    def idle_car_targets(self, busy_floors: List[int]) -> Dict[int, int]:
        """给空闲轿厢分配停泊位，避免两部车抢同一个位置（busy_floors 里的楼层已被占用）。"""
        used = set(busy_floors)
        result: Dict[int, int] = {}
        for car in range(self.car_count):
            post = self.standby_post(car)
            if post in used:
                # 就近找一个同区未被占用的替代楼层
                lo, hi = self.zone_of_car(car)
                candidates = [f for f in range(lo, hi + 1) if f not in used]
                if candidates:
                    post = min(candidates, key=lambda f: abs(f - self.standby_post(car)))
            used.add(post)
            result[car] = post
        return result

    # ---------------- 老板层准入 ----------------
    def is_boss_floor(self, floor: int) -> bool:
        return floor == self.boss_floor

    def hall_allowed(self, floor: int, direction: Direction, vip: bool) -> bool:
        """20 楼是老板层：未刷卡的厅外按钮视为无权/误按，直接忽略。

        普通乘客不会从 20 楼出发，场景里出现的 20 楼厅外召唤只可能来自
        刷卡老板（合法）或恶作剧按钮（无效应忽略）。
        """
        if floor == self.boss_floor and not vip:
            return False
        return True

    # ---------------- 方向工具 ----------------
    @staticmethod
    def reverse(direction: Direction) -> Direction:
        if direction == Direction.UP:
            return Direction.DOWN
        if direction == Direction.DOWN:
            return Direction.UP
        return Direction.NONE

    @staticmethod
    def is_ahead(floor: int, target: int, direction: Direction) -> bool:
        if direction == Direction.UP:
            return target > floor
        if direction == Direction.DOWN:
            return target < floor
        return False

    def floors_ahead(self, floor: int, direction: Direction) -> List[int]:
        if direction == Direction.UP:
            return list(range(floor + 1, self.top + 1))
        if direction == Direction.DOWN:
            return list(range(floor - 1, self.lobby - 1, -1))
        return []
