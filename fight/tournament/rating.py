"""第 13 集海选个人榜 + 阵营对比。个人榜部分由第 11 集 主办方的 rating.py 原样复制（12-01），只改了说明文字；阵营对比是新加的 camps()。

个人榜口径（和 RULES.md 第 13 节一致）：

- 一对一实力值：全部一对一小局，胜 1、平 0.5、负 0。
- 四人局实力值：每一小局里四个人两两比较这局的得分（名次分 + 击杀分），高的算赢、相同算平，一局 6 组比较；用全部比较拟合。
- 拟合用 bt.py（A07 足球的现成实现）：每对交过手的加一局虚拟平局、刻度 400/ln10（差 400 ≈ 10:1）。
- 零点：全体选手的平均 = 0（两项各自归零）。
- 个人实力值 = (一对一实力值 + 四人局实力值) / 2，高的靠前；相同先比一对一实力值，仍相同按固定抽签 lot。
  "相同"按四舍五入到 1e-6 比，避免浮点尾数决定名次。
- 区间：按地图整块重抽样。一对一和四人局各自在本项内部按地图重抽（图数不变），每次两项都重新拟合、各自归零、再平均。
  个人实力值、两项实力值、名次各取 2.5% / 97.5% 分位；相邻两名"个人实力值之差"在每次重抽样里直接算差，
  差的 95% 区间含 0（下界 ≤ 0）就注明"差距在误差内"，名次不变（没有加赛）。
- 速度：先按"地图 × 配对"汇总成小矩阵（bt.tally），重抽样只合并矩阵（bt.merge）再拟合，不再逐局重抽。
"""
from __future__ import annotations

import math
import random

import bt

ROUND = 6


def pair_rows(observations):
    """observations：[(局, {名字: 得分}), ...]。返回 (一对一行, 四人局比较行)，每行 {"map", "a", "b", "score"}。"""
    duel, ffa = [], []
    for g, values in observations:
        if g['mode'] not in (0, 1):
            continue
        names = list(values) if g['mode'] == 1 else list(g['names'])
        out = duel if g['mode'] == 0 else ffa
        for i, a in enumerate(names):
            for b in names[i + 1:]:
                va, vb = values[a], values[b]
                out.append(dict(map=g['map'], a=a, b=b, score=1.0 if va > vb else 0.5 if va == vb else 0.0))
    return duel, ffa


def _fit(by_map, maps, names, start=None, tol=1e-9):
    pairs = bt.merge(by_map, maps)
    if not pairs:
        return dict.fromkeys(names)
    return bt.fit(pairs, names, None, start=start, tol=tol)


def _combine(d, f):
    return {n: (d[n] + f[n]) / 2 if d.get(n) is not None and f.get(n) is not None else None for n in d}


def _order(names, rating, duel, lot):
    key = lambda n: (rating[n] is None, -round(rating[n] or 0.0, ROUND), -round(duel[n] or 0.0, ROUND), lot.index(n))
    return sorted(names, key=key)


def _interval(values, point):
    s = sorted(values)
    if len(s) < 20 or point is None:
        return None
    low, high = s[int(0.025 * (len(s) - 1))], s[int(math.ceil(0.975 * (len(s) - 1)))]
    return [min(low, point), max(high, point)]


