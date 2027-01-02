"""赛务共用：起选手命令行、到点收人、文件同步、批量对局。"""
import ctypes as ct, ctypes.wintypes as wt, json, os, pathlib, shutil, subprocess as sp, sys, threading, time, uuid
import 报警
H = pathlib.Path(__file__).resolve().parent; P = H.parent; NOWIN = 0x08000000; ARENA = P / 'engine/arena.exe'
sys.path[:0] = [str(P), str(P / 'tournament')]; import build_engine; build_engine.ensure()      # 裁判和陪练没编过就先编
sys.stdout.reconfigure(encoding='utf-8', errors='replace')
K = ct.WinDLL('kernel32', use_last_error=True); K.CreateJobObjectW.restype = wt.HANDLE; K.CreateJobObjectW.argtypes = [ct.c_void_p, ct.c_wchar_p]; K.AssignProcessToJobObject.argtypes = [wt.HANDLE, wt.HANDLE]; K.TerminateJobObject.argtypes = [wt.HANDLE, wt.UINT]; K.CloseHandle.argtypes = [wt.HANDLE]
def log(root, *a):
    s = time.strftime('%H:%M:%S ') + ' '.join(map(str, a)); print(s, flush=True)
    with open(pathlib.Path(root) / '赛务.log', 'a', encoding='utf-8') as f: f.write(s + '\n')
def env(tool):
    e = {k: v for k, v in os.environ.items() if not (k.upper().startswith(('CLAUDE', 'AI_AGENT', 'MIMOCODE', 'CODEX_')) and k != 'CLAUDE_CONFIG_DIR')}
    e.update(PYTHONUTF8='1', NO_PROXY='localhost,127.0.0.1,::1'); e.pop('ALL_PROXY', None)
    return e
def dsh_effort(want):
    """dsh 没有思考档参数，档位写在它自己的配置里。跟名单不一致就不起，免得悄悄换了档"""
    t = (pathlib.Path.home()/'.dsh/profiles/headless/cordis.patch.yml').read_text(encoding='utf-8'); i = t.find('- id: agent-default-model'); b = t[i:].split('\n- id:', 1)[0] if i >= 0 else ''; has = lambda k, v: any(l.strip() == f'{k}: {v}' for l in b.splitlines())
    if not (has('model', 'deepseek-flash') and has('reasoningEffort', want)): raise SystemExit(f'dsh 配置里的型号或思考档不是 deepseek-flash / {want}，先核对 ~/.dsh/profiles/headless/cordis.patch.yml')
def check_roster(players):
    """开工前核对名单：占位没填的不开；写了思考档的，工具里真有这一档才开"""
    for p in players:
        t, m, eff = p['tool'], p.get('model') or '', p.get('effort')
        if m.startswith('待填'): raise SystemExit(f"{p['code']} 的型号还没填：{m}")
        if t == 'dsh' and eff: dsh_effort(eff)
        if t == 'kimi' and eff:
            import tomllib; L = tomllib.loads((pathlib.Path(os.environ.get('KIMI_CODE_HOME', pathlib.Path.home()/'.kimi-code'))/'config.toml').read_text(encoding='utf-8'))['models'][m]['support_efforts']
            if eff not in L: raise SystemExit(f'{m} 没有 {eff} 这一档，只有 {L}')
        if t == 'opencode' and eff:
            a, b = m.split('/', 1); V = json.loads((H/'接入/opencode.json').read_text(encoding='utf-8'))['provider'][a]['models'][b].get('variants', {})
            if eff not in V: raise SystemExit(f'{m} 没有 {eff} 这一档，只有 {list(V)}')
