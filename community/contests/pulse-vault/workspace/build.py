"""Build the starter or one C++20 entry with the installed local compiler."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?", default=HERE / "starter_bot.cpp")
    parser.add_argument("--output", type=Path, default=HERE / ("bot.exe" if os.name == "nt" else "bot"))
    parser.add_argument("--compiler", default=os.environ.get("CXX", "g++"))
    args = parser.parse_args()
    compiler = shutil.which(args.compiler)
    if compiler is None:
        parser.exit(1, f"找不到 C++20 编译器 {args.compiler}。用 --compiler 指定本机 g++ 路径。\n")
    absolute = args.source.resolve()
    sources = (sorted(path for path in absolute.rglob("*") if path.suffix in {".cpp", ".cc", ".cxx"})
               if absolute.is_dir() else [absolute])
    if not sources or not all(path.is_file() for path in sources):
        parser.error("没有找到可编译的 C++ 源文件。")
    output = args.output.resolve()
    try:
        subprocess.run([compiler, "-O2", "-std=c++20", *sources, "-o", output], check=True)
    except (OSError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"编译失败 · {error}\n")
    print(output)


if __name__ == "__main__":
    sys.exit(main())
