"""数据分析："为什么这样配对"——分差-胜率曲线是否符合 Elo、对级克制效应有多大。

  # 从线上库副本导出现役版本之间的逐对战绩（匿名），并分析
  python -B server/rank/tests/analyze_matchups.py --db rank_copy.sqlite --export pairs.json
  # 外人复现：只用导出的 pairs.json
  python -B server/rank/tests/analyze_matchups.py --pairs pairs.json

方法（全部只用 bt.py 一个评分函数）：
1. 用全部计入的对局拟合标准 BT，得到每人分数 R。
2. 分差-胜率表：每一对按分差分档，比较"强者实际得分率"与 Elo 公式预期；再在 250～600 里找让对数似然最大的刻度 s。
3. 克制效应：每一对的实际得分率 o 与 BT 预期 p 之差，方差 = 抽样方差 p(1−p)/n + 克制造成的方差。
   克制效应在 Elo 刻度上的标准差 σ ≈ 400/ln10 × sqrt(mean[((o−p)² − p(1−p)/n) / (p(1−p))²])，
   分别用 ≥20 局和 ≥40 局的对估计。再数 ≥ 40 局的对里偏离超过 1.96 倍抽样标准误的比例（没有克制时应为 5%），
   以及"三边都 > 60%"的克制圈三角形（三边都 ≥ 10 局）。
4. 同一对打 n 局后，抽样误差 ≈ 400/ln10 × 2/√n = 347/√n 分；它降到克制效应 σ 时 n = (347/σ)²。
"""
from __future__ import annotations

import argparse
import json
import math
import os
import sqlite3
import sys
from itertools import combinations

