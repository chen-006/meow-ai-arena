# -*- coding: utf-8 -*-
"""干净版群控：20 层 / 3 梯 / 老板层 20。

调度思路（独立实现）：
  * 厅外呼叫按 (楼层, 方向) 合并，方向灯按实际服务方向打，只销账本次真正
    服务的那个方向；
  * 每部梯用 LOOK 扫掠：先办完当前方向上的车内目的层和顺路厅呼，再掉头；
  * 派梯按预计到达时间 + 载重 + 已背任务 + 分区亲和打分，呼叫有等待老化；
  * 20 楼只认 VIP；VIP 在车上时直达到目的层，不中途接普通厅呼；
  * 报修梯只送车内乘客，开门亮 OUT，不再接新厅呼；
  * UPPEAK 时空闲梯回大堂，大堂上行方向短暂保持开门以凑满一趟；
  * 无活可干时按分区待机，避免三部梯挤在一起。
"""

UP = 'UP'
DOWN = 'DOWN'
NONE = 'NONE'
OUT = 'OUT'
DIRS = (UP, DOWN)

FLOORS = 20
LOBBY = 1
BOSS = 20
CAPACITY = 1000

# 厅呼停靠的载重线：再挤一个最轻的人也不划算时就不再为厅呼开门。
HALL_LOAD_LIMIT = 800
# 派梯/待机参数
REASSIGN_PERIOD = 4
IDLE_PARK_TICKS = 18
REASSIGN_MARGIN = 6.0


def opposite(direction):
    if direction == UP:
        return DOWN
    if direction == DOWN:
        return UP
    return NONE


def step(direction):
    return 1 if direction == UP else -1


def valid_call(floor, direction):
    if direction not in (UP, DOWN):
        return False
    if not 1 <= floor <= FLOORS:
        return False
    if floor == LOBBY and direction == DOWN:
        return False
    if floor == BOSS and direction == UP:
        return False
    return True


class HallCall(object):
    __slots__ = ('floor', 'direction', 'first_t', 'last_t', 'vip', 'assigned', 'assigned_t')

    def __init__(self, floor, direction, t, vip):
        self.floor = floor
        self.direction = direction
        self.first_t = t
        self.last_t = t
        self.vip = bool(vip)
        self.assigned = None
        self.assigned_t = -1

    @property
    def key(self):
        return (self.floor, self.direction)

    def age(self, t):
        return t - self.first_t


class Car(object):
    __slots__ = ('index', 'name', 'calls', 'vip_targets', 'vip_pickup', 'assigned',
                 'direction', 'maint', 'last_floor', 'idle_since', 'last_stop_t',
                 'last_stop_floor', 'door_count', 'door_load', 'park_target', 'lobby_run', 'travel_target')

    def __init__(self, index, name):
        self.index = index
        self.name = name
        self.calls = {}            # 车内登记：楼层 -> 首次按下时刻
        self.vip_targets = {}      # 车上老板目的层：楼层 -> 上车时刻
        self.vip_pickup = None     # 正在专程去接的老板厅呼 key
        self.assigned = set()      # 派给本梯的普通厅呼 key
        self.direction = NONE
        self.maint = False
        self.last_floor = LOBBY
        self.idle_since = 0
        self.last_stop_t = -1000
        self.last_stop_floor = -1
        self.door_count = 0
        self.door_load = 0
        self.park_target = None
        self.lobby_run = False
        self.travel_target = None

    def work(self):
        return bool(self.calls or self.vip_targets or self.vip_pickup or self.assigned)


