# -*- coding: utf-8 -*-
"""第七轮（12-01）：按场地主题给平台换外形、补结构。

引擎只有"地面 + 单向平台"，这里负责让平台看起来是对应的东西：
屋顶 = 一栋栋楼（楼顶 + 楼体 + 街巷），码头 = 集装箱堆成的台阶 + 塔吊，高塔 = 越往上越窄的玻璃塔，
断桥 = 石拱桥（桥墩、拱、断茬、河床），竹林 = 竹竿上绑的竹排，道场 = 吊梁 / 匾额 / 兵器台，
演武场 = 擂台 / 断开的门梁 / 看台 / 灯架，古寺 = 两座楼阁（层层屋檐）+ 悬空钟楼，港口 = 横贯的门式吊臂 + 集装箱 + 栈桥。

铁律：人站在 y = 0 附近（身体进深最多到 y ≈ 0.7）。平台板照旧占 y ∈ [PD0, PD1]，**平台以外补的东西一律放在 y ≥ YF**
（人的后面），人永远在结构前面、清楚可见。平台上表面高度严格等于引擎的 y，不改判定。
叠在下面一块平台上方不到 2.4 米的平台，板厚减到 0.25 米（站在下面那块上的人头顶不被板子盖住）。

接口：theme 的 build() 里 `SM.build(stage, coll, rng, P, mats)`，返回 None = 这张图没有专门外形（照旧 K.build_platforms）；
返回 dict(lights=[...]) = 已经建好平台和结构。`SM.opts(stage)` 给主题文件的开关（不建屋顶杂物、换地面等）。
"""
import math
import os

import numpy as np

import stage_kit as K
from stage_kit import C, VoxB, jitter

YF = 0.8                 # 补出的结构的正面（人后面）
PD0, PD1 = K.PD0, K.PD1
T = K.PLAT_T

# 主题文件读的开关（每张图）
OPTS = {
    "rooftop": dict(no_roof=True, street=True),
    "dock": dict(no_roof=True, no_city=True, quay=True),
    "tower": dict(roof_ends_only=True),
    "harbor4": dict(no_roof=True, quay=True),
    "dojo": dict(hall_xs=[-27.0, -9.0, 9.0, 27.0]),
    "arena4": dict(hall_xs=[-32.0, -16.0, 16.0, 32.0]),
    "temple4": dict(no_hall=True, no_props=True, no_banners=True),
    "bridge": dict(river=True),
    "bamboo": dict(),
    "crown6": dict(no_hall=True, no_props=True, no_banners=True, palace=True),     # 第八轮：王冠庭院（宫门 + 内院大殿，stage_dojo.build_palace）
}


def opts(stage):
    return OPTS.get(stage.get("map", ""), {})


# ---------------------------------------------------------------- 小工具
def support(plats, p, frac=0.5):
    """p 正下方最高的平台（x 重叠 ≥ frac × p 的宽度），没有 = 地面。返回 (z, 平台或 None)。"""
    x0, x1, z = p
    best, bp = 0.0, None
    for q in plats:
        if q is p or q[2] >= z:
            continue
        ov = min(x1, q[1]) - max(x0, q[0])
        if ov >= frac * (x1 - x0) - 1e-6 and q[2] > best:
            best, bp = q[2], q
    return best, bp


def thick(plats, p):
    """下面 2.4 米以内有平台（站在下面那块上的人头会碰到板子）→ 薄板。"""
    x0, x1, z = p
    for q in plats:
        if q is not p and q[2] < z and z - q[2] < 2.4 and min(x1, q[1]) - max(x0, q[0]) > 0.3:
            return 0.25
    return T


def mirror(plats):
    return [p for p in plats if (p[0] + p[1]) / 2 < -0.01], [p for p in plats if abs((p[0] + p[1]) / 2) <= 0.01]


def truss(vb, x0, x1, z0, z1, y0, y1, col, seg=1.0, w=0.09):
    """侧面桁架：上下弦 + 竖杆 + 斜杆（在 y0..y1 这一片里）。"""
    vb.box(x0, x1, y0, y1, z0, z0 + w * 1.6, col)
    vb.box(x0, x1, y0, y1, z1 - w * 1.6, z1, col)
    n = max(1, int(round((x1 - x0) / seg)))
    s = (x1 - x0) / n
    for k in range(n + 1):
        xx = x0 + k * s
        vb.box(xx - w / 2, xx + w / 2, y0, y1, z0, z1, col)
    for k in range(n):
        xa = x0 + k * s
        a, b = ((xa, z0), (xa + s, z1)) if k % 2 == 0 else ((xa, z1), (xa + s, z0))
        m = 6
        for q in range(m):
            t0 = (q + 0.5) / m
            xx, zz = a[0] + (b[0] - a[0]) * t0, a[1] + (b[1] - a[1]) * t0
            vb.box(xx - s / m / 2 - 0.01, xx + s / m / 2 + 0.01, y0, y1, zz - w * 0.6, zz + w * 0.6, col)


def vtruss(vb, x, z0, z1, y0, y1, half, col, seg=1.0, w=0.08):
    """竖桁架（塔吊塔身、灯架立柱）：x±half 两根立柱 + 横杆 + 斜杆，正面朝镜头。"""
    for sx in (-1, 1):
        vb.box(x + sx * half - w, x + sx * half + w, y0, y1, z0, z1, col)
    n = max(1, int(round((z1 - z0) / seg)))
    s = (z1 - z0) / n
    for k in range(n + 1):
        zz = z0 + k * s
        vb.box(x - half, x + half, y0, y1, zz - w * 0.7, zz + w * 0.7, col)
    for k in range(n):
        za = z0 + k * s
        m = 6
        for q in range(m):
            t0 = (q + 0.5) / m
            xx = x - half + 2 * half * (t0 if k % 2 == 0 else 1 - t0)
            zz = za + s * t0
            vb.box(xx - half / m - 0.01, xx + half / m + 0.01, y0, y1, zz - w * 0.6, zz + w * 0.6, col)


def windows(vb, vg, x0, x1, z0, z1, y, rng, frame, glass, lit, p_lit, cw=0.7, gap=0.55, rh=1.0, rgap=0.55, lit_k=1.0):
    """立面上一格格窗：暗玻璃（vb）或亮窗（vg），窗框凸出一点。"""
    n = max(1, int((x1 - x0 + gap) / (cw + gap)))
    pad = (x1 - x0 - (n * cw + (n - 1) * gap)) / 2
    z = z0
    while z + rh <= z1 + 1e-6:
        for i in range(n):
            xa = x0 + pad + i * (cw + gap)
            vb.box(xa - 0.06, xa + cw + 0.06, y - 0.05, y, z - 0.06, z + rh + 0.06, frame)
            if rng.random() < p_lit:
                vg.box(xa, xa + cw, y - 0.07, y - 0.03, z, z + rh, jitter(C(rng.choice(lit)), rng, 0.08) * lit_k)
            else:
                vb.box(xa, xa + cw, y - 0.07, y - 0.03, z, z + rh, jitter(glass, rng, 0.06))
        z += rh + rgap


def tile_roof(vp, x0, x1, z, t, tile, ridge, end, snow=False, curl=0.35, y0=PD0, y1=PD1):
    """瓦顶（平的可站面）：顺进深的一垄垄瓦 + 正面一排瓦当 + 两端微翘的翼角。"""
    vp.box(x0, x1, y0, y1, z - t, z - 0.12, tile * 0.55, front=tile * 0.7)                        # 檐下暗
    for xx in np.arange(x0 + 0.1, x1 - 0.05, 0.3):
        vp.box(xx, xx + 0.2, y0 + 0.02, y1, z - 0.12, z, tile, top=tile * 1.12, front=tile)
        vp.box(xx + 0.2, xx + 0.3, y0 + 0.02, y1, z - 0.16, z - 0.06, tile * 0.6, top=tile * 0.75)
    for xx in np.arange(x0 + 0.2, x1 - 0.05, 0.3):                                                 # 瓦当
        vp.box(xx - 0.08, xx + 0.08, y0 - 0.04, y0 + 0.02, z - 0.2, z - 0.04, end, front=end * 1.1)
    vp.box(x0, x1, y0 - 0.02, y0 + 0.04, z - t + 0.02, z - t + 0.1, ridge)                         # 檐口
    for ex, sg in ((x0, 1), (x1, -1)):                                                             # 翼角（只在最外 0.35 米）
        a, b = sorted((ex, ex + sg * curl))
        vp.box(a - (0.12 if sg > 0 else 0), b + (0.12 if sg < 0 else 0), y0 - 0.06, y1, z - 0.05, z + 0.08, ridge, top=ridge * 1.15)
        tip = ex - sg * 0.12
        vp.box(min(tip, tip + sg * 0.22), max(tip, tip + sg * 0.22), y0 - 0.1, y0 + 0.2, z + 0.05, z + 0.32, ridge * 1.1)
    if snow:
        vp.box(x0 + 0.1, x1 - 0.1, y0 + 0.05, y1 - 0.02, z, z + 0.05, C("#F4F6FC"), top=C("#FFFFFF"))
        vp.box(x0 + 0.1, x1 - 0.1, y0 - 0.02, y0 + 0.08, z - 0.1, z + 0.04, C("#F2F4FA"))


def planks(vp, x0, x1, z, t, pal, rng, edge, y0=PD0, y1=PD1, along="x", w=0.32):
    """木板面 + 厚边。along='x'：木板顺 x（长条）；'y'：顺进深（一片片横着看）。"""
    if along == "y":
        for xx in np.arange(x0, x1 - 1e-6, w):
            c = jitter(C(rng.choice(pal)), rng, 0.06)
            vp.box(xx + 0.01, min(x1, xx + w) - 0.01, y0, y1, z - 0.1, z, c * 0.85, top=c, front=c * 0.95)
    else:
        for yy in np.arange(y0, y1 - 1e-6, w):
            xx = x0
            while xx < x1 - 1e-6:
                L = min(rng.uniform(1.2, 2.6), x1 - xx)
                c = jitter(C(rng.choice(pal)), rng, 0.06)
                vp.box(xx + 0.008, xx + L - 0.008, yy + 0.008, min(y1, yy + w) - 0.008, z - 0.1, z, c * 0.85, top=c, front=c)
                xx += L
    vp.box(x0, x1, y0 - 0.03, y1, z - t, z - 0.1, edge * 0.8, front=edge)


# ---------------------------------------------------------------- 屋顶：一栋栋楼
def map_rooftop(c):
    vp, vb, vg, rng, P, plats = c["vp"], c["vb"], c["vg"], c["rng"], c["P"], c["plats"]
    night = P.get("rain") or P.get("moon")
    walls = ["#6A5E78", "#5A6A80", "#7A6262", "#56707A", "#6E6680"] if night else ["#8A6A5E", "#7A6E6A", "#6A7A86"]
    glass = C("#1A2230")
    lit = ["#FFC070", "#FFD49A", "#FFB45A", "#7AE8FF"]
    frame = C("#22262E")
    signs = ["#FF4FB8", "#3CE4FF", "#FFB43A", "#7CFF9A"]
    lights = []
    hw = c["hw"]
    bldg = [p for p in plats if support(plats, p)[0] == 0.0]
    upper = [p for p in plats if p not in bldg]
    depth = 6.0
    for k, (x0, x1, z) in enumerate(sorted(bldg)):
        t = T
        wc = jitter(C(walls[k % len(walls)]), rng, 0.04)
        xa, xb, zt = x0 + 0.1, x1 - 0.1, z - t
        cx = (x0 + x1) / 2
        sym = -1 if cx < 0 else 1
        vb.box(xa, xb, YF, YF + depth, 0, zt, wc * 0.8, front=wc, top=wc)
        # 一楼：店面（卷帘门 / 亮着的橱窗）+ 雨棚 + 招牌
        shop = rng.random() < 0.6
        vb.box(xa, xb, YF - 0.05, YF, 0, 0.25, wc * 0.6)
        if shop:
            vg.box(xa + 0.4, xb - 0.4, YF - 0.06, YF - 0.02, 0.3, 1.9, C(rng.choice(["#FFA04A", "#FFB45A"])) * 0.2)
            for xx in np.arange(xa + 0.4, xb - 0.39, 1.0):
                vb.box(xx - 0.04, xx + 0.04, YF - 0.08, YF - 0.02, 0.3, 1.9, frame)
        else:
            for zz in np.arange(0.3, 1.95, 0.12):
                vb.box(xa + 0.4, xb - 0.4, YF - 0.06, YF - 0.02, zz, zz + 0.07, C("#5A6070") * (0.85 + 0.15 * ((zz * 8) % 2)))
        aw = C(rng.choice(["#B03A3A", "#3A6A8A", "#7A5A2A", "#3A7A5A"]))
        vb.box(xa + 0.2, xb - 0.2, YF - 0.06, YF, 2.0, 2.3, aw * 0.8, top=aw, front=aw)     # 雨棚（贴墙）
        sc = C(signs[k % len(signs)])
        vg.box(cx - 0.9, cx + 0.9, YF - 0.06, YF - 0.02, 2.38, 2.72, sc * 0.9)              # 店招
        lights.append(_pt("shop%d" % k, (cx, YF - 0.7, 2.0), sc, 35.0 if night else 0.0, radius=0.3))
        # 楼上：窗 + 楼层线 + 空调外机
        if zt > 3.2:
            windows(vb, vg, xa + 0.3, xb - 0.3, 3.0, zt - 0.4, YF, rng, frame, glass, lit, 0.55 if night else 0.08, rh=0.9, rgap=0.7, lit_k=0.75)
        for ex in (xa, xb - 0.22):                                                       # 楼角壁柱（亮一点，楼和楼分得开）
            vb.box(ex, ex + 0.22, YF - 0.08, YF, 0, zt, wc * 1.25)
        for zz in np.arange(2.85, zt - 0.2, 1.6):
            vb.box(xa - 0.04, xb + 0.04, YF - 0.06, YF, zz - 0.06, zz, wc * 1.18)
        if zt > 3.4 and rng.random() < 0.7:
            ax = xa + 0.6 if rng.random() < 0.5 else xb - 0.6
            vb.box(ax - 0.4, ax + 0.4, YF - 0.3, YF, 3.4, 3.95, C("#9AA0A8") * 0.8, top=C("#B0B6BE"))
        # 竖招牌（朝外那一侧）
        if (x1 - x0) >= 4 and rng.random() < 0.8:
            sx = xb - 0.35 if sym > 0 else xa + 0.35
            vb.box(sx - 0.28, sx + 0.28, YF - 0.25, YF, 2.9, min(zt - 0.2, 5.2), C("#1A1C24"))
            vg.box(sx - 0.2, sx + 0.2, YF - 0.28, YF - 0.24, 3.0, min(zt - 0.3, 5.1), C(signs[(k + 2) % len(signs)]) * 0.8)
        # 楼顶：可站的楼顶板（往后一直盖到楼背）+ 后 / 两侧女儿墙 + 楼顶杂物
        top = C("#5A6070") if night else C("#9A948E")
        vp.box(x0, x1, PD0, YF + depth, z - 0.12, z, top * 0.9, top=top, front=top * 1.08)
        vp.box(x0, x1, PD0 - 0.04, PD1, z - t, z - 0.12, wc * 0.7, front=wc * 0.95)
        vp.box(x0 - 0.04, x1 + 0.04, PD0 - 0.07, PD0, z - 0.2, z + 0.02, top * 1.15)                  # 压顶线
        vp.box(x0, x1, YF + depth - 0.25, YF + depth, z, z + 0.6, wc * 0.9, top=top)                 # 后女儿墙
        for ex in (x0, x1 - 0.2):
            vp.box(ex, ex + 0.2, YF + 0.2, YF + depth, z, z + 0.4, wc * 0.9, top=top)
        rx = cx + rng.uniform(-0.6, 0.6)
        vb.box(rx - 0.5, rx + 0.5, YF + 3.5, YF + 4.4, z, z + 0.7, C("#7A808A") * 0.85, top=C("#8A9098"))
        lights.append(_pt("plampb%d" % k, (cx, -0.9, z - t - 0.2), K.C(P["lamp"]), 60.0 if night else 0.0, radius=0.25))
    # 街巷：楼与楼之间、楼和场外楼之间（深处一面暗墙 + 一盏小灯 + 路灯）
    xs = sorted([(p[0], p[1]) for p in bldg])
    gaps = [(a[1], b[0]) for a, b in zip(xs[:-1], xs[1:]) if b[0] - a[1] > 0.5]
    for k, (ga, gb) in enumerate(gaps):
        gx = (ga + gb) / 2
        vb.box(ga - 0.2, gb + 0.2, YF + depth + 0.8, YF + depth + 1.1, 0, 7.5, C("#262A34"), front=C("#2E323C"))
        if night:
            vg.box(gx - 0.25, gx + 0.25, YF + depth + 0.75, YF + depth + 0.8, 2.6, 3.2, C("#FFB45A") * 0.7)
        vb.box(gx - 0.05, gx + 0.05, 1.0, 1.1, 0, 3.1, C("#2A2E38"))                               # 路灯
        vb.box(gx - 0.3, gx + 0.3, 0.95, 1.25, 3.05, 3.2, C("#2A2E38"))
        vg.box(gx - 0.24, gx + 0.24, 0.98, 1.22, 2.98, 3.05, C(P["lamp"]))
        lights.append(_pt("alley%d" % k, (gx, 0.6, 2.7), K.C(P["lamp"]), 45.0 if night else 0.0, radius=0.2))
        for q in range(3):                                                                      # 巷子上空的电线
            zz = 6.4 + q * 0.35
            vb.box(ga, gb, YF + 2 + q, YF + 2.02 + q, zz, zz + 0.025, C("#14161C"))
    # 场外两侧的楼（框住画面）
    for sg in (-1, 1):
        a, b = sorted((sg * (hw + 0.2), sg * (hw + 9)))
        wc = C(walls[1])
        vb.box(a, b, YF + 0.6, YF + 7, 0, 9.5, wc * 0.7, front=wc * 0.85, top=wc)
        windows(vb, vg, a + 0.8, b - 0.8, 3.0, 9.0, YF + 0.6, rng, frame, glass, lit, 0.35 if night else 0.05, rh=0.9, rgap=0.7)
    # 楼顶上的东西：水塔、天线
    for (x0, x1, z) in upper:
        zs, bp = support(plats, (x0, x1, z))
        cx = (x0 + x1) / 2
        if abs(cx) > 1.0:
            water_tank(vp, vb, x0, x1, z, zs, rng, night)
        else:
            antenna(vp, vb, vg, x0, x1, z, zs, rng, lights)
    return lights


