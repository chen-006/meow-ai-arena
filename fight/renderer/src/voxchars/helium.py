"""Helium 与 Neon 共用大 Gemini 的骨架和猫耳，发色和水手服偏紫罗兰。"""
from . import gemini

KEY = "helium"
LABEL = "Helium"
COLOR = "#8950DF"
NOTES = ("紫罗兰", ["蓝紫渐变长发", "猫耳和蓬松长尾", "深紫水手夹克"])
PAL = dict(gemini.PAL, blue="#5632B6", vio="#8548F4", pink="#9660FF", pink_l="#D5B9FF",
           ear_in="#DFCFFF", navy="#33205B", hi="#A38AFF")


def build(team=None):
    return gemini.build(team, key=KEY, palette=PAL)
