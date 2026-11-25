"""A cymbal = its clear notes (partials: ringing resonators at fixed pitches, each with its own measured swell and
fade) + the wash underneath (hat.py's measured noise, fitted on the takes with those notes taken out).

    fit(files, name, seconds)        -> fit/<name>.json (notes) and fit/<name>_wash.json (noise)
    render(name, velocity, seed, length)
Left channel only by default (the spaced overheads comb-filter when summed).
"""
import sys, json, numpy as np, soundfile as sf
sys.path.insert(0, '/home/claude/snare/tools')
import hat
from scipy.signal import butter, sosfiltfilt

SR = 48000
STEP = 480           # note envelopes in 10 ms steps
FIT = '/home/claude/snare/fit/%s.json'

def onset(m):
    a = np.abs(m); return max(int(np.argmax(a > a.max() * 0.12)) - 24, 0)

def demod(y, f, bw=4.0):
    """The note at f as a slowly changing complex amplitude: y shifted down by f, low-passed to bw Hz."""
    t = np.arange(len(y)) / SR
    z = y * np.exp(-2j * np.pi * f * t)
    sos = butter(2, bw, 'low', fs=SR, output='sos')
    return 2 * (sosfiltfilt(sos, z.real) + 1j * sosfiltfilt(sos, z.imag))

def find_notes(takes, n_max=24, lo=150, hi=12000, prominence=12.0, window=(0.2, 2.2)):
    """Clear notes: narrow peaks in the takes' averaged long-window spectrum standing well above their surroundings."""
    a, b = int(window[0] * SR), int(window[1] * SR)
    P = np.mean([np.abs(np.fft.rfft(y[a:b] * np.hanning(b - a))) ** 2 for y in takes], 0)
    f = np.fft.rfftfreq(b - a, 1 / SR); d = 10 * np.log10(P + 1e-30)
    df = f[1]; w = int(100 / df)                     # (surroundings: +-100 Hz)
    cands = []
    for k in range(1, len(f) - 1):
        if not (lo < f[k] < hi) or d[k] < d[k - 1] or d[k] < d[k + 1]: continue
        base = np.median(d[max(0, k - w):k + w])
        if d[k] - base > prominence: cands.append((d[k], f[k], d[k] - base))
    cands.sort(reverse=True); notes = []
    for lvl, fk, pr in cands:
        if all(abs(fk - g) > 8 for g in notes): notes.append(fk)
        if len(notes) >= n_max: break
    return sorted(notes)

LOW_EDGES = [40, 150] + hat.EDGES     # (cymbals: the wash reaches down to 40 Hz - the ride's low body under its sustain)

CLICK_MS = 4.0

