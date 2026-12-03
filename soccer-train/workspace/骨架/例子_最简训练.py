"""例子：用骨架的几样工具把"批量采样 → 训练 → 存快照 → 打包成 player.cpp → match.py check"整条路走通。故意写得朴素、很弱。

    python tpu.py run "python ~/kit/骨架/例子_最简训练.py --minutes 0.5" --timeout 300        （约 2 分钟，冒烟测试）
    python tpu.py train ex1 "python ~/kit/骨架/例子_最简训练.py --minutes 20 --threads 8"   （后台跑久一点）
    python tpu.py get example/player.cpp .                                                    （拿回本机，再 python match.py check player.cpp）

做了什么：朴素 PPO（PyTorch，CPU），对手只用最弱的内置 roles bot，输入用环境自带的 48 维特征、输出用自带的离散动作，
网络 48→128→128→58，奖励 = 进球 + 球往前推 + 靠近球。练几分钟会追球、射门，但离基准还很远。
训练中按比赛时钟每 15 分钟往 ~/work/snapshots/ 存一份快照；结束时在 --out-dir（默认 ~/work/example/）写出
player.cpp（可直接提交的单文件源码）和 weights.npz，并在内置对手上快速评测、用 match.py check 检查。

这只是"工具怎么串起来"的例子：特征、动作、网络、奖励、对手、算法、怎么用 TPU（见 tpu_quickstart.py），全都可以换掉或重写。
"""
import argparse
import subprocess
import sys
import time
from pathlib import Path

import numpy as np
import torch
import torch.nn as nn

HERE = Path(__file__).resolve().parent
KIT = HERE.parent
sys.path.insert(0, str(HERE))
from batch_runner import BatchArena, evaluate_policy  # noqa: E402
from pack_tensors import export_source  # noqa: E402
from snapshot import Snapshotter  # noqa: E402

OBS_DIM, N_MOVE, N_KICK = 48, 9, 49
TEMPLATE = HERE / '例子_推理模板.cpp'
NNFEAT = (HERE / '环境' / 'nnfeat.hpp').read_text(encoding='utf-8').replace('#pragma once', '').replace('#include "soccer.hpp"', '')

ap = argparse.ArgumentParser()
ap.add_argument('--minutes', type=float, default=10)
ap.add_argument('--threads', type=int, default=8)
ap.add_argument('--games', type=int, default=64, help='并行局数')
ap.add_argument('--out-dir', default='~/work/example')
ap.add_argument('--snap-dir', default=None, help='快照目录，默认 ~/work/snapshots')
ap.add_argument('--snap-every', type=float, default=15, help='每隔几分钟存一个快照')
ap.add_argument('--no-snap', action='store_true')
ap.add_argument('--no-check', action='store_true', help='结束时不跑 match.py check')
args = ap.parse_args()
torch.set_num_threads(args.threads)
out_dir = Path(args.out_dir).expanduser()
out_dir.mkdir(parents=True, exist_ok=True)

# ---- 网络（例子用的最小 MLP）
HID = 128
pi = nn.Sequential(nn.Linear(OBS_DIM, HID), nn.Tanh(), nn.Linear(HID, HID), nn.Tanh(), nn.Linear(HID, N_MOVE + N_KICK))
vf = nn.Sequential(nn.Linear(OBS_DIM, HID), nn.Tanh(), nn.Linear(HID, HID), nn.Tanh(), nn.Linear(HID, 1))
opt = torch.optim.Adam(list(pi.parameters()) + list(vf.parameters()), lr=3e-4)


def dists(x):
    z = pi(x)
    return torch.distributions.Categorical(logits=z[:, :N_MOVE]), torch.distributions.Categorical(logits=z[:, N_MOVE:])


def tensors_now():
    """当前策略网络 → {名字: numpy 数组}，名字和 例子_推理模板.cpp 约定的一致。"""
    lin = [m for m in pi if isinstance(m, nn.Linear)]
    out = {}
    for i, m in enumerate(lin):
        out[f'l{i}.w'] = m.weight.detach().numpy().copy()
        out[f'l{i}.b'] = m.bias.detach().numpy().copy()
    return out


def export(path):
    t = tensors_now()
    export_source(TEMPLATE, t, path, enc='i8', replace={'//@@NNFEAT@@': NNFEAT})
    np.savez(Path(path).with_suffix('.npz'), **t)       # 原始权重放在快照旁边


