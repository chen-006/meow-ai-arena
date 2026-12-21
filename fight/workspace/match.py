r"""本地对战工具：用你的格斗对决程序、陪练和别的程序打对局、出统计。对局由 arena.exe（与正式比赛同一个裁判）完成。

程序的写法：
  template              template.cpp（最简单的合法程序，很弱）
  weak / mid / strong   弱 / 中 / 强档陪练；不写技能时自动轮换 6 个技能（同一局里的几个陪练技能互不相同）
  mid_wave 等           指定技能的陪练：weak_ / mid_ / strong_ 加 blink wave counter rush chain mine
  路径.cpp              自动编译（与正式比赛相同的编译方式，结果缓存在 build\）
  路径.exe              直接用

命令：
  python match.py check <程序>
      编译后用正式计时把每种形式各打一局，对手都是 weak：一对一两局（你分别坐 0、1 号）、四人混战、三人混战、
      六人混战（你坐 5 号）、2v2 组队（你和你自己一队）、你当 Boss 一打五（体力 ×2.4）、你和两个 weak 围攻 Boss（Boss 让血）。
      报告每局结果、超时、非法输出、崩溃、每步用时（含第 -1、0 步），以及你的台词在回放里显示了哪几句。交卷前务必跑一次。
  python match.py duel <A> <B> [--games 24] [--map 名字 ...] [--seed-base 1] [--workers 4] [--replays] [--no-stderr] [--cfg K=V ...]
      一对一：公开图轮流用，每张图每个种子打两局（A、B 各坐一次 0 号），--games 是总局数（向上凑成偶数）。
      输出 A 胜 / B 胜 / 平、KO 和时间到的比例、平均局长、各自的命中 / 投 / 技能 / 大招 / 替身次数、故障、单步最多用时。
  python match.py ffa <A> [<B> ...] [-n 4] [--fill mid] [--games 24] ...
      个人混战（各自为战）n 人（2～6，默认 4），不足 n 个用 --fill 补。每组同一张图、同一个种子打 n 局，座位整体轮转。
      默认场地：2～4 人 arena4，5～6 人 crown6。4 人时按正式计分（名次分 3/2/1/0 并列平分 + 每打倒一人 1 分）算平均得分；
      其他人数只列名次和击杀。
  python match.py team <队伍0> <队伍1> [<队伍2> ...] [--games 24] ...
      组队（强制开友伤）。每支队伍写成逗号分隔的程序列表，总人数 2～6，例如：
        team player.cpp,player.cpp mid,mid             2v2，你的两份程序一队
        team player.cpp,mid strong,strong              你和一个中档 对 两个强档
        team player.cpp,mid mid,mid mid,mid            2v2v2
      默认场地 crown6。座位按你写的顺序排（队伍 0 的人先坐），每组同一张图、同一个种子打 n 局，座位整体轮转，队伍跟着人走。
      输出各队胜 / 平、KO 和时间到、平均局长、出现误杀队友的局数，以及每个程序的伤害、击倒敌人、被打倒、误杀队友、故障、单步最多用时。
  python match.py boss <Boss> <挑战者...> [--boss-pct 100] [--give-pct 0] [--games 24] ...
      Boss 战：第一个程序当 Boss（一人一队），其余 1～5 个程序一队围攻（开友伤）。
      --boss-pct 是 Boss 体力上限的百分数（240 = 上限 ×2.4），--give-pct 是 Boss 开局让出的体力（45 = 开局只有上限的 55%）。
      默认场地 crown6，每组同图同种子打 n 局，座位整体轮转（Boss 跟着程序换座）。
      输出 Boss 胜 / 挑战方胜 / 平、KO 和时间到、平均局长、Boss 平均剩血，以及每个程序的数据。
  python match.py play <程序...> [--mode 0|1|2] [--teams 0,0,1,1] [--boss 座号] [--boss-pct 240] [--give-pct 45]
                      [--names 名字1,名字2,...] [--map 名字] [--seed 1] [--cfg K=V ...]
      打一局，存回放到 replays\，显示每人的结果，以及回放里显示出来的台词。程序按座位顺序写，第一个坐 0 号。
      不写 --mode 时：写了 --teams 或 --boss 就是组队；否则 2 个程序一对一，3～6 个个人混战。
      --names 给每个座位起显示名（程序里 info().name[i] 读到的就是它，可以拿来试台词点名）。

地图：--map 写 maps\ 里的名字（不带 .txt），或自己画的地图文件路径，可以写多次（轮流用）。
      一对一默认 dojo；2～4 人混战默认 arena4；5～6 人混战、组队、Boss 战默认 crown6。场地的出生点要够人数。
并行：--workers 是同时打几局。一对一默认 4；多人局默认让同时运行的程序约 16 个（6 人局 2 局一起打）。
标准错误：duel、ffa、team、boss 默认把程序的标准错误存到 replays\<命令>\_stderr\（每次运行覆盖），--no-stderr 不存；
      check 存在 replays\check\_stderr\，play 存在 replays\_stderr\。
"""
import argparse
import json
import os
import subprocess
import sys
from collections import Counter, defaultdict
from pathlib import Path