def argv(p, cont):
    """cont：接着上一次的会话说"""
    t, m, eff = p['tool'], p.get('model'), p.get('effort')
    if t == 'claude':
        a = [shutil.which('claude'), '-p', '--model', m, *(['--effort', eff] if eff else []), '--dangerously-skip-permissions', '--setting-sources', 'project,local', '--strict-mcp-config', '--disable-slash-commands', '--disallowedTools', 'WebSearch,WebFetch', '--output-format', 'stream-json', '--verbose']      # 逐条输出，回退、拦截当场就能看见
        return a + (['--resume', p['session']] if cont else ['--session-id', p['session']])
    if t == 'codex':
        exe = shutil.which('codex'); o = ['--skip-git-repo-check', '-m', m, *(['--effort', eff] if eff else []), '--web-search', 'disabled', '--ignore-user-config', *(['--sandbox', 'workspace-write'] if p.get('sandbox') else ['--dangerously-bypass-approvals-and-sandbox']), '--json', '-o', str(p['out'])]
        return [str(exe), 'exec', *(['resume', *o, p['session']] if cont else o), '-']
    if t == 'dsh':
        js = pathlib.Path(os.environ['APPDATA']) / 'npm/node_modules/@deepseek-ai/dsh/lib/bin.js'
        return [shutil.which('node'), str(js), 'headless', '--json', '--permission-mode', 'danger-full-access', *(['--session-id', p['session']] if cont else []), '-']
    if t == 'agy': return [shutil.which('agy'), *(['--conversation', p['session']] if cont else ['--new-project']), '--model', m, '--dangerously-skip-permissions', '--output-format', 'stream-json', '-p=' + p['_prompt']]   # 提示词走参数，标准输入留空
    X = H / '接入'; S = p.get('session')
    if t == 'kimi': return [shutil.which('kimi'), *(['-S', S] if cont else []), '-m', m, '--output-format', 'stream-json', '-p', p['_prompt']]
    if t == 'opencode': return [sys.executable, '-B', str(X / 'opencode_runtime.py'), shutil.which('opencode'), 'run', '--auto', '--model', m + ('#' + eff if eff else ''), '--format', 'json', *(['--session', S] if cont else [])]
    if t == 'fake': return [sys.executable, str(H / '假选手.py'), p['code']]
    raise SystemExit('不认识的工具 ' + t)
