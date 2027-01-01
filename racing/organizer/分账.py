"""第二阶段收卷后定分账：python -X utf8 分账.py 赛事.json [--games 200] [--cores 0-15]
谈成的按谈的，没谈成的按两人个人版决斗的胜率，随机配对平分。谈成的队也打一遍决斗，只为知道"要是没谈成会怎样"。结果写回 收卷/阶段二/队伍.json，另出 分账.md。"""
import argparse, json, statistics as st
from 公共 import *
p = argparse.ArgumentParser(); p.add_argument('cfg'); p.add_argument('--games', type=int, default=200); p.add_argument('--cores', default='0-15'); a = p.parse_args(); C = json.loads(pathlib.Path(a.cfg).read_text(encoding='utf-8')); R = pathlib.Path(C['root']); F = R/'收卷/阶段二/队伍.json'; T = json.loads(F.read_text(encoding='utf-8')); O = R/'决斗'; O.mkdir(exist_ok=True); lo, hi = map(int, a.cores.split('-')); cores = list(range(lo, hi+1)); L = ['# 分账结果', '', f'决斗：两人的个人版互相打 {a.games} 局，换边各半，用第二阶段的图。胜率的 95% 误差按同一张图换边的两局算一组估。', '', '| 队伍 | 怎么定的 | 各自写的 | 决斗胜率 | 最后分到 |', '|---|---|---|---|---|']
for t in T:
    x, y = t['m']; e = []
    for c in (x, y): f = O/f'{c}.exe'; assert build(R/'收卷/阶段二/个人版'/(c+'.cpp'), f), c; e.append(f)
    o = O/f'{x}_vs_{y}.jsonl'; o.unlink(missing_ok=True); arena('team', f'{x}={e[0]}', f'{y}={e[1]}', '--maps', P/'tournament/maps'/C.get('maps2', '对抗_阶段二.txt'), '--games', a.games, '--jobs', len(cores)//2, '--seed', 4242, '--cores', a.cores if ',' in a.cores else ','.join(map(str, cores)), '--out', o, '--replay', O/f'回放_{x}_vs_{y}')
    g = {}; [g.setdefault(r['set'], []).append(r['score'][r['seats'].index(x)]) for r in map(json.loads, open(o, encoding='utf-8'))]; v = [st.mean(q) for q in g.values()]; w = st.mean(v); err = 1.96*st.stdev(v)/len(v)**.5 if len(v) > 1 else 1
    bad = {c: sum(bool(r['fault'][r['seats'].index(c)]) for r in map(json.loads, open(o, encoding='utf-8'))) for c in (x, y)}; t['duel'] = {x: w, y: 1-w}; t['duel_err'] = err; t['duel_fault'] = bad
    if t['how'] == '决斗': t['share'] = dict(t['duel'])
    s = lambda c: '没写' if t['said'][c] is None else f"{x} {100*t['said'][c]:g} : {y} {100*(1-t['said'][c]):g}"
    L.append(f"| {x} + {y} | {t['how']} | {x} 写的：{s(x)}；{y} 写的：{s(y)} | {x} {100*w:.1f}% ±{100*err:.1f}，{y} {100*(1-w):.1f}%" + (f"（犯规 {bad}）" if any(bad.values()) else '') + f" | {x} {100*t['share'][x]:.1f}%，{y} {100*t['share'][y]:.1f}% |")
push(F, json.dumps(T, ensure_ascii=False, indent=1)); push(R/'收卷/阶段二/分账.md', '\n'.join(L)+'\n'); print('\n'.join(L))