def individual(observations, names, lot, seed, boot=2000):
    """返回 dict(players={名字: {...}}, ranking=[...], gaps=[...], boot=实际重抽样次数, method=...)。"""
    duel_rows, ffa_rows = pair_rows(observations)
    tallies = {'duel': bt.tally(duel_rows), 'ffa': bt.tally(ffa_rows)}
    maps = {k: sorted(v, key=str) for k, v in tallies.items()}
    point = {k: _fit(tallies[k], maps[k], names) for k in tallies}
    rating = _combine(point['duel'], point['ffa'])
    ordered = _order(names, rating, point['duel'], lot)
    start = {k: {n: v / bt.SCALE for n, v in point[k].items() if v is not None} for k in point}
    rng = random.Random(str(seed))
    samples = {k: {n: [] for n in names} for k in ('duel', 'ffa', 'rating', 'rank')}
    gaps = list(zip(ordered, ordered[1:]))
    gap_samples = {p: [] for p in gaps}
    done = 0
    for _ in range(boot if min(len(maps['duel']), len(maps['ffa'])) >= 2 else 0):
        est = {}
        try:
            for k in ('duel', 'ffa'):
                pick = rng.choices(maps[k], k=len(maps[k]))
                est[k] = _fit(tallies[k], pick, names, start=start[k], tol=1e-7)
        except ValueError:
            continue    # 抽到的图里对战关系断开（只在图极少时会发生）
        done += 1
        r = _combine(est['duel'], est['ffa'])
        for k, src in (('duel', est['duel']), ('ffa', est['ffa']), ('rating', r)):
            for n, v in src.items():
                if v is not None:
                    samples[k][n].append(v)
        for i, n in enumerate(_order(names, r, est['duel'], lot), 1):
            samples['rank'][n].append(i)
        for a, b in gaps:
            if r[a] is not None and r[b] is not None:
                gap_samples[a, b].append(r[a] - r[b])
    players = {}
    for i, n in enumerate(ordered, 1):
        rk = sorted(samples['rank'][n])
        players[n] = dict(
            rating=rating[n], rating_ci95=_interval(samples['rating'][n], rating[n]),
            duel_rating=point['duel'][n], duel_rating_ci95=_interval(samples['duel'][n], point['duel'][n]),
            ffa_rating=point['ffa'][n], ffa_rating_ci95=_interval(samples['ffa'][n], point['ffa'][n]),
            rank=i, rank_ci95=[min(i, rk[int(0.025 * (len(rk) - 1))]), max(i, rk[int(math.ceil(0.975 * (len(rk) - 1)))])] if len(rk) >= 20 else None)
    gap_out = []
    for a, b in gaps:
        d = None if rating[a] is None or rating[b] is None else rating[a] - rating[b]
        ci = _interval(gap_samples[a, b], d)
        gap_out.append(dict(higher=a, lower=b, diff=d, ci95=ci, within_error=ci is not None and ci[0] <= 0.0))
    return dict(players=players, ranking=ordered, gaps=gap_out, boot=done, boot_requested=boot,
                maps=dict(duel=len(maps['duel']), ffa=len(maps['ffa'])),
                comparisons=dict(duel=len(duel_rows), ffa=len(ffa_rows)),
                method='Bradley-Terry 实力值（bt.py，胜 1 平 0.5，每对加一局虚拟平局，刻度 400/ln10，全体选手的平均 = 0）。'
                       '一对一用全部小局；四人局每局四人两两比得分（名次分 + 击杀分），一局 6 组比较。'
                       '个人实力值 = 两项平均，高者靠前；相同先比一对一实力值，再按 draw_seed:ranking 固定抽签。'
                       f'区间：两项各自在本项内部按地图整块重抽样（图数不变），每次两项都重新拟合再平均，共 {done} 次，取 2.5%～97.5% 分位；'
                       '相邻两名个人实力值之差的区间含 0 记"差距在误差内"，名次不变、不加赛。区间只反映这些地图和这批对手下的波动。')




# ---------------------------------------------------------------- 阵营对比（第 13 集新加，口径草案，等用户定）

