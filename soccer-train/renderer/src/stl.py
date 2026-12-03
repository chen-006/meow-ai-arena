# -*- coding: utf-8 -*-
"""成片逐帧时间表（纯 Python）：每一帧 = 比赛时刻 gt + 段落类型 + 镜头 + 信息栏要的东西。
Blender（摆人、摆镜头）和合成（信息栏、名牌、转场）各自 import 这一份，算出来一模一样，所以任何一帧都能单独渲。

段落：
  live     直播：直播速度 SPS 步/秒，主机位跟球（往前看半秒、往后看半秒的加权平均 + 弹簧平滑）
  celeb    进球庆祝：比赛停在进球那一步，球滚进网里；进球的人转向镜头庆祝，队友跟着跳，丢球一方低头；镜头推到进球的人
  replay   慢动作回放：进球前 REPLAY_STEPS 步，REPLAY_SPEED 倍速，低机位跟球（换一个角度）；前后各一道转场
  kickoff  重新开球前停一下
参数（Opts）：sps、replay（开 / 关）、celeb 秒数、start / end 步、lead_in 秒。"""
import math

FPS = 30
LENS = 30.0
SENSOR = 36.0
X_HALF = 6000 / 700.0          # 场地半长（米）
CUT = 0.75                     # 进球后先在直播机位上看几秒再切近景
Y_HALF = 4000 / 700.0
# 第三轮（12-02）：人物比例。char_k = 相对第二轮（CHAR_SCALE 1.4，小人连头约 1.8 米）的缩放；用户选档后改这里的默认值
CHAR_K_DEFAULT = 0.7
FIT_PITCH = 40.0               # 包围取景直播机位的俯角（度）


class Opts:
    def __init__(self, **kw):
        self.sps = 12.0            # 直播速度：每秒多少步（第 8 集同款，一局 100 秒）
        self.replay = True         # 进球后插慢动作回放
        self.celeb = 2.6           # 庆祝几秒
        self.replay_steps = 24     # 回放进球前多少步
        self.replay_speed = 0.4   # 回放速度（倍）
        self.kick_hold = 0.5       # 重新开球前停几秒
        self.lead_in = 0.6         # 开头停几秒
        self.tail = 1.2            # 结尾停几秒（终场）
        self.start = 0
        self.end = None
        self.goal_limit = None     # 只给前 N 个进球插回放（纯享版可设 0）
        self.cam = "broadcast"     # broadcast（第二轮跟球机位）| fit（第三轮：跟球 + 包住 4 人和球）| wide（进化对比用：固定看全场）
        self.char_k = CHAR_K_DEFAULT   # 人物比例（相对第二轮）
        self.smooth = True         # 12-03 丝滑精修：身体偏移时间平滑、球离地小跳、拖尾沿真实路线（False = 12-02 旧画法里能关的部分）
        self.sync = False          # True：每帧严格 = start + k × 步长（不插庆祝、回放、停顿），几局并排时逐帧对齐
        for k, v in kw.items():
            setattr(self, k, v)


def _ease(u):
    u = max(0.0, min(1.0, u))
    return u * u * (3 - 2 * u)


def _lerp(a, b, w):
    return tuple(x + (y - x) * w for x, y in zip(a, b))


def broadcast_cam(tx, ty, zoom=1.0):
    """主机位：从看台一侧（-Y）斜着往下看，俯角约 36 度。zoom > 1 = 推近。"""
    d = 10.8 / zoom
    pitch = math.radians(36.0)
    tgt = (tx, ty, 0.35)
    loc = (tx, ty - d * math.cos(pitch), 0.35 + d * math.sin(pitch))
    return dict(loc=loc, tgt=tgt, lens=LENS)


def wide_cam():
    """全场固定机位（进化对比分屏用）：整块场地都在画面里。"""
    pitch = math.radians(52.0)
    d = 18.0
    tgt = (0.0, -0.25, 0.0)
    return dict(loc=(0.0, -0.25 - d * math.cos(pitch), d * math.sin(pitch)), tgt=tgt, lens=LENS)


