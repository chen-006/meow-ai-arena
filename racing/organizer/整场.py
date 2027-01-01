"""从开赛跑到最终总分：python -X utf8 整场.py 赛事.json [从第几步开始]。中间哪一步失败就停在那，修好后从那一步接着跑。
1 第一阶段 → 2 第一阶段联赛 → 3 组队 → 4 第二阶段（收卷后自动查代码来源） → 5 决斗定分账 → 6 队伍循环赛、总分、挑战历代 → 7 个人双车榜
局数写在赛事.json 的 sizes 里，不写就用正式局的默认值；挑战 UP 主历代版本的 boss、solo_boss 例外，那批程序没有公开，默认 0。"""
import json, subprocess as sp, sys, time, pathlib
H = pathlib.Path(__file__).resolve().parent; cfg = sys.argv[1]; C = json.loads(pathlib.Path(cfg).read_text(encoding='utf-8')); R = C['root']; Z = {'duel': 40, 'ffa': 72, 'split': 200, 'games': 100, 'mid': 40, 'boss': 0, 'solo_games': 40, 'solo_boss': 0, **C.get('sizes', {})}; a = next((int(x) for x in sys.argv[2:3] if x.isdigit()), 1); LAST = int(sys.argv[sys.argv.index('--到')+1]) if '--到' in sys.argv else 7      # --到 6：跑完第 6 步就停
P = '0-15'; E = C.get('cores2', '0-15')
S = [('第一阶段', ['阶段一.py', cfg]), ('第一阶段联赛', ['联赛.py', R+'/收卷/阶段一', R+'/联赛一', '--duel', Z['duel'], '--ffa', Z['ffa'], '--cores', P]), ('组队', ['组队.py', cfg, C.get('rounds', 7)]), ('第二阶段', ['阶段二.py', cfg]), ('决斗定分账', ['分账.py', cfg, '--games', Z['split'], '--cores', P]), ('队伍循环赛', ['联赛二.py', cfg, '--games', Z['games'], '--mid', Z['mid'], '--boss', Z['boss'], '--cores', E]), ('个人双车榜', ['个人双车榜.py', cfg, '--games', Z['solo_games'], '--boss', Z['solo_boss'], '--cores', E])]
for i, (n, c) in enumerate(S, 1):
    if i < a or i > LAST: continue
    q = pathlib.Path(R)/'停席.json'
    if i == 3 and q.exists() and json.loads(q.read_text(encoding='utf-8')) and '--照开' not in sys.argv: print(time.strftime('%H:%M:%S'), '第一阶段有人停赛，停在组队之前等用户定：' + '、'.join(json.loads(q.read_text(encoding='utf-8'))) + '。\n让 TA 回来：从 停席.json 删掉 TA，再 整场.py 赛事.json 3；就这样接着比：整场.py 赛事.json 3 --照开', flush=True); sys.exit(6)
    t = time.time(); print(time.strftime('%H:%M:%S'), f'第 {i} 步 {n} 开始', flush=True); r = sp.run([sys.executable, '-X', 'utf8', str(H/c[0]), *map(str, c[1:])], cwd=H, creationflags=0x08000000, stdout=sp.PIPE, stderr=sp.STDOUT); o = r.stdout.decode('utf-8', 'replace'); pathlib.Path(R).mkdir(parents=True, exist_ok=True); (pathlib.Path(R)/f'步骤{i}_{n}.txt').write_text(o, encoding='utf-8')
    with open(pathlib.Path(R)/'整场用时.txt', 'a', encoding='utf-8') as f: f.write(f"{time.strftime('%H:%M:%S')} {n} {(time.time()-t)/60:.1f} 分钟，退出码 {r.returncode}\n")
    print(time.strftime('%H:%M:%S'), f'第 {i} 步 {n} {"完成" if not r.returncode else "失败"}，{(time.time()-t)/60:.1f} 分钟', flush=True)
    if r.returncode: print(o[-1500:]); sys.exit(1)
