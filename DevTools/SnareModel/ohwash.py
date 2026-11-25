"""The part of the overheads that a filtered copy of the close mic can't carry (25 Nov): the wires' and the kit's
sizzle reach the overheads as noise that doesn't line up waveform-for-waveform with the close mic. Measured per drum
and strength as the left / right residual (real overheads minus the close mic through the measured response), and
rendered with hat.py's measured-noise engine (band envelopes + fine colour), independent noise per side.
    fit(name, residual_takes_lr, length)  -> fit/<name>_L.json, fit/<name>_R.json (hat.py format)"""
import sys, json, numpy as np
sys.path.insert(0, '/home/claude/snare/tools')
import hat, cymbal
SR = 48000
def fit(name, residuals, length=1.0):
    """residuals: list of (n x 2) arrays, each starting at the strike."""
    frames = int(length * 1000); E = cymbal.LOW_EDGES; base = hat.load('HatTip')
    fq = np.fft.rfftfreq(hat.NFFT, 1 / SR)
    for ch, side in ((0, 'L'), (1, 'R')):
        envs = []; sps = []
        for r in residuals:
            y = np.pad(r[:, ch], (0, max(0, frames * 48 + 4800 - len(r))))
            envs.append([hat.smooth_env(cymbal.band_power(y, lo, hi, frames)) for lo, hi in zip(E[:-1], E[1:])])
            sps.append(np.mean([np.abs(np.fft.rfft(y[k:k + hat.NFFT] * np.hanning(hat.NFFT))) ** 2 for k in range(0, int(0.25 * SR), hat.NFFT // 2)], 0))
        env = np.mean(envs, 0); sp = np.mean(sps, 0); colour = np.zeros_like(sp)
        for lo, hi in zip(E[:-1], E[1:]):
            k = (fq >= lo) & (fq < hi); colour[k] = sp[k] / (sp[k].mean() + 1e-30)
        extra = len(E) - len(base['edges'])
        out = {'edges': E, 'env': env.tolist(), 'colour': colour.tolist(), 'slopes': [base['slopes'][0]] * extra + base['slopes'],
               'slopeT': [base['slopeT'][0]] * extra + base['slopeT'], 'slopeSegs': base['slopeSegs'], 'refDb': 0.0, 'hits': len(residuals), 'loudHits': len(residuals)}
        json.dump(out, open('/home/claude/snare/fit/%s_%s.json' % (name, side), 'w')); hat._cache.pop('%s_%s' % (name, side), None)
