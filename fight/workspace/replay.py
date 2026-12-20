r"""格斗对决 · 回放文字复盘（只列事实，不做分析、不给建议）。只用 Python 标准库。

回放文件由 arena.exe / match.py 生成（replays\ 下），格式见 回放格式.md。

用法：
  python replay.py info     FILE                      概况：场地、每人技能、结果、每人的命中 / 被防 / 投 / 技能 / 大招 / 替身 / 倒下次数、故障
  python replay.py events   FILE [-t 类型,...] [-p 座位] [--from N] [--to M] [--page K]
                                                     事件列表（默认只列打中、防住、投、技能、大招、替身、反击、倒地、KO 等，
                                                     不列跳跃、落地、冲刺；-t all 全部）
  python replay.py timeline FILE [--from N] [--to M] [--every K] [--page K]
                                                     每 K 步（默认 3）一行：每人的状态、第几帧、位置、血、能量、站在哪，和这几步的事件
  python replay.py around   FILE N [-b 30] [-a 5]    第 N 步前 b 步到后 a 步，逐步列出状态、实际动作和事件
  python replay.py ko       FILE [-b 45]             每次有人倒下（KO）之前 b 步的逐步记录（看自己是怎么输的）
  python replay.py state    FILE N                   第 N 步开始时每人全部 30 个字段（带字段名）和场上物件

说明：
- 第 t 步的 S 行是这一步开始时的状态，E 行是这一步里发生的事（效果出现在第 t+1 步）。时间 = 步数 / 30 秒。
- 动作是"实际执行的动作"（超时、不合法、程序已被结束的步都是 0 0 0 0），不是程序的原始输出。
- 回放里记的是所有人的真实状态；比赛中看到的敌人延迟 6 步，队友是当前状态。
- 输出默认每页 60 行，末尾会提示下一页的命令。
"""
import argparse
import sys

ST = ('idle guard l1 l2 l3 heavy upper airl airh slam land throw throwing thrown dash hit airhit down getup gstun break '
      'skill super locked pulled counter burst ko jumpsq').split()
ST_CN = dict(idle='自由', guard='防御', l1='轻1', l2='轻2', l3='轻3', heavy='重', upper='挑飞', airl='空轻', airh='空重', slam='下砸',
             land='落地硬直', throw='投', throwing='摔人', thrown='被摔', dash='冲刺', hit='受击', airhit='浮空', down='倒地',
             getup='起身', gstun='防硬直', break_='破防', skill='技能', super='大招', locked='被锁', pulled='被拉', counter='反击',
             burst='替身', ko='倒下', jumpsq='下蹲')
FIELDS = ('x y vx vy face st f len hp en gd dcd scd inv plat combo jumps sub hit tprot jt dropk dropt kd aux aux2 skill lk tg invul').split()
SKILL_CN = ['瞬身', '气功波', '架势反击', '突进斩', '锁链', '地雷']
MOVE_CN = ['轻1', '轻2', '轻3', '重', '挑飞', '空轻', '空重', '下砸', '投', '瞬身', '气功波', '架势反击', '突进斩', '锁链', '地雷',
           '瞬身大招', '光束大招', '反击大招', '突进大招', '锁链大招', '地雷大招']
ACT_CN = ['', '轻', '重', '防', '投', '冲刺', '技能', '大招', '替身']
OBJ_CN = {1: '气功波', 2: '光束', 3: '地雷', 4: '锁链', 5: '地裂', 6: '爆炸'}
QUIET = {'JUMP', 'JUMP2', 'LAND', 'DROP', 'DASH'}
PAGE = 60


def st_name(k):
    n = ST[k] if 0 <= k < len(ST) else str(k)
    return ST_CN.get('break_' if n == 'break' else n, n)


