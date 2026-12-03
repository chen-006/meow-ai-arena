# -*- coding: utf-8 -*-
"""足球动作（纯 Python）：(这一刻的状态, 上下文) → 姿势 dict。rig_soccer.Player.apply() 认这些字段。

字段（角度用度；手脚方向在"角色自己的坐标"里给：前 = 朝向，外 = 远离身体中线，上 = 上）：
  lean   整个人以脚为轴前倾（+ 往前）     dz     整体抬高（米，跳起来）
  bend   上身以胯为轴前弯                 tw     上身扭转（+ = 右肩往前）
  head   (低头, 转头, 歪头)
  aL aR  左右手臂 (摆角, 外展, 伸长)：摆角 0 = 垂下，90 = 朝前平举，180 = 朝上，负数 = 往后
  lL lR  左右腿，同上
  face   open / tight / happy / fierce     hb  头发往后甩
"""
import math

BASE = dict(lean=0.0, dz=0.0, bend=0.0, tw=0.0, broll=0.0, head=(0.0, 0.0, 0.0), aL=(6.0, 10.0, 1.0), aR=(6.0, 10.0, 1.0),
            lL=(0.0, 3.0, 1.0), lR=(0.0, 3.0, 1.0), face="open", hb=0.0, sx=1.0, sz=1.0)
NUM = ["lean", "dz", "bend", "tw", "broll", "hb", "sx", "sz"]
TUP = ["head", "aL", "aR", "lL", "lR"]
STRIDE = 1.15          # 跑一整个周期（左右各一步）走多少米
KICK_PRE, KICK_POST = 3.0, 4.5     # 踢球动作：踢到球之前 / 之后各占几步


def P(**kw):
    d = dict(BASE)
    d.update(kw)
    return d


def lerp(a, b, w):
    w = max(0.0, min(1.0, w))
    out = dict(b if w >= 0.5 else a)
    for k in NUM:
        out[k] = a[k] + (b[k] - a[k]) * w
    for k in TUP:
        out[k] = tuple(x + (y - x) * w for x, y in zip(a[k], b[k]))
    return out


def ease(u):
    u = max(0.0, min(1.0, u))
    return u * u * (3 - 2 * u)


def run(dist, spd, sec=0.0):
    """跑 / 走 / 站：spd = 米/步（满速约 0.5）。相位跟着累计距离走，脚不打滑。"""
    k = max(0.0, min(1.0, spd / 0.33))
    ph = 2 * math.pi * dist / STRIDE
    s = math.sin(ph)
    A = 48.0 * k
    breathe = 0.5 + 0.5 * math.sin(sec * 2.4)
    idle = 1.0 - k
    return P(lean=11.0 * k, dz=0.045 * k * abs(math.cos(ph)), bend=4.0 * k + 2.0 * idle * breathe,
             tw=-10.0 * k * s, head=(-4.0 * k, 0.0, 0.0),
             aL=(-A * 0.95 * s + 8 * idle, 12.0 + 6 * idle, 1.0), aR=(A * 0.95 * s + 8 * idle, 12.0 + 6 * idle, 1.0),
             lL=(A * s, 3.0, 1.0), lR=(-A * s, 3.0, 1.0), hb=0.15 + 0.7 * k)


def kick(u, power):
    """u = 当前步 - 踢球那一步（踢到球在 u ≈ 0.5）。power 0..1。用右脚踢。"""
    back = -38.0 - 22.0 * power
    thru = 62.0 + 25.0 * power
    if u < 0.0:
        w = ease((u + KICK_PRE) / KICK_PRE)
        legR = back * w
        arms = w
        lean = -4.0 * w
    elif u < 0.9:
        w = ease(u / 0.9)
        legR = back + (thru - back) * w
        arms = 1.0
        lean = -4.0 + 12.0 * w
    else:
        w = ease((u - 0.9) / (KICK_POST - 0.9))
        legR = thru * (1 - w)
        arms = 1.0 - w
        lean = 8.0 * (1 - w)
    return P(lean=lean, bend=6.0 * arms, tw=18.0 * arms * (1 if u > 0 else -0.6), head=(10.0 * arms, 0.0, 0.0),
             aL=(35.0 * arms, 55.0 * arms + 10, 1.0), aR=(-25.0 * arms, 40.0 * arms + 10, 1.0),
             lL=(-6.0 * arms, 4.0, 1.0), lR=(legR, 4.0, 1.0), face="fierce" if -1.0 < u < 1.6 else "open")


def kick_weight(u):
    if u < -KICK_PRE or u > KICK_POST:
        return 0.0
    if u < 0:
        return ease((u + KICK_PRE) / 1.0)
    return 1.0 - ease((u - (KICK_POST - 1.4)) / 1.4)


