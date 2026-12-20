# -*- coding: utf-8 -*-
"""Blender 入口：建场景（竹林 + 两个选手 + 残影 + 特效），逐帧摆放并渲染。
blender -b --factory-startup -P render13.py -- --out 目录 [--frames a:b | --shots f1,f2,...] [--samples 10] [--pct 75]
                                                [--src choreo | --replay 回放文件]
每一帧都是时间表里那一帧的纯函数，所以可以任意切段并行、断点续渲（已存在的帧跳过）。"""
import math
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bpy
from mathutils import Vector

import scene_lib as SL
import moves
import rig as RG
import fx13
import stage_kit as SK
import timeline as TL
import source

FSTOP = 0.32          # 景深：只有玩法平面是清楚的，背景虚掉（第二轮）
# 第三轮：残影只留给"快到看不清"的动作（冲刺无敌那几帧、瞬身现身、突进 / 大招连斩，由 moves 的 ghost 决定），普通出招、被打飞不再拖残影
GHOST_ACTS = {"dash": (0, 3), "tele_in": (0, 2)}
N_GHOST = 2
# 第三轮：每个座位在纵深上错开一点（米，+ = 离镜头远），贴身时两个大头不再互相穿插，近的那个盖住远的
DEPTH = (-0.16, 0.16, -0.06, 0.06, -0.11, 0.11)      # 第八轮：5、6 号座位也错开


def parse():
    a = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    o = dict(out=None, frames=None, shots=None, samples="10", pct="75", src="choreo", replay=None, png="0", hitbox="0")
    k = 0
    while k < len(a):
        if a[k].startswith("--"):
            o[a[k][2:]] = a[k + 1]
            k += 2
        else:
            k += 1
    return o


def _flash_k(R):
    """第五轮：人身上体素颜色的平均亮度（线性）→ 闪白系数。亮度 0.25 以下 = 1，0.45 以上 = 0.25（白色系）。"""
    import numpy as np
    tot, n = 0.0, 0
    for ob in R.objs:
        me = getattr(ob, "data", None)
        if me is None or not hasattr(me, "color_attributes") or "col" not in me.color_attributes:
            continue
        a = me.color_attributes["col"].data
        arr = np.zeros(len(a) * 4, dtype=np.float32)
        a.foreach_get("color", arr)
        arr = arr.reshape(-1, 4)
        tot += float((0.2126 * arr[:, 0] + 0.7152 * arr[:, 1] + 0.0722 * arr[:, 2]).sum())
        n += len(arr)
    lum = tot / max(n, 1)
    R.lum = lum
    return max(0.25, min(1.0, (0.5 - lum) / 0.25))


