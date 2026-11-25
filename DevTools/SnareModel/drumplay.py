"""Playing a modelled drum with measured strengths (24 Nov): each fit is one strength the user actually played.
A stroke picks the strength layer whose real peak level is nearest the one asked for, and only the small level
difference in between is scaled - no invented rules for how a softer stroke sounds.
    layers(drum, fitname, takes_folder) -> [(name, real peak dB)], sorted soft to hard
    stroke(layers, velocity 0-1, seed, length) ; velocity 1 = the hardest recorded strength,
    peak dB = hardest + 40*log10(velocity)."""
import os, sys, glob, numpy as np, soundfile as sf
sys.path.insert(0, '/home/claude/snare/tools')
SR = 48000
def layers(takes_folder, names):
    out = []
    for nm in names:
        pk = [20 * np.log10(np.abs(sf.read(f)[0]).max()) for f in sorted(glob.glob('%s/%s [0-9].wav' % (takes_folder, nm.replace('_', ' ') if False else nm)))]
        out.append((nm, float(np.median(pk))))
    return sorted(out, key=lambda q: q[1])
def stroke(snare_mod, lay, velocity, seed=1, length=1.0, var=None):
    """var: the drum's measured variation per strength layer (variation24.json) - each stroke draws its own offsets."""
    top = lay[-1][1]; want = top + 40 * np.log10(max(velocity, 1e-3))
    nm, pk = min(lay, key=lambda q: abs(q[1] - want))
    human = None
    if var and nm in var:
        import vary
        human = vary.draw(var[nm], np.random.default_rng(seed + 7919))
    return snare_mod.render(nm, 0.8, seed=seed, length=length, human=human) * 10 ** ((want - pk) / 20), nm
