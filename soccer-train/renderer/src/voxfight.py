# -*- coding: utf-8 -*-
"""格斗身材的体素积木（第 13 集小人精修，11-30）。只用 voxkit，不依赖 Blender。

头还是 voxkit.head() 那个 8 × 7 × 7（脸、发型、饰物和第 12 集同一套坐标，hz 往上的写法不用改），身体加高加粗：
  腿   2 × 2 粗、默认 4 高（z 0..4，x 0..2 / -2..0，y -1..1，枢轴在腿顶中心）
  躯干 4 宽 × 3 深（x -2..2，y -1..2），默认 z 4..9 → hz = 9（腿 + 躯干）
  手臂 2 × 2 粗、5 长（x 2..4 / -4..-2，y -1..1，肩到大腿），最下面 2 格是拳头，枢轴在肩关节
头身比从 7/13 降到 7/16；整体缩放由渲染器 rig.CHAR_SCALE 定（1.58：一格约 11 厘米，人连头约 1.75 米）。
新模型带 M.fighter = True，另有：
  hand_h       拳头几格高（渲染器出拳时"冒大拳头"用它从手臂里取拳头那几格）
  arm_stretch  姿势表里手臂"伸长"打几折（手臂比原来长了，1.8 倍伸长 → 1 + 0.8 × 0.7）
  leg_stretch  腿同上
"""
from voxkit import FRONT, BACK, TOP, NZ, PX, NX, EYE, hair_back

SKIN_D = "#F2B99A"      # 拳头的指缝


def fighter(M, leg_h=4):
    M.fighter = True
    M.hand_h = 2
    M.arm_stretch = 0.7
    M.leg_stretch = 0.3
    M.leg_h = leg_h
    return M


def legs(M, leg, shoe, h=4, shoe_h=1, sole=None, sock=None, sock_h=0, toe=True):
    """两条 2 × 2 的腿，鞋尖往前多一格；sock：鞋上面 sock_h 格换成袜子色。返回 (footA, footB)。"""
    out = []
    for nm, x0 in (("footA", 0), ("footB", -2)):
        P = M.part(nm, (x0 + 1.0, 0.0, h))
        P.box(x0, x0 + 2, -1, 1, 0, h, leg)
        if sock and sock_h:
            P.box(x0, x0 + 2, -1, 1, shoe_h, shoe_h + sock_h, sock)
        P.box(x0, x0 + 2, -1, 1, 0, shoe_h, shoe)
        if toe:
            P.box(x0, x0 + 2, -2, -1, 0, 1, shoe)
        if sole:
            P.slab(x0 - 0.08, x0 + 2.08, -2.08, 1.08, 0, 0.3, sole)
        out.append(P)
    return out


def arms(M, sleeve, hand=None, n=5, z_top=None, cuff=None, shoulder=None, x=2, knuckle=SKIN_D):
    """两只 2 × 2 的手臂，从肩往下 n 格，最下面 2 格是拳头（正面下排和拳面画指缝）。
    cuff：拳头上面一格换色；shoulder：最上面一格换色（披肩、斗篷罩住的肩头）。返回 (armA, armB)。"""
    hand = hand or M.skin
    z1 = M.hz if z_top is None else z_top
    M.arm_len = float(n) - 1.2
    out = []
    for nm, x0 in (("armA", x), ("armB", -x - 2)):
        P = M.part(nm, (x0 + 1.0, 0.0, z1 - 1.0))
        P.box(x0, x0 + 2, -1, 1, z1 - n, z1, sleeve)
        P.box(x0, x0 + 2, -1, 1, z1 - n, z1 - n + 2, hand)
        if cuff:
            P.box(x0, x0 + 2, -1, 1, z1 - n + 2, z1 - n + 3, cuff)
        if shoulder:
            P.box(x0, x0 + 2, -1, 1, z1 - 1, z1, shoulder)
        zf = z1 - n
        P.faces(x0, x0 + 2, -1, 0, zf, zf + 1, FRONT, knuckle)
        P.faces(x0, x0 + 2, -1, 1, zf, zf + 1, NZ, knuckle)
        out.append(P)
    return out


def hair_long(M, col, x0=-5, x1=5, z0=3, z1=None, y0=3, y1=5, wavy=False, tip=None, tip_rows=2, shade=None,
              shade_rows=0, strands=None, taper=True):
    """脑后长发：在 voxkit.hair_back 的基础上，背面每隔三列画一道深色发丝、最下面两排往里收成 V 形发梢。"""
    P = hair_back(M, col, x0, x1, z0=z0, z1=z1, y0=y0, y1=y1, wavy=wavy, tip=tip, tip_rows=tip_rows,
                  shade=shade, shade_rows=shade_rows)
    if taper:
        P.cut(x0, x0 + 1, y0, y1, z0, z0 + 2).cut(x1 - 1, x1, y0, y1, z0, z0 + 2)
        P.cut(x0 + 1, x0 + 2, y0, y1, z0, z0 + 1).cut(x1 - 2, x1 - 1, y0, y1, z0, z0 + 1)
    if strands:
        for (x, y, z) in list(P.vox):
            if y == y1 - 1 and (x - x0) % 3 == 1:
                P.face(x, y, z, BACK, strands)
    return P