def water_tank(vp, vb, x0, x1, z, zs, rng, night):
    """楼顶木水塔：钢腿（人后面）+ 木桶身 + 可站的桶盖。"""
    leg, wood, hoop = C("#2A2E38"), C("#6A4A36") if night else C("#8A6446"), C("#3A3E48")
    xa, xb = x0 + 0.25, x1 - 0.25
    zb = z - 2.2
    yc, r = 2.2, 1.25
    for xx in (xa + 0.2, xb - 0.2):
        for yy in (yc - 1.0, yc + 1.0):
            vb.box(xx - 0.08, xx + 0.08, yy - 0.08, yy + 0.08, zs, zb, leg)
    for zz in np.arange(zs + 0.8, zb, 1.0):
        vb.box(xa + 0.1, xb - 0.1, yc - 1.05, yc - 0.95, zz, zz + 0.07, leg)
    for q in range(8):
        tt = (q + 0.5) / 8
        for zq in (zs + (zb - zs) * tt, zb - (zb - zs) * tt):
            xx = xa + 0.2 + (xb - xa - 0.4) * tt
            vb.box(xx - 0.12, xx + 0.12, yc - 1.04, yc - 0.98, zq - 0.04, zq + 0.04, leg)
    for (rr, a, b) in ((r, zb, z - 0.25),):
        for xx in np.arange(xa, xb - 0.01, 0.22):
            c = jitter(wood, rng, 0.06)
            vb.box(xx + 0.01, xx + 0.21, max(YF, yc - rr), yc + rr, a, b, c * 0.8, front=c)
        for zz in (a + 0.3, (a + b) / 2, b - 0.3):
            vb.box(xa - 0.03, xb + 0.03, max(YF, yc - rr) - 0.03, yc + rr + 0.03, zz, zz + 0.08, hoop)
    # 桶盖（可站）：深色木板 + 一道铁箍
    for xx in np.arange(x0, x1 - 0.01, 0.25):
        c = jitter(wood * 0.9, rng, 0.06)
        vp.box(xx + 0.01, xx + 0.24, PD0, yc + rr, z - 0.25, z, c * 0.8, top=c * 1.1, front=c)
    vp.box(x0 - 0.03, x1 + 0.03, PD0 - 0.04, PD0, z - 0.2, z - 0.1, hoop)
    vp.box((x0 + x1) / 2 - 0.15, (x0 + x1) / 2 + 0.15, yc - 0.15, yc + 0.15, z, z + 0.45, wood * 0.8)


def antenna(vp, vb, vg, x0, x1, z, zs, rng, lights):
    """楼顶通信塔：桁架塔身（人后面）+ 可站的检修平台（钢格栅 + 黄黑边）+ 塔顶红灯。"""
    st = C("#3A4050")
    vtruss(vb, 0.0, zs, z + 6.0, 1.4, 1.7, 0.45, st, seg=0.9, w=0.07)
    vtruss(vb, 0.0, z + 6.0, z + 8.0, 1.45, 1.65, 0.2, st, seg=0.7, w=0.05)
    for sx in (-1, 1):                                                       # 碟形天线
        cx = sx * 0.75
        vb.box(cx - 0.35, cx + 0.35, 1.2, 1.3, z + 3.6, z + 4.3, C("#C8CCD2"), front=C("#E0E4EA"))
    vg.box(-0.12, 0.12, 1.43, 1.67, z + 8.0, z + 8.25, C("#FF3030"))
    lights.append(_pt("ant", (0.0, 1.2, z + 8.1), K.C("#FF3030"), 20.0, radius=0.1))
    for sx in (-1, 1):                                                       # 斜撑（平台后沿 → 塔身）
        K.vbeam(vb, (sx * (x1 - 0.3), 1.0, z - 0.3), (sx * 0.45, 1.5, z - 2.2), 0.08, st)
    g = C("#4A5262")
    vp.box(x0, x1, PD0, PD1, z - 0.08, z, g * 0.8, top=g, front=g)
    for xx in np.arange(x0 + 0.1, x1, 0.2):
        vp.box(xx - 0.02, xx + 0.02, PD0, PD1, z - 0.004, z + 0.004, C("#2A2E38"))
    vp.box(x0, x1, PD0 - 0.03, PD1, z - 0.25, z - 0.08, C("#2E3440"))
    for k, xx in enumerate(np.arange(x0, x1, 0.4)):                           # 黄黑警示边
        vp.box(xx, min(x1, xx + 0.4), PD0 - 0.05, PD0 - 0.02, z - 0.24, z - 0.09, C("#E8B020") if k % 2 == 0 else C("#1A1A1A"))
    vp.box(x0, x1, PD1 - 0.04, PD1 + 0.02, z, z + 0.9, st)                     # 后栏杆
    vp.box(x0, x1, PD1 - 0.05, PD1 + 0.03, z + 0.88, z + 0.96, st * 1.2)


# ---------------------------------------------------------------- 码头：集装箱台阶 + 塔吊
DOCK_COLS = ["#2E6A9A", "#D08A2A", "#3A8A6A", "#B8452E", "#4A5AA8", "#C8A030"]
CONT = ["#B8452E", "#2E6A9A", "#D08A2A", "#3A8A6A", "#8A3A5A", "#4A5AA8"]


def container_body(vb, vg, x0, x1, z0, z1, colr, rng, door_side=0):
    """集装箱（人后面）：瓦楞竖纹 + 顶 / 底框 + 角件；door_side ≠ 0 在那一端画箱门锁杆。"""
    y0, y1 = YF, YF + 2.5
    c = colr
    vb.box(x0, x1, y0, y1, z0, z1, c * 0.78, front=c * 0.92, top=c)
    for xx in np.arange(x0 + 0.15, x1 - 0.1, 0.3):
        vb.box(xx, xx + 0.13, y0 - 0.05, y0, z0 + 0.18, z1 - 0.18, c * 1.06)
    for zz in (z0, z1 - 0.16):
        vb.box(x0, x1, y0 - 0.07, y0, zz, zz + 0.16, c * 0.62)
    for xx in (x0, x1 - 0.18):
        vb.box(xx, xx + 0.18, y0 - 0.08, y0, z0, z1, c * 0.58)
        for zz in (z0, z1 - 0.18):
            vb.box(xx - 0.01, xx + 0.19, y0 - 0.1, y0, zz, zz + 0.18, C("#2A2A2E"))
    if door_side:
        dx = x1 - 0.5 if door_side > 0 else x0 + 0.5
        for q in (-0.15, 0.15):
            vb.box(dx + q - 0.025, dx + q + 0.025, y0 - 0.1, y0 - 0.06, z0 + 0.2, z1 - 0.2, C("#C8C8C8") * 0.7)
    # 侧面一块白字标牌（几道白条）
    mx = (x0 + x1) / 2
    if x1 - x0 > 2.5:
        for q in range(3):
            vb.box(mx - 0.8 + q * 0.6, mx - 0.4 + q * 0.6, y0 - 0.06, y0 - 0.03, z1 - 0.7, z1 - 0.45, C("#E8E8E8") * 0.75)


def container_top(vp, x0, x1, z, t, colr):
    c = colr
    vp.box(x0, x1, PD0, YF + 2.5, z - 0.1, z, c * 0.85, top=c * 0.95, front=c)
    for xx in np.arange(x0 + 0.2, x1 - 0.1, 0.5):
        vp.box(xx, xx + 0.06, PD0, YF + 2.5, z - 0.005, z + 0.005, c * 0.7)
    vp.box(x0, x1, PD0 - 0.03, PD1, z - t, z - 0.1, c * 0.62, front=c * 0.85)
    for xx in np.arange(x0 + 0.15, x1 - 0.1, 0.3):
        vp.box(xx, xx + 0.13, PD0 - 0.06, PD0 - 0.03, z - t + 0.04, z - 0.12, c * 0.95)
    for xx in (x0, x1 - 0.2):
        vp.box(xx, xx + 0.2, PD0 - 0.07, PD1, z - t, z + 0.03, C("#2A2A2E"))


def wood_crate(vb, vp, x0, x1, z0, z1, z, t, rng, body=True):
    wc, dk = C("#B08A56"), C("#7A5A34")
    if body:
        vb.box(x0, x1, YF, YF + 2.0, z0, z1, wc * 0.8, front=wc, top=wc)
        for xx in np.arange(x0, x1 - 0.01, 0.3):
            vb.box(xx + 0.01, xx + 0.02, YF - 0.03, YF, z0, z1, dk)
        for zz in (z0, z1 - 0.15):
            vb.box(x0, x1, YF - 0.06, YF, zz, zz + 0.15, dk)
        for xx in (x0, x1 - 0.15):
            vb.box(xx, xx + 0.15, YF - 0.06, YF, z0, z1, dk)
        n = 10
        for q in range(n):                                     # X 撑
            tt = (q + 0.5) / n
            xx = x0 + (x1 - x0) * tt
            for zq in (z0 + (z1 - z0) * tt, z1 - (z1 - z0) * tt):
                vb.box(xx - (x1 - x0) / n / 2, xx + (x1 - x0) / n / 2, YF - 0.05, YF, zq - 0.06, zq + 0.06, dk)
    for xx in np.arange(x0, x1 - 0.01, 0.3):
        c = jitter(wc, rng, 0.05)
        vp.box(xx + 0.01, min(x1, xx + 0.3) - 0.01, PD0, YF + 2.0, z - 0.1, z, c * 0.85, top=c * 1.05, front=c)
    vp.box(x0, x1, PD0 - 0.02, PD1, z - t, z - 0.1, dk, front=wc * 0.9)
    vp.box(x0, x1, PD0 - 0.05, PD0 - 0.02, z - t + 0.03, z - t + 0.12, dk * 0.8)


def map_dock(c):
    vp, vb, vg, rng, P, plats = c["vp"], c["vb"], c["vg"], c["rng"], c["P"], c["plats"]
    lights = []
    crates = [p for p in plats if p[2] <= 7.0]
    crane = [p for p in plats if p[2] > 7.0]
    for k, p in enumerate(sorted(crates, key=lambda q: (q[0], q[2]))):
        x0, x1, z = p
        zs, _ = support(plats, p)
        t = thick(plats, p)
        if x1 - x0 >= 3.0:
            colr = jitter(C(DOCK_COLS[k % len(DOCK_COLS)]), rng, 0.04)
            container_body(vb, vg, x0 + 0.05, x1 - 0.05, zs, z - t, colr, rng, door_side=(1 if x0 < 0 else -1))
            container_top(vp, x0, x1, z, t, colr)
        else:
            wood_crate(vb, vp, x0 + 0.05, x1 - 0.05, zs, z - t, z, t, rng)
    # 塔吊：塔身（正中，人后面）+ 吊臂桁架（走道 = 两侧平台）+ 司机室（顶 = 中间最高的平台）
    yel, dk = C("#E0A030"), C("#3A3430")
    if crane:
        top = max(crane, key=lambda p: p[2])
        arms = [p for p in crane if p is not top]
        zt = top[2]
        za = min(p[2] for p in arms) if arms else zt - 2
        xr = max([abs(p[0]) for p in arms] + [abs(p[1]) for p in arms] + [top[1]])
        vtruss(vb, 0.0, 0.0, za - 0.6, 1.5, 1.9, 0.85, yel * 0.9, seg=1.1, w=0.1)
        vtruss(vb, 0.0, 0.0, za - 0.6, 2.9, 3.3, 0.85, yel * 0.7, seg=1.1, w=0.1)
        vb.box(-1.3, 1.3, 1.4, 3.4, 0, 0.5, C("#6A6A6A"), top=C("#7A7A7A"))                 # 塔基
        truss(vb, -xr - 0.3, xr + 0.3, za - 1.25, za - 0.5, 0.95, 1.25, yel, seg=1.0, w=0.1)  # 吊臂（走道下面）
        truss(vb, -xr - 0.3, xr + 0.3, za - 1.25, za - 0.5, 1.9, 2.1, yel * 0.75, seg=1.0, w=0.1)
        # 司机室（顶上那块平台下面）
        x0, x1 = top[0] + 0.5, top[1] - 0.5
        vb.box(x0, x1, YF, YF + 2.4, za - 0.5, zt - T, yel * 0.85, front=yel)
        vb.box(x0 + 0.4, x0 + 2.4, YF - 0.05, YF, za + 0.0, zt - T - 0.3, C("#1E2A36"))
        vg.box(x0 + 0.5, x0 + 2.3, YF - 0.07, YF - 0.04, za + 0.1, zt - T - 0.4, C("#FFD08A") * 0.22)
        for xx in (x0 + 1.1, x0 + 1.7):
            vb.box(xx - 0.03, xx + 0.03, YF - 0.09, YF - 0.04, za + 0.1, zt - T - 0.4, dk)
        vb.box(x1 - 1.8, x1 - 0.4, YF - 0.05, YF, za + 0.2, zt - T - 0.5, dk)
        # 拉杆：塔顶 → 吊臂两端
        for sx in (-1, 1):
            K.vbeam(vb, (0.0, 1.6, zt + 1.6), (sx * (xr - 0.2), 1.6, za - 0.5), 0.07, dk)
        vtruss(vb, 0.0, zt, zt + 1.7, 1.55, 1.75, 0.3, yel * 0.85, seg=0.85, w=0.07)
        vg.box(-0.1, 0.1, 1.55, 1.75, zt + 1.7, zt + 1.9, C("#FF3020"))
        lights.append(_pt("craneR", (0.0, 1.3, zt + 1.8), K.C("#FF3020"), 12.0, radius=0.1))
        # 吊钩：小车 + 钢缆 + 吊钩（人后面，挂在半空）
        hx = (xr - 1.6)
        vb.box(hx - 0.4, hx + 0.4, 1.0, 1.9, za - 1.55, za - 1.25, dk)
        for dy in (1.25, 1.65):
            vb.box(hx - 0.02, hx + 0.02, dy - 0.02, dy + 0.02, za - 4.2, za - 1.55, C("#1A1A1A"))
        vb.box(hx - 0.3, hx + 0.3, 1.2, 1.7, za - 4.6, za - 4.2, yel, front=C("#E8B020"))
        vb.box(hx - 0.06, hx + 0.06, 1.4, 1.5, za - 5.1, za - 4.6, dk)
        # 平台：吊臂走道（钢格栅 + 黄色边）、司机室顶
        for (x0, x1, z) in crane:
            vp.box(x0, x1, PD0, PD1, z - 0.08, z, C("#5A5A5E") * 0.9, top=C("#6A6A70"), front=C("#6A6A70"))
            for xx in np.arange(x0 + 0.1, x1, 0.2):
                vp.box(xx - 0.02, xx + 0.02, PD0, PD1, z - 0.004, z + 0.004, C("#2A2A2E"))
            vp.box(x0, x1, PD0 - 0.03, PD1, z - 0.36, z - 0.08, yel * 0.85, front=yel)
            for k, xx in enumerate(np.arange(x0, x1, 0.45)):
                vp.box(xx, min(x1, xx + 0.45), PD0 - 0.05, PD0 - 0.02, z - 0.32, z - 0.12, C("#E8B020") if k % 2 == 0 else C("#1A1A1A"))
            vp.box(x0, x1, PD1 - 0.04, PD1 + 0.02, z, z + 0.9, yel * 0.8)
            vp.box(x0, x1, PD1 - 0.05, PD1 + 0.03, z + 0.88, z + 0.96, yel)
            for xx in np.arange(x0 + 0.1, x1, 1.0):
                vp.box(xx - 0.04, xx + 0.04, PD1 - 0.05, PD1 + 0.03, z, z + 0.9, yel)
    quay_props(c)
    return lights


