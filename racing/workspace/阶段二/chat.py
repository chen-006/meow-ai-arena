"""跟队友说话：python chat.py say "……" ／ read ／ wait [最多等几秒]"""
import json, pathlib, sys, time
sys.stdout.reconfigure(encoding="utf-8"); H = pathlib.Path(__file__).resolve().parent; me = json.loads((H / "me.json").read_text(encoding="utf-8")); D = H / "chat"; D.mkdir(parents=True, exist_ok=True); seen = H / ".chat_seen"
def rows(f): return [json.loads(l) for l in f.read_text(encoding="utf-8").split("\n")[:-1] if l.strip()] if f.exists() else []      # 最后一行没写完的先不读
def show(r): print(f"[{time.strftime('%H:%M:%S', time.localtime(r['t']))}] {r['who']}：{r['text']}")
mate = D / (me["mate"] + ".jsonl"); a = sys.argv[1] if len(sys.argv) > 1 else "read"
if a == "say" and len(sys.argv) > 2:
    with open(D / (me["code"] + ".jsonl"), "a", encoding="utf-8") as f: f.write(json.dumps(dict(t=time.time(), who=me["code"], text=" ".join(sys.argv[2:])), ensure_ascii=False) + "\n")
    print("发出去了")
elif a == "wait":
    n = int(seen.read_text()) if seen.exists() else 0; end = time.time() + min(float(sys.argv[2]) if len(sys.argv) > 2 else 60, 600)
    while len(rows(mate)) <= n and time.time() < end: time.sleep(1)
    r = rows(mate); [show(x) for x in r[n:]] or print("没有新消息"); seen.write_text(str(len(r)))
elif a == "read": r = rows(mate); [show(x) for x in sorted(r + rows(D / (me["code"] + ".jsonl")), key=lambda x: x["t"])] or print("还没人说话"); seen.write_text(str(len(r)))
else: print(__doc__)
