"""随机场景生成器：python gen.py 种类 种子 [时长秒] > 场景.txt

种类：
  normal   平时：楼层间随机走动
  uppeak   早高峰：先切 UPPEAK，大部分人从 1 楼上去，最后切回 NORMAL
  lunch    午饭：大部分人下到 1 楼，再陆续回来
  boss     平时 + 几位老板（VIP）来回 20 楼
  maint    平时 + 电梯轮流报修
  prank    平时 + 很多人乱按按钮（车里乱按、厅外乱按）
  heavy    平时，但人多、体重大，经常满载
  mixed    以上全部混在一起
"""
import random
import sys

FLOORS = 20


def pick_floor(r, exclude, allow_boss=False):
    hi = FLOORS if allow_boss else FLOORS - 1
    while True:
        f = r.randint(1, hi)
        if f != exclude:
            return f


def gen(kind, seed, dur=900):
    r = random.Random(f'{kind}:{seed}')
    ev = []
    pid = [0]

    def arrive(t, src, dst, vip=False, w=None):
        pid[0] += 1
        w = w if w is not None else r.randint(45, 110)
        name = ('boss%d' % pid[0]) if vip else ('p%d' % pid[0])
        ev.append((t, 'ARRIVE %d %s %d %d %d%s' % (t, name, src, dst, w, ' VIP' if vip else '')))

    rate = {'normal': 0.12, 'uppeak': 0.18, 'lunch': 0.16, 'boss': 0.10, 'maint': 0.12,
            'prank': 0.10, 'heavy': 0.13, 'mixed': 0.15}[kind]
    rate *= r.uniform(0.6, 1.4)
    n_max = 380
    t = 0
    peak_end = int(dur * r.uniform(0.5, 0.8))
    if kind in ('uppeak', 'mixed') and (kind == 'uppeak' or r.random() < 0.5):
        ev.append((0, 'MODE 0 UPPEAK'))
        ev.append((peak_end, 'MODE %d NORMAL' % peak_end))
        upmode = True
    else:
        upmode = False
    while t < dur and pid[0] < n_max:
        t += max(1, int(r.expovariate(rate)))
        if t >= dur:
            break
        x = r.random()
        if kind == 'uppeak' or (upmode and t < peak_end and x < 0.75):
            if x < 0.8:
                arrive(t, 1, pick_floor(r, 1))
            else:
                s = pick_floor(r, 0)
                arrive(t, s, pick_floor(r, s))
        elif kind == 'lunch' or (kind == 'mixed' and x < 0.15):
            if t < dur / 2 and x < 0.7:
                arrive(t, pick_floor(r, 1), 1)
            elif x < 0.7:
                arrive(t, 1, pick_floor(r, 1))
            else:
                s = pick_floor(r, 0)
                arrive(t, s, pick_floor(r, s))
        else:
            s = pick_floor(r, 0, allow_boss=False)
            if r.random() < 0.35:
                s = 1
            d = pick_floor(r, s)
            w = r.randint(70, 120) if kind == 'heavy' else None
            arrive(t, s, d, w=w)
        if kind == 'heavy' and r.random() < 0.3:      # 一群人一起来
            src = 1 if r.random() < 0.6 else pick_floor(r, 0)
            for _ in range(r.randint(3, 8)):
                if pid[0] >= n_max:
                    break
                arrive(t, src, pick_floor(r, src), w=r.randint(70, 120))
    if kind in ('boss', 'mixed'):
        for _ in range(r.randint(1, 4) if kind == 'boss' else r.randint(0, 2)):
            tb = r.randint(0, dur - 1)
            src = r.choice([1, 1, pick_floor(r, 20)])
            arrive(tb, src, 20, vip=True, w=r.randint(70, 100))
            if r.random() < 0.7:
                tb2 = min(3600, tb + r.randint(120, 400))
                arrive(tb2, 20, r.choice([1, pick_floor(r, 20)]), vip=True, w=r.randint(70, 100))
    if kind in ('maint', 'mixed'):
        for _ in range(r.randint(1, 3)):
            c = r.choice('ABC')
            t0 = r.randint(0, dur - 1)
            ev.append((t0, 'MAINT %d %s ON' % (t0, c)))
            if r.random() < 0.8:
                t1 = min(3600, t0 + r.randint(60, 400))
                ev.append((t1, 'MAINT %d %s OFF' % (t1, c)))
    if kind in ('prank', 'mixed'):
        for _ in range(r.randint(5, 40) if kind == 'prank' else r.randint(0, 10)):
            tp = r.randint(0, dur - 1)
            if r.random() < 0.5:
                ev.append((tp, 'CARBTN %d %s %d' % (tp, r.choice('ABC'), r.randint(1, FLOORS))))
            else:
                f = r.randint(1, FLOORS)
                d = 'UP' if f == 1 else ('DOWN' if f == FLOORS else r.choice(['UP', 'DOWN']))
                ev.append((tp, 'HALLBTN %d %d %s' % (tp, f, d)))
            if r.random() < 0.15:     # 连按
                for k in range(r.randint(2, 6)):
                    ev.append((tp + k, 'CARBTN %d %s %d' % (tp + k, r.choice('ABC'), r.randint(1, FLOORS))))
    ev.sort(key=lambda e: e[0])
    return '# %s seed=%s dur=%d\n' % (kind, seed, dur) + '\n'.join(e[1] for e in ev) + '\n'


KINDS = ['normal', 'uppeak', 'lunch', 'boss', 'maint', 'prank', 'heavy', 'mixed']

if __name__ == '__main__':
    kind = sys.argv[1]
    seed = sys.argv[2]
    dur = int(sys.argv[3]) if len(sys.argv) > 3 else 900
    sys.stdout.write(gen(kind, seed, dur))
