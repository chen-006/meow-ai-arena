# -*- coding: utf-8 -*-
"""主题场地"屋顶"（第三轮·场景 11-30 重写，照概念图 rooftop_1 / 2 / 3）。
构图层次：前景 = 湿漉漉的钢板 / 水泥楼顶（水洼倒影）+ 台前女儿墙（排水格栅、一排小暖灯、管道）；
中景 = 后面一道栏杆，两端楼梯间（门灯）+ 钢架水塔、粗管道弯头、空调外机；平台 = 钢板浮台（铆钉、桁架、下沿暖灯条）；
远景 = 一层层体素楼群（零星暖窗 / 青窗，往蓝雾里淡下去）+ 天边紫光；天气 = 雨丝。
远处城市的灯都压得很暗（第二轮的问题：城市灯和霓虹牌比人还亮）。
预设：rain（rooftop_1 雨夜）、dusk（rooftop_2 黄昏，码头：远处海面和吊机）、sunny（rooftop_3 晴天云上，高塔）、moon（月夜，港口：吊机、海面、月亮）。"""
import math
import random

import bpy
import numpy as np

import stage_kit as K
import stage_maps as SM
from stage_kit import C, VoxB, jitter
from geom import MeshBuilder

PRESETS = {
    "rain": dict(      # 第四轮重调：天边紫光更亮、远处城市往浅蓝雾里淡（近暗远亮）、暖窗成排、湿地面整片反光
        sky=("#5E66A6", "#2E3A74", "#0C1230"), fog="#38467A", amb=("#5468A0", 0.5), city_fog="#4E5C98",
        sun=((0.78, 0.86, 1.0), 3.0, 300.0, 50.0), rim=((0.85, 0.65, 1.0), 2.6, 120.0, 26.0),
        floor=["#59606E", "#545B69", "#5E6573"], wet=1.0, parapet="#3E4658", rail="#3A4252", prop="#525A6C", prop2="#646C7E",
        city=["#0C1226", "#10172E", "#141C36"], win=["#FFB85A", "#FFC878", "#FFD49A", "#FFB85A", "#5CE0FF", "#7AE8FF"], win_p=0.12,
        win_glow=1.25, city_rows=[(34, 52, 30, (-30, -2)), (60, 100, 60, (-30, 5)), (110, 180, 70, (-30, 15)), (200, 300, 80, (-20, 26))], lamp="#FFB45A", plat="steel", rain=True, horizon_glow="#8A6AD8", industry=True, neon=True, fstop=0.6,
        plat_light=260.0, floor_rough=0.2, wet_dark=0.45, cloud="#3A4280", glints=["#3CE4FF", "#FFB45A"], glint_e=80.0,
        comp=dict(glare=0.7, thr=0.8, size=7, gain=(1.0, 1.0, 1.06), lift=(0.99, 1.0, 1.04), vignette=0.3, sat=0.95, contrast=8.0),
        barrier=dict(col="#FF4FB8", pattern="grid")),
    "dusk": dict(
        sky=("#FFC08A", "#F098A0", "#7A64A8"), fog="#E8A898", amb=("#E8B4A4", 0.62), city_fog="#F0B0A0",
        sun=((1.0, 0.74, 0.5), 4.4, 150.0, 14.0), rim=((1.0, 0.62, 0.42), 3.2, 120.0, 12.0),
        floor=["#9E8476", "#A88E80", "#94786C"], wet=0.0, parapet="#8E4A3A", rail="#4A3A3E", prop="#8A6A5E", prop2="#9A7A6A",
        city=["#6E4444", "#7E4E4A", "#8C5A52", "#9A685C"], win=["#FFD08A", "#FFC070", "#FFE0A8"], win_p=0.08, win_glow=1.3,
        win_rows=True, roofs=True, city_mist=True, big_clouds=True, shafts=((1.0, 0.78, 0.52), 0.22, -1),
        city_rows=[(30, 48, 30, (-24, -2)), (58, 96, 46, (-18, 6)), (110, 170, 50, (-10, 14))],
        lamp="#FFC070", plat="concrete", harbor=True, sea="#D8968E", horizon_glow="#FFC89A", sun_disc=True,
        comp=dict(glare=0.65, thr=0.85, gain=(1.05, 0.99, 0.95), lift=(1.0, 0.98, 1.0), vignette=0.25, sat=1.06, contrast=5.0),
        barrier=dict(col="#36E0FF", pattern="grid")),
    "sunny": dict(
        sky=("#D2E6F6", "#78B0E6", "#2468C4"), fog="#B4CEEA", amb=("#B8D0EC", 0.6), city_fog="#C4DAF0",   # 第七轮：压白（人更突出）
        sun=((1.0, 0.95, 0.86), 4.0, 300.0, 52.0), rim=((0.9, 0.95, 1.0), 1.6, 60.0, 30.0),
        floor=["#9AA2AC", "#929AA4", "#A2AAB4"], wet=0.0, parapet="#7E8894", rail="#6A7A8A", prop="#8E98A4", prop2="#A2AAB4",
        city=["#4676AC", "#5684BA", "#3A6AA2", "#6690C0"], cloud_emis=0.08, win=["#D8EEFF", "#B8DCFA", "#A4CCF2"], win_p=0.0, win_glow=0.42,
        glass=True, planters=True, shafts=((1.0, 0.98, 0.92), 0.16, 1),
        city_rows=[(30, 60, 8, (-8, 26)), (80, 140, 18, (0, 52)), (160, 260, 22, (10, 78))],
        lamp="#BFEFFF", plat="concrete", clouds_below=True, horizon_glow=None,
        comp=dict(glare=0.35, thr=0.95, gain=(0.98, 0.98, 1.0), lift=(0.98, 0.99, 1.02), vignette=0.24, sat=1.12, contrast=14.0),
        barrier=dict(col="#FF6A3A", pattern="grid")),
    "moon": dict(
        sky=("#3E5A86", "#1E3058", "#0A1228"), fog="#2C4064", amb=("#4A6290", 0.5), city_fog="#344A72",
        sun=((0.7, 0.8, 1.0), 1.9, 300.0, 48.0), rim=((0.66, 0.82, 1.0), 2.6, 110.0, 26.0),
        floor=["#565C6A", "#50566A", "#5A6070"], wet=0.8, floor_rough=0.2, parapet="#4A4650", rail="#2E3442", prop="#4E5262", prop2="#5E6272",
        city=["#1E2A40", "#26304A", "#2E3852"], win=["#FFC070", "#FFD49A", "#FFB45A"], win_p=0.09, win_glow=1.5, win_rows=True,
        lamp="#FFC070", plat="steel", harbor=True, sea="#1E3052", moon=True, moon_pos=(-20.0, 330.0, 40.0, 13.0), harbor_rows=[(26, 40, 16, (-30, -6)), (120, 170, 40, (-26, 10))], moon_path=True,
        string_lights=True, harbor_lights=True, horizon_glow="#4A62A0", glints=["#FFB45A", "#3CE4FF", "#FFB45A"], glint_e=70.0,
        plat_light=55.0, city_mist=True, plat_wet=0.12, wet_dark=0.5,
        comp=dict(glare=0.85, thr=0.7, gain=(1.0, 1.0, 1.03), lift=(0.99, 1.0, 1.03), vignette=0.3, sat=1.08, contrast=6.0),
        barrier=dict(col="#FFB43A", pattern="grid")),
}