KIT = Path(__file__).resolve().parent
ARENA = KIT / 'arena.exe'
BOTS = KIT / 'bots'
MAPS = KIT / 'maps'
REPLAYS = KIT / 'replays'
SKILLS = ['blink', 'wave', 'counter', 'rush', 'chain', 'mine']
SKILL_CN = {'blink': '瞬身', 'wave': '气功波', 'counter': '架势反击', 'rush': '突进斩', 'chain': '锁链', 'mine': '地雷'}
TRIGGER_CN = {'OPEN': '开场', 'SUPER': '大招', 'COUNTER': '反击', 'KO': '打倒敌人', 'LAST': '遗言', 'WIN': '胜利'}
DUEL_MAPS = ['dojo']
FFA_MAPS = ['arena4']
BIG_MAPS = ['crown6']
FFA_POINTS = [3, 2, 1, 0]
KILL_POINTS = 1

sys.path.insert(0, str(KIT))
for _s in (sys.stdout, sys.stderr):
    try:
        _s.reconfigure(encoding='utf-8', errors='replace')
    except Exception:
        pass


def clean_name(s):
    s = ''.join('_' if c.isspace() else c for c in s)
    return s or '_'


def clear_old(d, glob_pat):
    if d and Path(d).is_dir():
        for f in Path(d).glob(glob_pat):
            if f.is_file():
                try:
                    f.unlink()
                except OSError:
                    pass


def resolve(prog, idx=0):
    """程序名 → (显示名, exe 路径)。idx 决定 weak / mid / strong 这一次用哪个技能。"""
    p = prog
    if p == 'template':
        p = str(KIT / 'template.cpp')
    if p in ('weak', 'mid', 'strong'):
        sk = SKILLS[idx % 6]
        if not (BOTS / f'{p}_{sk}.exe').is_file():
            sys.exit('还没有陪练程序，先在上一级目录运行一次 python build_engine.py')
        return p, BOTS / f'{p}_{sk}.exe'
    if '_' in p and p.split('_')[0] in ('weak', 'mid', 'strong') and not p.endswith(('.cpp', '.exe')):
        exe = BOTS / f'{p}.exe'
        if not exe.is_file():
            sys.exit(f'没有这个陪练：{prog}（技能写 {" / ".join(SKILLS)}）。如果是还没编译，先在上一级目录运行 python build_engine.py')
        return p, exe
    path = Path(p)
    if path.suffix.lower() == '.cpp':
        import build
        try:
            exe = build.compile_cpp(path, quiet=True)
        except build.BuildError as e:
            sys.exit(f'编译失败：{path}\n{e}')
        return clean_name(path.stem), Path(exe)
    if not path.is_file():
        sys.exit(f'找不到程序：{prog}')
    return clean_name(path.stem), path


def map_path(name):
    """地图：maps 文件夹里的名字（不带 .txt），或一个地图文件的路径（自己画的图）。"""
    p = MAPS / f'{name}.txt'
    if not p.is_file() and (name.lower().endswith('.txt') or '/' in name or '\\' in name):
        p = Path(name)
    if not p.is_file():
        sys.exit(f'找不到地图 {name}（maps\\ 里有：{", ".join(x.stem for x in MAPS.glob("*.txt"))}）')
    return p


def default_maps(n, mode):
    if mode == 0:
        return DUEL_MAPS
    if mode == 1 and n <= 4:
        return FFA_MAPS
    return BIG_MAPS


