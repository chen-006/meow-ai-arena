# -*- coding: utf-8 -*-
"""预设 crown 为王冠庭院暮色，crownrain 为王冠庭院雨夜。
主题场地"道场"（第三轮·场景 11-30 重写，照概念图 dojo_1 / 2 / 3）。
构图层次：前景 = 打磨发亮的木地板（屏幕空间反射照出人和光斑）+ 台前一道朱漆横梁（金色方饰）；
中景 = 一排朱漆方柱（石础、金箍）+ 头顶斗拱和格窗 + 两端障子；柱间是大开口，望出去是庭院：红枫、池塘、石岸、
修剪成团的松、远处的楼阁（窗里亮灯）；远景 = 一层层松林山、雾里的远山。光 = 左上斜射进来的暖光束 + 浮尘 + 飘落的枫叶。
预设：autumn（dojo_1 秋日）、rainnight（dojo_2 雨夜：深色木构、湿石地、灯笼、窗外夜雨和瀑布）、snow（dojo_3 雪景：白木、雪山、雪松、紫色布幡）。"""
import math
import random

import bpy
import numpy as np

import stage_kit as K
import stage_maps as SM
from stage_kit import C, VoxB, jitter
from geom import MeshBuilder

PRESETS = {
    "autumn": dict(
        sky=("#F2DDBE", "#C9D6DC", "#8EB2D4"), fog="#D8C0A0", amb=("#E0C8A8", 0.5),
        sun=((1.0, 0.8, 0.56), 5.0, 205.0, 30.0), rim=((1.0, 0.78, 0.55), 2.2, 40.0, 22.0),
        wood=dict(pillar="#7A2216", pillar_hi="#8E2C1C", beam="#6A2218", dark="#4A2A1E", gold="#C9A048", floor=["#A8642E", "#B4703A", "#9C5A28", "#B87A44"],
                  frieze="#6E2A1C", shoji="#F6E6C8", stone="#8A8680"),
        floor_rough=0.14, floor_wet=0.0, plat="lacquer", lamp="#FFC27A",
        garden="autumn", far=("#4E6A52", "#8A9CB0"), tree=["#B8321E", "#D04A22", "#E06A2A", "#F09038"],
        water="#4E6E78", shafts=((1.0, 0.82, 0.55), 0.26, -1), dust=((1.0, 0.86, 0.6), 0.8),
        fall=["#C8381E", "#E05A22", "#E88A2E", "#B02A1A"], fall_n=40,
        comp=dict(glare=0.55, thr=0.9, gain=(1.04, 1.0, 0.94), lift=(1.0, 0.99, 0.98), vignette=0.26, sat=1.04),
        barrier=dict(col="#46E6FF", pattern="hex")),
    "rainnight": dict(
        sky=("#3E6070", "#22404E", "#0C1A24"), fog="#2C4A56", amb=("#6A8696", 0.78),
        sun=((0.7, 0.8, 1.0), 2.6, 215.0, 48.0), rim=((0.55, 0.75, 1.0), 2.6, 40.0, 24.0),
        wood=dict(pillar="#3A2C26", pillar_hi="#4A3830", beam="#2E2420", dark="#1E1814", gold="#B08A48", floor=["#4A4E58", "#42464F", "#50545E"],
                  frieze="#2A2E36", shoji="#FFD9A0", stone="#4A4E56"),
        floor_rough=0.3, floor_wet=1.0, plat="stone", lamp="#FFC070", lanterns=True,
        garden="night", far=("#1E3A3A", "#2E4C56"), tree=["#1E3A30", "#28483A", "#325444"],
        water="#18283A", shafts=((0.6, 0.75, 1.0), 0.0, -1), dust=None, rain=True,
        fall=None, fall_n=0,
        comp=dict(glare=0.85, thr=0.72, gain=(1.04, 1.0, 0.98), lift=(0.99, 1.0, 1.02), vignette=0.32, sat=1.08, contrast=6.0),
        barrier=dict(col="#FF6AD0", pattern="hex"), night_lamps=True, waterfall=True),
    "snow": dict(
        sky=("#F0EEF6", "#C8D2EC", "#8EA2D8"), fog="#D8DCEC", amb=("#D4DCF0", 0.75),
        sun=((1.0, 0.96, 0.9), 3.6, 210.0, 36.0), rim=((0.85, 0.9, 1.0), 1.8, 40.0, 24.0),
        wood=dict(pillar="#D8D0C8", pillar_hi="#E8E2DA", beam="#C8BEB4", dark="#8E8478", gold="#C9A458", floor=["#CFC8D0", "#C4BEC8", "#D8D2DA"],
                  frieze="#B4AAB4", shoji="#FFF6EA", stone="#B8B4BC"),
        floor_rough=0.35, floor_wet=0.0, plat="marble", lamp="#FFD48A", banners=True,
        garden="snow", far=("#A8B4D4", "#C4CCE4"), tree=["#2E5A4A", "#3A6A58", "#4A7A66"],
        water="#8FA2C0", shafts=((1.0, 0.97, 0.9), 0.1, -1), dust=None, snowfall=True,
        fall=None, fall_n=0,
        comp=dict(glare=0.4, thr=0.95, gain=(1.0, 1.0, 1.03), lift=(1.0, 1.0, 1.03), vignette=0.18, sat=0.98),
        barrier=dict(col="#B06CFF", pattern="hex")),
    # 第八轮（12-16）：王冠庭院 = 宫门暮色（天顶靛蓝 → 紫 → 地平线橙金；金瓦接住最后一点夕照，宫灯和格扇透暖光，飘银杏叶）
    "crown": dict(
        sky=("#F2A262", "#8A5C98", "#1C2050"), fog="#6C5C88", amb=("#9490C0", 0.62),
        sun=((1.0, 0.72, 0.46), 3.4, 205.0, 16.0), rim=((1.0, 0.7, 0.5), 2.6, 40.0, 18.0),
        wood=dict(pillar="#A8301E", pillar_hi="#C03C26", beam="#7A2016", dark="#3A1E1A", gold="#E2B24A",
                  floor=["#B4AEA6", "#BEB8AE", "#A8A29A", "#BAB2A6"], frieze="#7A2016", shoji="#FFD9A0", stone="#D8D4CC"),
        floor_rough=0.32, floor_wet=0.0, plat="marble", lamp="#FFB45A",
        garden="palace", far=("#4A4272", "#7A6E9E"), tree=["#1E3A30", "#28483A"], water="#4A5A80",
        shafts=((1.0, 0.76, 0.48), 0.2, -1), dust=((1.0, 0.82, 0.55), 0.7),
        fall=["#E8B030", "#F0C040", "#D89A20", "#F4D060"], fall_n=34,
        comp=dict(glare=0.72, thr=0.8, gain=(1.05, 1.0, 0.97), lift=(1.0, 0.99, 1.02), vignette=0.3, sat=1.05, contrast=6.0),
        barrier=dict(col="#FFD24A", pattern="hex"), body_sat=0.84, body_dim=0.56, glow_e=1.35,
        # 12-16 第八轮小修：红墙就在人后面 1 米（双阙楼身 y=1.0），原来压暗 / 去饱和从 1.5 米才开始，紧贴人的红墙是满饱和的，
        # 红橙色角色（MiniMax、Mistral）糊进去。改成从 0.2 米起、1.1 米压满（楼身正面那一层就压满），亮度 0.8 → 0.56（墙成更深的朱砂红，红色不丢）、饱和 0.74 → 0.84（压得更深以后饱和不用再压那么多，0.66 会发紫）；人物轮廓光改冷色（暮色天顶的靛蓝），和暖红墙拉开
        body_near=0.2, body_far=1.1, char_rim=(0.74, 0.82, 1.0)),
}


