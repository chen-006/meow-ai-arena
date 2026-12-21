# -*- coding: utf-8 -*-
"""K2（阿联酋 MBZUAI IFM · K2-Horizon-375B；正式形象 v2 格斗外模，12-15 用户选 B 版"地平线探险家"，同日补体素）：
蜂蜜金蓬松长发，一条很粗的长麻花辫从 -X 肩前垂到腰下（辫尾黑蝴蝶结 + 金发梢）；头顶 +X 一枚象牙白圆扣发饰（官方标：黑色圆点 + 短连杆排成的球面节点网，细金边）；
黑金长外套（无袖、立领、金滚边，下摆敞开翻出金色里子，下摆金色等高线），-X 肩一块黑金短护肩；米白罗纹衬衫（金色门襟）、胸前黑色横带、黑宽腰带金方扣；
+X 腰侧挂三支小玻璃数据管；黑长裤、蜂蜜棕高帮系带靴（黑鞋头）；-X 手握一枚金壳青金蓝表盘的指南针怀表（戴黑色露指手套）。
第 13 集格斗身材（voxfight）：怀表挪到 -X 拳头外侧（面朝前，不挡出拳）；麻花辫挂在 tailR（会甩）；个子高挑（腿加长 2 格）。
主色取"暗金"（不落进 Opus / MiMo / Sonnet 那一段橙色，也和 Mistral 的风衣驼、Luna 的月光金、Grok 的亮金拉开）。"""
import math

from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, NZ, PX, NX
import voxfight as VF

KEY = "k2"
LABEL = "K2"
COLOR = "#846000"
NOTES = ("暗金", ["蜂蜜金长发 · 粗麻花辫", "节点网圆扣发饰 · 指南针怀表", "黑金长外套 · 黑长裤 · 高帮靴"])
PAL = dict(hair="#E49A32", hair_hi="#F6C262", hair_d="#B26C1E", hair_m="#CC8428",
           coat="#1C1D24", coat_l="#30323C", gold="#D8A840", gold_d="#A87A28", lining="#E6AE3C", lining_d="#C08A2A",
           shirt="#F2E8D4", shirt_d="#DCCFB4", strap="#24252C", pants="#1F2028", pants_d="#2E2F38",
           boot="#D6A45A", boot_d="#A87838", toe="#2A2420", glove="#26272E",
           watch="#D4A040", watch_d="#9A7024", face="#2450D6", face_l="#9CC0FF",
           vial="#D6EAF2", vial_l="#F4D46A", disc="#F6F3EC", dot="#1E1C1D", bow="#22232A")


def _disc(H, cx, cz, r, y0, y1, col, n=9):
    """面朝前（-Y）的圆片：按高度切成 n 层横条，每层宽 2√(r²-dz²)。"""
    for i in range(n):
        za = cz - r + 2 * r * i / n
        zb = cz - r + 2 * r * (i + 1) / n
        dz = abs((za + zb) / 2 - cz)
        w = math.sqrt(max(0.0, r * r - dz * dz))
        H.slab(cx - w, cx + w, y0, y1, za, zb, col)