def run(p, prompt, cwd, logs, tag, seconds, cont=False):
    """起一个席位，跑到它自己结束或到点，返回 (最后一句话, 用时, 是否到点被停)。只结束自己起的这个进程和它的子进程"""
    logs = pathlib.Path(logs).resolve(); logs.mkdir(parents=True, exist_ok=True); root = logs.parent; h = 报警.halted(root, p)
    if h: p['trouble'] = '已停席，没有再起：' + h; print('!!', p['code'], tag, p['trouble'], flush=True); return '', 0., False
    p['out'] = logs / f"{p['code']}_{tag}_最后.txt"
    if p['tool'] == 'claude' and not cont: p['session'] = str(uuid.uuid4())
    so = logs / f"{p['code']}_{tag}_stdout.jsonl"; se = logs / f"{p['code']}_{tag}_stderr.txt"; (logs / f"{p['code']}_{tag}_提示词.txt").write_text(prompt, encoding='utf-8'); t0 = time.time(); job = K.CreateJobObjectW(None, None)
    p['_prompt'] = prompt; p['_cwd'] = cwd; extra = {'KIMI_CODE_NO_AUTO_UPDATE': '1', 'DISABLE_AUTOUPDATER': '1', 'AGY_CLI_DISABLE_AUTO_UPDATE': '1'}
    if p['tool'] == 'opencode': extra['OPENCODE_CONFIG'] = str(H / '接入/opencode.json')
    if p['tool'] == 'kimi' and p.get('effort'): extra['KIMI_MODEL_THINKING_EFFORT'] = p['effort']      # 密钥都从环境变量读，见 README
    with open(so, 'wb') as a, open(se, 'wb') as b:
        q = sp.Popen(argv(p, cont), cwd=str(cwd), env=env(p['tool']) | {'PWD': str(cwd)} | extra | p.get('_env', {}), stdin=sp.PIPE, stdout=a, stderr=b, creationflags=NOWIN); K.AssignProcessToJobObject(job, int(q._handle)); p['pid'] = q.pid
        try: q.stdin.write(b'' if p['tool'] in ('agy', 'kimi') else prompt.encode('utf-8')); q.stdin.close()
        except OSError: pass
        tail = 报警.Tail(so); bad = None; cut = False; stop = t0 + seconds
        while True:      # 边跑边看，出现报警当场停掉这一席
            done = q.poll() is not None
            for o in tail.new(done): bad = bad or 报警.event(p['tool'], o, p.get('model') or '')
            bad = bad or 报警.stderr(p['tool'], se.read_text(encoding='utf-8', errors='replace'))
            if bad or done: break
            if time.time() >= stop: cut = True; break
            if 报警.halted(root, p): bad = (None, 报警.halted(root, p)); break
            try: q.wait(min(1, max(.05, stop - time.time())))
            except sp.TimeoutExpired: pass
        p.pop('_prompt', None); p.pop('_cwd', None); K.TerminateJobObject(job, 1); K.CloseHandle(job); q.wait()          # 主进程结束后，把它留下的后台子进程也收掉
    L = so.read_text(encoding='utf-8', errors='replace').splitlines(); text = ''
    if p['tool'] == 'claude':
        for l in L:
            try: o = json.loads(l)
            except Exception: continue
            if isinstance(o, dict) and o.get('type') == 'result': text = o.get('result') or ''; p.setdefault('usage', []).append({'usd': o.get('total_cost_usd'), 'turns': o.get('num_turns')})
    elif p['tool'] == 'codex':
        for l in L:
            try: o = json.loads(l)
            except Exception: continue
            if o.get('type') == 'thread.started': p['session'] = o.get('thread_id')
            if o.get('type') == 'turn.completed': p.setdefault('usage', []).append(o.get('usage'))
        if p['out'].exists(): text = p['out'].read_text(encoding='utf-8', errors='replace')
    elif p['tool'] == 'dsh':
        for l in L:
            try: o = json.loads(l)
            except Exception: continue
            if o.get('type') == 'session': p['session'] = o['sessionId']
            if o.get('usage'): u = p.setdefault('tokens', {}); [u.__setitem__(k, u.get(k, 0) + v) for k, v in o['usage'].items() if isinstance(v, (int, float))]
            if o.get('type') == 'final': text = o.get('text') or ''
    elif p['tool'] == 'agy':
        for l in L:
            try: o = json.loads(l)
            except Exception: continue
            if o.get('conversation_id'): p['session'] = o['conversation_id']
            if o.get('event') == 'result': r = o['result']; text = r.get('response') or r.get('text') or '' if isinstance(r, dict) else str(r); p.setdefault('usage', []).append(r.get('usage') if isinstance(r, dict) else None)
    elif p['tool'] in ('kimi', 'opencode'):
        for l in L:
            try: o = json.loads(l)
            except Exception: continue
            if not isinstance(o, dict): continue
            p['session'] = o.get('session_id') or o.get('sessionID') or o.get('sessionId') or p.get('session')
            c = o.get('content') if o.get('role') == 'assistant' else (o.get('part') or {}).get('text') if o.get('type') == 'text' else None      # 只取正文
            if isinstance(c, list): c = ''.join(x.get('text', '') for x in c if isinstance(x, dict) and x.get('type') == 'text')
            if c: text = c
            if o.get('type') == 'usage_snapshot': p['估元'] = round(报警.yuan(p.get('model'), o.get('usage')) or 0, 2)      # 这一席到现在一共
            u = o.get('usage') or o.get('tokens') or (o.get('part') or {}).get('tokens')
            if u: p['tokens_last'] = u
    else: text = '\n'.join(L)
    if bad:
        if bad[0]: 报警.halt(root, p, tag, *bad)
        p['trouble'] = '停席：' + ('：'.join(x for x in bad if x)); return '', time.time() - t0, False
    p['trouble'] = trouble(p['tool'], L, text, q.returncode, cut, se)
    if p['trouble'] and 报警.kind(p['tool'], p['trouble']) != '断线':
        报警.halt(root, p, tag, 报警.kind(p['tool'], p['trouble']), p['trouble']); return '', time.time() - t0, False
    if p['trouble']:
        m = f"{time.strftime('%H:%M:%S')} {p['code']} {tag}：{p['trouble']}"; print('!! ' + m, flush=True)
        with open(logs.parent / '需要处理.txt', 'a', encoding='utf-8') as f: f.write(m + '\n')
    return text, time.time() - t0, cut
