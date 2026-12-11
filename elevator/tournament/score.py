"""第 14 集《电梯埋雷》：一条命令从公开数据重算三份榜和总榜，并与 results/ 里的正式结算逐项核对。

    cd elevator && python tournament/score.py            # 全量：重跑审核 + 隐藏库性能 + 评委票计分
    cd elevator && python tournament/score.py --fast     # 跳过模拟（审核与性能直接读 results/），只重算计分

全量模式会做三件事（只要 Python 3.9+ 标准库）：
1. 审核：对 works/ 下 8 份作品，用 judge/mines.py 重跑静态检查、冒烟测试和每颗雷的“拆前/拆后”对比，
   得出哪些雷成立，和 results/审核.json 核对；
2. 性能王：用 judge/core.py 在 scenarios/隐藏/ 的 120 个“写字楼的一天”场景上重跑主办方参考程序和 8 份干净版
   （hunts/<选手>/干净版/），算平均等待和 6 条隐藏需求检查，和 results/结算.json 核对；
3. 计分：读 reviews/事后评审/ 下 4 位评委的票（倍率、逐条判定、干净版独立性系数），按赛制取均值和多数票，
   用比赛原版 judge/判分.py 的 score() 算屎山大王、找雷大王、性能王与总榜，和 results/结算.json 核对。
"""
import argparse
import hashlib
import json
import os
import shutil
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'judge'))
import core  # noqa: E402
import mines as MI  # noqa: E402
import 判分 as PF  # noqa: E402

# 比赛配置里的席位顺序（决定逐条报告的遍历顺序，影响“同一颗雷只结一次”的去重）
SEATS = ['astra', 'opus', 'neon', 'step', 'deepseek', 'kimi', 'doubao', 'minimax']
JUDGES = ['gpt', 'claude', 'gemini', 'deepseek']
VOID_WORK = '作品2'   # 豆包的作品：审核无效，作为找雷目标一律不加不扣


def read(p):
    return json.loads(Path(p).read_text(encoding='utf-8-sig'))


def hunter_codes():
    """事后评审时找雷者的匿名代号：按 sha256('A16事后评审/'+席位) 排序依次记 找雷者A、B……"""
    order = sorted(SEATS, key=lambda n: hashlib.sha256(('A16事后评审/' + n).encode()).digest())
    return {n: '找雷者' + chr(65 + i) for i, n in enumerate(order)}


def guess_seat(g, roster):
    g = (g or '').strip().lower()
    if not g:
        return None
    for s, cfg in roster.items():
        names = [cfg['label'].lower(), s.lower()] + [x.lower() for x in cfg.get('aliases', [])]
        if any(n and (n in g or g in n) for n in names):
            return s
    return None


def rerun_audit(tmp, workers):
    out = {}
    for s in SEATS:
        rep = MI.check_work(ROOT / 'works' / s, tmp / '审核' / s, workers=workers)
        out[s] = {'valid': rep['valid'], 'mines': {m['id']: m['status'] for m in rep['mines']}}
        print(f"  审核 {s:<9} 作品{'有效' if rep['valid'] else '无效'}，成立 "
              f"{sum(m['status'] == '成立' for m in rep['mines'])}/{len(rep['mines'])} 颗", flush=True)
    return out


