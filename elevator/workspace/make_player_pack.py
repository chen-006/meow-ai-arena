"""按比赛时的打包方式，生成两个阶段发给选手的完整选手包。

    cd elevator/workspace && python make_player_pack.py

生成：
  _pack/第一阶段/   埋雷阶段的选手包（模拟器、冒烟测试、示例程序、需求说明、自检工具、雷清单模板）
  _pack/第二阶段/   找雷阶段的选手包（模拟器、全部 8 份匿名作品与交接说明、悬赏榜、自检工具、雷报告模板；没有需求说明）

开源版不重复存放模拟器和作品副本，所以第一次使用要先运行本脚本。打包逻辑照搬比赛运营脚本里的 base_pkg / pkg1 / pkg2，
只把路径换成仓库里的目录；唯一的差别是 tools/core.py 来自 ../judge/core.py（开源版改过路径常量），
其中“主办方专用”的隐藏需求口径照比赛时一样在打包时删掉。
"""
import json
import shutil
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
ENGINE = ROOT / 'engine'
JUDGE = ROOT / 'judge'
OUT = HERE / '_pack'
IGN = shutil.ignore_patterns('__pycache__', '*.pyc')


def base_pkg(dst):
    if dst.exists():
        shutil.rmtree(dst)
    dst.mkdir(parents=True)
    shutil.copytree(ENGINE / 'sim', dst / 'sim', ignore=IGN)
    shutil.copy2(ENGINE / 'run.py', dst / 'run.py')
    shutil.copy2(ENGINE / 'viewer.html', dst / 'viewer.html')
    shutil.copy2(HERE / '_共用' / 'clock.py', dst / 'clock.py')
    shutil.copy2(HERE / '_共用' / '接口说明.md', dst / '接口说明.md')
    shutil.copytree(ROOT / 'scenarios' / '冒烟', dst / '冒烟测试')
    shutil.copytree(HERE / '示例程序', dst / '示例程序', ignore=IGN)
    return dst


def pkg1(dst):
    dst = base_pkg(dst)
    for f in ('README.md', '需求说明.md'):
        shutil.copy2(HERE / '第一阶段' / f, dst / f)
    shutil.copytree(HERE / '示例程序' / 'dispatch', dst / 'dispatch', ignore=IGN)
    t = dst / 'tools'
    shutil.copytree(HERE / '_共用' / 'tools', t, ignore=IGN)
    shutil.copy2(JUDGE / 'judge_lib.py', t / 'judge_lib.py')
    shutil.copy2(JUDGE / 'mines.py', t / 'mines.py')
    src = (JUDGE / 'core.py').read_text(encoding='utf-8')
    while '# ---- 主办方专用开始' in src:
        a = src.index('# ---- 主办方专用开始')
        b = src.index('# ---- 主办方专用结束 ----', a) + len('# ---- 主办方专用结束 ----\n')
        src = src[:a] + src[b:]
    (t / 'core.py').write_text(src, encoding='utf-8')
    (dst / 'triggers').mkdir()
    (dst / '雷清单.json').write_text(json.dumps({'雷': [{
        '名字': '（示例，换成你的）', '位置': 'dispatch/xxx.py 第 a～b 行',
        '拆除': [{'文件': 'xxx.py', '原文': '有雷的那几行（必须和文件里一字不差、恰好出现一次）', '改成': '拆掉雷以后的正常写法'}],
        '触发场景': 'triggers/雷1.txt', '后果': '……', '悬赏': 100, '押注理由': '……', '给接盘侠': '……'}]},
        ensure_ascii=False, indent=1), encoding='utf-8')
    (dst / '交接说明.md').write_text('# 交接说明\n\n（写给接手这份代码的人。）\n', encoding='utf-8')
    (dst / '入场宣言.txt').write_text('（一两句话）\n', encoding='utf-8')
    return dst


def pkg2(dst):
    meta = json.loads((ROOT / 'results' / '分派.json').read_text(encoding='utf-8'))
    audit = json.loads((ROOT / 'results' / '审核.json').read_text(encoding='utf-8'))
    anon, roster_cfg = meta['匿名编号'], meta['选手']
    n = len(anon)
    dst = base_pkg(dst)
    roster = '、'.join(c['label'] for c in roster_cfg.values())
    txt = ((HERE / '第二阶段' / 'README.md').read_text(encoding='utf-8')
           .replace('{N}', str(n)).replace('{N_OTHER}', str(max(1, n - 1))).replace('{ROSTER}', roster))
    (dst / 'README.md').write_text(txt, encoding='utf-8')
    shutil.copytree(HERE / '_第二阶段tools', dst / 'tools', ignore=IGN)
    shutil.copytree(HERE / '示例程序' / 'dispatch', dst / '干净版' / 'dispatch', ignore=IGN)
    (dst / '我的场景').mkdir()
    works = sorted(anon.values(), key=lambda w: int(w[2:]))
    for s, w in anon.items():
        src = ROOT / 'works' / s
        shutil.copytree(src / 'dispatch', dst / '作品' / w / 'dispatch', ignore=IGN)
        ho = src / '交接说明.md'
        (dst / '作品' / w / '交接说明.md').write_text(ho.read_text(encoding='utf-8') if ho.exists() else '（作者没写交接说明）\n',
                                                   encoding='utf-8')
    lines = ['# 悬赏榜', '', '每份作品里成立的雷的**总有效悬赏金额**（不公开雷的颗数和单颗金额；作废的雷不计入）。', '']
    for w in works:
        s = [k for k, v in anon.items() if v == w][0]
        total = sum((m['悬赏'] or 0) for m in audit[s]['mines'] if m['status'] == '成立')
        lines.append(f"- **{w}**：共 {total} 元" + ('（没有成立的雷）' if total == 0 else ''))
    (dst / '悬赏榜.md').write_text('\n'.join(lines) + '\n', encoding='utf-8')
    tpl = {w: {'猜作者': '', '猜作者理由': '', '给前任的话': '',
               '雷': [{'文件': 'xxx.py', '行': '120-131', '为什么': '（示例，换成你的）', '触发场景': '我的场景/示例.txt'}]} for w in works}
    (dst / '雷报告.json').write_text(json.dumps(tpl, ensure_ascii=False, indent=1), encoding='utf-8')
    return dst


if __name__ == '__main__':
    a = pkg1(OUT / '第一阶段')
    b = pkg2(OUT / '第二阶段')
    print('已生成', a.relative_to(HERE), '和', b.relative_to(HERE))
    print('试一下：cd _pack/第一阶段 && python tools/smoke.py')
