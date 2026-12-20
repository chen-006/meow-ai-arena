# -*- coding: utf-8 -*-
"""一局格斗的"中立格式"：渲染器只认这个。来源有两种，都在别的文件里转成它：
  choreo.py        —— 手写的动作脚本（样片用）
  engine_replay.py —— 引擎回放（回放格式.md 出来以后接）

约定（纯 Python，不依赖 Blender）：
  * 游戏每秒 FPS = 30 步；坐标单位米；x 向右，z 向上，地面 z = 0；玩法只在 y = 0 这个平面上。
  * 每个选手每一步一条 FState：位置、朝向（+1 朝右 / -1 朝左）、当前动作名、动作已进行几步、血量、能量、防御值。
  * 事件 events：[{s: 步, type: ..., ...}]，特效、顿帧、震屏、镜头、信息栏都只看事件和逐步状态。
  * 飞行道具 projs：[{id, owner, kind, s0, s1, x0, z0, vx, vz, end}]，位置按匀速算（引擎回放可以改成逐步给）。

动作名（渲染器认得的全集，见 moves.py）：
  idle run dash jump jump2 fall land drop  l1 l2 l3 launcher air_down  guard guard_hit
  throw thrown hit launched slammed knock down getup  ki super_charge super_fire
  tele_out hidden tele_in sub_out sub_in  ko win
"""
import math

FPS = 30


class FState:
    __slots__ = ("x", "z", "face", "act", "t", "dur", "hp", "en", "gd", "vis", "st", "sub", "sk", "inv", "air", "lk", "tg",
                 "combo", "ph", "alive", "fade", "hit", "f", "ex", "ez")

    def __init__(self, x=0.0, z=0.0, face=1, act="idle", t=0, dur=0, hp=1000, en=0.0, gd=1.0, vis=True, st=0, sub=0, sk=-1,
                 inv=0, air=False, lk=-1, tg=-1, combo=0, ph=None, alive=True, fade=0.0, hit=0, f=0):
        self.x, self.z, self.face, self.act, self.t, self.dur = x, z, face, act, t, dur
        self.hp, self.en, self.gd, self.vis = hp, en, gd, vis
        # 引擎回放才有的：状态号、技能阶段、技能号、无敌、在空中、谁抓着我、目标、挨了几下、招式三段 (s, a, r)、还在场上、消散进度
        self.st, self.sub, self.sk, self.inv, self.air, self.lk, self.tg = st, sub, sk, inv, air, lk, tg
        self.combo, self.ph, self.alive, self.fade = combo, ph, alive, fade
        # 第三轮：这一招碰到人没有（0/1/2）、引擎帧号 f（1 起）、引擎位置（米，未做贴身分开；判定框用）
        self.hit, self.f, self.ex, self.ez = hit, f, x, z


