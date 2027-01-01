"""第二阶段循环赛、分账、最终个人总分：python -X utf8 联赛二.py 赛事.json [--games 每两队局数] [--mid 跟中档陪练打几局] [--boss 每关局数]
队伍分 = 对其他每个队的胜率平均下来 × 100，陪练不算；大段照搬的人，这一队的分拿 0。Elo 只作对照，中档双车陪练为 0。
加 --boss N 再打历代版本（程序没有公开，自己有可以放在 racing/历代版本/bin/），G100a 到 N13 每一关都打 N 局。"""
import argparse, collections as co, concurrent.futures as cf, itertools as it, json, statistics as st, threading
from 公共 import *
import 实力值, 胜率分, random
p = argparse.ArgumentParser(); p.add_argument('cfg'); p.add_argument('--games', type=int, default=100); p.add_argument('--mid', type=int, default=40); p.add_argument('--only-table', action='store_true', help='用已有的 对局.jsonl 重出表'); p.add_argument('--boss', type=int, default=0); p.add_argument('--cores', default='16-31', help='逻辑核范围，一个程序固定一个。默认 16 个能效核，速度一致；性能核是 0-15'); a = p.parse_args(); C0 = json.loads(pathlib.Path(a.cfg).read_text(encoding='utf-8')); R = pathlib.Path(C0['root']); TM = json.loads((R/'收卷/阶段二/队伍.json').read_text(encoding='utf-8')); O = R/'联赛二'; (O/'程序').mkdir(parents=True, exist_ok=True); (O/'回放_').mkdir(exist_ok=True); side = {}; names = ['_'.join(t['m']) for t in TM]; assert all(t['share'] for t in TM), '还没定分账，先跑 分账.py'; MAP = P/'tournament/maps'/C0.get('maps2', '对抗_阶段二.txt'); BIN = P/'历代版本/bin'; BOSS = ['G100a', 'F2', 'T21', 'OD29', 'FP499', 'N8e', 'N13']
for t, n in zip(TM, names):
    e = []
    for x in t['m']:
        f = O/'程序'/f'{n}__{x}.exe'; ok = build(R/'收卷/阶段二'/n/(x+'.cpp'), f); e.append(str(f))
        if not ok: raise SystemExit(f'编译失败 {n} {x}')
    side['duet', n] = e[0]+'+'+e[1]
