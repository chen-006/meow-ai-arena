"""守一场比赛：python -X utf8 巡检.py <root> <后台日志前缀>。有事就打一行：异常、阶段切换、中场每轮；每 10 分钟打一行各席状态。
只看文件大小、改动时间、赛务日志和报的用量，不看选手写的内容。看到哪记在 <root>/巡检_记到哪.json，停了再起会接着报"""
import json, pathlib, re, sys, time
import 报警
sys.stdout.reconfigure(encoding='utf-8'); R, J = pathlib.Path(sys.argv[1]), sys.argv[2]; SF = R/'巡检_记到哪.json'; S = json.loads(SF.read_text(encoding='utf-8')) if SF.exists() else dict(at={}, beat=0, quiet={}, step='')
def new(f, k):
    f = pathlib.Path(f)
    if not f.exists(): return []
    b = f.read_bytes()[S['at'].get(k, 0):]; b = b[:b.rfind(b'\n')+1]; S['at'][k] = S['at'].get(k, 0)+len(b); return [l for l in b.decode('utf-8', 'replace').splitlines() if l.strip()]
say = lambda *a: print(*a, flush=True); KEY = re.compile('开赛 |收卷：|收卷完成|轮结果|组队结束|阶段二收卷|代码来源|停席|接口出事|重新接上|没恢复|没有有效回复|停下')
def seats():
    C = json.loads((R/'名单.json').read_text(encoding='utf-8')) if (R/'名单.json').exists() else json.loads(pathlib.Path(sys.argv[3]).read_text(encoding='utf-8')); return C['players']
def newest(ds, pat):
    v = [f.stat() for d in ds if d.exists() for f in d.glob(pat) if f.is_file()]; return max((s.st_mtime for s in v), default=0)
def money(p):
    L = sorted((R/'日志').glob(f"{p['code']}_*_stdout.jsonl"), key=lambda f: f.stat().st_mtime)[-3:]; y = None
    for f in L:
        b = f.read_bytes()[-400000:]
        for l in b.split(b'\n'):
            if b'usage_snapshot' in l:
                try: y = 报警.yuan(p['model'], json.loads(l)['usage']) or y
                except (ValueError, KeyError): pass
    return y
def status(force=False):
    now = time.time(); o = []; bad = []; two = S['step'].startswith('第 4 步'); live = S['step'].startswith(('第 1 步', '第 4 步'))
    log = (R/'赛务.log').read_text(encoding='utf-8', errors='replace') if (R/'赛务.log').exists() else ''; tag = '第二阶段 ' if two else '第一阶段 '
    for p in seats():
        c = p['code']; d = R/'席位'/c; out = newest([R/'日志'], f'{c}_*_stdout.jsonl'); top = d/'stage2' if two else d; code = max(newest([top, *(x for x in (top.iterdir() if top.exists() else []) if x.is_dir() and x.name not in ('mate', 'build', 'replays', 'teaming', 'stage2', 'bots', 'maps', 'checked'))], g) for g in ('*.cpp', '*.hpp', '*.py', '*.inc')); done = [l for l in log.splitlines() if tag+c+' ' in l]; end = done and ('到点收人' in done[-1] or '自己停下' in done[-1]) and out < now-60
        q = (now-out)/60; y = money(p); o.append(f"{c} {'已交' if end else f'{q:.0f}分前有动静'}，代码 {(now-code)/60:.0f}分前" + (f"，约{y:.1f}元" if y else '') if code > S.get('t', 0) else f"{c} {q:.0f}分前有动静，这阶段还没写代码")
        if live and not end and q >= 10: bad.append(c)
    return o, bad, live
last = 0
while True:
    for l in new(R/'需要处理.txt', '处理'): say('【要处理】', l)
    for l in new(R/'赛务.log', '赛务'):
        if KEY.search(l): say(l[:900])
    for l in new(J+'.log', J):
        m = re.search(r'第 \d 步 .*', l)
        if m and '开始' in l: S['step'] = m[0]; S['t'] = time.time(); S['quiet'] = {}
        if m or re.search('Error|出错|失败|Traceback|停在', l): say(l[:900])
    if time.time()-last > 30:
        last = time.time(); o, bad, live = status()
        for c in bad:
            if time.time()-S['quiet'].get(c, 0) > 600: S['quiet'][c] = time.time(); say(f'【没动静】{c} 十分钟没有任何输出')
        if time.time()-S['beat'] > 600: S['beat'] = time.time(); say(f"【巡检 {time.strftime('%H:%M')}】{S['step'][:14]} 已 {(time.time()-S.get('t', time.time()))/60:.0f} 分｜" + ('；'.join(o) if live else '选手这会儿不用动'))
    SF.write_text(json.dumps(S, ensure_ascii=False), encoding='utf-8')
    for e in ('.DONE', '.FAILED'):
        if pathlib.Path(J+e).exists():
            time.sleep(1); [say(l[:1500]) for l in new(J+'.log', J)]; say('【整场进程结束】', e); sys.exit()
    time.sleep(3)
