"""SetGsCrt (EE syscall 2) in a PS2 ELF: every j/jal to its stub, the function around each, that function's
callers, and the instructions before each call (where a0/a1/a2 = interlace, mode, field are set).
Also: callers of GetOsdConfigParam-like / region probes are NOT decoded - read the printed code.
usage: python -I gscrt_refs.py <elf> [back]"""
import struct
import sys

R = ['zero', 'at', 'v0', 'v1', 'a0', 'a1', 'a2', 'a3', 't0', 't1', 't2', 't3', 't4', 't5', 't6', 't7',
     's0', 's1', 's2', 's3', 's4', 's5', 's6', 's7', 't8', 't9', 'k0', 'k1', 'gp', 'sp', 'fp', 'ra']

elf = open(sys.argv[1], 'rb').read()
back = int(sys.argv[2]) if len(sys.argv) > 2 else 16
phoff, = struct.unpack_from('<I', elf, 0x1C)
phnum, = struct.unpack_from('<H', elf, 0x2C)
words = {}
for i in range(phnum):
    t, off, va, pa, fsz, msz = struct.unpack_from('<6I', elf, phoff + i * 32)
    if t == 1:
        for k in range(0, fsz - 3, 4):
            words[va + k] = struct.unpack_from('<I', elf, off + k)[0]


def dis(w, pc):
    op = w >> 26
    rs = (w >> 21) & 31
    rt = (w >> 16) & 31
    rd = (w >> 11) & 31
    imm = w & 0xFFFF
    simm = imm - 0x10000 if imm & 0x8000 else imm
    if w == 0:
        return 'nop'
    if w == 0xC:
        return 'syscall'
    if op in (2, 3):
        return ('j ' if op == 2 else 'jal ') + f'0x{((pc + 4) & 0xF0000000) | ((w & 0x3FFFFFF) << 2):08X}'
    if op == 9:
        return f'addiu {R[rt]},{R[rs]},{simm}'
    if op == 13:
        return f'ori {R[rt]},{R[rs]},0x{imm:X}'
    if op == 15:
        return f'lui {R[rt]},0x{imm:X}'
    if op == 12:
        return f'andi {R[rt]},{R[rs]},0x{imm:X}'
    if op in (4, 5, 20, 21):
        n = {4: 'beq', 5: 'bne', 20: 'beql', 21: 'bnel'}[op]
        return f'{n} {R[rs]},{R[rt]},0x{pc + 4 + simm * 4:08X}'
    if op in (6, 7):
        return f'{"blez" if op == 6 else "bgtz"} {R[rs]},0x{pc + 4 + simm * 4:08X}'
    if op == 35:
        return f'lw {R[rt]},{simm}({R[rs]})'
    if op == 32:
        return f'lb {R[rt]},{simm}({R[rs]})'
    if op == 36:
        return f'lbu {R[rt]},{simm}({R[rs]})'
    if op == 33:
        return f'lh {R[rt]},{simm}({R[rs]})'
    if op == 37:
        return f'lhu {R[rt]},{simm}({R[rs]})'
    if op == 43:
        return f'sw {R[rt]},{simm}({R[rs]})'
    if op == 0 and (w & 63) in (0x25, 0x2D, 0x21):
        return f'move/or {R[rd]},{R[rs]},{R[rt]}'
    if op == 0 and (w & 63) == 8:
        return f'jr {R[rs]}'
    if op == 0 and (w & 63) == 9:
        return f'jalr {R[rs]}'
    if op == 10:
        return f'slti {R[rt]},{R[rs]},{simm}'
    if op == 11:
        return f'sltiu {R[rt]},{R[rs]},{simm}'
    return f'.word 0x{w:08X}'


def refs(target):
    j = 0x08000000 | ((target >> 2) & 0x3FFFFFF)
    jal = 0x0C000000 | ((target >> 2) & 0x3FFFFFF)
    return sorted(a for a, w in words.items() if w in (j, jal))


def func_start(a):
    while a - 4 in words and words[a - 4] != 0x03E00008:
        a -= 4
    return a + 4 if words.get(a) == 0 else a


def show(c, n):
    print(f'  at 0x{c:08X}:')
    for a in range(c - n * 4, c + 8, 4):
        print(f'    {a:08X}: {dis(words.get(a, 0), a)}')


stubs = [a for a, w in words.items() if w == 0x24030002 and words.get(a + 4) == 0xC]
for s in stubs:
    print(f'SetGsCrt stub 0x{s:08X}')
    for c in refs(s):
        f = func_start(c)
        print(f'\n reference from function ~0x{f:08X} (sceGsResetGraph or a wrapper):')
        show(c, back)
        for c2 in refs(f):
            f2 = func_start(c2)
            print(f'\n   its caller in ~0x{f2:08X}:')
            show(c2, back)
            for c3 in refs(f2):
                print(f'\n     one more up, in ~0x{func_start(c3):08X}:')
                show(c3, back // 2)
