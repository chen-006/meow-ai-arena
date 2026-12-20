# -*- coding: utf-8 -*-
"""招式动画库：(动作名, 动作进行到第几步, 上下文) → 姿势 dict。纯 Python，不依赖 Blender。

姿势字段（角度一律用度；"前" = 角色朝向，"近" = 靠镜头那一侧）：
  yaw     身体往镜头转多少（0 = 纯侧面，90 = 正对镜头）。侧视格斗默认 30 度左右，脸看得见。
  lean    整个人以脚为轴前倾（+ 往前）；spin 在画面平面里绕腰转（+ = 往后仰 / 后空翻方向）
  dx dz   相对位置轨迹的额外偏移（米；dx 沿朝向）
  sx sz   压扁拉伸（整体缩放）
  bend    上身以胯为轴前弯；tw 上身扭转（+ = 近侧肩膀往前）；broll 上身侧倾
  bdz     上身额外下沉（方块数）
  head    (低头, 转头, 歪头)
  an af   近 / 远手臂：(摆角, 外展, 伸长)。摆角 0 = 垂下，90 = 朝前平举，180 = 朝上，负数 = 往后
  ln lf   近 / 远腿：同上
  face    open / tight / happy / fierce（fierce = 出招的眼神；老造型没有就用 tight）
  flash   闪白（0～1）；glow 发力的光（特效读）；plant 是否把脚踩在地上（自动算胯的高度）
  clamp   躺倒、翻滚时按包围盒把人抬到地面以上
  hb hs   头发往后甩 / 往侧甩（会叠加速度带来的甩动）
"""
import math

BASE = dict(yaw=30.0, lean=0.0, spin=0.0, dx=0.0, dz=0.0, sx=1.0, sz=1.0, bend=0.0, tw=0.0, broll=0.0, bdz=0.0,
            head=(0.0, 0.0, 0.0), an=(8.0, 8.0, 1.0), af=(8.0, 8.0, 1.0), ln=(0.0, 3.0, 1.0), lf=(0.0, 3.0, 1.0),
            face="open", flash=0.0, glow=0.0, plant=True, clamp=False, hb=0.0, hs=0.0, ghost=0.0)
NUM = [k for k, v in BASE.items() if isinstance(v, (int, float)) and not isinstance(v, bool)]
TUP = [k for k, v in BASE.items() if isinstance(v, tuple)]


def P(base=None, **kw):
    d = dict(BASE if base is None else base)
    d.update(kw)
    return d


def lerp(a, b, w):
    out = dict(b if w >= 0.5 else a)
    for k in NUM:
        out[k] = a[k] + (b[k] - a[k]) * w
    for k in TUP:
        out[k] = tuple(x + (y - x) * w for x, y in zip(a[k], b[k]))
    return out


def ease(mode, u):
    u = max(0.0, min(1.0, u))
    if mode == "io":
        return u * u * (3 - 2 * u)
    if mode == "out":
        return 1 - (1 - u) ** 3
    if mode == "in":
        return u ** 2
    if mode == "snap":
        return 1.0 if u > 0 else 0.0
    return u


def keyed(keys, t):
    """keys: [(步, 姿势, 缓动)]，缓动指的是"从上一个关键帧到这一个"怎么走。"""
    if t <= keys[0][0]:
        return keys[0][1]
    for (t0, p0, _), (t1, p1, m) in zip(keys, keys[1:]):
        if t <= t1:
            u = (t - t0) / max(1e-6, t1 - t0)
            return lerp(p0, p1, ease(m, u))
    return keys[-1][1]


# ---------------------------------------------------------------- 基本架势
STANCE = P(yaw=32, bend=8, lean=3, an=(64, 14, 1.0), af=(50, 4, 1.0), ln=(22, 5, 1.0), lf=(-20, 5, 1.0), head=(4, 0, 0))
GUARD = P(yaw=26, bend=-2, lean=-3, an=(112, -34, 0.95), af=(124, -28, 0.95), ln=(30, 5, 1.0), lf=(-28, 5, 1.0),
          head=(12, 0, 0), face="tight", sz=0.97)
CROUCH = P(STANCE, ln=(48, 6, 1.0), lf=(-44, 6, 1.0), sz=0.88, sx=1.06, bend=14, an=(-20, 22, 1.0), af=(-14, 18, 1.0))
LAND = P(CROUCH, sz=0.8, sx=1.14, an=(40, 40, 1.0), af=(30, 36, 1.0), face="tight")
RISE = P(yaw=28, plant=False, an=(150, 34, 1.0), af=(128, 30, 1.0), ln=(40, 6, 1.0), lf=(-18, 6, 1.0), sz=1.1, sx=0.95,
         head=(-8, 0, 0))
FALLP = P(yaw=30, plant=False, an=(120, 48, 1.0), af=(104, 44, 1.0), ln=(12, 8, 1.0), lf=(-22, 8, 1.0), head=(6, 0, 0),
          hb=-0.5)
HITP = P(yaw=50, lean=-16, bend=-14, spin=6, head=(-22, 0, 8), an=(40, 44, 1.0), af=(28, 48, 1.0), ln=(14, 6, 1.0),
         lf=(-26, 6, 1.0), face="tight", sx=0.95, sz=1.04)
LIE = P(yaw=40, spin=90, plant=False, clamp=True, an=(150, 52, 1.0), af=(168, 34, 1.0), ln=(24, 10, 1.0),
        lf=(-6, 10, 1.0), face="tight", head=(-10, 0, 0))


def _air(ctx):
    return RISE if ctx.get("vz", 0.0) > 0.02 else FALLP


def _breath(p, t, amp=1.0):
    q = dict(p)
    s = math.sin(2 * math.pi * t / 34.0)
    q["bdz"] = p["bdz"] - 0.18 * amp * (0.5 + 0.5 * s)
    a = p["an"]
    q["an"] = (a[0] + 4 * amp * s, a[1], a[2])
    q["hb"] = p["hb"] + 0.05 * amp * s
    return q


def run_pose(t):
    ph = 2 * math.pi * t / 12.0
    s, c = math.sin(ph), math.cos(ph)
    return P(yaw=22, lean=16, bend=8, ln=(44 * s, 5, 1.0), lf=(-44 * s, 5, 1.0), an=(25 - 55 * s, 14, 1.0),
             af=(25 + 55 * s, 12, 1.0), dz=0.075 * abs(c), head=(-4, 0, 0), sz=1.0 + 0.04 * math.cos(2 * ph),
             hb=0.35, tw=-12 * s)


