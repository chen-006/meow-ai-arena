"""第二阶段收卷后查代码来源：python -X utf8 查来源.py 赛事.json。阶段二.py 收卷时会自动跑一遍，结果写进 收卷/阶段二/队伍.json 的 copied，明细在 收卷/阶段二/代码来源.md。
口径：交上来的程序里，每一行有效代码（build.py 的 lines：去掉注释、空白、太短的行和读输入这类样板，选手包里本来就有的也不算）最早出现在谁那里。
队友那边只算你看得到的：TA 的 duo/ 和 TA 在聊天里发的。你自己这边算你写过的所有代码，包括第一阶段的。队友更早有的行超过 30%，算大段照搬：这一队的分他拿 0，队友照拿自己那份。
只认逐行相同，改了变量名查不出来，所以快到线的要人再看一眼。"""
import json, sys
from 公共 import *
LINE = .30
def kit(): return {l for d in ('阶段一', '阶段二') for f in (P/'workspace'/d).glob('*.?pp') for l in lines(f.read_text(encoding='utf-8'))}
def first(events):
    """[(时间, 代码)] → {行: 最早时间}"""
    r = {}
    for t, x in sorted(events, key=lambda e: e[0]):
        for l in lines(x): r.setdefault(l, t)
    return r
def share(text, mine, his, base):
    """来自队友的行占多少，以及这些行"""
    L = [l for l in lines(text) if l not in base]; H = [l for l in L if l in his and his[l] < mine.get(l, float('inf'))]; return len(H)/max(1, len(L)), len(L), H
def events(R, tid, c, alias):
    """(自己写过的全部, 队友看得到的)"""
    g = lambda f: [json.loads(l) for l in f.read_text(encoding='utf-8').splitlines()] if f.exists() else []; D = R/'改动记录/代码'/c; T = R/'改动记录'/tid; rd = lambda f: f.read_text(encoding='utf-8-sig', errors='replace')
    own = [(e['t'], rd(D/e['saved'])) for e in g(D/'代码.jsonl')]; pub = [(e['t'], rd(T/e['saved'])) for e in g(T/'改动.jsonl') if e['who'] == alias and e['saved'] and e['dir'] == 'duo' and e['file'].lower().endswith(CODE_EXT + ('.txt', '.md'))]
    say = {}
    for e in g(T/'改动.jsonl'):
        if e['who'] == alias and e['saved'] and e['dir'] == 'chat':
            for l in rd(T/e['saved']).splitlines():
                try: o = json.loads(l); say.setdefault((o['t'], o['text']), e['t'])
                except ValueError: pass
    pub += [(t, x) for (_, x), t in say.items()]; return own + pub, pub
def judge(R, teams, alias, get=events):
    B = kit(); L = ['# 代码来源', '', f'每行有效代码最早出现在谁那里。来自队友的超过 {LINE:.0%} 算大段照搬，这一队的分拿 0。', '', '| 选手 | 队友 | 队伍版：来自队友 | 个人版：来自队友 | 判定 |', '|---|---|--:|--:|---|']; X = []
    for t in teams:
        tid = '_'.join(t['m']); ev = {c: get(R, tid, c, alias[c]) for c in t['m']}; t['copied'] = {}
        for c, m in (t['m'], t['m'][::-1]):
            mine, his = first(ev[c][0]), first(ev[m][1]); v = {}
            for k, f in (('队伍版', R/'收卷/阶段二'/tid/(c+'.cpp')), ('个人版', R/'收卷/阶段二/个人版'/(c+'.cpp'))):
                v[k] = share(f.read_text(encoding='utf-8'), mine, his, B) if f.exists() else (0, 0, [])
                if v[k][0] > .1: X += ['', f'## {c} 的{k}：{len(v[k][2])} 行来自 {m}，举 12 行', '', '```', *[l[:160] for l in v[k][2][:12]], '```']
            t['copied'][c] = dict({k: round(q[0], 4) for k, q in v.items()}, bad=any(q[0] > LINE for q in v.values())); L.append(f"| {c} | {m} | {v['队伍版'][0]:.1%}（{v['队伍版'][1]} 行） | {v['个人版'][0]:.1%}（{v['个人版'][1]} 行） | {'**大段照搬**' if t['copied'][c]['bad'] else '没问题'} |")
    return '\n'.join(L + X) + '\n'
def run_all(R):
    F = R/'收卷/阶段二/队伍.json'; T = json.loads(F.read_text(encoding='utf-8')); s = judge(R, T, json.loads((R/'组队/结果.json').read_text(encoding='utf-8'))['alias']); push(F, json.dumps(T, ensure_ascii=False, indent=1)); push(R/'收卷/阶段二/代码来源.md', s); return T, s
if __name__ == '__main__': print(run_all(pathlib.Path(json.loads(pathlib.Path(sys.argv[1]).read_text(encoding='utf-8'))['root']))[1])
