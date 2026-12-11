"""第二轮工具的公用部分（只用 judge_lib：跑场景、摘要、破坏力、日志对比）。"""
import concurrent.futures as cf
import sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import judge_lib  # noqa: E402

PKG = HERE.parent
SMOKE = PKG / '冒烟测试'
TMP = PKG / '_check_tmp'


def run(code_dir, scen, log):
    Path(log).parent.mkdir(parents=True, exist_ok=True)
    s = judge_lib.run_case(Path(code_dir).resolve(), Path(scen).resolve(), log_out=Path(log).resolve())
    s['dead'] = judge_lib.is_dead(s)
    return s


def smoke(code_dir, tag):
    st = judge_lib.static_check(code_dir)
    if st:
        return {'静态检查': '；'.join(st)}
    bad = {}
    scens = sorted(SMOKE.glob('*.txt'))
    with cf.ThreadPoolExecutor(6) as ex:
        res = list(ex.map(lambda p: (p.stem, run(code_dir, p, TMP / tag / f'{p.stem}.log')), scens))
    for n, s in res:
        if s['dead']:
            bad[n] = '卡死/报错' + ('：' + s['error'].strip().splitlines()[-1][:200] if s.get('error') else '')
        elif s.get('wrong_floor') or s.get('undelivered'):
            bad[n] = f"送错 {s.get('wrong_floor')} 人、没送到 {s.get('undelivered')} 人"
        elif s.get('faults'):
            bad[n] = f"硬件报错 {s['faults']} 次"
    return bad
