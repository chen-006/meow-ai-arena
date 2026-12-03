# -*- coding: utf-8 -*-
"""读第 8 集足球回放（SOCCER2V2-REPLAY 2）→ 渲染用的中立数据。纯 Python，不依赖 Blender。

坐标：回放 x ∈ [0, W]、y ∈ [0, H]（单位 = 引擎长度单位）。世界坐标（米）：X = (x - W/2) * S，Y = (H/2 - y) * S，
回放里 y = 0 那条边在远处（镜头在 -Y 往 +Y 看，和第 8 集 2D 查看器上下一致）。S = 1/700：球员半径 300 → 0.43 米，
和体素小人的大头差不多宽（贴身时不穿模），场地 17.1 × 11.4 米。

每一步预先算好（逐步因果平滑，所以任何一帧都是纯函数，可以切段并行）：
  pos[t][p]   球员位置（世界米）    head[t][p]  朝向（弧度，平滑过的）
  spd[t][p]   速度（米/步）         dist[t][p]  累计跑动距离（跑步动作的相位）
  ball[t]     球位置 + 速度          broll[t]    球的累计滚动（四元数，wxyz）
另有 kicks（每次踢球）、goals（进球）、resets（重新开球那一步：和前一步之间不插值）。
"""
import bisect
import math
import os
import re

S = 1.0 / 700.0
NAME_KEY = [   # 回放 PLAYER 名字 → 造型（不分大小写，先到先得；正则）
    (r"astra", "astra"), (r"fable", "fable"), (r"gemini|argon", "gemini"), (r"deepseek", "deepseek"),
    (r"kimi", "kimi"), (r"glm", "glm"), (r"qwen|千问|通义", "qwen"), (r"doubao|豆包", "doubao"),
    (r"terra", "terra"), (r"opus", "opus"), (r"sonnet", "sonnet"), (r"haiku", "haiku"), (r"grok", "grok"),
    (r"mimo", "mimo"), (r"luna", "luna"), (r"sol\b|gpt_小", "sol"),
]
LABEL_OF = {"astra": "Astra", "fable": "Fable", "gemini": "Gemini", "deepseek": "DeepSeek", "kimi": "Kimi", "glm": "GLM",
            "qwen": "千问", "doubao": "豆包", "terra": "Terra", "opus": "Opus", "sonnet": "Sonnet", "haiku": "Haiku",
            "grok": "Grok", "mimo": "MiMo", "luna": "Luna", "sol": "Sol", "bot": "陪练机器人"}
# 第 8 集各队（评估回放里写 team4 之类）→ 两个造型、队名。混元 / 阶跃没有体素形象，用陪练机器人。
EP8_TEAMS = {
    "team1": (("grok", "bot"), "第 8 集 · Grok × 混元"),
    "team2": (("kimi", "bot"), "第 8 集 · Kimi × 阶跃"),
    "team3": (("gemini", "doubao"), "第 8 集 · Gemini × 豆包"),
    "team4": (("astra", "terra"), "第 8 集 · Astra × Terra"),
    "team5": (("opus", "glm"), "第 8 集 · Opus × GLM"),
    "team6": (("deepseek", "haiku"), "第 8 集 · DeepSeek × Haiku"),
}
REF_BOTS = {"baseline": "基准 bot", "基准": "基准 bot", "midfield": "中档陪练", "中档陪练": "中档陪练",
            "sparring": "陪练 bot", "陪练": "陪练 bot", "roles": "分工 bot"}


def key_of(name):
    n = (name or "").lower()
    for pat, k in NAME_KEY:
        if re.search(pat, n):
            return k
    return None


def _wrap(a):
    while a > math.pi:
        a -= 2 * math.pi
    while a < -math.pi:
        a += 2 * math.pi
    return a


def _qmul(a, b):
    w1, x1, y1, z1 = a
    w2, x2, y2, z2 = b
    return (w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2, w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2,
            w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2, w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2)


def _qnorm(q):
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    return tuple(c / n for c in q)