def quay_props(c):
    """岸边：系缆桩、轮胎护舷、缆绳卷、油桶（都在人后面 / 场外两端）。"""
    vb, rng, hw = c["vb"], c["rng"], c["hw"]
    for x in np.arange(-hw - 6, hw + 6, 4.5):
        x += rng.uniform(-0.6, 0.6)
        vb.box(x - 0.22, x + 0.22, 5.3, 5.7, 0, 0.55, C("#2A2A2E"), top=C("#3A3A40"))
        vb.box(x - 0.3, x + 0.3, 5.2, 5.8, 0.5, 0.65, C("#2A2A2E"))
    for sg in (-1, 1):
        for q in range(5):
            x = sg * (hw + 1.2 + q * 0.75)
            col = C(rng.choice(["#3A5A8A", "#8A3A2A", "#4A6A3A"]))
            for zz in (0, 0.95):
                if rng.random() < 0.7 or zz == 0:
                    vb.box(x - 0.32, x + 0.32, 1.0 + rng.uniform(0, 0.4), 1.64 + rng.uniform(0, 0.4), zz, zz + 0.92, col * 0.85, front=col)
                    vb.box(x - 0.34, x + 0.34, 0.98, 1.0, zz + 0.25, zz + 0.32, col * 0.6)


# ---------------------------------------------------------------- 高塔：越往上越窄的玻璃塔
def map_tower(c):
    vp, vb, vg, rng, P, plats = c["vp"], c["vb"], c["vg"], c["rng"], c["P"], c["plats"]
    lights = []
    cen = sorted([p for p in plats if abs((p[0] + p[1]) / 2) < 0.5], key=lambda p: p[2])
    side = [p for p in plats if p not in cen]
    glass, mull, band = C("#2C557E"), C("#C9D3DE"), C("#B8955A")
    hi = C("#6E9CC8")
    for k, p in enumerate(cen):
        x0, x1, z = p
        zs = 0.0 if k == 0 else cen[k - 1][2]
        xa, xb = x0 + 0.35, x1 - 0.35
        dep = 2.2 + 0.4 * (x1 - x0) / 2
        zt = z - T
        vb.box(xa, xb, YF, YF + dep, zs, zt, glass * 0.8, front=glass, top=glass)
        # 玻璃幕墙：竖梃 + 横梃，越往上越亮（天光反射）
        for xx in np.arange(xa, xb + 0.01, 0.6):
            vb.box(xx - 0.035, xx + 0.035, YF - 0.06, YF, zs, zt, mull)
        for zz in np.arange(zs + 0.95, zt, 0.95):
            vb.box(xa, xb, YF - 0.05, YF, zz - 0.03, zz + 0.03, mull * 0.9)
        for zz in np.arange(zs, zt, 0.95):
            u = (zz - zs) / max(0.1, zt - zs)
            for xx in np.arange(xa + 0.035, xb - 0.3, 0.6):
                if rng.random() < 0.35:
                    vb.box(xx, xx + 0.53, YF - 0.03, YF - 0.01, zz + 0.04, min(zt, zz + 0.91), lerp_c(glass, hi, 0.35 + 0.5 * u))
        # 底层：大门（门头灯）
        if k == 0:
            vb.box(-1.2, 1.2, YF - 0.08, YF, 0, 2.2, C("#1E2E40"))
            vg.box(-1.0, 1.0, YF - 0.1, YF - 0.06, 2.25, 2.4, C("#FFF0D0") * 0.8)
            vb.box(-1.4, 1.4, YF - 0.6, YF, 2.4, 2.55, mull, top=C("#FFFFFF"))
        # 楼层板（可站）：白色石材挑檐 + 金色线脚 + 后面玻璃栏板
        st = C("#E4E6EA")
        vp.box(x0, x1, PD0, YF + dep, z - 0.12, z, st * 0.9, top=st * 0.98, front=st)
        vp.box(x0, x1, PD0 - 0.03, PD1, z - T, z - 0.12, C("#8A929C"), front=C("#C8CCD2"))
        vp.box(x0 - 0.02, x1 + 0.02, PD0 - 0.06, PD0 - 0.03, z - 0.26, z - 0.2, band, front=band * 1.15)
        vp.box(x0, x1, PD1 - 0.02, PD1 + 0.04, z, z + 0.95, C("#9CC8E8") * 0.75)
        vp.box(x0, x1, PD1 - 0.04, PD1 + 0.06, z + 0.93, z + 1.0, C("#C8CED6"))
        for xx in np.arange(x0 + 0.05, x1, 1.0):
            vp.box(xx, xx + 0.05, PD1 - 0.04, PD1 + 0.06, z, z + 0.95, C("#C8CED6"))
        vb.box(xa - 0.06, xb + 0.06, YF - 0.08, YF + dep, zs, zs + 0.18, band * 0.8, front=band)
    # 塔顶：塔冠 + 塔尖 + 红灯
    if cen:
        x0, x1, z = cen[-1]
        vb.box(-0.9, 0.9, 1.3, 3.0, z, z + 1.4, glass * 0.9, front=glass * 1.1)
        vb.box(-1.0, 1.0, 1.2, 3.1, z + 1.4, z + 1.6, band, front=band * 1.15)
        for k in range(6):
            w = 0.5 - k * 0.07
            vb.box(-w, w, 2.15 - w, 2.15 + w, z + 1.6 + k * 0.7, z + 2.3 + k * 0.7, mull * (0.9 - 0.04 * k))
        vb.box(-0.05, 0.05, 2.1, 2.2, z + 5.8, z + 7.4, mull)
        vg.box(-0.1, 0.1, 2.05, 2.25, z + 7.4, z + 7.6, C("#FF3020"))
    # 两侧矮台：玻璃小亭（观景台入口）
    for (x0, x1, z) in side:
        xa, xb = x0 + 0.3, x1 - 0.3
        vb.box(xa, xb, YF, YF + 1.8, 0, z - T, C("#3A6A92") * 0.85, front=C("#4A7AA4"))
        for xx in np.arange(xa, xb + 0.01, 0.7):
            vb.box(xx - 0.04, xx + 0.04, YF - 0.06, YF, 0, z - T, mull)
        vb.box(xa, xb, YF - 0.06, YF, 0, 0.25, C("#8A929C"))
        cx = (x0 + x1) / 2
        vg.box(cx - 0.7, cx + 0.7, YF - 0.08, YF - 0.05, z - T - 0.45, z - T - 0.15, C("#BFEFFF") * 0.7)
        st = C("#E4E6EA")
        vp.box(x0, x1, PD0, YF + 1.8, z - 0.12, z, st * 0.9, top=st * 0.98, front=st)
        vp.box(x0, x1, PD0 - 0.03, PD1, z - T, z - 0.12, C("#8A929C"), front=C("#C8CCD2"))
        vp.box(x0 - 0.02, x1 + 0.02, PD0 - 0.06, PD0 - 0.03, z - 0.26, z - 0.2, band, front=band * 1.15)
    return lights


def _pt(name, loc, col, e, **kw):
    """点光（能量 0 就不建）。"""
    return K.add_point(name, loc, col, e, **kw) if e > 0 else None


def lerp_c(a, b, t):
    return a + (b - a) * t


# ---------------------------------------------------------------- 断桥：石拱桥 + 断茬 + 河床
def map_bridge(c):
    vp, vb, vg, rng, P, plats = c["vp"], c["vb"], c["vg"], c["rng"], c["P"], c["plats"]
    lights = []
    stone, stone2, dark = C("#8C8A84"), C("#A29E96"), C("#4A4A48")
    moss = C("#5E7A44")
    decks = [p for p in plats if p[1] - p[0] >= 8]
    rock = [p for p in plats if p[2] < 4 and p not in decks]
    upper = [p for p in plats if p not in decks and p not in rock]
    y0, y1 = YF, YF + 1.8
    for (x0, x1, z) in decks:
        sg = -1 if x0 < 0 else 1
        outer, inner = (x0, x1) if sg < 0 else (x1, x0)          # outer = 靠墙那端，inner = 断口
        zd = z - T
        zsp = 1.5                                                # 起拱高度
        # 桥墩（从河床起）+ 拱
        span = 4.6
        piers = [outer - sg * 0.2]
        while abs(piers[-1] - inner) > span + 1.0:
            piers.append(piers[-1] - sg * (span + 1.3))
        for px in piers:
            a, b = sorted((px - 0.65, px + 0.65))
            vb.box(a, b, y0, y1, -0.3, zsp + 0.1, stone * 0.85, front=stone)
            vb.box(a - 0.15, b + 0.15, y0 - 0.05, y1 + 0.05, -0.3, 0.6, stone * 0.7, front=stone * 0.85)   # 墩脚（分水）
            vb.box(a - 0.08, b + 0.08, y0 - 0.06, y1, zsp, zsp + 0.25, stone2)
        for pa, pb in zip(piers[:-1], piers[1:]):
            a, b = sorted((pa, pb))
            arch_span(vb, a + 0.65, b - 0.65, zsp + 0.25, zd, y0, y1, stone, stone2, rng)
        # 最后一个墩到断口：半个拱，断在断口
        a, b = sorted((piers[-1], inner))
        last_a, last_b = (piers[-1] + 0.65, piers[-1] + 0.65 + span) if sg < 0 else (piers[-1] - 0.65 - span, piers[-1] - 0.65)
        arch_span(vb, last_a, last_b, zsp + 0.25, zd, y0, y1, stone, stone2, rng, clip=(min(a, b) + (0.65 if sg > 0 else 0), max(a, b) - (0.65 if sg < 0 else 0)), broken=inner)
        # 桥面（可站）：石板 + 正面压边 + 后面石栏杆
        for xx in np.arange(min(x0, x1), max(x0, x1) - 0.01, 0.75):
            for (ya, yb) in ((PD0, 0.0), (0.0, PD1 + 0.2)):
                cc = jitter(stone2, rng, 0.05)
                vp.box(xx + 0.01, min(x1, xx + 0.75) - 0.01, ya + 0.01, yb - 0.01, z - 0.12, z, cc * 0.9, top=cc, front=cc)
        vp.box(x0, x1, PD0 - 0.04, PD1 + 0.2, z - T, z - 0.12, stone * 0.8, front=stone)
        vp.box(x0, x1, PD0 - 0.08, PD0 - 0.02, z - 0.22, z - 0.12, stone2 * 1.05)
        for xx in np.arange(x0 + 0.2, x1, 0.75):
            vp.box(xx, xx + 0.04, PD0 - 0.05, PD0 - 0.03, z - T + 0.04, z - 0.25, dark)
        for xx in np.arange(min(x0, x1) + 0.3, max(x0, x1) - 0.2, 1.3):              # 栏杆柱 + 扶手（人后面）
            vb.box(xx - 0.12, xx + 0.12, 0.92, 1.16, z, z + 0.85, stone2, top=stone2 * 1.1)
        rail_a, rail_b = min(x0, x1) + 0.3, max(x0, x1) - 0.3
        if sg < 0:
            rail_b -= 0.8
        else:
            rail_a += 0.8
        vb.box(rail_a, rail_b, 0.96, 1.12, z + 0.62, z + 0.74, stone2 * 0.95, top=stone2 * 1.1)
        vb.box(rail_a, rail_b, 0.98, 1.1, z + 0.12, z + 0.2, stone * 0.9)
        # 断茬：参差的断石、露出的木筋，河床上的碎石
        for q in range(7):
            w = rng.uniform(0.15, 0.4)
            xx = inner + sg * rng.uniform(-0.2, 0.25) - (w if sg < 0 else 0)
            zb = z - rng.uniform(0.6, 1.6)
            vp.box(xx, xx + w, PD0 + rng.uniform(0, 0.6), PD1 + rng.uniform(0, 0.6), zb, z - rng.uniform(0.08, 0.3), stone * rng.uniform(0.7, 0.95))
        for q in range(9):
            xx = inner - sg * rng.uniform(0.4, 2.4)
            s = rng.uniform(0.25, 0.6)
            cc = jitter(stone, rng, 0.08)
            vb.box(xx - s, xx + s, 1.0 + rng.uniform(0, 1.2), 1.4 + rng.uniform(0, 1.2), -0.1, s * rng.uniform(0.6, 1.2), cc * 0.85, top=cc)
        # 青苔
        for q in range(int(abs(x1 - x0) * 1.5)):
            xx = rng.uniform(min(x0, x1), max(x0, x1))
            w = rng.uniform(0.15, 0.4)
            vp.box(xx - w / 2, xx + w / 2, PD0 - 0.07, PD0 - 0.03, z - rng.uniform(0.15, 0.4), z - 0.05, jitter(moss, rng, 0.1))
    # 河中石（可站）：一块大石头（人后面）+ 平顶
    for (x0, x1, z) in rock:
        cx = (x0 + x1) / 2
        K.vox_blob(vb, cx, 1.8, z * 0.42, (x1 - x0) * 0.62, 1.1, z * 0.5, 0.18, [stone * 0.8, stone * 0.9, stone * 0.7], rng, fill=0.95,
                   flat_bottom=0.6)
        for xx in np.arange(x0, x1 - 0.01, 0.4):
            cc = jitter(stone2 * 0.95, rng, 0.06)
            vp.box(xx + 0.01, min(x1, xx + 0.4) - 0.01, PD0, 2.4, z - 0.15, z, cc * 0.85, top=cc, front=cc)
        vp.box(x0 + 0.1, x1 - 0.1, PD0 + 0.05, 2.3, z - 1.0, z - 0.15, stone * 0.75, front=stone * 0.85)
        for q in range(8):
            xx = rng.uniform(x0, x1)
            vp.box(xx - 0.2, xx + 0.2, PD0 - 0.04, PD0 + 0.3, z - 0.3, z + 0.02, jitter(moss, rng, 0.1))
    # 残拱（高处两块）和桥灯亭
    for (x0, x1, z) in upper:
        cx = (x0 + x1) / 2
        sg = -1 if cx < 0 else 1
        zdeck = max([d[2] for d in decks if d[0] <= cx <= d[1]] + [0.0])
        near_gap = min(abs(x0), abs(x1)) < 3.5
        if near_gap:
            broken_arch(vp, vb, x0, x1, z, zdeck, sg, stone, stone2, rng)
        else:
            lamp_pavilion(vp, vb, vg, x0, x1, z, zdeck, rng, lights, P)
    return lights


