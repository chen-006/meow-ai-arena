"""Elo 尺的榜单，口径跟往期（第 11、13 集）一样，拟合直接用第 13 集的 bt.py：
- Bradley-Terry，胜 1、平 0.5；每对交过手的加一局虚拟平局；差 400 分 ＝ 胜负比 10:1。零点是中档陪练（往期是全体平均或基准程序）。
- 1v1 用每一局的胜负；多人赛把每局的名次拆成两两胜负（名次在前算赢，并列算平，6 人局拆出 15 组）。
- 总分 = 1v1 实力值 × w + 多人实力值 × (1-w)。
- 误差：95% 区间，按"同一张图换座位的那几局"整块重抽样；1v1 在每一对内部抽，多人赛在全部桌里抽。每次重新拟合、重新归零、重新合成。"""
import collections as co, random
import bt
def pairs(rows):
    D, F = [], []
    for r in rows:
        S = r['seats']
        for i, a in enumerate(S):
            for j in range(i+1, len(S)): x, y = r['rank'][i], r['rank'][j]; (D if len(S) == 2 else F).append(dict(map=(r.get('tag2') or r['key'].rsplit('_', 1)[0] if len(S) == 2 else 'ffa', r['key']), a=a, b=S[j], score=1. if x < y else .5 if x == y else 0.))
    return D, F
def _boot(rows, names, zero, B, rng):
    T = bt.tally(rows); maps = list(T); st = co.defaultdict(list); [st[m[0]].append(m) for m in maps]; p = bt.fit(bt.merge(T, maps), names, zero); s0 = {n: (v or 0)/bt.SCALE for n, v in p.items()}; out = []
    for _ in range(B):
        try: out.append(bt.fit(bt.merge(T, [m for g in st.values() for m in rng.choices(g, k=len(g))]), names, zero, start=s0, tol=1e-6))
        except ValueError: out.append(None)
    return p, out
def ci(v, x): v = sorted(v); return [min(x, v[int(.025*(len(v)-1))]), max(x, v[-1-int(.025*(len(v)-1))])] if len(v) >= 20 else [x, x]
def rate(rows, names, zero, w=.6, B=500, seed=1):
    """返回按总分从高到低的列表，每项 name、elo、duel、ffa 和各自的 95% 区间；以及相邻两名差距是不是在误差内"""
    D, F = pairs(rows); g = random.Random(seed); d, db = _boot(D, names, zero, B, g); f, fb = _boot(F, names, zero, B, g) if F else (d, db)
    mix = lambda x, y, n: w*x[n]+(1-w)*y[n]; ok = [(x, y) for x, y in zip(db, fb) if x and y and None not in x.values() and None not in y.values()]; T = {n: mix(d, f, n) for n in names}; o = sorted(names, key=lambda n: -T[n])
    out = [dict(name=n, elo=T[n], elo_ci=ci([mix(x, y, n) for x, y in ok], T[n]), duel=d[n], duel_ci=ci([x[n] for x, _ in ok], d[n]), ffa=f[n], ffa_ci=ci([y[n] for _, y in ok], f[n])) for n in o]
    for a, b in zip(out, out[1:]): c = ci([mix(x, y, a['name'])-mix(x, y, b['name']) for x, y in ok], a['elo']-b['elo']); b['tie_with_prev'] = c[0] <= 0
    return out
def pm(v, c): return f'{v:+.0f} ±{(c[1]-c[0])/2:.0f}'
