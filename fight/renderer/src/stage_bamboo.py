# -*- coding: utf-8 -*-
"""主题场地"竹林"（第三轮·场景 11-30 重写，照概念图 bamboo_1 / 2 / 3）。
构图层次：前景 = 石板地 + 蕨草 + 落叶；平台 = 厚木浮台（金包角）；中景 = 一丛丛方截面体素竹（竹节亮环、竹叶成簇下垂）；
远景 = 一层层竹林往雾里淡下去 + 体素远山 + 贴地雾带；光 = 右上斜射的光束 + 光里的浮尘 + 飘落的竹叶。
预设：morning（bamboo_1 清晨）、moon（bamboo_2 月夜：湿石板、石台小灯、萤火）、misty（bamboo_3 雨后：阴天浓雾、水洼、青苔石台）。
人物永远比背景亮：中远景按深度降饱和、压暗、混雾（stage_kit.mat_px）。"""
import math
import random

import bpy
import numpy as np

import stage_kit as K
import stage_maps as SM
from stage_kit import C, VoxB, jitter
from geom import MeshBuilder

PRESETS = {
    "morning": dict(
        sky=("#D6E8DA", "#A9D2E6", "#5E9FDC"), fog="#A6C2B8", amb=("#B4CCD6", 0.5),
        sun=((1.0, 0.88, 0.68), 5.2, 300.0, 55.0), rim=((1.0, 0.84, 0.58), 2.8, 52.0, 26.0),
        shafts=((1.0, 0.88, 0.6), 0.3), dust=((1.0, 0.92, 0.7), 0.75), leaves=["#A7C85E", "#C8C46A", "#8DB850"],
        bamboo=[("#5E9A3E", "#A6D060"), ("#4E8A3A", "#92C454"), ("#78AA44", "#C4DC6A"), ("#447E38", "#80B850")],
        leaf=["#3E7A30", "#558F38", "#74AE44", "#A2CC58"], floor="slabs", plat="wood", far_hill="#7FA98A", fstop=0.45,
        grass=["#5E8A3C", "#6E9644", "#557E38"], comp=dict(glare=0.45, thr=0.92, gain=(1.03, 1.01, 0.96), lift=(1.0, 1.0, 1.02),
                                                          vignette=0.22, sat=1.04),
        barrier=dict(col="#FFD25A", pattern="rune")),
    "moon": dict(
        sky=("#3A5C8C", "#1E3462", "#0C1634"), fog="#2C4670", amb=("#4A6A9C", 0.55),
        sun=((0.72, 0.82, 1.0), 2.6, 300.0, 52.0), rim=((0.62, 0.78, 1.0), 2.8, 70.0, 30.0),
        shafts=((0.7, 0.82, 1.0), 0.11), dust=((1.0, 0.85, 0.45), 0.9), leaves=["#5E8C6A", "#4E7A60"],
        bamboo=[("#3E7058", "#5E9474"), ("#36664F", "#548A6A"), ("#467A60", "#6A9E7E")],
        leaf=["#2E5A48", "#3A6A52", "#4A7C60"], floor="paved_wet", plat="stone", far_hill="#29456A",
        grass=["#2E5444", "#3A6450"], moon=True, fireflies=True,
        comp=dict(glare=0.8, thr=0.7, gain=(0.95, 1.0, 1.08), lift=(0.98, 1.0, 1.05), vignette=0.3, sat=1.0),
        barrier=dict(col="#7CF0FF", pattern="rune"), plat_lamp="#FFC060"),
    "misty": dict(
        sky=("#D8D6E0", "#C4C2D4", "#A6A6C0"), fog="#C6C8CE", amb=("#C8CAD4", 0.95),
        sun=((1.0, 0.97, 0.94), 1.9, 300.0, 62.0), rim=((0.9, 0.92, 1.0), 1.4, 60.0, 30.0),
        shafts=((1.0, 1.0, 1.0), 0.0), dust=None, leaves=["#7EA05A", "#93B060"],
        bamboo=[("#5E9050", "#8AB468"), ("#4E8248", "#78A85C"), ("#6E9C58", "#9CC070")],
        leaf=["#4A7E44", "#5A8E4C", "#6E9E58"], floor="slabs_wet", plat="stone_moss", far_hill="#9AA6A8",
        grass=["#5E8A48", "#6E9A50"], drizzle=True,
        comp=dict(glare=0.3, thr=0.95, gain=(0.99, 1.0, 1.03), lift=(1.0, 1.0, 1.02), vignette=0.2, sat=0.95),
        barrier=dict(col="#B98CFF", pattern="rune"), plat_lamp="#FFD48A"),
}