def arch_span(vb, a, b, zsp, ztop, y0, y1, stone, stone2, rng, clip=None, broken=None):
    """a..b 之间一个半圆拱：拱圈（亮石）+ 拱上实墙到桥面底；clip=(lo, hi) 只画这一段，broken = 断口 x（上沿参差）。"""
    xc, r = (a + b) / 2, (b - a) / 2
    rise = min(r, ztop - zsp - 0.5)
    step = 0.2
    for xx in np.arange(a - 0.3, b + 0.3, step):
        if clip and not (clip[0] - 1e-6 <= xx <= clip[1] + 1e-6):
            continue
        u = (xx + step / 2 - xc) / r
        h = zsp + rise * math.sqrt(max(0.0, 1 - u * u)) if abs(u) < 1 else zsp
        top = ztop
        if broken is not None:
            d = abs(xx - broken)
            if d < 1.0:
                top = ztop - rng.uniform(0.0, 1.2) * (1 - d)
        cc = jitter(stone, rng, 0.04)
        vb.box(xx, xx + step, y0, y1, h + 0.35, top, cc * 0.85, front=cc)
        vb.box(xx, xx + step, y0 - 0.04, y1, h, h + 0.35, stone2 * 0.95, front=stone2)
    vb.box(max(a, clip[0]) if clip else a, min(b, clip[1]) if clip else b, y0 + 0.3, y1, zsp - 0.3, zsp + rise, C("#2A2A28"))   # 拱洞里的暗面


def broken_arch(vp, vb, x0, x1, z, zdeck, sg, stone, stone2, rng):
    """残拱：从桥面升起的一段弧形石拱，顶上是可站的一段，靠断口那端断开。"""
    outer = x0 if sg < 0 else x1
    inner = x1 if sg < 0 else x0
    foot = outer + sg * 2.6
    y0, y1 = 0.95, 1.55
    n = 18
    for q in range(n):
        t0 = q / n
        xa = foot + (outer - foot) * t0
        xb = foot + (outer - foot) * (q + 1) / n
        h = zdeck + (z - zdeck - 0.6) * math.sin(t0 * math.pi / 2)
        vb.box(min(xa, xb), max(xa, xb), y0, y1, max(zdeck, h - 0.35), h + 0.6, stone * 0.85, front=stone)
        vb.box(min(xa, xb), max(xa, xb), y0 - 0.04, y1, h + 0.25, h + 0.6, stone2, front=stone2 * 1.05)
    a, b = sorted((outer, inner))
    vb.box(a, b, y0, y1, z - 0.95, z - T, stone * 0.85, front=stone)
    for xx in np.arange(a, b, 0.25):
        d = abs(xx - inner)
        if d < 0.8:
            vb.box(xx, xx + 0.25, y0, y1, z - 1.2 - rng.uniform(0, 0.9), z - 1.0, stone * 0.8)
    for xx in np.arange(a, b - 0.01, 0.5):
        cc = jitter(stone2, rng, 0.05)
        vp.box(xx + 0.01, min(b, xx + 0.5) - 0.01, PD0, y1, z - 0.15, z, cc * 0.9, top=cc, front=cc)
    vp.box(a, b, PD0 - 0.04, y1, z - T, z - 0.15, stone * 0.8, front=stone)
    vp.box(a, b, PD0 - 0.08, PD0 - 0.02, z - 0.26, z - 0.15, stone2)
    for q in range(5):
        w = rng.uniform(0.12, 0.3)
        xx = inner + sg * rng.uniform(-0.15, 0.2)
        vp.box(xx - w / 2, xx + w / 2, PD0 + rng.uniform(0, 0.5), y1, z - rng.uniform(0.6, 1.2), z - rng.uniform(0.1, 0.3), stone * rng.uniform(0.7, 0.9))


def lamp_pavilion(vp, vb, vg, x0, x1, z, zdeck, rng, lights, P):
    """桥灯亭：两根石柱（人后面）+ 中间吊一盏灯 + 可站的小瓦顶。"""
    st = C("#8C8A84")
    for xx in (x0 + 0.35, x1 - 0.35):
        vb.box(xx - 0.2, xx + 0.2, 0.95, 1.4, zdeck, z - 0.3, st * 0.85, front=st)
        vb.box(xx - 0.28, xx + 0.28, 0.9, 1.45, zdeck, zdeck + 0.4, st * 0.75, front=st * 0.9)
    vb.box(x0 + 0.2, x1 - 0.2, 0.95, 1.4, z - 0.75, z - 0.5, C("#4A3A2E"))
    cx = (x0 + x1) / 2
    vb.box(cx - 0.02, cx + 0.02, 1.15, 1.19, z - 1.3, z - 0.75, C("#1A1A1A"))
    vb.box(cx - 0.32, cx + 0.32, 1.0, 1.4, z - 1.42, z - 1.3, C("#3A2A20"))
    vb.box(cx - 0.32, cx + 0.32, 1.0, 1.4, z - 2.35, z - 2.25, C("#3A2A20"))
    vg.box(cx - 0.27, cx + 0.27, 1.02, 1.38, z - 2.25, z - 1.42, C(P.get("plat_lamp", "#FFC86A")))
    lights.append(_pt("blamp%.0f" % cx, (cx, 0.6, z - 1.8), K.C(P.get("plat_lamp", "#FFC86A")), 40.0, radius=0.2))
    tile_roof(vp, x0, x1, z, T * 0.7, C("#4E5A5E"), C("#3A4448"), C("#6E7A7E"))


# ---------------------------------------------------------------- 竹林：竹竿上绑的竹排
def map_bamboo(c):
    vp, vb, vg, rng, P, plats = c["vp"], c["vb"], c["vg"], c["rng"], c["P"], c["plats"]
    pal = P.get("bamboo", [("#5E9A3E", "#A6D060")])
    cols = {}
    for p in plats:
        cols.setdefault(round((p[0] + p[1]) / 2, 1), []).append(p)
    rope = C("#C8B07A")
    import stage_bamboo as SB
    for cx, ps in cols.items():
        ztop = max(p[2] for p in ps)
        dk, lt = C(pal[0][0]), C(pal[0][1])
        # 一根粗竹竿（人后面）从地面一直长上去 + 竹节 + 竹叶
        h = ztop + rng.uniform(2.2, 3.4)
        w = 0.34
        yc = 1.15
        z = 0.0
        while z < h:
            seg = rng.uniform(0.75, 1.0)
            cc = lerp_c(dk, lt, rng.uniform(0.2, 0.5))
            vb.box(cx - w / 2, cx + w / 2, yc - w / 2, yc + w / 2, z, min(h, z + seg), cc * 0.85, front=cc, top=cc)
            vb.box(cx - w / 2 - 0.03, cx + w / 2 + 0.03, yc - w / 2 - 0.03, yc + w / 2 + 0.03, z + seg - 0.05, z + seg + 0.02, lt * 1.1)
            z += seg
        for q in range(3):
            SB.leaf_spray(vb, cx + rng.uniform(-0.3, 0.3), yc + 0.2, h - q * 0.9, rng, P["leaf"], size=0.9 - q * 0.15, side=rng.choice((-1, 1)))
        for (x0, x1, z) in ps:
            t = 0.3
            # 竹排：五根横竹顺 x，一根根并排
            ys = np.linspace(PD0, PD1, 6)
            for k in range(5):
                ya, yb = ys[k] + 0.01, ys[k + 1] - 0.01
                cc = lerp_c(dk, lt, rng.uniform(0.35, 0.7))
                vp.box(x0, x1, ya, yb, z - t, z, cc * 0.8, top=cc * 1.05, front=cc)
                for xx in np.arange(x0 + rng.uniform(0.2, 0.5), x1 - 0.1, rng.uniform(0.7, 0.9)):
                    vp.box(xx - 0.03, xx + 0.03, ya - 0.005, yb + 0.005, z - t - 0.01, z + 0.012, lt * 1.15)
            # 两道麻绳 + 下面两根横撑
            for xx in (x0 + 0.3, x1 - 0.42):
                vp.box(xx, xx + 0.12, PD0 - 0.03, PD1 + 0.03, z - t - 0.03, z + 0.02, rope, top=rope * 1.1)
            for yy in (PD0 + 0.25, PD1 - 0.35):
                vp.box(x0 + 0.15, x1 - 0.15, yy, yy + 0.12, z - t - 0.14, z - t, dk * 0.8)
            # 斜撑（竹排后沿 → 竹竿）
            for sx in (-1, 1):
                ex = cx + sx * (x1 - x0) / 2 * 0.8
                K.vbeam(vb, (ex, 1.0, z - t), (cx + sx * 0.2, 1.1, z - t - 1.1), 0.08, dk * 0.9)
            vb.box(cx - w / 2 - 0.05, cx + w / 2 + 0.05, yc - w / 2 - 0.05, yc + w / 2 + 0.05, z - t - 0.1, z - t + 0.08, rope)
    return []


# ---------------------------------------------------------------- 道场：吊梁、匾额、兵器台
PLAQUE = [".##...##...##.....##..#########.", ".###..###..##.....##..##....###.", "..#.###########...##..##.....##.",
          ".....##########...##..#########.", ".....##########.#####.##....###.", "####.##########..###..#########.",
          "####.##......##...##............", "..##.##########...##.###########", "..##.##########...##..##........",
          "..##.##.....###...##.##########.", "..##.##......##...#############.", "..##.##########.#####..##.##.##.",
          ".#############..########.###.##.", "################.....##.#######.", ".#..###########..........#.####."]


def map_dojo(c):
    vp, vb, vg, rng, P, plats = c["vp"], c["vb"], c["vg"], c["rng"], c["P"], c["plats"]
    W = P["wood"]
    red, dark, gold = C(W["beam"]), C(W["dark"]), C(W["gold"])
    H = c["H"]
    zb = H - 1.2                       # 大殿大梁底
    xs = OPTS["dojo"]["hall_xs"]
    low = [p for p in plats if p[2] < 3.5]
    plaque = [p for p in plats if p[2] > 10.0]
    beams = [p for p in plats if p not in low and p not in plaque]
    K.build_platforms(c["coll"], beams, "lacquer", rng, c["mats"], P=dict(lamp=P["lamp"]))
    rodc = red * 0.8
    for (x0, x1, z) in beams:
        cx = (x0 + x1) / 2
        if abs(cx) < 0.5:              # 中间横梁：两根朱漆吊杆吊在大梁上（避开匾额）
            for sx in (-1, 1):
                xx = sx * (x1 - 0.25)
                if plaque and abs(xx) < plaque[0][1] + 0.15:
                    xx = sx * (plaque[0][1] + 0.2)
                vb.box(xx - 0.06, xx + 0.06, 0.88, 1.0, z, zb, rodc)
                vb.box(xx - 0.12, xx + 0.12, 0.85, 1.05, z - 0.1, z + 0.12, gold * 0.8)
        else:                           # 侧梁：外端搭在柱子上（一根穿插枋伸到柱子），里端一根吊杆
            sg = -1 if cx < 0 else 1
            outer = x0 if sg < 0 else x1
            inner = x1 if sg < 0 else x0
            px = min(xs, key=lambda v: abs(v - outer))
            a, b = sorted((outer, px))
            vb.box(a - 0.1, b + 0.1, 0.9, 4.0, z - 0.42, z - 0.12, red * 0.85, front=red)
            vb.box(a - 0.15, b + 0.15, 0.9, 1.0, z - 0.75, z - 0.42, dark, front=gold * 0.7)
            ix = inner - sg * 0.3
            vb.box(ix - 0.06, ix + 0.06, 0.88, 1.0, z, zb, rodc)
            vb.box(ix - 0.12, ix + 0.12, 0.85, 1.05, z - 0.1, z + 0.12, gold * 0.8)
    for (x0, x1, z) in plaque:        # 匾额：上沿可站，下面挂一块黑漆金字匾（人后面）
        a, b = x0 + 0.1, x1 - 0.1
        zt = z - 0.35
        hb = 1.9
        vb.box(a, b, 0.84, 1.0, zt - hb, zt, C("#1E1410"), front=C("#241812"))
        for (za, zz) in ((zt - hb, zt - hb + 0.14), (zt - 0.14, zt)):
            vb.box(a - 0.05, b + 0.05, 0.8, 1.0, za, zz, gold * 0.75, front=gold)
        for xx in (a - 0.05, b - 0.09):
            vb.box(xx, xx + 0.14, 0.8, 1.0, zt - hb, zt, gold * 0.75, front=gold)
        gh, gw = len(PLAQUE), len(PLAQUE[0])
        px = min((b - a - 0.5) / gw, (hb - 0.45) / gh)
        ox = (a + b) / 2 - gw * px / 2
        oz = zt - hb / 2 + gh * px / 2
        for r, row in enumerate(PLAQUE):
            for q, ch in enumerate(row):
                if ch == "#":
                    vb.box(ox + q * px, ox + (q + 1) * px, 0.79, 0.84, oz - (r + 1) * px, oz - r * px, gold * 1.05, front=C("#F2D27A"))
        for sx in (-1, 1):
            xx = sx * (b - 0.4)
            vb.box(xx - 0.03, xx + 0.03, 0.9, 0.96, z, zb, C("#2A2018"))
        vp.box(x0, x1, PD0, PD1, z - 0.35, z, red * 0.85, top=C("#9A4630"), front=red * 1.1)
        vp.box(x0, x1, PD0 - 0.04, PD0, z - 0.28, z - 0.2, gold, front=gold * 1.1)
        for ex in (x0, x1 - 0.3):
            vp.box(ex, ex + 0.3, PD0 - 0.06, PD1, z - 0.38, z + 0.02, gold * 0.7, top=gold, front=gold)
    for (x0, x1, z) in low:          # 靠墙矮台：木台（台身在人后面）+ 台上兵器架
        dais(vp, vb, x0, x1, z, rng, W, c["mats"])
    return []


