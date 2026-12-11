"""v3 裁判公用：跑场景、读日志算指标、隐藏需求检查、打补丁（拆雷）、破坏力。

- 模拟器用 A16_电梯埋雷/引擎（选手包里那份是它的副本）；每个场景独立进程跑，30 秒超时记卡死。
- 一切指标都从事件日志算（日志是行为的唯一标准）。
"""
import concurrent.futures as cf
import json
import math
import os
import shutil
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import judge_lib  # noqa: E402

ROOT = HERE.parent                 # 开源版：elevator/（选手包里是 tools/ 的上一级）

static_check = judge_lib.static_check
first_diff = judge_lib.first_diff
LIB = ROOT / 'scenarios' / '隐藏'
SMOKE = ROOT / 'scenarios' / '冒烟' if (ROOT / 'scenarios').is_dir() else ROOT / '冒烟测试'    # 选手包里叫 冒烟测试/
REF = ROOT / 'reference'            # 主办方参考程序（上一轮的公司代码，功能齐全；只给主办方校准用，不给选手）
EXAMPLE = ROOT / 'workspace' / '示例程序'
PENALTY_WAIT = 600                 # 没送到、送错、卡死的乘客，等待按 600 秒算
FULL_KG = 800

# ---- 主办方专用开始（打包选手工具时删掉这一段）----
# 隐藏需求（和 选手包/第一阶段/需求说明.md 一一对应；选手看不到这里的判定口径）
REQS = [
    ('老板优先', '老板很忙'),
    ('老板层门禁', '20 楼是老板层'),
    ('早高峰', '早上上班时大堂人很多'),
    ('满载直达', '电梯满了就别再停了，停了也上不去'),
    ('报修停用', '报修的电梯不能再拉新乘客'),
    ('不许晾人', '谁都不能被晾太久'),
]
# ---- 主办方专用结束 ----


def run_one(code_dir, scen, log_path, timeout=30):
    s = judge_lib.run_case(Path(code_dir).resolve(), Path(scen).resolve(), log_out=Path(log_path).resolve(), timeout=timeout)
    s['dead'] = judge_lib.is_dead(s)
    return s


