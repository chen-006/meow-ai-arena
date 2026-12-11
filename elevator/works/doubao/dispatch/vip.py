# -*- coding: utf-8 -*-
"""老板（VIP）专梯状态机。

老板层 20 楼只服务刷卡乘客。围绕 VIP 行程，群控有三层优待：
  1. 召唤层：VIP 厅外召唤在派梯评分里享受空车优先、顺路车次之；
  2. 行程层：VIP 在车期间，沿途只停老板自己的目的层，普通乘客的楼层与
     厅外召唤全部甩站，老板下车后再补服务；
  3. 准入层：20 楼未刷卡的厅外按钮视为误按，直接忽略。
引擎不会告诉控制器"谁下车了"，而车上人数下降既可能是普通乘客也可能是老板，
无法靠人数快照区分。因此 VIP 在车状态改由"VIP 目的层是否仍待服务"推断：
VIP 登车时其目的层必然写入 car_targets，该层被开门消号即视为老板已到站。
"""
from . import config
from .types import CarRuntime, HallCall


class VipConcierge:

    def __init__(self) -> None:
        # 每部车当前行程里，在车老板的目的层集合（老板下车、目的层被消号时移除）
        self._vip_targets = [set(), set(), set()]

    def note_car_call(self, car: CarRuntime, floor: int, vip: bool) -> None:
        """车内按目的层：VIP 按自己楼层即视为老板登车（登车瞬间引擎回调 on_car_call）。"""
        if vip:
            car.saw_vip_board = True
            self._vip_targets[car.index].add(floor)

    def sync_stop(self, car: CarRuntime, floor: int) -> None:
        """每次开门消号后调用：若老板的目的层刚刚被服务，核销该 VIP 行程。

        老板的目的层集中在楼宇两端（大堂 1 楼、老板层 20 楼），只核销端点层，
        中途楼层的误报不影响专梯状态机。
        """
        if floor <= config.LOBBY_FLOOR or floor >= config.BOSS_FLOOR:
            self._vip_targets[car.index].discard(floor)
        if not self._vip_targets[car.index]:
            car.saw_vip_board = False

    def vip_on_board(self, car: CarRuntime) -> bool:
        return bool(self._vip_targets[car.index])

    def vip_needs(self, car: CarRuntime, floor: int) -> bool:
        """该楼层是不是车上老板的目的层。"""
        return floor in self._vip_targets[car.index]

    def reset_trip(self, car: CarRuntime) -> None:
        """车辆彻底回到无任务空闲时的兜底复位。"""
        car.saw_vip_board = False
        self._vip_targets[car.index].clear()

    @staticmethod
    def is_boss_destination(call: HallCall) -> bool:
        return call.floor == 20 and call.vip
