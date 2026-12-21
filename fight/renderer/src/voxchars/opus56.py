"""Opus 5.6 保留原衣和橘发，额前系青金发带。"""
from . import opus

KEY = "opus56"
LABEL = "Opus 5.6"
COLOR = "#08746C"
NOTES = ("青金", ["橘色长发", "青金抹额和双飘尾", "橙色星芒"])
PAL = dict(opus.PAL, star="#FF7727", star_c="#FFF4D5")


def headband(head, hz):
    jade, dark, gold = "#07675F", "#084742", "#FFCF67"
    head.slab(-3.12, 3.12, -3.27, -3.02, hz + 3.88, hz + 5.12, jade)
    for left, right in ((-4.06, -2.92), (2.92, 4.06)):
        head.slab(left, right, -2.24, 3.2, hz + 3.88, hz + 5.12, jade)
    for z in (hz + 3.89, hz + 5.02):
        head.slab(-3.13, 3.13, -3.30, -3.265, z, z + 0.10, gold)
        for x in (-4.09, 4.06):
            head.slab(x, x + 0.04, -2.24, 3.2, z, z + 0.10, gold)
    head.slab(-3.1, 3.1, 3.88, 4.13, hz + 3.88, hz + 5.12, dark)
    head.slab(2.66, 4.32, 2.86, 4.28, hz + 3.55, hz + 5.27, jade)
    for j in range(5):
        y, z = 3.55 + j * 0.94, hz + 4.4 + j * 0.23
        head.slab(3.15, 4.11, y, y + 1.1, z, z + 0.86, jade)
        head.slab(3.12, 4.14, y, y + 1.1, z + 0.78, z + 0.90, gold)
        head.slab(3.39, 4.24, y, y + 1.1, hz + 3.72 - j * 0.32, hz + 4.52 - j * 0.32, dark)
        head.slab(3.37, 4.25, y, y + 1.1, hz + 3.66 - j * 0.32, hz + 3.78 - j * 0.32, gold)


def build(team=None):
    return opus.build(team, key=KEY, palette=PAL, headband=headband)