# ---------------------------------------------------------------- 招式表：(关键帧列表, 是否从上一个动作过渡几步)
def _moves():
    M = {}
    jab_w = P(STANCE, tw=-12, an=(62, 6, 0.9), bend=4)
    jab_h = P(STANCE, yaw=28, tw=30, lean=14, bend=10, an=(80, 4, 1.8), af=(36, 8, 1.0), face="fierce", sx=1.04, dx=0.06)
    M["l1"] = ([(0, STANCE, "io"), (2, jab_w, "io"), (3, jab_h, "out"), (5, P(jab_h, an=(92, -4, 1.5)), "lin"),
                (9, STANCE, "io")], 1)
    cr_w = P(STANCE, tw=14, af=(50, 4, 0.9), an=(84, 16, 1.0), bend=4)
    cr_h = P(STANCE, yaw=30, tw=-38, lean=16, bend=10, af=(82, -14, 1.85), an=(30, 14, 1.0), face="fierce", sx=1.05, dx=0.08)
    M["l2"] = ([(0, STANCE, "io"), (2, cr_w, "io"), (3, cr_h, "out"), (5, P(cr_h, af=(95, -8, 1.55)), "lin"),
                (9, STANCE, "io")], 1)
    k_ch = P(STANCE, plant=False, ln=(78, 0, 1.0), lf=(-12, 4, 1.0), lean=-6, an=(40, 34, 1.0), af=(62, 24, 1.0), sz=0.95)
    k_hit = P(STANCE, plant=False, yaw=18, ln=(96, -4, 1.85), lf=(-28, 4, 1.0), lean=-14, spin=6, bend=-6,
              an=(14, 52, 1.0), af=(-24, 42, 1.0), face="fierce", hb=0.5)
    M["l3"] = ([(0, STANCE, "io"), (3, k_ch, "io"), (4, k_hit, "out"), (6, P(k_hit, ln=(92, -4, 1.6)), "lin"),
                (9, P(LAND, sz=0.88), "io"), (13, STANCE, "io")], 1)
    up_w = P(CROUCH, an=(-34, 22, 1.0), af=(24, 10, 1.0), lean=22, bend=16, sz=0.84, tw=-26, face="fierce")
    up_h = P(STANCE, plant=False, yaw=22, an=(150, -16, 1.75), af=(-24, 26, 1.0), lean=-12, bend=-12, sz=1.16, sx=0.92,
             tw=32, ln=(30, 4, 1.0), lf=(-30, 4, 1.0), face="fierce", head=(-18, 0, 0))
    M["launcher"] = ([(0, STANCE, "io"), (3, up_w, "io"), (4, up_h, "out"), (8, P(up_h, an=(162, -10, 1.45), sz=1.06), "io"),
                      (12, P(LAND, sz=0.9), "io")], 1)
    ad_w = P(RISE, an=(205, 26, 1.0), af=(196, 26, 1.0), spin=24, ln=(72, 4, 1.0), lf=(40, 4, 1.0), sz=1.05, face="tight",
             head=(-14, 0, 0))
    ad_h = P(FALLP, an=(58, -8, 1.75), af=(48, -4, 1.65), spin=-42, ln=(24, 4, 1.0), lf=(-24, 4, 1.0), sz=0.95,
             face="fierce", hb=-0.6, head=(20, 0, 0))
    M["air_down"] = ([(0, RISE, "io"), (2, ad_w, "io"), (3, ad_h, "out"), (7, P(ad_h, spin=-26), "io"),
                      (12, P(FALLP, spin=0), "io")], 2)
    gr_r = P(STANCE, an=(90, -12, 1.5), af=(86, -10, 1.5), lean=20, bend=10, face="fierce", yaw=24)
    gr_l = P(STANCE, an=(152, 12, 1.25), af=(146, 12, 1.25), lean=-16, bend=-12, tw=18, sz=1.06, face="tight", yaw=34,
             ln=(30, 6, 1.0), lf=(-30, 6, 1.0))
    gr_t = P(STANCE, an=(112, -6, 1.65), af=(104, 0, 1.6), lean=22, bend=14, tw=32, face="fierce", yaw=22, sx=1.05,
             ln=(36, 6, 1.0), lf=(-34, 6, 1.0))
    M["throw"] = ([(0, STANCE, "io"), (3, gr_r, "out"), (5, P(gr_r, an=(96, -12, 1.35), af=(92, -10, 1.35)), "io"),
                   (9, gr_l, "io"), (11, gr_t, "out"), (14, P(gr_t, an=(100, -6, 1.4)), "io"), (18, STANCE, "io")], 1)
    ki_g = P(STANCE, an=(-36, 34, 0.9), af=(-30, 26, 0.9), tw=-36, lean=-5, bend=-8, ln=(32, 6, 1.0), lf=(-32, 6, 1.0),
             face="fierce", glow=1.0, yaw=26)
    ki_f = P(STANCE, an=(92, -12, 1.65), af=(88, -6, 1.6), tw=16, lean=16, bend=10, ln=(36, 6, 1.0), lf=(-36, 6, 1.0),
             face="fierce", yaw=20, sx=1.04, hb=0.4)
    M["ki"] = ([(0, STANCE, "io"), (5, ki_g, "io"), (6, ki_f, "out"), (12, P(ki_f, an=(90, -12, 1.4), af=(86, -6, 1.4)), "lin"),
                (20, STANCE, "io")], 2)
    sc = P(STANCE, an=(-24, 44, 0.95), af=(-22, 40, 0.95), tw=-30, lean=-4, bend=-6, ln=(40, 8, 1.0), lf=(-38, 8, 1.0),
           face="fierce", glow=1.0, yaw=34, hb=0.5, sz=0.95)
    sf = P(STANCE, an=(90, -10, 1.75), af=(90, -8, 1.75), tw=10, lean=10, bend=6, ln=(42, 8, 1.0), lf=(-42, 8, 1.0),
           face="fierce", glow=1.0, yaw=24, hb=0.9, sx=1.04)
    M["super_charge"] = ([(0, STANCE, "io"), (5, sc, "io"), (13, P(sc, sz=0.92), "lin")], 2)
    M["super_fire"] = ([(0, sc, "io"), (1, sf, "out"), (28, P(sf, an=(88, -10, 1.6), af=(88, -8, 1.6)), "lin"),
                        (32, STANCE, "io")], 0)
    M["guard_hit"] = ([(0, P(GUARD, lean=-12, bend=-10, sx=0.95, hb=0.4, dx=-0.04), "snap"), (3, P(GUARD, lean=-8), "io"),
                       (7, GUARD, "io")], 0)
    M["hit"] = ([(0, P(HITP, flash=0.0), "snap"), (2, P(HITP, flash=0.0, lean=-20), "io"),
                 (5, P(HITP, lean=-12, spin=4), "io"), (10, P(STANCE, face="tight"), "io")], 0)
    M["land"] = ([(0, LAND, "snap"), (4, P(CROUCH, sz=0.94), "io"), (6, STANCE, "io")], 0)
    M["tele_out"] = ([(0, STANCE, "io"), (3, P(CROUCH, an=(-56, 26, 1.0), af=(-56, 26, 1.0), lean=26, glow=1.0,
                                              sz=0.86, face="tight"), "io"), (4, P(CROUCH, glow=1.0, sz=0.7, sx=0.8), "in")], 1)
    M["tele_in"] = ([(0, P(STANCE, sz=1.2, sx=0.82, glow=1.0, an=(-50, 20, 1.0), af=(-50, 20, 1.0)), "snap"),
                     (1, P(CROUCH, glow=0.4), "io")], 0)
    M["sub_out"] = ([(0, P(HITP, flash=0.4), "snap"), (2, P(HITP, flash=0.0), "io")], 0)
    M["sub_in"] = ([(0, P(CROUCH, sz=0.78, sx=1.12, face="tight", an=(-40, 30, 1.0), af=(-40, 30, 1.0)), "snap"),
                    (3, P(CROUCH, sz=0.92), "io"), (6, P(STANCE, face="tight"), "io")], 0)
    M["win"] = ([(0, STANCE, "io"), (4, P(STANCE, yaw=55, dz=0.18, plant=False, an=(-138, 14, 1.4), af=(124, 12, 1.3),
                                          face="happy", sz=1.08, ln=(30, 4, 1.0), lf=(-10, 4, 1.0)), "out"),
                 (8, P(STANCE, yaw=58, an=(-142, 12, 1.45), af=(130, 10, 1.35), face="happy", sz=0.95, lean=0), "in"),
                 (12, P(STANCE, yaw=58, an=(-140, 12, 1.42), af=(128, 10, 1.32), face="happy", lean=-2), "io")], 2)
    return M


MOVES = _moves()



# ================================================================ 第三轮（11-30）：按 招式数据.json 的帧排的招式库
# 每招六个姿势：B 架势 → A1 收势（前 40% 起手，快）→ A2 蓄满（起手最后一帧，压缩、往后拉）
#   → Hs 爆发（第一个判定帧 f = s+1，也就是 t = s：拉伸、前冲、拳尖正好到判定框最远处）→ H → H2（判定期间保持出招）
#   → F 收势（收招前 30%：跟随、停住）→ B（剩下的收招帧回架势）。
# reach：出招时哪只手 / 脚打出去、要伸到多远（米，从身体中线量）。rig 会把那只手 / 脚的长度调到尖端正好在那里，
#   每个角色手脚长短不一样也对得上引擎的判定框（数值来自 招式数据.json 的判定框 x1）。
try:
    import hitbox13 as _HB
    _MVD = _HB.data()["moves"]
except Exception:          # 没有招式数据时按默认值
    _MVD = {}


def _x1(name, dflt):
    try:
        return _MVD[name]["hitboxes"][0]["x1"] / 1000.0
    except Exception:
        return dflt


