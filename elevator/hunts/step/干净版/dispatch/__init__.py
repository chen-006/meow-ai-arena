# -*- coding: utf-8 -*-
"""Independent collective elevator controller.

The controller keeps only public observations: latched landing calls, cabin
buttons, maintenance flags and the three hardware snapshots.  Landing work is
rescored every second; cars may also answer a compatible call while passing,
which keeps a bad assignment from turning into a missed passenger.
"""

UP = "UP"
DOWN = "DOWN"
NONE = "NONE"
OUT = "OUT"
TOP = 20
ROOM_LOAD = 1000
SOFT_FULL = 800
VIP_ROOM = 880


class Cabin:
    def __init__(self, number):
        self.number = number
        self.stops = set()
        self.card_stops = set()
        self.heading = NONE
        self.withdrawn = False
        self.idle_at = 0
        self.park_goal = None
        self.assigned = set()

    def work(self):
        return bool(self.stops or self.card_stops)


class Group:
    def __init__(self):
        self.cars = [Cabin(0), Cabin(1), Cabin(2)]
        self.landing = {}
        self.mode = "NORMAL"
        self.mode_since = 0
        self.clock = 0

    # ------------------------------------------------------------------
    # Events
    def on_start(self, views):
        self.clock = 0
        for car, view in zip(self.cars, views):
            car.idle_at = 0

    def on_hall_call(self, t, floor, direction, vip, views):
        if floor < 1 or floor > TOP or direction not in (UP, DOWN):
            return
        if floor == TOP and not vip:
            return
        if floor == 1 and direction == DOWN:
            return
        if floor == TOP and direction == UP:
            return
        key = (floor, direction)
        old = self.landing.get(key)
        if old is None:
            self.landing[key] = [t, bool(vip)]
        else:
            old[1] = old[1] or bool(vip)

    def on_car_call(self, t, car, floor, vip, views):
        if floor < 1 or floor > TOP:
            return
        if floor == TOP and not vip:
            return
        view = views[car]
        if floor == view.floor and view.state in ("OPENING", "OPEN", "CLOSING"):
            return
        self.cars[car].stops.add(floor)
        if vip:
            self.cars[car].card_stops.add(floor)

    def on_maintenance(self, t, car, on, views):
        self.cars[car].withdrawn = bool(on)
        if on:
            self.cars[car].park_goal = None

    def on_mode(self, t, mode, views):
        new_mode = mode if mode in ("NORMAL", "UPPEAK") else "NORMAL"
        if new_mode != self.mode:
            self.mode_since = t
        self.mode = new_mode
        for car in self.cars:
            car.park_goal = None

    def on_tick(self, t, views):
        self.clock = t
        for car, view in zip(self.cars, views):
            if view.state == "IDLE" and not car.work():
                if car.idle_at is None:
                    car.idle_at = t
            else:
                car.idle_at = None
        self._allocate(views)

    # ------------------------------------------------------------------
    # Assignment
    def _allocate(self, views):
        if not self.landing:
            return
        ordered = sorted(
            self.landing.items(),
            key=lambda item: (not item[1][1], item[1][0], item[0][0], item[0][1]),
        )
        for car in self.cars:
            car.assigned.clear()
        for key, info in ordered:
            floor, direction = key
            previous = info[2] if len(info) > 2 else None
            best = None
            best_cost = None
            for car, view in zip(self.cars, views):
                if car.withdrawn or car.card_stops:
                    continue
                if view.load >= SOFT_FULL and (not info[1] or view.load > VIP_ROOM):
                    continue
                cost = self._pickup_cost(car, view, floor, direction, info[0])
                if (self.mode == "UPPEAK" and self.clock - self.mode_since < 60
                        and (floor != 1 or direction != UP) and not info[1]):
                    cost += 24.0
                if car.number == previous:
                    cost -= 7.0
                cost += 2.4 * len(car.assigned)
                if best_cost is None or cost < best_cost:
                    best_cost = cost
                    best = car
            if len(info) == 2:
                info.append(None if best is None else best.number)
            else:
                info[2] = None if best is None else best.number
            if best is not None:
                best.assigned.add(key)
                if not info[1] and self.clock - info[0] >= 90:
                    second = None
                    second_cost = None
                    for car, view in zip(self.cars, views):
                        if car is best or car.withdrawn or car.card_stops or key in car.assigned:
                            continue
                        if any(self.landing[item][1] for item in car.assigned):
                            continue
                        if view.load >= SOFT_FULL:
                            continue
                        value = self._pickup_cost(car, view, floor, direction, info[0])
                        value += 2.4 * len(car.assigned)
                        if second_cost is None or value < second_cost:
                            second, second_cost = car, value
                    if second is not None and second_cost <= best_cost + 45:
                        second.assigned.add(key)

    def _pickup_cost(self, car, view, floor, direction, born):
        distance = abs(view.floor - floor)
        cost = distance * 2.0
        moving = UP if view.moving > 0 else DOWN if view.moving < 0 else NONE
        if moving == direction:
            if (floor - view.floor) * (1 if moving == UP else -1) >= 0:
                cost -= 5.0
                sign = 1 if moving == UP else -1
                between = sum(1 for f in car.stops if 0 < (f - view.floor) * sign < (floor - view.floor) * sign)
                between += sum(1 for f, d in car.assigned if 0 < (f - view.floor) * sign < (floor - view.floor) * sign)
                cost += 3.0 * between
            else:
                cost += 15.0
        elif moving != NONE:
            cost += 6.0
        cost += 22.0 * view.load / float(ROOM_LOAD)
        cost += 1.2 * len(car.stops)
        age = max(0, self.clock - born)
        cost -= min(18.0, age * 0.08)
        if car.number == 2 and floor >= 15:
            cost -= 1.5
        if car.number == 1 and 7 <= floor <= 14:
            cost -= 1.5
        if self.mode == "UPPEAK" and floor == 1 and direction == UP:
            cost -= 10.0
        return cost

    # ------------------------------------------------------------------
    # Motion helpers
    def _direction(self, car, view):
        if view.moving > 0:
            return UP
        if view.moving < 0:
            return DOWN
        return car.heading if car.heading in (UP, DOWN) else NONE

    def _has_ahead(self, car, floor, direction, include_landing=True):
        if direction == UP:
            if any(f > floor for f in car.stops):
                return True
            if include_landing and any(f > floor for f, d in car.assigned):
                return True
        elif direction == DOWN:
            if any(f < floor for f in car.stops):
                return True
            if include_landing and any(f < floor for f, d in car.assigned):
                return True
        return False

    def _nearest_target(self, car, floor):
        targets = set(car.stops)
        if car.card_stops:
            targets = set(car.card_stops)
        else:
            targets.update(f for f, d in car.assigned)
        targets.discard(floor)
        if not targets:
            return None
        preferred = car.heading
        if preferred == UP:
            ahead = [f for f in targets if f > floor]
            if ahead:
                return min(ahead)
        elif preferred == DOWN:
            ahead = [f for f in targets if f < floor]
            if ahead:
                return max(ahead)
        return min(targets, key=lambda f: (abs(f - floor), f))

    def _light(self, car, view, floor, travel, reason):
        if car.withdrawn:
            return OUT
        if car.card_stops:
            return OUT
        here_up = (floor, UP) in self.landing
        here_down = (floor, DOWN) in self.landing
        if reason == "hall":
            return travel if travel in (UP, DOWN) else (UP if here_up else DOWN)
        if travel in (UP, DOWN) and self._has_ahead(car, floor, travel, False):
            return travel
        if here_up and here_down:
            return NONE
        if here_up:
            return UP
        if here_down:
            return DOWN
        if travel in (UP, DOWN):
            return travel
        return NONE

    def _open(self, car, view, floor, travel, reason):
        light = self._light(car, view, floor, travel, reason)
        car.stops.discard(floor)
        car.card_stops.discard(floor)
        removed = []
        if light in (UP, DOWN):
            car.heading = light
            removed.append((floor, light))
        elif light == NONE:
            removed.append((floor, UP))
            removed.append((floor, DOWN))
        for key in removed:
            self.landing.pop(key, None)
            for other in self.cars:
                other.assigned.discard(key)
        car.park_goal = None
        return ("STOP" if view.moving else "OPEN", floor, light)

    # ------------------------------------------------------------------
    # Hardware callbacks
    def at_floor(self, t, car, view):
        car = self.cars[car]
        floor = view.floor
        travel = UP if view.moving > 0 else DOWN
        if car.withdrawn:
            if floor in car.stops:
                return self._open(car, view, floor, travel, "drop")
            if self._has_ahead(car, floor, travel, False):
                return "CONTINUE"
            return "HALT"
        if car.card_stops:
            if floor in car.card_stops:
                return self._open(car, view, floor, travel, "drop")
            if self._has_ahead(car, floor, travel, False):
                return "CONTINUE"
            return "HALT"
        if floor in car.stops:
            return self._open(car, view, floor, travel, "drop")
        if (floor, travel) in self.landing:
            call = self.landing[(floor, travel)]
            if view.load < SOFT_FULL or (call[1] and view.load <= VIP_ROOM):
                return self._open(car, view, floor, travel, "hall")
        if self._has_ahead(car, floor, travel, True):
            return "CONTINUE"
        if car.park_goal is not None and not car.work() and not car.assigned:
            toward = UP if car.park_goal > floor else DOWN if car.park_goal < floor else NONE
            if toward == travel:
                return "CONTINUE"
        return "HALT"

    def when_idle(self, t, car, view):
        car = self.cars[car]
        floor = view.floor
        if car.withdrawn:
            if floor in car.stops:
                return self._open(car, view, floor, NONE, "drop")
            target = self._nearest_target(car, floor)
            if target is None:
                return "WAIT"
            return self._go(car, floor, target)
        if car.card_stops:
            if floor in car.card_stops:
                return self._open(car, view, floor, NONE, "drop")
            target = self._nearest_target(car, floor)
            if target is None:
                return "WAIT"
            return self._go(car, floor, target)
        if floor in car.stops:
            return self._open(car, view, floor, car.heading, "drop")
        here = [d for d in (UP, DOWN) if (floor, d) in self.landing
                and (view.load < SOFT_FULL
                     or (self.landing[(floor, d)][1] and view.load <= VIP_ROOM))]
        if here:
            above = any(f > floor for f in car.stops)
            below = any(f < floor for f in car.stops)
            if above and not below:
                here = [d for d in here if d == UP]
            elif below and not above:
                here = [d for d in here if d == DOWN]
            if here:
                if car.heading in here:
                    direction = car.heading
                else:
                    direction = UP if UP in here else DOWN
                return self._open(car, view, floor, direction, "hall")
        target = self._nearest_target(car, floor)
        if target is not None:
            return self._go(car, floor, target)
        if car.park_goal is not None and car.park_goal != floor:
            return self._go(car, floor, car.park_goal)
        if car.idle_at is not None and t - car.idle_at >= 8:
            if self.mode == "UPPEAK":
                park = 1
            else:
                park = (1, 8, 15)[car.number]
            if park != floor:
                car.park_goal = park
                return self._go(car, floor, park)
        car.park_goal = None
        car.heading = NONE
        return "WAIT"

    def _go(self, car, floor, target):
        if target > floor:
            car.heading = UP
            return UP
        if target < floor:
            car.heading = DOWN
            return DOWN
        return "WAIT"

    def door_open(self, t, car, view):
        return "CLOSE"

    def display(self, t, car, view):
        car = self.cars[car]
        arrow = {UP: "UP", DOWN: "DN"}.get(self._direction(car, view), "--")
        state = "M" if car.withdrawn else "V" if car.card_stops else "R"
        return "%s %02d %s %d" % (arrow, view.floor, state, view.count)


class Controller(Group):
    pass
