# -*- coding: utf-8 -*-
r"""出片总控（一条链，适合用脱离会话的独立进程 / 一次性计划任务跑）。
  src 拷一份快照（跑的过程中改代码不影响这条链）→ N 个 Blender 分段渲染 → N 个进程分段合成信息栏 → 摆音效 →
  ffmpeg 出 mp4 → 拼 12 格联系表 → 写 <工作目录>\DONE.txt。日志 <工作目录>\chain.log（一步一行）。
python make_s.py --job job.json --out 输出.mp4 [--work 工作目录] [--samples 10] [--pct 75] [--procs 2] [--threads 4]
                 [--frames a:b]（只出一段，试片用） [--audio 1]
中断后原样再跑：已渲好的帧、已合成的帧都会跳过（续渲）。"""
import json
import math
import os
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
BLENDER = os.environ.get("SOCCER_BLENDER") or shutil.which("blender") or "blender"
FFMPEG = os.environ.get("SOCCER_FFMPEG") or shutil.which("ffmpeg") or "ffmpeg"
SFX = os.path.join(ROOT, "素材", "音效")
SR = 48000


def load_sound(name, optional=False):
    import numpy as np
    path = os.path.join(SFX, name)
    if not os.path.isfile(path):
        if optional:
            print(f"[audio] 可选音效缺失已跳过：{name}（Mixkit 许可不随仓分发，可按 素材/音效/音频来源.md 自行下载放回）")
            return np.zeros(SR, dtype="float64")
        raise FileNotFoundError(f"找不到音效文件：{path}")
    raw = subprocess.run([FFMPEG, "-v", "error", "-i", path, "-f", "f32le", "-ac", "1", "-ar", str(SR), "-"],
                         capture_output=True, check=True).stdout
    return np.frombuffer(raw, dtype="<f4").astype("float64")