def build_floor(coll, rng, hw, P):
    W = P["wood"]
    vb = VoxB()
    pal = [C(c) for c in W["floor"]]
    X0, X1 = -hw - 24, hw + 24
    y = -2.6
    while y < 7.2:
        w = 0.3
        x = X0 + rng.uniform(0, 2.0)
        while x < X1:
            L = rng.uniform(2.0, 3.8)
            c = jitter(rng.choice(pal), rng, 0.06)
            vb.box(x + 0.006, x + L - 0.006, y + 0.006, y + w - 0.006, -0.08, 0.0, c * 0.8, top=c)
            x += L
        y += w
    vb.box(X0, X1, -2.6, 7.2, -0.2, -0.07, C("#1E120C"))                      # 缝里的暗色
    # 台前横梁（朝镜头的一面）：朱漆梁 + 金色方饰 + 下面一排斗拱块
    fr, gold = C(W["frieze"]), C(W["gold"])
    vb.box(X0, X1, -2.75, -2.6, -0.55, 0.02, fr * 0.9, top=fr, front=fr)
    vb.box(X0, X1, -2.7, -2.45, -1.7, -0.55, fr * 0.6, front=fr * 0.72)
    vb.box(X0, X1, -2.79, -2.75, -0.1, -0.06, gold * 0.8)
    for x in np.arange(X0 + 1.2, X1, 2.6):
        vb.box(x - 0.2, x + 0.2, -2.82, -2.75, -0.48, -0.12, gold * 0.75, front=gold)
        vb.box(x - 0.08, x + 0.08, -2.85, -2.82, -0.36, -0.24, C("#3A2010"))
        for dx in (-0.55, 0.55):                                           # 斗拱块
            vb.box(x + dx - 0.18, x + dx + 0.18, -2.78, -2.6, -1.1, -0.62, fr * 0.85, front=fr)
            vb.box(x + dx - 0.12, x + dx + 0.12, -2.8, -2.62, -1.5, -1.1, fr * 0.7, front=fr * 0.8)
    m = K.mat_px("M_dfloor", texel=0.05, var=0.07, near=6.0, far=40.0, amount=0.3, rough=P["floor_rough"], spec=0.6,
                 wet=P["floor_wet"], wet_scale=0.4, wet_rough=0.04, streak=0.18 if P["floor_wet"] == 0 else 0.0)
    return vb.build("dfloor", [m], coll)


def pillar(vb, x, y, w, H, W, rng, base=True):
    red, hi, gold, stone = C(W["pillar"]), C(W["pillar_hi"]), C(W["gold"]), C(W["stone"])
    if base:
        vb.box(x - w * 0.85, x + w * 0.85, y - w * 0.85, y + w * 0.85, 0.0, 0.55, stone * 0.85, top=stone, front=stone)
        vb.box(x - w * 0.7, x + w * 0.7, y - w * 0.7, y + w * 0.7, 0.55, 0.8, stone * 0.75, front=stone * 0.9)
    vb.box(x - w / 2, x + w / 2, y - w / 2, y + w / 2, 0.8, H, red, front=hi)
    vb.box(x - w / 2 - 0.01, x - w / 2 + 0.12, y - w / 2 - 0.01, y - w / 2 + 0.1, 0.8, H, hi * 1.08)     # 棱上的高光条
    for zz in (2.6, H * 0.55):
        vb.box(x - w / 2 - 0.05, x + w / 2 + 0.05, y - w / 2 - 0.05, y + w / 2 + 0.05, zz, zz + 0.32, gold * 0.7, front=gold)
        vb.box(x - 0.12, x + 0.12, y - w / 2 - 0.08, y - w / 2 - 0.05, zz + 0.06, zz + 0.26, C("#FFE0A0"))


def dougong(vb, x, y, z, W, s=1.0):
    """一组斗拱（往上一层层挑出的方木块）+ 金色端头。"""
    red, dark, gold = C(W["beam"]), C(W["dark"]), C(W["gold"])
    for k in range(3):
        ww = (0.5 + k * 0.45) * s
        zz = z + k * 0.32 * s
        vb.box(x - ww, x + ww, y - 0.3 * s - k * 0.12, y + 0.3 * s, zz, zz + 0.2 * s, red * (0.9 - 0.1 * k), front=red)
        for dx in (-ww, ww):
            vb.box(x + dx - 0.12 * s, x + dx + 0.12 * s, y - 0.36 * s - k * 0.12, y + 0.3 * s, zz + 0.2 * s, zz + 0.32 * s, dark, front=gold * 0.8)


def hall_xs(hw, P):
    """柱列 x（第七轮：每张图可以在 stage_maps.OPTS 里指定，让柱子避开平台、梁搭在柱上）。"""
    if P.get("hall_xs"):
        return np.array(P["hall_xs"], float)
    bay = 9.0
    kk = int((hw + 2 * bay) / bay)
    return bay / 2 + bay * np.arange(-kk, kk)


def build_hall(coll, rng, hw, H, P):
    W = P["wood"]
    vb, vg = VoxB(), VoxB()
    yp = 4.6                                   # 柱列
    xs = hall_xs(hw, P)
    top = H + 2.0
    for x in xs:
        pillar(vb, x, yp, 1.15, top, W, rng)
    # 大梁 + 斗拱 + 格窗带
    red, dark, gold = C(W["beam"]), C(W["dark"]), C(W["gold"])
    zb = H - 1.2
    vb.box(xs[0] - 2, xs[-1] + 2, yp - 0.6, yp + 0.6, zb, zb + 0.9, red * 0.85, front=red)
    vb.box(xs[0] - 2, xs[-1] + 2, yp - 0.66, yp - 0.6, zb + 0.35, zb + 0.5, gold * 0.8)
    for x in np.arange(xs[0], xs[-1], 2.0):
        vb.box(x - 0.2, x + 0.2, yp - 0.68, yp - 0.62, zb + 0.2, zb + 0.66, gold * 0.75)
    for x in xs:
        dougong(vb, x, yp, zb + 0.9, W, s=1.2)
    for x0, x1 in zip(xs[:-1], xs[1:]):
        dougong(vb, (x0 + x1) / 2, yp, zb + 0.9, W, s=0.9)
    vb.box(xs[0] - 2, xs[-1] + 2, yp - 0.7, yp + 0.7, zb + 2.1, zb + 3.2, dark, front=red * 0.8)
    # 格窗（梁下一排透光的小格）
    zw0, zw1 = zb - 1.5, zb - 0.1
    shoji = C(W["shoji"])
    for x0, x1 in zip(xs[:-1], xs[1:]):
        a, b = x0 + 0.7, x1 - 0.7
        vg.box(a, b, yp + 0.25, yp + 0.3, zw0, zw1, shoji * 0.8)
        for xx in np.arange(a, b + 0.01, 0.42):
            vb.box(xx - 0.035, xx + 0.035, yp + 0.18, yp + 0.25, zw0, zw1, dark)
        for zz in np.arange(zw0, zw1 + 0.01, 0.35):
            vb.box(a, b, yp + 0.18, yp + 0.25, zz - 0.035, zz + 0.035, dark)
        vb.box(a - 0.1, b + 0.1, yp - 0.1, yp + 0.3, zw0 - 0.25, zw0, red * 0.8, front=red)
    # 后墙（y 7.2）：中间几跨敞开（望出去是庭院），两端几跨是障子；开口下面一道矮木栏
    yb = 7.2
    for k, (x0, x1) in enumerate(zip(xs[:-1], xs[1:])):
        mid = (x0 + x1) / 2
        closed = abs(mid) > hw - 3.5
        pillar(vb, x0, yb, 0.7, top, W, rng, base=False)
        if closed:
            a, b = x0 + 0.35, x1 - 0.35
            vg.box(a, b, yb + 0.05, yb + 0.1, 0.6, zw0 - 0.3, shoji)
            for xx in np.arange(a, b + 0.01, (b - a) / 6):
                vb.box(xx - 0.04, xx + 0.04, yb - 0.04, yb + 0.05, 0.6, zw0 - 0.3, dark)
            for zz in np.arange(0.6, zw0 - 0.2, 0.9):
                vb.box(a, b, yb - 0.04, yb + 0.05, zz - 0.04, zz + 0.04, dark)
            vb.box(a, b, yb - 0.08, yb + 0.1, 0.0, 0.6, dark, front=red * 0.6)
            vb.box(a, b, yb - 0.08, yb + 0.1, zw0 - 0.3, zw0, red * 0.7, front=red)
        else:
            vb.box(x0, x1, yb - 0.1, yb + 0.15, 0.0, 0.35, C(W["stone"]) * 0.8, top=C(W["stone"]))
            vb.box(x0, x1, yb - 0.06, yb + 0.06, 0.95, 1.05, red * 0.8, top=red)
            for xx in np.arange(x0 + 0.5, x1, 0.6):
                vb.box(xx - 0.04, xx + 0.04, yb - 0.04, yb + 0.04, 0.35, 0.95, red * 0.7)
            vb.box(x0, x1, yb - 0.2, yb + 0.2, zw0 - 0.3, zw0, red * 0.75, front=red)
    # 两端：场地外侧的厚墙（障子 + 柱），墙边一根前柱框住画面
    for sg in (-1, 1):
        xin = sg * (hw + 1.2)
        pillar(vb, xin, 1.7, 1.0, top, W, rng)
        a, b = sorted((xin + sg * 0.6, xin + sg * 14))
        vb.box(a, b, 1.2, 1.4, 0.0, top, dark, front=red * 0.5)
        for xx in np.arange(a + 0.4, b, 1.8):
            vg.box(xx, xx + 1.6, 1.12, 1.18, 0.7, zw0 - 0.4, shoji * 0.9)
            vb.box(xx + 0.78, xx + 0.82, 1.08, 1.12, 0.7, zw0 - 0.4, dark)
            for zz in np.arange(0.7, zw0 - 0.3, 0.8):
                vb.box(xx, xx + 1.6, 1.08, 1.12, zz - 0.03, zz + 0.03, dark)
    m = K.mat_px("M_hall", texel=0.06, var=0.08, near=4.0, far=40.0, amount=0.25, rough=0.5, spec=0.35, dim=0.62, sat=0.85,
                 dim_near=1.5, dim_far=7)
    return [vb.build("hall", [m], coll), vg.build("hall_glow", [K.mat_glow("M_dshoji", 0.95)], coll, shadow=False)]


