"""The plugin's overheads vs kit.py's (25 Nov): each case struck 4 times, overheads only (soloed in the plugin,
close=False in Python), band levels over time per stroke, averaged; compared with Python against itself (2 seeds).
    python3 ohcheck.py   (needs the KitTest host built in /tmp/kbuild)"""
import sys, os, subprocess, numpy as np, soundfile as sf
sys.path.insert(0, '/home/claude/easy-comp/DevTools/SnareModel'); sys.path.insert(0, '/home/claude/snare/tools')
os.chdir('/home/claude/easy-comp/DevTools/SnareModel')
import kit, ohmodel, ohresp, hat
PART = os.environ.get('PART', '')   # conv | noise: one part only
if PART in ('conv', 'noise'):
    _ov = ohmodel.overheads
    def _part(drum, layer, close_sig, gain=1.0, seed=1):
        ir, pre = np.load('/home/claude/snare/fit/oh/%s.npy' % drum), 240
        out = ohresp.apply(close_sig, ir, pre)
        if PART == 'noise': out[:] = 0
        if PART == 'noise':
            for ch, side in ((0, 'L'), (1, 'R')):
                w = hat.render('oh_%s_%s_%s' % (drum, layer or 'Std', side), 0.8, seed=seed * 2 + ch, length=len(close_sig) / SR); out[:len(w), ch] += w[:len(out)] * gain
        return out
    ohmodel.overheads = _part
from scipy.signal import butter, sosfiltfilt
SR = 48000; LAT = 240 + 128; GAP = 2.5; REP = 4
BB = ((40, 120), (120, 300), (300, 1000), (1000, 3000), (3000, 8000), (8000, 20000)); WW = ((0, .01), (.01, .05), (.05, .3), (.3, 1.2))
def tab(y):   # y: stereo stroke, 2 ms lead-in included
    out = []
    for lo, hi in BB:
        z = sosfiltfilt(butter(4, [lo, hi], 'band', fs=SR, output='sos'), y, axis=0)
        out.append([10 * np.log10(np.mean(z[96 + int(a * SR):96 + int(b * SR)] ** 2) + 1e-20) for a, b in WW])
    return np.array(out)
CASES = [('snare', 38, 1.0), ('snare', 38, 0.45), ('kick', 36, 0.9), ('kick_felt', 35, 0.8), ('tom10', 50, 0.9), ('tom14', 41, 0.7)]
for inst, note, v in CASES:
    times = [0.5 + k * GAP for k in range(REP)]; length = times[-1] + GAP
    env = dict(os.environ, KIT_OH_MUTE={'conv': 'noise', 'noise': 'conv'}.get(PART, ''), EVENTS=','.join('%g:%d:%g' % (t, note, v) for t in times), SECONDS=str(length))
    subprocess.run(['/tmp/kbuild/KitTest_artefacts/Release/KitTest', '48000', '/tmp/oc.wav', 'grp_overheads_mute=1' if PART == 'close' else 'grp_overheads_solo=1', 'volume=0'], env=env, capture_output=True)
    c = sf.read('/tmp/oc.wav')[0]
    cc = [tab(c[int(t * SR) + LAT - 96:int(t * SR) + LAT + int(1.3 * SR)]) for t in times]
    py = []
    for seed in (1, 2):
        y = kit.render([(t, inst, v) for t in times], length, seed=seed, oh_db=None if PART == 'close' else 0.0, close=PART == 'close'); py.append([tab(y[int(t * SR) - 96:int(t * SR) + int(1.3 * SR)]) for t in times])
    P = np.mean(py[0], 0); P2 = np.mean(py[1], 0); C = np.mean(cc, 0); k = P > P.max() - 45
    d = (C - P)[k]; s = (P2 - P)[k]
    if os.environ.get('TABLE'): print(np.round(C - P, 1)); print(np.round(P, 1))
    e = d - np.mean(d)   # (shape only: the plugin sets each instrument's level from its own full stroke - see PLAN 25 Nov)
    print('%-9s v%.2f  level %+.2f dB; shape vs Python: typical %.2f dB, worst %.1f dB   (Python vs itself: %.2f)' % (inst, v, np.mean(d), np.sqrt(np.mean(e ** 2)), np.abs(e).max(), np.sqrt(np.mean(s ** 2))))
