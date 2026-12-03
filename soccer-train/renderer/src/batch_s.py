# -*- coding: utf-8 -*-
r"""批量出片：任务清单一行一条 `回放 | 输出.mp4 | {job 里的其它字段，JSON，可空}`，# 开头是注释。逐条跑 make_s（续渲），
已有输出的跳过。适合放进一次性计划任务。
python batch_s.py 任务清单.txt [--samples 10] [--pct 75] [--procs 2] [--threads 4]
例：C:\...\team3-team4-s0-1.txt | C:\...\样片\x.mp4 | {"preset": "night", "opts": {"start": 60, "end": 280}}"""
import json
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_s  # noqa: E402
import sjob    # noqa: E402


def main():
    a = sys.argv[1:]
    lst = a[0]
    o = dict(samples="10", pct="75", procs="2", threads="4")
    for k in range(1, len(a) - 1, 2):
        o[a[k].lstrip("-")] = a[k + 1]
    rows = [ln.strip() for ln in open(lst, encoding="utf-8") if ln.strip() and not ln.strip().startswith("#")]
    log = os.path.splitext(lst)[0] + "_进度.log"
    for i, ln in enumerate(rows):
        parts = [x.strip() for x in ln.split("|", 2)]
        rep, out = parts[0], parts[1]
        extra = json.loads(parts[2]) if len(parts) > 2 and parts[2] else {}
        if os.path.exists(out):
            continue
        work = os.path.join(make_s.ROOT, "_work", "batch_" + os.path.splitext(os.path.basename(out))[0])
        job = dict(replay=rep)
        job.update(extra)
        jp = os.path.join(work, "job.json")
        sjob.save(job, jp)
        t0 = time.time()
        ok = make_s.run(dict(job=jp, out=out, work=work, frames=None, audio="1", **o))
        with open(log, "a", encoding="utf-8") as f:
            f.write("%s  %d/%d  %s  %s  %.0f 秒\n" % (time.strftime("%m-%d %H:%M"), i + 1, len(rows), "完成" if ok else "没出完", out, time.time() - t0))
        if not ok:
            return
    with open(os.path.splitext(lst)[0] + "_DONE.txt", "w", encoding="utf-8") as f:
        f.write("完成 %s，%d 条\n" % (time.strftime("%m-%d %H:%M"), len(rows)))


if __name__ == "__main__":
    main()
