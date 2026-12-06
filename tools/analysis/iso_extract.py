"""Minimal read-only ISO9660 reader: list root dir, extract named files.
usage: python -I iso_extract.py <iso> <outdir> [NAME ...]"""
import struct, sys, os

def read(f, lba, n):
    f.seek(lba * 2048); return f.read(n)

def dir_entries(f, lba, size):
    data = read(f, lba, size); i = 0
    while i < len(data):
        l = data[i]
        if l == 0:
            i = (i // 2048 + 1) * 2048; continue
        rec = data[i:i + l]
        elba, esize = struct.unpack_from('<I', rec, 2)[0], struct.unpack_from('<I', rec, 10)[0]
        flags, nl = rec[25], rec[32]
        name = rec[33:33 + nl].decode('ascii', 'replace')
        yield name, elba, esize, flags
        i += l

iso, out = sys.argv[1], sys.argv[2]
want = set(sys.argv[3:])
with open(iso, 'rb') as f:
    pvd = read(f, 16, 2048)
    root = pvd[156:156 + 34]
    rlba, rsize = struct.unpack_from('<I', root, 2)[0], struct.unpack_from('<I', root, 10)[0]
    for name, lba, size, flags in dir_entries(f, rlba, rsize):
        if name in ('\x00', '\x01'): continue
        print(f'{name:30s} lba={lba:8d} size={size:10d} dir={bool(flags & 2)}')
        if name in want:
            os.makedirs(out, exist_ok=True)
            p = os.path.join(out, name.split(';')[0])
            with open(p, 'wb') as o: o.write(read(f, lba, size))
            print('  -> extracted', p)
