# -*- coding: utf-8 -*-
"""Qwen（正式形象 v2）：蓝紫色半挽大波浪长发，一条粗麻花辫垂在左肩前（看画面在右边，和团扇分在两侧），头侧一枚紫白六角发饰、另一侧一枚小银发梳；
月白立领盘扣短衫 + 深绀紫偏裁云肩（银流苏），深绀紫马面中长裙（裙门亮一号、银滚边），白丝袜、深紫单鞋；
手执烟紫圆团扇。
第 13 集格斗身材（voxfight）：团扇柄攥在 -X 那只手里、扇面顺着手臂伸出去；马面裙一侧绣一枝白梅；盘扣、银流苏。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "qwen"
LABEL = "千问"
COLOR = "#8A6AF2"
NOTES = ("长春花紫", ["蓝紫半挽长发 · 肩前粗辫", "紫白六角发饰", "深绀紫云肩 · 马面裙 · 团扇"])
PAL = dict(hair="#6A62E6", hair_d="#4E46C4", hair_hi="#9A90FA", indigo="#2A2470", skirt="#3B31A0", panel="#5A4CC8",
           blouse="#DCD6F6", pearl="#F4F2FA", silver="#D8DCE8", fan="#A99CF0", logo="#6F5CF2", shoe="#2A2470",
           plum="#F7D9EC", wood="#5A3A5E")


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # 深绀紫马面中长裙（到小腿肚）：平挺裙门、两侧褶、银滚边、一枝白梅
    B.box(-3, 3, -2, 3, 2, 4, c["skirt"]).chamfer(-3, 3, -2, 3, 2, 4)
    B.box(-3, 3, -1, 3, 4, 5, c["skirt"]).chamfer(-3, 3, -1, 3, 4, 5)
    B.box(-2, 2, -1, 2, 4, 5, c["skirt"])
    B.tint(-1, 1, -2, -1, 2, 5, c["panel"])                               # 裙门
    for x in (-3, 2):
        B.faces(x, x + 1, -2, 3, 2, 5, FRONT, c["indigo"])
    for y in (-1, 1):
        B.faces(2, 3, y, y + 1, 2, 5, PX, c["indigo"]).faces(-3, -2, y, y + 1, 2, 5, NX, c["indigo"])
    B.slab(-2.07, 2.07, -2.07, 3.07, 2.0, 2.2, c["silver"]).slab(-3.07, 3.07, -1.07, 2.07, 2.0, 2.2, c["silver"])
    B.slab(-1.07, -0.93, -2.1, -1.95, 2.0, 5.0, c["silver"]).slab(0.93, 1.07, -2.1, -1.95, 2.0, 5.0, c["silver"])
    for (y, z) in ((0.2, 2.6), (0.8, 3.1), (1.4, 2.8), (1.0, 3.7)):      # +X 侧一枝白梅
        B.slab(3.0, 3.1, y, y + 0.35, z, z + 0.35, c["plum"])
    B.slab(3.0, 3.06, 0.3, 1.6, 2.5, 2.6, c["wood"])
    B.box(-2, 2, -1, 2, 5, 6, c["indigo"])                                # 高腰宽封腰
    B.slab(-0.3, 0.3, -1.14, -0.98, 5.2, 5.8, c["silver"])
    # 月白立领盘扣短衫 + 偏裁云肩（银流苏）
    B.box(-2, 2, -1, 2, 6, 9, c["blouse"])
    for z in (6.4, 7.2):                                                  # 盘扣
        B.slab(-0.45, 0.45, -1.14, -0.98, z, z + 0.22, c["indigo"])
    B.box(-2, 2, -1, 3, 8, 9, c["indigo"])                                # 云肩
    B.box(-2, 2, 2, 3, 7, 8, c["indigo"])
    B.faces(-2, 2, -1, 3, 8, 9, TOP, c["panel"])
    B.faces(-1, 1, -1, 0, 8, 9, FRONT, c["blouse"])
    B.slab(-0.9, 0.9, -1.14, -0.9, 8.55, 9.05, c["pearl"])                # 立领
    for x in (-1.9, -1.35, 1.0, 1.55):                                    # 云肩尖下的银流苏
        B.slab(x, x + 0.22, -1.14, -0.98, 7.0, 8.0, c["silver"])
    # 腿：白丝袜 + 深紫单鞋
    VF.legs(M, c["pearl"], c["shoe"], sole=c["indigo"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 + 0.6, x0 + 1.4, -2.14, -1.98, 0.35, 0.75, c["silver"])   # 鞋头小银花
    # 手臂：月白宽袖、深紫袖口、云肩罩住的肩头
    VF.arms(M, c["blouse"], cuff=c["indigo"], shoulder=c["indigo"])
    for P in (M.parts["armA"], M.parts["armB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.2, x0 + 2.2, -1.2, 1.2, hz - 3.0, hz - 2.0, c["blouse"])   # 宽袖口往外张
    A = M.parts["armB"]                                                   # 烟紫圆团扇：柄攥在拳里，扇面顺着手臂伸出去
    zf = hz - 5
    A.slab(-3.15, -2.85, -0.15, 0.15, zf - 1.2, zf + 0.3, c["wood"])
    A.slab(-3.1, -1.9, -1.5, 1.5, zf - 4.2, zf - 1.2, c["fan"])           # 扇面（两块交叉的薄片拼成八角近似的圆）
    A.slab(-3.05, -1.95, -1.1, 1.1, zf - 4.6, zf - 0.8, c["fan"])
    A.slab(-3.16, -1.84, -1.55, 1.55, zf - 4.25, zf - 4.05, c["silver"]).slab(-3.16, -1.84, -1.55, 1.55, zf - 1.35, zf - 1.15, c["silver"])
    A.slab(-3.18, -1.82, -0.35, 0.35, zf - 3.1, zf - 2.4, c["pearl"])     # 扇面上一朵白梅
    A.slab(-3.18, -1.82, 0.4, 0.8, zf - 2.3, zf - 1.9, c["pearl"])
    A.slab(-2.62, -2.38, -0.12, 0.12, zf - 5.6, zf - 4.6, c["silver"])     # 扇坠
    # 头
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 4)
    H.box(-2, 2, 3, 5, hz + 4, hz + 6, c["hair"])                         # 半挽的发髻（脑后上方）
    H.faces(-2, 2, 4, 5, hz + 4, hz + 6, BACK, c["hair_d"])
    H.box(-1, 1, 4, 5, hz + 6, hz + 7, c["hair_hi"])
    H.box(2, 4, -4, -3, hz + 5, hz + 7, c["logo"])                        # 六角发饰（头侧，只有一枚）
    H.face(2, -4, hz + 6, FRONT, c["pearl"]).face(3, -4, hz + 5, FRONT, c["pearl"])
    H.put(-4, 0, hz + 6, c["silver"]).put(-5, 0, hz + 6, c["silver"]).put(-5, 1, hz + 6, c["silver"])   # 另一侧小银发梳
    T = M.part("tailL", (4, -2, hz + 0.5))                                # 肩前的粗麻花辫（+X，画面右边；团扇在另一边）
    T.box(3, 5, -3, -1, hz, hz + 2, c["hair"])
    for z in range(hz - 5, hz):
        T.box(3, 5, -3, -1, z, z + 1, c["hair_hi"] if (z - hz) % 2 else c["hair_d"])
        if (z - hz) % 2:
            T.cut(3, 4, -3, -2, z, z + 1)                                 # 一节一节错开，看得出是麻花辫
        else:
            T.cut(4, 5, -2, -1, z, z + 1)
    T.box(3, 5, -3, -1, hz - 6, hz - 5, c["silver"])                      # 辫尾银坠
    VF.hair_long(M, c["hair"], -5, 5, z0=3, wavy=True, shade=c["hair_d"], shade_rows=2, strands=c["hair_d"])
    VF.face(M, eye="#6A4FD0", lash="#2A1F5E", brow=c["hair_d"])
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    return M
