"""脉冲地宫公开练习的 Windows 启动入口。"""

import argparse
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory, mkdtemp


def local_compiler(tools):
    compiler = tools / "w64devkit" / "bin" / "g++.exe"
    if compiler.is_file():
        return compiler

    archive = tools / "w64devkit-x64.7z.exe"
    if not archive.is_file():
        raise FileNotFoundError(f"找不到随包的 C++ 编译工具 {archive}")
    print("正在解包随附的 C++ 编译工具，首次运行需要等待片刻。", flush=True)
    with TemporaryDirectory(prefix="w64devkit-", dir=tools) as staging:
        result = subprocess.run(
            [archive, "-y", f"-o{staging}"],
            cwd=staging,
            stdin=subprocess.DEVNULL,
            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
            timeout=180,
            check=False,
        )
        extracted = Path(staging) / "w64devkit"
        if result.returncode or not (extracted / "bin" / "g++.exe").is_file():
            raise RuntimeError(f"C++ 编译工具解包失败（退出码 {result.returncode}）。")
        try:
            extracted.rename(tools / "w64devkit")
        except OSError:
            # 另一个同时启动的入口可能已经完成安装。
            if not compiler.is_file():
                raise
    return compiler


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("example", "submission"))
    parser.add_argument("--no-open", action="store_true", help="只生成报告，跳过自动打开")
    args = parser.parse_args()

    root = Path(__file__).resolve().parent
    retest = root / "retest.py"
    if not retest.is_file():
        raise FileNotFoundError(f"找不到复测脚本 {retest}。请确认选手工作区文件完整。")

    if args.mode == "example":
        bot = root / "starter_bot.cpp"
        if not bot.is_file():
            raise FileNotFoundError(f"找不到随包的示例 Bot 源码 {bot}")
        message = "正在编译示例 Bot 源码并运行九项公开练习。"
    else:
        bot = root / "submission"
        if not bot.is_dir():
            raise FileNotFoundError(f"找不到待测源码目录 {bot}")
        message = "正在编译 submission 中的源码并运行九项公开练习。"

    compiler = local_compiler(root / "tools")
    print(message, flush=True)
    command = [sys.executable, "-X", "utf8", "-u", retest, "--bot", bot, "--compiler", compiler]

    results = root / "retest-results"
    results.mkdir(exist_ok=True)
    output = Path(mkdtemp(prefix=f"{args.mode}-", dir=results))
    result = subprocess.run([*command, "--out", output], cwd=root, check=False)
    if result.returncode:
        print(f"复测遇到错误（退出码 {result.returncode}）。请查看上方结果。", file=sys.stderr)

    reports = [path for path in output.glob("*/report.html") if path.is_file()]
    if len(reports) == 1:
        if not args.no_open:
            try:
                os.startfile(reports[0])
            except OSError as error:
                print(f"无法自动打开报告：{error}\n请手动打开 {reports[0]}", file=sys.stderr)
    elif result.returncode == 0:
        raise RuntimeError(f"在本轮目录找不到唯一的复测报告：{output}")
    return result.returncode


if __name__ == "__main__":
    try:
        sys.exit(main())
    except subprocess.TimeoutExpired:
        print("C++ 编译工具解包超过 180 秒。", file=sys.stderr)
        sys.exit(1)
    except (OSError, RuntimeError) as error:
        print(f"启动失败：{error}", file=sys.stderr)
        sys.exit(1)
