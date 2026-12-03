"""外卷盲测统计与方差拆分脚本（11,924 局 0 故障终版口径）。

本脚本公开外卷盲测报告（../外卷盲测终版.md）与数据文件（../../data/补算_外卷终版.json）
所用的精确计算口径：
  - 外卷 29 方（15 考生 + 14 外卷对手）分层种子重抽样 Bradley–Terry 拟合；
  - 正式榜 vs 外卷榜相关性（Spearman ρ、Kendall τ、Pearson r、线性回归 R² 与残差）；
  - “一维实力 vs 真实风格相克 vs 抽样噪声”方差拆分及对数似然偏差解释率（Deviance R²）。

用法（在 soccer-train/analysis/experiments/ 下运行，需 Python 3.9+ 和 numpy）：
  1. 干净克隆自检（无需外卷原始 11,924 局 JSONL，直接核对仓库内正式榜方差拆分与外卷汇总相关性）：
     python scripts/analyze_ext_final.py --verify-summary
  2. 若自行生成了外卷逐局合并文件（primary_11924_clean.jsonl(.gz)），可全量重算：
     python scripts/analyze_ext_final.py --ext-jsonl <外卷逐局.jsonl> --out <输出.json> [--boot 1000]
"""
from __future__ import annotations

import argparse
import gzip
import json
import math
import sys
from collections import defaultdict
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
EXP = HERE.parent
ROOT = EXP.parents[1]       # soccer-train/
REPO = ROOT.parent          # repo root
RESULTS = ROOT / 'results'
DATA = ROOT / 'analysis' / 'data'
EP8_FINAL = REPO / 'soccer' / 'results' / 'final' / 'results.json.gz'

sys.path.insert(0, str(ROOT / 'tournament'))
import bt  # noqa: E402

TRAINED_8 = ['astra', 'opus', 'neon', 'qwen', 'deepseek', 'kimi', 'glm', 'doubao']
TRAINED_CORE_6 = ['astra', 'opus', 'neon', 'qwen', 'deepseek', 'kimi']
HAND_3 = ['ctl-astra', 'ctl-neon', 'ctl-deepseek']
REFS_4 = ['ep8-team4', 'ref-sparring', 'ref-midfield', 'ref-baseline']
HAND_AND_REFS_7 = ['ctl-astra', 'ctl-neon', 'ep8-team4', 'ref-sparring', 'ctl-deepseek', 'ref-midfield', 'ref-baseline']
EXAMINEE_PLAYERS_11 = TRAINED_8 + HAND_3
EXAMINEE_ALL_15 = TRAINED_8 + HAND_3 + REFS_4

MAIN_EXT_3 = ['ext_d2_relay_cues', 'ext_cross_roster', 'ext_astra6_solo']
BOTLAB_STYLE_7 = [
    'sty_A_sniper', 'sty_B_keepaway', 'sty_C_keeper', 'sty_D_intercept',
    'sty_E_clash', 'sty_F_switcher', 'sty_G_blocker',
]
EXTREME_STYLE_4 = [
    'ext_X1_twin_bus', 'ext_X2_full_press', 'ext_X3_bank_only', 'ext_X4_tiki_keepaway',
]
ALL_EXT_14 = MAIN_EXT_3 + BOTLAB_STYLE_7 + EXTREME_STYLE_4


def load_jsonl_any(path: Path) -> list[dict]:
    opener = gzip.open if path.suffix == '.gz' else open
    with opener(path, 'rt', encoding='utf-8') as f:
        return [json.loads(line) for line in f if line.strip()]


def load_ep8_games() -> list[dict]:
    with gzip.open(EP8_FINAL, 'rt', encoding='utf-8') as f:
        data = json.load(f)
    rows = []
    for r in data['games']:
        if r['k'] < 44:
            a = r['A'] if r['A'].startswith('ref-') else 'ep8-' + r['A']
            b = r['B'] if r['B'].startswith('ref-') else 'ep8-' + r['B']
            rows.append(dict(id='ep8:' + r['id'], A=a, B=b, k=r['k'], seed=r['seed'], score=r['score'], source='ep8'))
    return rows


def spearman_rho(x, y) -> float:
    def rankdata(arr):
        order = np.argsort(arr)
        ranks = np.empty(len(arr), dtype=float)
        i = 0
        while i < len(arr):
            j = i
            while j + 1 < len(arr) and arr[order[j + 1]] == arr[order[i]]:
                j += 1
            r = 0.5 * (i + j) + 1.0
            for k in range(i, j + 1):
                ranks[order[k]] = r
            i = j + 1
        return ranks
    rx, ry = rankdata(np.asarray(x, float)), rankdata(np.asarray(y, float))
    return float(np.corrcoef(rx, ry)[0, 1])


