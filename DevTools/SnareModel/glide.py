"""A tom's pitch glide (24 Nov): struck harder, the head stretches and every ring starts sharp, settling back.
measure(takes) -> (A, tau): pitch ratio = 1 + A*exp(-t/tau), from the fundamental's instantaneous frequency.
deglide(y, A, tau) -> the hit with the glide taken out (time warped so every ring holds its settled pitch)."""
import numpy as np
from scipy.signal import butter, sosfiltfilt, hilbert
SR = 48000
def settled_f0(y, lo=60, hi=400):
    seg = y[int(0.15 * SR):int(0.5 * SR)]; F = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), 1 << 18)); f = np.fft.rfftfreq(1 << 18, 1 / SR)
    k = (f > lo) & (f < hi); return f[k][np.argmax(F[k])]
def inst_freq(y, f0, a=0.004, b=0.25):
    z = hilbert(sosfiltfilt(butter(2, [f0 * 0.75, f0 * 1.35], 'band', fs=SR, output='sos'), y))
    ph = np.unwrap(np.angle(z)); fi = np.diff(ph) * SR / (2 * np.pi)
    fi = np.convolve(fi, np.ones(96) / 96, 'same')        # (2 ms smoothing)
    t = np.arange(len(fi)) / SR; k = (t >= a) & (t <= b)
    return t[k], fi[k]
def measure(takes):
    f0 = np.median([settled_f0(y) for y in takes]); T, R = [], []
    for y in takes:
        t, fi = inst_freq(y, f0); T.append(t); R.append(fi / f0 - 1)
    t = T[0]; r = np.median([np.interp(t, tt, rr) for tt, rr in zip(T, R)], axis=0)
    best = None
    for tau in np.arange(0.005, 0.15, 0.0025):
        e = np.exp(-t / tau); A = max(float(np.dot(e, r) / np.dot(e, e)), 0.0)
        err = np.mean((A * e - r) ** 2)
        if best is None or err < best[0]: best = (err, A, tau)
    return f0, best[1], best[2], float(np.sqrt(best[0]))
def deglide(y, A, tau):
    t = np.arange(len(y)) / SR
    u = t + A * tau * (1 - np.exp(-t / tau))            # (u = integral of the pitch ratio: the rings' own clock)
    return np.interp(np.arange(int(u[-1] * SR)) / SR, u, y)