def mix_cam(a, b, w):
    return dict(loc=_lerp(a["loc"], b["loc"], w), tgt=_lerp(a["tgt"], b["tgt"], w), lens=a["lens"] + (b["lens"] - a["lens"]) * w)


def fit_cam(tx, ty, d):
    """第三轮直播机位：和 broadcast_cam 同一个方向（从近侧看台斜看），俯角 FIT_PITCH，距离 d 由包围取景算。"""
    pitch = math.radians(FIT_PITCH)
    tgt = (tx, ty, 0.3)
    loc = (tx, ty - d * math.cos(pitch), 0.3 + d * math.sin(pitch))
    return dict(loc=loc, tgt=tgt, lens=LENS)


def proj_n(cam, P):
    """投影到归一化画面坐标（x ∈ [-1, 1] 左→右；y 向上，范围 ±H/W = ±0.5625）；和 compose_s.project 同一套公式。"""
    C, T = cam["loc"], cam["tgt"]
    f = [T[i] - C[i] for i in range(3)]
    n = math.sqrt(sum(v * v for v in f))
    f = [v / n for v in f]
    r = [f[1], -f[0], 0.0]
    rn = math.hypot(r[0], r[1]) or 1.0
    r = [r[0] / rn, r[1] / rn, 0.0]
    u = [r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]]
    d = [P[i] - C[i] for i in range(3)]
    z = sum(d[i] * f[i] for i in range(3))
    if z < 0.1:
        return None
    k = cam["lens"] / (SENSOR / 2.0)
    return (sum(d[i] * r[i] for i in range(3)) / z * k, sum(d[i] * u[i] for i in range(3)) / z * k)


# 安全框：脚 / 球不出下沿，头顶 + 名牌不顶到比分条（比分条约占上方 10%）
FIT_DMIN, FIT_DMAX = 11.5, 19.0        # 最近不比第二轮（10.8）近多少：人挤在一起时也留出周围的场地
RP_M = 300 / 700.0
FIT_X = 0.88
FIT_TOP = 0.5625 - 0.21
FIT_BOT = -0.5625 + 0.05


def fit_need(tx, ty, pts, dmin, dmax):
    """最小的 d（dmin～dmax）使 pts（(x, y, z) 列表）都落在安全框里。"""
    def ok(d):
        c = fit_cam(tx, ty, d)
        for P in pts:
            q = proj_n(c, P)
            if q is None or abs(q[0]) > FIT_X or q[1] > FIT_TOP or q[1] < FIT_BOT:
                return False
        return True
    if ok(dmin):
        return dmin
    if not ok(dmax):
        return dmax
    lo, hi = dmin, dmax
    for _ in range(10):
        mid = (lo + hi) / 2
        if ok(mid):
            hi = mid
        else:
            lo = mid
    return hi


def mate_run(px, py, x, y, w, kc):
    """庆祝时队友往进球的人那边小跑：停在 max(0.95, 1.5×比例) 米外，最多跑 max(1.2, 2.5×比例) 米；w = 跑了几成（0～1）。"""
    d = math.hypot(px - x, py - y)
    stop = max(0.95, 1.5 * kc)
    if d > stop:
        k = w * min(d - stop, max(1.2, 2.5 * kc))
        x += (px - x) / d * k
        y += (py - y) / d * k
    return x, y


_HT = {}


def char_top(key, kc):
    """小人连头的高度（米）。"""
    if key not in _HT:
        import voxchars
        M = voxchars.build(key)
        zs = [q[2] for q in M.parts["head"].vox]
        _HT[key] = (max(zs) + 1) * 0.07 * 1.4 * float(getattr(M, "scale", 1.0))
    return _HT[key] * kc


