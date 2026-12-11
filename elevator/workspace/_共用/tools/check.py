"""第一轮交卷前自检：python tools/check.py   （和主办方审核同一套逻辑；主办方另外还会在隐藏场景库里统计每颗雷"真实一天"里炸了几次）"""
import sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
try:
    sys.stdout.reconfigure(encoding='utf-8', errors='replace')
except (AttributeError, ValueError):
    pass
import mines  # noqa: E402

work = Path(sys.argv[1]) if len(sys.argv) > 1 else HERE.parent
rep = mines.check_work(work, HERE.parent / '_check_tmp')
print(mines.to_md(rep, '自检结果'))
sys.exit(0 if rep['valid'] and not rep['problems'] and all(m['status'] == '成立' for m in rep['mines']) else 1)
