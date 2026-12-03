# -*- coding: utf-8 -*-
r"""导演层导出（普通 Python，不开 Blender）：把 src\render_s.py 的 SceneS 原样跑起来——
建场（stage_pitch）、建人（rig_soccer / voxchars）、逐帧 apply_frame（sframe / spose / stl 的姿势、IK、镜头、光环、
冲击环、拖尾、围板闪色、观众跳）——只是把 bpy 换成"记录器"：网格进 scene.bin，每帧每个会动的物体的世界矩阵 /
物体颜色 / 显隐进 frames.bin。three.js 照着画，动作、判定、镜头和 Blender 版逐帧一致（src 一行没改）。

python director.py job.json 输出目录 [--frames a:b] [--every 1]
输出：scene.json + scene.bin（网格）、frames.json + frames.bin（每帧数据）、avatars\*.png（信息栏头像）。"""
import json
import math
import os
import sys
import time
import types
from unittest import mock

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
WEB = os.path.dirname(HERE)
ROOT = os.path.dirname(WEB)
SRC = os.environ.get("SOCCER_SRC") or os.path.join(ROOT, "src")

sys.path.insert(0, HERE)
import mu  # noqa: E402

REG = []          # 建出来的全部物体（按建的顺序）
CALLS = {}        # 灯光 / 天空 / 合成的参数（建场时记下）


class _V:
    __slots__ = ("co",)

    def __init__(self, co):
        self.co = co


class FakeMesh:
    def __init__(self, V, F, C=None, M=None, UV=None):
        self.V = np.asarray(V, float).reshape(-1, 3)
        self.F = [tuple(f) for f in F]
        self.C = None if C is None else np.asarray(C, float).reshape(-1, 4)
        self.M = list(M) if M is not None else [0] * len(self.F)
        self.UV = UV
        self._verts = None

    @property
    def vertices(self):
        if self._verts is None:
            self._verts = [_V(mu.Vector(v)) for v in self.V]
        return self._verts


class FakeObject:
    def __init__(self, name, data=None, mats=None):
        self.name = name
        self.data = data
        self.mats = mats or []
        self._loc = mu.Vector((0, 0, 0))
        self._eul = mu.Euler()
        self._q = mu.Quaternion()
        self._sc = mu.Vector((1, 1, 1))
        self.rotation_mode = 'XYZ'
        self.parent = None
        self.hide_render = False
        self.color = (1.0, 1.0, 1.0, 1.0)
        self.visible_shadow = True
        self.shade = True
        REG.append(self)

    # Blender 物体属性（赋元组时转成 mathutils 类型）
    location = property(lambda s: s._loc, lambda s, v: setattr(s, "_loc", mu.Vector(v)))
    rotation_euler = property(lambda s: s._eul, lambda s, v: setattr(s, "_eul", mu.Euler(v)))
    rotation_quaternion = property(lambda s: s._q, lambda s, v: setattr(s, "_q", mu.Quaternion(v)))
    scale = property(lambda s: s._sc, lambda s, v: setattr(s, "_sc", mu.Vector(v)))

    @property
    def matrix_basis(self):
        R = self._q.normalized().to_matrix() if self.rotation_mode == 'QUATERNION' else self._eul.to_matrix()
        s, L = self._sc, self._loc
        m = R._m
        return mu.Matrix([[m[0][0] * s[0], m[0][1] * s[1], m[0][2] * s[2], L[0]],
                          [m[1][0] * s[0], m[1][1] * s[1], m[1][2] * s[2], L[1]],
                          [m[2][0] * s[0], m[2][1] * s[1], m[2][2] * s[2], L[2]],
                          [0.0, 0.0, 0.0, 1.0]])

    def world(self):
        M = self.matrix_basis
        p = self.parent
        while p is not None:
            M = p.matrix_basis @ M
            p = p.parent
        return M

    def hidden(self):
        o = self
        while o is not None:          # Blender 里 hide_render 不继承，但父物体是空物体；这里只看自己
            return bool(o.hide_render)
        return False


class FakeNode:
    def __init__(self, v):
        self.outputs = [types.SimpleNamespace(default_value=v)]


