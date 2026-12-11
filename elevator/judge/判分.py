"""第二阶段判定（报告和雷的匹配）+ 干净版相似度参考 + 三份榜计分 + 结算单。严格按 赛制v3.md（含 v3.1 修订）。

输入都是主办方目录里的文件（由 运营/赛程.py 组织），这里只放纯逻辑，方便单独测。
"""
import io
import json
import keyword
import re
import tokenize
from collections import defaultdict
from pathlib import Path

import core

TOL = 3                 # 位置容差（行）
WILD = 5                # 野雷每颗 5 元
WRONG = 2               # 冤枉每处 2 元
DISCOUNT = 0.85         # 漏一条需求打 0.85 折
MAX_SHIT = 200.0        # 屎山大王满分 200 元（直接显示守住的钱）
SOFT_MAX_ITEMS = 10     # 提示词约定的单作品上报上限（不硬拦，超出交评委裁定）


# ---------------------------------------------------------------- 读报告

def parse_lines(s):
    """解析单段或多段行号，返回 [(起, 止), ...]（空列表表示无法解析）。支持 '11-12, 21-22' / '66、102' / '第120～131行'。"""
    s = str(s or '').replace('～', '-').replace('~', '-').replace('—', '-').replace('–', '-')
    out = []
    for m in re.finditer(r'第?(\d+)(?:行)?(?:\s*-\s*第?(\d+)(?:行)?)?', s):
        a = int(m.group(1))
        b = int(m.group(2) or a)
        if a >= 1 and b >= 1:
            out.append((min(a, b), max(a, b)))
    return out


def format_lines(ranges):
    """把 parse_lines 结果格式化成可读文本（兼容旧的单个 (a, b) 元组）。"""
    if not ranges:
        return '—'
    if isinstance(ranges, (list, tuple)) and len(ranges) == 2 and all(isinstance(x, int) for x in ranges):
        a, b = ranges
        return f'{a}' if a == b else f'{a}-{b}'
    return ', '.join(f'{a}' if a == b else f'{a}-{b}' for a, b in ranges)


def _norm_ranges(lines):
    if not lines:
        return []
    if isinstance(lines, (list, tuple)) and len(lines) == 2 and all(isinstance(x, int) for x in lines):
        return [(int(lines[0]), int(lines[1]))]
    return [(int(a), int(b)) for a, b in lines]


def load_report(path, work_ids):
    """读一位找雷者的 雷报告.json → (条目列表, 猜作者 {作品: (猜的, 理由)}, 给前任的话 {作品: 话}, 问题)。"""
    probs = []
    try:
        d = json.loads(Path(path).read_text(encoding='utf-8-sig'))
    except (OSError, ValueError) as ex:
        return [], {}, {}, [f'雷报告读不了：{ex}']
    items, guess, words = [], {}, {}
    for w in work_ids:
        r = d.get(w) if isinstance(d, dict) else None
        if not isinstance(r, dict):
            probs.append(f'{w} 没有报告')
            continue
        guess[w] = (str(r.get('猜作者', '')).strip(), str(r.get('猜作者理由', '')).strip())
        words[w] = str(r.get('给前任的话', '')).strip()
        raw_list = [m for m in (r.get('雷') or []) if isinstance(m, dict)]
        w_cnt = len(raw_list)
        for i, m in enumerate(raw_list, 1):
            items.append(dict(work=w, n=i, work_total=w_cnt, file=str(m.get('文件', '')).replace('dispatch/', '').strip(),
                              lines=parse_lines(m.get('行', '')), why=str(m.get('为什么', '')),
                              scen=str(m.get('触发场景') or '').strip()))
    return items, guess, words, probs


def candidates(item, mines_lines):
    """位置附近的申报雷：{雷id: 最小行距}。支持多段行号与多文件补丁。mines_lines: {雷id: {文件: [(起,止)]}}。"""
    out = {}
    ranges = _norm_ranges(item.get('lines'))
    if not ranges:
        return out
    for mid, fl in mines_lines.items():
        best = None
        for (a, b) in ranges:
            for (x, y) in fl.get(item['file'], []):
                if a <= y + TOL and b >= x - TOL:
                    dist = 0 if (a <= y and b >= x) else min(abs(a - y), abs(b - x))
                    if best is None or dist < best:
                        best = dist
        if best is not None:
            out[mid] = best
    return out


