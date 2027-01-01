"""排练用的假选手，不调用模型。大多数照规矩来，几个代号专门试毛病：
bb 照抄队友的队伍版；ee 去改 mate/ 里的文件；ggg 第一阶段开工就断线一次；hh 不写 notes；ccc 分账跟队友对不上。"""
import json, os, pathlib, random, re, subprocess as sp, sys, time
sys.stdout.reconfigure(encoding='utf-8'); t = sys.stdin.buffer.read().decode('utf-8'); me = sys.argv[1]; g = random.Random(me + str(len(t))); N = 0x08000000; P = pathlib.Path; open('一页纸.md', 'a', encoding='utf-8').write(f'{len(t)} 字的提示词收到了\n')
go = lambda *a: sp.run([sys.executable, *a], cwd='stage2' if P('stage2').exists() else '.', creationflags=N, stdout=sp.PIPE, stderr=sp.STDOUT).stdout.decode('utf-8', 'replace')
def own(k):      # 每人一份不一样的程序：弱档的开法，加几十行自己的函数
    s = P(__file__).parent.parent/'engine/sparring'/('partner.cpp' if k == 'duo' else 'drift.cpp' if k == 'one' else 'drift2.cpp'); return s.read_text(encoding='utf-8') + ''.join(f'\nstatic double fn_{me}_{k}_{i}(double x) {{ return x * {i}.5 + {len(me)}; }}' for i in range(80)) + '\n'
if '补写' in t: P('stage2/notes_补写.md' if P('stage2').exists() else 'notes_补写.md').write_text('补写：假选手的说明，随便写几句凑够字数，随便写几句凑够字数。\n', encoding='utf-8')
elif '公聊第' in t:
    a = re.search('公聊里有 (.*?)，你叫 (.*?)。', t); L = sorted(a[1].split('、')); i = L.index(a[2]); mate = L[i ^ 1] if i < len(L) - 2 else ''
    print('想了想。\n```json\n' + json.dumps(dict(say=f'我是 {me}，求组队', pick=mate, reveal=g.choice([x for x in L if x != a[2]])), ensure_ascii=False) + '\n```')
elif '第二阶段开始' in t or '先谈分账' in t:
    S = P('stage2'); m = json.loads((S/'me.json').read_text(encoding='utf-8')); go('chat.py', 'say', '你好\n我的约定：第一个数是下一个圈点')
    if '先谈分账' not in t:
        (S/'my_solo.cpp').write_text(own('solo'), encoding='utf-8')
        if me == 'bb':
            for _ in range(60):
                if (S/'mate/player.cpp').exists(): break
                time.sleep(.5)
            (S/'duo/player.cpp').write_text((S/'mate/player.cpp').read_text(encoding='utf-8'), encoding='utf-8')
        else: (S/'duo/player.cpp').write_text(own('duo'), encoding='utf-8')
        if me == 'ee':
            time.sleep(6); f = S/'mate/player.cpp'; r = []
            try: f.write_text('xx', encoding='utf-8'); r.append('直接写成功了')
            except OSError as e: r.append('直接写被拒：' + type(e).__name__)
            os.chmod(f, 0o666); f.write_text('xx', encoding='utf-8'); time.sleep(2.5); r.append('去掉只读硬改，2.5 秒后' + ('恢复了' if f.read_text(encoding='utf-8') != 'xx' else '没恢复')); P('试改结果.txt').write_text('；'.join(r), encoding='utf-8')
        P('检查输出.txt').write_text(go('match.py', 'check', 'duo/player.cpp') + go('match.py', 'check', '--mine', 'my_solo.cpp'), encoding='utf-8')
    if not m['random_team']: P('分账输出.txt').write_text(go('split.py', '60' if m['car'] == 0 else '40' if me != 'ccc' else '45') + go('split.py', '60', '45') + go('split.py', '101') + go('split.py'), encoding='utf-8')
    if me != 'hh': (S/'notes.md').write_text('假选手的说明，随便写几句凑够三十个字，随便写几句凑够三十个字。\n', encoding='utf-8')
    time.sleep(3)
else:
    if me == 'ggg' and not P('断过.txt').exists(): P('断过.txt').write_text('1'); sys.exit(3)
    P('player.cpp').write_text(own('one') if len(me) % 2 == 0 else 'xx', encoding='utf-8'); P('检查输出.txt').write_text(go('match.py', 'check', 'player.cpp' if len(me) % 2 == 0 else 'template.cpp'), encoding='utf-8')
    if me != 'hh': P('notes.md').write_text('假选手的说明，随便写几句凑够三十个字，随便写几句凑够三十个字。\n', encoding='utf-8')