# ---------------------------------------------------------------- 竹子（方截面体素竹）
def stalk(vb, x, y, h, w, pal, rng, seg=(0.7, 0.95), node=True, mat=0, lean=0.0):
    base, nodec = C(pal[0]), C(pal[1])
    z = 0.0
    k = 0
    while z < h:
        sl = rng.uniform(*seg) * (1.0 + z / 40.0)
        ox = x + lean * z
        c = jitter(base * (0.88 + 0.12 * min(1.0, z / 4.0)), rng, 0.05)
        vb.box(ox - w / 2, ox + w / 2, y - w / 2, y + w / 2, z, z + sl, c, front=c * 1.08, mat=mat)
        if node:
            nh = max(0.04, w * 0.28)
            vb.box(ox - w * 0.6, ox + w * 0.6, y - w * 0.6, y + w * 0.6, z + sl - nh / 2, z + sl + nh / 2, nodec, front=nodec * 1.1,
                   mat=mat)
        z += sl
        k += 1


def leaf_spray(vb, x, y, z, rng, pal, size=1.0, cell=0.09, mat=0, side=None):
    """一簇竹叶：从节上伸出一根细枝，枝上 4～7 片下垂的长叶（每片一串小方块）。"""
    side = side if side is not None else rng.choice([-1, 1])
    bl = rng.uniform(0.4, 0.9) * size
    bx, bz = x + side * bl, z + bl * 0.25
    n = max(2, int(bl / cell))
    for i in range(n):
        t = (i + 0.5) / n
        xx, zz = x + side * bl * t, z + bl * 0.25 * t
        vb.box(xx - cell * 0.35, xx + cell * 0.35, y - cell * 0.3, y + cell * 0.3, zz - cell * 0.3, zz + cell * 0.3, C("#5E7A3A"), mat=mat)
    for q in range(rng.randint(4, 7)):
        ang = rng.uniform(-0.5, 1.1)
        L = rng.uniform(0.45, 0.85) * size
        dy = rng.uniform(-0.35, 0.35)
        c = jitter(C(rng.choice(pal)), rng, 0.08)
        m = max(3, int(L / cell))
        for i in range(m):
            t = (i + 0.5) / m
            dx = side * math.cos(ang) * L * t
            dz = math.sin(ang) * L * t * 0.5 - 0.55 * L * t * t
            ww = cell * (1.0 - 0.45 * t)
            cc = c * (1.0 + 0.18 * t)
            cc[3] = 1
            vb.box(bx + dx - cell / 2, bx + dx + cell / 2, y + dy * t - ww / 2, y + dy * t + ww / 2, bz + dz - ww * 0.35, bz + dz + ww * 0.35, cc,
                   top=cc * 1.12, mat=mat)