class Match:
    def __init__(self):
        self.n = 0                      # 步数
        self.stage = dict(width=24.0, height=12.0, platforms=[], theme="bamboo", wall=11.6)
        self.fighters = []              # [{key, name, color, skill}]
        self.st = []                    # st[i] = [FState] * n
        self.events = []
        self.projs = []
        self.hp_max = 1000
        self.clock0 = 60.0              # 第 0 步时倒计时显示多少秒
        self.mode = 0                   # 0 一对一 / 1 四人混战
        self.objs = None                # 引擎回放：objs[步] = [dict(kind, owner, x, z, vx, vz, age, arg)]
        self.wall = None                # 引擎回放：wall[步] = 安全区半宽（米，场地中心 = 0）
        self.end_step = None            # 引擎终局那一步（之后是渲染器补的收尾步：倒下、获胜）
        self.rank = {}
        # 第八轮（12-16，接口 v2）：队伍、Boss、每人体力上限、台词。旧回放：各自一队、没有 Boss、上限 = hp_max、没有台词
        self.teams = None               # teams[座位] = 队号（只有组队局才有意义）
        self.boss = -1                  # Boss 座位，-1 = 没有
        self.boss_pct, self.give_pct = 100, 0
        self.hp_maxs = None             # hp_maxs[座位] = 血条分母（Boss 加血后更大）
        self.hp_starts = None
        self.says = []                  # [dict(s 步, who, trig OPEN/SUPER/COUNTER/KO/LAST/WIN, dur 步, text)]
        self.winner_team = -1           # 组队：胜队号；-1 = 平局 / 不是组队
        self.cuts = []                  # 样片用：剪掉的游戏步区间 [(a, b)]（时间表跳过，接缝处一个转场）

    # 第八轮：队伍 / Boss / 体力上限（旧回放都有默认值）
    def team_mode(self):
        return self.mode == 2 and self.teams is not None

    def team_of(self, i):
        return self.teams[i] if self.teams else i

    def same_team(self, a, b):
        return a is not None and b is not None and a >= 0 and b >= 0 and a != b and self.team_mode() and \
            self.team_of(a) == self.team_of(b)

    def hpmax(self, i):
        return self.hp_maxs[i] if self.hp_maxs else self.hp_max

    def team_ids(self):
        """出现过的队号（按第一次出现的座位排）。"""
        out = []
        for i in range(len(self.fighters)):
            t = self.team_of(i)
            if t not in out:
                out.append(t)
        return out

    def wall_at(self, g):
        if not self.wall:
            return None
        k = int(max(0, min(len(self.wall) - 1, g)))
        k2 = min(k + 1, len(self.wall) - 1)
        fr = g - int(g)
        return self.wall[k] + (self.wall[k2] - self.wall[k]) * fr

    def objs_at(self, g):
        """游戏时刻 g 场上的物件（引擎回放）：按 (kind, owner) 和位置连续，跟下一步同一物件插值。"""
        if not self.objs:
            return []
        k = int(max(0, min(len(self.objs) - 1, g)))
        fr = g - k
        A = self.objs[k]
        B = self.objs[min(k + 1, len(self.objs) - 1)]
        out = []
        for o in A:
            best, bd = None, 1e9
            for q in B:
                if q["kind"] == o["kind"] and q["owner"] == o["owner"]:
                    d = abs(q["x"] - o["x"]) + abs(q["z"] - o["z"])
                    if d < bd:
                        best, bd = q, d
            o2 = dict(o)
            if best is not None and bd < 3.0:
                o2["x"] = o["x"] + (best["x"] - o["x"]) * fr
                o2["z"] = o["z"] + (best["z"] - o["z"]) * fr
            o2["age"] = o["age"] + fr
            out.append(o2)
        return out

    # ---------------------------------------------------------------- 取样
    def at(self, i, g):
        """第 i 个选手在游戏时刻 g（可以是小数步）的样子：位置线性插值，动作取 floor(g) 那一步并把小数部分加进 t。"""
        S = self.st[i]
        g = max(0.0, min(self.n - 1.0, g))
        k = int(math.floor(g))
        fr = g - k
        a = S[k]
        b = S[min(k + 1, self.n - 1)]
        out = dict(x=a.x + (b.x - a.x) * fr, z=a.z + (b.z - a.z) * fr, face=a.face, act=a.act,
                   t=a.t + fr, dur=a.dur, hp=a.hp, en=a.en, gd=a.gd, vis=a.vis, step=k, st=a.st, sub=a.sub, sk=a.sk,
                   inv=a.inv, air=a.air, lk=a.lk, tg=a.tg, combo=a.combo, ph=a.ph, alive=a.alive, fade=a.fade,
                   hit=a.hit, f=a.f)
        if b.act != a.act or abs(b.x - a.x) > 1.5:       # 换动作 / 瞬移的那一步不插值位置
            out["x"], out["z"] = a.x, a.z
        # 速度（米 / 步）：中心差分
        p = S[max(k - 1, 0)]
        q = S[min(k + 2, self.n - 1)]
        span = max(1, min(k + 2, self.n - 1) - max(k - 1, 0))
        out["vx"] = (q.x - p.x) / span
        out["vz"] = (q.z - p.z) / span
        # 上一个动作（做过渡用）
        k0 = k - a.t
        if k0 >= 1:
            pv = S[int(k0) - 1]
            out["prev"] = pv.act
            out["prev_t"] = pv.t
        else:
            out["prev"] = None
            out["prev_t"] = 0
        # 朝向刚换过：给转身插值
        out["turn"] = None
        for j in range(1, 5):
            if k - j < 0:
                break
            if S[k - j].face != a.face:
                out["turn"] = (j - 1 + fr) / 4.0
                break
        return out

    def proj_at(self, g):
        """游戏时刻 g 场上的飞行道具：[(proj, x, z, age)]。"""
        out = []
        for p in self.projs:
            if p["s0"] <= g <= p["s1"]:
                a = g - p["s0"]
                out.append((p, p["x0"] + p["vx"] * a, p["z0"] + p.get("vz", 0.0) * a, a))
        return out

    def events_of(self, typ):
        return [e for e in self.events if e["type"] == typ]

    def surface_below(self, x, z):
        """x 处、高度 z 以下最近的落脚面（平台顶或地面）。"""
        best = 0.0
        for (x0, x1, pz) in self.stage.get("platforms", []):
            if x0 - 0.1 <= x <= x1 + 0.1 and pz <= z + 0.05 and pz > best:
                best = pz
        return best
