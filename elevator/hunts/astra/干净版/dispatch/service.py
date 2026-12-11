"""从门口快照重建正在乘坐本梯的行程，并估计接到下一单的时间。"""
from collections import deque

LOBBY = (1, 1)
FULL = 800
ALL_FIT = 880                  # 额定载重扣掉单人最大重量


def sign(delta):
    return (delta > 0) - (delta < 0)


def lamp(direction):
    return 'UP' if direction > 0 else 'DOWN'


def admits(indicator, direction):
    return indicator in ('NONE', lamp(direction))


class Call:
    def __init__(self, now, vip):
        self.since = now
        self.vip = vip
        self.owner = -1
        self.bypasses = 0
        self.expected_at = now


class Lift:
    def __init__(self, view):
        self.snapshot = view
        self.maintenance = False
        self.payload = {}      # 确认登梯的重量按目的层累计，单独按下的内选为零
        self.first_card = {}
        self.direction = 0
        self.order = None
        self.home = 1
        self.last_busy = 0
        self.recent_buttons = deque()
        self.feeder = False
        self.visit = {}        # 这次开门实际响应了哪些厅呼
        self.entries = {1: 0, -1: 0}

    def sample(self, now, view):
        if not view.count:
            self.payload.clear()
            self.first_card.clear()
            self.recent_buttons.clear()
        if view.count or view.state in ('OPEN', 'OPENING', 'CLOSING'):
            self.last_busy = now
        self.snapshot = view

    def register(self, now, floor, card, view, boarding):
        if boarding:
            weight = view.load - self.snapshot.load
            self.payload[floor] = self.payload.get(floor, 0) + weight
            self.entries[sign(floor - view.floor)] += 1
        else:
            if not card and floor not in self.payload:
                while self.recent_buttons and now - self.recent_buttons[0][0] > 4:
                    self.recent_buttons.popleft()
                self.recent_buttons.append((now, floor))
                if len(self.recent_buttons) >= 3 and sum(self.payload.values()) >= view.load:
                    # 所有在车重量都已有去向，仅撤销本轮连按中没有登梯证据的楼层。
                    for _, suspect in self.recent_buttons:
                        if self.payload.get(suspect) == 0:
                            del self.payload[suspect]
                    return
            self.payload.setdefault(floor, 0)
        if card:
            self.first_card.setdefault(floor, now)

    def itinerary(self, view):
        floor = view.floor
        if self.first_card:
            first = min(self.first_card, key=self.first_card.get)
            step = sign(first - floor)
            if not step:
                return [floor]
            return sorted((f for f in self.first_card if 0 <= (f - floor) * step <= abs(first - floor)),
                          reverse=step < 0)
        floors = self.payload
        if self.maintenance or view.load >= FULL:
            floors = [f for f, weight in self.payload.items() if weight] or self.payload
        up = sorted(f for f in floors if f > floor)
        down = sorted((f for f in floors if f < floor), reverse=True)
        direction = self.direction
        if not direction and up and down:
            direction = sign((floor - down[0]) - (up[0] - floor))
        here = [floor] if floor in floors else []
        return here + (down + up if direction < 0 else up + down)


def pickup_seconds(lift, view, route, landing, vip):
    floor, step = landing
    pos = view.floor
    elapsed = {'OPENING': 6, 'OPEN': 4, 'CLOSING': 2}.get(view.state, 0)
    load = view.load
    for index, stop in enumerate(route):
        travel = sign(stop - pos)
        if not vip and load < FULL and step == travel and 0 <= (floor - pos) * step < abs(stop - pos):
            if pos != floor or (index == 0 and view.state != 'MOVING'):
                return elapsed + 2 * abs(floor - pos)
        elapsed += 2 * abs(stop - pos)
        load -= lift.payload.get(stop, 0)
        onward = sign(route[index + 1] - stop) if index + 1 < len(route) else 0
        if stop == floor and load < FULL and onward in (0, step):
            return elapsed
        pos = stop
        elapsed += 7 + max(1, (lift.payload.get(stop, 0) + 40) // 80)
    elapsed += 2 * abs(pos - floor)
    if view.moving and (not route or view.floor == floor) and sign(floor - view.floor) != view.moving:
        elapsed += 4
    return elapsed
