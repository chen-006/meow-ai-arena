# -*- coding: utf-8 -*-
"""足球场（Blender）：体素风的小球场 + 看台。场地尺寸、切角、球门全按回放 CFG（第 8 集：12000 × 8000、切角 1000、门宽 2000），
比例 smatch.S（1/700）。

  草皮      0.25 米一格的方格，割草条纹 + 每格一点深浅（像素感）；场外一圈深色缓冲带
  白线      边线（跟着切角走）、中线、中圈、中点、两个门前区
  围板      沿 8 段墙（球门口留空）一圈 0.5 米高的 LED 广告板（贴图 素材\\贴图\\围板广告.png），进球时整圈闪进球方的颜色
  球门      白色方柱门框、体素细格子网
  看台      远侧和两端三面阶梯看台，坐满体素小观众（衣服颜色偏两队队色），进球时跳
  灯        四座灯塔（发光灯板，合成里起辉光）；天空是傍晚：地平线暖橙 → 紫 → 深蓝
预设 PRESETS：dusk（傍晚，默认）/ night（夜场）/ day（白天）。"""
import math
import os

import bpy
import numpy as np
from mathutils import Vector

import stage_kit as SK
from geom import MeshBuilder, icosphere
from scene_lib import hexc, NB, _MATS
from stage_kit import VoxB

HERE = os.path.dirname(os.path.abspath(__file__))
ASSET = os.path.join(os.environ.get("SOCCER_ROOT", os.path.dirname(HERE)), "素材", "贴图")

PRESETS = {
    "dusk": dict(horizon="#F7B27A", mid="#B985A8", top="#2E3F78", amb="#8C9CC8", amb_s=0.55, glow="#FFD9A0",
                 glow_dir=(-0.7, 1.0, 0.12), sun="#FFC48A", sun_e=2.6, sun_az=125.0, sun_el=24.0, rim="#9FB8FF", rim_e=1.2,
                 grass=("#4F9B3F", "#5FAE4A"), lamp=2.6, ad=2.2, crowd_k=0.85, comp=dict(glare=0.5, thr=0.9, vignette=0.22,
                 gain=(1.03, 1.0, 0.97), sat=1.06)),
    "night": dict(horizon="#2B3560", mid="#1A2048", top="#070A1C", amb="#5A6A9A", amb_s=0.45, glow=None, glow_dir=(0, 1, 0.2),
                  sun="#DDE6FF", sun_e=2.3, sun_az=110.0, sun_el=55.0, rim="#7F9CFF", rim_e=1.4, grass=("#3F8C3C", "#4D9E46"),
                  lamp=4.5, ad=2.8, crowd_k=0.7, comp=dict(glare=0.75, thr=0.8, vignette=0.28, gain=(0.98, 1.0, 1.05), sat=1.05)),
    "day": dict(horizon="#CFE8FF", mid="#8CC4F5", top="#3F86D8", amb="#BFD8F0", amb_s=0.75, glow="#FFFFFF", glow_dir=(-0.5, 1, 0.6),
                sun="#FFF4E0", sun_e=3.6, sun_az=135.0, sun_el=52.0, rim="#FFFFFF", rim_e=0.8, grass=("#58A845", "#68BA52"),
                lamp=0.6, ad=1.6, crowd_k=1.0, comp=dict(glare=0.25, thr=0.95, vignette=0.18, gain=(1.0, 1.0, 1.0), sat=1.04)),
}


def C(h, a=1.0):
    return np.array(hexc(h, a), float)


def mat_vc(name, rough=0.8, spec=0.15, emis=0.0, var=0.0):
    key = ("pitch_vc", name)
    if key in _MATS:
        return _MATS[key]
    m = bpy.data.materials.new(name)
    nb = NB(m)
    col = nb.out(nb.attr('col'), 'Color')
    p = nb.principled(col, rough=rough, spec=spec, emission=col, emis_strength=emis)
    nb.output(p)
    _MATS[key] = m
    return m


