# -*- coding: utf-8 -*-
"""Mistral（第 7 集旧形象沿用，12-15 补体素；照 AI娘人设图全集_20261021\\Mistral.png 做，不重新设计）：
浅亚麻棕的蓬松长卷发（垂到背中），歪戴一顶橘红贝雷帽（+X 帽侧一枚橙黄红像素方块胸针）、琥珀色眼睛；
红橙黄米白像素格纹长围巾（流苏），一头垂在 +X 胸前、一头甩到身后；米白长风衣（橘色里子、双排金扣、肩章、袖口扣带、腰侧垂着扣环腰带），
里面藏青白条纹海魂衫、棕皮带金扣，深炭灰阔腿长裤，棕色短靴（金扣）。
第 13 集格斗身材（voxfight）：围巾长的那头甩过肩搭在背后头发上（挂在 hairback 上，跟头发一起甩）；风衣前襟敞开露出两条裤腿；个子高挑（腿加长 2 格）。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, NZ, PX, NX
import voxfight as VF

KEY = "mistral"
LABEL = "Mistral"
COLOR = "#A88048"
NOTES = ("风衣驼", ["浅亚麻棕长卷发 · 橘红贝雷帽", "像素胸针 · 红橙黄像素格纹围巾", "米白风衣橘里 · 海魂衫 · 阔腿裤"])
PAL = dict(hair="#C2A08A", hair_hi="#DCC3AF", hair_d="#94745F", hair_m="#B08E78",
           beret="#DA522C", beret_d="#B23E22", beret_l="#EE6E3E",
           px_r="#E2402A", px_o="#F58A2E", px_y="#FFC63C", px_c="#FFF0D6",
           coat="#F2E7D4", coat_d="#DCCBB2", lining="#EE7A2C", lining_d="#C85E1E",
           navy="#2A3052", white="#F8F6F2", belt="#7A4A2C", gold="#D6AE5A",
           pants="#36323C", pants_d="#29262F", boot="#7C4428", boot_d="#55301C")
_PX = ("px_r", "px_o", "px_y", "px_o", "px_c", "px_y")


def _pix(x, y, z):
    """围巾的像素格：红橙黄米白按斜向错开排。"""
    return _PX[(x + 2 * y + 3 * z) % len(_PX)]


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # ---- 米白长风衣下摆：两侧、背后长到小腿（z 1），前襟两片到膝（z 2），前面敞开露出裤腿；里子橘色
    B.box(-3, 3, 0, 3, 1, 2, c["coat"])
    B.box(-3, 3, -1, 3, 2, 5, c["coat"])
    B.cut(-1, 1, -1, 0, 1, 5)
    B.chamfer(-3, 3, -1, 3, 1, 5)
    B.box(-3, -1, -2, -1, 2, 5, c["coat"]).box(1, 3, -2, -1, 2, 5, c["coat"])
    B.cut(-3, -2, -2, -1, 2, 5).cut(2, 3, -2, -1, 2, 5)
    B.faces(-2, -1, -2, 0, 2, 5, PX, c["lining"]).faces(1, 2, -2, 0, 2, 5, NX, c["lining"])   # 前襟里子
    B.faces(-3, 3, -2, 3, 1, 3, NZ, c["lining_d"])
    B.slab(-1.12, -0.98, -2.1, -1.0, 2.0, 5.0, c["lining"]).slab(0.98, 1.12, -2.1, -1.0, 2.0, 5.0, c["lining"])
    B.slab(-2.07, 2.07, -1.07, 3.07, 1.0, 1.2, c["coat_d"])                # 下摆压线
    B.slab(-0.06, 0.06, 2.98, 3.1, 1.0, 4.2, c["coat_d"])                  # 背后开衩
    # 风衣腰带：扣在腰上，+X 侧垂下一截带金扣环
    B.slab(-2.08, 2.08, -1.08, 2.08, 5.0, 5.4, c["coat_d"])
    B.slab(2.0, 2.16, -0.5, 0.1, 3.4, 5.0, c["coat_d"])
    B.slab(1.96, 2.2, -0.6, 0.2, 3.1, 3.5, c["gold"])
    # ---- 上身：风衣（翻领、双排金扣、前襟敞开）+ 海魂衫 + 棕皮带
    B.box(-2, 2, -1, 2, 5, 9, c["coat"])
    B.faces(-1, 1, -1, 0, 5, 9, FRONT, c["white"])
    for z in (5.75, 6.35, 6.95, 7.55, 8.15):                               # 海魂衫条纹
        B.slab(-1.0, 1.0, -1.06, -0.98, z, z + 0.28, c["navy"])
    B.slab(-1.02, 1.02, -1.12, -0.98, 5.1, 5.45, c["belt"])               # 棕皮带 + 金扣
    B.slab(-0.3, 0.3, -1.18, -1.06, 5.05, 5.5, c["gold"])
    B.slab(-0.15, 0.15, -1.2, -1.14, 5.15, 5.4, c["belt"])
    B.faces(-2, -1, -1, 0, 7, 9, FRONT, c["coat_d"]).faces(1, 2, -1, 0, 7, 9, FRONT, c["coat_d"])   # 翻领
    B.slab(-1.12, -0.98, -1.14, -0.98, 5.0, 9.0, c["lining"]).slab(0.98, 1.12, -1.14, -0.98, 5.0, 9.0, c["lining"])
    for z in (5.75, 6.55):
        B.slab(-1.75, -1.45, -1.12, -1.0, z, z + 0.3, c["gold"]).slab(1.45, 1.75, -1.12, -1.0, z, z + 0.3, c["gold"])
    # ---- 像素格纹围巾：领口一圈 + +X 胸前垂一头（流苏）；长的那头在后面头发那里画
    for x in range(-2, 2):
        for y in range(-2, 3):
            B.put(x, y, 8, c[_pix(x, y, 8)])
    B.put(1, -3, 8, c["px_r"])                                            # +X 领口打的结
    for z in (6, 7):                                                      # 垂在 +X 翻领上的一头（中间露出海魂衫）
        B.put(1, -2, z, c[_pix(1, -2, z)])
    for k, col in enumerate(("px_o", "px_y", "px_r", "px_o")):
        x = 1.06 + k * 0.24
        B.slab(x, x + 0.13, -1.92, -1.8, 5.35, 6.0, c[col])
    # ---- 腿：深炭灰阔腿裤（裤脚外扩、盖住靴口）+ 棕短靴（金扣、鞋跟）
    VF.legs(M, c["pants"], c["boot"], shoe_h=2, sole=c["boot_d"])
    for P, sg in ((M.parts["footA"], 1), (M.parts["footB"], -1)):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.16, x0 + 2.16, -1.16, 1.16, 1.55, 2.35, c["pants"])  # 阔腿裤脚
        P.slab(x0 - 0.17, x0 + 2.17, -1.17, 1.17, 1.55, 1.68, c["pants_d"])
        P.slab(x0 + 0.85, x0 + 1.15, -1.1, -0.98, 2.4, 4.0, c["pants_d"])  # 裤线
        P.slab(x0 - 0.06, x0 + 2.06, -1.06, 1.06, 0.95, 1.2, c["boot_d"])  # 靴扣带
        xo = x0 + 2 if sg > 0 else x0
        P.slab(xo - 0.06 if sg > 0 else xo - 0.12, xo + 0.12 if sg > 0 else xo + 0.06, -0.5, 0.1, 0.9, 1.25, c["gold"])
        P.slab(x0 + 0.3, x0 + 1.7, 0.55, 1.08, 0.0, 0.45, c["boot_d"])     # 鞋跟
    # ---- 手臂：风衣袖（上臂宽松、肩章、袖口扣带金扣），袖口露一圈海魂衫条纹
    VF.arms(M, c["coat"], cuff=c["white"])
    for nm, sg in (("armA", 1), ("armB", -1)):
        P = M.parts[nm]
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.14, x0 + 2.14, -1.14, 1.14, hz - 2.0, hz - 0.2, c["coat"])
        P.slab(x0 - 0.04, x0 + 2.04, -0.5, 0.5, hz - 0.12, hz + 0.08, c["coat_d"])     # 肩章
        P.slab(x0 + (1.3 if sg > 0 else 0.4), x0 + (1.6 if sg > 0 else 0.7), -0.15, 0.15, hz + 0.08, hz + 0.18, c["gold"])
        P.slab(x0 - 0.07, x0 + 2.07, -1.07, 1.07, hz - 2.75, hz - 2.55, c["navy"])     # 海魂衫袖口条纹
        P.slab(x0 - 0.16, x0 + 2.16, -1.16, 1.16, hz - 2.4, hz - 2.05, c["coat_d"])    # 袖口扣带
        xo = x0 + 2.16 if sg > 0 else x0 - 0.22
        P.slab(xo, xo + 0.06, -0.3, 0.3, hz - 2.5, hz - 1.95, c["gold"])
    # ---- 头：浅亚麻棕蓬松长卷发 + 歪戴的橘红贝雷帽
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, -1, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 2, z1=hz + 4, tip=c["hair_hi"])
    H.boxm(4, 5, 0, 3, hz - 1, hz + 4, c["hair"])                          # 两侧蓬松的卷发（在耳后，垂到肩）
    H.cut(4, 5, 0, 1, hz - 1, hz).cut(-5, -4, 0, 1, hz - 1, hz)
    H.cut(4, 5, 2, 3, hz + 3, hz + 4).cut(-5, -4, 2, 3, hz + 3, hz + 4)
    H.put(-5, 1, hz + 1, c["hair_m"]).put(4, 0, hz + 2, c["hair_m"])          # 往外飘的两缕
    H.box(-4, 4, 2, 4, hz - 2, hz, c["hair"])
    H.tint(-5, 5, -3, 4, hz - 2, hz, c["hair_m"], only=c["hair"])
    for (y, z) in ((0, 0), (1, 2), (2, 1)):                                # 卷发的明暗丝
        H.face(4, y, hz + z, PX, c["hair_d"] if y % 2 else c["hair_hi"])
        H.face(-5, y, hz + z, NX, c["hair_d"] if y % 2 else c["hair_hi"])
    # 贝雷帽（扁圆、往 +X 歪）：帽口一圈 → 比头宽一圈的扁帽身（+X 那边往下耷）→ 薄薄鼓起的帽顶 + 小帽梗
    H.box(-4, 4, -3, 4, hz + 6, hz + 7, c["beret_d"])
    for (x, y) in ((-4, -3), (3, -3), (-4, 3), (3, 3)):
        H.cut(x, x + 1, y, y + 1, hz + 6, hz + 7)
    H.box(-5, 6, -4, 5, hz + 7, hz + 8, c["beret"])
    for (x, y) in ((-5, -4), (5, -4), (-5, 4), (5, 4), (-5, -3), (5, -3), (-5, 3), (5, 3), (-4, -4), (4, -4), (-4, 4), (4, 4)):
        H.cut(x, x + 1, y, y + 1, hz + 7, hz + 8)
    H.box(4, 6, -3, 4, hz + 6, hz + 7, c["beret"])                         # +X 帽身往下耷
    H.cut(5, 6, -3, -2, hz + 6, hz + 7).cut(5, 6, 3, 4, hz + 6, hz + 7)
    H.faces(-5, 6, -4, 5, hz + 7, hz + 8, TOP, c["beret_l"])
    H.slab(-3.2, 4.2, -2.6, 3.6, hz + 8.0, hz + 8.4, c["beret"])           # 鼓起的帽顶（薄）
    H.slab(-2.2, 3.2, -1.6, 2.6, hz + 8.4, hz + 8.6, c["beret_l"])
    H.slab(0.75, 1.25, 0.25, 0.75, hz + 8.6, hz + 9.1, c["beret_d"])        # 小帽梗
    # +X 帽侧像素方块胸针（Mistral 的像素标：橙黄红小方块）
    for (i, j, k) in ((0, 2, "px_y"), (1, 2, "px_o"), (0, 1, "px_o"), (1, 1, "px_y"), (2, 1, "px_r"),
                      (1, 0, "px_r"), (2, 0, "px_o"), (2, 2, "px_y")):
        x = 2.4 + i * 0.4
        z = hz + 7.04 + j * 0.32
        H.slab(x, x + 0.38, -4.16, -4.02, z, z + 0.3, c[k])
    # 脑后长卷发：垂到背中，发梢浅一号；围巾长的那头甩过 -X 肩、搭在背后的头发上（跟头发一起甩）
    P = VF.hair_long(M, c["hair"], -5, 5, z0=4, z1=hz + 2, wavy=True, tip=c["hair_hi"], tip_rows=1, shade=c["hair_m"],
                     shade_rows=2, strands=c["hair_d"])
    for x in (-3, -2):
        for z in range(5, hz + 2):
            P.put(x, 5, z, c[_pix(x, 5, z)])
    for k, col in enumerate(("px_o", "px_y", "px_r", "px_o", "px_y", "px_o", "px_r", "px_y")):
        x = -2.95 + k * 0.24
        P.slab(x, x + 0.13, 5.3, 5.42, 4.3, 5.0, c[col])
    M.hair_swing = 0.8
    VF.face(M, eye="#D08A28", lash="#5A3418", brow=c["hair_d"])
    VF.long_legs(M, 2)
    team_scarf(M, team)
    M.pal = c
    return M