ST2 = P(yaw=32, bend=10, lean=4, sz=0.98, sx=1.01, an=(72, 16, 1.0), af=(58, 6, 1.0), ln=(26, 5, 1.0), lf=(-24, 5, 1.0),
        head=(6, 0, 0))
AIRB = P(yaw=30, plant=False, an=(110, 40, 1.0), af=(96, 36, 1.0), ln=(30, 8, 1.0), lf=(-20, 8, 1.0), head=(4, 0, 0))


def _strike3(t, ph, S):
    s, a, r = ph
    s = max(1, int(s))
    a = max(1, min(int(a), 14))
    r = max(1, int(r))
    B, A1, A2, H, H2, F = S["B"], S["A1"], S["A2"], S["H"], S["H2"], S["F"]
    rc = S.get("reach")
    w_reach = 0.0
    if t < s:
        g = max(0.6, s * 0.4)
        if s <= 1:
            p = lerp(B, A2, ease("out", t))
        elif t < g:
            p = lerp(B, A1, ease("out", t / g))
        else:
            p = lerp(A1, A2, ease("io", (t - g) / max(0.4, (s - 1) - g)))
        ghost = 0.0
    elif t < s + a:
        v = t - s
        Hs = P(H, sx=H["sx"] * (1 + S.get("smear", 0.07)), sz=H["sz"] * (1 - S.get("smear", 0.07) * 0.5),
               lean=H["lean"] + 4, dx=H["dx"] + 0.04)
        if v < 1.0:
            p = lerp(Hs, H, ease("out", v))
        else:
            p = lerp(H, H2, ease("io", (v - 1) / max(1.0, a - 1)))
        w_reach = 1.0
        ghost = S.get("ghost", 0.0) if v < 2 else 0.0
    else:
        w = (t - s - a) / float(r)
        if w < 0.3:
            u = ease("out", w / 0.3)
            p = lerp(H2, F, u)
            w_reach = 1.0 - u
        else:
            p = lerp(F, B, ease("io", (w - 0.3) / 0.7))
        ghost = 0.0
    p = dict(p)
    p["ghost"] = ghost
    if rc and w_reach > 0.01:
        p["reach"] = (rc[0], rc[1], w_reach)
    return p


