# -*- coding: utf-8 -*-
"""三梯群控干净版（独立编写）。

设计总览：
- 全局厅外呼叫簿：同一 (楼层, 方向) 只留一条，记录首按/最近按时间与 VIP 标记；
  车在本层按方向灯开门即销账。误按（HALLBTN 幽灵呼叫）不会造成错误，车到层开门
  没人上，灯由引擎熄灭，呼叫自然销账。
- 每部车一份车内登记（乘客上车按出的目的层）与一份派梯目标（指派给本车的厅外呼叫）。
- 行车用经典 LOOK 集选：沿当前方向把车内登记与顺路同向厅外呼叫办完，前方没事再掉头；
  报站永远等于实际楼层，方向灯只在真有后续任务时打方向，否则打 NONE。
- 派梯：每个 tick 对未指派的厅外呼叫按 ETA（距离 + 门/停靠开销 + 满载/掉头惩罚）打分，
  指派给最优车；每 60 秒还没人接的呼叫允许第二辆车增援，谁先到谁销账。
- 报修车：只下不上，开门打 OUT 灯，并把名下厅外呼叫全部放回待派池；修好即恢复。
- VIP（20 楼老板）：普通乘客的 20 楼请求一律忽略；老板厅外呼叫按最高优先级派车，
  老板在车中时该车只停老板相关楼层（直达），途中不接普通厅外呼叫。
- 早高峰（UPPEAK）：空闲车优先回大堂待命，保证大堂持续有车接人。
- 满载（剩余载重不足 120kg）不再为厅外呼叫开门，只响应车内登记。
"""
from __future__ import annotations

TOP = 20
LOBBY = 1
BOSS = 20
N_CARS = 3
CAPACITY = 1000
MAX_RIDER = 120
SKIP_LOAD = CAPACITY - MAX_RIDER          # 剩余空间不足一人 -> 视为满载
BACKUP_AFTER = 60                         # 呼叫等这么久仍未被接走 -> 增援第二辆车
REASSIGN_HYSTERESIS = 8                   # 改派需要的 ETA 优势（秒），防两车抢单
UP, DOWN, NONE, OUT = 'UP', 'DOWN', 'NONE', 'OUT'


def _dir_to(a, b):
    if b > a:
        return UP
    if b < a:
        return DOWN
    return NONE


class _Hall:
    __slots__ = ('floor', 'direction', 'first_t', 'last_t', 'vip', 'owners', 'served_t')

    def __init__(self, t, floor, direction, vip):
        self.floor = floor
        self.direction = direction
        self.first_t = t
        self.last_t = t
        self.vip = vip
        self.owners = set()                # 负责接的车编号集合
        self.served_t = None               # 被开门销账的时刻


class _Car:
    __slots__ = ('index', 'car_calls', 'vip_car_calls', 'hall_targets', 'withdrawn',
                 'vip_onboard', 'vip_dest', 'heading')

    def __init__(self, index):
        self.index = index
        self.car_calls = set()             # 车内登记的普通/全部目的层
        self.vip_car_calls = set()         # 车内老板目的层
        self.hall_targets = set()          # 指派给本车的厅外呼叫 (floor, dir)
        self.withdrawn = False             # 报修中（只下不上）
        self.vip_onboard = False
        self.vip_dest = None
        self.heading = NONE                # 最近一次服务方向


