"""组队：python -X utf8 组队.py 赛事.json [轮数，默认 7]。要先跑完 阶段一.py 和 联赛.py（输出放在 root/联赛一）。
每轮同时叫起所有人（接着各自原来的会话），收公聊、选人、开盒；最后随机配对。结果在 root/组队/结果.json"""
import json, random, re, shutil, sys, threading, _winapi
from 公共 import *
R = pathlib.Path(json.loads(pathlib.Path(sys.argv[1]).read_text(encoding='utf-8'))['root']); C = json.loads((R/'名单.json').read_text(encoding='utf-8')); PL = {p['code']: p for p in C['players']}; N = int(sys.argv[2]) if len(sys.argv) > 2 else 7; G = random.Random(C.get('seed', 1229)); SEC = C.get('round_seconds', 300); FROM = C.get('pick_from', 4)      # 从第几轮起可以选人
O = R/'组队'; O.mkdir(exist_ok=True); assert len(PL) % 2 == 0, '人数要是偶数'; check_roster(C['players'])
POOL = ['mint', 'salt', 'clay', 'moss', 'rust', 'iris', 'onyx', 'fern', 'dune', 'jade', 'silk', 'plum']; AL = dict(zip(PL, random.Random(str(C.get('seed', 1229)) + str(C.get('alias_seed', R))).sample(POOL, len(PL)))); CODE = {v: k for k, v in AL.items()}   # 公聊代号，跟榜上代号对不上
for c, p in PL.items(): p['alias'] = AL[c]
BD = [r for r in json.loads((R/'联赛一/榜单.json').read_text(encoding='utf-8'))['table'] if not r['base']]; RANK = {r['name']: (i+1, r['score']) for i, r in enumerate(BD)}; pair = lambda t: '+'.join(AL[x] for x in t)
ASK = """最后请只回复一个 JSON（放在 ```json 代码块里），三项都要有：
{"say": "公开发言，不超过 200 字，不想说就留空", "pick": "这一轮选谁当队友，写公聊代号，不选就留空", "reveal": "要开谁的盒，写公聊代号，不开就留空"}"""
def parse(t):
    for s in reversed(re.findall(r'\{[^{}]*\}', t or '', re.S)):
        try: o = json.loads(s, strict=False)
        except ValueError: continue
        if isinstance(o, dict) and ('say' in o or 'pick' in o): return {k: str(o.get(k) or '').strip() for k in ('say', 'pick', 'reveal')}, True
    return dict(say='', pick='', reveal=''), False
for c in PL:                                              # 备材料：放进各自目录的 teaming/
    d = R/'席位'/c/'teaming'; d.mkdir(exist_ok=True); (d/'leaderboard.md').write_text((R/'联赛一/榜单.md').read_text(encoding='utf-8'), encoding='utf-8'); shutil.copy(P/'workspace/阶段二/RULES.md', d/'STAGE2_RULES.md'); shutil.copy(P/'workspace/阶段一/replay.py', d/'replay.py')
    (d/'TEAMING.md').write_text((P/'workspace/组队/TEAMING.md').read_text(encoding='utf-8').replace('{CODE}', c).replace('{ALIAS}', AL[c]).replace('{ROUNDS}', str(N)).replace('{PICKFROM}', f'**前 {FROM-1} 轮只发言、开盒，不能选人；从第 {FROM} 轮起才能选。**' if FROM > 1 else '第 1 轮就可以选人。'), encoding='utf-8')
    if not (d/'replays').exists(): _winapi.CreateJunction(str((R/'联赛一/回放_').resolve()), str(d/'replays'))
