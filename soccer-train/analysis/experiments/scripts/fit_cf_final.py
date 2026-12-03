"""反事实 27 项官方 Bradley–Terry 重拟合与配对 bootstrap 差值 95% 区间统计脚本。

本脚本公开反事实实验报告（../反事实与消融终版.md）及数据文件（../../data/补算_反事实终版.json）
所用的精确重拟合与配对显著性检验口径：
  - 将正式评估 13,552 局中某位选手的 1,672 局替换为变体的 1,672 局；
  - 联合第 8 集终场 2,904 局共 16,456 局，使用与 tournament/score.py 完全一致的 bt.py
    做 1,000 次种子整块重抽样（seed=0）；
  - 与正式榜在同一组 1,000 次重抽样上逐次作差，得到配对 ΔBT 的 95% 区间（不含 0 判显著）。

用法（在 soccer-train/analysis/experiments/ 下运行，仅需 Python 3.9+ 标准库）：
  1. 干净克隆自检（验证官方 16,456 局基线与 results/榜单.json 一致，无需额外逐局文件）：
     python scripts/fit_cf_final.py --check-base --boot 100
  2. 对自定义反事实逐局目录重算（目录下放 <cid>_games.jsonl，每项 1,672 局）：
     python scripts/fit_cf_final.py --cf-dir <逐局目录> --out <输出.json> [--boot 1000] [--workers 4]
"""
from __future__ import annotations

import argparse
import gzip
import json
import math
import random
import sys
import time
from concurrent.futures import ProcessPoolExecutor, as_completed
from pathlib import Path

HERE = Path(__file__).resolve().parent
EXP = HERE.parent
ROOT = EXP.parents[1]        # soccer-train/
REPO = ROOT.parent           # repo root
RESULTS = ROOT / 'results'
EP8_FINAL = REPO / 'soccer' / 'results' / 'final' / 'results.json.gz'

sys.path.insert(0, str(ROOT / 'tournament'))
import bt  # noqa: E402

EP8_TEAMS = ['ep8-team4', 'ep8-team3', 'ep8-team5', 'ep8-team6', 'ep8-team1', 'ep8-team2']
REFS = ['ref-baseline', 'ref-midfield', 'ref-sparring']
TRAINED_8 = ['astra', 'opus', 'neon', 'qwen', 'deepseek', 'kimi', 'glm', 'doubao']
HAND_3 = ['ctl-astra', 'ctl-neon', 'ctl-deepseek']
PLAYERS_11 = ['astra', 'deepseek', 'doubao', 'glm', 'kimi', 'neon', 'opus', 'qwen', 'ctl-astra', 'ctl-deepseek', 'ctl-neon']

