# -*- coding: utf-8 -*-
"""蒙面高手·听风客（12-16 美化；揭面前用）：黑巾兜帽、面巾在脑后打结飘两条巾尾，墨蓝长衫 + 银灰流云纹 + 身后短披风。见 _mask.py。"""
from voxchars._mask import build_mask

KEY = "mask_wind"
LABEL = "听风客"
COLOR = "#7A8BB0"
NOTES = ("风灰蓝", ["黑巾兜帽 · 只露双眼", "墨蓝长衫 · 银灰流云纹", "身后短披风"])
PAL = dict(robe="#343C55", robe_d="#262C3E", trim="#A9B6D0", sash="#5F6E92", sash_d="#454F6A", cloak="#1A1D27", band="#B8C2D8",
           pants="#22252E", boot="#17181D", boot_d="#0E0F12", wrap="#6F7C99", hood="#1B1E27", hood_d="#12141A",
           scarf="#101116", scarf_hi="#3A4258")


def build(team=None):
    return build_mask(KEY, PAL, "wind", team)
