# -*- coding: utf-8 -*-
"""按事件挑 12 个关键帧（联系表用）：python picks.py → 打印 "帧号,帧号,..." 和 "标签,标签,..."（读 FIGHT_REPLAY / FIGHT_ROSTER）。"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)


def picks(m, tl, k=12):
    P = []
    E = m.events

    def add(f, lab):
        if f is not None and 0 <= f < tl.n and all(abs(f - q) > 8 for q, _ in P):
            P.append((int(f), lab))
    add(12, "开场")
    # 第八轮：v2 的出场亮相、Boss 登场、台词气泡、误伤
    if getattr(tl, "layout", "duel") in ("row", "boss") and getattr(tl, "intro_shots", None):
        sh_ = tl.intro_shots[min(len(tl.intro_shots) - 1, 2)]
        add(sh_[1] + 8, "出场亮相")
    if getattr(tl, "boss_intro", None):
        add(tl.boss_intro[0] + 30, "Boss 登场")
    TRIG = {"OPEN": "开场白", "SUPER": "大招台词", "LAST": "遗言", "KO": "击倒台词", "COUNTER": "反击台词"}
    for d in [d for d in getattr(m, "says", []) if d.get("f", -1) >= 0 and d["trig"] in TRIG][:3]:
        add(d["f"] + 14, "%s %s" % (m.fighters[d["who"]]["name"], TRIG[d["trig"]]))
    ffs = [e for e in E if e["type"] == "hit" and e.get("f", -1) >= 0 and m.same_team(e.get("att"), e.get("vic"))]
    if ffs:
        add(ffs[len(ffs) // 2]["f"] + 3, "误伤")
    sk = {"blink": "瞬身", "wave": "气功波", "counter": "架势反击", "rush": "突进斩", "chain": "锁链", "mine": "地雷"}
    for e in [e for e in E if e["type"] == "skill"][:2]:
        add(e["f"] + 8, sk.get(e["skill"], "技能"))
    for e in tl.supers:
        add(e["cut0"] + 18, "%s 大招切立绘" % m.fighters[e["who"]]["name"])
        f = e["fire"] + 6
        for o in tl.supers:              # 第七轮：别人的大招切入紧跟着来时，这一格别落进别人的切立绘里（第六轮 Terra #630 那格切的是千问）
            if o is not e and e["fire"] <= o["cut0"] <= f:
                f = max(e["fire"], o["cut0"] - 2)
        add(f, "%s 大招" % m.fighters[e["who"]]["name"])
    if getattr(tl, "final_ko", None) is not None:
        add(tl.ko_f + 16, "K.O.")
        add(tl.win_f + 40, "获胜" if len(m.fighters) == 2 else ("胜队" if m.team_mode() else "名次"))
    for e in tl.mid_kos:
        add(e["f"] + 10, "%s 出局" % m.fighters[e["who"]]["name"])
    sh = getattr(m, "shrink", (600, 0))[0]
    if m.n > sh + 30 and not any(a <= sh + 40 < b for (a, b) in getattr(tl, "cuts", [])):
        add(tl.frame_of(sh + 40), "结界收缩")
    kinds = {"heavy": "重击", "launcher": "挑飞", "smash": "下砸", "kick": "踢", "throw": "投", "light": "轻攻击"}
    for kd in ("launcher", "heavy", "smash", "kick", "throw", "light"):
        for e in [e for e in E if e["type"] in ("hit", "throw") and e.get("kind") == kd][:1]:
            if len(P) < k:
                add(e["f"] + 1, kinds[kd])
    hits = [e for e in E if e["type"] == "hit"]
    j = 0
    while len(P) < k and j < len(hits):
        add(hits[j * 7 % len(hits)]["f"] + 1, "命中")
        j += 1
    P = P[:k]                # 第八轮：先按优先级留 k 个再按时间排（原来先排后截，最后的获胜 / 名次格会被挤掉）
    P.sort()
    return P


if __name__ == "__main__":
    import source
    import timeline as TL
    m = source.load()
    tl = TL.Timeline(m)
    P = picks(m, tl)
    print(",".join(str(f) for f, _ in P))
    print(",".join("%s #%d" % (l, f) for f, l in P))
