# -*- coding: utf-8 -*-
r"""训练 AI 足球 · three.js 出片（第四轮）。一条命令：
  python web\render.py --job job.json --out 输出.mp4 [--work 工作目录] [--frames a:b] [--bitrate 20]
  python web\render.py --job job.json --stills 18,127,216 --dir 输出目录 [--raw]      出静帧（--raw 只要 3D 层，不叠信息栏）

链：导演层导出（web\py\director.py，普通 Python 跑 src 原代码：时间表、镜头、姿势、IK、判定）→ 无头 Chrome（three.js）
逐帧画 + 信息栏（Canvas）→ WebCodecs H.264 硬件编码 → 音效（src\make_s.build_audio，和 Blender 版同一份）→ ffmpeg 封装 mp4。
工作目录默认 <输出名>_work\（data\ 导出数据、video.h264、audio.wav、log.txt），完成写 DONE.txt。"""
import argparse
import base64
import json
import os
import subprocess
import sys
import time
import urllib.parse

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = os.environ.get("SOCCER_SRC") or os.path.join(ROOT, "src")
STAGE = os.path.join(HERE, "stage")
FONT = r"C:\Windows\Fonts\NotoSansSC-VF.ttf"
FFMPEG = os.environ.get("SOCCER_FFMPEG") or shutil.which("ffmpeg") or "ffmpeg"
ORIGIN = "http://localhost:8765"          # localhost 算安全上下文（WebCodecs 要求）；请求全部由 Playwright 拦截，不开端口
CHROME_ARGS = ['--use-angle=d3d11', '--enable-gpu', '--ignore-gpu-blocklist', '--force-device-scale-factor=1',
               '--disable-background-timer-throttling', '--disable-renderer-backgrounding', '--force-high-performance-gpu',
               '--disable-extensions', '--disable-background-networking']
MIME = {".html": "text/html", ".js": "text/javascript", ".json": "application/json", ".bin": "application/octet-stream",
        ".png": "image/png", ".jpg": "image/jpeg", ".ttf": "font/ttf"}


def log_to(path):
    def log(msg):
        line = time.strftime("%m-%d %H:%M:%S ") + msg
        print(line, flush=True)
        with open(path, "a", encoding="utf-8") as f:
            f.write(line + "\n")
    return log


def export(job_path, data, frames=None, log=print):
    """导演层导出（单独进程：假 bpy 只装在那个进程里）。已导出且 job 没变就跳过。"""
    stamp = os.path.join(data, "stamp.json")
    key = dict(job=open(job_path, encoding="utf-8").read(), frames=frames, src=max(os.path.getmtime(os.path.join(SRC, f)) for f in os.listdir(SRC) if f.endswith(".py")))
    if os.path.exists(stamp) and json.load(open(stamp, encoding="utf-8")) == key and os.path.exists(os.path.join(data, "frames.bin")):
        log("导出：沿用已有数据 %s" % data)
        return
    os.makedirs(data, exist_ok=True)
    cmd = [sys.executable, "-X", "utf8", os.path.join(HERE, "py", "director.py"), job_path, data]
    if frames:
        cmd += ["--frames", frames]
    t0 = time.time()
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        raise RuntimeError("导出失败：\n" + r.stdout[-2000:] + r.stderr[-3000:])
    log("导出：%s（%.1f 秒）" % (r.stdout.strip().splitlines()[-1], time.time() - t0))
    json.dump(key, open(stamp, "w", encoding="utf-8"))


