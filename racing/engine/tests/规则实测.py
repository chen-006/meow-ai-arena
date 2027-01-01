"""规则文件里写给选手的每一条行为，都用探针程序实跑一遍。python -X utf8 规则实测.py [arena.exe]"""
import json, pathlib, subprocess as sp, sys, shutil, concurrent.futures as cf
sys.stdout.reconfigure(encoding='utf-8'); H = pathlib.Path(__file__).resolve().parent; A = pathlib.Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else H.parent/'arena.exe'; W = pathlib.Path(__import__('tempfile').mkdtemp(prefix='racing_probe_')); N = 0x08000000; ok = bad = 0
CASES = [0, *range(1, 24)]
def comp(k): r = sp.run(['g++', '-w', '-O2', '-std=gnu++17', '-static', f'-DCASE={k}', str(H/'探针.cpp'), '-o', str(W/f'p{k}.exe')], capture_output=True, creationflags=N); assert not r.returncode, r.stderr.decode('utf8', 'replace')
with cf.ThreadPoolExecutor(6) as ex: list(ex.map(comp, CASES))
def run(tag, mode, *bots, games=1, extra=()):
    d = W/tag; d.mkdir(); r = sp.run([str(A), mode, *bots, '--games', str(games), '--maps', str(H.parent.parent/('tournament/maps/多人_公开.txt' if mode == 'ffa' else 'tournament/maps/对抗_公开.txt')), '--out', str(d/'o'), '--replay', str(d), '--stderr', str(d/'err'), *extra], cwd=W, capture_output=True, creationflags=N); assert not r.returncode, r.stdout.decode('utf8')
    return [json.loads(l) for l in (d/'o').read_text(encoding='utf8').splitlines()], [json.loads(f.read_text(encoding='utf8')) for f in sorted(d.glob('*.json'))], {f.name: f.read_text(encoding='utf8') for f in sorted((d/'err').glob('*'))}
def check(name, c, info=''):
    global ok, bad; ok += bool(c); bad += not c; print('✓' if c else '✗ 不符', name, info)
def duel(k, **kw): r, p, e = run(f'd{k}', 'duel', f'a=p{k}.exe', 'b=p0.exe', **kw); return r[0], p[0], e
for k, fault, name in ((1, True, '首回合超过 1000 毫秒太多：犯规'), (2, False, '首回合 900 毫秒：不犯规'), (3, True, '某回合真算了 130 毫秒：犯规判负'), (4, False, '某回合 85 毫秒：只记一次，不犯规'), (5, False, '被耽误 200 毫秒但没占 CPU：不犯规'), (8, True, '目标点等于自己位置：犯规'), (9, True, '推力 201：犯规'), (10, True, '输出乱写：犯规'), (11, True, '崩溃：犯规'), (12, True, '提前退出：犯规'), (18, True, '一回合写了两行：犯规'), (19, False, '多写一个空行：不犯规'), (23, True, '写数字 650：犯规')):
    r, _, _ = duel(k); check(name, bool(r['fault'][0]) == fault and (not fault or r['rank'] == [2, 1]), r['fault'][0] + f" 超时计数 {r['late'][0]}")
r, p, e = duel(0); T = p['turns']; check('第一回合 angle 是 -1，之后 0～359', T[0][0][4] == -1 and all(0 <= t[0][4] < 360 for t in T[1:])); er = e['a_0000_t_0.txt']; check('1v1 开局车数 2、圈数 3', er.startswith('init 3 ') and er.split('\n')[0].endswith(' 2'))
check('第一行是自己', er.split('\n')[1] == '0|' + ' '.join(map(str, T[0][0][:6]))); check('对手看到的第一行是它自己', e['b_0000_t_2.txt'].split('\n')[1] == '0|' + ' '.join(map(str, T[0][0][6:12])))
def speed(k):                                                      # 从回放反推每回合推力：v' = trunc(.85(v+u·w))，只看没碰撞的回合
    r, p, _ = run(f's{k}', 'duel', f'a=p{k}.exe', 'b=p16.exe'); T = p[0]['turns']; o = []
    for i in range(16): v0, v1 = T[i][0][2:4], T[i+1][0][2:4]; o.append(round(((v1[0]/.85-v0[0])**2+(v1[1]/.85-v0[1])**2)**.5))
    return o
