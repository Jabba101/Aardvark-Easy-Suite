"""Roughness: how much a band's loudness flickers quickly (modulation 30-1000 Hz) compared with its slow shape,
after the attack. Real vs model."""
import sys, numpy as np, soundfile as sf
from scipy.signal import butter, sosfiltfilt
SR = 48000
def rough(y, lo, hi, a=0.3, b=1.5):
    z = sosfiltfilt(butter(4, [lo, hi], 'band', fs=SR, output='sos'), y)
    e = np.abs(sosfiltfilt(butter(2, 1500, 'low', fs=SR, output='sos'), z ** 2))[int(a*SR):int(b*SR)]
    slow = sosfiltfilt(butter(2, 30, 'low', fs=SR, output='sos'), e)
    fast = sosfiltfilt(butter(2, [30, 1000], 'band', fs=SR, output='sos'), e)
    return 10 * np.log10((fast ** 2).mean() / (slow ** 2).mean())