class Scene13:
    def __init__(self, m):
        self.m = m
        self.tl = TL.Timeline(m)
        SL.clear_scene()
        coll = bpy.context.scene.collection
        self.STG = SK.module_for(m.stage)
        self.stage = self.STG.build(m.stage, coll)
        self.barrier = SK.build_barrier(coll, m.stage.get("height", 16.0), self.stage.get("barrier_col", "#B45CFF"))
        self.base_light = dict(sun=self.stage["sun"].data.energy, rim=self.stage["rim"].data.energy,
                               amb=self.stage["amb"].inputs['Strength'].default_value)
        self.F, self.G = [], []
        for i, fd in enumerate(m.fighters):
            self.F.append(RG.Fighter(fd["key"], coll, "P%d" % i))
            self.G.append([RG.Fighter(fd["key"], coll, "P%d_g%d" % (i, k), ghost=True) for k in range(N_GHOST)])
        self.colors = [fd["color"] for fd in m.fighters]
        # 第八轮：Boss 放大一号（判定照旧，出招的手脚长度由 rig._reach 对准判定框）
        b = getattr(m, "boss", -1)
        if b is not None and 0 <= b < len(self.F):
            for R in [self.F[b]] + self.G[b]:
                R.s *= TL.BOSS_SCALE
                R.height *= TL.BOSS_SCALE
        # 第五轮：按每个人身上的平均亮度定闪白强度（白色系 Terra / Luna / Kimi 闪白减到 1/4，不再糊成一团）
        self.flash_k = [_flash_k(R) for R in self.F]
        # 第四轮：人物专用的轮廓光 / 补光（灯光链接，只照人），任何主题、任何变体下人都比背景亮、轮廓清楚
        SK.char_lights(coll, [ob for R in self.F for ob in R.objs_all()], self.stage)
        self.fx = fx13.FX(coll, m, self.tl, self.colors)
        self.fx.vic_k = [max(0.35, min(1.0, (0.6 - getattr(R, "lum", 0.3)) / 0.35)) for R in self.F]   # 命中闪光灯打在白色系身上减弱
        self.fx.team_cols = [TL.team_hex(m, k) for k in range(len(m.fighters))] if m.team_mode() else None   # 第八轮：脚下光圈
        self.fx.boss = b if b is not None else -1
        cd = bpy.data.cameras.new("cam")
        cd.lens = TL.LENS
        cd.sensor_width = TL.SENSOR
        cd.clip_start = 0.3
        cd.clip_end = 600.0
        cd.dof.use_dof = True
        cd.dof.aperture_fstop = self.stage.get("fstop", FSTOP)      # 第四轮：主题可以自己定景深（屋顶雨夜远处城市要看得出层次）
        cd.dof.aperture_blades = 6
        self.cam = bpy.data.objects.new("cam", cd)
        coll.objects.link(self.cam)
        bpy.context.scene.camera = self.cam
        self.hit_frames = {}
        for e in m.events:
            if e["type"] in ("hit", "block", "hit_dummy") and e.get("vic") is not None:
                self.hit_frames.setdefault(e["vic"], []).append(e)

    def _ghost_on(self, st, p=None):
        if p is not None and p.get("ghost", 0) > 0.4:
            return True
        g = GHOST_ACTS.get(st["act"])
        if st["act"] == "hidden" and st.get("prev") != "tele_out":
            return False
        return g is not None and g[0] <= st["t"] <= g[1]

    def apply_frame(self, i):
        m, tl = self.m, self.tl
        info = tl.info(i)
        gt = info["gt"]
        ctx = dict(fighters=[])
        # 顿帧里挨打的人：直接换成下一步的受击姿势（引擎这一步扣血，被打的人下一步进入 hit / airhit）——画面上"打到"和"挨打"同一帧
        prev_v = {}
        if info["fz"] == "hit":
            for e in m.events:
                if e["s"] == int(round(gt)) and e["type"] in ("hit", "block", "throw") and e.get("vic") is not None:
                    prev_v[e["vic"]] = e
        for k, R in enumerate(self.F):
            st = m.at(k, gt)
            if k in prev_v:
                s1 = m.at(k, min(m.n - 1, int(round(gt)) + 1))
                st = dict(s1, x=st["x"], z=st["z"], vx=0.0, vz=0.0)
            p = moves.pose(st)
            if p.get("flash", 0) > 0:          # 第五轮：动作自带的闪白（挨打 / 被挑飞 / KO 0.5～0.7）也按亮度打折
                p = dict(p, flash=p["flash"] * self.flash_k[k])
            if k in prev_v:                    # 顿帧里只闪第一帧（整段都白就看不清被打的样子）
                p = dict(p)
                p["flash"] = 0.42 * self.flash_k[k] if (info["fk"] == 0 and prev_v[k]["type"] == "hit") else 0.0
            if st.get("fade", 0) > 0:          # 四人局出局的人：缩小、沉下去（fx 里化成方块散开）
                p = dict(p)
                k2 = max(0.0, 1.0 - st["fade"])
                p["sx"] *= k2
                p["sz"] *= k2
            # 顿帧里挨打的人原地抖
            if info["fz"] and info["fz"] != "super":
                for e in self.hit_frames.get(k, []):
                    if e["s"] == int(round(gt)) and e["type"] in ("hit", "block"):
                        amp = 0.06 if e["type"] == "hit" else 0.025
                        p = dict(p)
                        p["dx"] = p["dx"] + amp * (1 if info["fk"] % 2 == 0 else -1) * (1 - info["fk"] / float(info["fn"] + 1))
                        if e["type"] == "hit":
                            p["flash"] = max(p["flash"], 0.45 * self.flash_k[k] if info["fk"] < 1 else 0.0)
            surf = m.surface_below(st["x"], st["z"] + 0.05)
            st = dict(st, y=DEPTH[k % len(DEPTH)])
            R.apply(p, st, surface_z=surf)
            R.set_blob(st["x"], surf, st["z"] - surf, vis=st["vis"] and p["sz"] > 0.05)
            ctx["fighters"].append(dict(st=st, pose=p, hand=dict(R.hand) if R.vis else {}))
            # 残影：往回取 2、4、6 步时的样子
            on = self._ghost_on(st, p) and not info["fz"] == "super" and st["vis"]
            for j, Gk in enumerate(self.G[k]):
                if not on:
                    Gk.set_visible(False)
                    continue
                g2 = gt - 1.6 * (j + 1)
                s2 = m.at(k, max(0.0, g2))
                if not s2["vis"] or s2["act"] == "hidden":
                    Gk.set_visible(False)
                    continue
                p2 = moves.pose(s2)
                col = fx13.lin(self.colors[k])
                ga = 0.5 if st["act"] in ("xblink", "xrush", "xchain") else 1.0
                s2 = dict(s2, y=DEPTH[k % len(DEPTH)] + 0.02)
                Gk.apply(p2, s2, surface_z=m.surface_below(s2["x"], s2["z"] + 0.05), color=col,
                         alpha=0.26 * ga * (1 - j / float(N_GHOST + 0.5)))
        self.fx.update(i, ctx)
        self.stage["update"](info["sec"])
        # 镜头
        loc, look, lens = tl.cam(i)
        self.cam.location = loc
        self.cam.rotation_euler = (Vector(look) - Vector(loc)).to_track_quat('-Z', 'Y').to_euler()
        self.cam.data.lens = lens
        self.cam.data.dof.focus_distance = max(1.0, -loc[1])
        # 结界（第四轮：放到镜头之后，合成器按镜头把墙外区域压暗；v2 第38局钟响后结界淡出，胜利画面全亮无遮挡）
        wl = m.wall_at(gt)
        if wl is not None:
            sh0 = getattr(m, "shrink", (600, 1350))[0]
            al = max(0.0, min(1.0, (gt - sh0 + 45) / 45.0))
            if os.environ.get("FIGHT_G38_PLAN") and gt >= 1800.0:
                al *= max(0.0, 1.0 - (gt - 1800.0) / 10.0)
            SK.update_barrier(self.barrier, wl, al, info["sec"], cam=(loc, look, lens))
        else:
            SK.update_barrier(self.barrier, 30.0, 0.0, info["sec"], cam=None)
        d = info["dim"]
        k = 0.55 + 0.45 * d
        self.stage["sun"].data.energy = self.base_light["sun"] * k
        self.stage["rim"].data.energy = self.base_light["rim"] * k
        self.stage["amb"].inputs['Strength'].default_value = self.base_light["amb"] * k
        return info


