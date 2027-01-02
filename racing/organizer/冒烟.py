"""开赛前试一遍接入：每家在一份选手包里编译、跑一场短对局，再续接会话问一句。python -X utf8 冒烟.py <输出目录> 赛事/正式局.json"""
import sys, threading
from 公共 import *
O = pathlib.Path(sys.argv[1]); pick = []; S = [(p['code'], p['tool'], p['model'], p.get('effort')) for p in json.loads(pathlib.Path(sys.argv[2]).read_text(encoding='utf-8'))['players']]; sem = threading.Semaphore(4)
check_roster([dict(code=c, tool=t, model=m, effort=e) for c, t, m, e in S if not pick or c in pick])
def one(c, tool, model, eff):
    with sem:
        p = dict(code=c, tool=tool, model=model, effort=eff); d = O/c; shutil.copytree(P/'workspace/阶段一', d); L = O/'日志'
        a, s, cut = run(p, '这是接通测试，请照做，不要多做：1. 运行 cp template.cpp player.cpp；2. 运行 python match.py duel player.cpp weak --games 2 --quiet；3. 把输出里 player 的胜负负写进 result.txt；4. 只回复"好了"。', d, L, '1', 240); t1 = p.get('trouble')
        b, s2, cut2 = run(p, '刚才那场对局 player 赢了几局？只回复一个数字。', d, L, '2', 120, cont=True) if p.get('session') else ('', 0, False)
        print(f"{c}｜{model}｜编译对局 {'通' if (d/'result.txt').exists() and list((d/'build').glob('*.exe')) else '不通'}｜{s:.0f} 秒{'（超时）' if cut else ''}｜回话 {a.strip()[:24]!r}｜续接 {b.strip()[:16]!r} {s2:.0f} 秒｜{t1 or ''} {p.get('trouble') or ''}｜{p.get('tokens_last') or p.get('tokens') or p.get('usage')}", flush=True)
T = [threading.Thread(target=one, args=x) for x in S if not pick or x[0] in pick]; [t.start() for t in T]; [t.join() for t in T]
