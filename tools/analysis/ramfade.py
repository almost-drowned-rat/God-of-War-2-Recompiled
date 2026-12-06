"""Find a fade in two EE RAM dumps one second apart (2026-12-01, blood stays).
usage: python ramfade.py ram_a.bin ram_b.bin trace_b.txt [tbp]
The drawn alphas of the marks (texture tbp, default 730) in trace_b (the F12 capture at dump b's frame) are the
targets: words that fell from a to b and in b hold one of those alphas - as a float (0-255 or 0-1 scaled to 255 or
128) or a byte - are listed, grouped by address, with the stride between neighbours (a record array shows one)."""
import re, struct, sys, collections

a = open(sys.argv[1], 'rb').read()
b = open(sys.argv[2], 'rb').read()
tbp = sys.argv[4] if len(sys.argv) > 4 else '730'
alphas = collections.Counter()
for line in open(sys.argv[3], encoding='latin1'):
    if line.startswith('[gs] prim') and ('tbp %s tbw' % tbp) in line:
        m = re.search(r'rgba ([0-9A-F]{8})', line)
        if m:
            alphas[int(m.group(1)[6:8], 16)] += 1
targets = set(alphas)
print('drawn alphas (value: count):', sorted(alphas.items())[:40])
n = min(len(a), len(b)) // 4
fa = struct.unpack('<%df' % n, a[:n * 4])
fb = struct.unpack('<%df' % n, b[:n * 4])
hits = []
for i in range(n):
    x, y = fa[i], fb[i]
    if not (0.0 < y < x <= 512.0) or x != x or y != y:
        continue
    for scale, name in ((1.0, 'f'), (255.0, 'f*255'), (128.0, 'f*128')):
        v = y * scale
        if abs(v - round(v)) < 0.02 and int(round(v)) in targets and x * scale <= 512:
            hits.append((i * 4, name, x, y))
            break
print('float hits:', len(hits))
prev = None
for addr, name, x, y in hits[:200]:
    stride = addr - prev if prev is not None else 0
    print('%08X %-6s %.4f -> %.4f  (+%X)' % (addr, name, x, y, stride))
    prev = addr
bh = [i for i in range(min(len(a), len(b))) if b[i] in targets and 0 < b[i] < a[i] and a[i] - b[i] < 64]
print('byte hits:', len(bh))
strides = collections.Counter(bh[k + 1] - bh[k] for k in range(len(bh) - 1))
print('most common byte-hit strides:', strides.most_common(8))