ALL_CFS = [
    ('astra_pure_nn', 'astra', 'Astra 去掉全部搜索、只交纯双神经网络'),
    ('astra_no_movesearch', 'astra', 'Astra 去掉双人联合协防/接应搜索（仅留踢球搜索）'),
    ('astra_fast64', 'astra', 'Astra 换 u0064 权重 + fast56 加速补丁（fast64）'),
    ('opus_snap120', 'opus', 'Opus 交 snap_120（v5 第 560 轮快照）'),
    ('opus_v4_4500', 'opus', 'Opus 停在 v4_4500 不续训 v5'),
    ('opus_no_sure', 'opus', 'Opus 关闭 sure_goal 纯 MLP 裸奔'),
    ('neon_snap120', 'neon', 'Neon 交 snap_120（v3_fin_m1s，不做 v3_polish 与 Mode 2）'),
    ('neon_pol_m1s', 'neon', 'Neon 留 v3_polish 权重但关掉 Mode 2 价值前瞻'),
    ('qwen_bp60k', 'qwen', '千问交参数未同步的 snap_150（bp=60000，权重与终版完全相同）'),
    ('qwen_nosym', 'qwen', '千问终版关闭 USE_SYM 镜像平均'),
    ('qwen_snap120_bp85k', 'qwen', '千问交补参 snap_120（bp=85000）'),
    ('qwen_v7_bp85k', 'qwen', '千问不加训 v8、停在 v7 末版（bp=85000）'),
    ('ds_best836', 'deepseek', 'DeepSeek 交 best836（snap_120）而非 latest'),
    ('ds_latest_f16', 'deepseek', 'DeepSeek latest 改用 FP16 导出（非 INT8）'),
    ('kimi_ppo11', 'kimi', 'Kimi 交被拒选的 ppo11 而非 ppo10a'),
    ('kimi_i8_sm', 'kimi', 'Kimi 全 INT8（snap_105）而非 l3.w 混合 FP16'),
    ('kimi_f16_nosm', 'kimi', 'Kimi 关闭 3 点局部圆周平滑'),
    ('glm_snap_045', 'glm', 'GLM 不回退 v1、留被弃 v2（snap_045）'),
    ('glm_v5_last_sure', 'glm', 'GLM 停在 108m 中断版（run5 / v5_last_sure）不跑 run6'),
    ('glm_final_no_sure', 'glm', 'GLM 终版关闭 ±6° 踢球覆盖（纯网络）'),
    ('doubao_v5', 'doubao', '豆包交被弃用的 v5 而非 v6'),
    ('doubao_v6_f16', 'doubao', '豆包终版 v6 改用 FP16 导出（196,141 字符）'),
    ('doubao_pre', 'doubao', '豆包首赛终版代入重赛终榜（对照）'),
    ('ctl_astra_v38', 'ctl-astra', '手写 Astra 交 V38 而非 V41'),
    ('ctl_neon_v18', 'ctl-neon', '手写 Neon 交 V18 而非回退 V17'),
    ('ctl_ds_v3', 'ctl-deepseek', '手写 DeepSeek 留 v3 而非微调后的终版'),
    ('ctl_ds_exp10', 'ctl-deepseek', '手写 DeepSeek 交 exp10（半道微调版）'),
]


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


def is_faulty(r: dict) -> bool:
    fs = r.get('faults') or []
    st = r.get('status') or ['ok', 'ok', 'ok', 'ok']
    return any(bool(x) for x in fs) or any(s != 'ok' for s in st)


def to_bt_rows(rows: list[dict]) -> list[dict]:
    return [
        dict(
            map=r['k'], a=r['A'], b=r['B'],
            score=1.0 if r['score'][0] > r['score'][1] else (0.5 if r['score'][0] == r['score'][1] else 0.0),
        )
        for r in rows
    ]


def compute_board_with_samples(rows: list[dict], all_names: list[str], players_11: list[str], boot: int = 1000, seed: int = 0) -> dict:
    bt_rows = to_bt_rows(rows)
    by_map = bt.tally(bt_rows)
    maps = list(by_map)
    point = bt.fit(bt.merge(by_map, maps), all_names, 'ref-baseline', virtual=1.0)
    start = {n: v / bt.SCALE for n, v in point.items() if v is not None}

    order_11 = sorted(players_11, key=lambda n: -(point.get(n) or -1e9))
    order_t8 = sorted(TRAINED_8, key=lambda n: -(point.get(n) or -1e9))
    all_diffs = list(set(zip(order_11, order_11[1:])) | set(zip(order_t8, order_t8[1:])))

    rng = random.Random(seed)
    boot_ests = []
    for _ in range(boot):
        pick = rng.choices(maps, k=len(maps))
        boot_ests.append(bt.fit(bt.merge(by_map, pick), all_names, 'ref-baseline', virtual=1.0, start=start, tol=1e-7))

    def interval(vals: list[float], v: float) -> tuple[float, float]:
        s = sorted(vals)
        if len(s) < 2:
            return v, v
        lo, hi = s[int(0.025 * (len(s) - 1))], s[int(math.ceil(0.975 * (len(s) - 1)))]
        return min(lo, v), max(hi, v)

    ratings = {}
    for n in all_names:
        v = point[n]
        lo, hi = interval([e[n] for e in boot_ests], v)
        ratings[n] = dict(rating=v, low=lo, high=hi)

    dd = {}
    for a, b in all_diffs:
        d = point[a] - point[b]
        lo, hi = interval([e[a] - e[b] for e in boot_ests], d)
        dd[(a, b)] = dict(diff=d, low=lo, high=hi)

    def make_places(ord_list: list[str]):
        groups = bt.tie_groups_by_diff(ord_list, dd)
        pl = {}
        pos = 1
        for gp in groups:
            s = f'{pos}' if len(gp) == 1 else f'{pos}–{pos + len(gp) - 1}（并列）'
            for n in gp:
                pl[n] = s
            pos += len(gp)
        return pl, groups

    place_11, groups_11 = make_places(order_11)
    place_t8, groups_t8 = make_places(order_t8)
    return dict(
        point=point, ratings=ratings, boot_ests=boot_ests,
        order_11=order_11, place_11=place_11, groups_11=groups_11,
        order_t8=order_t8, place_t8=place_t8, groups_t8=groups_t8, dd=dd,
    )


