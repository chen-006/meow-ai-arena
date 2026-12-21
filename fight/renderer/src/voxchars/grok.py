# -*- coding: utf-8 -*-
"""Grok（正式形象 v2）：头顶两侧高扎的璀璨金色蓬松大波浪双马尾（垂过臀），两根马尾根各系一只纯黑缎带蝴蝶结，
额前一侧一枚黑底白圈的 Ø 发夹；短款黑皮机车夹克、白衬衫歪系暗红领带、左臂暗红袖章，
黑色短裙裤（一侧拼暗红格纹），过膝黑丝（一条腿有破洞）、厚底黑马丁靴；手里一把黑银短戒尺。
第 13 集格斗身材（voxfight）：双马尾挂到脑后两侧（侧面不挡身子）；夹克翻领和银拉链、腰链、戒尺攥在 -X 手里顺着手臂伸出。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "grok"
LABEL = "Grok"
COLOR = "#FFD43B"
NOTES = ("金", ["金色大波浪双马尾", "黑蝴蝶结 · Ø 发夹", "黑皮机车夹克 · 红领带"])
PAL = dict(gold="#F5C23E", gold_d="#D9A21E", tip="#FFE07A", ink="#18181B", ink_l="#2E2E34", red="#991B1B",
           plaid="#B52A2A", white="#F4F4F6", silver="#CBD5E1", sole="#55555C")


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # 黑短裙裤（+X 一侧拼暗红格纹）+ 银星腰链
    B.box(-3, 3, -2, 3, 3, 5, c["ink"]).chamfer(-3, 3, -2, 3, 3, 5)
    B.tint(0, 3, -2, 3, 3, 5, c["plaid"])
    for (x, y, z) in ((1, -2, 3), (2, -1, 4), (0, -2, 4), (2, 1, 3), (1, 2, 4)):
        B.face(x, y, z, FRONT, c["ink"])
        if x == 2:
            B.face(x, y, z, PX, c["ink"])
    B.faces(0, 3, -2, 3, 3, 4, BACK, c["ink"])
    for k in range(4):                                                    # 腰链
        B.slab(-2.6 + k * 0.75, -2.15 + k * 0.75, -2.14, -2.0, 4.15 - k * 0.12, 4.32 - k * 0.12, c["silver"])
    # 短款黑皮机车夹克（敞开露白衬衫 + 歪系红领带）
    B.box(-2, 2, -1, 2, 5, 9, c["ink"])
    B.faces(-1, 1, -1, 0, 6, 9, FRONT, c["white"])
    B.slab(-0.45, 0.25, -1.18, -0.98, 5.6, 8.5, c["red"])                 # 歪系的领带
    B.slab(-0.6, 0.4, -1.18, -0.98, 8.2, 8.7, c["red"])
    B.faces(-2, -1, -1, 0, 7, 9, FRONT, c["ink_l"]).faces(1, 2, -1, 0, 7, 9, FRONT, c["ink_l"])   # 翻领
    B.slab(1.05, 1.18, -1.12, -0.98, 5.0, 7.0, c["silver"])               # 斜拉链
    B.slab(-2.07, 2.07, -1.07, 2.07, 5.0, 5.3, c["ink_l"])                # 夹克下摆
    # 腿：过膝黑丝（+X 腿一个破洞）+ 厚底马丁靴
    VF.legs(M, c["ink"], c["ink"], shoe_h=2, sole=c["sole"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.faces(x0, x0 + 2, -1, 0, 1, 2, FRONT, c["ink_l"])
        P.slab(x0 + 0.4, x0 + 1.6, -1.1, -0.98, 1.3, 1.45, c["silver"])  # 鞋带
    M.parts["footA"].face(1, -1, 3, FRONT, M.skin)                       # 破洞
    # 手臂：黑皮夹克袖、银袖扣；左臂（+X）暗红袖章
    VF.arms(M, c["ink"], cuff=c["ink_l"])
    M.parts["armA"].box(2, 4, -1, 1, hz - 3, hz - 2, c["red"])
    M.parts["armA"].slab(3.95, 4.1, -0.35, 0.35, hz - 2.85, hz - 2.15, c["white"])
    G = M.parts["armB"]                                                   # 黑银短戒尺：攥在拳里、顺着手臂伸出去
    zf = hz - 5
    G.box(-3, -2, -1, 0, zf - 4, zf, c["silver"])
    G.box(-3, -2, -1, 0, zf - 5, zf - 4, c["ink"])
    for z in range(zf - 4, zf):
        G.face(-3, -1, z, NX, c["ink_l"])
    # 头
    H = head(M, c["gold"], c["tip"], bangs=(-3, -2, -1, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["gold"], z0=hz - 1, z1=hz + 4)
    H.put(0, 0, hz + 7, c["gold"]).put(1, 0, hz + 8, c["gold"]).put(1, 0, hz + 9, c["tip"])   # 呆毛
    H.box(2, 4, -4, -3, hz + 4, hz + 6, c["ink"])                         # Ø 发夹（额前一侧，只有一枚）
    H.slab(2.3, 3.7, -4.12, -3.95, hz + 4.3, hz + 4.5, c["white"]).slab(2.3, 3.7, -4.12, -3.95, hz + 5.5, hz + 5.7, c["white"])
    H.slab(2.3, 2.5, -4.12, -3.95, hz + 4.3, hz + 5.7, c["white"]).slab(3.5, 3.7, -4.12, -3.95, hz + 4.3, hz + 5.7, c["white"])
    H.slab(2.9, 3.1, -4.16, -4.1, hz + 4.1, hz + 5.9, c["white"])
    for sg in (1, -1):
        def X(x):
            return x if sg > 0 else -x - 1
        for (x, y, z) in ((4, 2, 6), (4, 2, 7), (5, 2, 7), (5, 2, 5), (4, 2, 5), (4, 1, 6), (4, 3, 6)):   # 黑缎带蝴蝶结
            H.put(X(x), y, hz + z, c["ink"])
        T = M.part("tailL" if sg > 0 else "tailR", (5 * sg, 3, hz + 5.5))
        for z in range(3, hz + 6):                                        # 蓬松大波浪：挂在脑后两侧，一层往外鼓、一层往里收
            w = 1 if (z % 2 == 0) else 0
            for x in range(4, 6 + w):
                for y in (2, 3, 4):
                    if x == 5 + w and y != 3:
                        continue
                    col = c["gold"] if z > 4 else c["tip"]
                    if z % 4 == 1 and x >= 5:
                        col = c["gold_d"]
                    T.put(X(x), y, z, col)
    VF.face(M, eye="#2BA8E8", lash="#1A1A20", brow=c["gold_d"])
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    return M
