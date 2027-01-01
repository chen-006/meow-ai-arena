r"""本地对战：python match.py <命令> <程序…> [选项]。对局由 arena.exe 完成，跟正式比赛是同一个裁判。

一方的写法：
  a.cpp+b.cpp           队伍版：两个程序各开一辆，前一个开 0 号车
  solo.cpp              个人版：一个程序开两辆车
  weak / mid / strong   弱、中、强三档陪练（都是一个程序开两辆车）
  template / solo       起步程序（队伍版两份 / 个人版）
  mate                  队友最近一次通过检查的队伍版（mate/checked.cpp），TA 还没有就用 partner 代替。例：duo/player.cpp+mate
  partner               固定的陪练队友：按队伍版格式开一辆车，水平跟弱档差不多。例：duo/player.cpp+partner
  名字=上面任意一种       给它起个名字
.cpp 会自动按正式比赛的命令编译。写成 a.cpp@W=3@K=2 就带编译宏（正式比赛没有宏）。两种版本可以互相打。

命令：
  check <队伍版>                  交卷前务必跑：你的程序和 partner 搭一队，打 weak 四局，报告犯规和用时，不受队友程序影响。
                                  没有犯规就存一份到 duo/checked.cpp，队友在 mate/ 里看得到
  check --mine <个人版>           个人版打 weak 四局。没有犯规就存到 checked/my_solo.cpp，队友看不到
                                  两种检查都会顺带显示：跟队友 mate/ 里相同的代码占百分之几
  duel <甲方> <乙方> [--games 40]  打一批，同一张图换边各打一局
  play <甲方> <乙方> [--seed 3]    打一局，存回放到 replays\

选项：
  --games N     局数            --seed S     换一批图的抖动、起点和内外侧
  --jobs J      同时打几局。默认按每局的程序数来定，同时跑的程序不超过 6 个。机器是大家共用的，请不要超过这个数
  --replay      存回放到 replays\<命令>\，同时把各程序的 stderr 存到 replays\<命令>\stderr\
  --out 文件    每局一行 JSON 追加进去（座位、名次、得分、过圈数、冲线时刻、犯规），方便自己写脚本统计
  --maps 文件   换地图文件。一行一张图：名字 x0 y0 x1 y1 …
"""
import argparse, json, pathlib, shutil, subprocess, sys, time
from build import H, build, lines, merge
sys.stdout.reconfigure(encoding="utf-8", errors="replace", line_buffering=True); ME = json.loads((H / "me.json").read_text(encoding="utf-8")) if (H / "me.json").exists() else dict(code="me", mate="mate", car=0); DUO = H / "duo"; MATE = H / "mate"
def exe(p):
    p, *defs = p.split("@")
    if p in ("weak", "mid", "strong"): return [H / "bots" / (p + ".exe")]
    if p == "template": return [build(H / "template.cpp", quiet=True)] * 2
    if p == "solo": return [build(H / "template_solo.cpp", quiet=True)]
    if p == "partner": return [H / "bots/partner.exe"]
    q = MATE / "checked.cpp" if p == "mate" else pathlib.Path(p)
    if p == "mate" and not q.exists(): print("（队友还没有通过检查的程序，先用 partner 代替）"); return [H / "bots/partner.exe"]
    if not q.exists(): raise SystemExit(f"找不到程序 {p}")
    return [build(q, quiet=True, defs=defs) if q.suffix == ".cpp" else q.resolve()]
def label(p): q = p.split("@"); return pathlib.Path(q[0]).stem + "".join("_" + x.replace("=", "") for x in q[1:])
def names(ps):
    out = []
    for p in ps: n, _, v = p.partition("=") if "=" in p.split("@")[0] else ("+".join(label(x) for x in p.split("+")), "", p); out.append(n + "=" + "+".join(str(e) for x in v.split("+") for e in exe(x)))
    return out
def arena(progs, *opt):
    r = subprocess.run([str(H / "arena.exe"), "team", *names(progs), *map(str, opt)])
    if r.returncode: raise SystemExit(r.returncode)
def fresh(d):
    if d.exists(): shutil.rmtree(d)
    d.mkdir(parents=True); return d
