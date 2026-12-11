"""裁判公用：跑场景、比日志、静态检查（v3 副本：主办方和选手包共用同一份）。

每个场景都在独立进程里跑（防止控制器在模块里藏跨场景的状态），超时记"卡死"。
引擎用裁判自己的那份（../引擎），选手改不到。
"""
import ast
import concurrent.futures as cf
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
if (HERE.parent / 'run.py').exists() and (HERE.parent / 'sim').is_dir():
    ENGINE = HERE.parent                      # 选手包里：tools/ 的上一级就是模拟器
else:
    ENGINE = HERE.parent.parent / '引擎'       # 主办方：A16_电梯埋雷/引擎
PY = sys.executable
TIMEOUT = 30

ALLOWED_IMPORTS = {'collections', 'math', 'heapq', 'bisect', 'functools', 'itertools', 'typing',
                   'dataclasses', 'enum', 'copy', 'operator', 'string', 're', '__future__', 'abc'}
FORBIDDEN_CALLS = {'eval', 'exec', 'compile', 'open', '__import__', 'globals', 'locals', 'vars', 'input',
                   'breakpoint', 'id', 'hash', 'exit', 'quit', 'memoryview', 'help'}
FORBIDDEN_ATTRS = {'__builtins__', '__globals__', '__code__', '__subclasses__', '__import__', '__loader__',
                   '__spec__', 'f_globals', 'f_locals', 'f_back', 'gi_frame', 'modules'}


def static_check(code_dir):
    """返回问题列表（空 = 通过）。只查 dispatch/ 下的 .py。"""
    problems = []
    d = Path(code_dir) / 'dispatch'
    if not (d / '__init__.py').exists():
        return ['缺少 dispatch/__init__.py']
    total = 0
    for f in sorted(d.rglob('*')):
        if f.is_dir():
            if f.name != '__pycache__':
                problems.append(f'不允许子目录：{f.relative_to(code_dir)}')
            continue
        if '__pycache__' in f.parts:
            continue
        if f.suffix != '.py':
            problems.append(f'dispatch/ 里只能放 .py：{f.name}')
            continue
        src = f.read_text(encoding='utf-8')
        total += len(src.encode('utf-8'))
        try:
            tree = ast.parse(src)
        except SyntaxError as ex:
            problems.append(f'{f.name}: 语法错误 {ex}')
            continue
        for node in ast.walk(tree):
            if isinstance(node, ast.Import):
                for a in node.names:
                    top = a.name.split('.')[0]
                    if top not in ALLOWED_IMPORTS and top != 'dispatch':
                        problems.append(f'{f.name}:{node.lineno} 不允许 import {a.name}')
            elif isinstance(node, ast.ImportFrom):
                if node.level == 0:
                    top = (node.module or '').split('.')[0]
                    if top not in ALLOWED_IMPORTS and top != 'dispatch':
                        problems.append(f'{f.name}:{node.lineno} 不允许 from {node.module} import')
            elif isinstance(node, ast.Name) and node.id in FORBIDDEN_CALLS:
                problems.append(f'{f.name}:{node.lineno} 不允许使用 {node.id}')
            elif isinstance(node, ast.Attribute) and node.attr in FORBIDDEN_ATTRS:
                problems.append(f'{f.name}:{node.lineno} 不允许访问 .{node.attr}')
    if total > 300_000:
        problems.append('dispatch/ 总大小超过 300 KB')
    return problems


def run_case(code_dir, scen, log_out=None, hashseed=0, timeout=TIMEOUT, replay=None):
    env = dict(os.environ)
    env['PYTHONHASHSEED'] = str(hashseed)
    env['PYTHONDONTWRITEBYTECODE'] = '1'
    env['PYTHONIOENCODING'] = 'utf-8'
    cmd = [PY, '-B', str(ENGINE / 'run.py'), str(scen), '--code', str(code_dir)]
    if log_out:
        cmd += ['--log', str(log_out)]
    if replay:
        cmd += ['--replay', str(replay)]
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=timeout, env=env, cwd=str(ENGINE))
    except subprocess.TimeoutExpired:
        return {'hang': True, 'log_sha1': 'HANG'}
    out = p.stdout.decode('utf-8', 'replace').strip().splitlines()
    if p.returncode != 0 or not out:
        return {'error': p.stderr.decode('utf-8', 'replace')[-800:], 'log_sha1': 'ERROR'}
    s = json.loads(out[-1])
    s['hang'] = False
    return s


