# -*- coding: utf-8 -*-
r"""学习曲线（视频版式，PIL）：横轴训练时间（分钟），纵轴对参考 bot 的得分率（胜 1、平 0.5），每位选手一条线。
  * 线用选手主色（深底上 Fable、DeepSeek 两个深色提亮一档，CHART_COL）；线尾挂头像 + 名字 + 数值（直接标注，不只靠颜色认人）
  * 第 8 集各队对同一个 bot 的得分率画成右侧虚线刻度（"追上第 8 集第几名"一眼看出来）
  * --anim 秒数：出一段"曲线从左往右长出来"的 mp4（每条线头上带一个亮点），否则只出 PNG
python curve_chart.py config.json 输出.png [--anim 6 --mp4 输出.mp4]
config.json：
  {"title": "...", "subtitle": "...", "opp": "baseline", "metric": "score_rate" | "net_per_game", "minutes": 60,
   "series": [{"key": "kimi", "label": "Kimi", "csv": "...summary.csv"}, ...],
   "refs": [{"label": "第 8 集第 1 名 Astra×Terra", "value": 1.0}, ...], "note": "左下角小字"}"""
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
from compose_s import avatar, font, rgb, mixc   # noqa: E402

CHART_COL = {"astra": "#12B886", "fable": "#D9506E", "gemini": "#E8459B", "deepseek": "#4C7DFF", "kimi": "#5DC8F8",
             "glm": "#A3ADC2", "qwen": "#8A6AF2", "doubao": "#F0504A", "terra": "#3E9468", "opus": "#FFA436", "bot": "#9AA6B8"}
BG = (14, 19, 34)
PANEL = (22, 29, 50)
INK = (236, 240, 248)
SUB = (150, 160, 182)
GRID = (52, 62, 88)
FFMPEG = os.environ.get("SOCCER_FFMPEG") or shutil.which("ffmpeg") or "ffmpeg"
SS = 2          # 超采样


def load_series(sr, opp, metric):
    pts = []
    with open(sr["csv"], encoding="utf-8-sig") as f:
        for r in csv.DictReader(f):
            if r["opp"] != opp or not r["minute"]:
                continue
            pts.append((float(r["minute"]), float(r[metric])))
    pts.sort()
    return pts


