"""A stroke's shape per band: level in its first 30 ms minus the level 60-200 ms later. Real takes vs model."""
import numpy as np
from scipy.signal import butter, sosfiltfilt
SR = 48000
BANDS = [(40, 150), (150, 300), (300, 600), (600, 1000), (1000, 2000), (2000, 4500), (4500, 7000), (7000, 16000)]
def shape(y, pre=0.01):
    y = np.concatenate([np.zeros(int(pre * SR)), y]); o = int(pre * SR); out = []
    for lo, hi in BANDS:
        z = sosfiltfilt(butter(4, [lo, hi], 'band', fs=SR, output='sos'), y)
        L = lambda a, b: 10 * np.log10(np.mean(z[o + int(a * SR):o + int(b * SR)] ** 2) + 1e-20)
        out.append(L(0, 0.03) - L(0.06, 0.2))
    return np.array(out)
