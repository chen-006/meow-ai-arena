# -*- coding: utf-8 -*-
"""三个主题场地共用的积木（第二轮 11-30，第三轮·场景 11-30 重写）。
主题文件：stage_bamboo.py（竹林）、stage_dojo.py（道场）、stage_rooftop.py（屋顶）。

第三轮：
- 地图 → (主题, 灯光天气预设)：LOOK_OF。每个主题文件里有 PRESETS（清晨 / 月夜 / 雨后 …），build(stage) 按预设换天空、雾、灯、粒子。
  环境变量 FIGHT_THEME=bamboo 或 bamboo:moon 可强制。
- VoxB：一次性矢量化拼几万个小方块（体素风的竹叶、枫树、楼群、石板），比逐个 mesh.add 快两个数量级。
- mat_px：环境材质 = 顶点色 × 像素格噪声（体素贴图感）→ 按深度降饱和、压暗、混雾；可带湿地面（水洼低粗糙度、反光）。
- 合成器：辉光（灯、光束）+ 暗角 + 每个预设一套调色（setup_comp）。
- 粒子：一整块网格做"一层"雨丝 / 尘埃 / 雪，每帧只挪物体（循环），很便宜。
- 结界：每个主题一种颜色和花纹，边上一道亮线、里面淡、地面一道光，不再整片发灰。

约定：玩法在 y = 0 平面，x 向右（场地中心 = 0），z 向上；镜头在 -y 往 +y 看。
平台：上表面对齐引擎的 y，整块厚 PLAT_T，进深 y ∈ [PD0, PD1]。
"""
import math
import os
import random

import bpy
import numpy as np
from mathutils import Vector

from geom import MeshBuilder
from scene_lib import hexc, NB, _MATS

PLAT_T = 0.5
PD0, PD1 = -0.95, 0.95          # 平台进深
# 地图 → (主题, 预设)。九张图各有面貌：三张主图用选定的概念图，其余六张用时间 / 天气变体。
LOOK_OF = {
    "bamboo": ("bamboo", "morning"),     # 竹林 = bamboo_1 清晨
    "bridge": ("bamboo", "misty"),       # 断桥 = bamboo_3 雨后
    "dojo": ("dojo", "autumn"),          # 道场 = dojo_1 秋日
    "arena4": ("dojo", "rainnight"),     # 演武场 = dojo_2 雨夜
    "temple4": ("dojo", "snow"),         # 古寺 = dojo_3 雪景
    "rooftop": ("rooftop", "rain"),      # 屋顶 = rooftop_1 雨夜
    "dock": ("rooftop", "dusk"),         # 码头 = rooftop_2 黄昏
    "tower": ("rooftop", "sunny"),       # 高塔 = rooftop_3 晴天云上
    "harbor4": ("rooftop", "moon"),      # 港口 = 月夜（借 bamboo_2 的月光）
    "crown6": ("dojo", "crown"),         # 第八轮：王冠庭院 = 宫门暮色（stage_maps.map_crown6 + stage_dojo.build_palace）
}
THEME_OF = {"bamboo": "bamboo", "bridge": "bamboo", "dojo": "dojo", "temple": "dojo", "arena4": "dojo", "temple4": "dojo",
            "rooftop": "rooftop", "tower": "rooftop", "dock": "rooftop", "harbor4": "rooftop", "crown6": "dojo"}
CFG = dict(fog="#DDE6D6", barrier=None)       # 当前主题的雾色 / 结界样式（mat_env、build_barrier 读）


def look_of(stage):
    """(主题, 预设)。"""
    ev = os.environ.get("FIGHT_THEME", "")
    if ev:
        t, _, p = ev.partition(":")
        return t, (p or None)
    mp = stage.get("map", "")
    if mp in LOOK_OF:
        return LOOK_OF[mp]
    th = stage.get("theme", "")
    if th in LOOK_OF:
        return LOOK_OF[th]
    return THEME_OF.get(th, THEME_OF.get(mp, "bamboo")), None


def theme_of(stage):
    return look_of(stage)[0]


def module_for(stage):
    t = theme_of(stage)
    if t == "dojo":
        import stage_dojo as M
    elif t == "rooftop":
        import stage_rooftop as M
    else:
        import stage_bamboo as M
    return M


def C(h):
    return np.array(hexc(h))


def lerp(a, b, t):
    return a + (b - a) * t


# ================================================================ 矢量化体素拼装
_CX = np.array([0, 1, 1, 0, 0, 1, 1, 0])
_CY = np.array([0, 0, 1, 1, 0, 0, 1, 1])
_CZ = np.array([0, 0, 0, 0, 1, 1, 1, 1])
_FACES = np.array([(0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7), (4, 5, 6, 7), (3, 2, 1, 0)])
_SHADE = np.array([1.0, 0.9, 0.82, 0.9, 1.0, 0.7])        # 前、右、后、左、顶、底 预乘的明暗


class VoxB:
    """攒一批轴对齐方块（每块 6 个面、各面单独顶点色），build 时一次性建网格。
    col：侧面颜色；top / front：顶面、正面（朝镜头 -y）颜色，不给就用 col。mat：材质号。"""

    def __init__(self):
        self.B, self.Cs, self.Ct, self.Cf, self.M = [], [], [], [], []

    def box(self, x0, x1, y0, y1, z0, z1, col, top=None, front=None, mat=0):
        self.B.append(np.array([[min(x0, x1), max(x0, x1), min(y0, y1), max(y0, y1), min(z0, z1), max(z0, z1)]], float))
        c = np.asarray(col, float)[None, :4]
        self.Cs.append(c)
        self.Ct.append(np.asarray(top, float)[None, :4] if top is not None else c)
        self.Cf.append(np.asarray(front, float)[None, :4] if front is not None else c)
        self.M.append(np.array([mat]))

    def boxes(self, B, col, top=None, front=None, mat=0):
        B = np.asarray(B, float).reshape(-1, 6)
        if len(B) == 0:
            return
        n = len(B)
        col = np.asarray(col, float)
        col = np.tile(col[None, :4], (n, 1)) if col.ndim == 1 else col[:, :4]
        self.B.append(B)
        self.Cs.append(col)
        if top is None:
            self.Ct.append(col)
        else:
            t = np.asarray(top, float)
            self.Ct.append(np.tile(t[None, :4], (n, 1)) if t.ndim == 1 else t[:, :4])
        if front is None:
            self.Cf.append(col)
        else:
            f = np.asarray(front, float)
            self.Cf.append(np.tile(f[None, :4], (n, 1)) if f.ndim == 1 else f[:, :4])
        self.M.append(np.full(n, mat) if np.ndim(mat) == 0 else np.asarray(mat))

    def __len__(self):
        return sum(len(b) for b in self.B)

    def build(self, name, mats, coll=None, shadow=True, shade=True):
        if not self.B:
            return None
        B = np.concatenate(self.B)
        Cs, Ct, Cf = np.concatenate(self.Cs), np.concatenate(self.Ct), np.concatenate(self.Cf)
        Mi = np.concatenate(self.M).astype(np.int32)
        n = len(B)
        X = np.stack([B[:, 0], B[:, 1]], 1)[:, _CX]
        Y = np.stack([B[:, 2], B[:, 3]], 1)[:, _CY]
        Z = np.stack([B[:, 4], B[:, 5]], 1)[:, _CZ]
        P = np.stack([X, Y, Z], -1)                       # n, 8, 3
        V = P[:, _FACES.ravel(), :].reshape(-1, 3)         # n*24
        col = np.stack([Cf, Cs, Cs, Cs, Ct, Cs], 1).copy()  # n, 6, 4
        if shade:
            col[:, :, :3] *= _SHADE[None, :, None]
        col[:, :, 3] = 1.0
        VC = np.repeat(col, 4, axis=1).reshape(-1, 4)
        nv, nf = n * 24, n * 6
        me = bpy.data.meshes.new(name)
        me.vertices.add(nv)
        me.vertices.foreach_set("co", V.astype(np.float32).ravel())
        me.loops.add(nv)
        me.loops.foreach_set("vertex_index", np.arange(nv, dtype=np.int32))
        me.polygons.add(nf)
        me.polygons.foreach_set("loop_start", np.arange(0, nv, 4, dtype=np.int32))
        me.update(calc_edges=True)
        for m in mats:
            me.materials.append(m)
        me.polygons.foreach_set("material_index", np.repeat(Mi, 6))
        attr = me.color_attributes.new("col", 'FLOAT_COLOR', 'POINT')
        attr.data.foreach_set("color", VC.astype(np.float32).ravel())
        ob = bpy.data.objects.new(name, me)
        (coll or bpy.context.scene.collection).objects.link(ob)
        ob.visible_shadow = shadow
        return ob


def jitter(col, rng, k=0.06):
    c = np.array(col, float)
    c[:3] *= rng.uniform(1 - k, 1 + k)
    c[3] = 1
    return c


