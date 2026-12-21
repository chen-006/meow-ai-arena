# -*- coding: utf-8 -*-
r"""九张场地同构图静帧 + 九宫格（12-01 第六轮）。
python src\stage_grid13.py <输出目录> [--maps bamboo,dojo,...] [--procs 2] [--pct 50] [--samples 12] [--grid 九宫格.jpg] [--shot game]
每张图同一机位（game = 游戏里一对一常见远近：中心 x=0、高 2.9 米、画面宽 15 米；wide = 宽景 30 米），两个小人站在中间对打。
渲染和拼图分开：只拼图 = --procs 0。"""
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
from paths13 import BLENDER            # 开源版：环境变量 FIGHT_BLENDER 或 PATH 里的 blender
NINE = [("bamboo", "竹林", "清晨"), ("bridge", "断桥", "竹林 · 雨后"), ("dojo", "道场", "秋日"),
        ("arena4", "演武场", "道场 · 雨夜"), ("temple4", "古寺", "道场 · 雪景"), ("rooftop", "屋顶", "雨夜"),
        ("dock", "码头", "屋顶 · 黄昏"), ("tower", "高塔", "屋顶 · 晴天云上"), ("harbor4", "港口", "月夜")]
CHARS = {"bamboo": "deepseek,qwen", "bridge": "terra,grok", "dojo": "opus,kimi", "arena4": "sonnet,glm", "temple4": "fable,mimo",
         "rooftop": "kimi,opus", "dock": "luna,deepseek", "tower": "haiku,astra", "harbor4": "gemini,doubao"}
SHOTS = {"game": "game:0,2.9,15,5", "wide": "wide:0,6.5,30,6"}


def run(maps, out, pct, samples, shot, log):
    procs = []
    for mp in maps:
        lf = open(os.path.join(out, "_%s.log" % mp), "w", encoding="utf-8")
        cmd = [BLENDER, "-b", "--factory-startup", "-t", "4", "-P", os.path.join(HERE, "scene_still13.py"), "--", "--map", mp,
               "--chars", CHARS.get(mp, "opus,kimi"), "--poses", "l2:3,-hit:2", "--px", "-1.05,1.05", "--out", out,
               "--samples", str(samples), "--pct", str(pct), "--shots", SHOTS.get(shot, shot)]
        procs.append((mp, subprocess.Popen(cmd, stdout=lf, stderr=subprocess.STDOUT)))
    for mp, p in procs:
        p.wait()
        log("%s 完成 rc=%s" % (mp, p.returncode))


def grid(out, shot, dst):
    from PIL import Image, ImageDraw, ImageFont
    w, h = 960, 540
    cv = Image.new("RGB", (w * 3 + 24, h * 3 + 24), (20, 20, 24))
    ft = ImageFont.truetype(r"C:\Windows\Fonts\NotoSansSC-VF.ttf", 30)
    d = ImageDraw.Draw(cv)
    for i, (mp, nm, look) in enumerate(NINE):
        p = os.path.join(out, "%s_%s.png" % (mp, shot))
        x, y = (i % 3) * (w + 12), (i // 3) * (h + 12)
        if os.path.exists(p):
            cv.paste(Image.open(p).convert("RGB").resize((w, h), Image.LANCZOS), (x, y))
        t = "%s · %s（%s）" % (nm, look, mp)
        tw = d.textlength(t, font=ft)
        d.rounded_rectangle((x + 10, y + 10, x + 30 + tw, y + 56), 10, fill=(0, 0, 0))
        d.text((x + 20, y + 14), t, fill=(255, 255, 255), font=ft)
    cv.save(dst, quality=90)


def main():
    a = sys.argv[1:]
    out = os.path.abspath(a[0])
    o = dict(maps=",".join(m for m, _, _ in NINE), procs="2", pct="50", samples="12", grid="", shot="game")
    for k in range(1, len(a) - 1, 2):
        o[a[k].lstrip("-")] = a[k + 1]
    os.makedirs(out, exist_ok=True)

    def log(msg):
        with open(os.path.join(out, "grid.log"), "a", encoding="utf-8") as f:
            f.write(time.strftime("%H:%M:%S ") + msg + "\n")
    maps = [m for m in o["maps"].split(",") if m]
    P = int(o["procs"])
    t0 = time.time()
    if P > 0:
        for k in range(0, len(maps), P):
            run(maps[k:k + P], out, o["pct"], o["samples"], o["shot"], log)
    log("渲染用时 %.0f 秒" % (time.time() - t0))
    if o["grid"]:
        grid(out, o["shot"], os.path.abspath(o["grid"]))
        log("九宫格 %s" % o["grid"])


if __name__ == "__main__":
    main()
