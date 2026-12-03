"""骨架工具 1/4：并行批量模拟 + 快速批量评测。只管"跑得多、测得快"，不规定特征、网络、动作空间、奖励或训练算法。

    from batch_runner import BatchArena, evaluate_policy

    arena = BatchArena(n_games=1024, threads=16)        # 1024 局并行（物理就是裁判那份 soccer.hpp，逐位一致）
    n_free = arena.set_builtin_tail({'baseline': 64})  # 末尾 64 局的 B 队交给内置基准，前 n_free 局由你控制两边（自我对弈 / 历史对手…）
    raw = arena.raw()                                  # [N,4,30] 原始局面，和裁判发给选手程序的数完全相同（每人自己视角）
    rew, done, score = arena.step_raw(actions)         # actions: [N,4,5] 原始动作 AX AY KX KY MSG
    res = evaluate_policy(my_act_fn, opps=('baseline', 'midfield', 'sparring'), seeds=8)

raw 每人 30 个数：t left my_score opp_score mate_msg | bx by bvx bvy | 4 名球员各 x y vx vy cd（自己、队友、对手两人）| idx。
环境自带的 48 维特征 / 离散动作（env.obs() / env.step()，见 环境/nnfeat.hpp）也能用，用不用随意。
"""
import sys
from pathlib import Path

import numpy as np


def _import_soccer_env():
    here = Path(__file__).resolve().parent
    for p in (here / '环境', Path.home() / 'kit' / '骨架' / '环境'):
        if (p / 'soccer_env.py').is_file():
            if str(p) not in sys.path:
                sys.path.insert(0, str(p))
            break
    from soccer_env import SoccerEnv
    return SoccerEnv


EVAL_SEEDS = list(range(101, 101 + 64))   # 评测用的固定种子（随便取的，和正式比赛无关）


class BatchArena:
    """SoccerEnv 的薄封装：管理哪些局的 B 队交给内置 bot。底层环境在 self.env，所有原接口都能直接用。"""

    def __init__(self, n_games=256, seed=1, threads=8):
        SoccerEnv = _import_soccer_env()
        self.env = SoccerEnv(n_games=n_games, seed=seed, threads=threads)
        self.n = n_games
        self.builtin_slots = {}  # 局号 -> 内置对手名

    def set_builtin_tail(self, counts: dict, immediate=True):
        """从末尾往前分配内置对手，例如 {'baseline': 32, 'midfield': 32}；其余局的 B 队改回由你控制。
        返回前段由你控制两边的局数 n_free。immediate=False 时这一局踢完才换。"""
        total = sum(counts.values())
        assert total <= self.n, f'内置对手局数 {total} 超过总局数 {self.n}'
        n_free = self.n - total
        for g in range(n_free):
            if g in self.builtin_slots:
                self.env.set_opp(g, '', immediate=immediate)
                del self.builtin_slots[g]
        g = n_free
        for name, cnt in counts.items():
            for _ in range(cnt):
                self.env.set_opp(g, name, immediate=immediate)
                self.builtin_slots[g] = name
                g += 1
        return n_free

    def raw(self):
        """[N,4,30] int64 原始局面。"""
        return self.env.raw()

    def step_raw(self, actions):
        """执行 [N,4,5] 原始动作（B 队交给内置 bot 的局，B 队那两行会被忽略）。返回 (rew, done, score)。"""
        return self.env.step_raw(np.asarray(actions, dtype=np.int64))

    def obs(self):
        """[N,4,48] 环境自带特征（可选用）。"""
        return self.env.obs()

    def step(self, act):
        """[N,4,2] 环境自带离散动作（可选用）。"""
        return self.env.step(act)

    def expert(self, name):
        """内置 bot 在当前局面下会给 4 人的原始动作 [N,4,5]。"""
        return self.env.expert(name)

    def close(self):
        self.env.close()

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.close()


def evaluate_policy(act_fn, opps=('baseline', 'midfield', 'sparring'), seeds=8, threads=8, inputs='raw'):
    """用你的策略（A 队两人）对内置 bot 批量打局，几秒出结果。

    act_fn(x): x 是我方两人的输入，inputs='raw' 时为 [G,2,30] 原始局面，inputs='obs' 时为 [G,2,48] 环境自带特征。
               返回 [G,2,5] 原始动作，或 [G,2,2] 环境自带离散动作（移动, 踢球）。
    seeds: 用几个种子，每个种子打两局（双方各先开球一次）。
    返回 {对手: {'w','d','l','gf','ga','score_rate','net'}}，score_rate 按胜 1 平 0.5 算，net 为场均净胜球。
    注意：这只是训练时量进步用的；正式判分用编译好的 C++ 程序在裁判里打（match.py）。
    """
    SoccerEnv = _import_soccer_env()
    seed_list = list(range(101, 101 + int(seeds)))
    n_games = 2 * len(seed_list)
    out = {}
    for opp in opps:
        env = SoccerEnv(n_games=n_games, seed=1, threads=threads)
        for g in range(n_games):
            env.set_opp(g, opp)
            env.reset(g, seed_list[g // 2], first_kick=g % 2)
        w = d = l = gf = ga = 0
        finished = np.zeros(n_games, bool)
        for _ in range(1200):
            x = (env.raw() if inputs == 'raw' else env.obs())[:, :2]
            a = np.asarray(act_fn(x))
            if a.shape[-1] == 5:
                acts = np.zeros((n_games, 4, 5), np.int64)
                acts[:, :2] = a
                _, done, score = env.step_raw(acts)
            else:
                acts = np.zeros((n_games, 4, 2), np.int32)
                acts[:, :2] = a
                _, done, score = env.step(acts)
            for g in np.nonzero((done > 0) & ~finished)[0]:
                finished[g] = True
                a_s, b_s = int(score[g, 0]), int(score[g, 1])
                gf += a_s
                ga += b_s
                w += a_s > b_s
                d += a_s == b_s
                l += a_s < b_s
            if finished.all():
                break
        env.close()
        n = max(1, w + d + l)
        out[opp] = {'w': w, 'd': d, 'l': l, 'gf': gf, 'ga': ga, 'score_rate': (w + 0.5 * d) / n, 'net': (gf - ga) / n}
    return out
