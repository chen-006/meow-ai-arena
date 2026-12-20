# -*- coding: utf-8 -*-
"""手写动作脚本 → match.Match。样片用；正式比赛改读引擎回放（engine_replay.py），渲染器其余部分不变。

写法：每个选手三条轨道 + 一张事件表。
  pos(步, x, z, 方式, h)   位置关键帧。方式：lin 匀速 / io 缓入缓出 / out 先快后慢 / in 先慢后快 /
                          arc 抛物线（h = 从起点算的最高点高度；h=0 = 自由落体；终点比起点高时 h ≥ 高差）
  act(步, 动作名)          从这一步起做这个动作，直到下一个 act（动作名见 match.py）
  face(步, ±1)             朝向
事件：ev(步, 类型, ...)。hit / block 带 dmg（扣血）、en（双方能量变化 (攻, 守)）、kind（招式，决定火花大小、顿帧）。
"""
import math

from match import Match, FState, FPS


def _ease(mode, u):
    if mode == "io":
        return u * u * (3 - 2 * u)
    if mode == "out":
        return 1 - (1 - u) ** 2.2
    if mode == "in":
        return u ** 2.0
    return u


class Track:
    def __init__(self):
        self.P = []     # (s, x, z, mode, h)
        self.A = []     # (s, act)
        self.Fc = []    # (s, face)

    def pos(self, s, x, z=0.0, mode="lin", h=0.0):
        self.P.append((s, x, z, mode, h))
        return self

    def act(self, s, name):
        self.A.append((s, name))
        return self

    def face(self, s, f):
        self.Fc.append((s, f))
        return self

    def sample_pos(self, s):
        P = sorted(self.P, key=lambda k: k[0])
        if s <= P[0][0]:
            return P[0][1], P[0][2]
        for (s0, x0, z0, _, _), (s1, x1, z1, mode, h) in zip(P, P[1:]):
            if s0 <= s <= s1:
                T = max(1e-6, s1 - s0)
                u = (s - s0) / T
                if mode == "arc":
                    d = z1 - z0
                    H = max(h, d, 0.0)
                    root = math.sqrt(max(0.0, 2 * H - 2 * d))
                    uu = (math.sqrt(2 * H) + root) / T
                    g = uu * uu
                    v = math.sqrt(2 * g * H)
                    t = s - s0
                    return x0 + (x1 - x0) * u, z0 + v * t - 0.5 * g * t * t
                e = _ease(mode, u)
                return x0 + (x1 - x0) * e, z0 + (z1 - z0) * e
        return P[-1][1], P[-1][2]

    @staticmethod
    def _last(K, s, default):
        v = default
        for (k, val) in sorted(K, key=lambda q: q[0]):
            if k <= s:
                v = val
            else:
                break
        return v


class Choreo:
    def __init__(self, n, fighters, stage=None):
        self.m = Match()
        self.m.n = n
        if stage:
            self.m.stage.update(stage)
        self.m.fighters = fighters
        self.tr = [Track() for _ in fighters]
        self.hp0 = [1000] * len(fighters)
        self.en0 = [0.0] * len(fighters)

    def ev(self, s, typ, **kw):
        e = dict(s=s, type=typ)
        e.update(kw)
        self.m.events.append(e)
        return e

    def proj(self, **kw):
        self.m.projs.append(kw)

    def build(self):
        m = self.m
        m.events.sort(key=lambda e: e["s"])
        for i, tr in enumerate(self.tr):
            hp, en = float(self.hp0[i]), float(self.en0[i])
            A = sorted(tr.A, key=lambda k: k[0])
            starts = [a[0] for a in A]
            S = []
            for s in range(m.n):
                for e in m.events:
                    if e["s"] != s:
                        continue
                    if e.get("vic") == i and "dmg" in e:
                        hp = max(0.0, hp - e["dmg"])
                    if "en" in e:
                        da, dv = e["en"]
                        if e.get("att") == i:
                            en += da
                        if e.get("vic") == i:
                            en += dv
                    if e.get("who") == i and "cost" in e:
                        en -= e["cost"]
                    en = max(0.0, min(3.0, en))
                x, z = tr.sample_pos(s)
                j = max([k for k, st in enumerate(starts) if st <= s] or [0])
                a0 = A[j][0] if A else 0
                act = A[j][1] if A else "idle"
                nxt = A[j + 1][0] if j + 1 < len(A) else m.n
                fs = FState(x, z, tr._last(tr.Fc, s, 1), act, s - a0, nxt - a0, int(round(hp)), en, 1.0,
                            act not in ("hidden",))
                S.append(fs)
            m.st.append(S)
        return m


