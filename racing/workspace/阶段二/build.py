"""按正式比赛的命令编译：python build.py player.cpp。会先把 #include "race.hpp" 并进来再数字数，超过 100000 个字符直接报错。"""
import hashlib, os, pathlib, re, shutil, subprocess, sys
H = pathlib.Path(__file__).resolve().parent; LIMIT = 100000; FLAGS = ["-std=gnu++17", "-static", "-Wa,-muse-unaligned-vector-move"]
def merge(p):
    """把引号写法的头文件并成一个文件，正式比赛也这么做"""
    done = set()
    def one(f):
        out = []
        for l in f.read_text(encoding="utf-8-sig").splitlines():
            m = re.match(r'\s*#\s*include\s*"([^"]+)"', l)
            if not m: out.append(l); continue
            g = f.parent / m[1] if (f.parent / m[1]).exists() else H / m[1]; g = g.resolve()
            if not g.exists(): raise SystemExit(f"{f.name}：找不到头文件 {m[1]}")
            if g not in done: done.add(g); out.append("\n".join(x for x in one(g).splitlines() if x.strip() != "#pragma once"))
        return "\n".join(out) + "\n"
    return one(pathlib.Path(p).resolve())
def lines(text):
    """有效代码行：去掉注释和空白，不算太短的行、预处理、读输入这类谁写都一样的行"""
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.S); out = (re.sub(r"\s+", "", l.split("//")[0]) for l in text.splitlines())
    return [l for l in out if len(l) >= 12 and not re.match(r"#|using|(std::)?cin>>|(std::)?ios|if\(scanf|scanf|for\(int&v:", l)]
def size(text): return len(text.encode("utf-16-le")) // 2
def build(src, exe=None, quiet=False, defs=(), *, return_source=False):
    """返回 exe 路径。defs 是编译宏，如 ["W=3"]，正式比赛没有宏。不指定 exe 时按源码、参数和编译器缓存。return_source=True 时同时返回实际编译的完整源码。"""
    text = merge(src); n = size(text)
    if n > LIMIT: raise SystemExit(f"{src}：{n} 个字符，超过上限 {LIMIT}")
    requested = os.environ.get("CXX")
    found = shutil.which(requested or "g++")
    if not found and not requested:
        # 独立运行选手包时，先前 build_engine.py 子进程的环境不会保留。
        guesses = ([H.parents[2] / "tools/w64devkit/bin/g++.exe"] if H.parent.name == "workspace" and H.parent.parent.name == "racing" else []) + [pathlib.Path("C:/w64devkit/bin/g++.exe")]
        found = next((str(p) for p in guesses if p.is_file()), None)
    if not found: raise SystemExit(f"找不到编译器 {requested or 'g++'}")
    cxx = os.path.abspath(found); info = os.stat(cxx)
    # 编译器、源码和编译参数共同决定缓存；更换工具链后不重用旧程序。
    key = repr((cxx, info.st_size, info.st_mtime_ns, FLAGS, tuple(defs), text))
    B = H / "build"; B.mkdir(exist_ok=True); k = f"{pathlib.Path(src).stem}-{hashlib.sha1(key.encode()).hexdigest()[:12]}"; e = pathlib.Path(exe) if exe else B / (k + ".exe")
    if not exe and e.exists(): return (e, text) if return_source else e
    c = B / (k + ".cpp"); c.write_bytes(text.encode("utf-8")); r = subprocess.run([cxx, *FLAGS, *["-D" + d for d in defs], str(c), "-o", str(e)], capture_output=True)
    if r.returncode: raise SystemExit(f"{src}：编译失败\n" + r.stderr.decode("utf-8", "replace")[:6000])
    if not quiet: print(f"{src}：编译成功，{n} 个字符（上限 {LIMIT}）→ {e}")
    return (e, text) if return_source else e
if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    for f in sys.argv[1:] or ["player.cpp"]: build(f, pathlib.Path(f).with_suffix(".exe"))
