# -*- coding: utf-8 -*-
"""纯函数路线工具：方向扫描、目标选择和到达时间估计。"""

from dispatch.constants import (CLOSING, DOWN, IDLE, MOVE_SECONDS, MOVING, NONE,
                                OPEN, OPENING, UP, ahead, direction_between,
                                distance_on_way, opposite, sign)


def targets_ahead(floor, direction, targets):
    return any(ahead(floor, target, direction) for target in targets)


def nearest_ahead(floor, direction, targets):
    candidates = [target for target in targets if ahead(floor, target, direction)]
    if not candidates:
        return None
    return min(candidates) if direction == UP else max(candidates)


def nearest_target(floor, targets, preferred=NONE):
    if not targets:
        return None
    continuing = nearest_ahead(floor, preferred, targets) if preferred != NONE else None
    if continuing is not None:
        return continuing
    return min(sorted(targets), key=lambda target: (abs(target - floor), target))


def select_next_target(floor, direction, targets):
    if not targets:
        return None
    if floor in targets:
        return floor
    continuing = nearest_ahead(floor, direction, targets)
    if continuing is not None:
        return continuing
    return nearest_target(floor, targets)


def directional_run(floor, direction, targets):
    """返回当前扫描方向上的最远目标，用于估算跑完一趟的时间。"""
    values = [target for target in targets if distance_on_way(floor, target, direction) is not None]
    if not values:
        return floor
    return max(values) if direction == UP else min(values)


def door_cost(view):
    if view.state == OPENING:
        return 3
    if view.state == OPEN:
        return 4 + max(0, view.count // 4)
    if view.state == CLOSING:
        return 2
    if view.state == MOVING:
        return 1
    return 0


def estimate_pickup(call, view, memory, owned_calls):
    """粗估到达厅外呼叫的秒数；只用于相对比较，不作为承诺时间。"""
    floor = view.floor
    target = call.floor
    targets = set(memory.car_stops)
    targets.update(item.floor for item in owned_calls)
    if memory.vip_stops and not call.vip:
        targets.update(memory.vip_stops)
    direction = UP if view.moving > 0 else DOWN if view.moving < 0 else memory.direction
    distance = abs(target - floor)
    turns = 0
    if direction != NONE and floor != target:
        on_way = distance_on_way(floor, target, direction)
        if on_way is None:
            end = directional_run(floor, direction, targets)
            if end == floor:
                end = target
            distance = abs(end - floor) + abs(end - target)
            turns = 1
        else:
            beyond = [x for x in targets if distance_on_way(floor, x, direction) is not None
                      and distance_on_way(floor, x, direction) < distance_on_way(floor, target, direction)]
            distance += 0
            turns += 0 if len(beyond) >= 0 else 1
    elif floor == target:
        distance = 0
    intermediate = 0
    for stop in targets:
        if stop == target or stop == floor:
            continue
        if direction == NONE or distance_on_way(floor, stop, direction) is not None:
            if abs(stop - floor) <= distance:
                intermediate += 1
    seconds = distance * MOVE_SECONDS + intermediate * 7 + turns * 6 + door_cost(view)
    return float(seconds)


def compact_route(floor, direction, targets):
    """生成展示和评分共用的确定性扫描路线。"""
    remaining = set(targets)
    route = []
    current = floor
    current_direction = direction
    if current_direction == NONE:
        first = nearest_target(current, remaining)
        if first is None:
            return route
        current_direction = direction_between(current, first)
    while remaining:
        target = nearest_ahead(current, current_direction, remaining)
        if target is None:
            current_direction = opposite(current_direction)
            target = nearest_ahead(current, current_direction, remaining)
        if target is None:
            target = min(remaining, key=lambda f: (abs(f - current), f))
            current_direction = direction_between(current, target)
        route.append(target)
        remaining.discard(target)
        current = target
        if len(route) > 80:
            break
    return route


def route_distance(floor, direction, targets):
    route = compact_route(floor, direction, targets)
    if not route:
        return 0
    distance = 0
    current = floor
    for target in route:
        distance += abs(target - current)
        current = target
    return distance
