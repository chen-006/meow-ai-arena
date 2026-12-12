"""Compile the C++20 starter or a replacement bot with g++."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import uuid


KIT = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default="g++")
    parser.add_argument("--source", type=Path, default=KIT / "starter.cpp")
    parser.add_argument("--output", type=Path, default=KIT / "starter.exe")
    args = parser.parse_args()
    requested = Path(args.compiler).expanduser()
    compiler = str(requested.resolve()) if requested.is_file() else shutil.which(args.compiler)
    if not compiler:
        parser.error("g++ was not found. Pass --compiler with its path.")
    source = args.source.resolve()
    output = args.output.resolve()
    if source == output:
        parser.error("source and output must be different files")
    includes = KIT / "third_party"
    if not includes.is_dir():
        includes = KIT.parent / "third_party"
    temporary = output.with_name(f".{output.stem}-{uuid.uuid4().hex}.exe")
    command = [compiler, "-std=c++20", "-O2", "-I", str(includes), str(source)]
    if os.name == "nt":
        command.append("-static")
    command.extend(["-o", str(temporary)])
    try:
        subprocess.run(command, check=True)
        temporary.replace(output)
    except subprocess.CalledProcessError as error:
        return error.returncode
    except OSError as error:
        parser.exit(1, f"Compilation failed: {error}\n")
    finally:
        temporary.unlink(missing_ok=True)
    print(output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
