"""冻结"写字楼的一天"隐藏场景库：python build.py   （种子开赛前定好，不对选手公开）"""
import sys
from pathlib import Path
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from gen_day import gen, KINDS  # noqa: E402

SEED = 'v3-20261207-隐藏'
PER_KIND = 20
out = HERE / '隐藏'
out.mkdir(exist_ok=True)
for k in KINDS:
    for i in range(PER_KIND):
        (out / f'{k}_{i:02d}.txt').write_text(gen(k, f'{SEED}-{i}'), encoding='utf-8')
print(f'写好 {len(KINDS) * PER_KIND} 个场景 → {out}')
