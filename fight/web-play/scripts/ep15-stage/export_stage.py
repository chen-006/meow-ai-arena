# -*- coding: utf-8 -*-
r"""第 15 期网页 3D 舞台：从正片渲染器原样导出场地和体素小人的网格（不改渲染器，做法见 fake13.py）。

python scripts/ep15-stage/export_stage.py [--maps dojo,crown6] [--chars deepseek,kimi,…] [输出目录，默认 public/gen/ep15/stage]
输出：
  <图>.json + <图>.bin     静态网格（按材质分组）、天空 / 灯光 / 调色参数、飘落物参数。
                           方块的面只留镜头看得到的：背面、底面、贴着别的方块的面都丢掉（庭院原来 27 万个面）
  chars/<造型>.json/.bin   小人每个部件的网格 + 层级 + 静止位置 + 装配参数
"""
import argparse
import json
import os
import re
import sys
from unittest import mock

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
SITE = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import fake13 as F13  # noqa: E402

D = F13.D
MAPS = os.path.join(SITE, "scripts", "data", "ep15_src", "maps")


class Pack:
    def __init__(self):
        self.blobs, self.off = [], 0

    def put(self, arr, dt):
        a = np.ascontiguousarray(arr, dtype=dt)
        b = a.tobytes()
        pad = (-len(b)) % 4
        self.blobs.append(b + b"\0" * pad)
        o = self.off
        self.off += len(b) + pad
        return dict(off=o, n=int(a.size))

    def write(self, path):
        with open(path, "wb") as f:
            for b in self.blobs:
                f.write(b)


def stage_of(mp):
    L = open(os.path.join(MAPS, mp + ".txt"), encoding="utf8").read().splitlines()
    i = [k for k, x in enumerate(L) if x.startswith("GRID")][0]
    W, H = map(int, L[i].split()[1:3])
    c, rows, pl = 0.5, L[i + 1:i + 1 + H], []
    for r, row in enumerate(rows):
        for m in re.finditer("=+", row):
            pl.append((m.start() * c - W * c / 2, m.end() * c - W * c / 2, (H - r) * c))
    pl.sort(key=lambda p: -p[2])
    return dict(map=mp, theme=mp, width=W * c, height=H * c, platforms=pl)


def cull_boxes(V, F, C, near):
    """V 是一串方块（每块 24 个顶点、6 个面：前右后左顶底）。丢掉背面、底面、镜头够不到的面、被别的方块挡死的面。"""
    n = len(V) // 24
    P = V.reshape(n, 6, 4, 3)
    lo, hi = P.min((1, 2)), P.max((1, 2))
    keep = np.ones((n, 6), bool)
    keep[:, 2] = False                                    # 朝里的面
    keep[:, 5] = (lo[:, 2] > 3.0) if near else (lo[:, 2] > 6.0)     # 底面：只有高处的（梁、平台、匾额）抬头看得见
    if not near:
        keep[:, 1] &= hi[:, 0] < 22                       # 镜头 x 在 ±15 以内，太靠右的方块看不到右侧面，左边同理
        keep[:, 3] &= lo[:, 0] > -22
        # 同一团里相邻方块挡住的面：面心往外挪一点，落在别的方块里就丢
        size = np.round(hi - lo, 3)
        out = np.array([[0, -1, 0], [1, 0, 0], [0, 1, 0], [-1, 0, 0], [0, 0, 1], [0, 0, -1]], float)
        cell = 1.0
        grid = {}
        a, b = np.floor(lo / cell).astype(int), np.floor(hi / cell).astype(int)
        for i in range(n):
            if (b[i] - a[i]).max() > 12:
                continue
            for x in range(a[i, 0], b[i, 0] + 1):
                for y in range(a[i, 1], b[i, 1] + 1):
                    for z in range(a[i, 2], b[i, 2] + 1):
                        grid.setdefault((x, y, z), []).append(i)
        grid = {k: np.array(v) for k, v in grid.items()}
        ctr = P.mean(2)
        for f in (0, 1, 3, 4):
            # 四个角往里收一点、往外挪一点：全被盖住才丢
            q = ctr[:, f] + out[f] * 0.03
            for i in np.nonzero(keep[:, f])[0]:
                c = P[i, f] * 0.9 + ctr[i, f] * 0.1 + out[f] * 0.03
                cov = True
                for pt in (*c, q[i]):
                    g = grid.get(tuple(np.floor(pt / cell).astype(int)))
                    if g is None or not np.any(np.all((lo[g] < pt) & (hi[g] > pt), 1)):
                        cov = False
                        break
                if cov:
                    keep[i, f] = False
        del size
    sel = np.nonzero(keep.ravel())[0]
    V2 = P.reshape(-1, 4, 3)[sel].reshape(-1, 3)
    C2 = C.reshape(-1, 4, 4)[sel].reshape(-1, 4)
    return V2, np.arange(len(sel) * 4).reshape(-1, 4), C2


