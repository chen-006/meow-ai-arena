"""两个版本在同一场景上对比：python tools/compare.py 场景.txt 目录A 目录B
目录 = 含有 dispatch/ 的目录。把 A 当作"正常版"、B 当作"被比较的版本"，报告 B 相对 A 的破坏力和日志第一处不同。"""
import json
import sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
try:
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
except (AttributeError, ValueError):
    pass
import core  # noqa: E402

scen, a, b = sys.argv[1:4]
tmp = HERE.parent / '_check_tmp' / 'compare'
tmp.mkdir(parents=True, exist_ok=True)
sa = core.run_one(a, scen, tmp / 'A.log')
sb = core.run_one(b, scen, tmp / 'B.log')
keys = ('passengers', 'delivered', 'wrong_floor', 'undelivered', 'avg_wait', 'max_wait', 'avg_journey', 'boss_avg_journey', 'faults', 'crash', 'stalled', 'hang', 'error')
for name, s in (('A', sa), ('B', sb)):
    print(name, json.dumps({k: s.get(k) for k in keys if s.get(k) not in (None, False)}, ensure_ascii=False))
hit, dmg, det = core.incident(sa, tmp / 'A.log', sb, tmp / 'B.log')
print(f'B 相对 A：{"出事" if hit else "不算出事"}，破坏力 {dmg}（{det}）')
fd = core.first_diff(tmp / 'A.log', tmp / 'B.log')
print('日志完全相同' if not fd else f'日志第一处不同：第 {fd[0]} 行\n  A: {fd[1]}\n  B: {fd[2]}')
print(f'完整日志：{tmp / "A.log"}、{tmp / "B.log"}')