def build_bamboo(coll, rng, hw, P):
    near, mid, far = VoxB(), VoxB(), VoxB()
    pal_b, pal_l = P["bamboo"], P["leaf"]
    # 近景：只在两端成丛（框住画面），中间零星一两丛，都在平台后面（y 2.6～5）
    clumps = [(-hw - rng.uniform(0.5, 2.5), 2.8), (hw + rng.uniform(0.5, 2.5), 2.8), (-hw - 5.5, 4.0), (hw + 5.5, 4.0),
              (-hw + 2.2, 4.4), (hw - 2.2, 4.4), (-hw * 0.45, 5.2), (hw * 0.5, 5.4), (-hw - 10, 3.5), (hw + 10, 3.5)]
    for (cx, cy) in clumps:
        for j in range(rng.randint(2, 4)):
            x, y = cx + rng.uniform(-0.8, 0.8), cy + rng.uniform(-0.5, 0.8)
            w = rng.uniform(0.2, 0.28)
            h = rng.uniform(26, 34)
            pal = rng.choice(pal_b)
            stalk(near, x, y, h, w, pal, rng, lean=rng.uniform(-0.012, 0.012))
            z = 4.5
            while z < h:
                if rng.random() < 0.55:
                    leaf_spray(near, x, y + rng.uniform(-0.2, 0.2), z, rng, pal_l, size=rng.uniform(0.9, 1.4), cell=0.1)
                z += rng.uniform(0.6, 1.3)
    # 中景：y 8～22，稀疏成丛
    for _ in range(int(46 * hw / 16)):
        cx, cy = rng.uniform(-hw - 22, hw + 22), rng.uniform(8, 22)
        for j in range(rng.randint(1, 3)):
            x, y = cx + rng.uniform(-0.7, 0.7), cy + rng.uniform(-0.6, 0.6)
            w = rng.uniform(0.2, 0.3) * (1 + cy / 40)
            h = 28 + cy * 0.4
            stalk(mid, x, y, h, w, rng.choice(pal_b), rng, seg=(0.9, 1.3), lean=rng.uniform(-0.01, 0.01))
            for z in np.arange(rng.uniform(5, 8), h, rng.uniform(1.4, 2.4)):
                if rng.random() < 0.6:
                    K.vox_blob(mid, x + rng.uniform(-0.9, 0.9), y, z, rng.uniform(0.6, 1.1), rng.uniform(0.3, 0.6), rng.uniform(0.25, 0.45),
                               0.18, [C(c) for c in pal_l], rng, fill=0.7)
    # 第四轮：中近景补一层（y 5～9，平台后面不远），竹竿更粗、叶团更密，游戏近镜头的背景不再是一片浅绿
    for _ in range(int(16 * hw / 16)):
        cx, cy = rng.uniform(-hw - 8, hw + 8), rng.uniform(5.5, 9.0)
        for j in range(rng.randint(1, 3)):
            x, y = cx + rng.uniform(-0.6, 0.6), cy + rng.uniform(-0.4, 0.4)
            w = rng.uniform(0.22, 0.3)
            h = rng.uniform(24, 30)
            stalk(mid, x, y, h, w, rng.choice(pal_b), rng, seg=(0.8, 1.1), lean=rng.uniform(-0.012, 0.012))
            for z in np.arange(rng.uniform(3.5, 5.5), h, rng.uniform(1.0, 1.6)):
                if rng.random() < 0.7:
                    leaf_spray(mid, x, y + rng.uniform(-0.2, 0.2), z, rng, pal_l, size=rng.uniform(0.9, 1.3), cell=0.11)
    # 远景：y 26～70，成片（不带竹节，体块大）
    for _ in range(int(150 * hw / 16)):
        x, y = rng.uniform(-hw - 70, hw + 70), rng.uniform(26, 70)
        w = rng.uniform(0.3, 0.45) * (1 + y / 50)
        h = 30 + y * 0.5
        stalk(far, x, y, h, w, rng.choice(pal_b), rng, seg=(2.0, 3.2), node=True)
        for z in np.arange(rng.uniform(6, 10), h, rng.uniform(2.5, 4.0)):
            if rng.random() < 0.5:
                K.vox_blob(far, x + rng.uniform(-1, 1), y, z, rng.uniform(1.2, 2.2), 0.6, rng.uniform(0.5, 0.9), 0.45,
                           [C(c) for c in pal_l], rng, fill=0.6)
    fog = P["fog"]
    m_near = K.mat_px("M_bam_near", texel=0.06, var=0.1, near=3.0, far=40.0, amount=0.55, rough=0.55, spec=0.25, dim=0.86, sat=0.85,
                      dim_near=1.5, dim_far=6.0)
    m_mid = K.mat_px("M_bam_mid", texel=0.1, var=0.12, near=6.0, far=40.0, amount=0.5, rough=0.6, dim=0.74, sat=0.82, dim_near=4, dim_far=20,
                     fog_emit=0.7)
    m_far = K.mat_px("M_bam_far", texel=0.25, var=0.08, near=14.0, far=80.0, amount=0.88, rough=0.7, dim=0.82, sat=0.65, dim_near=8,
                     dim_far=40, fog_emit=0.8)
    obs = [near.build("bam_near", [m_near], coll), mid.build("bam_mid", [m_mid], coll), far.build("bam_far", [m_far], coll, shadow=False)]
    # 头顶看不见的一层竹叶：只投影，给地面、平台、人身上洒斑驳的光
    can = VoxB()
    for _ in range(int(70 * hw / 16)):
        K.vox_blob(can, rng.uniform(-hw - 22, hw + 12), rng.uniform(-24, -6), rng.uniform(19, 24), rng.uniform(1.0, 2.4), rng.uniform(0.8, 1.8),
                   0.5, 0.3, [C("#000000")], rng, fill=0.55)
    ob = can.build("canopy_shadow", [m_near], coll)
    ob.visible_camera = False
    try:
        ob.visible_glossy = False
        ob.visible_diffuse = False
    except Exception:
        pass
    obs.append(ob)
    return obs


