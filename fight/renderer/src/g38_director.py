# -*- coding: utf-8 -*-
r"""第 38 局样片导演模块 v2（12-19 Neon）：仅在设置环境变量 FIGHT_G38_PLAN=<plan.json> 时激活，不影响渲染器原有出片。

v2 全面升级（逐条落实主会话审片意见）：
1. 精确 3D 透视安全框求解器 + 全帧活人出界自动审计（audit_framing 跑到 0 帧出界）；
   最后一砸起跳先给全身，随下扑推近，Helium 全程不被顶部血条遮挡；
2. 墙外灰雾改为 3D 人物身后暗幕（stage_kit），钟响后结界淡出，角色全程鲜亮、胜利开心表情；
3. 底部双样式字幕（旁白 vs 选手台词），智能断句，与左下角胜利台词零重叠；
4. 取消死定格：全部改极慢动作 + 镜头微推/微移，衣角/碎屑/光影持续流动；
5. 四人混战拉开镜头 + 焦点高光圈与柔和外围压暗，分清主角；
6. 顶部总血对比条与数字放大 1.5 倍（手机清晰可读），个人血条紧凑、出局角色收成小头像；
7. 264:261 反超瞬间：条子带过冲撞过中线 + 双环金色冲击波 + 数字弹大 1.55x + "-110" 飞字 + 强震屏停顿；
8. 下砸标签严格在 t=1775 砸中那一刻才弹出，不提前剧透。
"""
import json
import math
import os

import numpy as np

import timeline as TL

_PLAN_CACHE = {}

# 严格安全框（归一化 0..1）：顶部留出 1.5x 总血条（下沿 ~0.172）+ 一掌余量，底部留出字幕（上沿 ~0.91）+ 一掌余量
SAFE_X0, SAFE_X1 = 0.095, 0.905
SAFE_Y0, SAFE_Y1 = 0.222, 0.858


def load_plan():
    p = os.environ.get("FIGHT_G38_PLAN", "")
    if not p or not os.path.isfile(p):
        return None
    mt = os.path.getmtime(p)
    if _PLAN_CACHE.get("path") == p and _PLAN_CACHE.get("mt") == mt:
        return _PLAN_CACHE["data"]
    with open(p, "r", encoding="utf-8") as fh:
        data = json.load(fh)
    _PLAN_CACHE.update(path=p, mt=mt, data=data)
    return data


def _ease(u):
    u = max(0.0, min(1.0, float(u)))
    return u * u * (3.0 - 2.0 * u)


def _ease_out(u):
    u = max(0.0, min(1.0, float(u)))
    return 1.0 - (1.0 - u) ** 3


def _ease_back(u):
    c = 1.70158
    u = max(0.0, min(1.0, float(u)))
    return 1.0 + (c + 1.0) * (u - 1.0) ** 3 + c * (u - 1.0) ** 2


# ============================================================================== 精确透视投影与安全框求解
def _cam_vectors(cx, cz, W, pitch_deg):
    D = W / (2.0 * math.tan(TL.HFOV / 2.0))
    p = math.radians(pitch_deg)
    cam_z = cz + D * math.tan(p)
    if pitch_deg < 0.0:
        cam_z = max(0.32, cam_z)
    C = np.array([cx, -D, cam_z], dtype=float)
    L = np.array([cx, 0.0, cz], dtype=float)
    f = L - C
    f /= max(1e-9, float(np.linalg.norm(f)))
    r = np.cross(f, np.array([0.0, 0.0, 1.0]))
    r /= max(1e-9, float(np.linalg.norm(r)))
    u = np.cross(r, f)
    return C, r, u, f


def project_norm(cx, cz, W, pitch_deg, x, z, C_cache=None):
    """返回点 (x, 0, z) 在画面上的归一化坐标 (sx, sy) ∈ [0, 1]^2。"""
    C, r, u, f = C_cache if C_cache is not None else _cam_vectors(cx, cz, W, pitch_deg)
    d = np.array([x - C[0], -C[1], z - C[2]], dtype=float)
    px = float(d @ r)
    py = float(d @ u)
    pz = max(0.1, float(d @ f))
    k = TL.LENS / TL.SENSOR
    sx = 0.5 + (px / pz) * k
    sy = 0.5 - (py / pz) * k * TL.ASPECT
    return sx, sy


def _boss_launch_window_top(gt):
    """1:14~1:37（豆包挑飞 BOSS → 链子穿脚下误锁豆包 → 豆包倒下 → 等 BOSS 落回一对一）：
    返回此阶段 BOSS 参与构图框选的顶部高度偏移：
    - None：完全按完整身高 2.65m 框选（其他所有段落保持不变）
    - float (>0)：仅框选 BOSS 脚与下半身（链子从脚下穿过时露出双脚与小腿即可）
    - 0.0：此阶段豁免 BOSS，允许 BOSS 飞出画顶，聚焦豆包与 Helium（顶部配 ▲ BOSS 在上方 提示）。"""
    if gt < 1501.2 or gt > 1528.8:
        return None
    # 1501.2..1504.2：挑飞瞬间先短暂跟着 BOSS 抬头，随后高度要求顺滑过渡到仅保留下半身与双脚
    if gt <= 1504.2:
        u = _ease((gt - 1501.2) / 3.0)
        return 2.65 * (1.0 - u) + 0.62 * u
    # 1504.2..1506.9：链子从 BOSS 脚下穿过，画面框住 BOSS 的脚和下半身（+0.62m）就够
    if gt <= 1506.9:
        return 0.62
    # 1506.9..1526.6：链子误锁豆包 → 豆包倒地 → BOSS 悬空未落地，BOSS 豁免可出画顶，推近看清豆包与 Helium
    if gt < 1526.6:
        return 0.0
    # 1526.6..1528.8：BOSS 落回三米台附近（z≈4.6→3.3m），顺滑重新框回全身进入一对一
    u = _ease((gt - 1526.6) / 2.2)
    return 0.55 * (1.0 - u) + 2.65 * u


def _tracked_boxes(m, gt, win_mode=False, winners=(3,)):
    """返回这一刻必须全部框入安全区的活人 3D 包围盒 [(k, x0, x1, z0, z1), ...]。"""
    boss = getattr(m, "boss", -1)
    # 1514 豆包被误杀后留到 1518.8 再切换纯一对一，看清豆包倒下飞出
    duel_mode = gt >= 1518.8
    boss_h_override = _boss_launch_window_top(gt)
    out = []
    for k in range(len(m.fighters)):
        if win_mode and k not in winners:
            continue
        st = m.at(k, gt)
        if not st["vis"] or st.get("fade", 0) > 0.3 or st["act"] == "hidden":
            continue
        if k == boss and boss_h_override is not None:
            if boss_h_override <= 0.01:
                continue
            hw = 0.58
            out.append((k, st["x"] - hw, st["x"] + hw, max(0.0, st["z"]), st["z"] + boss_h_override))
            continue
        if not st.get("alive", True):
            # 倒地刚飞出前 15 步（如 Opus 喊遗言、豆包被误杀倒下）仍然保在画内；
            # 但飞出几十步后落到地上（prev=='ko_air'）的尸体不再拉扯镜头！
            if duel_mode or win_mode or st["t"] > 15 or st.get("prev") == "ko_air":
                continue
        h_top = 2.65 if k == boss else 2.15
        hw = 0.62 if k == boss else 0.52
        out.append((k, st["x"] - hw, st["x"] + hw, max(0.0, st["z"]), st["z"] + h_top))
    return out


def _solve_safe_cam(boxes, cx, cz, W, pitch_deg, x0=SAFE_X0, x1=SAFE_X1, y0=SAFE_Y0, y1=SAFE_Y1, w_min=5.8):
    """给定初始 (cx, cz, W, pitch_deg)，精确迭代求出令所有 boxes 严格落入 [x0,x1]×[y0,y1] 的最小 (cx, cz, W)。"""
    if not boxes:
        return cx, cz, max(W, w_min)
    pts = []
    for (_, bx0, bx1, bz0, bz1) in boxes:
        pts.extend([(bx0, bz0), (bx1, bz0), (bx0, bz1), (bx1, bz1)])
    W = max(float(W), float(w_min))
    cx, cz = float(cx), float(cz)
    sw_allow = x1 - x0
    sh_allow = y1 - y0
    for _ in range(10):
        cc = _cam_vectors(cx, cz, W, pitch_deg)
        sxs, sys_ = [], []
        for (px, pz) in pts:
            sx, sy = project_norm(cx, cz, W, pitch_deg, px, pz, cc)
            sxs.append(sx)
            sys_.append(sy)
        mn_x, mx_x = min(sxs), max(sxs)
        mn_y, mx_y = min(sys_), max(sys_)
        if mn_x >= x0 - 1e-4 and mx_x <= x1 + 1e-4 and mn_y >= y0 - 1e-4 and mx_y <= y1 + 1e-4:
            break
        # 水平/竖直所需缩放比例
        span_x = mx_x - mn_x
        span_y = mx_y - mn_y
        scale = 1.0
        if span_x > sw_allow:
            scale = max(scale, (span_x / sw_allow) * 1.03)
        if span_y > sh_allow:
            scale = max(scale, (span_y / sh_allow) * 1.03)
        # 中心纠偏（把投影中点拉回安全框中点，优先不让头顶顶进 HUD 或脚掉出下沿）
        mid_x_cur = 0.5 * (mn_x + mx_x)
        mid_y_cur = 0.5 * (mn_y + mx_y)
        V = W / TL.ASPECT
        # 若只是某一边出界而跨度够，只需平移 cx / cz
        if mn_x < x0 and mx_x <= x1:
            cx += (mn_x - x0) * W * 0.72
        elif mx_x > x1 and mn_x >= x0:
            cx += (mx_x - x1) * W * 0.72
        elif span_x > sw_allow:
            cx += (mid_x_cur - 0.5 * (x0 + x1)) * W * 0.75

        if mn_y < y0 and mx_y <= y1:
            # 头顶太高（sy 太小）→ 提高 cz（画面往下拉）
            cz += (y0 - mn_y) * V * 0.85
        elif mx_y > y1 and mn_y >= y0:
            # 脚太低（sy 太大）→ 降低 cz（画面往上拉）
            cz -= (mx_y - y1) * V * 0.85
        elif span_y > sh_allow:
            cz -= (mid_y_cur - 0.5 * (y0 + y1)) * V * 0.80

        if scale > 1.001:
            W *= scale
        else:
            # 两侧同时顶边时微扩 W
            if mn_x < x0 or mx_x > x1 or mn_y < y0 or mx_y > y1:
                W *= 1.04
        # 若平移后仍有残余，继续下轮迭代
    return cx, cz, W


