"""一键编译第 13 期《训练 AI 踢足球》本地对战与训练所需的全部二进制产物。

运行：
    python build_engine.py                编译裁判、三档陪练和高速训练环境库
    python build_engine.py --env-only     仅编译高速训练环境库（支持 Linux / Windows）

产物位置（均在 .gitignore 中，不入库）：
  - workspace/arena.exe                     本地裁判（仅 Windows，与第 8 集相同）
  - workspace/bots/baseline.exe             基准陪练（复用 ../soccer/sparring/ 源码）
  - workspace/bots/midfield.exe             中档陪练（同上）
  - workspace/bots/sparring.exe             强档陪练（同上）
  - workspace/骨架/环境/soccer_env.dll      高速批量训练环境库（Linux 下为 libsoccer_env.so）
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent
REPO = ROOT.parent
WS = ROOT / 'workspace'
ENGINE = ROOT / 'engine'
EP8_SPARRING = REPO / 'soccer' / 'sparring'

sys.path.insert(0, str(WS))
import build  # noqa: E402

BOTS = {
    'baseline': 'plan16',
    'midfield': 'plan32_b1.5',
    'sparring': 'pro_b0_n128',
}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''):
            h.update(chunk)
    return h.hexdigest()


def load_orig_hashes() -> dict[str, str]:
    mf = ROOT / 'source_manifest.json'
    if not mf.is_file():
        return {}
    try:
        data = json.loads(mf.read_text(encoding='utf-8'))
        return data.get('contest_binaries_sha256', {})
    except Exception:
        return {}


def report(label: str, path: Path, orig_hashes: dict[str, str]) -> None:
    digest = sha256_file(path)
    orig = orig_hashes.get(label)
    if orig:
        note = '与比赛原件逐字节相同' if digest == orig else f'编译成功（比赛原件 {orig[:16]}…）'
    else:
        note = '编译成功'
    print(f'  {label:<32s} {digest[:16]}…  {note}')


def build_env_lib(compiler: str, env: dict[str, str], orig_hashes: dict[str, str]) -> None:
    env_dir = WS / '骨架' / '环境'
    env_dir.mkdir(parents=True, exist_ok=True)
    if os.name == 'nt':
        out = env_dir / 'soccer_env.dll'
        cmd = [
            compiler, '-std=c++17', '-O2', '-march=x86-64-v2', '-fopenmp',
            '-shared', '-static', '-s',
            f'-I{ENGINE}', f'-I{env_dir}', f'-I{WS}',
            str(ENGINE / 'envlib.cpp'), '-o', str(out),
        ]
        label = '骨架/环境/soccer_env.dll'
    else:
        out = env_dir / 'libsoccer_env.so'
        cmd = [
            compiler, '-std=c++17', '-O2', '-fPIC', '-fopenmp', '-shared',
            f'-I{ENGINE}', f'-I{env_dir}', f'-I{WS}',
            str(ENGINE / 'envlib.cpp'), '-o', str(out),
        ]
        label = '骨架/环境/libsoccer_env.so'
    r = subprocess.run(cmd, cwd=ENGINE, env=env, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=300)
    if r.returncode != 0 or not out.is_file():
        raise SystemExit(f'编译 {label} 失败：\n{r.stderr or r.stdout}')
    report(label, out, orig_hashes)


def main() -> None:
    if hasattr(sys.stdout, 'reconfigure'):
        try:
            sys.stdout.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description='编译第 13 期足球裁判、三档陪练与训练环境库')
    ap.add_argument('--env-only', action='store_true', help='仅编译高速批量训练环境库（soccer_env.dll / libsoccer_env.so）')
    args = ap.parse_args()

    compiler = build.find_compiler()
    if not compiler:
        raise SystemExit('没有找到 C++ 编译器（g++ / clang++）。请安装 w64devkit 放到仓库 tools/w64devkit/，或设置 CXX / PATH。')
    print(f'编译器：{compiler}')

    env = dict(os.environ)
    env['PATH'] = str(Path(compiler).resolve().parent) + os.pathsep + env.get('PATH', '')
    orig_hashes = load_orig_hashes()

    if not args.env_only:
        if os.name != 'nt':
            raise SystemExit('裁判 arena.cpp 直接调用 Windows API，本地对战仅支持 Windows；Linux 下可用 --env-only 仅编译训练环境库。')
        if not (EP8_SPARRING / 'bot_main.cpp').is_file():
            raise SystemExit(f'找不到第 8 集陪练源码：{EP8_SPARRING / "bot_main.cpp"}（需保持仓库顶层 soccer/ 完整）')

        # 1. 编译裁判 arena.exe
        arena_out = WS / 'arena.exe'
        r = subprocess.run(
            [compiler, '-std=c++17', '-O2', '-static', 'arena.cpp', '-o', 'arena.exe',
             '-lshell32', '-luserenv', '-ladvapi32'],
            cwd=WS, env=env, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=300,
        )
        if r.returncode != 0 or not arena_out.is_file():
            raise SystemExit(f'编译 arena.exe 失败：\n{r.stderr or r.stdout}')
        report('arena.exe', arena_out, orig_hashes)

        # 2. 编译三档陪练（直接复用 ../soccer/sparring/ 源码）
        bots_dir = WS / 'bots'
        bots_dir.mkdir(parents=True, exist_ok=True)
        for name, variant in BOTS.items():
            out = bots_dir / f'{name}.exe'
            r = subprocess.run(
                [compiler, '-std=c++17', '-O2', '-static', '-s',
                 f'-DBOT_NAME="{variant}"', 'bot_main.cpp', '-o', str(out)],
                cwd=EP8_SPARRING, env=env, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=300,
            )
            if r.returncode != 0 or not out.is_file():
                raise SystemExit(f'编译 bots/{name}.exe 失败：\n{r.stderr or r.stdout}')
            report(f'bots/{name}.exe', out, orig_hashes)

    # 3. 编译高速训练环境库
    build_env_lib(compiler, env, orig_hashes)
    print('完成。之后可在 workspace/ 下照 README.md 用 match.py 本地对战，或在 骨架/ 下运行训练环境。')


if __name__ == '__main__':
    main()