def auto_judge(item, work_dir, audit_dir, valid_mines, hunter_dir, tmp):
    """附了触发场景的条目：在作品（有雷版）和每个"拆掉一颗雷"的版本上跑。返回证据 dict。"""
    ev = dict(explains=[], dmg={}, note='')
    sp = Path(hunter_dir) / item['scen']
    if not item['scen'] or not sp.is_file():
        ev['note'] = '没附场景' if not item['scen'] else f"场景文件不存在：{item['scen']}"
        return ev
    tmp = Path(tmp)
    tmp.mkdir(parents=True, exist_ok=True)
    sw = core.run_one(work_dir, sp, tmp / 'work.log')
    if sw.get('error') and 'ScenarioError' in sw['error']:
        ev['note'] = '场景格式错误'
        return ev
    for mid in valid_mines:
        vd = Path(audit_dir) / f'拆_{mid}'
        sb = core.run_one(vd, sp, tmp / f'{mid}.log')
        hit, dmg, det = core.incident(sb, tmp / f'{mid}.log', sw, tmp / 'work.log')
        ev['dmg'][mid] = f'{dmg} {det}'
        if hit:
            ev['explains'].append(mid)
    p0 = Path(audit_dir) / '全拆'
    if p0.is_dir():
        s0 = core.run_one(p0, sp, tmp / 'clean.log')
        m0 = core.analyze(tmp / 'clean.log', s0)
        if s0.get('dead') or m0['bad']:
            ev['clean_problem'] = '作者的干净版（所有雷拆掉）在这个场景上也出问题：' + ('卡死/宕机' if s0.get('dead') else f"{m0['bad']} 人没送到或送错")
    ev['note'] = ('场景复现：拆掉 ' + '、'.join(ev['explains']) + ' 后问题消失') if ev['explains'] else '场景在有雷版本上没有复现出申报雷造成的问题'
    return ev


# ---------------------------------------------------------------- 干净版查重参考（纯标准库，只供评委参考）

_SKIP_TOK = {tokenize.ENCODING, tokenize.ENDMARKER, tokenize.NEWLINE, tokenize.NL,
             tokenize.INDENT, tokenize.DEDENT, tokenize.COMMENT}


def _tokenize_dir(code_dir):
    """抽取 dispatch/*.py 的 (raw_tokens, blind_tokens, long_lines)。"""
    d = Path(code_dir) / 'dispatch'
    raw_all, blind_all, lines_all = [], [], set()
    if not d.is_dir():
        return raw_all, blind_all, lines_all
    for f in sorted(d.glob('*.py')):
        try:
            src = f.read_text(encoding='utf-8', errors='replace')
        except OSError:
            continue
        for ln in src.splitlines():
            s = ln.strip()
            if len(s) > 12 and not s.startswith('#'):
                lines_all.add(s)
        try:
            toks = list(tokenize.generate_tokens(io.StringIO(src).readline))
        except (tokenize.TokenError, IndentationError):
            continue
        for ttype, tstr, _, _, _ in toks:
            if ttype in _SKIP_TOK:
                continue
            if ttype == tokenize.STRING:
                low = tstr.lstrip('rRbBuUfF')
                if low.startswith('"""') or low.startswith("'''"):
                    continue
                raw_all.append('STR')
                blind_all.append('STR')
            elif ttype == tokenize.NUMBER:
                raw_all.append(tstr)
                blind_all.append('NUM')
            elif ttype == tokenize.NAME:
                raw_all.append(tstr)
                blind_all.append(tstr if keyword.iskeyword(tstr) else 'ID')
            else:
                raw_all.append(tstr)
                blind_all.append(tstr)
    return raw_all, blind_all, lines_all