# ---------------------------------------------------------------- 地面
def build_ground(coll, rng, hw, P):
    vb = VoxB()
    kind = P["floor"]
    # 底：大块地（土 / 草）
    gpal = [C(c) for c in P["grass"]]
    X0, X1 = -hw - 60, hw + 60
    ys = list(np.arange(-14.0, 8.0, 0.5)) + list(np.arange(8.0, 30.0, 1.0))
    for y in ys:
        cell = 0.5 if y < 8 else 1.0
        xs = np.arange(X0, X1, cell)
        n = len(xs)
        rs = np.random.RandomState(int((y + 20) * 10))
        cols = np.array([gpal[i] for i in rs.randint(0, len(gpal), n)])
        cols[:, :3] *= (0.9 + 0.2 * rs.rand(n))[:, None]
        h = -0.06 + 0.04 * rs.rand(n) * (abs(y) > 3.5)
        vb.boxes(np.stack([xs, xs + cell, np.full(n, y), np.full(n, y + cell), np.full(n, -0.4), h], 1), cols)
    # 远处一整块（便宜）
    vb.box(X0 - 60, X1 + 60, 30.0, 160.0, -0.4, -0.05, gpal[0] * 0.8)
    m_g = K.mat_px("M_ground", texel=0.1, var=0.16, near=6.0, far=60.0, amount=0.8, rough=0.9, dim=0.9, sat=0.85,
                   wet=(0.9 if kind == "slabs_wet" else 0.0), wet_scale=0.25)
    # 石板
    sb = VoxB()
    if kind in ("slabs", "slabs_wet"):
        spal = [C("#BDB6A4"), C("#B0A996"), C("#C6C0AE"), C("#A8A290"), C("#B8B2A2")]
        if kind == "slabs_wet":
            spal = [C("#A9ABAE"), C("#9EA1A5"), C("#B4B6B8"), C("#95989D")]
        # 不规整的石板：先撒中心点，石板大小不一、互相错开，缝里是土和草
        dirt = [C("#A88E66"), C("#9C8460"), C("#B29A70")]
        for y in np.arange(-9.0, 4.5, 0.82):
            xoff = rng.uniform(0, 0.9)
            for x in np.arange(-hw - 14 + xoff, hw + 14, 0.92):
                dens = 0.93 if abs(y) < 2.2 else (0.62 if y < 0 else 0.42)
                if abs(x) > hw + 6:
                    dens *= 0.5
                if rng.random() > dens:
                    continue
                w, d = rng.uniform(0.55, 0.86), rng.uniform(0.5, 0.76)
                cx, cy = x + rng.uniform(-0.03, 0.03), y + rng.uniform(-0.03, 0.03)
                c = jitter(rng.choice(spal), rng, 0.06)
                sb.box(cx - w / 2, cx + w / 2, cy - d / 2, cy + d / 2, -0.08, rng.uniform(-0.005, 0.02), c * 0.85, top=c, front=c * 0.9)
        for _ in range(int(900 * hw / 16)):                          # 土斑（石板下面露出来）
            x, y = rng.uniform(-hw - 14, hw + 14), rng.gauss(-1.5, 3.2)
            w, d = rng.uniform(0.8, 2.0), rng.uniform(0.5, 1.2)
            c = jitter(rng.choice(dirt), rng, 0.08)
            sb.box(x - w / 2, x + w / 2, y - d / 2, y + d / 2, -0.09, -0.035, c)
    else:   # paved_wet：规整的大石板铺地（月夜，湿，反光）
        spal = [C("#5A6478"), C("#525C70"), C("#626C80"), C("#4C566A")]
        for y in np.arange(-10.0, 6.0, 0.9):
            off = 0.45 if int(round(y / 0.9)) % 2 else 0.0
            for x in np.arange(X0 + 30 + off, X1 - 30, 1.8):
                c = jitter(rng.choice(spal), rng, 0.06)
                sb.box(x + 0.03, x + 1.8 - 0.03, y + 0.03, y + 0.87, -0.1, 0.0, c * 0.8, top=c)
    wet = 1.0 if kind == "paved_wet" else (0.7 if kind == "slabs_wet" else 0.0)
    m_s = K.mat_px("M_slab", texel=0.08, var=0.12, near=6.0, far=50.0, amount=0.7, rough=0.82, dim=0.92, sat=0.9, wet=wet,
                   wet_scale=0.22 if kind == "slabs_wet" else 0.6, wet_rough=0.04)
    obs = [vb.build("ground", [m_g], coll), sb.build("slabs", [m_s], coll)]
    return obs


