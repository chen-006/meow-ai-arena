# -*- coding: utf-8 -*-
"""一帧里每个人摆什么姿势、站哪、朝哪；球在哪（纯 Python，Blender 和合成都用）。

第二轮（12-02）：动作严格跟着引擎判定走——
  * 踢球：只在引擎判定"有效踢球"的那一步出脚（冷却中、够不着的 nokick 一律不出脚）；u = gt − 踢球那一步，
    u = 0 时脚尖贴在球的后沿（球从这一刻才离开，和引擎"用本步开始时的位置判断距离、球速直接替换"一致）。
    脚的落点交给 rig_soccer 的 IK：reach = [dict(leg, tgt 世界坐标, w, yaw)]。
  * 球撞身体（touch，没踢）：不后摆、不随挥，离球近的那条腿顺势挡一下、身体缩一下；
  * 两人相撞（bump）：往对方反方向晃一下。"""
import bisect
import math

import spose as SP
import stl

R_BALL = 150 / 700.0
R_P = 300 / 700.0
TOE_Z = 0.10          # 触球点高度（球心高 0.214，脚尖碰在球的下半部）
BLOCK = 0.07 * 1.4    # 第二轮比例下一个方块的边长（米）；第三轮再乘 char_k
LUNGE_MAX = 0.75 * R_P   # 前冲 / 侧扑最多把身体挪离判定圆心多少（身体始终在自己的判定圆里）

_LEG = {}


def leg_geom(key, kc):
    """→ (胯高, 腿长, 胯的横向偏移, 身体半宽)，米。"""
    if key not in _LEG:
        import voxchars
        M = voxchars.build(key)
        lh = float(M.parts["footA"].pivot[2])
        bx = [v[0] for v in M.parts["body"].vox]
        _LEG[key] = (lh, lh - 0.5, float(M.parts["footA"].pivot[0]), (max(bx) + 1 - min(bx)) / 2.0)
    lh, ll, hx, hw = _LEG[key]
    b = BLOCK * kc
    return lh * b, ll * b, hx * b, hw * b


def hip_reach(key, kc):
    """胯到脚尖在地面上能舒服够到的水平距离（腿伸长 15%、送胯 6 厘米、身体前压约 5 厘米，都按比例）。
    第二轮比例（kc = 1）≈ 0.43 米：绝大多数 450～500 的球不用前冲；比例越小，差的部分靠前冲 / 跨步补。"""
    hh, ll, _, _ = leg_geom(key, kc)
    L = ll * 1.15
    v = hh - TOE_Z
    return math.sqrt(max(L * L - v * v, 0.0)) + 0.11 * kc


def lunge_to(key, kc, x, y, h, side, tx, ty, lean=0.0):
    """要让 side 那条腿（+1 左）的脚尖够到地面点 (tx, ty)，身体得往哪挪多少 → (ux, uy, L)。
    lean：这一帧整个人的前倾（度，姿势表里的值；rig 里乘 0.6）——前倾会把胯往前带。"""
    hh, _, hx, _ = leg_geom(key, kc)
    fwd = hh * math.sin(math.radians(lean * 0.6))
    hx_w = -math.sin(h) * side * hx + math.cos(h) * fwd
    hy_w = math.cos(h) * side * hx + math.sin(h) * fwd
    dx, dy = tx - (x + hx_w), ty - (y + hy_w)
    d = math.hypot(dx, dy)
    if d < 1e-6:
        return 0.0, 0.0, 0.0
    R = hip_reach(key, kc)
    if d > R:
        L = min(d - R, LUNGE_MAX)
    elif d < 0.8 * R:
        L = max(d - 0.8 * R, -0.5 * R)        # 球贴得太近（前冲过头 / 引擎允许球压进身体圆）：往后让半步，腿才伸得出去（IK 腿最多缩 15%）
    else:
        L = 0.0
    return dx / d, dy / d, L


