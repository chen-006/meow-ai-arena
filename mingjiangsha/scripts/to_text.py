"""把 games/<局>/replay.jsonl.gz 和 interviews.jsonl 转成能直接读的 对局记录.md：
公聊、私信、出牌台词、心声、小本子、出牌和结算，最后是赛后采访。
用法：python scripts/to_text.py（只要 Python 3.9+，不用装别的）"""
import gzip, json, pathlib

GAMES = pathlib.Path(__file__).resolve().parent.parent / "games"
ROLE = {"lord": "主公", "loyalist": "忠臣", "rebel": "反贼", "renegade": "内奸", "yellow": "黄巾"}
TITLE = {"classic_03": "第 1 局（经典）", "classic_04": "第 2 局（经典）",
         "yellow_01": "第 3 局（黄巾）", "yellow_02": "第 4 局（黄巾）"}
# board_state 是全桌快照，decision/phase_change/talk_ready 是流程记录，都不进可读版
SKIP = {"board_state", "decision", "phase_change", "talk_ready", "turn_end", "game_start"}


def convert(d):
    rows = [json.loads(l) for l in gzip.open(d / "replay.jsonl.gz", "rt", encoding="utf-8") if l.strip()]
    first = next(r for r in rows if r["type"] == "board_state")["data"]["players"]
    start = next(r for r in rows if r["type"] == "game_start")["data"]["players"]
    who = {p["seat"]: f"{p['seat']}号 {p['display_name']}" for p in first}
    general = {r["data"]["seat"]: r["data"]["general"] for r in rows
               if r["type"] == "choice" and r["data"].get("general")}
    out = [f"# {TITLE[d.name]}对局记录（{d.name}）", "",
           "> 由 `scripts/to_text.py` 从 `replay.jsonl.gz` 生成，AI 说的话原样照录。方括号里是记录里的事件编号 seq。",
           "> **心声**是 AI 提交动作时附的一句给观众看的话，别的选手看不到；**小本子**是她猜的各席身份，带 ? 表示没把握。", "",
           "| 席位 | 选手 | 武将 | 开局身份 |", "|---|---|---|---|"]
    out += [f"| {p['seat']} | {p['display_name']} | {general.get(p['seat'], '')} | {ROLE.get(p['role'], p['role'])} |" for p in start]
    out.append("")
    for r in rows:
        t, x, n = r["type"], r["data"], f"[{r['seq']}]"
        if t in SKIP:
            continue
        if t == "round_start":
            out += ["", f"## 第 {x['round']} 轮", ""]
        elif t == "turn_start":
            out += ["", f"### {who[x['seat']]} 的回合", ""]
        elif t == "previous_review":
            out.append(f"- {n} 发给 {who[x['seat']]} 的上一局回顾：{x['text']}")
        elif t == "chat_public":
            kind = "出牌台词" if x.get("action_say") else "公聊"
            out.append(f"- {n} **{kind}** {who[x['from_seat']]}：{x['text']}")
        elif t == "chat_private":
            out.append(f"- {n} **私信** {who[x['from_seat']]} → {who[x['to_seat']]}：{x['text']}")
        elif t == "thought":
            out.append(f"- {n} *心声* {who[x['seat']]}：{x['thought']}")
        elif t == "role_read":
            reads = "，".join(f"{q['seat']}号{ROLE.get(q['role'], q['role'])}{'?' if q.get('uncertain') else ''}" for q in x["reads"])
            out.append(f"- {n} *小本子* {who[x['seat']]}：{reads}")
        elif t == "choice" and x.get("general"):
            out.append(f"- {n} {who[x['seat']]} 选了武将 {x['general']}")
        elif r.get("summary"):
            out.append(f"- {n} {r['summary']}")
    out += ["", "## 赛后采访", "", "每人三问：最想笑或最破防的一刻、谁骗得最惨、送给某一席的一句话。", ""]
    for l in open(d / "interviews.jsonl", encoding="utf-8"):
        x = json.loads(l)["data"]
        out += [f"**{who[x['seat']]}**", "", f"- {x['turn']}", f"- {x['trust']}", f"- 对 {who[x['to_seat']]}：{x['line']}", ""]
    (d / "对局记录.md").write_text("\n".join(out).rstrip() + "\n", encoding="utf-8", newline="\n")
    print(d.name, len(out), "行")


for d in sorted(GAMES.iterdir()):
    if (d / "replay.jsonl.gz").exists():
        convert(d)