def build_floor(coll, rng, hw, P):
    vb, vg = VoxB(), VoxB()
    pal = [C(c) for c in P["floor"]]
    X0, X1 = -hw - 30, hw + 30
    for y in np.arange(-2.4, 6.0, 2.0):
        for x in np.arange(X0, X1, 2.0):
            c = jitter(rng.choice(pal), rng, 0.05)
            vb.box(x + 0.02, x + 1.98, y + 0.02, min(y + 1.98, 5.98), -0.1, 0.0, c * 0.8, top=c)
            for (cx, cy) in ((x + 0.12, y + 0.12), (x + 1.88, y + 0.12), (x + 0.12, y + 1.88), (x + 1.88, y + 1.88)):
                if cy < 5.9 and not P.get("street") and not P.get("quay"):
                    vb.box(cx - 0.03, cx + 0.03, cy - 0.03, cy + 0.03, 0.0, 0.012, c * 1.25)          # 铆钉
    vb.box(X0, X1, -2.4, 6.0, -0.3, -0.09, C("#14161C"))
    if P.get("street"):          # 第七轮：屋顶图的地面是街道——虚线 + 路沿
        for x in np.arange(X0, X1, 3.0):
            vb.box(x, x + 1.6, -1.55, -1.4, 0.0, 0.006, C("#C8B060"))
        vb.box(X0, X1, 0.66, 0.8, 0.0, 0.1, C("#6A707C"), top=C("#7A808C"))
    # 地上的排水格栅（台前一条）
    for x in np.arange(X0, X1, 0.2):
        vb.box(x, x + 0.1, -2.35, -1.75, -0.02, 0.004, C("#22262E"))
    # 台前女儿墙
    pc = C(P["parapet"])
    vb.box(X0, X1, -2.75, -2.4, -2.2, 0.05, pc * 0.8, top=pc * 1.05, front=pc)
    vb.box(X0, X1, -2.8, -2.75, 0.0, 0.08, pc * 1.2)
    for x in np.arange(X0 + 1.0, X1, 4.0):
        vb.box(x - 0.12, x + 0.12, -2.86, -2.75, -2.2, 0.05, pc * 1.15)                              # 竖肋
        vb.box(x + 1.6, x + 2.4, -2.82, -2.75, -0.95, -0.65, C("#2A2E36"))                          # 小灯
        vg.box(x + 1.68, x + 2.32, -2.86, -2.8, -0.9, -0.7, C(P["lamp"]))
        for zz in np.arange(-1.9, -1.2, 0.12):                                                       # 排风格栅
            vb.box(x + 0.4, x + 1.2, -2.82, -2.75, zz, zz + 0.05, C("#262A32"))
    vb.box(X0, X1, -3.05, -2.85, -1.55, -1.35, C("#5A6070"), front=C("#6A7080"))                     # 管道
    for x in np.arange(X0 + 2.0, X1, 4.0):
        vb.box(x - 0.08, x + 0.08, -3.08, -2.75, -1.62, -1.28, C("#3A3E48"))
    m = K.mat_px("M_rfloor", texel=0.06, var=0.06, near=6.0, far=40.0, amount=0.3, rough=P.get("floor_rough", 0.28), spec=0.5, metal=0.2,
                 wet=P["wet"], wet_scale=0.22, wet_rough=0.03, wet_thr=0.55 if P.get("wet_dark") else 0.62, dim=0.9, dim_near=3, dim_far=8,
                 wet_stretch=3.0 if P.get("wet_dark") else 1.0, wet_dark=P.get("wet_dark", 0.7))
    return [vb.build("rfloor", [m], coll), vg.build("rlamps", [K.mat_glow("M_rlamp", 3.0 if P.get("wet_dark") else 5.0)], coll, shadow=False)]


def ac_unit(vb, x, y, z, rng, P, s=1.0):
    c = C(P["prop2"])
    vb.box(x - 0.6 * s, x + 0.6 * s, y - 0.4 * s, y + 0.4 * s, z, z + 0.9 * s, c * 0.85, top=c, front=c)
    cx, cz = x, z + 0.45 * s
    for i in range(-3, 4):                                         # 风扇格（体素圆）
        for j in range(-3, 4):
            if i * i + j * j <= 10:
                cc = C("#1E2228") if (i * i + j * j) > 2 else C("#3A3E46")
                vb.box(cx + i * 0.1 * s - 0.045 * s, cx + i * 0.1 * s + 0.045 * s, y - 0.43 * s, y - 0.4 * s, cz + j * 0.1 * s - 0.045 * s,
                       cz + j * 0.1 * s + 0.045 * s, cc)


def water_tower(vb, vg, x, y, z, rng, P, s=1.0):
    st, tk = C("#2A2E38"), C(P["prop"])
    h = 3.0 * s
    for dx in (-1.0, 1.0):
        for dy in (-1.0, 1.0):
            vb.box(x + dx * s - 0.08, x + dx * s + 0.08, y + dy * s - 0.08, y + dy * s + 0.08, z, z + h, st)
    for zz in np.arange(z + 0.8, z + h, 1.0):
        vb.box(x - 1.05 * s, x + 1.05 * s, y - 1.05 * s, y - 0.95 * s, zz, zz + 0.08, st)
    for q in range(8):                                             # X 撑
        t = (q + 0.5) / 8
        for zq in (z + h * t, z + h * (1 - t)):
            xx = x - s + 2 * s * t
            vb.box(xx - 0.13 * s, xx + 0.13 * s, y - 1.04 * s, y - 0.98 * s, zq - 0.05, zq + 0.05, st)
    # 罐身（八边形近似：三层方块）
    zt = z + h
    for (r, a, b) in ((1.3, 0.0, 2.6), (1.15, -0.15, 2.75), (0.9, 2.6, 3.1), (0.5, 3.1, 3.4)):
        vb.box(x - r * s, x + r * s, y - r * s * 0.95, y + r * s * 0.95, zt + a * s, zt + b * s, tk * 0.85, front=tk)
    for zz in (0.6, 1.4, 2.2):
        vb.box(x - 1.33 * s, x + 1.33 * s, y - 1.27 * s, y + 1.27 * s, zt + zz * s, zt + zz * s + 0.1, st)
    for zz in np.arange(z, zt + 2.6 * s, 0.35):                    # 梯子
        vb.box(x + 1.35 * s, x + 1.65 * s, y - 1.3 * s, y - 1.25 * s, zz, zz + 0.04, st)
    for xx in (1.35, 1.65):
        vb.box(x + xx * s - 0.03, x + xx * s + 0.03, y - 1.3 * s, y - 1.25 * s, z, zt + 2.6 * s, st)