def sidelocks(M, col, z0=None, z1=None, y0=-3, y1=-1, tip=None, x=3):
    """脸两侧垂下来的长鬓（把 head() 削掉的前角补回来，再往下垂过下巴）。"""
    hz = M.hz
    z0 = hz - 2 if z0 is None else z0
    z1 = hz + 5 if z1 is None else z1
    H = M.parts["head"]
    H.boxm(x, x + 1, y0, y1, z0, z1, col)
    if tip:
        H.tint(-x - 1, x + 1, y0, y1, z0, z0 + 1, tip, only=col)
    return H


def mix(a, b, w):
    a, b = a.lstrip("#"), b.lstrip("#")
    ca = [int(a[i:i + 2], 16) for i in (0, 2, 4)]
    cb = [int(b[i:i + 2], 16) for i in (0, 2, 4)]
    return "#%02X%02X%02X" % tuple(int(round(x + (y - x) * w)) for x, y in zip(ca, cb))


def face(M, eye=EYE, mouth="#C7686C", glasses=None, brow=None, lash=None):
    """四套表情（薄片，贴在脸上，同一时刻只显示一套）：
    open   大一号的眼睛：深色上睫毛 + 眼尾一点 + 虹膜 + 深一号的瞳孔 + 两点高光
    tight  被打 / 吃痛：> <，咧嘴
    happy  弯眼 + 张嘴笑
    fierce 出招：眼睛压扁、上沿平直、斜眉往鼻梁压，咬牙"""
    hz = M.hz
    y0, y1 = -3.11, -2.9
    piv = (0, 0.5, hz)
    lash = lash or EYE
    brow = brow or lash
    fo = M.part("face_open", piv, outline=False)
    ft = M.part("face_tight", piv, outline=False)
    fh = M.part("face_happy", piv, outline=False)
    ff = M.part("face_fierce", piv, outline=False)
    pupil = mix(eye, "#1A1020", 0.5)
    for cx in (-2, 1):
        a, b = cx - 0.18, cx + 1.18
        left = cx < 0                          # 左眼（-X）：眼尾在 -X 那头
        # ---- 睁眼
        fo.slab(a, b, y0, y1, hz + 0.85, hz + 2.75, eye)
        fo.slab(a + 0.3, b - 0.3, y0 - 0.01, y1, hz + 1.3, hz + 2.62, pupil)
        fo.slab(a - 0.08, b + 0.08, y0 - 0.02, y1, hz + 2.62, hz + 3.0, lash)
        if left:
            fo.slab(a - 0.3, a + 0.05, y0 - 0.02, y1, hz + 2.75, hz + 3.12, lash)
        else:
            fo.slab(b - 0.05, b + 0.3, y0 - 0.02, y1, hz + 2.75, hz + 3.12, lash)
        hx = a + 0.2 if left else b - 0.64
        fo.slab(hx, hx + 0.44, y0 - 0.04, y1, hz + 1.95, hz + 2.45, "#FFFFFF")
        hx2 = b - 0.44 if left else a + 0.22
        fo.slab(hx2, hx2 + 0.22, y0 - 0.04, y1, hz + 1.05, hz + 1.27, "#FFFFFF")
        # ---- 出招
        ff.slab(a, b, y0, y1, hz + 0.95, hz + 2.15, eye)
        ff.slab(a + 0.3, b - 0.3, y0 - 0.01, y1, hz + 1.1, hz + 2.1, pupil)
        ff.slab(a - 0.1, b + 0.1, y0 - 0.02, y1, hz + 2.1, hz + 2.45, lash)
        hx = a + 0.2 if left else b - 0.58
        ff.slab(hx, hx + 0.38, y0 - 0.04, y1, hz + 1.6, hz + 1.98, "#FFFFFF")
        w = 0.52
        for k in range(3):                     # 斜眉：三节台阶，靠鼻梁那头最低
            u0 = (a - 0.05 + k * w) if left else (b + 0.05 - (k + 1) * w)
            zz = hz + 3.3 - k * 0.24
            ff.slab(u0, u0 + w + 0.02, y0 - 0.02, y1, zz - 0.3, zz, brow)
        # ---- 被打：> <（尖朝鼻梁）
        if left:
            ft.slab(a, a + 0.7, y0, y1, hz + 2.2, hz + 2.55, lash)
            ft.slab(a + 0.5, b, y0, y1, hz + 1.72, hz + 2.07, lash)
            ft.slab(a, a + 0.7, y0, y1, hz + 1.24, hz + 1.59, lash)
        else:
            ft.slab(b - 0.7, b, y0, y1, hz + 2.2, hz + 2.55, lash)
            ft.slab(a, b - 0.5, y0, y1, hz + 1.72, hz + 2.07, lash)
            ft.slab(b - 0.7, b, y0, y1, hz + 1.24, hz + 1.59, lash)
        # ---- 开心：倒 U 弯眼
        fh.slab(a, b, y0, y1, hz + 2.2, hz + 2.58, lash)
        fh.slab(a, a + 0.38, y0, y1, hz + 1.6, hz + 2.2, lash)
        fh.slab(b - 0.38, b, y0, y1, hz + 1.6, hz + 2.2, lash)
    fo.slab(-0.4, 0.4, y0, y1, hz + 0.36, hz + 0.64, mouth)
    ft.slab(-0.55, 0.55, y0, y1, hz + 0.28, hz + 0.78, "#B4434F")
    ft.slab(-0.45, 0.45, y0 - 0.01, y1, hz + 0.52, hz + 0.7, "#FFFFFF")
    fh.slab(-0.62, 0.62, y0, y1, hz + 0.18, hz + 0.95, "#D9535F")
    fh.slab(-0.62, 0.62, y0 - 0.01, y1, hz + 0.78, hz + 0.95, "#FFFFFF")
    ff.slab(-0.62, 0.62, y0, y1, hz + 0.24, hz + 0.8, "#B4434F")
    ff.slab(-0.62, 0.62, y0 - 0.01, y1, hz + 0.42, hz + 0.64, "#FFFFFF")
    if glasses:                                # 细圆框（八角近似），四套表情都带着
        t = 0.13
        for P in (fo, ft, fh, ff):
            for cx in (-2, 1):
                a, b = cx - 0.42, cx + 1.42
                z0, z1 = hz + 0.7, hz + 3.25
                k = 0.36
                P.slab(a + k, b - k, y0 - 0.06, y1, z1 - t, z1, glasses)
                P.slab(a + k, b - k, y0 - 0.06, y1, z0, z0 + t, glasses)
                P.slab(a, a + t, y0 - 0.06, y1, z0 + k, z1 - k, glasses)
                P.slab(b - t, b, y0 - 0.06, y1, z0 + k, z1 - k, glasses)
                for (u, v) in ((a + k / 2, z1 - k / 2), (b - k / 2, z1 - k / 2), (a + k / 2, z0 + k / 2),
                               (b - k / 2, z0 + k / 2)):
                    P.slab(u - t * 0.75, u + t * 0.75, y0 - 0.06, y1, v - t * 0.75, v + t * 0.75, glasses)
            P.slab(-0.58, 0.58, y0 - 0.06, y1, hz + 2.35, hz + 2.35 + t, glasses)
    return fo, ft, fh, ff


