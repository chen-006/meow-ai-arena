"""分账：写"我拿百分之几"。截止前只有你自己看得到，队友看不到，你也看不到队友的。
python split.py            看自己现在写的
python split.py 60         写成"我拿 60%"，等于"队友拿 40%"
python split.py clear      清掉，等于没写
两个人写的数加起来正好 100 才算谈成。例：说好你六队友四，你写 60，队友写 40，就算谈成；两人都写 60 不算。"""
import http.client, json, os, sys
sys.stdout.reconfigure(encoding="utf-8")
def ask(**k):
    try:
        c = http.client.HTTPConnection("127.0.0.1", int(os.environ["A22_PORT"]), timeout=10); c.request("POST", "/", json.dumps(dict(seat=os.environ["A22_SEAT"], **k))); return json.loads(c.getresponse().read())
    except (KeyError, OSError, ValueError): sys.exit("连不上主办方的分账记录。请直接在选手的命令行环境里运行；还不行就在 notes.md 里记一笔")
a = sys.argv[1:]
if len(a) > 1 or a and a[0] in ("-h", "--help"): sys.exit(__doc__)
if not a: r = ask(do="get")
elif a == ["clear"]: r = ask(do="clear")
else:
    try: x = float(a[0].rstrip("%"))
    except ValueError: sys.exit(__doc__)
    r = ask(do="set", me=x)
print(r["text"])