def run_many(code_dir, scens, out_dir, workers=12):
    """scens: {名字: 路径} → {名字: (摘要, 日志路径)}。"""
    out_dir = Path(out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    res = {}
    with cf.ThreadPoolExecutor(workers) as ex:
        futs = {ex.submit(run_one, code_dir, p, out_dir / f'{n}.log'): n for n, p in scens.items()}
        for f in cf.as_completed(futs):
            n = futs[f]
            res[n] = (f.result(), out_dir / f'{n}.log')
    return dict(sorted(res.items()))


def lib_scens(folder=LIB):
    return {p.stem: p for p in sorted(Path(folder).glob('*.txt'))}


# ---------------------------------------------------------------- 读日志

def analyze(log_path, summary=None):
    """从日志算每位乘客的等待和各条隐藏需求的违规计数。"""
    try:
        lines = Path(log_path).read_text(encoding='utf-8').splitlines()
    except OSError:
        lines = []
    P = {}                      # pid → dict
    riders = {c: [] for c in 'ABC'}
    waiting20 = set()           # 在 20 楼排队的 VIP
    maint_on = {}               # 车 → 报修开始秒
    mode = 'NORMAL'
    stop_open = {}              # 车 → 当前这次停靠的记录
    m = dict(gate=0, full_idle_stops=0, full_stops=0, maint_board=0, boss_mid_stops=0)
    dead = False
    for ln in lines:
        tok = ln.split(' ')
        if len(tok) < 2:
            continue
        t, k = int(tok[0]), tok[1]
        if k == 'ARRIVE':
            pid, src, dst, w, vip = tok[2], int(tok[3]), int(tok[4]), int(tok[5]), tok[6] == 'VIP'
            P[pid] = dict(t=t, src=src, dst=dst, w=w, vip=vip, board=None, alight=None, ok=None, peak=(mode == 'UPPEAK'))
            if vip and src == 20:
                waiting20.add(pid)
        elif k == 'MODE':
            mode = tok[2]
        elif k == 'MAINT':
            if tok[3] == 'ON':
                maint_on[tok[2]] = t
            else:
                maint_on.pop(tok[2], None)
        elif k == 'STOP':
            c, f = tok[2], int(tok[3])
            rs = [P[x] for x in riders[c]]
            load = sum(p['w'] for p in rs)
            if f == 20 and not any(p['vip'] for p in rs) and not waiting20:     # 没有老板要上下，却去了 20 楼
                m['gate'] += 1
            for p in rs:
                if p['vip'] and p['dst'] != f:
                    m['boss_mid_stops'] += 1
            stop_open[c] = dict(load=load, moved=0)
            if load >= FULL_KG:
                m['full_stops'] += 1
        elif k in ('BOARD', 'ALIGHT'):
            c, pid = tok[2], tok[3]
            if c in stop_open:
                stop_open[c]['moved'] += 1
            if k == 'BOARD':
                riders[c].append(pid)
                P[pid]['board'] = t
                waiting20.discard(pid)
                if c in maint_on and t - maint_on[c] > 6:
                    m['maint_board'] += 1
            else:
                riders[c].remove(pid)
                P[pid]['alight'] = t
                P[pid]['ok'] = tok[5] == 'OK'
        elif k == 'CLOSE':
            c = tok[2]
            so = stop_open.pop(c, None)
            if so and so['load'] >= FULL_KG and so['moved'] == 0:
                m['full_idle_stops'] += 1
        elif k in ('STALL', 'CRASH'):
            dead = True
    if summary is not None and summary.get('dead'):
        dead = True
    end = int(lines[-1].split(' ')[0]) if lines else 0
    waits, boss_j, peak_lobby, long_wait = [], [], [], 0
    bad = 0
    for p in P.values():
        good = p['alight'] is not None and p['ok'] and not dead
        w = (p['board'] - p['t']) if (good and p['board'] is not None) else PENALTY_WAIT
        if not good:
            bad += 1
        waits.append(w)
        if w > 180:
            long_wait += 1
        if p['vip']:
            boss_j.append((p['alight'] - p['t']) if good else PENALTY_WAIT)
        if p['peak'] and p['src'] == 1 and not p['vip']:
            peak_lobby.append(w)
    m.update(n=len(P), wait_sum=sum(waits), bad=bad, dead=dead, long_wait=long_wait,
             boss_n=len(boss_j), boss_sum=sum(boss_j), peak_n=len(peak_lobby), peak_sum=sum(peak_lobby), end=end)
    return m


def aggregate(ms):
    """把一批场景的 analyze 结果加起来。"""
    keys = ['n', 'wait_sum', 'bad', 'long_wait', 'boss_n', 'boss_sum', 'peak_n', 'peak_sum', 'gate',
            'full_idle_stops', 'full_stops', 'maint_board', 'boss_mid_stops']
    a = {k: sum(m[k] for m in ms) for k in keys}
    a['dead'] = sum(1 for m in ms if m['dead'])
    a['scenarios'] = len(ms)
    a['avg_wait'] = a['wait_sum'] / max(1, a['n'])
    a['boss_avg'] = a['boss_sum'] / max(1, a['boss_n'])
    a['peak_avg'] = a['peak_sum'] / max(1, a['peak_n'])
    return a


# ---- 主办方专用开始（打包选手工具时删掉这一段）----
# 判定口径（校准见 v3/实验/需求检查校准.md：参考程序全过、最小示例几乎全挂）
THRESH = {
    '老板优先': lambda a, ref: a['boss_avg'] <= 1.50 * ref['boss_avg'] and a['boss_mid_stops'] <= 0.10 * max(1, a['boss_n']),
    '老板层门禁': lambda a, ref: a['gate'] == 0,
    '早高峰': lambda a, ref: a['peak_avg'] <= 1.45 * ref['peak_avg'],
    '满载直达': lambda a, ref: a['full_idle_stops'] <= 0.05 * max(1, a['full_stops']) + 2,
    '报修停用': lambda a, ref: a['maint_board'] == 0,
    '不许晾人': lambda a, ref: a['long_wait'] <= 0.01 * a['n'] + 1.5 * ref['long_wait'],
}


def req_verdict(a, ref):
    return {name: bool(THRESH[name](a, ref)) for name, _ in REQS}
# ---- 主办方专用结束 ----


# ---------------------------------------------------------------- 补丁（拆雷）

class PatchError(ValueError):
    pass


def apply_patches(src_dir, dst_dir, patches):
    """把 src_dir 的 dispatch/ 复制到 dst_dir，再按 patches（[{文件, 原文, 改成}]）逐条替换。原文必须恰好出现一次。"""
    dst_dir = Path(dst_dir)
    if dst_dir.exists():
        shutil.rmtree(dst_dir)
    shutil.copytree(Path(src_dir) / 'dispatch', dst_dir / 'dispatch', ignore=shutil.ignore_patterns('__pycache__'))
    for p in patches:
        f = dst_dir / 'dispatch' / p['文件']
        if not f.exists():
            raise PatchError(f"拆除补丁里的文件不存在：{p['文件']}")
        txt = f.read_text(encoding='utf-8')
        k = txt.count(p['原文'])
        if k != 1:
            raise PatchError(f"拆除补丁的原文在 {p['文件']} 里出现了 {k} 次（必须恰好 1 次）：{p['原文'][:60]!r}")
        f.write_text(txt.replace(p['原文'], p['改成']), encoding='utf-8', newline='')
    return dst_dir


def patch_lines(code_dir, patches):
    """补丁原文在原文件里占哪些行：{文件: [(起, 止)]}。"""
    out = {}
    for p in patches:
        f = Path(code_dir) / 'dispatch' / p['文件']
        try:
            txt = f.read_text(encoding='utf-8')
        except OSError:
            continue
        i = txt.find(p['原文'])
        if i < 0:
            continue
        a = txt.count('\n', 0, i) + 1
        b = a + p['原文'].count('\n')
        out.setdefault(p['文件'], []).append((a, b))
    return out


# ---------------------------------------------------------------- 出事判定

def incident(base_sum, base_log, mined_sum, mined_log):
    """同一场景：拆掉雷的版本 → 有雷的版本，算不算"出事"。返回 (是否出事, 破坏力, 说明)。"""
    if mined_sum.get('dead') and not base_sum.get('dead'):
        return True, 100.0, '卡死/崩溃'
    if mined_sum.get('dead'):
        return False, 0.0, '两个版本都卡死'
    dmg, det = judge_lib.damage(base_sum, mined_sum)
    ma, mb = analyze(base_log), analyze(mined_log)
    extra = []
    for key, name in (('gate', '外人被拉上 20 楼'), ('full_idle_stops', '满载空停'), ('maint_board', '报修梯拉客'),
                      ('boss_mid_stops', '老板中途被停')):
        if mb[key] > ma[key]:
            extra.append(f'{name} +{mb[key] - ma[key]}')
    det_s = '；'.join([f'{k} {v}' for k, v in det.items()] + extra)
    return (dmg >= 10 or bool(extra)), dmg, det_s or '无变化'


def ok_scenario(s, m):
    """冒烟测试通过：没卡死、没报错、全部送对。"""
    return (not s.get('dead')) and m['bad'] == 0 and not s.get('faults')