def build_props(coll, rng, hw, P):
    """器物：青花瓷瓶、陶罐、草编坐垫（柱脚下）。"""
    vb = VoxB()
    W = P["wood"]
    xs = np.arange(-hw - 6, hw + 6, rng.uniform(5.5, 7.0))
    for x in xs:
        x += rng.uniform(-1, 1)
        y = rng.uniform(2.4, 3.6)
        r = rng.random()
        if r < 0.4:          # 大瓶：白底蓝纹
            w = 0.36
            prof = [(0.0, 0.7), (0.15, 0.95), (0.4, 1.0), (0.65, 0.9), (0.8, 0.55), (0.92, 0.42), (1.0, 0.55)]
            h = rng.uniform(1.1, 1.45)
            for (t0, r0), (t1, r1) in zip(prof[:-1], prof[1:]):
                rr = w * (r0 + r1) / 2
                band = 0.3 < t0 < 0.7
                c = C("#E8EEF4") if not band else C("#E8EEF4")
                vb.box(x - rr, x + rr, y - rr, y + rr, h * t0, h * t1, c)
                if band:
                    for q in range(3):
                        xx = x - rr * 0.6 + q * rr * 0.6
                        vb.box(xx - 0.05, xx + 0.05, y - rr - 0.012, y - rr, h * t0 + 0.04, h * t1 - 0.03, C("#2E58B0"))
            vb.box(x - w * 0.95, x + w * 0.95, y - w * 0.95 - 0.006, y - w * 0.9, h * 0.2, h * 0.24, C("#2E58B0"))
        elif r < 0.7:        # 陶罐
            w = rng.uniform(0.22, 0.3)
            h = rng.uniform(0.5, 0.75)
            c = C(rng.choice(["#8A4A2A", "#6E3A22", "#9A5A34"]))
            vb.box(x - w, x + w, y - w, y + w, 0, h * 0.8, c)
            vb.box(x - w * 0.6, x + w * 0.6, y - w * 0.6, y + w * 0.6, h * 0.8, h, c * 0.9)
        else:                # 草编坐垫叠两个
            for k in range(rng.randint(1, 3)):
                vb.box(x - 0.42, x + 0.42, y - 0.42, y + 0.42, k * 0.12, k * 0.12 + 0.1, C("#C8A866"), top=C("#D6B874"))
                vb.box(x - 0.43, x + 0.43, y - 0.43, y - 0.41, k * 0.12 + 0.03, k * 0.12 + 0.06, C("#9C7E44"))
    m = K.mat_px("M_dprops", texel=0.05, var=0.06, amount=0.2, rough=0.3, spec=0.5, dim=0.9, dim_near=3, dim_far=8)
    return vb.build("dprops", [m], coll)


def maple(vb, x, y, rng, s, P):
    tr = C("#4A3428") if P["garden"] != "snow" else C("#3A3230")
    h = 3.0 * s
    K.vbeam(vb, (x, y, 0), (x + rng.uniform(-0.4, 0.4), y, h), 0.35 * s, tr, step=0.3 * s)
    for _ in range(rng.randint(3, 5)):
        cx = x + rng.uniform(-2.2, 2.2) * s
        cz = h + rng.uniform(-0.6, 1.6) * s
        K.vox_blob(vb, cx, y + rng.uniform(-0.8, 0.8), cz, rng.uniform(1.2, 2.0) * s, rng.uniform(1.0, 1.5) * s, rng.uniform(0.8, 1.2) * s,
                   0.28 * s, [C(c) for c in P["tree"]], rng, fill=0.85)


def pine_cloud(vb, x, y, rng, s, P, snow=False):
    """修剪成一团团的松（庭院），snow：顶上压雪。"""
    tr = C("#4A3A30")
    K.vbeam(vb, (x, y, 0), (x, y, 2.4 * s), 0.3 * s, tr, step=0.3 * s)
    pal = [C("#3E5E3A"), C("#4E7044"), C("#5E8050")] if not snow else [C("#2E4E40"), C("#3A5E4C")]
    for k in range(3):
        cx = x + rng.uniform(-1.0, 1.0) * s
        cz = (1.2 + k * 0.9) * s
        K.vox_blob(vb, cx, y, cz, (1.2 - k * 0.25) * s, 0.9 * s, 0.4 * s, 0.25 * s, pal, rng, fill=0.95)
        if snow:
            K.vox_blob(vb, cx, y, cz + 0.3 * s, (1.1 - k * 0.25) * s, 0.8 * s, 0.18 * s, 0.25 * s, [C("#F4F6FC"), C("#FFFFFF")], rng, fill=0.9,
                       flat_bottom=0.0)


def pavilion(vb, vg, x, y, rng, s, P):
    """远处的楼阁：石台基、红柱、亮灯的格窗、重檐翘角的瓦顶、栏杆。"""
    W = P["wood"]
    red, dark, roof, stone = C(W["pillar"]), C(W["dark"]), C("#3E3A44") if P["garden"] != "snow" else C("#E8ECF4"), C("#9A968E")
    w, d = 7.0 * s, 4.0 * s
    vb.box(x - w / 2 - 0.6, x + w / 2 + 0.6, y - 0.6, y + d + 0.6, 0, 1.0 * s, stone, top=stone * 1.1)
    for k in range(4):                                                    # 台阶
        vb.box(x - 1.0 * s, x + 1.0 * s, y - 0.6 - (k + 1) * 0.35 * s, y - 0.6 - k * 0.35 * s, 0, 1.0 * s - k * 0.25 * s, stone * 0.9)
    h1 = 3.2 * s
    for xx in np.linspace(x - w / 2, x + w / 2, 5):
        vb.box(xx - 0.15 * s, xx + 0.15 * s, y - 0.15, y + 0.15, 1.0 * s, 1.0 * s + h1, red)
    vb.box(x - w / 2, x + w / 2, y + 0.3, y + d, 1.0 * s, 1.0 * s + h1, dark * 1.4)
    for xx in np.linspace(x - w / 2 + 0.5, x + w / 2 - 0.5, 4):           # 窗（暖光）
        vg.box(xx - 0.55 * s, xx + 0.55 * s, y + 0.25, y + 0.3, 1.0 * s + 0.6 * s, 1.0 * s + 2.4 * s, C(P["lamp"]) * 0.9)
        vb.box(xx - 0.02, xx + 0.02, y + 0.2, y + 0.25, 1.0 * s + 0.6 * s, 1.0 * s + 2.4 * s, dark)
    vb.box(x - w / 2 - 0.5, x + w / 2 + 0.5, y - 0.6, y - 0.5, 1.0 * s + 0.1, 1.0 * s + 0.7, red * 0.8)     # 栏杆
    z = 1.0 * s + h1
    for k, (ww, hh) in enumerate(((w + 2.6 * s, 0.5 * s), (w + 1.6 * s, 0.45 * s), (w + 0.6 * s, 0.4 * s), (w - 1.0 * s, 0.4 * s))):
        vb.box(x - ww / 2, x + ww / 2, y - 1.0 * s + k * 0.4 * s, y + d + 1.0 * s - k * 0.4 * s, z, z + hh, roof * (1.0 + 0.06 * k),
               top=roof * 1.15)
        z += hh
    for sg in (-1, 1):                                                    # 翘角
        vb.box(x + sg * (w + 2.6 * s) / 2 - 0.3 * s, x + sg * (w + 2.6 * s) / 2 + 0.3 * s, y - 1.1 * s, y - 0.7 * s, 1.0 * s + h1 + 0.4 * s,
               1.0 * s + h1 + 0.9 * s, roof * 1.1)
    vb.box(x - w / 2, x + w / 2, y, y + 0.4, z, z + 0.35 * s, roof * 0.9)


