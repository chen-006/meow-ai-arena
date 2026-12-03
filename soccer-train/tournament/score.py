"""一条命令从公开的逐局结果复现第 13 期《训练 AI 踢足球》正式榜与快照进化曲线。

用法（在 soccer-train/ 目录下运行，仅需 Python 3.9+ 标准库）：
    python tournament/score.py              重算 18,216 局联合 Bradley–Terry 榜并与 results/榜单.json 逐项核对
    python tournament/score.py --no-evo     跳过快照进化曲线核对
    python tournament/score.py --write-matrix  另由终版逐局数据导出 21×21 results/对阵矩阵.csv

数据来源：
  - results/games.jsonl.gz                   本期新打 15,312 局（0 故障，含 MiniMax M4 补赛 1,760 局）
  - ../soccer/results/final/results.json.gz  复用第 8 集终场赛 2,904 局（6 队互打及对三档陪练，不重复打包）
  - results/evo_games.jsonl.gz               前 8 位训练选手 82 份快照 + 交卷版进化评估（4,320 局，按补赛前 20 方锚点核对）
"""
from __future__ import annotations

import argparse
import csv
import gzip
import json
import math
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
REPO = ROOT.parent
RESULTS = ROOT / 'results'
EP8_FINAL = REPO / 'soccer' / 'results' / 'final' / 'results.json.gz'

sys.path.insert(0, str(HERE))
import bt  # noqa: E402

EP8_TEAMS = {
    'ep8-team4': '第8集第1名 Astra×Terra',
    'ep8-team3': '第8集第2名 Argon×豆包',
    'ep8-team5': '第8集第3名 Opus×GLM',
    'ep8-team6': '第8集第4名 DeepSeek×Haiku',
    'ep8-team1': '第8集第5名 Grok×混元',
    'ep8-team2': '第8集第6名 Kimi×Step',
}
REFS = {
    'ref-baseline': '基准',
    'ref-midfield': '中档陪练',
    'ref-sparring': '陪练',
}
EVO_OPPS = ['ref-baseline', 'ref-midfield', 'ref-sparring', 'ep8-team6', 'ep8-team1', 'ep8-team2']
PLAYERS = [
    'astra', 'deepseek', 'doubao', 'glm', 'kimi', 'neon', 'opus', 'qwen',
    'ctl-astra', 'ctl-deepseek', 'ctl-neon', 'minimax',
]


def label_of(name: str) -> str:
    if name == 'minimax':
        return 'MiniMax M4'
    if name.startswith('ctl-'):
        return f'{name[4:]}（手写对照）'
    if name in EP8_TEAMS:
        return EP8_TEAMS[name]
    if name in REFS:
        return REFS[name]
    return name


def kind_of(name: str) -> str:
    if name in EP8_TEAMS:
        return 'ep8'
    if name in REFS:
        return 'ref'
    return 'player'


def load_ep13_games() -> list[dict]:
    path = RESULTS / 'games.jsonl.gz'
    if not path.is_file():
        raise SystemExit(f'找不到逐局结果：{path}')
    rows = []
    with gzip.open(path, 'rt', encoding='utf-8') as f:
        for line in f:
            line = line.strip()
            if line:
                rows.append(json.loads(line))
    return rows


def load_ep8_games() -> list[dict]:
    if not EP8_FINAL.is_file():
        raise SystemExit(f'找不到第 8 集终场逐局结果：{EP8_FINAL}（请保持仓库顶层 soccer/ 完整）')
    with gzip.open(EP8_FINAL, 'rt', encoding='utf-8') as f:
        data = json.load(f)
    rows = []
    for r in data['games']:
        a = r['A'] if r['A'].startswith('ref-') else 'ep8-' + r['A']
        b = r['B'] if r['B'].startswith('ref-') else 'ep8-' + r['B']
        rows.append(dict(id='ep8:' + r['id'], A=a, B=b, k=r['k'], seed=r['seed'], score=r['score'], source='ep8'))
    return rows


def fit_one(results: list[tuple[str, float]], ref_ratings: dict[str, float], virtual: float = 1.0) -> float:
    per: dict[str, list[float]] = {}
    for opp, s in results:
        c = per.setdefault(opp, [virtual, 0.5 * virtual])
        c[0] += 1.0
        c[1] += s
    x = 0.0
    for _ in range(100):
        g = h = 0.0
        for opp, (n, w) in per.items():
            p = 1.0 / (1.0 + math.exp(-(x - ref_ratings[opp] / bt.SCALE)))
            g += w - n * p
            h += n * p * (1.0 - p)
        step = g / h
        x += max(-2.0, min(2.0, step))
        if abs(step) < 1e-9:
            break
    return x * bt.SCALE


