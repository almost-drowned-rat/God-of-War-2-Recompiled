"""Align a recorded WAV against reference track WAVs (10 ms RMS envelopes) and compare steep sample steps.
usage: wavalign.py REC.wav REF1.wav [REF2.wav ...]"""
import sys, wave, array, math


def load(fn):
    w = wave.open(fn, 'rb')
    ch, rate, n = w.getnchannels(), w.getframerate(), w.getnframes()
    d = array.array('h', w.readframes(n))
    return ch, rate, d


def env(ch, rate, d, step=0.01):
    k = int(rate * step) * ch
    e = []
    for o in range(0, len(d) - k + 1, k):
        seg = d[o:o + k:ch * 4]
        e.append(math.sqrt(sum(x * x for x in seg) / max(1, len(seg))))
    return e


def norm(e):
    m = sum(e) / len(e)
    s = math.sqrt(sum((x - m) ** 2 for x in e) / len(e)) or 1
    return [(x - m) / s for x in e]


def jumps(ch, rate, d, thr=16000):
    return [i / ch / rate for i in range(ch, len(d), ch) if abs(d[i] - d[i - ch]) > thr]


rch, rrate, rd = load(sys.argv[1])
re = norm(env(rch, rrate, rd))
rj = jumps(rch, rrate, rd)
for ref in sys.argv[2:]:
    ch, rate, d = load(ref)
    fe = norm(env(ch, rate, d))
    best = None
    # the movie starts somewhere in the recording: offset o (in 10 ms) = recording index of the movie's start
    for o in range(0, len(re) - 500, 2):
        n = min(len(fe), len(re) - o)
        if n < 500:
            break
        c = sum(re[o + i] * fe[i] for i in range(0, n, 2)) / len(range(0, n, 2))
        if best is None or c > best[0]:
            best = (c, o)
    c, o = best
    off = o * 0.01
    fj = jumps(ch, rate, d)
    end = off + len(d) / ch / rate
    inrec = [t for t in rj if off <= t <= end]
    near = sum(1 for t in inrec if any(abs((t - off) - u) < 0.03 for u in fj))
    print(f'{ref}: corr {c:.3f}, movie starts at {off:.2f} s of the recording; reference steps > 16000: {len(fj)};'
          f' recording steps in the movie span: {len(inrec)}, of them within 30 ms of a reference step: {near}')
    print('  recording steps (s):', [round(t, 2) for t in inrec[:40]])
    print('  reference steps (s, shifted to the recording):', [round(u + off, 2) for u in fj[:40]])
