# -*- coding: utf-8 -*-
"""群控控制器总装：把各策略模块装配成引擎认识的 Controller 接口。

分层一览（依赖方向自上而下，同层模块互不依赖）：
  config / types / util        常量、领域类型、无状态工具
  building / traffic           楼宇档案、客流估计（只读画像）
  registry                     厅外召唤登记台
  dispatcher / motion / door   派梯、运动规划、门控
  maintenance / vip            报修协调、老板专梯状态机
  display / telemetry          屏显与遥测（旁路，不参与安全决策）
  controller.Controller        引擎回调入口，只做编排，不写具体策略
"""
from typing import List

from . import config
from .building import BuildingProfile
from .dispatcher import Dispatcher
from .display import DisplayPanel
from .door import DoorPolicy
from .maintenance import MaintenanceCoordinator
from .motion import MotionPlanner
from .registry import HallCallRegistry
from .traffic import TrafficEstimator
from .types import CarRuntime, Direction, Mode, Telemetry
from .vip import VipConcierge


class Controller:

    def __init__(self) -> None:
        self.building = BuildingProfile()
        self.registry = HallCallRegistry()
        self.traffic = TrafficEstimator()
        self.dispatcher = Dispatcher(self.building, self.registry, self.traffic)
        self.planner = MotionPlanner(self.building, self.registry)
        self.doors = DoorPolicy(self.traffic)
        self.maintenance_co = MaintenanceCoordinator(self.registry, self.dispatcher)
        self.concierge = VipConcierge()
        self.planner.concierge = self.concierge
        self.panel = DisplayPanel()
        self.telemetry = Telemetry()

        self.cars: List[CarRuntime] = [
            CarRuntime(index=i, name=chr(ord('A') + i)) for i in range(config.CAR_COUNT)
        ]
        self.planner.cars = self.cars
        self.mode: Mode = Mode.NORMAL
        self._now: int = 0
        self._last_views = None

    # ================= 生命周期 =================

    def on_start(self, views) -> None:
        self._last_views = views
        for car in self.cars:
            car.idle_since = 0

    # ================= 事件回调 =================

    def on_hall_call(self, t, floor, direction, vip, views) -> None:
        direction = self._as_direction(direction)
        # 老板层准入：未刷卡的 20 楼厅外按钮一律视为无权/误按
        if not self.building.hall_allowed(floor, direction, vip):
            return
        call = self.registry.register(t, floor, direction, vip)
        if call is None:
            return
        self.telemetry.hall_received += 1
        self.traffic.note_hall_call(t, call)

    def on_car_call(self, t, car, floor, vip, views) -> None:
        rt = self.cars[car]
        view = views[car]
        # 20 楼目的层只有刷卡老板能登记（普通乘客的误按忽略）
        if floor == config.BOSS_FLOOR and not vip:
            return
        # 开门周期内的重按去抖：本层目的层已经在这次开门中被服务，
        # 不耐烦乘客的 60 秒重按（或恶作剧连按）不能把"刚摘掉的目标"再加回来，
        # 否则乘客下车后会留下幽灵目的层，把轿厢永久钉在本层。
        if view.state in ('OPENING', 'OPEN', 'CLOSING') and view.floor == floor:
            return
        rt.car_targets.add(floor)
        self.telemetry.car_received += 1
        self.concierge.note_car_call(rt, floor, vip)
        if vip:
            self.telemetry.vip_trips += 1
            # 老板在老板层直接走进一扇已开的门时（召唤到达晚于开门瞬间，
            # 引擎不会再补一次熄灯），由登车事件兜底消掉本层厅外召唤，
            # 否则这条召唤会残留在登记台，把车以后再骗回 20 楼空跑一趟
            here = view.floor
            if here == config.BOSS_FLOOR:
                for stale in self.registry.calls_at(here):
                    self.registry.clear(here, stale.direction)
                    if stale.assigned is not None and stale.assigned != car:
                        self.cars[stale.assigned].assignments.discard(stale.key)
                    rt.assignments.discard(stale.key)

    def on_maintenance(self, t, car, on, views) -> None:
        rt = self.cars[car]
        self.telemetry.maint_events += 1
        if on:
            self.maintenance_co.turn_on(t, rt)
        else:
            self.maintenance_co.turn_off(t, rt)

    def on_mode(self, t, mode, views) -> None:
        new_mode = Mode(mode)
        if new_mode != self.mode:
            self.mode = new_mode
            self.traffic.note_mode(t, new_mode)
            self.telemetry.mode_switches += 1
            # 模式切换时清掉回库目标，让待机策略按新模式重新分配
            for car in self.cars:
                car.recall_floor = None

    # ================= 每秒调度 =================

    def on_tick(self, t, views) -> None:
        self._now = t
        self._last_views = views
        self.telemetry.ticks = t

        # 1) 遥测采样：载重滑动窗口
        for car in self.cars:
            view = views[car.index]
            if t % config.LOAD_SAMPLE_EVERY == 0:
                car.load_samples.append((t, view.load))
                cutoff = t - config.TRAFFIC_WINDOW
                car.load_samples = [(stamp, val) for stamp, val in car.load_samples if stamp >= cutoff]
            # 空闲计时：只在"硬件停着且群控无任务"时累计，一旦忙起来就刷新起点
            if view.state == 'IDLE' and not car.has_work():
                if car.idle_since is None:
                    car.idle_since = t
            else:
                car.idle_since = None

        # 2) 满载车辆立刻释放厅外派单：锁定期不能挡住"车已经装不下"这个硬事实，
        # 否则大堂洪峰里召唤会被钉在满载车上空等整个锁定窗口
        self._release_full_cars(t, views)

        # 3) 派梯：为未派单 / 锁定期满的召唤选车
        moved = self.dispatcher.assign_pending(t, self.cars, views, self.mode)
        self.telemetry.reassignments += moved

        # 4) 待机回库目标刷新
        self._refresh_standby(t, views)

    def _release_full_cars(self, t, views) -> None:
        """达到满载线的车把名下厅外召唤退回登记台（车内目的层不受影响）。"""
        from .util import is_full_load
        for car in self.cars:
            if car.maint or not car.assignments:
                continue
            if not is_full_load(views[car.index].load):
                continue
            for key in list(car.assignments):
                call = self.registry.get(key[0], key[1])
                if call is not None and call.assigned == car.index:
                    self.registry.unassign(call)
            car.assignments.clear()

    def _refresh_standby(self, t, views) -> None:
        idle_cars = [c for c in self.cars if not c.has_work() and not c.maint]
        if not idle_cars:
            return
        plan = self.building.idle_car_targets([])
        # 大堂还有召唤积压时，最多保留一部车守高区，其余空闲车回大堂待命
        lobby_backlog = any(c.floor == config.LOBBY_FLOOR for c in self.registry.open_calls())
        high_guard = None
        if lobby_backlog:
            for car in idle_cars:
                if views[car.index].floor >= self.building.zones[2][0]:
                    high_guard = car.index
                    break
        for car in idle_cars:
            if car.idle_since is None or t - car.idle_since < config.STANDBY_RECALL_DELAY:
                car.recall_floor = None
                continue
            here = views[car.index].floor
            post = plan.get(car.index)
            if lobby_backlog and car.index != high_guard:
                post = config.LOBBY_FLOOR
            # 已经停在自己的停泊位：锁定，不再参与任何重分配，杜绝相邻楼层来回振荡
            if here == post:
                car.recall_floor = None
                continue
            # 回库途中保持原目标；只有还没启动回库的车才领取停泊位
            if car.recall_floor is None:
                car.recall_floor = post

    # ================= 引擎动作接口 =================

    def at_floor(self, t, car, view):
        rt = self.cars[car]
        cmd = self.planner.at_floor(t, rt, view)
        if isinstance(cmd, tuple) and cmd and cmd[0] == 'STOP':
            self._on_stop_start(rt)
        return cmd

    def when_idle(self, t, car, view):
        rt = self.cars[car]
        return self.planner.when_idle(t, rt, view)

    def door_open(self, t, car, view):
        rt = self.cars[car]
        return self.doors.door_open(t, rt, view, self.mode)

    def display(self, t, car, view):
        rt = self.cars[car]
        return self.panel.render(t, rt, view)

    # ================= 内部编排 =================

    def _on_stop_start(self, car: CarRuntime) -> None:
        self.doors.on_door_cycle_start(car)
        self.telemetry.stops += 1
        if car.full_bypass:
            self.telemetry.full_bypass += len(car.full_bypass)

    @staticmethod
    def _as_direction(value) -> Direction:
        if isinstance(value, Direction):
            return value
        return Direction(value)