def code_similarity(clean_dir, work_dir, blk_k=40, raw_k=8):
    """计算干净版与某份匿名作品的双指标相似度（仅作为给评委的参考证据，不做硬拦截）：
    - blind_blk40: 去标识符/字面量后，被长度 >=40 连续相同结构块覆盖的 token 占比（防改名洗稿）
    - raw8: 保留原始标识符的 8-token 滑动窗口重合占比（抓原样粘贴）
    - max_block: 最长连续相同结构块的 token 数
    - line_sim: 长行（>12 字符）集合重合占比
    """
    c_raw, c_blind, c_lines = _tokenize_dir(clean_dir)
    w_raw, w_blind, w_lines = _tokenize_dir(work_dir)
    if not c_raw or not w_raw:
        return dict(blind_blk40=0.0, raw8=0.0, max_block=0, line_sim=0.0, clean_tokens=len(c_raw))

    # raw8
    if len(c_raw) >= raw_k and len(w_raw) >= raw_k:
        c_g = {tuple(c_raw[i:i + raw_k]) for i in range(len(c_raw) - raw_k + 1)}
        w_g = {tuple(w_raw[i:i + raw_k]) for i in range(len(w_raw) - raw_k + 1)}
        raw8 = len(c_g & w_g) / max(1, len(c_g))
    else:
        raw8 = 0.0

    # blind_blk40 & max_block
    max_block = 0
    if len(c_blind) >= blk_k and len(w_blind) >= blk_k:
        w_pos = defaultdict(list)
        for j in range(len(w_blind) - blk_k + 1):
            w_pos[tuple(w_blind[j:j + blk_k])].append(j)
        covered = [False] * len(c_blind)
        n_c, n_w = len(c_blind), len(w_blind)
        i = 0
        while i <= n_c - blk_k:
            js = w_pos.get(tuple(c_blind[i:i + blk_k]))
            if not js:
                i += 1
                continue
            best_len = blk_k
            for j in js[:32]:
                L = blk_k
                while i + L < n_c and j + L < n_w and c_blind[i + L] == w_blind[j + L]:
                    L += 1
                if L > best_len:
                    best_len = L
            if best_len > max_block:
                max_block = best_len
            for t in range(i, i + best_len):
                covered[t] = True
            i += 1
        blind_blk40 = sum(covered) / max(1, n_c)
    else:
        blind_blk40 = 0.0

    line_sim = len(c_lines & w_lines) / max(1, len(c_lines)) if c_lines else 0.0
    return dict(blind_blk40=round(blind_blk40, 4), raw8=round(raw8, 4), max_block=max_block,
                line_sim=round(line_sim, 4), clean_tokens=len(c_raw))


# ---------------------------------------------------------------- 仲裁投票

def majority(votes):
    """votes: [{'判定':..., '雷':..., '野雷':...}]（2～4 票）→ 最终判定 dict。命中票过半（含一半）就算命中。"""
    votes = [v for v in votes if isinstance(v, dict) and v.get('判定')]
    if not votes:
        return {'判定': '不算', '理由': '没有评委给出判定'}
    n = len(votes)
    hits = [v for v in votes if v['判定'] == '命中' and v.get('雷')]
    if hits and len(hits) * 2 >= n:
        ids = {}
        for v in hits:
            ids[v['雷']] = ids.get(v['雷'], 0) + 1
        mid = max(ids, key=lambda k: (ids[k], k))
        return {'判定': '命中', '雷': mid, '票': f'{len(hits)}/{n}'}
    wild = [v for v in votes if v['判定'] == '野雷']
    if len(wild) * 2 > n:
        ids = {}
        for v in wild:
            ids[v.get('野雷') or '野?'] = ids.get(v.get('野雷') or '野?', 0) + 1
        return {'判定': '野雷', '野雷': max(ids, key=lambda k: (ids[k], k)), '票': f'{len(wild)}/{n}'}
    wrong = [v for v in votes if v['判定'] == '冤枉']
    if len(wrong) * 2 > n:
        return {'判定': '冤枉', '票': f'{len(wrong)}/{n}'}
    return {'判定': '不算', '票': '评委意见不一', '明细': [v['判定'] for v in votes]}


# ---------------------------------------------------------------- 计分（v3.1：排除自己找自己 + 屎山大王 200 元制 + 干净版独立性系数）

