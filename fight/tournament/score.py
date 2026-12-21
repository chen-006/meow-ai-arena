"""从逐局结果重算两张个人榜和四场上山打 Boss 的胜负，并和 results/ 里的成绩逐项核对。只要 Python 3.9+，不用编译、不用第三方包。

    python tournament/score.py              全部核对（在 fight/ 下运行）
    python tournament/score.py --quick      个人榜不做重抽样，只核对实力值和名次
    python tournament/score.py 海选17       只核对一张榜（海选17 / 总榜20 / boss）
"""
import gzip
import json
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
RES = HERE.parent / 'results'
sys.path.insert(0, str(HERE))
import rating  # noqa: E402

FFA_POINTS = [3, 2, 1, 0]
KILL_POINTS = 1


def load_rows(tag):
    with gzip.open(RES / f'{tag}_逐局.jsonl.gz', 'rt', encoding='utf-8') as f:
        return [json.loads(x) for x in f]


def observations(rows):
    """和比赛时出榜脚本同一套换算：一对一名次高的赢；四人局名次分 3/2/1/0（并列平分）+ 每击杀 1 分。"""
    obs = []
    for r in rows:
        pl = r['players']
        if r['mode'] == 0:
            obs.append((dict(mode=0, map=r['map'], names=r['names']), {p['name']: -p['rank'] for p in pl}))
        else:
            ranks = [p['rank'] for p in pl]
            val = {}
            for p in pl:
                same = ranks.count(p['rank'])
                better = sum(x < p['rank'] for x in ranks)
                val[p['name']] = sum(FFA_POINTS[better:better + same]) / same + KILL_POINTS * p['kills']
            obs.append((dict(mode=1, map=r['map']), val))
    return obs


def close(a, b):
    if isinstance(a, float) or isinstance(b, float):
        return a is not None and b is not None and abs(a - b) < 1e-6
    if isinstance(a, (list, tuple)):
        return b is not None and len(a) == len(b) and all(close(x, y) for x, y in zip(a, b))
    return a == b


def board(tag, quick):
    off = json.loads((RES / f'{tag}_成绩.json').read_text(encoding='utf-8'))
    names = list(json.loads((RES / f'{tag}_编译.json').read_text(encoding='utf-8')))
    rows = load_rows(tag)
    obs = observations(rows)
    seed = off['draw_seed']
    lot = names.copy()
    random.Random(seed + ':ranking').shuffle(lot)
    res = rating.individual(obs, names, lot, seed, boot=0 if quick else off['boot_requested'])
    bad = []
    if len(rows) != off['games']['total']:
        bad.append(f'局数 {len(rows)} != {off["games"]["total"]}')
    if res['ranking'] != off['ranking']:
        bad.append('名次顺序')
    keys = ['rating', 'duel_rating', 'ffa_rating', 'rank']
    if not quick:
        keys += ['rating_ci95', 'duel_rating_ci95', 'ffa_rating_ci95', 'rank_ci95']
    for n in names:
        for k in keys:
            if not close(res['players'][n][k], off['players'][n][k]):
                bad.append(f'{n}.{k}: 重算 {res["players"][n][k]} 原 {off["players"][n][k]}')
    if not quick:
        for a, b in zip(res['gaps'], off['gaps']):
            if a['within_error'] != b['within_error'] or not close(a['diff'], b['diff']):
                bad.append(f'相邻两名 {a["higher"]} / {a["lower"]} 的差')
    print(f'\n== {tag}：{len(rows)} 局，{len(names)} 个程序')
    for i, n in enumerate(res['ranking'], 1):
        print(f'{i:2}  {n:10} {res["players"][n]["rating"]:+8.1f}')
    if bad:
        print('核对不一致：\n  ' + '\n  '.join(bad[:20]))
        return False
    what = '实力值和名次' if quick else '实力值、区间、名次和误差判断'
    print(f'核对通过：{len(names)} 个程序的{what}与 results/{tag}_成绩.json 一致。')
    return True


def boss():
    off = json.loads((RES / 'boss' / '成绩.json').read_text(encoding='utf-8'))
    ok = True
    print('\n== 上山打 Boss（3000 血对 3000 血，各 200 局）')
    for tag, want in off.items():
        rows = [json.loads(x) for x in (RES / 'boss' / f'{tag}_逐局.jsonl').read_text(encoding='utf-8').splitlines() if x]
        boss_wins = team = draw = 0
        for r in rows:
            boss_team = 0    # match.py boss 里 Boss 固定是 0 队，挑战方是 1 队
            if r['winner_team'] == boss_team:
                boss_wins += 1
            elif r['winner_team'] == 1:
                team += 1
            else:
                draw += 1
        same = (team, boss_wins, draw) == (want['挑战方胜'], want['Boss胜'], want['平'])
        ok &= same
        print(f'{tag}：{len(rows)} 局，挑战方 {team} : Boss {boss_wins}，平 {draw}  ' + ('核对通过' if same else f'不一致：{want}'))
    return ok


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    args = [a for a in sys.argv[1:] if a != '--quick']
    quick = '--quick' in sys.argv
    todo = args or ['海选17', '总榜20', 'boss']
    ok = True
    for t in todo:
        ok &= boss() if t == 'boss' else board(t, quick)
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
