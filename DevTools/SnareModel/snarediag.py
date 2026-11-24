import sys; sys.path.insert(0,'/home/claude/snare/tools')
import numpy as np, soundfile as sf, model, snare
from scipy.signal import butter, sosfiltfilt
SR=48000
B=((60,120),(120,300),(300,1000),(1000,3000),(3000,8000),(8000,20000))
PRE = 96   # (2 ms before the strike: the real recording's own lead-in, silence for the model - cutting a real hit
           #  exactly at its onset makes the filters hear a fake deep thump)
def lvl(y,lo,hi,a,b):
    """y starts PRE samples before the strike."""
    z=sosfiltfilt(butter(4,[lo,hi],'band',fs=SR,output='sos'),y)[PRE+int(a*SR):PRE+int(b*SR)]; return 10*np.log10((z**2).mean()+1e-20)
def reals(d, L=0.4):
    x,_=sf.read(f'/home/claude/snare/rec/{snare.DRUM}_{d}.wav'); m=x.mean(1)
    return [m[model.onset(m,t0)-PRE:model.onset(m,t0)+int(L*SR)] for t0 in (0.0,2.003)]
def fake(d, seed, L=0.4, **kw):
    return np.concatenate([np.zeros(PRE), snare.render(d, 0.8, seed=seed, length=L, **kw)])
def parts(d, a=0, b=0.01):
    R=reals(d); full=[fake(d,s) for s in (3,4,5)]
    rings=[fake(d,s,wires=0.0,click=False) for s in (3,4,5)]
    wires=[f-r for f,r in zip([fake(d,s,click=False) for s in (3,4,5)],rings)]
    tick=[f-fake(d,s,click=False) for f,s in zip(full,(3,4,5))]
    print('%s, %.0f-%.0f ms, dB:  band  real | model (rings, wires, tick)'%(d,a*1000,b*1000))
    for lo,hi in B:
        g=lambda ys: np.mean([lvl(y,lo,hi,a,b) for y in ys])
        print('  %5d-%5d  %6.1f | %6.1f (%6.1f %6.1f %6.1f)'%(lo,hi,g(R),g(full),g(rings),g(wires),g(tick)))
