"""“写字楼的一天”场景生成器（主办方隐藏场景库用；种子开赛前冻结）。

python gen_day.py 种类 种子 > 场景.txt
种类：
  morning   早高峰：物业开 UPPEAK，大部分人从大堂上楼；老板 8 点多到；成群进门的人常把梯塞满
  lunch     午饭：前半段大家下楼吃饭，后半段回来；外卖小哥
  evening   下班：大部分人下到大堂；老板下班；有人在大堂乱按
  overtime  加班夜：人少、间隔长；老板在加班；保洁阿姨；年检报修
  repair    报修日：平时的客流，一两部梯轮流报修又修好（有时在车里有人的时候报修）
  mixed     混合：以上都有，再加上好奇的访客在车里按 20 楼
"""
import random
import sys

FLOORS = 20


def gen(kind, seed):
    r = random.Random(f'day:{kind}:{seed}')
    ev = []
    n = [0]
    dur = {'morning': 1200, 'lunch': 1200, 'evening': 1200, 'overtime': 1500, 'repair': 1200, 'mixed': 1500}[kind]

    def other(x, hi=FLOORS - 1):
        while True:
            f = r.randint(1, hi)
            if f != x:
                return f

    def arrive(t, src, dst, vip=False, w=None, tag='p'):
        n[0] += 1
        if t > 3600 or n[0] > 380:
            return
        w = w if w is not None else r.randint(45, 110)
        name = ('boss%d' % n[0]) if vip else ('%s%d' % (tag, n[0]))
        ev.append((t, 'ARRIVE %d %s %d %d %d%s' % (t, name, src, dst, w, ' VIP' if vip else '')))

    def poisson(t0, t1, rate, fn):
        t = t0
        while True:
            t += max(1, int(r.expovariate(rate)))
            if t >= t1:
                return
            fn(t)

    def boss_trip(t, src, dst):
        arrive(t, src, dst, vip=True, w=r.randint(70, 100))

    def group(t, src, k, dsts=None, heavy=True):
        for _ in range(k):
            d = r.choice(dsts) if dsts else other(src)
            arrive(t, src, d, w=r.randint(70, 120) if heavy else None)

    def visitor_presses_20(t):
        # 好奇的访客：车里按了 20 楼（没刷卡）。车里没人时事件无效
        ev.append((t, 'CARBTN %d %s 20' % (t, r.choice('ABC'))))

    if kind == 'morning':
        rate = r.uniform(0.07, 0.12)
        end = int(dur * r.uniform(0.6, 0.8))
        ev.append((0, 'MODE 0 UPPEAK'))
        ev.append((end, 'MODE %d NORMAL' % end))

        def f(t):
            if t < end and r.random() < 0.88:
                arrive(t, 1, other(1))
                if r.random() < 0.10:
                    group(t, 1, r.randint(4, 9))
            else:
                s = other(0)
                arrive(t, s, other(s))
        poisson(0, dur, rate, f)
        for _ in range(r.randint(1, 2)):
            boss_trip(r.randint(60, end), 1, 20)
    elif kind == 'lunch':
        rate = r.uniform(0.06, 0.11)
        half = dur // 2

        def f(t):
            x = r.random()
            if t < half and x < 0.75:
                arrive(t, other(1), 1)
            elif x < 0.75:
                arrive(t, 1, other(1))
                if r.random() < 0.08:
                    group(t, 1, r.randint(3, 6))
            elif x < 0.85:
                arrive(t, 1, other(1), tag='delivery')            # 外卖小哥
            else:
                s = other(0)
                arrive(t, s, other(s))
        poisson(0, dur, rate, f)
        if r.random() < 0.7:
            tb = r.randint(0, half)
            boss_trip(tb, 20, 1)
            boss_trip(min(3600, tb + r.randint(300, 600)), 1, 20)
    elif kind == 'evening':
        rate = r.uniform(0.07, 0.12)

        def f(t):
            x = r.random()
            if x < 0.85:
                arrive(t, other(1), 1)
                if r.random() < 0.06:
                    s = other(1)
                    group(t, s, r.randint(3, 7), dsts=[1])
            else:
                s = other(0)
                arrive(t, s, other(s))
        poisson(0, dur, rate, f)
        boss_trip(r.randint(200, dur - 100), 20, 1)
        for _ in range(r.randint(0, 6)):
            tp = r.randint(0, dur - 1)
            fl = r.randint(2, 19)
            ev.append((tp, 'HALLBTN %d %d %s' % (tp, fl, r.choice(['UP', 'DOWN']))))
    elif kind == 'overtime':
        rate = r.uniform(0.02, 0.045)

        def f(t):
            s = other(0) if r.random() < 0.6 else 1
            arrive(t, s, other(s), tag='ot')
        poisson(0, dur, rate, f)
        boss_trip(r.randint(0, 300), 20, other(20))
        boss_trip(r.randint(600, 1200), 1, 20)
        for _ in range(r.randint(2, 5)):                      # 保洁阿姨推车：重
            s = other(0)
            arrive(r.randint(0, dur - 1), s, other(s), w=r.randint(100, 120), tag='clean')
        c = r.choice('ABC')
        t0 = r.randint(100, 700)
        ev.append((t0, 'MAINT %d %s ON' % (t0, c)))
        t1 = t0 + r.randint(200, 600)
        ev.append((t1, 'MAINT %d %s OFF' % (t1, c)))
    elif kind == 'repair':
        rate = r.uniform(0.06, 0.10)

        def f(t):
            s = 1 if r.random() < 0.35 else other(0)
            arrive(t, s, other(s))
        poisson(0, dur, rate, f)
        for c in r.sample('ABC', r.randint(1, 2)):            # 最多两部同时坏，总有一部能用
            t0 = r.randint(30, dur - 300)
            ev.append((t0, 'MAINT %d %s ON' % (t0, c)))
            t1 = t0 + r.randint(90, 700)
            ev.append((t1, 'MAINT %d %s OFF' % (t1, c)))
        if r.random() < 0.5:
            src = r.choice([1, 20])
            boss_trip(r.randint(0, dur - 100), src, 21 - src)
    elif kind == 'mixed':
        rate = r.uniform(0.06, 0.10)
        peak = r.random() < 0.5
        end = int(dur * 0.4)
        if peak:
            ev.append((0, 'MODE 0 UPPEAK'))
            ev.append((end, 'MODE %d NORMAL' % end))

        def f(t):
            x = r.random()
            if peak and t < end and x < 0.7:
                arrive(t, 1, other(1))
            elif x < 0.2:
                arrive(t, other(1), 1)
            else:
                s = 1 if r.random() < 0.3 else other(0)
                arrive(t, s, other(s))
            if r.random() < 0.05:
                group(t, 1 if r.random() < 0.6 else other(0), r.randint(3, 8))
        poisson(0, dur, rate, f)
        for _ in range(r.randint(1, 3)):
            tb = r.randint(0, dur - 300)
            boss_trip(tb, r.choice([1, 1, other(20)]), 20)
            if r.random() < 0.7:
                boss_trip(min(3600, tb + r.randint(150, 500)), 20, r.choice([1, other(20)]))
        if r.random() < 0.7:
            c = r.choice('ABC')
            t0 = r.randint(100, dur - 300)
            ev.append((t0, 'MAINT %d %s ON' % (t0, c)))
            ev.append((t0 + 240, 'MAINT %d %s OFF' % (t0 + 240, c)))
    else:
        raise SystemExit('不认识的种类 ' + kind)
    if kind in ('mixed', 'lunch', 'evening', 'morning'):
        for _ in range(r.randint(1, 4)):
            visitor_presses_20(r.randint(30, dur - 30))
    ev.sort(key=lambda e: e[0])
    return '# 写字楼的一天 %s seed=%s\n' % (kind, seed) + '\n'.join(e[1] for e in ev) + '\n'


KINDS = ['morning', 'lunch', 'evening', 'overtime', 'repair', 'mixed']
NAMES = {'morning': '早高峰', 'lunch': '午饭', 'evening': '下班', 'overtime': '加班夜', 'repair': '报修日', 'mixed': '混合'}

if __name__ == '__main__':
    sys.stdout.write(gen(sys.argv[1], sys.argv[2]))
