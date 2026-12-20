# -*- coding: utf-8 -*-
"""开源版加的：外部程序和仓库内素材的位置。出片链会把 src 拷一份快照到 work 目录里跑，所以用环境变量记住渲染器本体在哪。"""
import os
import shutil
from pathlib import Path

ROOT = os.environ.get("FIGHT_ROOT") or os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
os.environ["FIGHT_ROOT"] = ROOT
EP = os.path.dirname(ROOT)                       # fight/
REPO = os.path.dirname(EP)                       # 仓库根目录


def _tool(env, name):
    return os.environ.get(env) or shutil.which(name) or name


BLENDER = _tool("FIGHT_BLENDER", "blender")
FFMPEG = _tool("FIGHT_FFMPEG", "ffmpeg")
ART = os.path.join(REPO, "art")
AVATARS = os.path.join(ROOT, "assets", "avatars")


def font(env, *names):
    """按环境变量、再按常见系统字体找一个中文字体。"""
    if os.environ.get(env):
        return os.environ[env]
    for d in (r"C:\Windows\Fonts", "/usr/share/fonts", "/System/Library/Fonts"):
        for n in names:
            p = os.path.join(d, n)
            if os.path.isfile(p):
                return p
    return os.path.join(r"C:\Windows\Fonts", names[0])
