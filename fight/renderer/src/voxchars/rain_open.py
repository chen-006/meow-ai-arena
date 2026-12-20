# -*- coding: utf-8 -*-
"""听雨楼主 · 揭面版（12-19 第38局样片用，GPT-6.3 正常档公开身份后）：
保留听雨楼主全套造型（乌发高髻白玉冠、横簪、朱红发绳、靛紫宽袖长袍绣雨丝、朱红伞带、背后收拢的朱红油纸伞），
摘下月白面巾露脸，保留 GPT-6.3（Astra）翡翠绿眼眸，与蒙面版 mask_rain 互不干扰。"""
from voxkit import Model, head, team_scarf, FRONT, TOP
import voxfight as VF
from voxchars._mask import _rain_robe
from voxchars.mask_rain import PAL as RAIN_PAL

KEY = "rain_open"
LABEL = "BOSS · GPT-6.3"
COLOR = "#6A5FB8"
NOTES = ("雨夜靛 · 揭面", ["高髻白玉冠 · 揭面露脸", "背后一把朱红油纸伞", "靛紫长袍 · 雨丝纹"])
PAL = dict(RAIN_PAL)


def _rain_head_open(M, c):
    """听雨楼主揭面头：乌发高髻、白玉冠 + 横簪 + 朱红发绳，不蒙面巾、露出完整面容，玉冠后垂两条月白飘带。"""
    hz = M.hz
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, 1, 2), shine=True)
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 5)
    t = hz + 7
    H.box(-2, 2, -1, 3, t, t + 1, c["jade"])
    H.box(-1, 1, 0, 2, t + 1, t + 5, c["hair"])
    H.box(-2, 2, -1, 3, t + 2, t + 4, c["hair"]).chamfer(-2, 2, -1, 3, t + 2, t + 4)
    H.faces(-1, 1, 0, 1, t + 4, t + 5, TOP, c["hair_hi"])
    H.slab(-1.1, 1.1, -0.1, 2.1, t + 1.0, t + 1.35, c["strap"])         # 朱红发绳
    H.slab(-3.3, 3.3, 0.75, 1.25, t + 0.3, t + 0.75, c["wood_hi"])      # 横簪
    H.slab(-3.75, -3.2, 0.55, 1.45, t + 0.1, t + 0.95, c["jade"])
    # 玉冠后垂两条月白发带（随动作飘动）
    T = M.part("tailL", (1.5, 3.5, hz + 5))
    T.box(1, 2, 3, 4, hz - 1, hz + 5, c["scarf"])
    T = M.part("tailR", (-1.5, 3.5, hz + 5))
    T.box(-2, -1, 3, 4, hz + 0, hz + 5, c["scarf_hi"])


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    B = M.part("body")
    # 长衫下摆（开衩）+ 上身（与 mask_rain 完全一致）
    B.box(-3, 3, -2, 3, 2, 5, c["robe"]).chamfer(-3, 3, -2, 3, 2, 5)
    B.faces(-1, 1, -2, -1, 2, 4, FRONT, c["robe_d"])
    B.slab(-3.07, 3.07, -1.07, 2.07, 2.0, 2.32, c["trim"])
    B.slab(-2.07, 2.07, -2.07, 3.07, 2.0, 2.32, c["trim"])
    B.box(-2, 2, -1, 2, 5, 9, c["robe"])
    B.box(-2, 2, -1, 2, 5, 6, c["sash"])
    B.slab(1.2, 1.6, -1.25, -0.95, 3.6, 5.2, c["sash"])
    B.slab(0.7, 1.1, -1.25, -0.95, 3.9, 5.2, c["sash_d"])
    for k in range(4):
        B.slab(-1.6 + k * 0.55, -1.0 + k * 0.55, -1.12, -0.98, 8.6 - k * 0.65, 9.05 - k * 0.65, c["trim"])
    B.faces(-2, 2, -1, 2, 8, 9, TOP, c["robe_d"])
    VF.legs(M, c["pants"], c["boot"], sole=c["boot_d"], sock=c["wrap"], sock_h=1)
    VF.arms(M, c["robe"], cuff=c["wrap"], shoulder=c["robe"])
    _rain_robe(M, B, c)
    _rain_head_open(M, c)
    # 翡翠绿眼眸（呼应 GPT-6.3 / Astra 身份公开），深墨眉睫
    VF.face(M, eye="#1F6B4E", lash="#142820", brow="#1B1A28")
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    M.hair_swing = 0.6
    return M