# ---- 训练（朴素 PPO：只控制 A 队两人，B 队全交给内置 roles）
N, H = args.games, 128
arena = BatchArena(n_games=N, seed=1, threads=args.threads)
arena.set_builtin_tail({'roles': N})
snap = None if args.no_snap else Snapshotter(args.snap_dir, args.snap_every)
t0 = time.time()
obs = arena.obs()[:, :2]
it = 0
while time.time() - t0 < args.minutes * 60:
    O, A, LP, V, R, D = [], [], [], [], [], []
    goals = [0, 0]
    with torch.no_grad():
        for t in range(H):
            x = torch.from_numpy(obs.reshape(-1, OBS_DIM))
            dm, dk = dists(x)
            am, ak = dm.sample(), dk.sample()
            act = np.zeros((N, 4, 2), np.int32)
            act[:, :2] = torch.stack([am, ak], -1).numpy().reshape(N, 2, 2)
            rew, done, _ = arena.step(act)
            obs2 = arena.obs()[:, :2]
            closer = np.clip(obs[..., 26] - obs2[..., 26], -0.1, 0.1) * (rew[:, :2, 0] == 0)  # 自己离球更近了
            r = rew[:, :2, 0] + rew[:, :2, 1] + 0.3 * closer
            goals[0] += int((rew[:, 0, 0] > 0).sum())
            goals[1] += int((rew[:, 0, 0] < 0).sum())
            O.append(x); A.append(torch.stack([am, ak], -1)); LP.append(dm.log_prob(am) + dk.log_prob(ak))
            V.append(vf(x).squeeze(-1)); R.append(torch.from_numpy(r.reshape(-1).astype(np.float32)))
            D.append(torch.from_numpy(np.repeat(done, 2).astype(np.float32)))
            obs = obs2
        last_v = vf(torch.from_numpy(obs.reshape(-1, OBS_DIM))).squeeze(-1)
    adv, gae = [], torch.zeros_like(last_v)                 # GAE（γ=0.99，λ=0.95）
    for t in reversed(range(H)):
        nv = last_v if t == H - 1 else V[t + 1]
        delta = R[t] + 0.99 * nv * (1 - D[t]) - V[t]
        gae = delta + 0.99 * 0.95 * (1 - D[t]) * gae
        adv.insert(0, gae)
    O, A, LP = torch.cat(O), torch.cat(A), torch.cat(LP)
    ADV = torch.cat(adv)
    RET = ADV + torch.cat(V)
    ADV = (ADV - ADV.mean()) / (ADV.std() + 1e-8)
    for _ in range(3):
        for j in torch.randperm(len(O)).split(4096):
            dm, dk = dists(O[j])
            ratio = torch.exp(dm.log_prob(A[j, 0]) + dk.log_prob(A[j, 1]) - LP[j])
            loss = -torch.min(ratio * ADV[j], ratio.clamp(0.8, 1.2) * ADV[j]).mean()
            loss = loss + 0.5 * ((vf(O[j]).squeeze(-1) - RET[j]) ** 2).mean() - 0.01 * (dm.entropy() + dk.entropy()).mean()
            opt.zero_grad(); loss.backward(); opt.step()
    it += 1
    if snap:
        snap.maybe(export)
    if it % 10 == 0:
        print(f'{(time.time() - t0) / 60:5.1f} 分钟  第 {it} 轮  这一轮进球 {goals[0]} 失球 {goals[1]}', flush=True)
arena.close()

# ---- 打包 + 快速评测 + 检查
cpp = out_dir / 'player.cpp'
export(cpp)
print(f'已写出 {cpp}（{len(cpp.read_text(encoding="utf-8"))} 字符）和 {cpp.with_suffix(".npz")}', flush=True)
if snap:
    snap.save(export)


def act_fn(x):
    with torch.no_grad():
        z = pi(torch.from_numpy(np.ascontiguousarray(x, np.float32).reshape(-1, OBS_DIM))).numpy()
    return np.stack([z[:, :N_MOVE].argmax(1), z[:, N_MOVE:].argmax(1)], -1).reshape(x.shape[0], 2, 2)


for opp, r in evaluate_policy(act_fn, opps=('roles', 'baseline'), seeds=2, threads=args.threads, inputs='obs').items():
    print(f'快速评测（Python 里、确定性动作）对 {opp}：{r["w"]} 胜 {r["d"]} 平 {r["l"]} 负，比分 {r["gf"]}:{r["ga"]}', flush=True)
if not args.no_check:
    rc = subprocess.run([sys.executable, str(KIT / 'match.py'), 'check', str(cpp)], cwd=str(KIT)).returncode
    print('match.py check 通过' if rc == 0 else f'match.py check 没通过（退出码 {rc}）', flush=True)
    sys.exit(rc)
