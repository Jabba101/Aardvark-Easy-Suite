"""The first modelled SD296 (not shipped): fitted rings + a stick + snare wires that slap only while the bottom head moves."""
import sys; sys.path.insert(0, '/home/claude/snare/tools')
import json, numpy as np, soundfile as sf
import roomfilter
from scipy.signal import butter, sosfilt, sosfiltfilt, firwin2, fftconvolve
SR = 48000
TICK_EDGES = [250, 500, 1000, 2000, 4000, 8000, 16000, 23900]
import os
DRUM = os.environ.get('DRUM', 'SD296')
KICK = DRUM.startswith('Kick')
TOM = DRUM.startswith('Tom')
CONTACT = 0.008 if KICK else 0.003   # (how long the beater / stick stays on the head)
FITNAME = os.environ.get('FITNAME', DRUM)
FITS = json.load(open('/home/claude/snare/fit/%s.json' % FITNAME))

def coloured_noise(colour, n, rng):
    taps = firwin2(511, np.linspace(0, 1, len(colour)), colour)
    # (long enough noise that every output sample is fully filtered - no start-up silence)
    return fftconvolve(rng.standard_normal(n + len(taps) - 1), taps, 'valid')

def wire_drive(modes, n, velocity):
    t = np.arange(n) / SR; low = np.zeros(n)
    for m in modes:
        if m['f'] < 450:
            low += m['amp'] * np.exp(-6.9078 * t / m['t60']) * np.cos(2 * np.pi * m['f'] * t + m['phase'])
    d = np.abs(low * velocity); w = 96
    return np.convolve(d, np.ones(w) / w, 'same')

def tick_window(n):
    """A snare's stick: a short swell. A kick's beater: sharp from the first instant, then dying away."""
    if not KICK: return np.hanning(n)
    t = np.arange(n) / SR
    return (1 - np.exp(-t / 0.0003)) * np.exp(-t / 0.0025)

