# -*- coding: utf-8 -*-
"""Cohere（加拿大 Cohere · Command A+；正式形象 v2 格斗外模，12-15 用户选 B 版"新自然主义策展学者"，同日补体素）：
深松绿蓬松微卷短发（及下颌、乱翘、一根呆毛）；头顶 +X 一枚"三色鹅卵石"发饰（官方标：上面一块大的深松绿、左下珊瑚橘小圆、右下薰衣草紫，暖白底）；
暖燕麦米色过膝长风衣（敞怀、宽翻领、铜扣），+X 翻领一枚金叶胸针垂金链；里面黑西装马甲（铜扣）+ 米白立领荷叶边衬衫、胸前大蝴蝶结；
墨绿 A 字长裙（叶脉 / 细胞纹暗线）；+X 肩搭一条墨绿针织窄围巾、垂到大腿（流苏）；黑连裤袜、深棕系带中筒靴；-X 手抱一本墨绿压纹皮面书（书签绳串珊瑚、紫两颗珠）。
第 13 集格斗身材（voxfight）：书挪到 -X 拳头外侧（立着、封面朝外，不挡出拳）；个子高挑（腿加长 2 格）。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, NZ, PX, NX
import voxfight as VF

KEY = "cohere"
LABEL = "Cohere"
COLOR = "#2F5A38"
NOTES = ("松林墨绿", ["深松绿蓬松微卷短发", "三色鹅卵石发饰 · 墨绿围巾", "燕麦长风衣 · 墨绿长裙 · 抱书"])
PAL = dict(hair="#2A4C40", hair_hi="#4E7A68", hair_d="#173028", hair_m="#22403A",
           coat="#DCC9A6", coat_d="#BFA986", coat_l="#E8DAC0", lapel="#2C4A3C",
           blouse="#F7F1E4", blouse_d="#E2D8C4", vest="#24262A", vest_l="#3A3D42", brass="#C8964A", gold="#D6AC50",
           skirt="#254A3A", skirt_d="#1A3A2C", skirt_l="#3C6652",
           scarf="#2E5040", scarf_d="#1F3A2E", scarf_l="#4A7460",
           tights="#26272E", boot="#5C3C26", boot_d="#3C2618", lace="#8A6448",
           book="#2C5A40", book_d="#1C3E2C", page="#F2E8D0",
           pine="#355146", coral="#FF7759", lav="#D18EE2", clip="#F6F0E6")


def _pill(H, x0, x1, z0, z1, y0, y1, col):
    """圆角的一块（鹅卵石）：中间一层满宽，上下各收一圈。"""
    r = min(0.22, (z1 - z0) / 3, (x1 - x0) / 3)
    H.slab(x0, x1, y0, y1, z0 + r, z1 - r, col)
    H.slab(x0 + r, x1 - r, y0, y1, z0, z1, col)


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # ---- 长风衣下摆（两侧、背后到小腿）+ 前面敞开露出墨绿长裙
    B.box(-3, 3, -2, 3, 1, 5, c["coat"]).chamfer(-3, 3, -2, 3, 1, 5)
    B.box(-2, 2, -2, -1, 1, 5, c["skirt"])                                 # 前面敞开：中间四列是裙子
    B.faces(-2, -1, -2, -1, 1, 5, NX, c["lapel"]).faces(1, 2, -2, -1, 1, 5, PX, c["lapel"])
    B.faces(-3, 3, -2, 3, 1, 2, NZ, c["coat_d"])
    B.faces(-2, 2, -2, -1, 1, 2, NZ, c["skirt_d"])
    B.slab(-2.06, -1.94, -2.12, -1.0, 1.0, 5.0, c["coat_d"])               # 前襟两道边（敞开的门襟）
    B.slab(1.94, 2.06, -2.12, -1.0, 1.0, 5.0, c["coat_d"])
    B.slab(-3.07, 3.07, -1.07, 2.07, 1.0, 1.18, c["coat_d"])               # 下摆压线（两侧、背面）
    B.slab(-0.06, 0.06, 2.98, 3.1, 1.0, 3.8, c["coat_d"])                  # 背后开衩
    # 裙面叶脉暗纹（几道斜线 + 六角细胞边）
    for (x, z, d) in ((-1.7, 1.3, 1), (0.2, 1.5, -1), (-0.8, 2.9, 1), (0.9, 3.1, -1)):
        for k in range(4):
            B.slab(x + d * k * 0.22, x + d * k * 0.22 + 0.3, -2.1, -2.0, z + k * 0.24, z + k * 0.24 + 0.1, c["skirt_l"])
    B.slab(-2.0, 2.0, -2.1, -2.0, 1.0, 1.16, c["skirt_d"])
    # ---- 上身：风衣（宽翻领，深松绿翻领里）+ 黑马甲（铜扣）+ 米白衬衫、胸前大蝴蝶结
    B.box(-2, 2, -1, 2, 5, 9, c["coat"])
    B.faces(-1, 1, -1, 0, 5, 8, FRONT, c["vest"])
    B.faces(-1, 1, -1, 0, 8, 9, FRONT, c["blouse"])
    for z in (5.35, 6.0, 6.65):
        B.slab(-0.14, 0.14, -1.12, -1.0, z, z + 0.28, c["brass"])
    B.slab(-1.0, 1.0, -1.1, -0.98, 4.9, 5.08, c["vest_l"])
    B.faces(-2, -1, -1, 0, 6, 9, FRONT, c["coat_d"]).faces(1, 2, -1, 0, 6, 9, FRONT, c["coat_d"])   # 翻领
    B.slab(-1.12, -0.98, -1.14, -0.98, 5.0, 9.0, c["lapel"]).slab(0.98, 1.12, -1.14, -0.98, 5.0, 9.0, c["lapel"])
    B.slab(-1.0, 1.0, -1.16, -0.92, 8.55, 9.1, c["blouse_d"])              # 立领
    B.slab(-0.95, 0.95, -1.3, -1.12, 7.75, 8.5, c["blouse"])                # 大蝴蝶结两翼
    B.slab(-0.22, 0.22, -1.38, -1.12, 7.8, 8.45, c["blouse_d"])
    B.slab(-0.5, -0.2, -1.24, -1.1, 6.7, 7.8, c["blouse"]).slab(0.2, 0.5, -1.24, -1.1, 6.85, 7.8, c["blouse"])
    for z in (5.4, 6.5):                                                  # 风衣铜扣（两侧前片）
        B.slab(-1.7, -1.4, -1.12, -1.0, z, z + 0.3, c["brass"]).slab(1.4, 1.7, -1.12, -1.0, z, z + 0.3, c["brass"])
    # +X 翻领：金叶胸针 + 一段垂下的金链
    B.slab(1.2, 1.75, -1.2, -1.04, 7.3, 7.75, c["gold"])
    B.slab(1.35, 1.6, -1.24, -1.16, 7.75, 8.05, c["gold"])
    for k in range(5):
        B.slab(0.55 + k * 0.17, 0.72 + k * 0.17, -1.18, -1.1, 7.05 + abs(k - 2) * 0.08, 7.13 + abs(k - 2) * 0.08, c["gold"])
    # ---- +X 肩：墨绿针织窄围巾（搭过肩，前面一头垂到大腿，流苏；背后短短一截）
    B.slab(0.7, 2.15, -1.25, 2.2, 8.92, 9.18, c["scarf"])
    B.slab(0.85, 2.05, -1.3, -1.06, 5.0, 9.0, c["scarf"])
    B.slab(0.85, 2.05, -2.32, -1.06, 4.86, 5.04, c["scarf"])
    B.slab(0.95, 2.15, -2.32, -2.08, 3.6, 4.95, c["scarf"])
    for z in (5.6, 6.6, 7.6, 8.4, 4.2):                                    # 针织横纹
        yy = -2.36 if z < 5 else -1.34
        B.slab(0.85 if z >= 5 else 0.95, 2.05 if z >= 5 else 2.15, yy, yy + 0.06, z, z + 0.12, c["scarf_d"])
    for k in range(6):                                                    # 流苏
        x = 1.0 + k * 0.2
        B.slab(x, x + 0.1, -2.3, -2.18, 3.05, 3.62, c["scarf_l"])
    B.slab(0.85, 2.05, 2.06, 2.3, 6.8, 9.0, c["scarf"])
    # ---- 腿：黑连裤袜 + 深棕系带中筒靴（鞋带）
    VF.legs(M, c["tights"], c["boot"], shoe_h=2, sole=c["boot_d"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.08, x0 + 2.08, -1.08, 1.08, 1.85, 2.3, c["boot_d"])   # 靴口
        for z in (0.55, 0.95, 1.35):
            P.slab(x0 + 0.5, x0 + 1.5, -1.12, -1.02, z, z + 0.12, c["lace"])
        P.slab(x0 + 0.3, x0 + 1.7, 0.55, 1.08, 0.0, 0.4, c["boot_d"])       # 鞋跟
    # ---- 手臂：风衣袖（袖口一道翻边 + 铜扣），里面荷叶边衬衫袖口；-X 拳头外侧抱一本墨绿书
    VF.arms(M, c["coat"], cuff=c["blouse"])
    for nm, sg in (("armA", 1), ("armB", -1)):
        P = M.parts[nm]
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.12, x0 + 2.12, -1.12, 1.12, hz - 2.0, hz - 0.2, c["coat"])
        P.slab(x0 - 0.16, x0 + 2.16, -1.16, 1.16, hz - 2.45, hz - 2.0, c["coat_d"])
        P.slab(x0 - 0.1, x0 + 2.1, -1.1, 1.1, hz - 3.0, hz - 2.75, c["blouse_d"])   # 荷叶边
    A = M.parts["armB"]
    zf = hz - 5
    A.slab(-4.9, -4.1, -0.85, 0.85, zf - 0.5, zf + 1.9, c["page"])           # 书页（书立着夹在拳头外侧，书脊朝前）
    A.slab(-5.02, -4.86, -0.95, 0.95, zf - 0.6, zf + 2.0, c["book"])        # 外封面
    A.slab(-4.14, -3.98, -0.95, 0.95, zf - 0.6, zf + 2.0, c["book"])        # 里封面
    A.slab(-5.02, -3.98, -1.07, -0.85, zf - 0.6, zf + 2.0, c["book_d"])     # 书脊
    A.slab(-5.08, -5.0, -0.06, 0.06, zf - 0.1, zf + 1.5, c["gold"])         # 封面压纹金叶：叶脉 + 两片叶
    A.slab(-5.08, -5.0, -0.45, -0.06, zf + 0.5, zf + 0.75, c["gold"]).slab(-5.08, -5.0, 0.06, 0.45, zf + 0.85, zf + 1.1, c["gold"])
    A.slab(-5.08, -5.0, -0.35, -0.06, zf + 0.05, zf + 0.25, c["gold"])
    A.slab(-4.6, -4.5, 0.2, 0.32, zf - 1.5, zf - 0.6, c["gold"])            # 书签绳 + 珊瑚、紫两颗珠
    A.slab(-4.68, -4.42, 0.13, 0.39, zf - 1.25, zf - 1.0, c["coral"])
    A.slab(-4.68, -4.42, 0.13, 0.39, zf - 1.75, zf - 1.5, c["lav"])
    # ---- 头：深松绿蓬松微卷短发（两侧蓬出、发尾外翻到下颌）
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, 0, 1, 2), bangs2=(-3, 1, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 4)
    H.boxm(4, 5, -2, 3, hz - 1, hz + 4, c["hair"])
    H.cut(4, 5, -2, -1, hz + 3, hz + 4).cut(-5, -4, -2, -1, hz + 3, hz + 4)
    H.cut(4, 5, -2, -1, hz - 1, hz).cut(-5, -4, 2, 3, hz - 1, hz)
    H.put(5, 0, hz - 1, c["hair"]).put(-6, 1, hz, c["hair"]).put(5, 2, hz + 2, c["hair"])   # 乱翘的卷
    H.put(-6, -1, hz + 2, c["hair"])
    H.box(-4, 4, 2, 4, hz - 2, hz, c["hair"])
    H.tint(-5, 6, -3, 4, hz - 2, hz, c["hair_m"], only=c["hair"])
    for (y, z) in ((-1, 1), (1, 2), (0, 3), (2, 0)):                       # 卷发亮丝
        H.face(4, y, hz + z, PX, c["hair_hi"]).face(-5, y, hz + z, NX, c["hair_hi"])
    H.face(-2, -3, hz + 3, FRONT, c["hair_d"]).face(1, -3, hz + 3, FRONT, c["hair_d"])
    H.put(-1, 0, hz + 7, c["hair"]).put(-1, 0, hz + 8, c["hair"]).put(0, 0, hz + 9, c["hair"])   # 卷呆毛
    H.put(1, 0, hz + 9, c["hair_hi"]).put(1, 1, hz + 8, c["hair"])
    H.put(2, -1, hz + 7, c["hair"])
    # 头顶 +X 三色鹅卵石发饰：暖白底托 + 上大深松绿、左下珊瑚橘、右下薰衣草紫
    _pill(H, 1.0, 3.75, hz + 4.55, hz + 6.75, -3.18, -3.04, c["clip"])
    _pill(H, 1.2, 3.55, hz + 5.65, hz + 6.6, -3.32, -3.16, c["pine"])
    _pill(H, 1.2, 1.95, hz + 4.7, hz + 5.45, -3.32, -3.16, c["coral"])
    _pill(H, 2.15, 3.55, hz + 4.7, hz + 5.45, -3.32, -3.16, c["lav"])
    # 脑后：蓬松微卷，到后颈
    VF.hair_long(M, c["hair"], -5, 5, z0=hz - 2, z1=hz + 2, wavy=True, shade=c["hair_m"], shade_rows=1,
                 strands=c["hair_d"], taper=False)
    M.hair_swing = 0.6
    VF.face(M, eye="#5E8048", lash="#1E3226", brow=c["hair_d"])
    VF.long_legs(M, 2)
    team_scarf(M, team)
    M.pal = c
    return M
