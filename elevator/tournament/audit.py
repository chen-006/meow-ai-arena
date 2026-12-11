"""对一份作品重跑审核（静态检查、冒烟、每颗雷拆前/拆后对比），打印和比赛时一样的审核表。

    cd elevator && python tournament/audit.py astra            # 选手名见 works/ 下的目录
    cd elevator && python tournament/audit.py astra --daily    # 另在 120 个隐藏场景里统计每颗雷“日常真的炸了几次”（慢）

拆前/拆后的日志保留在 elevator/_审核/<选手>/，可以用 engine/run.py --html 对同一个触发场景各出一份回放对比看。
"""
import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'judge'))
import core  # noqa: E402
import mines  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument('seat')
ap.add_argument('--daily', action='store_true')
a = ap.parse_args()
work = ROOT / 'works' / a.seat
if not work.is_dir():
    sys.exit(f'没有这份作品：{work}')
rep = mines.check_work(work, ROOT / '_审核' / a.seat, daily_scens=core.lib_scens() if a.daily else None)
print(mines.to_md(rep, f'{a.seat} 的审核结果'))
