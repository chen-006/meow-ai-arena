# -*- coding: utf-8 -*-
"""Kimi（正式形象 v2）：珍珠月白的姬发切超长卷发（头顶压一层银灰、发尾冰蓝挑染），头顶正中一顶纯银星芒小王冠（中间一颗蓝宝石），
头侧一枚黑底白字的方形 K 发夹（缀一点蓝）；不对称月白观星短披肩，午夜深靛及膝连衣裙（裙底一圈银色月相），
珍珠白过膝长袜、深靛玛丽珍鞋；手里托着一卷垂到脚边、在地上盘卷的超长羊皮文稿。
第 13 集格斗身材（voxfight）：长卷改成别在腰后、纸拖到脚边（拿在手上会挡脸、挡出拳），挂在 tail 部件上会随动作甩，短披肩上缀银星座线。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "kimi"
LABEL = "Kimi"
COLOR = "#5DC8F8"
NOTES = ("冰蓝", ["月白长卷发 · 冰蓝发尾", "银星芒小王冠 · K 发夹", "深靛及膝裙 · 垂地长卷"])
PAL = dict(hair="#EEF2FA", shade="#CBD5E1", tip="#9AD8FA", navy="#18224B", navy_l="#26336E", cape="#F1F5FB",
           silver="#A9B4C8", gem="#1D4ED8", ink="#16171D", white="#FFFFFF", sock="#F4F6FB", scroll="#F2E8D2",
           scroll_d="#D9CBAA")


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # 深靛及膝连衣裙：裙摆张开、裙底一圈银色月相
    B.box(-3, 3, -2, 3, 2, 4, c["navy_l"]).chamfer(-3, 3, -2, 3, 2, 4)
    B.box(-2, 2, -1, 2, 4, 9, c["navy"])
    B.box(-3, 3, -1, 3, 4, 5, c["navy_l"]).chamfer(-3, 3, -1, 3, 4, 5)
    for x in range(-3, 3):
        if x % 2 == 0:
            B.faces(x, x + 1, -2, -1, 2, 5, FRONT, c["navy"])
    B.slab(-2.07, 2.07, -2.07, 3.07, 2.0, 2.22, c["silver"]).slab(-3.07, 3.07, -1.07, 2.07, 2.0, 2.22, c["silver"])
    for (x, r) in ((-2.4, 0.3), (-0.9, 0.22), (0.6, 0.3), (2.0, 0.22)):  # 银色月相（圆、半圆交替）
        B.slab(x, x + r * 2, -2.12, -2.0, 2.45, 2.45 + r * 2, c["silver"])
    B.slab(-2.07, 2.07, -1.07, 2.07, 5.0, 5.25, c["silver"])             # 腰线
    # 不对称月白观星短披肩（偏 -X 一侧）
    B.box(-2, 2, -1, 3, 8, 9, c["cape"])
    B.box(-2, 0, -1, 3, 6, 8, c["cape"])
    B.box(-2, 2, 2, 3, 7, 8, c["cape"])
    B.faces(-2, 2, -1, 3, 8, 9, TOP, c["white"])
    for (x, z) in ((-2, 7), (-1, 6), (-1, 7)):                           # 披肩上的银星座
        B.face(x, -1, z, FRONT, c["silver"])
    for (x, z) in ((-2, 7), (0, 8), (1, 7)):
        B.face(x, 2, z, BACK, c["silver"])
    B.slab(0.2, 0.85, -1.16, -0.98, 7.9, 8.55, c["silver"])              # 弯月领扣
    B.slab(0.55, 0.9, -1.2, -1.1, 8.0, 8.45, c["navy"])
    # 腿：珍珠白过膝长袜（右腿袜口深靛结）+ 深靛玛丽珍鞋
    VF.legs(M, c["sock"], c["navy"], sole=c["ink"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 + 0.2, x0 + 1.8, -1.12, -0.98, 0.7, 0.85, c["navy"])  # 玛丽珍搭扣
    M.parts["footA"].slab(0.3, 1.7, -1.16, -0.98, 2.4, 2.9, c["navy"])
    # 手臂：深靛长袖、白袖口；-X 肩头罩在披肩里
    VF.arms(M, c["navy"], cuff=c["white"])
    M.parts["armB"].box(-4, -2, -1, 1, hz - 2, hz, c["cape"])
    M.parts["armA"].box(2, 4, -1, 1, hz - 1, hz, c["cape"])
    T = M.part("tail", (0, 3.5, 5.5))                                     # 超长羊皮文稿：一卷别在腰后，纸拖到脚边（会随动作甩）
    T.slab(-2.4, 2.4, 2.6, 3.6, 5.0, 6.0, c["scroll"])
    T.slab(-2.6, -2.3, 2.5, 3.7, 4.9, 6.1, c["scroll_d"]).slab(2.3, 2.6, 2.5, 3.7, 4.9, 6.1, c["scroll_d"])
    T.box(-1, 1, 3, 4, 1, 5, c["scroll"])
    T.box(-1, 1, 4, 5, 0, 2, c["scroll"])
    T.box(-1, 1, 5, 6, 0, 1, c["scroll_d"])
    for z in range(1, 5):                                                 # 背面的字行
        T.face(-1, 3, z, 2, c["scroll_d"]) if z % 2 else T.face(0, 3, z, 2, c["scroll_d"])
    M.tail_swing = 0.8
    # 头
    H = head(M, c["hair"], None, bangs=(-3, -2, -1, 0, 1, 2), bangs2=(-3, 2))
    H.tint(-3, 3, -2, 3, hz + 6, hz + 7, c["shade"])                      # 头顶一层银灰
    H.boxm(3, 4, -3, -1, hz - 3, hz + 3, c["hair"])                       # 姬发切：脸两侧齐剪的长鬓
    H.tint(-4, 4, -3, -1, hz - 3, hz - 2, c["tip"], only=c["hair"])
    for x in (-2, -1, 0, 1):                                              # 纯银星芒小王冠（头顶正中，只有一顶）
        H.put(x, -2, hz + 7, c["silver"])
    H.put(-2, -2, hz + 8, c["silver"]).put(1, -2, hz + 8, c["silver"]).put(-1, -2, hz + 8, c["gem"])
    H.put(0, -2, hz + 8, c["silver"]).put(0, -2, hz + 9, c["silver"])
    H.face(0, -2, hz + 7, FRONT, c["gem"])
    H.box(3, 5, -2, 0, hz + 4, hz + 6, c["ink"])                          # 方形 K 发夹（头侧，只有一枚）
    H.face(3, -2, hz + 5, FRONT, c["white"]).face(4, -2, hz + 4, FRONT, c["white"]).face(4, -2, hz + 5, FRONT, c["gem"])
    H.face(4, -1, hz + 5, PX, c["white"]).face(4, 0, hz + 4, PX, c["white"])
    VF.hair_long(M, c["hair"], -5, 5, z0=2, wavy=True, tip=c["tip"], tip_rows=2, shade=c["shade"], shade_rows=1,
                 strands=c["shade"])
    VF.face(M, eye="#6A60C8", lash="#2A2850", brow=c["shade"])
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    return M