def celebrate(sec, style=0):
    """进球的人：双手举起来跳；style 1 = 张开双臂"滑翔"，2 = 握拳振臂。"""
    j = abs(math.sin(sec * 5.2))
    if style == 1:
        return P(lean=6.0, dz=0.05 * j, tw=8 * math.sin(sec * 2), head=(-12.0, 0.0, 6 * math.sin(sec * 2)),
                 aL=(80.0, 85.0, 1.0), aR=(80.0, 85.0, 1.0), lL=(8.0, 6.0, 1.0), lR=(-8.0, 6.0, 1.0), face="happy", hb=0.5)
    if style == 2:
        pump = 0.5 + 0.5 * math.sin(sec * 9.0)
        return P(lean=-4.0, dz=0.10 * j, head=(-14.0, 0.0, 0.0), aL=(150.0 + 25 * pump, 20.0, 1.0), aR=(20.0, 15.0, 1.0),
                 lL=(10.0 * j, 5.0, 1.0), lR=(-6.0 * j, 5.0, 1.0), face="happy", hb=0.4)
    return P(lean=-3.0, dz=0.32 * j, head=(-16.0, 0.0, 0.0), aL=(168.0, 22.0 + 10 * j, 1.0), aR=(168.0, 22.0 + 10 * j, 1.0),
             lL=(14.0 * j, 7.0, 1.0), lR=(-14.0 * j, 7.0, 1.0), face="happy", hb=0.3 + 0.4 * j, sz=1.0 + 0.04 * j)


def teammate_cheer(sec):
    j = abs(math.sin(sec * 4.6 + 1.0))
    return P(dz=0.18 * j, head=(-10.0, 0.0, 0.0), aL=(150.0, 30.0, 1.0), aR=(60.0, 40.0, 1.0), lL=(6 * j, 5, 1), lR=(-6 * j, 5, 1),
             face="happy", hb=0.3)


def dejected(sec, k=0):
    """丢球的一方：低头、手垂下（k = 1：双手抱头）。"""
    if k == 1:
        return P(bend=8.0, head=(14.0, 0.0, 0.0), aL=(150.0, 65.0, 0.9), aR=(150.0, 65.0, 0.9), face="tight")
    return P(bend=16.0, lean=2.0, head=(22.0, 0.0, 4.0 * math.sin(sec)), aL=(2.0, 6.0, 1.0), aR=(2.0, 6.0, 1.0), face="tight")


# ====================================================================== 第二轮（12-02）：动作和引擎判定对齐
# 踢球：每一脚的时刻、谁踢、力度、方向都来自引擎重算（smatch._resim）；脚的落点由 rig_soccer 的 IK 对准球（sframe 给目标点）。
# 时间轴 u = gt - 踢球那一步（u = 0 那一刻脚尖贴在球的后沿，球从这一刻起才离开）。
KICK_PROFILE = {
    #         预备(步) 收势(步) 后摆距离 后摆高 随挥距离 随挥高  身体权重 脚内侧外转
    "shot":  dict(pre=2.4, post=3.4, back=0.34, back_h=0.36, fol=0.46, fol_h=0.62, body=1.0, yaw=0.0),
    "clear": dict(pre=2.2, post=3.0, back=0.30, back_h=0.30, fol=0.44, fol_h=0.50, body=0.9, yaw=0.0),
    "pass":  dict(pre=1.8, post=2.3, back=0.22, back_h=0.18, fol=0.38, fol_h=0.18, body=0.7, yaw=38.0),
    "tap":   dict(pre=1.1, post=1.4, back=0.10, back_h=0.08, fol=0.20, fol_h=0.08, body=0.3, yaw=0.0),
}
CONTACT_HOLD = 0.25      # 踢到球之前多少步脚就贴到球上（画面每帧走 0.4 步，保证踢球前最近一帧脚在球上）
GLUE = 0.12              # 踢到之后脚跟着球再走多少步


def kick_profile(kind, power):
    pr = dict(KICK_PROFILE.get(kind, KICK_PROFILE["clear"]))
    if kind in ("shot", "clear"):
        k = 0.6 + 0.4 * power
        for f in ("back", "back_h", "fol_h"):
            pr[f] *= k
    return pr


def kick_ik_weight(u, pr):
    pre, post = pr["pre"], pr["post"]
    if u <= -pre or u >= post:
        return 0.0
    if u < -0.6 * pre:
        return ease((u + pre) / (0.4 * pre))
    if u > 0.55 * post:
        return 1.0 - ease((u - 0.55 * post) / (0.45 * post))
    return 1.0


def _keys(u, ks):
    """分段缓动插值：ks = [(u, 值), ...]（u 递增）。"""
    if u <= ks[0][0]:
        return ks[0][1]
    for (u0, v0), (u1, v1) in zip(ks, ks[1:]):
        if u <= u1:
            return v0 + (v1 - v0) * ease((u - u0) / max(1e-6, u1 - u0))
    return ks[-1][1]


