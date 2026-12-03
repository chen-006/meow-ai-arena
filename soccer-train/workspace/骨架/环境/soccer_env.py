"""soccer_env.py —— 训练环境的 Python 接口（只依赖 numpy；Windows 用 soccer_env.dll，TPU 机器上用 libsoccer_env.so，都已编译好）。

    from soccer_env import SoccerEnv
    env = SoccerEnv(n_games=128, seed=1, threads=8)
    obs = env.obs()                      # [n,4,48] float32，官方特征（见 nnfeat.hpp 顶部说明；可选用）
    raw = env.raw()                      # [n,4,30] int64，裁判发给选手程序的原始数（想自己设计特征就用它）
    rew, done, score = env.step(act)     # act: [n,4,2] int32 官方离散动作（移动 0..8、踢球 0..48）
    rew, done, score = env.step_raw(a)   # a: [n,4,5] int64 原始动作 AX AY KX KY MSG（自定义动作空间用）
    env.set_opp(g, 'baseline')           # 第 g 局的 B 队（2、3 号）交给内置 bot；'' = 由你控制（自我对弈）

  4 名球员的下标：0、1 = A 队（队内 0 号、1 号），2、3 = B 队。每人的观察和动作都是"自己向右进攻"视角，
  所以一个策略可以同时控制 4 个人（输入里带"我是队内几号"）。
  rew[...,0] 进球 +1/失球 -1（队内共享）；rew[...,1] 球向对方球门推进的距离 /12000（开球重置不算）；rew[...,2] 本步有效踢球。
  一局 1200 步结束时 done=1，score 是终局比分 (A, B)，这局随即用新种子自动重开（开球方轮换）。

内置 bot（就是选手包 bots/ 里那几个程序，编进了环境库，速度快得多）：
  'roles'（最弱，按分工冲球、守门）、'baseline'（= bots/baseline.exe，基准）、'midfield'（= 中档陪练）、'sparring'（= 陪练，最强）。
  set_opp(g, 名字) 让第 g 局的 B 队由它控制；expert(名字) 返回它在当前局面下会给 4 名球员的动作（可用来做模仿学习）。
"""
import ctypes
import os

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
_LIB_NAME = 'soccer_env.dll' if os.name == 'nt' else 'libsoccer_env.so'
_LIB_PATH = os.path.join(_HERE, _LIB_NAME)
if not os.path.isfile(_LIB_PATH):
    raise FileNotFoundError(
        f'找不到训练环境动态库：{_LIB_PATH}\n'
        '开源版不带编译产物：请先在 soccer-train/ 目录运行 python build_engine.py 编译生成裁判、陪练和训练环境库。'
    )
_lib = ctypes.CDLL(_LIB_PATH)
_P = ctypes.c_void_p
_lib.env_create.restype = _P
_lib.env_create.argtypes = [ctypes.c_int, ctypes.c_ulonglong, ctypes.c_int]
_lib.env_free.argtypes = [_P]
_lib.env_set_opp.argtypes = [_P, ctypes.c_int, ctypes.c_char_p, ctypes.c_int]
_lib.env_reset.argtypes = [_P, ctypes.c_int, ctypes.c_ulonglong, ctypes.c_int]
_lib.env_obs.argtypes = [_P, _P]
_lib.env_raw.argtypes = [_P, _P]
_lib.env_step.argtypes = [_P, _P, _P, _P, _P, _P]
_lib.env_state.argtypes = [_P, _P, _P]
_lib.env_expert.argtypes = [_P, ctypes.c_char_p, _P]

OBS_DIM = _lib.env_obs_dim()
RAW_DIM = _lib.env_raw_dim()
N_MOVE = _lib.env_n_move()
N_KICK = _lib.env_n_kick()
BUILTIN = ['roles', 'plan16', 'plan32_b1.5', 'pro_b0_n128']
BUILTIN_ALIAS = {'roles': 'roles', 'baseline': 'plan16', 'midfield': 'plan32_b1.5', 'sparring': 'pro_b0_n128'}


def _ptr(a):
    return a.ctypes.data_as(ctypes.c_void_p)


class SoccerEnv:
    def __init__(self, n_games=64, seed=1, threads=8):
        self.n = n_games
        self.h = _lib.env_create(n_games, seed, threads)
        self._obs = np.zeros((n_games, 4, OBS_DIM), np.float32)
        self._raw = np.zeros((n_games, 4, RAW_DIM), np.int64)
        self._rew = np.zeros((n_games, 4, 3), np.float32)
        self._done = np.zeros(n_games, np.int32)
        self._score = np.zeros((n_games, 2), np.int32)
        self.opp = [''] * n_games

    def close(self):
        if self.h:
            _lib.env_free(self.h)
            self.h = None

    __del__ = close

    def _check_open(self):
        if not self.h:
            raise RuntimeError('SoccerEnv 已关闭')

    def set_opp(self, g, name, immediate=True):
        self._check_open()
        if not (0 <= g < self.n):
            raise IndexError(f'局号 {g} 越界（共 {self.n} 局）')
        name = BUILTIN_ALIAS.get(name, name)
        if _lib.env_set_opp(self.h, g, name.encode(), 1 if immediate else 0) != 0:
            raise ValueError(f'不认识的内置 bot：{name}')
        self.opp[g] = name

    def reset(self, g, seed, first_kick=0):
        self._check_open()
        if not (0 <= g < self.n):
            raise IndexError(f'局号 {g} 越界（共 {self.n} 局）')
        _lib.env_reset(self.h, g, seed, first_kick)

    def obs(self):
        self._check_open()
        _lib.env_obs(self.h, _ptr(self._obs))
        return self._obs.copy()

    def raw(self):
        self._check_open()
        _lib.env_raw(self.h, _ptr(self._raw))
        return self._raw.copy()

    def step(self, act):
        self._check_open()
        act = np.ascontiguousarray(act, np.int32)
        if act.shape != (self.n, 4, 2):
            raise ValueError(f'step 需要形状 {(self.n, 4, 2)}，收到 {act.shape}')
        self._done[:] = 0
        _lib.env_step(self.h, _ptr(act), None, _ptr(self._rew), _ptr(self._done), _ptr(self._score))
        return self._rew.copy(), self._done.copy(), self._score.copy()

    def step_raw(self, act):
        self._check_open()
        act = np.ascontiguousarray(act, np.int64)
        if act.shape != (self.n, 4, 5):
            raise ValueError(f'step_raw 需要形状 {(self.n, 4, 5)}，收到 {act.shape}')
        self._done[:] = 0
        _lib.env_step(self.h, None, _ptr(act), _ptr(self._rew), _ptr(self._done), _ptr(self._score))
        return self._rew.copy(), self._done.copy(), self._score.copy()

    def expert(self, name):
        """内置 bot 在当前局面下给 4 人的动作 [n,4,5]（int64，自己视角），模仿学习用。"""
        self._check_open()
        name = BUILTIN_ALIAS.get(name, name)
        out = np.zeros((self.n, 4, 5), np.int64)
        if _lib.env_expert(self.h, name.encode(), _ptr(out)) != 0:
            raise ValueError(name)
        return out

    def state(self):
        self._check_open()
        s = np.zeros((self.n, 2), np.int32)
        t = np.zeros(self.n, np.int32)
        _lib.env_state(self.h, _ptr(s), _ptr(t))
        return s, t