def vox_blob(vb, cx, cy, cz, rx, ry, rz, cell, pal, rng, fill=0.85, top_lift=0.25, mat=0, flat_bottom=0.35):
    """椭球形的一团体素（树冠、灌木、竹叶团）：只留表层，越往上越亮。pal：从暗到亮的几种颜色。"""
    nx, ny, nz = max(1, int(rx / cell)), max(1, int(ry / cell)), max(1, int(rz / cell))
    gx, gy, gz = np.meshgrid(np.arange(-nx, nx + 1), np.arange(-ny, ny + 1), np.arange(-nz, nz + 1), indexing='ij')
    gx, gy, gz = gx.ravel(), gy.ravel(), gz.ravel()
    d = (gx * cell / rx) ** 2 + (gy * cell / ry) ** 2 + (gz * cell / rz) ** 2
    rs = np.random.RandomState(rng.randint(0, 1 << 30))
    wob = 1.0 + 0.35 * (rs.rand(len(d)) - 0.5)
    keep = (d * wob < 1.0) & (d * wob > 0.45) & (gz * cell > -rz * flat_bottom - 1e-6)
    keep &= rs.rand(len(d)) < fill
    gx, gy, gz = gx[keep], gy[keep], gz[keep]
    if len(gx) == 0:
        return 0
    x, y, z = cx + gx * cell, cy + gy * cell, cz + gz * cell
    h = (gz * cell / rz + 1) / 2                                  # 0..1
    pal = [np.asarray(p, float) for p in pal]
    k = np.clip(h * (len(pal) - 1) + rs.randn(len(h)) * 0.6 + top_lift, 0, len(pal) - 1).astype(int)
    cols = np.array([pal[i] for i in k])
    cols[:, :3] *= (0.92 + 0.16 * rs.rand(len(k)))[:, None]
    hc = cell / 2
    B = np.stack([x - hc, x + hc, y - hc, y + hc, z - hc, z + hc], 1)
    vb.boxes(B, cols, mat=mat)
    return len(B)


def vox_hills(vb, y0, y1, xa, xb, base, amp, cell, col, rng, scale=18.0, top=None, cols_by_h=None):
    """一排体素山（每列一根柱子，高度按噪声），远景用。"""
    xs = np.arange(xa, xb, cell)
    rs = np.random.RandomState(rng.randint(0, 1 << 30))
    ph = rs.rand(4) * 100
    h = base + amp * (0.5 + 0.3 * np.sin(xs / scale + ph[0]) + 0.15 * np.sin(xs / (scale * 0.37) + ph[1])
                      + 0.08 * np.sin(xs / (scale * 0.13) + ph[2]))
    h = np.round(h / cell) * cell
    ys = y0 + (y1 - y0) * rs.rand(len(xs))
    B = np.stack([xs, xs + cell, ys, ys + (y1 - y0) * 0.3 + cell, np.full_like(xs, -8.0), h], 1)
    vb.boxes(B, col, top=top)
    return xs, h


def vox_ridge(vb, y0, y1, xa, xb, base, hmin, hmax, cell, col, rng, n_peaks, slope=(0.35, 0.75), top=None):
    """第四轮：有尖峰的山脊（几座三角形山峰取最大 + 一点碎齿），代替 vox_hills 的正弦起伏（远看像台阶）。返回 (xs, h)。"""
    xs = np.arange(xa, xb, cell)
    rs = np.random.RandomState(rng.randint(0, 1 << 30))
    h = np.full(len(xs), float(base))
    for _ in range(n_peaks):
        xc = rs.uniform(xa, xb)
        ph = rs.uniform(hmin, hmax)
        sl = rs.uniform(*slope) * (1.0 + 0.4 * (rs.rand() - 0.5))
        sl2 = sl * rs.uniform(0.7, 1.4)                         # 两坡不对称
        d = xs - xc
        h = np.maximum(h, ph - np.where(d < 0, -d * sl, d * sl2))
    h += (rs.rand(len(xs)) - 0.5) * cell * 1.2 * np.clip((h - base) / max(1e-3, hmax - base), 0.2, 1.0)
    h = np.round(h / cell) * cell
    ys = y0 + 0.15 * (y1 - y0) * rs.rand(len(xs))          # 同一道山脊几乎同一深度（深浅不一会出竖条纹）
    B = np.stack([xs, xs + cell, ys, ys + (y1 - y0) * 0.5 + cell, np.full_like(xs, -8.0), h], 1)
    vb.boxes(B, col, top=top)
    return xs, h


# ================================================================ 材质
def _whitenoise(nb, vec):
    n = nb.node("ShaderNodeTexWhiteNoise")
    n.noise_dimensions = '3D'
    nb.link(vec, n.inputs['Vector'])
    return n.outputs['Value']


def _vmath(nb, op, a, b=None, scale=None):
    n = nb.node("ShaderNodeVectorMath", operation=op)
    nb._set(n.inputs[0], a)
    if b is not None:
        nb._set(n.inputs[1], b)
    if scale is not None:
        n.inputs['Scale'].default_value = scale
    return n.outputs[0]


def mat_px(name, texel=0.1, var=0.12, near=3.0, far=46.0, amount=0.9, rough=0.85, spec=0.15, emis=0.0, dim=1.0,
           dim_near=2.0, dim_far=14.0, sat=1.0, wet=0.0, wet_scale=0.3, wet_rough=0.05, low_fog=0.0, fog=None,
           fog_emit=0.9, wet_thr=0.5, double=True, glow=0.0, metal=0.0, streak=0.0, wet_stretch=1.0, wet_dark=0.7):
    """体素风环境材质。顶点色 × 像素格噪声（texel 米一格）；远处降饱和（sat）、压暗（dim）、混雾（fog）。
    wet > 0：按噪声铺水洼（低粗糙度、颜色压暗），屏幕空间反射照出人和灯。glow：自发光强度（灯、窗）。"""
    key = ("px", name)
    if key in _MATS:
        return _MATS[key]
    m = bpy.data.materials.new(name)
    nb = NB(m)
    col = nb.out(nb.attr('col'), 'Color')
    g = nb.geo()
    P = nb.out(g, 'Position')
    N = nb.out(g, 'Normal')
    Pp = nb.sep(P)
    # 像素格噪声：位置往面里缩半格再取整，同一格同一个值
    q = _vmath(nb, 'SUBTRACT', P, _vmath(nb, 'SCALE', N, scale=texel * 0.5))
    q = _vmath(nb, 'SCALE', q, scale=1.0 / texel)
    q = _vmath(nb, 'FLOOR', q)
    wn = _whitenoise(nb, q)
    kv = nb.math('ADD', 1.0 - var, nb.math('MULTIPLY', wn, 2 * var))
    if streak > 0:       # 木纹：沿 x 拉长的条纹
        sv = nb.node("ShaderNodeTexNoise")
        mp = nb.node("ShaderNodeMapping")
        mp.inputs['Scale'].default_value = (0.25, 6.0, 6.0)
        nb.link(P, mp.inputs['Vector'])
        nb.link(mp.outputs[0], sv.inputs['Vector'])
        sv.inputs['Scale'].default_value = 3.0
        sv.inputs['Detail'].default_value = 3.0
        kv = nb.math('MULTIPLY', kv, nb.math('ADD', 1.0 - streak, nb.math('MULTIPLY', nb.out(sv, 'Factor'), 2 * streak)))
    cmul = nb.node("ShaderNodeMix", data_type='RGBA')
    cmul.blend_type = 'MULTIPLY'
    nb._set(nb.inp(cmul, 'Factor', 'VALUE'), 1.0)
    nb.link(col, nb.inp(cmul, 'A', 'RGBA'))
    cv = nb.node("ShaderNodeCombineColor")
    for s in ('Red', 'Green', 'Blue'):
        nb.link(kv, cv.inputs[s])
    nb.link(cv.outputs[0], nb.inp(cmul, 'B', 'RGBA'))
    base = nb.out(cmul, 'Result', 'RGBA')
    depth = nb.smooth(Pp.outputs['Y'], dim_near, dim_far)
    if sat < 1.0:
        hs = nb.node("ShaderNodeHueSaturation")
        nb.link(base, hs.inputs['Color'])
        nb.link(nb.math('SUBTRACT', 1.0, nb.math('MULTIPLY', depth, 1.0 - sat)), hs.inputs['Saturation'])
        base = hs.outputs[0]
    rough_s = rough
    if wet > 0:
        wv = nb.node("ShaderNodeTexNoise")
        if wet_stretch != 1.0:          # 第四轮：水洼沿 x 拉长（积水顺着地面铺开，不像一团团积雪）
            wmp = nb.node("ShaderNodeMapping")
            wmp.inputs['Scale'].default_value = (1.0 / wet_stretch, 1.0, 1.0)
            nb.link(P, wmp.inputs['Vector'])
            nb.link(wmp.outputs[0], wv.inputs['Vector'])
        else:
            nb.link(P, wv.inputs['Vector'])
        wv.inputs['Scale'].default_value = wet_scale
        wv.inputs['Detail'].default_value = 4.0
        wv.inputs['Roughness'].default_value = 0.6
        pud = nb.math('MULTIPLY', nb.smooth(nb.out(wv, 'Factor'), wet_thr, wet_thr + 0.05), wet)
        base = nb.mix(nb.math('MULTIPLY', pud, wet_dark), base, nb.rgb((0.0, 0.0, 0.0, 1)))
        rough_s = nb.math('ADD', wet_rough, nb.math('MULTIPLY', nb.math('SUBTRACT', 1.0, pud), max(0.0, rough - wet_rough)))
    f = nb.math('MULTIPLY', nb.smooth(Pp.outputs['Y'], near, far), amount)
    if low_fog > 0:
        f2 = nb.math('MULTIPLY', nb.math('MULTIPLY', nb.smooth(Pp.outputs['Z'], 2.5, -0.3), nb.smooth(Pp.outputs['Y'], 4.0, 16.0)),
                     low_fog)
        f = nb.math('MAXIMUM', f, f2)
    if dim < 1.0:
        kd = nb.math('SUBTRACT', 1.0, nb.math('MULTIPLY', depth, 1.0 - dim))
        base = nb.mix(kd, nb.rgb((0, 0, 0, 1)), base)
    fogc = nb.rgb(hexc(fog or CFG["fog"]))
    col2 = nb.mix(f, base, fogc)
    p = nb.principled(col2, rough=0.5, spec=spec, emission=col2, emis_strength=0.0)
    nb._set(p.inputs['Roughness'], rough_s)
    if metal:
        p.inputs['Metallic'].default_value = metal
    nb.link(nb.math('ADD', nb.math('MULTIPLY', f, fog_emit), emis + glow), p.inputs['Emission Strength'])
    nb.output(p)
    m.use_backface_culling = not double
    _MATS[key] = m
    return m


