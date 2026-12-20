# -*- coding: utf-8 -*-
r"""蒙面高手的占位立绘 / 头像（12-16 美化）：直接拿蒙面体素小人渲一张透明底的全身图和一张头像，
给信息栏头像、大招切立绘、名号卡先用；Neon 按 生图需求.md 画好正式的放进 素材\蒙面\ 以后，compose13 自动换用正式的。
blender -b --factory-startup -t 4 -P src\maskart13.py -- <输出目录> [mask_wind,mask_fish,mask_rain]
产物：<输出目录>\<名号>_立绘_占位.png（1200×1600 透明）、<名号>_头像_占位.png（800×800 透明）"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy

import scene_lib as SL
import moves
import rig
import voxchars

argv = sys.argv[sys.argv.index("--") + 1:]
out = argv[0]
keys = argv[1].split(",") if len(argv) > 1 else ["mask_wind", "mask_fish", "mask_rain"]
os.makedirs(out, exist_ok=True)
SL.clear_scene()
coll = bpy.context.scene.collection
SL.setup_world(SL.hexc("#B8C8E8"), 0.85)
SL.add_sun(130, 40, 3.2)
sc = bpy.context.scene


def shoot(path, res, cz, dist, lens, pitch=4):
    cam = SL.add_camera((0, 0, cz), pitch_deg=pitch, dist=dist, lens=lens)
    SL.setup_render(res[0], res[1], 24)
    sc.render.resolution_percentage = 100
    sc.render.threads = 4
    sc.render.film_transparent = True
    sc.render.image_settings.file_format = 'PNG'
    sc.render.image_settings.color_mode = 'RGBA'
    sc.view_settings.view_transform = 'Standard'
    sc.render.filepath = path
    bpy.ops.render.render(write_still=True)
    bpy.data.objects.remove(cam, do_unlink=True)


for key in keys:
    for ob in list(bpy.data.objects):
        if ob.name.startswith("F_"):
            bpy.data.objects.remove(ob, do_unlink=True)
    f = rig.Fighter(key, coll, "F_" + key)
    st = dict(x=0.0, z=0.0, face=1, act="idle", t=0.0, dur=12, vx=0, vz=0, vis=True, turn=None)
    # 3/4 侧身、两手抱在胸前（"蒙面人"的站姿），头往镜头转一点
    p = moves.P(moves.ST2, yaw=58, an=(70, -34, 0.8), af=(76, -30, 0.8), head=(4, 10, 0), face="open", ln=(8, 4, 1.0),
                lf=(-8, 4, 1.0), bend=0, lean=0)
    if key == "mask_rain":                             # 12-18 新造型：多侧一点身，背后的朱红油纸伞露出来
        p["yaw"], p["head"] = 44, (2, 6, 0)
    p["act"] = "idle"
    f.apply(p, st)
    if f.blob is not None:
        f.blob.hide_render = True
    lab = voxchars.label(key)
    h = f.height
    shoot(os.path.join(out, "%s_立绘_占位.png" % lab), (1200, 1600), cz=h * 0.52, dist=h * 2.0, lens=50)
    if key == "mask_rain":                             # 高髻 + 伞柄都要进画，拉远一点、往下一点
        shoot(os.path.join(out, "%s_头像_占位.png" % lab), (800, 800), cz=h * 0.62, dist=h * 0.92, lens=50, pitch=2)
    else:
        shoot(os.path.join(out, "%s_头像_占位.png" % lab), (800, 800), cz=h * 0.78, dist=h * 1.05, lens=50, pitch=2)
    print("MASKART", key, lab, flush=True)
