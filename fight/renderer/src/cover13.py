# -*- coding: utf-8 -*-
r"""覆盖清单（12-01）：扫一批引擎回放，统计每种 状态 / 事件 / 技能（普通、大招、打中）/ 反应 出现在哪些局、第几步。
用来确认"所有技能、所有反应动作都在真实回放里出现过"，并给每一项挑一个验证用的回放 + 时刻。
python src\cover13.py 回放\批1\g*.txt 回放\批2\g*.txt ... [--json 输出.json] [--md 输出.md]
"""
import glob
import json
import os
import sys
from collections import defaultdict

SKN = ["blink", "wave", "counter", "rush", "chain", "mine"]
SKZ = ["瞬身", "气功波", "架势反击", "突进斩", "锁链", "地雷"]
STN = ["idle", "guard", "l1", "l2", "l3", "heavy", "upper", "airl", "airh", "slam", "land", "throw", "throwing", "thrown", "dash",
       "hit", "airhit", "down", "getup", "gstun", "break", "skill", "super", "locked", "pulled", "counter", "burst", "ko", "jumpsq"]
MVN = ["L1", "L2", "L3", "HEAVY", "UPPER", "AIRL", "AIRH", "SLAM", "THROW", "BLINK", "WAVE", "COUNTER", "RUSH", "CHAIN", "MINE",
       "XBLINK", "XWAVE", "XCOUNTER", "XRUSH", "XCHAIN", "XMINE"]
# 必须覆盖的项目（名字, 说明）
REQUIRED = (["st:" + s for s in STN] +
            ["skill:" + s for s in SKN] + ["super:" + s for s in SKN] +
            ["hit:" + m for m in MVN if m not in ("THROW",)] +
            ["ev:" + e for e in ("THROW", "WHIFF", "BREAK", "DOWN", "FORCEDOWN", "BLINK", "WAVE", "WAVEEND", "CLASH", "REFLECT", "BEAM",
                                 "CHAIN", "CATCH", "CHAINEND", "MINE", "BOOM", "ERUPT", "COUNTER", "BURST", "DASH", "JUMP", "JUMP2",
                                 "DROP", "LAND", "SLAMLAND", "KO", "STRIKE", "BLOCK", "TIME")] +
            ["catch:super", "boom:super", "counter:super", "block:skill"])


def scan(path):
    """返回 {项目: [(步, 座位)]}、局信息。"""
    out = defaultdict(list)
    info = dict(file=path, players=[], map="", mode=0, steps=0)
    n = 0
    lastst = {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith("S "):
                parts = line.split("|")
                t = int(parts[0].split()[1])
                info["steps"] = t
                for i in range(n):
                    v = parts[1 + i].split()
                    st = int(v[5])
                    if lastst.get(i) != st:
                        out["st:" + STN[st]].append((t, i))
                        if st == 0 and int(v[14]) == -2:
                            pass
                        lastst[i] = st
            elif line.startswith("E "):
                v = line.split()
                t, ty = int(v[1]), v[2]
                a = [int(q) for q in v[3:9]]
                out["ev:" + ty].append((t, a[0]))
                if ty == "SKILL":
                    out["skill:" + SKN[a[1]]].append((t, a[0]))
                elif ty == "SUPER":
                    out["super:" + SKN[a[1]]].append((t, a[0]))
                elif ty == "HIT":
                    out["hit:" + MVN[a[2]]].append((t, a[0]))
                elif ty == "BLOCK" and a[2] >= 9:
                    out["block:skill"].append((t, a[0]))
                elif ty == "BOOM" and a[1] == 1:
                    pass
                elif ty == "COUNTER":
                    pass
            elif line.startswith("PLAYERS"):
                n = int(line.split()[1])
            elif line.startswith("PLAYER "):
                v = line.split()
                info["players"].append(dict(seat=int(v[1]), name=v[2], skill=v[4] if len(v) > 4 else ""))
            elif line.startswith("MAPNAME"):
                info["map"] = line.split()[1]
            elif line.startswith("MODE "):
                info["mode"] = int(line.split()[1])
    # 大招锁链抓到人：CATCH 的施放者此刻在 super 状态；用 super:chain 之后 30 步内的 CATCH 近似
    for t, s in out.get("super:chain", []):
        for t2, s2 in out.get("ev:CATCH", []):
            if s2 == s and 0 <= t2 - t <= 40:
                out["catch:super"].append((t2, s))
    for t, s in out.get("super:mine", []):
        for t2, s2 in out.get("ev:ERUPT", []):
            if s2 == s and 0 <= t2 - t <= 60:
                out["boom:super"].append((t2, s))
                break
    for t, s in out.get("super:counter", []):
        for t2, s2 in out.get("ev:COUNTER", []):
            if s2 == s and 0 <= t2 - t <= 60:
                out["counter:super"].append((t2, s))
                break
    return out, info


def main():
    a = sys.argv[1:]
    files, js, md = [], None, None
    k = 0
    while k < len(a):
        if a[k] == "--json":
            js = a[k + 1]
            k += 2
        elif a[k] == "--md":
            md = a[k + 1]
            k += 2
        else:
            files += sorted(glob.glob(a[k]))
            k += 1
    agg = defaultdict(list)
    for p in files:
        o, info = scan(p)
        for key, lst in o.items():
            for t, s in lst:
                agg[key].append((p, t, s, info["mode"]))
    rows = []
    miss = []
    for key in REQUIRED:
        lst = agg.get(key, [])
        g1 = len({p for p, _, _, m in lst if m == 0})
        g4 = len({p for p, _, _, m in lst if m == 1})
        ex = ("%s @%d 座%d" % (os.path.relpath(lst[0][0], os.getcwd()), lst[0][1], lst[0][2])) if lst else "—"
        rows.append((key, len(lst), g1, g4, ex))
        if not lst:
            miss.append(key)
    print("局数 %d" % len(files))
    for r in rows:
        print("%-16s 次数 %5d  一对一局 %3d  四人局 %3d  例 %s" % r)
    print("缺：", miss)
    if js:
        json.dump({k: [(os.path.abspath(p), t, s, m) for p, t, s, m in v[:40]] for k, v in agg.items()}, open(js, "w", encoding="utf-8"),
                  ensure_ascii=False)
    if md:
        with open(md, "w", encoding="utf-8") as f:
            f.write("| 项目 | 次数 | 一对一局 | 四人局 | 例 |\n|---|---|---|---|---|\n")
            for r in rows:
                f.write("| %s | %d | %d | %d | %s |\n" % r)
            f.write("\n缺：%s\n" % (", ".join(miss) or "无"))


if __name__ == "__main__":
    main()
