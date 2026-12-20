# -*- coding: utf-8 -*-
"""Opus（正式形象 v2）：亮橘色直长发全部收在身后（长到大腿），头侧一枚赤陶橙 Claude 放射星芒发夹（细芒，不要画成雏菊）；暖白立领衬衣、
深摩卡棕短斗篷 + 马甲，赤陶橘及小腿风琴百褶中长裙（裙底一道深棕边），深棕连裤袜和皮鞋；胸前抱一本深墨蓝活页夹。
第 13 集格斗身材（voxfight）：活页夹改成斜背在背后（拿在手上会挡住出拳）；头侧加一圈细编发，脸两侧补短鬓。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "opus"
LABEL = "Opus"
COLOR = "#FFA436"
NOTES = ("杏橙", ["亮橘直长发全在身后", "头侧赤陶橙星芒发夹", "摩卡短斗篷 · 赤陶橘中裙"])
PAL = dict(hair="#F07A22", hair_d="#D45B24", hair_hi="#FFAA5C", cream="#FAF3E8", mocha="#3A2620", mocha_l="#5A3A2E",
           skirt="#C9612A", skirt_d="#A84C20", band="#2B1D19", tights="#4A2E24", shoe="#3A2420", navy="#1E2B45",
           gold="#C8923B", star="#A63F22", star_c="#8A311A", cream_d="#E6D8C2", ribbon="#8C2F1C", page="#F3E9D2")


def build(team=None, *, key=KEY, palette=PAL, headband=None):
    c = palette
    M = Model(key, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # 及小腿的风琴百褶裙（z 2..5，往下张开一点）
    B.box(-3, 3, -2, 3, 2, 4, c["skirt"]).chamfer(-3, 3, -2, 3, 2, 4)
    B.box(-2, 2, -1, 2, 4, 5, c["skirt"])
    B.box(-3, 3, -1, 3, 4, 5, c["skirt"]).chamfer(-3, 3, -1, 3, 4, 5)
    for x in range(-3, 3):                                              # 百褶：隔一列一道暗褶
        if x % 2 == 0:
            B.faces(x, x + 1, -2, -1, 2, 5, FRONT, c["skirt_d"])
            B.faces(x, x + 1, 2, 3, 2, 5, BACK, c["skirt_d"])
    for y in range(-2, 3):
        if y % 2 == 0:
            B.faces(2, 3, y, y + 1, 2, 5, PX, c["skirt_d"])
            B.faces(-3, -2, y, y + 1, 2, 5, NX, c["skirt_d"])
    B.slab(-2.07, 2.07, -2.07, 3.07, 2.0, 2.34, c["band"])              # 裙底深棕边（四角削过，两条交叉的薄片拼）
    B.slab(-3.07, 3.07, -1.07, 2.07, 2.0, 2.34, c["band"])
    for x in (-2.0, -0.5, 1.0):                                         # 边上一排小金纹
        B.slab(x + 0.25, x + 0.75, -2.12, -2.0, 2.1, 2.24, c["gold"])
    # 暖白衬衣 + 摩卡束腰马甲 + 短斗篷
    B.box(-2, 2, -1, 2, 5, 9, c["cream"])
    B.box(-2, 2, -1, 2, 5, 7, c["mocha"])                               # 束腰马甲
    B.faces(-1, 1, -1, 0, 5, 7, FRONT, c["mocha_l"])                    # 马甲前襟亮一号
    B.slab(-0.12, 0.12, -1.1, -0.98, 5.15, 6.85, c["gold"])             # 前襟一排扣子（细金线）
    B.box(-2, 2, -1, 3, 7, 9, c["mocha"])                               # 短斗篷（罩住肩背，后面多垂一格）
    B.box(-2, 2, 2, 3, 6, 7, c["mocha"])
    B.faces(-2, 2, -1, 3, 8, 9, TOP, c["mocha_l"])
    B.faces(-1, 1, -1, 0, 7, 9, FRONT, c["cream"])                      # 斗篷敞口露衬衣
    B.slab(-0.95, 0.95, -1.14, -0.9, 8.55, 9.05, c["cream"])            # 立领
    B.slab(-0.55, 0.55, -1.22, -1.0, 7.95, 8.5, c["ribbon"])            # 领口暗红丝带结
    B.slab(-0.2, 0.2, -1.22, -1.0, 7.35, 8.0, c["ribbon"])
    B.slab(1.15, 1.55, -1.16, -0.98, 7.3, 7.7, c["gold"])               # 星轨胸针
    # 腿：深棕连裤袜 + 皮鞋
    VF.legs(M, c["tights"], c["shoe"], sole=c["band"])
    # 手臂：衬衣袖、斗篷罩住的肩头、袖口
    VF.arms(M, c["cream"], cuff=c["cream_d"], shoulder=c["mocha"])
    zb = 4                                                              # 深墨蓝活页夹：斜背在背后（斗篷下面露出来）
    B.box(-2, 2, 3, 4, zb + 1, zb + 4, c["navy"])
    B.faces(-2, 2, 3, 4, zb + 3, zb + 4, TOP, c["page"])
    B.faces(1, 2, 3, 4, zb + 1, zb + 4, PX, c["page"])                  # 书口
    B.face(-1, 3, zb + 2, BACK, c["gold"]).face(0, 3, zb + 2, BACK, c["gold"])   # 封面金签
    B.slab(-2.1, 2.1, 2.0, 3.0, zb + 2.3, zb + 2.6, c["band"])          # 背带
    # 头
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 4)
    H.tint(-4, 4, -3, -1, hz - 1, hz, c["hair_d"], only=c["hair"])      # 鬓角发梢暗一号
    for y in range(-2, 4):                                              # 头侧一圈细编发（+X 侧，星芒发夹下面）
        H.face(3, y, hz + 4, PX, c["hair_d"] if y % 2 else c["hair_hi"])
        H.face(3, y, hz + 5, PX, c["hair_hi"] if y % 2 else c["hair_d"])
    # 发夹放在最外层，5.6 佩戴抹额时随之向前挪。
    sx, sz, yy = 1.9, hz + 5.0, (-3.24, -3.0)
    if headband:
        headband(H, hz)
        sz, yy = hz + 4.7, (-3.54, -3.28)
    H.slab(sx - 0.38, sx + 0.38, yy[0], yy[1], sz - 0.38, sz + 0.38, c["star_c"])
    H.slab(sx - 1.15, sx + 1.15, yy[0], yy[1], sz - 0.15, sz + 0.15, c["star"])
    H.slab(sx - 0.15, sx + 0.15, yy[0], yy[1], sz - 1.15, sz + 1.15, c["star"])
    for (dx, dz) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        for r in (0.42, 0.68):
            H.slab(sx + dx * r - 0.13, sx + dx * r + 0.13, yy[0], yy[1], sz + dz * r - 0.13, sz + dz * r + 0.13, c["star"])
    VF.hair_long(M, c["hair"], -5, 5, z0=3, z1=hz + 2, shade=c["hair_d"], shade_rows=1, strands=c["hair_d"])
    VF.face(M, eye="#B5641C", lash="#5A2A14", brow=c["hair_d"])
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    return M
