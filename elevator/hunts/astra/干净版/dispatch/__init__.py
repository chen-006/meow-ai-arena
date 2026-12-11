"""写字楼三梯调度。厅呼按方向分开，车内目的地由各车独立持有。"""
from collections import deque
from itertools import permutations

from .service import ALL_FIT, FULL, LOBBY, Call, Lift, admits, pickup_seconds, lamp, sign


class Controller:
    def on_start(self, views):
        self.cars = [Lift(v) for v in views]
        self.calls = {}
        self.relief = None
        self.relief_car = None
        self.sample_time = -1
        self.observations = deque()
        self.traffic = [0] * 21
        self.manual_peak = False
        self.auto_after = 0
        self.peak = False
        self.zone_review = 0
        self.dirty = True
        self.lobby_wave = -1000
        self.spills = {}
        self.empty_visits = {}
        self.closing = None
        self.crowds = {}
        self.support = {}
        self.last_opened = [-1000] * len(views)

    def _record(self, t, floor):
        self.observations.append((t, floor))
        self.traffic[floor] += 1

    def on_hall_call(self, t, floor, direction, vip, views):
        if floor == 20 and not vip:
            return
        key = floor, 1 if direction == 'UP' else -1
        call = self.calls.get(key)
        if call is None:
            call = self.calls[key] = Call(t, vip)
            self._record(t, floor)
        else:
            call.vip |= vip
        if t == self.sample_time:
            # 本拍门机已开始关门，硬件传回了未能上车的队列。
            self.spills[key] = t
            self.crowds[key] = t
            if self.closing and self.closing[0] == t:
                previous = self.closing[1].get(key)
                if previous:
                    call.since = min(call.since, previous.since)
            if key == LOBBY:
                self.lobby_wave = t
        if vip or t == self.sample_time:
            self.empty_visits.pop(key, None)
        self.dirty = True

    def on_car_call(self, t, car, floor, vip, views):
        v = views[car]
        if not v.count or (floor == 20 and not vip):
            return
        if floor == v.floor and v.state in ('OPENING', 'OPEN', 'CLOSING'):
            return
        lift = self.cars[car]
        boarded = t == self.sample_time and v.state == 'OPEN' and v.count > lift.snapshot.count
        lift.register(t, floor, vip, v, boarded)
        if boarded:
            self._record(t, v.floor)
            step = sign(floor - v.floor)
            if v.floor != 20 and lift.entries[step] >= 8 and v.load >= 520:
                self.crowds[v.floor, step] = t
            if v.floor == 1 and lift.entries[1] >= 8 and v.load >= 650:
                self.lobby_wave = t
        self.dirty = True

    def on_mode(self, t, mode, views):
        self.manual_peak = mode == 'UPPEAK'
        if not self.manual_peak:
            self.auto_after = t + 60
        self.zone_review = t
        self.dirty = True

    def on_maintenance(self, t, car, on, views):
        lift = self.cars[car]
        lift.maintenance = on
        lift.order = None
        lift.feeder = False
        self.zone_review = t
        self.dirty = True

    def on_tick(self, t, views):
        self.sample_time = t
        while self.observations and t - self.observations[0][0] >= 150:
            _, floor = self.observations.popleft()
            self.traffic[floor] -= 1
        morning = (t >= self.auto_after and self.traffic[1] >= 7
                   and self.traffic[1] > .60 * len(self.observations))
        peak = self.manual_peak or morning
        if self.peak != peak:
            self.zone_review = t
        self.peak = peak
        for lift, view in zip(self.cars, views):
            lift.sample(t, view)
        if t >= self.zone_review:
            self._homes(views)
            self.zone_review = t + 15
        if self.dirty or t % 3 == 0:
            self._assign(t, views)
            self.dirty = False

    def _homes(self, views):
        online = [i for i, lift in enumerate(self.cars) if not lift.maintenance]
        if not online:
            return
        homes = [1]
        if self.peak:
            homes *= len(online)
        else:
            bands = {1: (), 2: ((6, 19),), 3: ((4, 11), (12, 19))}
            for low, high in bands[len(online)]:
                weights = [2 + min(12, self.traffic[f]) for f in range(low, high + 1)]
                remaining = (sum(weights) + 1) // 2
                for floor, weight in enumerate(weights, low):
                    remaining -= weight
                    if remaining <= 0:
                        homes.append(floor)
                        break

        def reposition(row):
            return sum(abs(views[i].floor - f) + 2 * (self.cars[i].home != f)
                       for i, f in zip(online, row))

        chosen = min(permutations(homes), key=reposition)
        for i, floor in zip(online, chosen):
            self.cars[i].home = floor

    def _feeders(self, t, views, routes):
        lobby = self.calls.get(LOBBY)
        live = [i for i, lift in enumerate(self.cars) if not lift.maintenance and not lift.first_card and i != self.relief_car]
        loading = any(v.floor == 1 and admits(v.indicator, 1) and v.state in ('OPEN', 'OPENING')
                      for v in views)
        other = [call for k, call in self.calls.items() if k != LOBBY]
        wanted = 0
        if t - self.lobby_wave < 200 and (lobby or loading):
            wanted = len(live)
        elif lobby and (self.peak or self.traffic[1] >= 7) and t - lobby.since >= 6:
            wanted = 1
        if any(call.vip for call in self.calls.values()):
            wanted = 0
        elif self.relief_car is None and other and (not lobby or max(t - call.since for call in other) > 140):
            wanted = min(wanted, max(0, len(live) - 1))

        def return_time(i):
            route = [views[i].floor] + routes[i] + [1]
            travel = sum(abs(a - b) * 2 for a, b in zip(route, route[1:]))
            return travel + 8 * len(routes[i]) - 15 * self.cars[i].feeder

        return sorted(live, key=return_time)[:wanted]

    def _deferred(self, key, t):
        last, count = self.empty_visits.get(key, (-1000, 0))
        return count >= 2 and t - last < 16 and not self.calls[key].vip

    def _bids(self, t, i, view, route, covered):
        lift = self.cars[i]
        bids = []
        if lift.maintenance or lift.first_card or lift.feeder:
            return [(0, None, 0)]
        if i == self.relief_car:
            eta = pickup_seconds(lift, view, route, self.relief, True)
            return [(0, self.relief, eta)]
        for key, call in self.calls.items():
            if self.relief_car is not None and key == self.relief:
                continue
            if (covered and key == LOBBY) or self._deferred(key, t):
                continue
            floor, direction = key
            eta = pickup_seconds(lift, view, route, key, call.vip)
            age = t - call.since
            score = 112 + min(age, 600) * .30 - eta
            score += min(55, age * (.08 + .019 * self.traffic[floor]))
            score += 4 * sum(1 for f, d in self.calls if d == direction and 0 < (f - floor) * d <= 8)
            if call.vip:
                score += 260 - 14 * bool(view.count)
            if key == LOBBY:
                score += min(age * .65, 40) if self.peak else min(age * .26, 21)
            if t - self.spills.get(key, -1000) < 90:
                score += 20
            if call.owner == i:
                score += 4 if abs(floor - view.floor) <= 2 else 2
            if route and route[-1] != floor:
                score -= min(view.count, 8) * 1.2
            bids.append((score, key, eta))
        # 另外只有两部车，每部至多占一个落点。第四名不会优于前三名里剩下的那一个。
        bids.sort(key=lambda item: -item[0])
        return bids[:3] + [(0, None, 0)]

    def _reinforce(self, t, views):
        """一班没能接完人时，利用尚未领单的车辆在相同楼层增援。"""
        self.support.clear()
        if any(call.vip for call in self.calls.values()):
            return
        sequence = sorted(self.crowds, key=lambda k: self.calls[k].since if k in self.calls else t)
        for key in sequence:
            last = self.crowds[key]
            floor, direction = key
            loading = any(v.floor == floor and v.state in ('OPEN', 'OPENING')
                          and admits(v.indicator, direction) for v in views)
            if floor == 20 or t - last > 90 or (key not in self.calls and not loading):
                del self.crowds[key]
                continue
            for i, (lift, view) in enumerate(zip(self.cars, views)):
                if lift.order or lift.maintenance or lift.first_card or i in self.support:
                    continue
                if (lift.feeder and key != LOBBY) or (view.count and view.floor == floor):
                    continue
                self.support[i] = key
                if key in self.calls:
                    lift.order = key

    def _assign(self, t, views):
        if self.relief not in self.calls:
            self.relief_car = None
            # 连续被满载车甩过的楼层需要一部能留出座位的车。一次只保护一单。
            delayed = [key for key, call in self.calls.items()
                       if key != LOBBY and not call.vip and
                       (t - call.since >= 900 or (call.bypasses >= 4 and t - call.since >= 560))]
            self.relief = min(delayed, key=lambda k: self.calls[k].since, default=None)
        routes = [lift.itinerary(v) for lift, v in zip(self.cars, views)]
        qualified = [i for i, lift in enumerate(self.cars) if not lift.maintenance and not lift.first_card]
        if self.relief is None or any(call.vip for call in self.calls.values()):
            self.relief_car = None
        elif self.relief_car not in qualified:
            def ready(i):
                return pickup_seconds(self.cars[i], views[i], routes[i], self.relief, True)
            self.relief_car = min(qualified, key=ready, default=None)
        feeders = self._feeders(t, views, routes)
        for i, lift in enumerate(self.cars):
            lift.feeder = i in feeders
            lift.order = LOBBY if lift.feeder and LOBBY in self.calls else None
        if not self.calls:
            self._reinforce(t, views)
            return
        rows = [self._bids(t, i, v, routes[i], bool(feeders)) for i, v in enumerate(views)]
        best = -1
        for a in rows[0]:
            for b in rows[1]:
                if b[1] and a[1] == b[1]:
                    continue
                for c in rows[2]:
                    if c[1] and c[1] in (a[1], b[1]):
                        continue
                    score = a[0] + b[0] + c[0]
                    if score > best:
                        best, chosen = score, (a, b, c)
        for call in self.calls.values():
            call.owner = -1
        if feeders and LOBBY in self.calls:
            owner = feeders[0]
            self.calls[LOBBY].owner = owner
            seconds = pickup_seconds(self.cars[owner], views[owner], routes[owner], LOBBY, False)
            self.calls[LOBBY].expected_at = t + seconds
        for i, (_, key, eta) in enumerate(chosen):
            if key:
                self.cars[i].order = key
                self.calls[key].owner = i
                self.calls[key].expected_at = t + eta
        self._reinforce(t, views)

    def _lantern(self, lift, v, route, key):
        floor = v.floor
        if lift.maintenance or any(f != floor for f in lift.first_card):
            return 'OUT'
        if v.load - lift.payload.get(floor, 0) >= FULL:
            return 'OUT'
        if key and self.calls[key].vip:
            return lamp(key[1]) if key[0] == floor else 'OUT'
        if key and self.relief_car == v.index and key == self.relief and floor == 1:
            return 'OUT'
        rest = [f for f in route if f != floor]
        if rest:
            return lamp(sign(rest[0] - floor))
        if lift.feeder and floor != 1:
            return 'DOWN'
        if key and key[0] == floor:
            return lamp(key[1])
        here = [d for d in (1, -1) if (floor, d) in self.calls]
        if len(here) == 2:
            return 'NONE'
        if here:
            return lamp(here[0])
        if floor == 20:
            return 'OUT'
        return 'UP' if floor == 1 else 'NONE'

    def _open(self, t, lift, v, light):
        f = v.floor
        self.last_opened[v.index] = t
        lift.visit = {}
        lift.entries = {1: 0, -1: 0}
        for d in (1, -1):
            key = f, d
            if admits(light, d):
                call = self.calls.pop(key, None)
                if call:
                    lift.visit[key] = call
                self.spills.pop(key, None)
        lift.payload.pop(f, None)
        lift.first_card.pop(f, None)
        if light in ('UP', 'DOWN'):
            lift.direction = 1 if light == 'UP' else -1
        lift.last_busy = t
        self.dirty = True
        return ('STOP' if v.moving else 'OPEN', f, light)

    def _move(self, t, i, v):
        lift = self.cars[i]
        floor = v.floor
        if v.moving and v.load >= FULL:
            missed = self.calls.get((floor, v.moving))
            if missed:
                missed.bypasses += 1
        key = lift.order
        if lift.maintenance or lift.first_card or key not in self.calls:
            key = None
        express_pickup = key and (self.calls[key].vip or (i == self.relief_car and key == self.relief))
        route = lift.itinerary(v)
        if floor in route:
            return self._open(t, lift, v, self._lantern(lift, v, route, key))
        if route:
            if express_pickup and key[0] == floor and v.load < FULL:
                return self._open(t, lift, v, lamp(key[1]))
            goal = route[0]
            step = sign(goal - floor)
            here = (floor, step)
            hall = self.calls.get(here)
            if hall and not lift.maintenance and not lift.first_card and v.load < FULL:
                claimed = hall.owner not in (-1, i) and hall.expected_at <= t + 14
                returning = lift.feeder and floor != 1 and step > 0
                committed_elsewhere = express_pickup and here != key
                if not (claimed or returning or committed_elsewhere or self._deferred(here, t)):
                    return self._open(t, lift, v, lamp(step))
        elif lift.maintenance or v.count:
            return 'HALT' if v.moving else 'WAIT'
        elif key:
            goal, direction = key
            if floor == goal:
                opposite = self.calls.get((floor, -direction))
                share = (opposite and not express_pickup and not opposite.vip and self.traffic[floor] < 9
                         and (opposite.owner in (-1, i) or opposite.expected_at > t + 18))
                return self._open(t, lift, v, 'NONE' if share else lamp(direction))
            step = sign(goal - floor)
            here = floor, step
            hall = self.calls.get(here)
            if (hall and v.moving == step and not express_pickup
                    and not lift.feeder and not self._deferred(here, t)):
                if hall.owner == -1 or hall.expected_at > t + 14:
                    return self._open(t, lift, v, lamp(step))
        elif i in self.support:
            goal, direction = self.support[i]
            active_door = any(j != i and other.snapshot.floor == goal
                              and other.snapshot.state in ('OPEN', 'OPENING')
                              and admits(other.snapshot.indicator, direction)
                              for j, other in enumerate(self.cars))
            if (active_door and floor == goal and t - self.last_opened[i] > 16
                    and t - self.crowds.get((floor, direction), -1000) <= 40):
                return self._open(t, lift, v, lamp(direction))
        elif lift.feeder:
            goal = 1
        else:
            goal = lift.home if t - lift.last_busy >= (2 if self.peak else 32) else floor
        step = sign(goal - floor)
        if v.moving:
            return 'CONTINUE' if v.moving == step else 'HALT'
        if not step:
            return 'WAIT'
        lift.direction = step
        return lamp(step)

    def when_idle(self, t, car, view):
        return self._move(t, car, view)

    def at_floor(self, t, car, view):
        return self._move(t, car, view)

    def door_open(self, t, car, view):
        lift = self.cars[car]
        if (self.peak and view.floor == 1 and view.indicator == 'UP' and 0 < view.load < 550
                and not lift.maintenance and not lift.first_card and view.door_ticks < 5):
            return 'HOLD'
        # 调到此处时已连续两拍没有人进出。有足够余量才可证明相容的队列已空。
        for d in (1, -1):
            if not admits(view.indicator, d):
                continue
            key = view.floor, d
            if view.load <= ALL_FIT:
                self.crowds.pop(key, None)
                if self.calls.pop(key, None):
                    self.dirty = True
                if lift.entries[d]:
                    self.empty_visits.pop(key, None)
                elif key in lift.visit:
                    last, count = self.empty_visits.get(key, (-1000, 0))
                    self.empty_visits[key] = (t, count + 1 if t - last < 100 else 1)
            elif key in self.calls and key in lift.visit:
                self.calls[key].since = min(self.calls[key].since, lift.visit[key].since)
        if view.floor == 1 and admits(view.indicator, 1) and view.load <= ALL_FIT:
            self.lobby_wave = -1000
        self.closing = t, lift.visit
        return 'CLOSE'

    def display(self, t, car, view):
        lift = self.cars[car]
        target = None
        if lift.maintenance:
            state = '检修送客' if view.count else '检修暂停服务'
        elif lift.first_card:
            state = 'VIP直达'
            target = min(lift.first_card, key=lift.first_card.get)
        elif view.load >= FULL:
            state = '满载'
        elif lift.order in self.calls and self.calls[lift.order].vip:
            state, target = 'VIP接驾', lift.order[0]
        elif self.peak:
            state = '早高峰'
        elif view.count:
            state = '载客'
        elif lift.order in self.calls:
            state, target = '接客', lift.order[0]
        else:
            state = '分区待机'
        direction = view.moving
        if not direction and view.indicator in ('UP', 'DOWN'):
            direction = 1 if view.indicator == 'UP' else -1
        arrow = {1: '↑', -1: '↓', 0: '·'}[direction]
        hint = '' if target is None else '→%02d' % target
        return '%s %02d楼 %s %s%s %d%%' % (view.name, view.floor, arrow, state, hint, view.load // 10)