def dais(vp, vb, x0, x1, z, rng, W, mats, rack=True):
    red, dark, gold = C(W["beam"]), C(W["dark"]), C(W["gold"])
    wood = C(W["floor"][0])
    vb.box(x0 + 0.1, x1 - 0.1, YF, YF + 2.2, 0, z - 0.3, dark * 0.9, front=dark)
    for xx in np.arange(x0 + 0.1, x1 - 0.1, 1.0):
        vb.box(xx, xx + 0.12, YF - 0.06, YF, 0, z - 0.3, red * 0.8)
        vb.box(xx + 0.2, xx + 0.88, YF - 0.04, YF, 0.35, z - 0.7, C(W["shoji"]) * 0.55)
        for zz in np.arange(0.35, z - 0.7, 0.35):
            vb.box(xx + 0.2, xx + 0.88, YF - 0.06, YF - 0.04, zz, zz + 0.04, dark)
    for xx in np.arange(x0, x1 - 0.01, 0.3):
        cc = jitter(wood, rng, 0.06)
        vp.box(xx + 0.01, min(x1, xx + 0.3) - 0.01, PD0, YF + 2.2, z - 0.12, z, cc * 0.85, top=cc, front=cc)
    vp.box(x0, x1, PD0 - 0.03, PD1, z - 0.3, z - 0.12, red * 0.9, front=red * 1.05)
    vp.box(x0, x1, PD0 - 0.06, PD0 - 0.03, z - 0.22, z - 0.18, gold)
    if rack:
        cx = (x0 + x1) / 2
        ry = YF + 1.0
        for sx in (-1, 1):
            vb.box(cx + sx * 1.3 - 0.07, cx + sx * 1.3 + 0.07, ry, ry + 0.14, z, z + 1.7, dark)
        for zz in (z + 0.5, z + 1.45):
            vb.box(cx - 1.45, cx + 1.45, ry - 0.02, ry + 0.16, zz, zz + 0.1, red * 0.9)
        for q in range(7):
            xx = cx - 1.05 + q * 0.35
            col = C("#C8A070") if q % 2 == 0 else C("#8A5A34")
            vb.box(xx - 0.035, xx + 0.035, ry - 0.08, ry - 0.01, z + 0.1, z + 1.75 + (0.25 if q % 3 == 0 else 0), col)


# ---------------------------------------------------------------- 演武场：擂台、断开的门梁、看台、灯架
def map_arena4(c):
    vp, vb, vg, rng, P, plats = c["vp"], c["vb"], c["vg"], c["rng"], c["P"], c["plats"]
    W = P["wood"]
    red, dark, gold = C("#8E2A20"), C(W["dark"]), C(W["gold"])
    lights = []
    ring = max(plats, key=lambda p: p[1] - p[0])
    rest = [p for p in plats if p is not ring]
    gates = [p for p in rest if support(plats, p, frac=0.5)[1] is ring]
    stands = [p for p in rest if p not in gates and max(abs(p[0]), abs(p[1])) >= c["hw"] - 0.1]
    rig = [p for p in rest if p not in gates and p not in stands]
    # 擂台：石座（人后面）+ 台面（青灰石板 + 朱红边 + 金线）+ 后面两根角柱带旗
    x0, x1, z = ring
    st = C("#4A505A")
    vb.box(x0 + 0.1, x1 - 0.1, YF, YF + 3.5, 0, z - T, st * 0.85, front=st)
    for xx in np.arange(x0 + 0.6, x1 - 0.4, 1.6):
        vb.box(xx, xx + 1.2, YF - 0.05, YF, 0.35, z - T - 0.35, st * 0.7)
        vb.box(xx + 0.45, xx + 0.75, YF - 0.08, YF - 0.05, 0.9, 1.3, gold * 0.6)
    for k in range(3):                                                # 台阶（两端，人后面）
        for sg in (-1, 1):
            ex = x1 if sg > 0 else x0
            a, b = sorted((ex + sg * 0.1, ex + sg * (1.4 - k * 0.45)))
            vb.box(a, b, YF + 0.2, YF + 2.8, 0, (k + 1) * (z - T) / 3.2, st * 0.75, top=st * 0.95)
    top = C("#5E6470")
    for xx in np.arange(x0, x1 - 0.01, 1.0):
        for (ya, yb) in ((PD0, 0.0), (0.0, YF + 3.5)):
            cc = jitter(top, rng, 0.05)
            vp.box(xx + 0.015, min(x1, xx + 1.0) - 0.015, ya + 0.015, yb - 0.015, z - 0.12, z, cc * 0.9, top=cc, front=cc)
    vp.box(x0, x1, PD0 - 0.05, PD1, z - T, z - 0.12, red * 0.85, front=red)
    vp.box(x0, x1, PD0 - 0.08, PD0 - 0.04, z - 0.24, z - 0.18, gold, front=gold * 1.1)
    vp.box(x0, x1, PD0 - 0.08, PD0 - 0.04, z - T + 0.06, z - T + 0.1, gold * 0.8)
    for xx in np.arange(x0 + 1.0, x1 - 0.5, 2.0):
        vp.box(xx - 0.18, xx + 0.18, PD0 - 0.1, PD0 - 0.05, z - 0.42, z - 0.28, gold * 0.75, front=C("#FFE3A0"))
    for sg in (-1, 1):
        px = sg * (abs(x1) - 0.3)
        vb.box(px - 0.15, px + 0.15, 1.0, 1.3, z, z + 2.2, red * 0.9, front=red)
        vb.box(px - 0.2, px + 0.2, 0.95, 1.35, z + 2.2, z + 2.35, gold)
        fx = px - sg * 0.15
        a, b = sorted((fx, fx - sg * 0.9))
        vb.box(a, b, 1.08, 1.12, z + 1.3, z + 2.15, C("#C83A2A"), front=C("#D84A32"))
    L = _pt("ringA", (0.0, -1.0, z + 6.5), K.C("#FFD8A8"), 260.0, kind='AREA')     # 擂台上方一盏暖色面光（雨夜里擂台是亮的）
    if L:
        L.data.size = 12.0
        lights.append(L)
    # 门梁：两根门柱（站在擂台上，人后面）+ 朱漆梁 + 瓦顶 + 里端断开
    for (gx0, gx1, gz) in gates:
        sg = -1 if gx0 < 0 else 1
        outer = gx0 if sg < 0 else gx1
        inner = gx1 if sg < 0 else gx0
        pxo = outer - sg * 0.45
        vb.box(pxo - 0.24, pxo + 0.24, 1.0, 1.5, z, gz - 0.3, red * 0.85, front=red)
        vb.box(pxo - 0.32, pxo + 0.32, 0.95, 1.55, z, z + 0.4, st, front=st * 1.1)
        vb.box(pxo - 0.3, pxo + 0.3, 0.95, 1.55, gz - 1.4, gz - 1.2, gold * 0.7, front=gold)
        vb.box(min(outer, inner) + 0.1, max(outer, inner) - 0.1, 1.0, 1.4, gz - 1.25, gz - 0.95, red * 0.8, front=red)   # 下枋
        a, b = sorted((outer, inner))
        tile_roof(vp, a, b, gz, 0.45, C("#2E3238"), C("#1E2226"), C("#4A5058"), curl=0.3)
        vp.box(a, b, PD0 + 0.05, PD1 - 0.05, gz - 0.7, gz - 0.45, red * 0.85, front=red)
        for q in range(6):                                            # 断口：参差的木茬
            w = rng.uniform(0.1, 0.22)
            xx = inner + sg * rng.uniform(-0.1, 0.15)
            vp.box(xx - w / 2, xx + w / 2, PD0 + rng.uniform(0, 0.5), PD1 - rng.uniform(0, 0.4), gz - rng.uniform(0.7, 1.1),
                   gz - rng.uniform(0.15, 0.4), C("#6A4A30") * rng.uniform(0.8, 1.1))
        vb.box(inner + sg * 0.05 - 0.02, inner + sg * 0.05 + 0.02, 1.05, 1.09, gz - 2.2, gz - 0.7, C("#C8B07A"))      # 断下来的绳
    # 看台：一级级石阶看台（人后面）+ 木长凳 + 栏杆
    for (sx0, sx1, sz) in stands:
        zs, _ = support(plats, (sx0, sx1, sz), frac=0.5)
        a, b = sx0 + 0.1, sx1 - 0.1
        vb.box(a, b, YF, YF + 3.0, zs, sz - 0.3, st * 0.8, front=st * 0.95)
        for zz in np.arange(zs + 0.6, sz - 0.4, 0.75):
            vb.box(a, b, YF - 0.05, YF, zz, zz + 0.08, st * 1.1)
        for xx in np.arange(a + 0.4, b, 1.4):
            vb.box(xx, xx + 0.12, YF - 0.06, YF, zs, sz - 0.3, red * 0.75)
        wood = C("#8A5A34")
        for xx in np.arange(sx0, sx1 - 0.01, 0.35):
            cc = jitter(wood, rng, 0.06)
            vp.box(xx + 0.01, min(sx1, xx + 0.35) - 0.01, PD0, YF + 3.0, sz - 0.12, sz, cc * 0.85, top=cc, front=cc)
        t = thick(plats, (sx0, sx1, sz))
        vp.box(sx0, sx1, PD0 - 0.03, PD1, sz - t, sz - 0.12, red * 0.8, front=red * 0.95)
        vb.box(sx0, sx1, YF + 2.6, YF + 2.8, sz, sz + 1.0, dark)                   # 后栏杆
        vb.box(sx0, sx1, YF + 2.55, YF + 2.85, sz + 0.95, sz + 1.05, red)
        for xx in np.arange(sx0 + 0.3, sx1, 1.6):                               # 灯笼
            vb.box(xx - 0.02, xx + 0.02, YF + 2.6, YF + 2.64, sz + 1.05, sz + 1.6, dark)
            vg.box(xx - 0.2, xx + 0.2, YF + 2.42, YF + 2.82, sz + 1.6, sz + 2.1, C(P["lamp"]))
        lights.append(_pt("stand%.0f_%.0f" % (sx0, sz), ((sx0 + sx1) / 2, 0.5, sz + 1.6), K.C(P["lamp"]), 60.0, radius=0.25))
    # 灯架：吊在大梁上的钢桁架走道，下面一排射灯朝擂台
    for (lx0, lx1, lz) in rig:
        stc = C("#2E3036")
        vp.box(lx0, lx1, PD0, PD1, lz - 0.08, lz, stc * 1.3, top=C("#4A4E56"), front=stc * 1.5)
        for xx in np.arange(lx0 + 0.1, lx1, 0.2):
            vp.box(xx - 0.02, xx + 0.02, PD0, PD1, lz - 0.004, lz + 0.004, C("#1A1C20"))
        truss(vp, lx0, lx1, lz - 0.55, lz - 0.08, PD0 - 0.04, PD0 + 0.02, stc * 1.4, seg=0.7, w=0.07)
        vp.box(lx0, lx1, PD1 - 0.04, PD1 + 0.02, lz, lz + 0.85, stc)
        for sx in (lx0 + 0.3, lx1 - 0.3):
            vb.box(sx - 0.03, sx + 0.03, 0.9, 0.96, lz, c["H"] + 1.0, C("#1A1C20"))
        cxr = (lx0 + lx1) / 2
        for q, xx in enumerate(np.linspace(lx0 + 0.6, lx1 - 0.6, 3)):
            vb.box(xx - 0.2, xx + 0.2, 1.0, 1.4, lz - 1.05, lz - 0.55, C("#1A1C20"))
            vg.box(xx - 0.15, xx + 0.15, 0.96, 1.0, lz - 1.0, lz - 0.62, C("#FFF2D0"))
        lights.append(_pt("rig%.0f" % cxr, (cxr, 0.2, lz - 1.2), K.C("#FFE8C0"), 900.0, radius=0.3, kind='SPOT'))
        L = lights[-1]
        try:
            L.data.spot_size = math.radians(80)
            L.rotation_euler = (0.0, math.radians(-14 if cxr > 0 else 14), 0.0)
        except Exception:
            pass
    return lights


