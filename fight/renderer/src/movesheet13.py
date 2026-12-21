# -*- coding: utf-8 -*-
r"""动作总表 / 判定对齐表（第三轮）：每个招式按 招式数据.json 的帧摆出 预备 / 出招 / 判定末 / 收招，
出招那几格在"最远能打到的距离"放一个木桩对手，量拳尖 / 脚尖伸到多远，并把引擎判定框投影出来。

blender -b --factory-startup -P movesheet13.py -- <输出目录> <角色> [木桩角色] [组 atk|skill|react|all] [采样]
  → 输出目录\cells\*.png + *.hb.json + cells.json；再 python movesheet13.py compose <输出目录> 拼成
     动作总表_<组>.jpg（每招三格：预备 / 出招 / 收招）和 判定对齐_<组>.jpg（四格 + 判定框 + 拳尖读数）
"""
import json
import math
import os
import sys
from types import SimpleNamespace

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hitbox13 as HB

D = HB.data()
MV = D["moves"]


def _ph(name):
    m = MV[name]
    return (m["startup"], m["active"], m["recovery"])


def _sub(name, f):
    s, a, r = _ph(name)
    return 0 if f <= s else (1 if f <= s + a else 2)


def catalog(group):
    """[(行名, 说明, [cell])]，cell = dict(act, t, f, st, sk, sub, ph, z, vic, dur, name, col, vz)"""
    rows = []

    def eng_row(name, act, st, z=0.0, zs=None, extra_cols=None, label=None):
        s, a, r = _ph(name)
        fs = [s, s + 1, s + a, s + a + max(1, (r + 1) // 2)]
        if name == "SLAM":
            fs = [s, s + 1, s + 3, None]
        cols = ["预备", "出招", "判定末", "收招"]
        cells = []
        for k, (f, c) in enumerate(zip(fs, cols)):
            if f is None:       # 下砸落地
                cells.append(dict(act="land", t=1, f=2, st=10, sk=0, sub=0, ph=None, z=0.0, vic=False, dur=12, col="落地硬直"))
                continue
            zz = zs[k] if zs else z
            cells.append(dict(act=act, t=f - 1, f=f, st=st, sk=0, sub=0, ph=(s, a, r), z=zz, vic=k in (1, 2), dur=s + a + r,
                              col="%s f%d" % (c, f), name=name, vz=-0.1 if zz > 0 else 0.0))
        m = MV[name]
        info = label or ("%s %s  起手 %d · 判定 %s · 收招 %d · 伤害 %d" % (name, m["cn"], s, "%d-%s" % (
            m["active_frames"][0], m["active_frames"][1] if m["active_frames"][1] else "落地"), r, m["damage"]))
        rows.append((name, info, cells))

    def sk_row(name, sk, st, fs, cols, vic_cols=(), objs=None, lab=None):
        import engine_replay as ER
        s, a, r = _ph(name)
        cells = []
        for k, (f, c) in enumerate(zip(fs, cols)):
            if isinstance(f, tuple):          # (动作名, t, 状态号) 直接指定
                act, t, st2 = f
                cells.append(dict(act=act, t=t, f=t + 1, st=st2, sk=sk, sub=0, ph=None, z=0.0, vic=k in vic_cols, dur=16,
                                  col=c, name=name))
                continue
            sub = _sub(name, f)
            if name in ("XRUSH", "XCHAIN") and k >= 2:
                sub = 3
            act = ER._skill_act(st, sk, sub, f)
            if act == "tele_out" and f > 4:
                act = "hidden"
            t = f - 1
            if act == "tele_in":
                t = f - s - 1
            cells.append(dict(act=act, t=t, f=f, st=st, sk=sk, sub=sub, ph=(s, a, r), z=0.0, vic=k in vic_cols, dur=s + a + r,
                              col="%s f%d" % (c, f), name=name, obj=(objs or {}).get(k)))
        m = MV[name]
        rows.append((name, lab or "%s %s  起手 %d · 生效 %d · 收招 %d" % (name, m["cn"], s, a, r), cells))

    if group in ("atk", "all"):
        eng_row("L1", "l1", 2)
        eng_row("L2", "l2", 3)
        eng_row("L3", "l3", 4)
        eng_row("HEAVY", "heavy", 5)
        eng_row("UPPER", "launcher", 6)
        eng_row("AIRL", "air_kick", 7, z=1.0)
        eng_row("AIRH", "air_heavy", 8, z=1.0)
        eng_row("SLAM", "slam", 9, zs=[2.0, 1.4, 0.6, 0.0])
        eng_row("THROW", "throw", 11)
    if group in ("skill", "all"):
        w = MV["WAVE"]
        sk_row("WAVE", 1, 21, [7, 8, 9, 16], ["预备", "发出", "收招", "收招"],
               objs={1: ("wave", w["spawn"]["x"] / 1000.0, w["spawn"]["y"] / 1000.0), 2: ("wave", 1.08, 1.0)})
        sk_row("RUSH", 3, 21, [8, 9, 11, 22], ["预备", "冲出", "冲刺中", "收招"], vic_cols=(2,))
        sk_row("CHAIN", 4, 21, [6, 7, 10, 16], ["预备", "甩出", "伸链", "收回"])
        sk_row("MINE", 5, 21, [6, 7, 9, 13], ["预备", "放下", "收招", "收招"])
        sk_row("COUNTER", 2, 21, [2, 12, ("counter_strike", 2, 25), ("counter_strike", 7, 25)], ["预备", "架势", "反击", "反击收"],
               vic_cols=(2, 3))
        sk_row("BLINK", 0, 21, [3, 5, 6, 9], ["消失", "消失", "现身", "收招"])
        sk_row("XWAVE", 1, 22, [6, 10, 11, 24], ["蓄力", "蓄力末", "放光束", "光束中"])
        sk_row("XBLINK", 0, 22, [10, 11, 13, 15], ["蓄力末", "第一刀", "闪", "第二刀"], vic_cols=(1, 2, 3))
        sk_row("XRUSH", 3, 22, [8, 9, 12, 14], ["蓄力末", "冲出", "连斩", "连斩"], vic_cols=(2, 3))
        sk_row("XCHAIN", 4, 22, [8, 9, 14, 17], ["蓄力末", "甩出", "连打", "连打"], vic_cols=(2, 3))
        sk_row("XMINE", 5, 22, [6, 10, 11, 16], ["蓄力", "跃起", "砸地", "收招"])
    if group in ("react", "all"):
        def rr(name, info, specs, z=0.0):
            cells = []
            for (act, t, dur, c, *rest) in specs:
                zz = rest[0] if rest else z
                cells.append(dict(act=act, t=t, f=int(t) + 1, st=-1, sk=0, sub=0, ph=None, z=zz, vic=False, dur=dur, col=c,
                                  vz=(rest[1] if len(rest) > 1 else 0.0)))
            rows.append((name, info, cells))
        rr("IDLE", "待机呼吸 / 跑步", [("idle", 0, 0, "呼吸 0"), ("idle", 9, 0, "呼吸 9"), ("run", 2, 0, "跑 2"), ("run", 8, 0, "跑 8")])
        rr("JUMP", "起跳下蹲 3 帧 → 起跳 → 二段跳翻身 → 落地 3 帧",
           [("jumpsq", 2, 3, "下蹲 f3"), ("jump", 2, 0, "起跳", 0.8, 0.3), ("jump2", 4, 0, "二段跳翻身", 1.4, 0.2),
            ("land", 0, 3, "落地 f1")])
        rr("FALL", "下落 / 冲刺（8 帧，前 4 帧无敌）",
           [("fall", 0, 0, "下落", 1.0, -0.2), ("dash", 1, 8, "冲刺 f2"), ("dash", 4, 8, "冲刺 f5"), ("dash", 7, 8, "冲刺 f8")])
        rr("GUARD", "防御 / 防住硬直 / 破防晕眩（50 帧）",
           [("guard", 0, 0, "防御"), ("guard_hit", 0, 6, "防住 f1"), ("dizzy", 6, 50, "破防 f7"), ("dizzy", 20, 50, "破防 f21")])
        rr("HITL", "受击·轻（硬直 14）", [("hit", 0, 14, "f1"), ("hit", 3, 14, "f4"), ("hit", 8, 14, "f9"), ("hit", 13, 14, "f14")])
        rr("HITH", "受击·重（硬直 22）", [("hit", 0, 22, "f1"), ("hit", 4, 22, "f5"), ("hit", 12, 22, "f13"), ("hit", 21, 22, "f22")])
        rr("AIRHIT", "被打飞（浮空）→ 倒地 20 → 起身 8",
           [("launched", 2, 30, "浮空上升", 1.4, 0.3), ("knock", 6, 30, "翻滚下落", 1.0, -0.2), ("down", 1, 20, "倒地 f2"),
            ("getup", 4, 8, "起身 f5")])
        rr("THROWN", "投·摔人 24 帧（双方）",
           [("throwing", 3, 24, "抓住 f4"), ("throwing", 9, 24, "抡起 f10"), ("throwing", 16, 24, "摔出 f17"),
            ("thrown", 14, 24, "被摔 f15", 1.0)])
        rr("MISC", "替身 / 获胜", [("sub_in", 0, 6, "替身 f1"), ("sub_in", 3, 6, "替身 f4"), ("win", 4, 0, "获胜 4"),
                                 ("win", 14, 0, "获胜 14")])
    return rows


# ---------------------------------------------------------------------------------------------- Blender
def run_blender(out, key, vkey, group, samples):
    import bpy
    from mathutils import Vector
    from bpy_extras.object_utils import world_to_camera_view
    import scene_lib as SL
    import moves
    import rig
    SL.clear_scene()
    coll = bpy.context.scene.collection
    me = bpy.data.meshes.new("g")
    me.from_pydata([(-60, -8, 0), (60, -8, 0), (60, 30, 0), (-60, 30, 0)], [], [(0, 1, 2, 3)])
    mat = bpy.data.materials.new("gm")
    nb = SL.NB(mat)
    nb.output(nb.principled(nb.rgb(SL.hexc("#D9D2C3")), rough=0.9))
    me.materials.append(mat)
    g = bpy.data.objects.new("g", me)
    coll.objects.link(g)
    SL.setup_world(SL.hexc("#B8C8E8"), 0.9)
    SL.add_sun(120, 50, 3.0)
    A = rig.Fighter(key, coll, "A")
    V = rig.Fighter(vkey, coll, "V")
    # 气功波替身：一个发光球
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.3, location=(0, -0.1, 1))
    orb = bpy.context.object
    om = bpy.data.materials.new("orb")
    onb = SL.NB(om)
    em = onb.node("ShaderNodeEmission")
    em.inputs['Color'].default_value = (1.0, 0.75, 0.35, 1)
    em.inputs['Strength'].default_value = 3.0
    onb.output(em)
    orb.data.materials.append(om)
    cd = bpy.data.cameras.new("cam")
    cd.lens = 60
    cd.sensor_width = 36
    cam = bpy.data.objects.new("cam", cd)
    coll.objects.link(cam)
    sc = bpy.context.scene
    sc.camera = cam
    SL.setup_render(520, 560, samples)
    sc.render.resolution_percentage = 100
    sc.render.threads = 4
    sc.view_settings.view_transform = 'Standard'
    cdir = os.path.join(out, "cells")
    os.makedirs(cdir, exist_ok=True)
    rows = catalog(group)
    meta = []
    WC = 4.6
    for ri, (name, info, cells) in enumerate(rows):
        mrow = dict(name=name, info=info, cells=[])
        for ci, c in enumerate(cells):
            x, z, face = 0.0, c["z"], 1
            st = dict(x=x, z=z, face=face, act=c["act"], t=float(c["t"]), dur=c["dur"], vx=0.0, vz=c.get("vz", 0.0), vis=True,
                      turn=None, prev=None, ph=c["ph"], sk=c["sk"])
            p = moves.pose(st)
            surf = 0.0
            A.apply(p, st, surface_z=surf)
            A.set_blob(x, 0.0, z)
            # 木桩：站在最远能打到的地方
            reach_box = None
            fs = SimpleNamespace(vis=True, alive=True, st=c["st"], x=x, ex=x, z=z, inv=0, face=face, f=c["f"], hit=0, sk=c["sk"],
                                 sub=c["sub"])
            boxes = [b for b in HB.fighter_boxes(fs) if b[0] in ("atk", "grab")]
            vx = None
            if c["vic"]:
                if boxes and boxes[0][0] == "atk":
                    vx = boxes[0][2] + 0.35 - 0.03
                elif boxes and boxes[0][0] == "grab":
                    vx = min(boxes[0][2] - 0.03, 1.6)
                else:
                    vx = 1.05
            if vx is not None:
                vst = dict(x=vx, z=0.0, face=-1, act="guard" if False else "idle", t=4.0, dur=0, vx=0.0, vz=0.0, vis=True, turn=None,
                           prev=None, ph=None, sk=0)
                V.apply(moves.pose(vst), vst)
                V.set_blob(vx, 0.0, 0.0)
            else:
                V.set_visible(False)
                V.set_blob(0, 0, 0, vis=False)
            ob = c.get("obj")
            if ob:
                orb.hide_render = False
                orb.location = (x + face * ob[1], -0.05, z + ob[2])
            else:
                orb.hide_render = True
            # 量拳尖 / 脚尖
            ext = []
            for pt in A.hand.values():
                ext.append((face * (pt.x - x), pt.z - z, "拳"))
            for pt in A.foot.values():
                ext.append((face * (pt.x - x), pt.z - z, "脚"))
            ext.sort(key=lambda q: -q[0])
            far = ext[0] if ext else (0, 0, "")
            # 镜头
            cx = x + face * (WC / 2 - 1.05)
            cz = 1.15 + (z * 0.5 if z > 0.3 else 0.0)
            hf = 2 * math.atan(18.0 / 60.0)
            dist = WC / (2 * math.tan(hf / 2)) * 1.0
            cam.location = (cx, -dist, cz + dist * math.tan(math.radians(4)))
            cam.rotation_euler = (Vector((cx, 0, cz)) - Vector(cam.location)).to_track_quat('-Z', 'Y').to_euler()
            bpy.context.view_layer.update()
            fn = "r%02d_c%d" % (ri, ci)
            sc.render.filepath = os.path.join(cdir, fn + ".png")
            bpy.ops.render.render(write_still=True)
            Wp, Hp = sc.render.resolution_x, sc.render.resolution_y
            allb = HB.fighter_boxes(fs)
            if vx is not None:
                allb.append(("body", vx - 0.35, vx + 0.35, 0.0, 1.8, ""))
            if ob:
                h = 0.3
                allb.append(("obj", x + face * ob[1] - h, x + face * ob[1] + h, z + ob[2] - h, z + ob[2] + h, "WAVE"))
            out_b = []
            for (kind, x0, x1, z0, z1, lab) in allb:
                pts = []
                for (px, pz) in ((x0, z0), (x1, z0), (x1, z1), (x0, z1)):
                    v = world_to_camera_view(sc, cam, Vector((px, 0.0, pz)))
                    pts.append([round(v.x * Wp, 1), round((1 - v.y) * Hp, 1)])
                out_b.append(dict(kind=kind, pts=pts, label=lab))
            ab = [b for b in allb if b[0] == "atk"]
            note = ""
            if ab and c["vic"]:
                note = "%s尖 %.2f 米 / 框 %.2f" % (far[2], far[0], abs(ab[0][2] - x) if face > 0 else abs(ab[0][1] - x))
            with open(os.path.join(cdir, fn + ".hb.json"), "w", encoding="utf-8") as fh:
                json.dump(dict(boxes=out_b, tag=""), fh, ensure_ascii=False)
            mrow["cells"].append(dict(file=fn, col=c["col"], note=note, reach=round(far[0], 3), reach_z=round(far[1], 3)))
            print("CELL", name, c["col"], note, flush=True)
        meta.append(mrow)
    with open(os.path.join(out, "cells_%s.json" % group), "w", encoding="utf-8") as fh:
        json.dump(dict(key=key, rows=meta), fh, ensure_ascii=False, indent=1)


# ---------------------------------------------------------------------------------------------- 拼图
def compose(out, group):
    from PIL import Image, ImageDraw, ImageFont
    J = json.load(open(os.path.join(out, "cells_%s.json" % group), encoding="utf-8"))
    cdir = os.path.join(out, "cells")
    ft = ImageFont.truetype(r"C:\Windows\Fonts\msyhbd.ttc", 18)
    fs = ImageFont.truetype(r"C:\Windows\Fonts\msyh.ttc", 15)
    for mode in ("total", "hit"):
        cols_idx = [0, 1, 3] if mode == "total" else [0, 1, 2, 3]
        cw, ch = 300, 323
        head = 30
        rows = J["rows"]
        W = len(cols_idx) * (cw + 4) + 4
        H = len(rows) * (ch + head + 4) + 4
        cv = Image.new("RGB", (W, H), (32, 30, 36))
        d = ImageDraw.Draw(cv)
        for ri, r in enumerate(rows):
            y0 = 4 + ri * (ch + head + 4)
            d.text((8, y0 + 4), r["info"], font=ft, fill=(255, 236, 200))
            for k, ci in enumerate(cols_idx):
                if ci >= len(r["cells"]):
                    continue
                c = r["cells"][ci]
                png = os.path.join(cdir, c["file"] + ".png")
                if mode == "hit":
                    tmp = os.path.join(cdir, c["file"] + "_hb.jpg")
                    HB.overlay(png, os.path.join(cdir, c["file"] + ".hb.json"), tmp)
                    im = Image.open(tmp)
                else:
                    im = Image.open(png).convert("RGB")
                im = im.resize((cw, ch), Image.LANCZOS)
                x0 = 4 + k * (cw + 4)
                cv.paste(im, (x0, y0 + head))
                lab = c["col"] if mode == "total" else (c["col"] + ("  " + c["note"] if c["note"] else ""))
                d.rectangle((x0, y0 + head + ch - 22, x0 + cw, y0 + head + ch), fill=(0, 0, 0))
                d.text((x0 + 5, y0 + head + ch - 21), lab, font=fs, fill=(255, 255, 255))
        nm = ("动作总表_%s.jpg" if mode == "total" else "判定对齐_%s.jpg") % group
        cv.save(os.path.join(out, nm), quality=88)
        print("写好", nm)


if __name__ == "__main__":
    if "--" in sys.argv:
        a = sys.argv[sys.argv.index("--") + 1:]
        out, key = os.path.abspath(a[0]), a[1]
        vkey = a[2] if len(a) > 2 else "deepseek"
        group = a[3] if len(a) > 3 else "atk"
        samples = int(a[4]) if len(a) > 4 else 8
        run_blender(out, key, vkey, group, samples)
    elif len(sys.argv) > 2 and sys.argv[1] == "compose":
        compose(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else "atk")