def kick_body(u, kind, power, side):
    """踢球时的身体（腿由 IK 管）：side = +1 左脚踢、-1 右脚踢。后摆时身体后仰、扭胯、反侧手臂张开保持平衡；
    触球那一刻压在球上方（前倾，送胯）；射门 / 大脚随挥时跳一下、甩头发；传球收得紧、抬头看队友；轻触几乎不打断跑动。"""
    pr = kick_profile(kind, power)
    pre, post = pr["pre"], pr["post"]
    big = 1.0 if kind in ("shot", "clear") else 0.0
    amp = (0.55 + 0.45 * power) if big else (0.6 if kind == "pass" else 0.35)
    c = -CONTACT_HOLD
    lean = _keys(u, [(-pre, 0.0), (-0.6 * pre, -6.0 * amp), (c, 14.0), (0.5, 16.0 * amp if big else 10.0), (post, 0.0)])
    tw = side * _keys(u, [(-pre, 0.0), (-0.6 * pre, -22.0 * amp), (c, 0.0), (0.7, 28.0 * amp), (post, 0.0)])
    arm_out = _keys(u, [(-pre, 0.0), (-0.6 * pre, 70.0 * amp), (0.6, 55.0 * amp), (post, 0.0)])
    arm_fw = _keys(u, [(-pre, 0.0), (-0.6 * pre, 35.0 * amp), (c, 50.0 * amp), (0.6, (40.0 + 55.0 * big) * amp), (post, 0.0)])
    headp = _keys(u, [(-pre, 0.0), (-0.6 * pre, 16.0), (c, 24.0), (0.8, -10.0 * big if kind != "pass" else 2.0), (post, 0.0)])
    hop = big * max(0.0, math.sin(math.pi * min(1.0, max(0.0, (u - 0.25) / 1.3)))) * 0.08 * power
    # 反侧手臂（和踢球腿相对的那只）往前上方甩，同侧手臂往后
    a_op = (arm_fw, 20.0 + arm_out, 1.0)
    a_same = (-arm_fw * 0.6, 15.0 + arm_out * 0.6, 1.0)
    aL, aR = (a_same, a_op) if side > 0 else (a_op, a_same)
    face = "fierce" if (big and -1.2 < u < 2.0) else ("tight" if kind == "pass" and -0.8 < u < 1.0 else "open")
    return P(lean=lean, dz=hop, bend=6.0 * amp, tw=tw, head=(headp, 0.0, 0.0), aL=aL, aR=aR, lL=(0.0, 4.0, 1.0), lR=(0.0, 4.0, 1.0),
             face=face, hb=0.2 + 0.8 * amp * big * (1.0 if u > 0 else 0.3))


def run2(dist, spd, sec, af, al, back):
    """跑：在 run() 上加加速前倾 / 急停后仰、转弯往内侧倒、倒退跑身体稍后仰手放低。af / al：米/步²（满加速约 0.057）。"""
    p = run(dist, spd, sec)
    kf = max(-1.3, min(1.3, af / 0.045))
    kl = max(-1.0, min(1.0, al / 0.045))
    k = max(0.0, min(1.0, spd / 0.2))
    p["lean"] += 7.0 * kf
    p["broll"] = -8.0 * kl * k
    if back:
        p["lean"] -= 9.0
        p["head"] = (6.0, 0.0, 0.0)
        p["aL"] = (p["aL"][0] * 0.5, 22.0, 1.0)
        p["aR"] = (p["aR"][0] * 0.5, 22.0, 1.0)
    if kf < -0.6 and spd > 0.12:            # 急刹：脚往前蹬、手往外张
        b = min(1.0, (-kf - 0.6) / 0.6)
        p["aL"] = (p["aL"][0] * (1 - b) + 30 * b, p["aL"][1] + 25 * b, 1.0)
        p["aR"] = (p["aR"][0] * (1 - b) + 30 * b, p["aR"][1] + 25 * b, 1.0)
    return p


def touch_body(u, bounce):
    """身体被球撞到（没踢）：缩一下、低头看球；bounce = 1 球是撞上来的（有反弹），0 只是贴着推。"""
    w = max(0.0, 1.0 - abs(u - 0.15) / 0.9)
    w = ease(w)
    k = 1.0 if bounce else 0.5
    return P(lean=-5.0 * w * k, bend=8.0 * w * k, head=(16.0 * w, 0.0, 0.0), aL=(10.0, 28.0 * w * k + 10, 1.0),
             aR=(10.0, 28.0 * w * k + 10, 1.0), face="tight" if w > 0.3 and bounce else "open"), w * (0.65 if bounce else 0.35)


def bump_body(u, rel_fwd, rel_side):
    """两人相撞：被撞的一方往对方的反方向晃一下（rel = 对方在自己的哪个方向，单位向量的前 / 左分量）。"""
    if u < -0.5 or u > 1.8:
        return None, 0.0
    w = ease((u + 0.5) / 0.6) if u < 0.1 else 1.0 - ease((u - 0.1) / 1.7)
    return P(lean=-10.0 * rel_fwd, broll=9.0 * rel_side, bend=4.0, head=(-6.0 * rel_fwd, 0.0, 6.0 * rel_side),
             aL=(25.0, 45.0, 1.0), aR=(25.0, 45.0, 1.0), face="tight"), w * 0.8
