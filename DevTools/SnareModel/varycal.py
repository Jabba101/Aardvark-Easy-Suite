"""Calibrate the per-stroke variation so the MODEL's spread matches the user's takes (25 Nov). The model has a little
variation of its own (wire noise) and the offsets interact (a brighter tilt lifts the peak), so the measured spreads
can't be used as-is: each is scaled until the model's spread (8 strokes) matches, two passes.
    python3 varycal.py  -> fit/variation24_cal.json"""
import sys, os, json, numpy as np
sys.path.insert(0, '/home/claude/snare/tools')
os.environ.setdefault('DRUM', 'Tom10'); os.environ.setdefault('FITNAME', 'Tom10_24')
import snare, vary, drumplay as P
V = json.load(open('/home/claude/snare/fit/variation24.json'))
N, PASSES = 16, 3          # (16 strokes per check; the same 16 in every pass, so the passes compare like with like)
OUT = '/home/claude/snare/fit/variation24_cal.json'
C = json.load(open(OUT)) if os.path.exists(OUT) else {}
ONLY = sys.argv[1:]
for fit, levels in V.items():
    if ONLY and fit not in ONLY: continue
    snare.FITS = json.load(open('/home/claude/snare/fit/%s.json' % fit)); snare.TOM = fit.startswith('Tom'); snare.KICK = fit.startswith('Kick')
    C[fit] = {}
    for lv, real in levels.items():
        gl = 'glide' in real; cur = dict(real)
        for it in range(PASSES):
            ys = [P.stroke(snare, [(lv, 0.0)], 1.0, seed=50 + i, length=0.6, var={lv: cur})[0] for i in range(N)]
            got = vary.measure(ys, gl)
            for k in cur: cur[k] = float(np.clip(cur[k] * (real[k] / max(got[k], 1e-3)), 0.0, real[k] * 1.5))
        C[fit][lv] = cur
        ys = [P.stroke(snare, [(lv, 0.0)], 1.0, seed=500 + i, length=0.6, var={lv: cur})[0] for i in range(N)]
        got = vary.measure(ys, gl)
        print('%-10s %-8s model / real: ' % (fit, lv) + ' '.join('%s %.2f/%.2f' % (k, got[k], real[k]) for k in real), flush=True)
        json.dump(C, open(OUT, 'w'))
json.dump(C, open(OUT, 'w'))
