# -*- coding: utf-8 -*-
"""蒙面高手·听雨楼主（12-16 美化；12-18 改造型；GPT-6.3 正常档对照，揭面前用）：乌发高束白玉冠、月白面巾，靛紫宽袖长袍绣雨丝，
背后斜挎一把收拢的朱红油纸伞。和六帧游鱼（竹斗笠、蓑衣、青灰）从轮廓、主色、道具上都分开。见 _mask.py。"""
from voxchars._mask import build_mask

KEY = "mask_rain"
LABEL = "听雨楼主"
COLOR = "#6A5FB8"
NOTES = ("雨夜靛", ["高髻白玉冠 · 月白面巾", "背后一把朱红油纸伞", "靛紫长袍 · 雨丝纹"])
PAL = dict(robe="#3A3470", robe_d="#28244F", trim="#C9CDEB", sash="#1F1C3A", sash_d="#15132A", pants="#1E1C30",
           boot="#15141F", boot_d="#0C0B12", wrap="#C9CDEB", scarf="#D5DAEA", scarf_hi="#A9B0D0",
           hair="#1B1A28", hair_hi="#3C3A58", jade="#EFE9DA", strap="#B8322A", umb="#CC3B2C", umb_d="#8F231C",
           wood="#4A2C1C", wood_hi="#B98B54")


def build(team=None):
    return build_mask(KEY, PAL, "rain", team)