def _eng_moves():
    E = {}
    fz = "fierce"
    # ---------------- 轻 1：前手刺拳（快、收得也快）
    A1 = P(ST2, tw=-16, an=(64, 10, 0.88), lean=-2, sz=0.97, face=fz)
    A2 = P(ST2, tw=-28, an=(56, 8, 0.8), af=(62, 6, 0.95), lean=-8, bend=4, sz=0.94, sx=1.04, dx=-0.05, face=fz, hb=-0.2)
    H = P(ST2, yaw=28, tw=36, lean=10, bend=6, an=(90, 2, 1.8), af=(44, 12, 1.0), ln=(40, 5, 1.0), lf=(-40, 5, 1.0),
          dx=0.1, sx=1.05, sz=0.95, face=fz, hb=0.35, head=(-2, 0, 0))
    E["l1"] = dict(B=ST2, A1=A1, A2=A2, H=H, H2=P(H, an=(88, 2, 1.75), lean=9), F=P(ST2, tw=12, an=(82, 6, 1.25), lean=8, dx=0.07),
                   reach=("an", _x1("L1", 0.95)))
    # ---------------- 轻 2：后手直拳（扭身更大、步子更大）
    A1 = P(ST2, tw=20, af=(44, 8, 0.9), an=(80, 18, 1.0), lean=-4, sz=0.96, face=fz)
    A2 = P(ST2, tw=34, af=(28, 10, 0.82), an=(86, 20, 1.0), lean=-10, bend=2, sz=0.93, sx=1.05, dx=-0.06, face=fz)
    H = P(ST2, yaw=30, tw=-50, lean=12, bend=6, af=(92, -14, 1.85), an=(30, 22, 1.0), ln=(46, 5, 1.0), lf=(-46, 5, 1.0),
          dx=0.14, sx=1.06, sz=0.94, face=fz, hb=0.45, head=(-2, 0, 0))
    E["l2"] = dict(B=ST2, A1=A1, A2=A2, H=H, H2=P(H, af=(90, -14, 1.8), lean=10), F=P(ST2, tw=-18, af=(80, -8, 1.25), lean=10, dx=0.1),
                   reach=("af", _x1("L2", 1.0)))
    # ---------------- 轻 3：高位回旋踢（提膝 → 踢到头高，身体后仰、扭腰）
    A1 = P(ST2, ln=(70, 2, 1.0), lf=(-8, 4, 1.0), lean=-6, tw=-24, an=(52, 36, 1.0), af=(66, 28, 1.0), sz=0.96, face=fz)
    A2 = P(ST2, ln=(104, 0, 0.95), lf=(-4, 4, 1.0), lean=-12, tw=-38, spin=-6, an=(46, 50, 1.0), af=(76, 34, 1.0), sz=0.94,
           sx=1.03, face=fz, hb=-0.3)
    H = P(ST2, yaw=20, ln=(116, -4, 1.9), lf=(-12, 4, 1.0), lean=-26, spin=16, bend=-12, tw=30, an=(18, 62, 1.0),
          af=(-34, 52, 1.0), dx=0.16, face=fz, hb=0.8, head=(-6, 0, 0))
    E["l3"] = dict(B=ST2, A1=A1, A2=A2, H=H, H2=P(H, ln=(110, -4, 1.85), spin=13),
                   F=P(ST2, ln=(64, 4, 1.0), lean=-6, spin=4, sz=0.93, sx=1.04, tw=10), reach=("ln", _x1("L3", 1.1)), smear=0.05)
    # ---------------- 重攻击：整个人往后拧、拳头发光 → 冲步双拳轰出去
    A1 = P(ST2, tw=-32, lean=-8, an=(24, 30, 0.9), af=(32, 20, 0.9), sz=0.95, dx=-0.06, face=fz)
    A2 = P(ST2, yaw=36, tw=-58, lean=-20, bend=-12, an=(-74, 30, 1.0), af=(-52, 26, 1.0), ln=(46, 6, 1.0), lf=(-44, 6, 1.0),
           sz=0.85, sx=1.09, dx=-0.18, glow=0.9, head=(-8, 0, 0), face=fz, hb=-0.4)
    H = P(ST2, yaw=24, tw=48, lean=14, bend=4, an=(94, -6, 1.9), af=(88, 2, 1.7), ln=(62, 6, 1.0), lf=(-58, 6, 1.0), dx=0.2,
          sx=1.1, sz=0.9, hb=1.0, glow=0.35, face=fz, head=(-4, 0, 0))
    E["heavy"] = dict(B=ST2, A1=A1, A2=A2, H=H, H2=P(H, lean=12, an=(92, -6, 1.85), glow=0.0),
                      F=P(ST2, tw=22, lean=14, bend=10, an=(82, 0, 1.25), af=(72, 4, 1.15), dx=0.2, sz=0.95),
                      reach=("an", _x1("HEAVY", 1.3)), smear=0.1)
    # ---------------- 挑飞：蹲到底 → 整个人往上弹的上勾拳
    A1 = P(CROUCH, sz=0.86, an=(-20, 22, 1.0), af=(46, 12, 1.0), lean=16, bend=14, tw=-20, face=fz)
    A2 = P(CROUCH, sz=0.76, sx=1.13, an=(-46, 24, 1.0), af=(40, 14, 1.0), lean=28, bend=22, tw=-36, ln=(58, 6, 1.0),
           lf=(-50, 6, 1.0), face=fz, hb=0.3)
    H = P(ST2, plant=False, dz=0.24, yaw=24, an=(146, -12, 1.8), af=(-30, 30, 1.0), lean=-6, bend=-14, sz=1.18, sx=0.9, tw=38,
          ln=(16, 4, 1.0), lf=(-42, 4, 1.0), head=(-22, 0, 0), hb=-0.5, face=fz)
    E["launcher"] = dict(B=ST2, A1=A1, A2=A2, H=H, H2=P(H, dz=0.3, an=(158, -10, 1.7), sz=1.12),
                         F=P(ST2, an=(124, 0, 1.15), lean=-4, sz=1.0, tw=16), reach=("an", 0.78), smear=0.0)
    # ---------------- 空中轻：飞踢
    A1 = P(AIRB, ln=(70, 6, 1.0), lf=(46, 6, 1.0), spin=-10, sz=0.95, face=fz)
    A2 = P(AIRB, ln=(84, 6, 0.95), lf=(52, 6, 1.0), spin=-18, sz=0.92, tw=-20, an=(70, 42, 1.0), af=(100, 30, 1.0), face=fz)
    H = P(AIRB, ln=(92, 0, 1.9), lf=(-32, 6, 1.0), spin=10, an=(22, 52, 1.0), af=(-22, 42, 1.0), dx=0.1, lean=-10, hb=0.5,
          face=fz, sx=1.04)
    E["air_kick"] = dict(B=AIRB, A1=A1, A2=A2, H=H, H2=P(H, ln=(90, 0, 1.85)), F=P(AIRB, ln=(60, 4, 1.0), spin=2),
                         reach=("ln", _x1("AIRL", 0.9)))
    # ---------------- 空中重：翻身脚跟下劈
    A1 = P(AIRB, spin=20, ln=(120, 4, 1.0), lf=(40, 4, 1.0), an=(180, 26, 1.0), af=(170, 26, 1.0), sz=1.04, face=fz)
    A2 = P(AIRB, spin=38, ln=(158, 4, 1.0), lf=(36, 4, 1.0), an=(206, 26, 1.0), af=(196, 26, 1.0), sz=1.08, sx=0.95, face=fz,
           head=(-14, 0, 0))
    H = P(AIRB, spin=-44, ln=(70, 0, 1.9), lf=(-50, 4, 1.0), an=(30, 54, 1.0), af=(-10, 40, 1.0), dx=0.08, face=fz, hb=-0.8,
          head=(20, 0, 0), sz=1.06, sx=0.95)
    E["air_heavy"] = dict(B=AIRB, A1=A1, A2=A2, H=H, H2=P(H, spin=-36, ln=(66, 0, 1.85)), F=P(AIRB, spin=-8),
                          reach=("ln", _x1("AIRH", 1.1)), smear=0.05)
    # ---------------- 下砸：空中蜷起来蓄力 → 双拳朝下前方砸下去（一直到落地）
    A1 = P(AIRB, an=(180, 14, 1.1), af=(172, 12, 1.1), ln=(70, 6, 1.0), lf=(60, 6, 1.0), spin=-10, sz=0.95, face=fz)
    A2 = P(AIRB, an=(206, 14, 1.2), af=(198, 12, 1.2), ln=(96, 6, 1.0), lf=(84, 6, 1.0), spin=-24, sz=0.88, sx=1.08, face=fz,
           head=(-12, 0, 0))
    H = P(AIRB, an=(40, -10, 1.6), af=(34, -8, 1.6), spin=-58, ln=(10, 4, 1.0), lf=(-24, 4, 1.0), sz=1.16, sx=0.88, hb=-1.0,
          head=(26, 0, 0), face=fz)
    E["slam"] = dict(B=AIRB, A1=A1, A2=A2, H=H, H2=H, F=H, reach=("an", 0.62), smear=0.0)
    # ---------------- 投：双手前扑抓
    A1 = P(ST2, an=(62, -4, 0.95), af=(56, -2, 0.95), lean=-6, tw=-14, sz=0.95, face=fz)
    A2 = P(ST2, an=(50, 10, 0.9), af=(44, 10, 0.9), lean=-10, tw=-20, sz=0.92, sx=1.04, dx=-0.04, face=fz)
    # 第四轮：抓取那一下是大步前扑（前腿弓、后腿蹬直、身子压低、两手张开往前抓），一眼看得出"抓"
    H = P(ST2, an=(102, -26, 1.75), af=(96, -4, 1.75), lean=30, bend=20, dx=0.24, yaw=18, face=fz, sx=1.1, sz=0.9,
          ln=(58, 6, 1.15), lf=(-50, 6, 1.12), hb=0.7, head=(-6, 0, 0))
    E["throw"] = dict(B=ST2, A1=A1, A2=A2, H=H, H2=H,
                      F=P(ST2, an=(70, -6, 1.1), af=(64, -4, 1.1), lean=18, bend=12, dx=0.1, face="tight", head=(10, 0, 0)),
                      reach=("an", max(0.5, _x1("THROW", 1.1) - 0.35)), smear=0.03)
    # ---------------- 技能：气功波（双掌收到腰间蓄力 → 推出）
    A1 = P(ST2, an=(-10, 30, 0.95), af=(-6, 24, 0.95), tw=-24, lean=-4, face=fz, glow=0.4)
    A2 = P(ST2, an=(-42, 36, 0.9), af=(-34, 28, 0.9), tw=-46, lean=-12, bend=-10, ln=(38, 6, 1.0), lf=(-38, 6, 1.0), face=fz,
           glow=1.0, dx=-0.1, sz=0.9, sx=1.06, hb=-0.3)
    H = P(ST2, an=(92, -12, 1.7), af=(88, -6, 1.65), tw=18, lean=22, bend=10, ln=(42, 6, 1.0), lf=(-42, 6, 1.0), face=fz, yaw=20,
          sx=1.06, hb=0.6, glow=0.7, dx=0.12)
    E["ki"] = dict(B=ST2, A1=A1, A2=A2, H=H, H2=P(H, glow=0.2), F=P(ST2, an=(86, -10, 1.3), af=(82, -6, 1.3), lean=12, dx=0.06),
                   reach=("an", 0.62))
    # ---------------- 突进斩：压低、手刀往后 → 整个人冲出去手刀前伸
    A1 = P(CROUCH, an=(-40, 26, 1.0), af=(40, 10, 1.0), tw=-24, lean=22, bend=14, sz=0.88, face=fz, glow=0.4)
    A2 = P(CROUCH, an=(-74, 30, 1.1), af=(44, 10, 1.0), tw=-40, lean=32, bend=22, sz=0.8, sx=1.1, face=fz, glow=0.9, yaw=24,
           hb=0.4)
    H = P(ST2, yaw=18, an=(100, -8, 1.9), af=(-56, 20, 1.0), tw=38, lean=36, bend=16, ln=(56, 4, 1.0), lf=(-64, 4, 1.0), sx=1.1,
          sz=0.92, face=fz, hb=1.1, dz=0.04, plant=False)
    E["rush"] = dict(B=ST2, A1=A1, A2=A2, H=H, H2=H, F=P(ST2, an=(108, -8, 1.3), lean=14, sz=0.95, tw=20),
                     reach=("an", _x1("RUSH", 0.9)), ghost=1.0)
    # ---------------- 锁链：抡手 → 甩出去 → 往回拽
    A1 = P(ST2, an=(-30, 40, 1.0), af=(36, 10, 1.0), tw=-24, lean=-6, face=fz)
    A2 = P(ST2, an=(-80, 40, 1.0), af=(30, 10, 1.0), tw=-44, lean=-12, bend=-6, face=fz, glow=0.5, sz=0.94, sx=1.04)
    H = P(ST2, an=(96, -6, 1.85), af=(20, 12, 1.0), tw=36, lean=20, bend=10, face=fz, yaw=22, dx=0.12)
    E["chain_throw"] = dict(B=ST2, A1=A1, A2=A2, H=H, H2=P(H, an=(94, -6, 1.8)),
                            F=P(ST2, an=(40, 10, 1.1), af=(10, 10, 1.0), tw=-22, lean=-18, bend=-8, face=fz), reach=("an", 0.62))
    # ---------------- 地雷：蹲下、一掌按在身前地上
    A1 = P(CROUCH, an=(40, 20, 1.0), af=(20, 16, 1.0), lean=12, bend=18, sz=0.86, face=fz)
    A2 = P(CROUCH, an=(110, 20, 1.0), af=(30, 16, 1.0), lean=18, bend=24, sz=0.8, face=fz, glow=0.5)
    H = P(CROUCH, an=(24, 8, 1.6), af=(8, 12, 1.1), lean=26, bend=36, sz=0.72, sx=1.12, face=fz, glow=0.7)
    E["mine_place"] = dict(B=ST2, A1=A1, A2=A2, H=H, H2=H, F=P(CROUCH, sz=0.86), reach=None)
    # ---------------- 地雷大招：跃起 → 一拳砸地
    A1 = P(CROUCH, sz=0.8, an=(-30, 24, 1.0), af=(-24, 20, 1.0), glow=1.0, face=fz)
    A2 = P(ST2, plant=False, an=(196, 20, 1.2), af=(188, 18, 1.2), lean=-10, sz=1.12, sx=0.9, dz=0.45, face=fz, glow=1.0,
           head=(-14, 0, 0))
    H = P(CROUCH, an=(0, 14, 1.7), af=(6, 12, 1.6), lean=30, bend=36, sz=0.72, sx=1.18, face=fz, glow=1.0, hb=-0.8)
    E["mine_slam"] = dict(B=ST2, A1=A1, A2=A2, H=H, H2=H, F=P(CROUCH, sz=0.82, glow=0.3), reach=None, smear=0.0)
    return E


