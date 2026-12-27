# the plugin's own pads (C++), judged by the separated parts. A pad that says LOOP where the record has one counts as missed.
import sys,concurrent.futures as cf;from truth import *
exe=sys.argv[1];pre=sys.argv[2] if len(sys.argv)>2 else '';M={'BREAK':'BREAK','MELODIC':'MELODIC','FULL MIX':'FULL','VOCAL':'VOCAL','BASSLINE':'BASSLINE','BREAKDOWN':'BREAKDOWN'}
def tr2(P,s,L,k,us):
    if k!='BREAKDOWN': return truth(P,s,L)[k]
    w=P[s:s+L].reshape(-1,4);e=10**(w/10);D=e.mean(0);db=lambda x:10*np.log10(x+1e-10)
    out=any(us[i] and (w[:,i]>-22).mean()<=.13 for i in(0,1));return bool(out and db(e.sum(1).mean())>-20 and db(D[0])-db(D[1:].sum())<8)
def one(n):
    st,_=load(n);d=dump(exe,n);P=halves(st,d['bars']);v=[b[2] for b in d['bars']];nb=len(P);us=[(P[[i for i in range(nb) if v[i]]][...,i]>-22).mean()>=.6 for i in(0,1)];R={}
    for lab,k in M.items():
        L=2 if k=='BREAK' else 4;ex=[tr2(P,s,L,k,us) for s in range(nb-L+1) if all(v[s:s+L])];have=any(ex);pk=[p for p in d['pads'] if p[0]==lab];ok=bool(pk) and tr2(P,pk[0][1],pk[0][2],k,us)
        R[lab]=(('ok' if ok else 'WRONG' if have else 'false') if pk else 'missed' if have else '-',have,ok,bool(pk))
    return n,d['bpm'],R,d['ms']
if __name__=='__main__':
    N=[n for n in names() if (n.startswith('t-') if pre=='t' else not n.startswith('t-'))]
    with cf.ProcessPoolExecutor(6) as p: res=list(p.map(one,N))
    if len(N)<40:
        print('%-16s %5s  '%('record','bpm')+' '.join('%-9s'%k for k in M))
        for n,b,R,_ in res: print('%-16s %5.1f  '%(n,b)+' '.join('%-9s'%R[k][0] for k in M))
    for k in M: c=[R[k] for _,_,R,_ in res];print('%-9s right %3d of %3d; labelled when there is none: %d of %d; labels that are right: %d of %d'%(k,sum(x[2] for x in c),sum(x[1] for x in c),sum(x[3] and not x[1] for x in c),sum(not x[1] for x in c),sum(x[2] for x in c),sum(x[3] for x in c)))
    print('slowest analysis %.1f s'%(max(r[3] for r in res)/1000))