def mat_env(name, near=3.0, far=46.0, amount=0.9, rough=0.85, emis=0.08, low_fog=0.0, double=True, spec=0.12, dim=1.0):
    """第二轮的环境材质（保留接口）：按世界深度 y 往雾色混；dim < 1 = 远处整体再压暗一点。"""
    key = ("env", name)
    if key in _MATS:
        return _MATS[key]
    m = bpy.data.materials.new(name)
    nb = NB(m)
    col = nb.out(nb.attr('col'), 'Color')
    g = nb.geo()
    Pp = nb.sep(nb.out(g, 'Position'))
    f = nb.math('MULTIPLY', nb.smooth(Pp.outputs['Y'], near, far), amount)
    if low_fog > 0:
        f2 = nb.math('MULTIPLY', nb.math('MULTIPLY', nb.smooth(Pp.outputs['Z'], 2.5, -0.3), nb.smooth(Pp.outputs['Y'], 4.0, 16.0)), low_fog)
        f = nb.math('MAXIMUM', f, f2)
    fogc = nb.rgb(hexc(CFG["fog"]))
    col2 = nb.mix(f, col, fogc)
    if dim < 1.0:
        k = nb.math('SUBTRACT', 1.0, nb.math('MULTIPLY', nb.smooth(Pp.outputs['Y'], 2.0, 14.0), 1.0 - dim))
        col2 = nb.mix(k, nb.rgb((0, 0, 0, 1)), col2)
    p = nb.principled(col2, rough=rough, spec=spec, emission=col2, emis_strength=emis)
    nb.link(nb.math('ADD', nb.math('MULTIPLY', f, 0.9), emis), p.inputs['Emission Strength'])
    nb.output(p)
    m.use_backface_culling = not double
    _MATS[key] = m
    return m


def mat_glow(name, strength=2.0, fog=None, near=20.0, far=160.0, amount=0.0):
    """自发光（灯、窗）。amount > 0：远处的灯往雾色混、变暗（远处城市的窗不抢人）。"""
    key = ("glow", name)
    if key in _MATS:
        return _MATS[key]
    m = bpy.data.materials.new(name)
    nb = NB(m)
    col = nb.out(nb.attr('col'), 'Color')
    st = strength
    if amount > 0:
        g = nb.geo()
        Pp = nb.sep(nb.out(g, 'Position'))
        f = nb.math('MULTIPLY', nb.smooth(Pp.outputs['Y'], near, far), amount)
        col = nb.mix(f, col, nb.rgb(hexc(fog or CFG["fog"])))
        st = nb.math('MULTIPLY', nb.math('SUBTRACT', 1.0, nb.math('MULTIPLY', f, 0.85)), strength)
    p = nb.principled(col, rough=0.6, spec=0.1, emission=col, emis_strength=1.0)
    nb._set(p.inputs['Emission Strength'], st)
    nb.output(p)
    _MATS[key] = m
    return m


def mat_alpha_plane(name, strength=1.0):
    """顶点色 + 顶点 alpha 的自发光透明片（光柱、雾片、雨丝）。"""
    key = ("aplane", name)
    if key in _MATS:
        return _MATS[key]
    m = bpy.data.materials.new(name)
    nb = NB(m)
    a = nb.attr('col')
    em = nb.node("ShaderNodeEmission")
    nb.link(nb.out(a, 'Color'), em.inputs['Color'])
    em.inputs['Strength'].default_value = strength
    tr = nb.node("ShaderNodeBsdfTransparent")
    mx = nb.node("ShaderNodeMixShader")
    nb.link(nb.out(a, 'Alpha'), mx.inputs['Factor'])
    nb.link(tr.outputs[0], mx.inputs[1])
    nb.link(em.outputs[0], mx.inputs[2])
    o = nb.node("ShaderNodeOutputMaterial")
    nb.link(mx.outputs[0], o.inputs['Surface'])
    m.surface_render_method = 'BLENDED'
    m.use_backface_culling = False
    _MATS[key] = m
    return m


def mat_water(name, col="#24384A", rough=0.04, fog=None, near=10.0, far=80.0, amount=0.7):
    key = ("water", name)
    if key in _MATS:
        return _MATS[key]
    m = bpy.data.materials.new(name)
    nb = NB(m)
    g = nb.geo()
    Pp = nb.sep(nb.out(g, 'Position'))
    f = nb.math('MULTIPLY', nb.smooth(Pp.outputs['Y'], near, far), amount)
    c = nb.mix(f, nb.rgb(hexc(col)), nb.rgb(hexc(fog or CFG["fog"])))
    p = nb.principled(c, rough=rough, spec=0.6, emission=c, emis_strength=0.0)
    nb.link(nb.math('MULTIPLY', f, 0.6), p.inputs['Emission Strength'])
    nv = nb.node("ShaderNodeTexNoise")
    nv.inputs['Scale'].default_value = 3.0
    bm = nb.node("ShaderNodeBump")
    bm.inputs['Strength'].default_value = 0.08
    nb.link(nv.outputs['Factor'], bm.inputs['Height'])
    nb.link(bm.outputs['Normal'], p.inputs['Normal'])
    nb.output(p)
    _MATS[key] = m
    return m


# ================================================================ 世界、灯、合成
def setup_world(horizon, top, amb, amb_strength=0.7, glow=None, glow_dir=(1.0, 0.0, 0.3), glow_size=0.35, mid=None):
    """天空：地平线 → (mid) → 顶的渐变，可选一团太阳 / 月亮方向的光晕；amb = 照明用的环境色（不显示）。"""
    w = bpy.data.worlds.new("W13")
    bpy.context.scene.world = w
    try:
        w.use_nodes = True
    except Exception:
        pass
    nt = w.node_tree
    nt.nodes.clear()
    a = nt.nodes.new("ShaderNodeBackground")
    a.inputs['Color'].default_value = hexc(amb)
    a.inputs['Strength'].default_value = amb_strength
    tc = nt.nodes.new("ShaderNodeTexCoord")
    sp = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(tc.outputs['Generated'], sp.inputs[0])

    def mixc(fac_sock, ca, cb):
        mx = nt.nodes.new("ShaderNodeMix")
        mx.data_type = 'RGBA'
        nt.links.new(fac_sock, [s for s in mx.inputs if s.name == 'Factor' and s.type == 'VALUE'][0])
        sa = [s for s in mx.inputs if s.name == 'A' and s.type == 'RGBA'][0]
        sb = [s for s in mx.inputs if s.name == 'B' and s.type == 'RGBA'][0]
        if isinstance(ca, bpy.types.NodeSocket):
            nt.links.new(ca, sa)
        else:
            sa.default_value = ca
        if isinstance(cb, bpy.types.NodeSocket):
            nt.links.new(cb, sb)
        else:
            sb.default_value = cb
        return [s for s in mx.outputs if s.name == 'Result' and s.type == 'RGBA'][0]

    def rng_(v, a0, a1):
        mr = nt.nodes.new("ShaderNodeMapRange")
        mr.interpolation_type = 'SMOOTHSTEP'
        nt.links.new(v, mr.inputs['Value'])
        mr.inputs['From Min'].default_value = a0
        mr.inputs['From Max'].default_value = a1
        return mr.outputs['Result']

    if mid:
        c1 = mixc(rng_(sp.outputs['Z'], 0.0, 0.18), hexc(horizon), hexc(mid))
        sky = mixc(rng_(sp.outputs['Z'], 0.12, 0.5), c1, hexc(top))
    else:
        sky = mixc(rng_(sp.outputs['Z'], 0.0, 0.5), hexc(horizon), hexc(top))
    if glow:
        d = Vector(glow_dir).normalized()
        dot = nt.nodes.new("ShaderNodeVectorMath")
        dot.operation = 'DOT_PRODUCT'
        nt.links.new(tc.outputs['Generated'], dot.inputs[0])
        dot.inputs[1].default_value = d
        sky = mixc(rng_(dot.outputs['Value'], 1.0 - glow_size, 1.0), sky, hexc(glow))
    cam = nt.nodes.new("ShaderNodeBackground")
    nt.links.new(sky, cam.inputs['Color'])
    lp = nt.nodes.new("ShaderNodeLightPath")
    ms = nt.nodes.new("ShaderNodeMixShader")
    nt.links.new(lp.outputs['Is Camera Ray'], ms.inputs[0])
    nt.links.new(a.outputs[0], ms.inputs[1])
    nt.links.new(cam.outputs[0], ms.inputs[2])
    out = nt.nodes.new("ShaderNodeOutputWorld")
    nt.links.new(ms.outputs[0], out.inputs['Surface'])
    return w, a