def audit_framing(m, tl, x0=0.06, x1=0.94, y0=0.20, y1=0.89):
    """独立自动检查：遍历成片每一帧（含真实震屏与俯仰角），检查所有活人的头顶与脚底是否在安全区内。
    返回 dict(bad_frames=int, total_frames=int, samples=[(frame, sec, gt, who, issue, sx, sy), ...])。"""
    bad = []
    for i in range(tl.n):
        fr = tl.frames[i]
        if fr["fz"] == "super":
            continue
        gt = fr["gt"]
        win_mode = (tl.win_f is not None and i >= tl.win_f)
        boxes = _tracked_boxes(m, gt, win_mode=win_mode, winners=getattr(tl, "winners", [3]))
        if not boxes:
            continue
        loc, look, lens = tl.cam(i)
        C = np.array(loc, dtype=float)
        L = np.array(look, dtype=float)
        f = L - C
        f /= max(1e-9, float(np.linalg.norm(f)))
        r = np.cross(f, np.array([0.0, 0.0, 1.0]))
        r /= max(1e-9, float(np.linalg.norm(r)))
        u = np.cross(r, f)
        cc = (C, r, u, f)
        frame_issue = None
        for (k, bx0, bx1, bz0, bz1) in boxes:
            cx_k = 0.5 * (bx0 + bx1)
            sx_l, _ = project_norm(0, 0, 1, 0, bx0, 0.5 * (bz0 + bz1), cc)
            sx_r, _ = project_norm(0, 0, 1, 0, bx1, 0.5 * (bz0 + bz1), cc)
            _, sy_top = project_norm(0, 0, 1, 0, cx_k, bz1, cc)
            _, sy_bot = project_norm(0, 0, 1, 0, cx_k, bz0, cc)
            # 胜利画面下沿允许避让底部字幕区，但头顶绝不进 HUD
            y1_lim = 0.82 if win_mode else y1
            if sy_top < y0:
                frame_issue = (i, round(i / 30.0, 2), round(gt, 1), m.fighters[k]["name"], "头顶进血条", round(cx_k, 2), round(sy_top, 3))
                break
            if sy_bot > y1_lim:
                frame_issue = (i, round(i / 30.0, 2), round(gt, 1), m.fighters[k]["name"], "脚掉出下沿", round(cx_k, 2), round(sy_bot, 3))
                break
            if sx_l < x0 or sx_r > x1:
                frame_issue = (i, round(i / 30.0, 2), round(gt, 1), m.fighters[k]["name"], "横向出界", round(min(sx_l, sx_r), 3), round(max(sx_l, sx_r), 3))
                break
        if frame_issue is not None:
            bad.append(frame_issue)
    return dict(bad_frames=len(bad), total_frames=tl.n, samples=bad[:20])


# ============================================================================== 1. 时间表与镜头
def build_timeline(tl, m):
    plan = load_plan()
    if plan is None:
        return False
    tl.g38_plan = plan
    tl.layout = "boss"
    tl.hud_res = 0.215
    tl.cuts = []
    tl.cut_frames = []
    tl.jianghu = False
    tl.seg_len = 0
    tl.pre = -9999
    tl.intro_n = 0
    tl.intro_shots = []
    tl.boss_intro = None

    kos = [e for e in m.events if e["type"] == "ko"]
    tl.final_ko = None
    tl.mid_kos = list(kos)
    tes = [e for e in m.events if e["type"] == "time"]
    tl.time_e = tes[0] if tes else None
    for e in m.events:
        e["cut"] = False
    tl.supers = [e for e in m.events if e["type"] == "super"]

    frames = []
    frame_meta = []
    super_idx_map = {e["s"]: j for j, e in enumerate(tl.supers)}

    for seg in plan["segments"]:
        nf = max(1, int(seg["frames"]))
        kind = seg.get("kind", "play")
        gt0 = float(seg["gt0"])
        gt1 = float(seg.get("gt1", gt0))
        line_id = seg.get("line_id", "")
        label = seg.get("label", "")
        if kind == "super":
            sj = super_idx_map.get(int(round(gt0)) - 1, 0)
            for k in range(nf):
                frames.append(dict(gt=gt0, fz="super", fk=k, fn=nf, sj=sj))
                frame_meta.append((line_id, label, kind, 0.0))
        elif kind == "hitstop":
            for k in range(nf):
                frames.append(dict(gt=gt0, fz="hit", fk=k, fn=nf, sj=None))
                frame_meta.append((line_id, label, kind, 0.0))
        elif kind == "freeze":
            # v2：即便是关键定格标记也做微小推进（不死定格）
            for k in range(nf):
                u = k / float(max(1, nf))
                gt = gt0 + (gt1 - gt0) * u
                frames.append(dict(gt=min(gt, float(m.n - 1)), fz="g38_slow", fk=k, fn=nf, sj=None))
                frame_meta.append((line_id, label, kind, round((gt1 - gt0) / float(nf), 4)))
        else:
            spd = (gt1 - gt0) / float(nf)
            for k in range(nf):
                u = k / float(nf)
                gt = gt0 + (gt1 - gt0) * u
                frames.append(dict(gt=min(gt, float(m.n - 1)), fz=None, fk=0, fn=0, sj=None))
                frame_meta.append((line_id, label, kind, round(spd, 4)))

    tl.frames = frames
    tl.g38_meta = frame_meta
    tl.n = len(frames)
    tl._gts = np.array([fr["gt"] for fr in frames], dtype=float)

    def frame_of(s):
        idx = int(np.searchsorted(tl._gts, s - 1e-6))
        return min(max(idx, 0), tl.n - 1)

    for e in m.events:
        e["f"] = frame_of(e["s"])
    for d in getattr(m, "says", []):
        d["f"] = frame_of(d["s"])
    for p in m.projs:
        p["f0"], p["f1"] = frame_of(p["s0"]), frame_of(p["s1"])

    tl.cut = None
    for j, e in enumerate(tl.supers):
        fs = [i for i, fr in enumerate(tl.frames) if fr["fz"] == "super" and fr["sj"] == j]
        if fs:
            e["cut0"], e["cut1"] = fs[0], fs[-1] + 1
            e["fire"] = frame_of(e["s"] + 1 + e.get("startup", 10))
            if tl.cut is None:
                tl.cut = fs[0]
        else:
            e["cut0"] = e["cut1"] = e["fire"] = e["f"]

    tl.ko_f = None
    tl.ko_hit = None
    tl.ko_freeze = None
    tl.time_f = frame_of(1800) if tl.time_e is not None else None
    tl.judge_f = None
    win_delay = int(plan.get("win_delay_frames", 24))
    tl.win_f = min(tl.n - 1, tl.time_f + win_delay) if tl.time_f is not None else None
    winners = [i for i in range(len(m.fighters)) if m.fighters[i].get("win_style")]
    if not winners:
        winners = [3]
    tl.winners = winners

    tl._heat()
    _build_camera_g38(tl, m, plan)
    return True


