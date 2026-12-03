# -*- coding: utf-8 -*-
"""Sonnet（正式形象 v2，11-30 新加）：Opus、Fable 的妹妹。橙色蓬松短发（齐下巴、发尾外翘）、头顶一圈卷呆毛；
头侧（+X）一枚橙色 Claude 星芒发夹，下面黑缎带蝴蝶结 + 一串金流苏；奶白小披肩（橙边、橙星芒），白荷叶领 + 黑领带 + 星芒胸针，
黑束腰挂金链；裙子奶白打底、左侧黑裙片、前右一片橙色裙片（黑蝴蝶结 + 金流苏），橙色枝叶纹裙边、白荷叶边；
白长袜（橙缎带）、奶白系带短靴；抱着一本棕色星芒精装书。
第 13 集格斗身材（voxfight）：书用金链挂到背后（抱在胸前会挡出拳）；个子中等（腿不加长）。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "sonnet"
LABEL = "Sonnet"
COLOR = "#E0622A"
NOTES = ("焦橙", ["橙色蓬松短发 · 卷呆毛", "单侧星芒 · 黑缎带金流苏", "奶白小披肩 · 黑橙裙片"])
PAL = dict(hair="#EC6A33", hair_d="#C44D24", hair_hi="#FA9058", star="#F26A1F", star_c="#FFC07A",
           ribbon="#2E1F1A", tassel="#D9A040", cream="#FBE8DA", cape="#FFF5EC", frill="#F3DDCC",
           orange="#F07030", orange_d="#C9541F", dark="#3A2822", dark_l="#55392F", gold="#D6A245",
           sock="#FBF5EE", boot="#F4E3D2", lace="#8A5235", book="#6E3A24", page="#F6EBD6")


def _star(P, u, v, w0, w1, R, col, core, plane="y"):
    """八角星芒薄片：plane="y" 画在正面（u = x、v = z，厚度在 y 的 w0..w1）；plane="x" 画在侧面（u = y）。"""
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
    hz = M.hz
    B = M.part("body")
    # ---- 裙子（z 2..5，及膝、往下张开）：奶白打底，左侧黑裙片、前右橙裙片、右后黑裙片
    B.box(-3, 3, -2, 3, 2, 4, c["cream"]).chamfer(-3, 3, -2, 3, 2, 4)
    B.box(-2, 2, -1, 2, 4, 5, c["cream"])
    B.box(-3, 3, -1, 3, 4, 5, c["cream"]).chamfer(-3, 3, -1, 3, 4, 5)
    B.tint(-3, -2, 1, 3, 2, 4, c["dark"])                              # 左侧（-X）黑裙片（窄一条）
    B.tint(1, 3, -2, 0, 2, 4, c["orange"])                              # 前右橙裙片
    B.tint(2, 3, 0, 3, 2, 4, c["dark"])                                 # 右后黑裙片
    B.faces(1, 3, -2, 0, 2, 4, PX, c["orange_d"])
    B.faces(-3, -2, 1, 3, 2, 4, NX, c["dark"])
    B.slab(-2.07, 2.07, -2.07, 3.07, 1.7, 2.05, c["frill"])             # 白荷叶边（露在裙底）
    B.slab(-3.07, 3.07, -1.07, 2.07, 1.7, 2.05, c["frill"])
    B.slab(-1.0, 1.0, -2.12, -2.0, 2.25, 2.4, c["orange"])              # 裙边橙色枝叶纹（一道线 + 几片叶）
    for x in (-0.8, -0.1, 0.6):
        B.slab(x, x + 0.25, -2.14, -2.0, 2.4, 2.75, c["orange"])
    B.slab(-3.12, -3.0, 1.0, 2.0, 2.2, 2.32, c["gold"])               # 黑裙片金边
    _star(B, -0.2, 3.0, -3.16, -3.04, 0.55, c["orange"], c["star_c"], plane="x")   # 黑裙片上的橙星芒
    B.slab(-2.9, -1.3, -2.24, -2.1, 3.9, 4.6, c["ribbon"])              # 裙前黑蝴蝶结 + 金流苏
    B.slab(-2.3, -1.9, -2.3, -2.16, 3.95, 4.55, c["dark_l"])
    B.slab(-2.2, -2.0, -2.24, -2.12, 2.9, 3.95, c["tassel"])
    B.slab(-2.35, -1.85, -2.26, -2.1, 2.45, 2.95, c["tassel"])
    # ---- 上身：奶白衬衣、黑束腰（金扣 + 金链）、奶白小披肩（橙边、橙星芒）
    B.box(-2, 2, -1, 2, 5, 9, c["cream"])
    B.box(-2, 2, -1, 2, 5, 7, c["dark"])
    B.faces(-1, 1, -1, 0, 5, 7, FRONT, c["dark_l"])
    for z in (5.4, 6.2):
        B.slab(-0.75, -0.45, -1.12, -0.98, z, z + 0.3, c["gold"]).slab(0.45, 0.75, -1.12, -0.98, z, z + 0.3, c["gold"])
    B.slab(-2.05, 2.05, -1.1, -1.0, 4.95, 5.12, c["gold"])               # 腰间金链
    B.slab(-1.2, -0.6, -1.12, -1.0, 4.7, 4.95, c["gold"])
    B.box(-2, 2, -1, 3, 7, 9, c["cape"])                                  # 小披肩（罩住肩背，后面多垂一格）
    B.faces(-1, 1, -1, 0, 7, 9, FRONT, c["cream"])
    B.slab(-2.08, 2.08, -1.08, 3.08, 6.95, 7.18, c["orange"])            # 披肩橙边
    _star(B, -1.45, 7.95, -1.14, -1.02, 0.42, c["orange"], c["orange"])
    _star(B, 1.45, 7.95, -1.14, -1.02, 0.42, c["orange"], c["orange"])
    _star(B, 0.0, 8.0, 3.04, 3.14, 0.6, c["orange"], c["star_c"], plane="y")   # 背后一枚
    B.slab(-0.95, 0.95, -1.16, -0.9, 8.55, 9.05, c["frill"])             # 白荷叶领
    B.slab(-0.42, 0.42, -1.22, -1.02, 7.2, 8.55, c["ribbon"])            # 黑领带
    _star(B, 0.0, 8.35, -1.3, -1.2, 0.45, c["star"], c["star_c"])        # 领口星芒胸针
    # ---- 腿：白长袜（橙缎带）+ 奶白系带短靴
    VF.legs(M, c["sock"], c["boot"], sole=c["lace"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.06, x0 + 2.06, -1.06, 1.06, 0.95, 1.2, c["boot"])  # 靴口
        P.slab(x0 + 0.55, x0 + 1.45, -2.08, -1.96, 0.35, 0.6, c["lace"])  # 鞋带
        P.slab(x0 + 0.55, x0 + 1.45, -1.1, -0.98, 0.3, 0.9, c["lace"])
        P.slab(x0 - 0.07, x0 + 2.07, -1.07, 1.07, 1.55, 1.75, c["orange"])  # 袜子上的橙缎带
    # ---- 手臂：奶白袖、披肩罩住的肩头（橙边）、荷叶袖口
    VF.arms(M, c["cream"], cuff=c["frill"], shoulder=c["cape"])
    for nm in ("armA", "armB"):
        P = M.parts[nm]
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.07, x0 + 2.07, -1.07, 1.07, hz - 1.12, hz - 0.92, c["orange"])
    # ---- 棕色星芒精装书：金链挂在背后
    zb = 4
    B.box(-2, 1, 3, 4, zb + 1, zb + 3, c["book"])
    B.faces(-2, 1, 3, 4, zb + 2, zb + 3, TOP, c["page"])
    B.faces(0, 1, 3, 4, zb + 1, zb + 3, PX, c["page"])
    _star(B, -0.5, zb + 2.0, 4.0, 4.12, 0.6, c["star"], c["star_c"])
    B.slab(-2.1, 1.1, 2.95, 3.05, zb + 2.8, zb + 3.1, c["gold"])
    # ---- 头：蓬松短发（比头宽一圈、齐下巴、发尾外翘）
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -1, 0, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 4)
    H.boxm(4, 5, -2, 3, hz, hz + 4, c["hair"])                            # 两侧蓬出去一格
    H.cut(4, 5, 2, 3, hz + 3, hz + 4).cut(-5, -4, 2, 3, hz + 3, hz + 4)
    H.cut(4, 5, -2, -1, hz + 3, hz + 4).cut(-5, -4, -2, -1, hz + 3, hz + 4)
    H.boxm(4, 5, -2, 2, hz - 1, hz, c["hair_d"])                          # 发尾外翘
    H.putm(5, -1, hz - 1, c["hair_d"]).putm(5, 0, hz - 1, c["hair_d"])
    H.box(-4, 4, 2, 4, hz - 1, hz, c["hair_d"])                           # 后颈发尾
    H.tint(-4, 4, -3, 4, hz, hz + 1, c["hair_d"], only=c["hair"])         # 发梢一排暗一号
    H.put(-2, -2, hz + 7, c["hair"]).put(2, 1, hz + 7, c["hair"])          # 头顶乱翘
    H.put(-1, 0, hz + 7, c["hair"])                                       # 头顶一圈卷呆毛（细圈，侧面看得出是个圈）
    yc, zc, r, t = 0.3, hz + 8.75, 0.95, 0.36
    H.slab(-0.85, -0.15, yc - r, yc + r, zc + r - t, zc + r, c["hair"])
    H.slab(-0.85, -0.15, yc - r, yc - r + t, zc - r + 0.1, zc + r, c["hair"])
    H.slab(-0.85, -0.15, yc + r - t, yc + r, zc - r + 0.35, zc + r - 0.2, c["hair"])
    H.slab(-0.85, -0.15, yc - r, yc + 0.1, zc - r, zc - r + t, c["hair"])
    for (y, z) in ((-1, 2), (1, 1), (0, 2), (2, 2)):                      # 侧面发丝（亮暗相间）
        H.face(4, y, hz + z, PX, c["hair_hi"] if y % 2 == 0 else c["hair_d"])
        H.face(-5, y, hz + z, NX, c["hair_hi"] if y % 2 == 0 else c["hair_d"])
    # Claude 星芒（只有一枚，+X 头侧偏前）+ 黑缎带蝴蝶结 + 金流苏
    _star(H, 2.6, hz + 5.6, -3.3, -3.06, 1.35, c["star"], c["star_c"])
    H.slab(5.0, 5.28, -0.9, 0.3, hz + 3.0, hz + 4.2, c["ribbon"])          # 缎带蝴蝶结（侧面）
    H.slab(5.0, 5.28, 0.7, 1.9, hz + 3.0, hz + 4.2, c["ribbon"])
    H.slab(5.0, 5.36, 0.15, 0.85, hz + 3.25, hz + 3.95, c["dark_l"])
    H.slab(5.0, 5.2, 0.35, 0.65, hz + 0.9, hz + 3.25, c["tassel"])          # 金流苏
    H.slab(5.0, 5.24, 0.2, 0.8, hz - 0.1, hz + 0.95, c["tassel"])
    H.slab(5.0, 5.2, 1.3, 1.7, hz + 1.6, hz + 3.0, c["frill"])             # 缎带垂下的白尾
    VF.face(M, eye="#C4602A", lash="#5A2614", brow=c["hair_d"])
    team_scarf(M, team)
    M.pal = c
    return M