def add_sun(col, energy, az, el, rim_col, rim_energy, rim_az=60.0, rim_el=30.0, angle=7.0):
    def mk(name, c, e, a, l, shadow):
        ld = bpy.data.lights.new(name, 'SUN')
        ld.energy = e
        ld.color = c
        ld.angle = math.radians(angle)
        try:
            ld.use_shadow = shadow
        except Exception:
            pass
        ob = bpy.data.objects.new(name, ld)
        bpy.context.scene.collection.objects.link(ob)
        a, l = math.radians(a), math.radians(l)
        to_l = Vector((math.cos(a) * math.cos(l), math.sin(a) * math.cos(l), math.sin(l)))
        ob.rotation_euler = (-to_l).to_track_quat('-Z', 'Y').to_euler()
        return ob
    return mk("sun", col, energy, az, el, True), mk("rim", rim_col, rim_energy, rim_az, rim_el, False)


# 第四轮：人物专用灯光（灯光链接，只照人）。(背后轮廓光强度, 正面补光强度)；暗场景加大。
CHAR_LIGHT = {"rain": (3.5, 1.3), "rainnight": (4.0, 1.5), "moon": (3.6, 1.3), "misty": (3.2, 1.2), "dusk": (3.2, 1.1),
              "snow": (2.6, 0.9), "sunny": (3.0, 1.0), "morning": (2.8, 0.9), "autumn": (2.8, 0.9), "crown": (4.6, 1.3), "crownrain": (4.6, 1.3)}   # 12-16 小修：crown 3.4/1.2 → 4.6/1.3


def char_lights(coll, objs, stage):
    """左后上、右后上两盏轮廓光 + 机位方向一盏补光，都只照 objs（人物）。颜色取主题轮廓光色和白色的一半。"""
    if not objs:
        return []
    rx = bpy.data.collections.get("CHAR_RX") or bpy.data.collections.new("CHAR_RX")
    for ob in objs:
        if ob.name not in rx.objects:
            rx.objects.link(ob)
    rim_e, fill_e = CHAR_LIGHT.get(stage.get("preset", ""), (2.8, 1.0))
    try:
        rc = tuple(stage["rim"].data.color)
    except Exception:
        rc = (0.9, 0.92, 1.0)
    rc = tuple(0.45 * c + 0.55 for c in rc)
    if stage.get("char_rim"):                # 12-16 第八轮小修：场地指定轮廓光颜色（王冠庭院用冷色，和红墙拉开）
        rc = tuple(stage["char_rim"])
    out = []
    for nm, (az, el, e, col) in dict(crimL=(125.0, 38.0, rim_e, rc), crimR=(55.0, 30.0, rim_e * 0.75, rc),
                                     cfill=(-90.0, 18.0, fill_e, (1.0, 0.98, 0.95))).items():
        ld = bpy.data.lights.new(nm, 'SUN')
        ld.energy = e
        ld.color = col
        ld.angle = math.radians(4.0)
        try:
            ld.use_shadow = False
        except Exception:
            pass
        ob = bpy.data.objects.new(nm, ld)
        coll.objects.link(ob)
        a, l = math.radians(az), math.radians(el)
        to_l = Vector((math.cos(a) * math.cos(l), math.sin(a) * math.cos(l), math.sin(l)))
        ob.rotation_euler = (-to_l).to_track_quat('-Z', 'Y').to_euler()
        try:
            ob.light_linking.receiver_collection = rx
        except Exception as e2:
            print("CHAR_LIGHT_FAIL", e2, flush=True)
        out.append(ob)
    return out


def add_point(name, loc, col, energy, radius=0.2, coll=None, shadow=False, kind='POINT'):
    ld = bpy.data.lights.new(name, kind)
    ld.energy = energy
    ld.color = col[:3] if len(col) >= 3 else col
    try:
        ld.shadow_soft_size = radius
        ld.use_shadow = shadow
    except Exception:
        pass
    ob = bpy.data.objects.new(name, ld)
    (coll or bpy.context.scene.collection).objects.link(ob)
    ob.location = loc
    return ob


def setup_comp(glare=0.6, thr=0.85, size=6, vignette=0.25, lift=(1, 1, 1), gamma=(1, 1, 1), gain=(1, 1, 1), sat=1.0,
               contrast=0.0):
    """合成器：辉光（Fog Glow）+ 暗角 + 调色。Blender 5.x 用 compositing_node_group。"""
    sc = bpy.context.scene
    try:
        ng = bpy.data.node_groups.new("comp13", "CompositorNodeTree")
        try:
            ng.interface.new_socket("Image", in_out='OUTPUT', socket_type='NodeSocketColor')
        except Exception:
            pass
        sc.compositing_node_group = ng
        N = ng.nodes
        rl = N.new("CompositorNodeRLayers")
        img = rl.outputs['Image']
        if glare > 0:
            gl = N.new("CompositorNodeGlare")
            gl.inputs['Type'].default_value = 'Fog Glow'
            try:
                gl.inputs['Quality'].default_value = 'Medium'
            except Exception:
                pass
            gl.inputs['Threshold'].default_value = thr
            gl.inputs['Strength'].default_value = glare
            gl.inputs['Size'].default_value = size / 9.0 if size > 1 else size
            ng.links.new(img, gl.inputs['Image'])
            img = gl.outputs['Image']
        cb = N.new("CompositorNodeColorBalance")
        ng.links.new(img, cb.inputs['Image'])
        for nm, v in (('Lift', lift), ('Gamma', gamma), ('Gain', gain)):
            s = [s for s in cb.inputs if s.name == nm and s.type == 'RGBA'][0]
            s.default_value = (v[0], v[1], v[2], 1.0)
        img = cb.outputs['Image']
        if sat != 1.0 or contrast:
            hs = N.new("CompositorNodeHueSat")
            ng.links.new(img, hs.inputs['Image'])
            hs.inputs['Saturation'].default_value = sat
            img = hs.outputs['Image']
            if contrast:
                bc = N.new("CompositorNodeBrightContrast")
                ng.links.new(img, bc.inputs['Image'])
                bc.inputs['Contrast'].default_value = contrast
                img = bc.outputs['Image']
        if vignette > 0:
            el = N.new("CompositorNodeEllipseMask")
            el.inputs['Size'].default_value = (0.92, 0.86, 0.0)[:len(el.inputs['Size'].default_value)]
            bl = N.new("CompositorNodeBlur")
            try:
                bl.inputs['Size'].default_value = (260.0, 260.0)[:len(bl.inputs['Size'].default_value)]
            except Exception:
                pass
            ng.links.new(el.outputs['Mask'], bl.inputs['Image'])
            mx = N.new("ShaderNodeMix")
            mx.data_type = 'RGBA'
            mx.blend_type = 'MULTIPLY'
            fac = [s for s in mx.inputs if s.name == 'Factor' and s.type == 'VALUE'][0]
            fac.default_value = 1.0
            # 暗角：mask 0 → (1 - vignette)，1 → 1
            mr = N.new("ShaderNodeMapRange")
            ng.links.new(bl.outputs['Image'], mr.inputs['Value'])
            mr.inputs['To Min'].default_value = 1.0 - vignette
            mr.inputs['To Max'].default_value = 1.0
            ng.links.new(img, [s for s in mx.inputs if s.name == 'A' and s.type == 'RGBA'][0])
            ng.links.new(mr.outputs['Result'], [s for s in mx.inputs if s.name == 'B' and s.type == 'RGBA'][0])
            img = [s for s in mx.outputs if s.name == 'Result' and s.type == 'RGBA'][0]
        go = N.new("NodeGroupOutput")
        ng.links.new(img, go.inputs[0])
        return ng
    except Exception as e:
        print("COMP_FAIL", e, flush=True)
        return None


# ================================================================ 几何小件（第二轮接口保留）
def box(mb, x0, x1, y0, y1, z0, z1, col, top=None, front=None):
    V = [(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0), (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1)]
    F = [(0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7), (4, 5, 6, 7), (3, 2, 1, 0)]
    c = np.array(col, dtype=float)
    t = np.array(top, dtype=float) if top is not None else c
    f = np.array(front, dtype=float) if front is not None else c
    for k, face in enumerate(F):
        cc = t if k == 4 else (f if k == 0 else c * (0.85 if k in (1, 3) else 0.7))
        cc = np.array(cc, dtype=float)
        cc[3] = 1
        mb.add([V[i] for i in face], [(0, 1, 2, 3)], 0, vcolors=np.tile(cc, (4, 1)), smooth=False)


def cyl(mb, x, y, z0, z1, r, col, sides=10, top_col=None):
    V, F, Cc = [], [], []
    c = np.array(col, dtype=float)
    for zz in (z0, z1):
        for s in range(sides):
            a = 2 * math.pi * s / sides
            V.append((x + r * math.cos(a), y + r * math.sin(a), zz))
            Cc.append(c)
    for s in range(sides):
        s2 = (s + 1) % sides
        F.append((s, s2, sides + s2, sides + s))
    F.append(tuple(range(sides, 2 * sides)))
    mb.add(np.array(V), F, 0, vcolors=np.array(Cc), smooth=True)


def strut(mb, p0, p1, r, col, sides=6):
    a, b = np.array(p0, float), np.array(p1, float)
    d = b - a
    L = np.linalg.norm(d)
    d /= L
    u = np.cross(d, [0, 1.0, 0]) if abs(d[1]) < 0.9 else np.cross(d, [1.0, 0, 0])
    u /= np.linalg.norm(u)
    w = np.cross(d, u)
    V, F = [], []
    for e in (a, b):
        for k in range(sides):
            t = 2 * math.pi * k / sides
            V.append(e + r * (math.cos(t) * u + math.sin(t) * w))
    for k in range(sides):
        k2 = (k + 1) % sides
        F.append((k, k2, sides + k2, sides + k))
    mb.add(np.array(V), F, 0, vcolors=np.tile(np.array(col, float), (len(V), 1)), smooth=True)