def fern(vb, x, y, rng, s=1.0, pal=("#4E8A3A", "#6AA246", "#8BC05A")):
    """体素蕨：几片拱起的羽叶，每片一串小方块 + 两侧短羽。"""
    cell = 0.06 * s
    for q in range(rng.randint(5, 8)):
        ang = rng.uniform(0, 2 * math.pi)
        L = rng.uniform(0.5, 0.9) * s
        up = rng.uniform(0.5, 0.9)
        dx, dy = math.cos(ang), math.sin(ang) * 0.6
        c = jitter(C(rng.choice(pal)), rng, 0.08)
        m = int(L / cell)
        for i in range(m):
            t = (i + 0.5) / m
            px, py = x + dx * L * t, y + dy * L * t
            pz = up * L * (t - t * t) * 1.6
            vb.box(px - cell / 2, px + cell / 2, py - cell / 2, py + cell / 2, pz, pz + cell * 0.6, c * (0.85 + 0.3 * t))
            if i % 2 == 0 and t < 0.85:
                ww = cell * 2.4 * (1 - t)
                vb.box(px - ww * abs(dy) - cell * 0.3, px + ww * abs(dy) + cell * 0.3, py - ww * abs(dx) - cell * 0.3,
                       py + ww * abs(dx) + cell * 0.3, pz - cell * 0.2, pz + cell * 0.25, c * (0.9 + 0.3 * t))


def rock(vb, x, y, rng, s=1.0, pal=("#8C8E90", "#A2A4A6", "#B6B8B8"), moss=True):
    K.vox_blob(vb, x, y, 0.0, 0.5 * s, 0.4 * s, 0.4 * s, 0.14 * s, [C(c) for c in pal], rng, fill=0.95, flat_bottom=0.05)
    if moss:
        K.vox_blob(vb, x, y, 0.3 * s, 0.4 * s, 0.32 * s, 0.12 * s, 0.1 * s, [C("#5E8A3A"), C("#7AA048")], rng, fill=0.5)