def mat_image(name, path, strength=2.0, alpha=False, tint=None):
    """贴图自发光（LED 围板、印花）。tint：一个可以每帧改的 RGB 节点（进球闪色）。"""
    m = bpy.data.materials.new(name)
    nb = NB(m)
    img = bpy.data.images.load(path, check_existing=True)
    tx = nb.node("ShaderNodeTexImage")
    tx.image = img
    tx.interpolation = 'Linear'
    uv = nb.node("ShaderNodeUVMap")
    nb.link(uv.outputs[0], tx.inputs['Vector'])
    col = tx.outputs['Color']
    h = dict(mat=m)
    if tint is not None:
        rgb = nb.node("ShaderNodeRGB")
        rgb.outputs[0].default_value = (1, 1, 1, 1)
        fac = nb.node("ShaderNodeValue")
        fac.outputs[0].default_value = 0.0
        col = nb.mix(fac.outputs[0], col, rgb.outputs[0])
        h.update(rgb=rgb, fac=fac)
    em = nb.node("ShaderNodeEmission")
    nb.link(col, em.inputs['Color'])
    st = nb.node("ShaderNodeValue")
    st.outputs[0].default_value = strength
    nb.link(st.outputs[0], em.inputs['Strength'])
    h["strength"] = st
    if alpha:
        tr = nb.node("ShaderNodeBsdfTransparent")
        mx = nb.node("ShaderNodeMixShader")
        a = nb.math('MULTIPLY', tx.outputs['Alpha'], alpha if isinstance(alpha, float) else 1.0)
        nb.link(a, mx.inputs['Factor'])
        nb.link(tr.outputs[0], mx.inputs[1])
        nb.link(em.outputs[0], mx.inputs[2])
        o = nb.node("ShaderNodeOutputMaterial")
        nb.link(mx.outputs[0], o.inputs['Surface'])
        m.surface_render_method = 'BLENDED'
    else:
        nb.output(em)
    return h