def build_garden(coll, rng, hw, H, P):
    vb, vg = VoxB(), VoxB()
    snow = P["garden"] == "snow"
    night = P["garden"] == "night"
    # 庭院地面（池塘四周）
    gc = [C("#6E7A4A"), C("#7A8452"), C("#66703E")] if P["garden"] == "autumn" else (
        [C("#F0F2F8"), C("#E6EAF2")] if snow else [C("#1E2A26"), C("#24322C")])
    for y in np.arange(8.0, 70.0, 1.0):
        xs = np.arange(-hw - 70, hw + 70, 1.0)
        n = len(xs)
        rs = np.random.RandomState(int(y * 7))
        pond = (y > 13.0) & (y < 32.0) & (np.abs(xs + 4) < 22 + 6 * np.sin(y * 0.3))
        cols = np.array([gc[i] for i in rs.randint(0, len(gc), n)])
        h = np.where(pond, -1.2, -0.05 + 0.12 * rs.rand(n))
        vb.boxes(np.stack([xs, xs + 1, np.full(n, y), np.full(n, y + 1), np.full(n, -2.0), h], 1), cols)
    # 池塘水面
    wm = MeshBuilder()
    wm.add([(-hw - 40, 12.5, -0.55), (hw + 40, 12.5, -0.55), (hw + 40, 34, -0.55), (-hw - 40, 34, -0.55)], [(0, 1, 2, 3)], 0)
    wm.build("pond", [K.mat_water("M_pond", P["water"], rough=0.03, near=10, far=60, amount=0.5)], coll)
    # 石岸
    spal = [C("#9A968E"), C("#ABA79F"), C("#8A867E")] if not night else [C("#3E444E"), C("#4A505A")]
    for _ in range(int(60 * hw / 16)):
        x = rng.uniform(-hw - 30, hw + 26)
        y = rng.choice([rng.uniform(11.5, 13.5), rng.uniform(31.5, 34.5)])
        s = rng.uniform(0.6, 1.4)
        K.vox_blob(vb, x, y, -0.4, 0.8 * s, 0.6 * s, 0.6 * s, 0.25, spal, rng, fill=0.95, flat_bottom=0.1)
        if snow:
            K.vox_blob(vb, x, y, -0.4 + 0.45 * s, 0.7 * s, 0.5 * s, 0.15, 0.25, [C("#FFFFFF")], rng, fill=0.9, flat_bottom=0.0)
    # 树
    for _ in range(int(20 * hw / 16)):
        x, y = rng.uniform(-hw - 24, hw + 24), rng.uniform(9.5, 13.0)
        if P["garden"] == "autumn":
            maple(vb, x, y, rng, rng.uniform(0.9, 1.4), P)
        else:
            pine_cloud(vb, x, y, rng, rng.uniform(0.9, 1.3), P, snow=snow)
    for _ in range(int(36 * hw / 16)):
        x, y = rng.uniform(-hw - 40, hw + 40), rng.uniform(33, 50)
        if P["garden"] == "autumn" and rng.random() < 0.6:
            maple(vb, x, y, rng, rng.uniform(1.0, 1.6), P)
        else:
            pine_cloud(vb, x, y, rng, rng.uniform(1.1, 1.6), P, snow=snow)
    for _ in range(int(16 * hw / 16)):                                    # 修剪的灌木团
        x, y = rng.uniform(-hw - 30, hw + 30), rng.uniform(9, 14)
        pal = [C("#4E6A3A"), C("#5E7A44"), C("#6E8A4E")] if not night else [C("#1E3428"), C("#284034")]
        if snow:
            pal = [C("#E8ECF4"), C("#FFFFFF")]
        K.vox_blob(vb, x, y, 0.0, rng.uniform(0.8, 1.4), 0.7, rng.uniform(0.5, 0.8), 0.22, pal, rng, fill=0.95, flat_bottom=0.05)
    # 楼阁
    pavilion(vb, vg, hw * 0.55, 36.0, rng, 1.2, P)
    pavilion(vb, vg, -hw * 0.9, 52.0, rng, 1.0, P)
    m = K.mat_px("M_garden", texel=0.12, var=0.08, near=8.0, far=70.0, amount=0.5, rough=0.8, dim=0.82, sat=0.85, dim_near=8, dim_far=30,
                 fog_emit=0.8)
    obs = [vb.build("garden", [m], coll)]
    if len(vg):
        obs.append(vg.build("garden_glow", [K.mat_glow("M_gwin", 1.6, near=20, far=90, amount=0.5)], coll, shadow=False))
    return obs


def build_far(coll, rng, hw, P):
    vb = VoxB()
    c1, c2 = C(P["far"][0]), C(P["far"][1])
    snow = P["garden"] == "snow"
    # 第四轮：三层尖峰山脊（近：松林山，脊上一棵棵塔形松；中：雾里的山；远：最高最淡），代替原来像台阶的正弦山
    xs, hs = K.vox_ridge(vb, 58, 66, -hw - 140, hw + 140, 3, 7, 15, 0.75, c1, rng, 18, slope=(0.3, 0.6), top=c1 * 1.12)
    for x, h in zip(xs[::3], hs[::3]):
        if rng.random() < 0.75:
            yy = 58 + rng.uniform(0, 3)
            for q, w in enumerate((1.3, 1.0, 0.7, 0.4)):
                vb.box(x - w / 2, x + w / 2, yy - w / 2, yy + w / 2, h - 0.6 + q * 0.75, h + 0.15 + q * 0.75, c1 * (0.85 + 0.06 * q))
            if snow and rng.random() < 0.7:
                vb.box(x - 0.5, x + 0.5, yy - 0.5, yy + 0.5, h + 0.9, h + 1.15, C("#F4F6FC"))
    K.vox_ridge(vb, 96, 108, -hw - 200, hw + 200, 3, 8, 17, 0.75, c1 * 0.5 + c2 * 0.5, rng, 14, slope=(0.3, 0.6), top=(c1 * 0.5 + c2 * 0.5) * 1.1)
    # 远山（雾里）
    xs, hs = K.vox_ridge(vb, 150, 175, -hw - 260, hw + 260, 6, 16, 32, 1.0, c2, rng, 12, slope=(0.35, 0.7))
    if snow:
        snowB = []
        for x, h in zip(xs, hs):
            if h > 22:
                snowB.append((x, x + 2.5, 149, 160, h - (h - 22) * 0.5 - 2, h + 0.2))
        if snowB:
            vb.boxes(np.array(snowB), C("#FAFBFF"))
    m = K.mat_px("M_dfar", texel=0.5, var=0.06, near=30.0, far=190.0, amount=0.8, rough=0.9, sat=0.7, dim_near=40, dim_far=120, fog_emit=1.0)
    return vb.build("dfar", [m], coll, shadow=False)