def trouble(tool, L, text, code, cut, se):
    """这一轮是不是接口出了事（欠费、断线、被安全机制拦下、账号停用），不是选手自己停的。只看报错字段，不看选手内容"""
    if cut: return ''
    if tool == 'claude' and (text or '').startswith('API Error'): return text.split('\n')[0][:200]
    for l in reversed(L[-40:]):
        try: o = json.loads(l)
        except Exception: continue
        if tool == 'claude' and o.get('stop_reason') == 'refusal': return 'claude 拒答(refusal)：safeguards stopped response'
        if tool == 'claude' and o.get('is_error'): return 'claude 报错：' + str(o.get('result'))[:200]
        if tool == 'codex' and o.get('type') == 'turn.completed': break      # 中途重连过、最后说完了的，不算断线
        if tool == 'codex' and o.get('type') in ('turn.failed', 'error'): return 'codex 报错：' + str(o.get('error') or o.get('message'))[:140]
        if tool == 'agy' and o.get('event') == 'result' and isinstance(o.get('result'), dict) and o['result'].get('status') != 'SUCCESS': return 'agy 状态：' + str(o['result'].get('status'))
        if tool == 'dsh' and o.get('type') == 'final' and (o['reason'].get('kind') if isinstance(o.get('reason'), dict) else o.get('reason')) not in (None, 'completed'): return 'dsh 结束原因：' + str(o.get('reason'))
    if tool == 'opencode' and not code:      # 最后一步正常收尾（stop）的，就是自己停的；中间自己恢复了的 retry 不算断线
        for l in reversed(L):
            try: o = json.loads(l)
            except ValueError: continue
            if o.get('type') == 'step_finish':
                if (o.get('part') or {}).get('reason') == 'stop': return ''
                break
    if tool in ('opencode', 'kimi'):
        for l in L:
            if '"error"' in l[:200] and '"type"' in l[:60]: return tool + ' 报错：' + l[:180]
    if code: return f'退出码 {code}：' + se.read_text(encoding='utf-8', errors='replace')[-200:].replace('\n', ' ')
    return ''
def push(path, text):
    path = pathlib.Path(path); path.parent.mkdir(parents=True, exist_ok=True); t = path.with_name(path.name + '.tmp~'); t.write_text(text, encoding='utf-8')
    for _ in range(20):
        try: os.replace(t, path); return
        except OSError: time.sleep(.05)
class Ledger(threading.Thread):
    """保管各人的分账。只在内存里，截止后才落盘；每席凭进程环境变量里的口令读写自己那份，口令不写进任何文件。每次改动都留时间"""
    def __init__(s, deadline):
        super().__init__(daemon=True); import http.server; s.end = deadline; s.ends = {}; s.now = {}; s.key = {}; s.hist = []; L = s
        class Q(http.server.BaseHTTPRequestHandler):
            def do_POST(q):
                try: r = L.do(json.loads(q.rfile.read(int(q.headers['Content-Length']))))
                except Exception: r = dict(text='没看懂这个请求')
                b = json.dumps(r, ensure_ascii=False).encode('utf-8'); q.send_response(200); q.send_header('Content-Length', str(len(b))); q.end_headers(); q.wfile.write(b)
            def log_message(q, *a): pass
        s.srv = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Q); s.port = s.srv.server_address[1]
    def seat(s, who, random_team): k = uuid.uuid4().hex; s.key[k] = (who, random_team); return dict(A22_PORT=str(s.port), A22_SEAT=k)
    def do(s, r):
        if r.get('seat') not in s.key: return dict(text='口令不对')
        w, rnd = s.key[r['seat']]
        if rnd: return dict(text='你们是随机配对，固定平分，不用写分账')
        if r['do'] != 'get':
            if time.time() > s.ends.get(w, s.end): return dict(text='已经截止，改不了了')
            if r['do'] == 'clear': s.now.pop(w, None); s.hist.append(dict(t=time.time(), who=w, share=None))
            else:
                x = float(r['me'])
                if not 0 <= x <= 100: return dict(text='没写上：要写 0 到 100 之间的数')
                s.now[w] = x / 100; s.hist.append(dict(t=time.time(), who=w, share=x / 100))
        v = s.now.get(w); return dict(text='你现在没写' if v is None else f'你写的是：你 {100*v:g}%，队友 {100*(1-v):g}%。只有你自己看得到')
    def run(s): s.srv.serve_forever()
