"""The whole modelled kit playing together (25 Nov) - for listening. Drums: snare.py fits per drum (one module, FITS
swapped per stroke), measured strength layers and per-stroke variation (drumplay). Cymbals: hats via hat.py (an open
hat is choked by the next closed / pedal hat), ride / crashes / China via cymbal.play (one set of resonators per
cymbal, every stroke on it feeding them). Balance and panning are rough listening defaults only - the user mixes.
    events: (time_s, instrument, velocity 0-1)   instruments: kick, kick_felt, snare, tom10, tom12, tom14,
    hat_tip, hat_edge, hat_foot, hat_open, ride, ride_bell, ride_crash, crash17, crash18, crash19, crash20, china
    render(events, length) -> stereo array (drummer's view)"""
import sys, os, json, numpy as np
sys.path.insert(0, '/home/claude/snare/tools')
os.environ.setdefault('DRUM', 'Tom10'); os.environ.setdefault('FITNAME', 'Tom10_24')
import snare, drumplay as P, hat, cymbal, ohmodel

SR = 48000
FIT = '/home/claude/snare/fit/%s.json'
VAR = json.load(open(FIT % 'variation24_cal'))
DRUMS = {   # instrument: (fit, takes folder for the strength layers, layer names)
    'kick': ('KickStd24', '/home/claude/kstd', ['Std']),
    'kick_felt': ('KickFelt24', '/home/claude/kfelt', ['Soft', 'Med', 'Hard']),
    'snare': ('SD296n', '/home/claude/snare_close', ['Softest', 'Softer', 'Soft', 'Med_Soft', 'Med', 'Med_Hard', 'Hard']),
    'tom10': ('Tom10_24', '/home/claude/t10', ['Soft', 'Med', 'Hard']),
    'tom12': ('Tom12_24', '/home/claude/t12', ['Soft', 'Med', 'Hard']),
    'tom14': ('Tom14_24', '/home/claude/t14', ['Soft', 'Med', 'Hard'])}
HATS = {'hat_tip': 'HatTip', 'hat_edge': 'HatEdge', 'hat_foot': 'HatFoot', 'hat_open': 'HatOpen'}
CYMBALS = {   # instrument: (cymbal, fit)
    'ride': ('ride', 'RideMTip'), 'ride_bell': ('ride', 'RideMBell'), 'ride_crash': ('ride', 'RideMCrash'),
    'crash17': ('crash17', 'CrashAC17'), 'crash18': ('crash18', 'CrashAC18'), 'crash19': ('crash19', 'CrashSK19'),
    'crash20': ('crash20', 'CrashSK20'), 'china': ('china', 'China20')}
# listening balance: each instrument's level at a full stroke (dB, relative) and pan (-1 left .. +1 right, drummer's view)
LEVEL = {'kick': -4, 'kick_felt': -4, 'snare': -4, 'tom10': -6, 'tom12': -6, 'tom14': -6, 'hats': -15, 'ride': -14,
         'crash17': -9, 'crash18': -9, 'crash19': -9, 'crash20': -9, 'china': -9}
PAN = {'kick': 0.0, 'kick_felt': 0.0, 'snare': 0.05, 'tom10': -0.15, 'tom12': 0.1, 'tom14': 0.45, 'hats': -0.5,
       'ride': 0.55, 'crash17': -0.6, 'crash18': 0.4, 'crash19': -0.35, 'crash20': 0.6, 'china': 0.75}

_fits, _lay, _ref = {}, {}, {}
def _drum(inst):
    fit, folder, names = DRUMS[inst]
    if fit not in _fits:
        _fits[fit] = json.load(open(FIT % fit)); _lay[fit] = P.layers(folder, names)
    snare.FITS = _fits[fit]; snare.TOM = fit.startswith('Tom'); snare.KICK = fit.startswith('Kick')
    return fit
def _norm(key, sig_full):
    """Scale so a full-strength stroke of this instrument peaks at LEVEL[key]."""
    if key not in _ref: _ref[key] = np.abs(sig_full).max() + 1e-12
    return 10 ** (LEVEL[key] / 20) / _ref[key]