class Stage:
    def __init__(self, data, cfg=None, headed=False):
        from playwright.sync_api import sync_playwright
        self.data = data
        self.pw = sync_playwright().start()
        self.br = self.pw.chromium.launch(channel="chrome", headless=not headed, args=CHROME_ARGS)
        self.pid = None
        ctx = self.br.new_context(viewport={"width": 1920, "height": 1080}, device_scale_factor=1)
        self.page = page = ctx.new_page()
        self.logs = []
        page.on("console", lambda m: self.logs.append("[%s] %s" % (m.type, m.text)))
        page.on("pageerror", lambda e: self.logs.append("[pageerror] %s" % e))
        page.route(ORIGIN + "/**", self._serve)
        page.goto(ORIGIN + "/index.html")
        page.wait_for_function("window.stageReady === true", timeout=30000)
        c = dict(data="/data/", width=1920, height=1080)
        c.update(cfg or {})
        try:
            self.info = page.evaluate("c => window.setup(c)", c)
        except Exception:
            print("\n".join(self.logs[-40:]))
            raise
        self.gpu = page.evaluate("""() => { const c = document.createElement('canvas'); const g = c.getContext('webgl2');
            const d = g.getExtension('WEBGL_debug_renderer_info'); return d ? g.getParameter(d.UNMASKED_RENDERER_WEBGL) : '?'; }""")

    def _serve(self, route):
        u = urllib.parse.urlparse(route.request.url)
        p = urllib.parse.unquote(u.path)
        if p.startswith("/data/"):
            fn = os.path.join(self.data, p[len("/data/"):])
        elif p.startswith("/file/"):
            fn = p[len("/file/"):]
        elif p.startswith("/font/"):
            fn = FONT
        else:
            fn = os.path.join(STAGE, p.lstrip("/"))
        fn = os.path.normpath(fn)
        if not os.path.isfile(fn):
            route.fulfill(status=404, body="not found " + fn)
            return
        with open(fn, "rb") as f:
            body = f.read()
        route.fulfill(status=200, body=body, headers={"content-type": MIME.get(os.path.splitext(fn)[1].lower(), "application/octet-stream"),
                                                      "cache-control": "no-store"})

    def still(self, r, path, raw=False):
        fn = "r => window.still3d(r)" if raw else "r => window.still(r)"
        d = self.page.evaluate(fn, r)
        with open(path, "wb") as f:
            f.write(base64.b64decode(d.split(",", 1)[1]))

    def close(self):
        try:
            self.br.close()
        finally:
            self.pw.stop()


def frame_index(data):
    return json.load(open(os.path.join(data, "frames.json"), encoding="utf-8"))["idx"]


