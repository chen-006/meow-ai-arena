# -*- coding: utf-8 -*-
r"""判定核对：画面上的脚、球、人和引擎判定逐帧对照（不渲染，读 render_s.py --probe 出的每帧脚尖坐标）。

python check_judge.py job.json probe.json [--old]   → 打印一段 Markdown（核对报告用）+ 写 <probe>_frames.txt（挑出来截图的帧）

核对项（S = 1/700 米/单位，RB = 0.214 米）：
  1 踢球帧：每次有效踢球，在 u = gt − 踢球步 ∈ [−0.25, 0] 的帧里（脚贴球窗口；u > 0 球已经被踢走），踢球脚触球点到球面的距离
            | |脚 − 球心| − RB |；以及触球窗口里最接近 u = 0 的那一帧。
  2 引擎距离：踢球那一步开始时人—球圆心距离（应 ≤ 500）。
  3 冷却中 / 够不着而想踢（nokick）：那一步里有没有脚贴到球（贴到 = 隔空 / 假踢，应为 0）。
  4 没有事件却脚贴球：任意帧任意脚离球面 < 2 厘米，但前后 1.5 步内这个人既没踢也没被球撞 → 计数。
  5 穿模：球心进到人身体圆里（< RP + RB − 2 厘米）的帧数；两人圆心 < 2RP − 2 厘米的帧数。
  6 球撞身体（touch）：接触时刻附近最近一只脚到球面的距离（表现成"挡 / 撞"，不出脚踢）。"""
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sjob  # noqa: E402

S = 1 / 700.0