def render(damping='No_Dampening', velocity=0.8, wires=1.0, seed=1, length=1.9, threshold=None, power=None, settle=None, slap=None, click=True, pitch=1.0, dry=False, feel=None, resonance=None, human=None):
    p = FITS[damping]; rng = np.random.default_rng(seed)
    # (25 Nov: the stick's click keeps ONE shape per strength layer - a fresh random click on every stroke varied far
    #  more than the user's real strokes; its stroke-to-stroke variation now comes only from the measured 'tick')
    rng_tick = np.random.default_rng(p.get('tickSeed', 12345)) if human is not None else rng
    hu = human or {}   # (25 Nov: this stroke's own offsets, drawn from the user's measured take-to-take variation -
                       #  level dB, tilt dB/octave about 500 Hz, wires dB, tick dB, glide (pitch ratio))
    # FEEL (velocity sensitivity): 1 = soft hits change as much as on the recordings; lower = soft hits stay
    # closer to the full hit (every loudness and tone change scales down together). A plugin knob later.
    if feel is None: feel = p.get('feel', 0.3 if KICK else 1.0)
    velocity = 0.8 * (max(velocity, 1e-3) / 0.8) ** feel
    n = int(length * SR); t = np.arange(n) / SR
    v_ref = 0.8   # the recorded hits: medium-hard
    # the rings: their measured response to the recorded hit, scaled for this hit -
    # softer = quieter and darker (a longer stick contact), harder = louder and brighter
    tilt = velocity - v_ref
    if 'glide' in p:   # (24 Nov toms: the MEASURED glide - every ring starts sharp by A and settles with tau)
        lift = 1.0 + max(p['glide'][0] + hu.get('glide', 0.0), 0.0) * np.exp(-t / p['glide'][1])
    else:
        lift = 1.0 + 0.010 * (velocity ** 2 - v_ref ** 2) * np.exp(-t / 0.03)
    head = np.zeros(n)
    # the stick's PUSH (24 Nov): a raised-cosine force lasting pushMs - the rings grow out of it, as on a real head.
    # (Fading the rings in instead smeared a strong 228 Hz ring down into the deep bass - a false thump.)
    push = None
    if p.get('pushMs', 0) > 0:
        kp = max(int(p['pushMs'] / 1000 * SR), 2); push = np.sin(np.pi * np.arange(kp) / (kp - 1)) ** 2; push /= push.sum()
        def push_gain(f):
            return max(abs(np.sum(push * np.exp(-2j * np.pi * f * np.arange(kp) / SR))), 0.05)
    # RESONANCE: the weak rings that outlast the drum itself are the kit and room singing along (not the drum).
    # 1 = as recorded; 0 = nothing rings on longer than the drum's own sustain.
    if resonance is None: resonance = p.get('resonance', 0.0 if TOM else 1.0)   # (toms: off by default - the user's choice; room reverb goes on the whole kit later)
    live = [m for m in p['modes'] if m['t60'] >= 0.03]
    loud = max(abs(m['amp']) for m in live)
    own = max([1.2] + [m['t60'] for m in live if abs(m['amp']) > loud * 0.5])   # (the drum's own sustain: at least 1.2 s)
    for m in p['modes']:
        if m['t60'] < 0.03: continue   # (shorter than 30 ms: the stick's impact, not a ring - the tick carries it)
        if m['f'] < p.get('minModeHz', 0.0): continue   # (24 Nov: the fit's very low "rings" are the stick's shove - a thump)
        g = (velocity / v_ref) ** 1.5 * np.exp(tilt * 0.9 * (m['f'] * pitch / 1000.0))
        if hu.get('tilt'): g *= 10 ** (hu['tilt'] * np.log2(max(m['f'] * pitch, 20.0) / 500.0) / 20)
        if dry: g /= roomfilter.boost(m['f'])   # (the room taken out of this ring, before it's moved)
        # (re-pitched like a real drum: every ring moves together; a lower drum sustains a little longer)
        t60 = m['t60']
        if t60 > own: t60 = own * (t60 / own) ** resonance
        f_m = m['f'] * pitch; t60_m = t60 * pitch ** -0.5
        ph = 2 * np.pi * np.cumsum(f_m * lift) / SR + m['phase']
        # (the fit is only trusted from 3 ms on: during the stick contact each ring holds its 3 ms strength, rising in)
        if push is not None:
            # (24 Nov: the ring as the head's own response from the instant of the strike; the stick's push below
            #  shapes the start. Its level is pre-divided by what the push passes at this pitch, so the fitted
            #  strength is kept)
            ring = g * m['amp'] / push_gain(f_m) * np.exp(-6.9078 * t / t60_m) * np.cos(ph)
        else:
            ring = g * m['amp'] * np.exp(-6.9078 * np.maximum(t, p.get('contact', CONTACT)) / t60_m) * np.cos(ph)
        # (24 Nov SD296: a ring below 150 Hz is mostly the strike's low shove carried on into the body - it swells in
        #  over ~10 ms; sounding it at full strength at the strike made a thump 11-12 dB over the real first 10 ms)
        if m['f'] * pitch < p.get('lowSwellHz', 0.0): ring = ring * np.where(t < 0.010, np.sin(0.5 * np.pi * t / 0.010) ** 2, 1.0)
        head += ring
    # (the rings build up while the stick is on the head - about 3 ms)
    if push is not None:
        head = fftconvolve(head, push)[:n]
    else:
        c = p.get('contact', CONTACT)
        ramp = np.where(t < c, np.sin(0.5 * np.pi * np.clip(t / c, 0, 1)) ** 2, 1.0)
        head *= ramp
        rr = p.get('ringRise', 0.0)                     # (24 Nov: a softer stroke gets the head moving more slowly)
        if rr > 0: head *= np.where(t < rr, np.sin(0.5 * np.pi * np.clip(t / rr, 0, 1)) ** 2, 1.0)
    head *= p.get('ringGain', 1.0)                 # (24 Nov: a level trim on the rings, found by the tuner)
    if p.get('ringsHpHz', 0) > 0:
        # (24 Nov SD296: nothing real below ~60 Hz; the rings' fade-in smears some energy down there - a sub thump)
        head = sosfilt(butter(4, p['ringsHpHz'], 'high', fs=SR, output='sos'), head)
    # the wires: a plateau while the drum is loud, then a smooth fade - pulsing as the snare-side head swings into them
    w = p['wires']
    level = (velocity / v_ref) ** 1.4
    rate = w['rate'] * (v_ref / max(velocity, 0.05)) ** 0.5          # softer: the wires drop away sooner
    hold = w['hold'] * min(1.0, velocity / v_ref)
    edb = np.where(t < hold, w['plateau'], w['plateau'] - rate * (t - hold))
    edb = np.where(t < 0.002, w['plateau'] + 20 * np.log10(np.clip(t / 0.002, 1e-4, 1)), edb)
    env = 10 ** (edb / 20) * level
    # (only snare wires really pulse in time with the head; on a kick or toms a buzz pulsing at the drum's pitch
    #  is exactly the sound of a straining preamp - so there it stays steady, and the model stays clean)
    depth = w['depth'] if p.get('pulse', not (KICK or TOM)) else 0.0
    pulse = 1 + depth * np.cos(2 * np.pi * w['pulseHz'] * t + rng.uniform(0, 6.28))
    wc = np.array(p['wireColour'])
    if not (KICK or TOM): wc = wc * np.clip(np.linspace(0, SR / 2, len(wc)) / 200.0, 0, 1)   # (wires don't buzz in the deep bass)
    buzz = coloured_noise(wc, n, rng) * env * pulse * wires * p.get('buzz', 1.0)
    if hu.get('wires'): buzz = buzz * 10 ** (hu['wires'] / 20)
    wr = p.get('wireRise', 0.0)                     # (24 Nov: on a softer stroke the wires take a moment to get going)
    if wr > 0: buzz *= np.where(t < wr, np.sin(0.5 * np.pi * np.clip(t / wr, 0, 1)) ** 2, 1.0)   # (on a kick / toms: the snare and hardware buzzing in sympathy; off for clean recordings)
    # the stick's own tick on the coated head
    cn = int((0.008 if KICK else 0.004) * SR)   # (a beater stays on the head longer than a stick)
    if 'tickBands' in p:
        edges = TICK_EDGES; tc = np.zeros(257); fq = np.linspace(0, SR / 2, 257)
        for (lo, hi), gain in zip(zip(edges[:-1], edges[1:]), p['tickBands']):
            tc[(fq >= lo) & (fq < hi)] = gain
        tc = np.convolve(tc, np.ones(5) / 5, 'same')
        if not KICK: tc[fq < 150] = 0.0   # (a stick's tick has no deep thump: that's the rings' job)
        tick = coloured_noise(tc / (tc.max() + 1e-12), cn, rng_tick) * tick_window(cn)
        tick *= (tc.max()) * (velocity / v_ref) ** 2.2 * p.get('tickScale', 1.0)
    else:
        tc = np.array(p['clickColour']); fq = np.linspace(0, SR / 2, len(tc))
        tc = tc * np.clip((fq - 1500.0) / 1500.0, 0, 1)
        tick = coloured_noise(tc / (tc.max() + 1e-12), cn, rng_tick) * np.hanning(cn)
        tick *= p['clickRms'] / (np.sqrt((tick ** 2).mean()) + 1e-12) * (velocity / v_ref) ** 2.2 * p.get('tickGain', 1.0)
    # the air push: the slow shove of air off the head into the mic (well below the rings - felt more than heard)
    if 'push' in p:
        pu = np.array(p['push']); tp = np.arange(len(pu)) / 6000.0
        k = min(n, int(tp[-1] * SR)); head[:k] += np.interp(t[:k], tp, pu) * (velocity / v_ref) ** 1.5
    if not (KICK or TOM):   # (snare: the wires and the tick stay out of the deep bass - a clean 150 Hz high-pass)
        hp150 = butter(4, 150, 'high', fs=SR, output='sos')
        buzz = sosfilt(hp150, buzz); tick = sosfilt(hp150, np.pad(tick, (0, 480)))
    if hu.get('tick'): tick = tick * 10 ** (hu['tick'] / 20)
    out = head + buzz
    if click: out[:len(tick)] += tick[:n]
    if hu.get('level'): out = out * 10 ** (hu['level'] / 20)
    return out