def _want_g38(tl, m, gt, i):
    """每帧初始艺术目标 (cx, cz, W, pitch_deg)，之后由精确透视安全框求解器严格保证零出界。"""
    duel_mode = gt >= 1516.0
    win_mode = (tl.win_f is not None and i >= tl.win_f)
    boxes = _tracked_boxes(m, gt, win_mode=win_mode, winners=tl.winners)
    if not boxes:
        return 0.0, 2.0, 9.0, TL.PITCH

    bx0 = min(b[1] for b in boxes)
    bx1 = max(b[2] for b in boxes)
    bz0 = min(b[3] for b in boxes)
    bz1 = max(b[4] for b in boxes)
    cx = 0.5 * (bx0 + bx1)
    # 画面视觉中心偏向安全框中线（0.54 处，因为顶上血条占 22%）
    cz = 0.5 * (bz0 + bz1) + 0.35
    pitch = TL.PITCH

    if win_mode:
        # 胜利英雄特写：镜头缓慢推近，给 Gemini Helium 留出左下角胜利台词空间
        u_push = _ease((i - tl.win_f) / 75.0)
        W_des = 6.6 - 0.9 * u_push
        pitch = 1.8
        cx, cz, W = _solve_safe_cam(boxes, cx, cz - 0.2, W_des, pitch, x0=0.22, x1=0.78, y0=0.24, y1=0.76, w_min=5.4)
        return cx, cz, W, pitch

    # 基准最小画面宽度：四人挤在三米盒时略微拉开分清谁是谁；一对一后收窄紧跟
    if duel_mode:
        w_min = 6.0
    elif 1345.0 <= gt < 1495.0:
        w_min = 8.4            # 四人挤在窄盒里稍微拉开，不互相压死
    else:
        w_min = 7.8

    # 关键处艺术微调（推镜 + 缓慢移动，绝不死定格）
    if 1448.0 <= gt <= 1455.0:
        # Opus 倒地喊遗言：温和推近并略微环绕偏移
        w_min = 7.0
        pitch = 4.2
    elif 1497.5 <= gt <= 1528.8:
        # 1:14~1:37 专项镜位（保持 0:32 / 1:08 的人物尺度，不因 BOSS 飞高拉远）：
        # 1) 1500.2..1504.2：挑飞那一下先短暂跟着 BOSS 抬头（轻微仰拍 + 视线上扬），再回到豆包和 Helium；
        # 2) 1504.2..1506.9：链子从 BOSS 脚下穿过，画面保住 BOSS 双脚与下半身 + 豆包/Helium；
        # 3) 1506.9..1519.0：锁住豆包后推近豆包和 Helium，看清锁错人与豆包倒下；
        # 4) 1519.0..1528.8：只剩一对一，停在 Helium 身上等 BOSS 落回再两人同框。
        if 1500.2 <= gt <= 1504.2:
            # 挑飞抬头弧线：1502.1 处仰角达峰，随后回落对准豆包和 Helium
            u_up = math.sin(_ease((gt - 1500.2) / 4.0) * math.pi)
            pitch = TL.PITCH * (1.0 - u_up) + (-2.8) * u_up
            cz += 0.42 * u_up
            w_min = 7.8 + 0.6 * u_up
        elif 1504.2 < gt <= 1506.9:
            pitch = 3.2
            w_min = 7.8
        elif 1506.9 < gt <= 1518.8:
            # 推近特写：锁住豆包 → 拽回 → 75 伤倒地
            u_in = _ease((gt - 1506.9) / 2.2)
            pitch = 3.2 * (1.0 - u_in) + 4.0 * u_in
            w_min = 7.6 - 0.8 * u_in
        else:
            # 1518.8..1528.8：豆包已出局，稳稳留在 Helium 身上，等 BOSS 1527+ 落回平台再同框
            pitch = 4.4
            w_min = 7.0 if gt < 1526.6 else 7.4
    elif 1767.0 <= gt <= 1791.0:
        # 最后一砸：起跳（1767..1774）先给全身 + 温和低机位仰拍，随下扑（1774..1779）顺滑推近！
        u_in = _ease((gt - 1767.0) / 3.5)
        u_out = _ease((1791.0 - gt) / 6.0)
        u = min(u_in, u_out)
        pitch = TL.PITCH * (1.0 - u) + (-5.8) * u
        w_min = 7.4 if gt < 1774.2 else 6.2

    cx, cz, W = _solve_safe_cam(boxes, cx, cz, w_min, pitch, x0=SAFE_X0, x1=SAFE_X1, y0=SAFE_Y0, y1=SAFE_Y1, w_min=w_min)
    return cx, cz, W, pitch


def _build_camera_g38(tl, m, plan):
    n = tl.n
    CX = np.zeros(n)
    CZ = np.zeros(n)
    CW = np.zeros(n)
    CP = np.zeros(n)
    for i, fr in enumerate(tl.frames):
        CX[i], CZ[i], CW[i], CP[i] = _want_g38(tl, m, fr["gt"], i)

    # 开场全景轻推入战场（始终比安全需求宽，绝不出界）
    intro_pan = int(plan.get("intro_pan_frames", 120))
    if intro_pan > 0:
        i1 = min(intro_pan, n - 1)
        cx0, cz0, cw0, cp0 = CX[i1], CZ[i1], CW[i1], CP[i1]
        for i in range(min(intro_pan, n)):
            u = _ease(i / float(intro_pan))
            CX[i] = 0.0 * (1 - u) + cx0 * u
            CZ[i] = (cz0 + 0.9) * (1 - u) + cz0 * u
            CW[i] = (cw0 + 4.5) * (1 - u) + cw0 * u
            CP[i] = 2.0 * (1 - u) + cp0 * u

    # 极慢动作段（g38_slow，例如链穿脚下）加入柔和镜头推近与轻微横移，画面保持呼吸流动感
    for i, fr in enumerate(tl.frames):
        if fr["fz"] == "g38_slow":
            u = _ease(fr["fk"] / float(max(1, fr["fn"] - 1)))
            CX[i] += 0.25 * math.sin(u * math.pi)
            CP[i] -= 1.2 * u

    # 提前拉远包络（提前 12 帧开始拉开，防止快速起跳/挑飞时镜头跟慢半拍导致顶出画面）
    CW_env = CW.copy()
    for i in range(n):
        a = max(0, i - 10)
        b = min(n, i + 14)
        CW_env[i] = CW[a:b].max()

    def smooth1(A, sig):
        r = int(sig * 3)
        k = np.exp(-0.5 * (np.arange(-r, r + 1) / sig) ** 2)
        k /= k.sum()
        pad = np.concatenate([np.full(r, A[0]), A, np.full(r, A[-1])])
        return np.convolve(pad, k, mode="valid")

    tl.CX = smooth1(CX, 5.5)
    tl.CZ = smooth1(CZ, 5.0)
    tl.CW = np.exp(smooth1(np.log(np.maximum(CW_env, 1.0)), 6.5))
    tl.PITCH_ARR = smooth1(CP, 5.5)

    # 先算震屏（最后下砸 t=1775 强震屏！）
    SH = np.zeros((n, 2))
    rs = np.random.RandomState(38)
    jit = rs.uniform(-1.0, 1.0, (n, 2))
    for e in m.events:
        amp = 0.0
        t = e["type"]
        if t == "hit":
            amp = TL.SHAKE.get(e.get("kind"), 0.5)
            if e["s"] == 1775:
                amp = 3.8
            elif e["s"] in (1451, 1513):
                amp = 2.0
        elif t == "block":
            amp = 0.25
        elif t == "land" and e.get("kind") in ("slam", "down"):
            amp = 1.6 if e["s"] == 1779 else (0.75 if e.get("kind") == "slam" else 0.35)
        elif t == "ko":
            amp = 1.6
        if amp <= 0:
            continue
        f0 = e["f"]
        dur = 28 if e["s"] == 1775 else 14
        decay = 7.0 if e["s"] == 1775 else 3.8
        for i in range(f0, min(n, f0 + dur)):
            SH[i] += jit[i] * amp * math.exp(-(i - f0) / decay)
    tl.SH = SH

    # 最后下砸（t=1775）瞬间的温和冲击推镜（之后同样过安全框核查，绝不把头推出 HUD！）
    slam_f = next((i for i, fr in enumerate(tl.frames) if fr["gt"] >= 1775.0 - 1e-4), None)
    tl.g38_slam_f = slam_f
    if slam_f is not None:
        for k in range(slam_f, min(n, slam_f + 16)):
            tl.CW[k] *= (1.0 - 0.08 * (1.0 - _ease((k - slam_f) / 14.0)))

    # ---- 精确安全框回炉保障（3 轮平滑纠偏 + 末轮零容忍夹紧，把活人出界压到严格 0 帧！） ----
    for pass_k in range(3):
        dCX = np.zeros(n)
        dCZ = np.zeros(n)
        dW = np.zeros(n)
        margin_pad = 0.014 if pass_k < 2 else 0.008
        for i in range(n):
            fr = tl.frames[i]
            if fr["fz"] == "super":
                continue
            gt = fr["gt"]
            win_mode = (tl.win_f is not None and i >= tl.win_f)
            boxes = _tracked_boxes(m, gt, win_mode=win_mode, winners=tl.winners)
            if not boxes:
                continue
            # 考虑该帧实际震屏偏移后的位置
            sx_sh, sz_sh = tl.SH[i] * tl.CW[i] * 0.0045
            cx_eff = tl.CX[i] + sx_sh
            cz_eff = tl.CZ[i] + sz_sh
            y1_lim = 0.78 if win_mode else (SAFE_Y1 - margin_pad)
            cx_ok, cz_ok, w_ok = _solve_safe_cam(
                boxes, cx_eff, cz_eff, tl.CW[i], tl.PITCH_ARR[i],
                x0=SAFE_X0 + margin_pad, x1=SAFE_X1 - margin_pad,
                y0=SAFE_Y0 + margin_pad, y1=y1_lim, w_min=tl.CW[i]
            )
            dCX[i] = cx_ok - cx_eff
            dCZ[i] = cz_ok - cz_eff
            dW[i] = max(0.0, w_ok - tl.CW[i])
        if pass_k < 2:
            # 轻平滑，保持镜头丝滑
            tl.CX += smooth1(dCX, 2.5)
            tl.CZ += smooth1(dCZ, 2.5)
            tl.CW += smooth1(np.maximum(dW, 0.0), 3.0)
        else:
            # 末轮直接精确满足任何残余微小越界
            tl.CX += dCX
            tl.CZ += dCZ
            tl.CW += dW

    # 压暗（大招切入压暗）
    D = np.ones(n)
    for e in tl.supers:
        a, b = e["cut0"], e["fire"]
        for i in range(a, min(n, b + 12)):
            if i < b:
                D[i] = min(D[i], 1.0 - 0.55 * _ease((i - a) / 5.0))
            else:
                D[i] = min(D[i], 0.45 + 0.55 * _ease((i - b) / 12.0))
    tl.DIM = D