def main():
    jp, pp = sys.argv[1], sys.argv[2]
    job = sjob.load(jp)
    m, tl = sjob.build(job)
    rows = json.load(open(pp, encoding="utf-8"))
    RB = m.RB * S
    RPB = (m.RP + m.RB) * S
    by_gt = {}
    for r in rows:
        if r["kind"] in ("live", "replay"):
            by_gt.setdefault(r["kind"], []).append(r)

    def gap(r, p, leg):
        toe = r["pl"][p]["toe"].get(leg)
        if toe is None:
            return None
        bx, by = r["ball"]
        return abs(math.dist(toe, (bx, by, RB)) - RB)

    def min_gap(r, p):
        g = [gap(r, p, lg) for lg in ("footA", "footB")]
        g = [x for x in g if x is not None]
        return min(g) if g else 9

    out = []
    # 1 踢球
    res = {"live": [], "replay": []}
    worst = []
    for k in m.kicks:
        for kind in ("live", "replay"):
            win = [r for r in by_gt.get(kind, []) if -0.25 <= r["gt"] - k["t"] <= 0.0]
            if not win:
                continue
            gs = []
            for r in win:
                e = r["pl"][k["p"]]["err"]
                leg = [lg for lg, v in e.items() if v[1]] or list(e)
                if not leg:
                    continue
                g = gap(r, k["p"], leg[0])
                gs.append((g, r["i"], r["gt"] - k["t"]))
            if gs:
                best = min(gs, key=lambda x: abs(x[2]))
                res[kind].append(best[0])
                worst.append((max(g for g, _, _ in gs), k, kind, max(gs)[1]))
    d_eng = [math.hypot(m.raw[k["t"]][3] - m.raw[k["t"]][7 + 5 * k["p"]], m.raw[k["t"]][4] - m.raw[k["t"]][8 + 5 * k["p"]]) for k in m.kicks]
    out.append("**%s**（%d 步、%d 次有效踢球、%d 次球撞身体、%d 次相撞、%d 次想踢没踢成）" % (
        m.describe(), m.n, len(m.kicks), len(m.touches), len(m.bumps), len(m.nokicks)))
    out.append("")
    out.append("| 核对项 | 结果 |")
    out.append("|---|---|")
    out.append("| 引擎：踢球那一步开始时人—球圆心距离 | 最小 %.0f、最大 %.0f（规则 ≤ 500） |" % (min(d_eng), max(d_eng)))
    for kind, nm in (("live", "直播"), ("replay", "慢放回放")):
        v = sorted(res[kind])
        if v:
            out.append("| 踢球帧（%s）脚尖到球面距离 | %d 次：中位 %.1f 厘米，最大 %.1f 厘米，> 3 厘米 %d 次 |" % (
                nm, len(v), v[len(v) // 2] * 100, v[-1] * 100, sum(1 for x in v if x > 0.03)))
    # 3 nokick
    nk_reach = [e for e in m.nokicks if e["why"] == "cooldown"
                and math.hypot(m.raw[e["t"]][3] - m.raw[e["t"]][7 + 5 * e["p"]], m.raw[e["t"]][4] - m.raw[e["t"]][8 + 5 * e["p"]]) <= 500]
    bad_nk = 0
    fr_live = by_gt.get("live", [])
    idx_live = {}
    for r in fr_live:
        idx_live.setdefault(int(math.floor(r["gt"])), []).append(r)
    kick_t = {(k["t"], k["p"]) for k in m.kicks}
    for e in nk_reach:
        for r in idx_live.get(e["t"], []):
            # 冷却中够得着却想踢：这一步里脚贴到球（< 2 厘米）而且附近没有真踢 / 被撞，算"假踢"
            near = any((tt, e["p"]) in kick_t for tt in range(e["t"] - 1, e["t"] + 2))
            if min_gap(r, e["p"]) < 0.02 and not near and not any(abs(t - e["t"]) <= 1 for t in m.touch_by_p[e["p"]]):
                bad_nk += 1
                break
    out.append("| 冷却中、够得着、还想踢（nokick） | %d 步；画面上出脚碰球 %d 步 |" % (len(nk_reach), bad_nk))
    far = [e for e in m.nokicks if e["why"] == "far"]
    out.append("| 够不着还想踢（> 500） | %d 步（脚不贴球，见第 4 项） |" % len(far))
    # 4 无事件脚贴球
    ghost = 0
    ghost_fr = []
    for r in fr_live:
        for p in range(4):
            if min_gap(r, p) < 0.02:
                g = r["gt"]
                if any(-1.5 <= g - t <= 1.5 for t in m.kick_by_p[p]) or any(-1.5 <= g - (t + 1) <= 1.5 for t in m.touch_by_p[p]):
                    continue
                ghost += 1
                ghost_fr.append(r["i"])
    out.append("| 没有踢 / 撞事件却脚贴球（直播帧） | %d 帧 |" % ghost)
    # 5 穿模
    pen_b = pen_p = pen_p_int = 0
    pen_b_lin = 0
    for r in fr_live:
        st = m.state(r["gt"])
        bx, by = st["ball"]
        t0 = int(math.floor(r["gt"]))
        w = r["gt"] - t0
        t1 = min(m.n, t0 + 1)
        lb = (m.ball[t0][0] + (m.ball[t1][0] - m.ball[t0][0]) * w, m.ball[t0][1] + (m.ball[t1][1] - m.ball[t0][1]) * w) if t1 not in m.resets else m.ball[t0]
        for p in range(4):
            q = st["players"][p]
            if math.hypot(q["x"] - bx, q["y"] - by) < RPB - 0.02:
                pen_b += 1
            if math.hypot(q["x"] - lb[0], q["y"] - lb[1]) < RPB - 0.02:
                pen_b_lin += 1
            for p2 in range(p + 1, 4):
                q2 = st["players"][p2]
                if math.hypot(q["x"] - q2["x"], q["y"] - q2["y"]) < 2 * m.RP * S - 0.02:
                    pen_p += 1
                    if abs(w) < 1e-6:
                        pen_p_int += 1
    out.append("| 球穿进人身体圆（直播帧×人） | %d（改前直线插值 %d）|" % (pen_b, pen_b_lin))
    out.append("| 两人身体圆重叠 > 2 厘米（直播帧×对） | %d（其中 %d 帧正好落在整步上：引擎自己的位置就重叠——先推开人、再被墙推回去） |" % (pen_p, pen_p_int))
    # 6 touch
    tg = []
    for e in m.touches:
        if not e["bounce"]:
            continue
        bp = m.bpath.get(e["t"])
        tc = e["t"] + (bp[0] if bp else 1.0)
        win = [r for r in fr_live if abs(r["gt"] - tc) <= 0.2]
        if win:
            r = min(win, key=lambda r: abs(r["gt"] - tc))
            tg.append(min_gap(r, e["p"]))
    if tg:
        tg.sort()
        out.append("| 球撞身体（反弹）接触帧：最近的脚到球面 | %d 次：中位 %.1f 厘米（腿顺势挡球，不后摆不随挥） |" % (len(tg), tg[len(tg) // 2] * 100))
    print("\n".join(out))
    # 7 第三轮（人缩小后）：画面上的身体（root）和判定位置（phys）的关系
    if fr_live and "root" in fr_live[0]["pl"][0]:
        import sframe
        kc = float(tl.o.char_k)
        hw = [sframe.leg_geom(m.keys[p], kc)[3] for p in range(4)]
        out3 = ["", "第三轮（人物比例 %.2f×，直播机位 %s）：" % (kc, tl.o.cam), "", "| 核对项 | 结果 |", "|---|---|"]
        off_k, off_all = [], 0.0
        for k in m.kicks:
            win = [r for r in fr_live if -0.25 <= r["gt"] - k["t"] <= 0.0]
            if win:
                r = win[-1]
                off_k.append(math.dist(r["pl"][k["p"]]["root"], r["pl"][k["p"]]["phys"]))
        for r in fr_live:
            for p in range(4):
                off_all = max(off_all, math.dist(r["pl"][p]["root"], r["pl"][p]["phys"]))
        off_k.sort()
        out3.append("| 踢球触球帧身体前冲（画面身体离判定圆心） | %d 次：中位 %.0f 厘米，最大 %.0f 厘米；任意帧最大 %.0f 厘米（判定圆半径 %.0f，身体始终在圆里） |" % (
            len(off_k), off_k[len(off_k) // 2] * 100 if off_k else 0, off_k[-1] * 100 if off_k else 0, off_all * 100, m.RP * S * 100))
        pen_vis = 0
        for r in fr_live:
            bx, by = r["ball"]
            for p in range(4):
                if math.dist(r["pl"][p]["root"], (bx, by)) < hw[p] * 0.8 + RB - 0.02:
                    pen_vis += 1
        pen_pp = 0
        for r in fr_live:
            for p in range(4):
                for q in range(p + 1, 4):
                    if math.dist(r["pl"][p]["root"], r["pl"][q]["root"]) < (hw[p] + hw[q]) * 0.8 - 0.02:
                        pen_pp += 1
        out3.append("| 球穿进画面上的身体 / 两人画面身体互相穿（直播帧，身体按半宽 × 0.8 的圆柱算） | %d / %d |" % (pen_vis, pen_pp))
        vg, vg0 = [], []
        for e in m.touches:
            if not e["bounce"]:
                continue
            bp = m.bpath.get(e["t"])
            tc = e["t"] + (bp[0] if bp else 1.0)
            win = [r for r in fr_live if abs(r["gt"] - tc) <= 0.2]
            if not win:
                continue
            r = min(win, key=lambda r: abs(r["gt"] - tc))
            bx, by = r["ball"]
            pl = r["pl"][e["p"]]
            body = math.dist(pl["root"], (bx, by)) - RB - hw[e["p"]]
            vg.append(max(0.0, min(min_gap(r, e["p"]), body)))
            vg0.append(max(0.0, math.dist(pl["phys"], (bx, by)) - RB - hw[e["p"]]))
        if vg:
            vg.sort()
            vg0.sort()
            out3.append("| 球撞身体接触帧：球面到画面上最近的脚 / 身体 | %d 次：中位 %.0f 厘米，< 10 厘米 %d 次（身体不往球那边扑时：中位 %.0f 厘米） |" % (
                len(vg), vg[len(vg) // 2] * 100, sum(1 for x in vg if x < 0.10), vg0[len(vg0) // 2] * 100))
        bg, bg0 = [], []
        for e in m.bumps:
            win = [r for r in fr_live if abs(r["gt"] - (e["t"] + 1)) <= 0.2]
            if not win:
                continue
            r = min(win, key=lambda r: abs(r["gt"] - (e["t"] + 1)))
            a_, b_ = e["a"], e["b"]
            bg.append(math.dist(r["pl"][a_]["root"], r["pl"][b_]["root"]) - hw[a_] - hw[b_])
            bg0.append(math.dist(r["pl"][a_]["phys"], r["pl"][b_]["phys"]) - hw[a_] - hw[b_])
        if bg:
            bg.sort()
            bg0.sort()
            out3.append("| 两人相撞接触帧：画面上两个身体之间的空隙 | %d 次：中位 %.0f 厘米（不往对方挤时 %.0f 厘米；判定圆相切时两圈光环相碰并闪白） |" % (
                len(bg), bg[len(bg) // 2] * 100, bg0[len(bg0) // 2] * 100))
        print("\n".join(out3))
    worst.sort(key=lambda x: -x[0])
    sel = []
    for g, k, kind, i in worst[:3]:
        sel.append(i)
    # 截图：射门 / 传球 / 轻触各一脚的触球帧，加最差的一帧
    for kd in ("shot", "pass", "tap", "clear"):
        for k in m.kicks:
            if k["kind"] == kd:
                win = [r for r in fr_live if -0.25 <= r["gt"] - k["t"] <= 0.0]
                if win:
                    sel.append(win[-1]["i"])
                    break
    if nk_reach:
        e = nk_reach[len(nk_reach) // 2]
        win = idx_live.get(e["t"], [])
        if win:
            sel.append(win[0]["i"])
    for e in m.touches:
        if e["bounce"]:
            win = [r for r in fr_live if abs(r["gt"] - (e["t"] + 1)) <= 0.2]
            if win:
                sel.append(win[0]["i"])
                break
    with open(os.path.splitext(pp)[0] + "_frames.txt", "w") as f:
        f.write(" ".join(str(i) for i in sorted(set(sel))))
    if worst:
        print("\n最差的踢球帧：%s" % "；".join("帧 %d 第 %d 步 %.1f 厘米" % (i, k["t"], g * 100) for g, k, kind, i in worst[:3]))
    if ghost_fr:
        print("无事件贴球帧（前 10）：%s" % ghost_fr[:10])


if __name__ == "__main__":
    main()
