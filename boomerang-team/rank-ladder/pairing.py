"""配对：轮流上场，对手取榜上紧挨着的人里打得最少的那位。纯函数，不碰数据库（胶水在 ladder.py）。

1. 每个空评测位：选最久没上场的玩家（官方 AI 只当对手），平手随机。
2. 对手：榜上紧挨着他的上下各 SIDE 名（官方 AI 也占位置；不能配的跳过；一侧不足 SIDE 名就从另一侧补，
   凑满 2×SIDE 人），选和他打得最少的那位，平手随机。
3. 一对镜像局 = 同图同种子、左右各一局；地图取这对打得最少的那张，平手随机。
"""
from __future__ import annotations

import random
from typing import Callable

SIDE = 5   # 唯一参数：上下各看几名


def pair_key(a: str, b: str) -> tuple[str, str]:
    """无序对的规范写法：小的在前。"""
    return (a, b) if a < b else (b, a)


def fewest(items: list[str], count: Callable[[str], float], rng: random.Random) -> str:
    """count 最小的那个，平手随机。"""
    low = min(count(x) for x in items)
    return rng.choice([x for x in items if count(x) == low])


def neighbors(order: list[str], me: str, can_meet: Callable[[str], bool], side: int = SIDE) -> list[str]:
    """榜上紧挨着 me 的对手：order 是按名次排好的全部现役版本。"""
    i = order.index(me)
    above = [v for v in reversed(order[:i]) if can_meet(v)]
    below = [v for v in order[i + 1:] if can_meet(v)]
    n_above = min(len(above), max(side, 2 * side - len(below)))
    return above[:n_above] + below[:2 * side - n_above]


def pick_pair(players: list[str], order: list[str], last: dict[str, float], games: dict[tuple[str, str], int],
              can_meet: Callable[[str, str], bool], rng: random.Random) -> tuple[str, str] | None:
    """最久没上场的玩家 + 他榜上邻居里打得最少的对手；返回 (玩家, 对手)。"""
    for me in sorted(players, key=lambda v: (last.get(v, 0.0), rng.random())):
        opps = neighbors(order, me, lambda v: can_meet(me, v))
        if opps:
            return me, fewest(opps, lambda o: games.get(pair_key(me, o), 0), rng)
    return None


def pick_map(maps: list[str], played: dict[str, int], rng: random.Random) -> str:
    """这对打得最少的地图，平手随机。"""
    return fewest(maps, lambda m: played.get(m, 0), rng)
