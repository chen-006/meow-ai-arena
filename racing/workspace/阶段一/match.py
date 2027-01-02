r"""本地对战：python match.py <命令> <程序…> [选项]。对局由 arena.exe 完成，跟正式比赛是同一个裁判。

程序的写法：
  weak / mid / strong   弱、中、强三档陪练
  template              起步程序
  路径.cpp              自动按正式比赛的命令编译，结果缓存在 build\
  路径.cpp@W=3@K=2      带编译宏编译（等于 -DW=3 -DK=2），方便调参数；正式比赛没有宏，默认值要写在源码里
  路径.exe              直接用
  名字=上面任意一种       给它起个名字，结果里就显示这个名字
同一个程序可以写很多次。

命令：
  check <程序>                    交卷前务必跑：跟 weak 打 1v1 四局、6 辆车的多人赛四局，报告犯规和用时。没有犯规就存一份到 checked\
  duel <甲> <乙> [--games 40]     1v1，同一张图换边各打一局
  ffa <程序…> [--fill mid] [-n 6] [--games 24]
                                  多人赛。不够 n 个用 --fill 补满；每张图座位轮换一整圈；默认一半对局用左右镜像的图
  lap <程序…> [--games 16]        场上只有自己一辆车，测跑完三圈要几回合。正式比赛没有这一项，只用来量单车速度
  play <程序…> [--seed 3]         打一局，存回放到 replays\。2 个程序是 1v1，更多是多人赛

选项：
  --games N     局数            --seed S     换一批图的抖动、起点和座次（同一个种子结果可以重现，除非程序按时间搜索）
  --jobs J      同时打几局，默认 1v1 三局、多人赛一局。每个程序占一个核，机器是大家共用的，请不要让同时跑的程序超过 6 个
  --replay      存回放到 replays\<命令>\，同时把各程序的 stderr 存到 replays\<命令>\stderr\
  --out 文件    每局一行 JSON 追加进去（座位、名次、得分、过圈数、冲线时刻、犯规），方便自己写脚本统计
  --maps 文件   换地图文件。一行一张图：名字 x0 y0 x1 y1 …，可以自己写图来练
"""
import argparse, json, pathlib, shutil, subprocess, sys, time
from build import H, build
sys.stdout.reconfigure(encoding="utf-8", errors="replace", line_buffering=True)
def exe(p):
    f = H / "bots" / (p + ".exe")
    if p in ("weak", "mid", "strong"): return f
    p, *defs = p.split("@"); q = H / "template.cpp" if p == "template" else pathlib.Path(p)
    if not q.exists(): raise SystemExit(f"找不到程序 {p}")
    return build(q, quiet=True, defs=defs) if q.suffix == ".cpp" else q.resolve()
def label(p): q = p.split("@"); return pathlib.Path(q[0]).stem + "".join("_" + x.replace("=", "") for x in q[1:])
def names(ps):
    out = []; used = {}
    for p in ps:
        n, _, v = p.partition("=") if "=" in p.split("@")[0] else (label(p), "", p); used[n] = used.get(n, 0) + 1; out.append((n if used[n] == 1 else f"{n}#{used[n]}") + "=" + str(exe(v)))
    return out
def arena(mode, progs, *opt): 
    r = subprocess.run([str(H / "arena.exe"), mode, *names(progs), *map(str, opt)])
    if r.returncode: raise SystemExit(r.returncode)
def fresh(d):
    if d.exists(): shutil.rmtree(d)
    d.mkdir(parents=True); return d
def ready():
    """开源版加的：仓库里不带编译好的裁判和陪练，没有就提示怎么生成"""
    if not (H / "arena.exe").exists() or not (H / "bots/weak.exe").exists(): raise SystemExit("还没有裁判和陪练：先到 racing 目录运行 python build_engine.py（要 Windows 和 g++，约半分钟），再回来跑这条命令")
def main():
    if len(sys.argv) < 2: print(__doc__); return
    ready()
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter, usage=argparse.SUPPRESS); p.add_argument("cmd", choices=["check", "duel", "ffa", "lap", "play"]); p.add_argument("progs", nargs="+"); p.add_argument("--games", type=int); p.add_argument("--seed", type=int, default=1); p.add_argument("--jobs", type=int); p.add_argument("-n", type=int); p.add_argument("--fill", default="mid"); p.add_argument("--replay", action="store_true"); p.add_argument("--maps"); p.add_argument("--out"); p.add_argument("--quiet", action="store_true", help="只看统计"); a = p.parse_args(); R = H / "replays" / a.cmd
    if a.cmd == "check":
        if len(a.progs) != 1: raise SystemExit("check 只要一个程序")
        src = pathlib.Path(a.progs[0]); d = fresh(R); o = d / "r.jsonl"; e, checked_source = build(src, return_source=True); you = f"you={e}"
        arena("duel", [you, "weak"], "--games", 4, "--seed", a.seed, "--maps", H / "maps/duel.txt", "--out", o, "--replay", d, "--stderr", d / "stderr"); arena("ffa", [you, "you2=" + str(e), "weak", "weak", "weak", "weak"], "--games", 4, "--seed", a.seed, "--maps", H / "maps/ffa.txt", "--out", o, "--replay", d / "ffa", "--stderr", d / "stderr")
        bad = [f for l in o.read_text(encoding="utf-8").splitlines() for r in [json.loads(l)] for n, f in zip(r["seats"], r["fault"]) if f and n.startswith("you")]
        if bad: raise SystemExit("\n检查没通过，有犯规：" + "；".join(sorted(set(bad))))
        if src.suffix == ".cpp": (H / "checked").mkdir(exist_ok=True); (H / "checked/player.cpp.tmp").write_bytes(checked_source.encode("utf-8")); (H / "checked/player.cpp.tmp").replace(H / "checked/player.cpp"); print(f"\n检查通过，没有犯规。这一版已存到 checked\\player.cpp（{time.strftime('%H:%M:%S')}）")
        return
    if a.cmd == "play": mode = "duel" if len(a.progs) == 2 else "ffa"; d = R / time.strftime("%H%M%S"); d.mkdir(parents=True, exist_ok=True); arena(mode, a.progs, "--games", 1, "--seed", a.seed, "--maps", a.maps or H / f"maps/{mode}.txt", "--replay", d, "--stderr", d / "stderr"); print("回放：", *[str(f.relative_to(H)) for f in d.glob("*.json")]); return
    if a.cmd == "lap":
        for q in a.progs: arena("lap", [q], "--games", a.games or 16, "--jobs", a.jobs or 4, "--seed", a.seed, "--maps", a.maps or H / "maps/duel.txt", "--quiet", *(["--out", a.out] if a.out else []), *(["--replay", fresh(R / label(q))] if a.replay else []))
        return
    mode = a.cmd; ps = list(a.progs)
    if mode == "ffa":
        n = a.n or max(6, len(ps))
        while len(ps) < n: ps.append(a.fill)
    opt = ["--games", a.games or (40 if mode == "duel" else 24), "--jobs", a.jobs or (3 if mode == "duel" else 1), "--seed", a.seed, "--maps", a.maps or H / f"maps/{mode}.txt"] + (["--mirror"] if mode == "ffa" else []) + (["--quiet"] if a.quiet else [])
    if a.out: opt += ["--out", a.out]
    if a.replay: d = fresh(R); opt += ["--replay", d, "--stderr", d / "stderr"]
    arena(mode, ps, *opt)
    if a.replay: print("回放在", R.relative_to(H))
main()
