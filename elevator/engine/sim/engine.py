"""电梯大楼模拟器（"硬件层"）。

这一层模拟物理世界：轿厢上下、开关门、乘客排队/上下梯、按钮和指示灯。
调度决策全部交给"控制器"（公司代码 dispatch/），本文件不可修改，裁判用的是同一份。

时间以 tick 计（1 tick = 1 秒），完全确定：同样的场景文件 + 同样的控制器代码 → 同样的结果。
"""
from __future__ import annotations

from collections import namedtuple

FLOORS = 20          # 1..20
LOBBY = 1
BOSS_FLOOR = 20
N_CARS = 3
CAR_NAMES = 'ABC'
CAPACITY = 1000      # kg
MOVE_TICKS = 2       # 走一层 2 秒
DOOR_TICKS = 2       # 开门 2 秒、关门 2 秒
DWELL_TICKS = 2      # 最后一个人进出后，门至少再开 2 秒
REPRESS_EVERY = 60   # 排在队首的乘客每等 60 秒再按一次厅外按钮；车里的人每 60 秒再按一次自己的楼层
DRAIN_TICKS = 1800   # 最后一个事件后最多再跑 30 分钟
STALL_TICKS = 600    # 最后一个事件之后，有人在等/在车里、却 600 秒没有任何人上下梯 → 记"停摆"

# 控制器看到的轿厢状态（只读快照）
CarView = namedtuple('CarView', 'index name floor moving state load count indicator door_ticks')

UP, DOWN, NONE, OUT = 'UP', 'DOWN', 'NONE', 'OUT'   # OUT = 停止服务灯：开门但谁也不上


class Passenger:
    __slots__ = ('pid', 'src', 'dst', 'weight', 'vip', 't_arrive', 't_board', 't_alight',
                 'car', 'alight_floor', 'last_press')

    def __init__(self, pid, t, src, dst, weight, vip):
        self.pid, self.t_arrive, self.src, self.dst, self.weight, self.vip = pid, t, src, dst, weight, vip
        self.t_board = self.t_alight = self.car = self.alight_floor = None
        self.last_press = t

    @property
    def direction(self):
        return UP if self.dst > self.src else DOWN


class Car:
    def __init__(self, i):
        self.i, self.name = i, CAR_NAMES[i]
        self.floor = LOBBY
        self.state = 'IDLE'        # IDLE / MOVING / OPENING / OPEN / CLOSING
        self.moving = 0            # +1 / -1 / 0
        self.progress = 0
        self.timer = 0
        self.riders = []
        self.indicator = NONE
        self.announce = None
        self.quiet = 0             # OPEN 状态下连续没人进出的秒数
        self.door_ticks = 0
        self.display = ''

    @property
    def load(self):
        return sum(p.weight for p in self.riders)

    def view(self):
        return CarView(self.i, self.name, self.floor, self.moving, self.state, self.load,
                       len(self.riders), self.indicator, self.door_ticks)


class ControllerCrash(Exception):
    pass