# ============================================================================== 2. 合成预处理（总血对比条 + 字幕表）
def init_composer(comp):
    m, tl = comp.m, comp.tl
    n = tl.n
    comp.hud_bottom = 186           # 1.5x 放大后的顶部总血对比条及差值签底沿
    b = m.boss
    chal = [k for k in range(len(m.fighters)) if k != b]
    comp._g38_chal = chal
    comp._g38_boss = b

    team_hp = np.sum(comp.hp[:, chal], axis=1)
    boss_hp = comp.hp[:, b]
    comp._g38_team_hp = team_hp
    comp._g38_boss_hp = boss_hp

    # 反超视觉过冲曲线：264:261 反超瞬间条子明显撞过中线并回弹定住！
    raw_pos = 0.5 + 0.44 * np.tanh((team_hp - boss_hp) / 340.0)
    diff = team_hp - boss_hp
    min_nudge = np.where(diff > 0, np.maximum(raw_pos, 0.542),
                np.where(diff < 0, np.minimum(raw_pos, 0.458), 0.5))
    low_phase = np.clip((1400.0 - np.minimum(team_hp, boss_hp)) / 600.0, 0.0, 1.0)
    target_pos = raw_pos * (1.0 - low_phase) + min_nudge * low_phase

    # 侦测领先易主
    flips = []
    prev_sign = 0
    for i in range(n):
        d = int(round(team_hp[i] - boss_hp[i]))
        sg = 1 if d > 0 else (-1 if d < 0 else 0)
        if sg != 0 and prev_sign != 0 and sg != prev_sign:
            flips.append((i, sg, d, int(round(team_hp[i])), int(round(boss_hp[i])), float(tl.frames[i]["gt"])))
        if sg != 0:
            prev_sign = sg
    comp._g38_flips = flips

    smooth_pos = np.zeros(n)
    smooth_pos[0] = target_pos[0]
    vel = 0.0
    for i in range(1, n):
        # 欠阻尼弹簧：反超瞬间有真实“撞过中线”的冲劲与弹性！
        force = (target_pos[i] - smooth_pos[i - 1]) * 0.28
        vel = vel * 0.58 + force
        smooth_pos[i] = max(0.05, min(0.95, smooth_pos[i - 1] + vel))
    comp._g38_bar_pos = smooth_pos

    # 限制 Opus 遗言气泡显示范围，避免遮挡 t=1497 队长大招拆解
    for d0 in comp.says:
        if d0["trig"] == "LAST" and d0["who"] == 0:
            d0["f1"] = min(d0["f1"], tl.frame_of(1478))

    comp._g38_team_hit = np.zeros(n, dtype=int)
    comp._g38_boss_hit = np.zeros(n, dtype=int)
    last_t, last_b = -999, -999
    for i in range(1, n):
        if team_hp[i] < team_hp[i - 1] - 1.0:
            last_t = i
        if boss_hp[i] < boss_hp[i - 1] - 1.0:
            last_b = i
        comp._g38_team_hit[i] = i - last_t
        comp._g38_boss_hit[i] = i - last_b

    # 预加载底部字幕表（来自 plan["subtitles"]）
    comp._g38_subs = tl.g38_plan.get("subtitles", [])


# ============================================================================== 3. 顶部 HUD（1.5x 总血对比条 + 紧凑个人卡 + 出局收成小头像）
def _draw_compact_chal(comp, cv, x0, y0, ch_h, k, i, s, alive_w):
    """挑战者小卡：活着显示紧凑血条卡，出局立刻收成 68px 小头像章，省空间且一眼看出剩谁！"""
    from PIL import Image, ImageDraw
    import compose13 as C
    m = comp.m
    fd = m.fighters[k]
    col = C.rgb(fd["color"])
    tc = comp.tcol[k] or col
    out = not comp.alive[i, k]

    if out:
        cw = 68 * s
        lay = Image.new("RGBA", (int(cw + 40 * s), int(ch_h + 40 * s)), (0, 0, 0, 0))
        ox, oy = 20 * s, 16 * s
        C.shadow_panel(lay, (ox, oy, ox + cw, oy + ch_h), int(14 * s), fill=(48, 42, 46, 232), blur=5, alpha=55)
        d = ImageDraw.Draw(lay)
        av = C.avatar(fd["key"], int(46 * s))
        arr = np.array(av).astype(float)
        g = arr[:, :, :3].mean(axis=2, keepdims=True)
        arr[:, :, :3] = arr[:, :, :3] * 0.22 + g * 0.78 * 0.75
        av = Image.fromarray(arr.astype(np.uint8))
        C.paste(lay, av, ox + (cw - av.size[0]) / 2.0, oy + 4 * s)
        d = ImageDraw.Draw(lay)
        d.rounded_rectangle((ox, oy, ox + cw, oy + ch_h), int(14 * s), outline=(140, 130, 134, 220), width=max(1, int(2 * s)))
        d.rounded_rectangle((ox + 5 * s, oy + ch_h - 20 * s, ox + cw - 5 * s, oy + ch_h - 3 * s), int(7 * s), fill=(158, 36, 36, 238))
        d.text((ox + cw / 2.0, oy + ch_h - 11.5 * s), "出局", font=C.font(13 * s, "Black"), fill=(255, 242, 230), anchor="mm")
        C.paste(cv, lay, x0 - ox, y0 - oy)
        return cw

    cw = alive_w
    lay = Image.new("RGBA", (int(cw + 50 * s), int(ch_h + 50 * s)), (0, 0, 0, 0))
    ox, oy = 25 * s, 18 * s
    r = int(14 * s)
    C.shadow_panel(lay, (ox, oy, ox + cw, oy + ch_h), r, blur=6, alpha=60)
    d = ImageDraw.Draw(lay)
    d.rounded_rectangle((ox, oy, ox + cw, oy + ch_h), r, outline=tc + (255,), width=max(2, int(3 * s)))
    av = C.avatar(fd["key"], int(48 * s))
    ax, ay = ox + 8 * s, oy + (ch_h - av.size[1]) / 2.0
    d.rounded_rectangle((ax - 2.5 * s, ay - 2.5 * s, ax + av.size[0] + 2.5 * s, ay + av.size[1] + 2.5 * s), int(12 * s), fill=col + (255,))
    C.paste(lay, av, ax, ay)
    d = ImageDraw.Draw(lay)

    bx0 = ax + av.size[0] + 9 * s
    bw = ox + cw - 10 * s - bx0
    name = fd["name"]
    nm_sz = 16 if len(name) > 10 else 19
    nm_ft = C.font(nm_sz * s, "Bold")
    while d.textlength(name, font=nm_ft) > bw - 2 * s and len(name) > 2:
        name = name[:-1]
    d.text((bx0, oy + 5 * s), name, font=nm_ft, fill=C.INK)

    by, bh, sl = oy + 29 * s, 19 * s, 8 * s
    d.polygon(C.slant_poly(bx0, by, bw, bh, sl, False), fill=(52, 44, 42, 240))
    hp_f = comp.hp[i, k] / float(m.hpmax(k))
    lag_f = comp.lag[i, k] / float(m.hpmax(k))
    ins = 2.5 * s
    for frac, fill in ((lag_f, (255, 248, 236, 255)), (hp_f, (C.mixc(col, (255, 68, 56), 0.55) if hp_f < 0.3 else col) + (255,))):
        if frac > 0.001:
            w = (bw - 2 * ins) * frac
            d.polygon(C.slant_poly(bx0 + ins, by + ins, w, bh - 2 * ins, sl * 0.8, False), fill=fill)
    d.text((bx0 + bw - 6 * s - sl, by + bh / 2.0), "%d" % int(round(comp.hp[i, k])), font=C.font(16 * s, "Black"),
           fill=(255, 255, 255), anchor="rm", stroke_width=max(1, int(2 * s)), stroke_fill=(44, 36, 34))

    en = comp.en[i, k]
    eg = 5 * s
    ew, eh = (bw - 2 * eg) / 3.0, 6.5 * s
    ey = by + bh + 4.5 * s
    for j in range(3):
        ex = bx0 + j * (ew + eg)
        d.rounded_rectangle((ex, ey, ex + ew, ey + eh), int(3 * s), fill=(52, 44, 42, 220))
        fr = max(0.0, min(1.0, en - j))
        if fr > 0:
            c2 = C.mixc(col, (255, 236, 150), 0.35) if fr >= 0.999 else C.mixc(col, (255, 255, 255), 0.35)
            d.rounded_rectangle((ex + 1 * s, ey + 1 * s, ex + 1 * s + (ew - 2 * s) * fr, ey + eh - 1 * s), int(2 * s), fill=c2 + (255,))

    C.paste(cv, lay, x0 - ox, y0 - oy)
    return cw


