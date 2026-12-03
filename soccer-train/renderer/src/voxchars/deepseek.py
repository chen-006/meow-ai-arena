# -*- coding: utf-8 -*-
"""DeepSeek（正式形象 v2）：宝蓝 → 天青渐变的大波浪长发、一根呆毛，头侧一枚蓝白小鲸鱼发夹，两侧横着一对浅青鲸鳍耳，
身后一条上翘分叉的大鲸尾（宝蓝背、白肚）；白色水手衬衫 + 宝蓝波浪边水手小披肩（胸前一颗橙海星），
深藏青高腰花苞灯笼短裤，白中筒袜、藏青乐福鞋；腰侧斜挎一只白米饭团小包。
第 13 集格斗身材（voxfight）：泡泡短袖露小臂、背带、斜挎带；脸两侧补卷鬓。"""
from voxkit import Model, head, team_scarf, FRONT, BACK, TOP, PX, NX
import voxfight as VF

KEY = "deepseek"
LABEL = "DeepSeek"
COLOR = "#1B4FD8"
NOTES = ("宝蓝", ["宝蓝渐天青长发 · 鲸鱼发夹", "鲸鳍耳 · 上翘鲸尾", "水手披肩 · 灯笼短裤"])
PAL = dict(hair="#1F52DC", mid="#2C7FEA", tip="#45C2F5", hi="#5C86FF", fin="#5CC6F2", fin_d="#2E8FD8",
           whale="#1F52DC", belly="#F5F8FC", white="#F5F8FC", navy="#172B5C", orange="#FF8A2B", nori="#1E2228",
           gold="#E2B44A", rice="#FFFFFF")


