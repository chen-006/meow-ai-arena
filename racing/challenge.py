r"""拿你的程序跟 8 家 AI 的参赛程序对打，一条命令。第一次运行会自动编译裁判和对手。

  python challenge.py 我的.cpp                  单车 1v1：8 家每家 8 局，共 64 局
  python challenge.py                           不给程序，就拿起步程序 template.cpp 演示一遍
  python challenge.py 我的.cpp --full           每家 40 局，跟正式比赛一样多，名次更准
  python challenge.py 我的.cpp --vs opus astra  只打这几家
  python challenge.py 我的.cpp --ffa            6 车多人赛：你和 5 家同场，8 桌 48 局
  python challenge.py 我的双车.cpp --pair       双车：你一个程序开两辆车，打 8 家的个人双车版

程序怎么写：单车看 workspace/阶段一/RULES.md，从 template.cpp 改起；双车看 workspace/阶段二/RULES.md，从 template_solo.cpp 改起。
不想自己写，就把 workspace/阶段一/ 整个文件夹和 prompts/阶段一_开赛.txt 交给你的 AI，它拿到的就是比赛时选手拿到的东西。

用的是比赛那几张图和同一个裁判。每局回放都存在结果目录里，用浏览器打开 workspace/阶段一/viewer.html，把 .json 拖进去看。
需要 Windows、Python 3.9+ 和 g++（推荐 w64devkit，解压放进仓库的 tools/ 就行）。
"""
import argparse
import collections as co
import itertools as it
import json
import math
import os
import random
import subprocess
import sys
import time
import unicodedata
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE / "workspace/阶段一")]
import build_engine  # noqa: E402

ROSTER = json.loads((HERE / "results/选手.json").read_text(encoding="utf-8"))["players"]
SHORT = {"astra": "bear", "gpt": "bear", "opus": "lark", "sonnet": "crow", "gemini": "boar", "neon": "boar", "kimi": "kite", "deepseek": "hare", "minimax": "mole", "doubao": "toad", "豆包": "toad"}
NAME = {p["code"]: p["name"] for p in ROSTER} | {"you": "你"}
MODES = {      # 裁判模式、地图、对手用哪个程序、成绩表、成绩表里的实力值字段、默认局数、--full 局数
    "1v1": ("duel", "对抗_比赛.txt", "stage1.cpp", "stage1/榜单.json", "duel", 8, 40),
    "多人赛": ("ffa", "多人_比赛.txt", "stage1.cpp", "stage1/榜单.json", "ffa", 6, 36),
    "双车": ("team", "对抗_阶段二.txt", "stage2_solo.cpp", "solo/榜单.json", "elo", 8, 40),
}


def pad(s, n):
    return s + " " * max(0, n - sum(2 if unicodedata.east_asian_width(c) in "WF" else 1 for c in s))


def rating(field, table):
    doc = json.loads((HERE / "results" / table).read_text(encoding="utf-8"))
    return {r["name"]: r[field] for r in (doc["table"] if isinstance(doc, dict) else doc)}


def fit(games):
    """对手的实力值固定用正式榜上的，只解你一个人的（差 400 分 = 10 比 1；每个对手加一局虚拟平局，全胜全负也有解）"""
    def slope(x):
        return sum(s + .5 - (n + 1) / (1 + 10 ** ((r - x) / 400)) for r, n, s in games)
    lo, hi = -4000., 4000.
    for _ in range(80):
        mid = (lo + hi) / 2
        lo, hi = (mid, hi) if slope(mid) > 0 else (lo, mid)
    return (lo + hi) / 2


def compile_all(mine, codes, src):
    from build import build
    exe = {c: build(HERE / "bots" / next(p["dir"] for p in ROSTER if p["code"] == c) / src, quiet=True) for c in codes}
    exe["you"] = mine if mine.suffix.lower() == ".exe" else build(mine, quiet=True)
    return exe


