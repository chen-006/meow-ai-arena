# -*- coding: utf-8 -*-
"""Sarvam（印度 Sarvam AI · Sarvam-105B；正式形象 v2 格斗外模，12-15 用户选 A 版"班加罗尔新锐"，同日补体素）：
乌黑长直发（泛孔雀青光泽）垂到腰，-X 一侧散发垂在肩前，+X 一侧编一条长麻花辫垂到腰（辫尾藏红花色缎带 + 小流苏）；
头顶 +X 一枚象牙白圆扣发饰（官方标：八瓣交错几何莲花 + 正中小菱形，黑线、细金边）；
孔雀青修身立领短外套（立领、袖口金滚边，前襟一排小金扣），米白长袖打底；藏红花色半透明薄纱斜披帛：从 +X 肩斜过胸前到 -X 腰、再垂到膝（金铃流苏）；
深孔雀墨青过膝百褶长裙（下摆一道藏红花金几何镂空花边）；米白中筒袜、深墨青短靴金扣；-X 手握一枚古铜圆盘语音终端（暖金声波环），+X 手腕两枚细金镯。
第 13 集格斗身材（voxfight）：圆盘终端挪到 -X 拳头外侧（面朝前，不挡出拳）；麻花辫挂在 tailL（会甩）；个子中等（腿加长 1 格）。"""
import math

from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, NZ, PX, NX
import voxfight as VF

KEY = "sarvam"
LABEL = "Sarvam"
COLOR = "#28545C"
NOTES = ("孔雀青", ["乌黑长发 · 单侧长麻花辫", "莲花圆扣发饰 · 藏红花斜披帛", "孔雀青立领短装 · 墨青百褶长裙"])
PAL = dict(hair="#1E2030", hair_hi="#2C6272", hair_d="#121420", hair_m="#24303E",
           jacket="#1A5E6A", jacket_d="#124650", jacket_l="#2A7480", gold="#D8A848", gold_d="#A87C30",
           cream="#F6EEDC", cream_d="#E2D6BE",
           sash="#F09A3A", sash_d="#D07828", sash_l="#F8BC6C",
           skirt="#143A4A", skirt_d="#0C2A38", skirt_l="#1E4C5E", jali="#E0A040", jali_d="#B87428",
           sock="#F4ECD8", boot="#173E4C", boot_d="#0E2A36",
           disc_b="#A0703A", disc_d="#6E4A24", wave="#FFB848",
           clip="#F7F2E8", lotus="#18181B", ribbon="#F09030")


def _disc(H, cx, cz, r, y0, y1, col, n=9):
    """面朝前（-Y）的圆片：按高度切成 n 层横条。"""
    for i in range(n):
        za = cz - r + 2 * r * i / n
        zb = cz - r + 2 * r * (i + 1) / n
        dz = abs((za + zb) / 2 - cz)
        w = math.sqrt(max(0.0, r * r - dz * dz))
        H.slab(cx - w, cx + w, y0, y1, za, zb, col)


