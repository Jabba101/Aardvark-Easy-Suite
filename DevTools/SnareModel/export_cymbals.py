"""Export the approved cymbal and hi-hat fits as the plugin's cymbal data (25 Nov). Plain text, one list per line:
    CYMBAL <instrument>          (hats, ride, crash17, crash18, crash19, crash20, china)
    FIT <name>                   (a stroke on it: HatTip, RideMBell, ...)
      wash <bands>  then per band:  band <lo> <hi> | sos <bandpass sections> | slope <4 segment slopes> | env <1 ms powers>
      colour <2049 bins, the fine colour>     segs <4 segment mid-times, s>
      note <f> <wander Hz> <10 ms envelope...>          swell <f> <wander> then swellenv lines (one per take)
      jitter <dB>   click <waveform, incl. its gain>   tick <waveform at strength 0 dB>   (ride bow / bell)
    python3 export_cymbals.py -> cymdata.txt"""
import sys, os, json, numpy as np
sys.path.insert(0, '/home/claude/snare/tools')
from scipy.signal import butter, sosfiltfilt, sosfilt
SR = 48000
F = '/home/claude/snare/fit/%s.json'
CYM = [('hats', ['HatTip', 'HatEdge', 'HatFoot', 'HatOpen']), ('ride', ['RideMTip', 'RideMBell', 'RideMCrash']),
       ('crash17', ['CrashAC17']), ('crash18', ['CrashAC18']), ('crash19', ['CrashSK19']), ('crash20', ['CrashSK20']), ('china', ['China20'])]
def fl(xs, fmt='%.6g'): return ' '.join(fmt % float(x) for x in xs)

def wash_lines(w):
    L = ['wash %d' % (len(w['edges']) - 1)]
    mids = [0.001 * (a + b) / 2 for a, b in w['slopeSegs']]; L.append('segs ' + fl(mids))
    L.append('colour ' + fl(np.sqrt(np.array(w['colour']))))
    for k, (lo, hi) in enumerate(zip(w['edges'][:-1], w['edges'][1:])):
        L.append('band %g %g' % (lo, min(hi, 23900)))
        L.append('sos ' + fl(butter(4, [lo, min(hi, 23900)], 'band', fs=SR, output='sos').ravel(), '%.10g'))
        L.append('slope ' + fl(w['slopeT'][k] if 'slopeT' in w else [w['slopes'][k]] * 4))
        L.append('env ' + fl(w['env'][k], '%.4g'))
        # (hat.render starts each band's filter from rest at the stroke: the band comes up over a few ms, and the
        #  fitted envelopes include that. The live engine reads running noise, so it gets the same start-up curve:
        #  mean power per 1 ms over the first 60 ms, relative to the steady power)
        sos = butter(4, [lo, min(hi, 23900)], 'band', fs=SR, output='sos')
        z = sosfilt(sos, np.random.default_rng(k).standard_normal((300, int(0.5 * SR))), axis=1)
        steady = np.mean(z[:, int(0.2 * SR):] ** 2)
        curve = np.mean(z[:, :int(0.06 * SR)] ** 2, axis=0).reshape(60, 48).mean(1) / steady
        L.append('start ' + fl(curve))
    return L

def main():
  out = []
  for inst, fits in CYM:
      out.append('CYMBAL %s' % inst)
      for name in fits:
          p = json.load(open(F % name)); out.append('FIT %s' % name)
          if 'wash' in p and isinstance(p['wash'], str):          # (a cymbal: notes + its wash)
              out += wash_lines(json.load(open(F % p['wash'])))
              # (the notes' strength response: the cymbal fit's own per-band slopes, looked up by the note's band)
              edges = p['edges']; slT = p['slopeT']
              for n in p['notes']:
                  b = int(np.clip(np.searchsorted(edges, n['f']) - 1, 0, len(edges) - 2))
                  out.append('note %.6g %.6g ' % (n['f'], n.get('wander', 0.0)) + fl(slT[b]) + ' ' + fl(n['env'], '%.4g'))
              for n in p.get('swells', []):
                  b = int(np.clip(np.searchsorted(edges, n['f']) - 1, 0, len(edges) - 2))
                  out.append('swell %.6g %.6g %d ' % (n['f'], n.get('wander', 0.0), len(n['envs'])) + fl(slT[b]))
                  for e in n['envs']: out.append('swellenv ' + fl(e, '%.4g'))
              out.append('jitter %.6g' % p.get('noteJitterDb', 0.0))
              if 'click' in p: out.append('click ' + fl(np.array(p['click']) * p.get('clickGain', 1.0)))
              if p.get('tick'):
                  t = p['tick']; k = int(t['ms'] / 1000 * SR); r = np.random.default_rng(t.get('seed', 777))
                  z = sosfiltfilt(butter(4, [t['lo'], t['hi']], 'band', fs=SR, output='sos'), np.pad(r.standard_normal(k), (k, k)))[k:2 * k + k]
                  z = z * np.hanning(len(z)); z /= np.sqrt(np.mean(z ** 2)) + 1e-12
                  out.append('tick ' + fl(z * t['gain']))
          else:                                                    # (a hat stroke: wash only)
              out += wash_lines(p)
      print(inst, fits, flush=True)
  path = '/home/claude/easy-comp/Plugins/AardvarkKit/Data/cymdata.txt'
  open(path, 'w').write('\n'.join(out) + '\n'); print('cymdata.txt: %.1f MB' % (os.path.getsize(path) / 1e6))

if __name__ == '__main__': main()