def worker_fit_one(args):
    (idx, cid, who, desc, cf_path, off_games, ep8_rows, all_names, players_11,
     off_rating_who, off_boot_who, off_place_11, off_place_t8, boot) = args
    cf_rows = load_jsonl_any(cf_path)
    expected_keys = {(r['A'], r['B'], r['k'], r['seed']) for r in off_games if who in (r['A'], r['B'])}
    cf_keys = {(r['A'], r['B'], r['k'], r['seed']) for r in cf_rows}
    if len(cf_rows) != 1672 or cf_keys != expected_keys:
        raise ValueError(f'{cid}: 局数或对阵集合不匹配（收到 {len(cf_rows)}，期望 1672）')
    faults_cnt = sum(is_faulty(r) for r in cf_rows)

    kept_off = [r for r in off_games if who not in (r['A'], r['B'])]
    all_rows = kept_off + cf_rows + ep8_rows
    cf_fit = compute_board_with_samples(all_rows, all_names, players_11, boot=boot, seed=0)

    pt_cf = cf_fit['ratings'][who]['rating']
    pt_off = off_rating_who['rating']
    delta_pt = pt_cf - pt_off
    delta_boots = sorted(cf_fit['boot_ests'][b][who] - off_boot_who[b] for b in range(boot))
    d_lo = min(delta_boots[int(0.025 * (boot - 1))], delta_pt)
    d_hi = max(delta_boots[int(math.ceil(0.975 * (boot - 1)))], delta_pt)
    sig_diff = (d_lo > 0.0) or (d_hi < 0.0)

    item = dict(
        cid=cid, replace_who=who, is_trained=(who in TRAINED_8), desc=desc,
        total_games=1672, fault_games=faults_cnt,
        official_bt=round(pt_off, 2), official_place_11=off_place_11[who],
        cf_bt=round(pt_cf, 2),
        cf_ci=[round(cf_fit['ratings'][who]['low'], 1), round(cf_fit['ratings'][who]['high'], 1)],
        cf_place_11=cf_fit['place_11'][who], cf_place_t8=cf_fit['place_t8'].get(who),
        place_11_changed=(cf_fit['place_11'][who] != off_place_11[who]),
        delta_bt=round(delta_pt, 2), delta_ci=[round(d_lo, 1), round(d_hi, 1)],
        delta_significant=sig_diff,
    )
    return idx, item


