"""随机策略示例 + 测速：python 示例_随机策略.py [局数] [线程]
4 名球员都随机（自我对弈），以及 A 队随机 vs 各内置 bot，打印每秒模拟步数和比分。"""
import sys, time
import numpy as np
from soccer_env import SoccerEnv, N_MOVE, N_KICK

n = int(sys.argv[1]) if len(sys.argv) > 1 else 256
th = int(sys.argv[2]) if len(sys.argv) > 2 else 8
rng = np.random.default_rng(0)
for opp in ['', 'roles', 'baseline', 'midfield', 'sparring']:
    env = SoccerEnv(n, seed=1, threads=th)
    for g in range(n):
        if opp:
            env.set_opp(g, opp)
    t0 = time.time(); steps = 0; scores = []
    while time.time() - t0 < 6 and len(scores) < n:
        obs = env.obs()
        act = np.stack([rng.integers(0, N_MOVE, (n, 4)), rng.integers(0, N_KICK, (n, 4))], -1)
        rew, done, score = env.step(act)
        steps += 1
        scores += [tuple(score[g]) for g in np.nonzero(done)[0]]
    dt = time.time() - t0
    print(f'对手={opp or "随机(自我对弈)":14s} 局数={n} 线程={th}  {steps*n/dt:9.0f} 局步/秒（含取观察）'
          f'  已完局={len(scores)}  平均比分 A:B={np.mean([s[0] for s in scores]) if scores else float("nan"):.2f}:'
          f'{np.mean([s[1] for s in scores]) if scores else float("nan"):.2f}')
    env.close()