class Match:
    def __init__(self, path, roster=None, names=None, team_names=None, nn_label=None, cast=None):
        """roster：4 个造型名（按座位）；names：4 个显示名；team_names：两队队名。不给就从回放名字猜。
        nn_label：训练出的网络（回放名字以 snap_ 开头或 nn）属于哪位选手，如 'kimi'。"""
        self.path = path
        self.cfg = {}
        self.pname = ["?"] * 4
        St = {}
        self.goals, self.kicks, self.kickoffs, self.touches, self.walls = [], [], [], [], []
        self.seed = None
        self.first_kick = 0
        self.end_score = None
        self.actions = []
        with open(path, "rb") as f:
            for bl in f.read().split(b"\n"):
                line = bl.decode("utf-8", errors="replace").rstrip("\r")
                if line.startswith("S "):
                    v = [int(x) for x in line.split()[1:]]
                    St.setdefault(v[0], v)
                elif line.startswith("EV "):
                    p = line.split()
                    t, k, a = int(p[1]), p[2], [int(x) for x in p[3:]]
                    if k == "goal":
                        self.goals.append(dict(t=t, team=a[0], last=a[1], sA=a[2], sB=a[3]))
                    elif k == "kick":
                        self.kicks.append(dict(t=t, p=a[0], kx=a[1], ky=a[2], vx=a[3], vy=a[4], nk=a[5] if len(a) > 5 else 1))
                    elif k == "kickoff":
                        self.kickoffs.append(dict(t=t, team=a[0]))
                    elif k == "touch":
                        self.touches.append(dict(t=t, p=a[0] if a else -1))
                    elif k == "wall":
                        self.walls.append(dict(t=t))
                elif line.startswith("PLAYER "):
                    q = line.split(maxsplit=4)
                    self.pname[int(q[1])] = q[4] if len(q) > 4 else "?"
                elif line.startswith("CFG "):
                    for kv in line.split()[1:]:
                        if "=" in kv:
                            kk, vv = kv.split("=", 1)
                            try:
                                self.cfg[kk] = int(vv)
                            except ValueError:
                                self.cfg[kk] = vv
                elif line.startswith("SEED "):
                    self.seed = int(line.split()[1])
                elif line.startswith("FIRST_KICK "):
                    self.first_kick = int(line.split()[1])
                elif line.startswith("END "):
                    self.end_score = tuple(int(x) for x in line.split()[1:3])
                elif line[:1].isdigit() and "|" in line:
                    try:
                        self.actions.append([tuple(int(x) for x in seg.split()) for seg in line.split("|")[1:5]])
                    except ValueError:
                        pass
        c = self.cfg
        self.W, self.H = c.get("W", 12000), c.get("H", 8000)
        self.GOAL, self.CHAMFER = c.get("GOAL", 2000), c.get("CHAMFER", 1000)
        self.RP, self.RB = c.get("RP", 300), c.get("RB", 150)
        n = max(St)
        self.n = n
        self.raw = [St[t] for t in range(n + 1)]
        self.resets = set(k["t"] for k in self.kickoffs if k["t"] > 0)
        self.score = [(v[1], v[2]) for v in self.raw]
        self.final = self.end_score or self.score[-1]
        self.cd = [[v[7 + 5 * p + 4] for p in range(4)] for v in self.raw]
        self._resim()
        self.cast_map = cast or {}
        self._cast(roster, names, team_names, nn_label)
        self._precompute()

    @classmethod
    def header(cls, path, cast=None, nn_label=None):
        """只读名字 / 种子 / 终场比分（纯享版选局扫几千个文件用，比完整读快几十倍）。"""
        self = cls.__new__(cls)
        self.path = path
        self.pname = ["?"] * 4
        self.seed, self.end_score, sc = None, None, None
        with open(path, "rb") as f:
            data = f.read()
        for bl in data.split(b"\n"):
            if bl.startswith(b"PLAYER "):
                q = bl.decode("utf-8", errors="replace").rstrip("\r").split(maxsplit=4)
                self.pname[int(q[1])] = q[4] if len(q) > 4 else "?"
            elif bl.startswith(b"SEED "):
                self.seed = int(bl.split()[1])
            elif bl.startswith(b"END "):
                self.end_score = tuple(int(x) for x in bl.split()[1:3])
        if self.end_score is None:
            i = data.rfind(b"\nS ")
            v = data[i + 1:].split(b"\n")[0].split()
            self.end_score = (int(v[2]), int(v[3]))
        self.final = self.end_score
        self.cast_map = cast or {}
        self._cast(None, None, None, nn_label)
        return self

    # ------------------------------------------------------------------ 名单
    def _cast(self, roster, names, team_names, nn_label):
        keys, labels, tnames = [None] * 4, [None] * 4, [None, None]
        self.is_nn = [bool(re.match(r"(snap_|nn|final|player)", (n or "").lower())) for n in self.pname]
        for p in range(4):
            raw = self.pname[p]
            low = raw.lower()
            base = re.sub(r"(\.exe)$", "", low)
            tm = re.match(r"(team\d)(_[ab])?", base)
            if self.is_nn[p]:
                keys[p] = nn_label or "bot"
                labels[p] = LABEL_OF.get(nn_label, "训练 AI") if nn_label else "训练 AI"
            elif tm and tm.group(1) in EP8_TEAMS:
                pair, tn = EP8_TEAMS[tm.group(1)]
                keys[p] = pair[p % 2]
                labels[p] = LABEL_OF[keys[p]] if keys[p] != "bot" else ("混元" if tm.group(1) == "team1" else "阶跃")
                tnames[p // 2] = tn
            elif base in REF_BOTS or raw in REF_BOTS:
                keys[p] = "bot"
                labels[p] = REF_BOTS.get(base, REF_BOTS.get(raw))
                tnames[p // 2] = "参考 · " + labels[p]
            else:
                k = key_of(raw)
                keys[p] = k or "bot"
                labels[p] = LABEL_OF.get(k, raw.split("_")[0][:8]) if k else ("混元" if "混元" in raw else "阶跃" if "阶跃" in raw else raw[:8])
        for tm in (0, 1):
            if tnames[tm] is None:
                a, b = labels[2 * tm], labels[2 * tm + 1]
                if self.is_nn[2 * tm]:
                    snap = self.pname[2 * tm]
                    mm = re.match(r"snap_(\d+)min", snap)
                    tnames[tm] = "%s 的 AI" % a + ("（训练 %d 分钟）" % int(mm.group(1)) if mm else "")
                else:
                    tnames[tm] = a if a == b else "%s × %s" % (a, b)
        # cast：回放 PLAYER 名字 → {"key": 造型, "label": 显示名, "team": 队名}（正式比赛时由主办方按提交名单写一份）
        for p in range(4):
            c = self.cast_map.get(self.pname[p])
            if c:
                keys[p] = c.get("key", keys[p])
                labels[p] = c.get("label", labels[p])
                if c.get("team"):
                    tnames[p // 2] = c["team"]
        if roster:
            keys = list(roster)
        if names:
            labels = list(names)
        if team_names:
            tnames = list(team_names)
        self.keys, self.labels, self.team_names = keys, labels, tnames
        # 号码：同队两人同一个造型时，脚下色环里写 1 / 2 区分
        self.numbers = [1 + (p % 2) for p in range(4)]


    # ------------------------------------------------------------------ 按种子 + 动作重算（拿到回放里不记的 touch / bump / nokick）
    def _resim(self):
        """用选手包 soccer_engine（裁判的 Python 逐位复刻）按种子和动作重算整场，逐步核对 S 行；一致才用重算出的全部事件。
        kicks[i] = dict(t, p, kx, ky, vx, vy, nk, power, kind)：t = 踢球那一步（用第 t 步开始时的位置判断距离，球从 S[t] 出发）；
        touches[i] = dict(t, p, bounce)：第 t 步末球与球员 p 重叠被推出（画面上在 t+1 那一刻接触）；bumps[i] = dict(t, a, b)：同理。"""
        self.resim_ok = False
        self.touches, self.bumps, self.nokicks = [], [], []
        self.ball_pre = {}          # 第 t 步球碰撞前的终点（踢球换速度后 + 移动），用来画撞人 / 撞墙的折线
        if len(self.actions) < self.n:
            return
        try:
            import soccer_engine as E
            cfg = E.make_cfg(**{k: v for k, v in self.cfg.items() if k in E.DEFAULT})
            g = E.Game(cfg, self.seed or 0, self.first_kick, log=True)
            bad = 0
            for t in range(self.n):
                st = [g.t, g.score[0], g.score[1], g.bx, g.by, g.bvx, g.bvy]
                for q in range(4):
                    st += [g.px[q], g.py[q], g.pvx[q], g.pvy[q], g.cd[q]]
                if st != self.raw[t]:
                    bad += 1
                    break
                ne = len(g.events)
                g.step(self.actions[t])
                kv = None
                for e in g.events[ne:]:
                    if e[0] == "kick":
                        kv = (e[5], e[6])
                if kv is None:
                    kv = (self.raw[t][5], self.raw[t][6])
                self.ball_pre[t] = (self.raw[t][3] + kv[0], self.raw[t][4] + kv[1])
            if bad:
                return
            kicks = []
            for e in g.events:
                if e[0] == "kick":
                    kicks.append(dict(t=e[1], p=e[2], kx=e[3], ky=e[4], vx=e[5], vy=e[6], nk=e[7]))
                elif e[0] == "touch":
                    self.touches.append(dict(t=e[1], p=e[2], bounce=e[3]))
                elif e[0] == "bump":
                    self.bumps.append(dict(t=e[1], a=e[2], b=e[3]))
                elif e[0] == "nokick":
                    self.nokicks.append(dict(t=e[1], p=e[2], why=e[3], val=e[4]))
            self.kicks = kicks
            self.resim_ok = True
        except Exception as ex:          # 重算失败：退回只用回放里记的踢球事件
            print("resim 失败（只用 EV 行）：%r" % (ex,))

    def _classify_kicks(self):
        """每脚球分类（只影响动作幅度，不改任何物理）：shot 射门（朝对方球门口、力度 ≥ 0.55）、pass 传球（朝队友 ±20°）、
        tap 轻触 / 带球（力度 < 0.38）、clear 其余大脚。power = 本人这一脚限长后的长度 / KICK_MAX。"""
        KM = float(self.cfg.get("KICK_MAX", 800))
        gy0, gy1 = (self.H - self.GOAL) / 2.0, (self.H + self.GOAL) / 2.0
        for k in self.kicks:
            kx, ky = k.get("kx", k["vx"]), k.get("ky", k["vy"])
            k.setdefault("kx", kx)
            k.setdefault("ky", ky)
            pw = min(1.0, math.hypot(kx, ky) / KM)
            k["power"] = pw
            v = self.raw[k["t"]]
            bx, by = v[3], v[4]
            p = k["p"]
            team = p // 2
            xg = self.W if team == 0 else 0
            kind = None
            bvx, bvy = k["vx"], k["vy"]
            if pw >= 0.55 and bvx != 0 and (xg - bx) * bvx > 0 and abs(xg - bx) < 9000:
                yg = by + (xg - bx) * bvy / bvx
                if gy0 - 400 <= yg <= gy1 + 400:
                    kind = "shot"
            if kind is None:
                mate = p ^ 1
                mx, my = v[7 + 5 * mate], v[8 + 5 * mate]
                dm = math.hypot(mx - bx, my - by)
                if dm > 900 and pw >= 0.3:
                    a = abs(_wrap(math.atan2(my - by, mx - bx) - math.atan2(ky, kx)))
                    if a < math.radians(20):
                        kind = "pass"
            if kind is None:
                kind = "tap" if pw < 0.38 else "clear"
            k["kind"] = kind

    # ------------------------------------------------------------------ 预计算
    def wx(self, x):
        return (x - self.W / 2.0) * S

    def wy(self, y):
        return (self.H / 2.0 - y) * S

    def _precompute(self):
        n = self.n
        self._classify_kicks()
        self.pos, self.vel, self.head, self.spd, self.dist = [], [], [], [], []
        self.ball, self.bvel = [], []
        head = [0.0 if p < 2 else math.pi for p in range(4)]   # 开局：两队面朝对方
        dist = [0.0] * 4
        kick_at = {}
        for k in self.kicks:
            kick_at.setdefault(k["t"], []).append(k)
        self.back = []          # 倒退跑（面朝球、往后退）
        for t in range(n + 1):
            v = self.raw[t]
            bx, by = v[3], v[4]
            self.ball.append((self.wx(bx), self.wy(by)))
            self.bvel.append((v[5] * S, -v[6] * S))
            P, V, Hd, Sp, Bk = [], [], [], [], []
            bxw, byw = self.wx(bx), self.wy(by)
            for p in range(4):
                o = 7 + 5 * p
                x, y, vx, vy = v[o], v[o + 1], v[o + 2], v[o + 3]
                X, Y = self.wx(x), self.wy(y)
                VX, VY = vx * S, -vy * S
                sp = math.hypot(VX, VY)
                if t in self.resets or t == 0:
                    head[p] = 0.0 if X < 0 else math.pi    # 开球：面朝场地中线（对方半场）
                tb = math.atan2(byw - Y, bxw - X)
                dball = math.hypot(bxw - X, byw - Y)
                back = False
                fast = False
                # 朝向：跑起来朝速度方向，慢下来时转向球；离球不远、往远离球的方向慢退时面朝球倒退跑
                if sp > 0.07:
                    want = math.atan2(VY, VX)
                    if abs(_wrap(want - tb)) > math.radians(115) and sp < 0.30 and dball < 6.0:
                        want = tb
                        back = True
                    else:
                        w = min(1.0, (sp - 0.07) / 0.12)
                        want = _wrap(tb + _wrap(want - tb) * w) if w < 1 else want
                else:
                    want = tb
                # 踢球：踢之前 2 步起转向"球所在方向，往出球方向最多偏 35°"（球一定在身前，脚够得着）；踢完 2 步看着球飞走的方向
                for dt in (2, 1):
                    for kk in kick_at.get(t - dt, []):
                        if kk["p"] == p:
                            want = math.atan2(-kk["vy"], kk["vx"])
                for dt in (2, 1, 0):
                    for kk in kick_at.get(t + dt, []):
                        if kk["p"] == p:
                            vb = self.raw[t + dt]
                            tb2 = math.atan2(self.wy(vb[4]) - self.wy(vb[o + 1]), self.wx(vb[3]) - self.wx(vb[o]))
                            kd = math.atan2(-kk["ky"], kk["kx"])
                            want = tb2 + max(-math.radians(35), min(math.radians(35), _wrap(kd - tb2)))
                            fast = True
                d = _wrap(want - head[p])
                lim = math.radians(75 if fast else 40)
                head[p] = _wrap(head[p] + max(-lim, min(lim, d * (0.9 if fast else 0.55))))
                if t > 0 and t not in self.resets:
                    px, py = self.pos[-1][p]
                    mv = math.hypot(X - px, Y - py)
                    if mv > 1e-6:
                        c = ((X - px) * math.cos(head[p]) + (Y - py) * math.sin(head[p])) / mv
                        dist[p] += mv if c > -0.3 else -mv       # 往后退：跑步相位倒着走
                P.append((X, Y))
                V.append((VX, VY))
                Hd.append(head[p])
                Sp.append(sp)
                Bk.append(back)
            self.pos.append(P)
            self.vel.append(V)
            self.head.append(Hd)
            self.spd.append(Sp)
            self.dist.append(list(dist))
            self.back.append(Bk)
        # 加速度（米/步²，3 步平滑），拆成沿朝向 / 侧向：前倾、急停后仰、转弯侧倾用
        self.acc = []
        for t in range(n + 1):
            row = []
            for p in range(4):
                ax = ay = 0.0
                cnt = 0
                for tt in (t - 1, t, t + 1):
                    if 1 <= tt <= n and tt not in self.resets:
                        ax += self.vel[tt][p][0] - self.vel[tt - 1][p][0]
                        ay += self.vel[tt][p][1] - self.vel[tt - 1][p][1]
                        cnt += 1
                if cnt:
                    ax /= cnt
                    ay /= cnt
                h = self.head[t][p]
                row.append((ax * math.cos(h) + ay * math.sin(h), -ax * math.sin(h) + ay * math.cos(h)))
            self.acc.append(row)
        # 球在一步之内的折线：撞到人 / 墙时先走到接触点再弹到下一步的位置（直接线性插值会从人身上穿过去、切墙角）
        self.bpath = {}
        RPB = self.RP + self.RB
        for t in range(n):
            if (t + 1) in self.resets or t not in self.ball_pre:
                continue
            v0, v1 = self.raw[t], self.raw[t + 1]
            sx, sy = v0[3], v0[4]
            ex, ey = self.ball_pre[t]
            if (ex, ey) == (v1[3], v1[4]):
                continue

            def bad(u):
                x, y = sx + (ex - sx) * u, sy + (ey - sy) * u
                for q in range(4):
                    o = 7 + 5 * q
                    qx = v0[o] + (v1[o] - v0[o]) * u
                    qy = v0[o + 1] + (v1[o + 1] - v0[o + 1]) * u
                    if (x - qx) ** 2 + (y - qy) ** 2 < RPB * RPB:
                        return True
                return not self._ball_inside(x, y)
            u_hit = None
            for k in range(1, 21):
                if bad(k / 20.0):
                    lo, hi = (k - 1) / 20.0, k / 20.0
                    for _ in range(8):
                        mid = (lo + hi) / 2
                        if bad(mid):
                            hi = mid
                        else:
                            lo = mid
                    u_hit = lo
                    break
            if u_hit is None or u_hit <= 0.02:
                continue
            hx, hy = sx + (ex - sx) * u_hit, sy + (ey - sy) * u_hit
            self.bpath[t] = (u_hit, (self.wx(hx), self.wy(hy)))
        # 球滚动：每步绕"速度的垂直方向"转 距离/半径
        r = self.RB * S
        q = (1.0, 0.0, 0.0, 0.0)
        self.broll = [q]
        for t in range(1, n + 1):
            if t in self.resets:
                self.broll.append(q)
                continue
            dx = self.ball[t][0] - self.ball[t - 1][0]
            dy = self.ball[t][1] - self.ball[t - 1][1]
            d = math.hypot(dx, dy)
            if d > 1e-6:
                ax, ay = -dy / d, dx / d           # 绕 (−dy, dx, 0) 转
                ang = d / r
                s = math.sin(ang / 2)
                q = _qnorm(_qmul((math.cos(ang / 2), ax * s, ay * s, 0.0), q))
            self.broll.append(q)
        # 画面用的朝向：在上面那条（逐步因果、限速转身）的基础上再做一次零相位高斯平滑（σ 1 步，不跨重新开球）。
        # 限速转身是"一步 0° → 一步 40°"地突然开始 / 停下，画面上一顿一顿；平滑后转身有起有收。判定逻辑仍用 self.head。
        self.head_disp = self._smooth_head(self.head, 1.0)
        self.kick_by_p = {p: sorted(k["t"] for k in self.kicks if k["p"] == p) for p in range(4)}
        self.kick_of = {(k["t"], k["p"]): k for k in self.kicks}
        self.touch_by_p = {p: sorted(set(e["t"] for e in self.touches if e["p"] == p)) for p in range(4)}
        self.touch_of = {(e["t"], e["p"]): e for e in self.touches}
        self.bump_by_p = {p: sorted(set(e["t"] for e in self.bumps if p in (e["a"], e["b"]))) for p in range(4)}
        self.bump_of = {}
        for e in self.bumps:
            self.bump_of.setdefault((e["t"], e["a"]), []).append(e["b"])
            self.bump_of.setdefault((e["t"], e["b"]), []).append(e["a"])

    def _smooth_head(self, head, sig):
        n = self.n
        R = int(math.ceil(3 * sig))
        ker = [math.exp(-0.5 * (j / sig) ** 2) for j in range(-R, R + 1)]
        bounds = sorted(set([0] + [r for r in self.resets if 0 < r <= n] + [n + 1]))
        out = [list(r) for r in head]
        for a, b in zip(bounds[:-1], bounds[1:]):
            for p in range(4):
                un = [head[a][p]]
                for t in range(a + 1, b):
                    un.append(un[-1] + _wrap(head[t][p] - head[t - 1][p]))
                L = len(un)
                for i in range(L):
                    sw = sv = 0.0
                    for j, w in enumerate(ker):
                        k = i + j - R
                        if 0 <= k < L:
                            sw += w
                            sv += w * un[k]
                    out[a + i][p] = _wrap(sv / sw)
        return out

    def _ball_inside(self, x, y):
        """球心是否还在球场里（离墙 ≥ RB；门口那段左右墙不存在）。"""
        W, H, C, r = self.W, self.H, self.CHAMFER, self.RB
        gy0, gy1 = (H - self.GOAL) / 2.0, (H + self.GOAL) / 2.0
        if y < r or y > H - r:
            return False
        if not (gy0 <= y <= gy1) and (x < r or x > W - r):
            return False
        k = r * math.sqrt(2)
        if x + y < C + k or (W - x) + y < C + k or x + (H - y) < C + k or (W - x) + (H - y) < C + k:
            return False
        return True

    # ------------------------------------------------------------------ 取某一时刻（gt 可以是小数）
    # 12-03 丝滑精修：
    #  · 人：整步时刻严格等于引擎位置，步与步之间用 Catmull-Rom 样条（速度连续，不再每 1/12 秒折一次）；不跨重新开球插值。
    #  · 朝向 / 速度 / 跑动距离 / 加速度：同样的样条（转身不再一顿一顿）。
    #  · 球：一步之内本来就是匀速直线（引擎每步一个速度），只是中间帧要把球推出人身判定圆——推出来的路线按弧长重新取点，
    #    一步之内匀速走完（以前推在人身上停一下再瞬移）。撞人 / 撞墙那一步的拐点时刻不变。
    #  · 球的高度：大力踢出时轻微离地、落地小弹两下再滚（ball_h）；任何触球、撞墙、踢球、进球时刻球都在地上，地面 x/y 不变。
    def _seg_nb(self, t0, t1):
        """样条的前后邻居步（不跨重新开球；没有就 None）。"""
        tm = t0 - 1 if (t0 >= 1 and t0 not in self.resets) else None
        tp = t1 + 1 if (t1 + 1 <= self.n and (t1 + 1) not in self.resets) else None
        return tm, tp

    @staticmethod
    def _cr(p0, p1, p2, p3, w):
        """均匀 Catmull-Rom（p0 / p3 可为 None：按直线外推，端点处退化成二次）。"""
        if p0 is None:
            p0 = 2 * p1 - p2
        if p3 is None:
            p3 = 2 * p2 - p1
        m1, m2 = (p2 - p0) * 0.5, (p3 - p1) * 0.5
        w2, w3 = w * w, w * w * w
        return (2 * w3 - 3 * w2 + 1) * p1 + (w3 - 2 * w2 + w) * m1 + (-2 * w3 + 3 * w2) * p2 + (w3 - w2) * m2

    def _players_raw(self, t0, t1, w, tm, tp):
        cr = self._cr
        pl = []
        for p in range(4):
            if w <= 0.0:
                x, y = self.pos[t0][p]
                a = self.acc[t0][p]
                pl.append(dict(x=x, y=y, head=self.head_disp[t0][p], spd=self.spd[t0][p], dist=self.dist[t0][p],
                               af=a[0], al=a[1], back=self.back[t0][p]))
                continue
            P = [self.pos[t][p] if t is not None else None for t in (tm, t0, t1, tp)]
            x = cr(*(q[0] if q is not None else None for q in P), w)
            y = cr(*(q[1] if q is not None else None for q in P), w)
            HD = self.head_disp
            h0 = HD[t0][p]
            h1 = h0 + _wrap(HD[t1][p] - h0)
            hm = h0 + _wrap(HD[tm][p] - h0) if tm is not None else None
            hp = h1 + _wrap(HD[tp][p] - h1) if tp is not None else None
            hh = cr(hm, h0, h1, hp, w)

            def sc(arr, i=None):
                f = (lambda t: arr[t][p]) if i is None else (lambda t: arr[t][p][i])
                return cr(f(tm) if tm is not None else None, f(t0), f(t1), f(tp) if tp is not None else None, w)
            sp = max(0.0, sc(self.spd))
            ds = sc(self.dist)
            pl.append(dict(x=x, y=y, head=hh, spd=sp, dist=ds, af=sc(self.acc, 0), al=sc(self.acc, 1),
                           back=self.back[t0][p] if w < 0.5 else self.back[t1][p]))
        if w > 0.0:
            # 补出来的中间帧里人和人不许叠在一起（引擎在每步末尾推开，画面在中间帧提前推开；整步那一帧不变）
            R2 = 2 * self.RP * S
            for a in range(4):
                for b in range(a + 1, 4):
                    dx, dy = pl[b]["x"] - pl[a]["x"], pl[b]["y"] - pl[a]["y"]
                    d = math.hypot(dx, dy)
                    if 1e-6 < d < R2:
                        k = (R2 - d) / 2 / d
                        pl[a]["x"] -= dx * k
                        pl[a]["y"] -= dy * k
                        pl[b]["x"] += dx * k
                        pl[b]["y"] += dy * k
        return pl

    def _tw(self, gt):
        gt = max(0.0, min(float(self.n), gt))
        t0 = int(math.floor(gt))
        t1 = min(self.n, t0 + 1)
        w = gt - t0
        if t1 in self.resets or t1 == t0:
            w = 0.0
        return gt, t0, t1, w

    def players_at(self, gt):
        gt, t0, t1, w = self._tw(gt)
        tm, tp = self._seg_nb(t0, t1)
        return self._players_raw(t0, t1, w, tm, tp)

    def _ball_lin(self, t0, w):
        """引擎这一步里球的原始折线（撞人 / 撞墙先走到接触点再弹出）。"""
        t1 = min(self.n, t0 + 1)
        (bx0, by0), (bx1, by1) = self.ball[t0], self.ball[t1]
        bp = self.bpath.get(t0)
        if bp is not None and w > 0:
            u, (hx, hy) = bp
            if w <= u:
                k = w / u
                return (bx0 + (hx - bx0) * k, by0 + (hy - by0) * k)
            k = (w - u) / (1 - u)
            return (hx + (bx1 - hx) * k, hy + (by1 - hy) * k)
        return (bx0 + (bx1 - bx0) * w, by0 + (by1 - by0) * w)

    def _push_ball(self, bx, by, pl):
        R1 = (self.RP + self.RB) * S
        for q in pl:
            dx, dy = bx - q["x"], by - q["y"]
            d = math.hypot(dx, dy)
            if 1e-6 < d < R1:
                bx, by = q["x"] + dx / d * R1, q["y"] + dy / d * R1
        return bx, by

    def _ball_tab(self, t0):
        """这一步里"推出人身后"的球路线，按弧长重新取点（一步之内匀速）。不需要推的步返回 None（直接用原始折线）。"""
        if not hasattr(self, "_btab"):
            self._btab = {}
        if t0 in self._btab:
            return self._btab[t0]
        res = None
        t1 = min(self.n, t0 + 1)
        if t1 != t0 and t1 not in self.resets:
            tm, tp = self._seg_nb(t0, t1)
            bp = self.bpath.get(t0)
            cuts = [0.0, bp[0], 1.0] if bp is not None else [0.0, 1.0]
            K = 24
            segs, moved = [], 0.0
            for lo, hi in zip(cuts[:-1], cuts[1:]):
                pts = []
                for j in range(K + 1):
                    u = lo + (hi - lo) * j / K
                    bx, by = self._ball_lin(t0, u)
                    if 0.0 < u < 1.0:
                        qx, qy = self._push_ball(bx, by, self._players_raw(t0, t1, u, tm, tp))
                        moved = max(moved, math.hypot(qx - bx, qy - by))
                        bx, by = qx, qy
                    pts.append((bx, by))
                cum = [0.0]
                for j in range(K):
                    cum.append(cum[-1] + math.hypot(pts[j + 1][0] - pts[j][0], pts[j + 1][1] - pts[j][1]))
                segs.append((lo, hi, pts, cum))
            if moved > 1e-4:
                res = segs
        self._btab[t0] = res
        return res

    def ball_at(self, gt):
        gt, t0, t1, w = self._tw(gt)
        if w <= 0.0:
            return self.ball[t0]
        tab = self._ball_tab(t0)
        if tab is None:
            return self._ball_lin(t0, w)
        for lo, hi, pts, cum in tab:
            if w <= hi or hi >= 1.0:
                L = cum[-1]
                if L < 1e-9:
                    return pts[0]
                s = (w - lo) / (hi - lo) * L
                j = max(0, min(len(cum) - 2, bisect.bisect_right(cum, s) - 1))
                seg = cum[j + 1] - cum[j]
                k = (s - cum[j]) / seg if seg > 1e-12 else 0.0
                return (pts[j][0] + (pts[j + 1][0] - pts[j][0]) * k, pts[j][1] + (pts[j + 1][1] - pts[j][1]) * k)
        return self._ball_lin(t0, w)

    def ball_vel(self, gt, e=0.05):
        """球在画面上的速度（米/步，按插值后的位置差分；不跨重新开球）。"""
        gt, t0, t1, w = self._tw(gt)
        a, b = gt - e, gt + e
        if w <= 0.0 and t0 + 1 in self.resets:
            b = gt
        if a < t0 and t0 in self.resets:
            a = float(t0)
        if b > self.n:
            b = float(self.n)
        if b - a < 1e-6:
            return (0.0, 0.0)
        p, q = self.ball_at(a), self.ball_at(b)
        return ((q[0] - p[0]) / (b - a), (q[1] - p[1]) / (b - a))

    # ------------------------------------------------------------------ 球离地（只加高度，不动地面轨迹）
    HOP_G = 0.08          # 画面重力（米/步²；12 步/秒时约 11.5 米/秒²）
    HOP_E = 0.5           # 每次落地竖直速度保留一半（高度 ×0.25、时长 ×0.5）
    HOP_BASE = {"clear": 0.09, "shot": 0.06, "pass": 0.0}      # 力度 1 时第一跳的高度（米；球直径 0.43，人约 0.6 高——再高从镜头看就像挑过人头），再乘 0.7～1.3 的随机（按踢球那一步定，可复现）

    def _ball_events(self):
        """球"必须在地上"的时刻：踢球、撞人、撞墙、速度突变、进球、重新开球。"""
        ev = set(float(k["t"]) for k in self.kicks)
        for e in self.touches:
            bp = self.bpath.get(e["t"])
            ev.add(e["t"] + (bp[0] if bp else 1.0))
        for t, bp in self.bpath.items():
            ev.add(t + bp[0])
        for g in self.goals:
            ev.add(float(g["t"]))
        for r in self.resets:
            ev.add(float(r))
            ev.add(float(r - 1))
        for t in range(1, self.n):
            if t in self.resets or (t + 1) in self.resets:
                continue
            ax, ay = self.ball[t][0] - self.ball[t - 1][0], self.ball[t][1] - self.ball[t - 1][1]
            bx, by = self.ball[t + 1][0] - self.ball[t][0], self.ball[t + 1][1] - self.ball[t][1]
            la, lb = math.hypot(ax, ay), math.hypot(bx, by)
            if la < 0.02 and lb < 0.02:
                continue
            if la < 1e-6 or lb < 1e-6:
                ev.add(float(t))
                continue
            cos = (ax * bx + ay * by) / (la * lb)
            if cos < 0.9985 or not (0.9 <= lb / la <= 1.0 + 1e-6):
                ev.add(float(t))
        return sorted(ev)

    def _hops(self):
        """每次大力踢球之后的一串小抛物线 (起点步, 时长步, 高度米)。落地时刻正好卡在下一次"必须在地上"的时刻之前。"""
        ev = self._ball_events()
        g, e = self.HOP_G, self.HOP_E
        hops = []
        for k in self.kicks:
            base = self.HOP_BASE.get(k["kind"], 0.0)
            t = k["t"]
            if base <= 0 or t + 1 > self.n:
                continue
            v = math.hypot(*self.bvel[t + 1]) if t + 1 < len(self.bvel) else 0.0
            if v < 0.55:
                continue
            r = math.sin(t * 12.9898 + k["p"] * 78.233) * 43758.5453
            r -= math.floor(r)
            H = base * max(0.0, min(1.0, k["power"])) * min(1.0, v / 1.1) * (0.7 + 0.6 * r)
            if H < 0.015:
                continue
            j = bisect.bisect_right(ev, t + 1e-6)
            dmax = (ev[j] - t) if j < len(ev) else (self.n - t)
            if dmax < 2.0:          # 马上又要碰到东西：不离地
                continue
            seq = []
            h = H
            while h > 0.006 and len(seq) < 6:
                seq.append((math.sqrt(8 * h / g), h))
                h *= e * e
            ends, c = [], 0.0
            for d_, _ in seq:
                c += d_
                ends.append(c)
            if ends[-1] > dmax:
                kk = next(i for i, x in enumerate(ends) if x >= dmax)
                sc = dmax / ends[kk]
                seq = [(d_ * sc, h_ * sc * sc) for d_, h_ in seq[:kk + 1]]
            t0 = float(t)
            for d_, h_ in seq:
                hops.append((t0, d_, h_))
                t0 += d_
        hops.sort()
        self.hops = hops
        self._hop_t = [h[0] for h in hops]

    def ball_h(self, gt):
        """球心离地高度（米，球半径以上的部分）。"""
        if not hasattr(self, "hops"):
            self._hops()
        i = bisect.bisect_right(self._hop_t, gt) - 1
        if i < 0:
            return 0.0
        t0, d, H = self.hops[i]
        u = (gt - t0) / d
        if not (0.0 <= u <= 1.0):
            return 0.0
        return 4.0 * H * u * (1.0 - u)

    def ball_vz(self, gt):
        if not hasattr(self, "hops"):
            self._hops()
        i = bisect.bisect_right(self._hop_t, gt) - 1
        if i < 0:
            return 0.0
        t0, d, H = self.hops[i]
        u = (gt - t0) / d
        if not (0.0 <= u <= 1.0):
            return 0.0
        return 4.0 * H * (1.0 - 2.0 * u) / d

    def state(self, gt):
        """返回插值后的状态 dict：players[p] = (X, Y, head, spd, dist, af, al, back)，ball = (X, Y)，broll，score。
        gt 落在"进球那一步 → 重新开球那一步"之间时不插值（停在进球那一步）。"""
        gt, t0, t1, w = self._tw(gt)
        out = dict(t=gt, t0=t0, w=w)
        tm, tp = self._seg_nb(t0, t1)
        pl = self._players_raw(t0, t1, w, tm, tp)
        bx, by = self.ball_at(gt)
        if 0.0 < w:
            bx, by = self._push_ball(bx, by, pl)       # 兜底（弧长表已经推过，这里只修样本之间的毫米级误差）
        out["players"] = pl
        out["ball"] = (bx, by)
        out["bvel"] = self.bvel[t0]
        q0, q1 = self.broll[t0], self.broll[t1]
        if sum(a * b for a, b in zip(q0, q1)) < 0:
            q1 = tuple(-c for c in q1)
        out["broll"] = _qnorm(tuple(a + (b - a) * w for a, b in zip(q0, q1)))
        out["score"] = self.score[t0]
        return out

    def goal_index_at(self, t):
        for i, g in enumerate(self.goals):
            if g["t"] == t:
                return i
        return None

    def describe(self):
        return "%s  %s %d : %d %s  （%d 步，%d 球，%d 次踢球）" % (
            os.path.basename(self.path), self.team_names[0], self.final[0], self.final[1], self.team_names[1],
            self.n, len(self.goals), len(self.kicks))


if __name__ == "__main__":
    import sys
    m = Match(sys.argv[1])
    print(m.describe())
    print("keys", m.keys, "labels", m.labels)
    print("goals", m.goals[:5])
    print(m.state(100.5)["players"][0])
