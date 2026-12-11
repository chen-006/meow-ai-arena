# -*- coding: utf-8 -*-
"""干净版调度核心。

一张"厅外召唤表"（楼层, 方向）→ {首次时间, 是否刷卡, 派给哪部车}，
每部车一份车内登记、一份老板目的层，以及报修 / 早高峰两个开关。
每秒对全部召唤重新估算到达时间，按"最早能到"派车；运动层集选：
路过同向召唤就停（不满载时），前方没事了就掉头接反向召唤。
"""

UP, DOWN, NONE, OUT = 'UP', 'DOWN', 'NONE', 'OUT'
TOP, LOBBY, BOSS = 20, 1, 20
FULL_KG = 800           # 达到该载重不再为厅外召唤停车
FLOOR_T = 2             # 走一层的秒数
STOP_T = 6              # 估算里每次中途停靠的代价
INF = 10 ** 9
LOBBY_HOLD = 6          # 平时大堂多开几秒（门已开的秒数上限）
LOBBY_HOLD_BUSY = 10    # 早高峰 / 大堂人群时
BACKUP_ETA = 120        # 备车要在这么多秒内能到大堂才派
CROWD_HOLD = 120        # 大堂"有人没挤上"之后，按人群模式调度多久


def _sgn(d):
    return 1 if d == UP else -1


def _toward(a, b):
    return UP if b > a else DOWN


def _opp(d):
    return DOWN if d == UP else UP


