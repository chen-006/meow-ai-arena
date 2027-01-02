"""N 辆车规则的另一份独立写法（纯 Python，角度用弧度、碰撞从大车号往小车号找、过点用"线段到圆心的最近距离"判，写法照社区 Go 版裁判），
拿来跟 race.hpp 逐回合核对：1v1、4 车两队、4 车和 6 车各自为战。随机指令，故意往一起挤。
python -X utf8 另一份实现.py [每种局数]"""
import math, random, ctypes as ct, pathlib, sys, json, concurrent.futures as cf
H = pathlib.Path(__file__).resolve().parent; I = ct.c_int; P = ct.POINTER(I)
class Pod: pass
class Py:
    def __init__(s, cps, team, solo, laps=3):
        s.cp = [tuple(map(float, c)) for c in cps]; s.n = len(cps); s.need = s.n*laps; s.team = team; s.solo = solo; s.t = 0; s.age = [0]*(max(team)+1); s.q = []; P_ = len(team)
        (x0, y0), (x1, y1) = s.cp[0], s.cp[1]; D = math.hypot(x1-x0, y1-y0)
        for i in range(P_):
            p = Pod()
            if solo:
                th = math.atan2(y0-y1, x0-x1) + (i-(P_-1)/2)*2*math.asin(500/D); x, y = x1+D*math.cos(th), y1+D*math.sin(th)
            else:
                k = (500+1000*(i//2))*(1 if i % 2 else -1); x, y = x0-(y1-y0)/D*k, y0+(x1-x0)/D*k
            p.x, p.y = math.floor(x+.5), math.floor(y+.5); p.vx = p.vy = 0.; p.a = 0.; p.passed = 0; p.sh = 0; p.boost = 1; p.st = 0; p.leg = p.done = 1e9; p.left = 0; s.q.append(p)
    def near(s, i, fx, fy, t0, t1):
        p = s.q[i]; cx, cy = s.cp[(p.passed+1) % s.n]; dx, dy = p.x-fx, p.y-fy; l = dx*dx+dy*dy; u = 0 if l == 0 else min(1, max(0, ((cx-fx)*dx+(cy-fy)*dy)/l))
        if (fx+u*dx-cx)**2+(fy+u*dy-cy)**2 >= 360000: return
        lo, hi = 0., u                                            # 二分求入圈时刻
        if (fx-cx)**2+(fy-cy)**2 < 360000: hi = 0.
        else:
            for _ in range(60):
                m = (lo+hi)/2
                if (fx+m*dx-cx)**2+(fy+m*dy-cy)**2 < 360000: hi = m
                else: lo = m
        w = s.t-1+t0+(t1-t0)*hi; p.passed += 1; s.age[s.team[i]] = 0
        if p.passed == s.need-1: p.leg = w
        if p.passed == s.need: p.done = w
    def step(s, cmd):
        q = s.q; live = [i for i in range(len(q)) if not q[i].st]
        for i in live:
            p = q[i]; X, Y, w = cmd[3*i:3*i+3]
            if X == p.x and Y == p.y: return 3+i
        for i in live:
            p = q[i]; X, Y, w = cmd[3*i:3*i+3]; a = math.atan2(Y-p.y, X-p.x)
            if s.t:
                d = (a-p.a+math.pi) % (2*math.pi)-math.pi; m = math.radians(18); a = p.a+max(-m, min(m, d))
            p.a = a
            if w == -1: p.sh = 4
            elif w == 650:
                if p.sh > 0: w = 0
                elif p.boost: p.boost = 0
                else: w = 200
            if p.sh > 0: w = 0
            p.vx += math.cos(a)*w; p.vy += math.sin(a)*w
        s.t += 1; s.age = [a+1 for a in s.age]; f = {i: (q[i].x, q[i].y, 0.) for i in live}; now = 0.
        for _ in range(400):
            best = 1-now; pair = None
            for ii in range(len(live)-1, 0, -1):
                for jj in range(ii-1, -1, -1):
                    a, b = q[live[ii]], q[live[jj]]; dx, dy, vx, vy = b.x-a.x, b.y-a.y, b.vx-a.vx, b.vy-a.vy; L = dx*dx+dy*dy; d = dx*vx+dy*vy
                    if L <= 640000-1e-4: t = 0.
                    else:
                        if d >= 0: continue
                        V = vx*vx+vy*vy; det = d*d-V*(L-640000)
                        if det <= 0: continue
                        t = max(0., (-d-math.sqrt(det))/V)
                    if t < best or (t == best and pair): best, pair = t, (live[jj], live[ii])
            for i in live: q[i].x += q[i].vx*best; q[i].y += q[i].vy*best
            if not pair: break
            now += best; a, b = q[pair[0]], q[pair[1]]; dx, dy = b.x-a.x, b.y-a.y; D = math.hypot(dx, dy); nx, ny = dx/D, dy/D; ma, mb = (.1 if a.sh == 4 else 1), (.1 if b.sh == 4 else 1)
            F = (nx*(a.vx-b.vx)+ny*(a.vy-b.vy))/(ma+mb); F += max(F, 120.); a.vx -= nx*F*ma; a.vy -= ny*F*ma; b.vx += nx*F*mb; b.vy += ny*F*mb
            if D <= 800: e = (800-D)/2+5e-6; a.x -= nx*e; a.y -= ny*e; b.x += nx*e; b.y += ny*e
            for i in pair: s.near(i, *f[i][:2], f[i][2], now); f[i] = (q[i].x, q[i].y, now)
            if 1-now <= 1e-12: break
        for i in live:
            p = q[i]; p.x = float(math.floor(p.x+.5)); p.y = float(math.floor(p.y+.5)); p.vx = float(math.trunc(p.vx*.85)); p.vy = float(math.trunc(p.vy*.85)); s.near(i, *f[i][:2], f[i][2], 1.)
            if p.sh: p.sh -= 1
        if s.solo:
            for i in live:
                p = q[i]; k = s.age[s.team[i]] >= 100+(p.passed > 0)
                if p.passed >= s.need: p.st = 1; p.left = s.t; p.vx = p.vy = 0.
                elif k: p.st = 2; p.left = s.t; p.vx = p.vy = 0.
        return -1
    def key(s, i):
        p = s.q[i]; cx, cy = s.cp[(p.passed+1) % s.n]
        prog = (p.passed, -p.leg if p.passed == s.need-1 else 0, -((p.x-cx)**2+(p.y-cy)**2))
        return (2, -p.done) if p.st == 1 else (1, *prog) if p.st == 0 else (0, p.left, *prog)
    def ranks(s): K = [s.key(i) for i in range(len(s.q))]; return [1+sum(k > K[i] for k in K) for i in range(len(K))]
def lib():
    L = ct.CDLL(str(H.parent/'referee.dll')); L.race_make.restype = ct.c_void_p; L.race_make.argtypes = [I, P, I, I, P, I]; L.race_caphits.restype = ct.c_longlong
    for f in ('race_free', 'race_caphits'): getattr(L, f).argtypes = [ct.c_void_p]
    for f in ('race_read', 'race_ranks', 'race_state'): getattr(L, f).argtypes = [ct.c_void_p, P]
    L.race_step.argtypes = [ct.c_void_p, P, P]; return L
def game(a):
    team, solo, seed = a; L = lib(); R = random.Random(seed); M = [list(zip(*[iter(map(int, l.split()[1:]))]*2)) for l in (H.parent.parent/'tournament/maps/对抗_13张官方.txt').read_text(encoding='utf-8').splitlines() if l.strip() and l[0] != '#']; m = [(x+R.randint(-30, 30), y+R.randint(-30, 30)) for x, y in R.choice(M)]; n = len(team); xy = [v for p in m for v in p]
    h = L.race_make(len(m), (I*len(xy))(*xy), 3, n, (I*n)(*team), solo); z = Py(m, team, solo); o = (I*(6*n))(); info = (I*(4*n))(); diff = 0; turns = 0; hot = R.random() < .5; ends = 0; same = None
    while True:
        cmd = []
        for i in range(n):
            p = z.q[i]; cx, cy = z.cp[(p.passed+1) % z.n]
            if hot and R.random() < .5: k = R.choice([j for j in range(n) if j != i]); cx, cy = z.q[k].x+z.q[k].vx, z.q[k].y+z.q[k].vy       # 冲着别人去
            X, Y = int(cx-3*p.vx+R.randint(-300, 300)), int(cy-3*p.vy+R.randint(-300, 300)); cmd += [X, Y+(X == p.x and Y == p.y), R.choice([200]*12+[-1, 650, R.randint(0, 200)])]
        r = L.race_step(h, (I*(3*n))(*cmd), info); z.step(cmd); L.race_read(h, o); turns += 1
        me = [v for p in z.q for v in (int(p.x), int(p.y), int(p.vx), int(p.vy), (p.passed+1) % z.n)]; it = [o[6*i+k] for i in range(n) for k in (0, 1, 2, 3, 5)]
        if me != it: diff = 1; break
        if [info[3*i+k] for i in range(n) for k in (0, 2)] != [v for p in z.q for v in (p.passed, p.boost)]: diff = 2; break
        if r != 2 or turns >= 500: break
    if not diff and solo: k = (I*n)(); L.race_ranks(h, k); same = list(k) == z.ranks()
    c = L.race_caphits(h); L.race_free(h); return diff, turns, c, same
if __name__ == '__main__':
    N = int(sys.argv[1]) if len(sys.argv) > 1 else 300
    with cf.ProcessPoolExecutor(12) as ex:
        for name, team, solo in (('1v1', [0, 1], 0), ('4 车两队', [0, 0, 1, 1], 0), ('4 车各自为战', [0, 1, 2, 3], 1), ('6 车各自为战', list(range(6)), 1)):
            r = list(ex.map(game, [(team, solo, s) for s in range(N)], chunksize=8)); d = [x for x in r if x[0]]
            print(f'{name}：{N} 局 {sum(x[1] for x in r)} 回合，跑偏 {len(d)} 局' + (f'（在第 {sorted(x[1] for x in d)[:12]} 回合）' if d else '') + f'，碰到连撞上限 {sum(x[2] for x in r)} 次' + (f'，名次不一致 {sum(x[3] is False for x in r)} 局' if solo else ''))