def lunge_weight(u, pr):
    """前冲的时间曲线：后摆开始往前跨，触球前贴住时到位，跟球后收回。"""
    pre, post = pr["pre"], pr["post"]
    c = SP.CONTACT_HOLD
    if u <= -pre or u >= SP.GLUE + 0.6 * post:
        return 0.0
    if u < -c:
        return SP.ease((u + pre) / max(1e-6, pre - c))
    if u <= SP.GLUE:
        return 1.0
    return 1.0 - SP.ease((u - SP.GLUE) / (0.6 * post))


def _wrap(a):
    while a > math.pi:
        a -= 2 * math.pi
    while a < -math.pi:
        a += 2 * math.pi
    return a


def kick_u(m, p, gt, pre_only=False):
    """离 gt 最近、窗口覆盖 gt 的一次有效踢球 → (u, power, kick dict) 或 None。u = gt − 踢球那一步（u = 0 触球）。"""
    ks = m.kick_by_p[p]
    if not ks:
        return None
    i = bisect.bisect_left(ks, gt - 4.0)
    best = None
    for j in range(i, min(len(ks), i + 3)):
        k = m.kick_of[(ks[j], p)]
        pr = SP.kick_profile(k["kind"], k["power"])
        u = gt - ks[j]
        # 重新开球（进球 / 久无踢球）之前的画面不提前摆踢球动作
        if not pre_only and any(ks[j] - pr["pre"] < r <= ks[j] and gt < r for r in m.resets):
            continue
        if pre_only and not (-pr["pre"] <= u < 0):
            continue
        if -pr["pre"] <= u <= pr["post"] and (best is None or abs(u) < abs(best[0])):
            best = (u, k["power"], k)
    return best


def _side_of(h, px, py, tx, ty):
    """目标点在人的左边（+1）还是右边（−1），以及前 / 左分量。"""
    dx, dy = tx - px, ty - py
    fw = dx * math.cos(h) + dy * math.sin(h)
    lf = -dx * math.sin(h) + dy * math.cos(h)
    return (1.0 if lf > 0 else -1.0), fw, lf


def kick_contact(m, p, ku):
    """触球那一刻（u = 0）脚尖贴球的地面点 + 用哪只脚 → (cx, cy, side)。"""
    u, pw, k = ku
    kt = k["t"]
    px0, py0 = m.pos[kt][p]
    bx0, by0 = m.ball[kt]
    dbx, dby = bx0 - px0, by0 - py0
    db = math.hypot(dbx, dby) or 1.0
    fb = (dbx / db, dby / db)
    kd = math.atan2(-k["ky"], k["kx"])
    kdv = (math.cos(kd), math.sin(kd))
    cx, cy = fb[0] + kdv[0], fb[1] + kdv[1]
    cn = math.hypot(cx, cy)
    cdir = (cx / cn, cy / cn) if cn > 0.3 and cx * fb[0] + cy * fb[1] > 0.2 else fb
    side, fw, lf = _side_of(m.head[kt][p], px0, py0, bx0, by0)
    if abs(lf) < 0.10:
        s2, _, _ = _side_of(m.head[kt][p], px0, py0, px0 + kdv[0], py0 + kdv[1])
        side = -s2
    return bx0 - cdir[0] * 0.88 * R_BALL, by0 - cdir[1] * 0.88 * R_BALL, side