class Controller(object):

    def __init__(self):
        self.hall = {}                         # (楼层, 方向) -> [首次时间, 刷卡, 派给的车]
        self.cc = [set(), set(), set()]        # 车内登记
        self.boss_to = [set(), set(), set()]   # 车上老板的目的层
        self.fetch = [None, None, None]        # 正在专程去接的老板召唤 (楼层, 方向)
        self.dir = [None, None, None]          # 服务方向
        self.maint = [False, False, False]
        self.park = [None, None, None]         # 待机目标层
        self.peak = False
        self.views = None
        self.t = 0
        self.opened_at = [-1, -1, -1]        # 本次开门周期开始时间
        self.swept = [True, True, True]      # 本次关门是否已清理过开门期间的重按
        self.backup = None                   # 大堂人群时加派的第二部车
        self.crowd_until = -1                # 大堂上行排着一群人（关门时还有人没挤上）

    # ------------------------------------------------------------ 事件
    def on_start(self, views):
        self.views = views

    def on_hall_call(self, t, floor, direction, vip, views):
        self.views = views
        if floor == BOSS and not vip:
            return                              # 老板层没刷卡：不认
        key = (floor, direction)
        if key == (LOBBY, UP) and not vip:
            for i, v in enumerate(views):
                if v.floor == LOBBY and v.state == 'CLOSING' and v.indicator in (UP, NONE):
                    self.crowd_until = t + CROWD_HOLD
        rec = self.hall.get(key)
        if rec is None:
            self.hall[key] = [t, bool(vip), None]
        elif vip:
            rec[1] = True

    def on_car_call(self, t, car, floor, vip, views):
        self.views = views
        if floor == BOSS and not vip:
            return
        v = views[car]
        if v.floor == floor and v.state in ('OPENING', 'OPEN'):
            return                              # 门正开在这一层：按的人这次就会下车
        if not vip and v.state != 'OPEN' and floor not in self.cc[car]:
            # 真乘客都是上车那一刻（门开着）按的；行驶中 / 关着门新冒出来的楼层是乱按
            return
        if vip:
            self.boss_to[car].add(floor)
            if self.fetch[car] is not None and views[car].floor == self.fetch[car][0]:
                self.fetch[car] = None
        self.cc[car].add(floor)

    def on_maintenance(self, t, car, on, views):
        self.views = views
        self.maint[car] = bool(on)
        self.park[car] = None
        if on:
            self.fetch[car] = None
            for rec in self.hall.values():
                if rec[2] == car:
                    rec[2] = None

    def on_mode(self, t, mode, views):
        self.views = views
        self.peak = (mode == 'UPPEAK')

    def on_tick(self, t, views):
        self.t = t
        self.views = views
        for i, v in enumerate(views):
            if v.count == 0:
                # 车里没人：车内登记都是乱按或已失效
                self.cc[i].clear()
                self.boss_to[i].clear()
            if v.state == 'CLOSING' and not self.swept[i]:
                self.swept[i] = True
                self._drop_stale(i, v, t)
        self._assign(views)
        self._plan_parking(views)

    def _drop_stale(self, i, v, t):
        """门开着期间本层同向又被按了（多半是排队的人等满 60 秒重按），
        而关门时车还有空位，说明能上的都上了：这条召唤是旧的，撤掉。"""
        if v.indicator == OUT or v.load > 1000 - 120:
            return
        dirs = (UP, DOWN) if v.indicator == NONE else (v.indicator,)
        for d in dirs:
            rec = self.hall.get((v.floor, d))
            if rec is not None and not rec[1] and self.opened_at[i] <= rec[0] <= t - 1:
                del self.hall[(v.floor, d)]

    # ------------------------------------------------------------ 派梯
    def _usable(self, i):
        return not self.maint[i] and not self.boss_to[i]

    def _stops_of(self, i, skip=None):
        s = set(self.cc[i])
        for k, rec in self.hall.items():
            if rec[2] == i and k != skip:
                s.add(k[0])
        if self.fetch[i] is not None and self.fetch[i] != skip:
            s.add(self.fetch[i][0])
        if self.backup == i and (LOBBY, UP) in self.hall and skip != (LOBBY, UP):
            s.add(LOBBY)
        return s

    def _eta(self, i, f, d, v):
        pos = v.floor
        t0 = 0
        cd = self.dir[i]
        if v.state == 'MOVING':
            cd = UP if v.moving > 0 else DOWN
            pos = v.floor + v.moving
            t0 = 1
        elif v.state in ('OPENING', 'OPEN'):
            t0 = 4
        elif v.state == 'CLOSING':
            t0 = 2
        stops = self._stops_of(i, (f, d))
        if not stops:
            return t0 + FLOOR_T * abs(pos - f)
        if cd is None:
            near = min(stops, key=lambda s: (abs(s - pos), s))
            cd = _toward(pos, near) if near != pos else d
        s = _sgn(cd)

        def cnt(a, b, incl_b):
            lo, hi = min(a, b), max(a, b)
            n = 0
            for x in stops:
                if lo < x < hi or (incl_b and x == b and x != a):
                    n += 1
            return n

        if d == cd and (f - pos) * s >= 0:
            return t0 + FLOOR_T * abs(f - pos) + STOP_T * cnt(pos, f, False)
        ahead = [x for x in stops if (x - pos) * s >= 0]
        far = (max(ahead) if s > 0 else min(ahead)) if ahead else pos
        tt = t0 + FLOOR_T * abs(far - pos) + STOP_T * cnt(pos, far, True)
        if d != cd and (f - far) * (-s) >= 0:
            return tt + FLOOR_T * abs(far - f) + STOP_T * cnt(far, f, False)
        back = [x for x in stops if (x - far) * (-s) >= 0]
        far2 = (min(back) if s > 0 else max(back)) if back else far
        if (f - far2) * (-s) > 0:
            far2 = f
        tt += FLOOR_T * abs(far - far2) + STOP_T * cnt(far, far2, True)
        return tt + FLOOR_T * abs(far2 - f) + STOP_T * cnt(far2, f, False)

    def _assign(self, views):
        # 1) 老板召唤：专程派一部车去接
        for i in range(3):
            fk = self.fetch[i]
            if fk is not None and (fk not in self.hall or self.maint[i] or self.boss_to[i]):
                self.fetch[i] = None
        boss_calls = sorted((rec[0], k) for k, rec in self.hall.items() if rec[1])
        for _, k in boss_calls:
            if any(self.fetch[i] == k for i in range(3)):
                continue
            best, bc = None, INF
            for i, v in enumerate(views):
                if self.maint[i] or self.boss_to[i] or self.fetch[i] is not None:
                    continue
                if v.load >= FULL_KG:
                    continue
                c = self._eta(i, k[0], k[1], v) + 3 * v.count
                if c < bc:
                    best, bc = i, c
            if best is not None:
                self.fetch[best] = k
                self.hall[k][2] = best
        # 2) 普通召唤：按等待先后逐条派给最早能到的车
        order = sorted((rec[0], k) for k, rec in self.hall.items() if not rec[1])
        for _, k in order:
            rec = self.hall[k]
            cur = rec[2]
            rec[2] = None
            best, bc = None, INF
            for i, v in enumerate(views):
                if not self._usable(i) or self.fetch[i] is not None:
                    continue
                c = self._eta(i, k[0], k[1], v)
                c += 20.0 * v.load / 1000.0      # 重车到了多半也装不下几个人
                if v.load >= FULL_KG:
                    c += 300     # 满载车基本不派（除非别无选择）
                if i == cur:
                    c -= 3
                if c < bc:
                    best, bc = i, c
            rec[2] = best
        # 3) 平时大堂排着一群人（上一部车关门时还有人没挤上）：再派一部车去大堂
        self.backup = None
        lk = (LOBBY, UP)
        if not self.peak and self.t < self.crowd_until and lk in self.hall:
            first = self.hall[lk][2]
            best, bc = None, BACKUP_ETA
            for i, v in enumerate(views):
                if i == first or not self._usable(i) or self.fetch[i] is not None or v.load >= FULL_KG:
                    continue
                c = self._eta(i, LOBBY, UP, v)
                if c < bc:
                    best, bc = i, c
            self.backup = best

    # ------------------------------------------------------------ 待机
    def _plan_parking(self, views):
        free = []
        for i, v in enumerate(views):
            self.park[i] = None
            if self.maint[i] or self.boss_to[i] or self.fetch[i] is not None:
                continue
            if self.cc[i] or self._stops_of(i):
                continue
            if v.state not in ('IDLE', 'MOVING'):
                continue
            free.append(i)
        if not free:
            return
        if self.peak or self.t < self.crowd_until:
            for i in free:
                self.park[i] = LOBBY
            return
        n_ok = sum(1 for i in range(3) if not self.maint[i])
        slots = [LOBBY, 12, 6] if n_ok >= 3 else ([LOBBY, 10] if n_ok == 2 else [LOBBY])
        busy = [i for i in range(3) if i not in free and not self.maint[i]]
        # 忙着的车大致占掉离它最近的位置
        for i in busy:
            if len(slots) <= len(free):
                break
            fl = views[i].floor
            slots.remove(min(slots, key=lambda s: abs(s - fl)))
        slots = slots[:len(free)]
        left = list(free)
        for s in slots:
            if not left:
                break
            i = min(left, key=lambda j: (abs(views[j].floor - s), j))
            self.park[i] = s
            left.remove(i)

    # ------------------------------------------------------------ 运动
    def _targets(self, i):
        s = self._stops_of(i)
        return s

    def _ahead(self, floors, f, d):
        s = _sgn(d)
        return any((x - f) * s > 0 for x in floors)

    def _indicator(self, i, f, d):
        """在 f 层开门时该亮什么灯（d 为到站前的行驶方向，可为 None）。"""
        if self.maint[i]:
            return OUT
        if self.fetch[i] is not None and self.fetch[i][0] == f:
            return self.fetch[i][1]
        if f == TOP:
            return DOWN
        if f == LOBBY:
            return UP
        rest = self.cc[i] - {f}
        r_up = any(x > f for x in rest)
        r_dn = any(x < f for x in rest)
        if r_up and not r_dn:
            return UP
        if r_dn and not r_up:
            return DOWN
        if r_up and r_dn:
            return d or UP
        if d is not None and (f, d) in self.hall:
            return d
        others = self._stops_of(i) - {f}
        if d is not None and (f, _opp(d)) in self.hall:
            if not self._ahead(others, f, d):
                return _opp(d)
            return d
        if (f, UP) in self.hall and (f, DOWN) not in self.hall:
            return UP
        if (f, DOWN) in self.hall and (f, UP) not in self.hall:
            return DOWN
        if d is not None and self._ahead(others, f, d):
            return d
        return NONE

    def _open(self, i, f, ind):
        self.opened_at[i] = self.t
        self.swept[i] = False
        self.cc[i].discard(f)
        self.boss_to[i].discard(f)
        if ind in (UP, DOWN):
            self.hall.pop((f, ind), None)
            self.dir[i] = ind
        elif ind == NONE:
            self.hall.pop((f, UP), None)
            self.hall.pop((f, DOWN), None)
            self.dir[i] = None
        if self.fetch[i] is not None and self.fetch[i][0] == f and ind in (self.fetch[i][1], NONE):
            self.fetch[i] = None
        return ind

    def at_floor(self, t, i, view):
        f = view.floor
        d = UP if view.moving > 0 else DOWN
        if self.boss_to[i]:
            # 老板直达：只停老板目的层
            if f in self.boss_to[i]:
                return ('STOP', f, self._open(i, f, OUT if self.maint[i] else self._indicator(i, f, d)))
            if self._ahead(self.boss_to[i], f, d):
                return 'CONTINUE'
            return 'HALT'
        if self.maint[i]:
            if f in self.cc[i]:
                return ('STOP', f, self._open(i, f, OUT))
            return 'CONTINUE' if self._ahead(self.cc[i], f, d) else 'HALT'
        if self.fetch[i] is not None:
            ff, fd = self.fetch[i]
            if f == ff:
                return ('STOP', f, self._open(i, f, fd))
            if f in self.cc[i]:
                # 去接老板的路上只放车里的人下车，不接厅外召唤
                return ('STOP', f, self._open(i, f, OUT))
            return 'CONTINUE' if (ff - f) * _sgn(d) > 0 else 'HALT'
        full = view.load >= FULL_KG
        tg = self._targets(i)
        want = f in self.cc[i]
        if not full and (f, d) in self.hall:
            want = True
        ahead = self._ahead(tg - {f}, f, d)
        if not want and not ahead and not full and (f, _opp(d)) in self.hall:
            want = True
        if want:
            return ('STOP', f, self._open(i, f, self._indicator(i, f, d)))
        if ahead:
            return 'CONTINUE'
        pk = self.park[i]
        if pk is not None and (pk - f) * _sgn(d) > 0:
            return 'CONTINUE'
        return 'HALT'

    def when_idle(self, t, i, view):
        f = view.floor
        if view.count == 0:
            self.cc[i].clear()
            self.boss_to[i].clear()
        if self.boss_to[i]:
            if f in self.boss_to[i]:
                return ('OPEN', f, self._open(i, f, OUT if self.maint[i] else self._indicator(i, f, None)))
            tgt = min(self.boss_to[i], key=lambda x: (abs(x - f), x))
            self.dir[i] = _toward(f, tgt)
            return self.dir[i]
        if self.maint[i]:
            if f in self.cc[i]:
                return ('OPEN', f, self._open(i, f, OUT))
            if self.cc[i]:
                d = self.dir[i]
                if d is None or not self._ahead(self.cc[i], f, d):
                    tgt = min(self.cc[i], key=lambda x: (abs(x - f), x))
                    d = _toward(f, tgt)
                self.dir[i] = d
                return d
            return 'WAIT'
        if self.fetch[i] is not None:
            ff, fd = self.fetch[i]
            if f == ff:
                return ('OPEN', f, self._open(i, f, fd))
            if f in self.cc[i]:
                return ('OPEN', f, self._open(i, f, OUT))
            self.dir[i] = _toward(f, ff)
            return self.dir[i]
        tg = self._targets(i)
        d = self.dir[i]
        if d is not None and not self._ahead(tg - {f}, f, d) and not ((f, d) in self.hall):
            d = None
        ind = self._indicator(i, f, d)
        if f in self.cc[i] or (ind in (UP, DOWN) and (f, ind) in self.hall) or \
                (ind == NONE and ((f, UP) in self.hall or (f, DOWN) in self.hall)):
            if view.load < FULL_KG or f in self.cc[i]:
                return ('OPEN', f, self._open(i, f, ind))
        others = tg - {f}
        if others:
            if d is None or not self._ahead(others, f, d):
                if self.cc[i]:
                    rest = self.cc[i] - {f}
                    pool = rest if rest else others
                else:
                    pool = others
                tgt = min(pool, key=lambda x: (abs(x - f), x))
                d = _toward(f, tgt)
            self.dir[i] = d
            return d
        self.dir[i] = None
        pk = self.park[i]
        if pk is not None and pk != f:
            return _toward(f, pk)
        return 'WAIT'

    def door_open(self, t, i, view):
        # 大堂上行：已经有人上了车、还没装满时多等几秒，让后来的人直接走进来
        if view.floor == LOBBY and view.indicator in (UP, NONE) and not self.maint[i]                 and not self.boss_to[i] and view.count > 0 and view.load < FULL_KG:
            limit = LOBBY_HOLD_BUSY if (self.peak or t < self.crowd_until) else LOBBY_HOLD
            if view.door_ticks < limit:
                return 'HOLD'
        return 'CLOSE'

    # ------------------------------------------------------------ 屏显
    def display(self, t, i, view):
        if view.moving > 0:
            arrow = '^'
        elif view.moving < 0:
            arrow = 'v'
        else:
            arrow = {UP: '^', DOWN: 'v'}.get(self.dir[i], '-')
        if self.maint[i]:
            tag = 'MAINT'
        elif self.boss_to[i]:
            tag = 'VIP EXPRESS'
        elif self.fetch[i] is not None:
            tag = 'VIP PICKUP'
        elif view.load >= FULL_KG:
            tag = 'FULL'
        elif self.peak:
            tag = 'UPPEAK'
        elif view.count:
            tag = 'IN SERVICE'
        else:
            tag = 'IDLE'
        return ('%s %s%02d %s %d%%' % (view.name, arrow, view.floor, tag,
                                       min(100, view.load // 10)))[:24]