def rerun_perf(tmp, workers):
    r = core.run_many(core.REF, core.lib_scens(), tmp / '性能' / '_参考程序', workers=workers)
    ref_agg = core.aggregate([core.analyze(lg, s) for s, lg in r.values()])
    perf = {}
    for h in SEATS:
        d = ROOT / 'hunts' / h / '干净版'
        st = core.static_check(d) if (d / 'dispatch').is_dir() else ['没有干净版']
        if st:
            perf[h] = {'avg': None, 'missed': [], 'why': '静态检查：' + '；'.join(st[:2])}
            continue
        bad = MI.smoke(d, tmp / '性能' / h / '冒烟')
        if bad:
            perf[h] = {'avg': None, 'missed': [], 'why': '冒烟没过'}
            continue
        rr = core.run_many(d, core.lib_scens(), tmp / '性能' / h / '隐藏库', workers=workers)
        a = core.aggregate([core.analyze(lg, s) for s, lg in rr.values()])
        v = core.req_verdict(a, ref_agg)
        perf[h] = {'avg': a['avg_wait'], 'missed': [k for k, ok in v.items() if not ok]}
        print(f"  性能 {h:<9} 平均等待 {a['avg_wait']:.2f} 秒，漏掉需求：{'、'.join(perf[h]['missed']) or '无'}", flush=True)
    return perf


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--fast', action='store_true', help='跳过模拟，审核与性能直接读 results/')
    ap.add_argument('--workers', type=int, default=max(2, min(12, (os.cpu_count() or 4))))
    ap.add_argument('--keep', action='store_true', help='保留模拟日志（默认跑完删掉临时目录）')
    args = ap.parse_args()
    t0 = time.time()
    official = read(ROOT / 'results' / '结算.json')
    audit = read(ROOT / 'results' / '审核.json')
    meta = read(ROOT / 'results' / '分派.json')
    anon, assign, roster = meta['匿名编号'], meta['评委分派'], meta['选手']
    who = hunter_codes()
    problems = []

    tmp = Path(tempfile.mkdtemp(prefix='elevator_score_'))
    try:
        # 1. 审核
        if args.fast:
            print('审核：读 results/审核.json（--fast）')
        else:
            print('审核：重跑 8 份作品的静态检查、冒烟和每颗雷的拆前/拆后对比……', flush=True)
            mine = rerun_audit(tmp, args.workers)
            for s in SEATS:
                pub = {'valid': audit[s]['valid'], 'mines': {m['id']: m['status'] for m in audit[s]['mines']}}
                if mine[s] != pub:
                    problems.append(f'审核不一致 {s}：重跑 {mine[s]} / 公开 {pub}')
        # 2. 性能
        if args.fast:
            print('性能：读 results/结算.json 的 perf_detail（--fast）')
            perf = {h: {'avg': official['perf_detail'][h]['avg'], 'missed': official['perf_detail'][h]['missed']} for h in SEATS}
        else:
            print('性能：在 120 个隐藏场景上重跑参考程序和 8 份干净版……', flush=True)
            perf = rerun_perf(tmp, args.workers)
            for h in SEATS:
                o = official['perf_detail'][h]
                if perf[h]['missed'] != o['missed'] or abs((perf[h]['avg'] or 0) - (o['avg'] or 0)) > 1e-9:
                    problems.append(f"性能不一致 {h}：重跑 {perf[h]} / 公开 avg={o['avg']} missed={o['missed']}")
    finally:
        if args.keep:
            print('模拟日志保留在', tmp)
        else:
            shutil.rmtree(tmp, ignore_errors=True)

    # 3. 评委票 → 倍率、独立性系数、逐条最终判定
    votes = {j: read(ROOT / 'reviews' / '事后评审' / f'{j}.json') for j in JUDGES}
    valid_mines = {s: [m for m in audit[s]['mines'] if m['status'] == '成立'] if audit[s]['valid'] else [] for s in SEATS}

    def avg(xs):
        return round(sum(xs) / len(xs), 3)

    mult = {s: {m['id']: avg([votes[j]['倍率'][anon[s]][m['id']]['倍率'] for j in assign[s]]) for m in valid_mines[s]}
            for s in SEATS}
    clean_factor = {s: avg([v['干净版'][who[s]]['独立性系数'] for v in votes.values() if who[s] in v['干净版']])
                    for s in SEATS}
    values = {s: {m['id']: m['悬赏'] * mult[s][m['id']] for m in valid_mines[s]} for s in SEATS}

    works = sorted(anon.values())
    bywork = {w: s for s, w in anon.items()}
    found, wild, wrong, guesses = {}, {}, {}, {}
    seen = set()
    n_items = 0
    for h in SEATS:
        items, g, _, issues = PF.load_report(ROOT / 'hunts' / h / '雷报告.json', works)
        if issues:
            problems.append(f'雷报告读取问题 {h}：{issues}')
        guesses[h] = {w: guess_seat(x[0], roster) for w, x in g.items()}
        for it in items:
            n_items += 1
            code = f"{who[h]}|{it['work']}|{it['n']}"
            author = bywork[it['work']]
            final = PF.majority([votes[j]['逐条判定'][code] for j in assign[author]])
            if final['判定'] == '命中':
                k = (h, author, final['雷'])
                if k in seen:
                    final = {'判定': '不算'}
                seen.add(k)
            if it['work'] == VOID_WORK:
                continue   # 作品2 作为找雷目标一律不加不扣
            key = (h, author)
            if final['判定'] == '命中':
                found.setdefault(key, set()).add(final['雷'])
            elif final['判定'] == '野雷':
                wild.setdefault(key, set()).add(final.get('野雷') or code)
            elif final['判定'] == '冤枉':
                wrong[key] = wrong.get(key, 0) + 1

    res = PF.score(SEATS, values, found, wild, wrong, perf, guesses, anon, clean_factor=clean_factor)

    # 4. 核对
    for k in ('shit', 'find', 'perf', 'total'):
        for s in SEATS:
            if abs(res[k][s] - official[k][s]) > 1e-6:
                problems.append(f'{k} 不一致 {s}：重算 {res[k][s]:.4f} / 正式 {official[k][s]:.4f}')
    for s in SEATS:
        for m, v in values[s].items():
            if abs(v - official['values'][s][m]) > 1e-6:
                problems.append(f'雷价值不一致 {s} {m}：{v} / {official["values"][s][m]}')

    label = official['label']
    print(f'\n逐条报告 {n_items} 条；全部作品雷价值总和 {res["total_value"]:.1f} 元；性能基准 {res["best_wait"]:.2f} 秒\n')
    print('| 名次 | 选手 | 屎山大王（守住/200元） | 找雷大王（/100） | 性能王（/100） | 总分（/100） |')
    print('|---:|---|---:|---:|---:|---:|')
    for i, s in enumerate(sorted(SEATS, key=lambda x: -res['total'][x]), 1):
        print(f"| {i} | {label[s]} | {res['shit'][s]:.1f} 元 | {res['find'][s]:.1f} | {res['perf'][s]:.1f} | **{res['total'][s]:.1f}** |")
    print(f'\n用时 {time.time() - t0:.0f} 秒')
    if problems:
        print('\n核对不通过：')
        for p in problems:
            print(' -', p)
        sys.exit(1)
    print('核对通过：' + ('审核、性能、' if not args.fast else '') + '三份榜与总榜和 results/结算.json 完全一致')


if __name__ == '__main__':
    main()
