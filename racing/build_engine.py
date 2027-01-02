"""第一次先跑这个：编译裁判和陪练。开源版不带编译好的程序。

  python build_engine.py            编译裁判 arena.exe、第一阶段和第二阶段的陪练（本机约半分钟）
  python build_engine.py --dll      另外编 engine/referee.dll（engine/tests/ 里的物理核对脚本要用）

需要 Windows、Python 3.9+ 和 g++。推荐 w64devkit（免安装，比赛用的是 GCC 16.2.0）：
https://github.com/skeeto/w64devkit/releases ，解压后把 w64devkit 文件夹放进仓库的 tools/ 就行，不用改环境变量。
"""
import concurrent.futures as cf
import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ENG, SP, S1, S2 = HERE / "engine", HERE / "engine/sparring", HERE / "workspace/阶段一", HERE / "workspace/阶段二"
BOT = ["-w", "-std=gnu++17", "-static", "-Wa,-muse-unaligned-vector-move", f"-I{ENG}"]          # 跟正式比赛的编译命令一样，没有优化开关；要优化写在源码里
JOBS = [      # 源码、产物、额外参数
    (ENG / "arena.cpp", S1 / "arena.exe", None),
    (SP / "drift.cpp", S1 / "bots/weak.exe", []),
    (SP / "search.cpp", S1 / "bots/mid.exe", ["-DMSB=6"]),
    (SP / "strong_single.cpp", S1 / "bots/strong.exe", []),
    (SP / "partner.cpp", S2 / "bots/partner.exe", []),
    (SP / "drift2.cpp", S2 / "bots/weak.exe", []),
    (SP / "pair.cpp", S2 / "bots/mid.exe", ["-DMSB=6"]),
    (SP / "strong_pair.cpp", S2 / "bots/strong.exe", []),
]
OUTPUTS = [out for _, out, _ in JOBS] + [S2 / "arena.exe", ENG / "arena.exe"]


def compiler():
    """找 g++：环境变量 CXX、PATH、仓库的 tools/w64devkit、C:/w64devkit。找到后放进 PATH，选手包里的 build.py 也就能用"""
    requested = os.environ.get("CXX")
    cxx = shutil.which(requested or "g++")
    if requested and not cxx:
        raise SystemExit(f"找不到 CXX 指定的编译器：{requested}")
    for guess in (HERE.parent / "tools/w64devkit/bin/g++.exe", Path("C:/w64devkit/bin/g++.exe")):
        if not cxx and guess.is_file():
            cxx = str(guess)
            os.environ["PATH"] = str(guess.parent) + os.pathsep + os.environ["PATH"]
    if not cxx:
        raise SystemExit("没找到 g++。Windows 推荐 w64devkit（免安装）：https://github.com/skeeto/w64devkit/releases ，"
                         "解压后把 w64devkit 文件夹放进仓库的 tools/ 再跑一次。")
    cxx = os.path.abspath(cxx)
    os.environ["CXX"] = cxx       # 同进程的 bot 构建及其子进程使用同一编译器
    return cxx


MANIFEST = """<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0"><application><windowsSettings>
<activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">UTF-8</activeCodePage>
</windowsSettings></application></assembly>
"""


def utf8_resource(cxx, d):
    """给 arena.exe 带一份清单，让它在任何语言的 Windows 上都按 UTF-8 收路径和名字。没有 windres 就不带，中文系统上照样能用"""
    windres = shutil.which("windres") or str(Path(shutil.which(cxx) or cxx).with_name("windres.exe"))
    (d / "a.manifest").write_text(MANIFEST, encoding="utf-8")
    (d / "a.rc").write_text('1 24 "a.manifest"\n', encoding="ascii")
    try:
        r = subprocess.run([windres, "a.rc", "a.o"], cwd=d, capture_output=True)
        return [str(d / "a.o")] if not r.returncode else []
    except OSError:
        return []


def compile_one(cxx, src, out, extra):
    out.parent.mkdir(parents=True, exist_ok=True)
    if extra is None:
        with tempfile.TemporaryDirectory() as d:
            r = subprocess.run([cxx, "-std=c++17", "-O2", "-static", str(src), *utf8_resource(cxx, Path(d)), "-o", str(out)], capture_output=True)
    else:
        r = subprocess.run([cxx, *BOT, *extra, str(src), "-o", str(out)], capture_output=True)
    if r.returncode:
        raise SystemExit(f"{src.name} 编译失败：\n" + r.stderr.decode("utf-8", "replace")[-3000:])


def build_all(quiet=False):
    if os.name != "nt":
        raise SystemExit("裁判 arena.cpp 用 Windows 的接口管进程和计时，只能在 Windows 上编译。看回放和重算榜单不受影响。")
    cxx = compiler()
    t = time.time()
    with cf.ThreadPoolExecutor(min(4, os.cpu_count() or 1)) as ex:
        list(ex.map(lambda j: compile_one(cxx, *j), JOBS))
    for d in (S2, ENG):
        shutil.copy2(S1 / "arena.exe", d / "arena.exe")
    if not quiet:
        print(f"编好了：裁判 arena.exe，第一阶段陪练 weak / mid / strong，第二阶段陪练 weak / mid / strong / partner，{time.time() - t:.0f} 秒")


def ensure():
    """缺哪样就全编一遍；都在就直接用"""
    compiler()
    if not all(p.exists() for p in OUTPUTS):
        print("第一次运行，先编译裁判和陪练……", flush=True)
        build_all()


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    if any(a in ("-h", "--help") for a in sys.argv[1:]):
        print(__doc__)
        sys.exit()
    build_all()
    if "--dll" in sys.argv:
        r = subprocess.run([compiler(), "-std=c++17", "-O2", "-shared", "-static", str(ENG / "referee.cpp"), "-o", str(ENG / "referee.dll")], capture_output=True)
        if r.returncode:
            raise SystemExit(r.stderr.decode("utf-8", "replace")[-3000:])
        print("编好了：engine/referee.dll")
