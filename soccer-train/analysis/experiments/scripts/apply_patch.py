"""纯 Python unified diff 应用工具（零外部依赖）。

用于从仓库原件（bots/、control/）一键还原第 13 期反事实/消融变体源码与移植公平性实验 donor 头文件。

用法（在 soccer-train/analysis/experiments/ 下运行）：
    python scripts/apply_patch.py --list
    python scripts/apply_patch.py --all --out _variants
    python scripts/apply_patch.py --only astra_pure_nn opus_no_sure --out _variants --compile
    python scripts/apply_patch.py --transplant --out _transplant_donors
"""
from __future__ import annotations

import argparse
import importlib.util
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
EXP = HERE.parent
ROOT = EXP.parents[1]  # soccer-train/
PATCH_CF = EXP / 'patches' / 'counterfactual'
PATCH_TR = EXP / 'patches' / 'transplant'
WS = ROOT / 'workspace'

HUNK_RE = re.compile(r'^@@ -(\d+)(?:,(\d+))? \+(\d+)(?:,(\d+))? @@')


def parse_diff_header(diff_text: str) -> tuple[str, str]:
    src_rel = dst_name = ''
    for ln in diff_text.splitlines():
        if ln.startswith('--- '):
            p = ln[4:].strip().split('\t')[0]
            src_rel = p[2:] if p.startswith('a/') else p
        elif ln.startswith('+++ '):
            p = ln[4:].strip().split('\t')[0]
            dst_name = p[2:] if p.startswith('b/') else p
            break
    if not src_rel:
        raise ValueError('diff 缺少 --- 源文件路径头')
    return src_rel, dst_name


def apply_unified_diff(orig_text: str, diff_text: str) -> str:
    orig_lines = orig_text.replace('\r\n', '\n').replace('\r', '\n').splitlines(True)
    diff_lines = diff_text.replace('\r\n', '\n').replace('\r', '\n').splitlines(True)

    out: list[str] = []
    orig_idx = 0
    i = 0
    n = len(diff_lines)
    while i < n:
        ln = diff_lines[i]
        m = HUNK_RE.match(ln)
        if not m:
            i += 1
            continue
        old_start = int(m.group(1))
        target_idx = max(0, old_start - 1)
        if target_idx < orig_idx:
            raise ValueError(f'hunk 位置回退：{old_start} < {orig_idx + 1}')
        out.extend(orig_lines[orig_idx:target_idx])
        orig_idx = target_idx
        i += 1
        while i < n and not diff_lines[i].startswith('@@ ') and not diff_lines[i].startswith('--- '):
            hl = diff_lines[i]
            if hl.startswith('\\ No newline'):
                if out and out[-1].endswith('\n'):
                    out[-1] = out[-1][:-1]
                i += 1
                continue
            tag = hl[:1]
            body = hl[1:]
            if tag == ' ':
                if orig_idx >= len(orig_lines) or orig_lines[orig_idx].rstrip('\n') != body.rstrip('\n'):
                    got = orig_lines[orig_idx] if orig_idx < len(orig_lines) else '<EOF>'
                    raise ValueError(f'上下文不匹配（第 {orig_idx + 1} 行）：期望 {body!r}，实际 {got!r}')
                out.append(orig_lines[orig_idx])
                orig_idx += 1
            elif tag == '-':
                if orig_idx >= len(orig_lines) or orig_lines[orig_idx].rstrip('\n') != body.rstrip('\n'):
                    got = orig_lines[orig_idx] if orig_idx < len(orig_lines) else '<EOF>'
                    raise ValueError(f'删除行不匹配（第 {orig_idx + 1} 行）：期望 {body!r}，实际 {got!r}')
                orig_idx += 1
            elif tag == '+':
                out.append(body)
            else:
                raise ValueError(f'非法 hunk 前缀：{hl!r}')
            i += 1
    out.extend(orig_lines[orig_idx:])
    return ''.join(out)


def apply_one(diff_path: Path, out_dir: Path, ext_override: str | None = None) -> Path:
    diff_text = diff_path.read_text(encoding='utf-8')
    src_rel, _ = parse_diff_header(diff_text)
    src_path = ROOT / src_rel
    if not src_path.is_file():
        raise FileNotFoundError(f'找不到原件：{src_path}')
    patched = apply_unified_diff(src_path.read_text(encoding='utf-8'), diff_text)
    out_dir.mkdir(parents=True, exist_ok=True)
    suffix = ext_override if ext_override else '.cpp'
    out_path = out_dir / f'{diff_path.stem}{suffix}'
    out_path.write_text(patched, encoding='utf-8', newline='\n')
    return out_path


def load_kit_build(cache_dir: Path):
    spec = importlib.util.spec_from_file_location('kit_build', WS / 'build.py')
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.BUILD = cache_dir
    return mod


def main() -> None:
    if hasattr(sys.stdout, 'reconfigure'):
        try:
            sys.stdout.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description='应用第 13 期实验补丁生成变体源码或移植 donor 头文件')
    ap.add_argument('--list', action='store_true', help='列出全部可用补丁')
    ap.add_argument('--all', action='store_true', help='应用全部反事实/消融补丁（24 份）')
    ap.add_argument('--transplant', action='store_true', help='应用移植公平性实验 3 份 donor 补丁（输出 .hpp）')
    ap.add_argument('--only', nargs='+', default=[], help='仅应用指定补丁名（不含 .diff 后缀）')
    ap.add_argument('--out', default='_variants', help='输出目录')
    ap.add_argument('--compile', action='store_true', help='使用 workspace/build.py 编译生成的反事实 .cpp 变体')
    args = ap.parse_args()

    cf_diffs = {p.stem: p for p in sorted(PATCH_CF.glob('*.diff'))}
    tr_diffs = {p.stem: p for p in sorted(PATCH_TR.glob('*.diff'))}

    if args.list or not (args.all or args.transplant or args.only):
        print(f'反事实 / 消融补丁（{len(cf_diffs)} 份）：')
        for k, p in cf_diffs.items():
            src_rel, _ = parse_diff_header(p.read_text(encoding='utf-8'))
            print(f'  {k:<24s} <- {src_rel}')
        print(f'\n移植公平性实验 donor 补丁（{len(tr_diffs)} 份）：')
        for k, p in tr_diffs.items():
            src_rel, _ = parse_diff_header(p.read_text(encoding='utf-8'))
            print(f'  {k:<24s} <- {src_rel}')
        return

    out_dir = Path(args.out)
    kit_build = load_kit_build(out_dir / '_build_cache') if args.compile else None

    targets: list[tuple[Path, str, bool]] = []
    if args.all:
        targets.extend((p, '.cpp', True) for p in cf_diffs.values())
    if args.transplant:
        targets.extend((p, '.hpp', False) for p in tr_diffs.values())
    for name in args.only:
        if name in cf_diffs:
            targets.append((cf_diffs[name], '.cpp', True))
        elif name in tr_diffs:
            targets.append((tr_diffs[name], '.hpp', False))
        else:
            raise SystemExit(f'找不到补丁：{name}（运行 --list 查看全部）')

    for dp, suffix, can_compile in targets:
        out_p = apply_one(dp, out_dir, suffix)
        msg = f'[OK] {dp.stem:<24s} -> {out_p} ({out_p.stat().st_size:,} B)'
        if args.compile and can_compile:
            exe = kit_build.compile_cpp(out_p, out_dir / f'{dp.stem}.exe')
            msg += f' | compiled -> {exe.name}'
        print(msg, flush=True)


if __name__ == '__main__':
    main()
