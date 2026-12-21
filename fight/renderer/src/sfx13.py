# -*- coding: utf-8 -*-
r"""第 38 局格斗音效合成器 v2（12-19 Neon，纯 numpy + wave，零外部依赖）：
改进（基于 v1 整段实听复核）：
- 去掉偏尖锐/电子感的开场轻拍声，全部改为低频更厚实、温暖的武侠/格斗肉搏打击与兵刃金属质感；
- 前 40 秒快放阶段仅保留重击与锁链抓取（节流 ≥0.30s、柔和增益），绝不抢旁白；
- 第 1775 步绝杀下砸与 264:261 反超瞬间加强低频轰鸣与清亮金色和弦，爽感拉满；
- 第 1800 步终场铜钟后严格保留约 0.85 秒干净留白，让「同心破敌，酣畅淋漓！」清亮独立。
"""
import math
import os
import wave
import numpy as np

SR = 48000


def _env_exp(n, tau_s):
    t = np.arange(n, dtype=np.float32) / SR
    return np.exp(-t / max(1e-4, tau_s))


def _lowpass(x, alpha=0.18):
    # 简单稳定的平滑低通，去掉刺耳高频毛刺
    out = np.empty_like(x)
    acc = 0.0
    for k in range(len(x)):
        acc += alpha * (x[k] - acc)
        out[k] = acc
    return out


def _mix(buf, t_sec, sig, gain=1.0, pan=0.0):
    idx = int(round(t_sec * SR))
    if idx >= len(buf) or idx + len(sig) <= 0:
        return
    s0 = max(0, -idx)
    d0 = max(0, idx)
    L = min(len(sig) - s0, len(buf) - d0)
    if L <= 0:
        return
    seg = sig[s0:s0 + L] * gain
    pan = max(-0.75, min(0.75, float(pan)))
    gl = math.sqrt(0.5 * (1.0 - pan))
    gr = math.sqrt(0.5 * (1.0 + pan))
    buf[d0:d0 + L, 0] += seg * gl
    buf[d0:d0 + L, 1] += seg * gr


def _punch(heavy=False, slam=False, epic=False):
    rng = np.random.RandomState(101 if epic else (42 if heavy else 7))
    dur = 0.72 if epic else (0.38 if slam else (0.26 if heavy else 0.14))
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR
    f0 = 155.0 if not heavy else (142.0 if not epic else 135.0)
    f1 = 44.0 if not heavy else (32.0 if not epic else 22.0)
    freq = f1 + (f0 - f1) * np.exp(-t / (0.042 if not epic else 0.095))
    ph = 2.0 * math.pi * np.cumsum(freq) / SR
    body = np.sin(ph) * _env_exp(n, 0.24 if epic else (0.12 if slam else (0.08 if heavy else 0.042)))
    # 温暖闷脆击打声（经平滑低通，不发尖不发嘶）
    noise = _lowpass(rng.randn(n).astype(np.float32), alpha=0.22 if heavy else 0.28)
    crack = noise * _env_exp(n, 0.032 if epic else (0.020 if heavy else 0.012))
    sig = body * (1.0 if epic else 0.82) + crack * (0.48 if epic else 0.30)
    if epic:
        sub = np.sin(2.0 * math.pi * 38.0 * t) * _env_exp(n, 0.36) * 0.78
        shimmer = (np.sin(2.0 * math.pi * 330.0 * t) * 0.12 + np.sin(2.0 * math.pi * 660.0 * t) * 0.08) * _env_exp(n, 0.22)
        sig = sig + sub + shimmer
    # 5ms 柔和起音防爆音
    att = min(n, int(0.004 * SR))
    sig[:att] *= np.linspace(0.0, 1.0, att, dtype=np.float32)
    return np.tanh(sig * 1.35).astype(np.float32)


def _whoosh(dur=0.20):
    rng = np.random.RandomState(19)
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR
    env = np.sin(math.pi * t / dur) ** 1.6
    # 纯暖风声，不用电子正弦扫频（避免听起来像“咻”电子蜂鸣）
    noise = _lowpass(rng.randn(n).astype(np.float32), alpha=0.14)
    return (noise * env * 0.65).astype(np.float32)


def _block():
    n = int(SR * 0.14)
    t = np.arange(n, dtype=np.float32) / SR
    sig = (np.sin(2 * math.pi * 420 * t) * 0.45 + np.sin(2 * math.pi * 810 * t) * 0.28) * _env_exp(n, 0.032)
    return sig.astype(np.float32)