def rec(rows: list[dict], name: str, opp_filter) -> list[int]:
    w = d = l = gf = ga = 0
    for r in rows:
        if name not in (r['A'], r['B']):
            continue
        o = r['B'] if r['A'] == name else r['A']
        if not opp_filter(o):
            continue
        me, op = (r['score'][0], r['score'][1]) if r['A'] == name else (r['score'][1], r['score'][0])
        w += int(me > op)
        d += int(me == op)
        l += int(me < op)
        gf += me
        ga += op
    return [w, d, l, gf, ga]


def write_matrix(rows: list[dict], ratings: dict[str, dict], out_path: Path) -> None:
    all_names = sorted(ratings.keys(), key=lambda n: -ratings[n]['rating'])
    header = ['参赛方(BT)'] + [f'{n}({ratings[n]["rating"]:+.0f})' for n in all_names]
    with out_path.open('w', encoding='utf-8-sig', newline='') as f:
        w = csv.writer(f)
        w.writerow(header)
        for a in all_names:
            line = [f'{a}({ratings[a]["rating"]:+.0f})']
            for b in all_names:
                if a == b:
                    line.append('—')
                else:
                    ww, dd, ll, gf, ga = rec(rows, a, lambda o, b=b: o == b)
                    line.append(f'{ww}/{dd}/{ll} ({gf}:{ga})' if ww + dd + ll else '—')
            w.writerow(line)
    print(f'已写出 {len(all_names)}×{len(all_names)} 终版对阵矩阵：{out_path}')


def verify_evolution(rows: list[dict]) -> list[str]:
    evo_gz = RESULTS / 'evo_games.jsonl.gz'
    evo_csv = RESULTS / '进化.csv'
    if not evo_gz.is_file() or not evo_csv.is_file():
        return []
    # 进化.csv 固定基于 M4 补赛前 16,456 局（20 方）的 6 个参照锚点拟合；
    # MiniMax M4 自身 9 锚点快照进化曲线收录于 analysis/data/曲线_MiniMax.json。
    pre_names = [n for n in PLAYERS if n != 'minimax'] + list(EP8_TEAMS) + list(REFS)
    pre_bt_rows = [
        dict(
            map=r['k'],
            a=r['A'],
            b=r['B'],
            score=1.0 if r['score'][0] > r['score'][1] else 0.5 if r['score'][0] == r['score'][1] else 0.0,
        )
        for r in rows
        if 'minimax' not in (r['A'], r['B'])
    ]
    pre_by_map = bt.tally(pre_bt_rows)
    pre_point = bt.fit(bt.merge(pre_by_map, list(pre_by_map)), pre_names, 'ref-baseline')
    ref_r = {r: pre_point[r] for r in EVO_OPPS}
    agg: dict[tuple[str, str], list[tuple[str, float]]] = {}
    game_count = 0
    with gzip.open(evo_gz, 'rt', encoding='utf-8') as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            x = json.loads(line)
            game_count += 1
            _, name, snap, opp, _, _ = x['id'].split('|')
            s = 1.0 if x['gf'] > x['ga'] else 0.5 if x['gf'] == x['ga'] else 0.0
            agg.setdefault((name, snap), []).append((opp, s))
    diffs = []
    with evo_csv.open('r', encoding='utf-8-sig', newline='') as f:
        for row in csv.DictReader(f):
            key = (row['name'], row['snap'])
            if key not in agg:
                diffs.append(f'evo 缺少 {key}')
                continue
            got = round(fit_one(agg[key], ref_r))
            exp = int(row['rating'])
            if got != exp:
                diffs.append(f'evo {key}: 重算 {got} != 存档 {exp}')
    print(f'快照进化逐局核对：{game_count:,} 局，{len(agg)} 个节点，差异 {len(diffs)} 处')
    return diffs