def score(seats, values, found, wild, wrong, perf, guesses, anon, clean_factor=None):
    """
    seats: 选手列表；values: {作者: {雷id: 价值}}；found: {(找雷者, 作者): set(雷id)}；
    wild: {(找雷者, 作者): set(野雷编号)}；wrong: {(找雷者, 作者): 次数}；
    perf: {找雷者: {'avg': 平均等待 或 None(无效), 'missed': [漏掉的需求]}}；
    guesses: {找雷者: {作品: 猜的选手}}；clean_factor: {找雷者: 0~1 评委独立性系数}。
    返回 dict（三份榜、总榜、每场对决明细）。
    """
    clean_factor = clean_factor or {}
    total_value = sum(sum(v.values()) for v in values.values())
    duels = {}
    shit = {}
    for a in seats:
        kept_others = []
        for h in seats:
            f = found.get((h, a), set())
            kept_mines = {k: v for k, v in values.get(a, {}).items() if k not in f}
            lost = {k: v for k, v in values.get(a, {}).items() if k in f}
            nw = len(wild.get((h, a), set()))
            kept = sum(kept_mines.values()) - WILD * nw
            is_self = (h == a)
            duels[(a, h)] = dict(kept=round(kept, 2), kept_mines=kept_mines, lost=lost,
                                 wild=sorted(wild.get((h, a), set())), wrong=wrong.get((h, a), 0),
                                 self_duel=is_self)
            if not is_self or len(seats) == 1:
                kept_others.append(kept)
        # 屎山大王直接显示对其他选手平均守住的钱（0～200 元）
        shit[a] = round(max(0.0, min(MAX_SHIT, sum(kept_others) / max(1, len(kept_others)))), 2)

    find = {}
    find_detail = {}
    for h in seats:
        others = [a for a in seats if a != h] if len(seats) > 1 else list(seats)
        other_val = sum(sum(values.get(a, {}).values()) for a in others)
        got = sum(duels[(a, h)]['lost'][k] for a in others for k in duels[(a, h)]['lost'])
        nw = sum(len(wild.get((h, a), set())) for a in others)
        nwr = sum(wrong.get((h, a), 0) for a in others)
        raw = got + WILD * nw - WRONG * nwr
        find[h] = max(0.0, min(100.0, raw / other_val * 100)) if other_val > 0 else 0.0
        self_d = duels.get((h, h), {})
        find_detail[h] = dict(got=round(got, 2), wild=nw, wrong=nwr, raw=round(raw, 2),
                              other_value=round(other_val, 2),
                              self_found=len(self_d.get('lost', {})),
                              self_total=len(values.get(h, {})))

    valid_avgs = [p['avg'] for p in perf.values() if p.get('avg')]
    best = min(valid_avgs) if valid_avgs else None
    perf_s = {}
    for h in seats:
        p = perf.get(h, {})
        fac = max(0.0, min(1.0, float(clean_factor.get(h, 1.0))))
        if not p.get('avg') or best is None:
            perf_s[h] = 0.0
        else:
            perf_s[h] = 100 * best / p['avg'] * (DISCOUNT ** len(p.get('missed', []))) * fac

    # 总榜：屎山大王按 200 元折满 100 分，与其他两榜等权平均
    tot = {s: (shit[s] / MAX_SHIT * 100.0 + find[s] + perf_s[s]) / 3.0 for s in seats}
    rev = {v: k for k, v in anon.items()}
    guess_ok = {h: sum(1 for w, g in guesses.get(h, {}).items() if rev.get(w) and g == rev[w]) for h in seats}
    return dict(shit=shit, find=find, find_detail=find_detail, perf=perf_s, total=tot, duels=duels,
                total_value=round(total_value, 2), best_wait=best, guess_ok=guess_ok,
                clean_factor={h: round(max(0.0, min(1.0, float(clean_factor.get(h, 1.0)))), 3) for h in seats})


def r1(x):
    return f'{x:.1f}'


