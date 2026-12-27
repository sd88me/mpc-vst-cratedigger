import sys,glob,random,time;from truth import *;from net import *
name,sizes,steps,everything=sys.argv[1],tuple(map(int,sys.argv[2].split(','))),int(sys.argv[3]),len(sys.argv)>4;torch.manual_seed(1);random.seed(1);os.makedirs('labels/'+name,exist_ok=True)
D='cuda';N=names();test=[n for n in N if not n.startswith('t-')];tr=N if everything else [n for n in N if n.startswith('t-')];print(name,sizes,len(tr),'records to learn from')
X={}
for n in tr:
    st,mx=load(n);L=min(len(mx),*(len(v) for v in st.values()));T=torch.tensor(np.stack([st[k][:L] for k in S]+[mx[:L]]),device=D)
    p=T[4].unfold(0,SR,SR).pow(2).mean(1).sqrt();X[n]=(T/torch.quantile(p,.9).clamp(min=1e-4)).half()
mel,net=Mel().to(D),Net(*sizes).to(D);opt=torch.optim.AdamW(net.parameters(),2e-3,weight_decay=1e-2);sch=torch.optim.lr_scheduler.OneCycleLR(opt,4e-3,steps)
G=8*HOP;LEN=G*28
def batch(b=48):
    xs,ys=[],[]
    for _ in range(b):
        T=X[random.choice(tr)];o=random.randrange(T.shape[1]-LEN);w=T[:,o:o+LEN].float();r=random.random()
        if r<.35: st,mx=w[:4],w[4]
        else:
            g=10**(torch.tensor([random.uniform(-14,6) if random.random()<.8 else -60 for _ in range(4)],device=D)/20);st=w[:4]*g[:,None]
            if r>.7:                              # one part from another record
                k=random.randrange(4);U=X[random.choice(tr)];q=random.randrange(U.shape[1]-LEN);st=st.clone();st[k]=U[k,q:q+LEN].float()*g[k]
            mx=st.sum(0)
        g=10**(random.uniform(-5,5)/20);xs.append(mx*g);ys.append((st*g).unfold(1,G,G).pow(2).mean(2))
    x=torch.stack(xs);y=(10*torch.log10(torch.stack(ys)+1e-5)/20).clamp(-2,.6);return x,y
t0=time.time();net.train()
for i in range(steps):
    x,y=batch();m=mel(x)
    tilt=torch.linspace(-1,1,NB,device=D)[None,None,:,None]*torch.randn(len(x),1,1,1,device=D)*3;m=m+tilt+torch.randn_like(m)*.5     # old and new pressings differ in tone
    p=net(m[...,:-1]);n=min(p.shape[2],y.shape[2]);loss=(p[...,:n]-y[...,:n]).abs().mean();opt.zero_grad();loss.backward();opt.step();sch.step()
    if i%1000==0 or i==steps-1: print(name,i,round(float(loss)*20,2),'dB',round(time.time()-t0),'s',flush=True)
net.eval();torch.save(net.state_dict(),'net-%s.pt'%name)
for n in test:
    _,mx=load(n);x=torch.tensor(mx,device=D);p9=torch.quantile(x.unfold(0,SR,SR).pow(2).mean(1).sqrt(),.9)
    with torch.no_grad(): np.save('labels/%s/%s.npy'%(name,n),net(mel((x/p9)[None]))[0].cpu().numpy()*20)
print('numbers in the network',sum(p.numel() for p in net.parameters()))
e=[]
for n in test:
    st,mx=load(n);q=np.load('labels/%s/%s.npy'%(name,n));L=len(mx);p=np.quantile(np.sqrt((mx[:L//SR*SR].reshape(-1,SR)**2).mean(1)),.9);g=8*HOP;m=min(q.shape[1],*(len(st[k])//g for k in S))
    t=np.stack([10*np.log10((st[k][:m*g].reshape(m,g)/p)**2@np.ones(g)/g+1e-5) for k in S]).clip(-40,12);e.append(abs(t-q[:,:m].clip(-40,12)).mean(1))
print(name,'average error on the unseen records, dB:',dict(zip(S,np.mean(e,0).round(2))))
