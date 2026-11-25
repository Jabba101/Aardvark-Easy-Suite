import sys, os, json, numpy as np, soundfile as sf
sys.path.insert(0,'/home/claude/snare/tools')
os.environ['DRUM']='Tom10'; os.environ['FITNAME']='Tom10_24'
import snare, drumplay as P, glide
SR=48000
FITS={s: json.load(open(f'/home/claude/snare/fit/Tom{s}_24.json')) for s in (10,12,14)}
LAY={s: P.layers(f'/home/claude/t{s}',['Soft','Med','Hard']) for s in (10,12,14)}
def hit(tom, v, seed, length=1.2):
    snare.FITS = FITS[tom]            # (each tom its own fits - the earlier render left every stroke on the 14")
    return P.stroke(snare, LAY[tom], v, seed=seed, length=length)[0]
b=60/100; s16=b/4; L=4*16*s16+2.0; y=np.zeros(int(L*SR)); seed=900; rng=np.random.default_rng(4); log=[]
fills=[[(10,k,0.8) for k in range(0,4)]+[(12,k,0.8) for k in range(4,8)]+[(14,k,0.85) for k in range(8,16)],
       [(10,k,0.55 if k%2 else 0.95) for k in range(0,8,2)]+[(12,k,0.9) for k in (8,10)]+[(14,k,1.0) for k in (12,13,14,15)]]
for bar,fl in enumerate(fills):
    for tom,k,v in fl:
        sig=hit(tom,v*rng.uniform(.96,1.03),seed); seed+=1
        if k in (0,4,8,12): log.append((tom, round(float(glide.settled_f0(np.pad(sig,(0,SR)))),1)))
        i=int((bar*2*16+k)*s16*SR); y[i:i+len(sig)]+=sig[:len(y)-i]
y=y[:int((3*16*s16+1.8)*SR)]; y*=10**(-1/20)/np.abs(y).max(); sf.write('/home/claude/Toms_Model_Fills_v2.wav',y,SR,subtype='PCM_24')
print('settled pitch of sample strokes (tom, Hz):', log)
