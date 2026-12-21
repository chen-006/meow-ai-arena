# -*- coding: utf-8 -*-
r"""引擎回放（FIGHT-REPLAY 2，见 08_算法题\A13_格斗对决\引擎\回放格式.md）→ match.Match。第二轮（11-30）重写。

坐标：引擎 x 0..W 毫米、y 向上 → 这里 x = x/1000 - W/2000（场地中心 = 0），z = y/1000。
动作：状态号 st → 渲染器动作名（act_of）；攻击类、技能、大招把招式表的 (起手 s, 判定 a, 收招 r) 放进 FState.ph，
      moves.py 按这三段摆"预备 → 爆发 → 收招停顿"，所以出拳的最远点正好落在引擎的判定帧上。
贴身分开：两人同一高度、水平距离不到 SEP 米时，画的时候各往外让一点（大头小人比引擎的身体宽），平滑过。
收尾：引擎在 KO 那一步就结束；这里补 EXT 步：倒下的人被打飞、落地弹一下、躺平；赢的人落地后摆获胜姿势。
      四人局中途倒下的人同样补一段飞出去 → 躺 → 化成方块散掉（vis=False）。
选手造型：环境变量 FIGHT_ROSTER="kimi,opus"（按座位），不够的按默认名单补。
"""
import math
import os

from match import Match, FState
import voxchars
import jianghu13 as J

SKILL_EN = {0: "blink", 1: "wave", 2: "counter", 3: "rush", 4: "chain", 5: "mine"}
SKILL_CN = {0: "瞬身", 1: "气功波", 2: "架势反击", 3: "突进斩", 4: "锁链", 5: "地雷"}
DEFAULT_ROSTER = ["kimi", "opus", "qwen", "grok", "deepseek", "mimo", "glm"]
# 招式号 → 命中的分量（火花大小、顿帧、震屏）
HIT_KIND = {0: "light", 1: "light", 2: "kick", 3: "heavy", 4: "launcher", 5: "light", 6: "kick", 7: "smash", 8: "throw",
            9: "kick", 10: "wave", 11: "heavy", 12: "heavy", 13: "light", 14: "boom", 15: "super", 16: "beam", 17: "super",
            18: "super", 19: "super", 20: "boom"}
ST_MOVE = {2: 0, 3: 1, 4: 2, 5: 3, 6: 4, 7: 5, 8: 6, 9: 7, 11: 8}
ST_ACT = {1: "guard", 2: "l1", 3: "l2", 4: "l3", 5: "heavy", 6: "launcher", 7: "air_kick", 8: "air_heavy", 9: "slam",
          10: "land", 11: "throw", 12: "throwing", 13: "thrown", 14: "dash", 15: "hit", 17: "down", 18: "getup",
          19: "guard_hit", 20: "dizzy", 23: "locked", 24: "pulled", 25: "counter_strike", 26: "sub_in", 28: "jumpsq"}
SEP = 1.2            # 贴身时画面上最少隔开多少米（中心距）。第三轮：分开以后碰不到的那几次命中 / 投会自动收回（见 _separate 末尾）
EXT = 220            # 终局后补几步（第八轮 110 → 140：胜利台词要在终局画面上停够 60 步；12-16 美化 140 → 220：读秒判定板 + 胜利动作；
                     # 补步只在终局之后，时间表按 TAIL 截，KO 局不受影响）
WIN_AT = 44          # 终局后第几步开始摆胜利动作（原来 26；12-16 美化：KO 慢放 + 推近挨打的人以后，镜头第 42 步才切到胜者，动作留到切过来再做）
WIN_AT_TIME = 98     # 读秒局：时间到 → 判定板（timeline.JUDGE = 96 步）→ 获胜镜头，判完再摆
KNEEL_AT_TIME = 70   # 读秒局输的人：判定板盖"胜"字印那一刻（约第 68 步）腿一软
SEP_WIN = 2.1        # 12-18：获胜镜头里，赢的人和倒在地上的人至少隔开几米（躺平的人约 1.8 米长）
BACK_Q, BACK_V = 26, 0.085    # 12-18：离得近就在摆胜利动作之前 26 步开始往后撤，每步 8.5 厘米
WIN_STAGGER = 5      # 12-16：组队 / 围攻赢了的一队依次错开几步起势
FADE_AFTER = 55      # 四人局中途倒下的人：倒下后几步开始散掉


