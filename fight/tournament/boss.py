"""重打上山打 Boss 的四场（3000 血对 3000 血，王冠庭院，种子 71001 起）。先运行过 python build_engine.py。

    python tournament/boss.py 第一次_一关                 200 局（约几分钟）
    python tournament/boss.py 第二次_二关 --games 20      少打几局
    python tournament/boss.py 第二次_二关 --replays       存回放到 rerun/boss_第二次_二关/

第一次：DeepSeek、Neon、Opus 5.5；第二次：Opus 5.6、Helium、DeepSeek；都是海选交的原版程序。
一关的 Boss 是 GPT-6.3 一小时那份（程序名 front），二关是两小时那份（程序名 boss）。
"""
import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

EP = Path(__file__).resolve().parent.parent
WS = EP / 'workspace'
FIGHTS = {
    '第一次_一关': ('front', 'gptnormal', ['deepseek', 'neon', 'opus']),
    '第一次_二关': ('boss', 'gptfull', ['deepseek', 'neon', 'opus']),
    '第二次_一关': ('front', 'gptnormal', ['opus56', 'helium', 'deepseek']),
    '第二次_二关': ('boss', 'gptfull', ['opus56', 'helium', 'deepseek']),
}


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    ap = argparse.ArgumentParser()
    ap.add_argument('fight', choices=list(FIGHTS))
    ap.add_argument('--games', type=int, default=200)
    ap.add_argument('--workers', type=int, default=5)
    ap.add_argument('--replays', action='store_true')
    a = ap.parse_args()
    if not (WS / 'arena.exe').is_file():
        sys.exit('没有 workspace/arena.exe，先运行 python build_engine.py')
    if not os.environ.get('CXX') and not shutil.which('g++'):
        w64 = EP.parent / 'tools' / 'w64devkit' / 'bin' / 'g++.exe'
        if w64.is_file():
            os.environ['CXX'] = str(w64)
    boss_name, boss_bot, team = FIGHTS[a.fight]
    # 程序名沿用比赛时的（有的程序会读名字），源码复制到 rerun/ 里改名编译
    d = EP / 'rerun' / f'boss_{a.fight}'
    d.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(EP / 'bots' / boss_bot / 'player.cpp', d / f'{boss_name}.cpp')
    for n in team:
        shutil.copyfile(EP / 'bots' / n / 'player.cpp', d / f'{n}.cpp')
    cmd = [sys.executable, '-X', 'utf8', str(WS / 'match.py'), 'boss', str(d / f'{boss_name}.cpp'), *[str(d / f'{n}.cpp') for n in team],
           '--boss-pct', '300', '--games', str(a.games), '--map', 'crown6', '--seed-base', '71001', '--workers', str(a.workers), '--no-stderr']
    if a.replays:
        cmd.append('--replays')
    code = subprocess.run(cmd, cwd=WS).returncode
    if a.replays and (WS / 'replays' / 'boss').is_dir():
        shutil.copytree(WS / 'replays' / 'boss', d / 'replays', dirs_exist_ok=True)
        print(f'回放复制到 {(d / "replays").relative_to(EP)}')
    sys.exit(code)


if __name__ == '__main__':
    main()
