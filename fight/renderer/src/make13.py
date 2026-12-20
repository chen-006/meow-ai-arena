# -*- coding: utf-8 -*-
r"""出片总控（一条链，适合用脱离会话的独立进程跑）。第二轮（11-30）：读引擎回放、可指定工作目录，几局可以串着跑。
  先把 src 拷一份快照（跑的过程中改代码不影响这条链）→ 2 个 Blender 分段渲染（各 4 线程）→ 2 个进程分段合成信息栏 →
  ffmpeg 出 mp4 → 按事件挑 12 帧拼联系表 → 写 <工作目录>\DONE.txt。日志 <工作目录>\chain.log（一步一行）。
python make13.py 回放.txt [-o 输出.mp4] [--roster opus,kimi] [--work 工作目录] [--samples 10] [--pct 100] [--procs 2] [--threads 4]
                  [--theme dojo:snow] [--clean 1 同时出无信息栏版] [--hitbox 1] [--sheet 0 不拼联系表]
默认输出 样片\出片\<回放名>.mp4、工作目录 _work\out_<输出名>。
中断后原样再跑：先校验已渲的帧（坏帧删掉），只把没渲的帧分给两个 Blender；已合成的帧跳过。用时和内存峰值追加到 <工作目录>\timing.txt。"""
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
from paths13 import BLENDER            # 开源版：环境变量 FIGHT_BLENDER 或 PATH 里的 blender
from paths13 import FFMPEG             # 开源版：环境变量 FIGHT_FFMPEG 或 PATH 里的 ffmpeg