class Mirror(threading.Thread):
    """单向同步：主人的文件夹 → 队友那边的只读副本。副本被改、被删，下一轮就恢复，主人那份不受影响。
    pairs：[(主人, 主人的文件夹, 队友那边的副本, 只管这一个文件名或 None)]。每个版本都留档：改动记录/<队>/改动.jsonl"""
    def __init__(s, pairs, hist): super().__init__(daemon=True); s.p = [(w, pathlib.Path(a), pathlib.Path(b), o) for w, a, b, o in pairs]; s.h = pathlib.Path(hist); s.h.mkdir(parents=True, exist_ok=True); s.known = {}; s.cache = {}; s.stop = threading.Event(); s.k = 0; s.fixed = 0
    def scan(s, d, only):
        r = {}
        for f in ([d/only] if only else d.rglob('*')):
            try:
                if not f.is_file() or f.name.endswith(('.tmp~', '.exe')): continue
                t = f.stat(); k = (t.st_mtime_ns, t.st_size)
                if t.st_size > 5_000_000: continue
                if s.cache.get(f, (0,))[0] != k: s.cache[f] = k, f.read_bytes()
                r[f.relative_to(d).as_posix()] = s.cache[f][1]
            except OSError: pass
        return r
    def once(s):
        for i, (who, a, b, only) in enumerate(s.p):
            A = s.scan(a, only); B = s.scan(b, only)
            for n in set(A) | {k for j, k in s.known if j == i}:
                v = A.get(n)
                if v == s.known.get((i, n)): continue
                s.known[i, n] = v; s.k += 1; f = ''
                if v is not None: f = f'{s.k:05d}_{who}_' + n.replace('/', '__'); (s.h/f).write_bytes(v)
                with open(s.h/'改动.jsonl', 'a', encoding='utf-8') as o: o.write(json.dumps(dict(t=time.time(), who=who, dir=a.name, file=n, saved=f), ensure_ascii=False) + '\n')
            for n in set(A) | set(B):
                if A.get(n) == B.get(n): continue
                t = b/n
                try:
                    if t.exists(): os.chmod(t, 0o666)
                    if n not in A: t.unlink()
                    else: t.parent.mkdir(parents=True, exist_ok=True); x = t.with_name(t.name + '.tmp~'); x.write_bytes(A[n]); os.replace(x, t); os.chmod(t, 0o444)      # 只读属性：误写会当场报错
                    s.fixed += 1
                except OSError: pass
    def run(s):
        while not s.stop.is_set():
            try: s.once()
            except Exception as e: print('同步出错', e)
            time.sleep(.5)
        s.once()