def wire_envelope(y):
    hp = sosfiltfilt(butter(6, 2500, 'high', fs=SR, output='sos'), y)
    w = int(0.003 * SR); e = np.sqrt(np.convolve(hp * hp, np.ones(w) / w, 'same')); return e

def tune_wires(damping, pulse_hz, depth=0.45):
    """The wires' envelope from the recording: plateau level, how long it holds, how fast it fades (dB per second)."""
    p = FITS[damping]; target = np.array(p['wireEnv'])
    t = np.arange(len(target)) / 1000.0; sel = (t >= 0.008) & (t <= 0.6)
    y = 20 * np.log10(target[sel] + 1e-6); tt = t[sel]
    best = None
    for hold in np.arange(0.01, 0.12, 0.005):
        x = np.clip(tt - hold, 0, None)
        A = np.stack([np.ones_like(x), -x], axis=1)
        (plateau, rate), *_ = np.linalg.lstsq(A, y, rcond=None)
        err = np.sqrt(np.mean((A @ np.array([plateau, rate]) - y) ** 2))
        if best is None or err < best[0]: best = (err, hold, plateau, rate)
    err, hold, plateau, rate = best
    p['wires'] = {'hold': float(hold), 'plateau': 0.0, 'rate': float(rate), 'pulseHz': pulse_hz, 'depth': depth}
    # level: match the measured buzz (relative to the tick at its peak)
    base = render(damping, wires=0.0, click=False, length=0.62)
    yb = render(damping, click=False, length=0.62) - base
    e = wire_envelope(yb); ref = np.array(p['wireEnv'])
    k = np.arange(15, 120)
    gain_db = np.mean(20 * np.log10(ref[k] + 1e-6)) - np.mean(20 * np.log10(e[k * 48] / p['wireEnvMax'] + 1e-9))
    p['wires']['plateau'] = float(gain_db)
    # the stick's tick: as loud (above 2.5 kHz, in its first 4 ms) as the recording's
    p['tickGain'] = 1.0
    tick = render(damping, wires=0.0, length=0.62) - base
    tick_peak = wire_envelope(tick)[:int(0.005 * SR)].max()
    real_peak = np.array(p['wireEnv'])[1:4].max() * p['wireEnvMax']
    p['tickGain'] = float(real_peak / (tick_peak + 1e-12))
    return hold, rate, err