class Controller(object):

    def __init__(self):
        self.halls = {}            # key -> HallCall
        self.cars = [Car(0, 'A'), Car(1, 'B'), Car(2, 'C')]
        self.mode = 'NORMAL'
        self.t = 0
        self.last_assign = -100
        self.last_reassign = -100

    # ================================================================ 事件
    def on_start(self, views):
        self.halls = {}
        self.cars = [Car(i, 'ABC'[i]) for i in range(3)]
        self.mode = 'NORMAL'
        self.t = 0
        for car, view in zip(self.cars, views):
            car.last_floor = view.floor
            car.idle_since = 0

    def on_hall_call(self, t, floor, direction, vip, views):
        self.t = t
        if not valid_call(floor, direction):
            return
        if floor == BOSS and not vip:
            return
        key = (floor, direction)
        call = self.halls.get(key)
        if call is None:
            self.halls[key] = HallCall(floor, direction, t, vip)
        else:
            call.last_t = t
            if vip:
                call.vip = True
        # 老板呼叫：优先交给能最快到的梯；派梯主循环每秒都会处理。
        if vip:
            self._assign(t, views, force=True)

    def on_car_call(self, t, car, floor, vip, views):
        self.t = t
        if not 1 <= floor <= FLOORS:
            return
        if floor == BOSS and not vip:
            return                  # 普通乘客误按老板层
        plan = self.cars[car]
        if vip:
            # 老板上车：直达目的层。仍有别的乘客时，先把老板送到再继续。
            plan.vip_targets[floor] = t
            plan.vip_pickup = None
            plan.lobby_run = False
            self._release_car(plan)
        if floor not in plan.calls:
            plan.calls[floor] = t
        plan.idle_since = 0
        plan.park_target = None
        if floor != views[car].floor:
            direction = UP if floor > views[car].floor else DOWN
            origin = views[car].floor
            hc = self.halls.get((origin, direction))
            if hc is not None:
                self._serve_key(hc.key)
        plan.idle_since = 0

    def on_maintenance(self, t, car, on, views):
        self.t = t
        plan = self.cars[car]
        if on:
            plan.maint = True
            plan.vip_pickup = None
            self._release_car(plan)
        else:
            plan.maint = False
        plan.idle_since = 0

    def on_mode(self, t, mode, views):
        self.t = t
        self.mode = 'UPPEAK' if mode == 'UPPEAK' else 'NORMAL'

    def on_tick(self, t, views):
        self.t = t
        # 同步硬件状态、维护空闲计时
        for car, view in zip(self.cars, views):
            car.last_floor = view.floor
            if view.state != 'IDLE' or car.work() or car.maint:
                car.idle_since = t
            if car.vip_targets and view.count == 0 and view.state == 'IDLE':
                # 老板已经离开（理论上下车时会清掉；兜底防幽灵目标）
                car.vip_targets.clear()
        self._assign(t, views)

    # ================================================================ 派梯
    def _release_car(self, plan):
        plan.lobby_run = False
        for key in list(plan.assigned):
            hc = self.halls.get(key)
            if hc is not None and hc.assigned == plan.index:
                hc.assigned = None
                hc.assigned_t = -1
        plan.assigned.clear()

    def _serve_key(self, key):
        call = self.halls.pop(key, None)
        if call is not None:
            for plan in self.cars:
                plan.assigned.discard(key)
            return call
        return None

    def _assign(self, t, views, force=False):
        if not force and t - self.last_assign < 1:
            return
        self.last_assign = t
        # 清理失效归属
        for plan in self.cars:
            for key in list(plan.assigned):
                hc = self.halls.get(key)
                if hc is None or hc.assigned != plan.index:
                    plan.assigned.discard(key)
        # 已经装不下厅呼乘客的车不要再占着呼叫：立刻放回池子给别的梯。
        for plan in self.cars:
            view = views[plan.index]
            if plan.maint or view.load >= HALL_LOAD_LIMIT:
                self._release_car(plan)
        for hc in self.halls.values():
            if hc.assigned is not None:
                owner = self.cars[hc.assigned]
                if owner.maint or owner.vip_targets or owner.vip_pickup is not None:
                    hc.assigned = None
                    hc.assigned_t = -1
                    owner.assigned.discard(hc.key)
        # 老板呼叫先派
        pending = [hc for hc in self.halls.values() if hc.assigned is None]
        pending.sort(key=lambda c: (not c.vip, c.first_t, c.floor, c.direction))
        for hc in pending:
            # 大堂上行是整栋楼的吞吐瓶颈：只要有空车，就让它专心跑一趟大堂，
            # 不要被楼上的近单一直拖住。
            if (hc.floor == LOBBY and hc.direction == UP and not hc.vip
                    and (hc.age(t) >= 20 or len(self.halls) >= 4
                         or self.mode == 'UPPEAK')):
                empties = []
                for plan in self.cars:
                    view = views[plan.index]
                    if (plan.maint or plan.vip_targets or plan.vip_pickup is not None
                            or plan.calls or view.load >= HALL_LOAD_LIMIT):
                        continue
                    empties.append((abs(view.floor - LOBBY), plan.index, plan))
                if empties:
                    empties.sort(key=lambda item: (item[0], item[1]))
                    plan = empties[0][2]
                    for key in list(plan.assigned):
                        other = self.halls.get(key)
                        if other is not None and other.assigned == plan.index:
                            other.assigned = None
                            other.assigned_t = -1
                    plan.assigned.clear()
                    hc.assigned = plan.index
                    hc.assigned_t = t
                    plan.assigned.add(hc.key)
                    plan.park_target = None
                    plan.lobby_run = True
                    continue
            candidates = []
            for plan in self.cars:
                view = views[plan.index]
                if plan.maint or plan.vip_targets:
                    continue
                if view.load >= HALL_LOAD_LIMIT:
                    continue
                if hc.vip and plan.vip_pickup is not None and plan.vip_pickup != hc.key:
                    continue
                if not hc.vip and plan.vip_pickup is not None:
                    continue
                cost = self._cost(t, plan, view, hc)
                candidates.append((cost, plan.index))
            if not candidates:
                continue
            candidates.sort(key=lambda item: (item[0], item[1]))
            cost, index = candidates[0]
            plan = self.cars[index]
            hc.assigned = index
            hc.assigned_t = t
            plan.assigned.add(hc.key)
            plan.park_target = None
            if hc.vip:
                # 专程接老板时，把普通任务让给别的梯，保证老板不被中途耽误。
                if plan.vip_pickup is None:
                    plan.vip_pickup = hc.key
                for key in list(plan.assigned):
                    if key == hc.key:
                        continue
                    other = self.halls.get(key)
                    if other is not None and other.assigned == plan.index:
                        other.assigned = None
                        other.assigned_t = -1
                    plan.assigned.discard(key)
        # 大堂呼叫等久了：再放一部空车去大堂，两部车一起疏运。
        lobby_call = self.halls.get((LOBBY, UP))
        if lobby_call is not None and lobby_call.age(t) >= 105:
            runners = [p for p in self.cars if p.lobby_run]
            if len(runners) < 2:
                spare = []
                for plan in self.cars:
                    view = views[plan.index]
                    if (plan.maint or plan.vip_targets or plan.vip_pickup is not None
                            or plan.calls or plan.lobby_run or view.load >= HALL_LOAD_LIMIT):
                        continue
                    spare.append((abs(view.floor - LOBBY), plan.index, plan))
                if spare:
                    spare.sort(key=lambda item: (item[0], item[1]))
                    plan = spare[0][2]
                    for key in list(plan.assigned):
                        other = self.halls.get(key)
                        if other is not None and other.assigned == plan.index:
                            other.assigned = None
                            other.assigned_t = -1
                    plan.assigned.clear()
                    plan.park_target = None
                    plan.lobby_run = True

        # 大堂等得太久：再挑一部手头活最少的车，送完客后回大堂补位。
        if lobby_call is not None and lobby_call.age(t) >= 150:
            runners = [p for p in self.cars if p.lobby_run]
            if len(runners) < 2:
                busy = []
                for plan in self.cars:
                    view = views[plan.index]
                    if (plan.maint or plan.vip_targets or plan.vip_pickup is not None
                            or plan.lobby_run or view.load >= HALL_LOAD_LIMIT):
                        continue
                    busy.append((len(plan.calls), abs(view.floor - LOBBY), plan.index, plan))
                if busy:
                    busy.sort(key=lambda item: (item[0], item[1], item[2]))
                    plan = busy[0][3]
                    plan.park_target = None
                    plan.lobby_run = True

        # 周期复评：老呼叫遇到明显更近的梯时改派（老板单不抢）
        if t - self.last_reassign >= REASSIGN_PERIOD:
            self.last_reassign = t
            for hc in self.halls.values():
                if hc.assigned is None or hc.vip:
                    continue
                cur = self.cars[hc.assigned]
                if cur.maint or cur.vip_targets or cur.vip_pickup is not None:
                    continue
                cur_cost = self._cost(t, cur, views[cur.index], hc)
                best = None
                best_cost = cur_cost - REASSIGN_MARGIN
                for plan in self.cars:
                    if plan is cur or plan.maint or plan.vip_targets or plan.vip_pickup is not None:
                        continue
                    cost = self._cost(t, plan, views[plan.index], hc)
                    if cost < best_cost:
                        best, best_cost = plan, cost
                if best is not None:
                    cur.assigned.discard(hc.key)
                    best.assigned.add(hc.key)
                    hc.assigned = best.index
                    hc.assigned_t = t

    def _cost(self, t, plan, view, hc):
        f = view.floor
        d = hc.floor
        dist = abs(d - f)
        cost = 2.0 * dist
        if view.state == 'IDLE':
            cost += 2.0
        elif view.moving:
            travel = UP if view.moving > 0 else DOWN
            if (d - f) * step(travel) < 0:
                cost += 9.0
                far = f
                for x in plan.calls:
                    if (x - f) * step(travel) > 0 and (x - far) * step(travel) > 0:
                        far = x
                for x, cd in plan.assigned:
                    if cd == travel and (x - f) * step(travel) > 0 and (x - far) * step(travel) > 0:
                        far = x
                cost += 2.0 * abs(far - f)
        # 途中还要停几层
        between = 0
        if view.moving:
            travel = UP if view.moving > 0 else DOWN
            lo, hi = (f, d) if f <= d else (d, f)
            for x in plan.calls:
                if lo < x < hi:
                    between += 1
            for x, cd in plan.assigned:
                if lo < x < hi and cd == travel:
                    between += 1
        cost += 6.0 * between
        cost += 16.0 * (view.load / float(CAPACITY))
        cost += 7.0 * len(plan.assigned)
        zone = 0 if d <= 7 else (1 if d <= 14 else 2)
        if zone == plan.index:
            cost -= 3.0
        elif abs(zone - plan.index) >= 2:
            cost += 2.0
        age = hc.age(t)
        cost -= min(80.0, age * 0.35)
        if hc.vip:
            cost -= 30.0
            if view.count == 0:
                cost -= 8.0
        if self.mode == 'UPPEAK' and hc.floor == LOBBY and hc.direction == UP:
            if f <= 4:
                cost -= 8.0
        return cost

    # ================================================================ 动作
    def at_floor(self, t, car, view):
        plan = self.cars[car]
        floor = view.floor
        travel = UP if view.moving > 0 else DOWN
        plan.direction = travel
        plan.last_floor = floor

        if plan.maint:
            if floor in plan.calls or floor in plan.vip_targets:
                return self._stop(plan, view, floor, OUT, maint=True)
            if self._work_ahead(plan, floor, travel, maint=True):
                nxt = floor + step(travel)
                if 1 <= nxt <= FLOORS:
                    return 'CONTINUE'
            return 'HALT'

        if plan.vip_targets:
            if floor in plan.vip_targets:
                return self._stop(plan, view, floor, self._vip_indicator(plan, floor), maint=False)
            if self._ahead_any(plan.vip_targets, floor, travel):
                nxt = floor + step(travel)
                if 1 <= nxt <= FLOORS:
                    return 'CONTINUE'
            return 'HALT'

        if plan.vip_pickup is not None:
            # 去接老板：只放车里已有乘客，不接普通厅呼。
            if floor in plan.calls:
                return self._stop(plan, view, floor, self._car_indicator(plan, floor, travel), maint=False)
            target = plan.vip_pickup[0]
            if target == floor:
                return self._stop(plan, view, floor, plan.vip_pickup[1], maint=False)
            if (target - floor) * step(travel) >= 0:
                nxt = floor + step(travel)
                if 1 <= nxt <= FLOORS:
                    return 'CONTINUE'
            return 'HALT'

        # 专门回大堂接人的梯：车上有客先送客，再直奔大堂，中途不捡厅呼。
        if plan.lobby_run:
            if floor in plan.calls:
                return self._stop(plan, view, floor, self._car_indicator(plan, floor, travel), maint=False)
            if (LOBBY, UP) not in self.halls:
                plan.lobby_run = False
            elif floor == LOBBY:
                return self._stop(plan, view, floor, UP, maint=False)
            elif floor > LOBBY:
                return 'CONTINUE' if travel == DOWN else 'HALT'
            else:
                return 'HALT'

        want_car = floor in plan.calls
        same = self.halls.get((floor, travel))
        other = self.halls.get((floor, opposite(travel)))
        can_take = view.load < HALL_LOAD_LIMIT
        ahead = self._work_ahead(plan, floor, travel, maint=False)
        want_same = same is not None and can_take
        want_other = other is not None and can_take and not ahead and not want_car
        if want_car or want_same or want_other:
            if want_same:
                indicator = travel
            elif want_other:
                indicator = opposite(travel)
            else:
                indicator = self._car_indicator(plan, floor, travel)
            return self._stop(plan, view, floor, indicator, maint=False)
        # 路过自己名下的厅呼但装不下：交回池子，别占着
        if same is not None and same.assigned == plan.index and not can_take:
            same.assigned = None
            same.assigned_t = -1
            plan.assigned.discard(same.key)
        if other is not None and other.assigned == plan.index and not can_take:
            other.assigned = None
            other.assigned_t = -1
            plan.assigned.discard(other.key)
        if ahead:
            nxt = floor + step(travel)
            if 1 <= nxt <= FLOORS:
                return 'CONTINUE'
        # 没有业务，但正在回待机层：一路走到底，不要每层停一下。
        if plan.park_target is not None:
            if plan.park_target == floor:
                plan.park_target = None
                return 'HALT'
            if (plan.park_target - floor) * step(travel) > 0:
                nxt = floor + step(travel)
                if 1 <= nxt <= FLOORS:
                    return 'CONTINUE'
        return 'HALT'

    def when_idle(self, t, car, view):
        plan = self.cars[car]
        floor = view.floor
        plan.last_floor = floor

        if plan.maint:
            if floor in plan.calls or floor in plan.vip_targets:
                return self._stop(plan, view, floor, OUT, maint=True)
            target = self._nearest(plan, floor, maint=True)
            if target is not None:
                return self._depart(plan, floor, target)
            plan.direction = NONE
            return 'WAIT'

        if plan.vip_targets:
            if floor in plan.vip_targets:
                return self._stop(plan, view, floor, self._vip_indicator(plan, floor), maint=False)
            target = self._nearest_vip(plan, floor)
            if target is not None:
                return self._depart(plan, floor, target)
            plan.vip_targets.clear()

        if plan.vip_pickup is not None:
            target = plan.vip_pickup[0]
            if target == floor:
                return self._stop(plan, view, floor, plan.vip_pickup[1], maint=False)
            return self._depart(plan, floor, target)

        if plan.lobby_run:
            if floor in plan.calls:
                return self._stop(plan, view, floor, self._car_indicator(plan, floor, plan.direction), maint=False)
            if (LOBBY, UP) not in self.halls:
                plan.lobby_run = False
            elif floor == LOBBY:
                return self._stop(plan, view, floor, UP, maint=False)
            else:
                return self._depart(plan, floor, LOBBY)

        if floor in plan.calls:
            return self._stop(plan, view, floor, self._car_indicator(plan, floor, plan.direction), maint=False)

        # 本层有厅呼：开门接人；两个方向都有就双向放行。
        # 已经装不下厅呼乘客时不要再开空门，避免满车原地反复开合。
        here = [hc for hc in self.halls.values()
                if hc.floor == floor and view.load < HALL_LOAD_LIMIT]
        if here:
            plan.park_target = None
            dirs = set(hc.direction for hc in here)
            if len(dirs) == 1:
                indicator = here[0].direction
            else:
                indicator = NONE
            return self._stop(plan, view, floor, indicator, maint=False)

        # 有呼叫等得太久：空车先把最老的呼叫接走，避免楼上近单把大堂饿死。
        if not plan.calls and view.load < HALL_LOAD_LIMIT:
            oldest = None
            for hc in self.halls.values():
                if hc.age(t) >= 90 and (oldest is None or hc.first_t < oldest.first_t):
                    oldest = hc
            if oldest is not None and oldest.floor != floor:
                plan.park_target = None
                return self._depart(plan, floor, oldest.floor)

        target = self._nearest(plan, floor, maint=False)
        if target is not None and target != floor:
            plan.park_target = None
            return self._depart(plan, floor, target)

        # 自己名下没有任务，但楼里还有厅呼：不要发呆，去最近的一条帮忙。
        if self.halls:
            best = None
            for hc in self.halls.values():
                key = (abs(hc.floor - floor), 0 if hc.assigned is None else 1,
                       hc.first_t, hc.floor)
                if best is None or key < best[0]:
                    best = (key, hc.floor)
            if best is not None and best[1] != floor:
                plan.park_target = None
                return self._depart(plan, floor, best[1])
            plan.direction = NONE
            return 'WAIT'

        # 没有任务：早高峰回大堂；平时闲久了去分区待机。
        if self.mode == 'UPPEAK':
            if floor != LOBBY:
                plan.park_target = LOBBY
                plan.direction = DOWN if floor > LOBBY else UP
                return plan.direction
            plan.park_target = None
            plan.direction = NONE
            return 'WAIT'
        if t - plan.idle_since >= IDLE_PARK_TICKS and not self.halls:
            home = (1, 9, 16)[plan.index]
            if floor != home:
                plan.park_target = home
                return self._depart(plan, floor, home)
        plan.park_target = None
        plan.direction = NONE
        return 'WAIT'

    def door_open(self, t, car, view):
        plan = self.cars[car]
        if plan.maint or plan.vip_targets:
            return 'CLOSE'
        # 早高峰大堂：已经上人、还有空间时多等两秒凑一趟。
        if (self.mode == 'UPPEAK' and view.floor == LOBBY
                and view.indicator == UP and view.count > 0
                and view.load < 720 and view.door_ticks < 5):
            return 'HOLD'
        return 'CLOSE'

    def display(self, t, car, view):
        plan = self.cars[car]
        if plan.maint:
            return '%s %02d 检修' % (plan.name, view.floor)
        if plan.vip_targets or plan.vip_pickup is not None:
            tag = '专梯'
        elif view.load >= HALL_LOAD_LIMIT:
            tag = '满载'
        elif view.count:
            tag = '载客'
        else:
            tag = '待命'
        arrow = '▲' if view.moving > 0 else ('▼' if view.moving < 0 else '·')
        return '%s%s%02d %s %d%%' % (plan.name, arrow, view.floor, tag,
                                      int(view.load * 100 / CAPACITY))

    # ================================================================ 内部
    def _stop(self, plan, view, floor, indicator, maint):
        if indicator not in (UP, DOWN, NONE, OUT):
            indicator = NONE
        plan.calls.pop(floor, None)
        plan.vip_targets.pop(floor, None)
        if plan.vip_pickup is not None and plan.vip_pickup[0] == floor:
            plan.vip_pickup = None
        # 只销掉本次方向灯真正服务的厅呼；反方向继续留给别的梯。
        if indicator == NONE:
            self._serve_key((floor, UP))
            self._serve_key((floor, DOWN))
        elif indicator in (UP, DOWN):
            self._serve_key((floor, indicator))
        plan.assigned = set(k for k in plan.assigned if k in self.halls)
        plan.last_stop_t = self.t
        plan.last_stop_floor = floor
        plan.idle_since = 0
        plan.park_target = None
        plan.travel_target = None
        if floor == LOBBY and indicator == UP:
            plan.lobby_run = False
        if indicator in (UP, DOWN):
            plan.direction = indicator
        elif not plan.calls:
            plan.direction = NONE
        if maint:
            return ('STOP' if view.moving else 'OPEN', floor, OUT)
        return ('STOP' if view.moving else 'OPEN', floor, indicator)

    def _car_indicator(self, plan, floor, travel):
        if travel not in (UP, DOWN):
            if any(f > floor for f in plan.calls) or any(f > floor for f in plan.vip_targets):
                travel = UP
            elif any(f < floor for f in plan.calls) or any(f < floor for f in plan.vip_targets):
                travel = DOWN
            else:
                return NONE
        if self._work_ahead(plan, floor, travel, maint=False):
            return travel
        back = opposite(travel)
        if self._work_ahead(plan, floor, back, maint=False):
            return back
        same = self.halls.get((floor, travel))
        other = self.halls.get((floor, back))
        if same is not None and other is not None:
            return NONE
        if same is not None:
            return travel
        if other is not None:
            return back
        return NONE

    def _vip_indicator(self, plan, floor):
        rest = [f for f in plan.vip_targets if f != floor]
        if rest:
            nearest = min(rest, key=lambda f: (abs(f - floor), f))
            return UP if nearest > floor else DOWN
        return NONE

    def _work_ahead(self, plan, floor, direction, maint):
        if direction not in (UP, DOWN):
            return False
        if direction == UP:
            for f in plan.calls:
                if f > floor:
                    return True
            for f in plan.vip_targets:
                if f > floor:
                    return True
            if maint:
                return False
            for f, _ in plan.assigned:
                if f > floor:
                    return True
            for hc in self.halls.values():
                if hc.floor > floor:
                    return True
            return False
        for f in plan.calls:
            if f < floor:
                return True
        for f in plan.vip_targets:
            if f < floor:
                return True
        if maint:
            return False
        for f, _ in plan.assigned:
            if f < floor:
                return True
        for hc in self.halls.values():
            if hc.floor < floor:
                return True
        return False

    def _ahead_any(self, targets, floor, direction):
        if direction == UP:
            return any(f > floor for f in targets)
        return any(f < floor for f in targets)

    def _lobby_old(self, t):
        hc = self.halls.get((LOBBY, UP))
        return hc is not None and hc.age(t) >= 45

    def _nearest(self, plan, floor, maint):
        cand = set(plan.calls)
        cand.update(plan.vip_targets)
        if plan.vip_pickup is not None:
            cand.add(plan.vip_pickup[0])
        if not maint:
            for f, _ in plan.assigned:
                cand.add(f)
        cand.discard(floor)
        if not cand:
            return None
        # 先沿当前方向，再看最近。
        ahead = [f for f in cand if (f - floor) * step(plan.direction) > 0] if plan.direction != NONE else []
        pool = ahead if ahead else list(cand)
        return min(pool, key=lambda f: (abs(f - floor), f))

    def _nearest_vip(self, plan, floor):
        cand = [f for f in plan.vip_targets if f != floor]
        if not cand:
            return None
        ahead = [f for f in cand if (f - floor) * step(plan.direction) > 0] if plan.direction != NONE else []
        pool = ahead if ahead else cand
        return min(pool, key=lambda f: (abs(f - floor), f))

    def _depart(self, plan, floor, target):
        if target == floor:
            return 'WAIT'
        if target > floor:
            plan.direction = UP
            return 'UP'
        plan.direction = DOWN
        return 'DOWN'