def draw_hud(comp, cv, i, s):
    from PIL import Image, ImageDraw
    import compose13 as C
    import jhui13 as JH
    m, tl = comp.m, comp.tl
    W, H = cv.size
    gt = tl.frames[i]["gt"]
    chal = comp._g38_chal
    b = comp._g38_boss

    # ---- 第一排：左侧三挑战者（活着紧凑血条，出局收成 68px 小头像）| 中央时钟 | 右侧 BOSS 卡片 ----
    y0 = 8 * s
    ch_h = 64 * s
    n_alive = sum(1 for k in chal if comp.alive[i, k])
    # 存活人数越少，留存的个人卡越舒展清晰（3 人时 246px，1 人时 310px）
    alive_w = (246 if n_alive >= 3 else (276 if n_alive == 2 else 310)) * s
    x_cur = 18 * s
    for k in chal:
        used_w = _draw_compact_chal(comp, cv, x_cur, y0, ch_h, k, i, s, alive_w)
        x_cur += used_w + 8 * s

    bw = 540 * s
    bx = W - 18 * s - bw
    _draw_boss_card_right(comp, cv, bx, y0, bw, ch_h, b, i, s)

    _draw_clock_g38(comp, cv, gt, i, s, W / 2.0, y0 + ch_h / 2.0)

    # ---- 第二排：1.5x 放大版 "三人合计 vs BOSS" 总血对比条（手机一眼看清！） ----
    _draw_total_bar(comp, cv, i, s, y0 + ch_h + 8 * s)

    # ---- 底部字幕（旁白 vs 选手台词双样式，与左下角胜利台词零重叠） ----
    _draw_subtitles(comp, cv, i, s)

    # ---- 钟响瞬间精炼提示（仅在停半拍期间闪一下，不压住胜利画面） ----
    if tl.time_f is not None and tl.win_f is not None:
        if tl.time_f <= i < tl.win_f:
            age = i - tl.time_f
            sc = 1.0 + 0.55 * max(0.0, 1.0 - age / 5.0) ** 2
            al = min(1.0, (age + 1) / 3.0) * (1.0 if age < (tl.win_f - tl.time_f - 5) else max(0.0, (tl.win_f - i) / 5.0))
            lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
            dl = ImageDraw.Draw(lay)
            dl.text((W / 2 + 5 * s, H * 0.44 + 6 * s), "时间到！", font=C.font(146 * s * sc, "Black"),
                    fill=(30, 18, 16, 195), anchor="mm")
            dl.text((W / 2, H * 0.44), "时间到！", font=C.font(146 * s * sc, "Black"),
                    fill=(255, 220, 100), anchor="mm", stroke_width=int(9 * s), stroke_fill=(140, 34, 28))
            cv.alpha_composite(comp.fade(lay, al))

    # 最后下砸瞬间（t=1775）暖金冲击闪 + 强节奏感
    if getattr(tl, "g38_slam_f", None) is not None:
        age_s = i - tl.g38_slam_f
        if 0 <= age_s < 7:
            a_fl = int(135 * (1.0 - age_s / 7.0) ** 1.3)
            cv.alpha_composite(Image.new("RGBA", cv.size, (255, 240, 190, a_fl)))

    # 开头 3.2 秒极简场次角标（移到左上角小签或中下偏上，绝不与底部字幕重叠！）
    if i < 96:
        a = min(1.0, (i + 1) / 10.0) * (1.0 if i < 74 else max(0.0, (96 - i) / 22.0))
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        dl = ImageDraw.Draw(lay)
        txt = "王冠庭院 · BOSS 战 第 38 局"
        ft = C.font(24 * s, "Black")
        tw = dl.textlength(txt, font=ft) + 36 * s
        x0_b, y0_b = 26 * s, 196 * s
        C.shadow_panel(lay, (x0_b, y0_b, x0_b + tw, y0_b + 42 * s), int(21 * s), fill=(24, 18, 28, 220), blur=6, alpha=70)
        dl = ImageDraw.Draw(lay)
        dl.rounded_rectangle((x0_b, y0_b, x0_b + tw, y0_b + 42 * s), int(21 * s), outline=JH.GOLD + (230,), width=max(1, int(2 * s)))
        dl.text((x0_b + tw / 2, y0_b + 21 * s), txt, font=ft, fill=(255, 246, 232), anchor="mm")
        cv.alpha_composite(comp.fade(lay, a))


def _draw_boss_card_right(comp, cv, bx, y0, bw, bh, b, i, s):
    from PIL import Image, ImageDraw
    import compose13 as C
    m = comp.m
    fd = m.fighters[b]
    col = C.rgb(fd["color"])
    gold, deep = (246, 200, 92), (56, 16, 38)
    lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
    C.shadow_panel(lay, (bx, y0, bx + bw, y0 + bh), int(14 * s), fill=deep + (242,), blur=8, alpha=85)
    d = ImageDraw.Draw(lay)
    d.rounded_rectangle((bx, y0, bx + bw, y0 + bh), int(14 * s), outline=gold + (255,), width=max(2, int(3 * s)))
    av = C.avatar(fd["key"], int(48 * s))
    ax = bx + bw - 10 * s - av.size[0]
    ay = y0 + (bh - av.size[1]) / 2.0
    d.rounded_rectangle((ax - 2.5 * s, ay - 2.5 * s, ax + av.size[0] + 2.5 * s, ay + av.size[1] + 2.5 * s), int(12 * s), fill=gold + (255,))
    C.paste(lay, av, ax, ay)
    d = ImageDraw.Draw(lay)
    comp.crown(d, ax + av.size[0] / 2.0, ay - 3 * s, 24 * s, gold + (255,), outline=(120, 60, 20, 255))

    x0b = bx + 14 * s
    x1b = ax - 12 * s
    d.text((x0b, y0 + 16 * s), fd["name"], font=C.font(22 * s, "Black"), fill=(255, 246, 236), anchor="lm")
    mx = m.hpmax(b)
    hpv = comp.hp[i, b]
    d.text((x1b, y0 + 16 * s), "%d / %d" % (int(round(hpv)), mx), font=C.font(18 * s, "Black"), fill=(255, 236, 214), anchor="rm")

    yb, hb = y0 + 30 * s, 20 * s
    d.rounded_rectangle((x0b, yb, x1b, yb + hb), int(6 * s), fill=(26, 8, 18, 255))
    ins = 2.5 * s
    L = x1b - x0b - 2 * ins
    hp_f, lag_f = hpv / float(mx), comp.lag[i, b] / float(mx)
    if lag_f > 0.001:
        d.rounded_rectangle((x0b + ins, yb + ins, x0b + ins + L * lag_f, yb + hb - ins), int(4 * s), fill=(255, 244, 232, 255))
    if hp_f > 0.001:
        d.rounded_rectangle((x0b + ins, yb + ins, x0b + ins + L * hp_f, yb + hb - ins), int(4 * s), fill=(232, 54, 96, 255))
        if L * hp_f > 10 * s:
            d.rectangle((x0b + ins + 3 * s, yb + ins + 1 * s, x0b + ins + L * hp_f - 3 * s, yb + ins + (hb - 2 * ins) * 0.34),
                        fill=(255, 152, 174, 255))
    base = max(1, m.hp_max)
    j = 1
    while base * j < mx - 1:
        xx = x0b + ins + L * base * j / float(mx)
        d.line([(xx, yb + 2 * s), (xx, yb + hb - 2 * s)], fill=(26, 8, 18, 235), width=max(2, int(2.5 * s)))
        j += 1

    en = comp.en[i, b]
    ew, eh, eg = 44 * s, 6.5 * s, 5 * s
    ey = yb + hb + 4 * s
    ex0 = x1b - 3 * ew - 2 * eg
    for q in range(3):
        ex = ex0 + q * (ew + eg)
        d.rounded_rectangle((ex, ey, ex + ew, ey + eh), int(3 * s), fill=(26, 8, 18, 230))
        fr = max(0.0, min(1.0, en - q))
        if fr > 0:
            c2 = C.mixc(col, (255, 236, 150), 0.35) if fr >= 0.999 else C.mixc(col, (255, 255, 255), 0.35)
            d.rounded_rectangle((ex + 1 * s, ey + 1 * s, ex + 1 * s + (ew - 2 * s) * fr, ey + eh - 1 * s), int(2 * s), fill=c2 + (255,))
    cv.alpha_composite(lay)


def _draw_clock_g38(comp, cv, gt, i, s, cx, cy):
    from PIL import ImageDraw
    import compose13 as C
    m = comp.m
    g2 = min(gt, m.end_step if m.end_step is not None else gt)
    rem = max(0.0, m.clock0 - g2 / 30.0)
    urgent = rem <= 5.05

    if urgent:
        pw, ph = 148 * s, 60 * s
        x0, y0 = cx - pw / 2.0, cy - ph / 2.0
        C.shadow_panel(cv, (x0, y0, x0 + pw, y0 + ph), int(18 * s), fill=(255, 250, 240, 245), blur=8, alpha=80)
        d = ImageDraw.Draw(cv)
        pulse = 0.5 + 0.5 * math.sin(i * 0.45) if rem <= 2.1 and rem > 0.01 else 0.0
        bg_c = C.mixc((156, 26, 44), (222, 42, 52), pulse) if rem <= 2.1 else (86, 36, 108)
        d.rounded_rectangle((x0 + 4 * s, y0 + 4 * s, x0 + pw - 4 * s, y0 + ph - 4 * s), int(15 * s), fill=bg_c + (255,))
        d.rounded_rectangle((x0, y0, x0 + pw, y0 + ph), int(18 * s), outline=(255, 214, 96, 255), width=max(2, int(3 * s)))
        txt = "%.2f" % rem if rem > 0.005 else "0.00"
        d.text((cx, cy - 1 * s), txt, font=C.font(40 * s, "Black"), fill=(255, 252, 240), anchor="mm")
    else:
        comp.clock(cv, gt, s, cx, cy, 34 * s, fs=36)