def arena(mode, seats, exe, maps, games, jobs, seed, out, tag, *extra):
    f = out / f"{tag}.jsonl"
    r = subprocess.run([str(HERE / "engine/arena.exe"), mode, *[f"{s}={exe[s]}" for s in seats], "--maps", str(HERE / "tournament/maps" / maps), "--games", str(games), "--jobs", str(jobs),
                        "--seed", str(seed), "--out", str(f), "--replay", str(out / "回放" / tag), "--stderr", str(out / "stderr" / tag), "--quiet", *extra], capture_output=True)
    if r.returncode or not f.exists():
        raise SystemExit("对战器出错：\n" + r.stdout.decode("utf-8", "replace")[-1500:])
    saved = len(list((out / "回放" / tag).glob("*.json")))
    if saved != games:
        raise SystemExit(f"{tag} 只保存了 {saved}/{games} 份回放，请检查目录权限和磁盘空间：{out}")
    return [json.loads(line) for line in f.read_text(encoding="utf-8").splitlines()]


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace", line_buffering=True)
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter, usage=argparse.SUPPRESS)
    ap.add_argument("bot", nargs="?", help="你的 .cpp（或编译好的 .exe）")
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--ffa", action="store_true", help="6 车多人赛")
    g.add_argument("--pair", action="store_true", help="双车，一个程序开两辆")
    ap.add_argument("--vs", nargs="+", metavar="谁", help="只打这几家：" + " ".join(k for k in SHORT if k.isascii()))
    ap.add_argument("--games", type=int, help="1v1、双车是每家几局；多人赛是每桌几局")
    ap.add_argument("--full", action="store_true", help="局数跟正式比赛一样多")
    ap.add_argument("--jobs", type=int, help="同时打几局。默认按 CPU 线程数定；太多会让按时间搜索的程序变弱，测不准")
    ap.add_argument("--seed", type=int, default=1, help="换一批图的抖动和起点")
    a = ap.parse_args()
    kind = "多人赛" if a.ffa else "双车" if a.pair else "1v1"
    mode, maps, src, table, field, few, many = MODES[kind]
    mine = Path(a.bot).resolve() if a.bot else HERE / ("workspace/阶段二/template_solo.cpp" if a.pair else "workspace/阶段一/template.cpp")
    if not mine.is_file():
        raise SystemExit(f"找不到你的程序：{mine}")
    codes = [p["code"] for p in ROSTER]
    if a.vs:
        bad = [v for v in a.vs if SHORT.get(v.lower(), v) not in codes]
        if bad:
            raise SystemExit(f"不认识 {'、'.join(bad)}，可以写：{' '.join(k for k in SHORT if k.isascii())}")
        codes = list(dict.fromkeys(SHORT.get(v.lower(), v) for v in a.vs))
        if a.ffa and len(codes) != 5:
            raise SystemExit("多人赛一桌 6 辆车，--vs 要正好写 5 家")
    games = a.games or (many if a.full else few)
    games += -games % (6 if a.ffa else 2)                 # 1v1 换边各一局；多人赛座位轮一整圈
    build_engine.ensure()
    print(f"你的程序：{mine}\n编译对手……")
    exe = compile_all(mine, codes, src)
    cpu = os.cpu_count() or 4
    jobs = a.jobs or max(1, cpu // (8 if a.ffa else 4))
    out = HERE / "challenge-runs" / time.strftime("%Y%m%d-%H%M%S")
    out.mkdir(parents=True)
    # 裁判只创建最后一级目录，先建好各组共用的父目录。
    (out / "回放").mkdir()
    (out / "stderr").mkdir()
    if a.ffa:
        T = list(it.combinations(codes, 5))
        if len(T) > 1:                                    # 8 桌，每家正好上场 5 次
            T = [[codes[(i + k) % 8] for k in (0, 1, 2, 4, 5)] for i in range(8)]
        plan = [(f"第{i}桌", ["you", *t]) for i, t in enumerate(T, 1)]
    else:
        plan = [(f"对{NAME[c]}", ["you", c]) for c in codes]
    print(f"{kind}，{len(plan)} 组，每组 {games} 局，同时打 {jobs} 局\n")
    R, t0 = [], time.time()
    for i, (tag, seats) in enumerate(plan):
        r = arena(mode, seats, exe, maps, games, jobs, a.seed * 1000 + i, out, tag.replace(" ", "_"), *(["--mirror"] if a.ffa else []))
        R += r
        me = [q["rank"][q["seats"].index("you")] for q in r]
        print(f"  {pad(tag, 26)} " + (f"平均第 {sum(me) / len(me):.1f} 名，第一 {sum(x == 1 for x in me)}/{len(me)}" if a.ffa else f"{sum(q['score'][q['seats'].index('you')] == 1 for q in r)} 胜 {sum(q['score'][q['seats'].index('you')] == .5 for q in r)} 平 {sum(q['score'][q['seats'].index('you')] == 0 for q in r)} 负") + f"　{time.time() - t0:.0f} 秒")
    report(kind, R, codes, rating(field, table), mine, out)


def report(kind, R, codes, elo, mine, out):
    S = co.defaultdict(list)
    for r in R:
        m = r["seats"].index("you")
        for k, s in enumerate(r["seats"]):
            if k != m:
                S[s].append(1. if r["rank"][m] < r["rank"][k] else .5 if r["rank"][m] == r["rank"][k] else 0.)
    x = fit([(elo[c], len(S[c]), sum(S[c])) for c in codes])
    board = sorted([(elo[p["code"]], p["name"]) for p in ROSTER] + [(x, "你")], reverse=True)
    place = [n for _, n in board].index("你") + 1
    whole = len(codes) == len(ROSTER)                     # 打满 8 家才排名次，只打几家算不准
    faults = co.Counter(r["fault"][r["seats"].index("you")] for r in R if r["fault"][r["seats"].index("you")])
    word = "排在对方前面" if kind == "多人赛" else "胜率"
    L = [f"# 挑战成绩（{kind}）", "", f"程序：`{mine.name}`，共 {len(R)} 局。", "",
         f"**平均{word} {100 * sum(sum(S[c]) / len(S[c]) for c in codes) / len(codes):.0f}%{f'，实力值 {x:+.0f}，放进 8 家里排第 {place}' if whole else ''}。**", "",
         f"| 对手 | 正式榜实力值 | {word} | 次数 |", "|---|--:|--:|--:|"]
    L += [f"| {NAME[c]} | {elo[c]:+.0f} | {100 * sum(S[c]) / len(S[c]):.0f}% | {len(S[c])} |" for c in sorted(codes, key=lambda c: -elo[c])]
    L += ["", "实力值是 Elo 尺，中档陪练为 0，差 400 分约 10 比 1。" + ("对手固定用正式榜上的分，只算你的。局数少时会上下浮动，想准一点加 `--full`。" if whole else "只打了几家，不排名次。")]
    if faults:
        L += ["", "**你有犯规**（犯规当场判负）：" + "；".join(f"{k} {v} 局" for k, v in faults.items())]
    (out / "成绩.md").write_text("\n".join(L) + "\n", encoding="utf-8")
    if whole:
        print("\n" + "  ".join(f"{'→' if n == '你' else ''}{i} {n} {e:+.0f}" for i, (e, n) in enumerate(board, 1)))
    print(f"\n平均{word} {100 * sum(sum(S[c]) / len(S[c]) for c in codes) / len(codes):.0f}%" + (f"，实力值 {x:+.0f}，放进 8 家里排第 {place}。" if whole else "。打满 8 家（不写 --vs）才排名次。"))
    if faults:
        print("你有犯规（犯规当场判负）：" + "；".join(f"{k} {v} 局" for k, v in faults.items()))
    print(f"成绩和回放在 {out}\n看回放：浏览器打开 {HERE / 'workspace/阶段一/viewer.html'}，把 回放 里的 .json 拖进去")


if __name__ == "__main__":
    main()
