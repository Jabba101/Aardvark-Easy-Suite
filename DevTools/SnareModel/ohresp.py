"""The overheads (25 Nov): how each drum travels from its close mic to the overhead pair - delay, tone, room and
left/right placement - measured from the simultaneous close + overhead takes as a stereo impulse response
(Wiener deconvolution, all strengths pooled: the mics and room don't change with stroke strength).
The modelled overheads = the modelled close mic convolved with it.
    estimate(pairs) -> ir (n x 2)   pairs: [(close mono, overheads stereo)]"""
import numpy as np
SR = 48000
def estimate(pairs, ir_s=0.6, lam=1e-3):
    N = 1 << int(np.ceil(np.log2(max(len(c) for c, _ in pairs) + int(ir_s * SR))))
    num = np.zeros((N // 2 + 1, 2), complex); den = np.zeros(N // 2 + 1)
    for c, o in pairs:
        C = np.fft.rfft(c, N); den += np.abs(C) ** 2
        for ch in (0, 1): num[:, ch] += np.fft.rfft(o[:, ch], N) * np.conj(C)
    H = num / (den[:, None] + lam * den.mean())
    ir = np.fft.irfft(H, N, axis=0)
    # keep a little before t=0 (the alignment can put the overheads a hair early) and ir_s after
    pre = int(0.005 * SR); n = int(ir_s * SR)
    ir = np.concatenate([ir[-pre:], ir[:n]], 0)
    fade = np.ones(len(ir)); f = int(0.1 * SR); fade[-f:] = np.linspace(1, 0, f); fade[:int(0.001 * SR)] = np.linspace(0, 1, int(0.001 * SR))
    return ir * fade[:, None], pre
def apply(close, ir, pre):
    from scipy.signal import fftconvolve
    out = np.stack([fftconvolve(close, ir[:, ch])[pre:pre + len(close)] for ch in (0, 1)], 1)
    return out