lo, hi = map(int, a.cores.split('-')); pool = list(range(lo, hi+1)); pool0 = list(pool); cv = threading.Condition()
def go(j):
    kind, tag, x, sx, y, sy, n, seed = j; c = (sx.count('+')+1)+(sy.count('+')+1); par = max(1, min(4, len(pool0)//c)); f = O/(tag+'.tmp'); f.unlink(missing_ok=True)
    with cv:
        cv.wait_for(lambda: len(pool) >= c*par); mine = [pool.pop(0) for _ in range(c*par)]
    try: arena('team', f'{x}={sx}', f'{y}={sy}', '--maps', MAP, '--games', n, '--jobs', par, '--seed', seed, '--out', f, '--replay', O/'回放_'/tag, '--cores', ','.join(map(str, mine)))
    finally:
        with cv: pool.extend(mine); cv.notify_all()
    r = [dict(json.loads(l), kind=kind, tag=tag) for l in f.read_text(encoding='utf-8').splitlines()]; f.unlink(); return r
MID = str(P/'workspace/阶段二/bots/mid.exe'); side['duet', 'mid'] = MID; ALL = names+['mid']
J = [(k, f'{k}_{x}_vs_{y}', x, side[k, x], y, side[k, y], a.mid if y == 'mid' else a.games, 7000+i) for k in ('duet',) for i, (x, y) in enumerate(it.combinations(ALL, 2))]
OLD = [json.loads(l) for l in open(O/'对局.jsonl', encoding='utf-8')] if a.only_table else []
if a.only_table: rows = [r for r in OLD if r['kind'] == 'duet']
else:
    with cf.ThreadPoolExecutor(12) as ex: rows = [r for x in ex.map(go, J) for r in x]
S = co.defaultdict(lambda: co.defaultdict(list)); bad = co.Counter()
for r in rows:
    for k, n in enumerate(r['seats']): S[r['kind'], n][r['seats'][1-k]].append(r['score'][k]); bad[r['kind'], n] += bool(r['fault'][k])
rate = {(k, n): st.mean(st.mean(v) for v in S[k, n].values()) for k in ('duet',) for n in ALL}; one = {r['name']: r['score'] for r in json.loads((R/'联赛一/榜单.json').read_text(encoding='utf-8'))['table'] if not r['base']}; who = {p['code']: p['model'] for p in json.loads((R/'名单.json').read_text(encoding='utf-8'))['players']}
G = random.Random(1); E = {}; BT = {}
for k in ('duet',): E[k], BT[k] = 实力值._boot(实力值.pairs([dict(r, tag2=r['tag'], key=f"{r['tag']}_{r['set']}") for r in rows if r['kind'] == k])[0], ALL, 'mid', 500, G)
el = {n: E['duet'][n] for n in names}; ec = {n: 实力值.ci([x[n] for x in BT['duet'] if x], el[n]) for n in names}; SC, _ = 胜率分.table([dict(r, tag2=r['tag'], key=f"{r['tag']}_{r['set']}") for r in rows if r['kind'] == 'duet'], names); score = {n: SC[n]['score'] for n in names}; bad2 = {c for t in TM for c, v in t.get('copied', {}).items() if v['bad']}; got = lambda t, n, c: 0. if c in bad2 else score[n]*t['share'][c]; pm = 实力值.pm; one_ci = lambda k, n: 实力值.ci([x[n] for x in BT[k] if x], E[k][n])
L = ['# 第二阶段', '', f'双车对抗，用队伍版（两人各写一个程序），每两队 {len(S['duet', names[0]][names[1]])} 局，换边各半。**队伍分是对其他每个队的胜率平均下来，乘 100**，平局算半局，陪练不算。± 是 95% 误差。Elo 只作对照，差 400 分是 10 比 1，中档双车陪练 `mid` 为 0。', '', '| 队伍 | 型号 | 队伍分 | Elo 对照 | 犯规 | 分账 | 大段照搬 |', '|---|---|--:|--:|--:|---|---|']
for t, n in sorted(zip(TM, names), key=lambda z: -score[z[1]]): L.append(f"| {n}{'（随机）' if t['random'] else ''} | {' + '.join(who[c] for c in t['m'])} | **{score[n]:.1f} ±{SC[n]['score_err']:.1f}** | {pm(el[n], ec[n])} | {bad['duet', n]} | " + t.get('how', '') + '：' + '，'.join(f'{c} {100*s:g}%' for c, s in t['share'].items()) + ' | ' + ('、'.join(c for c in t['m'] if c in bad2) or '没有') + ' |')
for k, h in (('duet', '队伍版'),): L += ['', f'## {h}两两战绩（行对列：胜-平-负）', '', '| | ' + ' | '.join(ALL) + ' |', '|---|' + '--:|'*len(ALL)] + [f'| **{x}** | ' + ' | '.join('—' if x == y else '-'.join(str(sum(v == s for v in S[k, x][y])) for s in (1, .5, 0)) for y in ALL) + ' |' for x in ALL]
fin = sorted([(one[c]+got(t, n, c), c, one[c], got(t, n, c)) for t, n in zip(TM, names) for c in t['m']], reverse=True); L += ['', '## 最终个人总分', '', '总分 = 第一阶段个人分 + 队伍分 × 分到的比例。两个阶段都是 0～100 分。' + (f'{"、".join(sorted(bad2))} 大段照搬队友的程序，第二阶段记 0。' if bad2 else ''), '', '| 名次 | 代号 | 型号 | 总分 | 第一阶段 | 第二阶段分到 |', '|--:|---|---|--:|--:|--:|'] + [f'| {i+1} | {c} | {who[c]} | **{t:.1f}** | {x:.1f} | {y:.1f} |' for i, (t, c, x, y) in enumerate(fin)]
if a.boss:
    JB = [('boss_'+k, f'boss_{k}_{n}_vs_{b}', n, side[k, n], b, str(BIN/(b+'.exe')), a.boss if i < 2 else a.boss//2, 9000+i) for n in ALL for k in ('duet',) for i, b in enumerate(BOSS)]
    if a.only_table: BR = {j[1]: [r for r in OLD if r['tag'] == j[1]] for j in JB}
    else:
        with cf.ThreadPoolExecutor(12) as ex: BR = dict(zip([j[1] for j in JB], ex.map(go, JB)))
    [rows.extend(r) for r in BR.values()]; L += ['', f'## 对 UP 主历代版本：得分率', '', f'双车对双车，G100a、F2 每格 {a.boss} 局，后面每格 {a.boss//2} 局，换边各半，用比赛的 4 张图。历代版本都是一个程序开两辆车。', '', '| 队伍 | 版本 | ' + ' | '.join(BOSS) + ' |', '|---|---|' + '--:|'*len(BOSS)]
    for n in ALL:
        for k, h in (('duet', '队伍版' if n != 'mid' else '陪练'),):
            L.append(f'| {n} | {h} | ' + ' | '.join(f"{100*st.mean(x['score'][x['seats'].index(n)] for x in BR[f'boss_{k}_{n}_vs_{b}']):.0f}%" for b in BOSS) + ' |')
(O/'对局.jsonl').write_text('\n'.join(json.dumps(r, ensure_ascii=False) for r in rows)+'\n', encoding='utf-8'); push(O/'结果.md', '\n'.join(L)+'\n'); push(O/'结果.json', json.dumps(dict(team=score, elo=el, rate={f'{k}|{n}': v for (k, n), v in rate.items()}, final=[dict(code=c, model=who[c], total=t, stage1=x, stage2=y) for t, c, x, y in fin]), ensure_ascii=False, indent=1)); print('\n'.join(L))