def build_lanterns(coll, rng, hw, H, P):
    vb, vg = VoxB(), VoxB()
    yp = 4.6
    lights = []
    for x in hall_xs(hw, P):
        if abs(x) > hw + 6:
            continue
        z = H - 4.2
        vb.box(x - 0.02, x + 0.02, yp - 0.82, yp - 0.78, z + 0.6, H - 1.2, C("#1A1410"))
        vb.box(x - 0.36, x + 0.36, yp - 1.16, yp - 0.44, z + 0.5, z + 0.62, C("#2A1E16"))
        vb.box(x - 0.36, x + 0.36, yp - 1.16, yp - 0.44, z - 0.5, z - 0.4, C("#2A1E16"))
        vg.box(x - 0.3, x + 0.3, yp - 1.1, yp - 0.5, z - 0.4, z + 0.5, C(P["lamp"]))
        lights.append(K.add_point("dl%.0f" % x, (x, yp - 1.4, z), K.C(P["lamp"]), 120.0, radius=0.3, coll=coll))
    vb.build("lantern_frame", [K.mat_px("M_lframe", amount=0.2)], coll)
    vg.build("lantern_glow", [K.mat_glow("M_lglow", 4.0)], coll, shadow=False)
    return lights


def build_banners(coll, rng, hw, H, P):
    vb = VoxB()
    for x in 4.5 + 9.0 * np.arange(-int(hw / 9 + 1), int(hw / 9 + 1)):
        x0 = x - 0.65
        z1 = min(H - 3.0, 8.2)          # 12-01：挂到柱子中段（游戏镜头 0～8 米高看得见）
        z0 = z1 - 5.2
        vb.box(x0, x0 + 1.3, 3.9, 3.95, z0, z1, C("#6A3A7A"), front=C("#7A4A8A"))
        vb.box(x0 - 0.1, x0 + 1.4, 3.85, 3.95, z1, z1 + 0.12, C("#C9A458"))
        for k in range(3):                                                # 雪花纹
            zc = z1 - 1.5 - k * 1.6
            for dx, dz in ((0, 0), (0.25, 0), (-0.25, 0), (0, 0.25), (0, -0.25)):
                vb.box(x + dx - 0.08, x + dx + 0.08, 3.86, 3.9, zc + dz - 0.08, zc + dz + 0.08, C("#E8D8F0"))
        for q in range(5):
            vb.box(x0 + q * 0.3, x0 + q * 0.3 + 0.12, 3.9, 3.95, z0 - 0.3, z0, C("#6A3A7A"))
    return vb.build("banners", [K.mat_px("M_banner", amount=0.2, dim=0.85)], coll)


def build_night_lamps(coll, rng, hw, H, P):
    """12-01（照 dojo_2）：每根前柱朝镜头一面挂一盏壁灯笼（人头顶上方，游戏镜头里看得见），庭院一排石灯笼；
    暖光打在柱子、湿石地上（地面暖色倒影），把雨夜从"一片蓝"里拉出层次。"""
    vb, vg = VoxB(), VoxB()
    lamp = C(P["lamp"])
    dark, gold = C("#1A1410"), C(P["wood"]["gold"])
    yp = 4.6
    lights = []
    for x in hall_xs(hw, P):
        if abs(x) > hw + 6:
            continue
        yf = yp - 0.58
        z = 5.0
        vb.box(x - 0.05, x + 0.05, yf - 0.55, yf, z + 0.62, z + 0.7, dark)                   # 铁臂
        vb.box(x - 0.02, x + 0.02, yf - 0.52, yf - 0.48, z + 0.38, z + 0.62, dark)
        vb.box(x - 0.3, x + 0.3, yf - 0.8, yf - 0.2, z + 0.3, z + 0.4, dark, top=gold * 0.6)  # 灯笼顶 / 底
        vb.box(x - 0.3, x + 0.3, yf - 0.8, yf - 0.2, z - 0.4, z - 0.3, dark)
        for dx in (-0.3, 0.3):
            vb.box(x + dx - 0.03, x + dx + 0.03, yf - 0.83, yf - 0.77, z - 0.3, z + 0.3, dark)
        vg.box(x - 0.26, x + 0.26, yf - 0.76, yf - 0.24, z - 0.3, z + 0.3, lamp)
        vb.box(x - 0.05, x + 0.05, yf - 0.55, yf - 0.45, z - 0.55, z - 0.4, C("#B02A1A"))       # 红穗
        lights.append(K.add_point("nl%.0f" % x, (x, yf - 0.95, z), K.C(P["lamp"]), 70.0, radius=0.25, coll=coll))
    # 庭院石灯笼（殿外）
    st = C("#5A6070")
    for x in np.arange(-hw - 8, hw + 8, 6.5):
        x += rng.uniform(-1.0, 1.0)
        y = rng.uniform(9.2, 11.0)
        vb.box(x - 0.45, x + 0.45, y - 0.45, y + 0.45, 0.0, 0.25, st * 0.8, top=st)
        vb.box(x - 0.14, x + 0.14, y - 0.14, y + 0.14, 0.25, 1.0, st * 0.9)
        vb.box(x - 0.38, x + 0.38, y - 0.38, y + 0.38, 1.0, 1.12, st)
        vb.box(x - 0.3, x + 0.3, y - 0.3, y + 0.3, 1.12, 1.62, st * 0.7)
        vg.box(x - 0.2, x + 0.2, y - 0.31, y - 0.29, 1.2, 1.54, lamp)
        vb.box(x - 0.55, x + 0.55, y - 0.55, y + 0.55, 1.62, 1.78, st * 1.1, top=st * 1.25)
        vb.box(x - 0.2, x + 0.2, y - 0.2, y + 0.2, 1.78, 1.98, st)
        lights.append(K.add_point("tl%.0f" % x, (x, y - 0.6, 1.4), K.C(P["lamp"]), 18.0, radius=0.2, coll=coll))
    vb.build("nlamp_frame", [K.mat_px("M_nlframe", amount=0.3, rough=0.6)], coll)
    vg.build("nlamp_glow", [K.mat_glow("M_nlglow", 5.0)], coll, shadow=False)
    return lights


def build_waterfall(coll, rng, hw, P):
    """12-01（照 dojo_2 左侧）：殿外左后方山崖上一道体素瀑布 + 底下水雾。"""
    vb, vw = VoxB(), VoxB()
    rc = C("#2A3440")
    x0, y = -hw - 9.0, 44.0
    for k in range(26):                                           # 崖壁
        xx = x0 + rng.uniform(-14, 10)
        K.vox_blob(vb, xx, y + rng.uniform(1.5, 5), rng.uniform(2, 20), rng.uniform(2, 5), 1.5, rng.uniform(2, 5), 0.6,
                   [rc, rc * 1.15, C("#22382E")], rng, fill=0.95)
    for q in range(70):                                           # 水帘（几道竖条，亮度错落）
        xx = x0 + rng.uniform(-2.2, 2.2)
        z0 = rng.uniform(-1, 16)
        L = rng.uniform(2.0, 6.0)
        c = C("#9EBCD0") * rng.uniform(0.6, 1.0)
        vw.box(xx - 0.08, xx + 0.08, y - 0.2, y, z0, z0 + L, c)
    for q in range(10):                                           # 水雾
        K.vox_blob(vw, x0 + rng.uniform(-3, 3), y - 1, rng.uniform(-0.5, 1.5), 2.2, 1.0, 1.0, 0.5, [C("#9AB4C8"), C("#B0C8DA")], rng,
                   fill=0.6)
    vb.build("wf_rock", [K.mat_px("M_wfrock", texel=0.4, near=20, far=90, amount=0.8, dim=0.8, sat=0.8, fog_emit=0.8)], coll, shadow=False)
    vw.build("wf_water", [K.mat_glow("M_wfwater", 0.45, near=20, far=90, amount=0.55)], coll, shadow=False)


