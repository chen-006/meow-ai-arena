# -*- coding: utf-8 -*-
"""姿势检查：一排摆出若干动作（不建场景），出一张图。
blender -b --factory-startup -P posetest.py -- <输出.png> <角色> <动作:步,动作:步,...> [pct]"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy
from mathutils import Vector

import scene_lib as SL
import moves
import rig

argv = sys.argv[sys.argv.index("--") + 1:]
out, key, spec = argv[0], argv[1], argv[2]
pct = int(argv[3]) if len(argv) > 3 else 60
SL.clear_scene()
coll = bpy.context.scene.collection
items = [s.split(":") for s in spec.split(",")]
n = len(items)
gap = 1.7
x0 = -gap * (n - 1) / 2
# 地面
me = bpy.data.meshes.new("g")
me.from_pydata([(-30, -5, 0), (30, -5, 0), (30, 20, 0), (-30, 20, 0)], [], [(0, 1, 2, 3)])
mat = bpy.data.materials.new("gm")
nb = SL.NB(mat)
nb.output(nb.principled(nb.rgb(SL.hexc("#CFC6B4")), rough=0.9))
me.materials.append(mat)
g = bpy.data.objects.new("g", me)
coll.objects.link(g)
SL.setup_world(SL.hexc("#B8C8E8"), 0.9)
SL.add_sun(120, 50, 3.0)
for i, (act, t) in enumerate(items):
    face = 1
    if act.startswith("-"):
        act, face = act[1:], -1
    f = rig.Fighter(key, coll, "F%d" % i)
    st = dict(x=x0 + i * gap, z=0.0, face=face, act=act, t=float(t), dur=12, vx=0, vz=0, vis=True, turn=None)
    if act in ("launched", "knock", "thrown", "jump", "jump2", "air_down", "slammed"):
        st["z"] = 0.6
    p = moves.pose(dict(st, prev=None))
    f.apply(p, st)
    f.set_blob(st["x"], 0.0, st["z"])
    # 标签
    bpy.ops.object.text_add(location=(x0 + i * gap - 0.6, -0.8, 2.3))
    tx = bpy.context.object
    tx.data.body = "%s %s" % (act, t)
    tx.data.size = 0.22
    tx.rotation_euler = (math.radians(90), 0, 0)
W = gap * n + 0.8
SL.add_camera((0, 0, 1.0), pitch_deg=6, dist=W / 0.9, lens=40)
SL.setup_render(1920, 1080, 16)
sc = bpy.context.scene
sc.render.resolution_percentage = pct
sc.render.threads = 4
sc.view_settings.view_transform = 'Standard'
sc.render.filepath = out
bpy.ops.render.render(write_still=True)
