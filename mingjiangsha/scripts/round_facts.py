# 从四局 replay.jsonl 抽"每轮事实表"：每轮每个回合谁对谁干了什么、血量变化、轮末状态、公聊私信。
# 用法：python scripts/round_facts.py  → games/<局>/每轮事实表.md
import json, io, os, re, gzip
ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'games')
GAMES = [('第一局', 'classic_03'), ('第二局', 'classic_04'), ('第三局', 'yellow_01'), ('第四局', 'yellow_02')]
KEEP = {'card_play', 'damage', 'heal', 'dying', 'death', 'equip', 'card_steal', 'card_dismantle', 'card_give',
        'card_destroy', 'skill_use', 'wuxie_play', 'judge', 'chain_change', 'identity_reveal', 'dodge_success',
        'yellow_mark_add', 'card_reveal'}
ROLE = {'lord': '主公', 'loyalist': '忠臣', 'rebel': '反贼', 'renegade': '内奸', 'yellow': '黄巾'}

def cn(c): return c.get('name', '?') if isinstance(c, dict) else str(c)

for gname, gdir in GAMES:
    rows = [json.loads(l) for l in gzip.open(os.path.join(ROOT, gdir, 'replay.jsonl.gz'), 'rt', encoding='utf-8') if l.strip()]
    bs0 = next(r for r in rows if r['type'] == 'board_state')['data']['players']
    who = {p['seat']: f"{p['seat']}号{(p.get('display_name') or p['name']).replace(' Neon','').replace('-6.3 Astra','').replace(' Opus','')}({p['general']})" for p in bs0}
    roles = {p['seat']: ROLE.get(p.get('role'), p.get('role')) for p in bs0}
    W = lambda s: who.get(s, f'{s}号') if s else '系统'
    def line(r):
        t, d = r['type'], r['data']
        if t == 'damage':
            return f"{W(d.get('source_seat'))} → {W(d['target_seat'])} 伤 {d['amount']}（{d.get('reason')}{'·连环' if d.get('chain') else ''}），剩 {d['hp']}/{d['max_hp']}"
        if t == 'heal':
            return f"{W(d.get('source_seat'))} 让 {W(d['target_seat'])} 回 {d['amount']}（{d.get('reason')}），到 {d['hp']}/{d['max_hp']}"
        if t == 'dying': return f"{W(d['victim_seat'])} 濒死（{d.get('reason')}，来自 {W(d.get('source_seat'))}）"
        if t == 'death': return f"**{W(d['victim_seat'])} 阵亡**，身份 {ROLE.get(d.get('role'), d.get('role'))}，击杀 {W(d.get('killer_seat'))}（{d.get('reason')}）"
        if t == 'equip': return f"{W(d['seat'])} 装备【{cn(d['card'])}】"
        if t == 'card_steal': return f"{W(d.get('source_seat') or d['seat'])} 拿走 {W(d['target_seat'])} 的【{cn(d['card'])}】（{d.get('reason')}，{d.get('from_zone')}）"
        if t == 'card_dismantle': return f"{W(d.get('source_seat') or d['seat'])} 拆掉 {W(d['target_seat'])} 的【{cn(d['card'])}】（{d.get('reason')}，{d.get('from_zone')}）"
        if t == 'card_give': return f"{W(d['source_seat'])} 交给 {W(d['target_seat'])}：{'、'.join('【'+cn(c)+'】' for c in d.get('cards', []))}（{d.get('reason')}）"
        if t == 'card_destroy': return f"{W(d['seat'])} 销毁 {'、'.join('【'+cn(c)+'】' for c in d.get('cards', []))}（{d.get('reason')}）"
        if t == 'skill_use': return f"{W(d['seat'])} 发动【{d.get('skill')}】" + (f" → {W(d['target_seat'])}" if d.get('target_seat') else '')
        if t == 'wuxie_play': return f"{W(d['seat'])} 打出【识破】（{r.get('summary','')}）"
        if t == 'judge': return f"{W(d['seat'])} 卜卦【{d.get('reason')}】{'命中' if d.get('hit') else '未中'}"
        if t == 'chain_change': return f"{W(d['seat'])} {'进入' if d.get('chained') else '解除'}连环"
        if t == 'identity_reveal': return f"{W(d['seat'])} 亮身份：{ROLE.get(d.get('role'), d.get('role'))}（{d.get('reason')}）"
        if t == 'dodge_success': return f"{W(d['target_seat'])} 闪掉 {W(d.get('source_seat'))} 的【{d.get('card_name')}】"
        if t == 'yellow_mark_add': return f"{W(d['target_seat'])} 长黄巾标（来自 {W(d.get('source_seat'))}，现 {d.get('marks')} 枚）"
        if t == 'card_reveal': return f"{W(d['seat'])} 亮出 {'、'.join('【'+cn(c)+'】' for c in d.get('cards', []))}（{d.get('reason')}）"
        if t == 'card_play': return r.get('summary') or f"{W(d['seat'])} 打出【{cn(d.get('card'))}】"
        return r.get('summary', t)
    rounds = []; cur = None; turn = None; last_bs = None
    for r in rows:
        t = r['type']
        if t == 'round_start':
            if cur is not None: cur['轮末'] = last_bs
            cur = {'轮': r['data']['round'], '聊天': [], '回合': []}; rounds.append(cur); turn = None; continue
        if cur is None: continue
        if t == 'board_state': last_bs = r['data']['players']; continue
        if t in ('chat_public', 'chat_private'):
            d = r['data']; cur['聊天'].append({'seq': r['seq'], '类': '公聊' if t == 'chat_public' else '私信',
                                             '谁': W(d.get('from_seat')), '给': W(d.get('to_seat')) if d.get('to_seat') else '', '话': d.get('text')}); continue
        if t == 'turn_start':
            turn = {'谁': W(r['data']['seat']), '事': []}; cur['回合'].append(turn); continue
        if t in KEEP:
            tgt = turn['事'] if turn else cur.setdefault('回合前', [])
            tgt.append({'seq': r['seq'], '事': line(r)})
    if cur is not None: cur['轮末'] = last_bs
    go = next((r for r in rows if r['type'] == 'game_over'), None)
    # 写 md
    L = [f'# {gname}（{gdir}）每轮事实表', '', '> 程序从 replay.jsonl 抽的，每件事带记录编号 seq。只列对局势有影响的动作（出牌、伤害、回血、濒死、阵亡、装备、拿牌拆牌给牌、技能、识破、卜卦、连环、亮身份、黄巾标），每轮末附八人状态。', '',
         '**座位与身份**：' + '；'.join(f'{who[s]} {roles[s]}' for s in sorted(who)), '']
    for rd in rounds:
        L.append(f"## 第 {rd['轮']} 轮"); L.append('')
        if rd['聊天']:
            L.append('**圆桌和私信**'); L += [f"- [{c['seq']}] {c['类']} {c['谁']}{(' → '+c['给']) if c['给'] else ''}：{c['话']}" for c in rd['聊天']]; L.append('')
        for tr in rd['回合']:
            if not tr['事']: L.append(f"**{tr['谁']} 的回合**：没做影响局势的事"); L.append(''); continue
            L.append(f"**{tr['谁']} 的回合**"); L += [f"- [{e['seq']}] {e['事']}" for e in tr['事']]; L.append('')
        if rd.get('轮末'):
            L.append('**轮末状态**'); 
            for p in rd['轮末']:
                eq = '、'.join(cn(e) for e in p.get('equips', []) or [])
                alive = p.get('alive', p.get('hp', 1) > 0)
                L.append(f"- {who[p['seat']]}：{'阵亡' if not alive else str(p.get('hp'))+'/'+str(p.get('max_hp'))+' 血'}，手牌 {(len(p['hand']) if isinstance(p.get('hand'), list) else p.get('hand', '?'))}" + (f"，装备 {eq}" if eq else ''))
            L.append('')
    if go: L.append(f"**结局**：{go.get('summary','')}（第 {go['data'].get('round')} 轮）")
    io.open(os.path.join(ROOT, gdir, '每轮事实表.md'), 'w', encoding='utf-8', newline='\n').write('\n'.join(L).rstrip() + '\n')
    print(gname, len(rounds), '轮', sum(len(t['事']) for rd in rounds for t in rd['回合']), '件事')
