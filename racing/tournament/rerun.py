"""照正式比赛的地图、种子、座次重打，也可以把某一家换成别的程序再打。

  python tournament/rerun.py 第一阶段 --limit 12         均匀抽 12 组重打，跟正式结果比
  python tournament/rerun.py 第一阶段 d_bear_lark        只打 Astra 对 Opus 那 40 局
  python tournament/rerun.py 队伍赛                      四队循环赛 600 局，加对中档陪练
  python tournament/rerun.py 决斗                        分账决斗，四队各 200 局
  python tournament/rerun.py 个人双车                    个人双车榜 2200 局
  python tournament/rerun.py 第一阶段 --只 mole --换 mole=analysis/experiments/计时起点/mole_只挪计时.cpp
                                                         把 MiniMax 换成“只挪一行”的版本，重打它参加的全部对局

结果和回放在 rerun/<时间>/。不写组名就是全部；对 UP 主历代版本的局没有程序，不能重打。
按时间搜索的程序每次算的多少不一样，重打是一份新的抽样，不会逐局相同。
"""
import argparse
import collections as co
import concurrent.futures as cf
import json
import os
import random
import subprocess
import sys
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
RACING = HERE.parent
sys.path[:0] = [str(RACING), str(RACING / "workspace/阶段一")]
import build_engine  # noqa: E402
from build import build  # noqa: E402

ROSTER = {p["code"]: p for p in json.loads((RACING / "results/选手.json").read_text(encoding="utf-8"))["players"]}
WHAT = {"第一阶段": ["stage1/对局.jsonl"], "队伍赛": ["stage2/对局.jsonl"], "个人双车": ["solo/对局.jsonl"],
        "决斗": [f"duels/{x}.jsonl" for x in ("bear_vs_toad", "lark_vs_mole", "crow_vs_kite", "boar_vs_hare")]}


def groups(what):
    """按组把正式结果收在一起：一组对局用同一个种子，连着打"""
    G = co.OrderedDict()
    for f in WHAT[what]:
        for line in (RACING / "results" / f).read_text(encoding="utf-8").splitlines():
            r = json.loads(line)
            tag = r.get("tag") or r.get("tag2") or (r["key"].rsplit("_", 1)[0] if "key" in r else Path(f).stem)
            G.setdefault(tag, []).append(r)
    return {t: sorted(R, key=lambda r: r["game"]) for t, R in G.items() if all(known(n) for n in R[0]["seats"])}


def known(n):
    return n in ("weak", "mid", "strong") or all(x in ROSTER for x in n.split("_"))