# ================================================================ 第八轮（12-16）：王冠庭院（crown6）的宫殿底子
# 前景是宫门（stage_maps.map_crown6：双阙、角楼、飞桥、王冠、城台、月台），这里是地面和宫门后面的一切：
# 石板御道 + 白石台沿（螭首）、门洞里望进去的内院、三层白石台基上的金顶大殿（重檐庑殿顶）、两侧配殿和宫墙、
# 远处一片金瓦屋顶、古柏、紫色暮霭里的西山和白塔、天上一轮月亮。暮色：天顶靛蓝 → 紫 → 地平线橙金，宫灯和窗透暖光。
def build_palace_floor(coll, rng, hw, P):
    W = P["wood"]
    vb = VoxB()
    pal = [C(c) for c in W["floor"]]
    wet = P.get("palace_rain", False)
    path = [C("#69849B"), C("#657D91"), C("#5D7187")] if wet else [C("#D8D2C6"), C("#CEC8BC"), C("#DCD6CA")]
    X0, X1 = -hw - 30, hw + 30
    y = -2.6
    while y < 12.0:
        d = 1.2
        x = X0 + rng.uniform(0, 1.2)
        while x < X1:
            L = rng.choice([1.2, 1.4, 1.6])
            mid = x + L / 2
            c = jitter(rng.choice(path if abs(mid) < 1.4 else pal), rng, 0.05)
            vb.box(x + 0.02, x + L - 0.02, y + 0.02, y + d - 0.02, -0.08, 0.0, c * 0.8, top=c)
            x += L
        y += d
    vb.box(X0, X1, -2.6, 12.0, -0.2, -0.07, C("#3A3634"))
    # 御道正中的浮雕石（云纹 + 一道龙脊）：微微凸起
    for yy in np.arange(-2.4, 0.6, 0.6):
        vb.box(-0.9, 0.9, yy, yy + 0.5, 0.0, 0.025, C("#E2DCD0"))
        for q in range(3):
            vb.box(-0.6 + q * 0.4, -0.35 + q * 0.4, yy + 0.12, yy + 0.38, 0.025, 0.045, C("#CFC8BA"))
    # 台沿（朝镜头）：白石须弥座线脚 + 一排螭首
    mb, mb2, gold = C("#E4E0D6"), C("#BDB8AC"), C(W["gold"])
    vb.box(X0, X1, -2.74, -2.6, -0.32, 0.02, mb * 0.92, top=mb, front=mb)
    vb.box(X0, X1, -2.7, -2.5, -1.6, -0.32, mb2 * 0.8, front=mb2 * 0.9)
    vb.box(X0, X1, -2.78, -2.74, -0.12, -0.07, gold * 0.85)
    for x in np.arange(X0 + 1.2, X1, 2.4):
        vb.box(x - 0.14, x + 0.14, -3.05, -2.7, -0.5, -0.24, mb, front=mb * 1.03)                     # 螭首
        vb.box(x - 0.1, x + 0.1, -3.12, -3.05, -0.46, -0.3, mb2)
        vb.box(x - 0.04, x + 0.04, -3.13, -3.11, -0.42, -0.36, C("#2A2624"))
        for dx in (-0.85, 0.85):                                                                         # 束腰浮雕
            vb.box(x + dx - 0.4, x + dx + 0.4, -2.72, -2.7, -1.25, -0.6, mb2 * 0.9)
    m = K.mat_px("M_pfloor", texel=0.05, var=0.06, near=6.0, far=40.0, amount=0.3, rough=P["floor_rough"], spec=0.55,
                 wet=P["floor_wet"], wet_scale=0.54, wet_rough=0.045, streak=0.035 if wet else 0.12)
    return vb.build("pfloor", [m], coll)


def _hip_roof(vb, cx, y0, y1, z0, w, h, tile, ridge, steps=7, eave=1.2):
    """庑殿顶（四面坡）：一层层往里收的金瓦块 + 正脊 + 两端鸱吻；eave：檐口挑出。"""
    d = y1 - y0
    for k in range(steps):
        t = k / steps
        ww = (w / 2 + eave) * (1 - 0.55 * t)
        dd = (d / 2 + eave) * (1 - 0.82 * t)
        yc = (y0 + y1) / 2
        zz = z0 + h * t
        vb.box(cx - ww, cx + ww, yc - dd, yc + dd, zz, zz + h / steps + 0.05, tile * (0.85 + 0.2 * t), top=tile * (1.0 + 0.12 * t),
               front=tile * (0.95 + 0.15 * t))
    ww = (w / 2 + eave) * 0.45
    vb.box(cx - ww, cx + ww, (y0 + y1) / 2 - 0.4, (y0 + y1) / 2 + 0.4, z0 + h, z0 + h + 0.9, ridge, front=ridge * 1.1)
    for sg in (-1, 1):
        vb.box(cx + sg * ww - 0.6, cx + sg * ww + 0.6, (y0 + y1) / 2 - 0.5, (y0 + y1) / 2 + 0.5, z0 + h, z0 + h + 2.2, ridge * 1.15)


def _hall(vb, vg, cx, y0, w, d, zb, H, P, rng, eaves=2, scale=1.0, lit=0.6):
    """一座殿：红柱一排、格扇门（透暖光）、斗拱带、金瓦重檐庑殿顶。"""
    W = P["wood"]
    red, dark, gold = C(W["pillar"]), C(W["dark"]), C(W["gold"])
    tile, ridge = C("#D59C2E"), C("#9C661A")
    blue, green = C("#2E5A9A"), C("#2E7A70")
    vb.box(cx - w / 2, cx + w / 2, y0 + 0.6, y0 + d, zb, zb + H, C("#8E2A20"))
    ncol = max(3, int(w / (3.2 * scale)))
    xs = np.linspace(cx - w / 2 + 0.4, cx + w / 2 - 0.4, ncol + 1)
    for x in xs:
        vb.box(x - 0.35 * scale, x + 0.35 * scale, y0, y0 + 0.7 * scale, zb, zb + H, red, front=red * 1.1)
    for a, b in zip(xs[:-1], xs[1:]):
        if rng.random() < lit:
            vg.box(a + 0.5 * scale, b - 0.5 * scale, y0 + 0.5, y0 + 0.55, zb + 0.4, zb + H * 0.78, C("#FFC27A") * rng.uniform(0.55, 0.85))
        else:
            vb.box(a + 0.5 * scale, b - 0.5 * scale, y0 + 0.5, y0 + 0.55, zb + 0.4, zb + H * 0.78, C("#5A2A20"))
        for xx in np.arange(a + 0.6 * scale, b - 0.4 * scale, 0.5 * scale):
            vb.box(xx - 0.04, xx + 0.04, y0 + 0.44, y0 + 0.5, zb + 0.4, zb + H * 0.78, dark)
    vb.box(cx - w / 2 - 0.3, cx + w / 2 + 0.3, y0 - 0.2, y0 + 1.0, zb + H, zb + H + 0.9 * scale, green, front=green * 1.05)
    vb.box(cx - w / 2 - 0.3, cx + w / 2 + 0.3, y0 - 0.25, y0 + 1.0, zb + H + 0.35 * scale, zb + H + 0.5 * scale, gold)
    for x in np.arange(cx - w / 2, cx + w / 2, 1.1 * scale):
        vb.box(x - 0.25 * scale, x + 0.25 * scale, y0 - 0.4, y0 + 0.6, zb + H + 0.9 * scale, zb + H + 1.5 * scale, blue, front=blue * 1.1)
    zr = zb + H + 1.5 * scale
    if eaves >= 2:
        _hip_roof(vb, cx, y0 - 1.0, y0 + d + 1.0, zr, w + 1.0, 2.0 * scale, tile, ridge, steps=4, eave=1.6 * scale)
        z2 = zr + 2.0 * scale
        vb.box(cx - w * 0.36, cx + w * 0.36, y0 + 1.6, y0 + d - 1.6, z2 - 0.3, z2 + 2.4 * scale, C("#8E2A20"))
        for x in np.linspace(cx - w * 0.36, cx + w * 0.36, ncol - 1):
            vb.box(x - 0.25 * scale, x + 0.25 * scale, y0 + 1.4, y0 + 1.9, z2 - 0.3, z2 + 2.4 * scale, red)
        vb.box(cx - w * 0.36 - 0.3, cx + w * 0.36 + 0.3, y0 + 1.2, y0 + 2.2, z2 + 2.4 * scale, z2 + 3.0 * scale, green)
        _hip_roof(vb, cx, y0 + 0.4, y0 + d - 0.4, z2 + 3.0 * scale, w * 0.8, 4.2 * scale, tile, ridge, steps=8, eave=1.6 * scale)
    else:
        _hip_roof(vb, cx, y0 - 0.6, y0 + d + 0.6, zr, w, 3.0 * scale, tile, ridge, steps=6, eave=1.2 * scale)


def _terrace(vb, cx, y0, y1, w, z0, z1, marble, marble_d):
    """白石台基一层：台身 + 上沿栏杆（望柱 + 栏板）。"""
    vb.box(cx - w / 2, cx + w / 2, y0, y1, z0, z1, marble_d, top=marble, front=marble)
    vb.box(cx - w / 2, cx + w / 2, y0 - 0.06, y0, z1 - 0.3, z1 - 0.15, marble * 1.03)
    for x in np.arange(cx - w / 2 + 0.3, cx + w / 2, 1.3):
        vb.box(x - 0.1, x + 0.1, y0 + 0.1, y0 + 0.3, z1, z1 + 1.1, marble)
    vb.box(cx - w / 2, cx + w / 2, y0 + 0.15, y0 + 0.25, z1 + 0.15, z1 + 0.8, marble * 0.95)


