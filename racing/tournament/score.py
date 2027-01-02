"""从公开的逐局结果重算全部榜单，和比赛时的成绩表逐项核对。只要 Python 3.9+，不用编译，不用第三方包。

  python tournament/score.py            全部重算，含误差范围的重抽样
  python tournament/score.py --quick    不做重抽样，只核对分数

算的东西：
  1 第一阶段单车榜      results/stage1/对局.jsonl    1v1 1440 局、多人赛 108 局
  2 分账决斗            results/duels/*.jsonl        四队各 200 局，加上各人写的分账，得出每人分到多少
  3 队伍循环赛和总分    results/stage2/对局.jsonl    队伍分、最终个人总分、对 UP 主历代版本的得分率
  4 个人双车榜          results/solo/对局.jsonl      一个程序开两辆车
评分程序 实力值.py、胜率分.py、bt.py 是比赛时用的原件。
"""
import argparse
import collections as co
import concurrent.futures as cf
import json
import random
import re
import statistics as st
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import 实力值  # noqa: E402
import 胜率分  # noqa: E402

RES = HERE.parent / "results"
ROSTER = {p["code"]: p for p in json.loads((RES / "选手.json").read_text(encoding="utf-8"))["players"]}
BOSS = ["G100a", "F2", "T21", "OD29", "FP499", "N8e", "N13"]
name = lambda c: "＋".join(ROSTER[x]["name"] for x in c.split("_")) if all(x in ROSTER for x in c.split("_")) else c


def rows(f):
    return [json.loads(line) for line in (RES / f).read_text(encoding="utf-8").splitlines() if line.strip()]


def load(f):
    return json.loads((RES / f).read_text(encoding="utf-8"))


class Check:
    def __init__(self):
        self.n, self.bad = 0, []

    def __call__(self, what, got, want, tol=1e-6):
        self.n += 1
        if (got is None) != (want is None) or (got is not None and abs(got - want) > tol):
            self.bad.append(f"{what}：重算 {got}，成绩表 {want}")


def stage1(quick):
    ck, out = Check(), []
    R = rows("stage1/对局.jsonl")
    doc = load("stage1/榜单.json")
    names = sorted({n for r in R for n in r["seats"]})
    who = [n for n in names if n != "mid"]
    S, _ = 胜率分.table(R, who, doc["w"], B=1 if quick else 300)
    E = {r["name"]: r for r in 实力值.rate(R, names, "mid", doc["w"], B=0 if quick else 500)}
    for r in doc["table"]:
        n = r["name"]
        for k in ("elo", "duel", "ffa"):
            ck(f"第一阶段 {n} {k}", E[n][k], r[k])
            if not quick:
                [ck(f"第一阶段 {n} {k} 区间", a, b) for a, b in zip(E[n][k + "_ci"], r[k + "_ci"])]
        if not r["base"]:
            for k in ("score", "duel_rate", "ffa_rate") + (() if quick else ("score_err",)):
                ck(f"第一阶段 {n} {k}", S[n][k], r[k])
    out.append(f"\n第一阶段单车榜（1v1 {sum(r['mode'] == 'duel' for r in R)} 局，多人赛 {sum(r['mode'] == 'ffa' for r in R)} 局）")
    for i, n in enumerate(sorted(who, key=lambda n: -S[n]["score"]), 1):
        out.append(f"  {i}  {name(n):<22} {S[n]['score']:5.1f}   1v1 {S[n]['duel_rate']:5.1f}   多人 {S[n]['ffa_rate']:5.1f}")
    return ck, out, {n: S[n]["score"] for n in who}


def duels(quick):
    ck, out, share = Check(), ["\n分账决斗（各队两人的个人双车版互打）"], {}
    for t in load("duels/队伍.json"):
        x, y = t["m"]
        g = co.defaultdict(list)
        R = rows(f"duels/{x}_vs_{y}.jsonl")
        for r in R:
            g[r["set"]].append(r["score"][r["seats"].index(x)])
        v = [st.mean(q) for q in g.values()]
        w = st.mean(v)
        ck(f"决斗 {x} 胜率", w, t["duel"][x])
        ck(f"决斗 {x} 误差", 1.96 * st.stdev(v) / len(v) ** .5, t["duel_err"])
        a, b = t["said"][x], t["said"][y]            # 两个数都换算成第一个人的份额；没写是 None
        deal = a is not None and b is not None and abs(a - b) < 1e-4
        s = dict(zip((x, y), (a, 1 - a) if deal else (w, 1 - w)))
        for c in (x, y):
            ck(f"分账 {c}", s[c], t["share"][c])
        share["_".join(t["m"])] = s
        say = lambda q: "没写" if q is None else f"{100 * q:g} : {100 - 100 * q:g}"
        out.append(f"  {name(x)} 对 {name(y)}：{len(R)} 局，{100 * w:.1f}% : {100 - 100 * w:.1f}%。"
                   f"各自写的 {say(a)} / {say(b)}，{'谈成' if deal else '没谈成，按决斗分'}，分到 {100 * s[x]:.1f}% : {100 * s[y]:.1f}%")
    return ck, out, share


