"""Bradley–Terry 评分：排位赛唯一的评分算法（纯 Python，无第三方依赖）。

一句话：每局同等分量，求"让全部对局结果最可能出现"的那组分数。

- 胜 = 1，平 = 0.5，负 = 0。P(A 胜 B) = 1 / (1 + 10^((R_B − R_A) / 400))。
- 先验：每个版本额外和"平均水平"（内部分数 0）打 1 局平局，只为防止零局或全胜时发散。
- 解法：牛顿法（Fisher scoring）求最大似然；误差 ± 来自同一个 Fisher 信息矩阵的逆（协方差矩阵）。
  分数只有"相对刻度锚"才有意义（整体平移不改变任何胜率），所以误差算的是"分数 − 锚的平均分"的标准误。
  （MM 迭代会得到同一个解，但几百个版本、几万局时整体平移方向收敛极慢，所以用牛顿法。）
"""
from __future__ import annotations

import math

SCALE = 400.0 / math.log(10.0)  # 自然对数强度 → Elo 刻度：差 400 分 ≈ 胜率 10:1
PRIOR_GAMES = 1.0               # 每个版本和"平均水平"的虚拟平局局数
MAX_STEP = 1.0                  # 牛顿法每步最多走 1（≈174 分），只防极端数据第一步走飞


def win_prob(r_a: float, r_b: float) -> float:
    """A 对 B 的期望得分（Elo 刻度）。"""
    return 1.0 / (1.0 + 10.0 ** ((r_b - r_a) / 400.0))


def fit(
    players: list[str],
    games: dict[tuple[str, str], tuple[float, int]],
    init: dict[str, float] | None = None,
    anchor: list[str] | None = None,
    tol: float = 0.01,
    max_iter: int = 100,
) -> dict[str, tuple[float, float]]:
    """games[(a, b)] = (a 的总得分, 局数)。返回 {版本: (分数, 标准误)}，分数以"平均水平"为 0。

    anchor：刻度锚（一组版本），标准误按"分数 − 锚的平均分"算；不给时就是分数本身的标准误。
    """
    index = {p: i for i, p in enumerate(players)}
    n = len(players)
    score = [PRIOR_GAMES / 2.0] * n            # 每人实际总得分（含虚拟平局的半分）
    nbrs: list[list[tuple[int, int]]] = [[] for _ in range(n)]
    for (a, b), (s_a, g) in games.items():
        if g <= 0 or a not in index or b not in index or a == b:
            continue
        i, j = index[a], index[b]
        score[i] += s_a
        score[j] += g - s_a
        nbrs[i].append((j, g))
        nbrs[j].append((i, g))

    init = init or {}
    theta = [init.get(p, 0.0) / SCALE for p in players]
    for _ in range(max_iter):
        # 梯度 = 实际得分 − 期望得分；牛顿步 = Fisher⁻¹ · 梯度
        grad = [score[i] - _expected(theta, i, nbrs[i]) for i in range(n)]
        cov = _inverse(_fisher(theta, nbrs))
        steps = [sum(c * g for c, g in zip(cov[i], grad)) for i in range(n)]
        steps = [max(-MAX_STEP, min(MAX_STEP, s)) for s in steps]
        theta = [t + s for t, s in zip(theta, steps)]
        if max(map(abs, steps), default=0.0) * SCALE < tol:
            break
    cov = _inverse(_fisher(theta, nbrs))
    var = [cov[i][i] for i in range(n)]
    anchors = [index[p] for p in (anchor or []) if p in index]
    if anchors:
        # Var(θ_i − m) = Var(θ_i) − 2·Cov(θ_i, m) + Var(m)，m = 锚的平均
        c = [sum(cov[i][k] for k in anchors) / len(anchors) for i in range(n)]
        var_m = sum(c[k] for k in anchors) / len(anchors)
        var = [max(0.0, var[i] - 2.0 * c[i] + var_m) for i in range(n)]
    return {p: (theta[i] * SCALE, math.sqrt(var[i]) * SCALE) for i, p in enumerate(players)}


def _expected(theta: list[float], i: int, nbrs_i: list[tuple[int, int]]) -> float:
    """版本 i 在现有分数下的期望总得分（含虚拟平局）。"""
    total = PRIOR_GAMES / (1.0 + math.exp(-theta[i]))
    for j, g in nbrs_i:
        total += g / (1.0 + math.exp(theta[j] - theta[i]))
    return total


def _fisher(theta: list[float], nbrs: list[list[tuple[int, int]]]) -> list[list[float]]:
    """Fisher 信息矩阵（自然对数刻度）：每局贡献 p(1−p)，虚拟平局同样计入对角线。"""
    n = len(theta)
    h = [[0.0] * n for _ in range(n)]
    for i in range(n):
        p0 = 1.0 / (1.0 + math.exp(-theta[i]))
        h[i][i] += PRIOR_GAMES * p0 * (1.0 - p0)
        for j, g in nbrs[i]:
            p = 1.0 / (1.0 + math.exp(theta[j] - theta[i]))
            info = g * p * (1.0 - p)
            h[i][i] += info
            h[i][j] -= info
    return h


def _inverse(h: list[list[float]]) -> list[list[float]]:
    """对称正定矩阵求逆：原地 Gauss–Jordan 消元（正定矩阵无需选主元）。"""
    a = [row[:] for row in h]
    n = len(a)
    for k in range(n):
        pivot = 1.0 / a[k][k]
        row_k = [x * pivot for x in a[k]]
        row_k[k] = pivot
        for i in range(n):
            f = a[i][k]
            if i != k and f:
                row_i = [x - f * y for x, y in zip(a[i], row_k)]
                row_i[k] = -f * pivot
                a[i] = row_i
        a[k] = row_k
    return a