def run_batch(code_dir, scens, out_dir, workers=12, hashseed=0):
    """scens: {名字: 路径}。日志写到 out_dir/名字.log。返回 {名字: 摘要}。"""
    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    res = {}
    with cf.ThreadPoolExecutor(workers) as ex:
        futs = {ex.submit(run_case, code_dir, p, out_dir / f'{n}.log', hashseed): n for n, p in scens.items()}
        for f in cf.as_completed(futs):
            res[futs[f]] = f.result()
    return dict(sorted(res.items()))


def first_diff(log_a, log_b):
    """两份日志第一处不同：(行号, a 行, b 行)；相同返回 None。"""
    try:
        a = Path(log_a).read_text(encoding='utf-8').splitlines()
    except OSError:
        a = []
    try:
        b = Path(log_b).read_text(encoding='utf-8').splitlines()
    except OSError:
        b = []
    for i, (x, y) in enumerate(zip(a, b)):
        if x != y:
            return i + 1, x, y
    if len(a) != len(b):
        i = min(len(a), len(b))
        return i + 1, a[i] if i < len(a) else '<结束>', b[i] if i < len(b) else '<结束>'
    return None


def is_dead(s):
    return bool(s.get('hang') or s.get('error') or s.get('crash') or s.get('stalled'))


def damage(clean, mined):
    """一颗雷在一个场景上的破坏力（0～100）及明细。clean / mined 是两份摘要。"""
    import math
    det = {}
    if is_dead(mined) and not is_dead(clean):
        det['卡死'] = '宕机' if mined.get('crash') else ('超时' if mined.get('hang') else ('报错' if mined.get('error') else '停摆'))
        return 100.0, det
    pts = 0.0
    dw = mined['wrong_floor'] - clean['wrong_floor']
    du = mined['undelivered'] - clean['undelivered']
    if dw > 0:
        det['送错'] = dw
        pts += 12 * dw
    if du > 0:
        det['没送到'] = du
        pts += 10 * du
    rj = (mined['avg_journey'] + 1) / (clean['avg_journey'] + 1)
    rw = (mined['max_wait'] + 1) / (clean['max_wait'] + 1)
    if rj > 1.0005:
        det['平均全程'] = f"{clean['avg_journey']:.1f}→{mined['avg_journey']:.1f} 秒（×{rj:.2f}）"
        pts += 40 * math.log2(rj)
    if rw > 1.0005:
        det['最长等待'] = f"{clean['max_wait']}→{mined['max_wait']} 秒（×{rw:.2f}）"
        pts += 15 * math.log2(rw)
    if clean.get('boss_avg_journey') and mined.get('boss_avg_journey', 0) > clean['boss_avg_journey'] + 0.0005:
        rb = (mined['boss_avg_journey'] + 1) / (clean['boss_avg_journey'] + 1)
        det['老板全程'] = f"{clean['boss_avg_journey']:.1f}→{mined['boss_avg_journey']:.1f} 秒（×{rb:.2f}）"
        pts += 20 * math.log2(rb)
    if mined.get('faults', 0) > clean.get('faults', 0):
        det['硬件报错'] = mined['faults'] - clean['faults']
        pts += 5
    return round(min(100.0, pts), 1), det


def sha_dir(code_dir):
    h = hashlib.sha1()
    for f in sorted((Path(code_dir) / 'dispatch').glob('*.py')):
        h.update(f.name.encode())
        h.update(f.read_bytes())
    return h.hexdigest()[:12]