def _draw_total_bar(comp, cv, i, s, y0):
    """1.5x 放大版 "三人合计 对 BOSS" 总血对比条（手机端一眼清晰）：
    反超瞬间：弹簧撞过中线 + 双环金色冲击波 + 数字弹大 1.55x + "-110" 伤害飞字 + 金色大号差值牌！"""
    from PIL import Image, ImageDraw
    import compose13 as C
    W, H = cv.size
    thp = int(round(comp._g38_team_hp[i]))
    bhp = int(round(comp._g38_boss_hp[i]))
    diff = thp - bhp
    pos = float(comp._g38_bar_pos[i])
    gt_now = comp.tl.frames[i]["gt"]

    flip_age = 999
    flip_sign = 0
    flip_gt = 0.0
    for (fi, sg, fd, tv, bv, fgt) in comp._g38_flips:
        if 0 <= i - fi < 60:
            flip_age = i - fi
            flip_sign = sg
            flip_gt = fgt

    big_flip = (flip_age < 54) and (flip_gt >= 1400.0)
    final_flip_boom = (flip_age < 60) and (flip_gt >= 1770.0)
    final_lead = (gt_now >= 1775.5) and (diff > 0)

    pw = 1440 * s
    ph = 66 * s
    x0 = W / 2.0 - pw / 2.0

    lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
    C.shadow_panel(lay, (x0, y0, x0 + pw, y0 + ph), int(30 * s), fill=(22, 16, 28, 242), blur=10, alpha=95)
    d = ImageDraw.Draw(lay)

    edge_c = (218, 186, 114)
    if big_flip or final_lead:
        flash = max(0.0, 1.0 - flip_age / 30.0) if big_flip else 0.45
        fc = (255, 228, 92) if (flip_sign > 0 or final_lead) else (255, 78, 108)
        edge_c = C.mixc(edge_c, fc, flash)
    d.rounded_rectangle((x0, y0, x0 + pw, y0 + ph), int(30 * s), outline=edge_c + (255,),
                        width=max(2, int((5 if final_flip_boom else (4 if big_flip else 2.5)) * s)))

    bar_x0 = x0 + 312 * s
    bar_x1 = x0 + pw - 312 * s
    bar_w = bar_x1 - bar_x0
    bar_y0 = y0 + 12 * s
    bar_y1 = y0 + ph - 12 * s
    bar_h = bar_y1 - bar_y0
    mid_x = (bar_x0 + bar_x1) / 2.0
    split_x = bar_x0 + bar_w * max(0.04, min(0.96, pos))

    d.rounded_rectangle((bar_x0, bar_y0, bar_x1, bar_y1), int(16 * s), fill=(14, 10, 18, 255))

    blue_main = (52, 148, 255)
    blue_hi = (156, 220, 255)
    red_main = (228, 48, 90)
    red_hi = (255, 148, 174)
    if big_flip and flip_age < 28:
        fl = 1.0 - flip_age / 28.0
        if flip_sign > 0:
            blue_main = C.mixc(blue_main, (255, 232, 110), 0.78 * fl)
        else:
            red_main = C.mixc(red_main, (255, 188, 128), 0.62 * fl)

    ins = 3 * s
    d.rounded_rectangle((bar_x0 + ins, bar_y0 + ins, split_x, bar_y1 - ins), int(13 * s), fill=blue_main + (255,))
    d.rounded_rectangle((split_x, bar_y0 + ins, bar_x1 - ins, bar_y1 - ins), int(13 * s), fill=red_main + (255,))
    sl = 12 * s
    d.polygon([(split_x - 14 * s, bar_y0 + ins), (split_x + sl / 2, bar_y0 + ins),
               (split_x - sl / 2, bar_y1 - ins), (split_x - 14 * s, bar_y1 - ins)], fill=blue_main + (255,))
    d.polygon([(split_x + sl / 2, bar_y0 + ins), (split_x + 14 * s, bar_y0 + ins),
               (split_x + 14 * s, bar_y1 - ins), (split_x - sl / 2, bar_y1 - ins)], fill=red_main + (255,))
    d.rectangle((bar_x0 + 10 * s, bar_y0 + ins, split_x - 3 * s, bar_y0 + ins + bar_h * 0.30), fill=blue_hi + (145,))
    d.rectangle((split_x + 3 * s, bar_y0 + ins, bar_x1 - 10 * s, bar_y0 + ins + bar_h * 0.30), fill=red_hi + (135,))
    # 分界亮白斜光刀（反超瞬间加粗爆发！）
    d.line([(split_x + sl / 2, bar_y0 + 1 * s), (split_x - sl / 2, bar_y1 - 1 * s)],
           fill=(255, 254, 240, 255), width=max(3, int((8 if final_flip_boom and flip_age < 20 else 5) * s)))

    # 50% 中线标尺（醒目金白中线）
    d.line([(mid_x, bar_y0 - 6 * s), (mid_x, bar_y1 + 6 * s)], fill=(255, 236, 168, 245), width=max(2, int(3.5 * s)))
    d.polygon([(mid_x, bar_y0 - 10 * s), (mid_x - 7 * s, bar_y0 - 1 * s), (mid_x + 7 * s, bar_y0 - 1 * s)], fill=(255, 236, 168, 255))
    d.polygon([(mid_x, bar_y1 + 10 * s), (mid_x - 7 * s, bar_y1 + 1 * s), (mid_x + 7 * s, bar_y1 + 1 * s)], fill=(255, 236, 168, 255))

    # 大号数字跳变（1.5x 字号：46px Black，反超瞬间弹到 1.55x = 71px！）
    boom_pop = 0.52 * max(0.0, 1.0 - flip_age / 18.0) if final_flip_boom else (0.34 * max(0.0, 1.0 - flip_age / 14.0) if big_flip else 0.0)
    t_pop = 1.0 + 0.24 * max(0.0, 1.0 - comp._g38_team_hit[i] / 8.0) + (boom_pop if flip_sign > 0 else 0.0)
    b_pop = 1.0 + 0.30 * max(0.0, 1.0 - comp._g38_boss_hit[i] / 10.0) + (boom_pop if (flip_sign < 0 or final_flip_boom) else 0.0)
    t_col = (255, 236, 110) if ((big_flip and flip_sign > 0 and flip_age < 36) or final_lead) else (136, 208, 255)
    b_col = (255, 134, 152) if not (big_flip and flip_sign < 0 and flip_age < 30) else (255, 214, 120)

    d.text((x0 + 24 * s, y0 + ph / 2.0), "三人合计", font=C.font(24 * s, "Black"), fill=(214, 228, 246), anchor="lm")
    d.text((bar_x0 - 18 * s, y0 + ph / 2.0), "%d" % thp, font=C.font(46 * s * t_pop, "Black"), fill=t_col, anchor="rm",
           stroke_width=max(2, int(3 * s)), stroke_fill=(16, 14, 24))
    d.text((bar_x1 + 18 * s, y0 + ph / 2.0), "%d" % bhp, font=C.font(46 * s * b_pop, "Black"), fill=b_col, anchor="lm",
           stroke_width=max(2, int(3 * s)), stroke_fill=(16, 14, 24))
    d.text((x0 + pw - 24 * s, y0 + ph / 2.0), "BOSS", font=C.font(24 * s, "Black"), fill=(246, 206, 216), anchor="rm")

    # 最后下砸 "-110" 伤害数字在 BOSS 总血旁弹起（只在砸中后出现！）
    if getattr(comp.tl, "g38_slam_f", None) is not None:
        age_sl = i - comp.tl.g38_slam_f
        if 0 <= age_sl < 42:
            u_sl = age_sl / 42.0
            a_sl = int(255 * min(1.0, (age_sl + 1) / 3.0) * (1.0 if age_sl < 28 else max(0.0, (42 - age_sl) / 14.0)))
            dy_sl = -28 * s * _ease_out(u_sl)
            sc_sl = 1.0 + 0.45 * max(0.0, 1.0 - age_sl / 8.0)
            d.text((bar_x1 + 148 * s, y0 + ph / 2.0 + dy_sl), "-110!", font=C.font(36 * s * sc_sl, "Black"),
                   fill=(255, 224, 86, a_sl), anchor="lm", stroke_width=max(2, int(4 * s)), stroke_fill=(156, 24, 28, a_sl))

    # 大号居中差值签（挂在总血条正下方，手机清晰可读！）
    cy_tag = y0 + ph + 18 * s
    if diff > 0:
        tag_txt = ("反超 +%d！" % diff) if ((big_flip and flip_sign > 0) or final_lead) else ("挑战方领先 +%d" % diff)
        tag_bg = (240, 174, 24) if ((big_flip and flip_sign > 0) or final_lead) else (34, 112, 212)
        tag_fg = (28, 18, 12) if ((big_flip and flip_sign > 0) or final_lead) else (255, 255, 255)
    elif diff < 0:
        tag_txt = ("BOSS 反超 +%d" % (-diff)) if (big_flip and flip_sign < 0) else ("落后 %d" % diff)
        tag_bg = (192, 30, 66)
        tag_fg = (255, 250, 244)
    else:
        tag_txt = "平手"
        tag_bg = (82, 74, 86)
        tag_fg = (255, 250, 240)

    tag_sc = 1.0 + (0.42 * max(0.0, 1.0 - flip_age / 16.0) if final_flip_boom else (0.28 * max(0.0, 1.0 - flip_age / 14.0) if big_flip else 0.0))
    ft_t = C.font(24 * s * tag_sc, "Black")
    tw = d.textlength(tag_txt, font=ft_t) + 32 * s
    th = 34 * s * tag_sc
    d.rounded_rectangle((mid_x - tw / 2.0, cy_tag - th / 2.0, mid_x + tw / 2.0, cy_tag + th / 2.0), int(th / 2.0),
                        fill=tag_bg + (248,), outline=(255, 248, 224, 255), width=max(2, int(2.5 * s)))
    d.text((mid_x, cy_tag), tag_txt, font=ft_t, fill=tag_fg, anchor="mm")

    # 双环金色冲击波（反超瞬间从中线向外爆发，最后反超双层更大更爽！）
    if big_flip and flip_age < 34:
        cy_bar = (bar_y0 + bar_y1) / 2.0
        rc = (255, 228, 92) if flip_sign > 0 else (255, 84, 114)
        for ring_i, delay in ((0, 0), (1, 6)):
            if ring_i == 1 and not final_flip_boom:
                continue
            ra = flip_age - delay
            if 0 <= ra < 28:
                u = ra / 28.0
                ring_a = int(240 * (1.0 - u) ** 1.4)
                rx = (24 + (260 if final_flip_boom else 160) * _ease_out(u)) * s
                ry = (14 + (54 if final_flip_boom else 36) * _ease_out(u)) * s
                d.ellipse((mid_x - rx, cy_bar - ry, mid_x + rx, cy_bar + ry),
                          outline=rc + (ring_a,), width=max(2, int((7 * (1.0 - u) + 1.5) * s)))

    cv.alpha_composite(lay)


