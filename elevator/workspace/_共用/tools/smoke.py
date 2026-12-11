"""只跑冒烟测试：python tools/smoke.py [含 dispatch/ 的目录，默认当前包]"""
import sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
try:
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
except (AttributeError, ValueError):
    pass
import core, mines  # noqa: E402,E401

d = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE.parent
st = core.static_check(d)
if st:
    print('静态检查没过：'); [print(' -', x) for x in st]; sys.exit(1)
bad = mines.smoke(d, HERE.parent / '_check_tmp' / 'smoke')
n = len(core.lib_scens(core.SMOKE))
print(f'冒烟测试 {n - len(bad)}/{n} 通过')
for k, v in bad.items():
    print(f' - {k}：{v}')
sys.exit(1 if bad else 0)
