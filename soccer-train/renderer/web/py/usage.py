# -*- coding: utf-8 -*-
"""占用采样：python usage.py 输出.csv -- 命令 ...
自己起这条命令，每秒记一次：整机 CPU%、可用内存、GPU 占用，以及这条命令整棵进程树（python / 无头 Chrome / ffmpeg）
合计的 CPU（占整机的百分比，和"几个线程打满"可换算：32 线程机器上 3.1% ≈ 1 个线程）与内存。结束时打印汇总。"""
import csv
import subprocess
import sys
import time

import psutil


def main():
    out = sys.argv[1]
    cmd = sys.argv[sys.argv.index("--") + 1:]
    p = subprocess.Popen(cmd)
    root = psutil.Process(p.pid)
    ncpu = psutil.cpu_count()
    rows = []
    seen = {}
    t0 = time.time()
    with open(out, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["t", "cpu_total", "tree_cpu", "tree_threads_eq", "tree_mem_gb", "mem_avail_gb", "gpu"])
        while p.poll() is None:
            try:
                kids = [root] + root.children(recursive=True)
            except psutil.NoSuchProcess:
                break
            for k in kids:
                if k.pid not in seen:
                    seen[k.pid] = k
                    try:
                        k.cpu_percent(None)
                    except Exception:
                        pass
            tot = psutil.cpu_percent(1.0)
            c = m = 0.0
            for pid, k in list(seen.items()):
                try:
                    c += k.cpu_percent(None)
                    m += k.memory_info().rss / 2 ** 30
                except Exception:
                    seen.pop(pid, None)
            try:
                g = subprocess.run(["nvidia-smi", "--query-gpu=utilization.gpu", "--format=csv,noheader,nounits"], capture_output=True,
                                   text=True, timeout=5).stdout.strip()
            except Exception:
                g = ""
            r = [round(time.time() - t0), tot, round(c / ncpu, 1), round(c / 100, 2), round(m, 2),
                 round(psutil.virtual_memory().available / 2 ** 30, 1), g]
            rows.append(r)
            w.writerow(r)
            f.flush()
    if rows:
        import statistics as st
        tc = [r[3] for r in rows]
        mm = [r[4] for r in rows]
        gg = [float(r[6]) for r in rows if r[6]]
        print("USAGE 用时 %.0f 秒；本任务 CPU 平均 %.1f 线程、峰值 %.1f 线程；内存峰值 %.1f GB；整机 GPU 平均 %.0f%%、峰值 %.0f%%" % (
            time.time() - t0, st.mean(tc), max(tc), max(mm), st.mean(gg) if gg else -1, max(gg) if gg else -1), flush=True)
    sys.exit(p.returncode)


if __name__ == "__main__":
    main()
