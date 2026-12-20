# -*- coding: utf-8 -*-
r"""揭面镜头素材（12-16 美化）：蒙面高手在擂台上抬手扯下面巾（斗笠）→ 一团烟一闪 → 露出真身（GPT-6.3 的体素造型 Astra）。
只是一段素材，不是对局；用在终章"揭面"。场景、灯光和成片同一套（stage_kit 主题 + 人物轮廓光），镜头半身近景。
blender -b --factory-startup -t 8 -P src\reveal13.py -- --out <目录> --mask mask_wind [--real astra] [--replay 回放（取场地）]
                                                      [--pct 100] [--samples 16] [--frames a:b] [--shots 0,40,60]
每帧是纯函数，可以断点续渲（已有的帧跳过）。默认 150 帧（5 秒）：
  0～44 蒙面站定（镜头慢推）→ 44～58 抬手抓住面巾 → 58 扯下：面巾（斗笠）甩出画面、一团烟、白闪 → 58～150 真身放下手、笑一下、抬头看镜头。"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import bpy
from mathutils import Vector

import scene_lib as SL
import moves
import rig as RG
import stage_kit as SK
import voxkit as VK
import voxchars
import source

N = 150
PULL = 58             # 扯下面巾那一帧


def parse():
    a = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    o = dict(out=None, mask="mask_wind", real="astra", replay=None, pct="100", samples="16", frames=None, shots=None)
    k = 0
    while k < len(a):
        if a[k].startswith("--"):
            o[a[k][2:]] = a[k + 1]
            k += 2
        else:
            k += 1
    return o


def ease(u):
    u = max(0.0, min(1.0, u))
    return u * u * (3 - 2 * u)


def cloth_part(mask_key):
    """飞出去的那块：面巾（+ 斗笠）。直接从蒙面造型的头上取面巾色、斗笠色的方块和贴片。"""
    M = voxchars.build(mask_key)
    H = M.parts["head"]
    pal = M.pal
    keep = {pal["scarf"], pal["scarf_hi"]}
    if "hat" in pal:
        keep |= {pal["hat"], pal["hat_d"]}
    P = VK.VPart("cloth", H.pivot)
    for k, c in H.vox.items():
        if c in keep:
            P.vox[k] = c
    for k, c in H.paint.items():
        if k[:3] in P.vox:
            P.paint[k] = c
    P.slabs = [sl for sl in H.slabs if sl[6] in keep]
    return P, M


def build(o):
    os.environ["FIGHT_REPLAY"] = o["replay"]
    m = source.load("replay", o["replay"])
    SL.clear_scene()
    coll = bpy.context.scene.collection
    STG = SK.module_for(m.stage)
    stage = STG.build(m.stage, coll)
    Fm = RG.Fighter(o["mask"], coll, "MASK")
    Fr = RG.Fighter(o["real"], coll, "REAL")
    SK.char_lights(coll, Fm.objs_all() + Fr.objs_all(), stage)
    cp, _ = cloth_part(o["mask"])
    cloth = RG.build_part(cp, coll, "CLOTH")
    cloth.rotation_mode = 'XYZ'
    puffs = []
    for k in range(18):
        sp = VK.VPart("puff", (0.5, 0.5, 0.5), outline=False)
        sp.box(0, 1, 0, 1, 0, 1, "#F4F0EA")
        ob = RG.build_part(sp, coll, "PUFF%d" % k, ghost=True)
        puffs.append(ob)
    cd = bpy.data.cameras.new("cam")
    cd.lens = 50
    cd.sensor_width = 36
    cd.clip_start = 0.2
    cd.clip_end = 600
    cd.dof.use_dof = True
    cd.dof.aperture_fstop = 1.4
    cam = bpy.data.objects.new("cam", cd)
    coll.objects.link(cam)
    bpy.context.scene.camera = cam
    x0 = min((p[0] for p in m.stage.get("platforms", [])), default=0.0)
    return dict(m=m, stage=stage, Fm=Fm, Fr=Fr, cloth=cloth, puffs=puffs, cam=cam, x=0.0)


def pose_mask(f):
    """蒙面：站定（3/4 侧身、两手抱胸）→ 抬近手到脸前抓住面巾。"""
    base = moves.P(moves.ST2, yaw=62, an=(70, -32, 0.8), af=(76, -30, 0.8), head=(4, 0, 0), face="open", ln=(8, 4, 1.0),
                   lf=(-8, 4, 1.0), bend=0, lean=0)
    grab = moves.P(base, an=(128, 16, 0.72), head=(12, 0, 0), face="tight", tw=24)          # 近手抬到脸前抓住面巾
    p = moves.lerp(base, grab, ease((f - 44) / 12.0))
    if f < 44:
        p = moves._breath(base, f, 0.4)
    p["act"] = "idle"
    return p


def pose_real(f):
    """真身：手还在脸前（刚扯完）→ 放下、一甩头发 → 笑着看镜头。"""
    yank = moves.P(moves.ST2, yaw=62, an=(160, 30, 1.1), af=(76, -30, 0.8), head=(-10, 0, 0), face="tight", hb=0.9, tw=18,
                   ln=(8, 4, 1.0), lf=(-8, 4, 1.0), bend=-4, lean=0)
    open_ = moves.P(moves.ST2, yaw=70, an=(30, 22, 1.0), af=(20, 18, 1.0), head=(-4, 0, 4), face="open", hb=0.3,
                    ln=(8, 4, 1.0), lf=(-8, 4, 1.0), bend=0, lean=0)
    happy = moves.P(open_, face="happy", head=(-6, 0, -4), an=(40, 26, 1.0))
    k = [(PULL, yank, "io"), (PULL + 10, moves.P(yank, an=(120, 34, 1.0)), "io"), (PULL + 24, open_, "io"),
         (PULL + 44, open_, "io"), (PULL + 54, happy, "io")]
    p = moves.keyed(k, f)
    if f > PULL + 54:
        p = moves._breath(p, f - PULL - 54, 0.6)
    p = dict(p)
    p["act"] = "idle"
    return p


def apply(S, f):
    m, Fm, Fr = S["m"], S["Fm"], S["Fr"]
    x = S["x"]
    st = dict(x=x, z=0.0, face=1, act="idle", t=float(f), dur=12, vx=0.0, vz=0.0, vis=True, turn=None, y=0.0)
    if f < PULL:
        Fm.apply(pose_mask(f), st)
        Fr.set_visible(False)
        Fm.set_blob(x, 0.0, 0.0)
        if Fr.blob is not None:
            Fr.blob.hide_render = True
    else:
        Fm.set_visible(False)
        if Fm.blob is not None:
            Fm.blob.hide_render = True
        Fr.apply(pose_real(f), st)
        Fr.set_blob(x, 0.0, 0.0)
    # 飞出去的面巾 / 斗笠：扯下以前跟着头（藏在蒙面造型里，不显示）；扯下以后往近手那边甩出去、转着落下
    cl = S["cloth"]
    h = Fm.height
    if f < PULL:
        cl.hide_render = True
    else:
        cl.hide_render = False
        q = f - PULL
        cl.location = (x + 0.05 + 0.055 * q, -0.25 - 0.012 * q, h * 0.62 + 0.06 * q - 0.0022 * q * q)
        cl.rotation_euler = (0.05 * q, -0.11 * q, 0.6 + 0.02 * q)
        sc = Fm.s
        cl.scale = (sc, sc, sc)
        cl.hide_render = q > 70
    # 烟：扯下那一刻在脸前炸开一团，往外散、变淡
    for k, ob in enumerate(S["puffs"]):
        q = f - PULL + 2
        if q < 0 or q > 26:
            ob.hide_render = True
            continue
        ob.hide_render = False
        a = (k * 2.399) % (2 * math.pi)
        r = 0.08 + 0.04 * q * (0.6 + 0.4 * ((k * 7) % 5) / 4.0)
        ob.location = (x + 0.15 + math.cos(a) * r, -0.35 - 0.1 * math.sin(a * 1.7), h * 0.62 + math.sin(a) * r * 0.8 + 0.006 * q)
        s = 0.16 + 0.03 * q
        ob.scale = (s, s, s)
        ob.rotation_euler = (0.3 * k + 0.1 * q, 0.2 * k, 0.15 * q)
        ob.color = (1.0, 0.98, 0.95, max(0.0, 0.95 * (1 - q / 26.0) ** 0.7))
    # 镜头：半身近景，慢慢推；扯下那一下往后一弹
    h = max(Fm.height, Fr.height)
    W = 3.6 - 0.45 * ease(f / 56.0)
    if f >= PULL:
        W += 0.25 * math.exp(-(f - PULL) / 6.0) - 0.15 * ease((f - PULL - 30) / 60.0)
    D = W / (2 * math.tan(math.atan(18.0 / 50.0)))
    cz = h * 0.6
    cam = S["cam"]
    cam.location = (x + 0.12, -D, cz + D * math.tan(math.radians(3)))
    cam.rotation_euler = (Vector((x + 0.12, 0.0, cz)) - Vector(cam.location)).to_track_quat('-Z', 'Y').to_euler()
    cam.data.dof.focus_distance = D
    S["stage"]["update"](f / 30.0)


def main():
    o = parse()
    t0 = os.times()
    S = build(o)
    import render13
    render13.setup_render(int(o["samples"]), int(o["pct"]), png=True)
    sc = bpy.context.scene
    sc.render.threads = 8
    out = o["out"]
    os.makedirs(out, exist_ok=True)
    if o["shots"]:
        for f in [int(v) for v in o["shots"].split(",")]:
            apply(S, f)
            sc.render.filepath = os.path.join(out, "s%05d.png" % f)
            bpy.ops.render.render(write_still=True)
        return
    a, b = 0, N
    if o["frames"]:
        a, b = [int(v) for v in o["frames"].split(":")]

    def pre(scene, *args):
        apply(S, min(max(scene.frame_current, 0), N - 1))

    bpy.app.handlers.frame_change_pre.append(pre)
    sc.frame_start, sc.frame_end = a, b - 1
    sc.render.use_overwrite = False
    sc.render.use_placeholder = False
    sc.render.filepath = os.path.join(out, "#####")
    bpy.ops.render.render(animation=True)


if __name__ == "__main__":
    main()
