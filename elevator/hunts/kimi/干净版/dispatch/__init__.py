"""Deterministic collective control for the three-car office building."""

UP = 'UP'
DOWN = 'DOWN'
NONE = 'NONE'
OUT = 'OUT'
LOBBY = 1
TOP = 20
FULL_KG = 800


def reverse(direction):
    if direction == UP:
        return DOWN
    if direction == DOWN:
        return UP
    return NONE


def towards(source, target):
    if target > source:
        return UP
    if target < source:
        return DOWN
    return NONE


def in_front(source, target, direction):
    return ((direction == UP and target > source) or
            (direction == DOWN and target < source))


class HallRequest:
    def __init__(self, t, floor, direction, vip):
        self.floor = floor
        self.direction = direction
        self.first = t
        self.last = t
        self.presses = 1
        self.vip = bool(vip)
        self.owner = None
        self.owner_since = t


class Controller:
    def __init__(self):
        self.requests = {}
        self.destinations = [set() for _ in range(3)]
        self.executive = [set() for _ in range(3)]
        self.offline = [False, False, False]
        self.heading = [NONE, NONE, NONE]
        self.parking = [None, None, None]
        self.idle_since = [0, 0, 0]
        self.previous_state = ['IDLE', 'IDLE', 'IDLE']
        self.mode = 'NORMAL'
        self.views = None
        self.lobby_burst_until = -1

    def on_start(self, views):
        self.views = views

    def on_hall_call(self, t, floor, direction, vip, views):
        if direction not in (UP, DOWN) or not 1 <= floor <= TOP:
            return
        if floor == TOP and not vip:
            return
        key = (floor, direction)
        request = self.requests.get(key)
        if request is None:
            request = HallRequest(t, floor, direction, vip)
            self.requests[key] = request
        else:
            request.last = t
            request.presses += 1
            if vip:
                request.vip = True
        if floor == LOBBY and direction == UP and request.presses >= 3:
            self.lobby_burst_until = t + 25
        self.parking = [None, None, None]
        self._assign(t, views)

    def on_car_call(self, t, car, floor, vip, views):
        if not 0 <= car < 3 or not 1 <= floor <= TOP:
            return
        if floor == TOP and not vip:
            return
        view = views[car]
        if floor == view.floor and view.state in ('OPENING', 'OPEN', 'CLOSING'):
            return
        self.destinations[car].add(floor)
        if vip:
            self.executive[car].add(floor)
            for request in self.requests.values():
                if request.owner == car and not request.vip:
                    request.owner = None
        self.parking[car] = None
        self._assign(t, views)

    def on_maintenance(self, t, car, on, views):
        self.offline[car] = bool(on)
        self.parking[car] = None
        if on:
            for request in self.requests.values():
                if request.owner == car:
                    request.owner = None
        self._assign(t, views)

    def on_mode(self, t, mode, views):
        self.mode = mode if mode in ('NORMAL', 'UPPEAK') else 'NORMAL'
        self.parking = [None, None, None]

    def on_tick(self, t, views):
        self.views = views
        for i, view in enumerate(views):
            if view.state == 'IDLE':
                if self.previous_state[i] != 'IDLE':
                    self.idle_since[i] = t
            else:
                self.idle_since[i] = t
            self.previous_state[i] = view.state
            if view.state == 'IDLE' and view.count == 0:
                self.destinations[i].clear()
                self.executive[i].clear()
        if any(v.floor == LOBBY and v.state == 'OPEN' and v.count >= 1 and not self.offline[v.index]
               for v in views):
            self.lobby_burst_until = t + 25
        self._assign(t, views)
        for i, view in enumerate(views):
            if (view.state == 'IDLE' and view.count == 0 and
                    not self._has_work(i) and
                    t - self.idle_since[i] >= (4 if self.mode == 'UPPEAK' else 15)):
                if self.mode == 'UPPEAK':
                    self.parking[i] = LOBBY
                else:
                    self.parking[i] = (LOBBY, 8, 15)[i]
        if t < self.lobby_burst_until:
            for i, view in enumerate(views):
                if view.count == 0 and not self._has_work(i) and not self.offline[i]:
                    self.parking[i] = LOBBY

    def _assigned(self, car):
        return [r for r in self.requests.values() if r.owner == car]

    def _has_work(self, car):
        return bool(self.destinations[car] or self.executive[car] or self._assigned(car))

    def _pickup_mission(self, car):
        missions = [r for r in self._assigned(car) if r.vip]
        if not missions:
            return None
        return min(missions, key=lambda r: (r.first, r.floor, r.direction))

    def _release_unusable(self, views):
        for request in self.requests.values():
            car = request.owner
            if car is None:
                continue
            if self.offline[car] or self.executive[car]:
                request.owner = None
            elif not request.vip and views[car].load >= FULL_KG:
                request.owner = None
            elif request.vip and self._pickup_mission(car) is not request:
                request.owner = None

    def _assign(self, t, views):
        self.views = views
        self._release_unusable(views)
        ordered = sorted(self.requests.values(),
                         key=lambda r: (not r.vip,
                                        0 if self.mode == 'UPPEAK' and r.floor == LOBBY else 1,
                                        r.first, r.floor, r.direction))
        for request in ordered:
            old = request.owner
            if old is not None and t - request.owner_since < 4:
                continue
            offers = []
            for car, view in enumerate(views):
                cost = self._offer(car, view, request)
                if cost is not None:
                    offers.append((cost, car))
            if not offers:
                continue
            cost, best = min(offers)
            if old is not None and old != best:
                old_cost = self._offer(old, views[old], request)
                if old_cost is not None and old_cost <= cost + 5:
                    continue
            if old != best:
                request.owner = best
                request.owner_since = t
                self.parking[best] = None

    def _offer(self, car, view, request):
        if self.offline[car] or self.executive[car]:
            return None
        mission = self._pickup_mission(car)
        if mission is not None and mission is not request:
            return None
        if not request.vip and view.load >= FULL_KG:
            return None
        if request.vip and view.load > 880:
            return None
        targets = set(self.destinations[car])
        targets.update(r.floor for r in self._assigned(car) if r is not request)
        targets.add(request.floor)
        direction = UP if view.moving > 0 else DOWN if view.moving < 0 else self.heading[car]
        choices = (direction,) if direction in (UP, DOWN) else (UP, DOWN)
        best = None
        for candidate in choices:
            value = self._route_eta(view.floor, candidate, targets, request.floor)
            if best is None or value < best:
                best = value
        delay = {'OPENING': 6, 'OPEN': 4, 'CLOSING': 2}.get(view.state, 0)
        result = delay + best + 2 * len(self._assigned(car))
        if request.vip and view.count:
            result += 18 + 2 * view.count
        return result

    @staticmethod
    def _route_eta(floor, direction, targets, wanted):
        if wanted == floor:
            return 0
        if direction not in (UP, DOWN):
            direction = towards(floor, wanted)
        above = sorted(f for f in targets if f > floor)
        below = sorted((f for f in targets if f < floor), reverse=True)
        route = (above + below) if direction == UP else (below + above)
        position = floor
        elapsed = 0
        for stop in route:
            elapsed += 2 * abs(stop - position)
            if stop == wanted:
                return elapsed
            elapsed += 7
            position = stop
        return elapsed + 2 * abs(wanted - position)

    def _route_targets(self, car, view):
        if self.executive[car]:
            return set(self.executive[car])
        mission = self._pickup_mission(car)
        if mission is not None:
            return {mission.floor}
        targets = set(self.destinations[car])
        targets.update(r.floor for r in self._assigned(car))
        return targets

    def _has_ahead(self, car, view, direction):
        return any(in_front(view.floor, f, direction)
                   for f in self._route_targets(car, view))

    def _drop_request(self, floor, direction):
        self.requests.pop((floor, direction), None)

    def _light(self, car, view, travel, forced=None):
        floor = view.floor
        if self.offline[car] or self.executive[car]:
            return OUT
        mission = self._pickup_mission(car)
        if mission is not None and mission.floor == floor:
            return mission.direction
        if forced in (UP, DOWN):
            return forced
        targets = self._route_targets(car, view)
        targets.discard(floor)
        if travel in (UP, DOWN) and any(in_front(floor, f, travel) for f in targets):
            return travel
        here = [r for r in self.requests.values() if r.floor == floor]
        directions = {r.direction for r in here}
        if not targets and len(directions) == 2:
            return NONE
        if travel in directions:
            return travel
        if directions:
            return sorted(directions)[0]
        other = reverse(travel)
        if any(in_front(floor, f, other) for f in targets):
            return other
        if floor == LOBBY:
            return UP
        if floor == TOP:
            return DOWN
        return NONE

    def _open(self, car, view, travel, moving, forced=None):
        floor = view.floor
        light = self._light(car, view, travel, forced)
        self.destinations[car].discard(floor)
        self.executive[car].discard(floor)
        if light != OUT:
            directions = (UP, DOWN) if light == NONE else (light,)
            for direction in directions:
                self._drop_request(floor, direction)
        if light in (UP, DOWN):
            self.heading[car] = light
        elif light == NONE:
            self.heading[car] = NONE
        self.parking[car] = None
        return ('STOP' if moving else 'OPEN', floor, light)

    def at_floor(self, t, car, view):
        floor = view.floor
        travel = UP if view.moving > 0 else DOWN
        self.heading[car] = travel
        if self.offline[car]:
            if floor in self.destinations[car] or floor in self.executive[car]:
                return self._open(car, view, travel, True)
            if self._has_ahead(car, view, travel):
                return 'CONTINUE'
            return 'HALT'
        if self.executive[car]:
            if floor in self.executive[car]:
                return self._open(car, view, travel, True)
            if self._has_ahead(car, view, travel):
                return 'CONTINUE'
            return 'HALT'
        mission = self._pickup_mission(car)
        if mission is not None:
            if floor == mission.floor:
                return self._open(car, view, travel, True, mission.direction)
            if self._has_ahead(car, view, travel):
                return 'CONTINUE'
            return 'HALT'
        if floor in self.destinations[car]:
            same = (floor, travel) in self.requests
            return self._open(car, view, travel, True, travel if same and view.load < FULL_KG else None)
        same = self.requests.get((floor, travel))
        if same is not None and view.load < FULL_KG:
            return self._open(car, view, travel, True, travel)
        if same is not None and same.owner == car:
            same.owner = None
        if not self._has_ahead(car, view, travel):
            other = self.requests.get((floor, reverse(travel)))
            if other is not None and view.load < FULL_KG:
                return self._open(car, view, travel, True, reverse(travel))
        if self._has_ahead(car, view, travel) and 1 <= floor + view.moving <= TOP:
            return 'CONTINUE'
        park = self.parking[car]
        if (not self._has_work(car) and park is not None and
                in_front(floor, park, travel) and 1 <= floor + view.moving <= TOP):
            return 'CONTINUE'
        self.parking[car] = None
        return 'HALT'

    def when_idle(self, t, car, view):
        floor = view.floor
        if self.offline[car]:
            targets = self.destinations[car] | self.executive[car]
            if floor in targets:
                return self._open(car, view, self.heading[car], False)
            return self._start_targets(car, view, targets)
        if self.executive[car]:
            if floor in self.executive[car]:
                return self._open(car, view, self.heading[car], False)
            return self._start_targets(car, view, self.executive[car])
        mission = self._pickup_mission(car)
        if mission is not None:
            if floor == mission.floor:
                return self._open(car, view, self.heading[car], False, mission.direction)
            return self._start_targets(car, view, {mission.floor})
        if floor in self.destinations[car]:
            return self._open(car, view, self.heading[car], False)
        here = [r for r in self.requests.values() if r.floor == floor and view.load < FULL_KG]
        if here:
            if len({r.direction for r in here}) == 2 and not self.destinations[car]:
                return self._open(car, view, self.heading[car], False, NONE)
            mine = [r for r in here if r.owner == car]
            request = min(mine or here, key=lambda r: (r.owner != car, r.first, r.direction))
            return self._open(car, view, self.heading[car], False, request.direction)
        targets = self._route_targets(car, view)
        if targets:
            return self._start_targets(car, view, targets)
        if floor == LOBBY and view.count == 0 and t < self.lobby_burst_until:
            return self._open(car, view, self.heading[car], False, UP)
        park = self.parking[car]
        if park is not None and park != floor:
            direction = towards(floor, park)
            self.heading[car] = direction
            return direction
        self.heading[car] = NONE
        return 'WAIT'

    def _start_targets(self, car, view, targets):
        targets = set(targets)
        targets.discard(view.floor)
        if not targets:
            return 'WAIT'
        direction = self.heading[car]
        if not any(in_front(view.floor, f, direction) for f in targets):
            direction = towards(view.floor, min(targets, key=lambda f: (abs(f - view.floor), f)))
        if direction == NONE:
            return 'WAIT'
        self.heading[car] = direction
        return direction

    def door_open(self, t, car, view):
        if self.offline[car] or self.executive[car]:
            return 'CLOSE'
        if (self.mode == 'UPPEAK' and view.floor == LOBBY and
                view.indicator in (UP, NONE) and 0 < view.count and
                view.load < FULL_KG and view.door_ticks < 5):
            return 'HOLD'
        return 'CLOSE'

    def display(self, t, car, view):
        arrow = '▲' if view.moving > 0 else '▼' if view.moving < 0 else '·'
        if self.offline[car]:
            status = '检修'
        elif self.executive[car] or self._pickup_mission(car):
            status = '贵宾'
        elif view.load >= FULL_KG:
            status = '满载'
        elif self.mode == 'UPPEAK':
            status = '早高峰'
        elif view.state in ('OPENING', 'OPEN', 'CLOSING'):
            status = '开门'
        else:
            status = '运行' if view.state == 'MOVING' else '待机'
        return ('%s %02d %s %s %d%%' %
                (view.name, view.floor, arrow, status, min(100, view.load // 10)))[:24]
