"""第一阶段开赛：python -X utf8 阶段一.py 赛事.json。备好每席目录，同时开工，没到最早交卷时刻就停下的叫回来，到点收人收卷。"""
import json, sys, time, threading, shutil, pathlib
from 公共 import *
C = json.loads(pathlib.Path(sys.argv[1]).read_text(encoding='utf-8')); R = pathlib.Path(C['root']); MIN = C['minutes']; LEAST = C.get('least', 0); KIT = P/'workspace/阶段一'; check_roster(C['players'])
if (R/'席位').exists(): raise SystemExit('这个目录已经开过赛：' + str(R))
def seat(p):
    d = R/'席位'/p['code']; p['minutes'] = round(play_stage(p, text('阶段一_开赛', LEAST, CODE=p['code'], MINUTES=f'{MIN:g}', MIN=f'{LEAST:g}'), d, d/'clock.json', R/'日志', '阶段一', MIN, LEAST, R, '第一阶段', 'player.cpp'), 1)
    p['submitted'] = collect(d, 'player.cpp', 'checked/player.cpp', KIT/'template.cpp', R/'收卷/阶段一'/(p['code']+'.cpp')); q = rewrite_notes(p, d, R/'日志', '阶段一', 'player.cpp', d); log(R, p['code'], '收卷：', p['submitted'], {'notes.md': '有 notes', 'notes_补写.md': 'notes 是补写的'}.get(q and q.name, '没写 notes'))
    if q: (R/'收卷/说明一').mkdir(parents=True, exist_ok=True); shutil.copy(q, R/'收卷/说明一'/(p['code']+'.md'))
for p in C['players']: shutil.copytree(KIT, R/'席位'/p['code'], ignore=shutil.ignore_patterns('__pycache__', 'build', 'replays', 'checked', 'player.cpp'))
pg = Pages(R, [p['code'] for p in C['players']]); pg.start()
log(R, '开赛', len(C['players']), '人', MIN, '分钟，最早', LEAST, '分钟交卷'); T = [threading.Thread(target=seat, args=(p,)) for p in C['players']]; [t.start() for t in T]; [t.join() for t in T]; pg.stop.set(); pg.join()
for p in C['players']: p.pop('out', None); p.pop('pid', None)
push(R/'名单.json', json.dumps(C, ensure_ascii=False, indent=1)); log(R, '收卷完成')
