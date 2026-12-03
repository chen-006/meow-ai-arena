"""移植公平性实验（网络质量 vs 工程搜索）编译与对决脚本。

本脚本公开移植公平性实验报告（../移植公平性实验.md）与数据（../../data/坐实_移植公平性.json）
的完整构建与运行流程：
  1. 调用同目录 apply_patch.py 从 ../patches/transplant/*.diff 自动还原 3 份 donor 头文件
     （astra_configurable.hpp、donor_opus.hpp、donor_neon.hpp）；
  2. 使用 workspace/build.py 探测到的 g++（-std=c++17 -O2 -static -Wl,--stack,67108864）
     编译 ../patches/transplant/src/B_*.cpp 为可执行程序；
  3. 用 workspace/arena.exe 在严格 10 ms 正式计时下跑 9 锚点或对官方 Astra 直面测试。

用法（在 soccer-train/analysis/experiments/ 下运行，需先在 soccer-train/ 运行 python build_engine.py）：
    python scripts/build_and_run_part1.py --list
    python scripts/build_and_run_part1.py --compile-only --only B_astra_exp B_T05_opt B_T06_opt_lut --out _part1_out
    python scripts/build_and_run_part1.py --only B_T06_opt_lut --h2h --seeds 1 --out _part1_out
"""
from __future__ import annotations

import argparse
import gzip
import importlib.util
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
EXP = HERE.parent
ROOT = EXP.parents[1]       # soccer-train/
REPO = ROOT.parent          # repo root
WS = ROOT / 'workspace'
ARENA = WS / 'arena.exe'
TR_DIR = EXP / 'patches' / 'transplant'
TR_SRC = TR_DIR / 'src'
EP8_FINAL = REPO / 'soccer' / 'results' / 'final' / 'results.json.gz'

sys.path.insert(0, str(HERE))
import apply_patch  # noqa: E402


def load_kit_build(cache_dir: Path):
    spec = importlib.util.spec_from_file_location('kit_build', WS / 'build.py')
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.BUILD = cache_dir
    return mod


def prepare_donors(work_dir: Path) -> Path:
    donors_dir = work_dir / 'donors'
    donors_dir.mkdir(parents=True, exist_ok=True)
    for name in ('astra_configurable', 'donor_opus', 'donor_neon'):
        out_p = donors_dir / f'{name}.hpp'
        if not out_p.is_file():
            apply_patch.apply_one(TR_DIR / f'{name}.diff', donors_dir, ext_override='.hpp')
    shutil.copy2(WS / 'soccer.hpp', work_dir / 'soccer.hpp')
    return donors_dir


def compile_variant(cxx: str, src_cpp: Path, work_dir: Path, bin_dir: Path) -> Path:
    bin_dir.mkdir(parents=True, exist_ok=True)
    exe = bin_dir / f'{src_cpp.stem}.exe'
    # Copy variant into work_dir/src so #include "../donors/..." resolves identically to original experiment
    src_copy_dir = work_dir / 'src'
    src_copy_dir.mkdir(exist_ok=True)
    dst_cpp = src_copy_dir / src_cpp.name
    shutil.copy2(src_cpp, dst_cpp)

    env = dict(os.environ)
    env['PATH'] = str(Path(cxx).resolve().parent) + os.pathsep + env.get('PATH', '')
    flags = ['-std=c++17', '-O2', '-static', '-Wl,--stack,67108864'] if os.name == 'nt' else ['-std=c++17', '-O2', '-pthread']
    cmd = [cxx, *flags, f'-I{work_dir}', f'-I{work_dir / "donors"}', str(dst_cpp), '-o', str(exe)]
    r = subprocess.run(cmd, cwd=src_copy_dir, env=env, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=300)
    if r.returncode != 0 or not exe.is_file():
        raise SystemExit(f'编译 {src_cpp.name} 失败：\n{(r.stderr or r.stdout)[-2000:]}')
    return exe


def load_seeds() -> list[int]:
    with gzip.open(EP8_FINAL, 'rt', encoding='utf-8') as f:
        return json.load(f)['seeds'][:44]


