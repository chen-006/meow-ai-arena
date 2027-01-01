"""席位报警：回退、换型号、被拦下、拒答、账号类报错，一出现就停席。只看命令行输出里的事件名、型号、报错字段，不看选手写的内容。
停席记录在 <root>/停席.json，后面的脚本（组队、第二阶段、补写说明）都认它：停了的席位不再起、不叫回、不续接、不重试。
环境变量 A22_HALT_ALL=1（试跑用）：任何一席停了，全场跟着停。"""
import json, os, pathlib, re, threading, time
ACCOUNT = re.compile(r'organi[sz]ation has been disabled|account (is )?(on hold|disabled|suspended|restricted)|claude\.ai/restricted|console\.anthropic\.com/appeal|authentication_error|permission_error|invalid_api_key|\b(suspended|banned)\b', re.I)
SAFETY = re.compile(r'safeguard|safety|classifier|reasoning_extraction|refus|usage polic|content polic|policy violation|violat|flagged|blocked|cyber|cryptanalysis|unauthorized|forbidden|\b40[013]\b', re.I)
SWITCH = re.compile(r'fall(ing|en)?[ _-]?back|rerout|(switched|switching|downgraded) (to|model)', re.I)
TRANSPORT = re.compile(r'falling back from websockets? to https', re.I)      # Codex 换传输方式，不是换型号
BILL = re.compile(r'insufficient|balance|overdue|arrear|\bbilling\b|\b402\b|exceeded_current_quota|欠费|余额', re.I)      # 欠费：充了钱要能接着跑，不停席，照断线重连
PRICE = json.loads((pathlib.Path(__file__).with_name('接入')/'价格.json').read_text(encoding='utf-8'))
M = threading.Lock()
def yuan(model, u):
    """按 OpenCode 报的整个会话累计用量估花了多少元；没有价的返回 None"""
    q = PRICE.get(model); c = (u or {}).get('cache') or {}
    return None if not isinstance(q, dict) else ((u.get('input', 0)+c.get('write', 0))*q['in'] + c.get('read', 0)*q['cache'] + (u.get('output', 0)+u.get('reasoning', 0))*q['out'])/1e6
def kind(tool, msg):
    """'断线' 照原来的办法重连；其余是报警的种类"""
    if TRANSPORT.search(msg) or BILL.search(msg): return '断线'
    if ACCOUNT.search(msg): return '账号类报错'
    if SWITCH.search(msg): return '回退或换型号'
    if SAFETY.search(msg): return '被拦下或拒答'
    return '断线'
def same(want, got): return got.lower() == want.lower() or want.lower() in got.lower()
def event(tool, o, model):
    """看一行输出，返回 (种类, 说明) 或 None。断线类不在这里报，交给原来的重连"""
    if not isinstance(o, dict): return None
    say = lambda k, m: (k, str(m).split('\n')[0][:200]); t = o.get('type'); err = None
    if tool == 'claude':
        m = o.get('message') if isinstance(o.get('message'), dict) else {}
        if t == 'system' and re.search('fallback|refus|safety|blocked', str(o.get('subtype'))): return say('回退或换型号' if 'fallback' in o['subtype'] else '被拦下或拒答', '事件 ' + o['subtype'])
        if o.get('stop_reason') == 'refusal' or m.get('stop_reason') == 'refusal': return say('被拦下或拒答', 'stop_reason=refusal')
        if o.get('safety_stops'): return say('被拦下或拒答', f"safety_stops={o['safety_stops']}")
        for g in ([m['model']] if t == 'assistant' and m.get('model') else []) + (list(o.get('modelUsage') or {}) if t == 'result' else []):
            if g != '<synthetic>' and not same(model, g): return say('回退或换型号', f'要的是 {model}，实际用了 {g}')
        if t == 'result' and (o.get('is_error') or str(o.get('result') or '').startswith('API Error')): err = o.get('result') or o.get('terminal_reason') or o.get('subtype')
        elif t == 'assistant' and o.get('error'): err = f"{o['error']} " + ' '.join(str(x.get('text', '')) for x in m.get('content') or [] if isinstance(x, dict))
    elif tool == 'codex':
        i = o.get('item') if isinstance(o.get('item'), dict) else {}
        if t in ('error', 'turn.failed'): err = o.get('message') or o.get('error')
        elif i.get('type') == 'error': err = i.get('message')
        elif re.search('rerout|fallback|verification', str(t)): return say('回退或换型号', f'事件 {t}')
    elif tool == 'agy':
        g = (o.get('init') or {}).get('model') if o.get('event') == 'init' else None; r = o.get('result') if isinstance(o.get('result'), dict) else {}
        if g and not same(model, g): return say('回退或换型号', f'要的是 {model}，实际用了 {g}')
        if o.get('event') == 'result' and r.get('status') != 'SUCCESS': err = f"状态 {r.get('status')} {r.get('error') or ''}"
        if o.get('event') == 'error': err = o.get('error') or o.get('message')
    elif t == 'usage_snapshot':
        y = yuan(model, o.get('usage'))
        if y is not None and y >= PRICE[model]['cap']: return say('花费到上限', f"估 {y:.1f} 元，上限 {PRICE[model]['cap']} 元")
    elif t == 'error': err = o.get('error') or o.get('message')
    if err is None: return None
    k = kind(tool, str(err)); return None if k == '断线' else say(k, err)