def _node_logo(H, cx, cz, r, y, c):
    """K2 / MBZUAI IFM 官方标：象牙白圆扣、细金边，上面黑圆点 + 短连杆排成两三道弯折的节点链（球面网格的感觉）。"""
    _disc(H, cx, cz, r + 0.12, y - 0.12, y, c["gold"])
    _disc(H, cx, cz, r, y - 0.2, y - 0.08, c["disc"])
    pts = [(-0.62, 0.38), (-0.28, 0.56), (0.08, 0.34), (0.44, 0.5),
           (-0.7, -0.06), (-0.34, 0.06), (0.0, -0.14), (0.36, -0.02), (0.68, -0.22),
           (-0.38, -0.48), (0.04, -0.6), (0.38, -0.44)]
    links = [(0, 1), (1, 2), (2, 3), (4, 5), (5, 6), (6, 7), (7, 8), (9, 10), (10, 11), (1, 5), (2, 6), (6, 10), (7, 11)]
    for a, b in links:                                                      # 连杆（细线，几段小块拼）
        (xa, za), (xb, zb) = pts[a], pts[b]
        for k in range(4):
            t = (k + 0.5) / 4
            x = cx + (xa + (xb - xa) * t) * r
            z = cz + (za + (zb - za) * t) * r
            H.slab(x - 0.05, x + 0.05, y - 0.26, y - 0.18, z - 0.05, z + 0.05, c["dot"])
    for (u, v) in pts:                                                      # 圆点
        s = 0.11 if abs(u) < 0.5 else 0.09
        H.slab(cx + u * r - s, cx + u * r + s, y - 0.3, y - 0.18, cz + v * r - s, cz + v * r + s, c["dot"])


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # ---- 黑金长外套下摆：两侧、背后到小腿，前面从腰下敞开（露黑长裤），里子金色往外翻；下摆金滚边 + 金色等高线
    B.box(-3, 3, 0, 3, 1, 2, c["coat"])
    B.box(-3, 3, -1, 3, 2, 5, c["coat"])
    B.cut(-1, 1, -1, 0, 1, 5)
    B.chamfer(-3, 3, -1, 3, 1, 5)
    B.box(-3, -1, -2, -1, 2, 5, c["coat"]).box(1, 3, -2, -1, 2, 5, c["coat"])
    B.cut(-3, -2, -2, -1, 2, 5).cut(2, 3, -2, -1, 2, 5)
    B.faces(-2, -1, -2, 0, 2, 5, PX, c["lining"]).faces(1, 2, -2, 0, 2, 5, NX, c["lining"])   # 前襟里子（金）
    B.faces(-3, 3, -2, 3, 1, 3, NZ, c["lining_d"])
    B.faces(-2, -1, -2, -1, 2, 3, FRONT, c["lining"]).faces(1, 2, -2, -1, 2, 3, FRONT, c["lining"])   # 下摆翻出的金里
    B.slab(-1.12, -0.98, -2.1, -1.0, 2.0, 5.0, c["gold"]).slab(0.98, 1.12, -2.1, -1.0, 2.0, 5.0, c["gold"])   # 门襟金边
    B.slab(-3.07, 3.07, -1.07, 3.07, 1.0, 1.16, c["gold"])                 # 下摆金滚边
    for (x0, x1, y, z) in ((-3.08, -3.02, None, 1.55), (3.02, 3.08, None, 1.55)):   # 两侧等高线（两道起伏）
        for k in range(8):
            yy = -0.9 + k * 0.45
            zz = z + 0.22 * math.sin(k * 1.3) + 0.0
            B.slab(x0, x1, yy, yy + 0.45, zz, zz + 0.09, c["gold"])
            B.slab(x0, x1, yy, yy + 0.45, zz + 0.55 + 0.15 * math.sin(k * 0.9 + 1), zz + 0.64 + 0.15 * math.sin(k * 0.9 + 1), c["gold_d"])
    for k in range(10):                                                    # 背面等高线
        x = -2.9 + k * 0.58
        zz = 1.5 + 0.25 * math.sin(k * 1.1)
        B.slab(x, x + 0.58, 3.02, 3.08, zz, zz + 0.09, c["gold"])
        B.slab(x, x + 0.58, 3.02, 3.08, zz + 0.62 + 0.18 * math.sin(k * 0.8 + 2), zz + 0.71 + 0.18 * math.sin(k * 0.8 + 2), c["gold_d"])
    # ---- 上身：黑外套（立领、金边）+ 米白罗纹衬衫（金门襟）+ 胸前黑横带 + 黑宽腰带金方扣
    B.box(-2, 2, -1, 2, 5, 9, c["coat"])
    B.faces(-1, 1, -1, 0, 5, 9, FRONT, c["shirt"])
    for x in (-0.62, -0.22, 0.38):                                         # 罗纹
        B.slab(x, x + 0.08, -1.06, -0.98, 5.6, 8.5, c["shirt_d"])
    B.slab(-0.1, 0.1, -1.1, -0.98, 5.5, 8.6, c["gold"])                    # 金门襟
    B.slab(-1.12, -0.98, -1.14, -0.98, 5.0, 9.0, c["gold"]).slab(0.98, 1.12, -1.14, -0.98, 5.0, 9.0, c["gold"])
    B.slab(-2.06, 2.06, -1.1, 2.06, 7.25, 7.6, c["strap"])                 # 胸前黑横带
    B.slab(-0.28, 0.28, -1.18, -1.06, 7.2, 7.65, c["gold"])
    B.slab(-2.08, 2.08, -1.1, 2.08, 4.85, 5.5, c["strap"])                 # 黑宽腰带
    B.slab(-0.45, 0.45, -1.2, -1.06, 4.8, 5.55, c["gold"])                 # 金方扣
    B.slab(-0.22, 0.22, -1.24, -1.16, 5.0, 5.35, c["strap"])
    B.slab(-1.0, 1.0, -1.2, -0.9, 8.6, 9.45, c["coat"])                    # 立领（前面开口）
    B.slab(-0.3, 0.3, -1.24, -1.18, 8.6, 9.45, c["shirt"])
    B.slab(-1.04, 1.04, -1.26, -0.86, 9.4, 9.52, c["gold"])
    B.slab(-2.06, 2.06, 1.94, 2.1, 9.0, 9.55, c["coat"]).slab(-2.06, 2.06, 1.9, 2.14, 9.5, 9.6, c["gold"])
    # +X 腰侧三支玻璃数据管（金盖、里面亮黄）
    for k in range(3):
        x = 1.05 + k * 0.42
        B.slab(x, x + 0.3, -2.32, -2.04, 3.85, 4.75, c["vial"])
        B.slab(x + 0.05, x + 0.25, -2.36, -2.3, 3.95, 4.45, c["vial_l"])
        B.slab(x - 0.02, x + 0.32, -2.34, -2.02, 4.7, 4.88, c["gold"])
    B.slab(1.0, 2.3, -2.2, -2.04, 4.84, 4.95, c["strap"])
    # ---- 腿：黑长裤 + 蜂蜜棕高帮系带靴（到小腿上、黑鞋头、靴口金扣）
    VF.legs(M, c["pants"], c["boot"], shoe_h=2, sole=c["toe"])
    for P, sg in ((M.parts["footA"], 1), (M.parts["footB"], -1)):
        x0 = min(k[0] for k in P.vox)
        P.box(x0, x0 + 2, -2, -1, 0, 1, c["toe"])                           # 黑鞋头
        P.faces(x0, x0 + 2, -1, 0, 0, 1, FRONT, c["toe"])
        P.slab(x0 - 0.1, x0 + 2.1, -1.1, 1.1, 2.0, 2.55, c["boot"])         # 靴筒加高
        P.slab(x0 - 0.12, x0 + 2.12, -1.12, 1.12, 2.45, 2.62, c["boot_d"])
        for z in (1.1, 1.5, 1.9, 2.3):                                     # 交叉鞋带
            P.slab(x0 + 0.45, x0 + 1.55, -1.16, -1.1, z, z + 0.1, c["toe"])
        xo = x0 + 2.12 if sg > 0 else x0 - 0.18
        P.slab(xo, xo + 0.06, -0.4, 0.3, 2.1, 2.45, c["gold"])
        P.slab(x0 + 0.85, x0 + 1.15, -1.1, -1.0, 2.7, 4.0, c["pants_d"])    # 裤线
    # ---- 手臂：米白长袖（外套无袖），袖口黑罗纹 + 金边；-X 手黑色露指手套、握指南针怀表；-X 肩一块黑金短护肩
    VF.arms(M, c["shirt"], cuff=c["strap"])
    for nm in ("armA", "armB"):
        P = M.parts[nm]
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.06, x0 + 2.06, -1.06, 1.06, hz - 2.12, hz - 1.96, c["gold"])
        P.slab(x0 - 0.04, x0 + 2.04, -1.04, 1.04, hz - 1.3, hz - 0.2, c["shirt"])
    A = M.parts["armB"]
    zf = hz - 5
    A.tint(-4, -2, -1, 1, zf, zf + 2, c["glove"])                           # 露指手套（指缝面漆还是肤色）
    A.slab(-4.5, -1.6, -1.35, 1.35, hz - 1.35, hz + 0.25, c["coat"])        # 短护肩
    A.slab(-4.55, -1.55, -1.4, 1.4, hz - 1.5, hz - 1.3, c["gold"])
    A.slab(-4.55, -4.45, -1.4, 1.4, hz - 1.4, hz + 0.2, c["gold"])
    # 指南针怀表：挂在 -X 腰前（金链连到腰带），金壳、青金蓝表盘、罗盘指针
    wx, wz = -1.55, 3.55
    _disc(B, wx, wz, 0.82, -2.5, -2.08, c["watch"])
    _disc(B, wx, wz, 0.62, -2.58, -2.46, c["face"])
    B.slab(wx - 0.06, wx + 0.06, -2.64, -2.56, wz - 0.45, wz + 0.45, c["face_l"])
    B.slab(wx - 0.45, wx + 0.45, -2.64, -2.56, wz - 0.05, wz + 0.05, c["watch_d"])
    B.slab(wx - 0.12, wx + 0.12, -2.4, -2.14, wz + 0.8, wz + 1.05, c["watch"])   # 表冠
    for k in range(4):                                                     # 金链
        B.slab(wx - 0.05 + k * 0.12, wx + 0.05 + k * 0.12, -2.28, -2.16, wz + 1.05 + k * 0.2, wz + 1.25 + k * 0.2, c["gold"])
    # ---- 头：蜂蜜金蓬松长发（碎刘海、两侧及肩）
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, -1, 1, 2), bangs2=(-3, -1, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 2, z1=hz + 4, tip=c["hair_hi"])
    H.boxm(4, 5, -1, 3, hz - 1, hz + 4, c["hair"])
    H.cut(4, 5, -1, 0, hz + 3, hz + 4).cut(-5, -4, -1, 0, hz + 3, hz + 4)
    H.box(-4, 4, 2, 4, hz - 2, hz, c["hair"])
    H.tint(-5, 5, -3, 4, hz - 2, hz, c["hair_m"], only=c["hair"])
    for (y, z) in ((0, 1), (1, 3), (2, 0)):
        H.face(4, y, hz + z, PX, c["hair_hi"]).face(-5, y, hz + z, NX, c["hair_hi"])
    H.face(-1, -3, hz + 3, FRONT, c["hair_d"]).face(1, -3, hz + 3, FRONT, c["hair_hi"])
    H.put(0, 0, hz + 7, c["hair"]).put(0, 0, hz + 8, c["hair"]).put(1, 0, hz + 9, c["hair_hi"])   # 呆毛
    H.put(-2, 1, hz + 7, c["hair"]).put(2, -1, hz + 7, c["hair"])
    # -X 脑侧辫根（从耳后编起）
    H.box(-5, -4, 0, 3, hz, hz + 3, c["hair_d"])
    # 头顶 +X 节点网圆扣
    _node_logo(H, 2.45, hz + 5.75, 1.12, -3.04, c)
    # 粗麻花辫：tailR，从 -X 耳后绕到肩前，垂到腰下；一节深一节浅、左右错开；辫尾黑蝴蝶结 + 金发梢
    T = M.part("tailR", (-5.0, 0.0, hz + 1.0))
    for z in range(hz - 4, hz + 2):
        col = c["hair_d"] if z % 2 == 0 else c["hair"]
        T.box(-6, -4, -2, 0, z, z + 1, col)
        if z % 2 == 0:
            T.face(-6, -2, z, FRONT, c["hair_hi"]).face(-5, -2, z, FRONT, c["hair"])
        else:
            T.face(-5, -2, z, FRONT, c["hair_hi"]).face(-6, -2, z, FRONT, c["hair_m"])
    T.box(-6, -4, -1, 1, hz, hz + 2, c["hair"])
    T.box(-6, -4, -2, 0, hz - 5, hz - 4, c["bow"])                         # 辫尾黑缎带蝴蝶结（两翼伸出辫子两边）
    T.slab(-6.7, -3.3, -2.25, -2.0, hz - 5.25, hz - 3.75, c["bow"])
    T.slab(-5.25, -4.75, -2.32, -2.2, hz - 5.1, hz - 3.9, c["gold"])
    T.slab(-5.9, -5.6, -2.2, -2.0, hz - 6.3, hz - 5.2, c["bow"]).slab(-4.4, -4.1, -2.2, -2.0, hz - 6.5, hz - 5.2, c["bow"])
    T.box(-6, -4, -2, 0, hz - 7, hz - 5, c["hair_m"])                     # 散开的发梢
    T.cut(-6, -5, -2, -1, hz - 7, hz - 6).cut(-5, -4, -1, 0, hz - 7, hz - 6)
    T.box(-6, -5, -1, 0, hz - 8, hz - 7, c["hair_hi"])
    # 脑后：到肩胛的蓬松长发
    VF.hair_long(M, c["hair"], -4, 5, z0=hz - 3, z1=hz + 2, wavy=True, tip=c["hair_hi"], tip_rows=1, shade=c["hair_m"],
                 shade_rows=1, strands=c["hair_d"])
    M.hair_swing = 0.7
    VF.face(M, eye="#2B5CE0", lash="#3A2814", brow=c["hair_d"])
    VF.long_legs(M, 2)
    team_scarf(M, team)
    M.pal = c
    return M
