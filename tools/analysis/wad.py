"""GoW II WAD chunks: u16 tag, u16 flags, u32 size, name[24], data, align 16. usage: wad.py us.wad eu.wad"""
import struct,sys
def chunks(d):
    i=0; out=[]
    while i+32<=len(d):
        tag,fl,size=struct.unpack_from('<HHI',d,i); name=d[i+8:i+32].split(b'\0')[0].decode('latin1')
        out.append((tag,fl,name,d[i+32:i+32+size])); i=(i+32+size+15)&~15
    return out
A=chunks(open(sys.argv[1],'rb').read()); B=chunks(open(sys.argv[2],'rb').read())
print(len(A),len(B))
import itertools
bi={}
for k,(t,f,n,x) in enumerate(B): bi.setdefault((t,n),[]).append(x)
for t,f,n,x in A:
    l=bi.get((t,n))
    if not l: print(f'US only tag {t:#x} {n} {len(x)}'); continue
    y=l.pop(0)
    if x!=y:
        nd=sum(1 for a,b in zip(x,y) if a!=b)
        print(f'DIFF tag {t:#x} {n:24s} US {len(x)} EU {len(y)} bytes differing(in common) {nd}')
for (t,n),l in bi.items():
    for y in l: print(f'EU only tag {t:#x} {n} {len(y)}')
