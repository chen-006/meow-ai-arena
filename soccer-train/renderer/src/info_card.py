# -*- coding: utf-8 -*-
r"""训练过程信息卡（PIL，1920 × 1080）：左边体素小人（素材\体素立绘\<key>_cheer.png）+ 名字，右边一张"训练档案"：
方法、网络、训练量、提交大小、成绩，最下面一条小学习曲线（读 eval_run.py 的 summary.csv）。
python info_card.py config.json 输出.png [--anim 1 --mp4 输出.mp4]（--anim：各行依次滑入，约 3 秒 + 停 2 秒）
config.json：{"key": "kimi", "name": "Kimi", "subtitle": "...", "badge": "示意"(可空),
  "rows": [["方法", "PPO 强化学习", "自我对弈 + 历史快照对手池"], ...],
  "curve": {"csv": "...summary.csv", "opp": "baseline", "label": "对基准 bot 得分率"}, "result": "60%"}"""
import csv
import json
import math
import os
import shutil
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from compose_s import font, rgb, mixc   # noqa: E402
from curve_chart import CHART_COL       # noqa: E402

ROOT = os.path.dirname(HERE)
BG = (14, 19, 34)
PANEL = (24, 32, 56)
INK = (238, 242, 250)
SUB = (150, 160, 184)
FFMPEG = os.environ.get("SOCCER_FFMPEG") or shutil.which("ffmpeg") or "ffmpeg"


def portrait(key, pose="cheer"):
    p = os.path.join(os.environ.get("SOCCER_ROOT", ROOT), "素材", "体素立绘", "%s_%s.png" % (key, pose))
    im = Image.open(p).convert("RGBA")
    return im.crop(im.split()[3].getbbox())


def base_bg(W, H, col):
    im = Image.new("RGBA", (W, H), BG + (255,))
    d = ImageDraw.Draw(im)
    # 淡淡的球场线：中线、中圈
    lc = (30, 40, 66, 255)
    d.line((W * 0.36, 0, W * 0.36, H), fill=lc, width=4)
    d.ellipse((W * 0.36 - 260, H / 2 - 260, W * 0.36 + 260, H / 2 + 260), outline=lc, width=4)
    glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(glow).ellipse((W * 0.2 - 380, H * 0.52 - 380, W * 0.2 + 380, H * 0.52 + 380), fill=col + (90,))
    im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(120)))
    return im


