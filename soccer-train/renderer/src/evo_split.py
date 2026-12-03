# -*- coding: utf-8 -*-
r"""进化对比：同一位选手不同训练时刻的快照，打同一局（同一个随机种子、同一个对手），分屏逐帧对齐。
python evo_split.py config.json [--samples 10] [--procs 2] [--threads 4]
config.json：
  {"nn": "kimi", "title": "Kimi 的 AI：训练 0 → 15 → 30 → 60 分钟", "subtitle": "同一局：对基准 bot，种子 1988146626",
   "panels": [{"replay": "...snap_000min_vs_baseline_0比41.txt", "label": "第 0 分钟", "note": "满场乱跑"}, ...],   # 3 或 4 个
   "start": 0, "end": 240, "out": "...mp4", "work": "..."(可空), "preset": "dusk"}
布局：4 个 = 2 × 2；3 个 = 2 × 2，右下角放标题卡；2 个 = 左右并排（上下留标题）。
每格：全场固定机位（stl wide）、960 × 540；左上角"第 N 分钟"牌 + 一句话备注，右上角这格自己的比分，下沿进度。
渲染：每格一个 job，Blender 分段（--procs 个进程）；已渲好的帧跳过（续渲）。完成写 <work>\DONE.txt。"""
import json
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from PIL import Image, ImageDraw  # noqa: E402

import make_s  # noqa: E402
import sjob    # noqa: E402
from compose_s import font, avatar, rgb, mixc, NAVY  # noqa: E402


def panel_job(cfg, p):
    return dict(replay=p["replay"], nn=cfg.get("nn"), preset=cfg.get("preset", "dusk"), hud=False, names_on=False,
                roster=p.get("roster"), team_names=p.get("team_names"),
                opts=dict(cam="wide", sync=True, replay=False, celeb=0, kick_hold=0, lead_in=0, tail=0,
                          start=cfg.get("start", 0), end=cfg.get("end", 240), sps=cfg.get("sps", 12.0)))


def render_panels(cfg, work, o, log):
    jobs = []
    for k, p in enumerate(cfg["panels"]):
        # 每格的帧按"回放文件 + 起止步"存在公共目录里：换布局（四格 / 三格）重用已渲好的帧
        d = os.path.join(ROOT, "_work", "evo_panels", "%s_%d-%d" % (os.path.splitext(os.path.basename(p["replay"]))[0],
                                                                     cfg.get("start", 0), cfg.get("end", 240)))
        os.makedirs(os.path.join(d, "frames"), exist_ok=True)
        jp = os.path.join(d, "job.json")
        sjob.save(panel_job(cfg, p), jp)
        jobs.append((jp, os.path.join(d, "frames")))
    snap = os.path.join(work, "chain_src")
    if os.path.exists(snap):
        shutil.rmtree(snap)
    shutil.copytree(HERE, snap, ignore=shutil.ignore_patterns("__pycache__", "*.bak*"))
    env = dict(os.environ, SOCCER_THREADS=str(o["threads"]), SOCCER_ROOT=ROOT)
    t0 = time.time()
    n = None
    for jp, fd in jobs:
        m, tl = sjob.build(sjob.load(jp))
        n = tl.n if n is None else min(n, tl.n)
        P = int(o["procs"])
        cuts = [int(tl.n * k / P) for k in range(P)] + [tl.n]
        procs = []
        for k in range(P):
            lf = open(os.path.join(os.path.dirname(fd), "blender_%d.log" % k), "w", encoding="utf-8")
            cmd = [make_s.BLENDER, "-b", "--factory-startup", "-P", os.path.join(snap, "render_s.py"), "--", "--job", jp, "--out", fd,
                   "--frames", "%d:%d" % (cuts[k], cuts[k + 1]), "--samples", str(o["samples"]), "--pct", "50"]
            procs.append(subprocess.Popen(cmd, stdout=lf, stderr=subprocess.STDOUT, env=env))
        for p in procs:
            p.wait()
        log("格 %s 渲染完：%d 帧，累计 %.0f 秒" % (os.path.basename(os.path.dirname(fd)), tl.n, time.time() - t0))
    return jobs, n, time.time() - t0


