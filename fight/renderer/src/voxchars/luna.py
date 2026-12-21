# -*- coding: utf-8 -*-
"""Luna（正式形象 v2，11-30 新加）：GPT 家，Astra、Sol 的姐妹，个子和 Sol 差不多小。奶金色短波波头（发尾外翘）、头顶月牙呆毛；
头顶 +X 一枚白底绿纹的大 OpenAI 绳结发夹 + 绿缎带蝴蝶结；白色水手连衣裙（薄荷边水手领、胸前绿色大蝴蝶结 + 金月牙胸针），
白色束腰（两排小扣）挂一串金星链；蓬蓬裙裙边一道金线和金圆点，底下露薄荷色衬裙；袖口薄荷荷叶边 + 绿蝴蝶结；
白长袜（灰蝴蝶结 + 金月牙）、白色玛丽珍鞋（灰绊带）。
第 13 集格斗身材（voxfight）：腿不加长、整体缩 0.9（和 Sol 一样小）。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "luna"
LABEL = "Luna"
COLOR = "#E8C47A"
NOTES = ("月光金", ["奶金短波波头 · 月牙呆毛", "白绿 OpenAI 大绳结 · 绿蝴蝶结", "白水手连衣裙 · 金月牙"])
PAL = dict(hair="#FBE6B2", hair_d="#EFCC85", hair_hi="#FFF6DC", white="#FFFFFF", white_d="#E8EEEC",
           mint="#CDEBDA", mint_d="#A6D6BC", green="#46A574", green_d="#2F7D55", gold="#E0B65E",
           gray="#8C9792", gray_d="#6A746F", knot="#3E9E6C")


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


def _moon(P, u, v, w0, w1, r, col):
    """小月牙（正面薄片）：左半圈弧。"""
    s = 0.28 * r
    P.slab(u - r, u - r + 2 * s, w0, w1, v - 0.55 * r, v + 0.55 * r, col)
    P.slab(u - r + s, u + 0.2 * r, w0, w1, v + 0.55 * r, v + 0.55 * r + 2 * s * 0.8, col)
    P.slab(u - r + s, u + 0.2 * r, w0, w1, v - 0.55 * r - 2 * s * 0.8, v - 0.55 * r, col)


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    M.scale = 0.9
    hz = M.hz
    B = M.part("body")
    # ---- 白色蓬蓬裙（z 2..5，下摆张得最开）+ 金线金点 + 薄荷衬裙
    B.box(-3, 3, -2, 3, 2, 3, c["white"])
    B.cut(-3, -2, -2, -1, 2, 3).cut(2, 3, -2, -1, 2, 3).cut(-3, -2, 2, 3, 2, 3).cut(2, 3, 2, 3, 2, 3)
    B.box(-3, 3, -2, 3, 3, 4, c["white"]).chamfer(-3, 3, -2, 3, 3, 4)
    B.box(-2, 2, -1, 2, 4, 5, c["white"])
    B.box(-3, 3, -1, 3, 4, 5, c["white"]).chamfer(-3, 3, -1, 3, 4, 5)
    for x in range(-3, 3):
        if x % 2 == 0:
            B.faces(x, x + 1, -2, -1, 2, 5, FRONT, c["white_d"])
    B.slab(-2.3, 2.3, -2.3, 3.3, 1.62, 2.02, c["mint"]).slab(-3.3, 3.3, -1.3, 2.3, 1.62, 2.02, c["mint"])   # 薄荷衬裙
    B.slab(-2.31, 2.31, -2.31, 3.31, 1.62, 1.75, c["mint_d"]).slab(-3.31, 3.31, -1.31, 2.31, 1.62, 1.75, c["mint_d"])
    B.slab(-2.07, 2.07, -2.07, 3.07, 2.42, 2.56, c["gold"]).slab(-3.07, 3.07, -1.07, 2.07, 2.42, 2.56, c["gold"])
    for x in (-1.75, -0.15, 1.45):                                        # 金圆点
        B.slab(x, x + 0.3, -2.12, -2.0, 2.68, 2.98, c["gold"])
    for y in (-0.4, 1.2):
        B.slab(3.0, 3.12, y, y + 0.3, 2.68, 2.98, c["gold"]).slab(-3.12, -3.0, y, y + 0.3, 2.68, 2.98, c["gold"])
    # ---- 上身：白衣、白束腰（两排小扣）、金星链
    B.box(-2, 2, -1, 2, 5, 9, c["white"])
    B.box(-2, 2, -1, 2, 5, 7, c["white_d"])
    for z in (5.35, 6.15):
        B.slab(-0.8, -0.45, -1.12, -0.98, z, z + 0.35, c["mint_d"]).slab(0.45, 0.8, -1.12, -0.98, z, z + 0.35, c["mint_d"])
    B.slab(-1.55, -1.35, -1.12, -1.0, 4.9, 6.1, c["gold"])                 # 金星链 + 星
    B.slab(-1.75, -1.15, -1.14, -1.0, 4.6, 5.0, c["gold"])
    B.slab(-1.55, -1.35, -1.16, -1.0, 4.4, 5.2, c["gold"])
    # 白水手领（薄荷边，背后方领）+ 胸前绿色大蝴蝶结 + 金月牙
    B.slab(-2.1, 2.1, -1.1, 2.1, 8.6, 9.04, c["white"])
    B.slab(-2.02, 2.02, 2.0, 2.2, 6.9, 9.0, c["white"])
    B.slab(-2.06, 2.06, 2.12, 2.26, 7.05, 7.25, c["mint_d"])
    B.slab(-1.9, -1.7, 2.12, 2.26, 7.05, 8.9, c["mint_d"]).slab(1.7, 1.9, 2.12, 2.26, 7.05, 8.9, c["mint_d"])
    B.slab(-1.3, 1.3, -1.14, -1.0, 8.55, 8.72, c["mint_d"])
    B.slab(-1.85, -0.2, -1.26, -1.04, 7.55, 8.65, c["green"])
    B.slab(0.2, 1.85, -1.26, -1.04, 7.55, 8.65, c["green"])
    B.slab(-1.85, -1.3, -1.28, -1.05, 7.55, 7.8, c["green_d"]).slab(1.3, 1.85, -1.28, -1.05, 7.55, 7.8, c["green_d"])
    B.slab(-0.75, -0.3, -1.22, -1.04, 6.6, 7.6, c["green"]).slab(0.3, 0.75, -1.22, -1.04, 6.6, 7.6, c["green"])
    B.slab(-0.38, 0.38, -1.32, -1.2, 7.7, 8.5, c["green_d"])
    _moon(B, 0.05, 8.1, -1.4, -1.3, 0.42, c["gold"])
    # ---- 腿：白长袜（灰蝴蝶结 + 金月牙）+ 白玛丽珍鞋（灰绊带、灰鞋底）
    VF.legs(M, c["white"], c["white"], sole=c["gray"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.07, x0 + 2.07, -1.07, 1.07, 0.62, 0.84, c["gray"])    # 绊带
        P.slab(x0 + 0.75, x0 + 1.25, -1.14, -1.02, 0.6, 0.86, c["gold"])
        P.slab(x0 - 0.06, x0 + 2.06, -2.06, -0.94, 0.3, 0.42, c["white_d"])
        P.slab(x0 + 0.2, x0 + 1.8, -1.14, -1.04, 1.45, 1.85, c["gray"])     # 袜口灰蝴蝶结
        P.slab(x0 + 0.85, x0 + 1.15, -1.18, -1.08, 1.4, 1.9, c["gray_d"])
        _moon(P, x0 + 1.0, 1.15, -1.18, -1.08, 0.28, c["gold"])
    # ---- 手臂：白泡泡袖、薄荷荷叶袖口 + 绿蝴蝶结
    VF.arms(M, c["white"], cuff=c["mint"])
    for nm in ("armA", "armB"):
        P = M.parts[nm]
        x0 = min(k[0] for k in P.vox)
        z0 = hz - 5 + 2
        P.slab(x0 - 0.12, x0 + 2.12, -1.12, 1.12, z0, z0 + 0.4, c["mint_d"])
        xo = x0 + 2.06 if nm == "armA" else x0 - 0.3
        P.slab(xo, xo + 0.24, -0.9, 0.9, z0 + 0.35, z0 + 0.95, c["green"])
    # ---- 头：奶金短波波头（发尾外翘）+ 月牙呆毛
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -1, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 4)
    H.box(-4, 4, 2, 4, hz - 1, hz, c["hair"])
    H.boxm(4, 5, -1, 3, hz - 1, hz + 1, c["hair_d"])                       # 发尾往外翘
    H.boxm(4, 5, -2, 3, hz + 1, hz + 3, c["hair"])
    for (y, z) in ((0, 7), (-1, 8), (0, 9)):                       # 月牙形呆毛（侧面看得出弯）
        H.put(0, y, hz + z, c["hair"])
    H.put(-1, -1, hz + 7, c["hair"])
    # 头顶 +X：白底绿纹的大 OpenAI 绳结 + 下面的绿缎带蝴蝶结
    _knot(H, 2.3, hz + 5.5, -3.34, -3.08, 1.35, c["knot"], c["white"], c["white"])
    H.slab(5.0, 5.24, -2.2, -0.6, hz + 2.6, hz + 3.7, c["green"])
    H.slab(5.0, 5.24, -0.4, 1.2, hz + 2.6, hz + 3.7, c["green"])
    H.slab(5.0, 5.32, -0.85, -0.15, hz + 2.75, hz + 3.55, c["green_d"])
    H.slab(5.0, 5.2, -1.0, -0.6, hz + 1.4, hz + 2.7, c["green"]).slab(5.0, 5.2, -0.2, 0.2, hz + 1.2, hz + 2.7, c["green"])
    VF.face(M, eye="#3FA266", lash="#1F5A3C", brow=c["hair_d"])
    team_scarf(M, team)
    M.pal = c
    return M
