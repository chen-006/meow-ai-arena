# -*- coding: utf-8 -*-
"""蒙面高手的公共造型（12-16 美化）：格斗身材（voxfight），整个头罩住、下半张脸蒙面巾、只露一双眼；侠客长衫 + 腰带 + 护腕 + 布靴。
揭面前画面上不能露出真实身份：不用任何现有角色的发型、发饰、主色，眼睛统一深墨色；身形用通用格斗身材（腿 +1）。
variant：wind（听风客：黑巾兜帽 + 墨蓝长衫，银灰流云纹）/ fish（六帧游鱼：竹斗笠 + 蓑衣 + 青灰面巾）/
rain（听雨楼主，12-18 改：不戴斗笠不披蓑——乌发高束白玉冠、月白面巾，靛紫宽袖长袍绣雨丝，背后斜挎一把收拢的朱红油纸伞；
原来油褐斗笠 + 墨绿长衫和六帧游鱼同场分不清）。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

EYE = "#24222C"


def _rain_robe(M, B, c):
    """听雨楼主的长袍：月白里领、袍身斜斜几道雨丝、宽袖口、朱红伞带斜过胸前，背后一把收拢的油纸伞（prop 部件，斜着挂）。"""
    for k, (x, z) in enumerate(((-2.5, 2.5), (-1.7, 3.5), (0.9, 2.7), (2.1, 3.3), (1.3, 4.1))):      # 下摆雨丝（正面）
        B.slab(x, x + 0.14, -2.1, -1.95, z, z + 0.8, c["trim"])
        B.slab(x + 0.14, x + 0.28, -2.1, -1.95, z + 0.62, z + 1.1, c["trim"])
    for sg in (-1, 1):                                                  # 下摆雨丝（两侧，侧身时看得见）
        for (y, z) in ((-0.9, 2.6), (0.2, 3.3), (1.2, 2.7)):
            B.slab(*sorted((sg * 2.95, sg * 3.1)), y, y + 0.14, z, z + 0.9, c["trim"])
    for k in range(6):                                                  # 伞带：右肩斜到左胯
        B.slab(-1.95 + k * 0.62, -1.2 + k * 0.62, -1.2, -0.96, 8.35 - k * 0.5, 9.0 - k * 0.5, c["strap"])
    B.slab(-1.95, -1.2, -1.2, 2.2, 8.9, 9.06, c["strap"])
    B.slab(0.2, 1.1, -1.28, -0.95, 5.15, 5.95, c["jade"])               # 腰间一块白玉扣
    for nm, x0 in (("armA", 2), ("armB", -4)):                          # 宽袖口：小臂外面套一圈，下沿月白滚边
        A = M.part(nm)
        A.slab(x0 - 0.32, x0 + 2.32, -1.34, 1.34, 6.1, 8.0, c["robe"])
        A.slab(x0 - 0.36, x0 + 2.36, -1.38, 1.38, 5.9, 6.2, c["trim"])
    # 收拢的油纸伞：局部坐标沿 z，枢轴在伞身中间、偏右肩（-X）——伞面从头侧露出来，不然正面只看得见一根伞柄；
    # 上端伞柄过肩，下端伞尖在左胯后
    cx, zc = -2, 10
    P = M.part("prop", (cx + 0.5, 5.5, zc + 0.5))
    for x in range(-1, 2):
        for y in range(4, 7):
            corner = (x != 0) and (y != 5)
            for z in range(zc - 9 if not corner else zc - 4, zc + 5):
                P.put(cx + x, y, z, c["umb"] if (corner or z < zc - 4) else c["umb_d"])    # 伞面一褶一褶：棱是亮红、褶是暗红
    P.box(cx, cx + 1, 5, 6, zc - 11, zc - 8, c["wood"])                 # 伞顶（朝下）
    P.box(cx, cx + 1, 5, 6, zc + 5, zc + 10, c["wood"])                 # 伞柄
    P.slab(cx - 0.2, cx + 1.2, 4.8, 6.2, zc + 9.1, zc + 10.1, c["wood_hi"])         # 柄头
    P.slab(cx - 1.1, cx + 2.1, 3.9, 7.1, zc + 1.7, zc + 2.5, c["jade"])             # 伞面上一圈月白（桐油纸的素边）
    P.slab(cx - 1.12, cx + 2.12, 3.88, 7.12, zc + 4.3, zc + 5.05, c["wood"])        # 伞骨收口
    P.slab(cx - 0.45, cx + 1.45, 4.55, 6.45, zc - 8.2, zc - 7.6, c["wood_hi"])
    M.prop_rest = (-0.10, -0.58, 0.0)                                   # 上端往右肩歪约 33 度、略往后离开头


def _rain_head(M, c):
    """听雨楼主的头：乌发高束、白玉冠 + 横簪，月白面巾蒙住下半张脸（面巾在脑后打结垂两条）。"""
    hz = M.hz
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, 1, 2), shine=True)
    VF.sidelocks(M, c["hair"], z0=hz - 1, z1=hz + 5)
    H.tint(-3, 3, -3, -1, hz, hz + 1, c["scarf"])
    H.slab(-3.12, 3.12, -3.34, -2.96, hz - 0.8, hz + 1.02, c["scarf"])  # 面巾正面一片（盖住嘴和腮红）
    H.slab(-3.12, 3.12, -3.36, -2.96, hz + 0.86, hz + 1.02, c["scarf_hi"])
    H.slab(-0.07, 0.07, -3.37, -2.96, hz - 0.8, hz + 0.8, c["scarf_hi"])    # 面巾中间一道折痕
    H.box(-3, 3, -2, 3, hz - 1, hz, c["scarf"])
    t = hz + 7                                                          # 头顶往上：玉冠箍 → 一束高髻
    H.box(-2, 2, -1, 3, t, t + 1, c["jade"])
    H.box(-1, 1, 0, 2, t + 1, t + 5, c["hair"])
    H.box(-2, 2, -1, 3, t + 2, t + 4, c["hair"]).chamfer(-2, 2, -1, 3, t + 2, t + 4)      # 圆一点的髻
    H.faces(-1, 1, 0, 1, t + 4, t + 5, TOP, c["hair_hi"])
    H.slab(-1.1, 1.1, -0.1, 2.1, t + 1.0, t + 1.35, c["strap"])         # 朱红发绳
    H.slab(-3.3, 3.3, 0.75, 1.25, t + 0.3, t + 0.75, c["wood_hi"])      # 横簪
    H.slab(-3.75, -3.2, 0.55, 1.45, t + 0.1, t + 0.95, c["jade"])
    T = M.part("tailL", (1.5, 3.5, hz + 1))
    T.box(1, 2, 3, 4, hz - 4, hz + 1, c["scarf"])
    T = M.part("tailR", (-1.5, 3.5, hz + 1))
    T.box(-2, -1, 3, 4, hz - 3, hz + 1, c["scarf_hi"])


def build_mask(key, c, variant, team=None):
    M = Model(key, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # 长衫下摆（到小腿，开衩）+ 上身
    B.box(-3, 3, -2, 3, 2, 5, c["robe"]).chamfer(-3, 3, -2, 3, 2, 5)
    B.faces(-1, 1, -2, -1, 2, 4, FRONT, c["robe_d"])                    # 前开衩的阴影
    B.slab(-3.07, 3.07, -1.07, 2.07, 2.0, 2.32, c["trim"])              # 下摆滚边
    B.slab(-2.07, 2.07, -2.07, 3.07, 2.0, 2.32, c["trim"])
    B.box(-2, 2, -1, 2, 5, 9, c["robe"])
    B.box(-2, 2, -1, 2, 5, 6, c["sash"])                                # 腰带
    B.slab(1.2, 1.6, -1.25, -0.95, 3.6, 5.2, c["sash"])                 # 腰带垂下的一截
    B.slab(0.7, 1.1, -1.25, -0.95, 3.9, 5.2, c["sash_d"])
    # 交领（右衽：一道浅色斜襟）
    for k in range(4):
        B.slab(-1.6 + k * 0.55, -1.0 + k * 0.55, -1.12, -0.98, 8.6 - k * 0.65, 9.05 - k * 0.65, c["trim"])
    B.faces(-2, 2, -1, 2, 8, 9, TOP, c["robe_d"])
    if variant == "wind":                                               # 胸前、下摆几道银灰流云纹
        for (x, z) in ((0.5, 6.7), (-1.9, 3.0)):
            B.slab(x, x + 0.9, -1.12 if z > 5 else -2.12, -0.98 if z > 5 else -1.98, z, z + 0.16, c["trim"])
            B.slab(x + 0.6, x + 0.76, -1.12 if z > 5 else -2.12, -0.98 if z > 5 else -1.98, z, z + 0.45, c["trim"])
        B.box(-2, 2, 2, 3, 3, 9, c["cloak"])                            # 身后一领短披风
        B.box(-3, 3, 2, 3, 2, 4, c["cloak"]).chamfer(-3, 3, 2, 3, 2, 4)
    if variant == "fish":                                               # 蓑衣：披在肩背上，下沿一排草穗
        B.box(-3, 3, -1, 3, 7, 9, c["cape"]).chamfer(-3, 3, -1, 3, 7, 9)
        B.box(-2, 2, 2, 3, 4, 7, c["cape"])
        B.faces(-1, 1, -1, 0, 7, 9, FRONT, c["robe"])                   # 前面敞口
        for x in range(-3, 3):
            B.slab(x + 0.15, x + 0.45, -1.15 if abs(x + 0.5) > 1 else 3.0, -0.9 if abs(x + 0.5) > 1 else 3.2, 6.4, 7.05, c["cape_d"])
            B.slab(x + 0.15, x + 0.45, 3.0, 3.22, 3.4, 4.05, c["cape_d"])
    VF.legs(M, c["pants"], c["boot"], sole=c["boot_d"], sock=c["wrap"], sock_h=1)
    VF.arms(M, c["robe"], cuff=c["wrap"], shoulder=c.get("cape", c["robe"]) if variant != "wind" else c["robe_d"])
    if variant == "rain":
        _rain_robe(M, B, c)
        _rain_head(M, c)
        VF.face(M, eye=EYE, lash="#121018", brow="#121018")
        VF.long_legs(M, 1)
        team_scarf(M, team)
        M.pal = c
        M.hair_swing = 0.6
        return M
    # ---- 头：整个包住（兜帽 / 头巾），刘海那一排（hz+3）全是帽檐，眼睛下面是面巾
    H = head(M, c["hood"], None, bangs=(-3, -2, -1, 0, 1, 2), shine=False)
    VF.sidelocks(M, c["hood"], z0=hz - 1, z1=hz + 5)                    # 兜帽两侧垂到下巴下面
    H.tint(-3, 3, -3, -1, hz, hz + 1, c["scarf"])                       # 下巴那一排换成面巾
    H.slab(-3.12, 3.12, -3.34, -2.96, hz - 0.7, hz + 1.02, c["scarf"])  # 面巾正面一片（盖住嘴和腮红）
    H.slab(-3.12, 3.12, -3.36, -2.96, hz + 0.86, hz + 1.02, c["scarf_hi"])   # 面巾上沿一道
    H.box(-3, 3, -2, 3, hz - 1, hz, c["scarf"])                         # 脖子一圈
    if variant == "wind":
        H.slab(-4.08, 4.08, -3.12, 4.08, hz + 4.0, hz + 4.42, c["band"])    # 额前一道银灰抹额（兜帽上的布带，绕头一圈）
        H.slab(3.9, 4.25, 2.6, 3.4, hz + 2.2, hz + 4.42, c["band"])         # 抹额在脑后侧垂下的带尾
        VF.hair_long(M, c["hood"], -4, 4, z0=5, z1=hz + 2, y0=3, y1=4, shade=c["hood_d"], shade_rows=1, taper=False)   # 兜帽后摆
        T = M.part("tailR", (-2.5, 3.5, hz + 1))                         # 面巾在脑后打结，两条巾尾飘着
        T.box(-3, -2, 3, 4, hz - 3, hz + 1, c["scarf"])
        T.box(-2, -1, 3, 4, hz - 4, hz, c["scarf_hi"])
    else:
        # 斗笠：帽檐一大圈（比头宽一倍半）+ 三层往上收，竹篾一圈圈暗纹
        zb = hz + 4                                                     # 帽檐压低到眉毛上面（眼睛藏在帽檐的影子里）
        H.cut(-4, 4, -3, 4, zb + 1, hz + 7)
        H.box(-7, 7, -5, 6, zb, zb + 1, c["hat"])
        for x0, x1, y0, y1 in ((-7, -6, -5, -4), (6, 7, -5, -4), (-7, -6, 5, 6), (6, 7, 5, 6)):
            H.cut(x0, x1, y0, y1, zb, zb + 1)
        H.box(-5, 5, -3, 4, zb + 1, zb + 2, c["hat"])
        H.box(-3, 3, -1, 2, zb + 2, zb + 3, c["hat"])
        H.box(-1, 1, 0, 1, zb + 3, zb + 4, c["hat_d"])
        for (x0, x1, y0, y1, z) in ((-7, 7, -5, 6, zb), (-5, 5, -3, 4, zb + 1)):
            for x in range(x0, x1):
                for y in range(y0, y1):
                    if (x, y, z) in H.vox and (x == x0 or x == x1 - 1 or y == y0 or y == y1 - 1):
                        H.face(x, y, z, TOP, c["hat_d"])
        H.faces(-7, 7, -5, -4, zb, zb + 1, FRONT, c["hat_d"])
        T = M.part("tailR", (2.5, 3.5, hz + 1))                          # 斗笠系带 / 面巾尾
        T.box(2, 3, 3, 4, hz - 3, hz + 1, c["scarf"])
    VF.face(M, eye=EYE, lash="#121018", brow="#121018")
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    M.hair_swing = 0.6
    return M
