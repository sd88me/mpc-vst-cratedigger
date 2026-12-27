import torch,torch.nn as nn,numpy as np
SR=11025;HOP=441;WIN=1024;NB=64
def bank():
    f=np.fft.rfftfreq(WIN,1/SR);lo,hi=35.,5400.;c=lo*(hi/lo)**(np.linspace(-1/(NB-1),1+1/(NB-1),NB+2));B=np.zeros((NB,len(f)),np.float32)
    for i in range(NB):
        a,b,d=c[i],c[i+1],c[i+2];w=np.maximum(0,np.minimum((f-a)/(b-a),(d-f)/(d-b)))
        if w.sum()<1: k=b/(SR/WIN);j=int(k);w=np.zeros(len(f));w[j]=1-(k-j);w[j+1]=k-j      # low bands narrower than a bin: between the two nearest
        B[i]=w/w.sum()
    return torch.tensor(B)
class Mel(nn.Module):
    def __init__(s): super().__init__();s.register_buffer('B',bank());s.register_buffer('w',torch.hann_window(WIN))
    def forward(s,x): # batch x samples -> batch x 1 x bands x frames, dB
        S=torch.stft(x,WIN,HOP,WIN,s.w,center=True,pad_mode='constant',return_complex=True).abs()**2/(WIN*WIN/16);return (10*torch.log10(torch.einsum('bf,nft->nbt',s.B,S)+1e-9))[:,None]
def cb(i,o,k,st,p): return nn.Sequential(nn.Conv2d(i,o,k,st,p,bias=False),nn.BatchNorm2d(o),nn.ReLU())
class Net(nn.Module):            # one answer each 8 frames (0.32 s): the level of drums, bass, other, vocals, dB/20 against the record's loud level
    def __init__(s,a=12,b=20,c=32,d=48):
        super().__init__();s.f=nn.Sequential(cb(1,a,(5,3),(2,1),(2,1)),cb(a,b,3,(2,2),1),cb(b,c,3,(2,2),1),cb(c,c,3,(2,2),1));s.t=nn.Sequential(cb(c*(NB//16),d,(1,3),1,(0,1)),cb(d,d,(1,5),1,(0,2)));s.o=nn.Conv2d(d,4,1)
    def forward(s,m): h=s.f(m/20);n,c,f,t=h.shape;return s.o(s.t(h.reshape(n,c*f,1,t)))[:,:,0]
def build(sd):                  # the sizes from the saved numbers
    n=Net(sd['f.0.0.weight'].shape[0],sd['f.1.0.weight'].shape[0],sd['f.2.0.weight'].shape[0],sd['t.0.0.weight'].shape[0]);n.load_state_dict(sd);return n
