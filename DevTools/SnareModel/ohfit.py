import sys, glob, os, json, numpy as np, soundfile as sf
sys.path.insert(0,'/home/claude/easy-comp/DevTools/SnareModel'); sys.path.insert(0,'/home/claude/snare/tools')
import ohresp, ohwash, hat
from scipy.signal import butter, sosfiltfilt
SR=48000; PRE=96
def lvl(y,lo,hi,a,b):
    z=sosfiltfilt(butter(4,[lo,hi],'band',fs=SR,output='sos'),y)[PRE+int(a*SR):PRE+int(b*SR)]; return 10*np.log10(np.mean(z**2)+1e-20)
BB=((40,120),(120,300),(300,1000),(1000,3000),(3000,8000),(8000,20000)); WW=((0,.01),(.01,.05),(.05,.3),(.3,1.0))
def tab(y): return np.array([[lvl(y,lo,hi,a,b) for a,b in WW] for lo,hi in BB])
DR={'snare':('/home/claude/snare_close/{l} {n}.wav','/home/claude/snare_oh/{l} {n}.wav',['Softest','Softer','Soft','Med_Soft','Med','Med_Hard','Hard'],6),
    'sidestick':('/home/claude/sidestick_zip/Side Stick Top {l} {n}.wav','/home/claude/sidestick_zip/Side Stick OH {l} {n}.wav',['Soft','Med','Med-Hard','Hard'],6),
    'kick':('/home/claude/kick/Kick_In_{n}.wav','/home/claude/kick/Overheads_{n}.wav',[''],5),
    'kick_felt':('/home/claude/kicksoft/Kick In/{l} {n}.wav','/home/claude/kicksoft/Overheads/{l} {n}.wav',['Soft','Med','Hard'],6),
    'tom10':('/home/claude/tom10/Close Mic/{l} {n}.wav','/home/claude/tom10/Overheads/{l} {n}.wav',['Soft','Med','Hard'],6),
    'tom12':('/home/claude/tom12/Close Mic/{l} {n}.wav','/home/claude/tom12/Overheads/{l} {n}.wav',['Soft','Med','Hard'],6),
    'tom14':('/home/claude/tom14/Close Mic/{l} {n}.wav','/home/claude/tom14/Overheads/{l} {n}.wav',['Soft','Med','Hard'],6)}
ONLY=sys.argv[1:]
for d,(cp,op,levels,last) in DR.items():
    if ONLY and d not in ONLY: continue
    ir=np.load(f'/home/claude/snare/fit/oh/{d}.npy'); pre=json.load(open(f'/home/claude/snare/fit/oh/{d}.json'))['pre']
    errs_c,errs_t=[],[]
    for l in levels:
        res=[]; tests=[]
        for n in range(1,last+1):
            c=sf.read(cp.format(l=l,n=n))[0][:,0]; o=sf.read(op.format(l=l,n=n))[0]
            a=np.abs(c); on=int(np.argmax(a>a.max()*0.1)); p=ohresp.apply(c,ir,pre)
            if n<last: res.append((o-p)[on:on+int(1.1*SR)])
            else: tests.append((c,o,p,on))
        key=f'oh_{d}_{l or "Std"}'; ohwash.fit(key,res,1.0)
        for c,o,p,on in tests:
            for ch,side in ((0,'L'),(1,'R')):
                w=hat.render(f'{key}_{side}',0.8,seed=5+ch,length=len(o)/SR-on/SR)
                tot=p[:,ch].copy(); tot[on:on+len(w)]+=w[:len(tot)-on]
                pad=lambda v: np.concatenate([np.zeros(PRE),v])[on:]
                R=tab(pad(o[:,ch])); P=tab(pad(p[:,ch])); T=tab(pad(tot)); k=R>R.max()-45
                errs_c.append(np.sqrt(np.mean((P-R)[k]**2))); errs_t.append(np.sqrt(np.mean((T-R)[k]**2)))
    print('%-10s unseen takes: filtered close mic alone %.1f dB -> with the noise layer %.1f dB'%(d,np.mean(errs_c),np.mean(errs_t)),flush=True)