def quad_uv(ob):
    me = ob.data
    uv = me.uv_layers.new(name="UVMap")
    for poly in me.polygons:
        for li, (u, v) in zip(poly.loop_indices, ((0, 1), (1, 1), (1, 0), (0, 0))):
            uv.data[li].uv = (u, v)


def vbeam(vb, p0, p1, w, col, step=None):
    """两点之间一串小方块（斜撑、钢索、梯子扶手）。"""
    a, b = np.array(p0, float), np.array(p1, float)
    L = np.linalg.norm(b - a)
    step = step or w
    n = max(1, int(L / step))
    t = (np.arange(n) + 0.5) / n
    P = a[None] + (b - a)[None] * t[:, None]
    h = w / 2
    vb.boxes(np.stack([P[:, 0] - h, P[:, 0] + h, P[:, 1] - h, P[:, 1] + h, P[:, 2] - L / n / 2 - h * 0.2,
                       P[:, 2] + L / n / 2 + h * 0.2], 1) if abs(b[2] - a[2]) > abs(b[0] - a[0]) else
             np.stack([P[:, 0] - L / n / 2 - h * 0.2, P[:, 0] + L / n / 2 + h * 0.2, P[:, 1] - h, P[:, 1] + h, P[:, 2] - h,
                       P[:, 2] + h], 1), col)


# ================================================================ 平台（第三轮：照概念图的厚实浮台）
def build_platforms(coll, plats, style, rng, mats, P=None):
    """style：wood（竹林：木板 + 金包角）、lacquer（道场：朱漆梁 + 金包角）、steel（屋顶：钢板 + 铆钉 + 桁架 + 暖灯条）、
    stone（石台 + 青苔 + 小灯）、marble（白石 + 金饰，雪景）、concrete（浅色水泥 + 灯条）。
    mats：dict(top=表面材质, glow=灯材质)。P：预设（moss / snow / wet 等）。返回物体列表。"""
    P = P or {}
    vb, vg = VoxB(), VoxB()
    T = PLAT_T
    y0, y1 = PD0, PD1
    for (x0, x1, z) in plats:
        L = x1 - x0
        if style == "wood":
            # 顶面：一块块木板（沿 x 0.5 米一格，进深分 3 条）
            wood = [C("#B98352"), C("#C4905C"), C("#AD7849"), C("#C99A63")]
            xs = np.arange(x0, x1 - 1e-6, 0.5)
            for yy0, yy1 in ((y0, y0 + 0.63), (y0 + 0.63, y0 + 1.27), (y0 + 1.27, y1)):
                off = rng.uniform(0, 0.25)
                for xx in xs:
                    xa, xb = max(x0, xx + off - 0.25), min(x1, xx + off + 0.25)
                    if xb - xa < 0.05:
                        continue
                    c = jitter(rng.choice(wood), rng, 0.07)
                    vb.box(xa + 0.012, xb - 0.012, yy0 + 0.012, yy1 - 0.012, z - 0.12, z, c * 0.9, top=c * 1.12, front=c)
            # 侧面：深色厚木，两层横板
            dark = [C("#6E4630"), C("#7A5034"), C("#66402B")]
            for zz0, zz1 in ((z - T, z - T * 0.55), (z - T * 0.55, z - 0.12)):
                xx = x0 - 0.04
                while xx < x1 + 0.04 - 1e-6:
                    w = min(rng.uniform(0.9, 1.6), x1 + 0.04 - xx)
                    c = jitter(rng.choice(dark), rng, 0.06)
                    vb.box(xx + 0.008, xx + w - 0.008, y0 - 0.04, y1, zz0 + 0.01, zz1 - 0.01, c, front=c * 1.05)
                    xx += w
            vb.box(x0 + 0.02, x1 - 0.02, y0 + 0.02, y1 - 0.02, z - T + 0.02, z - 0.1, C("#3A2618"))    # 芯（缝里看到的暗色）
            # 金包角 + 铆钉
            gold, gd = C("#C49A44"), C("#8E6A2A")
            for ex, sg in ((x0, 1), (x1, -1)):
                xa, xb = sorted((ex - sg * 0.06, ex + sg * 0.32))
                vb.box(xa, xb, y0 - 0.07, y1 + 0.03, z - T - 0.03, z + 0.025, gd, top=gold, front=gold)
                cx = (xa + xb) / 2
                for zz in (z - T * 0.25, z - T * 0.75):
                    vb.box(cx - 0.04, cx + 0.04, y0 - 0.1, y0 - 0.06, zz - 0.04, zz + 0.04, C("#E8C878"))
        elif style == "lacquer":
            red, red2, redt = C("#8E2A20"), C("#A23426"), C("#B4492F")
            vb.box(x0, x1, y0, y1, z - 0.1, z, red * 0.9, top=C("#9A4630"), front=redt)          # 顶面木板（暗红木）
            for xx in np.arange(x0 + 0.5, x1 - 0.1, 0.5):
                vb.box(xx - 0.01, xx + 0.01, y0 - 0.003, y1, z - 0.004, z + 0.002, C("#5A1E16"))
            vb.box(x0 + 0.03, x1 - 0.03, y0 - 0.03, y1 - 0.03, z - T, z - 0.1, red, front=red2)     # 梁身
            vb.box(x0 + 0.03, x1 - 0.03, y0 - 0.045, y0 - 0.03, z - 0.17, z - 0.14, C("#D4A64C"))   # 一道细金线
            vb.box(x0 + 0.03, x1 - 0.03, y0 - 0.045, y0 - 0.03, z - T + 0.05, z - T + 0.08, C("#5A1E16"))
            gold, gd = C("#D8AA48"), C("#9C7226")
            for ex, sg in ((x0, 1), (x1, -1)):
                xa, xb = sorted((ex - sg * 0.04, ex + sg * 0.34))
                vb.box(xa, xb, y0 - 0.08, y1 + 0.02, z - T - 0.03, z + 0.02, gd, top=gold, front=gold)
                cx = (xa + xb) / 2
                vb.box(cx - 0.07, cx + 0.07, y0 - 0.11, y0 - 0.07, z - T / 2 - 0.07, z - T / 2 + 0.07, C("#8A6420"))
                vb.box(cx - 0.035, cx + 0.035, y0 - 0.13, y0 - 0.1, z - T / 2 - 0.035, z - T / 2 + 0.035, C("#FFE3A0"))
        elif style == "steel":
            top, topd = C("#7A8598"), C("#4E5766")
            for xx in np.arange(x0, x1 - 1e-6, 1.0):                  # 顶面钢板
                xb = min(x1, xx + 1.0)
                c = jitter(top, rng, 0.05)
                vb.box(xx + 0.01, xb - 0.01, y0, y1, z - 0.06, z, c * 0.9, top=c, front=c)
            vb.box(x0, x1, y0 - 0.02, y1, z - 0.14, z - 0.06, C("#3C4350"), front=C("#6A7484"))   # 上沿
            vb.box(x0, x1, y0 - 0.02, y1, z - T, z - T + 0.08, C("#3C4350"), front=C("#5C6676"))  # 下沿
            vb.box(x0 + 0.05, x1 - 0.05, y0 + 0.04, y1 - 0.04, z - T + 0.08, z - 0.14, C("#2A303A"), front=C("#323946"))
            # 侧面桁架：每 1.2 米一格的 X / 竖撑
            nseg = max(1, int(round(L / 1.2)))
            sw = L / nseg
            hz0, hz1 = z - T + 0.08, z - 0.14
            for k in range(nseg):
                xa = x0 + k * sw
                vb.box(xa - 0.03, xa + 0.03, y0 - 0.04, y0 + 0.02, hz0, hz1, C("#4A5260"))
                n = 6
                for q in range(n):                                       # 斜撑（小方块拼的对角线）
                    t0 = (q + 0.5) / n
                    xx, zz = xa + sw * t0, hz0 + (hz1 - hz0) * t0
                    zz2 = hz1 - (hz1 - hz0) * t0
                    for zq in (zz, zz2):
                        vb.box(xx - sw / n / 2, xx + sw / n / 2, y0 - 0.035, y0 + 0.01, zq - 0.022, zq + 0.022, C("#4A5260"))
            vb.box(x1 - 0.03, x1 + 0.03, y0 - 0.04, y0 + 0.02, hz0, hz1, C("#4A5260"))
            for xx in np.arange(x0 + 0.12, x1 - 0.05, 0.5):             # 铆钉
                vb.box(xx - 0.025, xx + 0.025, y0 - 0.05, y0 - 0.02, z - 0.115, z - 0.085, C("#8E98A8"))
                vb.box(xx - 0.025, xx + 0.025, y0 - 0.05, y0 - 0.02, z - T + 0.025, z - T + 0.055, C("#8E98A8"))
            for ex, sg in ((x0, 1), (x1, -1)):                          # 端头加厚
                xa, xb = sorted((ex - sg * 0.05, ex + sg * 0.16))
                vb.box(xa, xb, y0 - 0.06, y1 + 0.02, z - T - 0.02, z + 0.02, C("#3A414D"), front=C("#5E6878"), top=C("#6E7888"))
            # 暖灯条：正面中间一条 + 底面两条
            lc = C(P.get("lamp", "#FFB45A"))
            cx = (x0 + x1) / 2
            lw = min(0.7, L * 0.18)
            vb.box(cx - lw - 0.05, cx + lw + 0.05, y0 - 0.06, y0 - 0.03, z - T / 2 - 0.08, z - T / 2 + 0.06, C("#262B33"))
            vg.box(cx - lw, cx + lw, y0 - 0.08, y0 - 0.05, z - T / 2 - 0.045, z - T / 2 + 0.025, lc)
            for xx in (x0 + L * 0.22, x1 - L * 0.22):
                vg.box(xx - 0.35, xx + 0.35, -0.4, 0.4, z - T - 0.015, z - T + 0.005, lc)
        elif style in ("stone", "marble", "concrete"):
            if style == "stone":
                pal, side, trim = [C("#8A9097"), C("#7E858D"), C("#959BA2")], C("#5E646C"), C("#4E545C")
            elif style == "marble":
                pal, side, trim = [C("#D8D4DA"), C("#CFCAD2"), C("#E2DEE4")], C("#B9B3BF"), C("#C9A85A")
            else:
                pal, side, trim = [C("#C9CCD0"), C("#BEC2C7"), C("#D3D6DA")], C("#A9AEB5"), C("#8A9098")
            for xx in np.arange(x0, x1 - 1e-6, 0.75):
                xb = min(x1, xx + 0.75)
                for yy0, yy1 in ((y0, 0.0), (0.0, y1)):
                    c = jitter(rng.choice(pal), rng, 0.06)
                    vb.box(xx + 0.015, xb - 0.015, yy0 + 0.015, yy1 - 0.015, z - 0.14, z, c * 0.92, top=c, front=c)
            xx = x0 - 0.03
            while xx < x1 + 0.03 - 1e-6:                            # 侧面石块（错缝）
                w = min(rng.uniform(0.6, 1.1), x1 + 0.03 - xx)
                for zz0, zz1 in ((z - T, z - T * 0.5), (z - T * 0.5, z - 0.14)):
                    c = jitter(side, rng, 0.08)
                    vb.box(xx + 0.012, xx + w - 0.012, y0 - 0.04, y1, zz0 + 0.012, zz1 - 0.012, c, front=c * 1.04)
                xx += w
            vb.box(x0, x1, y0 - 0.01, y1 - 0.03, z - T + 0.02, z - 0.16, C("#2E3236"))
            if style == "marble":
                vb.box(x0 - 0.02, x1 + 0.02, y0 - 0.06, y0 - 0.03, z - 0.2, z - 0.16, trim)
            if P.get("moss"):
                for _ in range(int(L * 3)):                           # 青苔垂边
                    xx = rng.uniform(x0 + 0.1, x1 - 0.1)
                    w = rng.uniform(0.15, 0.5)
                    h = rng.uniform(0.06, 0.22)
                    c = jitter(C(rng.choice(["#5E8A3A", "#6F9A44", "#4E7A34"])), rng, 0.08)
                    vb.box(xx - w / 2, xx + w / 2, y0 - 0.07, y0 - 0.035, z - h, z + 0.025, c)
                    vb.box(xx - w / 2, xx + w / 2, y0 - 0.04, y0 + rng.uniform(0.1, 0.5), z, z + 0.03, c, top=c * 1.1)
            if P.get("snow"):
                vb.box(x0 - 0.02, x1 + 0.02, y0 - 0.02, y1, z, z + 0.06, C("#F2F4FA"), top=C("#FFFFFF"))
                for _ in range(int(L * 2)):
                    xx = rng.uniform(x0, x1)
                    w = rng.uniform(0.1, 0.3)
                    vb.box(xx - w / 2, xx + w / 2, y0 - 0.045, y0 - 0.015, z - rng.uniform(0.04, 0.12), z + 0.04, C("#F2F4FA"))
            lc = C(P.get("lamp", "#FFC86A"))
            if style in ("stone", "concrete"):
                for ex in (x0 + 0.45, x1 - 0.45):                    # 两端小灯
                    vb.box(ex - 0.1, ex + 0.1, y0 - 0.07, y0 - 0.03, z - T * 0.62, z - T * 0.3, C("#2E3236"))
                    vg.box(ex - 0.065, ex + 0.065, y0 - 0.085, y0 - 0.06, z - T * 0.58, z - T * 0.34, lc)
                if style == "concrete":
                    cx = (x0 + x1) / 2
                    vg.box(cx - L * 0.25, cx + L * 0.25, -0.5, 0.5, z - T - 0.015, z - T + 0.005, lc)
    mt = mats["top"]
    obs = [vb.build("plat_top", [mt], coll)]
    if len(vg):
        obs.append(vg.build("plat_lamp", [mats.get("glow") or mat_glow("M_plamp", 4.0)], coll, shadow=False))
    return obs