def kendall_tau(x, y) -> float:
    x, y = list(x), list(y)
    n = len(x)
    c = d = tx = ty = 0
    for i in range(n):
        for j in range(i + 1, n):
            dx, dy = x[i] - x[j], y[i] - y[j]
            if dx == 0 and dy == 0:
                continue
            elif dx == 0:
                tx += 1
            elif dy == 0:
                ty += 1
            elif dx * dy > 0:
                c += 1
            else:
                d += 1
    denom = math.sqrt((c + d + tx) * (c + d + ty))
    return (c - d) / denom if denom > 0 else 0.0


def pearson_r(x, y) -> float:
    return float(np.corrcoef(np.asarray(x, float), np.asarray(y, float))[0, 1])


def linreg(x, y):
    x, y = np.asarray(x, float), np.asarray(y, float)
    xm, ym = x.mean(), y.mean()
    sxx = ((x - xm) ** 2).sum()
    b = ((x - xm) * (y - ym)).sum() / sxx if sxx > 0 else 0.0
    a = ym - b * xm
    yhat = a + b * x
    ss_res = ((y - yhat) ** 2).sum()
    ss_tot = ((y - ym) ** 2).sum()
    r2 = 1.0 - ss_res / ss_tot if ss_tot > 0 else 0.0
    return float(a), float(b), float(r2), yhat.tolist(), (y - yhat).tolist()


def aggregate_pairwise(rows: list[dict]) -> dict:
    stats = defaultdict(lambda: dict(w=0, d=0, l=0, gf=0, ga=0, n=0, zz=0))
    for r in rows:
        a, b = r['A'], r['B']
        sa, sb = r['score'][0], r['score'][1]
        for me, op, g1, g2 in ((a, b, sa, sb), (b, a, sb, sa)):
            s = stats[(me, op)]
            s['n'] += 1
            s['gf'] += g1
            s['ga'] += g2
            if g1 > g2:
                s['w'] += 1
            elif g1 == g2:
                s['d'] += 1
                if g1 == 0:
                    s['zz'] += 1
            else:
                s['l'] += 1
    for s in stats.values():
        n = s['n']
        s['pts'] = s['w'] + 0.5 * s['d']
        s['score_rate'] = s['pts'] / n if n else 0.0
        s['gd_avg'] = (s['gf'] - s['ga']) / n if n else 0.0
    return stats


def make_undirected_pairs(set_a, set_b, pstats):
    seen, out = set(), []
    for a in set_a:
        for b in set_b:
            if a == b:
                continue
            k = (a, b) if a < b else (b, a)
            if k in seen:
                continue
            seen.add(k)
            s = pstats.get(k)
            if s and s['n'] > 0:
                out.append((k[0], k[1], s['n'], s['pts']))
    return out