def draw(cfg, prog=1.0, W=1920, H=1080):
    key = cfg["key"]
    col = rgb(CHART_COL.get(key, cfg.get("color", "#9AA6B8")))
    im = base_bg(W, H, col)
    d = ImageDraw.Draw(im)
    # 左：体素小人
    po = portrait(key)
    ph = 760
    po = po.resize((int(po.size[0] * ph / po.size[1]), ph), Image.LANCZOS)
    u0 = min(1.0, prog / 0.25)
    e0 = 1 - (1 - u0) ** 3
    px = int(W * 0.2 - po.size[0] / 2 - (1 - e0) * 120)
    py = int(H * 0.53 - ph / 2)
    if e0 < 1:
        po = po.copy()
        po.putalpha(po.split()[3].point(lambda v: int(v * e0)))
    # 脚下光环
    ring = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    ImageDraw.Draw(ring).ellipse((W * 0.2 - 230, py + ph - 50, W * 0.2 + 230, py + ph + 40), outline=col + (230,), width=10)
    im.alpha_composite(ring.filter(ImageFilter.GaussianBlur(3)))
    im.alpha_composite(po, (px, py))
    d = ImageDraw.Draw(im)
    d.text((W * 0.2, 96), cfg["name"], font=font(76, "Black"), fill=INK, anchor="mm")
    d.text((W * 0.2, 160), cfg.get("subtitle", "训练出来的 AI"), font=font(28, "Medium"), fill=SUB, anchor="mm")
    # 右：训练档案
    x0, y0, x1 = 760, 80, 1840
    d.rounded_rectangle((x0, y0, x1, H - 80), 30, fill=PANEL + (240,))
    d.rounded_rectangle((x0, y0, x0 + 14, H - 80), 7, fill=col + (255,))
    d.text((x0 + 56, y0 + 62), "训练档案", font=font(46, "Black"), fill=INK, anchor="lm")
    if cfg.get("badge"):
        tw = d.textlength(cfg["badge"], font=font(24, "Bold"))
        d.rounded_rectangle((x1 - 50 - tw - 30, y0 + 40, x1 - 50, y0 + 84), 22, fill=(255, 190, 60, 255))
        d.text((x1 - 50 - tw / 2 - 15, y0 + 62), cfg["badge"], font=font(24, "Bold"), fill=(40, 26, 6), anchor="mm")
    rows = cfg["rows"]
    rh = 96
    for i, r in enumerate(rows):
        u = max(0.0, min(1.0, (prog - 0.15 - i * 0.09) / 0.2))
        if u <= 0:
            continue
        e = 1 - (1 - u) ** 3
        y = y0 + 150 + i * rh
        lay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        dl = ImageDraw.Draw(lay)
        dx = (1 - e) * 80
        dl.rounded_rectangle((x0 + 50 + dx, y, x0 + 190 + dx, y + 52), 14, fill=mixc(PANEL, col, 0.35) + (255,))
        dl.text((x0 + 120 + dx, y + 26), r[0], font=font(26, "Bold"), fill=(255, 255, 255), anchor="mm")
        dl.text((x0 + 220 + dx, y + 14), r[1], font=font(34, "Black"), fill=INK, anchor="lm")
        if len(r) > 2 and r[2]:
            dl.text((x0 + 220 + dx, y + 56), r[2], font=font(22, "Medium"), fill=SUB, anchor="lm")
        if e < 1:
            lay.putalpha(lay.split()[3].point(lambda v: int(v * e)))
        im.alpha_composite(lay)
    # 小学习曲线
    cv = cfg.get("curve")
    if cv and prog > 0.55:
        u = min(1.0, (prog - 0.55) / 0.4)
        pts = []
        with open(cv["csv"], encoding="utf-8-sig") as f:
            for r in csv.DictReader(f):
                if r["opp"] == cv.get("opp", "baseline") and r["minute"]:
                    pts.append((float(r["minute"]), float(r[cv.get("metric", "score_rate")])))
        pts.sort()
        gx0, gx1 = x0 + 56, x1 - 300
        gy1 = H - 120
        gy0 = gy1 - 150
        d = ImageDraw.Draw(im)
        d.text((gx0, gy0 - 22), cv.get("label", "学习曲线"), font=font(22, "Bold"), fill=SUB, anchor="lm")
        d.line((gx0, gy1, gx1, gy1), fill=(60, 70, 98), width=2)
        T = pts[-1][0] or 1
        tn = T * u
        xy = []
        for (t, v) in pts:
            if t > tn:
                break
            xy.append((gx0 + (gx1 - gx0) * t / T, gy1 - (gy1 - gy0) * v))
        if len(xy) > 1:
            d.line(xy, fill=col + (255,), width=5, joint="curve")
            x, y = xy[-1]
            d.ellipse((x - 9, y - 9, x + 9, y + 9), fill=(255, 255, 255), outline=col, width=4)
        d.text((gx1, gy1 + 22), "%d 分钟" % T, font=font(20, "Medium"), fill=SUB, anchor="rm")
        d.text((gx0, gy1 + 22), "0", font=font(20, "Medium"), fill=SUB, anchor="lm")
        if cfg.get("result"):
            d.text((x1 - 150, gy0 + 40), cfg["result"], font=font(84, "Black"), fill=mixc(col, (255, 255, 255), 0.3), anchor="mm")
            d.text((x1 - 150, gy0 + 112), cfg.get("result_label", "最终得分率"), font=font(22, "Bold"), fill=SUB, anchor="mm")
    return im.convert("RGB")


def main():
    a = sys.argv[1:]
    cfg = json.load(open(a[0], encoding="utf-8"))
    out = a[1]
    opt = {a[k].lstrip("-"): a[k + 1] for k in range(2, len(a) - 1, 2)}
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    draw(cfg).save(out, quality=95)
    if opt.get("anim"):
        mp4 = opt.get("mp4", os.path.splitext(out)[0] + ".mp4")
        p = subprocess.Popen([FFMPEG, "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "1920x1080", "-r", "30",
                              "-i", "-", "-c:v", "libx264", "-crf", "18", "-pix_fmt", "yuv420p", mp4], stdin=subprocess.PIPE)
        n = 90
        for i in range(n + 60):
            p.stdin.write(draw(cfg, prog=min(1.0, i / n)).tobytes())
        p.stdin.close()
        p.wait()
        print("MP4", mp4)
    print("PNG", out)


if __name__ == "__main__":
    main()
