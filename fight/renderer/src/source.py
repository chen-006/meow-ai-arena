# -*- coding: utf-8 -*-
r"""读输入的唯一入口：渲染器、信息栏、时间表都只调 load()，拿到 match.Match。
  src = "choreo"  → choreo.sample()（手写动作脚本，样片用）
  src = "replay"  → engine_replay.load(回放文件)（引擎回放，格式见 08_算法题\A13_格斗对决\引擎\回放格式.md）
环境变量 FIGHT_SRC / FIGHT_REPLAY 可以代替命令行参数（compose13.py、make13.py 都认）。"""
import os


def load(src=None, replay=None):
    src = src or os.environ.get("FIGHT_SRC", "choreo")
    replay = replay or os.environ.get("FIGHT_REPLAY")
    if src == "replay" or replay:
        import engine_replay
        return engine_replay.load(replay)
    import choreo
    return choreo.sample()
