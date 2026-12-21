# -*- coding: utf-8 -*-
"""成片逐帧时间表（纯 Python）：每帧对应的游戏时刻、开场、顿帧、大招切立绘、KO 慢放、镜头、震屏、压暗。
成片 30 帧 / 秒，游戏 30 步 / 秒，平时一帧一步。第二轮（11-30）起全部从事件推出来（不再写死步数），1～4 人通用。"""
import math

import numpy as np

LENS = 38.0
SENSOR = 36.0
HFOV = 2 * math.atan(SENSOR / 2 / LENS)
PITCH = 5.0
ASPECT = 16 / 9.0
# 命中顿帧（帧）：按分量
STOP = dict(light=3, kick=5, heavy=7, launcher=6, smash=8, throw=6, wave=4, boom=7, super=4, beam=1)
STOP_BLOCK = 3
SHAKE = dict(light=0.35, kick=0.6, heavy=1.1, launcher=0.9, smash=1.5, throw=1.0, wave=0.7, boom=1.6, super=1.0, beam=0.4)
CUTIN = 38            # 大招切立绘的帧数（游戏冻结）
INTRO = 26            # 开场冻结几帧（"开打"字样）
PRE4 = 64             # 第七轮：四人局开打前的亮相镜头（从左到右逐个人近景、每人约半秒 → 拉开到全景），之后才是 INTRO 的"开打"
FIGHTER_H = 1.7
KO_STOP = 12          # 终结一击的顿帧
KO_SLOW = (4, 24, 0.3)       # 终结一击：前 4 步到后 24 步按 0.3 倍速
KO_SLOW_MID = (2, 8, 0.45)   # 四人局中途出局
TAIL = 92             # 终结一击之后再放多少步（游戏步）
TAIL_WIN = 126        # 第八轮：有胜利台词时
# 第三轮镜头：CAM_MODE "all" = 框住所有在场的人（用户 11-30 的要求）；"hot" = 第二轮的"跟最热的那一堆人"
CAM_MODE = "all"
W_MIN_2 = 7.6         # 一对一最近：画面宽 7.6 米 → 画面高 4.3 米，1.8 米的人占约 42%
W_MIN_4 = 8.6         # 四人局最近
PAD_X = 1.9           # 左右各留（出招、击退的余地）
PAD_TOP = 0.75        # 头顶留
PAD_BOT = 0.55        # 脚下留
WALL_PAD = 0.9        # 第四轮：结界收缩后画面最多带进墙外几米
W_TIGHT = 6.2         # 墙很窄时最近可以推到的画面宽


def ease(u):
    u = max(0.0, min(1.0, u))
    return u * u * (3 - 2 * u)


# ---------------------------------------------------------------- 第八轮（12-16）：接口 v2 的多人 / 组队 / Boss
# 信息栏排法（compose13 和镜头共用）：duel 一对一（原样）、quad 3～4 人混战（原样）、
# row 5～6 人混战 / 所有组队局（顶上一排小卡，同队挨着）、boss（顶上一排：挑战者小卡分两边，中间一块大 Boss 血条）
def layout_of(m):
    n = len(m.fighters)
    if getattr(m, "boss", -1) is not None and getattr(m, "boss", -1) >= 0:
        return "boss"
    if n <= 2:
        return "duel"
    if m.team_mode():
        return "row"
    return "quad" if n <= 4 else "row"


# 信息栏占画面顶上多高（比例）：新排法的镜头把这一条让出来，人不钻到信息栏底下；原有的一对一 / 四人不动
HUD_RESERVE = {"duel": 0.0, "quad": 0.0, "row": 0.095, "boss": 0.105}
# 新排法的上下留白（米）：王冠庭院高 11 米，镜头九成时间是"上下装不下"，留白收一点人就大一点；原有排法仍用 PAD_TOP / PAD_BOT
PAD_TOP_ROW, PAD_BOT_ROW = 0.6, 0.45
BOSS_SCALE = 1.15     # Boss 的体素小人放大（render13 用；镜头头顶多留一点）
# 队伍颜色（信息栏卡边、名牌、脚下光圈、气泡名签共用）：组队按队号第一次出现的顺序取；Boss 局 Boss 绯红、挑战者蓝
TEAM_HEX = ["#E8483E", "#3C88FF", "#F2B42C", "#2FBF78", "#A85CFF", "#E8E8EE"]
TEAM_CN = ["红队", "蓝队", "金队", "绿队", "紫队", "白队"]
BOSS_HEX, CHAL_HEX = "#C0285E", "#3C88FF"


