# -*- coding: utf-8 -*-
"""复现本目录 36 局代表回放的抽法（纯享版同一套）：不挑局，只做分层随机抽样。

层 = 9 位训练选手两两组合（C(9, 2) = 36 个）：
  1. 前 8 位训练选手两两组合（28 个，按名字排序）：每组在正式评估 88 局里用 random.Random(20261202) 依次抽 1 局；
  2. 补赛新增的 MiniMax M4 对前 8 位训练选手（8 个，按对手名字排序）：每组同样用 random.Random(20261202) 依次抽 1 局（即 选局_M4.json 每组首局）。
抽样与比分和事件无关。

用法（在 soccer-train/ 下）：python replays/pick.py
只读 results/games.jsonl.gz，列出抽中的 36 局，并核对本目录的回放文件名一一对应。
回放文件本身由 workspace/arena.exe batch 按记录里的 seed 重打生成（比分与 games.jsonl 一致）。
"""
import gzip
import json
import os
import random

SEED = 20261202
TRAINED_ORIG = ["astra", "opus", "neon", "qwen", "deepseek", "kimi", "glm", "doubao"]
EXTRA = "minimax"
HERE = os.path.dirname(os.path.abspath(__file__))


def main():
    G = {}
    with gzip.open(os.path.join(HERE, "..", "results", "games.jsonl.gz"), "rt", encoding="utf-8") as f:
        for line in f:
            r = json.loads(line)
            G[r["id"]] = r

    names = sorted(TRAINED_ORIG)
    rng = random.Random(SEED)
    picks = []
    for i, x in enumerate(names):
        for y in names[i + 1:]:
            cand = sorted(g for g, r in G.items() if {r["A"], r["B"]} == {x, y})
            assert len(cand) == 88, (x, y, len(cand))
            picks.append(G[rng.choice(cand)])
    rng.shuffle(picks)

    # MiniMax M4 补赛 8 组：沿用同一批抽样种子 random.Random(20261202)，按前 8 位对手名字排序各抽 1 局
    rng_m4 = random.Random(SEED)
    picks_m4 = []
    for x in names:
        cand = sorted(g for g, r in G.items() if {r["A"], r["B"]} == {x, EXTRA})
        assert len(cand) == 88, (x, EXTRA, len(cand))
        picks_m4.append(G[rng_m4.choice(cand)])
    picks.extend(picks_m4)

    have = {n for n in os.listdir(HERE) if n.endswith(".txt")}
    miss = 0
    for n, r in enumerate(picks, 1):
        fn = "%s_vs_%s_s%d_%d比%d.txt" % (r["A"], r["B"], r["k"], r["score"][0], r["score"][1])
        ok = fn in have
        miss += not ok
        print("%2d %-28s seed=%-10d %s" % (n, r["id"], r["seed"], fn if ok else fn + "  <- 本目录没有"))
    expected = {
        "%s_vs_%s_s%d_%d比%d.txt" % (r["A"], r["B"], r["k"], r["score"][0], r["score"][1])
        for r in picks
    }
    extra_files = sorted(have - expected)
    if extra_files:
        print("目录中存在未列入抽样的多余回放：", extra_files)
    print(
        "核对通过：36 局（原 28 局 + MiniMax M4 补赛 8 局）与本目录回放一一对应"
        if (miss == 0 and not extra_files)
        else "核对失败：缺 %d 局，多余 %d 局" % (miss, len(extra_files))
    )
    if miss or extra_files:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