def render_video(job_path, out, work=None, frames=None, bitrate=20, log=None, cfg=None, max_fps=60):
    work = work or os.path.splitext(out)[0] + "_work"
    os.makedirs(work, exist_ok=True)
    log = log or log_to(os.path.join(work, "log.txt"))
    t0 = time.time()
    log("开始 pid=%d job=%s out=%s frames=%s" % (os.getpid(), job_path, out, frames))
    data = os.path.join(work, "data")
    export(job_path, data, frames, log)
    t_exp = time.time() - t0
    idx = frame_index(data)
    n = len(idx)
    st = Stage(data, cfg)
    log("页面就绪：%s 帧，搭场景 %.0f 毫秒，显卡 %s" % (n, st.info["ms"], st.gpu))
    h264 = os.path.join(work, "video.h264")
    t1 = time.time()
    try:
        conf = st.page.evaluate("o => window.encStart(o)", dict(bitrate=int(bitrate * 1e6), maxFps=max_fps))
        log("编码器：%s" % json.dumps(conf, ensure_ascii=False))
        with open(h264, "wb") as fo:
            B = 90
            for a in range(0, n, B):
                d = st.page.evaluate("([a, b]) => window.encRange(a, b)", [a, min(n, a + B)])
                if d:
                    fo.write(base64.b64decode(d))
                if (a // B) % 10 == 0:
                    el = time.time() - t1
                    log("  %d/%d 帧  %.0f 秒  %.1f 帧/秒" % (min(n, a + B), n, el, min(n, a + B) / max(el, 1e-6)))
            res = st.page.evaluate("() => window.encFinish()")
            fo.write(base64.b64decode(res["data"]))
        tt = res["t"]
        errs = [l for l in st.logs if "error" in l.lower()]
        if errs:
            log("页面报错：" + " | ".join(errs[-5:]))
    finally:
        st.close()
    t_r = time.time() - t1
    log("出画+编码：%d 帧 %.1f 秒（%.1f 帧/秒；页面内每帧画 %.1f 毫秒、交编码器 %.1f 毫秒）" % (
        n, t_r, n / t_r, tt["render"] / max(1, tt["n"]), tt["encode"] / max(1, tt["n"])))
    # 音效（和 Blender 版同一个函数）
    sys.path.insert(0, SRC)
    import sjob
    import make_s
    job = sjob.load(job_path)
    m, tl = sjob.build(job)
    lo, hi = (idx[0], idx[-1] + 1)
    wav = os.path.join(work, "audio.wav")
    has_audio = True
    try:
        make_s.build_audio(m, tl, wav, lo, hi)
    except Exception as e:
        log("音效失败（出无声版）：%r" % e)
        has_audio = False
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    # 两步封装：裸 H.264 先补时间戳进 mp4（一步带音频时 ffmpeg 会丢音轨），再配音效
    vmp4 = os.path.join(work, "video_only.mp4")
    r = subprocess.run([FFMPEG, "-y", "-loglevel", "error", "-threads", "2", "-fflags", "+genpts", "-r", "30", "-f", "h264", "-i", h264,
                        "-c", "copy", vmp4], capture_output=True, text=True)
    if r.returncode != 0:
        log("ffmpeg 封装视频失败：" + r.stderr[-600:])
        return False
    cmd = [FFMPEG, "-y", "-loglevel", "error", "-threads", "2", "-i", vmp4]
    if has_audio:
        cmd += ["-i", wav, "-map", "0:v", "-map", "1:a", "-c:a", "aac", "-b:a", "192k", "-shortest"]
    cmd += ["-c:v", "copy", "-movflags", "+faststart", out]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        log("ffmpeg 失败：" + r.stderr[-600:])
        return False
    os.remove(vmp4)
    os.remove(h264)
    total = time.time() - t0
    log("完成 %s：%d 帧（%.1f 秒成片），总 %.1f 秒（导出 %.1f + 出画编码 %.1f + 封装）" % (out, n, n / 30.0, total, t_exp, t_r))
    with open(os.path.join(work, "DONE.txt"), "w", encoding="utf-8") as f:
        f.write("完成 %s\n视频 %s\n帧数 %d（%.1f 秒）\n总用时 %.1f 秒：导出 %.1f、出画+编码 %.1f（%.1f 帧/秒）\n显卡 %s\n" % (
            time.strftime("%m-%d %H:%M"), out, n, n / 30.0, total, t_exp, t_r, n / t_r, st.gpu))
    return True


def render_stills(job_path, frames, outdir, raw=False, work=None, cfg=None):
    work = work or os.path.join(outdir, "_work")
    data = os.path.join(work, "data")
    lst = sorted(set(int(v) for v in frames.split(",")))
    # 只导出要的帧（静帧不用导全局）
    os.makedirs(data, exist_ok=True)
    export_list(job_path, data, lst)
    st = Stage(data, cfg)
    os.makedirs(outdir, exist_ok=True)
    try:
        for r, i in enumerate(lst):
            st.still(r, os.path.join(outdir, "%05d.png" % i), raw=raw)
            print("STILL", i, flush=True)
    finally:
        errs = [l for l in st.logs if "error" in l.lower() or "warn" in l.lower()]
        if errs:
            print("\n".join(errs[-10:]))
        st.close()


def export_list(job_path, data, lst):
    cmd = [sys.executable, "-X", "utf8", os.path.join(HERE, "py", "director.py"), job_path, data, "--list", ",".join(map(str, lst))]
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode != 0:
        raise RuntimeError("导出失败：\n" + r.stdout[-2000:] + r.stderr[-3000:])
    print(r.stdout.strip().splitlines()[-1], flush=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--job", required=True)
    ap.add_argument("--out")
    ap.add_argument("--work")
    ap.add_argument("--frames")
    ap.add_argument("--bitrate", type=float, default=20)
    ap.add_argument("--stills")
    ap.add_argument("--dir")
    ap.add_argument("--raw", action="store_true")
    ap.add_argument("--max-fps", type=float, default=60, help="出画限速（帧/秒，0 = 不限）；默认 60，给用户留显卡")
    ap.add_argument("--cfg", default=None, help="页面设置 JSON（如 '{\"light\":{\"sun\":1.0}}'）")
    a = ap.parse_args()
    cfg = json.loads(a.cfg) if a.cfg else None
    if a.stills:
        render_stills(a.job, a.stills, a.dir, raw=a.raw, work=a.work, cfg=cfg)
        return 0
    ok = render_video(a.job, a.out, a.work, a.frames, a.bitrate, cfg=cfg, max_fps=a.max_fps)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