def team_hex(m, k):
    """第 k 个人的队伍颜色（hex）；不是组队局返回 None。"""
    if not m.team_mode():
        return None
    b = getattr(m, "boss", -1)
    if b is not None and b >= 0:
        return BOSS_HEX if k == b else CHAL_HEX
    tids = m.team_ids()
    return TEAM_HEX[tids.index(m.team_of(k)) % len(TEAM_HEX)]


def team_label(m, t):
    """队号 → 显示的队名。"""
    b = getattr(m, "boss", -1)
    if b is not None and b >= 0:
        return "Boss" if t == m.team_of(b) else "挑战者"
    tids = m.team_ids()
    return TEAM_CN[tids.index(t) % len(TEAM_CN)] if t in tids else "队伍 %d" % t
INTRO_SEG = 14        # 5～6 人 / 组队开场亮相：每人几帧
BOSS_HOLD = 66        # Boss 亮相停几帧
PULL = 24             # 亮相完拉开到全景
# 12-16 美化（比武大会）：开场每人一张名号卡（FIGHT_JIANGHU=1，默认开）——一对一也有亮相；每人停够读名号和兵器
J_SEG_DUEL = 50       # 一对一每人几帧
J_SEG_MULTI = 36      # 3～6 人 / 组队每人几帧
J_SEG_BOSS = 30       # Boss 局挑战者每人几帧（Boss 仍是 BOSS_HOLD）
# 12-16 美化：KO 收尾——慢放里镜头从两人之间推到挨打的人身上（宽 7.4 → 5.2 米），终结一击的顿帧里再猛推一下
KO_W0, KO_W1 = 7.4, 5.2
KO_PUNCH = 0.84       # 终结一击顿帧第一帧的画面宽倍数（之后 10 帧弹回）
# 读秒判胜：时间到 → 判定板（按剩余体力）→ 获胜。判定板放 JUDGE 步再出获胜画面（原来 45 步）
JUDGE = 96
TAIL_JUDGE = JUDGE + 110
# 胜者镜头：单人赢 → 慢慢推近（7.0 → 5.0 米），人放在画面中间偏上，下面留给胜利句字幕
WIN_W0, WIN_W1, WIN_PUSH = 7.4, 5.8, 80      # 12-18：原 7.0 → 5.0，推得太近
TALL = {"mask_rain": 1.12, "rain_open": 1.12}       # 12-18：头顶有高髻 + 背后伞柄的，获胜镜头再宽一成，不顶到信息栏


def jianghu_on():
    import os
    return os.environ.get("FIGHT_JIANGHU", "1") != "0"


