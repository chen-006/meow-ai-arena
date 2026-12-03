# -*- coding: utf-8 -*-
"""MiMo（正式形象 v2）：蓬松齐下巴的黑巧棕波波短发、发尾外翘，额前一侧一缕亮橙挑染，另一侧一枚橙底白字的 MI 发夹；
宽松短款白色连帽冲锋衣（橙色肩袖织带），兜帽上一对越过肩头垂到身体两侧的长兔耳（外白内橙），颈挂白橙耳机（橙圈白芯），
黑色立领内搭、黑色工装运动短裤系橙色腰带，一条腿过膝白橙条纹袜、一条腿短袜，白橙跑鞋。
第 13 集格斗身材（voxfight）：兔耳从兜帽垂在背后两侧（不挡手臂）；冲锋衣拉链、袖口织带、短裤侧袋、跑鞋厚底。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "mimo"
LABEL = "MiMo"
COLOR = "#FF6900"
NOTES = ("小米橙", ["黑巧棕波波头 · 橙挑染", "MI 发夹 · 兔耳兜帽", "白冲锋衣 · 黑工装短裤"])
PAL = dict(hair="#3B261E", hair_hi="#5A3A2C", orange="#FF6900", white="#F5F6F8", ink="#22252D", sole="#3A3A40",
           grey="#D5D8DE")


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # 黑色工装运动短裤（侧袋 + 橙条）+ 橙色机能腰带
    B.box(-3, 3, -2, 3, 3, 5, c["ink"]).chamfer(-3, 3, -2, 3, 3, 5)
    B.faces(2, 3, -1, 2, 3, 5, PX, c["orange"]).faces(-3, -2, -1, 2, 3, 5, NX, c["orange"])
    B.faces(2, 3, 0, 1, 3, 5, PX, c["ink"]).faces(-3, -2, 0, 1, 3, 5, NX, c["ink"])
    B.slab(3.0, 3.25, -0.6, 1.6, 3.2, 4.3, c["sole"])                     # 侧袋
    B.slab(-2.6, 2.6, -2.12, 3.07, 4.65, 5.0, c["orange"])                # 腰带
    B.slab(-0.4, 0.4, -2.2, -2.08, 4.6, 5.05, c["grey"])                  # 扣
    # 短款白冲锋衣（敞开露黑立领内搭）+ 堆在背后的兜帽
    B.box(-2, 2, -1, 2, 5, 9, c["white"])
    B.faces(-1, 1, -1, 0, 5, 9, FRONT, c["ink"])
    B.slab(-1.1, -0.92, -1.12, -0.98, 5.0, 9.0, c["grey"]).slab(0.92, 1.1, -1.12, -0.98, 5.0, 9.0, c["grey"])   # 拉链边
    B.slab(-0.9, 0.9, -1.14, -0.9, 8.5, 9.05, c["ink"])                   # 黑立领
    B.slab(-2.07, 2.07, -1.07, 2.07, 5.0, 5.3, c["orange"])               # 下摆织带
    B.box(-2, 2, 2, 4, 7, 9, c["white"])                                  # 兜帽
    B.faces(-1, 1, 3, 4, 7, 9, BACK, c["grey"])
    for sg in (1, -1):                                                    # 兔耳：从兜帽两角垂在背后两侧（外白内橙）
        x0 = 2 if sg > 0 else -4
        B.box(x0, x0 + 2, 2, 3, 2, 9, c["white"])
        B.cut(x0, x0 + 2, 2, 3, 2, 3)
        B.box(x0 + (0 if sg > 0 else 1), x0 + (1 if sg > 0 else 2), 2, 3, 2, 3, c["white"])   # 耳尖收窄
        B.faces(x0, x0 + 2, 2, 3, 3, 9, FRONT, c["orange"])
        B.faces(x0, x0 + 2, 2, 3, 3, 8, PX if sg > 0 else NX, c["white"])
    B.slab(-2.3, 2.3, -1.3, -1.1, 8.4, 8.65, "#3A3A40")                  # 颈挂耳机：头梁
    for cx in (-2.8, 1.6):                                                # 两只白橙耳罩（橙圈白芯）
        B.slab(cx, cx + 1.2, -1.8, -0.5, 7.6, 8.8, c["orange"])
        B.slab(cx + 0.3, cx + 0.9, -1.88, -1.7, 7.9, 8.5, c["white"])
    # 腿：-X 过膝白橙条纹长袜 / +X 短袜，白橙厚底跑鞋
    VF.legs(M, M.skin, c["white"], sole=c["orange"])
    for P in M.parts["footA"], M.parts["footB"]:
        x0 = min(k[0] for k in P.vox)
        P.faces(x0, x0 + 2, -2, -1, 0, 1, FRONT, c["orange"])
        P.slab(x0 - 0.1, x0 + 2.1, -2.1, 1.1, 0.3, 0.45, c["sole"])       # 鞋底分层
    P = M.parts["footB"]
    P.box(-2, 0, -1, 1, 1, 4, c["white"])
    for z in (1, 3):
        P.box(-2, 0, -1, 1, z, z + 1, c["orange"])
    M.parts["footA"].box(0, 2, -1, 1, 1, 2, c["white"])
    M.parts["footA"].slab(2.0, 2.22, -0.7, 0.7, 2.3, 3.3, c["ink"])       # 大腿上的小战术包
    # 手臂：白袖、黑袖口、上臂外侧橙织带
    VF.arms(M, c["white"], cuff=c["ink"])
    M.parts["armA"].faces(3, 4, -1, 1, hz - 3, hz - 1, PX, c["orange"])
    M.parts["armB"].faces(-4, -3, -1, 1, hz - 3, hz - 1, NX, c["orange"])
    # 头：齐下巴、往外翘的波波头
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, -1, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 4)
    H.tint(-2, -1, -3, -2, hz + 3, hz + 6, c["orange"])                   # 额前一缕亮橙挑染（-X 一侧）
    H.tint(-2, -1, -2, 0, hz + 6, hz + 7, c["orange"])
    H.boxm(4, 5, -1, 2, hz - 1, hz + 2, c["hair"])                        # 发尾往外翘
    H.boxm(4, 5, 2, 4, hz, hz + 3, c["hair"])
    H.box(-4, 4, 3, 5, hz - 1, hz + 2, c["hair"])                         # 后脑蓬起来、后颈的发尾
    H.cut(-4, -3, 4, 5, hz - 1, hz + 2).cut(3, 4, 4, 5, hz - 1, hz + 2)
    H.faces(-3, 3, 4, 5, hz - 1, hz, BACK, c["hair_hi"])
    H.box(2, 4, -4, -3, hz + 5, hz + 7, c["orange"])                      # MI 发夹（头侧，只有一枚）
    H.slab(2.15, 2.4, -4.12, -3.95, hz + 5.25, hz + 6.6, c["white"])     # m
    H.slab(2.15, 3.15, -4.12, -3.95, hz + 6.35, hz + 6.6, c["white"])
    H.slab(2.9, 3.15, -4.12, -3.95, hz + 5.25, hz + 6.6, c["white"])
    H.slab(3.45, 3.7, -4.12, -3.95, hz + 5.25, hz + 6.6, c["white"])     # i
    VF.face(M, eye="#C2660E", lash="#2A1810", brow=c["hair"])
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    return M
