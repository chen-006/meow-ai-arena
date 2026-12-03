# -*- coding: utf-8 -*-
r"""纯享版：按"对阵组合分层、局内随机抽"选局 → 每局一条 job → 逐局出片（make_s，续渲）→ 对阵卡 → 拼成一条。
系列规矩（series-conventions"纯享版"，用户 11-19）：不挑局、不按事件 / 比分加分；按对阵组合分层（尽量每个组合都有），
组合内随机抽，种子固定可复现。

python pure_cut.py --src 回放目录 [--glob "*.txt"] [--per 1] [--max 0] [--seed 20261201] --out 纯享版.mp4
                   [--cast cast.json] [--plan] [--sps 12] [--replay none|last] [--preset dusk] [--samples 10] [--pct 75]
  --plan        只打印选局和预计时长（不渲染）
  --per N       每个对阵组合抽 N 局；--max M：总局数上限（组合轮流取，直到 M）
  --replay      none = 进球只有庆祝没有慢放（默认，纯享版节奏）；all = 每个进球都加慢放
  --cast        回放 PLAYER 名字 → {"key","label","team"}，正式比赛按提交名单写
选局清单写在 <out 同名>_选局.json（每局：文件、组合、种子、最终比分）。中断后原样再跑：出好的局跳过。"""
import argparse
import glob
import json
import os
import random
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import make_s   # noqa: E402
import sjob     # noqa: E402
import smatch   # noqa: E402
from compose_s import font, avatar, rgb, NAVY   # noqa: E402
from PIL import Image, ImageDraw, ImageFilter   # noqa: E402


def matchup(m):
    """对阵组合 = 两队（队内名字排序、两队再排序：换边、换座位都算同一个组合）。"""
    teams = []
    for t in (0, 1):
        a, b = m.labels[2 * t], m.labels[2 * t + 1]
        nm = m.team_names[t]
        if a != b and " × " in nm and not nm.startswith("第 8 集"):
            nm = " × ".join(sorted((a, b)))
        teams.append(nm)
    return " vs ".join(sorted(teams))


def choose(files, per, mx, seed, cast):
    groups = {}
    meta = {}
    for f in files:
        try:
            m = smatch.Match.header(f, cast=cast)
        except Exception as e:
            print("跳过（读不了）", f, e)
            continue
        k = matchup(m)
        groups.setdefault(k, []).append(f)
        meta[f] = dict(file=f, matchup=k, score="%d:%d" % tuple(m.final), teams=m.team_names, seed=m.seed)
    rng = random.Random(seed)
    keys = sorted(groups)
    for k in keys:
        groups[k].sort()
        rng.shuffle(groups[k])
    picks = []
    for r in range(per):
        for k in keys:
            if r < len(groups[k]):
                picks.append(meta[groups[k][r]])
    if mx and len(picks) > mx:
        # 超过上限：组合也随机排一遍再截，保证"尽量每个组合都有"
        rng.shuffle(picks)
        picks = picks[:mx]
    rng.shuffle(picks)
    return picks, groups