class Controller:
    # ------------------------------------------------------------ 生命周期
    def on_start(self, views):
        self.cars = [_Car(i) for i in range(N_CARS)]
        self.halls = {}                     # (floor, dir) -> _Hall
        self.mode = 'NORMAL'
        self.now = 0

    # ------------------------------------------------------------ 事件
    def on_hall_call(self, t, floor, direction, vip, views):
        # 几何/权限过滤：1 楼 DOWN、20 楼 UP 不存在；20 楼普通按钮是误按
        if direction not in (UP, DOWN):
            return
        if floor < LOBBY or floor > TOP:
            return
        if floor == LOBBY and direction == DOWN:
            return
        if floor == BOSS and direction == UP:
            return
        if floor == BOSS and not vip:
            return
        key = (floor, direction)
        h = self.halls.get(key)
        if h is None:
            h = _Hall(t, floor, direction, vip)
            self.halls[key] = h
        else:
            h.last_t = t
            if vip:
                h.vip = True

    def on_car_call(self, t, car, floor, vip, views):
        if floor < LOBBY or floor > TOP:
            return
        # 20 楼门禁：非 VIP 的车内登记直接忽略
        if floor == BOSS and not vip:
            return
        c = self.cars[car]
        if vip:
            c.vip_car_calls.add(floor)
            c.vip_onboard = True
            c.vip_dest = floor
        else:
            c.car_calls.add(floor)

    def on_maintenance(self, t, car, on, views):
        c = self.cars[car]
        c.withdrawn = bool(on)
        if on:
            # 名下厅外呼叫全部释放回待派池（清掉 owner），由其他车重新认领
            for key in list(c.hall_targets):
                c.hall_targets.discard(key)
                h = self.halls.get(key)
                if h is not None:
                    h.owners.discard(car)
        else:
            # 修好后重新参与派梯
            pass

    def on_mode(self, t, mode, views):
        self.mode = mode

    def on_tick(self, t, views):
        self.now = t
        self._reap_served()
        self._dispatch(t, views)

    # ------------------------------------------------------------ 厅外簿维护
    def _reap_served(self):
        # 开门销账在 motion 决策里做；这里只清理残留（灯被引擎熄灭后重按会重新建档）
        dead = [k for k, h in self.halls.items()
                if h.served_t is not None and self.now - h.served_t > 2]
        for k in dead:
            del self.halls[k]

    def _active_halls(self):
        return [h for h in self.halls.values() if h.served_t is None]

    # ------------------------------------------------------------ 派梯
    def _car_busy(self, c):
        return bool(c.car_calls or c.vip_car_calls or c.hall_targets)

    def _eta(self, c, view, h):
        """粗略 ETA（秒）：沿当前 LOOK 方向绕到呼叫层的层数 *2 + 停靠开销。"""
        if c.withdrawn:
            return None
        f, target, d = view.floor, h.floor, h.direction
        dist = abs(f - target)
        # 顺路判定：车在跑/有方向且呼叫在前方且方向一致 -> 直走
        heading = view.moving
        if heading > 0:
            hd = UP
        elif heading < 0:
            hd = DOWN
        else:
            hd = c.heading if c.heading in (UP, DOWN) else NONE
        on_way = False
        if hd == UP and target > f and d == UP:
            on_way = True
        elif hd == DOWN and target < f and d == DOWN:
            on_way = True
        eta = dist * 2
        if not on_way:
            # 掉头/反向：要先办完前方任务，加一份惩罚
            eta += 6
        # 已背任务：每个目标加一次停靠开销
        eta += 4 * (len(c.hall_targets) + len(c.car_calls) + len(c.vip_car_calls))
        # 载重惩罚：越满越不适合再接
        eta += 12 * (view.load / float(CAPACITY))
        if view.load >= SKIP_LOAD:
            eta += 30
        # 早高峰：低区的车优先接大堂呼叫，让空梯尽快回补大堂
        if self.mode == 'UPPEAK' and h.floor == LOBBY and view.floor <= 4:
            eta -= 12
        # VIP 在车上的车不接普通厅外呼叫（直达）
        if c.vip_onboard and not h.vip:
            eta += 600
        # 老板呼叫给非满车小加成（优先空闲/近车）
        if h.vip:
            eta -= 4
        return eta

    def _dispatch(self, t, views):
        actives = self._active_halls()
        # 报修车兜底释放
        for c in self.cars:
            if c.withdrawn and c.hall_targets:
                for key in list(c.hall_targets):
                    c.hall_targets.discard(key)
                    h = self.halls.get(key)
                    if h is not None:
                        h.owners.discard(c.index)
        # 逐条呼叫选车：每 tick 连续再平衡，避免满载车/绕远车抱着呼叫不放
        for h in sorted(actives, key=lambda x: (not x.vip, x.first_t)):
            etas = []
            for c in self.cars:
                if c.withdrawn:
                    continue
                eta = self._eta(c, views[c.index], h)
                if eta is not None:
                    etas.append((eta, c.index))
            if not etas:
                h.owners = {i for i in h.owners if not self.cars[i].withdrawn}
                continue
            etas.sort()
            best_eta, best = etas[0]
            owners = {i for i in h.owners if not self.cars[i].withdrawn}
            if not owners:
                h.owners = {best}
                continue
            owner_eta = min(e for e, i in etas if i in owners) if any(i in owners for _, i in etas) else 10 ** 9
            # 明显更优才改派（迟滞防抖动）
            if best not in owners and best_eta + REASSIGN_HYSTERESIS < owner_eta:
                h.owners = {best}
            else:
                h.owners = owners
                # 等待过久再增援一辆，谁先到谁销账
                if (t - h.first_t >= BACKUP_AFTER and len(h.owners) < 2 and best not in h.owners):
                    h.owners.add(best)
        # 每 tick 从呼叫簿重建各车任务表，保证严格一致
        for c in self.cars:
            c.hall_targets = set()
        for h in actives:
            for i in h.owners:
                if not self.cars[i].withdrawn:
                    self.cars[i].hall_targets.add((h.floor, h.direction))

    # ------------------------------------------------------------ 行车决策
    def _hall_at(self, floor, direction=None):
        for d in ((direction,) if direction else (UP, DOWN)):
            h = self.halls.get((floor, d))
            if h is not None and h.served_t is None:
                return h
        return None

    def _targets_of(self, c):
        """本车当前所有要去的楼层（车内登记 + 指派厅外呼叫 + 老板目的层）。"""
        fs = set(c.car_calls) | set(c.vip_car_calls)
        fs |= {f for (f, _d) in c.hall_targets}
        return fs

    def _hall_stop_ok(self, c, view, floor, d):
        """行驶中在 floor 是否为厅外呼叫开门（含满载/权限/报修判断）。"""
        if c.withdrawn:
            return False
        if view.load >= SKIP_LOAD:
            return False
        h = self._hall_at(floor, d)
        if h is None:
            return False
        if floor == BOSS and not h.vip:
            return False
        # VIP 专车不接普通呼叫
        if c.vip_onboard and not h.vip:
            return False
        return True

    def _consume_hall(self, t, c, floor, indicator):
        """开门时按方向灯销掉本层厅外呼叫（与引擎熄灯语义一致）。"""
        dirs = (UP, DOWN) if indicator == NONE else (indicator,)
        for d in dirs:
            h = self.halls.get((floor, d))
            if h is not None and h.served_t is None:
                h.served_t = t
                h.owners.clear()
        c.hall_targets = {k for k in c.hall_targets
                          if not (k[0] == floor and (indicator == NONE or k[1] == indicator))}

    def _indicator_for(self, c, view, floor, moving_dir):
        """开门方向灯：前方同方向还有任务 -> 打方向；否则看本层呼叫方向；都没有 -> NONE。
        报修车由调用方直接给 OUT。"""
        targets = self._targets_of(c)
        if moving_dir == UP and any(x > floor for x in targets):
            return UP
        if moving_dir == DOWN and any(x < floor for x in targets):
            return DOWN
        # 本层两个方向都有呼叫且车没满载 -> NONE 两边都接
        h_up = self._hall_at(floor, UP)
        h_dn = self._hall_at(floor, DOWN)
        if h_up is not None and h_dn is not None and view.load < SKIP_LOAD and not c.withdrawn:
            return NONE
        if h_dn is not None:
            return DOWN
        if h_up is not None:
            return UP
        # 纯车内登记停车：按剩余目的层给灯，没有就 NONE
        if any(x > floor for x in targets):
            return UP
        if any(x < floor for x in targets):
            return DOWN
        return NONE

    def at_floor(self, t, car, view):
        c = self.cars[car]
        floor = view.floor
        moving_dir = UP if view.moving > 0 else DOWN
        # 报修车：只响应车内登记，开门打 OUT
        if c.withdrawn:
            if floor in c.car_calls or floor in c.vip_car_calls:
                c.car_calls.discard(floor)
                c.vip_car_calls.discard(floor)
                if floor == c.vip_dest:
                    c.vip_onboard, c.vip_dest = False, None
                return ('STOP', floor, OUT)
            # 前方还有车内目的就继续，否则 HALT 等人
            targets = set(c.car_calls) | set(c.vip_car_calls)
            if moving_dir == UP and any(x > floor for x in targets):
                return 'CONTINUE'
            if moving_dir == DOWN and any(x < floor for x in targets):
                return 'CONTINUE'
            if targets:
                return 'HALT'
            return 'HALT'
        # 老板在车：直达，只停老板目的层（以及车内登记里老板自己的层）
        if c.vip_onboard:
            if floor in c.vip_car_calls:
                c.vip_car_calls.discard(floor)
                ind = self._indicator_for(c, view, floor, moving_dir)
                self._consume_hall(t, c, floor, NONE)  # 老板层开门不接普通单，仅清老板呼叫
                if floor == c.vip_dest:
                    c.vip_onboard, c.vip_dest = False, None
                return ('STOP', floor, ind if floor == BOSS else NONE)
            return 'CONTINUE' if self._ahead(c, floor, moving_dir) else 'HALT'
        # 普通车：车内登记必停
        car_stop = floor in c.car_calls
        hall_stop = self._hall_stop_ok(c, view, floor, moving_dir)
        if car_stop or hall_stop:
            c.car_calls.discard(floor)
            ind = self._indicator_for(c, view, floor, moving_dir)
            self._consume_hall(t, c, floor, ind)
            return ('STOP', floor, ind)
        # 前方没事就停车（防越界由引擎兜底，这里自己 HALT）
        if not self._ahead(c, floor, moving_dir):
            return 'HALT'
        return 'CONTINUE'

    def _ahead(self, c, floor, d):
        targets = self._targets_of(c)
        if c.withdrawn:
            targets = set(c.car_calls) | set(c.vip_car_calls)
        if d == UP:
            return any(x > floor for x in targets)
        return any(x < floor for x in targets)

    def when_idle(self, t, car, view):
        c = self.cars[car]
        floor = view.floor
        # 1) 本层就能开的门
        if not c.withdrawn:
            # 老板在车：先直奔目的层
            if c.vip_onboard and c.vip_dest is not None:
                if floor == c.vip_dest:
                    c.vip_car_calls.discard(floor)
                    c.vip_onboard, c.vip_dest = False, None
                    self._consume_hall(t, c, floor, NONE)
                    return ('OPEN', floor, NONE)
                return UP if c.vip_dest > floor else DOWN
            # 车内登记在本层
            if floor in c.car_calls or floor in c.vip_car_calls:
                c.car_calls.discard(floor)
                c.vip_car_calls.discard(floor)
                ind = self._indicator_for(c, view, floor, c.heading if c.heading in (UP, DOWN) else NONE)
                self._consume_hall(t, c, floor, ind)
                return ('OPEN', floor, ind)
            # 本层厅外呼叫（方向匹配且能上）
            for d in (UP, DOWN):
                h = self._hall_at(floor, d)
                if h is None:
                    continue
                if floor == BOSS and not h.vip:
                    continue
                if view.load >= SKIP_LOAD:
                    continue
                ind = self._indicator_for(c, view, floor, d)
                self._consume_hall(t, c, floor, ind)
                return ('OPEN', floor, ind)
        else:
            # 报修车本层有车内登记 -> OUT 开门下人
            if floor in c.car_calls or floor in c.vip_car_calls:
                c.car_calls.discard(floor)
                c.vip_car_calls.discard(floor)
                if floor == c.vip_dest:
                    c.vip_onboard, c.vip_dest = False, None
                return ('OPEN', floor, OUT)
        # 2) 需要移动：选下一个目标楼层
        target = self._next_target(c, view)
        # 早高峰疏运：空载且车上无登记的车，在高区直接回大堂补位（楼上呼叫交给其余车）
        if (self.mode == 'UPPEAK' and not c.withdrawn and view.count == 0
                and not c.car_calls and not c.vip_car_calls and floor > 3
                and self._hall_at(LOBBY, UP) is not None):
            c.heading = DOWN
            return DOWN
        if target is None or target == floor:
            # 本层目标暂时处理不了（满载/权限）或无目标：待机，不发非法方向
            if target == floor:
                return 'WAIT'
            # 3) 待机策略
            return self._park(c, view)
        d = _dir_to(floor, target)
        if d == NONE:
            return 'WAIT'
        c.heading = d
        return d

    def _next_target(self, c, view):
        if c.withdrawn:
            fs = set(c.car_calls) | set(c.vip_car_calls)
        else:
            fs = self._targets_of(c)
        if not fs:
            return None
        floor = view.floor
        # 沿当前方向先扫前方
        hd = c.heading if c.heading in (UP, DOWN) else None
        if hd == UP:
            ahead = sorted(x for x in fs if x > floor)
            if ahead:
                return ahead[0]
            behind = sorted(x for x in fs if x < floor)
            if behind:
                return behind[-1]
        elif hd == DOWN:
            ahead = sorted(x for x in fs if x < floor)
            if ahead:
                return ahead[-1]
            behind = sorted(x for x in fs if x > floor)
            if behind:
                return behind[0]
        # 无方向：取最近目标
        return min(fs, key=lambda x: (abs(x - floor), x))

    def _park(self, c, view):
        """没活干时的待机：早高峰回大堂；平时按车号分区待命（低/中/高），避免三车挤一起。"""
        c.heading = NONE
        if c.withdrawn:
            return 'WAIT'
        if self.mode == 'UPPEAK':
            if view.floor != LOBBY:
                return DOWN
            return 'WAIT'
        # 分区待机：A 守低区(偏大堂)、B 守中区、C 守高区；20 楼不作为待命点
        zone = (LOBBY, 8, 14)[c.index]
        if view.floor != zone:
            return _dir_to(view.floor, zone)
        return 'WAIT'

    def door_open(self, t, car, view):
        # 引擎已保证最后一人进出后至少再等 2 秒；人走完即关，最稳妥也最快释放运力。
        return 'CLOSE'

    def display(self, t, car, view):
        c = self.cars[car]
        arrow = {'UP': '▲', 'DOWN': '▼'}.get(
            UP if view.moving > 0 else (DOWN if view.moving < 0 else c.heading), ' ')
        if c.withdrawn:
            tag = '报修'
        elif c.vip_onboard:
            tag = '专梯'
        elif view.load >= SKIP_LOAD:
            tag = '满载'
        elif view.count:
            tag = '载客'
        else:
            tag = '空闲'
        pct = int(view.load * 100 / CAPACITY)
        return '%s%02d %s %d%%' % (arrow, view.floor, tag, pct)
