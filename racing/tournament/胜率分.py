"""比赛计分用胜率（12-30 用户定），天梯、守关、跨轮对比仍用 Elo（实力值.py、bt.py）。
- 对每个对手的得分率（胜 1、平 0.5）先各自算，再对所有对手平均，乘 100。只算 players 之间的对局，陪练不算。
- 多人赛：每局把名次拆成两两，排在前面算赢，并列算半局。
- 误差：95%，同一张图换座位的那几局捆成一组重抽。"""
import collections as co, random, statistics as st
import 实力值
def cells(G):
    """{(甲, 乙): {组: [局数, 甲得分]}}，G 是 实力值.pairs 拆出来的两两记录"""
    X = co.defaultdict(lambda: co.defaultdict(lambda: [0, 0.]))
    for r in G:
        for a, b, s in ((r['a'], r['b'], r['score']), (r['b'], r['a'], 1-r['score'])): c = X[a, b][r['map']]; c[0] += 1; c[1] += s
    return X
def rate(X, who, w=None):
    out = {}
    for a in who:
        v = []
        for b in who:
            g = X.get((a, b))
            if a == b or not g: continue
            n = s = 0
            for k, (c, t) in g.items(): m = 1 if w is None else w.get(k, 0); n += m*c; s += m*t
            if n: v.append(s/n)
        out[a] = 100*st.mean(v) if v else 0.
    return out
def boot(X, who, B, rng):
    """按组重抽：每对对局一层（多人赛所有桌一层）"""
    S = co.defaultdict(set); [S[k[0]].add(k) for (a, b), g in X.items() if a in who and b in who for k in g]; S = {q: sorted(v, key=str) for q, v in S.items()}
    for _ in range(B): w = co.Counter(); [w.update(rng.choices(v, k=len(v))) for v in S.values()]; yield rate(X, who, w)
def table(rows, who, w=.6, B=300, seed=1):
    """返回 {名字: dict(score, duel, ffa, ci…)} 和重抽结果"""
    D, F = map(cells, 实力值.pairs(rows)); g = random.Random(seed); d, f = rate(D, who), rate(F, who) if F else {}; mix = lambda a, b, n: w*a[n]+(1-w)*b[n] if F else a[n]; bs = [(x, y) for x, y in zip(boot(D, who, B, g), boot(F, who, B, g) if F else [None]*B)]; h = lambda v: (sorted(v)[int(.975*(len(v)-1))]-sorted(v)[int(.025*(len(v)-1))])/2
    return {n: dict(score=mix(d, f, n), score_err=h([mix(x, y, n) for x, y in bs]), duel_rate=d[n], ffa_rate=f.get(n)) for n in who}, [{n: mix(x, y, n) for n in who} for x, y in bs]
