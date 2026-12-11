# -*- coding: utf-8 -*-
"""安全边界与权限巡检。

群控软件不直接控制门禁，但必须在调度层守住两条线：
1. 20 楼是老板层，未刷卡的厅外/车内请求一律视为误按；
2. 物理上不存在的方向请求（1 楼向下、20 楼向上）不应生成任务。

这里把判断收拢成纯函数，并在每个 tick 对任务表做一次轻量巡检，
防止历史遗留任务或合并写入把无权限任务留在系统里。
"""
from . import config
from .models import UP, DOWN


class FloorAccessPolicy:
    """楼层/方向/权限的硬规则。"""

    @staticmethod
    def geometry_allowed(floor, direction):
        """物理上是否可能存在这个厅外方向。"""
        if direction not in (UP, DOWN):
            return False
        if floor < config.LOBBY or floor > config.FLOORS:
            return False
        if floor == config.LOBBY and direction == DOWN:
            return False
        if floor == config.BOSS_FLOOR and direction == UP:
            return False
        return True

    @staticmethod
    def hall_allowed(floor, direction, vip):
        """厅外任务是否有权进入调度池。"""
        if not FloorAccessPolicy.geometry_allowed(floor, direction):
            return False
        if floor == config.BOSS_FLOOR and not vip:
            return False
        return True

    @staticmethod
    def car_allowed(floor, vip):
        """车内目的层是否有权进入停靠计划。"""
        if floor < config.LOBBY or floor > config.FLOORS:
            return False
        if floor == config.BOSS_FLOOR and not vip:
            return False
        return True


class AccessAudit:
    """厅外任务权限巡检。

    每个 tick 扫一遍任务表。理论上入口已经挡过一次，但任务合并、重复
    按下、跨班次残留都可能改变任务属性，巡检是最后一道保险。
    """

    def __init__(self, registry, plans, policy=None):
        self.registry = registry
        self.plans = plans
        self.policy = policy or FloorAccessPolicy()
        self.dropped = 0
        self.last_drop = -1
        self.last_reason = ''

    def audit(self, t):
        if not self.registry.records:
            return 0
        removed = 0
        for rec in list(self.registry.records.values()):
            if self.policy.hall_allowed(rec.floor, rec.direction, rec.vip):
                continue
            # 只处理已经进入任务表的越权任务；不干预正常楼层。
            self.registry.drop(rec, t)
            removed += 1
            self.dropped += 1
            self.last_drop = t
            self.last_reason = 'floor=%d dir=%s' % (rec.floor, rec.direction)
        return removed

    def report(self):
        return {
            'dropped': self.dropped,
            'last_drop': self.last_drop,
            'last_reason': self.last_reason,
        }