def variance_decomposition(pair_list, ratings_map) -> dict:
    obs, pred, noise_vars, res_list = [], [], [], []
    for a, b, n, pts in pair_list:
        if n <= 0 or a not in ratings_map or b not in ratings_map:
            continue
        ra, rb = ratings_map[a], ratings_map[b]
        if ra is None or rb is None:
            continue
        p_obs = pts / n
        p_hat = bt.expected(ra, rb)
        obs.append(p_obs)
        pred.append(p_hat)
        noise_vars.append(p_hat * (1.0 - p_hat) / n)
        res_list.append((a, b, n, p_obs, p_hat, p_obs - p_hat))
    obs_a, pred_a = np.asarray(obs), np.asarray(pred)
    obs_sym = np.concatenate([obs_a, 1.0 - obs_a])
    pred_sym = np.concatenate([pred_a, 1.0 - pred_a])
    ss_tot = float(np.mean((obs_sym - 0.5) ** 2))
    mse_res = float(np.mean((obs_sym - pred_sym) ** 2))
    mae_res = float(np.mean(np.abs(obs_a - pred_a)))
    rmse_res = math.sqrt(mse_res)
    avg_noise_var = float(np.mean(noise_vars))
    true_matchup_var = max(0.0, mse_res - avg_noise_var)
    r2_bt = 1.0 - mse_res / ss_tot if ss_tot > 0 else 0.0
    share_matchup = true_matchup_var / ss_tot if ss_tot > 0 else 0.0
    share_noise = min(mse_res, avg_noise_var) / ss_tot if ss_tot > 0 else 0.0

    eps = 1e-12
    ll_null = ll_bt = ll_sat = 0.0
    for a, b, n, pts in pair_list:
        if n <= 0 or a not in ratings_map or b not in ratings_map:
            continue
        p_obs = pts / n
        p_hat = min(1 - eps, max(eps, bt.expected(ratings_map[a], ratings_map[b])))
        ll_null += n * math.log(0.5)
        ll_bt += pts * math.log(p_hat) + (n - pts) * math.log(1.0 - p_hat)
        if 0 < p_obs < 1:
            ll_sat += pts * math.log(p_obs) + (n - pts) * math.log(1.0 - p_obs)
    dev_total = 2.0 * (ll_sat - ll_null)
    dev_res = 2.0 * (ll_sat - ll_bt)
    dev_r2 = 1.0 - dev_res / dev_total if dev_total > 0 else 0.0
    res_list.sort(key=lambda x: -abs(x[5]))
    return dict(
        n_pairs=len(res_list),
        pct_bt_strength=round(r2_bt * 100.0, 2),
        pct_true_matchup=round(share_matchup * 100.0, 2),
        pct_sampling_noise=round(share_noise * 100.0, 2),
        deviance_r2_pct=round(dev_r2 * 100.0, 2),
        mae_pct=round(mae_res * 100.0, 2),
        rmse_pct=round(rmse_res * 100.0, 2),
        top_residuals=[dict(a=a, b=b, n=n, obs=round(po, 4), pred=round(ph, 4), resid=round(rs, 4)) for a, b, n, po, ph, rs in res_list[:10]],
    )


def rank_subset(rows, all_names, sub_names, anchor='ref-baseline', boot=1000, seed=42):
    bt_rows = [
        dict(
            map=(r.get('suite', r.get('source', 'main')), r['k']),
            a=r['A'], b=r['B'],
            score=1.0 if r['score'][0] > r['score'][1] else 0.5 if r['score'][0] == r['score'][1] else 0.0,
        )
        for r in rows
    ]
    by_map = bt.tally(bt_rows)
    point = bt.fit(bt.merge(by_map, list(by_map)), all_names, anchor, virtual=1.0)
    order = sorted(sub_names, key=lambda n: -(point.get(n) or -1e9))
    diffs = list(zip(order, order[1:]))
    ratings, nboot, dd = bt.rate(bt_rows, all_names, anchor, boot=boot, seed=seed, virtual=1.0, diffs=diffs)
    groups = bt.tie_groups_by_diff(order, dd)
    place = {}
    pos = 1
    for gp in groups:
        for n in gp:
            place[n] = f'{pos}' if len(gp) == 1 else f'{pos}–{pos + len(gp) - 1}（并列）'
        pos += len(gp)
    return ratings, order, place, dd, nboot


def compute_pre_m4_official(off_all_rows: list[dict]) -> dict[str, float]:
    """外卷终版实验基于 MiniMax M4 补赛前的 20 方 16,456 局拟合；直接由逐局数据重算以防榜单更新后失配。"""
    pre_names = EXAMINEE_PLAYERS_11 + ['ep8-team4', 'ep8-team3', 'ep8-team5', 'ep8-team6', 'ep8-team1', 'ep8-team2',
                                       'ref-baseline', 'ref-midfield', 'ref-sparring']
    bt_rows = [
        dict(
            map=r['k'], a=r['A'], b=r['B'],
            score=1.0 if r['score'][0] > r['score'][1] else 0.5 if r['score'][0] == r['score'][1] else 0.0,
        )
        for r in off_all_rows
    ]
    by_map = bt.tally(bt_rows)
    return bt.fit(bt.merge(by_map, list(by_map)), pre_names, 'ref-baseline', virtual=1.0)