def tune_tick(damping):
    """The stick's tick, band by band: whatever the real attack (first 6 ms, two hits) has that the rings and wires don't."""
    import model
    p = FITS[damping]; p.pop('tickBands', None)
    x, sr = sf.read('/home/claude/snare/rec/%s_%s.wav' % (DRUM, damping)); m = x.mean(axis=1)
    PRE = 96   # (2 ms of lead-in, so the filters don't mistake the cut for a thump)
    m = np.pad(m, (PRE, 0))
    reals = [m[model.onset(m, t0) - PRE:model.onset(m, t0) + int(0.05 * SR)] for t0 in (0.0, 2.003)]
    bodies = [np.concatenate([np.zeros(PRE), render(damping, click=False, seed=s, length=0.05)]) for s in (3, 4, 5)]
    def energy(y, lo, hi):
        z = sosfiltfilt(butter(4, [lo, min(hi, 23000)], 'band', fs=SR, output='sos'), y)[PRE:PRE + int((0.010 if KICK else 0.006) * SR)]
        return (z ** 2).sum()
    # a unit tick's energy per band (white, so each band's share is known)
    pn = int((0.008 if KICK else 0.004) * SR)
    probe = np.random.default_rng(0).standard_normal(pn) * tick_window(pn)
    probe = sosfiltfilt(butter(2, 30, 'high', fs=SR, output='sos'), probe)
    gains = []
    for lo, hi in zip(TICK_EDGES[:-1], TICK_EDGES[1:]):
        need = np.mean([energy(r, lo, hi) for r in reals]) - np.mean([energy(b, lo, hi) for b in bodies])
        unit = energy(np.pad(probe, (PRE, 2000)), lo, hi)
        gains.append(float(np.sqrt(max(need, 0.0) / unit)) if need > 0 else 0.0)
    p['tickBands'] = gains
    return gains

def pulse_of(damping):
    """How fast, and how strongly, the recorded buzz pulses (the snare-side head swinging into the wires)."""
    import model
    x, sr = sf.read('/home/claude/snare/rec/%s_%s.wav' % (DRUM, damping)); m = x.mean(axis=1)
    j = model.onset(m, 0.0); hit = m[j:j + int(0.6 * SR)]
    hp = sosfiltfilt(butter(6, 3000, 'high', fs=SR, output='sos'), hit)
    env = sosfiltfilt(butter(4, 1200, 'low', fs=SR, output='sos'), np.abs(hp))
    seg = env[int(0.02 * SR):int(0.2 * SR)]
    seg = seg / np.convolve(seg, np.ones(480) / 480, 'same') - 1
    sp = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), 1 << 16)); fq = np.fft.rfftfreq(1 << 16, 1 / SR)
    band = (fq > (40 if (KICK or TOM) else 80)) & (fq < (300 if KICK else 1000))
    hz = float(fq[band][np.argmax(sp[band])])
    # (depth: only the part of the wobble that's really at that rate - the rest is random flutter, which the noise has anyway.
    #  The old estimate took all the wobble as pulsing: about 5x too deep, a fizzy buzz like distortion.)
    amp = sp / (np.hanning(len(seg)).sum() / 2)
    depth = float(np.clip(amp[band].max(), 0.0, 0.7))
    return hz, depth

if __name__ == '__main__':
    for dmp in FITS:
        if True:
            hz, depth = pulse_of(dmp)
            hold, rate, err = tune_wires(dmp, hz, depth)
            print('%-15s wires: plateau for %.0f ms, then fading %.0f dB per second, pulsing at %.0f Hz (shape within %.1f dB rms)' % (dmp, hold * 1000, rate, hz, err))
        tune_tick(dmp)
    json.dump(FITS, open('/home/claude/snare/fit/%s.json' % FITNAME, 'w'))
