# -*- coding: utf-8 -*-
"""多因子派梯打分。

对每条厅外召唤、每部可用的梯估一个"到达时间当量"（秒），再加上载重、掉头、
老板等修正项，取最小的那部。已经派出去的召唤只有在新方案明显更好时才改派
（REASSIGN_HYSTERESIS），避免两部梯为同一个召唤来回抢。
"""
from .config import (UP, DOWN, NONE, SEC_PER_FLOOR, SEC_PER_STOP, COST_FULL_PENALTY, COST_PER_RIDER,
                     COST_REVERSAL, COST_VIP_BUSY, REASSIGN_HYSTERESIS, sign)

INF = float('inf')


def _car_dir(view, plan):
    if view.moving > 0:
        return UP
    if view.moving < 0:
        return DOWN
    return plan.direction if plan.direction in (UP, DOWN) else NONE


def eta(view, plan, floor, direction, extra_stops=()):
    """估算 view 这部梯到达 (floor, direction) 的秒数。"""
    pos = view.floor
    d = _car_dir(view, plan)
    stops = set(plan.calls) | set(extra_stops)
    door = 0
    if view.state in ('OPENING', 'OPEN'):
        door = SEC_PER_STOP - 2
    elif view.state == 'CLOSING':
        door = 2
    if d == NONE or (pos == floor and view.state != 'MOVING'):
        return door + abs(floor - pos) * SEC_PER_FLOOR
    s = sign(d)
    ahead = (floor - pos) * s > 0 or (floor == pos and view.state != 'MOVING')
    if ahead and (direction == d or not plan.ahead(floor, d, extra_stops)):
        between = [f for f in stops if 0 < (f - pos) * s < (floor - pos) * s]
        return door + abs(floor - pos) * SEC_PER_FLOOR + len(between) * SEC_PER_STOP
    # 先把当前方向走完再掉头
    far = [f for f in stops if (f - pos) * s > 0]
    turn = max(far, key=lambda f: (f - pos) * s) if far else pos
    leg1 = abs(turn - pos) * SEC_PER_FLOOR + len(far) * SEC_PER_STOP
    leg2 = abs(turn - floor) * SEC_PER_FLOOR
    return door + leg1 + leg2 + COST_REVERSAL


class Assigner(object):

    def __init__(self, loads, telemetry=None):
        self.loads = loads
        self.tm = telemetry

    def cost(self, call, view, plan, t, assigned_floors):
        if not plan.in_service or plan.express is not None:
            return INF
        if plan.vip_pickup is not None and plan.vip_pickup != call.key:
            return INF
        c = eta(view, plan, call.floor, call.direction, assigned_floors)
        if self.loads.is_full(view.index):
            c += COST_FULL_PENALTY
        c += COST_PER_RIDER * view.count
        if call.vip and view.count:
            c += COST_VIP_BUSY
        return c

    def run(self, t, book, plans, views):
        """重新审视所有召唤的派梯。返回改派次数。"""
        changes = 0
        latched = {p.latch: p.index for p in plans if p.latch is not None and p.in_service}
        calls = book.all()
        # 老板的召唤先派；然后按等待时间从久到短
        calls.sort(key=lambda c: (not c.vip, -c.age(t), c.floor))
        load_floors = {p.index: [] for p in plans}
        for c in calls:
            if c.car is not None:
                load_floors[c.car].append(c.floor)
        for c in calls:
            if c.key in latched and c.car == latched[c.key]:
                continue
            best, best_cost = None, INF
            cur_cost = INF
            for v, p in zip(views, plans):
                extra = [f for f in load_floors[p.index] if f != c.floor]
                k = self.cost(c, v, p, t, extra)
                if p.index == c.car:
                    cur_cost = k
                if k < best_cost:
                    best, best_cost = p.index, k
            if best is None:
                if c.car is not None and cur_cost == INF:
                    load_floors[c.car].remove(c.floor)
                    c.car = None
                    changes += 1
                continue
            sticky = c.vip and c.car is not None and cur_cost < INF     # 老板的梯一旦派出就不改
            if not sticky and (c.car is None or cur_cost == INF or best_cost + REASSIGN_HYSTERESIS < cur_cost):
                if c.car != best:
                    if c.car is not None:
                        load_floors[c.car].remove(c.floor)
                    book.assign(c, best, t)
                    load_floors[best].append(c.floor)
                    changes += 1
            if c.vip and c.car is not None:
                p = plans[c.car]
                if p.vip_pickup is None and p.express is None:
                    p.vip_pickup = c.key
                    # 去接老板的梯放掉手上其它厅外召唤
                    for other in book.assigned_to(p.index):
                        if other.key != c.key:
                            other.car = None
                    load_floors[p.index] = [c.floor]
        # 老板召唤改派给了别的梯：撤掉原来那部梯的"去接老板"
        for p in plans:
            hc = book.get(p.vip_pickup) if p.vip_pickup is not None else None
            if hc is not None and hc.car != p.index:
                p.vip_pickup = None
        if self.tm and changes:
            self.tm.bump('reassign', changes)
        return changes