def program(n, what, swap):
    if n in swap:
        return str(build(swap[n], quiet=True))
    stage = "阶段一" if what == "第一阶段" else "阶段二"
    if n in ("weak", "mid", "strong"):
        return str(RACING / "workspace" / stage / "bots" / f"{n}.exe")
    f = {"第一阶段": "stage1.cpp", "队伍赛": "stage2_duo.cpp"}.get(what, "stage2_solo.cpp")
    return "+".join(str(build(swap.get(x) or RACING / "bots" / ROSTER[x]["dir"] / f, quiet=True)) for x in n.split("_"))


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace", line_buffering=True)
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter, usage=argparse.SUPPRESS)
    p.add_argument("what", choices=list(WHAT))
    p.add_argument("tag", nargs="*", help="组名，比如 d_bear_lark、f_000；不写就是全部")
    p.add_argument("--limit", type=int, help="从这些组里均匀抽几组")
    p.add_argument("--只", dest="only", help="只打某个代号参加的组")
    p.add_argument("--换", dest="swap", action="append", default=[], help="代号=程序.cpp，把这一家换掉")
    p.add_argument("--cores", help="一个程序固定占一个逻辑核，从这些核里分，如 0-15（比赛就是这样打的）。不写就不固定")
    p.add_argument("--programs", type=int, default=max(4, (os.cpu_count() or 4) // 2), help="同时最多跑几个程序，默认线程数的一半")
    a = p.parse_args()
    swap = {k: Path(v).resolve() for k, _, v in (x.partition("=") for x in a.swap)}
    G = groups(a.what)
    tags = a.tag or list(G)
    if a.only:
        tags = [t for t in tags if a.only in {x for n in G[t][0]["seats"] for x in n.split("_")}]
    if a.limit:
        tags = tags[::max(1, -(-len(tags) // a.limit))]
    bad = [t for t in tags if t not in G]
    if bad or not tags:
        raise SystemExit(f"没有这一组：{'、'.join(bad)}。有：{' '.join(list(G)[:40])}")
    build_engine.ensure()
    exe = {n: program(n, a.what, swap) for t in tags for n in G[t][0]["seats"]}
    out = RACING / "rerun" / time.strftime("%Y%m%d-%H%M%S")
    out.mkdir(parents=True)
    # 裁判只创建最后一级目录，先建好各组共用的父目录。
    (out / "回放").mkdir()
    lo, _, hi = (a.cores or "").partition("-")
    pool = list(range(int(lo), int(hi or lo) + 1)) if a.cores else list(range(a.programs))
    size, cv, t0 = len(pool), threading.Condition(), time.time()
    maps = {"duel": "对抗_比赛.txt", "ffa": "多人_比赛.txt", "team": "对抗_阶段二.txt"}

    def play(t):
        R = G[t]
        mode = R[0]["mode"]
        c = sum(exe[n].count("+") + 1 for n in R[0]["seats"])
        if c > size:
            raise SystemExit(f"{t} 一局要同时跑 {c} 个程序，--programs 或 --cores 给少了")
        k = c * max(1, min(2 if mode != "team" else 4, size // c))
        with cv:
            cv.wait_for(lambda: len(pool) >= k)
            mine = [pool.pop(0) for _ in range(k)]
        cmd = [str(RACING / "engine/arena.exe"), mode, *[f"{n}={exe[n]}" for n in order(t, R)], "--maps", str(HERE / "maps" / maps[mode]), "--games", str(len(R)), "--jobs", str(k // c),
               "--seed", str(R[0]["seed"]), "--out", str(out / f"{t}.jsonl"), "--replay", str(out / "回放" / t), "--quiet", *(["--mirror"] if mode == "ffa" else []),
               *(["--cores", ",".join(map(str, mine))] if a.cores else [])]
        try:
            r = subprocess.run(cmd, capture_output=True)
        finally:
            with cv:
                pool.extend(mine)
                cv.notify_all()
        if r.returncode:
            raise SystemExit("对战器出错：" + r.stdout.decode("utf-8", "replace")[-800:])
        saved = len(list((out / "回放" / t).glob("*.json")))
        if saved != len(R):
            raise SystemExit(f"{t} 只保存了 {saved}/{len(R)} 份回放，请检查目录权限和磁盘空间：{out}")
        new = sorted(map(json.loads, (out / f"{t}.jsonl").read_text(encoding="utf-8").splitlines()), key=lambda r: r["game"])
        same = sum(x["seats"] == y["seats"] and x["map"] == y["map"] for x, y in zip(new, R))
        S = [co.Counter(), co.Counter()]
        for s, rows in zip(S, (R, new)):
            for q in rows:
                for n, v in zip(q["seats"], q["score"]):
                    s[n] += v
        eq = sum(x["rank"] == y["rank"] and x["seats"] == y["seats"] for x, y in zip(new, R))
        print(f"{t}：{len(new)} 局，得分 " + "，".join(f"{n} {S[0][n]:g}→{S[1][n]:g}" for n in order(t, R)) + f"；名次跟正式一样 {eq} 局" + ("" if same == len(R) else f"；图或座次不同 {len(R) - same} 局") + f"（{time.time() - t0:.0f} 秒）")
        return len(new), eq, same

    with cf.ThreadPoolExecutor(size) as ex:
        X = list(ex.map(play, tags))
    n, eq, same = map(sum, zip(*X))
    print(f"\n{n} 局打完，图和座次跟正式一致 {same} 局，名次完全一样 {eq} 局（{100 * eq / n:.0f}%）。结果在 {out}")


def tables():
    """多人赛怎么分桌：跟比赛时 联赛.py 的排法一字不差，得出每桌的报名顺序"""
    names, cnt, rng, T = sorted(ROSTER) + ["mid"], co.Counter(), random.Random(20261229), {}
    while min(cnt[n] for n in names) < 72 or len({cnt[n] for n in names}) > 1:
        t = sorted(names, key=lambda n: (cnt[n], rng.random()))[:6]
        cnt.update({n: 12 for n in t})
        T[f"f_{len(T):03d}"] = t
    return T


def order(tag, R):
    """报名顺序。裁判按它排座次，顺序错了，同一局号就不是同一局"""
    if tag.startswith("f_"):
        return tables()[tag]
    if "_vs_" in tag:
        return tag.removeprefix("duet_").split("_vs_")
    return tag.removeprefix("d_").split("_")


if __name__ == "__main__":
    main()