def _skill_act(st, sk, sub, f):
    """技能 / 大招 → 动作名。"""
    if st == 21:
        if sk == 0:
            return "tele_out" if sub == 0 else "tele_in"
        return {1: "ki", 2: "counter_stance", 3: "rush", 4: "chain_throw", 5: "mine_place"}.get(sk, "ki")
    # 大招：起手统一蓄力（切立绘），之后按技能
    if sub == 0:
        return "super_charge"
    if sk == 0:
        return "xblink"
    if sk == 1:
        return "super_fire"
    if sk == 2:
        return "counter_stance"
    if sk == 3:
        return "xrush" if sub == 3 else "rush"
    if sk == 4:
        return "xchain" if sub == 3 else "chain_throw"
    return "mine_slam"


def _key_of(name):
    """回放里的选手名 → 造型 key（11-30 新四位时加）：名字就是 key（不分大小写，如 Sonnet / Haiku / Terra / Luna），
    或以某个 key 开头（如 sonnet_v2）时用那个造型；对不上返回 None（照旧按默认名单补）。"""
    n = (name or "").lower()
    keys = [k for k in voxchars.KEYS + voxchars.EXTRA]
    if n in keys:
        return n
    hit = [k for k in keys if n.startswith(k)]
    if hit:
        return max(hit, key=len)
    for pre, k in KEY_ALIAS:                       # 12-15 外模四位：模型名不以 key 开头的（Command A+ → cohere，MBZUAI / IFM 的 K2 → k2）
        if n.startswith(pre) and k in keys:
            return k
    return None


KEY_ALIAS = (
    ("command", "cohere"), ("mbzuai", "k2"), ("ifm/", "k2"), ("ifm-", "k2"), ("ifm_", "k2"),
    ("阶跃", "step"), ("千问", "qwen"), ("智谱", "glm"), ("zhipu", "glm"), ("z-ai/glm", "glm"), ("海螺", "minimax"),
    # 12-15 非美模备选（尚无独立体素造型，暂映射到本场未出场的占位造型，避免与场上选手撞衫）
    ("lg", "astra"), ("exaone", "astra"), ("k-exaone", "astra"), ("k_exaone", "astra"),
    ("upstage", "sol"), ("solar", "sol"),
)


