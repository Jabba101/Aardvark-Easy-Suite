"""Export the overheads for the plugin (25 Nov): each drum's measured close -> overhead stereo response, and the
overheads' noise layer per drum, strength and side (hat-format washes, played by the cymbal engine).
    ohir.bin   : float32, per drum in OH_DRUMS order: the response's L then R (n samples each)
    ohdata.txt : IR <drum> <n> <pre>   (one per drum, in the same order), then cymbal-engine data:
                 CYMBAL ohn_<drum>_<L|R>, FIT <layer> (Std for the synthetic kick) - wash lines as export_cymbals
    python3 export_oh.py"""
import os, json, numpy as np
from export_cymbals import wash_lines
D = os.path.dirname(os.path.abspath(__file__)) + '/fit24/oh/'
OUT = '/home/claude/easy-comp/Plugins/AardvarkKit/Data/'
OH_DRUMS = ['kick', 'kick_felt', 'snare', 'sidestick', 'tom10', 'tom12', 'tom14']
LAYERS = {'kick': ['Std'], 'kick_felt': ['Soft', 'Med', 'Hard'], 'snare': ['Softest', 'Softer', 'Soft', 'Med_Soft', 'Med', 'Med_Hard', 'Hard'],
          'sidestick': ['Soft', 'Med', 'Med-Hard', 'Hard'], 'tom10': ['Soft', 'Med', 'Hard'], 'tom12': ['Soft', 'Med', 'Hard'], 'tom14': ['Soft', 'Med', 'Hard']}
txt = []; blob = []
for d in OH_DRUMS:
    ir = np.load(D + d + '.npy').astype(np.float32); pre = json.load(open(D + d + '.json'))['pre']
    txt.append('IR %s %d %d' % (d, len(ir), pre)); blob += [ir[:, 0], ir[:, 1]]
for d in OH_DRUMS:
    for side in 'LR':
        txt.append('CYMBAL ohn_%s_%s' % (d, side))
        for lay in LAYERS[d]:
            txt.append('FIT %s' % lay); txt += wash_lines(json.load(open(D + 'oh_%s_%s_%s.json' % (d, lay, side))))
open(OUT + 'ohir.bin', 'wb').write(np.concatenate(blob).astype('<f4').tobytes())
open(OUT + 'ohdata.txt', 'w').write('\n'.join(txt) + '\n')
print('ohir.bin %.1f MB, ohdata.txt %.1f MB' % (os.path.getsize(OUT + 'ohir.bin') / 1e6, os.path.getsize(OUT + 'ohdata.txt') / 1e6))
