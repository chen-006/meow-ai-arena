# -*- coding: utf-8 -*-
"""Fable（正式形象 v2）：个子最高。深赤铜红棕发，脑后右侧一个低圆髻、一条粗辫垂在背后（头发全在身后），
髻边一枚橙红 Claude 星芒 + 一小枝古铜橄榄叶；金色细圆框眼镜；勃艮第酒红连帽长斗篷（墨蓝里子、金边），
暖白及踝长裙（裙底一道酒红边），酒红短靴；手里摊开一本古籍，腰侧一盏小提灯。
第 13 集格斗身材（voxfight）：腿长三格（全员最高）；斗篷从肩披到脚踝、只罩背后和两侧（前面敞开，手脚动作看得见），
背后一道金纹；古籍拿金链挂在 +X 腰侧（托在手上会挡脸、挡出拳）；皮腰带另一侧挂小提灯。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "fable"
LABEL = "Fable"
COLOR = "#9E2340"
NOTES = ("酒红", ["赤铜发 · 后髻粗辫", "金圆眼镜 · 摊开的古籍", "酒红连帽长斗篷"])
PAL = dict(hair="#8E3524", hair_d="#6A2618", hair_hi="#B85434", wine="#6B1D2B", wine_l="#8A2638", lining="#1B2838",
           gold="#D4A84A", cream="#FAF3E8", boot="#5A1E22", book="#4A251D", star="#F0602A", star_c="#FFB25A",
           leaf="#B8893A", lamp="#F59E0B", frame="#E0B24A", cream_d="#E8DCC6", page="#F6EEDC")


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # 暖白及踝长裙（裙底一道酒红边）
    B.box(-3, 3, -2, 2, 1, 4, c["cream"]).chamfer(-3, 3, -2, 2, 1, 4)
    B.box(-2, 2, -2, 2, 4, 5, c["cream"])
    for x in (-2, 0, 2):
        B.faces(x, x + 1, -2, -1, 1, 5, FRONT, c["cream_d"])
    B.slab(-2.07, 2.07, -2.07, -0.5, 1.0, 1.4, c["wine"]).slab(-3.07, 3.07, -1.07, -0.5, 1.0, 1.4, c["wine"])
    B.slab(-2.0, 2.0, -2.12, -2.0, 1.55, 1.7, c["gold"])                  # 裙边金线
    B.box(-2, 2, -1, 2, 5, 9, c["cream"])
    B.box(-2, 2, -1, 2, 5, 6, c["book"])                                  # 皮腰带
    B.slab(-0.3, 0.3, -1.14, -0.98, 5.2, 5.8, c["gold"])
    B.slab(1.2, 2.0, -1.5, -0.98, 4.3, 5.3, c["book"])                    # 腰包
    B.slab(-0.12, 0.12, -1.12, -0.98, 6.3, 8.4, c["cream_d"])             # 胸前一排小扣
    # 勃艮第酒红长斗篷：肩上一圈 + 背后到脚踝 + 两侧，墨蓝里子、金边，背后一道金纹
    B.box(-2, 2, -1, 3, 8, 9, c["wine"])
    B.faces(-2, 2, -1, 3, 8, 9, TOP, c["wine_l"])
    B.faces(-1, 1, -1, 0, 8, 9, FRONT, c["cream"])
    B.slab(-1.6, -0.9, -1.16, -0.98, 8.2, 8.75, c["gold"]).slab(0.9, 1.6, -1.16, -0.98, 8.2, 8.75, c["gold"])   # 古铜扣
    B.slab(-0.9, 0.9, -1.14, -1.02, 8.42, 8.52, c["gold"])               # 扣链
    B.box(-3, 3, 2, 4, 1, 8, c["wine"])
    B.cut(-3, -2, 3, 4, 1, 8).cut(2, 3, 3, 4, 1, 8)
    B.faces(-3, -2, 2, 3, 1, 8, FRONT, c["lining"]).faces(2, 3, 2, 3, 1, 8, FRONT, c["lining"])
    B.slab(-3.07, 3.07, 2.0, 4.07, 1.0, 1.25, c["gold"])                  # 斗篷金边
    for (x, z) in ((-1, 3), (0, 4), (-1, 5), (0, 2), (1, 3), (-2, 4), (1, 5)):   # 背后的金色藤纹
        B.face(x, 3, z, BACK, c["gold"])
    B.box(-2, 2, 3, 5, 8, 10, c["wine_l"])                                # 脖子后面堆着的兜帽
    B.faces(-2, 2, 3, 4, 9, 10, TOP, c["lining"])
    B.slab(-2.7, -2.3, -1.6, -1.2, 3.4, 5.0, c["book"])                   # 腰侧小提灯：吊绳 + 灯
    B.slab(-3.0, -2.0, -1.9, -0.9, 2.5, 3.5, c["lamp"])
    B.slab(-3.05, -1.95, -1.95, -0.85, 3.4, 3.6, c["book"]).slab(-3.05, -1.95, -1.95, -0.85, 2.4, 2.55, c["book"])
    # 腿：暖白袜 + 酒红短靴
    VF.legs(M, c["cream"], c["boot"], shoe_h=2, sole=c["book"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.06, x0 + 2.06, -1.06, 1.06, 1.75, 2.0, c["wine_l"])  # 靴口翻边
    # 手臂：暖白袖、斗篷罩住的肩头
    VF.arms(M, c["cream"], cuff=c["cream_d"], shoulder=c["wine"])
    B.box(3, 4, -1, 2, 2, 4, c["book"])                                   # 古籍：拿链子挂在 +X 腰侧（拿在手上会挡脸、挡出拳）
    B.faces(3, 4, -1, 2, 3, 4, TOP, c["page"])
    B.faces(3, 4, -1, 0, 2, 4, FRONT, c["page"])
    B.slab(4.0, 4.1, -0.6, 1.6, 2.2, 3.8, c["gold"])                      # 封面金框
    B.slab(4.02, 4.14, -0.3, 1.3, 2.5, 3.5, c["book"])
    B.slab(4.06, 4.16, 0.3, 0.7, 2.8, 3.2, c["star"])                     # 封面一颗星
    B.slab(3.3, 3.5, 0.4, 0.6, 4.0, 5.1, c["gold"])                       # 挂链
    # 头
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz, z1=hz + 4)
    H.put(0, -3, hz + 3, c["hair"])                                       # 中分偏一点的刘海
    H.box(2, 5, 2, 5, hz + 1, hz + 4, c["hair"])                          # 脑后右侧的低圆髻
    H.cut(4, 5, 4, 5, hz + 1, hz + 4)
    H.faces(2, 5, 2, 5, hz + 3, hz + 4, TOP, c["hair_hi"])
    H.faces(4, 5, 2, 4, hz + 1, hz + 4, PX, c["hair_d"])
    H.face(4, 3, hz + 2, PX, c["hair_hi"])
    for (x, z, k) in ((4, 5, "star_c"), (4, 6, "star"), (4, 4, "star"), (5, 5, "star")):
        H.put(x, 1, hz + z, c[k])                                         # 髻上方的 Claude 星芒（只有一枚）
    H.put(4, 2, hz + 4, c["leaf"]).put(5, 2, hz + 3, c["leaf"]).put(5, 3, hz + 4, c["leaf"])   # 古铜橄榄枝
    P = VF.hair_long(M, c["hair"], -1, 1, z0=3, z1=hz + 4, y0=4, y1=6, taper=False)   # 背后的粗辫：一节深一节浅、左右错开
    for z in range(3, hz + 4):
        if z % 2 == 0:
            P.tint(-1, 1, 4, 6, z, z + 1, c["hair_d"])
            P.cut(-1, 0, 5, 6, z, z + 1)
        else:
            P.cut(0, 1, 4, 5, z, z + 1)
    P.box(-1, 1, 4, 6, 2, 3, c["wine"])                                   # 辫尾酒红丝带
    P.box(-1, 1, 4, 6, 1, 2, c["hair"]).cut(-1, 0, 4, 5, 1, 2)
    VF.face(M, eye="#5A3418", lash="#3A1A10", brow=c["hair_d"], glasses=c["frame"])
    VF.long_legs(M, 3)
    team_scarf(M, team)
    M.pal = c
    return M
