"""Per strength: search ringRise, wireRise and minModeHz (the first moments of a stroke) against the real hits,
with the same measure as score.py (bands x 0-10 / 10-50 / 50-300 ms, 45 dB floor, plus half the peak error)."""
import sys, os, json, itertools; sys.path.insert(0, '/home/claude/snare/tools')
import numpy as np, snare, snarediag as D
BB = ((25, 60), (60, 120), (120, 300), (300, 1000), (1000, 3000), (3000, 8000), (8000, 20000)); WW = ((0, .01), (.01, .05), (.05, .3))
def score(d, seeds=(3, 4, 5)):
    R = D.reals(d, 0.6); F = [D.fake(d, s, 0.6) for s in seeds]
    Rt = np.array([[np.mean([D.lvl(r, lo, hi, a, b) for r in R]) for a, b in WW] for lo, hi in BB])
    Ft = np.array([[np.mean([D.lvl(f, lo, hi, a, b) for f in F]) for a, b in WW] for lo, hi in BB])
    k = Rt > Rt.max() - 45; d_ = (Ft - Rt)[k]
    pk = np.mean([20 * np.log10(np.abs(f).max()) for f in F]) - np.mean([20 * np.log10(np.abs(r).max()) for r in R])
    return np.sqrt(np.mean(d_ ** 2) + (pk / 2) ** 2), np.sqrt(np.mean(d_ ** 2)), pk
# (a kick's low end is real: only the lowest "rings" can be dropped there)
GRID = {'minModeHz': ((0.0, 25.0, 35.0) if snare.KICK else (0.0, 90.0, 130.0, 175.0)), 'wireRise': (0.0, 0.002, 0.004, 0.007, 0.010, 0.014, 0.020),
        'ringRise': (0.0, 0.002, 0.004, 0.007, 0.010, 0.014), 'tickScale': (0.35, 0.5, 0.7, 1.0, 1.4),
        'ringGain': (0.6, 0.7, 0.8, 0.9, 1.0, 1.1),
        'ringsHpHz': ((0.0,) if snare.KICK else ((0.0, 40.0, 55.0, 70.0) if snare.TOM else (0.0, 50.0, 65.0)))}
# (toms: only high-passes well under the 14"'s ~88 Hz - the tuner checks by ear-proxy, the score)
for d in sys.argv[1:]:
    p = snare.FITS[d]
    for k in GRID: p.setdefault(k, 1.0 if k in ('tickScale', 'ringGain') else 0.0)
    if snare.TOM: GRID['minModeHz'] = (0.0, 45.0, 60.0)
    p['pushMs'] = 0.0   # (the stick-push start overshoots - see PLAN; the rise is used)
    cur = score(d)
    for rnd in range(3):                      # (one setting at a time, three rounds)
        changed = False
        for k, vals in GRID.items():
            keep = p[k]; best = (cur, keep)
            for v in vals:
                if v == keep: continue
                p[k] = v; sc = score(d)
                if sc[0] < best[0][0] - 0.02: best = (sc, v)
            p[k] = best[1]; changed |= best[1] != keep; cur = best[0]
        if not changed: break
    print('%-9s low rings from %.0f Hz, wires rise %.0f ms, rings rise %.0f ms, tick x%.2f -> score %.2f (typical %.1f, peak %+.1f)' % (d, p['minModeHz'], p['wireRise'] * 1000, p['ringRise'] * 1000, p['tickScale'], *cur))
    json.dump(snare.FITS, open('/home/claude/snare/fit/%s.json' % snare.FITNAME, 'w'))
