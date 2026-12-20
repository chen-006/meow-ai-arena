# -*- coding: utf-8 -*-
"""Motif（韩国 Motif Technologies · Motif 3；正式形象 v2 格斗外模，12-15 用户选 A 版"首尔黑马先锋"，同日补体素）：
冷银灰狼尾短发、发尾渐深成钴蓝，+X 耳后一缕钴蓝挑染、+X 耳一枚银色长耳坠；头顶 +X 一枚钴蓝几何"M"发饰（官方标：左下方块 + 斜带 + 右竖柱，银边）；
黑色改良韩服斜襟短外套（白滚边交领），+X 胸前钴蓝襟带（Goreum）打结、长长垂到膝；白小立领；黑腰带银环，-X 腰侧黑漆小坠 + 钴蓝梅花结流苏；
黑百褶短裙（下摆一圈冷蓝银几何边）；-X 大腿黑腿环银扣；深黑半透中筒袜、黑厚底短靴银方扣；+X 手里一块冰蓝半透明计分板（折线）。
第 13 集格斗身材（voxfight）：计分板挪到 +X 拳头外侧（立在身侧、面朝前，不挡出拳）；个子中等（腿加长 1 格）。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, NZ, PX, NX
import voxfight as VF

KEY = "motif"
LABEL = "Motif"
COLOR = "#4B82E1"
NOTES = ("钴蓝", ["银灰狼尾短发 · 钴蓝发尾", "钴蓝几何 M 发饰 · 蓝襟带长垂", "黑斜襟短外套 · 黑百褶裙 · 计分板"])
PAL = dict(hair="#C9CEE6", hair_hi="#E6E9F6", hair_m="#97A4DA", hair_d="#7C88BE", blue="#4060D8", blue_d="#2A3E9E",
           jacket="#1E2130", jacket_l="#363B50", trim="#F2F5FB", inner="#F4F6FB",
           ribbon="#3A5CE4", ribbon_d="#2440B4", skirt="#1C1F2A", skirt_l="#2E3344", geo="#A8BCEC", geo_d="#5E78C8",
           silver="#C9CFDA", sock="#2C2F3C", boot="#17191F", sole="#30323A",
           board="#9ED2F4", board_l="#DDF2FF", board_d="#6AA6D6", line="#2F6CE0",
           logo="#4B6AD8", logo_l="#7E96EC", tassel="#3050D0")


def _logo(H, x0, z0, w, h, y, c):
    """Motif 官方几何"M"：左下一块方块、左上往右下的粗斜带、右边一根竖柱（钴蓝），后面垫一块冷银边。贴在头前面（面朝 -Y）。"""
    ux, uz = w / 2.2, h / 1.6

    def S(u0, u1, v0, v1, col, dy=0.0):
        H.slab(x0 + u0 * ux, x0 + u1 * ux, y - 0.14 - dy, y - dy, z0 + v0 * uz, z0 + v1 * uz, col)
    S(-0.12, 2.32, -0.12, 1.72, c["silver"])                     # 冷银底边
    S(0.0, 0.62, 0.0, 0.62, c["logo"], 0.12)                     # 左下方块
    for i, (u0, u1) in enumerate(((0.0, 0.72), (0.3, 1.02), (0.6, 1.32), (0.92, 1.62))):   # 斜带（左上 → 右下，四级台阶）
        S(u0, u1, 1.6 - 0.4 * (i + 1), 1.6 - 0.4 * i, c["logo"], 0.12)
    S(1.6, 2.2, 0.0, 1.6, c["logo"], 0.12)                       # 右竖柱
    S(0.0, 0.5, 1.42, 1.6, c["logo_l"], 0.16)                    # 顶上一道亮边
    S(1.6, 2.2, 1.42, 1.6, c["logo_l"], 0.16)


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # ---- 黑百褶短裙：两层（下层到大腿中间），前面隔一格一道亮褶；下摆一圈冷蓝银几何边（三角错开）
    B.box(-3, 3, -2, 3, 3, 4, c["skirt"]).chamfer(-3, 3, -2, 3, 3, 4)
    B.box(-2, 2, -1, 2, 4, 5, c["skirt"])
    B.box(-3, 3, -1, 3, 4, 5, c["skirt"]).chamfer(-3, 3, -1, 3, 4, 5)
    for x in range(-2, 2):
        if x % 2 == 0:
            B.faces(x, x + 1, -2, -1, 3, 4, FRONT, c["skirt_l"])
    for x in (-3, 2):
        for y in range(-1, 2):
            if y % 2 == 0:
                B.faces(x, x + 1, y, y + 1, 3, 4, PX if x > 0 else NX, c["skirt_l"])
    B.faces(-3, 3, -2, 3, 3, 4, NZ, c["skirt"])
    for k in range(12):                                                    # 前面：三角几何边（上下错开的两排小块）
        x = -2.0 + k * 0.34
        lo = k % 2 == 0
        B.slab(x, x + 0.32, -2.1, -1.98, 3.0, 3.22 if lo else 3.12, c["geo"] if lo else c["geo_d"])
        B.slab(x + 0.08, x + 0.24, -2.1, -1.98, 3.22 if lo else 3.12, 3.42 if lo else 3.3, c["geo_d"] if lo else c["geo"])
    for sx, d in ((3.0, 1), (-3.0, -1)):                                   # 两侧
        for k in range(7):
            y = -0.9 + k * 0.4
            lo = k % 2 == 0
            B.slab(sx - 0.02 if d > 0 else sx - 0.1, sx + 0.1 if d > 0 else sx + 0.02, y, y + 0.36, 3.0, 3.24 if lo else 3.14,
                   c["geo"] if lo else c["geo_d"])
    B.slab(-2.06, 2.06, 2.98, 3.1, 3.0, 3.3, c["geo_d"])                    # 背面一道
    # ---- 上身：黑短外套（下摆白滚边）+ 腰带银环
    B.box(-2, 2, -1, 2, 5, 9, c["jacket"])
    B.slab(-2.06, 2.06, -1.06, 2.06, 5.0, 5.32, c["inner"])                # 外套下摆露一圈白衬衫
    B.slab(-2.08, 2.08, -1.08, 2.08, 4.72, 5.02, c["jacket_l"])            # 黑腰带
    B.slab(-0.3, 0.3, -1.16, -1.04, 4.66, 5.08, c["silver"])               # 银环扣
    B.slab(-0.14, 0.14, -1.2, -1.12, 4.76, 4.98, c["jacket_l"])
    # 斜襟交领：白滚边从 -X 领口斜到 +X 胸前（四级），领口白色小立领
    for i in range(5):
        x = -1.2 + i * 0.6
        z = 8.75 - i * 0.48
        B.slab(x, x + 0.7, -1.12, -1.0, z - 0.3, z, c["trim"])
    B.slab(-1.0, 1.0, -1.14, -0.94, 8.5, 9.06, c["inner"])                 # 白小立领
    B.faces(-1, 1, -1, 0, 8, 9, FRONT, c["inner"])
    B.slab(-2.06, -1.9, -1.1, -0.98, 5.3, 8.0, c["jacket_l"])              # 外套前片暗线
    # 钴蓝襟带（Goreum）：+X 胸前打结，一根长带顺着裙前垂到膝上
    B.slab(0.55, 1.95, -1.28, -1.1, 6.35, 7.15, c["ribbon"])               # 结的两翼
    B.slab(1.05, 1.45, -1.36, -1.1, 6.4, 7.1, c["ribbon_d"])
    B.slab(1.2, 1.8, -1.22, -1.08, 4.95, 6.4, c["ribbon"])                 # 垂带：贴外套
    B.slab(1.2, 1.8, -2.24, -1.08, 4.84, 5.0, c["ribbon"])                 # 跨过裙腰
    B.slab(1.3, 2.0, -2.24, -2.1, 1.6, 4.95, c["ribbon"])                  # 垂带：裙前到膝
    B.slab(1.3, 2.0, -2.27, -2.22, 1.6, 1.85, c["ribbon_d"])
    B.slab(0.7, 1.15, -1.22, -1.08, 5.7, 6.4, c["ribbon_d"])               # 短的那根
    # -X 腰侧：黑漆小坠（菱形）+ 钴蓝梅花结 + 流苏
    B.slab(-1.62, -1.54, -2.16, -2.04, 4.2, 4.75, c["silver"])
    B.slab(-1.85, -1.3, -2.2, -2.06, 3.75, 4.25, c["jacket_l"])
    B.slab(-1.68, -1.48, -2.26, -2.18, 3.88, 4.12, c["geo"])
    B.slab(-1.95, -1.2, -2.22, -2.08, 3.2, 3.72, c["tassel"])              # 梅花结
    B.slab(-1.75, -1.4, -2.28, -2.2, 3.3, 3.62, c["ribbon_d"])
    for k in range(4):                                                     # 流苏
        x = -1.9 + k * 0.17
        B.slab(x, x + 0.1, -2.2, -2.1, 2.3, 3.2, c["tassel"])
    # ---- 腿：深黑半透中筒袜 + 黑厚底短靴（银方扣）
    VF.legs(M, M.skin, c["boot"], sock=c["sock"], sock_h=1, sole=c["sole"])
    for P, sg in ((M.parts["footA"], 1), (M.parts["footB"], -1)):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.07, x0 + 2.07, -1.07, 1.07, 2.0, 2.35, c["sock"])     # 袜口到膝下
        P.slab(x0 - 0.12, x0 + 2.12, -2.12, 1.12, 0.0, 0.5, c["sole"])      # 厚底
        P.slab(x0 - 0.1, x0 + 2.1, -1.1, 1.1, 0.95, 1.4, c["boot"])         # 靴口
        xo = x0 + 2.1 if sg > 0 else x0 - 0.16
        P.slab(xo, xo + 0.06, -0.55, 0.15, 0.6, 1.15, c["silver"])          # 银方扣（外侧）
        P.slab(x0 + 0.5, x0 + 1.5, -2.16, -2.06, 0.55, 0.9, c["silver"])     # 鞋面银扣
    # ---- 手臂：黑外套袖、白袖口；+X 拳头外侧一块冰蓝计分板（面朝前，立在身侧）
    VF.arms(M, c["jacket"], cuff=c["trim"])
    for nm in ("armA", "armB"):
        P = M.parts[nm]
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.08, x0 + 2.08, -1.08, 1.08, hz - 2.75, hz - 2.6, c["jacket_l"])
    A = M.parts["armA"]
    zf = hz - 5
    A.slab(4.0, 4.25, -0.35, 0.15, zf + 0.4, zf + 1.2, M.skin)   # 板沿攥在手里
    A.slab(4.15, 6.15, -0.3, -0.12, zf - 0.6, zf + 1.6, c["board_d"])      # 板框
    A.slab(4.25, 6.05, -0.36, -0.28, zf - 0.5, zf + 1.5, c["board"])       # 板面
    for (x, z0, z1) in ((4.45, 0.0, 0.3), (4.85, 0.15, 0.55), (5.25, 0.35, 0.6), (5.6, 0.55, 1.05)):   # 折线（往上走）
        A.slab(x, x + 0.42, -0.4, -0.34, zf + z0, zf + z1, c["line"])
    A.slab(4.35, 5.95, -0.4, -0.34, zf - 0.38, zf - 0.3, c["board_l"])     # 刻度底线
    # ---- 头：冷银灰狼尾短发（层次碎、两侧往外翘），下半段渐深成钴蓝
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, -1, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 4, tip=c["blue"])
    H.boxm(4, 5, -1, 3, hz, hz + 4, c["hair"])                             # 两侧蓬出的碎层
    H.cut(4, 5, -1, 0, hz + 3, hz + 4).cut(-5, -4, -1, 0, hz + 3, hz + 4)
    H.cut(4, 5, 2, 3, hz, hz + 1).cut(-5, -4, 2, 3, hz, hz + 1)
    H.box(-4, 4, 2, 4, hz - 2, hz, c["hair"])                              # 狼尾：后颈留长
    H.boxm(3, 4, 0, 3, hz - 2, hz, c["hair"])
    H.tint(-5, 5, -3, 4, hz - 2, hz - 1, c["blue_d"], only=c["hair"])       # 发尾钴蓝（最下一排深）
    H.tint(-5, 5, -3, 4, hz - 1, hz + 1, c["blue"], only=c["hair"])
    H.tint(-5, 5, -3, 4, hz + 1, hz + 2, c["hair_m"], only=c["hair"])
    for (y, z) in ((0, 2), (1, 3), (2, 1)):                                # 侧面碎发亮丝
        H.face(4, y, hz + z, PX, c["hair_hi"]).face(-5, y, hz + z, NX, c["hair_hi"])
    H.putm(4, 1, hz - 1, c["blue"])                                        # 往外翘的发尾
    H.put(5, 0, hz, c["blue"]).put(-6, 1, hz, c["blue"])
    H.put(-1, 0, hz + 7, c["hair"]).put(-1, 1, hz + 8, c["hair"]).put(0, 1, hz + 9, c["hair_hi"])   # 呆毛
    H.put(1, -1, hz + 7, c["hair"])
    # +X 耳后一缕高饱和钴蓝挑染（垂到肩）+ 银色细长耳坠
    H.slab(4.98, 5.22, 0.6, 1.1, hz - 2.6, hz + 3.2, c["ribbon"])
    H.slab(4.96, 5.1, -0.95, -0.8, hz - 0.9, hz + 1.0, c["silver"])
    H.slab(4.94, 5.12, -1.0, -0.75, hz - 1.15, hz - 0.85, c["geo"])
    # 头顶 +X 钴蓝几何 M 发饰
    _logo(H, 1.15, hz + 4.85, 2.5, 1.85, -3.06, c)
    # 脑后：狼尾，后颈一片垂到肩，发尾钴蓝
    VF.hair_long(M, c["hair"], -4, 4, z0=hz - 3, z1=hz + 2, tip=c["blue_d"], tip_rows=1, shade=c["blue"],
                 shade_rows=2, strands=c["hair_d"])
    M.hair_swing = 0.6
    VF.face(M, eye="#4B6BE0", lash="#232A4A", brow=c["hair_d"])
    VF.long_legs(M, 1)
    hz = M.hz
    # 腿加长以后：-X 大腿一圈黑腿环 + 银扣
    Bf = M.parts["footB"]
    Bf.slab(-2.07, 0.07, -1.07, 1.07, 3.55, 3.8, c["jacket"])
    Bf.slab(-2.14, -1.98, -0.3, 0.3, 3.5, 3.85, c["silver"])
    team_scarf(M, team)
    M.pal = c
    return M
