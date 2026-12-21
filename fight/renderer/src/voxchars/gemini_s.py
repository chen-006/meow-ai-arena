# -*- coding: utf-8 -*-
"""小 Gemini（正式形象 v2 小版，Gemini 的妹妹）：和姐姐同一套设计缩小一号——同样的宝蓝 → 星云紫 → 玫粉渐变发、
蓝色尖猫耳（内侧粉白、一只耳边小金铃）、两侧丸子髻、炫彩四角星发夹、蓝紫玫粉大猫尾；
区别：个子更矮、头身更 Q，头发只到肩下（姐姐垂到大腿），白色泡泡短袖 + 深藏青短款水手披肩夹克、胸前藏青蝴蝶结，
藏青背带百褶短裙（两道白线），一腿藏青过膝袜、一腿白过膝袜（袜口紫粉条纹），魔术贴球鞋。主色取樱粉（姐姐是粉品红）。
第 13 集格斗身材（voxfight）：腿不加长、整体再缩 0.93（比姐姐矮一头多，只比 Sol 高一点）；头和姐姐共用 gemini.gemini_head。"""
from voxkit import Model, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF
from voxchars.gemini import gemini_head

KEY = "gemini_s"
LABEL = "小 Gemini"
COLOR = "#FFA6D6"
NOTES = ("樱粉", ["蓝紫粉渐变及肩发 · 猫耳丸子", "四角星发夹 · 大猫尾", "泡泡袖 · 背带短裙 · 个子小"])
PAL = dict(blue="#2C55E0", vio="#7C3AED", pink="#EC4899", pink_l="#F472B6", ear_in="#FFC4E1", navy="#141D38",
           white="#F6F8FC", hi="#6A86FF", gold="#FCD34D", teal="#2DD4BF", sky="#38BDF8", amber="#FBBF24")


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    M.scale = 0.93                                                        # 整体再小一号：场上一眼看出是妹妹
    hz = M.hz
    B = M.part("body")
    # 藏青背带百褶短裙（两道白线）
    B.box(-3, 3, -2, 3, 3, 5, c["navy"]).chamfer(-3, 3, -2, 3, 3, 5)
    for x in (-2, 0, 2):
        B.faces(x, x + 1, -2, -1, 3, 5, FRONT, "#1E2A4E")
    B.slab(-2.6, 2.6, -2.07, 3.07, 3.1, 3.22, c["white"]).slab(-2.6, 2.6, -2.07, 3.07, 3.36, 3.48, c["white"])
    # 白衬衫 + 背带 + 短款水手披肩夹克（只罩到胸口）+ 胸前蝴蝶结
    B.box(-2, 2, -1, 2, 5, 9, c["white"])
    B.faces(-2, -1, -1, 0, 5, 7, FRONT, c["navy"]).faces(1, 2, -1, 0, 5, 7, FRONT, c["navy"])
    B.faces(-2, -1, 1, 2, 5, 7, BACK, c["navy"]).faces(1, 2, 1, 2, 5, 7, BACK, c["navy"])
    B.box(-2, 2, -1, 3, 7, 9, c["navy"])
    B.faces(-1, 1, -1, 0, 7, 9, FRONT, c["white"])
    B.slab(-2.07, 2.07, 2.93, 3.07, 7.0, 7.14, c["white"])
    B.slab(-1.0, 1.0, -1.22, -1.0, 7.4, 8.2, c["navy"])                  # 蝴蝶结
    B.slab(-0.22, 0.22, -1.3, -1.18, 7.55, 8.05, c["gold"])              # 中间的小金扣
    # 腿：鸳鸯过膝袜（白袜口紫粉条纹）+ 魔术贴球鞋
    VF.legs(M, c["white"], c["navy"], sole=c["white"])
    M.parts["footB"].box(-2, 0, -1, 1, 1, 4, c["navy"])
    M.parts["footA"].faces(0, 2, -1, 0, 3, 4, FRONT, c["vio"])
    M.parts["footA"].faces(0, 2, -1, 1, 3, 4, PX, c["pink"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 + 0.2, x0 + 1.8, -2.12, -0.98, 0.5, 0.78, c["white"])  # 魔术贴
    # 手臂：白泡泡短袖（露小臂）
    VF.arms(M, M.skin, cuff=M.skin, shoulder=c["white"])
    for P in (M.parts["armA"], M.parts["armB"]):
        x0 = min(k[0] for k in P.vox)
        P.box(x0, x0 + 2, -1, 1, hz - 2, hz - 1, c["white"])
        P.slab(x0 - 0.2, x0 + 2.2, -1.2, 1.2, hz - 1.9, hz - 0.1, c["white"])
        P.slab(x0 - 0.22, x0 + 2.22, -1.22, 1.22, hz - 2.0, hz - 1.8, c["navy"])
    # 头：和姐姐同一套，头发只到肩下
    gemini_head(M, c, long_hair=False)
    H = M.parts["head"]
    H.boxm(4, 5, -1, 3, hz, hz + 3, c["vio"])                            # 两侧蓬起的及肩发
    H.tint(-5, 5, -1, 3, hz, hz + 1, c["pink"], only=c["vio"])
    P = VF.hair_long(M, c["vio"], -5, 5, z0=hz - 2, z1=hz + 3, wavy=True, tip=c["pink"], tip_rows=1, taper=False)
    P.tint(-5, 5, 3, 5, hz + 1, hz + 3, c["blue"])
    T = M.part("tail", (0, 3, 5.5))                                      # 大猫尾：蓝 → 紫 → 玫粉
    T.box(-1, 1, 3, 7, 5, 6, c["blue"])
    T.box(-1, 1, 5, 7, 6, 10, c["vio"])
    T.tint(-1, 1, 5, 7, 8, 10, c["pink"])
    T.boxm(1, 2, 5, 7, 8, 10, c["pink"])
    M.tail_swing = 1.3
    VF.face(M, eye="#C2477E", lash="#2A1A4A", brow=c["vio"])
    team_scarf(M, team)
    M.pal = c
    return M
