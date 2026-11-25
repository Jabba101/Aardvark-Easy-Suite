import sys, numpy as np, soundfile as sf
sys.path.insert(0,'/home/claude/easy-comp/DevTools/SnareModel'); sys.path.insert(0,'/home/claude/snare/tools')
import kit
STICK=float(sys.argv[1]) if len(sys.argv)>1 else 0.0
SR=48000; b=60/100; s16=b/4; rng=np.random.default_rng(12); ev=[]
def at(bar,six): return (bar*16+six)*s16
def hv(x): return x*rng.uniform(.95,1.04)
# bars 0-2: rock groove on the hats; bar 3: tom fill
for bar in range(3):
    for e in range(8):
        six=e*2
        if bar==1 and e==7: ev.append((at(bar,six),'hat_open',hv(0.8))); continue
        ev.append((at(bar,six),'hat_edge' if e%2==0 else 'hat_tip',hv(0.85 if e%2==0 else 0.6)))
    for six in (0,8,10): ev.append((at(bar,six),'kick',hv(0.9 if six!=10 else 0.75)))
    for six in (4,12): ev.append((at(bar,six),'snare',hv(0.97)))
    for six in (7,14) if bar!=1 else (7,): ev.append((at(bar,six),'snare',hv(0.32)))   # ghosts
ev.append((at(2,0),'hat_foot',0.8))   # (closes the open hat)
for six,inst,v in [(0,'snare',0.8),(2,'snare',0.6),(4,'tom10',0.85),(6,'tom10',0.75),(8,'tom12',0.85),(10,'tom12',0.75),(12,'tom14',0.9),(13,'tom14',0.8),(14,'tom14',0.9),(15,'tom14',0.85)]:
    ev.append((at(3,six),inst,hv(v)))
ev+= [(at(3,0),'kick',0.85),(at(3,12),'kick',0.8)]
# bars 4-7: crash in, then the ride
ev+= [(at(4,0),'crash18',0.95),(at(4,0),'kick',0.95)]
for bar in range(4,8):
    for q in range(4):
        six=q*4
        if bar>4 or q>0:
            ev.append((at(bar,six),'ride_bell' if (bar in (5,7) and q==3) else 'ride',hv(0.8 if q%2==0 else 0.72)))
        if q in (1,3): ev.append((at(bar,six),'hat_foot',hv(0.75)))
        ev.append((at(bar,six+2),'ride',hv(0.55)))
    for six in (0,8,11): ev.append((at(bar,six),'kick',hv(0.9 if six!=11 else 0.7)))
    for six in (4,12): ev.append((at(bar,six),'snare',hv(0.95)))
    if bar==7:
        ev=[e for e in ev if not (at(7,8)<=e[0]<at(8,0) and e[1] in ('ride','ride_bell','snare'))]
        for six,inst in [(8,'snare'),(9,'snare'),(10,'tom12'),(11,'tom12'),(12,'tom14'),(13,'tom14'),(14,'snare'),(15,'snare')]: ev.append((at(7,six),inst,hv(0.9)))
# the ending: crash + China + kick, left to ring
ev+= [(at(8,0),'crash20',1.0),(at(8,0),'china',0.95),(at(8,0),'kick',1.0)]
OH=sys.argv[2] if len(sys.argv)>2 else 'none'
y=kit.render(ev, at(8,0)+5.0, seed=3, stick_db=STICK, oh_db=None if OH=='none' else 0.0, close=(OH!='only')); y*=10**(-1/20)/np.abs(y).max()
sf.write('/home/claude/Kit_Demo.wav',y,SR,subtype='PCM_24'); print('ok %.1f s'%(len(y)/SR))