def build(team=None):
    c = PAL
    M = Model(KEY, hz=9)
    VF.fighter(M)
    hz = M.hz
    B = M.part("body")
    # 花苞灯笼短裤（鼓出去，裤口两道白线）
    B.box(-3, 3, -2, 3, 3, 5, c["navy"]).chamfer(-3, 3, -2, 3, 3, 5)
    B.slab(-2.6, 2.6, -2.07, 3.07, 3.0, 3.2, c["white"])
    B.slab(-2.6, 2.6, -2.07, 3.07, 3.38, 3.52, c["white"])
    B.box(-2, 2, -1, 2, 5, 6, c["navy"])                                  # 高腰
    B.slab(-1.75, -1.25, -1.1, -0.98, 5.3, 5.75, c["white"]).slab(1.25, 1.75, -1.1, -0.98, 5.3, 5.75, c["white"])  # 腰扣
    # 白水手衬衫 + 背带 + 宝蓝水手小披肩
    B.box(-2, 2, -1, 2, 6, 9, c["white"])
    B.faces(-2, -1, -1, 0, 6, 8, FRONT, c["navy"]).faces(1, 2, -1, 0, 6, 8, FRONT, c["navy"])     # 背带
    B.faces(-2, -1, 1, 2, 6, 8, BACK, c["navy"]).faces(1, 2, 1, 2, 6, 8, BACK, c["navy"])
    B.box(-2, 2, 2, 3, 7, 9, c["hair"])                                   # 水手领背后的方领
    B.slab(-2.07, 2.07, 2.93, 3.07, 7.0, 7.18, c["white"])                # 领边白线
    B.faces(-2, 2, -1, 0, 8, 9, FRONT, c["hair"])                         # 胸前的 V 领
    B.faces(-1, 1, -1, 0, 8, 9, FRONT, c["white"])
    B.slab(-0.62, 0.62, -1.24, -0.98, 7.3, 8.1, c["hair"])                # 领巾结
    B.slab(-0.32, 0.32, -1.32, -1.2, 7.45, 7.95, c["orange"])             # 橙海星
    B.slab(-0.12, 0.12, -1.32, -1.2, 7.25, 8.15, c["orange"])
    # 白米饭团斜挎包（+X 腰侧，挂在手下面）+ 斜挎带
    B.box(3, 5, 1, 3, 3, 5, c["rice"])                                    # 饭团：+X 腰侧偏后（手臂垂下来也不打架）
    B.cut(4, 5, 1, 3, 4, 5)
    B.faces(3, 5, 1, 3, 3, 4, PX, c["nori"]).faces(3, 5, 1, 3, 3, 4, BACK, c["nori"]).faces(3, 5, 1, 3, 3, 4, FRONT, c["nori"])
    for k in range(5):                                                    # 斜挎带：从 -X 肩斜到 +X 腰
        x = -1.9 + k * 0.95
        z = 8.6 - k * 0.8
        B.slab(x, x + 0.95, -1.12, -0.98, z - 0.3, z, c["navy"])
    # 腿：白中筒袜（小蓝鲸）+ 藏青乐福鞋（金扣）
    VF.legs(M, M.skin, c["navy"], sock=c["white"], sock_h=2, sole=c["nori"])
    for P in (M.parts["footA"], M.parts["footB"]):
        x0 = min(k[0] for k in P.vox)
        P.slab(x0 + 0.5, x0 + 1.5, -2.12, -1.98, 0.45, 0.72, c["gold"])
        P.slab(x0 + 0.45, x0 + 1.55, -1.1, -0.98, 1.35, 1.8, c["hair"])   # 袜子上的小蓝鲸
    # 手臂：白泡泡短袖（宝蓝袖口）、小臂露出来
    VF.arms(M, M.skin, cuff=M.skin, shoulder=c["white"])
    for P in (M.parts["armA"], M.parts["armB"]):
        x0 = min(k[0] for k in P.vox)
        P.box(x0, x0 + 2, -1, 1, hz - 2, hz - 1, c["hair"])
        P.slab(x0 - 0.18, x0 + 2.18, -1.18, 1.18, hz - 1.0, hz - 0.1, c["white"])   # 泡泡袖鼓起来
    # 头
    H = head(M, c["hair"], c["hi"], bangs=(-3, -2, 0, 2), bangs2=(-3, 2))
    VF.sidelocks(M, c["hair"], z0=hz - 3, z1=hz + 4)
    H.tint(-4, 4, -3, 4, hz, hz + 2, c["mid"], only=c["hair"])            # 发色往下渐浅
    H.tint(-4, 4, -3, 4, hz - 3, hz, c["mid"], only=c["hair"])
    H.tint(-4, 4, -3, 4, hz - 3, hz - 2, c["tip"], only=c["mid"])
    H.cut(3, 4, -2, -1, hz - 3, hz - 2).cut(-4, -3, -2, -1, hz - 3, hz - 2)   # 卷鬓的尾巴往里卷
    H.put(0, 0, hz + 7, c["hair"]).put(1, 0, hz + 8, c["hair"]).put(1, 1, hz + 9, c["hi"])   # 呆毛
    H.box(2, 4, -4, -3, hz + 5, hz + 6, c["whale"])                       # 小鲸鱼发夹（头侧，只有一枚）
    H.put(3, -4, hz + 6, c["fin"])
    H.face(2, -4, hz + 5, FRONT, c["belly"])
    for sg in (1, -1):                                                    # 鲸鳍耳：横着往外伸，尖朝后上
        def X(x):
            return x if sg > 0 else -x - 1
        for y in (-1, 0, 1):
            H.put(X(4), y, hz + 3, c["fin"])
        H.put(X(5), 0, hz + 3, c["fin"]).put(X(5), 1, hz + 3, c["fin"]).put(X(5), 1, hz + 4, c["fin_d"])
        H.put(X(6), 1, hz + 4, c["fin_d"]).put(X(6), 2, hz + 4, c["fin_d"])
    VF.hair_long(M, c["hair"], -5, 5, z0=3, z1=hz + 2, wavy=True, tip=c["tip"], tip_rows=2, shade=c["mid"],
                 shade_rows=2, strands=c["mid"])
    T = M.part("tail", (0, 3, 5.5))                                       # 鲸尾：从腰后伸向 +X 一侧、往上翘、末端分叉
    T.box(0, 4, 3, 5, 5, 6, c["whale"])
    T.box(3, 6, 4, 6, 5, 7, c["whale"])
    T.box(5, 7, 4, 6, 7, 10, c["whale"])
    T.faces(0, 7, 3, 6, 5, 6, 5, c["belly"])                              # 肚皮白（底面）
    T.faces(5, 7, 4, 5, 7, 10, FRONT, c["belly"])
    T.box(4, 8, 4, 6, 10, 11, c["whale"])                                 # 分叉的尾鳍
    T.put(3, 4, 11, c["whale"]).put(3, 5, 11, c["whale"]).put(8, 4, 11, c["whale"]).put(8, 5, 11, c["whale"])
    T.faces(4, 8, 4, 5, 10, 11, FRONT, c["belly"])
    M.tail_rest = 0.0
    VF.face(M, eye="#1E4FD0", lash="#14235A", brow=c["hair"])
    VF.long_legs(M, 1)
    team_scarf(M, team)
    M.pal = c
    return M