def load(path):
    roster = [r.lower() for r in os.environ.get("FIGHT_ROSTER", "").split(",") if r]
    m = Match()
    moves, plats, players, cfg = {}, [], [], {}
    S, E, results = [], [], {}
    W, H, n = 32000, 16000, 2
    end = None
    roles, names, says, xwin = {}, {}, [], None          # 第八轮（12-16）：接口 v2 的 X_ROLE / X_NAME / X_SAY / X_WIN
    with open(path, encoding="utf-8") as fh:
        for line in fh:
            p = line.split()
            if not p:
                continue
            k = p[0]
            if k.startswith("X_"):
                if k == "X_ROLE" and len(p) >= 5:
                    roles[int(p[1])] = (int(p[2]), int(p[3]), int(p[4]))
                elif k == "X_NAME" and len(p) >= 2:
                    names[int(p[1])] = line.rstrip("\r\n").split(" ", 2)[2].strip() if len(p) >= 3 else ""
                elif k == "X_SAY" and len(p) >= 6:
                    txt = line.rstrip("\r\n").split(" ", 5)[5].strip()
                    says.append(dict(t=int(p[1]), who=int(p[2]), trig=p[3], dur=int(p[4]), text=txt))
                elif k == "X_WIN" and len(p) >= 2:
                    xwin = int(p[1])
                continue                                        # X_CALL 只给复盘用，渲染不画
            if k == "CFG":
                cfg.update(kv.split("=", 1) for kv in p[1:] if "=" in kv)
            elif k == "MODE":
                m.mode = int(p[1])
            elif k == "MOVE":
                moves[int(p[1])] = [int(v) for v in p[3:]]
            elif k == "FIELD":
                W, H = int(p[1]), int(p[2])
            elif k == "PLAT":
                plats.append((int(p[2]), int(p[3]), int(p[4])))
            elif k == "PLAYERS":
                n = int(p[1])
            elif k == "PLAYER":
                players.append((int(p[1]), p[2], int(p[3])))
            elif k == "THEME":
                m.stage["theme"] = p[1]
            elif k == "MAPNAME":
                m.stage["map"] = p[1]
            elif k == "TITLE":
                m.stage["title"] = p[1]
            elif k == "S":
                parts = line.strip().split("|")
                t = int(parts[0].split()[1])
                ch = [list(map(int, parts[j].split())) for j in range(1, n + 1)]
                nobj = int(parts[n + 1]) if len(parts) > n + 1 and parts[n + 1].strip() else 0
                ob = [list(map(int, parts[n + 2 + j].split())) for j in range(nobj)]
                S.append((t, ch, ob))
            elif k == "E":
                E.append(p[1:])
            elif k == "END":
                end = (int(p[1]), int(p[2]), p[3])
            elif k == "RESULT":
                kv = dict(q.split("=", 1) for q in p[2:] if "=" in q)
                results[int(p[1])] = kv
    # 终局 S 行和最后一步的 S 行同号时去重
    S.sort(key=lambda q: q[0])
    ded = []
    for q in S:
        if ded and ded[-1][0] == q[0]:
            ded[-1] = q
        else:
            ded.append(q)
    S = ded
    X = lambda x: x / 1000.0 - W / 2000.0
    Z = lambda y: y / 1000.0
    m.stage.update(platforms=[(X(a), X(b), Z(y)) for (a, b, y) in plats], width=W / 1000.0, height=H / 1000.0,
                   wall=W / 2000.0)
    m.hp_max = int(cfg.get("HP", 1000))
    m.clock0 = int(cfg.get("STEPS", 1800)) / 30.0
    sh_t, sh_e, sh_min = int(cfg.get("SHRINK_T", 600)), int(cfg.get("SHRINK_END", 1350)), int(cfg.get("SHRINK_MIN", 3000))
    m.shrink = (sh_t, sh_e)
    # 12-19 第38局开关：FIGHT_NAMES_MAP="2:BOSS · GPT-6.3,3:Gemini Helium" 覆盖指定座位的显示名并取消蒙面标记（不设则零影响）
    name_ovr = {}
    for item in os.environ.get("FIGHT_NAMES_MAP", "").split(","):
        if ":" in item:
            k_, v_ = item.split(":", 1)
            try:
                name_ovr[int(k_.strip())] = v_.strip()
            except ValueError:
                pass
    used = set()
    for (seat, name, sk) in players:
        # 12-16 美化：正式选手的程序名（deepseek / neon / gptfull……）→ 造型、显示名、江湖名号（jianghu13）；蒙面高手揭面前用蒙面造型
        jk, jname, jpf = J.resolve(name)
        if jk is None and names.get(seat):
            jk, jname, jpf = J.resolve(names[seat])
        key = roster[seat] if seat < len(roster) else None
        if not key:
            key = jk or _key_of(name)
        if not key and names.get(seat):
            key = _key_of(names[seat])                  # 第八轮：程序标识对不上造型时再试显示名
        if not key:
            key = [r for r in DEFAULT_ROSTER if r not in used][0]
        used.add(key)
        # 第八轮：有 X_NAME 就用显示名（信息栏、名牌、气泡、横幅都用它）；12-16：对得上选手资料的用资料里的名字
        disp = name_ovr.get(seat) or jname or names.get(seat) or voxchars.label(key)
        is_m = False if seat in name_ovr else J.is_masked(name)
        m.fighters.append(dict(key=key, name=disp, color=voxchars.color(key), skill=SKILL_EN.get(sk, "wave"),
                               skill_name=SKILL_CN.get(sk, ""), bot=name, prog=name,
                               title=(jpf or {}).get("title", ""), weapon=(jpf or {}).get("weapon", ""),
                               intro=(jpf or {}).get("intro", ""), masked=is_m,
                               model=(jpf or {}).get("name", disp)))
    for seat, kv in results.items():
        m.rank[seat] = int(kv.get("rank", 0))
    # 第八轮：队伍、Boss、每人体力上限（旧回放：各自一队，上限 = HP）
    hp0 = int(cfg.get("HP", 1000))
    nn = len(players)
    if roles:
        m.teams = [roles.get(i, (i, hp0, hp0))[0] for i in range(nn)]
        m.hp_maxs = [roles.get(i, (i, hp0, hp0))[1] for i in range(nn)]
        m.hp_starts = [roles.get(i, (i, hp0, hp0))[2] for i in range(nn)]
    m.boss = int(cfg.get("BOSS", -1)) if m.mode == 2 else -1
    m.boss_pct = int(cfg.get("BOSS_PCT", 100))
    m.give_pct = int(cfg.get("GIVE_PCT", 0))
    m.winner_team = xwin if (xwin is not None and m.mode == 2) else -1
    for f in m.fighters:
        f["team"] = None
    if m.team_mode():
        for i, f in enumerate(m.fighters):
            f["team"] = m.team_of(i)
    t0 = S[0][0]
    N = len(S)
    m.end_step = N - 1
    # 二段跳：事件之后 11 步算翻跟头
    j2 = {}
    for e in E:
        if e[1] == "JUMP2":
            j2.setdefault(int(e[2]), []).append(int(e[0]) - t0)
    blink_s = {}
    for e in E:
        if e[1] == "BLINK":
            blink_s.setdefault(int(e[2]), []).append(int(e[0]) - t0)
    # ---------------------------------------------------------------- 逐步状态
    # 第三轮：画面第 k 帧 = 第 k 步执行的那一帧（S(k) 的状态 / 帧号）摆在这一步结算完的位置（S(k+1) 的 x, y）——
    # 引擎的近身判定、HIT 事件的位置都用"移动之后"的位置，所以画面上打到的那一帧位置也对得上。
    # 从站立 / 连段取消按下的招：按下那一步执行第 1 帧，但 S(k) 还是旧状态、S(k+1) 才是 f = 2；这里把第 k 帧补成第 1 帧。
    NOW_ST = {1, 2, 3, 4, 5, 6, 7, 8, 9, 11, 14, 21, 22, 26, 28}
    for i in range(n):
        L = []
        for idx, (t, ch, ob) in enumerate(S):
            c = list(ch[i])
            nx = S[min(idx + 1, len(S) - 1)][1][i]
            if nx[5] in NOW_ST and nx[6] == 2 and (c[5] != nx[5] or c[6] != 1):
                c[5], c[6], c[7], c[17], c[18], c[24] = nx[5], 1, nx[7], 0, 0, nx[24]
                c[4] = nx[4]
                c[29] = nx[29] if nx[5] in (14, 21, 22, 26) else c[29]
            x, y, vx, vy = nx[0], nx[1], nx[2], nx[3]
            face, st, f, ln, hp, en, gd = c[4:11]
            plat, combo, sub, skill, lk, tg, inv = nx[14], c[15], c[17], c[26], c[27], c[28], c[29]
            hitf = c[18]
            air = plat == -2
            s = t - t0
            ph = None
            tt = f - 1
            if st == 0:
                act = ("jump" if vy > 0 else "fall") if air else ("idle" if abs(vx) <= 20 else ("run" if vx * face > 0 else "backstep"))
                if air:
                    for sj in j2.get(i, []):
                        if 0 <= s - sj <= 11:
                            act, tt = "jump2", s - sj - 1
            elif st == 16:
                act = "launched" if vy > 0 else "knock"
            elif st in (21, 22):
                act = _skill_act(st, skill, sub, f)
                mv = moves.get((9 if st == 21 else 15) + skill)
                if mv:
                    ph = (mv[0], mv[1], mv[2])
                if act == "tele_out" and f > 4:
                    act = "hidden"
                if act == "tele_in":
                    bs = [b for b in blink_s.get(i, []) if b <= s]
                    tt = s - bs[-1] - 1 if bs else 0
            elif st == 27:
                act = "ko"
            else:
                act = ST_ACT.get(st, "idle")
                if st in ST_MOVE and ST_MOVE[st] in moves:
                    mv = moves[ST_MOVE[st]]
                    ph = (mv[0], mv[1], mv[2])
            L.append(FState(X(x), Z(y), face, act, tt, ln if ln > 0 else 0, hp, en / 1000.0, gd / 1000.0, act != "hidden",
                            st=st, sub=sub, sk=skill, inv=inv, air=air, lk=lk, tg=tg, combo=combo, ph=ph, hit=hitf, f=f))
        m.st.append(L)
    # ---------------------------------------------------------------- 物件、墙
    # 物件同样取这一步结算完的样子（S(k+1)）；这一步里打中人 / 撞墙 / 对撞消失的气功波补画在它移动之后的位置（dying = 1）
    m.objs = []
    for idx, (t, ch, ob) in enumerate(S):
        nob = S[min(idx + 1, len(S) - 1)][2]
        cur = [dict(kind=o[0], owner=o[1], x=X(o[2]), z=Z(o[3]), vx=o[4], vz=o[5], age=o[6], arg=o[7],
                    arg_x=X(o[7]) if o[0] == 2 else None, dying=0) for o in nob]
        for o in ob:
            if o[0] != 1:
                continue
            x2 = o[2] + o[4]
            if not any(q[0] == 1 and q[1] == o[1] and abs(q[2] - x2) < 5 for q in nob):
                cur.append(dict(kind=1, owner=o[1], x=X(x2), z=Z(o[3]), vx=o[4], vz=o[5], age=o[6] + 1, arg=o[7], arg_x=None,
                                dying=1))
        m.objs.append(cur)
    m.wall = []
    for (t, ch, ob) in S:
        lo = 0 if t <= sh_t else (W - sh_min) // 2 * (min(t, sh_e) - sh_t) // (sh_e - sh_t)
        m.wall.append(W / 2000.0 - lo / 1000.0)
    # ---------------------------------------------------------------- 事件
    for e in E:
        s, typ = int(e[0]) - t0, e[1]
        v = list(map(int, e[2:]))
        d = None
        if typ == "HIT":
            d = dict(type="hit", att=v[0], vic=v[1], mv=v[2], kind=HIT_KIND.get(v[2], "light"), dmg=v[3], x=X(v[4]), z=Z(v[5]))
        elif typ == "BLOCK":
            d = dict(type="block", att=v[0], vic=v[1], mv=v[2], kind="light" if v[2] in (0, 1, 5, 13) else "kick",
                     x=X(v[4]), z=Z(v[5]))
        elif typ == "THROW":
            d = dict(type="throw", att=v[0], vic=v[1], kind="throw", dmg=v[2], x=X(v[3]), z=Z(v[4]))
        elif typ == "BREAK":
            d = dict(type="break", who=v[0], x=X(v[1]), z=Z(v[2]))
        elif typ in ("DOWN", "SLAMLAND", "LAND"):
            d = dict(type="land", who=v[0], x=X(v[1]), z=Z(v[2]), kind={"DOWN": "down", "SLAMLAND": "slam"}.get(typ, ""))
        elif typ in ("JUMP", "JUMP2", "DROP"):
            d = dict(type=typ.lower(), who=v[0], x=X(v[1]), z=Z(v[2]))
        elif typ == "DASH":
            d = dict(type="dash", who=v[0], dir=v[1])
        elif typ == "BLINK":
            d = dict(type="tele", who=v[0], x0=X(v[1]), z0=Z(v[2]), x1=X(v[3]), z1=Z(v[4]))
        elif typ == "BURST":
            d = dict(type="sub", who=v[0], x0=X(v[1]), z0=Z(v[2]), x1=X(v[3]), z1=Z(v[4]))
        elif typ == "SKILL":
            d = dict(type="skill", who=v[0], skill=SKILL_EN.get(v[1], ""))
        elif typ == "SUPER":
            mv = moves.get(15 + v[1], [10, 10, 10])
            d = dict(type="super", who=v[0], skill=SKILL_EN.get(v[1], "wave"), startup=mv[0],
                     tg=m.st[v[0]][min(s + 1, N - 1)].tg)
        elif typ == "STRIKE":
            d = dict(type="strike", who=v[0], x=X(v[1]), z=Z(v[2]), k=v[3])
        elif typ == "WAVE":
            d = dict(type="wave", who=v[0], x=X(v[1]), z=Z(v[2]), vx=v[3])
        elif typ == "WAVEEND":
            d = dict(type="waveend", who=v[0], x=X(v[1]), z=Z(v[2]))
        elif typ == "CLASH":
            d = dict(type="clash", x=(X(v[0]) + X(v[2])) / 2, z=(Z(v[1]) + Z(v[3])) / 2)
        elif typ == "REFLECT":
            d = dict(type="reflect", who=v[0], x=X(v[1]), z=Z(v[2]))
        elif typ == "BEAM":
            d = dict(type="beam", who=v[0], x0=X(v[1]), z0=Z(v[2]), x1=X(v[3]), s1=s + 18)
        elif typ == "BEAMEND":
            for e2 in reversed(m.events):
                if e2["type"] == "beam" and e2["who"] == v[0]:
                    e2["s1"] = s
                    break
        elif typ == "CHAIN":
            d = dict(type="chain", who=v[0], x=X(v[1]), z=Z(v[2]))
        elif typ == "CATCH":
            d = dict(type="catch", att=v[0], vic=v[1], x=X(v[2]), z=Z(v[3]))
        elif typ == "CHAINEND":
            d = dict(type="chainend", who=v[0], x=X(v[1]), z=Z(v[2]))
        elif typ == "MINE":
            d = dict(type="mine", who=v[0], x=X(v[1]), z=Z(v[2]))
        elif typ == "BOOM":
            d = dict(type="boom", who=v[0], x=X(v[1]), z=Z(v[2]))
        elif typ == "ERUPT":
            d = dict(type="erupt", who=v[0], x=X(v[1]), z=Z(v[2]), k=v[3])
        elif typ == "COUNTER":
            d = dict(type="counter", att=v[0], vic=v[1], mv=v[2])
        elif typ == "KO":
            d = dict(type="ko", who=v[0], x=X(v[1]), z=Z(v[2]), killer=v[3] if len(v) > 3 else -1)
        elif typ == "TIME":
            d = dict(type="time", who=v[0])
        if d is not None:
            d["s"] = s
            m.events.append(d)
    m.events.sort(key=lambda e: e["s"])
    for L in m.st:
        for q in L:
            q.ex, q.ez = q.x, q.z
    m.winner = end[1] if end else -1
    m.end_reason = end[2] if end else ""
    # 第八轮：台词（裁判已经挑好、限好频，渲染器照记录显示，不再过滤）
    m.says = [dict(s=d["t"] - t0, who=d["who"], trig=d["trig"], dur=d["dur"], text=d["text"]) for d in says
              if 0 <= d["who"] < len(players)]
    # 样片用：FIGHT_CUT="400-760,900-1000" 剪掉这些游戏步（时间表跳过，接缝处一个转场）
    for seg in os.environ.get("FIGHT_CUT", "").split(","):
        if "-" in seg:
            a, b = seg.split("-", 1)
            try:
                m.cuts.append((int(a), int(b)))
            except ValueError:
                pass
    _separate(m)
    _finale(m, X)
    m.n = len(m.st[0])
    return m


