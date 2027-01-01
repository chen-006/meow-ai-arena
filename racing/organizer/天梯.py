"""所有程序两两循环赛，出一张 Elo 天梯：python -X utf8 天梯.py 单车|双车 <输出目录> [--base 80]
每对都打 base 局。算分跟往期一样，用 bt.py（实力值.py），每对 1 局虚拟平局。每对换边各半，用比赛图。
一个程序固定一个逻辑核，同一局的程序只在同一类核上（性能核 0-15 或能效核 16-31）。中途停了再跑会接着打。
默认打三档陪练和八家的参赛程序；--list 清单.json 换成自己的，比如给自己的历代版本排个榜。"""
import argparse, collections as co, concurrent.futures as cf, itertools as it, json, random, statistics as st, threading, time, zlib
from 公共 import *
import 实力值
p = argparse.ArgumentParser(); p.add_argument('kind', choices=['单车', '双车']); p.add_argument('out'); p.add_argument('--base', type=int, default=80); p.add_argument('--cores', default='0-15,16-31'); p.add_argument('--only-table', action='store_true'); p.add_argument('--list', help='程序清单 json'); a = p.parse_args(); O = pathlib.Path(a.out); (O/'程序').mkdir(parents=True, exist_ok=True); (O/'局').mkdir(exist_ok=True)
E = {}      # 名字 → 程序；默认是三档陪练加八家的参赛程序，--list 换成自己的清单 {"名字": "a.cpp" 或 "a.cpp+b.cpp"}
stage = '阶段一' if a.kind == '单车' else '阶段二'
for n in ('weak', 'mid', 'strong'): E[n] = P/f'workspace/{stage}/bots/{n}.exe'
SRC = json.loads(pathlib.Path(a.list).read_text(encoding='utf-8')) if a.list else {p['code']: P/'bots'/p['dir']/('stage1.cpp' if a.kind == '单车' else 'stage2_solo.cpp') for p in json.loads((P/'results/选手.json').read_text(encoding='utf-8'))['players']}
for n, q in SRC.items():
    e = []
    for k, x in enumerate(str(q).split('+')): f = O/'程序'/f'{n}_{k}.exe'; assert build(x, f), f'{x} 编译失败'; e.append(str(f))
    E[n] = '+'.join(e)
mode = 'duel' if a.kind == '单车' else 'team'; need = lambda n: str(E[n]).count('+') + 1
pools = [list(range(int(x.split('-')[0]), int(x.split('-')[1])+1)) for x in a.cores.split(',')]; cv = threading.Condition(); done = [0]
def play(j):
    x, y, tag, n, seed = j; f = O/'局'/(tag+'.jsonl')
    if f.exists() and len(f.read_text(encoding='utf-8').splitlines()) == n: return
    c = need(x)+need(y); k = c*2
    with cv:
        cv.wait_for(lambda: any(len(q) >= k for q in pools)); q = max(pools, key=len); mine = [q.pop(0) for _ in range(k)]
    try: t = O/'局'/(tag+'.tmp'); t.unlink(missing_ok=True); arena(mode, f'{x}={E[x]}', f'{y}={E[y]}', '--maps', P/'tournament/maps/对抗_比赛.txt', '--games', n, '--jobs', 2, '--seed', seed, '--cores', ','.join(map(str, mine)), '--out', t); os.replace(t, f)
    finally:
        with cv: q.extend(mine); done[0] += 1; print(f"{time.strftime('%H:%M:%S')} {done[0]} {tag}", flush=True); cv.notify_all()
def rows():
    R = []
    for f in sorted((O/'局').glob('*.jsonl')):
        for l in open(f, encoding='utf-8'):
            r = json.loads(l)
            if not set(r['seats']) <= set(E): continue
            r['tag2'] = '_vs_'.join(sorted(r['seats'])); r['key'] = f"{f.stem}_{r['set']}"; R.append(r)
    return R
PR = list(it.combinations(E, 2))
if not a.only_table:
    J = [(x, y, f'{x}_vs_{y}_a', a.base, 100+zlib.crc32(f'{x} {y}'.encode())%900000) for x, y in PR]; random.Random(1).shuffle(J)      # 种子跟着对子走，名单变了也不变
    with cf.ThreadPoolExecutor(16) as ex: list(ex.map(play, J))
R = rows(); N = list(E); G = random.Random(3); pt, B = 实力值._boot(实力值.pairs(R)[0], N, 'mid', 400, G); B = [b for b in B if b]; S = co.defaultdict(list); X = co.Counter(); [(S[r['seats'][k], r['seats'][1-k]].append(r['score'][k]), X.update({r['seats'][k]: bool(r['fault'][k])})) for r in R for k in (0, 1)]
o = sorted(N, key=lambda n: -pt[n]); out = [dict(name=n, elo=pt[n], ci=实力值.ci([b[n] for b in B], pt[n]), games=sum(len(S[n, m]) for m in N), fault=X[n]) for n in o]
L = [f'# {a.kind}天梯', '', f'{len(R)} 局，每对至少 {min(len(S[x, y]) for x, y in PR)} 局，换边各半。Elo 尺，中档为 0，± 是 95% 误差。', '', '| 名次 | 程序 | 天梯分 | 局数 | 犯规 | 对下一名的胜率 |', '|--:|---|--:|--:|--:|--:|']
for i, r in enumerate(out): d = S[o[i], o[i+1]] if i+1 < len(o) else []; L.append(f"| {i+1} | {r['name']} | **{实力值.pm(r['elo'], r['ci'])}** | {r['games']} | {r['fault']} | {f'{100*st.mean(d):.0f}%（{len(d)} 局）' if d else '—'} |")
L += ['', '## 得分率矩阵（行对列，%）', '', '| | ' + ' | '.join(o) + ' |', '|---|' + '--:|'*len(o)] + [f'| **{x}** | ' + ' | '.join('—' if x == y else f'{100*st.mean(S[x, y]):.0f}' for y in o) + ' |' for x in o]
(O/'天梯.md').write_text('\n'.join(L)+'\n', encoding='utf-8'); (O/'天梯.json').write_text(json.dumps(out, ensure_ascii=False, indent=1), encoding='utf-8'); print('\n'.join(L))