def _lotus_logo(H, cx, cz, r, y, c):
    """Sarvam 官方标：象牙白圆扣、细金边，上面八片交错的尖弧花瓣（黑线）+ 正中一颗小菱形。
    体素里简化成：一圈黑色八角环（花瓣交错处）+ 八个往外的尖瓣（每瓣两道斜线）+ 中心菱形。"""
    _disc(H, cx, cz, r + 0.12, y - 0.12, y, c["gold"])
    _disc(H, cx, cz, r, y - 0.2, y - 0.08, c["clip"])
    t = 0.07
    for k in range(16):                                                     # 内圈（半径 0.42r 的环）
        a = 2 * math.pi * k / 16
        x, z = cx + 0.42 * r * math.cos(a), cz + 0.42 * r * math.sin(a)
        H.slab(x - t, x + t, y - 0.28, y - 0.18, z - t, z + t, c["lotus"])
    for k in range(8):                                                      # 八片尖瓣：从内圈两侧往外收到尖
        a = 2 * math.pi * (k + 0.5) / 8
        for side in (-1, 1):
            a0 = a + side * math.pi / 8
            for j in range(5):
                u = j / 4
                rr = 0.42 * r + u * 0.46 * r
                aa = a0 + (a - a0) * u
                x, z = cx + rr * math.cos(aa), cz + rr * math.sin(aa)
                H.slab(x - t, x + t, y - 0.28, y - 0.18, z - t, z + t, c["lotus"])
    for (dx, dz, s) in ((0, 0, 0.14), (0, 0.12, 0.07), (0, -0.12, 0.07), (0.12, 0, 0.07), (-0.12, 0, 0.07)):   # 中心菱形
        H.slab(cx + dx - s, cx + dx + s, y - 0.3, y - 0.18, cz + dz - s, cz + dz + s, c["lotus"])


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # ---- 深孔雀墨青过膝百褶长裙（下宽上窄），竖褶隔一格一道亮，下摆一道藏红花金几何花边
    B.box(-3, 3, -2, 3, 1, 3, c["skirt"]).chamfer(-3, 3, -2, 3, 1, 3)
    B.box(-3, 3, -1, 3, 3, 5, c["skirt"]).chamfer(-3, 3, -1, 3, 3, 5)
    B.box(-2, 2, -2, -1, 3, 5, c["skirt"])
    for x in range(-2, 2):
        col = c["skirt_l"] if x % 2 == 0 else c["skirt_d"]
        B.faces(x, x + 1, -2, -1, 1, 5, FRONT, col)
    for y in range(-1, 2):
        col = c["skirt_l"] if y % 2 == 0 else c["skirt_d"]
        B.faces(2, 3, y, y + 1, 1, 5, PX, col).faces(-3, -2, y, y + 1, 1, 5, NX, col)
    B.faces(-3, 3, -2, 3, 1, 2, NZ, c["skirt_d"])
    for (x0, x1, y0, y1) in ((-2.0, 2.0, -2.1, -1.98), (-2.0, 2.0, 2.98, 3.1), (-3.1, -2.98, -1.0, 2.0), (2.98, 3.1, -1.0, 2.0)):
        B.slab(x0, x1, y0, y1, 1.1, 1.22, c["jali"])
        B.slab(x0, x1, y0, y1, 1.68, 1.78, c["jali"])
    for k in range(10):                                                    # 镂空花窗：前面一排小菱形
        x = -1.85 + k * 0.4
        B.slab(x, x + 0.26, -2.14, -2.04, 1.3, 1.6, c["jali"] if k % 2 == 0 else c["jali_d"])
        B.slab(x + 0.08, x + 0.18, -2.17, -2.12, 1.38, 1.52, c["skirt_d"])
    for k in range(7):
        y = -0.85 + k * 0.4
        for sx in (-3.14, 3.04):
            B.slab(sx, sx + 0.1, y, y + 0.26, 1.3, 1.6, c["jali"] if k % 2 == 0 else c["jali_d"])
    # ---- 上身：孔雀青立领短外套（到腰）、下摆露一圈米白打底；前襟一排小金扣
    B.box(-2, 2, -1, 2, 5, 9, c["jacket"])
    B.slab(-2.05, 2.05, -1.05, 2.05, 5.0, 5.28, c["cream"])
    B.slab(-2.07, 2.07, -1.07, 2.07, 5.28, 5.4, c["gold"])                 # 外套下摆金滚边
    B.slab(-1.0, 1.0, -1.18, -0.9, 8.55, 9.4, c["jacket"])                 # 立领
    B.slab(-1.04, 1.04, -1.22, -0.86, 9.32, 9.44, c["gold"])
    B.slab(-0.08, 0.08, -1.24, -1.16, 8.55, 9.32, c["gold_d"])
    B.slab(-2.06, 2.06, 1.94, 2.1, 9.0, 9.4, c["jacket"]).slab(-2.06, 2.06, 1.9, 2.14, 9.32, 9.44, c["gold"])
    B.slab(-0.62, -0.5, -1.08, -0.98, 5.4, 8.55, c["gold_d"])              # 斜襟线
    for z in (5.75, 6.45, 7.15, 7.85):                                     # 小金扣
        B.slab(-0.95, -0.7, -1.14, -1.02, z, z + 0.25, c["gold"])
    # ---- 藏红花薄纱斜披帛：+X 肩 → 斜过胸前 → -X 腰，再从 -X 腰前垂到膝（金铃流苏）
    B.slab(0.5, 2.15, -1.2, 2.2, 8.95, 9.16, c["sash"])                    # 搭在 +X 肩上
    B.slab(0.9, 2.1, 2.04, 2.22, 6.4, 9.0, c["sash_d"])                    # 背后垂一截
    for i in range(8):                                                     # 胸前斜带（八级台阶）
        x = 1.15 - i * 0.48
        z = 9.0 - i * 0.48
        B.slab(x - 0.55, x + 0.75, -1.2, -1.06, z - 0.95, z, c["sash"])
    for i in range(8):
        x = 1.15 - i * 0.48
        z = 9.0 - i * 0.48
        B.slab(x + 0.55, x + 0.75, -1.24, -1.18, z - 0.95, z - 0.05, c["sash_l"])   # 亮边（纱的透光边）
    B.slab(-2.12, -1.0, -2.2, -1.06, 4.9, 5.1, c["sash"])                  # 跨过裙腰
    B.slab(-2.2, -0.9, -2.24, -2.1, 1.75, 5.0, c["sash"])                  # 腰前垂到膝
    B.slab(-1.1, -0.9, -2.28, -2.2, 1.75, 5.0, c["sash_l"])
    B.slab(-2.2, -0.9, -2.28, -2.2, 1.75, 1.92, c["gold"])
    for k in range(3):                                                     # 金铃流苏
        x = -2.05 + k * 0.45
        B.slab(x, x + 0.08, -2.26, -2.18, 1.2, 1.75, c["gold_d"])
        B.slab(x - 0.08, x + 0.16, -2.3, -2.14, 1.0, 1.22, c["gold"])
    # ---- 腿：米白中筒袜 + 深墨青短靴（金扣）
    VF.legs(M, M.skin, c["boot"], sock=c["sock"], sock_h=2, sole=c["boot_d"])
    for P, sg in ((M.parts["footA"], 1), (M.parts["footB"], -1)):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.08, x0 + 2.08, -1.08, 1.08, 0.9, 1.4, c["boot"])     # 靴口
        P.slab(x0 - 0.1, x0 + 2.1, -1.1, 1.1, 1.3, 1.42, c["boot_d"])
        xo = x0 + 2.1 if sg > 0 else x0 - 0.16
        P.slab(xo, xo + 0.06, -0.5, 0.2, 0.7, 1.2, c["gold"])
        P.slab(x0 + 0.3, x0 + 1.7, 0.55, 1.08, 0.0, 0.42, c["boot_d"])      # 低粗跟
        P.slab(x0 - 0.06, x0 + 2.06, -1.06, 1.06, 2.85, 3.0, c["cream_d"])  # 袜口罗纹
    # ---- 手臂：孔雀青长袖、金滚边袖口、米白打底袖口；+X 手腕两枚细金镯；-X 手外侧古铜圆盘终端
    VF.arms(M, c["jacket"], cuff=c["cream"])
    for nm in ("armA", "armB"):
        P = M.parts[nm]
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.1, x0 + 2.1, -1.1, 1.1, hz - 2.25, hz - 1.95, c["gold"])
        P.slab(x0 - 0.06, x0 + 2.06, -1.06, 1.06, hz - 1.95, hz - 1.8, c["jacket_d"])
    zf = hz - 5
    A = M.parts["armA"]
    A.slab(1.9, 4.1, -1.1, 1.1, zf + 2.2, zf + 2.36, c["gold"])
    A.slab(1.9, 4.1, -1.1, 1.1, zf + 2.55, zf + 2.7, c["gold"])
    Bm = M.parts["armB"]
    _disc(Bm, -5.0, zf + 1.0, 0.9, -0.45, -0.1, c["disc_d"])               # 古铜圆盘
    _disc(Bm, -5.0, zf + 1.0, 0.76, -0.55, -0.4, c["disc_b"])
    for (dx, h) in ((-0.45, 0.2), (-0.27, 0.42), (-0.09, 0.62), (0.09, 0.5), (0.27, 0.34), (0.45, 0.16)):   # 暖金声波
        Bm.slab(-5.0 + dx - 0.06, -5.0 + dx + 0.06, -0.62, -0.54, zf + 1.0 - h / 2, zf + 1.0 + h / 2, c["wave"])
    Bm.slab(-4.95, -4.05, -0.3, -0.1, zf + 0.85, zf + 1.15, c["disc_d"])   # 攥在手里
    # ---- 头：乌黑长直发（孔雀青光泽），斜碎刘海
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, -1, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 3, z1=hz + 4)
    H.boxm(4, 5, 0, 3, hz - 1, hz + 4, c["hair"])
    H.cut(4, 5, 2, 3, hz + 3, hz + 4).cut(-5, -4, 2, 3, hz + 3, hz + 4)
    H.box(-4, 4, 2, 4, hz - 2, hz, c["hair"])
    for (y, z) in ((0, 3), (1, 2), (2, 1)):                                # 孔雀青光泽
        H.face(4, y, hz + z, PX, c["hair_hi"]).face(-5, y, hz + z, NX, c["hair_hi"])
    H.faces(-3, 3, -2, 3, hz + 6, hz + 7, TOP, c["hair_hi"])
    H.faces(-2, 2, -1, 2, hz + 6, hz + 7, TOP, c["hair"])
    H.put(0, 0, hz + 7, c["hair"]).put(0, 0, hz + 8, c["hair"]).put(-1, 0, hz + 9, c["hair"])   # 呆毛
    # -X 一侧：散发垂到胸前（肩外侧）
    H.box(-5, -4, -2, 0, hz - 5, hz + 3, c["hair"])
    H.face(-5, -2, hz - 2, FRONT, c["hair_hi"]).face(-5, -1, hz - 4, NX, c["hair_hi"])
    H.cut(-5, -4, -2, -1, hz - 5, hz - 4)
    # 头顶 +X 莲花圆扣
    _lotus_logo(H, 2.45, hz + 5.75, 1.12, -3.04, c)
    # +X 长麻花辫（tailL）：从 +X 耳后垂到腰，一节深一节浅、左右错开；辫尾藏红花缎带 + 小流苏
    T = M.part("tailL", (4.5, 0.0, hz + 1.0))
    for z in range(hz - 3, hz + 2):
        col = c["hair_d"] if z % 2 == 0 else c["hair"]
        T.box(4, 5, -1, 1, z, z + 1, col)
        if z % 2 == 0:
            T.cut(4, 5, -1, 0, z, z + 1)
            T.face(4, 0, z, PX, c["hair_hi"]).face(4, 0, z, FRONT, c["hair_hi"])
        else:
            T.cut(4, 5, 0, 1, z, z + 1)
            T.face(4, -1, z, PX, c["hair_hi"]).face(4, -1, z, FRONT, c["hair_m"])
    T.box(4, 5, -1, 1, hz - 4, hz - 3, c["ribbon"])
    T.slab(5.0, 5.22, -1.4, 1.4, hz - 4.0, hz - 3.0, c["ribbon"])
    T.slab(5.0, 5.28, -0.2, 0.2, hz - 3.9, hz - 3.1, c["sash_d"])
    T.slab(4.1, 4.9, -1.22, -1.0, hz - 4.0, hz - 3.0, c["ribbon"])
    T.box(4, 5, -1, 1, hz - 6, hz - 4, c["hair"])                          # 辫梢
    T.cut(4, 5, -1, 0, hz - 6, hz - 5)
    T.face(4, 0, hz - 5, FRONT, c["hair_hi"])
    T.slab(4.35, 4.65, -0.15, 0.15, hz - 7.0, hz - 6.0, c["gold"])          # 小流苏
    # 脑后：乌黑长直发垂到腰
    VF.hair_long(M, c["hair"], -5, 4, z0=4, z1=hz + 2, shade=c["hair_m"], shade_rows=2, strands=c["hair_hi"])
    M.hair_swing = 0.8
    VF.face(M, eye="#C07030", lash="#2A1810", brow=c["hair_d"])
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    return M
