"""Per-stroke variation (25 Nov), measured from the user's own takes - no invented randomness.
features(y)  -> level (peak dB), tilt (dB per octave, 150-2400 Hz, 10-50 ms), wires (3-10 kHz vs the rings,
                20-120 ms), tick (2-8 kHz in the first 4 ms vs the peak), glide (toms: start sharpness)
measure(takes) -> the standard deviation of each across the takes (each take vs the others' mean)
draw(sig, rng) -> one stroke's offsets."""
import numpy as np
from scipy.signal import butter, sosfiltfilt
SR = 48000
def _lv(y, lo, hi, a, b):
    z = sosfiltfilt(butter(4, [lo, hi], 'band', fs=SR, output='sos'), y)[int(a * SR):int(b * SR)]
    return 10 * np.log10(np.mean(z ** 2) + 1e-20)
OCT = [(150, 300), (300, 600), (600, 1200), (1200, 2400)]
def features(y, with_glide=False, f0=None):
    pk = 20 * np.log10(np.abs(y[:int(0.02 * SR)]).max() + 1e-12)
    lv = np.array([_lv(y, lo, hi, 0.01, 0.05) for lo, hi in OCT])
    tilt = np.polyfit(np.arange(len(OCT)), lv, 1)[0]
    rings = 10 * np.log10(np.mean(10 ** (np.array([_lv(y, lo, hi, 0.02, 0.12) for lo, hi in OCT]) / 10)))
    wires = _lv(y, 3000, 10000, 0.02, 0.12) - rings
    tick = _lv(y, 2000, 8000, 0.0, 0.004) - pk
    out = {'level': pk, 'tilt': tilt, 'wires': wires, 'tick': tick}
    if with_glide:
        import glide
        _, A, _, _ = glide.measure([y]); out['glide'] = A
    return out
def measure(takes, with_glide=False):
    F = [features(y, with_glide) for y in takes]; sig = {}
    for k in F[0]:
        v = np.array([f[k] for f in F])
        sig[k] = float(np.sqrt(np.mean([(v[i] - np.delete(v, i).mean()) ** 2 for i in range(len(v))]) * (len(v) - 1) / len(v)))
    return sig
def draw(sig, rng):
    return {k: float(rng.normal(0, s)) for k, s in sig.items()}