# ---------------------------------------------------------------- 古寺：两座楼阁 + 悬空钟楼
def map_temple4(c):
    vp, vb, vg, rng, P, plats = c["vp"], c["vb"], c["vg"], c["rng"], c["P"], c["plats"]
    W = P["wood"]
    red, dark, gold = C("#9A3424"), C("#3A2A22"), C(W["gold"])
    tile, ridge, end = C("#4A5464"), C("#2E3440"), C("#6A7484")
    snow = P.get("garden") == "snow"
    shoji = C(W["shoji"])
    lights = []
    left = sorted([p for p in plats if p[1] < -3.0], key=lambda p: p[2])
    mid = sorted([p for p in plats if abs((p[0] + p[1]) / 2) < 0.5], key=lambda p: p[2])
    for side in (left, sorted([(-q[1], -q[0], q[2]) for q in left], key=lambda p: p[2])):
        if not side:
            continue
        xs0 = min(p[0] for p in side)
        xs1 = max(p[1] for p in side)
        floors = [p for p in side if (p[1] - p[0]) <= 7.5]          # 楼板（楼面）
        eaves = [p for p in side if p not in floors]               # 屋檐（比楼板宽）
        allz = sorted(p[2] for p in side)
        ztop = allz[-1]
        core = min(floors, key=lambda p: p[1] - p[0]) if floors else side[0]
        ca, cb = core[0] + 0.3, core[1] - 0.3
        dep = 3.6
        # 台基
        base = min(floors, key=lambda p: p[2]) if floors else None
        if base:
            vb.box(base[0], base[1], YF, YF + dep + 0.4, 0, base[2] - 0.3, C("#8A8478"), front=C("#9A9488"))
            for zz in np.arange(0.4, base[2] - 0.3, 0.45):
                vb.box(base[0], base[1], YF - 0.04, YF, zz, zz + 0.04, C("#6A6458"))
        # 柱子（人后面）从台基一直到顶层屋檐底
        npost = 3
        for k in range(npost):
            px = ca + (cb - ca) * k / (npost - 1)
            vb.box(px - 0.2, px + 0.2, YF + 0.05, YF + 0.45, base[2] if base else 0, ztop - T, red * 0.85, front=red)
        # 每一层：墙（格扇门窗，透一点暖光）+ 斗拱
        lv = sorted(floors, key=lambda p: p[2])
        for k, fl in enumerate(lv):
            za = fl[2]
            nxt = [p for p in side if p[2] > za]
            zb_ = min(p[2] for p in nxt) - T if nxt else za + 3
            wa, wb = fl[0] + 0.5, fl[1] - 0.5
            yw = YF + 1.2
            vb.box(wa, wb, yw, yw + 0.2, za, zb_ - 0.6, dark)
            for xx in np.arange(wa + 0.1, wb - 0.5, 0.9):
                vg.box(xx + 0.05, xx + 0.8, yw - 0.03, yw, za + 0.3, zb_ - 1.0, shoji * (0.5 if k == 0 else 0.35))
                for q in np.arange(za + 0.3, zb_ - 1.0, 0.28):
                    vb.box(xx + 0.05, xx + 0.8, yw - 0.05, yw - 0.03, q, q + 0.035, dark)
                vb.box(xx + 0.41, xx + 0.45, yw - 0.05, yw - 0.03, za + 0.3, zb_ - 1.0, dark)
            vb.box(wa - 0.1, wb + 0.1, YF + 0.5, YF + 1.2, zb_ - 0.6, zb_ - 0.05, red * 0.8, front=red)   # 额枋
            vb.box(wa - 0.1, wb + 0.1, YF + 0.48, YF + 0.5, zb_ - 0.45, zb_ - 0.38, gold)
            # 楼面（可站）：木地板 + 后面一道木栏杆
            planks(vp, fl[0], fl[1], za, 0.4, ["#8A5A34", "#7A4E2E", "#94643A"], rng, red * 0.85)
            vp.box(fl[0], fl[1], PD0 - 0.05, PD0 - 0.02, za - 0.3, za - 0.22, gold)
            vb.box(fl[0] + 0.1, fl[1] - 0.1, 0.9, 1.0, za + 0.85, za + 0.95, red)
            for xx in np.arange(fl[0] + 0.2, fl[1] - 0.1, 0.45):
                vb.box(xx - 0.03, xx + 0.03, 0.92, 0.98, za, za + 0.85, red * 0.85)
            if snow:
                vp.box(fl[0] + 0.05, fl[1] - 0.05, PD0 + 0.05, PD1, za, za + 0.04, C("#F2F4FA"), top=C("#FFFFFF"))
        # 屋檐（可站）：瓦顶 + 檐下斗拱 + 檐角风铃
        for (ea, eb, ez) in eaves:
            tile_roof(vp, ea, eb, ez, T, tile, ridge, end, snow=snow, curl=0.45)
            for xx in np.arange(ea + 0.6, eb - 0.4, 1.1):
                vb.box(xx - 0.25, xx + 0.25, YF, YF + 0.6, ez - 0.85, ez - T, red * 0.75, front=red * 0.9)
                vb.box(xx - 0.12, xx + 0.12, YF - 0.04, YF, ez - 0.75, ez - 0.6, gold * 0.8)
            for ex in (ea + 0.2, eb - 0.2):
                vb.box(ex - 0.02, ex + 0.02, 0.98, 1.02, ez - 1.0, ez - 0.5, dark)
                vb.box(ex - 0.08, ex + 0.08, 0.94, 1.06, ez - 1.2, ez - 1.0, gold * 0.8)
            if ez >= ztop - 0.01:          # 最上面那层：正脊 + 鸱吻（在人后面）
                rz = ez + 0.9
                vb.box(ea + 1.0, eb - 1.0, 2.6, 3.0, ez, rz, tile * 0.85, front=tile)
                vb.box(ea + 0.9, eb - 0.9, 2.55, 3.05, rz, rz + 0.25, ridge, front=ridge * 1.2)
                for ex in (ea + 0.9, eb - 1.3):
                    vb.box(ex, ex + 0.4, 2.55, 3.05, rz, rz + 0.65, ridge * 1.1)
                for yy in np.arange(YF, 2.6, 0.3):                         # 屋面（往后坡上去）
                    hz = ez + (yy - YF) / (2.6 - YF) * 0.9
                    vb.box(ea + 0.3, eb - 0.3, yy, yy + 0.3, ez - 0.1, hz, tile * 0.9, top=tile)
                    if snow:
                        vb.box(ea + 0.3, eb - 0.3, yy, yy + 0.3, hz, hz + 0.05, C("#F4F6FC"))
        # 二层匾 / 灯笼
        if lv:
            fl = lv[0]
            lx = (fl[0] + fl[1]) / 2
            for q in (-1.6, 1.6):
                vb.box(lx + q - 0.02, lx + q + 0.02, 0.95, 0.99, fl[2] + 2.1, fl[2] + 2.6, dark)
                vg.box(lx + q - 0.22, lx + q + 0.22, 0.75, 1.19, fl[2] + 1.45, fl[2] + 2.1, C("#FF8A50"))
            lights.append(_pt("tlan%.0f" % lx, (lx, 0.3, fl[2] + 1.8), K.C("#FFB070"), 40.0, radius=0.3))
    # 钟楼：四条腿（人后面）+ 钟台（可站）+ 吊在里面的铜钟 + 小瓦顶（可站）
    if mid:
        deck = mid[0]
        roof = mid[-1] if len(mid) > 1 else None
        dx0, dx1, dz = deck
        for sx in (dx0 + 0.25, dx1 - 0.25):
            vb.box(sx - 0.18, sx + 0.18, 0.95, 1.35, 0, dz - 0.3, red * 0.8, front=red)
            vb.box(sx - 0.25, sx + 0.25, 0.9, 1.4, 0, 0.35, C("#8A8478"))
        for zq in (dz * 0.38, dz * 0.72):                           # 腿间两道横枋
            vb.box(dx0 + 0.25, dx1 - 0.25, 1.0, 1.25, zq - 0.12, zq + 0.12, red * 0.7, front=red * 0.85)
        planks(vp, dx0, dx1, dz, 0.4, ["#8A5A34", "#7A4E2E"], rng, red * 0.85)
        vp.box(dx0, dx1, PD0 - 0.05, PD0 - 0.02, dz - 0.3, dz - 0.22, gold)
        if snow:
            vp.box(dx0 + 0.05, dx1 - 0.05, PD0 + 0.05, PD1, dz, dz + 0.04, C("#F2F4FA"), top=C("#FFFFFF"))
        if roof:
            rx0, rx1, rz = roof
            for sx in (rx0 + 0.15, rx1 - 0.15):
                vb.box(sx - 0.14, sx + 0.14, 0.95, 1.3, dz, rz - T, red * 0.8, front=red)
            vb.box(rx0, rx1, 0.95, 1.6, rz - T - 0.4, rz - T, red * 0.75, front=red)
            bz1 = rz - T - 0.5
            bronze, patina = C("#7A5A2E"), C("#4E7A66")
            vb.box(-0.03, 0.03, 1.6, 1.66, bz1 - 0.35, bz1, dark)
            prof = [(0.0, 0.62), (0.15, 0.6), (0.55, 0.5), (0.85, 0.42), (1.0, 0.3)]
            bh = 1.9
            for (ta, ra), (tb, rb) in zip(prof[:-1], prof[1:]):
                rr = (ra + rb) / 2
                za_, zb2 = bz1 - 0.35 - bh * (1 - ta), bz1 - 0.35 - bh * (1 - tb)
                vb.box(-rr, rr, 1.6 - rr * 0.6, 1.6 + rr * 0.6, za_, zb2, bronze * 0.85, front=lerp_c(bronze, patina, 0.4))
            for zz in (bz1 - 0.35 - bh * 0.85, bz1 - 0.35 - bh * 0.45):
                vb.box(-0.62, 0.62, 1.2, 2.0, zz, zz + 0.07, bronze * 1.2)
            tile_roof(vp, rx0, rx1, rz, T, tile, ridge, end, snow=snow, curl=0.4)
            vb.box(-0.12, 0.12, 1.2, 1.5, rz, rz + 0.8, gold * 0.8)                  # 宝顶
            vb.box(-0.22, 0.22, 1.15, 1.55, rz + 0.35, rz + 0.5, gold)
    # 庭院：石灯笼、香炉（人后面）
    for x in (-3.6, 3.6):
        stc = C("#8A8E96")
        vb.box(x - 0.35, x + 0.35, 2.2, 2.9, 0, 0.2, stc)
        vb.box(x - 0.12, x + 0.12, 2.43, 2.67, 0.2, 0.9, stc)
        vb.box(x - 0.32, x + 0.32, 2.23, 2.87, 0.9, 1.4, stc * 0.8)
        vg.box(x - 0.2, x + 0.2, 2.21, 2.23, 1.0, 1.3, C("#FFC070"))
        vb.box(x - 0.45, x + 0.45, 2.1, 3.0, 1.4, 1.55, stc * 1.1, top=C("#F4F6FC") if snow else stc)
    vb.box(-0.6, 0.6, 3.0, 3.8, 0, 0.7, C("#5A4A3A"), top=C("#6A5A44"))
    vb.box(-0.7, 0.7, 2.9, 3.9, 0.7, 0.85, C("#4A3A2E"))
    return lights


# ---------------------------------------------------------------- 港口：门式吊臂 + 集装箱 + 栈桥
def map_harbor4(c):
    vp, vb, vg, rng, P, plats = c["vp"], c["vb"], c["vg"], c["rng"], c["P"], c["plats"]
    lights = []
    boom = max(plats, key=lambda p: (p[1] - p[0]) * (p[2] > 6))
    cab = [p for p in plats if p[2] > boom[2]]
    rest = [p for p in plats if p is not boom and p not in cab]
    piers = [p for p in rest if p[2] <= 3.0]
    boxes = [p for p in rest if p not in piers]
    org, dk = C("#D86A2A"), C("#2A2C32")
    bx0, bx1, bz = boom
    # 门架腿：两侧各一对 A 形腿（人后面）
    for sg in (-1, 1):
        lx = sg * (abs(bx0) - 0.7)
        for yy in (1.0, 3.2):
            vb.box(lx - 0.35, lx + 0.35, yy, yy + 0.45, 0.0, bz - 1.2, org * (0.9 if yy < 2 else 0.65), front=org)
        for zz in (2.0, 5.0, bz - 1.6):
            vb.box(lx - 0.22, lx + 0.22, 1.45, 3.2, zz, zz + 0.3, org * 0.7)
        vb.box(lx - 0.6, lx + 0.6, 0.9, 3.75, 0, 0.6, dk, top=dk * 1.4)                 # 行走台车
        for wx in (-0.35, 0.35):
            vb.box(lx + wx - 0.18, lx + wx + 0.18, 0.86, 0.9, 0.05, 0.4, C("#1A1A1A"))
        vg.box(lx - 0.1, lx + 0.1, 0.94, 1.0, 1.0, 1.2, C("#FFB43A"))
    # 吊臂：箱形主梁（平台）+ 下面一道桁架（人后面），两端伸出一点
    truss(vb, bx0 - 1.5, bx1 + 1.5, bz - 1.25, bz - 0.5, 0.95, 1.3, org * 0.85, seg=1.1, w=0.1)
    vb.box(bx0 - 1.5, bx1 + 1.5, 1.3, 3.4, bz - 1.2, bz - 0.5, org * 0.6, front=org * 0.7)
    vp.box(bx0, bx1, PD0, PD1, bz - 0.08, bz, C("#5A5A5E") * 0.9, top=C("#66666C"), front=C("#6A6A70"))
    for xx in np.arange(bx0 + 0.1, bx1, 0.2):
        vp.box(xx - 0.02, xx + 0.02, PD0, PD1, bz - 0.004, bz + 0.004, C("#2A2A2E"))
    vp.box(bx0, bx1, PD0 - 0.03, PD1, bz - T, bz - 0.08, org * 0.85, front=org)
    for xx in np.arange(bx0 + 0.6, bx1 - 0.3, 1.2):
        vp.box(xx - 0.05, xx + 0.05, PD0 - 0.06, PD0 - 0.03, bz - T + 0.05, bz - 0.12, org * 0.65)
    vp.box(bx0, bx1, PD1 - 0.04, PD1 + 0.02, bz, bz + 0.9, org * 0.8)
    vp.box(bx0, bx1, PD1 - 0.05, PD1 + 0.03, bz + 0.88, bz + 0.96, org)
    for xx in np.arange(bx0 + 0.1, bx1, 1.0):
        vp.box(xx - 0.04, xx + 0.04, PD1 - 0.05, PD1 + 0.03, bz, bz + 0.9, org)
    for xx in np.arange(bx0 + 1.0, bx1 - 0.5, 2.6):                    # 臂下的作业灯
        vg.box(xx - 0.25, xx + 0.25, -0.3, 0.3, bz - T - 0.04, bz - T, C("#FFE8B0"))
    lights.append(_pt("boomL", (0.0, 0.0, bz - T - 0.3), K.C("#FFE8B0"), 220.0, radius=0.8, kind='AREA'))
    try:
        lights[-1].data.size = 14.0
        lights[-1].rotation_euler = (0.0, 0.0, 0.0)
    except Exception:
        pass
    # 小车 + 吊具（人后面，挂在吊臂下）
    for hx in (-3.6, 3.6):
        vb.box(hx - 0.5, hx + 0.5, 1.0, 2.2, bz - 1.6, bz - 1.25, dk)
        for dy in (1.3, 1.9):
            vb.box(hx - 0.02, hx + 0.02, dy - 0.02, dy + 0.02, bz - 4.0, bz - 1.6, C("#1A1A1A"))
        vb.box(hx - 1.0, hx + 1.0, 1.1, 2.1, bz - 4.3, bz - 4.0, C("#E8B020"), front=C("#F0C030"))
    # 司机室 / 机房（最高平台）：吊臂上方的塔
    for (cx0, cx1, cz) in cab:
        a, b = cx0 + 0.15, cx1 - 0.15
        vb.box(a, b, YF, YF + 2.0, bz, cz - T, org * 0.85, front=org)
        vb.box(a + 0.25, b - 0.25, YF - 0.05, YF, bz + 1.4, cz - T - 0.35, C("#1E2A36"))
        vg.box(a + 0.35, b - 0.35, YF - 0.07, YF - 0.04, bz + 1.5, cz - T - 0.45, C("#FFD08A") * 0.28)
        vb.box(-0.03, 0.03, YF - 0.09, YF - 0.04, bz + 1.5, cz - T - 0.45, C("#1E2A36"))
        for zz in np.arange(bz + 0.2, bz + 1.3, 0.25):
            vb.box(a + 0.2, b - 0.2, YF - 0.05, YF - 0.02, zz, zz + 0.1, org * 0.6)
        vp.box(cx0, cx1, PD0, YF + 2.0, cz - 0.1, cz, org * 0.8, top=C("#6A6A70"), front=org)
        vp.box(cx0, cx1, PD0 - 0.03, PD1, cz - T, cz - 0.1, org * 0.7, front=org * 0.9)
        vg.box(-0.1, 0.1, 1.5, 1.7, cz + 0.6, cz + 0.8, C("#FF3020"))
        vb.box(-0.04, 0.04, 1.56, 1.64, cz, cz + 0.6, dk)
        lights.append(_pt("cabR", (0.0, 1.2, cz + 0.7), K.C("#FF3020"), 12.0, radius=0.1))
    # 集装箱（叠两层）
    for k, p in enumerate(sorted(boxes, key=lambda q: (q[0], q[2]))):
        x0, x1, z = p
        zs, _ = support(plats, p)
        t = thick(plats, p)
        if x1 - x0 >= 3.0:
            colr = jitter(C(CONT[(k * 3 + 1) % len(CONT)]), rng, 0.04)
            container_body(vb, vg, x0 + 0.05, x1 - 0.05, zs, z - t, colr, rng, door_side=(1 if x0 < 0 else -1))
            container_top(vp, x0, x1, z, t, colr)
        else:
            wood_crate(vb, vp, x0 + 0.05, x1 - 0.05, zs, z - t, z, t, rng)
    # 栈桥：木桩（人后面）+ 木板面
    for (x0, x1, z) in piers:
        for xx in np.arange(x0 + 0.3, x1 - 0.1, 1.5):
            for yy in (1.0, 2.2):
                vb.box(xx - 0.2, xx + 0.2, yy, yy + 0.4, -0.2, z - 0.3, C("#4A3A2E") * (1 if yy < 2 else 0.7), front=C("#5A4632"))
                vb.box(xx - 0.22, xx + 0.22, yy - 0.02, yy + 0.42, 0.3, 0.48, C("#2A2A2E"))
                vb.box(xx - 0.22, xx + 0.22, yy - 0.02, yy + 0.42, 1.2, 1.3, C("#2A2A2E"))
        vb.box(x0 + 0.1, x1 - 0.1, 1.0, 2.6, z - 0.55, z - 0.3, C("#3A2E24"))
        n = 10
        for q in range(n):
            tt = (q + 0.5) / n
            xx = x0 + 0.3 + (x1 - x0 - 0.6) * tt
            vb.box(xx - (x1 - x0) / n / 2, xx + (x1 - x0) / n / 2, 1.02, 1.08, 0.5 + (z - 1.2) * tt - 0.05, 0.5 + (z - 1.2) * tt + 0.05, C("#3A2E24"))
        planks(vp, x0, x1, z, 0.3, ["#7A6450", "#6A5644", "#84705A"], rng, C("#4A3A2E"), along="y", w=0.28)
        if abs((x0 + x1) / 2) < 0.5:
            for xx in (x0 + 0.2, x1 - 0.2):
                vb.box(xx - 0.06, xx + 0.06, 0.95, 1.07, z, z + 0.9, C("#4A3A2E"))
            vb.box(x0 + 0.1, x1 - 0.1, 0.96, 1.06, z + 0.82, z + 0.92, C("#5A4632"))
    quay_props(c)
    return lights