def fit_click(takes):
    """The stick's strike: a minimum-phase click with the takes' average spectrum over their first CLICK_MS (all
    frequencies arriving together, as a real stroke's do - random-phase noise of the same energy has a blunter
    peak). Scaled to that energy; the closed-loop correction then takes it back out of the wash's first moments."""
    n = int(CLICK_MS / 1000 * SR); N = 4096
    mag = np.sqrt(np.mean([np.abs(np.fft.rfft(y[:n] * np.hanning(2 * n)[n:], N)) ** 2 for y in takes], 0)) + 1e-9
    cep = np.fft.irfft(np.log(mag), N); w = np.zeros(N); w[0] = 1; w[1:N // 2] = 2; w[N // 2] = 1
    mp = np.fft.irfft(np.exp(np.fft.rfft(cep * w, N)), N)[:2 * n]
    mp *= np.hanning(4 * n)[2 * n:]
    e_real = np.mean([np.sum(y[:n] ** 2) for y in takes]); mp *= np.sqrt(e_real / np.sum(mp ** 2))
    return mp

def set_click_gain(name, takes, seeds=(21, 22, 23, 24)):
    """Set the click's level so the model's strike peak matches the takes' (the wash already carries most of the
    first moments' energy; the click adds the coherence that makes the peak)."""
    p = load(name); real = np.mean([20 * np.log10(np.abs(y[:480]).max()) for y in takes])
    lo, hi = 0.0, 1.0
    for _ in range(12):
        g = (lo + hi) / 2; p['clickGain'] = g; _cache[name] = p
        mod = np.mean([20 * np.log10(np.abs(render(name, 0.8, seed=sd, length=0.05)).max()) for sd in seeds])
        if mod > real: hi = g
        else: lo = g
    p['clickGain'] = (lo + hi) / 2; json.dump(p, open(FIT % name, 'w')); _cache.pop(name, None)

def band_power(y, lo, hi, frames):
    z = sosfiltfilt(butter(4, [lo, min(hi, 23900)], 'band', fs=SR, output='sos'), y)
    e = np.convolve(z * z, np.ones(48) / 48, 'same'); e = e[:frames * 48:48]
    return np.pad(e, (0, frames - len(e)))

def correct(name, takes, seconds, seeds=tuple(range(11, 19)), limit_db=6.0, smooth_ms=5.0, notes_fix=True, notes_until=0.4):
    """Closed loop: render the model, compare each band's power over time with the takes, and scale the wash by the
    smoothed ratio (the notes stay as fitted). Gentle on purpose: the ratio is smoothed (at least 5 ms, widening
    with time), limited to +-limit_db per pass, and the result smoothed again - frame-by-frame differences made
    the wash flicker on and off at the attack (heard as crackle)."""
    p = load(name); wash = hat.load(p['wash']); edges = wash['edges']; env = np.array(wash['env']); frames = env.shape[1]
    mods = [render(name, 0.8, seed=sd, length=seconds) for sd in seeds]
    notes_changed = False
    for k, (lo, hi) in enumerate(zip(edges[:-1], edges[1:])):
        pr = hat.smooth_env(np.mean([band_power(y, lo, hi, frames) for y in takes], 0), start_ms=smooth_ms)
        pm = hat.smooth_env(np.mean([band_power(y, lo, hi, frames) for y in mods], 0), start_ms=smooth_ms)
        wsh = np.maximum(env[k], 1e-30)
        # where the model is too loud by more than the wash can give up, the excess is in the NOTES (they sound at
        # once, while a real cymbal's notes bloom in after the strike): pull those notes back - only in the first
        # notes_until seconds, so the warm late tails are never touched
        excess = (pm - pr) - 0.9 * wsh
        fr_ms = int(notes_until * 1000)
        if notes_fix and (excess[:fr_ms] > 0).any():
            inband = [nt for nt in p['notes'] if lo <= nt['f'] < hi]
            if inband:
                tn = np.arange(frames) / 1000.0
                pn = sum(np.interp(tn, np.arange(len(nt['env'])) * p['step'] / SR, np.array(nt['env']) ** 2 / 2, right=0.0) for nt in inband)
                fac = np.ones(frames)
                ok = (pn > 1e-30) & (excess > 0); fac[ok] = np.clip((pn[ok] - excess[ok]) / pn[ok], 0.05, 1.0)
                fac[fr_ms:] = 1.0
                fac = np.clip(hat.smooth_env(fac, start_ms=smooth_ms), 0.05, 1.0)
                for nt in inband:
                    tt_ = np.arange(len(nt['env'])) * p['step'] / SR
                    nt['env'] = (np.array(nt['env']) * np.sqrt(np.interp(tt_, tn, fac))).tolist()
                notes_changed = True
        need = np.clip(pr - pm, -0.9 * wsh, None)
        r = (wsh + need) / wsh
        r_db = np.clip(10 * np.log10(r), -limit_db, limit_db)
        r = 10 ** (r_db / 10)
        env[k] = hat.smooth_env(wsh * hat.smooth_env(r, start_ms=smooth_ms), start_ms=min(3.0, smooth_ms))
    wash['env'] = env.tolist(); json.dump(wash, open(FIT % p['wash'], 'w')); hat._cache.pop(p['wash'], None)
    if notes_changed: json.dump(p, open(FIT % name, 'w')); _cache.pop(name, None)

def fit(files, name, seconds, like='HatTip', channel=0, n_max=24, prominence=12.0, settle=0.01, swell_max=0.3, bw=10.0,
        edges=None, correct_iters=4, attack_iters=3, settle_low=0.025, low_hz=1000.0,
        note_window=(0.2, 2.2)):
    takes = []
    for fpath in files:
        x, sr = sf.read(fpath); assert sr == SR
        m = x[:, channel] if x.ndim > 1 else x
        m = m[onset(m):]; m = np.pad(m, (0, max(0, int(seconds * SR) - len(m))))[:int(seconds * SR)]
        takes.append(m)
    notes = find_notes(takes, n_max=n_max, prominence=prominence, window=note_window)
    # the wash first: the measured-noise engine on the whole takes (the notes are taken out of it below)
    tmp = []
    for i, m in enumerate(takes):
        pth = '/home/claude/snare/rec/_take_%s_%d.wav' % (name, i); sf.write(pth, np.concatenate([np.zeros(int(0.05 * SR)), m]), SR, subtype='FLOAT'); tmp.append(pth)
    hat.fit_takes(tmp, name + '_wash', seconds, like=like, edges=edges or LOW_EDGES)
    wash = hat.load(name + '_wash'); edges = wash['edges']
    # strength: a softer stroke is quieter THROUGHOUT (its tail follows its start). The hats' borrowed rule let soft
    # strokes keep relatively more tail, so in playing the wash built up behind the strokes (user: "saturated").
    wash['slopeT'] = [[r[0]] * len(r) for r in wash['slopeT']]
    env = np.array(wash['env']); colour = np.array(wash['colour'])
    fq = np.fft.rfftfreq(hat.NFFT, 1 / SR)
    k0 = int(settle * SR / STEP)
    out_notes, skipped, swells = [], [], []
    for f0 in notes:
        # each take: refine the pitch (+-3 Hz); the note's envelope (trusted from `settle` (10 ms) on - before that the
        # strike's broadband burst rings through the narrow filter; there it rises in from nothing)
        fs_, envs = [], []
        for y in takes:
            seg = y[int(note_window[0] * SR):int(note_window[1] * SR)]
            cand = np.arange(f0 - 3, f0 + 3.01, 0.25)
            pw = [np.abs(np.sum(seg * np.exp(-2j * np.pi * c * np.arange(len(seg)) / SR))) for c in cand]
            fi = float(cand[int(np.argmax(pw))]); fs_.append(fi)
            envs.append(np.abs(demod(y, fi, bw))[::STEP] ** 2)
        fm = float(np.mean(fs_))
        e = np.sqrt(np.mean(envs, 0))
        # (the low notes bloom in after the strike on a real ride - the narrow tracker smears that away and would
        # sound them at full strength under the stroke: they rise over settle_low instead)
        kk0 = int((settle_low if fm < low_hz else settle) * SR / STEP); kk0 = max(kk0, 1)
        e[:kk0] = e[kk0] * (np.arange(kk0) / kk0) ** 2
        # a note that swells up well after the strike is energy moving around the cymbal, at a different moment on
        # every hit: as a fixed tone it would surface at the same point every time (like the cymbal touching its
        # neighbour). Those become tones whose swell moves from hit to hit (below).
        a_, b_ = int(0.05 * SR / STEP), int(swell_max * SR / STEP)
        if e[b_:].max() > e[a_:b_].max() * 10 ** (1 / 20):   # (louder later than anywhere 50 ms - swell_max: it swells)
            # a SWELLING note: kept as a clean tone, but each take's own envelope is stored and every rendered hit
            # picks one and moves its swell earlier or later (as the real hits do), so no hit has it in the same place
            skipped.append(fm)
            swells.append({'f': fm, 'envs': [np.sqrt(q).tolist() for q in envs]})
        else:
            out_notes.append({'f': fm, 'env': e.tolist()})
        # take the note out of the wash: its power out of its band's envelope, its peak out of the fine colour
        bi = int(np.clip(np.searchsorted(edges, fm) - 1, 0, len(edges) - 2))
        te = np.arange(env.shape[1]) / 1000.0
        p_note = np.interp(te, np.arange(len(e)) * STEP / SR, e ** 2 / 2, right=0.0)
        env[bi] = np.maximum(env[bi] - p_note, env[bi] * 0.1)
        kk = (fq > fm - 15) & (fq < fm + 15); ring = (fq > fm - 80) & (fq < fm + 80) & ~kk
        if ring.any(): colour[kk] = np.minimum(colour[kk], np.median(colour[ring]))
    # each note's own width in the real takes -> its pitch wander
    import linewidth
    allf = [n['f'] for n in out_notes] + [n['f'] for n in swells]
    if allf and seconds >= 3.2:
        pur = np.mean([linewidth.sharp(y, allf) for y in takes], 0)
        for n, pv in zip(out_notes + swells, pur): n['purity'] = float(pv); n['wander'] = sigma_for(pv)
    for lo, hi in zip(edges[:-1], edges[1:]):           # (keep each band's colour averaging 1 - the envelopes carry the level)
        k = (fq >= lo) & (fq < hi); colour[k] /= colour[k].mean()
    wash['env'] = env.tolist(); wash['colour'] = colour.tolist()
    json.dump(wash, open(FIT % (name + '_wash'), 'w')); hat._cache.pop(name + '_wash', None)
    json.dump({'notes': out_notes, 'swells': swells, 'step': STEP, 'wash': name + '_wash', 'slopeT': wash['slopeT'], 'slopeSegs': wash['slopeSegs'],
               'edges': edges, 'takes': len(takes)}, open(FIT % name, 'w')); _cache.pop(name, None)
    p_ = load(name); p_['click'] = fit_click(takes).tolist(); json.dump(p_, open(FIT % name, 'w')); _cache.pop(name, None)
    for it in range(correct_iters):
        correct(name, takes, seconds)
        set_click_gain(name, takes)
    # then the strike's first instants: finer smoothing (2 ms), more renders, so each stroke keeps its own shape
    # (its low thud, the 0.6-1 kHz strike, the stick's definition) against the ring that follows
    for it in range(attack_iters):
        correct(name, takes, seconds, seeds=tuple(range(31, 47)), limit_db=6.0, smooth_ms=2.0)
        set_click_gain(name, takes)
    # how much of the ring (after the attack) the notes carry
    tot = np.mean([np.sum(t[int(0.2 * SR):] ** 2) for t in takes]) / SR
    nt = sum(np.sum(np.array(n['env'])[int(0.2 * SR / STEP):] ** 2 / 2) * STEP / SR for n in out_notes)
    print('%s: %d notes kept (%d swelling late: tones with a moving swell) (%s Hz); after the attack they carry %.0f%% of the sound' % (name, len(out_notes), len(skipped), ', '.join('%.0f' % n['f'] for n in out_notes[:10]) + (' ...' if len(out_notes) > 10 else ''), 100 * nt / tot))
    return out_notes


WANDER_LP = 3.0      # (how fast a note's pitch wanders: below about 3 Hz)

def wander(n, sigma, rng):
    """A slow random pitch drift (Hz) with standard deviation sigma - a cast cymbal's notes never sit still."""
    if sigma <= 0: return np.zeros(n)
    k = max(1, n // 240); w = rng.standard_normal(k + 8)
    sos = butter(2, WANDER_LP / (SR / 240) * 2, 'low', output='sos')
    w = sosfiltfilt(sos, w); w = w / (w.std() + 1e-12) * sigma
    return np.interp(np.arange(n), np.arange(len(w)) * 240 - 4 * 240, w)

_CAL = None
def calibrate():
    """Purity (as linewidth.sharp measures it) of a slowly decaying tone for a range of wander sizes."""
    global _CAL
    if _CAL is None:
        import linewidth
        rng = np.random.default_rng(0); n = int(3.2 * SR); t = np.arange(n) / SR; table = []
        for sg in [0, 0.5, 1, 1.5, 2, 2.5, 3, 4, 5, 6, 8]:
            v = np.mean([linewidth.sharp(np.exp(-t / 1.5) * np.cos(2 * np.pi * np.cumsum(2000 + wander(n, sg, rng)) / SR), [2000])[0] for _ in range(16)])
            table.append((sg, v))
        _CAL = table
    return _CAL

def sigma_for(purity_db):
    tab = calibrate(); sg = np.array([a for a, b in tab]); pv = np.minimum.accumulate(np.array([b for a, b in tab]))   # (monotonic)
    if purity_db >= pv[0]: return 0.0
    return float(np.interp(-purity_db, -pv, sg))

_cache = {}
def load(name):
    if name not in _cache: _cache[name] = json.load(open(FIT % name))
    return _cache[name]

def render(name, velocity=0.8, seed=1, length=3.0, feel=1.0, stick_db=0.0):
    p = load(name); rng = np.random.default_rng(seed)
    out = hat.render(p['wash'], velocity=velocity, seed=seed, length=length, feel=feel)
    v = hat.V_REF * (max(velocity, 1e-3) / hat.V_REF) ** feel
    rel_db = 30 * np.log10(v / hat.V_REF)
    n = int(length * SR); t = np.arange(n) / SR
    edges = p['edges']; mids = [0.001 * (a + b) / 2 for a, b in p['slopeSegs']]
    for note in p['notes']:
        env = np.array(note['env']); te = np.arange(len(env)) * p['step'] / SR
        k = int(np.clip(np.searchsorted(edges, note['f']) - 1, 0, len(edges) - 2))
        sl = np.interp(t, mids, p['slopeT'][k])
        a = np.interp(t, te, env, right=0.0) * 10 ** (sl * rel_db / 20)
        if p.get('noteJitterDb', 0) > 0: a = a * 10 ** (rng.normal(0, p['noteJitterDb']) / 20)   # (this hit's balance of notes)
        # (a whisper of pitch wander, so repeated hits aren't identical copies)
        f = note['f'] * (1 + rng.normal(0, 2e-5))
        out += a * np.cos(2 * np.pi * np.cumsum(f + wander(n, note.get('wander', 0.0), rng)) / SR + rng.uniform(0, 2 * np.pi))
    if 'click' in p:
        c = np.array(p['click']) * p.get('clickGain', 1.0) * 10 ** (rel_db * 1.1 / 20); out[:len(c)] += c[:n]     # (harder = a little sharper)
    tk = stick_tick(p, rel_db, stick_db)
    if tk is not None: out[:len(tk)] += tk[:n]
    for note in p.get('swells', []):
        env = np.array(note['envs'][rng.integers(len(note['envs']))]); te = np.arange(len(env)) * p['step'] / SR
        u = np.exp(rng.uniform(np.log(0.7), np.log(1.4)))          # (its swell earlier or later, this hit)
        tw = np.where(t < 0.05, t, 0.05 + (t - 0.05) / u)
        k = int(np.clip(np.searchsorted(edges, note['f']) - 1, 0, len(edges) - 2))
        sl = np.interp(t, mids, p['slopeT'][k])
        a = np.interp(tw, te, env, right=0.0) * 10 ** (sl * rel_db / 20)
        out += a * np.cos(2 * np.pi * np.cumsum(note['f'] + wander(n, note.get('wander', 0.0), rng)) / SR + rng.uniform(0, 2 * np.pi))
    return out


def play(events, length, seed=1, merge_hz=4.0, restrike_db=0.0, stick_db=0.0):
    """One cymbal played several times: events = [(time_s, fit_name, velocity), ...] (strokes may differ - bow,
    bell, crash - on the same cymbal). Each note of the cymbal is ONE resonator: every stroke feeds energy into it
    (its envelopes add as power) and it keeps one pitch wander - instead of a separate copy of the note per hit,
    whose drifting copies would beat against each other (a dense warble that sounds like saturation).
    The wash (noise) still adds stroke by stroke, as real metal noise does.
    restrike_db: the stick landing on a cymbal that is already ringing damps what is there before adding its own
    ring - each stroke turns everything already sounding down by this much (scaled by the stroke's strength, over
    5 ms). 0 = rings simply pile up (a plain sum of hits)."""
    rng = np.random.default_rng(seed); n = int(length * SR); t = np.arange(n) / SR
    out = np.zeros(n)
    osc = []        # [{'f', 'wander', 'power': array}]
    events = sorted(events, key=lambda e: e[0])
    def damp_after(k):
        # the gain applied to sound started by stroke k by every later stroke (amplitude), as a curve over time
        g = np.ones(n)
        if restrike_db <= 0: return g
        for t1, _, v1 in events[k + 1:]:
            i1 = int(t1 * SR)
            if i1 >= n: break
            d = 10 ** (-restrike_db * min(v1 / 0.9, 1.2) / 20); r = min(240, n - i1)
            g[i1:i1 + r] *= np.linspace(1, d, r); g[i1 + r:] *= d
        return g
    for k, (t0, name, vel) in enumerate(events):
        p = load(name); i0 = int(t0 * SR); m = n - i0
        if m <= 0: continue
        w = hat.render(p['wash'], velocity=vel, seed=seed * 1000 + k, length=m / SR)
        gk = damp_after(k)
        out[i0:i0 + len(w)] += w[:m] * gk[i0:i0 + len(w)]
        v = hat.V_REF * (max(vel, 1e-3) / hat.V_REF); rel_db = 30 * np.log10(v / hat.V_REF)
        if 'click' in p:
            c = np.array(p['click'])[:m] * p.get('clickGain', 1.0) * 10 ** (rel_db * 1.1 / 20); out[i0:i0 + len(c)] += c
        tk = stick_tick(p, rel_db, stick_db)
        if tk is not None: tk = tk[:m]; out[i0:i0 + len(tk)] += tk
        edges = p['edges']; mids = [0.001 * (a + b) / 2 for a, b in p['slopeSegs']]; tl = t[:m]
        for note in p['notes'] + p.get('swells', []):
            if 'envs' in note:
                env = np.array(note['envs'][rng.integers(len(note['envs']))]); u = np.exp(rng.uniform(np.log(0.7), np.log(1.4)))
                tw = np.where(tl < 0.05, tl, 0.05 + (tl - 0.05) / u)
            else:
                env = np.array(note['env']); tw = tl
            te = np.arange(len(env)) * p['step'] / SR
            b = int(np.clip(np.searchsorted(edges, note['f']) - 1, 0, len(edges) - 2))
            a = np.interp(tw, te, env, right=0.0) * 10 ** (np.interp(tl, mids, p['slopeT'][b]) * rel_db / 20)
            if p.get('noteJitterDb', 0) > 0: a = a * 10 ** (rng.normal(0, p['noteJitterDb']) / 20)
            o = next((q for q in osc if abs(q['f'] - note['f']) < merge_hz), None)
            if o is None:
                o = {'f': note['f'], 'wander': note.get('wander', 0.0), 'power': np.zeros(n)}; osc.append(o)
            o['power'][i0:] += (a * gk[i0:]) ** 2
    for o in osc:
        out += np.sqrt(o['power']) * np.cos(2 * np.pi * np.cumsum(o['f'] + wander(n, o['wander'], rng)) / SR + rng.uniform(0, 2 * np.pi))
    return out


def set_note_jitter(name, files, channel=0, a=0.05, b=1.0):
    """How much each note's level differs between the takes (median standard deviation, dB) - stored so every
    rendered hit gets its own balance of notes (a China's tones trade places from hit to hit)."""
    takes = []
    for f in files:
        x = sf.read(f)[0]; m = x[:, channel] if x.ndim > 1 else x; takes.append(m[onset(m):][:int(max(b, 1.0) * SR) + SR])
    p = load(name); sd = []
    for n in p['notes']:
        e = [10 * np.log10(np.mean(np.abs(demod(y, n['f'], 10.0)[int(a * SR):int(b * SR)]) ** 2) + 1e-30) for y in takes]
        sd.append(np.std(e))
    p['noteJitterDb'] = float(np.median(sd)); json.dump(p, open(FIT % name, 'w')); _cache.pop(name, None)
    return p['noteJitterDb']

def stick_tick(p, rel_db, stick_db=0.0):
    """The stick's wood-on-metal tick (25 Nov): a ~1.5 ms burst in its own band (2-5 kHz on the ride), one fixed shape
    per cymbal, louder for harder strokes. Its level is fitted so the strike stands out from the ring as on the takes."""
    t = p.get('tick')
    if not t: return None
    k = int(t['ms'] / 1000 * SR); r = np.random.default_rng(t.get('seed', 777))
    z = sosfiltfilt(butter(4, [t['lo'], t['hi']], 'band', fs=SR, output='sos'), np.pad(r.standard_normal(k), (k, k)))[k:2 * k + k]
    z = z * np.hanning(len(z)) ; z /= np.sqrt(np.mean(z ** 2)) + 1e-12
    return z * t['gain'] * 10 ** ((rel_db * 1.2 + stick_db) / 20)   # (stick_db: the STICK control - 0 = as recorded)

def fit_tick(name, files, lo=2000.0, hi=5000.0, ms=1.5, seeds=range(6)):
    """Set the tick's level so the model's strike burst (lo-hi, first 4 ms, over the ring 20-60 ms later) matches the takes'."""
    PRE = 96
    def burst(y):
        z = sosfiltfilt(butter(4, [lo, hi], 'band', fs=SR, output='sos'), y)
        return 10 * np.log10(np.mean(z[PRE:PRE + int(0.004 * SR)] ** 2)) - 10 * np.log10(np.mean(z[PRE + int(0.02 * SR):PRE + int(0.06 * SR)] ** 2))
    re = []
    for f in files:
        x = sf.read(f)[0]; m = np.concatenate([np.zeros(PRE), x[:, 0] if x.ndim > 1 else x]); o = onset(m); re.append(m[o - PRE:o + int(0.3 * SR)])
    target = np.mean([burst(y) for y in re])
    p = load(name); glo, ghi = 0.0, 0.2
    for _ in range(14):
        g = (glo + ghi) / 2; p['tick'] = {'lo': lo, 'hi': hi, 'ms': ms, 'gain': g}; _cache[name] = p
        got = np.mean([burst(np.concatenate([np.zeros(PRE), render(name, 0.8, seed=s, length=0.3)])) for s in seeds])
        if got > target: ghi = g
        else: glo = g
    p['tick']['gain'] = (glo + ghi) / 2; json.dump(p, open(FIT % name, 'w')); _cache.pop(name, None)
    real_pk = np.mean([20 * np.log10(np.abs(y).max()) for y in re])
    mod_pk = np.mean([20 * np.log10(np.abs(render(name, 0.8, seed=s, length=0.3)).max()) for s in seeds])
    return target, got, mod_pk - real_pk