def camps(observations, camp_of, ratings, seed, boot=1000, order=None):
    """两阵营对比。camp_of：{名字: 阵营名}，只认两个阵营；ratings：individual() 的 players。

    主口径（草案）：**交叉对局得分率**，只看两个阵营之间交过手的部分。
      - 一对一：所有"甲阵营的人 对 乙阵营的人"的小局，甲胜 1、平 0.5；甲阵营得分率 = 甲得分 / 交叉局数。
      - 四人混战：每一小局里，分属两个阵营的每一对人比这局得分（名次分 + 击杀分），高的算赢、相同算平；
        甲阵营得分率 = 甲赢的对数（平算半）/ 交叉对数。同阵营之间的比较不计。
      - 合并得分率 = 两项得分率的平均（和个人实力值"两项各占一半"同一个意思）。
    参考：阵营平均实力值（个人实力值的平均；全体平均 = 0，所以人数相同时两边一正一负）、
          交叉对阵表（每一对甲乙选手的一对一得分率）。
    区间：两项各自按地图整块重抽样（和个人榜同一个办法），合并得分率取 2.5%～97.5% 分位。
    """
    names = sorted(camp_of)
    groups = [g for g in (order or []) if g in set(camp_of.values())] or sorted(set(camp_of.values()))
    if len(groups) != 2:
        return None
    A, B = groups
    # 按地图汇总：{mode: {map: [甲得分, 交叉数]}}
    per = {0: {}, 1: {}}
    pair = {}
    for g, values in observations:
        mode = g['mode']
        ns = list(g['names']) if mode == 0 else list(values)
        cell = per[mode].setdefault(g['map'], [0.0, 0])
        for i, a in enumerate(ns):
            for b in ns[i + 1:]:
                ca, cb = camp_of.get(a), camp_of.get(b)
                if ca is None or cb is None or ca == cb:
                    continue
                va, vb = values[a], values[b]
                s = 1.0 if va > vb else 0.5 if va == vb else 0.0
                x, y, sx = (a, b, s) if ca == A else (b, a, 1.0 - s)
                cell[0] += sx
                cell[1] += 1
                if mode == 0:
                    pc = pair.setdefault((x, y), [0.0, 0])
                    pc[0] += sx
                    pc[1] += 1

    def rate(mode, maps):
        w = sum(per[mode][m][0] for m in maps)
        n = sum(per[mode][m][1] for m in maps)
        return (w / n if n else None), n

    maps = {k: sorted(per[k], key=str) for k in per}
    d, nd = rate(0, maps[0])
    f, nf = rate(1, maps[1])
    comb = None if d is None or f is None else (d + f) / 2
    rng = random.Random(str(seed) + ':camps')
    smp = {'duel': [], 'ffa': [], 'comb': []}
    for _ in range(boot if maps[0] and maps[1] else 0):
        dd, _n = rate(0, rng.choices(maps[0], k=len(maps[0])))
        ff, _n = rate(1, rng.choices(maps[1], k=len(maps[1])))
        if dd is None or ff is None:
            continue
        smp['duel'].append(dd); smp['ffa'].append(ff); smp['comb'].append((dd + ff) / 2)

    def ci(v, p):
        return _interval(v, p) if p is not None else None

    avg = {}
    for k in (A, B):
        rs = [ratings[n]['rating'] for n in names if camp_of[n] == k and ratings.get(n, {}).get('rating') is not None]
        avg[k] = sum(rs) / len(rs) if rs else None
    members = {k: [n for n in names if camp_of[n] == k] for k in (A, B)}
    return dict(
        camps=[A, B], members=members,
        duel=dict(rate=d, games=nd, ci95=ci(smp['duel'], d)),
        ffa=dict(rate=f, comparisons=nf, ci95=ci(smp['ffa'], f)),
        combined=dict(rate=comb, ci95=ci(smp['comb'], comb)),
        avg_rating=avg,
        pairs={f'{x}|{y}': dict(score=v[0], games=v[1], rate=v[0] / v[1]) for (x, y), v in sorted(pair.items())},
        boot=len(smp['comb']),
        method=f'交叉对局得分率（{A} 的得分率）：一对一只算两阵营之间的小局；四人混战只算分属两阵营的两人的得分比较；'
               f'合并 = 两项平均。参考：阵营平均实力值。区间按地图整块重抽样 {len(smp["comb"])} 次。')
