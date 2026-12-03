# -*- coding: utf-8 -*-
"""体素小人的透明底"立绘"（信息卡、进化对比标题用；Astra / 豆包没有透明立绘，用这个最统一）。
blender -b --factory-startup -P portrait_vox.py -- --out 目录 --keys astra,fable,... [--pose idle|cheer|kick] [--team #2E8CFF] [--samples 32]
每人出 <key>_<pose>.png（900 × 1200，透明底）。"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bpy
from mathutils import Vector

import scene_lib as SL
import stage_kit as SK
import rig_soccer as RS
import spose as SP


def parse():
    a = sys.argv[sys.argv.index("--") + 1:]
    o = dict(out=None, keys="astra", pose="cheer", team="#2E8CFF", samples="32")
    for k in range(0, len(a) - 1, 2):
        o[a[k].lstrip("-")] = a[k + 1]
    return o


def pose_of(name):
    if name == "idle":
        return SP.run(0.0, 0.0, 0.8)
    if name == "kick":
        return SP.kick(0.4, 0.9)
    if name == "sad":
        return SP.dejected(0.5, 0)
    return SP.celebrate(0.3, 2)


def main():
    o = parse()
    os.makedirs(o["out"], exist_ok=True)
    for key in o["keys"].split(","):
        SL.clear_scene()
        SL._MATS.clear()
        coll = bpy.context.scene.collection
        SK.setup_world("#BFC8DA", "#8EA0C4", "#C8D2E6", 0.9)
        sun, rim = SK.add_sun((1.0, 0.96, 0.9), 3.0, -60.0, 45.0, (0.8, 0.88, 1.0), 2.2, rim_az=120.0, rim_el=35.0)
        R = RS.Player(key, coll, "P", team=o["team"] if o["team"] != "none" else None)
        p = pose_of(o["pose"])
        R.place(0.0, 0.0, math.radians(-90 + 28), p)       # 3/4 朝镜头
        R.blob.hide_render = True
        SK.char_lights(coll, R.objs_all(), dict(preset="sunny", rim=rim))
        cd = bpy.data.cameras.new("cam")
        cd.lens = 70
        cam = bpy.data.objects.new("cam", cd)
        coll.objects.link(cam)
        h = R.height
        tgt = Vector((0, 0, h * 0.5 + p["dz"]))
        cam.location = tgt + Vector((0.0, -4.3, 0.75))
        cam.rotation_euler = (tgt - cam.location).to_track_quat('-Z', 'Y').to_euler()
        sc = bpy.context.scene
        sc.camera = cam
        sc.render.engine = 'BLENDER_EEVEE'
        sc.render.resolution_x, sc.render.resolution_y = 900, 1200
        sc.render.film_transparent = True
        sc.render.image_settings.file_format = 'PNG'
        sc.render.image_settings.color_mode = 'RGBA'
        sc.view_settings.view_transform = 'Standard'
        sc.eevee.taa_render_samples = int(o["samples"])
        sc.render.filepath = os.path.join(o["out"], "%s_%s.png" % (key, o["pose"]))
        bpy.ops.render.render(write_still=True)
        print("PORTRAIT", key, flush=True)


if __name__ == "__main__":
    main()
