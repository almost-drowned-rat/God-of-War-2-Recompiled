"""Find SetGsCrt (EE syscall 2) and its callers in a PS2 ELF; print argument setup.
usage: python -I gsmode.py <elf>"""
import struct, sys

R = ['zero','at','v0','v1','a0','a1','a2','a3','t0','t1','t2','t3','t4','t5','t6','t7',
     's0','s1','s2','s3','s4','s5','s6','s7','t8','t9','k0','k1','gp','sp','fp','ra']

elf = open(sys.argv[1], 'rb').read()
phoff, = struct.unpack_from('<I', elf, 0x1C)
phnum, = struct.unpack_from('<H', elf, 0x2C)
segs = []
for i in range(phnum):
    t, off, va, pa, fsz, msz = struct.unpack_from('<6I', elf, phoff + i * 32)
    if t == 1: segs.append((va, off, fsz))

words = {}
for va, off, fsz in segs:
    for k in range(0, fsz - 3, 4):
        words[va + k] = struct.unpack_from('<I', elf, off + k)[0]

def dis(w, pc):
    op = w >> 26; rs = (w >> 21) & 31; rt = (w >> 16) & 31; rd = (w >> 11) & 31
    imm = w & 0xFFFF; simm = imm - 0x10000 if imm & 0x8000 else imm
    if w == 0: return 'nop'
    if w == 0xC: return 'syscall'
    if op == 3: return f'jal 0x{((pc + 4) & 0xF0000000) | ((w & 0x3FFFFFF) << 2):08X}'
    if op == 2: return f'j 0x{((pc + 4) & 0xF0000000) | ((w & 0x3FFFFFF) << 2):08X}'
    if op == 9: return f'addiu {R[rt]},{R[rs]},{simm}'
    if op == 13: return f'ori {R[rt]},{R[rs]},0x{imm:X}'
    if op == 15: return f'lui {R[rt]},0x{imm:X}'
    if op == 35: return f'lw {R[rt]},{simm}({R[rs]})'
    if op == 32: return f'lb {R[rt]},{simm}({R[rs]})'
    if op == 36: return f'lbu {R[rt]},{simm}({R[rs]})'
    if op == 33: return f'lh {R[rt]},{simm}({R[rs]})'
    if op == 37: return f'lhu {R[rt]},{simm}({R[rs]})'
    if op == 0 and (w & 63) in (0x25, 0x2D, 0x21) : return f'move/or {R[rd]},{R[rs]},{R[rt]}'
    if op == 0 and (w & 63) == 8: return f'jr {R[rs]}'
    return f'.word 0x{w:08X}'

# syscall stubs: addiu v1,zero,N ; syscall  (N=2 SetGsCrt)
stubs = [a for a, w in words.items() if w == 0x24030002 and words.get(a + 4) == 0xC]
print('SetGsCrt stubs:', [hex(s) for s in stubs])

def callers(target):
    enc = 0x0C000000 | ((target >> 2) & 0x3FFFFFF)
    return sorted(a for a, w in words.items() if w == enc)

def show(target, depth, back=14):
    for c in callers(target):
        print(f'\n{"  "*depth}call to 0x{target:08X} at 0x{c:08X}:')
        for a in range(c - back * 4, c + 8, 4):
            print(f'{"  "*depth}  {a:08X}: {dis(words.get(a, 0), a)}')

for s in stubs:
    show(s, 0)
    # one level up: the function containing each caller (scan back to a jr ra / function start)
    for c in callers(s):
        a = c
        while a - 4 in words and words[a - 4] != 0x03E00008: a -= 4
        start = a + 4 if words.get(a) == 0 else a  # skip delay slot after previous jr
        print(f'\n== containing function ~0x{start:08X}; its callers:')
        show(start, 1)

if len(sys.argv) > 2:
    lo, hi = int(sys.argv[2], 16), int(sys.argv[3], 16)
    for a in range(lo, hi, 4): print(f'{a:08X}: {dis(words.get(a, 0), a)}')
    if len(sys.argv) > 4:
        show(int(sys.argv[4], 16), 0, back=int(sys.argv[5]) if len(sys.argv) > 5 else 14)
