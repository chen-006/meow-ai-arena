# -*- coding: utf-8 -*-
r"""按事件时刻出静帧（12-01 第六轮，照第 12 集 出静帧12.cmd 的写法）。镜头、信息栏和出片同一条时间表，所以静帧 = 成片里那一帧。
python src\still13.py <回放> <名字>@<时刻> [<名字>@<时刻> ...] [--roster a,b] [--out 目录] [--pct 100] [--samples 24] [--hud 0] [--theme t:p]
时刻写法：
  数字          游戏步（第几步，30 步 = 1 秒）
  final         终结一击那一瞬（final+12 / final-6：相对终结一击的步数）
  ko:i          第 i 次出局（从 1 数）     super:i   第 i 个大招切立绘（立绘最满那一帧）   fire:i  第 i 个大招放出来
  hit:i         第 i 次命中               skill:i   第 i 次放技能                       win     获胜 / 名次画面
  time          时间到                    f1234     成片第 1234 帧
输出 <目录>\<名字>.png（带信息栏）和 <名字>_raw.png（不带）。默认目录 静帧\出静帧\<回放名>\。"""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
from paths13 import BLENDER            # 开源版：环境变量 FIGHT_BLENDER 或 PATH 里的 blender


def resolve(spec, m, tl):
    ev = m.events
    s = spec.strip()
    if s.startswith("f") and s[1:].isdigit():
        return int(s[1:])
    if s.lstrip("-").isdigit():
        return tl.frame_of(int(s))
    if s.startswith("final"):
        off = int(s[5:]) if len(s) > 5 else 0
        if tl.final_ko is None:
            raise ValueError("这局没有终结一击")
        return tl.frame_of(tl.final_ko["s"] + off) if off else tl.ko_f
    if s == "win":
        if tl.win_f is None:
            raise ValueError("这局没有获胜画面")
        return min(tl.n - 1, tl.win_f + 40)
    if s == "time":
        if getattr(tl, "time_f", None) is None:
            raise ValueError("这局不是时间到")
        return tl.time_f + 20
    kind, _, idx = s.partition(":")
    i = int(idx or 1) - 1
    if kind == "ko":
        L = [e for e in ev if e["type"] == "ko"]
        return L[i]["f"] + 10
    if kind in ("super", "fire"):
        L = tl.supers
        return (L[i]["cut0"] + 18) if kind == "super" else (L[i]["fire"] + 6)
    if kind in ("hit", "skill", "throw", "block"):
        L = [e for e in ev if e["type"] == kind]
        return L[i]["f"] + 1
    raise ValueError("看不懂的时刻：%s" % spec)


def main():
    a = sys.argv[1:]
    replay = os.path.abspath(a.pop(0))
    o = dict(roster=os.environ.get("FIGHT_ROSTER", ""), out="", pct="100", samples="24", hud="1", theme="")
    specs = []
    k = 0
    while k < len(a):
        if a[k].startswith("--"):
            o[a[k][2:]] = a[k + 1]
            k += 2
        else:
            specs.append(a[k])
            k += 1
    out = os.path.abspath(o["out"] or os.path.join(ROOT, "静帧", "出静帧", os.path.splitext(os.path.basename(replay))[0]))
    os.makedirs(out, exist_ok=True)
    os.environ["FIGHT_REPLAY"] = replay
    os.environ["FIGHT_ROSTER"] = o["roster"]
    if o["theme"]:
        os.environ["FIGHT_THEME"] = o["theme"]
    sys.path.insert(0, HERE)
    import source
    import timeline as TL
    m = source.load()
    tl = TL.Timeline(m)
    want = []
    for sp in specs:
        nm, _, t = sp.partition("@")
        try:
            want.append((nm, resolve(t or nm, m, tl)))
        except Exception as ex:
            print("跳过 %s：%s" % (sp, ex))
    if not want:
        return
    tmp = os.path.join(out, "_raw")
    os.makedirs(tmp, exist_ok=True)
    fr = sorted({f for _, f in want})
    r = subprocess.run([BLENDER, "-b", "--factory-startup", "-t", "8", "--python-exit-code", "3", "-P", os.path.join(HERE, "render13.py"), "--", "--out", tmp,
                        "--shots", ",".join(map(str, fr)), "--samples", o["samples"], "--pct", o["pct"], "--replay", replay],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        raise RuntimeError((r.stdout or "")[-1500:] + (r.stderr or "")[-1500:])
    if o["hud"] == "1":
        result = subprocess.run([sys.executable, os.path.join(HERE, "compose13.py"), tmp, os.path.join(tmp, "c"), ",".join(map(str, fr))],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
        if result.returncode:
            raise RuntimeError(result.stderr[-1500:])
    for nm, f in want:
        src = os.path.join(tmp, "f%05d.png" % f)
        if os.path.exists(src):
            shutil.copy(src, os.path.join(out, nm + "_raw.png"))
        c = os.path.join(tmp, "c", "%05d.jpg" % f)
        if o["hud"] == "1" and os.path.exists(c):
            from PIL import Image
            Image.open(c).save(os.path.join(out, nm + ".png"))
        print("STILL %s 帧 %d → %s" % (nm, f, os.path.join(out, nm + ".png")))


if __name__ == "__main__":
    main()