def _chain_zip():
    rng = np.random.RandomState(77)
    n = int(SR * 0.28)
    t = np.arange(n, dtype=np.float32) / SR
    clicks = (np.sin(2 * math.pi * 48 * t) > 0.65).astype(np.float32)
    metal = (np.sin(2 * math.pi * 1680 * t) * 0.32 + np.sin(2 * math.pi * 2640 * t) * 0.22 +
             _lowpass(rng.randn(n).astype(np.float32), 0.35) * 0.25)
    sig = metal * (0.30 + 0.70 * clicks) * _env_exp(n, 0.12)
    return sig.astype(np.float32)


def _chain_catch():
    n = int(SR * 0.28)
    t = np.arange(n, dtype=np.float32) / SR
    sig = (np.sin(2 * math.pi * 740 * t) * 0.42 +
           np.sin(2 * math.pi * 1420 * t) * 0.30 +
           np.sin(2 * math.pi * 2380 * t) * 0.18) * _env_exp(n, 0.08)
    return np.tanh(sig * 1.4).astype(np.float32)


def _super_chime():
    n = int(SR * 0.48)
    t = np.arange(n, dtype=np.float32) / SR
    # 沉稳霸气的武侠聚气低音 + 金石共鸣（去掉高音尖鸣）
    sig = (np.sin(2 * math.pi * 146.8 * t) * 0.55 +
           np.sin(2 * math.pi * 293.7 * t) * 0.35 +
           np.sin(2 * math.pi * 440.0 * t) * 0.22) * _env_exp(n, 0.20)
    att = int(0.015 * SR)
    sig[:att] *= np.linspace(0.0, 1.0, att, dtype=np.float32)
    return sig.astype(np.float32)


def _ko_gong():
    n = int(SR * 0.85)
    t = np.arange(n, dtype=np.float32) / SR
    sig = (np.sin(2 * math.pi * 78 * t) * 0.68 +
           np.sin(2 * math.pi * 124 * t) * 0.35 +
           np.sin(2 * math.pi * 218 * t) * 0.20) * _env_exp(n, 0.30)
    return np.tanh(sig * 1.3).astype(np.float32)


def _flip_chime(positive=True, grand=False):
    n = int(SR * (0.62 if grand else 0.36))
    t = np.arange(n, dtype=np.float32) / SR
    freqs = (523.25, 659.25, 783.99, 1046.5) if grand else ((523.25, 783.99) if positive else (392.0, 293.7))
    sig = np.zeros(n, dtype=np.float32)
    for idx, fr in enumerate(freqs):
        st = int(idx * (0.042 if grand else 0.05) * SR)
        m = n - st
        if m > 0:
            tt = np.arange(m, dtype=np.float32) / SR
            sig[st:] += np.sin(2 * math.pi * fr * tt) * _env_exp(m, 0.26 if grand else 0.13) * (0.28 if grand else 0.20)
    return sig


def _bell():
    """擂台终场铜钟（铛——！），温暖浑厚清亮。"""
    n = int(SR * 0.90)
    t = np.arange(n, dtype=np.float32) / SR
    partials = [(587.3, 0.55, 0.30), (1182.0, 0.30, 0.22), (1778.0, 0.16, 0.15), (2390.0, 0.08, 0.09)]
    sig = np.zeros(n, dtype=np.float32)
    for fr, amp, tau in partials:
        sig += np.sin(2 * math.pi * fr * t) * amp * _env_exp(n, tau)
    sig[:360] += np.sin(2 * math.pi * 1550 * t[:360]) * _env_exp(360, 0.003) * 0.30
    return np.tanh(sig * 1.15).astype(np.float32)


