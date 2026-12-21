# -*- coding: utf-8 -*-
"""Gemini（正式形象 v2）：宝蓝 → 星云紫 → 珊瑚玫粉渐变的大波浪长发（脸侧内层藏两三缕金、青、天青的微彩虹挑染），
头顶两侧一对丸子髻，一对蓝色尖猫耳（内侧粉白，一只耳边挂小金铃），头侧一枚炫彩四角星发夹；
深藏青水手连帽短夹克、白内搭、藏青箱褶短裙（裙底两道白线），一条腿藏青过膝袜、一条腿白色过膝袜，球鞋；
身后一条蓝 → 紫 → 玫粉的蓬松大猫尾。
第 13 集格斗身材（voxfight）：腿长两格（比 Opus 高一点）；水手领白线、颈带金坠、白皮带、袖口天青、球鞋白底。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "gemini"
LABEL = "Gemini"
COLOR = "#E8459B"
NOTES = ("粉品红", ["蓝紫粉渐变长发 · 一点彩虹", "猫耳 · 丸子髻 · 四角星", "藏青水手夹克 · 鸳鸯长袜"])
PAL = dict(blue="#2C55E0", vio="#7C3AED", pink="#EC4899", pink_l="#F472B6", ear_in="#FFC4E1", navy="#141D38",
           white="#F6F8FC", hi="#6A86FF", gold="#FCD34D", teal="#2DD4BF", sky="#38BDF8", amber="#FBBF24")


def gemini_head(M, c, long_hair=True):
    """姐妹俩同一套头：渐变发、丸子髻、尖猫耳（内粉白，一只挂小金铃）、炫彩四角星。"""
    hz = M.hz
    H = head(M, c["blue"], c["hi"], bangs=(-3, -2, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["blue"], z0=hz - (2 if long_hair else 1), z1=hz + 4)
    H.tint(-4, 4, -3, 4, hz - 2, hz + 3, c["vio"], only=c["blue"])       # 往下渐变成紫，再到玫粉
    H.tint(-4, 4, -3, 4, hz - 2, hz + 1, c["pink"], only=c["vio"])
    H.face(-3, -3, hz + 2, FRONT, c["amber"]).face(2, -3, hz + 2, FRONT, c["teal"])   # 脸侧内层的一点彩虹
    H.face(-4, -2, hz, FRONT, c["sky"]).face(3, -2, hz + 1, FRONT, c["amber"])
    for sg in (1, -1):
        def X(x):
            return x if sg > 0 else -x - 1
        H.box(X(4), X(4) + 1, 0, 3, hz + 4, hz + 6, c["vio"])            # 丸子髻
        H.put(X(4), 1, hz + 6, c["vio"])
        H.face(X(4), 1, hz + 5, PX if sg > 0 else NX, c["pink_l"])
        for x in (1, 2, 3):                                              # 尖猫耳
            H.put(X(x), -1, hz + 7, c["blue"])
            H.put(X(x), 0, hz + 7, c["blue"])
        for x in (2, 3):
            H.put(X(x), -1, hz + 8, c["blue"])
            H.put(X(x), 0, hz + 8, c["blue"])
        H.put(X(3), -1, hz + 9, c["blue"])
        for (x, z) in ((2, hz + 7), (3, hz + 7), (3, hz + 8), (2, hz + 8)):
            H.face(X(x), -1, z, FRONT, c["ear_in"])
    H.put(4, -1, hz + 7, c["gold"])                                      # 左耳边的小金铃
    for (x, z, k) in ((2, 5, "gold"), (2, 6, "teal"), (1, 5, "sky"), (3, 5, "pink_l"), (2, 4, "amber")):
        H.put(x, -4, hz + z, c[k])                                       # 炫彩四角星（头侧，只有一枚）
    return H


def build(team=None, *, key=KEY, palette=PAL):
    c = palette
    M = Model(key, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # 藏青箱褶短裙（裙底两道白线）+ 白皮带
    B.box(-3, 3, -2, 3, 3, 5, c["navy"]).chamfer(-3, 3, -2, 3, 3, 5)
    for x in (-2, 0, 2):
        B.faces(x, x + 1, -2, -1, 3, 5, FRONT, "#1E2A4E")
    B.slab(-2.6, 2.6, -2.07, 3.07, 3.12, 3.24, c["white"]).slab(-2.6, 2.6, -2.07, 3.07, 3.38, 3.5, c["white"])
    B.slab(-2.07, 2.07, -1.07, 2.07, 4.75, 5.0, c["white"])
    B.slab(-0.3, 0.3, -1.12, -0.98, 4.7, 5.05, c["gold"])
    # 深藏青水手连帽短夹克（白内搭）+ 背后水手领 / 兜帽
    B.box(-2, 2, -1, 2, 5, 9, c["navy"])
    B.faces(-1, 1, -1, 0, 5, 9, FRONT, c["white"])
    B.slab(-1.1, -0.95, -1.12, -0.98, 5.0, 8.6, c["sky"]).slab(0.95, 1.1, -1.12, -0.98, 5.0, 8.6, c["sky"])
    B.box(-2, 2, 2, 4, 7, 9, c["navy"])                                   # 兜帽
    B.slab(-2.07, 2.07, 3.93, 4.07, 7.0, 7.15, c["white"]).slab(-2.07, 2.07, 3.93, 4.07, 7.35, 7.5, c["white"])
    B.slab(-1.0, 1.0, -1.16, 1.0, 8.55, 8.8, c["navy"])                   # 颈带
    B.slab(-0.22, 0.22, -1.24, -1.12, 8.0, 8.5, c["gold"])                # 小金坠
    # 腿：鸳鸯过膝袜（+X 白、-X 藏青）+ 球鞋
    VF.legs(M, c["white"], c["navy"], sole=c["white"])
    M.parts["footB"].box(-2, 0, -1, 1, 1, 4, c["navy"])
    M.parts["footA"].faces(0, 2, -1, 0, 3, 4, FRONT, c["pink"])          # 白袜口的细条纹
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 + 0.3, x0 + 1.7, -2.12, -0.98, 0.55, 0.75, c["white"])  # 鞋带
    # 手臂：藏青袖、天青袖口
    VF.arms(M, c["navy"], cuff=c["sky"])
    # 头
    gemini_head(M, c)
    P = VF.hair_long(M, c["vio"], -5, 5, z0=3, wavy=True, tip=c["pink"], tip_rows=2, strands=c["pink_l"])
    P.tint(-5, 5, 3, 5, hz + 0, hz + 2, c["blue"])                       # 后脑上段还是宝蓝
    for (x, z, k) in ((-5, 5, "teal"), (4, 6, "amber"), (-4, 7, "sky")):  # 中下段的两三缕彩虹丝
        if (x, 3, z) in P.vox:
            P.face(x, 3, z, PX if x > 0 else NX, c[k])
    T = M.part("tail", (0, 3, 5.5))                                      # 蓬松大猫尾：蓝 → 紫 → 玫粉
    T.box(-1, 1, 3, 8, 5, 6, c["blue"])
    T.box(-1, 1, 6, 8, 6, 11, c["vio"])
    T.tint(-1, 1, 6, 8, 9, 11, c["pink"])
    T.boxm(1, 2, 6, 8, 9, 11, c["pink"])
    T.box(-1, 1, 6, 8, 11, 12, c["pink_l"])
    M.tail_swing = 1.2
    VF.face(M, eye="#C2477E", lash="#2A1A4A", brow=c["vio"])
    VF.long_legs(M, 2)
    team_scarf(M, team)
    M.pal = c
    return M
