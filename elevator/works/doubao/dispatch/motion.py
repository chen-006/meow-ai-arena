# -*- coding: utf-8 -*-
"""运动规划：把群控状态翻译成引擎每一秒能听懂的动作指令。

引擎只在两个时刻问控制器：
  - 行驶中每到一层（at_floor）：继续、停靠开门、还是原地刹停；
  - 停着门关时（when_idle）：往上走、往下走、就地开门、还是等。
本模块负责回答这两个问题，并在停靠瞬间完成召唤消号、满载甩站、
老板专梯甩站、报修下客等全部"动作级"策略。
"""
from typing import List, Optional, Tuple

from . import config
from .building import BuildingProfile
from .registry import HallCallRegistry
from .types import CarRuntime, Direction
from .util import is_full_load


class MotionPlanner:

    def __init__(self, building: BuildingProfile, registry: HallCallRegistry,
                 concierge=None) -> None:
        self.building = building
        self.registry = registry
        self.concierge = concierge
        self.cars = []          # 由控制器注入全部轿厢运行时，用于跨车释放失效派单

    # ================= 停靠判定 =================

    def _hall_wants(self, car: CarRuntime, floor: int, direction: Direction) -> bool:
        """本层有没有派给本车、且与行驶方向一致的厅外召唤。"""
        call = self.registry.get(floor, direction)
        return call is not None and call.assigned == car.index

    def _car_wants(self, car: CarRuntime, floor: int) -> bool:
        return floor in car.car_targets

    def _should_stop(self, car: CarRuntime, view, floor: int,
                     direction: Direction) -> Tuple[bool, str]:
        """返回 (是否停靠, 原因)。原因只用于遥测和日志排查。"""
        car_stop = self._car_wants(car, floor)
        hall_stop = self._hall_wants(car, floor, direction)
        vip_aboard = self._vip_needs_floor(car, floor)

        # 老板专梯优先：VIP 在车期间，只有老板自己的目的层才停，
        # 同车普通乘客的楼层与沿途厅外召唤全部甩站（老板的时间不被陌生人打断）。
        # 被甩的车内目的层保留，等老板下车后的后续行程再补停。
        if config.BOSS_SKIP_HALL and car.saw_vip_board and not vip_aboard:
            if hall_stop and floor not in car.full_bypass:
                car.full_bypass.add(floor)
            return False, 'vip'

        if car_stop:
            # 车内目的层必须无条件停靠：真人乘客的下车权高于防恶作剧空停，
            # 满员时个别误按按钮带来的空停代价，远小于把乘客带过站的事故。
            car.full_bypass.discard(floor)
            return True, 'car'

        if not hall_stop:
            return False, 'none'

        # 满载甩站：到了满载线就不再为厅外召唤停（停了也上不来），
        # 记住这个楼层，等卸掉一批人之后补服务。
        if is_full_load(view.load):
            if floor not in car.full_bypass:
                car.full_bypass.add(floor)
            return False, 'full'

        return True, 'hall'

    def _vip_needs_floor(self, car: CarRuntime, floor: int) -> bool:
        """该楼层是不是车上老板的目的层。"""
        if self.concierge is None or not car.saw_vip_board:
            return False
        return self.concierge.vip_needs(car, floor)

    def _indicator_for(self, car: CarRuntime, view, floor: int,
                       direction: Direction, reason: str) -> Direction:
        """决定这次开门亮哪个方向灯。"""
        if car.maint:
            # 报修梯只下不上：OUT 灯谁也不让上，同时不熄厅外灯
            return Direction.OUT
        if reason == 'hall':
            # 纯厅外召唤：按召唤方向亮灯，过滤同层异向的乘客
            return direction
        # 车内目的层 / 综合停靠：还能继续同方向服务就亮方向灯，否则 NONE 双向放行
        if direction != Direction.NONE and self._work_ahead(car, floor, direction):
            return direction
        return Direction.NONE

    def _work_ahead(self, car: CarRuntime, floor: int, direction: Direction) -> bool:
        for f in car.service_floors():
            if self.building.is_ahead(floor, f, direction):
                return True
        return False

    def _work_anywhere(self, car: CarRuntime, floor: int) -> bool:
        """同层之外是否还有任何待办（含已经派给本车、但方向相反的召唤）。"""
        for f in car.service_floors():
            if f != floor:
                return True
        return False

    def _consume_stop(self, car: CarRuntime, floor: int, direction: Direction,
                      reason: str) -> None:
        """开门瞬间消号：车内目的层摘除，厅外召唤按灯规则消号。"""
        car.car_targets.discard(floor)
        if self.concierge is not None:
            # 老板目的层被服务：核销 VIP 行程（若车上已无老板则解除甩站）
            self.concierge.sync_stop(car, floor)
        # 引擎在开门时会按方向灯熄灭本层厅外灯；灯灭即召唤被本次开门消化，
        # 无论它原来派给了哪部车，都要从登记台全局摘除，否则别的车会拿着
        # 已经失效的派单空跑一趟（20 楼还会因此触发老板层门禁违规）。
        if reason == 'hall':
            directions = (direction,)
        elif floor == config.BOSS_FLOOR:
            # 老板层开门必然是 VIP 行程：引擎会熄灭本层厅外灯，所有 20 楼召唤
            # 无论原派给哪部车都视为已服务，全局摘除，杜绝失效派单空跑开门
            directions = (Direction.UP, Direction.DOWN)
        else:
            directions = (direction,) if direction != Direction.NONE else (
                Direction.UP, Direction.DOWN)
        removed = self.registry.clear_floor(floor, directions)
        for other in removed:
            # 召唤可能原本派给了别的车（本车因车内目的层先到、顺手开了门），
            # 全局摘除后同步释放原派单车的关系，避免它拿着失效派单空跑
            if other.assigned is not None and other.assigned != car.index:
                self.cars[other.assigned].assignments.discard(other.key)
            car.assignments.discard(other.key)
        car.full_bypass.discard(floor)
        car.last_stop_floor = floor

    def _adopt_pending(self, now: int, car: CarRuntime, floor: int) -> None:
        """兜底认领：本车已无派单，但登记台里还有没人接的召唤时就近认领。

        正常情况下派梯器每秒都会把召唤派出去；这里处理派单被满载/报修释放后的
        空窗，保证任何召唤都不会因为状态同步缝隙而被长期晾着。
        """
        if car.maint or car.has_work():
            return
        pending = [c for c in self.registry.pending()
                   if self.building.hall_allowed(c.floor, c.direction, c.vip)]
        if not pending:
            return
        call = min(pending, key=lambda c: (self.building.distance(floor, c.floor), c.floor))
        self.registry.assign(call, car.index, now)
        car.assignments.add(call.key)

    # ================= 引擎接口：行驶中到层 =================

    def at_floor(self, now: int, car: CarRuntime, view) -> object:
        floor = view.floor
        direction = Direction.UP if view.moving > 0 else Direction.DOWN

        if not car.has_work():
            self._adopt_pending(now, car, floor)

        # 老板层硬闸：车到 20 楼，若车上没有老板要到这层，只清理"派给本车但已失效"
        # 的召唤（典型：VIP 已被另一部车接走、引擎熄灯而登记台残留派单）。
        # 仍在等待的 VIP 召唤（老板还没走到门口）必须保留，不能误清。
        if floor == config.BOSS_FLOOR:
            vip_car = (self.concierge is not None and self.concierge.vip_needs(car, floor))
            if not vip_car:
                for call in self.registry.calls_at(floor):
                    if call.assigned != car.index:
                        continue
                    # 派给本车的 VIP 召唤：本车就是来接老板的，正常停靠
                    if call.vip:
                        continue
                    self.registry.clear(floor, call.direction)
                    car.assignments.discard(call.key)
                car.car_targets.discard(floor)

        stop, reason = self._should_stop(car, view, floor, direction)
        if stop:
            indicator = self._indicator_for(car, view, floor, direction, reason)
            self._consume_stop(car, floor, direction, reason)
            car.direction = indicator if indicator != Direction.OUT else car.direction
            return ('STOP', floor, indicator.value)

        # 不停：判断同方向还有没有活，没有就换向 / 刹停，绝不当"冲出楼顶"的野车
        if not self._work_ahead(car, floor, direction):
            reverse = self.building.reverse(direction)
            if reverse != Direction.NONE and self._work_ahead(car, floor, reverse):
                # 反方向还有活：原地回到 IDLE，并把服务方向翻过去，
                # 下一拍 when_idle 会按新方向重新出发（避免每层 HALT 一次的抖动）
                car.direction = reverse
                return 'HALT'
            if self._work_anywhere(car, floor):
                # 同层之外还有待办、但当前引擎快照里没有"同向"点（典型：满载甩站后
                # 召唤被推迟、或召唤方向与行驶方向相反）：先继续走完本层间隔，
                # 到下一层再复评，绝不在每层之间反复起停。
                return 'CONTINUE'
            return 'HALT'
        return 'CONTINUE'

    # ================= 引擎接口：空闲决策 =================

    def when_idle(self, now: int, car: CarRuntime, view) -> object:
        floor = view.floor

        # 老板层硬闸：停在 20 楼且车上已无老板时，清掉所有 20 楼残留目标/派单，
        # 不允许普通目的层或重按幽灵把空车钉在老板层开门
        if floor == config.BOSS_FLOOR and (
                self.concierge is None or not self.concierge.vip_on_board(car)):
            car.car_targets.discard(config.BOSS_FLOOR)
            for call in self.registry.calls_at(floor):
                if not call.vip and call.assigned == car.index:
                    self.registry.clear(floor, call.direction)
                    car.assignments.discard(call.key)

        # 1) 车内还有目的层（典型：报修后重新关门、或门口消号后的残余目标）
        if car.car_targets:
            return self._move_to_target(car, floor, car.car_targets)

        # 2) 本层有派给本车的厅外召唤：就地开门
        here = [c for c in self.registry.calls_at(floor) if c.assigned == car.index]
        if here and not car.maint:
            call = sorted(here, key=lambda c: c.direction.value)[0]
            # 老板层硬闸：20 楼的厅外召唤只可能来自刷卡老板，非 VIP 残留不允许开门
            if floor == config.BOSS_FLOOR and not call.vip:
                self.registry.clear(floor, call.direction)
                car.assignments.discard(call.key)
            else:
                return self._open_for_hall(car, floor, call.direction)

        # 3) 有派单在别的楼层：出发去接
        if car.assignments:
            targets = [f for f, _ in car.assignments]
            return self._move_to_target(car, floor, targets)

        # 4) 没派单但登记台还有没被认领的召唤（兜底，正常情况下派梯器都会提前派好）
        unassigned = [c for c in self.registry.pending()
                      if self.building.hall_allowed(c.floor, c.direction, c.vip)]
        if unassigned and not car.maint:
            nearest = min(unassigned,
                          key=lambda c: (self.building.distance(floor, c.floor), c.floor))
            self.registry.assign(nearest, car.index, now)
            car.assignments.add(nearest.key)
            if nearest.floor == floor:
                return self._open_for_hall(car, floor, nearest.direction)
            return self._move_to_target(car, floor, [nearest.floor])

        # 5) 彻底没活：进入回库 / 待机流程
        return self._standby(now, car, floor)

    # ---------------- 动作组装 ----------------

    def _move_to_target(self, car: CarRuntime, floor: int, targets) -> object:
        above = [f for f in targets if f > floor]
        below = [f for f in targets if f < floor]
        # 车辆已经停着（IDLE）：按目标相对位置定向，不残留上一趟的服务方向，
        # 否则在顶层/底层会朝着没有目标的一侧反复尝试出发。
        if above and below:
            # 两侧都有活：优先延续当前方向做顺向服务，减少换向
            if car.direction == Direction.DOWN:
                go = Direction.DOWN
            else:
                go = Direction.UP
        elif above:
            go = Direction.UP
        elif below:
            go = Direction.DOWN
        else:
            return 'WAIT'
        if not self.building.valid_move(floor, go):
            # 边界兜底：首选方向走不通就换另一侧
            other = Direction.DOWN if go == Direction.UP else Direction.UP
            if self.building.valid_move(floor, other) and (above or below):
                go = other
            else:
                return 'WAIT'
        car.direction = go
        return go.value

    def _open_for_hall(self, car: CarRuntime, floor: int,
                       direction: Direction) -> Tuple[str, int, str]:
        call = self.registry.get(floor, direction)
        removed = self.registry.clear_floor(floor, (direction,))
        for other in removed:
            if other.assigned is not None and other.assigned != car.index and self.cars:
                self.cars[other.assigned].assignments.discard(other.key)
            car.assignments.discard(other.key)
        if call is not None:
            car.assignments.discard(call.key)
        car.full_bypass.discard(floor)
        car.last_stop_floor = floor
        car.direction = direction
        return ('OPEN', floor, direction.value)

    def _standby(self, now: int, car: CarRuntime, floor: int) -> object:
        if car.maint:
            # 报修且无客：原地停等，不回库、不接客
            car.recall_floor = None
            return 'WAIT'

        if car.idle_since is None:
            return 'WAIT'
        idle_for = now - car.idle_since
        if idle_for < config.STANDBY_RECALL_DELAY:
            return 'WAIT'

        post = car.recall_floor
        if post is None:
            return 'WAIT'
        if floor == post:
            car.recall_floor = None
            car.full_bypass.clear()
            return 'WAIT'
        # 回库途中随时可能被新派单打断（when_idle 前几步已经优先处理派单）
        direction = self.building.direction_between(floor, post)
        if not self.building.valid_move(floor, direction):
            car.recall_floor = None
            return 'WAIT'
        car.direction = direction
        return direction.value