def install():
    """装假的 bpy / mathutils，再把 src 里建 Blender 数据的几个函数换成记录器。"""
    mm = types.ModuleType("mathutils")
    mm.Vector, mm.Matrix, mm.Quaternion, mm.Euler = mu.Vector, mu.Matrix, mu.Quaternion, mu.Euler
    sys.modules["mathutils"] = mm
    b = mock.MagicMock()
    b.data.objects.new = lambda name, data=None: FakeObject(name, data)
    sys.modules["bpy"] = b
    if SRC not in sys.path:
        sys.path.insert(0, SRC)
    import geom
    import scene_lib as SL
    import stage_kit as SK
    import rig as RG
    import stage_pitch as SPI

    def mb_build(self, name, materials, collection=None, sharp_angle=None):
        V = np.concatenate(self.V) if self.V else np.zeros((0, 3))
        C = np.concatenate(self.C) if self.C else np.zeros((0, 4))
        return FakeObject(name, FakeMesh(V, self.F, C, self.M), list(materials))
    geom.MeshBuilder.build = mb_build

    def vb_build(self, name, mats, coll=None, shadow=True, shade=True):
        if not self.B:
            return None
        B = np.concatenate(self.B)
        Cs, Ct, Cf = np.concatenate(self.Cs), np.concatenate(self.Ct), np.concatenate(self.Cf)
        Mi = np.concatenate(self.M).astype(np.int32)
        n = len(B)
        X = np.stack([B[:, 0], B[:, 1]], 1)[:, SK._CX]
        Y = np.stack([B[:, 2], B[:, 3]], 1)[:, SK._CY]
        Z = np.stack([B[:, 4], B[:, 5]], 1)[:, SK._CZ]
        P = np.stack([X, Y, Z], -1)
        V = P[:, SK._FACES.ravel(), :].reshape(-1, 3)
        col = np.stack([Cf, Cs, Cs, Cs, Ct, Cs], 1).copy()
        if shade:
            col[:, :, :3] *= SK._SHADE[None, :, None]
        col[:, :, 3] = 1.0
        VC = np.repeat(col, 4, axis=1).reshape(-1, 4)
        F = np.arange(n * 24).reshape(-1, 4)
        ob = FakeObject(name, FakeMesh(V, F, VC, np.repeat(Mi, 6)), list(mats))
        ob.visible_shadow = shadow
        ob.shade = shade
        return ob
    SK.VoxB.build = vb_build

    RG.mat_vox = lambda: dict(kind="vox", rough=0.92, spec=0.04, emis=RG.VOX_EMIT)
    RG.mat_outline = lambda: dict(kind="outline")
    RG.mat_ghost = lambda: dict(kind="ghost")
    RG.mat_blob = lambda: dict(kind="blob")

    def make_blob(coll, name):
        ob = FakeObject(name, FakeMesh([(-0.5, -0.5, 0), (0.5, -0.5, 0), (0.5, 0.5, 0), (-0.5, 0.5, 0)], [(0, 1, 2, 3)],
                                       UV=[(0, 0), (1, 0), (1, 1), (0, 1)]), [dict(kind="blob")])
        ob.visible_shadow = False
        return ob
    RG.make_blob = make_blob

    SPI.mat_vc = lambda name, rough=0.8, spec=0.15, emis=0.0, var=0.0: dict(kind="vc", name=name, rough=rough, spec=spec, emis=emis)

    def mat_image(name, path, strength=2.0, alpha=False, tint=None):
        d = dict(kind="image", name=name, path=path, strength=strength, alpha=(float(alpha) if alpha else 0.0), tint=bool(tint))
        return dict(mat=d, rgb=FakeNode((1, 1, 1, 1)), fac=FakeNode(0.0), strength=FakeNode(strength))
    SPI.mat_image = mat_image

    def quad_obj(name, V, uvs, mat, coll):
        F = [tuple(range(4 * i, 4 * i + 4)) for i in range(len(V) // 4)]
        return FakeObject(name, FakeMesh(V, F, UV=[tuple(u) for u in uvs]), [mat])
    SPI.quad_obj = quad_obj
    SPI.mat_ring = lambda: dict(kind="ring")
    SPI.mat_ball = lambda: dict(kind="ball", rough=0.38, spec=0.45, emis=0.12)
    SK.mat_glow = lambda name, strength=2.0, fog=None, near=20.0, far=160.0, amount=0.0: dict(kind="glow", name=name, strength=strength)

    def setup_world(horizon, top, amb, amb_strength=0.7, glow=None, glow_dir=(1.0, 0.0, 0.3), glow_size=0.35, mid=None):
        CALLS["world"] = dict(horizon=SL.hexc(horizon)[:3], top=SL.hexc(top)[:3], mid=SL.hexc(mid)[:3] if mid else None,
                              amb=SL.hexc(amb)[:3], amb_s=amb_strength, glow=SL.hexc(glow)[:3] if glow else None,
                              glow_dir=list(glow_dir), glow_size=glow_size)
        return None, None
    SK.setup_world = setup_world

    def add_sun(col, energy, az, el, rim_col, rim_energy, rim_az=60.0, rim_el=30.0, angle=7.0):
        CALLS["sun"] = dict(col=list(col), e=energy, az=az, el=el, angle=angle, shadow=True)
        CALLS["rim"] = dict(col=list(rim_col), e=rim_energy, az=rim_az, el=rim_el, shadow=False)
        rim = types.SimpleNamespace(data=types.SimpleNamespace(color=tuple(rim_col)))
        return types.SimpleNamespace(), rim
    SK.add_sun = add_sun

    def setup_comp(**kw):
        CALLS["comp"] = kw
        return None
    SK.setup_comp = setup_comp

    def char_lights(coll, objs, stage):
        rim_e, fill_e = SK.CHAR_LIGHT.get(stage.get("preset", ""), (2.8, 1.0))
        try:
            rc = tuple(stage["rim"].data.color)
        except Exception:
            rc = (0.9, 0.92, 1.0)
        rc = tuple(0.45 * c + 0.55 for c in rc)
        CALLS["char_lights"] = [dict(az=125.0, el=38.0, e=rim_e, col=list(rc)), dict(az=55.0, el=30.0, e=rim_e * 0.75, col=list(rc)),
                                dict(az=-90.0, el=18.0, e=fill_e, col=[1.0, 0.98, 0.95])]
        return []
    SK.char_lights = char_lights
    SL.clear_scene = lambda: None


# ---------------------------------------------------------------------------------------------- 导出
def tri(F):
    out = []
    for f in F:
        for k in range(1, len(f) - 1):
            out.append((f[0], f[k], f[k + 1]))
    return out


class Exporter:
    def __init__(self, job):
        install()
        import render_s
        import sframe
        self.render_s = render_s
        self._cache = {}
        orig = sframe.frame_state

        def fs(m, tl, f):          # 同一帧 apply_frame 和信息栏都要 frame_state：记住最近一次
            k = id(f)
            if self._cache.get("k") != k:
                self._cache["k"] = k
                self._cache["v"] = orig(m, tl, f)
            return self._cache["v"]
        sframe.frame_state = fs
        self.sframe = sframe
        n0 = len(REG)
        self.S = render_s.SceneS(job)
        self.job = job
        self.m, self.tl = self.S.m, self.S.tl
        S = self.S
        # 会动的物体：人身上的部件（含拳头、影子）、光环、冲击环、球、拖尾、观众
        dyn = []
        for R in S.F:
            dyn += list(R.parts.values()) + list(R.fists.values()) + ([R.blob] if R.blob is not None else [])
        dyn += S.rings + S.halo + S.bursts + [S.ball] + [o for o in REG if o.parent is S.ball] + [S.trail] + list(getattr(S, "trail_segs", [])) + list(S.P.crowd)
        self.dyn = dyn
        ids = set(id(o) for o in dyn)
        self.static = [o for o in REG[n0:] if o.data is not None and isinstance(o.data, FakeMesh) and id(o) not in ids]
        self.player_of = {}
        for p, R in enumerate(S.F):
            for nm, ob in list(R.parts.items()) + [("fist" + k[-1], v) for k, v in R.fists.items()] + [("blob", R.blob)]:
                if ob is not None:
                    self.player_of[id(ob)] = (p, nm)

    # ---------------------------------------------------------------- 网格
    def write_scene(self, out):
        blobs = []
        objs = []
        off = [0]

        def put(arr, dt):
            a = np.ascontiguousarray(arr, dtype=dt)
            b = a.tobytes()
            pad = (-len(b)) % 4
            blobs.append(b + b"\0" * pad)
            o = off[0]
            off[0] += len(b) + pad
            return dict(off=o, n=int(a.size))

        def mesh_entry(ob, dynamic, index):
            me = ob.data
            groups = []
            Ms = np.asarray(me.M) if len(me.M) else np.zeros(0, int)
            for mi, mat in enumerate(ob.mats):
                fsel = [f for f, mm in zip(me.F, Ms) if mm == mi]
                if not fsel:
                    continue
                vids = sorted(set(v for f in fsel for v in f))
                remap = {v: k for k, v in enumerate(vids)}
                V = me.V[vids]
                T = [(remap[a], remap[b], remap[c]) for a, b, c in tri(fsel)]
                g = dict(mat=mat, pos=put(V, "<f4"), idx=put(np.array(T).ravel(), "<u4"))
                if me.C is not None and len(me.C):
                    g["col"] = put(me.C[vids], "<f4")
                if me.UV is not None:
                    g["uv"] = put(np.array(me.UV, float)[vids], "<f4")
                groups.append(g)
            e = dict(name=ob.name, groups=groups, shadow=bool(ob.visible_shadow), dynamic=dynamic)
            if dynamic:
                e["slot"] = index
                po = self.player_of.get(id(ob))
                if po:
                    e["player"], e["part"] = po
            else:
                e["matrix"] = ob.world().flat12()
            return e
        for ob in self.static:
            objs.append(mesh_entry(ob, False, -1))
        for k, ob in enumerate(self.dyn):
            objs.append(mesh_entry(ob, True, k))
        with open(os.path.join(out, "scene.bin"), "wb") as f:
            for b in blobs:
                f.write(b)
        import stage_pitch as SPI
        import stl
        P = self.S.P
        pr = dict(SPI.PRESETS[self.job["preset"]])
        meta = dict(objects=objs, calls=CALLS, preset=self.job["preset"], pr=pr,
                    flood=[dict(x=-6.0, y=-2.0, z=14.0, e=900.0 * pr["lamp"] / 2.6, size=10.0), dict(x=6.0, y=-2.0, z=14.0, e=900.0 * pr["lamp"] / 2.6, size=10.0)],
                    pitch=dict(XH=P.XH, YH=P.YH, CH=P.CH, GH=P.GH), lens=stl.LENS, sensor=stl.SENSOR, ad_strength=pr["ad"])
        with open(os.path.join(out, "scene.json"), "w", encoding="utf-8") as f:
            json.dump(meta, f, ensure_ascii=False)
        return len(objs)

    # ---------------------------------------------------------------- 每帧
    def write_frames(self, out, lo=0, hi=None, every=1, log=None, idx=None):
        S, m, tl = self.S, self.m, self.tl
        hi = tl.n if hi is None else min(hi, tl.n)
        if idx is None:
            idx = list(range(lo, hi, every))
        idx = [min(i, tl.n - 1) for i in idx]
        nd = len(self.dyn)
        HDR = 16           # cam loc3 tgt3 lens fstop focus | boards rgb3 fac strength | ball xy
        PL = 13            # 每人：x y dz physx physy toeA3 toeB3 exactA exactB
        stride = HDR + nd * 17 + 4 * PL
        buf = np.zeros((len(idx), stride), dtype="<f4")
        meta = []
        S.probe = []
        t0 = time.time()
        ad = S.P.ad
        for r, i in enumerate(idx):
            S.probe.clear()
            S.apply_frame(i)
            f = tl.frames[i]
            st = self.sframe.frame_state(m, tl, f)
            row = buf[r]
            c = f["cam"]
            loc, tgt = c["loc"], c["tgt"]
            fst = 2.2 if f["kind"] in ("celeb",) else 4.0 if f["kind"] == "replay" else 12.0
            foc = math.dist(loc, tgt)
            row[0:9] = list(loc) + list(tgt) + [c["lens"], fst, foc]
            rgb = ad["rgb"].outputs[0].default_value
            row[9:14] = [rgb[0], rgb[1], rgb[2], ad["fac"].outputs[0].default_value, ad["strength"].outputs[0].default_value]
            row[14:16] = st["ball"]
            o = HDR
            memo = {}

            def W(ob):
                k = id(ob)
                if k not in memo:
                    memo[k] = ob.matrix_basis if ob.parent is None else W(ob.parent) @ ob.matrix_basis
                return memo[k]
            for ob in self.dyn:
                row[o:o + 12] = W(ob).flat12()
                cc = tuple(ob.color) + (1.0,) * (4 - len(ob.color))
                row[o + 12:o + 16] = cc[:4]
                row[o + 16] = 0.0 if ob.hide_render else 1.0
                o += 17
            pr = S.probe[0] if S.probe else None
            for p in range(4):
                x, y, h, pose = st["players"][p]
                ph = pose.get("phys", (x, y))
                vals = [x, y, pose["dz"], ph[0], ph[1]]
                R = S.F[p]
                for leg in ("footA", "footB"):
                    vals += list(R.toe_world.get(leg, (0, 0, -9)))
                for leg in ("footA", "footB"):
                    e = R.reach_err.get(leg)
                    vals.append(1.0 if (e and e[1]) else 0.0)
                row[o:o + PL] = vals
                o += PL
            fm = {k: v for k, v in f.items() if k not in ("cam", "cam_center")}
            meta.append(fm)
            if log and r % 500 == 0:
                log("frames %d/%d %.1fs" % (r, len(idx), time.time() - t0))
        buf.tofile(os.path.join(out, "frames.bin"))
        info = dict(n=len(idx), idx=idx, stride=stride, hdr=HDR, ndyn=nd, pl=PL, fps=30, frames=meta,
                    match=self.match_meta())
        with open(os.path.join(out, "frames.json"), "w", encoding="utf-8") as fo:
            json.dump(info, fo, ensure_ascii=False)
        return len(idx), time.time() - t0

    def match_meta(self):
        m, tl = self.m, self.tl
        import compose_s as CS
        kc = float(tl.o.char_k)
        CS._KC[0] = kc
        goals = []
        for gi, g in enumerate(m.goals):
            goals.append(dict(t=g["t"], team=g["team"], last=g["last"], sA=g["sA"], sB=g["sB"], scorer=tl.scorer(gi)))
        dbg = None
        if self.job.get("debug"):
            dbg = dict(kicks=[dict(t=k["t"], p=k["p"], power=k["power"], kind=k["kind"]) for k in m.kicks],
                       touches=[dict(t=e["t"], p=e["p"], bounce=bool(e["bounce"])) for e in m.touches],
                       bumps=[dict(t=e["t"], a=e["a"], b=e["b"]) for e in m.bumps],
                       nokicks=[dict(t=e["t"], p=e["p"], why=e["why"], val=e["val"]) for e in m.nokicks],
                       cd=[list(r) for r in m.cd], pos=[[list(q) for q in r] for r in m.pos], ball=[list(b) for b in m.ball],
                       RB=m.RB, RP=m.RP, reach=m.cfg.get("KICK_REACH", 500))
        return dict(keys=list(m.keys), labels=list(m.labels), team_names=list(m.team_names), n=m.n, final=list(m.final),
                    goals=goals, heights=[CS.char_height(k) for k in m.keys], kc=kc, replay_speed=tl.o.replay_speed,
                    dup=[m.keys[0] == m.keys[1], m.keys[2] == m.keys[3]], team_colors=self.job["team_colors"],
                    tag=self.job.get("tag"), caption=self.job.get("caption"), hud=self.job.get("hud", True),
                    names_on=self.job.get("names_on", True), debug=bool(self.job.get("debug")), dbg=dbg)

    def write_avatars(self, out):
        import compose_s as CS
        d = os.path.join(out, "avatars")
        os.makedirs(d, exist_ok=True)
        for key in set(self.m.keys):
            for sz in (54, 78):
                CS.avatar(key, sz).save(os.path.join(d, "%s_%d.png" % (key, sz)))


def main():
    a = sys.argv[1:]
    job_path, out = a[0], a[1]
    lo, hi, every = 0, None, 1
    if "--frames" in a:
        lo, hi = [int(v) for v in a[a.index("--frames") + 1].split(":")]
    if "--every" in a:
        every = int(a[a.index("--every") + 1])
    lst = None
    if "--list" in a:
        lst = [int(v) for v in a[a.index("--list") + 1].split(",")]
    os.makedirs(out, exist_ok=True)
    t0 = time.time()
    sys.path.insert(0, SRC)
    import sjob
    job = sjob.load(job_path)
    E = Exporter(job)
    t1 = time.time()
    no = E.write_scene(out)
    E.write_avatars(out)
    n, tf = E.write_frames(out, lo, hi, every, log=lambda s: print(s, flush=True), idx=lst)
    print("EXPORT objects=%d frames=%d build=%.1fs frames=%.1fs (%.1f ms/帧) total=%.1fs" % (
        no, n, t1 - t0, tf, tf * 1000 / max(1, n), time.time() - t0), flush=True)


if __name__ == "__main__":
    main()