s = speed(6); check('第一次 BOOST 推力 650，第二次按 200', abs(s[2]-650) < 4 and abs(s[8]-200) < 4, str(s)); s = speed(7); check('开盾那回合起没推力，之后 3 回合也没有；冷却中再开盾重新算；冷却中写 BOOST 不消耗', all(x < 4 for x in s[2:8]) and abs(s[8]-100) < 4 and abs(s[12]-650) < 4, str(s))
r, p, e = duel(15); check('小数坐标、小写推力、车头文字都接受', not r['fault'][0] and p['turns'][3][2]['say'][0] == '我来了' and abs(p['turns'][0][1][2]) == 650)
r, p, e = duel(13); x = ''.join(v for k, v in e.items() if k.startswith('a_')); check('内存超过 768 MB 申请失败，600 MB 可以', 'alloc900 0' in x and 'alloc600 1' in x)
r, p, e = duel(14); check('起子进程会失败', any('child 0' in v for v in e.values()))
r, p, e = run('ffa', 'ffa', 'a=p11.exe', 'b=p17.exe', 'c=p0.exe', 'd=p16.exe', games=4); check('多人赛开局车数 4', 'init 3 4 4' in e['b_0000_s_0.txt'] if 'b_0000_s_0.txt' in e else any(v.startswith('init 3 4 4') for v in e.values()))
v = next(v for k, v in e.items() if k.startswith('c_0000')); check('离场的车那一行是 -100000 -100000 0 0 0 -1', '-100000 -100000 0 0 0 -1' in v); check('多人赛有人犯规，别人继续；犯规的排最后', all(g['turns'] > 20 and g['rank'][g['seats'].index('a')] == 4 for g in r), str([g['rank'] for g in r]))
q = p[0]; C = q['track'][1]; d = [round(((q['turns'][0][0][6*i]-C[0])**2+(q['turns'][0][0][6*i+1]-C[1])**2)**.5) for i in range(4)]; check('多人赛每辆车到 1 号圈点一样远', max(d)-min(d) <= 2, str(d))
g = [((q['turns'][0][0][6*i]-q['turns'][0][0][6*i+6])**2+(q['turns'][0][0][6*i+1]-q['turns'][0][0][6*i+7])**2)**.5 for i in range(3)]; check('相邻两车隔 1000', all(abs(x-1000) < 2 for x in g))
check('多人赛 4 局座位轮换一圈', len({tuple(g['seats']) for g in r}) == 4 and all(len({g['seats'][k] for g in r}) == 4 for k in range(4))); w = q['left'][q['seats'].index('d')]; check('一直不动的车到第 100 回合出局（没过过圈）', w in (100, -1), str(w))
r, p, e = run('duet', 'team', 'a=p20.exe+p21.exe', 'b=p21.exe+p21.exe'); v = next(v for k, v in e.items() if k.startswith('a_') and v.endswith('_1.txt') or k == 'a_0000_t_1.txt'); M = [l for l in v.splitlines() if l.startswith('msg')]
check('队友的消息晚一回合到，第一回合全 0，没写的按 0', M[0] == 'msg 0 0 0 0' and M[1] == 'msg 0 0 7 0' and M[6] == 'msg 5 -5 7 0', str(M[:4])); check('# 后面的话进转播，不进消息', p[0]['turns'][3][2]['say'][0] == '掩护我'); check('车号 0 / 1', v.split('\n')[0].endswith(' 1'))
o = p[0]['turns'][0][0]; c = p[0]['track'][0]; d = [round(((o[6*i]-c[0])**2+(o[6*i+1]-c[1])**2)**.5) for i in range(4)]; check('双车发车 500、500、1500、1500', max(abs(a-b) for a, b in zip(d, (500, 500, 1500, 1500))) <= 1, str(d))
r, p, e = run('duetbad', 'team', 'a=p20.exe+p22.exe', 'b=p21.exe+p21.exe'); check('双程序版一个程序出事，全队判负', r[0]['rank'] == [2, 1] and r[0]['why'] == '犯规', r[0]['fault'][0])
print(f'\n{ok} 条符合，{bad} 条不符')