def _pipe(vb, x0, x1, y0, y1, z0, z1, c, axis):
    """第五轮：方体素"圆管"——两个十字交叠的方块（侧看成八角），axis 是管子的走向 'x' / 'z'。"""
    cx, cy, cz = (x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2
    if axis == "z":
        rx, ry = (x1 - x0) / 2, (y1 - y0) / 2
        vb.box(cx - rx, cx + rx, cy - ry * 0.62, cy + ry * 0.62, z0, z1, c * 0.85, front=c, top=c * 1.1)
        vb.box(cx - rx * 0.62, cx + rx * 0.62, cy - ry, cy + ry, z0, z1, c * 0.85, front=c * 1.12, top=c * 1.1)
    else:
        ry, rz = (y1 - y0) / 2, (z1 - z0) / 2
        vb.box(x0, x1, cy - ry * 0.62, cy + ry * 0.62, cz - rz, cz + rz, c * 0.85, front=c, top=c * 1.15)
        vb.box(x0, x1, cy - ry, cy + ry, cz - rz * 0.62, cz + rz * 0.62, c * 0.85, front=c * 1.12, top=c * 1.15)


def stair_room(vb, vg, x, y, rng, P, lights, coll, sg):
    """第五轮：照 rooftop_1 左端放大——楼梯间更高更宽、往场内伸进 2.5 米，顶上大水塔，正面亮窗 + 青色指示灯 + 外挂铁梯。"""
    w, d, h = 7.0, 4.0, 5.4
    c = C(P["prop"]) * 1.08
    vb.box(x - w / 2, x + w / 2, y, y + d, 0, h, c * 0.8, top=c * 1.05, front=c)
    vb.box(x - w / 2 - 0.2, x + w / 2 + 0.2, y - 0.2, y + d + 0.2, h, h + 0.35, c * 1.15)
    for zz in np.arange(0.9, h, 1.1):                                 # 墙面板缝
        vb.box(x - w / 2, x + w / 2, y - 0.02, y, zz, zz + 0.04, c * 0.68)
    for xx in np.arange(x - w / 2 + 1.0, x + w / 2, 1.75):            # 竖向墙板缝
        vb.box(xx - 0.02, xx + 0.02, y - 0.02, y, 0, h, c * 0.72)
    dx = x - sg * 1.6                                                  # 门开在朝场内那一侧
    vb.box(dx - 0.7, dx + 0.7, y - 0.05, y, 0, 2.4, C("#262C38"))
    vb.box(dx - 0.8, dx + 0.8, y - 0.1, y - 0.05, 2.4, 2.55, c * 1.2)
    vb.box(dx + 0.35, dx + 0.45, y - 0.09, y - 0.05, 1.1, 1.25, C("#B8C0C8"))
    vb.box(dx - 0.35, dx + 0.35, y - 0.35, y, 2.7, 2.85, C("#2A2E36"))   # 门灯
    vg.box(dx - 0.26, dx + 0.26, y - 0.37, y - 0.33, 2.58, 2.72, C(P["lamp"]))
    lights.append(K.add_point("door%d" % sg, (dx, y - 0.8, 2.5), K.C(P["lamp"]), 110.0, radius=0.15, coll=coll))
    # 高处一扇亮窗（暖）+ 门边一盏青色指示灯（地面上的青色倒影从这里来）
    wx = x + sg * 1.4
    vb.box(wx - 0.9, wx + 0.9, y - 0.06, y, 3.3, 4.4, C("#1E222A"))
    vg.box(wx - 0.8, wx + 0.8, y - 0.08, y - 0.04, 3.4, 4.3, C("#FFC27A") * 0.75)
    for xx in (wx - 0.27, wx + 0.27):
        vb.box(xx - 0.03, xx + 0.03, y - 0.1, y - 0.06, 3.4, 4.3, C("#1E222A"))
    vg.box(dx + sg * 1.1 - 0.35, dx + sg * 1.1 + 0.35, y - 0.08, y - 0.03, 1.7, 1.85, C("#3CE4FF"))
    lights.append(K.add_point("doorc%d" % sg, (dx + sg * 1.1, y - 0.5, 1.2), K.C("#3CE4FF"), 70.0, radius=0.1, coll=coll))
    vb.box(x + sg * 2.6 - 0.5, x + sg * 2.6 + 0.5, y - 0.03, y, 1.4, 2.3, C("#2A3038"))     # 百叶窗
    for zz in np.arange(1.5, 2.3, 0.15):
        vb.box(x + sg * 2.6 - 0.48, x + sg * 2.6 + 0.48, y - 0.06, y - 0.03, zz, zz + 0.05, C("#4A5260"))
    # 墙上的竖管 + 外挂铁梯（通到顶上水塔）
    _pipe(vb, x - sg * 3.2 - 0.14, x - sg * 3.2 + 0.14, y - 0.34, y - 0.06, 0, h + 0.3, C("#5E6676"), "z")
    lx = x - sg * 0.2
    for xx in (lx - 0.3, lx + 0.3):
        vb.box(xx - 0.035, xx + 0.035, y - 0.3, y - 0.24, 0.0, h + 1.2, C("#2A2E38"))
    for zz in np.arange(0.3, h + 1.2, 0.32):
        vb.box(lx - 0.3, lx + 0.3, y - 0.3, y - 0.25, zz, zz + 0.04, C("#2A2E38"))
    for zz in np.arange(2.2, h + 1.2, 0.7):                              # 护笼
        vb.box(lx - 0.42, lx + 0.42, y - 0.75, y - 0.7, zz, zz + 0.05, C("#2A2E38"))
    # 门口两台空调外机（叠放）
    for q in range(2):
        ac_unit(vb, x - sg * (w / 2 - 1.0) + sg * q * 1.35, y - 0.9, 0.0, rng, P)
    ac_unit(vb, x - sg * (w / 2 - 1.0) + sg * 0.65, y - 0.9, 0.9, rng, P)
    water_tower(vb, vg, x + sg * 1.2, y + 2.0, h + 0.35, rng, P, s=1.3)


def big_pipes(vb, vg, x, y, rng, P, sg, lights, coll):
    """第五轮：照 rooftop_1 右端放大——两根粗竖管从地面升起、高处弯头往外拐，后面一栋带格栅的设备房，前面一堆空调外机。"""
    pc = C(P["prop2"]) * 1.05
    r = 0.62
    # 背后设备房（把右端撑成一个大体块）
    bc = C(P["prop"]) * 0.95
    bx0, bx1 = x + sg * 1.5, x + sg * 11.0
    vb.box(min(bx0, bx1), max(bx0, bx1), y + 1.8, y + 6.5, 0, 6.8, bc * 0.8, top=bc * 1.05, front=bc)
    for zz in np.arange(1.0, 6.6, 1.2):
        vb.box(min(bx0, bx1), max(bx0, bx1), y + 1.78, y + 1.8, zz, zz + 0.04, bc * 0.68)
    for q in range(3):                                                 # 大排风格栅
        gx = x + sg * (3.0 + q * 2.6)
        vb.box(gx - 0.9, gx + 0.9, y + 1.74, y + 1.8, 3.6, 5.4, C("#20242C"))
        for zz in np.arange(3.7, 5.4, 0.16):
            vb.box(gx - 0.86, gx + 0.86, y + 1.7, y + 1.74, zz, zz + 0.06, C("#3C4452"))
    gx = x + sg * 4.3                                                  # 设备房一扇青色亮窗
    vb.box(gx - 0.7, gx + 0.7, y + 1.74, y + 1.8, 1.6, 2.4, C("#1E222A"))
    vg.box(gx - 0.62, gx + 0.62, y + 1.72, y + 1.75, 1.68, 2.32, C("#46D8FF") * 0.8)
    lights.append(K.add_point("pipec%d" % sg, (gx, y + 1.2, 1.4), K.C("#46D8FF"), 80.0, radius=0.12, coll=coll))
    # 两根粗竖管 → 弯头 → 横管往外
    for k, (yy, hz) in enumerate(((y + 0.3, 5.2), (y + 1.25, 6.4))):
        xx = x - sg * 0.6 * k
        _pipe(vb, xx - r, xx + r, yy - r, yy + r, 0, hz, pc, "z")
        for fz in (0.9, 3.2):                                          # 法兰
            vb.box(xx - r - 0.1, xx + r + 0.1, yy - r - 0.1, yy + r + 0.1, fz, fz + 0.22, pc * 1.15)
        _pipe(vb, min(xx - r, xx + sg * 14), max(xx + r, xx + sg * 14), yy - r, yy + r, hz, hz + 2 * r, pc, "x")
        vb.box(xx - r - 0.12, xx + r + 0.12, yy - r - 0.12, yy + r + 0.12, hz - 0.15, hz + 2 * r + 0.15, pc * 1.12)  # 弯头箍
        for q in np.arange(2.0, 14, 2.2):                              # 管架
            px = xx + sg * q
            vb.box(px - 0.14, px + 0.14, yy - r - 0.12, yy + r + 0.12, hz - 0.12, hz + 2 * r + 0.12, pc * 1.12)
            vb.box(px - 0.08, px + 0.08, yy - 0.08, yy + 0.08, 0, hz, C("#2A2E38"))
    # 一根贴地的横管往场内伸（栏杆前）
    _pipe(vb, min(x, x - sg * 7), max(x, x - sg * 7), y + 0.75, y + 1.25, 0.12, 0.62, pc * 0.95, "x")
    for q in np.arange(1.0, 7, 2.0):
        px = x - sg * q
        vb.box(px - 0.1, px + 0.1, y + 0.7, y + 1.3, 0.0, 0.7, C("#2A2E38"))
    # 空调外机：2 × 2 叠放 + 地上一台
    for q in range(2):
        for zq in range(2):
            ac_unit(vb, x + sg * (1.8 + q * 1.35), y - 1.0, zq * 0.92, rng, P)
    ac_unit(vb, x - sg * 1.6, y - 1.2, 0.0, rng, P, s=0.9)


def floor_glints(vg, coll, hw, P, rng):
    """第五轮：照 rooftop_1 地面上的青 / 暖倒影——后排贴地的一排小灯（青、暖相间），每盏配一盏低处点光，湿地面上拖出彩色光斑。"""
    cols = P.get("glints")
    if not cols:
        return []
    out = []
    xs = np.arange(-hw + 1.5, hw - 1.0, 4.6)
    for k, x in enumerate(xs):
        x += rng.uniform(-0.6, 0.6)
        c = cols[k % len(cols)]
        yy = 3.55 + rng.uniform(-0.15, 0.15)
        vg.box(x - 0.32, x + 0.32, yy - 0.05, yy + 0.05, 0.12, 0.22, C(c))
        out.append(K.add_point("glint%d" % k, (x, yy - 1.0, 0.3), K.C(c), P.get("glint_e", 110.0), radius=0.08, coll=coll))
    return out


def build_roof(coll, rng, hw, P):
    vb, vg = VoxB(), VoxB()
    lights = []
    # 后栏杆（y 5.6）
    rc = C(P["rail"])
    X0, X1 = -hw - 30, hw + 30
    for x in np.arange(X0, X1, 2.0):
        vb.box(x - 0.05, x + 0.05, 5.55, 5.65, 0, 1.2, rc)
    for zz in (0.45, 0.85):
        vb.box(X0, X1, 5.57, 5.63, zz - 0.025, zz + 0.025, rc)
    vb.box(X0, X1, 5.52, 5.68, 1.18, 1.26, rc * 1.2)
    vb.box(X0, X1, 5.7, 6.2, -0.1, 0.25, C(P["parapet"]) * 0.8)
    # 两端：楼梯间 + 水塔，粗管道
    stair_room(vb, vg, -hw - 1.0, 2.2, rng, P, lights, coll, -1)
    big_pipes(vb, vg, hw - 0.6, 2.0, rng, P, 1, lights, coll)
    lights += floor_glints(vg, coll, hw, P, rng)
    if P.get("ends_only"):       # 第七轮·高塔：正中是塔身，不放零星杂物和邻楼水塔
        m = K.mat_px("M_rprops", texel=0.06, var=0.07, near=4.0, far=40.0, amount=0.3, rough=0.55, spec=0.35, metal=0.15, dim=0.72, sat=0.9,
                     dim_near=2.5, dim_far=10, wet=P["wet"] * 0.5, wet_scale=0.5, wet_dark=P.get("wet_dark", 0.7))
        obs = [vb.build("rprops", [m], coll)]
        if len(vg):
            obs.append(vg.build("rprops_glow", [K.mat_glow("M_rpglow", 5.0)], coll, shadow=False))
        return obs, lights
    # 中间零星：空调外机、通风口、天线（都在栏杆前后低处）
    for x in np.arange(-hw + 3, hw - 2, rng.uniform(5, 7)):
        x += rng.uniform(-1, 1)
        r = rng.random()
        if r < 0.45:
            for q in range(rng.randint(1, 3)):
                ac_unit(vb, x + q * 1.3, 4.6, 0.0, rng, P, s=0.9)
        elif r < 0.75:
            c = C(P["prop"])
            vb.box(x - 0.4, x + 0.4, 4.4, 5.2, 0, 0.9, c * 0.85, top=c)
            vb.box(x - 0.55, x + 0.55, 4.25, 5.35, 0.9, 1.05, c * 1.1)
        else:
            vb.box(x - 0.05, x + 0.05, 5.0, 5.1, 0, rng.uniform(3, 5), C("#3A3E48"))
    if P.get("industry"):
        build_roof_clutter(vb, vg, rng, hw, P)
    # 栏杆外，邻楼的楼顶（低一点）
    for x in np.arange(-hw - 30, hw + 30, rng.uniform(8, 12)):
        x += rng.uniform(-2, 2)
        h = rng.uniform(-4, 1)
        c = jitter(C(P["prop"]) * 0.7, rng, 0.08)
        vb.box(x - 4, x + 4, 9, 16, -20, h, c, top=c * 1.1)
        if rng.random() < 0.6:
            water_tower(vb, vg, x + rng.uniform(-2, 2), 12.5, h, rng, P, s=0.8)
    m = K.mat_px("M_rprops", texel=0.06, var=0.07, near=4.0, far=40.0, amount=0.3, rough=0.55, spec=0.35, metal=0.15, dim=0.72, sat=0.9,
                 dim_near=2.5, dim_far=10, wet=P["wet"] * 0.5, wet_scale=0.5, wet_dark=P.get("wet_dark", 0.7))
    obs = [vb.build("rprops", [m], coll)]
    if len(vg):
        obs.append(vg.build("rprops_glow", [K.mat_glow("M_rpglow", 5.0)], coll, shadow=False))
    return obs, lights


def build_city(coll, rng, hw, P):
    vb, vw = VoxB(), VoxB()
    pal = [C(c) for c in P["city"]]
    wins = [C(c) for c in P["win"]]
    rows = P.get("city_rows") or [(34, 52, 34, (-30, -1)), (60, 100, 70, (-30, 12)), (110, 180, 90, (-30, 30)), (200, 300, 90, (-20, 46))]
    if P.get("clouds_below"):
        rows = [(30, 60, 14, (-30, 24)), (80, 140, 26, (-30, 46)), (160, 260, 30, (-20, 70))]
    if P.get("harbor"):
        rows = P.get("harbor_rows") or [(22, 40, 30, (-26, 6)), (50, 80, 40, (-30, 14))]
    for (y0, y1, n, (h0, h1)) in rows:
        span = hw + y0 * 1.1
        for _ in range(int(n * hw / 16)):
            x = rng.uniform(-span, span)
            y = rng.uniform(y0, y1)
            w, d = rng.uniform(4, 11), rng.uniform(4, 9)
            h = rng.uniform(h0, h1)
            c = jitter(rng.choice(pal), rng, 0.08)
            if P.get("glass") and rng.random() < 0.22:          # 12-01：晴天云上几栋特别高的塔楼（冒出云海）
                h += rng.uniform(25, 55)
                w *= 0.8
            vb.box(x - w / 2, x + w / 2, y, y + d, -40, h, c * 0.9, top=c * 1.15, front=c)
            if P.get("roofs") and y < 100:                       # 12-01 黄昏：老城区坡屋顶 + 烟囱（照 rooftop_2）
                rc = C("#4A2C2E") * rng.uniform(0.85, 1.15)
                for q in range(4):
                    ww = w * (1 - q * 0.24) / 2
                    vb.box(x - ww, x + ww, y + 0.3, y + d - 0.3, h + q * 0.55, h + (q + 1) * 0.55, rc * (1 + 0.08 * q), top=rc * 1.3)
                if rng.random() < 0.6:
                    cx_ = x + rng.uniform(-w / 3, w / 3)
                    vb.box(cx_ - 0.5, cx_ + 0.5, y + 1, y + 2, h, h + 3.2, C("#7A4436"), top=C("#5A3028"))
            if P.get("glass") and rng.random() < 0.5:            # 塔尖 / 天线
                vb.box(x - 0.4, x + 0.4, y + d / 2 - 0.4, y + d / 2 + 0.4, h, h + rng.uniform(4, 9), c * 1.1)
            # 顶上的小体块（机房、水箱、天线）
            if rng.random() < 0.7 and not (P.get("roofs") and y < 100):
                ww = w * rng.uniform(0.2, 0.45)
                xx = x + rng.uniform(-w / 4, w / 4)
                vb.box(xx - ww / 2, xx + ww / 2, y + 0.5, y + d - 0.5, h, h + rng.uniform(1, 3), c * 1.05)
            if rng.random() < 0.25:
                ax = x + rng.uniform(-w / 3, w / 3)
                vb.box(ax - 0.08, ax + 0.08, y + d / 2, y + d / 2 + 0.16, h, h + rng.uniform(3, 8), c * 0.8)
            # 窗：一格格，亮的只有少数（不抢人）
            if (P["win_p"] > 0 or P.get("glass")) and y < 200:
                cell = 0.8 if y < 60 else 1.3
                xs = np.arange(x - w / 2 + cell * 0.6, x + w / 2 - cell * 0.5, cell)
                zs = np.arange(max(-25, h0 - 5), h - 1.0, cell * 1.25)
                if len(xs) and len(zs):
                    X, Z = np.meshgrid(xs, zs, indexing='ij')
                    X, Z = X.ravel(), Z.ravel()
                    rs = np.random.RandomState(rng.randint(0, 1 << 30))
                    if P.get("glass"):
                        # 12-01 晴天：玻璃幕墙——竖向一列列浅色窗带（低亮度自发光，像反光），不是夜里的灯
                        on = (np.tile(np.arange(len(zs)), len(xs)) % 7 != 0) & (rs.rand(len(X)) < 0.85)
                    elif P.get("industry") or P.get("win_rows"):
                        # 第四轮：按楼层成排亮（亮的那几层大半窗都亮），比零星的点更像城市夜景
                        nz = len(zs)
                        lit_floor = rs.rand(nz) < P["win_p"] * 2.2
                        on = (lit_floor[np.tile(np.arange(nz), len(xs))] & (rs.rand(len(X)) < 0.62)) | (rs.rand(len(X)) < P["win_p"] * 0.25)
                    else:
                        on = rs.rand(len(X)) < P["win_p"]
                    X, Z = X[on], Z[on]
                    if len(X):
                        cols = np.array([wins[i] for i in rs.choice(len(wins), len(X), p=None)])
                        cols[:, :3] *= (0.6 + 0.4 * rs.rand(len(X)))[:, None]
                        hc = cell * 0.26
                        vw.boxes(np.stack([X - hc, X + hc, np.full(len(X), y - 0.05), np.full(len(X), y), Z, Z + cell * 0.5], 1), cols)
    m = K.mat_px("M_city", texel=0.3, var=0.06, near=30.0, far=260.0, amount=0.95, rough=0.7, spec=0.2, dim=0.7, sat=0.8, dim_near=20,
                 dim_far=80, fog_emit=0.85, fog=P.get("city_fog"))
    obs = [vb.build("city", [m], coll, shadow=False)]
    if len(vw):
        obs.append(vw.build("cwin", [K.mat_glow("M_cwin", P["win_glow"], near=18.0, far=200.0, amount=0.85, fog=P.get("city_fog"))], coll,
                            shadow=False))
    # 红色航标灯
    if P["win_p"] > 0:
        vr = VoxB()
        for _ in range(int((6 if P.get('industry') else 14) * hw / 16)):
            x, y, z = rng.uniform(-hw - 60, hw + 60), rng.uniform(40, 120), rng.uniform(15, 40)
            vr.box(x - 0.3, x + 0.3, y, y + 0.3, z, z + 0.6, C("#FF3A2A"))
        vr.build("beacons", [K.mat_glow("M_beacon", 3.0, near=30, far=200, amount=0.6)], coll, shadow=False)
    return obs


def build_industry(coll, rng, hw, P):
    """第四轮：远处的工厂管廊剪影（照 rooftop_1 右上）：烟囱 + 储罐 + 管廊 + 塔架，零星暖灯 / 红航标，往浅蓝雾里淡。"""
    vb, vg = VoxB(), VoxB()
    cc = C(P["city"][2]) * 1.1
    for side, (xa, xb) in ((1, (hw * 0.2, hw + 90)), (-1, (-hw - 80, -hw * 0.6))):
        y = rng.uniform(118, 135)
        n = int(abs(xb - xa) / 9)
        x = xa
        for _ in range(n):
            x += rng.uniform(6, 12)
            if x > xb:
                break
            r = rng.random()
            base = rng.uniform(-6, 6)
            if r < 0.3:                                   # 烟囱（一节节收细）+ 顶上红灯
                h = rng.uniform(22, 40)
                w = rng.uniform(1.6, 2.6)
                for q in range(3):
                    z0, z1 = base + h * q / 3, base + h * (q + 1) / 3
                    ww = w * (1 - 0.12 * q)
                    vb.box(x - ww / 2, x + ww / 2, y, y + ww, -30 if q == 0 else z0, z1, cc)
                    vb.box(x - ww / 2 - 0.25, x + ww / 2 + 0.25, y - 0.25, y + ww + 0.25, z1 - 0.6, z1, cc * 1.15)
                vg.box(x - 0.5, x + 0.5, y - 0.6, y - 0.1, base + h + 0.2, base + h + 1.0, C("#FF4A3A"))
            elif r < 0.6:                                 # 储罐（矮胖）+ 罐顶 + 环箍
                rr = rng.uniform(4, 7)
                h = rng.uniform(8, 16)
                vb.box(x - rr, x + rr, y, y + 2 * rr, -30, base + h, cc * 0.95)
                vb.box(x - rr * 0.75, x + rr * 0.75, y + 0.5, y + rr, base + h, base + h + 1.6, cc)
                for zz in np.arange(base + 2, base + h, 3.2):
                    vb.box(x - rr - 0.05, x + rr + 0.05, y - 0.15, y, zz, zz + 0.25, cc * 1.25)
                if rng.random() < 0.6:
                    vg.box(x - 0.3, x + 0.3, y - 0.4, y - 0.1, base + h * 0.6, base + h * 0.6 + 0.5, C(P["lamp"]))
            else:                                         # 塔架 + 斜撑
                h = rng.uniform(12, 22)
                w = rng.uniform(3, 5)
                for dx in (-w / 2, w / 2):
                    vb.box(x + dx - 0.35, x + dx + 0.35, y, y + 0.7, -30, base + h, cc)
                for zz in np.arange(base, base + h, 3.0):
                    vb.box(x - w / 2, x + w / 2, y, y + 0.5, zz, zz + 0.35, cc)
                    K.vbeam(vb, (x - w / 2, y + 0.2, zz), (x + w / 2, y + 0.2, zz + 3.0), 0.25, cc)
                if rng.random() < 0.7:
                    vg.box(x - 0.35, x + 0.35, y - 0.5, y - 0.1, base + h - 1.2, base + h - 0.6, C(P["lamp"]))
            # 管廊：几根长横管连到下一个
            hz = base + rng.uniform(6, 12)
            for k in range(rng.randint(1, 3)):
                vb.box(x, x + rng.uniform(8, 14), y + 0.6, y + 1.4, hz + k * 1.3, hz + k * 1.3 + 0.7, cc * 1.05)
    m = K.mat_px("M_industry", texel=0.4, var=0.05, near=30.0, far=260.0, amount=0.95, rough=0.7, spec=0.2, dim=0.7, sat=0.8,
                 dim_near=20, dim_far=80, fog_emit=0.85, fog=P.get("city_fog"))
    obs = [vb.build("industry", [m], coll, shadow=False)]
    if len(vg):
        obs.append(vg.build("industry_lamps", [K.mat_glow("M_indlamp", 3.0, near=18.0, far=220.0, amount=0.55, fog=P.get("city_fog"))],
                            coll, shadow=False))
    return obs


def build_neon(coll, rng, hw, P):
    """第四轮：近处楼上几块竖招牌（青 / 暖 / 少量粉），小而暗，只当城市的点缀。"""
    vg, vb = VoxB(), VoxB()
    cols = ["#4CE6FF", "#4CE6FF", "#FFB45A", "#FF5AC8"]
    for _ in range(int(4 * hw / 16)):
        x, y = rng.uniform(-hw - 30, hw + 30), rng.uniform(36, 50)
        z0 = rng.uniform(-14, 2)
        h, w = rng.uniform(3, 6), rng.uniform(0.8, 1.3)
        c = C(rng.choice(cols))
        vb.box(x - w / 2 - 0.15, x + w / 2 + 0.15, y - 0.3, y, z0 - 0.15, z0 + h + 0.15, C("#0A0E18"))
        for zz in np.arange(z0 + 0.2, z0 + h - 0.3, 0.9):      # 一格格字块
            vg.box(x - w / 2 + 0.12, x + w / 2 - 0.12, y - 0.36, y - 0.3, zz, zz + 0.55, c)
    vb.build("neon_back", [K.mat_px("M_neonb", texel=0.3, near=30, far=260, amount=0.8, fog=P.get("city_fog"))], coll, shadow=False)
    return vg.build("neon", [K.mat_glow("M_neon", 1.1, near=18.0, far=200.0, amount=0.6, fog=P.get("city_fog"))], coll, shadow=False)


def build_roof_clutter(vb, vg, rng, hw, P):
    """第四轮：楼顶中景的杂物（照 rooftop_1）：栏杆前一路横管 + 管架、通风帽、天窗、电缆槽、栏杆柱头小灯。"""
    pc, dc = C(P["prop2"]), C("#2E343F")
    X0, X1 = -hw - 4, hw + 4
    for k, (yy, zz, r) in enumerate(((4.75, 0.35, 0.16), (4.95, 0.75, 0.12))):     # 两根贴着栏杆的长横管
        vb.box(X0, X1, yy - r, yy + r, zz - r, zz + r, pc * (0.9 + 0.1 * k), top=pc * 1.15, front=pc)
    for x in np.arange(X0 + 1.0, X1, 3.0):                                          # 管架
        vb.box(x - 0.06, x + 0.06, 4.55, 5.15, 0.0, 0.95, dc)
        vb.box(x - 0.08, x + 0.08, 4.5, 5.2, 0.88, 0.95, dc)
        vb.box(x - 0.2, x + 0.2, 4.6, 4.9, 0.5, 0.56, C("#B8A070") * 0.7)               # 管卡
    for x in np.arange(X0 + 1.0, X1, 2.0):                                          # 栏杆柱头小暖灯
        if rng.random() < 0.45:
            vg.box(x - 0.06, x + 0.06, 5.48, 5.54, 1.08, 1.18, C(P["lamp"]))
    for x in np.arange(-hw + 1.5, hw - 1.0, rng.uniform(3.5, 5.0)):
        x += rng.uniform(-0.8, 0.8)
        r = rng.random()
        if r < 0.3:                                                                  # 通风帽（蘑菇头）
            vb.box(x - 0.14, x + 0.14, 3.9, 4.18, 0.0, 0.7, pc * 0.9)
            vb.box(x - 0.32, x + 0.32, 3.72, 4.36, 0.7, 0.86, pc * 1.1)
            vb.box(x - 0.22, x + 0.22, 3.82, 4.26, 0.86, 0.96, pc)
        elif r < 0.5:                                                                # 天窗（斜玻璃顶，里面透暖光）
            vb.box(x - 0.9, x + 0.9, 3.4, 4.3, 0.0, 0.35, pc * 0.85, top=pc)
            for q in range(4):
                vb.box(x - 0.85, x + 0.85, 3.45 + q * 0.2, 3.65 + q * 0.2, 0.35 + q * 0.07, 0.42 + q * 0.07, C("#2A3446"))
            vg.box(x - 0.8, x + 0.8, 3.38, 3.42, 0.08, 0.28, C(P["lamp"]) * 0.6)
        elif r < 0.7:                                                                # 电缆槽 + 小电箱
            vb.box(x - 1.4, x + 1.4, 3.9, 4.2, 0.0, 0.18, dc, top=dc * 1.3)
            vb.box(x + 0.9, x + 1.5, 3.8, 4.25, 0.0, 1.0, C("#5E6878"), front=C("#6E7888"))
            vg.box(x + 1.05, x + 1.13, 3.77, 3.8, 0.78, 0.86, C("#5CFF9A"))


def platform_lights(coll, plats, P):
    """第四轮：每块浮台下沿一盏小暖灯，往地面 / 湿地上打一圈暖光（概念图里地面的暖色倒影）。"""
    out = []
    e = P.get("plat_light", 0.0)
    if e <= 0:
        return out
    for k, (x0, x1, z) in enumerate(plats):
        out.append(K.add_point("plamp%d" % k, ((x0 + x1) / 2, -0.9, z - K.PLAT_T - 0.15), K.C(P["lamp"]), e, radius=0.25))
    return out


def build_harbor(coll, rng, hw, P):
    """码头 / 港口：远处海面 + 体素吊机 + 集装箱堆。"""
    vb = VoxB()
    sea = MeshBuilder()
    sea.add([(-hw - 400, 85, -6), (hw + 400, 85, -6), (hw + 400, 600, -6), (-hw - 400, 600, -6)], [(0, 1, 2, 3)], 0)
    sea.build("sea", [K.mat_water("M_sea", P["sea"], rough=0.06, near=60, far=400, amount=0.75)], coll)
    cc = C(P["city"][0])
    for k in range(5):
        x = -hw - 30 + k * (2 * hw + 60) / 4 + rng.uniform(-6, 6)
        y = rng.uniform(70, 82)
        h = rng.uniform(26, 34)
        for dx in (-3, 3):
            K.vbeam(vb, (x + dx, y, -6), (x + dx, y, h), 0.8, cc)
        vb.box(x - 14, x + 7, y - 0.5, y + 0.5, h, h + 1.4, cc)                      # 吊臂
        vb.box(x + 2, x + 5, y - 1.2, y + 1.2, h - 2.5, h + 2.5, cc * 1.1)          # 机房
        K.vbeam(vb, (x, y, h + 1.4), (x, y, h + 8), 0.5, cc)
        K.vbeam(vb, (x, y, h + 8), (x - 12, y, h + 1.4), 0.3, cc)
    for _ in range(int(40 * hw / 16)):                                              # 集装箱
        x, y = rng.uniform(-hw - 60, hw + 60), rng.uniform(62, 80)
        c = jitter(C(rng.choice(["#8A4A3A", "#3A5A7A", "#7A6A3A", "#4A6A5A"])), rng, 0.1)
        z = -6 + 2.6 * rng.randint(0, 3)
        vb.box(x, x + 6, y, y + 2.4, z, z + 2.6, c)
    m = K.mat_px("M_harbor", texel=0.3, var=0.06, near=20.0, far=160.0, amount=0.85, rough=0.7, dim=0.85, sat=0.8, dim_near=20, dim_far=80,
                 fog_emit=0.85)
    return vb.build("harbor", [m], coll, shadow=False)


def build_quay(coll, rng, hw, P):
    """第七轮·码头 / 港口：岸边地面后沿（y = 6）是码头岸壁 + 轮胎护舷，后面就是海（近处水面 + 一条靠岸的货船）。"""
    vb, vg = VoxB(), VoxB()
    sea = MeshBuilder()
    sea.add([(-hw - 400, 6.0, -1.1), (hw + 400, 6.0, -1.1), (hw + 400, 600, -1.1), (-hw - 400, 600, -1.1)], [(0, 1, 2, 3)], 0)
    sea.build("sea_near", [K.mat_water("M_seanear", P["sea"], rough=0.05, near=8, far=200, amount=0.6)], coll)
    qc = C("#6A6A6E") * (0.8 if P.get("moon") else 1.0)
    X0, X1 = -hw - 40, hw + 40
    vb.box(X0, X1, 5.95, 6.15, -1.6, 0.02, qc * 0.8, top=qc, front=qc)
    vb.box(X0, X1, 5.9, 6.2, 0.0, 0.12, C("#C8A040") * 0.8)                             # 岸边黄线
    for x in np.arange(X0 + 1.0, X1, 3.2):
        vb.box(x - 0.35, x + 0.35, 6.15, 6.4, -1.3, -0.2, C("#1A1A1C"))                    # 轮胎护舷
    # 靠岸的货船（船身在 y 14～24，人很远的后面）
    hc = C("#5A2A28") if not P.get("moon") else C("#1E2638")
    x, L, y = hw + 14.0, 44.0, 30.0                                                  # 靠右、离岸远一点，左半边留出开阔海面
    vb.box(x - L / 2, x + L / 2, y, y + 8.0, -1.1, 2.4, hc * 0.85, top=C("#4A4A4E"), front=hc)
    vb.box(x - L / 2, x + L / 2, y - 0.05, y, 1.9, 2.4, C("#E8E8E8") * 0.6)
    vb.box(x - L / 2 + 2, x - L / 2 + 10, y + 1, y + 7, 2.4, 9.5, C("#E8E4DC") * (0.55 if P.get("moon") else 0.85))  # 船楼
    for zz in (3.6, 5.6, 7.6):
        for xx in np.arange(x - L / 2 + 2.5, x - L / 2 + 9.5, 1.2):
            if rng.random() < (0.7 if P.get("moon") else 0.3):
                vg.box(xx - 0.35, xx + 0.35, y + 0.92, y + 1.0, zz, zz + 0.7, C("#FFD49A"))
    m = K.mat_px("M_quay", texel=0.15, var=0.06, near=6.0, far=60.0, amount=0.5, rough=0.7, dim=0.85, sat=0.9, dim_near=6, dim_far=30)
    vb.build("quay", [m], coll)
    if len(vg):
        vg.build("quay_glow", [K.mat_glow("M_qglow", 2.4)], coll, shadow=False)


def build_cloud_sea(coll, rng, hw, P):
    vb = VoxB()
    for _ in range(int(220 * hw / 16)):
        x, y = rng.uniform(-hw - 220, hw + 220), rng.uniform(24, 260)
        s = rng.uniform(4, 12) * (1 + y / 150)
        K.vox_blob(vb, x, y, rng.uniform(-9, -2) + y * 0.02, s * 1.6, s * 0.8, s * 0.5, s * 0.35, [C("#DCE6F2"), C("#EEF3FA"), C("#FFFFFF")], rng,
                   fill=0.9, flat_bottom=0.2)
    m = K.mat_px("M_cloudsea", texel=0.5, var=0.04, near=20.0, far=260.0, amount=0.6, rough=0.95, emis=P.get("cloud_emis", 0.25), sat=0.9,
                 fog_emit=0.9, dim=0.9 if P.get("cloud_emis") else 1.0)
    return vb.build("cloudsea", [m], coll, shadow=False)


def build_sky_extras(coll, rng, hw, P):
    if P.get("horizon_glow"):
        K.mist_bands(coll, [(300.0, -30.0, 40.0, -hw - 600, hw + 600, 0.55)], C(P["horizon_glow"]), name="hglow")
    if P.get("moon"):
        import stage_bamboo as SB
        SB.build_moon(coll, P)
    if P.get("sun_disc"):
        mb = MeshBuilder()
        x, y, z, r = -90.0, 400.0, 14.0, 12.0
        V = [(x, y, z)] + [(x + r * math.cos(2 * math.pi * k / 32), y, z + r * math.sin(2 * math.pi * k / 32)) for k in range(32)]
        mb.add(np.array(V), [(0, 1 + k, 1 + (k + 1) % 32) for k in range(32)], 0, vcolors=np.tile(np.array([1.0, 0.86, 0.6, 1.0]), (33, 1)))
        ob = mb.build("sundisc", [K.mat_glow("M_sund", 4.0)], coll)
        ob.visible_shadow = False
    # 云（扁长的体素条）
    vb = VoxB()
    cc = C(P["cloud"]) if P.get("cloud") else (C("#3A4470") if P["win_p"] > 0.07 else (C("#FFC8B0") if P.get("sun_disc") else C("#FFFFFF")))
    for _ in range(14 if not P.get("cloud") else 22):
        x, z = rng.uniform(-300, 300), (rng.uniform(70, 150) if not P.get("cloud") else rng.uniform(34, 110))
        w = rng.uniform(40, 110)
        for q in range(rng.randint(2, 4)):
            vb.box(x - w / 2 + rng.uniform(-10, 10), x + w / 2 + rng.uniform(-10, 10), 420, 430, z + q * 4, z + q * 4 + 4, cc * rng.uniform(0.9, 1.1))
    vb.build("rclouds", [K.mat_px("M_rcloud", texel=2.0, var=0.05, near=100, far=500, amount=0.5, emis=0.4, fog_emit=0.6)], coll, shadow=False)


def build_string_lights(coll, rng, hw, P):
    """12-01 港口月夜：后栏杆上方一串串暖色灯泡（灯杆之间垂成弧线）+ 灯杆顶上的路灯，地面、湿钢板上有暖色光斑。"""
    vb, vg = VoxB(), VoxB()
    lights = []
    pc = C("#2A2E38")
    y = 5.4
    xs = np.arange(-hw - 6, hw + 7, 6.0)
    for x in xs:
        vb.box(x - 0.07, x + 0.07, y - 0.07, y + 0.07, 0.0, 3.6, pc)
        vb.box(x - 0.35, x + 0.07, y - 0.12, y + 0.12, 3.55, 3.65, pc)            # 路灯臂
        vb.box(x - 0.5, x - 0.2, y - 0.16, y + 0.16, 3.4, 3.55, pc, top=pc * 1.3)
        vg.box(x - 0.46, x - 0.24, y - 0.12, y + 0.12, 3.36, 3.4, C(P["lamp"]))
        if abs(x) < hw + 3:
            lights.append(K.add_point("pole%.0f" % x, (x - 0.35, y - 0.6, 3.1), K.C(P["lamp"]), 28.0, radius=0.2, coll=coll))
    for x0, x1 in zip(xs[:-1], xs[1:]):
        n = 11
        for k in range(1, n):
            u = k / n
            xx = x0 + (x1 - x0) * u
            zz = 3.3 - 0.75 * 4 * u * (1 - u)
            vb.box(xx - 0.03, xx + 0.03, y - 0.02, y + 0.02, zz + 0.02, zz + 0.1, pc)
            c = C(rng.choice(["#FFC070", "#FFD49A", "#FFB45A", "#FFE6B0"]))
            vg.box(xx - 0.06, xx + 0.06, y - 0.06, y + 0.06, zz - 0.12, zz + 0.02, c)
        for k in range(n * 3):                                                     # 电线
            u0, u1 = k / (n * 3), (k + 1) / (n * 3)
            xa, xb = x0 + (x1 - x0) * u0, x0 + (x1 - x0) * u1
            za = 3.3 - 0.75 * 4 * u0 * (1 - u0) + 0.08
            vb.box(xa, xb, y - 0.012, y + 0.012, za - 0.012, za + 0.012, pc)
    vb.build("strl_frame", [K.mat_px("M_strl", amount=0.3, rough=0.6)], coll)
    vg.build("strl_glow", [K.mat_glow("M_strlg", 6.0)], coll, shadow=False)
    return lights


def build_harbor_lights(coll, rng, hw, P):
    """12-01 港口月夜：吊机上的暖色作业灯 + 顶上红航标、远处一条亮着舷窗的船、海面上一道月光倒影。"""
    vg, vb = VoxB(), VoxB()
    for k in range(5):
        x = -hw - 30 + k * (2 * hw + 60) / 4
        vg.box(x - 0.5, x + 0.5, 69.5, 70.0, 33.0, 34.0, C("#FF3A2A"))
        for dx in (-9.0, -3.0, 3.0):
            vg.box(x + dx - 0.5, x + dx + 0.5, 69.5, 70.0, 25.5, 26.2, C("#FFD49A"))
    # 船：深色船身 + 一排暖色舷窗 + 白色上层建筑
    for (x, y, L) in ((hw * 0.4, 96.0, 46.0), (-hw - 40, 130.0, 36.0)):
        hc = C("#141C2C")
        vb.box(x - L / 2, x + L / 2, y, y + 7, -6.5, -1.0, hc, top=hc * 1.4)
        vb.box(x - L / 2 - 2, x - L / 2, y + 1, y + 6, -4, -1.0, hc)
        vb.box(x + L * 0.1, x + L * 0.38, y + 1, y + 6, -1.0, 5.0, C("#3A4458"), top=C("#4A5468"))
        for xx in np.arange(x - L / 2 + 2, x + L / 2 - 2, 1.6):
            if rng.random() < 0.7:
                vg.box(xx - 0.3, xx + 0.3, y - 0.1, y, -3.0, -2.4, C(rng.choice(["#FFC070", "#FFD49A"])))
        for zz in (0.5, 2.5):
            for xx in np.arange(x + L * 0.12, x + L * 0.36, 1.2):
                if rng.random() < 0.8:
                    vg.box(xx - 0.3, xx + 0.3, y - 0.1, y, zz, zz + 0.9, C("#FFD49A"))
        vg.box(x + L * 0.25 - 0.3, x + L * 0.25 + 0.3, y + 3, y + 3.6, 7.5, 8.2, C("#FF3A2A"))
        K.vbeam(vb, (x + L * 0.25, y + 3.3, 5.0), (x + L * 0.25, y + 3.3, 7.5), 0.3, hc)
    vb.build("ships", [K.mat_px("M_ship", texel=0.3, near=30, far=200, amount=0.8, dim=0.8, sat=0.8, fog_emit=0.8)], coll, shadow=False)
    vg.build("harbor_glow", [K.mat_glow("M_hglow", 2.6, near=30.0, far=220.0, amount=0.45)], coll, shadow=False)
    if P.get("moon_path"):
        mx, my, mz, mr = P["moon_pos"]
        mb = VoxB()
        for k in range(160):
            yy = rng.uniform(88, 320)
            t = (yy - 88) / 232.0
            w = (1.5 + 9 * t) * rng.uniform(0.3, 1.0)
            xx = mx * (yy / my) + rng.gauss(0, 0.8 + 4 * t)
            c = C("#FFF0C8") * (0.6 + 0.4 * rng.random())
            mb.box(xx - w / 2, xx + w / 2, yy, yy + 0.6, -5.94, -5.9, c)
        mb.build("moonpath", [K.mat_glow("M_mpath", 1.4, near=60.0, far=320.0, amount=0.35)], coll, shadow=False)


def build_planters(coll, rng, hw, P):
    """12-01 高塔晴天（照 rooftop_3）：栏杆前一排浅色花槽 + 修剪成团的绿植，玻璃栏板。"""
    vb, vgl = VoxB(), VoxB()
    pc = C("#D8DCE0")
    for x in np.arange(-hw - 2, hw + 2, rng.uniform(5.0, 6.5)):
        x += rng.uniform(-0.8, 0.8)
        w = rng.uniform(1.4, 2.6)
        vb.box(x - w / 2, x + w / 2, 4.3, 5.1, 0.0, 0.7, pc * 0.92, top=pc * 1.02, front=pc)
        vb.box(x - w / 2 + 0.06, x + w / 2 - 0.06, 4.36, 5.04, 0.6, 0.72, C("#5A4A3A"))
        for q in range(rng.randint(2, 4)):
            K.vox_blob(vb, x + rng.uniform(-w / 3, w / 3), 4.7, 0.9 + rng.uniform(0, 0.4), rng.uniform(0.35, 0.6), 0.35, rng.uniform(0.35, 0.6),
                       0.1, [C("#3E7A3A"), C("#4E8E44"), C("#64A452"), C("#80BC60")], rng, fill=0.9, flat_bottom=0.2)
    vgl.box(-hw - 30, hw + 30, 5.6, 5.64, 0.1, 1.15, C("#BFE6FF"))
    vb.build("planters", [K.mat_px("M_planter", texel=0.05, var=0.08, amount=0.25, rough=0.7, dim=0.9, dim_near=3, dim_far=9)], coll)
    ob = vgl.build("glassrail", [K.mat_alpha_plane("M_glassrail", 0.35)], coll, shadow=False)
    return ob


def build_big_clouds(coll, rng, hw, P, col):
    """12-01 黄昏：天上大团的体素云（亮边、低处偏粉），在游戏镜头的高度里看得见。"""
    vb = VoxB()
    for _ in range(int(16 * hw / 16)):
        x, y, z = rng.uniform(-hw - 160, hw + 160), rng.uniform(260, 330), rng.uniform(18, 52)
        for q in range(rng.randint(3, 6)):
            K.vox_blob(vb, x + rng.uniform(-14, 14), y, z + rng.uniform(-2, 4), rng.uniform(8, 18), 3.0, rng.uniform(3, 6), 1.6,
                       [col * 0.85, col, col * 1.12], rng, fill=0.9, flat_bottom=0.6)
    vb.build("bigclouds", [K.mat_px("M_bigcloud", texel=1.6, var=0.05, near=120, far=500, amount=0.35, emis=0.55, sat=1.0, fog_emit=0.5)],
             coll, shadow=False)


def build(stage, coll=None, seed=31):
    coll = coll or bpy.context.scene.collection
    rng = random.Random(seed)
    theme, pk = K.look_of(stage)
    P = PRESETS.get(pk or "rain", PRESETS["rain"])
    O = SM.opts(stage)
    P = dict(P, **{k: v for k, v in O.items() if k in ("street", "quay")})
    if O.get("street"):
        P["floor"] = ["#3A3E48", "#363A44", "#40444E"]
    if O.get("quay") and not P.get("moon"):
        P["floor"] = ["#8E8A84", "#86827C", "#96928A"]
    if O.get("no_city"):
        P["harbor_rows"] = [(150, 210, 34, (-30, 3))]
        P["roofs"] = False
    if O.get("roof_ends_only"):
        P["ends_only"] = True
    K.CFG["fog"] = P["fog"]
    K.CFG["barrier"] = P["barrier"]
    hw = stage.get("width", 32.0) / 2.0
    H = stage.get("height", 16.0)
    sky, sd, rd = P["sky"], P["sun"], P["rim"]
    world, amb = K.setup_world(sky[0], sky[2], P["amb"][0], P["amb"][1], mid=sky[1])
    sun, rim = K.add_sun(sd[0], sd[1], sd[2], sd[3], rd[0], rd[1], rim_az=rd[2], rim_el=rd[3], angle=2.0)
    out = dict(world=world, amb=amb, sun=sun, rim=rim, barrier_col=P["barrier"]["col"], preset=pk or "rain")
    build_floor(coll, rng, hw, P)
    if O.get("no_roof"):
        lights = []
    else:
        _, lights = build_roof(coll, rng, hw, P)
    build_city(coll, rng, hw, P)
    if P.get("industry") and not O.get("street"):
        build_industry(coll, rng, hw, P)
    if P.get("neon"):
        build_neon(coll, rng, hw, P)
    if O.get("quay"):
        build_quay(coll, rng, hw, P)
    if P.get("industry"):       # 城市层与层之间的浅雾（近暗远亮）
        K.mist_bands(coll, [(56.0, -30.0, 14.0, -hw - 160, hw + 160, 0.32), (108.0, -30.0, 30.0, -hw - 260, hw + 260, 0.38),
                            (190.0, -30.0, 50.0, -hw - 400, hw + 400, 0.42)], C(P["city_fog"]), name="citymist")
    if P.get("city_mist"):      # 12-01：城市层间雾（近暗远亮），黄昏 / 月夜也有纵深
        K.mist_bands(coll, [(54.0, -30.0, 10.0, -hw - 160, hw + 160, 0.3), (104.0, -30.0, 24.0, -hw - 260, hw + 260, 0.36),
                            (180.0, -30.0, 40.0, -hw - 400, hw + 400, 0.4)], C(P["city_fog"]), name="citymist")
    if P.get("harbor"):
        build_harbor(coll, rng, hw, P)
    if P.get("harbor_lights"):
        build_harbor_lights(coll, rng, hw, P)
    if P.get("string_lights"):
        lights += build_string_lights(coll, rng, hw, P)
    if P.get("planters"):
        build_planters(coll, rng, hw, P)
    if P.get("big_clouds"):
        build_big_clouds(coll, rng, hw, P, C("#FFB8A0"))
    if P.get("shafts"):
        sc, sa, sg = P["shafts"]
        items = []
        for k in range(int(hw / 3.5)):
            xt = rng.uniform(-hw - 12, hw + 12)
            items.append((xt, rng.uniform(6.5, 12.0), 22.0, rng.uniform(1.6, 3.0), 30.0, rng.uniform(52, 62) if sg < 0 else 180 - rng.uniform(52, 62),
                          sa * rng.uniform(0.5, 1.0)))
        K.light_shafts(coll, rng, items, col=sc, name="rshafts", strength=2.0)
    if P.get("clouds_below"):
        build_cloud_sea(coll, rng, hw, P)
    build_sky_extras(coll, rng, hw, P)
    plats = stage.get("platforms", [])
    mats = dict(top=K.mat_px("M_rplat", texel=0.05, var=0.06, amount=0.2, rough=0.4, spec=0.45, metal=0.25,
                             wet=P.get("plat_wet", P["wet"] * 0.6), wet_scale=0.8, wet_dark=P.get("wet_dark", 0.7),
                             wet_stretch=3.0 if P.get("wet_dark") else 1.0),
                glow=K.mat_glow("M_rplamp", 3.2 if P.get("wet_dark") else 6.0))
    R = SM.build(stage, coll, rng, P, mats)          # 第七轮：按场地主题的平台外形 + 结构
    if R is None:
        K.build_platforms(coll, plats, P["plat"], rng, mats, P=dict(lamp=P["lamp"]))
        out["plamps"] = platform_lights(coll, plats, P)
    else:
        lights += R["lights"]
    if P.get("fstop"):
        out["fstop"] = P["fstop"]
    K.mist_bands(coll, [(20.0, -20.0, 2.0, -hw - 60, hw + 60, 0.35), (60.0, -30.0, 10.0, -hw - 120, hw + 120, 0.5)], C(P["fog"]), name="rmist")
    layers = []
    if P.get("rain"):
        rm = K.mat_alpha_plane("M_rain", 1.6)
        layers.append((K.build_layer(coll, "rain_far", int(1800 * hw / 16), -hw - 30, hw + 30, 6.0, 40.0, -6.0, 26.0, (0.018, 0, 0.8),
                                     (0.7, 0.8, 1.0), rng, rm, alpha=0.2, tilt=0.06), 16.0, 0.0, 0.0))
        layers.append((K.build_layer(coll, "rain_mid", int(700 * hw / 16), -hw - 10, hw + 10, 1.2, 6.0, -1.0, 20.0, (0.01, 0, 0.5),
                                     (0.8, 0.88, 1.0), rng, rm, alpha=0.16, tilt=0.06), 16.0, 0.0, 0.0))
        layers.append((K.build_layer(coll, "rain_near", int(160 * hw / 16), -hw - 6, hw + 6, -4.0, -1.6, -1.0, 16.0, (0.012, 0, 0.5),
                                     (0.85, 0.9, 1.0), rng, rm, alpha=0.1, tilt=0.06), 16.0, 0.0, 0.0))
    fall = K.build_falling(coll, rng, 10 if not P.get("rain") else 0, 2 * hw, ["#C8B8A0", "#E8E0D0"], size=(0.12, 0.08), zr=(8, 15),
                           yr=(-2.0, 5.0), vox=True) if not P.get("rain") else None
    K.setup_comp(**P["comp"])
    out["lights"] = lights

    def update(sec):
        if fall:
            K.update_falling(*fall, sec)
        for (L, sp, drift, sway) in layers:
            K.update_layer(L, sec, sp, drift=drift, sway=sway)
    out["update"] = update
    return out
