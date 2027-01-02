"""第二阶段开赛：python -X utf8 阶段二.py 赛事.json [分钟]。每席在自己目录的 stage2/ 里接着干，队友的 duo/ 同步成自己这边只读的 mate/，到点收卷（程序、分账），再查代码来源。"""
import json, shutil, sys, threading, time
from 公共 import *
import 查来源
C0 = json.loads(pathlib.Path(sys.argv[1]).read_text(encoding='utf-8')); R = pathlib.Path(C0['root']); C = json.loads((R/'名单.json').read_text(encoding='utf-8')); PL = {p['code']: p for p in C['players']}; MIN = float(sys.argv[2]) if len(sys.argv) > 2 else C0.get('minutes2', 25); Z = json.loads((R/'组队/结果.json').read_text(encoding='utf-8')); OUT = R/'收卷/阶段二'; OUT.mkdir(parents=True, exist_ok=True)
KIT = P/'workspace/阶段二'; AL = Z['alias']; check_roster(C['players'])
TALK = bool(C0.get('talk_only')); led = Ledger(time.time() + MIN*60); led.start(); TS = []; sync = []      # TALK：只谈分账，不写程序
for t in Z['teams']:
    a, b = t['m']; tid = a + '_' + b; h = {}
    for k, c in enumerate(t['m']):
        d = R/'席位'/c/'stage2'; shutil.copytree(KIT, d, ignore=shutil.ignore_patterns('__pycache__', 'build', 'replays', 'me.json', 'player.cpp', 'my_solo.cpp', 'checked', 'duo', 'mate', 'chat', *(('*.cpp', '*.hpp', '*.exe', 'bots', 'maps', 'match.py', 'build.py', 'replay.py', 'viewer.html', 'README.md', '回放格式.md', '示例*') if TALK else ())))
        if not TALK: shutil.copy(P/'workspace/阶段一/RULES.md', d/'RULES_阶段一.md'); shutil.copy(next(x for x in (R/'席位'/c/'player.cpp', R/'收卷/阶段一'/(c+'.cpp')) if x.exists()), d/'my_stage1.cpp')
        for q in ('chat',) if TALK else ('duo', 'mate', 'chat'): (d/q).mkdir()
        push(d/'me.json', json.dumps(dict(code=AL[c], mate=AL[t['m'][1-k]], car=k, random_team=t['random'])))
        h[c] = d
    s = Mirror([q for c, m in ((a, b), (b, a)) for q in [(AL[c], h[c]/'chat', h[m]/'chat', AL[c]+'.jsonl')] + ([] if TALK else [(AL[c], h[c]/'duo', h[m]/'mate', None)])], R/'改动记录'/tid); s.start(); sync.append((s, t))
cl = CodeLog(R, list(PL)); cl.once(first=True); cl.start()
def seat(c, mate, car, rnd):
    n = Z['notes'].get(c); x = text('阶段二_只谈分账' if TALK else '阶段二_开赛', C0.get('least2', 0), MID_SPLIT='**怎么分**：你们是随机配对，队伍分固定平分，不用写分账，也不决斗。' if rnd else text(f"中场/{C0.get('mid', '戊')}_分账"), CODE=AL[c], MATE=AL[mate], CAR=car, SOLO='分账没谈成时，靠它跟队友决斗来分' if not rnd else '你们是随机配对，固定平分，用不着决斗', MINUTES=f'{MIN:g}', MIN=f"{C0.get('least2', 0):g}", HOW='随机配对，队伍分固定平分，不谈也不决斗' if rnd else '你们互相选中的', NEWS='公聊最后一轮的发言：\n' + Z['public'] + '\n' + ('\n只告诉你一个人：' + '；'.join(n) + '。\n' if n else ''))
    PL[c]['_env'] = led.seat(c, rnd); play_stage(PL[c], x, R/'席位'/c, R/'席位'/c/'stage2/clock.json', R/'日志', '阶段二', MIN, C0.get('least2', 0), R, '第二阶段', 'duo/player.cpp、my_solo.cpp、你的分账', cont=True, extend=lambda e: led.ends.__setitem__(c, e))
for t in Z['teams']:
    for k, c in enumerate(t['m']): TS.append(threading.Thread(target=seat, args=(c, t['m'][1-k], k, t['random'])))
pg = Pages(R, list(PL)); pg.start(); [t.start() for t in TS]; [t.join() for t in TS]; pg.stop.set(); pg.join(); cl.stop.set(); cl.join(); res = []
for s, t in sync:
    s.stop.set(); s.join(); d = OUT/'_'.join(t['m']); d.mkdir(exist_ok=True); r = dict(t)
    for c in t['m']:
        if TALK: continue
        r[c] = collect(R/'席位'/c/'stage2', 'duo/player.cpp', 'duo/checked.cpp', KIT/'template.cpp', d/(c+'.cpp')); r['mine_'+c] = collect(R/'席位'/c/'stage2', 'my_solo.cpp', 'checked/my_solo.cpp', KIT/'template_solo.cpp', OUT/'个人版'/(c+'.cpp'))
    say = {t['m'][0]: led.now.get(t['m'][0]), t['m'][1]: None if led.now.get(t['m'][1]) is None else 1-led.now[t['m'][1]]}      # 都换算成第一个人的份额
    hist = [h for h in led.hist if h['who'] in t['m']]; push(R/'改动记录'/'_'.join(t['m'])/'分账.jsonl', ''.join(json.dumps(h, ensure_ascii=False)+'\n' for h in hist))
    x, y = (say[c] for c in t['m']); deal = x is not None and y is not None and abs(x-y) < 1e-4
    r.update(said=say, how='随机配对，平分' if t['random'] else '谈成' if deal else '决斗', share=dict(zip(t['m'], (.5, .5) if t['random'] else (x, 1-x)))if t['random'] or deal else None); res.append(r)
push(OUT/'队伍.json', json.dumps(res, ensure_ascii=False, indent=1))
def notes(c):
    q = R/'席位'/c/'stage2/notes.md' if TALK else rewrite_notes(PL[c], R/'席位'/c/'stage2', R/'日志', '阶段二', 'duo/player.cpp 和 my_solo.cpp', R/'席位'/c)
    if q and q.exists(): (R/'收卷/说明二').mkdir(exist_ok=True); shutil.copy(q, R/'收卷/说明二'/(c+'.md'))
T2 = [threading.Thread(target=notes, args=(c,)) for c in PL]; [t.start() for t in T2]; [t.join() for t in T2]
if not TALK: res, _ = 查来源.run_all(R); log(R, '代码来源', {c: '大段照搬' if v['bad'] else f"{max(v['队伍版'], v['个人版']):.0%}" for r in res for c, v in r['copied'].items()})
log(R, '阶段二收卷', [(r['m'], r['how'], r['share']) for r in res])
for p in PL.values(): p.pop('out', None); p.pop('pid', None); p.pop('_env', None)
push(R/'名单.json', json.dumps(C, ensure_ascii=False, indent=1))
