"""模拟日志 → 页面数据 data_<雷>.js（全部车、乘客、门、灯、重按、报修、停摆/宕机）。
用法（在本目录下）：python -X utf8 build_data.py [雷名...]   读 ../work/<雷>/{clean,bug}.log
右下角的差分头像取自仓库 art/outfits/elevator/<角色>/格子衫/（自动裁出脸部、内嵌进 data_<雷>.js）。"""
import base64, io, json, os, sys
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.join(HERE, '..', 'work')
PERSONA = os.path.join(HERE, '..', '..', '..', 'art', 'outfits', 'elevator', '{}', '格子衫')
WHO = {'step1': '阶跃', 'step3': '阶跃', 'minimax3': 'MiniMax', 'deepseek5': 'DeepSeek', 'neon4': 'Gemini', 'neon3': 'Gemini',
       'astra1': 'Astra', 'doubao': '豆包',
       # 补做段（野雷）
       'ds_boss11': 'DeepSeek', 'ds_boss': 'DeepSeek', 'ds_reverse': 'DeepSeek', 'opus_morning': 'Opus', 'kimi_idle': 'Kimi',
       'step_boss': '阶跃', 'step_lamp': '阶跃', 'astra_rescue': 'Astra',
       # 12-09 补做
       'opus2': 'Opus', 'minimax3_stall': 'MiniMax'}
FACES = {'shock': '06_震惊.png', 'awk': '11_尴尬地笑.png'}


def parse(path):
    cars = {c: {'keys': [[0, 1]], 'doors': [], 'maint': [], 'halts': [], 'disp': []} for c in 'ABC'}
    pax, lamps, calls, rep, modes = {}, [], [], [], []
    occ = {c: [] for c in 'ABC'}            # 车里的乘客槽位
    waiting = {}                              # floor -> {slot: pid}
    out = {'stall': None, 'crash': None}
    cur_door = {}
    end = 0
    for line in open(path, encoding='utf-8'):
        e = line.split()
        if not e: continue
        t, k = int(e[0]), e[1]; end = t
        if k == 'ARRIVE':
            src = int(e[3]); w = waiting.setdefault(src, {})
            slot = next(i for i in range(99) if i not in w); w[slot] = e[2]
            pax[e[2]] = {'id': e[2], 'src': src, 'dst': int(e[4]), 'w': int(e[5]), 'vip': e[6] == 'VIP', 't': t, 'q': slot,
                         'board': None, 'car': None, 'slot': None, 'alight': None, 'af': None, 'ok': None, 'as': 0}
        elif k in ('DEPART', 'ARRIVE_AT', 'HALT') and e[2] in cars:
            cars[e[2]]['keys'].append([t, int(e[3])])
            if k == 'HALT': cars[e[2]]['halts'].append([t, int(e[3])])
        elif k == 'STOP':
            c = e[2]; cars[c]['keys'].append([t, int(e[3])])
            d = {'stop': t, 'floor': int(e[3]), 'ann': int(e[4].split('=')[1]), 'ind': e[5].split('=')[1], 'open': None, 'close': None, 'closed': None}
            cars[c]['doors'].append(d); cur_door[c] = d
        elif k == 'OPEN' and e[2] in cur_door: cur_door[e[2]]['open'] = t
        elif k == 'CLOSE' and e[2] in cur_door: cur_door[e[2]]['close'] = t
        elif k == 'CLOSED' and e[2] in cur_door: cur_door[e[2]]['closed'] = t
        elif k == 'BOARD':
            c, p = e[2], pax[e[3]]
            slot = next(i for i in range(99) if i not in occ[c]); occ[c].append(slot) if False else None
            occ[c] = occ[c] + [slot]
            p.update(board=t, car=c, slot=slot)
            w = waiting.get(p['src'], {}); [w.pop(s) for s in [s for s, q in w.items() if q == p['id']]]
        elif k == 'ALIGHT':
            c, p = e[2], pax[e[3]]
            occ[c].remove(p['slot'])
            p.update(alight=t, af=int(e[4]), ok=e[5] == 'OK')
            p['as'] = sum(1 for q in pax.values() if q is not p and q['af'] == p['af'] and q['alight'] is not None and t - q['alight'] < 10)
        elif k == 'LAMP': lamps.append([t, int(e[2]), e[3], e[4] == 'ON'])
        elif k == 'HALLCALL': calls.append([t, int(e[2]), e[3], e[5] if len(e) > 5 else ''])
        elif k == 'REPRESS': rep.append([t, e[2], e[3]])
        elif k == 'MAINT': cars[e[2]]['maint'].append([t, e[3] == 'ON'])
        elif k == 'MODE': modes.append([t, e[2]])
        elif k == 'DISPLAY' and e[2] in cars: cars[e[2]]['disp'].append([t, line.rstrip('\n').split(' ', 3)[3].strip().strip("'")])
        elif k == 'STALL': out['stall'] = t
        elif k == 'CRASH': out['crash'] = [t, line.split(' ', 2)[2].strip().strip('"')]
    for c in cars.values():   # 去掉同一时刻重复的关键帧
        ks = []
        for kf in sorted(c['keys'], key=lambda x: x[0]):
            if ks and ks[-1] == kf: continue
            ks.append(kf)
        c['keys'] = ks
    out.update(cars=cars, pax=list(pax.values()), lamps=lamps, calls=calls, rep=rep, modes=modes, end=end)
    return out


def portrait(who, name, size=360):
    im = Image.open(os.path.join(PERSONA.format(who), name)).convert('RGBA')
    W = im.width; a = im.getchannel('A'); l, top, r, b = a.getbbox()
    head = a.crop((0, top, W, top + int(0.22 * W))).point(lambda v: 255 if v > 128 else 0)
    hl, _, hr, _ = head.getbbox(); cx = (hl + hr) / 2; s = int(0.56 * W)
    x0 = int(min(max(0, cx - s / 2), W - s)); y0 = max(0, top - int(0.03 * W))
    im = im.crop((x0, y0, x0 + s, y0 + s))
    im.thumbnail((size, size), Image.LANCZOS)
    b = io.BytesIO(); im.save(b, 'PNG', optimize=True)
    return 'data:image/png;base64,' + base64.b64encode(b.getvalue()).decode()


if __name__ == '__main__':
    # 不带参数时处理 ../work/ 里所有有画面配置的段；ds_boss 只跑了模拟、没有画面配置，要的话单独指定
    for m in sys.argv[1:] or [d for d in os.listdir(WORK) if d in WHO and d != 'ds_boss']:
        d = os.path.join(WORK, m)
        out = {k: parse(os.path.join(d, f'{k}.log')) for k in ('clean', 'bug') if os.path.exists(os.path.join(d, f'{k}.log'))}
        out['img'] = {k: portrait(WHO[m], f) for k, f in FACES.items()}
        with open(os.path.join(HERE, f'data_{m}.js'), 'w', encoding='utf-8') as f:
            f.write('window.DATA = ' + json.dumps(out, ensure_ascii=False) + ';\n')
        print(m, {k: (len(v['pax']), v['end'], v['stall'], v['crash'] and v['crash'][0]) for k, v in out.items() if k != 'img'})
