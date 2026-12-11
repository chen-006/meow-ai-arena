# -*- coding: utf-8 -*-
"""写字楼电梯群控系统（20 层 / 3 梯 / 老板层 20 楼）。

包结构：
  config        集中调参表
  types         领域类型（召唤、轿厢运行时、遥测）
  building      楼宇档案：几何、分区、待机停泊位、老板层准入
  traffic       滑动窗口客流估计
  registry      厅外召唤登记台
  dispatcher    多因子派梯评分与锁定/改派
  motion        运动规划（at_floor / when_idle 的动作级策略）
  door          门控策略（早高峰大堂延留）
  maintenance   报修协调状态机
  vip           老板专梯状态机
  display       门口显示屏文案
  controller    引擎回调总装
"""
from .controller import Controller

__all__ = ['Controller']
