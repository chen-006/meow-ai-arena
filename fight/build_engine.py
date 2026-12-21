"""把选手包补成能用的样子：编译裁判 workspace/arena.exe 和三档陪练 workspace/bots/。开源仓库不提交 exe。

    python build_engine.py          （在 fight/ 目录下运行）

- arena.exe：workspace/arena.cpp + fight.hpp（选手包原样），编译命令照 arena.cpp 开头的注释。
- 陪练：engine/sparring/bot_main.cpp + ai.hpp，弱 / 中 / 强 × 6 个技能共 18 个，和比赛时选手包里的同一套源码、同一套编译开关。
编译器：环境变量 CXX → PATH 里的 g++ → 常见的 w64devkit 位置 → 仓库 tools/w64devkit/bin/g++.exe。只支持 Windows（裁判用了 Win32 接口）。
用比赛时同一版本的编译器也不保证逐字节相同；规则全在 fight.hpp 里。
"""
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

EP = Path(__file__).resolve().parent
WS = EP / 'workspace'
SPARRING = EP / 'engine' / 'sparring'
if not os.environ.get('CXX') and not shutil.which('g++'):
    w64 = EP.parent / 'tools' / 'w64devkit' / 'bin' / 'g++.exe'
    if w64.is_file():
        os.environ['CXX'] = str(w64)
sys.path.insert(0, str(WS))
import build  # noqa: E402

FLAGS = ['-std=c++17', '-O2', '-static', '-Wl,--stack,67108864']
SKILLS = ['blink', 'wave', 'counter', 'rush', 'chain', 'mine']


def run(cxx, args):
    env = dict(os.environ)
    env['PATH'] = str(Path(cxx).resolve().parent) + os.pathsep + env.get('PATH', '')
    r = subprocess.run([cxx, *args], cwd=EP, capture_output=True, text=True, encoding='utf-8', errors='replace', env=env)
    if r.returncode:
        sys.exit('编译失败：\n' + r.stderr[-4000:])


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    if os.name != 'nt':
        sys.exit('裁判 arena.cpp 用了 Win32 接口，只能在 Windows 上编译。')
    cxx = build.find_compiler()
    if not cxx:
        sys.exit('没有找到 g++。装 w64devkit（https://github.com/skeeto/w64devkit/releases）后把 bin 加进 PATH，或放到仓库的 tools/w64devkit/。')
    run(cxx, ['-std=c++17', '-O2', '-static', 'workspace/arena.cpp', '-o', 'workspace/arena.exe', '-lshell32', '-luserenv', '-ladvapi32'])
    print('workspace/arena.exe 编好了', flush=True)
    (WS / 'bots').mkdir(exist_ok=True)

    def one(job):
        lv, lvname, sk, skname = job
        run(cxx, [*FLAGS, f'-DLV={lv}', '-DSTYLE=0', f'-DSK={sk}', '-Iworkspace', 'engine/sparring/bot_main.cpp',
                  '-o', f'workspace/bots/{lvname}_{skname}.exe'])
        print(f'workspace/bots/{lvname}_{skname}.exe', flush=True)

    jobs = [(i, lv, k, sk) for i, lv in enumerate(['weak', 'mid', 'strong']) for k, sk in enumerate(SKILLS)]
    with ThreadPoolExecutor(max(1, min(4, (os.cpu_count() or 4) // 2))) as ex:
        list(ex.map(one, jobs))
    print('完成。下一步：cd workspace，照 README.md 用 match.py 对战（例如 python match.py check template.cpp）。')


if __name__ == '__main__':
    main()
