# -*- coding: utf-8 -*-
r"""纯享版拼接（12-01 第六轮）：标题卡 → 每局前一张对阵卡（2.5 秒，前 0.6 秒冲进来）→ 该局母片 → … （无声；配乐总装时加）。
python src\pure_cat13.py <纯享版目录（pure13.py 的输出，里面有 pick.json、母片\）> [--out 纯享版.mp4] [--title "……"]
母片缺的局跳过并在日志里写出来；中间文件在 <目录>\_cat\。"""
import json
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from paths13 import FFMPEG             # 开源版：环境变量 FIGHT_FFMPEG 或 PATH 里的 ffmpeg
ENC = ["-c:v", "libx264", "-crf", "17", "-preset", "medium", "-pix_fmt", "yuv420p", "-r", "30"]


def clip_from_frames(frames, out):
    p = subprocess.Popen([FFMPEG, "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", "1920x1080", "-r", "30", "-i", "-"]
                         + ENC + [out], stdin=subprocess.PIPE)
    for im in frames:
        p.stdin.write(im.convert("RGB").resize((1920, 1080)).tobytes())
    p.stdin.close()
    p.wait()


def main():
    a = sys.argv[1:]
    d = os.path.abspath(a.pop(0))
    o = dict(out=os.path.join(d, "纯享版.mp4"), title="纯享版 · 从正式赛程中分层随机抽取：每两位选手单挑各一局，四人混战每位出场次数相同")
    for k in range(0, len(a) - 1, 2):
        o[a[k].lstrip("-")] = a[k + 1]
    import cards13 as CD
    from PIL import ImageDraw
    pick = json.load(open(os.path.join(d, "pick.json"), encoding="utf-8"))
    tmp = os.path.join(d, "_cat")
    os.makedirs(tmp, exist_ok=True)
    parts = []
    tc = os.path.join(tmp, "title.mp4")
    if not os.path.exists(tc):
        im = CD.bg()
        dr = ImageDraw.Draw(im)
        t1, _, t2 = o["title"].partition(" · ")
        dr.text((960, 470), t1, font=CD.zh(120), fill=CD.WHITE, anchor="mm")
        dr.text((960, 600), t2, font=CD.zh(40, "Bold"), fill=CD.GRAY, anchor="mm")
        clip_from_frames([im] * 90, tc)
    parts.append(tc)
    miss = []
    for j, g in enumerate(pick):
        mp = os.path.join(d, "母片", "%03d_g%d.mp4" % (j + 1, g["id"]))
        if not os.path.exists(mp):
            miss.append(mp)
            continue
        vc = os.path.join(tmp, "vs_%03d.mp4" % (j + 1))
        if not os.path.exists(vc):
            os.environ["FIGHT_REPLAY"] = g["file"]
            os.environ.pop("FIGHT_ROSTER", None)
            import importlib
            import source
            importlib.reload(source)
            m = source.load()
            keys = [f["key"] for f in m.fighters]
            sks = [f.get("skill", "") for f in m.fighters]
            lab = "第 %d 局" % (j + 1)
            fr = [CD.vs_card(keys, sks, m.stage.get("title", ""), lab, t=min(1.0, q / 18.0)) for q in range(19)]
            clip_from_frames(fr + [fr[-1]] * 56, vc)
        parts += [vc, mp]
    lst = os.path.join(tmp, "list.txt")
    with open(lst, "w", encoding="utf-8") as f:
        for p in parts:
            f.write("file '%s'\n" % p.replace("\\", "/"))
    r = subprocess.run([FFMPEG, "-y", "-loglevel", "error", "-f", "concat", "-safe", "0", "-i", lst] + ENC + ["-an", o["out"]],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    print("拼好 %s（%d 段，缺母片 %d 局）%s" % (o["out"], len(parts), len(miss), (r.stderr or "")[-300:]))
    for p in miss:
        print("缺", p)


if __name__ == "__main__":
    main()