class Timeline:
    def __init__(self, m, opts=None):
        self.m = m
        self.o = o = opts or Opts()
        end = m.n if o.end is None else min(m.n, int(o.end))
        a = max(0, int(o.start))
        fr = []
        step = o.sps / FPS
        if o.sync:
            k = 0
            while a + k * step <= end + 1e-9:
                fr.append(dict(gt=a + k * step, kind="live"))
                k += 1
            self.frames = fr
            self.n = len(fr)
            self._score()
            self._camera()
            self._transitions()
            return
        goals = [g for g in m.goals if a <= g["t"] < end]
        # 开头停一下
        for k in range(int(round(o.lead_in * FPS))):
            fr.append(dict(gt=float(a), kind="kickoff", sec=k / FPS))
        gt = float(a)
        gi_done = 0
        for gi, g in enumerate(goals):
            # 直播到进球那一步
            while gt < g["t"] - 1e-9:
                fr.append(dict(gt=gt, kind="live"))
                gt += step
            gt = float(g["t"])
            fr.append(dict(gt=gt, kind="live"))
            gidx = m.goals.index(g)
            n_c = int(round(o.celeb * FPS))
            for k in range(n_c):
                fr.append(dict(gt=gt, kind="celeb", sec=k / FPS, goal=gidx, u=k / max(1, n_c - 1)))
            if o.replay and (o.goal_limit is None or gi_done < o.goal_limit):
                r0 = max(float(a), g["t"] - o.replay_steps)
                # 回放起点别跨过上一次重新开球
                for r in sorted(m.resets):
                    if r0 < r <= g["t"]:
                        r0 = float(r)
                rt = r0
                rs = step * o.replay_speed
                k = 0
                while rt <= g["t"] + 1e-9:
                    fr.append(dict(gt=rt, kind="replay", goal=gidx, sec=k / FPS))
                    rt += rs
                    k += 1
                # 回放最后：球进网再多看一会儿
                for j in range(int(0.8 * FPS)):
                    fr.append(dict(gt=float(g["t"]), kind="replay", goal=gidx, sec=(k + j) / FPS, net=j / FPS))
                gi_done += 1
            # 重新开球
            gt = float(g["t"] + 1)
            for k in range(int(round(o.kick_hold * FPS))):
                fr.append(dict(gt=gt, kind="kickoff", sec=k / FPS, after_goal=gidx))
        while gt <= end + 1e-9:
            fr.append(dict(gt=min(gt, float(end)), kind="live"))
            gt += step
        for k in range(int(round(o.tail * FPS))):
            fr.append(dict(gt=float(end), kind="final" if end >= m.n else "hold", sec=k / FPS))
        for f_ in fr:
            f_["gt"] = round(f_["gt"], 6)       # 0.4 步累加的浮点误差（353.99999 → 354），否则踢球帧会落到重新开球之前
        self.frames = fr
        self.n = len(fr)
        self._score()
        self._camera()
        self._transitions()

    # ------------------------------------------------------------------ 比分（进球那一刻起就算新比分）
    def _score(self):
        m = self.m
        for f in self.frames:
            if f.get("goal") is not None:
                g = m.goals[f["goal"]]
                f["score"] = (g["sA"], g["sB"])
            else:
                t0 = int(math.floor(f["gt"]))
                f["score"] = m.score[t0]
                for g in m.goals:                 # 进球那一步本身（还没重新开球）
                    if g["t"] == t0 and f["kind"] in ("live",) and f["gt"] >= g["t"]:
                        f["score"] = (g["sA"], g["sB"])

    # ------------------------------------------------------------------ 镜头
    def _ball_at(self, gt):
        return self.m.state(gt)["ball"]

    def _camera(self):
        m, o = self.m, self.o
        fr = self.frames
        XL = X_HALF - 4.6          # 镜头中心最多走到离球门 4.6 米（再往外就看到场外太多）
        YL = 1.2
        # 直播：前后加权看球（往前看 0.9 秒，后 0.4 秒）→ 弹簧
        cx, cy, vx, vy = None, None, 0.0, 0.0
        wk = 2.4                   # 弹簧角频率
        dt = 1.0 / FPS
        prev_kind = None
        for i, f in enumerate(fr):
            k = f["kind"]
            if o.cam == "wide":
                f["cam"] = wide_cam()
                continue
            if k in ("live", "kickoff", "final", "hold"):
                if o.cam == "fit":
                    # 第三轮：目标点 = 往前看的球（权重 0.6）+ 4 人和球的包围盒中心（0.4）；距离第二遍再算
                    ahead = []
                    for j, w in ((-0.4, 0.5), (0.0, 1.0), (0.4, 1.0), (0.9, 0.7)):
                        g2 = max(0.0, min(m.n, f["gt"] + j * o.sps))
                        if any(min(f["gt"], g2) < r <= max(f["gt"], g2) for r in m.resets):
                            g2 = f["gt"]
                        ahead.append((self._ball_at(g2), w))
                    sw = sum(w for _, w in ahead)
                    bx = sum(p_[0] * w for p_, w in ahead) / sw
                    by = sum(p_[1] * w for p_, w in ahead) / sw
                    st = m.state(f["gt"])
                    xs = [q["x"] for q in st["players"]] + [st["ball"][0]]
                    ys = [q["y"] for q in st["players"]] + [st["ball"][1]]
                    mx, my = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2
                    # 人散得越开越往包围盒中心靠（两头都有人时，跟球会把另一头的人挤出画面）
                    span = max(xs) - min(xs)
                    wb_ = 0.6 - 0.45 * max(0.0, min(1.0, (span - 9.0) / 6.0))
                    tx = max(-(X_HALF - 3.2), min(X_HALF - 3.2, wb_ * bx + (1 - wb_) * mx))
                    ty = max(-1.6, min(1.6, 0.25 * by + 0.35 * my))
                    if k == "kickoff" and f.get("sec", 0) == 0:
                        cx = None
                    if cx is None or prev_kind in ("replay", "celeb"):
                        cx, cy, vx, vy = tx, ty, 0.0, 0.0
                        f["seg0"] = True
                    else:
                        ax = wk * wk * (tx - cx) - 2 * wk * vx
                        ay = wk * wk * (ty - cy) - 2 * wk * vy
                        vx += ax * dt
                        vy += ay * dt
                        cx += vx * dt
                        cy += vy * dt
                    f["cam_center"] = (cx, cy)
                    prev_kind = k
                    continue
                ahead = []
                for j, w in ((-0.4, 0.5), (0.0, 1.0), (0.4, 1.0), (0.9, 0.7)):
                    g2 = f["gt"] + j * o.sps
                    g2 = max(0.0, min(m.n, g2))
                    # 不跨过重新开球
                    if any(min(f["gt"], g2) < r <= max(f["gt"], g2) for r in m.resets):
                        g2 = f["gt"]
                    ahead.append((self._ball_at(g2), w))
                sw = sum(w for _, w in ahead)
                bx = sum(p[0] * w for p, w in ahead) / sw
                by = sum(p[1] * w for p, w in ahead) / sw
                tx = max(-XL, min(XL, bx * 0.92))
                ty = max(-YL, min(YL, by * 0.3))
                if k == "kickoff" and f.get("sec", 0) == 0:
                    cx = None                          # 重新开球：直接切过去
                if cx is None or prev_kind in ("replay",) or prev_kind == "celeb":
                    cx, cy, vx, vy = tx, ty, 0.0, 0.0
                else:
                    ax = wk * wk * (tx - cx) - 2 * wk * vx
                    ay = wk * wk * (ty - cy) - 2 * wk * vy
                    vx += ax * dt
                    vy += ay * dt
                    cx += vx * dt
                    cy += vy * dt
                f["cam"] = broadcast_cam(cx, cy, 1.0)
                f["cam_center"] = (cx, cy)
            prev_kind = k
        if o.cam == "fit":
            self._fit_dist()
        # 庆祝：从最后一帧直播机位推到进球的人面前
        for i, f in enumerate(fr):
            if f["kind"] != "celeb":
                continue
            g = m.goals[f["goal"]]
            sc = self.scorer(f["goal"])
            st = m.state(g["t"])
            j = i
            while j > 0 and fr[j]["kind"] == "celeb":
                j -= 1
            base = fr[j].get("cam") or broadcast_cam(0, 0)
            close, side = self._celeb_close(f["goal"])
            sec = f["sec"]
            if sec < CUT:
                # 先在直播机位上看球进网（往球门方向推近一点），再切近景
                g = m.goals[f["goal"]]
                bx, by = self.ball_pos(f)
                bc = fr[j].get("cam_center") or (0.0, 0.0)
                w = _ease(sec / CUT)
                if o.cam == "fit":
                    d0 = fr[j].get("cam_d", 12.0)
                    c = fit_cam(bc[0] + (bx - bc[0]) * 0.35 * w, bc[1], d0 / (1.0 + 0.25 * w))
                else:
                    c = broadcast_cam(bc[0] + (bx - bc[0]) * 0.35 * w, bc[1], 1.0 + 0.18 * w)
            else:
                # 近景：慢慢往前推、绕一点
                u = (sec - CUT) / max(0.1, self.o.celeb - CUT)
                lx, ly, lz = close["loc"]
                tx, ty, tz = close["tgt"]
                k = 1.18 - 0.2 * _ease(u)
                ang = (u - 0.5) * 0.22 * side
                dx, dy = (lx - tx) * k, (ly - ty) * k
                c = dict(loc=(tx + dx * math.cos(ang) - dy * math.sin(ang), ty + dx * math.sin(ang) + dy * math.cos(ang), lz),
                         tgt=(tx, ty, tz), lens=close["lens"])
            f["cam"] = c
        # 回放：低机位、离球近，从进攻方向的斜后方跟
        rx = None
        for i, f in enumerate(fr):
            if f["kind"] != "replay":
                rx = None
                continue
            g = m.goals[f["goal"]]
            dirx = 1.0 if g["team"] == 0 else -1.0                # 进球方往哪边攻
            if f.get("net") is not None:
                bx, by = self.ball_pos(f)
            else:
                bx, by = self._ball_at(f["gt"])
            tx = max(-X_HALF + 1.0, min(X_HALF - 1.0, bx))
            ty = max(-Y_HALF + 1.0, min(Y_HALF - 1.0, by))
            if rx is None:
                rx, ry = tx, ty
            else:
                rx += (tx - rx) * 0.12
                ry += (ty - ry) * 0.12
            # 镜头不退到近侧替补席后面（-YH - 1.2 以内），球在近边时抬高一点往下看
            kr = 0.45 + 0.55 * o.char_k          # 第三轮：人缩小，回放机位跟着拉近一点（不全按比例，球场还要看得到）
            cyl = max(-Y_HALF - 1.2, ry - 5.4 * kr)
            loc = (rx - dirx * 4.6 * kr, cyl, 2.6 * kr + max(0.0, cyl - (ry - 5.4 * kr)) * 0.35)
            f["cam"] = dict(loc=loc, tgt=(rx + dirx * 1.4 * kr, ry + 0.4 * kr, 0.4 * kr), lens=32.0)

    def _fit_dist(self):
        """包围取景的距离：每帧算"4 人（脚到头顶 + 名牌）和球都在安全框里"的最小距离 → 往前 1 秒 / 往后 0.5 秒取最大
        （先拉远、再等人跑出去）→ 高斯平滑（σ 0.35 秒）。分段：重新开球 / 回放 / 庆祝之后都是新的一段。"""
        m, o, fr = self.m, self.o, self.frames
        kc = o.char_k
        tops = [char_top(k, kc) + 0.12 for k in m.keys]
        dmin, dmax = FIT_DMIN, FIT_DMAX
        segs, cur = [], []
        for i, f in enumerate(fr):
            if "cam_center" in f and f["kind"] in ("live", "kickoff", "final", "hold"):
                if f.get("seg0") and cur:
                    segs.append(cur)
                    cur = []
                cur.append(i)
            elif cur:
                segs.append(cur)
                cur = []
        if cur:
            segs.append(cur)
        A, B = int(1.0 * FPS), int(0.5 * FPS)
        sig = 0.35 * FPS
        ker = [math.exp(-0.5 * (j / sig) ** 2) for j in range(-int(3 * sig), int(3 * sig) + 1)]
        h = len(ker) // 2
        for seg in segs:
            need = []
            for i in seg:
                f = fr[i]
                st = m.state(f["gt"])
                pts = []
                for p in range(4):
                    q = st["players"][p]
                    pts.append((q["x"], q["y"] - RP_M, 0.0))          # 脚下光环（判定圆）离镜头最近的一点
                    pts.append((q["x"] - RP_M, q["y"], 0.0))
                    pts.append((q["x"] + RP_M, q["y"], 0.0))
                    pts.append((q["x"], q["y"], tops[p]))
                bx, by = st["ball"]
                pts.append((bx, by, 0.2))
                cx, cy = f["cam_center"]
                need.append(fit_need(cx, cy, pts, dmin, dmax))
            n = len(need)
            mx = [max(need[max(0, j - B):min(n, j + A + 1)]) for j in range(n)]
            for j, i in enumerate(seg):
                sw = sv = 0.0
                for q, w in enumerate(ker):
                    jj = min(n - 1, max(0, j + q - h))
                    sw += w
                    sv += w * mx[jj]
                d = sv / sw
                fr[i]["cam_d"] = d
                fr[i]["cam_need"] = need[j]
                fr[i]["cam"] = fit_cam(fr[i]["cam_center"][0], fr[i]["cam_center"][1], d)

    def _celeb_close(self, gidx):
        """庆祝近景机位：在进球的人前方一圈候选位置里挑"中间没人挡、不进看台、尽量从主机位这一侧"的那个。"""
        if not hasattr(self, "_cc"):
            self._cc = {}
        if gidx in self._cc:
            return self._cc[gidx]
        m = self.m
        g = m.goals[gidx]
        sc = self.scorer(gidx)
        st = m.state(g["t"])
        px, py = st["players"][sc]["x"], st["players"][sc]["y"]
        others = []
        mate = None
        kc = self.o.char_k
        for p in range(4):
            if p == sc:
                continue
            x, y = st["players"][p]["x"], st["players"][p]["y"]
            if p // 2 == g["team"]:                     # 队友会往进球的人那边跑（sframe 里同一个公式 mate_run）
                x, y = mate_run(px, py, x, y, 1.0, kc)
                mate = (x, y)
            others.append((x, y))
        # 队友跑过来以后离得近：镜头对准两人之间偏进球的人，退远一点，把两个人都框进来
        tx0, ty0 = px, py
        D = 4.4 * kc
        if mate is not None and math.hypot(mate[0] - px, mate[1] - py) < max(1.6, 2.6 * kc):
            tx0, ty0 = px * 0.62 + mate[0] * 0.38, py * 0.62 + mate[1] * 0.38
            D = 5.3 * kc
        best = None
        Z = 1.7 * kc
        for az_deg in (-90, -65, -115, -40, -140, -15, -165, 10, 190):
            az = math.radians(az_deg)
            cx, cy = px + D * math.cos(az), py + D * math.sin(az)
            pen = abs(az_deg + 90) * 0.01
            if abs(cx) > X_HALF + 2.4 or abs(cy) > Y_HALF + 2.0:
                pen += 5.0
            if abs(cx) > X_HALF - 0.2 and abs(cy) < 1000 / 700.0 + 0.6:      # 在球门后面：门框和网会挡
                pen += 3.0
            for (ox, oy) in others:
                # 点到线段（进球的人 → 镜头）的距离
                vx, vy = cx - px, cy - py
                u = max(0.0, min(1.0, ((ox - px) * vx + (oy - py) * vy) / (vx * vx + vy * vy)))
                dd = math.hypot(px + vx * u - ox, py + vy * u - oy)
                rr = max(0.75, 1.1 * kc)
                if u > 0.08 and dd < rr:
                    pen += (rr - dd) * 4.0 / rr * 1.1
                # 夹角太小（在镜头和进球的人之间那一侧）也算挡
                ox2, oy2 = ox - px, oy - py
                dist_o = math.hypot(ox2, oy2)
                if dist_o > 1e-3:
                    cosang = (ox2 * vx + oy2 * vy) / (dist_o * math.hypot(vx, vy))
                    if cosang > math.cos(math.radians(50)) and dist_o < D:
                        pen += 1.5 * (1.0 - dist_o / D) + 0.5
            if best is None or pen < best[0]:
                best = (pen, cx, cy, az)
        _, cx, cy, az = best
        side = 1.0 if math.sin(az) * 0 + math.cos(az) <= 0 else -1.0
        cx, cy = tx0 + (cx - px), ty0 + (cy - py)
        res = (dict(loc=(cx, cy, Z), tgt=(tx0, ty0, 0.95 * kc), lens=34.0), side)
        self._cc[gidx] = res
        return res

    # ------------------------------------------------------------------ 转场（合成画）
    def _transitions(self):
        """回放前后各一道"擦屏"：wipe ∈ (-1, 1)，0 = 整屏盖住（切换就在这一刻）。"""
        fr = self.frames
        N = 9
        for i in range(1, len(fr)):
            a, b = fr[i - 1]["kind"], fr[i]["kind"]
            if (a != "replay" and b == "replay") or (a == "replay" and b != "replay"):
                tag = "in" if b == "replay" else "out"
                for k in range(N):
                    if i - 1 - k >= 0:
                        fr[i - 1 - k]["wipe"] = -(k + 0.5) / N
                        fr[i - 1 - k]["wipe_tag"] = tag
                    if i + k < len(fr):
                        fr[i + k]["wipe"] = (k + 0.5) / N
                        fr[i + k]["wipe_tag"] = tag

    # ------------------------------------------------------------------ 进球的人 / 球在网里的位置
    def scorer(self, gidx):
        g = self.m.goals[gidx]
        last = g["last"]
        if last is not None and last >= 0 and last // 2 == g["team"]:
            return last
        # 乌龙球：算离球最近的进球方队员
        st = self.m.state(g["t"])
        bx, by = st["ball"]
        best = None
        for p in (2 * g["team"], 2 * g["team"] + 1):
            d = math.hypot(st["players"][p]["x"] - bx, st["players"][p]["y"] - by)
            if best is None or d < best[0]:
                best = (d, p)
        return best[1]

    def ball_pos(self, f):
        """球的位置（世界米）。进球之后（庆祝、回放最后）：球按进球那一步的速度滚进网里，慢下来停在网前。"""
        m = self.m
        kind = f["kind"]
        tau = None
        if kind == "celeb":
            tau = f["sec"]
        elif kind == "replay" and f.get("net") is not None:
            tau = f["net"] * 0.4
        elif kind == "live" and f.get("goal") is None:
            return m.state(f["gt"])["ball"]
        if tau is None:
            return m.state(f["gt"])["ball"]
        g = m.goals[f["goal"]]
        st = m.state(g["t"])
        bx, by = st["ball"]
        vx, vy = st["bvel"]
        spd_ps = self.o.sps
        # 速度（米/步）→ 米/秒，指数减速（0.35 秒衰减一半）
        k = 2.0
        travel = (1 - math.exp(-k * tau)) / k
        x = bx + vx * spd_ps * travel
        y = by + vy * spd_ps * travel
        lim = X_HALF + 0.75
        if abs(x) > lim:
            x = math.copysign(lim - (abs(x) - lim) * 0.25, x)
        gy = 1000 / 700.0 - 0.2
        y = max(-gy, min(gy, y)) if abs(x) > X_HALF else y
        return (x, y)
