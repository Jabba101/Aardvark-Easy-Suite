import sys, subprocess, numpy as np, soundfile as sf
sys.path.insert(0,'/home/claude/snare/tools')
import cymbal, hat
from scipy.signal import butter, sosfiltfilt
SR=48000; PRE=96
def lvl(y,lo,hi,a,b):
    z=sosfiltfilt(butter(4,[lo,hi],'band',fs=SR,output='sos'),y)[PRE+int(a*SR):PRE+int(b*SR)]; return 10*np.log10(np.mean(z**2)+1e-20)
BB=((150,600),(600,1500),(1500,3000),(3000,6000),(6000,12000),(12000,20000))
def tab(y,W): y=np.concatenate([np.zeros(PRE),y]); return np.array([[lvl(y,lo,hi,a,b) for a,b in W] for lo,hi in BB])
def cpp(inst,ev,seed,L,stick=0):
    subprocess.run(['/tmp/cymrender','/home/claude/easy-comp/Plugins/AardvarkKit/Data/cymdata.txt',inst,ev,str(seed),'/tmp/cr.wav',str(L),str(stick)],capture_output=True)
    return sf.read('/tmp/cr.wav')[0]
def compare(label, pyf, ev, inst, L, W, stick=0):
    P=np.mean([tab(pyf(s),W) for s in range(NS)],0); C=np.mean([tab(cpp(inst,ev,s+1,L,stick),W) for s in range(NS)],0)
    py2=tab(pyf(7),W); k=P>P.max()-45; d=(C-P)[k]
    print('%-26s C++ vs Python: typical %.2f dB, worst %.1f dB (Python vs itself %.2f)'%(label,np.sqrt(np.mean(d**2)),np.abs(d).max(),np.sqrt(np.mean(((py2-P)[k])**2))),flush=True)
NS=6
Wc=((0,.02),(.02,.1),(.1,.4),(.4,1),(1,2),(2,3.5)); Wh=((0,.005),(.005,.02),(.02,.06),(.06,.15),(.15,.35))
for fit,inst in [('RideMTip','ride'),('RideMBell','ride'),('RideMCrash','ride'),('CrashAC17','crash17'),('CrashSK20','crash20'),('China20','china')]:
    compare(fit, lambda s,f=fit: cymbal.render(f,0.8,seed=s,length=3.6), f'{fit}:0:0.8', inst, 3.6, Wc)
compare('RideMTip soft (0.5)', lambda s: cymbal.render('RideMTip',0.5,seed=s,length=3.6), 'RideMTip:0:0.5', 'ride', 3.6, Wc)
for fit in ['HatTip','HatEdge','HatFoot']:
    compare(fit, lambda s,f=fit: hat.render(f,0.8,seed=s,length=0.4), f'{fit}:0:0.8', 'hats', 0.4, Wh)
compare('HatOpen', lambda s: hat.render('HatOpen',0.8,seed=s,length=3.0), 'HatOpen:0:0.8:open', 'hats', 3.0, Wc[:5])
# a played ride pattern (shared notes) and STICK +6
b=60/120; ev=[]
for q in range(8): ev.append((q*b,'RideMTip',0.9 if q%2 else 0.6))
evs=','.join(f'{f}:{t}:{v}' for t,f,v in ev); Wp=((0,.4),(.4,1.5),(1.5,3),(3,4),(4,6))
compare('ride pattern (play)', lambda s: cymbal.play(ev,6.0,seed=s), evs, 'ride', 6.0, Wp)
compare('ride pattern STICK +6', lambda s: cymbal.play(ev,6.0,seed=s,stick_db=6), evs, 'ride', 6.0, ((0,.004),(0.004,.02),(.02,.4),(.4,1.5)), 6)
