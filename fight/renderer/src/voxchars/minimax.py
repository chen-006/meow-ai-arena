# -*- coding: utf-8 -*-
"""MiniMax（正式形象 v2，12-04 用户选 B2"珊瑚灵鹿"，12-15 补体素）：黑曜石乌黑的蓬松微卷中长发、发尾一层珊瑚绯红挑染，
头顶一对珊瑚红小鹿角（标志，必须留），鹿角下一对毛绒鹿耳（外深内奶白），+X 头侧一枚白底红色声波发夹、+X 鹿角上垂一串珍珠小链，
-X 脑侧一个小发髻系绯红缎带（缎带尾垂到肩）；白纱泡泡袖衬衣 + 领口绯红细蝴蝶结，深墨黑小束腰（两排珍珠扣），
绯红两层及膝裙（白色浪纹边），腰间银链串红珠、挂一只小海螺；身后一条短鹿尾；白色过膝袜（+X 腿黑色袜带、脚踝绯红蝴蝶结）、黑玛丽珍鞋。
第 13 集格斗身材（voxfight）：海螺从手上挪到腰前银链上（拿在手上挡出拳）；个子中等（腿加长 1 格，和多数人一样）。"""
import math

from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, NZ, PX, NX
import voxfight as VF

KEY = "minimax"
LABEL = "MiniMax"
COLOR = "#E01C56"
NOTES = ("绯红", ["乌黑微卷发 · 绯红发尾", "珊瑚红鹿角 · 鹿耳 · 声波发夹", "黑束腰 · 绯红浪纹裙 · 小海螺"])
PAL = dict(hair="#2A2232", hair_hi="#4A3B5A", hair_d="#1C1622", hair_m="#6A2444", tip="#D0304E", tip_l="#EC5470",
           antler="#F0425E", antler_l="#FF8A9C", antler_d="#C42848",
           ear="#5A3E36", ear_in="#F6E2D6",
           blouse="#FBF4F4", blouse_d="#EADADD", vest="#211A26", vest_l="#3A2E44", pearl="#F6F0E8",
           skirt="#D02A4E", skirt_d="#A41E3C", skirt_l="#E4425F", wave="#FFF6F2",
           ribbon="#DC1E3E", ribbon_d="#A8142E", silver="#CDD2DC",
           sock="#F8F4F4", sock_d="#E6DEDE", shoe="#1E1A22", sole="#3C3442",
           tail="#4A3A3C", tail_l="#F4EAE2",
           shell="#FADCD4", shell_d="#E49A98", shell_c="#C9CED8", clip="#FFFFFF")

# 裙子（倒角后的八边形）一圈外沿，从前面中间开始顺时针走（俯视）
_RING = [(-2, -2), (2, -2), (2, -1), (3, -1), (3, 2), (2, 2), (2, 3), (-2, 3), (-2, 2), (-3, 2), (-3, -1), (-2, -1), (-2, -2)]


def _wave(P, z, col, amp=0.17, t=0.12, period=1.0, out=0.08):
    """裙边的白色浪纹（海浪起伏的细线）：沿倒角裙的一圈外沿，每 1/8 格一小段薄片，高度按正弦起伏。"""
    s = 0.0
    for (x0, y0), (x1, y1) in zip(_RING, _RING[1:]):
        L = abs(x1 - x0) + abs(y1 - y0)
        n = int(round(L * 8))
        for i in range(n):
            u0, u1 = i / n, (i + 1) / n
            zz = z + amp * math.sin(2 * math.pi * (s + (u0 + u1) / 2 * L) / period)
            if y0 == y1:                                   # 沿 x 走的边：往 ±y 推出去
                sg = -1 if y0 <= 0 else 1
                xa, xb = sorted((x0 + (x1 - x0) * u0, x0 + (x1 - x0) * u1))
                P.slab(xa, xb, y0 + sg * out - 0.06, y0 + sg * out + 0.06, zz - t / 2, zz + t / 2, col)
            else:                                          # 沿 y 走的边：往 ±x 推出去
                sg = -1 if x0 < 0 else 1
                ya, yb = sorted((y0 + (y1 - y0) * u0, y0 + (y1 - y0) * u1))
                P.slab(x0 + sg * out - 0.06, x0 + sg * out + 0.06, ya, yb, zz - t / 2, zz + t / 2, col)
        s += L