OHDRUM = {'kick': 'kick', 'kick_felt': 'kick_felt', 'snare': 'snare', 'tom10': 'tom10', 'tom12': 'tom12', 'tom14': 'tom14'}

def render(events, length, seed=1, stick_db=0.0, oh_db=None, close=True):
    """oh_db: the drums' OVERHEADS level vs as recorded (None = no overheads); close=False leaves the close mics out
    (overheads only). Cymbals are overhead sounds already (modelled from the overheads) and always play."""
    n = int(length * SR); L = np.zeros(n); R = np.zeros(n)
    def put(sig, t, key):
        pan = PAN[key]; gl, gr = np.cos((pan + 1) * np.pi / 4), np.sin((pan + 1) * np.pi / 4)
        i = int(t * SR); m = min(len(sig), n - i)
        if m > 0: L[i:i + m] += sig[:m] * gl * np.sqrt(2); R[i:i + m] += sig[:m] * gr * np.sqrt(2)
    events = sorted(events, key=lambda e: e[0]); rng = np.random.default_rng(seed)
    # drums
    for k, (t, inst, v) in enumerate(events):
        if inst not in DRUMS: continue
        fit = _drum(inst)
        if inst not in _ref:
            full = P.stroke(snare, _lay[fit], 1.0, seed=1, length=0.6)[0]; _norm(inst, full)
        sig, nm = P.stroke(snare, _lay[fit], v, seed=seed * 7000 + k, length=1.6 if inst.startswith(('tom', 'kick')) else 1.0, var=VAR.get(fit))
        if close: put(sig * _norm(inst, None), t, inst)
        if oh_db is not None:
            lay = _lay[fit]; want = lay[-1][1] + 40 * np.log10(max(v, 1e-3)); pk = dict(lay)[nm]
            oh = ohmodel.overheads(OHDRUM[inst], '' if inst == 'kick' else nm, sig, 10 ** ((want - pk) / 20), seed=seed * 13 + k)
            oh *= _norm(inst, None) * 10 ** (oh_db / 20); i = int(t * SR); m_ = min(len(oh), n - i)
            if m_ > 0: L[i:i + m_] += oh[:m_, 0]; R[i:i + m_] += oh[:m_, 1]
    # hats: an open hat rings until the next closed / pedal hat chokes it (25 ms)
    hev = [(t, inst, v) for t, inst, v in events if inst in HATS]
    if hev and 'hats' not in _ref: _norm('hats', hat.render('HatEdge', 0.9, seed=1, length=0.3))
    for k, (t, inst, v) in enumerate(hev):
        ring = 3.0 if inst == 'hat_open' else 0.4
        if inst == 'hat_open':
            nxt = [t2 for t2, i2, _ in hev if t2 > t and i2 != 'hat_open']
            if nxt: ring = min(ring, nxt[0] - t + 0.025)
        sig = hat.render(HATS[inst], velocity=v, seed=seed * 9000 + k, length=ring)
        if inst == 'hat_open' and len(sig) > int(0.025 * SR):
            a = int(0.025 * SR); sig[-a:] *= np.linspace(1, 0, a)
        put(sig * _norm('hats', None), t, 'hats')
    # cymbals: one set of resonators per cymbal
    for cym in sorted({c for c, _ in CYMBALS.values()}):
        cev = [(t, CYMBALS[inst][1], v) for t, inst, v in events if inst in CYMBALS and CYMBALS[inst][0] == cym]
        if not cev: continue
        if cym not in _ref:
            ref_fit = {'ride': 'RideMTip', 'china': 'China20'}.get(cym, CYMBALS[cym][1] if cym in CYMBALS else None)
            ref_fit = ref_fit or [f for c, f in CYMBALS.values() if c == cym][0]
            _norm(cym, cymbal.render(ref_fit, 0.9, seed=1, length=0.3))
        t0 = cev[0][0]; sig = cymbal.play([(t - t0, f, v) for t, f, v in cev], length - t0, seed=seed * 11 + len(cym), stick_db=stick_db if cym == 'ride' else 0.0)
        put(sig * _norm(cym, None), t0, cym)
    return np.stack([L, R], 1)