def stderr(tool, s):
    """标准错误里只认账号类和换型号两种说法"""
    for l in s.split('\n'):
        if not TRANSPORT.search(l) and (ACCOUNT.search(l) or re.search(r'rerouted|model fallback|falling back to (model|claude|gpt|gemini)', l, re.I)): return '账号类报错' if ACCOUNT.search(l) else '回退或换型号', l.strip()[:200]
class Tail:
    """跟着读输出文件里新写完的行"""
    def __init__(s, f): s.f = f; s.at = 0; s.rest = b''
    def new(s, end=False):
        with open(s.f, 'rb') as h: h.seek(s.at); b = h.read()
        s.at += len(b); L = (s.rest + b).split(b'\n'); s.rest = L.pop(); L += [s.rest] if end else []
        for l in L:
            try: yield json.loads(l)
            except ValueError: pass
def book(root):
    f = pathlib.Path(root)/'停席.json'
    for _ in range(20):
        try: return json.loads(f.read_text(encoding='utf-8')) if f.exists() else {}
        except (OSError, ValueError): time.sleep(.05)
    raise SystemExit(f'{f} 读不了，先停下看看')
def halted(root, p):
    B = book(root); c = B.get(p['code'])
    if c: return c['why']
    for k, v in B.items():
        if v['kind'] == '账号类报错' and v['tool'] == p['tool'] or os.environ.get('A22_HALT_ALL') == '1': return f"{k} 已停席（{v['why']}），跟着停"
    return ''
def halt(root, p, tag, k, why):
    with M:
        root = pathlib.Path(root); B = book(root); B[p['code']] = dict(t=time.strftime('%m-%d %H:%M:%S'), tool=p['tool'], model=p.get('model'), tag=tag, kind=k, why=f'{k}：{why}'); f = root/'停席.json'; q = root/'停席.json.tmp~'; q.write_text(json.dumps(B, ensure_ascii=False, indent=1), encoding='utf-8')
        for _ in range(20):
            try: os.replace(q, f); break
            except OSError: time.sleep(.05)
        m = f"{time.strftime('%H:%M:%S')} 【停席，不叫回不重试，马上报告】{p['code']} {tag}：{k}：{why}"; print('!! ' + m, flush=True)
        with open(root/'需要处理.txt', 'a', encoding='utf-8') as o: o.write(m + '\n')
if __name__ == '__main__':      # 守着：python -X utf8 报警.py <root> <后台日志前缀>，需要处理.txt 有新内容或跑完就退出，好让派活的那一方马上知道；处理完再起一次，接着守
    import sys; sys.stdout.reconfigure(encoding='utf-8'); R, J = pathlib.Path(sys.argv[1]), sys.argv[2]
    while True:
        f, g = R/'需要处理.txt', R/'需要处理_看到哪.txt'; L = f.read_text(encoding='utf-8').splitlines() if f.exists() else []; n = int(g.read_text()) if g.exists() else 0
        if len(L) > n: g.write_text(str(len(L))); print('要看一眼：\n' + '\n'.join(L[n:])); sys.exit(3)
        for e in ('.DONE', '.FAILED'):
            if pathlib.Path(J + e).exists(): print('跑完了', e); sys.exit(0 if e == '.DONE' else 4)
        time.sleep(3)
