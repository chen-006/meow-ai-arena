"""三梯群控调度（第二轮干净版，独立实现）。

只使用硬件给的东西：四类按钮/模式回调 + 轿厢快照（楼层、方向、状态、载重、人数、方向灯）。

思路
----
1. 厅外呼叫按 (楼层, 方向) 登记成一张呼叫簿；派梯用"按 LOOK 扫掠顺序插入一次停靠"的
   粗略到达时间估计，加上迟滞，避免两部车来回抢同一条呼叫。
2. 车内目的层靠"上车/下车计数"精确记账：乘客上车时硬件一定会替他把真实目的层按一次，
   下车只可能发生在报站楼层。所以只要车上人数和已记账的目的层人数对得上，
   那些不是上车触发的按钮（车里乱按）就可以直接丢弃。
3. 20 楼门禁：没刷卡的 20 楼厅外按钮、没刷卡的 20 楼车内按钮一律不认。
4. 报修：只下不上（OUT 灯），不接新任务，名下厅外呼叫放回待派池；修好自动归队。
5. 满载（剩余空间装不下一个最重的人）不再为厅外呼叫停车。
6. 老板在车上时走专梯：只停车内目的层，不接厅外呼叫；老板的厅外呼叫优先派车。
7. 空闲车分区待机；早高峰全部回大堂，空车在大堂预开门迎客。
8. 厅外呼叫在一次门周期里一直留着（门开着时还能等后来的人、也能再叫帮手），
   关门那一刻才清账：能上来的人都上来了，剩下没挤上来的硬件会替他再按一次。
9. 所有回调出口都过一遍边界保护，绝不往 20 楼以上、1 楼以下发车，报站永远用实际楼层。
"""
from collections import deque

FLOORS = 20
LOBBY = 1
BOSS = 20
NCARS = 3
CAP = 1000
HEAVIEST = 120
FULL = CAP - HEAVIEST          # 880：再加一个人可能超载
UP, DOWN, NONE, OUT = 'UP', 'DOWN', 'NONE', 'OUT'
STOP_SEC = 7                   # 一次停靠（开关门 + 上下人）的粗略代价
PARK_FLOOR = (1, 7, 13)        # 平峰分区待机层
HYST = 9                       # 改派迟滞（秒）
MAX_HOLD = 8                   # 门口一直有人来时最多多开几秒门


def _compat(d, ind):
    """方向灯 ind 是否允许 d 方向的乘客上车。"""
    return ind == NONE or ind == d


class HallCall(object):
    __slots__ = ('floor', 'dir', 'first', 'last', 'vip', 'car', 'presses', 'queue', 'helpers',
                 'serving')

    def __init__(self, floor, d, t, vip):
        self.floor = floor
        self.dir = d
        self.first = t
        self.last = t
        self.vip = vip
        self.car = None
        self.presses = 1
        self.queue = 1          # 估计还在等的人数（按键次数扣掉不耐烦重按）
        self.helpers = []       # 一起去帮忙的车
        self.serving = None     # 正在这台车门口上下客


class CarState(object):
    __slots__ = ('idx', 'dest', 'vip_dest', 'vip', 'maint', 'dir', 'floor', 'load', 'count',
                 'prev_count', 'reg', 'open_floor', 'open_ind', 'open_load', 'boarded',
                 'stop_t', 'idle_t', 'park_goal')

    def __init__(self, idx):
        self.idx = idx
        self.dest = {}          # 楼层 -> 已知要去该层的乘客数
        self.vip_dest = {}      # 楼层 -> 已知要去该层的老板数
        self.vip = 0            # 车上老板数
        self.maint = False
        self.dir = 0
        self.floor = LOBBY
        self.load = 0
        self.count = 0
        self.prev_count = 0
        self.reg = 0
        self.open_floor = None
        self.open_ind = NONE
        self.open_load = 0
        self.boarded = 0
        self.stop_t = -999
        self.idle_t = 0
        self.park_goal = None


