# -*- coding: utf-8 -*-
"""陪练机器人（训练 AI 足球专用，12-01 新做）：第 8 集的参考 bot（基准 / 中档陪练 / 陪练）和没有体素形象的选手
（混元、阶跃）都用它。白色圆头盔 + 深色面罩、面罩上一对青色 LED 眼（四套表情照样能换）、头顶一根小天线；
浅灰机身、胸口一块队伍色的号码板、深灰关节、黑色足球鞋。格斗身材（voxfight），身高和多数人一样。
team：队伍色（胸口号码板、天线灯、围脖）；不给就用青色。"""
from voxkit import Model, FRONT, TOP, BACK
import voxfight as VF

KEY = "bot"
LABEL = "陪练机器人"
COLOR = "#7A8699"
NOTES = ("铁灰", ["白头盔 · 深色面罩", "青色 LED 眼", "胸口队伍色号码板"])
PAL = dict(shell="#EEF1F5", shell_d="#C9D0DA", body="#B7C0CC", joint="#5B6575", visor="#1C2230", led="#4FF0FF",
           led_d="#1FA6C8", shoe="#23262E", stud="#F2F2F2")


def build(team=None):
    c = PAL
    tc = team or "#3FC7E0"
    M = Model(KEY, hz=9, skin=c["shell_d"])
    VF.fighter(M)
    hz = M.hz
    # 身体：机身 + 胸口号码板 + 腰部关节环
    B = M.part("body")
    B.box(-2, 2, -1, 2, 4, 9, c["body"])
    B.box(-2, 2, -1, 2, 4, 5, c["joint"])                         # 腰
    B.box(-2, 2, -1, 2, 8, 9, c["shell"])                         # 肩甲上沿
    B.faces(-1, 1, -1, 0, 5, 8, FRONT, tc)                         # 胸口号码板
    B.slab(-1.1, 1.1, -1.12, -1.0, 7.55, 7.75, c["shell"])
    B.faces(-1, 1, 1, 2, 6, 8, BACK, tc)                           # 背后也有一块
    B.slab(-2.06, 2.06, -1.06, 2.06, 8.7, 9.0, c["joint"])          # 脖子环
    # 腿：浅灰外壳 + 深色膝关节 + 黑鞋
    fa, fb = VF.legs(M, c["shell_d"], c["shoe"], sole=c["stud"])
    for P in (fa, fb):
        x0 = min(k[0] for k in P.vox)
        P.tint(x0, x0 + 2, -1, 1, 2, 3, c["joint"])
    # 手臂：白色外壳、深色手
    VF.arms(M, c["shell"], hand=c["joint"], cuff=c["body"], shoulder=c["shell"], knuckle="#3A4250")
    # 头：圆头盔（8 × 7 × 7，削角），正面一整块深色面罩
    H = M.part("head", (0, 0.5, hz))
    H.box(-4, 4, -3, 4, hz, hz + 7, c["shell"])
    for x in (-4, 3):
        for y in (-3, 3):
            H.cut(x, x + 1, y, y + 1, hz, hz + 7)
    H.cut(-4, 4, -3, 4, hz + 6, hz + 7)
    H.box(-3, 3, -2, 3, hz + 6, hz + 7, c["shell"])
    H.cut(-4, -3, -3, 4, hz, hz + 1).cut(3, 4, -3, 4, hz, hz + 1).cut(-4, 4, 3, 4, hz, hz + 1)
    H.tint(-3, 3, -3, -2, hz + 1, hz + 5, c["visor"])              # 面罩
    H.tint(-3, 3, -3, -2, hz, hz + 1, c["shell_d"])                # 下巴
    H.faces(-4, 4, -3, 4, hz + 3, hz + 4, BACK, c["shell_d"])       # 后脑一道线
    for x in (-4, 3):                                              # 耳侧圆盘（队伍色小灯）
        H.box(x, x + 1, 0, 2, hz + 2, hz + 4, c["joint"])
        H.face(x, 0, hz + 3, 0 if x > 0 else 1, tc)
    H.box(0, 1, 1, 2, hz + 7, hz + 9, c["joint"])                  # 天线
    H.box(0, 1, 1, 2, hz + 9, hz + 10, tc)
    H.face(-2, -1, hz + 6, TOP, "#FFFFFF")                         # 头盔高光
    H.face(-1, -1, hz + 6, TOP, "#FFFFFF")
    # 四套表情：面罩上的 LED
    y0, y1 = -3.11, -2.9
    piv = (0, 0.5, hz)
    fo = M.part("face_open", piv, outline=False)
    ft = M.part("face_tight", piv, outline=False)
    fh = M.part("face_happy", piv, outline=False)
    ff = M.part("face_fierce", piv, outline=False)
    led, led_d = c["led"], c["led_d"]
    for cx in (-2, 1):
        fo.slab(cx - 0.15, cx + 1.15, y0, y1, hz + 2.0, hz + 3.4, led)                 # 方眼
        fo.slab(cx + 0.15, cx + 0.55, y0 - 0.02, y1, hz + 2.85, hz + 3.25, "#FFFFFF")
        ft.slab(cx - 0.3, cx + 1.3, y0, y1, hz + 2.4, hz + 2.85, led_d)                # 一道横线
        fh.slab(cx - 0.3, cx + 1.3, y0, y1, hz + 2.85, hz + 3.25, led)                 # ^ ^
        fh.slab(cx - 0.3, cx + 0.2, y0, y1, hz + 2.3, hz + 2.85, led)
        fh.slab(cx + 0.8, cx + 1.3, y0, y1, hz + 2.3, hz + 2.85, led)
        ff.slab(cx - 0.2, cx + 1.2, y0, y1, hz + 2.1, hz + 2.75, led)                  # 压扁的眼
        lo = cx > 0
        ff.slab(cx - 0.25 + (0.5 if lo else 0), cx + 0.75 + (0.5 if lo else 0), y0, y1, hz + 2.9, hz + 3.2, led_d)
    fo.slab(-0.9, 0.9, y0, y1, hz + 1.2, hz + 1.42, led_d)                             # 嘴：一道细线
    ft.slab(-0.7, 0.7, y0, y1, hz + 1.1, hz + 1.5, led_d)
    fh.slab(-0.9, 0.9, y0, y1, hz + 1.05, hz + 1.55, led)
    ff.slab(-0.8, 0.8, y0, y1, hz + 1.15, hz + 1.4, led)
    # 围脖（队伍色）
    if team:
        B.slab(-2.55, 2.55, -1.6, 2.6, hz - 0.85, hz + 0.02, team)
    M.pal = c
    return M