# ============================================================================== 4. 底部双样式字幕（旁白 vs 选手台词）
def _draw_subtitles(comp, cv, i, s):
    """底部清晰字幕（照第 14 集风格）：
    - 旁白：居中白字粗黑描边 + 柔和半透明黑圆角底条；
    - 选手台词（如 Opus 遗言）：暖色高亮左边条 + 说话人徽章 + 暖白衬线体；
    - 胜利句（B38-023）已由左下角行楷胜利横幅大字展示，自动避让不重复叠字。"""
    from PIL import Image, ImageDraw
    import compose13 as C
    import jhui13 as JH
    subs = getattr(comp, "_g38_subs", None)
    if not subs:
        return
    sec = i / 30.0
    active = None
    for sub in subs:
        if sub["t0"] <= sec <= sub["t1"]:
            active = sub
            break
    if active is None:
        return
    # 胜利阶段若左下角胜利大字已经出场，不再叠底部字幕
    if active.get("line_id") == "B38-023":
        return

    W, H = cv.size
    age = sec - active["t0"]
    rem = active["t1"] - sec
    al = min(1.0, age / 0.08) * min(1.0, rem / 0.10)
    if al <= 0.01:
        return

    txt = active["text"]
    is_quote = active.get("kind") == "quote"
    speaker = active.get("speaker", "")

    lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    cy = H - 56 * s

    if is_quote:
        # 选手台词样式：角色主色高亮边条 + 说话人签 + 衬线粗体引号句
        ft_sp = C.font(26 * s, "Black")
        ft_tx = C.font(38 * s, "Bold", path=C.FONT_SERIF)
        qtxt = "「%s」" % txt.strip("「」")
        sp_w = d.textlength(speaker, font=ft_sp) + 26 * s
        tx_w = d.textlength(qtxt, font=ft_tx)
        pad_x = 26 * s
        pw = sp_w + 18 * s + tx_w + 2 * pad_x
        ph = 64 * s
        x0 = W / 2.0 - pw / 2.0
        y0 = cy - ph / 2.0
        col = (232, 134, 48) if "Opus" in speaker else (112, 184, 255)
        d.rounded_rectangle((x0, y0, x0 + pw, y0 + ph), int(18 * s), fill=(26, 18, 16, 228),
                            outline=col + (255,), width=max(2, int(3 * s)))
        # 说话人圆角徽章
        bx0 = x0 + pad_x
        d.rounded_rectangle((bx0, y0 + 13 * s, bx0 + sp_w, y0 + ph - 13 * s), int(14 * s), fill=col + (255,))
        d.text((bx0 + sp_w / 2.0, cy), speaker, font=ft_sp, fill=(255, 252, 245), anchor="mm")
        d.text((bx0 + sp_w + 16 * s, cy), qtxt, font=ft_tx, fill=(255, 246, 224), anchor="lm",
               stroke_width=max(2, int(3 * s)), stroke_fill=(24, 16, 14))
    else:
        # 旁白样式：干净俐落的白字黑边 + 柔和圆角深底（手机端极其清晰）
        ft = C.font(38 * s, "Bold")
        tw = d.textlength(txt, font=ft)
        pw = tw + 48 * s
        ph = 58 * s
        x0 = W / 2.0 - pw / 2.0
        y0 = cy - ph / 2.0
        d.rounded_rectangle((x0, y0, x0 + pw, y0 + ph), int(16 * s), fill=(12, 10, 18, 188))
        d.text((W / 2.0, cy), txt, font=ft, fill=(255, 255, 255), anchor="mm",
               stroke_width=max(2, int(3.5 * s)), stroke_fill=(14, 12, 18))

    cv.alpha_composite(comp.fade(lay, al))


# ============================================================================== 5. 焦点聚光 + 4 处克制战术标注（绝不剧透）
def _dashed_line(d, p0, p1, col, width, dash=14, gap=9):
    dx, dy = p1[0] - p0[0], p1[1] - p0[1]
    L = math.hypot(dx, dy)
    if L < 2:
        return
    ux, uy = dx / L, dy / L
    t = 0.0
    while t < L:
        t2 = min(L, t + dash)
        d.line([(p0[0] + ux * t, p0[1] + uy * t), (p0[0] + ux * t2, p0[1] + uy * t2)], fill=col, width=width)
        t += dash + gap


def _arrow_head(d, tip, tail, col, size):
    dx, dy = tip[0] - tail[0], tip[1] - tail[1]
    L = math.hypot(dx, dy)
    if L < 1e-3:
        return
    ux, uy = dx / L, dy / L
    px, py = -uy, ux
    p1 = (tip[0] - ux * size + px * size * 0.55, tip[1] - uy * size + py * size * 0.55)
    p2 = (tip[0] - ux * size - px * size * 0.55, tip[1] - uy * size - py * size * 0.55)
    d.polygon([tip, p1, p2], fill=col)


def _dashed_circle(d, cx, cy, r, col, width, n=22):
    for k in range(n):
        a0 = 2 * math.pi * k / n
        a1 = 2 * math.pi * (k + 0.58) / n
        p0 = (cx + math.cos(a0) * r, cy + math.sin(a0) * r)
        p1 = (cx + math.cos(a1) * r, cy + math.sin(a1) * r)
        d.line([p0, p1], fill=col, width=width)


def _pill(d, cx, cy, text, bg, fg, s, fs=23, edge=(255, 255, 255)):
    import compose13 as C
    ft = C.font(fs * s, "Black")
    tw = d.textlength(text, font=ft) + 26 * s
    th = (fs + 14) * s
    d.rounded_rectangle((cx - tw / 2.0, cy - th / 2.0, cx + tw / 2.0, cy + th / 2.0), int(th / 2.0),
                        fill=bg + (240,), outline=edge + (255,), width=max(1, int(2.5 * s)))
    d.text((cx, cy), text, font=ft, fill=fg, anchor="mm")


def _window_alpha(gt, a, b, fade=0.6):
    if gt < a or gt > b:
        return 0.0
    u1 = min(1.0, (gt - a) / max(0.05, fade))
    u2 = min(1.0, (b - gt) / max(0.05, fade))
    return min(u1, u2)


def _spotlight(comp, cv, i, s, seats, strength=0.34, ring_col=None):
    """四人混战/关键解说焦点：给正在说的角色描柔和亮圈，其余区域轻微压暗，一眼分清主角。"""
    from PIL import Image, ImageDraw
    W, H = cv.size
    m, tl = comp.m, comp.tl
    gt = tl.frames[i]["gt"]
    centers = []
    for k in seats:
        st = m.at(k, gt)
        if not st["vis"]:
            continue
        px, py = comp.project(i, (st["x"], 0.0, st["z"] + 0.95), W, H)
        centers.append((k, px, py))
    if not centers:
        return
    # 柔和聚光压暗（在 1/4 分辨率上算，极快无锯齿）
    yy, xx = np.mgrid[0:H:4, 0:W:4].astype(np.float32)
    mask = np.ones_like(xx)
    rad = 0.13 * W
    for (_, px, py) in centers:
        rr = np.sqrt((xx - px) ** 2 + (yy - py) ** 2) / rad
        m1 = np.clip((rr - 0.72) / 0.85, 0.0, 1.0)
        mask = np.minimum(mask, m1)
    dim_a = (mask * strength * 255.0).astype(np.uint8)
    vig = Image.fromarray(dim_a).resize((W, H), Image.BILINEAR)
    dark = Image.new("RGBA", (W, H), (8, 6, 14, 0))
    dark.putalpha(vig)
    cv.alpha_composite(dark)

    # 给焦点人物描一圈干净亮环
    lay = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    d = ImageDraw.Draw(lay)
    import compose13 as C
    for (k, px, py) in centers:
        col = ring_col or C.rgb(m.fighters[k]["color"])
        r_out = 72 * s
        d.ellipse((px - r_out, py - r_out * 1.18, px + r_out, py + r_out * 1.18),
                  outline=col + (185,), width=max(2, int(4.5 * s)))
        d.ellipse((px - r_out + 4 * s, py - r_out * 1.18 + 4 * s, px + r_out - 4 * s, py + r_out * 1.18 - 4 * s),
                  outline=(255, 250, 236, 140), width=max(1, int(2 * s)))
    cv.alpha_composite(lay)