def visible_faces(V, cams, res=(960, 540)):
    """从一批机位做 z 缓冲，留下真正露出来的四边形（只用于远处的庭院：机位就是对局镜头会到的范围）。"""
    n = len(V) // 4
    Q = V.reshape(n, 4, 3)
    seen = np.zeros(n, bool)
    W, H = res
    for (cx, cy, cz, f) in cams:
        rel = Q - np.array([cx, cy, cz])
        dep = rel[..., 1]
        u = rel[..., 0] / dep * f * W + W / 2
        v = -rel[..., 2] / dep * f * W + H / 2
        x0, x1 = np.floor(u.min(1)).astype(int), np.ceil(u.max(1)).astype(int)
        y0, y1 = np.floor(v.min(1)).astype(int), np.ceil(v.max(1)).astype(int)
        ok = (x1 > 0) & (x0 < W) & (y1 > 0) & (y0 < H) & (dep.min(1) > 0.5)
        zb = np.full((H, W), 1e9)
        ib = np.full((H, W), -1, int)
        idx = np.nonzero(ok)[0]
        idx = idx[np.argsort(-dep[idx].mean(1))]
        for i in idx:                                     # 远的先画，近的盖上去（方块的面都是轴对齐的，包围盒近似够用）
            a, b, c, d = max(0, x0[i]), min(W, max(x1[i], x0[i] + 1)), max(0, y0[i]), min(H, max(y1[i], y0[i] + 1))
            if a < b and c < d:
                ib[c:d, a:b] = i
        seen[np.unique(ib[ib >= 0])] = True
        del zb
    return seen


