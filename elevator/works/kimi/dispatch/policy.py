# -*- coding: utf-8 -*-
"""多因子派梯：路程、经停、载荷、均衡、等待年龄共同决定归属。"""

from dispatch.constants import (AGING_START_SECONDS, AGING_WEIGHT,
                                ASSIGNMENT_HYSTERESIS, DOWN, FULL_KG,
                                LONG_WAIT_SECONDS, NONE, UP)
from dispatch.models import AssignmentScore
from dispatch.routing import estimate_pickup, route_distance


class AssignmentPolicy:
    def __init__(self):
        self.reviews = 0
        self.changes = 0
        self.last_review = -1

    def reset(self):
        self.reviews = 0
        self.changes = 0
        self.last_review = -1

    @staticmethod
    def _owned(calls, car, exclude=None):
        return [call for key, call in calls.items()
                if call.assigned == car and key != exclude]

    def score(self, call, car, views, memories, calls):
        view = views[car]
        memory = memories[car]
        if memory.maintenance:
            return AssignmentScore(car, 1000000.0, 0, 0, 0, 0)
        if view.load >= FULL_KG and call.floor not in memory.car_stops:
            return AssignmentScore(car, 900000.0, 0, 0, 0, 0)
        owned = self._owned(calls, car, call.key)
        if memory.vip_stops and not call.vip:
            return AssignmentScore(car, 800000.0, 0, 0, 0, 0)
        if any(item.vip for item in owned) and not call.vip:
            vip_penalty = 18.0
        else:
            vip_penalty = 0.0
        travel = estimate_pickup(call, view, memory, owned)
        direction = UP if view.moving > 0 else DOWN if view.moving < 0 else memory.direction
        route = route_distance(view.floor, direction,
                               set(memory.car_stops) | {item.floor for item in owned})
        interruption = 2.2 * len(owned) + 3.6 * len(memory.car_stops)
        interruption += 0.35 * route + vip_penalty
        balance = 1.6 * view.count + view.load / 240.0
        balance += 1.2 * sum(1 for item in calls.values()
                             if item.assigned == car and item.key != call.key)
        priority = -min(32.0, max(0, call.age(call.last_press) - AGING_START_SECONDS) * AGING_WEIGHT)
        if call.vip:
            priority -= 32.0
            if view.count == 0:
                priority -= 7.0 if car == 2 else 2.0
            if memory.vip_stops:
                priority += 35.0
        elif call.age(call.last_press) > LONG_WAIT_SECONDS:
            priority -= 15.0
        total = travel + interruption + balance + priority
        return AssignmentScore(car, total, travel, interruption, balance, priority)

    def _best(self, call, views, memories, calls, excluded=-1):
        scores = [self.score(call, car, views, memories, calls)
                  for car in range(len(views)) if car != excluded]
        return min(scores, key=lambda score: (score.total, score.car))

    def assign_new(self, now, call, views, memories, calls):
        best = self._best(call, views, memories, calls)
        if best.total < 500000:
            call.assign(best.car, now)
            return best.car
        call.release()
        return -1

    def rebalance(self, now, calls, views, memories):
        self.reviews += 1
        self.last_review = now
        for call in calls.values():
            car = call.assigned
            if car < 0:
                continue
            memory = memories[car]
            view = views[car]
            if memory.maintenance:
                call.release()
            elif view.load >= FULL_KG and call.floor not in memory.car_stops:
                call.release()
            elif memory.vip_stops and not call.vip:
                call.release()
        ordered = sorted(calls.values(),
                         key=lambda c: (not c.vip, -c.age(now), c.created, c.floor, c.direction))
        for call in ordered:
            if call.assigned < 0:
                self.assign_new(now, call, views, memories, calls)
        if now % 3:
            return
        for call in ordered:
            current = call.assigned
            if current < 0 or now - call.assigned_at < 6:
                continue
            old_score = self.score(call, current, views, memories, calls)
            alternative = self._best(call, views, memories, calls, excluded=current)
            age_bonus = min(5.0, call.age(now) * 0.025)
            threshold = ASSIGNMENT_HYSTERESIS + age_bonus
            if alternative.total + threshold < old_score.total:
                call.assign(alternative.car, now)
                self.changes += 1

    def utilization(self, calls):
        result = [0, 0, 0]
        for call in calls.values():
            if 0 <= call.assigned < 3:
                result[call.assigned] += 1
        return result
