# -*- coding: utf-8 -*-
r"""纯享版选局（12-01 第六轮）：照第 11 集纯享版 v2 的规矩——**不挑局，只做分层随机抽样**（用户 11-19："挑局犯了大忌……按照硬指标出来反而误导观众"）。
不看任何事件、结果好不好看、精彩程度；只按：
  - 单挑：按"对阵组合"分层，每个组合正好抽 --per-pair 局（默认 1，全组合覆盖），组合内随机；地图尽量均衡（同组合有多张图可选时优先抽到目前最少的图）。
  - 四人局：每位选手正好出场 --ffa-each 次（默认 = 单挑每人局数的一半，最少 2），局内随机；地图尽量均衡。
  - 胜率对照：种子 1、2、3… 依次整组抽，取**第一个"每位选手胜率偏差都不超过 --tol 个百分点"的种子**（事先定的规则，第 11 集同款；单挑看独赢率、四人看第一名率，各自找）。
  - 顺序：单挑、单挑、四人局循环；每个位置在剩下的局里随机挑，只要求和上一局不同图、不共选手（做不到就放宽）。
输入：正式赛的 results.jsonl（arena batch 的格式，可给多个），回放 g<id>.txt 在 results.jsonl 同目录（或 --replays 目录）。
python src\pure13.py <results.jsonl> [更多 results.jsonl] [--out 目录] [--per-pair 1] [--ffa-each N] [--tol 10] [--max-seed 20000]
输出：<目录>\纯享版选局.md（方案 + 胜率对照表 + 逐局表）、pick.json、清单.txt（给 batch13.py 出母片，一行一局：回放\t输出.mp4）。"""
import itertools
import json
import os
import random
import sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
MAPZ = dict(bamboo="竹林", bridge="断桥", dojo="道场", rooftop="屋顶", dock="码头", tower="高塔", arena4="演武场", temple4="古寺", harbor4="港口")


def load(paths, replays=None):
    G = []
    for p in paths:
        d = replays or os.path.dirname(os.path.abspath(p))
        for line in open(p, encoding="utf-8"):
            line = line.strip()
            if not line:
                continue
            r = json.loads(line)
            names = [q["name"] for q in sorted(r["players"], key=lambda q: q["seat"])]
            ranks = {q["name"]: q.get("rank", 0) for q in r["players"]}
            win = None
            if r["mode"] == 0:
                win = names[r["winner"]] if r.get("winner", -1) is not None and r.get("winner", -1) >= 0 else None
            else:
                firsts = [n for n, k in ranks.items() if k == 1]
                win = firsts[0] if len(firsts) == 1 else None
            G.append(dict(id=r["id"], file=os.path.join(d, "g%d.txt" % r["id"]), map=r["map"], mode=r["mode"], names=names, ranks=ranks,
                          win=win, firsts=[n for n, k in ranks.items() if k == 1], steps=r.get("steps", 0), reason=r.get("reason", "")))
    return G


def rate(games, mode):
    """每人：单挑独赢率；四人第一名率（并列第一都算）。"""
    n, w = Counter(), Counter()
    for g in games:
        for nm in g["names"]:
            n[nm] += 1
            if (mode == 0 and g["win"] == nm) or (mode == 1 and nm in g["firsts"]):
                w[nm] += 1
    return {k: 100.0 * w[k] / n[k] for k in n}, n


def pick_duels(G, seed, per_pair):
    rng = random.Random(seed)
    by = defaultdict(list)
    for g in G:
        by[tuple(sorted(g["names"]))].append(g)
    mapc = Counter()
    out = []
    pairs = sorted(by)
    rng.shuffle(pairs)
    for pr in pairs:
        cand = list(by[pr])
        rng.shuffle(cand)
        for _ in range(min(per_pair, len(cand))):
            cand.sort(key=lambda g: mapc[g["map"]])          # 稳定排序：同样少的图之间保持随机顺序
            lo = mapc[cand[0]["map"]]
            pool = [g for g in cand if mapc[g["map"]] == lo]
            g = rng.choice(pool)
            cand.remove(g)
            out.append(g)
            mapc[g["map"]] += 1
    return out


