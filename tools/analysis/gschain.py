"""All numbers as the trace prints them (hex: prim, fbp pages, tbp blocks). Group a GS trace (trace.txt of a capture) into runs of prims with the same target/texture/alpha/test state.
usage: gschain.py trace.txt [from_line] [to_line] > out.txt"""
import sys, re

fn = sys.argv[1]
lo = int(sys.argv[2]) if len(sys.argv) > 2 else 1
hi = int(sys.argv[3]) if len(sys.argv) > 3 else 1 << 40
rp = re.compile(r'^\[gs\] prim (\w+) tex0 tbp (\w+) tbw (\w+) psm (\w+) (\d+x\d+) cbp (\w+) cpsm (\w+)')
rf = re.compile(r'^\[gs\]   frame fbp (\w+) fbw (\w+) psm (\w+) fbmsk (\w+); zbuf zbp (\w+) psm (\w+) zmsk (\d); test (\w+) alpha (\w+)')
rt = re.compile(r'^\[gs\]   tex1 .* tfx (\d+) tcc (\d+)')
cur = None
pend = None
rows = []
other = []
with open(fn, errors='replace') as f:
    for no, line in enumerate(f, 1):
        if no < lo:
            continue
        if no > hi:
            break
        m = rp.match(line)
        if m:
            pend = (no, m.groups())
            continue
        m = rt.match(line)
        if m and pend:
            pend = pend + (m.groups(),)
            continue
        m = rf.match(line)
        if m and pend:
            no0, p = pend[0], pend[1]
            tfx = pend[2] if len(pend) > 2 else ('?', '?')
            prim = int(p[0], 16)
            textured = bool(prim & 0x10)
            fb = m.groups()
            key = (fb[0], fb[1], fb[2], fb[3], fb[4], fb[6], fb[7], fb[8],
                   (p[1], p[2], p[3], p[4], p[5], p[6], tfx) if textured else None, prim & 7)
            if cur and cur[0] == key:
                cur[2] += 1
                cur[3] = no0
            else:
                cur = [key, no0, 1, no0]
                rows.append(cur)
            pend = None
            continue
        if line.startswith('[gs] transfer') or line.startswith('[gs] xyoffset'):
            rows.append(['T', no, line.strip()])

targets = {}
for r in rows:
    if r[0] == 'T':
        print(f'{r[1]:>7}  {r[2]}')
        continue
    key, a, n, b = r
    fbp, fbw, psm, fbmsk, zbp, zmsk, test, alpha, tex, kind = key
    tx = '-'
    note = ''
    if tex:
        tbp, tbw, tpsm, size, cbp, cpsm, (tfxv, tcc) = tex
        tx = f'tbp {tbp} tbw {tbw} psm {tpsm} {size} cbp {cbp} cpsm {cpsm} tfx {tfxv} tcc {tcc}'
        # tbp is in 64-word blocks, fbp in 2048-word pages: page = tbp / 32
        tb = int(tbp, 16)
        pg = f'{tb // 32:X}'
        if tb % 32 == 0 and pg in targets:
            note = f'  <- earlier target fbp {pg} (drawn as psm {targets[pg]})'
        elif tb % 32 == 0:
            note = f'  (= page {pg}, not drawn before in this range)'
    targets[fbp] = psm
    print(f'{a:>7}-{b:<7} n {n:<5} prim {kind}{'T' if tex else ' '} fbp {fbp:>3} fbw {fbw} psm {psm} fbmsk {fbmsk} zbp {zbp} zmsk {zmsk} '
          f'test {test} alpha {alpha} | {tx}{note}')
