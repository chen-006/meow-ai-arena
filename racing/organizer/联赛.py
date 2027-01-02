"""第一阶段联赛和榜单：python -X utf8 联赛.py <收卷目录> <输出目录> [--duel 每两人局数] [--ffa 每人多人局数] [--cars 6] [--w 0.6] [--only-table]
收卷目录里一人一个 代号.cpp。输出：每局一行的 jsonl、全部回放、榜单.md、榜单.json。"""
import argparse, collections as co, itertools as it, json, pathlib, random, statistics as st, subprocess as sp, concurrent.futures as cf, time
from 公共 import *
import 实力值, 胜率分
def table(rows, names, w, base):
    """实力值榜，加两两矩阵"""
    zero = base if base in names else None; R = 实力值.rate(rows, names, zero, w); D = co.defaultdict(list); FD = co.defaultdict(list); X = {n: co.Counter() for n in names}
    for r in rows:
        for k, n in enumerate(r['seats']):
            X[n]['犯规'] += bool(r['fault'][k]); X[n]['超时回合'] += r['late'][k]; X[n][r['mode']+'局'] += 1; X[n][r['mode']+'冲线'] += r['finish'][k]; X[n]['多人第一'] += r['mode'] == 'ffa' and r['rank'][k] == 1
            for j, m in enumerate(r['seats']):
                if j != k: (D if r['mode'] == 'duel' else FD)[n, m].append(1 if r['rank'][k] < r['rank'][j] else .5 if r['rank'][k] == r['rank'][j] else 0)
    who = [n for n in names if n != base]; S, B = 胜率分.table(rows, who, w)
    for r in R: r.update({**X[r['name']], **S.get(r['name'], {})}, base=r['name'] == base)
    P = sorted((r for r in R if not r['base']), key=lambda r: -r['score']); R = P + [r for r in R if r['base']]; h = lambda v, q: sorted(v)[int(q*(len(v)-1))]
    for a, b in zip(P, P[1:]): v = [x[a['name']]-x[b['name']] for x in B]; b['tie_score'] = h(v, .025) <= 0
    o = [r['name'] for r in R]; return R, {n: {m: [sum(s == v for s in D[n, m]) for v in (1, .5, 0)] for m in o if m != n} for n in o}, {n: {m: st.mean(FD[n, m]) if FD[n, m] else None for m in o if m != n} for n in o}
def markdown(out, M, A, w, note=''):
    """给选手看的榜单：第一阶段个人分按胜率算，陪练只列出来作参照"""
    o = [r['name'] for r in out]
    L = ['# 第一阶段榜单', '', note, '', f'**第一阶段个人分 = 1v1 分 × {w:g} + 多人分 × {1-w:g}，满分 100。**1v1 分是对每个对手的胜率平均下来；多人分是排在每个对手前面的比例平均下来。平局算半局。中档陪练 `mid` 也上场，跟它打的不算分。± 是 95% 误差。', '', '| 名次 | 代号 | 个人分 | 1v1 分 | 多人分 | 多人第一 | 1v1 冲线 | 多人冲线 | 犯规局 |', '|--:|---|--:|--:|--:|--:|--:|--:|--:|']; i = 0
    for r in out:
        i += not r['base']; L.append(f"| {'—' if r['base'] else i} | {r['name']}{'（陪练）' if r['base'] else ''} | {'—' if r['base'] else '**%.1f ±%.1f**' % (r['score'], r['score_err'])} | {'—' if r['base'] else '%.1f' % r['duel_rate']} | {'—' if r['base'] or r['ffa_rate'] is None else '%.1f' % r['ffa_rate']} | {r.get('多人第一', 0)} | {r.get('duel冲线', 0)}/{r.get('duel局', 0)} | {r.get('ffa冲线', 0)}/{r.get('ffa局', 0)} | {r.get('犯规', 0)} |")
    P = [r for r in out if not r['base']]; t = [f"{a['name']} 和 {b['name']}" for a, b in zip(P, P[1:]) if b.get('tie_score')]; L += ['', '差距在误差内的相邻两名：' + ('、'.join(t) or '没有') + '。']
    H = '| | ' + ' | '.join(o) + ' |\n|---|' + '--:|'*len(o); L += ['', '## 1v1 胜负矩阵（行对列：胜-平-负）', '', H] + [f'| **{n}** | ' + ' | '.join('—' if n == m else '-'.join(map(str, M[n][m])) for m in o) + ' |' for n in o]
    L += ['', '## 多人赛里谁排在谁前面（行在列前的比例）', '', H] + [f'| **{n}** | ' + ' | '.join('—' if n == m or A[n][m] is None else f'{100*A[n][m]:.0f}%' for m in o) + ' |' for n in o]
    return '\n'.join(L) + '\n'
def elo_md(out):
    pm = 实力值.pm; return '\n'.join(['# 第一阶段 Elo 对照（主办方看，不发给选手，不计分）', '', '差 400 分就是 10 比 1，中档陪练是 0。拿来跟以前几轮、跟天梯比。', '', '| 代号 | 合计 | 1v1 | 多人 |', '|---|--:|--:|--:|'] + [f"| {r['name']} | {pm(r['elo'], r['elo_ci'])} | {pm(r['duel'], r['duel_ci'])} | {pm(r['ffa'], r['ffa_ci'])} |" for r in sorted(out, key=lambda r: -r['elo'])]) + '\n'
