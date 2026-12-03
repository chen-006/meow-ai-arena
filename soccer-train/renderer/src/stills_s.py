# -*- coding: utf-8 -*-
r"""出静帧（带信息栏）：python stills_s.py job.json 输出目录 时刻 [时刻 ...] [--samples 32] [--pct 100] [--raw]
时刻写法：数字 = 成片第几帧；s123 = 第 123 步（直播里那一帧）；goal:i = 第 i 个进球（从 0 数）庆祝近景；
replay:i = 第 i 个进球的回放中段；final = 终场。--raw：只要 3D 画面不叠信息栏。最后拼一张 联系表.jpg。"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_s  # noqa: E402
import sjob    # noqa: E402


def resolve(tl, spec):
    fr = tl.frames
    if spec.isdigit():
        return int(spec)
    if spec.startswith("s"):
        t = float(spec[1:])
        return min(range(len(fr)), key=lambda i: (fr[i]["kind"] != "live", abs(fr[i]["gt"] - t)))
    if spec.startswith("goal:") or spec.startswith("replay:"):
        kd, gi = spec.split(":")
        kd = "celeb" if kd == "goal" else "replay"
        idx = [i for i, f in enumerate(fr) if f["kind"] == kd and f.get("goal") == int(gi)]
        if not idx:
            return None
        return idx[int(len(idx) * (0.75 if kd == "celeb" else 0.5))]
    if spec == "final":
        idx = [i for i, f in enumerate(fr) if f["kind"] == "final"]
        return idx[len(idx) // 2] if idx else len(fr) - 1
    return None


def main():
    a = sys.argv[1:]
    jp, out = a[0], a[1]
    specs, o, k = [], dict(samples="32", pct="100"), 2
    raw = False
    while k < len(a):
        if a[k] == "--raw":
            raw = True
            k += 1
        elif a[k].startswith("--"):
            o[a[k][2:]] = a[k + 1]
            k += 2
        else:
            specs.append(a[k])
            k += 1
    m, tl = sjob.build(sjob.load(jp))
    shots = [resolve(tl, s) for s in specs]
    shots = [s for s in shots if s is not None]
    os.makedirs(out, exist_ok=True)
    env = dict(os.environ, SOCCER_ROOT=make_s.ROOT)
    subprocess.run([make_s.BLENDER, "-b", "--factory-startup", "-P", os.path.join(HERE, "render_s.py"), "--", "--job", os.path.abspath(jp),
                    "--out", os.path.abspath(out), "--shots", ",".join(map(str, shots)), "--samples", o["samples"], "--pct", o["pct"]],
                   env=env, capture_output=True)
    files = [os.path.join(out, "f%05d.png" % s) for s in shots]
    if not raw:
        subprocess.run([sys.executable, os.path.join(HERE, "compose_s.py"), jp, out, os.path.join(out, "信息栏"), ",".join(map(str, shots))])
        files = [os.path.join(out, "信息栏", "%05d.jpg" % s) for s in shots]
    subprocess.run([sys.executable, os.path.join(HERE, "sheet.py"), os.path.join(out, "联系表.jpg")] + files +
                   ["--cols", "3", "--w", "640", "--labels", ",".join("%s #%d" % (sp, s) for sp, s in zip(specs, shots))])
    print("静帧", len(files), "张 →", out)


if __name__ == "__main__":
    main()