# =====================================================================================
#  样片脚本：Opus（左，气功波）对 DeepSeek（右，瞬身），约 11.5 秒游戏时间
# =====================================================================================
PLAT = [(-8.6, -4.4, 2.6), (4.4, 8.6, 2.6), (-2.3, 2.3, 5.0)]     # (x0, x1, z) 单向平台


def sample():
    F = [dict(key="opus", name="Opus", color="#FFA436", skill="ki", skill_name="气功波"),
         dict(key="deepseek", name="DeepSeek", color="#2F6BFF", skill="tele", skill_name="瞬身")]
    C = Choreo(330, F, dict(platforms=PLAT))
    C.m.clock0 = 34.0
    C.hp0 = [620, 540]
    C.en0 = [1.9, 1.6]
    o, d = C.tr
    # ---------------- Opus
    o.face(0, 1)
    o.act(0, "idle").pos(0, -4.6, 0)
    o.act(10, "run").pos(10, -4.6, 0).pos(30, -1.7, 0)
    o.act(30, "dash").pos(40, 1.3, 0, "out")
    C.ev(30, "dash", who=0)
    o.act(40, "idle").pos(46, 1.3, 0)
    o.act(46, "l1").pos(49, 1.45, 0, "out")
    o.act(55, "l2").pos(55, 1.45, 0).pos(58, 1.6, 0, "out")
    o.act(64, "l3").pos(64, 1.6, 0).pos(69, 1.95, 0, "arc", 0.28)
    o.act(77, "idle").pos(82, 1.95, 0)
    o.act(82, "throw").pos(85, 2.5, 0, "out")
    o.act(100, "idle").pos(108, 2.5, 0)
    o.act(108, "ki")
    o.act(128, "idle").pos(162, 2.5, 0)
    # 被瞬身绕背挑空 → 空中被砸 → 弹地 → 倒地 → 起身
    o.face(162, -1)
    o.act(162, "launched").pos(179, 3.12, 3.0, "arc", 3.0).pos(181, 3.2, 3.05)
    o.act(181, "slammed").pos(186, 3.75, 0.0, "in")
    o.act(186, "down").pos(192, 4.15, 0.0, "arc", 0.55)
    o.act(204, "getup").pos(204, 4.15, 0)
    o.act(216, "idle").pos(218, 4.15, 0)
    o.act(218, "l1").pos(221, 3.95, 0, "out")
    o.act(227, "l2").pos(227, 3.95, 0).pos(230, 3.72, 0, "out")
    o.act(236, "l3").pos(236, 3.72, 0).pos(241, 3.3, 0, "arc", 0.3)
    o.act(249, "idle").pos(253, 3.3, 0)
    o.act(253, "super_charge")
    o.act(266, "super_fire")
    o.act(294, "idle").pos(330, 3.3, 0)
    o.act(304, "win")
    # ---------------- DeepSeek
    d.face(0, -1)
    d.act(0, "idle").pos(0, 5.6, 2.6)
    d.act(12, "drop").pos(16, 5.55, 2.6)
    d.pos(27, 4.9, 0.0, "arc", 0.25)
    d.act(27, "land")
    d.act(31, "run").pos(31, 4.9, 0).pos(39, 3.0, 0)
    d.act(39, "guard").pos(49, 3.0, 0)
    d.act(49, "guard_hit").pos(52, 3.12, 0, "out")
    d.act(55, "guard").pos(58, 3.12, 0)
    d.act(58, "guard_hit").pos(61, 3.24, 0, "out")
    d.act(64, "guard").pos(69, 3.24, 0)
    d.act(69, "guard_hit").pos(73, 3.45, 0, "out")
    d.act(77, "guard").pos(85, 3.45, 0)
    d.act(85, "thrown").pos(89, 3.3, 0.55, "out").pos(93, 3.5, 1.45, "io")
    d.act(93, "knock").pos(103, 6.6, 0.0, "arc", 0.75)
    d.act(103, "down").pos(107, 6.85, 0.0, "arc", 0.32)
    d.act(112, "getup").pos(120, 6.85, 0)
    d.act(120, "jump").pos(128, 6.75, 1.75, "arc", 1.75)
    d.act(128, "jump2").pos(141, 6.4, 2.6, "arc", 1.25)
    d.act(141, "land")
    d.act(145, "idle").pos(150, 6.4, 2.6)
    d.act(150, "tele_out")
    d.act(154, "hidden").pos(154, 6.4, 2.6).pos(155, 1.25, 0.0)
    d.face(155, 1)
    d.act(157, "tele_in").pos(158, 1.25, 0)
    d.act(158, "launcher").pos(162, 1.25, 0).pos(166, 1.42, 0.32, "out").pos(170, 1.52, 0.0, "in")
    d.act(170, "jump").pos(180, 2.55, 3.4, "arc", 3.4)
    d.act(178, "air_down").pos(181, 2.7, 3.45)
    d.pos(192, 2.2, 0.0, "arc", 0.35)
    d.act(192, "land")
    d.act(196, "idle").pos(221, 2.2, 0)
    d.act(221, "hit").pos(225, 1.98, 0, "out")
    d.act(230, "hit").pos(230, 1.98, 0).pos(234, 1.76, 0, "out")
    d.act(238, "sub_out")
    d.act(239, "hidden").pos(240, 1.76, 0).pos(241, -2.8, 0)
    d.act(242, "sub_in").pos(248, -2.8, 0)
    d.act(248, "idle")
    d.act(262, "guard").pos(267, -2.8, 0)
    d.act(267, "hit").pos(288, -9.9, 0.5, "out")
    d.act(288, "knock").pos(294, -11.0, 1.15, "out")
    d.act(294, "slammed").pos(301, -10.85, 0.0, "in")
    d.act(301, "ko").pos(330, -10.85, 0.0)
    # ---------------- 事件（伤害、能量）
    for s in (49, 58):
        C.ev(s, "block", att=0, vic=1, kind="light", dmg=8, en=(0.1, 0.1))
    C.ev(69, "block", att=0, vic=1, kind="kick", dmg=10, en=(0.1, 0.1))
    C.ev(85, "throw", att=0, vic=1, kind="throw", dmg=0, en=(0.0, 0.0))
    C.ev(93, "hit", att=0, vic=1, kind="throw", dmg=120, en=(0.35, 0.3))
    C.ev(103, "land", who=1, kind="down")
    C.ev(114, "skill", who=0, skill="ki", cost=1.0)
    C.proj(id=1, owner=0, kind="ki", s0=114, s1=136, x0=3.1, z0=0.92, vx=0.31, vz=0.0, end="fizzle")
    C.ev(120, "jump", who=1)
    C.ev(128, "jump2", who=1)
    C.ev(141, "land", who=1)
    C.ev(150, "skill", who=1, skill="tele", cost=1.0)
    C.ev(154, "tele", who=1, x0=6.4, z0=2.6, x1=1.25, z1=0.0)
    C.ev(162, "hit", att=1, vic=0, kind="launcher", dmg=80, en=(0.25, 0.45))
    C.ev(181, "hit", att=1, vic=0, kind="smash", dmg=110, en=(0.25, 0.45))
    C.ev(186, "land", who=0, kind="slam")
    C.ev(192, "land", who=1)
    C.ev(221, "hit", att=0, vic=1, kind="light", dmg=45, en=(0.2, 0.15))
    C.ev(230, "hit", att=0, vic=1, kind="light", dmg=45, en=(0.2, 0.15))
    C.ev(238, "sub", who=1, cost=1.0, x0=1.76, z0=0.0, x1=-2.8, z1=0.0)
    C.ev(241, "hit_dummy", att=0, kind="kick", x=1.76, z=0.0, en=(0.15, 0.0))
    C.ev(253, "super", who=0, cost=3.0, skill="ki")
    C.ev(266, "beam", who=0, s1=291, x0=2.7, z0=0.98, x1=-11.6)
    for k, s in enumerate(range(267, 289, 3)):
        C.ev(s, "hit", att=0, vic=1, kind="beam", dmg=36 if s < 288 else 80, en=(0.0, 0.0))
    C.ev(288, "ko", who=1)
    C.ev(294, "wall", who=1, x=-11.6, z=1.15)
    C.ev(301, "land", who=1, kind="down")
    return C.build()


if __name__ == "__main__":
    m = sample()
    for s in range(0, m.n, 6):
        a, b = m.st[0][s], m.st[1][s]
        print("%3d  O %-12s %5.2f %4.2f hp%4d en%.2f | D %-12s %5.2f %4.2f hp%4d en%.2f" % (
            s, a.act, a.x, a.z, a.hp, a.en, b.act, b.x, b.z, b.hp, b.en))