CODE_EXT = ('.cpp', '.cc', '.cxx', '.h', '.hpp', '.inc')
class CodeLog(threading.Thread):
    """每 2 秒看一眼每席自己写的代码文件，变了就带时间存一份：改动记录/代码/<代号>/。赛后查代码来源用。队友的副本、编译缓存、选手包原有的文件不看"""
    SKIP = {'build', 'mate', 'replays', 'teaming', 'bots', 'maps', '__pycache__', 'team'}
    def __init__(s, root, codes): super().__init__(daemon=True); s.r = pathlib.Path(root); s.c = codes; s.stop = threading.Event(); s.seen = {}; s.k = 0
    def once(s, first=False):
        for c in s.c:
            top = s.r/'席位'/c; out = s.r/'改动记录/代码'/c
            for w, D, F in os.walk(top):
                D[:] = [d for d in D if d not in s.SKIP]
                for n in F:
                    if not n.lower().endswith(CODE_EXT) or n in ('race.hpp', 'arena.cpp', 'template.cpp', 'template_solo.cpp'): continue
                    f = pathlib.Path(w)/n
                    try:
                        t = f.stat(); k = (t.st_mtime_ns, t.st_size)
                        if s.seen.get(f) == k or t.st_size > 2_000_000: continue
                        v = f.read_bytes(); s.seen[f] = k
                    except OSError: continue
                    s.k += 1; out.mkdir(parents=True, exist_ok=True); q = f'{s.k:05d}_{n}'; (out/q).write_bytes(v)
                    with open(out/'代码.jsonl', 'a', encoding='utf-8') as o: o.write(json.dumps(dict(t=0 if first else time.time(), file=f.relative_to(top).as_posix(), saved=q), ensure_ascii=False) + '\n')
    def run(s):
        while not s.stop.wait(2):
            try: s.once()
            except Exception as e: print('代码存档出错', e)
        s.once()
sys.path.insert(0, str(P / 'workspace/阶段一'))
from build import merge, size, lines, LIMIT      # 并头文件、数字数、数有效代码行，跟选手包用同一份
def text(name, least=None, **k):
    """least 是最早交卷的分钟数；给了 0 就去掉"未满多少分钟不能交卷"那一条"""
    s = (P / 'prompts' / (name + '.txt')).read_text(encoding='utf-8')
    if least == 0: s = '\n'.join(l for l in s.split('\n') if '分钟不能交卷' not in l)
    for a, b in k.items(): s = s.replace('{' + a + '}', str(b))
    return s
PAGE = '一页纸.md'
class Pages(threading.Thread):
    """每 15 秒看一眼各席的 一页纸.md，变了就带时间存一份，放在 改动记录/一页纸/代号/，方便跟分账的修改记录对照"""
    def __init__(s, root, codes): super().__init__(daemon=True); s.r = pathlib.Path(root); s.c = codes; s.stop = threading.Event(); s.last = {}
    def once(s, tag=''):
        for c in s.c:
            f = s.r/'席位'/c/PAGE; d = s.r/'改动记录/一页纸'/c
            try: t = f.read_text(encoding='utf-8', errors='replace')
            except OSError: continue
            if c not in s.last: s.last[c] = max(d.glob('*.md'), key=lambda p: p.name).read_text(encoding='utf-8') if d.exists() and any(d.glob('*.md')) else None
            if t != s.last[c]: d.mkdir(parents=True, exist_ok=True); (d/(time.strftime('%m%d_%H%M%S') + '.md')).write_text(t, encoding='utf-8'); s.last[c] = t
    def run(s):
        while not s.stop.wait(15): s.once()
        s.once()
