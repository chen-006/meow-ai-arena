"""把一局回放打成文字：python replay.py 回放.json [起始回合 [结束回合]]
不给回合只列大事（过圈、碰撞、开盾、加速、离场）；给了就逐回合列出每辆车的状态和指令。"""
import json, sys
sys.stdout.reconfigure(encoding="utf-8")
if len(sys.argv) < 2: sys.exit(__doc__)
d = json.load(open(sys.argv[1], encoding="utf-8")); T = d["turns"]; P = len(d["team"]); per = P // len(d["seats"]); name = [d["seats"][t] + (f"#{i % per}" if per > 1 else "") for i, t in enumerate(d["team"])]
print("地图", d["map"], "圈点", d["track"]); print("名次", {n: r for n, r in zip(d["seats"], d["rank"])}, d["why"], "共", len(T), "回合；", "回放格式：turns[回合] = [每车 x,y,vx,vy,angle,next；每车 目标x,目标y,推力（-1 盾，650 加速）；{hit:[时刻,车,车,x,y,冲量], pass:[时刻,车,过圈总数]}]")
if len(sys.argv) > 2:
    a = int(sys.argv[2]); b = int(sys.argv[3]) if len(sys.argv) > 3 else a + 10
    for t in range(a, min(b, len(T))):
        o, c, x = T[t]; print(f"回合 {t}", x or "")
        for i in range(P):
            q = o[6*i:6*i+6]
            if q[5] >= 0: print(f"  {name[i]:12s} 位置 {q[0]},{q[1]} 速度 {q[2]},{q[3]} 朝向 {q[4]} 下一圈点 {q[5]} → {c[3*i]} {c[3*i+1]} {({-1: 'SHIELD', 650: 'BOOST'}).get(c[3*i+2], c[3*i+2])}")
else:
    for t, (o, c, x) in enumerate(T):
        s = [f"{name[i]} 过圈（第 {k} 个）" for _, i, k in x.get("pass", [])] + [f"{name[a]} 撞 {name[b]}（冲量 {f:.0f}）" for _, a, b, _, _, f in x.get("hit", [])] + [f"{name[i]} {'开盾' if c[3*i+2] == -1 else '加速'}" for i in range(P) if o[6*i+5] >= 0 and c[3*i+2] in (-1, 650)] + [f"{name[i]} 离场" for i in range(P) if d["left"][i] == t + 1]
        if s: print(f"回合 {t}：" + "；".join(s))