def write_hitbox(S, i, path):
    """判定框叠加（--hitbox 1）：这一帧引擎的框投影到画面，存成 path（fNNNNN.hb.json），hitbox13.py overlay 再叠上去。"""
    import json
    from bpy_extras.object_utils import world_to_camera_view
    import hitbox13
    sc = bpy.context.scene
    bpy.context.view_layer.update()
    W = sc.render.resolution_x * sc.render.resolution_percentage / 100.0
    H = sc.render.resolution_y * sc.render.resolution_percentage / 100.0
    fr = S.tl.frames[i]
    k = int(math.floor(fr["gt"] + 1e-6))
    out = []
    for (kind, x0, x1, z0, z1, lab, who) in hitbox13.boxes_at(S.m, k):
        pts = []
        for (x, z) in ((x0, z0), (x1, z0), (x1, z1), (x0, z1)):
            v = world_to_camera_view(sc, S.cam, Vector((x, 0.0, z)))
            pts.append([round(v.x * W, 1), round((1 - v.y) * H, 1)])
        out.append(dict(kind=kind, pts=pts, label=lab, who=who))
    evs = [e["type"].upper() for e in S.m.events if e["s"] == k and e["type"] in ("hit", "block", "throw")]
    tag = "帧 %d  步 %d%s%s" % (i, k, "  顿帧" if fr["fz"] == "hit" else "", ("  " + "/".join(evs)) if evs else "")
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(dict(frame=i, step=k, boxes=out, tag=tag), fh, ensure_ascii=False)


