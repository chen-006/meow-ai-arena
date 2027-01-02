"""README"值得先知道的数"：全部用裁判的动态库实算出来。python -X utf8 算常数.py"""
import ctypes as ct, pathlib, math
I=ct.c_int; P=ct.POINTER(I); L=ct.CDLL(str(pathlib.Path(__file__).resolve().parent.parent/'referee.dll')); L.race_make.restype=ct.c_void_p; L.race_make.argtypes=[I,P,I,I,P,I]; L.race_read.argtypes=[ct.c_void_p,P]; L.race_step.argtypes=[ct.c_void_p,P,P]
def sim(cmds, pods=1, solo=0, track=((0,0),(100000,0),(50000,50000))):
    xy=[v for p in track for v in p]; h=L.race_make(len(track),(I*len(xy))(*xy),3,pods,(I*pods)(*range(pods)),solo); o=(I*(6*pods))(); info=(I*(4*pods))(); out=[]; L.race_read(h,o); out.append(list(o))
    for c in cmds:
        c=c(out[-1]) if callable(c) else c; L.race_step(h,(I*(3*pods))(*c),info); L.race_read(h,o); out.append(list(o))
    return out
go=lambda w:(lambda o:[o[0]+100000,o[1],w])
a=sim([go(200)]*60); v=[x[2] for x in a]; print('全油门每回合速度',v[:12],'…最高',max(v),'到九成要',next(i for i,x in enumerate(v) if x>=.9*max(v)),'回合')
b=sim([go(100)]*60); print('推力 100 最高速度',max(x[2] for x in b))
c=sim([go(200)]*40+[go(0)]*40); x0=c[40][0]; print('从最高速松油门还滑',c[-1][0]-x0,'；速度减半用',next(i for i in range(40) if c[40+i][2]<=max(v)/2),'回合')
d=sim([go(200)]*40+[go(650)]+[go(200)]*20); print('最高速时加速：',[x[2] for x in d[40:50]],'20 回合多走',d[61][0]-a[60][0]-a[1][0]*0-(a[60][0]-a[60][0]), d[-1][0]-sim([go(200)]*61)[-1][0])
e=sim([go(650)]+[go(200)]*30); print('起步就加速，30 回合后多走',e[-1][0]-sim([go(200)]*31)[-1][0], [x[2] for x in e[:6]])
s=sim([go(200)]*40+[go(-1)]+[go(200)]*30); print('最高速时开一次盾，30 回合后少走',sim([go(200)]*71)[-1][0]-s[-1][0],[x[2] for x in s[40:48]])
u=sim([go(200)]*40+[(lambda o:[o[0]-100000,o[1]+1,200])]*40); X=[x[0] for x in u[40:]]; print('最高速掉头：车头转过来',next(i for i in range(40) if abs(u[40+i][4]-180)<=1),'回合；往回走从第',X.index(max(X)),'回合开始，冲出去',max(X)-X[0])