def kick_reach(m, p, gt, ku, x, y, h, ball_now=None, kc=1.0):
    """踢球的脚尖目标（世界坐标）和权重。x, y = 画面上身体的位置（已含前冲）。"""
    u, pw, k = ku
    kt = k["t"]
    pr = SP.kick_profile(k["kind"], pw)
    # 触球那一刻：人和球都按 S[kt]
    px0, py0 = m.pos[kt][p]
    bx0, by0 = m.ball[kt]
    dbx, dby = bx0 - px0, by0 - py0
    db = math.hypot(dbx, dby) or 1.0
    fb = (dbx / db, dby / db)                       # 人 → 球
    kd = math.atan2(-k["ky"], k["kx"])
    kdv = (math.cos(kd), math.sin(kd))
    cx, cy = fb[0] + kdv[0], fb[1] + kdv[1]         # 脚从哪一侧碰球：人→球 和 出球方向的中间（必在近侧）
    cn = math.hypot(cx, cy)
    cdir = (cx / cn, cy / cn) if cn > 0.3 and cx * fb[0] + cy * fb[1] > 0.2 else fb
    # 用哪只脚：球在左边用左脚，正前方时用出球方向的反侧脚（脚背 / 脚内侧扫过去）
    side, fw, lf = _side_of(m.head[kt][p], px0, py0, bx0, by0)
    if abs(lf) < 0.10:
        s2, _, _ = _side_of(m.head[kt][p], px0, py0, px0 + kdv[0], py0 + kdv[1])
        side = -s2
    leg = "footA" if side > 0 else "footB"
    # 当前帧球的位置（触球前球可能还在动）
    bxn, byn = (ball_now if ball_now is not None else m.ball_at(gt)) if u <= 0 else (bx0, by0)
    contact = (bxn - cdir[0] * 0.88 * R_BALL, byn - cdir[1] * 0.88 * R_BALL, TOE_Z)
    ch, sh = math.cos(h), math.sin(h)
    lx, ly = -sh * side * 0.10 * kc, ch * side * 0.10 * kc     # 胯的横向位置（大约）
    back = (x + lx - kdv[0] * pr["back"] * kc, y + ly - kdv[1] * pr["back"] * kc, 0.06 * kc + pr["back_h"] * kc)
    fol = (x + lx + kdv[0] * pr["fol"] * kc, y + ly + kdv[1] * pr["fol"] * kc, 0.08 * kc + pr["fol_h"] * kc)
    pre = pr["pre"]
    a0 = -0.6 * pre
    if u <= a0:
        tgt = back
    elif u < -SP.CONTACT_HOLD:
        w = ((u - a0) / (-SP.CONTACT_HOLD - a0)) ** 1.7       # 越踢越快
        # 后摆 → 触球：走一段低弧（中途抬一点，不擦地）
        mid = 0.07 * kc * math.sin(math.pi * w)
        tgt = tuple(b + (c - b) * w for b, c in zip(back, contact))
        tgt = (tgt[0], tgt[1], tgt[2] + mid)
    elif u <= 0.0:
        tgt = contact
    elif u <= SP.GLUE:
        bx1, by1 = ball_now if ball_now is not None else m.ball_at(gt)
        tgt = (bx1 - kdv[0] * 0.88 * R_BALL, by1 - kdv[1] * 0.88 * R_BALL, TOE_Z)
    else:
        c1 = m.ball_at(kt + SP.GLUE)
        c1 = (c1[0] - kdv[0] * 0.88 * R_BALL, c1[1] - kdv[1] * 0.88 * R_BALL, TOE_Z)
        w = SP.ease((u - SP.GLUE) / 0.7)
        tgt = tuple(a + (b - a) * w for a, b in zip(c1, fol))
    return dict(leg=leg, tgt=tgt, w=SP.kick_ik_weight(u, pr), yaw=pr["yaw"], exact=(-SP.CONTACT_HOLD <= u <= 0.0)), side


# 12-03 丝滑精修：身体的前冲 / 扑挡 / 相撞挤位（画面身体离判定圆心的偏移）是逐帧按当时距离"差多少补多少"算的，
# 加上相撞那一下 0.5 步就挤到位，身体会在一两帧里窜出去十几厘米再缩回（实测第 5 局 p95 13 厘米/帧²，是人物发顿的主因）。
# 现在把偏移在时间上做高斯平滑（±1 步，σ 0.5 步，不跨重新开球）；踢球触球前后（|u| ≤ 0.3 步）仍用原值，保证脚尖贴球。
SMOOTH_OFFS = (-1.0, -0.5, 0.0, 0.5, 1.0)
SMOOTH_SIG = 0.5