def setup_render(samples=10, pct=75, png=False):
    sc = bpy.context.scene
    sc.render.engine = 'BLENDER_EEVEE'
    sc.render.resolution_x = 1920
    sc.render.resolution_y = 1080
    sc.render.resolution_percentage = pct
    sc.render.film_transparent = False
    if png:
        sc.render.image_settings.file_format = 'PNG'
        sc.render.image_settings.color_mode = 'RGB'
        sc.render.image_settings.compression = 15
    else:
        sc.render.image_settings.file_format = 'JPEG'
        sc.render.image_settings.quality = 95
    sc.view_settings.view_transform = 'Standard'
    sc.view_settings.look = 'None'
    sc.render.threads_mode = 'FIXED'
    sc.render.threads = 4
    sc.render.use_persistent_data = True
    ee = sc.eevee
    ee.taa_render_samples = samples
    ee.use_shadows = True
    ee.shadow_ray_count = 1
    ee.shadow_step_count = 6
    try:
        ee.use_raytracing = True
        ee.ray_tracing_method = 'SCREEN'
        ee.ray_tracing_options.resolution_scale = '2'
    except Exception:
        pass
    try:
        ee.use_fast_gi = True
        ee.fast_gi_method = 'GLOBAL_ILLUMINATION'
        ee.fast_gi_distance = 2.5
        ee.fast_gi_ray_count = 2
        ee.fast_gi_step_count = 6
        ee.fast_gi_resolution = '4'
    except Exception:
        pass


def main():
    o = parse()
    t0 = time.time()
    m = source.load(o["src"], o.get("replay"))
    S = Scene13(m)
    setup_render(int(o["samples"]), int(o["pct"]), png=bool(o["shots"]) or o["png"] == "1")
    sc = bpy.context.scene
    out = o["out"]
    os.makedirs(out, exist_ok=True)
    print("BUILD_SEC %.1f frames %d" % (time.time() - t0, S.tl.n), flush=True)
    if o["shots"]:
        for f in [int(v) for v in o["shots"].split(",")]:
            S.apply_frame(min(f, S.tl.n - 1))
            if o["hitbox"] == "1":
                write_hitbox(S, min(f, S.tl.n - 1), os.path.join(out, "f%05d.hb.json" % f))
            sc.render.filepath = os.path.join(out, "f%05d.png" % f)
            bpy.ops.render.render(write_still=True)
            print("STILL", f, flush=True)
        return
    a, b = 0, S.tl.n
    if o["frames"]:
        a, b = [int(v) for v in o["frames"].split(":")]
        b = min(b, S.tl.n)
    marks = []

    def pre(scene, *args):
        f = scene.frame_current
        marks.append(time.time())
        S.apply_frame(min(max(f, 0), S.tl.n - 1))
        if o["hitbox"] == "1":
            write_hitbox(S, min(max(f, 0), S.tl.n - 1), os.path.join(out, "%05d.hb.json" % f))
        if len(marks) % 10 == 0:
            print("PROGRESS %d/%d  %.2f s/frame" % (f - a + 1, b - a, (marks[-1] - marks[0]) / max(1, len(marks) - 1)),
                  flush=True)

    bpy.app.handlers.frame_change_pre.append(pre)
    sc.frame_start, sc.frame_end, sc.frame_step = a, b - 1, 1
    sc.render.use_overwrite = False
    sc.render.use_placeholder = False
    sc.render.use_file_extension = True
    sc.render.filepath = os.path.join(out, "#####")
    bpy.ops.render.render(animation=True)
    print("DONE %d frames in %.1f s" % (b - a, time.time() - t0), flush=True)


if __name__ == "__main__":
    main()