# ================================================================ 收缩的结界
def mat_barrier(col_hex, pattern="hex"):
    """结界幕：边上一道亮线 + 往里很快变淡的一层光 + 主题花纹（hex 六角 / rune 竖符纹 / grid 全息网格），
    整体不发灰：远离边的地方几乎透明，只留一点主题色。"""
    key = "barrier"
    if key in _MATS:
        return _MATS[key]
    m = bpy.data.materials.new("M_barrier")
    nb = NB(m)
    tc = nb.node("ShaderNodeTexCoord")
    uvv = nb.out(tc, 'UV')
    uv = nb.sep(uvv)
    u, v = uv.outputs['X'], uv.outputs['Y']          # u：0 = 结界边，1 = 往外 8 米；v：高度（0..1 ≈ H+3.5 米）
    ph = nb.val(0.0)
    ph.node.name = "phase"
    al_in = nb.node("ShaderNodeValue")
    al_in.name = "alpha"
    al_in.outputs[0].default_value = 0.0
    edge = nb.math('SUBTRACT', 1.0, nb.smooth(u, 0.0, 0.008))           # 最边上一道亮线（约 6 厘米）
    glow = nb.math('POWER', nb.math('SUBTRACT', 1.0, nb.smooth(u, 0.0, 0.045)), 2.0)
    # 花纹
    vor = nb.node("ShaderNodeTexVoronoi")
    vor.feature = 'DISTANCE_TO_EDGE'
    mp = nb.node("ShaderNodeMapping")
    mp.inputs['Scale'].default_value = (8.0, 2.0 * 8.0 * 0.45, 1.0) if pattern != "rune" else (16.0, 14.0, 1.0)
    nb.link(uvv, mp.inputs['Vector'])
    mo = nb.node("ShaderNodeVectorMath", operation='ADD')
    nb.link(mp.outputs[0], mo.inputs[0])
    cmb = nb.node("ShaderNodeCombineXYZ")
    nb.link(nb.math('MULTIPLY', ph, -0.12), cmb.inputs['Y'])
    nb.link(cmb.outputs[0], mo.inputs[1])
    nb.link(mo.outputs[0], vor.inputs['Vector'])
    vor.inputs['Scale'].default_value = 1.0
    if pattern == "grid":
        line = nb.smooth(nb.math('ABSOLUTE', nb.math('SINE', nb.math('MULTIPLY', nb.math('ADD', v, nb.math('MULTIPLY', ph, -0.02)), 220.0))),
                         0.97, 1.0)
        pat = nb.math('MAXIMUM', line, nb.smooth(nb.out(vor, 'Distance'), 0.05, 0.0))
    else:
        pat = nb.smooth(nb.out(vor, 'Distance'), 0.06, 0.0)
    pat = nb.math('MULTIPLY', pat, nb.math('SUBTRACT', 1.0, nb.smooth(u, 0.05, 0.45)))
    # 往上飘的亮斑
    nz = nb.node("ShaderNodeTexNoise")
    mp2 = nb.node("ShaderNodeMapping")
    mp2.inputs['Scale'].default_value = (30.0, 4.0, 1.0)
    nb.link(uvv, mp2.inputs['Vector'])
    mo2 = nb.node("ShaderNodeVectorMath", operation='ADD')
    nb.link(mp2.outputs[0], mo2.inputs[0])
    cmb2 = nb.node("ShaderNodeCombineXYZ")
    nb.link(nb.math('MULTIPLY', ph, -0.25), cmb2.inputs['Y'])
    nb.link(cmb2.outputs[0], mo2.inputs[1])
    nb.link(mo2.outputs[0], nz.inputs['Vector'])
    nz.inputs['Scale'].default_value = 1.0
    nz.inputs['Detail'].default_value = 1.0
    spark = nb.math('MULTIPLY', nb.smooth(nb.out(nz, 'Factor'), 0.64, 0.74), nb.math('SUBTRACT', 1.0, nb.smooth(u, 0.0, 0.04)))
    # 第四轮：只留边上一道亮线 + 贴着线的一层薄光（约 0.35 米）+ 线边上一点花纹 / 亮斑；墙外的大片区域交给合成器压暗、去饱和
    a = nb.math('ADD', nb.math('MULTIPLY', edge, 1.0), nb.math('MULTIPLY', glow, 0.30))
    a = nb.math('ADD', a, nb.math('MULTIPLY', nb.math('MULTIPLY', pat, nb.math('SUBTRACT', 1.0, nb.smooth(u, 0.0, 0.11))), 0.16))
    a = nb.math('ADD', a, nb.math('MULTIPLY', spark, 0.45))
    a = nb.math('MULTIPLY', nb.math('MINIMUM', a, 1.0), al_in.outputs[0])
    base = nb.rgb(hexc(col_hex))
    hot = nb.rgb((1.0, 0.97, 0.92, 1))
    col = nb.mix(nb.math('MAXIMUM', edge, nb.math('MULTIPLY', spark, 0.7)), base, hot)
    em = nb.node("ShaderNodeEmission")
    nb.link(col, em.inputs['Color'])
    nb.link(nb.math('ADD', 1.1, nb.math('MULTIPLY', edge, 2.2)), em.inputs['Strength'])
    tr = nb.node("ShaderNodeBsdfTransparent")
    mx = nb.node("ShaderNodeMixShader")
    nb.link(a, mx.inputs['Factor'])
    nb.link(tr.outputs[0], mx.inputs[1])
    nb.link(em.outputs[0], mx.inputs[2])
    o = nb.node("ShaderNodeOutputMaterial")
    nb.link(mx.outputs[0], o.inputs['Surface'])
    m.surface_render_method = 'BLENDED'
    m.use_backface_culling = False
    _MATS[key] = m
    return m


