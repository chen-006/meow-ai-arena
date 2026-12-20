"""照逐局结果里记下的地图、种子、座位重打对局，报告和比赛时结果一致的比例。先运行过 python build_engine.py。

    python tournament/rerun.py 总榜20 --limit 400      均匀抽 400 局重打
    python tournament/rerun.py 海选17                  重打全部（很久），逐局结果写到 rerun/

程序用 bots/<选手>/player.cpp 按比赛时的编译方式现编。有几份程序按时钟决定搜索多深，机器忙闲不同，同一局重打结果可能不同，
所以重打得到的是一份新的抽样；正式成绩以 results/ 为准。
"""
import argparse
import gzip
import json
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

EP = Path(__file__).resolve().parent.parent
WS = EP / 'workspace'
if not os.environ.get('CXX') and not shutil.which('g++'):
    w64 = EP.parent / 'tools' / 'w64devkit' / 'bin' / 'g++.exe'
    if w64.is_file():
        os.environ['CXX'] = str(w64)
sys.path.insert(0, str(WS))
import build  # noqa: E402


def map_file(name):
    for d in (WS / 'maps', EP / 'tournament' / 'hidden'):
        if (d / f'{name}.txt').is_file():
            return d / f'{name}.txt'
    sys.exit(f'找不到地图 {name}')


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    ap = argparse.ArgumentParser()
    ap.add_argument('board', choices=['海选17', '总榜20'])
    ap.add_argument('--limit', type=int, default=0, help='均匀抽这么多局（默认全部）')
    ap.add_argument('--workers', type=int, default=min(6, os.cpu_count() or 4))
    a = ap.parse_args()
    arena = WS / 'arena.exe'
    if not arena.is_file():
        sys.exit('没有 workspace/arena.exe，先运行 python build_engine.py')
    with gzip.open(EP / 'results' / f'{a.board}_逐局.jsonl.gz', 'rt', encoding='utf-8') as f:
        rows = [json.loads(x) for x in f]
    if a.limit and a.limit < len(rows):
        rows = [rows[i * len(rows) // a.limit] for i in range(a.limit)]
    names = sorted({n for r in rows for n in r['names']})
    print(f'编译 {len(names)} 个程序…', flush=True)

    def comp(n):
        return str(build.compile_cpp(EP / 'bots' / n / 'player.cpp', quiet=True))

    with ThreadPoolExecutor(4) as ex:
        exe = dict(zip(names, ex.map(comp, names)))
    idx = {n: i for i, n in enumerate(names)}
    head = [f'BOT {idx[n]} {n} {exe[n]}' for n in names]
    out_dir = EP / 'rerun'
    out_dir.mkdir(exist_ok=True)
    out = out_dir / f'{a.board}_逐局.jsonl'
    same = done = 0
    with out.open('w', encoding='utf-8') as fo:
        for start in range(0, len(rows), 400):
            chunk = rows[start:start + 400]
            lines = head + [f'GAME {k} {r["seed"]} {",".join(str(idx[n]) for n in r["names"])} MODE={r["mode"]} MAP={map_file(r["map"])}'
                            for k, r in enumerate(chunk)]
            p = subprocess.run([str(arena), 'batch', '--workers', str(a.workers), '--sandbox', 'none'], input='\n'.join(lines) + '\n',
                               capture_output=True, text=True, encoding='utf-8', errors='replace', creationflags=0x08000000)
            res = {}
            for ln in p.stdout.splitlines():
                if ln.startswith('{'):
                    g = json.loads(ln)
                    res[g['id']] = g
                elif ln.startswith('X '):
                    continue
            if len(res) != len(chunk):
                sys.exit(f'裁判只返回了 {len(res)}/{len(chunk)} 局\n{p.stderr[-2000:]}\n{p.stdout[-500:]}')
            for k, r in enumerate(chunk):
                new = {q['name']: q['rank'] for q in res[k]['players']}
                old = {q['name']: q['rank'] for q in r['players']}
                same += new == old
                done += 1
                fo.write(json.dumps(dict(id=r['id'], map=r['map'], seed=r['seed'], names=r['names'], steps=res[k]['steps'], players=res[k]['players']),
                                    ensure_ascii=False) + '\n')
            print(f'{done}/{len(rows)} 局，名次与比赛时完全相同 {same / done:.0%}', flush=True)
    print(f'结果写到 {out.relative_to(EP)}')


if __name__ == '__main__':
    main()