def frame_state(m, tl, f):
    """→ dict(players=[(x, y, heading, pose)], ball=(x, y), ball_h, broll=quat)；pose["reach"] = IK 目标列表（可空）"""
    st = _frame_core(m, tl, f)
    kind = f["kind"]
    if kind == "live" and getattr(tl.o, "smooth", True):
        gt = f["gt"]
        lo = max([float(r) for r in m.resets if r <= gt] + [0.0])
        hi = min([float(r) - 1 for r in m.resets if r > gt] + [float(m.n)])
        acc = [[0.0, 0.0] for _ in range(4)]
        sw = 0.0
        for d in SMOOTH_OFFS:
            g2 = gt + d
            if g2 < lo - 1e-9 or g2 > hi + 1e-9:
                continue
            w = math.exp(-0.5 * (d / SMOOTH_SIG) ** 2)
            s2 = st if d == 0.0 else _frame_core(m, tl, dict(f, gt=g2), lite=True)
            for p in range(4):
                L = s2["players"][p][3]["lunge"]
                acc[p][0] += w * L[0]
                acc[p][1] += w * L[1]
            sw += w
        pl = []
        for p, (x, y, h, pose) in enumerate(st["players"]):
            x0, y0 = pose["phys"]
            lx, ly = acc[p][0] / sw, acc[p][1] / sw
            ku = kick_u(m, p, gt)
            if ku is not None and pose["lunge"][2] == "kick":
                ex = 1.0 - SP.ease((abs(ku[0]) - 0.3) / 0.6) if abs(ku[0]) > 0.3 else 1.0
                L = pose["lunge"]
                lx, ly = lx + (L[0] - lx) * ex, ly + (L[1] - ly) * ex
            pose["lunge"] = (lx, ly, pose["lunge"][2])
            pl.append((x0 + lx, y0 + ly, h, pose))
        st["players"] = pl
    st["ball_h"] = 0.0 if not getattr(tl.o, "smooth", True) else _ball_h(m, f)
    return st


def _ball_h(m, f):
    if f["kind"] in ("live", "replay") and f.get("net") is None and hasattr(m, "ball_h"):
        return m.ball_h(f["gt"])
    return 0.0


