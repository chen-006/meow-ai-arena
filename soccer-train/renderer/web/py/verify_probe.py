# -*- coding: utf-8 -*-
r"""核对：普通 Python 里跑的导演层（假 bpy + mu.py）和 Blender 里跑出来的探针逐帧对比。
python verify_probe.py job.json probe.json [每隔几帧]
比：每人两只脚触球点世界坐标（toe）、IK 误差、根位置、判定位置；打印最大差（米）。"""
import json
import math
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import director  # noqa: E402


def main():
    job_path, probe_path = sys.argv[1], sys.argv[2]
    every = int(sys.argv[3]) if len(sys.argv) > 3 else 1
    director.install()
    import sjob
    job = sjob.load(job_path)
    E = director.Exporter(job)
    S = E.S
    rows = json.load(open(probe_path, encoding="utf-8"))
    rows = rows[::every]
    S.probe = []
    worst = dict(toe=(0, None), err=(0, None), root=(0, None), phys=(0, None))
    n = 0
    t0 = time.time()
    for r in rows:
        S.probe.clear()
        S.apply_frame(r["i"])
        q = S.probe[0]
        for p in range(4):
            a, b = r["pl"][p], q["pl"][p]
            for leg in set(a["toe"]) | set(b["toe"]):
                d = math.dist(a["toe"][leg], b["toe"][leg])
                if d > worst["toe"][0]:
                    worst["toe"] = (d, (r["i"], p, leg))
            for leg in set(a["err"]) | set(b["err"]):
                if leg in a["err"] and leg in b["err"]:
                    d = abs(a["err"][leg][0] - b["err"][leg][0])
                    if d > worst["err"][0]:
                        worst["err"] = (d, (r["i"], p, leg))
                else:
                    worst["err"] = (9, (r["i"], p, leg, "缺"))
            for k in ("root", "phys"):
                d = math.dist(a[k], b[k])
                if d > worst[k][0]:
                    worst[k] = (d, (r["i"], p))
        n += 1
    print("核对 %d 帧（%.1f 秒）" % (n, time.time() - t0))
    for k, (d, w) in worst.items():
        print("  %-5s 最大差 %.6f 米  %s" % (k, d, w))


if __name__ == "__main__":
    main()
