import sys, os, json, subprocess, numpy as np, soundfile as sf
sys.path.insert(0,'/home/claude/snare/tools')
os.environ['DRUM']='Tom10'; os.environ['FITNAME']='Tom10_24'
import snare
from scipy.signal import butter, sosfiltfilt
SR=48000; PRE=96
def lvl(y,lo,hi,a,b):
    z=sosfiltfilt(butter(4,[lo,hi],'band',fs=SR,output='sos'),y)[PRE+int(a*SR):PRE+int(b*SR)]; return 10*np.log10(np.mean(z**2)+1e-20)
BB=((40,120),(120,300),(300,1000),(1000,3000),(3000,8000),(8000,20000)); WW=((0,.01),(.01,.05),(.05,.3),(.3,1.2))
def tab(y): y=np.concatenate([np.zeros(PRE),y]); return np.array([[lvl(y,lo,hi,a,b) for a,b in WW] for lo,hi in BB])
cases=sys.argv[1:] or ['snare:SD296n:snare:Med','snare:SD296n:snare:Softest','snare:SD296n:snare:Hard','kick:KickStd24:kick:Std','kick_felt:KickFelt24:kick:Hard','tom12:Tom12_24:tom:Hard','sidestick:SS296:snare:Med']
for c in cases:
    drum,fit,kind,layer=c.split(':')
    snare.FITS=json.load(open(f'/home/claude/snare/fit/{fit}.json')); snare.KICK=kind=='kick'; snare.TOM=kind=='tom'
    py=[tab(snare.render(layer,0.8,seed=s,length=1.3,human={})) for s in range(4)]
    cc=[]
    for s in range(4):
        subprocess.run(['/tmp/kitrender','/home/claude/easy-comp/Plugins/AardvarkKit/Data/kitdata.txt',drum,layer,str(s+1),'/tmp/kr.wav'],capture_output=True)
        cc.append(tab(sf.read('/tmp/kr.wav')[0][:int(1.3*SR)]))
    P=np.mean(py,0); C=np.mean(cc,0); k=P>P.max()-45; d=(C-P)[k]
    pyspread=np.sqrt(np.mean(((py[0]-py[1])[k])**2))
    print('%-10s %-8s C++ vs Python: typical %.2f dB, worst %.1f dB (Python vs itself, two seeds: %.2f)'%(drum,layer,np.sqrt(np.mean(d**2)),np.abs(d).max(),pyspread))
