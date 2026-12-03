# -*- coding: utf-8 -*-
"""复现本目录 28 局代表回放的抽法（纯享版同一套）：不挑局，只做分层随机抽样。

层 = 8 位训练选手两两组合（28 个，按名字排序）；每个组合在正式评估的 44 种子 × 2 换边 = 88 局里
用 random.Random(20261202) 依次随机抽 1 局，不看比分和事件；抽完再用同一个抽样器打乱播放顺序。

用法（在 soccer-train/ 下）：python replays/pick.py
只读 results/games.jsonl.gz，列出抽中的 28 局，并核对本目录的回放文件名一一对应。
回放文件本身由 workspace/arena.exe batch 按记录里的 seed 重打生成（比分与 games.jsonl 一致）。
"""
import gzip
import json
import os
import random

SEED = 20261202
TRAINED = ["astra", "opus", "neon", "qwen", "deepseek", "kimi", "glm", "doubao"]
HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    G = {}
    with gzip.open(os.path.join(HERE, "..", "results", "games.jsonl.gz"), "rt", encoding="utf-8") as f:
        for line in f:
            r = json.loads(line)
            G[r["id"]] = r
    rng = random.Random(SEED)
    names = sorted(TRAINED)
    picks = []
    for i, x in enumerate(names):
        for y in names[i + 1:]:
            cand = sorted(g for g, r in G.items() if {r["A"], r["B"]} == {x, y})
            assert len(cand) == 88, (x, y, len(cand))
            picks.append(G[rng.choice(cand)])
    rng.shuffle(picks)
    have = {n for n in os.listdir(HERE) if n.endswith(".txt")}
    miss = 0
    for n, r in enumerate(picks, 1):
        fn = "%s_vs_%s_s%d_%d比%d.txt" % (r["A"], r["B"], r["k"], r["score"][0], r["score"][1])
        ok = fn in have
        miss += not ok
        print("%2d %-28s seed=%-10d %s" % (n, r["id"], r["seed"], fn if ok else fn + "  <- 本目录没有"))
    print("核对通过：28 局与本目录回放一一对应" if miss == 0 else "有 %d 局对不上" % miss)


if __name__ == "__main__":
    main()