def main() -> None:
    if hasattr(sys.stdout, 'reconfigure'):
        try:
            sys.stdout.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description='移植公平性实验（变体编译与对官方 Astra 10ms 直面检验）')
    ap.add_argument('--list', action='store_true', help='列出全部 15 个移植外壳源码')
    ap.add_argument('--only', nargs='+', help='仅编译/测试指定变体名（如 B_T06_opt_lut）')
    ap.add_argument('--compile-only', action='store_true', help='只生成 donor 并编译变体，不打比赛')
    ap.add_argument('--h2h', action='store_true', help='对官方 Astra 原版打直面对局（每粒种子换边 2 局）')
    ap.add_argument('--seeds', type=int, default=4, help='使用种子数（默认 4，全量 44）')
    ap.add_argument('--workers', type=int, default=4)
    ap.add_argument('--out', type=Path, default=Path('_part1_out'))
    args = ap.parse_args()

    variants = sorted(TR_SRC.glob('B_*.cpp'))
    if args.list:
        print(f'移植公平性实验变体（{len(variants)} 个，源码位于 patches/transplant/src/）：')
        for v in variants:
            print(f'  {v.stem}')
        return

    wanted = set(args.only) if args.only else None
    selected = [v for v in variants if not wanted or v.stem in wanted]
    if not selected:
        raise SystemExit('没有匹配的变体名（运行 --list 查看）')

    work_dir = args.out.resolve()
    kit_build = load_kit_build(work_dir / '_build_cache')
    cxx = kit_build.find_compiler()
    if not cxx:
        raise SystemExit('找不到 g++ 编译器；请设置 CXX 或将 w64devkit 放入仓库 tools/w64devkit/')

    work_dir.mkdir(parents=True, exist_ok=True)
    prepare_donors(work_dir)
    bin_dir = work_dir / 'bin'
    built = {}
    for v in selected:
        t0 = time.time()
        exe = compile_variant(cxx, v, work_dir, bin_dir)
        built[v.stem] = exe
        print(f'[OK] 编译 {v.stem:<22s} -> {exe.name} ({time.time()-t0:.1f}s)', flush=True)

    if args.compile_only or not args.h2h:
        if not args.compile_only:
            print('提示：加 --h2h 可在严格 10 ms 计时下直接与官方 Astra 原版开打；完整 1,368 局 9 锚点与 88 局结果见 ../../data/坐实_移植公平性.json。')
        return

    if not ARENA.is_file():
        raise SystemExit(f'找不到裁判 {ARENA}；请先在 soccer-train/ 运行 python build_engine.py')

    astra_exe = kit_build.compile_cpp(ROOT / 'bots' / 'gpt-6.2-astra' / 'player.cpp')
    seeds = load_seeds()[:args.seeds]
    for name, var_exe in built.items():
        lines = [f'BOT 0 {name} {var_exe}', f'BOT 1 astra {astra_exe}']
        games = []
        gid = 0
        for k, seed in enumerate(seeds):
            for half in (0, 1):
                seats = '0 0 1 1' if half == 0 else '1 1 0 0'
                lines.append(f'GAME {gid} {seed} 0 {seats}')
                games.append((gid, half))
                gid += 1
        r = subprocess.run(
            [str(ARENA), 'batch', '--sandbox', 'none', '--workers', str(args.workers), '--step-ms', '10'],
            input='\n'.join(lines) + '\n', capture_output=True, text=True, encoding='utf-8', errors='replace',
        )
        res = sorted([json.loads(ln) for ln in r.stdout.splitlines() if ln.startswith('{')], key=lambda o: o['id'])
        if r.returncode != 0 or len(res) != len(games):
            raise SystemExit(f'arena 失败：{r.stderr[-400:]}')
        w = d = l = gf = ga = faults = 0
        for (_, half), row in zip(games, res):
            me, op = (row['score'][0], row['score'][1]) if half == 0 else (row['score'][1], row['score'][0])
            w += me > op; d += me == op; l += me < op; gf += me; ga += op
            faults += sum(len(p.get('faults') or []) for p in row['players'])
        print(f'  [H2H 10ms] {name} vs official astra ({len(games)} 局): {w}/{d}/{l} ({gf}:{ga}), faults={faults}')


if __name__ == '__main__':
    main()
