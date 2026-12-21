# -*- coding: utf-8 -*-
"""阶跃 / Step（第 7 集旧形象沿用，12-15 补体素；旧形象严禁重新设计，照 AI娘人设图全集_20261021\\阶跃.png 做）：
墨青色超长高马尾（发梢渐浅成薄荷青）、长鬓角，头顶推着一副白框青镜片的护目镜，马尾根系青白格纹缎带；
白色短款运动外套（高立领、敞怀），袖子和前襟是青色"阶梯"折线纹（标志），黑色胸前背带 + 黑运动短背心、露腰；
黑百褶短裙（白衬边）+ 黑骑行短裤，腰带挂银色三角坠和一根青色垂带；青色露指手套；黑中筒袜、白高帮球鞋（侧面青色阶梯纹、青鞋底）；
+X 大腿一圈黑腿环。
第 13 集格斗身材（voxfight）：马尾挂在 hairback 上（会甩），垂到大腿；个子高挑（腿加长 2 格，和 Gemini 一样）。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, NZ, PX, NX
import voxfight as VF

KEY = "step"
LABEL = "阶跃"
COLOR = "#1E8C96"
NOTES = ("孔雀青", ["墨青超长高马尾 · 发梢渐浅", "头顶护目镜 · 青白格纹发带", "白运动外套阶梯纹 · 黑短裙露腰"])
PAL = dict(hair="#2F6068", hair_d="#234A52", hair_hi="#46828A", hair_m="#4E9A98", tip="#7CC2BA", tip_l="#A6DAD2",
           teal="#22A09A", teal_d="#17706C", teal_l="#6CD0C4",
           white="#F4F5F6", white_d="#D6DCE0", ink="#24252A", ink_l="#3A3C42", silver="#C4CBD2",
           frame="#EEF1F3", frame_d="#B8C2C8", lens="#2BB0A4", lens_l="#A8EEE2", strap="#8A949C")


def _stairs(P, plane, a0, a1, z0, z1, w, col, n=4, k=0.5, desc=1):
    """阶梯折线纹（阶跃的标志）：一条两级高的台阶带，n 级、每级 k 格见方，画成薄片。
    plane = ("x", 面的 x 坐标, 往外的方向)：画在 ±X 侧面，台阶沿 y 走；("y", 面的 y 坐标, 方向)：画在正 / 背面，沿 x 走。
    a0..a1：沿面方向的范围（台阶从 a0 那头起，desc = 1 往下走）；z0..z1：最高一级的上沿 z1、整条带不低于 z0。"""
    ax, pos, sg = plane
    t0, t1 = (pos, pos + 0.08 * sg) if sg > 0 else (pos - 0.08, pos)
    step = (a1 - a0) / n
    for i in range(n):
        u0, u1 = a0 + step * i, a0 + step * (i + 1)
        u0, u1 = min(u0, u1), max(u0, u1)
        zt = z1 - k * i * desc
        zb = max(z0, zt - 2 * k)
        if zt <= zb:
            continue
        if ax == "x":
            P.slab(t0, t1, u0, u1, zb, zt, col)
        else:
            P.slab(u0, u1, t0, t1, zb, zt, col)


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # ---- 黑百褶短裙（z 3..5，裙底一圈白衬边）+ 腰带（银扣、两枚三角坠、-X 一根青色垂带）
    B.box(-3, 3, -2, 3, 3, 4, c["ink"]).chamfer(-3, 3, -2, 3, 3, 4)
    B.box(-2, 2, -1, 2, 4, 5, c["ink"])
    B.box(-3, 3, -1, 3, 4, 5, c["ink"]).chamfer(-3, 3, -1, 3, 4, 5)
    for x in range(-2, 2):
        if x % 2 == 0:
            B.faces(x, x + 1, -2, -1, 3, 4, FRONT, c["ink_l"])
    for y in range(-1, 2):
        if y % 2 == 0:
            B.faces(2, 3, y, y + 1, 3, 4, PX, c["ink_l"]).faces(-3, -2, y, y + 1, 3, 4, NX, c["ink_l"])
    B.slab(-2.07, 2.07, -2.07, 3.07, 2.78, 3.0, c["white"]).slab(-3.07, 3.07, -1.07, 2.07, 2.78, 3.0, c["white"])
    B.slab(-2.1, 2.1, -1.12, 2.1, 4.68, 5.0, c["ink_l"])                  # 腰带
    B.slab(-0.35, 0.35, -1.2, -1.06, 4.62, 5.06, c["silver"])
    for cx in (-1.25, 1.35):                                              # 银色三角坠（三层收窄的薄片）
        B.slab(cx - 0.06, cx + 0.06, -1.18, -1.06, 4.2, 4.68, c["silver"])
        for j, (w, z) in enumerate(((0.36, 3.95), (0.24, 3.78), (0.12, 3.61))):
            B.slab(cx - w, cx + w, -2.2 if z < 4 else -1.2, -2.08 if z < 4 else -1.06, z, z + 0.2, c["silver"])
    B.slab(-2.3, -1.9, -1.2, -1.06, 2.6, 4.7, c["teal"])                  # -X 青色垂带（金属尾片）
    B.slab(-2.35, -1.85, -1.22, -1.04, 2.3, 2.6, c["silver"])
    # ---- 上身：露腰 + 黑运动短背心 + 白短款运动外套（敞怀、高立领、阶梯纹）
    B.box(-2, 2, -1, 2, 5, 9, c["white"])
    B.faces(-1, 1, -1, 0, 5, 6, FRONT, M.skin)                            # 露腰
    B.faces(-1, 1, -1, 0, 6, 8, FRONT, c["ink"])                          # 黑运动短背心
    B.faces(-1, 1, -1, 0, 8, 9, FRONT, M.skin)
    B.slab(-0.95, 0.95, -1.1, -0.98, 6.0, 6.18, c["ink_l"])               # 背心下沿
    B.slab(-0.25, 0.25, -1.1, -0.98, 7.3, 7.8, c["ink_l"])                # 背心前的镂空
    B.slab(-1.06, -0.92, -1.12, -0.98, 5.0, 9.0, c["silver"]).slab(0.92, 1.06, -1.12, -0.98, 5.0, 9.0, c["silver"])   # 拉链边
    B.slab(-0.95, 0.95, -1.14, -1.0, 8.55, 8.75, c["ink"])                # 胸前背带（横）+ 银环
    B.slab(-0.82, -0.62, -1.14, -1.0, 7.9, 9.0, c["ink"]).slab(0.62, 0.82, -1.14, -1.0, 7.9, 9.0, c["ink"])
    B.slab(-0.2, 0.2, -1.2, -1.08, 8.45, 8.85, c["silver"])
    B.slab(-2.07, 2.07, -1.07, 2.07, 5.0, 5.22, c["white_d"])             # 外套下摆
    B.slab(-2.1, -0.95, -1.1, 2.1, 8.9, 9.7, c["white"])                  # 高立领（前面敞开）
    B.slab(0.95, 2.1, -1.1, 2.1, 8.9, 9.7, c["white"])
    B.slab(-2.1, 2.1, 1.9, 2.1, 8.9, 9.7, c["white"])
    B.slab(-2.12, 2.12, -1.12, 2.12, 9.45, 9.6, c["white_d"])
    _stairs(B, ("y", -1.0, -1), -2.0, -1.0, 5.25, 7.4, 0, c["teal"], n=2, k=0.5)        # 前襟 -X 片的阶梯纹
    _stairs(B, ("y", 2.0, 1), -2.0, 2.0, 5.4, 8.2, 0, c["teal"], n=5, k=0.5)            # 背后一道大阶梯
    # ---- 手臂：宽松白袖（上臂鼓）+ 外侧、正面阶梯纹，白袖口一道青边，青色露指手套
    VF.arms(M, c["white"], hand=c["teal_d"], cuff=c["white_d"], knuckle=M.skin)
    for nm, sg in (("armA", 1), ("armB", -1)):
        P = M.parts[nm]
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.16, x0 + 2.16, -1.16, 1.16, hz - 2.0, hz - 0.2, c["white"])
        xo = x0 + 2 if sg > 0 else x0
        _stairs(P, ("x", xo + 0.16 * sg, sg), 1.16, -1.16, hz - 2.95, hz - 0.35, 0, c["teal"], n=4, k=0.55)
        _stairs(P, ("y", -1.16, -1), x0 + (2.0 if sg > 0 else 0.0), x0 + (0.0 if sg > 0 else 2.0), hz - 2.95, hz - 0.6,
                0, c["teal"], n=3, k=0.55)
        P.slab(x0 - 0.07, x0 + 2.07, -1.07, 1.07, hz - 2.25, hz - 2.05, c["teal"])
        P.slab(x0 - 0.06, x0 + 2.06, -1.06, 1.06, hz - 3.45, hz - 3.2, c["teal_l"])   # 手腕缠带
    # ---- 腿：黑中筒袜 + 白高帮球鞋（青鞋底、侧面青色阶梯纹、白鞋带）
    VF.legs(M, M.skin, c["white"], shoe_h=2, sole=c["teal_d"], sock=c["ink"], sock_h=1)
    for P, sg in ((M.parts["footA"], 1), (M.parts["footB"], -1)):
        x0 = min(k[0] for k in P.vox)
        xo = x0 + 2 if sg > 0 else x0
        _stairs(P, ("x", xo + 0.02 * sg, sg), 0.9, -1.9, 0.3, 1.75, 0, c["teal"], n=4, k=0.38)
        P.slab(x0 + 0.45, x0 + 1.55, -1.12, -0.98, 1.05, 1.9, c["white_d"])     # 鞋舌 + 鞋带
        for z in (1.2, 1.5):
            P.slab(x0 + 0.4, x0 + 1.6, -1.16, -1.06, z, z + 0.12, c["white"])
        P.slab(x0 + 0.4, x0 + 1.6, -2.1, -1.96, 0.45, 0.6, c["white_d"])
        P.slab(x0 - 0.07, x0 + 2.07, -1.07, 1.07, 1.88, 2.05, c["teal"])        # 鞋口一圈青
        P.faces(x0, x0 + 2, -2, -1, 0, 1, FRONT, c["white_d"])
    # ---- 头：墨青长鬓 + 刘海，头顶护目镜（白框、青镜片、灰绑带）
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, 0, 1, 2), bangs2=(-3, -1, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 2, z1=hz + 4, tip=c["hair_m"])
    H.tint(-4, 4, -3, 4, hz, hz + 2, c["hair_d"], only=c["hair"])          # 脸侧往下暗一号
    H.put(-1, 1, hz + 7, c["hair"]).put(1, 0, hz + 7, c["hair"])
    H.box(-3, 3, -4, -3, hz + 5, hz + 7, c["frame"])                       # 护目镜
    H.box(-3, 3, -3, -2, hz + 6, hz + 7, c["frame"])
    H.faces(-3, 3, -4, -2, hz + 6, hz + 7, TOP, c["frame_d"])
    for a in (-2.85, 0.35):
        H.slab(a, a + 2.5, -4.1, -3.96, hz + 5.22, hz + 6.78, c["lens"])
        H.slab(a + 0.3, a + 0.9, -4.14, -4.08, hz + 6.0, hz + 6.55, c["lens_l"])
        H.slab(a + 1.5, a + 2.1, -4.14, -4.08, hz + 5.35, hz + 5.6, c["lens_l"])
    H.slab(-0.3, 0.3, -4.12, -3.96, hz + 5.5, hz + 6.4, c["frame_d"])
    for (y, z) in ((-1, 3), (-1, 4), (1, 2), (1, 3)):                          # 侧面两道亮发丝（不然像头盔）
        H.face(3, y, hz + z, PX, c["hair_hi"]).face(-4, y, hz + z, NX, c["hair_hi"])
    H.faces(-3, 3, -2, 3, hz + 6, hz + 7, TOP, c["hair_hi"])
    H.faces(-2, 2, -1, 2, hz + 6, hz + 7, TOP, c["hair"])
    # 高马尾根（头顶偏后，比头顶高一格）
    H.box(-1, 2, 2, 5, hz + 6, hz + 8, c["hair"])
    H.put(0, 3, hz + 8, c["hair"])
    # 超长马尾（hairback，会甩）：从马尾根往后、往下垂到大腿，中间鼓、发梢收尖，墨青 → 薄荷青
    P = M.part("hairback", (0.5, 5.0, hz + 7.0))
    rows = []
    for z in range(2, hz + 8):
        if z >= hz + 5:
            x0, x1, y0, y1 = -1, 2, 5, 7
        elif z >= 6:
            x0, x1, y0 = -2, 3, 5
            y1 = 8 if z <= hz + 1 else 7
        elif z >= 4:
            x0, x1, y0, y1 = -1, 2, 5, 7
        else:
            x0, x1, y0, y1 = 0, 2, 5, 6
        if z >= hz + 6:
            col = c["hair_d"]
        elif z >= 8:
            col = c["hair"]
        elif z >= 5:
            col = c["hair_m"]
        else:
            col = c["tip"] if z >= 3 else c["tip_l"]
        P.box(x0, x1, y0, y1, z, z + 1, col)
        rows.append((z, x0, x1, y0, y1))
    for (z, x0, x1, y0, y1) in rows:                                       # 发丝：背面隔列一道亮，侧面隔几排一道亮
        for x in range(x0, x1):
            if (x - x0) % 2 == 1 and 4 <= z <= hz + 4:
                P.face(x, y1 - 1, z, BACK, c["hair_hi"] if z >= 8 else c["tip"])
        if z % 3 == 0 and 4 <= z <= hz + 3:
            P.face(x1 - 1, y0, z, PX, c["hair_hi"]).face(x0, y0, z, NX, c["hair_hi"])
    # 马尾根的青白格纹缎带：绕一圈（背面格纹）+ -X 侧一个蝴蝶结、两根带尾
    zr = hz + 5.9
    for i in range(6):
        for j in range(2):
            col = c["teal"] if (i + j) % 2 == 0 else c["white"]
            P.slab(-1.0 + i * 0.5, -0.5 + i * 0.5, 7.0, 7.12, zr + j * 0.5, zr + 0.5 + j * 0.5, col)
    P.slab(-1.12, -1.0, 5.0, 7.0, zr, zr + 1.0, c["teal"]).slab(2.0, 2.12, 5.0, 7.0, zr, zr + 1.0, c["teal"])
    P.slab(-2.3, -1.1, 5.2, 5.85, zr - 0.25, zr + 1.25, c["teal"]).slab(-2.3, -1.1, 6.2, 6.85, zr - 0.25, zr + 1.25, c["white"])
    P.slab(-2.42, -1.1, 5.8, 6.25, zr + 0.2, zr + 0.8, c["teal_d"])
    P.slab(-1.9, -1.7, 5.85, 6.1, zr - 3.0, zr + 0.2, c["teal"]).slab(-1.55, -1.35, 6.3, 6.55, zr - 2.2, zr + 0.2, c["white"])
    M.hair_swing = 0.9
    VF.face(M, eye="#2FA39A", lash="#163C40", brow=c["hair_d"])
    VF.long_legs(M, 2)
    hz = M.hz
    # 腿加长以后（最终坐标）：裙下露一截黑骑行短裤，+X 大腿一圈黑腿环（银扣）
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.08, x0 + 2.08, -1.08, 1.08, 4.4, 5.0, c["ink"])
    A = M.parts["footA"]
    A.slab(-0.07, 2.07, -1.07, 1.07, 3.75, 3.98, c["ink"])
    A.slab(2.0, 2.14, -0.3, 0.3, 3.7, 4.03, c["silver"])
    team_scarf(M, team)
    M.pal = c
    return M