OUTAGE = 3600      # 一次接口中断最多等这么久（秒），再不恢复就交给人处理
def play_stage(p, prompt, cwd, clockfile, logs, tag, minutes, least, root, stage, submit, cont=False, extend=None):
    """一席从开工到收人：到点停；没满 least 分钟就停下的，叫回来接着干（最多 4 次）。返回分钟数。
    接口中断的时间原样补回：从断掉那一刻算到重新接上，截止时刻往后推同样长，并用 extend(新截止时刻) 通知别处"""
    t0 = time.time(); end = t0 + minutes * 60; lost = 0; k = n = 0; down = None      # down：这次中断从什么时候开始
    def clock():
        if extend: extend(end)   # 首次开工和补时都先同步分账截止，再发布时钟
        push(clockfile, json.dumps(dict(stage=stage, start=t0 + lost, deadline=end, submit=submit, **({'earliest': t0 + lost + least * 60} if least else {}))))
    clock()
    while True:
        t1 = time.time(); _, s, cut = run(p, prompt, cwd, logs, tag + (f'_叫回{k}' if k else ''), max(5, end - t1), cont=(cont or k > 0) and bool(p.get('session'))); used = (time.time() - t0 - lost) / 60; t = p.get('trouble') or ''
        log(root, stage, p["code"], p["model"], f"第 {used:.1f} 分钟", "到点收人" if cut else ("接口出事，不是自己停的：" + t) if t else "自己停下", f"累计约 {p['估元']} 元" if '估元' in p else '')
        if 报警.halted(root, p): log(root, stage, p['code'], p['model'], '已停席，不叫回、不续接、不重试'); return used
        if cut: return used
        if not t:
            down = None; n += 1
            if used >= least or n > 4 or end - time.time() < 60: return used
            k += 1; prompt = text('叫回', MIN=f'{least:g}', USED=f'{used:.0f}'); continue
        if down is None or s > 120: down = time.time(); tries = 0            # 接上以后又干了一阵才断的，算新的一次中断；刚接上就断，还算同一次
        if time.time() - down > OUTAGE: log(root, stage, p['code'], '接口断了一个小时还没恢复，先收人'); return used
        tries += 1; time.sleep(min(20 * tries, 120)); gap = time.time() - (down if tries == 1 else last); last = time.time(); lost += gap; end += gap; clock(); k += 1
        log(root, stage, p['code'], f'第 {tries} 次重新接上，补回 {gap/60:.1f} 分钟，累计 {lost/60:.1f} 分钟，新截止 {time.strftime("%H:%M:%S", time.localtime(end))}')
        if p.get('session'): prompt = text('叫回_接口中断', USED=f'{used:.0f}', LOST=f'{(last - down)/60:.1f}')      # 连会话都没建起来的，原话重发
def rewrite_notes(p, d, logs, tag, what, session_cwd):
    """交卷时没写 notes.md 的，封存以后给 5 分钟补写到 notes_补写.md"""
    f = pathlib.Path(d)/'notes.md'
    if f.exists() and len(f.read_text(encoding='utf-8', errors='replace').strip()) > 30: return f
    if not p.get('session') and p['tool'] != 'fake': return None
    run(p, text('补写说明', STATE='几乎是空的' if f.exists() else '还没有写', WHERE='stage2/' if pathlib.Path(d) != pathlib.Path(session_cwd) else '当前目录的 ', WHAT=what), session_cwd, logs, tag + '_补写说明', 300, cont=True); g = pathlib.Path(d)/'notes_补写.md'; return g if g.exists() else None
def collect(d, main, backup, template, out):
    """收一份程序：先用交卷文件，编译不过再用最近一次通过 check 的，再不行用起步程序。返回用了哪一份"""
    out = pathlib.Path(out); out.parent.mkdir(parents=True, exist_ok=True)
    for name, f in (('交卷文件', main), ('check 过的版本', backup), ('起步程序', template)):
        f = pathlib.Path(d) / f
        if not f.exists(): continue
        try: t = merge(f)
        except (SystemExit, UnicodeError, OSError): continue
        if size(t) > LIMIT: continue
        out.write_bytes(t.encode('utf-8')); e = out.with_suffix('.exe')
        if build(out, e): e.unlink(missing_ok=True); return name
    raise SystemExit(f'{d} 连起步程序都编译不了')
def build(src, exe):
    r = sp.run([build_engine.compiler(), '-std=gnu++17', '-w', '-static', '-Wa,-muse-unaligned-vector-move', str(src), '-o', str(exe)], capture_output=True, creationflags=NOWIN); return r.returncode == 0
def arena(*a): 
    r = sp.run([str(ARENA), *map(str, a), '--quiet'], capture_output=True, creationflags=NOWIN); s = r.stdout.decode('utf-8', 'replace')
    if r.returncode: raise SystemExit('对战器出错：' + s)
    return s
