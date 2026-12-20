# -*- coding: utf-8 -*-
"""把本集的格斗身材体素小人导出成不依赖场景的素材（在 Blender 里跑，开源时写的）：

    blender -b --factory-startup -P renderer/export_voxchars.py -- <输出目录> [key1,key2,...]

每人：<key>.glb（各部件是独立节点、带顶点色，枢轴在关节上）、<key>.json（方块数据，voxkit.from_json 可读回）、
<key>_正面.png、<key>_斜45.png（透明底）。仓库顶层 characters/fight/ 就是这样导出的。"""
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "src"))

import bpy  # noqa: E402
import numpy as np  # noqa: E402
from mathutils import Vector  # noqa: E402

import voxchars  # noqa: E402
import voxkit as VK  # noqa: E402

KEYS = ["astra", "opus", "opus56", "mask_fish", "gemini", "helium", "gemini_s", "deepseek", "glm", "kimi", "qwen", "doubao", "minimax", "mistral", "mimo",
        "motif", "cohere", "k2", "sarvam"]
HEAD_CHILD = ("hairback", "tailL", "tailR")
BODY_CHILD = ("armA", "armB", "tail")


def linear(c):
    return ((c / 12.92) if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4)


def material(name):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes["Principled BSDF"]
    bsdf.inputs["Roughness"].default_value = 0.92
    att = nt.nodes.new("ShaderNodeAttribute")
    att.attribute_name = "col"
    nt.links.new(att.outputs["Color"], bsdf.inputs["Base Color"])
    return mat


def build(key):
    M = voxchars.build(key)
    mat = material("vox_" + key)
    root = bpy.data.objects.new(key, None)
    bpy.context.scene.collection.objects.link(root)
    obs = {}
    for nm, part in M.parts.items():
        d = part.mesh()
        V = np.asarray(d["V"], dtype=float)
        F = [list(map(int, f)) for f in d["F"]]
        C = np.asarray(d["C"], dtype=float)
        me = bpy.data.meshes.new(nm)
        me.from_pydata(V.tolist(), [], F)
        me.update()
        att = me.color_attributes.new("col", "FLOAT_COLOR", "CORNER")
        li = 0
        for fi, f in enumerate(F):
            for k, vi in enumerate(f):
                if C.shape[0] == len(F):
                    col = C[fi]
                elif C.shape[0] == len(V):
                    col = C[vi]
                else:
                    col = C[li]
                att.data[li].color = (float(col[0]), float(col[1]), float(col[2]), 1.0)
                li += 1
        me.materials.append(mat)
        ob = bpy.data.objects.new(nm, me)
        bpy.context.scene.collection.objects.link(ob)
        obs[nm] = ob
    for nm, ob in obs.items():
        piv = np.array(M.parts[nm].pivot) * VK.U
        par, ref = root, None
        if nm in HEAD_CHILD or nm.startswith("face_"):
            par, ref = obs["head"], "head"
        elif nm in BODY_CHILD:
            par, ref = obs["body"], "body"
        ob.parent = par
        ob.location = tuple(piv - (np.array(M.parts[ref].pivot) * VK.U if ref else 0))
        if nm.startswith("face_") and nm != "face_open":
            ob.hide_viewport = True
            ob.hide_render = True
    return M, obs


def new_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_EEVEE"
    sc.render.film_transparent = True
    sc.render.resolution_x = sc.render.resolution_y = 768
    sc.render.image_settings.file_format = "PNG"
    sc.render.image_settings.color_mode = "RGBA"
    sc.view_settings.view_transform = "Standard"
    w = bpy.data.worlds.new("w")
    sc.world = w
    w.use_nodes = True
    bg = w.node_tree.nodes["Background"]
    bg.inputs["Color"].default_value = (0.8, 0.84, 0.9, 1.0)
    bg.inputs["Strength"].default_value = 0.75
    sun = bpy.data.lights.new("sun", "SUN")
    sun.energy = 3.2
    so = bpy.data.objects.new("sun", sun)
    so.rotation_euler = (math.radians(48), 0, math.radians(35))
    sc.collection.objects.link(so)
    return sc


def shot(sc, obs, yaw_deg, path):
    bpy.context.view_layer.update()
    pts = [ob.matrix_world @ v.co for ob in obs.values() if not ob.hide_render for v in ob.data.vertices]
    lo = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
    hi = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
    c = (lo + hi) / 2
    cd = bpy.data.cameras.new("cam")
    cd.type = "ORTHO"
    cd.ortho_scale = max(hi.z - lo.z, (hi - lo).length * 0.82) * 1.12
    cam = bpy.data.objects.new("cam", cd)
    sc.collection.objects.link(cam)
    sc.camera = cam
    yaw, pitch = math.radians(yaw_deg), math.radians(12.0)
    d = Vector((math.sin(yaw) * math.cos(pitch), -math.cos(yaw) * math.cos(pitch), math.sin(pitch)))
    cam.location = c + d * 8.0
    cam.rotation_euler = (-d).to_track_quat("-Z", "Y").to_euler()
    sc.render.filepath = path
    bpy.ops.render.render(write_still=True)
    bpy.data.objects.remove(cam)


def main():
    a = sys.argv[sys.argv.index("--") + 1:]
    out = os.path.abspath(a[0])
    keys = a[1].split(",") if len(a) > 1 else KEYS
    os.makedirs(out, exist_ok=True)
    for key in keys:
        sc = new_scene()
        M, obs = build(key)
        with open(os.path.join(out, key + ".json"), "w", encoding="utf-8") as fh:
            json.dump(M.to_json(), fh, ensure_ascii=False)
        shot(sc, obs, 0.0, os.path.join(out, key + "_正面.png"))
        shot(sc, obs, 45.0, os.path.join(out, key + "_斜45.png"))
        kw = dict(filepath=os.path.join(out, key + ".glb"), export_format="GLB", export_yup=True, export_apply=False, use_visible=False)
        try:
            bpy.ops.export_scene.gltf(export_vertex_color="ACTIVE", export_all_vertex_colors=True, **kw)
        except TypeError:
            bpy.ops.export_scene.gltf(**kw)
        print("EXPORTED", key, flush=True)


if __name__ == "__main__":
    main()