def groups_of(pk, ob, near=True, cull=False, cams=None):
    me = ob.data
    out = []
    Ms = np.asarray(me.M) if len(me.M) else np.zeros(0, int)
    for mi, mat in enumerate(ob.mats):
        V, C, F = me.V, me.C, me.F
        if cull and len(V) % 24 == 0 and C is not None:
            V, F, C = cull_boxes(V, F, C, near)
            if cams:
                s = visible_faces(V, cams)
                V = V.reshape(-1, 4, 3)[s].reshape(-1, 3)
                C = C.reshape(-1, 4, 4)[s].reshape(-1, 4)
                F = np.arange(len(V)).reshape(-1, 4)
            T = (np.arange(len(F))[:, None] * 4 + np.array([0, 1, 2, 0, 2, 3])).ravel()
        else:
            fsel = [f for f, mm in zip(me.F, Ms) if mm == mi]
            if not fsel:
                continue
            vids = sorted(set(v for f in fsel for v in f))
            remap = {v: k for k, v in enumerate(vids)}
            V = me.V[vids]
            C = None if C is None else C[vids]
            T = np.array([(remap[a], remap[b], remap[c]) for a, b, c in D.tri(fsel)]).ravel()
        lo, hi = V.min(0), V.max(0)
        g = dict(mat=mat, quad=1 if cull and len(V) % 4 == 0 and len(T) == len(V) // 4 * 6 else 0)
        if cull and len(V) > 2000:                        # 大块：坐标压成 16 位
            sc = np.maximum(hi - lo, 1e-6)
            g["pos16"] = pk.put(np.round((V - lo) / sc * 65535), "<u2")
            g["lo"], g["sc"] = [round(float(v), 5) for v in lo], [float(v) for v in sc]
        else:
            g["pos"] = pk.put(V, "<f4")
        if not g["quad"]:
            g["idx"] = pk.put(T, "<u2" if len(V) < 65536 else "<u4")
            g["i16"] = int(len(V) < 65536)
        if C is not None and len(C):
            if C.max() <= 1.0 + 1e-6 and C.min() >= -1e-6:
                c8 = np.round(np.clip(C, 0, 1) ** (1 / 2.2) * 255)       # 伽马编码，暗部不断层；网页里再解回来
                g["col8"] = pk.put(c8, "<u1")
            else:
                g["col"] = pk.put(C, "<f4")
        if me.UV is not None:
            g["uv"] = pk.put(np.array(me.UV, float), "<f4")
        out.append(g)
    return out


def export_map(mp, out):
    SK = F13.install()
    F13.LIGHTS.clear()
    D.CALLS.clear()
    st = stage_of(mp)
    n0 = len(D.REG)
    S = SK.module_for(st).build(st, mock.MagicMock())
    SK.char_lights(None, [1], S)
    pk = Pack()
    objs = []
    # 对局镜头会到的机位：x ±13、高 1.6～8、画面宽 7.6～24 米（镜头焦距 38）
    cams = []
    for w in (8.0, 15.0, 24.0):
        dist = w * 38.0 / 36.0
        hw = st["width"] / 2 - w / 2
        for cx in np.linspace(-max(hw, 0.1), max(hw, 0.1), 7 if w < 20 else 5):
            for cz in ((2.2, 5.5, 9.5) if w < 20 else (5.5, 8.5)):
                cams.append((cx, -dist, cz, 38.0 / 36.0))
    falls = []
    for ob in D.REG[n0:]:
        if not isinstance(ob.data, D.FakeMesh) or ob.name == "tmpfall" or re.match(r"fall\d+$", ob.name):
            continue
        far = ob.name in ("garden", "dfar", "palace", "pfar", "wf_rock", "city")
        gs = groups_of(pk, ob, near=not far, cull=len(ob.data.V) % 24 == 0 and ob.mats[0].get("kind") in ("px",),
                       cams=cams if ob.name in ("garden", "palace", "wf_rock") else None)
        n = sum((g.get("pos16") or g["pos"])["n"] // 3 for g in gs)
        print("  %-14s %7d 顶点 → %6d" % (ob.name, len(ob.data.V), n))
        objs.append(dict(name=ob.name, groups=gs, shadow=bool(ob.visible_shadow)))
    tmp = [o for o in D.REG[n0:] if o.name == "tmpfall"]
    if S.get("fall"):
        pk2 = [groups_of(pk, o) for o in tmp]
        falls = dict(protos=pk2, params=S["fall"][1])
    meta = dict(map=mp, width=st["width"], height=st["height"], platforms=st["platforms"], objects=objs, fall=falls or None,
                calls=D.CALLS, lights=list(F13.LIGHTS), barrier=S.get("barrier_col"), preset=S.get("preset"), fstop=S.get("fstop", 0.32))
    pk.write(os.path.join(out, mp + ".bin"))
    with open(os.path.join(out, mp + ".json"), "w", encoding="utf-8") as f:
        json.dump(meta, f, ensure_ascii=False, separators=(",", ":"), default=lambda v: v.tolist() if hasattr(v, "tolist") else list(v))
    print("%s：%d 个物体，%.0f KB" % (mp, len(objs), pk.off / 1024))


def export_char(key, out):
    import rig as RG
    import voxkit
    R = RG.Fighter(key, mock.MagicMock(), "P")
    pk, parts = Pack(), []
    names = {id(ob): nm for nm, ob in R.parts.items()}
    allp = list(R.parts.items()) + [("fist" + k[-1], o) for k, o in R.fists.items()]
    for nm, ob in allp:
        par = names.get(id(ob.parent))
        rest = ob.location if nm.startswith("fist") else R.rest_loc[nm]
        parts.append(dict(name=nm, parent=par, rot="Q" if ob.rotation_mode == "QUATERNION" else "E", rest=[float(v) for v in rest],
                          groups=groups_of(pk, ob), box=[[float(v) for v in ob.data.V.min(0)], [float(v) for v in ob.data.V.max(0)]]))
    M = R.model
    original_key = key
    if key == "astra":
        key = "gpt"
    import voxchars
    meta = dict(key=key, color=voxchars.color(original_key), parts=parts, s=R.s, fighter=R.fighter, arm_k=R.arm_k, leg_k=R.leg_k, leg_h=R.leg_h,
                height=R.height, arm_len=float(R.arm_len), hair_swing=float(M.hair_swing), tail_rest=float(M.tail_rest),
                prop_rest=[float(v) for v in getattr(M, "prop_rest", (0, 0, 0))], U=float(voxkit.U))
    pk.write(os.path.join(out, "chars", key + ".bin"))
    with open(os.path.join(out, "chars", key + ".json"), "w", encoding="utf-8") as f:
        json.dump(meta, f, ensure_ascii=False, separators=(",", ":"))
    print("小人 %s：%d 个部件，%.0f KB" % (key, len(parts), pk.off / 1024))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out", nargs="?", default=os.path.join(SITE, "public", "gen", "ep15", "stage"))
    ap.add_argument("--maps", default="dojo,crown6,arena4,rooftop,temple4,harbor4")
    ap.add_argument("--chars", default="demo_blue,deepseek,kimi,qwen,glm,minimax,mimo,doubao,astra,opus,gemini,mistral,motif,k2,sarvam,cohere")
    a = ap.parse_args()
    os.makedirs(os.path.join(a.out, "chars"), exist_ok=True)
    F13.install()
    for mp in [m for m in a.maps.split(",") if m]:
        export_map(mp, a.out)
    for k in [c for c in a.chars.split(",") if c]:
        export_char(k, a.out)


if __name__ == "__main__":
    main()
