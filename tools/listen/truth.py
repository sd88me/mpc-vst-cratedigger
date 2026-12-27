# what is really playing in each stretch of bars, from the separated parts
import numpy as np,json,subprocess,glob,os
SR=11025;S=('drums','bass','other','vocals')
def load(n):
    z=np.load('stems/%s.npz'%n);return {k:z[k].astype(np.float32) for k in S},np.fromfile('stems/%s.mix.f32'%n,np.float32)
def halves(st,bars):                        # level of each part in each half bar, dB against the record's loud bars
    P=[]
    for a,b,_ in bars:
        m=(a+b)/2;P.append([[10*np.log10(np.mean(st[k][int(x*SR):max(int(x*SR)+1,int(y*SR))]**2)+1e-10) if int(y*SR)<=len(st[k]) else -100 for k in S] for x,y in((a,m),(m,b))])
    P=np.array(P);tot=10*np.log10((10**(P/10)).sum(2)+1e-10);return P-np.percentile(tot,90)
def truth(P,s,L):                           # P: bars x 2 x 4 -> which descriptions are true of bars s..s+L
    w=P[s:s+L].reshape(-1,4);e=10**(w/10);D,B,O,V=e.mean(0);tot=e.sum(1);db=lambda x:10*np.log10(x+1e-10)
    on=lambda i,th=-22:(w[:,i]>th).mean()       # share of half bars in which the part is heard
    loud=db(e.sum(1).mean())>-16
    return dict(
      BREAK=bool(loud and on(0)>=.99 and db(D)-db(B+O+V)>=8),
      BASSLINE=bool(loud and on(1)>=.75 and db(B)-db(O+V)>=2 and on(3,-20)<=.25),
      MELODIC=bool(db(e.sum(1).mean())>-20 and on(2)>=.75 and db(O)-db(D)>=3 and db(O)-db(V)>=6),
      VOCAL=bool(on(3,-14)>=.6 and db(V)-db(D+B+O)>=-5),
      FULL=bool(loud and on(0)>=.9 and on(1)>=.9 and on(2)>=.9 and max(db(D),db(B),db(O))-min(db(D),db(B),db(O))<=9))
def names(): return sorted(os.path.basename(f)[:-4] for f in glob.glob('stems/*.npz') if 'tmp' not in f)
def dump(exe,n): return json.loads(subprocess.run([exe,'stems/%s.mix.f32'%n],capture_output=True,text=True,check=True).stdout)
