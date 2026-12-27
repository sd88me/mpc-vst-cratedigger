# every record -> its four parts (drums, bass, other, vocals), mono 11025 Hz, plus the mix (mono and side) the plugin would see
import sys,os,glob,subprocess,time,numpy as np,torch,imageio_ffmpeg
from demucs.pretrained import get_model
from demucs.apply import apply_model
torch.set_num_threads(int(os.environ.get('THREADS','5')));ff=imageio_ffmpeg.get_ffmpeg_exe();m=get_model('htdemucs');m.eval();dev='cuda' if torch.cuda.is_available() else 'cpu';print('on',dev,flush=True)
def dec(f,ac,sr): return np.frombuffer(subprocess.run([ff,'-loglevel','error','-i',f,'-ac',str(ac),'-ar',str(sr),'-f','f32le','-'],stdout=subprocess.PIPE,check=True,stdin=subprocess.DEVNULL).stdout,np.float32).reshape(-1,ac)
done=False
import itertools
def todo():
    while True:
        L=[f for f in glob.glob('audio/*.*') if '.part' not in f and not f.endswith('.ytdl') and not os.path.exists('stems/%s.npz'%os.path.splitext(os.path.basename(f))[0]) and f not in bad and time.time()-os.path.getmtime(f)>5]
        if L: yield L[0]
        elif os.path.exists('downloads.done'): return
        else: time.sleep(3)
bad=set()
for f in todo():
    bad.add(f)
    n=os.path.splitext(os.path.basename(f))[0]
    if f.endswith('.part') or os.path.exists('stems/%s.npz'%n): continue
    t=time.time();x=torch.tensor(dec(f,2,44100).T.copy());r=x.mean(0);mu,sd=r.mean(),r.std()+1e-8
    with torch.no_grad(): y=apply_model(m,((x-mu)/sd)[None],shifts=0,overlap=.1,split=True,progress=False,device=dev)[0].cpu()*sd+mu
    out={}
    for k,s in zip(m.sources,y):
        s=s.mean(0).numpy();L=len(s)//4*4                      # 44100 -> 11025: a short low-pass, then every 4th sample
        w=np.sinc(np.arange(-32,33)/4)*np.hanning(65);w/=w.sum();out[k]=np.convolve(s[:L],w,'same')[::4].astype(np.float16)
    np.savez('stems/tmp.npz',**out);os.rename('stems/tmp.npz','stems/%s.npz'%n)
    dec(f,1,11025).tofile('stems/%s.mix.f32'%n);dec(f,2,11025).astype(np.float16).tofile('stems/%s.stereo.f16'%n)
    print('%-16s %4.0f s of music in %4.0f s'%(n,x.shape[1]/44100,time.time()-t),flush=True)
