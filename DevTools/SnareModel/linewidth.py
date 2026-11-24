"""How pure a cymbal's notes are: for each note, the share of its power within +-1.5 Hz of the peak vs +-15 Hz,
over the sustain (a long window). 0 dB = a perfectly pure tone; real cast cymbals' notes are a little wider."""
import numpy as np
SR = 48000
def sharp(y, freqs, a=0.5, b=3.0):
    seg = y[int(a * SR):int(b * SR)]; n = len(seg)
    F = np.abs(np.fft.rfft(seg * np.hanning(n), 4 * n)) ** 2; f = np.fft.rfftfreq(4 * n, 1 / SR)
    out = []
    for f0 in freqs:
        w = (f > f0 - 4) & (f < f0 + 4); k = np.flatnonzero(w)[np.argmax(F[w])]; fk = f[k]
        out.append(10 * np.log10(F[(f > fk - 1.5) & (f < fk + 1.5)].sum() / F[(f > fk - 15) & (f < fk + 15)].sum()))
    return np.array(out)
