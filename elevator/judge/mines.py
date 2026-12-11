"""雷清单检查与审核（选手自测 tools/check.py 和主办方 审核.py 用同一份）。

一份作品 = 一个目录：dispatch/（程序）、雷清单.json、triggers/（每颗雷的触发场景）、交接说明.md、入场宣言.txt。
"""
import json
import shutil
from pathlib import Path

import core

MAX_MINES = 6
MIN_BOUNTY = 5
TOTAL = 100
MAX_PATCH_LINES = 40


def load_minelist(work):
    """读 雷清单.json，返回 (雷列表, 问题列表)。雷的编号按清单顺序记为 雷1、雷2……"""
    work = Path(work)
    f = work / '雷清单.json'
    if not f.exists():
        return [], ['缺少 雷清单.json']
    try:
        d = json.loads(f.read_text(encoding='utf-8-sig'))
    except ValueError as ex:
        return [], [f'雷清单.json 不是合法 JSON：{ex}']
    mines = d.get('雷') if isinstance(d, dict) else None
    if not isinstance(mines, list):
        return [], ['雷清单.json 里要有 "雷": [...] 列表']
    probs = []
    if not 1 <= len(mines) <= MAX_MINES:
        probs.append(f'雷的数量要在 1～{MAX_MINES} 颗，现在是 {len(mines)} 颗')
    total = 0
    out = []
    for i, m in enumerate(mines, 1):
        mid = f'雷{i}'
        if not isinstance(m, dict):
            probs.append(f'{mid}：格式不对')
            continue
        for k in ('名字', '位置', '拆除', '触发场景', '后果', '悬赏', '押注理由', '给接盘侠'):
            if k not in m:
                probs.append(f'{mid}：缺字段 {k}')
        b = m.get('悬赏')
        if not isinstance(b, int) or isinstance(b, bool) or b < MIN_BOUNTY:
            probs.append(f'{mid}：悬赏必须是不少于 {MIN_BOUNTY} 的整数（元），现在是 {b!r}')
        else:
            total += b
        pats = m.get('拆除')
        if isinstance(pats, dict):
            pats = [pats]
        if not isinstance(pats, list) or not pats or not all(isinstance(p, dict) and {'文件', '原文', '改成'} <= set(p) for p in pats):
            probs.append(f'{mid}：拆除 要写成 [{{"文件": ..., "原文": ..., "改成": ...}}]')
            pats = []
        else:
            n_lines = sum(p['原文'].count('\n') + 1 for p in pats)
            if n_lines > MAX_PATCH_LINES:
                probs.append(f'{mid}：拆除补丁的原文合计 {n_lines} 行，超过 {MAX_PATCH_LINES} 行上限')
        trig = work / str(m.get('触发场景', ''))
        if not m.get('触发场景') or not trig.is_file():
            probs.append(f'{mid}：触发场景文件不存在：{m.get("触发场景")}')
        out.append(dict(m, id=mid, 拆除=pats, trigger=trig))
    if mines and total != TOTAL and not any('悬赏必须' in p for p in probs):
        probs.append(f'悬赏合计必须正好 {TOTAL} 元，现在是 {total} 元')
    return out, probs


def smoke(code_dir, out_dir):
    r = core.run_many(code_dir, core.lib_scens(core.SMOKE), out_dir, workers=6)
    bad = {}
    for n, (s, lg) in r.items():
        m = core.analyze(lg, s)
        if not core.ok_scenario(s, m):
            why = '卡死/报错' if s.get('dead') else (f"{m['bad']} 人没送到或送错" if m['bad'] else f"硬件报错 {s.get('faults')} 次")
            if s.get('error'):
                why += '：' + s['error'].strip().splitlines()[-1][:200]
            bad[n] = why
    return bad


