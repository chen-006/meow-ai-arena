# -*- coding: utf-8 -*-
"""Astra：银白微绿的大波浪长发（比头宽出一圈）、头侧一只深绿大蝴蝶结；露肩白长裙、绿饰带。
第 13 集格斗身材（voxfight）：设计不动，只换成格斗身材（长裙下摆到小腿、露肩、绿腰带）和格斗版表情。"""
from voxkit import Model, head, team_scarf, FRONT
import voxfight as VF

KEY = "astra"
LABEL = "Astra"
COLOR = "#12B886"
NOTES = ("翡翠绿", ["银白微绿大波浪长发", "头侧深绿大蝴蝶结", "露肩白长裙 · 绿边"])
PAL = dict(hair="#D5DFDC", hair_d="#A3B4B0", hair_hi="#F6FBF9", bow="#0C8F68", white="#FFFFFF", trim="#12A87C",
           pale="#C9F2E1")


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    B.box(-3, 3, -2, 3, 2, 3, c["white"]).chamfer(-3, 3, -2, 3, 2, 3)   # 长裙下摆
    B.slab(-2.07, 2.07, -2.07, 3.07, 2.0, 2.36, c["trim"]).slab(-3.07, 3.07, -1.07, 2.07, 2.0, 2.36, c["trim"])   # 裙底绿边
    B.box(-3, 3, -2, 3, 3, 4, c["pale"]).chamfer(-3, 3, -2, 3, 3, 4)
    B.box(-2, 2, -1, 2, 4, 5, c["white"])
    B.box(-3, 3, -1, 3, 4, 5, c["white"]).chamfer(-3, 3, -1, 3, 4, 5)
    B.box(-2, 2, -1, 2, 5, 8, c["white"])
    B.box(-2, 2, -1, 2, 5, 6, c["trim"])                                  # 腰带
    B.box(-2, 2, -1, 2, 8, 9, M.skin)                                     # 露肩
    B.slab(-2.07, 2.07, -1.07, 2.07, 7.75, 8.05, c["trim"])               # 领口绿边
    B.face(-1, -1, 7, FRONT, c["trim"]).face(0, -1, 7, FRONT, c["trim"])
    VF.legs(M, M.skin, c["white"], sole=c["trim"])
    VF.arms(M, c["white"], cuff=c["pale"], shoulder=M.skin)
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 4)
    H.boxm(4, 5, -1, 3, hz - 1, hz + 3, c["hair"])                        # 两侧蓬出去的卷发
    H.cut(4, 5, -1, 0, hz - 1, hz).cut(-5, -4, -1, 0, hz - 1, hz)
    H.box(-5, -3, 0, 2, hz + 6, hz + 9, c["bow"])                         # 蝴蝶结（角色右侧）
    H.box(-2, 0, 0, 2, hz + 7, hz + 9, c["bow"])
    H.box(-3, -2, 0, 2, hz + 7, hz + 8, c["bow"])
    H.put(-3, -1, hz + 7, c["white"])
    VF.hair_long(M, c["hair"], -5, 5, z0=2, y0=3, y1=6, wavy=True, tip=c["hair_hi"], tip_rows=1,
                 shade=c["hair_d"], shade_rows=3)
    M.hair_swing = 0.7
    VF.face(M, eye="#1F6B4E", lash="#14402F", brow=c["hair_d"])
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    return M