def build_palace(coll, rng, hw, H, P):
    vb, vg = VoxB(), VoxB()
    marble, marble_d = C("#DCD8CE"), C("#B2AC9E")
    # 内院地面（石板，偏冷的灰紫）
    gc = [C("#9A96A0"), C("#A4A0A8"), C("#9094A0")]
    for y in np.arange(12.0, 130.0, 2.0):
        xs = np.arange(-hw - 90, hw + 90, 2.0)
        n = len(xs)
        rs = np.random.RandomState(int(y * 11))
        cols = np.array([gc[i] for i in rs.randint(0, len(gc), n)])
        vb.boxes(np.stack([xs, xs + 1.96, np.full(n, y), np.full(n, y + 1.96), np.full(n, -0.6), np.full(n, -0.04)], 1), cols)
    # 内院中轴御道（白石）
    vb.box(-2.2, 2.2, 12.0, 40.0, -0.04, 0.02, C("#D4D0C6"))
    # 大殿：三层白石台基 + 重檐庑殿顶（中轴，y 44 起）
    yb = 62.0                                                                                           # 大殿往后推（宽景里不再像一堵红墙压在宫门后面）
    for k, (w, z0, z1) in enumerate(((78.0, 0.0, 1.8), (70.0, 1.8, 3.6), (62.0, 3.6, 5.4))):
        _terrace(vb, 0.0, yb + k * 2.2, yb + 30.0, w, z0, z1, marble, marble_d)
    for k in range(9):                                                                                  # 正中大台阶 + 丹陛石
        vb.box(-5.0, 5.0, yb - 2.6 + k * 0.6, yb - 2.0 + k * 0.6, 0.0, 0.6 * (k + 1), marble_d, top=marble)
    vb.box(-1.4, 1.4, yb - 2.7, yb + 3.0, 0.0, 5.0, C("#CFC9BC"))
    _hall(vb, vg, 0.0, yb + 7.5, 54.0, 18.0, 5.4, 9.0, P, rng, eaves=2, scale=1.25, lit=0.5)
    # 两侧配殿（单檐）+ 连着的宫墙（红墙金瓦帽）
    for sg in (-1, 1):
        _terrace(vb, sg * 44.0, 26.0, 40.0, 24.0, 0.0, 1.4, marble, marble_d)
        _hall(vb, vg, sg * 44.0, 28.5, 20.0, 9.0, 1.4, 5.5, P, rng, eaves=1, scale=0.9, lit=0.55)
        for (x0, x1) in ((sg * 18.0, sg * 31.0), (sg * 57.0, sg * 90.0)):
            a, b = sorted((x0, x1))
            vb.box(a, b, 21.0, 22.2, 0.0, 6.0, C("#8E2E24"), front=C("#9E3428"))
            vb.box(a - 0.2, b + 0.2, 20.6, 22.6, 6.0, 6.5, C("#C08A2A"), top=C("#D9A030"))
            vb.box(a, b, 21.2, 22.0, 6.5, 7.0, C("#A87420"))
            for x in np.arange(a + 2.0, b, 6.0):                                                     # 宫墙上挂的灯
                vg.box(x - 0.25, x + 0.25, 20.9, 21.0, 3.4, 4.2, C("#FF9A50") * 0.8)
    # 远处一片金瓦屋顶（一进进院落），亮几盏窗
    for row, yy in enumerate((86.0, 104.0, 124.0)):
        x = -hw - 120 + rng.uniform(0, 10)
        while x < hw + 120:
            w = rng.uniform(12, 26)
            if abs(x + w / 2) > 8 or row > 0:
                s = 0.8 - 0.12 * row
                _hall(vb, vg, x + w / 2, yy + rng.uniform(-2, 2), w, 8.0, 1.0, 4.0 * s + rng.uniform(0, 1.5), P, rng,
                      eaves=1 if rng.random() < 0.75 else 2, scale=s, lit=0.25)
            x += w + rng.uniform(4, 10)
    # 古柏（深绿团）
    pal = [C("#1E3A30"), C("#26463A"), C("#2E5244")]
    for _ in range(int(60 * hw / 16)):
        x = rng.uniform(-hw - 110, hw + 110)
        y = rng.choice([rng.uniform(70, 80), rng.uniform(95, 100), rng.uniform(112, 118)])
        if abs(x) < 34 and y < 82:
            continue
        s = rng.uniform(1.2, 2.2)
        K.vbeam(vb, (x, y, 0), (x, y, 3.5 * s), 0.5 * s, C("#3A2E28"), step=0.5 * s)
        K.vox_blob(vb, x, y, 4.5 * s, 2.0 * s, 1.8 * s, 3.2 * s, 0.6, pal, rng, fill=0.9, flat_bottom=0.6)
    m = K.mat_px("M_palace", texel=0.2, var=0.06, near=10.0, far=120.0, amount=0.78, rough=0.75, dim=0.8, sat=0.75, dim_near=10,
                 dim_far=60, fog_emit=0.9, spec=0.25)
    obs = [vb.build("palace", [m], coll)]
    obs.append(vg.build("palace_glow", [K.mat_glow("M_pwin", 1.8, near=30, far=160, amount=0.45)], coll, shadow=False))
    # 西山 + 白塔（紫色暮霭里）
    vf = VoxB()
    c1, c2 = C(P["far"][0]), C(P["far"][1])
    xs, hs = K.vox_ridge(vf, 230, 250, -hw - 300, hw + 300, 4, 14, 34, 1.4, c1, rng, 14, slope=(0.3, 0.6), top=c1 * 1.08)
    K.vox_ridge(vf, 330, 360, -hw - 420, hw + 420, 6, 20, 52, 2.0, c2, rng, 12, slope=(0.3, 0.6))
    tx, ty = -70.0, 180.0                                                                                # 白塔（覆钵 + 十三天 + 宝盖）
    K.vox_blob(vf, tx, ty, 6.0, 14.0, 10.0, 7.0, 1.2, [c1 * 1.05, c1 * 1.12], rng, fill=0.95, flat_bottom=0.9)
    wt = C("#E8E2EC")
    vf.box(tx - 5.5, tx + 5.5, ty - 5.5, ty + 5.5, 9.0, 12.0, wt * 0.92)
    for k in range(8):
        r = 4.6 - 0.2 * k
        vf.box(tx - r, tx + r, ty - r, ty + r, 12.0 + k * 0.7, 12.7 + k * 0.7, wt)
    for k in range(10):
        r = 1.3 - 0.08 * k
        vf.box(tx - r, tx + r, ty - r, ty + r, 17.6 + k * 0.6, 18.2 + k * 0.6, wt * (0.96 + 0.006 * k))
    vf.box(tx - 2.2, tx + 2.2, ty - 2.2, ty + 2.2, 23.6, 24.2, C("#C9A458"))
    vf.box(tx - 0.5, tx + 0.5, ty - 0.5, ty + 0.5, 24.2, 26.4, C("#C9A458"))
    mf = K.mat_px("M_pfar", texel=0.6, var=0.05, near=60.0, far=360.0, amount=0.85, rough=0.9, sat=0.7, dim_near=60, dim_far=260, fog_emit=1.0)
    obs.append(vf.build("pfar", [mf], coll, shadow=False))
    # 月亮（大而淡，挂在右边天上）
    mb = MeshBuilder()
    seg = 40
    V = [(160.0, 760.0, 86.0)] + [(160.0 + 26.0 * math.cos(2 * math.pi * k / seg), 760.0, 86.0 + 26.0 * math.sin(2 * math.pi * k / seg))
                                   for k in range(seg)]
    F = [(0, 1 + k, 1 + (k + 1) % seg) for k in range(seg)]
    mb.add(V, F, 0)
    moon = mb.build("moon", [K.mat_glow("M_moon", 2.2)], coll)
    moon.visible_shadow = False
    try:
        moon.data.color_attributes.new("col", 'FLOAT_COLOR', 'POINT')
        moon.data.color_attributes["col"].data.foreach_set("color", np.tile(np.array([1.0, 0.94, 0.82, 1.0], np.float32), len(V)))
    except Exception:
        pass
    K.mist_bands(coll, [(30.0, -0.5, 7.0, -hw - 120, hw + 120, 0.32), (70.0, 0.0, 12.0, -hw - 160, hw + 160, 0.42),
                        (140.0, 0.0, 22.0, -hw - 240, hw + 240, 0.55)], C(P["fog"]), name="pmist")
    return obs