def pick_ffa(G, seed, each, tries=400):
    rng = random.Random(seed)
    players = sorted({n for g in G for n in g["names"]})
    best = None
    for _ in range(tries):
        cand = list(G)
        rng.shuffle(cand)
        cnt, mapc, out = Counter(), Counter(), []
        progress = True
        while progress:
            progress = False
            cand.sort(key=lambda g: (mapc[g["map"]], sum(cnt[n] for n in g["names"])))
            for g in cand:
                if all(cnt[n] < each for n in g["names"]):
                    out.append(g)
                    cand.remove(g)
                    for n in g["names"]:
                        cnt[n] += 1
                    mapc[g["map"]] += 1
                    progress = True
                    break
        short = sum(each - cnt[p] for p in players)
        if best is None or short < best[0]:
            best = (short, out)
        if short == 0:
            break
    return best[1], best[0]


def order(duels, ffas, seed):
    rng = random.Random(seed * 7 + 1)
    D, F = list(duels), list(ffas)
    seq, prev = [], None
    pat = 0
    while D or F:
        want = F if (pat % 3 == 2 and F) or not D else D
        pat += 1
        ok = [g for g in want if prev is None or (g["map"] != prev["map"] and not set(g["names"]) & set(prev["names"]))]
        if not ok:
            ok = [g for g in want if prev is None or not set(g["names"]) & set(prev["names"])] or want
        g = rng.choice(ok)
        want.remove(g)
        seq.append(g)
        prev = g
    return seq