def long_legs(M, extra, at=None):
    """腿加长 extra 格：腿上 at 那一排（默认最上面一排）复制 extra 份，别的部件（身体、头、头发、尾巴、表情）整体抬高。
    角色文件按腿高 4 写好以后最后调一下，就能单独给某个人调腿长（Fable 高挑、Sol 矮）。"""
    if extra == 0:
        return M
    for nm, P in M.parts.items():
        if nm in ("footA", "footB"):
            h = int(round(P.pivot[2]))
            a = h - 1 if at is None else at
            nv = {}
            for (x, y, z), c in P.vox.items():
                if z > a:
                    nv[(x, y, z + extra)] = c
                else:
                    nv[(x, y, z)] = c
                    if z == a:
                        for k in range(1, extra + 1):
                            nv[(x, y, z + k)] = c
            P.vox = nv
            P.paint = {((x, y, z + extra, d) if z > a else (x, y, z, d)): c for (x, y, z, d), c in P.paint.items()}
            P.slabs = [(s[0], s[1], s[2], s[3], s[4] + extra, s[5] + extra, s[6]) if s[4] > a else s for s in P.slabs]
        else:
            P.vox = {(x, y, z + extra): c for (x, y, z), c in P.vox.items()}
            P.paint = {(x, y, z + extra, d): c for (x, y, z, d), c in P.paint.items()}
            P.slabs = [(s[0], s[1], s[2], s[3], s[4] + extra, s[5] + extra, s[6]) for s in P.slabs]
        P.pivot = (P.pivot[0], P.pivot[1], P.pivot[2] + extra)
    M.hz += extra
    M.leg_h = getattr(M, "leg_h", 4) + extra
    return M
