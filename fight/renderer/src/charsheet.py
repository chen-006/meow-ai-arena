# -*- coding: utf-8 -*-
"""小人精修验收图（不建场景，只有地面和天光）。一次 Blender 跑多个角色：
  每人一行：blender -b --factory-startup -P charsheet.py -- rows <输出目录> <角色,角色> <动作:步,动作:步,...> [采样]
    → 输出目录\\<角色>.png（一排摆出若干动作）
  排排站：  blender -b --factory-startup -P charsheet.py -- lineup <输出.png> <角色,角色,...> <动作:步> [采样] [每人宽度像素]
  12-15 补三位：动作名多了三个"看造型"的站姿 front / side / back（两手自然垂下，正面 / 纯侧面 / 背面，头不额外往镜头转），
    例：rows <目录> minimax "front:0,side:0,back:0" 16 _views tall；行图默认文件名 <角色>.png，第 6 个参数给文件名加后缀，
    第 7 个参数写 tall：镜头抬高、画面加高（鹿角、帽子不出画）。
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy

import scene_lib as SL
import moves
import rig

argv = sys.argv[sys.argv.index("--") + 1:]
mode, out, keys, spec = argv[0], argv[1], argv[2].split(","), argv[3]
samples = int(argv[4]) if len(argv) > 4 else 12
SL.clear_scene()
coll = bpy.context.scene.collection
me = bpy.data.meshes.new("g")
me.from_pydata([(-60, -8, 0), (60, -8, 0), (60, 30, 0), (-60, 30, 0)], [], [(0, 1, 2, 3)])
mat = bpy.data.materials.new("gm")
nb = SL.NB(mat)
nb.output(nb.principled(nb.rgb(SL.hexc("#D6CFBF")), rough=0.9))
me.materials.append(mat)
g = bpy.data.objects.new("g", me)
coll.objects.link(g)
SL.setup_world(SL.hexc("#B8C8E8"), 0.9)
SL.add_sun(120, 50, 3.0)
sc = bpy.context.scene
VIEWS = dict(front=90.0, side=0.0, back=-90.0)


def place(key, act, t, x, name):
    face = 1
    if act.startswith("-"):
        act, face = act[1:], -1
    f = rig.Fighter(key, coll, name)
    st = dict(x=x, z=0.0, face=face, act=act, t=float(t), dur=12, vx=0, vz=0, vis=True, turn=None)
    if act in ("launched", "knock", "thrown", "jump", "jump2", "air_down", "slammed"):
        st["z"] = 0.6
    if act in VIEWS:                                   # 看造型的站姿：正面 / 纯侧面 / 背面
        p = moves.P(moves.BASE, yaw=VIEWS[act], head=(0.0, rig.HEAD_CAM if f.fighter else 0.0, 0.0),
                    an=(4.0, 9.0, 1.0), af=(4.0, 9.0, 1.0), ln=(0.0, 3.0, 1.0), lf=(0.0, 3.0, 1.0))
        p["act"] = "idle"
        f.apply(p, st)
        f.set_blob(st["x"], 0.0, st["z"])
        return f
    p = moves.pose(dict(st, prev=None))
    f.apply(p, st)
    f.set_blob(st["x"], 0.0, st["z"])
    return f


def shoot(path, n, gap, res, cz=1.05):
    W = gap * n + 0.3
    cam = SL.add_camera((0, 0, cz), pitch_deg=5, dist=W / 0.72, lens=50)
    SL.setup_render(res[0], res[1], samples)
    sc.render.resolution_percentage = 100
    sc.render.threads = 4
    sc.view_settings.view_transform = 'Standard'
    sc.render.filepath = path
    bpy.ops.render.render(write_still=True)
    bpy.data.objects.remove(cam, do_unlink=True)


def clear_fighters():
    for ob in list(bpy.data.objects):
        if ob.name.startswith("F_"):
            bpy.data.objects.remove(ob, do_unlink=True)


if mode == "rows":
    os.makedirs(out, exist_ok=True)
    items = [s.split(":") for s in spec.split(",")]
    gap = 1.75
    for key in keys:
        clear_fighters()
        x0 = -gap * (len(items) - 1) / 2
        for i, (act, t) in enumerate(items):
            place(key, act, t, x0 + i * gap, "F_%d" % i)
        suf = argv[5] if len(argv) > 5 else ""
        tall = len(argv) > 6 and argv[6] == "tall"      # 12-15：高个子 / 头顶有鹿角、帽子的，镜头抬高、画面加高，头顶不出画
        shoot(os.path.join(out, key + suf + ".png"), len(items), gap, (1600, 760) if tall else (1600, 640),
              cz=1.2 if tall else 1.05)
else:
    act, t = spec.split(":")
    gap = 1.55
    x0 = -gap * (len(keys) - 1) / 2
    for i, key in enumerate(keys):
        place(key, act, t, x0 + i * gap, "F_%d" % i)
    pw = int(argv[5]) if len(argv) > 5 else 0          # 每人多宽（像素）；不给就照旧 2400 宽
    shoot(out, len(keys), gap, (max(2400, pw * len(keys)), 620))