def main() -> None:
    if hasattr(sys.stdout, 'reconfigure'):
        try:
            sys.stdout.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description='反事实 27 项官方 BT 重拟合与配对 bootstrap 检验')
    ap.add_argument('--cf-dir', type=Path, help='包含 <cid>_games.jsonl(.gz) 的反事实逐局目录')
    ap.add_argument('--out', type=Path, help='输出汇总 JSON 路径')
    ap.add_argument('--boot', type=int, default=1000, help='按种子整块重抽样次数（官方 1000）')
    ap.add_argument('--workers', type=int, default=4, help='并行进程数')
    ap.add_argument('--check-base', action='store_true', help='仅验证官方 16,456 局基线拟合与 results/榜单.json 一致性')
    args = ap.parse_args()

    t0 = time.time()
    all_names = PLAYERS_11 + EP8_TEAMS + REFS
    # 反事实 27 项实验基于 MiniMax M4 补赛前的 11 席 / 20 方正式循环（13,552 局 + 第 8 集 2,904 局 = 16,456 局）
    off_games = [r for r in load_jsonl_any(RESULTS / 'games.jsonl.gz') if 'minimax' not in (r['A'], r['B'])]
    ep8_rows = load_ep8_games()
    assert len(off_games) == 13552 and sum(is_faulty(r) for r in off_games) == 0
    assert len(ep8_rows) == 2904

    off_fit = compute_board_with_samples(off_games + ep8_rows, all_names, PLAYERS_11, boot=args.boot, seed=0)
    saved_cf = json.loads((ROOT / 'analysis' / 'data' / '补算_反事实终版.json').read_text(encoding='utf-8'))
    saved_by_name = {x['name']: x['rating'] for x in saved_cf['official_board_11']}
    max_diff = max(abs(round(off_fit['ratings'][n]['rating'], 2) - saved_by_name[n]) for n in PLAYERS_11)
    print(f'补赛前 16,456 局反事实基线核对通过：最大点估计差 = {max_diff:.2e}（boot={args.boot}，耗时 {time.time()-t0:.1f}s）')
    assert max_diff <= 0.01

    if args.check_base or not args.cf_dir:
        if not args.check_base:
            print('未指定 --cf-dir；仓库未打包 27 项反事实原始逐局 JSONL（约 45,000 局），汇总结果见 ../../data/补算_反事实终版.json。')
            print('若自行跑出 <cid>_games.jsonl，可传 --cf-dir <目录> --out <结果.json> 复算。')
        return

    tasks = []
    for idx, (cid, who, desc) in enumerate(ALL_CFS):
        cand = args.cf_dir / f'{cid}_games.jsonl'
        if not cand.is_file():
            cand = args.cf_dir / f'{cid}_games.jsonl.gz'
        if not cand.is_file():
            continue
        off_boot_who = [off_fit['boot_ests'][b][who] for b in range(args.boot)]
        tasks.append((idx, cid, who, desc, cand, off_games, ep8_rows, all_names, PLAYERS_11,
                      off_fit['ratings'][who], off_boot_who, off_fit['place_11'], off_fit['place_t8'], args.boot))

    if not tasks:
        raise SystemExit(f'在 {args.cf_dir} 下未找到任何 <cid>_games.jsonl(.gz) 文件')

    results_by_idx = {}
    with ProcessPoolExecutor(max_workers=args.workers) as ex:
        futs = [ex.submit(worker_fit_one, t) for t in tasks]
        for fut in as_completed(futs):
            idx, item = fut.result()
            results_by_idx[idx] = item
            flag = '名次变化' if item['place_11_changed'] else '名次不变'
            print(f"  [{item['cid']:20s}] OFF {item['official_bt']:+7.1f} -> CF {item['cf_bt']:+7.1f} | Δ={item['delta_bt']:+6.1f} [{item['delta_ci'][0]:+6.1f}, {item['delta_ci'][1]:+6.1f}] | {flag}")

    results = [results_by_idx[i] for i in sorted(results_by_idx)]
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(dict(boot=args.boot, counterfactuals=results), ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
        print(f'已保存结果：{args.out}')


if __name__ == '__main__':
    main()
