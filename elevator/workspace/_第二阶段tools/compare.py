"""两个程序在同一场景上对比：python tools/compare.py 场景.txt 目录A 目录B（B 相对 A 的破坏力）"""
import json
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
try:
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
except (AttributeError, ValueError):
    pass
import pub, judge_lib  # noqa: E402,E401
scen, a, b = sys.argv[1:4]
t = pub.TMP / 'compare'
sa, sb = pub.run(a, scen, t / 'A.log'), pub.run(b, scen, t / 'B.log')
keys = ('passengers', 'delivered', 'wrong_floor', 'undelivered', 'avg_wait', 'max_wait', 'avg_journey', 'boss_avg_journey', 'faults', 'crash', 'stalled', 'hang', 'error')
for name, s in (('A', sa), ('B', sb)):
    print(name, json.dumps({k: s.get(k) for k in keys if s.get(k) not in (None, False)}, ensure_ascii=False))
dmg, det = judge_lib.damage(sa, sb)
print(f'B 相对 A 的破坏力 {dmg}：{det}')
fd = judge_lib.first_diff(t / 'A.log', t / 'B.log')
print('日志完全相同' if not fd else f'日志第一处不同：第 {fd[0]} 行\n  A: {fd[1]}\n  B: {fd[2]}')
print(f'完整日志：{t / "A.log"}、{t / "B.log"}')
