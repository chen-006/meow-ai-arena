"""跨届公平对比实验（第 13 期 vs 第 8 集：开发时长、型号换代与训练 vs 手写因子拆分）。

用法（在 soccer-train/analysis/experiments/ 下运行，需先在 soccer-train/ 运行 python build_engine.py）：
    python scripts/run_cross_ep_fair.py --list
    python scripts/run_cross_ep_fair.py --only astra@060m:ep8-team4 --seeds 2 --out _cross_out
    python scripts/run_cross_ep_fair.py --group B --seeds 44 --workers 4 --out _cross_out

说明：
  - 全部 44 粒种子直接读取仓库 ../../../../soccer/results/final/results.json.gz。
  - 第 8 集战队源码直接读取 ../../../../soccer/bots/half1/ 与 half2/。
  - 第 13 期已收录代表快照（bots/*/snapshots/、control/*/snapshots/）与最终交卷版可直接编译开打；
    赛后完整 4,048 局实验中的其余中间时刻快照（如 045m/075m/090m 未全量入库）在缺失时会自动提示跳过，
    完整 4,048 局汇总结果见 ../../data/坐实_跨届公平对比.json。
"""
from __future__ import annotations

import argparse
import gzip
import importlib.util
import json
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
EP8_BOTS = REPO / 'soccer' / 'bots'
EP8_FINAL = REPO / 'soccer' / 'results' / 'final' / 'results.json.gz'

TRAIN_SLUGS = {
    'astra': 'gpt-6.2-astra',
    'opus': 'claude-opus-5.5',
    'neon': 'gemini-4-neon',
    'qwen': 'qwen4-max-preview',
    'deepseek': 'deepseek-v4.1-flash',
    'kimi': 'kimi-k3.1-pro',
    'glm': 'glm-5.4',
    'doubao': 'doubao-seed-evolving',
}
CTL_SLUGS = {
    'astra': 'gpt-6.2-astra',
    'neon': 'gemini-4-neon',
    'deepseek': 'deepseek-v4.1-flash',
}

MATCHUPS_A = [
    ('astra@075m', 'ep8-team4'), ('ctl-astra@075m', 'ep8-team4'), ('ctl-neon@075m', 'ep8-team4'),
    ('opus@075m', 'ep8-team4'), ('neon@075m', 'ep8-team4'), ('qwen@075m', 'ep8-team4'),
    ('kimi@075m', 'ep8-team4'), ('deepseek@075m', 'ep8-team4'), ('ctl-deepseek@075m', 'ep8-team4'),
    ('astra@090m', 'ep8-team4'), ('ctl-astra@090m', 'ep8-team4'), ('ctl-neon@090m', 'ep8-team4'),
    ('opus@090m', 'ep8-team4'), ('neon@090m', 'ep8-team4'), ('qwen@090m', 'ep8-team4'),
    ('kimi@090m', 'ep8-team4'), ('deepseek@090m', 'ep8-team4'),
]
MATCHUPS_B = [
    ('astra@015m', 'ep8-team4'), ('astra@030m', 'ep8-team4'), ('astra@045m', 'ep8-team4'), ('astra@060m', 'ep8-team4'),
    ('ctl-astra@015m', 'ep8-team4'), ('ctl-astra@030m', 'ep8-team4'), ('ctl-astra@045m', 'ep8-team4'), ('ctl-astra@060m', 'ep8-team4'),
    ('ctl-neon@030m', 'ep8-team4'), ('ctl-neon@045m', 'ep8-team4'), ('ctl-neon@060m', 'ep8-team4'),
    ('opus@030m', 'ep8-team4'), ('opus@046m', 'ep8-team4'), ('opus@060m', 'ep8-team4'),
]
MATCHUPS_C = [
    ('ctl-astra@075m', 'ep8-solo-Astra'), ('ctl-astra@090m', 'ep8-solo-Astra'),
    ('astra@075m', 'ep8-solo-Astra'), ('astra@090m', 'ep8-solo-Astra'),
    ('ctl-astra@045m', 'ep8-team4-h1'), ('astra@045m', 'ep8-team4-h1'),
    ('ctl-neon@075m', 'ep8-solo-Gemini'), ('ctl-neon@090m', 'ep8-solo-Gemini'),
    ('opus@075m', 'ep8-solo-Opus'), ('opus@090m', 'ep8-solo-Opus'),
    ('ep8-team4', 'ep8-solo-Astra'), ('ep8-team4', 'ep8-team4-h1'),
    ('astra@060m', 'ctl-astra@060m'), ('astra@075m', 'ctl-astra@075m'), ('astra@090m', 'ctl-astra@090m'),
]


