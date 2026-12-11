import sys,re
def compact(path, tmax=10**9, skip=('DISPLAY',)):
    out=[]; run={}
    for l in open(path,encoding='utf-8'):
        e=l.split(); t=int(e[0]); k=e[1]
        if t>tmax: break
        if k in skip: continue
        if k=='ARRIVE_AT':
            c=e[2]
            if out and out[-1][0]=='MV' and out[-1][1]==c: out[-1][3]=e[3]; out[-1][5]=t
            else: out.append(['MV',c,None,e[3],None,t])
            continue
        if k=='DEPART': out.append(['MV',e[2],e[3],e[3],t,t]); continue
        out.append(['L',l.rstrip()])
    for o in out:
        print(f'{o[4]}-{o[5]} {o[1]} move {o[2]}->{o[3]}' if o[0]=='MV' else o[1])
if __name__=='__main__':
    compact(sys.argv[1], int(sys.argv[2]) if len(sys.argv)>2 else 10**9)