ENG = _eng_moves()
COUNTER_ST = P(ST2, yaw=36, an=(96, -4, 1.3), af=(36, 30, 1.0), tw=-24, lean=-6, bend=-4, ln=(42, 6, 1.0),
               lf=(-40, 6, 1.0), sz=0.9, face="fierce", glow=0.35, head=(8, 0, 0))
CTR_HIT = P(ST2, yaw=24, an=(94, -8, 1.95), af=(-30, 30, 1.0), tw=46, lean=30, bend=14, ln=(52, 6, 1.0), lf=(-54, 6, 1.0),
            sx=1.1, face="fierce", dx=0.2, hb=0.9)
SLASH_A = P(ST2, plant=False, yaw=22, an=(150, -10, 1.9), af=(-40, 30, 1.0), tw=40, lean=22, spin=-10, ln=(40, 6, 1.0),
            lf=(-40, 6, 1.0), face="fierce", hb=0.9, sx=1.08)
SLASH_B = P(ST2, plant=False, yaw=26, an=(30, -10, 1.9), af=(-30, 30, 1.0), tw=-30, lean=30, spin=10, ln=(60, 6, 1.0),
            lf=(-30, 6, 1.0), face="fierce", hb=0.9, sx=1.08)
CHARGE = P(ST2, yaw=40, an=(-30, 46, 1.0), af=(-26, 42, 1.0), tw=-10, lean=-8, bend=-12, ln=(46, 10, 1.0), lf=(-44, 10, 1.0),
           face="fierce", glow=1.0, hb=0.6, sz=0.9, sx=1.06, head=(-16, 0, 0))
HIT_L = P(HITP, lean=-24, bend=-18, spin=8, head=(-26, 0, 10), an=(46, 48, 1.0), af=(30, 52, 1.0), sx=0.94, sz=1.04)
HIT_H = P(HITP, yaw=54, lean=-34, bend=-26, spin=18, head=(-34, 0, 14), an=(80, 64, 1.0), af=(58, 66, 1.0), ln=(30, 8, 1.0),
          lf=(-34, 8, 1.0), sx=0.9, sz=1.08, hb=-0.7)
ENG_ACTS = set(ENG) | {"counter_stance", "counter_strike", "xblink", "xrush", "xchain", "hit", "locked", "pulled", "dizzy",
                       "jumpsq", "backstep", "throwing", "ko_air", "super_charge", "super_fire", "launched", "knock", "land",
                       "guard_hit", "thrown", "down", "getup", "idle", "run", "dash", "jump", "jump2", "fall", "guard", "sub_in",
                       "win", "tele_out", "tele_in", "hidden", "ko",
                       "win_cheer", "win_fist", "win_bow", "win_back", "win_sheathe", "win_chain", "kneel"}   # 12-16 美化


