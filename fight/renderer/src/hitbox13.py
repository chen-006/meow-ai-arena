# -*- coding: utf-8 -*-
r"""判定框（第三轮）：读引擎的 招式数据.json，按回放每一步算出每人的受击框 / 攻击框 / 物件判定框，并把它们叠到画面上。

纯 Python（叠图用 PIL）；Blender 里只负责把框的四个角投影到画面（render13.py --hitbox 1 → 每帧一个 fNNNNN.hb.json）。

  python hitbox13.py overlay <帧目录> <输出目录> [帧号,...]     把 fNNNNN.png + fNNNNN.hb.json 叠成半透明框
  python hitbox13.py audit <回放.txt> [...]                    核对：引擎每个近身 HIT / BLOCK，那一步画面坐标里攻击框和对方受击框相交

颜色：攻击框红、身体（受击）框蓝、无敌时身体框变灰白、投的抓取范围黄、物件（气功波、光束、链头、地裂、爆炸）橙、生效的地雷触发区紫。
框画在"画面坐标"里：身体框跟着画出来的人（含贴身分开的偏移，最多各让 0.175 米），这样框和小人对得上；
audit 会确认这个偏移没有改变任何一次命中的相交关系。
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
def _find_data():
    """开源版：招式数据在 fight/engine/。出片链会把 src 拷到 work 里跑，所以先看 FIGHT_ROOT。"""
    root = os.environ.get("FIGHT_ROOT") or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    return os.path.join(os.path.dirname(root), "engine", "招式数据.json")


DATA = os.environ.get("FIGHT_MOVEDATA") or _find_data()

COL = dict(body=(64, 140, 255), inv=(235, 235, 235), atk=(255, 48, 48), grab=(255, 196, 0), obj=(255, 120, 20),
           mine=(214, 80, 255))
ST_MV = {2: "L1", 3: "L2", 4: "L3", 5: "HEAVY", 6: "UPPER", 7: "AIRL", 8: "AIRH", 9: "SLAM"}
_D = None


def data():
    global _D
    if _D is None:
        with open(DATA, encoding="utf-8") as fh:
            _D = json.load(fh)
    return _D


def mv(name):
    return data()["moves"][name]


def _in(f, fr):
    if not fr:
        return False
    a, b = fr[0], fr[1]
    return f >= a and (b is None or f <= b)


def fighter_boxes(a, drawn=True):
    """一个人这一步的框：[(种类, x0, x1, z0, z1, 标签)]，米，画面坐标（x 场地中心 = 0）。a = FState。"""
    D = data()
    out = []
    if not a.vis or not a.alive or a.st == 27:
        return out
    x = a.x if drawn else a.ex
    z = a.z
    hw, bh = D["body"]["half_w"] / 1000.0, D["body"]["body_h"] / 1000.0
    out.append(("inv" if a.inv else "body", x - hw, x + hw, z, z + bh, ""))
    fc = a.face
    f = a.f

    def rel(b, kind, lab):
        x0, x1 = b["x0"] / 1000.0, b["x1"] / 1000.0
        xa, xb = x + fc * x0, x + fc * x1
        out.append((kind, min(xa, xb), max(xa, xb), z + b["y0"] / 1000.0, z + b["y1"] / 1000.0, lab))

    if a.st in ST_MV:
        m = mv(ST_MV[a.st])
        if _in(f, m["active_frames"]) and a.hit == 0:
            rel(m["hitboxes"][0], "atk", "%s f%d" % (m["name"], f))
    elif a.st == 11:
        m = mv("THROW")
        if f == m["active_frames"][0]:
            r = m["hitboxes"][0]["x1"] / 1000.0
            out.append(("grab", x - r, x + r, z - 0.3, z + 0.3, "THROW f%d" % f))
    elif a.st == 21 and a.sk == 3:
        m = mv("RUSH")
        if _in(f, m["dash_frames"]) and a.hit == 0:
            rel(m["hitboxes"][0], "atk", "RUSH f%d" % f)
    elif a.st == 22 and a.sk == 3 and a.sub == 1:
        rel(mv("XRUSH")["hitboxes"][0], "atk", "XRUSH f%d" % f)
    elif a.st == 22 and a.sk == 0:
        m = mv("XBLINK")
        if f == m["lock_frame"]:
            r = m["lock_range_x"] / 1000.0
            out.append(("grab", x - r, x + r, z, z + bh, "XBLINK 锁 f%d" % f))
    return out


def object_boxes(objs, st_of_owner):
    D = data()
    out = []
    for o in objs:
        k, x, z = o["kind"], o["x"], o["z"]
        if k == 1:
            h = D["objects"]["wave"]["half"] / 1000.0
            out.append(("obj", x - h, x + h, z - h, z + h, "WAVE"))
        elif k == 2:
            own = st_of_owner(o["owner"])
            y0, y1 = D["objects"]["beam"]["y0"] / 1000.0, D["objects"]["beam"]["y1"] / 1000.0
            zf = own.z if own is not None else z - (y0 + y1) / 2
            x1 = o.get("arg_x") if o.get("arg_x") is not None else x
            out.append(("obj", min(x, x1), max(x, x1), zf + y0, zf + y1, "BEAM"))
        elif k == 4:
            hb = D["objects"]["chain"]["head_box"]
            out.append(("obj", x - hb["half_x"] / 1000.0, x + hb["half_x"] / 1000.0, z + hb["y0"] / 1000.0, z + hb["y1"] / 1000.0,
                        "CHAIN"))
        elif k == 3 and o["arg"] == 1:
            tr = D["objects"]["mine"]["trigger"]
            out.append(("mine", x - tr["half_x"] / 1000.0, x + tr["half_x"] / 1000.0, z + tr["y0"] / 1000.0, z + tr["y1"] / 1000.0,
                        "MINE"))
        elif k == 5 and o["age"] <= 1:
            b = D["objects"]["erupt"]["box"]
            out.append(("obj", x - b["half_x"] / 1000.0, x + b["half_x"] / 1000.0, z + b["y0"] / 1000.0, z + b["y1"] / 1000.0,
                        "ERUPT"))
        elif k == 6 and o["arg"] == 1 and o["age"] <= 1:
            b = D["objects"]["boom"]["big_boom"]
            out.append(("obj", x - b["half_x"] / 1000.0, x + b["half_x"] / 1000.0, z + b["y0"] / 1000.0, z + b["y1"] / 1000.0,
                        "BOOM"))
    return out


def boxes_at(m, k, drawn=True):
    """第 k 步（整数）所有的框：[(种类, x0, x1, z0, z1, 标签, 座位)]。"""
    k = int(max(0, min(m.n - 1, k)))
    out = []
    for i in range(len(m.st)):
        for b in fighter_boxes(m.st[i][k], drawn):
            out.append(b + (i,))
    if m.objs and k < len(m.objs):
        for b in object_boxes(m.objs[k], lambda j: m.st[j][k] if 0 <= j < len(m.st) else None):
            out.append(b + (-1,))
    return out


# ---------------------------------------------------------------------------------------------- 叠图
def overlay(img_path, hb_path, out_path):
    from PIL import Image, ImageDraw, ImageFont
    im = Image.open(img_path).convert("RGBA")
    with open(hb_path, encoding="utf-8") as fh:
        J = json.load(fh)
    lay = Image.new("RGBA", im.size, (0, 0, 0, 0))
    dr = ImageDraw.Draw(lay)
    try:
        font = ImageFont.truetype("C:/Windows/Fonts/msyhbd.ttc", max(12, im.size[1] // 50))
    except Exception:
        font = ImageFont.load_default()
    order = {"body": 0, "inv": 0, "mine": 1, "obj": 2, "grab": 3, "atk": 4}
    for b in sorted(J["boxes"], key=lambda q: order.get(q["kind"], 0)):
        c = COL.get(b["kind"], (255, 255, 255))
        pts = [tuple(p) for p in b["pts"]]
        fa = 46 if b["kind"] in ("body", "inv") else 70
        dr.polygon(pts, fill=c + (fa,))
        dr.line(pts + [pts[0]], fill=c + (235,), width=max(2, im.size[1] // 400))
        if b.get("label"):
            x = min(p[0] for p in pts)
            y = min(p[1] for p in pts) - font.size - 2
            dr.text((x + 1, y + 1), b["label"], font=font, fill=(0, 0, 0, 200))
            dr.text((x, y), b["label"], font=font, fill=c + (255,))
    im = Image.alpha_composite(im, lay)
    dr = ImageDraw.Draw(im)
    tag = J.get("tag", "")
    if tag:
        dr.rectangle((0, 0, im.size[0], font.size + 10), fill=(0, 0, 0, 150))
        dr.text((8, 4), tag, font=font, fill=(255, 255, 255, 255))
    im.convert("RGB").save(out_path, quality=92)


def overlay_dir(src, dst, frames=None):
    os.makedirs(dst, exist_ok=True)
    done = 0
    for fn in sorted(os.listdir(src)):
        if not fn.endswith(".hb.json"):
            continue
        stem = fn[:-8]
        if frames and int(stem[1:]) not in frames:
            continue
        img = None
        for ext in (".png", ".jpg"):
            if os.path.exists(os.path.join(src, stem + ext)):
                img = os.path.join(src, stem + ext)
        if img is None:
            continue
        overlay(img, os.path.join(src, fn), os.path.join(dst, stem + ".jpg"))
        done += 1
    return done


# ---------------------------------------------------------------------------------------------- 核对
def _hit(a, b, eps=1e-6):
    return a[1] <= b[2] + eps and b[1] <= a[2] + eps and a[3] <= b[4] + eps and b[3] <= a[4] + eps


def audit(m, label=""):
    """每个近身 HIT / BLOCK 事件：那一步攻击框（画面坐标）和受击方身体框相交吗。返回 (总数, 不相交的列表)。"""
    bad, tot = [], 0
    for e in m.events:
        if e["type"] not in ("hit", "block") or e.get("mv", -1) not in (0, 1, 2, 3, 4, 5, 6, 7, 12):
            continue
        s = e["s"]
        att = m.st[e["att"]][s]
        vic = m.st[e["vic"]][s]
        if att.st not in ST_MV and not (att.st == 21 and att.sk == 3):
            continue
        tot += 1
        ab = [b for b in fighter_boxes(att, True) if b[0] == "atk"]
        D = data()
        hw, bh = D["body"]["half_w"] / 1000.0, D["body"]["body_h"] / 1000.0
        vb = ("body", vic.x - hw, vic.x + hw, vic.z, vic.z + bh, "")
        ok = any(_hit(b, vb) for b in ab)
        # 引擎坐标里本来就相交（自检：数据和引擎一致）
        ab0 = [b for b in fighter_boxes(att, False) if b[0] == "atk"]
        vb0 = ("body", vic.ex - hw, vic.ex + hw, vic.z, vic.z + bh, "")
        ok0 = any(_hit(b, vb0) for b in ab0)
        if not (ok and ok0):
            bad.append((label, s, e["type"], e.get("mv"), att.f, "画面相交" if ok else "画面不相交", "引擎相交" if ok0 else "引擎不相交",
                        round(abs(vic.x - att.x), 3), round(abs(vic.ex - att.ex), 3)))
    return tot, bad


def main():
    a = sys.argv[1:]
    if a and a[0] == "overlay":
        fr = set(int(v) for v in a[3].split(",")) if len(a) > 3 else None
        print("叠好 %d 张" % overlay_dir(a[1], a[2], fr))
    elif a and a[0] == "audit":
        sys.path.insert(0, HERE)
        import engine_replay
        T, B = 0, []
        for p in a[1:]:
            m = engine_replay.load(p)
            t, b = audit(m, os.path.basename(p))
            T += t
            B += b
        print("近身命中 / 被挡共 %d 次，对不上 %d 次" % (T, len(B)))
        for b in B[:30]:
            print("  ", b)
    else:
        print(__doc__)


if __name__ == "__main__":
    main()