def build_barrier(coll, H, col_hex="#B04CFF"):
    """左右两块竖着的结界幕（在玩法平面前面一点、朝镜头），x 方向从结界边往外 8 米；每帧挪到墙的位置。
    颜色 / 花纹由主题在 CFG["barrier"] 里定（render13 传进来的 col_hex 只在主题没定时用）。"""
    bc = CFG.get("barrier") or {}
    col_hex = bc.get("col", col_hex)
    m = mat_barrier(col_hex, bc.get("pattern", "hex"))
    obs = []
    for sg in (-1, 1):
        me = bpy.data.meshes.new("barrier%d" % sg)
        L = 8.0
        V = [(0, 0, -0.5), (sg * L, 0, -0.5), (sg * L, 0, H + 3), (0, 0, H + 3)]
        me.from_pydata(V, [], [(0, 1, 2, 3)])
        uv = me.uv_layers.new(name="UVMap")
        for li, (u, v) in zip(me.polygons[0].loop_indices, ((0, 0), (1, 0), (1, 1), (0, 1))):
            uv.data[li].uv = (u, v)
        me.materials.append(m)
        ob = bpy.data.objects.new("barrier%d" % sg, me)
        coll.objects.link(ob)
        ob.visible_shadow = False
        obs.append(ob)
    # 地面上一道光（结界和地面交界）
    gm = mat_alpha_plane("M_barrier_floor", 3.0)
    floor = []
    for sg in (-1, 1):
        mb = MeshBuilder()
        c = list(hexc(col_hex))
        V = [(0, -2.6, 0.012), (sg * 0.45, -2.6, 0.012), (sg * 0.45, 2.5, 0.012), (0, 2.5, 0.012)]
        mb.add(V, [(0, 1, 2, 3)], 0, vcolors=np.array([c[:3] + [0.7], c[:3] + [0.0], c[:3] + [0.0], c[:3] + [0.7]]), smooth=False)
        ob = mb.build("barfloor%d" % sg, [gm], coll)
        ob.visible_shadow = False
        floor.append(ob)
    lights = []
    for sg in (-1, 1):
        ld = bpy.data.lights.new("barl%d" % sg, 'AREA')
        ld.shape = 'RECTANGLE'
        ld.size, ld.size_y = 0.3, H
        ld.color = tuple(hexc(col_hex)[:3])
        ld.energy = 0.0
        try:
            ld.use_shadow = False
        except Exception:
            pass
        ob = bpy.data.objects.new("barl%d" % sg, ld)
        coll.objects.link(ob)
        ob.rotation_euler = (0, math.radians(90 * -sg), 0)
        lights.append(ob)
    # 12-19 第38局 v2 开关：墙外背景暗幕放在 y=+0.62（人物 y≈0 之后、场景建筑 y≥0.8 之前），
    # 只压暗墙外场景，绝不把角色染成灰白（替代全屏 2D 合成器 BoxMask）。
    dim_obs = []
    if os.environ.get("FIGHT_G38_PLAN"):
        dm = bpy.data.materials.new("M_barrier_bgdim")
        nb_d = NB(dm)
        al_d = nb_d.node("ShaderNodeValue")
        al_d.name = "alpha"
        al_d.outputs[0].default_value = 0.0
        bs_d = nb_d.node("ShaderNodeEmission")
        bs_d.inputs['Color'].default_value = (0.04, 0.03, 0.06, 1.0)
        bs_d.inputs['Strength'].default_value = 0.15
        tr_d = nb_d.node("ShaderNodeBsdfTransparent")
        mx_d = nb_d.node("ShaderNodeMixShader")
        nb_d.link(nb_d.math('MULTIPLY', al_d.outputs[0], 0.56), mx_d.inputs['Factor'])
        nb_d.link(tr_d.outputs[0], mx_d.inputs[1])
        nb_d.link(bs_d.outputs[0], mx_d.inputs[2])
        o_d = nb_d.node("ShaderNodeOutputMaterial")
        nb_d.link(mx_d.outputs[0], o_d.inputs['Surface'])
        dm.surface_render_method = 'BLENDED'
        dm.use_backface_culling = False
        for sg in (-1, 1):
            me = bpy.data.meshes.new("bardim%d" % sg)
            L_d = 22.0
            V = [(0, 0, -1.0), (sg * L_d, 0, -1.0), (sg * L_d, 0, H + 6), (0, 0, H + 6)]
            me.from_pydata(V, [], [(0, 1, 2, 3)])
            me.materials.append(dm)
            ob = bpy.data.objects.new("bardim%d" % sg, me)
            coll.objects.link(ob)
            ob.visible_shadow = False
            dim_obs.append(ob)
    return dict(obs=obs, mat=m, lights=lights, H=H, floor=floor, fmat=gm, comp=_comp_barrier(), dim_obs=dim_obs)


def _comp_barrier():
    """第四轮：墙外区域在合成器里压暗 + 去饱和（像舞台灯外的暗区），墙内不动。插在合成树最后（调色、暗角之后）。
    每帧由 update_barrier 按镜头把两道墙投到画面上，给 Box Mask 定位置。"""
    sc = bpy.context.scene
    ng = getattr(sc, "compositing_node_group", None)
    if ng is None:
        return None
    try:
        N = ng.nodes
        go = [n for n in N if n.bl_idname == "NodeGroupOutput"][0]
        src = go.inputs[0].links[0].from_socket
        hs = N.new("CompositorNodeHueSat")
        ng.links.new(src, hs.inputs['Image'])
        hs.inputs['Saturation'].default_value = 0.22
        hs.inputs['Value'].default_value = 0.40
        bm = N.new("CompositorNodeBoxMask")
        bm.inputs['Mask'].default_value = 0.0
        bm.inputs['Value'].default_value = 1.0
        bl = N.new("CompositorNodeBlur")
        try:
            bl.inputs['Size'].default_value = (18.0, 18.0)[:len(bl.inputs['Size'].default_value)]
        except Exception:
            pass
        ng.links.new(bm.outputs[0], bl.inputs['Image'])
        mr = N.new("ShaderNodeMapRange")
        ng.links.new(bl.outputs['Image'], mr.inputs['Value'])
        mr.inputs['To Min'].default_value = 0.0      # 每帧 = alpha（墙外压暗多少）
        mr.inputs['To Max'].default_value = 0.0
        mx = N.new("ShaderNodeMix")
        mx.data_type = 'RGBA'
        mx.blend_type = 'MIX'
        ng.links.new(mr.outputs['Result'], [s for s in mx.inputs if s.name == 'Factor' and s.type == 'VALUE'][0])
        ng.links.new(src, [s for s in mx.inputs if s.name == 'A' and s.type == 'RGBA'][0])
        ng.links.new(hs.outputs['Image'], [s for s in mx.inputs if s.name == 'B' and s.type == 'RGBA'][0])
        ng.links.new([s for s in mx.outputs if s.name == 'Result' and s.type == 'RGBA'][0], go.inputs[0])
        return dict(box=bm, mr=mr)
    except Exception as e:
        print("COMP_BARRIER_FAIL", e, flush=True)
        return None


def _screen_u(x, z, cam):
    """玩法平面上一点 (x, 0, z) 在画面上的横坐标（0..1）。cam = (机位, 看向, 焦距)，和 timeline.cam 一样。"""
    import timeline as TL
    loc, look, lens = cam
    rot = (Vector(look) - Vector(loc)).to_track_quat('-Z', 'Y').to_matrix()
    pc = rot.transposed() @ (Vector((x, 0.0, z)) - Vector(loc))
    return 0.5 + (pc.x / max(1e-3, -pc.z)) * lens / TL.SENSOR


def update_barrier(B, wall_half, alpha, sec, cam=None):
    m = B["mat"]
    nt = m.node_tree
    nt.nodes["phase"].outputs[0].default_value = -sec * 5.0
    nt.nodes["alpha"].outputs[0].default_value = alpha
    g38_mode = bool(os.environ.get("FIGHT_G38_PLAN"))
    y_bar = 0.58 if g38_mode else -0.62     # v2：第38局结界与暗幕放人物身后（y=+0.58），绝不盖灰在角色脸上
    for sg, ob, lo in zip((-1, 1), B["obs"], B["lights"]):
        ob.location = (sg * wall_half, y_bar, 0.0)
        ob.hide_render = alpha <= 0.01
        lo.location = (sg * (wall_half + 0.1), -0.6, B["H"] / 2)
        lo.data.energy = (75.0 if g38_mode else 110.0) * alpha
    for sg, ob in zip((-1, 1), B.get("dim_obs", [])):
        ob.location = (sg * (wall_half + 0.04), 0.64, 0.0)
        ob.hide_render = alpha <= 0.01
        ob.data.materials[0].node_tree.nodes["alpha"].outputs[0].default_value = alpha
    for sg, ob in zip((-1, 1), B.get("floor", [])):
        ob.location = (sg * wall_half, 0.0, 0.0)
        ob.scale = (1.0, 1.0, 1.0)
        ob.hide_render = True             # 第四轮：地面那道斜光条在景深里像一块粉色板子，去掉
    C = B.get("comp")
    if C:
        if g38_mode or cam is None or alpha <= 0.01:
            C["mr"].inputs['To Min'].default_value = 0.0
        else:
            zc = cam[1][2]
            uL, uR = _screen_u(-wall_half, zc, cam), _screen_u(wall_half, zc, cam)
            bm = C["box"]
            pos = bm.inputs['Position'].default_value
            pos[0], pos[1] = (uL + uR) / 2.0, 0.5
            sz = bm.inputs['Size'].default_value
            sz[0], sz[1] = max(0.001, uR - uL), 4.0
            C["mr"].inputs['To Min'].default_value = 0.78 * alpha