def build_props(coll, rng, hw, P):
    vb = VoxB()
    fpal = ("#3E7A34", "#5A9640", "#7AB250") if P["floor"] != "paved_wet" else ("#2A5040", "#365E4A", "#44705A")
    # 前景蕨（只在前面低处和两端，不挡脚）
    for _ in range(int(26 * hw / 16)):
        x = rng.uniform(-hw - 8, hw + 8)
        y = rng.uniform(-8.5, -3.6)
        fern(vb, x, y, rng, s=rng.uniform(0.7, 1.1), pal=fpal)
    for sg in (-1, 1):
        for _ in range(6):
            fern(vb, sg * (hw + rng.uniform(-1.0, 3.0)), rng.uniform(-6, 1.8), rng, s=rng.uniform(1.0, 1.5), pal=fpal)
    # 后面一排蕨、石头
    for _ in range(int(40 * hw / 16)):
        x = rng.uniform(-hw - 12, hw + 12)
        y = rng.uniform(2.6, 8.0)
        fern(vb, x, y, rng, s=rng.uniform(0.9, 1.5), pal=fpal)
    rpal = ("#7E8288", "#959A9E", "#ABAFB2") if P["floor"] != "paved_wet" else ("#4A5466", "#566074", "#647086")
    for _ in range(int(14 * hw / 16)):
        rock(vb, rng.uniform(-hw - 10, hw + 10), rng.uniform(3.0, 9.0), rng, s=rng.uniform(0.8, 1.8), pal=rpal,
             moss=P["floor"] != "paved_wet")
    for _ in range(8):
        rock(vb, rng.uniform(-hw - 6, hw + 6), rng.uniform(-8, -4.2), rng, s=rng.uniform(0.5, 0.9), pal=rpal, moss=P["floor"] != "paved_wet")
    # 两端：苔石堆（场地边界）
    for sg in (-1, 1):
        for _ in range(5):
            rock(vb, sg * (hw + rng.uniform(0.8, 3.5)), rng.uniform(0.5, 4.0), rng, s=rng.uniform(1.6, 2.8), pal=rpal,
                 moss=P["floor"] != "paved_wet")
    # 落叶（地上）
    lv = VoxB()
    lpal = [C("#D8B44A"), C("#C9A23C"), C("#B8C25A"), C("#E0C060")] if P["floor"] != "paved_wet" else [C("#4E6A58"), C("#5A7A60")]
    for _ in range(int(380 * hw / 16)):
        x, y = rng.uniform(-hw - 6, hw + 6), rng.uniform(-8, 4)
        L = rng.uniform(0.1, 0.18)
        c = jitter(rng.choice(lpal), rng, 0.1)
        if rng.random() < 0.5:
            lv.box(x, x + L, y, y + 0.05, 0.02, 0.035, c)
        else:
            lv.box(x, x + 0.05, y, y + L, 0.02, 0.035, c)
    m = K.mat_px("M_bprops", texel=0.06, var=0.1, near=5.0, far=40.0, amount=0.7, rough=0.8, dim=0.88, sat=0.85, dim_near=3, dim_far=12)
    return [vb.build("bprops", [m], coll), lv.build("bleaves_floor", [m], coll, shadow=False)]


def build_far(coll, rng, hw, P):
    """远山（体素）+ 山上的树团。"""
    vb = VoxB()
    hc = C(P["far_hill"])
    for (y0, y1, base, amp, cell, k) in ((95, 110, 14, 22, 2.0, 1.0), (130, 150, 22, 34, 3.0, 1.12)):
        cc = hc * k
        cc[3] = 1
        xs, hs = K.vox_hills(vb, y0, y1, -hw - 160, hw + 160, base, amp, cell, cc, rng, scale=24.0)
        for x, h in zip(xs[::3], hs[::3]):
            if rng.random() < 0.6:
                K.vox_blob(vb, x, y0, h, cell * 1.3, cell, cell * 0.9, cell * 0.6, [cc * 0.9, cc, cc * 1.08], rng, fill=0.8)
    m = K.mat_px("M_bfar", texel=0.5, var=0.06, near=40.0, far=160.0, amount=0.75, rough=0.9, dim=1.0, sat=0.6, dim_near=40,
                 dim_far=100, fog_emit=1.0)
    return vb.build("bfarhills", [m], coll, shadow=False)