def draw(cfg, prog=1.0, W=1920, H=1080):
    s = SS
    im = Image.new("RGBA", (W * s, H * s), BG + (255,))
    d = ImageDraw.Draw(im)
    metric = cfg.get("metric", "score_rate")
    T = float(cfg.get("minutes", 60))
    # 标题
    d.text((90 * s, 70 * s), cfg.get("title", "学习曲线"), font=font(54 * s, "Black"), fill=INK, anchor="lm")
    if cfg.get("subtitle"):
        d.text((92 * s, 124 * s), cfg["subtitle"], font=font(26 * s, "Medium"), fill=SUB, anchor="lm")
    # 绘图区
    x0, x1 = 150 * s, 1300 * s
    y0, y1 = 225 * s, 950 * s
    d.rounded_rectangle((x0 - 60 * s, y0 - 62 * s, W * s - 60 * s, y1 + 80 * s), 28 * s, fill=PANEL + (255,))
    if metric == "score_rate":
        lo, hi = 0.0, 1.0
        ticks = [0, 0.25, 0.5, 0.75, 1.0]
        fmt = lambda v: "%d%%" % round(v * 100)
        ylab = "对%s的得分率（胜 1 · 平 0.5）" % cfg.get("opp_label", "参考 bot")
    else:
        lo, hi = float(cfg.get("ymin", -42)), float(cfg.get("ymax", 6))
        ticks = [v for v in range(int(math.ceil(lo / 10) * 10), int(hi) + 1, 10)]
        fmt = lambda v: "%+d" % v if v else "0"
        ylab = "对%s的场均净胜球" % cfg.get("opp_label", "参考 bot")

    def X(t):
        return x0 + (x1 - x0) * t / T

    def Y(v):
        return y1 - (y1 - y0) * (v - lo) / (hi - lo)
    for v in ticks:
        y = Y(v)
        d.line((x0, y, x1, y), fill=GRID + (255,), width=1 * s)
        d.text((x0 - 16 * s, y), fmt(v), font=font(22 * s, "Medium"), fill=SUB, anchor="rm")
    step = 10 if T <= 60 else 15 if T <= 120 else 30
    for t in range(0, int(T) + 1, step):
        x = X(t)
        d.line((x, y1, x, y1 + 8 * s), fill=SUB + (255,), width=2 * s)
        d.text((x, y1 + 26 * s), "%d" % t, font=font(22 * s, "Medium"), fill=SUB, anchor="mm")
    d.text(((x0 + x1) / 2, y1 + 58 * s), "训练时间（分钟）", font=font(24 * s, "Bold"), fill=SUB, anchor="mm")
    d.text((x0 - 40 * s, y0 - 26 * s), ylab, font=font(22 * s, "Bold"), fill=SUB, anchor="ld")
    # 第 8 集参照线（右侧）
    for rf in cfg.get("refs", []):
        y = Y(rf["value"])
        xx = x0
        while xx < x1:
            d.line((xx, y, min(x1, xx + 14 * s), y), fill=(120, 130, 160, 255), width=2 * s)
            xx += 24 * s
        d.text((x0 + 10 * s, y - 6 * s), "%s  %s" % (rf["label"], ("%d%%" % round(rf["value"] * 100)) if metric == "score_rate" else ""),
               font=font(19 * s, "Medium"), fill=(150, 158, 182), anchor="ld")
    # 曲线
    tnow = T * prog
    ends = []
    for sr in cfg["series"]:
        pts = load_series(sr, cfg.get("opp", "baseline"), metric)
        if not pts:
            continue
        col = rgb(CHART_COL.get(sr.get("key"), sr.get("color", "#FFFFFF")))
        path = []
        for (t, v) in pts:
            if t <= tnow:
                path.append((t, v))
            else:
                if path:
                    t0, v0 = path[-1]
                    w = (tnow - t0) / (t - t0)
                    path.append((tnow, v0 + (v - v0) * w))
                break
        if len(path) < 1:
            continue
        xy = [(X(t), Y(max(lo, min(hi, v)))) for t, v in path]
        if len(xy) > 1:
            d.line(xy, fill=col + (255,), width=6 * s, joint="curve")
        for (t, v) in path:
            if any(abs(t - tt) < 1e-6 for tt, _ in pts):
                x, y = X(t), Y(max(lo, min(hi, v)))
                r = 6 * s
                d.ellipse((x - r - 2 * s, y - r - 2 * s, x + r + 2 * s, y + r + 2 * s), fill=PANEL + (255,))
                d.ellipse((x - r, y - r, x + r, y + r), fill=col + (255,))
        ends.append((xy[-1], path[-1][1], sr, col))
    # 线头：亮点 + 头像 + 名字 + 数值（标签按 y 排开，不叠）
    ends.sort(key=lambda e: e[0][1])
    # 标签纵向排开：最小间距 GAP，整体夹在绘图区里（来回推几轮）
    GAP = 50 * s
    ly_all = [e[0][1] for e in ends]
    for _ in range(60):
        for k in range(1, len(ly_all)):
            if ly_all[k] - ly_all[k - 1] < GAP:
                mid = (ly_all[k] + ly_all[k - 1]) / 2
                ly_all[k - 1], ly_all[k] = mid - GAP / 2, mid + GAP / 2
        lo_b, hi_b = y0 + 10 * s, y1 + 30 * s
        if ly_all:
            if ly_all[-1] > hi_b:
                sh = ly_all[-1] - hi_b
                ly_all = [v - sh for v in ly_all]
            if ly_all[0] < lo_b:
                sh = lo_b - ly_all[0]
                ly_all = [v + sh for v in ly_all]
    for ((x, y), v, sr, col), ly in zip(ends, ly_all):
        r = 11 * s
        glow = Image.new("RGBA", im.size, (0, 0, 0, 0))
        ImageDraw.Draw(glow).ellipse((x - 3 * r, y - 3 * r, x + 3 * r, y + 3 * r), fill=col + (110,))
        im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(10 * s)))
        d = ImageDraw.Draw(im)
        d.ellipse((x - r, y - r, x + r, y + r), fill=(255, 255, 255, 255), outline=col + (255,), width=4 * s)
        if abs(ly - y) > 4 * s:
            d.line((x + r, y, x + 20 * s, ly), fill=col + (200,), width=2 * s)
        lx = x1 + 26 * s
        av = 44 * s
        im.alpha_composite(avatar(sr.get("key", "bot"), av), (int(lx), int(ly - av / 2)))
        d = ImageDraw.Draw(im)
        txt = sr["label"]
        val = ("%d%%" % round(v * 100)) if metric == "score_rate" else ("%+.1f" % v)
        d.text((lx + av + 10 * s, ly - 10 * s), txt, font=font(24 * s, "Bold"), fill=INK, anchor="lm")
        d.text((lx + av + 10 * s, ly + 15 * s), val, font=font(22 * s, "Black"), fill=mixc(col, (255, 255, 255), 0.35), anchor="lm")
    if cfg.get("note"):
        d.text((90 * s, H * s - 40 * s), cfg["note"].replace("\\", " / "), font=font(20 * s, "Medium"), fill=(120, 130, 152), anchor="lm")
    # 图例（≥ 2 条线时）：右上角一排小色块 + 名字
    if len(cfg["series"]) >= 2:
        lx, ly = 1640 * s, 205 * s
        for i, sr in enumerate(cfg["series"]):
            col = rgb(CHART_COL.get(sr.get("key"), sr.get("color", "#FFFFFF")))
            yy = ly + i * 34 * s
            d.rounded_rectangle((lx, yy - 4 * s, lx + 34 * s, yy + 4 * s), 4 * s, fill=col + (255,))
            d.text((lx + 46 * s, yy), sr["label"], font=font(20 * s, "Medium"), fill=INK, anchor="lm")
    return im.resize((W, H), Image.LANCZOS).convert("RGB")


def main():
    a = sys.argv[1:]
    cfg = json.load(open(a[0], encoding="utf-8"))
    out = a[1]
    opt = {a[k].lstrip("-"): a[k + 1] for k in range(2, len(a) - 1, 2)}
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    draw(cfg).save(out, quality=95)
    if "anim" in opt:
        sec = float(opt["anim"])
        mp4 = opt.get("mp4", os.path.splitext(out)[0] + ".mp4")
        n = int(sec * 30)
        hold = 45
        p = subprocess.Popen([FFMPEG, "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "1920x1080", "-r", "30",
                              "-i", "-", "-c:v", "libx264", "-crf", "18", "-pix_fmt", "yuv420p", mp4], stdin=subprocess.PIPE)
        for i in range(n + hold):
            u = min(1.0, i / n)
            e = 1 - (1 - u) ** 2
            p.stdin.write(draw(cfg, prog=max(0.001, e)).tobytes())
        p.stdin.close()
        p.wait()
        print("MP4", mp4)
    print("PNG", out)


if __name__ == "__main__":
    main()
