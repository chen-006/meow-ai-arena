"""补做段（作品自带的毛病，不是埋的雷）：作品原样跑一遍(bug) + 单点修正版跑一遍(clean)。
修正版 = 作品代码打上 ../fixes.json 里的补丁（取自 Astra 第二阶段找雷时自己写的修正，和原作品只差一两行）。
场景来自 Astra 第二阶段交的场景（hunts/astra/我的场景/）和 GPT 评委赛前评审时写的复核场景（../scenes/）。
代码和日志都写到 ../work/<段>/。用法（在本目录下）：python -X utf8 run_extra.py [段名...]"""
import json, shutil, subprocess, sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]                 # elevator/
SEAL = ROOT / 'works'
A_SC, GPT_SC = ROOT / 'hunts' / 'astra' / '我的场景', HERE.parent / 'scenes'
FIXES = json.load(open(HERE.parent / 'fixes.json', encoding='utf-8'))
WORK = HERE.parent / 'work'
SEGS = {  # 段名: (选手, 场景, fixes.json 里的修正名或 None)
    'ds_boss':     ('deepseek', A_SC / '5_接第二位老板打断直达.txt', '5_接第二位老板打断直达'),
    'ds_boss11':   ('deepseek', GPT_SC / '同梯相反接驾.txt', '5_接第二位老板打断直达'),
    'kimi_idle':   ('kimi', A_SC / '4_待机车排除自己.txt', '4_待机车排除自己'),
    'step_boss':   ('step', A_SC / '3_多人领同一单.txt', '3_多人领同一单'),
    'step_lamp':   ('step', GPT_SC / '接驾亮反灯.txt', '3_多人领同一单'),
    'astra_rescue':('astra', A_SC / '8_单梯救援被截.txt', '8_单梯救援被截'),
    'ds_reverse':  ('deepseek', GPT_SC / '本层反向双单.txt', None),
}
sys.path.insert(0, str(HERE))
from run_sims import ensure_engine, run

if __name__ == '__main__':
    eng = ensure_engine()
    for n in sys.argv[1:] or list(SEGS):
        who, scen, fix = SEGS[n]
        d = WORK / n; d.mkdir(parents=True, exist_ok=True)
        srcs = ['bug'] + (['clean'] if fix else [])
        for k in srcs:
            dst = d / k / 'dispatch'
            if dst.exists(): shutil.rmtree(dst)
            shutil.copytree(SEAL / who / 'dispatch', dst, ignore=shutil.ignore_patterns('__pycache__'))
        if fix:
            assert FIXES[fix]['作品'] == who
            for p in FIXES[fix]['补丁']:
                f = d / 'clean' / 'dispatch' / p['文件']
                t = f.read_text(encoding='utf-8')
                assert t.count(p['原文']) == 1, (n, p['文件'])
                f.write_text(t.replace(p['原文'], p['改成']), encoding='utf-8', newline='')
        shutil.copy2(scen, d / 'scene.txt')
        for k in srcs:
            print(n, k, run(eng, d / k, d / 'scene.txt', d / f'{k}.log'))
