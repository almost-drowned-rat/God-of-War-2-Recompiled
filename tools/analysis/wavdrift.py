"""Sync check along a movie: best shift of the recording against a reference track per 5 s window (10 ms envelopes).
usage: wavdrift.py REC.wav REF.wav MOVIE_START_S"""
import sys, wave, array, math


def env(fn):
    w = wave.open(fn, 'rb')
    ch, r, n = w.getnchannels(), w.getframerate(), w.getnframes()
    d = array.array('h', w.readframes(n))
    k = int(r * 0.01) * ch
    return [math.sqrt(sum(x * x for x in d[o:o + k:ch * 4]) / max(1, len(d[o:o + k:ch * 4])))
            for o in range(0, len(d) - k + 1, k)]


def z(e):
    m = sum(e) / len(e)
    s = math.sqrt(sum((x - m) ** 2 for x in e) / len(e)) or 1
    return [(x - m) / s for x in e]


re, fe = env(sys.argv[1]), env(sys.argv[2])
base = int(float(sys.argv[3]) * 100)
for t in range(5, len(fe) // 100 - 5, 10):
    seg = z(fe[t * 100:t * 100 + 500])
    best = None
    for d in range(-50, 51):
        o = base + t * 100 + d
        if o < 0 or o + 500 > len(re):
            continue
        r = z(re[o:o + 500])
        c = sum(a * b for a, b in zip(seg, r)) / 500
        if best is None or c > best[0]:
            best = (c, d)
    if best is None:
        break
    print(f'movie {t}-{t + 5} s: best shift {best[1] * 10:+d} ms, corr {best[0]:.2f}')