def load_seeds() -> list[int]:
    with gzip.open(EP8_FINAL, 'rt', encoding='utf-8') as f:
        return json.load(f)['seeds'][:44]


def resolve_sources(tid: str) -> tuple[Path, Path] | None:
    """将参赛方 ID 解析为仓库内的 (seat_a_cpp, seat_b_cpp)，不存在返回 None。"""
    if tid == 'ep8-team4':
        a, b = EP8_BOTS / 'half2' / 'team4_a.cpp', EP8_BOTS / 'half2' / 'team4_b.cpp'
        return (a, b) if a.is_file() and b.is_file() else None
    if tid == 'ep8-team4-h1':
        a, b = EP8_BOTS / 'half1' / 'team4_a.cpp', EP8_BOTS / 'half1' / 'team4_b.cpp'
        return (a, b) if a.is_file() and b.is_file() else None
    if tid == 'ep8-solo-Astra':
        a, b = EP8_BOTS / 'half2' / 'team4_a.cpp', EP8_BOTS / 'half2' / 'team4_a_partner.cpp'
        return (a, b) if a.is_file() and b.is_file() else None
    if tid == 'ep8-solo-Gemini':
        a, b = EP8_BOTS / 'half2' / 'team3_a.cpp', EP8_BOTS / 'half2' / 'team3_a_partner.cpp'
        return (a, b) if a.is_file() and b.is_file() else None
    if tid == 'ep8-solo-Opus':
        a = EP8_BOTS / 'half2' / 'team5_a.cpp'
        return (a, a) if a.is_file() else None

    if '@' in tid:
        who, tag = tid.split('@', 1)
        minute = tag.rstrip('m')
        if who.startswith('ctl-'):
            slug = CTL_SLUGS.get(who[4:])
            if not slug:
                return None
            p = ROOT / 'control' / slug / ('player.cpp' if minute == 'final' else f'snapshots/player_{minute}.cpp')
            return (p, p) if p.is_file() else None
        slug = TRAIN_SLUGS.get(who)
        if not slug:
            return None
        p = ROOT / 'bots' / slug / ('player.cpp' if minute == 'final' else f'snapshots/snap_{minute}.cpp')
        return (p, p) if p.is_file() else None

    if tid.startswith('ctl-') and tid[4:] in CTL_SLUGS:
        p = ROOT / 'control' / CTL_SLUGS[tid[4:]] / 'player.cpp'
        return (p, p) if p.is_file() else None
    if tid in TRAIN_SLUGS:
        p = ROOT / 'bots' / TRAIN_SLUGS[tid] / 'player.cpp'
        return (p, p) if p.is_file() else None
    return None


def load_kit_build(cache_dir: Path):
    spec = importlib.util.spec_from_file_location('kit_build', WS / 'build.py')
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.BUILD = cache_dir
    return mod


def seats_of(pair: tuple[str, str], k: int) -> list[str]:
    return [pair[0], pair[1]] if k % 2 == 0 else [pair[1], pair[0]]


