"""Modelled overheads for a drum stroke (25 Nov): the modelled close mic through the drum's measured close->overhead
response (ohresp), plus the overheads' noise layer for that strength (ohwash), scaled like the stroke.
    overheads(drum, layer, close_sig, gain, seed) -> (n x 2)"""
import sys, json, numpy as np
sys.path.insert(0, '/home/claude/snare/tools')
import hat, ohresp
SR = 48000
_ir = {}
def overheads(drum, layer, close_sig, gain=1.0, seed=1):
    if drum not in _ir:
        _ir[drum] = (np.load('/home/claude/snare/fit/oh/%s.npy' % drum), json.load(open('/home/claude/snare/fit/oh/%s.json' % drum))['pre'])
    ir, pre = _ir[drum]; out = ohresp.apply(close_sig, ir, pre)
    key = 'oh_%s_%s' % (drum, layer or 'Std')
    for ch, side in ((0, 'L'), (1, 'R')):
        w = hat.render('%s_%s' % (key, side), 0.8, seed=seed * 2 + ch, length=len(close_sig) / SR)
        out[:len(w), ch] += w[:len(out)] * gain
    return out