def read(d): return [json.loads(l) for l in (d/'对局.jsonl').read_text(encoding='utf-8').splitlines()]
def main():
    p = argparse.ArgumentParser(); p.add_argument('src'); p.add_argument('out'); p.add_argument('--duel', type=int, default=24); p.add_argument('--ffa', type=int, default=36); p.add_argument('--cars', type=int, default=6); p.add_argument('--w', type=float, default=.6); p.add_argument('--seed', type=int, default=20261229); p.add_argument('--cpu', type=int, default=20, help='同时最多占几个核'); p.add_argument('--cores', help='只用这些逻辑核，一个程序固定一个，如 0-15（本机 0～15 是性能核，16～31 是能效核）。正式出成绩用这个'); p.add_argument('--only-table', action='store_true'); p.add_argument('--base', default='mid', help='这个陪练也参加全部比赛，不占名次、不算分，只给 Elo 对照当零点；写 none 不要'); a = p.parse_args(); O = pathlib.Path(a.out); O.mkdir(parents=True, exist_ok=True); J = O/'对局.jsonl'
    if not a.only_table:
        B = O/'程序'; B.mkdir(exist_ok=True); names = []; src = sorted(pathlib.Path(a.src).glob('*.cpp')) + []
        for f in src:
            if build(f, B/(f.stem+'.exe')): names.append(f.stem)
            else: print('编译失败', f)
        if a.base != 'none': shutil.copy(P/f'workspace/阶段一/bots/{a.base}.exe', B/f'{a.base}.exe'); names.append(a.base)
        J.unlink(missing_ok=True); R = random.Random(a.seed); jobs = []; T = time.time(); a.cpu = max(a.cpu, a.cars)      # 至少放得下一桌
        for i, (x, y) in enumerate(it.combinations(names, 2)): jobs.append((2, 'duel', f'd_{x}_{y}', [x, y], a.duel, a.seed+i))
        C = min(a.cars, len(names)); need = a.ffa*len(names); cnt = co.Counter(); k = 0            # 每桌座位轮换一整圈；总让上场少的先上，人不够整除时多打几局补平
        while C > 2 and (min(cnt[n] for n in names) < a.ffa or len({cnt[n] for n in names}) > 1):      # 每人场次完全一样才停
            t = sorted(names, key=lambda n: (cnt[n], R.random()))[:C]; cnt.update({n: 2*C for n in t}); jobs.append((C, 'ffa', f'f_{k:03d}', t, 2*C, a.seed+1000+k)); k += 1      # 一桌 2 圈：原图一圈、镜像一圈
        import threading; pool = [y for x in a.cores.split(',') for y in (range(int(x.split('-')[0]), int(x.split('-')[-1])+1))] if a.cores else list(range(a.cpu)); assert len(pool) >= C, '核不够坐一桌'; cv = threading.Condition()
        def go(j):
            c, mode, tag, who, n, seed = j; k = c*max(1, min(2, len(pool)//c))
            with cv:
                cv.wait_for(lambda: len(pool) >= k); mine = [pool.pop(0) for _ in range(k)]
            try:
                (O/(tag+'.tmp')).unlink(missing_ok=True)  # referee appends; restarting must not keep old games
                arena(mode, *[f'{x}={B/(x+".exe")}' for x in who], '--maps', P/('tournament/maps/对抗_比赛.txt' if mode == 'duel' else 'tournament/maps/多人_比赛.txt'), '--games', n, '--jobs', k//c, '--seed', seed, '--out', O/(tag+'.tmp'), '--replay', O/'回放_'/tag, *(['--cores', ','.join(map(str, mine))] if a.cores else []), *(['--mirror'] if mode == 'ffa' else []))
            finally:
                with cv: pool.extend(mine); cv.notify_all()
        (O/'回放_').mkdir(exist_ok=True)
        with cf.ThreadPoolExecutor(a.cpu) as ex: list(ex.map(go, jobs))
        with open(J, 'w', encoding='utf-8') as f:
            for _, mode, tag, who, n, seed in jobs:
                t = O/(tag+'.tmp')
                for l in sorted(t.read_text(encoding='utf-8').splitlines(), key=lambda l: json.loads(l)['game']): r = json.loads(l); r['key'] = f"{tag}_{r['set']}"; r['replay'] = f'回放_/{tag}/{r["game"]:04d}_' + '_'.join(r['seats']) + '.json'; f.write(json.dumps(r, ensure_ascii=False)+'\n')
                t.unlink()
        print(f'{len(jobs)} 组，用时 {time.time()-T:.0f} 秒')
    rows = read(O); names = sorted({n for r in rows for n in r['seats']}); out, M, A = table(rows, names, a.w, a.base)
    s = markdown(out, M, A, a.w, f"1v1 {sum(r['mode']=='duel' for r in rows)} 局，多人 {sum(r['mode']=='ffa' for r in rows)} 局，每局回放在 `回放_\\`。")
    (O/'Elo对照.md').write_text(elo_md(out), encoding='utf-8'); (O/'榜单.md').write_text(s, encoding='utf-8'); (O/'榜单.json').write_text(json.dumps(dict(w=a.w, table=out, matrix=M, ahead=A), ensure_ascii=False, indent=1), encoding='utf-8'); print(s)
if __name__ == '__main__': main()