def auto_workers(a, n):
    return a.workers if a.workers else max(1, 16 // n)


def run_batch(lines, workers, cfg, replay_dir=None, stderr_dir=None):
    cmd = [str(ARENA), 'batch', '--workers', str(workers), '--sandbox', 'none']
    for c in cfg or []:
        cmd += ['--cfg', c]
    if replay_dir:
        Path(replay_dir).mkdir(parents=True, exist_ok=True)
        cmd += ['--replay-dir', str(replay_dir)]
        stderr_dir = stderr_dir or Path(replay_dir) / '_stderr'
    if stderr_dir:
        Path(stderr_dir).mkdir(parents=True, exist_ok=True)
        cmd += ['--stderr-dir', str(stderr_dir)]
    r = subprocess.run(cmd, input='\n'.join(lines) + '\n', capture_output=True, text=True, encoding='utf-8', errors='replace')
    out = []
    for ln in r.stdout.splitlines():
        if ln.startswith('X '):
            sys.exit('arena 出错：' + ln[2:])
        if ln.strip():
            out.append(json.loads(ln))
    if r.returncode not in (0,):
        sys.exit(f'arena 退出码 {r.returncode}：{r.stderr[-500:]}')
    return sorted(out, key=lambda x: x['id'])


def faults_of(res, name):
    bad = Counter()
    mx = 0.0
    for g in res:
        for p in g['players']:
            if p['name'] != name:
                continue
            mx = max(mx, p['max_ms'])
            bad['超时'] += p['timeouts']
            bad['非法'] += p['invalid']
            if p['status'] != 'ok':
                bad[p['status']] += 1
    return +bad, mx


def said_lines(replay_file, seats=None):
    """回放里显示出来的台词：[(步, 座位, 触发, 文本)]"""
    out = []
    try:
        text = Path(replay_file).read_text(encoding='utf-8', errors='replace')
    except OSError:
        return out
    for ln in text.splitlines():
        if ln.startswith('X_SAY '):
            parts = ln.split(' ', 5)
            if len(parts) == 6:
                t, seat, trig, text_ = int(parts[1]), int(parts[2]), parts[3], parts[5]
                if seats is None or seat in seats:
                    out.append((t, seat, trig, text_))
    return out


def team_of(g, seat):
    return g['players'][seat].get('team', seat)


def enemy_kills_and_teamkills(g):
    """按"打倒他的人"统计：击倒敌人次数、误杀队友次数（按座位）。"""
    ek, tk = Counter(), Counter()
    for p in g['players']:
        k = p.get('killer', -1)
        if p['hp'] > 0 or k is None or k < 0 or k == p['seat']:
            continue
        if team_of(g, k) == team_of(g, p['seat']):
            tk[k] += 1
        else:
            ek[k] += 1
    return ek, tk


def result_text(g, seat):
    me = g['players'][seat]
    if g['mode'] == 2:
        wt = g.get('winner_team', -1)
        r = '平局' if wt < 0 else ('本队胜' if wt == team_of(g, seat) else '本队负')
        return f'{r}（队 {team_of(g, seat)}）'
    if g['mode'] == 0:
        return '平局' if g['winner'] < 0 else ('胜' if g['winner'] == seat else '负')
    return f'名次 {me["rank"]}/{g["n"]}'


# ---------------------------------------------------------------- check

def cmd_check(a):
    nm, exe = resolve(a.prog)
    W = {sk: 100 + k for k, sk in enumerate(SKILLS)}       # weak 陪练的编号
    lines = [f'BOT 0 {nm} {exe}', f'BOT 1 {nm}#2 {exe}']
    for sk, i in W.items():
        lines.append(f'BOT {i} weak_{sk} {BOTS / f"weak_{sk}.exe"}')
    d, f4, c6 = map_path(DUEL_MAPS[0]), map_path(FFA_MAPS[0]), map_path(BIG_MAPS[0])
    w = lambda *sks: [W[s] for s in sks]
    games = [  # (说明, 座位上的编号, GAME 行的参数, 地图)
        ('一对一', [0] + w('wave'), 'MODE=0', d),
        ('一对一', w('wave') + [0], 'MODE=0', d),
        ('四人混战', [0] + w('blink', 'rush', 'mine'), 'MODE=1', f4),
        ('三人混战', w('chain', 'counter') + [0], 'MODE=1', f4),
        ('六人混战', w('blink', 'wave', 'counter', 'rush', 'chain') + [0], 'MODE=1', c6),
        ('2v2 组队', [0] + w('chain') + [1] + w('counter'), 'MODE=2 TEAMS=0,1,0,1', c6),
        ('你当 Boss 一打五', w('blink', 'wave', 'counter') + [0] + w('rush', 'mine'), 'MODE=2 BOSS=3 BOSS_PCT=240', c6),
        ('三人围攻 Boss', w('mine') + w('wave') + [0] + w('rush'), 'MODE=2 BOSS=0 BOSS_PCT=150 GIVE_PCT=20', c6),
    ]
    for gid, (_, seats, extra, m) in enumerate(games):
        lines.append(f'GAME {gid} 1 {",".join(map(str, seats))} {extra} MAP={m}')
    rdir = REPLAYS / 'check'
    clear_old(rdir, 'g[0-9]*.txt')
    clear_old(rdir / '_stderr', 'g[0-9]*_p[0-9]*.txt')
    res = run_batch(lines, 4, a.cfg, rdir)
    bad = Counter()
    mx = 0.0
    shown = []
    for g in res:
        kind, seats, _, _ = games[g['id']]
        mine = [q for q, b in enumerate(seats) if b in (0, 1)]
        for q in mine:
            me = g['players'][q]
            mx = max(mx, me['max_ms'])
            bad['超时'] += me['timeouts']
            bad['非法'] += me['invalid']
            if me['status'] != 'ok':
                bad[me['status']] += 1
            hp = f'剩血 {me["hp"]}/{me.get("max_hp", me["hp"])}'
            print(f"{kind} 第{g['id']}局 座位 {q}（{SKILL_CN[me['skill_name']]}）：{result_text(g, q)}  {hp}  "
                  f"{g['steps'] / 30:.1f} 秒  状态 {me['status']}  超时 {me['timeouts']}  非法 {me['invalid']}  "
                  f"第-1/0步 {me['first_ms']:.1f} ms  平均 {me['avg_ms']:.2f} ms  最多 {me['max_ms']:.2f} ms")
            for f in me['faults'][:5]:
                print('   故障', f)
        for t, seat, trig, text in said_lines(rdir / f'g{g["id"]}.txt', set(mine)):
            shown.append(f'第{g["id"]}局 第 {t} 步 [{TRIGGER_CN.get(trig, trig)}] {text}')
    bad = +bad
    if shown:
        print(f'你的台词在这几局回放里显示了 {len(shown)} 句：')
        for s in shown[:12]:
            print('   ' + s)
    else:
        print('你的台词：这几局回放里一句也没有显示（没写台词就忽略；写了的话，用 fight::display_text(句子) 自查，超过 20 个字会整句丢掉）')
    print('检查' + ('通过' if not bad and mx < 8 else '有问题') + f'：故障 {dict(bad) or "无"}，单步最多 {mx:.2f} ms（上限 10 ms，留余量）。'
          '回放在 replays\\check\\（g<局号>.txt）')


# ---------------------------------------------------------------- 一对一

def summarize_duel(res, A, B):
    w = Counter()
    st = defaultdict(Counter)
    for g in res:
        names = [p['name'] for p in g['players']]
        w['平' if g['winner'] < 0 else names[g['winner']]] += 1
        w['KO' if g['reason'] in ('ko', 'double_ko') else '时间到'] += 1
        for p in g['players']:
            for k in ('hits', 'throws', 'skills', 'supers', 'bursts', 'blocks', 'dmg'):
                st[p['name']][k] += p[k]
    n = len(res)
    print(f'{n} 局：{A} 胜 {w[A]}，{B} 胜 {w[B]}，平 {w["平"]}；{A} 得分率 {100 * (w[A] + 0.5 * w["平"]) / n:.1f}%；'
          f'KO 结束 {w["KO"]}，时间到 {w["时间到"]}；平均 {sum(g["steps"] for g in res) / n / 30:.1f} 秒')
    for who in (A, B):
        s = st[who]
        bad, mx = faults_of(res, who)
        print(f'  {who}：每局 伤害 {s["dmg"] / n:.0f} 命中 {s["hits"] / n:.1f} 投 {s["throws"] / n:.1f} 防住 {s["blocks"] / n:.1f} '
              f'技能 {s["skills"] / n:.1f} 大招 {s["supers"] / n:.2f} 替身 {s["bursts"] / n:.2f}；故障 {dict(bad) or "无"}，单步最多 {mx:.2f} ms')


def cmd_duel(a):
    maps = a.map or DUEL_MAPS
    games = a.games + (a.games % 2)
    lines, gid = [], 0
    A = B = None
    for k in range(games // 2):
        nA, eA = resolve(a.A, k)
        nB, eB = resolve(a.B, k)
        if nA == nB:
            nB += '#2'
        A, B = nA, nB
        ia, ib = 2 * k, 2 * k + 1
        lines += [f'BOT {ia} {nA} {eA}', f'BOT {ib} {nB} {eB}']
        m = map_path(maps[k % len(maps)])
        seed = a.seed_base + k // len(maps)
        lines += [f'GAME {gid} {seed} {ia},{ib} MAP={m}', f'GAME {gid + 1} {seed} {ib},{ia} MAP={m}']
        gid += 2
    res = run_batch(lines, a.workers or 4, a.cfg, *out_dirs(a, 'duel'))
    summarize_duel(res, A, B)
    tell_where(a, 'duel')


# ---------------------------------------------------------------- 多人局通用：排座、轮转

def out_dirs(a, kind):
    rdir = REPLAYS / kind if a.replays else None
    edir = None if a.no_stderr else REPLAYS / kind / '_stderr'
    if rdir:
        clear_old(rdir, 'g[0-9]*.txt')
    if edir:
        clear_old(edir, 'g[0-9]*_p[0-9]*.txt')
    return rdir, edir


def rotate_games(a, entries, mode, extra_of):
    """entries：[(程序, 队号)]，按座位顺序。每组（同一张图、同一个种子）打 n 局，第 r 局座位整体转 r 格。
    extra_of(座位→条目, 座位→队号) 返回 GAME 行里 MAP 之前的参数。返回 (lines, 每个条目的显示名, 每局的座位→条目)。"""
    n = len(entries)
    maps = a.map or default_maps(n, mode)
    groups = max(1, (a.games + n - 1) // n)
    lines, gid, seatmaps = [], 0, []
    disp = None
    for k in range(groups):
        resolved = [resolve(pg, k + q) for q, (pg, _) in enumerate(entries)]
        totals = Counter(nm for nm, _ in resolved)
        cnt = Counter()
        disp = []
        for nm, _ in resolved:
            cnt[nm] += 1
            disp.append(nm if totals[nm] == 1 else f'{nm}#{cnt[nm]}')
        for q, (nm, exe) in enumerate(resolved):
            lines.append(f'BOT {n * k + q} {disp[q]} {exe}')
        m = map_path(maps[k % len(maps)])
        seed = a.seed_base + k // len(maps)
        for rot in range(n):
            who = [(q - rot) % n for q in range(n)]          # 座位 q 上坐第 who[q] 个条目
            teams = [entries[e][1] for e in who]
            ids = ','.join(str(n * k + e) for e in who)
            lines.append(f'GAME {gid} {seed} {ids} MODE={mode} {extra_of(who, teams)} MAP={m}'.replace('  ', ' '))
            seatmaps.append(who)
            gid += 1
    return lines, disp, seatmaps


def per_entry_stats(res, seatmaps, n):
    st = defaultdict(Counter)
    for g in res:
        who = seatmaps[g['id']]
        ek, tk = enemy_kills_and_teamkills(g)
        for q, p in enumerate(g['players']):
            e = who[q]
            s = st[e]
            for k in ('dmg', 'hits', 'supers'):
                s[k] += p[k]
            s['ek'] += ek[q]
            s['tk'] += tk[q]
            s['dead'] += p['hp'] <= 0
            s['hp_end'] += max(0, p['hp'])
            s['rank_' + str(p['rank'])] += 1
            s['rank_sum'] += p['rank']
            s['kills'] += p['kills']
            s['timeouts'] += p['timeouts']
            s['invalid'] += p['invalid']
            if p['status'] != 'ok':
                s['bad_' + p['status']] += 1
            s['max_ms'] = max(s['max_ms'], p['max_ms'])
    return st


def fault_text(s):
    bad = {'超时': s['timeouts'], '非法': s['invalid']}
    bad.update({k[4:]: v for k, v in s.items() if k.startswith('bad_')})
    bad = {k: v for k, v in bad.items() if v}
    return f'故障 {bad or "无"}  单步最多 {s["max_ms"]:.2f} ms'


# ---------------------------------------------------------------- 个人混战

def cmd_ffa(a):
    n = a.n
    progs = [a.A] + list(a.others)
    if not 2 <= n <= 6:
        sys.exit('个人混战 2～6 人（-n）')
    if len(progs) > n:
        sys.exit(f'写了 {len(progs)} 个程序，比 -n {n} 多')
    while len(progs) < n:
        progs.append(a.fill)
    entries = [(p, q) for q, p in enumerate(progs)]
    lines, disp, seatmaps = rotate_games(a, entries, 1, lambda who, teams: f'N={n}')
    res = run_batch(lines, auto_workers(a, n), a.cfg, *out_dirs(a, 'ffa'))
    st = per_entry_stats(res, seatmaps, n)
    pts = Counter()
    if n == 4:
        for g in res:
            ranks = [p['rank'] for p in g['players']]
            who = seatmaps[g['id']]
            for q, p in enumerate(g['players']):
                same = ranks.count(p['rank'])
                better = sum(r < p['rank'] for r in ranks)
                pts[who[q]] += sum(FFA_POINTS[better:better + same]) / same + KILL_POINTS * p['kills']
    G = len(res)
    to = sum(g['reason'] == 'time' for g in res)
    print(f'{G} 局 {n} 人混战，平均 {sum(g["steps"] for g in res) / G / 30:.1f} 秒，时间到 {to} 局')
    for e, who in enumerate(disp):
        s = st[e]
        dist = '/'.join(str(s['rank_' + str(r)]) for r in range(1, n + 1))
        score = f'  平均得分 {pts[e] / G:.2f}' if n == 4 else ''
        print(f'  {who:10s} 平均名次 {s["rank_sum"] / G:.2f}  名次 1～{n}：{dist}{score}  击杀 {s["kills"] / G:.2f}/局  {fault_text(s)}')
    if n != 4:
        print('  （正式计分只用于一对一和四人混战；其他人数没有名次分，这里只列名次和击杀）')
    tell_where(a, 'ffa')


# ---------------------------------------------------------------- 组队

def cmd_team(a):
    groups = [[x for x in s.split(',') if x] for s in a.teams]
    if len(groups) < 2 or any(not g for g in groups):
        sys.exit('至少写两支队伍，每支队伍是逗号分隔的程序列表，例如：team player.cpp,mid strong,weak')
    entries = [(p, t) for t, g in enumerate(groups) for p in g]
    n = len(entries)
    if not 2 <= n <= 6:
        sys.exit(f'组队总人数要 2～6，现在是 {n}')
    lines, disp, seatmaps = rotate_games(a, entries, 2, lambda who, teams: f'TEAMS={",".join(map(str, teams))}')
    res = run_batch(lines, auto_workers(a, n), a.cfg, *out_dirs(a, 'team'))
    st = per_entry_stats(res, seatmaps, n)
    G = len(res)
    wins = Counter(g.get('winner_team', -1) for g in res)
    ko = sum(g['reason'] in ('ko', 'double_ko') for g in res)
    tk_games = sum(1 for g in res if sum(enemy_kills_and_teamkills(g)[1].values()))
    names = ['、'.join(disp[e] for e, (_, t) in enumerate(entries) if t == ti) for ti in range(len(groups))]
    print(f'{G} 局组队（开友伤），平均 {sum(g["steps"] for g in res) / G / 30:.1f} 秒；KO 结束 {ko}，时间到 {G - ko}；'
          f'出现误杀队友的局 {tk_games}')
    for ti, nm in enumerate(names):
        print(f'  队 {ti}（{nm}）：胜 {wins[ti]}（{100 * wins[ti] / G:.1f}%）')
    print(f'  平局 {wins[-1]}')
    for e, who in enumerate(disp):
        s = st[e]
        print(f'  {who:10s} 队 {entries[e][1]}  每局 伤害 {s["dmg"] / G:.0f} 命中 {s["hits"] / G:.1f} 大招 {s["supers"] / G:.2f}  '
              f'击倒敌人 {s["ek"] / G:.2f}  被打倒 {s["dead"] / G:.2f}  误杀队友 {s["tk"]} 次  {fault_text(s)}')
    tell_where(a, 'team')


# ---------------------------------------------------------------- Boss 战

def cmd_boss(a):
    entries = [(a.boss_prog, 0)] + [(p, 1) for p in a.challengers]
    n = len(entries)
    if not 2 <= n <= 6:
        sys.exit(f'Boss 战总人数（Boss + 挑战者）要 2～6，现在是 {n}')
    extra = lambda who, teams: f'BOSS={who.index(0)} BOSS_PCT={a.boss_pct} GIVE_PCT={a.give_pct}'
    lines, disp, seatmaps = rotate_games(a, entries, 2, extra)
    res = run_batch(lines, auto_workers(a, n), a.cfg, *out_dirs(a, 'boss'))
    st = per_entry_stats(res, seatmaps, n)
    G = len(res)
    wins = Counter(g.get('winner_team', -1) for g in res)
    ko = sum(g['reason'] in ('ko', 'double_ko') for g in res)
    boss_hp = sum(g['players'][seatmaps[g['id']].index(0)]['hp'] for g in res if g['players'])
    cap = res[0]['players'][seatmaps[0].index(0)]
    print(f'{G} 局 Boss 战：Boss {disp[0]}（体力上限 {cap.get("max_hp")}，开局 {cap.get("start_hp")}）对 {n - 1} 人'
          f'（{"、".join(disp[1:])}），开友伤；平均 {sum(g["steps"] for g in res) / G / 30:.1f} 秒，KO 结束 {ko}，时间到 {G - ko}')
    print(f'  Boss 胜 {wins[0]}（{100 * wins[0] / G:.1f}%），挑战方胜 {wins[1]}（{100 * wins[1] / G:.1f}%），平 {wins[-1]}；'
          f'Boss 平均剩血 {boss_hp / G:.0f}')
    for e, who in enumerate(disp):
        s = st[e]
        role = 'Boss ' if e == 0 else '挑战者'
        print(f'  {role} {who:10s} 每局 伤害 {s["dmg"] / G:.0f} 命中 {s["hits"] / G:.1f} 大招 {s["supers"] / G:.2f}  '
              f'击倒敌人 {s["ek"] / G:.2f}  被打倒 {s["dead"] / G:.2f}  误杀队友 {s["tk"]} 次  {fault_text(s)}')
    tell_where(a, 'boss')


def tell_where(a, kind):
    where = []
    if a.replays:
        where.append(f'回放在 replays\\{kind}\\（g<局号>.txt）')
    if not a.no_stderr:
        where.append(f'标准错误在 replays\\{kind}\\_stderr\\（g<局号>_p<座位号>.txt，每次运行覆盖）')
    if where:
        print('；'.join(where))


# ---------------------------------------------------------------- 单局

def cmd_play(a):
    n = len(a.progs)
    grouped = a.teams is not None or a.boss is not None
    mode = a.mode if a.mode is not None else (2 if grouped else 0 if n == 2 else 1)
    if not 2 <= n <= 6 or (mode == 0 and n != 2):
        sys.exit('一对一要 2 个程序，个人混战和组队要 2～6 个')
    if mode != 2 and grouped:
        sys.exit('--teams / --boss 只用于组队（--mode 2）')
    if mode == 2 and not grouped:
        sys.exit('组队要写 --teams（例如 --teams 0,0,1,1）或 --boss 座号')
    resolved = [resolve(pg, a.seed + q) for q, pg in enumerate(a.progs)]
    totals = Counter(nm for nm, _ in resolved)
    cnt = Counter()
    lines, ids = [], []
    for q, (nm, exe) in enumerate(resolved):
        cnt[nm] += 1
        show = nm if totals[nm] == 1 else f'{nm}#{cnt[nm]}'
        lines.append(f'BOT {q} {show} {exe}')
        ids.append(q)
    if a.names:
        names = a.names.split(',')
        if len(names) != n:
            sys.exit(f'--names 要写 {n} 个名字（逗号分隔）')
        for q, nm in enumerate(names):
            lines.append(f'LABEL {q} 2 {nm.strip()}')
    extra = f'MODE={mode}'
    if mode == 1:
        extra += f' N={n}'
    if a.teams is not None:
        extra += f' TEAMS={a.teams}'
    if a.boss is not None:
        extra += f' BOSS={a.boss}'
    if a.boss_pct is not None:
        extra += f' BOSS_PCT={a.boss_pct}'
    if a.give_pct is not None:
        extra += f' GIVE_PCT={a.give_pct}'
    m = map_path(a.map or default_maps(n, mode)[0])
    REPLAYS.mkdir(exist_ok=True)
    lines.append(f'GAME 0 {a.seed} {",".join(map(str, ids))} {extra} MAP={m}')
    res = run_batch(lines, 1, a.cfg, REPLAYS)
    g = res[0]
    dst = REPLAYS / f'{("duel", "ffa", "team")[mode]}_{m.stem}_s{a.seed}.txt'
    try:
        os.replace(REPLAYS / 'g0.txt', dst)
    except OSError:
        dst = REPLAYS / 'g0.txt'
    head = f'{m.stem} 种子 {a.seed}：{g["steps"] / 30:.1f} 秒，{"KO" if g["reason"] != "time" else "时间到"}'
    if mode == 2:
        wt = g.get('winner_team', -1)
        head += '，平局' if wt < 0 else f'，胜队 {wt}'
    print(head)
    for p in g['players']:
        tag = ''
        if mode == 2:
            tag = ('Boss ' if g.get('boss', -1) == p['seat'] else '') + f'队 {p.get("team")} '
        print(f"  {p['seat']} 号 {p.get('display_name') or p['name']}（{SKILL_CN[p['skill_name']]}）{tag}名次 {p['rank']} "
              f"剩血 {p['hp']}/{p.get('max_hp', '')} 伤害 {p['dmg']} 命中 {p['hits']} 投 {p['throws']} 技能 {p['skills']} "
              f"大招 {p['supers']} 击杀 {p['kills']}  {p['status']} 超时 {p['timeouts']} 非法 {p['invalid']} 最多 {p['max_ms']:.2f} ms")
    lines_shown = said_lines(dst)
    if lines_shown:
        names = {p['seat']: p.get('display_name') or p['name'] for p in g['players']}
        print('台词：' + '；'.join(f'第 {t} 步 {names.get(s, s)}［{TRIGGER_CN.get(tr, tr)}］{tx}' for t, s, tr, tx in lines_shown))
    try:
        dst = dst.relative_to(KIT)
    except ValueError:
        pass
    print(f'回放：{dst}（用 viewer.html 打开，或 python replay.py info {dst}）；标准错误在 replays\\_stderr\\')


def main():
    ap = argparse.ArgumentParser(description='格斗对决本地对战（各命令的说明见本文件开头，或 python match.py <命令> -h）',
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)

    def common(p):
        p.add_argument('--cfg', action='append', default=[], help='改规则参数 KEY=VAL（只用于实验）')
        p.add_argument('--workers', type=int, default=0, help='同时打几局（默认见文件开头）')
        p.add_argument('--seed-base', type=int, default=1)
        p.add_argument('--map', action='append', help='场地名或场地文件路径，可写多次')
        p.add_argument('--replays', action='store_true', help='存回放到 replays\\')
        p.add_argument('--no-stderr', action='store_true', help='不保存程序的标准错误')
        p.add_argument('--games', type=int, default=24, help='总局数（向上凑整）')

    p = sub.add_parser('check', help='正式计时，每种形式各打一局')
    p.add_argument('prog')
    p.add_argument('--cfg', action='append', default=[])
    p = sub.add_parser('duel', help='一对一')
    p.add_argument('A')
    p.add_argument('B')
    common(p)
    p = sub.add_parser('ffa', help='个人混战 2～6 人')
    p.add_argument('A')
    p.add_argument('others', nargs='*')
    p.add_argument('-n', type=int, default=4, help='人数 2～6（默认 4）')
    p.add_argument('--fill', default='mid')
    common(p)
    p = sub.add_parser('team', help='组队：每支队伍写成逗号分隔的程序列表')
    p.add_argument('teams', nargs='+')
    common(p)
    p = sub.add_parser('boss', help='Boss 战：第一个程序当 Boss')
    p.add_argument('boss_prog')
    p.add_argument('challengers', nargs='+')
    p.add_argument('--boss-pct', type=int, default=100, help='Boss 体力上限百分数，100～2000（默认 100）')
    p.add_argument('--give-pct', type=int, default=0, help='Boss 开局让出的体力百分数，0～80（默认 0）')
    common(p)
    p = sub.add_parser('play', help='打一局并存回放')
    p.add_argument('progs', nargs='+')
    p.add_argument('--mode', type=int, choices=[0, 1, 2])
    p.add_argument('--teams', help='组队：每个座位的队号，例如 0,0,1,1')
    p.add_argument('--boss', type=int, help='组队：Boss 的座位号（Boss 一人一队）')
    p.add_argument('--boss-pct', type=int)
    p.add_argument('--give-pct', type=int)
    p.add_argument('--names', help='每个座位的显示名，逗号分隔')
    p.add_argument('--map')
    p.add_argument('--seed', type=int, default=1)
    p.add_argument('--cfg', action='append', default=[])
    a = ap.parse_args()
    if not ARENA.is_file():
        sys.exit('找不到 arena.exe。开源版不带编译好的裁判和陪练，先在上一级目录运行一次 python build_engine.py')
    {'check': cmd_check, 'duel': cmd_duel, 'ffa': cmd_ffa, 'team': cmd_team, 'boss': cmd_boss, 'play': cmd_play}[a.cmd](a)


if __name__ == '__main__':
    main()