def main():
    a = sys.argv[1:]
    files, o = [], dict(out=os.path.join(ROOT, "样片", "纯享版"), per_pair="1", ffa_each="", tol="10", max_seed="20000", replays="")
    k = 0
    while k < len(a):
        if a[k].startswith("--"):
            o[a[k][2:].replace("-", "_")] = a[k + 1]
            k += 2
        else:
            files.append(a[k])
            k += 1
    G = load(files, o["replays"] or None)
    duel_all = [g for g in G if g["mode"] == 0]
    ffa_all = [g for g in G if g["mode"] == 1]
    tol = float(o["tol"])
    true_d, _ = rate(duel_all, 0)
    true_f, _ = rate(ffa_all, 1)
    per_pair = int(o["per_pair"])
    players = sorted({n for g in duel_all for n in g["names"]} | {n for g in ffa_all for n in g["names"]})
    duels, sd = [], None
    if duel_all:
        for seed in range(1, int(o["max_seed"]) + 1):
            dd = pick_duels(duel_all, seed, per_pair)
            r, _ = rate(dd, 0)
            if max(abs(r[p] - true_d[p]) for p in r) <= tol:
                duels, sd = dd, seed
                break
        if not duels:
            duels, sd = pick_duels(duel_all, 1, per_pair), "1（没有种子满足偏差要求）"
    each = int(o["ffa_each"]) if o["ffa_each"] else max(2, (len(players) - 1) * per_pair // 2)
    ffas, sf, short = [], None, 0
    if ffa_all:
        for seed in range(1, int(o["max_seed"]) // 20 + 1):
            ff, short = pick_ffa(ffa_all, seed, each, tries=60)
            r, _ = rate(ff, 1)
            if short == 0 and max(abs(r[p] - true_f[p]) for p in r) <= tol:
                ffas, sf = ff, seed
                break
        if not ffas:
            ffas, short = pick_ffa(ffa_all, 1, each)
            sf = "1（没有种子满足偏差要求）"
    seq = order(duels, ffas, 1)
    os.makedirs(o["out"], exist_ok=True)
    json.dump([dict(id=g["id"], file=g["file"], map=g["map"], mode=g["mode"], names=g["names"], win=g["win"]) for g in seq],
              open(os.path.join(o["out"], "pick.json"), "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    with open(os.path.join(o["out"], "清单.txt"), "w", encoding="utf-8") as f:
        for j, g in enumerate(seq):
            f.write("%s\t%s\n" % (g["file"], os.path.join(o["out"], "母片", "%03d_g%d.mp4" % (j + 1, g["id"]))))
    rd, _ = rate(duels, 0)
    rf, nf = rate(ffas, 1)
    sec = sum(g["steps"] / 30.0 + 6 for g in seq)
    L = ["# 纯享版选局（分层随机抽样，%d 局）\n" % len(seq), "## 方案\n",
         "- **不挑局**：不看事件、不看结果好不好看，只按对阵组合分层、各图均衡、局内随机（第 11 集纯享版 v2 同款规矩）。",
         "- 单挑：%d 个组合，每个组合 %d 局，共 %d 局；种子 %s（第一个每人独赢率偏差 ≤ %.0f 个百分点的种子）。" % (
             len({tuple(sorted(g['names'])) for g in duel_all}), per_pair, len(duels), sd, tol),
         "- 四人局：每位出场 %d 次，共 %d 局%s；种子 %s。" % (each, len(ffas), "（还差 %d 人次凑不齐）" % short if short else "", sf),
         "- 地图：单挑 %s；四人 %s。" % (dict(Counter(MAPZ.get(g['map'], g['map']) for g in duels)), dict(Counter(MAPZ.get(g['map'], g['map']) for g in ffas))),
         "- 顺序：单挑、单挑、四人循环；相邻局不同图、不共选手（做不到才放宽）。",
         "- 预计 %.1f 分钟（比赛画面按回放步数 + 每局约 6 秒的对阵卡、开场和收尾估）。\n" % (sec / 60),
         "## 胜率对照（%%）：全部正式对局 vs 抽中的局\n", "| 选手 | 单挑 全部 | 单挑 抽中 | 偏差 | 四人第一 全部 | 四人第一 抽中 | 偏差 | 四人出场 |", "|---|---|---|---|---|---|---|---|"]
    for p in players:
        L.append("| %s | %s | %s | %s | %s | %s | %s | %d |" % (
            p, "%.1f" % true_d[p] if p in true_d else "—", "%.1f" % rd[p] if p in rd else "—",
            "%+.1f" % (rd[p] - true_d[p]) if p in rd and p in true_d else "—",
            "%.1f" % true_f[p] if p in true_f else "—", "%.1f" % rf[p] if p in rf else "—",
            "%+.1f" % (rf[p] - true_f[p]) if p in rf and p in true_f else "—", nf.get(p, 0)))
    L += ["", "## 逐局表\n", "| 序 | 回放 | 对阵 | 形式 · 地图 | 结果 | 秒数 |", "|---|---|---|---|---|---|"]
    for j, g in enumerate(seq):
        res = ("%s 赢" % g["win"]) if g["mode"] == 0 and g["win"] else ("%s 第一" % "、".join(g["firsts"]) if g["mode"] == 1 else "平局")
        L.append("| %d | g%d.txt | %s | %s · %s | %s | %.0f |" % (j + 1, g["id"], " / ".join(g["names"]), "单挑" if g["mode"] == 0 else "四人",
                                                             MAPZ.get(g["map"], g["map"]), res, g["steps"] / 30.0))
    open(os.path.join(o["out"], "纯享版选局.md"), "w", encoding="utf-8").write("\n".join(L) + "\n")
    print("单挑 %d 局（种子 %s），四人 %d 局（种子 %s），共 %d 局，约 %.1f 分钟 → %s" % (len(duels), sd, len(ffas), sf, len(seq), sec / 60, o["out"]))


if __name__ == "__main__":
    main()
