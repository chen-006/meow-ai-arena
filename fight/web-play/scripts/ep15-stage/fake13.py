# -*- coding: utf-8 -*-
"""用仓库内的网格记录器读取格斗渲染器，构建过程不需要 Blender。"""
import os
import sys
import types

import numpy as np

sys.dont_write_bytecode = True
REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "..", ".."))
R13 = os.environ.get("FIGHT_RENDER") or os.path.join(REPO, "fight", "renderer", "src")
PY = os.path.join(REPO, "soccer-train", "renderer", "web", "py")
os.environ["SOCCER_SRC"] = R13
sys.path.insert(0, PY)
sys.modules["stage_pitch"] = types.ModuleType("stage_pitch")       # director.install 要往里塞足球场的东西，给个空壳
import director as D  # noqa: E402

LIGHTS = []


def install():
    D.install()
    import stage_kit as SK
    import scene_lib as SL
    hexc = SL.hexc

    def mat_px(name, texel=0.1, var=0.12, near=3.0, far=46.0, amount=0.9, rough=0.85, spec=0.15, emis=0.0, dim=1.0, dim_near=2.0,
               dim_far=14.0, sat=1.0, wet=0.0, wet_scale=0.3, wet_rough=0.05, low_fog=0.0, fog=None, fog_emit=0.9, wet_thr=0.5,
               double=True, glow=0.0, metal=0.0, streak=0.0, wet_stretch=1.0, wet_dark=0.7):
        return dict(kind="px", name=name, texel=texel, var=var, near=near, far=far, amount=amount, rough=rough, spec=spec, emis=emis + glow,
                    dim=dim, dim_near=dim_near, dim_far=dim_far, sat=sat, wet=wet, wet_scale=wet_scale, wet_rough=wet_rough, low_fog=low_fog,
                    fog=hexc(fog or SK.CFG["fog"])[:3], fog_emit=fog_emit, wet_thr=wet_thr, streak=streak, wet_stretch=wet_stretch, wet_dark=wet_dark)
    SK.mat_px = mat_px
    SK.mat_env = lambda name, **k: mat_px(name, texel=1, var=0, **{q: v for q, v in k.items() if q in ("near", "far", "amount", "rough", "emis", "low_fog", "spec", "dim")})
    SK.mat_glow = lambda name, strength=2.0, fog=None, near=20.0, far=160.0, amount=0.0: dict(
        kind="glow", name=name, strength=strength, near=near, far=far, amount=amount, fog=hexc(fog or SK.CFG["fog"])[:3])
    SK.mat_alpha_plane = lambda name, strength=1.0: dict(kind="alpha", name=name, strength=strength)
    SK.mat_water = lambda name, col="#24384A", rough=0.04, fog=None, near=10.0, far=80.0, amount=0.7: dict(
        kind="water", name=name, col=hexc(col)[:3], rough=rough, near=near, far=far, amount=amount, fog=hexc(fog or SK.CFG["fog"])[:3])

    def light_shafts(coll, rng, items, col=(1.0, 0.92, 0.72), name="shafts", strength=1.0):
        import math
        V, F, C, UV = [], [], [], []
        for (xt, y, zt, w, L, ang, a) in items:
            an = math.radians(ang)
            xb, zb = xt + math.cos(an) * L, zt - math.sin(an) * L
            k = len(V)
            V += [(xt - w, y, zt), (xt + w, y, zt), (xb + w * 1.7, y, zb), (xb - w * 1.7, y, zb)]
            UV += [(0, 0), (1, 0), (1, 1), (0, 1)]
            C += [(col[0], col[1], col[2], a)] * 4
            F.append((k, k + 1, k + 2, k + 3))
        ob = D.FakeObject(name, D.FakeMesh(V, F, C, UV=UV), [dict(kind="shaft", strength=strength)])
        ob.visible_shadow = False
        return ob
    SK.light_shafts = light_shafts

    def add_point(name, loc, col, energy, radius=0.2, coll=None, shadow=False, kind='POINT'):
        LIGHTS.append(dict(loc=[float(v) for v in loc], col=[float(v) for v in col[:3]], e=float(energy)))
        o = D.FakeObject(name, None)
        o.data = types.SimpleNamespace(energy=energy)
        return o
    SK.add_point = add_point
    return SK