def _separate(m):
    """贴身时画面上把两人各往外让一点（平滑），并把命中火花跟着挪。"""
    n, N = len(m.st), len(m.st[0])
    off = [[0.0] * N for _ in range(n)]
    for s in range(N):
        for i in range(n):
            for j in range(i + 1, n):
                a, b = m.st[i][s], m.st[j][s]
                if not (a.vis and b.vis) or a.st in (12, 13, 27) or b.st in (12, 13, 27):
                    continue
                if abs(a.z - b.z) > 1.2:
                    continue
                dx = b.x - a.x
                if abs(dx) >= SEP:
                    continue
                sg = (1.0 if dx > 0 else -1.0) if abs(dx) > 1e-3 else (1.0 if a.face > 0 else -1.0)
                push = (SEP - abs(dx)) / 2.0
                off[i][s] -= sg * push
                off[j][s] += sg * push
    R = 3
    for i in range(n):
        sm = []
        for s in range(N):
            w = [off[i][q] for q in range(max(0, s - R), min(N, s + R + 1))]
            # 取绝对值最大的方向，再和平均混一下，避免让开得太晚
            mx = max(w, key=abs)
            sm.append(0.5 * mx + 0.5 * sum(w) / len(w))
        off[i] = sm
    # 第三轮：平滑以后，同一高度的两个人画面上的中心距不超过 max(SEP, 引擎距离)——
    # 所有招式的最远判定（框 x1 + 半身宽）都 ≥ 1.15 米 > SEP，所以分开以后引擎打得到的画面上照样碰得到（hitbox13 audit 核对）
    for s in range(N):
        for i in range(n):
            for j in range(i + 1, n):
                a, b = m.st[i][s], m.st[j][s]
                if abs(a.z - b.z) > 1.2:
                    continue
                d0 = abs(b.x - a.x)
                lim = max(SEP, d0)
                d1 = abs((b.x + off[j][s]) - (a.x + off[i][s]))
                if d1 > lim + 1e-6 and d1 > d0 + 1e-6:
                    k = (lim - d0) / (d1 - d0)
                    off[i][s] *= k
                    off[j][s] *= k
    for i in range(n):
        for s in range(N):
            m.st[i][s].x += off[i][s]
    # 兜底：个别命中（不同高度、四人局里被第三个人挤开、贴身换边）分开以后画面上碰不到 → 这几步收回偏移
    import hitbox13
    for e in m.events:
        if e["type"] not in ("hit", "block", "throw") or e.get("att") is None or e["s"] >= N:
            continue
        s0, ai, vi = e["s"], e["att"], e["vic"]
        v = m.st[vi][s0]
        if e["type"] == "throw":
            a = m.st[ai][s0]
            if abs(v.x - a.x) <= 1.1 - 0.02:
                continue
        else:
            ab = [b for b in hitbox13.fighter_boxes(m.st[ai][s0], True) if b[0] == "atk"]
            if not ab:
                continue
            if any(b[1] <= v.x + 0.35 and v.x - 0.35 <= b[2] and b[3] <= v.z + 1.8 and v.z <= b[4] for b in ab):
                continue
        for q in range(max(0, s0 - 4), min(N, s0 + 4)):
            w = 1.0 if abs(q - s0) <= 1 else (0.6 if abs(q - s0) <= 2 else 0.3)
            for j in (ai, vi):
                m.st[j][q].x -= off[j][q] * w
                off[j][q] *= (1 - w)
    for e in m.events:
        if e["type"] in ("hit", "block", "throw") and "x" in e:
            s = min(e["s"], N - 1)
            e["x"] += 0.5 * (off[e["att"]][s] + off[e["vic"]][s])
    m.vis_off = off