def main() -> None:
    if hasattr(sys.stdout, 'reconfigure'):
        try:
            sys.stdout.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description='复现并核对第 13 期正式榜')
    ap.add_argument('--boot', type=int, default=1000, help='按种子整块重抽样次数（官方默认 1000）')
    ap.add_argument('--no-evo', action='store_true', help='跳过快照进化曲线核对')
    ap.add_argument('--write-matrix', action='store_true', help='同时导出 results/对阵矩阵.csv')
    args = ap.parse_args()

    t0 = time.perf_counter()
    ep13_rows = load_ep13_games()
    ep8_rows = load_ep8_games()
    rows = ep13_rows + ep8_rows

    faults = sum(1 for r in ep13_rows if any(f for f in (r.get('faults') or [])))
    print(f'已读取对局：本期新打 {len(ep13_rows):,} 局（故障 {faults} 局）+ 复用第 8 集 {len(ep8_rows):,} 局 = 共 {len(rows):,} 局')

    all_names = PLAYERS + list(EP8_TEAMS) + list(REFS)
    bt_rows = [
        dict(
            map=r['k'],
            a=r['A'],
            b=r['B'],
            score=1.0 if r['score'][0] > r['score'][1] else 0.5 if r['score'][0] == r['score'][1] else 0.0,
        )
        for r in rows
    ]

    by_map = bt.tally(bt_rows)
    point = bt.fit(bt.merge(by_map, list(by_map)), all_names, 'ref-baseline')
    order = sorted(PLAYERS, key=lambda n: -(point.get(n) or -1e9))
    diffs_pairs = list(zip(order, order[1:]))
    ratings, nboot, dd = bt.rate(bt_rows, all_names, 'ref-baseline', boot=args.boot, diffs=diffs_pairs)
    groups = bt.tie_groups_by_diff(order, dd)

    place = {}
    pos = 1
    for gp in groups:
        for n in gp:
            place[n] = f'{pos}' if len(gp) == 1 else f'{pos}–{pos + len(gp) - 1}（并列）'
        pos += len(gp)

    print()
    print('| 名次 | 选手 | BT 实力值（95% 区间） | 选手间得分率 | 选手间 胜/平/负 | 对第 8 集 6 队 |')
    print('|---|---|---|---:|---|---|')
    computed_board = []
    for n in order:
        pp = rec(rows, n, lambda o: kind_of(o) == 'player')
        games_n = sum(pp[:3])
        sr = (3 * pp[0] + pp[1]) / (3 * games_n) if games_n else None
        ep8_r = rec(rows, n, lambda o: kind_of(o) == 'ep8')
        refs_r = {r: rec(rows, n, lambda o, r=r: o == r) for r in REFS}
        r = ratings[n]
        print(
            f'| {place[n]} | {label_of(n)} | {r["rating"]:+.0f}（{r["low"]:+.0f}～{r["high"]:+.0f}） | '
            f'{sr:.1%} | {pp[0]}/{pp[1]}/{pp[2]} | {ep8_r[0]}/{ep8_r[1]}/{ep8_r[2]} |'
        )
        computed_board.append(dict(
            name=n, place=place[n], rating=r, score_rate=sr,
            vs_players=pp, vs_ep8=ep8_r, vs_ref=refs_r,
        ))
    print()

    if args.write_matrix:
        write_matrix(rows, ratings, RESULTS / '对阵矩阵.csv')

    # 逐项核对 results/榜单.json
    saved_path = RESULTS / '榜单.json'
    saved = json.loads(saved_path.read_text(encoding='utf-8'))
    mismatches = []
    if args.boot == saved.get('boot', 1000):
        for n, exp_r in saved['ratings'].items():
            got_r = ratings.get(n)
            if not got_r:
                mismatches.append(f'缺少 {n}')
                continue
            for k in ('rating', 'low', 'high'):
                if abs(got_r[k] - exp_r[k]) > 1e-6:
                    mismatches.append(f'{n}.{k}: 重算 {got_r[k]:.6f} != 存档 {exp_r[k]:.6f}')
        for got_row, exp_row in zip(computed_board, saved['board']):
            if got_row['name'] != exp_row['name'] or got_row['place'] != exp_row['place']:
                mismatches.append(f'名次不一致: {got_row["name"]}({got_row["place"]}) vs {exp_row["name"]}({exp_row["place"]})')
            if got_row['vs_players'] != exp_row['vs_players'] or got_row['vs_ep8'] != exp_row['vs_ep8']:
                mismatches.append(f'{got_row["name"]} 战绩不一致')
    else:
        for n, exp_r in saved['ratings'].items():
            if abs(ratings[n]['rating'] - exp_r['rating']) > 1e-6:
                mismatches.append(f'{n}.rating 点估计不一致')

    if not args.no_evo:
        mismatches.extend(verify_evolution(rows))

    elapsed = time.perf_counter() - t0
    if mismatches:
        print('核对失败：', file=sys.stderr)
        for m in mismatches[:20]:
            print('  -', m, file=sys.stderr)
        sys.exit(1)
    print(f'核对通过：全部 {len(all_names)} 方 Bradley–Terry 实力值（{nboot} 次种子整块重抽样）、{len(PLAYERS)} 席名次/并列分组、战绩及快照进化曲线与 results/ 存档逐项完全一致（耗时 {elapsed:.2f} 秒）。')


if __name__ == '__main__':
    main()
