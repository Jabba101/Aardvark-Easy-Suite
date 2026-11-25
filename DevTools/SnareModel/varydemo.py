import sys, os, json, glob, numpy as np, soundfile as sf
sys.path.insert(0,'/home/claude/snare/tools')
os.environ['DRUM']='Tom10'; os.environ['FITNAME']='Tom10_24'
import snare, drumplay as P
SR=48000; V=json.load(open('/home/claude/snare/fit/variation24_cal.json'))
FIT={f: json.load(open(f'/home/claude/snare/fit/{f}.json')) for f in V}
LAY={'SD296n':P.layers('/home/claude/snare_close',['Softest','Softer','Soft','Med_Soft','Med','Med_Hard','Hard']),
     'KickStd24':P.layers('/home/claude/kstd',['Std']),'Tom10_24':P.layers('/home/claude/t10',['Soft','Med','Hard']),
     'Tom12_24':P.layers('/home/claude/t12',['Soft','Med','Hard']),'Tom14_24':P.layers('/home/claude/t14',['Soft','Med','Hard'])}
def hit(fit, v, seed, var_on, length=0.8):
    snare.FITS=FIT[fit]; snare.TOM=fit.startswith('Tom'); snare.KICK=fit.startswith('Kick')
    return P.stroke(snare, LAY[fit], v, seed=seed, length=length, var=V[fit] if var_on else None)[0]
def passage(events, L):
    out=[]
    for var_on in (False, True):
        y=np.zeros(int(L*SR))
        for k,(t,fit,v) in enumerate(events):
            s=hit(fit,v,1000+k,var_on); i=int(t*SR); y[i:i+len(s)]+=s[:len(y)-i]
        out+=[y, np.zeros(int(0.8*SR))]
    y=np.concatenate(out); return y*10**(-1/20)/np.abs(y).max()
# snare: 16ths at 110 bpm, all one strength (medium), 2 bars
s16=60/110/4; ev=[(k*s16,'SD296n',0.55) for k in range(32)]; sf.write('/home/claude/Vary_Snare_16ths.wav',passage(ev,32*s16+0.8),SR,subtype='PCM_24')
# kick: double-pedal 16ths at 170 bpm, synthetic beater, 2 bars
s16=60/170/4; ev=[(k*s16,'KickStd24',0.85) for k in range(32)]; sf.write('/home/claude/Vary_Kick_DoublePedal.wav',passage(ev,32*s16+0.8),SR,subtype='PCM_24')
# toms: a 16th run 10-12-14 at 110 bpm, medium strength
s16=60/110/4; ev=[(k*s16,['Tom10_24','Tom12_24','Tom14_24'][min(k//4,2) if k<12 else 2],0.6) for k in range(16)]; sf.write('/home/claude/Vary_Toms_Run.wav',passage(ev,16*s16+1.4),SR,subtype='PCM_24')
print('ok')