# 宫门、平台和碰撞几何与暮色场地相同。雨层在殿外、人物身后和镜头前分开移动。
PRESETS["crownrain"] = dict(
    PRESETS["crown"], sky=("#304860", "#192D45", "#091429"), fog="#355271", amb=("#7C96B0", 0.60),
    sun=((0.52, 0.69, 1.0), 1.82, 215.0, 52.0), rim=((0.60, 0.83, 1.0), 2.35, 40.0, 28.0),
    wood=dict(PRESETS["crown"]["wood"], floor=["#536374", "#47576B", "#51667A", "#44556A"]),
    floor_rough=0.19, floor_wet=1.0, wet=1.0, body_dim=0.32, body_sat=0.60, rain=True, palace_rain=True,
    glow_e=1.65, dust=None, fall=None, fall_n=0, shafts=((0.64, 0.78, 1.0), 0.0, -1), char_rim=(0.62, 0.86, 1.0),
    comp=dict(glare=0.90, thr=0.69, gain=(0.96, 1.0, 1.03), lift=(0.94, 0.99, 1.05),
              vignette=0.32, sat=1.00, contrast=5.0))


def build(stage, coll=None, seed=21):
    coll = coll or bpy.context.scene.collection
    rng = random.Random(seed)
    theme, pk = K.look_of(stage)
    P = PRESETS.get(pk or "autumn", PRESETS["autumn"])
    O = SM.opts(stage)
    P = dict(P, **{k: v for k, v in O.items() if k == "hall_xs"})
    K.CFG["fog"] = P["fog"]
    K.CFG["barrier"] = P["barrier"]
    hw = stage.get("width", 32.0) / 2.0
    H = stage.get("height", 16.0)
    sky = P["sky"]
    sd, rd = P["sun"], P["rim"]
    world, amb = K.setup_world(sky[0], sky[2], P["amb"][0], P["amb"][1], mid=sky[1])
    sun, rim = K.add_sun(sd[0], sd[1], sd[2], sd[3], rd[0], rd[1], rim_az=rd[2], rim_el=rd[3], angle=1.5)
    K.mist_bands(coll, [(160.0, 0.0, 30.0, -hw - 300, hw + 300, 0.45)], C(P["fog"]), name="dmist_far")
    out = dict(world=world, amb=amb, sun=sun, rim=rim, barrier_col=P["barrier"]["col"], preset=pk or "autumn")
    for k_ in ("fstop", "char_rim"):         # 12-16 第八轮小修：预设可以自己定景深、人物轮廓光颜色
        if P.get(k_) is not None:
            out[k_] = P[k_]
    if O.get("palace"):                      # 第八轮：王冠庭院（石板御道 + 白石台沿）
        build_palace_floor(coll, rng, hw, P)
    else:
        build_floor(coll, rng, hw, P)
    if not O.get("no_hall"):
        build_hall(coll, rng, hw, H, P)
    if not O.get("no_props"):
        build_props(coll, rng, hw, P)
    if O.get("palace"):                      # 第八轮：宫门后面的内院、大殿、金瓦屋顶、西山白塔、月亮（代替庭院池塘和远山）
        build_palace(coll, rng, hw, H, P)
    else:
        build_garden(coll, rng, hw, H, P)
        build_far(coll, rng, hw, P)
    if P.get("lanterns"):
        build_lanterns(coll, rng, hw, H, P)
    if P.get("night_lamps"):
        build_night_lamps(coll, rng, hw, H, P)
    if P.get("waterfall"):
        build_waterfall(coll, rng, hw, P)
    if P.get("banners") and not O.get("no_banners"):
        build_banners(coll, rng, hw, H, P)
    plats = stage.get("platforms", [])
    pP = dict(lamp=P["lamp"], snow=P["garden"] == "snow")
    mats = dict(top=K.mat_px("M_dplat", texel=0.05, var=0.07, amount=0.2, rough=0.35, spec=0.45), glow=K.mat_glow("M_dplamp", 5.0))
    R = SM.build(stage, coll, rng, P, mats)          # 第七轮：按场地主题的平台外形 + 结构
    if R is None:
        K.build_platforms(coll, plats, P["plat"], rng, mats, P=pP)
    # 光束：左上斜下来（穿过格窗）
    sc, sa, _ = P["shafts"]
    if sa > 0:
        items = []
        for k in range(int(hw / 4.0)):
            xt = rng.uniform(-hw - 10, hw * 0.6)
            items.append((xt, rng.uniform(0.8, 4.2), H + 2, rng.uniform(1.3, 2.4), H + 10, rng.uniform(52, 60), sa * rng.uniform(0.5, 1.0)))
        K.light_shafts(coll, rng, items, col=sc, name="dshafts", strength=2.2)
    K.mist_bands(coll, [(40.0, -1.0, 6.0, -hw - 80, hw + 80, 0.35), (90.0, 0.0, 16.0, -hw - 160, hw + 160, 0.5)], C(P["fog"]), name="dmist")
    layers = []
    if P.get("dust"):
        dc, da = P["dust"]
        layers.append((K.build_layer(coll, "ddust", int(200 * hw / 16), -hw - 4, hw + 4, -1.5, 4.0, 0.0, 12.0, (0.03, 0, 0.03), dc, rng,
                                     K.mat_alpha_plane("M_ddust", 2.2), alpha=da), 0.1, 0.06, 0.5))
    if P.get("rain"):          # 雨只下在殿外（开口后面）+ 檐下滴水
        layers.append((K.build_layer(coll, "drain", int(1400 * hw / 16), -hw - 30, hw + 30, 7.6, 40.0, -1.0, 22.0, (0.02, 0, 0.7),
                                     (0.75, 0.85, 1.0), rng, K.mat_alpha_plane("M_drain", 1.5), alpha=0.35, tilt=0.05), 14.0, 0.0, 0.0))
    if P.get("palace_rain"):
        streak = K.mat_alpha_plane("M_storm", 1.55)
        for name, n, y1, y2, w, h, alpha, speed in (
                ("court_rain", 1650, 0.58, 6.2, 0.013, 0.59, 0.42, 14.0),
                ("near_rain", 540, -3.5, -0.44, 0.014, 0.52, 0.25, 16.0)):
            drops = K.build_layer(coll, name, n, -hw - 5, hw + 5, y1, y2, -0.01, 18.0, (w, 0, h),
                                  (0.48, 0.74, 1.0), rng, streak, alpha=alpha, tilt=0.19)
            layers.append((drops, speed, 0.0, 0.0))
        for x in (-11, -6, -2, 2, 6, 11):
            K.add_point("rain_reflect", (x, 1.35, 0.65), K.C("#FF9440"), 18.0, radius=0.33, coll=coll)
    if P.get("snowfall"):
        layers.append((K.build_layer(coll, "dsnow", int(900 * hw / 16), -hw - 30, hw + 30, -2.0, 30.0, -1.0, 18.0, (0.05, 0, 0.05),
                                     (1.0, 1.0, 1.0), rng, K.mat_alpha_plane("M_dsnow", 1.3), alpha=0.85), 0.9, 0.25, 1.2))
    fall = None
    if P.get("fall"):
        fall = K.build_falling(coll, rng, P["fall_n"], 2 * hw, P["fall"], size=(0.16, 0.12), zr=(8, 15), yr=(-2.0, 6.5), vox=True,
                               mat=K.mat_px("M_dfall", texel=0.04, var=0.05, amount=0.3, rough=0.7, emis=0.15))
    K.setup_comp(**P["comp"])
    out["fall"] = fall

    def update(sec):
        if fall:
            K.update_falling(*fall, sec)
        for (L, sp, drift, sway) in layers:
            K.update_layer(L, sec, sp, drift=drift, sway=sway)
    out["update"] = update
    return out