class Timeline:
    def __init__(self, m):
        import os
        self.m = m
        self.g38_plan = None
        if os.environ.get("FIGHT_G38_PLAN"):
            import g38_director
            if g38_director.build_timeline(self, m):
                return
        kos = [e for e in m.events if e["type"] == "ko"]
        self.final_ko = None
        if kos and m.end_step is not None and kos[-1]["s"] >= m.end_step - 2:
            self.final_ko = kos[-1]
        self.mid_kos = [e for e in kos if e is not self.final_ko]
        last_s = m.n - 1
        # 第八轮：有胜利台词时终局多放一会儿（获胜画面出来 10 帧后弹气泡，要停够 60 步）
        tail = TAIL_WIN if any(d["trig"] == "WIN" for d in getattr(m, "says", [])) else TAIL
        if self.final_ko is not None:
            last_s = min(m.n - 1, self.final_ko["s"] + tail)
        # 12-01：时间到（没有终结一击）也收尾：时间到之后放 TAIL 步，"时间到"横幅 → 获胜 / 平局
        tes = [e for e in m.events if e["type"] == "time"]
        self.time_e = tes[0] if (tes and self.final_ko is None) else None
        if self.time_e is not None:
            last_s = min(m.n - 1, self.time_e["s"] + (TAIL_JUDGE if tail == TAIL_WIN else JUDGE + 70))   # 12-16：中间多一块判定板
        freeze = {}
        last_hit = {}
        # 第八轮：样片剪掉的游戏步区间里的事件不画（特效、横幅、切立绘都跳过）
        self.cuts = sorted(getattr(m, "cuts", []) or [])

        def in_cut(s):
            return any(a <= s < b for (a, b) in self.cuts)
        for e in m.events:
            e["cut"] = in_cut(e["s"])
        kos = [e for e in kos if not e["cut"]]
        self.mid_kos = [e for e in self.mid_kos if not e["cut"]]
        self.layout = layout_of(m)
        self.hud_res = HUD_RESERVE.get(self.layout, 0.0)
        self.supers = [e for e in m.events if e["type"] == "super" and not e["cut"]]
        for e in m.events:
            k = None
            if e["cut"]:
                continue
            if e["type"] == "hit":
                k = STOP.get(e.get("kind"), 3)
                lh = last_hit.get(e["vic"])
                if lh is not None and e["s"] - lh < 20:
                    k = max(2, k - 2)
                last_hit[e["vic"]] = e["s"]
                if any(ko["who"] == e["vic"] and 0 <= ko["s"] - e["s"] <= 1 for ko in kos):
                    k = KO_STOP if ko_is_final(self, e) else 8
            elif e["type"] == "block":
                k = STOP_BLOCK
            elif e["type"] == "throw":
                k = 5
            elif e["type"] == "counter":
                k = 6
            if k:
                key = e["s"]
                if key not in freeze or freeze[key][1] < k:
                    freeze[key] = ("hit", k, None)
        for j, e in enumerate(self.supers):
            freeze[e["s"] + 1] = ("super", CUTIN, j)
        slows = []
        if self.final_ko is not None:
            a, b, r = KO_SLOW
            slows.append((self.final_ko["s"] - a, self.final_ko["s"] + b, r))
        for e in self.mid_kos:
            a, b, r = KO_SLOW_MID
            slows.append((e["s"] - a, e["s"] + b, r))
        nf_ = len(m.fighters)
        # 第八轮：5～6 人 / 组队每人 INTRO_SEG 帧；Boss 局挑战者逐个过、最后 Boss 亮相 BOSS_HOLD 帧；原四人局仍是 PRE4
        # 12-16 美化：比武大会开场（jianghu）每人一张名号卡，一对一也亮相，每人停 J_SEG_* 帧
        self.jianghu = jianghu_on()
        if self.jianghu:
            self.seg_len = J_SEG_DUEL if nf_ <= 2 else (J_SEG_BOSS if self.layout == "boss" else J_SEG_MULTI)
        else:
            self.seg_len = INTRO_SEG if self.layout != "boss" else 12
        if self.jianghu and self.layout != "boss":
            self.pre = self.seg_len * nf_ + PULL
        elif nf_ <= 2 and self.layout == "duel":
            self.pre = 0
        elif self.layout == "quad":
            self.pre = PRE4
        elif self.layout == "boss":
            self.pre = self.seg_len * (nf_ - 1) + BOSS_HOLD + PULL
        else:
            self.pre = INTRO_SEG * nf_ + PULL
        self.intro_n = self.pre + INTRO
        self.frames = [dict(gt=0.0, fz="intro", fk=j - self.pre, fn=INTRO, sj=None) for j in range(self.intro_n)]
        g, prev = 0.0, -1.0
        fz_keys = sorted(freeze)
        self.cut_frames = []                 # 剪接后的第一帧（合成在这里画转场）
        while g <= last_s + 1e-6:
            for (a, b) in self.cuts:
                if a <= g < b:
                    self.cut_frames.append((len(self.frames), b - a))
                    g, prev = float(b), float(b) - 1e-6
            for s in fz_keys:
                if prev < s <= g + 1e-6:
                    kind, nf, sj = freeze[s]
                    for j in range(nf):
                        self.frames.append(dict(gt=float(s), fz=kind, fk=j, fn=nf, sj=sj))
            self.frames.append(dict(gt=g, fz=None, fk=0, fn=0, sj=None))
            prev = g
            r = 1.0
            for (a, b, rr) in slows:
                if a <= g < b:
                    r = min(r, rr)
            g += r
        self.n = len(self.frames)
        self._gts = np.array([fr["gt"] for fr in self.frames])
        for e in m.events:
            e["f"] = self.frame_of(e["s"]) if not e["cut"] else -99999
        for d in getattr(m, "says", []):
            d["f"] = self.frame_of(d["s"]) if not in_cut(d["s"]) else -99999
        for p in m.projs:
            p["f0"], p["f1"] = self.frame_of(p["s0"]), self.frame_of(p["s1"])
        # 每个大招：切入的第一帧、冻结结束、起手结束
        self.cut = None
        for j, e in enumerate(self.supers):
            fs = [i for i, fr in enumerate(self.frames) if fr["fz"] == "super" and fr["sj"] == j]
            e["cut0"], e["cut1"] = fs[0], fs[-1] + 1
            e["fire"] = self.frame_of(e["s"] + 1 + e.get("startup", 10))
            if self.cut is None:
                self.cut = fs[0]
        if self.final_ko is not None:
            self.ko_f = self.final_ko["f"]
            self.win_f = self.frame_of(self.final_ko["s"] + KO_SLOW[1] + 18)
        else:
            self.ko_f = self.win_f = None
        self.time_f = None
        self.judge_f = None
        if self.time_e is not None:
            self.time_f = self.frame_of(self.time_e["s"])
            self.judge_f = self.frame_of(self.time_e["s"] + 34)          # 12-16：判定板（时间到大字收起来以后）
            self.win_f = self.frame_of(self.time_e["s"] + JUDGE)
        self._heat()
        self._camera()

    def frame_of(self, s):
        k = int(np.searchsorted(self._gts[self.intro_n:], s - 1e-6)) + self.intro_n
        return min(k, self.n - 1)

    # ------------------------------------------------------------------ 镜头
    def _heat(self):
        """每人每步的"热度"：前后 2 秒内参与过多少交手（命中、被防、投、技能、大招、倒下）。四人局镜头跟最热的那一堆人。"""
        m = self.m
        n, N = len(m.fighters), m.n
        H = np.zeros((n, N))
        for e in m.events:
            who = [e.get(k) for k in ("att", "vic", "who") if e.get(k) is not None and e.get(k) >= 0]
            w = {"hit": 1.0, "block": 0.8, "throw": 1.0, "skill": 0.6, "super": 2.0, "ko": 1.5, "catch": 1.0}.get(e["type"], 0)
            if not w:
                continue
            for i in who:
                if i < n and e["s"] < N:
                    H[i, e["s"]] += w
        k = np.exp(-np.abs(np.arange(-75, 76)) / 40.0)
        for i in range(n):
            H[i] = np.convolve(H[i], k, mode="same")
        self.heat = H

    def _want(self, gt):
        if CAM_MODE == "all":
            return self._want_all(gt)
        return self._want_hot(gt)

    def _want_all(self, gt):
        """第三轮：镜头框住所有在场的人（活着的 + 刚倒下还在飞的），人少了自然推近；最近不近于 W_MIN（人约占画面高 38%）。"""
        m = self.m
        xs, zs, ts = [], [], []
        for i in range(len(m.fighters)):
            st = m.at(i, gt)
            if not st["vis"] or st.get("fade", 0) > 0.3:
                continue
            if not st.get("alive", True):
                # 倒下的人：一对一一直跟着（终局特写另有镜头）；四人局倒下 1.5 秒后就不再管他
                if len(m.fighters) > 2 and st["act"] == "ko" and st["t"] > 30:
                    continue
            xs.append(st["x"])
            zs.append(st["z"])
            ts.append(st["z"] + FIGHTER_H * (BOSS_SCALE if i == getattr(m, "boss", -1) else 1.0))   # 第八轮：Boss 高一截
        if not xs:
            xs, zs, ts = [0.0], [0.0], [FIGHTER_H]
        W_MIN = W_MIN_4 if len(m.fighters) > 2 else W_MIN_2
        # 12-01：人散得越开，左右留白越少（1.9 → 0.95 米），四人散开时人能大一点；人在画面外还有屏边箭头
        span = max(xs) - min(xs)
        pad = PAD_X - (PAD_X - 0.75) * min(1.0, max(0.0, (span - 8.0) / 8.0))
        W = max(W_MIN, span + 2 * pad)
        pt, pb = (PAD_TOP, PAD_BOT) if self.hud_res == 0 else (PAD_TOP_ROW, PAD_BOT_ROW)
        bot, top = min(zs) - pb, max(ts) + pt
        # 第八轮：新排法的信息栏占画面顶上 hr，人只放在下面那 1 - hr 里（hr = 0 时和原来完全一样）
        hr = self.hud_res
        V = W / ASPECT
        if top - bot > V * (1 - hr):
            V = (top - bot) / (1 - hr)
            W = V * ASPECT
        half = m.stage.get("wall", 16.0) + 1.0
        # 第四轮：结界收缩以后把安全区当取景边界——画面最多带进墙外 WALL_PAD 米，墙很窄时允许推得比 W_MIN 更近（不小于 W_TIGHT）
        wl = m.wall_at(gt)
        if wl is not None and wl + WALL_PAD < half:
            half = wl + WALL_PAD
            if W > 2 * half:
                W = max(W_TIGHT, 2 * half, max(xs) - min(xs) + 2 * 1.0, (top - bot) / (1 - hr) * ASPECT)
        W = min(W, 2 * half + 2.0)
        V = W / ASPECT
        cx = (max(xs) + min(xs)) / 2
        if W / 2 < half:
            cx = max(-half + W / 2, min(half - W / 2, cx))
        Vu = V * (1 - hr)
        cu = (bot + top) / 2
        cu = max(cu, bot + Vu / 2 - 0.3 * max(0.0, Vu - (top - bot)))
        cz = cu + hr * V / 2
        cz = max(cz, V / 2 - 0.9)
        return cx, cz, W

    def _want_hot(self, gt):
        m = self.m
        cand = []
        for i in range(len(m.fighters)):
            st = m.at(i, gt)
            if not st["vis"] or st["act"] == "hidden" or st.get("fade", 0) > 0.3:
                continue
            w = 1.0 if st.get("alive", True) else 0.6
            h = self.heat[i, min(int(gt), m.n - 1)] + (0.3 if st.get("alive", True) else 0.0)
            cand.append((h, st["x"], st["z"], w))
        if len(m.fighters) > 2 and cand:
            # 从最热的人开始，按热度依次加人，横向跨度不超过 SPAN 米就收进画面（其余的人看信息栏和屏幕边上的箭头）
            cand.sort(key=lambda c: -c[0])
            SPAN = 14.0
            got = [cand[0]]
            for c in cand[1:]:
                xs2 = [g[1] for g in got] + [c[1]]
                if max(xs2) - min(xs2) <= SPAN:
                    got.append(c)
            pts = [(g[1], g[2], g[3]) for g in got]
        else:
            pts = [(c[1], c[2], c[3]) for c in cand]
        if not pts:
            pts = [(0.0, 0.0, 1.0)]
        xs = [p[0] for p in pts]
        zs = [p[1] for p in pts]
        cap = 20.0 if len(m.fighters) > 2 else 19.0
        W = max(8.6, min(cap, max(xs) - min(xs) + 5.2))
        zmin, zmax = min(zs), max(zs) + FIGHTER_H
        V = W / ASPECT
        need = (zmax - zmin + 0.6) / 0.68
        if need > V:
            V = need
            W = V * ASPECT
        cx = (max(xs) + min(xs)) / 2
        cz = zmin - 0.2 * V + V / 2
        # 别拍到场地外面太多
        half = m.stage.get("wall", 16.0) + 1.5
        if W / 2 < half:
            cx = max(-half + W / 2, min(half - W / 2, cx))
        cz = max(cz, V / 2 - 0.9)
        return cx, cz, W

    def _camera(self):
        m = self.m
        n = self.n
        CX, CZ, CW = np.zeros(n), np.zeros(n), np.zeros(n)
        for i, fr in enumerate(self.frames):
            CX[i], CZ[i], CW[i] = self._want(fr["gt"])
        CW2 = CW.copy()
        # 第八轮：剪接点两边各自独立（镜头在接缝处直接切，不从一边摇到另一边）
        bounds = [0] + [f for f, _ in getattr(self, "cut_frames", [])] + [n]
        self._segs = list(zip(bounds[:-1], bounds[1:]))

        def seg_of(i):
            for a, b in self._segs:
                if a <= i < b:
                    return a, b
            return 0, n
        # 拉远要快（提前 14 帧开始拉、不让人出画），推近要慢（多停 24 帧再推）
        back, fwd = (24, 14) if self.hud_res == 0 else (16, 12)      # 第八轮：新排法推近少等一点（人多时上下跳得勤，等太久人一直偏小）
        for i in range(n):
            a, b = seg_of(i)
            CW2[i] = CW[max(a, i - back):min(b, i + fwd)].max()
        segs = [0]
        ov = []
        self.intro_shots = []                # 第八轮：[(座位, 第一帧, 最后一帧)]，合成在每人特写时打名字卡
        self.boss_intro = None               # 第八轮：Boss 亮相 (第一帧, 最后一帧)
        if self.pre > 0:                     # 第七轮：四人局开场亮相（游戏还没开始，人都定着）
            st0 = [m.at(i, 0.0) for i in range(len(m.fighters))]
            boss = getattr(m, "boss", -1)
            order = sorted([i for i in range(len(st0)) if i != boss], key=lambda i: st0[i]["x"])
            if boss is not None and boss >= 0:
                order.append(boss)                       # Boss 最后出场
            hr = self.hud_res

            def fit(ids, wmin=7.0, hk=1.0):
                xs = [st0[i]["x"] for i in ids]
                zs = [st0[i]["z"] for i in ids]
                bot, top = min(zs) - PAD_BOT, max(zs) + FIGHTER_H * hk + PAD_TOP
                W = max(wmin, max(xs) - min(xs) + 2 * 1.4, (top - bot) / (1 - hr) * ASPECT)
                V = W / ASPECT
                return (max(xs) + min(xs)) / 2, (bot + top) / 2 + hr * V / 2, W
            Z = self._want(0.0)
            if self.layout == "quad" and not self.jianghu:
                seg = self.pre * 0.78 / len(order)       # 每人一段：前 40% 摇过去，后 60% 停住（第七轮原样）
                durs = [seg] * len(order)
            else:
                durs = [float(self.seg_len)] * len(order)
                if self.layout == "boss":
                    durs[-1] = float(BOSS_HOLD)
            # 12-16 美化：名号卡贴在画面一侧，人往另一侧让（一对一：左边的人站画面左三分之一、卡在右边；右边的人反过来）
            if self.jianghu:
                cxs = [st0[i]["x"] for i in order]
                mid = (max(cxs) + min(cxs)) / 2 if cxs else 0.0

                def fit_j(i, hk=1.0):
                    x, z, W = fit([i], wmin=6.4, hk=hk)
                    side = -1 if st0[i]["x"] <= mid else 1           # 人在左边 → 镜头往右挪，人落在画面左三分之一
                    return x - side * 0.2 * W, z, W
                shots = [fit_j(i) for i in order]
            else:
                shots = [fit([i]) for i in order]
            if self.layout == "boss":
                bx_, bz_, bw_ = fit([order[-1]], wmin=8.6, hk=BOSS_SCALE)
                # Boss 摆在画面左三分之一、偏上（脚下留给亮相色带），右边留给字幕和立绘
                shots[-1] = (bx_ + 0.17 * bw_, bz_ - 0.17 * bw_ / ASPECT, bw_)
                self.boss_intro = (int(sum(durs[:-1])), int(sum(durs)))
            starts = [sum(durs[:k]) for k in range(len(durs))]
            P2 = int(sum(durs))
            for k, i in enumerate(order):
                self.intro_shots.append((i, int(starts[k]), int(starts[k] + durs[k])))

            def intro_cam(i):
                if i < P2:
                    k = max(q for q in range(len(starts)) if starts[q] <= i)
                    seg_ = durs[k] if not (self.layout == "boss" and k == len(order) - 1) else 6.0 / 0.4
                    u = ease((i - starts[k]) / (seg_ * 0.4)) if k > 0 else 1.0
                    a, b = shots[max(0, k - 1)], shots[k]
                    out = tuple(p + (q - p) * u for p, q in zip(a, b))
                    if self.layout == "boss" and k == len(order) - 1:       # Boss：慢慢推近
                        w = (i - starts[k]) / durs[k]
                        out = (out[0], out[1] - 0.1 * ease(w), out[2] * (1 - 0.12 * ease(w)))
                    return out
                u = ease((i - P2) / float(max(1, self.intro_n - 10 - P2)))
                last = intro_cam(P2 - 1)
                return tuple(b + (z - b) * u for b, z in zip(last, Z))
            ov.append((0, self.intro_n, intro_cam, 0, 0))
        # 大招：切入到起手结束 → 施放者特写
        for e in self.supers:
            a, b = e["cut0"], e["fire"]
            st = m.at(e["who"], e["s"] + 1)

            def close(i, st=st):
                return st["x"] + 0.35 * st["face"], st["z"] + 1.0, 6.0
            ov.append((a, b, close, 4, 10))
            segs += [a, b]
        # 12-16 美化：真正的胜者（engine_replay 给每个胜者记了 win_style；读秒局两个人都站着，镜头只推赢的那个）
        winners = [i for i in range(len(m.fighters)) if m.fighters[i].get("win_style")]
        if not winners:
            winners = [i for i in range(len(m.fighters)) if m.st[i][-1].alive]
        self.winners = winners
        hr = self.hud_res
        self.punch = np.ones(n)

        def win_cam(i):
            xs = [m.at(w, self.frames[i]["gt"])["x"] for w in winners] or [0.0]
            zs = [m.at(w, self.frames[i]["gt"])["z"] for w in winners] or [0.0]
            if len(winners) == 1:
                # 12-16 美化：单人赢——人在画面正中偏上，镜头慢慢推近（WIN_W0 → WIN_W1 米宽），脚下留出胜利句字幕的位置
                u = ease((i - self.win_f) / float(WIN_PUSH))
                W = WIN_W0 + (WIN_W1 - WIN_W0) * u
                hk = BOSS_SCALE if winners[0] == getattr(m, "boss", -1) else 1.0
                W *= TALL.get(m.fighters[winners[0]].get("key"), 1.0)
                W = max(W, (FIGHTER_H * hk + 0.4) / (0.81 - hr) * ASPECT)     # 脚在画面下沿往上 19%，头顶不进信息栏
                V = W / ASPECT
                return xs[0], zs[0] + V * 0.31, W
            if len(winners) <= 2 and hr == 0:
                return sum(xs) / len(xs), min(zs) + 1.15, 9.0
            # 第八轮：几个胜者（组队 / 围攻 Boss 赢了）全框进来，头顶留出胜利台词气泡的地方，信息栏让出来
            W = max(9.0, max(xs) - min(xs) + 4.2)
            V = W / ASPECT
            need = (max(zs) + 3.1) - (min(zs) - 0.4)
            if need > V * (1 - hr):
                V = need / (1 - hr)
                W = V * ASPECT
            cz = min(zs) - 0.4 + V / 2
            return (max(xs) + min(xs)) / 2, cz, W
        if self.final_ko is not None:
            v = self.final_ko["who"]
            kl = self.final_ko.get("killer", -1)
            a = self.frame_of(self.final_ko["s"] - KO_SLOW[0])
            b = self.win_f
            # 终结一击顿帧的第一帧（合成在这里画冲击帧）
            hs = [e for e in m.events if e["type"] in ("hit", "throw") and e.get("vic") == v and 0 <= self.final_ko["s"] - e["s"] <= 1]
            self.ko_hit = hs[-1] if hs else None
            fz0 = [k for k, fr in enumerate(self.frames) if fr["fz"] == "hit" and self.ko_hit is not None and fr["gt"] == float(self.ko_hit["s"])]
            self.ko_freeze = (fz0[0], fz0[-1] + 1) if fz0 else None

            def ko_cam(i, v=v, kl=kl, a=a, b=b):
                # 12-16 美化：两人之间（偏挨打的那个）→ 慢慢推到挨打的人身上，宽 7.4 → 5.2 米
                g = self.frames[i]["gt"]
                s2 = m.at(v, g)
                x, z = s2["x"], s2["z"]
                if kl is not None and kl >= 0 and kl != v:
                    s3 = m.at(kl, g)
                    if abs(s3["x"] - x) < 4.5:
                        x = 0.62 * x + 0.38 * s3["x"]
                u = ease((i - a) / float(max(1, b - a)))
                W = KO_W0 + (KO_W1 - KO_W0) * u
                V = W / ASPECT
                if hr > 0:
                    W = max(W, (FIGHTER_H + 1.4) / (1 - hr) * ASPECT)
                    V = W / ASPECT
                return x, z * 0.85 + 0.95 + hr * V / 2, W
            ov.append((a, b, ko_cam, 8, 0))
            ov.append((b, n, win_cam, 14, 0))
            segs += [a]
            if self.ko_freeze:                   # 顿帧第一帧猛推一下（平滑以后再乘，不被抹平）
                f0 = self.ko_freeze[0]
                for k in range(f0, min(n, f0 + 14)):
                    self.punch[k] = 1.0 - (1.0 - KO_PUNCH) * (1.0 - ease((k - f0) / 12.0))
        elif self.time_e is not None and self.win_f is not None:
            ov.append((self.win_f, n, win_cam, 18, 0))           # 12-16：读秒也有获胜镜头（原来一直是全景）
        if self.final_ko is None:
            self.ko_hit, self.ko_freeze = None, None
        segs = sorted(set(segs + [n]))
        for (a, b, fn, blend, tail) in ov:
            for i in range(a, min(n, b + tail)):
                x, z, w = fn(i)
                u = ease((i - a + 1) / float(blend)) if blend else 1.0
                if i >= b:
                    u *= 1 - ease((i - b + 1) / float(tail + 1))
                CX[i] = CX[i] * (1 - u) + x * u
                CZ[i] = CZ[i] * (1 - u) + z * u
                CW2[i] = CW2[i] * (1 - u) + w * u

        def smooth1(A, sig):
            r = int(sig * 3)
            k = np.exp(-0.5 * (np.arange(-r, r + 1) / sig) ** 2)
            k /= k.sum()
            pad = np.concatenate([np.full(r, A[0]), A, np.full(r, A[-1])])
            return np.convolve(pad, k, mode="valid")

        def smooth(A, sig):
            out = A.copy()
            for a, b in self._segs:
                if b > a:
                    out[a:b] = smooth1(A[a:b], sig)
            return out
        # 第四轮：推拉在对数空间里平滑（推近 / 拉远按比例变化，节奏均匀），四人局更慢一点
        sw = 12.0 if len(m.fighters) > 2 else 9.0
        self.CX, self.CZ = smooth(CX, 8.0 if len(m.fighters) > 2 else 6.0), smooth(CZ, 8.0)
        self.CW = np.exp(smooth(np.log(np.maximum(CW2, 1.0)), sw)) * self.punch     # 12-16：KO 顿帧猛推（平滑以后再乘）
        # 震屏
        SH = np.zeros((n, 2))
        rs = np.random.RandomState(7)
        jit = rs.uniform(-1, 1, (n, 2))
        for e in m.events:
            amp = 0.0
            t = e["type"]
            if e.get("cut"):
                continue
            if t == "hit":
                amp = SHAKE.get(e.get("kind"), 0.5)
                if self.final_ko is not None and e["vic"] == self.final_ko["who"] and 0 <= self.final_ko["s"] - e["s"] <= 1:
                    amp = 2.4
            elif t == "block":
                amp = 0.3
            elif t == "land" and e.get("kind") in ("slam", "down"):
                amp = 0.7 if e.get("kind") == "slam" else 0.4
            elif t in ("boom", "erupt"):
                amp = 1.4
            elif t == "beam":
                amp = 1.2
            elif t == "ko":
                amp = 1.6
            elif t == "counter":
                amp = 0.9
            if amp <= 0:
                continue
            f0 = e["f"]
            for i in range(f0, min(n, f0 + 16)):
                SH[i] += jit[i] * amp * math.exp(-(i - f0) / 4.0)
        for e in m.events:
            if e["type"] == "beam" and not e.get("cut"):
                for i in range(e["f"], self.frame_of(e["s1"])):
                    SH[i] += jit[i] * 0.35
        self.SH = SH
        # 大招压暗（1 = 正常）：切入到起手结束压暗，放出来以后回亮
        D = np.ones(n)
        for e in self.supers:
            a, b = e["cut0"], e["fire"]
            for i in range(a, min(n, b + 14)):
                if i < b:
                    D[i] = min(D[i], 1.0 - 0.6 * ease((i - a) / 5.0))
                else:
                    D[i] = min(D[i], 0.4 + 0.6 * ease((i - b) / 14.0))
        self.DIM = D
        self.PITCH_ARR = np.full(n, PITCH, dtype=float)

    def cam(self, i):
        """(机位 xyz, 看向 xyz, 镜头焦距)。"""
        W = self.CW[i]
        D = W / (2 * math.tan(HFOV / 2))
        sx, sz = self.SH[i] * W * 0.0045
        cx, cz = self.CX[i] + sx, self.CZ[i] + sz
        p_deg = float(self.PITCH_ARR[i]) if hasattr(self, "PITCH_ARR") else PITCH
        p = math.radians(p_deg)
        cam_z = cz + D * math.tan(p)
        if p_deg < 0:
            cam_z = max(0.32, cam_z)
        return (cx, -D, cam_z), (cx, 0.0, cz), LENS

    def info(self, i):
        fr = self.frames[i]
        d = dict(fr)
        d["sec"] = i / 30.0
        d["cutin"] = None
        if fr["fz"] == "super":
            d["cutin"] = fr["fk"] / float(fr["fn"])
        d["dim"] = float(self.DIM[i])
        return d


def ko_is_final(tl, e):
    return tl.final_ko is not None and e["vic"] == tl.final_ko["who"] and 0 <= tl.final_ko["s"] - e["s"] <= 1