def build_audio(m, tl, out_wav, lo=0, hi=None):
    """踢球声（自制，回放里放慢变低）、开球哨、进球哨 + 欢呼（Mixkit，见 素材\\音效\\音频来源.md）。"""
    import numpy as np
    import wave
    import stl
    fr = tl.frames[lo:hi]
    fps = stl.FPS
    dur = len(fr) / fps
    buf = np.zeros(int(dur * SR) + SR)
    kick = load_sound("踢球_自制.wav")
    whistle = load_sound("终场哨.mp3", optional=True)
    cheer = load_sound("欢呼.mp3", optional=True)
    nz = np.nonzero(np.abs(whistle) > 0.02)[0]
    whistle = whistle[nz[0]:] if len(nz) else whistle
    short = whistle[:int(0.5 * SR)].copy()
    short[-int(0.08 * SR):] *= np.linspace(1, 0, int(0.08 * SR))
    env = np.ones(len(cheer))
    i0, i1 = int(3.5 * SR), int(6.5 * SR)
    env[i0:min(i1, len(cheer))] = np.linspace(1, 0, i1 - i0)[:max(0, min(i1, len(cheer)) - i0)]
    env[i1:] = 0
    cheer = cheer * env
    kick_slow = np.interp(np.arange(0, len(kick), 1 / 1.6), np.arange(len(kick)), kick)

    def put(snd, t, g):
        i = int(round(t * SR))
        if i < 0 or i >= len(buf):
            return
        n = min(len(snd), len(buf) - i)
        buf[i:i + n] += snd[:n] * g

    kicks = sorted(m.kicks, key=lambda k: k["t"])
    for i in range(1, len(fr)):
        f, pv = fr[i], fr[i - 1]
        if f["kind"] == "celeb" and pv["kind"] != "celeb":
            put(whistle, i / fps + 0.1, 0.55)
            put(cheer, i / fps, 0.8)
        if f["kind"] == "final" and pv["kind"] != "final":
            put(whistle, i / fps, 0.6)
        if f["kind"] == "kickoff" and f.get("sec", 1) == 0 and pv["kind"] != "kickoff":
            put(short, i / fps, 0.45)
        if f["kind"] not in ("live", "replay") or pv["kind"] != f["kind"]:
            continue
        a, b = pv["gt"], f["gt"]
        if b <= a:
            continue
        for k in kicks:
            kt = k["t"]          # 触球那一刻（第二轮：和画面上脚碰球同一时刻）
            if a < kt <= b:
                stg = k.get("power", min(1.0, math.hypot(k["vx"], k["vy"]) / 800)) ** 0.8
                t = (i - 1 + (kt - a) / (b - a)) / fps
                if f["kind"] == "replay":
                    put(kick_slow, t, 0.5 * (0.45 + 0.55 * stg))
                else:
                    put(kick, t, 0.75 * (0.45 + 0.55 * stg))
    buf = buf[:int(dur * SR)]
    fo = int(0.4 * SR)
    if len(buf) > fo:
        buf[-fo:] *= np.linspace(1, 0, fo)
    peak = np.abs(buf).max() if len(buf) else 0
    if peak > 0.89:
        buf *= 0.89 / peak
    with wave.open(out_wav, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(SR)
        w.writeframes((np.clip(buf, -1, 1) * 32767).astype("<i2").tobytes())


def run(o):
    WORK = o["work"]
    os.makedirs(WORK, exist_ok=True)
    LOG = os.path.join(WORK, "chain.log")

    def log(msg):
        with open(LOG, "a", encoding="utf-8") as f:
            f.write(time.strftime("%m-%d %H:%M:%S ") + msg + "\n")
    log("开始 pid=%d  %s" % (os.getpid(), json.dumps(o, ensure_ascii=False)))
    snap = os.path.join(WORK, "chain_src")
    if os.path.exists(snap):
        shutil.rmtree(snap)
    shutil.copytree(HERE, snap, ignore=shutil.ignore_patterns("__pycache__", "*.bak*"))
    job_path = os.path.join(WORK, "job.json")
    if os.path.abspath(o["job"]) != os.path.abspath(job_path):
        shutil.copy(o["job"], job_path)
    sys.path.insert(0, snap)
    import sjob
    job = sjob.load(job_path)
    m, tl = sjob.build(job)
    n = tl.n
    lo, hi = 0, n
    if o.get("frames"):
        lo, hi = [int(v) for v in o["frames"].split(":")]
        hi = min(hi, n)
    frames = os.path.join(WORK, "frames")
    comp = os.path.join(WORK, "comp")
    os.makedirs(frames, exist_ok=True)
    os.makedirs(comp, exist_ok=True)
    P = int(o["procs"])
    cuts = [lo + int((hi - lo) * k / P) for k in range(P)] + [hi]
    t0 = time.time()
    procs = []
    env = dict(os.environ, SOCCER_THREADS=str(o["threads"]), SOCCER_ROOT=ROOT)
    for k in range(P):
        lf = open(os.path.join(WORK, "blender_%d.log" % k), "w", encoding="utf-8")
        cmd = [BLENDER, "-b", "--factory-startup", "-P", os.path.join(snap, "render_s.py"), "--", "--job", job_path, "--out", frames,
               "--frames", "%d:%d" % (cuts[k], cuts[k + 1]), "--samples", str(o["samples"]), "--pct", str(o["pct"])]
        procs.append(subprocess.Popen(cmd, stdout=lf, stderr=subprocess.STDOUT, env=env))
        log("Blender %d 启动 pid=%d 帧 %d:%d" % (k, procs[-1].pid, cuts[k], cuts[k + 1]))
    for p in procs:
        p.wait()
    have = len([i for i in range(lo, hi) if os.path.exists(os.path.join(frames, "%05d.jpg" % i))])
    t_r = time.time() - t0
    log("渲染结束：%d / %d 帧，%.0f 秒（%.2f 秒/帧，合计）" % (have, hi - lo, t_r, t_r / max(1, hi - lo)))
    if have < hi - lo:
        log("帧数不够，停下（原样重跑本命令会接着渲）")
        return False
    cps = []
    for k in range(P):
        cps.append(subprocess.Popen([sys.executable, os.path.join(snap, "compose_s.py"), job_path, frames, comp, "%d:%d" % (cuts[k], cuts[k + 1])],
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True))
    for p in cps:
        out = p.communicate()[0]
        log("合成：%s" % (out or "").strip()[-300:])
    wav = os.path.join(WORK, "audio.wav")
    try:
        build_audio(m, tl, wav, lo, hi)
        has_audio = o.get("audio", "1") == "1"
    except Exception as e:
        log("音效失败（出无声版）：%r" % e)
        has_audio = False
    os.makedirs(os.path.dirname(os.path.abspath(o["out"])), exist_ok=True)
    cmd = [FFMPEG, "-y", "-loglevel", "error", "-framerate", "30", "-start_number", str(lo), "-i", os.path.join(comp, "%05d.jpg")]
    if has_audio:
        cmd += ["-i", wav, "-map", "0:v", "-map", "1:a", "-c:a", "aac", "-b:a", "192k", "-shortest"]
    cmd += ["-frames:v", str(hi - lo), "-c:v", "libx264", "-crf", "18", "-preset", "medium", "-pix_fmt", "yuv420p",
            "-movflags", "+faststart", o["out"]]
    r = subprocess.run(cmd, capture_output=True, text=True)
    log("ffmpeg：%s %s" % (r.returncode, r.stderr[-300:]))
    # 联系表：12 帧，优先挑进球庆祝、回放、终场，其余均匀
    pick = []
    kinds = {}
    for i in range(lo, hi):
        kinds.setdefault(tl.frames[i]["kind"], []).append(i)
    for kd, off in (("celeb", 0.7), ("replay", 0.5), ("final", 0.5)):
        if kd in kinds:
            L = kinds[kd]
            pick.append(L[min(len(L) - 1, int(len(L) * off * (0.25 if kd == "celeb" else 1)))])
    rest = 12 - len(pick)
    for k in range(rest):
        pick.append(lo + int((hi - lo) * (k + 0.5) / rest))
    pick = sorted(set(pick))
    files = [os.path.join(comp, "%05d.jpg" % f) for f in pick]
    labels = ["%s #%d" % (tl.frames[f]["kind"], f) for f in pick]
    sheet = os.path.splitext(o["out"])[0] + "_联系表.jpg"
    r = subprocess.run([sys.executable, os.path.join(snap, "sheet.py"), sheet] + files + ["--cols", "4", "--w", "560", "--labels", ",".join(labels)],
                       capture_output=True, text=True)
    log("联系表：%s %s" % (sheet, r.stderr[-200:]))
    with open(os.path.join(WORK, "DONE.txt"), "w", encoding="utf-8") as f:
        f.write("完成 %s\n视频 %s\n联系表 %s\n帧数 %d（%.1f 秒）\n渲染 %.0f 秒（%d 进程 × %s 线程，%s%%，%s 采样）\n%s\n" % (
            time.strftime("%m-%d %H:%M"), o["out"], sheet, hi - lo, (hi - lo) / 30.0, t_r, P, o["threads"], o["pct"], o["samples"],
            m.describe()))
    log("全部完成")
    return True


def parse(a):
    o = dict(job=None, out=None, work=None, samples="10", pct="75", procs="2", threads="4", frames=None, audio="1")
    for k in range(0, len(a) - 1, 2):
        o[a[k].lstrip("-")] = a[k + 1]
    if not o["work"]:
        o["work"] = os.path.join(ROOT, "_work", os.path.splitext(os.path.basename(o["out"]))[0])
    return o


if __name__ == "__main__":
    ok = run(parse(sys.argv[1:]))
    sys.exit(0 if ok else 1)
