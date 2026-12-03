# -*- coding: utf-8 -*-
"""GLM（正式形象 v2）：墨蓝黑微乱长发（到臀）、一根大弯钩呆毛，头侧一枚黑底白字的方形 Z 发夹，另一侧两颗冰蓝小星发卡；
敞怀过膝白大褂（萌袖），里面深炭黑落肩毛衣短装、胸前挂门禁卡（冰蓝进度条），黑半筒袜、黑面白绒边毛绒拖鞋；
手里端一只白马克杯。
第 13 集格斗身材（voxfight）：大褂敞口、口袋、挂绳门禁卡、萌袖口；马克杯小一号、拿在 -X 那只手里。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "glm"
LABEL = "GLM"
COLOR = "#8892A8"
NOTES = ("石板灰", ["墨蓝黑微乱长发 · 呆毛", "方形 Z 发夹 · 冰蓝星卡", "敞怀白大褂 · 黑毛衣 · 拖鞋"])
PAL = dict(hair="#1E2230", hair_hi="#3A4562", coat="#F0F3F8", coat_d="#C9D1DE", knit="#23262F", sock="#1E212B",
           ice="#7DD3FC", logo="#15161C", white="#FFFFFF", mug="#FAFAFA", knit_l="#343846", cord="#3A4258")


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # 深炭黑毛衣短装（到大腿）+ 高领
    B.box(-2, 2, -1, 2, 3, 9, c["knit"])
    for z in range(3, 9):                                                 # 毛衣的竖纹
        B.face(-1, -1, z, FRONT, c["knit_l"]).face(0, -1, z, FRONT, c["knit"])
    B.slab(-1.0, 1.0, -1.16, 1.0, 8.5, 9.1, c["knit"])                     # 高领
    # 敞怀白大褂：上身罩住、下摆到膝盖、前面敞开
    B.box(-2, 2, -1, 3, 4, 9, c["coat"])
    B.tint(-1, 1, -1, 0, 3, 9, c["knit"])                                 # 敞口里露毛衣
    B.box(-3, 3, -1, 3, 2, 4, c["coat"]).chamfer(-3, 3, -1, 3, 2, 4)      # 下摆
    B.cut(-1, 1, -1, 0, 2, 4)
    B.box(-1, 1, 0, 1, 3, 4, c["knit"])
    B.faces(-2, -1, -1, 0, 4, 9, FRONT, c["coat_d"]).faces(1, 2, -1, 0, 4, 9, FRONT, c["coat_d"])   # 翻领
    B.faces(-3, -2, -1, 0, 2, 4, FRONT, c["coat_d"]).faces(2, 3, -1, 0, 2, 4, FRONT, c["coat_d"])
    B.slab(-2.8, -1.6, -1.14, -0.98, 3.0, 3.18, c["coat_d"]).slab(1.6, 2.8, -1.14, -0.98, 3.0, 3.18, c["coat_d"])   # 口袋
    B.slab(-2.65, -2.35, -1.2, -0.98, 3.1, 3.9, c["ice"])                 # 口袋里插的冰蓝笔
    B.slab(-1.3, -1.0, -1.1, -0.98, 6.2, 8.9, c["cord"]).slab(1.0, 1.3, -1.1, -0.98, 6.2, 8.9, c["cord"])   # 挂绳
    B.slab(-1.15, 1.15, -1.24, -1.0, 5.0, 6.4, c["white"])                # 门禁卡
    B.slab(-0.85, 0.55, -1.3, -1.2, 5.3, 5.62, c["ice"])                  # 冰蓝进度条
    B.slab(-0.85, 0.85, -1.3, -1.2, 5.85, 6.1, c["logo"])
    # 腿：黑半筒袜 + 黑面拖鞋（一圈白绒边）
    VF.legs(M, M.skin, c["sock"], sock=c["sock"], sock_h=2, sole=c["white"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.25, x0 + 2.25, -2.25, 1.25, 0.5, 0.95, c["white"])
        P.slab(x0 + 0.6, x0 + 1.4, -2.4, -2.1, 0.55, 0.9, c["white"])     # 绒球
    # 手臂：白大褂袖（萌袖口罩住半个拳头）
    VF.arms(M, c["coat"], cuff=c["coat"])
    for P in (M.parts["armA"], M.parts["armB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 - 0.15, x0 + 2.15, -1.15, 1.15, hz - 4.4, hz - 3.0, c["coat"])
        P.faces(x0, x0 + 2, -1, 1, hz - 3, hz - 2, NX if x0 < 0 else PX, c["coat_d"])
    A = M.parts["armB"]                                                   # 白马克杯（-X 那只手）
    zf = hz - 5
    A.box(-5, -4, -1, 1, zf, zf + 2, c["mug"])
    A.slab(-5.0, -4.0, -1.0, 1.0, zf + 1.75, zf + 2.02, "#6B4A32")        # 咖啡
    A.slab(-5.35, -5.0, -0.3, 0.3, zf + 0.4, zf + 1.6, c["mug"])          # 杯把
    # 头
    H = head(M, c["hair"], c["hair_hi"], bangs=(-3, -2, -1, 1, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 2, z1=hz + 4)
    H.cut(3, 4, -2, -1, hz - 2, hz - 1).cut(-4, -3, -3, -2, hz - 2, hz - 1)   # 鬓角乱一点
    H.boxm(4, 5, -1, 3, hz - 1, hz + 3, c["hair"])                        # 两侧蓬乱的头发
    H.cut(4, 5, 2, 3, hz - 1, hz).cut(-5, -4, -1, 0, hz - 1, hz)
    H.put(4, 0, hz + 3, c["hair"]).put(-5, 1, hz + 4, c["hair"]).put(-5, 2, hz + 3, c["hair"])   # 翘起来的乱发
    H.put(0, 0, hz + 7, c["hair"]).put(0, 0, hz + 8, c["hair"]).put(1, 0, hz + 9, c["hair"])   # 大弯钩呆毛
    H.put(2, 0, hz + 9, c["hair"]).put(2, 0, hz + 8, c["hair_hi"])
    H.box(2, 4, -4, -3, hz + 5, hz + 7, c["logo"])                        # 方形 Z 发夹（头侧，只有一枚）
    H.slab(2.2, 3.8, -4.12, -3.95, hz + 6.55, hz + 6.75, c["white"])      # Z：上横、斜、下横
    H.slab(2.2, 3.8, -4.12, -3.95, hz + 5.25, hz + 5.45, c["white"])
    for k in range(3):                                                    # Z 的斜笔：三节台阶
        H.slab(3.3 - k * 0.42, 3.72 - k * 0.42, -4.12, -3.95, hz + 6.15 - k * 0.36, hz + 6.55 - k * 0.36, c["white"])
    H.put(-3, -4, hz + 5, c["ice"]).put(-2, -4, hz + 4, c["ice"])         # 另一侧两颗冰蓝小星
    VF.hair_long(M, c["hair"], -5, 5, z0=3, wavy=True, strands=c["hair_hi"])
    VF.face(M, eye="#4A5470", lash="#1A1E2A", brow=c["hair"])
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    return M
