# -*- coding: utf-8 -*-
"""格斗特效（Blender）：全部是"这一帧该是什么样"的纯函数，可以任意切段并行渲染。
命中 = 黄白星爆 + 冲击环 + 放射线 + 飞散的小方块（打得越重越大）；
防御 = 青白六角护盾一闪 + 往回弹的细火花（没有星爆，一眼和命中分开）；
出招 = 刀光弧 / 拳风；气功波 = 发光球 + 拖尾；大招光束 = 白芯 + 三层光 + 套环；瞬身 = 光柱 + 残影；
替身 = 一团白烟 + 原地留下一个木偶；落地 / 冲刺 = 尘土。"""
import math
import random

import bpy
import numpy as np
from mathutils import Vector, Matrix

from geom import MeshBuilder
from scene_lib import hexc, NB, _MATS
import voxkit as VK
import rig as RG


def lin(h):
    return np.array(hexc(h))


def mix(a, b, w):
    return a * (1 - w) + b * w


def vivid(c):
    """第五轮：主色提饱和、最亮通道拉到 1（发光时看得出颜色，不会一律泛白）。"""
    rgb = np.array(c[:3], dtype=float)
    l = float(rgb @ np.array([0.2126, 0.7152, 0.0722]))
    rgb = np.clip(l + (rgb - l) * 1.7, 0.0, None)
    rgb = rgb / max(1e-4, rgb.max())
    return np.array([rgb[0], rgb[1], rgb[2], 1.0])


def ease_out(u):
    u = max(0.0, min(1.0, u))
    return 1 - (1 - u) ** 3


def mat_fx(name="M_fx", strength=2.2):
    key = ("fx", name)
    if key in _MATS:
        return _MATS[key]
    m = bpy.data.materials.new(name)
    nb = NB(m)
    a = nb.attr('col')
    oi = nb.node("ShaderNodeObjectInfo")
    mul = nb.node("ShaderNodeMix", data_type='RGBA', blend_type='MULTIPLY')
    nb.inp(mul, 'Factor', 'VALUE').default_value = 1.0
    nb.link(nb.out(a, 'Color'), nb.inp(mul, 'A', 'RGBA'))
    nb.link(nb.out(oi, 'Color'), nb.inp(mul, 'B', 'RGBA'))
    em = nb.node("ShaderNodeEmission")
    nb.link(nb.out(mul, 'Result', 'RGBA'), em.inputs['Color'])
    em.inputs['Strength'].default_value = strength
    al = nb.math('MULTIPLY', nb.out(a, 'Alpha'), nb.out(oi, 'Alpha'))
    tr = nb.node("ShaderNodeBsdfTransparent")
    mx = nb.node("ShaderNodeMixShader")
    nb.link(al, mx.inputs['Factor'])
    nb.link(tr.outputs[0], mx.inputs[1])
    nb.link(em.outputs[0], mx.inputs[2])
    o = nb.node("ShaderNodeOutputMaterial")
    nb.link(mx.outputs[0], o.inputs['Surface'])
    m.surface_render_method = 'BLENDED'
    m.use_backface_culling = False
    _MATS[key] = m
    return m


def mat_smoke():
    key = "smoke13"
    if key in _MATS:
        return _MATS[key]
    m = bpy.data.materials.new("M_smoke13")
    nb = NB(m)
    lw = nb.node("ShaderNodeLayerWeight")
    lw.inputs['Blend'].default_value = 0.45
    soft = nb.math('POWER', nb.math('SUBTRACT', 1.0, nb.out(lw, 'Facing')), 1.6)
    oi = nb.node("ShaderNodeObjectInfo")
    al = nb.math('MULTIPLY', soft, nb.out(oi, 'Alpha'))
    df = nb.node("ShaderNodeBsdfDiffuse")
    nb.link(nb.out(oi, 'Color'), df.inputs['Color'])
    em = nb.node("ShaderNodeEmission")
    nb.link(nb.out(oi, 'Color'), em.inputs['Color'])
    em.inputs['Strength'].default_value = 0.55
    add = nb.node("ShaderNodeAddShader")
    nb.link(df.outputs[0], add.inputs[0])
    nb.link(em.outputs[0], add.inputs[1])
    tr = nb.node("ShaderNodeBsdfTransparent")
    mx = nb.node("ShaderNodeMixShader")
    nb.link(al, mx.inputs['Factor'])
    nb.link(tr.outputs[0], mx.inputs[1])
    nb.link(add.outputs[0], mx.inputs[2])
    o = nb.node("ShaderNodeOutputMaterial")
    nb.link(mx.outputs[0], o.inputs['Surface'])
    m.surface_render_method = 'BLENDED'
    m.use_backface_culling = True
    _MATS[key] = m
    return m


# ---------------------------------------------------------------- 形状（都画在 XZ 平面上，法线朝 -Y = 朝镜头）
def shp_star(spikes=10, r_in=0.28):
    V, F, Cc = [(0, 0, 0)], [], [(1, 1, 1, 1)]
    rs = random.Random(spikes)
    for k in range(spikes * 2):
        a = math.pi * k / spikes
        r = 1.0 * rs.uniform(0.75, 1.0) if k % 2 == 0 else r_in
        V.append((r * math.cos(a), 0, r * math.sin(a)))
        Cc.append((1, 1, 1, 0.95 if k % 2 == 0 else 1.0))
    for k in range(spikes * 2):
        F.append((0, 1 + k, 1 + (k + 1) % (spikes * 2)))
    return V, F, Cc


def shp_ring(r_in=0.82, seg=40):
    V, F, Cc = [], [], []
    for k in range(seg):
        a = 2 * math.pi * k / seg
        V += [(math.cos(a), 0, math.sin(a)), (r_in * math.cos(a), 0, r_in * math.sin(a))]
        Cc += [(1, 1, 1, 0.2), (1, 1, 1, 1)]
    for k in range(seg):
        k2 = (k + 1) % seg
        F.append((2 * k, 2 * k2, 2 * k2 + 1, 2 * k + 1))
    return V, F, Cc


def shp_disc(seg=28):
    V, F, Cc = [(0, 0, 0)], [], [(1, 1, 1, 1)]
    for k in range(seg):
        a = 2 * math.pi * k / seg
        V.append((math.cos(a), 0, math.sin(a)))
        Cc.append((1, 1, 1, 0))
    for k in range(seg):
        F.append((0, 1 + k, 1 + (k + 1) % seg))
    # 中间再加一圈，让中心更实
    return V, F, Cc


def shp_streak():
    V = [(0, 0, 0), (0.25, 0, 0.5), (1, 0, 0), (0.25, 0, -0.5)]
    return V, [(0, 1, 2, 3)], [(1, 1, 1, 0.0), (1, 1, 1, 1), (1, 1, 1, 0.9), (1, 1, 1, 1)]


def shp_arc(span=200.0, seg=30, r_in=0.72):
    """刀光：头在角度 0，尾巴顺时针拖到 -span；越往尾巴越细越淡。"""
    V, F, Cc = [], [], []
    for k in range(seg + 1):
        u = k / seg
        a = -math.radians(span) * u
        th = (1 - r_in) * (1 - u) ** 0.8
        ro, ri = 1.0, 1.0 - th
        V += [(ro * math.cos(a), 0, ro * math.sin(a)), (ri * math.cos(a), 0, ri * math.sin(a))]
        al = (1 - u) ** 1.4
        Cc += [(1, 1, 1, al), (1, 1, 1, al * 0.4)]
    for k in range(seg):
        F.append((2 * k, 2 * k + 2, 2 * k + 3, 2 * k + 1))
    return V, F, Cc


def shp_hex():
    V, F, Cc = [(0, 0, 0)], [], [(1, 1, 1, 0.22)]
    for k in range(6):
        a = math.pi / 6 + math.pi / 3 * k
        V.append((math.cos(a), 0, math.sin(a)))
        Cc.append((1, 1, 1, 0.5))
    for k in range(6):
        F.append((0, 1 + k, 1 + (k + 1) % 6))
    b = len(V)
    for k in range(6):
        a = math.pi / 6 + math.pi / 3 * k
        V += [(1.08 * math.cos(a), -0.001, 1.08 * math.sin(a)), (0.9 * math.cos(a), -0.001, 0.9 * math.sin(a))]
        Cc += [(1, 1, 1, 1), (1, 1, 1, 1)]
    for k in range(6):
        k2 = (k + 1) % 6
        F.append((b + 2 * k, b + 2 * k2, b + 2 * k2 + 1, b + 2 * k + 1))
    return V, F, Cc


def shp_cube():
    V = [(-.5, -.5, -.5), (.5, -.5, -.5), (.5, .5, -.5), (-.5, .5, -.5), (-.5, -.5, .5), (.5, -.5, .5), (.5, .5, .5), (-.5, .5, .5)]
    F = [(0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7), (4, 5, 6, 7), (3, 2, 1, 0)]
    return V, F, [(1, 1, 1, 1)] * 8


def shp_ico():
    import geom
    V, F = geom.icosphere(2)
    return V, F, [(1, 1, 1, 1)] * len(V)


def shp_cyl(seg=20):
    """沿 +X 的单位长度圆筒（半径 1），两端敞开。"""
    V, F, Cc = [], [], []
    for x in (0.0, 1.0):
        for k in range(seg):
            a = 2 * math.pi * k / seg
            V.append((x, math.cos(a), math.sin(a)))
            Cc.append((1, 1, 1, 1))
    for k in range(seg):
        k2 = (k + 1) % seg
        F.append((k, k2, seg + k2, seg + k))
    return V, F, Cc


def shp_ring_x(seg=32, r_in=0.86):
    """垂直于 X 轴的环（套在光束上）。"""
    V, F, Cc = [], [], []
    for k in range(seg):
        a = 2 * math.pi * k / seg
        V += [(0, math.cos(a), math.sin(a)), (0, r_in * math.cos(a), r_in * math.sin(a))]
        Cc += [(1, 1, 1, 1), (1, 1, 1, 0.3)]
    for k in range(seg):
        k2 = (k + 1) % seg
        F.append((2 * k, 2 * k2, 2 * k2 + 1, 2 * k + 1))
    return V, F, Cc