def build_moon(coll, P):
    mb = MeshBuilder()
    x, y, z, r = P.get("moon_pos", (30.0, 260.0, 85.0, 9.0))      # 12-01：港口月夜把月亮放低，游戏镜头里看得见
    V, F, Cc = [], [], []
    n = 32
    V.append((x, y, z))
    Cc.append((1.0, 0.98, 0.9, 1.0))
    for k in range(n):
        a = 2 * math.pi * k / n
        V.append((x + r * math.cos(a), y, z + r * math.sin(a)))
        Cc.append((0.95, 0.96, 1.0, 1.0))
    for k in range(n):
        F.append((0, 1 + k, 1 + (k + 1) % n))
    mb.add(np.array(V), F, 0, vcolors=np.array(Cc), smooth=False)
    # 月晕
    for (rr, a) in ((2.2, 0.35), (4.5, 0.12)):
        k0 = len(V)
        V2, F2, C2 = [], [], []
        for k in range(n):
            ang = 2 * math.pi * k / n
            V2 += [(x + r * math.cos(ang), y + 1, z + r * math.sin(ang)), (x + r * rr * math.cos(ang), y + 1, z + r * rr * math.sin(ang))]
            C2 += [(0.75, 0.85, 1.0, a), (0.75, 0.85, 1.0, 0.0)]
        for k in range(n):
            k2 = (k + 1) % n
            F2.append((2 * k, 2 * k + 1, 2 * k2 + 1, 2 * k2))
        mb2 = MeshBuilder()
        mb2.add(np.array(V2), F2, 0, vcolors=np.array(C2), smooth=False)
        ob2 = mb2.build("moonhalo", [K.mat_alpha_plane("M_halo", 1.5)], coll)
        ob2.visible_shadow = False
        ob2.visible_glossy = False          # 12-01：月晕不在地面 / 浮台上反出一大片白
    ob = mb.build("moon", [K.mat_glow("M_moon", 3.0)], coll)
    ob.visible_shadow = False
    ob.visible_glossy = False


def build_river(coll, rng, hw, P):
    """第七轮·断桥：人身后是一条浅河（反光水面 + 两岸卵石），地面就是河床。"""
    from geom import MeshBuilder as MB
    w = MB()
    w.add([(-hw - 60, 1.6, 0.035), (hw + 60, 1.6, 0.035), (hw + 60, 9.0, 0.035), (-hw - 60, 9.0, 0.035)], [(0, 1, 2, 3)], 0)
    w.build("river", [K.mat_water("M_river", "#5E7A7E", rough=0.03, near=4, far=40, amount=0.5)], coll)
    vb = VoxB()
    for _ in range(int(160 * hw / 16)):
        x = rng.uniform(-hw - 20, hw + 20)
        y = rng.choice([rng.uniform(1.0, 1.8), rng.uniform(8.6, 10.0)])
        s = rng.uniform(0.08, 0.3)
        c = jitter(C(rng.choice(["#8A8C88", "#9EA09A", "#7A7C78", "#B0B0A8"])), rng, 0.06)
        vb.box(x - s, x + s, y - s * 0.8, y + s * 0.8, -0.02, s * 0.6, c * 0.85, top=c)
    vb.build("pebbles", [K.mat_px("M_pebble", texel=0.05, var=0.08, amount=0.3, rough=0.5, dim=0.9, dim_near=3, dim_far=10)], coll)