class Controller(object):
    def __init__(self):
        self.cars = [CarState(i) for i in range(NCARS)]
        self.hall = {}
        self.crowd = {}              # (楼层,方向) -> 上一趟没挤上去的人数估计
        self.mode = 'NORMAL'
        self.log = deque(maxlen=64)

    # ------------------------------------------------------------------ 事件
    def on_start(self, views):
        for i, v in enumerate(views):
            c = self.cars[i]
            c.floor, c.load, c.count, c.prev_count = v.floor, v.load, v.count, v.count
            c.dir = v.moving

    def on_hall_call(self, t, floor, direction, vip, views):
        if not 1 <= floor <= FLOORS:
            return
        if direction not in (UP, DOWN):
            return
        if floor == BOSS and (not vip or direction == UP):
            return                      # 老板层门禁：没刷卡不算
        if floor == LOBBY and direction == DOWN:
            return                      # 1 楼不会有下行
        key = (floor, direction)
        hc = self.hall.get(key)
        if hc is None:
            hc = HallCall(floor, direction, t, vip)
            self.hall[key] = hc
        else:
            if t - hc.last < 50:            # 不是不耐烦重按：又来一个人
                hc.queue += 1
            hc.last = t
            hc.presses += 1
            if vip:
                hc.vip = True
        left = self.crowd.pop(key, None)
        if left is not None and t - left[0] <= 20:
            hc.queue += left[1]

    def on_car_call(self, t, car, floor, vip, views):
        if not 0 <= car < NCARS or not 1 <= floor <= FLOORS:
            return
        if floor == BOSS and not vip:
            return                      # 车内乱按 20 楼，不认
        c = self.cars[car]
        v = views[car]
        delta = v.count - c.prev_count
        if delta > c.reg:               # 上车触发的那一次按键
            c.reg += 1
            c.dest[floor] = c.dest.get(floor, 0) + 1
            if vip:
                c.vip_dest[floor] = c.vip_dest.get(floor, 0) + 1
                c.vip += 1
            return
        # 不是上车触发的：要么是不耐烦重按（目的层早就记过），要么是乱按
        if c.dest.get(floor, 0) > 0:
            return
        known = 0
        for n in c.dest.values():
            known += n
        if v.count - known > 0:         # 还有人的目的层没记上，宁可多停一次
            c.dest[floor] = 1

    def on_maintenance(self, t, car, on, views):
        if not 0 <= car < NCARS:
            return
        c = self.cars[car]
        c.maint = bool(on)
        if c.maint:
            c.park_goal = None
            for hc in self.hall.values():
                if hc.car == car:
                    hc.car = None

    def on_mode(self, t, mode, views):
        if mode in ('NORMAL', 'UPPEAK'):
            self.mode = mode

    # ------------------------------------------------------------------ 每秒
    def on_tick(self, t, views):
        for i in range(NCARS):
            c = self.cars[i]
            v = views[i]
            if v.count < c.prev_count:
                f = v.floor                       # 有人在这一层下车
                n = c.dest.get(f, 0)
                if n > 0:
                    if n == 1:
                        del c.dest[f]
                    else:
                        c.dest[f] = n - 1
                m = c.vip_dest.get(f, 0)
                if m > 0:
                    if m == 1:
                        del c.vip_dest[f]
                    else:
                        c.vip_dest[f] = m - 1
                    c.vip = max(0, c.vip - 1)
            elif v.count > c.prev_count:
                c.boarded += 1                    # 有人在这一层上车
                if c.open_ind != OUT:
                    for d in (UP, DOWN):
                        hc = self.hall.get((v.floor, d))
                        if hc is not None and _compat(d, c.open_ind):
                            hc.queue = max(0, hc.queue - 1)
            c.prev_count = v.count
            c.reg = 0
            c.floor, c.load, c.count = v.floor, v.load, v.count
            if v.state == 'IDLE':
                c.open_floor = None
        self._assign(t)

    # ------------------------------------------------------------------ 运动
    def _targets(self, i):
        c = self.cars[i]
        tg = set(f for f, n in c.dest.items() if n > 0)
        for hc in self.hall.values():
            if hc.car == i or i in hc.helpers or hc.serving == i:
                tg.add(hc.floor)
        return tg

    def _light(self, f, mv, tg, su, sd):
        if su and sd:
            return NONE
        if su:
            return UP
        if sd:
            return DOWN
        up_ahead = any(x > f for x in tg)
        dn_ahead = any(x < f for x in tg)
        if mv > 0:
            return UP if up_ahead else (DOWN if dn_ahead else NONE)
        if mv < 0:
            return DOWN if dn_ahead else (UP if up_ahead else NONE)
        if up_ahead and not dn_ahead:
            return UP
        if dn_ahead and not up_ahead:
            return DOWN
        return NONE

    def _plan(self, i, c, f, mv, tg, load):
        """在这一层停不停？停的话方向灯打什么。"""
        riders = c.dest.get(f, 0) > 0
        if c.maint:
            return OUT if riders else None
        if c.vip > 0:                            # 专梯：只放人下车
            return self._light(f, mv, tg, False, False) if riders else None
        room = load < FULL
        up = (f, UP) in self.hall
        dn = (f, DOWN) in self.hall
        if mv > 0:
            ahead = any(x > f for x in tg)
            su, sd = up and room, dn and room and not ahead
        elif mv < 0:
            ahead = any(x < f for x in tg)
            su, sd = up and room and not ahead, dn and room
        else:
            su, sd = up and room, dn and room
        if su or sd:
            return self._light(f, mv, tg, su, sd)
        if riders:
            return self._light(f, mv, tg, False, False)
        return None

    def _begin(self, c, f, ind, t):
        c.open_floor = f
        c.open_ind = ind
        c.open_load = c.load
        c.boarded = 0
        c.stop_t = t
        if ind != OUT:
            for d in (UP, DOWN):
                hc = self.hall.get((f, d))
                if hc is not None and _compat(d, ind):
                    hc.serving = c.idx

    def at_floor(self, t, car, view):
        c = self.cars[car]
        f, mv = view.floor, view.moving
        c.floor, c.load, c.count, c.dir = f, view.load, view.count, mv
        tg = self._targets(car)
        ind = self._plan(car, c, f, mv, tg, view.load)
        if ind is not None:
            self._begin(c, f, ind, t)
            return ('STOP', f, ind)
        if mv > 0:
            if f >= FLOORS:
                return 'HALT'
            if any(x > f for x in tg) or (c.park_goal is not None and c.park_goal > f):
                return 'CONTINUE'
            return 'HALT'
        if mv < 0:
            if f <= LOBBY:
                return 'HALT'
            if any(x < f for x in tg) or (c.park_goal is not None and c.park_goal < f):
                return 'CONTINUE'
            return 'HALT'
        return 'HALT'

    def _busy_elsewhere(self):
        for hc in self.hall.values():
            if hc.floor != LOBBY:
                return True
        return False

    def _lobby_demand(self):
        for k in self.crowd:
            if k[0] == LOBBY:
                return True
        return False

    def when_idle(self, t, car, view):
        c = self.cars[car]
        f = view.floor
        c.floor, c.load, c.count, c.dir = f, view.load, view.count, 0
        tg = self._targets(car)
        if c.maint:
            if c.dest.get(f, 0) > 0:
                self._begin(c, f, OUT, t)
                return ('OPEN', f, OUT)
            ups = [x for x in c.dest if x > f]
            dns = [x for x in c.dest if x < f]
            if ups or dns:                      # 报修车也要把车上的人送完
                if ups and dns:
                    return 'DOWN' if (f - max(dns)) < (min(ups) - f) else 'UP'
                return 'UP' if ups else 'DOWN'
            return 'WAIT'
        ind = self._plan(car, c, f, 0, tg, view.load)
        if ind is not None:
            self._begin(c, f, ind, t)
            return ('OPEN', f, ind)
        ups = [x for x in tg if x > f]
        dns = [x for x in tg if x < f]
        if ups or dns:
            c.park_goal = None
            c.idle_t = t
            if ups and dns:
                return 'DOWN' if (f - max(dns)) < (min(ups) - f) else 'UP'
            return 'UP' if ups else 'DOWN'
        # 没活干
        if self.mode == 'UPPEAK' and f == LOBBY and view.count == 0 and not self._busy_elsewhere():
            self._begin(c, f, UP, t)             # 早高峰大堂预开门迎客
            return ('OPEN', f, UP)
        park = LOBBY if (self.mode == 'UPPEAK' or self._lobby_demand()) else PARK_FLOOR[car]
        if f == park:
            c.park_goal = None
            return 'WAIT'
        if t - c.idle_t < 3:
            return 'WAIT'
        c.park_goal = park
        if park > f:
            return 'UP' if f < FLOORS else 'WAIT'
        return 'DOWN' if f > LOBBY else 'WAIT'

    def door_open(self, t, car, view):
        c = self.cars[car]
        f = view.floor
        keys = [d for d in (UP, DOWN) if (f, d) in self.hall and _compat(d, c.open_ind)]
        if c.maint or c.open_ind == OUT:
            for d in keys:
                self.hall[(f, d)].serving = None
            return 'CLOSE'
        room = view.load < FULL
        waiting = any(self.hall[(f, d)].queue > 0 for d in keys)
        if room and waiting and c.boarded > 0 and t - c.stop_t < MAX_HOLD:
            return 'HOLD'                         # 门开着，还有人在往这边走
        if self.mode == 'UPPEAK' and f == LOBBY and view.count == 0 and not self._targets(car) \
                and t - c.stop_t < 14:
            return 'HOLD'                         # 大堂迎客
        if c.boarded > 0 and not room:
            for d in keys:                        # 装满了：关门时肯定有人没挤上来
                k = (f, d)
                old = self.crowd.get(k)
                n = c.boarded + (old[1] if old is not None and t - old[0] <= 60 else 0)
                self.crowd[k] = (t, n)
        for d in keys:
            hc = self.hall[(f, d)]
            hc.serving = None
            del self.hall[(f, d)]              # 剩下没挤上来的人，关门时硬件会替他再按一次
        return 'CLOSE'

    # ------------------------------------------------------------------ 派梯
    def _can_serve(self, i, hc, force=False):
        c = self.cars[i]
        if c.maint:
            return False
        if c.vip > 0 and not force:
            return False
        if c.load >= FULL and not force:
            return False
        return True

    def _eta(self, i, hc):
        c = self.cars[i]
        p, f = c.floor, hc.floor
        tg = self._targets(i)
        if c.dir == 0:
            n = sum(1 for x in tg if min(p, f) < x < max(p, f))
            return 2 * abs(f - p) + STOP_SEC * n + 2
        if c.dir > 0:
            if f >= p and hc.dir == UP:
                n = sum(1 for x in tg if p < x <= f)
                return 2 * (f - p) + STOP_SEC * n + 2
            top = max([p, f] + [x for x in tg if x > p])
            n = sum(1 for x in tg if p < x <= top)
            return 2 * (top - p) + 2 * (top - f) + STOP_SEC * n + 2
        if f <= p and hc.dir == DOWN:
            n = sum(1 for x in tg if f <= x < p)
            return 2 * (p - f) + STOP_SEC * n + 2
        bot = min([p, f] + [x for x in tg if x < p])
        n = sum(1 for x in tg if bot <= x < p)
        return 2 * (p - bot) + 2 * (f - bot) + STOP_SEC * n + 2

    def _assign(self, t):
        reserved = set()
        for hc in sorted(self.hall.values(), key=lambda h: (not h.vip, h.first, h.floor, h.dir)):
            self._assign_one(t, hc, reserved)

    def _assign_one(self, t, hc, reserved):
        if hc.serving is not None:
            if hc.queue >= 6:                 # 门口正有人上下客：排长队时再叫帮手
                cand = [i for i in range(NCARS)
                        if i != hc.serving and i not in reserved and self._can_serve(i, hc)]
                cand.sort(key=lambda i: self._eta(i, hc))
                hc.helpers = cand[:max(0, min(2, (hc.queue + 6) // 7 - 1))]
            return
        force = (t - hc.first) > 150
        if hc.car is not None and not self._can_serve(hc.car, hc, force):
            hc.car = None
        scored = []
        for i in range(NCARS):
            if not self._can_serve(i, hc, force):
                continue
            if i in reserved and not force:
                continue
            cost = self._cost(i, hc)
            scored.append((cost, i))
        if not scored:
            hc.helpers = []
            return
        scored.sort()
        best, bestc = scored[0][1], scored[0][0]
        if hc.car is None:
            hc.car = best
        elif best != hc.car:
            if bestc + (4 if hc.vip else HYST) < self._cost(hc.car, hc):
                hc.car = best
        # 排队人多时多派几部车一起去，别让一车人等 60 秒重按
        need = 1 if hc.vip else max(1, min(NCARS, (hc.queue + 4) // 5))
        hc.helpers = [i for _, i in scored if i != hc.car][:need - 1]

    def _cost(self, i, hc):
        cost = self._eta(i, hc)
        if hc.vip:
            cost *= 0.6
        return cost + self.cars[i].count * 2

    # ------------------------------------------------------------------ 屏显
    def display(self, t, car, view):
        c = self.cars[car]
        mv = view.moving
        arrow = '↑' if mv > 0 else ('↓' if mv < 0 else '·')
        if c.maint:
            tag = '检修'
        elif c.vip > 0:
            tag = '专梯'
        elif view.load >= FULL:
            tag = '满载'
        elif view.count:
            tag = '载客'
        elif view.state in ('OPENING', 'OPEN', 'CLOSING'):
            tag = '开门'
        elif self._targets(car):
            tag = '接客'
        else:
            tag = '待机'
        nxt = ''
        tg = self._targets(car)
        if tg:
            if mv >= 0:
                cand = [x for x in tg if x >= view.floor]
                nxt = str(min(cand)) if cand else str(max(tg))
            else:
                cand = [x for x in tg if x <= view.floor]
                nxt = str(max(cand)) if cand else str(min(tg))
        s = '%s %02d%s %s%s' % (view.name, view.floor, arrow, tag, ('→' + nxt) if nxt else '')
        if self.mode == 'UPPEAK' and tag == '待机':
            s += ' 高峰'
        return s[:24]