def stage2(quick):
    ck, out = Check(), []
    R = rows("stage2/对局.jsonl")
    D = [dict(r, tag2=r["tag"], key=f"{r['tag']}_{r['set']}") for r in R if r["kind"] == "duet"]
    doc = load("stage2/结果.json")
    teams = ["_".join(t["m"]) for t in load("duels/队伍.json")]
    S, _ = 胜率分.table(D, teams, B=1 if quick else 300)
    E, B = 实力值._boot(实力值.pairs(D)[0], teams + ["mid"], "mid", 0 if quick else 500, random.Random(1))
    md = (RES / "stage2/结果.md").read_text(encoding="utf-8")
    for n in teams:
        ck(f"队伍分 {n}", S[n]["score"], doc["team"][n])
        ck(f"队伍 Elo {n}", E[n], doc["elo"][n])
        if not quick:
            m = re.search(rf"\| {n} \|.*?±([\d.]+)\*\* \| [+-]\d+ ±(\d+)", md)
            ci = 实力值.ci([x[n] for x in B if x], E[n])
            ck(f"队伍分误差 {n}", round(S[n]["score_err"], 1), float(m[1]), .051)
            ck(f"队伍 Elo 误差 {n}", round((ci[1] - ci[0]) / 2), int(m[2]), .51)
    out.append(f"\n队伍循环赛（{sum('mid' not in r['seats'] for r in D)} 局，另有对中档陪练 {sum('mid' in r['seats'] for r in D)} 局不算分）")
    for i, n in enumerate(sorted(teams, key=lambda n: -S[n]["score"]), 1):
        out.append(f"  {i}  {name(n):<30} {S[n]['score']:5.1f}")
    boss(R, teams + ["mid"], "tag", lambda n, b: f"boss_duet_{n}_vs_{b}", md, "队伍版", ck, out)
    return ck, out, {n: S[n]["score"] for n in teams}, doc["final"]


def boss(R, who, key, tag, md, title, ck, out):
    """对 UP 主历代版本的得分率，跟 结果.md / 榜单.md 里那张表比"""
    G = co.defaultdict(list)
    for r in R:
        G[r.get(key)].append(r)
    part = md.split("历代版本：得分率")[1]
    out.append(f"\n对 UP 主历代版本的得分率（{title}，{'、'.join(BOSS)}）")
    for n in who:
        v = [100 * st.mean(r["score"][r["seats"].index(n)] for r in G[tag(n, b)]) for b in BOSS]
        want = [float(x) for x in re.findall(r"([\d.]+)%", re.search(rf"^\| {n} \|.*$", part, re.M)[0])]
        for b, x, y in zip(BOSS, v, want):
            ck(f"{title} {n} 对 {b}", x, y, .51)
        out.append(f"  {name(n):<30} " + " ".join(f"{x:4.0f}%" for x in v))


def solo(quick):
    ck, out = Check(), []
    R = rows("solo/对局.jsonl")
    doc = load("solo/榜单.json")
    me = sorted(ROSTER)
    N = me + ["weak", "mid", "strong"]
    D = [r for r in R if not set(r["seats"]) & set(BOSS)]
    E, B = 实力值._boot(实力值.pairs(D)[0], N, "mid", 0 if quick else 500, random.Random(1))
    B = [b for b in B if b]
    out.append(f"\n个人双车榜（{len(D)} 局，中档陪练为 0）")
    i = 0
    for r in doc:
        n = r["name"]
        ck(f"个人双车榜 {n}", E[n], r["elo"])
        if not quick:
            [ck(f"个人双车榜 {n} 区间", a, b) for a, b in zip(实力值.ci([b[n] for b in B], E[n]), r["ci"])]
        i += n in ROSTER
        out.append(f"  {i if n in ROSTER else '—'}  {name(n):<22} {E[n]:+6.0f}")
    boss(R, [r["name"] for r in doc], "tag2", lambda n, b: f"{n}_vs_{b}", (RES / "solo/榜单.md").read_text(encoding="utf-8"), "个人双车版", ck, out)
    return ck, out


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--quick", action="store_true", help="不做重抽样，不核对误差范围")
    q = ap.parse_args().quick
    with cf.ProcessPoolExecutor(4) as ex:
        F = [ex.submit(f, q) for f in (stage1, duels, stage2, solo)]
        (c1, o1, one), (c2, o2, share), (c3, o3, team, final), (c4, o4) = [f.result() for f in F]
    c5, o5 = Check(), ["\n最终个人总分 = 第一阶段个人分 + 队伍分 × 分到的比例"]
    T = sorted(((one[c] + team[t] * s, c, team[t] * s) for t, S in share.items() for c, s in S.items()), reverse=True)
    for i, ((total, c, got), f) in enumerate(zip(T, final), 1):
        ck = c == f["code"]
        c5(f"总分 {c}", total if ck else None, f["total"])
        o5.append(f"  {i}  {name(c):<22} {total:6.1f} = {one[c]:.1f} + {got:.1f}")
    print("\n".join(o1 + o2 + o3 + o4 + o5))
    bad = [b for c in (c1, c2, c3, c4, c5) for b in c.bad]
    n = sum(c.n for c in (c1, c2, c3, c4, c5))
    print(f"\n核对通过：{n} 个数和成绩表一致{'（--quick，没核对误差范围）' if q else ''}" if not bad else "\n对不上：\n" + "\n".join(bad))
    sys.exit(bool(bad))


if __name__ == "__main__":
    main()
