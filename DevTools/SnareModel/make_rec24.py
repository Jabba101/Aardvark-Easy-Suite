"""Build the old pipeline's two-hit files (hits at 0 and 2.003 s, 5 ms lead-in) from the 24 November SD296 takes:
    python3 make_rec24.py <folder of 'Strength N.wav' takes> <drum name>  -> /home/claude/snare/rec/<drum>_<Strength>.wav
(close mic: the left channel; L and R are the same signal)."""
import sys, glob, os, numpy as np, soundfile as sf
SR = 48000; lead = int(0.005 * SR)
src, drum = sys.argv[1], sys.argv[2]
levels = sorted({os.path.basename(f).rsplit(' ', 1)[0] for f in glob.glob(src + '/* [0-9].wav')})
for lvl in levels:
    fs = sorted(glob.glob('%s/%s [0-9].wav' % (src, lvl))); out = np.zeros(int(4.2 * SR))
    for t0, f in zip((0.0, 2.003), fs[:2]):
        x = sf.read(f)[0][:, 0]; a = np.abs(x); o = int(np.argmax(a > a.max() * 0.1))
        y = np.concatenate([np.zeros(max(0, lead - o)), x[max(o - lead, 0):]])[:int(2.0 * SR)]
        i = int(t0 * SR); out[i:i + len(y)] += y
    sf.write('/home/claude/snare/rec/%s_%s.wav' % (drum, lvl), np.stack([out, out], 1), SR, subtype='FLOAT')
    print(lvl)