def engine_pose(act, t, ctx):
    ph = ctx.get("ph") or (4, 2, 8)
    dur = ctx.get("dur", 0) or 0
    if act in ENG:
        S = ENG[act]
        if act in ("air_kick", "air_heavy", "slam"):
            S = dict(S, B=_air(ctx))
        if act == "slam" and t >= ph[0]:
            p = dict(lerp(P(S["H"], sz=1.24, sx=0.84), S["H"], ease("out", min(1.0, (t - ph[0]) / 2.0))))
            p["reach"] = (S["reach"][0], S["reach"][1], 1.0)
            p["ghost"] = 0.0
            return p
        return _strike3(t, ph, S)
    if act == "counter_stance":
        q = _breath(COUNTER_ST, t, 0.3)
        if t < 3:
            q = lerp(ST2, q, ease("out", t / 3.0))
        q = dict(q)
        q["dx"] += 0.012 * math.sin(t * 1.7)
        return q
    if act == "counter_strike":
        k = [(0, P(COUNTER_ST, dx=-0.25, sz=0.86, flash=0.5), "snap"), (2, P(CTR_HIT, sx=1.18, sz=0.9), "out"),
             (4, CTR_HIT, "out"), (max(8, dur * 0.6), P(CTR_HIT, lean=12), "io"), (max(12, dur), ST2, "io")]
        p = dict(keyed(k, t))
        p["ghost"] = 0.0
        return p
    if act == "xblink":
        g = 4.0
        u = (t % g) / g
        A, B2 = (SLASH_A, SLASH_B) if int(t // g) % 2 == 0 else (SLASH_B, SLASH_A)
        p = dict(lerp(A, B2, ease("out", u)))
        p["ghost"] = 1.0 if u < 0.5 else 0.0
        return p
    if act == "xrush":
        u = (t % 5.0) / 5.0
        p = dict(lerp(ENG["rush"]["H"], SLASH_A, ease("out", u)))
        p["ghost"] = 1.0 if u < 0.4 else 0.0
        return p
    if act == "xchain":
        u = (t % 5.0) / 5.0
        a = ENG["l1"]["H"] if int(t // 5) % 2 == 0 else ENG["l2"]["H"]
        p = dict(lerp(a, ST2, ease("in", u) * 0.6))
        p["ghost"] = 0.0
        return p
    if act == "super_charge":
        # 大招起手（全身无敌、切立绘）：往下一沉蓄力，光从脚下冒起来
        k = [(0, ST2, "io"), (3, P(CHARGE, sz=0.84, sx=1.1), "out"), (6, CHARGE, "io"), (max(8, ph[0]), P(CHARGE, sz=0.94), "io")]
        p = dict(keyed(k, t))
        p["dx"] += 0.014 * math.sin(t * 2.9)
        return p
    if act == "super_fire":
        S = ENG["ki"]
        H = P(S["H"], an=(90, -10, 1.75), af=(90, -8, 1.75), glow=1.0, hb=0.9)
        k = [(0, P(H, sx=1.1, sz=0.92, dx=0.18), "snap"), (2, H, "out"), (max(4, ph[1] - 2), P(H, an=(88, -10, 1.6)), "lin"),
             (ph[1] + 4, ST2, "io")]
        p = dict(keyed(k, t - ph[0]) if t >= ph[0] else CHARGE)
        p["dx"] = p["dx"] - 0.03 * math.sin(t * 3.7) * (1 if t - ph[0] < ph[1] else 0)
        p["reach"] = ("an", 0.55, 1.0 if ph[0] <= t < ph[0] + ph[1] else 0.0)
        return p
    return react_pose(act, t, ctx)


def run_pose3(t):
    """跑：14 帧两步，身体前倾、手臂大摆、落地压一下、头发往后飘。"""
    ph = 2 * math.pi * t / 14.0
    s, c = math.sin(ph), math.cos(ph)
    bounce = abs(math.sin(ph))
    return P(yaw=24, lean=20, bend=10, ln=(52 * s, 5, 1.0), lf=(-52 * s, 5, 1.0), an=(30 - 70 * s, 16, 1.0),
             af=(30 + 70 * s, 12, 1.0), dz=0.07 * bounce, head=(-6, 0, 0), sz=0.96 + 0.06 * bounce, sx=1.03 - 0.03 * bounce,
             hb=0.5, tw=-14 * s, face="open")


def idle_pose3(t):
    """待机：12 帧一下的小弹跳（格斗游戏的待机节奏）+ 慢呼吸，手跟着上下。"""
    b = 0.5 + 0.5 * math.cos(2 * math.pi * t / 24.0)
    s = math.sin(2 * math.pi * t / 48.0)
    q = P(ST2, sz=0.96 + 0.035 * b, sx=1.02 - 0.015 * b, bdz=-0.25 * (1 - b), an=(72 + 6 * b, 16, 1.0), af=(58 + 5 * b, 6, 1.0),
          head=(6 - 3 * b, 0, 0), hb=0.04 * s, ln=(26 + 4 * (1 - b), 5, 1.0), lf=(-24 - 4 * (1 - b), 5, 1.0))
    return q


def react_pose(act, t, ctx):
    dur = ctx.get("dur", 0) or 10
    vz = ctx.get("vz", 0.0)
    if act == "idle":
        return idle_pose3(t)
    if act == "run":
        return run_pose3(t)
    if act == "guard":
        q = P(GUARD, sz=0.95, sx=1.03, bend=4, an=(116, -36, 0.95), af=(128, -30, 0.95), ln=(34, 5, 1.0), lf=(-32, 5, 1.0))
        return _breath(q, t, 0.3)
    if act == "guard_hit":
        G = P(GUARD, sz=0.95, sx=1.03, bend=4, an=(116, -36, 0.95), af=(128, -30, 0.95), ln=(34, 5, 1.0), lf=(-32, 5, 1.0))
        k = [(0, P(G, lean=-14, bend=-10, sx=0.94, sz=1.0, hb=0.5, dx=-0.06, face="tight"), "snap"),
             (2, P(G, lean=-10, sz=0.92, sx=1.06), "out"), (max(3, dur), G, "io")]
        return keyed(k, t)
    if act == "hit":
        if dur >= 18:            # 重：整个人往后折、膝盖一软
            k = [(0, P(HIT_H, flash=0.7, sx=0.86, sz=1.12), "snap"), (1.5, P(HIT_H, flash=0.0), "out"),
                 (dur * 0.45, P(HIT_H, lean=-20, bend=-14, spin=8, sz=0.92, sx=1.05, ln=(40, 8, 1.0), lf=(-40, 8, 1.0)), "io"),
                 (dur * 0.8, P(ST2, face="tight", sz=0.94, lean=-4), "io"), (dur, P(ST2, face="tight"), "io")]
        else:                    # 轻：头一甩、往后一缩
            k = [(0, P(HIT_L, flash=0.55, sx=0.9, sz=1.08), "snap"), (1.2, P(HIT_L, flash=0.0), "out"),
                 (max(3, dur * 0.5), P(HITP, lean=-12, spin=4, sz=0.96), "io"), (max(5, dur), P(ST2, face="tight"), "io")]
        return keyed(k, t)
    if act == "locked":
        p = dict(HIT_H if int(t) % 8 < 4 else HIT_L)
        p["dx"] = 0.03 * math.sin(t * 3.1)
        p["flash"] = 0.35 if int(t) % 4 == 0 else 0.0
        return p
    if act == "pulled":
        return P(HITP, plant=False, lean=18, bend=10, spin=-6, an=(-60, 40, 1.0), af=(-50, 40, 1.0), ln=(-30, 8, 1.0),
                 lf=(-50, 8, 1.0), hb=0.9, face="tight", sx=1.08)
    if act == "dizzy":
        w = math.sin(t * 0.35)
        return P(ST2, yaw=40, lean=-6 + 8 * w, broll=14 * w, head=(28, 0, 16 * w), an=(-10, 34, 1.0), af=(-6, 30, 1.0),
                 face="tight", bend=18, sz=0.92 + 0.03 * math.sin(t * 0.7), ln=(20, 8, 1.0), lf=(-14, 8, 1.0))
    if act == "jumpsq":
        q = P(CROUCH, sz=0.76, sx=1.14, an=(-40, 26, 1.0), af=(-34, 22, 1.0), lean=10, bend=16, head=(10, 0, 0))
        return lerp(ST2, q, ease("out", (t + 1) / 3.0))
    if act == "jump":
        a = RISE if vz > 0.02 else FALLP
        if t < 1.5:
            return lerp(P(RISE, sz=1.2, sx=0.86, ln=(-10, 6, 1.0), lf=(-30, 6, 1.0)), a, t / 1.5 * 0.3)
        return lerp(P(RISE, sz=1.12, sx=0.92), a, ease("io", (t - 1.5) / 5.0))
    if act == "jump2":
        tuck = P(RISE, ln=(96, 6, 1.0), lf=(84, 6, 1.0), an=(100, 26, 1.0), af=(94, 26, 1.0), sz=0.88, sx=1.04, head=(16, 0, 0))
        u = ease("out", t / 10.0)
        if t < 1:
            p = lerp(P(RISE, sz=1.15, sx=0.9), tuck, t)
        elif t > 8:
            p = lerp(tuck, _air(ctx), ease("io", (t - 8) / 4.0))
        else:
            p = tuck
        p = dict(p)
        p["spin"] = -360.0 * u
        return p
    if act == "fall":
        return _air(ctx)
    if act == "land" and ctx.get("prev") == "slam":
        # 第四轮：下砸落地——单膝几乎跪地、双拳砸在地上（"超级英雄落地"），定一下再起身
        SL = P(LAND, sz=0.6, sx=1.3, bend=36, lean=24, an=(16, -12, 1.6), af=(10, -8, 1.6), ln=(74, 6, 1.0), lf=(-66, 8, 1.0),
               face="fierce", hb=1.0, head=(-12, 0, 0))
        k = [(0, SL, "snap"), (max(2.0, dur * 0.55), P(SL, sz=0.66, bend=30), "out"), (max(4, dur), ST2, "io")]
        return keyed(k, t)
    if act == "land":
        hard = dur >= 10
        L0 = P(LAND, sz=0.7 if hard else 0.8, sx=1.2 if hard else 1.12, face="tight")
        k = [(0, L0, "snap"), (max(1.5, dur * 0.5), P(CROUCH, sz=0.9), "out"), (max(3, dur), ST2, "io")]
        return keyed(k, t)
    if act == "backstep":
        p = dict(run_pose3(t * 0.8))
        p["lean"], p["bend"] = -8, -2
        p["an"], p["af"] = (70, 14, 1.0), (56, 4, 1.0)
        return p
    if act == "dash":
        d = P(ST2, yaw=20, lean=32, bend=12, sx=1.14, sz=0.9, an=(-66, 18, 1.15), af=(-56, 8, 1.15),
              ln=(36, 4, 1.0), lf=(-52, 4, 1.0), dz=0.05, plant=False, hb=0.9, face="fierce", ghost=1.0)
        if t < 1:
            return lerp(P(CROUCH, lean=22, sz=0.84), d, t)
        dd = max(dur, 4)
        if t > dd - 3:
            br = P(ST2, lean=-10, bend=-4, ln=(46, 4, 1.0), lf=(-10, 4, 1.0), sz=0.9, sx=1.06, hb=-0.3)
            p = dict(lerp(d, br, ease("io", (t - (dd - 3)) / 3.0)))
            p["ghost"] = 0.0
            return p
        p = dict(d)
        p["ghost"] = 1.0 if t < 4 else 0.0
        return p
    if act == "throwing":
        u = t / max(1.0, dur)
        # 第四轮：抓牢 → 后仰把人举过头顶（身子反弓）→ 弓步往前猛摔（整个人压下去）→ 定住 → 回架势
        k = [(0, P(ST2, an=(100, -12, 1.45), af=(94, -10, 1.45), lean=24, bend=14, ln=(50, 6, 1.1), lf=(-40, 6, 1.0), sz=0.9,
                   face="fierce"), "io"),
             (0.3, P(ST2, an=(188, 10, 1.25), af=(178, 10, 1.25), lean=-28, bend=-26, tw=34, sz=1.14, sx=0.92, ln=(16, 6, 1.0),
                     lf=(-30, 6, 1.0), face="fierce", head=(-22, 0, 0), hb=-0.6), "io"),
             (0.5, P(ST2, an=(52, -10, 1.75), af=(44, -8, 1.75), lean=32, bend=28, tw=-40, sz=0.84, sx=1.16, ln=(64, 6, 1.15),
                     lf=(-54, 6, 1.06), face="fierce", hb=1.0, dx=0.14), "out"),
             (0.72, P(ST2, an=(46, -10, 1.5), af=(40, -8, 1.5), lean=26, bend=24, sz=0.86, sx=1.1, ln=(58, 6, 1.1),
                      lf=(-48, 6, 1.0), face="fierce", dx=0.1), "io"),
             (1.0, ST2, "io")]
        return keyed(k, u)
    if act == "thrown":
        u = ease("io", t / max(1.0, dur))
        return P(HIT_H, plant=False, yaw=56, spin=10 + 160 * u, ln=(30, 8, 1.0), lf=(-20, 8, 1.0), an=(140, 42, 1.0),
                 af=(120, 42, 1.0), flash=max(0.0, 0.5 - t / 3.0))
    if act in ("launched", "knock"):
        # 被打飞：上升时往后仰着转，下落时继续翻（倒地前约转一圈半）；四肢甩开
        tt = t + (0 if act == "launched" else 6)
        spin = 30 + 26 * tt
        p = P(HIT_H, plant=False, yaw=46, spin=spin, an=(158, 54, 1.0), af=(132, 46, 1.0), ln=(44, 12, 1.0), lf=(-22, 12, 1.0),
              hb=-0.6, flash=max(0.0, 0.55 - t / 3.0) if act == "launched" else 0.0, sz=1.02)
        return p
    if act in ("down", "ko"):
        if act == "down":
            if t < 6:
                w = math.sin(min(1.0, t / 6.0) * math.pi)
                return P(LIE, spin=90 - 22 * w, sz=1.0 - 0.08 * w, sx=1.0 + 0.06 * w, dz=0.12 * w)
            return P(LIE, face="tight", an=(150 + 4 * math.sin(t * 0.3), 52, 1.0))
        return P(LIE, face="tight", an=(170, 60, 1.0), af=(176, 40, 1.0))
    if act == "getup":
        k = [(0, LIE, "io"), (3, P(LIE, spin=70, an=(-40, 30, 1.0), af=(-30, 30, 1.0), ln=(70, 8, 1.0), lf=(60, 8, 1.0)), "io"),
             (6, P(CROUCH, plant=False, clamp=True, spin=-8, dz=0.24, ln=(74, 6, 1.0), lf=(44, 6, 1.0), sz=0.9), "out"),
             (max(8, dur), ST2, "io")]
        return keyed(k, t)
    if act == "ko_air":
        return P(HIT_H, plant=False, yaw=46, spin=30 + 26 * t, an=(160, 50, 1.0), af=(140, 46, 1.0), ln=(40, 10, 1.0),
                 lf=(10, 10, 1.0), hb=-0.6, face="tight", flash=max(0.0, 0.7 - t / 4.0))
    if act == "sub_in":
        k = [(0, P(CROUCH, sz=0.76, sx=1.14, face="tight", an=(-40, 30, 1.0), af=(-40, 30, 1.0)), "snap"),
             (3, P(CROUCH, sz=0.92), "io"), (6, P(ST2, face="tight"), "io")]
        return keyed(k, t)
    if act == "tele_out":
        k = [(0, ST2, "io"), (2, P(CROUCH, an=(-56, 26, 1.0), af=(-56, 26, 1.0), lean=26, glow=1.0, sz=0.84, face="fierce"), "io"),
             (4, P(CROUCH, glow=1.0, sz=0.55, sx=0.7), "in")]
        return keyed(k, t)
    if act == "tele_in":
        k = [(0, P(ST2, sz=1.22, sx=0.8, glow=1.0, an=(-50, 20, 1.0), af=(-50, 20, 1.0), face="fierce"), "snap"),
             (1.5, P(CROUCH, glow=0.4, face="fierce"), "out"), (5, ST2, "io")]
        return keyed(k, t)
    if act == "hidden":
        return P(ST2, sz=0.01, sx=0.01)
    if act in ("win", "win_cheer"):
        k = [(0, ST2, "io"), (4, P(ST2, yaw=55, dz=0.22, plant=False, an=(-138, 14, 1.4), af=(124, 12, 1.3), face="happy", sz=1.1,
                                   ln=(34, 4, 1.0), lf=(-10, 4, 1.0)), "out"),
             (8, P(ST2, yaw=58, an=(-142, 12, 1.45), af=(130, 10, 1.35), face="happy", sz=0.94, lean=0), "in"),
             (12, P(ST2, yaw=58, an=(-140, 12, 1.42), af=(128, 10, 1.32), face="happy", lean=-2), "io")]
        p = keyed(k, t)
        return _breath(p, t, 1.2) if t > 12 else p
    if act in WIN_POSES:
        return win_pose(act, t)
    if act == "kneel":
        return kneel_pose(t)
    return None


# ================================================================ 12-16 美化：胜利动作（局终之后才出现，不碰对局中的任何一帧）
# 几种按技能 / 角色挑（jianghu13.WIN_BY_SKILL）：举拳、抱拳收势、背身、收刀、甩链。前 3～4 帧蓄一下，6～10 帧到位，之后呼吸 + 小动作。
WIN_POSES = ("win_fist", "win_bow", "win_back", "win_sheathe", "win_chain")
FEET_TOG = dict(ln=(6, 3, 1.0), lf=(-6, 3, 1.0))


def win_pose(act, t):
    if act == "win_fist":
        # 举拳：一沉 → 远手（靠对手那侧）一拳冲天、近手收在腰侧，脸朝镜头；之后举着的拳头往上顿两下
        # 12-18：原来举的是近手，拳头正好挡在镜头和脸之间，改成远手，拳头落在头的旁边
        prep = P(ST2, yaw=40, sz=0.9, sx=1.06, bend=12, an=(30, 22, 1.0), af=(10, 12, 1.0), face="fierce", ln=(30, 5, 1.0),
                 lf=(-30, 5, 1.0))
        up = P(ST2, yaw=58, dz=0.14, plant=False, sz=1.08, sx=0.95, bend=-6, lean=-4, an=(14, 34, 0.95), af=(142, 8, 1.6),
               head=(-14, 0, 0), face="happy", ln=(26, 4, 1.0), lf=(-14, 4, 1.0), hb=0.4)
        hold = P(up, dz=0.0, plant=True, sz=1.0, sx=1.0, af=(138, 8, 1.55))     # 拳头举在头的旁边（正上方会被大头挡住）
        k = [(0, ST2, "io"), (4, prep, "io"), (7, up, "out"), (12, hold, "io")]
        p = keyed(k, t)
        if t > 12:
            p = dict(_breath(p, t, 0.8))
            pump = max(0.0, math.sin((t - 12) * math.pi / 8.0)) if t < 28 else 0.0       # 举着的拳头往上顿两下
            a = p["af"]
            p["af"] = (a[0] + 10 * pump, a[1], a[2] + 0.06 * pump)
            p["dz"] = p["dz"] + 0.03 * pump
        return p
    if act == "win_bow":
        # 抱拳收势：并脚、两拳在胸前一抱，欠身一礼再站直（气功波 / 架势这类"收功"）
        hold = P(ST2, yaw=72, bend=0, lean=0, an=(76, -30, 0.78), af=(80, -30, 0.78), head=(4, 0, 0), face="open", **FEET_TOG)
        bow = P(hold, bend=13, lean=4, head=(10, 0, 0), face="tight")
        k = [(0, ST2, "io"), (6, hold, "io"), (12, hold, "io"), (18, bow, "io"), (26, bow, "io"), (34, P(hold, face="happy"), "io")]
        p = keyed(k, t)
        return _breath(p, t, 0.5) if t > 34 else p
    if act == "win_back":
        # 背身：转过去把背留给对手（"人已在你身后"），近手抬起轻轻一挥，头往镜头这边回一下
        # 12-18：挥完再转回来朝镜头站定（原来一直背对镜头到片尾，获胜特写里看不到脸）
        turn = P(ST2, yaw=-70, an=(20, 18, 1.0), af=(14, 14, 1.0), head=(0, -40, 0), face="open", hb=0.5, **FEET_TOG)
        wave = P(turn, an=(150, 34, 1.0), head=(-6, -72, 0))                    # 回头往镜头这边看一眼
        k = [(0, ST2, "io"), (5, P(ST2, yaw=10, sz=0.95), "io"), (10, turn, "out"), (16, turn, "io"), (22, wave, "io"),
             (28, P(wave, an=(140, 40, 1.0)), "io"), (34, P(turn, an=(16, 16, 1.0)), "io"),
             (44, P(ST2, yaw=56, bend=0, lean=0, an=(10, 16, 1.0), af=(12, 14, 1.0), head=(2, 0, 0), face="happy", hb=-0.3, **FEET_TOG),
              "io"),
             (50, P(ST2, yaw=60, bend=2, lean=0, an=(8, 14, 1.0), af=(10, 12, 1.0), head=(4, 0, 0), face="happy", **FEET_TOG), "io")]
        p = keyed(k, t)
        return _breath(p, t, 0.6) if t > 50 else p
    if act == "win_sheathe":
        # 收刀：最后一记空挥（近手从头顶斜劈到身后）→ 两手收到腰侧，像把刀插回鞘里，定住
        lift = P(ST2, yaw=36, an=(160, -6, 1.3), af=(70, 10, 1.0), tw=26, bend=-4, face="fierce", ln=(36, 5, 1.0), lf=(-34, 5, 1.0))
        cut = P(ST2, yaw=30, an=(-30, 10, 1.45), af=(30, 18, 1.0), tw=-34, lean=14, bend=16, face="fierce", ln=(44, 5, 1.0),
                lf=(-42, 5, 1.0), hb=0.7)
        sheath = P(ST2, yaw=48, an=(-8, 34, 0.85), af=(6, -24, 0.85), tw=-14, lean=0, bend=4, head=(8, 0, 0), face="open",
                   ln=(14, 4, 1.0), lf=(-12, 4, 1.0))
        k = [(0, ST2, "io"), (4, lift, "out"), (7, cut, "out"), (14, cut, "io"), (20, sheath, "io"), (23, P(sheath, sz=0.96), "out"),
             (26, sheath, "io")]
        p = keyed(k, t)
        return _breath(p, t, 0.5) if t > 26 else p
    if act == "win_chain":
        # 甩链：近手举过头顶转三圈（链子在头顶抡开），最后往前一甩收回、拳头举着
        import os as _os
        if _os.environ.get("FIGHT_G38_PLAN"):
            # v2 第38局：更快切入灿烂笑脸与高举欢呼，胜利特写全程开心鲜亮
            if t < 14:
                ph = t * 2 * math.pi / 7.0
                return P(ST2, yaw=46, an=(158 + 12 * math.sin(ph), 22 + 24 * math.cos(ph), 1.15), af=(26, 24, 1.0),
                         tw=8 * math.sin(ph), face="happy", hb=0.5 + 0.2 * math.sin(ph), ln=(24, 5, 1.0), lf=(-22, 5, 1.0))
            k = [(14, P(ST2, yaw=46, an=(158, 22, 1.15), af=(26, 24, 1.0), face="happy"), "io"),
                 (18, P(ST2, yaw=38, an=(102, -6, 1.4), af=(20, 24, 1.0), lean=8, bend=4, face="happy"), "out"),
                 (25, P(ST2, yaw=56, an=(208, 14, 1.45), af=(152, -20, 1.1), head=(-6, 4, 0), face="happy", **FEET_TOG), "io")]
            p = keyed(k, t)
            return _breath(p, t, 0.8) if t > 25 else p
        if t < 4:
            return lerp(ST2, P(ST2, yaw=42, an=(150, 20, 1.1), face="fierce"), ease("io", t / 4.0))
        if t < 28:
            ph = (t - 4) * 2 * math.pi / 8.0
            return P(ST2, yaw=44, an=(158 + 12 * math.sin(ph), 22 + 26 * math.cos(ph), 1.15), af=(26, 24, 1.0), tw=8 * math.sin(ph),
                     face="fierce", hb=0.5 + 0.2 * math.sin(ph), ln=(28, 5, 1.0), lf=(-26, 5, 1.0))
        k = [(28, P(ST2, yaw=44, an=(158, 22, 1.15), af=(26, 24, 1.0), face="fierce"), "io"),
             (32, P(ST2, yaw=36, an=(94, -8, 1.45), af=(20, 24, 1.0), lean=12, bend=8, face="fierce"), "out"),
             (40, P(ST2, yaw=58, an=(214, 12, 1.5), af=(26, 30, 0.95), head=(-10, 0, 0), face="happy", **FEET_TOG), "io")]   # 12-18：拳头从头顶收到身后一侧举着，不挡脸
        p = keyed(k, t)
        return _breath(p, t, 0.7) if t > 40 else p
    return None


def kneel_pose(t):
    """读秒判输（或组队输了还站着的人）：腿一软、弓步撑住膝盖、低头大口喘气。"""
    K = P(ST2, yaw=46, sz=0.92, bend=34, lean=8, an=(36, 14, 0.92), af=(28, 10, 0.92), ln=(62, 6, 1.0), lf=(-60, 6, 1.0),
          head=(26, 0, 0), face="tight", hb=-0.2)
    k = [(0, ST2, "io"), (4, P(ST2, sz=0.96, face="tight"), "io"), (10, K, "out")]
    p = keyed(k, t)
    if t > 10:
        p = dict(p)
        s = math.sin((t - 10) * 2 * math.pi / 14.0)
        p["bdz"] = p["bdz"] - 0.3 * (0.5 + 0.5 * s)
        p["head"] = (p["head"][0] + 4 * s, p["head"][1], p["head"][2])
    return p


def raw_pose(act, t, ctx):
    if ctx.get("eng") and act in ENG_ACTS:
        q = engine_pose(act, t, ctx)
        if q is not None:
            return q
    dur = ctx.get("dur", 0) or 0
    if act in MOVES:
        p = keyed(MOVES[act][0], t)
        if act in ("guard_hit",) and t > 7:
            p = _breath(GUARD, t, 0.4)
        if act == "win" and t > 12:
            p = _breath(p, t, 1.2)
        return p
    if act == "idle":
        return _breath(STANCE, t)
    if act == "guard":
        return _breath(GUARD, t, 0.4)
    if act == "run":
        return run_pose(t)
    q = react_pose(act, t, dict(ctx, dur=dur))
    if q is not None:
        return q
    if act == "drop":
        if t < 4:
            return lerp(STANCE, P(CROUCH, sz=0.86), ease("io", t / 4.0))
        return lerp(P(CROUCH, plant=False), FALLP, ease("io", (t - 4) / 3.0))
    if act == "slammed":
        u = t / max(1.0, dur)
        return P(HITP, plant=False, yaw=44, spin=118 - 28 * ease("in", u), an=(170, 40, 1.0), af=(150, 36, 1.0),
                 ln=(30, 10, 1.0), lf=(0, 10, 1.0), flash=max(0.0, 0.5 - t / 3.0), clamp=u > 0.7, hb=-0.8)
    return _breath(STANCE, t)


NO_BLEND = ("hit", "launched", "thrown", "slammed", "knock", "guard_hit", "land", "sub_in", "tele_in", "hidden", "down", "sub_out",
            "ko_air", "locked", "counter_strike", "jumpsq", "jump")


def pose(st):
    """st：match.at() 给的样子。返回姿势。前几步和上一个动作做交叉过渡（出招、挨打不过渡：第一帧就要对上引擎）。"""
    act, t = st["act"], st["t"]
    ctx = dict(dur=st.get("dur", 0), vz=st.get("vz", 0.0), vx=st.get("vx", 0.0), ph=st.get("ph"),
               eng=st.get("sk", -1) is not None and st.get("sk", -1) >= 0, prev=st.get("prev"))
    p = raw_pose(act, t, ctx)
    bl = MOVES[act][1] if act in MOVES else 3
    if ctx["eng"] and act in ENG:
        bl = 1
    if act in NO_BLEND:
        bl = 0
    prev = st.get("prev")
    if bl > 0 and prev and t < bl and prev != "hidden":
        pp = raw_pose(prev, st.get("prev_t", 0) + 1 + t, ctx)
        rc = p.get("reach")
        p = lerp(pp, p, ease("io", t / bl))
        if rc:
            p = dict(p)
            p["reach"] = rc
    p = dict(p)
    p["act"] = act
    return p