class Engine:
    def __init__(self, events, controller, record_frames=True):
        self.events = sorted(events, key=lambda e: e[0])   # 稳定排序：同一秒按文件顺序
        self.ctrl = controller
        self.cars = [Car(i) for i in range(N_CARS)]
        self.queues = {f: [] for f in range(1, FLOORS + 1)}   # 每层一条队（上下行混排，按到达顺序）
        self.lamps = set()                                     # (floor, dir) 亮着的厅外灯
        self.passengers = []
        self.log = []
        self.frames = [] if record_frames else None
        self.t = 0
        self.faults = 0
        self.crash = None
        self.last_transfer = 0
        self.stalled = False

    # ---------------- 记录 ----------------
    def emit(self, *parts):
        self.log.append(' '.join(str(p) for p in (self.t,) + parts))

    def call(self, name, *args):
        fn = getattr(self.ctrl, name)
        try:
            return fn(*args)
        except Exception as ex:   # 控制器抛异常 = 系统宕机
            raise ControllerCrash(f'{name}: {type(ex).__name__}: {ex}')

    # ---------------- 按钮与指示灯 ----------------
    def views(self):
        return tuple(c.view() for c in self.cars)

    def press_hall(self, floor, d, vip=False, who='-'):
        if (floor, d) not in self.lamps:
            self.lamps.add((floor, d))
            self.emit('LAMP', floor, d, 'ON')
        self.emit('HALLCALL', floor, d, 'VIP' if vip else '-', who)
        self.call('on_hall_call', self.t, floor, d, vip, self.views())

    def lamp_off(self, floor, d):
        if (floor, d) in self.lamps:
            self.lamps.discard((floor, d))
            self.emit('LAMP', floor, d, 'OFF')

    @staticmethod
    def compatible(p, floor, ind):
        return ind == NONE or (ind == UP and p.dst > floor) or (ind == DOWN and p.dst < floor)  # OUT：谁也不上

    # ---------------- 事件 ----------------
    def apply_event(self, ev):
        kind = ev[1]
        if kind == 'ARRIVE':
            _, _, pid, src, dst, w, vip = ev
            p = Passenger(pid, self.t, src, dst, w, vip)
            self.passengers.append(p)
            q = self.queues[src]
            if vip:   # 老板插队：排到所有普通乘客前面（在其他老板后面）
                k = 0
                while k < len(q) and q[k].vip:
                    k += 1
                q.insert(k, p)
            else:
                q.append(p)
            self.emit('ARRIVE', pid, src, dst, w, 'VIP' if vip else '-')
            d = p.direction
            # 门正开着、方向合适的电梯就在本层：直接走进去，不按按钮
            for c in self.cars:
                if c.floor == src and c.state in ('OPENING', 'OPEN') and self.compatible(p, src, c.indicator):
                    return
            if (src, d) not in self.lamps or vip:
                self.press_hall(src, d, vip, pid)
        elif kind == 'CARBTN':
            _, _, ci, floor = ev
            c = self.cars[ci]
            if not c.riders:
                self.emit('CARBTN', c.name, floor, 'IGNORED_EMPTY')
                return
            self.emit('CARBTN', c.name, floor)
            self.call('on_car_call', self.t, ci, floor, False, self.views())
        elif kind == 'HALLBTN':
            _, _, floor, d = ev
            self.press_hall(floor, d, False, 'button')
        elif kind == 'MAINT':
            _, _, ci, on = ev
            self.emit('MAINT', CAR_NAMES[ci], 'ON' if on else 'OFF')
            self.call('on_maintenance', self.t, ci, on, self.views())
        elif kind == 'MODE':
            self.emit('MODE', ev[2])
            self.call('on_mode', self.t, ev[2], self.views())

    def impatience(self):
        for f in range(1, FLOORS + 1):
            seen = set()
            for p in self.queues[f]:
                d = p.direction
                if d in seen:
                    continue
                seen.add(d)
                if self.t - p.last_press >= REPRESS_EVERY:
                    p.last_press = self.t
                    self.press_hall(f, d, p.vip, p.pid)
        # 车里的人：距离上车或上一次按满 60 秒，再按一次自己的楼层
        for c in self.cars:
            for p in c.riders:
                if self.t - p.last_press >= REPRESS_EVERY:
                    p.last_press = self.t
                    self.emit('REPRESS', c.name, p.pid, p.dst)
                    self.call('on_car_call', self.t, c.i, p.dst, p.vip, self.views())

    # ---------------- 一部电梯走一秒 ----------------
    def fault(self, c, msg):
        self.faults += 1
        self.emit('FAULT', c.name, msg)

    def start_open(self, c, announce, ind):
        if ind not in (UP, DOWN, NONE, OUT):
            self.fault(c, f'bad_indicator:{ind}')
            ind = NONE
        if not isinstance(announce, int) or not 1 <= announce <= FLOORS:
            self.fault(c, f'bad_announce:{announce}')
            announce = c.floor
        c.state, c.timer, c.moving = 'OPENING', DOOR_TICKS, 0
        c.indicator, c.announce = ind, announce
        self.emit('STOP', c.name, c.floor, 'ann=%d' % announce, 'ind=' + ind)
        if ind in (UP, NONE):
            self.lamp_off(c.floor, UP)
        if ind in (DOWN, NONE):
            self.lamp_off(c.floor, DOWN)

    def step_car(self, c):
        if c.state == 'MOVING':
            c.progress += 1
            if c.progress < MOVE_TICKS:
                return
            c.floor += c.moving
            c.progress = 0
            self.emit('ARRIVE_AT', c.name, c.floor)
            cmd = self.call('at_floor', self.t, c.i, c.view())
            op = cmd[0] if isinstance(cmd, tuple) and cmd else cmd
            if op == 'CONTINUE':
                nxt = c.floor + c.moving
                if not 1 <= nxt <= FLOORS:
                    self.fault(c, 'continue_past_end')
                    c.state, c.moving = 'IDLE', 0
                    self.emit('HALT', c.name, c.floor)
                return
            if op == 'STOP':
                self.start_open(c, cmd[1], cmd[2])
                return
            if op != 'HALT':
                self.fault(c, f'bad_cmd_at_floor:{cmd!r}')
            c.state, c.moving = 'IDLE', 0
            self.emit('HALT', c.name, c.floor)
            return
        if c.state == 'IDLE':
            cmd = self.call('when_idle', self.t, c.i, c.view())
            op = cmd[0] if isinstance(cmd, tuple) and cmd else cmd
            if op in ('UP', 'DOWN'):
                d = 1 if op == 'UP' else -1
                if not 1 <= c.floor + d <= FLOORS:
                    self.fault(c, 'move_past_end')
                    return
                c.state, c.moving, c.progress = 'MOVING', d, 0
                self.emit('DEPART', c.name, c.floor, op)
            elif op == 'OPEN':
                self.start_open(c, cmd[1], cmd[2])
            elif op != 'WAIT':
                self.fault(c, f'bad_cmd_idle:{cmd!r}')
            return
        if c.state == 'OPENING':
            c.timer -= 1
            if c.timer <= 0:
                c.state, c.quiet, c.door_ticks = 'OPEN', 0, 0
                self.emit('OPEN', c.name, c.floor)
            return
        if c.state == 'OPEN':
            c.door_ticks += 1
            if self.transfer_one(c):
                c.quiet = 0
                return
            c.quiet += 1
            if c.quiet < DWELL_TICKS:
                return
            cmd = self.call('door_open', self.t, c.i, c.view())
            op = cmd[0] if isinstance(cmd, tuple) and cmd else cmd
            if op == 'HOLD':
                return
            if op != 'CLOSE':
                self.fault(c, f'bad_cmd_door:{cmd!r}')
            c.state, c.timer = 'CLOSING', DOOR_TICKS
            self.emit('CLOSE', c.name, c.floor)
            # 没挤上去的人重新按灯
            left = {}
            for p in self.queues[c.floor]:
                if self.compatible(p, c.floor, c.indicator):
                    left.setdefault(p.direction, p)
            for d, p in left.items():
                if (c.floor, d) not in self.lamps:
                    p.last_press = self.t
                    self.press_hall(c.floor, d, p.vip, p.pid)
            return
        if c.state == 'CLOSING':
            c.timer -= 1
            if c.timer <= 0:
                c.state, c.indicator, c.door_ticks = 'IDLE', NONE, 0
                self.emit('CLOSED', c.name, c.floor)

    def transfer_one(self, c):
        # 先下后上，每人 1 秒
        for p in c.riders:
            if p.dst == c.announce:
                c.riders.remove(p)
                p.t_alight, p.alight_floor = self.t, c.floor
                self.last_transfer = self.t
                self.emit('ALIGHT', c.name, p.pid, c.floor, 'OK' if c.floor == p.dst else 'WRONG')
                return True
        q = self.queues[c.floor]
        load = c.load
        for p in q:
            if self.compatible(p, c.floor, c.indicator) and load + p.weight <= CAPACITY:
                q.remove(p)
                c.riders.append(p)
                p.t_board, p.car, p.last_press = self.t, c.i, self.t
                self.last_transfer = self.t
                self.emit('BOARD', c.name, p.pid, c.floor)
                self.call('on_car_call', self.t, c.i, p.dst, p.vip, self.views())
                return True
        return False

    # ---------------- 主循环 ----------------
    def pending(self):
        return any(p.t_alight is None for p in self.passengers)

    def run(self):
        ei = 0
        n_ev = len(self.events)
        last_ev = self.events[-1][0] if self.events else 0
        try:
            self.call('on_start', self.views())
            while True:
                while ei < n_ev and self.events[ei][0] <= self.t:
                    self.apply_event(self.events[ei])
                    ei += 1
                self.impatience()
                self.call('on_tick', self.t, self.views())
                for c in self.cars:
                    self.step_car(c)
                for c in self.cars:
                    s = self.call('display', self.t, c.i, c.view())
                    s = str(s)[:24]
                    if s != c.display:
                        c.display = s
                        self.emit('DISPLAY', c.name, repr(s))
                self.record_frame()
                if ei >= n_ev and not self.pending():
                    break
                if self.pending() and self.t - max(self.last_transfer, last_ev) >= STALL_TICKS:
                    self.stalled = True
                    self.emit('STALL')
                    break
                if self.t >= last_ev + DRAIN_TICKS:
                    break
                self.t += 1
        except ControllerCrash as ex:
            self.crash = str(ex)
            self.emit('CRASH', repr(self.crash))
            self.record_frame()
        return self.summary()

    def record_frame(self):
        if self.frames is None:
            return
        cars = []
        for c in self.cars:
            pos = c.floor + (c.moving * c.progress / MOVE_TICKS if c.state == 'MOVING' else 0)
            door = {'IDLE': 0, 'MOVING': 0, 'OPENING': 1, 'OPEN': 2, 'CLOSING': 1}[c.state]
            cars.append([round(pos, 2), door, len(c.riders), c.display, sum(1 for p in c.riders if p.vip)])
        q = []
        for f in range(1, FLOORS + 1):
            up = sum(1 for p in self.queues[f] if p.dst > f)
            dn = len(self.queues[f]) - up
            if up or dn:
                q.append([f, up, dn, sum(1 for p in self.queues[f] if p.vip)])
        self.frames.append([self.t, cars, q, sorted(self.lamps)])

    def summary(self):
        ps = self.passengers
        end = self.t
        ok = [p for p in ps if p.t_alight is not None and p.alight_floor == p.dst]
        wrong = [p for p in ps if p.t_alight is not None and p.alight_floor != p.dst]
        undelivered = [p for p in ps if p.t_alight is None]
        waits = [((p.t_board if p.t_board is not None else end) - p.t_arrive) for p in ps]
        journeys = [((p.t_alight if p.t_alight is not None else end) - p.t_arrive) for p in ps]
        n = max(1, len(ps))
        return {
            'passengers': len(ps),
            'delivered': len(ok),
            'wrong_floor': len(wrong),
            'undelivered': len(undelivered),
            'avg_wait': round(sum(waits) / n, 3),
            'max_wait': max(waits) if waits else 0,
            'avg_journey': round(sum(journeys) / n, 3),
            'faults': self.faults,
            'crash': self.crash,
            'stalled': self.stalled,
            'end_tick': end,
            'boss_avg_journey': round(sum(j for j, p in zip(journeys, ps) if p.vip) / max(1, sum(1 for p in ps if p.vip)), 3),
        }