def build(stage, coll=None, seed=13):
    coll = coll or bpy.context.scene.collection
    rng = random.Random(seed)
    theme, pk = K.look_of(stage)
    P = PRESETS.get(pk or "morning", PRESETS["morning"])
    K.CFG["fog"] = P["fog"]
    K.CFG["barrier"] = P["barrier"]
    hw = stage.get("width", 32.0) / 2.0
    H = stage.get("height", 16.0)
    sky = P["sky"]
    sd = P["sun"]
    world, amb = K.setup_world(sky[0], sky[2], P["amb"][0], P["amb"][1], mid=sky[1],
                               glow=("#FFF4D0" if pk in (None, "morning") else None), glow_dir=(0.5, 0.6, 0.6), glow_size=0.25)
    sun, rim = K.add_sun(sd[0], sd[1], sd[2], sd[3], P["rim"][0], P["rim"][1], rim_az=P["rim"][2], rim_el=P["rim"][3], angle=1.2)
    out = dict(world=world, amb=amb, sun=sun, rim=rim, barrier_col=P["barrier"]["col"], preset=pk or "morning")
    if P.get("fstop"):
        out["fstop"] = P["fstop"]
    build_ground(coll, rng, hw, P)
    build_props(coll, rng, hw, P)
    build_bamboo(coll, rng, hw, P)
    build_far(coll, rng, hw, P)
    if P.get("moon"):
        build_moon(coll, P)
    # 平台
    plats = stage.get("platforms", [])
    st = P["plat"]
    pP = dict(lamp=P.get("plat_lamp", "#FFC86A"))
    if st == "stone_moss":
        st, pP["moss"] = "stone", True
    mats = dict(top=K.mat_px("M_bplat", texel=0.05, var=0.1, amount=0.3, rough=0.6, spec=0.3, streak=0.12 if st == "wood" else 0.0),
                glow=K.mat_glow("M_bplamp", 5.0))
    R = SM.build(stage, coll, rng, P, mats)          # 第七轮：竹排 / 石拱桥
    if R is None:
        K.build_platforms(coll, plats, st, rng, mats, P=pP)
    if SM.opts(stage).get("river"):
        build_river(coll, rng, hw, P)
    # 雾带
    fc = K.C(P["fog"])
    K.mist_bands(coll, [(9.5, -0.2, 1.6, -hw - 40, hw + 40, 0.18), (17.0, -0.2, 3.0, -hw - 50, hw + 50, 0.26),
                        (28.0, -0.2, 6.0, -hw - 70, hw + 70, 0.36), (45.0, 0.0, 12.0, -hw - 100, hw + 100, 0.55),
                        (80.0, 0.0, 22.0, -hw - 160, hw + 160, 0.6)], fc, name="bmist")
    # 光束（右上斜下来）
    sc, sa = P["shafts"]
    if sa > 0:
        items = []
        for k in range(int(hw / 2.2)):
            xt = rng.uniform(-hw * 0.4, hw + 10)
            items.append((xt, rng.uniform(3.0, 14.0), H + 10, rng.uniform(0.9, 2.0), H + 18, rng.uniform(116, 124), sa * rng.uniform(0.6, 1.3)))
        K.light_shafts(coll, rng, items, col=sc, name="bshafts", strength=2.4)
    # 粒子
    layers = []
    if P.get("dust"):
        dc, da = P["dust"]
        layers.append((K.build_layer(coll, "dust", int(220 * hw / 16), -hw - 6, hw + 6, -1.5, 9.0, 0.0, 14.0, (0.035, 0, 0.035), dc, rng,
                                     K.mat_alpha_plane("M_dust", 2.2), alpha=da), 0.12, 0.08, 0.6))
    if P.get("fireflies"):
        layers.append((K.build_layer(coll, "ffly", int(90 * hw / 16), -hw - 6, hw + 6, 1.0, 10.0, 0.0, 8.0, (0.05, 0, 0.05), (1.0, 0.85, 0.4), rng,
                                     K.mat_alpha_plane("M_ffly", 5.0), alpha=0.95), -0.15, 0.05, 1.0))
    if P.get("drizzle"):
        layers.append((K.build_layer(coll, "drizzle", int(500 * hw / 16), -hw - 8, hw + 8, 1.5, 14.0, 0.0, 16.0, (0.012, 0, 0.45),
                                     (0.92, 0.94, 1.0), rng, K.mat_alpha_plane("M_drizzle", 1.2), alpha=0.22, tilt=0.06), 9.0, 0.0, 0.0))
    fall = K.build_falling(coll, rng, 34, 2 * hw, P["leaves"], size=(0.2, 0.06), zr=(9, 15), yr=(-2.5, 7), vox=True,
                           mat=K.mat_px("M_bfall", texel=0.05, var=0.05, amount=0.5, rough=0.7, emis=0.12, dim=1.0))
    # 合成调色
    K.setup_comp(**P["comp"])
    out["fall"] = fall

    def update(sec):
        K.update_falling(*fall, sec)
        for (L, sp, drift, sway) in layers:
            K.update_layer(L, sec, sp, drift=drift, sway=sway)
    out["update"] = update
    return out
