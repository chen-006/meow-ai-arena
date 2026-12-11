# -*- coding: utf-8 -*-
"""
到达时间估算（ETA）：一部电梯要多少秒才能来接某个厅外呼叫。

分配呼叫时谁的 ETA 小就给谁（见 dispatcher.py）。这是个"估算"，不追求精确，
但规则必须固定——同样的局面每次算出来一样，测试组的回归用例就是按这个对的。

2019-05 版（v2，现行）：
    空闲电梯（服务方向 NONE）：         2 × 楼层差
    顺路（同方向、呼叫在前方或本层）：   2 × 楼层差 + 5 × 中途停靠数
    不顺路（要先把当前方向跑完再折返）： 2 × (到最远目标的距离 + 最远目标到呼叫层的距离) + 5 × 全部目标数
v1（按纯距离派最近的梯）留在 legacy.py 里，已经不用了。
"""

from .constants import UP, DOWN, NONE, SECONDS_PER_FLOOR, STOP_PENALTY


def stops_between(targets, a, b):
    """严格位于 a、b 之间的目标层数（不含两端）。"""
    lo, hi = (a, b) if a < b else (b, a)
    return sum(1 for f in targets if lo < f < hi)


def farthest(targets, pos, direction):
    """当前方向上最远的目标；没有就是当前位置。"""
    far = pos
    for f in targets:
        if direction == UP and f > far:
            far = f
        elif direction == DOWN and f < far:
            far = f
    return far


def on_the_way(direction, pos, floor, call_dir):
    """呼叫是否顺路：方向一致，并且呼叫层在前方（或就是本层）。"""
    if direction != call_dir:
        return False
    if direction == UP:
        return floor >= pos
    return floor <= pos


def estimate(car, book, floor, call_dir):
    """car 到 (floor, call_dir) 的估算秒数。"""
    pos = car.position()
    targets = car.targets(book)

    if car.direction == NONE:
        return SECONDS_PER_FLOOR * abs(pos - floor)

    if on_the_way(car.direction, pos, floor, call_dir):
        return SECONDS_PER_FLOOR * abs(floor - pos) + STOP_PENALTY * stops_between(targets, pos, floor)

    far = farthest(targets, pos, car.direction)
    travel = abs(far - pos) + abs(far - floor)
    return SECONDS_PER_FLOOR * travel + STOP_PENALTY * len(targets)


def best_car(cars, book, floor, call_dir):
    """在 cars 里挑 ETA 最小的；一样小挑编号小的（A 优先）。cars 为空返回 None。"""
    best, best_cost = None, None
    for car in cars:
        cost = estimate(car, book, floor, call_dir)
        if best is None or cost < best_cost:
            best, best_cost = car, cost
    return best
