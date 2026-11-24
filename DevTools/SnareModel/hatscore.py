"""Score the modelled hi-hat against the real takes: band levels in time windows, model vs real, beside the
real takes' own spread (each real take vs the other three). Left channel (the overheads must not be summed)."""
import sys, glob, numpy as np, soundfile as sf
sys.path.insert(0, '/home/claude/snare/tools'); import hat
from scipy.signal import butter, sosfiltfilt
SR = 48000
BANDS = ((300, 1000), (1000, 3000), (3000, 6000), (6000, 10000), (10000, 16000), (16000, 23000))
def onset(m):
    a = np.abs(m); return max(int(np.argmax(a > a.max() * 0.12)) - 24, 0)
def lvl(y, lo, hi, a, b):
    z = sosfiltfilt(butter(4, [lo, hi], 'band', fs=SR, output='sos'), y)[int(a * SR):int(b * SR)]
    return 10 * np.log10((z ** 2).mean() + 1e-20)
def table(y, wins): return np.array([[lvl(y, lo, hi, a, b) for a, b in wins] for lo, hi in BANDS])
def score(name, files, wins, length):
    reals = []
    for f in files:
        m = sf.read(f)[0][:, 0]; o = onset(m); r = m[o:o + int(length * SR)]
        reals.append(np.pad(r, (0, int(length * SR) - len(r))))
    fakes = [hat.render(name, velocity=0.8, seed=s, length=length) for s in (3, 4, 5, 6)]
    R = np.array([table(r, wins) for r in reals]); F = np.array([table(f, wins) for f in fakes])
    keep = R.mean(0) > R.mean(0).max() - 45
    d = (F.mean(0) - R.mean(0))[keep]
    spread = np.array([(R[i] - np.delete(R, i, 0).mean(0))[keep] for i in range(len(R))])
    pk = np.mean([20 * np.log10(np.abs(f).max()) for f in fakes]) - np.mean([20 * np.log10(np.abs(r).max()) for r in reals])
    print('%-8s model vs real: typical %.1f dB, worst %.1f dB, peak %+.1f dB | real takes vs each other: typical %.1f dB, worst %.1f dB'
          % (name, np.sqrt(np.mean(d ** 2)), np.abs(d).max(), pk, np.sqrt(np.mean(spread ** 2)), np.abs(spread).max()))
    return fakes, reals
