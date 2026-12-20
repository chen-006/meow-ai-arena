# -*- coding: utf-8 -*-
r"""场景静帧（第三轮·场景）：按场地文件建场景 + 摆两个小人，按给定机位出图。用来和概念图对照、出九张场地缩略。
blender -b --factory-startup -P src\scene_still13.py -- --map bamboo --out 目录 [--look bamboo:moon]
        [--shots "wide:0,5.2,24,7;close:0,1.6,11"]  机位 名字:中心x,中心高,画面宽[,俯角°]（默认和游戏镜头一样 5°）
        [--chars deepseek,qwen] [--poses "l1:3,-l1:3"] [--px -0.85,0.85] [--barrier 9] [--samples 16] [--pct 50] [--sec 1.0]
"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bpy
from mathutils import Vector

import scene_lib as SL
import stage_kit as SK
import moves
import rig as RG

FIELD_DIRS = [os.path.join(os.path.dirname(os.environ.get("FIGHT_ROOT") or os.path.dirname(HERE)), *p) for p in (("workspace", "maps"), ("tournament", "hidden"))]
LENS, SENSOR = 38.0, 36.0
HFOV = 2 * math.atan(SENSOR / 2 / LENS)


def parse():
    a = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    o = dict(map="bamboo", out=None, look=None, shots="wide:0,5.5,24,7;close:0,1.6,11", chars="deepseek,qwen",
             poses="l1:3,-l1:3", px="-0.85,0.85", barrier=None, samples="16", pct="50", sec="1.0", res="1920x1080")
    k = 0
    while k < len(a):
        if a[k].startswith("--"):
            o[a[k][2:]] = a[k + 1]
            k += 2
        else:
            k += 1
    return o


def load_field(name):
    for d in FIELD_DIRS:
        p = os.path.join(d, name + ".txt")
        if os.path.exists(p):
            break
    else:
        raise FileNotFoundError(name)
    hdr, rows = {}, []
    for line in open(p, encoding="utf-8"):
        s = line.rstrip("\n")
        if s.startswith("//") or not s.strip():
            continue
        if s[0] in ".=0123456789" and set(s) <= set(".=1234"):
            rows.append(s)
        else:
            k, _, v = s.partition(" ")
            hdr[k] = v.strip()
    cell = int(hdr.get("CELL", 500)) / 1000.0
    gw, gh = [int(v) for v in hdr["GRID"].split()]
    W, H = gw * cell, gh * cell
    plats = []
    for r, s in enumerate(rows):
        c = 0
        while c < len(s):
            if s[c] == "=":
                c0 = c
                while c < len(s) and s[c] == "=":
                    c += 1
                plats.append((c0 * cell - W / 2, c * cell - W / 2, (gh - r) * cell))
            else:
                c += 1
    return dict(map=hdr.get("NAME", name), theme=hdr.get("THEME", ""), title=hdr.get("TITLE", ""), platforms=plats, width=W,
                height=H, wall=W / 2)


def main():
    o = parse()
    if o["look"]:
        os.environ["FIGHT_THEME"] = o["look"]
    stage = load_field(o["map"])
    SL.clear_scene()
    coll = bpy.context.scene.collection
    M = SK.module_for(stage)
    S = M.build(stage, coll)
    if o["barrier"]:
        B = SK.build_barrier(coll, stage["height"], S.get("barrier_col", "#B45CFF"))
        SK.update_barrier(B, float(o["barrier"]), 1.0, float(o["sec"]))
    S["update"](float(o["sec"]))
    keys = o["chars"].split(",") if o["chars"] else []
    poses = o["poses"].split(",")
    pxs = [float(v) for v in o["px"].split(",")]
    FS = []
    for i, key in enumerate(keys):
        act, t = poses[i].split(":")
        face = 1
        if act.startswith("-"):
            act, face = act[1:], -1
        f = RG.Fighter(key, coll, "P%d" % i)
        st = dict(x=pxs[i], z=0.0, face=face, act=act, t=float(t), dur=12, vx=0, vz=0, vis=True, turn=None, prev=None)
        p = moves.pose(st)
        f.apply(p, st, surface_z=0.0)
        f.set_blob(st["x"], 0.0, 0.0)
        FS.append(f)
    if FS:
        SK.char_lights(coll, [ob for f in FS for ob in f.objs_all()], S)
    import render13
    rx, ry = [int(v) for v in o["res"].split("x")]
    render13.setup_render(int(o["samples"]), int(o["pct"]), png=True)
    sc = bpy.context.scene
    sc.render.resolution_x, sc.render.resolution_y = rx, ry
    cd = bpy.data.cameras.new("cam")
    cd.lens = LENS
    cd.sensor_width = SENSOR
    cd.clip_start = 0.3
    cd.clip_end = 900.0
    cd.dof.use_dof = True
    cd.dof.aperture_fstop = S.get("fstop", render13.FSTOP)
    cam = bpy.data.objects.new("cam", cd)
    coll.objects.link(cam)
    sc.camera = cam
    os.makedirs(o["out"], exist_ok=True)
    for spec in o["shots"].split(";"):
        nm, _, v = spec.partition(":")
        vals = [float(q) for q in v.split(",")]
        cx, cz, W = vals[:3]
        pitch = vals[3] if len(vals) > 3 else 5.0
        D = W / (2 * math.tan(HFOV / 2))
        p = math.radians(pitch)
        loc = (cx, -D * math.cos(p) + 0.0, cz + D * math.sin(p))
        cam.location = loc
        cam.rotation_euler = (Vector((cx, 0.0, cz)) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
        cd.dof.focus_distance = D
        sc.render.filepath = os.path.join(o["out"], "%s_%s.png" % (o["map"] if not o["look"] else o["look"].replace(":", "-"), nm))
        bpy.ops.render.render(write_still=True)
        print("STILL", sc.render.filepath, flush=True)


main()