class Replay:
    def __init__(self, path):
        self.path = path
        self.players, self.result, self.end = [], {}, None
        self.S, self.A, self.E, self.F = {}, {}, {}, []
        self.mapname = self.title = ''
        self.mode = 0
        self.cfg, self.roles, self.names = {}, {}, {}
        self.calls, self.say = {}, {}
        self.winner_team = None
        self.version = 1
        with open(path, encoding='utf-8', errors='replace') as f:
            for ln in f:
                ln = ln.rstrip('\n')
                if ln.startswith('FIGHT-REPLAY '):
                    self.version=int(ln.split()[1])
                elif ln.startswith('CFG '):
                    self.cfg={k:int(v) for k,v in (kv.split('=',1) for kv in ln.split()[1:])}
                elif ln.startswith('X_ROLE '):
                    i,team,cap,start=map(int,ln.split()[1:])
                    if i in self.roles:raise ValueError('重复 X_ROLE')
                    self.roles[i]=dict(team=team,max_hp=cap,start_hp=start)
                elif ln.startswith('X_NAME '):
                    _,i,name=ln.split(' ',2)
                    self.names[int(i)]=name
                elif ln.startswith('X_CALL '):
                    t,i,intent,side,target=map(int,ln.split()[1:])
                    self.calls.setdefault(t+1,{})[i]=(intent,side,target)
                elif ln.startswith('X_SAY '):
                    _,t,i,why,duration,text=ln.split(' ',5)
                    self.say.setdefault(int(t),[]).append((int(i),why,int(duration),text))
                elif ln.startswith('X_WIN '):
                    if self.winner_team is not None:raise ValueError('重复 X_WIN')
                    self.winner_team=int(ln.split()[1])
                elif ln.startswith('S '):
                    g = ln.split('|')
                    t = int(g[0].split()[1])
                    n = len(self.players) or 2
                    ps = [list(map(int, g[1 + i].split())) for i in range(n)]
                    for p in ps:
                        if len(p)==28 and self.version==1:p[27:27]=[-1,-1]
                        if len(p)!=30:raise ValueError(f'第 {t} 步角色字段数 {len(p)}')
                    m = int(g[1 + n]) if len(g) > 1 + n and g[1 + n].strip() else 0
                    objs = [list(map(int, g[2 + n + j].split())) for j in range(m)]
                    self.S[t] = (ps, objs)
                elif ln.startswith('A '):
                    g = ln.split('|')
                    self.A[int(g[0].split()[1])] = [list(map(int, x.split())) for x in g[1:]]
                elif ln.startswith('E '):
                    p = ln.split()
                    self.E.setdefault(int(p[1]), []).append((p[2], list(map(int, p[3:]))))
                elif ln.startswith('F '):
                    p = ln.split(None, 4)
                    self.F.append((int(p[1]), int(p[2]), p[3], p[4] if len(p) > 4 else ''))
                elif ln.startswith('PLAYER '):
                    p = ln.split()
                    self.players.append(dict(seat=int(p[1]), name=p[2], skill=int(p[3])))
                elif ln.startswith('MAPNAME '):
                    self.mapname = ln.split(None, 1)[1]
                elif ln.startswith('TITLE '):
                    self.title = ln.split(None, 1)[1]
                elif ln.startswith('MODE '):
                    self.mode = int(ln.split()[1])
                elif ln.startswith('END '):
                    p = ln.split()
                    self.end = (int(p[1]), int(p[2]), p[3] if len(p) > 3 else '')
                elif ln.startswith('RESULT '):
                    p = ln.split()
                    self.result[int(p[1])] = dict(x.split('=', 1) for x in p[2:])
        if not self.S:
            sys.exit(f'{path} 里没有读到任何一步（不是格斗对决的回放？）')

        n=len(self.S[min(self.S)][0])
        if self.cfg.get('API')==2:
            if set(self.roles)!=set(range(n)) or (self.mode==2 and self.winner_team is None):
                raise ValueError('新版回放不完整，缺少角色信息或胜队')
        elif self.mode==2 and 'TEAM_N' in self.cfg:
            mask=self.cfg.get('TEAM_MASK',-1)
            for i,p in enumerate(self.S[min(self.S)][0]):
                team=int(i!=self.cfg['BOSS']) if mask==-1 else (mask>>i)&1
                self.roles[i]=dict(team=team,max_hp=p[8],start_hp=p[8])
            if self.end:
                t,self.winner_team,reason=self.end
                alive=[i for i,p in enumerate(self.S[t][0]) if p[8]>0 and self.roles[i]['team']==self.winner_team]
                self.end=(t,alive[0] if len(alive)==1 else -1,reason)
        if self.winner_team is None:self.winner_team=-1
        final=self.S[max(self.S)][0]
        deaths={v[0]:t+1 for t,events in self.E.items() for kind,v in events if kind=='KO'}
        key=[(p[8]>0,p[8] or deaths.get(i,0)) for i,p in enumerate(final)]
        for i in range(n):
            hp=self.cfg.get('HP',1000)
            self.roles.setdefault(i,dict(team=i,max_hp=hp,start_hp=hp))
            if i>=len(self.players):self.players.append(dict(seat=i,name=f'P{i}',skill=final[i][26]))
            self.names.setdefault(i,self.players[i]['name'])
            self.result.setdefault(i,{}).setdefault('rank',str(1+sum(x>key[i] for x in key)))

    def who(self, k):
        if 0 <= k < len(self.players):
            return f'{k}号{self.players[k]["name"]}'
        return '无' if k < 0 else str(k)

    def event_text(self, typ, v):
        w = self.who
        mv = lambda i: MOVE_CN[i] if 0 <= i < len(MOVE_CN) else str(i)
        if typ == 'HIT':
            return f'{w(v[0])} 用{mv(v[2])}打中 {w(v[1])}，伤害 {v[3]}'
        if typ == 'BLOCK':
            return f'{w(v[1])} 防住 {w(v[0])} 的{mv(v[2])}（削血 {v[3]}）'
        if typ == 'THROW':
            return f'{w(v[0])} 投中 {w(v[1])}，伤害 {v[2]}'
        if typ == 'WHIFF':
            return f'{w(v[0])} 的{mv(v[1])}落空'
        if typ in ('SKILL', 'SUPER'):
            return f'{w(v[0])} 放{SKILL_CN[v[1]] if 0 <= v[1] < 6 else v[1]}' + ('大招' if typ == 'SUPER' else '')
        if typ == 'COUNTER':
            return f'{w(v[0])} 架势接住 {w(v[1])} 的{mv(v[2])}，反击'
        if typ == 'CATCH':
            return f'{w(v[0])} 的锁链抓到 {w(v[1])}'
        if typ == 'KO':
            return f'{w(v[0])} 倒下（打倒他的是 {w(v[3] if len(v)>3 else -1)}）'
        if typ == 'TIME':
            return '时间到，' + ('胜者 ' + w(v[0]) if v[0] >= 0 else '没有唯一胜者')
        if typ in ('BURST', 'BLINK'):
            return f'{w(v[0])} {"替身" if typ == "BURST" else "瞬身"}：({v[1] / 1000:.1f},{v[2] / 1000:.1f}) → ({v[3] / 1000:.1f},{v[4] / 1000:.1f})'
        if typ == 'DASH':
            return f'{w(v[0])} 冲刺（{"右" if v[1] > 0 else "左"}）'
        if typ in ('DOWN', 'BREAK', 'FORCEDOWN', 'BEAMEND', 'JUMP', 'JUMP2', 'DROP', 'LAND', 'SLAMLAND', 'WAVEEND', 'CHAIN', 'CHAINEND',
                   'MINE', 'BOOM', 'ERUPT', 'WAVE', 'BEAM', 'STRIKE', 'REFLECT'):
            cn = dict(DOWN='倒地', BREAK='被破防', FORCEDOWN='连招到上限强制倒地', BEAMEND='光束结束', JUMP='起跳', JUMP2='二段跳',
                      DROP='从平台落下', LAND='落地', SLAMLAND='下砸落地', WAVEEND='的气功波撞墙消失', CHAIN='甩出锁链',
                      CHAINEND='的锁链没抓到', MINE='放地雷', BOOM='的地雷爆炸', ERUPT='的地裂', WAVE='发出气功波', BEAM='放出光束',
                      STRIKE='大招连打一段', REFLECT='把气功波弹回去')[typ]
            return f'{w(v[0])} {cn}'
        if typ == 'CLASH':
            return '两个气功波对撞抵消'
        return f'{typ} ' + ' '.join(map(str, v))

    def steps(self):
        return sorted(self.S)