def quad_obj(name, V, uvs, mat, coll):
    me = bpy.data.meshes.new(name)
    F = [tuple(range(4 * i, 4 * i + 4)) for i in range(len(V) // 4)]
    me.from_pydata([tuple(v) for v in V], [], F)
    me.update()
    uv = me.uv_layers.new(name="UVMap")
    for poly in me.polygons:
        for li, vi in zip(poly.loop_indices, poly.vertices):
            uv.data[li].uv = uvs[vi]
    me.materials.append(mat)
    ob = bpy.data.objects.new(name, me)
    coll.objects.link(ob)
    return ob


class Pitch:
    def __init__(self, m, coll, preset="dusk", seed=7):
        self.m = m
        self.coll = coll
        self.pr = pr = PRESETS[preset]
        self.preset = preset
        self.rng = np.random.RandomState(seed)
        S = 1.0 / 700.0
        self.XH, self.YH = m.W / 2 * S, m.H / 2 * S
        self.CH = m.CHAMFER * S
        self.GH = m.GOAL / 2 * S
        self.GD = 0.95                   # 球门进深
        self.GZ = 1.75                   # 球门高
        self._sky()
        self._grass()
        self._lines()
        self._boards()
        self._goals()
        self._stands()
        self._towers()
        self.comp = SK.setup_comp(**pr["comp"])

    # ------------------------------------------------------------------ 天空 + 灯
    def _sky(self):
        pr = self.pr
        w, amb = SK.setup_world(pr["horizon"], pr["top"], pr["amb"], pr["amb_s"], glow=pr["glow"], glow_dir=pr["glow_dir"],
                                glow_size=0.3, mid=pr["mid"])
        self.amb = amb
        self.sun, self.rim = SK.add_sun(tuple(hexc(pr["sun"])[:3]), pr["sun_e"], pr["sun_az"], pr["sun_el"],
                                        tuple(hexc(pr["rim"])[:3]), pr["rim_e"], rim_az=-60.0, rim_el=35.0, angle=3.0)
        # 球场上空两盏大面光（模拟灯塔照明，柔和、不投影）
        for nm, x in (("flood_L", -6.0), ("flood_R", 6.0)):
            ld = bpy.data.lights.new(nm, 'AREA')
            ld.energy = 900.0 * pr["lamp"] / 2.6
            ld.size = 10.0
            ld.color = (1.0, 0.97, 0.92)
            try:
                ld.use_shadow = False
            except Exception:
                pass
            ob = bpy.data.objects.new(nm, ld)
            self.coll.objects.link(ob)
            ob.location = (x, -2.0, 14.0)
        self.stage = dict(preset=self.preset, rim=self.rim, sun=self.sun)

    # ------------------------------------------------------------------ 草皮
    def inside(self, x, y, pad=0.0):
        XH, YH, CH = self.XH + pad, self.YH + pad, self.CH
        if abs(x) > XH or abs(y) > YH:
            return False
        return (XH - abs(x)) + (YH - abs(y)) >= CH - pad * 0.4

    def _grass(self):
        pr = self.pr
        cell = 0.25
        XO, YO = self.XH + 3.2, self.YH + 2.6
        nx, ny = int(2 * XO / cell), int(2 * YO / cell)
        g0, g1 = C(pr["grass"][0]), C(pr["grass"][1])
        apron = C("#3C6E3A")
        V, Cc = [], []
        rng = self.rng
        stripe = 1.2
        for i in range(nx):
            x0 = -XO + i * cell
            for j in range(ny):
                y0 = -YO + j * cell
                xc, yc = x0 + cell / 2, y0 + cell / 2
                if self.inside(xc, yc):
                    c = g0 if int(math.floor((xc + 100) / stripe)) % 2 == 0 else g1
                    c = c.copy()
                    c[:3] *= 1.0 + rng.uniform(-0.045, 0.045)
                elif abs(xc) <= self.XH + self.GD and abs(yc) <= self.GH:
                    c = g0.copy() * 0.85
                    c[3] = 1
                else:
                    c = apron.copy()
                    c[:3] *= 1.0 + rng.uniform(-0.05, 0.05)
                V += [(x0, y0, 0), (x0 + cell, y0, 0), (x0 + cell, y0 + cell, 0), (x0, y0 + cell, 0)]
                Cc += [c] * 4
        mb = MeshBuilder()
        F = [(k, k + 1, k + 2, k + 3) for k in range(0, len(V), 4)]
        mb.add(np.array(V), F, 0, vcolors=np.array(Cc), smooth=False)
        ob = mb.build("grass", [mat_vc("M_grass", rough=0.9, spec=0.08)], self.coll)
        # 外圈地面（看台下面、场外）：一整块深色
        mb2 = MeshBuilder()
        R = 60.0
        mb2.add(np.array([(-R, -R, -0.02), (R, -R, -0.02), (R, R, -0.02), (-R, R, -0.02)]), [(0, 1, 2, 3)], 0,
                vcolors=np.tile(C("#2A3A35"), (4, 1)), smooth=False)
        mb2.build("ground", [mat_vc("M_ground", rough=0.95)], self.coll)
        # 中圈印花
        p = os.path.join(ASSET, "中圈印花.png")
        if os.path.isfile(p):
            h = mat_image("M_logo", p, strength=0.5, alpha=0.16)
            s = 1.55
            quad_obj("logo", [(-s, -s, 0.004), (s, -s, 0.004), (s, s, 0.004), (-s, s, 0.004)],
                     [(0, 0), (1, 0), (1, 1), (0, 1)], h["mat"], self.coll).visible_shadow = False

    # ------------------------------------------------------------------ 白线
    def _lines(self):
        vb = VoxB()
        wcol = C("#F4F7F2")
        lw, lz = 0.07, 0.012
        XH, YH, CH, GH = self.XH, self.YH, self.CH, self.GH
        segs = []
        # 边线（内缩 0.12 米），切角
        e = 0.12
        pts = [(-XH + e + CH, -YH + e), (XH - e - CH, -YH + e), (XH - e, -YH + e + CH), (XH - e, YH - e - CH),
               (XH - e - CH, YH - e), (-XH + e + CH, YH - e), (-XH + e, YH - e - CH), (-XH + e, -YH + e + CH)]
        for i in range(8):
            segs.append((pts[i], pts[(i + 1) % 8]))
        segs.append(((0, -YH + e), (0, YH - e)))
        # 门前区：深 1.6 米、宽 门宽 + 1.6 米
        for sx in (-1, 1):
            x0 = sx * (XH - e)
            x1 = sx * (XH - e - 1.6)
            w = GH + 0.8
            segs += [((x0, -w), (x1, -w)), ((x1, -w), (x1, w)), ((x1, w), (x0, w))]
        mb = MeshBuilder()
        V, Cc = [], []

        def strip(a, b):
            ax, ay = a
            bx, by = b
            dx, dy = bx - ax, by - ay
            L = math.hypot(dx, dy)
            nx, ny = -dy / L * lw / 2, dx / L * lw / 2
            ex, ey = dx / L * lw / 2, dy / L * lw / 2
            V.extend([(ax - nx - ex, ay - ny - ey, lz), (bx - nx + ex, by - ny + ey, lz), (bx + nx + ex, by + ny + ey, lz),
                      (ax + nx - ex, ay + ny - ey, lz)])
            Cc.extend([wcol] * 4)
        for a, b in segs:
            strip(a, b)
        # 中圈、中点、罚球点
        R = 1.6
        N = 48
        for k in range(N):
            a0, a1 = 2 * math.pi * k / N, 2 * math.pi * (k + 1) / N
            strip((R * math.cos(a0), R * math.sin(a0)), (R * math.cos(a1), R * math.sin(a1)))
        for (cx, cy, r) in ((0, 0, 0.11), (-(XH - 2.4), 0, 0.08), (XH - 2.4, 0, 0.08)):
            for k in range(12):
                a0, a1 = 2 * math.pi * k / 12, 2 * math.pi * (k + 1) / 12
                V.extend([(cx, cy, lz), (cx + r * math.cos(a0), cy + r * math.sin(a0), lz),
                          (cx + r * math.cos(a1), cy + r * math.sin(a1), lz), (cx, cy, lz)])
                Cc.extend([wcol] * 4)
        F = [(k, k + 1, k + 2, k + 3) for k in range(0, len(V), 4)]
        mb.add(np.array(V), F, 0, vcolors=np.array(Cc), smooth=False)
        ob = mb.build("lines", [mat_vc("M_line", rough=0.7, emis=0.12)], self.coll)
        ob.visible_shadow = False

    # ------------------------------------------------------------------ 围板
    def _boards(self):
        XH, YH, CH, GH = self.XH, self.YH, self.CH, self.GH
        H, T = 0.5, 0.14
        pts = [(-XH + CH, -YH), (XH - CH, -YH), (XH, -YH + CH), (XH, YH - CH), (XH - CH, YH), (-XH + CH, YH), (-XH, YH - CH),
               (-XH, -YH + CH)]
        segs = []
        for i in range(8):
            a, b = pts[i], pts[(i + 1) % 8]
            if abs(a[0] - b[0]) < 1e-6 and abs(abs(a[0]) - XH) < 1e-6:      # 左右墙：中间留球门口
                y0, y1 = sorted((a[1], b[1]))
                for (u0, u1) in ((y0, -GH), (GH, y1)):
                    if u1 - u0 > 0.05:
                        pa, pb = (a[0], u0), (a[0], u1)
                        if a[1] > b[1]:
                            pa, pb = pb, pa
                        segs.append((pa, pb))
            else:
                segs.append((a, b))
        V, UV = [], []
        vb = VoxB()
        frame = C("#1D2230")
        top = C("#2C3446")
        u = 0.0
        unit = 4.0 * 6                     # 整条贴图 6 块广告，每块 4 米
        for (a, b) in segs:
            ax, ay = a
            bx, by = b
            L = math.hypot(bx - ax, by - ay)
            dx, dy = (bx - ax) / L, (by - ay) / L
            nx, ny = -dy, dx                # 朝场内的法线（顺时针走 → 左手边是场内）
            if nx * (-ax - bx) + ny * (-ay - by) < 0:
                nx, ny = -nx, -ny
            o = 0.01
            p0 = (ax + nx * o, ay + ny * o)
            p1 = (bx + nx * o, by + ny * o)
            V += [(p0[0], p0[1], 0.05), (p1[0], p1[1], 0.05), (p1[0], p1[1], H - 0.05), (p0[0], p0[1], H - 0.05)]
            UV += [(-u / unit, 0.0), (-(u + L) / unit, 0.0), (-(u + L) / unit, 1.0), (-u / unit, 1.0)]
            u += L
            # 板子本体（往场外厚 T）
            steps = max(1, int(L / 0.5))
            for k in range(steps):
                s0, s1 = k / steps, (k + 1) / steps
                q0 = (ax + (bx - ax) * s0, ay + (by - ay) * s0)
                q1 = (ax + (bx - ax) * s1, ay + (by - ay) * s1)
                xs = [q0[0], q1[0], q0[0] - nx * T, q1[0] - nx * T]
                ys = [q0[1], q1[1], q0[1] - ny * T, q1[1] - ny * T]
                vb.box(min(xs), max(xs), min(ys), max(ys), 0.0, H, frame, top=top)
        vb.build("boards_body", [mat_vc("M_board", rough=0.6)], self.coll)
        p = os.path.join(ASSET, "围板广告.png")
        self.ad = mat_image("M_ads", p, strength=self.pr["ad"], tint=True)
        ob = quad_obj("boards_led", V, UV, self.ad["mat"], self.coll)
        ob.visible_shadow = False

    def flash_boards(self, col, k):
        """进球：围板整圈往进球方颜色混 k（0..1）。"""
        self.ad["rgb"].outputs[0].default_value = tuple(col[:3]) + (1.0,)
        self.ad["fac"].outputs[0].default_value = k
        self.ad["strength"].outputs[0].default_value = self.pr["ad"] * (1.0 + 0.6 * k)

    # ------------------------------------------------------------------ 球门
    def _goals(self):
        vb = VoxB()
        net = VoxB()
        white = C("#F7F7F4")
        ncol = C("#E8ECF0")
        p = 0.11
        GH, GD, GZ, XH = self.GH, self.GD, self.GZ, self.XH
        for sx in (-1, 1):
            x0 = sx * XH
            xb = sx * (XH + GD)
            for y in (-GH, GH):
                vb.box(x0 - p / 2, x0 + p / 2, y - p / 2, y + p / 2, 0, GZ, white)               # 门柱
                vb.box(min(x0, xb), max(x0, xb), y - p / 3, y + p / 3, GZ - p * 0.6, GZ, white * 0.92)   # 顶上往后的横杆
                vb.box(xb - p / 3, xb + p / 3, y - p / 3, y + p / 3, 0, GZ, white * 0.9)         # 后柱
            vb.box(x0 - p / 2, x0 + p / 2, -GH - p / 2, GH + p / 2, GZ - p, GZ, white)           # 横梁
            vb.box(xb - p / 3, xb + p / 3, -GH, GH, GZ - p * 0.6, GZ, white * 0.9)
            vb.box(xb - p / 3, xb + p / 3, -GH, GH, 0, p * 0.5, white * 0.85)
            # 网：细格子（后面、两侧、顶）
            t = 0.018
            st = 0.16
            ny_ = int(2 * GH / st)
            nz_ = int(GZ / st)
            for k in range(ny_ + 1):
                y = -GH + k * 2 * GH / ny_
                net.box(xb - t, xb + t, y - t, y + t, 0, GZ, ncol)
                net.box(min(x0, xb), max(x0, xb), y - t, y + t, GZ - t, GZ + t, ncol)
            for k in range(nz_ + 1):
                z = k * GZ / nz_
                net.box(xb - t, xb + t, -GH, GH, z - t, z + t, ncol)
                for y in (-GH, GH):
                    net.box(min(x0, xb), max(x0, xb), y - t, y + t, z - t, z + t, ncol)
            nd = int(GD / st)
            for k in range(nd + 1):
                x = x0 + (xb - x0) * k / nd
                for y in (-GH, GH):
                    net.box(x - t, x + t, y - t, y + t, 0, GZ, ncol)
                net.box(x - t, x + t, -GH, GH, GZ - t, GZ + t, ncol)
        vb.build("goal_frames", [mat_vc("M_goal", rough=0.35, spec=0.4, emis=0.15)], self.coll)
        ob = net.build("goal_nets", [mat_vc("M_net", rough=0.6, emis=0.25)], self.coll, shade=False)
        ob.visible_shadow = True

    # ------------------------------------------------------------------ 看台 + 观众
    def _stands(self):
        rng = self.rng
        vb = VoxB()
        crowd = [VoxB(), VoxB(), VoxB()]
        XH, YH = self.XH, self.YH
        concrete = C("#5C6272")
        step_top = C("#7A8194")
        seat_cols = [C("#2F5FD0"), C("#3A70E6")]
        tA, tB = C("#2E8CFF"), C("#FF5B4D")
        shirts = [C(h) for h in ("#F4F4F4", "#2B2B33", "#FFCF4A", "#7ED957", "#B57BFF", "#FF9FD0", "#5AD1E8", "#FF8A3D")]
        skins = [C(h) for h in ("#FFDCC2", "#F2C29E", "#D9A27C", "#A8714F")]
        hairs = [C(h) for h in ("#2A2420", "#5A3B2C", "#E8C368", "#B04A2E", "#1E1E26", "#8A8A92")]
        rows = 9
        rd, rh = 0.85, 0.42

        def person(cb, x, y, z, facing):
            sh = tA if rng.rand() < 0.3 else tB if rng.rand() < 0.43 else shirts[rng.randint(len(shirts))]
            sh = sh.copy()
            sh[:3] *= 0.85 + 0.25 * rng.rand()
            sk = skins[rng.randint(len(skins))]
            hr = hairs[rng.randint(len(hairs))]
            w, d = 0.34, 0.26
            cb.box(x - w / 2, x + w / 2, y - d / 2, y + d / 2, z, z + 0.42, sh)
            hs = 0.27
            hz = z + 0.42
            cb.box(x - hs / 2, x + hs / 2, y - hs / 2, y + hs / 2, hz, hz + hs, sk, top=hr)
            # 头发后半
            fy = -facing[1] * hs * 0.3
            fx = -facing[0] * hs * 0.3
            cb.box(x - hs / 2 - 0.01 + fx * 0.0, x + hs / 2 + 0.01, y - hs / 2 - 0.01, y + hs / 2 + 0.01, hz + hs * 0.62,
                   hz + hs + 0.02, hr)

        # 远侧（+Y）大看台
        y0 = YH + 2.6
        for r in range(rows):
            yy = y0 + r * rd
            zz = r * rh
            vb.box(-XH - 3.0, XH + 3.0, yy, yy + rd, 0, zz + 0.25, concrete, top=step_top)
            vb.box(-XH - 3.0, XH + 3.0, yy + rd * 0.55, yy + rd, zz + 0.25, zz + 0.45, seat_cols[r % 2])
            x = -XH - 2.7
            while x < XH + 2.7:
                if rng.rand() < 0.9:
                    person(crowd[rng.randint(3)], x + rng.uniform(-0.05, 0.05), yy + rd * 0.6, zz + 0.3, (0, -1))
                x += 0.52
        vb.box(-XH - 3.0, XH + 3.0, y0 + rows * rd, y0 + rows * rd + 0.6, 0, rows * rh + 2.2, concrete * 0.8)   # 后墙
        # 顶棚
        vb.box(-XH - 3.4, XH + 3.4, y0 + 1.8, y0 + rows * rd + 0.8, rows * rh + 2.2, rows * rh + 2.5, C("#2B3140"),
               top=C("#3A4256"))
        # 两端（球门后）看台：矮一点
        for sx in (-1, 1):
            x0 = sx * (XH + 3.2)
            for r in range(rows - 3):
                xx = x0 + sx * r * rd
                zz = r * rh
                xa, xb = sorted((xx, xx + sx * rd))
                vb.box(xa, xb, -YH - 1.0, YH + 2.4, 0, zz + 0.25, concrete, top=step_top)
                y = -YH - 0.7
                while y < YH + 2.2:
                    if rng.rand() < 0.86:
                        person(crowd[rng.randint(3)], xx + sx * rd * 0.6, y + rng.uniform(-0.05, 0.05), zz + 0.3, (-sx, 0))
                    y += 0.52
            xa, xb = sorted((x0 + sx * (rows - 3) * rd, x0 + sx * ((rows - 3) * rd + 0.6)))
            vb.box(xa, xb, -YH - 1.0, YH + 2.4, 0, (rows - 3) * rh + 1.6, concrete * 0.8)
        # 近侧：只有一排矮挡墙和替补席（回放机位会看到）
        vb.box(-XH - 3.0, XH + 3.0, -YH - 3.2, -YH - 2.9, 0, 0.9, C("#2A3040"), top=C("#3A4256"))
        for sx in (-1, 1):
            cx = sx * 3.0
            vb.box(cx - 1.6, cx + 1.6, -YH - 2.8, -YH - 2.2, 0, 0.45, C("#C8CDD8"))
            vb.box(cx - 1.7, cx + 1.7, -YH - 2.9, -YH - 2.0, 1.25, 1.33, C("#9FD3FF", 1.0), top=C("#BFE3FF"))
        vb.build("stands", [mat_vc("M_stand", rough=0.85)], self.coll)
        self.crowd = []
        for i, cb in enumerate(crowd):
            ob = cb.build("crowd%d" % i, [mat_vc("M_crowd", rough=0.9, emis=0.05)], self.coll, shadow=False)
            self.crowd.append(ob)

    def crowd_anim(self, sec, excite):
        """观众：平时轻微晃，进球时（excite → 1）三组错开跳。"""
        for i, ob in enumerate(self.crowd):
            ph = sec * (2.2 + 5.5 * excite) + i * 2.1
            ob.location = (0, 0, 0.025 * math.sin(ph) * (1 - excite) + 0.16 * excite * max(0.0, math.sin(ph)))

    # ------------------------------------------------------------------ 灯塔
    def _towers(self):
        vb = VoxB()
        lamp = VoxB()
        XH, YH = self.XH, self.YH
        pole = C("#3A3F4C")
        for sx in (-1, 1):
            for sy in (-1, 1):
                x, y = sx * (XH + 6.5), sy * (YH + 7.0) if sy > 0 else -(YH + 9.5)
                vb.box(x - 0.25, x + 0.25, y - 0.25, y + 0.25, 0, 15.0, pole)
                vb.box(x - 1.6, x + 1.6, y - 0.35, y + 0.35, 15.0, 17.4, C("#2A2E38"))
                for i in range(4):
                    for j in range(3):
                        lx = x - 1.4 + i * 0.72
                        lz = 15.2 + j * 0.72
                        fy = -sy * 0.37
                        lamp.box(lx, lx + 0.6, y + fy - 0.03, y + fy + 0.03, lz, lz + 0.6, C("#FFF6E0"))
        vb.build("towers", [mat_vc("M_tower", rough=0.7)], self.coll)
        ob = lamp.build("tower_lamps", [SK.mat_glow("M_lamp", strength=self.pr["lamp"] * 3.0)], self.coll, shadow=False, shade=False)


# ====================================================================== 球
def mat_ball():
    if "ball" in _MATS:
        return _MATS["ball"]
    m = bpy.data.materials.new("M_ball")
    nb = NB(m)
    col = nb.out(nb.attr('col'), 'Color')
    p = nb.principled(col, rough=0.38, spec=0.45, emission=col, emis_strength=0.12)
    nb.output(p)
    _MATS["ball"] = m
    return m


def build_ball(coll, r):
    V, F = icosphere(2)
    V0, _ = icosphere(0)
    mb = MeshBuilder()
    dark, white = C("#1E2230"), C("#FAFAF6")
    for f in F:
        cen = V[f].mean(0)
        cen /= np.linalg.norm(cen)
        d = (V0 @ cen).max()
        c = dark if d > 0.94 else white
        mb.add(V[f] * r, [(0, 1, 2)], 0, vcolors=np.tile(c, (3, 1)), smooth=False)
    ob = mb.build("ball", [mat_ball()], coll)
    # 描边（反向外壳）
    mo = MeshBuilder()
    for f in F:
        mo.add(V[f][::-1] * r * 1.07, [(0, 1, 2)], 0, vcolors=np.tile(C("#2E2238"), (3, 1)), smooth=False)
    import rig as RG
    ol = mo.build("ball_ol", [RG.mat_outline()], coll)
    ol.parent = ob
    ob.rotation_mode = 'QUATERNION'
    return ob


# ====================================================================== 队伍色脚下光环 / 踢球特效 / 球的拖尾
def mat_ring():
    if "ring" in _MATS:
        return _MATS["ring"]
    m = bpy.data.materials.new("M_ring")
    nb = NB(m)
    oi = nb.node("ShaderNodeObjectInfo")
    em = nb.node("ShaderNodeEmission")
    nb.link(nb.out(oi, 'Color'), em.inputs['Color'])
    em.inputs['Strength'].default_value = 2.2
    tr = nb.node("ShaderNodeBsdfTransparent")
    mx = nb.node("ShaderNodeMixShader")
    a = nb.math('MULTIPLY', nb.out(nb.attr('col'), 'Alpha'), nb.out(oi, 'Alpha'))
    nb.link(a, mx.inputs['Factor'])
    nb.link(tr.outputs[0], mx.inputs[1])
    nb.link(em.outputs[0], mx.inputs[2])
    o = nb.node("ShaderNodeOutputMaterial")
    nb.link(mx.outputs[0], o.inputs['Surface'])
    m.surface_render_method = 'BLENDED'
    m.use_backface_culling = False
    _MATS["ring"] = m
    return m


def build_ring(coll, name, r0, r1, n=40, alpha_in=0.0, alpha_out=1.0, z=0.02):
    """一圈光环（内外两圈顶点，alpha 从内到外渐变）。颜色 / 整体透明度用物体颜色控制。"""
    V, F, Cc = [], [], []
    for k in range(n):
        a = 2 * math.pi * k / n
        V += [(r0 * math.cos(a), r0 * math.sin(a), 0), (r1 * math.cos(a), r1 * math.sin(a), 0)]
        Cc += [(1, 1, 1, alpha_in), (1, 1, 1, alpha_out)]
    for k in range(n):
        i, j = 2 * k, 2 * ((k + 1) % n)
        F.append((i, j, j + 1, i + 1))
    mb = MeshBuilder()
    mb.add(np.array(V), F, 0, vcolors=np.array(Cc), smooth=False)
    ob = mb.build(name, [mat_ring()], coll)
    ob.visible_shadow = False
    ob.location = (0, 0, z)
    return ob


def build_trail(coll):
    """球的拖尾：一条沿速度方向拉长的半透明带（头亮尾淡）。"""
    V = [(0, -0.5, 0), (1, -0.5, 0), (1, 0.5, 0), (0, 0.5, 0)]
    Cc = [(1, 1, 1, 0.75), (1, 1, 1, 0.0), (1, 1, 1, 0.0), (1, 1, 1, 0.75)]
    mb = MeshBuilder()
    mb.add(np.array(V), [(0, 1, 2, 3)], 0, vcolors=np.array(Cc), smooth=False)
    ob = mb.build("trail", [mat_ring()], coll)
    ob.visible_shadow = False
    return ob


def build_trail_seg(coll, name, a0, a1, w0, w1):
    """12-03：沿真实路线的拖尾的一节（本地 x 0→1 = 新→旧，半宽 w0→w1、透明度 a0→a1 固定在顶点里；
    每帧只改位置 / 朝向 / 长度和整体透明度）。几节首尾相接拼成一条跟着球路线弯的带子（第 8 集同款做法）。"""
    V = [(0, -w0, 0), (1, -w1, 0), (1, w1, 0), (0, w0, 0)]
    Cc = [(1, 1, 1, a0), (1, 1, 1, a1), (1, 1, 1, a1), (1, 1, 1, a0)]
    mb = MeshBuilder()
    mb.add(np.array(V), [(0, 1, 2, 3)], 0, vcolors=np.array(Cc), smooth=False)
    ob = mb.build(name, [mat_ring()], coll)
    ob.visible_shadow = False
    return ob