def build_sfx(m, tl, out_wav):
    dur_s = tl.n / 30.0 + 0.5
    buf = np.zeros((int(math.ceil(dur_s * SR)), 2), dtype=np.float32)

    s_light = _punch(heavy=False)
    s_heavy = _punch(heavy=True)
    s_slam = _punch(heavy=True, slam=True)
    s_epic = _punch(heavy=True, slam=True, epic=True)
    s_block = _block()
    s_whoosh = _whoosh()
    s_czip = _chain_zip()
    s_ccatch = _chain_catch()
    s_sup = _super_chime()
    s_ko = _ko_gong()
    s_bell = _bell()
    s_flip_pos = _flip_chime(True, False)
    s_flip_neg = _flip_chime(False, False)
    s_flip_grand = _flip_chime(True, True)

    last_t = {}

    def ok(key, sec, min_gap=0.09):
        if sec - last_t.get(key, -9.0) < min_gap:
            return False
        last_t[key] = sec
        return True

    time_sec = (tl.time_f / 30.0) if tl.time_f is not None else 9999.0

    for e in m.events:
        f = e.get("f", -1)
        if f < 0 or f >= tl.n:
            continue
        sec = f / 30.0
        # 开场头 4 秒保持纯净解说声场；钟响后禁止杂音
        if sec < 4.5 or sec > time_sec + 0.02:
            continue
        typ = e["type"]
        pan = max(-0.65, min(0.65, float(e.get("x", 0.0)) / 12.0)) if "x" in e else 0.0
        gt = tl.frames[f]["gt"]
        in_fast = (65.0 < gt < 1185.0)

        if typ == "hit":
            s_step = e["s"]
            kind = e.get("kind", "light")
            if s_step == 1775:
                _mix(buf, sec, s_epic, gain=1.05, pan=pan)
            elif in_fast:
                # 快放阶段只挑重击轻点缀，绝不形成密集机关枪干扰解说
                if kind in ("heavy", "smash", "launcher", "kick") and ok("fast_hit", sec, 0.34):
                    _mix(buf, sec, s_heavy, gain=0.28, pan=pan)
            elif kind in ("smash", "boom"):
                if ok("heavy", sec, 0.10):
                    _mix(buf, sec, s_slam, gain=0.68, pan=pan)
            elif kind in ("heavy", "launcher", "kick", "super"):
                if ok("heavy", sec, 0.09):
                    _mix(buf, sec, s_heavy, gain=0.58, pan=pan)
            else:
                if ok("light", sec, 0.09):
                    _mix(buf, sec, s_light, gain=0.34, pan=pan)
        elif typ == "block" and not in_fast:
            if ok("block", sec, 0.10):
                _mix(buf, sec, s_block, gain=0.30, pan=pan)
        elif typ == "super":
            _mix(buf, sec, s_sup, gain=0.58, pan=pan)
        elif typ == "chain" and not in_fast:
            if ok("chain", sec, 0.16):
                _mix(buf, sec, s_czip, gain=0.54, pan=pan)
        elif typ == "catch":
            if ok("catch", sec, 0.25 if in_fast else 0.12):
                _mix(buf, sec, s_ccatch, gain=0.32 if in_fast else 0.66, pan=pan)
        elif typ in ("sub", "dash") and not in_fast:
            if ok("whoosh", sec, 0.22):
                _mix(buf, sec, s_whoosh, gain=0.24, pan=pan)
        elif typ == "land" and e.get("kind") == "slam" and not in_fast:
            if ok("slamland", sec, 0.16):
                _mix(buf, sec, s_slam, gain=(0.62 if e["s"] == 1779 else 0.34), pan=pan)
        elif typ == "ko":
            _mix(buf, sec, s_ko, gain=0.76, pan=pan)

    # 关键易主提示音（1776 绝杀反超用宏大金色四音和弦！）
    for step, pos in ((1452, False), (1456, True), (1711, False), (1776, True)):
        f = tl.frame_of(step)
        if step == 1776:
            _mix(buf, f / 30.0, s_flip_grand, gain=0.68, pan=0.0)
        else:
            _mix(buf, f / 30.0, s_flip_pos if pos else s_flip_neg, gain=0.28, pan=0.0)

    # 第 60.0 秒终场铜钟！钟声后 0.55s 柔和收静，留出纯净半拍迎接「同心破敌，酣畅淋漓！」
    if tl.time_f is not None:
        t_bell = tl.time_f / 30.0
        _mix(buf, t_bell, s_bell, gain=0.84, pan=0.0)
        cut_a = int((t_bell + 0.48) * SR)
        cut_b = int((t_bell + 0.64) * SR)
        if cut_b < len(buf):
            ramp = np.linspace(1.0, 0.0, max(1, cut_b - cut_a), dtype=np.float32)[:, None]
            buf[cut_a:cut_b] *= ramp
            buf[cut_b:] = 0.0

    peak = float(np.max(np.abs(buf)))
    if peak > 0.92:
        buf *= (0.92 / peak)
    pcm = np.clip(buf * 32767.0, -32767, 32767).astype(np.int16)
    os.makedirs(os.path.dirname(os.path.abspath(out_wav)), exist_ok=True)
    with wave.open(out_wav, "wb") as wf:
        wf.setnchannels(2)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(pcm.tobytes())
    return out_wav