def card(path, m, idx, total, tc):
    W, H = 1920, 1080
    im = Image.new("RGBA", (W, H), (12, 16, 30, 255))
    d = ImageDraw.Draw(im)
    for side in (0, 1):
        col = tc[side]
        glow = Image.new("RGBA", (W, H), (0, 0, 0, 0))
        cx = W * (0.27 if side == 0 else 0.73)
        ImageDraw.Draw(glow).ellipse((cx - 330, H / 2 - 330, cx + 330, H / 2 + 330), fill=col + (70,))
        im.alpha_composite(glow.filter(ImageFilter.GaussianBlur(90)))
        d = ImageDraw.Draw(im)
        keys = [m.keys[2 * side], m.keys[2 * side + 1]]
        if keys[0] == keys[1]:
            keys = keys[:1]
        for j, k in enumerate(keys):
            a = avatar(k, 200)
            x = int(cx - (len(keys) * 210) / 2 + j * 210 + 5)
            im.alpha_composite(a, (x, int(H / 2 - 170)))
        d = ImageDraw.Draw(im)
        d.text((cx, H / 2 + 110), m.team_names[side], font=font(44, "Black"), fill=(245, 247, 252), anchor="mm")
        d.rounded_rectangle((cx - 120, H / 2 + 160, cx + 120, H / 2 + 172), 6, fill=col + (255,))
    d.text((W / 2, H / 2 - 40), "VS", font=font(110, "Black"), fill=(255, 206, 72), anchor="mm", stroke_width=6, stroke_fill=(60, 30, 8))
    d.text((W / 2, 110), "纯享版 · 第 %d / %d 局" % (idx, total), font=font(40, "Bold"), fill=(200, 210, 230), anchor="mm")
    d.text((W / 2, H - 90), "随机种子 %s" % m.seed, font=font(26, "Medium"), fill=(130, 140, 165), anchor="mm")
    im.convert("RGB").save(path, quality=93)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", required=True)
    ap.add_argument("--glob", default="*.txt")
    ap.add_argument("--per", type=int, default=1)
    ap.add_argument("--max", type=int, default=0)
    ap.add_argument("--seed", type=int, default=20261201)
    ap.add_argument("--out", required=True)
    ap.add_argument("--cast", default=None)
    ap.add_argument("--plan", action="store_true")
    ap.add_argument("--sps", type=float, default=12.0)
    ap.add_argument("--replay", default="none")
    ap.add_argument("--preset", default="dusk")
    ap.add_argument("--samples", default="10")
    ap.add_argument("--pct", default="75")
    ap.add_argument("--procs", default="2")
    ap.add_argument("--threads", default="4")
    a = ap.parse_args()
    cast = json.load(open(a.cast, encoding="utf-8")) if a.cast else None
    files = sorted(glob.glob(os.path.join(a.src, a.glob)))
    picks, groups = choose(files, a.per, a.max, a.seed, cast)
    base = os.path.splitext(a.out)[0]
    work = base + "_工作"
    os.makedirs(work, exist_ok=True)
    json.dump(dict(seed=a.seed, per=a.per, max=a.max, groups={k: len(v) for k, v in groups.items()}, picks=picks),
              open(base + "_选局.json", "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    est = 0.0
    for p in picks:
        m = smatch.Match.header(p["file"], cast=cast)
        est += 1200 / a.sps + sum(m.final) * 2.2 + 4
    print("组合 %d 个，抽 %d 局，预计成片 %.1f 分钟" % (len(groups), len(picks), est / 60))
    for i, p in enumerate(picks):
        print("%2d  %-40s  %s  %s" % (i + 1, p["matchup"], p["score"], os.path.basename(p["file"])))
    if a.plan:
        return
    tc = [rgb(c) for c in sjob.DEFAULT_COLORS]
    parts = []
    for i, p in enumerate(picks):
        gdir = os.path.join(work, "g%02d" % (i + 1))
        os.makedirs(gdir, exist_ok=True)
        mp4 = os.path.join(gdir, "game.mp4")
        job = dict(replay=p["file"], cast=cast, preset=a.preset, tag="纯享版 · %s" % p["matchup"],
                   opts=dict(sps=a.sps, replay=(a.replay == "all"), goal_limit=None, celeb=1.8, kick_hold=0.4, lead_in=0.6, tail=2.2))
        jp = os.path.join(gdir, "job.json")
        sjob.save(job, jp)
        if not os.path.exists(mp4):
            ok = make_s.run(dict(job=jp, out=mp4, work=os.path.join(gdir, "work"), samples=a.samples, pct=a.pct, procs=a.procs,
                                 threads=a.threads, frames=None, audio="1"))
            if not ok:
                print("第 %d 局没出完，停下（原样重跑会接着渲）" % (i + 1))
                return
        cj = os.path.join(gdir, "card.jpg")
        m = smatch.Match(p["file"], cast=cast)
        card(cj, m, i + 1, len(picks), tc)
        cm = os.path.join(gdir, "card.mp4")
        if not os.path.exists(cm):
            subprocess.run([make_s.FFMPEG, "-y", "-loglevel", "error", "-loop", "1", "-i", cj, "-f", "lavfi", "-i",
                            "anullsrc=r=48000:cl=mono", "-t", "3", "-vf", "scale=1440:810,fade=in:0:8,fade=out:st=2.7:d=0.3", "-r", "30",
                            "-c:v", "libx264", "-crf", "18", "-pix_fmt", "yuv420p", "-c:a", "aac", "-shortest", cm], check=True)
        parts += [cm, mp4]
    lst = os.path.join(work, "concat.txt")
    with open(lst, "w", encoding="utf-8") as f:
        for p in parts:
            f.write("file '%s'\n" % p.replace("\\", "/"))
    r = subprocess.run([make_s.FFMPEG, "-y", "-loglevel", "error", "-f", "concat", "-safe", "0", "-i", lst, "-vf", "scale=1920:1080",
                        "-c:v", "libx264", "-crf", "19", "-preset", "medium", "-pix_fmt", "yuv420p", "-c:a", "aac", "-ar", "48000",
                        "-movflags", "+faststart", a.out], capture_output=True, text=True)
    print("拼接", r.returncode, r.stderr[-300:])
    with open(base + "_DONE.txt", "w", encoding="utf-8") as f:
        f.write("完成 %s\n%s\n%d 局\n" % (time.strftime("%m-%d %H:%M"), a.out, len(picks)))


if __name__ == "__main__":
    main()