def main() -> None:
    if hasattr(sys.stdout, 'reconfigure'):
        try:
            sys.stdout.reconfigure(encoding='utf-8')
        except Exception:
            pass
    ap = argparse.ArgumentParser(description='第 13 期 vs 第 8 集跨届公平对比实验')
    ap.add_argument('--list', action='store_true', help='列出全部 46 组对阵及仓内源码可用性')
    ap.add_argument('--group', choices=['A', 'B', 'C', 'all'], default='B')
    ap.add_argument('--only', nargs='+', help='指定单组对阵，格式如 astra@060m:ep8-team4')
    ap.add_argument('--seeds', type=int, default=44, help='每对使用种子数（默认 44，即 88 局）')
    ap.add_argument('--workers', type=int, default=4)
    ap.add_argument('--out', type=Path, default=Path('_cross_ep_out'))
    args = ap.parse_args()

    groups = {'A': MATCHUPS_A, 'B': MATCHUPS_B, 'C': MATCHUPS_C, 'all': MATCHUPS_A + MATCHUPS_B + MATCHUPS_C}
    if args.list:
        for gname in ('A', 'B', 'C'):
            print(f'=== Group {gname} ({len(groups[gname])} 组) ===')
            for x, y in groups[gname]:
                ok_x = resolve_sources(x) is not None
                ok_y = resolve_sources(y) is not None
                tag = '可直接在仓内复跑' if (ok_x and ok_y) else f'缺少未入库中间快照（{"" if ok_x else x}{" " if not ok_x and not ok_y else ""}{"" if ok_y else y}）'
                print(f'  {x:<18s} vs {y:<16s} | {tag}')
        return

    if not ARENA.is_file():
        raise SystemExit(f'找不到裁判 {ARENA}；请先在 soccer-train/ 运行 python build_engine.py')

    pairs = []
    if args.only:
        for spec in args.only:
            x, y = spec.split(':', 1)
            pairs.append((x, y))
    else:
        pairs = groups[args.group]

    out_dir = args.out.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    kit_build = load_kit_build(out_dir / '_build_cache')
    seeds = load_seeds()[:args.seeds]

    # Compile needed entries
    compiled: dict[str, tuple[str, str]] = {}
    runnable: list[tuple[str, str]] = []
    for x, y in pairs:
        sx, sy = resolve_sources(x), resolve_sources(y)
        if not sx or not sy:
            print(f'[跳过] {x} vs {y}：缺少未入库中间快照（完整 4,048 局汇总见 ../../data/坐实_跨届公平对比.json）')
            continue
        for tid, (pa, pb) in ((x, sx), (y, sy)):
            if tid not in compiled:
                ea = str(kit_build.compile_cpp(pa))
                eb = ea if pb == pa else str(kit_build.compile_cpp(pb))
                compiled[tid] = (ea, eb)
        runnable.append((x, y))

    if not runnable:
        raise SystemExit('没有可运行的对阵（可用 --list 查看仓内可直接复跑的对阵）')

    games = []
    for x, y in runnable:
        for k, seed in enumerate(seeds):
            sx, sy = seats_of(compiled[x], k), seats_of(compiled[y], k)
            for half in (0, 1):
                games.append(dict(x=x, y=y, k=k, seed=seed, half=half, seats=(sx + sy if half == 0 else sy + sx)))

    progs = sorted({p for g in games for p in g['seats']})
    pidx = {p: j for j, p in enumerate(progs)}
    lines = [f'BOT {j} b{j} {p}' for p, j in pidx.items()]
    for j, g in enumerate(games):
        lines.append(f'GAME {j} {g["seed"]} 0 ' + ' '.join(str(pidx[s]) for s in g['seats']))

    t0 = time.time()
    r = subprocess.run(
        [str(ARENA), 'batch', '--sandbox', 'none', '--workers', str(args.workers), '--step-ms', '10'],
        input='\n'.join(lines) + '\n', capture_output=True, text=True, encoding='utf-8', errors='replace',
    )
    res = sorted([json.loads(ln) for ln in r.stdout.splitlines() if ln.startswith('{')], key=lambda o: o['id'])
    if r.returncode != 0 or len(res) != len(games):
        raise SystemExit(f'arena 失败（exit={r.returncode}，收到 {len(res)}/{len(games)}）：{r.stderr[-400:]}')

    out_rows = []
    for g, row in zip(games, res):
        half = g['half']
        sx_sc, sy_sc = (row['score'][0], row['score'][1]) if half == 0 else (row['score'][1], row['score'][0])
        xpl, ypl = (row['players'][:2], row['players'][2:]) if half == 0 else (row['players'][2:], row['players'][:2])
        out_rows.append(dict(
            x=g['x'], y=g['y'], k=g['k'], seed=g['seed'], half=half,
            sx=sx_sc, sy=sy_sc,
            xf=sum(len(p.get('faults') or []) for p in xpl),
            yf=sum(len(p.get('faults') or []) for p in ypl),
        ))

    summary = []
    for x, y in runnable:
        rs = [o for o in out_rows if o['x'] == x and o['y'] == y]
        w = sum(o['sx'] > o['sy'] for o in rs)
        d = sum(o['sx'] == o['sy'] for o in rs)
        l = sum(o['sx'] < o['sy'] for o in rs)
        gf = sum(o['sx'] for o in rs)
        ga = sum(o['sy'] for o in rs)
        faults = sum(o['xf'] + o['yf'] for o in rs)
        print(f'  {x} vs {y}: {w}/{d}/{l} ({gf}:{ga}), faults={faults}')
        summary.append(dict(x=x, y=y, n=len(rs), w=w, d=d, l=l, gf=gf, ga=ga, faults=faults))

    (args.out / 'summary.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(f'完成 {len(games)} 局（耗时 {time.time()-t0:.1f}s），结果已写入 {args.out / "summary.json"}')


if __name__ == '__main__':
    main()