def verify_summary() -> None:
    """在干净克隆中直接验算正式榜方差拆分与外卷终版相关性汇总。"""
    off_ep13_pre = [r for r in load_jsonl_any(RESULTS / 'games.jsonl.gz') if 'minimax' not in (r['A'], r['B'])]
    off_all_rows = off_ep13_pre + load_ep8_games()
    off_ratings = compute_pre_m4_official(off_all_rows)
    off_pair_stats = aggregate_pairwise(off_all_rows)
    saved = json.loads((DATA / '补算_外卷终版.json').read_text(encoding='utf-8'))

    # 1. Verify official-league variance decomposition blocks (pre-M4 20-entrant baseline)
    off_names_20 = list(off_ratings.keys())
    checks = {
        'official_trained_8': variance_decomposition(make_undirected_pairs(TRAINED_8, TRAINED_8, off_pair_stats), off_ratings),
        'official_11_players': variance_decomposition(make_undirected_pairs(EXAMINEE_PLAYERS_11, EXAMINEE_PLAYERS_11, off_pair_stats), off_ratings),
        'official_20_all': variance_decomposition(make_undirected_pairs(off_names_20, off_names_20, off_pair_stats), off_ratings),
    }
    for key, got in checks.items():
        exp = saved['variance_decomposition'][key]
        for fld in ('pct_bt_strength', 'pct_true_matchup', 'pct_sampling_noise', 'deviance_r2_pct'):
            assert abs(got[fld] - exp[fld]) < 0.02, f'{key}.{fld}: got {got[fld]} != exp {exp[fld]}'
        print(f'[OK] 方差拆分 {key:<20s}: BT={got["pct_bt_strength"]:.2f}%, 相克={got["pct_true_matchup"]:.2f}%, 噪声={got["pct_sampling_noise"]:.2f}%, Deviance R²={got["deviance_r2_pct"]:.2f}%')

    # 2. Verify correlations computed from saved comparison_15 table
    by_id = {x['id']: x for x in saved['comparison_15']}
    for cname, ids in (('trained_8_full_bt', TRAINED_8), ('all_15_full_bt', EXAMINEE_ALL_15)):
        xs = [off_ratings[n] for n in ids]
        ys = [by_id[n]['ext_full_bt'] for n in ids]
        rho = round(spearman_rho(xs, ys), 4)
        tau = round(kendall_tau(xs, ys), 4)
        pr = round(pearson_r(xs, ys), 4)
        exp = saved['correlations'][cname]
        assert abs(rho - exp['spearman']) < 0.002 and abs(tau - exp['kendall']) < 0.002 and abs(pr - exp['pearson']) < 0.002
        print(f'[OK] 相关性 {cname:<20s}: Spearman={rho:.4f}, Kendall={tau:.4f}, Pearson={pr:.4f}')
    print('核对通过：官方内循环方差拆分与外卷相关性统计与 data/补算_外卷终版.json 完全一致。')


def main() -> None:
    if hasattr(sys.stdout, 'reconfigure'):
        try:
            sys.stdout.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description='外卷盲测 BT、相关性与方差拆分统计')
    ap.add_argument('--verify-summary', action='store_true', help='干净克隆自检：验算正式榜方差拆分与外卷汇总相关性')
    ap.add_argument('--ext-jsonl', type=Path, help='外卷 11,924 局逐局 JSONL(.gz) 路径')
    ap.add_argument('--out', type=Path, help='输出统计 JSON 路径')
    ap.add_argument('--boot', type=int, default=1000)
    args = ap.parse_args()

    if args.verify_summary or not args.ext_jsonl:
        verify_summary()
        if not args.verify_summary:
            print('提示：完整重算外卷 29 方 BT 需提供 --ext-jsonl <11,924局逐局.jsonl>（原始外卷逐局未入库，汇总结果见 ../../data/补算_外卷终版.json）。')
        return

    all_ext = load_jsonl_any(args.ext_jsonl)
    off_board = json.loads((RESULTS / '榜单.json').read_text(encoding='utf-8'))
    off_ratings = {k: v['rating'] for k, v in off_board['ratings'].items()}
    pair_stats = aggregate_pairwise(all_ext)
    names_29 = EXAMINEE_ALL_15 + ALL_EXT_14
    ext_r, ext_ord, ext_place, _, nboot = rank_subset(all_ext, names_29, EXAMINEE_ALL_15, boot=args.boot)
    ext_point_map = {k: v['rating'] for k, v in ext_r.items()}
    vd_ext = variance_decomposition(make_undirected_pairs(TRAINED_8, ALL_EXT_14, pair_stats), ext_point_map)
    xs = [off_ratings[n] for n in TRAINED_8]
    ys = [ext_point_map[n] for n in TRAINED_8]
    out = dict(
        games=len(all_ext), boot=nboot,
        ratings={n: ext_r[n] for n in ext_ord},
        places=ext_place,
        trained_8_corr=dict(spearman=round(spearman_rho(xs, ys), 4), kendall=round(kendall_tau(xs, ys), 4), pearson=round(pearson_r(xs, ys), 4)),
        variance_decomposition_trained8x14=vd_ext,
    )
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(out, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
        print(f'已写入 {args.out}')
    else:
        print(json.dumps(out, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    main()