def main():
    a = sys.argv[1:]
    o = dict(samples="10", pct="100", procs="2", out="", work="", replay=os.environ.get("FIGHT_REPLAY", ""),
             roster=os.environ.get("FIGHT_ROSTER", ""), hitbox="0", clean="0", theme="", threads="4", sheet="1")
    # 12-01：第一个不带 - 的参数就是回放；-o 输出.mp4
    if a and not a[0].startswith("-"):
        o["replay"] = a.pop(0)
    for k in range(0, len(a) - 1, 2):
        key = a[k].lstrip("-")
        o[{"o": "out"}.get(key, key)] = a[k + 1]
    o["replay"] = os.path.abspath(o["replay"])
    stem = os.path.splitext(os.path.basename(o["replay"]))[0]
    if not o["out"]:
        o["out"] = os.path.join(ROOT, "样片", "出片", stem + ".mp4")
    o["out"] = os.path.abspath(o["out"])
    if not o["work"]:
        o["work"] = os.path.join(ROOT, "_work", "out_" + os.path.splitext(os.path.basename(o["out"]))[0])
    if o["theme"]:
        os.environ["FIGHT_THEME"] = o["theme"]
    WORK = os.path.abspath(o["work"])
    os.makedirs(WORK, exist_ok=True)
    os.environ["FIGHT_ROOT"] = ROOT
    LOG = os.path.join(WORK, "chain.log")

    def log(msg):
        with open(LOG, "a", encoding="utf-8") as f:
            f.write(time.strftime("%H:%M:%S ") + msg + "\n")
    os.environ["FIGHT_REPLAY"] = o["replay"]
    os.environ["FIGHT_ROSTER"] = o["roster"]
    if not o["theme"]:
        os.environ.pop("FIGHT_THEME", None)
    log("开始 pid=%d  %s" % (os.getpid(), o))
    snap = os.path.join(WORK, "chain_src")
    if os.path.exists(snap):
        shutil.rmtree(snap)
    shutil.copytree(HERE, snap, ignore=shutil.ignore_patterns("__pycache__", "*.bak*"))
    sys.path.insert(0, snap)
    import source
    import timeline as TL
    import picks as PK
    m = source.load()
    tl = TL.Timeline(m)
    n = tl.n
    frames = os.path.join(WORK, "frames")
    comp = os.path.join(WORK, "comp")
    os.makedirs(frames, exist_ok=True)
    os.makedirs(comp, exist_ok=True)
    P = int(o["procs"])
    # 12-01 续渲可靠：上次被打断时正在写的那几帧可能是坏文件——先逐张校验，坏的删掉重渲
    bad = 0
    try:
        from PIL import Image
        for fn in sorted(os.listdir(frames)):
            if fn.endswith(".jpg"):
                fp = os.path.join(frames, fn)
                try:
                    if os.path.getsize(fp) < 1024:
                        raise IOError("太小")
                    with Image.open(fp) as im:
                        im.load()
                except Exception:
                    os.remove(fp)
                    bad += 1
    except ImportError:
        pass
    have0 = len([f for f in os.listdir(frames) if f.endswith(".jpg")])
    log("已有 %d / %d 帧（删掉坏帧 %d）" % (have0, n, bad))
    # 只把还没渲的帧切成 P 段（续渲时两个 Blender 依然各分一半活）
    todo = [f for f in range(n) if not os.path.exists(os.path.join(frames, "%05d.jpg" % f))]
    segs = []
    if todo:
        per = (len(todo) + P - 1) // P
        for k in range(P):
            part = todo[k * per:(k + 1) * per]
            if part:
                segs.append((part[0], part[-1] + 1))
    procs = []
    t_r0 = time.time()
    for k, (fa, fb) in enumerate(segs):
        lf = open(os.path.join(WORK, "blender_%d.log" % k), "a", encoding="utf-8")
        cmd = [BLENDER, "-b", "--factory-startup", "-t", o["threads"], "-P", os.path.join(snap, "render13.py"), "--", "--out", frames,
               "--frames", "%d:%d" % (fa, fb), "--samples", o["samples"], "--pct", o["pct"], "--replay", o["replay"],
               "--hitbox", o["hitbox"]]
        procs.append(subprocess.Popen(cmd, stdout=lf, stderr=subprocess.STDOUT))
        log("Blender %d 启动 pid=%d 帧 %d:%d" % (k, procs[-1].pid, fa, fb))
    peak = 0.0
    try:
        import psutil
        hs = [psutil.Process(p.pid) for p in procs]
    except Exception:
        hs = []
    while any(p.poll() is None for p in procs):
        tot = 0.0
        for h in hs:
            try:
                tot += h.memory_info().rss
            except Exception:
                pass
        peak = max(peak, tot / 2 ** 30)
        time.sleep(5)
    t_render = time.time() - t_r0
    have = len([f for f in os.listdir(frames) if f.endswith(".jpg")])
    log("渲染结束：%d / %d 帧，本次渲 %d 帧用 %.1f 分钟，Blender 合计内存峰值 %.2f GB" % (have, n, len(todo), t_render / 60, peak))
    with open(os.path.join(WORK, "timing.txt"), "a", encoding="utf-8") as f:
        f.write("%s 渲染 %d 帧 %.1f 秒（%d 个 Blender × %s 线程，%s%% / %s 采样）内存峰值 %.2f GB\n" % (
            time.strftime("%m-%d %H:%M"), len(todo), t_render, len(segs), o["threads"], o["pct"], o["samples"], peak))
    if have < n:
        log("帧数不够，停下（原样重跑本脚本会接着渲）")
        return
    t_c0 = time.time()
    cuts = [int(n * k / P) for k in range(P)] + [n]
    cps = []
    for k in range(P):
        cps.append(subprocess.Popen([sys.executable, os.path.join(snap, "compose13.py"), frames, comp, "%d:%d" % (cuts[k], cuts[k + 1])],
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace"))
        log("合成 %d 启动 pid=%d" % (k, cps[-1].pid))
    for p in cps:
        out = p.communicate()[0]
        log("合成：%s" % (out or "").strip()[-300:])
    os.makedirs(os.path.dirname(o["out"]), exist_ok=True)
    cmd = [FFMPEG, "-y", "-loglevel", "error", "-framerate", "30", "-i", os.path.join(comp, "%05d.jpg"), "-c:v", "libx264",
           "-crf", "17", "-preset", "slow", "-pix_fmt", "yuv420p", "-movflags", "+faststart", o["out"]]
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    log("ffmpeg：%s %s" % (r.returncode, (r.stderr or "")[-300:]))
    if o["clean"] == "1":       # 12-01：同时出一条不带信息栏的（剪辑时自己加字幕 / 叠画面用）
        clean = os.path.splitext(o["out"])[0] + "_无信息栏.mp4"
        r2 = subprocess.run([FFMPEG, "-y", "-loglevel", "error", "-framerate", "30", "-i", os.path.join(frames, "%05d.jpg"), "-c:v", "libx264",
                             "-crf", "17", "-preset", "slow", "-pix_fmt", "yuv420p", "-movflags", "+faststart", clean],
                            capture_output=True, text=True, encoding="utf-8", errors="replace")
        log("无信息栏版：%s %s" % (r2.returncode, clean))
    with open(os.path.join(WORK, "timing.txt"), "a", encoding="utf-8") as f:
        f.write("%s 合成 + 编码 %.1f 秒\n" % (time.strftime("%m-%d %H:%M"), time.time() - t_c0))
    pk = PK.picks(m, tl) if o["sheet"] == "1" else []
    files = [os.path.join(comp, "%05d.jpg" % f) for f, _ in pk]
    sheet = ""
    if pk:
        labels = ["%s  #%d" % (l, f) for f, l in pk]
        sheet = os.path.splitext(o["out"])[0] + "_联系表.jpg"
        r = subprocess.run([sys.executable, os.path.join(snap, "sheet.py"), sheet] + files +
                           ["--cols", "4", "--w", "560", "--labels", ",".join(labels)], capture_output=True, text=True,
                           encoding="utf-8", errors="replace")
        log("联系表：%s %s" % (sheet, (r.stderr or "")[-200:]))
    with open(os.path.join(WORK, "DONE.txt"), "w", encoding="utf-8") as f:
        f.write("完成 %s\n视频 %s\n联系表 %s\n帧数 %d（%.1f 秒）\n" % (time.strftime("%m-%d %H:%M"), o["out"], sheet, n, n / 30.0))
    log("全部完成")


if __name__ == "__main__":
    main()
