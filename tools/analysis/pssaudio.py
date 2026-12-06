"""Decode the SPU-ADPCM audio tracks of a PSS movie (private stream 1, sub id 0xA1 + 16-bit track) to WAV.
usage: pssaudio.py IN.PSS OUTDIR [interleave]"""
import sys, struct, wave, array, os

src, outdir = sys.argv[1], sys.argv[2]
b = open(src, 'rb').read()
tracks = {}
hdr = {}
i = 0
while True:
    j = b.find(b'\x00\x00\x01\xbd', i)
    if j < 0 or j + 9 > len(b):
        break
    L = int.from_bytes(b[j + 4:j + 6], 'big')
    p = b[j + 9 + b[j + 8]:j + 6 + L]
    k = 0
    while k < len(p) and p[k] == 0xFF:
        k += 1
    tid = int.from_bytes(p[k + 1:k + 3], 'big')
    d = p[k + 3:]
    if d[:4] == b'SShd':
        n = struct.unpack_from('<I', d, 4)[0]
        hdr[tid] = d[8:8 + n]
        d = d[8 + n:]
        if d[:4] == b'SSbd':
            d = d[8:]
    tracks.setdefault(tid, bytearray()).extend(d)
    i = j + 6 + L

F = [(0, 0), (60, 0), (115, -52), (98, -55), (122, -60)]


def adpcm(data):
    out = array.array('h')
    s1 = s2 = 0
    for o in range(0, len(data) - 15, 16):
        sh = data[o] & 15
        f = min(data[o] >> 4, 4)
        f0, f1 = F[f]
        for x in data[o + 2:o + 16]:
            for nib in (x & 15, x >> 4):
                v = nib - 16 if nib >= 8 else nib
                v = (v << 12) >> sh
                v += (s1 * f0 + s2 * f1 + 32) >> 6
                v = max(-32768, min(32767, v))
                s2, s1 = s1, v
                out.append(v)
    return out


for tid in sorted(tracks):
    h = hdr.get(tid, b'')
    typ, rate, ch, il = struct.unpack_from('<4I', h, 0) if len(h) >= 16 else (0x10, 48000, 2, 0x800)
    if len(sys.argv) > 3:
        il = int(sys.argv[3], 0)
    data = bytes(tracks[tid])
    blk = il * ch
    chans = [bytearray() for _ in range(ch)]
    for o in range(0, len(data) - blk + 1, blk):
        for c in range(ch):
            chans[c] += data[o + c * il:o + (c + 1) * il]
    pcm = [adpcm(c) for c in chans]
    n = min(len(x) for x in pcm)
    inter = array.array('h', bytes(n * 2 * ch))
    for c in range(ch):
        inter[c::ch] = pcm[c][:n]
    fn = os.path.join(outdir, f'track{tid}.wav')
    w = wave.open(fn, 'wb')
    w.setnchannels(ch); w.setsampwidth(2); w.setframerate(rate)
    w.writeframes(inter.tobytes())
    w.close()
    print(f'track {tid}: type 0x{typ:X}, {rate} Hz, {ch} ch, interleave 0x{il:X}, {len(data)} bytes, {n / rate:.1f} s -> {fn}')
