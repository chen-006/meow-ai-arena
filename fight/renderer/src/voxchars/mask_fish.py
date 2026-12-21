# -*- coding: utf-8 -*-
"""蒙面高手·六帧游鱼（12-16 美化；揭面前用）：竹斗笠压低、青灰面巾，蓑衣披肩（下沿一排草穗），青灰短打长衫。见 _mask.py。"""
from voxchars._mask import build_mask

KEY = "mask_fish"
LABEL = "六帧游鱼"
COLOR = "#3FA08C"
NOTES = ("水青", ["竹斗笠 · 青灰面巾", "蓑衣披肩", "青灰长衫"])
PAL = dict(robe="#3B5A5A", robe_d="#2C4545", trim="#9CCFC4", sash="#2E7C6E", sash_d="#21594F", pants="#2A3434",
           boot="#1D2222", boot_d="#121616", wrap="#8E9C8A", hood="#24302F", hood_d="#1A2322", scarf="#2F4644",
           scarf_hi="#6FA59A", hat="#C9A86A", hat_d="#94743C", cape="#8A7444", cape_d="#5E4C28")


def build(team=None):
    return build_mask(KEY, PAL, "fish", team)