def shp_ring_flat(seg=40, r_in=0.8):
    """水平的环（二段跳脚下）。"""
    V, F, Cc = [], [], []
    for k in range(seg):
        a = 2 * math.pi * k / seg
        V += [(math.cos(a), math.sin(a), 0), (r_in * math.cos(a), r_in * math.sin(a), 0)]
        Cc += [(1, 1, 1, 1), (1, 1, 1, 0.2)]
    for k in range(seg):
        k2 = (k + 1) % seg
        F.append((2 * k, 2 * k2, 2 * k2 + 1, 2 * k + 1))
    return V, F, Cc


class Pool:
    def __init__(self, coll, name, shape, n, mat):
        V, F, Cc = shape
        self.obs = []
        for k in range(n):
            mb = MeshBuilder()
            mb.add(np.array(V, dtype=float), F, 0, vcolors=np.array(Cc, dtype=float), smooth=False)
            ob = mb.build("%s_%d" % (name, k), [mat], coll)
            ob.visible_shadow = False
            ob.hide_render = True
            ob.rotation_mode = 'XYZ'
            self.obs.append(ob)
        self.used = 0

    def reset(self):
        self.used = 0

    def get(self):
        if self.used >= len(self.obs):
            return None
        ob = self.obs[self.used]
        self.used += 1
        ob.hide_render = False
        return ob

    def finish(self):
        for ob in self.obs[self.used:]:
            if not ob.hide_render:
                ob.hide_render = True


def place(ob, loc, rot_y=0.0, sx=1.0, sz=None, col=(1, 1, 1), a=1.0, rot=None, sy=None):
    if ob is None:
        return
    ob.location = loc
    ob.rotation_euler = rot if rot is not None else (0.0, rot_y, 0.0)
    ob.scale = (sx, sy if sy is not None else sx, sz if sz is not None else sx)
    ob.color = (float(col[0]), float(col[1]), float(col[2]), float(max(0.0, min(1.0, a))))


WHITE = np.array([1.0, 1.0, 1.0, 1.0])
HOT = lin("#FFE9A0")
HIT_SIZE = dict(light=0.42, kick=0.52, throw=0.6, launcher=0.68, smash=0.75, beam=0.42)
SHIELD = lin("#9FE6FF")
DUST = lin("#EADFC6")


