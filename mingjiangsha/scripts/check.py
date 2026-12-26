"""从四局原始记录重算结果，和 results.json 逐项核对。
用法：python scripts/check.py（几秒钟；加 --write 重写 results.json）"""
import collections, gzip, json, pathlib, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent


def summarize(path):
    rows = [json.loads(l) for l in gzip.open(path, "rt", encoding="utf-8") if l.strip()]
    assert [r["seq"] for r in rows] == list(range(1, len(rows) + 1)), "事件编号不连续"
    by = collections.defaultdict(list)
    for r in rows:
        by[r["type"]].append(r["data"])
    end, start = by["game_over"][0], by["game_start"][0]
    name = {p["seat"]: p["display_name"] for p in start["players"]}
    general = {c["seat"]: c["general"] for c in by["choice"] if c.get("general")}
    seats = {}
    for s in sorted(name):
        seats[str(s)] = {
            "选手": name[s], "武将": general.get(s),
            "开局身份": next(p["role"] for p in start["players"] if p["seat"] == s),
            "终局身份": end["final_roles"][str(s)],
            "获胜": s in end["winner_seats"], "存活": s in end["survivors"],
            "造成伤害": sum(d["amount"] for d in by["damage"] if d["source_seat"] == s),
            "受到伤害": sum(d["amount"] for d in by["damage"] if d["target_seat"] == s),
            "击杀": sum(d["killer_seat"] == s for d in by["death"]),
            "公聊": sum(c["from_seat"] == s for c in by["chat_public"]),
            "私信": sum(c["from_seat"] == s for c in by["chat_private"]),
            "心声": sum(t["seat"] == s for t in by["thought"]),
        }
    return {"模式": start["mode"], "种子": start["seed"], "轮数": end["round"], "事件数": len(rows),
            "胜方": end["faction_cn"], "总伤害": sum(d["amount"] for d in by["damage"]), "席位": seats}


got = {d.name: summarize(d / "replay.jsonl.gz") for d in sorted((ROOT / "games").iterdir())}
f = ROOT / "results.json"
if "--write" in sys.argv:
    f.write_text(json.dumps(got, ensure_ascii=False, indent=1) + "\n", encoding="utf-8", newline="\n")
want = json.loads(f.read_text(encoding="utf-8"))
for g, x in got.items():
    print(g, "一致" if x == want[g] else "不一致", f"{x['轮数']} 轮，{x['胜方']}胜，总伤害 {x['总伤害']}，事件 {x['事件数']}")
sys.exit(got != want)
