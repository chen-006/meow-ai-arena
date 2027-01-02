"""第二阶段个人版（一人一个程序开两辆车）的榜：python -X utf8 个人双车榜.py 赛事.json [--games 40] [--boss 20] [--cores 0-15]
所有人的个人版加三档双车陪练两两循环，Elo 尺，中档为 0；加 --boss N 再逐关打历代版本 G100a～N13（程序没有公开）。结果在 root/个人双车榜/。"""
import argparse, collections as co, concurrent.futures as cf, itertools as it, json, random, statistics as st, threading
from 公共 import *
import 实力值
p = argparse.ArgumentParser(); p.add_argument('cfg'); p.add_argument('--games', type=int, default=40); p.add_argument('--boss', type=int, default=0); p.add_argument('--cores', default='0-15'); a = p.parse_args(); C = json.loads(pathlib.Path(a.cfg).read_text(encoding='utf-8')); R = pathlib.Path(C['root']); O = R/'个人双车榜'; (O/'程序').mkdir(parents=True, exist_ok=True); (O/'回放_').mkdir(exist_ok=True); MAP = P/'tournament/maps'/C.get('maps2', '对抗_阶段二.txt'); BIN = P/'历代版本/bin'; BOSS = ['G100a', 'F2', 'T21', 'OD29', 'FP499', 'N8e', 'N13']; who = {x['code']: x['model'] for x in C['players']}
E = {}
for f in sorted((R/'收卷/阶段二/个人版').glob('*.cpp')):
    e = O/'程序'/(f.stem+'.exe'); assert build(f, e), f; E[f.stem] = e
me = list(E); E.update({n: P/f'workspace/阶段二/bots/{n}.exe' for n in ('weak', 'mid', 'strong')}); N = list(E); lo, hi = map(int, a.cores.split('-')); pool = list(range(lo, hi+1)); cv = threading.Condition()
def go(j):
    x, ex, y, ey, n, seed = j; tag = f'{x}_vs_{y}'; k = 4 if len(pool0) >= 4 else 2
    with cv: cv.wait_for(lambda: len(pool) >= k); mine = [pool.pop(0) for _ in range(k)]
    try: t = O/(tag+'.tmp'); t.unlink(missing_ok=True); arena('team', f'{x}={ex}', f'{y}={ey}', '--maps', MAP, '--games', n, '--jobs', k//2, '--seed', seed, '--cores', ','.join(map(str, mine)), '--out', t, '--replay', O/'回放_'/tag)
    finally:
        with cv: pool.extend(mine); cv.notify_all()
    r = [dict(json.loads(l), tag2=tag) for l in open(t, encoding='utf-8')]; t.unlink(); [q.update(key=f"{tag}_{q['set']}") for q in r]; return r
pool0 = list(pool)
with cf.ThreadPoolExecutor(16) as ex: rows = [r for x in ex.map(go, [(x, E[x], y, E[y], a.games, 300+i) for i, (x, y) in enumerate(it.combinations(N, 2))]) for r in x]
G = random.Random(1); pt, B = 实力值._boot(实力值.pairs(rows)[0], N, 'mid', 500, G); B = [b for b in B if b]; S = co.defaultdict(list); bad = co.Counter()
for r in rows:
    for k in (0, 1): S[r['seats'][k], r['seats'][1-k]].append(r['score'][k]); bad[r['seats'][k]] += bool(r['fault'][k])
o = sorted(N, key=lambda n: -pt[n]); L = ['# 个人双车榜', '', f'每人一个程序开两辆车，两两 {a.games} 局，换边各半。Elo 尺（差 400 分 = 10 比 1），中档双车陪练为 0，± 是 95% 误差。陪练不占名次。', '', '| 名次 | 代号 | 型号 | 实力值 | 犯规 |', '|--:|---|---|--:|--:|']; i = 0
for n in o: i += n in me; L.append(f"| {i if n in me else '—'} | {n} | {who.get(n, '陪练')} | **{实力值.pm(pt[n], 实力值.ci([b[n] for b in B], pt[n]))}** | {bad[n]} |")
L += ['', '## 两两战绩（行对列：胜-平-负）', '', '| | ' + ' | '.join(o) + ' |', '|---|' + '--:|'*len(o)] + [f'| **{x}** | ' + ' | '.join('—' if x == y else '-'.join(str(sum(v == s for v in S[x, y])) for s in (1, .5, 0)) for y in o) + ' |' for x in o]
if a.boss:
    J = [(n, E[n], b, BIN/(b+'.exe'), a.boss, 900+i) for n in N for i, b in enumerate(BOSS)]
    with cf.ThreadPoolExecutor(16) as ex: Q = {(j[0], j[2]): r for j, r in zip(J, ex.map(go, J))}
    [rows.extend(r) for r in Q.values()]; L += ['', '## 对 UP 主历代版本：得分率', '', f'双车对双车，每格 {a.boss} 局。', '', '| 代号 | ' + ' | '.join(BOSS) + ' |', '|---|' + '--:|'*len(BOSS)] + [f'| {n} | ' + ' | '.join(f"{100*st.mean(r['score'][r['seats'].index(n)] for r in Q[n, b]):.0f}%" for b in BOSS) + ' |' for n in o]
(O/'对局.jsonl').write_text('\n'.join(json.dumps(r, ensure_ascii=False) for r in rows)+'\n', encoding='utf-8'); push(O/'榜单.md', '\n'.join(L)+'\n'); push(O/'榜单.json', json.dumps([dict(name=n, elo=pt[n], ci=实力值.ci([b[n] for b in B], pt[n])) for n in o], ensure_ascii=False, indent=1)); print('\n'.join(L))