# ================================================================ 粒子
def build_falling(coll, rng, n, W, cols, size=(0.16, 0.035), mat=None, zr=(9, 14), yr=(-3, 10), vox=False):
    """一片片单独翻转的飘落物（竹叶、枫叶、花瓣）。vox=True：做成两格小方片（体素风）。"""
    obs = []
    params = []
    L, Wd = size
    meshes = []
    for ci, c in enumerate(cols):
        me = bpy.data.meshes.new("fall%d" % ci)
        if vox:
            vb = VoxB()
            cc = C(c)
            vb.box(-L / 2, 0, -Wd / 2, Wd / 2, -0.006, 0.006, cc)
            vb.box(0, L / 2, -Wd / 2 + Wd * 0.25, Wd / 2 + Wd * 0.25, -0.006, 0.006, cc * 0.85)
            ob_tmp = vb.build("tmpfall", [mat or mat_px("M_fall", texel=0.05, var=0.05, amount=0.6, emis=0.1)], coll)
            me = ob_tmp.data
            bpy.data.objects.remove(ob_tmp, do_unlink=True)
        else:
            me.from_pydata([(0, 0, 0), (L * 0.45, Wd, 0), (L, 0, 0), (L * 0.45, -Wd, 0)], [], [(0, 1, 2, 3)])
            a = me.color_attributes.new("col", 'FLOAT_COLOR', 'POINT')
            a.data.foreach_set("color", np.tile(C(c), 4).astype(np.float32))
            me.materials.append(mat or mat_env("M_fall", amount=0.85, emis=0.15))
        meshes.append(me)
    for k in range(n):
        ob = bpy.data.objects.new("fall%d" % k, meshes[k % len(meshes)])
        coll.objects.link(ob)
        ob.visible_shadow = False
        obs.append(ob)
        params.append(dict(x=rng.uniform(-W / 2 - 4, W / 2 + 4), y=rng.uniform(*yr), ph=rng.uniform(0, 100),
                           sp=rng.uniform(0.35, 0.6), sw=rng.uniform(0.3, 0.8), top=rng.uniform(*zr)))
    return obs, params


def update_falling(obs, params, sec):
    for ob, p in zip(obs, params):
        span = p["top"] + 1.0
        t = (sec + p["ph"]) * p["sp"]
        z = p["top"] - (t % span)
        x = p["x"] + p["sw"] * math.sin(t * 2.1) + 0.8 * math.sin(t * 0.37)
        ob.location = (x, p["y"], z)
        ob.rotation_euler = (math.sin(t * 3.1) * 1.2, math.cos(t * 2.3) * 0.8, t * 1.7)


def build_layer(coll, name, n, x0, x1, y0, y1, z0, period, size, col, rng, mat, alpha=1.0, tilt=0.0):
    """一层循环的粒子（雨丝、雪、尘埃）：两份叠在一起，竖向 period 米一循环；每帧挪物体。
    size = (宽, 厚, 高)；col：RGBA 或 RGB（alpha 用参数）。"""
    rs = np.random.RandomState(rng.randint(0, 1 << 30))
    xs = rs.uniform(x0, x1, n)
    ys = rs.uniform(y0, y1, n)
    zs = rs.uniform(0, period, n)
    w, d, h = size
    mb = MeshBuilder()
    c = list(col[:3]) + [alpha]
    V, F, Cc = [], [], []
    for rep in (0, 1):
        for i in range(n):
            x, y, z = xs[i], ys[i], z0 + zs[i] + rep * period
            k = len(V)
            dx = tilt * h
            V += [(x - w / 2, y, z), (x + w / 2, y, z), (x + w / 2 + dx, y, z + h), (x - w / 2 + dx, y, z + h)]
            F.append((k, k + 1, k + 2, k + 3))
            a2 = alpha * rs.uniform(0.5, 1.0)
            Cc += [c[:3] + [a2 * 0.2], c[:3] + [a2 * 0.2], c[:3] + [a2], c[:3] + [a2]] if h > w * 3 else [c[:3] + [a2]] * 4
    mb.add(np.array(V), F, 0, vcolors=np.array(Cc), smooth=False)
    ob = mb.build(name, [mat], coll)
    ob.visible_shadow = False
    return dict(ob=ob, period=period)


def update_layer(L, sec, speed, drift=0.0, sway=0.0):
    ob = L["ob"]
    p = L["period"]
    ob.location = (drift * sec + sway * math.sin(sec * 0.7), 0.0, -((sec * speed) % p))


# ================================================================ 小工具：光束片、雾带
def light_shafts(coll, rng, items, col=(1.0, 0.92, 0.72), name="shafts", strength=1.0):
    """斜射光束：items = [(x_top, y, z_top, 宽, 长, 角度°, alpha)]；上浓下淡、两边软。"""
    mb = MeshBuilder()
    for (xt, y, zt, w, L, ang, a) in items:
        an = math.radians(ang)
        dx, dz = math.cos(an) * L, -math.sin(an) * L
        xb, zb = xt + dx, zt + dz
        V = [(xt - w, y, zt), (xt + w, y, zt), (xb + w * 1.7, y, zb), (xb - w * 1.7, y, zb)]
        ca = [col[0], col[1], col[2], a]
        mb.add(V, [(0, 1, 2, 3)], 0, vcolors=np.array([ca, ca, ca, ca]), smooth=False)
    ob = mb.build(name, [mat_shaft("M_" + name, strength)], coll)
    me = ob.data
    uv = me.uv_layers.new(name="UVMap")
    for poly in me.polygons:                       # u：横向 0..1，v：0 = 顶、1 = 底
        for li, (u, v) in zip(poly.loop_indices, ((0, 0), (1, 0), (1, 1), (0, 1))):
            uv.data[li].uv = (u, v)
    ob.visible_shadow = False
    return ob


def mat_shaft(name, strength=1.0):
    """光束：横向中间亮、两边柔和地淡掉，顶上浓、往下渐隐；带一点慢慢流动的明暗（尘雾感）。"""
    key = ("shaft", name)
    if key in _MATS:
        return _MATS[key]
    m = bpy.data.materials.new(name)
    nb = NB(m)
    tc = nb.node("ShaderNodeTexCoord")
    uv = nb.sep(nb.out(tc, 'UV'))
    u, v = uv.outputs['X'], uv.outputs['Y']
    side = nb.math('POWER', nb.math('SUBTRACT', 1.0, nb.math('ABSOLUTE', nb.math('MULTIPLY', nb.math('SUBTRACT', u, 0.5), 2.0))), 1.8)
    down = nb.math('MULTIPLY', nb.smooth(v, 0.0, 0.12), nb.math('POWER', nb.math('SUBTRACT', 1.0, v), 1.4))
    nz = nb.node("ShaderNodeTexNoise")
    mp = nb.node("ShaderNodeMapping")
    mp.inputs['Scale'].default_value = (6.0, 1.2, 1.0)
    nb.link(nb.out(tc, 'UV'), mp.inputs['Vector'])
    nb.link(mp.outputs[0], nz.inputs['Vector'])
    nz.inputs['Scale'].default_value = 2.0
    flick = nb.math('ADD', 0.65, nb.math('MULTIPLY', nb.out(nz, 'Factor'), 0.7))
    a = nb.math('MULTIPLY', nb.math('MULTIPLY', side, down), nb.math('MULTIPLY', flick, nb.out(nb.attr('col'), 'Alpha')))
    em = nb.node("ShaderNodeEmission")
    nb.link(nb.out(nb.attr('col'), 'Color'), em.inputs['Color'])
    em.inputs['Strength'].default_value = strength
    tr = nb.node("ShaderNodeBsdfTransparent")
    mx = nb.node("ShaderNodeMixShader")
    nb.link(a, mx.inputs['Factor'])
    nb.link(tr.outputs[0], mx.inputs[1])
    nb.link(em.outputs[0], mx.inputs[2])
    o = nb.node("ShaderNodeOutputMaterial")
    nb.link(mx.outputs[0], o.inputs['Surface'])
    m.surface_render_method = 'BLENDED'
    m.use_backface_culling = False
    _MATS[key] = m
    return m


def mist_bands(coll, items, col, name="mist"):
    """贴地雾带：items = [(y, z0, z1, x0, x1, alpha)]，上下渐隐。"""
    mb = MeshBuilder()
    for (y, z0, z1, x0, x1, a) in items:
        zm = (z0 + z1) / 2
        c0 = list(col[:3]) + [0.0]
        c1 = list(col[:3]) + [a]
        mb.add([(x0, y, z0), (x1, y, z0), (x1, y, zm), (x0, y, zm)], [(0, 1, 2, 3)], 0, vcolors=np.array([c1, c1, c1, c1]), smooth=False)
        mb.add([(x0, y, zm), (x1, y, zm), (x1, y, z1), (x0, y, z1)], [(0, 1, 2, 3)], 0, vcolors=np.array([c1, c1, c0, c0]), smooth=False)
    ob = mb.build(name, [mat_alpha_plane("M_" + name)], coll)
    ob.visible_shadow = False
    return ob
