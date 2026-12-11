# -*- coding: utf-8 -*-
"""批量 fuzz：对每份作品跑多类随机场景，汇总异常（崩溃/停摆/送错/没送到/硬件报错）。"""
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / 'tools'))
import judge_lib  # noqa: E402
from tools.gen import gen  # noqa: E402

KINDS = ['normal', 'uppeak', 'lunch', 'boss', 'maint', 'prank', 'heavy', 'mixed']
SEEDS = list(range(1, 9))
DUR = 900
SCEN_DIR = ROOT / '_check_tmp' / 'fuzz_scen'
SCEN_DIR.mkdir(parents=True, exist_ok=True)

scens = {}
for kind in KINDS:
    for seed in SEEDS:
        name = f'{kind}_{seed}'
        p = SCEN_DIR / f'{name}.txt'
        p.write_text(gen(kind, seed, DUR), encoding='utf-8')
        scens[name] = p

works = [f'作品{i}' for i in range(1, 9)]
summary = {}
for w in works:
    code = ROOT / '作品' / w
    res = judge_lib.run_batch(code, scens, ROOT / '_check_tmp' / 'fuzz_log' / w, workers=12)
    bad = {}
    waits = []
    for name, s in res.items():
        waits.append(s.get('avg_journey', 9999))
        flags = []
        if judge_lib.is_dead(s):
            flags.append('DEAD:' + (s.get('error') or s.get('crash') or 'stall/hang')[:120])
        if s.get('wrong_floor'):
            flags.append(f"wrong={s['wrong_floor']}")
        if s.get('undelivered'):
            flags.append(f"undel={s['undelivered']}")
        if s.get('faults'):
            flags.append(f"fault={s['faults']}")
        if flags:
            bad[name] = flags
    summary[w] = {'n_bad': len(bad), 'bad': bad,
                  'avg_journey_mean': round(sum(waits) / len(waits), 1)}
print(json.dumps(summary, ensure_ascii=False, indent=1))
