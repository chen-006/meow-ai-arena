# -*- coding: utf-8 -*-
r"""胶片条（第三轮）：把一段连续帧按人物位置裁出来排成一条，看动起来的效果。
python strip13.py <帧目录> <输出.jpg> <起帧> <止帧> [隔几帧=2] [每条几张=8] [--hb 叠判定框]
裁切框取这段帧里所有人身体框（fNNNNN.hb.json）的并集 + 边距，整条用同一个框（看得出位移）。"""
import json
import os
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)


def _img(src, f):
    for nm in ("f%05d.png" % f, "%05d.jpg" % f, "f%05d.jpg" % f):
        if os.path.exists(os.path.join(src, nm)):
            return os.path.join(src, nm)
    return None


def _hbp(src, f):
    for nm in ("f%05d.hb.json" % f, "%05d.hb.json" % f):
        if os.path.exists(os.path.join(src, nm)):
            return os.path.join(src, nm)
    return None


def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    hb = "--hb" in sys.argv
    src, out, f0, f1 = a[0], a[1], int(a[2]), int(a[3])
    step = int(a[4]) if len(a) > 4 else 2
    per = int(a[5]) if len(a) > 5 else 8
    fs = [f for f in range(f0, f1 + 1, step) if _img(src, f)]
    xs, ys = [], []
    for f in fs:
        p = _hbp(src, f)
        if p:
            for b in json.load(open(p, encoding="utf-8"))["boxes"]:
                if b["kind"] in ("body", "inv"):
                    xs += [q[0] for q in b["pts"]]
                    ys += [q[1] for q in b["pts"]]
    im0 = Image.open(_img(src, fs[0]))
    W, H = im0.size
    if xs:
        h = (max(ys) - min(ys))
        x0, x1 = min(xs) - 0.45 * h, max(xs) + 0.45 * h
        y0, y1 = min(ys) - 0.25 * h, max(ys) + 0.12 * h
    else:
        x0, y0, x1, y1 = 0, 0, W, H
    x0, y0, x1, y1 = max(0, int(x0)), max(0, int(y0)), min(W, int(x1)), min(H, int(y1))
    cw, ch = x1 - x0, y1 - y0
    sc = 300.0 / ch
    tw, th = int(cw * sc), 300
    rows = (len(fs) + per - 1) // per
    cv = Image.new("RGB", (per * (tw + 3), rows * (th + 3)), (20, 20, 24))
    ft = ImageFont.truetype(r"C:\Windows\Fonts\msyh.ttc", 14)
    if hb:
        import hitbox13
    for k, f in enumerate(fs):
        p = _img(src, f)
        if hb and _hbp(src, f):
            tmp = os.path.join(src, "_strip_tmp.jpg")
            hitbox13.overlay(p, _hbp(src, f), tmp)
            p = tmp
        im = Image.open(p).convert("RGB").crop((x0, y0, x1, y1)).resize((tw, th), Image.LANCZOS)
        X, Y = (k % per) * (tw + 3), (k // per) * (th + 3)
        cv.paste(im, (X, Y))
        d = ImageDraw.Draw(cv)
        d.rectangle((X, Y, X + 52, Y + 18), fill=(0, 0, 0))
        d.text((X + 3, Y + 1), "#%d" % f, font=ft, fill=(255, 255, 255))
    cv.save(out, quality=88)
    print("写好", out, len(fs), "张")


if __name__ == "__main__":
    main()