class FX:
    def __init__(self, coll, m, tl, colors):
        self.m, self.tl = m, tl
        self.cols = [lin(c) for c in colors]
        fx = mat_fx("M_fx", 2.4)
        fxs = mat_fx("M_fx_soft", 1.4)
        self.star = Pool(coll, "star", shp_star(), 16, fx)
        self.ring = Pool(coll, "ring", shp_ring(), 18, fx)
        self.ringt = Pool(coll, "ringt", shp_ring(r_in=0.9, seg=48), 16, fx)      # 第五轮：命中用的细环
        self.vic_k = [1.0] * len(m.fighters)                                       # render13 按挨打的人亮度覆盖
        self.disc = Pool(coll, "disc", shp_disc(), 60, fxs)
        self.streak = Pool(coll, "streak", shp_streak(), 110, fx)
        self.arc = Pool(coll, "arc", shp_arc(), 10, fx)
        self.hex = Pool(coll, "hex", shp_hex(), 6, fx)
        self.cube = Pool(coll, "cube", shp_cube(), 200, fx)
        self.orb = Pool(coll, "orb", shp_ico(), 24, fx)
        self.puff = Pool(coll, "puff", shp_ico(), 70, mat_smoke())
        self.cyl = Pool(coll, "cyl", shp_cyl(), 4, fx)
        self.ringx = Pool(coll, "ringx", shp_ring_x(), 6, fx)
        self.ringf = Pool(coll, "ringf", shp_ring_flat(), 8, fx)
        # 第八轮：组队脚下光圈、Boss 王冠光圈（形状函数在文件末尾）
        self.tring = Pool(coll, "tring", shp_team_ring(), 8, mat_fx("M_fx_tring", 1.5))
        self.bring = Pool(coll, "bring", shp_crown_ring(), 1, mat_fx("M_fx_bring", 2.0))
        self.pools = [self.ringt, self.star, self.ring, self.disc, self.streak, self.arc, self.hex, self.cube, self.orb, self.puff,
                      self.cyl, self.ringx, self.ringf, self.tring, self.bring]
        bl = bpy.data.lights.new("boss_aura", 'POINT')
        bl.energy = 0.0
        bl.color = (1.0, 0.35, 0.5)
        bl.shadow_soft_size = 0.6
        try:
            bl.use_shadow = False
        except Exception:
            pass
        self.boss_light = bpy.data.objects.new("boss_aura", bl)
        coll.objects.link(self.boss_light)
        self.team_cols, self.boss = None, -1
        # 灯：命中闪光、发力、光束
        self.lights = []
        for k in range(5):
            ld = bpy.data.lights.new("fxl%d" % k, 'POINT')
            ld.energy = 0.0
            ld.shadow_soft_size = 0.4
            try:
                ld.use_shadow = False
            except Exception:
                pass
            ob = bpy.data.objects.new("fxl%d" % k, ld)
            coll.objects.link(ob)
            self.lights.append(ob)
        self.dummy = self._build_dummy(coll)
        self.rs = random.Random(5)

    # ------------------------------------------------------------------ 替身木偶
    def _build_dummy(self, coll):
        P = VK.VPart("dummy", (0.5, 0.5, 0.0))
        wood, dark, band = "#C99A62", "#9C6E42", "#2F6BFF"
        P.box(-1, 2, -1, 2, 0, 5, wood)           # 身子
        P.box(-1, 2, -1, 2, 0, 1, dark)
        P.box(-3, 4, 0, 1, 3, 4, wood)            # 横着的手臂
        P.box(-2, 3, -2, 3, 5, 9, wood)           # 头
        P.box(-2, 3, -2, 3, 8, 9, dark)
        P.box(-1, 2, -1, 2, 4, 5, band)           # 一条主色布带（谁的替身）
        P.face(-1, -2, 7, VK.FRONT, "#3B2B1F").face(1, -2, 7, VK.FRONT, "#3B2B1F")
        ob = RG.build_part(P, coll, "dummy")
        ob.hide_render = True
        return ob

    # ------------------------------------------------------------------ 每帧
    def update(self, f, ctx):
        """ctx：fighters（每人：st、hand、pose）、cam 位置。"""
        for p in self.pools:
            p.reset()
        self.light_use = 0
        tl, m = self.tl, self.m
        gt = tl.frames[f]["gt"]
        self.ctx = ctx
        for e in m.events:
            age = f - e["f"]
            if age < 0 or age > 40:
                continue
            t = e["type"]
            if t == "hit":
                self.hit(e, age)
            elif t == "block":
                self.block(e, age)
            elif t == "hit_dummy":
                self.hit(dict(e, vic=None), age)
            elif t in ("land", "wall"):
                self.dust_land(e, age)
            elif t == "dash":
                self.dash(e, age)
            elif t == "jump2":
                self.airjump(e, age)
            elif t == "tele":
                self.tele(e, age)
            elif t == "sub":
                self.sub_smoke(e, age)
            elif t == "throw":
                self.grab(e, age)
            elif t == "ko":
                self.ko(e, age)
        for i in range(len(m.fighters)):
            self.slashes(i, f, gt)
            self.glow(i, f, gt)
        self.projectiles(f, gt)
        self.beam(f, gt)
        self.dummy_update(f, gt)
        self.runs(f, gt)
        for p in self.pools:
            p.finish()
        for k in range(self.light_use, len(self.lights)):
            self.lights[k].data.energy = 0.0

    def light(self, loc, col, energy):
        if self.light_use >= len(self.lights):
            return
        ob = self.lights[self.light_use]
        self.light_use += 1
        ob.location = loc
        ob.data.color = tuple(col[:3])
        ob.data.energy = energy

    def _pos(self, i, s):
        st = self.m.at(i, s)
        return st

    # ------------------------------------------------------------------ 命中
    def hit(self, e, age):
        m = self.m
        kind = e.get("kind", "light")
        S = HIT_SIZE.get(kind, 0.8)
        a = m.at(e["att"], e["s"])
        if e.get("vic") is not None:
            v = m.at(e["vic"], e["s"])
            vx, vz = v["x"], v["z"]
        else:
            vx, vz = e["x"], e["z"]
        sg = 1.0 if a["x"] >= vx else -1.0
        cx = vx + sg * 0.5
        cz = vz + (0.85 if kind not in ("smash",) else 1.2) + (0.2 if kind == "launcher" else 0.0)
        if kind == "beam":
            cx = vx + 0.35
        y = -0.9
        acol = self.cols[e["att"]]
        rs = random.Random(e["s"] * 7 + 1)
        L = 9 if kind != "beam" else 6
        if age < L:
            u = age / float(L)
            grow = ease_out(min(1.0, age / 2.5))
            fade = 1.0 if age < 3 else max(0.0, 1 - (age - 3) / (L - 3))
            rot = rs.uniform(0, 6.28)
            place(self.disc.get(), (cx, 0.45, cz), 0, S * (1.1 + 0.5 * u), col=mix(HOT, acol, 0.3), a=0.5 * fade)
            place(self.star.get(), (cx, y, cz), rot, S * (0.35 + 0.6 * grow) * (1 - 0.35 * u), col=mix(HOT, acol, 0.25), a=fade)
            place(self.star.get(), (cx, y - 0.02, cz), rot + 0.3, S * (0.2 + 0.32 * grow) * (1 - 0.4 * u), col=WHITE, a=fade)
            if kind != "beam":
                place(self.ring.get(), (cx, y - 0.03, cz), 0, S * (0.3 + 1.5 * ease_out(u)), col=mix(WHITE, acol, 0.3),
                      a=(1 - u) * 0.7)
        # 放射线
        nl = 7 if kind != "beam" else 4
        if age < 8:
            u = age / 8.0
            for k in range(nl):
                ang = rs.uniform(0, 6.28)
                d = S * (0.35 + 1.0 * ease_out(u))
                ln = S * (0.55 * (1 - u) + 0.1)
                px, pz = cx + math.cos(ang) * d, cz + math.sin(ang) * d
                place(self.streak.get(), (px, y - 0.01, pz), -ang, ln, sz=0.09 * S, col=mix(WHITE, acol, 0.5), a=1 - u)
        # 飞散的小方块（方块世界的碎屑）
        nc = {"light": 5, "kick": 7, "throw": 8, "launcher": 10, "smash": 12, "beam": 3}.get(kind, 6)
        if age < 18:
            for k in range(nc):
                ang = rs.uniform(-0.6, 3.74) if sg < 0 else rs.uniform(-0.6, 3.74)
                sp = rs.uniform(0.07, 0.16) * S
                vxx = math.cos(ang) * sp * (-sg)
                vzz = math.sin(ang) * sp + 0.05
                t = age
                px, pz = cx + vxx * t, cz + vzz * t - 0.006 * t * t
                sz = rs.uniform(0.06, 0.11) * S * (1 - age / 20.0)
                c = [WHITE, HOT, acol][k % 3]
                place(self.cube.get(), (px, y + rs.uniform(-0.3, 0.3), pz), 0, sz, col=c, a=1.0,
                      rot=(t * 0.4 + k, t * 0.3, k))
        if age < 6 and kind in ("launcher", "smash", "throw", "kick"):
            self.light((cx, -1.2, cz), HOT, 260 * S * (1 - age / 6.0))

    def block(self, e, age):
        m = self.m
        a, v = m.at(e["att"], e["s"]), m.at(e["vic"], e["s"])
        sg = 1.0 if a["x"] >= v["x"] else -1.0
        cx, cz = v["x"] + sg * 0.58, v["z"] + 0.9
        rs = random.Random(e["s"] * 3 + 2)
        if age < 9:
            u = age / 9.0
            flash = 1.0 if age < 2 else 0.0
            sc = 0.62 * (0.85 + 0.25 * ease_out(u))
            col = mix(SHIELD, WHITE, 0.5 * flash)
            place(self.hex.get(), (cx, -0.75, cz), 0, sc * 0.36, sz=sc * 1.0, col=col, a=0.75 * (1 - u) ** 1.3)
            place(self.disc.get(), (cx, -0.7, cz), 0, 0.45, sz=0.75, col=SHIELD, a=0.3 * (1 - u))
        if age < 7:
            u = age / 7.0
            for k in range(6):
                ang = (rs.uniform(-0.9, 0.9) if sg > 0 else math.pi + rs.uniform(-0.9, 0.9))
                d = 0.15 + 0.8 * ease_out(u)
                px, pz = cx + math.cos(ang) * d, cz + math.sin(ang) * d + 0.1
                place(self.streak.get(), (px, -0.8, pz), -ang, 0.32 * (1 - u) + 0.05, sz=0.05, col=mix(WHITE, SHIELD, 0.3),
                      a=1 - u)

    def grab(self, e, age):
        """第四轮：抓住的一瞬——攻击方主色的收缩环（往里收，表示"抓住"）+ 白星 + 两道交叉的短光。"""
        m = self.m
        v = m.at(e["vic"], e["s"])
        col = self.cols[e["att"]]
        if age < 8:
            u = age / 8.0
            vc = vivid(col)        # 第五轮：细环、主色、小一号
            place(self.ringt.get(), (v["x"], -0.8, v["z"] + 0.95), 0, 0.85 - 0.5 * ease_out(u), col=mix(vc, WHITE, 0.15), a=0.8 * (1 - u))
            place(self.ringt.get(), (v["x"], -0.82, v["z"] + 0.95), 0, 0.35 + 0.4 * u, col=vc, a=0.4 * (1 - u))
        if age < 4:
            k = 1 - age / 4.0
            place(self.star.get(), (v["x"] - 0.2, -0.85, v["z"] + 1.05), 0.4, 0.22 * k + 0.06, col=mix(vivid(col), WHITE, 0.4), a=0.8 * k)
            for q in (0.785, -0.785):
                place(self.streak.get(), (v["x"] - 0.55 * math.cos(q), -0.84, v["z"] + 0.95 - 0.55 * math.sin(q)), -q, 1.1, sz=0.06,
                      col=mix(WHITE, col, 0.3), a=k)
            self.light((v["x"], -1.3, v["z"] + 1.0), mix(HOT, col, 0.4), 260 * k * self.vic_k[e["vic"]])

    def ko(self, e, age):
        v = self.m.at(e["who"], e["s"])
        if age < 20:
            u = age / 20.0
            place(self.ring.get(), (v["x"], -0.9, v["z"] + 0.9), 0, 0.5 + 2.6 * ease_out(u), col=WHITE, a=0.7 * (1 - u))

    # ------------------------------------------------------------------ 尘土
    def puffs(self, x, z, n, size, age, life, seed, spread=0.6, rise=0.25, col=DUST, alpha=0.55, y=-0.3):
        if age >= life:
            return
        rs = random.Random(seed)
        u = age / float(life)
        for k in range(n):
            ang = rs.uniform(0, math.pi)
            d = spread * ease_out(u) * rs.uniform(0.5, 1.0)
            px = x + math.cos(ang) * d * (1 if k % 2 else -1)
            pz = z + 0.12 + rise * ease_out(u) * rs.uniform(0.4, 1.0)
            s = size * rs.uniform(0.55, 1.0) * (0.45 + 0.85 * ease_out(u))
            place(self.puff.get(), (px, y + rs.uniform(-0.4, 0.2), pz), 0, s, sz=s * rs.uniform(0.7, 1.0), col=col,
                  a=alpha * (1 - u) ** 1.5)

    def dust_land(self, e, age):
        if e["type"] == "wall":
            self.puffs(e["x"] + 0.3, e["z"] - 0.3, 6, 0.5, age, 22, e["s"], spread=0.6, rise=0.5, col=lin("#E4DCCB"))
            if age < 8:
                u = age / 8.0
                place(self.star.get(), (e["x"] + 0.15, -0.9, e["z"] + 0.4), 0.2, 1.1 * (0.5 + 0.5 * u), col=HOT, a=1 - u)
            return
        st = self.m.at(e["who"], e["s"])
        big = e.get("kind") in ("slam", "down")
        if e.get("kind") == "slam":       # 第四轮：下砸落地——地面冲击波两圈 + 落点一闪 + 往两边崩的碎石
            sf = self.m.surface_below(st["x"], st["z"] + 0.1)
            col = self.cols[e["who"]]
            rs = random.Random(e["s"] * 13 + 5)
            if age < 14:
                u = age / 14.0
                place(self.ringf.get(), (st["x"], 0.0, sf + 0.04), 0, 0.4 + 2.6 * ease_out(u), col=mix(WHITE, col, 0.2), a=0.5 * (1 - u) ** 1.8,
                      rot=(0, 0, 0))
                place(self.ringf.get(), (st["x"], 0.0, sf + 0.05), 0, 0.3 + 1.6 * ease_out(u), col=mix(DUST, col, 0.35), a=0.55 * (1 - u),
                      rot=(0, 0, 0))
            if age < 3:
                k = (1.0, 0.7, 0.3)[age]
                place(self.star.get(), (st["x"], -0.6, sf + 0.1), 0.0, 1.0, sz=0.32, col=mix(HOT, col, 0.3), a=0.6 * k)
                self.light((st["x"], -1.2, sf + 0.4), HOT, 260 * k)
            if age < 16:
                for k in range(10):
                    sgn = -1 if k % 2 else 1
                    sp = rs.uniform(0.06, 0.14)
                    t = age
                    px = st["x"] + sgn * sp * t * rs.uniform(0.8, 1.6)
                    pz = sf + rs.uniform(0.12, 0.24) * t - 0.012 * t * t
                    if pz < sf:
                        continue
                    place(self.cube.get(), (px, rs.uniform(-0.6, 0.2), pz), 0, rs.uniform(0.05, 0.1) * (1 - t / 18.0),
                          col=mix(DUST, WHITE, 0.3) if k % 3 else col, a=1.0, rot=(t * 0.4 + k, t * 0.3, k))
        self.puffs(st["x"], self.m.surface_below(st["x"], st["z"] + 0.1), 6 if big else 4, 0.42 if big else 0.28, age,
                   22 if big else 16, e["s"] * 11 + e["who"], spread=1.0 if big else 0.55, rise=0.35 if big else 0.18)

    def dash(self, e, age):
        st = self.m.at(e["who"], e["s"])
        self.puffs(st["x"] - st["face"] * 0.3, 0.0, 4, 0.3, age, 16, 99, spread=0.5, rise=0.2)

    def runs(self, f, gt):
        """跑步时每一步踢起一小撮土；冲刺时身后几道速度线。"""
        m = self.m
        for i in range(len(m.fighters)):
            for back in range(0, 14):
                s = int(gt) - back
                if s < 0:
                    break
                st = m.st[i][s]
                if st.act == "run" and st.t % 6 == 3:
                    age = (gt - s)
                    self.puffs(st.x - st.face * 0.2, st.z, 2, 0.18, age, 12, s * 5 + i, spread=0.25, rise=0.12, alpha=0.4)
            st = m.at(i, gt)
            if st["act"] == "dash" and 1 <= st["t"] <= st["dur"] - 2:
                rs = random.Random(int(gt) * 3 + i)
                for k in range(6):
                    zz = st["z"] + rs.uniform(0.2, 1.5)
                    xx = st["x"] - st["face"] * rs.uniform(0.7, 1.6)
                    place(self.streak.get(), (xx, -0.7, zz), 0.0 if st["face"] > 0 else math.pi, rs.uniform(0.6, 1.2),
                          sz=0.035, col=WHITE, a=0.75)

    def airjump(self, e, age):
        st = self.m.at(e["who"], e["s"])
        if age < 10:
            u = age / 10.0
            place(self.ringf.get(), (st["x"], 0.0, st["z"] - 0.05), 0, 0.3 + 0.9 * ease_out(u), col=WHITE, a=(1 - u) * 0.9,
                  rot=(0.0, 0.0, 0.0))
            for k in range(4):
                place(self.streak.get(), (st["x"] + (k - 1.5) * 0.22, -0.5, st["z"] - 0.2 - 0.6 * u), math.pi / 2,
                      0.5 * (1 - u), sz=0.04, col=WHITE, a=1 - u)

    # ------------------------------------------------------------------ 瞬身、替身
    def tele(self, e, age):
        col = mix(self.cols[e["who"]], WHITE, 0.5)
        for (x, z, a0) in ((e["x0"], e["z0"], 0), (e["x1"], e["z1"], 3)):
            ag = age - a0
            if 0 <= ag < 10:
                u = ag / 10.0
                place(self.streak.get(), (x, -0.6, z + 0.9), math.pi / 2, 2.6 * (1 - 0.5 * u), sz=0.5 * (1 - u) + 0.05,
                      col=col, a=(1 - u))
                place(self.ring.get(), (x, -0.62, z + 0.9), 0, 0.4 + 1.0 * ease_out(u), col=col, a=1 - u)
                place(self.disc.get(), (x, -0.55, z + 0.9), 0, 1.0, sz=1.5, col=col, a=0.5 * (1 - u))
                rs = random.Random(int(x * 10) + 3)
                for k in range(8):
                    px = x + rs.uniform(-0.5, 0.5)
                    pz = z + rs.uniform(0.0, 1.4) + 0.08 * ag
                    place(self.cube.get(), (px, -0.5 + rs.uniform(-0.3, 0.3), pz), 0, 0.07 * (1 - u), col=col, a=1,
                          rot=(ag * 0.3, k, ag * 0.2))
        if 0 <= age < 3:      # 连线：一道淡淡的光从原地划到目的地
            x0, z0, x1, z1 = e["x0"], e["z0"] + 0.9, e["x1"], e["z1"] + 0.9
            ang = math.atan2(z1 - z0, x1 - x0)
            L = math.hypot(x1 - x0, z1 - z0)
            place(self.streak.get(), (x0, -0.6, z0), -ang, L, sz=0.12, col=col, a=0.6 * (1 - age / 3.0))

    def sub_smoke(self, e, age):
        self.puffs(e["x0"], e["z0"] + 0.25, 16, 0.42, age, 26, 77, spread=1.1, rise=1.1, col=lin("#DCD8CF"), alpha=0.45,
                   y=-0.35)
        self.puffs(e["x1"], e["z1"] + 0.25, 10, 0.36, age - 3, 22, 78, spread=0.8, rise=0.8, col=lin("#DCD8CF"), alpha=0.45,
                   y=-0.35)

    def dummy_update(self, f, gt):
        subs = [e for e in self.m.events if e["type"] == "sub"]
        hd = [e for e in self.m.events if e["type"] == "hit_dummy"]
        ob = self.dummy
        if not subs:
            return
        e = subs[0]
        s0 = e["s"] + 1
        s_hit = hd[0]["s"] if hd else s0 + 6
        s_end = s_hit + 24
        if gt < s0 or gt > s_end:
            ob.hide_render = True
            return
        ob.hide_render = False
        S = RG.CHAR_SCALE * 1.05
        x, z, rot = e["x0"], e["z0"], 0.0
        sg = -1.0 if self.m.at(hd[0]["att"], s_hit)["x"] > e["x0"] else 1.0
        if gt > s_hit:
            t = gt - s_hit
            T = 11.0
            if t < T:
                u = t / T
                x = e["x0"] + sg * 1.9 * u
                z = e["z0"] + 4 * 0.9 * u * (1 - u)
                rot = -sg * 4.4 * u
            else:
                x = e["x0"] + sg * 1.9
                rot = -sg * 4.4
                z = 0.25
        ob.location = (x, 0.1, z + (0.0 if gt <= s_hit else 0.25))
        ob.rotation_euler = (0, rot, 0)
        ob.scale = (S, S, S)
        k = max(0.0, (gt - (s_end - 5)) / 5.0)
        ob.color = (1, 1, 1, 1.0 - 0.0 * k)
        if k > 0:
            ob.scale = (S * (1 - k), S * (1 - k), S * (1 - k))
            self.puffs(x, 0.1, 5, 0.4, (gt - (s_end - 5)) * 1.5, 14, 55, spread=0.4, rise=0.4, col=lin("#F4F1EA"), alpha=0.7)

    # ------------------------------------------------------------------ 出招的刀光 / 拳风
    ARCS = {
        # 动作: (开始 t, 结束 t, 圆心(前, 上), 半径, 起角, 终角, 粗细, 是否用直线拳风)
        "l1": (3, 7, (0.55, 0.95), 0.0, 0, 0, 0.0, True),
        "l2": (3, 7, (0.55, 0.92), 0.0, 0, 0, 0.0, True),
        "l3": (3, 9, (0.15, 0.7), 0.85, -70, 55, 0.3, False),
        "launcher": (3, 10, (0.35, 0.8), 0.95, -95, 95, 0.35, False),
        "air_down": (2, 9, (0.25, 0.75), 0.95, 115, -50, 0.35, False),
        "throw": (10, 16, (0.0, 0.9), 1.0, 150, 10, 0.3, False),
    }

    def slashes(self, i, f, gt):
        st = self.m.at(i, gt)
        a = self.ARCS.get(st["act"])
        if not a or not st["vis"]:
            return
        t0, t1, (cf, cu), r, ang0, ang1, th, punch = a
        t = st["t"]
        if not (t0 <= t <= t1):
            return
        u = (t - t0) / float(t1 - t0)
        face = st["face"]
        col = mix(WHITE, self.cols[i], 0.35)
        if punch:
            # 一道沿出拳方向的拳风：从肩前往外冲，越来越淡
            x = st["x"] + face * (cf + 0.25 * ease_out(u))
            z = st["z"] + cu
            ln = 0.9 * (1 - u) + 0.2
            for k, dz in enumerate((0.0, 0.16, -0.14)):
                place(self.streak.get(), (x - face * ln * (0.6 if k else 0.4), -0.85, z + dz), 0.0 if face > 0 else math.pi,
                      ln * (1.0 if k == 0 else 0.6), sz=0.07 if k == 0 else 0.035, col=col, a=(1 - u) * (1.0 if k == 0 else 0.6))
            return
        # 弧形刀光：弧的网格头在角度 0、尾巴往顺时针拖（= 逆时针挥）；顺时针挥就把网格上下镜像
        head = ang0 + (ang1 - ang0) * ease_out(min(1.0, u * 1.6))
        ccw = ang1 > ang0
        H = head if face > 0 else 180.0 - head
        if face < 0:
            ccw = not ccw
        cx = st["x"] + face * cf
        cz = st["z"] + cu
        place(self.arc.get(), (cx, -0.8, cz), -math.radians(H), r, sz=(r if ccw else -r), col=col, a=(1 - u) ** 0.7)

    # ------------------------------------------------------------------ 发力的光（气功、大招蓄力）
    def glow(self, i, f, gt):
        c = self.ctx["fighters"][i]
        p = c.get("pose")
        if not p or p.get("glow", 0) <= 0.01 or not c["st"]["vis"]:
            return
        hn, hf = c["hand"].get("near"), c["hand"].get("far")
        if hn is None:
            return
        pos = (hn + hf) / 2
        g = p["glow"]
        fl = 0.85 + 0.15 * math.sin(f * 1.7)
        col = self.cols[i]
        place(self.orb.get(), (pos.x, pos.y - 0.25, pos.z), 0, 0.1 * g * fl, col=WHITE, a=1.0)
        place(self.disc.get(), (pos.x, pos.y - 0.3, pos.z), 0, 0.36 * g * fl, col=mix(col, HOT, 0.4), a=0.7 * g)
        act = c["st"]["act"]
        if act == "super_charge" or (act == "super_fire" and c["st"]["t"] < 24):
            st = c["st"]
            rs = random.Random(i)
            # 身上一圈往上飘的光块 + 身后的光晕
            place(self.disc.get(), (st["x"], 0.6, st["z"] + 0.9), 0, 1.5, sz=1.9, col=mix(col, HOT, 0.3), a=0.28)
            for k in range(14):
                ph = (f * 0.06 + rs.random()) % 1.0
                px = st["x"] + rs.uniform(-0.8, 0.8)
                pz = st["z"] + ph * 2.2
                place(self.cube.get(), (px, rs.uniform(-0.6, 0.4), pz), 0, 0.07 * (1 - ph), col=mix(col, HOT, 0.5), a=1.0,
                      rot=(f * 0.2 + k, k, 0))
            for k in range(2):
                ph = (f / 14.0 + k * 0.5) % 1.0
                place(self.ringf.get(), (st["x"], 0.0, st["z"] + 0.03), 0, 0.4 + 1.1 * ph, col=mix(col, HOT, 0.4),
                      a=(1 - ph) * 0.8, rot=(0, 0, 0))
            self.light((st["x"], 0.9, st["z"] + 1.6), mix(col, HOT, 0.3), 260)
        else:
            self.light((pos.x, pos.y - 0.2, pos.z - 0.3), mix(col, HOT, 0.4), 30 * g)

    # ------------------------------------------------------------------ 气功波
    def projectiles(self, f, gt):
        for p in self.m.projs:
            col = self.cols[p["owner"]]
            age_f = f - p["f0"]
            if p["s0"] <= gt <= p["s1"]:
                a = gt - p["s0"]
                x, z = p["x0"] + p["vx"] * a, p["z0"] + p.get("vz", 0) * a
                d = 1 if p["vx"] > 0 else -1
                fl = 0.9 + 0.1 * math.sin(f * 2.3)
                place(self.orb.get(), (x, -0.05, z), 0, 0.17 * fl, col=WHITE, a=1)
                place(self.orb.get(), (x, -0.02, z), 0, 0.28 * fl, col=mix(col, HOT, 0.35), a=0.75)
                place(self.disc.get(), (x, -0.4, z), 0, 0.75 * fl, col=mix(col, HOT, 0.3), a=0.75)
                for k in range(6):                         # 拖尾
                    q = (k + 1) / 7.0
                    place(self.disc.get(), (x - d * q * 1.4, -0.38 + 0.01 * k, z), 0, 0.42 * (1 - q) + 0.06,
                          col=mix(col, HOT, 0.2), a=0.5 * (1 - q))
                for k in range(5):                          # 绕着转的小方块
                    ang = f * 0.5 + k * 1.256
                    place(self.cube.get(), (x + 0.36 * math.cos(ang) - d * 0.1 * k, -0.1 + 0.36 * math.sin(ang) * 0.5,
                                            z + 0.36 * math.sin(ang)), 0, 0.07, col=mix(col, HOT, 0.5), a=1,
                          rot=(f * 0.3, k, f * 0.2))
                self.light((x, -0.8, z), mix(col, HOT, 0.4), 140)
            if 0 <= age_f < 8:                              # 出手的闪光
                u = age_f / 8.0
                place(self.star.get(), (p["x0"] - 0.1 * (1 if p["vx"] > 0 else -1), -0.7, p["z0"]), 0.3, 0.7 * (1 - u) + 0.2,
                      col=mix(col, HOT, 0.4), a=1 - u)
                place(self.ring.get(), (p["x0"], -0.72, p["z0"]), 0, 0.3 + 0.7 * u, col=WHITE, a=1 - u)
            age_e = f - p["f1"]
            if 0 <= age_e < 12:                             # 散掉
                x = p["x0"] + p["vx"] * (p["s1"] - p["s0"])
                u = age_e / 12.0
                place(self.ring.get(), (x, -0.7, p["z0"]), 0, 0.3 + 0.9 * ease_out(u), col=mix(col, HOT, 0.4), a=1 - u)
                rs = random.Random(3)
                for k in range(8):
                    ang = rs.uniform(0, 6.28)
                    dd = 0.9 * ease_out(u)
                    place(self.cube.get(), (x + math.cos(ang) * dd, -0.6, p["z0"] + math.sin(ang) * dd), 0, 0.08 * (1 - u),
                          col=mix(col, HOT, 0.5), a=1, rot=(age_e * 0.3, k, 0))

    # ------------------------------------------------------------------ 大招光束
    def beam(self, f, gt):
        for e in self.m.events:
            if e["type"] != "beam":
                continue
            s0, s1 = e["s"], e["s1"]
            if not (s0 <= gt <= s1 + 6):
                continue
            col = self.cols[e["who"]]
            c = self.ctx["fighters"][e["who"]]
            hn, hf = c["hand"].get("near"), c["hand"].get("far")
            x0 = (hn.x + hf.x) / 2 if hn is not None else e["x0"]
            z0 = (hn.z + hf.z) / 2 if hn is not None else e["z0"]
            x1 = e["x1"]
            t = gt - s0
            # 光头 2 步内打到墙；宽度先涨、中间抖、最后收
            reach = min(1.0, t / 2.5)
            xe = x0 + (x1 - x0) * reach
            w = min(1.0, t / 3.0) * (1.0 if gt < s1 - 4 else max(0.0, (s1 + 2 - gt) / 6.0))
            w *= 1.0 + 0.08 * math.sin(f * 2.7) + 0.05 * math.sin(f * 5.1)
            if gt > s1 + 2:
                w = 0.0
            L = abs(xe - x0)
            d = -1 if x1 < x0 else 1
            if w > 0.01 and L > 0.05:
                ang = math.pi if d < 0 else 0.0
                for (r, cc, al) in ((0.15, WHITE, 1.0), (0.28, mix(HOT, WHITE, 0.3), 0.7), (0.48, mix(col, HOT, 0.35), 0.35),
                                    (0.72, col, 0.14)):
                    place(self.cyl.get(), (x0, 0.0, z0), 0, L, sz=r * w, sy=r * w, col=cc, a=al, rot=(0, 0, ang))
                for k in range(5):
                    ph = (f * 0.07 + k / 5.0) % 1.0
                    place(self.ringx.get(), (x0 + d * L * ph, 0.0, z0), 0, 1.0, sz=0.7 * w * (1 - 0.3 * ph),
                          sy=0.7 * w * (1 - 0.3 * ph), col=mix(col, HOT, 0.5), a=0.6 * (1 - ph))
                # 手上的光、墙上的光
                place(self.star.get(), (x0, -0.95, z0), f * 0.3, 0.5 * w + 0.15, col=mix(HOT, WHITE, 0.4), a=0.85)
                place(self.disc.get(), (x0, -0.9, z0), 0, 1.0 * w, col=mix(col, HOT, 0.4), a=0.55)
                if reach >= 1.0:
                    place(self.star.get(), (x1 + 0.2, -0.95, z0), -f * 0.3, 1.5 * w, col=HOT, a=1)
                    place(self.disc.get(), (x1 + 0.2, -0.9, z0), 0, 2.6 * w, col=mix(col, HOT, 0.4), a=0.85)
                    rs = random.Random(f)
                    for k in range(8):
                        ang2 = rs.uniform(-1.2, 1.2) + (0 if d < 0 else math.pi)
                        dd = rs.uniform(0.4, 1.8)
                        place(self.cube.get(), (x1 + 0.3 + math.cos(ang2) * dd * 0.6, rs.uniform(-0.8, 0.5),
                                                z0 + math.sin(ang2) * dd), 0, rs.uniform(0.06, 0.13), col=[HOT, WHITE, col][k % 3],
                              a=1, rot=(k, f * 0.3, 0))
                # 光束下面地上被吹起的土
                rs = random.Random(f // 2)
                for k in range(5):
                    px = x0 + d * rs.uniform(0.5, L)
                    place(self.puff.get(), (px, rs.uniform(-0.8, 0.6), 0.15), 0, rs.uniform(0.25, 0.45),
                          col=DUST, a=0.35 * w)
                self.light((x0 + d * 0.8, -1.2, z0), mix(col, HOT, 0.4), 900 * w)
                self.light((x0 + d * L * 0.5, -1.5, z0), mix(col, HOT, 0.4), 1600 * w)
                self.light((x1 + 0.6, -1.0, z0), mix(col, HOT, 0.4), 900 * w)

    # ================================================================== 第二轮（11-30）：读引擎回放的特效
    # 原则：火花小一号、半透明、亮芯放在人身后一点，不盖住挨打的人；分量靠冲击环、放射线、碎屑、地面冲击波、震屏和顿帧给。
    HIT2 = dict(light=0.36, kick=0.44, heavy=0.52, launcher=0.46, smash=0.56, throw=0.46, wave=0.46, boom=0.6, super=0.46,
                beam=0.3)
    BIG = ("heavy", "launcher", "smash", "boom", "super", "throw")

    def update(self, f, ctx):
        for p in self.pools:
            p.reset()
        self.light_use = 0
        tl, m = self.tl, self.m
        gt = tl.frames[f]["gt"]
        self.ctx = ctx
        for e in m.events:
            age = f - e.get("f", -999)
            if age < 0 or age > 40:
                continue
            t = e["type"]
            fn = {"hit": self.hit, "block": self.block, "land": self.dust_land, "wall": self.dust_land, "dash": self.dash,
                  "jump2": self.airjump, "tele": self.tele, "sub": self.sub_smoke, "throw": self.grab, "ko": self.ko,
                  "counter": self.counter_fx, "reflect": self.reflect_fx, "clash": self.clash_fx, "strike": self.strike_fx,
                  "catch": self.catch_fx, "boom": self.boom_fx, "erupt": self.erupt_fx, "mine": self.mine_drop,
                  "jump": self.jump_fx, "wave": self.wave_flash, "waveend": self.wave_end, "break": self.break_fx,
                  "hit_dummy": lambda e2, a2: self.hit(dict(e2, vic=None), a2)}.get(t)
            if fn is not None:
                fn(e, age)
        for i in range(len(m.fighters)):
            self.slashes2(i, f, gt)
            self.glow(i, f, gt)
            self.dizzy_fx(i, f, gt)
            self.fade_fx(i, f, gt)
        self.team_marks(f, gt)
        self.projectiles(f, gt)
        self.objects(f, gt)
        self.beam(f, gt)
        if any(e["type"] == "sub" for e in m.events) and m.objs is None:
            self.dummy_update(f, gt)
        self.runs(f, gt)
        for p in self.pools:
            p.finish()
        for k in range(self.light_use, len(self.lights)):
            self.lights[k].data.energy = 0.0

    def hit(self, e, age):
        """第五轮（在第四轮基础上收）：命中光不再是一团白——
        0～1 帧：攻击方主色的拉长尖星 + 很小的白芯（只第 0 帧）+ 背后一圈淡主色光晕；
        0～3 帧（重击 0～5）：一道细、小的主色冲击环；0～5 帧：一束朝打击方向射出的主色火花线；碎屑主色为主、带重力；
        重击另加：第二道细环、挨打的人脚下地面冲击波 + 扬土。闪光灯按挨打的人亮度减（白色系不过曝）。"""
        m = self.m
        kind = e.get("kind", "light")
        S = self.HIT2.get(kind, 0.4)
        big = kind in self.BIG
        vk = 1.0
        if e.get("vic") is not None and "x" in e:
            cx, cz = e["x"], e["z"]
            v = m.at(e["vic"], e["s"])
            a = m.at(e["att"], e["s"])
            sg = 1.0 if a["x"] >= v["x"] else -1.0
            # 火花往攻击方那一侧挪一点，别正好压在脸上
            cx = cx * 0.55 + (v["x"] + sg * 0.5) * 0.45
            cz = min(cz, v["z"] + 1.5)
            vk = self.vic_k[e["vic"]] if e["vic"] < len(self.vic_k) else 1.0
        else:
            cx, cz, sg = e["x"], e["z"], 1.0
        acol = self.cols[e["att"]] if e.get("att") is not None else WHITE
        vc = vivid(acol)
        rs = random.Random(e["s"] * 7 + 1)
        y = -0.55
        # 打击方向：从攻击方指向挨打的人；挑飞往上斜、下砸往下斜
        up = {"launcher": 0.9, "smash": -0.7, "throw": 0.3}.get(kind, rs.uniform(-0.15, 0.25))
        dang = math.atan2(up, -sg)
        # 1) 主色尖星 + 小白芯（前 2 帧）
        if age < 2 and kind != "throw":          # 投：抓取那一下 grab() 已经闪过
            k = (1.0, 0.45)[age]
            sk = S * (1.15 if big else 0.9)
            place(self.star.get(), (cx, y, cz), -dang, sk * 1.25, sz=sk * 0.42, col=mix(vc, HOT, 0.25), a=0.9 * k)
            if age == 0:
                place(self.star.get(), (cx, y - 0.02, cz), -dang + 0.2, sk * 0.55, sz=sk * 0.2, col=WHITE, a=0.85)
            place(self.disc.get(), (cx, y - 0.03, cz), 0, sk * 0.22, col=mix(HOT, vc, 0.4), a=0.8 * k)
            place(self.disc.get(), (cx, 0.5, cz), 0, S * 1.05, col=vc, a=0.26 * k)
        # 2) 细、小、主色的冲击环（很快收）
        L = 4 if not big else 6
        if age < L:
            u = age / float(L)
            place(self.ringt.get(), (cx, y - 0.03, cz), 0, S * (0.28 + (0.85 if big else 0.7) * ease_out(u)), sz=None,
                  col=mix(vc, WHITE, 0.15), a=0.95 * (1 - u) ** 1.3)
            if big:
                place(self.ringt.get(), (cx, y - 0.04, cz), 0, S * (0.2 + 1.15 * ease_out(u * 0.85)), col=vc, a=0.5 * (1 - u) ** 1.2)
        # 3) 朝打击方向射出的火花线（主色为主）
        nl = 5 if not big else 9
        if age < 6:
            u = age / 6.0
            for k in range(nl):
                ang = dang + rs.uniform(-0.85, 0.85) * (1.0 if k % 3 else 0.4)
                d = S * (0.3 + (2.2 if big else 1.6) * ease_out(u)) * rs.uniform(0.8, 1.15)
                ln = S * ((1.3 if big else 0.95) * (1 - u) ** 1.3 + 0.08) * rs.uniform(0.7, 1.2)
                px, pz = cx + math.cos(ang) * d, cz + math.sin(ang) * d
                place(self.streak.get(), (px, y - 0.01, pz), -ang, ln, sz=0.045 * S, col=mix(vc, HOT, 0.35 if k % 2 else 0.1),
                      a=0.95 * (1 - u))
        # 4) 碎屑：朝挨打一侧飞、带重力
        nc = {"light": 4, "kick": 6, "heavy": 10, "launcher": 9, "smash": 12, "boom": 10, "super": 7}.get(kind, 5)
        if age < 16:
            for k in range(nc):
                ang = dang + rs.uniform(-1.1, 1.1)
                sp = rs.uniform(0.08, 0.2) * S * 1.4
                vxx = math.cos(ang) * sp
                vzz = math.sin(ang) * sp + 0.05
                t = age
                px, pz = cx + vxx * t, cz + vzz * t - 0.006 * t * t
                sz = rs.uniform(0.05, 0.09) * S * 1.3 * (1 - age / 18.0)
                c = [vc, HOT, vc][k % 3]
                place(self.cube.get(), (px, y + rs.uniform(-0.3, 0.3), pz), 0, sz, col=c, a=1.0, rot=(t * 0.4 + k, t * 0.3, k))
        # 5) 重击：挨打的人脚下地面冲击波 + 扬土
        if big and e.get("vic") is not None:
            v = m.at(e["vic"], e["s"])
            sf = m.surface_below(v["x"], v["z"] + 0.1)
            if v["z"] - sf < 0.6 and age < 12:
                u = age / 12.0
                place(self.ringf.get(), (v["x"], 0.0, sf + 0.04), 0, 0.3 + 1.7 * ease_out(u), col=mix(vc, WHITE, 0.2), a=0.5 * (1 - u) ** 1.8,
                      rot=(0, 0, 0))
                place(self.ringf.get(), (v["x"], 0.0, sf + 0.05), 0, 0.2 + 1.1 * ease_out(u), col=mix(DUST, vc, 0.3), a=0.45 * (1 - u),
                      rot=(0, 0, 0))
            self.puffs(v["x"] - sg * 0.3, sf, 6, 0.34, age, 22, e["s"] * 3 + 1, spread=1.1, rise=0.32, alpha=0.45)
        if age < 3:
            self.light((cx, -1.3, cz), mix(vc, HOT, 0.4), (220 if big else 150) * S * vk * (1 - age / 3.0) ** 1.5)

    def block(self, e, age):
        """第四轮：防住 = 青白色、"叮"一下的硬火花：接触点一个小白星（2 帧）+ 细长六角盾一闪 + 一束往攻击方弹回去、带重力的火星。"""
        m = self.m
        a, v = m.at(e["att"], e["s"]), m.at(e["vic"], e["s"])
        sg = 1.0 if a["x"] >= v["x"] else -1.0
        cx, cz = (e["x"], e["z"]) if "x" in e else (v["x"] + sg * 0.58, v["z"] + 0.9)
        cx = cx * 0.5 + (v["x"] + sg * 0.55) * 0.5
        rs = random.Random(e["s"] * 3 + 2)
        if age < 2:
            k = (1.0, 0.5)[age]
            place(self.star.get(), (cx, -0.66, cz), rs.uniform(0, 3), 0.3, sz=0.42, col=WHITE, a=k)
            place(self.disc.get(), (cx, -0.6, cz), 0, 0.42, col=mix(SHIELD, WHITE, 0.5), a=0.8 * k)
        if age < 8:
            u = age / 8.0
            sc = 0.55 * (0.9 + 0.2 * ease_out(u))
            col = mix(SHIELD, WHITE, 0.6 if age < 2 else 0.1)
            place(self.hex.get(), (cx, -0.6, cz), 0, sc * 0.34, sz=sc * 1.0, col=col, a=0.75 * (1 - u) ** 1.6)
        if age < 12:
            for k in range(9):
                ang = (rs.uniform(-0.25, 1.1) if sg > 0 else math.pi - rs.uniform(-0.25, 1.1))
                sp = rs.uniform(0.09, 0.17)
                t = age
                px = cx + math.cos(ang) * sp * t
                pz = cz + math.sin(ang) * sp * t - 0.007 * t * t
                vz = math.sin(ang) * sp - 0.014 * t
                va = math.atan2(vz, math.cos(ang) * sp)
                place(self.streak.get(), (px, -0.65, pz), -va + math.pi, 0.16 * (1 - t / 12.0) + 0.04, sz=0.03,
                      col=mix(WHITE, SHIELD if k % 2 else HOT, 0.35), a=(1 - t / 12.0))
        if age < 3:
            self.light((cx, -1.2, cz), SHIELD, 160 * (1 - age / 3.0))

    def ko(self, e, age):
        v = self.m.at(e["who"], e["s"])
        # 第五轮：细环、小一号、带击倒方主色；闪光灯按被打倒的人亮度减（白色系不过曝）
        kc = vivid(self.cols[e["killer"]]) if e.get("killer") is not None and e.get("killer", -1) >= 0 else HOT
        vk = self.vic_k[e["who"]] if e["who"] < len(self.vic_k) else 1.0
        if age < 10:
            u = age / 10.0
            place(self.ringt.get(), (v["x"], -0.7, v["z"] + 0.9), 0, 0.35 + 1.0 * ease_out(u), col=mix(kc, WHITE, 0.2), a=0.8 * (1 - u))
            place(self.ringt.get(), (v["x"], -0.72, v["z"] + 0.9), 0, 0.25 + 0.65 * ease_out(u), col=mix(kc, HOT, 0.4), a=0.5 * (1 - u))
        if age < 5:
            self.light((v["x"], -1.5, v["z"] + 1.0), mix(kc, HOT, 0.5), 650 * vk * (1 - age / 5.0))

    # ---------------------------------------------------------------- 招式的刀光（按引擎三段）
    ARC2 = {
        # 动作: (圆心(前, 上), 半径, 起角, 终角, 是否直线拳风)
        "l1": ((0.55, 1.0), 0.0, 0, 0, True), "l2": ((0.55, 0.98), 0.0, 0, 0, True), "heavy": ((0.6, 0.95), 0.0, 0, 0, True),
        "counter_strike": ((0.6, 1.0), 0.0, 0, 0, True),
        "l3": ((0.15, 0.7), 0.95, -70, 55, False), "launcher": ((0.35, 0.8), 1.05, -95, 100, False),
        "air_kick": ((0.2, 0.5), 0.95, -60, 40, False), "air_heavy": ((0.25, 0.75), 1.05, 120, -60, False),
        "rush": ((0.4, 0.95), 1.3, 40, -25, False),
    }

    def slashes2(self, i, f, gt):
        st = self.m.at(i, gt)
        if st.get("ph") is None or st["act"] not in self.ARC2:
            return self.slashes(i, f, gt)
        if not st["vis"]:
            return
        (cf, cu), r, ang0, ang1, punch = self.ARC2[st["act"]]
        s, a, _ = st["ph"]
        t0, t1 = s - 0.6, s + min(a, 6) + 3
        if st["act"] == "counter_strike":
            t0, t1 = 0.5, 6
        t = st["t"]
        if not (t0 <= t <= t1):
            return
        u = (t - t0) / float(t1 - t0)
        face = st["face"]
        col = mix(WHITE, self.cols[i], 0.4)
        big = st["act"] in ("heavy", "rush", "counter_strike", "launcher")
        if punch:
            x = st["x"] + face * (cf + 0.3 * ease_out(u))
            z = st["z"] + cu
            ln = (1.3 if big else 0.9) * (1 - u) + 0.2
            for k, dz in enumerate((0.0, 0.2)[:2 if big else 1]):      # 第三轮：拳风只留 1～2 道（原来 3～5 道太乱）
                place(self.streak.get(), (x - face * ln * (0.6 if k else 0.4), -0.75, z + dz), 0.0 if face > 0 else math.pi,
                      ln * (1.0 if k == 0 else 0.6), sz=(0.09 if big else 0.07) if k == 0 else 0.035, col=col,
                      a=(1 - u) * (1.0 if k == 0 else 0.55))
            if big and u < 0.5:      # 拳头前面一圈小冲击
                place(self.ring.get(), (x + face * 0.2, -0.76, z), 0, 0.2 + 0.5 * u, sz=0.35 + 0.9 * u, col=col, a=0.8 * (1 - 2 * u))
            return
        head = ang0 + (ang1 - ang0) * ease_out(min(1.0, u * 1.6))
        ccw = ang1 > ang0
        H = head if face > 0 else 180.0 - head
        if face < 0:
            ccw = not ccw
        place(self.arc.get(), (st["x"] + face * cf, -0.7, st["z"] + cu), -math.radians(H), r, sz=(r if ccw else -r), col=col,
              a=0.7 * (1 - u) ** 0.9)

    # ---------------------------------------------------------------- 技能物件（逐步跟引擎）
    def objects(self, f, gt):
        m = self.m
        if not m.objs:
            return
        for o in m.objs_at(gt):
            k, own = o["kind"], o["owner"]
            col = self.cols[own]
            if k == 1:                                   # 气功波
                x, z = o["x"], o["z"]
                d = 1 if o["vx"] > 0 else -1
                fl = 0.9 + 0.1 * math.sin(f * 2.3)
                place(self.orb.get(), (x, -0.05, z), 0, 0.2 * fl, col=WHITE, a=1)
                place(self.orb.get(), (x, -0.02, z), 0, 0.33 * fl, col=mix(col, HOT, 0.35), a=0.7)
                place(self.disc.get(), (x, -0.4, z), 0, 0.85 * fl, col=mix(col, HOT, 0.3), a=0.7)
                for q in range(7):
                    qq = (q + 1) / 8.0
                    place(self.disc.get(), (x - d * qq * 1.8, -0.38 + 0.01 * q, z), 0, 0.46 * (1 - qq) + 0.06,
                          col=mix(col, HOT, 0.2), a=0.5 * (1 - qq))
                for q in range(5):
                    ang = f * 0.5 + q * 1.256
                    place(self.cube.get(), (x + 0.4 * math.cos(ang) - d * 0.12 * q, -0.1, z + 0.4 * math.sin(ang)), 0, 0.07,
                          col=mix(col, HOT, 0.5), a=1, rot=(f * 0.3, q, f * 0.2))
                self.light((x, -0.9, z), mix(col, HOT, 0.4), 160)
            elif k == 3:                                 # 地雷
                x, z = o["x"], o["z"]
                armed = o["arg"] == 1
                place(self.orb.get(), (x, -0.1, z + 0.06), 0, 0.17, sz=0.08, col=mix(lin("#3A3440"), col, 0.25), a=1)
                place(self.cube.get(), (x, -0.1, z + 0.14), 0, 0.07, col=col, a=1, rot=(0, 0, 0.785))
                blink = armed and (int(f) // 6) % 2 == 0
                lc = lin("#FF4A3A") if armed else mix(col, WHITE, 0.4)
                place(self.orb.get(), (x, -0.2, z + 0.16), 0, 0.05 if not blink else 0.07, col=lc if blink or not armed else lc * 0.5,
                      a=1)
                if blink:
                    place(self.disc.get(), (x, -0.25, z + 0.16), 0, 0.35, col=lc, a=0.6)
                    self.light((x, -0.6, z + 0.3), lc, 25)
            elif k == 4:                                 # 锁链：从施放者的手到链头
                c = self.ctx["fighters"][own]
                hn = c["hand"].get("near")
                st = c["st"]
                if hn is not None:
                    x0, z0 = hn.x, hn.z
                else:
                    x0, z0 = st["x"] + st["face"] * 0.5, st["z"] + 1.0
                x1, z1 = o["x"], o["z"]
                L = math.hypot(x1 - x0, z1 - z0)
                nlk = max(2, int(L / 0.17))
                sag = 0.0 if o["arg"] == 1 else 0.12 * L / 4.0
                metal = mix(lin("#9AA4B4"), col, 0.25)
                for q in range(nlk + 1):
                    u = q / float(nlk)
                    px = x0 + (x1 - x0) * u
                    pz = z0 + (z1 - z0) * u - sag * 4 * u * (1 - u)
                    place(self.cube.get(), (px, -0.05, pz), 0, 0.075, sz=0.045, sy=0.045, col=metal, a=1,
                          rot=(0.785 if q % 2 else 0, 0, math.atan2(z1 - z0, x1 - x0) * -1))
                place(self.star.get(), (x1, -0.3, z1), f * 0.5, 0.2, col=mix(col, WHITE, 0.4), a=0.9)
                place(self.disc.get(), (x1, -0.25, z1), 0, 0.42, col=col, a=0.5)
                self.light((x1, -0.7, z1), mix(col, WHITE, 0.3), 70)
            elif k == 5:                                 # 地裂
                self._erupt(o["x"], o["z"], o["age"], col, own * 31 + int(o["x"] * 7))

    def _erupt(self, x, z, age, col, seed):
        rs = random.Random(seed)
        u = min(1.0, age / 8.0)
        hgt = 1.6 * math.sin(min(1.0, age / 3.0) * math.pi / 2) * (1 - max(0.0, (age - 4) / 4.0))
        for q in range(7):
            px = x + rs.uniform(-0.55, 0.55)
            h = hgt * rs.uniform(0.5, 1.0)
            sz = rs.uniform(0.16, 0.3)
            place(self.cube.get(), (px, rs.uniform(-0.5, 0.4), z + h * rs.uniform(0.3, 1.0)), 0, sz,
                  col=[lin("#8A6A50"), lin("#B08460"), mix(col, HOT, 0.5)][q % 3], a=1, rot=(q, age * 0.2, q * 0.7))
        place(self.disc.get(), (x, -0.3, z + 0.5), 0, 1.0 * (1 - u) + 0.2, sz=1.6 * (1 - u) + 0.2, col=mix(col, HOT, 0.6),
              a=0.6 * (1 - u))
        self.puffs(x, z, 4, 0.4, age, 12, seed, spread=0.8, rise=0.8, alpha=0.5)
        if age < 4:
            self.light((x, -0.8, z + 0.8), mix(col, HOT, 0.6), 500)

    # ---------------------------------------------------------------- 事件特效
    def counter_fx(self, e, age):
        a = self.m.at(e["att"], e["s"])
        if age < 10:
            u = age / 10.0
            col = mix(self.cols[e["att"]], WHITE, 0.5)
            place(self.ring.get(), (a["x"], -0.7, a["z"] + 0.95), 0, 0.4 + 1.8 * ease_out(u), col=col, a=0.9 * (1 - u))
            place(self.hex.get(), (a["x"] + a["face"] * 0.5, -0.65, a["z"] + 0.95), 0, 0.3, sz=0.8, col=WHITE, a=0.8 * (1 - u))
        if age < 4:
            self.light((a["x"], -1.2, a["z"] + 1.0), WHITE, 500 * (1 - age / 4.0))

    def reflect_fx(self, e, age):
        if age < 10:
            u = age / 10.0
            place(self.hex.get(), (e["x"], -0.6, e["z"]), 0, 0.35, sz=0.9, col=mix(SHIELD, WHITE, 0.4), a=0.9 * (1 - u))
            place(self.ring.get(), (e["x"], -0.62, e["z"]), 0, 0.3 + 1.2 * u, col=WHITE, a=1 - u)

    def clash_fx(self, e, age):
        if age < 14:
            u = age / 14.0
            place(self.star.get(), (e["x"], -0.6, e["z"]), 0.2, 0.9 * (1 - u) + 0.2, col=HOT, a=1 - u)
            place(self.ring.get(), (e["x"], -0.62, e["z"]), 0, 0.4 + 2.2 * ease_out(u), col=WHITE, a=0.8 * (1 - u))
        if age < 4:
            self.light((e["x"], -1.2, e["z"]), HOT, 600)

    def strike_fx(self, e, age):
        """大招锁住后的每一刀：一道长长的斜光从目标身上划过。"""
        if age < 7:
            u = age / 7.0
            rs = random.Random(e["s"] * 13 + e.get("k", 0))
            ang = rs.uniform(-0.9, 0.9) + (0 if e.get("k", 0) % 2 else math.pi / 2)
            col = mix(self.cols[e["who"]], WHITE, 0.45)
            L = 2.6 * (0.5 + 0.5 * ease_out(min(1.0, u * 2)))
            cx, cz = e["x"], e["z"]
            place(self.streak.get(), (cx - math.cos(ang) * L / 2, -0.7, cz - math.sin(ang) * L / 2), -ang, L, sz=0.12 * (1 - u) + 0.02,
                  col=col, a=1 - u)
            place(self.streak.get(), (cx - math.cos(ang) * L / 2, -0.69, cz - math.sin(ang) * L / 2), -ang, L, sz=0.04,
                  col=WHITE, a=1 - u)

    def catch_fx(self, e, age):
        if age < 8:
            u = age / 8.0
            col = mix(self.cols[e["att"]], WHITE, 0.4)
            place(self.ring.get(), (e["x"], -0.7, e["z"]), 0, 0.3 + 1.1 * u, col=col, a=1 - u)
            place(self.star.get(), (e["x"], -0.72, e["z"]), 0.4, 0.4 * (1 - u), col=WHITE, a=1 - u)

    def boom_fx(self, e, age):
        x, z = e["x"], e["z"]
        col = self.cols[e["who"]]
        if age < 14:
            u = age / 14.0
            place(self.orb.get(), (x, -0.1, z + 0.5 + 0.4 * u), 0, 0.3 + 1.1 * ease_out(u), col=mix(HOT, lin("#FF7A3A"), u), a=0.85 * (1 - u))
            place(self.orb.get(), (x, -0.12, z + 0.5), 0, 0.2 + 0.5 * ease_out(u), col=WHITE, a=1 - u)
            place(self.ring.get(), (x, -0.7, z + 0.5), 0, 0.4 + 2.6 * ease_out(u), col=mix(HOT, col, 0.3), a=0.8 * (1 - u))
            place(self.ringf.get(), (x, 0.0, z + 0.05), 0, 0.5 + 2.6 * ease_out(u), col=mix(WHITE, DUST, 0.4), a=0.7 * (1 - u),
                  rot=(0, 0, 0))
        rs = random.Random(e["s"] * 5 + 3)
        if age < 20:
            for q in range(10):
                ang = rs.uniform(0.2, math.pi - 0.2)
                sp = rs.uniform(0.08, 0.2)
                t = age
                place(self.cube.get(), (x + math.cos(ang) * sp * t, rs.uniform(-0.5, 0.4), z + 0.3 + math.sin(ang) * sp * t - 0.008 * t * t),
                      0, rs.uniform(0.06, 0.12) * (1 - age / 22.0), col=[lin("#5A4A44"), HOT, col][q % 3], a=1, rot=(t * 0.3, q, 0))
        self.puffs(x, z, 8, 0.55, age, 26, e["s"] * 7 + 5, spread=1.4, rise=1.1, col=lin("#B8AFA2"), alpha=0.55)
        if age < 6:
            self.light((x, -1.0, z + 0.8), lin("#FFB060"), 1400 * (1 - age / 6.0))

    def erupt_fx(self, e, age):
        pass                     # 地裂按物件逐步画（objects）；这里只留震屏

    def mine_drop(self, e, age):
        self.puffs(e["x"], e["z"], 3, 0.2, age, 12, e["s"] * 3 + 7, spread=0.35, rise=0.15, alpha=0.4)

    def jump_fx(self, e, age):
        st = self.m.at(e["who"], e["s"])
        self.puffs(st["x"], self.m.surface_below(st["x"], st["z"] + 0.1), 3, 0.24, age, 14, e["s"] * 9 + e["who"], spread=0.5,
                   rise=0.12, alpha=0.45)

    def wave_flash(self, e, age):
        if age < 8:
            u = age / 8.0
            col = self.cols[e["who"]]
            d = 1 if e["vx"] > 0 else -1
            place(self.star.get(), (e["x"] - 0.15 * d, -0.6, e["z"]), 0.3, 0.6 * (1 - u) + 0.2, col=mix(col, HOT, 0.4), a=1 - u)
            place(self.ring.get(), (e["x"], -0.62, e["z"]), 0, 0.3 + 0.8 * u, col=WHITE, a=1 - u)

    def wave_end(self, e, age):
        if age < 12:
            u = age / 12.0
            col = self.cols[e["who"]]
            place(self.ring.get(), (e["x"], -0.6, e["z"]), 0, 0.3 + 0.9 * ease_out(u), col=mix(col, HOT, 0.4), a=1 - u)

    def break_fx(self, e, age):
        if age < 12:
            u = age / 12.0
            place(self.hex.get(), (e["x"], -0.6, e["z"] + 0.9), 0.3 * age, 0.4 + 0.3 * u, sz=1.0 + 0.4 * u, col=SHIELD, a=0.9 * (1 - u))
            for q in range(8):
                ang = q * 0.785 + 0.2
                d = 0.3 + 1.0 * ease_out(u)
                place(self.cube.get(), (e["x"] + math.cos(ang) * d, -0.6, e["z"] + 0.9 + math.sin(ang) * d), 0, 0.09 * (1 - u),
                      col=SHIELD, a=1, rot=(age * 0.3, q, 0))

    def dizzy_fx(self, i, f, gt):
        st = self.m.at(i, gt)
        if st["act"] != "dizzy" or not st["vis"]:
            return
        for q in range(3):
            ang = f * 0.22 + q * 2.094
            px = st["x"] + 0.45 * math.cos(ang)
            pz = st["z"] + 1.95 + 0.12 * math.sin(ang)
            place(self.star.get(), (px, -0.3 + 0.3 * math.sin(ang), pz), f * 0.2, 0.13, col=lin("#FFE070"), a=1)

    def fade_fx(self, i, f, gt):
        st = self.m.at(i, gt)
        fd = st.get("fade", 0)
        if not (0 < fd < 1):
            return
        col = self.cols[i]
        rs = random.Random(i * 101)
        for q in range(14):
            ph = (fd + rs.random() * 0.6) % 1.0
            px = st["x"] + rs.uniform(-0.6, 0.6)
            pz = st["z"] + 0.1 + ph * 1.8
            place(self.cube.get(), (px, rs.uniform(-0.4, 0.3), pz), 0, 0.09 * (1 - ph), col=[col, WHITE][q % 2], a=1,
                  rot=(f * 0.2 + q, q, 0))

    # ================================================================== 第八轮（12-16）：组队脚下光圈、Boss 王冠光圈和气场
    def team_marks(self, f, gt):
        """组队局每人脚下一圈队伍色的光圈（贴在脚下那块落脚面上，跳起来时变淡、变小）；Boss 脚下一圈带八个尖的王冠光圈
        （慢慢转）+ 身上往上飘的绯红 / 金色光块 + 一盏贴地的暖红灯，被围攻时一眼看出谁是 Boss。"""
        tc = getattr(self, "team_cols", None)
        if not tc:
            return
        m = self.m
        boss = getattr(self, "boss", -1)
        for i in range(len(m.fighters)):
            if i >= len(self.ctx["fighters"]) or tc[i] is None:
                continue
            c = self.ctx["fighters"][i]
            st = c["st"]
            if not st["vis"] or not st.get("alive", True) or st.get("fade", 0) > 0:
                continue
            surf = m.surface_below(st["x"], st["z"] + 0.05)
            h = max(0.0, st["z"] - surf)
            k = max(0.0, 1.0 - h / 3.0)
            if k <= 0.02:
                continue
            col = vivid(lin(tc[i]))
            y = st.get("y", 0.0)
            if i == boss:
                r = 0.95 * (0.7 + 0.3 * k)
                place(self.bring.get(), (st["x"], y, surf + 0.025), 0, r, sy=r * 1.25, sz=1.0, col=mix(col, HOT, 0.15), a=0.95 * k,
                      rot=(0, 0, f * 0.02))
                place(self.tring.get(), (st["x"], y, surf + 0.02), 0, r * 0.62, sy=r * 0.62 * 1.25, sz=1.0, col=lin("#FFD070"), a=0.7 * k)
                continue
            r = 0.62 * (0.7 + 0.3 * k)
            place(self.tring.get(), (st["x"], y, surf + 0.02), 0, r, sy=r * 1.3, sz=1.0, col=col, a=0.95 * k)
        # Boss 气场
        if boss is not None and 0 <= boss < len(self.ctx["fighters"]):
            st = self.ctx["fighters"][boss]["st"]
            if st["vis"] and st.get("alive", True):
                rs = random.Random(91)
                bc, gold = vivid(lin("#C0285E")), lin("#FFC860")
                yb = st.get("y", 0.0)
                for q in range(26):                          # 往上飘的光块（绯红 / 金），越往上越小
                    ph = (f * 0.024 + rs.random()) % 1.0
                    px = st["x"] + rs.uniform(-0.8, 0.8) * (1 - 0.45 * ph)
                    pz = st["z"] + 0.05 + ph * 2.9
                    place(self.cube.get(), (px, yb + rs.uniform(-0.55, 0.5), pz), 0, 0.1 * (1 - ph) + 0.02,
                          col=[bc, gold, bc][q % 3], a=0.95, rot=(f * 0.1 + q, q, f * 0.07))
                for q in range(6):                           # 往上窜的火舌（竖着的细光条）
                    ph = (f * 0.05 + q / 6.0) % 1.0
                    px = st["x"] + (q - 2.5) * 0.26 + 0.08 * math.sin(f * 0.3 + q)
                    place(self.streak.get(), (px, yb + 0.45, st["z"] + 0.2 + ph * 1.6), 0, 0.55 * (1 - ph) + 0.2, sz=0.06,
                          col=mix(bc, gold, 0.25 * (q % 2)), a=0.55 * (1 - ph), rot=(0, -math.pi / 2, 0))
                place(self.disc.get(), (st["x"], yb + 0.75, st["z"] + 1.15), 0, 1.45, sz=2.1, col=bc, a=0.2)
                place(self.disc.get(), (st["x"], yb + 0.8, st["z"] + 0.3), 0, 1.6, sz=0.7, col=mix(bc, gold, 0.4), a=0.22)
                self.boss_light.location = (st["x"], st.get("y", 0.0) - 0.4, st["z"] + 0.35)
                self.boss_light.data.energy = 65.0
                return
        if getattr(self, "boss_light", None) is not None:
            self.boss_light.data.energy = 0.0


def shp_crown_ring(seg=64, spikes=8):
    """Boss 脚下的王冠光圈（水平）：一圈环 + 八个往外的尖。"""
    V, F, Cc = [], [], []
    for k in range(seg):
        a = 2 * math.pi * k / seg
        V += [(math.cos(a), math.sin(a), 0), (0.86 * math.cos(a), 0.86 * math.sin(a), 0)]
        Cc += [(1, 1, 1, 1), (1, 1, 1, 0.25)]
    for k in range(seg):
        k2 = (k + 1) % seg
        F.append((2 * k, 2 * k2, 2 * k2 + 1, 2 * k + 1))
    for q in range(spikes):
        a = 2 * math.pi * q / spikes
        b0 = len(V)
        for (r, da, al) in ((0.98, -0.11, 0.9), (0.98, 0.11, 0.9), (1.3, 0.0, 0.0)):
            V.append((r * math.cos(a + da), r * math.sin(a + da), 0))
            Cc.append((1, 1, 1, al if al > 0 else 0.15))
        F.append((b0, b0 + 1, b0 + 2))
    return V, F, Cc


def shp_team_ring(seg=56):
    """组队脚下光圈（水平）：外沿亮、往里渐淡到一层薄薄的底色。"""
    V, F, Cc = [], [], []
    rings = ((1.0, 0.0), (0.9, 1.0), (0.72, 0.35), (0.0, 0.12))
    for (r, al) in rings:
        for k in range(seg):
            a = 2 * math.pi * k / seg
            V.append((r * math.cos(a), r * math.sin(a), 0))
            Cc.append((1, 1, 1, al))
    for j in range(len(rings) - 1):
        for k in range(seg):
            k2 = (k + 1) % seg
            F.append((j * seg + k, j * seg + k2, (j + 1) * seg + k2, (j + 1) * seg + k))
    return V, F, Cc
