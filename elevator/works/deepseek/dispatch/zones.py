# -*- coding: utf-8 -*-
"""楼层分区与楼宇画像。

物业给的楼层表很简单，但实际运营里低区、中区、高区的客流形态不同：
低区多短途，中区是主力办公层，高区靠近老板层、停留时间更长。调度
不应该把这些判断散落在各处，集中到这里，方便换楼或改租户时统一调整。
"""
from . import config

LOW_RISE_TOP = 7
MID_RISE_TOP = 14

ZONE_LABELS = ('低区', '中区', '高区')


def zone_of(floor):
    """返回楼层所属服务分区：0 低区、1 中区、2 高区。"""
    if floor <= LOW_RISE_TOP:
        return 0
    if floor <= MID_RISE_TOP:
        return 1
    return 2


def zone_name(floor):
    return ZONE_LABELS[zone_of(floor)]


def standby_floor(index):
    """每台梯的分区守备层。

    A 守大堂，B 守中区，C 守高区；高区守备层刻意避开 20 楼，
    既是运营习惯，也避免空梯停在老板层门口。
    """
    table = config.STANDBY_FLOORS
    target = table[index % len(table)]
    if target >= config.BOSS_FLOOR:
        target = config.BOSS_FLOOR - 1
    return target
