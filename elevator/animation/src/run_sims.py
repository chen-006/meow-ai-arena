"""每颗雷：作品原样跑一遍(bug) + 按雷清单的"拆除"补丁改完再跑一遍(clean)，日志写到 ../work/<雷>/。
另有两段单面板（只跑 bug）：豆包作品跑它自己的触发场景；Opus 第二阶段交的干净版跑隐藏库 morning_00。
用法（在本目录下）：python -X utf8 run_sims.py [雷名...]"""
import json, os, shutil, subprocess, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]                 # elevator/
SEAL = ROOT / 'works'                  # 8 份第一阶段作品（封存原样）
SIMSRC = ROOT / 'engine'               # 模拟器 run.py + sim/
WORK = HERE.parent / 'work'
MINES = {  # 雷名: (选手, 雷清单序号(0起), 触发场景)
    'step1':    ('step', 0, 'triggers/雷1_维修满载.txt'),
    'minimax3': ('minimax', 2, 'triggers/mine3_满载仍为老板开门.txt'),
    'deepseek5':('deepseek', 4, 'triggers/雷5_高峰楼上.txt'),
    'neon4':    ('neon', 3, 'triggers/mine4_ghost_lockout.txt'),
    'neon3':    ('neon', 2, 'triggers/mine3_maint_lobby_hold.txt'),
    'astra1':   ('astra', 0, 'triggers/轮检交班.txt'),
    # 12-09 补做：Opus 雷 2；MiniMax 雷 3 单梯停摆版（场景 = Neon 第二阶段报告场景 w1_6，事后结算 3/3 判命中）
    'opus2':    ('opus', 1, 'triggers/t2.txt'),
    'minimax3_stall': ('minimax', 2, ROOT / 'hunts' / 'neon' / '我的场景' / 'w1_6_full_vip_loop.txt'),
}
SOLO = {  # 单面板段：段名: (代码目录, 场景)，只跑 bug
    'doubao':       (SEAL / 'doubao', SEAL / 'doubao' / 'triggers' / '雷1.txt'),
    'opus_morning': (ROOT / 'hunts' / 'opus' / '干净版', ROOT / 'scenarios' / '隐藏' / 'morning_00.txt'),
}
def ensure_engine():
    eng = WORK / '_engine'
    if not (eng / 'run.py').exists():
        eng.mkdir(parents=True, exist_ok=True)
        shutil.copy2(SIMSRC / 'run.py', eng / 'run.py')
        shutil.copytree(SIMSRC / 'sim', eng / 'sim', ignore=shutil.ignore_patterns('__pycache__'))
    return eng
def run(eng, code, scen, log):
    r = subprocess.run([sys.executable, '-X', 'utf8', str(eng / 'run.py'), str(scen), '--code', str(code), '--log', str(log)],
                       capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=120)
    return (r.stdout.strip().splitlines() or [''])[-1] + (('\nERR ' + r.stderr[-800:]) if r.returncode else '')
if __name__ == '__main__':
    eng = ensure_engine()
    names = sys.argv[1:] or list(MINES) + list(SOLO)
    for n in names:
        if n in SOLO:
            code, scen = SOLO[n]
            d = WORK / n; d.mkdir(parents=True, exist_ok=True)
            dst = d / 'bug' / 'dispatch'
            if dst.exists(): shutil.rmtree(dst)
            shutil.copytree(code / 'dispatch', dst, ignore=shutil.ignore_patterns('__pycache__'))
            shutil.copy2(scen, d / 'scene.txt')
            print(n, 'bug', run(eng, d / 'bug', d / 'scene.txt', d / 'bug.log'))
            continue
        who, idx, trig = MINES[n]
        mine = json.load(open(SEAL / who / '雷清单.json', encoding='utf-8'))['雷'][idx]
        d = WORK / n; d.mkdir(parents=True, exist_ok=True)
        for k in ('bug', 'clean'):
            dst = d / k / 'dispatch'
            if dst.exists(): shutil.rmtree(dst)
            shutil.copytree(SEAL / who / 'dispatch', dst, ignore=shutil.ignore_patterns('__pycache__'))
        for p in mine['拆除']:
            f = d / 'clean' / 'dispatch' / p['文件']
            t = f.read_text(encoding='utf-8')
            assert t.count(p['原文']) == 1, (n, p['文件'])
            f.write_text(t.replace(p['原文'], p['改成']), encoding='utf-8', newline='')
        shutil.copy2(SEAL / who / trig, d / 'scene.txt')
        for k in ('clean', 'bug'):
            print(n, k, run(eng, d / k, d / 'scene.txt', d / f'{k}.log'))
