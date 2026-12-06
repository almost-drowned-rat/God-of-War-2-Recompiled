"""pair float-constant sites US<->EU by masked code context; print US value -> EU value per site.
usage: pair.py us_elf eu_elf"""
import struct,sys
def load(p):
    e=open(p,'rb').read(); phoff,=struct.unpack_from('<I',e,0x1C); t,off,va,pa,fsz,msz=struct.unpack_from('<6I',e,phoff)
    return {va+k:struct.unpack_from('<I',e,off+k)[0] for k in range(0,fsz-3,4)}
U=load(sys.argv[1]); E=load(sys.argv[2])
def mask(w):
    op=w>>26
    if op in (2,3): return op<<26
    if op in (9,13,15,35,43,49,57,4,5,1,20,21,10,11,12): return w&0xFFFF0000
    return w
def sig(W,a,n=10): return [mask(W.get(a+4*i,0)) for i in range(-n,n)]
F=lambda v: struct.unpack('<I',struct.pack('<f',v))[0]
vals={F(60.):'60',F(50.):'50',F(1/60):'1/60',F(1/50):'1/50',F(1/30):'1/30',F(1/25):'1/25',F(30.):'30',F(25.):'25'}
def sites(W):
    out=[]
    for a,w in W.items():
        if w>>26==15:
            r=(w>>16)&31; hi=w&0xFFFF
            for bits,n in vals.items():
                if bits>>16!=hi: continue
                lo=bits&0xFFFF
                if lo==0: out.append((a,n)); continue
                for b in range(a+4,a+40,4):
                    y=W.get(b,0)
                    if y>>26==13 and ((y>>21)&31)==r and (y&0xFFFF)==lo: out.append((a,n)); break
        if w in vals: out.append((a,vals[w]+'(data)'))
    return sorted(out)
us=sites(U); eu=sites(E)
eus=dict(eu)
for a,n in us:
    s=sig(U,a); best=None
    for d in range(-0x800,0x200,4):
        b=a+d
        sc=sum(x==y for x,y in zip(s,sig(E,b)))
        if best is None or sc>best[0]: best=(sc,b)
    sc,b=best
    print(f'US 0x{a:08X} {n:10s} -> EU 0x{b:08X} {eus.get(b,"(other: %08X)"%E.get(b,0)):12s} match {sc}/20')