sys.path.insert(0, os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", "..")))

from server.rank import bt  # noqa: E402
from server.rank.official_seed import load_official_h2h  # noqa: E402


def export_pairs(db_path: str) -> list[dict]:
    """线上库副本 → 现役版本之间的逐对战绩（玩家匿名成 P001…，官方 AI 用 slug）。"""
    conn = sqlite3.connect(f"file:{db_path}?mode=ro", uri=True)
    current = {r[0]: (r[1], r[2]) for r in conn.execute(
        """SELECT b.active_version_id, b.id, b.is_official FROM bots b LEFT JOIN users u ON u.id = b.user_id
           WHERE b.active_version_id IS NOT NULL AND b.status = 0 AND (b.is_official = 1 OR u.status = 0)""")}
    cells: dict[tuple[str, str], list[int]] = {}
    for v0, v1, s0 in conn.execute(
        """SELECT p.version_id, p.opp_version_id, p.score FROM matches m
           JOIN match_participants p ON p.match_id = m.id AND p.seat = 0 WHERE m.invalid_infra = 0"""):
        if v0 in current and v1 in current and v0 != v1:
            a, b, sa = (v0, v1, s0) if v0 < v1 else (v1, v0, 1 - s0)
            c = cells.setdefault((a, b), [0, 0, 0])
            c[0 if sa > 0.75 else 2 if sa < 0.25 else 1] += 1
    names, k = {}, 0
    for v in sorted(current):
        if current[v][1]:
            names[v] = v.split(":")[-1]
        else:
            k += 1
            names[v] = f"P{k:03d}"
    return [{"a": names[a], "b": names[b], "wins_a": w, "draws": d, "losses_a": l} for (a, b), (w, d, l) in sorted(cells.items())]


def analyze(online: list[dict]) -> dict:
    hist = [{"a": a.split(":")[-1], "b": b.split(":")[-1], "wins_a": w, "draws": d, "losses_a": l}
            for a, b, w, d, l in load_official_h2h()["pairs"]]
    rows = online + hist
    ids = sorted({r["a"] for r in rows} | {r["b"] for r in rows})
    fit = bt.fit(ids, {(r["a"], r["b"]): (r["wins_a"] + 0.5 * r["draws"], r["wins_a"] + r["draws"] + r["losses_a"]) for r in rows})
    R = {k: v[0] for k, v in fit.items()}

    # 2. 分差-胜率表（只用线上对局：配对和克制都是线上的事）
    bins = [(0, 50), (50, 100), (100, 150), (150, 200), (200, 300), (300, 400), (400, 10_000)]
    table = []
    for lo, hi in bins:
        g = s = e = 0.0
        for r in online:
            diff = R[r["a"]] - R[r["b"]]
            n = r["wins_a"] + r["draws"] + r["losses_a"]
            sa = r["wins_a"] + 0.5 * r["draws"]
            if diff < 0:
                diff, sa = -diff, n - sa
            if lo <= diff < hi:
                g += n
                s += sa
                e += n * bt.win_prob(diff, 0)
        if g:
            table.append({"diff": f"{lo}–{hi if hi < 10_000 else '∞'}", "games": int(g),
                          "observed": round(s / g * 100, 1), "elo_expected": round(e / g * 100, 1)})

    def loglik(scale: float) -> float:
        total = 0.0
        for r in online:
            p = 1 / (1 + 10 ** (-(R[r["a"]] - R[r["b"]]) / scale))
            p = min(max(p, 1e-9), 1 - 1e-9)
            sa = r["wins_a"] + 0.5 * r["draws"]
            n = r["wins_a"] + r["draws"] + r["losses_a"]
            total += sa * math.log(p) + (n - sa) * math.log(1 - p)
        return total
    best_scale = max(range(250, 601, 5), key=loglik)

    # 3. 克制效应：每一对的"实际得分率 − 预期"扣掉抽样方差后剩下的部分，换成 Elo 分（分别看 ≥20 局和 ≥40 局的对）
    sigma, used, z_big, z_n = {}, {}, 0, 0
    for nmin in (20, 40):
        terms = []
        for r in online:
            n = r["wins_a"] + r["draws"] + r["losses_a"]
            if n < nmin:
                continue
            p = bt.win_prob(R[r["a"]], R[r["b"]])
            obs = (r["wins_a"] + 0.5 * r["draws"]) / n
            terms.append(((obs - p) ** 2 - p * (1 - p) / n) / (p * (1 - p)) ** 2)
            if nmin == 40:
                z_n += 1
                z_big += abs(obs - p) > 1.96 * math.sqrt(p * (1 - p) / n)
        sigma[nmin] = math.sqrt(max(0.0, sum(terms) / len(terms))) * bt.SCALE if terms else 0.0
        used[nmin] = len(terms)
    score = {}
    for r in online:
        n = r["wins_a"] + r["draws"] + r["losses_a"]
        if n >= 10:
            sa = (r["wins_a"] + 0.5 * r["draws"]) / n
            score[(r["a"], r["b"])], score[(r["b"], r["a"])] = sa, 1 - sa
    nodes = sorted({x for k in score for x in k})
    tri = cyc = 0
    for x, y, z in combinations(nodes, 3):
        if (x, y) in score and (y, z) in score and (x, z) in score:
            tri += 1
            if (score[(x, y)] > 0.6 and score[(y, z)] > 0.6 and score[(z, x)] > 0.6) or \
               (score[(y, x)] > 0.6 and score[(z, y)] > 0.6 and score[(x, z)] > 0.6):
                cyc += 1
    sampling_unit = 2 * bt.SCALE
    return {
        "online_pairs": len(online), "online_games": sum(r["wins_a"] + r["draws"] + r["losses_a"] for r in online),
        "diff_vs_win_rate": table, "best_fit_scale": best_scale,
        "matchup_sd_elo_pairs_20plus": round(sigma[20], 1), "matchup_sd_elo_pairs_40plus": round(sigma[40], 1),
        "pairs_20plus": used[20],
        "pairs_40plus": z_n, "pairs_40plus_beyond_95pct": round(z_big / z_n * 100, 1) if z_n else None,
        "triangles_all_pairs_10plus": tri, "cyclic_triangles_over_60pct": cyc,
        "sampling_error_formula": f"{sampling_unit:.0f}/sqrt(n)",
        "n_where_sampling_equals_matchup": {k: round((sampling_unit / v) ** 2, 1) for k, v in sigma.items() if v},
    }


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--db")
    ap.add_argument("--pairs")
    ap.add_argument("--export")
    args = ap.parse_args()
    if args.db:
        online = export_pairs(args.db)
        if args.export:
            with open(args.export, "w", encoding="utf-8") as f:
                json.dump({"note": "现役版本之间的逐对战绩（玩家匿名），来自线上库 11-28 副本，清零重打前",
                           "pairs": online}, f, ensure_ascii=False, indent=0)
    else:
        online = json.load(open(args.pairs, encoding="utf-8"))["pairs"]
    print(json.dumps(analyze(online), ensure_ascii=False, indent=1))


if __name__ == "__main__":
    main()