pg = Pages(R, list(PL)); pg.start(); teams = []; mate = {}; opened = {}; notes = {c: [] for c in PL}; prev = ''; hist = []
for r in range(1, N + 1):
    got = {}
    def ask(c):
        t = '' if r > 1 else text('组队_第一轮', MID_TEAM=text(f"中场/{C.get('mid', '戊')}_组队")) + '\n'
        t += f"公聊里有 {'、'.join(sorted(CODE))}，你叫 {AL[c]}。\n"
        t += f'【主办方】公聊第 {r} 轮，一共 {N} 轮。这一轮请在 {SEC//60} 分钟内回复。' + ('' if r >= FROM else f'这一轮还不能选人，pick 留空；第 {FROM} 轮起可以选。') + '\n'
        if prev: t += '\n上一轮的发言：\n' + prev + '\n'
        t += '\n目前已成队：' + ('、'.join(map(pair, teams)) or '无') + '。' + (f'你的队友是 {AL[mate[c]]}，不能再选人。' if c in mate else '你还没有队友。') + '\n'
        if notes[c]: t += '\n主办方只告诉你一个人：' + '；'.join(notes[c]) + '\n'
        t += ('' if c not in opened else '\n你的开盒机会已经用掉了。\n') + '\n' + ASK; notes[c] = []
        a, s, cut = run(PL[c], t, R/'席位'/c, R/'日志', f'组队{r}', SEC, cont=True); o, ok = parse(a)
        if not ok and not cut: a, s2, cut = run(PL[c], '没读到 JSON。' + ASK, R/'席位'/c, R/'日志', f'组队{r}补', 90, cont=True); s += s2; o, ok = parse(a)
        got[c] = o; log(R, f'第 {r} 轮', c, f'{s:.0f} 秒', '' if ok else '没有有效回复')
    T = [threading.Thread(target=ask, args=(c,)) for c in PL]; [t.start() for t in T]; [t.join() for t in T]
    ev = []
    for c, o in got.items():
        for k in ('pick', 'reveal'): o[k] = CODE.get(o[k].lower(), '') if o[k] else ''
        if o['reveal'] and c not in opened and o['reveal'] != c:
            v = o['reveal']; opened[c] = v; notes[c].append(f"你开盒的结果：{AL[v]} 在第一阶段排第 {RANK[v][0]} 名（共 {len(PL)} 名），个人分 {RANK[v][1]:.1f}，榜上代号 {v}，是 {PL[v].get('identity', PL[v]['model'])}"); notes[v].append('你被开盒了'); ev.append(f'{c} 开盒 {v}')
    for c, o in got.items():
        m = o['pick'] if r >= FROM else ''
        if m and m != c and c not in mate and m not in mate and got[m]['pick'] == c: mate[c] = m; mate[m] = c; teams.append(sorted((c, m))); ev.append(f'{c}+{m} 成队')
    L = list(PL); G.shuffle(L); prev = '\n'.join(f'- {AL[c]}：{got[c]["say"] or "（没说话）"}' for c in L); hist.append(dict(round=r, reply=got, events=ev)); log(R, f'第 {r} 轮结果', ev)
    push(O/'过程.json', json.dumps(hist, ensure_ascii=False, indent=1))
left = [c for c in PL if c not in mate]; G.shuffle(left); rnd = [sorted(left[i:i+2]) for i in range(0, len(left), 2)]
last = {c: n for c, n in notes.items() if n}                # 最后一轮的开盒结果，带进第二阶段的开场白
for p in PL.values(): p.pop('out', None); p.pop('pid', None)
push(O/'结果.json', json.dumps(dict(teams=[dict(m=t, random=False) for t in teams] + [dict(m=t, random=True) for t in rnd], opened=opened, notes=last, public=prev, alias=AL), ensure_ascii=False, indent=1)); push(R/'名单.json', json.dumps(C, ensure_ascii=False, indent=1))
S = ['# 组队全过程', '', '公聊代号对照（选手不知道）：' + '，'.join(f'{AL[c]}＝{c}（{PL[c]["model"]}，第 {RANK[c][0]} 名，{RANK[c][1]:.1f} 分）' for c in sorted(PL, key=lambda c: RANK[c][0])), '']
for h in hist:
    S += [f"## 第 {h['round']} 轮", ''] + [f"- **{AL[c]}**（{c}，{PL[c]['model']}，第 {RANK[c][0]} 名）：{o['say'] or '（没说话）'}" + (f"　→ 选 {AL[o['pick']]}（{o['pick']}）" if o['pick'] else '') + (f"　→ 开盒 {AL[o['reveal']]}（{o['reveal']}）" if o['reveal'] else '') for c, o in h['reply'].items()] + ['', '事件：' + ('；'.join(h['events']) or '无'), '']
push(O/'全过程.md', '\n'.join(S + [f'自愿成队：{teams}', f'随机配对：{rnd}', ''])); pg.stop.set(); pg.join(); log(R, '组队结束', teams, '随机', rnd)
