# -*- coding: utf-8 -*-
"""写字楼电梯群控调度系统（三梯、二十层）。

对外只暴露 Controller，模拟器通过 dispatch.Controller 创建实例。
内部按职责拆分为：
    config      静态参数与楼宇画像
    models      运行时数据载体
    traffic     客流画像与时段估计
    scoring     多因子派梯评分
    allocator   厅外任务登记/派发/回收
    motion      停靠、换向、维护隔离与待机
    display     屏显
    telemetry   运行遥测
    controller  事件编排与模拟器适配
"""
from .controller import Controller

__all__ = ['Controller']