def _surface(m, x, z):
    best = 0.0
    for (x0, x1, pz) in m.stage["platforms"]:
        if x0 - 0.1 <= x <= x1 + 0.1 and pz <= z + 0.05 and pz > best:
            best = pz
    return best


def _fly(m, i, k, killer_x, steps, final=False):
    """第 i 人从第 k 步倒下：被打飞 → 落地弹一下 → 躺平。返回逐步 (x, z, act, t)。
    final（12-18）：终结一击——终局以后缩圈光墙不再挡人，按场地真正的边界飞。原来圈缩到一两米宽时，输的人撞光墙弹回来、
    正好躺在赢的人身上，获胜镜头里两个人叠成一团（历史回放里将近一半的局都这样）。"""
    a = m.st[i][k]
    x, z = a.x, a.z
    d = 1.0 if x >= killer_x else -1.0
    vx, vz = 0.11 * d, 0.17
    out, landed, lt, bounced = [], False, 0, False
    for q in range(steps):
        wall = m.wall[min(k + q, len(m.wall) - 1)] if (m.wall and not final) else m.stage["wall"]
        if not landed:
            x += vx
            z += vz
            vz -= 0.016
            lim = wall - 0.5
            if abs(x) > lim:
                x = math.copysign(lim, x)
                vx = -vx * 0.3
            sf = _surface(m, x, z + 0.3)
            if z <= sf and vz < 0:
                z = sf
                if not bounced and abs(vz) > 0.12:
                    vz = -vz * 0.32
                    vx *= 0.5
                    bounced = True
                else:
                    landed = True
            out.append((x, z, "ko_air", q, d))
        else:
            x += vx * max(0.0, 1 - lt / 6.0) * 0.5
            out.append((x, z, "ko", lt, d))
            lt += 1
    return out


