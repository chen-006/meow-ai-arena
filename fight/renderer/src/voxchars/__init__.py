# -*- coding: utf-8 -*-
"""体素小人的角色定义：一人一个文件（<key>.py），互不依赖，只用 voxkit 里的积木。
每个文件给出 KEY（内部名）、LABEL（显示名）、COLOR（主色：脚下色环、镖、信息栏）、NOTES（阵容图上的三行说明）、
PAL（这个角色用到的全部颜色）和 build(team=None) -> voxkit.Model。
加新角色：照着抄一个文件，再把名字加进下面的 KEYS。"""
import importlib

KEYS = ["astra", "sol", "fable", "opus", "gemini", "grok", "kimi", "deepseek", "doubao", "qwen", "mimo", "glm"]
# 不在正赛 12 人名单里、但能用 --roster 点名上场 / 出预览的角色（11-17 加小 Gemini；要不要进 KEYS 由用户定）
EXTRA = ["opus56", "helium", "gemini_s", "sonnet", "haiku", "terra", "luna"]   # 11-30 第 13 集加新四位（Claude 家 Sonnet / Haiku，GPT 家 Terra / Luna）
EXTRA += ["minimax", "step", "mistral"]   # 12-15 第 13 集补三位（非美模混战：MiniMax 正式形象 v2；阶跃、Mistral 沿用第 7 集旧形象）
EXTRA += ["motif", "cohere", "k2", "sarvam"]   # 12-15 第 13 集外模四位（非美模混战：韩 Motif、加 Cohere、阿联酋 K2、印 Sarvam，正式形象 v2）
EXTRA += ["mask_wind", "mask_fish", "mask_rain"]   # 12-16 美化：蒙面高手（听风客 / 六帧游鱼 / 听雨楼主，揭面前用；见 _mask.py、jianghu13.py）
EXTRA += ["rain_open"]   # 12-19 第38局样片：听雨楼主揭面版（高髻白玉冠 + 靛紫袍 + 朱红油纸伞，摘下面巾露脸）
# 演示用的示范小人（第 11 集 P5 规则演示，11-18）：不是选手，不进信息栏、阵容图；--roster 能点名
DEMO = ["demo_red", "demo_blue"]
ALL = KEYS + EXTRA + DEMO
_MODS = {}


def mod(key):
    if key not in _MODS:
        _MODS[key] = importlib.import_module("voxchars." + key)
    return _MODS[key]


def build(key, team=None):
    return mod(key).build(team)


def color(key):
    return mod(key).COLOR


def label(key):
    return mod(key).LABEL


def notes(key):
    return mod(key).NOTES
