# -*- coding: utf-8 -*-
"""Terra（正式形象 v2，11-30 新加）：GPT 家，Astra、Sol 的姐妹。银白带一点薄荷的蓬乱中短发、头顶呆毛，
左侧（+X）一条麻花辫搭到肩前、辫尾绿缎带蝴蝶结；头顶 +X 一枚绿色 OpenAI 绳结发夹；白色水手领衬衣 + 绿缎带领结，
绿色针织背心（绳结徽章、竖纹）；白百褶裙两道绿条纹、裙底荷叶边；腰侧奶油色缎带结 + 金叶坠；白袜绿缎带、薄荷绿系带鞋；
抱着一本绿色精装书。
第 13 集格斗身材（voxfight）：书用奶油色背带背到背后（抱在胸前会挡出拳）；个子中等（腿不加长）。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "terra"
LABEL = "Terra"
COLOR = "#3E9468"
NOTES = ("松绿", ["银白薄荷蓬乱发 · 侧麻花辫", "OpenAI 绳结发夹 · 绿蝴蝶结", "绿针织背心 · 白水手领"])
PAL = dict(hair="#E2ECE5", hair_d="#B3C8BA", hair_hi="#F8FCF9", vest="#5E9C7C", vest_d="#457F61", vest_l="#7BB595",
           white="#FFFFFF", white_d="#E3ECE7", stripe="#45A675", green="#3F9A6C", green_d="#2C7350",
           knot="#3A956A", knot_l="#DDF2E6", book="#3F7356", gold="#D2B46A", sash="#F1E6C9", sash_d="#D9C89F",
           shoe="#8ED2AA", shoe_d="#4E9A72")


def _knot(P, u, v, w0, w1, R, ring, fill, line):
    """OpenAI 绳结（简化成六瓣绳花）：六个花瓣绕一圈（ring 色）、每瓣里面嵌一块 fill 色，中间留一个 line 色的小环。
    画在正面（u = x、v = z，厚度 y 的 w0..w1）。"""
    import math
    pr, ps = 0.6 * R, 0.4 * R
    for i in range(6):
        a = math.radians(90 + 60 * i)
        cu, cv = u + pr * math.cos(a), v + pr * math.sin(a)
        P.slab(cu - ps, cu + ps, w0, w1, cv - ps, cv + ps, ring)
    for i in range(6):
        a = math.radians(90 + 60 * i)
        cu, cv = u + pr * math.cos(a), v + pr * math.sin(a)
        q = ps * 0.5
        P.slab(cu - q, cu + q, w0 - 0.02, w1, cv - q, cv + q, fill)
    P.slab(u - 0.36 * R, u + 0.36 * R, w0, w1, v - 0.36 * R, v + 0.36 * R, ring)
    P.slab(u - 0.16 * R, u + 0.16 * R, w0 - 0.03, w1, v - 0.16 * R, v + 0.16 * R, line)


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # ---- 白百褶裙（z 2..5）：两道绿条纹 + 荷叶边
    B.box(-3, 3, -2, 3, 2, 4, c["white"]).chamfer(-3, 3, -2, 3, 2, 4)
    B.box(-2, 2, -1, 2, 4, 5, c["white"])
    B.box(-3, 3, -1, 3, 4, 5, c["white"]).chamfer(-3, 3, -1, 3, 4, 5)
    for x in range(-3, 3):
        if x % 2 == 0:
            B.faces(x, x + 1, -2, -1, 2, 5, FRONT, c["white_d"])
    for z in (2.32, 2.78):
        B.slab(-2.07, 2.07, -2.07, 3.07, z, z + 0.24, c["stripe"]).slab(-3.07, 3.07, -1.07, 2.07, z, z + 0.24, c["stripe"])
    B.slab(-2.07, 2.07, -2.07, 3.07, 1.72, 2.05, c["white_d"]).slab(-3.07, 3.07, -1.07, 2.07, 1.72, 2.05, c["white_d"])
    # ---- 上身：白衬衣 + 绿针织背心（前面敞开、竖纹、金扣、绳结徽章）
    B.box(-2, 2, -1, 2, 5, 9, c["white"])
    B.box(-2, 2, -1, 2, 5, 8, c["vest"])
    B.faces(-1, 1, -1, 0, 5, 8, FRONT, c["white"])
    for x in (-2, 1):
        B.faces(x, x + 1, -1, 0, 5, 8, FRONT, c["vest_l"])
    for x in (-1.6, 1.4):                                                  # 针织竖纹
        B.slab(x, x + 0.2, -1.1, -1.0, 5.1, 7.9, c["vest_d"])
    B.slab(-2.05, 2.05, -1.08, 2.08, 5.0, 5.25, c["vest_d"])              # 背心下摆罗纹
    for z in (5.5, 6.4, 7.3):
        B.slab(-1.15, -0.85, -1.12, -0.98, z, z + 0.3, c["gold"])
    _knot(B, 1.45, 7.35, -1.16, -1.04, 0.42, c["green"], c["white"], c["green"])     # 胸前绳结徽章
    # 白水手领（肩上一圈 + 背后方领，绿边）+ 绿缎带领结
    B.slab(-2.1, 2.1, -1.1, 2.1, 8.6, 9.04, c["white"])
    B.slab(-2.02, 2.02, 2.0, 2.2, 6.8, 9.0, c["white"])
    B.slab(-2.06, 2.06, 2.12, 2.26, 6.95, 7.15, c["green"])
    B.slab(-1.9, -1.7, 2.12, 2.26, 6.95, 8.9, c["green"]).slab(1.7, 1.9, 2.12, 2.26, 6.95, 8.9, c["green"])
    B.slab(-1.3, 1.3, -1.14, -1.0, 8.55, 8.72, c["green"])
    B.slab(-0.85, 0.85, -1.24, -1.04, 8.0, 8.55, c["green"])              # 领结
    B.slab(-0.2, 0.2, -1.28, -1.06, 7.9, 8.6, c["green_d"])
    B.slab(-0.55, -0.25, -1.2, -1.04, 7.2, 8.0, c["green"]).slab(0.25, 0.55, -1.2, -1.04, 7.2, 8.0, c["green"])
    # 腰后奶油色缎带结（偏 +X）+ 垂带，侧面金叶坠
    B.slab(0.2, 2.6, 2.0, 2.3, 5.1, 6.1, c["sash"])
    B.slab(1.1, 1.7, 2.0, 2.4, 5.2, 6.0, c["sash_d"])
    B.slab(0.9, 1.3, 2.0, 2.2, 3.4, 5.2, c["sash"]).slab(1.5, 1.9, 2.0, 2.2, 3.7, 5.2, c["sash"])
    B.slab(2.0, 2.12, -0.2, 0.3, 3.9, 4.9, c["gold"])
    B.slab(2.0, 2.14, -0.05, 0.15, 4.9, 5.3, c["sash"])
    # ---- 绿色精装书：背在背后（奶油色背带）
    B.box(-1, 2, 3, 4, 5, 8, c["book"])
    B.faces(-1, 2, 3, 4, 7, 8, TOP, c["white_d"])
    B.faces(1, 2, 3, 4, 5, 8, PX, c["white_d"])
    _knot(B, 0.5, 6.5, 4.04, 4.14, 0.55, c["gold"], c["book"], c["book"])
    B.slab(-2.1, 2.1, 2.95, 3.05, 6.3, 6.6, c["sash"])
    # ---- 腿：白袜（绿缎带）+ 薄荷绿系带鞋
    VF.legs(M, c["white"], c["shoe"], sole=c["shoe_d"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 + 0.5, x0 + 1.5, -2.1, -1.96, 0.35, 0.7, c["shoe_d"])   # 鞋带
        P.slab(x0 + 0.3, x0 + 1.7, -1.1, -0.98, 0.55, 0.85, c["white"])
        P.slab(x0 - 0.07, x0 + 2.07, -1.07, 1.07, 1.5, 1.72, c["green"])  # 袜口绿缎带
        P.slab(x0 + 0.55, x0 + 1.45, -1.14, -1.04, 1.3, 1.95, c["green"])
    # ---- 手臂：白泡泡袖、绿缎带、荷叶袖口
    VF.arms(M, c["white"], cuff=c["white_d"])
    for nm in ("armA", "armB"):
        P = M.parts[nm]
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.07, x0 + 2.07, -1.07, 1.07, hz - 2.6, hz - 2.35, c["green"])
    # ---- 头：银白薄荷的蓬乱发 + 侧麻花辫
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, 0, 2), bangs2=(-3, 0, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 4)
    H.box(-4, 4, 2, 4, hz - 2, hz, c["hair"])                              # 后面垂到脖子
    H.cut(-4, -3, 3, 4, hz - 2, hz - 1).cut(3, 4, 3, 4, hz - 2, hz - 1)
    H.tint(-4, 4, -3, 4, hz - 2, hz, c["hair_d"], only=c["hair"])
    H.boxm(4, 5, -1, 2, hz + 1, hz + 4, c["hair"])                         # 两侧乱翘的发丝
    H.cut(4, 5, 1, 2, hz + 1, hz + 2).cut(-5, -4, -1, 0, hz + 1, hz + 2)
    H.putm(4, -2, hz - 1, c["hair_d"])
    for (x, y) in ((-2, 0), (2, -1), (0, 2)):
        H.put(x, y, hz + 7, c["hair"])
    H.put(0, 0, hz + 7, c["hair"]).put(0, 1, hz + 8, c["hair"])   # 呆毛
    _knot(H, 2.2, hz + 5.4, -3.32, -3.06, 1.05, c["knot"], c["knot_l"], c["knot_l"])   # 头顶 +X 的 OpenAI 绳结发夹
    # 麻花辫：+X 侧从耳后垂到肩前（tailL，会甩），一节深一节浅、左右错开，辫尾绿蝴蝶结
    T = M.part("tailL", (4.5, -1.0, hz + 1.0))
    for z in range(hz - 4, hz + 1):
        col = c["hair_d"] if z % 2 == 0 else c["hair"]
        T.box(4, 5, -2, 0, z, z + 1, col)
        if z % 2 == 0:
            T.cut(4, 5, -2, -1, z, z + 1)
        else:
            T.cut(4, 5, -1, 0, z, z + 1)
    T.box(4, 5, -2, 0, hz - 4, hz - 3, c["green"])                         # 辫尾绿缎带结
    T.slab(5.0, 5.24, -3.0, -1.0, hz - 4.0, hz - 2.9, c["green"])
    T.slab(5.0, 5.24, -1.0, 1.0, hz - 4.0, hz - 2.9, c["green"])
    T.slab(5.0, 5.3, -1.3, -0.7, hz - 3.9, hz - 3.0, c["green_d"])
    T.slab(5.0, 5.2, -2.2, -1.8, hz - 5.2, hz - 4.0, c["green"]).slab(5.0, 5.2, -0.2, 0.2, hz - 5.2, hz - 4.0, c["green"])
    T.box(4, 5, -2, 0, hz - 6, hz - 4, c["hair"])                          # 辫梢
    T.cut(4, 5, -2, -1, hz - 6, hz - 5)
    VF.face(M, eye="#3F9A64", lash="#1E5A3A", brow=c["hair_d"])
    team_scarf(M, team)
    M.pal = c
    return M
