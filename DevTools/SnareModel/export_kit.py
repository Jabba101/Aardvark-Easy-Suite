"""Export the approved drum fits as the plugin's kit data (25 Nov): everything fixed per strength layer worked out once,
so the plugin only does the per-stroke work. One plain text file, one value or list per line:
    DRUM <name> <kick|tom|snare>        LAYER <name> <real peak dB>
    then key / value lines: modes (f t60 amp phase per ring, final - filters, resonance and ring gain applied),
    contact, ringRise, hp (biquad sections), glide A tau, wires hold plateau rate pulseHz depth wireRise buzz hp150,
    fir (the wires' 511-tap colour filter), tick (the stick's click as a waveform), push (air push, at 48 kHz),
    vary (level tilt wires tick glide spreads).
    python3 export_kit.py  -> kitdata.txt"""
import sys, os, json, glob, importlib, numpy as np
sys.path.insert(0, '/home/claude/snare/tools')
from scipy.signal import firwin2, butter, sosfilt
os.environ['DRUM'] = 'Tom10'; os.environ['FITNAME'] = 'Tom10_24'
import snare, drumplay as P
SR = 48000
DRUMS = [   # name, fit, kind, takes folder, layer names
    ('kick', 'KickStd24', 'kick', '/home/claude/kstd', ['Std']),
    ('kick_felt', 'KickFelt24', 'kick', '/home/claude/kfelt', ['Soft', 'Med', 'Hard']),
    ('snare', 'SD296n', 'snare', '/home/claude/snare_close', ['Softest', 'Softer', 'Soft', 'Med_Soft', 'Med', 'Med_Hard', 'Hard']),
    ('sidestick', 'SS296', 'snare', '/home/claude/ss_top', ['Soft', 'Med', 'Med-Hard', 'Hard']),
    ('tom10', 'Tom10_24', 'tom', '/home/claude/t10', ['Soft', 'Med', 'Hard']),
    ('tom12', 'Tom12_24', 'tom', '/home/claude/t12', ['Soft', 'Med', 'Hard']),
    ('tom14', 'Tom14_24', 'tom', '/home/claude/t14', ['Soft', 'Med', 'Hard'])]
VAR = json.load(open('/home/claude/snare/fit/variation24_cal.json'))

def fl(xs): return ' '.join('%.7g' % float(x) for x in xs)

def layer_lines(p, kind):
    KICK, TOM = kind == 'kick', kind == 'tom'
    L = []
    resonance = p.get('resonance', 0.0 if TOM else 1.0)
    live = [m for m in p['modes'] if m['t60'] >= 0.03]
    loud = max(abs(m['amp']) for m in live)
    own = max([1.2] + [m['t60'] for m in live if abs(m['amp']) > loud * 0.5])
    rows = []
    for m in p['modes']:
        if m['t60'] < 0.03 or m['f'] < p.get('minModeHz', 0.0): continue
        t60 = m['t60']
        if t60 > own: t60 = own * (t60 / own) ** resonance
        rows += [m['f'], t60, m['amp'] * p.get('ringGain', 1.0), m['phase']]
    L.append('modes ' + fl(rows))
    L.append('contact %.7g' % p.get('contact', 0.008 if KICK else 0.003))
    L.append('ringRise %.7g' % p.get('ringRise', 0.0))
    if p.get('ringsHpHz', 0) > 0: L.append('hp ' + fl(butter(4, p['ringsHpHz'], 'high', fs=SR, output='sos').ravel()))
    if 'glide' in p: L.append('glide ' + fl(p['glide']))
    w = p['wires']; depth = w['depth'] if p.get('pulse', not (KICK or TOM)) else 0.0
    L.append('wires ' + fl([w['hold'], w['plateau'], w['rate'], w['pulseHz'], depth, p.get('wireRise', 0.0), p.get('buzz', 1.0), 0 if (KICK or TOM) else 1]))
    wc = np.array(p['wireColour'])
    if not (KICK or TOM): wc = wc * np.clip(np.linspace(0, SR / 2, len(wc)) / 200.0, 0, 1)
    L.append('fir ' + fl(firwin2(511, np.linspace(0, 1, len(wc)), wc)))
    # the stick's click: exactly as snare.render makes it with a stroke's offsets on (fixed shape, seed tickSeed)
    snare.KICK, snare.TOM = KICK, TOM
    snare.FITS = {'x': p}
    full = snare.render('x', 0.8, seed=1, length=0.05, human={}, wires=0.0)
    body = snare.render('x', 0.8, seed=1, length=0.05, human={}, wires=0.0, click=False)
    tick = (full - body)[:int(0.02 * SR)]
    L.append('tick ' + fl(tick))
    if 'push' in p:
        pu = np.array(p['push']); tp = np.arange(len(pu)) / 6000.0; t = np.arange(int(tp[-1] * SR)) / SR
        L.append('push ' + fl(np.interp(t, tp, pu)))
    return L

out = ['HP150 ' + fl(butter(4, 150, 'high', fs=SR, output='sos').ravel())]   # (the snare's wires: no deep bass)
for name, fit, kind, folder, layers in DRUMS:
    fits = json.load(open('/home/claude/snare/fit/%s.json' % fit))
    lay = dict(P.layers(folder, layers))
    out.append('DRUM %s %s' % (name, kind))
    for ln in layers:
        out.append('LAYER %s %.4f' % (ln, lay[ln]))
        out += layer_lines(fits[ln], kind)
        v = VAR.get(fit, {}).get(ln, {})
        out.append('vary ' + fl([v.get(k, 0.0) for k in ('level', 'tilt', 'wires', 'tick', 'glide')]))
    print(name, len(layers), 'layers', flush=True)
open('/home/claude/easy-comp/Plugins/AardvarkKit/Data/kitdata.txt', 'w').write('\n'.join(out) + '\n')
print('kitdata.txt: %.1f MB' % (os.path.getsize('/home/claude/easy-comp/Plugins/AardvarkKit/Data/kitdata.txt') / 1e6))