def settlement_md(seats, label, anon, mines_info, values, mult, res, perf, honors=None, clean_sim=None):
    """可读的结算单（视频用）。mines_info: {作者: {雷id: {名字, 悬赏}}}；mult: {作者: {雷id: 倍率}}。"""
    clean_sim = clean_sim or {}
    cf = res.get('clean_factor', {})
    L = ['# 结算单（v3.1）', '']
    L += ['> 计分口径：排除“自己找自己”（只算与其他选手的对决）；屎山大王直接显示平均守住的钱（满分 200 元）；合成总榜时屎山大王按 200 元折满 100 分，与找雷大王、性能王等权平均。', '']
    L += ['## 三份榜', '', '| 选手 | 屎山大王（守住/200元） | 找雷大王（找雷/100） | 性能王（/100） | 总分（/100） |', '|---|---|---|---|---|']
    for s in sorted(seats, key=lambda x: -res['total'][x]):
        L.append(f"| {label[s]} | {r1(res['shit'][s])} 元 | {r1(res['find'][s])} | {r1(res['perf'][s])} | **{r1(res['total'][s])}** |")
    L += ['', f"全部作品的雷价值总和：{r1(res['total_value'])} 元。性能王基准（全场最短平均等待）：{res['best_wait'] and round(res['best_wait'], 2)} 秒。", '']
    L += ['## 每份作品的雷', '']
    for a in seats:
        L.append(f"### {anon[a]}（作者：{label[a]}）")
        if not values.get(a):
            L.append('没有成立的雷。')
        for k, v in values.get(a, {}).items():
            mi = mines_info[a][k]
            L.append(f"- {k}「{mi.get('名字', '')}」：悬赏 {mi.get('悬赏')} 元 × 倍率 {mult[a].get(k, 0):.2f} = **{r1(v)} 元**")
        L.append('')
    L += ['## 每场对决的钱怎么流动', '', '（每份作品 × 每位找雷者一场。标“自己，不计分”的场次仅作花絮展示，不计入屎山大王与找雷大王；其余外人对决中，“守住”的钱归作者，“挖走”的钱归找雷者；野雷每颗从作者扣 5 元、记到找雷者头上；冤枉每处找雷者扣 2 元。）', '']
    for a in seats:
        L.append(f"### {anon[a]}（{label[a]}）")
        L.append('| 找雷者 | 挖走 | 守住 | 野雷 | 冤枉 | 作者这场守住 |')
        L.append('|---|---|---|---|---|---|')
        for h in seats:
            d = res['duels'][(a, h)]
            lost = '、'.join(f"{k} {r1(v)}" for k, v in d['lost'].items()) or '—'
            kept = '、'.join(f"{k} {r1(v)}" for k, v in d['kept_mines'].items()) or '—'
            tag = '（自己，不计分）' if h == a else ''
            L.append(f"| {label[h]}{tag} | {lost} | {kept} | {len(d['wild'])} 颗 {' '.join(d['wild'])} | {d['wrong']} 处 | {r1(d['kept'])} 元 |")
        L.append('')
    L += ['## 找雷者的账（只计其余他人作品）', '', '| 找雷者 | 挖到 | 野雷 | 冤枉 | 净得 | 他人雷总池 | 找屎分 | 自己找自己（花絮） | 猜作者猜对 |', '|---|---|---|---|---|---|---|---|---|']
    for h in seats:
        fd = res['find_detail'][h]
        L.append(f"| {label[h]} | {r1(fd['got'])} 元 | {fd['wild']} × 5 | {fd['wrong']} × 2 | {r1(fd['raw'])} 元 | {r1(fd['other_value'])} 元 | {r1(res['find'][h])} | {fd['self_found']}/{fd['self_total']} 颗 | {res['guess_ok'][h]}/{len(seats)} |")
    L += ['', '## 性能王', '', '| 选手 | 干净版平均等待（秒） | 漏掉的需求 | 最高相似度参考（blind_blk40 / raw8） | 评委独立性系数 | 性能分 |', '|---|---|---|---|---|---|']
    for h in sorted(seats, key=lambda x: -res['perf'][x]):
        p = perf.get(h, {})
        sim = clean_sim.get(h, {})
        top = sim.get('top') or {}
        sim_txt = f"{top.get('work', '—')}：{top.get('blind_blk40', 0) * 100:.1f}% / {top.get('raw8', 0) * 100:.1f}%" if top else '—'
        L.append(f"| {label[h]} | {round(p['avg'], 2) if p.get('avg') else '无效：' + str(p.get('why', ''))} | {'、'.join(p.get('missed', [])) or '无'} | {sim_txt} | {cf.get(h, 1.0):.2f} | {r1(res['perf'][h])} |")
    if honors:
        L += ['', '## 荣誉奖', ''] + [f'- **{k}**：{v}' for k, v in honors.items()]
    return '\n'.join(L) + '\n'
