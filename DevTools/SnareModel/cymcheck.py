"""The ride's lessons as checks for any cymbal fit: band balance by time (incl. the late tail and lows), grain
after 0.5 s (hatrough), note purity (linewidth), wash smoothness (no flicker), strike vs ring."""
import sys, json, numpy as np, soundfile as sf
sys.path.insert(0, '/home/claude/snare/tools')
import cymbal, hat, hatscore as H, hatrough as RR, linewidth as L
from scipy.signal import butter, sosfiltfilt
SR = 48000
BANDS = ((40, 150), (150, 300), (300, 600), (600, 1000), (1000, 2000), (2000, 4000), (4000, 8000), (8000, 16000))
W = ((0.0, 0.03), (0.05, 0.3), (0.3, 1), (1, 2), (2, 3.5))
def lvl(y, lo, hi, a, b):
    y = np.concatenate([np.zeros(480), y]); z = sosfiltfilt(butter(4, [lo, hi], 'band', fs=SR, output='sos'), y)[480 + int(a * SR):480 + int(b * SR)]
    return 10 * np.log10((z ** 2).mean() + 1e-20)
def check(name, files, length=3.6):
    re = []
    for f in files:
        m = sf.read(f)[0][:, 0]; m = m[H.onset(m):][:int(length * SR)]; re.append(np.pad(m, (0, int(length * SR) - len(m))))
    mo = [cymbal.render(name, 0.8, seed=s, length=length) for s in range(80, 84)]
    Rt = np.array([[[lvl(y, lo, hi, a, b) for a, b in W] for lo, hi in BANDS] for y in re]).mean(0)
    Mt = np.array([[[lvl(y, lo, hi, a, b) for a, b in W] for lo, hi in BANDS] for y in mo]).mean(0)
    D = Mt - Rt; audible = Rt > Rt.max() - 40
    print('== %s: model minus real, dB (rows %s, cols %s); "." = more than 40 dB down (inaudible)' % (name, [b[0] for b in BANDS], W))
    for k, (lo, hi) in enumerate(BANDS):
        print('   %5d Hz ' % lo + ' '.join('%+6.1f' % D[k, j] if audible[k, j] else '     .' for j in range(len(W))))
    B = ((1000, 2000), (2000, 3000), (3000, 4500), (4500, 7000), (7000, 12000))
    print('   grain after 0.5 s  real', np.round(np.mean([[RR.rough(y, *b, a=0.5, b=2.5) for b in B] for y in re], 0), 1), ' model', np.round(np.mean([[RR.rough(y, *b, a=0.5, b=2.5) for b in B] for y in mo], 0), 1))
    p = cymbal.load(name); fr = [n['f'] for n in p['notes']] + [n['f'] for n in p.get('swells', [])]
    print('   note purity  real %.1f  model %.1f dB' % (np.median(np.mean([L.sharp(y, fr, b=min(3.0, length)) for y in re], 0)), np.median(np.mean([L.sharp(y, fr, b=min(3.0, length)) for y in mo], 0))))
    env = np.array(hat.load(p['wash'])['env']); lv = [10 * np.log10(env[k][5:400].mean() + 1e-30) for k in range(env.shape[0])]
    jumps = max(np.percentile(np.abs(np.diff(10 * np.log10(env[k][5:400] + 1e-30))), 95) for k in range(env.shape[0]) if lv[k] > max(lv) - 30)
    print('   wash smoothness: worst band jump (95th pct, audible bands) %.1f dB per ms' % jumps)
