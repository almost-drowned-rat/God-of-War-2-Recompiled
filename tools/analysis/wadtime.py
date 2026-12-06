"""scan differing words of all common chunks for 60/50-style changes. usage: wadtime.py us.wad eu.wad"""
import struct,sys,collections
def chunks(d):
    i=0; out={}
    while i+32<=len(d):
        tag,fl,size=struct.unpack_from('<HHI',d,i); name=d[i+8:i+32].split(b'\0')[0].decode('latin1')
        out.setdefault(name,d[i+32:i+32+size]); i=(i+32+size+15)&~15
    return out
A=chunks(open(sys.argv[1],'rb').read()); B=chunks(open(sys.argv[2],'rb').read())
tot=0; hits=collections.Counter(); ex=[]
INT={(60,50),(30,25),(120,100),(15,12),(240,200),(180,150),(90,75)}
for n in A:
    if n not in B or A[n]==B[n] or len(A[n])!=len(B[n]): continue
    a,b=A[n],B[n]
    for k in range(0,len(a)-3,4):
        if a[k:k+4]==b[k:k+4]: continue
        tot+=1
        ia,ib=struct.unpack_from('<I',a,k)[0],struct.unpack_from('<I',b,k)[0]
        fa,fb=struct.unpack_from('<f',a,k)[0],struct.unpack_from('<f',b,k)[0]
        hit=None
        if (ia,ib) in INT: hit='int'
        elif fb and 1e-4<abs(fa)<1e6 and 1e-4<abs(fb)<1e6:
            r=fa/fb
            if abs(r-1.2)<0.002: hit='f x1.2'
            elif abs(r-1/1.2)<0.002: hit='f /1.2'
        if hit: hits[(n.split('_')[0],hit)]+=1; ex.append((n,k,ia,ib,fa,fb))
print('differing words',tot,'timing-like',sum(hits.values()),dict(hits))
for e in ex[:15]: print(e)