def _finale(m, X):
    n = len(m.st)
    N = len(m.st[0])
    kos = [e for e in m.events if e["type"] == "ko"]
    ko_of = {e["who"]: e for e in kos}
    # 终局后补 EXT 步：先把每个人最后一步复制过去
    for i in range(n):
        last = m.st[i][-1]
        for q in range(EXT):
            m.st[i].append(FState(last.x, last.z, last.face, last.act, last.t + q + 1, last.dur, last.hp, last.en, last.gd,
                                  last.vis, st=last.st, sub=0, sk=last.sk, inv=0, air=last.air, lk=-1, tg=-1, combo=0,
                                  ph=last.ph))
    if m.wall:
        m.wall += [m.wall[-1]] * EXT
    if m.objs:
        m.objs += [[] for _ in range(EXT)]
    T = len(m.st[0])
    # 倒下的人
    for v, e in ko_of.items():
        k = min(e["s"] + 1, T - 1)
        kx = m.st[e["killer"]][min(e["s"], T - 1)].x if e.get("killer", -1) >= 0 else m.st[v][k].x + m.st[v][k].face
        final = m.end_step is not None and e["s"] >= m.end_step - 2
        path = _fly(m, v, k, kx, T - k, final=final)
        for q, (x, z, act, t, d) in enumerate(path):
            S = m.st[v][k + q]
            S.x, S.z, S.act, S.t, S.st = x, z, act, t, 27
            S.face = -int(d)
            S.alive = False
            S.hp = 0
            S.vis = True
            if (m.mode == 1 or (m.mode == 2 and n > 2)) and e["s"] < m.end_step - 2:     # 第八轮：组队 / Boss 局中途倒下的人同样散掉
                S.fade = max(0.0, min(1.0, (q - FADE_AFTER) / 12.0))
                if S.fade >= 1.0:
                    S.vis = False
    # 赢的人（还站着的）：终局之后落地、站好、摆获胜姿势
    # 12-16 美化：胜利动作按技能 / 角色挑几种（举拳、抱拳收势、背身、收刀、甩链，jianghu13.win_style），组队 / 围攻赢了的
    # 一队依次错开 5 步起势；读秒输了（或组队输了）还站着的人撑膝低头（kneel）。这些都在终局之后的补步里，对局中的帧一帧没动。
    alive = [i for i in range(n) if i not in ko_of]

    def _won(i):
        return m.winner == i or len(alive) == 1 or (m.team_mode() and m.winner_team >= 0 and m.team_of(i) == m.winner_team)
    winners = [i for i in alive if _won(i)]
    # 12-18：角落里打赢的，输的人撞墙滑下来就躺在脚边 → 赢的人在镜头切过来之前往后撤一两步，人和倒地的人错开 SEP_WIN 米
    rest = [(m.st[v][-1].x, m.st[v][-1].z) for v, e in ko_of.items() if m.end_step is not None and e["s"] >= m.end_step - 2]
    # 12-19 第38局开关：读秒局终局时若胜者与败者叠在一起，胜者在停半拍期间同样轻步拉开 SEP_WIN 距离，避免胜利特写两人穿插
    if os.environ.get("FIGHT_G38_PLAN") and m.end_reason == "time":
        for j in alive:
            if j not in winners:
                rest.append((m.st[j][N - 1].x, m.st[j][N - 1].z))
    for i in alive:
        k0 = N - 1
        a = m.st[i][k0]
        x, z, vz = a.x, a.z, 0.0
        won = i in winners
        style = J.win_style(m.fighters[i].get("prog", ""), m.fighters[i].get("skill", "")) if won else "kneel"
        by_time = (m.end_reason == "time")
        win_at_t = int(os.environ.get("FIGHT_WIN_AT_TIME", str(WIN_AT_TIME)))
        kneel_at_t = int(os.environ.get("FIGHT_KNEEL_AT_TIME", str(KNEEL_AT_TIME)))
        if won:
            q0 = (win_at_t if by_time else WIN_AT) + WIN_STAGGER * winners.index(i)
        else:
            q0 = kneel_at_t if by_time else WIN_AT + 4
        m.fighters[i]["win_style"] = style if won else None
        x1 = x
        for (rx, rz) in (rest if won else []):
            if abs(x - rx) < SEP_WIN and abs(_surface(m, x, z + 0.3) - rz) < 1.2:
                d_ = (-1.0 if rx > x else 1.0) if abs(x - rx) > 0.05 else -float(a.face)
                x1 = max(-m.stage["wall"] + 0.5, min(m.stage["wall"] - 0.5, rx + d_ * SEP_WIN))
        for q in range(1, T - k0):
            S = m.st[i][k0 + q]
            sf = _surface(m, x, z + 0.3)
            if z > sf + 1e-3:
                vz -= 0.03
                z = max(sf, z + vz)
                S.act, S.t = "fall", q
            elif q < q0:
                S.act, S.t = "idle", q
                back_q = min(BACK_Q, max(8, q0 - 2)) if os.environ.get("FIGHT_G38_PLAN") else BACK_Q
                back_v = max(BACK_V, abs(x1 - x) / float(max(1, back_q - 2))) if os.environ.get("FIGHT_G38_PLAN") else BACK_V
                if abs(x1 - x) > 1e-3 and q >= q0 - back_q:          # 12-18：往后撤（见上）
                    x += max(-back_v, min(back_v, x1 - x))
                    S.act, S.t = "backstep", q - (q0 - back_q)
            else:
                S.act, S.t = style, q - q0
            S.x, S.z, S.st, S.air, S.ph = x, z, 0, z > sf + 1e-3, None
            S.vis = True
            # 面向倒下的人
            if kos:
                S.face = 1 if m.st[kos[-1]["who"]][k0].x > x else -1
            elif won and len(alive) > 1:                 # 读秒：赢的人面向输的人
                o = [j for j in alive if j not in winners]
                if o:
                    S.face = 1 if m.st[o[0]][k0].x > x else -1
