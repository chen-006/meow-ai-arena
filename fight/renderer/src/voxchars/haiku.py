# -*- coding: utf-8 -*-
"""Haiku（正式形象 v2，11-30 新加）：Claude 家最小的妹妹。蜜桃橙短发（比 Sonnet 浅、亮，齐下巴、发型更顺）、头顶一根小呆毛；
头两侧各一枚橙色 Claude 星芒（往上翘出头顶），头侧偏后上方各一个深橙小蝴蝶结 + 奶白短流苏（第四轮：原黑色大结侧看像耳机）；领口橄榄绿大蝴蝶结 + 星芒；
奶白宽袖罩袍（橙星芒、橙边、蜜桃色里子）、黑束腰挂金链；裙子奶白打底、两侧黑裙片、前右一片蜜桃色裙片；
白长袜（橄榄绿缎带）、奶白系带短靴；手里一只金色小闹钟。
第 13 集格斗身材（voxfight）：闹钟挂在腰前（举在手上会挡出拳）；个子小（腿不加长、整体缩 0.92，接近 Sol）。
和 Sonnet 拉开：发色浅一大截、头型不往外蓬；两侧对称的星芒 + 黑蝴蝶结像两个小丸子；宽袖罩袍、橄榄绿领结。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, NZ, PX, NX
import voxfight as VF

KEY = "haiku"
LABEL = "Haiku"
COLOR = "#FFAE80"
NOTES = ("蜜桃", ["蜜桃橙短发 · 小呆毛", "两侧星芒 + 深橙小蝴蝶结", "宽袖罩袍 · 橄榄绿领结 · 小闹钟"])
PAL = dict(hair="#F7A872", hair_d="#E2854F", hair_hi="#FFC9A0", star="#F27A2C", star_c="#FFC98A",
           ribbon="#33231D", bow="#D0602A", bow_d="#A8461C", bow_k="#8E3A16", tassel="#F7EDE0", tassel_d="#E2D2BE", cream="#FBE9DC", robe="#FFF6EE",
           lining="#F9B487", frill="#F2DECF", peach="#F7A577", peach_d="#DE8556", dark="#45332B", dark_l="#5E463B",
           gold="#D8A64A", olive="#A2B548", olive_d="#768A2E", sock="#FBF6EF", boot="#F4E5D6", lace="#8A5A3C",
           clock="#C9933A", dial="#F7EDD5")


def _star(P, u, v, w0, w1, R, col, core, plane="y"):
    """八角星芒薄片：plane="y" 画在正面（u = x、v = z）；plane="x" 画在侧面（u = y）。"""
    def sl(a0, a1, b0, b1, c, d=0.0):
        if plane == "y":
            P.slab(a0, a1, w0 - d, w1, b0, b1, c)
        else:
            P.slab(w0, w1 + d, a0, a1, b0, b1, c)
    t = max(0.13, 0.13 * R)
    sl(u - R, u + R, v - t, v + t, col)
    sl(u - t, u + t, v - R, v + R, col)
    for (du, dv) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        for r in (0.36 * R, 0.6 * R):
            s = 0.12 * max(1.0, R)
            sl(u + du * r - s, u + du * r + s, v + dv * r - s, v + dv * r + s, col)
    c = 0.3 * R
    sl(u - c, u + c, v - c, v + c, core, 0.02)


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    M.scale = 0.92
    hz = M.hz
    B = M.part("body")
    # ---- 裙子（z 2..5）：奶白打底，两侧黑裙片，前右蜜桃色裙片
    B.box(-3, 3, -2, 3, 2, 4, c["cream"]).chamfer(-3, 3, -2, 3, 2, 4)
    B.box(-2, 2, -1, 2, 4, 5, c["cream"])
    B.box(-3, 3, -1, 3, 4, 5, c["cream"]).chamfer(-3, 3, -1, 3, 4, 5)
    B.tint(-3, -2, -1, 3, 2, 4, c["dark"])
    B.tint(2, 3, -1, 3, 2, 4, c["dark"])
    B.tint(1, 2, -2, 0, 2, 4, c["peach"])
    B.faces(0, 2, -2, -1, 2, 4, FRONT, c["peach"])
    B.slab(-2.07, 2.07, -2.07, 3.07, 1.7, 2.05, c["frill"])              # 白荷叶边
    B.slab(-3.07, 3.07, -1.07, 2.07, 1.7, 2.05, c["frill"])
    B.slab(-1.9, 0.0, -2.12, -2.0, 2.25, 2.4, c["peach_d"])              # 裙边枝叶纹
    for x in (-1.7, -1.0, -0.3):
        B.slab(x, x + 0.22, -2.14, -2.0, 2.4, 2.72, c["peach_d"])
    _star(B, 0.5, 3.1, -3.12, -3.02, 0.5, c["star"], c["star_c"], plane="x")   # 黑裙片上的星芒（侧面）
    _star(B, 0.5, 3.1, 3.02, 3.12, 0.5, c["star"], c["star_c"], plane="x")
    B.slab(1.2, 2.8, -2.24, -2.1, 3.9, 4.55, c["ribbon"])               # 前右黑蝴蝶结 + 奶白流苏
    B.slab(1.8, 2.2, -2.3, -2.16, 3.95, 4.5, c["dark_l"])
    B.slab(1.9, 2.1, -2.24, -2.12, 3.0, 3.95, c["tassel"])
    B.slab(1.75, 2.25, -2.26, -2.1, 2.5, 3.05, c["tassel"])
    # ---- 上身：奶白衬衣、黑束腰（金扣 + 金链）
    B.box(-2, 2, -1, 2, 5, 9, c["cream"])
    B.box(-2, 2, -1, 2, 5, 7, c["dark"])
    B.faces(-1, 1, -1, 0, 5, 7, FRONT, c["dark_l"])
    for z in (5.4, 6.2):
        B.slab(-0.75, -0.45, -1.12, -0.98, z, z + 0.3, c["gold"]).slab(0.45, 0.75, -1.12, -0.98, z, z + 0.3, c["gold"])
    B.slab(-2.05, 2.05, -1.1, -1.0, 4.95, 5.12, c["gold"])
    # ---- 奶白宽袖罩袍：肩上一圈 + 背后垂到裙中（蜜桃色里子、橙边、背后橙星芒）
    B.box(-2, 2, -1, 3, 7, 9, c["robe"])
    B.faces(-1, 1, -1, 0, 7, 9, FRONT, c["cream"])
    B.slab(-2.08, 2.08, -1.08, 3.08, 8.86, 9.0, c["star"])               # 肩上一道橙边
    B.box(-3, 3, 2, 4, 3, 7, c["robe"])
    B.cut(-3, -2, 3, 4, 3, 7).cut(2, 3, 3, 4, 3, 7)
    B.faces(-3, -2, 2, 3, 3, 7, FRONT, c["lining"]).faces(2, 3, 2, 3, 3, 7, FRONT, c["lining"])
    B.faces(-3, 3, 2, 4, 3, 4, NZ, c["lining"])
    B.slab(-3.07, 3.07, 2.0, 4.07, 3.0, 3.22, c["star"])                 # 下摆橙边
    _star(B, -1.2, 5.4, 4.02, 4.12, 0.62, c["star"], c["star_c"])
    _star(B, 1.0, 4.2, 4.02, 4.12, 0.45, c["star"], c["star"])
    # ---- 领口：白荷叶领、黑领带、橄榄绿大蝴蝶结 + 星芒
    B.slab(-0.95, 0.95, -1.16, -0.9, 8.55, 9.05, c["frill"])
    B.slab(-0.35, 0.35, -1.2, -1.02, 6.95, 8.1, c["ribbon"])
    B.slab(-1.75, -0.2, -1.26, -1.04, 7.75, 8.75, c["olive"])
    B.slab(0.2, 1.75, -1.26, -1.04, 7.75, 8.75, c["olive"])
    B.slab(-1.75, -1.2, -1.28, -1.05, 7.75, 8.0, c["olive_d"]).slab(1.2, 1.75, -1.28, -1.05, 7.75, 8.0, c["olive_d"])
    B.slab(-0.7, -0.3, -1.24, -1.04, 7.0, 7.8, c["olive"]).slab(0.3, 0.7, -1.24, -1.04, 7.0, 7.8, c["olive"])
    _star(B, 0.0, 8.25, -1.36, -1.26, 0.5, c["star"], c["star_c"])
    # ---- 小闹钟：金链挂在腰前（+X）
    B.slab(0.55, 2.05, -1.55, -1.05, 3.55, 4.9, c["clock"])
    B.slab(0.75, 1.85, -1.62, -1.5, 3.75, 4.7, c["dial"])
    B.slab(1.25, 1.35, -1.66, -1.6, 4.2, 4.6, c["ribbon"]).slab(1.3, 1.65, -1.66, -1.6, 4.17, 4.27, c["ribbon"])
    B.slab(0.45, 0.95, -1.5, -1.1, 4.85, 5.2, c["clock"]).slab(1.65, 2.15, -1.5, -1.1, 4.85, 5.2, c["clock"])   # 两只铃
    B.slab(1.2, 1.4, -1.3, -1.1, 4.9, 5.25, c["gold"])
    # ---- 腿：白长袜（橄榄绿缎带）+ 奶白系带短靴
    VF.legs(M, c["sock"], c["boot"], sole=c["lace"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.06, x0 + 2.06, -1.06, 1.06, 0.95, 1.2, c["boot"])
        P.slab(x0 + 0.55, x0 + 1.45, -2.08, -1.96, 0.35, 0.6, c["lace"])
        P.slab(x0 + 0.55, x0 + 1.45, -1.1, -0.98, 0.3, 0.9, c["lace"])
        P.slab(x0 - 0.07, x0 + 2.07, -1.07, 1.07, 1.55, 1.75, c["olive"])
        P.slab(x0 + 0.6, x0 + 1.4, -1.14, -1.04, 1.4, 1.9, c["olive"])
    # ---- 手臂：奶白宽袖（袖子往后垂一截，蜜桃色里子）+ 荷叶袖口
    VF.arms(M, c["robe"], cuff=c["frill"])
    for nm in ("armA", "armB"):
        P = M.parts[nm]
        x0 = min(k[0] for k in P.vox)
        P.box(x0, x0 + 2, 1, 2, hz - 4, hz - 1, c["robe"])                 # 宽袖往后垂
        P.faces(x0, x0 + 2, 1, 2, hz - 4, hz - 3, NZ, c["lining"])
        P.faces(x0, x0 + 2, 1, 2, hz - 4, hz - 3, BACK, c["lining"])
        P.slab(x0 - 0.07, x0 + 2.07, -1.07, 2.07, hz - 4.12, hz - 3.9, c["star"])   # 袖口橙边
        xo = x0 + 2.04 if nm == "armA" else x0 - 0.14
        _star(P, 0.3, hz - 2.2, xo, xo + 0.1, 0.42, c["star"], c["star"], plane="x")
    # ---- 头：顺一点的齐下巴短发
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 4)
    H.box(-4, 4, 2, 4, hz - 1, hz, c["hair_d"])                           # 后颈发尾
    H.tint(-4, 4, -3, 4, hz, hz + 1, c["hair_d"], only=c["hair"])
    H.tint(-4, 4, -3, -1, hz - 1, hz, c["hair_d"], only=c["hair"])
    H.put(0, 0, hz + 7, c["hair"]).put(0, -1, hz + 8, c["hair"])         # 小呆毛
    H.face(0, -1, hz + 8, TOP, c["hair_hi"])
    # 两侧：Claude 星芒（往上翘出头顶）+ 黑缎带蝴蝶结（鼓出一小团）+ 奶白流苏
    for sg in (1, -1):
        xi = 4 if sg > 0 else -5                                          # 侧面外一格
        xf = 5.0 if sg > 0 else -5.0                                      # 外表面
        # 第四轮：蝴蝶结改小、深橙色、挪到头侧偏后上方贴着头发（原来黑色一大块在耳朵位置，侧看像耳机）
        a, b = (4.0, 4.18) if sg > 0 else (-4.18, -4.0)
        a2, b2 = (4.0, 4.3) if sg > 0 else (-4.3, -4.0)
        H.slab(a, b, 0.5, 1.25, hz + 4.4, hz + 5.5, c["bow"])                # 前翼
        H.slab(a, b, 0.25, 0.5, hz + 4.6, hz + 5.3, c["bow"])
        H.slab(a, b, 1.75, 2.5, hz + 4.4, hz + 5.5, c["bow"])                # 后翼
        H.slab(a, b, 2.5, 2.75, hz + 4.6, hz + 5.3, c["bow"])
        H.slab(a2, b2, 1.25, 1.75, hz + 4.65, hz + 5.25, c["bow_k"])         # 结
        H.slab(a, b, 1.3, 1.5, hz + 3.6, hz + 4.6, c["bow"])                 # 两根短飘带
        H.slab(a, b, 1.55, 1.75, hz + 3.4, hz + 4.6, c["bow_d"])
        a, b = (4.02, 4.2) if sg > 0 else (-4.2, -4.02)
        H.slab(a, b, 1.3, 1.7, hz + 2.4, hz + 3.6, c["tassel"])            # 奶白流苏（短一截）
        H.slab(a, b, 1.22, 1.78, hz + 2.0, hz + 2.4, c["tassel_d"])
        sx = 3.0 if sg > 0 else -3.0                                      # 星芒：正面偏外、翘出头顶
        _star(H, sx, hz + 6.6, -2.3, -2.08, 1.15, c["star"], c["star_c"])
    VF.face(M, eye="#C86A2C", lash="#5E2C16", brow=c["hair_d"])
    team_scarf(M, team)
    M.pal = c
    return M