def _antler(H, sg, hz, c):
    """珊瑚红小鹿角（一侧）：根在头顶 x = 2，往上分成三叉（内叉、主叉最高、外叉），叉尖一格浅珊瑚色。sg = +1 / -1 左右。"""
    def X(x):
        return x if sg > 0 else -x - 1
    cells = [(2, 7, "antler_d"), (2, 8, "antler"), (1, 8, "antler"), (3, 8, "antler"), (4, 8, "antler"),
             (1, 9, "antler_l"),                                          # 内叉（最短）
             (3, 9, "antler"), (3, 10, "antler"), (3, 11, "antler_l"),    # 主叉
             (5, 8, "antler"), (5, 9, "antler"), (5, 10, "antler_l")]     # 外叉
    for (x, z, k) in cells:
        H.put(X(x), 0, hz + z, c[k])
    H.put(X(2), 1, hz + 7, c["antler_d"])                                # 根部厚一格（侧面看得出是长在头上）


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # ---- 绯红两层及膝裙：下层深一号（裙底浪纹），上层绯红（层边一道暗线 + 浪纹），前面竖褶
    B.box(-3, 3, -2, 3, 2, 3, c["skirt_d"]).chamfer(-3, 3, -2, 3, 2, 3)
    B.box(-3, 3, -2, 3, 3, 4, c["skirt"]).chamfer(-3, 3, -2, 3, 3, 4)
    B.box(-2, 2, -1, 2, 4, 5, c["skirt"])
    B.box(-3, 3, -1, 3, 4, 5, c["skirt"]).chamfer(-3, 3, -1, 3, 4, 5)
    for x in range(-2, 2):
        if x % 2 == 0:
            B.faces(x, x + 1, -2, -1, 3, 4, FRONT, c["skirt_l"])
            B.faces(x, x + 1, -2, -1, 2, 3, FRONT, c["skirt"])
    B.faces(-3, 3, -2, 3, 3, 4, NZ, c["skirt_d"])
    _wave(B, 2.38, c["wave"], amp=0.14, t=0.11)                          # 下层裙底浪纹
    _wave(B, 3.0, c["skirt_d"], amp=0.0, t=0.1, out=0.1)                 # 上层裙边（压一道暗线，看得出两层）
    _wave(B, 3.38, c["wave"], amp=0.17, t=0.12)                          # 上层裙边浪纹
    # ---- 上身：白纱衬衣 + 深墨黑小束腰（心形领口、两排珍珠扣、前尖下摆）
    B.box(-2, 2, -1, 2, 5, 9, c["blouse"])
    B.box(-2, 2, -1, 2, 5, 8, c["vest"])
    B.faces(-1, 1, -1, 0, 7, 8, FRONT, c["blouse"])
    B.slab(-1.0, 1.0, -1.1, -0.98, 6.86, 7.02, c["vest_l"])
    B.slab(-0.55, 0.55, -1.08, -0.98, 4.7, 5.05, c["vest"])               # 束腰前尖
    for x in (-0.75, 0.45):
        for z in (5.3, 5.95, 6.6):
            B.slab(x, x + 0.3, -1.14, -0.98, z, z + 0.3, c["pearl"])
    B.slab(-2.06, 2.06, -1.06, 2.06, 5.0, 5.14, c["vest_l"])
    for x in (-1.6, 1.3):                                                  # 背后交叉系带（两道暗线）
        B.slab(x, x + 0.3, 1.98, 2.1, 5.2, 7.8, c["vest_l"])
    # 高领 + 绯红细蝴蝶结（两根垂带）
    B.slab(-1.0, 1.0, -1.16, -0.9, 8.55, 9.05, c["blouse_d"])
    B.slab(-0.75, 0.75, -1.26, -1.12, 8.25, 8.7, c["ribbon"])
    B.slab(-0.16, 0.16, -1.32, -1.12, 8.22, 8.74, c["ribbon_d"])
    B.slab(-0.42, -0.22, -1.22, -1.1, 7.35, 8.25, c["ribbon"]).slab(0.22, 0.42, -1.22, -1.1, 7.45, 8.25, c["ribbon"])
    # 腰间银链：从 -X 腰侧斜着垂到前面，串三颗红珠；+X 腰前挂一只小海螺（银色螺盖）
    for k in range(7):
        x = -2.3 + k * 0.5
        z = 4.75 - 0.32 * math.sin(math.pi * k / 6)
        B.slab(x, x + 0.42, -1.16, -1.04, z, z + 0.1, c["silver"])
    for x, z in ((-1.4, 4.42), (-0.4, 4.36), (0.6, 4.42)):
        B.slab(x, x + 0.26, -1.22, -1.02, z, z + 0.26, c["ribbon"])
    B.slab(1.35, 1.48, -1.18, -1.04, 4.0, 4.82, c["silver"])
    B.slab(0.9, 2.0, -2.62, -2.08, 2.95, 3.95, c["shell"])                # 海螺：螺身
    B.slab(1.95, 2.45, -2.5, -2.14, 3.2, 3.7, c["shell_d"])               # 螺尖朝 +X
    B.slab(1.05, 1.85, -2.68, -2.6, 3.1, 3.85, c["shell_d"])              # 螺纹：一圈深粉、里面一圈浅、中心一点深
    B.slab(1.2, 1.7, -2.72, -2.64, 3.25, 3.7, c["shell"])
    B.slab(1.35, 1.55, -2.76, -2.68, 3.38, 3.58, c["shell_d"])
    B.slab(1.05, 1.85, -2.5, -2.12, 3.95, 4.18, c["shell_c"])             # 银色螺盖
    B.slab(1.33, 1.57, -2.4, -2.2, 4.18, 4.45, c["shell_c"])
    # ---- 鹿尾：裙后伸出一截短尾，外深内（下面、尾尖）奶白，微微上翘
    T = M.part("tail", (0, 3, 4.5))
    T.box(-1, 1, 3, 5, 4, 6, c["tail"])
    T.box(-1, 1, 5, 6, 4, 5, c["tail_l"])
    T.put(-1, 5, 5, c["tail"]).put(0, 5, 5, c["tail_l"])
    T.faces(-1, 1, 3, 6, 4, 5, NZ, c["tail_l"])
    M.tail_rest = 0.25
    # ---- 腿：白过膝袜（+X 腿袜口黑袜带、脚踝绯红蝴蝶结）+ 黑玛丽珍鞋
    VF.legs(M, c["sock"], c["shoe"], sole=c["sole"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.06, x0 + 2.06, -1.06, 1.06, 0.92, 1.12, c["shoe"])  # 鞋口
        P.slab(x0 + 0.2, x0 + 1.8, -1.12, -0.98, 1.0, 1.24, c["shoe"])     # 搭扣带
        P.slab(x0 + 1.5, x0 + 1.75, -1.16, -1.1, 1.02, 1.22, c["silver"])
    A = M.parts["footA"]
    A.slab(-0.07, 2.07, -1.07, 1.07, 2.55, 2.8, c["vest"])               # 黑袜带
    A.slab(-0.07, 2.07, -1.07, 1.07, 1.3, 1.5, c["ribbon"])              # 脚踝绯红蝴蝶结
    A.slab(2.0, 2.16, -0.9, -0.1, 1.2, 1.62, c["ribbon"]).slab(2.0, 2.16, 0.1, 0.9, 1.2, 1.62, c["ribbon"])
    A.slab(2.0, 2.22, -0.2, 0.2, 1.25, 1.55, c["ribbon_d"])
    # ---- 手臂：白纱泡泡袖（上臂鼓起来）、白袖口 + 珍珠扣；+X 手腕一圈绯红缎带
    VF.arms(M, c["blouse"], cuff=c["blouse_d"])
    for nm in ("armA", "armB"):
        P = M.parts[nm]
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.18, x0 + 2.18, -1.18, 1.18, hz - 1.9, hz - 0.15, c["blouse"])
        P.slab(x0 - 0.1, x0 + 2.1, -1.1, 1.1, hz - 2.6, hz - 1.9, c["blouse_d"])
    M.parts["armA"].slab(1.93, 4.07, -1.07, 1.07, hz - 3.0, hz - 2.72, c["ribbon"])
    M.parts["armA"].slab(4.0, 4.16, -0.5, 0.5, hz - 3.3, hz - 2.6, c["ribbon"])
    # ---- 头：乌黑蓬松微卷中长发，发尾一层绯红
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, 0, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 2, z1=hz + 4, tip=c["tip"])
    H.boxm(4, 5, -2, 3, hz - 1, hz + 4, c["hair"])                         # 两侧蓬出去的卷发
    H.cut(4, 5, -2, -1, hz + 3, hz + 4).cut(-5, -4, -2, -1, hz + 3, hz + 4)
    H.boxm(4, 5, -1, 2, hz - 3, hz - 1, c["hair"])                         # 垂到肩上的发尾
    H.cut(4, 5, 1, 2, hz - 3, hz - 2).cut(-5, -4, -1, 0, hz - 3, hz - 2)
    H.box(-4, 4, 2, 4, hz - 2, hz, c["hair"])                              # 后颈
    H.tint(-5, 5, -3, 4, hz - 3, hz - 1, c["tip"], only=c["hair"])          # 发尾绯红
    H.tint(-5, 5, -3, 4, hz - 1, hz, c["hair_m"], only=c["hair"])
    H.faces(4, 5, -2, 3, hz - 3, hz - 1, PX, c["tip_l"])
    H.faces(-5, -4, -2, 3, hz - 3, hz - 1, NX, c["tip_l"])
    for (y, z) in ((-1, 1), (1, 2), (0, 3)):                               # 侧面卷发的亮丝
        H.face(4, y, hz + z, PX, c["hair_hi"]).face(-5, y, hz + z, NX, c["hair_hi"])
    H.put(-2, -2, hz + 7, c["hair"]).put(1, 1, hz + 7, c["hair"])          # 头顶几缕乱翘
    # 珊瑚红鹿角（一对）+ 毛绒鹿耳（外深、正面奶白，横着往外翘）
    for sg in (1, -1):
        _antler(H, sg, hz, c)

        def X(x):
            return x if sg > 0 else -x - 1
        for (x, z) in ((4, 5), (5, 5), (5, 6), (6, 6)):
            for y in (-1, 0):
                H.put(X(x), y, hz + z, c["ear"])
        for (x, z) in ((5, 5), (5, 6), (6, 6)):
            H.face(X(x), -1, hz + z, FRONT, c["ear_in"])
        H.face(X(5), -1, hz + 5, NZ, c["ear_in"])
        H.put(X(6), -1, hz + 7, c["ear"])
    # +X 鹿角外叉上垂一串珍珠小链
    H.slab(5.42, 5.58, 0.42, 0.58, hz + 7.55, hz + 8.0, c["silver"])
    H.slab(5.3, 5.7, 0.3, 0.7, hz + 7.15, hz + 7.55, c["pearl"])
    # +X 头侧白底声波发夹（MiniMax 标：几根高低不一的红竖条）
    H.slab(1.55, 2.98, -3.2, -3.02, hz + 4.2, hz + 5.6, c["clip"])
    for (x, z0, z1) in ((1.75, 4.65, 5.15), (2.05, 4.42, 5.38), (2.35, 4.55, 5.25), (2.65, 4.75, 5.05)):
        H.slab(x, x + 0.18, -3.26, -3.18, hz + z0, hz + z1, c["ribbon"])
    # -X 脑侧小发髻 + 绯红缎带（蝴蝶结 + 垂到肩的缎带尾）
    H.box(-6, -5, 0, 3, hz + 3, hz + 5, c["hair"])
    H.put(-6, 1, hz + 5, c["hair"])
    H.slab(-6.24, -6.0, -0.3, 0.9, hz + 3.3, hz + 4.7, c["ribbon"]).slab(-6.24, -6.0, 1.5, 2.7, hz + 3.3, hz + 4.7, c["ribbon"])
    H.slab(-6.32, -6.0, 0.8, 1.6, hz + 3.6, hz + 4.4, c["ribbon_d"])
    H.slab(-6.1, -5.0, 0.9, 1.7, hz + 2.86, hz + 3.06, c["ribbon"])              # 缎带尾从发髻下面绕出来、贴着卷发垂到肩
    H.slab(-5.22, -5.02, 0.9, 1.2, hz - 0.8, hz + 3.0, c["ribbon"]).slab(-5.22, -5.02, 1.4, 1.7, hz - 0.2, hz + 3.0, c["ribbon"])
    # 脑后：蓬松微卷到胸口，下面两排绯红
    VF.hair_long(M, c["hair"], -5, 5, z0=5, z1=hz + 2, wavy=True, tip=c["tip"], tip_rows=2, shade=c["hair_m"],
                 shade_rows=1, strands="#3A2E46")
    M.hair_swing = 0.8
    VF.face(M, eye="#D8304C", lash="#3A1424", brow=c["hair"])
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    return M