def _frame_core(m, tl, f, lite=False):
    kind = f["kind"]
    sec_abs = f["gt"] / 12.0
    if kind in ("celeb",) or (kind == "replay" and f.get("net") is not None):
        g = m.goals[f["goal"]]
        st = m.state(g["t"])
    else:
        st = m.state(f["gt"])
    out = []
    winner = None
    if kind == "final":
        a, b = m.final
        winner = 0 if a > b else 1 if b > a else None
    gt = f["gt"]
    bx_now, by_now = st["ball"]
    kc = tl.o.char_k
    for p in range(4):
        s = st["players"][p]
        x, y, h = s["x"], s["y"], s["head"]
        x0, y0 = x, y                       # 判定位置（身体圆心）；x, y 是画面上身体的位置（前冲 / 扑挡 / 冲撞时挪开一点）
        key = m.keys[p]
        lunge = [0.0, 0.0]
        lunge_kind = ""
        pose = SP.run2(s["dist"], s["spd"], sec_abs + p * 0.7, s.get("af", 0.0), s.get("al", 0.0), s.get("back", False))
        reach = []
        if kind in ("live", "replay", "kickoff"):
            gk = gt
            if kind == "kickoff":
                # 开球前的停顿：最后零点几秒提前摆好后摆（开球那一脚在第一帧直播里踢到球），球和人都不动
                dur = tl.o.lead_in if f.get("after_goal") is None else tl.o.kick_hold
                gk = gt - max(0.0, dur - f.get("sec", 0.0)) * tl.o.sps
            ku = kick_u(m, p, gk, pre_only=(kind == "kickoff"))
            busy = False
            if ku is not None:
                u, pw, k = ku
                pr = SP.kick_profile(k["kind"], pw)
                ccx, ccy, cside = kick_contact(m, p, ku)
                wb = SP.kick_ik_weight(u, pr) * pr["body"]
                pose = SP.lerp(pose, SP.kick_body(u, k["kind"], pw, cside), wb)
                # 第三轮：人缩小后腿够不到 500 外的球 → 往球那边跨一步（前冲量 = 差多少补多少，身体不出自己的判定圆）
                kt = k["t"]
                if u <= SP.GLUE:
                    # 触球前：按这一帧自己的位置算（人还在往球跑，差多少补多少）
                    if u <= 0:
                        px_, py_, h_, bxk, byk = x0, y0, h, bx_now, by_now
                        ccx_, ccy_ = ccx + (bxk - m.ball[kt][0]), ccy + (byk - m.ball[kt][1])     # 球还在动：贴着这一帧的球
                        ux, uy, L0 = lunge_to(key, kc, px_, py_, h_, cside, ccx_, ccy_, pose["lean"])
                        if u < 0 and getattr(tl.o, "smooth", True) and kind != "kickoff":
                            # 12-03：跨步量按"触球那一刻"（S[kt]）算好再按权重慢慢跨出去（以前按这一帧离球多远现算，
                            # 球还在飞过来时身体先窜 30 厘米、触球时又缩回来）；脚贴球的 0.25 步里再过渡到"贴着这一帧的球"
                            vx_, vy_, L1 = lunge_to(key, kc, m.pos[kt][p][0], m.pos[kt][p][1], m.head_disp[kt][p], cside, ccx, ccy, pose["lean"])
                            if u < -SP.CONTACT_HOLD:
                                # 还没到贴球窗口：过渡目标用"贴球窗口开始那一刻"的人和球（不追这一帧还在远处的球）
                                sr = m.state(kt - SP.CONTACT_HOLD)
                                q_ = sr["players"][p]
                                bxr, byr = sr["ball"]
                                ux, uy, L0 = lunge_to(key, kc, q_["x"], q_["y"], q_["head"], cside,
                                                      ccx + (bxr - m.ball[kt][0]), ccy + (byr - m.ball[kt][1]), pose["lean"])
                            g_ = SP.ease((u + SP.CONTACT_HOLD + 1.2) / 1.2)
                            ax_, ay_ = vx_ * L1 + (ux * L0 - vx_ * L1) * g_, vy_ * L1 + (uy * L0 - vy_ * L1) * g_
                            L0 = math.hypot(ax_, ay_)
                            ux, uy = (ax_ / L0, ay_ / L0) if L0 > 1e-9 else (0.0, 0.0)
                    else:
                        ux, uy, L0 = lunge_to(key, kc, x0, y0, h, cside, ccx, ccy, pose["lean"])
                else:
                    ux, uy, L0 = lunge_to(key, kc, m.pos[kt][p][0], m.pos[kt][p][1], m.head[kt][p], cside, ccx, ccy, pose["lean"])
                wl = lunge_weight(u, pr)
                if abs(L0) * wl > 1e-4:
                    lunge = [ux * L0 * wl, uy * L0 * wl]
                    lunge_kind = "kick"
                    x, y = x0 + lunge[0], y0 + lunge[1]
                r, side = kick_reach(m, p, gk, ku, x, y, h, (bx_now, by_now), kc)
                # 跨得大：身体压得更低、更往前
                big_l = min(1.0, max(0.0, L0) * wl / max(0.05, 0.25 * kc + 0.05))
                if big_l > 0:
                    pose["bend"] = pose["bend"] + 12.0 * big_l        # 跨得大：上身再压低（弯腰绕胯转，不动腿）
                # 支撑腿伸直踩地（跑步相位让位给踢球）
                sup = "lR" if side > 0 else "lL"
                kw = SP.kick_ik_weight(u, pr)
                pose[sup] = tuple(a * (1 - kw) + b * kw for a, b in zip(pose[sup], (0.0, 4.0, 1.0)))
                if r["w"] > 0:
                    reach.append(r)
                    busy = r["w"] > 0.05
            ku_post = ku is not None and ku[0] > SP.GLUE        # 自己刚踢完（随挥中）又撞上球：腿不再去挡，身体照样往球那边靠
            if (not busy or ku_post) and kind != "kickoff":  # noqa
                # 球撞身体（引擎的 touch：第 t 步末球与人重叠被推出 → 接触在 t + u_hit）
                tb = m.touch_by_p[p]
                i = bisect.bisect_left(tb, gt - 2.5)
                best = None
                for j in range(i, min(len(tb), i + 4)):
                    t = tb[j]
                    bp = m.bpath.get(t)
                    tc = t + (bp[0] if bp else 1.0)
                    u = gt - tc
                    if -0.8 <= u <= 1.2 and (best is None or abs(u) < abs(best[0])):
                        best = (u, m.touch_of[(t, p)]["bounce"], t)
                if best is not None:
                    u, bounce, t = best
                    bp_, wt = SP.touch_body(u, bounce)
                    if not busy:
                        pose = SP.lerp(pose, bp_, wt)
                    side, fw, lf = _side_of(h, x, y, bx_now, by_now)
                    d = math.hypot(bx_now - x, by_now - y) or 1.0
                    ux, uy = (bx_now - x) / d, (by_now - y) / d
                    tgt = (bx_now - ux * 0.9 * R_BALL, by_now - uy * 0.9 * R_BALL, 0.12)
                    # 第三轮：人比判定圆小，球撞到圆上时身体往球那边扑一下（腿伸过去挡），不然看着像没碰就弹开
                    wl = SP.ease(max(0.0, 1.0 - abs(u - 0.05) / (1.0 if getattr(tl.o, "smooth", True) else 0.7)))
                    if fw > -0.1:
                        lx_, ly_, Lt = lunge_to(key, kc, x0, y0, h, side, tgt[0], tgt[1])
                    else:
                        # 身后被撞：身体往后靠一点（背 / 屁股去碰球）
                        _, _, _, hw = leg_geom(key, kc)
                        Lt = min(LUNGE_MAX, max(0.0, math.hypot(bx_now - x0, by_now - y0) - R_BALL - hw * 1.3))
                        lx_, ly_ = ux, uy
                    if Lt * wl > 1e-4 and Lt * wl > math.hypot(*lunge):
                        lunge = [lx_ * Lt * wl, ly_ * Lt * wl]
                        lunge_kind = "touch"
                        x, y = x0 + lunge[0], y0 + lunge[1]
                    if fw > -0.1 and not busy:      # 球在身前 / 身侧才用腿挡，身后被撞就只缩一下
                        reach.append(dict(leg="footA" if side > 0 else "footB", tgt=tgt, w=wt * 1.1, yaw=0.0, exact=False))
            # 两人相撞（连着几步一直顶在一起时，每一步都有 bump：取离现在最近的那次做身体反应，挤过去的量取窗口里最大的）
            bt = m.bump_by_p[p]
            i = bisect.bisect_left(bt, gt - 2.0)
            near, wbm, qb = None, 0.0, None
            for j in range(i, len(bt)):
                t = bt[j]
                u = gt - (t + 1)
                if u < (-1.3 if getattr(tl.o, "smooth", True) else -0.5):
                    break
                if u > 1.8:
                    continue
                if near is None or abs(u) < abs(near[0]):
                    near = (u, t)
                if getattr(tl.o, "smooth", True):     # 12-03：挤过去 / 弹开都放慢到 1 步、接触前后 ±0.3 步顶住（以前 0.5 步就挤到位，一两帧窜过去）
                    w_ = SP.ease((u + 1.3) / 1.0) if u < -0.3 else 1.0 if u <= 0.3 else 1.0 - SP.ease((u - 0.3) / 1.0)
                else:
                    w_ = SP.ease((u + 0.5) / 0.5) if u < 0 else 1.0 - SP.ease(u / 0.7)
                if w_ > wbm:
                    wbm, qb = w_, m.bump_of[(t, p)][0]
            if near is not None:
                u, t = near
                q = m.bump_of[(t, p)][0]
                ox, oy = st["players"][q]["x"], st["players"][q]["y"]
                d = math.hypot(ox - x, oy - y) or 1.0
                rf = ((ox - x) * math.cos(h) + (oy - y) * math.sin(h)) / d
                rl = (-(ox - x) * math.sin(h) + (oy - y) * math.cos(h)) / d
                bp_, wt = SP.bump_body(u, rf, rl)
                # 第三轮：两人判定圆相切时画面上的身体还差一截 → 相撞那一下两人都往对方挤（肩膀对肩膀），然后弹开
                _, _, _, hw = leg_geom(key, kc)
                gap = max(0.0, (2 * R_P - 2 * hw - 0.06) / 2.0)      # 两人各挤一半，身体之间留 6 厘米（手臂会再伸过去一点）
                if gap * wbm > 1e-4 and lunge_kind != "kick" and qb is not None:
                    ox2, oy2 = st["players"][qb]["x"], st["players"][qb]["y"]
                    d2 = math.hypot(ox2 - x0, oy2 - y0) or 1.0
                    Lb = min(LUNGE_MAX, gap) * wbm
                    lunge = [lunge[0] + (ox2 - x0) / d2 * Lb, lunge[1] + (oy2 - y0) / d2 * Lb]
                    ln_ = math.hypot(*lunge)
                    if ln_ > LUNGE_MAX:
                        lunge = [lunge[0] / ln_ * LUNGE_MAX, lunge[1] / ln_ * LUNGE_MAX]
                    lunge_kind = lunge_kind or "bump"
                    x, y = x0 + lunge[0], y0 + lunge[1]
                if bp_ is not None:
                    keep = {k_: pose[k_] for k_ in ("lL", "lR")}
                    pose = SP.lerp(pose, bp_, wt * 0.7)
                    pose.update(keep)
        if kind == "celeb":
            sec = f["sec"]
            sc = tl.scorer(f["goal"])
            g = m.goals[f["goal"]]
            cam = f["cam"]["loc"]
            w = SP.ease(sec / 0.45)
            if p == sc:
                style = f["goal"] % 3
                pose = SP.lerp(pose, SP.celebrate(sec, style), w)
                want = math.atan2(cam[1] - y, cam[0] - x)
                h = h + _wrap(want - h) * SP.ease(sec / 0.6)
            elif p // 2 == g["team"]:
                pose = SP.lerp(pose, SP.teammate_cheer(sec), w)
                sx, sy = st["players"][sc]["x"], st["players"][sc]["y"]
                want = math.atan2(sy - y, sx - x)
                h = h + _wrap(want - h) * SP.ease(sec / 0.8)
                # 往进球的人那边小跑几步
                x, y = stl.mate_run(sx, sy, x, y, min(1.0, sec / 2.2), kc)
                x0, y0 = x, y
            else:
                pose = SP.lerp(pose, SP.dejected(sec, p % 2), SP.ease(sec / 0.9))
        elif kind == "final" and winner is not None:
            sec = f["sec"]
            if p // 2 == winner:
                pose = SP.lerp(pose, SP.celebrate(sec, p % 2 * 2), SP.ease(sec / 0.4))
            else:
                pose = SP.lerp(pose, SP.dejected(sec, 0), SP.ease(sec / 0.6))
        pose["reach"] = reach
        pose["phys"] = (x0, y0)
        pose["lunge"] = (x - x0, y - y0, lunge_kind)
        out.append((x, y, h, pose))
    ball = tl.ball_pos(f)
    q = st["broll"]
    return dict(players=out, ball=ball, broll=q, score=f["score"])