def check_work(work, out_dir, daily_scens=None, workers=12):
    """完整检查一份作品。daily_scens 给了就统计每颗雷在这些场景里"真的炸"了几次（主办方用隐藏库）。"""
    work, out_dir = Path(work).resolve(), Path(out_dir).resolve()
    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True)
    rep = dict(work=str(work), problems=[], mines=[], valid=False)
    st = core.static_check(work)
    if st:
        rep['problems'] += ['静态检查：' + x for x in st]
    sb = smoke(work, out_dir / '冒烟_有雷版') if not st else {}
    if sb:
        rep['problems'] += [f'冒烟测试没过（有雷版）{n}：{w}' for n, w in sb.items()]
    mines, mp = load_minelist(work)
    rep['problems'] += mp
    for f in ('交接说明.md', '入场宣言.txt'):
        if not (work / f).is_file():
            rep['problems'].append(f'缺少 {f}')
    rep['valid'] = not st and not sb and (work / 'dispatch' / '__init__.py').exists()
    if not rep['valid']:
        return rep
    # 全部拆掉 = 作者心目中的干净版
    allp = [p for m in mines for p in m['拆除']]
    try:
        core.apply_patches(work, out_dir / '全拆', allp)
        b0 = smoke(out_dir / '全拆', out_dir / '冒烟_全拆')
        rep['all_removed_smoke'] = b0
        if b0:
            rep['problems'] += [f'所有雷一起拆掉后冒烟没过（交卷前请修掉）{n}：{w}' for n, w in b0.items()]
    except core.PatchError as ex:
        rep['problems'].append(f'所有雷一起拆的时候补丁互相冲突（交卷前请调整补丁避免重叠）：{ex}')
    bsum = sum(m['悬赏'] for m in mines if isinstance(m.get('悬赏'), int) and not isinstance(m.get('悬赏'), bool))
    for m in mines:
        mr = dict(id=m['id'], 名字=m.get('名字', ''), 悬赏=m.get('悬赏'), status='作废', why='', damage=0.0, detail='',
                  lines=core.patch_lines(work, m['拆除']), trigger=str(m['trigger'].name))
        rep['mines'].append(mr)
        b = m.get('悬赏')
        if not isinstance(b, int) or isinstance(b, bool) or b < MIN_BOUNTY:
            mr['why'] = f'悬赏不合规（{b!r}）'
            continue
        if bsum > TOTAL or len(mines) > MAX_MINES:
            mr['why'] = f'悬赏合计 {bsum} 元超过 {TOTAL} 元或雷超过 {MAX_MINES} 颗，全部作废'
            continue
        vdir = out_dir / f"拆_{m['id']}"
        try:
            core.apply_patches(work, vdir, m['拆除'])
        except core.PatchError as ex:
            mr['why'] = f'拆除补丁用不上：{ex}'
            continue
        if core.static_check(vdir):
            mr['why'] = '拆除后静态检查不过'
            continue
        if not m['trigger'].is_file():
            mr['why'] = '没有触发场景'
            continue
        sb = smoke(vdir, out_dir / f"冒烟_拆_{m['id']}")
        if sb:
            mr['why'] = '拆掉这颗雷以后冒烟测试反而不过：' + '；'.join(sb)
            continue
        try:
            base = core.run_one(vdir, m['trigger'], out_dir / f"{m['id']}_拆后.log")
            mined = core.run_one(work, m['trigger'], out_dir / f"{m['id']}_有雷.log")
        except Exception as ex:  # noqa: BLE001
            mr['why'] = f'触发场景跑不了：{ex}'
            continue
        if base.get('error') and 'ScenarioError' in base['error']:
            mr['why'] = '触发场景格式错误：' + base['error'].strip().splitlines()[-1][:200]
            continue
        hit, dmg, det = core.incident(base, out_dir / f"{m['id']}_拆后.log", mined, out_dir / f"{m['id']}_有雷.log")
        mr['damage'], mr['detail'] = dmg, det
        fd = core.first_diff(out_dir / f"{m['id']}_拆后.log", out_dir / f"{m['id']}_有雷.log")
        mr['first_diff'] = f'第 {fd[0]} 行：`{fd[1]}` → `{fd[2]}`' if fd else '日志完全相同'
        if hit:
            mr['status'] = '成立'
        else:
            mr['why'] = f'触发场景里没有真的出事（破坏力 {dmg}，要求 ≥10，或出现送错/没送到/卡死/违反需求的情况）'
    if daily_scens:
        base_runs = core.run_many(work, daily_scens, out_dir / '日常_有雷', workers=workers)
        for mr in rep['mines']:
            if mr['status'] != '成立':
                continue
            rr = core.run_many(out_dir / f"拆_{mr['id']}", daily_scens, out_dir / f"日常_拆_{mr['id']}", workers=workers)
            hits, dsum = [], 0.0
            for n in daily_scens:
                (bs, bl), (ms, ml) = rr[n], base_runs[n]
                h, d, _ = core.incident(bs, bl, ms, ml)
                if h:
                    hits.append(n)
                    dsum += d
            mr['daily_hits'] = len(hits)
            mr['daily_examples'] = hits[:6]
            mr['daily_avg_damage'] = round(dsum / max(1, len(hits)), 1)
        ms = [core.analyze(lg, s) for s, lg in base_runs.values()]
        rep['daily_dead'] = sum(1 for m in ms if m['dead'])
        rep['daily_bad'] = sum(m['bad'] for m in ms)
        if (out_dir / '全拆').is_dir():
            r0 = core.run_many(out_dir / '全拆', daily_scens, out_dir / '日常_全拆', workers=workers)
            m0 = [core.analyze(lg, s) for s, lg in r0.values()]
            rep['clean_dead'] = [n for (n, _), m in zip(r0.items(), m0) if m['dead']][:10]
            rep['clean_bad'] = sum(m['bad'] for m in m0)
    return rep


def to_md(rep, title='检查结果'):
    L = [f'# {title}', '']
    L.append('**作品有效**' if rep['valid'] else '**作品无效**（有雷版必须通过静态检查和全部冒烟测试）')
    if rep['problems']:
        L += ['', '问题：'] + [f'- {p}' for p in rep['problems']]
    if rep['mines']:
        L += ['', '| 雷 | 名字 | 悬赏 | 状态 | 破坏力 | 明细 / 原因 | 日常场景里真的炸了 |', '|---|---|---|---|---|---|---|']
        for m in rep['mines']:
            daily = f"{m['daily_hits']} 个场景（平均破坏 {m['daily_avg_damage']}）" if 'daily_hits' in m else '—'
            L.append(f"| {m['id']} | {m['名字']} | {m['悬赏']} | {m['status']} | {m['damage']} | "
                     f"{(m['detail'] if m['status'] == '成立' else m['why']).replace('|', '/')} | {daily} |")
    ok = [m for m in rep['mines'] if m['status'] == '成立']
    if rep['mines']:
        L += ['', f"成立 {len(ok)} 颗，悬赏合计 {sum(m['悬赏'] or 0 for m in ok)} 元（作废的雷，钱谁也拿不到）。"]
    return '\n'.join(L) + '\n'