# ---------------------------------------------------------------- 第八轮（12-16）：王冠庭院 crown6 = 一座宫门（双阙 + 角楼 + 飞桥 + 王冠）
# 平台（场地中心 x = 0）：11 米 ±(4..8) = 双阙顶的金瓦屋面；8.5 米 ±(9..14) = 角楼金瓦顶；8 米 ±2.5 = 双阙之间的飞桥（白石栏板）；
# 5.5 米 ±(5.5..10) = 连到角楼的回廊屋面；3 米 ±(1..5) = 城台（须弥座）顶，正中 ±1 是门洞；2.5 米 ±(10..15) = 两侧白石月台。
# 整体剪影：中间低、两侧双阙最高、外侧角楼次之，正中飞桥上方挂一顶金王冠——平台连起来就是一顶王冠。
def crown_ornament(vb, vg, cx, cz, y, s=1.0):
    """飞桥上方挂的金王冠（人后面）：底圈 + 五个尖（中间最高）+ 尖顶红宝石 + 圈上一排宝石（发光）。"""
    gold, gold_d, gem, pearl = C("#F0C04A"), C("#B8862E"), C("#E8304A"), C("#FFF2D6")
    w = 3.4 * s
    x0 = cx - w / 2
    vb.box(x0, x0 + w, y, y + 0.5, cz, cz + 0.5 * s, gold_d, front=gold)                         # 底圈
    vb.box(x0 - 0.06, x0 + w + 0.06, y - 0.04, y + 0.54, cz + 0.42 * s, cz + 0.55 * s, gold)
    for q in range(7):                                                                             # 圈上的宝石
        gx = x0 + 0.28 * s + q * (w - 0.56 * s) / 6
        vg.box(gx - 0.1 * s, gx + 0.1 * s, y - 0.06, y - 0.02, cz + 0.14 * s, cz + 0.34 * s,
               gem if q % 2 == 0 else C("#3AA0FF"))
    peaks = [(-0.42, 0.9), (-0.21, 1.25), (0.0, 1.7), (0.21, 1.25), (0.42, 0.9)]
    for (px, ph) in peaks:
        xc = cx + px * w
        n = 8
        for k in range(n):                                                                         # 尖：往上收窄
            t = k / n
            hw = (0.36 - 0.3 * t) * s
            z0 = cz + 0.5 * s + ph * s * t
            vb.box(xc - hw, xc + hw, y + 0.06, y + 0.44, z0, z0 + ph * s / n + 0.01, gold_d * (0.95 + 0.1 * t), front=gold * (0.95 + 0.08 * t))
        zt = cz + 0.5 * s + ph * s
        vg.box(xc - 0.13 * s, xc + 0.13 * s, y + 0.02, y + 0.3, zt - 0.02, zt + 0.24 * s, pearl if abs(px) > 0.1 else gem)
    # 挂绳（两根金链往上挂到看不见的梁上）
    for sx in (-0.38, 0.38):
        vb.box(cx + sx * w - 0.03, cx + sx * w + 0.03, y + 0.22, y + 0.28, cz + 1.0 * s, cz + 3.6 * s, gold_d)


def gold_roof(vp, vb, x0, x1, z, t, tile, ridge, end, dep=1.8, ridge_h=0.9, top=True, finial=None):
    """金瓦屋面（可站，人前面那片 = 平台板）+ 往后坡上去的屋面和正脊、两端鸱吻（人后面）；finial：宝顶的 x。"""
    tile_roof(vp, x0, x1, z, t, tile, ridge, end, curl=0.45)
    if not top:
        return
    yb = YF + 0.2
    for yy in np.arange(yb, yb + dep, 0.3):                                                        # 后坡
        hz = z + (yy - yb) / dep * ridge_h
        vb.box(x0 + 0.25, x1 - 0.25, yy, yy + 0.3, z - 0.1, hz, tile * 0.88, top=tile * 1.05)
        for xx in np.arange(x0 + 0.4, x1 - 0.3, 0.3):
            vb.box(xx, xx + 0.08, yy, yy + 0.3, hz, hz + 0.05, tile * 0.7)
    rz = z + ridge_h
    vb.box(x0 + 0.35, x1 - 0.35, yb + dep - 0.25, yb + dep + 0.15, rz - 0.1, rz + 0.26, ridge, front=ridge * 1.15)
    for ex, sg in ((x0 + 0.35, 1), (x1 - 0.35, -1)):                                               # 鸱吻
        a, b = sorted((ex, ex + sg * 0.45))
        vb.box(a, b, yb + dep - 0.3, yb + dep + 0.2, rz, rz + 0.62, ridge * 1.1)
        a2, b2 = sorted((ex + sg * 0.1, ex + sg * 0.32))
        vb.box(a2, b2, yb + dep - 0.32, yb + dep + 0.22, rz + 0.62, rz + 0.8, end)
    if finial is not None:
        fx = finial
        vb.box(fx - 0.22, fx + 0.22, yb + dep - 0.3, yb + dep + 0.2, rz + 0.2, rz + 0.5, end * 0.9)
        vb.box(fx - 0.14, fx + 0.14, yb + dep - 0.24, yb + dep + 0.14, rz + 0.5, rz + 1.05, end)
        vb.box(fx - 0.24, fx + 0.24, yb + dep - 0.34, yb + dep + 0.24, rz + 0.72, rz + 0.84, end * 1.1)


def bracket_band(vb, x0, x1, z0, z1, y, blue, green, gold, red):
    """檐下斗拱带（人后面）：蓝绿彩画的横枋 + 一攒攒斗拱 + 金线。"""
    vb.box(x0, x1, y, y + 0.35, z0, z0 + 0.32, green * 0.9, front=green)
    vb.box(x0, x1, y - 0.02, y + 0.35, z0 + 0.13, z0 + 0.18, gold)
    for xx in np.arange(x0 + 0.35, x1 - 0.2, 0.62):
        vb.box(xx - 0.16, xx + 0.16, y - 0.06, y + 0.3, z0 + 0.32, z1 - 0.18, blue * 0.85, front=blue)
        vb.box(xx - 0.26, xx + 0.26, y - 0.1, y + 0.3, z1 - 0.18, z1, green, front=green * 1.1)
        vb.box(xx - 0.05, xx + 0.05, y - 0.12, y - 0.1, z1 - 0.14, z1 - 0.04, gold)
    vb.box(x0, x1, y + 0.3, y + 0.5, z0, z1, red * 0.6)


def lattice(vb, vg, x0, x1, z0, z1, y, frame, glow, n=None, k_glow=1.0):
    """格扇门窗（人后面）：暗红框 + 透暖光的格心（竖棂 + 横棂）。"""
    n = n or max(1, int((x1 - x0) / 0.9))
    w = (x1 - x0) / n
    for q in range(n):
        a, b = x0 + q * w + 0.06, x0 + (q + 1) * w - 0.06
        vg.box(a + 0.06, b - 0.06, y + 0.02, y + 0.05, z0 + 0.15, z1 - 0.15, glow * k_glow)
        vb.box(a, b, y - 0.03, y + 0.02, z0, z0 + 0.15, frame)
        vb.box(a, b, y - 0.03, y + 0.02, z1 - 0.15, z1, frame)
        vb.box(a, a + 0.08, y - 0.03, y + 0.02, z0, z1, frame)
        vb.box(b - 0.08, b, y - 0.03, y + 0.02, z0, z1, frame)
        for xx in np.arange(a + 0.2, b - 0.1, 0.2):
            vb.box(xx - 0.018, xx + 0.018, y - 0.02, y + 0.02, z0 + 0.15, z1 - 0.15, frame * 0.9)
        for zz in np.arange(z0 + 0.35, z1 - 0.15, 0.24):
            vb.box(a + 0.08, b - 0.08, y - 0.02, y + 0.02, zz - 0.018, zz + 0.018, frame * 0.9)


def palace_lantern(vb, vg, x, z_top, y, L, lights, name, e=45.0):
    """宫灯（人后面，挂在檐下 / 桥下）：吊绳 + 金顶 + 红灯身（发光）+ 金底 + 红穗。"""
    red, gold, dark = C("#E8402A"), C("#E2B24A"), C("#2A1A14")
    vb.box(x - 0.02, x + 0.02, y - 0.02, y + 0.02, z_top - L, z_top, dark)
    zc = z_top - L - 0.42
    vb.box(x - 0.32, x + 0.32, y - 0.32, y + 0.32, zc + 0.36, zc + 0.48, gold * 0.85, top=gold)
    vg.box(x - 0.36, x + 0.36, y - 0.36, y + 0.36, zc - 0.32, zc + 0.36, red)
    for dx in (-0.36, 0.36):
        vb.box(x + dx - 0.03, x + dx + 0.03, y - 0.39, y - 0.33, zc - 0.32, zc + 0.36, gold * 0.7)
    vb.box(x - 0.26, x + 0.26, y - 0.26, y + 0.26, zc - 0.44, zc - 0.32, gold * 0.85)
    vb.box(x - 0.05, x + 0.05, y - 0.05, y + 0.05, zc - 0.85, zc - 0.44, red * 0.8)
    lights.append(_pt(name, (x, y - 0.9, zc), K.C("#FFB060"), e, radius=0.3))


