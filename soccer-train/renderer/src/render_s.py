# -*- coding: utf-8 -*-
"""Blender 入口：建球场 + 4 个体素小人 + 球，逐帧摆放并渲染（只出 3D 画面，信息栏由 compose_s.py 叠）。
blender -b --factory-startup -P render_s.py -- --job job.json --out 帧目录 [--frames a:b | --shots f1,f2,...] [--samples 10] [--pct 75]
每一帧都是时间表里那一帧的纯函数：可以任意切段并行、断点续渲（已存在的帧跳过）。"""
import math
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bpy
from mathutils import Vector, Quaternion

import scene_lib as SL
import stage_kit as SK
import stage_pitch as SPI
import rig as RG
import rig_soccer as RS
import sframe
import sjob
import spose as SP
import stl


def parse():
    a = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    o = dict(job=None, out=None, frames=None, shots=None, samples="10", pct="75", png="0", probe=None)
    k = 0
    while k < len(a):
        if a[k].startswith("--"):
            o[a[k][2:]] = a[k + 1]
            k += 2
        else:
            k += 1
    return o


def hex3(h):
    c = SL.hexc(h)
    return (c[0], c[1], c[2])


class SceneS:
    def __init__(self, job):
        self.job = job
        self.probe = None
        self.m, self.tl = sjob.build(job)
        m = self.m
        SL.clear_scene()
        coll = bpy.context.scene.collection
        self.P = SPI.Pitch(m, coll, preset=job["preset"])
        self.tcol = [hex3(c) for c in job["team_colors"]]
        self.F = []
        RG.CHAR_SCALE = 1.4 * float(self.tl.o.char_k)       # 第三轮：人物比例
        for p in range(4):
            self.F.append(RS.Player(m.keys[p], coll, "P%d" % p, team=job["team_colors"][p // 2]))
        # 脚下光环 = 判定身体圆：外沿正好是 RP（观众看得出"占地"，人缩小后也知道球 / 人是碰到这一圈才弹开）
        rp = m.RP / 700.0
        self.rp = rp
        self.rings = [SPI.build_ring(coll, "ring%d" % p, rp - 0.055, rp, alpha_in=0.95, alpha_out=0.95) for p in range(4)]
        self.halo = [SPI.build_ring(coll, "halo%d" % p, rp, rp + 0.2, alpha_in=0.45, alpha_out=0.0) for p in range(4)]
        for p in range(4):
            c = self.tcol[p // 2]
            self.rings[p].color = c + (1.0,)
            self.halo[p].color = c + (1.0,)
        self.bursts = [SPI.build_ring(coll, "burst%d" % p, 0.8, 1.0, alpha_in=0.0, alpha_out=0.9) for p in range(4)]
        self.r_ball = m.RB / 700.0
        self.ball = SPI.build_ball(coll, self.r_ball)
        self.trail = SPI.build_trail(coll)
        # 12-03：沿真实路线的拖尾（TRAIL_N 节，往回取样 TRAIL_SPAN 步，不跨重新开球）
        self.trail_segs = []
        if getattr(self.tl.o, "smooth", True):
            for j in range(TRAIL_N):
                k0, k1 = j / TRAIL_N, (j + 1) / TRAIL_N
                self.trail_segs.append(SPI.build_trail_seg(coll, "trail%d" % j, 0.8 * (1 - k0) ** 1.6, 0.8 * (1 - k1) ** 1.6,
                                                           0.5 * (1 - 0.75 * k0), 0.5 * (1 - 0.75 * k1)))
        SK.char_lights(coll, [ob for R in self.F for ob in R.objs_all()] + [self.ball], self.P.stage)
        cd = bpy.data.cameras.new("cam")
        cd.lens = stl.LENS
        cd.sensor_width = stl.SENSOR
        cd.clip_start = 0.2
        cd.clip_end = 400.0
        cd.dof.use_dof = True
        cd.dof.aperture_blades = 6
        self.cam = bpy.data.objects.new("cam", cd)
        coll.objects.link(self.cam)
        bpy.context.scene.camera = self.cam

    def apply_frame(self, i):
        m, tl = self.m, self.tl
        f = tl.frames[i]
        st = sframe.frame_state(m, tl, f)
        sec = i / stl.FPS
        for p, (x, y, h, pose) in enumerate(st["players"]):
            R = self.F[p]
            R.place(x, y, h, pose)
            px_, py_ = pose.get("phys", (x, y))
            self.rings[p].location = (px_, py_, 0.018)
            self.halo[p].location = (px_, py_, 0.016)
            self.rings[p].rotation_euler = (0, 0, sec * 0.8)
            # 判定圆被碰到（球撞身体 / 两人相撞）的那一下，光环闪白
            fl = 0.0
            if f["kind"] in ("live", "replay"):
                g = f["gt"]
                for t in m.touch_by_p[p]:
                    if t > g + 1:
                        break
                    bp = m.bpath.get(t)
                    tc = t + (bp[0] if bp else 1.0)
                    if -0.2 <= g - tc <= 1.6:
                        fl = max(fl, 1.0 - abs(g - tc - 0.1) / 1.5)
                for t in m.bump_by_p[p]:
                    if t > g + 1:
                        break
                    if -0.3 <= g - (t + 1) <= 1.6:
                        fl = max(fl, 1.0 - abs(g - (t + 1)) / 1.6)
            c = self.tcol[p // 2]
            fl = max(0.0, min(1.0, fl)) * 0.8
            self.rings[p].color = tuple(a + (1.0 - a) * fl for a in c) + (1.0,)
            # 踢球：触球那一刻在球的位置炸开一圈冲击环（大小 / 亮度跟力度走；轻触几乎看不见）。球撞身体：一小圈灰白尘
            b = self.bursts[p]
            b.hide_render = True
            if f["kind"] in ("live", "replay"):
                ku = sframe.kick_u(m, p, f["gt"])
                if ku is not None and 0.0 <= ku[0] <= 2.2:
                    u = ku[0] / 2.2
                    k = ku[2]
                    bx, by = m.ball[k["t"]]
                    pw = ku[1]
                    big = 1.0 if k["kind"] in ("shot", "clear") else 0.0
                    b.hide_render = False
                    s = 0.2 + u * (0.35 + 0.9 * pw + 0.5 * big)
                    b.location = (bx, by, 0.03)
                    b.scale = (s, s, 1)
                    b.color = (1.0, 1.0, 0.95, (1 - u) ** 1.5 * (0.25 + 0.75 * pw))
                else:
                    for t in m.touch_by_p[p]:
                        if t > f["gt"] + 1:
                            break
                        bp = m.bpath.get(t)
                        tc = t + (bp[0] if bp else 1.0)
                        u = (f["gt"] - tc) / 1.2
                        if 0.0 <= u <= 1.0 and m.touch_of[(t, p)]["bounce"]:
                            hx, hy = bp[1] if bp else m.ball[t + 1]
                            b.hide_render = False
                            s = 0.15 + 0.35 * u
                            b.location = (hx, hy, 0.03)
                            b.scale = (s, s, 1)
                            b.color = (0.9, 0.92, 0.88, (1 - u) ** 2 * 0.35)
        if self.probe is not None:
            row = dict(i=i, gt=f["gt"], kind=f["kind"], ball=list(st["ball"]), pl=[])
            for p in range(4):
                R = self.F[p]
                x_, y_, h_, pose_ = st["players"][p]
                row["pl"].append(dict(toe={k: list(v) for k, v in R.toe_world.items()},
                                      err={k: list(v) for k, v in R.reach_err.items()},
                                      root=[x_, y_], phys=list(pose_.get("phys", (x_, y_))), lk=pose_.get("lunge", (0, 0, ""))[2]))
            self.probe.append(row)
        # 球
        bx, by = st["ball"]
        bh = st.get("ball_h", 0.0)
        self.ball.location = (bx, by, self.r_ball + bh)
        q = st["broll"]
        self.ball.rotation_quaternion = Quaternion(q)
        # 拖尾：球快的时候才有
        if f["kind"] in ("live", "replay") and not self.trail_segs:
            vx, vy = m.state(f["gt"])["bvel"]
        else:
            vx, vy = 0.0, 0.0
        if self.trail_segs:
            self._trail_path(f, bx, by, bh)
        sp = math.hypot(vx, vy)
        if sp > 0.25:
            L = min(2.6, sp * 3.2) * (1.0 if f["kind"] == "live" else 1.3)
            self.trail.hide_render = False
            self.trail.location = (bx, by, self.r_ball)
            self.trail.rotation_euler = (0, 0, math.atan2(-vy, -vx))
            self.trail.scale = (L, self.r_ball * 1.6, 1)
            self.trail.color = (1.0, 1.0, 1.0, min(0.85, (sp - 0.25) * 1.6))
        else:
            self.trail.hide_render = True
        # 进球：围板闪进球方颜色，观众跳
        excite = 0.0
        if f["kind"] == "celeb":
            g = m.goals[f["goal"]]
            excite = min(1.0, f["sec"] / 0.3) * (1.0 if f["sec"] < 2.0 else max(0.0, 1 - (f["sec"] - 2.0) / 0.6))
            blink = 0.5 + 0.5 * math.cos(f["sec"] * 9.0)
            self.P.flash_boards(self.tcol[g["team"]], excite * (0.45 + 0.4 * blink))
        elif f["kind"] == "final":
            excite = min(1.0, f["sec"] / 0.4) * 0.7
            self.P.flash_boards((1, 1, 1), 0.0)
        else:
            self.P.flash_boards((1, 1, 1), 0.0)
        self.P.crowd_anim(sec, excite)
        # 镜头
        c = f["cam"]
        loc, tgt = Vector(c["loc"]), Vector(c["tgt"])
        self.cam.location = loc
        self.cam.rotation_euler = (tgt - loc).to_track_quat('-Z', 'Y').to_euler()
        self.cam.data.lens = c["lens"]
        self.cam.data.dof.focus_distance = (tgt - loc).length
        self.cam.data.dof.aperture_fstop = 2.2 if f["kind"] in ("celeb",) else 4.0 if f["kind"] == "replay" else 12.0


TRAIL_N = 8          # 拖尾节数
TRAIL_SPAN = 3.0     # 往回取样多少步（12 步/秒时 0.25 秒）


def _trail_path_impl(self, f, bx, by, bh):
    m = self.m
    segs = self.trail_segs
    for ob in segs:
        ob.hide_render = True
    if f["kind"] not in ("live", "replay") or f.get("net") is not None:
        return
    gt = f["gt"]
    lo = max([float(r) for r in m.resets if r <= gt] + [0.0])
    vx, vy = m.ball_vel(gt)
    sp = math.hypot(vx, vy)
    vis = min(1.0, max(0.0, (sp - 0.25) / 0.55))
    if vis <= 0.0:
        return
    k_len = 1.0 if f["kind"] == "live" else 1.3
    pts = [(bx, by, self.r_ball + bh)]
    for j in range(1, TRAIL_N + 1):
        g2 = max(lo, gt - TRAIL_SPAN * k_len * j / TRAIL_N)
        x2, y2 = m.ball_at(g2)
        pts.append((x2, y2, self.r_ball + m.ball_h(g2)))
    w = self.r_ball * 1.6
    for j, ob in enumerate(segs):
        a, b = pts[j], pts[j + 1]
        dx, dy, dz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
        L = math.sqrt(dx * dx + dy * dy + dz * dz)
        if L < 1e-4:
            break
        ob.hide_render = False
        ob.location = a
        ob.rotation_euler = (0.0, -math.atan2(dz, math.hypot(dx, dy)), math.atan2(dy, dx))
        ob.scale = (L, w, 1.0)
        ob.color = (1.0, 1.0, 1.0, min(1.0, vis))


SceneS._trail_path = _trail_path_impl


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
    sc.render.threads = int(os.environ.get("SOCCER_THREADS", "4"))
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
    job = sjob.load(o["job"])
    S = SceneS(job)
    setup_render(int(o["samples"]), int(o["pct"]), png=bool(o["shots"]) or o["png"] == "1")
    sc = bpy.context.scene
    out = o["out"]
    os.makedirs(out, exist_ok=True)
    print("BUILD_SEC %.1f frames %d" % (time.time() - t0, S.tl.n), flush=True)
    if o["probe"]:
        # 判定核对：只摆姿势不渲染，记下每帧每人两只脚触球点的世界坐标和 IK 误差
        import json
        S.probe = []
        idx = [int(v) for v in open(o["frames"]).read().split()] if o["frames"] and os.path.isfile(o["frames"]) else range(S.tl.n)
        for i in idx:
            S.apply_frame(i)
        with open(o["probe"], "w", encoding="utf-8") as fp:
            json.dump(S.probe, fp)
        print("PROBE %d frames %.1f s" % (len(S.probe), time.time() - t0), flush=True)
        return
    if o["shots"]:
        for f in [int(v) for v in o["shots"].split(",")]:
            f = min(f, S.tl.n - 1)
            S.apply_frame(f)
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
        if len(marks) % 20 == 0:
            print("PROGRESS %d/%d  %.2f s/frame" % (f - a + 1, b - a, (marks[-1] - marks[0]) / max(1, len(marks) - 1)), flush=True)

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