def pager(lines, page, cmd_hint):
    page = max(1, page)
    total = max(1, (len(lines) + PAGE - 1) // PAGE)
    for ln in lines[(page - 1) * PAGE: page * PAGE]:
        print(ln)
    if page < total:
        print(f'（第 {page}/{total} 页；下一页：{cmd_hint} --page {page + 1}）')


def where(p):
    return '地面' if p[14] == -1 else ('空中' if p[14] == -2 else f'平台{p[14]}')


def pl_short(p):
    return (f'{st_name(p[5]):>4}{p[6]:>3}/{p[7]:<3} x{p[0] / 1000:5.1f} y{p[1] / 1000:4.1f} {"→" if p[4] > 0 else "←"} '
            f'血{p[8]:4} 能{p[9] / 1000:3.1f} {where(p)}{" 无敌" if p[29] else ""}')


def cmd_info(r, a):
    print(f'{r.path}')
    print(f'场地 {r.mapname}（{r.title}），{"组队" if r.mode==2 else ("四人混战" if len(r.players)==4 else "个人混战") if r.mode==1 else "一对一"}，{len(r.players)} 人')
    for p in r.players:
        res = r.result.get(p['seat'], {})
        print(f'  {p["seat"]} 号 {p["name"]}：技能 {SKILL_CN[p["skill"]]}；名次 {res.get("rank", "?")}，剩血 {res.get("hp", "?")}，'
              f'造成伤害 {res.get("dmg", "?")}，命中 {res.get("hits", "?")}，被防 {res.get("blocked", "?")}，投 {res.get("throws", "?")}，'
              f'技能 {res.get("skills", "?")}，大招 {res.get("supers", "?")}，替身 {res.get("bursts", "?")}，最长连招 {res.get("max_combo", "?")}，'
              f'击杀 {res.get("kills", "?")}' + (f'，第 {res["ko_t"]} 步倒下（打倒他的是 {r.who(int(res["killer"]))}）' if res.get('ko_t', '-1') != '-1' else ''))
    if r.end:
        t, win, why = r.end
        print(f'结束：第 {t} 步（{t / 30:.1f} 秒），' + ({'ko': '打倒', 'time': '时间到', 'double_ko': '同时倒下'}.get(why, why)) +
              (f'，胜者 {r.who(win)}' if win >= 0 else '，没有唯一胜者'))
    if r.mode==2:
        print(f'胜队 {r.winner_team}' if r.winner_team>=0 else '组队平局')
        for i,v in sorted(r.roles.items()):
            print(f'{r.names[i]}  队伍 {v["team"]}  开局/上限 {v["start_hp"]}/{v["max_hp"]}')
    for t,lines in sorted(r.say.items()):
        for i,why,duration,text in lines: print(f'第 {t} 步 {r.names[i]} [{why}] {text}')
    cnt = {}
    for t, evs in r.E.items():
        for typ, v in evs:
            cnt[typ] = cnt.get(typ, 0) + 1
    print('事件次数：' + '，'.join(f'{k} {v}' for k, v in sorted(cnt.items(), key=lambda x: -x[1])))
    kos = [(t, v[0]) for t, evs in sorted(r.E.items()) for typ, v in evs if typ == 'KO']
    if kos:
        print('倒下：' + '；'.join(f'第 {t} 步 {r.who(k)}' for t, k in kos) + '（python replay.py ko FILE 看倒下前的经过）')
    if r.F:
        print(f'故障 {len(r.F)} 条（前 10 条）：')
        for t, seat, kind, msg in r.F[:10]:
            print(f'  第 {t} 步 {r.who(seat)} {kind} {msg}')
    else:
        print('故障：无')


TWO_SEAT_EVENTS = {'HIT', 'BLOCK', 'THROW', 'COUNTER', 'CATCH'}


def event_seats(typ, v):
    if typ in TWO_SEAT_EVENTS:
        return tuple(v[:2])
    if typ == 'KO':
        return (v[0], v[3]) if len(v) > 3 else (v[0],)
    if typ == 'CLASH':
        return ()
    if typ == 'TIME':
        return (v[0],) if v and v[0] >= 0 else ()
    return (v[0],) if v else ()


def cmd_events(r, a):
    types = None if a.t == 'all' else (set(a.t.upper().split(',')) if a.t else None)
    lines = []
    for t in sorted(r.E):
        if t < a.from_ or t > a.to:
            continue
        for typ, v in r.E[t]:
            if types is None and a.t != 'all' and typ in QUIET:
                continue
            if types is not None and typ not in types:
                continue
            if a.p is not None and a.p not in event_seats(typ, v):
                continue
            lines.append(f'{t:5} {t / 30:5.1f}秒  {typ:9} {r.event_text(typ, v)}')
    pager(lines, a.page, f'python replay.py events {a.file}' + (f' -t {a.t}' if a.t else '') + (f' -p {a.p}' if a.p is not None else ''))


def step_line(r, t, every=1):
    ps, objs = r.S[t]
    es = []
    for k in range(t - every + 1, t + 1):
        es += [r.event_text(typ, v) for typ, v in r.E.get(k, []) if typ not in QUIET]
    acts = r.A.get(t)
    act = ''
    if acts and every == 1:
        act = ' 动作 ' + ' '.join(f'[{x[0]:+d}{x[1]:+d}{ACT_CN[x[2]] if 0 <= x[2] < 9 else x[2]}]' for x in acts)
    ob = ''
    if objs and every == 1:
        ob = ' 物件 ' + ' '.join(f'{OBJ_CN.get(o[0], o[0])}({o[1]}号 {o[2] / 1000:.1f},{o[3] / 1000:.1f})' for o in objs)
    return f'{t:5} ' + ' | '.join(pl_short(p) for p in ps) + act + ob + ((' ｜ ' + '；'.join(es)) if es else '')


def cmd_timeline(r, a):
    lines = []
    for t in r.steps():
        if t < a.from_ or t > a.to:
            continue
        if t % a.every and not any(typ not in QUIET for k in range(t - a.every + 1, t + 1) for typ, _ in r.E.get(k, [])):
            continue
        lines.append(step_line(r, t, a.every))
    print('步数  ' + ' | '.join(f'{p["seat"]}号{p["name"]}：状态 帧/共几帧 位置 朝向 血 能量 站在哪' for p in r.players))
    pager(lines, a.page, f'python replay.py timeline {a.file} --from {a.from_} --to {a.to} --every {a.every}')


def cmd_around(r, a):
    print('步数  ' + ' | '.join(f'{p["seat"]}号{p["name"]}' for p in r.players) + '  动作 [左右上下 按键]（每人一组）')
    for t in r.steps():
        if a.n - a.b <= t <= a.n + a.a:
            print(step_line(r, t, 1))


def cmd_ko(r, a):
    kos = [(t, v) for t, evs in sorted(r.E.items()) for typ, v in evs if typ == 'KO']
    if not kos:
        print('这一局没有人倒下。')
        return
    for t, v in kos:
        print(f'===== 第 {t} 步 {r.who(v[0])} 倒下（打倒他的是 {r.who(v[3])}），下面是之前 {a.b} 步 =====')
        for s in r.steps():
            if t - a.b <= s <= t:
                print(step_line(r, s, 1))


def cmd_state(r, a):
    if a.n not in r.S:
        sys.exit(f'没有第 {a.n} 步（共 {max(r.S)} 步）')
    ps, objs = r.S[a.n]
    print(f'第 {a.n} 步开始时（{a.n / 30:.2f} 秒）')
    for k, p in enumerate(ps):
        print(f'{r.who(k)}（{SKILL_CN[p[26]] if 0 <= p[26] < 6 else p[26]}）：状态 {st_name(p[5])}')
        print('   ' + '  '.join(f'{n}={v}' for n, v in zip(FIELDS, p)))
    print(f'物件 {len(objs)} 个' + ('：' if objs else ''))
    for o in objs:
        print(f'   {OBJ_CN.get(o[0], o[0])} 属于 {r.who(o[1])} x={o[2]} y={o[3]} vx={o[4]} vy={o[5]} age={o[6]} arg={o[7]}')
    if a.n in r.A:
        print('这一步实际执行的动作（MX MY ACT FACE）：' + '  '.join(f'{k}号 {" ".join(map(str, x))}' for k, x in enumerate(r.A[a.n])))
    for typ, v in r.E.get(a.n, []):
        print(f'这一步的事件：{r.event_text(typ, v)}')


def main():
    try:
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    except Exception:
        pass
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('info'); p.add_argument('file')
    p = sub.add_parser('events'); p.add_argument('file'); p.add_argument('-t'); p.add_argument('-p', type=int)
    p.add_argument('--from', dest='from_', type=int, default=0); p.add_argument('--to', type=int, default=10 ** 9); p.add_argument('--page', type=int, default=1)
    p = sub.add_parser('timeline'); p.add_argument('file'); p.add_argument('--from', dest='from_', type=int, default=0)
    p.add_argument('--to', type=int, default=10 ** 9); p.add_argument('--every', type=int, default=3); p.add_argument('--page', type=int, default=1)
    p = sub.add_parser('around'); p.add_argument('file'); p.add_argument('n', type=int); p.add_argument('-b', type=int, default=30); p.add_argument('-a', type=int, default=5)
    p = sub.add_parser('ko'); p.add_argument('file'); p.add_argument('-b', type=int, default=45)
    p = sub.add_parser('state'); p.add_argument('file'); p.add_argument('n', type=int)
    a = ap.parse_args()
    if getattr(a, 'every', 1) < 1:
        a.every = 1
    r = Replay(a.file)
    dict(info=cmd_info, events=cmd_events, timeline=cmd_timeline, around=cmd_around, ko=cmd_ko, state=cmd_state)[a.cmd](r, a)


if __name__ == '__main__':
    main()