def same(src):
    """跟队友 mate/ 里相同的有效代码占多少。自己第一阶段就有的、选手包里就有的不算"""
    def L(f):
        try: return lines(merge(f))
        except (SystemExit, OSError, UnicodeError): return []
    own = {l for f in (H / "template.cpp", H / "template_solo.cpp", H / "race.hpp", H / "my_stage1.cpp") if f.exists() for l in L(f)}; his = {l for f in MATE.rglob("*") if f.suffix in (".cpp", ".hpp", ".h", ".cc") for l in lines(f.read_text(encoding="utf-8-sig", errors="replace"))} if MATE.exists() else set(); me = [l for l in L(src) if l not in own]
    print(f"跟队友 mate/ 里相同的代码占 {100 * sum(l in his for l in me) / max(1, len(me)):.0f}%。同样的代码谁先写就算谁的，规则见 RULES.md 第 1 节")
def unread():
    try: seen = int((H / ".chat_seen").read_text())
    except (OSError, ValueError): seen = 0
    f = H / "chat" / (ME["mate"] + ".jsonl"); n = (f.read_bytes().count(b"\n") if f.exists() else 0) - seen
    if n > 0: print(f"[聊天] 队友有 {n} 条新消息，用 python chat.py read 看")
def ready():
    """开源版加的：仓库里不带编译好的裁判和陪练，没有就提示怎么生成"""
    if not (H / "arena.exe").exists() or not (H / "bots/weak.exe").exists(): raise SystemExit("还没有裁判和陪练：先到 racing 目录运行 python build_engine.py（要 Windows 和 g++，约半分钟），再回来跑这条命令")
def main():
    if len(sys.argv) < 2: print(__doc__); return
    ready()
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter, usage=argparse.SUPPRESS); p.add_argument("cmd", choices=["check", "duel", "play"]); p.add_argument("progs", nargs="+"); p.add_argument("--mine", action="store_true"); p.add_argument("--games", type=int, default=40); p.add_argument("--seed", type=int, default=1); p.add_argument("--jobs", type=int); p.add_argument("--replay", action="store_true"); p.add_argument("--maps"); p.add_argument("--out"); p.add_argument("--quiet", action="store_true", help="只看统计"); a = p.parse_args(); R = H / "replays" / a.cmd; maps = ["--maps", a.maps or H / "maps/duel.txt", "--seed", a.seed]
    if a.cmd == "check":
        if len(a.progs) != 1: raise SystemExit("check 只要一个程序")
        src = pathlib.Path(a.progs[0]); d = fresh(R); e = str(build(src)); us = e if a.mine else e + "+partner" if ME["car"] == 0 else "partner+" + e
        arena(["us=" + us, "weak"], "--games", 4, *maps, "--out", d / "r.jsonl", "--replay", d, "--stderr", d / "stderr")
        bad = [f for l in (d / "r.jsonl").read_text(encoding="utf-8").splitlines() for r in [json.loads(l)] for n, f in zip(r["seats"], r["fault"]) if f and n == "us"]
        if bad: raise SystemExit("\n检查没通过，有犯规：" + "；".join(sorted(set(bad))))
        if src.suffix == ".cpp":
            S = H / "checked" if a.mine else DUO; S.mkdir(parents=True, exist_ok=True); n = "my_solo" if a.mine else "checked"; own = any('#include "' in l and "race.hpp" not in l for l in src.read_text(encoding="utf-8-sig").splitlines()); (S / (n + ".tmp~")).write_text(merge(src) if own else src.read_text(encoding="utf-8-sig"), encoding="utf-8"); (S / (n + ".tmp~")).replace(S / (n + ".cpp")); print(f"\n检查通过，没有犯规。已存到 {S.relative_to(H).as_posix()}/{n}.cpp（{time.strftime('%H:%M:%S')}）")
        same(src); return
    if len(a.progs) != 2: raise SystemExit("要写甲乙两方")
    if a.cmd == "play": d = R / time.strftime("%H%M%S"); d.mkdir(parents=True, exist_ok=True); arena(a.progs, "--games", 1, *maps, "--replay", d, "--stderr", d / "stderr"); print("回放：", *[str(f.relative_to(H)) for f in d.glob("*.json")]); return
    per = sum(2 if x.split("=")[-1] == "template" else 1 for p in a.progs for x in p.split("+")); opt = ["--games", a.games, "--jobs", a.jobs or max(1, 6 // per), *maps] + (["--quiet"] if a.quiet else [])
    if a.out: opt += ["--out", a.out]
    if a.replay: d = fresh(R); opt += ["--replay", d, "--stderr", d / "stderr"]
    arena(a.progs, *opt)
    if a.replay: print("回放在", R.relative_to(H))
try: main()
finally: unread()