def map_crown6(c):
    vp, vb, vg, rng, P, plats = c["vp"], c["vb"], c["vg"], c["rng"], c["P"], c["plats"]
    lights = []
    red, red_d, wall = C("#B0301E"), C("#7A2016"), C("#9E2C22")
    gold, gold_d = C("#E2B24A"), C("#B8862E")
    marble, marble_d, marble_s = C("#E6E2D8"), C("#BEB8AC"), C("#D4CFC4")
    tile, ridge, end = C("#D9A030"), C("#A86E1C"), C("#F0C458")
    blue, green = C("#2E5A9A"), C("#2E7A70")
    glow = C("#FFCF8A")
    dark = C("#3A1E1A")

    def find(x0, x1, z):
        for p in plats:
            if abs(p[0] - x0) < 0.3 and abs(p[1] - x1) < 0.3 and abs(p[2] - z) < 0.1:
                return p
        return None
    # 平台按高度分组（不写死坐标，左右各自找，镜像对称）
    lo = sorted([p for p in plats if p[2] < 2.8], key=lambda p: p[0])                 # 2.5 两侧月台
    pod = sorted([p for p in plats if 2.8 <= p[2] < 4.0], key=lambda p: p[0])         # 3.0 城台顶
    gal = sorted([p for p in plats if 5.0 <= p[2] < 6.5], key=lambda p: p[0])         # 5.5 回廊屋面
    bridge = [p for p in plats if 7.5 <= p[2] < 8.25]                                 # 8.0 飞桥
    corner = sorted([p for p in plats if 8.25 <= p[2] < 9.5], key=lambda p: p[0])     # 8.5 角楼顶
    towers = sorted([p for p in plats if p[2] >= 10.0], key=lambda p: p[0])           # 11 双阙顶
    ytw = 1.0                                                                          # 楼身正面（人后面）
    # ---------------------------------------------------------------- 城台（须弥座白石，正中门洞）
    if pod:
        zt = pod[0][2]
        gate_a = max(p[1] for p in pod if p[1] < 0.01) if any(p[1] < 0.01 for p in pod) else -1.0
        gate_b = min(p[0] for p in pod if p[0] > -0.01) if any(p[0] > -0.01 for p in pod) else 1.0
        ex = max(abs(t[0]) for t in towers) + 0.6 if towers else 8.6
        for (a, b) in ((-ex, gate_a), (gate_b, ex)):
            vb.box(a, b, ytw + 0.6, ytw + 6.0, 0.0, zt - 0.02, marble_d, front=marble)
            for (z0, z1, k) in ((0.0, 0.32, 0.86), (0.32, 0.5, 1.0), (zt - 0.75, zt - 0.55, 1.0), (zt - 0.55, zt - 0.3, 0.86)):
                vb.box(a, b, ytw + 0.52, ytw + 0.6, z0, z1, marble_s * k, front=marble * k)          # 上下枭混线脚
            for xx in np.arange(a + 0.4, b - 0.3, 1.6):                                                # 束腰上的壶门浮雕
                vb.box(xx, xx + 1.1, ytw + 0.56, ytw + 0.6, 0.85, zt - 1.0, marble_d * 0.92)
                vb.box(xx + 0.15, xx + 0.95, ytw + 0.55, ytw + 0.57, 1.0, zt - 1.15, marble * 0.96)
        # 门洞：两侧门垛 + 里面暗、尽头透出内院的暖光
        for sx in (gate_a, gate_b):
            vb.box(sx - 0.12, sx + 0.12, ytw + 0.5, ytw + 6.0, 0.0, zt, marble_d)
        vb.box(gate_a + 0.1, gate_b - 0.1, ytw + 0.6, ytw + 6.0, -0.02, 0.02, C("#8A8478"))         # 门洞地面（穿过去就是内院）
        lights.append(_pt("gate_in", (0.0, ytw + 3.2, zt - 0.8), K.C("#FFB070"), 60.0, radius=0.4))       # 门洞里一盏暖灯，看得出纵深
        for q in range(3):                                                                              # 门洞顶的券（往里一层层）
            yq = ytw + 0.6 + q * 0.5
            vb.box(gate_a, gate_b, yq, yq + 0.5, zt - 0.38 + q * 0.06, zt, marble_d * (0.8 - 0.12 * q))
        # 城台顶的白石栏板（人后面，栏杆柱 + 栏板）
        for (a, b) in ((-ex, gate_a), (gate_b, ex)):
            vb.box(a, b, ytw + 0.55, ytw + 0.75, zt, zt + 0.12, marble_d)
            for xx in np.arange(a + 0.15, b, 0.9):
                vb.box(xx - 0.09, xx + 0.09, ytw + 0.56, ytw + 0.74, zt, zt + 1.05, marble, top=marble * 1.05)
                vb.box(xx - 0.12, xx + 0.12, ytw + 0.53, ytw + 0.77, zt + 1.05, zt + 1.2, marble_s)
            vb.box(a, b, ytw + 0.6, ytw + 0.7, zt + 0.15, zt + 0.82, marble_s * 0.97)
            vb.box(a, b, ytw + 0.58, ytw + 0.72, zt + 0.82, zt + 0.9, marble)
        # 可站的城台顶面（平台板）：白石 + 金边
        for (x0, x1, z) in pod:
            vp.box(x0, x1, PD0, PD1, z - 0.06, z, marble * 0.95, top=marble, front=marble)
            for xx in np.arange(x0, x1 - 0.05, 1.0):
                vp.box(xx, xx + 0.03, PD0, PD1, z - 0.004, z + 0.002, marble_d)
            vp.box(x0, x1, PD0 - 0.04, PD1, z - T, z - 0.06, marble_s * 0.9, front=marble_s)
            vp.box(x0, x1, PD0 - 0.07, PD0 - 0.03, z - 0.2, z - 0.12, gold)
            for xx in np.arange(x0 + 0.5, x1 - 0.3, 1.0):                                               # 栏板下的螭首（吐水龙头）
                vp.box(xx - 0.09, xx + 0.09, PD0 - 0.34, PD0 - 0.04, z - T - 0.05, z - T + 0.17, marble_s, front=marble)
                vp.box(xx - 0.06, xx + 0.06, PD0 - 0.38, PD0 - 0.34, z - T - 0.02, z - T + 0.1, marble_d)
    # ---------------------------------------------------------------- 门楼正身（双阙之间、飞桥之下）：红柱 + 格扇（透暖光）+ 斗拱
    if pod and bridge:
        zt = pod[0][2]
        bx0, bx1, bz = bridge[0]
        ya = ytw + 1.6
        a, b = -(min(abs(t[0]) for t in towers) if towers else 4.0), (min(abs(t[0]) for t in towers) if towers else 4.0)
        vb.box(a, b, ya + 0.15, ya + 0.6, zt, bz - 0.2, wall * 0.75)
        for xx in np.linspace(a + 0.25, b - 0.25, 6):
            vb.box(xx - 0.2, xx + 0.2, ya - 0.2, ya + 0.2, zt, bz - 1.0, red * 0.9, front=red)
            vb.box(xx - 0.28, xx + 0.28, ya - 0.28, ya + 0.28, zt, zt + 0.3, marble_d)
        xs = np.linspace(a + 0.25, b - 0.25, 6)
        for (p0, p1) in zip(xs[:-1], xs[1:]):
            lattice(vb, vg, p0 + 0.22, p1 - 0.22, zt + 0.35, bz - 1.45, ya + 0.15, red_d, glow, k_glow=0.55 if abs((p0 + p1) / 2) > 1 else 0.8)
        bracket_band(vb, a, b, bz - 1.0, bz - 0.25, ya - 0.35, blue, green, gold, red)
        # 门匾（正中，金边蓝底）
        vb.box(-1.1, 1.1, ya - 0.5, ya - 0.4, bz - 2.35, bz - 1.3, gold_d, front=gold)
        vb.box(-0.95, 0.95, ya - 0.53, ya - 0.5, bz - 2.22, bz - 1.43, C("#1E3A7A"))
        for q, xx in enumerate((-0.45, 0.45)):
            vb.box(xx - 0.24, xx + 0.24, ya - 0.55, ya - 0.53, bz - 2.05, bz - 1.6, gold)
    # ---------------------------------------------------------------- 飞桥（8 米）：白石桥面 + 后栏板 + 桥下券洞，桥上方挂金王冠
    for (x0, x1, z) in bridge:
        vp.box(x0, x1, PD0, PD1, z - 0.06, z, marble * 0.95, top=marble, front=marble)
        vp.box(x0, x1, PD0 - 0.04, PD1, z - T, z - 0.06, marble_s * 0.92, front=marble_s)
        vp.box(x0, x1, PD0 - 0.07, PD0 - 0.03, z - 0.24, z - 0.14, gold)
        for xx in np.arange(x0 + 0.3, x1 - 0.2, 0.6):                                                   # 桥底雕花小拱
            vp.box(xx - 0.05, xx + 0.05, PD0 - 0.05, PD0, z - T - 0.25, z - T, marble_d)
        vb.box(x0 - 0.3, x1 + 0.3, ytw - 0.1, ytw + 0.9, z - 0.9, z - T, marble_d, front=marble_s)       # 桥身（人后面）
        vb.box(x0, x1, ytw, ytw + 0.2, z, z + 0.1, marble_d)                                            # 后栏板
        for xx in np.arange(x0 + 0.1, x1 + 0.01, 0.62):
            vb.box(xx - 0.08, xx + 0.08, ytw + 0.02, ytw + 0.18, z, z + 1.0, marble, top=marble * 1.05)
            vb.box(xx - 0.11, xx + 0.11, ytw - 0.01, ytw + 0.21, z + 1.0, z + 1.14, marble_s)
        vb.box(x0, x1, ytw + 0.05, ytw + 0.15, z + 0.12, z + 0.78, marble_s * 0.97)
        crown_ornament(vb, vg, (x0 + x1) / 2, z + 1.75, ytw + 1.2, s=1.0)
        for xx in (x0 + 0.6, x1 - 0.6):                                                                  # 桥下两盏宫灯
            palace_lantern(vb, vg, xx, z - T, 0.95, 0.55, lights, "clan%.1f" % xx, e=55.0)
    # ---------------------------------------------------------------- 双阙（11 米顶）：红墙、两层格窗、斗拱、金瓦顶 + 宝顶
    zbase = pod[0][2] if pod else 0.0
    for (x0, x1, z) in towers:
        a, b = x0 + 0.1, x1 - 0.1
        vb.box(a, b, ytw, ytw + 3.6, zbase, z - T, wall, front=wall * 1.08)
        for xx in (a, b - 0.32):                                                                          # 角柱
            vb.box(xx, xx + 0.32, ytw - 0.06, ytw + 0.3, zbase, z - T - 0.9, red, front=red * 1.12)
        vb.box(a, b, ytw - 0.08, ytw + 0.4, zbase, zbase + 0.45, marble_d, front=marble_s)               # 墙裙
        mid = zbase + (z - zbase) * 0.48
        lattice(vb, vg, a + 0.55, b - 0.55, zbase + 0.9, mid - 0.5, ytw - 0.04, red_d, glow, k_glow=0.34)
        vb.box(a, b, ytw - 0.12, ytw + 0.3, mid - 0.4, mid - 0.05, green * 0.9, front=green)              # 腰枋（彩画，不是平台）
        vb.box(a, b, ytw - 0.14, ytw + 0.3, mid - 0.27, mid - 0.2, gold)
        lattice(vb, vg, a + 0.55, b - 0.55, mid + 0.25, z - T - 1.25, ytw - 0.04, red_d, glow, k_glow=0.5)
        bracket_band(vb, a, b, z - T - 1.0, z - T, ytw - 0.4, blue, green, gold, red)
        gold_roof(vp, vb, x0, x1, z, T, tile, ridge, end, dep=2.0, ridge_h=1.0, finial=(x0 + x1) / 2)
        for xx in (x0 + 0.5, x1 - 0.5):                                                                   # 檐角风铃
            vb.box(xx - 0.02, xx + 0.02, PD0 + 0.1, PD0 + 0.14, z - T - 0.55, z - T, dark)
            vb.box(xx - 0.09, xx + 0.09, PD0 + 0.03, PD0 + 0.21, z - T - 0.8, z - T - 0.55, gold)
    # ---------------------------------------------------------------- 回廊（5.5 米屋面）：红柱、格扇、坐凳栏杆，连到角楼
    for (x0, x1, z) in gal:
        zs_, _ = support(plats, (x0, x1, z), frac=0.3)
        tile_roof(vp, x0, x1, z, T, tile, ridge, end, curl=0.4)
        pod_ex = (max(abs(t[0]) for t in towers) + 0.6) if towers else 8.6
        for xx in np.linspace(x0 + 0.25, x1 - 0.25, 4):
            z0 = zbase if abs(xx) < pod_ex else 0.0                                                     # 柱脚：城台上 / 地上
            vb.box(xx - 0.16, xx + 0.16, 1.0, 1.32, z0, z - T, red * 0.95, front=red * 1.1)
        bracket_band(vb, x0 + 0.1, x1 - 0.1, z - T - 0.7, z - T, 0.95, blue, green, gold, red)
        lattice(vb, vg, x0 + 0.4, x1 - 0.4, zbase + 0.5, z - T - 0.9, 2.6, red_d, glow, k_glow=0.5)
        vb.box(x0, x1, 2.62, 2.9, 0.0, z - T, wall * 0.7)
        for yy in np.arange(YF + 0.2, 2.6, 0.3):                                                         # 屋面后坡
            hz = z + (yy - YF - 0.2) / 1.8 * 0.6
            vb.box(x0 + 0.2, x1 - 0.2, yy, yy + 0.3, z - 0.1, hz, tile * 0.85, top=tile)
        lx = (x0 + x1) / 2
        palace_lantern(vb, vg, lx, z - T - 0.7, 0.95, 0.4, lights, "glan%.1f" % lx, e=70.0 if P.get("palace_rain") else 40.0)
    # ---------------------------------------------------------------- 角楼（8.5 米顶）：站在两侧月台上，十字脊的意思用前后两道脊表现
    zlo = lo[0][2] if lo else 0.0
    for (x0, x1, z) in corner:
        a, b = x0 + 0.4, x1 - 0.4
        vb.box(a, b, ytw, ytw + 3.4, zlo, z - T, wall, front=wall * 1.08)
        for xx in (a, b - 0.3):
            vb.box(xx, xx + 0.3, ytw - 0.06, ytw + 0.28, zlo, z - T - 0.8, red, front=red * 1.12)
        lattice(vb, vg, a + 0.9, b - 0.9, zlo + 1.2, z - T - 1.4, ytw - 0.04, red_d, glow, k_glow=0.38)
        bracket_band(vb, a, b, z - T - 0.9, z - T, ytw - 0.4, blue, green, gold, red)
        gold_roof(vp, vb, x0, x1, z, T, tile, ridge, end, dep=1.6, ridge_h=0.8, finial=(x0 + x1) / 2)
        lx = (x0 + x1) / 2
        palace_lantern(vb, vg, lx + (1.6 if lx > 0 else -1.6), z - T, 0.95, 0.4, lights, "klan%.1f" % lx, e=70.0 if P.get("palace_rain") else 40.0)
    # ---------------------------------------------------------------- 两侧白石月台（2.5 米）：须弥座 + 栏板，台上铜鹤、铜鼎
    for (x0, x1, z) in lo:
        a, b = x0, x1
        vb.box(a, b, ytw, ytw + 4.5, 0.0, z - 0.02, marble_d, front=marble)
        for (z0, z1, k) in ((0.0, 0.28, 0.86), (z - 0.6, z - 0.42, 1.0), (z - 0.42, z - 0.22, 0.86)):
            vb.box(a, b, ytw - 0.08, ytw, z0, z1, marble_s * k, front=marble * k)
        for xx in np.arange(a + 0.3, b - 0.3, 1.5):
            vb.box(xx, xx + 1.0, ytw - 0.04, ytw, 0.6, z - 0.8, marble_d * 0.92)
        vp.box(x0, x1, PD0, PD1, z - 0.06, z, marble * 0.95, top=marble, front=marble)
        for xx in np.arange(x0, x1 - 0.05, 1.0):
            vp.box(xx, xx + 0.03, PD0, PD1, z - 0.004, z + 0.002, marble_d)
        vp.box(x0, x1, PD0 - 0.04, PD1, z - T, z - 0.06, marble_s * 0.9, front=marble_s)
        vp.box(x0, x1, PD0 - 0.07, PD0 - 0.03, z - 0.2, z - 0.12, gold)
        for xx in np.arange(x0 + 0.5, x1 - 0.3, 1.0):
            vp.box(xx - 0.09, xx + 0.09, PD0 - 0.34, PD0 - 0.04, z - T - 0.05, z - T + 0.17, marble_s, front=marble)
        # 靠里那端的铜鼎（人后面）
        bz = C("#6A5034")
        dx = (x0 + 0.9) if x0 > 0 else (x1 - 0.9)
        vb.box(dx - 0.45, dx + 0.45, 1.6, 2.5, z, z + 0.15, bz * 0.8)
        vb.box(dx - 0.4, dx + 0.4, 1.65, 2.45, z + 0.15, z + 0.9, bz, front=bz * 1.15)
        vb.box(dx - 0.48, dx + 0.48, 1.58, 2.52, z + 0.9, z + 1.0, bz * 1.2)
        for q in (-0.3, 0.3):
            vb.box(dx + q - 0.06, dx + q + 0.06, 1.9, 2.2, z + 1.0, z + 1.3, bz * 1.1)
        vg.box(dx - 0.25, dx + 0.25, 1.6, 1.62, z + 0.4, z + 0.6, C("#FF8A40") * 0.6)
        lights.append(_pt("ding%.1f" % dx, (dx, 0.9, z + 1.4), K.C("#FF9A50"), 25.0, radius=0.3))
    # ---------------------------------------------------------------- 门前一对鎏金铜缸（门海，地面，人后面）
    if pod:
        for sx in (-1, 1):
            x = sx * 1.8
            bz, bz2, gd = C("#7A5A30"), C("#9A7440"), C("#D8A848")
            vb.box(x - 0.5, x + 0.5, 0.85, 1.85, 0.0, 0.22, marble_d, top=marble)                         # 石座
            for (z0, z1, r) in ((0.22, 0.4, 0.36), (0.4, 0.62, 0.46), (0.62, 1.0, 0.52), (1.0, 1.25, 0.48), (1.25, 1.38, 0.5)):
                vb.box(x - r, x + r, 1.35 - r, 1.35 + r, z0, z1, bz, front=(gd if z1 >= 1.3 else bz2))   # 缸身（鼓腹）
            vb.box(x - 0.52, x + 0.52, 0.83, 0.86, 0.66, 0.74, gd)                                           # 腰上一道金箍
            for dx in (-0.56, 0.56):                                                                         # 兽面铺首衔环
                vb.box(x + dx - 0.06, x + dx + 0.06, 1.25, 1.45, 0.78, 1.02, gd)
            vb.box(x - 0.12, x + 0.12, 0.8, 0.83, 0.8, 0.98, gd * 0.9)
    return lights


BUILDERS = {"rooftop": map_rooftop, "dock": map_dock, "tower": map_tower, "bridge": map_bridge, "bamboo": map_bamboo,
            "dojo": map_dojo, "arena4": map_arena4, "temple4": map_temple4, "harbor4": map_harbor4, "crown6": map_crown6}


def build(stage, coll, rng, P, mats):
    """建这张图的专门平台 + 结构；没有专门外形返回 None。"""
    fn = BUILDERS.get(stage.get("map", ""))
    if fn is None or os.environ.get("FIGHT_PLAIN_PLATS"):
        return None
    plats = [tuple(p) for p in stage.get("platforms", [])]
    ctx = dict(vp=VoxB(), vb=VoxB(), vg=VoxB(), rng=rng, P=P, plats=plats, coll=coll, mats=mats,
               hw=stage.get("width", 32.0) / 2.0, H=stage.get("height", 16.0))
    lights = fn(ctx) or []
    night = bool(P.get("rain") or P.get("moon") or P.get("lanterns"))
    palace_rain = P.get("palace_rain", False)
    body = K.mat_px("M_mbody", texel=0.06, var=0.07, near=4.0, far=40.0, amount=0.25,
                    rough=0.32 if palace_rain else 0.6, spec=0.46 if palace_rain else 0.3,
                    metal=0.06 if palace_rain else 0.05, wet_rough=0.07 if palace_rain else 0.05,
                    dim=P.get("body_dim", 0.8 if night else 0.88), sat=P.get("body_sat", 0.92), dim_near=P.get("body_near", 1.5), dim_far=P.get("body_far", 8.0),
                    wet=P.get("wet", 0.0) * 0.4, wet_scale=0.5, wet_dark=P.get("wet_dark", 0.7))       # 第八轮：预设可压结构的饱和 / 亮度
    obs = []
    if len(ctx["vp"]):
        obs.append(ctx["vp"].build("mplat", [mats["top"]], coll))
    if len(ctx["vb"]):
        obs.append(ctx["vb"].build("mbody", [body], coll))
    if len(ctx["vg"]):
        obs.append(ctx["vg"].build("mglow", [K.mat_glow("M_mglow", P.get("glow_e", 3.2 if night else 2.0))], coll, shadow=False))
    lights = [L for L in lights if L is not None and getattr(L, "data", None) is not None and L.data.energy > 0] + \
        [L for L in lights if L is not None and getattr(L, "data", None) is not None and L.data.energy <= 0]
    return dict(lights=lights, objs=obs)

