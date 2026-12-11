# -*- coding: utf-8 -*-
"""
运行模式。

  NORMAL  平时。
  UPPEAK  早高峰（2023-02 上线）：
            * 没事做的电梯自动回大堂；
            * 在大堂开着门亮 ↑ 等人，人上来按了楼层，等满 10 秒或者半载就出发（见 door.py）。
          物业每天 8:00 手动切到 UPPEAK，9:30 切回 NORMAL。

以前还有一个 NIGHT（夜间节能，只开 A 梯），2020 年投诉太多删掉了，
constants.ENERGY_SAVING_ENABLED 是它留下的开关，现在没有任何代码读它。
"""

NORMAL = 'NORMAL'
UPPEAK = 'UPPEAK'


class Modes(object):

    def __init__(self):
        self.mode = NORMAL
        self.changed_at = 0

    def set(self, now, mode, cars):
        if mode not in (NORMAL, UPPEAK):
            return          # 物业面板偶尔会发奇怪的字符串，忽略
        self.mode = mode
        self.changed_at = now
        if mode == NORMAL:
            # 早高峰结束：回大堂的电梯不用回了
            for car in cars:
                car.parking = False

    def is_uppeak(self):
        return self.mode == UPPEAK