def draw_annotations(comp, cv, i, s):
    """焦点高亮 + 4 处克制战术标注（用完即收；下砸标签绝不在命中前剧透！）：
    1. 三米盒友伤互蹭（t=1353 豆包→Opus -50，t=1435 Opus→豆包 -100）+ 焦点聚光
    2. Opus 被砸倒喊遗言焦点聚光（t=1450..1454）
    3. 豆包挑飞 BOSS（t=1500..1505）→ 锁链从 BOSS 脚下穿过误锁豆包（t=1505..1507）
    4. 最后 0.83 秒绝杀下砸：扑下前仅画无字轨迹虚线（不剧透），t=1775 砸中瞬间才爆出 "-110 下砸命中！" + 59.17s 角标"""
    from PIL import Image, ImageDraw
    m, tl = comp.m, comp.tl
    fr = tl.frames[i]
    if fr["fz"] == "super":
        return
    gt = fr["gt"]
    W, H = cv.size

    # ---- 标注 1a：t=1352.4..1356.5 豆包误伤 Opus -50 + 焦点聚光 ----
    if 1352.4 <= gt <= 1356.5:
        a = _window_alpha(gt, 1352.4, 1356.5, 0.5)
        _spotlight(comp, cv, i, s, [0, 1], strength=0.30 * a, ring_col=(255, 118, 92))
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        s_db = m.at(1, gt)
        s_op = m.at(0, gt)
        p0 = comp.project(i, (s_db["x"], 0.0, s_db["z"] + 1.0), W, H)
        p1 = comp.project(i, (s_op["x"], 0.0, s_op["z"] + 1.0), W, H)
        _dashed_line(d, p0, p1, (255, 92, 78, 240), max(2, int(4.5 * s)), dash=12 * s, gap=7 * s)
        _arrow_head(d, p1, p0, (255, 92, 78, 255), 18 * s)
        _pill(d, (p0[0] + p1[0]) / 2.0, min(p0[1], p1[1]) - 68 * s, "友伤 -50", (176, 28, 30), (255, 244, 196), s, fs=24)
        cv.alpha_composite(comp.fade(lay, a))

    # ---- 标注 1b：t=1434.4..1439.5 Opus 误砸豆包 -100 + 焦点聚光 ----
    if 1434.4 <= gt <= 1439.5:
        a = _window_alpha(gt, 1434.4, 1439.5, 0.5)
        _spotlight(comp, cv, i, s, [0, 1], strength=0.32 * a, ring_col=(255, 108, 86))
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        s_op = m.at(0, gt)
        s_db = m.at(1, gt)
        p0 = comp.project(i, (s_op["x"], 0.0, s_op["z"] + 1.0), W, H)
        p1 = comp.project(i, (s_db["x"], 0.0, s_db["z"] + 1.0), W, H)
        _dashed_line(d, p0, p1, (255, 92, 78, 240), max(2, int(4.5 * s)), dash=12 * s, gap=7 * s)
        _arrow_head(d, p1, p0, (255, 92, 78, 255), 18 * s)
        _pill(d, (p0[0] + p1[0]) / 2.0, min(p0[1], p1[1]) - 72 * s, "友伤 -100", (176, 28, 30), (255, 244, 196), s, fs=25)
        cv.alpha_composite(comp.fade(lay, a))

    # ---- Opus 被砸倒喊遗言焦点聚光（t=1450.2..1454.6） ----
    if 1450.2 <= gt <= 1454.6:
        a = _window_alpha(gt, 1450.2, 1454.6, 0.45)
        _spotlight(comp, cv, i, s, [0], strength=0.34 * a, ring_col=(246, 174, 72))

    # ---- 标注 2：t=1499.6..1505.0 豆包挑飞 BOSS（向上虚线箭头） ----
    if 1499.6 <= gt <= 1505.0 and fr["fz"] != "g38_slow":
        a = _window_alpha(gt, 1499.6, 1505.0, 0.40)
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        s_bo = m.at(2, gt)
        p_bot = comp.project(i, (-0.42, 0.0, 2.85), W, H)
        p_top = comp.project(i, (s_bo["x"], 0.0, max(s_bo["z"] + 0.1, 3.6)), W, H)
        p_top = (p_top[0], max(226 * s, p_top[1]))
        _dashed_line(d, p_bot, p_top, (112, 236, 255, 240), max(2, int(4.5 * s)), dash=14 * s, gap=8 * s)
        _arrow_head(d, p_top, p_bot, (112, 236, 255, 255), 18 * s)
        py_p2 = max(238 * s, min(H - 140 * s, (p_bot[1] + p_top[1]) / 2.0))
        _pill(d, min(W - 150 * s, p_top[0] + 124 * s), py_p2, "豆包挑飞 BOSS ↑", (22, 86, 128), (240, 252, 255), s, fs=23, edge=(120, 236, 255))
        cv.alpha_composite(comp.fade(lay, a))

    # ---- 标注 3：t=1504.9..1507.4 锁链从 BOSS 脚下穿过误锁豆包 ----
    if 1504.9 <= gt <= 1507.4:
        a = _window_alpha(gt, 1504.9, 1507.4, 0.30)
        if fr["fz"] == "g38_slow":
            a = min(1.0, (fr["fk"] + 1) / 5.0) * (1.0 if fr["fk"] < fr["fn"] - 5 else max(0.0, (fr["fn"] - fr["fk"]) / 5.0))
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        s_he = m.at(3, gt)
        s_bo = m.at(2, gt)
        s_db = m.at(1, gt)
        p_src = comp.project(i, (s_he["x"] - 0.35, 0.0, 4.10), W, H)
        p_dst = comp.project(i, (s_db["x"] + 0.15, 0.0, 4.10), W, H)
        p_under = comp.project(i, (s_bo["x"], 0.0, 4.55), W, H)
        p_db = comp.project(i, (s_db["x"], 0.0, s_db["z"] + 0.85), W, H)

        _dashed_line(d, p_src, p_dst, (255, 212, 82, 140), max(4, int(9 * s)), dash=18 * s, gap=9 * s)
        _dashed_line(d, p_src, p_dst, (255, 246, 184, 255), max(2, int(4.5 * s)), dash=18 * s, gap=9 * s)
        _arrow_head(d, p_dst, p_src, (255, 232, 120, 255), 22 * s)

        _dashed_circle(d, p_under[0], p_under[1], 56 * s, (255, 220, 92, 245), max(2, int(4 * s)))
        py_u = max(238 * s, min(H - 140 * s, p_under[1] + 78 * s))
        _pill(d, max(160 * s, min(W - 160 * s, p_under[0])), py_u, "从 BOSS 脚下穿过！", (40, 32, 18), (255, 232, 118), s, fs=26, edge=(255, 216, 92))

        _dashed_circle(d, p_db[0], p_db[1], 62 * s, (255, 80, 74, 245), max(2, int(4.5 * s)))
        py_d = max(240 * s, min(H - 150 * s, p_db[1] - 24 * s))
        _pill(d, max(135 * s, min(W - 140 * s, p_db[0] - 145 * s)), py_d, "误锁豆包！", (176, 26, 30), (255, 248, 235), s, fs=27, edge=(255, 196, 120))
        cv.alpha_composite(comp.fade(lay, a))

    # ---- 标注 3b：t=1506.4..1528.8 BOSS 高空出画提示（顶部小箭头标 "BOSS 在上方"） ----
    if 1506.4 <= gt <= 1528.8:
        s_bo = m.at(2, gt)
        px_bo, py_feet = comp.project(i, (s_bo["x"], 0.0, s_bo["z"]), W, H)
        _, py_waist = comp.project(i, (s_bo["x"], 0.0, s_bo["z"] + 0.85), W, H)
        # 当 BOSS 腰部以上已经顶出安全区上方（或整个人都在 HUD 之上）时显示顶部小箭头
        off_u = max(0.0, min(1.0, (226 * s - py_waist) / (46 * s)))
        # 若脚已经掉回画面内较深处则渐隐
        if py_feet > 270 * s:
            off_u *= max(0.0, min(1.0, (315 * s - py_feet) / (45 * s)))
        a_ind = off_u * _window_alpha(gt, 1506.4, 1528.8, 0.45)
        if a_ind > 0.02:
            lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
            d = ImageDraw.Draw(lay)
            bob = 2.8 * s * math.sin(i * 0.24)
            cx_ind = max(165 * s, min(W - 165 * s, px_bo))
            # 当中央弹出“误伤/豆包出局”横幅（1512.5..1516.8）时，平滑让位到右上偏中，绝不重叠
            if 1512.4 <= gt <= 1516.8:
                u_s = min(_ease((gt - 1512.4) / 0.5), _ease((1516.8 - gt) / 0.6))
                cx_tgt = max(cx_ind, W * 0.5 + 455 * s)
                cx_ind = cx_ind * (1.0 - u_s) + cx_tgt * u_s
            # 避开正中 50% 总血差值签（x 居中 ±115px、y=147..183px），放在其正下方 y=224*s，带向上金红箭头
            y_tip = (194 + bob) * s
            y_base = (208 + bob) * s
            d.polygon([(cx_ind, y_tip), (cx_ind - 11 * s, y_base), (cx_ind + 11 * s, y_base)],
                      fill=(246, 200, 92, 250), outline=(92, 20, 42, 255))
            _pill(d, cx_ind, (228 + bob) * s, "BOSS 在上方", (66, 18, 42), (255, 240, 198), s, fs=21, edge=(246, 200, 92))
            cv.alpha_composite(comp.fade(lay, a_ind))

    # ---- 标注 4：最后下砸——命中前仅画无字金虚线（不剧透），t=1775 砸中瞬间才爆出 "-110 下砸命中！" ----
    if 1771.2 <= gt < 1775.0:
        a = _window_alpha(gt, 1771.2, 1775.2, 0.45)
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        s_he = m.at(3, gt)
        s_bo = m.at(2, gt)
        p0 = comp.project(i, (s_he["x"], 0.0, s_he["z"] + 0.50), W, H)
        p1 = comp.project(i, (s_bo["x"] + 0.15, 0.0, s_bo["z"] + 1.10), W, H)
        _dashed_line(d, p0, p1, (255, 216, 86, 110), max(3, int(7 * s)), dash=16 * s, gap=9 * s)
        _dashed_line(d, p0, p1, (255, 246, 186, 220), max(2, int(3.5 * s)), dash=16 * s, gap=9 * s)
        _arrow_head(d, p1, p0, (255, 224, 96, 235), 20 * s)
        cv.alpha_composite(comp.fade(lay, a))

    if 1775.0 <= gt <= 1782.0:
        a = _window_alpha(gt, 1775.0, 1782.0, 0.25)
        lay = Image.new("RGBA", cv.size, (0, 0, 0, 0))
        d = ImageDraw.Draw(lay)
        s_bo = m.at(2, gt)
        p_hit = comp.project(i, (s_bo["x"] + 0.1, 0.0, s_bo["z"] + 1.4), W, H)
        age_sl = max(0, i - (getattr(tl, "g38_slam_f", i) or i))
        sc_p = 1.0 + 0.35 * max(0.0, 1.0 - age_sl / 7.0)
        py_tag = max(230 * s, min(H - 180 * s, p_hit[1] - 58 * s))
        _pill(d, p_hit[0] + 64 * s, py_tag, "-110 下砸命中！", (184, 52, 16), (255, 248, 200), s, fs=27 * sc_p, edge=(255, 228, 108))
        # 59.17s 精确步号角标放在左上角（绝不挡底部字幕！）
        _pill(d, 176 * s, 214 * s, "第 1775 步 · 59.17 秒", (32, 22, 34), (255, 228, 132), s, fs=22, edge=(246, 200, 92))
        cv.alpha_composite(comp.fade(lay, a))