def compose(cfg, jobs, n, out_dir, log):
    os.makedirs(out_dir, exist_ok=True)
    built = [sjob.build(sjob.load(jp)) for jp, _ in jobs]
    W, H = 1920, 1080
    k = len(jobs)
    if k == 2:
        cells = [(0, 270), (960, 270)]
    else:
        cells = [(0, 0), (960, 0), (0, 540), (960, 540)]
    tc = [rgb(c) for c in sjob.DEFAULT_COLORS]
    nn = cfg.get("nn")
    for i in range(n):
        dst = os.path.join(out_dir, "%05d.jpg" % i)
        if os.path.exists(dst):
            continue
        cv = Image.new("RGBA", (W, H), (12, 16, 28, 255))
        for c, ((jp, fd), (m, tl), p) in enumerate(zip(jobs, built, cfg["panels"])):
            im = Image.open(os.path.join(fd, "%05d.jpg" % i)).convert("RGBA")
            x, y = cells[c]
            cv.alpha_composite(im, (x, y))
            d = ImageDraw.Draw(cv)
            f = tl.frames[i]
            # 左上：第 N 分钟
            lab = p["label"]
            ft = font(34, "Black")
            tw = d.textlength(lab, font=ft)
            d.rounded_rectangle((x + 18, y + 16, x + 46 + tw, y + 68), 16, fill=NAVY + (230,))
            d.text((x + 32, y + 42), lab, font=ft, fill=(255, 255, 255), anchor="lm")
            if p.get("note"):
                d.text((x + 24, y + 92), p["note"], font=font(24, "Bold"), fill=(255, 255, 255), anchor="lm", stroke_width=4,
                       stroke_fill=(10, 14, 24))
            # 右上：这一格的比分（左蓝 = 训练出的 AI，右红 = 对手）
            a, b = f["score"]
            sx = x + 960 - 20
            ft2 = font(36, "Black")
            txt = "%d : %d" % (a, b)
            tw2 = d.textlength(txt, font=ft2)
            box = (sx - tw2 - 90, y + 16, sx, y + 68)
            d.rounded_rectangle(box, 16, fill=(250, 250, 252, 240))
            d.rounded_rectangle((box[0] + 10, y + 28, box[0] + 22, y + 56), 5, fill=tc[0] + (255,))
            d.rounded_rectangle((sx - 22, y + 28, sx - 10, y + 56), 5, fill=tc[1] + (255,))
            d.text(((box[0] + sx) / 2, y + 42), txt, font=ft2, fill=(24, 28, 40), anchor="mm")
        # 格子之间的分隔线
        d = ImageDraw.Draw(cv)
        if k == 2:
            d.rectangle((957, 270, 963, 810), fill=(12, 16, 28, 255))
        else:
            d.rectangle((957, 0, 963, H), fill=(12, 16, 28, 255))
            d.rectangle((0, 537, W, 543), fill=(12, 16, 28, 255))
        # 标题区（3 格时在右下格；2 格时在上沿）
        m0, tl0 = built[0]
        step = tl0.frames[i]["gt"]
        if k == 3:
            x, y = 960, 540
            d.rectangle((x + 3, y + 3, W, H), fill=(16, 22, 40, 255))
            if nn:
                cv.alpha_composite(avatar(nn, 120), (x + 60, y + 70))
            d.text((x + 210, y + 104), cfg.get("title", ""), font=font(40, "Black"), fill=(245, 247, 252), anchor="lm")
            d.text((x + 210, y + 154), cfg.get("subtitle", ""), font=font(24, "Medium"), fill=(160, 170, 195), anchor="lm")
            for j, (lab, col) in enumerate((("蓝圈 = %s" % m0.team_names[0].split("（")[0], tc[0]), ("红圈 = %s" % m0.team_names[1], tc[1]))):
                yy = y + 250 + j * 50
                d.ellipse((x + 64, yy - 14, x + 92, yy + 14), outline=col + (255,), width=6)
                d.text((x + 110, yy), lab, font=font(26, "Bold"), fill=(230, 235, 245), anchor="lm")
            yy = y + 410
            d.rounded_rectangle((x + 60, yy, x + 900, yy + 34), 17, fill=(40, 50, 78, 255))
            fr = (step - tl0.o.start) / max(1, (tl0.o.end or m0.n) - tl0.o.start)
            d.rounded_rectangle((x + 64, yy + 4, x + 64 + 832 * max(0.0, min(1.0, fr)), yy + 30), 13, fill=(110, 140, 200, 255))
            d.text((x + 480, yy + 17), "第 %d 步" % int(step), font=font(20, "Bold"), fill=(255, 255, 255), anchor="mm")
        elif k == 2:
            d.text((W / 2, 130), cfg.get("title", ""), font=font(48, "Black"), fill=(245, 247, 252), anchor="mm")
            d.text((W / 2, 196), cfg.get("subtitle", ""), font=font(26, "Medium"), fill=(160, 170, 195), anchor="mm")
            d.text((W / 2, 880), "第 %d 步" % int(step), font=font(26, "Bold"), fill=(200, 210, 230), anchor="mm")
        else:
            lab = "第 %d 步" % int(step)
            ft = font(24, "Bold")
            tw = d.textlength(lab, font=ft)
            d.rounded_rectangle((W / 2 - tw / 2 - 20, H / 2 - 22, W / 2 + tw / 2 + 20, H / 2 + 22), 22, fill=NAVY + (240,))
            d.text((W / 2, H / 2), lab, font=ft, fill=(255, 255, 255), anchor="mm")
        cv.convert("RGB").save(dst, quality=93)
    log("合成完 %d 帧" % n)


