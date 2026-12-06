"""GoW II FLP (0x1B) timelines + scripts dump (own code). usage: flpdis.py wad off_hex size_hex > out.txt"""
import struct, sys

d = open(sys.argv[1], 'rb').read()
base, size = int(sys.argv[2], 16), int(sys.argv[3], 16)
f = d[base:base + size]
u16 = lambda o: struct.unpack_from('<H', f, o)[0]
i16 = lambda o: struct.unpack_from('<h', f, o)[0]
u32 = lambda o: struct.unpack_from('<I', f, o)[0]
pad4 = lambda o: (o + 3) & ~3
n_gh, n_mesh, n_font, n_static, n_dyn, n_d6, n_d7 = struct.unpack_from('<7I', f, 0x38)
n_tr, n_col = struct.unpack_from('<HH', f, 0x54)
ssize = u32(0x58)
# The pool: the last `ssize` bytes of the chunk, or (a movie dumped from RAM, its size unknown) at argv[4].
strings = f[int(sys.argv[4], 16):] if len(sys.argv) > 4 else f[size - ssize:]


def s(off):
    if off == 0xFFFF:
        return None
    return strings[off:strings.index(b'\0', off)].decode('latin1')


o = 0x5C
GH = [struct.unpack_from('<HH', f, o + 4 * i) for i in range(n_gh)]
o += 4 * n_gh
cnts = []
for i in range(n_mesh):
    cnts.append(u16(o + 6)); o += 8
o += 8 * sum(cnts)
for i in range(n_font):
    fo = o; o += 0x24
    count, flags = u32(fo + 0x10), u16(fo + 0x20)
    if flags & 6:
        c2 = []
        for k in range(count):
            c2.append(u16(o + 6)); o += 8
        o += 8 * sum(c2)
    o = pad4(o + 2 * count)
    o = pad4(o + 2 * (0x100 if flags & 1 else count))
lens = []
for i in range(n_static):       # the headers (0x1C: slot, transformation 0x14, render-command length), then the data
    lens.append(u32(o + 0x18)); o += 0x1C
for ln in lens:
    o = pad4(o + ln)
DYN = []
for i in range(n_dyn):
    DYN.append(s(u16(o))); o += 0x20

SIMPLE = {0: 'end', 6: 'play', 7: 'stop', 0xA: 'add', 0xB: 'sub', 0xC: 'mul', 0xD: 'div', 0xE: 'eq', 0xF: 'lt',
          0x10: 'and', 0x11: 'or', 0x12: 'not/bool', 0x13: 'streq', 0x29: 'strne', 0x14: 'strlen', 0x15: 'substr',
          0x17: 'pop', 0x18: 'round', 0x1C: 'getvar', 0x1D: 'setvar', 0x20: 'settarget_pop', 0x21: 'strcat',
          0x22: 'getprop', 0x23: 'setprop', 0x26: 'popstr', 0x34: 'timer', 4: 'op04', 5: 'op05', 8: 'op08'}


def dis(o, n, ind):
    end = o + n
    out = []
    while o < end:
        op = f[o]
        at = o
        o += 1
        if op & 0x80:
            if op == 0x81:
                t = u16(o); o += 2; out.append('gotoframe %d' % t)
            elif op == 0x83:
                a, b = u16(o), u16(o + 2); o += 4; out.append('fscommand %r %r' % (s(a), s(b)))
            elif op == 0x8B:
                a = u16(o); o += 2; out.append('settarget %r' % s(a))
            elif op == 0x8C:
                a = u16(o); o += 2; out.append('gotolabel %r' % s(a))
            elif op == 0x96:
                t = f[o]; o += 1
                if t == 0:
                    a = u16(o); o += 2; out.append('push %r' % s(a))
                elif t == 1:
                    v = struct.unpack_from('<f', f, o)[0]; o += 4; out.append('push %g' % v)
                else:
                    out.append('push ?type %d' % t); break
            elif op in (0x99, 0x9D):
                r = i16(o); o += 2; out.append('%s -> %+d (0x%X)' % ('jump' if op == 0x99 else 'jumpif', r, at + 3 + r - (end - n)))
            elif op == 0x9E:
                out.append('callframe')
            elif op == 0x9F:
                fl = f[o]; o += 1; out.append('gotoexpr %s' % ('play' if fl else 'stop'))
            else:
                out.append('?op %02X' % op); break
        else:
            out.append(SIMPLE.get(op, 'op%02X' % op))
    for k, t in enumerate(out):
        print(ind + t)


def timeline(o, ind, name, h=None):
    if h is None:
        h = o
        o += 0x18
    total, n_el, n_lab, width = u16(h + 8), u16(h + 0xA), u16(h + 0xC), i16(h + 0xE)
    print('%s%s: frames %d elements %d labels %d' % (ind, name, total, n_el, n_lab))
    els = []
    for k in range(n_el):
        els.append((u16(o + 4), u16(o + 6))); o += 8
    for k, (fc, nk) in enumerate(els):
        kfs = []
        for j in range(nk):
            end, eh, tr, col, nm = struct.unpack_from('<HHHHH', f, o); o += 0xA
            kfs.append((end, eh, tr, col, s(nm)))
        o = pad4(o)
        named = [kf for kf in kfs if kf[4]]
        ty = GH[kfs[0][1]] if kfs and kfs[0][1] < len(GH) else None
        extra = ''
        if ty and ty[0] == 4 and ty[1] < len(DYN):   # guess: type 4 = dynamic label
            extra = ' dyn %r' % DYN[ty[1]]
        print('%s  el%d frames %d keys %d gh %s%s %s' % (ind, k, fc, nk, ty, extra, ' '.join('%s@%d' % (kf[4], kf[0]) for kf in named)))
    o = pad4(o)
    labs = []
    for k in range(n_lab):
        labs.append((u16(o + 4), u16(o + 6), s(u16(o + 8)))); o += 0xC
    for trig, cnt, nm in labs:
        print('%s  label %r frame %d scripts %d' % (ind, nm, trig, cnt))
        lns = []
        for j in range(cnt):
            lns.append(u32(o + 4)); o += 8
        for ln in lns:
            dis(o, ln, ind + '      ')
            o = pad4(o + ln)
    return o


for i in range(n_d6):
    pass
hdr = o
subs = [u16(hdr + 12 * i + 8) for i in range(n_d6)]
o = hdr + 12 * n_d6
for i in range(n_d6):
    print('=== screen %d' % i)
    o = timeline(o, '  ', 'timeline')
    hs = []
    for j in range(subs[i]):
        hs.append((u32(o + 4), u32(o + 8), u16(o + 0xC)))
        o += 0x10
    for ln, keys, unk in hs:
        print('  input keys %08X unk %04X' % (keys, unk))
        dis(o, ln, '      ')
        o = pad4(o + ln)
o = pad4(o)
h7 = o
o += 0x18 * n_d7
for i in range(n_d7):
    print('=== timeline7 %d' % i)
    o = timeline(o, '  ', 'tl', h7 + 0x18 * i)
o = pad4(o)
print('=== root')
o = timeline(o, '  ', 'root')
print('end at 0x%X, transforms follow (%d), strings at 0x%X' % (o, n_tr, size - ssize))
