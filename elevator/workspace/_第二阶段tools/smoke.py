"""跑冒烟测试：python tools/smoke.py 目录（含 dispatch/）"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
try:
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
except (AttributeError, ValueError):
    pass
import pub  # noqa: E402
d = Path(sys.argv[1]) if len(sys.argv) > 1 else pub.PKG / '干净版'
bad = pub.smoke(d, 'smoke_' + d.name)
n = len(list(pub.SMOKE.glob('*.txt')))
print('通过' if not bad else '没通过', f'（{d}）')
for k, v in bad.items():
    print(f' - {k}：{v}')
sys.exit(1 if bad else 0)