def main():
    a = sys.argv[1:]
    cfg = json.load(open(a[0], encoding="utf-8"))
    o = dict(samples="10", procs="2", threads="4")
    for k in range(1, len(a) - 1, 2):
        o[a[k].lstrip("-")] = a[k + 1]
    work = cfg.get("work") or os.path.join(ROOT, "_work", "evo_" + os.path.splitext(os.path.basename(cfg["out"]))[0])
    os.makedirs(work, exist_ok=True)
    LOG = os.path.join(work, "chain.log")

    def log(msg):
        with open(LOG, "a", encoding="utf-8") as f:
            f.write(time.strftime("%m-%d %H:%M:%S ") + msg + "\n")
    log("开始 pid=%d" % os.getpid())
    jobs, n, tr = render_panels(cfg, work, o, log)
    comp = os.path.join(work, "comp")
    compose(cfg, jobs, n, comp, log)
    os.makedirs(os.path.dirname(os.path.abspath(cfg["out"])), exist_ok=True)
    r = subprocess.run([make_s.FFMPEG, "-y", "-loglevel", "error", "-framerate", "30", "-i", os.path.join(comp, "%05d.jpg"), "-frames:v", str(n),
                        "-c:v", "libx264", "-crf", "18", "-preset", "medium", "-pix_fmt", "yuv420p", "-movflags", "+faststart", cfg["out"]],
                       capture_output=True, text=True)
    log("ffmpeg %s %s" % (r.returncode, r.stderr[-200:]))
    picks = [int(n * q) for q in (0.05, 0.35, 0.65, 0.95)]
    sheet = os.path.splitext(cfg["out"])[0] + "_联系表.jpg"
    subprocess.run([sys.executable, os.path.join(HERE, "sheet.py"), sheet] + [os.path.join(comp, "%05d.jpg" % f) for f in picks] +
                   ["--cols", "2", "--w", "900"], capture_output=True)
    with open(os.path.join(work, "DONE.txt"), "w", encoding="utf-8") as f:
        f.write("完成 %s\n视频 %s\n帧数 %d（%.1f 秒）\n渲染 %.0f 秒（%d 格）\n" % (time.strftime("%m-%d %H:%M"), cfg["out"], n, n / 30.0, tr, len(jobs)))
    log("全部完成")


if __name__ == "__main__":
    main()
